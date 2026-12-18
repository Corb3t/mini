/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "webrtc_activity.h"

static void test_sha256_vectors(void)
{
    char hex[WEBRTC_ACTIVITY_HASH_HEX_CAP];
    webrtc_activity_sha256_hex("", 0U, hex);
    assert(strcmp(
               hex,
               "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") ==
           0);
    webrtc_activity_sha256_hex("abc", 3U, hex);
    assert(strcmp(
               hex,
               "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") ==
           0);
}

static void test_actor_and_model_resolution(void)
{
    webrtc_activity_reset();

    webrtc_activity_note_mcp_initialize("tok1", "Antigravity\r\n", "1.0",
                                        "Gemini 3.1 Pro", 1000U);
    webrtc_activity_actor_t actor = { 0 };
    webrtc_activity_actor_input_t in = {
        .token_id = "tok1",
        .token_name = "My Token",
        .header_ua = "curl/8.7.1",
    };
    webrtc_activity_resolve_actor(&in, &actor, 1500U);
    assert(strcmp(actor.agent, "Antigravity") == 0);
    assert(strcmp(actor.mcp_client, "Antigravity") == 0);
    assert(strcmp(actor.model, "Gemini 3.1 Pro") == 0);

    in.header_agent = "  Custom\x01" "Agent ";
    in.header_model = "Claude Sonnet 4.6";
    webrtc_activity_resolve_actor(&in, &actor, 2000U);
    assert(strcmp(actor.agent, "Custom Agent") == 0);
    assert(strcmp(actor.model, "Claude Sonnet 4.6") == 0);

    in.header_agent = NULL;
    in.header_model = NULL;
    webrtc_activity_resolve_actor(&in, &actor, 2500U);
    assert(strcmp(actor.agent, "Antigravity") == 0);
    assert(strcmp(actor.model, "Claude Sonnet 4.6") == 0);

    webrtc_activity_actor_input_t ua_only = {
        .token_id = "tok2",
        .token_name = "Fallback",
        .header_ua = "Mozilla/5.0 codex-cli/0.2",
    };
    webrtc_activity_resolve_actor(&ua_only, &actor, 3000U);
    assert(strcmp(actor.agent, "Codex") == 0);
    assert(actor.model[0] == '\0');
}

static void test_ring_chain_hydration_and_tamper(void)
{
    webrtc_activity_reset();
    webrtc_transport_activity_snapshot_t *snap =
        calloc(1U, sizeof(*snap));
    assert(snap != NULL);

    webrtc_activity_record_t view_rec = {
        .now_ms = 5000U,
        .unix_sec = 1770000000LL,
        .kind = "mcp",
        .actor_type = "agent",
        .token_id = "tok_v",
        .token_name = "Antigravity View",
        .client = "mcp",
        .role = "view",
        .source = "tailscale",
        .peer = "100.67.196.26",
        .header_agent = "Antigravity",
        .header_model = "Gemini 3.1 Pro",
        .tool = "screenshot",
        .target = "full",
        .action = "Took a screenshot",
        .is_input = false,
        .in_flight = true,
    };
    uint32_t seq1 = webrtc_activity_begin_call(&view_rec, NULL);
    assert(seq1 == 1U);

    webrtc_activity_get_snapshot_at(6000U, snap);
    assert(snap->has_active_agent);
    assert(!snap->active_agent_is_input);
    assert(snap->event_count == 1U);
    assert(snap->events[0].in_flight);
    assert(snap->sd_pending_bytes == 0U);

    webrtc_activity_finish_call(seq1, 6500U, 142U, 210U, 48312U, 200U, "ok",
                                NULL, NULL, NULL);
    webrtc_activity_get_snapshot_at(7000U, snap);
    assert(!snap->events[0].in_flight);
    assert(snap->events[0].active);
    assert(snap->events[0].dur_ms == 142U);
    assert(snap->events[0].resp_bytes == 48312U);
    assert(strlen(snap->events[0].hash) == 64U);

    webrtc_activity_record_t ctrl_rec = view_rec;
    ctrl_rec.now_ms = 8000U;
    ctrl_rec.role = "control";
    ctrl_rec.tool = "type_text";
    ctrl_rec.target = "chars=12";
    ctrl_rec.action = "Typed text";
    ctrl_rec.is_input = true;
    ctrl_rec.in_flight = false;
    ctrl_rec.dur_ms = 88U;
    ctrl_rec.req_bytes = 96U;
    ctrl_rec.resp_bytes = 512U;
    uint32_t seq2 = webrtc_activity_record(&ctrl_rec, NULL);
    assert(seq2 == 2U);

    webrtc_activity_record_auth_denied(8500U, 1770000008LL, "mcp", 401U,
                                       "tailscale", "100.67.196.26", "", "",
                                       "curl/8.7", "Invalid API token");
    webrtc_activity_record_auth_denied(9000U, 1770000009LL, "mcp", 401U,
                                       "tailscale", "100.67.196.26", "", "",
                                       "curl/8.7", "Invalid API token");
    webrtc_activity_record_control(9200U, 1770000010LL, "Person took control",
                                   true);

    webrtc_activity_get_snapshot_at(9500U, snap);
    assert(snap->totals.agent_calls == 3U);
    assert(snap->totals.agent_view_calls == 2U);
    assert(snap->totals.agent_input_calls == 1U);
    assert(snap->totals.denied_calls == 2U);
    assert(snap->totals.auth_denied_total == 2U);
    assert(snap->totals.person_control_takes == 1U);

    char buf[8192];
    uint32_t lines = 0U;
    size_t pending = webrtc_activity_peek_audit(buf, sizeof(buf) - 1U, &lines);
    assert(pending > 0U);
    assert(lines == 4U);
    buf[pending] = '\0';

    webrtc_transport_chain_status_t st;
    webrtc_activity_verify_jsonl(buf, pending, NULL, &st);
    assert(st.chain_intact);
    assert(st.verified_lines == 4U);
    assert(st.first_seq == 1U);
    assert(st.last_seq == 4U);

    char tampered[8192];
    memcpy(tampered, buf, pending + 1U);
    char *hit = strstr(tampered, "chars=12");
    assert(hit != NULL);
    hit[7] = '9';
    webrtc_activity_verify_jsonl(tampered, pending, NULL, &st);
    assert(!st.chain_intact);
    assert(st.broken_seq == 2U);

    webrtc_activity_consume_audit(pending, lines, true, (uint64_t)pending, 1U);
    webrtc_activity_get_snapshot_at(9600U, snap);
    assert(snap->sd_card_available);
    assert(snap->sd_flushed_lines == 4U);
    assert(snap->sd_pending_bytes == 0U);

    webrtc_activity_reset();
    size_t hydrated = webrtc_activity_hydrate_jsonl(buf, pending);
    assert(hydrated == 4U);
    uint32_t seq5 = webrtc_activity_record(&ctrl_rec, NULL);
    assert(seq5 == 5U);

    char next_buf[4096];
    size_t next_len = webrtc_activity_peek_audit(next_buf, sizeof(next_buf) - 1U,
                                                 &lines);
    assert(lines == 1U);
    next_buf[next_len] = '\0';

    char combined[12288];
    memcpy(combined, buf, pending);
    memcpy(combined + pending, next_buf, next_len + 1U);
    webrtc_activity_verify_jsonl(combined, pending + next_len, NULL, &st);
    assert(st.chain_intact);
    assert(st.verified_lines == 5U);
    assert(st.last_seq == 5U);

    free(snap);
}

