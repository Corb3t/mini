/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include "webrtc_activity.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ACT_SLOT_FLAG_IN_FLIGHT     (1U << 0)
#define ACT_SLOT_FLAG_IS_INPUT      (1U << 1)
#define ACT_SLOT_FLAG_FROM_SD       (1U << 2)
#define ACT_SLOT_FLAG_HAS_PREV_HASH (1U << 3)
#define ACT_SLOT_FLAG_HAS_HASH      (1U << 4)

typedef struct {
    uint32_t seq;
    uint32_t call_id;
    uint64_t at_ms;
    int64_t unix_sec;
    uint32_t dur_ms;
    uint32_t req_bytes;
    uint32_t resp_bytes;
    uint32_t dropped_before;
    uint16_t status;
    uint8_t flags;
    uint8_t kind_id;
    uint8_t actor_type_id;
    uint8_t outcome_id;
    uint8_t role_id;
    uint8_t source_id;
    uint8_t prev_hash[32];
    uint8_t hash[32];
    char token[33];
    char agent[28];
    char model[28];
    char client[16];
    char mcp_client[24];
    char peer[40];
    char tool[28];
    char target[32];
    char action[56];
} activity_ring_slot_t;

_Static_assert(sizeof(activity_ring_slot_t) <= 400U,
               "activity ring slot must stay compact");

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/semphr.h"
#include "jetkvm_hid_input.h"
#include "jetkvm_memory_policy.h"
#include "jetkvm_ota.h"
#include "jetkvm_virtual_media.h"
#include "psa/crypto.h"
#define ACT_TEMP_ALLOC(sz) jetkvm_memory_policy_control_alloc(sz)
#define ACT_TEMP_FREE(p) jetkvm_memory_policy_control_free(p)
static portMUX_TYPE s_init_mux = portMUX_INITIALIZER_UNLOCKED;
static StaticSemaphore_t s_mutex_buf;
static SemaphoreHandle_t s_mutex;
static activity_ring_slot_t *s_ring;
static char *s_audit_buf;
static inline void act_lock(void)
{
    SemaphoreHandle_t m = __atomic_load_n(&s_mutex, __ATOMIC_ACQUIRE);
    if (__builtin_expect(m == NULL, 0)) {
        taskENTER_CRITICAL(&s_init_mux);
        if (s_mutex == NULL) {
            __atomic_store_n(&s_mutex,
                             xSemaphoreCreateMutexStatic(&s_mutex_buf),
                             __ATOMIC_RELEASE);
        }
        m = s_mutex;
        taskEXIT_CRITICAL(&s_init_mux);
    }
    (void)xSemaphoreTake(m, portMAX_DELAY);
    if (__builtin_expect(s_ring == NULL, 0)) {
        s_ring = jetkvm_memory_policy_control_alloc(
            WEBRTC_ACTIVITY_RING_CAP * sizeof(*s_ring));
        ESP_ERROR_CHECK(s_ring != NULL ? ESP_OK : ESP_ERR_NO_MEM);
        memset(s_ring, 0, WEBRTC_ACTIVITY_RING_CAP * sizeof(*s_ring));
    }
    if (__builtin_expect(s_audit_buf == NULL, 0)) {
        s_audit_buf = jetkvm_memory_policy_control_alloc(
            WEBRTC_ACTIVITY_AUDIT_BUF_CAP);
        ESP_ERROR_CHECK(s_audit_buf != NULL ? ESP_OK : ESP_ERR_NO_MEM);
        memset(s_audit_buf, 0, WEBRTC_ACTIVITY_AUDIT_BUF_CAP);
    }
}
static inline void act_unlock(void)
{
    (void)xSemaphoreGive(s_mutex);
}
#define ACT_LOCK() act_lock()
#define ACT_UNLOCK() act_unlock()
static uint64_t act_now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000LL);
}
static int64_t act_unix_sec(void)
{
    return (int64_t)time(NULL);
}
#else
#ifndef EXT_RAM_BSS_ATTR
#define EXT_RAM_BSS_ATTR
#endif
#define ACT_TEMP_ALLOC(sz) malloc(sz)
#define ACT_TEMP_FREE(p) free(p)
#define ACT_LOCK() ((void)0)
#define ACT_UNLOCK() ((void)0)
static uint64_t act_now_ms(void)
{
    return 0U;
}
static int64_t act_unix_sec(void)
{
    return 0;
}
#endif

_Static_assert(sizeof(webrtc_transport_activity_summary_t) <= 896U,
               "activity summary must stay compact");

static const char GENESIS_HASH[WEBRTC_ACTIVITY_HASH_HEX_CAP] =
    "0000000000000000000000000000000000000000000000000000000000000000";

typedef struct {
    bool used;
    char token_id[17];
    char mcp_client[WEBRTC_ACTIVITY_NAME_CAP];
    char model[WEBRTC_ACTIVITY_NAME_CAP];
    uint64_t last_ms;
} token_slot_t;

static EXT_RAM_BSS_ATTR token_slot_t s_tokens[WEBRTC_ACTIVITY_TOKEN_SLOTS];
#ifndef ESP_PLATFORM
static EXT_RAM_BSS_ATTR activity_ring_slot_t
    s_ring[WEBRTC_ACTIVITY_RING_CAP];
#endif

static const char *const k_kind_tbl[] = {
    "", "api", "mcp", "viewer", "control", "auth", "system"
};
static const char *const k_actor_type_tbl[] = {
    "", "agent", "person", "viewer", "system"
};
static const char *const k_outcome_tbl[] = {
    "", "ok", "denied", "busy", "error", "timeout", "canceled"
};
static const char *const k_role_tbl[] = {
    "", "view", "control", "admin", "local"
};
static const char *const k_source_tbl[] = {
    "", "lan", "tailscale", "local", "cloud", "usb"
};

static uint8_t act_enum_encode(const char *s,
                               const char *const *tbl,
                               size_t n)
{
    if (s == NULL || s[0] == '\0') {
        return 0U;
    }
    for (size_t i = 1U; i < n; ++i) {
        if (strcmp(s, tbl[i]) == 0) {
            return (uint8_t)i;
        }
    }
    return 0U;
}

static const char *act_enum_decode(uint8_t id,
                                   const char *const *tbl,
                                   size_t n)
{
    return (id < n) ? tbl[id] : "";
}

