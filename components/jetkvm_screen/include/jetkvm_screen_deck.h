#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JETKVM_DECK_MAGIC 0x4A4B4431UL
#define JETKVM_DECK_VERSION 1U
#define JETKVM_DECK_MAGIC_V2 0x4A4B4432UL
#define JETKVM_DECK_VERSION_V2 2U
#define JETKVM_DECK_LEGACY_MAX_VIEWS 22U
#define JETKVM_DECK_MAX_VIEWS 30U
#define JETKVM_DECK_IDLE_CLOSE_MS 15000ULL
#define JETKVM_DECK_NVS_DEBOUNCE_MS 3000ULL
#define JETKVM_DECK_NAV_PILL_MS 1400ULL
#define JETKVM_DECK_MANUAL_DWELL_MS 30000ULL

typedef enum {
    JETKVM_DECK_VIEW_OVERVIEW = 0,
    JETKVM_DECK_VIEW_AI_OPS = 1,
    JETKVM_DECK_VIEW_NETWORK = 2,
    JETKVM_DECK_VIEW_DESK_CARD = 3,
    JETKVM_DECK_VIEW_MAC_PULSE = 4,
    JETKVM_DECK_VIEW_MAC_TWIN_DIALS = 5,
    JETKVM_DECK_VIEW_MAC_CHANNELS = 6,
    JETKVM_DECK_VIEW_MAC_TRAFFIC = 7,
    JETKVM_DECK_VIEW_MAC_AGENT_WATCH = 8,
    JETKVM_DECK_VIEW_MAC_MOSAIC = 9,
    JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE = 10,
    JETKVM_DECK_VIEW_BAMBU_TIME_DIAL = 11,
    JETKVM_DECK_VIEW_BAMBU_THERMALS = 12,
    JETKVM_DECK_VIEW_BAMBU_SPOOL_RACK = 13,
    JETKVM_DECK_VIEW_BAMBU_LAYER_STACK = 14,
    JETKVM_DECK_VIEW_BAMBU_JOB_TICKET = 15,
    JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY = 16,
    JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL = 17,
    JETKVM_DECK_VIEW_UNRAID_AIRWAVES = 18,
    JETKVM_DECK_VIEW_UNRAID_LOAD_RINGS = 19,
    JETKVM_DECK_VIEW_UNRAID_TOPOLOGY = 20,
    JETKVM_DECK_VIEW_UNRAID_STRIP_CHART = 21,
    JETKVM_DECK_VIEW_HOME_NET_OVERVIEW = 22,
    JETKVM_DECK_VIEW_HOME_NET_BANDS = 23,
    JETKVM_DECK_VIEW_METICULOUS_MACHINE = 24,
    JETKVM_DECK_VIEW_METICULOUS_DIAL = 25,
    JETKVM_DECK_VIEW_METICULOUS_COVER = 26,
    JETKVM_DECK_VIEW_METICULOUS_GRAPH = 27,
    JETKVM_DECK_VIEW_METICULOUS_SCALE = 28,
    JETKVM_DECK_VIEW_METICULOUS_GLANCE = 29,
    JETKVM_DECK_VIEW_COUNT = 30,
    JETKVM_DECK_VIEW_INVALID = 255,
} jetkvm_deck_view_id_t;

typedef enum {
    JETKVM_DECK_THEME_DEFAULT = 0,
    JETKVM_DECK_THEME_CLASSIC = 1,
    JETKVM_DECK_THEME_SWIFTUI = 2,
    JETKVM_DECK_THEME_MATERIAL = 3,
    JETKVM_DECK_THEME_CYBERPUNK = 4,
    JETKVM_DECK_THEME_VICE_COAST = 5,
    JETKVM_DECK_THEME_BLUEPRINT = 6,
    JETKVM_DECK_THEME_PIXEL_GROVE = 7,
    JETKVM_DECK_THEME_METICULOUS = 8,
    JETKVM_DECK_THEME_COUNT = 9,
} jetkvm_deck_theme_id_t;

typedef enum {
    JETKVM_DECK_PORT_BAR_ALWAYS = 0,
    JETKVM_DECK_PORT_BAR_AUTO = 1,
    JETKVM_DECK_PORT_BAR_HIDDEN = 2,
    JETKVM_DECK_PORT_BAR_MODE_COUNT = 3,
} jetkvm_deck_port_bar_mode_t;

typedef enum {
    JETKVM_DECK_PORT_STYLE_LABELS = 0,
    JETKVM_DECK_PORT_STYLE_TWIN_PORTS = 1,
    JETKVM_DECK_PORT_STYLE_SMART_ALERT = 2,
    JETKVM_DECK_PORT_STYLE_LINK_STATS = 3,
    JETKVM_DECK_PORT_STYLE_COUNT = 4,
} jetkvm_deck_port_bar_style_t;

