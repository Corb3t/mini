/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include "jetkvm_screen_activity.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <lvgl.h>

#include "assets/activity_icons.h"
#include "ui/fonts.h"
#include "ui/screens.h"
#include "ui/styles.h"

static lv_obj_t *s_home_row;
static lv_obj_t *s_home_agent_icon;
static lv_obj_t *s_home_label;
static lv_obj_t *s_home_tx_icon;
static lv_obj_t *s_home_tx_label;
static lv_obj_t *s_home_rx_icon;
static lv_obj_t *s_home_rx_label;
static lv_obj_t *s_status_viewer_icon;
static lv_obj_t *s_status_viewer;
static lv_obj_t *s_status_agent_icon;
static lv_obj_t *s_status_agent;
static lv_obj_t *s_status_tx_label;
static lv_obj_t *s_status_rx_label;

static void set_label_if_changed(lv_obj_t *label, const char *text)
{
    if (label == NULL || text == NULL) {
        return;
    }
    const char *current = lv_label_get_text(label);
    if (current == NULL || strcmp(current, text) != 0) {
        lv_label_set_text(label, text);
    }
}

static void set_obj_visible(lv_obj_t *obj, bool visible)
{
    if (obj == NULL) {
        return;
    }
    if (visible) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

static lv_obj_t *create_status_container(lv_obj_t *parent, const char *headline)
{
    lv_obj_t *container = lv_obj_create(parent);
    lv_obj_set_pos(container, 0, 0);
    lv_obj_set_size(container, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_left(container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_clear_flag(container, LV_OBJ_FLAG_SCROLLABLE);
    add_style_flex_column_start(container);
    lv_obj_set_style_pad_right(container, 10, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *title = lv_label_create(container);
    lv_obj_set_pos(title, 0, 0);
    lv_obj_set_size(title, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    add_style_info_headline_label(title);
    lv_label_set_text(title, headline);
    return container;
}

static lv_obj_t *create_inline_row(lv_obj_t *parent, int32_t pad_col)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, pad_col, LV_PART_MAIN);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return row;
}

void jetkvm_screen_activity_init(void)
{
    if (objects.home_info_mac_addr != NULL && s_home_row == NULL) {
        lv_obj_t *parent = lv_obj_get_parent(objects.home_info_mac_addr);
        s_home_row = lv_obj_create(parent);
        lv_obj_remove_style_all(s_home_row);
        lv_obj_set_size(s_home_row, LV_PCT(98), 16);
        lv_obj_set_flex_flow(s_home_row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(s_home_row, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(s_home_row, 5, LV_PART_MAIN);
        lv_obj_set_style_pad_left(s_home_row, 1, LV_PART_MAIN);
        lv_obj_remove_flag(s_home_row,
                           LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_home_row, LV_OBJ_FLAG_HIDDEN);

        s_home_agent_icon = lv_image_create(s_home_row);
        lv_obj_set_size(s_home_agent_icon, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_image_set_src(s_home_agent_icon, &img_act_mcp);
        lv_obj_add_flag(s_home_agent_icon, LV_OBJ_FLAG_HIDDEN);

        s_home_label = lv_label_create(s_home_row);
        lv_obj_set_width(s_home_label, 0);
        lv_obj_set_height(s_home_label, 16);
        lv_obj_set_flex_grow(s_home_label, 1);
        lv_label_set_long_mode(s_home_label, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(s_home_label, &ui_font_font_book16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_color(s_home_label, lv_color_hex(0xe4e4e7),
                                    LV_PART_MAIN);
        lv_label_set_text(s_home_label, "");
        lv_obj_add_flag(s_home_label, LV_OBJ_FLAG_HIDDEN);

        s_home_tx_icon = lv_image_create(s_home_row);
        lv_obj_set_size(s_home_tx_icon, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_image_set_src(s_home_tx_icon, &img_act_arrow_up);

        s_home_tx_label = lv_label_create(s_home_row);
        lv_obj_set_size(s_home_tx_label, LV_SIZE_CONTENT, 16);
        lv_obj_set_style_text_font(s_home_tx_label, &ui_font_font_book16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_color(s_home_tx_label, lv_color_hex(0xd4d4d8),
                                    LV_PART_MAIN);
        lv_label_set_text(s_home_tx_label, "0");

        s_home_rx_icon = lv_image_create(s_home_row);
        lv_obj_set_size(s_home_rx_icon, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_left(s_home_rx_icon, 6, LV_PART_MAIN);
        lv_image_set_src(s_home_rx_icon, &img_act_arrow_down);

        s_home_rx_label = lv_label_create(s_home_row);
        lv_obj_set_size(s_home_rx_label, LV_SIZE_CONTENT, 16);
        lv_obj_set_style_text_font(s_home_rx_label, &ui_font_font_book16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_color(s_home_rx_label, lv_color_hex(0xd4d4d8),
                                    LV_PART_MAIN);
        lv_label_set_text(s_home_rx_label, "0");
    }

    if (objects.device_id_container != NULL && s_status_viewer == NULL) {
        lv_obj_t *list = lv_obj_get_parent(objects.device_id_container);
        lv_obj_t *viewer_box = create_status_container(list, "Viewer");
        lv_obj_t *viewer_row = create_inline_row(viewer_box, 5);
        s_status_viewer_icon = lv_image_create(viewer_row);
        lv_obj_set_size(s_status_viewer_icon, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_image_set_src(s_status_viewer_icon, &img_act_eye);
        lv_obj_add_flag(s_status_viewer_icon, LV_OBJ_FLAG_HIDDEN);
        s_status_viewer = lv_label_create(viewer_row);
        lv_obj_set_width(s_status_viewer, 0);
        lv_obj_set_height(s_status_viewer, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(s_status_viewer, 1);
        add_style_info_content_label(s_status_viewer);
        lv_label_set_text(s_status_viewer, "None");

        lv_obj_t *agent_box = create_status_container(list, "MCP Agent");
        lv_obj_t *agent_row = create_inline_row(agent_box, 5);
        s_status_agent_icon = lv_image_create(agent_row);
        lv_obj_set_size(s_status_agent_icon, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_image_set_src(s_status_agent_icon, &img_act_mcp);
        lv_obj_add_flag(s_status_agent_icon, LV_OBJ_FLAG_HIDDEN);
        s_status_agent = lv_label_create(agent_row);
        lv_obj_set_width(s_status_agent, 0);
        lv_obj_set_height(s_status_agent, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(s_status_agent, 1);
        add_style_info_content_label(s_status_agent);
        lv_label_set_text(s_status_agent, "None");

        lv_obj_t *traffic_box = create_status_container(list, "Traffic");
        lv_obj_t *traffic_row = create_inline_row(traffic_box, 4);
        lv_obj_t *tx_img = lv_image_create(traffic_row);
        lv_image_set_src(tx_img, &img_act_arrow_up);
        s_status_tx_label = lv_label_create(traffic_row);
        lv_obj_set_size(s_status_tx_label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        add_style_info_content_label(s_status_tx_label);
        lv_label_set_text(s_status_tx_label, "0");
        lv_obj_t *rx_img = lv_image_create(traffic_row);
        lv_obj_set_style_pad_left(rx_img, 6, LV_PART_MAIN);
        lv_image_set_src(rx_img, &img_act_arrow_down);
        s_status_rx_label = lv_label_create(traffic_row);
        lv_obj_set_size(s_status_rx_label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        add_style_info_content_label(s_status_rx_label);
        lv_label_set_text(s_status_rx_label, "0");
    }
}

void jetkvm_screen_activity_apply_header(uint8_t badge_kind,
                                         uint8_t icon_id,
                                         const char *header_status,
                                         uint32_t active_sessions,
                                         bool cloud_configured)
{
    if (objects.cloud_status_label == NULL) {
        return;
    }
    lv_label_set_long_mode(objects.cloud_status_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_width(objects.cloud_status_label, 78, LV_PART_MAIN);

    if (header_status != NULL && header_status[0] != '\0') {
        set_label_if_changed(objects.cloud_status_label, header_status);
        uint32_t color = 0xffffffU;
        if (badge_kind == 1U) {
            color = 0x38bdf8U;
        } else if (badge_kind == 2U) {
            color = 0xc084fcU;
        } else if (badge_kind == 3U) {
            color = 0x22c55eU;
        }
        lv_obj_set_style_text_color(objects.cloud_status_label,
                                    lv_color_hex(color), LV_PART_MAIN);
    } else {
        char sessions[32];
        (void)snprintf(sessions, sizeof(sessions), "%" PRIu32 " active",
                       active_sessions);
        set_label_if_changed(objects.cloud_status_label, sessions);
        lv_obj_set_style_text_color(objects.cloud_status_label,
                                    lv_color_hex(0xffffffU), LV_PART_MAIN);
    }

    if (objects.cloud_status_icon != NULL) {
        const lv_image_dsc_t *icon = jetkvm_activity_icon_image(icon_id);
        if (icon != NULL) {
            set_obj_visible(objects.cloud_status_icon, true);
            lv_image_set_src(objects.cloud_status_icon, icon);
            lv_obj_set_style_opa(objects.cloud_status_icon, LV_OPA_COVER,
                                 LV_PART_MAIN);
        } else if (!cloud_configured) {
            set_obj_visible(objects.cloud_status_icon, false);
        }
    }
}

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
                                  bool hotspot_active)
{
    if (s_home_row != NULL) {
        bool allow = !hotspot_active && !ipv6_active;
        bool agent_mode = allow && (badge_kind == 1U || badge_kind == 2U) &&
                          home_activity != NULL && home_activity[0] != '\0';
        bool traffic_mode = allow && !agent_mode && home_tx != NULL &&
                            home_tx[0] != '\0' && home_rx != NULL &&
                            home_rx[0] != '\0';

        if (agent_mode) {
            const lv_image_dsc_t *icon = jetkvm_activity_icon_image(
                icon_id != JETKVM_ACT_ICON_NONE ? icon_id : JETKVM_ACT_ICON_MCP);
            set_obj_visible(s_home_row, true);
            set_obj_visible(s_home_agent_icon, icon != NULL);
            if (icon != NULL) {
                lv_image_set_src(s_home_agent_icon, icon);
            }
            set_obj_visible(s_home_label, true);
            set_label_if_changed(s_home_label, home_activity);
            set_obj_visible(s_home_tx_icon, false);
            set_obj_visible(s_home_tx_label, false);
            set_obj_visible(s_home_rx_icon, false);
            set_obj_visible(s_home_rx_label, false);
        } else if (traffic_mode) {
            set_obj_visible(s_home_row, true);
            set_obj_visible(s_home_agent_icon, false);
            set_obj_visible(s_home_label, false);
            set_obj_visible(s_home_tx_icon, true);
            set_obj_visible(s_home_tx_label, true);
            set_obj_visible(s_home_rx_icon, true);
            set_obj_visible(s_home_rx_label, true);
            set_label_if_changed(s_home_tx_label, home_tx);
            set_label_if_changed(s_home_rx_label, home_rx);
        } else {
            set_obj_visible(s_home_row, false);
        }
    }

    const lv_image_dsc_t *viewer_icon =
        jetkvm_activity_icon_image(status_viewer_icon_id);
    set_obj_visible(s_status_viewer_icon, viewer_icon != NULL);
    if (viewer_icon != NULL) {
        lv_image_set_src(s_status_viewer_icon, viewer_icon);
    }
    set_label_if_changed(s_status_viewer,
                         status_viewer != NULL && status_viewer[0] != '\0' ?
                             status_viewer :
                             "None");

    const lv_image_dsc_t *status_icon =
        jetkvm_activity_icon_image(status_agent_icon_id);
    set_obj_visible(s_status_agent_icon, status_icon != NULL);
    if (status_icon != NULL) {
        lv_image_set_src(s_status_agent_icon, status_icon);
    }
    set_label_if_changed(s_status_agent,
                         status_agent != NULL && status_agent[0] != '\0' ?
                             status_agent :
                             "None");

    const char *tx_val = (home_tx != NULL && home_tx[0] != '\0') ? home_tx : "0";
    const char *rx_val = (home_rx != NULL && home_rx[0] != '\0') ? home_rx : "0";
    set_label_if_changed(s_status_tx_label, tx_val);
    if (status_traffic != NULL && strstr(status_traffic, "(SD)") != NULL) {
        char rx_sd[24];
        (void)snprintf(rx_sd, sizeof(rx_sd), "%s (SD)", rx_val);
        set_label_if_changed(s_status_rx_label, rx_sd);
    } else {
        set_label_if_changed(s_status_rx_label, rx_val);
    }
}

lv_obj_t *jetkvm_screen_activity_home_row(void)
{
    return s_home_row;
}
