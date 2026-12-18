#include "jetkvm_screen_deck.h"

#include <stdio.h>
#include <string.h>

#include "jetkvm_screen_mac_faces.h"
#include "jetkvm_screen_orientation.h"

#ifndef JETKVM_DECK_NO_LVGL
#include <lvgl.h>
#include "ui/fonts.h"
#endif

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "jetkvm_factory_reset.h"
#include "nvs.h"
#endif

#define DECK_TOAST_DURATION_MS 1600ULL
#define DECK_QUICK_TOTAL 5U
#define DECK_OPTIONS_TOTAL 14U
#define DECK_CATEGORIES_TOTAL 7U
#define DECK_VISIBLE_ROWS 4U
#define DECK_STRIP_CLEAR 34
#define DECK_EDGE_PAD 8
#define DECK_EVENT_COOLDOWN_MS 30000ULL

typedef struct {
    const char *slug;
    const char *alias;
    const char *label;
    uint8_t native_layout;
    jetkvm_deck_family_t family;
} deck_view_meta_t;

static const deck_view_meta_t s_views[JETKVM_DECK_VIEW_COUNT] = {
    [JETKVM_DECK_VIEW_OVERVIEW] = {"overview", NULL, "Overview", 0U, JETKVM_DECK_FAMILY_NONE},
    [JETKVM_DECK_VIEW_AI_OPS] = {"ai_ops", NULL, "AI Ops", 0U, JETKVM_DECK_FAMILY_NONE},
    [JETKVM_DECK_VIEW_NETWORK] = {"network", NULL, "Network", 0U, JETKVM_DECK_FAMILY_NONE},
    [JETKVM_DECK_VIEW_DESK_CARD] = {"desk_card", "desk_hub", "Desk Card", 0U, JETKVM_DECK_FAMILY_NONE},
    [JETKVM_DECK_VIEW_MAC_PULSE] = {"pulse", "mac_pulse", "Mac Pulse", JETKVM_MAC_FACE_PULSE, JETKVM_DECK_FAMILY_MAC},
    [JETKVM_DECK_VIEW_MAC_TWIN_DIALS] = {"twin_dials", "mac_twin_dials", "Twin Dials", JETKVM_MAC_FACE_TWIN_DIALS, JETKVM_DECK_FAMILY_MAC},
    [JETKVM_DECK_VIEW_MAC_CHANNELS] = {"channels", "mac_channels", "Mac Channels", JETKVM_MAC_FACE_CHANNELS, JETKVM_DECK_FAMILY_MAC},
    [JETKVM_DECK_VIEW_MAC_TRAFFIC] = {"traffic", "mac_traffic", "Mac Traffic", JETKVM_MAC_FACE_TRAFFIC, JETKVM_DECK_FAMILY_MAC},
    [JETKVM_DECK_VIEW_MAC_AGENT_WATCH] = {"agent_watch", "mac_agent_watch", "Agent Watch", JETKVM_MAC_FACE_AGENT_WATCH, JETKVM_DECK_FAMILY_MAC},
    [JETKVM_DECK_VIEW_MAC_MOSAIC] = {"mosaic", "mac_mosaic", "Mac Mosaic", JETKVM_MAC_FACE_MOSAIC, JETKVM_DECK_FAMILY_MAC},
    [JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE] = {"bambu_build_plate", NULL, "Build Plate", JETKVM_BAMBU_FACE_BUILD_PLATE, JETKVM_DECK_FAMILY_BAMBU},
    [JETKVM_DECK_VIEW_BAMBU_TIME_DIAL] = {"bambu_time_dial", NULL, "Time Dial", JETKVM_BAMBU_FACE_TIME_DIAL, JETKVM_DECK_FAMILY_BAMBU},
    [JETKVM_DECK_VIEW_BAMBU_THERMALS] = {"bambu_thermals", NULL, "Thermals", JETKVM_BAMBU_FACE_THERMALS, JETKVM_DECK_FAMILY_BAMBU},
    [JETKVM_DECK_VIEW_BAMBU_SPOOL_RACK] = {"bambu_spool_rack", NULL, "Spool Rack", JETKVM_BAMBU_FACE_SPOOL_RACK, JETKVM_DECK_FAMILY_BAMBU},
    [JETKVM_DECK_VIEW_BAMBU_LAYER_STACK] = {"bambu_layer_stack", NULL, "Layer Stack", JETKVM_BAMBU_FACE_LAYER_STACK, JETKVM_DECK_FAMILY_BAMBU},
    [JETKVM_DECK_VIEW_BAMBU_JOB_TICKET] = {"bambu_job_ticket", NULL, "Job Ticket", JETKVM_BAMBU_FACE_JOB_TICKET, JETKVM_DECK_FAMILY_BAMBU},
    [JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY] = {"unraid_array_bay", NULL, "Array Bay", JETKVM_UNRAID_FACE_ARRAY_BAY, JETKVM_DECK_FAMILY_UNRAID},
    [JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL] = {"unraid_container_wall", NULL, "Containers", JETKVM_UNRAID_FACE_CONTAINER_WALL, JETKVM_DECK_FAMILY_UNRAID},
    [JETKVM_DECK_VIEW_UNRAID_AIRWAVES] = {"unraid_airwaves", NULL, "Airwaves", JETKVM_UNRAID_FACE_AIRWAVES, JETKVM_DECK_FAMILY_UNRAID},
    [JETKVM_DECK_VIEW_UNRAID_LOAD_RINGS] = {"unraid_load_rings", NULL, "Load Rings", JETKVM_UNRAID_FACE_LOAD_RINGS, JETKVM_DECK_FAMILY_UNRAID},
    [JETKVM_DECK_VIEW_UNRAID_TOPOLOGY] = {"unraid_topology", NULL, "Topology", JETKVM_UNRAID_FACE_TOPOLOGY, JETKVM_DECK_FAMILY_UNRAID},
    [JETKVM_DECK_VIEW_UNRAID_STRIP_CHART] = {"unraid_strip_chart", NULL, "Strip Chart", JETKVM_UNRAID_FACE_STRIP_CHART, JETKVM_DECK_FAMILY_UNRAID},
    [JETKVM_DECK_VIEW_HOME_NET_OVERVIEW] = {"home_net_overview", "home_net", "Home Net", JETKVM_NET_FACE_OVERVIEW, JETKVM_DECK_FAMILY_NETWORK},
    [JETKVM_DECK_VIEW_HOME_NET_BANDS] = {"home_net_bands", "wifi_bands", "Wi-Fi Bands", JETKVM_NET_FACE_BANDS, JETKVM_DECK_FAMILY_NETWORK},
    [JETKVM_DECK_VIEW_METICULOUS_MACHINE] = {"meticulous_machine", "espresso", "Espresso", JETKVM_METIC_FACE_MACHINE, JETKVM_DECK_FAMILY_METICULOUS},
    [JETKVM_DECK_VIEW_METICULOUS_DIAL] = {"meticulous_dial", "brew_dial", "Brew Dial", JETKVM_METIC_FACE_DIAL, JETKVM_DECK_FAMILY_METICULOUS},
    [JETKVM_DECK_VIEW_METICULOUS_COVER] = {"meticulous_cover", "profile_art", "Profile Art", JETKVM_METIC_FACE_COVER, JETKVM_DECK_FAMILY_METICULOUS},
    [JETKVM_DECK_VIEW_METICULOUS_GRAPH] = {"meticulous_graph", "shot_graph", "Shot Graph", JETKVM_METIC_FACE_GRAPH, JETKVM_DECK_FAMILY_METICULOUS},
    [JETKVM_DECK_VIEW_METICULOUS_SCALE] = {"meticulous_scale", "cup_scale", "Cup Scale", JETKVM_METIC_FACE_SCALE, JETKVM_DECK_FAMILY_METICULOUS},
    [JETKVM_DECK_VIEW_METICULOUS_GLANCE] = {"meticulous_glance", "at_a_glance", "At a Glance", JETKVM_METIC_FACE_GLANCE, JETKVM_DECK_FAMILY_METICULOUS},
};

typedef struct {
    const char *slug;
    const char *label;
} deck_theme_meta_t;

static const deck_theme_meta_t s_themes[JETKVM_DECK_THEME_COUNT] = {
    [JETKVM_DECK_THEME_DEFAULT] = {"default", "Default"},
    [JETKVM_DECK_THEME_CLASSIC] = {"classic", "Classic"},
    [JETKVM_DECK_THEME_SWIFTUI] = {"swiftui", "SwiftUI"},
    [JETKVM_DECK_THEME_MATERIAL] = {"material", "Material"},
    [JETKVM_DECK_THEME_CYBERPUNK] = {"cyberpunk", "Cyberpunk"},
    [JETKVM_DECK_THEME_VICE_COAST] = {"vice_coast", "Vice Coast"},
    [JETKVM_DECK_THEME_BLUEPRINT] = {"blueprint", "Blueprint"},
    [JETKVM_DECK_THEME_PIXEL_GROVE] = {"pixel_grove", "Pixel Grove"},
    [JETKVM_DECK_THEME_METICULOUS] = {"meticulous", "Meticulous"},
};

#ifdef ESP_PLATFORM
static const char *TAG = "screen_deck";
static portMUX_TYPE s_deck_init_mux = portMUX_INITIALIZER_UNLOCKED;
static StaticSemaphore_t s_deck_mutex_buf;
static SemaphoreHandle_t s_deck_mutex;
static bool s_save_worker_running;

static inline void deck_lock(void)
{
    SemaphoreHandle_t m = __atomic_load_n(&s_deck_mutex, __ATOMIC_ACQUIRE);
    if (__builtin_expect(m == NULL, 0)) {
        taskENTER_CRITICAL(&s_deck_init_mux);
        if (s_deck_mutex == NULL) {
            __atomic_store_n(&s_deck_mutex,
                             xSemaphoreCreateMutexStatic(&s_deck_mutex_buf),
                             __ATOMIC_RELEASE);
        }
        m = s_deck_mutex;
        taskEXIT_CRITICAL(&s_deck_init_mux);
    }
    (void)xSemaphoreTake(m, portMAX_DELAY);
}

static inline void deck_unlock(void)
{
    (void)xSemaphoreGive(s_deck_mutex);
}
#else
static inline void deck_lock(void) {}
static inline void deck_unlock(void) {}
#endif

uint64_t jetkvm_screen_deck_clock_ms(void)
{
#ifdef ESP_PLATFORM
    int64_t us = esp_timer_get_time();
    return us > 0 ? (uint64_t)(us / 1000LL) : 1ULL;
#elif !defined(JETKVM_DECK_NO_LVGL)
    return (uint64_t)lv_tick_get();
#else
    return 1000ULL;
#endif
}

static uint64_t deck_now_ms_default(void)
{
    return jetkvm_screen_deck_clock_ms();
}

static bool s_deck_initialized;
static jetkvm_screen_deck_nvs_v2_t s_deck;
static uint8_t s_live_family_mask;
static jetkvm_deck_family_t s_seeded_family;
static bool s_nvs_dirty;
static uint32_t s_nvs_dirty_gen;
static uint8_t s_nvs_fail_count;
static uint64_t s_nvs_due_ms;
static uint64_t s_last_nvs_save_ms;
static bool s_remote_view_dirty;
static bool s_kvm_busy;
static bool s_viewer_streaming;
static uint8_t s_transient_view = JETKVM_DECK_VIEW_INVALID;
static uint64_t s_event_return_ms;
static uint64_t s_last_event_ms[8];
static uint64_t s_last_manual_ms;
static bool s_pending_toast_flag;
static char s_pending_toast_msg[36];
static uint64_t s_pending_toast_dur_ms;
#ifndef ESP_PLATFORM
static jetkvm_deck_test_nvs_write_fn_t s_test_nvs_writer;
static jetkvm_deck_test_nvs_v2_write_fn_t s_test_nvs_v2_writer;
#endif

static jetkvm_deck_ui_mode_t s_ui_mode = JETKVM_DECK_UI_CLOSED;

static inline jetkvm_deck_ui_mode_t deck_ui_mode_load(void)
{
    return (jetkvm_deck_ui_mode_t)__atomic_load_n(&s_ui_mode, __ATOMIC_ACQUIRE);
}

static inline void deck_ui_mode_store(jetkvm_deck_ui_mode_t mode)
{
    __atomic_store_n(&s_ui_mode, mode, __ATOMIC_RELEASE);
}

static uint8_t s_ui_cursor;
static uint8_t s_category_idx;
static bool s_reorder_changed;
static uint8_t s_reorder_saved_order[JETKVM_DECK_MAX_VIEWS];
static uint8_t s_reorder_saved_count;
static uint8_t s_reorder_saved_slot;
static bool s_theme_preview_active;
static uint8_t s_theme_preview_view;
static uint8_t s_theme_preview_id;
static jetkvm_deck_ui_mode_t s_theme_return_mode = JETKVM_DECK_UI_CLOSED;
static uint8_t s_theme_compat_list[JETKVM_DECK_THEME_COUNT];
static uint8_t s_theme_compat_count;
static uint8_t s_theme_compat_idx;
static uint64_t s_ui_last_input_ms;
static uint64_t s_toast_until_ms;
static uint16_t s_rotation_deg;
static void (*s_view_sync_cb)(uint8_t active_view, bool immediate);
static uint16_t (*s_cycle_rotation_cb)(void);
static uint8_t (*s_cycle_brightness_cb)(void);
static uint16_t (*s_get_rotation_cb)(void);
static uint8_t (*s_get_brightness_cb)(void);

#ifndef JETKVM_DECK_NO_LVGL
static lv_obj_t *s_modal_card;
static lv_obj_t *s_hdr_row;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_badge;
static lv_obj_t *s_rows[DECK_VISIBLE_ROWS];
static lv_obj_t *s_row_left[DECK_VISIBLE_ROWS];
static lv_obj_t *s_row_right[DECK_VISIBLE_ROWS];
static lv_obj_t *s_hint_bar;
static lv_obj_t *s_hint_label;
static lv_obj_t *s_theme_card;
static lv_obj_t *s_theme_top_row;
static lv_obj_t *s_theme_name_lbl;
static lv_obj_t *s_theme_pos_lbl;
static lv_obj_t *s_theme_hint_lbl;
static lv_obj_t *s_reorder_frame;
static lv_obj_t *s_reorder_top_pill;
static lv_obj_t *s_reorder_top_label;
static lv_obj_t *s_reorder_top_badge;
static lv_obj_t *s_reorder_bot_pill;
static lv_obj_t *s_reorder_bot_label;
static lv_obj_t *s_toast_box;
static lv_obj_t *s_toast_label;
#endif

static void deck_ui_refresh(void);
static void deck_show_toast_ms(const char *msg, uint64_t now_ms, uint64_t duration_ms);
static void deck_show_toast(const char *msg, uint64_t now_ms);
static void deck_hide_toast(void);
static void deck_schedule_nvs_save_locked(uint64_t now_ms);
static void deck_spawn_save_worker_if_needed(uint64_t now_ms);
static void notify_active_view(uint8_t view_id, bool immediate);

uint32_t jetkvm_deck_crc32(const void *data, size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0U; i < len; ++i) {
        crc ^= (uint32_t)bytes[i];
        for (unsigned b = 0U; b < 8U; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1UL));
            crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
        }
    }
    return ~crc;
}

static bool valid_auto_cycle(uint8_t sec)
{
    return sec == 0U || sec == 10U || sec == 30U || sec == 60U;
}

bool jetkvm_deck_nvs_validate(const jetkvm_screen_deck_nvs_t *rec)
{
    if (rec == NULL || rec->magic != JETKVM_DECK_MAGIC ||
        rec->version != JETKVM_DECK_VERSION || rec->customized > 1U ||
        rec->count == 0U || rec->count > JETKVM_DECK_LEGACY_MAX_VIEWS ||
        rec->active_slot >= rec->count ||
        !valid_auto_cycle(rec->auto_cycle_sec) ||
        rec->port_bar_mode >= JETKVM_DECK_PORT_BAR_MODE_COUNT ||
        rec->contrast_mode >= JETKVM_DECK_CONTRAST_MODE_COUNT ||
        rec->trace_scale_mode >= JETKVM_DECK_TRACE_SCALE_MODE_COUNT ||
        rec->auto_switch_off > 1U) {
        return false;
    }
    uint32_t expected_crc = jetkvm_deck_crc32(
        rec, offsetof(jetkvm_screen_deck_nvs_t, crc32));
    if (rec->crc32 != expected_crc) {
        return false;
    }
    uint32_t seen_mask = 0U;
    for (uint8_t i = 0U; i < rec->count; ++i) {
        uint8_t v = rec->order[i];
        if (v >= JETKVM_DECK_LEGACY_MAX_VIEWS) {
            return false;
        }
        uint32_t bit = 1UL << v;
        if ((seen_mask & bit) != 0U) {
            return false;
        }
        seen_mask |= bit;
    }
    return seen_mask == rec->enabled_mask;
}