static int act_hex_nibble(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static bool act_hex_to_bin32(const char *hex, uint8_t out[32])
{
    if (hex == NULL || strlen(hex) != 64U) {
        return false;
    }
    for (size_t i = 0U; i < 32U; ++i) {
        int hi = act_hex_nibble(hex[i * 2U]);
        int lo = act_hex_nibble(hex[i * 2U + 1U]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

static void act_bin32_to_hex(const uint8_t in[32], char out[65])
{
    static const char hex_chars[] = "0123456789abcdef";
    for (size_t i = 0U; i < 32U; ++i) {
        out[i * 2U] = hex_chars[(in[i] >> 4) & 0x0FU];
        out[i * 2U + 1U] = hex_chars[in[i] & 0x0FU];
    }
    out[64] = '\0';
}

static void act_copy_trunc(char *dst, size_t dst_cap, const char *src)
{
    if (dst_cap == 0U) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_cap) {
        n = dst_cap - 1U;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void slot_from_event(activity_ring_slot_t *dst,
                            const webrtc_transport_activity_event_t *src)
{
    memset(dst, 0, sizeof(*dst));
    dst->seq = src->seq;
    dst->call_id = src->call_id;
    dst->at_ms = src->at_ms;
    dst->unix_sec = src->unix_sec;
    dst->dur_ms = src->dur_ms;
    dst->req_bytes = src->req_bytes;
    dst->resp_bytes = src->resp_bytes;
    dst->dropped_before = src->dropped_before;
    dst->status = src->status;
    uint8_t flags = 0U;
    if (src->in_flight) {
        flags |= ACT_SLOT_FLAG_IN_FLIGHT;
    }
    if (src->is_input) {
        flags |= ACT_SLOT_FLAG_IS_INPUT;
    }
    if (src->from_sd) {
        flags |= ACT_SLOT_FLAG_FROM_SD;
    }
    if (act_hex_to_bin32(src->prev_hash, dst->prev_hash)) {
        flags |= ACT_SLOT_FLAG_HAS_PREV_HASH;
    }
    if (act_hex_to_bin32(src->hash, dst->hash)) {
        flags |= ACT_SLOT_FLAG_HAS_HASH;
    }
    dst->flags = flags;
    dst->kind_id = act_enum_encode(src->kind, k_kind_tbl,
                                   sizeof(k_kind_tbl) / sizeof(k_kind_tbl[0]));
    dst->actor_type_id = act_enum_encode(
        src->actor_type, k_actor_type_tbl,
        sizeof(k_actor_type_tbl) / sizeof(k_actor_type_tbl[0]));
    dst->outcome_id = act_enum_encode(
        src->outcome, k_outcome_tbl,
        sizeof(k_outcome_tbl) / sizeof(k_outcome_tbl[0]));
    dst->role_id = act_enum_encode(src->role, k_role_tbl,
                                   sizeof(k_role_tbl) / sizeof(k_role_tbl[0]));
    dst->source_id = act_enum_encode(
        src->source, k_source_tbl,
        sizeof(k_source_tbl) / sizeof(k_source_tbl[0]));
    act_copy_trunc(dst->token, sizeof(dst->token), src->token);
    act_copy_trunc(dst->agent, sizeof(dst->agent), src->agent);
    act_copy_trunc(dst->model, sizeof(dst->model), src->model);
    act_copy_trunc(dst->client, sizeof(dst->client), src->client);
    act_copy_trunc(dst->mcp_client, sizeof(dst->mcp_client), src->mcp_client);
    act_copy_trunc(dst->peer, sizeof(dst->peer), src->peer);
    act_copy_trunc(dst->tool, sizeof(dst->tool), src->tool);
    act_copy_trunc(dst->target, sizeof(dst->target), src->target);
    act_copy_trunc(dst->action, sizeof(dst->action), src->action);
}

static void slot_to_event(const activity_ring_slot_t *src,
                          webrtc_transport_activity_event_t *dst)
{
    memset(dst, 0, sizeof(*dst));
    dst->seq = src->seq;
    dst->call_id = src->call_id;
    dst->at_ms = src->at_ms;
    dst->unix_sec = src->unix_sec;
    dst->in_flight = (src->flags & ACT_SLOT_FLAG_IN_FLIGHT) != 0U;
    dst->is_input = (src->flags & ACT_SLOT_FLAG_IS_INPUT) != 0U;
    dst->from_sd = (src->flags & ACT_SLOT_FLAG_FROM_SD) != 0U;
    dst->status = src->status;
    dst->dur_ms = src->dur_ms;
    dst->req_bytes = src->req_bytes;
    dst->resp_bytes = src->resp_bytes;
    dst->dropped_before = src->dropped_before;
    act_copy_trunc(dst->kind, sizeof(dst->kind),
                   act_enum_decode(src->kind_id, k_kind_tbl,
                                   sizeof(k_kind_tbl) / sizeof(k_kind_tbl[0])));
    act_copy_trunc(
        dst->actor_type, sizeof(dst->actor_type),
        act_enum_decode(src->actor_type_id, k_actor_type_tbl,
                        sizeof(k_actor_type_tbl) / sizeof(k_actor_type_tbl[0])));
    act_copy_trunc(
        dst->outcome, sizeof(dst->outcome),
        act_enum_decode(src->outcome_id, k_outcome_tbl,
                        sizeof(k_outcome_tbl) / sizeof(k_outcome_tbl[0])));
    act_copy_trunc(dst->role, sizeof(dst->role),
                   act_enum_decode(src->role_id, k_role_tbl,
                                   sizeof(k_role_tbl) / sizeof(k_role_tbl[0])));
    act_copy_trunc(
        dst->source, sizeof(dst->source),
        act_enum_decode(src->source_id, k_source_tbl,
                        sizeof(k_source_tbl) / sizeof(k_source_tbl[0])));
    act_copy_trunc(dst->token, sizeof(dst->token), src->token);
    act_copy_trunc(dst->agent, sizeof(dst->agent), src->agent);
    act_copy_trunc(dst->model, sizeof(dst->model), src->model);
    act_copy_trunc(dst->client, sizeof(dst->client), src->client);
    act_copy_trunc(dst->mcp_client, sizeof(dst->mcp_client), src->mcp_client);
    act_copy_trunc(dst->peer, sizeof(dst->peer), src->peer);
    act_copy_trunc(dst->tool, sizeof(dst->tool), src->tool);
    act_copy_trunc(dst->target, sizeof(dst->target), src->target);
    act_copy_trunc(dst->action, sizeof(dst->action), src->action);
    if ((src->flags & ACT_SLOT_FLAG_HAS_PREV_HASH) != 0U) {
        act_bin32_to_hex(src->prev_hash, dst->prev_hash);
    }
    if ((src->flags & ACT_SLOT_FLAG_HAS_HASH) != 0U) {
        act_bin32_to_hex(src->hash, dst->hash);
    }
}
static EXT_RAM_BSS_ATTR webrtc_transport_activity_actor_stats_t
    s_actors[WEBRTC_ACTIVITY_ACTOR_CAP];
static EXT_RAM_BSS_ATTR webrtc_transport_net_sample_t
    s_series_60s[WEBRTC_ACTIVITY_SERIES_60S_CAP];
static EXT_RAM_BSS_ATTR webrtc_transport_net_minute_t
    s_series_60m[WEBRTC_ACTIVITY_SERIES_60M_CAP];
#ifndef ESP_PLATFORM
static EXT_RAM_BSS_ATTR char s_audit_buf[WEBRTC_ACTIVITY_AUDIT_BUF_CAP];
#endif
static EXT_RAM_BSS_ATTR char s_audit_line_buf[1536];

static size_t s_ring_head;
static size_t s_ring_count;
static uint32_t s_in_flight_count;
static uint32_t s_next_seq = 1U;
static uint32_t s_next_call_id = 1U;
static char s_chain_hash[WEBRTC_ACTIVITY_HASH_HEX_CAP];
static bool s_chain_initialized;
static bool s_hydrated;

static size_t s_series_60s_head;
static size_t s_series_60s_count;
static size_t s_series_60m_head;
static size_t s_series_60m_count;
static uint64_t s_minute_start_ms;
static webrtc_transport_net_minute_t s_cur_minute;

static webrtc_transport_activity_totals_t s_totals;
static uint32_t s_dropped_since_last_line;
static uint64_t s_last_auth_denied_ms;
static uint64_t s_last_busy_503_ms;
static uint64_t s_last_role_denied_ms;

static bool s_viewer_connected;
static char s_viewer_source[WEBRTC_ACTIVITY_SOURCE_CAP];
static char s_viewer_peer[WEBRTC_ACTIVITY_NAME_CAP];
static uint64_t s_viewer_connected_at_ms;
static bool s_viewer_connected_atomic;
static uint32_t s_kvm_calls_in_flight;
static uint32_t s_last_kvm_interact_ms32;

static uint64_t s_udp_tx_bytes;
static uint64_t s_udp_rx_bytes;
static uint64_t s_api_tx_bytes;
static uint64_t s_api_rx_bytes;

static uint64_t s_last_rate_ms;
static uint64_t s_last_udp_tx;
static uint64_t s_last_udp_rx;
static uint64_t s_last_api_tx;
static uint64_t s_last_api_rx;
static uint32_t s_tx_bps;
static uint32_t s_rx_bps;
static uint32_t s_udp_tx_bps;
static uint32_t s_udp_rx_bps;
static uint32_t s_api_tx_bps;
static uint32_t s_api_rx_bps;

static size_t s_audit_len;
static bool s_sd_card_available;
static uint64_t s_sd_file_bytes;
static uint32_t s_sd_flushed_lines;
static uint8_t s_sd_segments;

#ifndef ESP_PLATFORM
static inline uint32_t rotr32(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32U - n));
}

static void sha256_transform(uint32_t st[8], const uint8_t block[64])
{
    static const uint32_t K[64] = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
        0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
        0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
        0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
        0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
        0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
        0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
        0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
        0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
        0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
        0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
        0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U,
    };
    uint32_t w[64];
    for (unsigned i = 0U; i < 16U; ++i) {
        w[i] = ((uint32_t)block[i * 4U] << 24) |
               ((uint32_t)block[i * 4U + 1U] << 16) |
               ((uint32_t)block[i * 4U + 2U] << 8) |
               ((uint32_t)block[i * 4U + 3U]);
    }
    for (unsigned i = 16U; i < 64U; ++i) {
        uint32_t s0 = rotr32(w[i - 15U], 7U) ^ rotr32(w[i - 15U], 18U) ^
                      (w[i - 15U] >> 3U);
        uint32_t s1 = rotr32(w[i - 2U], 17U) ^ rotr32(w[i - 2U], 19U) ^
                      (w[i - 2U] >> 10U);
        w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
    }
    uint32_t a = st[0], b = st[1], c = st[2], d = st[3];
    uint32_t e = st[4], f = st[5], g = st[6], h = st[7];
    for (unsigned i = 0U; i < 64U; ++i) {
        uint32_t S1 = rotr32(e, 6U) ^ rotr32(e, 11U) ^ rotr32(e, 25U);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = rotr32(a, 2U) ^ rotr32(a, 13U) ^ rotr32(a, 22U);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }
    st[0] += a;
    st[1] += b;
    st[2] += c;
    st[3] += d;
    st[4] += e;
    st[5] += f;
    st[6] += g;
    st[7] += h;
}
#endif

void webrtc_activity_sha256_hex(const void *data, size_t len,
                                char hex_out[WEBRTC_ACTIVITY_HASH_HEX_CAP])
{
    static const char HEX[] = "0123456789abcdef";
#ifdef ESP_PLATFORM
    uint8_t digest[32];
    size_t written = 0U;
    static const uint8_t empty_byte = 0U;
    const uint8_t *in_ptr =
        (data != NULL && len > 0U) ? (const uint8_t *)data : &empty_byte;
    if (psa_hash_compute(PSA_ALG_SHA_256, in_ptr, len, digest, sizeof(digest),
                         &written) == PSA_SUCCESS &&
        written == sizeof(digest)) {
        for (unsigned i = 0U; i < 32U; ++i) {
            hex_out[i * 2U] = HEX[(digest[i] >> 4U) & 0xfU];
            hex_out[i * 2U + 1U] = HEX[digest[i] & 0xfU];
        }
        hex_out[64] = '\0';
        return;
    }
    memset(hex_out, '0', 64U);
    hex_out[64] = '\0';
#else
    uint32_t st[8] = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U,
    };
    const uint8_t *src = (const uint8_t *)data;
    uint8_t tail[128];
    size_t pos = 0U;
    while (pos + 64U <= len) {
        sha256_transform(st, src + pos);
        pos += 64U;
    }
    size_t rem = len - pos;
    memset(tail, 0, sizeof(tail));
    if (rem > 0U && src != NULL) {
        memcpy(tail, src + pos, rem);
    }
    tail[rem] = 0x80U;
    size_t pad_len = (rem < 56U) ? 64U : 128U;
    uint64_t bit_len = (uint64_t)len * 8ULL;
    for (unsigned i = 0U; i < 8U; ++i) {
        tail[pad_len - 1U - i] = (uint8_t)(bit_len >> (i * 8U));
    }
    sha256_transform(st, tail);
    if (pad_len == 128U) {
        sha256_transform(st, tail + 64U);
    }
    for (unsigned i = 0U; i < 8U; ++i) {
        for (unsigned j = 0U; j < 8U; ++j) {
            hex_out[i * 8U + j] = HEX[(st[i] >> (28U - j * 4U)) & 0xfU];
        }
    }
    hex_out[64] = '\0';
#endif
}

static void ensure_chain_init_locked(void)
{
    if (!s_chain_initialized) {
        memcpy(s_chain_hash, GENESIS_HASH, sizeof(s_chain_hash));
        s_chain_initialized = true;
    }
}

static void sanitize_copy(const char *src, char *dst, size_t cap)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (src == NULL) {
        return;
    }
    while (*src != '\0' && (unsigned char)*src <= 0x20U) {
        ++src;
    }
    size_t len = 0U;
    while (*src != '\0' && len + 1U < cap) {
        unsigned char c = (unsigned char)*src++;
        if (c < 0x20U || c == 0x7fU) {
            c = ' ';
        }
        dst[len++] = (char)c;
    }
    while (len > 0U && dst[len - 1U] == ' ') {
        --len;
    }
    dst[len] = '\0';
}

static bool contains_ci(const char *haystack, const char *needle)
{
    if (haystack == NULL || needle == NULL || *needle == '\0') {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; ++p) {
        size_t i = 0U;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) ==
                   tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

static bool ascii_prefix_ieq(const char *s, const char *prefix)
{
    if (s == NULL || prefix == NULL) {
        return false;
    }
    while (*prefix != '\0') {
        if (*s == '\0') {
            return false;
        }
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) {
            return false;
        }
        ++s;
        ++prefix;
    }
    return true;
}

void webrtc_activity_infer_ua(const char *ua, char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return;
    }
    out[0] = '\0';
    if (ua == NULL || ua[0] == '\0') {
        return;
    }
    if (ascii_prefix_ieq(ua, "JetKVMCommandCenter") ||
        ascii_prefix_ieq(ua, "JetKVM-Command-Center")) {
        sanitize_copy("jetkvm-command-center", out, cap);
    } else if (ascii_prefix_ieq(ua, "jetkvm-desk-hub")) {
        sanitize_copy("jetkvm-desk-hub", out, cap);
    } else if (ascii_prefix_ieq(ua, "jetkvm-menubar")) {
        sanitize_copy("jetkvm-menubar", out, cap);
    } else if (contains_ci(ua, "antigravity")) {
        sanitize_copy("Antigravity", out, cap);
    } else if (contains_ci(ua, "claude-code") || contains_ci(ua, "claude")) {
        sanitize_copy("Claude Code", out, cap);
    } else if (contains_ci(ua, "codex")) {
        sanitize_copy("Codex", out, cap);
    } else if (contains_ci(ua, "cursor")) {
        sanitize_copy("Cursor", out, cap);
    } else if (contains_ci(ua, "windsurf")) {
        sanitize_copy("Windsurf", out, cap);
    }
}

static token_slot_t *find_or_alloc_token_locked(const char *token_id,
                                                uint64_t now_ms)
{
    if (token_id == NULL || token_id[0] == '\0') {
        return NULL;
    }
    token_slot_t *empty = NULL;
    token_slot_t *oldest = &s_tokens[0];
    for (size_t i = 0U; i < WEBRTC_ACTIVITY_TOKEN_SLOTS; ++i) {
        if (s_tokens[i].used && strcmp(s_tokens[i].token_id, token_id) == 0) {
            return &s_tokens[i];
        }
        if (!s_tokens[i].used && empty == NULL) {
            empty = &s_tokens[i];
        }
        if (s_tokens[i].last_ms < oldest->last_ms) {
            oldest = &s_tokens[i];
        }
    }
    token_slot_t *slot = empty != NULL ? empty : oldest;
    memset(slot, 0, sizeof(*slot));
    slot->used = true;
    sanitize_copy(token_id, slot->token_id, sizeof(slot->token_id));
    slot->last_ms = now_ms;
    return slot;
}

static const token_slot_t *find_token_locked(const char *token_id)
{
    if (token_id == NULL || token_id[0] == '\0') {
        return NULL;
    }
    for (size_t i = 0U; i < WEBRTC_ACTIVITY_TOKEN_SLOTS; ++i) {
        if (s_tokens[i].used && strcmp(s_tokens[i].token_id, token_id) == 0) {
            return &s_tokens[i];
        }
    }
    return NULL;
}

static size_t append_json_escaped(char *dst, size_t cap, size_t pos,
                                  const char *src)
{
    if (src == NULL) {
        return pos;
    }
    for (const char *p = src; *p != '\0'; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '"' || c == '\\') {
            if (pos + 2U >= cap) {
                break;
            }
            dst[pos++] = '\\';
            dst[pos++] = (char)c;
        } else if (c >= 0x20U && c != 0x7fU) {
            if (pos + 1U >= cap) {
                break;
            }
            dst[pos++] = (char)c;
        }
    }
    if (pos < cap) {
        dst[pos] = '\0';
    }
    return pos;
}

