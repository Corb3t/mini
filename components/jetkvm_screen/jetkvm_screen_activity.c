/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include "jetkvm_screen_activity.h"
#include "jetkvm_screen_buttons.h"
#include "jetkvm_screen_deck.h"
#include "jetkvm_screen_mac_faces.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <lvgl.h>

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/semphr.h"
#include "local_display_settings.h"
#endif

#include "assets/activity_icons.h"
#include "ui/fonts.h"
#include "ui/screens.h"
#include "ui/styles.h"

static lv_obj_t *s_home_row;
static lv_obj_t *s_home_icon_strip;
static lv_obj_t *s_home_icons[JETKVM_ACTIVITY_HOME_ICONS_MAX];
static lv_obj_t *s_home_more_label;
static lv_obj_t *s_home_label;
static lv_obj_t *s_home_tx_icon;
static lv_obj_t *s_home_tx_label;
static lv_obj_t *s_home_rx_icon;
static lv_obj_t *s_home_rx_label;
static lv_obj_t *s_status_viewer_icon;
static lv_obj_t *s_status_viewer;
static lv_obj_t *s_status_agent_title;
static lv_obj_t *s_status_agent_rows[JETKVM_ACTIVITY_STATUS_AGENTS_MAX];
static lv_obj_t *s_status_agent_icons[JETKVM_ACTIVITY_STATUS_AGENTS_MAX];
static lv_obj_t *s_status_agent_labels[JETKVM_ACTIVITY_STATUS_AGENTS_MAX];
static lv_obj_t *s_status_tx_label;
static lv_obj_t *s_status_rx_label;
static lv_obj_t *s_home_net_row;
static lv_obj_t *s_net_tx_label;
static lv_obj_t *s_net_rx_label;
static lv_obj_t *s_net_link_label;
static lv_obj_t *s_home_pill_row;
static lv_obj_t *s_pill_sd;
static lv_obj_t *s_pill_sd_label;
static lv_obj_t *s_pill_ram;
static lv_obj_t *s_pill_ram_label;
static lv_obj_t *s_pill_sec;
static lv_obj_t *s_pill_sec_icon;
static lv_obj_t *s_pill_sec_label;

#define JETKVM_NET_HIST_LEN 16U

static uint8_t s_view_mode = JETKVM_HOME_VIEW_OVERVIEW;
static lv_obj_t *s_view_ai_panel;
static lv_obj_t *s_ai_viewer_icon;
static lv_obj_t *s_ai_viewer_label;
static lv_obj_t *s_ai_count_label;
static lv_obj_t *s_ai_rows[JETKVM_ACTIVITY_STATUS_AGENTS_MAX];
static lv_obj_t *s_ai_icons[JETKVM_ACTIVITY_STATUS_AGENTS_MAX];
static lv_obj_t *s_ai_labels[JETKVM_ACTIVITY_STATUS_AGENTS_MAX];
static lv_obj_t *s_ai_foot_label;

static lv_obj_t *s_view_net_panel;
static lv_obj_t *s_net_big_tx;
static lv_obj_t *s_net_big_rx;
static lv_obj_t *s_net_bars[JETKVM_NET_HIST_LEN];
static lv_obj_t *s_net_meta_label;
static uint32_t s_tx_hist[JETKVM_NET_HIST_LEN];
static uint8_t s_tx_hist_count;

static lv_obj_t *s_view_desk_panel;
static lv_obj_t *s_desk_title_label;
static lv_obj_t *s_desk_state_label;
static lv_obj_t *s_desk_value_label;
static lv_obj_t *s_desk_bars[JETKVM_DESK_CARD_BARS_MAX];
static lv_obj_t *s_desk_row_keys[JETKVM_DESK_CARD_ROWS_MAX];
static lv_obj_t *s_desk_row_vals[JETKVM_DESK_CARD_ROWS_MAX];
static lv_obj_t *s_desk_rows[JETKVM_DESK_CARD_ROWS_MAX];

#define JETKVM_FAMILY_CACHE_COUNT 4

#ifdef ESP_PLATFORM
static portMUX_TYPE s_desk_init_mux = portMUX_INITIALIZER_UNLOCKED;
static StaticSemaphore_t s_desk_mutex_buf;
static SemaphoreHandle_t s_desk_mutex;
static inline void desk_lock(void)
{
    SemaphoreHandle_t m = __atomic_load_n(&s_desk_mutex, __ATOMIC_ACQUIRE);
    if (__builtin_expect(m == NULL, 0)) {
        taskENTER_CRITICAL(&s_desk_init_mux);
        if (s_desk_mutex == NULL) {
            __atomic_store_n(&s_desk_mutex,
                             xSemaphoreCreateMutexStatic(&s_desk_mutex_buf),
                             __ATOMIC_RELEASE);
        }
        m = s_desk_mutex;
        taskEXIT_CRITICAL(&s_desk_init_mux);
    }
    (void)xSemaphoreTake(m, portMAX_DELAY);
}
static inline void desk_unlock(void)
{
    (void)xSemaphoreGive(s_desk_mutex);
}
static EXT_RAM_BSS_ATTR jetkvm_screen_desk_card_t s_desk_card;
static EXT_RAM_BSS_ATTR jetkvm_screen_mac_telemetry_t s_family_cards[JETKVM_FAMILY_CACHE_COUNT];
static EXT_RAM_BSS_ATTR jetkvm_screen_mac_telemetry_t s_preview_snapshot;
static EXT_RAM_BSS_ATTR jetkvm_screen_mac_telemetry_t s_mac_render_state;
static uint64_t s_mac_last_rendered_hash;
#else
static inline void desk_lock(void) {}
static inline void desk_unlock(void) {}
static jetkvm_screen_desk_card_t s_desk_card;
static jetkvm_screen_mac_telemetry_t s_family_cards[JETKVM_FAMILY_CACHE_COUNT];
static jetkvm_screen_mac_telemetry_t s_preview_snapshot;
static jetkvm_screen_mac_telemetry_t s_mac_render_state;
static uint64_t s_mac_last_rendered_hash;
#endif
typedef struct {
    uint8_t style;
    int8_t hdmi;
    int8_t usb;
    int16_t sessions;
    uint8_t issue;
    uint8_t contrast;
    uint32_t age_sec;
    bool valid;
} port_bar_draw_state_t;
static port_bar_draw_state_t s_port_bar_state;
static void on_mac_face_draw_main(lv_event_t *e);
static void on_port_bar_draw_main(lv_event_t *e);

static lv_obj_t *s_mac_face_img;
static lv_obj_t *s_port_bar_img;
static bool s_desk_has_card;
static bool s_desk_dirty;
static int64_t s_desk_updated_sec;
static bool s_family_has_data[JETKVM_FAMILY_CACHE_COUNT];
static bool s_family_dirty[JETKVM_FAMILY_CACHE_COUNT];
static int64_t s_family_updated_sec[JETKVM_FAMILY_CACHE_COUNT];
static bool s_preview_latched;
static uint8_t s_preview_latched_view = JETKVM_DECK_VIEW_INVALID;
static uint8_t s_active_native_layout;
static bool s_themed_native_active;
static bool s_last_bambu_done;
static bool s_last_bambu_held;
static bool s_last_unraid_problem;
static int64_t s_last_auto_cycle_sec;
static int64_t s_mac_last_render_sec;
static int64_t s_mac_last_raster_sec;
static uint32_t s_mac_local_tick;
static bool s_mac_has_rendered;
static bool s_mac_render_deferred;
static bool s_pending_layout_switch;
static bool s_public_fullbleed;
static uint8_t s_populated_view_mode = UINT8_MAX;
static bool s_populated_fullbleed;
static void (*s_view_change_hook)(void);
static void notify_view_changed(void);
static uint8_t s_mac_last_active_agents;
static bool s_hw_ports_known;
static bool s_hw_hdmi;
static bool s_hw_usb;
static uint32_t s_hw_sessions;
static bool s_hw_network = true;
static uint32_t s_port_bar_last_key = UINT32_MAX;
static uint8_t s_local_mcp_hist[JETKVM_MAC_HIST_LEN];
static uint8_t s_local_mcp_hist_len;
static bool s_local_layout_switch;
static int64_t s_last_busy_remote_switch_sec = INT64_MIN / 2;

static int native_family_idx(uint8_t layout)
{
    if (jetkvm_is_mac_face(layout)) {
        return 0;
    }
    if (jetkvm_is_bambu_face(layout)) {
        return 1;
    }
    if (jetkvm_is_unraid_face(layout)) {
        return 2;
    }
    if (jetkvm_is_network_face(layout)) {
        return 3;
    }
    return -1;
}

static int64_t desk_now_sec(void)
{
#ifdef ESP_PLATFORM
    return esp_timer_get_time() / 1000000LL;
#else
    return (int64_t)time(NULL);
#endif
}

void jetkvm_screen_set_desk_card(const jetkvm_screen_desk_card_t *card)
{
    if (card == NULL) {
        return;
    }
    desk_lock();
    s_desk_card = *card;
    s_desk_has_card = true;
    s_desk_dirty = true;
    s_desk_updated_sec = desk_now_sec() - (int64_t)card->age_sec;
    desk_unlock();

    bool switched = jetkvm_screen_deck_on_remote_desk_card(
        card->activate, card->force_activate, card->auto_switch);
    if (switched) {
        __atomic_store_n(&s_public_fullbleed,
                         __atomic_load_n(&s_themed_native_active, __ATOMIC_ACQUIRE),
                         __ATOMIC_RELEASE);
#ifdef ESP_PLATFORM
        local_display_notice();
#endif
        notify_view_changed();
    }
}

void jetkvm_screen_set_mac_telemetry(const jetkvm_screen_mac_telemetry_t *telemetry)
{
    if (telemetry == NULL) {
        return;
    }
    if (telemetry->layout == JETKVM_MAC_FACE_NONE) {
        bool switched = jetkvm_screen_deck_on_remote_desk_card(
            telemetry->activate, telemetry->force_activate,
            telemetry->auto_switch);
        uint8_t active_v = jetkvm_screen_deck_active_view();
        __atomic_store_n(&s_public_fullbleed,
                         jetkvm_deck_view_to_native_layout(active_v) != 0U ||
                             __atomic_load_n(&s_themed_native_active, __ATOMIC_ACQUIRE),
                         __ATOMIC_RELEASE);
        if (switched) {
#ifdef ESP_PLATFORM
            local_display_notice();
#endif
            notify_view_changed();
        }
        return;
    }
    int fi = native_family_idx(telemetry->layout);
    if (fi < 0) {
        return;
    }
    desk_lock();
    s_family_cards[fi] = *telemetry;
    s_family_has_data[fi] = true;
    s_family_dirty[fi] = true;
    s_family_updated_sec[fi] = desk_now_sec() - (int64_t)telemetry->age_sec;
    desk_unlock();

    uint64_t now_ms = jetkvm_screen_deck_clock_ms();
    if (fi == 1 && !telemetry->missing) {
        if (telemetry->bambu.done && !s_last_bambu_done) {
            (void)jetkvm_screen_deck_trigger_event(
                JETKVM_DECK_EVENT_BAMBU_DONE, JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE,
                "Print Complete", now_ms, 15000ULL);
        } else if (telemetry->bambu.held && !s_last_bambu_held) {
            (void)jetkvm_screen_deck_trigger_event(
                JETKVM_DECK_EVENT_BAMBU_ALERT, JETKVM_DECK_VIEW_BAMBU_JOB_TICKET,
                "Printer Paused", now_ms, 15000ULL);
        }
        s_last_bambu_done = telemetry->bambu.done;
        s_last_bambu_held = telemetry->bambu.held;
    } else if (fi == 2 && !telemetry->missing) {
        if (telemetry->unraid.problem && !s_last_unraid_problem) {
            (void)jetkvm_screen_deck_trigger_event(
                JETKVM_DECK_EVENT_HOMELAB_DOWN, JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY,
                "Homelab Alert", now_ms, 15000ULL);
        }
        s_last_unraid_problem = telemetry->unraid.problem;
    }

    bool switched = jetkvm_screen_deck_on_remote_native(
        telemetry->layout, telemetry->activate, telemetry->force_activate,
        telemetry->auto_switch);
    uint8_t active_v = jetkvm_screen_deck_active_view();
    uint8_t active_native = jetkvm_deck_view_to_native_layout(active_v);
    __atomic_store_n(&s_public_fullbleed,
                     active_native != 0U ||
                         __atomic_load_n(&s_themed_native_active, __ATOMIC_ACQUIRE),
                     __ATOMIC_RELEASE);
    if (switched) {
#ifdef ESP_PLATFORM
        local_display_notice();
#endif
        notify_view_changed();
    }
}

