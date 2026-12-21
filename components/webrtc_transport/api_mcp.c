/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include "api_server.h"
#include "webrtc_activity.h"
#include "webrtc_audit_rpc.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "jetkvm_hid_input.h"
#include "jetkvm_keyboard_layout.h"
#include "jetkvm_memory_policy.h"
#include "jetkvm_ota.h"
#include "mbedtls/base64.h"
#include "webrtc_api_screen.h"

#define MCP_SETTLE_DELAY_MS 120U
#define MCP_SETTLE_INTERVAL_MS 80U
#define MCP_SETTLE_TIMEOUT_US 1200000LL
#define MCP_TYPE_DELAY_MS 20U
#define MCP_KEY_DELAY_MS 50U
#define MCP_MAX_SCROLL 30
#define MCP_MAX_KEY_REPEAT 50
#define MCP_MAX_TYPE_TEXT 2000U
#define MCP_DRAG_STEPS 12
#define MCP_RELEASE_ATTEMPTS 10
#if CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP
#define MCP_MAX_BATCH_STEPS 32U
#define MCP_MAX_BATCH_WAIT_MS 5000
#define MCP_BATCH_REGION_PAD 160
#endif
/* A multiple of 3, so every chunk but the last has no padding. */
#define MCP_BASE64_INPUT_BYTES 3072U

static const char *TAG = "api_mcp";

static const char MCP_INSTRUCTIONS[] =
    "This server operates the computer that is connected to a JetKVM, "
    "through its screen, keyboard and mouse. Start with the screenshot tool. "
    "All coordinates are pixels in the screenshot image. Each action returns "
    "a new screenshot. A person can watch the screen, and can take control "
    "of the keyboard and mouse at any time. When OS Services reads the "
    "screen, a result with a screenshot also lists the windows and the "
    "controls of the focused window, one per line with x,y and "
    "widthxheight in screenshot pixels. * marks the focused window, and "
    "indentation shows nesting. For exact text, use copy_text, paste_text "
    "and terminal; they need OS Services on the connected computer."
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
    " Every screenshot result reports a Baseline number; pass that baseline "
    "argument on the next screenshot or input call to receive only the "
    "changed region, or omit baseline for a full screen."
#endif
    ;

static const char *const MCP_PROTOCOL_VERSIONS[] = {
    "2025-06-18", "2025-03-26", "2024-11-05",
};

typedef struct {
    bool is_error;
    char text[640];
    /* A text too long for `text`; it replaces it. It is long_text_heap, or
     * a string of long_text_json. */
    const char *long_text;
    char *long_text_heap;
    cJSON *long_text_json;
    const char *note;
#if CONFIG_JETKVM_EXP_ENCODER_SETTLE
    char settle_note[96];
#endif
    jetkvm_video_screenshot_t screenshot;
    /* The screen elements after the screenshot, in PSRAM. */
    char *elements;
} tool_result_t;

typedef struct {
    api_call_t *call;
    const cJSON *args;
    tool_result_t *result;
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
    uint32_t baseline;
#endif
} tool_run_t;

typedef bool (*tool_fn)(tool_run_t *run);

static webrtc_transport_screen_elements_t s_screen_elements;

void webrtc_transport_set_screen_elements(
    webrtc_transport_screen_elements_t elements)
{
    s_screen_elements = elements;
}

/* area is in pixels of a picture of picture_width x picture_height; four
 * zeros: all of it. */
static void add_elements(tool_run_t *run, int picture_width,
                         int picture_height, const uint16_t area[4])
{
    const jetkvm_video_screenshot_t *shot = &run->result->screenshot;
    if (s_screen_elements && shot->jpeg) {
        run->result->elements =
            s_screen_elements((uint16_t)picture_width,
                              (uint16_t)picture_height, area, !shot->guest);
    }
}

static void add_screen_elements(tool_run_t *run)
{
    static const uint16_t whole[4] = { 0 };
    add_elements(run, run->result->screenshot.width,
                 run->result->screenshot.height, whole);
}

static bool fail(tool_run_t *run, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(run->result->text, sizeof(run->result->text), format, arguments);
    va_end(arguments);
    return false;
}

static bool done(tool_run_t *run, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(run->result->text, sizeof(run->result->text), format, arguments);
    va_end(arguments);
    return true;
}

static bool arg_number(tool_run_t *run, const char *name, int *value)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(run->args, name);
    if (!cJSON_IsNumber(item) || item->valuedouble < -1e9 ||
        item->valuedouble > 1e9) {
        return fail(run, "%s must be a number", name);
    }
    *value = (int)item->valuedouble;
    return true;
}

static bool arg_number_or(tool_run_t *run, const char *name, int fallback,
                          int *value)
{
    if (!cJSON_GetObjectItemCaseSensitive(run->args, name)) {
        *value = fallback;
        return true;
    }
    return arg_number(run, name, value);
}

static const char *arg_text(const tool_run_t *run, const char *name,
                            const char *fallback)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(run->args, name);
    return cJSON_IsString(item) && item->valuestring[0] != '\0' ?
        item->valuestring : fallback;
}

static void activity(const tool_run_t *run, const char *action)
{
    api_report_activity_ex(run->call, action, NULL, false, NULL, true);
}

static void view_activity(const tool_run_t *run, const char *action)
{
    api_report_activity_ex(run->call, action, NULL, false, NULL, false);
}

/* Runs a JSON-RPC method of the JetKVM. `params` is consumed. With
 * `as_token` the role of the token and the priority of a person apply; a
 * tool reads the state that it needs without them. false with the reason in
 * `error`; else *result is the result, which the caller deletes. */
static bool call_method(tool_run_t *run, const char *method, cJSON *params,
                        bool as_token, cJSON **result, char *error,
                        size_t error_capacity)
{
    *result = NULL;
    jetkvm_api_error_t refused;
    if (as_token && !api_method_allowed(run->call, method, &refused)) {
        cJSON_Delete(params);
        snprintf(error, error_capacity, "%s", refused.message);
        return false;
    }
    cJSON *request = cJSON_CreateObject();
    bool built = request &&
        cJSON_AddStringToObject(request, "jsonrpc", "2.0") &&
        cJSON_AddNumberToObject(request, "id", 1) &&
        cJSON_AddStringToObject(request, "method", method);
    if (params) {
        if (built && cJSON_AddItemToObject(request, "params", params)) {
            params = NULL;
        } else {
            built = false;
        }
    }
    cJSON_Delete(params);
    char *text = built ? cJSON_PrintUnformatted(request) : NULL;
    cJSON_Delete(request);
    const char *reply = NULL;
    size_t reply_size = 0;
    cJSON *parsed = NULL;
    if (text && api_rpc_run(run->call, text, strlen(text), &reply,
                            &reply_size)) {
        parsed = cJSON_ParseWithLength(reply, reply_size);
    }
    cJSON_free(text);
    if (!parsed) {
        snprintf(error, error_capacity,
                 "the JetKVM did not answer the method %s", method);
        return false;
    }
    const cJSON *failure = cJSON_GetObjectItemCaseSensitive(parsed, "error");
    if (failure) {
        const cJSON *message =
            cJSON_GetObjectItemCaseSensitive(failure, "message");
        const cJSON *data = cJSON_GetObjectItemCaseSensitive(failure, "data");
        if (cJSON_IsString(data) && data->valuestring[0] != '\0' && as_token) {
            snprintf(error, error_capacity, "%s: %s",
                     cJSON_IsString(message) ? message->valuestring : "Error",
                     data->valuestring);
        } else {
            const cJSON *reason = cJSON_IsString(data) ? data : message;
            snprintf(error, error_capacity, "%s",
                     cJSON_IsString(reason) ? reason->valuestring : "Error");
        }
        cJSON_Delete(parsed);
        return false;
    }
    *result = cJSON_DetachItemFromObjectCaseSensitive(parsed, "result");
    cJSON_Delete(parsed);
    if (!*result) {
        snprintf(error, error_capacity,
                 "the JetKVM did not answer the method %s", method);
        return false;
    }
    return true;
}

static bool screen_view(tool_run_t *run, jetkvm_api_screen_t *screen)
{
    const jetkvm_video_screenshot_request_t probe = {
        .sizes_only = true,
    };
    jetkvm_video_screenshot_t screenshot = { 0 };
    const char *reason = api_screenshot(&probe, &screenshot);
    if (reason) {
        return fail(run, "%s", reason);
    }
    *screen = (jetkvm_api_screen_t) {
        .source_width = screenshot.source_width,
        .source_height = screenshot.source_height,
        .shown_width = screenshot.shown_width,
        .shown_height = screenshot.shown_height,
        .view_width = screenshot.width,
        .view_height = screenshot.height,
    };
    return true;
}

typedef struct {
    int x;
    int y;
    jetkvm_api_point_t at;
} tool_point_t;

static bool arg_point(tool_run_t *run, const jetkvm_api_screen_t *screen,
                      const char *x_name, const char *y_name,
                      tool_point_t *point)
{
    if (!arg_number(run, x_name, &point->x) ||
        !arg_number(run, y_name, &point->y)) {
        return false;
    }
    if (!jetkvm_api_screen_point(screen, point->x, point->y, &point->at)) {
        return fail(run, "the point %d,%d is outside the %dx%d screenshot",
                    point->x, point->y, screen->view_width,
                    screen->view_height);
    }
    return true;
}

#if CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
static uint64_t dirty_token_key(const tool_run_t *run)
{
    uint64_t h = 14695981039346656037ULL;
    if (run && run->call) {
        for (const char *p = run->call->identity.id; *p; ++p) {
            h = (h ^ (uint8_t)*p) * 1099511628211ULL;
        }
    }
    return h ? h : 1ULL;
}

static bool parse_baseline_arg(tool_run_t *run)
{
    run->baseline = 0U;
    if (!run->args) {
        return true;
    }
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(run->args, "baseline");
    if (!item || cJSON_IsNull(item)) {
        return true;
    }
    if (!cJSON_IsNumber(item) || item->valuedouble < -2147483648.0 ||
        item->valuedouble > 2147483647.0 ||
        item->valuedouble != (double)(int64_t)item->valuedouble) {
        return fail(run, "baseline must be an integer");
    }
    const int64_t v = (int64_t)item->valuedouble;
    if (v >= 1 && v <= 999999999) {
        run->baseline = (uint32_t)v;
    }
    return true;
}
#endif

static uint32_t dirty_owner_tag(const tool_run_t *run)
{
    uint32_t h = 2166136261U;
    if (run && run->call) {
        for (const char *p = run->call->identity.id; *p; ++p) {
            h = (h ^ (uint8_t)*p) * 16777619U;
        }
        h = (h ^ 0xffU) * 16777619U;
        for (const char *p = run->call->header_agent; *p; ++p) {
            h = (h ^ (uint8_t)*p) * 16777619U;
        }
    }
    return h ? h : 1U;
}
#endif

static const char *settled_screenshot_ex(tool_run_t *run,
                                         jetkvm_video_screenshot_t *screenshot,
                                         bool force_full)
{
    (void)run;
    (void)force_full;
    const jetkvm_video_screenshot_request_t whole = {
#if CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
        .dirty_region = true,
        .dirty_reset = force_full,
        .dirty_owner = dirty_owner_tag(run),
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
        .dirty_token_key = dirty_token_key(run),
        .dirty_baseline = force_full ? 0U : (run ? run->baseline : 0U),
#endif
#else
        0
#endif
    };
    api_delay_ms(MCP_SETTLE_DELAY_MS);
#if CONFIG_JETKVM_EXP_ENCODER_SETTLE
    jetkvm_video_encoder_settle_info_t info = { 0 };
    jetkvm_video_encoder_settle_t st = jetkvm_video_wait_encoder_settled(
        120U, (uint32_t)(MCP_SETTLE_TIMEOUT_US / 1000), &info);
    if (st == JETKVM_VIDEO_ENCODER_SETTLE_SETTLED ||
        st == JETKVM_VIDEO_ENCODER_SETTLE_TIMEOUT) {
        if (run && run->result) {
            snprintf(run->result->settle_note, sizeof(run->result->settle_note),
                     "settle=%s waited_ms=%u p_min=%u p_last=%u run=%u/%u",
                     st == JETKVM_VIDEO_ENCODER_SETTLE_SETTLED ?
                         "encoder_settled" : "encoder_timeout",
                     (unsigned)info.waited_ms, (unsigned)info.p_min_bytes,
                     (unsigned)info.p_last_bytes, (unsigned)info.run_frames,
                     (unsigned)info.target_frames);
            run->result->note = run->result->settle_note;
        }
        return api_screenshot(&whole, screenshot);
    }
    if (st == JETKVM_VIDEO_ENCODER_SETTLE_ABORTED) {
        return api_screenshot(&whole, screenshot);
    }
    if (run && run->result) {
        snprintf(run->result->settle_note, sizeof(run->result->settle_note),
                 "settle=probe_fallback");
        run->result->note = run->result->settle_note;
    }
#endif
    /* Each probe costs the video stream a frame, so the probe that finds
     * the screen unchanged also gives the JPEG. */
    jetkvm_video_screenshot_request_t probe = {
        .fingerprint_only = true,
        .settle_ms = (uint16_t)(MCP_SETTLE_TIMEOUT_US / 1000),
#if CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
        .dirty_region = true,
        .dirty_reset = force_full,
        .dirty_owner = dirty_owner_tag(run),
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
        .dirty_token_key = dirty_token_key(run),
        .dirty_baseline = force_full ? 0U : (run ? run->baseline : 0U),
#endif
#endif
    };
    const int64_t deadline = esp_timer_get_time() + MCP_SETTLE_TIMEOUT_US;
    for (;;) {
        const char *reason = api_screenshot(&probe, screenshot);
#if CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
        if (reason || screenshot->jpeg || screenshot->dirty_unchanged) {
            return reason;
        }
#else
        if (reason || screenshot->jpeg) {
            return reason;
        }
#endif
        if (esp_timer_get_time() > deadline) {
            break;
        }
        probe.jpeg_if_unchanged = true;
        probe.unchanged_fingerprint = screenshot->fingerprint;
        api_delay_ms(MCP_SETTLE_INTERVAL_MS);
    }
    return api_screenshot(&whole, screenshot);
}