static size_t append_json_field(char *dst, size_t cap, size_t pos,
                                const char *key, const char *val, bool comma)
{
    int n = snprintf(dst + pos, cap > pos ? cap - pos : 0U, "%s\"%s\":\"",
                     comma ? "," : "", key);
    if (n < 0 || pos + (size_t)n >= cap) {
        return cap;
    }
    pos += (size_t)n;
    pos = append_json_escaped(dst, cap, pos, val);
    if (pos + 1U >= cap) {
        return cap;
    }
    dst[pos++] = '"';
    dst[pos] = '\0';
    return pos;
}

static bool is_background_daemon_event(
    const webrtc_transport_activity_event_t *ev);

static void update_stats_locked(const webrtc_transport_activity_event_t *ev)
{
    bool is_person = strcmp(ev->actor_type, "person") == 0;
    bool is_agent = strcmp(ev->actor_type, "agent") == 0;
    bool is_denied = strcmp(ev->outcome, "denied") == 0;
    bool is_busy = strcmp(ev->outcome, "busy") == 0;
    bool is_err = strcmp(ev->outcome, "error") == 0;
    bool is_ok = !is_denied && !is_busy && !is_err;

    if (is_person) {
        if (strcmp(ev->kind, "viewer") == 0 &&
            strstr(ev->action, "connected") != NULL &&
            strstr(ev->action, "disconnected") == NULL) {
            ++s_totals.person_sessions;
        } else if (strcmp(ev->kind, "control") == 0 && ev->is_input) {
            ++s_totals.person_control_takes;
        }
    } else if (is_agent && !is_background_daemon_event(ev)) {
        ++s_totals.agent_calls;
        if (ev->is_input) {
            ++s_totals.agent_input_calls;
        } else {
            ++s_totals.agent_view_calls;
        }
        ++s_cur_minute.mcp_calls;
    }
    if (is_denied) {
        ++s_totals.denied_calls;
        ++s_cur_minute.denied_calls;
    } else if (is_busy) {
        ++s_totals.busy_calls;
    } else if (is_err) {
        ++s_totals.error_calls;
    }

    if (!is_person && !is_agent) {
        return;
    }
    if (is_agent && (is_denied || is_busy) && ev->token[0] == '\0') {
        return;
    }
    const char *a_name = ev->agent[0] != '\0' ? ev->agent :
                         (ev->token[0] != '\0' ? ev->token : "Unknown");
    webrtc_transport_activity_actor_stats_t *match = NULL;
    webrtc_transport_activity_actor_stats_t *empty = NULL;
    webrtc_transport_activity_actor_stats_t *oldest = &s_actors[0];
    for (size_t i = 0U; i < WEBRTC_ACTIVITY_ACTOR_CAP; ++i) {
        if (s_actors[i].used &&
            strcmp(s_actors[i].actor_type, ev->actor_type) == 0 &&
            strcmp(s_actors[i].agent, a_name) == 0 &&
            strcmp(s_actors[i].model, ev->model) == 0 &&
            strcmp(s_actors[i].token, ev->token) == 0) {
            match = &s_actors[i];
            break;
        }
        if (!s_actors[i].used && empty == NULL) {
            empty = &s_actors[i];
        }
        if (s_actors[i].last_unix_sec < oldest->last_unix_sec) {
            oldest = &s_actors[i];
        }
    }
    if (match == NULL) {
        match = empty != NULL ? empty : oldest;
        memset(match, 0, sizeof(*match));
        match->used = true;
        sanitize_copy(ev->actor_type, match->actor_type,
                      sizeof(match->actor_type));
        sanitize_copy(a_name, match->agent, sizeof(match->agent));
        sanitize_copy(ev->model, match->model, sizeof(match->model));
        sanitize_copy(ev->token, match->token, sizeof(match->token));
        sanitize_copy(ev->role, match->role, sizeof(match->role));
    }
    if (ev->source[0] != '\0') {
        sanitize_copy(ev->source, match->source, sizeof(match->source));
    }
    if (ev->role[0] != '\0') {
        sanitize_copy(ev->role, match->role, sizeof(match->role));
    }
    ++match->calls;
    if (is_ok) {
        ++match->ok_calls;
    } else if (is_denied) {
        ++match->denied_calls;
    } else {
        ++match->error_calls;
    }
    if (ev->is_input) {
        ++match->input_calls;
    } else {
        ++match->view_calls;
    }
    match->req_bytes += ev->req_bytes;
    match->resp_bytes += ev->resp_bytes;
    match->total_dur_ms += ev->dur_ms;
    if (ev->dur_ms > match->max_dur_ms) {
        match->max_dur_ms = ev->dur_ms;
    }
    match->last_unix_sec = ev->unix_sec;
}

static void queue_audit_line_locked(webrtc_transport_activity_event_t *ev)
{
    ensure_chain_init_locked();
    uint32_t assigned_seq = ev->seq;
    if (assigned_seq == 0U) {
        assigned_seq = s_next_seq;
        if (assigned_seq == 0U) {
            assigned_seq = 1U;
        }
    }
    ev->dropped_before = s_dropped_since_last_line;
    memcpy(ev->prev_hash, s_chain_hash, sizeof(ev->prev_hash));

    char *line = s_audit_line_buf;
    const size_t line_cap = sizeof(s_audit_line_buf);
    int n = snprintf(
        line, line_cap,
        "{\"v\":2,\"seq\":%" PRIu32 ",\"ts\":%" PRId64 ",\"uptimeMs\":%" PRIu64
        ",\"status\":%u,\"durMs\":%" PRIu32 ",\"reqBytes\":%" PRIu32
        ",\"respBytes\":%" PRIu32 ",\"dropped\":%" PRIu32 ",\"input\":%s",
        assigned_seq, ev->unix_sec, ev->at_ms, (unsigned)ev->status, ev->dur_ms,
        ev->req_bytes, ev->resp_bytes, ev->dropped_before,
        ev->is_input ? "true" : "false");
    if (n < 0 || (size_t)n >= line_cap) {
        ++s_totals.dropped_audit_lines;
        ++s_dropped_since_last_line;
        return;
    }
    size_t pos = (size_t)n;
    pos = append_json_field(line, line_cap, pos, "kind", ev->kind, true);
    pos = append_json_field(line, line_cap, pos, "actorType",
                            ev->actor_type, true);
    pos = append_json_field(line, line_cap, pos, "outcome", ev->outcome,
                            true);
    pos = append_json_field(line, line_cap, pos, "agent", ev->agent, true);
    pos = append_json_field(line, line_cap, pos, "model", ev->model, true);
    pos = append_json_field(line, line_cap, pos, "token", ev->token, true);
    pos = append_json_field(line, line_cap, pos, "client", ev->client,
                            true);
    pos = append_json_field(line, line_cap, pos, "mcp", ev->mcp_client,
                            true);
    pos = append_json_field(line, line_cap, pos, "role", ev->role, true);
    pos = append_json_field(line, line_cap, pos, "source", ev->source,
                            true);
    pos = append_json_field(line, line_cap, pos, "peer", ev->peer, true);
    pos = append_json_field(line, line_cap, pos, "tool", ev->tool, true);
    pos = append_json_field(line, line_cap, pos, "target", ev->target,
                            true);
    pos = append_json_field(line, line_cap, pos, "action", ev->action,
                            true);
    pos = append_json_field(line, line_cap, pos, "prevHash", ev->prev_hash,
                            true);
    if (pos + 80U >= line_cap) {
        ++s_totals.dropped_audit_lines;
        ++s_dropped_since_last_line;
        return;
    }

    char computed_hash[WEBRTC_ACTIVITY_HASH_HEX_CAP];
    webrtc_activity_sha256_hex(line, pos, computed_hash);

    n = snprintf(line + pos, line_cap - pos, ",\"hash\":\"%s\"}\n",
                 computed_hash);
    if (n < 0 || pos + (size_t)n >= line_cap) {
        ++s_totals.dropped_audit_lines;
        ++s_dropped_since_last_line;
        return;
    }
    pos += (size_t)n;
    if (pos >= WEBRTC_ACTIVITY_AUDIT_BUF_CAP ||
        s_audit_len + pos > WEBRTC_ACTIVITY_AUDIT_BUF_CAP) {
        ++s_totals.dropped_audit_lines;
        ++s_dropped_since_last_line;
        return;
    }
    if (ev->seq == 0U) {
        ev->seq = assigned_seq;
        s_next_seq = assigned_seq + 1U;
        if (s_next_seq == 0U) {
            s_next_seq = 1U;
        }
    }
    memcpy(ev->hash, computed_hash, sizeof(ev->hash));
    memcpy(s_chain_hash, computed_hash, sizeof(s_chain_hash));
    s_dropped_since_last_line = 0U;
    memcpy(s_audit_buf + s_audit_len, line, pos);
    s_audit_len += pos;
}

void webrtc_activity_reset(void)
{
    ACT_LOCK();
    memset(s_tokens, 0, sizeof(s_tokens));
    memset(s_ring, 0, WEBRTC_ACTIVITY_RING_CAP * sizeof(*s_ring));
    memset(s_actors, 0, sizeof(s_actors));
    memset(s_series_60s, 0, sizeof(s_series_60s));
    memset(s_series_60m, 0, sizeof(s_series_60m));
    memset(&s_cur_minute, 0, sizeof(s_cur_minute));
    memset(&s_totals, 0, sizeof(s_totals));
    s_ring_head = 0U;
    s_ring_count = 0U;
    s_in_flight_count = 0U;
    s_next_seq = 1U;
    s_next_call_id = 1U;
    memcpy(s_chain_hash, GENESIS_HASH, sizeof(s_chain_hash));
    s_chain_initialized = true;
    s_hydrated = false;
    s_series_60s_head = 0U;
    s_series_60s_count = 0U;
    s_series_60m_head = 0U;
    s_series_60m_count = 0U;
    s_minute_start_ms = 0U;
    s_dropped_since_last_line = 0U;
    s_last_auth_denied_ms = 0U;
    s_last_busy_503_ms = 0U;
    s_last_role_denied_ms = 0U;
    s_viewer_connected = false;
    s_viewer_source[0] = '\0';
    s_viewer_peer[0] = '\0';
    s_viewer_connected_at_ms = 0U;
    __atomic_store_n(&s_viewer_connected_atomic, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_kvm_calls_in_flight, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_last_kvm_interact_ms32, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_udp_tx_bytes, 0U, __ATOMIC_RELAXED);
    __atomic_store_n(&s_udp_rx_bytes, 0U, __ATOMIC_RELAXED);
    __atomic_store_n(&s_api_tx_bytes, 0U, __ATOMIC_RELAXED);
    __atomic_store_n(&s_api_rx_bytes, 0U, __ATOMIC_RELAXED);
    s_last_rate_ms = 0U;
    s_last_udp_tx = 0U;
    s_last_udp_rx = 0U;
    s_last_api_tx = 0U;
    s_last_api_rx = 0U;
    s_tx_bps = 0U;
    s_rx_bps = 0U;
    s_udp_tx_bps = 0U;
    s_udp_rx_bps = 0U;
    s_api_tx_bps = 0U;
    s_api_rx_bps = 0U;
    s_audit_len = 0U;
    s_sd_card_available = false;
    s_sd_file_bytes = 0U;
    s_sd_flushed_lines = 0U;
    s_sd_segments = 0U;
    ACT_UNLOCK();
}

void webrtc_activity_note_mcp_initialize(const char *token_id,
                                         const char *client_name,
                                         const char *client_version,
                                         const char *model,
                                         uint64_t now_ms)
{
    (void)client_version;
    char clean_name[WEBRTC_ACTIVITY_NAME_CAP];
    char clean_model[WEBRTC_ACTIVITY_NAME_CAP];
    sanitize_copy(client_name, clean_name, sizeof(clean_name));
    sanitize_copy(model, clean_model, sizeof(clean_model));

    ACT_LOCK();
    token_slot_t *slot = find_or_alloc_token_locked(token_id, now_ms);
    if (slot != NULL) {
        slot->last_ms = now_ms;
        if (clean_name[0] != '\0') {
            memcpy(slot->mcp_client, clean_name, sizeof(slot->mcp_client));
        }
        if (clean_model[0] != '\0') {
            memcpy(slot->model, clean_model, sizeof(slot->model));
        }
    }
    ACT_UNLOCK();
}

