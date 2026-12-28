/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include "api_server.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "jetkvm_access.h"
#include "jetkvm_hid_input.h"
#include "jetkvm_memory_policy.h"
#include "jetkvm_screen.h"
#include "jetkvm_screen_deck.h"
#include "jetkvm_virtual_media.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "webrtc_activity.h"
#include "webrtc_transport.h"

#define API_QUEUE_LENGTH 3U
#define API_BUSY_RETRY_AFTER_SECONDS "30"
/* The methods of the control protocol run on this stack as they run on the
 * peer task's. In internal RAM: a method can write flash. */
#define API_TASK_STACK 16384U
#define API_TASK_PRIORITY 4
#define API_TASK_IDLE_MS 15000U
#define API_BODY_TIMEOUT_US 10000000LL
#define API_DISPLAY_CARD_BODY_MAX 8192U
#define API_DISPLAY_CARD_TIMEOUT_US 250000LL
#define API_DISPLAY_CARD_BUSY_TIMEOUT_US 40000LL
#define API_DISPLAY_STREAM_INTERVAL_MS 5000ULL
#define API_AUDIT_BG_STACK 6144U
#define API_AUDIT_EXPORT_STACK 8192U
#define API_AUDIT_BG_INTERVAL_MS 5000U
#define API_POINTER_EVENT_INTERVAL_US 50000LL
#define API_SCREENSHOT_TIMEOUT_MS 500U
#define API_RESTART_DELAY_MS 500U
#define API_MACRO_POLL_MS 10U
#define API_MACRO_SLACK_MS 2000U
/* The HID worker sees a stop request at its next wake, after the USB write
 * in progress. */
#define API_MACRO_STOP_MS 200U

typedef enum {
    API_ROUTE_RPC,
    API_ROUTE_SCREENSHOT,
    API_ROUTE_MCP,
} api_route_t;

typedef struct {
    httpd_req_t *req;
    api_route_t route;
    jetkvm_api_identity_t identity;
    bool through_tailscale;
    char header_agent[49];
    char header_model[49];
    char header_ua[65];
    char peer_ip[48];
    char *body;
    size_t body_size;
    bool has_region;
    bool bad_query;
    char region[48];
} api_job_t;

static const char *TAG = "api";
static QueueHandle_t s_queue;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_task_running;
static int64_t s_last_pointer_event_us;
static int64_t s_last_audit_flush_ms;
static bool s_sd_hydrated;
static StaticSemaphore_t s_audit_io_mutex_buf;
static SemaphoreHandle_t s_audit_io_mutex;
static StaticSemaphore_t s_display_card_cache_mutex_buf;
static SemaphoreHandle_t s_display_card_cache_mutex;
static char *s_last_display_card_json;
static size_t s_last_display_card_len;
static uint64_t s_last_display_card_at_ms;
static TaskHandle_t s_audit_task;
static bool s_audit_export_running;
typedef struct {
    int64_t ms;
    char key[64];
} display_audit_dedup_t;
static display_audit_dedup_t s_display_audit_dedup[4];
static uint64_t s_last_display_accept_ms;
static uint64_t s_external_display_card_until_ms;
static uint64_t s_last_busy_activate_ms;
static uint8_t s_last_busy_activate_layout = 0xFFU;
static bool s_prev_state_valid;
static bool s_prev_enabled;
static bool s_prev_person_control;

void api_add_resp_bytes(api_call_t *call, size_t bytes)
{
    webrtc_activity_add_api_tx(bytes);
    if (call != NULL) {
        call->resp_bytes += (uint32_t)bytes;
    }
}

void api_note_audit_detail(api_call_t *call, const char *tool,
                           const char *target, const char *outcome,
                           uint16_t status, const char *action)
{
    if (call == NULL) {
        return;
    }
    if (tool != NULL && tool[0] != '\0') {
        snprintf(call->audit_tool, sizeof(call->audit_tool), "%s", tool);
    }
    if (target != NULL && target[0] != '\0') {
        snprintf(call->audit_target, sizeof(call->audit_target), "%s", target);
    }
    if (outcome != NULL && outcome[0] != '\0') {
        snprintf(call->audit_outcome, sizeof(call->audit_outcome), "%s", outcome);
    }
    if (status != 0U) {
        call->audit_status = status;
    }
    if (action != NULL && action[0] != '\0') {
        snprintf(call->audit_action, sizeof(call->audit_action), "%s", action);
    }
}

void api_delay_ms(uint32_t milliseconds)
{
    TickType_t ticks = pdMS_TO_TICKS(milliseconds + portTICK_PERIOD_MS - 1U);
    vTaskDelay(ticks > 0 ? ticks : 1);
}

static const char *status_line(int status)
{
    switch (status) {
    case 200: return "200 OK";
    case 202: return "202 Accepted";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 403: return "403 Forbidden";
    case 409: return "409 Conflict";
    case 503: return "503 Service Unavailable";
    default: return "500 Internal Server Error";
    }
}

void api_set_json_headers(httpd_req_t *req, int status)
{
    httpd_resp_set_status(req, status_line(status));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    if (status == 401) {
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Bearer");
    }
}

static void api_send_busy(httpd_req_t *req)
{
    /* Admission can fail under memory pressure, before the request is parsed. */
    static const char response[] =
        "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32603,"
        "\"message\":\"The JetKVM is busy with other API calls. Try again.\","
        "\"data\":{\"retry_after\":" API_BUSY_RETRY_AFTER_SECONDS "}}}";
    api_set_json_headers(req, 503);
    (void)httpd_resp_set_hdr(req, "Retry-After", API_BUSY_RETRY_AFTER_SECONDS);
    (void)httpd_resp_send(req, response, sizeof(response) - 1);
}

void api_send_json(httpd_req_t *req, int status, cJSON *response,
                   api_call_t *call)
{
    api_set_json_headers(req, status);
    if (response && call && call->reply &&
        cJSON_PrintPreallocated(response, call->reply,
                                (int)JETKVM_MEMORY_RPC_SCRATCH_BYTES, false)) {
        size_t len = strlen(call->reply);
        (void)httpd_resp_send(req, call->reply, (ssize_t)len);
        api_add_resp_bytes(call, len);
    } else {
        char *text = response ? cJSON_PrintUnformatted(response) : NULL;
        if (text) {
            size_t len = strlen(text);
            (void)httpd_resp_send(req, text, (ssize_t)len);
            api_add_resp_bytes(call, len);
            cJSON_free(text);
        } else {
            httpd_resp_set_status(req, status_line(500));
            (void)httpd_resp_send(req, "{}", 2);
            api_add_resp_bytes(call, 2U);
        }
    }
    if (call != NULL && call->audit_status == 0U) {
        call->audit_status = (uint16_t)status;
    }
    cJSON_Delete(response);
}

void api_send_error(httpd_req_t *req, const cJSON *id,
                    const jetkvm_api_error_t *error, api_call_t *call)
{
    if (call != NULL && error != NULL) {
        const char *out = (error->status == 401 || error->status == 403 ||
                           error->status == 409) ?
                              "denied" :
                          (error->status == 503 ? "busy" : "error");
        api_note_audit_detail(call, NULL, NULL, out, (uint16_t)error->status,
                              NULL);
    }
    cJSON *response = cJSON_CreateObject();
    cJSON *body = NULL;
    cJSON *id_copy = id ? cJSON_Duplicate(id, true) : cJSON_CreateNull();
    bool built = response && id_copy &&
        cJSON_AddStringToObject(response, "jsonrpc", "2.0") &&
        cJSON_AddItemToObject(response, "id", id_copy);
    if (!built) {
        cJSON_Delete(id_copy);
    }
    built = built && (body = cJSON_AddObjectToObject(response, "error")) &&
        cJSON_AddNumberToObject(body, "code", error->code) &&
        cJSON_AddStringToObject(body, "message", error->message);
    if (!built) {
        cJSON_Delete(response);
        response = NULL;
    }
    api_send_json(req, error->status, response, call);
}

static jetkvm_api_error_t make_error(int status, int code, const char *format,
                                     ...)
{
    jetkvm_api_error_t error = { .status = status, .code = code };
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error.message, sizeof(error.message), format, arguments);
    va_end(arguments);
    return error;
}

static bool add_pointer(cJSON *params, const char *name,
                        const jetkvm_api_point_t *point)
{
    cJSON *pointer = cJSON_AddObjectToObject(params, name);
    return pointer &&
        cJSON_AddNumberToObject(pointer, "x",
                                (double)point->pointer_x_ppm / 1000000.0) &&
        cJSON_AddNumberToObject(pointer, "y",
                                (double)point->pointer_y_ppm / 1000000.0);
}

static void api_try_hydrate_from_sd_locked(void);

static void api_wake_audit_flusher(bool force_threshold)
{
    if (s_audit_task == NULL) {
        return;
    }
    if (force_threshold || webrtc_activity_pending_audit_bytes() >= 3072U) {
        (void)xTaskNotify(s_audit_task, 1U, eSetBits);
    }
}

static void api_flush_audit_locked(bool force)
{
    api_try_hydrate_from_sd_locked();
    if (!s_sd_hydrated) {
        return;
    }
    int64_t now_ms = esp_timer_get_time() / 1000LL;
    size_t est = webrtc_activity_pending_audit_bytes();
    if (est == 0U ||
        (!force && est < 3072U && s_last_audit_flush_ms != 0 &&
         now_ms - s_last_audit_flush_ms < 5000LL)) {
        return;
    }
    char *buf = jetkvm_memory_policy_control_alloc(4096U);
    if (buf == NULL) {
        return;
    }
    unsigned max_chunks = force ? 8U : 2U;
    for (unsigned c = 0U; c < max_chunks; ++c) {
        uint32_t lines = 0U;
        size_t pending = webrtc_activity_peek_audit(buf, 4096U, &lines);
        if (pending == 0U) {
            break;
        }
        uint64_t file_bytes = 0U;
        uint8_t seg_count = 0U;
        bool card_available = false;
        esp_err_t err = jetkvm_virtual_media_append_audit(
            buf, pending, &file_bytes, &seg_count, &card_available);
        if (err == ESP_OK) {
            webrtc_activity_consume_audit(pending, lines, card_available,
                                          file_bytes, seg_count);
            s_last_audit_flush_ms = now_ms;
        } else if (err == ESP_ERR_NOT_FOUND || !card_available) {
            s_sd_hydrated = false;
            webrtc_activity_notify_sd_removed();
            s_last_audit_flush_ms = now_ms;
            break;
        } else {
            s_last_audit_flush_ms = now_ms;
            break;
        }
    }
    jetkvm_memory_policy_control_free(buf);
}

static void api_flush_audit(bool force)
{
    if (s_audit_io_mutex == NULL ||
        xSemaphoreTake(s_audit_io_mutex,
                       force ? pdMS_TO_TICKS(1000U) : pdMS_TO_TICKS(50U)) !=
            pdTRUE) {
        return;
    }
    api_flush_audit_locked(force);
    xSemaphoreGive(s_audit_io_mutex);
}

static void api_try_hydrate_from_sd_locked(void)
{
    if (s_sd_hydrated) {
        return;
    }
    char *buf = jetkvm_memory_policy_control_alloc(8192U);
    if (buf == NULL) {
        return;
    }
    size_t out_len = 0U;
    uint64_t file_bytes = 0U;
    uint8_t seg_count = 0U;
    bool card_available = false;
    esp_err_t err = jetkvm_virtual_media_read_audit_segment(
        0U, JETKVM_AUDIT_OFFSET_TAIL, buf, 8192U, &out_len, &file_bytes,
        &seg_count, &card_available);
    if (err == ESP_OK || (err == ESP_ERR_NOT_FOUND && card_available)) {
        webrtc_activity_set_sd_status(card_available, file_bytes, seg_count);
        if (out_len > 0U) {
            (void)webrtc_activity_hydrate_jsonl(buf, out_len);
            if (webrtc_activity_is_hydrated()) {
                s_sd_hydrated = true;
            }
        } else {
            webrtc_activity_anchor_empty_sd();
            if (webrtc_activity_is_hydrated()) {
                s_sd_hydrated = true;
            }
        }
    } else if (err == ESP_ERR_NOT_FOUND || !card_available) {
        s_sd_hydrated = false;
        webrtc_activity_notify_sd_removed();
    }
    jetkvm_memory_policy_control_free(buf);
}

static void audit_sd_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (s_audit_io_mutex != NULL && !s_sd_hydrated &&
            xSemaphoreTake(s_audit_io_mutex, pdMS_TO_TICKS(100U)) == pdTRUE) {
            api_try_hydrate_from_sd_locked();
            xSemaphoreGive(s_audit_io_mutex);
        }
        api_flush_audit(false);
        (void)xTaskNotifyWait(0U, UINT32_MAX, NULL,
                              pdMS_TO_TICKS(API_AUDIT_BG_INTERVAL_MS));
    }
}

void api_report_activity_ex(api_call_t *call, const char *action,
                            const jetkvm_api_point_t *pointer, bool click,
                            const jetkvm_api_point_t *drag_from, bool is_input)
{
    if (is_input) {
        call->audit_is_input = true;
    }
    if (pointer && !click) {
        /* A pointer that a script moves at full rate would fill the event
         * slots of the data channel. */
        int64_t now = esp_timer_get_time();
        portENTER_CRITICAL(&s_lock);
        bool skip = s_last_pointer_event_us != 0 &&
            now - s_last_pointer_event_us < API_POINTER_EVENT_INTERVAL_US;
        if (!skip) {
            s_last_pointer_event_us = now;
        }
        portEXIT_CRITICAL(&s_lock);
        if (skip) {
            return;
        }
    }
    const char *role_name = jetkvm_api_role_name(call->identity.role);
    const char *source_name = call->through_tailscale ? "tailscale" : "lan";
    webrtc_activity_record_t rec = {
        .now_ms = (uint64_t)(esp_timer_get_time() / 1000LL),
        .unix_sec = (int64_t)time(NULL),
        .kind = call->audit_kind[0] != '\0' ? call->audit_kind : "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .req_bytes = call->req_bytes,
        .token_id = call->identity.id,
        .token_name = call->identity.name,
        .client = call->identity.client,
        .role = role_name,
        .source = source_name,
        .peer = call->peer_ip,
        .header_agent = call->header_agent,
        .header_model = call->header_model,
        .header_ua = call->header_ua,
        .tool = call->audit_tool,
        .target = call->audit_target,
        .action = action,
        .is_input = is_input,
        .in_flight = true,
    };
    webrtc_activity_actor_t actor = { 0 };
    uint32_t seq = call->activity_seq;
    if (seq == 0U) {
        seq = webrtc_activity_begin_call(&rec, &actor);
        call->activity_seq = seq;
    } else {
        webrtc_activity_actor_input_t in = {
            .token_id = call->identity.id,
            .token_name = call->identity.name,
            .header_agent = call->header_agent,
            .header_model = call->header_model,
            .header_ua = call->header_ua,
        };
        webrtc_activity_resolve_actor(&in, &actor, rec.now_ms);
        api_note_audit_detail(call, NULL, NULL, NULL, 0U, action);
    }

    cJSON *event = cJSON_CreateObject();
    cJSON *params = NULL;
    bool built = event &&
        cJSON_AddStringToObject(event, "jsonrpc", "2.0") &&
        cJSON_AddStringToObject(event, "method", "apiActivity") &&
        (params = cJSON_AddObjectToObject(event, "params")) &&
        cJSON_AddStringToObject(params, "token", call->identity.name) &&
        cJSON_AddStringToObject(params, "client", call->identity.client) &&
        cJSON_AddStringToObject(params, "agent", actor.agent) &&
        cJSON_AddStringToObject(params, "model", actor.model) &&
        cJSON_AddStringToObject(params, "mcpClient", actor.mcp_client) &&
        cJSON_AddStringToObject(params, "role", role_name) &&
        cJSON_AddBoolToObject(params, "input", is_input) &&
        cJSON_AddStringToObject(params, "source", source_name) &&
        cJSON_AddStringToObject(params, "action", action) &&
        (!pointer || add_pointer(params, "pointer", pointer)) &&
        (!click || cJSON_AddBoolToObject(params, "click", true)) &&
        (!drag_from || add_pointer(params, "dragFrom", drag_from));
    char text[1024];
    if (built && cJSON_PrintPreallocated(event, text, sizeof(text), false)) {
        (void)webrtc_transport_send_rpc_notification((const uint8_t *)text,
                                                     strlen(text));
    }
    cJSON_Delete(event);
}

void api_report_activity(const api_call_t *call, const char *action,
                         const jetkvm_api_point_t *pointer, bool click,
                         const jetkvm_api_point_t *drag_from)
{
    api_report_activity_ex((api_call_t *)call, action, pointer, click,
                           drag_from, true);
}

static void api_state_changed(bool enabled, bool person_control)
{
    uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
    int64_t now_sec = (int64_t)time(NULL);
    if (s_prev_state_valid) {
        if (person_control != s_prev_person_control) {
            webrtc_activity_record_control(
                now_ms, now_sec,
                person_control ? "Person took control (paused agents)" :
                                 "Person resumed agent control",
                person_control);
        }
        if (enabled != s_prev_enabled) {
            webrtc_activity_record_control(
                now_ms, now_sec,
                enabled ? "API access enabled" : "API access disabled", false);
        }
    }
    s_prev_state_valid = true;
    s_prev_enabled = enabled;
    s_prev_person_control = person_control;

    char event[128];
    int length = snprintf(
        event, sizeof(event),
        "{\"jsonrpc\":\"2.0\",\"method\":\"apiAccessState\",\"params\":"
        "{\"enabled\":%s,\"personControl\":%s}}",
        enabled ? "true" : "false", person_control ? "true" : "false");
    (void)webrtc_transport_send_rpc_notification((const uint8_t *)event,
                                                 (size_t)length);
}

