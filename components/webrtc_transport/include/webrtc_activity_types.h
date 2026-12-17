/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WEBRTC_ACTIVITY_NAME_CAP 49U
#define WEBRTC_ACTIVITY_CLIENT_CAP 33U
#define WEBRTC_ACTIVITY_ROLE_CAP 12U
#define WEBRTC_ACTIVITY_SOURCE_CAP 16U
#define WEBRTC_ACTIVITY_ACTION_CAP 96U
#define WEBRTC_ACTIVITY_KIND_CAP 12U
#define WEBRTC_ACTIVITY_ACTOR_TYPE_CAP 10U
#define WEBRTC_ACTIVITY_OUTCOME_CAP 10U
#define WEBRTC_ACTIVITY_TOOL_CAP 32U
#define WEBRTC_ACTIVITY_TARGET_CAP 48U
#define WEBRTC_ACTIVITY_HASH_HEX_CAP 65U
#define WEBRTC_ACTIVITY_RING_CAP 64U
#define WEBRTC_ACTIVITY_ACTOR_CAP 16U
#define WEBRTC_ACTIVITY_SERIES_60S_CAP 60U
#define WEBRTC_ACTIVITY_SERIES_60M_CAP 60U
#define WEBRTC_ACTIVITY_ACTIVE_WINDOW_MS 20000U

typedef struct {
    uint32_t seq;
    uint32_t call_id;
    uint64_t at_ms;
    int64_t unix_sec;
    uint64_t age_ms;
    bool active;
    bool in_flight;
    bool is_input;
    bool from_sd;
    uint16_t status;
    uint32_t dur_ms;
    uint32_t req_bytes;
    uint32_t resp_bytes;
    uint32_t dropped_before;
    char kind[WEBRTC_ACTIVITY_KIND_CAP];
    char actor_type[WEBRTC_ACTIVITY_ACTOR_TYPE_CAP];
    char outcome[WEBRTC_ACTIVITY_OUTCOME_CAP];
    char token[WEBRTC_ACTIVITY_NAME_CAP];
    char agent[WEBRTC_ACTIVITY_NAME_CAP];
    char model[WEBRTC_ACTIVITY_NAME_CAP];
    char client[WEBRTC_ACTIVITY_CLIENT_CAP];
    char mcp_client[WEBRTC_ACTIVITY_NAME_CAP];
    char role[WEBRTC_ACTIVITY_ROLE_CAP];
    char source[WEBRTC_ACTIVITY_SOURCE_CAP];
    char peer[WEBRTC_ACTIVITY_NAME_CAP];
    char tool[WEBRTC_ACTIVITY_TOOL_CAP];
    char target[WEBRTC_ACTIVITY_TARGET_CAP];
    char action[WEBRTC_ACTIVITY_ACTION_CAP];
    char prev_hash[WEBRTC_ACTIVITY_HASH_HEX_CAP];
    char hash[WEBRTC_ACTIVITY_HASH_HEX_CAP];
} webrtc_transport_activity_event_t;

typedef struct {
    uint32_t person_sessions;
    uint32_t person_control_takes;
    uint32_t agent_calls;
    uint32_t agent_view_calls;
    uint32_t agent_input_calls;
    uint32_t denied_calls;
    uint32_t busy_calls;
    uint32_t error_calls;
    uint32_t auth_denied_total;
    uint32_t dropped_audit_lines;
} webrtc_transport_activity_totals_t;

typedef struct {
    bool used;
    char actor_type[WEBRTC_ACTIVITY_ACTOR_TYPE_CAP];
    char agent[WEBRTC_ACTIVITY_NAME_CAP];
    char model[WEBRTC_ACTIVITY_NAME_CAP];
    char token[WEBRTC_ACTIVITY_NAME_CAP];
    char role[WEBRTC_ACTIVITY_ROLE_CAP];
    char source[WEBRTC_ACTIVITY_SOURCE_CAP];
    uint32_t calls;
    uint32_t ok_calls;
    uint32_t denied_calls;
    uint32_t error_calls;
    uint32_t input_calls;
    uint32_t view_calls;
    uint64_t req_bytes;
    uint64_t resp_bytes;
    uint64_t total_dur_ms;
    uint32_t max_dur_ms;
    int64_t last_unix_sec;
} webrtc_transport_activity_actor_stats_t;

typedef struct {
    uint32_t tx_bps;
    uint32_t rx_bps;
    uint32_t api_tx_bps;
    uint32_t api_rx_bps;
} webrtc_transport_net_sample_t;