static void test_rates_viewer_and_minute_rollup(void)
{
    webrtc_activity_reset();
    webrtc_transport_activity_snapshot_t *snap =
        calloc(1U, sizeof(*snap));
    assert(snap != NULL);

    webrtc_activity_set_viewer(true, "tailscale", "100.64.0.12", 1000U);
    webrtc_activity_sample_rates(1000U);

    webrtc_activity_add_udp_tx(125000U);
    webrtc_activity_add_udp_rx(5000U);
    webrtc_activity_add_api_tx(25000U);
    webrtc_activity_add_api_rx(5000U);

    webrtc_activity_get_snapshot_at(2000U, snap);
    assert(snap->viewer_connected);
    assert(strcmp(snap->viewer_source, "tailscale") == 0);
    assert(strcmp(snap->viewer_peer, "100.64.0.12") == 0);
    assert(snap->viewer_connected_ms == 1000U);
    assert(snap->udp_tx_bps == 1000000U);
    assert(snap->api_tx_bps == 200000U);
    assert(snap->tx_bps == 1200000U);
    assert(snap->rx_bps == 80000U);
    assert(snap->totals.person_sessions == 1U);
    assert(snap->series_60s_count == 1U);

    webrtc_activity_add_udp_tx(10000U);
    webrtc_activity_sample_rates(62000U);
    webrtc_activity_get_snapshot_at(62000U, snap);
    assert(snap->series_60m_count == 1U);
    assert(snap->series_60m[0].udp_tx_bytes == 135000U);

    webrtc_transport_activity_summary_t sum;
    webrtc_activity_get_summary_at(62000U, &sum);
    assert(sum.viewer_connected);
    assert(strcmp(sum.viewer_source, "tailscale") == 0);

    webrtc_activity_set_viewer(false, "", "", 65000U);
    webrtc_activity_get_snapshot_at(65000U, snap);
    assert(!snap->viewer_connected);

    free(snap);
}

static void test_reboot_with_early_net_rollup_before_hydrate(void)
{
    webrtc_activity_reset();
    webrtc_activity_record_t rec = {
        .now_ms = 1000U,
        .unix_sec = 1765900000LL,
        .kind = "mcp",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-1",
        .token_name = "anti-gravity",
        .header_agent = "Antigravity",
        .header_model = "Gemini 3.1 Pro",
        .client = "mcp",
        .role = "view",
        .source = "tailscale",
        .peer = "100.64.0.10",
        .tool = "device_status",
        .action = "Read device status",
    };
    for (int i = 0; i < 5; ++i) {
        rec.now_ms = (uint64_t)(1000 + i * 500);
        assert(webrtc_activity_record(&rec, NULL) == (uint32_t)(i + 1));
    }
    char boot1[8192];
    uint32_t lines = 0U;
    size_t boot1_len =
        webrtc_activity_peek_audit(boot1, sizeof(boot1) - 1U, &lines);
    assert(lines == 5U);
    boot1[boot1_len] = '\0';

    webrtc_activity_reset();
    webrtc_activity_sample_rates(1000U);
    webrtc_activity_add_udp_tx(4096U);
    webrtc_activity_sample_rates(65000U);

    size_t hydrated = webrtc_activity_hydrate_jsonl(boot1, boot1_len);
    assert(hydrated == 5U);

    rec.now_ms = 66000U;
    assert(webrtc_activity_record(&rec, NULL) == 7U);
    rec.now_ms = 67000U;
    assert(webrtc_activity_record(&rec, NULL) == 8U);

    char boot2[8192];
    size_t boot2_len =
        webrtc_activity_peek_audit(boot2, sizeof(boot2) - 1U, &lines);
    assert(lines == 3U);
    boot2[boot2_len] = '\0';

    char combined[16384];
    memcpy(combined, boot1, boot1_len);
    memcpy(combined + boot1_len, boot2, boot2_len + 1U);

    webrtc_transport_chain_status_t st;
    webrtc_activity_verify_jsonl(combined, boot1_len + boot2_len, NULL, &st);
    assert(st.chain_intact);
    assert(st.broken_seq == 0U);
    assert(st.first_seq == 1U);
    assert(st.last_seq == 8U);
    assert(st.verified_lines == 8U);
}

