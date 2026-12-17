#!/usr/bin/env python3
from pathlib import Path
import json
import os
import re
import subprocess
import tempfile

component = Path(__file__).resolve().parents[1]
repo = component.parents[1]
source = (component / "api_http.c").read_text()
header = (component / "api_server.h").read_text()


def between(start, end):
    return source[source.index(start):source.index(end)]


defines = "\n".join(re.findall(
    r"^#define API_(?:QUEUE_LENGTH|TASK_STACK|TASK_PRIORITY|BODY_TIMEOUT_US|"
    r"BUSY_RETRY_AFTER_SECONDS) .+$", source, re.M))
defines += "\n" + re.search(r"^#define API_BODY_MAX .+$", header, re.M)[0]
types = between("typedef enum {", "static const char *TAG")
headers = between("static const char *status_line(", "void api_send_json(")
error = between("static jetkvm_api_error_t make_error(", "static bool add_pointer(")
free_job = between("static void free_job(", "static void run_job(")
admission = between("static bool ensure_task(", "esp_err_t api_server_register(")

stubs = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/types.h>
#include "jetkvm_api_core.h"
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM -2
#define ESP_ERR_HTTPD_RESULT_TRUNC -3
#define HTTPD_SOCK_ERR_TIMEOUT -4
#define HTTPD_RESP_USE_STRLEN -1
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
#define pdTRUE 1
#define pdPASS 1
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))
typedef struct {
    const char *status, *type, *retry, *cache, *nosniff;
    char body[512];
    unsigned sends, begins, completes;
} response_t;
typedef struct {
    void *user_ctx;
    size_t content_len;
    response_t *response;
    bool async;
} httpd_req_t;
static unsigned alloc_calls, live_allocs, fail_alloc, starts;
static unsigned queue_count;
static bool fail_start, fail_async, fail_header, fail_send, reject_auth;
static bool s_task_running;
static int s_queue, s_lock;
static void *queued[8];
static void *jetkvm_memory_policy_control_alloc(size_t size)
{
    if (++alloc_calls == fail_alloc) return NULL;
    void *p = malloc(size); assert(p); ++live_allocs; return p;
}
static void jetkvm_memory_policy_control_free(void *p)
{
    if (p) { assert(live_allocs); --live_allocs; free(p); }
}
static esp_err_t httpd_resp_set_status(httpd_req_t *req, const char *value)
{ req->response->status = value; return ESP_OK; }
static esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *value)
{ req->response->type = value; return ESP_OK; }
static esp_err_t httpd_resp_set_hdr(httpd_req_t *req, const char *key, const char *value)
{
    if (!strcmp(key, "Retry-After")) {
        if (fail_header) return ESP_FAIL;
        req->response->retry = value;
    } else if (!strcmp(key, "Cache-Control")) req->response->cache = value;
    else if (!strcmp(key, "X-Content-Type-Options")) req->response->nosniff = value;
    return ESP_OK;
}
static esp_err_t httpd_resp_send(httpd_req_t *req, const char *body, ssize_t size)
{
    response_t *r = req->response;
    if (r->retry) assert(!strcmp(r->retry, "30"));
    if (size == HTTPD_RESP_USE_STRLEN) size = (ssize_t)strlen(body);
    assert(size >= 0 && (size_t)size < sizeof(r->body));
    memcpy(r->body, body, (size_t)size); r->body[size] = '\0'; ++r->sends;
    return fail_send ? ESP_FAIL : ESP_OK;
}
static esp_err_t httpd_req_async_handler_begin(httpd_req_t *req, httpd_req_t **out)
{
    if (fail_async) return ESP_ERR_NO_MEM;
    *out = malloc(sizeof(**out)); assert(*out);
    **out = *req; (*out)->async = true; ++req->response->begins; return ESP_OK;
}
static esp_err_t httpd_req_async_handler_complete(httpd_req_t *req)
{
    assert(req->async && req->response->begins == 1 && req->response->completes == 0);
    ++req->response->completes; free(req); return ESP_OK;
}
static size_t httpd_req_get_hdr_value_len(httpd_req_t *req, const char *key)
{ (void)req; (void)key; return 0; }
static esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *req, const char *key,
                                           char *out, size_t size)
{ (void)req; (void)key; (void)out; (void)size; assert(false); return ESP_FAIL; }
static int httpd_req_to_sockfd(httpd_req_t *req) { (void)req; return 0; }
static void webrtc_activity_add_api_rx(size_t bytes) { (void)bytes; }
static void webrtc_activity_record_auth_denied(uint64_t now_ms, int64_t unix_sec,
    const char *kind, uint16_t status, const char *source, const char *peer,
    const char *h_agent, const char *h_model, const char *h_ua, const char *action)
{
    (void)now_ms; (void)unix_sec; (void)kind; (void)status; (void)source;
    (void)peer; (void)h_agent; (void)h_model; (void)h_ua; (void)action;
}
static bool jetkvm_access_socket_through_tailscale(int fd) { (void)fd; return false; }
static esp_err_t jetkvm_access_check_host(httpd_req_t *req) { (void)req; return ESP_OK; }
static esp_err_t jetkvm_access_rejection_result(httpd_req_t *req) { (void)req; return ESP_FAIL; }
static bool jetkvm_api_authenticate(const char *value, jetkvm_api_identity_t *identity,
                                   jetkvm_api_error_t *error)
{
    (void)value; memset(identity, 0, sizeof(*identity));
    *error = (jetkvm_api_error_t){ .status = 401, .code = -32001 };
    return !reject_auth;
}
static size_t httpd_req_get_url_query_len(httpd_req_t *req) { (void)req; return 0; }
static esp_err_t httpd_req_get_url_query_str(httpd_req_t *req, char *out, size_t size)
{ (void)req; (void)out; (void)size; return ESP_FAIL; }
static esp_err_t httpd_query_key_value(const char *query, const char *key, char *out, size_t size)
{ (void)query; (void)key; (void)out; (void)size; return ESP_FAIL; }
static const char request_body[] = "{\"jsonrpc\":\"2.0\",\"id\":17,\"method\":\"getDeviceID\"}";
static int httpd_req_recv(httpd_req_t *req, char *out, size_t size)
{ assert(size == req->content_len); memcpy(out, request_body, size); return (int)size; }
static int64_t esp_timer_get_time(void) { return 1; }
static int xQueueSend(int queue, const void *item, unsigned wait);
static int xQueueReceive(int queue, void *item, unsigned wait)
{
    (void)queue; assert(wait == 0);
    if (!queue_count) return 0;
    *(void **)item = queued[0];
    memmove(queued, queued + 1, --queue_count * sizeof(queued[0])); return pdTRUE;
}
static void api_task(void *arg) { (void)arg; assert(false); }
static int xTaskCreateWithCaps(void (*task)(void *), const char *name, unsigned stack,
                              void *arg, int priority, void *handle, int caps)
{
    assert(task == api_task); (void)name; (void)stack; (void)arg;
    (void)priority; (void)handle; (void)caps; ++starts; return fail_start ? 0 : pdPASS;
}
'''

support = r'''
static int xQueueSend(int queue, const void *item, unsigned wait)
{
    (void)queue; assert(wait == 0);
    if (queue_count == API_QUEUE_LENGTH) return 0;
    queued[queue_count++] = *(void *const *)item; return pdTRUE;
}
static void api_send_error(httpd_req_t *req, const void *id,
                           const jetkvm_api_error_t *error, void *call)
{
    (void)id; (void)call; api_set_json_headers(req, error->status);
    (void)httpd_resp_send(req, "{}", 2);
}
'''

tests = r'''
static void reset(void)
{
    assert(!live_allocs && !queue_count);
    alloc_calls = fail_alloc = starts = 0;
    fail_start = fail_async = fail_header = fail_send = reject_auth = s_task_running = false;
}
static esp_err_t request(api_route_t route, response_t *response)
{
    httpd_req_t req = {.user_ctx = (void *)(uintptr_t)route, .response = response,
        .content_len = route == API_ROUTE_SCREENSHOT ? 0 : sizeof(request_body) - 1};
    return api_handler(&req);
}
static void drain(void)
{
    api_job_t *job;
    while (xQueueReceive(s_queue, &job, 0) == pdTRUE) {
        assert(job->req->response->sends == 0 && !job->req->response->retry);
        assert(job->body_size == (job->route == API_ROUTE_SCREENSHOT ? 0 : sizeof(request_body) - 1));
        (void)httpd_req_async_handler_complete(job->req); free_job(job);
    }
}
static void busy(api_route_t route, bool worker_failure, bool header_failure, bool send_failure)
{
    reset();
    response_t accepted[API_QUEUE_LENGTH] = {0}, rejected = {0}, later = {0};
    if (!worker_failure) {
        for (unsigned i = 0; i < API_QUEUE_LENGTH; ++i) {
            assert(request(route, &accepted[i]) == ESP_OK);
            assert(accepted[i].begins == 1 && !accepted[i].completes && !accepted[i].sends);
        }
        assert(starts == 1 && s_task_running);
    }
    const unsigned saved_allocs = live_allocs, saved_calls = alloc_calls;
    fail_start = worker_failure; fail_header = header_failure; fail_send = send_failure;
    fail_alloc = saved_calls + (route == API_ROUTE_SCREENSHOT ? 2 : 3);
    assert(request(route, &rejected) == ESP_OK);
    assert(alloc_calls == fail_alloc - 1 && live_allocs == saved_allocs);
    assert(queue_count == (worker_failure ? 0 : API_QUEUE_LENGTH));
    assert(starts == 1 && s_task_running == !worker_failure);
    assert(rejected.begins == 1 && rejected.completes == 1 && rejected.sends == 1);
    assert(!strcmp(rejected.status, "503 Service Unavailable"));
    assert(!strcmp(rejected.type, "application/json"));
    assert(!strcmp(rejected.cache, "no-store") && !strcmp(rejected.nosniff, "nosniff"));
    assert(header_failure ? !rejected.retry : rejected.retry && !strcmp(rejected.retry, "30"));
    puts(rejected.body);
    drain();
    fail_start = fail_header = fail_send = false; fail_alloc = 0;
    assert(request(route, &later) == ESP_OK);
    assert(!later.retry && !later.sends && later.begins == 1 && !later.completes);
    drain();
    assert(later.completes == 1 && !live_allocs);
}
static void other_failures(api_route_t route)
{
    for (unsigned mode = 0; mode < 4; ++mode) {
        reset(); response_t response = {0};
        reject_auth = mode == 0; fail_alloc = mode == 1 ? 1 : mode == 2 ? 2 : 0;
        fail_async = mode == 3;
        esp_err_t result = request(route, &response);
        if (mode == 2 && route == API_ROUTE_SCREENSHOT) {
            assert(result == ESP_OK && queue_count == 1); drain();
        } else {
            assert(!queue_count && !starts && !response.begins && !response.completes);
            if (mode < 2) {
                assert(result == ESP_OK && response.sends == 1);
                assert(!strcmp(response.status, mode == 0 ? "401 Unauthorized" : "503 Service Unavailable"));
            } else assert(result == ESP_ERR_NO_MEM && !response.sends);
        }
        assert(!response.retry && !live_allocs);
    }
}
int main(void)
{
    for (api_route_t route = API_ROUTE_RPC; route <= API_ROUTE_MCP; ++route) {
        for (unsigned flags = 0; flags < 8; ++flags)
            busy(route, flags & 1, flags & 2, flags & 4);
        other_failures(route);
    }
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    harness = path / "busy.c"
    harness.write_text("\n".join((stubs, defines, types, headers, support,
                                   error, free_job, admission, tests)))
    binary = path / "busy"
    subprocess.run([
        "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        "-I" + str(repo / "components/jetkvm_api/include"),
        str(harness), "-o", str(binary),
    ], check=True)
    environment = dict(os.environ, ASAN_OPTIONS="detect_stack_use_after_return=1")
    result = subprocess.run([str(binary)], capture_output=True,
                            text=True, env=environment)
    assert result.returncode == 0, result.stderr
    bodies = result.stdout.splitlines()
    assert len(bodies) == 24, bodies
    for body in bodies:
        assert json.loads(body) == {
            "jsonrpc": "2.0", "id": None,
            "error": {
                "code": -32603,
                "message": "The JetKVM is busy with other API calls. Try again.",
                "data": {"retry_after": 30},
            },
        }, body
print("API busy: retry hints, queue/task rejection, request ownership and unrelated errors: PASS")