static void resolve_actor_locked(const webrtc_activity_actor_input_t *in,
                                 webrtc_activity_actor_t *out,
                                 uint64_t now_ms)
{
    memset(out, 0, sizeof(*out));
    if (in == NULL) {
        return;
    }
    char hdr_agent[WEBRTC_ACTIVITY_NAME_CAP];
    char hdr_model[WEBRTC_ACTIVITY_NAME_CAP];
    char ua_agent[WEBRTC_ACTIVITY_NAME_CAP];
    char tok_name[WEBRTC_ACTIVITY_NAME_CAP];
    sanitize_copy(in->header_agent, hdr_agent, sizeof(hdr_agent));
    sanitize_copy(in->header_model, hdr_model, sizeof(hdr_model));
    webrtc_activity_infer_ua(in->header_ua, ua_agent, sizeof(ua_agent));
    sanitize_copy(in->token_name, tok_name, sizeof(tok_name));

    if (hdr_model[0] != '\0' && in->token_id != NULL &&
        in->token_id[0] != '\0') {
        token_slot_t *slot = find_or_alloc_token_locked(in->token_id, now_ms);
        if (slot != NULL) {
            slot->last_ms = now_ms;
            memcpy(slot->model, hdr_model, sizeof(slot->model));
        }
    }

    const token_slot_t *slot = find_token_locked(in->token_id);
    if (slot != NULL && slot->mcp_client[0] != '\0') {
        memcpy(out->mcp_client, slot->mcp_client, sizeof(out->mcp_client));
    }

    if (hdr_agent[0] != '\0') {
        memcpy(out->agent, hdr_agent, sizeof(out->agent));
    } else if (out->mcp_client[0] != '\0') {
        memcpy(out->agent, out->mcp_client, sizeof(out->agent));
    } else if (ua_agent[0] != '\0') {
        memcpy(out->agent, ua_agent, sizeof(out->agent));
    } else if (tok_name[0] != '\0') {
        memcpy(out->agent, tok_name, sizeof(out->agent));
    }

    if (hdr_model[0] != '\0') {
        memcpy(out->model, hdr_model, sizeof(out->model));
    } else if (slot != NULL && slot->model[0] != '\0') {
        memcpy(out->model, slot->model, sizeof(out->model));
    }
}

void webrtc_activity_resolve_actor(const webrtc_activity_actor_input_t *in,
                                   webrtc_activity_actor_t *out,
                                   uint64_t now_ms)
{
    if (out == NULL) {
        return;
    }
    ACT_LOCK();
    resolve_actor_locked(in, out, now_ms);
    ACT_UNLOCK();
}

static uint32_t insert_event_locked(const webrtc_activity_record_t *rec,
                                    webrtc_activity_actor_t *actor_out,
                                    bool finalize_now)
{
    webrtc_activity_actor_input_t actor_in = {
        .token_id = rec->token_id,
        .token_name = rec->token_name,
        .header_agent = rec->header_agent,
        .header_model = rec->header_model,
        .header_ua = rec->header_ua,
    };
    webrtc_activity_actor_t actor = { 0 };
    resolve_actor_locked(&actor_in, &actor, rec->now_ms);

    uint32_t cid = s_next_call_id++;
    if (cid == 0U) {
        cid = s_next_call_id++;
    }
    activity_ring_slot_t *ring_slot = &s_ring[s_ring_head];
    if (s_ring_count == WEBRTC_ACTIVITY_RING_CAP &&
        (ring_slot->flags & ACT_SLOT_FLAG_IN_FLIGHT) != 0U &&
        s_in_flight_count > 0U) {
        --s_in_flight_count;
    }
    webrtc_transport_activity_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.seq = 0U;
    ev.call_id = cid;
    ev.at_ms = rec->now_ms;
    ev.unix_sec = rec->unix_sec;
    ev.is_input = rec->is_input;
    ev.in_flight = finalize_now ? false : rec->in_flight;
    if (ev.in_flight) {
        ++s_in_flight_count;
    }
    ev.from_sd = false;
    ev.status = rec->status != 0U ? rec->status : 200U;
    ev.dur_ms = rec->dur_ms;
    ev.req_bytes = rec->req_bytes;
    ev.resp_bytes = rec->resp_bytes;
    sanitize_copy(rec->kind != NULL && rec->kind[0] != '\0' ?
                      rec->kind :
                      (rec->client != NULL && strcmp(rec->client, "mcp") == 0 ?
                           "mcp" :
                           "api"),
                  ev.kind, sizeof(ev.kind));
    sanitize_copy(rec->actor_type != NULL && rec->actor_type[0] != '\0' ?
                      rec->actor_type :
                      "agent",
                  ev.actor_type, sizeof(ev.actor_type));
    sanitize_copy(rec->outcome != NULL && rec->outcome[0] != '\0' ?
                      rec->outcome :
                      "ok",
                  ev.outcome, sizeof(ev.outcome));
    sanitize_copy(rec->token_name, ev.token, sizeof(ev.token));
    memcpy(ev.agent, actor.agent, sizeof(ev.agent));
    memcpy(ev.model, actor.model, sizeof(ev.model));
    sanitize_copy(rec->client, ev.client, sizeof(ev.client));
    memcpy(ev.mcp_client, actor.mcp_client, sizeof(ev.mcp_client));
    sanitize_copy(rec->role, ev.role, sizeof(ev.role));
    sanitize_copy(rec->source, ev.source, sizeof(ev.source));
    sanitize_copy(rec->peer, ev.peer, sizeof(ev.peer));
    sanitize_copy(rec->tool, ev.tool, sizeof(ev.tool));
    sanitize_copy(rec->target, ev.target, sizeof(ev.target));
    sanitize_copy(rec->action, ev.action, sizeof(ev.action));

    if (finalize_now) {
        update_stats_locked(&ev);
        queue_audit_line_locked(&ev);
    }
    slot_from_event(ring_slot, &ev);
    s_ring_head = (s_ring_head + 1U) % WEBRTC_ACTIVITY_RING_CAP;
    if (s_ring_count < WEBRTC_ACTIVITY_RING_CAP) {
        ++s_ring_count;
    }
    if (!ev.from_sd &&
        (ev.is_input ||
         (strcmp(ev.actor_type, "person") == 0 &&
          strcmp(ev.kind, "control") == 0) ||
         (strcmp(ev.actor_type, "agent") == 0 &&
          strcmp(ev.outcome, "ok") == 0 &&
          !is_background_daemon_event(&ev)))) {
        webrtc_activity_note_kvm_interaction(rec->now_ms);
    }
    if (actor_out != NULL) {
        *actor_out = actor;
    }
    return (finalize_now && ev.seq != 0U) ? ev.seq : cid;
}

uint32_t webrtc_activity_record(const webrtc_activity_record_t *rec,
                                webrtc_activity_actor_t *resolved_out)
{
    if (rec == NULL) {
        return 0U;
    }
    ACT_LOCK();
    uint32_t seq = insert_event_locked(rec, resolved_out, true);
    ACT_UNLOCK();
    return seq;
}

uint32_t webrtc_activity_begin_call(const webrtc_activity_record_t *rec,
                                    webrtc_activity_actor_t *resolved_out)
{
    if (rec == NULL) {
        return 0U;
    }
    ACT_LOCK();
    uint32_t seq = insert_event_locked(rec, resolved_out, false);
    ACT_UNLOCK();
    return seq;
}

void webrtc_activity_finish_call(uint32_t seq,
                                 uint64_t now_ms,
                                 uint32_t dur_ms,
                                 uint32_t req_bytes,
                                 uint32_t resp_bytes,
                                 uint16_t status,
                                 const char *outcome,
                                 const char *tool_override,
                                 const char *target_override,
                                 const char *action_override)
{
    if (seq == 0U) {
        return;
    }
    ACT_LOCK();
    for (size_t i = 0U; i < s_ring_count; ++i) {
        size_t idx = (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - 1U - i) %
                     WEBRTC_ACTIVITY_RING_CAP;
        if (s_ring[idx].call_id == seq) {
            webrtc_transport_activity_event_t ev;
            slot_to_event(&s_ring[idx], &ev);
            if (ev.in_flight && s_in_flight_count > 0U) {
                --s_in_flight_count;
            }
            ev.in_flight = false;
            if (now_ms > 0U) {
                ev.at_ms = now_ms;
            }
            int64_t u = act_unix_sec();
            if (u > 0) {
                ev.unix_sec = u;
            }
            ev.dur_ms = dur_ms;
            if (req_bytes > 0U) {
                ev.req_bytes = req_bytes;
            }
            if (resp_bytes > 0U) {
                ev.resp_bytes = resp_bytes;
            }
            if (status != 0U) {
                ev.status = status;
            }
            if (outcome != NULL && outcome[0] != '\0') {
                sanitize_copy(outcome, ev.outcome, sizeof(ev.outcome));
            }
            if (tool_override != NULL && tool_override[0] != '\0') {
                sanitize_copy(tool_override, ev.tool, sizeof(ev.tool));
            }
            if (target_override != NULL && target_override[0] != '\0') {
                sanitize_copy(target_override, ev.target, sizeof(ev.target));
            }
            if (action_override != NULL && action_override[0] != '\0') {
                sanitize_copy(action_override, ev.action, sizeof(ev.action));
            }
            if (ev.hash[0] == '\0') {
                update_stats_locked(&ev);
                queue_audit_line_locked(&ev);
            }
            slot_from_event(&s_ring[idx], &ev);
            if (ev.is_input ||
                (strcmp(ev.actor_type, "agent") == 0 &&
                 strcmp(ev.outcome, "ok") == 0 &&
                 !is_background_daemon_event(&ev))) {
                webrtc_activity_note_kvm_interaction(ev.at_ms);
            }
            break;
        }
    }
    ACT_UNLOCK();
}

void webrtc_activity_end_call(uint32_t seq, uint64_t now_ms)
{
    if (seq == 0U) {
        return;
    }
    ACT_LOCK();
    for (size_t i = 0U; i < s_ring_count; ++i) {
        size_t idx = (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - 1U - i) %
                     WEBRTC_ACTIVITY_RING_CAP;
        if (s_ring[idx].call_id == seq) {
            webrtc_transport_activity_event_t ev;
            slot_to_event(&s_ring[idx], &ev);
            if (ev.in_flight && s_in_flight_count > 0U) {
                --s_in_flight_count;
            }
            ev.in_flight = false;
            if (now_ms > 0U) {
                ev.at_ms = now_ms;
            }
            int64_t u = act_unix_sec();
            if (u > 0) {
                ev.unix_sec = u;
            }
            if (ev.hash[0] == '\0') {
                update_stats_locked(&ev);
                queue_audit_line_locked(&ev);
            }
            slot_from_event(&s_ring[idx], &ev);
            break;
        }
    }
    ACT_UNLOCK();
}

void webrtc_activity_record_auth_denied(uint64_t now_ms,
                                        int64_t unix_sec,
                                        const char *kind,
                                        uint16_t status,
                                        const char *source,
                                        const char *peer,
                                        const char *header_agent,
                                        const char *header_model,
                                        const char *header_ua,
                                        const char *action)
{
    ACT_LOCK();
    if (status != 503U) {
        ++s_totals.auth_denied_total;
        if (s_last_auth_denied_ms != 0U && now_ms >= s_last_auth_denied_ms &&
            (now_ms - s_last_auth_denied_ms) < 2000U) {
            ++s_totals.denied_calls;
            ++s_cur_minute.denied_calls;
            ACT_UNLOCK();
            return;
        }
        s_last_auth_denied_ms = now_ms > 0U ? now_ms : 1U;
    } else {
        if (s_last_busy_503_ms != 0U && now_ms >= s_last_busy_503_ms &&
            (now_ms - s_last_busy_503_ms) < 2000U) {
            ++s_totals.busy_calls;
            ACT_UNLOCK();
            return;
        }
        s_last_busy_503_ms = now_ms > 0U ? now_ms : 1U;
    }
    bool trusted_headers = (status == 503U);
    webrtc_activity_record_t rec = {
        .now_ms = now_ms,
        .unix_sec = unix_sec,
        .kind = kind != NULL ? kind : "api",
        .actor_type = "agent",
        .outcome = status == 503U ? "busy" : "denied",
        .status = status,
        .source = source,
        .peer = peer,
        .header_agent = trusted_headers ? header_agent : "Unauthenticated",
        .header_model = trusted_headers ? header_model : "",
        .header_ua = trusted_headers ? header_ua : "",
        .action = action != NULL ? action : "API auth denied",
        .is_input = false,
        .in_flight = false,
    };
    (void)insert_event_locked(&rec, NULL, true);
    ACT_UNLOCK();
}

