#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JETKVM_DECK_MAGIC 0x4A4B4431UL
#define JETKVM_DECK_VERSION 1U
#define JETKVM_DECK_MAX_VIEWS 22U
#define JETKVM_DECK_IDLE_CLOSE_MS 15000ULL
#define JETKVM_DECK_NVS_DEBOUNCE_MS 3000ULL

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
    JETKVM_DECK_VIEW_COUNT = 22,
    JETKVM_DECK_VIEW_INVALID = 255,
} jetkvm_deck_view_id_t;

typedef enum {
    JETKVM_DECK_PORT_BAR_ALWAYS = 0,
    JETKVM_DECK_PORT_BAR_AUTO = 1,
    JETKVM_DECK_PORT_BAR_HIDDEN = 2,
    JETKVM_DECK_PORT_BAR_MODE_COUNT = 3,
} jetkvm_deck_port_bar_mode_t;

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
    JETKVM_DECK_FAMILY_NONE = 0,
    JETKVM_DECK_FAMILY_MAC = 1,
    JETKVM_DECK_FAMILY_BAMBU = 2,
    JETKVM_DECK_FAMILY_UNRAID = 3,
} jetkvm_deck_family_t;

#define JETKVM_DECK_FAMILY_BIT_MAC (1U << 0)
#define JETKVM_DECK_FAMILY_BIT_BAMBU (1U << 1)
#define JETKVM_DECK_FAMILY_BIT_UNRAID (1U << 2)

typedef enum {
    JETKVM_DECK_UI_CLOSED = 0,
    JETKVM_DECK_UI_QUICK = 1,
    JETKVM_DECK_UI_REORDER = 2,
    JETKVM_DECK_UI_OPTIONS = 3,
    JETKVM_DECK_UI_ALL_VIEWS = 4,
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
    uint8_t order[JETKVM_DECK_MAX_VIEWS];
    uint8_t auto_switch_off;
    uint8_t reserved;
    uint32_t crc32;
} jetkvm_screen_deck_nvs_t;

_Static_assert(sizeof(jetkvm_screen_deck_nvs_t) == 48U,
               "jetkvm_screen_deck_nvs_t must remain 48 bytes");

typedef struct {
    uint32_t revision;
    bool customized;
    bool auto_switch;
    uint8_t active_slot;
    uint8_t active_view;
    uint8_t count;
    uint8_t order[JETKVM_DECK_MAX_VIEWS];
    uint32_t enabled_mask;
    uint8_t family_mask;
    uint8_t auto_cycle_sec;
    uint8_t port_bar_mode;
    uint8_t contrast_mode;
    uint8_t trace_scale_mode;
    uint32_t manual_age_sec;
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
    bool has_contrast_mode;
    uint8_t contrast_mode;
    bool has_trace_scale_mode;
    uint8_t trace_scale_mode;
} jetkvm_screen_deck_update_t;

uint32_t jetkvm_deck_crc32(const void *data, size_t len);
bool jetkvm_deck_nvs_validate(const jetkvm_screen_deck_nvs_t *rec);
void jetkvm_deck_nvs_seal(jetkvm_screen_deck_nvs_t *rec);

uint8_t jetkvm_deck_view_from_slug(const char *slug);
const char *jetkvm_deck_view_slug(uint8_t view_id);
const char *jetkvm_deck_view_label(uint8_t view_id);
uint8_t jetkvm_deck_view_to_native_layout(uint8_t view_id);
uint8_t jetkvm_deck_view_from_native_layout(uint8_t native_layout);
jetkvm_deck_family_t jetkvm_deck_view_family(uint8_t view_id);

const char *jetkvm_deck_port_bar_mode_name(uint8_t mode);
bool jetkvm_deck_port_bar_mode_parse(const char *name, uint8_t *out);
const char *jetkvm_deck_contrast_mode_name(uint8_t mode);
bool jetkvm_deck_contrast_mode_parse(const char *name, uint8_t *out);
const char *jetkvm_deck_trace_scale_mode_name(uint8_t mode);
bool jetkvm_deck_trace_scale_mode_parse(const char *name, uint8_t *out);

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
bool jetkvm_screen_deck_on_remote_native(uint8_t native_layout,
                                         bool activate,
                                         bool force_activate,
                                         bool auto_switch);
bool jetkvm_screen_deck_on_remote_desk_card(bool activate,
                                            bool force_activate,
                                            bool auto_switch);
void jetkvm_screen_deck_note_family_live(jetkvm_deck_family_t family);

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
void jetkvm_screen_deck_set_test_nvs_writer(jetkvm_deck_test_nvs_write_fn_t fn);
bool jetkvm_screen_deck_nvs_dirty_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