bool api_method_allowed(const api_call_t *call, const char *method,
                        jetkvm_api_error_t *error)
{
    bool known = false;
    const char *name;
    for (size_t i = 0; !known && (name = jetkvm_control_rpc_method_name(i));
         ++i) {
        known = strcmp(name, method) == 0;
    }
    if (!known) {
        *error = make_error(200, -32601, "Method not found");
        return false;
    }
    if (jetkvm_api_method_refused(&call->identity, method, error)) {
        return false;
    }
    return !jetkvm_api_method_is_input(method) ||
           api_input_allowed(call, error);
}

bool api_input_allowed(const api_call_t *call, jetkvm_api_error_t *error)
{
    if (!jetkvm_api_input_allowed(&call->identity, error)) {
        return false;
    }
    if (jetkvm_hid_input_macro_busy()) {
        *error = make_error(409, JETKVM_API_ERROR_PERSON_INPUT,
                            "The keyboard is in use by a paste or a macro. "
                            "Wait a few seconds and try again.");
        return false;
    }
    return true;
}

bool api_wait_token_macro(const api_call_t *call, uint32_t run,
                          uint32_t steps_ms, jetkvm_api_error_t *error)
{
    const uint32_t budget_ms = steps_ms + API_MACRO_SLACK_MS;
    jetkvm_hid_input_token_macro_state_t state;
    bool cancelled = false;
    for (uint32_t waited = 0;
         (state = jetkvm_hid_input_token_macro_state(run)) ==
             JETKVM_HID_INPUT_TOKEN_MACRO_RUNNING;
         waited += API_MACRO_POLL_MS) {
        if (!jetkvm_api_input_allowed(&call->identity, error)) {
            jetkvm_hid_input_cancel_token_macro(run);
            return false;
        }
        if (!cancelled && waited >= budget_ms) {
            jetkvm_hid_input_cancel_token_macro(run);
            cancelled = true;
        }
        if (waited >= budget_ms + API_MACRO_STOP_MS) {
            break;
        }
        api_delay_ms(API_MACRO_POLL_MS);
    }
    if (state == JETKVM_HID_INPUT_TOKEN_MACRO_COMPLETED) {
        return true;
    }
    /* A key of a person, a browser that connects and the loss of USB end
     * the macro. Only the first is a refusal that has its own error. */
    if (jetkvm_api_input_allowed(&call->identity, error)) {
        *error = make_error(200, -32603,
                            "The input was stopped before the end. Take a "
                            "screenshot to see the result.");
    }
    return false;
}

static bool reply_with_error(api_call_t *call, const char *request,
                             size_t size, const jetkvm_api_error_t *error,
                             const char **reply, size_t *reply_size)
{
    cJSON *parsed = cJSON_ParseWithLength(request, size);
    cJSON *id = cJSON_DetachItemFromObjectCaseSensitive(parsed, "id");
    cJSON_Delete(parsed);
    cJSON *response = cJSON_CreateObject();
    cJSON *body = NULL;
    if (!id) {
        id = cJSON_CreateNull();
    }
    bool built = response && id &&
        cJSON_AddStringToObject(response, "jsonrpc", "2.0") &&
        cJSON_AddItemToObject(response, "id", id);
    if (!built) {
        cJSON_Delete(id);
    }
    built = built && (body = cJSON_AddObjectToObject(response, "error")) &&
        cJSON_AddNumberToObject(body, "code", error->code) &&
        cJSON_AddStringToObject(body, "message", error->message) &&
        cJSON_PrintPreallocated(response, call->reply,
                                (int)JETKVM_MEMORY_RPC_SCRATCH_BYTES, false);
    cJSON_Delete(response);
    if (!built) {
        return false;
    }
    call->rpc_status = error->status;
    *reply = call->reply;
    *reply_size = strlen(call->reply);
    return true;
}

static bool token_still_allowed(void *ctx)
{
    const api_call_t *call = ctx;
    jetkvm_api_error_t error;
    return jetkvm_api_access_allowed(&call->identity, &error);
}

static void finish_worker_reply(api_call_t *call)
{
    if (call->worker_held) {
        rpc_worker_call_finish(&call->worker);
        call->worker_held = false;
    }
}

bool api_rpc_run(api_call_t *call, const char *request, size_t size,
                 const char **reply, size_t *reply_size)
{
    finish_worker_reply(call);
    call->rpc_status = 200;
    call->effects.input_dropped = false;
    call->effects.macro_busy = false;
    call->effects.macro_run = 0U;
    /* A method that blocks runs on its RPC worker, behind the requests of
     * the session. */
    jetkvm_api_error_t error;
    if (rpc_worker_call((const uint8_t *)request, size, token_still_allowed,
                        call, &call->worker)) {
        call->worker_held = true;
        *reply = rpc_worker_reply_text(&call->worker);
        *reply_size = call->worker.length;
        if (call->worker.length == 0 &&
            !jetkvm_api_access_allowed(&call->identity, &error)) {
            return reply_with_error(call, request, size, &error, reply,
                                    reply_size);
        }
        return call->worker.length > 0;
    }
    size_t written = 0;
    bool is_admin = call->identity.role >= JETKVM_API_ROLE_ADMIN;
    if (webrtc_api_rpc_dispatch((const uint8_t *)request, size, is_admin,
                                call->reply, JETKVM_MEMORY_RPC_SCRATCH_BYTES,
                                &written, &call->effects) !=
        JETKVM_CONTROL_RESPONSE_READY) {
        jetkvm_hid_input_cancel_token_macro(call->effects.macro_run);
        return false;
    }
    *reply = call->reply;
    *reply_size = written;
    if (call->effects.macro_busy) {
        error = make_error(409, JETKVM_API_ERROR_PERSON_INPUT,
                           "The keyboard is in use by a paste or a macro. "
                           "Wait a few seconds and try again.");
        return reply_with_error(call, request, size, &error, reply,
                                reply_size);
    }
    if (call->effects.input_dropped) {
        error = make_error(200, -32603,
                           "the JetKVM could not send the input: its USB "
                           "connection to the computer is not ready");
        return reply_with_error(call, request, size, &error, reply,
                                reply_size);
    }
    if (call->effects.macro_run != 0U &&
        !api_wait_token_macro(call, call->effects.macro_run,
                              call->effects.macro_ms, &error)) {
        return reply_with_error(call, request, size, &error, reply,
                                reply_size);
    }
    return true;
}

const char *api_screenshot(const jetkvm_video_screenshot_request_t *request,
                           jetkvm_video_screenshot_t *screenshot)
{
    jetkvm_video_screenshot_request_t timed = *request;
    timed.timeout_ms = API_SCREENSHOT_TIMEOUT_MS;
    switch (jetkvm_video_screenshot(&timed, screenshot)) {
    case JETKVM_VIDEO_SCREENSHOT_OK:
        return NULL;
    case JETKVM_VIDEO_SCREENSHOT_NO_SIGNAL:
        return "the connected computer sends no picture";
    case JETKVM_VIDEO_SCREENSHOT_GUEST_VIDEO:
        return "this release of OS Services cannot send screenshots, and it "
               "sends the video. Install OS Services 0.4.7 or later. Or a "
               "person can turn off Video in the OS Services settings of the "
               "web UI. An Admin token can call setOsServicesSettings with "
               "settings {\"video_enabled\": false}";
    case JETKVM_VIDEO_SCREENSHOT_GUEST_SWITCHING:
        return "the video is switching between OS Services and the HDMI "
               "capture. Try again in a few seconds";
    case JETKVM_VIDEO_SCREENSHOT_GUEST_NOT_SENT:
        return "the screenshot request could not be sent to OS Services";
    case JETKVM_VIDEO_SCREENSHOT_GUEST_NO_ANSWER:
        return "OS Services did not send the screenshot";
    case JETKVM_VIDEO_SCREENSHOT_GUEST_FAILED:
        return "OS Services could not make the screenshot";
    case JETKVM_VIDEO_SCREENSHOT_GUEST_TOO_LARGE:
        return "the screenshot of OS Services is too large for the JetKVM";
    case JETKVM_VIDEO_SCREENSHOT_GUEST_WRONG_IMAGE:
        return "OS Services sent a screenshot that is not the image it "
               "describes";
    case JETKVM_VIDEO_SCREENSHOT_SUSPENDED:
        return "a screenshot is not available while the JetKVM installs an "
               "update. Try again when that is done";
    case JETKVM_VIDEO_SCREENSHOT_INVALID_REGION:
        return "the region is not inside the screen";
    case JETKVM_VIDEO_SCREENSHOT_NO_MEMORY:
        return "the JetKVM has no memory free for a screenshot. Try again";
    case JETKVM_VIDEO_SCREENSHOT_SESSION_START:
        return "a person connects to the JetKVM at this moment. Try again";
    default:
        return "the JetKVM could not make the screenshot";
    }
}

typedef struct {
    jetkvm_api_region_t view;
    jetkvm_api_screen_t *screen;
    jetkvm_api_region_t *source;
    bool *invalid_region;
} api_view_crop_ctx_t;

static bool resolve_view_crop(void *arg,
                              const jetkvm_video_screenshot_t *screenshot,
                              uint16_t *crop_x, uint16_t *crop_y,
                              uint16_t *crop_width, uint16_t *crop_height)
{
    api_view_crop_ctx_t *ctx = arg;
    *ctx->screen = (jetkvm_api_screen_t) {
        .source_width = screenshot->source_width,
        .source_height = screenshot->source_height,
        .shown_width = screenshot->shown_width,
        .shown_height = screenshot->shown_height,
        .view_width = screenshot->width,
        .view_height = screenshot->height,
    };
    if (!jetkvm_api_screen_region(ctx->screen, &ctx->view, ctx->source)) {
        *ctx->invalid_region = true;
        return false;
    }
    *crop_x = (uint16_t)ctx->source->x;
    *crop_y = (uint16_t)ctx->source->y;
    *crop_width = (uint16_t)ctx->source->width;
    *crop_height = (uint16_t)ctx->source->height;
    return true;
}

const char *api_screenshot_view_region(
    const jetkvm_api_region_t *view, jetkvm_video_screenshot_t *screenshot,
    jetkvm_api_screen_t *screen, jetkvm_api_region_t *source,
    bool *invalid_region)
{
    *screen = (jetkvm_api_screen_t) { 0 };
    *source = (jetkvm_api_region_t) { 0 };
    *invalid_region = false;
    api_view_crop_ctx_t ctx = {
        .view = *view,
        .screen = screen,
        .source = source,
        .invalid_region = invalid_region,
    };
    const jetkvm_video_screenshot_request_t request = {
        .resolve_crop = resolve_view_crop,
        .resolve_crop_ctx = &ctx,
    };
    return api_screenshot(&request, screenshot);
}

static void report_input_activity(const api_call_t *call, const char *method,
                                  const cJSON *params)
{
    if (strcmp(method, "absMouseReport") == 0) {
        const cJSON *x = cJSON_GetObjectItemCaseSensitive(params, "x");
        const cJSON *y = cJSON_GetObjectItemCaseSensitive(params, "y");
        const cJSON *buttons =
            cJSON_GetObjectItemCaseSensitive(params, "buttons");
        bool pressed = cJSON_IsNumber(buttons) && buttons->valuedouble != 0;
        jetkvm_api_point_t point = {
            .pointer_x_ppm = cJSON_IsNumber(x) ?
                (int)(x->valuedouble * 1000000.0 / JETKVM_API_ABS_MOUSE_MAX) : 0,
            .pointer_y_ppm = cJSON_IsNumber(y) ?
                (int)(y->valuedouble * 1000000.0 / JETKVM_API_ABS_MOUSE_MAX) : 0,
        };
        api_report_activity(call, pressed ? "Pressed a mouse button" :
                                            "Moved the pointer",
                            &point, pressed, NULL);
    } else if (strcmp(method, "relMouseReport") == 0) {
        api_report_activity(call, "Moved the mouse", NULL, false, NULL);
    } else if (strcmp(method, "wheelReport") == 0) {
        api_report_activity(call, "Scrolled", NULL, false, NULL);
    } else {
        api_report_activity(call, "Pressed keys", NULL, false, NULL);
    }
}

static bool reply_has_result(const char *reply, size_t size)
{
    if (reply == NULL || size < 10U) {
        return false;
    }
    const char *p = reply;
    const char *end = reply + size;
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
            const char *s = p + 1;
            ++p;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) {
                    p += 2;
                } else {
                    ++p;
                }
            }
            if (p >= end) {
                return false;
            }
            size_t slen = (size_t)(p - s);
            ++p;
            if (depth == 1 && expect_key) {
                expect_key = false;
                while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' ||
                                   *p == '\n')) {
                    ++p;
                }
                if (p < end && *p == ':') {
                    ++p;
                    if (slen == 6U && memcmp(s, "result", 6U) == 0) {
                        return true;
                    }
                }
            }
        } else {
            ++p;
        }
    }
    return false;
}

static void run_rpc(const api_job_t *job, api_call_t *call, bool bg_daemon)
{
    cJSON *request = cJSON_ParseWithLength(job->body, job->body_size);
    const cJSON *method = cJSON_GetObjectItemCaseSensitive(request, "method");
    jetkvm_api_error_t error;
    if (!cJSON_IsObject(request) || !cJSON_IsString(method) ||
        method->valuestring[0] == '\0') {
        error = make_error(
            400, -32700,
            "Send one JSON-RPC 2.0 request object with a method.");
        api_send_error(job->req, NULL, &error, call);
        cJSON_Delete(request);
        return;
    }
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "id");
    char rpc_tgt[48];
    (void)snprintf(rpc_tgt, sizeof(rpc_tgt), "rpc:%.40s", method->valuestring);
    api_note_audit_detail(call, method->valuestring, rpc_tgt, NULL, 0U,
                          method->valuestring);
    if (!api_method_allowed(call, method->valuestring, &error)) {
        api_send_error(job->req, id, &error, call);
        cJSON_Delete(request);
        return;
    }

    bool interactive = !bg_daemon ||
                       jetkvm_control_rpc_counts_as_activity(method->valuestring);
    if (interactive) {
        webrtc_activity_kvm_call_enter();
        webrtc_activity_note_kvm_interaction(
            (uint64_t)(call->start_us / 1000LL));
    }

    /* JetKVM answers a request without "jsonrpc" or without an id too. The
     * dispatcher here answers neither, so the request gets both. */
    const char *text = job->body;
    size_t size = job->body_size;
    char *printed = NULL;
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(request, "jsonrpc");
    bool ready = true;
    if (!id || !cJSON_IsString(version) ||
        strcmp(version->valuestring, "2.0") != 0) {
        cJSON_DeleteItemFromObjectCaseSensitive(request, "jsonrpc");
        ready = cJSON_AddStringToObject(request, "jsonrpc", "2.0") &&
                (id || cJSON_AddNullToObject(request, "id")) &&
                (printed = cJSON_PrintUnformatted(request));
        if (ready) {
            text = printed;
            size = strlen(printed);
            id = cJSON_GetObjectItemCaseSensitive(request, "id");
        }
    }

    const char *reply = NULL;
    size_t reply_size = 0;
    if (ready && api_rpc_run(call, text, size, &reply, &reply_size)) {
        api_set_json_headers(job->req, call->rpc_status);
        (void)httpd_resp_send(job->req, reply, (ssize_t)reply_size);
        api_add_resp_bytes(call, reply_size);
        call->audit_status = (uint16_t)call->rpc_status;
        bool is_input = jetkvm_api_method_is_input(method->valuestring);
        if (is_input && reply_has_result(reply, reply_size)) {
            report_input_activity(
                call, method->valuestring,
                cJSON_GetObjectItemCaseSensitive(request, "params"));
        } else if (bg_daemon && !interactive && !is_input &&
                   call->rpc_status == 200 &&
                   webrtc_activity_is_readonly_daemon_tool(method->valuestring,
                                                           rpc_tgt) &&
                   reply_has_result(reply, reply_size)) {
            call->suppress_daemon_audit = true;
        }
    } else {
        ESP_LOGW(TAG, "no reply to %s of token %s", method->valuestring,
                 call->identity.name);
        error = make_error(200, -32603, "Internal error");
        api_send_error(job->req, id, &error, call);
    }
    if (interactive) {
        webrtc_activity_note_kvm_interaction(
            (uint64_t)(esp_timer_get_time() / 1000LL));
        webrtc_activity_kvm_call_exit();
    }
    cJSON_free(printed);
    cJSON_Delete(request);
}

static void run_screenshot(const api_job_t *job, api_call_t *call,
                           bool bg_daemon)
{
    jetkvm_video_screenshot_request_t request = { 0 };
    jetkvm_video_screenshot_t screenshot = { 0 };
    jetkvm_api_error_t error;
    const char *reason = NULL;
    api_note_audit_detail(call, "screenshot",
                          job->has_region ? "region" : "full", NULL, 0U,
                          "Took a screenshot");
    if (job->bad_query) {
        error = make_error(400, -32602,
                           "region must be x,y,width,height in pixels of "
                           "the screenshot");
        api_send_error(job->req, NULL, &error, call);
        return;
    }
    if (job->has_region) {
        jetkvm_api_region_t view;
        jetkvm_api_screen_t screen;
        jetkvm_api_region_t source;
        bool invalid_region = false;
        if (!jetkvm_api_region_parse(job->region, &view)) {
            error = make_error(400, -32602,
                               "region must be x,y,width,height in pixels "
                               "of the screenshot");
            api_send_error(job->req, NULL, &error, call);
            return;
        }
        reason = api_screenshot_view_region(&view, &screenshot, &screen,
                                            &source, &invalid_region);
        if (invalid_region) {
            error = make_error(400, -32602,
                               "the region must be inside the %dx%d screenshot",
                               screen.view_width, screen.view_height);
            api_send_error(job->req, NULL, &error, call);
            return;
        }
    } else {
        reason = api_screenshot(&request, &screenshot);
    }
    bool can_suppress = bg_daemon && !job->has_region;
    if (reason) {
        bool routine_no_signal =
            can_suppress &&
            strcmp(reason, "the connected computer sends no picture") == 0;
        if (!routine_no_signal) {
            ESP_LOGW(TAG, "no screenshot for token %s: %s",
                     call->identity.name, reason);
        } else {
            call->suppress_daemon_audit = true;
        }
        error = make_error(503, -32603, "%s", reason);
        api_send_error(job->req, NULL, &error, call);
        return;
    }
    api_note_audit_detail(call, "screenshot",
                          job->has_region ? "region" : "full", "ok", 200U,
                          "Took a screenshot");
    if (!can_suppress) {
        api_report_activity_ex(call, "Took a screenshot", NULL, false, NULL,
                               false);
    } else {
        call->suppress_daemon_audit = true;
    }
    httpd_resp_set_type(job->req, "image/jpeg");
    httpd_resp_set_hdr(job->req, "Cache-Control", "no-store");
    (void)httpd_resp_send(job->req, (const char *)screenshot.jpeg,
                          (ssize_t)screenshot.jpeg_size);
    api_add_resp_bytes(call, screenshot.jpeg_size);
    jetkvm_video_screenshot_free(&screenshot);
}