void jetkvm_deck_nvs_seal(jetkvm_screen_deck_nvs_t *rec)
{
    if (rec == NULL) {
        return;
    }
    rec->magic = JETKVM_DECK_MAGIC;
    rec->version = JETKVM_DECK_VERSION;
    rec->reserved = 0U;
    for (uint8_t i = rec->count; i < JETKVM_DECK_LEGACY_MAX_VIEWS; ++i) {
        rec->order[i] = 0U;
    }
    rec->crc32 = jetkvm_deck_crc32(rec, offsetof(jetkvm_screen_deck_nvs_t, crc32));
}

bool jetkvm_deck_nvs_v2_validate(const jetkvm_screen_deck_nvs_v2_t *rec)
{
    if (rec == NULL || rec->magic != JETKVM_DECK_MAGIC_V2 ||
        rec->version != JETKVM_DECK_VERSION_V2 || rec->customized > 1U ||
        rec->count == 0U || rec->count > JETKVM_DECK_MAX_VIEWS ||
        rec->active_slot >= rec->count ||
        !valid_auto_cycle(rec->auto_cycle_sec) ||
        rec->port_bar_mode >= JETKVM_DECK_PORT_BAR_MODE_COUNT ||
        rec->port_bar_style >= JETKVM_DECK_PORT_STYLE_COUNT ||
        rec->contrast_mode >= JETKVM_DECK_CONTRAST_MODE_COUNT ||
        rec->trace_scale_mode >= JETKVM_DECK_TRACE_SCALE_MODE_COUNT ||
        rec->trace_range_mode >= JETKVM_DECK_TRACE_RANGE_COUNT ||
        rec->auto_switch_off > 1U ||
        rec->default_theme >= JETKVM_DECK_THEME_COUNT) {
        return false;
    }
    uint32_t expected_crc = jetkvm_deck_crc32(
        rec, offsetof(jetkvm_screen_deck_nvs_v2_t, crc32));
    if (rec->crc32 != expected_crc) {
        return false;
    }
    uint32_t seen_mask = 0U;
    for (uint8_t i = 0U; i < rec->count; ++i) {
        uint8_t v = rec->order[i];
        if (v >= JETKVM_DECK_VIEW_COUNT) {
            return false;
        }
        uint32_t bit = 1UL << v;
        if ((seen_mask & bit) != 0U) {
            return false;
        }
        seen_mask |= bit;
    }
    if (seen_mask != rec->enabled_mask) {
        return false;
    }
    for (uint8_t v = 0U; v < JETKVM_DECK_MAX_VIEWS; ++v) {
        if (rec->themes[v] >= JETKVM_DECK_THEME_COUNT) {
            return false;
        }
    }
    return true;
}

void jetkvm_deck_nvs_v2_seal(jetkvm_screen_deck_nvs_v2_t *rec)
{
    if (rec == NULL) {
        return;
    }
    rec->magic = JETKVM_DECK_MAGIC_V2;
    rec->version = JETKVM_DECK_VERSION_V2;
    rec->reserved0 = 0U;
    memset(rec->reserved, 0, sizeof(rec->reserved));
    for (uint8_t i = rec->count; i < JETKVM_DECK_MAX_VIEWS; ++i) {
        rec->order[i] = 0U;
    }
    rec->crc32 = jetkvm_deck_crc32(rec, offsetof(jetkvm_screen_deck_nvs_v2_t, crc32));
}

void jetkvm_deck_nvs_v2_to_v1(const jetkvm_screen_deck_nvs_v2_t *v2,
                              jetkvm_screen_deck_nvs_t *v1)
{
    if (v2 == NULL || v1 == NULL) {
        return;
    }
    memset(v1, 0, sizeof(*v1));
    v1->customized = v2->customized;
    v1->auto_cycle_sec = v2->auto_cycle_sec;
    v1->port_bar_mode = v2->port_bar_mode;
    v1->contrast_mode = v2->contrast_mode;
    v1->trace_scale_mode = v2->trace_scale_mode;
    v1->deck_revision = v2->deck_revision;
    v1->auto_switch_off = v2->auto_switch_off;

    uint8_t active_v = v2->active_slot < v2->count ? v2->order[v2->active_slot] : 0U;
    uint8_t n = 0U;
    uint32_t mask = 0U;
    v1->active_slot = 0U;
    for (uint8_t i = 0U; i < v2->count && n < JETKVM_DECK_LEGACY_MAX_VIEWS; ++i) {
        uint8_t v = v2->order[i];
        if (v < JETKVM_DECK_LEGACY_MAX_VIEWS) {
            if (v == active_v) {
                v1->active_slot = n;
            }
            v1->order[n++] = v;
            mask |= (1UL << v);
        }
    }
    if (n == 0U) {
        v1->order[0] = JETKVM_DECK_VIEW_OVERVIEW;
        mask = (1UL << JETKVM_DECK_VIEW_OVERVIEW);
        n = 1U;
        v1->active_slot = 0U;
    }
    v1->count = n;
    v1->enabled_mask = mask;
    jetkvm_deck_nvs_seal(v1);
}

void jetkvm_deck_nvs_v1_to_v2(const jetkvm_screen_deck_nvs_t *v1,
                              jetkvm_screen_deck_nvs_v2_t *v2)
{
    if (v1 == NULL || v2 == NULL) {
        return;
    }
    memset(v2, 0, sizeof(*v2));
    v2->customized = v1->customized;
    v2->active_slot = v1->active_slot;
    v2->count = v1->count;
    v2->auto_cycle_sec = v1->auto_cycle_sec;
    v2->port_bar_mode = v1->port_bar_mode;
    v2->port_bar_style = JETKVM_DECK_PORT_STYLE_LABELS;
    v2->contrast_mode = v1->contrast_mode;
    v2->trace_scale_mode = v1->trace_scale_mode;
    v2->trace_range_mode = JETKVM_DECK_TRACE_RANGE_60S;
    v2->auto_switch_off = v1->auto_switch_off;
    v2->default_theme = JETKVM_DECK_THEME_CLASSIC;
    v2->deck_revision = v1->deck_revision;
    v2->enabled_mask = v1->enabled_mask;
    v2->event_mask = JETKVM_DECK_EVENT_ALL_MASK;
    memcpy(v2->order, v1->order, v1->count);
    jetkvm_deck_nvs_v2_seal(v2);
}

uint8_t jetkvm_deck_view_from_slug(const char *slug)
{
    if (slug == NULL || slug[0] == '\0') {
        return JETKVM_DECK_VIEW_INVALID;
    }
    for (uint8_t i = 0U; i < JETKVM_DECK_VIEW_COUNT; ++i) {
        if (strcmp(slug, s_views[i].slug) == 0 ||
            (s_views[i].alias != NULL && strcmp(slug, s_views[i].alias) == 0)) {
            return i;
        }
    }
    return JETKVM_DECK_VIEW_INVALID;
}

const char *jetkvm_deck_view_slug(uint8_t view_id)
{
    return view_id < JETKVM_DECK_VIEW_COUNT ? s_views[view_id].slug : "overview";
}

const char *jetkvm_deck_view_label(uint8_t view_id)
{
    return view_id < JETKVM_DECK_VIEW_COUNT ? s_views[view_id].label : "Overview";
}

uint8_t jetkvm_deck_view_to_native_layout(uint8_t view_id)
{
    return view_id < JETKVM_DECK_VIEW_COUNT ? s_views[view_id].native_layout : 0U;
}

uint8_t jetkvm_deck_view_from_native_layout(uint8_t native_layout)
{
    for (uint8_t i = 0U; i < JETKVM_DECK_VIEW_COUNT; ++i) {
        if (s_views[i].native_layout != 0U &&
            s_views[i].native_layout == native_layout) {
            return i;
        }
    }
    return JETKVM_DECK_VIEW_INVALID;
}

jetkvm_deck_family_t jetkvm_deck_view_family(uint8_t view_id)
{
    return view_id < JETKVM_DECK_VIEW_COUNT ? s_views[view_id].family :
                                              JETKVM_DECK_FAMILY_NONE;
}

const char *jetkvm_deck_family_name(jetkvm_deck_family_t family)
{
    switch (family) {
    case JETKVM_DECK_FAMILY_MAC:
        return "Mac mini";
    case JETKVM_DECK_FAMILY_BAMBU:
        return "Bambu X2D";
    case JETKVM_DECK_FAMILY_UNRAID:
        return "Unraid";
    case JETKVM_DECK_FAMILY_NETWORK:
        return "Home Net";
    case JETKVM_DECK_FAMILY_METICULOUS:
        return "Meticulous";
    default:
        return "JetKVM";
    }
}

static uint8_t family_bit(jetkvm_deck_family_t fam)
{
    switch (fam) {
    case JETKVM_DECK_FAMILY_MAC:
        return JETKVM_DECK_FAMILY_BIT_MAC;
    case JETKVM_DECK_FAMILY_BAMBU:
        return JETKVM_DECK_FAMILY_BIT_BAMBU;
    case JETKVM_DECK_FAMILY_UNRAID:
        return JETKVM_DECK_FAMILY_BIT_UNRAID;
    case JETKVM_DECK_FAMILY_NETWORK:
        return JETKVM_DECK_FAMILY_BIT_NETWORK;
    case JETKVM_DECK_FAMILY_METICULOUS:
        return JETKVM_DECK_FAMILY_BIT_METICULOUS;
    default:
        return 0U;
    }
}

static void family_view_range(jetkvm_deck_family_t fam, uint8_t *first_out, uint8_t *last_out)
{
    switch (fam) {
    case JETKVM_DECK_FAMILY_MAC:
        *first_out = JETKVM_DECK_VIEW_MAC_PULSE;
        *last_out = JETKVM_DECK_VIEW_MAC_MOSAIC;
        break;
    case JETKVM_DECK_FAMILY_BAMBU:
        *first_out = JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE;
        *last_out = JETKVM_DECK_VIEW_BAMBU_JOB_TICKET;
        break;
    case JETKVM_DECK_FAMILY_UNRAID:
        *first_out = JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY;
        *last_out = JETKVM_DECK_VIEW_UNRAID_STRIP_CHART;
        break;
    case JETKVM_DECK_FAMILY_NETWORK:
        *first_out = JETKVM_DECK_VIEW_HOME_NET_OVERVIEW;
        *last_out = JETKVM_DECK_VIEW_HOME_NET_BANDS;
        break;
    case JETKVM_DECK_FAMILY_METICULOUS:
        *first_out = JETKVM_DECK_VIEW_METICULOUS_MACHINE;
        *last_out = JETKVM_DECK_VIEW_METICULOUS_GLANCE;
        break;
    default:
        *first_out = JETKVM_DECK_VIEW_OVERVIEW;
        *last_out = JETKVM_DECK_VIEW_DESK_CARD;
        break;
    }
}

const char *jetkvm_deck_theme_slug(uint8_t theme_id)
{
    return theme_id < JETKVM_DECK_THEME_COUNT ? s_themes[theme_id].slug : "classic";
}

const char *jetkvm_deck_theme_label(uint8_t theme_id)
{
    return theme_id < JETKVM_DECK_THEME_COUNT ? s_themes[theme_id].label : "Classic";
}

bool jetkvm_deck_theme_parse(const char *name, uint8_t *out)
{
    if (name == NULL || out == NULL) {
        return false;
    }
    for (uint8_t i = 0U; i < JETKVM_DECK_THEME_COUNT; ++i) {
        if (strcmp(name, s_themes[i].slug) == 0) {
            *out = i;
            return true;
        }
    }
    if (strcmp(name, "vice") == 0) {
        *out = JETKVM_DECK_THEME_VICE_COAST;
        return true;
    }
    if (strcmp(name, "pixel") == 0) {
        *out = JETKVM_DECK_THEME_PIXEL_GROVE;
        return true;
    }
    return false;
}

uint8_t jetkvm_deck_compatible_themes(uint8_t view_id, uint8_t *out, uint8_t max_out)
{
    if (out == NULL || max_out == 0U || view_id >= JETKVM_DECK_VIEW_COUNT) {
        return 0U;
    }
    uint8_t n = 0U;
    if (jetkvm_deck_view_family(view_id) == JETKVM_DECK_FAMILY_METICULOUS) {
        const uint8_t list[] = {
            JETKVM_DECK_THEME_METICULOUS,
            JETKVM_DECK_THEME_SWIFTUI,
            JETKVM_DECK_THEME_MATERIAL,
            JETKVM_DECK_THEME_CYBERPUNK,
            JETKVM_DECK_THEME_VICE_COAST,
            JETKVM_DECK_THEME_BLUEPRINT,
            JETKVM_DECK_THEME_PIXEL_GROVE,
        };
        for (size_t i = 0U; i < sizeof(list) && n < max_out; ++i) {
            out[n++] = list[i];
        }
        return n;
    }
    const uint8_t list[] = {
        JETKVM_DECK_THEME_CLASSIC,
        JETKVM_DECK_THEME_SWIFTUI,
        JETKVM_DECK_THEME_MATERIAL,
        JETKVM_DECK_THEME_CYBERPUNK,
        JETKVM_DECK_THEME_VICE_COAST,
        JETKVM_DECK_THEME_BLUEPRINT,
        JETKVM_DECK_THEME_PIXEL_GROVE,
    };
    for (size_t i = 0U; i < sizeof(list) && n < max_out; ++i) {
        out[n++] = list[i];
    }
    return n;
}

bool jetkvm_deck_theme_compatible(uint8_t view_id, uint8_t theme_id)
{
    if (theme_id == JETKVM_DECK_THEME_DEFAULT) {
        return view_id < JETKVM_DECK_VIEW_COUNT;
    }
    uint8_t list[JETKVM_DECK_THEME_COUNT];
    uint8_t n = jetkvm_deck_compatible_themes(view_id, list, JETKVM_DECK_THEME_COUNT);
    for (uint8_t i = 0U; i < n; ++i) {
        if (list[i] == theme_id) {
            return true;
        }
    }
    return false;
}

static uint8_t resolve_theme_locked(uint8_t view_id)
{
    if (view_id >= JETKVM_DECK_VIEW_COUNT) {
        return JETKVM_DECK_THEME_CLASSIC;
    }
    if (s_theme_preview_active && view_id == s_theme_preview_view) {
        return s_theme_preview_id;
    }
    uint8_t t = s_deck.themes[view_id];
    if (t == JETKVM_DECK_THEME_DEFAULT) {
        if (jetkvm_deck_view_family(view_id) == JETKVM_DECK_FAMILY_METICULOUS) {
            t = (s_deck.default_theme >= JETKVM_DECK_THEME_SWIFTUI &&
                 s_deck.default_theme <= JETKVM_DECK_THEME_PIXEL_GROVE)
                    ? s_deck.default_theme
                    : JETKVM_DECK_THEME_METICULOUS;
        } else {
            t = (s_deck.default_theme >= JETKVM_DECK_THEME_CLASSIC &&
                 s_deck.default_theme <= JETKVM_DECK_THEME_PIXEL_GROVE)
                    ? s_deck.default_theme
                    : JETKVM_DECK_THEME_CLASSIC;
        }
    }
    if (!jetkvm_deck_theme_compatible(view_id, t)) {
        return jetkvm_deck_view_family(view_id) == JETKVM_DECK_FAMILY_METICULOUS
                   ? JETKVM_DECK_THEME_METICULOUS
                   : JETKVM_DECK_THEME_CLASSIC;
    }
    return t;
}

uint8_t jetkvm_deck_effective_theme(const jetkvm_screen_deck_snapshot_t *snap, uint8_t view_id)
{
    if (snap == NULL || view_id >= JETKVM_DECK_VIEW_COUNT) {
        return JETKVM_DECK_THEME_CLASSIC;
    }
    if (snap->preview_active && view_id == snap->preview_view) {
        return snap->preview_theme;
    }
    uint8_t t = snap->themes[view_id];
    if (t == JETKVM_DECK_THEME_DEFAULT) {
        if (jetkvm_deck_view_family(view_id) == JETKVM_DECK_FAMILY_METICULOUS) {
            t = (snap->default_theme >= JETKVM_DECK_THEME_SWIFTUI &&
                 snap->default_theme <= JETKVM_DECK_THEME_PIXEL_GROVE)
                    ? snap->default_theme
                    : JETKVM_DECK_THEME_METICULOUS;
        } else {
            t = (snap->default_theme >= JETKVM_DECK_THEME_CLASSIC &&
                 snap->default_theme <= JETKVM_DECK_THEME_PIXEL_GROVE)
                    ? snap->default_theme
                    : JETKVM_DECK_THEME_CLASSIC;
        }
    }
    return jetkvm_deck_theme_compatible(view_id, t)
               ? t
               : (jetkvm_deck_view_family(view_id) == JETKVM_DECK_FAMILY_METICULOUS
                      ? JETKVM_DECK_THEME_METICULOUS
                      : JETKVM_DECK_THEME_CLASSIC);
}

