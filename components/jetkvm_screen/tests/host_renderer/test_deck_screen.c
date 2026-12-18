#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <lvgl.h>

#include "host_ui.h"
#include "jetkvm_screen.h"
#include "jetkvm_screen_activity.h"
#include "jetkvm_screen_button.h"
#include "jetkvm_screen_buttons.h"
#include "jetkvm_screen_deck.h"
#include "jetkvm_screen_fit.h"
#include "jetkvm_screen_orientation.h"
#include "screens.h"
#include "ui.h"

#define BUTTON_BACK 0U
#define BUTTON_DOWN 1U

static int s_failures;

static void expect(bool cond, const char *msg)
{
    if (!cond) {
        ++s_failures;
        fprintf(stderr, "deck_screen: %s\n", msg);
    }
}

static unsigned role_pin(uint16_t degrees, jetkvm_screen_button_role_t role)
{
    return jetkvm_screen_button_role(degrees, JETKVM_SCREEN_BUTTON_SW3) == role ? 0U : 1U;
}

static void pump(void)
{
    for (unsigned i = 0; i < 3U; ++i) {
        lv_tick_inc(30);
        lv_timer_handler();
    }
    lv_obj_update_layout(lv_screen_active());
    lv_obj_update_layout(lv_layer_top());
    lv_refr_now(NULL);
}

static int dump_ppm(const char *dir, const char *name)
{
    if (dir == NULL || dir[0] == '\0') {
        return 0;
    }
    char path[1024];
    if (snprintf(path, sizeof(path), "%s/%s.ppm", dir, name) >= (int)sizeof(path)) {
        return -1;
    }
    memset(host_ui_framebuffer, 0, sizeof(host_ui_framebuffer));
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    pump();
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        fprintf(stderr, "cannot open %s: %s\n", path, strerror(errno));
        return -1;
    }
    fprintf(fp, "P6\n240 240\n255\n");
    for (uint16_t y = 0; y < 240U; ++y) {
        for (uint16_t x = 0; x < 240U; ++x) {
            uint16_t px = host_ui_framebuffer[(size_t)y * 240U + x];
            uint8_t rgb[3] = {
                (uint8_t)((((px >> 11U) & 0x1fU) * 255U) / 31U),
                (uint8_t)((((px >> 5U) & 0x3fU) * 255U) / 63U),
                (uint8_t)(((px & 0x1fU) * 255U) / 31U),
            };
            if (fwrite(rgb, sizeof(rgb), 1, fp) != 1) {
                fclose(fp);
                return -1;
            }
        }
    }
    return fclose(fp);
}