typedef enum {
    JETKVM_DECK_CONTRAST_STANDARD = 0,
    JETKVM_DECK_CONTRAST_HIGH = 1,
    JETKVM_DECK_CONTRAST_NIGHT = 2,
    JETKVM_DECK_CONTRAST_MODE_COUNT = 3,
} jetkvm_deck_contrast_mode_t;

typedef enum {
    JETKVM_DECK_TRACE_SCALE_60S = 0,
    JETKVM_DECK_TRACE_SCALE_PEAK = 1,
    JETKVM_DECK_TRACE_SCALE_MODE_COUNT = 2,
} jetkvm_deck_trace_scale_mode_t;

typedef enum {
    JETKVM_DECK_TRACE_RANGE_60S = 0,
    JETKVM_DECK_TRACE_RANGE_30S = 1,
    JETKVM_DECK_TRACE_RANGE_15S = 2,
    JETKVM_DECK_TRACE_RANGE_COUNT = 3,
} jetkvm_deck_trace_range_mode_t;

typedef enum {
    JETKVM_DECK_FAMILY_NONE = 0,
    JETKVM_DECK_FAMILY_MAC = 1,
    JETKVM_DECK_FAMILY_BAMBU = 2,
    JETKVM_DECK_FAMILY_UNRAID = 3,
    JETKVM_DECK_FAMILY_NETWORK = 4,
    JETKVM_DECK_FAMILY_METICULOUS = 5,
    JETKVM_DECK_FAMILY_COUNT = 6,
} jetkvm_deck_family_t;

#define JETKVM_DECK_FAMILY_BIT_MAC        (1U << 0)
#define JETKVM_DECK_FAMILY_BIT_BAMBU      (1U << 1)
#define JETKVM_DECK_FAMILY_BIT_UNRAID     (1U << 2)
#define JETKVM_DECK_FAMILY_BIT_NETWORK    (1U << 3)
#define JETKVM_DECK_FAMILY_BIT_METICULOUS (1U << 4)

#define JETKVM_DECK_EVENT_METIC_READY  (1U << 0)
#define JETKVM_DECK_EVENT_METIC_BREW   (1U << 1)
#define JETKVM_DECK_EVENT_METIC_DONE   (1U << 2)
#define JETKVM_DECK_EVENT_BAMBU_DONE   (1U << 3)
#define JETKVM_DECK_EVENT_BAMBU_ALERT  (1U << 4)
#define JETKVM_DECK_EVENT_HOMELAB_DOWN (1U << 5)
#define JETKVM_DECK_EVENT_VIEWER       (1U << 6)
#define JETKVM_DECK_EVENT_PORT_CHANGE  (1U << 7)
#define JETKVM_DECK_EVENT_ALL_MASK     0x00FFU

#define JETKVM_DECK_VIEW_OPT_PRIMARY_MASK 0x03U
#define JETKVM_DECK_VIEW_OPT_COMPACT_BIT  0x04U

typedef enum {
    JETKVM_DECK_UI_CLOSED = 0,
    JETKVM_DECK_UI_QUICK = 1,
    JETKVM_DECK_UI_THEME = 2,
    JETKVM_DECK_UI_REORDER = 3,
    JETKVM_DECK_UI_OPTIONS = 4,
    JETKVM_DECK_UI_ALL_VIEWS = 5,
    JETKVM_DECK_UI_CATEGORY_VIEWS = 6,
    JETKVM_DECK_UI_CONFIRM_RESET = 7,
} jetkvm_deck_ui_mode_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t version;
    uint8_t customized;
    uint8_t active_slot;
    uint8_t count;
    uint8_t auto_cycle_sec;
    uint8_t port_bar_mode;
    uint8_t contrast_mode;
    uint8_t trace_scale_mode;
    uint32_t deck_revision;
    uint32_t enabled_mask;
    uint8_t order[JETKVM_DECK_LEGACY_MAX_VIEWS];
    uint8_t auto_switch_off;
    uint8_t reserved;
    uint32_t crc32;
} jetkvm_screen_deck_nvs_t;

_Static_assert(sizeof(jetkvm_screen_deck_nvs_t) == 48U,
               "jetkvm_screen_deck_nvs_t must remain 48 bytes");

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t version;
    uint8_t customized;
    uint8_t active_slot;
    uint8_t count;
    uint8_t auto_cycle_sec;
    uint8_t port_bar_mode;
    uint8_t port_bar_style;
    uint8_t contrast_mode;
    uint8_t trace_scale_mode;
    uint8_t trace_range_mode;
    uint8_t auto_switch_off;
    uint8_t default_theme;
    uint32_t deck_revision;
    uint32_t enabled_mask;
    uint16_t event_mask;
    uint16_t reserved0;
    uint8_t order[JETKVM_DECK_MAX_VIEWS];
    uint8_t themes[JETKVM_DECK_MAX_VIEWS];
    uint8_t view_opts[JETKVM_DECK_MAX_VIEWS];
    uint8_t reserved[6];
    uint32_t crc32;
} jetkvm_screen_deck_nvs_v2_t;

