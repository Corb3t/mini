#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "jetkvm_screen_deck.h"
#include "jetkvm_screen_mac_faces.h"

static uint8_t s_last_synced_view = JETKVM_DECK_VIEW_INVALID;
static bool s_last_synced_immediate;
static unsigned s_sync_calls;

static void on_sync(uint8_t view_id, bool immediate)
{
    s_last_synced_view = view_id;
    s_last_synced_immediate = immediate;
    ++s_sync_calls;
}

static void test_nvs_crc_and_validation(void)
{
    jetkvm_screen_deck_nvs_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.customized = 1U;
    rec.count = 3U;
    rec.active_slot = 1U;
    rec.order[0] = JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY;
    rec.order[1] = JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE;
    rec.order[2] = JETKVM_DECK_VIEW_OVERVIEW;
    rec.enabled_mask = (1UL << JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY) |
                       (1UL << JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE) |
                       (1UL << JETKVM_DECK_VIEW_OVERVIEW);
    rec.deck_revision = 7U;
    jetkvm_deck_nvs_seal(&rec);
    assert(jetkvm_deck_nvs_validate(&rec));

    jetkvm_screen_deck_nvs_t bad = rec;
    bad.crc32 ^= 1UL;
    assert(!jetkvm_deck_nvs_validate(&bad));

    bad = rec;
    bad.active_slot = 3U;
    jetkvm_deck_nvs_seal(&bad);
    assert(!jetkvm_deck_nvs_validate(&bad));

    bad = rec;
    bad.order[2] = JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY;
    jetkvm_deck_nvs_seal(&bad);
    assert(!jetkvm_deck_nvs_validate(&bad));

    bad = rec;
    bad.auto_cycle_sec = 15U;
    jetkvm_deck_nvs_seal(&bad);
    assert(!jetkvm_deck_nvs_validate(&bad));

    jetkvm_screen_deck_nvs_v2_t v2;
    memset(&v2, 0, sizeof(v2));
    v2.customized = 1U;
    v2.count = 3U;
    v2.active_slot = 1U;
    v2.order[0] = JETKVM_DECK_VIEW_METICULOUS_MACHINE;
    v2.order[1] = JETKVM_DECK_VIEW_MAC_PULSE;
    v2.order[2] = JETKVM_DECK_VIEW_HOME_NET_OVERVIEW;
    v2.enabled_mask = (1UL << JETKVM_DECK_VIEW_METICULOUS_MACHINE) |
                      (1UL << JETKVM_DECK_VIEW_MAC_PULSE) |
                      (1UL << JETKVM_DECK_VIEW_HOME_NET_OVERVIEW);
    v2.themes[JETKVM_DECK_VIEW_MAC_PULSE] = JETKVM_DECK_THEME_CYBERPUNK;
    v2.themes[JETKVM_DECK_VIEW_METICULOUS_MACHINE] = JETKVM_DECK_THEME_METICULOUS;
    v2.port_bar_style = JETKVM_DECK_PORT_STYLE_SMART_ALERT;
    v2.trace_range_mode = JETKVM_DECK_TRACE_RANGE_30S;
    v2.default_theme = JETKVM_DECK_THEME_SWIFTUI;
    v2.deck_revision = 12U;
    jetkvm_deck_nvs_v2_seal(&v2);
    assert(jetkvm_deck_nvs_v2_validate(&v2));

    jetkvm_screen_deck_nvs_v2_t bad_v2 = v2;
    bad_v2.crc32 ^= 0x80UL;
    assert(!jetkvm_deck_nvs_v2_validate(&bad_v2));

    bad_v2 = v2;
    bad_v2.themes[0] = JETKVM_DECK_THEME_COUNT;
    jetkvm_deck_nvs_v2_seal(&bad_v2);
    assert(!jetkvm_deck_nvs_v2_validate(&bad_v2));

    jetkvm_screen_deck_nvs_t proj;
    jetkvm_deck_nvs_v2_to_v1(&v2, &proj);
    assert(jetkvm_deck_nvs_validate(&proj));
    assert(proj.count == 1U);
    assert(proj.order[0] == JETKVM_DECK_VIEW_MAC_PULSE);
    assert(proj.deck_revision == 12U);

    assert(jetkvm_screen_deck_load_records_for_test(&rec, &v2));
    jetkvm_screen_deck_snapshot_t snap;
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.revision == 12U);
    assert(snap.themes[JETKVM_DECK_VIEW_MAC_PULSE] == JETKVM_DECK_THEME_CYBERPUNK);
    assert(snap.port_bar_style == JETKVM_DECK_PORT_STYLE_SMART_ALERT);

    rec.deck_revision = 20U;
    jetkvm_deck_nvs_seal(&rec);
    assert(jetkvm_screen_deck_load_records_for_test(&rec, &v2));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.revision == 20U);
    assert(snap.count == 3U);
    assert(snap.order[0] == JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY);

    assert(jetkvm_screen_deck_load_records_for_test(&rec, &bad_v2));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.revision == 20U);

    assert(!jetkvm_screen_deck_load_records_for_test(&bad, &bad_v2));
}