uint8_t jetkvm_screen_get_mac_face_layout(void)
{
    uint8_t active_v = jetkvm_screen_deck_active_view();
    return jetkvm_deck_view_to_native_layout(active_v);
}

static bool local_fullbleed_active(void)
{
    return (s_view_mode == JETKVM_HOME_VIEW_DESK_HUB &&
            s_active_native_layout != JETKVM_MAC_FACE_NONE) ||
           s_themed_native_active;
}

bool jetkvm_screen_mac_face_fullbleed_active(void)
{
    return __atomic_load_n(&s_public_fullbleed, __ATOMIC_ACQUIRE);
}

static uint32_t parse_rate_kbps(const char *txt)
{
    if (txt == NULL || txt[0] == '\0') {
        return 0U;
    }
    uint32_t whole = 0U;
    uint32_t frac = 0U;
    uint32_t frac_div = 1U;
    bool in_frac = false;
    char unit = '\0';
    for (const char *p = txt; *p != '\0'; ++p) {
        if (*p >= '0' && *p <= '9') {
            if (!in_frac) {
                whole = whole * 10U + (uint32_t)(*p - '0');
            } else if (frac_div < 100U) {
                frac = frac * 10U + (uint32_t)(*p - '0');
                frac_div *= 10U;
            }
        } else if (*p == '.') {
            in_frac = true;
        } else if (*p == 'M' || *p == 'm' || *p == 'K' || *p == 'k' || *p == 'G' || *p == 'g') {
            unit = *p;
            break;
        }
    }
    uint32_t scaled = whole * 100U + (frac * 100U) / frac_div;
    if (unit == 'G' || unit == 'g') {
        return scaled * 10000U;
    }
    if (unit == 'M' || unit == 'm') {
        return scaled * 10U;
    }
    if (unit == 'K' || unit == 'k') {
        return (scaled + 50U) / 100U;
    }
    return scaled > 0U ? 1U : 0U;
}

static void push_tx_sample(uint32_t kbps)
{
    if (s_tx_hist_count < JETKVM_NET_HIST_LEN) {
        s_tx_hist[s_tx_hist_count++] = kbps;
    } else {
        memmove(&s_tx_hist[0], &s_tx_hist[1],
                (JETKVM_NET_HIST_LEN - 1U) * sizeof(s_tx_hist[0]));
        s_tx_hist[JETKVM_NET_HIST_LEN - 1U] = kbps;
    }
}

static void format_age_span(char *buf, size_t cap, const char *prefix, int64_t age_sec)
{
    if (age_sec < 0) {
        age_sec = 0;
    }
    if (age_sec < 60) {
        (void)snprintf(buf, cap, "%s%" PRId64 "s ago", prefix, age_sec);
    } else if (age_sec < 3600) {
        (void)snprintf(buf, cap, "%s%" PRId64 "m ago", prefix, age_sec / 60);
    } else if (age_sec < 86400) {
        (void)snprintf(buf, cap, "%s%" PRId64 "h ago", prefix, age_sec / 3600);
    } else {
        (void)snprintf(buf, cap, "%s%" PRId64 "d ago", prefix, age_sec / 86400);
    }
}

static void sync_overlay_positions(bool show_desk)
{
    if (objects.home_screen == NULL) {
        return;
    }
    int32_t pad_l = lv_obj_get_style_pad_left(objects.home_screen, LV_PART_MAIN);
    int32_t pad_t = lv_obj_get_style_pad_top(objects.home_screen, LV_PART_MAIN);
    if (s_mac_face_img != NULL) {
        lv_obj_set_pos(s_mac_face_img, -pad_l, -pad_t);
    }
    if (s_port_bar_img != NULL) {
        int32_t bar_x = (pad_l >= 34 ? 13 : 0) - pad_l;
        int32_t bar_y = (pad_t >= 34 ? 26 : 0) - pad_t;
        lv_obj_set_pos(s_port_bar_img, bar_x, bar_y);
    }
    if (objects.home_header_container != NULL) {
        lv_obj_set_style_opa(objects.home_header_container,
                             show_desk ? LV_OPA_TRANSP : LV_OPA_COVER,
                             LV_PART_MAIN);
    }
}