const char *jetkvm_deck_port_bar_mode_name(uint8_t mode)
{
    switch (mode) {
    case JETKVM_DECK_PORT_BAR_AUTO:
        return "auto";
    case JETKVM_DECK_PORT_BAR_HIDDEN:
        return "hidden";
    default:
        return "always";
    }
}

bool jetkvm_deck_port_bar_mode_parse(const char *name, uint8_t *out)
{
    if (name == NULL || out == NULL) {
        return false;
    }
    if (strcmp(name, "auto") == 0) {
        *out = JETKVM_DECK_PORT_BAR_AUTO;
        return true;
    }
    if (strcmp(name, "always") == 0) {
        *out = JETKVM_DECK_PORT_BAR_ALWAYS;
        return true;
    }
    if (strcmp(name, "hidden") == 0 || strcmp(name, "off") == 0) {
        *out = JETKVM_DECK_PORT_BAR_HIDDEN;
        return true;
    }
    return false;
}

const char *jetkvm_deck_port_bar_style_name(uint8_t style)
{
    switch (style) {
    case JETKVM_DECK_PORT_STYLE_TWIN_PORTS:
        return "twin_ports";
    case JETKVM_DECK_PORT_STYLE_SMART_ALERT:
        return "smart_alert";
    case JETKVM_DECK_PORT_STYLE_LINK_STATS:
        return "link_stats";
    default:
        return "port_labels";
    }
}

const char *jetkvm_deck_port_bar_style_label(uint8_t style)
{
    switch (style) {
    case JETKVM_DECK_PORT_STYLE_TWIN_PORTS:
        return "Twin";
    case JETKVM_DECK_PORT_STYLE_SMART_ALERT:
        return "Alert";
    case JETKVM_DECK_PORT_STYLE_LINK_STATS:
        return "Stats";
    default:
        return "Labels";
    }
}

bool jetkvm_deck_port_bar_style_parse(const char *name, uint8_t *out)
{
    if (name == NULL || out == NULL) {
        return false;
    }
    if (strcmp(name, "port_labels") == 0 || strcmp(name, "labels") == 0) {
        *out = JETKVM_DECK_PORT_STYLE_LABELS;
        return true;
    }
    if (strcmp(name, "twin_ports") == 0 || strcmp(name, "twin") == 0) {
        *out = JETKVM_DECK_PORT_STYLE_TWIN_PORTS;
        return true;
    }
    if (strcmp(name, "smart_alert") == 0 || strcmp(name, "alert") == 0) {
        *out = JETKVM_DECK_PORT_STYLE_SMART_ALERT;
        return true;
    }
    if (strcmp(name, "link_stats") == 0 || strcmp(name, "stats") == 0) {
        *out = JETKVM_DECK_PORT_STYLE_LINK_STATS;
        return true;
    }
    return false;
}

const char *jetkvm_deck_contrast_mode_name(uint8_t mode)
{
    switch (mode) {
    case JETKVM_DECK_CONTRAST_HIGH:
        return "high";
    case JETKVM_DECK_CONTRAST_NIGHT:
        return "night";
    default:
        return "standard";
    }
}

bool jetkvm_deck_contrast_mode_parse(const char *name, uint8_t *out)
{
    if (name == NULL || out == NULL) {
        return false;
    }
    if (strcmp(name, "standard") == 0 || strcmp(name, "default") == 0) {
        *out = JETKVM_DECK_CONTRAST_STANDARD;
        return true;
    }
    if (strcmp(name, "high") == 0) {
        *out = JETKVM_DECK_CONTRAST_HIGH;
        return true;
    }
    if (strcmp(name, "night") == 0 || strcmp(name, "dim") == 0) {
        *out = JETKVM_DECK_CONTRAST_NIGHT;
        return true;
    }
    return false;
}

const char *jetkvm_deck_trace_scale_mode_name(uint8_t mode)
{
    return mode == JETKVM_DECK_TRACE_SCALE_PEAK ? "peak" : "60s";
}

bool jetkvm_deck_trace_scale_mode_parse(const char *name, uint8_t *out)
{
    if (name == NULL || out == NULL) {
        return false;
    }
    if (strcmp(name, "60s") == 0 || strcmp(name, "rolling") == 0) {
        *out = JETKVM_DECK_TRACE_SCALE_60S;
        return true;
    }
    if (strcmp(name, "peak") == 0) {
        *out = JETKVM_DECK_TRACE_SCALE_PEAK;
        return true;
    }
    return false;
}

const char *jetkvm_deck_trace_range_mode_name(uint8_t mode)
{
    switch (mode) {
    case JETKVM_DECK_TRACE_RANGE_30S:
        return "30s";
    case JETKVM_DECK_TRACE_RANGE_15S:
        return "15s";
    default:
        return "60s";
    }
}

bool jetkvm_deck_trace_range_mode_parse(const char *name, uint8_t *out)
{
    if (name == NULL || out == NULL) {
        return false;
    }
    if (strcmp(name, "60s") == 0) {
        *out = JETKVM_DECK_TRACE_RANGE_60S;
        return true;
    }
    if (strcmp(name, "30s") == 0) {
        *out = JETKVM_DECK_TRACE_RANGE_30S;
        return true;
    }
    if (strcmp(name, "15s") == 0) {
        *out = JETKVM_DECK_TRACE_RANGE_15S;
        return true;
    }
    return false;
}

static void deck_seed_default_locked(jetkvm_deck_family_t fam, uint8_t preferred_view, bool keep_revision)
{
    uint32_t rev = keep_revision ? s_deck.deck_revision : 0U;
    uint8_t keep_auto_off = keep_revision ? s_deck.auto_switch_off : 0U;
    memset(&s_deck, 0, sizeof(s_deck));
    s_deck.deck_revision = rev;
    s_deck.customized = 0U;
    s_deck.auto_switch_off = keep_auto_off;
    s_deck.port_bar_mode = JETKVM_DECK_PORT_BAR_ALWAYS;
    s_deck.port_bar_style = JETKVM_DECK_PORT_STYLE_LABELS;
    s_deck.contrast_mode = JETKVM_DECK_CONTRAST_STANDARD;
    s_deck.trace_scale_mode = JETKVM_DECK_TRACE_SCALE_60S;
    s_deck.trace_range_mode = JETKVM_DECK_TRACE_RANGE_60S;
    s_deck.auto_cycle_sec = 0U;
    s_deck.default_theme = JETKVM_DECK_THEME_CLASSIC;
    s_deck.event_mask = JETKVM_DECK_EVENT_ALL_MASK;

    uint8_t n = 0U;
    uint32_t mask = 0U;
    if (fam != JETKVM_DECK_FAMILY_NONE) {
        uint8_t f0 = 0U, f1 = 0U;
        family_view_range(fam, &f0, &f1);
        for (uint8_t v = f0; v <= f1 && n < JETKVM_DECK_MAX_VIEWS; ++v) {
            s_deck.order[n++] = v;
            mask |= (1UL << v);
        }
    }
    for (uint8_t b = 0U; b <= JETKVM_DECK_VIEW_DESK_CARD && n < JETKVM_DECK_MAX_VIEWS; ++b) {
        if (fam != JETKVM_DECK_FAMILY_NONE &&
            b == JETKVM_DECK_VIEW_DESK_CARD &&
            preferred_view != JETKVM_DECK_VIEW_DESK_CARD) {
            continue;
        }
        s_deck.order[n++] = b;
        mask |= (1UL << b);
    }
    s_deck.count = n;
    s_deck.enabled_mask = mask;
    s_deck.active_slot = 0U;
    for (uint8_t i = 0U; i < n; ++i) {
        if (s_deck.order[i] == preferred_view) {
            s_deck.active_slot = i;
            break;
        }
    }
    s_seeded_family = fam;
    jetkvm_deck_nvs_v2_seal(&s_deck);
    s_deck_initialized = true;
}

static void deck_ensure_init_locked(void)
{
    if (!s_deck_initialized) {
        deck_seed_default_locked(JETKVM_DECK_FAMILY_NONE, JETKVM_DECK_VIEW_OVERVIEW, false);
    }
}

void jetkvm_screen_deck_reset_memory(void)
{
    __atomic_store_n(&s_kvm_busy, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_viewer_streaming, false, __ATOMIC_RELEASE);
    deck_lock();
    s_live_family_mask = 0U;
    s_seeded_family = JETKVM_DECK_FAMILY_NONE;
    s_nvs_dirty = false;
    s_nvs_dirty_gen = 0U;
    s_nvs_fail_count = 0U;
    s_nvs_due_ms = 0U;
    s_last_nvs_save_ms = 0U;
    s_remote_view_dirty = false;
    s_transient_view = JETKVM_DECK_VIEW_INVALID;
    s_event_return_ms = 0U;
    memset(s_last_event_ms, 0, sizeof(s_last_event_ms));
    s_pending_toast_flag = false;
    s_pending_toast_msg[0] = '\0';
    s_theme_return_mode = JETKVM_DECK_UI_CLOSED;
    s_reorder_saved_count = 0U;
    s_last_manual_ms = 0U;
    s_reorder_changed = false;
    s_theme_preview_active = false;
    s_theme_preview_view = 0U;
    s_theme_preview_id = JETKVM_DECK_THEME_CLASSIC;
    s_theme_compat_count = 0U;
    s_theme_compat_idx = 0U;
#ifndef ESP_PLATFORM
    s_test_nvs_writer = NULL;
    s_test_nvs_v2_writer = NULL;
#endif
    deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
    s_ui_cursor = 0U;
    s_category_idx = 0U;
    s_toast_until_ms = 0U;
    deck_seed_default_locked(JETKVM_DECK_FAMILY_NONE, JETKVM_DECK_VIEW_OVERVIEW, false);
    deck_unlock();
    deck_ui_refresh();
}

void jetkvm_screen_deck_set_kvm_busy(bool kvm_busy)
{
    __atomic_store_n(&s_kvm_busy, kvm_busy, __ATOMIC_RELEASE);
}

void jetkvm_screen_deck_set_viewer_streaming(bool viewer_streaming)
{
    __atomic_store_n(&s_viewer_streaming, viewer_streaming, __ATOMIC_RELEASE);
}

void jetkvm_screen_deck_set_display_hw_cbs(uint16_t (*cycle_rotation_cb)(void),
                                           uint8_t (*cycle_brightness_cb)(void),
                                           uint16_t (*get_rotation_cb)(void),
                                           uint8_t (*get_brightness_cb)(void))
{
    s_cycle_rotation_cb = cycle_rotation_cb;
    s_cycle_brightness_cb = cycle_brightness_cb;
    s_get_rotation_cb = get_rotation_cb;
    s_get_brightness_cb = get_brightness_cb;
}

#ifndef ESP_PLATFORM
void jetkvm_screen_deck_set_test_nvs_writer(jetkvm_deck_test_nvs_write_fn_t fn)
{
    deck_lock();
    s_test_nvs_writer = fn;
    deck_unlock();
}

void jetkvm_screen_deck_set_test_nvs_v2_writer(jetkvm_deck_test_nvs_v2_write_fn_t fn)
{
    deck_lock();
    s_test_nvs_v2_writer = fn;
    deck_unlock();
}

bool jetkvm_screen_deck_nvs_dirty_for_test(void)
{
    deck_lock();
    bool d = s_nvs_dirty;
    deck_unlock();
    return d;
}

bool jetkvm_screen_deck_load_records_for_test(const jetkvm_screen_deck_nvs_t *v1,
                                              const jetkvm_screen_deck_nvs_v2_t *v2)
{
    bool v1_ok = v1 != NULL && jetkvm_deck_nvs_validate(v1);
    bool v2_ok = v2 != NULL && jetkvm_deck_nvs_v2_validate(v2);
    deck_lock();
    deck_seed_default_locked(JETKVM_DECK_FAMILY_NONE, JETKVM_DECK_VIEW_OVERVIEW, false);
    if (v2_ok && (!v1_ok || v2->deck_revision >= v1->deck_revision)) {
        s_deck = *v2;
        s_deck_initialized = true;
        deck_unlock();
        return true;
    }
    if (v1_ok) {
        jetkvm_deck_nvs_v1_to_v2(v1, &s_deck);
        s_deck_initialized = true;
        deck_unlock();
        return true;
    }
    deck_unlock();
    return false;
}
#endif

static void deck_finish_nvs_save_locked(uint32_t saved_gen, bool ok,
                                        uint64_t now_ms, bool factory_reset)
{
    if (ok) {
        s_nvs_fail_count = 0U;
        return;
    }
    if (factory_reset) {
        return;
    }
    s_nvs_dirty = true;
    if (s_nvs_fail_count < 4U) {
        ++s_nvs_fail_count;
    }
    uint64_t backoff = JETKVM_DECK_NVS_DEBOUNCE_MS << (s_nvs_fail_count - 1U);
    uint64_t retry_due = now_ms + backoff;
    if (s_nvs_dirty_gen == saved_gen || s_nvs_due_ms < retry_due) {
        s_nvs_due_ms = retry_due;
    }
}

#ifdef ESP_PLATFORM
static void deck_save_worker_task(void *arg)
{
    (void)arg;
    jetkvm_screen_deck_nvs_v2_t snap_v2;
    jetkvm_screen_deck_nvs_t snap_v1;
    uint32_t saved_gen = 0U;
    bool have_work = false;
    deck_lock();
    if (s_nvs_dirty && !jetkvm_factory_reset_pending()) {
        jetkvm_deck_nvs_v2_seal(&s_deck);
        snap_v2 = s_deck;
        jetkvm_deck_nvs_v2_to_v1(&snap_v2, &snap_v1);
        saved_gen = s_nvs_dirty_gen;
        s_nvs_dirty = false;
        have_work = true;
    } else {
        s_save_worker_running = false;
    }
    deck_unlock();

    if (have_work) {
        nvs_handle_t handle;
        esp_err_t err = nvs_open("jk_display", NVS_READWRITE, &handle);
        if (err == ESP_OK) {
            err = nvs_set_blob(handle, "deck_v2", &snap_v2, sizeof(snap_v2));
            if (err == ESP_OK) {
                err = nvs_set_blob(handle, "deck_v1", &snap_v1, sizeof(snap_v1));
            }
            if (err == ESP_OK) {
                err = nvs_commit(handle);
            }
            nvs_close(handle);
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "deck save failed: %s", esp_err_to_name(err));
        }
        uint64_t done_ms = deck_now_ms_default();
        bool resetting = jetkvm_factory_reset_pending();
        deck_lock();
        deck_finish_nvs_save_locked(saved_gen, err == ESP_OK, done_ms, resetting);
        s_save_worker_running = false;
        deck_unlock();
    }
    vTaskDelete(NULL);
}
#endif

static void deck_schedule_nvs_save_locked(uint64_t now_ms)
{
    s_nvs_dirty = true;
    ++s_nvs_dirty_gen;
    uint64_t base = now_ms > 0U ? now_ms : deck_now_ms_default();
    uint64_t due = base + JETKVM_DECK_NVS_DEBOUNCE_MS;
    if (s_last_nvs_save_ms > 0U &&
        due < s_last_nvs_save_ms + JETKVM_DECK_NVS_DEBOUNCE_MS) {
        due = s_last_nvs_save_ms + JETKVM_DECK_NVS_DEBOUNCE_MS;
    }
    if (s_nvs_fail_count > 0U && s_nvs_due_ms > due) {
        due = s_nvs_due_ms;
    }
    s_nvs_due_ms = due;
}

