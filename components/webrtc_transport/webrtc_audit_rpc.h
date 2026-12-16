/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"

bool webrtc_audit_build_activity_state_json(const cJSON *params, cJSON *result);
bool webrtc_audit_build_ledger_json(const cJSON *params, cJSON *result);
bool webrtc_audit_build_network_summary_json(cJSON *result);
