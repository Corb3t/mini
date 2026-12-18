#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <lvgl.h>

#include "host_ui.h"
#include "jetkvm_screen.h"
#include "jetkvm_screen_activity.h"
#include "jetkvm_screen_button.h"
#include "jetkvm_screen_buttons.h"
#include "jetkvm_screen_deck.h"
#include "jetkvm_screen_orientation.h"
#include "screens.h"
#include "ui.h"

static uint16_t s_rot = 270U;
static jetkvm_screen_activity_view_t s_act = {
    .hdmi_connected = true,
    .usb_connected = true,
    .network_connected = true,
    .active_sessions = 0U,
    .home_tx = "2.4M",
    .home_rx = "0.9M",
};

static unsigned role_pin(uint16_t degrees, jetkvm_screen_button_role_t role)
{
    return jetkvm_screen_button_role(degrees, JETKVM_SCREEN_BUTTON_SW3) == role ? 0U : 1U;
}

static void sim_pump(uint32_t ms)
{
    uint32_t steps = ms / 25U;
    if (steps == 0U) steps = 1U;
    for (uint32_t i = 0U; i < steps; ++i) {
        lv_tick_inc(25U);
        jetkvm_screen_deck_tick(jetkvm_screen_deck_clock_ms());
        lv_timer_handler();
    }
    jetkvm_screen_activity_apply(&s_act);
    lv_obj_update_layout(lv_screen_active());
    lv_obj_update_layout(lv_layer_top());
    lv_refr_now(NULL);
}