void webrtc_activity_record_role_denied(uint64_t now_ms,
                                        int64_t unix_sec,
                                        const char *token_id,
                                        const char *token_name,
                                        const char *client,
                                        const char *role,
                                        const char *source,
                                        const char *peer,
                                        const char *tool,
                                        const char *target,
                                        const char *action)
{
    ACT_LOCK();
    if (s_last_role_denied_ms != 0U && now_ms >= s_last_role_denied_ms &&
        (now_ms - s_last_role_denied_ms) < 2000U) {
        ++s_totals.denied_calls;
        ++s_cur_minute.denied_calls;
        ACT_UNLOCK();
        return;
    }
    s_last_role_denied_ms = now_ms > 0U ? now_ms : 1U;
    webrtc_activity_record_t rec = {
        .now_ms = now_ms,
        .unix_sec = unix_sec,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "denied",
        .status = 403U,
        .token_id = token_id,
        .token_name = token_name,
        .client = client,
        .role = role,
        .source = source,
        .peer = peer,
        .tool = tool,
        .target = target,
        .action = action != NULL ? action : "Role denied",
        .is_input = false,
        .in_flight = false,
    };
    (void)insert_event_locked(&rec, NULL, true);
    ACT_UNLOCK();
}

void webrtc_activity_record_control(uint64_t now_ms,
                                    int64_t unix_sec,
                                    const char *action,
                                    bool is_input)
{
    ACT_LOCK();
    webrtc_activity_record_t rec = {
        .now_ms = now_ms,
        .unix_sec = unix_sec,
        .kind = "control",
        .actor_type = "person",
        .outcome = "ok",
        .status = 200U,
        .header_agent = "Person",
        .source = s_viewer_connected ? s_viewer_source : "local",
        .peer = s_viewer_connected ? s_viewer_peer : "",
        .action = action != NULL ? action : "Control state changed",
        .is_input = is_input,
        .in_flight = false,
    };
    (void)insert_event_locked(&rec, NULL, true);
    ACT_UNLOCK();
}

void webrtc_activity_set_viewer(bool connected, const char *source,
                                const char *peer, uint64_t now_ms)
{
    char clean_source[WEBRTC_ACTIVITY_SOURCE_CAP];
    char clean_peer[WEBRTC_ACTIVITY_NAME_CAP];
    sanitize_copy(source, clean_source, sizeof(clean_source));
    sanitize_copy(peer, clean_peer, sizeof(clean_peer));

    ACT_LOCK();
    if (!connected) {
        if (s_viewer_connected) {
            uint32_t dur = (now_ms >= s_viewer_connected_at_ms) ?
                               (uint32_t)(now_ms - s_viewer_connected_at_ms) :
                               0U;
            webrtc_activity_record_t rec = {
                .now_ms = now_ms,
                .unix_sec = act_unix_sec(),
                .kind = "viewer",
                .actor_type = "person",
                .outcome = "ok",
                .status = 200U,
                .dur_ms = dur,
                .header_agent = "Person",
                .source = s_viewer_source,
                .peer = s_viewer_peer,
                .action = "Viewer disconnected",
                .is_input = false,
                .in_flight = false,
            };
            (void)insert_event_locked(&rec, NULL, true);
        }
        s_viewer_connected = false;
        s_viewer_source[0] = '\0';
        s_viewer_peer[0] = '\0';
        s_viewer_connected_at_ms = 0U;
        __atomic_store_n(&s_viewer_connected_atomic, false, __ATOMIC_RELEASE);
    } else {
        bool same = s_viewer_connected &&
                    strcmp(s_viewer_source, clean_source) == 0 &&
                    strcmp(s_viewer_peer, clean_peer) == 0;
        if (!same) {
            s_viewer_connected_at_ms = now_ms;
            s_viewer_connected = true;
            __atomic_store_n(&s_viewer_connected_atomic, true, __ATOMIC_RELEASE);
            memcpy(s_viewer_source, clean_source, sizeof(s_viewer_source));
            memcpy(s_viewer_peer, clean_peer, sizeof(s_viewer_peer));
            webrtc_activity_record_t rec = {
                .now_ms = now_ms,
                .unix_sec = act_unix_sec(),
                .kind = "viewer",
                .actor_type = "person",
                .outcome = "ok",
                .status = 200U,
                .header_agent = "Person",
                .source = clean_source,
                .peer = clean_peer,
                .action = "Viewer connected",
                .is_input = false,
                .in_flight = false,
            };
            (void)insert_event_locked(&rec, NULL, true);
        }
    }
    ACT_UNLOCK();
}

void webrtc_activity_add_udp_tx(size_t bytes)
{
    if (bytes > 0U) {
        __atomic_fetch_add(&s_udp_tx_bytes, (uint64_t)bytes, __ATOMIC_RELAXED);
    }
}

void webrtc_activity_add_udp_rx(size_t bytes)
{
    if (bytes > 0U) {
        __atomic_fetch_add(&s_udp_rx_bytes, (uint64_t)bytes, __ATOMIC_RELAXED);
    }
}

void webrtc_activity_add_api_tx(size_t bytes)
{
    if (bytes > 0U) {
        __atomic_fetch_add(&s_api_tx_bytes, (uint64_t)bytes, __ATOMIC_RELAXED);
    }
}

void webrtc_activity_add_api_rx(size_t bytes)
{
    if (bytes > 0U) {
        __atomic_fetch_add(&s_api_rx_bytes, (uint64_t)bytes, __ATOMIC_RELAXED);
    }
}

static uint32_t bytes_to_bps(uint64_t delta_bytes, uint64_t elapsed_ms)
{
    if (delta_bytes == 0U || elapsed_ms == 0U) {
        return 0U;
    }
    uint64_t bps = (delta_bytes * 8000ULL) / elapsed_ms;
    return bps > UINT32_MAX ? UINT32_MAX : (uint32_t)bps;
}

static void close_minute_bucket_locked(uint64_t now_ms)
{
    s_cur_minute.unix_sec = act_unix_sec();
    s_series_60m[s_series_60m_head] = s_cur_minute;
    s_series_60m_head = (s_series_60m_head + 1U) % WEBRTC_ACTIVITY_SERIES_60M_CAP;
    if (s_series_60m_count < WEBRTC_ACTIVITY_SERIES_60M_CAP) {
        ++s_series_60m_count;
    }

    uint64_t total_tx = s_cur_minute.udp_tx_bytes + s_cur_minute.api_tx_bytes;
    uint64_t total_rx = s_cur_minute.udp_rx_bytes + s_cur_minute.api_rx_bytes;
    if (total_tx > 0U || total_rx > 0U || s_cur_minute.mcp_calls > 0U ||
        s_cur_minute.denied_calls > 0U) {
        char tgt[WEBRTC_ACTIVITY_TARGET_CAP];
        (void)snprintf(tgt, sizeof(tgt), "mcp=%" PRIu32 ",deny=%" PRIu32 ",pk=%" PRIu32 "k",
                       s_cur_minute.mcp_calls, s_cur_minute.denied_calls,
                       s_cur_minute.peak_tx_bps / 1000U);
        webrtc_activity_record_t rec = {
            .now_ms = now_ms,
            .unix_sec = s_cur_minute.unix_sec,
            .kind = "net",
            .actor_type = "system",
            .outcome = "ok",
            .status = 200U,
            .dur_ms = 60000U,
            .req_bytes = total_rx > UINT32_MAX ? UINT32_MAX : (uint32_t)total_rx,
            .resp_bytes = total_tx > UINT32_MAX ? UINT32_MAX : (uint32_t)total_tx,
            .header_agent = "Network",
            .tool = "net_1m",
            .target = tgt,
            .action = "1m network rollup",
            .is_input = false,
            .in_flight = false,
        };
        (void)insert_event_locked(&rec, NULL, true);
    }

    memset(&s_cur_minute, 0, sizeof(s_cur_minute));
    s_minute_start_ms = now_ms;
}

static void sample_rates_locked(uint64_t now_ms)
{
    uint64_t udp_tx = __atomic_load_n(&s_udp_tx_bytes, __ATOMIC_RELAXED);
    uint64_t udp_rx = __atomic_load_n(&s_udp_rx_bytes, __ATOMIC_RELAXED);
    uint64_t api_tx = __atomic_load_n(&s_api_tx_bytes, __ATOMIC_RELAXED);
    uint64_t api_rx = __atomic_load_n(&s_api_rx_bytes, __ATOMIC_RELAXED);

    if (s_last_rate_ms == 0U) {
        s_last_rate_ms = now_ms > 0U ? now_ms : 1U;
        s_minute_start_ms = s_last_rate_ms;
        s_last_udp_tx = udp_tx;
        s_last_udp_rx = udp_rx;
        s_last_api_tx = api_tx;
        s_last_api_rx = api_rx;
        return;
    }
    if (now_ms < s_last_rate_ms) {
        return;
    }
    uint64_t elapsed = now_ms - s_last_rate_ms;
    if (elapsed < 500U) {
        return;
    }
    uint64_t d_udp_tx = udp_tx >= s_last_udp_tx ? udp_tx - s_last_udp_tx : 0U;
    uint64_t d_udp_rx = udp_rx >= s_last_udp_rx ? udp_rx - s_last_udp_rx : 0U;
    uint64_t d_api_tx = api_tx >= s_last_api_tx ? api_tx - s_last_api_tx : 0U;
    uint64_t d_api_rx = api_rx >= s_last_api_rx ? api_rx - s_last_api_rx : 0U;

    s_udp_tx_bps = bytes_to_bps(d_udp_tx, elapsed);
    s_udp_rx_bps = bytes_to_bps(d_udp_rx, elapsed);
    s_api_tx_bps = bytes_to_bps(d_api_tx, elapsed);
    s_api_rx_bps = bytes_to_bps(d_api_rx, elapsed);
    s_tx_bps = bytes_to_bps(d_udp_tx + d_api_tx, elapsed);
    s_rx_bps = bytes_to_bps(d_udp_rx + d_api_rx, elapsed);

    s_series_60s[s_series_60s_head] = (webrtc_transport_net_sample_t) {
        .tx_bps = s_tx_bps,
        .rx_bps = s_rx_bps,
        .api_tx_bps = s_api_tx_bps,
        .api_rx_bps = s_api_rx_bps,
    };
    s_series_60s_head = (s_series_60s_head + 1U) % WEBRTC_ACTIVITY_SERIES_60S_CAP;
    if (s_series_60s_count < WEBRTC_ACTIVITY_SERIES_60S_CAP) {
        ++s_series_60s_count;
    }

    s_cur_minute.udp_tx_bytes += d_udp_tx;
    s_cur_minute.udp_rx_bytes += d_udp_rx;
    s_cur_minute.api_tx_bytes += d_api_tx;
    s_cur_minute.api_rx_bytes += d_api_rx;
    if (s_tx_bps > s_cur_minute.peak_tx_bps) {
        s_cur_minute.peak_tx_bps = s_tx_bps;
    }
    if (s_rx_bps > s_cur_minute.peak_rx_bps) {
        s_cur_minute.peak_rx_bps = s_rx_bps;
    }
    if (now_ms >= s_minute_start_ms && (now_ms - s_minute_start_ms) >= 60000U) {
        close_minute_bucket_locked(now_ms);
    }

    s_last_rate_ms = now_ms;
    s_last_udp_tx = udp_tx;
    s_last_udp_rx = udp_rx;
    s_last_api_tx = api_tx;
    s_last_api_rx = api_rx;
}

void webrtc_activity_sample_rates(uint64_t now_ms)
{
    ACT_LOCK();
    sample_rates_locked(now_ms);
    ACT_UNLOCK();
}