typedef struct {
    httpd_req_t *req;
    jetkvm_api_identity_t identity;
    bool through_tailscale;
    int64_t start_us;
    char h_agent[49];
    char h_model[49];
    char h_ua[65];
    char peer[48];
} audit_export_job_t;

static void audit_export_task(void *arg)
{
    audit_export_job_t *job = arg;
    int sockfd = httpd_req_to_sockfd(job->req);
    if (sockfd >= 0) {
        struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };
        (void)setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    }
    bool io_locked =
        s_audit_io_mutex != NULL &&
        xSemaphoreTake(s_audit_io_mutex, pdMS_TO_TICKS(2000U)) == pdTRUE;
    char *chunk = NULL;
    uint32_t resp_bytes = 0U;
    uint16_t status = 200U;
    const char *outcome = "ok";
    const char *action = "Exported audit ledger";
    bool socket_aborted = false;

    if (s_audit_io_mutex != NULL && !io_locked) {
        jetkvm_api_error_t err = make_error(
            503, -32603, "MicroSD audit storage is busy. Try again.");
        api_send_error(job->req, NULL, &err, NULL);
        status = 503U;
        outcome = "busy";
        action = "Audit export storage busy";
    } else {
        if (io_locked) {
            api_flush_audit_locked(true);
        }
        chunk = jetkvm_memory_policy_control_alloc(4096U);
    }

    if (status == 200U && chunk == NULL) {
        jetkvm_api_error_t err = make_error(503, -32603, "No memory free.");
        api_send_error(job->req, NULL, &err, NULL);
        status = 503U;
        outcome = "busy";
        action = "Audit export out of memory";
    } else if (status == 200U) {
        size_t probe_got = 0U;
        uint64_t probe_size = 0U;
        uint8_t probe_cnt = 0U;
        bool probe_card = false;
        esp_err_t probe_err = jetkvm_virtual_media_read_audit_segment(
            0U, 0U, chunk, 4096U, &probe_got, &probe_size, &probe_cnt,
            &probe_card);
        if (probe_err != ESP_OK && probe_err != ESP_ERR_NOT_FOUND) {
            jetkvm_api_error_t err = make_error(
                503, -32603, "MicroSD audit storage is busy. Try again.");
            api_send_error(job->req, NULL, &err, NULL);
            status = 503U;
            outcome = "busy";
            action = "Audit export storage busy";
        } else {
            httpd_resp_set_status(job->req, status_line(200));
            httpd_resp_set_type(job->req, "application/x-ndjson");
            httpd_resp_set_hdr(job->req, "Cache-Control", "no-store");
            httpd_resp_set_hdr(job->req, "X-Content-Type-Options", "nosniff");
            httpd_resp_set_hdr(job->req, "Content-Disposition",
                               "attachment; filename=\"jetkvm-audit.jsonl\"");
            bool sent_any = false;
            bool chunk_started = false;
            bool ok = true;
            for (int seg = 3; ok && seg >= 0; --seg) {
                uint64_t off = 0U;
                for (;;) {
                    size_t got = 0U;
                    uint64_t seg_size = 0U;
                    uint8_t seg_cnt = 0U;
                    bool card_avail = false;
                    esp_err_t err = jetkvm_virtual_media_read_audit_segment(
                        (uint8_t)seg, off, chunk, 4096U, &got, &seg_size,
                        &seg_cnt, &card_avail);
                    if (err == ESP_ERR_NOT_FOUND || !card_avail) {
                        break;
                    }
                    if (err != ESP_OK) {
                        ok = false;
                        break;
                    }
                    if (got == 0U) {
                        break;
                    }
                    chunk_started = true;
                    if (httpd_resp_send_chunk(job->req, chunk, (ssize_t)got) !=
                        ESP_OK) {
                        ok = false;
                        break;
                    }
                    webrtc_activity_add_api_tx(got);
                    resp_bytes += (uint32_t)got;
                    sent_any = true;
                    off += got;
                    vTaskDelay(1);
                    if (off >= seg_size) {
                        break;
                    }
                }
            }
            if (ok && !sent_any) {
                char *ram_buf = jetkvm_memory_policy_control_alloc(
                    WEBRTC_ACTIVITY_AUDIT_BUF_CAP);
                char *src = ram_buf != NULL ? ram_buf : chunk;
                size_t cap =
                    ram_buf != NULL ? WEBRTC_ACTIVITY_AUDIT_BUF_CAP : 4095U;
                uint32_t lines = 0U;
                size_t pending = webrtc_activity_peek_audit(src, cap, &lines);
                if (pending > 0U) {
                    chunk_started = true;
                    if (httpd_resp_send_chunk(job->req, src,
                                              (ssize_t)pending) == ESP_OK) {
                        webrtc_activity_add_api_tx(pending);
                        resp_bytes += (uint32_t)pending;
                    } else {
                        ok = false;
                    }
                }
                jetkvm_memory_policy_control_free(ram_buf);
            }
            if (ok) {
                chunk_started = true;
                if (httpd_resp_send_chunk(job->req, NULL, 0) != ESP_OK) {
                    ok = false;
                }
            }
            if (!ok) {
                status = 503U;
                outcome = "error";
                action = "Audit export interrupted";
                if (!chunk_started) {
                    jetkvm_api_error_t err = make_error(
                        503, -32603,
                        "MicroSD audit storage read failed. Try again.");
                    api_send_error(job->req, NULL, &err, NULL);
                } else {
                    socket_aborted = true;
                    if (sockfd >= 0) {
                        (void)shutdown(sockfd, SHUT_RDWR);
                    }
                }
            }
        }
        jetkvm_memory_policy_control_free(chunk);
    }
    if (io_locked) {
        xSemaphoreGive(s_audit_io_mutex);
    }

    if (!socket_aborted && sockfd >= 0) {
        struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
        (void)setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    }

    int64_t end_us = esp_timer_get_time();
    uint32_t dur_ms = end_us > job->start_us ?
                          (uint32_t)((end_us - job->start_us) / 1000LL) :
                          0U;
    webrtc_activity_record_t rec = {
        .now_ms = (uint64_t)(end_us / 1000LL),
        .unix_sec = (int64_t)time(NULL),
        .kind = "api",
        .actor_type = "agent",
        .outcome = outcome,
        .status = status,
        .dur_ms = dur_ms,
        .resp_bytes = resp_bytes,
        .token_id = job->identity.id,
        .token_name = job->identity.name,
        .client = job->identity.client,
        .role = jetkvm_api_role_name(job->identity.role),
        .source = job->through_tailscale ? "tailscale" : "lan",
        .peer = job->peer,
        .header_agent = job->h_agent,
        .header_model = job->h_model,
        .header_ua = job->h_ua,
        .tool = "audit_export",
        .target = "jsonl",
        .action = action,
        .is_input = false,
        .in_flight = false,
    };
    (void)webrtc_activity_record(&rec, NULL);
    (void)httpd_req_async_handler_complete(job->req);
    api_wake_audit_flusher(false);
    jetkvm_memory_policy_control_free(job);
    portENTER_CRITICAL(&s_lock);
    s_audit_export_running = false;
    portEXIT_CRITICAL(&s_lock);
    vTaskDeleteWithCaps(NULL);
}

static void copy_utf8_str(const char *src, char *dst, size_t cap)
{
    if (src == NULL || dst == NULL || cap == 0U) {
        return;
    }
    size_t n = strnlen(src, cap - 1U);
    if (src[n] != '\0' && ((unsigned char)src[n] & 0xC0U) == 0x80U) {
        while (n > 0U && ((unsigned char)src[n - 1U] & 0xC0U) == 0x80U) {
            --n;
        }
        if (n > 0U && (unsigned char)src[n - 1U] >= 0xC0U) {
            --n;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void copy_json_str(const cJSON *obj, const char *key, char *dst, size_t cap)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsString(item) || item->valuestring == NULL || cap == 0U) {
        return;
    }
    copy_utf8_str(item->valuestring, dst, cap);
}

static bool json_has_embedded_nul(const char *buf, size_t len)
{
    if (buf == NULL || len == 0U) {
        return false;
    }
    if (memchr(buf, '\0', len) != NULL) {
        return true;
    }
    bool in_str = false;
    bool esc = false;
    for (size_t i = 0U; i < len; ++i) {
        char c = buf[i];
        if (!in_str) {
            if (c == '"') {
                in_str = true;
                esc = false;
            }
            continue;
        }
        if (esc) {
            if (c == 'u' && i + 4U < len &&
                memcmp(buf + i + 1U, "0000", 4U) == 0) {
                return true;
            }
            esc = false;
            continue;
        }
        if (c == '\\') {
            esc = true;
        } else if (c == '"') {
            in_str = false;
        }
    }
    return false;
}

static uint32_t parse_hex_color_u32(const char *s, uint32_t fallback)
{
    if (s == NULL || s[0] == '\0') {
        return fallback;
    }
    if (s[0] == '#') {
        ++s;
    }
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 16);
    if (end == s) {
        return fallback;
    }
    return (uint32_t)(v & 0xFFFFFFUL);
}

static uint16_t clamp_tenths_u16(double v)
{
    if (!(v > 0.0)) {
        return 0U;
    }
    double t10 = v * 10.0 + 0.5;
    if (!(t10 < 65000.0)) {
        return 65000U;
    }
    return (uint16_t)t10;
}

static size_t json_array_count_bounded(const cJSON *arr, size_t max_items)
{
    if (!cJSON_IsArray(arr)) {
        return 0U;
    }
    size_t n = 0U;
    for (const cJSON *el = arr->child; el != NULL && n < max_items;
         el = el->next) {
        ++n;
    }
    return n;
}

static void fill_u16_positive_series(const cJSON *arr, uint16_t *dst,
                                     size_t count, uint16_t fallback)
{
    const cJSON *el = cJSON_IsArray(arr) ? arr->child : NULL;
    for (size_t i = 0U; i < count; ++i) {
        if (el != NULL) {
            dst[i] = (cJSON_IsNumber(el) && el->valueint > 0) ?
                         (uint16_t)(el->valueint > 65535 ? 65535 : el->valueint) :
                         fallback;
            el = el->next;
        } else {
            dst[i] = fallback;
        }
    }
}

static void fill_u8_clamped_series(const cJSON *arr, uint8_t *dst, size_t count,
                                   uint8_t fallback, int max_val)
{
    const cJSON *el = cJSON_IsArray(arr) ? arr->child : NULL;
    for (size_t i = 0U; i < count; ++i) {
        if (el != NULL) {
            if (cJSON_IsNumber(el)) {
                int v = el->valueint;
                if (v < 0) {
                    v = 0;
                } else if (v > max_val) {
                    v = max_val;
                }
                dst[i] = (uint8_t)v;
            } else {
                dst[i] = fallback;
            }
            el = el->next;
        } else {
            dst[i] = fallback;
        }
    }
}

static void fill_tenths_series(const cJSON *arr, uint16_t *dst, size_t count,
                               uint16_t fallback)
{
    const cJSON *el = cJSON_IsArray(arr) ? arr->child : NULL;
    for (size_t i = 0U; i < count; ++i) {
        if (el != NULL) {
            dst[i] = cJSON_IsNumber(el) ? clamp_tenths_u16(el->valuedouble) :
                                          fallback;
            el = el->next;
        } else {
            dst[i] = fallback;
        }
    }
}

static int json_top_level_activate_mode(const char *body, size_t len)
{
    if (body == NULL || len == 0U) {
        return -1;
    }
    int depth = 0;
    bool in_str = false;
    bool esc = false;
    size_t str_start = 0U;
    for (size_t i = 0U; i < len; ++i) {
        char c = body[i];
        if (in_str) {
            if (esc) {
                esc = false;
            } else if (c == '\\') {
                esc = true;
            } else if (c == '"') {
                in_str = false;
                if (depth == 1 && (i - str_start) == 8U &&
                    memcmp(body + str_start, "activate", 8U) == 0) {
                    size_t p = i + 1U;
                    while (p < len && (body[p] == ' ' || body[p] == '\t' ||
                                       body[p] == '\r' || body[p] == '\n')) {
                        ++p;
                    }
                    if (p < len && body[p] == ':') {
                        ++p;
                        while (p < len && (body[p] == ' ' || body[p] == '\t' ||
                                           body[p] == '\r' || body[p] == '\n')) {
                            ++p;
                        }
                        if (p + 5U <= len &&
                            memcmp(body + p, "false", 5U) == 0) {
                            char nx = (p + 5U < len) ? body[p + 5U] : ',';
                            if (nx == ',' || nx == '}' || nx == ' ' ||
                                nx == '\t' || nx == '\r' || nx == '\n') {
                                return 0;
                            }
                        } else if (p + 4U <= len &&
                                   memcmp(body + p, "true", 4U) == 0) {
                            char nx = (p + 4U < len) ? body[p + 4U] : ',';
                            if (nx == ',' || nx == '}' || nx == ' ' ||
                                nx == '\t' || nx == '\r' || nx == '\n') {
                                return 1;
                            }
                        }
                        return -1;
                    }
                }
            }
            continue;
        }
        if (c == '"') {
            in_str = true;
            str_start = i + 1U;
        } else if (c == '{' || c == '[') {
            ++depth;
        } else if (c == '}' || c == ']') {
            if (depth > 0) {
                --depth;
            }
        }
    }
    return -1;
}

static bool drain_request_body_bounded(httpd_req_t *req, int sockfd,
                                       int64_t timeout_us)
{
    struct timeval tv_orig = { .tv_sec = 5, .tv_usec = 0 };
    socklen_t opt_len = sizeof(tv_orig);
    bool had_orig =
        sockfd >= 0 &&
        getsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv_orig, &opt_len) == 0;
    if (sockfd >= 0) {
        struct timeval tv_short = {
            .tv_sec = (time_t)(timeout_us / 1000000LL),
            .tv_usec = (suseconds_t)(timeout_us % 1000000LL),
        };
        (void)setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv_short,
                         sizeof(tv_short));
    }
    int64_t deadline = esp_timer_get_time() + timeout_us;
    char discard[256];
    size_t received = 0U;
    while (received < req->content_len) {
        size_t chunk = req->content_len - received;
        if (chunk > sizeof(discard)) {
            chunk = sizeof(discard);
        }
        int ret = httpd_req_recv(req, discard, chunk);
        if (ret > 0) {
            received += (size_t)ret;
        }
        if ((ret <= 0 && ret != HTTPD_SOCK_ERR_TIMEOUT) ||
            (received < req->content_len && esp_timer_get_time() >= deadline)) {
            if (had_orig) {
                (void)setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv_orig,
                                 sizeof(tv_orig));
            }
            return false;
        }
    }
    if (had_orig) {
        (void)setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv_orig,
                         sizeof(tv_orig));
    }
    webrtc_activity_add_api_rx(received);
    return true;
}

static esp_err_t send_display_card_deferred(httpd_req_t *req, bool kvm_busy)
{
    uint8_t cur_layout = jetkvm_screen_get_mac_face_layout();
    const char *active_name = jetkvm_mac_face_name(cur_layout);
    char body[192];
    int len = 0;
    if (cur_layout != JETKVM_MAC_FACE_NONE && active_name != NULL &&
        active_name[0] != '\0') {
        len = snprintf(body, sizeof(body),
                       "{\"ok\":true,\"deferred\":true,\"kvmBusy\":%s,"
                       "\"retryAfterMs\":5000,\"view\":\"mac_face\","
                       "\"layout\":\"%s\"}",
                       kvm_busy ? "true" : "false", active_name);
    } else {
        len = snprintf(body, sizeof(body),
                       "{\"ok\":true,\"deferred\":true,\"kvmBusy\":%s,"
                       "\"retryAfterMs\":5000,\"view\":\"desk_hub\"}",
                       kvm_busy ? "true" : "false");
    }
    if (len < 0 || (size_t)len >= sizeof(body)) {
        len = (int)strlen(body);
    }
    api_set_json_headers(req, 200);
    if (kvm_busy) {
        (void)httpd_resp_set_hdr(req, "X-KVM-Busy", "1");
    } else {
        (void)httpd_resp_set_hdr(req, "X-Display-Throttled", "viewer");
    }
    (void)httpd_resp_set_hdr(req, "Connection", "close");
    (void)httpd_resp_send(req, body, (ssize_t)len);
    webrtc_activity_add_api_tx((size_t)len);
    return ESP_FAIL;
}

