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
#define DECK_CHECKLIST_TOTAL (JETKVM_DECK_VIEW_COUNT + 1U)
#define DECK_OPTIONS_TOTAL 5U
#define DECK_VISIBLE_ROWS 4U
#define DECK_STRIP_CLEAR 34
#define DECK_EDGE_PAD 8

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
static jetkvm_screen_deck_nvs_t s_deck;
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
static uint64_t s_last_manual_ms;
#ifndef ESP_PLATFORM
static jetkvm_deck_test_nvs_write_fn_t s_test_nvs_writer;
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
static uint8_t s_checklist_items[DECK_CHECKLIST_TOTAL];
static uint64_t s_ui_last_input_ms;
static uint64_t s_toast_until_ms;
static uint16_t s_rotation_deg;
static void (*s_view_sync_cb)(uint8_t active_view, bool immediate);

#ifndef JETKVM_DECK_NO_LVGL
static lv_obj_t *s_modal_card;
static lv_obj_t *s_hdr_row;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_badge;
static lv_obj_t *s_rows[DECK_VISIBLE_ROWS];
static lv_obj_t *s_row_left[DECK_VISIBLE_ROWS];
static lv_obj_t *s_row_right[DECK_VISIBLE_ROWS];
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
static void deck_show_toast(const char *msg, uint64_t now_ms);
static void deck_schedule_nvs_save_locked(uint64_t now_ms);
static void deck_spawn_save_worker_if_needed(uint64_t now_ms);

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
        rec->count == 0U || rec->count > JETKVM_DECK_MAX_VIEWS ||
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
        if (v >= JETKVM_DECK_VIEW_COUNT) {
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
    for (uint8_t i = rec->count; i < JETKVM_DECK_MAX_VIEWS; ++i) {
        rec->order[i] = 0U;
    }
    rec->crc32 = jetkvm_deck_crc32(rec, offsetof(jetkvm_screen_deck_nvs_t, crc32));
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

static uint8_t family_bit(jetkvm_deck_family_t fam)
{
    switch (fam) {
    case JETKVM_DECK_FAMILY_MAC:
        return JETKVM_DECK_FAMILY_BIT_MAC;
    case JETKVM_DECK_FAMILY_BAMBU:
        return JETKVM_DECK_FAMILY_BIT_BAMBU;
    case JETKVM_DECK_FAMILY_UNRAID:
        return JETKVM_DECK_FAMILY_BIT_UNRAID;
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
    default:
        *first_out = 0U;
        *last_out = 0U;
        break;
    }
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

static void deck_seed_default_locked(jetkvm_deck_family_t fam, uint8_t preferred_view, bool keep_revision)
{
    uint32_t rev = keep_revision ? s_deck.deck_revision : 0U;
    uint8_t keep_auto_off = keep_revision ? s_deck.auto_switch_off : 0U;
    memset(&s_deck, 0, sizeof(s_deck));
    s_deck.deck_revision = rev;
    s_deck.customized = 0U;
    s_deck.auto_switch_off = keep_auto_off;
    s_deck.port_bar_mode = JETKVM_DECK_PORT_BAR_ALWAYS;
    s_deck.contrast_mode = JETKVM_DECK_CONTRAST_STANDARD;
    s_deck.trace_scale_mode = JETKVM_DECK_TRACE_SCALE_60S;
    s_deck.auto_cycle_sec = 0U;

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
    jetkvm_deck_nvs_seal(&s_deck);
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
    s_last_manual_ms = 0U;
#ifndef ESP_PLATFORM
    s_test_nvs_writer = NULL;
#endif
    deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
    s_ui_cursor = 0U;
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

#ifndef ESP_PLATFORM
void jetkvm_screen_deck_set_test_nvs_writer(jetkvm_deck_test_nvs_write_fn_t fn)
{
    deck_lock();
    s_test_nvs_writer = fn;
    deck_unlock();
}

bool jetkvm_screen_deck_nvs_dirty_for_test(void)
{
    deck_lock();
    bool d = s_nvs_dirty;
    deck_unlock();
    return d;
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
    jetkvm_screen_deck_nvs_t snapshot;
    uint32_t saved_gen = 0U;
    bool have_work = false;
    deck_lock();
    if (s_nvs_dirty && !jetkvm_factory_reset_pending()) {
        jetkvm_deck_nvs_seal(&s_deck);
        snapshot = s_deck;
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
            err = nvs_set_blob(handle, "deck_v1", &snapshot, sizeof(snapshot));
            if (err == ESP_OK) {
                err = nvs_commit(handle);
            }
            nvs_close(handle);
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "deck_v1 save failed: %s", esp_err_to_name(err));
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
    jetkvm_deck_test_nvs_write_fn_t writer = s_test_nvs_writer;
    bool spaced = s_last_nvs_save_ms == 0U ||
                  (now_ms >= s_last_nvs_save_ms &&
                   (now_ms - s_last_nvs_save_ms) >= JETKVM_DECK_NVS_DEBOUNCE_MS);
    if (writer == NULL || !s_nvs_dirty || now_ms < s_nvs_due_ms || !spaced) {
        deck_unlock();
        return;
    }
    jetkvm_deck_nvs_seal(&s_deck);
    jetkvm_screen_deck_nvs_t snapshot = s_deck;
    uint32_t saved_gen = s_nvs_dirty_gen;
    s_nvs_dirty = false;
    s_last_nvs_save_ms = now_ms;
    deck_unlock();

    int rc = writer(&snapshot);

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
            jetkvm_screen_deck_nvs_t saved;
            size_t size = sizeof(saved);
            esp_err_t err = nvs_get_blob(handle, "deck_v1", &saved, &size);
            nvs_close(handle);
            if (err == ESP_OK && size == sizeof(saved) && jetkvm_deck_nvs_validate(&saved)) {
                s_deck = saved;
                s_deck_initialized = true;
            } else if (err != ESP_ERR_NVS_NOT_FOUND) {
                ESP_LOGW(TAG, "invalid saved deck_v1; using defaults");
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
    out->count = s_deck.count;
    memcpy(out->order, s_deck.order, s_deck.count);
    out->enabled_mask = s_deck.enabled_mask;
    out->family_mask = compute_family_mask_locked();
    out->auto_cycle_sec = s_deck.auto_cycle_sec;
    out->port_bar_mode = s_deck.port_bar_mode;
    out->contrast_mode = s_deck.contrast_mode;
    out->trace_scale_mode = s_deck.trace_scale_mode;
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
    if (upd->has_contrast_mode && upd->contrast_mode >= JETKVM_DECK_CONTRAST_MODE_COUNT) {
        return "Invalid contrast option";
    }
    if (upd->has_trace_scale_mode && upd->trace_scale_mode >= JETKVM_DECK_TRACE_SCALE_MODE_COUNT) {
        return "Invalid traceScale option";
    }
    if (upd->has_views) {
        if (upd->count == 0U || upd->count > JETKVM_DECK_MAX_VIEWS) {
            return "views must contain between 1 and 22 unique view slugs";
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
                           upd->has_port_bar_mode || upd->has_contrast_mode ||
                           upd->has_trace_scale_mode;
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
        s_deck.deck_revision++;
    } else {
        uint8_t prev_active = s_deck.order[s_deck.active_slot];
        if (upd->has_views) {
            note_manual_select_locked(0U);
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
        if (upd->has_contrast_mode) {
            s_deck.contrast_mode = upd->contrast_mode;
            s_deck.customized = 1U;
        }
        if (upd->has_trace_scale_mode) {
            s_deck.trace_scale_mode = upd->trace_scale_mode;
            s_deck.customized = 1U;
        }
        s_deck.deck_revision++;
    }

    jetkvm_deck_nvs_seal(&s_deck);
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

static void deck_hide_toast(void);

uint8_t jetkvm_screen_deck_cycle_next(void)
{
    deck_hide_toast();
    deck_lock();
    deck_ensure_init_locked();
    bool had_transient = (s_transient_view != JETKVM_DECK_VIEW_INVALID);
    note_manual_select_locked(0U);
    if (!had_transient && s_deck.count > 1U) {
        s_deck.active_slot = (uint8_t)((s_deck.active_slot + 1U) % s_deck.count);
        jetkvm_deck_nvs_seal(&s_deck);
    }
    uint8_t next_v = s_deck.order[s_deck.active_slot];
    deck_unlock();
    notify_active_view(next_v, true);
    return next_v;
}

uint8_t jetkvm_screen_deck_auto_advance(void)
{
    deck_lock();
    deck_ensure_init_locked();
    if (s_transient_view != JETKVM_DECK_VIEW_INVALID) {
        uint8_t cur = s_transient_view;
        deck_unlock();
        return cur;
    }
    if (s_deck.count > 1U) {
        s_deck.active_slot = (uint8_t)((s_deck.active_slot + 1U) % s_deck.count);
        jetkvm_deck_nvs_seal(&s_deck);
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
    int slot = find_slot_locked(builtin_mode);
    if (slot >= 0 && s_deck.active_slot != (uint8_t)slot) {
        s_deck.active_slot = (uint8_t)slot;
        jetkvm_deck_nvs_seal(&s_deck);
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
    bool save_now = false;

    deck_lock();
    deck_ensure_init_locked();
    s_live_family_mask |= family_bit(fam);

    if (activate && auto_switch) {
        if (s_deck.auto_switch_off == 0U &&
            deck_ui_mode_load() == JETKVM_DECK_UI_CLOSED) {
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
                        jetkvm_deck_nvs_seal(&s_deck);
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
                jetkvm_deck_nvs_seal(&s_deck);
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
                jetkvm_deck_nvs_seal(&s_deck);
                s_remote_view_dirty = true;
                switched = (prev_eff != view_id);
            }
        }
    }
    (void)save_now;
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
    if (activate && auto_switch) {
        if (s_deck.auto_switch_off == 0U &&
            deck_ui_mode_load() == JETKVM_DECK_UI_CLOSED) {
            uint8_t prev_eff = effective_active_view_locked();
            int slot = find_slot_locked(JETKVM_DECK_VIEW_DESK_CARD);
            if (slot >= 0) {
                s_transient_view = JETKVM_DECK_VIEW_INVALID;
                if (prev_eff != JETKVM_DECK_VIEW_DESK_CARD ||
                    s_deck.active_slot != (uint8_t)slot) {
                    s_deck.active_slot = (uint8_t)slot;
                    jetkvm_deck_nvs_seal(&s_deck);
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
            jetkvm_deck_nvs_seal(&s_deck);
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
                jetkvm_deck_nvs_seal(&s_deck);
                s_remote_view_dirty = true;
                switched = (prev_eff != JETKVM_DECK_VIEW_DESK_CARD);
            }
        }
    }
    deck_unlock();
    return switched;
}

static void build_checklist_order_locked(void)
{
    bool added[JETKVM_DECK_VIEW_COUNT] = {false};
    uint8_t out_n = 0U;

    uint8_t active_v = s_deck.order[s_deck.active_slot];
    jetkvm_deck_family_t active_fam = jetkvm_deck_view_family(active_v);
    const jetkvm_deck_family_t fams[3] = {
        JETKVM_DECK_FAMILY_UNRAID,
        JETKVM_DECK_FAMILY_MAC,
        JETKVM_DECK_FAMILY_BAMBU,
    };

    if (active_fam != JETKVM_DECK_FAMILY_NONE) {
        uint8_t f0 = 0U, f1 = 0U;
        family_view_range(active_fam, &f0, &f1);
        for (uint8_t v = f0; v <= f1; ++v) {
            s_checklist_items[out_n++] = v;
            added[v] = true;
        }
    }
    for (size_t fi = 0U; fi < 3U; ++fi) {
        if ((s_live_family_mask & family_bit(fams[fi])) == 0U) {
            continue;
        }
        uint8_t f0 = 0U, f1 = 0U;
        family_view_range(fams[fi], &f0, &f1);
        for (uint8_t v = f0; v <= f1; ++v) {
            if (!added[v]) {
                s_checklist_items[out_n++] = v;
                added[v] = true;
            }
        }
    }
    for (uint8_t b = 0U; b <= JETKVM_DECK_VIEW_DESK_CARD; ++b) {
        if (!added[b]) {
            s_checklist_items[out_n++] = b;
            added[b] = true;
        }
    }
    for (uint8_t v = 0U; v < JETKVM_DECK_VIEW_COUNT; ++v) {
        if (!added[v]) {
            s_checklist_items[out_n++] = v;
            added[v] = true;
        }
    }
    s_checklist_items[out_n] = JETKVM_DECK_VIEW_COUNT;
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
    return deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED || s_toast_until_ms > 0U;
}

uint8_t jetkvm_screen_deck_ui_cursor(void)
{
    return s_ui_cursor;
}

void jetkvm_screen_deck_close(void)
{
    deck_ui_mode_store(JETKVM_DECK_UI_CLOSED);
    s_ui_cursor = 0U;
    deck_hide_toast();
    deck_ui_refresh();
}

static uint8_t next_auto_cycle_value(uint8_t cur)
{
    if (cur == 0U) return 10U;
    if (cur == 10U) return 30U;
    if (cur == 30U) return 60U;
    return 0U;
}

bool jetkvm_screen_deck_hold_bottom(uint64_t now_ms)
{
    s_ui_last_input_ms = now_ms;
    deck_hide_toast();
    jetkvm_deck_ui_mode_t mode = deck_ui_mode_load();
    if (mode == JETKVM_DECK_UI_CLOSED) {
        deck_lock();
        note_manual_select_locked(now_ms);
        deck_unlock();
        deck_ui_mode_store(JETKVM_DECK_UI_QUICK);
        s_ui_cursor = 0U;
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_QUICK) {
        if (s_ui_cursor == 0U) {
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
                jetkvm_deck_nvs_seal(&s_deck);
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
            char msg[32];
            (void)snprintf(msg, sizeof(msg), "Hidden (%u in deck)", (unsigned)left_count);
            deck_show_toast(msg, now_ms);
            deck_ui_refresh();
            return true;
        }
        if (s_ui_cursor == 1U) {
            uint8_t cnt = 0U;
            deck_lock();
            deck_ensure_init_locked();
            cnt = s_deck.count;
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
            deck_ui_mode_store(JETKVM_DECK_UI_OPTIONS);
            s_ui_cursor = 0U;
            deck_ui_refresh();
            return true;
        }
        deck_lock();
        deck_ensure_init_locked();
        build_checklist_order_locked();
        deck_unlock();
        deck_ui_mode_store(JETKVM_DECK_UI_ALL_VIEWS);
        s_ui_cursor = 0U;
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_REORDER) {
        uint8_t slot = 0U, cnt = 1U;
        deck_lock();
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
        uint8_t cur_v = 0U;
        deck_lock();
        deck_ensure_init_locked();
        if (s_ui_cursor == 0U) {
            s_deck.port_bar_mode = (uint8_t)((s_deck.port_bar_mode + 1U) % JETKVM_DECK_PORT_BAR_MODE_COUNT);
        } else if (s_ui_cursor == 1U) {
            s_deck.auto_cycle_sec = next_auto_cycle_value(s_deck.auto_cycle_sec);
        } else if (s_ui_cursor == 2U) {
            s_deck.trace_scale_mode = (uint8_t)((s_deck.trace_scale_mode + 1U) % JETKVM_DECK_TRACE_SCALE_MODE_COUNT);
        } else if (s_ui_cursor == 3U) {
            s_deck.contrast_mode = (uint8_t)((s_deck.contrast_mode + 1U) % JETKVM_DECK_CONTRAST_MODE_COUNT);
        } else {
            s_deck.auto_switch_off = s_deck.auto_switch_off == 0U ? 1U : 0U;
            if (s_deck.auto_switch_off != 0U) {
                s_transient_view = JETKVM_DECK_VIEW_INVALID;
            }
        }
        s_deck.customized = 1U;
        s_deck.deck_revision++;
        jetkvm_deck_nvs_seal(&s_deck);
        deck_schedule_nvs_save_locked(now_ms);
        cur_v = effective_active_view_locked();
        deck_unlock();
        notify_active_view(cur_v, true);
        deck_ui_refresh();
        return true;
    }

    if (mode == JETKVM_DECK_UI_ALL_VIEWS) {
        uint8_t target = s_checklist_items[s_ui_cursor % DECK_CHECKLIST_TOTAL];
        if (target >= JETKVM_DECK_VIEW_COUNT) {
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
            jetkvm_deck_nvs_seal(&s_deck);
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
                jetkvm_deck_nvs_seal(&s_deck);
                deck_schedule_nvs_save_locked(now_ms);
            }
        } else if (s_deck.count < JETKVM_DECK_MAX_VIEWS) {
            s_deck.order[s_deck.count++] = target;
            s_deck.enabled_mask |= (1UL << target);
            s_deck.customized = 1U;
            s_deck.deck_revision++;
            jetkvm_deck_nvs_seal(&s_deck);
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
        s_ui_cursor = (uint8_t)((s_ui_cursor + 1U) % DECK_VISIBLE_ROWS);
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_OPTIONS) {
        s_ui_cursor = (uint8_t)((s_ui_cursor + 1U) % DECK_OPTIONS_TOTAL);
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_ALL_VIEWS) {
        s_ui_cursor = (uint8_t)((s_ui_cursor + 1U) % DECK_CHECKLIST_TOTAL);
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
            s_deck.customized = 1U;
            s_deck.deck_revision++;
            jetkvm_deck_nvs_seal(&s_deck);
            deck_schedule_nvs_save_locked(now_ms);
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
    if (mode == JETKVM_DECK_UI_OPTIONS) {
        deck_ui_mode_store(JETKVM_DECK_UI_QUICK);
        s_ui_cursor = 2U;
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_ALL_VIEWS) {
        deck_ui_mode_store(JETKVM_DECK_UI_QUICK);
        s_ui_cursor = 3U;
        deck_ui_refresh();
        return true;
    }
    if (mode == JETKVM_DECK_UI_REORDER) {
        uint8_t slot = 0U, cnt = 1U;
        deck_lock();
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
    deck_lock();
    if (s_remote_view_dirty) {
        s_remote_view_dirty = false;
        remote_dirty = true;
        active_v = effective_active_view_locked();
    }
    deck_unlock();

    bool busy = __atomic_load_n(&s_kvm_busy, __ATOMIC_ACQUIRE);
    if (remote_dirty) {
        notify_active_view(active_v, !busy);
        if (deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED) {
            deck_ui_refresh();
        }
    }

    if (deck_ui_mode_load() != JETKVM_DECK_UI_CLOSED && s_ui_last_input_ms > 0U &&
        now_ms > s_ui_last_input_ms &&
        (now_ms - s_ui_last_input_ms) >= JETKVM_DECK_IDLE_CLOSE_MS) {
        jetkvm_screen_deck_close();
    }

    if (s_toast_until_ms > 0U && now_ms >= s_toast_until_ms) {
        s_toast_until_ms = 0U;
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
static void deck_hide_toast(void) { s_toast_until_ms = 0U; }
static void deck_show_toast(const char *msg, uint64_t now_ms)
{
    (void)msg;
    s_toast_until_ms = now_ms + DECK_TOAST_DURATION_MS;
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
    lv_obj_set_style_pad_top(s_modal_card, 7, 0);
    lv_obj_set_style_pad_bottom(s_modal_card, 7, 0);
    lv_obj_set_style_pad_row(s_modal_card, 4, 0);
    lv_obj_set_flex_flow(s_modal_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_modal_card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_add_flag(s_modal_card, LV_OBJ_FLAG_HIDDEN);

    s_hdr_row = make_clean_box(s_modal_card);
    lv_obj_set_size(s_hdr_row, LV_PCT(100), 20);
    lv_obj_set_flex_flow(s_hdr_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_hdr_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_hdr_row, 6, 0);

    s_hdr_title = lv_label_create(s_hdr_row);
    lv_obj_set_flex_grow(s_hdr_title, 1);
    lv_obj_set_size(s_hdr_title, 0, 18);
    lv_label_set_long_mode(s_hdr_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_hdr_title, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_hdr_title, lv_color_hex(0x38bdf8), 0);
    lv_label_set_text(s_hdr_title, "Deck");

    s_hdr_badge = lv_label_create(s_hdr_row);
    lv_obj_set_style_text_font(s_hdr_badge, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_hdr_badge, lv_color_hex(0x94a3b8), 0);
    lv_label_set_text(s_hdr_badge, "1/4");

    for (size_t i = 0U; i < DECK_VISIBLE_ROWS; ++i) {
        lv_obj_t *row = make_clean_box(s_modal_card);
        lv_obj_set_size(row, LV_PCT(100), 34);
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
        lv_obj_set_size(left, 0, 18);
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
    lv_obj_set_size(s_reorder_top_label, 0, 18);
    lv_label_set_long_mode(s_reorder_top_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_reorder_top_label, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_font(s_reorder_top_label, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_reorder_top_label, lv_color_hex(0x38bdf8), 0);
    lv_label_set_text(s_reorder_top_label, "");

    s_reorder_top_badge = lv_label_create(s_reorder_top_pill);
    lv_obj_set_height(s_reorder_top_badge, 18);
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
    lv_obj_set_style_text_font(s_reorder_bot_label, &ui_font_font_book16, 0);
    lv_obj_set_style_text_color(s_reorder_bot_label, lv_color_hex(0xe2e8f0), 0);
    lv_label_set_text(s_reorder_bot_label, "Tap: Shift   Top: Done");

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
    lv_obj_set_style_bg_color(s_rows[idx],
                              lv_color_hex(focused ? 0x1d4ed8U : 0x162133U), 0);
    lv_obj_set_style_text_color(s_row_left[idx],
                                lv_color_hex(muted && !focused ? 0x64748bU : 0xf8fafcU), 0);
    lv_obj_set_style_text_color(s_row_right[idx],
                                lv_color_hex(focused ? 0xe0f2feU : right_hex), 0);
}

static void deck_hide_toast(void)
{
    s_toast_until_ms = 0U;
    if (s_toast_box != NULL) {
        lv_obj_add_flag(s_toast_box, LV_OBJ_FLAG_HIDDEN);
    }
}

static void deck_show_toast(const char *msg, uint64_t now_ms)
{
    s_toast_until_ms = now_ms + DECK_TOAST_DURATION_MS;
    if (s_toast_box == NULL) {
        return;
    }
    jetkvm_screen_rect_t box = deck_safe_rect(s_rotation_deg);
    lv_obj_set_pos(s_toast_box, box.x + 8, box.y + box.h - 32);
    lv_obj_set_size(s_toast_box, box.w - 16, 26);
    lv_label_set_text(s_toast_label, msg != NULL ? msg : "");
    lv_obj_remove_flag(s_toast_box, LV_OBJ_FLAG_HIDDEN);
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
    if (s_toast_box != NULL) {
        lv_obj_set_pos(s_toast_box, box.x + 8, box.y + box.h - 32);
        lv_obj_set_size(s_toast_box, box.w - 16, 26);
    }

    jetkvm_deck_ui_mode_t mode = deck_ui_mode_load();
    if (mode == JETKVM_DECK_UI_CLOSED) {
        lv_obj_add_flag(s_modal_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_reorder_frame, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    jetkvm_screen_deck_snapshot_t snap;
    jetkvm_screen_deck_get_snapshot(&snap);
    uint8_t active_v = snap.order[snap.active_slot];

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
                       (unsigned)(snap.active_slot + 1U), (unsigned)snap.count);
        lv_label_set_text(s_hdr_badge, badge);

        bool only_one = snap.count <= 1U;
        char slot_tag[16], all_tag[16];
        (void)snprintf(slot_tag, sizeof(slot_tag), only_one ? "--" : "#%u/%u",
                       (unsigned)(snap.active_slot + 1U), (unsigned)snap.count);
        (void)snprintf(all_tag, sizeof(all_tag), "%u/22", (unsigned)snap.count);

        lv_label_set_text(s_row_left[0], "Hide view");
        lv_label_set_text(s_row_right[0], only_one ? "Keep 1" : "Hold");
        style_row(0, s_ui_cursor == 0U, only_one, only_one ? 0x64748bU : 0xfca5a5U);

        lv_label_set_text(s_row_left[1], "Move slot");
        lv_label_set_text(s_row_right[1], slot_tag);
        style_row(1, s_ui_cursor == 1U, only_one, only_one ? 0x64748bU : 0x38bdf8U);

        lv_label_set_text(s_row_left[2], "View options");
        lv_label_set_text(s_row_right[2], "Edit");
        style_row(2, s_ui_cursor == 2U, false, 0x93c5fdU);

        lv_label_set_text(s_row_left[3], "All dashboards");
        lv_label_set_text(s_row_right[3], all_tag);
        style_row(3, s_ui_cursor == 3U, false, 0x4ade80U);
        return;
    }

    if (mode == JETKVM_DECK_UI_OPTIONS) {
        lv_label_set_text(s_hdr_title, "View Options");
        (void)snprintf(badge, sizeof(badge), "%u/%u",
                       (unsigned)(s_ui_cursor + 1U), (unsigned)DECK_OPTIONS_TOTAL);
        lv_label_set_text(s_hdr_badge, badge);

        const char *pb = snap.port_bar_mode == JETKVM_DECK_PORT_BAR_AUTO ? "Auto" :
                         snap.port_bar_mode == JETKVM_DECK_PORT_BAR_HIDDEN ? "Off" : "Always";
        char cyc[12];
        if (snap.auto_cycle_sec == 0U) {
            (void)snprintf(cyc, sizeof(cyc), "Off");
        } else {
            (void)snprintf(cyc, sizeof(cyc), "%us", (unsigned)snap.auto_cycle_sec);
        }
        const char *sc = snap.trace_scale_mode == JETKVM_DECK_TRACE_SCALE_PEAK ? "Peak" : "60s";
        const char *ct = snap.contrast_mode == JETKVM_DECK_CONTRAST_HIGH ? "High" :
                         snap.contrast_mode == JETKVM_DECK_CONTRAST_NIGHT ? "Night" : "Std";
        const char *asw = snap.auto_switch ? "On" : "Off";

        const char *opt_left[DECK_OPTIONS_TOTAL] = {
            "Port Bar", "Auto-Cycle", "Trace Scale", "Contrast", "Auto-Switch"
        };
        const char *opt_right[DECK_OPTIONS_TOTAL] = { pb, cyc, sc, ct, asw };
        unsigned start = 0U;
        if (s_ui_cursor >= DECK_VISIBLE_ROWS) {
            start = (unsigned)(s_ui_cursor - (DECK_VISIBLE_ROWS - 1U));
        }
        if (start + DECK_VISIBLE_ROWS > DECK_OPTIONS_TOTAL) {
            start = DECK_OPTIONS_TOTAL - DECK_VISIBLE_ROWS;
        }
        for (size_t r = 0U; r < DECK_VISIBLE_ROWS; ++r) {
            unsigned idx = start + (unsigned)r;
            uint32_t rcol = (idx == 4U) ? (snap.auto_switch ? 0x4ade80U : 0x64748bU) : 0x38bdf8U;
            lv_label_set_text(s_row_left[r], opt_left[idx]);
            lv_label_set_text(s_row_right[r], opt_right[idx]);
            style_row(r, idx == (unsigned)s_ui_cursor, idx == 4U && !snap.auto_switch, rcol);
        }
        return;
    }

    if (mode == JETKVM_DECK_UI_ALL_VIEWS) {
        lv_label_set_text(s_hdr_title, "All Views");
        (void)snprintf(badge, sizeof(badge), "%u/%u",
                       (unsigned)(s_ui_cursor + 1U), (unsigned)DECK_CHECKLIST_TOTAL);
        lv_label_set_text(s_hdr_badge, badge);

        unsigned start = 0U;
        if (s_ui_cursor >= DECK_VISIBLE_ROWS) {
            start = (unsigned)(s_ui_cursor - (DECK_VISIBLE_ROWS - 1U));
        }
        if (start + DECK_VISIBLE_ROWS > DECK_CHECKLIST_TOTAL) {
            start = DECK_CHECKLIST_TOTAL - DECK_VISIBLE_ROWS;
        }

        for (size_t r = 0U; r < DECK_VISIBLE_ROWS; ++r) {
            unsigned idx = start + (unsigned)r;
            bool focused = idx == (unsigned)s_ui_cursor;
            uint8_t item = s_checklist_items[idx];
            if (item >= JETKVM_DECK_VIEW_COUNT) {
                lv_label_set_text(s_row_left[r], "Reset defaults");
                lv_label_set_text(s_row_right[r], "Hold");
                style_row(r, focused, false, 0xfbbf24U);
                continue;
            }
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
    }
}

#endif