static bool after_action_v(tool_run_t *run, bool force_full,
                           const char *format, va_list arguments)
{
    char text[sizeof(run->result->text)];
    vsnprintf(text, sizeof(text), format, arguments);
    const char *reason =
        settled_screenshot_ex(run, &run->result->screenshot, force_full);
    if (reason) {
        return done(run, "%s No screenshot: %s.", text, reason);
    }
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
    const jetkvm_video_screenshot_t *shot = &run->result->screenshot;
    if (!force_full && shot->dirty_unchanged) {
        if (shot->dirty_baseline != 0U) {
            return done(run,
                        "%s Changed region: 0,0 0x0 (unchanged in %ux%u). "
                        "Baseline: %u (pass baseline: %u for only the changed "
                        "region).",
                        text, (unsigned)shot->width, (unsigned)shot->height,
                        (unsigned)shot->dirty_baseline,
                        (unsigned)shot->dirty_baseline);
        }
        return done(run, "%s Changed region: 0,0 0x0 (unchanged in %ux%u).",
                    text, (unsigned)shot->width, (unsigned)shot->height);
    }
    if (!force_full && shot->dirty_cropped) {
        const uint16_t area[4] = {
            shot->dirty_x, shot->dirty_y,
            shot->jpeg_width, shot->jpeg_height,
        };
        add_elements(run, shot->width, shot->height, area);
        if (shot->dirty_baseline != 0U) {
            return done(run,
                        "%s Changed region: %u,%u %ux%u in %ux%u. Baseline: "
                        "%u (pass baseline: %u for only the changed region).",
                        text, (unsigned)shot->dirty_x, (unsigned)shot->dirty_y,
                        (unsigned)shot->jpeg_width,
                        (unsigned)shot->jpeg_height,
                        (unsigned)shot->width, (unsigned)shot->height,
                        (unsigned)shot->dirty_baseline,
                        (unsigned)shot->dirty_baseline);
        }
        return done(run, "%s Changed region: %u,%u %ux%u in %ux%u.",
                    text, (unsigned)shot->dirty_x, (unsigned)shot->dirty_y,
                    (unsigned)shot->jpeg_width,
                    (unsigned)shot->jpeg_height,
                    (unsigned)shot->width, (unsigned)shot->height);
    }
    add_screen_elements(run);
    if (!force_full && shot->dirty_scheduled_full &&
        shot->dirty_baseline != 0U) {
        return done(run,
                    "%s Scheduled full frame (%ux%u). Baseline: %u (pass "
                    "baseline: %u for only the changed region).",
                    text, (unsigned)shot->width, (unsigned)shot->height,
                    (unsigned)shot->dirty_baseline,
                    (unsigned)shot->dirty_baseline);
    }
    if (shot->dirty_baseline != 0U) {
        return done(run,
                    "%s Baseline: %u (pass baseline: %u for only the changed "
                    "region).",
                    text, (unsigned)shot->dirty_baseline,
                    (unsigned)shot->dirty_baseline);
    }
    return done(run, "%s", text);
#elif CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
    if (!force_full) {
        const jetkvm_video_screenshot_t *shot = &run->result->screenshot;
        if (shot->dirty_unchanged) {
            return done(run,
                        "%s Changed region: 0,0 0x0 (unchanged in %ux%u).",
                        text, (unsigned)shot->width, (unsigned)shot->height);
        }
        if (shot->dirty_cropped) {
            const uint16_t area[4] = {
                shot->dirty_x, shot->dirty_y,
                shot->jpeg_width, shot->jpeg_height,
            };
            add_elements(run, shot->width, shot->height, area);
            return done(run, "%s Changed region: %u,%u %ux%u in %ux%u.",
                        text, (unsigned)shot->dirty_x, (unsigned)shot->dirty_y,
                        (unsigned)shot->jpeg_width,
                        (unsigned)shot->jpeg_height,
                        (unsigned)shot->width, (unsigned)shot->height);
        }
    }
    add_screen_elements(run);
    return done(run, "%s", text);
#else
    add_screen_elements(run);
    return done(run, "%s", text);
#endif
}

static bool after_action(tool_run_t *run, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    bool ok = after_action_v(run, false, format, arguments);
    va_end(arguments);
    return ok;
}

#if CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP
static bool after_action_full(tool_run_t *run, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    bool ok = after_action_v(run, true, format, arguments);
    va_end(arguments);
    return ok;
}
#endif

static bool input_allowed(tool_run_t *run)
{
    jetkvm_api_error_t error;
    if (api_input_allowed(run->call, &error)) {
        return true;
    }
    return fail(run, "%s", error.message);
}

static bool send_failed(tool_run_t *run)
{
    return fail(run, "the JetKVM could not send the input: its USB "
                     "connection to the computer is not ready");
}

static bool send_event(tool_run_t *run, const jetkvm_hidrpc_event_t *event)
{
    if (jetkvm_hid_input_submit_local_event(event) ==
        JETKVM_HID_INPUT_SUBMIT_ACCEPTED) {
        return true;
    }
    return send_failed(run);
}

static bool abs_mouse(tool_run_t *run, int x, int y, uint8_t buttons)
{
    const jetkvm_hidrpc_event_t event = {
        .type = JETKVM_HIDRPC_EVENT_ABS_MOUSE_REPORT,
        .data.abs_mouse = { .x = x, .y = y, .buttons = buttons },
    };
    return send_event(run, &event);
}

static bool pointer(tool_run_t *run, int x, int y)
{
    if (!input_allowed(run)) {
        return false;
    }
    cJSON *devices = NULL;
    char error[160];
    if (!call_method(run, "getUsbDevices", NULL, false, &devices, error,
                     sizeof(error))) {
        return fail(run, "%s", error);
    }
    bool absolute = cJSON_IsTrue(
        cJSON_GetObjectItemCaseSensitive(devices, "absolute_mouse"));
    cJSON_Delete(devices);
    if (!absolute) {
        return fail(run, "the pointer needs the absolute mouse, and it is "
                         "off. A person can turn it on in the USB device "
                         "settings of the JetKVM");
    }
    return abs_mouse(run, x, y, 0);
}

/* A full input queue refuses a report for a moment. A button that stays
 * down at the host changes each later click into a drag. */
static bool release_buttons(int x, int y, int attempts)
{
    const jetkvm_hidrpc_event_t release = {
        .type = JETKVM_HIDRPC_EVENT_ABS_MOUSE_REPORT,
        .data.abs_mouse = { .x = x, .y = y },
    };
    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (attempt > 0) {
            api_delay_ms(20);
        }
        if (jetkvm_hid_input_submit_local_event(&release) ==
            JETKVM_HID_INPUT_SUBMIT_ACCEPTED) {
            return true;
        }
    }
    return false;
}

static bool tool_click(tool_run_t *run)
{
    static const char *const names[] = { "left", "right", "middle" };
    static const char *const verbs[] = {
        "Clicked", "Right-clicked", "Middle-clicked",
    };
    static const uint8_t masks[] = { 1, 2, 4 };
    jetkvm_api_screen_t screen;
    tool_point_t at;
    if (!screen_view(run, &screen) ||
        !arg_point(run, &screen, "x", "y", &at)) {
        return false;
    }
    const char *name = arg_text(run, "button", "left");
    size_t button = 0;
    while (button < 3 && strcmp(names[button], name) != 0) {
        ++button;
    }
    if (button == 3) {
        return fail(run, "button must be left, right or middle");
    }
    int count = 1;
    if (!arg_number_or(run, "count", 1, &count) || count < 1 || count > 3) {
        return fail(run, "count must be 1, 2 or 3");
    }
    char action[96];
    if (count > 1) {
        snprintf(action, sizeof(action), "%s %d times at %d, %d",
                 verbs[button], count, at.at.screen_x, at.at.screen_y);
    } else {
        snprintf(action, sizeof(action), "%s at %d, %d", verbs[button],
                 at.at.screen_x, at.at.screen_y);
    }
    api_report_activity(run->call, action, &at.at, true, NULL);

    if (!pointer(run, at.at.hid_x, at.at.hid_y)) {
        return false;
    }
    api_delay_ms(30);
    for (int i = 0; i < count; ++i) {
        if (i > 0) {
            api_delay_ms(70);
        }
        if (!input_allowed(run)) {
            return false;
        }
        if (!abs_mouse(run, at.at.hid_x, at.at.hid_y, masks[button])) {
            return false;
        }
        api_delay_ms(40);
        if (!release_buttons(at.at.hid_x, at.at.hid_y,
                             MCP_RELEASE_ATTEMPTS)) {
            return send_failed(run);
        }
    }
    return after_action(run, "Clicked the %s button %d time(s) at %d,%d.",
                        name, count, at.x, at.y);
}

static bool tool_move(tool_run_t *run)
{
    jetkvm_api_screen_t screen;
    tool_point_t at;
    if (!screen_view(run, &screen) ||
        !arg_point(run, &screen, "x", "y", &at)) {
        return false;
    }
    char action[64];
    snprintf(action, sizeof(action), "Moved the pointer to %d, %d",
             at.at.screen_x, at.at.screen_y);
    api_report_activity(run->call, action, &at.at, false, NULL);
    if (!pointer(run, at.at.hid_x, at.at.hid_y)) {
        return false;
    }
    return after_action(run, "Moved the pointer to %d,%d.", at.x, at.y);
}

static bool tool_drag(tool_run_t *run)
{
    jetkvm_api_screen_t screen;
    tool_point_t from;
    tool_point_t to;
    if (!screen_view(run, &screen) ||
        !arg_point(run, &screen, "from_x", "from_y", &from) ||
        !arg_point(run, &screen, "to_x", "to_y", &to)) {
        return false;
    }
    char action[64];
    snprintf(action, sizeof(action), "Dragged from %d, %d", from.at.screen_x,
             from.at.screen_y);
    api_report_activity(run->call, action, &from.at, true, NULL);
    if (!pointer(run, from.at.hid_x, from.at.hid_y)) {
        return false;
    }
    api_delay_ms(40);
    int x = from.at.hid_x;
    int y = from.at.hid_y;
    for (int i = 0; i <= MCP_DRAG_STEPS; ++i) {
        if (!input_allowed(run)) {
            /* The reason of the refusal stays in the result. One attempt:
             * the person can hold a button a moment later. */
            if (i > 0) {
                (void)release_buttons(x, y, 1);
            }
            return false;
        }
        const int next_x = from.at.hid_x +
            (to.at.hid_x - from.at.hid_x) * i / MCP_DRAG_STEPS;
        const int next_y = from.at.hid_y +
            (to.at.hid_y - from.at.hid_y) * i / MCP_DRAG_STEPS;
        if (!abs_mouse(run, next_x, next_y, 1)) {
            if (i > 0) {
                (void)release_buttons(x, y, MCP_RELEASE_ATTEMPTS);
            }
            return false;
        }
        x = next_x;
        y = next_y;
        api_delay_ms(20);
    }
    if (!release_buttons(to.at.hid_x, to.at.hid_y, MCP_RELEASE_ATTEMPTS)) {
        return send_failed(run);
    }
    snprintf(action, sizeof(action), "Dragged to %d, %d", to.at.screen_x,
             to.at.screen_y);
    api_report_activity(run->call, action, &to.at, true, &from.at);
    return after_action(run, "Dragged from %d,%d to %d,%d.", from.x, from.y,
                        to.x, to.y);
}

static bool tool_scroll(tool_run_t *run)
{
    jetkvm_api_screen_t screen;
    tool_point_t at;
    if (!screen_view(run, &screen) ||
        !arg_point(run, &screen, "x", "y", &at)) {
        return false;
    }
    int amount = 3;
    if (!arg_number_or(run, "amount", 3, &amount) || amount < 1 ||
        amount > MCP_MAX_SCROLL) {
        return fail(run, "amount must be 1 to %d", MCP_MAX_SCROLL);
    }
    jetkvm_hidrpc_event_t wheel = {
        .type = JETKVM_HIDRPC_EVENT_WHEEL_REPORT,
    };
    const char *direction = arg_text(run, "direction", "");
    if (strcmp(direction, "down") == 0) {
        wheel.data.wheel.wheel_y = -1;
    } else if (strcmp(direction, "up") == 0) {
        wheel.data.wheel.wheel_y = 1;
    } else if (strcmp(direction, "right") == 0) {
        wheel.data.wheel.wheel_x = 1;
    } else if (strcmp(direction, "left") == 0) {
        wheel.data.wheel.wheel_x = -1;
    } else {
        return fail(run, "direction must be up, down, left or right");
    }
    char action[32];
    snprintf(action, sizeof(action), "Scrolled %s", direction);
    api_report_activity(run->call, action, &at.at, false, NULL);
    if (!pointer(run, at.at.hid_x, at.at.hid_y)) {
        return false;
    }
    api_delay_ms(30);
    for (int i = 0; i < amount; ++i) {
        if (!input_allowed(run) || !send_event(run, &wheel)) {
            return false;
        }
        api_delay_ms(15);
    }
    return after_action(
        run,
        "Turned the wheel %s %d step(s) at %d,%d. If the content moved the "
        "wrong way or did not move, the computer has natural scrolling: use "
        "the opposite direction.",
        direction, amount, at.x, at.y);
}