static void deck_spawn_save_worker_if_needed(uint64_t now_ms)
{
    if (__atomic_load_n(&s_kvm_busy, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&s_viewer_streaming, __ATOMIC_ACQUIRE)) {
        return;
    }
#ifdef ESP_PLATFORM
    if (jetkvm_factory_reset_pending()) {
        return;
    }
    deck_lock();
    bool spaced = s_last_nvs_save_ms == 0U ||
                  (now_ms >= s_last_nvs_save_ms &&
                   (now_ms - s_last_nvs_save_ms) >= JETKVM_DECK_NVS_DEBOUNCE_MS);
    bool should_spawn = s_nvs_dirty && !s_save_worker_running &&
                        now_ms >= s_nvs_due_ms && spaced;
    if (should_spawn) {
        s_save_worker_running = true;
        s_last_nvs_save_ms = now_ms;
    }
    deck_unlock();
    if (should_spawn) {
        if (xTaskCreate(deck_save_worker_task, "deck_save", 4096U, NULL, 2, NULL) != pdPASS) {
            deck_lock();
            s_save_worker_running = false;
            s_nvs_due_ms = now_ms + JETKVM_DECK_NVS_DEBOUNCE_MS;
            deck_unlock();
        }
    }
#else
    deck_lock();
    jetkvm_deck_test_nvs_write_fn_t writer_v1 = s_test_nvs_writer;
    jetkvm_deck_test_nvs_v2_write_fn_t writer_v2 = s_test_nvs_v2_writer;
    bool spaced = s_last_nvs_save_ms == 0U ||
                  (now_ms >= s_last_nvs_save_ms &&
                   (now_ms - s_last_nvs_save_ms) >= JETKVM_DECK_NVS_DEBOUNCE_MS);
    if ((writer_v1 == NULL && writer_v2 == NULL) || !s_nvs_dirty || now_ms < s_nvs_due_ms || !spaced) {
        deck_unlock();
        return;
    }
    jetkvm_deck_nvs_v2_seal(&s_deck);
    jetkvm_screen_deck_nvs_v2_t snap_v2 = s_deck;
    jetkvm_screen_deck_nvs_t snap_v1;
    jetkvm_deck_nvs_v2_to_v1(&snap_v2, &snap_v1);
    uint32_t saved_gen = s_nvs_dirty_gen;
    s_nvs_dirty = false;
    s_last_nvs_save_ms = now_ms;
    deck_unlock();

    int rc = 0;
    if (writer_v2 != NULL) {
        rc = writer_v2(&snap_v2);
    }
    if (rc == 0 && writer_v1 != NULL) {
        rc = writer_v1(&snap_v1);
    }

    deck_lock();
    deck_finish_nvs_save_locked(saved_gen, rc == 0, now_ms, false);
    deck_unlock();
#endif
}

void jetkvm_screen_deck_nvs_load(bool restore_settings)
{
    deck_lock();
    deck_seed_default_locked(JETKVM_DECK_FAMILY_NONE, JETKVM_DECK_VIEW_OVERVIEW, false);
#ifdef ESP_PLATFORM
    if (restore_settings) {
        nvs_handle_t handle;
        if (nvs_open("jk_display", NVS_READONLY, &handle) == ESP_OK) {
            jetkvm_screen_deck_nvs_v2_t saved_v2;
            jetkvm_screen_deck_nvs_t saved_v1;
            size_t sz_v2 = sizeof(saved_v2);
            size_t sz_v1 = sizeof(saved_v1);
            esp_err_t err_v2 = nvs_get_blob(handle, "deck_v2", &saved_v2, &sz_v2);
            esp_err_t err_v1 = nvs_get_blob(handle, "deck_v1", &saved_v1, &sz_v1);
            nvs_close(handle);

            bool v2_ok = err_v2 == ESP_OK && sz_v2 == sizeof(saved_v2) &&
                         jetkvm_deck_nvs_v2_validate(&saved_v2);
            bool v1_ok = err_v1 == ESP_OK && sz_v1 == sizeof(saved_v1) &&
                         jetkvm_deck_nvs_validate(&saved_v1);
            if (v2_ok && (!v1_ok || saved_v2.deck_revision >= saved_v1.deck_revision)) {
                s_deck = saved_v2;
                s_deck_initialized = true;
            } else if (v1_ok) {
                jetkvm_deck_nvs_v1_to_v2(&saved_v1, &s_deck);
                s_deck_initialized = true;
            } else if (err_v2 != ESP_ERR_NVS_NOT_FOUND || err_v1 != ESP_ERR_NVS_NOT_FOUND) {
                ESP_LOGW(TAG, "invalid saved deck records; using defaults");
            }
        }
    }
#else
    (void)restore_settings;
#endif
    deck_unlock();
}

static uint8_t compute_family_mask_locked(void)
{
    uint8_t fmask = 0U;
    for (uint8_t i = 0U; i < s_deck.count; ++i) {
        fmask |= family_bit(jetkvm_deck_view_family(s_deck.order[i]));
    }
    return fmask;
}

static uint8_t effective_active_view_locked(void)
{
    if (s_transient_view < JETKVM_DECK_VIEW_COUNT) {
        return s_transient_view;
    }
    return s_deck.active_slot < s_deck.count ?
               s_deck.order[s_deck.active_slot] :
               JETKVM_DECK_VIEW_OVERVIEW;
}

static void note_manual_select_locked(uint64_t now_ms)
{
    uint64_t ts = now_ms > 0U ? now_ms : deck_now_ms_default();
    s_last_manual_ms = ts > 0U ? ts : 1ULL;
    s_transient_view = JETKVM_DECK_VIEW_INVALID;
    s_event_return_ms = 0U;
}

bool jetkvm_screen_deck_manual_dwell_active(uint64_t now_ms)
{
    deck_lock();
    uint64_t last = s_last_manual_ms;
    deck_unlock();
    if (last == 0U || now_ms < last) {
        return false;
    }
    return (now_ms - last) < JETKVM_DECK_MANUAL_DWELL_MS;
}

static void fill_snapshot_locked(jetkvm_screen_deck_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    deck_ensure_init_locked();
    memset(out, 0, sizeof(*out));
    out->revision = s_deck.deck_revision;
    out->customized = s_deck.customized != 0U;
    out->auto_switch = s_deck.auto_switch_off == 0U;
    out->active_slot = s_deck.active_slot;
    out->active_view = effective_active_view_locked();
    out->default_theme = s_deck.default_theme;
    out->active_theme = resolve_theme_locked(out->active_view);
    out->count = s_deck.count;
    memcpy(out->order, s_deck.order, s_deck.count);
    memcpy(out->themes, s_deck.themes, JETKVM_DECK_MAX_VIEWS);
    memcpy(out->view_opts, s_deck.view_opts, JETKVM_DECK_MAX_VIEWS);
    out->enabled_mask = s_deck.enabled_mask;
    out->family_mask = compute_family_mask_locked();
    out->auto_cycle_sec = s_deck.auto_cycle_sec;
    out->port_bar_mode = s_deck.port_bar_mode;
    out->port_bar_style = s_deck.port_bar_style;
    out->contrast_mode = s_deck.contrast_mode;
    out->trace_scale_mode = s_deck.trace_scale_mode;
    out->trace_range_mode = s_deck.trace_range_mode;
    out->event_mask = s_deck.event_mask;
    out->preview_active = s_theme_preview_active;
    out->preview_view = s_theme_preview_view;
    out->preview_theme = s_theme_preview_id;
    if (s_last_manual_ms == 0U) {
        out->manual_age_sec = UINT32_MAX;
    } else {
        uint64_t now_ms = deck_now_ms_default();
        uint64_t diff_ms = now_ms >= s_last_manual_ms ?
                               (now_ms - s_last_manual_ms) :
                               0ULL;
        out->manual_age_sec = diff_ms / 1000ULL > (uint64_t)(UINT32_MAX - 1U) ?
                                  (UINT32_MAX - 1U) :
                                  (uint32_t)(diff_ms / 1000ULL);
    }
}

void jetkvm_screen_deck_get_snapshot(jetkvm_screen_deck_snapshot_t *out)
{
    deck_lock();
    fill_snapshot_locked(out);
    deck_unlock();
}

static int find_slot_locked(uint8_t view_id)
{
    for (uint8_t i = 0U; i < s_deck.count; ++i) {
        if (s_deck.order[i] == view_id) {
            return (int)i;
        }
    }
    return -1;
}

static jetkvm_deck_family_t preferred_live_family_locked(void)
{
    if ((s_live_family_mask & JETKVM_DECK_FAMILY_BIT_UNRAID) != 0U) {
        return JETKVM_DECK_FAMILY_UNRAID;
    }
    if ((s_live_family_mask & JETKVM_DECK_FAMILY_BIT_MAC) != 0U) {
        return JETKVM_DECK_FAMILY_MAC;
    }
    if ((s_live_family_mask & JETKVM_DECK_FAMILY_BIT_BAMBU) != 0U) {
        return JETKVM_DECK_FAMILY_BAMBU;
    }
    if ((s_live_family_mask & JETKVM_DECK_FAMILY_BIT_METICULOUS) != 0U) {
        return JETKVM_DECK_FAMILY_METICULOUS;
    }
    if ((s_live_family_mask & JETKVM_DECK_FAMILY_BIT_NETWORK) != 0U) {
        return JETKVM_DECK_FAMILY_NETWORK;
    }
    return JETKVM_DECK_FAMILY_NONE;
}

const char *jetkvm_screen_deck_apply_update(const jetkvm_screen_deck_update_t *upd,
                                            bool *conflict_out,
                                            jetkvm_screen_deck_snapshot_t *out)
{
    if (conflict_out != NULL) {
        *conflict_out = false;
    }
    if (upd == NULL) {
        return "Missing deck update";
    }
    if (upd->has_auto_cycle_sec && !valid_auto_cycle(upd->auto_cycle_sec)) {
        return "autoCycleSec must be 0, 10, 30 or 60";
    }
    if (upd->has_port_bar_mode && upd->port_bar_mode >= JETKVM_DECK_PORT_BAR_MODE_COUNT) {
        return "Invalid portBar option";
    }
    if (upd->has_port_bar_style && upd->port_bar_style >= JETKVM_DECK_PORT_STYLE_COUNT) {
        return "Invalid portBarStyle option";
    }
    if (upd->has_contrast_mode && upd->contrast_mode >= JETKVM_DECK_CONTRAST_MODE_COUNT) {
        return "Invalid contrast option";
    }
    if (upd->has_trace_scale_mode && upd->trace_scale_mode >= JETKVM_DECK_TRACE_SCALE_MODE_COUNT) {
        return "Invalid traceScale option";
    }
    if (upd->has_trace_range_mode && upd->trace_range_mode >= JETKVM_DECK_TRACE_RANGE_COUNT) {
        return "Invalid traceRange option";
    }
    if (upd->has_default_theme &&
        (upd->default_theme == JETKVM_DECK_THEME_DEFAULT ||
         upd->default_theme >= JETKVM_DECK_THEME_COUNT)) {
        return "Invalid defaultTheme option";
    }
    if (upd->has_views) {
        if (upd->count == 0U || upd->count > JETKVM_DECK_MAX_VIEWS) {
            return "views must contain between 1 and 30 unique view slugs";
        }
        uint32_t seen = 0U;
        for (uint8_t i = 0U; i < upd->count; ++i) {
            if (upd->views[i] >= JETKVM_DECK_VIEW_COUNT) {
                return "Unknown view slug in views";
            }
            uint32_t bit = 1UL << upd->views[i];
            if ((seen & bit) != 0U) {
                return "Duplicate view slug in views";
            }
            seen |= bit;
        }
    }
    if (upd->has_active_view && upd->active_view >= JETKVM_DECK_VIEW_COUNT) {
        return "Unknown activeView slug";
    }
    if (upd->theme_patch_mask != 0U) {
        for (uint8_t v = 0U; v < JETKVM_DECK_VIEW_COUNT; ++v) {
            if ((upd->theme_patch_mask & (1UL << v)) != 0U) {
                if (!jetkvm_deck_theme_compatible(v, upd->theme_patch[v])) {
                    return "Incompatible theme for view";
                }
            }
        }
    }

    deck_lock();
    deck_ensure_init_locked();
    if (upd->has_expected_revision && !upd->force &&
        upd->expected_revision != s_deck.deck_revision) {
        if (conflict_out != NULL) {
            *conflict_out = true;
        }
        fill_snapshot_locked(out);
        deck_unlock();
        return "Deck revision changed on device";
    }

    bool persist_changed = upd->reset_defaults || upd->has_views ||
                           upd->has_auto_switch || upd->has_auto_cycle_sec ||
                           upd->has_port_bar_mode || upd->has_port_bar_style ||
                           upd->has_contrast_mode || upd->has_trace_scale_mode ||
                           upd->has_trace_range_mode || upd->has_default_theme ||
                           upd->has_event_mask || upd->theme_patch_mask != 0U ||
                           upd->view_opt_patch_mask != 0U;
    if (upd->reset_defaults) {
        s_deck.auto_switch_off = 0U;
        note_manual_select_locked(0U);
        jetkvm_deck_family_t fam = preferred_live_family_locked();
        uint8_t pref = JETKVM_DECK_VIEW_OVERVIEW;
        if (fam != JETKVM_DECK_FAMILY_NONE) {
            uint8_t f0 = 0U, f1 = 0U;
            family_view_range(fam, &f0, &f1);
            pref = f0;
        }
        deck_seed_default_locked(fam, pref, true);
        s_theme_preview_active = false;
        s_deck.deck_revision++;
    } else {
        uint8_t prev_active = s_deck.order[s_deck.active_slot];
        if (upd->has_views) {
            note_manual_select_locked(0U);
            s_theme_preview_active = false;
            s_deck.count = upd->count;
            s_deck.enabled_mask = 0U;
            for (uint8_t i = 0U; i < upd->count; ++i) {
                s_deck.order[i] = upd->views[i];
                s_deck.enabled_mask |= (1UL << upd->views[i]);
            }
            int kept = find_slot_locked(prev_active);
            s_deck.active_slot = kept >= 0 ? (uint8_t)kept : 0U;
            s_deck.customized = 1U;
        }
        if (upd->has_active_view) {
            note_manual_select_locked(0U);
            s_theme_preview_active = false;
            int slot = find_slot_locked(upd->active_view);
            if (slot < 0) {
                if (s_deck.count >= JETKVM_DECK_MAX_VIEWS) {
                    deck_unlock();
                    return "Deck is full";
                }
                slot = (int)s_deck.count;
                s_deck.order[s_deck.count++] = upd->active_view;
                s_deck.enabled_mask |= (1UL << upd->active_view);
                s_deck.customized = 1U;
                persist_changed = true;
            }
            s_deck.active_slot = (uint8_t)slot;
        }
        if (upd->has_auto_switch) {
            s_deck.auto_switch_off = upd->auto_switch ? 0U : 1U;
            if (!upd->auto_switch) {
                s_transient_view = JETKVM_DECK_VIEW_INVALID;
                s_event_return_ms = 0U;
            }
            s_deck.customized = 1U;
        }
        if (upd->has_auto_cycle_sec) {
            s_deck.auto_cycle_sec = upd->auto_cycle_sec;
            s_deck.customized = 1U;
        }
        if (upd->has_port_bar_mode) {
            s_deck.port_bar_mode = upd->port_bar_mode;
            s_deck.customized = 1U;
        }
        if (upd->has_port_bar_style) {
            s_deck.port_bar_style = upd->port_bar_style;
            s_deck.customized = 1U;
        }
        if (upd->has_contrast_mode) {
            s_deck.contrast_mode = upd->contrast_mode;
            s_deck.customized = 1U;
        }
        if (upd->has_trace_scale_mode) {
            s_deck.trace_scale_mode = upd->trace_scale_mode;
            s_deck.customized = 1U;
        }
        if (upd->has_trace_range_mode) {
            s_deck.trace_range_mode = upd->trace_range_mode;
            s_deck.customized = 1U;
        }
        if (upd->has_default_theme) {
            s_deck.default_theme = upd->default_theme;
            s_deck.customized = 1U;
        }
        if (upd->has_event_mask) {
            s_deck.event_mask = upd->event_mask & JETKVM_DECK_EVENT_ALL_MASK;
            s_deck.customized = 1U;
        }
        if (upd->theme_patch_mask != 0U) {
            for (uint8_t v = 0U; v < JETKVM_DECK_VIEW_COUNT; ++v) {
                if ((upd->theme_patch_mask & (1UL << v)) != 0U) {
                    s_deck.themes[v] = upd->theme_patch[v];
                }
            }
            s_deck.customized = 1U;
        }
        if (upd->view_opt_patch_mask != 0U) {
            for (uint8_t v = 0U; v < JETKVM_DECK_VIEW_COUNT; ++v) {
                if ((upd->view_opt_patch_mask & (1UL << v)) != 0U) {
                    s_deck.view_opts[v] = upd->view_opt_patch[v];
                }
            }
            s_deck.customized = 1U;
        }
        if (persist_changed && s_deck.customized != 0U) {
            s_deck.deck_revision++;
        }
    }

    jetkvm_deck_nvs_v2_seal(&s_deck);
    s_remote_view_dirty = true;
    if (persist_changed && (upd->reset_defaults || s_deck.customized != 0U)) {
        deck_schedule_nvs_save_locked(deck_now_ms_default());
    }
    fill_snapshot_locked(out);
    deck_unlock();

    return NULL;
}