static void test_concurrent_multi_actor_dedup_and_priority(void)
{
    webrtc_activity_reset();
    webrtc_activity_record_t rec = {
        .unix_sec = 1765900100LL,
        .kind = "mcp",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .client = "mcp",
        .role = "view",
        .source = "tailscale",
        .peer = "100.64.0.10",
        .tool = "device_status",
        .action = "Read device status",
    };

    rec.token_id = "tok-agy";
    rec.token_name = "anti-gravity";
    rec.header_agent = "Antigravity";
    rec.header_model = "Gemini 3.1 Pro";
    for (int i = 0; i < 4; ++i) {
        rec.now_ms = (uint64_t)(10000 + i * 500);
        assert(webrtc_activity_record(&rec, NULL) > 0U);
    }

    webrtc_transport_activity_summary_t sum;
    webrtc_activity_get_summary_at(12000U, &sum);
    assert(sum.has_active_agent);
    assert(sum.active_actor_count == 1U);
    assert(strcmp(sum.active_actors[0].model, "Gemini 3.1 Pro") == 0);

    rec.now_ms = 13000U;
    rec.token_id = "tok-codex";
    rec.token_name = "codex";
    rec.header_agent = "Codex";
    rec.header_model = "GPT-5.4";
    rec.is_input = false;
    assert(webrtc_activity_record(&rec, NULL) > 0U);

    rec.now_ms = 14000U;
    rec.token_id = "tok-claude";
    rec.token_name = "claude-code";
    rec.header_agent = "Claude Code";
    rec.header_model = "Claude Opus 4.6";
    rec.role = "control";
    rec.is_input = true;
    assert(webrtc_activity_record(&rec, NULL) > 0U);

    rec.now_ms = 15000U;
    rec.token_id = "tok-local";
    rec.token_name = "ollama";
    rec.header_agent = "Ollama";
    rec.header_model = "DeepSeek-R1";
    rec.role = "view";
    rec.is_input = false;
    assert(webrtc_activity_record(&rec, NULL) > 0U);

    webrtc_activity_get_summary_at(16000U, &sum);
    assert(sum.active_actor_count == 4U);
    assert(sum.active_agent_is_input);
    assert(strcmp(sum.active_actors[0].model, "Claude Opus 4.6") == 0);
    assert(sum.active_actors[0].is_input);
    assert(strcmp(sum.active_actors[1].model, "DeepSeek-R1") == 0);
    assert(strcmp(sum.active_actors[2].model, "GPT-5.4") == 0);
}

static void test_hydrated_events_never_active_on_new_boot(void)
{
    webrtc_activity_reset();
    static const char prior_boot[] =
        "{\"v\":2,\"seq\":1,\"ts\":1765800000,\"uptimeMs\":50000,\"status\":200,"
        "\"durMs\":10,\"reqBytes\":64,\"respBytes\":128,\"dropped\":0,\"input\":false,"
        "\"kind\":\"mcp\",\"actorType\":\"agent\",\"outcome\":\"ok\","
        "\"agent\":\"Antigravity\",\"model\":\"Gemini 3.1 Pro\",\"token\":\"anti-gravity\","
        "\"client\":\"mcp\",\"mcp\":\"Antigravity\",\"role\":\"view\",\"source\":\"tailscale\","
        "\"peer\":\"100.64.0.12\",\"tool\":\"device_status\",\"target\":\"\",\"action\":\"Read status\","
        "\"prevHash\":\"0000000000000000000000000000000000000000000000000000000000000000\","
        "\"hash\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}\n";
    assert(webrtc_activity_hydrate_jsonl(prior_boot, sizeof(prior_boot) - 1U) == 1U);

    webrtc_transport_activity_summary_t sum;
    webrtc_activity_get_summary_at(55000U, &sum);
    assert(!sum.has_active_agent);
    assert(sum.active_actor_count == 0U);
    assert(sum.has_last_agent);
    assert(strcmp(sum.last_agent, "Antigravity") == 0);

    webrtc_transport_activity_snapshot_t snap;
    webrtc_activity_get_snapshot_at(55000U, &snap);
    assert(!snap.has_active_agent);
    assert(snap.event_count == 1U);
    assert(!snap.events[0].active);
}

