/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "webrtc_activity_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WEBRTC_ACTIVITY_TOKEN_SLOTS 16U
#define WEBRTC_ACTIVITY_AUDIT_BUF_CAP 16384U
#define WEBRTC_KVM_INTERACT_HOLDOFF_MS 3500ULL

bool webrtc_activity_is_internal_daemon_actor(const char *agent,
                                              const char *token_name,
                                              const char *ua);
bool webrtc_activity_can_suppress_daemon_audit(const char *agent,
                                               const char *token_name,
                                               const char *ua,
                                               const char *token_client);
bool webrtc_activity_is_readonly_daemon_tool(const char *tool,
                                             const char *target);
void webrtc_activity_note_kvm_interaction(uint64_t now_ms);
void webrtc_activity_kvm_call_enter(void);
void webrtc_activity_kvm_call_exit(void);
uint32_t webrtc_activity_kvm_calls_in_flight(void);
bool webrtc_activity_is_kvm_busy(uint64_t now_ms, bool *viewer_streaming_out);

typedef struct {
    const char *token_id;
    const char *token_name;
    const char *header_agent;
    const char *header_model;
    const char *header_ua;
} webrtc_activity_actor_input_t;

typedef struct {
    char agent[WEBRTC_ACTIVITY_NAME_CAP];
    char model[WEBRTC_ACTIVITY_NAME_CAP];
    char mcp_client[WEBRTC_ACTIVITY_NAME_CAP];
} webrtc_activity_actor_t;

typedef struct {
    uint64_t now_ms;
    int64_t unix_sec;
    const char *kind;
    const char *actor_type;
    const char *outcome;
    uint16_t status;
    uint32_t dur_ms;
    uint32_t req_bytes;
    uint32_t resp_bytes;
    const char *token_id;
    const char *token_name;
    const char *client;
    const char *role;
    const char *source;
    const char *peer;
    const char *header_agent;
    const char *header_model;
    const char *header_ua;
    const char *tool;
    const char *target;
    const char *action;
    bool is_input;
    bool in_flight;
} webrtc_activity_record_t;

void webrtc_activity_reset(void);

void webrtc_activity_sha256_hex(const void *data, size_t len,
                                char hex_out[WEBRTC_ACTIVITY_HASH_HEX_CAP]);

void webrtc_activity_note_mcp_initialize(const char *token_id,
                                         const char *client_name,
                                         const char *client_version,
                                         const char *model,
                                         uint64_t now_ms);

void webrtc_activity_infer_ua(const char *ua, char *out, size_t cap);

void webrtc_activity_resolve_actor(const webrtc_activity_actor_input_t *in,
                                   webrtc_activity_actor_t *out,
                                   uint64_t now_ms);

uint32_t webrtc_activity_record(const webrtc_activity_record_t *rec,
                                webrtc_activity_actor_t *resolved_out);

uint32_t webrtc_activity_begin_call(const webrtc_activity_record_t *rec,
                                    webrtc_activity_actor_t *resolved_out);

void webrtc_activity_finish_call(uint32_t seq,
                                 uint64_t now_ms,
                                 uint32_t dur_ms,
                                 uint32_t req_bytes,
                                 uint32_t resp_bytes,
                                 uint16_t status,
                                 const char *outcome,
                                 const char *tool_override,
                                 const char *target_override,
                                 const char *action_override);

void webrtc_activity_end_call(uint32_t seq, uint64_t now_ms);

void webrtc_activity_record_auth_denied(uint64_t now_ms,
                                        int64_t unix_sec,
                                        const char *kind,
                                        uint16_t status,
                                        const char *source,
                                        const char *peer,
                                        const char *header_agent,
                                        const char *header_model,
                                        const char *header_ua,
                                        const char *action);

void webrtc_activity_record_role_denied(uint64_t now_ms,
                                        int64_t unix_sec,
                                        const char *token_id,
                                        const char *token_name,
                                        const char *client,
                                        const char *role,
                                        const char *source,
                                        const char *peer,
                                        const char *tool,
                                        const char *target,
                                        const char *action);

void webrtc_activity_record_control(uint64_t now_ms,
                                    int64_t unix_sec,
                                    const char *action,
                                    bool is_input);

void webrtc_activity_set_viewer(bool connected, const char *source,
                                const char *peer, uint64_t now_ms);

void webrtc_activity_add_udp_tx(size_t bytes);
void webrtc_activity_add_udp_rx(size_t bytes);
void webrtc_activity_add_api_tx(size_t bytes);
void webrtc_activity_add_api_rx(size_t bytes);

void webrtc_activity_sample_rates(uint64_t now_ms);

void webrtc_activity_get_snapshot_at(uint64_t now_ms,
                                     webrtc_transport_activity_snapshot_t *out);

void webrtc_activity_get_summary_at(uint64_t now_ms,
                                    webrtc_transport_activity_summary_t *out);

size_t webrtc_activity_pending_audit_bytes(void);

size_t webrtc_activity_peek_audit(char *out, size_t cap,
                                  uint32_t *lines_out);

void webrtc_activity_consume_audit(size_t bytes, uint32_t lines,
                                   bool card_available, uint64_t file_bytes,
                                   uint8_t segments);

void webrtc_activity_set_sd_status(bool card_available, uint64_t file_bytes,
                                   uint8_t segments);

void webrtc_activity_notify_sd_removed(void);

void webrtc_activity_anchor_empty_sd(void);

bool webrtc_activity_parse_jsonl_line(const char *line, size_t len,
                                      webrtc_transport_activity_event_t *out);

void webrtc_activity_verify_jsonl(const char *jsonl, size_t len,
                                  const char *expected_prev_hash,
                                  webrtc_transport_chain_status_t *out);

size_t webrtc_activity_hydrate_jsonl(const char *jsonl, size_t len);

bool webrtc_activity_is_hydrated(void);

#ifdef __cplusplus
}
#endif
