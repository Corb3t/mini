/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <lvgl.h>

void jetkvm_screen_activity_init(void);
void jetkvm_screen_activity_apply_header(uint8_t badge_kind,
                                         uint8_t icon_id,
                                         const char *header_status,
                                         uint32_t active_sessions,
                                         bool cloud_configured);
void jetkvm_screen_activity_apply(uint8_t badge_kind,
                                  uint8_t icon_id,
                                  uint8_t status_viewer_icon_id,
                                  uint8_t status_agent_icon_id,
                                  const char *home_activity,
                                  const char *home_tx,
                                  const char *home_rx,
                                  const char *status_viewer,
                                  const char *status_agent,
                                  const char *status_traffic,
                                  bool ipv6_active,
                                  bool hotspot_active);
lv_obj_t *jetkvm_screen_activity_home_row(void);