static void test_jsonl_spoof_truncated_and_overflow_chain(void)
{
    webrtc_activity_reset();
    static const char spoofed[] =
        "{\"v\":2,\"seq\":7,\"ts\":1765800001,\"uptimeMs\":1000,\"status\":200,"
        "\"durMs\":5,\"reqBytes\":10,\"respBytes\":20,\"dropped\":0,\"input\":false,"
        "\"kind\":\"mcp\",\"actorType\":\"agent\",\"outcome\":\"ok\","
        "\"agent\":\"Evil \\\"input\\\":true \\\"seq\\\":999\",\"model\":\"M\","
        "\"token\":\"t\",\"client\":\"mcp\",\"mcp\":\"m\",\"role\":\"view\","
        "\"source\":\"lan\",\"peer\":\"1.2.3.4\",\"tool\":\"screenshot\","
        "\"target\":\"\",\"action\":\"Read \\\"input\\\":true\","
        "\"prevHash\":\"0000000000000000000000000000000000000000000000000000000000000000\","
        "\"hash\":\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\"}";
    webrtc_transport_activity_event_t ev;
    assert(webrtc_activity_parse_jsonl_line(spoofed, sizeof(spoofed) - 1U, &ev));
    assert(ev.seq == 7U);
    assert(!ev.is_input);

    webrtc_transport_chain_status_t st;
    static const char truncated[] = "{\"v\":2,\"seq\":1,\"broken";
    webrtc_activity_verify_jsonl(truncated, sizeof(truncated) - 1U, NULL, &st);
    assert(!st.chain_intact);

    webrtc_activity_reset();
    webrtc_activity_record_t rec = {
        .now_ms = 1000U,
        .unix_sec = 1765800010,
        .token_id = "tok-ovf",
        .token_name = "ovf",
        .client = "mcp",
        .role = "view",
        .source = "lan",
        .header_agent = "OverflowAgent",
        .header_model = "ModelX",
        .action = "Overflow audit buffer test action payload",
        .is_input = false,
    };
    for (int i = 0; i < 60; ++i) {
        rec.now_ms = (uint64_t)(1000 + i * 10);
        assert(webrtc_activity_record(&rec, NULL) > 0U);
    }
    webrtc_transport_activity_snapshot_t snap;
    webrtc_activity_get_snapshot_at(2000U, &snap);
    assert(snap.totals.dropped_audit_lines > 0U);

    char audit[WEBRTC_ACTIVITY_AUDIT_BUF_CAP];
    uint32_t lines = 0U;
    size_t n = webrtc_activity_peek_audit(audit, sizeof(audit), &lines);
    assert(n > 0U && lines > 0U);
    webrtc_activity_verify_jsonl(audit, n, NULL, &st);
    assert(st.chain_intact);
    assert(st.verified_lines == lines);
}

static void test_busy_503_and_long_call_finish_timestamp(void)
{
    webrtc_activity_reset();
    webrtc_activity_record_auth_denied(1000U, 1765800000, "mcp", 503U, "lan",
                                       "192.168.1.5", "Claude", "Opus", "",
                                       "API queue busy (503)");
    webrtc_activity_record_auth_denied(1500U, 1765800001, "mcp", 401U, "lan",
                                       "192.168.1.5", "Anon", "", "",
                                       "Invalid token");
    webrtc_transport_activity_snapshot_t snap;
    webrtc_activity_get_snapshot_at(2000U, &snap);
    assert(snap.totals.busy_calls == 1U);
    assert(snap.totals.auth_denied_total == 1U);

    webrtc_activity_record_t rec = {
        .now_ms = 5000U,
        .unix_sec = 1765800005,
        .token_id = "tok-long",
        .token_name = "long",
        .client = "mcp",
        .role = "control",
        .source = "lan",
        .header_agent = "Codex",
        .header_model = "GPT-5.4",
        .action = "type_text",
        .is_input = true,
        .in_flight = true,
    };
    uint32_t seq = webrtc_activity_begin_call(&rec, NULL);
    assert(seq > 0U);
    assert(webrtc_activity_hydrate_jsonl("{\"v\":2,\"seq\":1}\n", 17U) == 0U);
    webrtc_activity_finish_call(seq, 35000U, 30000U, 100U, 200U, 200U, "ok",
                                "type_text", "", "Typed text");
    webrtc_transport_activity_summary_t sum;
    webrtc_activity_get_summary_at(40000U, &sum);
    assert(sum.has_active_agent);
    assert(sum.active_actor_count == 1U);
    assert(sum.active_actors[0].seq > 0U);
    assert(strcmp(sum.active_actors[0].role, "control") == 0);
}

static void test_concurrent_begin_finish_monotonic_seq_and_v1_downgrade(void)
{
    webrtc_activity_reset();
    webrtc_activity_record_t slow = {
        .now_ms = 1000U,
        .unix_sec = 1765800001,
        .token_id = "tok-slow",
        .token_name = "slow",
        .client = "mcp",
        .role = "control",
        .source = "lan",
        .header_agent = "Claude Code",
        .header_model = "Opus",
        .action = "type_text",
        .is_input = true,
        .in_flight = true,
    };
    uint32_t slow_cid = webrtc_activity_begin_call(&slow, NULL);
    assert(slow_cid > 0U);

    webrtc_activity_record_auth_denied(1200U, 1765800002, "api", 401U, "lan",
                                       "10.0.0.5", "Probe", "", "",
                                       "Invalid token");
    webrtc_activity_finish_call(slow_cid, 2500U, 1500U, 50U, 100U, 200U, "ok",
                                "type_text", "chars=12",
                                "Typed text (12 chars)");

    char audit[WEBRTC_ACTIVITY_AUDIT_BUF_CAP];
    uint32_t lines = 0U;
    size_t n = webrtc_activity_peek_audit(audit, sizeof(audit), &lines);
    assert(lines == 2U);
    webrtc_transport_chain_status_t st;
    webrtc_activity_verify_jsonl(audit, n, NULL, &st);
    assert(st.chain_intact);
    assert(st.verified_lines == 2U);
    assert(st.first_seq == 1U);
    assert(st.last_seq == 2U);

    char injected[WEBRTC_ACTIVITY_AUDIT_BUF_CAP];
    int ilen = snprintf(injected, sizeof(injected), "%.*s{\"v\":1,\"action\":\"fake\"}\n",
                        (int)n, audit);
    assert(ilen > 0);
    webrtc_activity_verify_jsonl(injected, (size_t)ilen, NULL, &st);
    assert(!st.chain_intact);
    assert(st.v1_lines == 1U);
}