static bool is_internal_daemon_name(const char *s)
{
    if (s == NULL || s[0] == '\0') {
        return false;
    }
    char norm[32];
    size_t n = 0U;
    for (size_t i = 0U; s[i] != '\0' && n + 1U < sizeof(norm); ++i) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '-' || ch == '_' || ch == ' ' || ch == '\t') {
            continue;
        }
        if (ch >= 'A' && ch <= 'Z') {
            ch = (unsigned char)(ch - 'A' + 'a');
        }
        norm[n++] = (char)ch;
    }
    norm[n] = '\0';
    return strcmp(norm, "daemon") == 0 ||
           strcmp(norm, "jetkvmcommandcenter") == 0 ||
           strcmp(norm, "commandcenter") == 0 ||
           strcmp(norm, "jetkvmmenubar") == 0 ||
           strcmp(norm, "jetkvmdeskhub") == 0 ||
           strcmp(norm, "deskhub") == 0;
}

static bool is_interactive_agent_client(const char *token_client)
{
    if (token_client == NULL || token_client[0] == '\0') {
        return false;
    }
    return contains_ci(token_client, "claude") ||
           contains_ci(token_client, "codex") ||
           contains_ci(token_client, "cursor") ||
           contains_ci(token_client, "windsurf") ||
           contains_ci(token_client, "antigravity") ||
           (ascii_prefix_ieq(token_client, "mcp") && token_client[3] == '\0');
}

bool webrtc_activity_is_internal_daemon_actor(const char *agent,
                                              const char *token_name,
                                              const char *ua)
{
    (void)agent;
    (void)ua;
    return is_internal_daemon_name(token_name);
}

bool webrtc_activity_can_suppress_daemon_audit(const char *agent,
                                               const char *token_name,
                                               const char *ua,
                                               const char *token_client)
{
    (void)agent;
    (void)ua;
    if (is_internal_daemon_name(token_client)) {
        return true;
    }
    if (is_internal_daemon_name(token_name) &&
        !is_interactive_agent_client(token_client)) {
        return true;
    }
    return false;
}

void webrtc_activity_note_kvm_interaction(uint64_t now_ms)
{
    uint64_t stamp = now_ms > 0U ? now_ms : act_now_ms();
    uint32_t ms32 = (uint32_t)stamp;
    if (ms32 == 0U) {
        ms32 = 1U;
    }
    uint32_t cur = __atomic_load_n(&s_last_kvm_interact_ms32, __ATOMIC_RELAXED);
    while ((cur == 0U || (uint32_t)(ms32 - cur) < 0x80000000U) && ms32 != cur &&
           !__atomic_compare_exchange_n(&s_last_kvm_interact_ms32, &cur, ms32,
                                        true, __ATOMIC_RELEASE,
                                        __ATOMIC_RELAXED)) {
    }
}

void webrtc_activity_kvm_call_enter(void)
{
    __atomic_fetch_add(&s_kvm_calls_in_flight, 1U, __ATOMIC_ACQ_REL);
}

void webrtc_activity_kvm_call_exit(void)
{
    uint32_t cur = __atomic_load_n(&s_kvm_calls_in_flight, __ATOMIC_RELAXED);
    while (cur > 0U &&
           !__atomic_compare_exchange_n(&s_kvm_calls_in_flight, &cur, cur - 1U,
                                        true, __ATOMIC_ACQ_REL,
                                        __ATOMIC_RELAXED)) {
    }
}

uint32_t webrtc_activity_kvm_calls_in_flight(void)
{
    return __atomic_load_n(&s_kvm_calls_in_flight, __ATOMIC_ACQUIRE);
}

bool webrtc_activity_is_kvm_busy(uint64_t now_ms, bool *viewer_streaming_out)
{
    if (viewer_streaming_out != NULL) {
        *viewer_streaming_out =
            __atomic_load_n(&s_viewer_connected_atomic, __ATOMIC_ACQUIRE);
    }
    if (__atomic_load_n(&s_kvm_calls_in_flight, __ATOMIC_ACQUIRE) > 0U) {
        return true;
    }
#ifdef ESP_PLATFORM
    if (jetkvm_hid_input_macro_busy() || jetkvm_virtual_media_kvm_io_active() ||
        jetkvm_ota_is_busy()) {
        return true;
    }
#endif
    uint32_t last32 =
        __atomic_load_n(&s_last_kvm_interact_ms32, __ATOMIC_ACQUIRE);
    if (last32 == 0U) {
        return false;
    }
    uint64_t ref_ms = now_ms > 0U ? now_ms : act_now_ms();
    uint32_t ref32 = (uint32_t)ref_ms;
    if (ref32 == 0U) {
        ref32 = 1U;
    }
    uint32_t elapsed32 = (uint32_t)(ref32 - last32);
    if (elapsed32 < (uint32_t)WEBRTC_KVM_INTERACT_HOLDOFF_MS) {
        return true;
    }
    if (elapsed32 < 0x80000000U) {
        (void)__atomic_compare_exchange_n(&s_last_kvm_interact_ms32, &last32,
                                          0U, true, __ATOMIC_RELEASE,
                                          __ATOMIC_RELAXED);
    }
    return false;
}

bool webrtc_transport_is_kvm_busy(bool *viewer_streaming_out)
{
    return webrtc_activity_is_kvm_busy(act_now_ms(), viewer_streaming_out);
}

bool webrtc_activity_is_readonly_daemon_tool(const char *tool,
                                             const char *target)
{
    if (tool == NULL || tool[0] == '\0') {
        return false;
    }
    if (strcmp(tool, "getMqttSettings") == 0 ||
        strcmp(tool, "getWifiAccessPoint") == 0 ||
        strcmp(tool, "getKeyboardMacros") == 0 ||
        strcmp(tool, "getUpdateStatus") == 0 ||
        strcmp(tool, "getAuditLedger") == 0 ||
        strcmp(tool, "getApiAccess") == 0) {
        return false;
    }
    if (strcmp(tool, "display_card") == 0 || strcmp(tool, "ping") == 0) {
        return true;
    }
    if (strcmp(tool, "screenshot") == 0) {
        return target == NULL || strcmp(target, "region") != 0;
    }
    return strncmp(tool, "get", 3) == 0 || strncmp(tool, "list", 4) == 0 ||
           strncmp(tool, "is", 2) == 0;
}

static bool is_background_daemon_event(
    const webrtc_transport_activity_event_t *ev)
{
    if (ev == NULL || ev->is_input || strcmp(ev->kind, "mcp") == 0) {
        return false;
    }
    bool outcome_allowed =
        strcmp(ev->outcome, "ok") == 0 ||
        (strcmp(ev->outcome, "busy") == 0 &&
         strcmp(ev->tool, "screenshot") == 0 &&
         strcmp(ev->target, "region") != 0);
    if (!outcome_allowed) {
        return false;
    }
    if (strcmp(ev->tool, "display_card") == 0) {
        return ev->token[0] == '\0' ||
               webrtc_activity_can_suppress_daemon_audit(NULL, ev->token, NULL,
                                                         ev->client);
    }
    return ev->token[0] != '\0' &&
           webrtc_activity_is_readonly_daemon_tool(ev->tool, ev->target) &&
           webrtc_activity_can_suppress_daemon_audit(NULL, ev->token, NULL,
                                                     ev->client);
}

void webrtc_activity_get_snapshot_at(uint64_t now_ms,
                                     webrtc_transport_activity_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->now_ms = now_ms;

    ACT_LOCK();
    ensure_chain_init_locked();
    sample_rates_locked(now_ms);
    out->viewer_connected = s_viewer_connected;
    memcpy(out->viewer_source, s_viewer_source, sizeof(out->viewer_source));
    memcpy(out->viewer_peer, s_viewer_peer, sizeof(out->viewer_peer));
    if (s_viewer_connected && now_ms >= s_viewer_connected_at_ms) {
        out->viewer_connected_ms = now_ms - s_viewer_connected_at_ms;
    }
    out->tx_bps = s_tx_bps;
    out->rx_bps = s_rx_bps;
    out->udp_tx_bps = s_udp_tx_bps;
    out->udp_rx_bps = s_udp_rx_bps;
    out->api_tx_bps = s_api_tx_bps;
    out->api_rx_bps = s_api_rx_bps;
    out->udp_tx_bytes = __atomic_load_n(&s_udp_tx_bytes, __ATOMIC_RELAXED);
    out->udp_rx_bytes = __atomic_load_n(&s_udp_rx_bytes, __ATOMIC_RELAXED);
    out->api_tx_bytes = __atomic_load_n(&s_api_tx_bytes, __ATOMIC_RELAXED);
    out->api_rx_bytes = __atomic_load_n(&s_api_rx_bytes, __ATOMIC_RELAXED);
    out->sd_card_available = s_sd_card_available;
    out->sd_file_bytes = s_sd_file_bytes;
    out->sd_flushed_lines = s_sd_flushed_lines;
    out->sd_pending_bytes = s_audit_len;
    out->sd_segments = s_sd_segments;
    out->head_seq = s_next_seq > 1U ? s_next_seq - 1U : 0U;
    memcpy(out->head_hash, s_chain_hash, sizeof(out->head_hash));
    out->totals = s_totals;

    size_t ac = 0U;
    for (size_t i = 0U; i < WEBRTC_ACTIVITY_ACTOR_CAP; ++i) {
        if (s_actors[i].used) {
            out->actors[ac++] = s_actors[i];
        }
    }
    out->actor_count = ac;

    out->series_60s_count = s_series_60s_count;
    size_t s60_start = (s_series_60s_head + WEBRTC_ACTIVITY_SERIES_60S_CAP -
                        s_series_60s_count) %
                       WEBRTC_ACTIVITY_SERIES_60S_CAP;
    for (size_t i = 0U; i < s_series_60s_count; ++i) {
        out->series_60s[i] =
            s_series_60s[(s60_start + i) % WEBRTC_ACTIVITY_SERIES_60S_CAP];
    }

    out->series_60m_count = s_series_60m_count;
    size_t m60_start = (s_series_60m_head + WEBRTC_ACTIVITY_SERIES_60M_CAP -
                        s_series_60m_count) %
                       WEBRTC_ACTIVITY_SERIES_60M_CAP;
    for (size_t i = 0U; i < s_series_60m_count; ++i) {
        out->series_60m[i] =
            s_series_60m[(m60_start + i) % WEBRTC_ACTIVITY_SERIES_60M_CAP];
    }

    out->event_count = s_ring_count;
    for (size_t i = 0U; i < s_ring_count; ++i) {
        size_t idx = (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - 1U - i) %
                     WEBRTC_ACTIVITY_RING_CAP;
        webrtc_transport_activity_event_t ev;
        slot_to_event(&s_ring[idx], &ev);
        if (ev.from_sd) {
            ev.age_ms = WEBRTC_ACTIVITY_ACTIVE_WINDOW_MS + 1U;
            ev.active = false;
        } else if (ev.at_ms > 0U && now_ms >= ev.at_ms) {
            ev.age_ms = now_ms - ev.at_ms;
            ev.active = ev.in_flight ||
                        ev.age_ms <= WEBRTC_ACTIVITY_ACTIVE_WINDOW_MS;
        } else {
            ev.age_ms = 0U;
            ev.active = ev.in_flight;
        }
        out->events[i] = ev;
        bool is_agent_ev = strcmp(ev.actor_type, "agent") == 0 &&
                           !is_background_daemon_event(&ev);
        if (is_agent_ev && ev.active && !out->has_active_agent) {
            out->has_active_agent = true;
            out->active_agent = ev;
            out->active_agent_is_input = ev.is_input;
        } else if (is_agent_ev && ev.active && ev.is_input &&
                   !out->active_agent_is_input) {
            out->active_agent = ev;
            out->active_agent_is_input = true;
        }
    }
    ACT_UNLOCK();
}

void webrtc_transport_get_activity_snapshot(
    webrtc_transport_activity_snapshot_t *out)
{
    webrtc_activity_get_snapshot_at(act_now_ms(), out);
}

static bool str_ieq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return a == b;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == *b;
}