static void check_top_layer_bounds(uint16_t degrees)
{
    jetkvm_screen_edge_t edge = jetkvm_screen_pillar_edge(degrees);
    int min_x = edge == JETKVM_SCREEN_EDGE_LEFT ? 26 : 0;
    int max_x = edge == JETKVM_SCREEN_EDGE_RIGHT ? 214 : 240;
    int min_y = edge == JETKVM_SCREEN_EDGE_TOP ? 26 : 0;
    int max_y = edge == JETKVM_SCREEN_EDGE_BOTTOM ? 214 : 240;

    lv_obj_t *top = lv_layer_top();
    for (uint32_t i = 0; i < 2U && i < lv_obj_get_child_count(top); ++i) {
        lv_obj_t *child = lv_obj_get_child(top, i);
        if (lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) {
            continue;
        }
        lv_area_t area;
        lv_obj_get_coords(child, &area);
        if (area.x1 < min_x || area.x2 > max_x || area.y1 < min_y || area.y2 > max_y) {
            ++s_failures;
            fprintf(stderr,
                    "deck_screen: overlay %u overlaps strip at %u deg (%d..%d, %d..%d vs %d..%d, %d..%d)\n",
                    (unsigned)i, (unsigned)degrees,
                    (int)area.x1, (int)area.x2, (int)area.y1, (int)area.y2,
                    min_x, max_x, min_y, max_y);
        }
    }
}

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : NULL;
    if (out_dir != NULL) {
        (void)mkdir(out_dir, 0755);
    }
    if (!host_ui_start()) {
        fprintf(stderr, "cannot start host LVGL UI\n");
        return 1;
    }
    host_ui_start_buttons();
    loadScreen(SCREEN_ID_HOME_SCREEN);

    jetkvm_screen_mac_telemetry_t unraid = {0};
    unraid.layout = JETKVM_UNRAID_FACE_ARRAY_BAY;
    unraid.activate = true;
    unraid.force_activate = true;
    unraid.use_local_mcp = true;
    unraid.ttl_sec = 60U;
    snprintf(unraid.unraid.host, sizeof(unraid.unraid.host), "ALEXANDRIA");
    unraid.unraid.cpu = 14U;
    unraid.unraid.ram = 56U;
    unraid.unraid.capacity = 82U;
    unraid.unraid.used_tb_tenths = 898U;
    unraid.unraid.total_tb_tenths = 1091U;
    unraid.unraid.running = 46U;
    unraid.unraid.total_containers = 82U;
    unraid.unraid.disk_count = 4U;
    snprintf(unraid.unraid.disks[0].label, 8, "ARR"); unraid.unraid.disks[0].pct = 82U;
    snprintf(unraid.unraid.disks[1].label, 8, "SCR"); unraid.unraid.disks[1].pct = 31U;
    snprintf(unraid.unraid.disks[2].label, 8, "SYS"); unraid.unraid.disks[2].pct = 44U;
    snprintf(unraid.unraid.disks[3].label, 8, "USB"); unraid.unraid.disks[3].pct = 18U;
    jetkvm_screen_set_mac_telemetry(&unraid);

    jetkvm_screen_mac_telemetry_t bambu = {0};
    bambu.layout = JETKVM_BAMBU_FACE_BUILD_PLATE;
    bambu.activate = false;
    bambu.force_activate = false;
    bambu.use_local_mcp = true;
    bambu.ttl_sec = 60U;
    bambu.bambu.pct = 64U;
    bambu.bambu.layer = 142U;
    bambu.bambu.total_layers = 220U;
    bambu.bambu.nozzle_c = 220U;
    bambu.bambu.right_c = 25U;
    bambu.bambu.bed_c = 60U;
    bambu.bambu.chamber_c = 36U;
    snprintf(bambu.bambu.job, sizeof(bambu.bambu.job), "X2D Riser Clip");
    snprintf(bambu.bambu.phase, sizeof(bambu.bambu.phase), "PRINTING");
    snprintf(bambu.bambu.eta, sizeof(bambu.bambu.eta), "42m left");
    jetkvm_screen_set_mac_telemetry(&bambu);

    jetkvm_screen_activity_view_t act = {
        .hdmi_connected = true,
        .usb_connected = true,
        .network_connected = true,
        .active_sessions = 0U,
        .home_tx = "2.1M",
        .home_rx = "0.7M",
    };
    jetkvm_screen_activity_apply(&act);
    pump();

    expect(jetkvm_screen_get_mac_face_layout() == JETKVM_UNRAID_FACE_ARRAY_BAY,
           "initial active layout is not unraid_array_bay");

    static const uint16_t turns[] = {0U, 90U, 180U, 270U};
    for (size_t ti = 0U; ti < 4U; ++ti) {
        uint16_t deg = turns[ti];
        jetkvm_screen_buttons_set_rotation(deg);
        unsigned down_pin = role_pin(deg, JETKVM_SCREEN_ROLE_DOWN);
        unsigned back_pin = role_pin(deg, JETKVM_SCREEN_ROLE_BACK);

        host_ui_hold(down_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
        pump();
        expect(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_QUICK,
               "hold bottom did not open quick drawer");
        check_top_layer_bounds(deg);
        if (deg == 270U) {
            (void)dump_ppm(out_dir, "deck-01-quick-270");
        }

        host_ui_hold(down_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
        pump();
        expect(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_THEME,
               "hold on Theme did not open theme picker");
        check_top_layer_bounds(deg);
        host_ui_tap(down_pin);
        pump();
        if (deg == 270U) {
            (void)dump_ppm(out_dir, "deck-05-theme-picker-270");
        }
        host_ui_tap(back_pin);
        pump();
        expect(!jetkvm_screen_deck_ui_open(), "tap top did not cancel theme picker");

        host_ui_hold(down_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
        host_ui_tap(down_pin);
        pump();
        host_ui_hold(down_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
        pump();
        expect(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_REORDER,
               "hold on Move slot did not enter reorder mode");
        check_top_layer_bounds(deg);
        if (deg == 270U) {
            (void)dump_ppm(out_dir, "deck-02-reorder-270");
        }
        host_ui_tap(back_pin);
        pump();
        expect(!jetkvm_screen_deck_ui_open(), "tap top did not finish reorder");

        host_ui_hold(down_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
        for (int s = 0; s < 4; ++s) {
            host_ui_tap(down_pin);
        }
        host_ui_hold(down_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
        pump();
        expect(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_OPTIONS,
               "did not enter options mode");
        check_top_layer_bounds(deg);
        if (deg == 270U) {
            (void)dump_ppm(out_dir, "deck-03-options-270");
        }

        host_ui_tap(back_pin);
        for (int s = 0; s < 4; ++s) {
            host_ui_tap(down_pin);
        }
        host_ui_hold(down_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
        pump();
        expect(jetkvm_screen_deck_ui_mode() == JETKVM_DECK_UI_ALL_VIEWS,
               "did not enter all views checklist");
        check_top_layer_bounds(deg);
        if (deg == 270U) {
            (void)dump_ppm(out_dir, "deck-04-all-views-270");
        }

        host_ui_tap(back_pin);
        host_ui_tap(back_pin);
        pump();
        expect(!jetkvm_screen_deck_ui_open(), "tap top twice did not close drawer");
    }

    jetkvm_screen_deck_update_t cross = {0};
    cross.has_views = true;
    cross.count = 3U;
    cross.views[0] = JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY;
    cross.views[1] = JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE;
    cross.views[2] = JETKVM_DECK_VIEW_OVERVIEW;
    cross.has_active_view = true;
    cross.active_view = JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY;
    expect(jetkvm_screen_deck_apply_update(&cross, NULL, NULL) == NULL,
           "cross-family update failed");
    jetkvm_screen_activity_apply(&act);
    pump();

    unsigned down270 = role_pin(270U, JETKVM_SCREEN_ROLE_DOWN);
    host_ui_tap(down270);
    pump();
    expect(jetkvm_screen_get_mac_face_layout() == JETKVM_BAMBU_FACE_BUILD_PLATE,
           "tap down did not cycle from Unraid to Bambu face");
    (void)dump_ppm(out_dir, "deck-05-cross-bambu-270");

    host_ui_tap(down270);
    pump();
    expect(jetkvm_screen_get_mac_face_layout() == JETKVM_MAC_FACE_NONE &&
               jetkvm_screen_activity_get_view_mode() == JETKVM_HOME_VIEW_OVERVIEW,
           "tap down did not cycle from Bambu face to Overview");

    if (s_failures != 0) {
        fprintf(stderr, "deck_screen: %d failures\n", s_failures);
        return 1;
    }
    puts("On-device 2-button deck LVGL overlay across 0/90/180/270 deg + cross-family cycle: PASS");
    return 0;
}