typedef struct {
    int64_t unix_sec;
    uint64_t udp_tx_bytes;
    uint64_t udp_rx_bytes;
    uint64_t api_tx_bytes;
    uint64_t api_rx_bytes;
    uint32_t mcp_calls;
    uint32_t denied_calls;
    uint32_t peak_tx_bps;
    uint32_t peak_rx_bps;
} webrtc_transport_net_minute_t;

typedef struct {
    bool chain_intact;
    uint32_t verified_lines;
    uint32_t v1_lines;
    uint32_t broken_seq;
    uint32_t first_seq;
    uint32_t last_seq;
    char head_hash[WEBRTC_ACTIVITY_HASH_HEX_CAP];
} webrtc_transport_chain_status_t;

typedef struct {
    uint64_t now_ms;
    bool viewer_connected;
    char viewer_source[WEBRTC_ACTIVITY_SOURCE_CAP];
    char viewer_peer[WEBRTC_ACTIVITY_NAME_CAP];
    uint64_t viewer_connected_ms;
    uint32_t tx_bps;
    uint32_t rx_bps;
    uint32_t udp_tx_bps;
    uint32_t udp_rx_bps;
    uint32_t api_tx_bps;
    uint32_t api_rx_bps;
    uint64_t udp_tx_bytes;
    uint64_t udp_rx_bytes;
    uint64_t api_tx_bytes;
    uint64_t api_rx_bytes;
    bool sd_card_available;
    uint64_t sd_file_bytes;
    uint32_t sd_flushed_lines;
    size_t sd_pending_bytes;
    uint8_t sd_segments;
    uint32_t head_seq;
    char head_hash[WEBRTC_ACTIVITY_HASH_HEX_CAP];
    webrtc_transport_activity_totals_t totals;
    size_t actor_count;
    webrtc_transport_activity_actor_stats_t actors[WEBRTC_ACTIVITY_ACTOR_CAP];
    size_t series_60s_count;
    webrtc_transport_net_sample_t series_60s[WEBRTC_ACTIVITY_SERIES_60S_CAP];
    size_t series_60m_count;
    webrtc_transport_net_minute_t series_60m[WEBRTC_ACTIVITY_SERIES_60M_CAP];
    bool has_active_agent;
    bool active_agent_is_input;
    webrtc_transport_activity_event_t active_agent;
    size_t event_count;
    webrtc_transport_activity_event_t events[WEBRTC_ACTIVITY_RING_CAP];
} webrtc_transport_activity_snapshot_t;

void webrtc_transport_get_activity_snapshot(
    webrtc_transport_activity_snapshot_t *out);

#define WEBRTC_ACTIVITY_SUMMARY_ACTORS_MAX 3U

typedef struct {
    uint32_t seq;
    bool is_input;
    bool in_flight;
    bool agent_is_token;
    char role[WEBRTC_ACTIVITY_ROLE_CAP];
    char agent[33];
    char model[33];
    char action[40];
} webrtc_transport_active_actor_t;

typedef struct {
    uint64_t now_ms;
    bool viewer_connected;
    char viewer_source[WEBRTC_ACTIVITY_SOURCE_CAP];
    char viewer_peer[WEBRTC_ACTIVITY_NAME_CAP];
    uint64_t viewer_connected_ms;
    uint32_t tx_bps;
    uint32_t rx_bps;
    bool sd_card_available;
    uint64_t sd_file_bytes;
    uint32_t agent_calls;
    uint32_t agent_input_calls;
    uint32_t denied_calls;
    bool has_active_agent;
    bool active_agent_is_input;
    char active_agent[WEBRTC_ACTIVITY_NAME_CAP];
    char active_token[WEBRTC_ACTIVITY_NAME_CAP];
    char active_model[WEBRTC_ACTIVITY_NAME_CAP];
    char active_action[WEBRTC_ACTIVITY_ACTION_CAP];
    bool has_last_agent;
    bool last_agent_is_token;
    char last_agent[WEBRTC_ACTIVITY_NAME_CAP];
    char last_model[WEBRTC_ACTIVITY_NAME_CAP];
    uint8_t active_actor_count;
    webrtc_transport_active_actor_t active_actors[WEBRTC_ACTIVITY_SUMMARY_ACTORS_MAX];
} webrtc_transport_activity_summary_t;

void webrtc_transport_get_activity_summary(
    webrtc_transport_activity_summary_t *out);

bool webrtc_transport_is_kvm_busy(bool *viewer_streaming_out);

#ifdef __cplusplus
}
#endif