void jetkvm_screen_deck_set_view_sync_cb(void (*cb)(uint8_t active_view, bool immediate))
{
    __atomic_store_n(&s_view_sync_cb, cb, __ATOMIC_RELEASE);
}

static void notify_active_view(uint8_t view_id, bool immediate)
{
    void (*cb)(uint8_t, bool) = __atomic_load_n(&s_view_sync_cb, __ATOMIC_ACQUIRE);
    if (cb != NULL) {
        cb(view_id, immediate);
    }
}

uint8_t jetkvm_screen_deck_active_view(void)
{
    deck_lock();
    deck_ensure_init_locked();
    uint8_t v = effective_active_view_locked();
    deck_unlock();
    return v;
}

uint8_t jetkvm_screen_deck_cycle_next(void)
{
    deck_hide_toast();
    uint64_t now_ms = deck_now_ms_default();
    deck_lock();
    deck_ensure_init_locked();
    bool had_transient = (s_transient_view != JETKVM_DECK_VIEW_INVALID);
    note_manual_select_locked(now_ms);
    if (!had_transient && s_deck.count > 1U) {
        s_deck.active_slot = (uint8_t)((s_deck.active_slot + 1U) % s_deck.count);
        jetkvm_deck_nvs_v2_seal(&s_deck);
    }
    uint8_t next_v = s_deck.order[s_deck.active_slot];
    uint8_t slot_1b = (uint8_t)(s_deck.active_slot + 1U);
    uint8_t total = s_deck.count;
    deck_unlock();
    notify_active_view(next_v, true);
    if (total > 1U) {
        char nav_msg[36];
        (void)snprintf(nav_msg, sizeof(nav_msg), "%s  %u/%u",
                       jetkvm_deck_view_label(next_v),
                       (unsigned)slot_1b, (unsigned)total);
        deck_show_toast_ms(nav_msg, now_ms, JETKVM_DECK_NAV_PILL_MS);
    }
    return next_v;
}

uint8_t jetkvm_screen_deck_auto_advance(void)
{
    uint64_t now_ms = deck_now_ms_default();
    if (deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED ||
        jetkvm_screen_deck_manual_dwell_active(now_ms)) {
        return jetkvm_screen_deck_active_view();
    }
    deck_lock();
    deck_ensure_init_locked();
    if (s_transient_view != JETKVM_DECK_VIEW_INVALID) {
        uint8_t cur = s_transient_view;
        deck_unlock();
        return cur;
    }
    if (s_deck.count > 1U) {
        s_deck.active_slot = (uint8_t)((s_deck.active_slot + 1U) % s_deck.count);
        jetkvm_deck_nvs_v2_seal(&s_deck);
    }
    uint8_t next_v = s_deck.order[s_deck.active_slot];
    deck_unlock();
    notify_active_view(next_v, true);
    return next_v;
}

void jetkvm_screen_deck_select_builtin_view(uint8_t builtin_mode)
{
    if (builtin_mode > JETKVM_DECK_VIEW_DESK_CARD) {
        return;
    }
    deck_lock();
    deck_ensure_init_locked();
    s_transient_view = JETKVM_DECK_VIEW_INVALID;
    s_event_return_ms = 0U;
    int slot = find_slot_locked(builtin_mode);
    if (slot >= 0 && s_deck.active_slot != (uint8_t)slot) {
        s_deck.active_slot = (uint8_t)slot;
        jetkvm_deck_nvs_v2_seal(&s_deck);
    }
    deck_unlock();
}

void jetkvm_screen_deck_note_family_live(jetkvm_deck_family_t family)
{
    if (family == JETKVM_DECK_FAMILY_NONE) {
        return;
    }
    deck_lock();
    s_live_family_mask |= family_bit(family);
    deck_unlock();
}

bool jetkvm_screen_deck_trigger_event(uint16_t event_bit,
                                      uint8_t target_view,
                                      const char *toast_msg,
                                      uint64_t now_ms,
                                      uint64_t hold_ms)
{
    if (target_view >= JETKVM_DECK_VIEW_COUNT || event_bit == 0U) {
        return false;
    }
    if (deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED) {
        return false;
    }
    if (jetkvm_screen_deck_manual_dwell_active(now_ms)) {
        return false;
    }

    deck_lock();
    deck_ensure_init_locked();
    if (s_deck.auto_switch_off != 0U || (s_deck.event_mask & event_bit) == 0U) {
        deck_unlock();
        return false;
    }
    if (find_slot_locked(target_view) < 0) {
        deck_unlock();
        return false;
    }
    int bit_idx = -1;
    for (int i = 0; i < 8; ++i) {
        if ((event_bit & (1U << i)) != 0U) {
            bit_idx = i;
            break;
        }
    }
    if (bit_idx >= 0 && s_last_event_ms[bit_idx] > 0U &&
        now_ms >= s_last_event_ms[bit_idx] &&
        (now_ms - s_last_event_ms[bit_idx]) < DECK_EVENT_COOLDOWN_MS) {
        deck_unlock();
        return false;
    }
    if (bit_idx >= 0) {
        s_last_event_ms[bit_idx] = now_ms;
    }
    uint8_t cur_v = effective_active_view_locked();
    if (cur_v != target_view) {
        s_transient_view = target_view;
        s_event_return_ms = hold_ms > 0U ? (now_ms + hold_ms) : (now_ms + 12000ULL);
        s_remote_view_dirty = true;
    }
    if (toast_msg != NULL && toast_msg[0] != '\0') {
        (void)snprintf(s_pending_toast_msg, sizeof(s_pending_toast_msg), "%s", toast_msg);
        s_pending_toast_dur_ms = DECK_TOAST_DURATION_MS;
        s_pending_toast_flag = true;
    }
    deck_unlock();
    return true;
}

bool jetkvm_screen_deck_on_remote_native(uint8_t native_layout,
                                         bool activate,
                                         bool force_activate,
                                         bool auto_switch)
{
    uint8_t view_id = jetkvm_deck_view_from_native_layout(native_layout);
    if (view_id == JETKVM_DECK_VIEW_INVALID) {
        return false;
    }
    jetkvm_deck_family_t fam = jetkvm_deck_view_family(view_id);
    bool switched = false;

    deck_lock();
    deck_ensure_init_locked();
    s_live_family_mask |= family_bit(fam);

    if (deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED) {
        deck_unlock();
        return false;
    }
    uint64_t now_ms = deck_now_ms_default();
    bool dwell = s_last_manual_ms > 0U && now_ms >= s_last_manual_ms &&
                 (now_ms - s_last_manual_ms) < JETKVM_DECK_MANUAL_DWELL_MS;

    if (activate && auto_switch) {
        if (s_deck.auto_switch_off == 0U && !dwell) {
            uint8_t prev_eff = effective_active_view_locked();
            if (s_deck.customized == 0U &&
                s_seeded_family == JETKVM_DECK_FAMILY_NONE) {
                s_transient_view = JETKVM_DECK_VIEW_INVALID;
                deck_seed_default_locked(fam, view_id, true);
                s_remote_view_dirty = true;
                switched = true;
            } else {
                int slot = find_slot_locked(view_id);
                if (slot >= 0) {
                    s_transient_view = JETKVM_DECK_VIEW_INVALID;
                    if (prev_eff != view_id ||
                        s_deck.active_slot != (uint8_t)slot) {
                        s_deck.active_slot = (uint8_t)slot;
                        jetkvm_deck_nvs_v2_seal(&s_deck);
                        s_remote_view_dirty = true;
                        switched = (prev_eff != view_id);
                    }
                } else if (s_transient_view != view_id) {
                    s_transient_view = view_id;
                    s_remote_view_dirty = true;
                    switched = true;
                }
            }
        }
        deck_unlock();
        return switched;
    }

    if (s_deck.customized == 0U) {
        if (!activate && s_seeded_family == JETKVM_DECK_FAMILY_NONE) {
            uint8_t prev = s_deck.order[s_deck.active_slot];
            deck_seed_default_locked(fam, prev, true);
        } else if (s_seeded_family == JETKVM_DECK_FAMILY_NONE ||
                   (activate && fam != s_seeded_family)) {
            s_transient_view = JETKVM_DECK_VIEW_INVALID;
            deck_seed_default_locked(fam, view_id, true);
            s_remote_view_dirty = true;
            switched = true;
        } else if (activate) {
            s_transient_view = JETKVM_DECK_VIEW_INVALID;
            int slot = find_slot_locked(view_id);
            if (slot >= 0 && s_deck.active_slot != (uint8_t)slot) {
                s_deck.active_slot = (uint8_t)slot;
                jetkvm_deck_nvs_v2_seal(&s_deck);
                s_remote_view_dirty = true;
                switched = true;
            }
        }
    } else if (activate && force_activate) {
        int slot = find_slot_locked(view_id);
        if (slot >= 0) {
            uint8_t prev_eff = effective_active_view_locked();
            s_transient_view = JETKVM_DECK_VIEW_INVALID;
            if (prev_eff != view_id || s_deck.active_slot != (uint8_t)slot) {
                s_deck.active_slot = (uint8_t)slot;
                jetkvm_deck_nvs_v2_seal(&s_deck);
                s_remote_view_dirty = true;
                switched = (prev_eff != view_id);
            }
        }
    }
    deck_unlock();

    return switched;
}

bool jetkvm_screen_deck_on_remote_desk_card(bool activate,
                                            bool force_activate,
                                            bool auto_switch)
{
    bool switched = false;
    deck_lock();
    deck_ensure_init_locked();
    if (deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED) {
        deck_unlock();
        return false;
    }
    uint64_t now_ms = deck_now_ms_default();
    bool dwell = s_last_manual_ms > 0U && now_ms >= s_last_manual_ms &&
                 (now_ms - s_last_manual_ms) < JETKVM_DECK_MANUAL_DWELL_MS;
    if (activate && auto_switch) {
        if (s_deck.auto_switch_off == 0U && !dwell) {
            uint8_t prev_eff = effective_active_view_locked();
            int slot = find_slot_locked(JETKVM_DECK_VIEW_DESK_CARD);
            if (slot >= 0) {
                s_transient_view = JETKVM_DECK_VIEW_INVALID;
                if (prev_eff != JETKVM_DECK_VIEW_DESK_CARD ||
                    s_deck.active_slot != (uint8_t)slot) {
                    s_deck.active_slot = (uint8_t)slot;
                    jetkvm_deck_nvs_v2_seal(&s_deck);
                    s_remote_view_dirty = true;
                    switched = (prev_eff != JETKVM_DECK_VIEW_DESK_CARD);
                }
            } else if (s_transient_view != JETKVM_DECK_VIEW_DESK_CARD) {
                s_transient_view = JETKVM_DECK_VIEW_DESK_CARD;
                s_remote_view_dirty = true;
                switched = true;
            }
        }
        deck_unlock();
        return switched;
    }
    if (activate && s_deck.customized == 0U) {
        s_transient_view = JETKVM_DECK_VIEW_INVALID;
        int slot = find_slot_locked(JETKVM_DECK_VIEW_DESK_CARD);
        if (slot < 0 && s_deck.count < JETKVM_DECK_MAX_VIEWS) {
            slot = (int)s_deck.count;
            s_deck.order[s_deck.count++] = JETKVM_DECK_VIEW_DESK_CARD;
            s_deck.enabled_mask |= (1UL << JETKVM_DECK_VIEW_DESK_CARD);
        }
        if (slot >= 0 && s_deck.active_slot != (uint8_t)slot) {
            s_deck.active_slot = (uint8_t)slot;
            jetkvm_deck_nvs_v2_seal(&s_deck);
            s_remote_view_dirty = true;
            switched = true;
        }
    } else if (activate && force_activate) {
        int slot = find_slot_locked(JETKVM_DECK_VIEW_DESK_CARD);
        if (slot >= 0) {
            uint8_t prev_eff = effective_active_view_locked();
            s_transient_view = JETKVM_DECK_VIEW_INVALID;
            if (prev_eff != JETKVM_DECK_VIEW_DESK_CARD ||
                s_deck.active_slot != (uint8_t)slot) {
                s_deck.active_slot = (uint8_t)slot;
                jetkvm_deck_nvs_v2_seal(&s_deck);
                s_remote_view_dirty = true;
                switched = (prev_eff != JETKVM_DECK_VIEW_DESK_CARD);
            }
        }
    }
    deck_unlock();
    return switched;
}

static jetkvm_deck_family_t category_to_family(uint8_t cat_idx)
{
    static const jetkvm_deck_family_t map[6] = {
        JETKVM_DECK_FAMILY_NONE,
        JETKVM_DECK_FAMILY_MAC,
        JETKVM_DECK_FAMILY_BAMBU,
        JETKVM_DECK_FAMILY_UNRAID,
        JETKVM_DECK_FAMILY_NETWORK,
        JETKVM_DECK_FAMILY_METICULOUS,
    };
    return cat_idx < 6U ? map[cat_idx] : JETKVM_DECK_FAMILY_NONE;
}

static uint8_t category_view_count(uint8_t cat_idx)
{
    uint8_t f0 = 0U, f1 = 0U;
    family_view_range(category_to_family(cat_idx), &f0, &f1);
    return (uint8_t)(f1 - f0 + 1U);
}

static uint8_t category_view_at(uint8_t cat_idx, uint8_t idx)
{
    uint8_t f0 = 0U, f1 = 0U;
    family_view_range(category_to_family(cat_idx), &f0, &f1);
    uint8_t v = (uint8_t)(f0 + idx);
    return v <= f1 ? v : f0;
}

jetkvm_deck_ui_mode_t jetkvm_screen_deck_ui_mode(void)
{
    return deck_ui_mode_load();
}

bool jetkvm_screen_deck_ui_open(void)
{
    return deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED;
}

bool jetkvm_screen_deck_overlay_visible(void)
{
    return deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED ||
           __atomic_load_n(&s_toast_until_ms, __ATOMIC_ACQUIRE) > 0U;
}

uint8_t jetkvm_screen_deck_ui_cursor(void)
{
    return s_ui_cursor;
}

static void finish_reorder_transaction_locked(uint64_t now_ms)
{
    if (s_reorder_changed) {
        s_deck.customized = 1U;
        s_deck.deck_revision++;
        jetkvm_deck_nvs_v2_seal(&s_deck);
        deck_schedule_nvs_save_locked(now_ms);
        s_reorder_changed = false;
    }
}

void jetkvm_screen_deck_close(void)
{
    bool cancel_preview = false;
    uint8_t active_v = 0U;
    deck_lock();
    if (s_theme_preview_active) {
        s_theme_preview_active = false;
        cancel_preview = true;
    }
    if (deck_ui_mode_load() == JETKVM_DECK_UI_REORDER && s_reorder_changed &&
        s_reorder_saved_count > 0U && s_reorder_saved_count <= JETKVM_DECK_MAX_VIEWS) {
        memcpy(s_deck.order, s_reorder_saved_order, s_reorder_saved_count);
        s_deck.count = s_reorder_saved_count;
        s_deck.active_slot = s_reorder_saved_slot;
        jetkvm_deck_nvs_v2_seal(&s_deck);
        s_reorder_changed = false;
    }
    active_v = effective_active_view_locked();
    deck_unlock();

    deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
    s_ui_cursor = 0U;
    s_theme_return_mode = JETKVM_DECK_UI_CLOSED;
    deck_hide_toast();
    if (cancel_preview) {
        notify_active_view(active_v, true);
    }
    deck_ui_refresh();
}

static uint8_t next_auto_cycle_value(uint8_t cur)
{
    if (cur == 0U) return 10U;
    if (cur == 10U) return 30U;
    if (cur == 30U) return 60U;
    return 0U;
}

static void enter_theme_picker(uint64_t now_ms, jetkvm_deck_ui_mode_t return_mode)
{
    uint8_t active_v = 0U;
    uint8_t cur_theme = JETKVM_DECK_THEME_CLASSIC;
    deck_lock();
    deck_ensure_init_locked();
    active_v = effective_active_view_locked();
    cur_theme = resolve_theme_locked(active_v);
    s_theme_compat_count = jetkvm_deck_compatible_themes(
        active_v, s_theme_compat_list, JETKVM_DECK_THEME_COUNT);
    s_theme_compat_idx = 0U;
    for (uint8_t i = 0U; i < s_theme_compat_count; ++i) {
        if (s_theme_compat_list[i] == cur_theme) {
            s_theme_compat_idx = i;
            break;
        }
    }
    s_theme_preview_active = true;
    s_theme_preview_view = active_v;
    s_theme_preview_id = s_theme_compat_count > 0U
                             ? s_theme_compat_list[s_theme_compat_idx]
                             : cur_theme;
    s_theme_return_mode = return_mode;
    deck_unlock();

    s_ui_last_input_ms = now_ms;
    deck_ui_mode_store(JETKVM_DECK_UI_THEME);
    s_ui_cursor = s_theme_compat_idx;
    notify_active_view(active_v, true);
    deck_ui_refresh();
}

