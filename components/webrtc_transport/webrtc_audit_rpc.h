/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"

#define WEBRTC_AUDIT_CTX_RESTRICTED ((void *)(uintptr_t)0U)
#define WEBRTC_AUDIT_CTX_ADMIN ((void *)(uintptr_t)1U)
#define WEBRTC_AUDIT_CTX_PEER_LITE_ONLY ((void *)(uintptr_t)2U)

bool webrtc_audit_build_activity_state_json(const cJSON *params, cJSON *result,
                                            void *auth_ctx);
bool webrtc_audit_build_ledger_json(const cJSON *params, cJSON *result);
bool webrtc_audit_build_network_summary_json(cJSON *result, bool is_admin);
