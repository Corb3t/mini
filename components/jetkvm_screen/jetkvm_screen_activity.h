/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

void jetkvm_screen_activity_init(void);
void jetkvm_screen_activity_apply(uint8_t badge_kind,
                                  const char *home_activity,
                                  const char *status_viewer,
                                  const char *status_agent,
                                  const char *status_traffic,
                                  bool ipv6_active,
                                  bool hotspot_active);