bool jetkvm_screen_deck_hold_bottom(uint64_t now_ms)
{
    s_ui_last_input_ms = now_ms;
    deck_hide_toast();
    jetkvm_deck_ui_mode_t mode = deck_ui_mode_load();
    if (mode == JETKVM_DECK_UI_CLOSED) {
        bool had_transient = false;
        uint8_t synced_v = JETKVM_DECK_VIEW_OVERVIEW;
        deck_lock();
        deck_ensure_init_locked();
        had_transient = s_transient_view < JETKVM_DECK_VIEW_COUNT;
        note_manual_select_locked(now_ms);
        synced_v = effective_active_view_locked();
        deck_unlock();
        if (had_transient) {
            notify_active_view(synced_v, true);
        }
        deck_ui_mode_store(JETKVM_DECK_UI_QUICK);
        s_ui_cursor = 0U;
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_QUICK) {
        if (s_ui_cursor == 0U) {
            enter_theme_picker(now_ms, JETKVM_DECK_UI_CLOSED);
            return true;
        }
        if (s_ui_cursor == 1U) {
            uint8_t cnt = 0U;
            deck_lock();
            deck_ensure_init_locked();
            cnt = s_deck.count;
            memcpy(s_reorder_saved_order, s_deck.order, cnt);
            s_reorder_saved_count = cnt;
            s_reorder_saved_slot = s_deck.active_slot;
            s_reorder_changed = false;
            deck_unlock();
            if (cnt < 2U) {
                deck_show_toast("Need 2+ views to move", now_ms);
                deck_ui_refresh();
                return true;
            }
            deck_ui_mode_store(JETKVM_DECK_UI_REORDER);
            deck_ui_refresh();
            return true;
        }
        if (s_ui_cursor == 2U) {
            uint8_t new_active = 0U;
            uint8_t left_count = 0U;
            bool hid = false;
            deck_lock();
            deck_ensure_init_locked();
            if (s_deck.count > 1U) {
                uint8_t removed = s_deck.order[s_deck.active_slot];
                s_deck.enabled_mask &= ~(1UL << removed);
                for (uint8_t i = s_deck.active_slot; i + 1U < s_deck.count; ++i) {
                    s_deck.order[i] = s_deck.order[i + 1U];
                }
                s_deck.count--;
                if (s_deck.active_slot >= s_deck.count) {
                    s_deck.active_slot = 0U;
                }
                s_deck.customized = 1U;
                s_deck.deck_revision++;
                jetkvm_deck_nvs_v2_seal(&s_deck);
                deck_schedule_nvs_save_locked(now_ms);
                new_active = s_deck.order[s_deck.active_slot];
                left_count = s_deck.count;
                hid = true;
            }
            deck_unlock();
            if (!hid) {
                deck_show_toast("Keep at least 1 view", now_ms);
                deck_ui_refresh();
                return true;
            }
            deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
            s_ui_cursor = 0U;
            notify_active_view(new_active, true);
            (void)left_count;
            deck_show_toast("Hidden (restore in All)", now_ms);
            deck_ui_refresh();
            return true;
        }
        if (s_ui_cursor == 3U) {
            deck_ui_mode_store(JETKVM_DECK_UI_ALL_VIEWS);
            s_ui_cursor = 0U;
            deck_ui_refresh();
            return true;
        }
        deck_ui_mode_store(JETKVM_DECK_UI_OPTIONS);
        s_ui_cursor = 0U;
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_THEME) {
        uint8_t applied_theme = s_theme_preview_id;
        uint8_t target_v = s_theme_preview_view;
        deck_lock();
        deck_ensure_init_locked();
        if (target_v < JETKVM_DECK_VIEW_COUNT &&
            jetkvm_deck_theme_compatible(target_v, applied_theme)) {
            uint8_t inherited = (jetkvm_deck_view_family(target_v) == JETKVM_DECK_FAMILY_METICULOUS)
                                    ? ((s_deck.default_theme >= JETKVM_DECK_THEME_SWIFTUI &&
                                        s_deck.default_theme <= JETKVM_DECK_THEME_PIXEL_GROVE)
                                           ? s_deck.default_theme
                                           : JETKVM_DECK_THEME_METICULOUS)
                                    : ((s_deck.default_theme >= JETKVM_DECK_THEME_CLASSIC &&
                                        s_deck.default_theme <= JETKVM_DECK_THEME_PIXEL_GROVE)
                                           ? s_deck.default_theme
                                           : JETKVM_DECK_THEME_CLASSIC);
            if (!(s_deck.themes[target_v] == JETKVM_DECK_THEME_DEFAULT && applied_theme == inherited)) {
                s_deck.themes[target_v] = (applied_theme == inherited) ? JETKVM_DECK_THEME_DEFAULT : applied_theme;
                s_deck.customized = 1U;
                s_deck.deck_revision++;
                jetkvm_deck_nvs_v2_seal(&s_deck);
                deck_schedule_nvs_save_locked(now_ms);
            }
        }
        s_theme_preview_active = false;
        deck_unlock();
        deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
        s_ui_cursor = 0U;
        s_theme_return_mode = JETKVM_DECK_UI_CLOSED;
        notify_active_view(target_v, true);
        char msg[32];
        (void)snprintf(msg, sizeof(msg), "Theme: %s", jetkvm_deck_theme_label(applied_theme));
        deck_show_toast(msg, now_ms);
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_REORDER) {
        uint8_t slot = 0U, cnt = 1U;
        deck_lock();
        finish_reorder_transaction_locked(now_ms);
        slot = s_deck.active_slot;
        cnt = s_deck.count;
        deck_unlock();
        deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
        s_ui_cursor = 0U;
        char msg[32];
        (void)snprintf(msg, sizeof(msg), "Saved slot %u/%u", (unsigned)(slot + 1U), (unsigned)cnt);
        deck_show_toast(msg, now_ms);
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_OPTIONS) {
        if (s_ui_cursor == 1U) {
            enter_theme_picker(now_ms, JETKVM_DECK_UI_OPTIONS);
            return true;
        }
        if (s_ui_cursor == 12U) {
            if (s_cycle_rotation_cb != NULL) {
                uint16_t deg = s_cycle_rotation_cb();
                char msg[28];
                (void)snprintf(msg, sizeof(msg), "Rotation: %u deg", (unsigned)deg);
                deck_show_toast(msg, now_ms);
            } else {
                deck_show_toast("Use system menu", now_ms);
            }
            deck_ui_refresh();
            return true;
        }
        if (s_ui_cursor == 13U) {
            if (s_cycle_brightness_cb != NULL) {
                uint8_t br = s_cycle_brightness_cb();
                char msg[28];
                (void)snprintf(msg, sizeof(msg), "Brightness: %u%%", (unsigned)br);
                deck_show_toast(msg, now_ms);
            } else {
                deck_show_toast("Use system menu", now_ms);
            }
            deck_ui_refresh();
            return true;
        }

        uint8_t cur_v = 0U;
        bool changed = true;
        deck_lock();
        deck_ensure_init_locked();
        cur_v = effective_active_view_locked();
        if (s_ui_cursor == 0U) {
            jetkvm_deck_family_t fam = jetkvm_deck_view_family(cur_v);
            uint8_t f0 = 0U, f1 = 0U;
            family_view_range(fam, &f0, &f1);
            if (fam != JETKVM_DECK_FAMILY_NONE && f1 > f0) {
                uint8_t next_v = (cur_v < f1) ? (uint8_t)(cur_v + 1U) : f0;
                int slot = find_slot_locked(next_v);
                if (slot >= 0) {
                    s_deck.active_slot = (uint8_t)slot;
                } else {
                    s_deck.enabled_mask &= ~(1UL << cur_v);
                    s_deck.order[s_deck.active_slot] = next_v;
                    s_deck.enabled_mask |= (1UL << next_v);
                }
                cur_v = next_v;
            } else {
                changed = false;
            }
        } else if (s_ui_cursor == 2U) {
            uint8_t opts = s_deck.view_opts[cur_v];
            uint8_t pri = (uint8_t)(((opts & JETKVM_DECK_VIEW_OPT_PRIMARY_MASK) + 1U) % 3U);
            s_deck.view_opts[cur_v] = (uint8_t)((opts & ~JETKVM_DECK_VIEW_OPT_PRIMARY_MASK) | pri);
        } else if (s_ui_cursor == 3U) {
            s_deck.view_opts[cur_v] ^= JETKVM_DECK_VIEW_OPT_COMPACT_BIT;
        } else if (s_ui_cursor == 4U) {
            s_deck.port_bar_style = (uint8_t)((s_deck.port_bar_style + 1U) % JETKVM_DECK_PORT_STYLE_COUNT);
        } else if (s_ui_cursor == 5U) {
            s_deck.port_bar_mode = (uint8_t)((s_deck.port_bar_mode + 1U) % JETKVM_DECK_PORT_BAR_MODE_COUNT);
        } else if (s_ui_cursor == 6U) {
            s_deck.auto_cycle_sec = next_auto_cycle_value(s_deck.auto_cycle_sec);
        } else if (s_ui_cursor == 7U) {
            s_deck.trace_range_mode = (uint8_t)((s_deck.trace_range_mode + 1U) % JETKVM_DECK_TRACE_RANGE_COUNT);
        } else if (s_ui_cursor == 8U) {
            s_deck.trace_scale_mode = (uint8_t)((s_deck.trace_scale_mode + 1U) % JETKVM_DECK_TRACE_SCALE_MODE_COUNT);
        } else if (s_ui_cursor == 9U) {
            s_deck.contrast_mode = (uint8_t)((s_deck.contrast_mode + 1U) % JETKVM_DECK_CONTRAST_MODE_COUNT);
        } else if (s_ui_cursor == 10U) {
            s_deck.auto_switch_off = s_deck.auto_switch_off == 0U ? 1U : 0U;
            if (s_deck.auto_switch_off != 0U) {
                s_transient_view = JETKVM_DECK_VIEW_INVALID;
                s_event_return_ms = 0U;
            }
        } else if (s_ui_cursor == 11U) {
            uint8_t dt = s_deck.default_theme;
            dt = (dt >= JETKVM_DECK_THEME_PIXEL_GROVE || dt < JETKVM_DECK_THEME_CLASSIC)
                     ? JETKVM_DECK_THEME_CLASSIC
                     : (uint8_t)(dt + 1U);
            s_deck.default_theme = dt;
        }
        if (changed) {
            s_deck.customized = 1U;
            s_deck.deck_revision++;
            jetkvm_deck_nvs_v2_seal(&s_deck);
            deck_schedule_nvs_save_locked(now_ms);
        }
        cur_v = effective_active_view_locked();
        deck_unlock();
        if (changed) {
            notify_active_view(cur_v, true);
        }
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_ALL_VIEWS) {
        if (s_ui_cursor >= 6U) {
            deck_ui_mode_store(JETKVM_DECK_UI_CONFIRM_RESET);
            s_ui_cursor = 0U;
            deck_ui_refresh();
            return true;
        }
        s_category_idx = s_ui_cursor;
        deck_ui_mode_store(JETKVM_DECK_UI_CATEGORY_VIEWS);
        s_ui_cursor = 0U;
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_CONFIRM_RESET) {
        if (s_ui_cursor == 0U) {
            deck_ui_mode_store(JETKVM_DECK_UI_ALL_VIEWS);
            s_ui_cursor = 6U;
            deck_ui_refresh();
            return true;
        }
        uint8_t new_active = 0U;
        deck_lock();
        s_deck.auto_switch_off = 0U;
        note_manual_select_locked(now_ms);
        jetkvm_deck_family_t fam = preferred_live_family_locked();
        uint8_t pref = JETKVM_DECK_VIEW_OVERVIEW;
        if (fam != JETKVM_DECK_FAMILY_NONE) {
            uint8_t f0 = 0U, f1 = 0U;
            family_view_range(fam, &f0, &f1);
            pref = f0;
        }
        deck_seed_default_locked(fam, pref, true);
        s_deck.deck_revision++;
        jetkvm_deck_nvs_v2_seal(&s_deck);
        deck_schedule_nvs_save_locked(now_ms);
        new_active = s_deck.order[s_deck.active_slot];
        deck_unlock();
        deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
        s_ui_cursor = 0U;
        notify_active_view(new_active, true);
        deck_show_toast("Default deck restored", now_ms);
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_CATEGORY_VIEWS) {
        uint8_t cat_n = category_view_count(s_category_idx);
        uint8_t target = category_view_at(s_category_idx, (uint8_t)(s_ui_cursor % cat_n));
        bool refused_last = false;
        bool active_changed = false;
        uint8_t new_active = 0U;
        deck_lock();
        deck_ensure_init_locked();
        uint8_t prev_active = s_deck.order[s_deck.active_slot];
        int slot = find_slot_locked(target);
        if (slot >= 0) {
            if (s_deck.count <= 1U) {
                refused_last = true;
            } else {
                s_deck.enabled_mask &= ~(1UL << target);
                for (uint8_t i = (uint8_t)slot; i + 1U < s_deck.count; ++i) {
                    s_deck.order[i] = s_deck.order[i + 1U];
                }
                s_deck.count--;
                int kept = find_slot_locked(prev_active);
                if (kept >= 0) {
                    s_deck.active_slot = (uint8_t)kept;
                } else {
                    if (s_deck.active_slot >= s_deck.count) {
                        s_deck.active_slot = 0U;
                    }
                    active_changed = true;
                }
                s_deck.customized = 1U;
                s_deck.deck_revision++;
                jetkvm_deck_nvs_v2_seal(&s_deck);
                deck_schedule_nvs_save_locked(now_ms);
            }
        } else if (s_deck.count < JETKVM_DECK_MAX_VIEWS) {
            s_deck.order[s_deck.count++] = target;
            s_deck.enabled_mask |= (1UL << target);
            s_deck.customized = 1U;
            s_deck.deck_revision++;
            jetkvm_deck_nvs_v2_seal(&s_deck);
            deck_schedule_nvs_save_locked(now_ms);
        }
        new_active = s_deck.order[s_deck.active_slot];
        deck_unlock();

        if (refused_last) {
            deck_show_toast("Keep at least 1 view", now_ms);
        } else if (active_changed) {
            notify_active_view(new_active, true);
        }
        deck_ui_refresh();
        return true;
    }

    return false;
}

bool jetkvm_screen_deck_tap_bottom(uint64_t now_ms)
{
    jetkvm_deck_ui_mode_t mode = deck_ui_mode_load();
    if (mode == JETKVM_DECK_UI_CLOSED) {
        return false;
    }
    s_ui_last_input_ms = now_ms;
    deck_hide_toast();
    if (mode == JETKVM_DECK_UI_QUICK) {
        s_ui_cursor = (uint8_t)((s_ui_cursor + 1U) % DECK_QUICK_TOTAL);
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_THEME) {
        if (s_theme_compat_count > 1U) {
            s_theme_compat_idx = (uint8_t)((s_theme_compat_idx + 1U) % s_theme_compat_count);
            s_theme_preview_id = s_theme_compat_list[s_theme_compat_idx];
            s_ui_cursor = s_theme_compat_idx;
            notify_active_view(s_theme_preview_view, true);
        }
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_OPTIONS) {
        s_ui_cursor = (uint8_t)((s_ui_cursor + 1U) % DECK_OPTIONS_TOTAL);
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_ALL_VIEWS) {
        s_ui_cursor = (uint8_t)((s_ui_cursor + 1U) % DECK_CATEGORIES_TOTAL);
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_CATEGORY_VIEWS) {
        uint8_t cat_n = category_view_count(s_category_idx);
        s_ui_cursor = (uint8_t)((s_ui_cursor + 1U) % cat_n);
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_CONFIRM_RESET) {
        s_ui_cursor = (uint8_t)((s_ui_cursor + 1U) % 2U);
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_REORDER) {
        deck_lock();
        deck_ensure_init_locked();
        if (s_deck.count > 1U) {
            uint8_t cur = s_deck.active_slot;
            uint8_t nxt = (uint8_t)((cur + 1U) % s_deck.count);
            uint8_t moving = s_deck.order[cur];
            if (nxt == 0U) {
                for (uint8_t i = cur; i > 0U; --i) {
                    s_deck.order[i] = s_deck.order[i - 1U];
                }
                s_deck.order[0] = moving;
            } else {
                s_deck.order[cur] = s_deck.order[nxt];
                s_deck.order[nxt] = moving;
            }
            s_deck.active_slot = nxt;
            s_reorder_changed = true;
        }
        deck_unlock();
        deck_ui_refresh();
        return true;
    }
    return false;
}