_Static_assert(sizeof(jetkvm_screen_deck_nvs_v2_t) == 128U,
               "jetkvm_screen_deck_nvs_v2_t must remain 128 bytes");

typedef struct {
    uint32_t revision;
    bool customized;
    bool auto_switch;
    uint8_t active_slot;
    uint8_t active_view;
    uint8_t active_theme;
    uint8_t default_theme;
    uint8_t count;
    uint8_t order[JETKVM_DECK_MAX_VIEWS];
    uint8_t themes[JETKVM_DECK_MAX_VIEWS];
    uint8_t view_opts[JETKVM_DECK_MAX_VIEWS];
    uint32_t enabled_mask;
    uint8_t family_mask;
    uint8_t auto_cycle_sec;
    uint8_t port_bar_mode;
    uint8_t port_bar_style;
    uint8_t contrast_mode;
    uint8_t trace_scale_mode;
    uint8_t trace_range_mode;
    uint16_t event_mask;
    uint32_t manual_age_sec;
    bool preview_active;
    uint8_t preview_view;
    uint8_t preview_theme;
} jetkvm_screen_deck_snapshot_t;

typedef struct {
    bool has_views;
    uint8_t count;
    uint8_t views[JETKVM_DECK_MAX_VIEWS];
    bool has_active_view;
    uint8_t active_view;
    bool has_expected_revision;
    uint32_t expected_revision;
    bool force;
    bool reset_defaults;
    bool has_auto_switch;
    bool auto_switch;
    bool has_auto_cycle_sec;
    uint8_t auto_cycle_sec;
    bool has_port_bar_mode;
    uint8_t port_bar_mode;
    bool has_port_bar_style;
    uint8_t port_bar_style;
    bool has_contrast_mode;
    uint8_t contrast_mode;
    bool has_trace_scale_mode;
    uint8_t trace_scale_mode;
    bool has_trace_range_mode;
    uint8_t trace_range_mode;
    bool has_default_theme;
    uint8_t default_theme;
    bool has_event_mask;
    uint16_t event_mask;
    uint32_t theme_patch_mask;
    uint8_t theme_patch[JETKVM_DECK_MAX_VIEWS];
    uint32_t view_opt_patch_mask;
    uint8_t view_opt_patch[JETKVM_DECK_MAX_VIEWS];
} jetkvm_screen_deck_update_t;

uint32_t jetkvm_deck_crc32(const void *data, size_t len);
bool jetkvm_deck_nvs_validate(const jetkvm_screen_deck_nvs_t *rec);
void jetkvm_deck_nvs_seal(jetkvm_screen_deck_nvs_t *rec);
bool jetkvm_deck_nvs_v2_validate(const jetkvm_screen_deck_nvs_v2_t *rec);
void jetkvm_deck_nvs_v2_seal(jetkvm_screen_deck_nvs_v2_t *rec);
void jetkvm_deck_nvs_v2_to_v1(const jetkvm_screen_deck_nvs_v2_t *v2,
                              jetkvm_screen_deck_nvs_t *v1);
void jetkvm_deck_nvs_v1_to_v2(const jetkvm_screen_deck_nvs_t *v1,
                              jetkvm_screen_deck_nvs_v2_t *v2);

uint8_t jetkvm_deck_view_from_slug(const char *slug);
const char *jetkvm_deck_view_slug(uint8_t view_id);
const char *jetkvm_deck_view_label(uint8_t view_id);
uint8_t jetkvm_deck_view_to_native_layout(uint8_t view_id);
uint8_t jetkvm_deck_view_from_native_layout(uint8_t native_layout);
jetkvm_deck_family_t jetkvm_deck_view_family(uint8_t view_id);
const char *jetkvm_deck_family_name(jetkvm_deck_family_t family);

const char *jetkvm_deck_theme_slug(uint8_t theme_id);
const char *jetkvm_deck_theme_label(uint8_t theme_id);
bool jetkvm_deck_theme_parse(const char *name, uint8_t *out);
uint8_t jetkvm_deck_compatible_themes(uint8_t view_id, uint8_t *out, uint8_t max_out);
bool jetkvm_deck_theme_compatible(uint8_t view_id, uint8_t theme_id);
uint8_t jetkvm_deck_effective_theme(const jetkvm_screen_deck_snapshot_t *snap, uint8_t view_id);

