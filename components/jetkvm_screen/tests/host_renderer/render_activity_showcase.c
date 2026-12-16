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
    const char *dir = argc > 1 ? argv[1] : "/tmp/jetkvm-activity-showcase";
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
        uint8_t icon;
        const char *header;
        const char *home_act;
        const char *tx;
        const char *rx;
    } cases[] = {
        {"01-claude-opus-control", 2U, JETKVM_ACT_ICON_CLAUDE, "Control",
         "Claude Code - Claude Opus 4.6", "1.4M", "280k"},
        {"02-gemini-pro-view", 1U, JETKVM_ACT_ICON_GEMINI, "View",
         "Antigravity - Gemini 3.1 Pro", "420k", "64k"},
        {"03-openai-gpt54-control", 2U, JETKVM_ACT_ICON_OPENAI, "Control",
         "Codex - GPT-5.4", "980k", "190k"},
        {"04-codex-agent-view", 1U, JETKVM_ACT_ICON_CODEX, "View",
         "Codex: Inspected terminal", "310k", "48k"},
        {"05-antigravity-view", 1U, JETKVM_ACT_ICON_ANTIGRAVITY, "View",
         "Antigravity: Read device status", "180k", "24k"},
        {"06-cursor-control", 2U, JETKVM_ACT_ICON_CURSOR, "Control",
         "Cursor: Clicked 640,420", "1.1M", "210k"},
        {"07-local-ollama-view", 1U, JETKVM_ACT_ICON_LOCAL, "View",
         "Ollama - DeepSeek-R1", "260k", "42k"},
        {"08-user-tailscale", 3U, JETKVM_ACT_ICON_TAILSCALE, "Tailscale",
         "", "14.2M", "620k"},
        {"09-user-cloud", 3U, JETKVM_ACT_ICON_CLOUD, "Cloud",
         "", "8.6M", "310k"},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        jetkvm_screen_activity_apply_header(cases[i].badge, cases[i].icon,
                                            cases[i].header, 1U, false);
        jetkvm_screen_activity_apply(cases[i].badge, cases[i].icon,
                                     JETKVM_ACT_ICON_TAILSCALE,
                                     cases[i].icon, cases[i].home_act,
                                     cases[i].tx, cases[i].rx,
                                     "Tailscale 100.64.0.12",
                                     "Claude Code (Claude Opus 4.6)",
                                     "TX 14.2M / RX 620k (SD)", false, false);
        if (dump_frame(dir, cases[i].file) != 0) {
            return 1;
        }
    }

    loadScreen(SCREEN_ID_STATUS_SCREEN);
    jetkvm_screen_activity_apply(3U, JETKVM_ACT_ICON_TAILSCALE,
                                 JETKVM_ACT_ICON_TAILSCALE,
                                 JETKVM_ACT_ICON_CLAUDE, "", "14.2M", "620k",
                                 "Tailscale 100.64.0.12",
                                 "Claude Code (Claude Opus 4.6)",
                                 "TX 14.2M / RX 620k (SD)", false, false);
    if (objects.device_id_container != NULL) {
        lv_obj_t *list = lv_obj_get_parent(objects.device_id_container);
        lv_obj_update_layout(objects.status_screen);
        lv_obj_scroll_to_y(list, 1000, LV_ANIM_OFF);
    }
    if (dump_frame(dir, "10-status-menu") != 0) {
        return 1;
    }

    printf("activity showcase rendered: 10 frames in %s\n", dir);
    return 0;
}
