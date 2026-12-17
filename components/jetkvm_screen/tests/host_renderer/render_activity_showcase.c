#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <lvgl.h>

#include "assets/activity_icons.h"
#include "host_ui.h"
#include "jetkvm_screen_activity.h"
#include "jetkvm_screen_buttons.h"
#include "jetkvm_screen_fit.h"
#include "jetkvm_screen_home_address.h"
#include "screens.h"
#include "ui.h"

#define PANEL_WIDTH JETKVM_SCREEN_PANEL_LANDSCAPE_WIDTH
#define PANEL_HEIGHT JETKVM_SCREEN_PANEL_LANDSCAPE_HEIGHT

static int write_ppm(const char *path)
{
    FILE *output = fopen(path, "wb");
    if (output == NULL) {
        fprintf(stderr, "cannot create %s: %s\n", path, strerror(errno));
        return -1;
    }
    fprintf(output, "P6\n%u %u\n255\n", (unsigned)PANEL_WIDTH,
            (unsigned)PANEL_HEIGHT);
    for (uint16_t y = 0; y < PANEL_HEIGHT; ++y) {
        for (uint16_t x = 0; x < PANEL_WIDTH; ++x) {
            const uint16_t source_x = jetkvm_screen_fit_source_x(x);
            const uint16_t pixel =
                host_ui_framebuffer[(size_t)y * JETKVM_SCREEN_SOURCE_WIDTH +
                                    source_x];
            const uint8_t rgb[3] = {
                (uint8_t)((((pixel >> 11U) & 0x1fU) * 255U) / 31U),
                (uint8_t)((((pixel >> 5U) & 0x3fU) * 255U) / 63U),
                (uint8_t)(((pixel & 0x1fU) * 255U) / 31U),
            };
            if (fwrite(rgb, sizeof(rgb), 1, output) != 1) {
                fclose(output);
                return -1;
            }
        }
    }
    return fclose(output);
}