void webrtc_activity_get_summary_at(uint64_t now_ms,
                                    webrtc_transport_activity_summary_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->now_ms = now_ms;

    ACT_LOCK();
    sample_rates_locked(now_ms);
    out->viewer_connected = s_viewer_connected;
    memcpy(out->viewer_source, s_viewer_source, sizeof(out->viewer_source));
    memcpy(out->viewer_peer, s_viewer_peer, sizeof(out->viewer_peer));
    if (s_viewer_connected && now_ms >= s_viewer_connected_at_ms) {
        out->viewer_connected_ms = now_ms - s_viewer_connected_at_ms;
    }
    out->tx_bps = s_tx_bps;
    out->rx_bps = s_rx_bps;
    out->sd_card_available = s_sd_card_available;
    out->sd_file_bytes = s_sd_file_bytes;
    out->agent_calls = s_totals.agent_calls;
    out->agent_input_calls = s_totals.agent_input_calls;
    out->denied_calls = s_totals.denied_calls;

    typedef struct {
        uint32_t seq;
        bool is_input;
        bool in_flight;
        char role[WEBRTC_ACTIVITY_ROLE_CAP];
        char agent[WEBRTC_ACTIVITY_NAME_CAP];
        char token[WEBRTC_ACTIVITY_NAME_CAP];
        char model[WEBRTC_ACTIVITY_NAME_CAP];
        char action[WEBRTC_ACTIVITY_ACTION_CAP];
    } active_cand_t;
    static EXT_RAM_BSS_ATTR active_cand_t cands[8];
    size_t cand_count = 0U;

    for (size_t i = 0U; i < s_ring_count; ++i) {
        size_t idx = (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - 1U - i) %
                     WEBRTC_ACTIVITY_RING_CAP;
        webrtc_transport_activity_event_t ev_buf;
        slot_to_event(&s_ring[idx], &ev_buf);
        const webrtc_transport_activity_event_t *ev = &ev_buf;
        if (strcmp(ev->actor_type, "agent") != 0 ||
            is_background_daemon_event(ev)) {
            continue;
        }
        if (!out->has_last_agent && ev->agent[0] != '\0') {
            out->has_last_agent = true;
            out->last_agent_is_token =
                (ev->token[0] != '\0' && strcmp(ev->agent, ev->token) == 0);
            memcpy(out->last_agent, ev->agent, sizeof(out->last_agent));
            memcpy(out->last_model, ev->model, sizeof(out->last_model));
        }
        if (ev->from_sd) {
            if (out->has_last_agent) {
                break;
            }
            continue;
        }
        bool active = ev->in_flight ||
                      (ev->at_ms > 0U && now_ms >= ev->at_ms &&
                       (now_ms - ev->at_ms) <= WEBRTC_ACTIVITY_ACTIVE_WINDOW_MS);
        if (!active) {
            if (out->has_last_agent && s_in_flight_count == 0U &&
                ev->at_ms > 0U && now_ms > ev->at_ms) {
                break;
            }
            continue;
        }
        const char *name = ev->agent[0] != '\0' ? ev->agent : ev->token;
        size_t found = cand_count;
        for (size_t c = 0U; c < cand_count; ++c) {
            const char *cname = cands[c].agent[0] != '\0' ? cands[c].agent :
                                                            cands[c].token;
            if (str_ieq(cname, name) && str_ieq(cands[c].model, ev->model)) {
                found = c;
                break;
            }
        }
        if (found < cand_count) {
            cands[found].is_input = cands[found].is_input || ev->is_input;
            cands[found].in_flight = cands[found].in_flight || ev->in_flight;
            if (cands[found].seq == 0U && ev->seq != 0U) {
                cands[found].seq = ev->seq;
            }
        } else if (cand_count < sizeof(cands) / sizeof(cands[0])) {
            memset(&cands[cand_count], 0, sizeof(cands[cand_count]));
            cands[cand_count].seq = ev->seq;
            cands[cand_count].is_input = ev->is_input;
            cands[cand_count].in_flight = ev->in_flight;
            memcpy(cands[cand_count].role, ev->role, sizeof(ev->role));
            memcpy(cands[cand_count].agent, ev->agent, sizeof(ev->agent));
            memcpy(cands[cand_count].token, ev->token, sizeof(ev->token));
            memcpy(cands[cand_count].model, ev->model, sizeof(ev->model));
            memcpy(cands[cand_count].action, ev->action, sizeof(ev->action));
            ++cand_count;
        }
    }

    for (size_t i = 1U; i < cand_count; ++i) {
        size_t j = i;
        while (j > 0U) {
            int prio_a = (cands[j - 1U].is_input ? 2 : 0) +
                         (cands[j - 1U].in_flight ? 1 : 0);
            int prio_b = (cands[j].is_input ? 2 : 0) +
                         (cands[j].in_flight ? 1 : 0);
            if (prio_b <= prio_a) {
                break;
            }
            active_cand_t tmp = cands[j - 1U];
            cands[j - 1U] = cands[j];
            cands[j] = tmp;
            --j;
        }
    }

    if (cand_count > 0U) {
        out->has_active_agent = true;
        out->active_agent_is_input = cands[0].is_input;
        memcpy(out->active_agent, cands[0].agent, sizeof(out->active_agent));
        memcpy(out->active_token, cands[0].token, sizeof(out->active_token));
        memcpy(out->active_model, cands[0].model, sizeof(out->active_model));
        memcpy(out->active_action, cands[0].action, sizeof(out->active_action));
        out->active_actor_count = (uint8_t)cand_count;
        size_t copy_n = cand_count < WEBRTC_ACTIVITY_SUMMARY_ACTORS_MAX ?
                            cand_count :
                            WEBRTC_ACTIVITY_SUMMARY_ACTORS_MAX;
        for (size_t i = 0U; i < copy_n; ++i) {
            out->active_actors[i].seq = cands[i].seq;
            out->active_actors[i].is_input = cands[i].is_input;
            out->active_actors[i].in_flight = cands[i].in_flight;
            (void)snprintf(out->active_actors[i].role,
                           sizeof(out->active_actors[i].role), "%.*s",
                           (int)(sizeof(out->active_actors[i].role) - 1U),
                           cands[i].role);
            const char *name = cands[i].agent[0] != '\0' ? cands[i].agent :
                                                           cands[i].token;
            out->active_actors[i].agent_is_token =
                (cands[i].token[0] != '\0' && strcmp(name, cands[i].token) == 0);
            (void)snprintf(out->active_actors[i].agent,
                           sizeof(out->active_actors[i].agent), "%.*s",
                           (int)(sizeof(out->active_actors[i].agent) - 1U),
                           name);
            (void)snprintf(out->active_actors[i].model,
                           sizeof(out->active_actors[i].model), "%.*s",
                           (int)(sizeof(out->active_actors[i].model) - 1U),
                           cands[i].model);
            (void)snprintf(out->active_actors[i].action,
                           sizeof(out->active_actors[i].action), "%.*s",
                           (int)(sizeof(out->active_actors[i].action) - 1U),
                           cands[i].action);
        }
    }
    ACT_UNLOCK();
}

void webrtc_transport_get_activity_summary(
    webrtc_transport_activity_summary_t *out)
{
    webrtc_activity_get_summary_at(act_now_ms(), out);
}

size_t webrtc_activity_pending_audit_bytes(void)
{
    ACT_LOCK();
    size_t len = s_audit_len;
    ACT_UNLOCK();
    return len;
}

size_t webrtc_activity_peek_audit(char *out, size_t cap, uint32_t *lines_out)
{
    if (lines_out != NULL) {
        *lines_out = 0U;
    }
    if (out == NULL || cap == 0U) {
        return 0U;
    }
    ACT_LOCK();
    size_t n = s_audit_len < cap ? s_audit_len : cap;
    if (n > 0U && n < s_audit_len) {
        while (n > 0U && s_audit_buf[n - 1U] != '\n') {
            --n;
        }
    }
    if (n > 0U) {
        memcpy(out, s_audit_buf, n);
    }
    ACT_UNLOCK();

    uint32_t lines = 0U;
    for (size_t i = 0U; i < n; ++i) {
        if (out[i] == '\n') {
            ++lines;
        }
    }
    if (lines_out != NULL) {
        *lines_out = lines;
    }
    return n;
}

void webrtc_activity_consume_audit(size_t bytes, uint32_t lines,
                                   bool card_available, uint64_t file_bytes,
                                   uint8_t segments)
{
    ACT_LOCK();
    if (bytes >= s_audit_len) {
        s_audit_len = 0U;
    } else if (bytes > 0U) {
        memmove(s_audit_buf, s_audit_buf + bytes, s_audit_len - bytes);
        s_audit_len -= bytes;
    }
    s_sd_card_available = card_available;
    s_sd_file_bytes = file_bytes;
    s_sd_flushed_lines += lines;
    if (segments > 0U) {
        s_sd_segments = segments;
    } else if (card_available && file_bytes > 0U && s_sd_segments == 0U) {
        s_sd_segments = 1U;
    }
    ACT_UNLOCK();
}

void webrtc_activity_set_sd_status(bool card_available, uint64_t file_bytes,
                                   uint8_t segments)
{
    ACT_LOCK();
    s_sd_card_available = card_available;
    if (card_available) {
        s_sd_file_bytes = file_bytes;
        if (segments > 0U) {
            s_sd_segments = segments;
        }
    }
    ACT_UNLOCK();
}

static const char *find_top_level_key(const char *line, size_t len,
                                      const char *key)
{
    size_t klen = strlen(key);
    const char *end = line + len;
    const char *p = line;
    int depth = 0;
    bool expect_key = false;

    while (p < end) {
        char c = *p;
        if (c == '{' || c == '[') {
            ++depth;
            if (depth == 1 && c == '{') {
                expect_key = true;
            }
            ++p;
        } else if (c == '}' || c == ']') {
            --depth;
            expect_key = false;
            ++p;
        } else if (c == ',') {
            if (depth == 1) {
                expect_key = true;
            }
            ++p;
        } else if (c == '"') {
            const char *str_start = p + 1;
            ++p;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) {
                    p += 2;
                } else {
                    ++p;
                }
            }
            if (p >= end) {
                return NULL;
            }
            size_t slen = (size_t)(p - str_start);
            ++p;
            if (depth == 1 && expect_key) {
                expect_key = false;
                while (p < end && (*p == ' ' || *p == '\t')) {
                    ++p;
                }
                if (p < end && *p == ':') {
                    ++p;
                    while (p < end && (*p == ' ' || *p == '\t')) {
                        ++p;
                    }
                    if (slen == klen && memcmp(str_start, key, klen) == 0) {
                        return p;
                    }
                }
            }
        } else {
            ++p;
        }
    }
    return NULL;
}

static bool extract_json_string(const char *line, size_t len, const char *key,
                                char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    const char *val = find_top_level_key(line, len, key);
    const char *end = line + len;
    if (val == NULL || val >= end || *val != '"') {
        return false;
    }
    const char *p = val + 1;
    size_t o = 0U;
    while (p < end && *p != '"') {
        char c = *p++;
        if (c == '\\' && p < end) {
            c = *p++;
        }
        if (o + 1U < cap) {
            out[o++] = c;
        }
    }
    out[o] = '\0';
    return p < end && *p == '"';
}

static int64_t extract_json_i64(const char *line, size_t len, const char *key)
{
    const char *val = find_top_level_key(line, len, key);
    const char *end = line + len;
    if (val == NULL || val >= end) {
        return 0;
    }
    if (*val != '-' && (*val < '0' || *val > '9')) {
        return 0;
    }
    char numbuf[32];
    size_t n = 0U;
    while (val + n < end && n + 1U < sizeof(numbuf) &&
           (val[n] == '-' || (val[n] >= '0' && val[n] <= '9'))) {
        numbuf[n] = val[n];
        ++n;
    }
    numbuf[n] = '\0';
    return strtoll(numbuf, NULL, 10);
}

static bool extract_json_bool(const char *line, size_t len, const char *key)
{
    const char *val = find_top_level_key(line, len, key);
    const char *end = line + len;
    return val != NULL && (size_t)(end - val) >= 4U &&
           memcmp(val, "true", 4U) == 0;
}