static bool run_keys(tool_run_t *run, const jetkvm_hidrpc_macro_step_t *steps,
                     size_t count)
{
    if (!input_allowed(run)) {
        return false;
    }
    uint32_t macro = 0U;
    switch (jetkvm_hid_input_submit_token_macro(steps, (uint32_t)count,
                                                &macro)) {
    case JETKVM_HID_INPUT_SUBMIT_ACCEPTED:
        break;
    case JETKVM_HID_INPUT_SUBMIT_BUSY:
    case JETKVM_HID_INPUT_SUBMIT_BACKPRESSURE:
        return fail(run, "The keyboard is in use by a paste or a macro. "
                         "Wait a few seconds and try again.");
    default:
        return fail(run, "the JetKVM could not send the input: its USB "
                         "connection to the computer is not ready");
    }
    uint32_t steps_ms = 0U;
    for (size_t i = 0; i < count; ++i) {
        steps_ms += steps[i].delay_ms;
    }
    jetkvm_api_error_t error;
    if (!api_wait_token_macro(run->call, macro, steps_ms, &error)) {
        return fail(run, "%s", error.message);
    }
    return true;
}

static size_t utf8_characters(const char *text)
{
    size_t count = 0;
    for (const unsigned char *c = (const unsigned char *)text; *c; ++c) {
        count += (*c & 0xC0U) != 0x80U;
    }
    return count;
}

static bool tool_type_text(tool_run_t *run)
{
    const char *text = arg_text(run, "text", "");
    const size_t size = strlen(text);
    if (size == 0) {
        return fail(run, "text must not be empty");
    }
    if (!jetkvm_utf8_valid((const uint8_t *)text, size)) {
        return fail(run, "text must be valid UTF-8");
    }
    const size_t characters = utf8_characters(text);
    if (characters > MCP_MAX_TYPE_TEXT) {
        return fail(run, "text must have at most %u characters. Send the "
                         "rest in a second call", MCP_MAX_TYPE_TEXT);
    }
    jetkvm_keyboard_system_t system = JETKVM_KEYBOARD_SYSTEM_WINDOWS;
    const jetkvm_keyboard_layout_t *layout =
        jetkvm_control_typing_layout(NULL, &system);
    if (!layout) {
        return fail(run, "the keyboard layout of the JetKVM is unavailable");
    }
    char layout_name[JETKVM_CONTROL_KEYBOARD_LAYOUT_CAPACITY + 16U];
    snprintf(layout_name, sizeof(layout_name), "%s layout for %s",
             jetkvm_keyboard_layout_id(layout),
             jetkvm_keyboard_system_name(system));

    jetkvm_hidrpc_macro_step_t steps[JETKVM_HIDRPC_MACRO_MAX_STEPS];
    for (int pass = 0; pass < 2; ++pass) {
        size_t step_count = 0;
        bool after_cr = false;
        size_t offset = 0;
        for (;;) {
            uint32_t character = 0;
            size_t read = jetkvm_keyboard_text_next(
                (const uint8_t *)text + offset, size - offset, true,
                &after_cr, &character);
            if (read == 0) {
                break;
            }
            offset += read;
            if (character == 0) {
                continue;
            }
            jetkvm_keyboard_stroke_t strokes[JETKVM_KEYBOARD_STROKES_MAX];
            size_t stroke_count =
                jetkvm_keyboard_layout_strokes(layout, character, strokes);
            if (stroke_count == 0) {
                return fail(run, "the character U+%04X at byte %u of the "
                                 "text is not on the keyboard of the JetKVM "
                                 "(%s). Use paste_text",
                            (unsigned)character, (unsigned)(offset - read),
                            layout_name);
            }
            if (pass == 0) {
                continue;
            }
            if (step_count + 2U * stroke_count > JETKVM_HIDRPC_MACRO_MAX_STEPS) {
                if (!run_keys(run, steps, step_count)) {
                    return false;
                }
                step_count = 0;
            }
            for (size_t i = 0; i < stroke_count; ++i) {
                steps[step_count++] = (jetkvm_hidrpc_macro_step_t) {
                    .modifier = strokes[i].modifier,
                    .keys = { strokes[i].key },
                    .delay_ms = MCP_TYPE_DELAY_MS,
                };
                steps[step_count++] = (jetkvm_hidrpc_macro_step_t) {
                    .delay_ms = MCP_TYPE_DELAY_MS,
                };
            }
        }
        if (pass == 0) {
            char action[64];
            snprintf(action, sizeof(action), "Typed text (%u chars)",
                     (unsigned)characters);
            activity(run, action);
        } else if (step_count > 0 && !run_keys(run, steps, step_count)) {
            return false;
        }
    }
    return after_action(run, "Typed %u character(s) with the %s.",
                        (unsigned)characters, layout_name);
}

static bool key_steps(tool_run_t *run, const char *combination,
                      jetkvm_hidrpc_macro_step_t steps[2])
{
    char reason[160];
    steps[0] = (jetkvm_hidrpc_macro_step_t) { .delay_ms = MCP_TYPE_DELAY_MS };
    steps[1] = (jetkvm_hidrpc_macro_step_t) { .delay_ms = MCP_KEY_DELAY_MS };
    if (!jetkvm_api_key_combination(combination,
                                    jetkvm_control_keyboard_key_usage,
                                    &steps[0].modifier, steps[0].keys, reason,
                                    sizeof(reason))) {
        return fail(run, "%s", reason);
    }
    return true;
}

static bool tool_press_key(tool_run_t *run)
{
    const char *combination = arg_text(run, "keys", "");
    jetkvm_hidrpc_macro_step_t pair[2];
    if (!key_steps(run, combination, pair)) {
        return false;
    }
    int repeat = 1;
    if (!arg_number_or(run, "repeat", 1, &repeat) || repeat < 1 ||
        repeat > MCP_MAX_KEY_REPEAT) {
        return fail(run, "repeat must be 1 to %d", MCP_MAX_KEY_REPEAT);
    }
    char shown[96];
    char action[128];
    jetkvm_api_action_text(combination, shown, sizeof(shown));
    if (repeat > 1) {
        snprintf(action, sizeof(action), "Pressed %s %d times", shown, repeat);
    } else {
        snprintf(action, sizeof(action), "Pressed %s", shown);
    }
    activity(run, action);
    jetkvm_hidrpc_macro_step_t steps[2 * MCP_MAX_KEY_REPEAT];
    for (int i = 0; i < repeat; ++i) {
        steps[2 * i] = pair[0];
        steps[2 * i + 1] = pair[1];
    }
    if (!run_keys(run, steps, 2U * (size_t)repeat)) {
        return false;
    }
    return after_action(run, "Pressed %s %d time(s).", shown, repeat);
}

#if CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP
static bool obj_number(tool_run_t *run, const cJSON *obj, const char *name,
                       size_t step_index, int *value)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (!cJSON_IsNumber(item) || item->valuedouble < -1e9 ||
        item->valuedouble > 1e9) {
        return fail(run, "step %u: %s must be a number",
                    (unsigned)(step_index + 1U), name);
    }
    *value = (int)item->valuedouble;
    return true;
}

static bool obj_number_or(tool_run_t *run, const cJSON *obj, const char *name,
                          int fallback, size_t step_index, int *value)
{
    if (!cJSON_GetObjectItemCaseSensitive(obj, name)) {
        *value = fallback;
        return true;
    }
    return obj_number(run, obj, name, step_index, value);
}

static const char *obj_text(const cJSON *obj, const char *name,
                            const char *fallback)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, name);
    return cJSON_IsString(item) && item->valuestring[0] != '\0' ?
        item->valuestring : fallback;
}

static bool obj_point(tool_run_t *run, const jetkvm_api_screen_t *screen,
                      const cJSON *obj, const char *x_name, const char *y_name,
                      size_t step_index, tool_point_t *point)
{
    if (!obj_number(run, obj, x_name, step_index, &point->x) ||
        !obj_number(run, obj, y_name, step_index, &point->y)) {
        return false;
    }
    if (!jetkvm_api_screen_point(screen, point->x, point->y, &point->at)) {
        return fail(run, "step %u: the point %d,%d is outside the %dx%d screenshot",
                    (unsigned)(step_index + 1U), point->x, point->y,
                    screen->view_width, screen->view_height);
    }
    return true;
}

static void note_batch_bounds(int x, int y, bool *has_bounds,
                              int *min_x, int *min_y, int *max_x, int *max_y)
{
    if (!*has_bounds) {
        *min_x = *max_x = x;
        *min_y = *max_y = y;
        *has_bounds = true;
        return;
    }
    if (x < *min_x) *min_x = x;
    if (x > *max_x) *max_x = x;
    if (y < *min_y) *min_y = y;
    if (y > *max_y) *max_y = y;
}

static bool batch_type_step(tool_run_t *run, const char *text,
                            const jetkvm_keyboard_layout_t *layout,
                            const char *layout_name, bool execute,
                            size_t step_index)
{
    const size_t size = strlen(text);
    if (size == 0U) {
        return fail(run, "step %u: text must not be empty",
                    (unsigned)(step_index + 1U));
    }
    if (!jetkvm_utf8_valid((const uint8_t *)text, size)) {
        return fail(run, "step %u: text must be valid UTF-8",
                    (unsigned)(step_index + 1U));
    }
    const size_t characters = utf8_characters(text);
    if (characters > MCP_MAX_TYPE_TEXT) {
        return fail(run, "step %u: text must have at most %u characters",
                    (unsigned)(step_index + 1U), MCP_MAX_TYPE_TEXT);
    }
    jetkvm_hidrpc_macro_step_t steps[JETKVM_HIDRPC_MACRO_MAX_STEPS];
    size_t step_count = 0U;
    bool after_cr = false;
    size_t offset = 0U;
    for (;;) {
        uint32_t character = 0U;
        size_t read = jetkvm_keyboard_text_next(
            (const uint8_t *)text + offset, size - offset, true,
            &after_cr, &character);
        if (read == 0U) {
            break;
        }
        offset += read;
        if (character == 0U) {
            continue;
        }
        jetkvm_keyboard_stroke_t strokes[JETKVM_KEYBOARD_STROKES_MAX];
        size_t stroke_count =
            jetkvm_keyboard_layout_strokes(layout, character, strokes);
        if (stroke_count == 0U) {
            return fail(run, "step %u: the character U+%04X is not on the "
                             "keyboard (%s)",
                        (unsigned)(step_index + 1U), (unsigned)character,
                        layout_name);
        }
        if (!execute) {
            continue;
        }
        if (step_count + 2U * stroke_count > JETKVM_HIDRPC_MACRO_MAX_STEPS) {
            if (!run_keys(run, steps, step_count)) {
                return false;
            }
            step_count = 0U;
        }
        for (size_t i = 0U; i < stroke_count; ++i) {
            steps[step_count++] = (jetkvm_hidrpc_macro_step_t) {
                .modifier = strokes[i].modifier,
                .keys = { strokes[i].key },
                .delay_ms = MCP_TYPE_DELAY_MS,
            };
            steps[step_count++] = (jetkvm_hidrpc_macro_step_t) {
                .delay_ms = MCP_TYPE_DELAY_MS,
            };
        }
    }
    if (execute && step_count > 0U && !run_keys(run, steps, step_count)) {
        return false;
    }
    return true;
}