bool jetkvm_screen_deck_tap_top(uint64_t now_ms)
{
    jetkvm_deck_ui_mode_t mode = deck_ui_mode_load();
    if (mode == JETKVM_DECK_UI_CLOSED) {
        return false;
    }
    s_ui_last_input_ms = now_ms;
    deck_hide_toast();
    if (mode == JETKVM_DECK_UI_THEME) {
        uint8_t v = s_theme_preview_view;
        jetkvm_deck_ui_mode_t ret = s_theme_return_mode;
        deck_lock();
        s_theme_preview_active = false;
        deck_unlock();
        s_theme_return_mode = JETKVM_DECK_UI_CLOSED;
        if (ret == JETKVM_DECK_UI_OPTIONS) {
            deck_ui_mode_store(JETKVM_DECK_UI_OPTIONS);
            s_ui_cursor = 1U;
        } else {
            deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
            s_ui_cursor = 0U;
        }
        notify_active_view(v, true);
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_OPTIONS) {
        deck_ui_mode_store(JETKVM_DECK_UI_QUICK);
        s_ui_cursor = 4U;
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_ALL_VIEWS) {
        deck_ui_mode_store(JETKVM_DECK_UI_QUICK);
        s_ui_cursor = 3U;
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_CATEGORY_VIEWS) {
        deck_ui_mode_store(JETKVM_DECK_UI_ALL_VIEWS);
        s_ui_cursor = s_category_idx;
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_CONFIRM_RESET) {
        deck_ui_mode_store(JETKVM_DECK_UI_ALL_VIEWS);
        s_ui_cursor = 6U;
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_REORDER) {
        uint8_t slot = 0U, cnt = 1U;
        deck_lock();
        finish_reorder_transaction_locked(now_ms);
        slot = s_deck.active_slot;
        cnt = s_deck.count;
        deck_unlock();
        deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
        s_ui_cursor = 0U;
        char msg[32];
        (void)snprintf(msg, sizeof(msg), "Saved slot %u/%u", (unsigned)(slot + 1U), (unsigned)cnt);
        deck_show_toast(msg, now_ms);
        deck_ui_refresh();
        return true;
    }
    jetkvm_screen_deck_close();
    return true;
}

void jetkvm_screen_deck_tick(uint64_t now_ms)
{
    bool remote_dirty = false;
    uint8_t active_v = 0U;
    bool has_pending_toast = false;
    char pending_toast[36];
    uint64_t pending_dur = DECK_TOAST_DURATION_MS;
    deck_lock();
    if (s_event_return_ms > 0U && now_ms >= s_event_return_ms) {
        s_event_return_ms = 0U;
        if (s_transient_view != JETKVM_DECK_VIEW_INVALID) {
            s_transient_view = JETKVM_DECK_VIEW_INVALID;
            s_remote_view_dirty = true;
        }
    }
    if (s_remote_view_dirty) {
        s_remote_view_dirty = false;
        remote_dirty = true;
        active_v = effective_active_view_locked();
    }
    if (s_pending_toast_flag) {
        s_pending_toast_flag = false;
        has_pending_toast = true;
        memcpy(pending_toast, s_pending_toast_msg, sizeof(pending_toast));
        pending_dur = s_pending_toast_dur_ms;
    }
    deck_unlock();

    bool busy = __atomic_load_n(&s_kvm_busy, __ATOMIC_ACQUIRE);
    if (remote_dirty) {
        notify_active_view(active_v, !busy);
        if (deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED) {
            deck_ui_refresh();
        }
    }
    if (has_pending_toast && !busy && !__atomic_load_n(&s_viewer_streaming, __ATOMIC_ACQUIRE)) {
        deck_show_toast_ms(pending_toast, now_ms, pending_dur);
    }

    if (deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED && s_ui_last_input_ms > 0U &&
        now_ms > s_ui_last_input_ms &&
        (now_ms - s_ui_last_input_ms) >= JETKVM_DECK_IDLE_CLOSE_MS) {
        jetkvm_screen_deck_close();
    }

    uint64_t toast_until = __atomic_load_n(&s_toast_until_ms, __ATOMIC_ACQUIRE);
    if (toast_until > 0U && now_ms >= toast_until) {
        __atomic_store_n(&s_toast_until_ms, 0U, __ATOMIC_RELEASE);
#ifndef JETKVM_DECK_NO_LVGL
        if (s_toast_box != NULL) {
            lv_obj_add_flag(s_toast_box, LV_OBJ_FLAG_HIDDEN);
        }
#endif
    }

    deck_spawn_save_worker_if_needed(now_ms);
}

void jetkvm_screen_deck_set_rotation(uint16_t degrees)
{
    if (degrees == s_rotation_deg) {
        return;
    }
    s_rotation_deg = degrees;
    deck_ui_refresh();
}

#ifdef JETKVM_DECK_NO_LVGL

void jetkvm_screen_deck_ui_init(void) {}
static void deck_ui_refresh(void) {}
static void deck_hide_toast(void) { __atomic_store_n(&s_toast_until_ms, 0U, __ATOMIC_RELEASE); }
static void deck_show_toast_ms(const char *msg, uint64_t now_ms, uint64_t duration_ms)
{
    (void)msg;
    __atomic_store_n(&s_toast_until_ms, now_ms + duration_ms, __ATOMIC_RELEASE);
}
static void deck_show_toast(const char *msg, uint64_t now_ms)
{
    deck_show_toast_ms(msg, now_ms, DECK_TOAST_DURATION_MS);
}

#else

static jetkvm_screen_rect_t deck_safe_rect(uint16_t degrees)
{
    jetkvm_screen_edge_t edge = jetkvm_screen_pillar_edge(degrees);
    int x = edge == JETKVM_SCREEN_EDGE_LEFT ? DECK_STRIP_CLEAR : DECK_EDGE_PAD;
    int y = edge == JETKVM_SCREEN_EDGE_TOP ? DECK_STRIP_CLEAR : DECK_EDGE_PAD;
    int r = edge == JETKVM_SCREEN_EDGE_RIGHT ? DECK_STRIP_CLEAR : DECK_EDGE_PAD;
    int b = edge == JETKVM_SCREEN_EDGE_BOTTOM ? DECK_STRIP_CLEAR : DECK_EDGE_PAD;
    return (jetkvm_screen_rect_t){
        .x = x,
        .y = y,
        .w = 240 - x - r,
        .h = 240 - y - b,
    };
}