static void test_two_button_state_machine(void)
{
    jetkvm_screen_deck_reset_memory();
    jetkvm_screen_deck_set_view_sync_cb(on_sync);

    assert(jetkvm_screen_deck_on_remote_native(JETKVM_UNRAID_FACE_ARRAY_BAY, true, false, false));
    jetkvm_screen_deck_snapshot_t snap;
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(!snap.customized);
    assert(snap.count == 9U);
    assert(snap.order[snap.active_slot] == JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY);
    assert(snap.family_mask == JETKVM_DECK_FAMILY_BIT_UNRAID);

    assert(jetkvm_screen_deck_hold_bottom(1000ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_QUICK);
    assert(jetkvm_screen_deck_ui_cursor() == 0U);

    assert(jetkvm_screen_deck_hold_bottom(1800ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_THEME);
    uint32_t rev_before_preview = snap.revision;
    assert(jetkvm_screen_deck_tap_bottom(1900ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.preview_active);
    assert(snap.active_theme == JETKVM_DECK_THEME_SWIFTUI);
    assert(snap.revision == rev_before_preview);
    assert(!jetkvm_screen_deck_nvs_dirty_for_test());

    assert(jetkvm_screen_deck_tap_top(2000ULL));
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(!snap.preview_active);
    assert(snap.active_theme == JETKVM_DECK_THEME_CLASSIC);
    assert(snap.revision == rev_before_preview);
    assert(!jetkvm_screen_deck_nvs_dirty_for_test());

    assert(jetkvm_screen_deck_hold_bottom(2100ULL));
    assert(jetkvm_screen_deck_hold_bottom(2200ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_THEME);
    assert(jetkvm_screen_deck_tap_bottom(2300ULL));
    assert(jetkvm_screen_deck_tap_bottom(2400ULL));
    jetkvm_screen_deck_tick(2400ULL + JETKVM_DECK_IDLE_CLOSE_MS + 10ULL);
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.active_theme == JETKVM_DECK_THEME_CLASSIC);
    assert(!jetkvm_screen_deck_nvs_dirty_for_test());

    assert(jetkvm_screen_deck_hold_bottom(20000ULL));
    assert(jetkvm_screen_deck_hold_bottom(20100ULL));
    assert(jetkvm_screen_deck_tap_bottom(20200ULL));
    assert(jetkvm_screen_deck_tap_bottom(20300ULL));
    assert(jetkvm_screen_deck_tap_bottom(20400ULL));
    assert(jetkvm_screen_deck_hold_bottom(20500ULL));
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.customized);
    assert(snap.active_theme == JETKVM_DECK_THEME_CYBERPUNK);
    assert(snap.themes[JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY] == JETKVM_DECK_THEME_CYBERPUNK);

    assert(jetkvm_screen_deck_hold_bottom(21000ULL));
    assert(jetkvm_screen_deck_tap_bottom(21100ULL));
    assert(jetkvm_screen_deck_tap_bottom(21200ULL));
    assert(jetkvm_screen_deck_ui_cursor() == 2U);
    assert(jetkvm_screen_deck_hold_bottom(21800ULL));
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.count == 8U);
    assert((snap.enabled_mask & (1UL << JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY)) == 0U);
    assert(snap.themes[JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY] == JETKVM_DECK_THEME_CYBERPUNK);
    assert(snap.order[0] == JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL);

    uint32_t rev_before_reorder = snap.revision;
    assert(jetkvm_screen_deck_hold_bottom(22500ULL));
    assert(jetkvm_screen_deck_tap_bottom(22600ULL));
    assert(jetkvm_screen_deck_ui_cursor() == 1U);
    assert(jetkvm_screen_deck_hold_bottom(23400ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_REORDER);

    assert(jetkvm_screen_deck_tap_bottom(23500ULL));
    assert(jetkvm_screen_deck_tap_bottom(23600ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.revision == rev_before_reorder);
    assert(jetkvm_screen_deck_tap_top(23700ULL));
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.revision == rev_before_reorder + 1U);
    assert(snap.active_slot == 2U);
    assert(snap.order[2] == JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL);

    assert(!jetkvm_screen_deck_on_remote_native(JETKVM_UNRAID_FACE_ARRAY_BAY, true, false, false));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.order[snap.active_slot] == JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL);

    assert(jetkvm_screen_deck_hold_bottom(24000ULL));
    for (int i = 0; i < 4; ++i) {
        assert(jetkvm_screen_deck_tap_bottom(24100ULL + (uint64_t)i * 50ULL));
    }
    assert(jetkvm_screen_deck_ui_cursor() == 4U);
    assert(jetkvm_screen_deck_hold_bottom(25000ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_OPTIONS);

    for (int i = 0; i < 4; ++i) {
        assert(jetkvm_screen_deck_tap_bottom(25100ULL + (uint64_t)i * 50ULL));
    }
    assert(jetkvm_screen_deck_ui_cursor() == 4U);
    assert(jetkvm_screen_deck_hold_bottom(25500ULL));
    assert(jetkvm_screen_deck_tap_bottom(25600ULL));
    assert(jetkvm_screen_deck_hold_bottom(25700ULL));
    assert(jetkvm_screen_deck_tap_bottom(25800ULL));
    assert(jetkvm_screen_deck_hold_bottom(25900ULL));
    assert(jetkvm_screen_deck_tap_bottom(26000ULL));
    assert(jetkvm_screen_deck_hold_bottom(26100ULL));
    assert(jetkvm_screen_deck_tap_bottom(26200ULL));
    assert(jetkvm_screen_deck_hold_bottom(26300ULL));
    assert(jetkvm_screen_deck_tap_bottom(26400ULL));
    assert(jetkvm_screen_deck_hold_bottom(26500ULL));
    assert(jetkvm_screen_deck_tap_bottom(26600ULL));
    assert(jetkvm_screen_deck_hold_bottom(26700ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.port_bar_style == JETKVM_DECK_PORT_STYLE_TWIN_PORTS);
    assert(snap.port_bar_mode == JETKVM_DECK_PORT_BAR_AUTO);
    assert(snap.auto_cycle_sec == 10U);
    assert(snap.trace_range_mode == JETKVM_DECK_TRACE_RANGE_30S);
    assert(snap.trace_scale_mode == JETKVM_DECK_TRACE_SCALE_PEAK);
    assert(snap.contrast_mode == JETKVM_DECK_CONTRAST_HIGH);
    assert(!snap.auto_switch);

    assert(jetkvm_screen_deck_hold_bottom(26800ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.auto_switch);

    assert(jetkvm_screen_deck_tap_top(26900ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_QUICK);
    assert(jetkvm_screen_deck_ui_cursor() == 4U);
    for (int i = 0; i < 4; ++i) {
        assert(jetkvm_screen_deck_tap_bottom(27000ULL + (uint64_t)i * 20ULL));
    }
    assert(jetkvm_screen_deck_ui_cursor() == 3U);
    assert(jetkvm_screen_deck_hold_bottom(27500ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_ALL_VIEWS);

    for (int i = 0; i < 3; ++i) {
        assert(jetkvm_screen_deck_tap_bottom(27600ULL + (uint64_t)i * 20ULL));
    }
    assert(jetkvm_screen_deck_hold_bottom(27800ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_CATEGORY_VIEWS);
    assert(jetkvm_screen_deck_hold_bottom(28000ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert((snap.enabled_mask & (1UL << JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY)) != 0U);
    assert(snap.themes[JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY] == JETKVM_DECK_THEME_CYBERPUNK);

    assert(jetkvm_screen_deck_tap_top(28100ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_ALL_VIEWS);
    for (int i = 0; i < 3; ++i) {
        assert(jetkvm_screen_deck_tap_bottom(28200ULL + (uint64_t)i * 20ULL));
    }
    assert(jetkvm_screen_deck_ui_cursor() == 6U);
    assert(jetkvm_screen_deck_hold_bottom(28400ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_CONFIRM_RESET);
    assert(jetkvm_screen_deck_ui_cursor() == 0U);
    assert(jetkvm_screen_deck_hold_bottom(28500ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_ALL_VIEWS);
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.customized);

    assert(jetkvm_screen_deck_hold_bottom(28600ULL));
    assert(jetkvm_screen_deck_tap_bottom(28700ULL));
    assert(jetkvm_screen_deck_ui_cursor() == 1U);
    assert(jetkvm_screen_deck_hold_bottom(28800ULL));
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(!snap.customized);
}

static void test_reorder_wraparound_and_all_30_views(void)
{
    jetkvm_screen_deck_reset_memory();
    jetkvm_screen_deck_update_t upd;
    memset(&upd, 0, sizeof(upd));
    upd.has_views = true;
    upd.count = 4U;
    upd.views[0] = JETKVM_DECK_VIEW_OVERVIEW;
    upd.views[1] = JETKVM_DECK_VIEW_MAC_PULSE;
    upd.views[2] = JETKVM_DECK_VIEW_HOME_NET_OVERVIEW;
    upd.views[3] = JETKVM_DECK_VIEW_METICULOUS_MACHINE;
    upd.has_active_view = true;
    upd.active_view = JETKVM_DECK_VIEW_METICULOUS_MACHINE;

    jetkvm_screen_deck_snapshot_t snap;
    assert(jetkvm_screen_deck_apply_update(&upd, NULL, &snap) == NULL);
    assert(snap.active_slot == 3U);
    assert(snap.active_theme == JETKVM_DECK_THEME_METICULOUS);
    assert((snap.family_mask & JETKVM_DECK_FAMILY_BIT_NETWORK) != 0U);
    assert((snap.family_mask & JETKVM_DECK_FAMILY_BIT_METICULOUS) != 0U);

    assert(jetkvm_screen_deck_hold_bottom(1000ULL));
    assert(jetkvm_screen_deck_tap_bottom(1100ULL));
    assert(jetkvm_screen_deck_hold_bottom(1200ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_REORDER);
    assert(jetkvm_screen_deck_tap_bottom(1300ULL));
    assert(jetkvm_screen_deck_hold_bottom(1400ULL));
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.active_slot == 0U);
    assert(snap.order[0] == JETKVM_DECK_VIEW_METICULOUS_MACHINE);
    assert(snap.order[1] == JETKVM_DECK_VIEW_OVERVIEW);
    assert(snap.order[2] == JETKVM_DECK_VIEW_MAC_PULSE);
    assert(snap.order[3] == JETKVM_DECK_VIEW_HOME_NET_OVERVIEW);

    memset(&upd, 0, sizeof(upd));
    upd.has_views = true;
    upd.count = JETKVM_DECK_VIEW_COUNT;
    for (uint8_t i = 0U; i < JETKVM_DECK_VIEW_COUNT; ++i) {
        upd.views[i] = i;
    }
    assert(jetkvm_screen_deck_apply_update(&upd, NULL, &snap) == NULL);
    assert(snap.count == JETKVM_DECK_VIEW_COUNT);
}

static void test_update_and_min_one_guard(void)
{
    jetkvm_screen_deck_reset_memory();
    jetkvm_screen_deck_update_t upd;
    memset(&upd, 0, sizeof(upd));
    upd.has_views = true;
    upd.count = 2U;
    upd.views[0] = JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY;
    upd.views[1] = JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE;
    upd.has_active_view = true;
    upd.active_view = JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY;
    upd.theme_patch_mask = (1UL << JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY);
    upd.theme_patch[JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY] = JETKVM_DECK_THEME_BLUEPRINT;

    bool conflict = false;
    jetkvm_screen_deck_snapshot_t snap;
    const char *err = jetkvm_screen_deck_apply_update(&upd, &conflict, &snap);
    assert(err == NULL && !conflict);
    assert(snap.count == 2U);
    assert(snap.themes[JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY] == JETKVM_DECK_THEME_BLUEPRINT);
    assert(snap.family_mask == (JETKVM_DECK_FAMILY_BIT_UNRAID | JETKVM_DECK_FAMILY_BIT_BAMBU));

    jetkvm_screen_deck_update_t legacy_upd;
    memset(&legacy_upd, 0, sizeof(legacy_upd));
    legacy_upd.has_port_bar_mode = true;
    legacy_upd.port_bar_mode = JETKVM_DECK_PORT_BAR_HIDDEN;
    assert(jetkvm_screen_deck_apply_update(&legacy_upd, &conflict, &snap) == NULL);
    assert(snap.themes[JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY] == JETKVM_DECK_THEME_BLUEPRINT);

    upd.has_expected_revision = true;
    upd.expected_revision = snap.revision + 99U;
    err = jetkvm_screen_deck_apply_update(&upd, &conflict, &snap);
    assert(err != NULL && conflict);

    assert(jetkvm_screen_deck_hold_bottom(1000ULL));
    assert(jetkvm_screen_deck_tap_bottom(1100ULL));
    assert(jetkvm_screen_deck_tap_bottom(1200ULL));
    assert(jetkvm_screen_deck_hold_bottom(1800ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.count == 1U);
    assert(snap.order[0] == JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE);

    assert(jetkvm_screen_deck_hold_bottom(2500ULL));
    assert(jetkvm_screen_deck_tap_bottom(2600ULL));
    assert(jetkvm_screen_deck_tap_bottom(2700ULL));
    assert(jetkvm_screen_deck_hold_bottom(3300ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.count == 1U);
    assert(snap.order[0] == JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE);
    jetkvm_screen_deck_close();
}

static void test_passive_push_and_kvm_busy_deferral(void)
{
    jetkvm_screen_deck_reset_memory();
    jetkvm_screen_deck_set_view_sync_cb(on_sync);
    s_sync_calls = 0U;

    assert(!jetkvm_screen_deck_on_remote_native(JETKVM_UNRAID_FACE_ARRAY_BAY, false, false, false));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_OVERVIEW);
    jetkvm_screen_deck_tick(2000ULL);
    assert(s_sync_calls == 0U);

    jetkvm_screen_deck_set_kvm_busy(true);
    assert(jetkvm_screen_deck_on_remote_native(JETKVM_UNRAID_FACE_ARRAY_BAY, true, false, false));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY);
    jetkvm_screen_deck_tick(2100ULL);
    assert(s_sync_calls == 1U);
    assert(s_last_synced_view == JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY);
    assert(!s_last_synced_immediate);

    jetkvm_screen_deck_set_kvm_busy(false);

    jetkvm_screen_deck_reset_memory();
    assert(jetkvm_screen_deck_on_remote_desk_card(true, false, false));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_DESK_CARD);
    assert(!jetkvm_screen_deck_on_remote_native(JETKVM_UNRAID_FACE_ARRAY_BAY, false, false, false));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_DESK_CARD);

    jetkvm_screen_deck_update_t switch_only;
    memset(&switch_only, 0, sizeof(switch_only));
    switch_only.has_active_view = true;
    switch_only.active_view = JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL;
    jetkvm_screen_deck_snapshot_t snap;
    assert(jetkvm_screen_deck_apply_update(&switch_only, NULL, &snap) == NULL);
    assert(!snap.customized);
    assert(snap.order[snap.active_slot] == JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL);
}

static void test_activity_auto_switch_and_events(void)
{
    jetkvm_screen_deck_reset_memory();
    jetkvm_screen_deck_set_view_sync_cb(on_sync);

    jetkvm_screen_deck_snapshot_t snap;
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.auto_switch);
    assert(snap.manual_age_sec == UINT32_MAX);

    assert(jetkvm_screen_deck_on_remote_native(JETKVM_MAC_FACE_MOSAIC, true, false, false));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_MAC_MOSAIC);

    assert(jetkvm_screen_deck_on_remote_native(JETKVM_BAMBU_FACE_BUILD_PLATE, true, false, true));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE);
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(!snap.customized);
    assert(snap.active_view == JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE);
    assert(snap.order[0] == JETKVM_DECK_VIEW_MAC_PULSE);
    assert(jetkvm_screen_deck_cycle_next() == JETKVM_DECK_VIEW_MAC_MOSAIC);

    jetkvm_screen_deck_update_t custom;
    memset(&custom, 0, sizeof(custom));
    custom.has_views = true;
    custom.count = 2U;
    custom.views[0] = JETKVM_DECK_VIEW_MAC_MOSAIC;
    custom.views[1] = JETKVM_DECK_VIEW_METICULOUS_MACHINE;
    custom.has_active_view = true;
    custom.active_view = JETKVM_DECK_VIEW_MAC_MOSAIC;
    assert(jetkvm_screen_deck_apply_update(&custom, NULL, &snap) == NULL);

    assert(!jetkvm_screen_deck_trigger_event(
        JETKVM_DECK_EVENT_METIC_READY, JETKVM_DECK_VIEW_METICULOUS_MACHINE, "Ready", 5000ULL, 10000ULL));

    jetkvm_screen_deck_tick(39000ULL);
    assert(!jetkvm_screen_deck_overlay_visible());
    assert(jetkvm_screen_deck_trigger_event(
        JETKVM_DECK_EVENT_METIC_READY, JETKVM_DECK_VIEW_METICULOUS_MACHINE, "Ready", 40000ULL, 10000ULL));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_METICULOUS_MACHINE);
    assert(!jetkvm_screen_deck_overlay_visible());
    jetkvm_screen_deck_tick(40050ULL);
    assert(jetkvm_screen_deck_overlay_visible());

    assert(jetkvm_screen_deck_trigger_event(
        JETKVM_DECK_EVENT_METIC_BREW, JETKVM_DECK_VIEW_METICULOUS_MACHINE, "Brewing", 42000ULL, 10000ULL));
    assert(!jetkvm_screen_deck_trigger_event(
        JETKVM_DECK_EVENT_METIC_READY, JETKVM_DECK_VIEW_METICULOUS_MACHINE, "Ready", 45000ULL, 10000ULL));

    jetkvm_screen_deck_tick(53000ULL);
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_MAC_MOSAIC);

    uint32_t rev_pre = 0U;
    jetkvm_screen_deck_get_snapshot(&snap);
    rev_pre = snap.revision;
    jetkvm_screen_deck_update_t act_only;
    memset(&act_only, 0, sizeof(act_only));
    act_only.has_active_view = true;
    act_only.active_view = JETKVM_DECK_VIEW_METICULOUS_MACHINE;
    assert(jetkvm_screen_deck_apply_update(&act_only, NULL, &snap) == NULL);
    assert(snap.revision == rev_pre);

    jetkvm_screen_deck_snapshot_t p_snap = snap;
    p_snap.preview_active = true;
    p_snap.preview_view = JETKVM_DECK_VIEW_MAC_MOSAIC;
    p_snap.preview_theme = JETKVM_DECK_THEME_CYBERPUNK;
    assert(jetkvm_deck_effective_theme(&p_snap, JETKVM_DECK_VIEW_MAC_MOSAIC) == JETKVM_DECK_THEME_CYBERPUNK);
    assert(jetkvm_deck_effective_theme(&p_snap, JETKVM_DECK_VIEW_METICULOUS_MACHINE) == JETKVM_DECK_THEME_METICULOUS);

    assert(jetkvm_screen_deck_hold_bottom(80000ULL));
    assert(!jetkvm_screen_deck_trigger_event(
        JETKVM_DECK_EVENT_METIC_BREW, JETKVM_DECK_VIEW_METICULOUS_MACHINE, "Brewing", 81000ULL, 10000ULL));
    jetkvm_screen_deck_close();
}

static int s_mock_nvs_calls;
static int s_mock_nvs_fail_remaining;
static jetkvm_screen_deck_nvs_t s_mock_nvs_last;
static jetkvm_screen_deck_nvs_v2_t s_mock_nvs_v2_last;

static int mock_nvs_writer(const jetkvm_screen_deck_nvs_t *rec)
{
    ++s_mock_nvs_calls;
    if (s_mock_nvs_fail_remaining > 0) {
        --s_mock_nvs_fail_remaining;
        return -1;
    }
    s_mock_nvs_last = *rec;
    return 0;
}

static int mock_nvs_v2_writer(const jetkvm_screen_deck_nvs_v2_t *rec)
{
    s_mock_nvs_v2_last = *rec;
    return 0;
}

static void test_customized_immunity_and_nvs_retry_and_gates(void)
{
    jetkvm_screen_deck_reset_memory();
    s_mock_nvs_calls = 0;
    s_mock_nvs_fail_remaining = 0;
    memset(&s_mock_nvs_last, 0, sizeof(s_mock_nvs_last));
    memset(&s_mock_nvs_v2_last, 0, sizeof(s_mock_nvs_v2_last));
    jetkvm_screen_deck_set_test_nvs_writer(mock_nvs_writer);
    jetkvm_screen_deck_set_test_nvs_v2_writer(mock_nvs_v2_writer);

    jetkvm_screen_deck_update_t custom;
    memset(&custom, 0, sizeof(custom));
    custom.has_views = true;
    custom.count = 2U;
    custom.views[0] = JETKVM_DECK_VIEW_MAC_MOSAIC;
    custom.views[1] = JETKVM_DECK_VIEW_MAC_PULSE;
    custom.has_active_view = true;
    custom.active_view = JETKVM_DECK_VIEW_MAC_MOSAIC;
    jetkvm_screen_deck_snapshot_t snap;
    assert(jetkvm_screen_deck_apply_update(&custom, NULL, &snap) == NULL);
    assert(snap.customized);
    assert(jetkvm_screen_deck_nvs_dirty_for_test());

    jetkvm_screen_deck_set_viewer_streaming(true);
    jetkvm_screen_deck_tick(10000ULL);
    assert(s_mock_nvs_calls == 0);
    assert(jetkvm_screen_deck_nvs_dirty_for_test());

    jetkvm_screen_deck_set_viewer_streaming(false);
    jetkvm_screen_deck_set_kvm_busy(true);
    jetkvm_screen_deck_tick(15000ULL);
    assert(s_mock_nvs_calls == 0);
    assert(jetkvm_screen_deck_nvs_dirty_for_test());

    jetkvm_screen_deck_set_kvm_busy(false);
    s_mock_nvs_fail_remaining = 2;
    jetkvm_screen_deck_tick(20000ULL);
    assert(s_mock_nvs_calls == 1);
    assert(jetkvm_screen_deck_nvs_dirty_for_test());

    jetkvm_screen_deck_tick(22000ULL);
    assert(s_mock_nvs_calls == 1);

    jetkvm_screen_deck_tick(24000ULL);
    assert(s_mock_nvs_calls == 2);
    assert(jetkvm_screen_deck_nvs_dirty_for_test());

    jetkvm_screen_deck_tick(31000ULL);
    assert(s_mock_nvs_calls == 3);
    assert(!jetkvm_screen_deck_nvs_dirty_for_test());
    assert(s_mock_nvs_last.count == 2U);
    assert(s_mock_nvs_v2_last.count == 2U);
    assert(jetkvm_deck_nvs_v2_validate(&s_mock_nvs_v2_last));

    uint32_t rev_before = snap.revision;
    assert(!jetkvm_screen_deck_on_remote_native(JETKVM_BAMBU_FACE_BUILD_PLATE, true, true, false));
    assert(!jetkvm_screen_deck_on_remote_desk_card(true, true, false));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.count == 2U);
    assert(snap.revision == rev_before);
    assert(snap.active_view == JETKVM_DECK_VIEW_MAC_MOSAIC);
    assert(!jetkvm_screen_deck_nvs_dirty_for_test());

    assert(jetkvm_screen_deck_on_remote_native(JETKVM_MAC_FACE_PULSE, true, true, false));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_MAC_PULSE);
    assert(!jetkvm_screen_deck_nvs_dirty_for_test());

    assert(jetkvm_screen_deck_cycle_next() == JETKVM_DECK_VIEW_MAC_MOSAIC);
    assert(!jetkvm_screen_deck_nvs_dirty_for_test());
}

int main(void)
{
    test_nvs_crc_and_validation();
    test_two_button_state_machine();
    test_reorder_wraparound_and_all_30_views();
    test_update_and_min_one_guard();
    test_passive_push_and_kvm_busy_deferral();
    test_activity_auto_switch_and_events();
    test_customized_immunity_and_nvs_retry_and_gates();
    puts("On-device physical dashboard deck state machine & NVS validation: PASS");
    return 0;
}