static bool tool_batch_input(tool_run_t *run)
{
    static const char *const button_names[] = { "left", "right", "middle" };
    static const uint8_t button_masks[] = { 1, 2, 4 };
    const cJSON *steps = run->args ?
        cJSON_GetObjectItemCaseSensitive(run->args, "steps") : NULL;
    if (!cJSON_IsArray(steps)) {
        return fail(run, "steps must be an array of 1 to %u step objects",
                    MCP_MAX_BATCH_STEPS);
    }
    const int raw_count = cJSON_GetArraySize(steps);
    if (raw_count < 1 || (unsigned)raw_count > MCP_MAX_BATCH_STEPS) {
        return fail(run, "steps must contain 1 to %u items",
                    MCP_MAX_BATCH_STEPS);
    }
    const size_t step_total = (size_t)raw_count;
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
    const char *shot_mode = arg_text(
        run, "screenshot", run->baseline != 0U ? "region" : "full");
#else
    const char *shot_mode = arg_text(run, "screenshot", "full");
#endif
    const bool mode_none = strcmp(shot_mode, "none") == 0;
    const bool mode_region = strcmp(shot_mode, "region") == 0;
    const bool mode_full = strcmp(shot_mode, "full") == 0;
    if (!mode_none && !mode_region && !mode_full) {
        return fail(run, "screenshot must be none, region or full");
    }

    bool uses_pointer = false;
    bool uses_typing = false;
    for (size_t i = 0U; i < step_total; ++i) {
        const cJSON *step = cJSON_GetArrayItem(steps, (int)i);
        if (!cJSON_IsObject(step)) {
            return fail(run, "step %u must be an object", (unsigned)(i + 1U));
        }
        const char *action = obj_text(step, "action", obj_text(step, "type", ""));
        if (strcmp(action, "move_mouse") == 0 || strcmp(action, "click") == 0 ||
            strcmp(action, "drag") == 0 || strcmp(action, "scroll") == 0) {
            uses_pointer = true;
        } else if (strcmp(action, "type_text") == 0) {
            uses_typing = true;
        } else if (strcmp(action, "press_key") != 0 &&
                   strcmp(action, "wait") != 0) {
            return fail(run, "step %u: action must be move_mouse, click, drag, "
                             "scroll, press_key, type_text or wait",
                        (unsigned)(i + 1U));
        }
    }

    jetkvm_api_screen_t screen = { 0 };
    if ((uses_pointer || mode_region) && !screen_view(run, &screen)) {
        return false;
    }

    if (uses_pointer) {
        cJSON *devices = NULL;
        char error[160];
        if (!call_method(run, "getUsbDevices", NULL, false, &devices, error,
                         sizeof(error))) {
            return fail(run, "%s", error);
        }
        bool absolute = cJSON_IsTrue(
            cJSON_GetObjectItemCaseSensitive(devices, "absolute_mouse"));
        cJSON_Delete(devices);
        if (!absolute) {
            return fail(run, "the pointer needs the absolute mouse, and it is "
                             "off. A person can turn it on in the USB device "
                             "settings of the JetKVM");
        }
    }

    jetkvm_keyboard_system_t system = JETKVM_KEYBOARD_SYSTEM_WINDOWS;
    const jetkvm_keyboard_layout_t *layout = NULL;
    char layout_name[JETKVM_CONTROL_KEYBOARD_LAYOUT_CAPACITY + 16U] = { 0 };
    if (uses_typing) {
        layout = jetkvm_control_typing_layout(NULL, &system);
        if (!layout) {
            return fail(run, "the keyboard layout of the JetKVM is unavailable");
        }
        snprintf(layout_name, sizeof(layout_name), "%s layout for %s",
                 jetkvm_keyboard_layout_id(layout),
                 jetkvm_keyboard_system_name(system));
    }

    bool has_bounds = false;
    int min_x = 0, min_y = 0, max_x = 0, max_y = 0;
    jetkvm_api_region_t region_view = { 0 };
    const cJSON *region_obj = run->args ?
        cJSON_GetObjectItemCaseSensitive(run->args, "region") : NULL;
    const bool explicit_region = region_obj && !cJSON_IsNull(region_obj);
    if (explicit_region) {
        if (!mode_region || !cJSON_IsObject(region_obj)) {
            return fail(run, "region requires screenshot=\"region\" and an "
                             "{x, y, width, height} object");
        }
        if (!obj_number(run, region_obj, "x", 0U, &region_view.x) ||
            !obj_number(run, region_obj, "y", 0U, &region_view.y) ||
            !obj_number(run, region_obj, "width", 0U, &region_view.width) ||
            !obj_number(run, region_obj, "height", 0U, &region_view.height)) {
            return false;
        }
        if (region_view.x < 0 || region_view.y < 0 ||
            region_view.width <= 0 || region_view.height <= 0 ||
            region_view.x + region_view.width > screen.view_width ||
            region_view.y + region_view.height > screen.view_height) {
            return fail(run, "the region must be inside the %dx%d screenshot",
                        screen.view_width, screen.view_height);
        }
    }

    for (int pass = 0; pass < 2; ++pass) {
        const bool execute = pass == 1;
        if (execute) {
            char act[64];
            snprintf(act, sizeof(act), "Ran %u batched input step(s)",
                     (unsigned)step_total);
            activity(run, act);
        }
        for (size_t i = 0U; i < step_total; ++i) {
            if (execute && !input_allowed(run)) {
                return false;
            }
            const cJSON *step = cJSON_GetArrayItem(steps, (int)i);
            const char *action = obj_text(step, "action",
                                          obj_text(step, "type", ""));
            if (strcmp(action, "move_mouse") == 0) {
                tool_point_t at;
                if (!obj_point(run, &screen, step, "x", "y", i, &at)) {
                    return false;
                }
                if (!execute) {
                    note_batch_bounds(at.x, at.y, &has_bounds,
                                      &min_x, &min_y, &max_x, &max_y);
                    continue;
                }
                if (!abs_mouse(run, at.at.hid_x, at.at.hid_y, 0)) {
                    return false;
                }
                api_delay_ms(15);
            } else if (strcmp(action, "click") == 0) {
                tool_point_t at;
                if (!obj_point(run, &screen, step, "x", "y", i, &at)) {
                    return false;
                }
                const char *bname = obj_text(step, "button", "left");
                size_t button = 0U;
                while (button < 3U && strcmp(button_names[button], bname) != 0) {
                    ++button;
                }
                if (button == 3U) {
                    return fail(run, "step %u: button must be left, right or middle",
                                (unsigned)(i + 1U));
                }
                int count = 1;
                if (!obj_number_or(run, step, "count", 1, i, &count) ||
                    count < 1 || count > 3) {
                    return fail(run, "step %u: count must be 1, 2 or 3",
                                (unsigned)(i + 1U));
                }
                if (!execute) {
                    note_batch_bounds(at.x, at.y, &has_bounds,
                                      &min_x, &min_y, &max_x, &max_y);
                    continue;
                }
                if (!abs_mouse(run, at.at.hid_x, at.at.hid_y, 0)) {
                    return false;
                }
                api_delay_ms(30);
                for (int c = 0; c < count; ++c) {
                    if (c > 0) {
                        api_delay_ms(70);
                    }
                    if (!input_allowed(run)) {
                        return false;
                    }
                    if (!abs_mouse(run, at.at.hid_x, at.at.hid_y,
                                   button_masks[button])) {
                        return false;
                    }
                    api_delay_ms(40);
                    if (!release_buttons(at.at.hid_x, at.at.hid_y,
                                         MCP_RELEASE_ATTEMPTS)) {
                        return send_failed(run);
                    }
                }
            } else if (strcmp(action, "drag") == 0) {
                tool_point_t from, to;
                if (!obj_point(run, &screen, step, "from_x", "from_y", i, &from) ||
                    !obj_point(run, &screen, step, "to_x", "to_y", i, &to)) {
                    return false;
                }
                if (!execute) {
                    note_batch_bounds(from.x, from.y, &has_bounds,
                                      &min_x, &min_y, &max_x, &max_y);
                    note_batch_bounds(to.x, to.y, &has_bounds,
                                      &min_x, &min_y, &max_x, &max_y);
                    continue;
                }
                if (!abs_mouse(run, from.at.hid_x, from.at.hid_y, 0)) {
                    return false;
                }
                api_delay_ms(40);
                int x = from.at.hid_x;
                int y = from.at.hid_y;
                for (int d = 0; d <= MCP_DRAG_STEPS; ++d) {
                    if (!input_allowed(run)) {
                        if (d > 0) {
                            (void)release_buttons(x, y, 1);
                        }
                        return false;
                    }
                    const int next_x = from.at.hid_x +
                        (to.at.hid_x - from.at.hid_x) * d / MCP_DRAG_STEPS;
                    const int next_y = from.at.hid_y +
                        (to.at.hid_y - from.at.hid_y) * d / MCP_DRAG_STEPS;
                    if (!abs_mouse(run, next_x, next_y, 1)) {
                        if (d > 0) {
                            (void)release_buttons(x, y, MCP_RELEASE_ATTEMPTS);
                        }
                        return false;
                    }
                    x = next_x;
                    y = next_y;
                    api_delay_ms(20);
                }
                if (!release_buttons(to.at.hid_x, to.at.hid_y,
                                     MCP_RELEASE_ATTEMPTS)) {
                    return send_failed(run);
                }
            } else if (strcmp(action, "scroll") == 0) {
                tool_point_t at;
                if (!obj_point(run, &screen, step, "x", "y", i, &at)) {
                    return false;
                }
                int amount = 3;
                if (!obj_number_or(run, step, "amount", 3, i, &amount) ||
                    amount < 1 || amount > MCP_MAX_SCROLL) {
                    return fail(run, "step %u: amount must be 1 to %d",
                                (unsigned)(i + 1U), MCP_MAX_SCROLL);
                }
                jetkvm_hidrpc_event_t wheel = {
                    .type = JETKVM_HIDRPC_EVENT_WHEEL_REPORT,
                };
                const char *dir = obj_text(step, "direction", "");
                if (strcmp(dir, "down") == 0) {
                    wheel.data.wheel.wheel_y = -1;
                } else if (strcmp(dir, "up") == 0) {
                    wheel.data.wheel.wheel_y = 1;
                } else if (strcmp(dir, "right") == 0) {
                    wheel.data.wheel.wheel_x = 1;
                } else if (strcmp(dir, "left") == 0) {
                    wheel.data.wheel.wheel_x = -1;
                } else {
                    return fail(run, "step %u: direction must be up, down, left or right",
                                (unsigned)(i + 1U));
                }
                if (!execute) {
                    note_batch_bounds(at.x, at.y, &has_bounds,
                                      &min_x, &min_y, &max_x, &max_y);
                    continue;
                }
                if (!abs_mouse(run, at.at.hid_x, at.at.hid_y, 0)) {
                    return false;
                }
                api_delay_ms(30);
                for (int s = 0; s < amount; ++s) {
                    if (!input_allowed(run) || !send_event(run, &wheel)) {
                        return false;
                    }
                    api_delay_ms(15);
                }
            } else if (strcmp(action, "press_key") == 0) {
                const char *comb = obj_text(step, "keys", "");
                jetkvm_hidrpc_macro_step_t pair[2];
                if (!key_steps(run, comb, pair)) {
                    return false;
                }
                int repeat = 1;
                if (!obj_number_or(run, step, "repeat", 1, i, &repeat) ||
                    repeat < 1 || repeat > MCP_MAX_KEY_REPEAT) {
                    return fail(run, "step %u: repeat must be 1 to %d",
                                (unsigned)(i + 1U), MCP_MAX_KEY_REPEAT);
                }
                if (!execute) {
                    continue;
                }
                jetkvm_hidrpc_macro_step_t macro_steps[2 * MCP_MAX_KEY_REPEAT];
                for (int r = 0; r < repeat; ++r) {
                    macro_steps[2 * r] = pair[0];
                    macro_steps[2 * r + 1] = pair[1];
                }
                if (!run_keys(run, macro_steps, 2U * (size_t)repeat)) {
                    return false;
                }
            } else if (strcmp(action, "type_text") == 0) {
                if (!batch_type_step(run, obj_text(step, "text", ""),
                                     layout, layout_name, execute, i)) {
                    return false;
                }
            } else if (strcmp(action, "wait") == 0) {
                int ms = 0;
                if (!obj_number(run, step, "ms", i, &ms) ||
                    ms < 0 || ms > MCP_MAX_BATCH_WAIT_MS) {
                    return fail(run, "step %u: ms must be 0 to %d",
                                (unsigned)(i + 1U), MCP_MAX_BATCH_WAIT_MS);
                }
                if (!execute) {
                    continue;
                }
                int left = ms;
                while (left > 0) {
                    if (!input_allowed(run)) {
                        return false;
                    }
                    const int slice = left > 20 ? 20 : left;
                    api_delay_ms((uint32_t)slice);
                    left -= slice;
                }
                if (!input_allowed(run)) {
                    return false;
                }
            }
        }
        if (!execute && mode_region && region_view.width == 0) {
            if (has_bounds) {
                int x0 = min_x - MCP_BATCH_REGION_PAD;
                int y0 = min_y - MCP_BATCH_REGION_PAD;
                int x1 = max_x + MCP_BATCH_REGION_PAD;
                int y1 = max_y + MCP_BATCH_REGION_PAD;
                if (x0 < 0) x0 = 0;
                if (y0 < 0) y0 = 0;
                if (x1 > screen.view_width) x1 = screen.view_width;
                if (y1 > screen.view_height) y1 = screen.view_height;
                if (x1 <= x0) {
                    x0 = 0;
                    x1 = screen.view_width;
                }
                if (y1 <= y0) {
                    y0 = 0;
                    y1 = screen.view_height;
                }
                region_view = (jetkvm_api_region_t) {
                    .x = x0, .y = y0,
                    .width = x1 - x0, .height = y1 - y0,
                };
            } else {
                region_view = (jetkvm_api_region_t) {
                    .x = 0, .y = 0,
                    .width = screen.view_width, .height = screen.view_height,
                };
            }
        }
    }

    if (mode_none) {
        return done(run, "Completed %u input step(s).", (unsigned)step_total);
    }
    if (mode_region) {
#if CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
        if (!explicit_region) {
            return after_action(run, "Completed %u input step(s).",
                                (unsigned)step_total);
        }
#endif
        api_delay_ms(MCP_SETTLE_DELAY_MS);
#if CONFIG_JETKVM_EXP_ENCODER_SETTLE
        jetkvm_video_encoder_settle_info_t info = { 0 };
        jetkvm_video_encoder_settle_t st = jetkvm_video_wait_encoder_settled(
            120U, (uint32_t)(MCP_SETTLE_TIMEOUT_US / 1000), &info);
        if (run && run->result &&
            (st == JETKVM_VIDEO_ENCODER_SETTLE_SETTLED ||
             st == JETKVM_VIDEO_ENCODER_SETTLE_TIMEOUT)) {
            snprintf(run->result->settle_note, sizeof(run->result->settle_note),
                     "settle=%s waited_ms=%u p_min=%u p_last=%u run=%u/%u",
                     st == JETKVM_VIDEO_ENCODER_SETTLE_SETTLED ?
                         "encoder_settled" : "encoder_timeout",
                     (unsigned)info.waited_ms, (unsigned)info.p_min_bytes,
                     (unsigned)info.p_last_bytes, (unsigned)info.run_frames,
                     (unsigned)info.target_frames);
            run->result->note = run->result->settle_note;
        }
#endif
        jetkvm_video_screenshot_t *shot = &run->result->screenshot;
        jetkvm_api_screen_t r_screen;
        jetkvm_api_region_t r_source;
        bool invalid_region = false;
        const char *reason = api_screenshot_view_region(
            &region_view, shot, &r_screen, &r_source, &invalid_region);
        if (invalid_region) {
            return done(run, "Completed %u input step(s). No screenshot: "
                             "region outside %dx%d screenshot.",
                        (unsigned)step_total, r_screen.view_width,
                        r_screen.view_height);
        }
        if (reason) {
            return done(run, "Completed %u input step(s). No screenshot: %s.",
                        (unsigned)step_total, reason);
        }
        jetkvm_api_region_t shown;
        jetkvm_api_screen_view_area(&r_screen, &r_source, &shown);
        const uint16_t area[4] = {
            (uint16_t)shown.x, (uint16_t)shown.y,
            (uint16_t)shown.width, (uint16_t)shown.height,
        };
        add_elements(run, r_screen.view_width, r_screen.view_height, area);
        return done(run, "Completed %u input step(s). Region %d,%d %dx%d of "
                         "%dx%d.",
                    (unsigned)step_total, region_view.x, region_view.y,
                    region_view.width, region_view.height,
                    r_screen.view_width, r_screen.view_height);
    }
    return after_action_full(run, "Completed %u input step(s).",
                             (unsigned)step_total);
}
#endif