bool webrtc_activity_parse_jsonl_line(const char *line, size_t len,
                                      webrtc_transport_activity_event_t *out)
{
    if (line == NULL || out == NULL || len < 2U) {
        return false;
    }
    while (len > 0U && (line[len - 1U] == '\r' || line[len - 1U] == '\n')) {
        --len;
    }
    if (len < 2U || line[0] != '{' || line[len - 1U] != '}') {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->seq = (uint32_t)extract_json_i64(line, len, "seq");
    out->unix_sec = extract_json_i64(line, len, "ts");
    out->at_ms = (uint64_t)extract_json_i64(line, len, "uptimeMs");
    out->status = (uint16_t)extract_json_i64(line, len, "status");
    if (out->status == 0U) {
        out->status = 200U;
    }
    out->dur_ms = (uint32_t)extract_json_i64(line, len, "durMs");
    out->req_bytes = (uint32_t)extract_json_i64(line, len, "reqBytes");
    out->resp_bytes = (uint32_t)extract_json_i64(line, len, "respBytes");
    out->dropped_before = (uint32_t)extract_json_i64(line, len, "dropped");
    out->is_input = extract_json_bool(line, len, "input");
    out->from_sd = true;

    if (!extract_json_string(line, len, "kind", out->kind, sizeof(out->kind))) {
        sanitize_copy("mcp", out->kind, sizeof(out->kind));
    }
    if (!extract_json_string(line, len, "actorType", out->actor_type,
                             sizeof(out->actor_type))) {
        sanitize_copy("agent", out->actor_type, sizeof(out->actor_type));
    }
    if (!extract_json_string(line, len, "outcome", out->outcome,
                             sizeof(out->outcome))) {
        sanitize_copy("ok", out->outcome, sizeof(out->outcome));
    }
    extract_json_string(line, len, "token", out->token, sizeof(out->token));
    extract_json_string(line, len, "agent", out->agent, sizeof(out->agent));
    extract_json_string(line, len, "model", out->model, sizeof(out->model));
    extract_json_string(line, len, "client", out->client, sizeof(out->client));
    extract_json_string(line, len, "mcp", out->mcp_client,
                        sizeof(out->mcp_client));
    extract_json_string(line, len, "role", out->role, sizeof(out->role));
    extract_json_string(line, len, "source", out->source, sizeof(out->source));
    extract_json_string(line, len, "peer", out->peer, sizeof(out->peer));
    extract_json_string(line, len, "tool", out->tool, sizeof(out->tool));
    extract_json_string(line, len, "target", out->target, sizeof(out->target));
    extract_json_string(line, len, "action", out->action, sizeof(out->action));
    extract_json_string(line, len, "prevHash", out->prev_hash,
                        sizeof(out->prev_hash));
    extract_json_string(line, len, "hash", out->hash, sizeof(out->hash));
    return out->agent[0] != '\0' || out->action[0] != '\0';
}

void webrtc_activity_verify_jsonl(const char *jsonl, size_t len,
                                  const char *expected_prev_hash,
                                  webrtc_transport_chain_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->chain_intact = true;
    char prev[WEBRTC_ACTIVITY_HASH_HEX_CAP] = { 0 };
    bool have_prev = false;
    if (expected_prev_hash != NULL && strlen(expected_prev_hash) == 64U) {
        memcpy(prev, expected_prev_hash, sizeof(prev));
        have_prev = true;
    }
    if (jsonl == NULL || len == 0U) {
        return;
    }
    const char *p = jsonl;
    const char *end = jsonl + len;
    static const char HASH_MARKER[] = ",\"hash\":\"";
    const size_t marker_len = sizeof(HASH_MARKER) - 1U;

    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t llen = nl != NULL ? (size_t)(nl - p) : (size_t)(end - p);
        while (llen > 0U && p[llen - 1U] == '\r') {
            --llen;
        }
        if (llen >= 2U && p[0] == '{' && p[llen - 1U] == '}') {
            int64_t ver = extract_json_i64(p, llen, "v");
            if (ver < 2) {
                ++out->v1_lines;
                if (out->verified_lines > 0U && out->chain_intact) {
                    out->chain_intact = false;
                    out->broken_seq = 0U;
                }
            } else {
                uint32_t seq = (uint32_t)extract_json_i64(p, llen, "seq");
                char line_prev[WEBRTC_ACTIVITY_HASH_HEX_CAP];
                char line_hash[WEBRTC_ACTIVITY_HASH_HEX_CAP];
                bool ok = extract_json_string(p, llen, "prevHash", line_prev,
                                              sizeof(line_prev)) &&
                          extract_json_string(p, llen, "hash", line_hash,
                                              sizeof(line_hash)) &&
                          strlen(line_prev) == 64U && strlen(line_hash) == 64U;
                const char *marker = NULL;
                if (ok) {
                    for (size_t i = 0U; i + marker_len <= llen; ++i) {
                        if (memcmp(p + i, HASH_MARKER, marker_len) == 0) {
                            marker = p + i;
                        }
                    }
                    ok = marker != NULL;
                }
                if (ok) {
                    char computed[WEBRTC_ACTIVITY_HASH_HEX_CAP];
                    webrtc_activity_sha256_hex(p, (size_t)(marker - p),
                                               computed);
                    if (strcmp(computed, line_hash) != 0) {
                        ok = false;
                    }
                }
                if (ok && have_prev && strcmp(line_prev, prev) != 0) {
                    ok = false;
                }
                if (!ok) {
                    if (out->chain_intact) {
                        out->chain_intact = false;
                        out->broken_seq = seq;
                    }
                } else {
                    if (out->verified_lines == 0U) {
                        out->first_seq = seq;
                    }
                    out->last_seq = seq;
                    ++out->verified_lines;
                    memcpy(prev, line_hash, sizeof(prev));
                    memcpy(out->head_hash, line_hash, sizeof(out->head_hash));
                    have_prev = true;
                }
            }
        } else if (llen > 0U) {
            if (out->chain_intact) {
                out->chain_intact = false;
                out->broken_seq = 0U;
            }
        }
        p = nl != NULL ? nl + 1 : end;
    }
}

size_t webrtc_activity_hydrate_jsonl(const char *jsonl, size_t len)
{
    if (jsonl == NULL || len == 0U) {
        return 0U;
    }
    size_t loaded = 0U;
    ACT_LOCK();
    ensure_chain_init_locked();
    if (s_hydrated) {
        ACT_UNLOCK();
        return 0U;
    }

    size_t early_count = s_ring_count;
    activity_ring_slot_t *early_ring = NULL;
    if (early_count > 0U) {
        early_ring = ACT_TEMP_ALLOC(early_count * sizeof(*early_ring));
        if (early_ring == NULL) {
            ACT_UNLOCK();
            return 0U;
        }
        size_t start =
            (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - early_count) %
            WEBRTC_ACTIVITY_RING_CAP;
        size_t kept = 0U;
        for (size_t i = 0U; i < early_count; ++i) {
            activity_ring_slot_t sl =
                s_ring[(start + i) % WEBRTC_ACTIVITY_RING_CAP];
            if ((sl.flags & ACT_SLOT_FLAG_FROM_SD) == 0U) {
                early_ring[kept++] = sl;
            }
        }
        early_count = kept;
        s_ring_head = 0U;
        s_ring_count = 0U;
        s_in_flight_count = 0U;
        s_audit_len = 0U;
        s_next_seq = 1U;
        memcpy(s_chain_hash, GENESIS_HASH, sizeof(s_chain_hash));
        s_dropped_since_last_line = 0U;
    }

    const char *p = jsonl;
    const char *end = jsonl + len;
    uint32_t max_v2_seq = 0U;
    char last_v2_hash[WEBRTC_ACTIVITY_HASH_HEX_CAP] = { 0 };
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t llen = nl != NULL ? (size_t)(nl - p) : (size_t)(end - p);
        webrtc_transport_activity_event_t ev;
        if (webrtc_activity_parse_jsonl_line(p, llen, &ev)) {
            if (strlen(ev.hash) == 64U && ev.seq > 0U) {
                if (ev.seq > max_v2_seq) {
                    max_v2_seq = ev.seq;
                }
                memcpy(last_v2_hash, ev.hash, sizeof(last_v2_hash));
            } else if (ev.seq == 0U && max_v2_seq == 0U) {
                ev.seq = s_next_seq++;
            }
            slot_from_event(&s_ring[s_ring_head], &ev);
            s_ring_head = (s_ring_head + 1U) % WEBRTC_ACTIVITY_RING_CAP;
            if (s_ring_count < WEBRTC_ACTIVITY_RING_CAP) {
                ++s_ring_count;
            }
            ++loaded;
        }
        p = nl != NULL ? nl + 1 : end;
    }
    if (max_v2_seq > 0U) {
        s_next_seq = max_v2_seq + 1U;
        if (s_next_seq == 0U) {
            s_next_seq = 1U;
        }
        memcpy(s_chain_hash, last_v2_hash, sizeof(s_chain_hash));
    }

    if (early_count > 0U && early_ring != NULL) {
        for (size_t i = 0U; i < early_count; ++i) {
            webrtc_transport_activity_event_t ev;
            slot_to_event(&early_ring[i], &ev);
            ev.seq = 0U;
            ev.prev_hash[0] = '\0';
            ev.hash[0] = '\0';
            if (ev.in_flight) {
                ++s_in_flight_count;
            } else {
                queue_audit_line_locked(&ev);
            }
            slot_from_event(&s_ring[s_ring_head], &ev);
            s_ring_head = (s_ring_head + 1U) % WEBRTC_ACTIVITY_RING_CAP;
            if (s_ring_count < WEBRTC_ACTIVITY_RING_CAP) {
                ++s_ring_count;
            }
        }
    }
    ACT_TEMP_FREE(early_ring);

    s_hydrated = true;
    ACT_UNLOCK();
    return loaded;
}

static void reanchor_live_ram_genesis_locked(void)
{
    size_t count = s_ring_count;
    activity_ring_slot_t *live = NULL;
    size_t kept = 0U;
    if (count > 0U) {
        live = ACT_TEMP_ALLOC(count * sizeof(*live));
        if (live != NULL) {
            size_t start =
                (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - count) %
                WEBRTC_ACTIVITY_RING_CAP;
            for (size_t i = 0U; i < count; ++i) {
                activity_ring_slot_t sl =
                    s_ring[(start + i) % WEBRTC_ACTIVITY_RING_CAP];
                if ((sl.flags & ACT_SLOT_FLAG_FROM_SD) == 0U) {
                    live[kept++] = sl;
                }
            }
        }
    }
    s_ring_head = 0U;
    s_ring_count = 0U;
    s_in_flight_count = 0U;
    s_audit_len = 0U;
    s_next_seq = 1U;
    memcpy(s_chain_hash, GENESIS_HASH, sizeof(s_chain_hash));
    s_dropped_since_last_line = 0U;
    if (live != NULL) {
        for (size_t i = 0U; i < kept; ++i) {
            webrtc_transport_activity_event_t ev;
            slot_to_event(&live[i], &ev);
            ev.seq = 0U;
            ev.prev_hash[0] = '\0';
            ev.hash[0] = '\0';
            if (ev.in_flight) {
                ++s_in_flight_count;
            } else {
                queue_audit_line_locked(&ev);
            }
            slot_from_event(&s_ring[s_ring_head], &ev);
            s_ring_head = (s_ring_head + 1U) % WEBRTC_ACTIVITY_RING_CAP;
            if (s_ring_count < WEBRTC_ACTIVITY_RING_CAP) {
                ++s_ring_count;
            }
        }
        ACT_TEMP_FREE(live);
    }
}

void webrtc_activity_notify_sd_removed(void)
{
    ACT_LOCK();
    ensure_chain_init_locked();
    bool was_hydrated = s_hydrated;
    s_sd_card_available = false;
    s_sd_file_bytes = 0U;
    s_sd_segments = 0U;
    s_sd_flushed_lines = 0U;
    s_hydrated = false;
    if (was_hydrated) {
        reanchor_live_ram_genesis_locked();
    }
    ACT_UNLOCK();
}

void webrtc_activity_anchor_empty_sd(void)
{
    ACT_LOCK();
    ensure_chain_init_locked();
    if (!s_hydrated) {
        reanchor_live_ram_genesis_locked();
        s_hydrated = true;
    }
    ACT_UNLOCK();
}

bool webrtc_activity_is_hydrated(void)
{
    ACT_LOCK();
    bool h = s_hydrated;
    ACT_UNLOCK();
    return h;
}