static void seed_all_families(const char *scenario)
{
    bool warn = strcmp(scenario, "warn") == 0;
    bool stale = strcmp(scenario, "stale") == 0;
    bool offline = strcmp(scenario, "offline") == 0;
    bool heating = strcmp(scenario, "heating") == 0;
    bool ready = strcmp(scenario, "ready") == 0;
    bool done = strcmp(scenario, "done") == 0;

    jetkvm_screen_mac_telemetry_t mac = {0};
    mac.layout = JETKVM_MAC_FACE_PULSE;
    mac.activate = false;
    mac.use_local_mcp = true;
    mac.ttl_sec = 60U;
    mac.missing = offline;
    mac.age_sec = stale ? 120U : 0U;
    mac.present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_MAC_CPU |
                       JETKVM_TELEM_MAC_RAM | JETKVM_TELEM_MAC_NET | JETKVM_TELEM_MAC_MCP;
    mac.cpu = warn ? 94U : 38U;
    mac.ram = warn ? 91U : 62U;
    mac.down_tenths = warn ? 842U : 186U;
    mac.up_tenths = warn ? 240U : 64U;
    mac.agents = warn ? 4U : 2U;
    mac.calls = warn ? 312U : 48U;
    mac.hist_count = 30U;
    for (int i = 0; i < 30; ++i) {
        mac.hist_cpu[i] = (uint8_t)(22 + (i * 2) % 45 + (warn ? 35 : 0));
        mac.hist_ram[i] = mac.ram;
        mac.hist_down_tenths[i] = (uint16_t)(80 + i * 6);
        mac.hist_up_tenths[i] = (uint16_t)(30 + i * 2);
        mac.hist_agents[i] = mac.agents;
        mac.hist_calls[i] = (uint8_t)(1 + (i % 5));
    }
    jetkvm_screen_set_mac_telemetry(&mac);

    jetkvm_screen_mac_telemetry_t bambu = {0};
    bambu.layout = JETKVM_BAMBU_FACE_BUILD_PLATE;
    bambu.activate = false;
    bambu.use_local_mcp = true;
    bambu.ttl_sec = 60U;
    bambu.missing = offline;
    bambu.age_sec = stale ? 120U : 0U;
    bambu.present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_BAMBU_STATE |
                         JETKVM_TELEM_BAMBU_TEMPS | JETKVM_TELEM_BAMBU_SPOOLS;
    bambu.bambu.held = warn;
    bambu.bambu.done = done;
    bambu.bambu.pct = done ? 100U : 68U;
    bambu.bambu.layer = done ? 220U : 150U;
    bambu.bambu.total_layers = 220U;
    bambu.bambu.nozzle_c = 220U;
    bambu.bambu.bed_c = 60U;
    bambu.bambu.chamber_c = 38U;
    snprintf(bambu.bambu.job, sizeof(bambu.bambu.job), "Mini Desk Stand");
    snprintf(bambu.bambu.phase, sizeof(bambu.bambu.phase), "%s", warn ? "PAUSED" : (done ? "DONE" : "PRINTING"));
    snprintf(bambu.bambu.eta, sizeof(bambu.bambu.eta), "%s", done ? "0m" : "34m left");
    jetkvm_screen_set_mac_telemetry(&bambu);

    jetkvm_screen_mac_telemetry_t unraid = {0};
    unraid.layout = JETKVM_UNRAID_FACE_ARRAY_BAY;
    unraid.activate = false;
    unraid.use_local_mcp = true;
    unraid.ttl_sec = 60U;
    unraid.missing = offline;
    unraid.age_sec = stale ? 120U : 0U;
    unraid.present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_UNRAID_HOST |
                          JETKVM_TELEM_UNRAID_ARRAY | JETKVM_TELEM_UNRAID_DOCKER | JETKVM_TELEM_UNRAID_NET;
    snprintf(unraid.unraid.host, sizeof(unraid.unraid.host), "ALEXANDRIA");
    unraid.unraid.problem = warn;
    snprintf(unraid.unraid.problem_label, sizeof(unraid.unraid.problem_label), "%s", warn ? "2 stopped" : "");
    unraid.unraid.cpu = warn ? 88U : 16U;
    unraid.unraid.ram = 58U;
    unraid.unraid.capacity = 81U;
    unraid.unraid.used_tb_tenths = 884U;
    unraid.unraid.total_tb_tenths = 1091U;
    unraid.unraid.running = warn ? 44U : 46U;
    unraid.unraid.total_containers = 46U;
    unraid.unraid.disk_count = 4U;
    snprintf(unraid.unraid.disks[0].label, 8, "ARR"); unraid.unraid.disks[0].pct = 81U;
    snprintf(unraid.unraid.disks[1].label, 8, "SCR"); unraid.unraid.disks[1].pct = 32U;
    snprintf(unraid.unraid.disks[2].label, 8, "SYS"); unraid.unraid.disks[2].pct = 45U;
    snprintf(unraid.unraid.disks[3].label, 8, "USB"); unraid.unraid.disks[3].pct = 18U;
    jetkvm_screen_set_mac_telemetry(&unraid);

    jetkvm_screen_mac_telemetry_t net = {0};
    net.layout = JETKVM_NET_FACE_OVERVIEW;
    net.activate = false;
    net.use_local_mcp = true;
    net.ttl_sec = 60U;
    net.missing = offline;
    net.age_sec = stale ? 120U : 0U;
    net.present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_NET_LINK |
                       JETKVM_TELEM_NET_TRAFFIC | JETKVM_TELEM_NET_WIFI;
    net.net.online = !offline;
    net.net.wan_up = !offline;
    net.net.degraded = warn;
    net.net.health_pct = warn ? 68U : 99U;
    net.net.down_mbps_tenths = 4285U;
    net.net.up_mbps_tenths = 1124U;
    net.net.latency_tenths = warn ? 842U : 114U;
    net.net.loss_hundredths = warn ? 240U : 0U;
    net.net.clients_total = 42U;
    net.net.clients_2g = 14U;
    net.net.clients_5g = 21U;
    net.net.clients_6g = 7U;
    net.net.aps_online = warn ? 2U : 3U;
    net.net.aps_total = 3U;
    snprintf(net.net.gateway, sizeof(net.net.gateway), "UDM-Pro");
    net.net.hist_count = 20U;
    for (int i = 0; i < 20; ++i) {
        net.net.hist_down_tenths[i] = (uint16_t)(2800 + i * 85);
        net.net.hist_up_tenths[i] = (uint16_t)(720 + i * 24);
    }
    jetkvm_screen_set_mac_telemetry(&net);

    jetkvm_screen_mac_telemetry_t met = {0};
    met.layout = JETKVM_METIC_FACE_MACHINE;
    met.activate = false;
    met.use_local_mcp = true;
    met.ttl_sec = 60U;
    met.missing = offline;
    met.age_sec = stale ? 120U : 0U;
    met.present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_METIC_STATE |
                       JETKVM_TELEM_METIC_TEMPS | JETKVM_TELEM_METIC_SHOT | JETKVM_TELEM_METIC_PROFILE;
    met.meticulous.state = offline ? JETKVM_METIC_STATE_OFFLINE
                           : warn ? JETKVM_METIC_STATE_ERROR
                           : heating ? JETKVM_METIC_STATE_HEATING
                           : ready ? JETKVM_METIC_STATE_READY
                           : done ? JETKVM_METIC_STATE_COMPLETE
                                  : JETKVM_METIC_STATE_BREWING;
    met.meticulous.ready_confirmed = ready;
    met.meticulous.target_reached = done;
    met.meticulous.shot_confirmed = done;
    met.meticulous.cover_id = 0U;
    met.meticulous.water_temp_tenths = heating ? 784U : 932U;
    met.meticulous.target_temp_tenths = 930U;
    met.meticulous.heat_eta_sec = heating ? 74U : 0U;
    met.meticulous.dose_tenths = 180U;
    met.meticulous.target_yield_tenths = 360U;
    met.meticulous.weight_tenths = done ? 364U : (heating || ready ? 0U : 246U);
    met.meticulous.pressure_tenths = (heating || ready || done) ? 0U : 86U;
    met.meticulous.flow_tenths = (heating || ready || done) ? 0U : 21U;
    met.meticulous.elapsed_tenths = done ? 284U : (heating || ready ? 0U : 192U);
    met.meticulous.ratio_tenths = 20U;
    snprintf(met.meticulous.profile, sizeof(met.meticulous.profile), "Lever Classic");
    snprintf(met.meticulous.stage, sizeof(met.meticulous.stage), "%s", warn ? "Error" : "Decline");
    snprintf(met.meticulous.error_msg, sizeof(met.meticulous.error_msg), "%s", warn ? "No water" : "");
    met.meticulous.hist_count = 24U;
    for (int i = 0; i < 24; ++i) {
        met.meticulous.hist_pressure[i] = (uint8_t)(22 + (i < 10 ? i * 7 : (23 - i) * 5));
        met.meticulous.hist_flow[i] = (uint8_t)(10 + (i % 6) * 4);
        met.meticulous.hist_weight_tenths[i] = (uint16_t)(i * 16);
    }
    jetkvm_screen_set_mac_telemetry(&met);
}

