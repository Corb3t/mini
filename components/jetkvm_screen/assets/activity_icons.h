/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdint.h>

#ifdef __has_include
    #if __has_include("lvgl.h")
        #ifndef LV_LVGL_H_INCLUDE_SIMPLE
            #define LV_LVGL_H_INCLUDE_SIMPLE
        #endif
    #endif
#endif

#if defined(LV_LVGL_H_INCLUDE_SIMPLE)
#include "lvgl.h"
#else
#include "lvgl/lvgl.h"
#endif

enum {
    JETKVM_ACT_ICON_NONE = 0,
    JETKVM_ACT_ICON_CLAUDE = 1,
    JETKVM_ACT_ICON_GEMINI = 2,
    JETKVM_ACT_ICON_OPENAI = 3,
    JETKVM_ACT_ICON_ANTIGRAVITY = 4,
    JETKVM_ACT_ICON_MCP = 5,
    JETKVM_ACT_ICON_EYE = 6,
    JETKVM_ACT_ICON_CODEX = 7,
    JETKVM_ACT_ICON_CURSOR = 8,
    JETKVM_ACT_ICON_LOCAL = 9,
    JETKVM_ACT_ICON_TAILSCALE = 10,
    JETKVM_ACT_ICON_CLOUD = 11,
    JETKVM_ACT_ICON_HOTSPOT = 12,
};

extern const lv_image_dsc_t img_act_arrow_up;
extern const lv_image_dsc_t img_act_arrow_down;
extern const lv_image_dsc_t img_act_claude;
extern const lv_image_dsc_t img_act_gemini;
extern const lv_image_dsc_t img_act_openai;
extern const lv_image_dsc_t img_act_antigravity;
extern const lv_image_dsc_t img_act_mcp;
extern const lv_image_dsc_t img_act_eye;
extern const lv_image_dsc_t img_act_codex;
extern const lv_image_dsc_t img_act_cursor;
extern const lv_image_dsc_t img_act_local;
extern const lv_image_dsc_t img_act_tailscale;
extern const lv_image_dsc_t img_act_cloud;
extern const lv_image_dsc_t img_act_hotspot;
extern const lv_image_dsc_t img_act_sd;
extern const lv_image_dsc_t img_act_ram;
extern const lv_image_dsc_t img_act_shield;
extern const lv_image_dsc_t img_act_clock;

const lv_image_dsc_t *jetkvm_activity_icon_image(uint8_t icon_id);