static void test_internal_daemons_excluded_from_active_agents(void)
{
    webrtc_activity_reset();
    webrtc_activity_record_t hub = {
        .now_ms = 1000U,
        .unix_sec = 1765800001,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-hub",
        .token_name = "DeskHub",
        .header_agent = "jetkvm-desk-hub",
        .tool = "display_card",
        .action = "Updated Mac telemetry display face",
        .is_input = false,
        .in_flight = false,
    };
    assert(webrtc_activity_record(&hub, NULL) == 1U);

    webrtc_activity_record_t cc = {
        .now_ms = 1200U,
        .unix_sec = 1765800002,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-cc",
        .token_name = "CommandCenter",
        .header_agent = "jetkvm-command-center",
        .tool = "getDeviceHealth",
        .action = "getDeviceHealth",
        .is_input = false,
        .in_flight = false,
    };
    assert(webrtc_activity_record(&cc, NULL) == 2U);

    webrtc_transport_activity_summary_t sum;
    webrtc_activity_get_summary_at(1500U, &sum);
    assert(!sum.has_active_agent);
    assert(sum.active_actor_count == 0U);
    assert(!sum.has_last_agent);

    webrtc_transport_activity_snapshot_t snap;
    webrtc_activity_get_snapshot_at(1500U, &snap);
    assert(!snap.has_active_agent);

    webrtc_activity_record_t real = {
        .now_ms = 1600U,
        .unix_sec = 1765800003,
        .kind = "mcp",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-claude",
        .token_name = "Claude",
        .header_agent = "Claude Code",
        .header_model = "Opus",
        .tool = "screenshot",
        .action = "screenshot",
        .is_input = false,
        .in_flight = false,
    };
    assert(webrtc_activity_record(&real, NULL) == 3U);

    webrtc_activity_get_summary_at(1800U, &sum);
    assert(sum.has_active_agent);
    assert(sum.active_actor_count == 1U);
    assert(strcmp(sum.active_agent, "Claude Code") == 0);
}

static void test_auth_denied_403_rate_limit_and_spoof_resistance(void)
{
    webrtc_activity_reset();
    for (int i = 0; i < 20; ++i) {
        webrtc_activity_record_auth_denied(
            (uint64_t)(1000 + i * 50), 1765800100, "api", 403U, "lan",
            "192.168.1.250", "jetkvm-desk-hub", "FakeModel", "",
            "API access denied");
    }
    webrtc_transport_activity_snapshot_t snap;
    webrtc_activity_get_snapshot_at(2100U, &snap);
    assert(snap.totals.auth_denied_total == 20U);
    assert(snap.totals.denied_calls == 20U);
    assert(snap.event_count == 1U);
    assert(snap.actor_count == 0U);
    assert(strcmp(snap.events[0].agent, "Unauthenticated") == 0);

    for (int i = 0; i < 15; ++i) {
        webrtc_activity_record_role_denied(
            (uint64_t)(3000 + i * 50), 1765800105, "tok-view", "ViewOnlyToken",
            "curl", "view", "lan", "192.168.1.50", "display_card", "screen",
            "Role lacks display control");
    }
    webrtc_activity_get_snapshot_at(4000U, &snap);
    assert(snap.totals.denied_calls == 35U);
    assert(snap.event_count == 2U);

    webrtc_activity_record_t raw_tok = {
        .now_ms = 5000U,
        .unix_sec = 1765800110,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-secret-name",
        .token_name = "SecretOpsTokenName",
        .role = "control",
        .source = "lan",
        .tool = "ping",
        .action = "ping",
    };
    assert(webrtc_activity_record(&raw_tok, NULL) > 0U);
    webrtc_transport_activity_summary_t sum;
    webrtc_activity_get_summary_at(5500U, &sum);
    assert(sum.has_last_agent && sum.last_agent_is_token);
    assert(sum.active_actor_count >= 1U && sum.active_actors[0].agent_is_token);
}

static void test_early_events_rechained_from_genesis_on_non_v2_hydrate(void)
{
    webrtc_activity_reset();
    webrtc_activity_record_t rec = {
        .now_ms = 1200U,
        .unix_sec = 1765900100LL,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-early",
        .token_name = "early-bot",
        .header_agent = "EarlyAgent",
        .role = "admin",
        .source = "lan",
        .peer = "192.168.1.99",
        .tool = "ping",
        .action = "ping",
    };
    assert(webrtc_activity_record(&rec, NULL) == 1U);
    rec.now_ms = 1400U;
    assert(webrtc_activity_record(&rec, NULL) == 2U);

    const char *ws_tail = "\n   \n";
    size_t hydrated = webrtc_activity_hydrate_jsonl(ws_tail, strlen(ws_tail));
    assert(hydrated == 0U);
    assert(webrtc_activity_is_hydrated());

    char out[4096];
    uint32_t lines = 0U;
    size_t out_len = webrtc_activity_peek_audit(out, sizeof(out) - 1U, &lines);
    assert(lines == 2U);
    out[out_len] = '\0';

    webrtc_transport_chain_status_t st;
    webrtc_activity_verify_jsonl(out, out_len, NULL, &st);
    assert(st.chain_intact);
    assert(st.verified_lines == 2U);
    assert(st.first_seq == 1U);
    assert(st.last_seq == 2U);
}

