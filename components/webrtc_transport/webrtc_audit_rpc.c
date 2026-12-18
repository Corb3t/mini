/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include "webrtc_audit_rpc.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "jetkvm_memory_policy.h"
#include "jetkvm_virtual_media.h"
#include "webrtc_activity.h"
#include "webrtc_transport_private.h"

static bool str_contains_ci(const char *haystack, const char *needle)
{
    if (needle == NULL || needle[0] == '\0') {
        return true;
    }
    if (haystack == NULL || haystack[0] == '\0') {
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

static bool add_event_json(cJSON *arr,
                           const webrtc_transport_activity_event_t *ev)
{
    cJSON *item = cJSON_CreateObject();
    if (!item) {
        return false;
    }
    bool ok =
        cJSON_AddNumberToObject(item, "seq", (double)ev->seq) &&
        cJSON_AddNumberToObject(item, "ageMs", (double)ev->age_ms) &&
        cJSON_AddNumberToObject(item, "unixSec", (double)ev->unix_sec) &&
        cJSON_AddBoolToObject(item, "active", ev->active) &&
        cJSON_AddBoolToObject(item, "inFlight", ev->in_flight) &&
        cJSON_AddBoolToObject(item, "persisted", ev->from_sd) &&
        cJSON_AddStringToObject(item, "kind", ev->kind) &&
        cJSON_AddStringToObject(item, "actorType", ev->actor_type) &&
        cJSON_AddStringToObject(item, "outcome", ev->outcome) &&
        cJSON_AddNumberToObject(item, "status", (double)ev->status) &&
        cJSON_AddNumberToObject(item, "durMs", (double)ev->dur_ms) &&
        cJSON_AddNumberToObject(item, "reqBytes", (double)ev->req_bytes) &&
        cJSON_AddNumberToObject(item, "respBytes", (double)ev->resp_bytes) &&
        cJSON_AddNumberToObject(item, "dropped", (double)ev->dropped_before) &&
        cJSON_AddStringToObject(item, "token", ev->token) &&
        cJSON_AddStringToObject(item, "agent", ev->agent) &&
        cJSON_AddStringToObject(item, "model", ev->model) &&
        cJSON_AddStringToObject(item, "client", ev->client) &&
        cJSON_AddStringToObject(item, "mcpClient", ev->mcp_client) &&
        cJSON_AddStringToObject(item, "role", ev->role) &&
        cJSON_AddStringToObject(item, "source", ev->source) &&
        cJSON_AddStringToObject(item, "peer", ev->peer) &&
        cJSON_AddStringToObject(item, "tool", ev->tool) &&
        cJSON_AddStringToObject(item, "target", ev->target) &&
        cJSON_AddBoolToObject(item, "input", ev->is_input) &&
        cJSON_AddStringToObject(item, "action", ev->action) &&
        cJSON_AddStringToObject(item, "prevHash", ev->prev_hash) &&
        cJSON_AddStringToObject(item, "hash", ev->hash);
    if (!ok) {
        cJSON_Delete(item);
        return false;
    }
    cJSON_AddItemToArray(arr, item);
    return true;
}

static bool populate_common_summary(cJSON *result,
                                    const webrtc_transport_activity_snapshot_t *snap,
                                    bool include_events,
                                    bool is_admin)
{
    cJSON *viewer = cJSON_AddObjectToObject(result, "viewer");
    cJSON *network = cJSON_AddObjectToObject(result, "network");
    cJSON *audit = cJSON_AddObjectToObject(result, "storageAudit");
    cJSON *totals = cJSON_AddObjectToObject(result, "totals");
    cJSON *actors = cJSON_AddArrayToObject(result, "actors");
    cJSON *s60s = cJSON_AddArrayToObject(result, "series60s");
    cJSON *s60m = cJSON_AddArrayToObject(result, "series60m");
    if (!viewer || !network || !audit || !totals || !actors || !s60s || !s60m) {
        return false;
    }
    if (!cJSON_AddBoolToObject(viewer, "connected", snap->viewer_connected) ||
        !cJSON_AddStringToObject(viewer, "source", snap->viewer_source) ||
        !cJSON_AddStringToObject(viewer, "peer",
                                 is_admin ? snap->viewer_peer : "") ||
        !cJSON_AddNumberToObject(viewer, "connectedMs",
                                 (double)snap->viewer_connected_ms)) {
        return false;
    }
    if (!cJSON_AddNumberToObject(network, "txBps", (double)snap->tx_bps) ||
        !cJSON_AddNumberToObject(network, "rxBps", (double)snap->rx_bps) ||
        !cJSON_AddNumberToObject(network, "udpTxBps", (double)snap->udp_tx_bps) ||
        !cJSON_AddNumberToObject(network, "udpRxBps", (double)snap->udp_rx_bps) ||
        !cJSON_AddNumberToObject(network, "apiTxBps", (double)snap->api_tx_bps) ||
        !cJSON_AddNumberToObject(network, "apiRxBps", (double)snap->api_rx_bps) ||
        !cJSON_AddNumberToObject(network, "udpTxBytes",
                                 (double)snap->udp_tx_bytes) ||
        !cJSON_AddNumberToObject(network, "udpRxBytes",
                                 (double)snap->udp_rx_bytes) ||
        !cJSON_AddNumberToObject(network, "apiTxBytes",
                                 (double)snap->api_tx_bytes) ||
        !cJSON_AddNumberToObject(network, "apiRxBytes",
                                 (double)snap->api_rx_bytes)) {
        return false;
    }
    if (!cJSON_AddBoolToObject(audit, "cardAvailable", snap->sd_card_available) ||
        !cJSON_AddBoolToObject(audit, "enabled", snap->sd_card_available) ||
        !cJSON_AddNumberToObject(audit, "fileBytes", (double)snap->sd_file_bytes) ||
        !cJSON_AddNumberToObject(audit, "flushedLines",
                                 (double)snap->sd_flushed_lines) ||
        !cJSON_AddNumberToObject(audit, "pendingBytes",
                                 (double)snap->sd_pending_bytes) ||
        !cJSON_AddNumberToObject(audit, "segments", (double)snap->sd_segments) ||
        !cJSON_AddNumberToObject(audit, "headSeq", (double)snap->head_seq) ||
        !cJSON_AddStringToObject(audit, "headHash", snap->head_hash) ||
        !cJSON_AddNumberToObject(audit, "droppedLines",
                                 (double)snap->totals.dropped_audit_lines) ||
        !cJSON_AddStringToObject(audit, "path", "/jetkvm/audit/activity.jsonl")) {
        return false;
    }
    if (!cJSON_AddNumberToObject(totals, "personSessions",
                                 (double)snap->totals.person_sessions) ||
        !cJSON_AddNumberToObject(totals, "personControlTakes",
                                 (double)snap->totals.person_control_takes) ||
        !cJSON_AddNumberToObject(totals, "agentCalls",
                                 (double)snap->totals.agent_calls) ||
        !cJSON_AddNumberToObject(totals, "agentViewCalls",
                                 (double)snap->totals.agent_view_calls) ||
        !cJSON_AddNumberToObject(totals, "agentInputCalls",
                                 (double)snap->totals.agent_input_calls) ||
        !cJSON_AddNumberToObject(totals, "deniedCalls",
                                 (double)snap->totals.denied_calls) ||
        !cJSON_AddNumberToObject(totals, "busyCalls",
                                 (double)snap->totals.busy_calls) ||
        !cJSON_AddNumberToObject(totals, "errorCalls",
                                 (double)snap->totals.error_calls) ||
        !cJSON_AddNumberToObject(totals, "authDeniedTotal",
                                 (double)snap->totals.auth_denied_total) ||
        !cJSON_AddNumberToObject(totals, "droppedAuditLines",
                                 (double)snap->totals.dropped_audit_lines)) {
        return false;
    }

    for (size_t i = 0U; i < snap->actor_count; ++i) {
        const webrtc_transport_activity_actor_stats_t *a = &snap->actors[i];
        cJSON *obj = cJSON_CreateObject();
        if (!obj) {
            return false;
        }
        uint32_t avg_dur = a->calls > 0U ? (uint32_t)(a->total_dur_ms / a->calls) : 0U;
        const char *shown_agent =
            (!is_admin && a->token[0] != '\0' && strcmp(a->agent, a->token) == 0) ?
                "API client" :
                a->agent;
        bool ok =
            cJSON_AddStringToObject(obj, "actorType", a->actor_type) &&
            cJSON_AddStringToObject(obj, "agent", shown_agent) &&
            cJSON_AddStringToObject(obj, "model", a->model) &&
            cJSON_AddStringToObject(obj, "token", is_admin ? a->token : "") &&
            cJSON_AddStringToObject(obj, "role", a->role) &&
            cJSON_AddStringToObject(obj, "source", a->source) &&
            cJSON_AddNumberToObject(obj, "calls", (double)a->calls) &&
            cJSON_AddNumberToObject(obj, "ok", (double)a->ok_calls) &&
            cJSON_AddNumberToObject(obj, "denied", (double)a->denied_calls) &&
            cJSON_AddNumberToObject(obj, "errors", (double)a->error_calls) &&
            cJSON_AddNumberToObject(obj, "inputCalls", (double)a->input_calls) &&
            cJSON_AddNumberToObject(obj, "viewCalls", (double)a->view_calls) &&
            cJSON_AddNumberToObject(obj, "reqBytes", (double)a->req_bytes) &&
            cJSON_AddNumberToObject(obj, "respBytes", (double)a->resp_bytes) &&
            cJSON_AddNumberToObject(obj, "avgDurMs", (double)avg_dur) &&
            cJSON_AddNumberToObject(obj, "maxDurMs", (double)a->max_dur_ms) &&
            cJSON_AddNumberToObject(obj, "lastUnixSec", (double)a->last_unix_sec);
        if (!ok) {
            cJSON_Delete(obj);
            return false;
        }
        cJSON_AddItemToArray(actors, obj);
    }

    for (size_t i = 0U; i < snap->series_60s_count; ++i) {
        cJSON *pt = cJSON_CreateArray();
        if (!pt) {
            return false;
        }
        cJSON_AddItemToArray(pt, cJSON_CreateNumber((double)snap->series_60s[i].tx_bps));
        cJSON_AddItemToArray(pt, cJSON_CreateNumber((double)snap->series_60s[i].rx_bps));
        cJSON_AddItemToArray(pt, cJSON_CreateNumber((double)snap->series_60s[i].api_tx_bps));
        cJSON_AddItemToArray(pt, cJSON_CreateNumber((double)snap->series_60s[i].api_rx_bps));
        cJSON_AddItemToArray(s60s, pt);
    }

    for (size_t i = 0U; i < snap->series_60m_count; ++i) {
        const webrtc_transport_net_minute_t *m = &snap->series_60m[i];
        cJSON *obj = cJSON_CreateObject();
        if (!obj) {
            return false;
        }
        bool ok =
            cJSON_AddNumberToObject(obj, "ts", (double)m->unix_sec) &&
            cJSON_AddNumberToObject(obj, "udpTxBytes", (double)m->udp_tx_bytes) &&
            cJSON_AddNumberToObject(obj, "udpRxBytes", (double)m->udp_rx_bytes) &&
            cJSON_AddNumberToObject(obj, "apiTxBytes", (double)m->api_tx_bytes) &&
            cJSON_AddNumberToObject(obj, "apiRxBytes", (double)m->api_rx_bytes) &&
            cJSON_AddNumberToObject(obj, "mcpCalls", (double)m->mcp_calls) &&
            cJSON_AddNumberToObject(obj, "deniedCalls", (double)m->denied_calls) &&
            cJSON_AddNumberToObject(obj, "peakTxBps", (double)m->peak_tx_bps) &&
            cJSON_AddNumberToObject(obj, "peakRxBps", (double)m->peak_rx_bps);
        if (!ok) {
            cJSON_Delete(obj);
            return false;
        }
        cJSON_AddItemToArray(s60m, obj);
    }

    if (include_events) {
        cJSON *agents = cJSON_AddArrayToObject(result, "agents");
        if (!agents) {
            return false;
        }
        for (size_t i = 0U; i < snap->event_count; ++i) {
            if (!add_event_json(agents, &snap->events[i])) {
                return false;
            }
        }
    }
    return true;
}

static bool populate_lite_activity_json(
    cJSON *result, const webrtc_transport_activity_summary_t *sum,
    bool is_admin)
{
    cJSON *viewer = cJSON_AddObjectToObject(result, "viewer");
    cJSON *network = cJSON_AddObjectToObject(result, "network");
    cJSON *audit = cJSON_AddObjectToObject(result, "storageAudit");
    cJSON *agents = cJSON_AddArrayToObject(result, "agents");
    if (!viewer || !network || !audit || !agents) {
        return false;
    }
    if (!cJSON_AddBoolToObject(viewer, "connected", sum->viewer_connected) ||
        !cJSON_AddStringToObject(viewer, "source", sum->viewer_source) ||
        !cJSON_AddStringToObject(viewer, "peer",
                                 is_admin ? sum->viewer_peer : "") ||
        !cJSON_AddNumberToObject(viewer, "connectedMs",
                                 (double)sum->viewer_connected_ms)) {
        return false;
    }
    if (!cJSON_AddNumberToObject(network, "txBps", (double)sum->tx_bps) ||
        !cJSON_AddNumberToObject(network, "rxBps", (double)sum->rx_bps)) {
        return false;
    }
    if (!cJSON_AddBoolToObject(audit, "cardAvailable", sum->sd_card_available) ||
        !cJSON_AddBoolToObject(audit, "enabled", sum->sd_card_available) ||
        !cJSON_AddNumberToObject(audit, "fileBytes",
                                 (double)sum->sd_file_bytes)) {
        return false;
    }
    if (!cJSON_AddNumberToObject(result, "agentCalls",
                                 (double)sum->agent_calls) ||
        !cJSON_AddNumberToObject(result, "agentInputCalls",
                                 (double)sum->agent_input_calls)) {
        return false;
    }
    if (sum->has_last_agent) {
        const char *shown_last =
            (!is_admin && sum->last_agent_is_token) ? "API client" :
                                                      sum->last_agent;
        if (!cJSON_AddStringToObject(result, "lastAgent", shown_last) ||
            !cJSON_AddStringToObject(result, "lastModel", sum->last_model)) {
            return false;
        }
    }
    size_t count = sum->active_actor_count;
    if (count > WEBRTC_ACTIVITY_SUMMARY_ACTORS_MAX) {
        count = WEBRTC_ACTIVITY_SUMMARY_ACTORS_MAX;
    }
    for (size_t i = 0U; i < count; ++i) {
        const webrtc_transport_active_actor_t *a = &sum->active_actors[i];
        const char *shown_ag =
            (!is_admin && a->agent_is_token) ? "API client" : a->agent;
        cJSON *item = cJSON_CreateObject();
        if (!item) {
            return false;
        }
        bool ok = cJSON_AddNumberToObject(item, "seq", (double)a->seq) &&
                  cJSON_AddNumberToObject(item, "ageMs", 0) &&
                  cJSON_AddNumberToObject(item, "unixSec", 0) &&
                  cJSON_AddBoolToObject(item, "active", true) &&
                  cJSON_AddBoolToObject(item, "inFlight", a->in_flight) &&
                  cJSON_AddBoolToObject(item, "input", a->is_input) &&
                  cJSON_AddStringToObject(item, "role", a->role) &&
                  cJSON_AddStringToObject(item, "agent", shown_ag) &&
                  cJSON_AddStringToObject(item, "model", a->model) &&
                  cJSON_AddStringToObject(item, "token", "") &&
                  cJSON_AddStringToObject(item, "client", "mcp") &&
                  cJSON_AddStringToObject(item, "action", a->action);
        if (!ok) {
            cJSON_Delete(item);
            return false;
        }
        cJSON_AddItemToArray(agents, item);
    }
    return true;
}

bool webrtc_audit_build_activity_state_json(const cJSON *params, cJSON *result,
                                            void *auth_ctx)
{
    if (result == NULL) {
        return false;
    }
    bool peer_lite_only = (auth_ctx == WEBRTC_AUDIT_CTX_PEER_LITE_ONLY);
    bool is_admin = (auth_ctx == WEBRTC_AUDIT_CTX_ADMIN) || peer_lite_only;
    bool lite_param =
        cJSON_IsObject(params) &&
        cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(params, "lite"));
    if (peer_lite_only && !lite_param) {
        return false;
    }
    webrtc_transport_sync_viewer_activity();
    bool lite = lite_param || !is_admin;
    if (lite) {
        webrtc_transport_activity_summary_t sum;
        webrtc_transport_get_activity_summary(&sum);
        return populate_lite_activity_json(result, &sum, is_admin);
    }
    webrtc_transport_activity_snapshot_t *snap =
        jetkvm_memory_policy_control_alloc(sizeof(*snap));
    if (snap == NULL) {
        return false;
    }
    webrtc_transport_get_activity_snapshot(snap);
    bool ok = populate_common_summary(result, snap, true, true);
    jetkvm_memory_policy_control_free(snap);
    return ok;
}

bool webrtc_audit_build_network_summary_json(cJSON *result, bool is_admin)
{
    if (result == NULL) {
        return false;
    }
    webrtc_transport_sync_viewer_activity();
    webrtc_transport_activity_snapshot_t *snap =
        jetkvm_memory_policy_control_alloc(sizeof(*snap));
    if (snap == NULL) {
        return false;
    }
    webrtc_transport_get_activity_snapshot(snap);
    bool ok = populate_common_summary(result, snap, false, is_admin);
    jetkvm_memory_policy_control_free(snap);
    return ok;
}

static bool event_matches_filter(const webrtc_transport_activity_event_t *ev,
                                 const char *actor_type,
                                 const char *outcome,
                                 const char *mode,
                                 const char *query,
                                 uint32_t before_seq)
{
    if (before_seq > 0U && ev->seq >= before_seq) {
        return false;
    }
    if (actor_type != NULL && actor_type[0] != '\0' &&
        strcmp(actor_type, "all") != 0 &&
        strcmp(ev->actor_type, actor_type) != 0) {
        return false;
    }
    if (outcome != NULL && outcome[0] != '\0' &&
        strcmp(outcome, "all") != 0 &&
        strcmp(ev->outcome, outcome) != 0) {
        return false;
    }
    if (mode != NULL && mode[0] != '\0' && strcmp(mode, "all") != 0) {
        if (strcmp(mode, "input") == 0 && !ev->is_input) {
            return false;
        }
        if (strcmp(mode, "view") == 0 && ev->is_input) {
            return false;
        }
    }
    if (query != NULL && query[0] != '\0') {
        if (!str_contains_ci(ev->agent, query) &&
            !str_contains_ci(ev->model, query) &&
            !str_contains_ci(ev->token, query) &&
            !str_contains_ci(ev->tool, query) &&
            !str_contains_ci(ev->target, query) &&
            !str_contains_ci(ev->peer, query) &&
            !str_contains_ci(ev->action, query) &&
            !str_contains_ci(ev->hash, query)) {
            return false;
        }
    }
    return true;
}

bool webrtc_audit_build_ledger_json(const cJSON *params, cJSON *result)
{
    if (result == NULL) {
        return false;
    }
    const char *actor_type = NULL;
    const char *outcome = NULL;
    const char *mode = NULL;
    const char *query = NULL;
    uint32_t before_seq = 0U;
    uint32_t limit = 80U;
    bool verify_chain = true;

    if (cJSON_IsObject(params)) {
        const cJSON *v;
        v = cJSON_GetObjectItemCaseSensitive(params, "actorType");
        if (!cJSON_IsString(v)) {
            v = cJSON_GetObjectItemCaseSensitive(params, "actor_type");
        }
        if (cJSON_IsString(v)) {
            actor_type = v->valuestring;
        }
        v = cJSON_GetObjectItemCaseSensitive(params, "outcome");
        if (cJSON_IsString(v)) {
            outcome = v->valuestring;
        }
        v = cJSON_GetObjectItemCaseSensitive(params, "mode");
        if (cJSON_IsString(v)) {
            mode = v->valuestring;
        }
        v = cJSON_GetObjectItemCaseSensitive(params, "query");
        if (cJSON_IsString(v)) {
            query = v->valuestring;
        }
        v = cJSON_GetObjectItemCaseSensitive(params, "beforeSeq");
        if (!cJSON_IsNumber(v)) {
            v = cJSON_GetObjectItemCaseSensitive(params, "before_seq");
        }
        if (cJSON_IsNumber(v) && v->valuedouble > 0.0) {
            before_seq = (uint32_t)v->valuedouble;
        }
        v = cJSON_GetObjectItemCaseSensitive(params, "limit");
        if (cJSON_IsNumber(v)) {
            int n = (int)v->valuedouble;
            if (n < 1) {
                n = 1;
            }
            if (n > 120) {
                n = 120;
            }
            limit = (uint32_t)n;
        }
        v = cJSON_GetObjectItemCaseSensitive(params, "verifyChain");
        if (!cJSON_IsBool(v)) {
            v = cJSON_GetObjectItemCaseSensitive(params, "verify_chain");
        }
        if (cJSON_IsBool(v)) {
            verify_chain = cJSON_IsTrue(v);
        }
    }

    webrtc_transport_activity_snapshot_t *snap =
        jetkvm_memory_policy_control_alloc(sizeof(*snap));
    if (snap == NULL) {
        return false;
    }

    webrtc_transport_get_activity_snapshot(snap);

    bool card_available = snap->sd_card_available;
    uint64_t seg0_bytes = snap->sd_file_bytes;
    uint8_t seg_count = snap->sd_segments;
    size_t sd_len = 0U;
    bool read_error = false;
    webrtc_transport_chain_status_t chain_st = { .chain_intact = true };
    char *sd_buf = NULL;

    bool has_filter =
        (actor_type != NULL && actor_type[0] != '\0' &&
         strcmp(actor_type, "all") != 0) ||
        (outcome != NULL && outcome[0] != '\0' &&
         strcmp(outcome, "all") != 0) ||
        (mode != NULL && mode[0] != '\0' && strcmp(mode, "all") != 0) ||
        (query != NULL && query[0] != '\0');
    bool need_sd =
        verify_chain || has_filter || before_seq > 0U || snap->event_count <= limit;
    if (need_sd) {
        sd_buf = jetkvm_memory_policy_control_alloc(32768U);
        if (sd_buf == NULL) {
            jetkvm_memory_policy_control_free(snap);
            return false;
        }
        esp_err_t rerr = jetkvm_virtual_media_read_audit_segment(
            0U, JETKVM_AUDIT_OFFSET_TAIL, sd_buf, 32768U, &sd_len, &seg0_bytes,
            &seg_count, &card_available);
        if (rerr == ESP_OK && card_available) {
            webrtc_activity_set_sd_status(true, seg0_bytes, seg_count);
        } else if (rerr == ESP_ERR_NOT_FOUND && !card_available) {
            webrtc_activity_notify_sd_removed();
        } else if (rerr != ESP_OK && rerr != ESP_ERR_NOT_FOUND) {
            read_error = true;
            chain_st.chain_intact = false;
        }
        if (verify_chain && !read_error && sd_len > 0U) {
            const char *expected_prev =
                (seg_count <= 1U && seg0_bytes < 32768U) ?
                    "0000000000000000000000000000000000000000000000000000000000000000" :
                    NULL;
            webrtc_activity_verify_jsonl(sd_buf, sd_len, expected_prev,
                                         &chain_st);
        }
    }

    cJSON *chain_obj = cJSON_AddObjectToObject(result, "chain");
    cJSON *events_arr = cJSON_AddArrayToObject(result, "events");
    bool ok = chain_obj != NULL && events_arr != NULL;
    if (ok) {
        ok = cJSON_AddBoolToObject(chain_obj, "cardAvailable", card_available) &&
             cJSON_AddBoolToObject(chain_obj, "readError", read_error) &&
             cJSON_AddBoolToObject(chain_obj, "chainIntact",
                                   chain_st.chain_intact) &&
             cJSON_AddNumberToObject(chain_obj, "verifiedLines",
                                     (double)chain_st.verified_lines) &&
             cJSON_AddNumberToObject(chain_obj, "v1Lines",
                                     (double)chain_st.v1_lines) &&
             cJSON_AddNumberToObject(chain_obj, "brokenSeq",
                                     (double)chain_st.broken_seq) &&
             cJSON_AddNumberToObject(chain_obj, "firstSeq",
                                     (double)chain_st.first_seq) &&
             cJSON_AddNumberToObject(chain_obj, "headSeq",
                                     (double)(chain_st.last_seq > 0U ?
                                                  chain_st.last_seq :
                                                  snap->head_seq)) &&
             cJSON_AddStringToObject(
                 chain_obj, "headHash",
                 chain_st.head_hash[0] != '\0' ? chain_st.head_hash :
                                                 snap->head_hash) &&
             cJSON_AddNumberToObject(chain_obj, "fileBytes",
                                     (double)seg0_bytes) &&
             cJSON_AddNumberToObject(chain_obj, "segments",
                                     (double)seg_count) &&
             cJSON_AddNumberToObject(chain_obj, "droppedLines",
                                     (double)snap->totals.dropped_audit_lines) &&
             cJSON_AddNumberToObject(chain_obj, "authDeniedTotal",
                                     (double)snap->totals.auth_denied_total);
    }

    uint32_t added = 0U;
    uint32_t last_added_seq = 0U;
    bool has_more = false;
    uint32_t ram_seqs[WEBRTC_ACTIVITY_RING_CAP];
    size_t ram_seq_count = 0U;

    if (ok) {
        for (size_t i = 0U; i < snap->event_count; ++i) {
            const webrtc_transport_activity_event_t *ev = &snap->events[i];
            if (ev->from_sd && sd_len > 0U) {
                continue;
            }
            if (!event_matches_filter(ev, actor_type, outcome, mode, query,
                                      before_seq)) {
                continue;
            }
            if (added >= limit) {
                has_more = true;
                break;
            }
            if (!add_event_json(events_arr, ev)) {
                ok = false;
                break;
            }
            if (ev->seq > 0U) {
                if (ram_seq_count < WEBRTC_ACTIVITY_RING_CAP) {
                    ram_seqs[ram_seq_count++] = ev->seq;
                }
                if (last_added_seq == 0U || ev->seq < last_added_seq) {
                    last_added_seq = ev->seq;
                }
            }
            ++added;
        }
    }

    if (ok && sd_buf != NULL && sd_len > 0U) {
        size_t scan = sd_len;
        while (scan > 0U) {
            while (scan > 0U &&
                   (sd_buf[scan - 1U] == '\n' || sd_buf[scan - 1U] == '\r')) {
                --scan;
            }
            if (scan == 0U) {
                break;
            }
            size_t line_end = scan;
            while (scan > 0U && sd_buf[scan - 1U] != '\n') {
                --scan;
            }
            webrtc_transport_activity_event_t ev;
            if (!webrtc_activity_parse_jsonl_line(sd_buf + scan,
                                                  line_end - scan, &ev)) {
                continue;
            }
            bool dup_ram = false;
            if (ev.seq > 0U) {
                for (size_t r = 0U; r < ram_seq_count; ++r) {
                    if (ram_seqs[r] == ev.seq) {
                        dup_ram = true;
                        break;
                    }
                }
            }
            if (dup_ram) {
                continue;
            }
            if (!event_matches_filter(&ev, actor_type, outcome, mode, query,
                                      before_seq)) {
                continue;
            }
            if (added >= limit) {
                has_more = true;
                break;
            }
            if (!add_event_json(events_arr, &ev)) {
                ok = false;
                break;
            }
            if (ev.seq > 0U &&
                (last_added_seq == 0U || ev.seq < last_added_seq)) {
                last_added_seq = ev.seq;
            }
            ++added;
        }
    }

    if (ok) {
        ok = cJSON_AddBoolToObject(result, "hasMore", has_more) &&
             cJSON_AddNumberToObject(result, "nextBeforeSeq",
                                     (double)last_added_seq);
    }

    jetkvm_memory_policy_control_free(snap);
    jetkvm_memory_policy_control_free(sd_buf);
    return ok;
}