static void parse_bambu_telemetry(const cJSON *src, jetkvm_bambu_telemetry_t *b,
                                  uint16_t *present_out)
{
    uint16_t mask = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        b->spools[i].empty = true;
        b->spools[i].has_level = false;
    }
    const cJSON *it;
    it = cJSON_GetObjectItemCaseSensitive(src, "held");
    if (cJSON_IsBool(it)) {
        b->held = cJSON_IsTrue(it);
        mask |= JETKVM_TELEM_BAMBU_STATE;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "done");
    if (cJSON_IsBool(it)) {
        b->done = cJSON_IsTrue(it);
        mask |= JETKVM_TELEM_BAMBU_STATE;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "idle");
    if (cJSON_IsBool(it)) {
        b->idle = cJSON_IsTrue(it);
        mask |= JETKVM_TELEM_BAMBU_STATE;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "pct");
    if (cJSON_IsNumber(it)) {
        int v = it->valueint;
        b->pct = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
        mask |= JETKVM_TELEM_BAMBU_STATE;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "layer");
    if (cJSON_IsNumber(it)) {
        if (it->valueint > 0) {
            b->layer = (uint16_t)(it->valueint > 65000 ? 65000 : it->valueint);
        }
        mask |= JETKVM_TELEM_BAMBU_STATE;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "total");
    if (cJSON_IsNumber(it)) {
        if (it->valueint > 0) {
            b->total_layers = (uint16_t)(it->valueint > 65000 ? 65000 : it->valueint);
        }
        mask |= JETKVM_TELEM_BAMBU_STATE;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "z");
    if (cJSON_IsNumber(it)) {
        b->z_tenths = clamp_tenths_u16(it->valuedouble);
        mask |= JETKVM_TELEM_BAMBU_STATE;
    }
    bool have_nozzle = false;
    it = cJSON_GetObjectItemCaseSensitive(src, "nozzle");
    if (cJSON_IsNumber(it)) {
        have_nozzle = true;
        mask |= JETKVM_TELEM_BAMBU_TEMPS;
        if (it->valueint > 0) {
            b->nozzle_c = (uint16_t)(it->valueint > 500 ? 500 : it->valueint);
        }
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "right");
    if (cJSON_IsNumber(it)) {
        mask |= JETKVM_TELEM_BAMBU_TEMPS;
        if (it->valueint > 0) {
            b->right_c = (uint16_t)(it->valueint > 500 ? 500 : it->valueint);
        }
    } else if (have_nozzle) {
        b->right_c = b->nozzle_c;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "bed");
    if (cJSON_IsNumber(it)) {
        mask |= JETKVM_TELEM_BAMBU_TEMPS;
        if (it->valueint > 0) {
            b->bed_c = (uint16_t)(it->valueint > 250 ? 250 : it->valueint);
        }
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "chamber");
    if (cJSON_IsNumber(it)) {
        mask |= JETKVM_TELEM_BAMBU_TEMPS;
        if (it->valueint > 0) {
            b->chamber_c = (uint16_t)(it->valueint > 150 ? 150 : it->valueint);
        }
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "active_spool");
    b->active_spool = (cJSON_IsNumber(it) && it->valueint >= 0 && it->valueint < 4)
        ? (int8_t)it->valueint : -1;
    it = cJSON_GetObjectItemCaseSensitive(src, "humidity");
    b->humidity = (cJSON_IsNumber(it) && it->valueint >= 0 && it->valueint <= 100)
        ? (int8_t)it->valueint : -1;

    copy_json_str(src, "job", b->job, sizeof(b->job));
    copy_json_str(src, "phase", b->phase, sizeof(b->phase));
    copy_json_str(src, "eta", b->eta, sizeof(b->eta));
    copy_json_str(src, "time", b->time_str, sizeof(b->time_str));
    copy_json_str(src, "elapsed", b->elapsed, sizeof(b->elapsed));
    copy_json_str(src, "material", b->material, sizeof(b->material));
    copy_json_str(src, "source", b->source, sizeof(b->source));
    if (b->job[0] != '\0' || b->phase[0] != '\0' || b->eta[0] != '\0' ||
        b->time_str[0] != '\0' || b->elapsed[0] != '\0') {
        mask |= JETKVM_TELEM_BAMBU_STATE;
    }

    const cJSON *spools = cJSON_GetObjectItemCaseSensitive(src, "spools");
    if (cJSON_IsArray(spools)) {
        size_t i = 0U;
        for (const cJSON *sp = spools->child; sp != NULL && i < 4U;
             sp = sp->next, ++i) {
            if (!cJSON_IsObject(sp)) continue;
            mask |= JETKVM_TELEM_BAMBU_SPOOLS;
            copy_json_str(sp, "slot", b->spools[i].slot, sizeof(b->spools[i].slot));
            copy_json_str(sp, "material", b->spools[i].material, sizeof(b->spools[i].material));
            const cJSON *col = cJSON_GetObjectItemCaseSensitive(sp, "color");
            b->spools[i].color_hex = (cJSON_IsString(col) && col->valuestring != NULL)
                ? parse_hex_color_u32(col->valuestring, 0x38bdf8U) : 0x38bdf8U;
            const cJSON *lvl = cJSON_GetObjectItemCaseSensitive(sp, "level");
            if (cJSON_IsNumber(lvl)) {
                int lv = lvl->valueint;
                b->spools[i].level = (uint8_t)(lv < 0 ? 0 : (lv > 100 ? 100 : lv));
            }
            const cJSON *emp = cJSON_GetObjectItemCaseSensitive(sp, "empty");
            b->spools[i].empty = cJSON_IsBool(emp) && cJSON_IsTrue(emp);
            const cJSON *hl = cJSON_GetObjectItemCaseSensitive(sp, "has_level");
            b->spools[i].has_level = cJSON_IsBool(hl) ? cJSON_IsTrue(hl) : cJSON_IsNumber(lvl);
        }
    }

    const cJSON *h_hot = cJSON_GetObjectItemCaseSensitive(src, "hot");
    const cJSON *h_aux = cJSON_GetObjectItemCaseSensitive(src, "aux");
    const cJSON *h_plate = cJSON_GetObjectItemCaseSensitive(src, "plate");
    const cJSON *h_air = cJSON_GetObjectItemCaseSensitive(src, "air");
    size_t n = json_array_count_bounded(h_hot, JETKVM_MAC_HIST_LEN);
    if (n > 0U) {
        mask |= JETKVM_TELEM_BAMBU_TEMPS;
    }
    b->hist_count = (uint8_t)n;
    fill_u16_positive_series(h_hot, b->hist_hot, n, b->nozzle_c);
    fill_u16_positive_series(h_aux, b->hist_aux, n, b->right_c);
    fill_u16_positive_series(h_plate, b->hist_plate, n, b->bed_c);
    fill_u16_positive_series(h_air, b->hist_air, n, b->chamber_c);

    if (b->idle && !b->held && !b->done) {
        b->pct = 0U;
        b->layer = 0U;
        b->total_layers = 0U;
        b->z_tenths = 0U;
        b->time_str[0] = '\0';
        if (strstr(b->eta, "left") != NULL) {
            b->eta[0] = '\0';
        }
    }
    if (present_out != NULL) {
        *present_out |= mask;
    }
}

static void parse_unraid_telemetry(const cJSON *src, jetkvm_unraid_telemetry_t *u,
                                   uint16_t *present_out)
{
    uint16_t mask = 0U;
    const cJSON *it;
    it = cJSON_GetObjectItemCaseSensitive(src, "problem");
    if (cJSON_IsBool(it)) {
        u->problem = cJSON_IsTrue(it);
        mask |= JETKVM_TELEM_UNRAID_DOCKER;
    }
    copy_json_str(src, "host", u->host, sizeof(u->host));
    copy_json_str(src, "problem_label", u->problem_label, sizeof(u->problem_label));
    it = cJSON_GetObjectItemCaseSensitive(src, "cpu");
    if (cJSON_IsNumber(it)) {
        int v = it->valueint;
        u->cpu = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
        mask |= JETKVM_TELEM_UNRAID_HOST;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "ram");
    if (cJSON_IsNumber(it)) {
        int v = it->valueint;
        u->ram = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
        mask |= JETKVM_TELEM_UNRAID_HOST;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "capacity");
    if (cJSON_IsNumber(it)) {
        int v = it->valueint;
        u->capacity = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
        mask |= JETKVM_TELEM_UNRAID_ARRAY;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "used_tb");
    if (cJSON_IsNumber(it)) {
        u->used_tb_tenths = clamp_tenths_u16(it->valuedouble);
        mask |= JETKVM_TELEM_UNRAID_ARRAY;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "total_tb");
    if (cJSON_IsNumber(it)) {
        u->total_tb_tenths = clamp_tenths_u16(it->valuedouble);
        mask |= JETKVM_TELEM_UNRAID_ARRAY;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "running");
    if (cJSON_IsNumber(it) && it->valueint >= 0) {
        u->running = (uint16_t)(it->valueint > 9999 ? 9999 : it->valueint);
        mask |= JETKVM_TELEM_UNRAID_DOCKER;
    }
    it = cJSON_GetObjectItemCaseSensitive(src, "total");
    if (cJSON_IsNumber(it) && it->valueint >= 0) {
        u->total_containers = (uint16_t)(it->valueint > 9999 ? 9999 : it->valueint);
        mask |= JETKVM_TELEM_UNRAID_DOCKER;
    }

    const cJSON *disks = cJSON_GetObjectItemCaseSensitive(src, "disks");
    if (cJSON_IsArray(disks)) {
        size_t i = 0U;
        for (const cJSON *dk = disks->child; dk != NULL && i < 4U;
             dk = dk->next, ++i) {
            if (!cJSON_IsObject(dk)) continue;
            copy_json_str(dk, "label", u->disks[i].label, sizeof(u->disks[i].label));
            const cJSON *p = cJSON_GetObjectItemCaseSensitive(dk, "pct");
            if (cJSON_IsNumber(p)) {
                int pv = p->valueint;
                u->disks[i].pct = (uint8_t)(pv < 0 ? 0 : (pv > 100 ? 100 : pv));
            }
            const cJSON *fl = cJSON_GetObjectItemCaseSensitive(dk, "fault");
            u->disks[i].fault = cJSON_IsBool(fl) && cJSON_IsTrue(fl);
        }
        u->disk_count = (uint8_t)i;
        if (i > 0U) {
            mask |= JETKVM_TELEM_UNRAID_ARRAY;
        }
    }

    const cJSON *cells = cJSON_GetObjectItemCaseSensitive(src, "cells");
    size_t cell_n = json_array_count_bounded(cells, 16U);
    if (cell_n > 0U) {
        mask |= JETKVM_TELEM_UNRAID_DOCKER;
    }
    fill_u8_clamped_series(cells, u->cells, cell_n, 0U, 2);

    const cJSON *wlan = cJSON_GetObjectItemCaseSensitive(src, "wlan");
    const cJSON *lan = cJSON_GetObjectItemCaseSensitive(src, "lan");
    const cJSON *net_src = NULL;
    if (cJSON_IsObject(wlan)) {
        u->wlan_present = true;
        u->net_present = true;
        mask |= JETKVM_TELEM_UNRAID_NET;
        net_src = wlan;
        const cJSON *cl = cJSON_GetObjectItemCaseSensitive(wlan, "clients");
        if (cJSON_IsNumber(cl) && cl->valueint > 0) {
            u->wlan_clients = (uint16_t)(cl->valueint > 9999 ? 9999 : cl->valueint);
        }
        const cJSON *bands = cJSON_GetObjectItemCaseSensitive(wlan, "bands");
        if (cJSON_IsArray(bands)) {
            size_t i = 0U;
            for (const cJSON *bi = bands->child; bi != NULL && i < 3U;
                 bi = bi->next, ++i) {
                if (cJSON_IsNumber(bi) && bi->valueint > 0) {
                    u->wlan_bands[i] =
                        (uint16_t)(bi->valueint > 9999 ? 9999 : bi->valueint);
                }
            }
        }
    } else if (cJSON_IsObject(lan)) {
        u->net_present = true;
        mask |= JETKVM_TELEM_UNRAID_NET;
        net_src = lan;
        copy_json_str(lan, "iface", u->net_label, sizeof(u->net_label));
    }

    const cJSON *rx_arr = NULL;
    const cJSON *tx_arr = NULL;
    if (net_src != NULL) {
        const cJSON *dn = cJSON_GetObjectItemCaseSensitive(net_src, "down");
        if (cJSON_IsNumber(dn)) {
            u->down_mbps_tenths = clamp_tenths_u16(dn->valuedouble);
        }
        const cJSON *up = cJSON_GetObjectItemCaseSensitive(net_src, "up");
        if (cJSON_IsNumber(up)) {
            u->up_mbps_tenths = clamp_tenths_u16(up->valuedouble);
        }
        const cJSON *bd = cJSON_GetObjectItemCaseSensitive(net_src, "bound");
        if (cJSON_IsNumber(bd) && bd->valueint > 0) {
            u->net_bound_mbps = (uint16_t)(bd->valueint > 65000 ? 65000 : bd->valueint);
        }
        rx_arr = cJSON_GetObjectItemCaseSensitive(net_src, "rx");
        tx_arr = cJSON_GetObjectItemCaseSensitive(net_src, "tx");
    }

    const cJSON *hist = cJSON_GetObjectItemCaseSensitive(src, "history");
    const cJSON *hc = cJSON_IsObject(hist) ? cJSON_GetObjectItemCaseSensitive(hist, "cpu") : NULL;
    const cJSON *hr = cJSON_IsObject(hist) ? cJSON_GetObjectItemCaseSensitive(hist, "ram") : NULL;
    size_t n = cJSON_IsArray(hc) ?
                   json_array_count_bounded(hc, JETKVM_MAC_HIST_LEN) :
                   json_array_count_bounded(rx_arr, JETKVM_MAC_HIST_LEN);
    u->hist_count = (uint8_t)n;
    fill_u8_clamped_series(hc, u->hist_cpu, n, u->cpu, 100);
    fill_u8_clamped_series(hr, u->hist_ram, n, u->ram, 100);
    fill_tenths_series(rx_arr, u->hist_rx_tenths, n, u->down_mbps_tenths);
    fill_tenths_series(tx_arr, u->hist_tx_tenths, n, u->up_mbps_tenths);
    if (present_out != NULL) {
        *present_out |= mask;
    }
}

typedef struct {
    union {
        jetkvm_screen_mac_telemetry_t mt;
        jetkvm_screen_desk_card_t card;
    } u;
    char h_agent[49];
    char h_model[49];
    char h_ua[65];
    char peer[48];
    char body[];
} display_card_work_t;

static void copy_opt_hdr_fast(httpd_req_t *req, const char *name, char *dst,
                              size_t dst_cap)
{
    if (dst == NULL || dst_cap == 0U || dst[0] != '\0') {
        return;
    }
    char tmp[128];
    size_t len = httpd_req_get_hdr_value_len(req, name);
    if (len == 0U || len >= sizeof(tmp)) {
        return;
    }
    if (httpd_req_get_hdr_value_str(req, name, tmp, sizeof(tmp)) == ESP_OK) {
        size_t n = strnlen(tmp, dst_cap - 1U);
        memcpy(dst, tmp, n);
        dst[n] = '\0';
    }
}