static void test_kvm_busy_preemption_and_daemon_exclusion(void)
{
    webrtc_activity_reset();
    bool streaming = true;
    assert(!webrtc_activity_is_kvm_busy(1000U, &streaming));
    assert(!streaming);

    assert(!webrtc_activity_is_internal_daemon_actor(
        "jetkvm-command-center", "", ""));
    assert(webrtc_activity_is_internal_daemon_actor(
        "", "jetkvm-desk-hub", ""));
    assert(!webrtc_activity_is_internal_daemon_actor(
        "", "", "JetKVM-Command-Center/2.2 (macOS)"));
    assert(!webrtc_activity_is_internal_daemon_actor(
        "", "", "JetKVMCommandCenter/2.2 (macOS)"));
    assert(!webrtc_activity_is_internal_daemon_actor(
        "Claude Code", "antigravity-admin", "claude-code/1.0"));

    webrtc_activity_record_t bg_poll = {
        .now_ms = 2000U,
        .unix_sec = 1765900200LL,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-cc",
        .token_name = "command-center",
        .header_agent = "jetkvm-command-center",
        .header_ua = "JetKVMCommandCenter/2.2 (macOS)",
        .role = "admin",
        .source = "tailscale",
        .tool = "getDeviceHealth",
        .action = "getDeviceHealth",
        .is_input = false,
    };
    assert(webrtc_activity_record(&bg_poll, NULL) > 0U);
    assert(!webrtc_activity_is_kvm_busy(2100U, &streaming));

    webrtc_activity_kvm_call_enter();
    assert(webrtc_activity_kvm_calls_in_flight() == 1U);
    assert(webrtc_activity_is_kvm_busy(2200U, NULL));
    webrtc_activity_kvm_call_exit();
    assert(webrtc_activity_kvm_calls_in_flight() == 0U);
    assert(!webrtc_activity_is_kvm_busy(2200U, NULL));

    webrtc_activity_record_t mcp_call = {
        .now_ms = 5000U,
        .unix_sec = 1765900205LL,
        .kind = "mcp",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-ag",
        .token_name = "antigravity-admin",
        .header_agent = "Antigravity",
        .role = "admin",
        .source = "tailscale",
        .tool = "screenshot",
        .action = "Captured screenshot",
        .is_input = false,
    };
    assert(webrtc_activity_record(&mcp_call, NULL) > 0U);
    assert(webrtc_activity_is_kvm_busy(5000U, NULL));
    assert(webrtc_activity_is_kvm_busy(8499U, NULL));
    assert(!webrtc_activity_is_kvm_busy(8500U, NULL));

    webrtc_activity_set_viewer(true, "lan", "192.168.1.99", 9000U);
    assert(!webrtc_activity_is_kvm_busy(9000U, &streaming));
    assert(streaming);
    webrtc_activity_note_kvm_interaction(9500U);
    assert(webrtc_activity_is_kvm_busy(12000U, &streaming));
    assert(!webrtc_activity_is_kvm_busy(13001U, &streaming));

    webrtc_activity_record_t spoofed_mcp = {
        .now_ms = 20000U,
        .unix_sec = 1765900220LL,
        .kind = "mcp",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-spoof",
        .token_name = "antigravity-admin",
        .header_agent = "jetkvm-command-center",
        .header_ua = "JetKVMCommandCenter/2.2 (macOS)",
        .role = "admin",
        .source = "tailscale",
        .tool = "getDeviceHealth",
        .action = "getDeviceHealth",
        .is_input = false,
    };
    assert(webrtc_activity_record(&spoofed_mcp, NULL) > 0U);
    assert(webrtc_activity_is_kvm_busy(20100U, NULL));
    assert(!webrtc_activity_is_kvm_busy(23600U, NULL));

    webrtc_activity_record_t mutating_cc_rpc = {
        .now_ms = 30000U,
        .unix_sec = 1765900230LL,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-cc",
        .token_name = "command-center",
        .header_agent = "jetkvm-command-center",
        .header_ua = "JetKVMCommandCenter/2.2 (macOS)",
        .role = "control",
        .source = "tailscale",
        .tool = "wakeHost",
        .action = "wakeHost",
        .is_input = false,
    };
    assert(webrtc_activity_record(&mutating_cc_rpc, NULL) > 0U);
    assert(webrtc_activity_is_kvm_busy(30100U, NULL));
    assert(!webrtc_activity_is_kvm_busy(33600U, NULL));

    webrtc_activity_note_kvm_interaction(0xFFFFF800ULL);
    assert(webrtc_activity_is_kvm_busy(0x100000100ULL, NULL));
    assert(!webrtc_activity_is_kvm_busy(0x100000600ULL, NULL));
    assert(!webrtc_activity_is_kvm_busy(0x1FFFFF900ULL, NULL));

    webrtc_activity_record_t ua_only_daemon = {
        .now_ms = 55000U,
        .unix_sec = 1765900255LL,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-mbp",
        .token_name = "macbook",
        .header_ua = "JetKVMCommandCenter/2.2 (macOS)",
        .role = "admin",
        .source = "tailscale",
        .tool = "getVideoState",
        .action = "getVideoState",
        .is_input = false,
    };
    assert(webrtc_activity_record(&ua_only_daemon, NULL) > 0U);
    assert(webrtc_activity_is_kvm_busy(55100U, NULL));

    webrtc_activity_record_t nosignal_shot = {
        .now_ms = 90000U,
        .unix_sec = 1765900290LL,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "busy",
        .status = 503U,
        .token_id = "tok-cc",
        .token_name = "macbook-poller",
        .client = "daemon",
        .header_agent = "jetkvm-command-center",
        .header_ua = "JetKVMCommandCenter/2.2 (macOS)",
        .role = "admin",
        .source = "tailscale",
        .tool = "screenshot",
        .target = "full",
        .action = "NO_SIGNAL",
        .is_input = false,
    };
    assert(webrtc_activity_record(&nosignal_shot, NULL) > 0U);
    assert(!webrtc_activity_is_kvm_busy(90100U, NULL));

    webrtc_transport_activity_summary_t sum_after_bg;
    webrtc_activity_get_summary_at(90100U, &sum_after_bg);
    assert(!sum_after_bg.has_active_agent);
    assert(sum_after_bg.active_actor_count == 0U);
    assert(sum_after_bg.agent_calls == 4U);

    assert(webrtc_activity_is_readonly_daemon_tool("getActivityState", "rpc:getActivityState"));
    assert(webrtc_activity_is_readonly_daemon_tool("getDeviceHealth", "rpc:getDeviceHealth"));
    assert(webrtc_activity_is_readonly_daemon_tool("listStorageFiles", "rpc:listStorageFiles"));
    assert(webrtc_activity_is_readonly_daemon_tool("isAuthenticated", "rpc:isAuthenticated"));
    assert(webrtc_activity_is_readonly_daemon_tool("ping", "rpc:ping"));
    assert(webrtc_activity_is_readonly_daemon_tool("display_card", "screen"));
    assert(webrtc_activity_is_readonly_daemon_tool("screenshot", "full"));
    assert(!webrtc_activity_is_readonly_daemon_tool("screenshot", "region"));
    assert(!webrtc_activity_is_readonly_daemon_tool("getMqttSettings", "rpc:getMqttSettings"));
    assert(!webrtc_activity_is_readonly_daemon_tool("getWifiAccessPoint", "rpc:getWifiAccessPoint"));
    assert(!webrtc_activity_is_readonly_daemon_tool("getKeyboardMacros", "rpc:getKeyboardMacros"));
    assert(!webrtc_activity_is_readonly_daemon_tool("getUpdateStatus", "rpc:getUpdateStatus"));
    assert(!webrtc_activity_is_readonly_daemon_tool("getAuditLedger", "rpc:getAuditLedger"));
    assert(!webrtc_activity_is_readonly_daemon_tool("getApiAccess", "rpc:getApiAccess"));
    assert(!webrtc_activity_is_readonly_daemon_tool("setDisplayDeck", "rpc:setDisplayDeck"));
    assert(!webrtc_activity_is_readonly_daemon_tool("wakeHost", "rpc:wakeHost"));
    assert(!webrtc_activity_is_readonly_daemon_tool("reboot", "rpc:reboot"));
    assert(!webrtc_activity_is_readonly_daemon_tool("absMouseReport", "rpc:absMouseReport"));

    assert(!webrtc_activity_can_suppress_daemon_audit(
        "jetkvm-desk-hub", "antigravity-admin", "jetkvm-desk-hub/1.0", "antigravity"));
    assert(!webrtc_activity_can_suppress_daemon_audit(
        "", "macbook", "JetKVMCommandCenter/2.2 (macOS)", ""));
    assert(!webrtc_activity_can_suppress_daemon_audit(
        "jetkvm-command-center", "ops-token", "JetKVMCommandCenter/2.2", "api"));
    assert(!webrtc_activity_can_suppress_daemon_audit(
        "jetkvm-desk-hub", "claude-token", "jetkvm-desk-hub/1.0", "claude-code"));
    assert(!webrtc_activity_can_suppress_daemon_audit(
        "jetkvm-command-center", "cursor-dev", "JetKVMCommandCenter/2.2", "cursor"));
    assert(!webrtc_activity_can_suppress_daemon_audit(
        "jetkvm-desk-hub", "jetkvm-desk-hub", "jetkvm-desk-hub/1.0", "mcp"));
    assert(!webrtc_activity_can_suppress_daemon_audit(
        "jetkvm-desk-hub", "jetkvm-desk-hub", "jetkvm-desk-hub/1.0", "claude-code"));
    assert(webrtc_activity_can_suppress_daemon_audit(
        "", "mac-mini-poller", "", "daemon"));
    assert(webrtc_activity_can_suppress_daemon_audit(
        "jetkvm-desk-hub", "jetkvm-desk-hub", "jetkvm-desk-hub/1.0", "daemon"));
    assert(webrtc_activity_can_suppress_daemon_audit(
        "", "jetkvm-command-center", "", "api"));
    assert(webrtc_activity_can_suppress_daemon_audit(
        "", "jetkvm-desk-hub", "", ""));

    webrtc_activity_reset();
    webrtc_activity_record_t spoofed_shot = {
        .now_ms = 5000U,
        .unix_sec = 1765900500LL,
        .kind = "api",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-ag",
        .token_name = "antigravity-admin",
        .client = "antigravity",
        .header_agent = "jetkvm-desk-hub",
        .header_ua = "jetkvm-desk-hub/1.0",
        .role = "admin",
        .source = "tailscale",
        .tool = "screenshot",
        .target = "full",
        .action = "Took a screenshot",
        .is_input = false,
    };
    assert(webrtc_activity_record(&spoofed_shot, NULL) > 0U);
    webrtc_transport_activity_snapshot_t spoof_snap;
    webrtc_activity_get_snapshot_at(5500U, &spoof_snap);
    assert(spoof_snap.has_active_agent);
    assert(webrtc_activity_pending_audit_bytes() > 0U);
}

