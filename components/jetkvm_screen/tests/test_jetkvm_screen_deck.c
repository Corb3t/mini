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
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.customized);
    assert(snap.count == 8U);
    assert((snap.enabled_mask & (1UL << JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY)) == 0U);
    assert(snap.order[0] == JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL);

    assert(jetkvm_screen_deck_hold_bottom(2500ULL));
    assert(jetkvm_screen_deck_tap_bottom(2600ULL));
    assert(jetkvm_screen_deck_ui_cursor() == 1U);
    assert(jetkvm_screen_deck_hold_bottom(3400ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_REORDER);

    assert(jetkvm_screen_deck_tap_bottom(3500ULL));
    assert(jetkvm_screen_deck_tap_bottom(3600ULL));
    assert(jetkvm_screen_deck_tap_top(3700ULL));
    assert(!jetkvm_screen_deck_ui_open());
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.active_slot == 2U);
    assert(snap.order[2] == JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL);

    assert(!jetkvm_screen_deck_on_remote_native(JETKVM_UNRAID_FACE_ARRAY_BAY, true, false, false));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.order[snap.active_slot] == JETKVM_DECK_VIEW_UNRAID_CONTAINER_WALL);

    assert(jetkvm_screen_deck_hold_bottom(4000ULL));
    assert(jetkvm_screen_deck_tap_bottom(4100ULL));
    assert(jetkvm_screen_deck_tap_bottom(4200ULL));
    assert(jetkvm_screen_deck_ui_cursor() == 2U);
    assert(jetkvm_screen_deck_hold_bottom(5000ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_OPTIONS);

    assert(jetkvm_screen_deck_hold_bottom(5800ULL));
    assert(jetkvm_screen_deck_tap_bottom(5900ULL));
    assert(jetkvm_screen_deck_hold_bottom(6700ULL));
    assert(jetkvm_screen_deck_tap_bottom(6800ULL));
    assert(jetkvm_screen_deck_hold_bottom(7600ULL));
    assert(jetkvm_screen_deck_tap_bottom(7700ULL));
    assert(jetkvm_screen_deck_hold_bottom(8500ULL));
    assert(jetkvm_screen_deck_tap_bottom(8550ULL));
    assert(jetkvm_screen_deck_ui_cursor() == 4U);
    assert(jetkvm_screen_deck_hold_bottom(8580ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.port_bar_mode == JETKVM_DECK_PORT_BAR_AUTO);
    assert(snap.auto_cycle_sec == 10U);
    assert(snap.trace_scale_mode == JETKVM_DECK_TRACE_SCALE_PEAK);
    assert(snap.contrast_mode == JETKVM_DECK_CONTRAST_HIGH);
    assert(!snap.auto_switch);

    assert(jetkvm_screen_deck_hold_bottom(8590ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.auto_switch);

    assert(jetkvm_screen_deck_tap_top(8600ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_QUICK);
    assert(jetkvm_screen_deck_tap_bottom(8700ULL));
    assert(jetkvm_screen_deck_ui_cursor() == 3U);
    assert(jetkvm_screen_deck_hold_bottom(9500ULL));
    assert(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_ALL_VIEWS);

    jetkvm_screen_deck_tick(9500ULL + JETKVM_DECK_IDLE_CLOSE_MS + 10ULL);
    assert(!jetkvm_screen_deck_ui_open());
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

    bool conflict = false;
    jetkvm_screen_deck_snapshot_t snap;
    const char *err = jetkvm_screen_deck_apply_update(&upd, &conflict, &snap);
    assert(err == NULL && !conflict);
    assert(snap.count == 2U);
    assert(snap.family_mask == (JETKVM_DECK_FAMILY_BIT_UNRAID | JETKVM_DECK_FAMILY_BIT_BAMBU));

    upd.has_expected_revision = true;
    upd.expected_revision = snap.revision + 99U;
    err = jetkvm_screen_deck_apply_update(&upd, &conflict, &snap);
    assert(err != NULL && conflict);

    assert(jetkvm_screen_deck_hold_bottom(1000ULL));
    assert(jetkvm_screen_deck_hold_bottom(1800ULL));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.count == 1U);
    assert(snap.order[0] == JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE);

    assert(jetkvm_screen_deck_hold_bottom(2500ULL));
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

static void test_activity_auto_switch_and_transient_override(void)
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
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.active_view == JETKVM_DECK_VIEW_MAC_MOSAIC);
    assert(snap.manual_age_sec < UINT32_MAX);

    jetkvm_screen_deck_update_t custom_mac;
    memset(&custom_mac, 0, sizeof(custom_mac));
    custom_mac.has_views = true;
    custom_mac.count = 2U;
    custom_mac.views[0] = JETKVM_DECK_VIEW_MAC_MOSAIC;
    custom_mac.views[1] = JETKVM_DECK_VIEW_MAC_PULSE;
    custom_mac.has_active_view = true;
    custom_mac.active_view = JETKVM_DECK_VIEW_MAC_MOSAIC;
    assert(jetkvm_screen_deck_apply_update(&custom_mac, NULL, &snap) == NULL);
    assert(snap.customized);
    uint32_t saved_rev = snap.revision;

    assert(jetkvm_screen_deck_on_remote_native(JETKVM_BAMBU_FACE_BUILD_PLATE, true, false, true));
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.customized);
    assert(snap.active_view == JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE);
    assert(snap.count == 2U);
    assert(snap.revision == saved_rev);
    assert(jetkvm_screen_deck_auto_advance() == JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE);

    assert(jetkvm_screen_deck_cycle_next() == JETKVM_DECK_VIEW_MAC_MOSAIC);
    jetkvm_screen_deck_get_snapshot(&snap);
    assert(snap.active_view == JETKVM_DECK_VIEW_MAC_MOSAIC);
    assert(snap.manual_age_sec < UINT32_MAX);

    jetkvm_screen_deck_update_t disable_auto;
    memset(&disable_auto, 0, sizeof(disable_auto));
    disable_auto.has_auto_switch = true;
    disable_auto.auto_switch = false;
    assert(jetkvm_screen_deck_apply_update(&disable_auto, NULL, &snap) == NULL);
    assert(!snap.auto_switch);
    assert(!jetkvm_screen_deck_on_remote_native(JETKVM_BAMBU_FACE_BUILD_PLATE, true, false, true));
    assert(jetkvm_screen_deck_active_view() == JETKVM_DECK_VIEW_MAC_MOSAIC);
}

static int s_mock_nvs_calls;
static int s_mock_nvs_fail_remaining;
static jetkvm_screen_deck_nvs_t s_mock_nvs_last;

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

static void test_customized_immunity_and_nvs_retry_and_gates(void)
{
    jetkvm_screen_deck_reset_memory();
    s_mock_nvs_calls = 0;
    s_mock_nvs_fail_remaining = 0;
    memset(&s_mock_nvs_last, 0, sizeof(s_mock_nvs_last));
    jetkvm_screen_deck_set_test_nvs_writer(mock_nvs_writer);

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
    assert(jetkvm_screen_deck_auto_advance() == JETKVM_DECK_VIEW_MAC_PULSE);
    assert(!jetkvm_screen_deck_nvs_dirty_for_test());
}

int main(void)
{
    test_nvs_crc_and_validation();
    test_two_button_state_machine();
    test_update_and_min_one_guard();
    test_passive_push_and_kvm_busy_deferral();
    test_activity_auto_switch_and_transient_override();
    test_customized_immunity_and_nvs_retry_and_gates();
    puts("On-device physical dashboard deck state machine & NVS validation: PASS");
    return 0;
}