static bool clipboard_fail(tool_run_t *run, const char *error,
                           const char *instead)
{
    if (strcmp(error, "no OS Services clipboard is connected") == 0) {
        return fail(run, "the clipboard needs OS Services on the connected "
                         "computer, and it is not connected. %s", instead);
    }
    if (strstr(error, "clipboard sharing is turned off") == error) {
        return fail(run, "clipboard sharing is turned off in the OS Services "
                         "settings of the JetKVM. %s", instead);
    }
    return fail(run, "%s. %s", error, instead);
}

static bool tool_copy_text(tool_run_t *run)
{
    static const char instead[] = "Read the text from a screenshot.";
    cJSON *clipboard = NULL;
    char error[200];
    if (!call_method(run, "guestClipboardGet", NULL, false, &clipboard, error,
                     sizeof(error))) {
        return clipboard_fail(run, error, instead);
    }
    view_activity(run, "Read the clipboard");
    const cJSON *status = cJSON_GetObjectItemCaseSensitive(clipboard, "status");
    const cJSON *text = cJSON_GetObjectItemCaseSensitive(clipboard, "text");
    const char *state = cJSON_IsString(status) ? status->valuestring : "failed";
    if (strcmp(state, "ok") == 0 && cJSON_IsString(text)) {
        run->result->long_text = text->valuestring;
        run->result->long_text_json = clipboard;
        if (cJSON_IsTrue(
                cJSON_GetObjectItemCaseSensitive(clipboard, "truncated"))) {
            run->result->note = "The clipboard has more text than one call "
                                "returns. This is the first part.";
        }
        return true;
    }
    bool empty = strcmp(state, "empty") == 0;
    if (!empty) {
        fail(run, "the connected computer did not give its clipboard (%s). %s",
             state, instead);
    }
    cJSON_Delete(clipboard);
    return empty && done(run, "The clipboard has no text. Select the text "
                              "and press the copy shortcut, then call "
                              "copy_text again.");
}

static bool tool_paste_text(tool_run_t *run)
{
    static const char instead[] = "Use type_text.";
    const char *text = arg_text(run, "text", "");
    if (text[0] == '\0') {
        return fail(run, "text must not be empty");
    }
    cJSON *params = cJSON_CreateObject();
    if (!params || !cJSON_AddStringToObject(params, "text", text)) {
        cJSON_Delete(params);
        return fail(run, "the JetKVM has no memory free for this text");
    }
    cJSON *clipboard = NULL;
    char error[200];
    if (!call_method(run, "guestClipboardSet", params, false, &clipboard,
                     error, sizeof(error))) {
        return clipboard_fail(run, error, instead);
    }
    const cJSON *status = cJSON_GetObjectItemCaseSensitive(clipboard, "status");
    bool taken = cJSON_IsString(status) &&
                 strcmp(status->valuestring, "ok") == 0;
    if (!taken) {
        fail(run, "the connected computer did not take the clipboard text "
                  "(%s). %s",
             cJSON_IsString(status) ? status->valuestring : "failed", instead);
    }
    cJSON_Delete(clipboard);
    if (!taken) {
        return false;
    }
    char action[64];
    snprintf(action, sizeof(action), "Pasted text (%u chars)",
             (unsigned)strlen(text));
    activity(run, action);

    const char *keys = NULL;
    cJSON *video = NULL;
    if (call_method(run, "getVideoState", NULL, false, &video, error,
                    sizeof(error))) {
        const cJSON *guest =
            cJSON_GetObjectItemCaseSensitive(video, "guestClipboard");
        const cJSON *os = cJSON_GetObjectItemCaseSensitive(guest, "os");
        const char *name = cJSON_IsString(os) ? os->valuestring : "unknown";
        if (strcmp(name, "macos") == 0) {
            keys = "meta+v";
        } else if (cJSON_IsTrue(
                       cJSON_GetObjectItemCaseSensitive(guest, "primary"))) {
            keys = "shift+insert";
        } else if (strcmp(name, "unknown") != 0) {
            keys = "ctrl+v";
        }
        cJSON_Delete(video);
    }
    if (!keys) {
        return done(run, "The text is on the clipboard. Press the paste "
                         "shortcut of the connected computer with press_key.");
    }
    jetkvm_hidrpc_macro_step_t steps[2];
    if (!key_steps(run, keys, steps)) {
        return false;
    }
    if (!run_keys(run, steps, 2)) {
        char reason[sizeof(run->result->text)];
        snprintf(reason, sizeof(reason), "%s", run->result->text);
        return fail(run, "%.300s The text is on the clipboard of the "
                         "connected computer, and %s was not pressed",
                    reason, keys);
    }
    return after_action(
        run,
        "Pasted %u character(s) with %s. If the text is not in the "
        "screenshot, the program has a different paste shortcut, for example "
        "ctrl+shift+v in a terminal. The text is still on the clipboard.",
        (unsigned)utf8_characters(text), keys);
}

static bool tool_power(tool_run_t *run)
{
    if (strcmp(arg_text(run, "action", ""), "wake") != 0) {
        return fail(run, "action must be wake. The JetKVM Mini has no power "
                         "control extension");
    }
    cJSON *result = NULL;
    char error[200];
    if (!call_method(run, "wakeHost", NULL, true, &result, error,
                     sizeof(error))) {
        return fail(run, "%s", error);
    }
    cJSON_Delete(result);
    activity(run, "Sent a wake signal");
    return after_action(run, "Did the power action wake.");
}

static bool tool_mount_image(tool_run_t *run)
{
    const char *url = arg_text(run, "url", "");
    if (url[0] == '\0') {
        return fail(run, "url must not be empty");
    }
    const char *mode = arg_text(run, "mode", "cdrom");
    if (strcmp(mode, "cdrom") == 0) {
        mode = "CDROM";
    } else if (strcmp(mode, "disk") == 0) {
        mode = "Disk";
    } else {
        return fail(run, "mode must be cdrom or disk");
    }
    cJSON *params = cJSON_CreateObject();
    if (!params || !cJSON_AddStringToObject(params, "url", url) ||
        !cJSON_AddStringToObject(params, "mode", mode)) {
        cJSON_Delete(params);
        return fail(run, "the JetKVM has no memory free for this call");
    }
    cJSON *result = NULL;
    char error[200];
    if (!call_method(run, "mountWithHTTP", params, true, &result, error,
                     sizeof(error))) {
        return fail(run, "%s", error);
    }
    cJSON_Delete(result);
    return done(run, "Mounted %.400s as %s.", url, mode);
}

static bool tool_unmount_image(tool_run_t *run)
{
    cJSON *result = NULL;
    char error[200];
    if (!call_method(run, "unmountImage", NULL, true, &result, error,
                     sizeof(error))) {
        return fail(run, "%s", error);
    }
    cJSON_Delete(result);
    return done(run, "Removed the virtual disk.");
}

static bool tool_terminal(tool_run_t *run)
{
    char *text = NULL;
    if (!api_terminal_call(run->call, arg_text(run, "input", ""), &text,
                           run->result->text, sizeof(run->result->text))) {
        return false;
    }
    run->result->long_text = text;
    run->result->long_text_heap = text;
    return true;
}

static bool tool_screenshot(tool_run_t *run)
{
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
    const cJSON *full_item = run->args ?
        cJSON_GetObjectItemCaseSensitive(run->args, "full") : NULL;
    if (full_item && !cJSON_IsBool(full_item)) {
        return fail(run, "full must be true or false");
    }
    const bool force_full = cJSON_IsTrue(full_item);
    const jetkvm_video_screenshot_request_t whole = {
        .dirty_region = true,
        .dirty_reset = force_full,
        .dirty_owner = dirty_owner_tag(run),
        .dirty_token_key = dirty_token_key(run),
        .dirty_baseline = force_full ? 0U : run->baseline,
    };
#elif CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
    const cJSON *full_item = run->args ?
        cJSON_GetObjectItemCaseSensitive(run->args, "full") : NULL;
    if (full_item && !cJSON_IsBool(full_item)) {
        return fail(run, "full must be true or false");
    }
    const jetkvm_video_screenshot_request_t whole = {
        .dirty_region = true,
        .dirty_reset = cJSON_IsTrue(full_item),
        .dirty_owner = dirty_owner_tag(run),
    };
#else
    const jetkvm_video_screenshot_request_t whole = { 0 };
#endif
    const char *reason = api_screenshot(&whole, &run->result->screenshot);
    if (reason) {
        return fail(run, "%s", reason);
    }
    view_activity(run, "Took a screenshot");
    const jetkvm_video_screenshot_t *shot = &run->result->screenshot;
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
    if (shot->dirty_unchanged) {
        return done(run, "The screen is %ux%u (%ux%u screenshot). "
                         "Changed region: 0,0 0x0 (unchanged). "
                         "Baseline: %u (pass baseline: %u for only the "
                         "changed region).",
                    (unsigned)shot->source_width,
                    (unsigned)shot->source_height,
                    (unsigned)shot->width, (unsigned)shot->height,
                    (unsigned)shot->dirty_baseline,
                    (unsigned)shot->dirty_baseline);
    }
    if (shot->dirty_cropped) {
        const uint16_t area[4] = {
            shot->dirty_x, shot->dirty_y,
            shot->jpeg_width, shot->jpeg_height,
        };
        add_elements(run, shot->width, shot->height, area);
        return done(run, "The screen is %ux%u (%ux%u screenshot). "
                         "Changed region: %u,%u %ux%u. Add %u,%u to pixels in "
                         "this image for screenshot coordinates. "
                         "Baseline: %u (pass baseline: %u for only the "
                         "changed region).",
                    (unsigned)shot->source_width,
                    (unsigned)shot->source_height,
                    (unsigned)shot->width, (unsigned)shot->height,
                    (unsigned)shot->dirty_x, (unsigned)shot->dirty_y,
                    (unsigned)shot->jpeg_width, (unsigned)shot->jpeg_height,
                    (unsigned)shot->dirty_x, (unsigned)shot->dirty_y,
                    (unsigned)shot->dirty_baseline,
                    (unsigned)shot->dirty_baseline);
    }
    add_screen_elements(run);
    if (shot->dirty_scheduled_full && shot->dirty_baseline != 0U) {
        return done(run, "The screen is %ux%u and this image is %ux%u "
                         "(scheduled full frame). Give coordinates as pixels "
                         "in this image. Baseline: %u (pass baseline: %u for "
                         "only the changed region).",
                    (unsigned)shot->source_width,
                    (unsigned)shot->source_height,
                    (unsigned)shot->width, (unsigned)shot->height,
                    (unsigned)shot->dirty_baseline,
                    (unsigned)shot->dirty_baseline);
    }
    if (shot->dirty_baseline != 0U) {
        return done(run, "The screen is %ux%u and this image is %ux%u. Give "
                         "coordinates as pixels in this image. "
                         "Baseline: %u (pass baseline: %u for only the "
                         "changed region).",
                    (unsigned)shot->source_width,
                    (unsigned)shot->source_height,
                    (unsigned)shot->width, (unsigned)shot->height,
                    (unsigned)shot->dirty_baseline,
                    (unsigned)shot->dirty_baseline);
    }
    return done(run, "The screen is %ux%u and this image is %ux%u. Give "
                     "coordinates as pixels in this image.",
                (unsigned)shot->source_width, (unsigned)shot->source_height,
                (unsigned)shot->width, (unsigned)shot->height);
#elif CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
    if (shot->dirty_unchanged) {
        return done(run, "The screen is %ux%u (%ux%u screenshot). "
                         "Changed region: 0,0 0x0 (unchanged).",
                    (unsigned)shot->source_width,
                    (unsigned)shot->source_height,
                    (unsigned)shot->width, (unsigned)shot->height);
    }
    if (shot->dirty_cropped) {
        const uint16_t area[4] = {
            shot->dirty_x, shot->dirty_y,
            shot->jpeg_width, shot->jpeg_height,
        };
        add_elements(run, shot->width, shot->height, area);
        return done(run, "The screen is %ux%u (%ux%u screenshot). "
                         "Changed region: %u,%u %ux%u. Add %u,%u to pixels in "
                         "this image for screenshot coordinates.",
                    (unsigned)shot->source_width,
                    (unsigned)shot->source_height,
                    (unsigned)shot->width, (unsigned)shot->height,
                    (unsigned)shot->dirty_x, (unsigned)shot->dirty_y,
                    (unsigned)shot->jpeg_width, (unsigned)shot->jpeg_height,
                    (unsigned)shot->dirty_x, (unsigned)shot->dirty_y);
    }
    add_screen_elements(run);
    return done(run, "The screen is %ux%u and this image is %ux%u. Give "
                     "coordinates as pixels in this image.",
                (unsigned)shot->source_width, (unsigned)shot->source_height,
                (unsigned)shot->width, (unsigned)shot->height);
#else
    add_screen_elements(run);
    return done(run, "The screen is %ux%u and this image is %ux%u. Give "
                     "coordinates as pixels in this image.",
                (unsigned)shot->source_width, (unsigned)shot->source_height,
                (unsigned)shot->width, (unsigned)shot->height);
#endif
}