static void peer_ip_fast(int sockfd, char *dst, size_t dst_cap)
{
    if (dst == NULL || dst_cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (sockfd < 0) {
        return;
    }
    struct sockaddr_storage addr;
    socklen_t addr_len = sizeof(addr);
    if (getpeername(sockfd, (struct sockaddr *)&addr, &addr_len) != 0) {
        return;
    }
    char raw[INET6_ADDRSTRLEN] = { 0 };
    if (addr.ss_family == AF_INET) {
        const struct sockaddr_in *in = (const struct sockaddr_in *)&addr;
        (void)inet_ntop(AF_INET, &in->sin_addr, raw, sizeof(raw));
    } else if (addr.ss_family == AF_INET6) {
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)&addr;
        (void)inet_ntop(AF_INET6, &in6->sin6_addr, raw, sizeof(raw));
    }
    const char *src = strncasecmp(raw, "::ffff:", 7) == 0 ? raw + 7 : raw;
    size_t n = strlen(src);
    if (n >= dst_cap) {
        n = dst_cap - 1U;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void maybe_record_display_card_audit(
    const jetkvm_api_identity_t *identity, bool through_tailscale,
    const display_card_work_t *work, uint32_t req_bytes, uint32_t resp_bytes,
    uint32_t dur_ms, const char *dedup_target, const char *action)
{
    int64_t now_ms = esp_timer_get_time() / 1000LL;
    char key[64];
    (void)snprintf(key, sizeof(key), "%.16s:%.40s", identity->id,
                   dedup_target != NULL ? dedup_target : "");
    bool skip = false;
    portENTER_CRITICAL(&s_lock);
    size_t oldest_i = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        if (s_display_audit_dedup[i].ms != 0 &&
            strcmp(s_display_audit_dedup[i].key, key) == 0) {
            if (now_ms >= s_display_audit_dedup[i].ms &&
                (now_ms - s_display_audit_dedup[i].ms) < 10000LL) {
                skip = true;
            } else {
                s_display_audit_dedup[i].ms = now_ms > 0 ? now_ms : 1;
            }
            oldest_i = 4U;
            break;
        }
        if (s_display_audit_dedup[i].ms < s_display_audit_dedup[oldest_i].ms) {
            oldest_i = i;
        }
    }
    if (!skip && oldest_i < 4U) {
        s_display_audit_dedup[oldest_i].ms = now_ms > 0 ? now_ms : 1;
        memcpy(s_display_audit_dedup[oldest_i].key, key,
               sizeof(s_display_audit_dedup[oldest_i].key));
    }
    portEXIT_CRITICAL(&s_lock);
    if (skip) {
        return;
    }
    webrtc_activity_record_t rec = {
        .now_ms = (uint64_t)now_ms,
        .unix_sec = (int64_t)time(NULL),
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .dur_ms = dur_ms,
        .req_bytes = req_bytes,
        .resp_bytes = resp_bytes,
        .token_id = identity->id,
        .token_name = identity->name,
        .client = identity->client,
        .role = jetkvm_api_role_name(identity->role),
        .source = through_tailscale ? "tailscale" : "lan",
        .peer = work->peer,
        .header_agent = work->h_agent,
        .header_model = work->h_model,
        .header_ua = work->h_ua,
        .tool = "display_card",
        .target = "screen",
        .action = action,
        .is_input = false,
        .in_flight = false,
    };
    (void)webrtc_activity_record(&rec, NULL);
    api_wake_audit_flusher(false);
}

static void parse_network_telemetry(const cJSON *src, jetkvm_network_telemetry_t *net,
                                    uint16_t *present_mask)
{
    const cJSON *on_it = cJSON_GetObjectItemCaseSensitive(src, "online");
    if (cJSON_IsBool(on_it)) {
        net->online = cJSON_IsTrue(on_it);
        *present_mask |= JETKVM_TELEM_NET_LINK;
    } else {
        net->online = true;
    }
    const cJSON *wan_it = cJSON_GetObjectItemCaseSensitive(src, "wan_up");
    net->wan_up = cJSON_IsBool(wan_it) ? cJSON_IsTrue(wan_it) : net->online;
    const cJSON *deg_it = cJSON_GetObjectItemCaseSensitive(src, "degraded");
    net->degraded = cJSON_IsBool(deg_it) && cJSON_IsTrue(deg_it);
    const cJSON *hp = cJSON_GetObjectItemCaseSensitive(src, "health_pct");
    if (cJSON_IsNumber(hp)) {
        net->health_pct = (uint8_t)(hp->valueint < 0 ? 0 : (hp->valueint > 100 ? 100 : hp->valueint));
        *present_mask |= JETKVM_TELEM_NET_LINK;
    }
    const cJSON *dn = cJSON_GetObjectItemCaseSensitive(src, "down_mbps");
    if (cJSON_IsNumber(dn)) {
        net->down_mbps_tenths = clamp_tenths_u16(dn->valuedouble);
        *present_mask |= JETKVM_TELEM_NET_TRAFFIC;
    }
    const cJSON *up = cJSON_GetObjectItemCaseSensitive(src, "up_mbps");
    if (cJSON_IsNumber(up)) {
        net->up_mbps_tenths = clamp_tenths_u16(up->valuedouble);
        *present_mask |= JETKVM_TELEM_NET_TRAFFIC;
    }
    const cJSON *lat = cJSON_GetObjectItemCaseSensitive(src, "latency_ms");
    if (cJSON_IsNumber(lat)) {
        net->latency_tenths = clamp_tenths_u16(lat->valuedouble);
        *present_mask |= JETKVM_TELEM_NET_LINK;
    }
    const cJSON *loss = cJSON_GetObjectItemCaseSensitive(src, "packet_loss_pct");
    if (cJSON_IsNumber(loss) && loss->valuedouble >= 0.0) {
        double v = loss->valuedouble * 100.0;
        net->loss_hundredths = (uint16_t)(v > 10000.0 ? 10000U : (unsigned)(v + 0.5));
    }
    const cJSON *ct = cJSON_GetObjectItemCaseSensitive(src, "clients_total");
    if (cJSON_IsNumber(ct) && ct->valueint >= 0) {
        net->clients_total = (uint16_t)(ct->valueint > 9999 ? 9999 : ct->valueint);
        *present_mask |= JETKVM_TELEM_NET_WIFI;
    }
    const cJSON *c2 = cJSON_GetObjectItemCaseSensitive(src, "clients_2g");
    if (cJSON_IsNumber(c2) && c2->valueint >= 0) net->clients_2g = (uint16_t)(c2->valueint > 9999 ? 9999 : c2->valueint);
    const cJSON *c5 = cJSON_GetObjectItemCaseSensitive(src, "clients_5g");
    if (cJSON_IsNumber(c5) && c5->valueint >= 0) net->clients_5g = (uint16_t)(c5->valueint > 9999 ? 9999 : c5->valueint);
    const cJSON *c6 = cJSON_GetObjectItemCaseSensitive(src, "clients_6g");
    if (cJSON_IsNumber(c6) && c6->valueint >= 0) net->clients_6g = (uint16_t)(c6->valueint > 9999 ? 9999 : c6->valueint);
    const cJSON *apo = cJSON_GetObjectItemCaseSensitive(src, "aps_online");
    if (cJSON_IsNumber(apo) && apo->valueint >= 0) net->aps_online = (uint8_t)(apo->valueint > 255 ? 255 : apo->valueint);
    const cJSON *apt = cJSON_GetObjectItemCaseSensitive(src, "aps_total");
    if (cJSON_IsNumber(apt) && apt->valueint >= 0) net->aps_total = (uint8_t)(apt->valueint > 255 ? 255 : apt->valueint);
    copy_json_str(src, "gateway", net->gateway, sizeof(net->gateway));
    copy_json_str(src, "isp", net->isp, sizeof(net->isp));

    const cJSON *hist = cJSON_GetObjectItemCaseSensitive(src, "history");
    if (cJSON_IsObject(hist)) {
        const cJSON *hd = cJSON_GetObjectItemCaseSensitive(hist, "down");
        const cJSON *hu = cJSON_GetObjectItemCaseSensitive(hist, "up");
        const cJSON *hl = cJSON_GetObjectItemCaseSensitive(hist, "latency");
        size_t n = json_array_count_bounded(hd, JETKVM_MAC_HIST_LEN);
        net->hist_count = (uint8_t)n;
        fill_tenths_series(hd, net->hist_down_tenths, n, 0U);
        fill_tenths_series(hu, net->hist_up_tenths, n, 0U);
        fill_tenths_series(hl, net->hist_latency_tenths, n, 0U);
    }
}

static void format_deck_families_json(uint8_t fmask, char *buf, size_t cap)
{
    size_t pos = 0U;
    if (cap < 4U) {
        if (cap > 0U) buf[0] = '\0';
        return;
    }
    buf[pos++] = '[';
    const struct { uint8_t bit; const char *name; } entries[4] = {
        { JETKVM_DECK_FAMILY_BIT_UNRAID, "\"unraid\"" },
        { JETKVM_DECK_FAMILY_BIT_MAC, "\"mac\"" },
        { JETKVM_DECK_FAMILY_BIT_BAMBU, "\"bambu\"" },
        { JETKVM_DECK_FAMILY_BIT_NETWORK, "\"network\"" },
    };
    bool first = true;
    for (size_t i = 0U; i < 4U; ++i) {
        if ((fmask & entries[i].bit) == 0U) {
            continue;
        }
        size_t n = strlen(entries[i].name);
        if (pos + n + 3U >= cap) {
            break;
        }
        if (!first) {
            buf[pos++] = ',';
        }
        memcpy(buf + pos, entries[i].name, n);
        pos += n;
        first = false;
    }
    buf[pos++] = ']';
    buf[pos] = '\0';
}

static void populate_mac_telemetry_from_json(const cJSON *root,
                                             uint8_t mac_layout,
                                             bool default_activate,
                                             bool req_force_activate,
                                             bool req_auto_switch,
                                             jetkvm_screen_mac_telemetry_t *mt)
{
    const cJSON *src = cJSON_GetObjectItemCaseSensitive(root, "telemetry");
    if (!cJSON_IsObject(src)) {
        src = root;
    }
    mt->layout = mac_layout;
    mt->present_mask = JETKVM_TELEM_PRESENCE_TRACKED;
    const cJSON *miss = cJSON_GetObjectItemCaseSensitive(src, "missing");
    mt->missing = cJSON_IsBool(miss) && cJSON_IsTrue(miss);
    const cJSON *tag_it = cJSON_GetObjectItemCaseSensitive(root, "tag");
    mt->use_local_mcp =
        !(cJSON_IsString(tag_it) && tag_it->valuestring != NULL &&
          strcmp(tag_it->valuestring, "SIM") == 0);
    const cJSON *ttl_it = cJSON_GetObjectItemCaseSensitive(root, "ttl_sec");
    mt->ttl_sec = (cJSON_IsNumber(ttl_it) && ttl_it->valueint >= 5 &&
                   ttl_it->valueint <= 3600) ?
                      (uint16_t)ttl_it->valueint :
                      30U;
    const cJSON *age_it = cJSON_GetObjectItemCaseSensitive(root, "age_sec");
    if (!cJSON_IsNumber(age_it) && src != root) {
        age_it = cJSON_GetObjectItemCaseSensitive(src, "age_sec");
    }
    if (cJSON_IsNumber(age_it) && age_it->valueint >= 0) {
        mt->age_sec = age_it->valueint > 604800 ? 604800U :
                                                  (uint32_t)age_it->valueint;
    }
    const cJSON *act_it = cJSON_GetObjectItemCaseSensitive(root, "activate");
    mt->activate = default_activate ?
                       (cJSON_IsBool(act_it) ? cJSON_IsTrue(act_it) : true) :
                       false;
    mt->force_activate = mt->activate && req_force_activate;
    mt->auto_switch = mt->activate && req_auto_switch;
    const cJSON *stale_it = cJSON_GetObjectItemCaseSensitive(src, "stale");
    if (stale_it == NULL && src != root) {
        stale_it = cJSON_GetObjectItemCaseSensitive(root, "stale");
    }
    if (!mt->use_local_mcp) {
        const cJSON *hdmi_it = cJSON_GetObjectItemCaseSensitive(src, "hdmi");
        const cJSON *usb_it = cJSON_GetObjectItemCaseSensitive(src, "usb");
        const cJSON *sess_it =
            cJSON_GetObjectItemCaseSensitive(src, "sessions");
        if (hdmi_it != NULL || usb_it != NULL || sess_it != NULL ||
            stale_it != NULL) {
            mt->port_status_set = true;
            mt->hdmi_state =
                cJSON_IsBool(hdmi_it) ? (cJSON_IsTrue(hdmi_it) ? 1 : 0) : -1;
            mt->usb_state =
                cJSON_IsBool(usb_it) ? (cJSON_IsTrue(usb_it) ? 1 : 0) : -1;
            if (cJSON_IsNumber(sess_it) && sess_it->valueint >= 0) {
                int sv = sess_it->valueint;
                mt->sessions = (int16_t)(sv > 99 ? 99 : sv);
            } else {
                mt->sessions = -1;
            }
            if (cJSON_IsString(stale_it) && stale_it->valuestring != NULL &&
                strcmp(stale_it->valuestring, "offline") == 0) {
                mt->link_issue = JETKVM_LINK_ISSUE_OFFLINE;
            } else if ((cJSON_IsBool(stale_it) && cJSON_IsTrue(stale_it)) ||
                       (cJSON_IsString(stale_it) &&
                        stale_it->valuestring != NULL &&
                        strcmp(stale_it->valuestring, "stale") == 0)) {
                mt->link_issue = JETKVM_LINK_ISSUE_STALE;
            } else {
                mt->link_issue = JETKVM_LINK_ISSUE_NONE;
            }
        }
    } else if (stale_it != NULL) {
        if (cJSON_IsString(stale_it) && stale_it->valuestring != NULL &&
            strcmp(stale_it->valuestring, "offline") == 0) {
            mt->link_issue = JETKVM_LINK_ISSUE_OFFLINE;
            mt->missing = true;
        } else if ((cJSON_IsBool(stale_it) && cJSON_IsTrue(stale_it)) ||
                   (cJSON_IsString(stale_it) &&
                    stale_it->valuestring != NULL &&
                    strcmp(stale_it->valuestring, "stale") == 0)) {
            mt->link_issue = JETKVM_LINK_ISSUE_STALE;
            mt->missing = true;
        }
    }
    if (jetkvm_is_bambu_face(mac_layout)) {
        parse_bambu_telemetry(src, &mt->bambu, &mt->present_mask);
    } else if (jetkvm_is_unraid_face(mac_layout)) {
        parse_unraid_telemetry(src, &mt->unraid, &mt->present_mask);
    } else if (jetkvm_is_network_face(mac_layout)) {
        parse_network_telemetry(src, &mt->net, &mt->present_mask);
    } else {
        const cJSON *cpu_it = cJSON_GetObjectItemCaseSensitive(src, "cpu");
        if (cJSON_IsNumber(cpu_it)) {
            int v = cpu_it->valueint;
            mt->cpu = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
            mt->present_mask |= JETKVM_TELEM_MAC_CPU;
        }
        const cJSON *ram_it = cJSON_GetObjectItemCaseSensitive(src, "ram");
        if (cJSON_IsNumber(ram_it)) {
            int v = ram_it->valueint;
            mt->ram = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
            mt->present_mask |= JETKVM_TELEM_MAC_RAM;
        }
        const cJSON *dn_it = cJSON_GetObjectItemCaseSensitive(src, "down");
        if (cJSON_IsNumber(dn_it)) {
            mt->present_mask |= JETKVM_TELEM_MAC_NET;
            if (dn_it->valuedouble > 0.0) {
                mt->down_tenths = clamp_tenths_u16(dn_it->valuedouble);
            }
        }
        const cJSON *up_it = cJSON_GetObjectItemCaseSensitive(src, "up");
        if (cJSON_IsNumber(up_it)) {
            mt->present_mask |= JETKVM_TELEM_MAC_NET;
            if (up_it->valuedouble > 0.0) {
                mt->up_tenths = clamp_tenths_u16(up_it->valuedouble);
            }
        }
        const cJSON *ag_it = cJSON_GetObjectItemCaseSensitive(src, "agents");
        if (cJSON_IsNumber(ag_it)) {
            mt->present_mask |= JETKVM_TELEM_MAC_MCP;
            if (ag_it->valueint > 0) {
                mt->agents =
                    (uint8_t)(ag_it->valueint > 99 ? 99 : ag_it->valueint);
            }
        }
        const cJSON *ca_it = cJSON_GetObjectItemCaseSensitive(src, "calls");
        if (cJSON_IsNumber(ca_it)) {
            mt->present_mask |= JETKVM_TELEM_MAC_MCP;
            if (ca_it->valueint > 0) {
                mt->calls =
                    (uint16_t)(ca_it->valueint > 9999 ? 9999 : ca_it->valueint);
            }
        }
        const cJSON *hist = cJSON_GetObjectItemCaseSensitive(src, "history");
        if (cJSON_IsObject(hist)) {
            const cJSON *hc = cJSON_GetObjectItemCaseSensitive(hist, "cpu");
            const cJSON *hr = cJSON_GetObjectItemCaseSensitive(hist, "ram");
            const cJSON *hd = cJSON_GetObjectItemCaseSensitive(hist, "down");
            const cJSON *hu = cJSON_GetObjectItemCaseSensitive(hist, "up");
            const cJSON *ha = cJSON_GetObjectItemCaseSensitive(hist, "agents");
            const cJSON *hl = cJSON_GetObjectItemCaseSensitive(hist, "calls");
            size_t n = json_array_count_bounded(hc, JETKVM_MAC_HIST_LEN);
            if (n > 0U) {
                mt->present_mask |= JETKVM_TELEM_MAC_CPU;
            }
            if (json_array_count_bounded(hr, JETKVM_MAC_HIST_LEN) > 0U) {
                mt->present_mask |= JETKVM_TELEM_MAC_RAM;
            }
            mt->hist_count = (uint8_t)n;
            fill_u8_clamped_series(hc, mt->hist_cpu, n, mt->cpu, 100);
            fill_u8_clamped_series(hr, mt->hist_ram, n, mt->ram, 100);
            fill_tenths_series(hd, mt->hist_down_tenths, n, 0U);
            fill_tenths_series(hu, mt->hist_up_tenths, n, 0U);
            fill_u8_clamped_series(ha, mt->hist_agents, n, mt->agents, 99);
            fill_u8_clamped_series(hl, mt->hist_calls, n, 0U, 255);
        }
    }
    if ((mt->present_mask & ~JETKVM_TELEM_PRESENCE_TRACKED) == 0U) {
        mt->missing = true;
    }
}

static void populate_desk_card_from_json(const cJSON *root,
                                         bool default_activate,
                                         bool req_force_activate,
                                         bool req_auto_switch,
                                         jetkvm_screen_desk_card_t *card)
{
    copy_json_str(root, "title", card->title, sizeof(card->title));
    copy_json_str(root, "tag", card->tag, sizeof(card->tag));
    copy_json_str(root, "value", card->value, sizeof(card->value));

    const cJSON *tone = cJSON_GetObjectItemCaseSensitive(root, "tone");
    if (cJSON_IsNumber(tone) && tone->valueint >= 1 && tone->valueint <= 5) {
        card->tone = (uint8_t)tone->valueint;
    } else {
        card->tone = 2U;
    }

    const cJSON *ttl = cJSON_GetObjectItemCaseSensitive(root, "ttl_sec");
    if (cJSON_IsNumber(ttl) && ttl->valueint >= 5 && ttl->valueint <= 3600) {
        card->ttl_sec = (uint16_t)ttl->valueint;
    } else {
        card->ttl_sec = 30U;
    }

    const cJSON *age = cJSON_GetObjectItemCaseSensitive(root, "age_sec");
    if (cJSON_IsNumber(age) && age->valueint >= 0 && age->valueint <= 604800) {
        card->age_sec = (uint32_t)age->valueint;
    }

    const cJSON *activate_it =
        cJSON_GetObjectItemCaseSensitive(root, "activate");
    card->activate =
        default_activate ?
            (cJSON_IsBool(activate_it) ? cJSON_IsTrue(activate_it) : true) :
            false;
    card->force_activate = card->activate && req_force_activate;
    card->auto_switch = card->activate && req_auto_switch;

    const cJSON *bars = cJSON_GetObjectItemCaseSensitive(root, "bars");
    if (cJSON_IsArray(bars)) {
        size_t n = json_array_count_bounded(bars, JETKVM_DESK_CARD_BARS_MAX);
        fill_u8_clamped_series(bars, card->bars, n, 0U, 100);
        card->bar_count = (uint8_t)n;
    }

    const cJSON *rows = cJSON_GetObjectItemCaseSensitive(root, "rows");
    if (cJSON_IsArray(rows)) {
        uint8_t out_i = 0U;
        for (const cJSON *pair = rows->child;
             pair != NULL && out_i < JETKVM_DESK_CARD_ROWS_MAX;
             pair = pair->next) {
            if (!cJSON_IsArray(pair) || pair->child == NULL ||
                pair->child->next == NULL) {
                continue;
            }
            const cJSON *k = pair->child;
            const cJSON *v = k->next;
            if (cJSON_IsString(k) && k->valuestring != NULL) {
                copy_utf8_str(k->valuestring, card->row_keys[out_i],
                              sizeof(card->row_keys[out_i]));
            }
            if (cJSON_IsString(v) && v->valuestring != NULL) {
                copy_utf8_str(v->valuestring, card->row_vals[out_i],
                              sizeof(card->row_vals[out_i]));
            }
            out_i++;
        }
        card->row_count = out_i;
    }
}

static bool json_has_trailing_nonspace(const char *end, const char *limit)
{
    if (end == NULL || limit == NULL || end > limit) {
        return true;
    }
    while (end < limit) {
        char c = *end++;
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            return true;
        }
    }
    return false;
}