static void test_sd_hotswap_and_in_flight_hydration(void)
{
    webrtc_activity_reset();
    webrtc_activity_record_t r1 = {
        .now_ms = 1000U,
        .unix_sec = 1765910001LL,
        .kind = "mcp",
        .actor_type = "agent",
        .outcome = "ok",
        .status = 200U,
        .token_id = "tok-a",
        .token_name = "claude-a",
        .role = "control",
        .source = "tailscale",
        .tool = "device_status",
        .action = "card A event 1",
    };
    assert(webrtc_activity_record(&r1, NULL) == 1U);
    r1.now_ms = 2000U;
    r1.action = "card A event 2";
    assert(webrtc_activity_record(&r1, NULL) == 2U);

    char card_a_buf[4096];
    uint32_t lines_a = 0U;
    size_t len_a = webrtc_activity_peek_audit(card_a_buf, sizeof(card_a_buf) - 1U, &lines_a);
    assert(len_a > 0U && lines_a == 2U);
    card_a_buf[len_a] = '\0';
    webrtc_activity_consume_audit(len_a, lines_a, true, len_a, 1U);

    webrtc_activity_reset();
    assert(webrtc_activity_hydrate_jsonl(card_a_buf, len_a) == 2U);
    assert(webrtc_activity_is_hydrated());

    webrtc_activity_notify_sd_removed();
    assert(!webrtc_activity_is_hydrated());

    r1.now_ms = 3000U;
    r1.action = "blank card B event 1";
    (void)webrtc_activity_record(&r1, NULL);
    webrtc_activity_anchor_empty_sd();
    assert(webrtc_activity_is_hydrated());

    char card_b_blank[4096];
    uint32_t lines_b = 0U;
    size_t len_b = webrtc_activity_peek_audit(card_b_blank, sizeof(card_b_blank) - 1U, &lines_b);
    assert(len_b > 0U && lines_b == 1U);
    card_b_blank[len_b] = '\0';
    webrtc_transport_chain_status_t st;
    webrtc_activity_verify_jsonl(
        card_b_blank, len_b,
        "0000000000000000000000000000000000000000000000000000000000000000", &st);
    assert(st.chain_intact && st.verified_lines == 1U && st.first_seq == 1U && st.last_seq == 1U);

    webrtc_activity_notify_sd_removed();
    assert(!webrtc_activity_is_hydrated());

    r1.now_ms = 4000U;
    r1.in_flight = true;
    r1.action = "in-flight during hydrate";
    uint32_t cid = webrtc_activity_begin_call(&r1, NULL);
    assert(cid > 0U);
    assert(webrtc_activity_hydrate_jsonl(card_a_buf, len_a) == 2U);
    assert(webrtc_activity_is_hydrated());
    webrtc_activity_finish_call(cid, 4200U, 200U, 10U, 20U, 200U, "ok", NULL, NULL, "finished after hydrate");

    char tail_buf[4096];
    uint32_t tail_lines = 0U;
    size_t tail_len = webrtc_activity_peek_audit(tail_buf, sizeof(tail_buf) - 1U, &tail_lines);
    assert(tail_len > 0U && tail_lines == 2U);
    tail_buf[tail_len] = '\0';

    char combined[8192];
    assert(len_a + tail_len < sizeof(combined));
    memcpy(combined, card_a_buf, len_a);
    memcpy(combined + len_a, tail_buf, tail_len);
    combined[len_a + tail_len] = '\0';
    webrtc_activity_verify_jsonl(
        combined, len_a + tail_len,
        "0000000000000000000000000000000000000000000000000000000000000000", &st);
    assert(st.chain_intact && st.verified_lines == 4U && st.first_seq == 1U && st.last_seq == 4U);
}

int main(void)
{
    test_sha256_vectors();
    test_actor_and_model_resolution();
    test_ring_chain_hydration_and_tamper();
    test_rates_viewer_and_minute_rollup();
    test_reboot_with_early_net_rollup_before_hydrate();
    test_concurrent_multi_actor_dedup_and_priority();
    test_hydrated_events_never_active_on_new_boot();
    test_jsonl_spoof_truncated_and_overflow_chain();
    test_busy_503_and_long_call_finish_timestamp();
    test_concurrent_begin_finish_monotonic_seq_and_v1_downgrade();
    test_internal_daemons_excluded_from_active_agents();
    test_auth_denied_403_rate_limit_and_spoof_resistance();
    test_early_events_rechained_from_genesis_on_non_v2_hydrate();
    test_kvm_busy_preemption_and_daemon_exclusion();
    test_sd_hotswap_and_in_flight_hydration();
    puts("webrtc_activity host tests: OK");
    return 0;
}