const char *jetkvm_deck_port_bar_mode_name(uint8_t mode);
bool jetkvm_deck_port_bar_mode_parse(const char *name, uint8_t *out);
const char *jetkvm_deck_port_bar_style_name(uint8_t style);
const char *jetkvm_deck_port_bar_style_label(uint8_t style);
bool jetkvm_deck_port_bar_style_parse(const char *name, uint8_t *out);
const char *jetkvm_deck_contrast_mode_name(uint8_t mode);
bool jetkvm_deck_contrast_mode_parse(const char *name, uint8_t *out);
const char *jetkvm_deck_trace_scale_mode_name(uint8_t mode);
bool jetkvm_deck_trace_scale_mode_parse(const char *name, uint8_t *out);
const char *jetkvm_deck_trace_range_mode_name(uint8_t mode);
bool jetkvm_deck_trace_range_mode_parse(const char *name, uint8_t *out);

void jetkvm_screen_deck_reset_memory(void);
void jetkvm_screen_deck_nvs_load(bool restore_settings);
void jetkvm_screen_deck_get_snapshot(jetkvm_screen_deck_snapshot_t *out);
const char *jetkvm_screen_deck_apply_update(const jetkvm_screen_deck_update_t *upd,
                                            bool *conflict_out,
                                            jetkvm_screen_deck_snapshot_t *out);

uint8_t jetkvm_screen_deck_active_view(void);
uint8_t jetkvm_screen_deck_cycle_next(void);
uint8_t jetkvm_screen_deck_auto_advance(void);
void jetkvm_screen_deck_select_builtin_view(uint8_t builtin_mode);
void jetkvm_screen_deck_set_view_sync_cb(void (*cb)(uint8_t active_view, bool immediate));
void jetkvm_screen_deck_set_display_hw_cbs(uint16_t (*cycle_rotation_cb)(void),
                                           uint8_t (*cycle_brightness_cb)(void),
                                           uint16_t (*get_rotation_cb)(void),
                                           uint8_t (*get_brightness_cb)(void));
bool jetkvm_screen_deck_on_remote_native(uint8_t native_layout,
                                         bool activate,
                                         bool force_activate,
                                         bool auto_switch);
bool jetkvm_screen_deck_on_remote_desk_card(bool activate,
                                            bool force_activate,
                                            bool auto_switch);
bool jetkvm_screen_deck_trigger_event(uint16_t event_bit,
                                      uint8_t target_view,
                                      const char *toast_msg,
                                      uint64_t now_ms,
                                      uint64_t hold_ms);
void jetkvm_screen_deck_note_family_live(jetkvm_deck_family_t family);
bool jetkvm_screen_deck_manual_dwell_active(uint64_t now_ms);

void jetkvm_screen_deck_ui_init(void);
void jetkvm_screen_deck_set_rotation(uint16_t degrees);
jetkvm_deck_ui_mode_t jetkvm_screen_deck_ui_mode(void);
bool jetkvm_screen_deck_ui_open(void);
bool jetkvm_screen_deck_overlay_visible(void);
uint8_t jetkvm_screen_deck_ui_cursor(void);
void jetkvm_screen_deck_close(void);
bool jetkvm_screen_deck_hold_bottom(uint64_t now_ms);
bool jetkvm_screen_deck_tap_bottom(uint64_t now_ms);
bool jetkvm_screen_deck_tap_top(uint64_t now_ms);
uint64_t jetkvm_screen_deck_clock_ms(void);
void jetkvm_screen_deck_set_kvm_busy(bool kvm_busy);
void jetkvm_screen_deck_set_viewer_streaming(bool viewer_streaming);
void jetkvm_screen_deck_tick(uint64_t now_ms);

#ifndef ESP_PLATFORM
typedef int (*jetkvm_deck_test_nvs_write_fn_t)(const jetkvm_screen_deck_nvs_t *rec);
typedef int (*jetkvm_deck_test_nvs_v2_write_fn_t)(const jetkvm_screen_deck_nvs_v2_t *rec);
void jetkvm_screen_deck_set_test_nvs_writer(jetkvm_deck_test_nvs_write_fn_t fn);
void jetkvm_screen_deck_set_test_nvs_v2_writer(jetkvm_deck_test_nvs_v2_write_fn_t fn);
bool jetkvm_screen_deck_nvs_dirty_for_test(void);
bool jetkvm_screen_deck_load_records_for_test(const jetkvm_screen_deck_nvs_t *v1,
                                              const jetkvm_screen_deck_nvs_v2_t *v2);
#endif

#ifdef __cplusplus
}
#endif