static uint64_t external_display_card_hold_ms(uint16_t ttl_sec,
                                              uint32_t age_sec)
{
    uint32_t rem_sec =
        (uint32_t)ttl_sec > age_sec ? ((uint32_t)ttl_sec - age_sec) : 5U;
    if (rem_sec < 5U) {
        rem_sec = 5U;
    }
    if (rem_sec > 3600U) {
        rem_sec = 3600U;
    }
    return (uint64_t)rem_sec * 1000ULL;
}

static void cache_accepted_display_card(const char *json, size_t len,
                                        uint64_t now_ms, bool fallback_only)
{
    if (json == NULL || len == 0U || len > API_DISPLAY_CARD_BODY_MAX ||
        s_display_card_cache_mutex == NULL) {
        return;
    }
    if (xSemaphoreTake(s_display_card_cache_mutex, pdMS_TO_TICKS(50)) !=
        pdTRUE) {
        return;
    }
    if (fallback_only) {
        bool ext_active = false;
        portENTER_CRITICAL(&s_lock);
        ext_active = s_external_display_card_until_ms > now_ms;
        portEXIT_CRITICAL(&s_lock);
        if (ext_active) {
            (void)xSemaphoreGive(s_display_card_cache_mutex);
            return;
        }
    }
    if (s_last_display_card_json == NULL) {
        s_last_display_card_json =
            jetkvm_memory_policy_control_alloc(API_DISPLAY_CARD_BODY_MAX + 1U);
    }
    if (s_last_display_card_json != NULL) {
        memcpy(s_last_display_card_json, json, len);
        s_last_display_card_json[len] = '\0';
        s_last_display_card_len = len;
        s_last_display_card_at_ms = now_ms > 0U ? now_ms : 1U;
    }
    (void)xSemaphoreGive(s_display_card_cache_mutex);
}

static esp_err_t ingest_display_card_json_internal(const char *json,
                                                   size_t length,
                                                   bool fallback_only)
{
    if (json == NULL || length == 0U || length > API_DISPLAY_CARD_BODY_MAX ||
        json_has_embedded_nul(json, length)) {
        return ESP_ERR_INVALID_ARG;
    }
    uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
    if (fallback_only) {
        bool ext_active = false;
        portENTER_CRITICAL(&s_lock);
        ext_active = s_external_display_card_until_ms > now_ms;
        portEXIT_CRITICAL(&s_lock);
        if (ext_active) {
            return ESP_ERR_INVALID_STATE;
        }
    }
    bool viewer_streaming = false;
    bool kvm_busy = webrtc_activity_is_kvm_busy(now_ms, &viewer_streaming);
    if (kvm_busy) {
        return ESP_ERR_INVALID_STATE;
    }
    if (viewer_streaming) {
        bool throttled = false;
        portENTER_CRITICAL(&s_lock);
        throttled = s_last_display_accept_ms != 0U &&
                    now_ms >= s_last_display_accept_ms &&
                    (now_ms - s_last_display_accept_ms) <
                        API_DISPLAY_STREAM_INTERVAL_MS;
        portEXIT_CRITICAL(&s_lock);
        if (throttled) {
            return ESP_ERR_INVALID_STATE;
        }
    }

    const char *parse_end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(json, length, &parse_end, false);
    if (!cJSON_IsObject(root) ||
        json_has_trailing_nonspace(parse_end, json + length)) {
        cJSON_Delete(root);
        return ESP_ERR_INVALID_ARG;
    }

    const cJSON *layout_item = cJSON_GetObjectItemCaseSensitive(root, "layout");
    uint8_t mac_layout = JETKVM_MAC_FACE_NONE;
    if (layout_item != NULL) {
        if (!cJSON_IsString(layout_item) || layout_item->valuestring == NULL) {
            cJSON_Delete(root);
            return ESP_ERR_INVALID_ARG;
        }
        if (layout_item->valuestring[0] != '\0' &&
            strcmp(layout_item->valuestring, "none") != 0) {
            mac_layout = jetkvm_mac_face_from_name(layout_item->valuestring);
            if (mac_layout == JETKVM_MAC_FACE_NONE) {
                cJSON_Delete(root);
                return ESP_ERR_INVALID_ARG;
            }
        }
    }

    display_card_work_t *work =
        jetkvm_memory_policy_control_alloc(sizeof(*work));
    if (work == NULL) {
        cJSON_Delete(root);
        return ESP_ERR_NO_MEM;
    }
    memset(work, 0, sizeof(*work));

    if (mac_layout != JETKVM_MAC_FACE_NONE) {
        populate_mac_telemetry_from_json(root, mac_layout, false, false, false,
                                         &work->u.mt);
        cJSON_Delete(root);
        bool preempted = false;
        portENTER_CRITICAL(&s_lock);
        preempted = fallback_only && s_external_display_card_until_ms > now_ms;
        if (!preempted) {
            s_last_display_accept_ms = now_ms > 0U ? now_ms : 1U;
            if (!fallback_only) {
                s_external_display_card_until_ms =
                    now_ms + external_display_card_hold_ms(work->u.mt.ttl_sec,
                                                           work->u.mt.age_sec);
            }
        }
        portEXIT_CRITICAL(&s_lock);
        if (preempted) {
            jetkvm_memory_policy_control_free(work);
            return ESP_ERR_INVALID_STATE;
        }
        jetkvm_screen_set_mac_telemetry(&work->u.mt);
        cache_accepted_display_card(json, length, now_ms, fallback_only);
    } else {
        populate_desk_card_from_json(root, false, false, false, &work->u.card);
        cJSON_Delete(root);
        bool preempted = false;
        portENTER_CRITICAL(&s_lock);
        preempted = fallback_only && s_external_display_card_until_ms > now_ms;
        if (!preempted) {
            s_last_display_accept_ms = now_ms > 0U ? now_ms : 1U;
            if (!fallback_only) {
                s_external_display_card_until_ms =
                    now_ms + external_display_card_hold_ms(work->u.card.ttl_sec,
                                                           work->u.card.age_sec);
            }
        }
        portEXIT_CRITICAL(&s_lock);
        if (preempted) {
            jetkvm_memory_policy_control_free(work);
            return ESP_ERR_INVALID_STATE;
        }
        jetkvm_screen_set_desk_card(&work->u.card);
        cache_accepted_display_card(json, length, now_ms, fallback_only);
    }
    jetkvm_memory_policy_control_free(work);
    return ESP_OK;
}

esp_err_t webrtc_transport_ingest_display_card_json(const char *json,
                                                    size_t length)
{
    return ingest_display_card_json_internal(json, length, false);
}

esp_err_t webrtc_transport_ingest_fallback_display_card_json(const char *json,
                                                             size_t length)
{
    return ingest_display_card_json_internal(json, length, true);
}

static esp_err_t api_display_card_get_handler(httpd_req_t *req)
{
    if (jetkvm_access_check_host(req) != ESP_OK) {
        return jetkvm_access_rejection_result(req);
    }
    int64_t start_us = esp_timer_get_time();
    char authorization[160] = "Bearer -";
    size_t length = httpd_req_get_hdr_value_len(req, "Authorization");
    if (length == 0U) {
        authorization[0] = '\0';
    } else if (length < sizeof(authorization)) {
        (void)httpd_req_get_hdr_value_str(req, "Authorization", authorization,
                                          sizeof(authorization));
    }
    int sockfd = httpd_req_to_sockfd(req);
    bool ts = jetkvm_access_socket_through_vpn(sockfd);
    jetkvm_api_identity_t identity;
    jetkvm_api_error_t error;
    if (!jetkvm_api_authenticate(authorization, &identity, &error)) {
        char peer[48] = { 0 };
        peer_ip_fast(sockfd, peer, sizeof(peer));
        webrtc_activity_record_auth_denied(
            (uint64_t)(start_us / 1000LL), (int64_t)time(NULL), "api",
            (uint16_t)error.status, ts ? "tailscale" : "lan", peer, NULL, NULL,
            NULL,
            error.status == 401 ? "Invalid or missing API token" :
                                  "API access denied");
        api_wake_audit_flusher(false);
        api_send_error(req, NULL, &error, NULL);
        return ESP_OK;
    }
    if (identity.role < JETKVM_API_ROLE_VIEW) {
        const jetkvm_api_error_t denied = make_error(
            403, JETKVM_API_ERROR_FORBIDDEN,
            "View token required to read the local display card.");
        api_send_error(req, NULL, &denied, NULL);
        return ESP_OK;
    }

    static const char k_unavailable[] = "{\"available\":false}";
    if (s_display_card_cache_mutex == NULL ||
        xSemaphoreTake(s_display_card_cache_mutex, pdMS_TO_TICKS(50)) !=
            pdTRUE) {
        api_set_json_headers(req, 200);
        (void)httpd_resp_send(req, k_unavailable,
                              (ssize_t)(sizeof(k_unavailable) - 1U));
        webrtc_activity_add_api_tx(sizeof(k_unavailable) - 1U);
        return ESP_OK;
    }
    if (s_last_display_card_json == NULL || s_last_display_card_len == 0U) {
        (void)xSemaphoreGive(s_display_card_cache_mutex);
        api_set_json_headers(req, 200);
        (void)httpd_resp_send(req, k_unavailable,
                              (ssize_t)(sizeof(k_unavailable) - 1U));
        webrtc_activity_add_api_tx(sizeof(k_unavailable) - 1U);
        return ESP_OK;
    }

    uint64_t now_ms = (uint64_t)(start_us / 1000LL);
    uint64_t elapsed_sec = now_ms >= s_last_display_card_at_ms ?
                               (now_ms - s_last_display_card_at_ms) / 1000ULL :
                               0ULL;
    size_t card_len = s_last_display_card_len;
    char *resp_buf = jetkvm_memory_policy_control_alloc(card_len + 96U);
    if (resp_buf == NULL) {
        (void)xSemaphoreGive(s_display_card_cache_mutex);
        const jetkvm_api_error_t oom = make_error(
            503, -32603,
            "The JetKVM has no memory free for this call. Try again.");
        api_send_error(req, NULL, &oom, NULL);
        return ESP_OK;
    }
    int prefix_len = snprintf(
        resp_buf, 96U, "{\"available\":true,\"elapsed_sec\":%" PRIu64 ",\"card\":",
        elapsed_sec);
    if (prefix_len <= 0 || (size_t)prefix_len >= 95U) {
        (void)xSemaphoreGive(s_display_card_cache_mutex);
        jetkvm_memory_policy_control_free(resp_buf);
        api_set_json_headers(req, 200);
        (void)httpd_resp_send(req, k_unavailable,
                              (ssize_t)(sizeof(k_unavailable) - 1U));
        webrtc_activity_add_api_tx(sizeof(k_unavailable) - 1U);
        return ESP_OK;
    }
    memcpy(resp_buf + prefix_len, s_last_display_card_json, card_len);
    resp_buf[(size_t)prefix_len + card_len] = '}';
    size_t total_len = (size_t)prefix_len + card_len + 1U;
    resp_buf[total_len] = '\0';
    (void)xSemaphoreGive(s_display_card_cache_mutex);

    api_set_json_headers(req, 200);
    (void)httpd_resp_send(req, resp_buf, (ssize_t)total_len);
    webrtc_activity_add_api_tx(total_len);
    jetkvm_memory_policy_control_free(resp_buf);
    return ESP_OK;
}

/* Handled outside s_queue so display widget pushes never occupy KVM/HID/MCP
 * worker slots and keep large structs off httpd's internal-RAM stack. */
