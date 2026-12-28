#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile

component = Path(__file__).resolve().parents[1]
source = (component / "api_http.c").read_text()


def between(start, end):
    return source[source.index(start):source.index(end)]


helpers = between("static void copy_utf8_str(", "static void copy_json_str(")
nul_check = between("static bool json_has_embedded_nul(", "static uint32_t parse_hex_color_u32(")
act_mode = between("static int json_top_level_activate_mode(", "static bool drain_request_body_bounded(")
card_cache = between("static bool json_has_trailing_nonspace(", "static esp_err_t ingest_display_card_json_internal(")
sd_flush = between("static void api_flush_audit_locked(", "static void audit_sd_task(")

harness = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NOT_FOUND -2
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)
#define API_DISPLAY_CARD_BODY_MAX 8192U
#define JETKVM_AUDIT_OFFSET_TAIL UINT64_MAX

static bool s_sd_hydrated;
static int64_t s_last_audit_flush_ms;
static int s_audit_io_mutex_obj;
static int *s_audit_io_mutex = &s_audit_io_mutex_obj;
static int s_display_card_cache_mutex_obj;
static int *s_display_card_cache_mutex = &s_display_card_cache_mutex_obj;
static int s_lock;
#define portENTER_CRITICAL(l) ((void)(l))
#define portEXIT_CRITICAL(l) ((void)(l))
static uint64_t s_external_display_card_until_ms;
static char *s_last_display_card_json;
static size_t s_last_display_card_len;
static uint64_t s_last_display_card_at_ms;

static bool mock_card_avail = true;
static const char *mock_tail = "";
static unsigned mock_notify_removed_calls;
static unsigned mock_anchor_empty_calls;
static unsigned mock_hydrate_calls;
static unsigned mock_consume_calls;
static bool mock_activity_hydrated;
static const char *mock_pending_line = "{\"v\":2,\"seq\":1}\n";
static size_t mock_pending_len = 17;

static void *jetkvm_memory_policy_control_alloc(size_t n) { return calloc(1, n); }
static void jetkvm_memory_policy_control_free(void *p) { free(p); }
static int xSemaphoreTake(int *m, unsigned wait) { (void)m; (void)wait; return pdTRUE; }
static void xSemaphoreGive(int *m) { (void)m; }
static int64_t esp_timer_get_time(void) { return 10000000LL; }
static size_t webrtc_activity_pending_audit_bytes(void) { return mock_pending_len; }
static size_t webrtc_activity_peek_audit(char *buf, size_t cap, uint32_t *lines)
{
    if (mock_pending_len == 0) return 0;
    size_t n = mock_pending_len < cap ? mock_pending_len : cap;
    memcpy(buf, mock_pending_line, n);
    *lines = 1;
    return n;
}
static void webrtc_activity_consume_audit(size_t n, uint32_t lines, bool avail, uint64_t fb, uint8_t segs)
{
    (void)n; (void)lines; (void)avail; (void)fb; (void)segs;
    ++mock_consume_calls;
    mock_pending_len = 0;
}
static void webrtc_activity_set_sd_status(bool avail, uint64_t fb, uint8_t segs)
{
    (void)avail; (void)fb; (void)segs;
}
static void webrtc_activity_notify_sd_removed(void)
{
    ++mock_notify_removed_calls;
    mock_activity_hydrated = false;
}
static void webrtc_activity_anchor_empty_sd(void)
{
    ++mock_anchor_empty_calls;
    mock_activity_hydrated = true;
}
static size_t webrtc_activity_hydrate_jsonl(const char *buf, size_t len)
{
    (void)buf; (void)len;
    ++mock_hydrate_calls;
    mock_activity_hydrated = true;
    return 1;
}
static bool webrtc_activity_is_hydrated(void) { return mock_activity_hydrated; }

static esp_err_t jetkvm_virtual_media_read_audit_segment(
    uint8_t seg, uint64_t off, char *buf, size_t cap, size_t *out_len,
    uint64_t *file_bytes, uint8_t *seg_count, bool *card_avail)
{
    (void)seg; (void)off;
    *card_avail = mock_card_avail;
    *seg_count = mock_card_avail ? 1 : 0;
    if (!mock_card_avail) {
        *out_len = 0;
        *file_bytes = 0;
        return ESP_ERR_NOT_FOUND;
    }
    size_t n = strlen(mock_tail);
    if (n >= cap) n = cap - 1;
    memcpy(buf, mock_tail, n);
    buf[n] = '\0';
    *out_len = n;
    *file_bytes = n;
    return ESP_OK;
}

