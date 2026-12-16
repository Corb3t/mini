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

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
#define ACT_LOCK() taskENTER_CRITICAL(&s_lock)
#define ACT_UNLOCK() taskEXIT_CRITICAL(&s_lock)
static uint64_t act_now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000LL);
}
#else
#ifndef EXT_RAM_BSS_ATTR
#define EXT_RAM_BSS_ATTR
#endif
#define ACT_LOCK() ((void)0)
#define ACT_UNLOCK() ((void)0)
static uint64_t act_now_ms(void)
{
    return 0U;
}
#endif

typedef struct {
    bool used;
    char token_id[17];
    char mcp_client[WEBRTC_ACTIVITY_NAME_CAP];
    char model[WEBRTC_ACTIVITY_NAME_CAP];
    uint64_t last_ms;
} token_slot_t;

static token_slot_t s_tokens[WEBRTC_ACTIVITY_TOKEN_SLOTS];
static webrtc_transport_activity_event_t s_ring[WEBRTC_ACTIVITY_RING_CAP];
static size_t s_ring_head;
static size_t s_ring_count;
static uint32_t s_next_seq = 1U;

static bool s_viewer_connected;
static char s_viewer_source[WEBRTC_ACTIVITY_SOURCE_CAP];
static char s_viewer_peer[WEBRTC_ACTIVITY_NAME_CAP];
static uint64_t s_viewer_connected_at_ms;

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

static EXT_RAM_BSS_ATTR char s_audit_buf[WEBRTC_ACTIVITY_AUDIT_BUF_CAP];
static size_t s_audit_len;
static bool s_sd_card_available;
static uint64_t s_sd_file_bytes;
static uint32_t s_sd_flushed_lines;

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