static esp_err_t api_display_card_handler(httpd_req_t *req)
{
    if (jetkvm_access_check_host(req) != ESP_OK) {
        return jetkvm_access_rejection_result(req);
    }
    int64_t start_us = esp_timer_get_time();
    char authorization[160] = "Bearer -";
    size_t length = httpd_req_get_hdr_value_len(req, "Authorization");
    if (length == 0U) {
        authorization[0] = '\0';
    } else if (length < sizeof(authorization)) {
        (void)httpd_req_get_hdr_value_str(req, "Authorization", authorization,
                                          sizeof(authorization));
    }
    int sockfd = httpd_req_to_sockfd(req);
    bool ts = jetkvm_access_socket_through_vpn(sockfd);
    jetkvm_api_identity_t identity;
    jetkvm_api_error_t error;
    if (!jetkvm_api_authenticate(authorization, &identity, &error)) {
        char peer[48] = { 0 };
        peer_ip_fast(sockfd, peer, sizeof(peer));
        webrtc_activity_record_auth_denied(
            (uint64_t)(start_us / 1000LL), (int64_t)time(NULL), "api",
            (uint16_t)error.status, ts ? "tailscale" : "lan", peer, NULL, NULL,
            NULL,
            error.status == 401 ? "Invalid or missing API token" :
                                  "API access denied");
        api_wake_audit_flusher(false);
        api_send_error(req, NULL, &error, NULL);
        return ESP_OK;
    }
    if (identity.role < JETKVM_API_ROLE_CONTROL) {
        char peer[48] = { 0 };
        peer_ip_fast(sockfd, peer, sizeof(peer));
        const jetkvm_api_error_t denied = make_error(
            403, JETKVM_API_ERROR_FORBIDDEN,
            "Control or Admin token required to update the local display.");
        webrtc_activity_record_role_denied(
            (uint64_t)(start_us / 1000LL), (int64_t)time(NULL), identity.id,
            identity.name, identity.client, jetkvm_api_role_name(identity.role),
            ts ? "tailscale" : "lan", peer, "display_card", "screen",
            "Role lacks display control");
        api_wake_audit_flusher(false);
        api_send_error(req, NULL, &denied, NULL);
        return ESP_OK;
    }
    if (req->content_len == 0U || req->content_len > API_DISPLAY_CARD_BODY_MAX) {
        const jetkvm_api_error_t bad = make_error(
            400, -32700,
            "Send a JSON object (up to 8 KiB) describing the display card.");
        api_send_error(req, NULL, &bad, NULL);
        return ESP_OK;
    }

    uint64_t now_ms = (uint64_t)(start_us / 1000LL);
    bool viewer_streaming = false;
    bool kvm_busy = webrtc_activity_is_kvm_busy(now_ms, &viewer_streaming);
    char act_hdr[8] = { 0 };
    copy_opt_hdr_fast(req, "X-Display-Activate", act_hdr, sizeof(act_hdr));
    bool hdr_bg = (act_hdr[0] == '0' && act_hdr[1] == '\0');
    bool pre_shed = false;
    if (kvm_busy && (hdr_bg || webrtc_activity_kvm_calls_in_flight() > 0U)) {
        pre_shed = true;
    } else if (viewer_streaming && hdr_bg) {
        portENTER_CRITICAL(&s_lock);
        pre_shed = s_last_display_accept_ms != 0U &&
                   now_ms >= s_last_display_accept_ms &&
                   (now_ms - s_last_display_accept_ms) <
                       API_DISPLAY_STREAM_INTERVAL_MS;
        portEXIT_CRITICAL(&s_lock);
    }
    if (pre_shed) {
        if (!drain_request_body_bounded(req, sockfd,
                                        API_DISPLAY_CARD_BUSY_TIMEOUT_US)) {
            return ESP_FAIL;
        }
        return send_display_card_deferred(req, kvm_busy);
    }

    display_card_work_t *work = jetkvm_memory_policy_control_alloc(
        sizeof(*work) + req->content_len + 1U);
    if (work == NULL) {
        const jetkvm_api_error_t oom = make_error(
            503, -32603,
            "The JetKVM has no memory free for this call. Try again.");
        api_send_error(req, NULL, &oom, NULL);
        return ESP_OK;
    }
    memset(work, 0, sizeof(*work));
    peer_ip_fast(sockfd, work->peer, sizeof(work->peer));
    copy_opt_hdr_fast(req, "X-Agent-Name", work->h_agent, sizeof(work->h_agent));
    copy_opt_hdr_fast(req, "X-MCP-Agent", work->h_agent, sizeof(work->h_agent));
    copy_opt_hdr_fast(req, "X-JetKVM-Agent", work->h_agent,
                      sizeof(work->h_agent));
    copy_opt_hdr_fast(req, "X-Agent-Model", work->h_model,
                      sizeof(work->h_model));
    copy_opt_hdr_fast(req, "X-JetKVM-Model", work->h_model,
                      sizeof(work->h_model));
    copy_opt_hdr_fast(req, "X-Model", work->h_model, sizeof(work->h_model));
    copy_opt_hdr_fast(req, "User-Agent", work->h_ua, sizeof(work->h_ua));

    int64_t recv_timeout_us = kvm_busy ? API_DISPLAY_CARD_BUSY_TIMEOUT_US :
                                         API_DISPLAY_CARD_TIMEOUT_US;
    struct timeval tv_orig = { .tv_sec = 5, .tv_usec = 0 };
    socklen_t opt_len = sizeof(tv_orig);
    bool had_orig =
        sockfd >= 0 &&
        getsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv_orig, &opt_len) == 0;
    if (sockfd >= 0) {
        struct timeval tv_short = {
            .tv_sec = 0,
            .tv_usec = (suseconds_t)recv_timeout_us,
        };
        (void)setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv_short,
                         sizeof(tv_short));
    }
    int64_t deadline = esp_timer_get_time() + recv_timeout_us;
    size_t received = 0U;
    while (received < req->content_len) {
        int ret = httpd_req_recv(req, work->body + received,
                                 req->content_len - received);
        if (ret > 0) {
            received += (size_t)ret;
        }
        if ((ret <= 0 && ret != HTTPD_SOCK_ERR_TIMEOUT) ||
            (received < req->content_len && esp_timer_get_time() >= deadline)) {
            if (had_orig) {
                (void)setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv_orig,
                                 sizeof(tv_orig));
            }
            jetkvm_memory_policy_control_free(work);
            return ESP_FAIL;
        }
    }
    if (had_orig) {
        (void)setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv_orig,
                         sizeof(tv_orig));
    }
    work->body[received] = '\0';
    webrtc_activity_add_api_rx(received);

    int act_mode = json_top_level_activate_mode(work->body, received);
    bool bg_refresh = (act_mode == 0);
    bool shed = false;
    if (kvm_busy && (bg_refresh || webrtc_activity_kvm_calls_in_flight() > 0U)) {
        shed = true;
    } else if (viewer_streaming && bg_refresh) {
        portENTER_CRITICAL(&s_lock);
        shed = s_last_display_accept_ms != 0U &&
               now_ms >= s_last_display_accept_ms &&
               (now_ms - s_last_display_accept_ms) <
                   API_DISPLAY_STREAM_INTERVAL_MS;
        portEXIT_CRITICAL(&s_lock);
    }
    if (shed) {
        jetkvm_memory_policy_control_free(work);
        return send_display_card_deferred(req, kvm_busy);
    }

    if (json_has_embedded_nul(work->body, received)) {
        jetkvm_memory_policy_control_free(work);
        const jetkvm_api_error_t err = make_error(
            400, -32602, "Display card JSON must not contain NUL bytes.");
        api_send_error(req, NULL, &err, NULL);
        return ESP_OK;
    }

    const char *parse_end = NULL;
    cJSON *root =
        cJSON_ParseWithLengthOpts(work->body, received, &parse_end, false);
    if (!cJSON_IsObject(root) ||
        json_has_trailing_nonspace(parse_end, work->body + received)) {
        cJSON_Delete(root);
        jetkvm_memory_policy_control_free(work);
        const jetkvm_api_error_t err = make_error(
            400, -32700, "Send a JSON object describing the desk card.");
        api_send_error(req, NULL, &err, NULL);
        return ESP_OK;
    }

    const cJSON *layout_item = cJSON_GetObjectItemCaseSensitive(root, "layout");
    uint8_t mac_layout = JETKVM_MAC_FACE_NONE;
    if (layout_item != NULL) {
        if (!cJSON_IsString(layout_item) || layout_item->valuestring == NULL) {
            cJSON_Delete(root);
            jetkvm_memory_policy_control_free(work);
            const jetkvm_api_error_t err =
                make_error(400, -32602, "Display layout must be a string.");
            api_send_error(req, NULL, &err, NULL);
            return ESP_OK;
        }
        if (layout_item->valuestring[0] != '\0' &&
            strcmp(layout_item->valuestring, "none") != 0) {
            mac_layout = jetkvm_mac_face_from_name(layout_item->valuestring);
            if (mac_layout == JETKVM_MAC_FACE_NONE) {
                cJSON_Delete(root);
                jetkvm_memory_policy_control_free(work);
                const jetkvm_api_error_t err =
                    make_error(400, -32602, "Unknown display layout.");
                api_send_error(req, NULL, &err, NULL);
                return ESP_OK;
            }
        }
    }

    const cJSON *activate_top =
        cJSON_GetObjectItemCaseSensitive(root, "activate");
    bool req_activate =
        cJSON_IsBool(activate_top) ? cJSON_IsTrue(activate_top) : true;
    const cJSON *force_act_top =
        cJSON_GetObjectItemCaseSensitive(root, "forceActivate");
    bool is_desk_hub_daemon = webrtc_activity_can_suppress_daemon_audit(
        work->h_agent, identity.name, work->h_ua, identity.client);
    bool req_force_activate =
        cJSON_IsBool(force_act_top) && cJSON_IsTrue(force_act_top);
    const cJSON *auto_sw_top =
        cJSON_GetObjectItemCaseSensitive(root, "auto_switch");
    if (!cJSON_IsBool(auto_sw_top)) {
        auto_sw_top = cJSON_GetObjectItemCaseSensitive(root, "autoSwitch");
    }
    bool req_auto_switch =
        cJSON_IsBool(auto_sw_top) && cJSON_IsTrue(auto_sw_top);
    if (kvm_busy && !req_activate) {
        cJSON_Delete(root);
        jetkvm_memory_policy_control_free(work);
        return send_display_card_deferred(req, true);
    }
    if (kvm_busy && req_activate) {
        bool throttle_repeat = false;
        portENTER_CRITICAL(&s_lock);
        throttle_repeat = s_last_busy_activate_ms != 0U &&
                          now_ms >= s_last_busy_activate_ms &&
                          (now_ms - s_last_busy_activate_ms) <
                              API_DISPLAY_STREAM_INTERVAL_MS;
        portEXIT_CRITICAL(&s_lock);
        if (throttle_repeat) {
            cJSON_Delete(root);
            jetkvm_memory_policy_control_free(work);
            return send_display_card_deferred(req, true);
        }
    }

    if (mac_layout != JETKVM_MAC_FACE_NONE) {
        jetkvm_screen_mac_telemetry_t *mt = &work->u.mt;
        populate_mac_telemetry_from_json(root, mac_layout, true,
                                         req_force_activate, req_auto_switch,
                                         mt);
        bool activate = mt->activate;
        cJSON_Delete(root);
        portENTER_CRITICAL(&s_lock);
        s_last_display_accept_ms = now_ms > 0U ? now_ms : 1U;
        s_external_display_card_until_ms =
            now_ms + external_display_card_hold_ms(mt->ttl_sec, mt->age_sec);
        if (kvm_busy && activate) {
            s_last_busy_activate_ms = s_last_display_accept_ms;
            s_last_busy_activate_layout = mac_layout;
        }
        portEXIT_CRITICAL(&s_lock);
        jetkvm_screen_set_mac_telemetry(mt);
        cache_accepted_display_card(work->body, received, now_ms, false);
        jetkvm_screen_deck_snapshot_t deck_snap;
        jetkvm_screen_deck_get_snapshot(&deck_snap);
        uint8_t active_v = deck_snap.active_view < JETKVM_DECK_VIEW_COUNT ?
                               deck_snap.active_view :
                               (deck_snap.active_slot < deck_snap.count ?
                                    deck_snap.order[deck_snap.active_slot] :
                                    JETKVM_DECK_VIEW_OVERVIEW);
        uint8_t cur_native = jetkvm_deck_view_to_native_layout(active_v);
        const char *view_kind =
            cur_native != JETKVM_MAC_FACE_NONE ?
                "mac_face" :
                jetkvm_deck_view_slug(active_v);
        const char *active_name =
            jetkvm_mac_face_name(cur_native != JETKVM_MAC_FACE_NONE ?
                                     cur_native :
                                     mac_layout);
        if (active_name == NULL || active_name[0] == '\0') {
            active_name = "pulse";
        }
        char fams_json[72];
        format_deck_families_json(deck_snap.family_mask, fams_json,
                                  sizeof(fams_json));
        int64_t manual_age = deck_snap.manual_age_sec == UINT32_MAX ?
                                 -1 :
                                 (int64_t)deck_snap.manual_age_sec;
        char ok_mac[384];
        int ok_len = snprintf(
            ok_mac, sizeof(ok_mac),
            "{\"ok\":true,\"view\":\"%s\",\"layout\":\"%s\",\"activeView\":\"%s\","
            "\"activeTheme\":\"%s\",\"deckRevision\":%" PRIu32 ",\"customized\":%s,"
            "\"enabledFamilies\":%s,\"autoSwitch\":%s,\"manualAgeSec\":%" PRId64 "}",
            view_kind, active_name, jetkvm_deck_view_slug(active_v),
            jetkvm_deck_theme_slug(deck_snap.active_theme),
            deck_snap.revision, deck_snap.customized ? "true" : "false", fams_json,
            deck_snap.auto_switch ? "true" : "false", manual_age);
        if (ok_len < 0 || (size_t)ok_len >= sizeof(ok_mac)) {
            ok_len = (int)strlen(ok_mac);
        }
        bool close_sock = kvm_busy || viewer_streaming;
        api_set_json_headers(req, 200);
        if (close_sock) {
            (void)httpd_resp_set_hdr(req, "Connection", "close");
        }
        (void)httpd_resp_send(req, ok_mac, (ssize_t)ok_len);
        webrtc_activity_add_api_tx((size_t)ok_len);
        if (activate && !(req_auto_switch && is_desk_hub_daemon)) {
            int64_t end_us = esp_timer_get_time();
            uint32_t dur_ms = end_us > start_us ?
                                  (uint32_t)((end_us - start_us) / 1000LL) :
                                  0U;
            maybe_record_display_card_audit(
                &identity, ts, work, (uint32_t)received, (uint32_t)ok_len,
                dur_ms, active_name, "Updated Mac telemetry display face");
        }
        jetkvm_memory_policy_control_free(work);
        return close_sock ? ESP_FAIL : ESP_OK;
    }

    jetkvm_screen_desk_card_t *card = &work->u.card;
    populate_desk_card_from_json(root, true, req_force_activate,
                                 req_auto_switch, card);

    bool activate = card->activate;
    char dedup_title[28];
    memcpy(dedup_title, card->title, sizeof(dedup_title));
    dedup_title[sizeof(dedup_title) - 1U] = '\0';
    cJSON_Delete(root);
    portENTER_CRITICAL(&s_lock);
    s_last_display_accept_ms = now_ms > 0U ? now_ms : 1U;
    s_external_display_card_until_ms =
        now_ms + external_display_card_hold_ms(card->ttl_sec, card->age_sec);
    if (kvm_busy && activate) {
        s_last_busy_activate_ms = s_last_display_accept_ms;
        s_last_busy_activate_layout = 0U;
    }
    portEXIT_CRITICAL(&s_lock);
    jetkvm_screen_set_desk_card(card);
    cache_accepted_display_card(work->body, received, now_ms, false);
    jetkvm_screen_deck_snapshot_t deck_snap;
    jetkvm_screen_deck_get_snapshot(&deck_snap);
    uint8_t active_v = deck_snap.active_view < JETKVM_DECK_VIEW_COUNT ?
                           deck_snap.active_view :
                           (deck_snap.active_slot < deck_snap.count ?
                                deck_snap.order[deck_snap.active_slot] :
                                JETKVM_DECK_VIEW_DESK_CARD);
    char fams_json[72];
    format_deck_families_json(deck_snap.family_mask, fams_json,
                              sizeof(fams_json));
    int64_t manual_age = deck_snap.manual_age_sec == UINT32_MAX ?
                             -1 :
                             (int64_t)deck_snap.manual_age_sec;
    char ok_json[352];
    int ok_len = snprintf(
        ok_json, sizeof(ok_json),
        "{\"ok\":true,\"view\":\"desk_hub\",\"activeView\":\"%s\","
        "\"activeTheme\":\"%s\",\"deckRevision\":%" PRIu32 ",\"customized\":%s,"
        "\"enabledFamilies\":%s,\"autoSwitch\":%s,\"manualAgeSec\":%" PRId64 "}",
        jetkvm_deck_view_slug(active_v),
        jetkvm_deck_theme_slug(deck_snap.active_theme),
        deck_snap.revision, deck_snap.customized ? "true" : "false", fams_json,
        deck_snap.auto_switch ? "true" : "false", manual_age);
    if (ok_len < 0 || (size_t)ok_len >= sizeof(ok_json)) {
        ok_len = (int)strlen(ok_json);
    }

    bool close_sock = kvm_busy || viewer_streaming;
    api_set_json_headers(req, 200);
    if (close_sock) {
        (void)httpd_resp_set_hdr(req, "Connection", "close");
    }
    (void)httpd_resp_send(req, ok_json, (ssize_t)ok_len);
    webrtc_activity_add_api_tx((size_t)ok_len);
    if (activate && !(req_auto_switch && is_desk_hub_daemon)) {
        int64_t end_us = esp_timer_get_time();
        uint32_t dur_ms =
            end_us > start_us ? (uint32_t)((end_us - start_us) / 1000LL) : 0U;
        maybe_record_display_card_audit(
            &identity, ts, work, (uint32_t)received, (uint32_t)ok_len,
            dur_ms, dedup_title[0] != '\0' ? dedup_title : "desk_hub",
            "Updated Desk Hub display card");
    }
    jetkvm_memory_policy_control_free(work);
    return close_sock ? ESP_FAIL : ESP_OK;
}

