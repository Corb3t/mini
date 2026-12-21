/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <lvgl.h>

#include "jetkvm_screen.h"

#define JETKVM_ACTIVITY_HOME_ICONS_MAX 3U
#define JETKVM_ACTIVITY_STATUS_AGENTS_MAX 3U

typedef struct {
    uint8_t badge_kind;
    uint8_t icon_id;
    uint8_t status_viewer_icon_id;
    uint8_t status_agent_icon_id;
    uint8_t home_icon_ids[JETKVM_ACTIVITY_HOME_ICONS_MAX];
    uint8_t home_icon_count;
    uint8_t home_spotlight_index;
    uint8_t home_extra_count;
    uint8_t active_agent_total;
    uint8_t status_agent_icon_ids[JETKVM_ACTIVITY_STATUS_AGENTS_MAX];
    uint8_t status_agent_count;
    const char *home_activity;
    const char *home_tx;
    const char *home_rx;
    const char *status_viewer;
    const char *status_agent;
    const char *status_agents[JETKVM_ACTIVITY_STATUS_AGENTS_MAX];
    const char *status_traffic;
    const char *hdmi_detail;
    uint8_t hdmi_tone;
    const char *usb_detail;
    uint8_t usb_tone;
    const char *link_badge;
    uint8_t link_tone;
    const char *sd_pill;
    uint8_t sd_tone;
    const char *ram_pill;
    uint8_t ram_tone;
    const char *sec_pill;
    uint8_t sec_tone;
    bool sec_is_uptime;
    bool ipv6_active;
    bool hotspot_active;
    bool hdmi_connected;
    bool usb_connected;
    uint32_t active_sessions;
    bool network_connected;
    bool kvm_busy;
    bool viewer_streaming;
} jetkvm_screen_activity_view_t;

typedef enum {
    JETKVM_HOME_VIEW_OVERVIEW = 0,
    JETKVM_HOME_VIEW_AI_OPS = 1,
    JETKVM_HOME_VIEW_NETWORK = 2,
    JETKVM_HOME_VIEW_DESK_HUB = 3,
    JETKVM_HOME_VIEW_COUNT = 4,
} jetkvm_home_view_mode_t;

void jetkvm_screen_activity_init(void);
void jetkvm_screen_activity_apply_header(uint8_t badge_kind,
                                         uint8_t icon_id,
                                         const char *header_status,
                                         uint32_t active_sessions,
                                         bool cloud_configured);
void jetkvm_screen_activity_apply(const jetkvm_screen_activity_view_t *view);
lv_obj_t *jetkvm_screen_activity_home_row(void);
lv_obj_t *jetkvm_screen_activity_view_panel(uint8_t mode);
void jetkvm_screen_activity_set_view_mode(uint8_t mode);
uint8_t jetkvm_screen_activity_get_view_mode(void);
uint8_t jetkvm_screen_activity_cycle_view_mode(void);
void jetkvm_screen_activity_finish_refr_pass(uint32_t refr_us);
