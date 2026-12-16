/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include "jetkvm_screen_activity.h"

#include <string.h>

#include <lvgl.h>

#include "ui/fonts.h"
#include "ui/screens.h"
#include "ui/styles.h"

static lv_obj_t *s_home_row;
static lv_obj_t *s_home_dot;
static lv_obj_t *s_home_label;
static lv_obj_t *s_status_viewer;
static lv_obj_t *s_status_agent;
static lv_obj_t *s_status_traffic;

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

static lv_obj_t *create_status_item(lv_obj_t *parent, const char *headline,
                                    const char *initial_value)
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

    lv_obj_t *value = lv_label_create(container);
    lv_obj_set_pos(value, 0, 0);
    lv_obj_set_size(value, LV_PCT(100), LV_SIZE_CONTENT);
    add_style_info_content_label(value);
    lv_label_set_text(value, initial_value);
    return value;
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
        lv_obj_set_style_pad_column(s_home_row, 6, LV_PART_MAIN);
        lv_obj_set_style_pad_left(s_home_row, 3, LV_PART_MAIN);
        lv_obj_remove_flag(s_home_row,
                           LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_home_row, LV_OBJ_FLAG_HIDDEN);

        s_home_dot = lv_obj_create(s_home_row);
        lv_obj_remove_style_all(s_home_dot);
        lv_obj_set_size(s_home_dot, 6, 6);
        lv_obj_set_style_radius(s_home_dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_home_dot, lv_color_hex(0x71717a),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_opa(s_home_dot, LV_OPA_COVER, LV_PART_MAIN);

        s_home_label = lv_label_create(s_home_row);
        lv_obj_set_width(s_home_label, 0);
        lv_obj_set_height(s_home_label, 16);
        lv_obj_set_flex_grow(s_home_label, 1);
        lv_label_set_long_mode(s_home_label, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(s_home_label, &ui_font_font_book16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_color(s_home_label, lv_color_hex(0xd4d4d8),
                                    LV_PART_MAIN);
        lv_label_set_text(s_home_label, "");
    }

    if (objects.device_id_container != NULL && s_status_viewer == NULL) {
        lv_obj_t *list = lv_obj_get_parent(objects.device_id_container);
        s_status_viewer = create_status_item(list, "Viewer", "None");
        s_status_agent = create_status_item(list, "MCP Agent", "None");
        s_status_traffic = create_status_item(list, "Traffic", "TX 0 / RX 0");
    }
}

void jetkvm_screen_activity_apply(uint8_t badge_kind,
                                  const char *home_activity,
                                  const char *status_viewer,
                                  const char *status_agent,
                                  const char *status_traffic,
                                  bool ipv6_active,
                                  bool hotspot_active)
{
    if (s_home_row != NULL) {
        bool show = !hotspot_active && !ipv6_active &&
                    home_activity != NULL && home_activity[0] != '\0';
        if (show) {
            lv_obj_remove_flag(s_home_row, LV_OBJ_FLAG_HIDDEN);
            uint32_t dot_hex = 0x71717a;
            if (badge_kind == 1U) {
                dot_hex = 0x38bdf8;
            } else if (badge_kind == 2U) {
                dot_hex = 0xc084fc;
            } else if (badge_kind == 3U) {
                dot_hex = 0x22c55e;
            }
            lv_obj_set_style_bg_color(s_home_dot, lv_color_hex(dot_hex),
                                      LV_PART_MAIN);
            set_label_if_changed(s_home_label, home_activity);
        } else {
            lv_obj_add_flag(s_home_row, LV_OBJ_FLAG_HIDDEN);
        }
    }
    set_label_if_changed(s_status_viewer,
                         status_viewer != NULL && status_viewer[0] != '\0' ?
                             status_viewer :
                             "None");
    set_label_if_changed(s_status_agent,
                         status_agent != NULL && status_agent[0] != '\0' ?
                             status_agent :
                             "None");
    set_label_if_changed(s_status_traffic,
                         status_traffic != NULL && status_traffic[0] != '\0' ?
                             status_traffic :
                             "TX 0 / RX 0");
}