static esp_err_t api_audit_export_handler(httpd_req_t *req)
{
    if (jetkvm_access_check_host(req) != ESP_OK) {
        return jetkvm_access_rejection_result(req);
    }
    int64_t start_us = esp_timer_get_time();
    char authorization[160] = "Bearer -";
    size_t length = httpd_req_get_hdr_value_len(req, "Authorization");
    if (length == 0U) {
        authorization[0] = '\0';
    } else if (length < sizeof(authorization)) {
        (void)httpd_req_get_hdr_value_str(req, "Authorization", authorization,
                                          sizeof(authorization));
    }
    int sockfd = httpd_req_to_sockfd(req);
    bool ts = jetkvm_access_socket_through_vpn(sockfd);
    jetkvm_api_identity_t identity;
    jetkvm_api_error_t error;
    if (!jetkvm_api_authenticate(authorization, &identity, &error)) {
        char peer[48] = { 0 };
        peer_ip_fast(sockfd, peer, sizeof(peer));
        webrtc_activity_record_auth_denied(
            (uint64_t)(start_us / 1000LL), (int64_t)time(NULL), "api",
            (uint16_t)error.status, ts ? "tailscale" : "lan", peer, NULL, NULL,
            NULL,
            error.status == 401 ? "Invalid or missing API token" :
                                  "API access denied");
        api_wake_audit_flusher(false);
        api_send_error(req, NULL, &error, NULL);
        return ESP_OK;
    }
    if (identity.role != JETKVM_API_ROLE_ADMIN) {
        char peer[48] = { 0 };
        peer_ip_fast(sockfd, peer, sizeof(peer));
        const jetkvm_api_error_t denied = make_error(
            403, JETKVM_API_ERROR_FORBIDDEN,
            "Admin role is required to export the audit ledger.");
        webrtc_activity_record_role_denied(
            (uint64_t)(start_us / 1000LL), (int64_t)time(NULL), identity.id,
            identity.name, identity.client, jetkvm_api_role_name(identity.role),
            ts ? "tailscale" : "lan", peer, "audit_export", "jsonl",
            "Admin role required for audit export");
        api_wake_audit_flusher(false);
        api_send_error(req, NULL, &denied, NULL);
        return ESP_OK;
    }
    audit_export_job_t *job = jetkvm_memory_policy_control_alloc(sizeof(*job));
    if (job == NULL) {
        const jetkvm_api_error_t oom = make_error(
            503, -32603,
            "The JetKVM has no memory free for this call. Try again.");
        api_send_error(req, NULL, &oom, NULL);
        return ESP_OK;
    }
    memset(job, 0, sizeof(*job));
    job->identity = identity;
    job->through_tailscale = ts;
    job->start_us = start_us;
    peer_ip_fast(sockfd, job->peer, sizeof(job->peer));
    copy_opt_hdr_fast(req, "X-Agent-Name", job->h_agent, sizeof(job->h_agent));
    copy_opt_hdr_fast(req, "X-MCP-Agent", job->h_agent, sizeof(job->h_agent));
    copy_opt_hdr_fast(req, "X-JetKVM-Agent", job->h_agent,
                      sizeof(job->h_agent));
    copy_opt_hdr_fast(req, "X-Agent-Model", job->h_model,
                      sizeof(job->h_model));
    copy_opt_hdr_fast(req, "X-JetKVM-Model", job->h_model,
                      sizeof(job->h_model));
    copy_opt_hdr_fast(req, "X-Model", job->h_model, sizeof(job->h_model));
    copy_opt_hdr_fast(req, "User-Agent", job->h_ua, sizeof(job->h_ua));

    portENTER_CRITICAL(&s_lock);
    bool busy = s_audit_export_running;
    if (!busy) {
        s_audit_export_running = true;
    }
    portEXIT_CRITICAL(&s_lock);
    if (busy) {
        jetkvm_memory_policy_control_free(job);
        api_send_busy(req);
        return ESP_OK;
    }
    if (httpd_req_async_handler_begin(req, &job->req) != ESP_OK) {
        portENTER_CRITICAL(&s_lock);
        s_audit_export_running = false;
        portEXIT_CRITICAL(&s_lock);
        jetkvm_memory_policy_control_free(job);
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreatePinnedToCoreWithCaps(
            audit_export_task, "jk_audit_exp", API_AUDIT_EXPORT_STACK, job, 2,
            NULL, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        portENTER_CRITICAL(&s_lock);
        s_audit_export_running = false;
        portEXIT_CRITICAL(&s_lock);
        api_send_busy(job->req);
        (void)httpd_req_async_handler_complete(job->req);
        jetkvm_memory_policy_control_free(job);
    }
    return ESP_OK;
}

static void free_job(api_job_t *job)
{
    jetkvm_memory_policy_control_free(job->body);
    jetkvm_memory_policy_control_free(job);
}

static void run_job(api_job_t *job, api_call_t *call)
{
    bool bg_daemon = job->route != API_ROUTE_MCP &&
                     webrtc_activity_can_suppress_daemon_audit(
                         job->header_agent, job->identity.name, job->header_ua,
                         job->identity.client);
    bool count_outer_inflight =
        job->route == API_ROUTE_MCP ||
        (job->route == API_ROUTE_SCREENSHOT && (!bg_daemon || job->has_region));
    if (count_outer_inflight) {
        webrtc_activity_kvm_call_enter();
    }
    jetkvm_api_error_t refused;
    if (!call || !call->reply) {
        const jetkvm_api_error_t error = make_error(
            503, -32603, "The JetKVM has no memory free for this call. Try again.");
        api_send_error(job->req, NULL, &error, NULL);
    } else if (!jetkvm_api_access_allowed(&job->identity, &refused)) {
        /* The call waited behind others: a person can have revoked the
         * token or turned API access off since the HTTP task checked it. */
        api_send_error(job->req, NULL, &refused, call);
    } else {
        call->identity = job->identity;
        call->through_tailscale = job->through_tailscale;
        memcpy(call->header_agent, job->header_agent,
               sizeof(call->header_agent));
        memcpy(call->header_model, job->header_model,
               sizeof(call->header_model));
        memcpy(call->header_ua, job->header_ua, sizeof(call->header_ua));
        memcpy(call->peer_ip, job->peer_ip, sizeof(call->peer_ip));
        call->activity_seq = 0U;
        call->start_us = esp_timer_get_time();
        if (count_outer_inflight) {
            webrtc_activity_note_kvm_interaction(
                (uint64_t)(call->start_us / 1000LL));
        }
        call->req_bytes = (uint32_t)job->body_size;
        call->resp_bytes = 0U;
        call->audit_status = 0U;
        call->audit_is_input = false;
        call->suppress_daemon_audit = false;
        call->audit_outcome[0] = '\0';
        call->audit_tool[0] = '\0';
        call->audit_target[0] = '\0';
        call->audit_action[0] = '\0';
        const char *kind = job->route == API_ROUTE_MCP ? "mcp" : "api";
        memcpy(call->audit_kind, kind, strlen(kind) + 1U);
        call->effects = (api_rpc_effects_t) { 0 };
        call->worker_held = false;
        switch (job->route) {
        case API_ROUTE_RPC:
            run_rpc(job, call, bg_daemon);
            break;
        case API_ROUTE_SCREENSHOT:
            run_screenshot(job, call, bg_daemon);
            break;
        case API_ROUTE_MCP:
            api_mcp_handle(call, job->req, job->body, job->body_size);
            break;
        }
        int64_t end_us = esp_timer_get_time();
        if (count_outer_inflight || call->audit_is_input) {
            webrtc_activity_note_kvm_interaction((uint64_t)(end_us / 1000LL));
        }
        uint32_t dur_ms = end_us > call->start_us ?
                              (uint32_t)((end_us - call->start_us) / 1000LL) :
                              0U;
        uint16_t st = call->audit_status != 0U ? call->audit_status : 200U;
        const char *outcome = call->audit_outcome[0] != '\0' ?
                                  call->audit_outcome :
                                  (st >= 500U ? "busy" :
                                   (st == 401U || st == 403U || st == 409U ?
                                        "denied" :
                                        (st >= 400U ? "error" : "ok")));
        if (call->activity_seq != 0U) {
            webrtc_activity_finish_call(
                call->activity_seq, (uint64_t)(end_us / 1000LL), dur_ms,
                call->req_bytes, call->resp_bytes, st, outcome,
                call->audit_tool, call->audit_target, call->audit_action);
        } else if (!call->suppress_daemon_audit &&
                   (call->audit_tool[0] != '\0' ||
                    call->audit_action[0] != '\0' ||
                    strcmp(outcome, "ok") != 0)) {
            webrtc_activity_record_t rec = {
                .now_ms = (uint64_t)(end_us / 1000LL),
                .unix_sec = (int64_t)time(NULL),
                .kind = call->audit_kind,
                .actor_type = "agent",
                .outcome = outcome,
                .status = st,
                .dur_ms = dur_ms,
                .req_bytes = call->req_bytes,
                .resp_bytes = call->resp_bytes,
                .token_id = call->identity.id,
                .token_name = call->identity.name,
                .client = call->identity.client,
                .role = jetkvm_api_role_name(call->identity.role),
                .source = call->through_tailscale ? "tailscale" : "lan",
                .peer = call->peer_ip,
                .header_agent = call->header_agent,
                .header_model = call->header_model,
                .header_ua = call->header_ua,
                .tool = call->audit_tool,
                .target = call->audit_target,
                .action = call->audit_action[0] != '\0' ?
                              call->audit_action :
                              (strcmp(outcome, "denied") == 0 ?
                                   "API call denied" :
                                   "API call"),
                .is_input = call->audit_is_input,
                .in_flight = false,
            };
            (void)webrtc_activity_record(&rec, NULL);
        }
    }
    if (count_outer_inflight) {
        webrtc_activity_kvm_call_exit();
    }
    (void)httpd_req_async_handler_complete(job->req);
    api_wake_audit_flusher(false);
    free_job(job);
    jetkvm_api_flush_last_used();
    if (call) {
        /* The restart or the deregistration that a reply announced starts
         * only now, with the HTTP response sent. */
        finish_worker_reply(call);
        if (call->effects.restart) {
            api_delay_ms(API_RESTART_DELAY_MS);
            esp_restart();
        }
    }
}

static void api_task(void *arg)
{
    (void)arg;
    api_call_t *call = jetkvm_memory_policy_control_alloc(sizeof(*call));
    if (call) {
        memset(call, 0, sizeof(*call));
        call->reply = jetkvm_memory_policy_control_alloc(
            JETKVM_MEMORY_RPC_SCRATCH_BYTES);
    }
    for (;;) {
        api_job_t *job = NULL;
        if (xQueueReceive(s_queue, &job, pdMS_TO_TICKS(API_TASK_IDLE_MS)) ==
            pdTRUE) {
            run_job(job, call);
            continue;
        }
        api_wake_audit_flusher(true);
        portENTER_CRITICAL(&s_lock);
        bool stop = uxQueueMessagesWaiting(s_queue) == 0;
        if (stop) {
            s_task_running = false;
        }
        portEXIT_CRITICAL(&s_lock);
        if (stop) {
            break;
        }
    }
    jetkvm_api_flush_last_used();
    ESP_LOGI(TAG, "API task ends: stack low mark %u bytes",
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
    if (call) {
        jetkvm_memory_policy_control_free(call->reply);
    }
    jetkvm_memory_policy_control_free(call);
    vTaskDeleteWithCaps(NULL);
}

/* The handler runs on the server's task only, so one handler at a time
 * starts the task. */
static bool ensure_task(void)
{
    portENTER_CRITICAL(&s_lock);
    bool start = !s_task_running;
    s_task_running = true;
    portEXIT_CRITICAL(&s_lock);
    if (!start) {
        return true;
    }
    if (xTaskCreateWithCaps(api_task, "jk_api", API_TASK_STACK, NULL,
                            API_TASK_PRIORITY, NULL,
                            MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) == pdPASS) {
        return true;
    }
    portENTER_CRITICAL(&s_lock);
    s_task_running = false;
    portEXIT_CRITICAL(&s_lock);
    return false;
}

static esp_err_t receive_body(httpd_req_t *req, char **body)
{
    char *buffer = jetkvm_memory_policy_control_alloc(req->content_len + 1U);
    if (!buffer) {
        return ESP_ERR_NO_MEM;
    }
    int64_t deadline = esp_timer_get_time() + API_BODY_TIMEOUT_US;
    size_t received = 0;
    while (received < req->content_len) {
        int ret = httpd_req_recv(req, buffer + received,
                                 req->content_len - received);
        if (ret > 0) {
            received += (size_t)ret;
        }
        if ((ret <= 0 && ret != HTTPD_SOCK_ERR_TIMEOUT) ||
            (received < req->content_len &&
             esp_timer_get_time() >= deadline)) {
            jetkvm_memory_policy_control_free(buffer);
            return ESP_FAIL;
        }
    }
    buffer[received] = '\0';
    *body = buffer;
    return ESP_OK;
}

static int hex_digit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' :
           c >= 'a' && c <= 'f' ? c - 'a' + 10 :
           c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static void percent_decode(char *text)
{
    char *out = text;
    for (const char *in = text; *in; ++in) {
        if (in[0] == '%' && hex_digit(in[1]) >= 0 && hex_digit(in[2]) >= 0) {
            *out++ = (char)(hex_digit(in[1]) * 16 + hex_digit(in[2]));
            in += 2;
        } else {
            *out++ = *in == '+' ? ' ' : *in;
        }
    }
    *out = '\0';
}

static void copy_optional_header(httpd_req_t *req, const char *name, char *dst,
                                 size_t dst_cap)
{
    if (dst == NULL || dst_cap == 0U || dst[0] != '\0') {
        return;
    }
    char tmp[128];
    size_t len = httpd_req_get_hdr_value_len(req, name);
    if (len == 0U || len >= sizeof(tmp)) {
        return;
    }
    if (httpd_req_get_hdr_value_str(req, name, tmp, sizeof(tmp)) == ESP_OK) {
        size_t n = strnlen(tmp, dst_cap - 1U);
        memcpy(dst, tmp, n);
        dst[n] = '\0';
    }
}

static void extract_peer_ip(int sockfd, char *dst, size_t dst_cap)
{
    if (dst == NULL || dst_cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (sockfd < 0) {
        return;
    }
    struct sockaddr_storage addr;
    socklen_t addr_len = sizeof(addr);
    if (getpeername(sockfd, (struct sockaddr *)&addr, &addr_len) != 0) {
        return;
    }
    char raw[INET6_ADDRSTRLEN] = { 0 };
    if (addr.ss_family == AF_INET) {
        const struct sockaddr_in *in = (const struct sockaddr_in *)&addr;
        (void)inet_ntop(AF_INET, &in->sin_addr, raw, sizeof(raw));
    } else if (addr.ss_family == AF_INET6) {
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)&addr;
        (void)inet_ntop(AF_INET6, &in6->sin6_addr, raw, sizeof(raw));
    }
    const char *src = strncasecmp(raw, "::ffff:", 7) == 0 ? raw + 7 : raw;
    size_t n = strlen(src);
    if (n >= dst_cap) {
        n = dst_cap - 1U;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static esp_err_t api_handler(httpd_req_t *req)
{
    if (jetkvm_access_check_host(req) != ESP_OK) {
        return jetkvm_access_rejection_result(req);
    }
    const api_route_t route = (api_route_t)(uintptr_t)req->user_ctx;

    /* A header longer than any token gets the answer of an unknown token. */
    char authorization[160] = "Bearer -";
    size_t length = httpd_req_get_hdr_value_len(req, "Authorization");
    if (length == 0) {
        authorization[0] = '\0';
    } else if (length < sizeof(authorization)) {
        (void)httpd_req_get_hdr_value_str(req, "Authorization", authorization,
                                          sizeof(authorization));
    }
    jetkvm_api_identity_t identity;
    jetkvm_api_error_t error;
    if (!jetkvm_api_authenticate(authorization, &identity, &error)) {
        int sockfd = httpd_req_to_sockfd(req);
        bool ts = jetkvm_access_socket_through_vpn(sockfd);
        char peer[48] = { 0 };
        char h_agent[49] = { 0 };
        char h_model[49] = { 0 };
        char h_ua[65] = { 0 };
        extract_peer_ip(sockfd, peer, sizeof(peer));
        copy_optional_header(req, "X-Agent-Name", h_agent, sizeof(h_agent));
        copy_optional_header(req, "X-JetKVM-Agent", h_agent, sizeof(h_agent));
        copy_optional_header(req, "X-Agent-Model", h_model, sizeof(h_model));
        copy_optional_header(req, "X-JetKVM-Model", h_model, sizeof(h_model));
        copy_optional_header(req, "User-Agent", h_ua, sizeof(h_ua));
        webrtc_activity_record_auth_denied(
            (uint64_t)(esp_timer_get_time() / 1000LL), (int64_t)time(NULL),
            route == API_ROUTE_MCP ? "mcp" : "api", (uint16_t)error.status,
            ts ? "tailscale" : "lan", peer, h_agent, h_model, h_ua,
            error.status == 401 ? "Invalid or missing API token" :
                                  "API access denied");
        api_send_error(req, NULL, &error, NULL);
        return ESP_OK;
    }

    api_job_t *job = jetkvm_memory_policy_control_alloc(sizeof(*job));
    if (!job) {
        error = make_error(503, -32603,
                           "The JetKVM has no memory free for this call. Try again.");
        api_send_error(req, NULL, &error, NULL);
        return ESP_OK;
    }
    memset(job, 0, sizeof(*job));
    job->route = route;
    job->identity = identity;
    int sockfd = httpd_req_to_sockfd(req);
    job->through_tailscale = jetkvm_access_socket_through_vpn(sockfd);
    extract_peer_ip(sockfd, job->peer_ip, sizeof(job->peer_ip));
    copy_optional_header(req, "X-Agent-Name", job->header_agent,
                         sizeof(job->header_agent));
    copy_optional_header(req, "X-MCP-Agent", job->header_agent,
                         sizeof(job->header_agent));
    copy_optional_header(req, "X-JetKVM-Agent", job->header_agent,
                         sizeof(job->header_agent));
    copy_optional_header(req, "X-Agent-Model", job->header_model,
                         sizeof(job->header_model));
    copy_optional_header(req, "X-JetKVM-Model", job->header_model,
                         sizeof(job->header_model));
    copy_optional_header(req, "X-Model", job->header_model,
                         sizeof(job->header_model));
    copy_optional_header(req, "User-Agent", job->header_ua,
                         sizeof(job->header_ua));
    if (req->content_len > 0U) {
        webrtc_activity_add_api_rx(req->content_len);
    }
    if (route == API_ROUTE_SCREENSHOT) {
        char query[96];
        if (httpd_req_get_url_query_len(req) >= sizeof(query)) {
            job->bad_query = true;
        } else if (httpd_req_get_url_query_str(req, query, sizeof(query)) ==
                   ESP_OK) {
            esp_err_t found = httpd_query_key_value(
                query, "region", job->region, sizeof(job->region));
            job->bad_query = found == ESP_ERR_HTTPD_RESULT_TRUNC;
            job->has_region = found == ESP_OK && job->region[0] != '\0';
            percent_decode(job->region);
        }
    } else if (req->content_len == 0 || req->content_len > API_BODY_MAX) {
        error = make_error(
            400, -32700,
            "Send one JSON-RPC 2.0 request object with a method.");
        api_send_error(req, NULL, &error, NULL);
        free_job(job);
        return ESP_OK;
    } else {
        esp_err_t err = receive_body(req, &job->body);
        if (err != ESP_OK) {
            free_job(job);
            return err;
        }
        job->body_size = req->content_len;
    }

    /* A tool call types for up to a minute and a screenshot waits for a
     * picture, and the server's task serves every other connection: the
     * work runs on the task of the API calls. */
    if (httpd_req_async_handler_begin(req, &job->req) != ESP_OK) {
        free_job(job);
        return ESP_ERR_NO_MEM;
    }
    bool queued = xQueueSend(s_queue, &job, 0) == pdTRUE;
    if (queued && !ensure_task()) {
        /* No task runs, so the queue holds this job only. */
        api_job_t *unstarted = NULL;
        (void)xQueueReceive(s_queue, &unstarted, 0);
        queued = false;
    }
    if (!queued) {
        webrtc_activity_record_auth_denied(
            (uint64_t)(esp_timer_get_time() / 1000LL), (int64_t)time(NULL),
            route == API_ROUTE_MCP ? "mcp" : "api", 503U,
            job->through_tailscale ? "tailscale" : "lan", job->peer_ip,
            job->header_agent, job->header_model, job->header_ua,
            "API queue busy (503)");
        api_send_busy(job->req);
        (void)httpd_req_async_handler_complete(job->req);
        free_job(job);
    }
    return ESP_OK;
}

esp_err_t api_server_register(httpd_handle_t server)
{
    esp_err_t err = jetkvm_api_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "API access unavailable: %s", esp_err_to_name(err));
        return ESP_OK;
    }
    if (!s_queue) {
        s_queue = xQueueCreate(API_QUEUE_LENGTH, sizeof(api_job_t *));
        if (!s_queue) {
            ESP_LOGE(TAG, "API access unavailable: no memory for its queue");
            return ESP_OK;
        }
    }
    if (!s_audit_io_mutex) {
        s_audit_io_mutex = xSemaphoreCreateMutexStatic(&s_audit_io_mutex_buf);
    }
    if (!s_display_card_cache_mutex) {
        s_display_card_cache_mutex =
            xSemaphoreCreateMutexStatic(&s_display_card_cache_mutex_buf);
    }
    if (!s_audit_task && s_audit_io_mutex != NULL) {
        (void)xTaskCreatePinnedToCoreWithCaps(
            audit_sd_task, "jk_audit_sd", API_AUDIT_BG_STACK, NULL, 1,
            &s_audit_task, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    jetkvm_api_set_state_listener(api_state_changed);
    const httpd_uri_t routes[] = {
        { .uri = "/api/rpc", .method = HTTP_POST, .handler = api_handler,
          .user_ctx = (void *)(uintptr_t)API_ROUTE_RPC },
        { .uri = "/api/screenshot", .method = HTTP_GET, .handler = api_handler,
          .user_ctx = (void *)(uintptr_t)API_ROUTE_SCREENSHOT },
        { .uri = "/api/mcp", .method = HTTP_POST, .handler = api_handler,
          .user_ctx = (void *)(uintptr_t)API_ROUTE_MCP },
        { .uri = "/api/audit.jsonl", .method = HTTP_GET,
          .handler = api_audit_export_handler, .user_ctx = NULL },
        { .uri = "/api/display/card", .method = HTTP_POST,
          .handler = api_display_card_handler, .user_ctx = NULL },
        { .uri = "/api/display/card", .method = HTTP_GET,
          .handler = api_display_card_get_handler, .user_ctx = NULL },
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); ++i) {
        err = httpd_register_uri_handler(server, &routes[i]);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}