static void write_frame_ppm(const char *path)
{
    memset(host_ui_framebuffer, 0, sizeof(host_ui_framebuffer));
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    sim_pump(60U);
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) return;
    fprintf(fp, "P6\n240 240\n255\n");
    for (size_t i = 0U; i < 240U * 240U; ++i) {
        uint16_t px = host_ui_framebuffer[i];
        uint8_t rgb[3] = {
            (uint8_t)((((px >> 11U) & 0x1fU) * 255U) / 31U),
            (uint8_t)((((px >> 5U) & 0x3fU) * 255U) / 63U),
            (uint8_t)(((px & 0x1fU) * 255U) / 31U),
        };
        (void)fwrite(rgb, 3, 1, fp);
    }
    fclose(fp);
}

static void print_state_json(void)
{
    jetkvm_screen_deck_snapshot_t snap;
    jetkvm_screen_deck_get_snapshot(&snap);
    printf("{\"activeView\":\"%s\",\"activeLabel\":\"%s\",\"activeSlot\":%u,\"count\":%u,"
           "\"activeTheme\":\"%s\",\"defaultTheme\":\"%s\",\"uiMode\":%u,\"cursor\":%u,"
           "\"portBar\":\"%s\",\"portBarStyle\":\"%s\",\"rotation\":%u,\"revision\":%u}\n",
           jetkvm_deck_view_slug(snap.active_view),
           jetkvm_deck_view_label(snap.active_view),
           (unsigned)snap.active_slot,
           (unsigned)snap.count,
           jetkvm_deck_theme_slug(snap.active_theme),
           jetkvm_deck_theme_slug(snap.default_theme),
           (unsigned)jetkvm_screen_deck_ui_mode(),
           (unsigned)jetkvm_screen_deck_ui_cursor(),
           jetkvm_deck_port_bar_mode_name(snap.port_bar_mode),
           jetkvm_deck_port_bar_style_name(snap.port_bar_style),
           (unsigned)s_rot,
           (unsigned)snap.revision);
    fflush(stdout);
}