static bool tool_zoom(tool_run_t *run)
{
    jetkvm_api_screen_t screen;
    jetkvm_api_region_t view;
    jetkvm_api_region_t source;
    if (!arg_number(run, "x", &view.x) || !arg_number(run, "y", &view.y) ||
        !arg_number(run, "width", &view.width) ||
        !arg_number(run, "height", &view.height)) {
        return false;
    }
    jetkvm_video_screenshot_t *shot = &run->result->screenshot;
    bool invalid_region = false;
    const char *reason = api_screenshot_view_region(&view, shot, &screen,
                                                    &source, &invalid_region);
    if (invalid_region) {
        return fail(run, "the region must be inside the %dx%d screenshot",
                    screen.view_width, screen.view_height);
    }
    if (reason) {
        return fail(run, "%s", reason);
    }
    view_activity(run, "Took a zoomed screenshot");
    /* The image shows more than the region when the region is small or at
     * an edge, and the elements are those of the image. */
    jetkvm_api_region_t shown;
    jetkvm_api_screen_view_area(&screen, &source, &shown);
    const uint16_t area[4] = {
        (uint16_t)shown.x, (uint16_t)shown.y,
        (uint16_t)shown.width, (uint16_t)shown.height,
    };
    add_elements(run, screen.view_width, screen.view_height, area);
    return done(run, "The region %d,%d %dx%d in more detail. Do not take "
                     "coordinates from this image.",
                view.x, view.y, view.width, view.height);
}

static int compare_names(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

static bool tool_list_methods(tool_run_t *run)
{
    size_t total = 0;
    while (jetkvm_control_rpc_method_name(total)) {
        ++total;
    }
    const char **names =
        jetkvm_memory_policy_control_alloc((total + 1U) * sizeof(*names));
    if (!names) {
        return fail(run, "the JetKVM has no memory free for this call");
    }
    size_t count = 0;
    size_t size = 1;
    for (size_t i = 0; i < total; ++i) {
        const char *name = jetkvm_control_rpc_method_name(i);
        if (jetkvm_api_role_allows(run->call->identity.role,
                                   jetkvm_api_method_role(name))) {
            names[count++] = name;
            size += strlen(name) + 1U;
        }
    }
    qsort(names, count, sizeof(*names), compare_names);
    char *list = cJSON_malloc(size);
    if (!list) {
        jetkvm_memory_policy_control_free(names);
        return fail(run, "the JetKVM has no memory free for this call");
    }
    size_t used = 0;
    for (size_t i = 0; i < count; ++i) {
        used += (size_t)snprintf(list + used, size - used, "%s\n", names[i]);
    }
    list[used] = '\0';
    jetkvm_memory_policy_control_free(names);
    run->result->long_text = list;
    run->result->long_text_heap = list;
    view_activity(run, "Listed RPC methods");
    return true;
}

static bool tool_call_method(tool_run_t *run)
{
    const char *method = arg_text(run, "method", "");
    const cJSON *params = cJSON_GetObjectItemCaseSensitive(run->args, "params");
    cJSON *copy = cJSON_IsObject(params) ? cJSON_Duplicate(params, true) : NULL;
    if (cJSON_IsObject(params) && !copy) {
        return fail(run, "the JetKVM has no memory free for this call");
    }
    cJSON *result = NULL;
    char error[sizeof(run->result->text)];
    if (!call_method(run, method, copy, true, &result, error, sizeof(error))) {
        return fail(run, "%s", error);
    }
    /* cJSON prints with the allocator of the control heap. */
    char *encoded = cJSON_PrintUnformatted(result);
    cJSON_Delete(result);
    if (!encoded) {
        return fail(run, "the JetKVM has no memory free for this result");
    }
    run->result->long_text = encoded;
    run->result->long_text_heap = encoded;
    char action[96];
    snprintf(action, sizeof(action), "Called %s", method);
    api_report_activity_ex(run->call, action, NULL, false, NULL,
                           jetkvm_api_method_is_input(method));
    return true;
}

typedef struct {
    const char *name;
    const char *type;
    const char *description;
    const char *const *values;
    bool required;
} tool_property_t;

typedef struct {
    const char *name;
    const char *description;
    jetkvm_api_role_t role;
    bool input;
    tool_fn run;
    tool_property_t properties[6];
} tool_t;

#define X_PROPERTY { "x", "integer", "X in screenshot pixels.", NULL, true }
#define Y_PROPERTY { "y", "integer", "Y in screenshot pixels.", NULL, true }
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
#define BASELINE_PROPERTY \
    { "baseline", "integer", \
      "Baseline number from a prior screenshot result to receive only the " \
      "changed region, or omit for a full frame.", NULL, false }
#endif

static const char *const BUTTONS[] = { "left", "right", "middle", NULL };
static const char *const DIRECTIONS[] = { "up", "down", "left", "right", NULL };
static bool tool_audit_query(tool_run_t *run)
{
    cJSON *params = NULL;
    if (run->args != NULL) {
        params = cJSON_Duplicate(run->args, true);
        if (params == NULL) {
            return fail(run, "Out of memory");
        }
    }
    cJSON *out = NULL;
    char error[sizeof(run->result->text)];
    if (!call_method(run, "getAuditLedger", params, true, &out, error,
                     sizeof(error))) {
        return fail(run, "%s", error);
    }
    char *json = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    if (json == NULL) {
        return fail(run, "Out of memory formatting audit ledger");
    }
    run->result->long_text_heap = json;
    run->result->long_text = json;
    view_activity(run, "Queried audit ledger");
    return true;
}

static bool tool_network_summary(tool_run_t *run)
{
    cJSON *out = cJSON_CreateObject();
    if (out == NULL) {
        snprintf(run->result->text, sizeof(run->result->text),
                 "Internal error");
        return false;
    }
    bool is_admin = run->call != NULL &&
                    run->call->identity.role >= JETKVM_API_ROLE_ADMIN;
    if (!webrtc_audit_build_network_summary_json(out, is_admin)) {
        cJSON_Delete(out);
        snprintf(run->result->text, sizeof(run->result->text),
                 "Could not build network summary");
        return false;
    }
    char *json = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    if (json == NULL) {
        snprintf(run->result->text, sizeof(run->result->text),
                 "Out of memory formatting network summary");
        return false;
    }
    run->result->long_text_heap = json;
    run->result->long_text = json;
    api_report_activity_ex(run->call, "Read network summary", NULL, false, NULL,
                           false);
    return true;
}

static void attach_view_rpc(tool_run_t *run, cJSON *root, const char *key,
                            const char *method)
{
    cJSON *sub = NULL;
    char err[128];
    if (call_method(run, method, NULL, true, &sub, err, sizeof(err)) &&
        sub != NULL) {
        if (!cJSON_AddItemToObject(root, key, sub)) {
            cJSON_Delete(sub);
        }
    }
}

static bool tool_device_status(tool_run_t *run)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        snprintf(run->result->text, sizeof(run->result->text),
                 "Out of memory creating device status");
        return false;
    }
    attach_view_rpc(run, root, "version", "getLocalVersion");
    attach_view_rpc(run, root, "health", "getDeviceHealth");
    attach_view_rpc(run, root, "video", "getVideoState");
    attach_view_rpc(run, root, "usb", "getUSBState");
    attach_view_rpc(run, root, "virtualMedia", "getVirtualMediaState");
    attach_view_rpc(run, root, "storage", "getStorageSpace");
    attach_view_rpc(run, root, "jiggler", "getJigglerState");

    cJSON *mem = cJSON_AddObjectToObject(root, "memory");
    if (mem != NULL) {
        jetkvm_memory_policy_snapshot_t snap = { 0 };
        jetkvm_memory_policy_get_snapshot_cached(&snap);
        bool floors_ok =
            snap.internal_free >= JETKVM_MEMORY_INTERNAL_HARD_FLOOR_BYTES &&
            snap.dma_free >= JETKVM_MEMORY_DMA_HARD_FLOOR_BYTES &&
            snap.psram_free >= JETKVM_MEMORY_PSRAM_HARD_FLOOR_BYTES &&
            snap.lvgl_allocation_failures == 0U;
        cJSON_AddNumberToObject(mem, "freeInternal", (double)snap.internal_free);
        cJSON_AddNumberToObject(mem, "minFreeInternal",
                                (double)snap.internal_minimum);
        cJSON_AddNumberToObject(mem, "freeDma", (double)snap.dma_free);
        cJSON_AddNumberToObject(mem, "minFreeDma", (double)snap.dma_minimum);
        cJSON_AddNumberToObject(mem, "freePsram", (double)snap.psram_free);
        cJSON_AddNumberToObject(mem, "minFreePsram", (double)snap.psram_minimum);
        cJSON_AddNumberToObject(mem, "controlArenaFree",
                                (double)snap.control_arena_free);
        cJSON_AddNumberToObject(mem, "lvglArenaFree",
                                (double)snap.lvgl_arena_free);
        cJSON_AddBoolToObject(mem, "floorsOk", floors_ok);
    }

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json == NULL) {
        snprintf(run->result->text, sizeof(run->result->text),
                 "Out of memory formatting device status");
        return false;
    }
    run->result->long_text_heap = json;
    run->result->long_text = json;
    view_activity(run, "Read device status");
    return true;
}

static const char *const POWER_ACTIONS[] = { "wake", NULL };
static const char *const MEDIA_MODES[] = { "cdrom", "disk", NULL };
static const char *const AUDIT_ACTOR_TYPES[] = {
    "all", "person", "agent", "system", NULL
};
static const char *const AUDIT_OUTCOMES[] = {
    "all", "ok", "denied", "busy", "error", NULL
};
#if CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP
static const char *const BATCH_SCREENSHOT_MODES[] = {
    "none", "region", "full", NULL
};
#endif