static int dump_frame(const char *dir, const char *name)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
    lv_obj_update_layout(lv_screen_active());
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    return write_ppm(path);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "/tmp/jetkvm-multi-showcase";
    (void)mkdir(dir, 0755);

    if (!host_ui_start()) {
        fprintf(stderr, "cannot create LVGL display\n");
        return 1;
    }

    jetkvm_screen_home_address_set("100.88.14.21");
    (void)host_ui_wifi_row("SupaFast-5G", 0x22c55e);
    lv_label_set_text(objects.usb_status_label, "Connected");
    lv_label_set_text(objects.hdmi_status_label, "Connected");
    lv_label_set_text(objects.device_id, "80f1b2dbb4ec");
    lv_label_set_text(objects.system_version, "0.5.24-corbet");

    loadScreen(SCREEN_ID_HOME_SCREEN);

    static const struct {
        const char *file;
        uint8_t badge;
        uint8_t header_icon;
        const char *header;
        uint8_t icons[3];
        uint8_t icon_count;
        uint8_t spot;
        uint8_t extra;
        const char *home_act;
        const char *tx;
        const char *rx;
        const char *hdmi;
        uint8_t hdmi_tone;
        const char *usb;
        uint8_t usb_tone;
        const char *link;
        uint8_t link_tone;
        const char *sd;
        uint8_t sd_tone;
        const char *ram;
        uint8_t ram_tone;
        const char *sec;
        uint8_t sec_tone;
        bool sec_up;
    } cases[] = {
        {"01-copilot-spotlight-claude", 2U, JETKVM_ACT_ICON_TAILSCALE, "Ctrl +2",
         {JETKVM_ACT_ICON_TAILSCALE, JETKVM_ACT_ICON_CLAUDE, JETKVM_ACT_ICON_GEMINI},
         3U, 1U, 0U, "Ctrl: Claude Opus 4.6", "14.2M", "620k",
         "1080p60", 1U, "HID+USB", 1U, "-52", 1U, "120K", 1U, "188K", 1U, "48", 3U, false},
        {"02-copilot-spotlight-you", 2U, JETKVM_ACT_ICON_TAILSCALE, "Ctrl +2",
         {JETKVM_ACT_ICON_TAILSCALE, JETKVM_ACT_ICON_CLAUDE, JETKVM_ACT_ICON_GEMINI},
         3U, 0U, 0U, "Tailscale 14.2M/620k", "14.2M", "620k",
         "1440p30", 1U, "HID+USB", 1U, "-54", 1U, "120K", 1U, "188K", 1U, "4h12m", 2U, true},
        {"03-three-mcps-viewing", 1U, JETKVM_ACT_ICON_GEMINI, "3 View",
         {JETKVM_ACT_ICON_GEMINI, JETKVM_ACT_ICON_OPENAI, JETKVM_ACT_ICON_CODEX},
         3U, 0U, 0U, "Gemini 3.1 Pro", "640k", "92k",
         "1080p30", 1U, "HID", 1U, "ETH", 1U, "86K", 1U, "172K", 1U, "92", 2U, false},
        {"04-four-mcps-overflow", 2U, JETKVM_ACT_ICON_CLAUDE, "Ctrl +3",
         {JETKVM_ACT_ICON_CLAUDE, JETKVM_ACT_ICON_GEMINI, JETKVM_ACT_ICON_CURSOR},
         3U, 0U, 1U, "Ctrl: Claude Opus 4.6", "1.8M", "340k",
         "4K30", 1U, "HID+USB", 1U, "-68", 4U, "240K", 1U, "92K", 4U, "!3", 5U, false},
        {"05-cloud-plus-two-mcps", 1U, JETKVM_ACT_ICON_CLOUD, "You +2",
         {JETKVM_ACT_ICON_CLOUD, JETKVM_ACT_ICON_ANTIGRAVITY, JETKVM_ACT_ICON_LOCAL},
         3U, 2U, 0U, "DeepSeek-R1", "8.6M", "310k",
         "No Sync", 4U, "Off", 5U, "-81", 5U, "RAM", 4U, "184K", 1U, "12m", 2U, true},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        jetkvm_screen_activity_apply_header(cases[i].badge, cases[i].header_icon,
                                            cases[i].header, 1U, false);
        jetkvm_screen_activity_view_t view = {
            .badge_kind = cases[i].badge,
            .icon_id = cases[i].header_icon,
            .status_viewer_icon_id = JETKVM_ACT_ICON_TAILSCALE,
            .home_icon_ids = {cases[i].icons[0], cases[i].icons[1],
                              cases[i].icons[2]},
            .home_icon_count = cases[i].icon_count,
            .home_spotlight_index = cases[i].spot,
            .home_extra_count = cases[i].extra,
            .home_activity = cases[i].home_act,
            .home_tx = cases[i].tx,
            .home_rx = cases[i].rx,
            .status_viewer = "Tailscale 100.64.0.12",
            .status_traffic = "TX 14.2M / RX 620k (SD)",
            .hdmi_detail = cases[i].hdmi,
            .hdmi_tone = cases[i].hdmi_tone,
            .usb_detail = cases[i].usb,
            .usb_tone = cases[i].usb_tone,
            .link_badge = cases[i].link,
            .link_tone = cases[i].link_tone,
            .sd_pill = cases[i].sd,
            .sd_tone = cases[i].sd_tone,
            .ram_pill = cases[i].ram,
            .ram_tone = cases[i].ram_tone,
            .sec_pill = cases[i].sec,
            .sec_tone = cases[i].sec_tone,
            .sec_is_uptime = cases[i].sec_up,
        };
        jetkvm_screen_activity_apply(&view);
        if (dump_frame(dir, cases[i].file) != 0) {
            return 1;
        }
    }

    loadScreen(SCREEN_ID_STATUS_SCREEN);
    jetkvm_screen_activity_view_t status_view = {
        .badge_kind = 2U,
        .icon_id = JETKVM_ACT_ICON_TAILSCALE,
        .status_viewer_icon_id = JETKVM_ACT_ICON_TAILSCALE,
        .active_agent_total = 3U,
        .status_agent_icon_ids = {JETKVM_ACT_ICON_CLAUDE,
                                  JETKVM_ACT_ICON_GEMINI,
                                  JETKVM_ACT_ICON_OPENAI},
        .status_agent_count = 3U,
        .status_agents = {"Claude Code (Opus 4.6) [Ctrl]",
                          "Antigravity (Gemini 3.1) [View]",
                          "Codex (GPT-5.4) [View]"},
        .home_tx = "14.2M",
        .home_rx = "620k",
        .status_viewer = "Tailscale 100.64.0.12",
        .status_traffic = "TX 14.2M / RX 620k (SD)",
    };
    jetkvm_screen_activity_apply(&status_view);
    if (objects.status_items_container != NULL) {
        lv_obj_update_layout(objects.status_screen);
        lv_coord_t bottom =
            lv_obj_get_scroll_bottom(objects.status_items_container);
        lv_coord_t target = bottom > 48 ? bottom - 48 : 0;
        lv_obj_scroll_to_y(objects.status_items_container, target, LV_ANIM_OFF);
    }
    if (dump_frame(dir, "06-status-menu-multi-agents") != 0) {
        return 1;
    }

    loadScreen(SCREEN_ID_HOME_SCREEN);
    static const char *tx_samples[16] = {
        "1.2M", "2.4M", "3.8M", "6.1M", "8.4M", "5.2M", "7.9M", "11.4M",
        "13.8M", "12.1M", "9.6M", "10.4M", "14.2M", "13.5M", "11.8M", "14.6M"
    };
    jetkvm_screen_activity_view_t switch_view = {
        .badge_kind = 2U,
        .icon_id = JETKVM_ACT_ICON_TAILSCALE,
        .status_viewer_icon_id = JETKVM_ACT_ICON_TAILSCALE,
        .active_agent_total = 3U,
        .status_agent_icon_ids = {JETKVM_ACT_ICON_CLAUDE,
                                  JETKVM_ACT_ICON_GEMINI,
                                  JETKVM_ACT_ICON_OPENAI},
        .status_agent_count = 3U,
        .status_agents = {"Claude Opus 4.6 [Ctrl]",
                          "Antigravity 3.1 [View]",
                          "Codex GPT-5.4 [View]"},
        .home_tx = "14.6M",
        .home_rx = "640k",
        .status_viewer = "Tailscale 100.64.0.12",
        .link_badge = "-52 dBm",
        .link_tone = 1U,
        .ram_pill = "188K",
        .ram_tone = 1U,
    };
    for (size_t i = 0U; i < 16U; ++i) {
        switch_view.home_tx = tx_samples[i];
        jetkvm_screen_activity_apply(&switch_view);
    }

    jetkvm_screen_activity_set_view_mode(JETKVM_HOME_VIEW_AI_OPS);
    if (dump_frame(dir, "07-home-view-ai-ops") != 0) {
        return 1;
    }

    jetkvm_screen_activity_set_view_mode(JETKVM_HOME_VIEW_NETWORK);
    if (dump_frame(dir, "08-home-view-network-live") != 0) {
        return 1;
    }

    jetkvm_screen_desk_card_t desk = {
        .title = "MacBook M5 Pro",
        .tag = "LIVE",
        .value = "37.3 GB",
        .tone = 3U,
        .bars = {42, 48, 52, 55, 61, 58, 63, 70, 74, 72, 68, 75, 78, 77, 76, 78},
        .bar_count = 16U,
        .row_keys = {"CPU", "Battery", "Swap"},
        .row_vals = {"14%", "100%", "8.5G"},
        .row_count = 3U,
        .ttl_sec = 30U,
        .activate = true,
    };
    jetkvm_screen_set_desk_card(&desk);
    jetkvm_screen_activity_apply(&switch_view);
    if (dump_frame(dir, "09-home-view-desk-hub") != 0) {
        return 1;
    }

    host_ui_start_buttons();
    jetkvm_screen_buttons_set_rotation(0);
    jetkvm_screen_activity_apply_header(3U, JETKVM_ACT_ICON_TAILSCALE,
                                        "Tailscale", 1U, true);
    jetkvm_screen_desk_card_t unraid_aged = {
        .title = "Alexandria Unraid",
        .tag = "LIVE",
        .value = "82.3%",
        .tone = 1U,
        .bars = {82, 82, 82, 82},
        .bar_count = 4U,
        .row_keys = {"Array", "SSD", "State"},
        .row_vals = {"89.8/109.1 TB", "515/952 GB", "STARTED"},
        .row_count = 3U,
        .ttl_sec = 30U,
        .age_sec = 840U,
        .activate = true,
    };
    jetkvm_screen_set_desk_card(&unraid_aged);
    jetkvm_screen_activity_apply(&switch_view);
    if (dump_frame(dir, "10-home-view-desk-hub-aged-strip") != 0) {
        return 1;
    }

    unraid_aged.age_sec = 0U;
    jetkvm_screen_set_desk_card(&unraid_aged);
    jetkvm_screen_activity_apply(&switch_view);
    if (dump_frame(dir, "11-home-view-desk-hub-live-strip") != 0) {
        return 1;
    }

    jetkvm_screen_activity_set_view_mode(JETKVM_HOME_VIEW_OVERVIEW);
    printf("multi-actor showcase rendered: 11 frames in %s\n", dir);
    return 0;
}