void webrtc_activity_infer_ua(const char *ua, char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return;
    }
    out[0] = '\0';
    if (ua == NULL || ua[0] == '\0') {
        return;
    }
    if (contains_ci(ua, "antigravity")) {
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

static void queue_audit_line_locked(const webrtc_transport_activity_event_t *ev)
{
    char line[512];
    size_t pos = 0U;
    int n = snprintf(line, sizeof(line), "{\"ts\":%" PRId64, ev->unix_sec);
    if (n < 0 || (size_t)n >= sizeof(line)) {
        return;
    }
    pos = (size_t)n;
    pos = append_json_field(line, sizeof(line), pos, "agent", ev->agent, true);
    pos = append_json_field(line, sizeof(line), pos, "model", ev->model, true);
    pos = append_json_field(line, sizeof(line), pos, "token", ev->token, true);
    pos = append_json_field(line, sizeof(line), pos, "client", ev->client, true);
    pos = append_json_field(line, sizeof(line), pos, "mcp", ev->mcp_client, true);
    pos = append_json_field(line, sizeof(line), pos, "role", ev->role, true);
    pos = append_json_field(line, sizeof(line), pos, "source", ev->source, true);
    pos = append_json_field(line, sizeof(line), pos, "peer", ev->peer, true);
    if (pos + 24U >= sizeof(line)) {
        return;
    }
    n = snprintf(line + pos, sizeof(line) - pos, ",\"input\":%s",
                 ev->is_input ? "true" : "false");
    if (n < 0 || pos + (size_t)n >= sizeof(line)) {
        return;
    }
    pos += (size_t)n;
    pos = append_json_field(line, sizeof(line), pos, "action", ev->action, true);
    if (pos + 2U >= sizeof(line)) {
        return;
    }
    line[pos++] = '}';
    line[pos++] = '\n';
    line[pos] = '\0';

    if (pos >= WEBRTC_ACTIVITY_AUDIT_BUF_CAP) {
        return;
    }
    while (s_audit_len + pos > WEBRTC_ACTIVITY_AUDIT_BUF_CAP) {
        char *nl = memchr(s_audit_buf, '\n', s_audit_len);
        if (nl == NULL) {
            s_audit_len = 0U;
            break;
        }
        size_t drop = (size_t)(nl - s_audit_buf) + 1U;
        memmove(s_audit_buf, s_audit_buf + drop, s_audit_len - drop);
        s_audit_len -= drop;
    }
    memcpy(s_audit_buf + s_audit_len, line, pos);
    s_audit_len += pos;
}

void webrtc_activity_reset(void)
{
    ACT_LOCK();
    memset(s_tokens, 0, sizeof(s_tokens));
    memset(s_ring, 0, sizeof(s_ring));
    s_ring_head = 0U;
    s_ring_count = 0U;
    s_next_seq = 1U;
    s_viewer_connected = false;
    s_viewer_source[0] = '\0';
    s_viewer_peer[0] = '\0';
    s_viewer_connected_at_ms = 0U;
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

    if (hdr_model[0] != '\0' && in->token_id != NULL && in->token_id[0] != '\0') {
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

uint32_t webrtc_activity_record(const webrtc_activity_record_t *rec,
                                webrtc_activity_actor_t *resolved_out)
{
    if (rec == NULL) {
        return 0U;
    }
    webrtc_activity_actor_input_t actor_in = {
        .token_id = rec->token_id,
        .token_name = rec->token_name,
        .header_agent = rec->header_agent,
        .header_model = rec->header_model,
        .header_ua = rec->header_ua,
    };
    webrtc_activity_actor_t actor = {0};

    ACT_LOCK();
    resolve_actor_locked(&actor_in, &actor, rec->now_ms);
    uint32_t seq = s_next_seq++;
    if (seq == 0U) {
        seq = s_next_seq++;
    }
    webrtc_transport_activity_event_t *slot = &s_ring[s_ring_head];
    memset(slot, 0, sizeof(*slot));
    slot->seq = seq;
    slot->at_ms = rec->now_ms;
    slot->unix_sec = rec->unix_sec;
    slot->is_input = rec->is_input;
    slot->in_flight = rec->in_flight;
    slot->from_sd = false;
    sanitize_copy(rec->token_name, slot->token, sizeof(slot->token));
    memcpy(slot->agent, actor.agent, sizeof(slot->agent));
    memcpy(slot->model, actor.model, sizeof(slot->model));
    sanitize_copy(rec->client, slot->client, sizeof(slot->client));
    memcpy(slot->mcp_client, actor.mcp_client, sizeof(slot->mcp_client));
    sanitize_copy(rec->role, slot->role, sizeof(slot->role));
    sanitize_copy(rec->source, slot->source, sizeof(slot->source));
    sanitize_copy(rec->peer, slot->peer, sizeof(slot->peer));
    sanitize_copy(rec->action, slot->action, sizeof(slot->action));

    s_ring_head = (s_ring_head + 1U) % WEBRTC_ACTIVITY_RING_CAP;
    if (s_ring_count < WEBRTC_ACTIVITY_RING_CAP) {
        ++s_ring_count;
    }
    queue_audit_line_locked(slot);
    ACT_UNLOCK();

    if (resolved_out != NULL) {
        *resolved_out = actor;
    }
    return seq;
}

void webrtc_activity_end_call(uint32_t seq, uint64_t now_ms)
{
    (void)now_ms;
    if (seq == 0U) {
        return;
    }
    ACT_LOCK();
    for (size_t i = 0U; i < s_ring_count; ++i) {
        size_t idx = (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - 1U - i) %
                     WEBRTC_ACTIVITY_RING_CAP;
        if (s_ring[idx].seq == seq) {
            s_ring[idx].in_flight = false;
            break;
        }
    }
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
        s_viewer_connected = false;
        s_viewer_source[0] = '\0';
        s_viewer_peer[0] = '\0';
        s_viewer_connected_at_ms = 0U;
    } else {
        bool same = s_viewer_connected &&
                    strcmp(s_viewer_source, clean_source) == 0 &&
                    strcmp(s_viewer_peer, clean_peer) == 0;
        if (!same) {
            s_viewer_connected_at_ms = now_ms;
        }
        s_viewer_connected = true;
        memcpy(s_viewer_source, clean_source, sizeof(s_viewer_source));
        memcpy(s_viewer_peer, clean_peer, sizeof(s_viewer_peer));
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

static void sample_rates_locked(uint64_t now_ms)
{
    uint64_t udp_tx = __atomic_load_n(&s_udp_tx_bytes, __ATOMIC_RELAXED);
    uint64_t udp_rx = __atomic_load_n(&s_udp_rx_bytes, __ATOMIC_RELAXED);
    uint64_t api_tx = __atomic_load_n(&s_api_tx_bytes, __ATOMIC_RELAXED);
    uint64_t api_rx = __atomic_load_n(&s_api_rx_bytes, __ATOMIC_RELAXED);

    if (s_last_rate_ms == 0U) {
        s_last_rate_ms = now_ms > 0U ? now_ms : 1U;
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

void webrtc_activity_get_snapshot_at(uint64_t now_ms,
                                     webrtc_transport_activity_snapshot_t *out)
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

    out->event_count = s_ring_count;
    for (size_t i = 0U; i < s_ring_count; ++i) {
        size_t idx = (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - 1U - i) %
                     WEBRTC_ACTIVITY_RING_CAP;
        webrtc_transport_activity_event_t ev = s_ring[idx];
        if (ev.at_ms > 0U && now_ms >= ev.at_ms) {
            ev.age_ms = now_ms - ev.at_ms;
            ev.active = ev.in_flight ||
                        ev.age_ms <= WEBRTC_ACTIVITY_ACTIVE_WINDOW_MS;
        } else {
            ev.age_ms = 0U;
            ev.active = ev.in_flight;
        }
        out->events[i] = ev;
        if (ev.active && !out->has_active_agent) {
            out->has_active_agent = true;
            out->active_agent = ev;
            out->active_agent_is_input = ev.is_input;
        } else if (ev.active && ev.is_input && !out->active_agent_is_input) {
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

    for (size_t i = 0U; i < s_ring_count; ++i) {
        size_t idx = (s_ring_head + WEBRTC_ACTIVITY_RING_CAP - 1U - i) %
                     WEBRTC_ACTIVITY_RING_CAP;
        const webrtc_transport_activity_event_t *ev = &s_ring[idx];
        if (i == 0U && ev->agent[0] != '\0') {
            out->has_last_agent = true;
            memcpy(out->last_agent, ev->agent, sizeof(out->last_agent));
            memcpy(out->last_model, ev->model, sizeof(out->last_model));
        }
        bool active = ev->in_flight ||
                      (ev->at_ms > 0U && now_ms >= ev->at_ms &&
                       (now_ms - ev->at_ms) <= WEBRTC_ACTIVITY_ACTIVE_WINDOW_MS);
        if (active && (!out->has_active_agent ||
                       (ev->is_input && !out->active_agent_is_input))) {
            out->has_active_agent = true;
            out->active_agent_is_input = ev->is_input;
            memcpy(out->active_agent, ev->agent, sizeof(out->active_agent));
            memcpy(out->active_token, ev->token, sizeof(out->active_token));
            memcpy(out->active_model, ev->model, sizeof(out->active_model));
            memcpy(out->active_action, ev->action, sizeof(out->active_action));
        }
    }
    ACT_UNLOCK();
}

void webrtc_transport_get_activity_summary(
    webrtc_transport_activity_summary_t *out)
{
    webrtc_activity_get_summary_at(act_now_ms(), out);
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
                                   bool card_available, uint64_t file_bytes)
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
    ACT_UNLOCK();
}

void webrtc_activity_set_sd_status(bool card_available, uint64_t file_bytes)
{
    ACT_LOCK();
    s_sd_card_available = card_available;
    if (card_available) {
        s_sd_file_bytes = file_bytes;
    }
    ACT_UNLOCK();
}

static bool extract_json_string(const char *line, size_t len, const char *key,
                                char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    char pat[32];
    int pn = snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    if (pn <= 0 || (size_t)pn >= sizeof(pat)) {
        return false;
    }
    const char *end = line + len;
    const char *p = line;
    while ((size_t)(end - p) >= (size_t)pn) {
        if (memcmp(p, pat, (size_t)pn) == 0) {
            p += pn;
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
            return true;
        }
        ++p;
    }
    return false;
}

static int64_t extract_json_i64(const char *line, size_t len, const char *key)
{
    char pat[32];
    int pn = snprintf(pat, sizeof(pat), "\"%s\":", key);
    if (pn <= 0 || (size_t)pn >= sizeof(pat)) {
        return 0;
    }
    const char *end = line + len;
    for (const char *p = line; (size_t)(end - p) >= (size_t)pn; ++p) {
        if (memcmp(p, pat, (size_t)pn) == 0) {
            return strtoll(p + pn, NULL, 10);
        }
    }
    return 0;
}

static bool extract_json_bool(const char *line, size_t len, const char *key)
{
    char pat[32];
    int pn = snprintf(pat, sizeof(pat), "\"%s\":true", key);
    if (pn <= 0 || (size_t)pn >= sizeof(pat)) {
        return false;
    }
    const char *end = line + len;
    for (const char *p = line; (size_t)(end - p) >= (size_t)pn; ++p) {
        if (memcmp(p, pat, (size_t)pn) == 0) {
            return true;
        }
    }
    return false;
}

size_t webrtc_activity_hydrate_jsonl(const char *jsonl, size_t len)
{
    if (jsonl == NULL || len == 0U) {
        return 0U;
    }
    size_t loaded = 0U;
    ACT_LOCK();
    if (s_ring_count > 0U) {
        ACT_UNLOCK();
        return 0U;
    }
    const char *p = jsonl;
    const char *end = jsonl + len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t llen = nl != NULL ? (size_t)(nl - p) : (size_t)(end - p);
        if (llen >= 2U && p[0] == '{' && p[llen - 1U] == '}') {
            webrtc_transport_activity_event_t *slot = &s_ring[s_ring_head];
            memset(slot, 0, sizeof(*slot));
            slot->seq = s_next_seq++;
            slot->at_ms = 0U;
            slot->unix_sec = extract_json_i64(p, llen, "ts");
            slot->is_input = extract_json_bool(p, llen, "input");
            slot->in_flight = false;
            slot->from_sd = true;
            extract_json_string(p, llen, "token", slot->token,
                                sizeof(slot->token));
            extract_json_string(p, llen, "agent", slot->agent,
                                sizeof(slot->agent));
            extract_json_string(p, llen, "model", slot->model,
                                sizeof(slot->model));
            extract_json_string(p, llen, "client", slot->client,
                                sizeof(slot->client));
            extract_json_string(p, llen, "mcp", slot->mcp_client,
                                sizeof(slot->mcp_client));
            extract_json_string(p, llen, "role", slot->role,
                                sizeof(slot->role));
            extract_json_string(p, llen, "source", slot->source,
                                sizeof(slot->source));
            extract_json_string(p, llen, "peer", slot->peer,
                                sizeof(slot->peer));
            extract_json_string(p, llen, "action", slot->action,
                                sizeof(slot->action));
            if (slot->agent[0] != '\0' || slot->action[0] != '\0') {
                s_ring_head = (s_ring_head + 1U) % WEBRTC_ACTIVITY_RING_CAP;
                if (s_ring_count < WEBRTC_ACTIVITY_RING_CAP) {
                    ++s_ring_count;
                }
                ++loaded;
            }
        }
        p = nl != NULL ? nl + 1 : end;
    }
    ACT_UNLOCK();
    return loaded;
}