static void update_view_visibility(void)
{
    bool show_overview = (s_view_mode == JETKVM_HOME_VIEW_OVERVIEW);
    bool show_ai = (s_view_mode == JETKVM_HOME_VIEW_AI_OPS);
    bool show_net = (s_view_mode == JETKVM_HOME_VIEW_NETWORK);
    bool show_mac_full = local_fullbleed_active();
    __atomic_store_n(&s_public_fullbleed, show_mac_full, __ATOMIC_RELEASE);
    bool show_desk = (s_view_mode == JETKVM_HOME_VIEW_DESK_HUB) && !show_mac_full;
    jetkvm_screen_deck_snapshot_t deck_snap;
    jetkvm_screen_deck_get_snapshot(&deck_snap);
    bool show_desk_bar = show_desk &&
                         deck_snap.port_bar_mode != JETKVM_DECK_PORT_BAR_HIDDEN &&
                         (deck_snap.port_bar_mode != JETKVM_DECK_PORT_BAR_AUTO ||
                          !s_hw_network || !s_hw_hdmi || !s_hw_usb || s_hw_sessions > 0U);
    sync_overlay_positions(show_desk_bar || show_mac_full);
    if (s_mac_face_img != NULL) {
        if (show_mac_full) {
            lv_obj_clear_flag(s_mac_face_img, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(s_mac_face_img);
        } else {
            lv_obj_add_flag(s_mac_face_img, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (s_port_bar_img != NULL) {
        if (show_desk_bar) {
            lv_obj_clear_flag(s_port_bar_img, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(s_port_bar_img);
        } else {
            lv_obj_add_flag(s_port_bar_img, LV_OBJ_FLAG_HIDDEN);
        }
    }
#if CONFIG_JETKVM_SCREEN_BUTTONS
    jetkvm_screen_buttons_set_fullbleed(show_mac_full);
#endif

    if (objects.home_info_container != NULL) {
        if (show_overview) {
            lv_obj_clear_flag(objects.home_info_container, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(objects.home_info_container, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (objects.divider != NULL) {
        if (show_overview) {
            lv_obj_clear_flag(objects.divider, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(objects.divider, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (objects.home_status_container != NULL) {
        if (show_overview) {
            lv_obj_clear_flag(objects.home_status_container, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(objects.home_status_container, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (s_view_ai_panel != NULL) {
        if (show_ai) {
            lv_obj_clear_flag(s_view_ai_panel, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_view_ai_panel, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (s_view_net_panel != NULL) {
        if (show_net) {
            lv_obj_clear_flag(s_view_net_panel, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_view_net_panel, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (s_view_desk_panel != NULL) {
        if (show_desk) {
            lv_obj_clear_flag(s_view_desk_panel, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_view_desk_panel, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static uint32_t tone_fg_hex(uint8_t tone)
{
    switch (tone) {
    case 1U: return 0x4ade80U;
    case 2U: return 0x38bdf8U;
    case 3U: return 0xc084fcU;
    case 4U: return 0xfbbf24U;
    case 5U: return 0xf87171U;
    default: return 0xa1a1aaU;
    }
}

static uint32_t tone_border_hex(uint8_t tone)
{
    switch (tone) {
    case 1U: return 0x22c55eU;
    case 2U: return 0x0ea5e9U;
    case 3U: return 0xa855f7U;
    case 4U: return 0xf59e0bU;
    case 5U: return 0xef4444U;
    default: return 0x3f3f46U;
    }
}

static uint32_t tone_bg_hex(uint8_t tone)
{
    switch (tone) {
    case 1U: return 0x052e16U;
    case 2U: return 0x082f49U;
    case 3U: return 0x2e1065U;
    case 4U: return 0x451a03U;
    case 5U: return 0x450a0aU;
    default: return 0x18181bU;
    }
}

static lv_obj_t *create_metric_pill(lv_obj_t *parent,
                                    const lv_image_dsc_t *icon,
                                    lv_obj_t **icon_out,
                                    lv_obj_t **label_out)
{
    lv_obj_t *pill = lv_obj_create(parent);
    lv_obj_remove_style_all(pill);
    lv_obj_set_height(pill, 22);
    lv_obj_set_width(pill, 0);
    lv_obj_set_flex_grow(pill, 1);
    lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_radius(pill, 6, LV_PART_MAIN);
    lv_obj_set_style_border_width(pill, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(pill, lv_color_hex(0x3f3f46U), LV_PART_MAIN);
    lv_obj_set_style_border_opa(pill, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(pill, lv_color_hex(0x18181bU), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(pill, 3, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(pill, 2, LV_PART_MAIN);
    lv_obj_set_style_pad_column(pill, 3, LV_PART_MAIN);
    lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *ic = lv_image_create(pill);
    lv_obj_set_size(ic, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_image_set_src(ic, icon);
    if (icon_out != NULL) {
        *icon_out = ic;
    }

    lv_obj_t *lbl = lv_label_create(pill);
    lv_obj_set_size(lbl, LV_SIZE_CONTENT, 16);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(lbl, &ui_font_font_book16, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xe4e4e7U), LV_PART_MAIN);
    lv_label_set_text(lbl, "-");
    if (label_out != NULL) {
        *label_out = lbl;
    }
    return pill;
}

static void set_label_if_changed(lv_obj_t *label, const char *text);

static void style_metric_pill(lv_obj_t *pill, lv_obj_t *label,
                              const char *text, uint8_t tone)
{
    if (pill == NULL || label == NULL) {
        return;
    }
    uint32_t bg = tone >= 4U ? tone_bg_hex(tone) : 0x12161fU;
    uint32_t border = tone >= 4U ? tone_border_hex(tone) : 0x27303fU;
    uint32_t fg = tone >= 4U ? tone_fg_hex(tone)
        : (tone == 2U ? 0x93c5fdU : (tone == 3U ? 0xd8b4feU : 0xcbd5e1U));
    lv_obj_set_style_bg_color(pill, lv_color_hex(bg), LV_PART_MAIN);
    lv_obj_set_style_border_color(pill, lv_color_hex(border), LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_hex(fg), LV_PART_MAIN);
    set_label_if_changed(label, (text != NULL && text[0] != '\0') ? text : "-");
}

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

static void set_image_src_if_changed(lv_obj_t *img, const void *src)
{
    if (img != NULL && lv_image_get_src(img) != src) {
        lv_image_set_src(img, src);
    }
}

static lv_obj_t *create_status_container(lv_obj_t *parent,
                                         const char *headline,
                                         lv_obj_t **title_out)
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
    if (title_out != NULL) {
        *title_out = title;
    }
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

static void on_deck_view_synced(uint8_t active_view, bool immediate);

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
        lv_obj_set_style_pad_column(s_home_row, 4, LV_PART_MAIN);
        lv_obj_set_style_pad_left(s_home_row, 1, LV_PART_MAIN);
        lv_obj_remove_flag(s_home_row,
                           LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_home_row, LV_OBJ_FLAG_HIDDEN);

        s_home_icon_strip = lv_obj_create(s_home_row);
        lv_obj_remove_style_all(s_home_icon_strip);
        lv_obj_set_size(s_home_icon_strip, LV_SIZE_CONTENT, 16);
        lv_obj_set_flex_flow(s_home_icon_strip, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(s_home_icon_strip, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(s_home_icon_strip, 2, LV_PART_MAIN);
        lv_obj_remove_flag(s_home_icon_strip,
                           LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_home_icon_strip, LV_OBJ_FLAG_HIDDEN);

        for (size_t i = 0U; i < JETKVM_ACTIVITY_HOME_ICONS_MAX; ++i) {
            s_home_icons[i] = lv_image_create(s_home_icon_strip);
            lv_obj_set_size(s_home_icons[i], LV_SIZE_CONTENT, LV_SIZE_CONTENT);
            lv_image_set_src(s_home_icons[i], &img_act_mcp);
            lv_obj_add_flag(s_home_icons[i], LV_OBJ_FLAG_HIDDEN);
        }

        s_home_more_label = lv_label_create(s_home_icon_strip);
        lv_obj_set_size(s_home_more_label, LV_SIZE_CONTENT, 16);
        lv_obj_set_style_text_font(s_home_more_label, &ui_font_font_book16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_color(s_home_more_label, lv_color_hex(0xa1a1aa),
                                    LV_PART_MAIN);
        lv_label_set_text(s_home_more_label, "");
        lv_obj_add_flag(s_home_more_label, LV_OBJ_FLAG_HIDDEN);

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

    if (objects.home_status_container != NULL && s_home_net_row == NULL) {
        lv_obj_t *home_root = lv_obj_get_parent(objects.home_status_container);
        if (home_root != NULL) {
            lv_obj_set_style_pad_row(home_root, 4,
                                     LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_pad_top(home_root, 6,
                                     LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_pad_bottom(home_root, 4,
                                        LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_clear_flag(home_root, LV_OBJ_FLAG_SCROLLABLE);
        }
        if (objects.home_info_container != NULL) {
            lv_obj_set_height(objects.home_info_container, LV_SIZE_CONTENT);
            lv_obj_set_style_pad_row(objects.home_info_container, 2,
                                     LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_pad_top(objects.home_info_container, 0,
                                     LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_pad_bottom(objects.home_info_container, 0,
                                        LV_PART_MAIN | LV_STATE_DEFAULT);
        }
        lv_obj_set_style_pad_row(objects.home_status_container, 3,
                                 LV_PART_MAIN | LV_STATE_DEFAULT);

        s_home_net_row = lv_obj_create(objects.home_status_container);
        lv_obj_remove_style_all(s_home_net_row);
        lv_obj_set_size(s_home_net_row, LV_PCT(100), 18);
        lv_obj_set_flex_flow(s_home_net_row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(s_home_net_row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_remove_flag(s_home_net_row,
                           LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_home_net_row, LV_OBJ_FLAG_HIDDEN);

        lv_obj_t *net_left = lv_obj_create(s_home_net_row);
        lv_obj_remove_style_all(net_left);
        lv_obj_set_size(net_left, LV_SIZE_CONTENT, 18);
        lv_obj_set_flex_flow(net_left, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(net_left, LV_FLEX_ALIGN_START,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(net_left, 3, LV_PART_MAIN);
        lv_obj_remove_flag(net_left,
                           LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

        lv_obj_t *tx_ic = lv_image_create(net_left);
        lv_obj_set_size(tx_ic, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_image_set_src(tx_ic, &img_act_arrow_up);

        s_net_tx_label = lv_label_create(net_left);
        lv_obj_set_size(s_net_tx_label, LV_SIZE_CONTENT, 16);
        lv_obj_set_style_text_font(s_net_tx_label, &ui_font_font_book16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_color(s_net_tx_label, lv_color_hex(0x4ade80U),
                                    LV_PART_MAIN);
        lv_label_set_text(s_net_tx_label, "0");

        lv_obj_t *rx_ic = lv_image_create(net_left);
        lv_obj_set_size(rx_ic, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_left(rx_ic, 5, LV_PART_MAIN);
        lv_image_set_src(rx_ic, &img_act_arrow_down);

        s_net_rx_label = lv_label_create(net_left);
        lv_obj_set_size(s_net_rx_label, LV_SIZE_CONTENT, 16);
        lv_obj_set_style_text_font(s_net_rx_label, &ui_font_font_book16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_color(s_net_rx_label, lv_color_hex(0x38bdf8U),
                                    LV_PART_MAIN);
        lv_label_set_text(s_net_rx_label, "0");

        s_net_link_label = lv_label_create(s_home_net_row);
        lv_obj_set_size(s_net_link_label, LV_SIZE_CONTENT, 16);
        lv_obj_set_style_text_font(s_net_link_label, &ui_font_font_book16,
                                   LV_PART_MAIN);
        lv_obj_set_style_text_color(s_net_link_label, lv_color_hex(0xa1a1aaU),
                                    LV_PART_MAIN);
        lv_label_set_text(s_net_link_label, "");

        s_home_pill_row = lv_obj_create(objects.home_status_container);
        lv_obj_remove_style_all(s_home_pill_row);
        lv_obj_set_size(s_home_pill_row, LV_PCT(100), 22);
        lv_obj_set_flex_flow(s_home_pill_row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(s_home_pill_row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(s_home_pill_row, 4, LV_PART_MAIN);
        lv_obj_set_style_pad_top(s_home_pill_row, 1, LV_PART_MAIN);
        lv_obj_remove_flag(s_home_pill_row,
                           LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_home_pill_row, LV_OBJ_FLAG_HIDDEN);

        s_pill_sd = create_metric_pill(s_home_pill_row, &img_act_sd, NULL,
                                       &s_pill_sd_label);
        s_pill_ram = create_metric_pill(s_home_pill_row, &img_act_ram, NULL,
                                        &s_pill_ram_label);
        s_pill_sec = create_metric_pill(s_home_pill_row, &img_act_shield,
                                        &s_pill_sec_icon, &s_pill_sec_label);
    }

    if (objects.device_id_container != NULL && s_status_viewer == NULL) {
        lv_obj_t *list = lv_obj_get_parent(objects.device_id_container);
        lv_obj_t *viewer_box = create_status_container(list, "Viewer", NULL);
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

        lv_obj_t *agent_box =
            create_status_container(list, "MCP Agent", &s_status_agent_title);
        for (size_t i = 0U; i < JETKVM_ACTIVITY_STATUS_AGENTS_MAX; ++i) {
            s_status_agent_rows[i] = create_inline_row(agent_box, 5);
            if (i > 0U) {
                lv_obj_set_style_pad_top(s_status_agent_rows[i], 2,
                                         LV_PART_MAIN);
                lv_obj_add_flag(s_status_agent_rows[i], LV_OBJ_FLAG_HIDDEN);
            }
            s_status_agent_icons[i] = lv_image_create(s_status_agent_rows[i]);
            lv_obj_set_size(s_status_agent_icons[i], LV_SIZE_CONTENT,
                            LV_SIZE_CONTENT);
            lv_image_set_src(s_status_agent_icons[i], &img_act_mcp);
            lv_obj_add_flag(s_status_agent_icons[i], LV_OBJ_FLAG_HIDDEN);
            s_status_agent_labels[i] = lv_label_create(s_status_agent_rows[i]);
            lv_obj_set_width(s_status_agent_labels[i], 0);
            lv_obj_set_height(s_status_agent_labels[i], LV_SIZE_CONTENT);
            lv_obj_set_flex_grow(s_status_agent_labels[i], 1);
            add_style_info_content_label(s_status_agent_labels[i]);
            lv_label_set_text(s_status_agent_labels[i], i == 0U ? "None" : "");
        }

        lv_obj_t *traffic_box = create_status_container(list, "Traffic", NULL);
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

    if (objects.home_status_container != NULL && s_view_ai_panel == NULL) {
        lv_obj_t *home_root = lv_obj_get_parent(objects.home_status_container);
        if (home_root != NULL) {
            s_view_ai_panel = lv_obj_create(home_root);
            lv_obj_remove_style_all(s_view_ai_panel);
            lv_obj_set_size(s_view_ai_panel, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_flex_grow(s_view_ai_panel, 1);
            lv_obj_set_flex_flow(s_view_ai_panel, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_pad_row(s_view_ai_panel, 4, LV_PART_MAIN);
            lv_obj_set_style_pad_hor(s_view_ai_panel, 2, LV_PART_MAIN);
            lv_obj_remove_flag(s_view_ai_panel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(s_view_ai_panel, LV_OBJ_FLAG_HIDDEN);

            lv_obj_t *ai_hdr = lv_obj_create(s_view_ai_panel);
            lv_obj_remove_style_all(ai_hdr);
            lv_obj_set_size(ai_hdr, LV_PCT(100), 20);
            lv_obj_set_flex_flow(ai_hdr, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(ai_hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_remove_flag(ai_hdr, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            lv_obj_t *ai_title = lv_label_create(ai_hdr);
            lv_obj_set_style_text_font(ai_title, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(ai_title, lv_color_hex(0xc084fcU), LV_PART_MAIN);
            lv_label_set_text(ai_title, "AI / MCP OPS");

            s_ai_count_label = lv_label_create(ai_hdr);
            lv_obj_set_style_text_font(s_ai_count_label, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_ai_count_label, lv_color_hex(0x38bdf8U), LV_PART_MAIN);
            lv_label_set_text(s_ai_count_label, "2/4");

            lv_obj_t *viewer_card = lv_obj_create(s_view_ai_panel);
            lv_obj_remove_style_all(viewer_card);
            lv_obj_set_size(viewer_card, LV_PCT(100), 22);
            lv_obj_set_flex_flow(viewer_card, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(viewer_card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_radius(viewer_card, 6, LV_PART_MAIN);
            lv_obj_set_style_bg_color(viewer_card, lv_color_hex(0x111827U), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(viewer_card, LV_OPA_COVER, LV_PART_MAIN);
            lv_obj_set_style_border_width(viewer_card, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(viewer_card, lv_color_hex(0x1f2937U), LV_PART_MAIN);
            lv_obj_set_style_pad_hor(viewer_card, 6, LV_PART_MAIN);
            lv_obj_set_style_pad_column(viewer_card, 5, LV_PART_MAIN);
            lv_obj_remove_flag(viewer_card, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            s_ai_viewer_icon = lv_image_create(viewer_card);
            lv_image_set_src(s_ai_viewer_icon, &img_act_mcp);
            s_ai_viewer_label = lv_label_create(viewer_card);
            lv_obj_set_size(s_ai_viewer_label, 0, 18);
            lv_obj_set_flex_grow(s_ai_viewer_label, 1);
            lv_label_set_long_mode(s_ai_viewer_label, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_font(s_ai_viewer_label, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_ai_viewer_label, lv_color_hex(0xe4e4e7U), LV_PART_MAIN);
            lv_label_set_text(s_ai_viewer_label, "Viewer: None");

            for (size_t i = 0U; i < JETKVM_ACTIVITY_STATUS_AGENTS_MAX; ++i) {
                s_ai_rows[i] = lv_obj_create(s_view_ai_panel);
                lv_obj_remove_style_all(s_ai_rows[i]);
                lv_obj_set_size(s_ai_rows[i], LV_PCT(100), 22);
                lv_obj_set_flex_flow(s_ai_rows[i], LV_FLEX_FLOW_ROW);
                lv_obj_set_flex_align(s_ai_rows[i], LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
                lv_obj_set_style_radius(s_ai_rows[i], 5, LV_PART_MAIN);
                lv_obj_set_style_bg_color(s_ai_rows[i], lv_color_hex(0x18181bU), LV_PART_MAIN);
                lv_obj_set_style_bg_opa(s_ai_rows[i], LV_OPA_COVER, LV_PART_MAIN);
                lv_obj_set_style_border_width(s_ai_rows[i], 1, LV_PART_MAIN);
                lv_obj_set_style_border_color(s_ai_rows[i], lv_color_hex(0x3f3f46U), LV_PART_MAIN);
                lv_obj_set_style_pad_hor(s_ai_rows[i], 6, LV_PART_MAIN);
                lv_obj_set_style_pad_column(s_ai_rows[i], 5, LV_PART_MAIN);
                lv_obj_remove_flag(s_ai_rows[i], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

                s_ai_icons[i] = lv_image_create(s_ai_rows[i]);
                lv_image_set_src(s_ai_icons[i], &img_act_mcp);

                s_ai_labels[i] = lv_label_create(s_ai_rows[i]);
                lv_obj_set_size(s_ai_labels[i], 0, 18);
                lv_obj_set_flex_grow(s_ai_labels[i], 1);
                lv_label_set_long_mode(s_ai_labels[i], LV_LABEL_LONG_DOT);
                lv_obj_set_style_text_font(s_ai_labels[i], &ui_font_font_book16, LV_PART_MAIN);
                lv_obj_set_style_text_color(s_ai_labels[i], lv_color_hex(0xf4f4f5U), LV_PART_MAIN);
                lv_label_set_text(s_ai_labels[i], i == 0U ? "No active MCP" : "");
                if (i > 0U) {
                    lv_obj_add_flag(s_ai_rows[i], LV_OBJ_FLAG_HIDDEN);
                }
            }

            s_ai_foot_label = lv_label_create(s_view_ai_panel);
            lv_obj_set_width(s_ai_foot_label, LV_PCT(100));
            lv_label_set_long_mode(s_ai_foot_label, LV_LABEL_LONG_CLIP);
            lv_obj_set_style_text_font(s_ai_foot_label, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_ai_foot_label, lv_color_hex(0x94a3b8U), LV_PART_MAIN);
            lv_label_set_text(s_ai_foot_label, "SW2: Next view  SW3: Menu");

            s_view_net_panel = lv_obj_create(home_root);
            lv_obj_remove_style_all(s_view_net_panel);
            lv_obj_set_size(s_view_net_panel, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_flex_grow(s_view_net_panel, 1);
            lv_obj_set_flex_flow(s_view_net_panel, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_pad_row(s_view_net_panel, 6, LV_PART_MAIN);
            lv_obj_set_style_pad_hor(s_view_net_panel, 2, LV_PART_MAIN);
            lv_obj_remove_flag(s_view_net_panel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(s_view_net_panel, LV_OBJ_FLAG_HIDDEN);

            lv_obj_t *net_hdr = lv_obj_create(s_view_net_panel);
            lv_obj_remove_style_all(net_hdr);
            lv_obj_set_size(net_hdr, LV_PCT(100), 20);
            lv_obj_set_flex_flow(net_hdr, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(net_hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_remove_flag(net_hdr, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            lv_obj_t *net_title = lv_label_create(net_hdr);
            lv_obj_set_style_text_font(net_title, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(net_title, lv_color_hex(0x38bdf8U), LV_PART_MAIN);
            lv_label_set_text(net_title, "NETWORK LIVE");

            lv_obj_t *net_pg = lv_label_create(net_hdr);
            lv_obj_set_style_text_font(net_pg, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(net_pg, lv_color_hex(0x94a3b8U), LV_PART_MAIN);
            lv_label_set_text(net_pg, "3/4");

            lv_obj_t *rate_row = lv_obj_create(s_view_net_panel);
            lv_obj_remove_style_all(rate_row);
            lv_obj_set_size(rate_row, LV_PCT(100), 24);
            lv_obj_set_flex_flow(rate_row, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(rate_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_remove_flag(rate_row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            s_net_big_tx = lv_label_create(rate_row);
            lv_obj_set_style_text_font(s_net_big_tx, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_net_big_tx, lv_color_hex(0x4ade80U), LV_PART_MAIN);
            lv_label_set_text(s_net_big_tx, "TX 0");

            s_net_big_rx = lv_label_create(rate_row);
            lv_obj_set_style_text_font(s_net_big_rx, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_net_big_rx, lv_color_hex(0x38bdf8U), LV_PART_MAIN);
            lv_label_set_text(s_net_big_rx, "RX 0");

            lv_obj_t *chart_box = lv_obj_create(s_view_net_panel);
            lv_obj_remove_style_all(chart_box);
            lv_obj_set_size(chart_box, LV_PCT(100), 66);
            lv_obj_set_flex_flow(chart_box, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(chart_box, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
            lv_obj_set_style_radius(chart_box, 6, LV_PART_MAIN);
            lv_obj_set_style_bg_color(chart_box, lv_color_hex(0x0b1220U), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(chart_box, LV_OPA_COVER, LV_PART_MAIN);
            lv_obj_set_style_border_width(chart_box, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(chart_box, lv_color_hex(0x1e293bU), LV_PART_MAIN);
            lv_obj_set_style_pad_all(chart_box, 5, LV_PART_MAIN);
            lv_obj_set_style_pad_column(chart_box, 3, LV_PART_MAIN);
            lv_obj_remove_flag(chart_box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            for (size_t i = 0U; i < JETKVM_NET_HIST_LEN; ++i) {
                s_net_bars[i] = lv_obj_create(chart_box);
                lv_obj_remove_style_all(s_net_bars[i]);
                lv_obj_set_width(s_net_bars[i], 7);
                lv_obj_set_height(s_net_bars[i], 4);
                lv_obj_set_style_radius(s_net_bars[i], 2, LV_PART_MAIN);
                lv_obj_set_style_bg_color(s_net_bars[i], lv_color_hex(0x38bdf8U), LV_PART_MAIN);
                lv_obj_set_style_bg_opa(s_net_bars[i], LV_OPA_COVER, LV_PART_MAIN);
                lv_obj_remove_flag(s_net_bars[i], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            }

            s_net_meta_label = lv_label_create(s_view_net_panel);
            lv_obj_set_width(s_net_meta_label, LV_PCT(100));
            lv_label_set_long_mode(s_net_meta_label, LV_LABEL_LONG_CLIP);
            lv_obj_set_style_text_font(s_net_meta_label, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_net_meta_label, lv_color_hex(0x94a3b8U), LV_PART_MAIN);
            lv_label_set_text(s_net_meta_label, "Link: --  RAM: --");

            s_view_desk_panel = lv_obj_create(home_root);
            lv_obj_remove_style_all(s_view_desk_panel);
            lv_obj_set_size(s_view_desk_panel, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_flex_grow(s_view_desk_panel, 1);
            lv_obj_set_flex_flow(s_view_desk_panel, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_pad_row(s_view_desk_panel, 3, LV_PART_MAIN);
            lv_obj_set_style_pad_hor(s_view_desk_panel, 2, LV_PART_MAIN);
            lv_obj_remove_flag(s_view_desk_panel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(s_view_desk_panel, LV_OBJ_FLAG_HIDDEN);

            lv_obj_t *desk_hdr = lv_obj_create(s_view_desk_panel);
            lv_obj_remove_style_all(desk_hdr);
            lv_obj_set_size(desk_hdr, LV_PCT(100), 18);
            lv_obj_set_flex_flow(desk_hdr, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(desk_hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_remove_flag(desk_hdr, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            s_desk_title_label = lv_label_create(desk_hdr);
            lv_obj_set_size(s_desk_title_label, 0, 18);
            lv_obj_set_flex_grow(s_desk_title_label, 1);
            lv_label_set_long_mode(s_desk_title_label, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_font(s_desk_title_label, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_desk_title_label, lv_color_hex(0x38bdf8U), LV_PART_MAIN);
            lv_label_set_text(s_desk_title_label, "Desk Hub");

            lv_obj_t *desk_pg = lv_label_create(desk_hdr);
            lv_obj_set_style_text_font(desk_pg, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(desk_pg, lv_color_hex(0x94a3b8U), LV_PART_MAIN);
            lv_label_set_text(desk_pg, "4/4");

            lv_obj_t *desk_val_row = lv_obj_create(s_view_desk_panel);
            lv_obj_remove_style_all(desk_val_row);
            lv_obj_set_size(desk_val_row, LV_PCT(100), 24);
            lv_obj_set_flex_flow(desk_val_row, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(desk_val_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
            lv_obj_set_style_pad_column(desk_val_row, 6, LV_PART_MAIN);
            lv_obj_remove_flag(desk_val_row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            s_desk_value_label = lv_label_create(desk_val_row);
            lv_obj_set_size(s_desk_value_label, 0, 24);
            lv_obj_set_flex_grow(s_desk_value_label, 1);
            lv_label_set_long_mode(s_desk_value_label, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_font(s_desk_value_label, &ui_font_font_book24, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_desk_value_label, lv_color_hex(0xf8fafcU), LV_PART_MAIN);
            lv_label_set_text(s_desk_value_label, "No feed");

            s_desk_state_label = lv_label_create(desk_val_row);
            lv_obj_set_style_pad_bottom(s_desk_state_label, 2, LV_PART_MAIN);
            lv_obj_set_style_text_font(s_desk_state_label, &ui_font_font_book16, LV_PART_MAIN);
            lv_obj_set_style_text_color(s_desk_state_label, lv_color_hex(0x94a3b8U), LV_PART_MAIN);
            lv_label_set_text(s_desk_state_label, "Waiting");

            lv_obj_t *desk_chart = lv_obj_create(s_view_desk_panel);
            lv_obj_remove_style_all(desk_chart);
            lv_obj_set_size(desk_chart, LV_PCT(100), 36);
            lv_obj_set_flex_flow(desk_chart, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(desk_chart, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
            lv_obj_set_style_radius(desk_chart, 5, LV_PART_MAIN);
            lv_obj_set_style_bg_color(desk_chart, lv_color_hex(0x0b1220U), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(desk_chart, LV_OPA_COVER, LV_PART_MAIN);
            lv_obj_set_style_border_width(desk_chart, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(desk_chart, lv_color_hex(0x1e293bU), LV_PART_MAIN);
            lv_obj_set_style_pad_all(desk_chart, 3, LV_PART_MAIN);
            lv_obj_set_style_pad_column(desk_chart, 2, LV_PART_MAIN);
            lv_obj_remove_flag(desk_chart, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            for (size_t i = 0U; i < JETKVM_DESK_CARD_BARS_MAX; ++i) {
                s_desk_bars[i] = lv_obj_create(desk_chart);
                lv_obj_remove_style_all(s_desk_bars[i]);
                lv_obj_set_width(s_desk_bars[i], 7);
                lv_obj_set_height(s_desk_bars[i], 4);
                lv_obj_set_style_radius(s_desk_bars[i], 2, LV_PART_MAIN);
                lv_obj_set_style_bg_color(s_desk_bars[i], lv_color_hex(0x1e293bU), LV_PART_MAIN);
                lv_obj_set_style_bg_opa(s_desk_bars[i], LV_OPA_COVER, LV_PART_MAIN);
                lv_obj_remove_flag(s_desk_bars[i], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            }

            for (size_t i = 0U; i < JETKVM_DESK_CARD_ROWS_MAX; ++i) {
                s_desk_rows[i] = lv_obj_create(s_view_desk_panel);
                lv_obj_remove_style_all(s_desk_rows[i]);
                lv_obj_set_size(s_desk_rows[i], LV_PCT(100), 16);
                lv_obj_set_flex_flow(s_desk_rows[i], LV_FLEX_FLOW_ROW);
                lv_obj_set_flex_align(s_desk_rows[i], LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
                lv_obj_set_style_pad_column(s_desk_rows[i], 6, LV_PART_MAIN);
                lv_obj_remove_flag(s_desk_rows[i], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

                s_desk_row_keys[i] = lv_label_create(s_desk_rows[i]);
                lv_obj_set_style_text_font(s_desk_row_keys[i], &ui_font_font_book16, LV_PART_MAIN);
                lv_obj_set_style_text_color(s_desk_row_keys[i], lv_color_hex(0x94a3b8U), LV_PART_MAIN);
                lv_label_set_text(s_desk_row_keys[i], i == 0U ? "Push to" : "");

                s_desk_row_vals[i] = lv_label_create(s_desk_rows[i]);
                lv_obj_set_size(s_desk_row_vals[i], 0, 16);
                lv_obj_set_flex_grow(s_desk_row_vals[i], 1);
                lv_label_set_long_mode(s_desk_row_vals[i], LV_LABEL_LONG_DOT);
                lv_obj_set_style_text_align(s_desk_row_vals[i], LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
                lv_obj_set_style_text_font(s_desk_row_vals[i], &ui_font_font_book16, LV_PART_MAIN);
                lv_obj_set_style_text_color(s_desk_row_vals[i], lv_color_hex(0xe2e8f0U), LV_PART_MAIN);
                lv_label_set_text(s_desk_row_vals[i], i == 0U ? "/api/display/card" : "");
            }
        }
    }
    if (objects.home_screen != NULL && s_mac_face_img == NULL) {
        s_mac_face_img = lv_obj_create(objects.home_screen);
        lv_obj_remove_style_all(s_mac_face_img);
        lv_obj_add_flag(s_mac_face_img, LV_OBJ_FLAG_FLOATING);
        lv_obj_remove_flag(s_mac_face_img, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(s_mac_face_img, 0, 0);
        lv_obj_set_size(s_mac_face_img, JETKVM_MAC_FACE_WIDTH, JETKVM_MAC_FACE_HEIGHT);
        lv_obj_add_event_cb(s_mac_face_img, on_mac_face_draw_main, LV_EVENT_DRAW_MAIN, NULL);
        lv_obj_add_flag(s_mac_face_img, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_mac_face_img);
    }
    if (objects.home_screen != NULL && s_port_bar_img == NULL) {
        s_port_bar_img = lv_obj_create(objects.home_screen);
        lv_obj_remove_style_all(s_port_bar_img);
        lv_obj_add_flag(s_port_bar_img, LV_OBJ_FLAG_FLOATING);
        lv_obj_remove_flag(s_port_bar_img, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(s_port_bar_img, 0, 0);
        lv_obj_set_size(s_port_bar_img, JETKVM_MAC_FACE_WIDTH, JETKVM_PORT_BAR_HEIGHT);
        lv_obj_add_event_cb(s_port_bar_img, on_port_bar_draw_main, LV_EVENT_DRAW_MAIN, NULL);
        lv_obj_add_flag(s_port_bar_img, LV_OBJ_FLAG_HIDDEN);
    }
    jetkvm_screen_deck_set_view_sync_cb(on_deck_view_synced);
    jetkvm_screen_deck_ui_init();
    on_deck_view_synced(jetkvm_screen_deck_active_view(), false);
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
            set_image_src_if_changed(objects.cloud_status_icon, icon);
            lv_obj_set_style_opa(objects.cloud_status_icon, LV_OPA_COVER,
                                 LV_PART_MAIN);
        } else if (!cloud_configured) {
            set_obj_visible(objects.cloud_status_icon, false);
        }
    }
}

static bool area_intersect_rect(lv_area_t *out,
                                const lv_area_t *a,
                                const lv_area_t *b)
{
    out->x1 = a->x1 > b->x1 ? a->x1 : b->x1;
    out->y1 = a->y1 > b->y1 ? a->y1 : b->y1;
    out->x2 = a->x2 < b->x2 ? a->x2 : b->x2;
    out->y2 = a->y2 < b->y2 ? a->y2 : b->y2;
    return out->x1 <= out->x2 && out->y1 <= out->y2;
}

static bool resolve_strip_target(lv_event_t *e,
                                 uint16_t **dst_out,
                                 int *stride_px_out,
                                 int *x0_out,
                                 int *y0_out,
                                 int *x1_out,
                                 int *y1_out)
{
    lv_obj_t *obj = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    if (obj == NULL || layer == NULL || layer->draw_buf == NULL ||
        layer->draw_buf->data == NULL ||
        layer->color_format != LV_COLOR_FORMAT_RGB565) {
        return false;
    }
    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);
    lv_area_t clip;
    if (!area_intersect_rect(&clip, &coords, &layer->_clip_area) ||
        !area_intersect_rect(&clip, &clip, &layer->buf_area)) {
        return false;
    }
    while (layer->draw_task_head != NULL) {
        lv_draw_dispatch();
    }
    int stride_px = (int)(layer->draw_buf->header.stride / sizeof(uint16_t));
    if (stride_px <= 0) {
        return false;
    }
    *dst_out = (uint16_t *)layer->draw_buf->data +
               (int)(clip.y1 - layer->buf_area.y1) * stride_px +
               (int)(clip.x1 - layer->buf_area.x1);
    *stride_px_out = stride_px;
    *x0_out = (int)(clip.x1 - coords.x1);
    *y0_out = (int)(clip.y1 - coords.y1);
    *x1_out = (int)(clip.x2 - coords.x1 + 1);
    *y1_out = (int)(clip.y2 - coords.y1 + 1);
    return true;
}

#if defined(ESP_PLATFORM) && defined(CONFIG_JETKVM_STATS_RUNTIME) && CONFIG_JETKVM_STATS_RUNTIME
static portMUX_TYPE s_repaint_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_pass_paint_us;
static uint32_t s_pass_pixels;
static uint32_t s_pass_strips;
static uint32_t s_repaint_count;
static uint32_t s_repaint_full_count;
static uint32_t s_repaint_partial_count;
static uint64_t s_repaint_paint_sum_us;
static uint32_t s_repaint_paint_max_us;
static uint64_t s_repaint_refr_sum_us;
static uint32_t s_repaint_refr_max_us;
static jetkvm_screen_repaint_sample_t s_repaint_ring[JETKVM_SCREEN_REPAINT_RING_CAP];
static size_t s_repaint_ring_head;
static size_t s_repaint_ring_count;
#endif

static void on_mac_face_draw_main(lv_event_t *e)
{
    if (!s_mac_has_rendered) {
        return;
    }
#if defined(ESP_PLATFORM) && defined(CONFIG_JETKVM_STATS_RUNTIME) && CONFIG_JETKVM_STATS_RUNTIME
    int64_t t0 = esp_timer_get_time();
#endif
    uint16_t *dst = NULL;
    int stride_px = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (!resolve_strip_target(e, &dst, &stride_px, &x0, &y0, &x1, &y1)) {
        return;
    }
    jetkvm_screen_mac_face_render_strip(dst, stride_px, x0, y0, x1, y1,
                                        &s_mac_render_state);
#if defined(ESP_PLATFORM) && defined(CONFIG_JETKVM_STATS_RUNTIME) && CONFIG_JETKVM_STATS_RUNTIME
    int64_t t1 = esp_timer_get_time();
    if (t1 > t0) {
        s_pass_paint_us += (uint32_t)(t1 - t0);
    }
    if (x1 > x0 && y1 > y0) {
        s_pass_pixels += (uint32_t)((x1 - x0) * (y1 - y0));
    }
    ++s_pass_strips;
#endif
}

void jetkvm_screen_activity_finish_refr_pass(uint32_t refr_us)
{
#if defined(ESP_PLATFORM) && defined(CONFIG_JETKVM_STATS_RUNTIME) && CONFIG_JETKVM_STATS_RUNTIME
    if (s_pass_strips == 0U) {
        return;
    }
    uint32_t paint_us = s_pass_paint_us;
    uint32_t pixels = s_pass_pixels;
    s_pass_paint_us = 0U;
    s_pass_pixels = 0U;
    s_pass_strips = 0U;

    taskENTER_CRITICAL(&s_repaint_mux);
    uint32_t seq = ++s_repaint_count;
    if (pixels >= (JETKVM_MAC_FACE_WIDTH * JETKVM_MAC_FACE_HEIGHT)) {
        ++s_repaint_full_count;
    } else {
        ++s_repaint_partial_count;
    }
    s_repaint_paint_sum_us += paint_us;
    if (paint_us > s_repaint_paint_max_us) {
        s_repaint_paint_max_us = paint_us;
    }
    s_repaint_refr_sum_us += refr_us;
    if (refr_us > s_repaint_refr_max_us) {
        s_repaint_refr_max_us = refr_us;
    }
    s_repaint_ring[s_repaint_ring_head] = (jetkvm_screen_repaint_sample_t){
        .seq = seq,
        .paint_us = paint_us,
        .refr_us = refr_us,
        .pixels = pixels,
    };
    s_repaint_ring_head = (s_repaint_ring_head + 1U) % JETKVM_SCREEN_REPAINT_RING_CAP;
    if (s_repaint_ring_count < JETKVM_SCREEN_REPAINT_RING_CAP) {
        ++s_repaint_ring_count;
    }
    taskEXIT_CRITICAL(&s_repaint_mux);
#else
    (void)refr_us;
#endif
}

bool jetkvm_screen_get_repaint_stats(jetkvm_screen_repaint_stats_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
#if defined(ESP_PLATFORM) && defined(CONFIG_JETKVM_STATS_RUNTIME) && CONFIG_JETKVM_STATS_RUNTIME
    taskENTER_CRITICAL(&s_repaint_mux);
    out->count = s_repaint_count;
    out->full_count = s_repaint_full_count;
    out->partial_count = s_repaint_partial_count;
    out->paint_sum_us = s_repaint_paint_sum_us;
    out->paint_max_us = s_repaint_paint_max_us;
    out->refr_sum_us = s_repaint_refr_sum_us;
    out->refr_max_us = s_repaint_refr_max_us;
    size_t n = s_repaint_ring_count;
    size_t start = (s_repaint_ring_head + JETKVM_SCREEN_REPAINT_RING_CAP - n) %
                   JETKVM_SCREEN_REPAINT_RING_CAP;
    out->sample_count = n;
    for (size_t i = 0U; i < n; ++i) {
        out->samples[i] = s_repaint_ring[(start + i) % JETKVM_SCREEN_REPAINT_RING_CAP];
    }
    taskEXIT_CRITICAL(&s_repaint_mux);
    return true;
#else
    return false;
#endif
}

static void on_port_bar_draw_main(lv_event_t *e)
{
    if (!s_port_bar_state.valid) {
        return;
    }
    uint16_t *dst = NULL;
    int stride_px = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (!resolve_strip_target(e, &dst, &stride_px, &x0, &y0, &x1, &y1)) {
        return;
    }
    jetkvm_screen_port_bar_render_styled_strip(
        dst, stride_px, x0, y0, x1, y1,
        s_port_bar_state.style, s_port_bar_state.hdmi, s_port_bar_state.usb,
        s_port_bar_state.sessions, s_port_bar_state.issue,
        s_port_bar_state.contrast, s_port_bar_state.age_sec);
}

static uint64_t hash_mac_telemetry(const jetkvm_screen_mac_telemetry_t *t)
{
    const uint8_t *p = (const uint8_t *)t;
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0U; i < sizeof(*t); ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static bool screen_home_lit_and_visible(void);
static void prepare_mac_render_state(jetkvm_screen_mac_telemetry_t *render_t,
                                     uint8_t target_layout,
                                     int64_t now_s,
                                     uint8_t active_agents,
                                     uint32_t raw_tick);

void jetkvm_screen_activity_apply(const jetkvm_screen_activity_view_t *view)
{
    if (view == NULL) {
        return;
    }

    jetkvm_screen_deck_set_kvm_busy(view->kvm_busy);
    jetkvm_screen_deck_set_viewer_streaming(view->viewer_streaming);
    jetkvm_screen_deck_tick(jetkvm_screen_deck_clock_ms());

    bool was_known = s_hw_ports_known;
    bool prev_hdmi = s_hw_hdmi;
    bool prev_usb = s_hw_usb;
    uint32_t prev_sessions = s_hw_sessions;
    bool ports_changed = !s_hw_ports_known ||
                         s_hw_hdmi != view->hdmi_connected ||
                         s_hw_usb != view->usb_connected ||
                         s_hw_sessions != view->active_sessions ||
                         s_hw_network != view->network_connected;
    s_hw_ports_known = true;
    s_hw_hdmi = view->hdmi_connected;
    s_hw_usb = view->usb_connected;
    s_hw_sessions = view->active_sessions;
    s_hw_network = view->network_connected;
    if (was_known) {
        uint64_t ev_now_ms = jetkvm_screen_deck_clock_ms();
        if (view->active_sessions > prev_sessions) {
            (void)jetkvm_screen_deck_trigger_event(
                JETKVM_DECK_EVENT_VIEWER, JETKVM_DECK_VIEW_OVERVIEW,
                "Viewer Connected", ev_now_ms, 10000ULL);
        } else if (prev_hdmi != view->hdmi_connected || prev_usb != view->usb_connected) {
            const char *pmsg = !view->hdmi_connected ? "HDMI Signal Lost"
                               : (!view->usb_connected ? "USB Disconnected" : "Ports Updated");
            (void)jetkvm_screen_deck_trigger_event(
                JETKVM_DECK_EVENT_PORT_CHANGE, JETKVM_DECK_VIEW_OVERVIEW,
                pmsg, ev_now_ms, 10000ULL);
        }
    }
    bool desk_expired = false;

    const char *tx_val =
        (view->home_tx != NULL && view->home_tx[0] != '\0') ? view->home_tx : "0";
    const char *rx_val =
        (view->home_rx != NULL && view->home_rx[0] != '\0') ? view->home_rx : "0";
    push_tx_sample(parse_rate_kbps(tx_val));

    bool fam_dirty[JETKVM_FAMILY_CACHE_COUNT] = { false };
    jetkvm_screen_desk_card_t desk_snap;
    memset(&desk_snap, 0, sizeof(desk_snap));
    desk_lock();
    for (int fi = 0; fi < JETKVM_FAMILY_CACHE_COUNT; ++fi) {
        if (s_family_dirty[fi]) {
            s_family_dirty[fi] = false;
            fam_dirty[fi] = true;
        }
    }
    bool has_desk_card = s_desk_has_card;
    int64_t desk_updated_sec = s_desk_updated_sec;
    if (has_desk_card) {
        desk_snap = s_desk_card;
        s_desk_dirty = false;
    }
    desk_unlock();

    int active_fi = native_family_idx(s_active_native_layout);
    bool mac_dirty = (active_fi >= 0 && fam_dirty[active_fi]);
    if (ports_changed && s_view_mode == JETKVM_HOME_VIEW_DESK_HUB &&
        s_active_native_layout == JETKVM_MAC_FACE_NONE) {
        update_view_visibility();
    }

    bool fullbleed_now = local_fullbleed_active();
    bool view_needs_populate = (s_view_mode != s_populated_view_mode) ||
                               (fullbleed_now != s_populated_fullbleed);
    bool allow_panel_update = !view->kvm_busy || view_needs_populate;

    if (allow_panel_update && !fullbleed_now && s_home_row != NULL) {
        bool allow = !view->hotspot_active && !view->ipv6_active;
        bool has_text =
            view->home_activity != NULL && view->home_activity[0] != '\0';
        bool agent_mode = allow &&
                          (view->badge_kind == 1U || view->badge_kind == 2U) &&
                          has_text;
        bool has_dense_bar =
            s_home_net_row != NULL &&
            ((view->sd_pill != NULL && view->sd_pill[0] != '\0') ||
             (view->ram_pill != NULL && view->ram_pill[0] != '\0') ||
             (view->sec_pill != NULL && view->sec_pill[0] != '\0'));
        bool traffic_mode = allow && !agent_mode && !has_dense_bar &&
                            view->home_tx != NULL && view->home_tx[0] != '\0' &&
                            view->home_rx != NULL && view->home_rx[0] != '\0';

        if (agent_mode) {
            uint8_t n_icons = view->home_icon_count;
            uint8_t icon_ids[JETKVM_ACTIVITY_HOME_ICONS_MAX] = { 0 };
            if (n_icons > JETKVM_ACTIVITY_HOME_ICONS_MAX) {
                n_icons = JETKVM_ACTIVITY_HOME_ICONS_MAX;
            }
            if (n_icons == 0U) {
                n_icons = 1U;
                icon_ids[0] = view->icon_id != JETKVM_ACT_ICON_NONE ?
                                  view->icon_id :
                                  JETKVM_ACT_ICON_MCP;
            } else {
                for (uint8_t i = 0U; i < n_icons; ++i) {
                    icon_ids[i] = view->home_icon_ids[i] != JETKVM_ACT_ICON_NONE ?
                                      view->home_icon_ids[i] :
                                      JETKVM_ACT_ICON_MCP;
                }
            }

            set_obj_visible(s_home_row, true);
            set_obj_visible(s_home_icon_strip, true);
            for (uint8_t i = 0U; i < JETKVM_ACTIVITY_HOME_ICONS_MAX; ++i) {
                if (i < n_icons) {
                    const lv_image_dsc_t *img =
                        jetkvm_activity_icon_image(icon_ids[i]);
                    set_obj_visible(s_home_icons[i], img != NULL);
                    if (img != NULL) {
                        set_image_src_if_changed(s_home_icons[i], img);
                        lv_opa_t opa =
                            (n_icons == 1U || i == view->home_spotlight_index) ?
                                LV_OPA_COVER :
                                148;
                        lv_obj_set_style_opa(s_home_icons[i], opa,
                                             LV_PART_MAIN);
                    }
                } else {
                    set_obj_visible(s_home_icons[i], false);
                }
            }
            if (view->home_extra_count > 0U) {
                char more[12];
                (void)snprintf(more, sizeof(more), "+%u",
                               (unsigned)view->home_extra_count);
                set_label_if_changed(s_home_more_label, more);
                set_obj_visible(s_home_more_label, true);
            } else {
                set_obj_visible(s_home_more_label, false);
            }
            set_obj_visible(s_home_label, true);
            set_label_if_changed(s_home_label, view->home_activity);
            set_obj_visible(s_home_tx_icon, false);
            set_obj_visible(s_home_tx_label, false);
            set_obj_visible(s_home_rx_icon, false);
            set_obj_visible(s_home_rx_label, false);
        } else if (traffic_mode) {
            set_obj_visible(s_home_row, true);
            set_obj_visible(s_home_icon_strip, false);
            set_obj_visible(s_home_label, false);
            set_obj_visible(s_home_tx_icon, true);
            set_obj_visible(s_home_tx_label, true);
            set_obj_visible(s_home_rx_icon, true);
            set_obj_visible(s_home_rx_label, true);
            set_label_if_changed(s_home_tx_label, view->home_tx);
            set_label_if_changed(s_home_rx_label, view->home_rx);
        } else {
            set_obj_visible(s_home_row, false);
        }
    }

    if (allow_panel_update && !fullbleed_now) {
        if (objects.hdmi_status_label != NULL && view->hdmi_detail != NULL &&
            view->hdmi_detail[0] != '\0') {
            set_label_if_changed(objects.hdmi_status_label, view->hdmi_detail);
            uint32_t col = tone_fg_hex(view->hdmi_tone);
            lv_obj_set_style_text_color(objects.hdmi_status_label,
                                        lv_color_hex(col),
                                        LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_text_color(objects.hdmi_status_label,
                                        lv_color_hex(col),
                                        LV_PART_MAIN | LV_STATE_CHECKED);
        }
        if (objects.usb_status_label != NULL && view->usb_detail != NULL &&
            view->usb_detail[0] != '\0') {
            set_label_if_changed(objects.usb_status_label, view->usb_detail);
            uint32_t col = tone_fg_hex(view->usb_tone);
            lv_obj_set_style_text_color(objects.usb_status_label,
                                        lv_color_hex(col),
                                        LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_text_color(objects.usb_status_label,
                                        lv_color_hex(col),
                                        LV_PART_MAIN | LV_STATE_CHECKED);
        }
        if (s_home_net_row != NULL) {
            bool has_net = !view->hotspot_active &&
                           view->home_tx != NULL && view->home_tx[0] != '\0' &&
                           view->home_rx != NULL && view->home_rx[0] != '\0';
            set_obj_visible(s_home_net_row, has_net);
            if (has_net) {
                set_label_if_changed(s_net_tx_label, view->home_tx);
                set_label_if_changed(s_net_rx_label, view->home_rx);
                const char *link_txt =
                    view->link_badge != NULL ? view->link_badge : "";
                set_label_if_changed(s_net_link_label, link_txt);
                lv_obj_set_style_text_color(
                    s_net_link_label, lv_color_hex(tone_fg_hex(view->link_tone)),
                    LV_PART_MAIN);
            }
        }
        if (s_home_pill_row != NULL) {
            bool has_pills =
                !view->hotspot_active &&
                ((view->sd_pill != NULL && view->sd_pill[0] != '\0') ||
                 (view->ram_pill != NULL && view->ram_pill[0] != '\0') ||
                 (view->sec_pill != NULL && view->sec_pill[0] != '\0'));
            set_obj_visible(s_home_pill_row, has_pills);
            if (has_pills) {
                style_metric_pill(s_pill_sd, s_pill_sd_label, view->sd_pill,
                                  view->sd_tone);
                style_metric_pill(s_pill_ram, s_pill_ram_label, view->ram_pill,
                                  view->ram_tone);
                if (s_pill_sec_icon != NULL) {
                    set_image_src_if_changed(s_pill_sec_icon,
                                             view->sec_is_uptime ?
                                                 &img_act_clock :
                                                 &img_act_shield);
                }
                style_metric_pill(s_pill_sec, s_pill_sec_label, view->sec_pill,
                                  view->sec_tone);
            }
        }
    }

    const lv_image_dsc_t *viewer_icon =
        jetkvm_activity_icon_image(view->status_viewer_icon_id);
    uint8_t row_count = view->status_agent_count;
    if (row_count > JETKVM_ACTIVITY_STATUS_AGENTS_MAX) {
        row_count = JETKVM_ACTIVITY_STATUS_AGENTS_MAX;
    }

    if (!view->kvm_busy && !fullbleed_now) {
        set_obj_visible(s_status_viewer_icon, viewer_icon != NULL);
        if (viewer_icon != NULL) {
            set_image_src_if_changed(s_status_viewer_icon, viewer_icon);
        }
        set_label_if_changed(
            s_status_viewer,
            view->status_viewer != NULL && view->status_viewer[0] != '\0' ?
                view->status_viewer :
                "None");

        if (s_status_agent_title != NULL) {
            if (view->active_agent_total > 1U) {
                char hdr[32];
                (void)snprintf(hdr, sizeof(hdr), "MCP Agents (%u active)",
                               (unsigned)view->active_agent_total);
                set_label_if_changed(s_status_agent_title, hdr);
            } else {
                set_label_if_changed(s_status_agent_title, "MCP Agent");
            }
        }

        if (row_count == 0U) {
            set_obj_visible(s_status_agent_rows[0], true);
            const lv_image_dsc_t *icon0 =
                jetkvm_activity_icon_image(view->status_agent_icon_id);
            set_obj_visible(s_status_agent_icons[0], icon0 != NULL);
            if (icon0 != NULL) {
                set_image_src_if_changed(s_status_agent_icons[0], icon0);
            }
            set_label_if_changed(
                s_status_agent_labels[0],
                view->status_agent != NULL && view->status_agent[0] != '\0' ?
                    view->status_agent :
                    "None");
            for (size_t i = 1U; i < JETKVM_ACTIVITY_STATUS_AGENTS_MAX; ++i) {
                set_obj_visible(s_status_agent_rows[i], false);
            }
        } else {
            for (size_t i = 0U; i < JETKVM_ACTIVITY_STATUS_AGENTS_MAX; ++i) {
                if (i < row_count) {
                    set_obj_visible(s_status_agent_rows[i], true);
                    const lv_image_dsc_t *ic = jetkvm_activity_icon_image(
                        view->status_agent_icon_ids[i]);
                    set_obj_visible(s_status_agent_icons[i], ic != NULL);
                    if (ic != NULL) {
                        set_image_src_if_changed(s_status_agent_icons[i], ic);
                    }
                    const char *txt = view->status_agents[i];
                    set_label_if_changed(
                        s_status_agent_labels[i],
                        txt != NULL && txt[0] != '\0' ? txt : "Active");
                } else {
                    set_obj_visible(s_status_agent_rows[i], false);
                }
            }
        }

        set_label_if_changed(s_status_tx_label, tx_val);
        if (view->status_traffic != NULL &&
            strstr(view->status_traffic, "(SD)") != NULL) {
            char rx_sd[24];
            (void)snprintf(rx_sd, sizeof(rx_sd), "%s (SD)", rx_val);
            set_label_if_changed(s_status_rx_label, rx_sd);
        } else {
            set_label_if_changed(s_status_rx_label, rx_val);
        }
    }

    if (allow_panel_update && !fullbleed_now && s_view_ai_panel != NULL) {
        char cnt_buf[20];
        if (view->active_agent_total > 0U) {
            (void)snprintf(cnt_buf, sizeof(cnt_buf), "%u MCP 2/4",
                           (unsigned)view->active_agent_total);
        } else {
            (void)snprintf(cnt_buf, sizeof(cnt_buf), "Idle 2/4");
        }
        set_label_if_changed(s_ai_count_label, cnt_buf);
        set_obj_visible(s_ai_viewer_icon, viewer_icon != NULL);
        if (viewer_icon != NULL) {
            set_image_src_if_changed(s_ai_viewer_icon, viewer_icon);
        }
        char vbuf[40];
        if (view->status_viewer == NULL || view->status_viewer[0] == '\0' ||
            strcmp(view->status_viewer, "None") == 0) {
            (void)snprintf(vbuf, sizeof(vbuf), "Viewer: None");
        } else if (strncmp(view->status_viewer, "Tailscale ", 10U) == 0 &&
                   view->status_viewer[10] != '\0') {
            (void)snprintf(vbuf, sizeof(vbuf), "%s (TS)",
                           view->status_viewer + 10);
        } else if (strncmp(view->status_viewer, "LAN ", 4U) == 0 &&
                   view->status_viewer[4] != '\0') {
            (void)snprintf(vbuf, sizeof(vbuf), "%s (LAN)",
                           view->status_viewer + 4);
        } else {
            (void)snprintf(vbuf, sizeof(vbuf), "Viewer: %s",
                           view->status_viewer);
        }
        set_label_if_changed(s_ai_viewer_label, vbuf);

        if (row_count == 0U) {
            set_obj_visible(s_ai_rows[0], true);
            const lv_image_dsc_t *ic0 = jetkvm_activity_icon_image(view->status_agent_icon_id);
            set_obj_visible(s_ai_icons[0], ic0 != NULL);
            if (ic0 != NULL) {
                set_image_src_if_changed(s_ai_icons[0], ic0);
            }
            set_label_if_changed(
                s_ai_labels[0],
                view->status_agent != NULL && view->status_agent[0] != '\0' ?
                    view->status_agent :
                    "No active MCP");
            for (size_t i = 1U; i < JETKVM_ACTIVITY_STATUS_AGENTS_MAX; ++i) {
                set_obj_visible(s_ai_rows[i], false);
            }
        } else {
            for (size_t i = 0U; i < JETKVM_ACTIVITY_STATUS_AGENTS_MAX; ++i) {
                if (i < row_count) {
                    set_obj_visible(s_ai_rows[i], true);
                    const lv_image_dsc_t *ic = jetkvm_activity_icon_image(view->status_agent_icon_ids[i]);
                    set_obj_visible(s_ai_icons[i], ic != NULL);
                    if (ic != NULL) {
                        set_image_src_if_changed(s_ai_icons[i], ic);
                    }
                    const char *txt = view->status_agents[i];
                    set_label_if_changed(s_ai_labels[i],
                                         txt != NULL && txt[0] != '\0' ? txt : "Active");
                } else {
                    set_obj_visible(s_ai_rows[i], false);
                }
            }
        }
        char fbuf[40];
        (void)snprintf(fbuf, sizeof(fbuf), "TX %s  RX %s", tx_val, rx_val);
        set_label_if_changed(s_ai_foot_label, fbuf);
    }

    if (allow_panel_update && !fullbleed_now && s_view_net_panel != NULL) {
        char tx_buf[24];
        char rx_buf[24];
        (void)snprintf(tx_buf, sizeof(tx_buf), "TX %s", tx_val);
        (void)snprintf(rx_buf, sizeof(rx_buf), "RX %s", rx_val);
        set_label_if_changed(s_net_big_tx, tx_buf);
        set_label_if_changed(s_net_big_rx, rx_buf);

        uint32_t peak = 100U;
        for (size_t i = 0U; i < s_tx_hist_count; ++i) {
            if (s_tx_hist[i] > peak) {
                peak = s_tx_hist[i];
            }
        }
        for (size_t i = 0U; i < JETKVM_NET_HIST_LEN; ++i) {
            uint32_t v = (i < s_tx_hist_count) ? s_tx_hist[i] : 0U;
            int32_t h = 4 + (int32_t)((v * 48U) / peak);
            if (h > 52) {
                h = 52;
            }
            if (lv_obj_get_height(s_net_bars[i]) != h) {
                lv_obj_set_height(s_net_bars[i], h);
            }
            lv_obj_set_style_bg_color(
                s_net_bars[i],
                lv_color_hex(i + 1U == s_tx_hist_count ? 0x4ade80U : 0x38bdf8U),
                LV_PART_MAIN);
        }

        char mbuf[48];
        (void)snprintf(mbuf, sizeof(mbuf), "Link %s  RAM %s",
                       (view->link_badge != NULL && view->link_badge[0] != '\0') ? view->link_badge : "--",
                       (view->ram_pill != NULL && view->ram_pill[0] != '\0') ? view->ram_pill : "--");
        set_label_if_changed(s_net_meta_label, mbuf);
    }

    if (allow_panel_update && !fullbleed_now && s_view_desk_panel != NULL) {
        if (has_desk_card) {
            uint32_t fg = tone_fg_hex(desk_snap.tone ? desk_snap.tone : 2U);
            uint16_t ttl = desk_snap.ttl_sec > 0U ? desk_snap.ttl_sec : 30U;
            int64_t age = desk_now_sec() - desk_updated_sec;
            if (age < 0) {
                age = 0;
            }
            bool expired = age > (int64_t)ttl;
            desk_expired = expired;
            bool is_sim = strcmp(desk_snap.tag, "SIM") == 0;
            bool alert_tone = desk_snap.tone >= 4U;
            char state_buf[24];
            uint32_t state_col = 0x4ade80U;
            if (is_sim) {
                if (expired) {
                    format_age_span(state_buf, sizeof(state_buf), "Sim ", age);
                    state_col = 0x94a3b8U;
                } else {
                    (void)snprintf(state_buf, sizeof(state_buf), "Simulated");
                    state_col = 0xc084fcU;
                }
            } else if (expired) {
                format_age_span(state_buf, sizeof(state_buf), "", age);
                state_col = 0x94a3b8U;
            } else if (age >= 60) {
                format_age_span(state_buf, sizeof(state_buf), "", age);
                state_col = 0x4ade80U;
            } else {
                (void)snprintf(state_buf, sizeof(state_buf), "Live");
                state_col = 0x4ade80U;
            }

            lv_obj_set_style_text_color(s_desk_title_label, lv_color_hex(fg), LV_PART_MAIN);
            set_label_if_changed(
                s_desk_title_label,
                desk_snap.title[0] != '\0' ? desk_snap.title : "Desk Hub");
            lv_obj_set_style_text_color(
                s_desk_state_label,
                lv_color_hex(state_col),
                LV_PART_MAIN);
            set_label_if_changed(s_desk_state_label, state_buf);
            set_label_if_changed(
                s_desk_value_label,
                desk_snap.value[0] != '\0' ? desk_snap.value : "--");

            uint8_t nbars = desk_snap.bar_count;
            if (nbars > JETKVM_DESK_CARD_BARS_MAX) {
                nbars = JETKVM_DESK_CARD_BARS_MAX;
            }
            for (size_t i = 0U; i < JETKVM_DESK_CARD_BARS_MAX; ++i) {
                bool filled = i < nbars;
                uint8_t pct = filled ? desk_snap.bars[i] : 0U;
                if (pct > 100U) {
                    pct = 100U;
                }
                int32_t bh = 3 + (int32_t)((pct * 25U) / 100U);
                uint32_t bar_col = 0x1e293bU;
                if (filled) {
                    if (expired && !alert_tone) {
                        bar_col = (i + 1U == nbars) ? 0x64748bU : 0x475569U;
                    } else {
                        bar_col = (!alert_tone && i + 1U == nbars) ? 0x4ade80U : fg;
                    }
                }
                if (lv_obj_get_height(s_desk_bars[i]) != bh) {
                    lv_obj_set_height(s_desk_bars[i], bh);
                }
                lv_obj_set_style_bg_color(
                    s_desk_bars[i],
                    lv_color_hex(bar_col),
                    LV_PART_MAIN);
            }

            uint8_t nrows = desk_snap.row_count;
            if (nrows > JETKVM_DESK_CARD_ROWS_MAX) {
                nrows = JETKVM_DESK_CARD_ROWS_MAX;
            }
            for (size_t i = 0U; i < JETKVM_DESK_CARD_ROWS_MAX; ++i) {
                if (i < nrows) {
                    set_obj_visible(s_desk_rows[i], true);
                    set_label_if_changed(s_desk_row_keys[i], desk_snap.row_keys[i]);
                    set_label_if_changed(s_desk_row_vals[i], desk_snap.row_vals[i]);
                } else {
                    set_obj_visible(s_desk_rows[i], false);
                }
            }
        }
    }

    if (allow_panel_update && s_port_bar_img != NULL &&
        s_view_mode == JETKVM_HOME_VIEW_DESK_HUB && !fullbleed_now) {
        jetkvm_screen_deck_snapshot_t bar_snap;
        jetkvm_screen_deck_get_snapshot(&bar_snap);
        int8_t hdmi_s = s_hw_network ? (s_hw_hdmi ? 1 : 0) : -1;
        int8_t usb_s = s_hw_network ? (s_hw_usb ? 1 : 0) : -1;
        int16_t sess_s = s_hw_network
            ? (int16_t)(s_hw_sessions > 99U ? 99U : s_hw_sessions) : -1;
        uint8_t issue = !s_hw_network ? JETKVM_LINK_ISSUE_OFFLINE
            : (desk_expired ? JETKVM_LINK_ISSUE_STALE : JETKVM_LINK_ISSUE_NONE);
        uint32_t key = ((uint32_t)bar_snap.port_bar_style << 20) |
                       ((uint32_t)bar_snap.contrast_mode << 18) |
                       ((uint32_t)(hdmi_s + 2) << 16) |
                       ((uint32_t)(usb_s + 2) << 12) |
                       ((uint32_t)issue << 8) |
                       (uint32_t)(sess_s < 0 ? 255 : sess_s);
        if (ports_changed || key != s_port_bar_last_key) {
            s_port_bar_last_key = key;
            int64_t now_bar = desk_now_sec();
            uint32_t desk_age = (s_desk_updated_sec > 0 && now_bar >= s_desk_updated_sec)
                                    ? (uint32_t)(now_bar - s_desk_updated_sec)
                                    : 0U;
            s_port_bar_state.style = bar_snap.port_bar_style;
            s_port_bar_state.hdmi = hdmi_s;
            s_port_bar_state.usb = usb_s;
            s_port_bar_state.sessions = sess_s;
            s_port_bar_state.issue = issue;
            s_port_bar_state.contrast = bar_snap.contrast_mode;
            s_port_bar_state.age_sec = desk_age;
            s_port_bar_state.valid = true;
            lv_obj_invalidate(s_port_bar_img);
        }
    }

    if (s_mac_face_img != NULL) {
        uint8_t local_ag =
            view->active_agent_total > 99U ? 99U : view->active_agent_total;
        s_mac_last_active_agents = local_ag;
        int64_t now_s = desk_now_sec();
        jetkvm_screen_deck_snapshot_t deck_snap;
        jetkvm_screen_deck_get_snapshot(&deck_snap);
        bool show_desk_bar =
            (s_view_mode == JETKVM_HOME_VIEW_DESK_HUB) && !fullbleed_now &&
            deck_snap.port_bar_mode != JETKVM_DECK_PORT_BAR_HIDDEN &&
            (deck_snap.port_bar_mode != JETKVM_DECK_PORT_BAR_AUTO ||
             !s_hw_network || !s_hw_hdmi || !s_hw_usb || s_hw_sessions > 0U);
        sync_overlay_positions(show_desk_bar || fullbleed_now);
        bool sec_advanced = (now_s != s_mac_last_render_sec);
        if (sec_advanced) {
            s_mac_last_render_sec = now_s;
            ++s_mac_local_tick;
            if (s_local_mcp_hist_len < JETKVM_MAC_HIST_LEN) {
                s_local_mcp_hist[s_local_mcp_hist_len++] = local_ag;
            } else {
                memmove(&s_local_mcp_hist[0], &s_local_mcp_hist[1],
                        JETKVM_MAC_HIST_LEN - 1U);
                s_local_mcp_hist[JETKVM_MAC_HIST_LEN - 1U] = local_ag;
            }
            if (deck_snap.auto_cycle_sec > 0U && deck_snap.count > 1U &&
                !jetkvm_screen_deck_ui_open() && screen_home_lit_and_visible() &&
                !view->kvm_busy && !view->viewer_streaming) {
                if (s_last_auto_cycle_sec <= 0) {
                    s_last_auto_cycle_sec = now_s;
                } else if ((now_s - s_last_auto_cycle_sec) >=
                           (int64_t)deck_snap.auto_cycle_sec) {
                    s_last_auto_cycle_sec = now_s;
                    (void)jetkvm_screen_deck_auto_advance();
                    fullbleed_now = local_fullbleed_active();
                }
            } else {
                s_last_auto_cycle_sec = now_s;
            }
        }
        if (fullbleed_now) {
            bool allow_busy_switch =
                s_local_layout_switch ||
                (s_pending_layout_switch &&
                 (now_s - s_last_busy_remote_switch_sec) >= 5);
            bool stream_throttled =
                !allow_busy_switch && view->viewer_streaming &&
                s_mac_has_rendered && s_mac_last_raster_sec > 0 &&
                now_s >= s_mac_last_raster_sec &&
                (now_s - s_mac_last_raster_sec) < 5;
            if (!screen_home_lit_and_visible() ||
                (view->kvm_busy && !allow_busy_switch) ||
                stream_throttled) {
                if (mac_dirty || ports_changed || s_pending_layout_switch) {
                    s_mac_render_deferred = true;
                }
            } else if (s_pending_layout_switch || mac_dirty ||
                       s_mac_render_deferred || ports_changed || sec_advanced) {
                bool was_busy_remote =
                    view->kvm_busy && !s_local_layout_switch &&
                    s_pending_layout_switch;
                jetkvm_screen_mac_telemetry_t render_t;
                memset(&render_t, 0, sizeof(render_t));
                prepare_mac_render_state(&render_t, s_active_native_layout,
                                         now_s, local_ag, s_mac_local_tick);
                uint64_t render_hash = hash_mac_telemetry(&render_t);
                if (!s_mac_has_rendered || s_pending_layout_switch ||
                    s_mac_render_deferred ||
                    render_hash != s_mac_last_rendered_hash) {
                    s_mac_render_state = render_t;
                    s_mac_last_rendered_hash = render_hash;
                    s_mac_has_rendered = true;
                    s_mac_render_deferred = false;
                    s_mac_last_raster_sec = now_s;
                    lv_obj_invalidate(s_mac_face_img);
                    if (was_busy_remote) {
                        s_last_busy_remote_switch_sec = now_s;
                    }
                }
                s_local_layout_switch = false;
                if (s_pending_layout_switch ||
                    lv_obj_has_flag(s_mac_face_img, LV_OBJ_FLAG_HIDDEN)) {
                    s_pending_layout_switch = false;
                    update_view_visibility();
                }
            }
        }
    }
    if (allow_panel_update) {
        s_populated_view_mode = s_view_mode;
        s_populated_fullbleed = fullbleed_now;
    }
}

lv_obj_t *jetkvm_screen_activity_home_row(void)
{
    return s_home_row;
}

static bool screen_home_lit_and_visible(void)
{
    if (objects.home_screen != NULL &&
        lv_screen_active() != objects.home_screen) {
        return false;
    }
#ifdef ESP_PLATFORM
    local_display_state_t disp = { 0 };
    if (local_display_state(&disp) && disp.ready &&
        (!disp.active || disp.brightness == 0U)) {
        return false;
    }
#endif
    return true;
}

static void prepare_mac_render_state(jetkvm_screen_mac_telemetry_t *render_t,
                                     uint8_t target_layout,
                                     int64_t now_s,
                                     uint8_t active_agents,
                                     uint32_t raw_tick)
{
    jetkvm_screen_deck_snapshot_t deck_snap;
    jetkvm_screen_deck_get_snapshot(&deck_snap);
    uint8_t active_view = deck_snap.active_view;
    if (deck_snap.preview_active && s_preview_latched &&
        s_preview_latched_view == active_view) {
        *render_t = s_preview_snapshot;
        render_t->layout = target_layout;
        render_t->theme_id = deck_snap.active_theme;
        render_t->port_bar_mode = JETKVM_DECK_PORT_BAR_HIDDEN;
        render_t->port_bar_style = deck_snap.port_bar_style;
        render_t->contrast_mode = deck_snap.contrast_mode;
        render_t->trace_scale_mode = deck_snap.trace_scale_mode;
        render_t->trace_range_mode = deck_snap.trace_range_mode;
        render_t->view_opts = active_view < JETKVM_DECK_VIEW_COUNT
                                  ? deck_snap.view_opts[active_view]
                                  : 0U;
        return;
    }

    int fi = native_family_idx(target_layout);
    bool has_data = false;
    int64_t mac_updated = 0;
    if (fi >= 0) {
        desk_lock();
        has_data = s_family_has_data[fi];
        mac_updated = s_family_updated_sec[fi];
        if (has_data) {
            *render_t = s_family_cards[fi];
        }
        s_family_dirty[fi] = false;
        desk_unlock();
    }
    if (fi >= 0 && has_data) {
    } else if (target_layout == JETKVM_MAC_FACE_NONE) {
        memset(render_t, 0, sizeof(*render_t));
        render_t->missing = false;
        render_t->use_local_mcp = true;
        render_t->native_view_id = active_view;
        render_t->native_dev.view_id = active_view;
#if defined(JETKVM_BOARD_WIFI) && JETKVM_BOARD_WIFI
        render_t->native_dev.eth_up = false;
        render_t->native_dev.wifi_up = s_hw_network;
#else
        render_t->native_dev.eth_up = s_hw_network;
        render_t->native_dev.wifi_up = false;
#endif
        render_t->native_dev.ai_agents = active_agents;
        has_data = true;
        mac_updated = now_s;
    } else {
        memset(render_t, 0, sizeof(*render_t));
        render_t->missing = true;
        render_t->use_local_mcp = true;
        render_t->ttl_sec = 30U;
    }
    render_t->layout = target_layout;
    jetkvm_deck_ui_mode_t ui_m = jetkvm_screen_deck_ui_mode();
    render_t->port_bar_mode = (ui_m == JETKVM_DECK_UI_REORDER || ui_m == JETKVM_DECK_UI_THEME)
                                  ? JETKVM_DECK_PORT_BAR_HIDDEN
                                  : deck_snap.port_bar_mode;
    render_t->port_bar_style = deck_snap.port_bar_style;
    render_t->contrast_mode = deck_snap.contrast_mode;
    render_t->trace_scale_mode = deck_snap.trace_scale_mode;
    render_t->trace_range_mode = deck_snap.trace_range_mode;
    render_t->theme_id = deck_snap.active_theme;
    render_t->view_opts = active_view < JETKVM_DECK_VIEW_COUNT
                              ? deck_snap.view_opts[active_view]
                              : 0U;

    uint16_t ttl = render_t->ttl_sec > 0U ? render_t->ttl_sec : 30U;
    int64_t mac_age = now_s >= mac_updated ? (now_s - mac_updated) : 0;
    bool mac_expired = !has_data || (mac_age > (int64_t)ttl);
    if (mac_expired) {
        render_t->missing = true;
    }
    if (render_t->use_local_mcp) {
        if (jetkvm_is_mac_face(render_t->layout)) {
            if (active_agents > render_t->agents) {
                render_t->agents = active_agents;
            }
            if (s_local_mcp_hist_len > 0U) {
                if (render_t->hist_count == 0U) {
                    render_t->hist_count = s_local_mcp_hist_len;
                    for (uint8_t i = 0U; i < render_t->hist_count; ++i) {
                        render_t->hist_cpu[i] = render_t->cpu;
                        render_t->hist_ram[i] = render_t->ram;
                        render_t->hist_down_tenths[i] = render_t->down_tenths;
                        render_t->hist_up_tenths[i] = render_t->up_tenths;
                        render_t->hist_agents[i] = s_local_mcp_hist[i];
                    }
                } else {
                    uint8_t n = render_t->hist_count;
                    uint8_t merge_n =
                        s_local_mcp_hist_len < n ? s_local_mcp_hist_len : n;
                    for (uint8_t i = 0U; i < merge_n; ++i) {
                        uint8_t dst_i = (uint8_t)(n - merge_n + i);
                        uint8_t src_i =
                            (uint8_t)(s_local_mcp_hist_len - merge_n + i);
                        if (s_local_mcp_hist[src_i] >
                            render_t->hist_agents[dst_i]) {
                            render_t->hist_agents[dst_i] =
                                s_local_mcp_hist[src_i];
                        }
                    }
                }
            }
        }
        if (s_hw_ports_known) {
            render_t->port_status_set = true;
            if (!s_hw_network) {
                render_t->hdmi_state = -1;
                render_t->usb_state = -1;
                render_t->sessions = -1;
                render_t->link_issue = JETKVM_LINK_ISSUE_OFFLINE;
            } else {
                render_t->hdmi_state = s_hw_hdmi ? 1 : 0;
                render_t->usb_state = s_hw_usb ? 1 : 0;
                render_t->sessions =
                    (int16_t)(s_hw_sessions > 99U ? 99U : s_hw_sessions);
                render_t->link_issue = mac_expired ? JETKVM_LINK_ISSUE_STALE :
                                                     JETKVM_LINK_ISSUE_NONE;
            }
        }
    } else if (mac_expired && render_t->link_issue == JETKVM_LINK_ISSUE_NONE) {
        render_t->link_issue = JETKVM_LINK_ISSUE_STALE;
    }

    if (render_t->layout == JETKVM_MAC_FACE_AGENT_WATCH && !render_t->missing &&
        render_t->agents > 0U) {
        render_t->tick = ((raw_tick % 9U) == 6U) ? 6U : 0U;
    } else if (render_t->layout == JETKVM_BAMBU_FACE_BUILD_PLATE &&
               !render_t->missing && !render_t->bambu.idle &&
               !render_t->bambu.held && !render_t->bambu.done) {
        render_t->tick = raw_tick;
    } else if (render_t->theme_id == JETKVM_DECK_THEME_PIXEL_GROVE && !render_t->missing) {
        render_t->tick = raw_tick;
    } else {
        render_t->tick = 0U;
    }
    if (deck_snap.preview_active) {
        s_preview_snapshot = *render_t;
        s_preview_latched = true;
        s_preview_latched_view = active_view;
    } else {
        s_preview_latched = false;
        s_preview_latched_view = JETKVM_DECK_VIEW_INVALID;
    }
}

lv_obj_t *jetkvm_screen_activity_view_panel(uint8_t mode)
{
    switch (mode) {
    case JETKVM_HOME_VIEW_AI_OPS:
        return s_view_ai_panel;
    case JETKVM_HOME_VIEW_NETWORK:
        return s_view_net_panel;
    case JETKVM_HOME_VIEW_DESK_HUB:
        return s_view_desk_panel;
    default:
        return NULL;
    }
}

static void sync_mac_face_on_view_enter(void)
{
    if (!local_fullbleed_active()) {
        return;
    }
    if (s_mac_face_img == NULL || !screen_home_lit_and_visible()) {
        s_mac_render_deferred = true;
        return;
    }
    s_pending_layout_switch = false;
    s_local_layout_switch = false;
    jetkvm_screen_mac_telemetry_t render_t;
    memset(&render_t, 0, sizeof(render_t));
    prepare_mac_render_state(&render_t, s_active_native_layout, desk_now_sec(),
                             s_mac_last_active_agents, s_mac_local_tick);
    uint64_t render_hash = hash_mac_telemetry(&render_t);
    if (!s_mac_has_rendered || s_mac_render_deferred ||
        render_hash != s_mac_last_rendered_hash) {
        s_mac_render_state = render_t;
        s_mac_last_rendered_hash = render_hash;
        s_mac_has_rendered = true;
        s_mac_render_deferred = false;
        s_mac_last_raster_sec = desk_now_sec();
        lv_obj_invalidate(s_mac_face_img);
    }
}

static void on_deck_view_synced(uint8_t active_view, bool immediate)
{
    s_last_auto_cycle_sec = desk_now_sec();
    jetkvm_screen_deck_snapshot_t snap;
    jetkvm_screen_deck_get_snapshot(&snap);
    uint8_t native_layout = jetkvm_deck_view_to_native_layout(active_view);
    bool themed_native = (native_layout == JETKVM_MAC_FACE_NONE) &&
                         (snap.active_theme >= JETKVM_DECK_THEME_SWIFTUI &&
                          snap.active_theme <= JETKVM_DECK_THEME_PIXEL_GROVE);
    __atomic_store_n(&s_themed_native_active, themed_native, __ATOMIC_RELEASE);
    if (native_layout != JETKVM_MAC_FACE_NONE || themed_native) {
        s_view_mode = JETKVM_HOME_VIEW_DESK_HUB;
        if (s_active_native_layout != native_layout || themed_native) {
            s_active_native_layout = native_layout;
            s_pending_layout_switch = true;
        }
        __atomic_store_n(&s_public_fullbleed, true, __ATOMIC_RELEASE);
        if (immediate) {
            s_local_layout_switch = true;
            sync_mac_face_on_view_enter();
            update_view_visibility();
        }
    } else {
        s_active_native_layout = JETKVM_MAC_FACE_NONE;
        s_pending_layout_switch = false;
        s_view_mode = active_view < JETKVM_HOME_VIEW_COUNT ?
                          active_view :
                          JETKVM_HOME_VIEW_OVERVIEW;
        __atomic_store_n(&s_public_fullbleed, false, __ATOMIC_RELEASE);
        update_view_visibility();
    }
    if (immediate) {
        notify_view_changed();
    }
}

void jetkvm_screen_set_view_change_hook(void (*hook)(void))
{
    __atomic_store_n(&s_view_change_hook, hook, __ATOMIC_RELEASE);
}

static void notify_view_changed(void)
{
    void (*hook)(void) = __atomic_load_n(&s_view_change_hook, __ATOMIC_ACQUIRE);
    if (hook != NULL) {
        hook();
    }
}

void jetkvm_screen_activity_set_view_mode(uint8_t mode)
{
    s_view_mode = mode % JETKVM_HOME_VIEW_COUNT;
    jetkvm_screen_deck_select_builtin_view(s_view_mode);
    if (s_view_mode != JETKVM_HOME_VIEW_DESK_HUB) {
        s_active_native_layout = JETKVM_MAC_FACE_NONE;
        __atomic_store_n(&s_themed_native_active, false, __ATOMIC_RELEASE);
    }
    sync_mac_face_on_view_enter();
    update_view_visibility();
    notify_view_changed();
}

uint8_t jetkvm_screen_activity_get_view_mode(void)
{
    return s_view_mode;
}

uint8_t jetkvm_screen_activity_cycle_view_mode(void)
{
    (void)jetkvm_screen_deck_cycle_next();
    return s_view_mode;
}