int main(void)
{
    if (!host_ui_start()) {
        fprintf(stderr, "host_ui_start failed\n");
        return 1;
    }
    host_ui_start_buttons();
    loadScreen(SCREEN_ID_HOME_SCREEN);
    jetkvm_screen_buttons_set_rotation(s_rot);
    seed_all_families("normal");

    jetkvm_screen_deck_update_t init_upd = {0};
    init_upd.has_views = true;
    init_upd.count = 8U;
    init_upd.views[0] = JETKVM_DECK_VIEW_MAC_PULSE;
    init_upd.views[1] = JETKVM_DECK_VIEW_METICULOUS_MACHINE;
    init_upd.views[2] = JETKVM_DECK_VIEW_METICULOUS_GRAPH;
    init_upd.views[3] = JETKVM_DECK_VIEW_METICULOUS_COVER;
    init_upd.views[4] = JETKVM_DECK_VIEW_HOME_NET_OVERVIEW;
    init_upd.views[5] = JETKVM_DECK_VIEW_UNRAID_ARRAY_BAY;
    init_upd.views[6] = JETKVM_DECK_VIEW_BAMBU_BUILD_PLATE;
    init_upd.views[7] = JETKVM_DECK_VIEW_OVERVIEW;
    init_upd.has_active_view = true;
    init_upd.active_view = JETKVM_DECK_VIEW_MAC_PULSE;
    (void)jetkvm_screen_deck_apply_update(&init_upd, NULL, NULL);
    sim_pump(100U);

    char line[256];
    while (fgets(line, sizeof(line), stdin) != NULL) {
        char cmd[32] = {0}, arg[192] = {0};
        (void)sscanf(line, "%31s %191s", cmd, arg);
        unsigned top_pin = role_pin(s_rot, JETKVM_SCREEN_ROLE_BACK);
        unsigned bot_pin = role_pin(s_rot, JETKVM_SCREEN_ROLE_DOWN);
        if (strcmp(cmd, "tap_top") == 0) {
            host_ui_tap(top_pin);
            sim_pump(80U);
        } else if (strcmp(cmd, "tap_bottom") == 0) {
            host_ui_tap(bot_pin);
            sim_pump(80U);
        } else if (strcmp(cmd, "hold_bottom") == 0) {
            host_ui_hold(bot_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
            sim_pump(80U);
        } else if (strcmp(cmd, "hold_top") == 0) {
            host_ui_hold(top_pin, JETKVM_SCREEN_BUTTON_ACCEPT_HOLD_MS + 100U);
            sim_pump(80U);
        } else if (strcmp(cmd, "rotate") == 0) {
            s_rot = (uint16_t)(atoi(arg) % 360);
            jetkvm_screen_buttons_set_rotation(s_rot);
            sim_pump(80U);
        } else if (strcmp(cmd, "scenario") == 0) {
            seed_all_families(arg);
            sim_pump(80U);
        } else if (strcmp(cmd, "tick") == 0) {
            uint32_t ms = (uint32_t)atoi(arg);
            sim_pump(ms > 0U ? ms : 1000U);
        } else if (strcmp(cmd, "frame") == 0 && arg[0] != '\0') {
            write_frame_ppm(arg);
        } else if (strcmp(cmd, "quit") == 0) {
            break;
        }
        print_state_json();
    }
    return 0;
}
