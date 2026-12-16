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
#define WEBRTC_ACTIVITY_RING_CAP 16U
#define WEBRTC_ACTIVITY_ACTIVE_WINDOW_MS 20000U

typedef struct {
    uint32_t seq;
    uint64_t at_ms;
    int64_t unix_sec;
    uint64_t age_ms;
    bool active;
    bool in_flight;
    bool is_input;
    bool from_sd;
    char token[WEBRTC_ACTIVITY_NAME_CAP];
    char agent[WEBRTC_ACTIVITY_NAME_CAP];
    char model[WEBRTC_ACTIVITY_NAME_CAP];
    char client[WEBRTC_ACTIVITY_CLIENT_CAP];
    char mcp_client[WEBRTC_ACTIVITY_NAME_CAP];
    char role[WEBRTC_ACTIVITY_ROLE_CAP];
    char source[WEBRTC_ACTIVITY_SOURCE_CAP];
    char peer[WEBRTC_ACTIVITY_NAME_CAP];
    char action[WEBRTC_ACTIVITY_ACTION_CAP];
} webrtc_transport_activity_event_t;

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
    bool has_active_agent;
    bool active_agent_is_input;
    webrtc_transport_activity_event_t active_agent;
    size_t event_count;
    webrtc_transport_activity_event_t events[WEBRTC_ACTIVITY_RING_CAP];
} webrtc_transport_activity_snapshot_t;

void webrtc_transport_get_activity_snapshot(
    webrtc_transport_activity_snapshot_t *out);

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
    bool has_active_agent;
    bool active_agent_is_input;
    char active_agent[WEBRTC_ACTIVITY_NAME_CAP];
    char active_token[WEBRTC_ACTIVITY_NAME_CAP];
    char active_model[WEBRTC_ACTIVITY_NAME_CAP];
    char active_action[WEBRTC_ACTIVITY_ACTION_CAP];
    bool has_last_agent;
    char last_agent[WEBRTC_ACTIVITY_NAME_CAP];
    char last_model[WEBRTC_ACTIVITY_NAME_CAP];
} webrtc_transport_activity_summary_t;

void webrtc_transport_get_activity_summary(
    webrtc_transport_activity_summary_t *out);

#ifdef __cplusplus
}
#endif