static const tool_t TOOLS[] = {
    {
        .name = "screenshot", .role = JETKVM_API_ROLE_VIEW,
        .run = tool_screenshot,
        .description = "Take a screenshot of the connected computer. "
            "Coordinates for all other tools are pixels in this image.",
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
        .properties = {
            BASELINE_PROPERTY,
        },
#elif CONFIG_JETKVM_EXP_DIRTY_REGION_MCP
        .properties = {
            { "full", "boolean",
              "Return the whole screen instead of only the changed region.",
              NULL, false },
        },
#endif
    },
    {
        .name = "zoom", .role = JETKVM_API_ROLE_VIEW, .run = tool_zoom,
        .description = "Get a region of the screen in more detail, to read "
            "small text. x and y are the top left corner of the region. A "
            "smaller region gives more detail.",
        .properties = {
            X_PROPERTY, Y_PROPERTY,
            { "width", "integer", "Width of the region in screenshot pixels.",
              NULL, true },
            { "height", "integer",
              "Height of the region in screenshot pixels.", NULL, true },
        },
    },
    {
        .name = "audit_query", .role = JETKVM_API_ROLE_ADMIN,
        .run = tool_audit_query,
        .description = "Query and cryptographically verify the JetKVM "
            "hash-chained activity and security audit ledger.",
        .properties = {
            { "actor_type", "string",
              "Filter by actor type (all, person, agent, system).",
              AUDIT_ACTOR_TYPES, false },
            { "outcome", "string",
              "Filter by outcome (all, ok, denied, busy, error).",
              AUDIT_OUTCOMES, false },
            { "query", "string",
              "Case-insensitive filter on agent, model, token, tool, peer, or action.",
              NULL, false },
            { "limit", "integer",
              "Maximum events to return (1-120). Default: 80.", NULL, false },
            { "verify_chain", "boolean",
              "Verify SHA-256 hash chain on MicroSD. Default: true.", NULL,
              false },
        },
    },
    {
        .name = "network_summary", .role = JETKVM_API_ROLE_VIEW,
        .run = tool_network_summary,
        .description = "Read JetKVM live and 60-minute network throughput, "
            "person-vs-agent totals, per-model byte and latency rollups, and "
            "MicroSD audit storage health.",
    },
    {
        .name = "device_status", .role = JETKVM_API_ROLE_VIEW,
        .run = tool_device_status,
        .description = "Read JetKVM firmware version, uptime, reset reason, "
            "Wi-Fi RSSI, memory headroom, HDMI video state, USB state, "
            "virtual media mount, and MicroSD storage space.",
    },
    {
        .name = "click", .role = JETKVM_API_ROLE_CONTROL, .input = true,
        .run = tool_click,
        .description = "Click at a point. Returns a new screenshot.",
        .properties = {
            X_PROPERTY, Y_PROPERTY,
            { "button", "string", "Mouse button. Default: left.", BUTTONS,
              false },
            { "count", "integer",
              "Number of clicks: 2 for a double click. Default: 1.", NULL,
              false },
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
    {
        .name = "move_mouse", .role = JETKVM_API_ROLE_CONTROL, .input = true,
        .run = tool_move,
        .description = "Move the pointer to a point without a click, for "
            "example to show a tooltip. Returns a new screenshot.",
        .properties = {
            X_PROPERTY, Y_PROPERTY,
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
    {
        .name = "drag", .role = JETKVM_API_ROLE_CONTROL, .input = true,
        .run = tool_drag,
        .description = "Press the left button at one point, move to a second "
            "point, and release. Returns a new screenshot.",
        .properties = {
            { "from_x", "integer", "Start X in screenshot pixels.", NULL,
              true },
            { "from_y", "integer", "Start Y in screenshot pixels.", NULL,
              true },
            { "to_x", "integer", "End X in screenshot pixels.", NULL, true },
            { "to_y", "integer", "End Y in screenshot pixels.", NULL, true },
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
    {
        .name = "scroll", .role = JETKVM_API_ROLE_CONTROL, .input = true,
        .run = tool_scroll,
        .description = "Turn the mouse wheel with the pointer at a point. "
            "Returns a new screenshot. A computer with natural scrolling, "
            "which is the default on macOS, moves the content the opposite "
            "way. If the content moved the wrong way or did not move, use "
            "the opposite direction.",
        .properties = {
            X_PROPERTY, Y_PROPERTY,
            { "direction", "string", "Scroll direction.", DIRECTIONS, true },
            { "amount", "integer", "Wheel steps. Default: 3.", NULL, false },
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
    {
        .name = "type_text", .role = JETKVM_API_ROLE_CONTROL, .input = true,
        .run = tool_type_text,
        .description = "Type text on the keyboard at the current focus, 2000 "
            "characters at most. Use a newline for Enter. For shortcuts and "
            "special keys, use press_key. A program with autocorrect can "
            "change the typed text; paste_text puts in exact text. Returns a "
            "new screenshot.",
        .properties = {
            { "text", "string", "The text to type.", NULL, true },
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
    {
        .name = "paste_text", .role = JETKVM_API_ROLE_CONTROL, .input = true,
        .run = tool_paste_text,
        .description = "Paste text at the current focus through the "
            "clipboard: exact, fast, and independent of the keyboard layout. "
            "Needs OS Services on the connected computer; without it, the "
            "call returns an error and you use type_text. Replaces the "
            "clipboard content. Returns a new screenshot.",
        .properties = {
            { "text", "string", "The text to paste.", NULL, true },
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
    {
        .name = "copy_text", .role = JETKVM_API_ROLE_CONTROL,
        .run = tool_copy_text,
        .description = "Get the clipboard text of the connected computer as "
            "exact characters. First select the text and press the copy "
            "shortcut with press_key (ctrl+c, on macOS meta+c). Needs OS "
            "Services on the connected computer; without it, the call "
            "returns an error and you read the text from a screenshot.",
    },
    {
        .name = "press_key", .role = JETKVM_API_ROLE_CONTROL, .input = true,
        .run = tool_press_key,
        .description = "Press one key or one key combination, for example "
            "enter, esc, tab, f5, ctrl+c, alt+f4, ctrl+alt+delete, "
            "cmd+space. Returns a new screenshot.",
        .properties = {
            { "keys", "string",
              "Key names joined with +. Modifiers: ctrl, shift, alt, altgr, "
              "meta. cmd and win are other names for meta.", NULL, true },
            { "repeat", "integer", "Number of presses. Default: 1.", NULL,
              false },
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
#if CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP
    {
        .name = "batch_input", .role = JETKVM_API_ROLE_CONTROL, .input = true,
        .run = tool_batch_input,
        .description = "Execute an ordered batch of keyboard and mouse input "
            "steps in one call, with optional trailing screenshot (none, "
            "region or full). Stops immediately if a person uses the keyboard "
            "or mouse.",
        .properties = {
            { "steps", "array",
              "1 to 32 step objects with action (move_mouse, click, drag, "
              "scroll, press_key, type_text, wait) and its arguments.",
              NULL, true },
            { "screenshot", "string",
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
              "Trailing screenshot mode: none, region or full. Default: region "
              "when baseline is set, otherwise full.",
#else
              "Trailing screenshot mode: none, region or full. Default: full.",
#endif
              BATCH_SCREENSHOT_MODES, false },
            { "region", "object",
              "Optional {x, y, width, height} in screenshot pixels when "
              "screenshot is region.", NULL, false },
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
#endif
    {
        .name = "power", .role = JETKVM_API_ROLE_CONTROL, .run = tool_power,
        .description = "Wake the connected computer from sleep through USB. "
            "Returns a new screenshot.",
        .properties = {
            { "action", "string", "wake: wake from sleep through USB.",
              POWER_ACTIONS, true },
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
            BASELINE_PROPERTY,
#endif
        },
    },
    {
        .name = "mount_image", .role = JETKVM_API_ROLE_CONTROL,
        .run = tool_mount_image,
        .description = "Connect a disk image from an HTTP URL to the "
            "computer as a virtual USB drive.",
        .properties = {
            { "url", "string", "HTTP or HTTPS URL of an ISO or disk image.",
              NULL, true },
            { "mode", "string",
              "cdrom for an ISO image, disk for a raw disk image. Default: "
              "cdrom.", MEDIA_MODES, false },
        },
    },
    {
        .name = "unmount_image", .role = JETKVM_API_ROLE_CONTROL,
        .run = tool_unmount_image,
        .description = "Remove the virtual USB drive from the computer.",
    },
    {
        .name = "terminal", .role = JETKVM_API_ROLE_CONTROL,
        .run = tool_terminal,
        .description = "Run commands in a shell on the connected computer, "
            "as text, without the screen. Needs OS Services on the connected "
            "computer, with the terminal turned on; without it, the call "
            "returns an error and you use the screenshot, type_text and "
            "press_key tools. The call sends the input, then returns the "
            "output that arrives until the output stops for a moment, 5 "
            "seconds at most. Call without input to read more output of a "
            "long command. The session stays open between calls, and closes "
            "after 10 minutes without a call.",
        .properties = {
            { "input", "string",
              "Text to send. Write \\n for Enter. Control characters work, "
              "for example \\u0003 for ctrl+c. Leave it out to read new "
              "output only.", NULL, false },
        },
    },
    {
        .name = "list_methods", .role = JETKVM_API_ROLE_ADMIN,
        .run = tool_list_methods,
        .description = "List the JSON-RPC methods of the JetKVM that "
            "call_method can use.",
    },
    {
        .name = "call_method", .role = JETKVM_API_ROLE_ADMIN,
        .run = tool_call_method,
        .description = "Call a JSON-RPC method of the JetKVM, to read or "
            "change its settings.",
        .properties = {
            { "method", "string", "Method name from list_methods.", NULL,
              true },
            { "params", "object", "Parameters by name.", NULL, false },
        },
    },
};

#define TOOL_COUNT (sizeof(TOOLS) / sizeof(TOOLS[0]))
#define TOOL_PROPERTY_COUNT \
    (sizeof(TOOLS[0].properties) / sizeof(TOOLS[0].properties[0]))

static bool add_tool(cJSON *tools, const tool_t *tool)
{
    cJSON *entry = cJSON_CreateObject();
    if (!entry || !cJSON_AddItemToArray(tools, entry)) {
        cJSON_Delete(entry);
        return false;
    }
    cJSON *schema = NULL;
    cJSON *properties = NULL;
    cJSON *required = NULL;
    if (!cJSON_AddStringToObject(entry, "name", tool->name) ||
        !cJSON_AddStringToObject(entry, "description", tool->description) ||
        !(schema = cJSON_AddObjectToObject(entry, "inputSchema")) ||
        !cJSON_AddStringToObject(schema, "type", "object") ||
        !(properties = cJSON_AddObjectToObject(schema, "properties"))) {
        return false;
    }
    for (size_t i = 0; i < TOOL_PROPERTY_COUNT && tool->properties[i].name;
         ++i) {
        const tool_property_t *property = &tool->properties[i];
        cJSON *item = cJSON_AddObjectToObject(properties, property->name);
        if (!item || !cJSON_AddStringToObject(item, "type", property->type)) {
            return false;
        }
#if CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP
        if (strcmp(property->type, "array") == 0) {
            cJSON *items = cJSON_AddObjectToObject(item, "items");
            if (!items || !cJSON_AddStringToObject(items, "type", "object")) {
                return false;
            }
        }
#endif
        if (property->values) {
            cJSON *values = cJSON_AddArrayToObject(item, "enum");
            for (size_t j = 0; values && property->values[j]; ++j) {
                cJSON *value = cJSON_CreateString(property->values[j]);
                if (!value || !cJSON_AddItemToArray(values, value)) {
                    cJSON_Delete(value);
                    return false;
                }
            }
            if (!values) {
                return false;
            }
        }
        if (!cJSON_AddStringToObject(item, "description",
                                     property->description)) {
            return false;
        }
        if (property->required) {
            if (!required &&
                !(required = cJSON_AddArrayToObject(schema, "required"))) {
                return false;
            }
            cJSON *name = cJSON_CreateString(property->name);
            if (!name || !cJSON_AddItemToArray(required, name)) {
                cJSON_Delete(name);
                return false;
            }
        }
    }
    return true;
}

static cJSON *new_response(const cJSON *id, cJSON **result)
{
    cJSON *response = cJSON_CreateObject();
    cJSON *id_copy = cJSON_Duplicate(id, true);
    if (!response || !id_copy ||
        !cJSON_AddStringToObject(response, "jsonrpc", "2.0") ||
        !cJSON_AddItemToObject(response, "id", id_copy)) {
        cJSON_Delete(id_copy);
        cJSON_Delete(response);
        return NULL;
    }
    if (result && !(*result = cJSON_AddObjectToObject(response, "result"))) {
        cJSON_Delete(response);
        return NULL;
    }
    return response;
}

static void send_protocol_error(api_call_t *call, httpd_req_t *req,
                                const cJSON *id, int code, const char *format,
                                ...)
{
    jetkvm_api_error_t error = { .status = 200, .code = code };
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error.message, sizeof(error.message), format, arguments);
    va_end(arguments);
    api_send_error(req, id, &error, call);
}

static cJSON *text_content(const char *text)
{
    cJSON *item = cJSON_CreateObject();
    if (!item || !cJSON_AddStringToObject(item, "type", "text") ||
        !cJSON_AddStringToObject(item, "text", text)) {
        cJSON_Delete(item);
        return NULL;
    }
    return item;
}

static bool send_chunk(api_call_t *call, httpd_req_t *req, const char *text,
                       size_t size)
{
    if (size == 0) {
        return true;
    }
    if (httpd_resp_send_chunk(req, text, (ssize_t)size) == ESP_OK) {
        api_add_resp_bytes(call, size);
        return true;
    }
    return false;
}

static bool send_text(api_call_t *call, httpd_req_t *req, const char *text)
{
    return send_chunk(call, req, text, strlen(text));
}

/* The JPEG as base64 would double the reply in memory, so the response goes
 * out in pieces and the picture is encoded piece by piece. */
static void send_tool_result(api_call_t *call, httpd_req_t *req,
                             const cJSON *id, const tool_result_t *result)
{
    const char *text = result->long_text ? result->long_text : result->text;
    cJSON *first = text_content(text);
    cJSON *second = result->note ? text_content(result->note) : NULL;
    cJSON *third = result->elements ? text_content(result->elements) : NULL;
    char *id_text = cJSON_PrintUnformatted(id);
    char *first_text = first ? cJSON_PrintUnformatted(first) : NULL;
    char *second_text = second ? cJSON_PrintUnformatted(second) : NULL;
    char *third_text = third ? cJSON_PrintUnformatted(third) : NULL;
    char *encoded = result->screenshot.jpeg ?
        jetkvm_memory_policy_control_alloc(MCP_BASE64_INPUT_BYTES / 3U * 4U + 1U) :
        NULL;
    cJSON_Delete(first);
    cJSON_Delete(second);
    cJSON_Delete(third);
    if (!id_text || !first_text || (result->note && !second_text) ||
        (result->elements && !third_text) ||
        (result->screenshot.jpeg && !encoded)) {
        send_protocol_error(call, req, id, -32603, "Internal error");
    } else {
        api_set_json_headers(req, 200);
        bool sent = send_text(call, req, "{\"jsonrpc\":\"2.0\",\"id\":") &&
            send_text(call, req, id_text) &&
            send_text(call, req, ",\"result\":{\"content\":[") &&
            send_text(call, req, first_text) &&
            (!second_text ||
             (send_text(call, req, ",") && send_text(call, req, second_text)));
        if (sent && result->screenshot.jpeg) {
            sent = send_text(call, req, ",{\"type\":\"image\",\"data\":\"");
            for (size_t offset = 0;
                 sent && offset < result->screenshot.jpeg_size;
                 offset += MCP_BASE64_INPUT_BYTES) {
                size_t size = result->screenshot.jpeg_size - offset;
                if (size > MCP_BASE64_INPUT_BYTES) {
                    size = MCP_BASE64_INPUT_BYTES;
                }
                size_t written = 0;
                sent = mbedtls_base64_encode(
                           (unsigned char *)encoded,
                           MCP_BASE64_INPUT_BYTES / 3U * 4U + 1U, &written,
                           result->screenshot.jpeg + offset, size) == 0 &&
                       send_chunk(call, req, encoded, written);
            }
            sent = sent && send_text(call, req, "\",\"mimeType\":\"image/jpeg\"}");
        }
        sent = sent && (!third_text ||
                        (send_text(call, req, ",") &&
                         send_text(call, req, third_text)));
        sent = sent && send_text(call, req, result->is_error ?
                                                "],\"isError\":true}}" : "]}}");
        if (sent) {
            (void)httpd_resp_send_chunk(req, NULL, 0);
        } else {
            ESP_LOGW(TAG, "the client left before the end of a tool result");
        }
    }
    jetkvm_memory_policy_control_free(encoded);
    cJSON_free(id_text);
    cJSON_free(first_text);
    cJSON_free(second_text);
    cJSON_free(third_text);
}

static void format_safe_tool_target(const char *tool_name, const cJSON *args,
                                    char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return;
    }
    out[0] = '\0';
    if (tool_name == NULL) {
        return;
    }
    if (strcmp(tool_name, "screenshot") == 0) {
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
        const cJSON *b = cJSON_IsObject(args) ?
            cJSON_GetObjectItemCaseSensitive(args, "baseline") : NULL;
        (void)snprintf(out, cap, "%s",
                       (cJSON_IsNumber(b) && b->valuedouble >= 1.0) ?
                           "delta" : "full");
#else
        (void)snprintf(out, cap, "full");
#endif
    } else if (strcmp(tool_name, "zoom") == 0 && cJSON_IsObject(args)) {
        const cJSON *x = cJSON_GetObjectItemCaseSensitive(args, "x");
        const cJSON *y = cJSON_GetObjectItemCaseSensitive(args, "y");
        const cJSON *w = cJSON_GetObjectItemCaseSensitive(args, "width");
        const cJSON *h = cJSON_GetObjectItemCaseSensitive(args, "height");
        (void)snprintf(out, cap, "%dx%d@%d,%d",
                       cJSON_IsNumber(w) ? (int)w->valuedouble : 0,
                       cJSON_IsNumber(h) ? (int)h->valuedouble : 0,
                       cJSON_IsNumber(x) ? (int)x->valuedouble : 0,
                       cJSON_IsNumber(y) ? (int)y->valuedouble : 0);
    } else if ((strcmp(tool_name, "click") == 0 ||
                strcmp(tool_name, "move_mouse") == 0 ||
                strcmp(tool_name, "scroll") == 0) &&
               cJSON_IsObject(args)) {
        const cJSON *x = cJSON_GetObjectItemCaseSensitive(args, "x");
        const cJSON *y = cJSON_GetObjectItemCaseSensitive(args, "y");
        (void)snprintf(out, cap, "x=%d,y=%d",
                       cJSON_IsNumber(x) ? (int)x->valuedouble : 0,
                       cJSON_IsNumber(y) ? (int)y->valuedouble : 0);
    } else if (strcmp(tool_name, "drag") == 0 && cJSON_IsObject(args)) {
        const cJSON *fx = cJSON_GetObjectItemCaseSensitive(args, "from_x");
        const cJSON *fy = cJSON_GetObjectItemCaseSensitive(args, "from_y");
        const cJSON *tx = cJSON_GetObjectItemCaseSensitive(args, "to_x");
        const cJSON *ty = cJSON_GetObjectItemCaseSensitive(args, "to_y");
        (void)snprintf(out, cap, "%d,%d->%d,%d",
                       cJSON_IsNumber(fx) ? (int)fx->valuedouble : 0,
                       cJSON_IsNumber(fy) ? (int)fy->valuedouble : 0,
                       cJSON_IsNumber(tx) ? (int)tx->valuedouble : 0,
                       cJSON_IsNumber(ty) ? (int)ty->valuedouble : 0);
    } else if ((strcmp(tool_name, "type") == 0 ||
                strcmp(tool_name, "type_text") == 0 ||
                strcmp(tool_name, "paste_text") == 0) &&
               cJSON_IsObject(args)) {
        const cJSON *t = cJSON_GetObjectItemCaseSensitive(args, "text");
        size_t len = cJSON_IsString(t) ? strlen(t->valuestring) : 0U;
        (void)snprintf(out, cap, "chars=%u", (unsigned)len);
    } else if (strcmp(tool_name, "press_key") == 0 && cJSON_IsObject(args)) {
        const cJSON *r = cJSON_GetObjectItemCaseSensitive(args, "repeat");
        int rep = cJSON_IsNumber(r) ? (int)r->valuedouble : 1;
        (void)snprintf(out, cap, "keys=1,repeat=%d", rep);
#if CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP
    } else if (strcmp(tool_name, "batch_input") == 0 && cJSON_IsObject(args)) {
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(args, "steps");
        const cJSON *sh = cJSON_GetObjectItemCaseSensitive(args, "screenshot");
        int cnt = cJSON_IsArray(st) ? cJSON_GetArraySize(st) : 0;
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
        const cJSON *b = cJSON_GetObjectItemCaseSensitive(args, "baseline");
        const char *def_mode =
            (cJSON_IsNumber(b) && b->valuedouble >= 1.0) ? "region" : "full";
        const char *mode = cJSON_IsString(sh) ? sh->valuestring : def_mode;
#else
        const char *mode = cJSON_IsString(sh) ? sh->valuestring : "full";
#endif
        (void)snprintf(out, cap, "steps=%d,shot=%.16s", cnt, mode);
#endif
    } else if (strcmp(tool_name, "terminal") == 0 && cJSON_IsObject(args)) {
        const cJSON *inp = cJSON_GetObjectItemCaseSensitive(args, "input");
        size_t len = cJSON_IsString(inp) ? strlen(inp->valuestring) : 0U;
        if (len > 0U) {
            (void)snprintf(out, cap, "input_bytes=%u", (unsigned)len);
        } else {
            (void)snprintf(out, cap, "poll_output");
        }
    } else if (strcmp(tool_name, "call_method") == 0 && cJSON_IsObject(args)) {
        const cJSON *m = cJSON_GetObjectItemCaseSensitive(args, "method");
        if (cJSON_IsString(m)) {
            (void)snprintf(out, cap, "rpc:%.40s", m->valuestring);
        }
    }
}

static void call_tool(api_call_t *call, httpd_req_t *req, const cJSON *id,
                      const cJSON *params)
{
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(params, "name");
    const cJSON *args = cJSON_GetObjectItemCaseSensitive(params, "arguments");
    if (!cJSON_IsObject(params) || !cJSON_IsString(name) ||
        (args && !cJSON_IsObject(args) && !cJSON_IsNull(args))) {
        api_note_audit_detail(call, "tools/call", "", "error", 400U,
                              "Invalid MCP tool params");
        send_protocol_error(call, req, id, -32602, "Invalid params");
        return;
    }
    const tool_t *tool = NULL;
    for (size_t i = 0; i < TOOL_COUNT && !tool; ++i) {
        if (strcmp(TOOLS[i].name, name->valuestring) == 0 &&
            jetkvm_api_role_allows(call->identity.role, TOOLS[i].role)) {
            tool = &TOOLS[i];
        }
    }
    if (!tool) {
        api_note_audit_detail(call, name->valuestring, "", "denied", 403U,
                              "MCP tool denied or unknown");
        send_protocol_error(call, req, id, -32602, "Unknown tool: %.200s",
                            name->valuestring);
        return;
    }
    char safe_target[48];
    format_safe_tool_target(tool->name, args, safe_target, sizeof(safe_target));
    api_note_audit_detail(call, tool->name, safe_target, NULL, 0U, NULL);
    tool_result_t *result = jetkvm_memory_policy_control_alloc(sizeof(*result));
    if (!result) {
        send_protocol_error(call, req, id, -32603, "Internal error");
        return;
    }
    memset(result, 0, sizeof(*result));
    tool_run_t run = {
        .call = call,
        .args = cJSON_IsObject(args) ? args : NULL,
        .result = result,
    };
    jetkvm_api_error_t refused;
    bool allowed = tool->input ?
        api_input_allowed(call, &refused) :
        jetkvm_api_access_allowed(&call->identity, &refused);
    const int64_t start = esp_timer_get_time();
    if (!allowed) {
        result->is_error = true;
        snprintf(result->text, sizeof(result->text), "%s", refused.message);
        api_note_audit_detail(call, tool->name, safe_target, "denied",
                              (uint16_t)(refused.status ? refused.status : 409),
                              "MCP tool blocked");
#if CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP
    } else if (!parse_baseline_arg(&run)) {
        result->is_error = true;
        api_note_audit_detail(call, tool->name, safe_target, "error", 400U,
                              "MCP tool bad baseline");
#endif
    } else if (!tool->run(&run)) {
        result->is_error = true;
        api_note_audit_detail(call, tool->name, safe_target, "error", 500U,
                              "MCP tool failed");
        ESP_LOGW(TAG, "tool %s of token %s failed: %s", tool->name,
                 call->identity.name, result->text);
    } else {
        api_note_audit_detail(call, tool->name, safe_target, "ok", 200U, NULL);
        ESP_LOGI(TAG, "tool %s of token %s: %u ms", tool->name,
                 call->identity.name,
                 (unsigned)((esp_timer_get_time() - start) / 1000));
    }
    if (result->is_error) {
        jetkvm_video_screenshot_free(&result->screenshot);
        heap_caps_free(result->elements);
        result->elements = NULL;
        result->long_text = NULL;
        result->note = NULL;
    }
    send_tool_result(call, req, id, result);
    jetkvm_video_screenshot_free(&result->screenshot);
    heap_caps_free(result->elements);
    cJSON_Delete(result->long_text_json);
    cJSON_free(result->long_text_heap);
    jetkvm_memory_policy_control_free(result);
}

void api_mcp_handle(api_call_t *call, httpd_req_t *req, const char *body,
                    size_t size)
{
    cJSON *request = cJSON_ParseWithLength(body, size);
    const cJSON *method = cJSON_GetObjectItemCaseSensitive(request, "method");
    if (!cJSON_IsObject(request) || !cJSON_IsString(method) ||
        method->valuestring[0] == '\0') {
        jetkvm_api_error_t error = { .status = 400, .code = -32700 };
        snprintf(error.message, sizeof(error.message),
                 "Send one JSON-RPC 2.0 request object with a method.");
        api_send_error(req, NULL, &error, call);
        cJSON_Delete(request);
        return;
    }
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "id");
    const cJSON *params = cJSON_GetObjectItemCaseSensitive(request, "params");
    if (!id || cJSON_IsNull(id)) {
        /* A notification, such as notifications/initialized. */
        httpd_resp_set_status(req, "202 Accepted");
        (void)httpd_resp_send(req, NULL, 0);
        cJSON_Delete(request);
        return;
    }

    cJSON *result = NULL;
    cJSON *response = NULL;
    bool built = false;
    if (strcmp(method->valuestring, "initialize") == 0) {
        const cJSON *client_info =
            cJSON_GetObjectItemCaseSensitive(params, "clientInfo");
        const cJSON *ci_name =
            cJSON_GetObjectItemCaseSensitive(client_info, "name");
        const cJSON *ci_ver =
            cJSON_GetObjectItemCaseSensitive(client_info, "version");
        const cJSON *ci_model =
            cJSON_GetObjectItemCaseSensitive(client_info, "model");
        if (!cJSON_IsString(ci_model)) {
            const cJSON *meta = cJSON_GetObjectItemCaseSensitive(params, "_meta");
            ci_model = cJSON_GetObjectItemCaseSensitive(meta, "model");
        }
        webrtc_activity_note_mcp_initialize(
            call->identity.id,
            cJSON_IsString(ci_name) ? ci_name->valuestring : NULL,
            cJSON_IsString(ci_ver) ? ci_ver->valuestring : NULL,
            cJSON_IsString(ci_model) ? ci_model->valuestring : NULL,
            (uint64_t)(esp_timer_get_time() / 1000LL));
        api_report_activity_ex(call, "Connected via MCP", NULL, false, NULL,
                               false);
        const cJSON *asked =
            cJSON_GetObjectItemCaseSensitive(params, "protocolVersion");
        const char *version = MCP_PROTOCOL_VERSIONS[0];
        for (size_t i = 0; cJSON_IsString(asked) &&
                           i < sizeof(MCP_PROTOCOL_VERSIONS) /
                                   sizeof(MCP_PROTOCOL_VERSIONS[0]);
             ++i) {
            if (strcmp(MCP_PROTOCOL_VERSIONS[i], asked->valuestring) == 0) {
                version = MCP_PROTOCOL_VERSIONS[i];
            }
        }
        char app_version[JETKVM_OTA_VERSION_CAPACITY];
        char system_version[JETKVM_OTA_VERSION_CAPACITY];
        jetkvm_ota_local_versions(app_version, sizeof(app_version),
                                  system_version, sizeof(system_version));
        cJSON *capabilities = NULL;
        cJSON *server = NULL;
        response = new_response(id, &result);
        built = response &&
            cJSON_AddStringToObject(result, "protocolVersion", version) &&
            (capabilities = cJSON_AddObjectToObject(result, "capabilities")) &&
            cJSON_AddObjectToObject(capabilities, "tools") &&
            (server = cJSON_AddObjectToObject(result, "serverInfo")) &&
            cJSON_AddStringToObject(server, "name", "jetkvm") &&
            cJSON_AddStringToObject(server, "title", "JetKVM Mini") &&
            cJSON_AddStringToObject(server, "version", app_version) &&
            cJSON_AddStringToObject(result, "instructions", MCP_INSTRUCTIONS);
    } else if (strcmp(method->valuestring, "ping") == 0) {
        response = new_response(id, &result);
        built = response != NULL;
    } else if (strcmp(method->valuestring, "tools/list") == 0) {
        response = new_response(id, &result);
        cJSON *tools = response ? cJSON_AddArrayToObject(result, "tools") : NULL;
        built = tools != NULL;
        for (size_t i = 0; built && i < TOOL_COUNT; ++i) {
            if (jetkvm_api_role_allows(call->identity.role, TOOLS[i].role)) {
                built = add_tool(tools, &TOOLS[i]);
            }
        }
    } else if (strcmp(method->valuestring, "tools/call") == 0) {
        call_tool(call, req, id, params);
        cJSON_Delete(request);
        return;
    } else {
        send_protocol_error(call, req, id, -32601,
                            "Method not found: \"%.200s\"", method->valuestring);
        cJSON_Delete(request);
        return;
    }
    if (built) {
        api_send_json(req, 200, response, call);
    } else {
        cJSON_Delete(response);
        send_protocol_error(call, req, id, -32603, "Internal error");
    }
    cJSON_Delete(request);
}