static esp_err_t jetkvm_virtual_media_append_audit(
    const char *buf, size_t len, uint64_t *file_bytes, uint8_t *seg_count,
    bool *card_avail)
{
    (void)buf; (void)len;
    *card_avail = mock_card_avail;
    if (!mock_card_avail) {
        *file_bytes = 0;
        *seg_count = 0;
        return ESP_ERR_NOT_FOUND;
    }
    *file_bytes = len;
    *seg_count = 1;
    return ESP_OK;
}

static void api_try_hydrate_from_sd_locked(void);
''' + helpers + "\n" + nul_check + "\n" + act_mode + "\n" + card_cache + "\n" + sd_flush + r'''

int main(void)
{
    char dst[10];
    copy_utf8_str("\xe6\x9d\xb1\xe4\xba\xac\xe2\x9b\x84.3mf", dst, 6);
    assert(strcmp(dst, "\xe6\x9d\xb1") == 0);
    copy_utf8_str("\xe6\x9d\xb1\xe4\xba\xac\xe2\x9b\x84.3mf", dst, 7);
    assert(strcmp(dst, "\xe6\x9d\xb1\xe4\xba\xac") == 0);
    copy_utf8_str("abcdef", dst, 4);
    assert(strcmp(dst, "abc") == 0);

    const char raw_nul[] = "{\"layout\":\"pulse\0extra\"}";
    assert(json_has_embedded_nul(raw_nul, sizeof(raw_nul) - 1));
    const char esc_nul[] = "{\"layout\":\"pulse\\u0000extra\"}";
    assert(json_has_embedded_nul(esc_nul, strlen(esc_nul)));
    const char escaped_bs[] = "{\"layout\":\"pulse\\\\u0000extra\"}";
    assert(!json_has_embedded_nul(escaped_bs, strlen(escaped_bs)));
    const char clean[] = "{\"layout\":\"pulse\",\"activate\":false}";
    assert(!json_has_embedded_nul(clean, strlen(clean)));
    assert(json_top_level_activate_mode(clean, strlen(clean)) == 0);

    mock_card_avail = true;
    mock_tail = "";
    api_flush_audit(true);
    assert(s_sd_hydrated);
    assert(mock_anchor_empty_calls == 1);
    assert(mock_consume_calls == 1);

    mock_pending_len = 17;
    mock_card_avail = false;
    api_flush_audit(true);
    assert(!s_sd_hydrated);
    assert(mock_notify_removed_calls == 1);

    mock_card_avail = true;
    mock_tail = "{\"v\":2,\"seq\":5}\n";
    api_flush_audit(true);
    assert(s_sd_hydrated);
    assert(mock_hydrate_calls == 1);
    assert(mock_consume_calls == 2);

    assert(external_display_card_hold_ms(45, 5) == 40000ULL);
    assert(external_display_card_hold_ms(10, 25) == 5000ULL);
    assert(external_display_card_hold_ms(3600, 0) == 3600000ULL);

    const char *ws = "  \t\r\n";
    assert(!json_has_trailing_nonspace(ws, ws + strlen(ws)));
    const char *inj = "},\"injected\":true";
    assert(json_has_trailing_nonspace(inj, inj + strlen(inj)));

    cache_accepted_display_card(NULL, 5, 1000ULL, false);
    assert(s_last_display_card_len == 0U);
    cache_accepted_display_card(clean, 0, 1000ULL, false);
    assert(s_last_display_card_len == 0U);
    cache_accepted_display_card(clean, strlen(clean), 1234ULL, false);
    assert(s_last_display_card_json != NULL);
    assert(s_last_display_card_len == strlen(clean));
    assert(strcmp(s_last_display_card_json, clean) == 0);
    assert(s_last_display_card_at_ms == 1234ULL);
    s_external_display_card_until_ms = 5000ULL;
    cache_accepted_display_card("{\"layout\":\"pulse\"}", 18, 2000ULL, true);
    assert(strcmp(s_last_display_card_json, clean) == 0);
    cache_accepted_display_card("ignored", API_DISPLAY_CARD_BODY_MAX + 1U, 2000ULL, false);
    assert(s_last_display_card_len == strlen(clean));
    assert(strcmp(s_last_display_card_json, clean) == 0);
    free(s_last_display_card_json);
    s_last_display_card_json = NULL;

    puts("Display card helpers & SD hot-swap flush tests: PASS");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as td:
    c_path = Path(td) / "test_display_card_helpers.c"
    bin_path = Path(td) / "test_display_card_helpers"
    c_path.write_text(harness)
    subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
         str(c_path), "-o", str(bin_path)],
        check=True,
    )
    subprocess.run([str(bin_path)], check=True)
