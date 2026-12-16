/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "webrtc_activity.h"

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

static void test_ring_view_vs_control_and_audit(void)
{
    webrtc_activity_reset();

    webrtc_activity_record_t view_rec = {
        .now_ms = 5000U,
        .unix_sec = 1770000000LL,
        .token_id = "tok_v",
        .token_name = "Antigravity View",
        .client = "antigravity",
        .role = "view",
        .source = "lan",
        .peer = "192.168.1.40",
        .header_agent = "Antigravity",
        .header_model = "Gemini 3.1 Pro",
        .action = "Took a screenshot",
        .is_input = false,
        .in_flight = true,
    };
    uint32_t seq1 = webrtc_activity_record(&view_rec, NULL);
    assert(seq1 != 0U);

    webrtc_transport_activity_snapshot_t snap;
    webrtc_activity_get_snapshot_at(6000U, &snap);
    assert(snap.has_active_agent);
    assert(!snap.active_agent_is_input);
    assert(snap.event_count == 1U);
    assert(snap.events[0].in_flight);
    assert(strcmp(snap.events[0].agent, "Antigravity") == 0);
    assert(strcmp(snap.events[0].model, "Gemini 3.1 Pro") == 0);

    webrtc_activity_end_call(seq1, 6500U);
    webrtc_activity_get_snapshot_at(7000U, &snap);
    assert(!snap.events[0].in_flight);
    assert(snap.events[0].active);

    webrtc_activity_record_t ctrl_rec = view_rec;
    ctrl_rec.now_ms = 8000U;
    ctrl_rec.role = "control";
    ctrl_rec.action = "Typed text";
    ctrl_rec.is_input = true;
    ctrl_rec.in_flight = false;
    (void)webrtc_activity_record(&ctrl_rec, NULL);
    webrtc_activity_get_snapshot_at(9000U, &snap);
    assert(snap.has_active_agent);
    assert(snap.active_agent_is_input);
    assert(snap.event_count == 2U);

    char buf[2048];
    uint32_t lines = 0U;
    size_t pending = webrtc_activity_peek_audit(buf, sizeof(buf) - 1U, &lines);
    assert(pending > 0U);
    assert(lines == 2U);
    buf[pending] = '\0';
    assert(strstr(buf, "\"model\":\"Gemini 3.1 Pro\"") != NULL);

    webrtc_activity_consume_audit(pending, lines, true, (uint64_t)pending);
    webrtc_activity_get_snapshot_at(9500U, &snap);
    assert(snap.sd_card_available);
    assert(snap.sd_flushed_lines == 2U);
    assert(snap.sd_pending_bytes == 0U);

    webrtc_activity_reset();
    size_t hydrated = webrtc_activity_hydrate_jsonl(buf, pending);
    assert(hydrated == 2U);
    webrtc_activity_get_snapshot_at(10000U, &snap);
    assert(snap.event_count == 2U);
    assert(!snap.has_active_agent);
    assert(snap.events[0].from_sd);
    assert(strcmp(snap.events[0].model, "Gemini 3.1 Pro") == 0);
}

static void test_rates_and_viewer(void)
{
    webrtc_activity_reset();
    webrtc_activity_set_viewer(true, "tailscale", "100.64.0.12", 1000U);
    webrtc_activity_sample_rates(1000U);

    webrtc_activity_add_udp_tx(125000U);
    webrtc_activity_add_udp_rx(5000U);
    webrtc_activity_add_api_tx(25000U);
    webrtc_activity_add_api_rx(5000U);

    webrtc_transport_activity_snapshot_t snap;
    webrtc_activity_get_snapshot_at(2000U, &snap);
    assert(snap.viewer_connected);
    assert(strcmp(snap.viewer_source, "tailscale") == 0);
    assert(strcmp(snap.viewer_peer, "100.64.0.12") == 0);
    assert(snap.viewer_connected_ms == 1000U);
    assert(snap.udp_tx_bps == 1000000U);
    assert(snap.api_tx_bps == 200000U);
    assert(snap.tx_bps == 1200000U);
    assert(snap.rx_bps == 80000U);

    assert(sizeof(webrtc_transport_activity_summary_t) <= 512U);
    webrtc_transport_activity_summary_t sum;
    webrtc_activity_get_summary_at(2000U, &sum);
    assert(sum.viewer_connected);
    assert(strcmp(sum.viewer_source, "tailscale") == 0);
    assert(sum.tx_bps == 1200000U);
    assert(sum.rx_bps == 80000U);

    webrtc_activity_set_viewer(false, "", "", 3000U);
    webrtc_activity_get_snapshot_at(3000U, &snap);
    assert(!snap.viewer_connected);
}

int main(void)
{
    test_actor_and_model_resolution();
    test_ring_view_vs_control_and_audit();
    test_rates_and_viewer();
    puts("webrtc_activity host tests: OK");
    return 0;
}