static lv_obj_t *make_clean_box(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

void jetkvm_screen_deck_ui_init(void)
{
    if (s_modal_card != NULL) {
        return;
    }
    lv_obj_t *top = lv_layer_top();

    s_modal_card = make_clean_box(top);
    lv_obj_set_style_bg_color(s_modal_card, lv_color_hex(0x0b1220), 0);
    lv_obj_set_style_bg_opa(s_modal_card, 245, 0);
    lv_obj_set_style_border_width(s_modal_card, 2, 0);
    lv_obj_set_style_border_color(s_modal_card, lv_color_hex(0x334155), 0);
    lv_obj_set_style_radius(s_modal_card, 12, 0);
    lv_obj_set_style_pad_left(s_modal_card, 8, 0);
    lv_obj_set_style_pad_right(s_modal_card, 8, 0);
    lv_obj_set_style_pad_top(s_modal_card, 6, 0);
    lv_obj_set_style_pad_bottom(s_modal_card, 6, 0);
    lv_obj_set_style_pad_row(s_modal_card, 3, 0);
    lv_obj_set_flex_flow(s_modal_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_modal_card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_add_flag(s_modal_card, LV_OBJ_FLAG_HIDDEN);

    s_hdr_row = make_clean_box(s_modal_card);
    lv_obj_set_size(s_hdr_row, LV_PCT(100), 18);
    lv_obj_set_flex_flow(s_hdr_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_hdr_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_hdr_row, 6, 0);

    s_hdr_title = lv_label_create(s_hdr_row);
    lv_obj_set_flex_grow(s_hdr_title, 1);
    lv_obj_set_size(s_hdr_title, 0, 20);
    lv_label_set_long_mode(s_hdr_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_hdr_title, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_hdr_title, lv_color_hex(0x38bdf8), 0);
    lv_label_set_text(s_hdr_title, "Deck");

    s_hdr_badge = lv_label_create(s_hdr_row);
    lv_obj_set_style_text_font(s_hdr_badge, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_hdr_badge, lv_color_hex(0x94a3b8), 0);
    lv_label_set_text(s_hdr_badge, "1/5");

    for (size_t i = 0U; i < DECK_VISIBLE_ROWS; ++i) {
        lv_obj_t *row = make_clean_box(s_modal_card);
        lv_obj_set_size(row, LV_PCT(100), 32);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x162133), 0);
        lv_obj_set_style_pad_left(row, 8, 0);
        lv_obj_set_style_pad_right(row, 8, 0);
        lv_obj_set_style_pad_column(row, 6, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        lv_obj_t *left = lv_label_create(row);
        lv_obj_set_flex_grow(left, 1);
        lv_obj_set_size(left, 0, 20);
        lv_label_set_long_mode(left, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(left, &ui_font_font_book16, 0);
        lv_obj_set_style_text_color(left, lv_color_hex(0xf8fafc), 0);
        lv_label_set_text(left, "");

        lv_obj_t *right = lv_label_create(row);
        lv_obj_set_style_text_font(right, &ui_font_font_book16, 0);
        lv_obj_set_style_text_color(right, lv_color_hex(0x93c5fd), 0);
        lv_label_set_text(right, "");

        s_rows[i] = row;
        s_row_left[i] = left;
        s_row_right[i] = right;
    }

    s_hint_bar = make_clean_box(s_modal_card);
    lv_obj_set_size(s_hint_bar, LV_PCT(100), 16);
    lv_obj_set_flex_flow(s_hint_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_hint_bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_hint_label = lv_label_create(s_hint_bar);
    lv_obj_set_size(s_hint_label, LV_PCT(100), 16);
    lv_label_set_long_mode(s_hint_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_hint_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_hint_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_hint_label, lv_color_hex(0x94a3b8), 0);
    lv_label_set_text(s_hint_label, "Top:Back  Tap:Next  Hold:OK");

    s_theme_card = make_clean_box(top);
    lv_obj_set_style_bg_color(s_theme_card, lv_color_hex(0x0b1220), 0);
    lv_obj_set_style_bg_opa(s_theme_card, 236, 0);
    lv_obj_set_style_border_width(s_theme_card, 1, 0);
    lv_obj_set_style_border_color(s_theme_card, lv_color_hex(0x38bdf8), 0);
    lv_obj_set_style_radius(s_theme_card, 9, 0);
    lv_obj_set_style_pad_left(s_theme_card, 8, 0);
    lv_obj_set_style_pad_right(s_theme_card, 8, 0);
    lv_obj_set_style_pad_top(s_theme_card, 5, 0);
    lv_obj_set_style_pad_bottom(s_theme_card, 5, 0);
    lv_obj_set_style_pad_row(s_theme_card, 2, 0);
    lv_obj_set_flex_flow(s_theme_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_theme_card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_flag(s_theme_card, LV_OBJ_FLAG_HIDDEN);

    s_theme_top_row = make_clean_box(s_theme_card);
    lv_obj_set_size(s_theme_top_row, LV_PCT(100), 20);
    lv_obj_set_flex_flow(s_theme_top_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_theme_top_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_theme_name_lbl = lv_label_create(s_theme_top_row);
    lv_obj_set_flex_grow(s_theme_name_lbl, 1);
    lv_obj_set_size(s_theme_name_lbl, 0, 20);
    lv_label_set_long_mode(s_theme_name_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_theme_name_lbl, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_theme_name_lbl, lv_color_hex(0xf8fafc), 0);
    lv_label_set_text(s_theme_name_lbl, "CLASSIC");

    s_theme_pos_lbl = lv_label_create(s_theme_top_row);
    lv_obj_set_style_text_font(s_theme_pos_lbl, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_theme_pos_lbl, lv_color_hex(0x38bdf8), 0);
    lv_label_set_text(s_theme_pos_lbl, "1/7");

    s_theme_hint_lbl = lv_label_create(s_theme_card);
    lv_obj_set_size(s_theme_hint_lbl, LV_PCT(100), 18);
    lv_label_set_long_mode(s_theme_hint_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_theme_hint_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_theme_hint_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_theme_hint_lbl, lv_color_hex(0x94a3b8), 0);
    lv_label_set_text(s_theme_hint_lbl, "Top:X Tap:Next Hold:OK");

    s_reorder_frame = make_clean_box(top);
    lv_obj_set_style_bg_opa(s_reorder_frame, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_reorder_frame, 2, 0);
    lv_obj_set_style_border_color(s_reorder_frame, lv_color_hex(0x38bdf8), 0);
    lv_obj_set_style_radius(s_reorder_frame, 10, 0);
    lv_obj_set_style_pad_all(s_reorder_frame, 6, 0);
    lv_obj_set_flex_flow(s_reorder_frame, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_reorder_frame, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_flag(s_reorder_frame, LV_OBJ_FLAG_HIDDEN);

    s_reorder_top_pill = make_clean_box(s_reorder_frame);
    lv_obj_set_size(s_reorder_top_pill, LV_PCT(100), 28);
    lv_obj_set_style_bg_color(s_reorder_top_pill, lv_color_hex(0x0b1220), 0);
    lv_obj_set_style_bg_opa(s_reorder_top_pill, 238, 0);
    lv_obj_set_style_border_width(s_reorder_top_pill, 1, 0);
    lv_obj_set_style_border_color(s_reorder_top_pill, lv_color_hex(0x38bdf8), 0);
    lv_obj_set_style_radius(s_reorder_top_pill, 7, 0);
    lv_obj_set_style_pad_left(s_reorder_top_pill, 8, 0);
    lv_obj_set_style_pad_right(s_reorder_top_pill, 8, 0);
    lv_obj_set_style_pad_column(s_reorder_top_pill, 6, 0);
    lv_obj_set_flex_flow(s_reorder_top_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_reorder_top_pill, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_reorder_top_label = lv_label_create(s_reorder_top_pill);
    lv_obj_set_flex_grow(s_reorder_top_label, 1);
    lv_obj_set_size(s_reorder_top_label, 0, 20);
    lv_label_set_long_mode(s_reorder_top_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_reorder_top_label, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_font(s_reorder_top_label, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_reorder_top_label, lv_color_hex(0x38bdf8), 0);
    lv_label_set_text(s_reorder_top_label, "");

    s_reorder_top_badge = lv_label_create(s_reorder_top_pill);
    lv_obj_set_height(s_reorder_top_badge, 20);
    lv_obj_set_style_text_font(s_reorder_top_badge, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_reorder_top_badge, lv_color_hex(0x93c5fd), 0);
    lv_label_set_text(s_reorder_top_badge, "");

    s_reorder_bot_pill = make_clean_box(s_reorder_frame);
    lv_obj_set_size(s_reorder_bot_pill, LV_PCT(100), 24);
    lv_obj_set_style_bg_color(s_reorder_bot_pill, lv_color_hex(0x0b1220), 0);
    lv_obj_set_style_bg_opa(s_reorder_bot_pill, 238, 0);
    lv_obj_set_style_radius(s_reorder_bot_pill, 7, 0);
    lv_obj_set_style_pad_left(s_reorder_bot_pill, 6, 0);
    lv_obj_set_style_pad_right(s_reorder_bot_pill, 6, 0);
    lv_obj_set_flex_flow(s_reorder_bot_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_reorder_bot_pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_reorder_bot_label = lv_label_create(s_reorder_bot_pill);
    lv_obj_set_size(s_reorder_bot_label, LV_PCT(100), 18);
    lv_label_set_long_mode(s_reorder_bot_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_reorder_bot_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_reorder_bot_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_reorder_bot_label, lv_color_hex(0xe2e8f0), 0);
    lv_label_set_text(s_reorder_bot_label, "Tap:Move Top/Hold:Drop");

    s_toast_box = make_clean_box(top);
    lv_obj_set_style_bg_color(s_toast_box, lv_color_hex(0x0b1220), 0);
    lv_obj_set_style_bg_opa(s_toast_box, 242, 0);
    lv_obj_set_style_border_width(s_toast_box, 1, 0);
    lv_obj_set_style_border_color(s_toast_box, lv_color_hex(0x38bdf8), 0);
    lv_obj_set_style_radius(s_toast_box, 8, 0);
    lv_obj_set_style_pad_left(s_toast_box, 10, 0);
    lv_obj_set_style_pad_right(s_toast_box, 10, 0);
    lv_obj_set_flex_flow(s_toast_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_toast_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_flag(s_toast_box, LV_OBJ_FLAG_HIDDEN);

    s_toast_label = lv_label_create(s_toast_box);
    lv_obj_set_size(s_toast_label, LV_PCT(100), 18);
    lv_label_set_long_mode(s_toast_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_toast_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_toast_label, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_toast_label, lv_color_hex(0xf8fafc), 0);
    lv_label_set_text(s_toast_label, "");
}

static void style_row(size_t idx, bool focused, bool muted, uint32_t right_hex)
{
    lv_obj_remove_flag(s_rows[idx], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(s_rows[idx],
                              lv_color_hex(focused ? (muted ? 0x1e293bU : 0x1d4ed8U) : 0x162133U), 0);
    lv_obj_set_style_text_color(s_row_left[idx],
                                lv_color_hex(muted ? 0x64748bU : 0xf8fafcU), 0);
    lv_obj_set_style_text_color(s_row_right[idx],
                                lv_color_hex(muted ? 0x64748bU : (focused ? 0xe0f2feU : right_hex)), 0);
}

static void deck_hide_toast(void)
{
    __atomic_store_n(&s_toast_until_ms, 0U, __ATOMIC_RELEASE);
    if (s_toast_box != NULL) {
        lv_obj_add_flag(s_toast_box, LV_OBJ_FLAG_HIDDEN);
    }
}

static void deck_show_toast_ms(const char *msg, uint64_t now_ms, uint64_t duration_ms)
{
    __atomic_store_n(&s_toast_until_ms, now_ms + duration_ms, __ATOMIC_RELEASE);
    if (s_toast_box == NULL) {
        return;
    }
    jetkvm_screen_rect_t box = deck_safe_rect(s_rotation_deg);
    lv_obj_set_pos(s_toast_box, box.x + 8, box.y + box.h - 32);
    lv_obj_set_size(s_toast_box, box.w - 16, 26);
    lv_label_set_text(s_toast_label, msg != NULL ? msg : "");
    lv_obj_remove_flag(s_toast_box, LV_OBJ_FLAG_HIDDEN);
}

static void deck_show_toast(const char *msg, uint64_t now_ms)
{
    deck_show_toast_ms(msg, now_ms, DECK_TOAST_DURATION_MS);
}

static unsigned window_start(unsigned cursor, unsigned total)
{
    if (total <= DECK_VISIBLE_ROWS) {
        return 0U;
    }
    unsigned start = 0U;
    if (cursor >= DECK_VISIBLE_ROWS) {
        start = cursor - (DECK_VISIBLE_ROWS - 1U);
    }
    if (start + DECK_VISIBLE_ROWS > total) {
        start = total - DECK_VISIBLE_ROWS;
    }
    return start;
}

static void deck_ui_refresh(void)
{
    if (s_modal_card == NULL) {
        return;
    }
    jetkvm_screen_rect_t box = deck_safe_rect(s_rotation_deg);
    lv_obj_set_pos(s_modal_card, box.x, box.y);
    lv_obj_set_size(s_modal_card, box.w, box.h);
    lv_obj_set_pos(s_reorder_frame, box.x, box.y);
    lv_obj_set_size(s_reorder_frame, box.w, box.h);
    if (s_theme_card != NULL) {
        lv_obj_set_pos(s_theme_card, box.x + 2, box.y + box.h - 54);
        lv_obj_set_size(s_theme_card, box.w - 4, 52);
    }
    if (s_toast_box != NULL) {
        lv_obj_set_pos(s_toast_box, box.x + 8, box.y + box.h - 32);
        lv_obj_set_size(s_toast_box, box.w - 16, 26);
    }

    jetkvm_deck_ui_mode_t mode = deck_ui_mode_load();
    if (mode == JETKVM_DECK_UI_CLOSED) {
        lv_obj_add_flag(s_modal_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_reorder_frame, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_theme_card, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    jetkvm_screen_deck_snapshot_t snap;
    jetkvm_screen_deck_get_snapshot(&snap);
    uint8_t active_v = snap.order[snap.active_slot];

    if (mode == JETKVM_DECK_UI_THEME) {
        lv_obj_add_flag(s_modal_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_reorder_frame, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_theme_card, LV_OBJ_FLAG_HIDDEN);
        jetkvm_screen_deck_snapshot_t committed_snap = snap;
        committed_snap.preview_active = false;
        uint8_t committed = jetkvm_deck_effective_theme(&committed_snap, s_theme_preview_view);
        bool is_current = (s_theme_preview_id == committed);
        char name_buf[32];
        char pos_buf[16];
        (void)snprintf(name_buf, sizeof(name_buf), "%s%s",
                       jetkvm_deck_theme_label(s_theme_preview_id),
                       is_current ? " *" : "");
        (void)snprintf(pos_buf, sizeof(pos_buf), "%u/%u",
                       (unsigned)(s_theme_compat_idx + 1U),
                       (unsigned)(s_theme_compat_count > 0U ? s_theme_compat_count : 1U));
        lv_label_set_text(s_theme_name_lbl, name_buf);
        lv_label_set_text(s_theme_pos_lbl, pos_buf);
        return;
    }

    lv_obj_add_flag(s_theme_card, LV_OBJ_FLAG_HIDDEN);

    if (mode == JETKVM_DECK_UI_REORDER) {
        lv_obj_add_flag(s_modal_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_reorder_frame, LV_OBJ_FLAG_HIDDEN);
        char top_buf[36];
        char slot_buf[16];
        (void)snprintf(top_buf, sizeof(top_buf), "Move %s",
                       jetkvm_deck_view_label(active_v));
        (void)snprintf(slot_buf, sizeof(slot_buf), "#%u/%u",
                       (unsigned)(snap.active_slot + 1U),
                       (unsigned)snap.count);
        lv_label_set_text(s_reorder_top_label, top_buf);
        lv_label_set_text(s_reorder_top_badge, slot_buf);
        return;
    }

    lv_obj_add_flag(s_reorder_frame, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_modal_card, LV_OBJ_FLAG_HIDDEN);

    char badge[20];
    if (mode == JETKVM_DECK_UI_QUICK) {
        lv_label_set_text(s_hdr_title, jetkvm_deck_view_label(active_v));
        (void)snprintf(badge, sizeof(badge), "%u/%u",
                       (unsigned)(s_ui_cursor + 1U), (unsigned)DECK_QUICK_TOTAL);
        lv_label_set_text(s_hdr_badge, badge);
        lv_label_set_text(s_hint_label, "Top:X Tap:Next Hold:OK");

        bool only_one = snap.count <= 1U;
        char slot_tag[16], all_tag[16];
        (void)snprintf(slot_tag, sizeof(slot_tag), only_one ? "--" : "#%u/%u",
                       (unsigned)(snap.active_slot + 1U), (unsigned)snap.count);
        (void)snprintf(all_tag, sizeof(all_tag), "%u/%u",
                       (unsigned)snap.count, (unsigned)JETKVM_DECK_VIEW_COUNT);

        const char *q_left[DECK_QUICK_TOTAL] = {
            "Theme", "Move dashboard", "Hide dashboard", "All dashboards", "View options"
        };
        const char *q_right[DECK_QUICK_TOTAL] = {
            jetkvm_deck_theme_label(snap.active_theme),
            slot_tag,
            only_one ? "Keep 1" : "Hold",
            all_tag,
            "Edit"
        };
        const uint32_t q_col[DECK_QUICK_TOTAL] = {
            0x38bdf8U,
            only_one ? 0x64748bU : 0x38bdf8U,
            only_one ? 0x64748bU : 0xfca5a5U,
            0x4ade80U,
            0x93c5fdU
        };
        const bool q_muted[DECK_QUICK_TOTAL] = {
            false, only_one, only_one, false, false
        };

        unsigned start = window_start(s_ui_cursor, DECK_QUICK_TOTAL);
        for (size_t r = 0U; r < DECK_VISIBLE_ROWS; ++r) {
            unsigned idx = start + (unsigned)r;
            lv_label_set_text(s_row_left[r], q_left[idx]);
            lv_label_set_text(s_row_right[r], q_right[idx]);
            style_row(r, idx == (unsigned)s_ui_cursor, q_muted[idx], q_col[idx]);
        }
        return;
    }

    if (mode == JETKVM_DECK_UI_OPTIONS) {
        char title_buf[36];
        if (s_ui_cursor < 4U) {
            (void)snprintf(title_buf, sizeof(title_buf), "View: %s",
                           jetkvm_deck_view_label(active_v));
        } else {
            (void)snprintf(title_buf, sizeof(title_buf), "Display (All)");
        }
        lv_label_set_text(s_hdr_title, title_buf);
        (void)snprintf(badge, sizeof(badge), "%u/%u",
                       (unsigned)(s_ui_cursor + 1U), (unsigned)DECK_OPTIONS_TOTAL);
        lv_label_set_text(s_hdr_badge, badge);
        lv_label_set_text(s_hint_label, "Top:Back Tap:Next Hold:Set");

        const char *pri_names[3] = {"Auto", "Alt 1", "Alt 2"};
        uint8_t vopt = snap.view_opts[active_v];
        const char *pri_str = pri_names[vopt & JETKVM_DECK_VIEW_OPT_PRIMARY_MASK];
        const char *det_str = (vopt & JETKVM_DECK_VIEW_OPT_COMPACT_BIT) ? "Compact" : "Full";
        const char *pb = snap.port_bar_mode == JETKVM_DECK_PORT_BAR_AUTO ? "Auto" :
                         snap.port_bar_mode == JETKVM_DECK_PORT_BAR_HIDDEN ? "Off" : "Always";
        char cyc[12], rot_s[12], br_s[12];
        if (snap.auto_cycle_sec == 0U) {
            (void)snprintf(cyc, sizeof(cyc), "Off");
        } else {
            (void)snprintf(cyc, sizeof(cyc), "%us", (unsigned)snap.auto_cycle_sec);
        }
        uint16_t rot_deg = s_get_rotation_cb != NULL ? s_get_rotation_cb() : s_rotation_deg;
        uint8_t br_pct = s_get_brightness_cb != NULL ? s_get_brightness_cb() : 100U;
        (void)snprintf(rot_s, sizeof(rot_s), "%u deg", (unsigned)rot_deg);
        (void)snprintf(br_s, sizeof(br_s), "%u%%", (unsigned)br_pct);

        const char *sc = snap.trace_scale_mode == JETKVM_DECK_TRACE_SCALE_PEAK ? "Peak" : "60s";
        const char *rng = jetkvm_deck_trace_range_mode_name(snap.trace_range_mode);
        const char *ct = snap.contrast_mode == JETKVM_DECK_CONTRAST_HIGH ? "High" :
                         snap.contrast_mode == JETKVM_DECK_CONTRAST_NIGHT ? "Night" : "Std";
        const char *asw = snap.auto_switch ? "On" : "Off";

        const char *opt_left[DECK_OPTIONS_TOTAL] = {
            "Layout", "Theme", "Primary", "Details",
            "Strip Style", "Status Strip", "Auto-Cycle", "Chart Range",
            "Chart Scale", "Contrast", "Auto-Switch", "Default Theme",
            "Orientation", "Brightness"
        };
        const char *opt_right[DECK_OPTIONS_TOTAL] = {
            jetkvm_deck_view_family(active_v) == JETKVM_DECK_FAMILY_NONE
                ? "Fixed"
                : jetkvm_deck_view_label(active_v),
            jetkvm_deck_theme_label(snap.active_theme),
            pri_str,
            det_str,
            jetkvm_deck_port_bar_style_label(snap.port_bar_style),
            pb,
            cyc,
            rng,
            sc,
            ct,
            asw,
            jetkvm_deck_theme_label(snap.default_theme),
            rot_s,
            br_s
        };
        unsigned start = window_start(s_ui_cursor, DECK_OPTIONS_TOTAL);
        for (size_t r = 0U; r < DECK_VISIBLE_ROWS; ++r) {
            unsigned idx = start + (unsigned)r;
            bool fixed_layout = (idx == 0U && jetkvm_deck_view_family(active_v) == JETKVM_DECK_FAMILY_NONE);
            uint32_t rcol = fixed_layout ? 0x64748bU :
                            (idx == 10U) ? (snap.auto_switch ? 0x4ade80U : 0x64748bU) : 0x38bdf8U;
            lv_label_set_text(s_row_left[r], opt_left[idx]);
            lv_label_set_text(s_row_right[r], opt_right[idx]);
            style_row(r, idx == (unsigned)s_ui_cursor, fixed_layout || (idx == 10U && !snap.auto_switch), rcol);
        }
        return;
    }

    if (mode == JETKVM_DECK_UI_ALL_VIEWS) {
        lv_label_set_text(s_hdr_title, "All Dashboards");
        (void)snprintf(badge, sizeof(badge), "%u/%u",
                       (unsigned)(s_ui_cursor + 1U), (unsigned)DECK_CATEGORIES_TOTAL);
        lv_label_set_text(s_hdr_badge, badge);
        lv_label_set_text(s_hint_label, "Top:Back Tap:Next Hold:Open");

        unsigned start = window_start(s_ui_cursor, DECK_CATEGORIES_TOTAL);
        for (size_t r = 0U; r < DECK_VISIBLE_ROWS; ++r) {
            unsigned idx = start + (unsigned)r;
            bool focused = idx == (unsigned)s_ui_cursor;
            if (idx >= 6U) {
                lv_label_set_text(s_row_left[r], "Reset defaults");
                lv_label_set_text(s_row_right[r], "Open");
                style_row(r, focused, false, 0xfbbf24U);
                continue;
            }
            jetkvm_deck_family_t fam = category_to_family((uint8_t)idx);
            uint8_t f0 = 0U, f1 = 0U;
            family_view_range(fam, &f0, &f1);
            uint8_t total = (uint8_t)(f1 - f0 + 1U);
            uint8_t enabled = 0U;
            for (uint8_t v = f0; v <= f1; ++v) {
                if ((snap.enabled_mask & (1UL << v)) != 0U) {
                    enabled++;
                }
            }
            char cnt_s[12];
            (void)snprintf(cnt_s, sizeof(cnt_s), "%u/%u", (unsigned)enabled, (unsigned)total);
            lv_label_set_text(s_row_left[r], jetkvm_deck_family_name(fam));
            lv_label_set_text(s_row_right[r], cnt_s);
            style_row(r, focused, enabled == 0U, enabled > 0U ? 0x4ade80U : 0x64748bU);
        }
        return;
    }

    if (mode == JETKVM_DECK_UI_CATEGORY_VIEWS) {
        jetkvm_deck_family_t fam = category_to_family(s_category_idx);
        uint8_t cat_n = category_view_count(s_category_idx);
        lv_label_set_text(s_hdr_title, jetkvm_deck_family_name(fam));
        (void)snprintf(badge, sizeof(badge), "%u/%u",
                       (unsigned)(s_ui_cursor + 1U), (unsigned)cat_n);
        lv_label_set_text(s_hdr_badge, badge);
        lv_label_set_text(s_hint_label, "Top:Back Tap:Next Hold:Set");

        unsigned start = window_start(s_ui_cursor, cat_n);
        for (size_t r = 0U; r < DECK_VISIBLE_ROWS; ++r) {
            unsigned idx = start + (unsigned)r;
            if (idx >= cat_n) {
                lv_obj_add_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            bool focused = idx == (unsigned)s_ui_cursor;
            uint8_t item = category_view_at(s_category_idx, (uint8_t)idx);
            int slot = -1;
            for (uint8_t s = 0U; s < snap.count; ++s) {
                if (snap.order[s] == item) {
                    slot = (int)s;
                    break;
                }
            }
            lv_label_set_text(s_row_left[r], jetkvm_deck_view_label(item));
            if (slot >= 0) {
                char st[12];
                (void)snprintf(st, sizeof(st), "#%d", slot + 1);
                lv_label_set_text(s_row_right[r], st);
                style_row(r, focused, false, 0x4ade80U);
            } else {
                lv_label_set_text(s_row_right[r], "Off");
                style_row(r, focused, true, 0x64748bU);
            }
        }
        return;
    }

    if (mode == JETKVM_DECK_UI_CONFIRM_RESET) {
        lv_label_set_text(s_hdr_title, "Reset Deck?");
        lv_label_set_text(s_hdr_badge, "Safe");
        lv_label_set_text(s_hint_label, "Deck only (keeps Wi-Fi)");

        lv_label_set_text(s_row_left[0], "Keep current");
        lv_label_set_text(s_row_right[0], "Safe");
        style_row(0, s_ui_cursor == 0U, false, 0x4ade80U);

        lv_label_set_text(s_row_left[1], "Reset defaults");
        lv_label_set_text(s_row_right[1], "Hold");
        style_row(1, s_ui_cursor == 1U, false, 0xfbbf24U);

        lv_obj_add_flag(s_rows[2], LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_rows[3], LV_OBJ_FLAG_HIDDEN);
    }
}

#endif
