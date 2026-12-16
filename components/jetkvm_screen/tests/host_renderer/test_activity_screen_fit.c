#include <stdbool.h>
#include <stdio.h>

#include <lvgl.h>

#include "assets/activity_icons.h"
#include "host_ui.h"
#include "jetkvm_screen_activity.h"
#include "jetkvm_screen_buttons.h"
#include "screens.h"
#include "ui.h"

static int s_failures;

static void check_header_fit(const char *layout,
                             uint8_t badge_kind,
                             uint8_t icon_id,
                             const char *header_status,
                             bool cloud_configured)
{
    jetkvm_screen_activity_apply_header(badge_kind, icon_id, header_status, 1U,
                                        cloud_configured);
    lv_obj_update_layout(objects.home_screen);

    lv_area_t logo_box, status_box;
    lv_obj_get_coords(objects.home_header_logo, &logo_box);
    lv_obj_get_coords(lv_obj_get_parent(objects.cloud_status_label), &status_box);

    if (logo_box.x2 + 2 > status_box.x1) {
        ++s_failures;
        fprintf(stderr,
                "%s: header \"%s\" (cloud=%d) collides with logo (logo.x2=%d, status.x1=%d)\n",
                layout, header_status, cloud_configured ? 1 : 0,
                (int)logo_box.x2, (int)status_box.x1);
    }
}

static void check_home_row_case(const char *layout,
                                const char *case_name,
                                const jetkvm_screen_activity_view_t *view)
{
    lv_obj_t *row = jetkvm_screen_activity_home_row();
    if (row == NULL) {
        ++s_failures;
        fprintf(stderr, "%s: activity home row missing\n", layout);
        return;
    }
    lv_area_t container_box, row_box;

    jetkvm_screen_activity_apply(view);
    lv_obj_update_layout(objects.home_screen);
    lv_obj_get_content_coords(objects.home_info_container, &container_box);
    lv_obj_get_coords(row, &row_box);
    if (lv_obj_has_flag(row, LV_OBJ_FLAG_HIDDEN) ||
        row_box.x2 > container_box.x2 || row_box.y2 > container_box.y2) {
        ++s_failures;
        fprintf(stderr,
                "%s: %s overflows container (row=%d,%d container=%d,%d)\n",
                layout, case_name, (int)row_box.x2, (int)row_box.y2,
                (int)container_box.x2, (int)container_box.y2);
    }
}

static void check_home_row_fit(const char *layout)
{
    jetkvm_screen_activity_view_t traffic = {
        .badge_kind = 3U,
        .icon_id = JETKVM_ACT_ICON_TAILSCALE,
        .status_viewer_icon_id = JETKVM_ACT_ICON_TAILSCALE,
        .home_tx = "12.4M",
        .home_rx = "840k",
        .status_viewer = "Tailscale 100.64.0.12",
        .status_agent = "None",
        .status_traffic = "TX 12.4M / RX 840k (SD)",
    };
    check_home_row_case(layout, "traffic row", &traffic);

    jetkvm_screen_activity_view_t single = {
        .badge_kind = 1U,
        .icon_id = JETKVM_ACT_ICON_GEMINI,
        .status_viewer_icon_id = JETKVM_ACT_ICON_TAILSCALE,
        .home_icon_ids = {JETKVM_ACT_ICON_GEMINI},
        .home_icon_count = 1U,
        .home_activity = "Antigravity - Gemini 3.1 Pro",
        .home_tx = "24k",
        .home_rx = "31k",
        .status_viewer = "Tailscale 100.64.0.12",
        .status_traffic = "TX 24k / RX 31k (SD)",
    };
    check_home_row_case(layout, "1-icon agent row", &single);

    jetkvm_screen_activity_view_t multi_overflow = {
        .badge_kind = 2U,
        .icon_id = JETKVM_ACT_ICON_CLAUDE,
        .status_viewer_icon_id = JETKVM_ACT_ICON_TAILSCALE,
        .home_icon_ids = {JETKVM_ACT_ICON_TAILSCALE, JETKVM_ACT_ICON_CLAUDE,
                          JETKVM_ACT_ICON_GEMINI},
        .home_icon_count = 3U,
        .home_spotlight_index = 1U,
        .home_extra_count = 2U,
        .active_agent_total = 4U,
        .status_agent_icon_ids = {JETKVM_ACT_ICON_CLAUDE,
                                  JETKVM_ACT_ICON_GEMINI,
                                  JETKVM_ACT_ICON_OPENAI},
        .status_agent_count = 3U,
        .status_agents = {"Claude Code (Claude Opus 4.6) [Ctrl]",
                          "Antigravity (Gemini 3.1 Pro) [View]",
                          "Codex (GPT-5.4) [View]"},
        .home_activity = "Ctrl: Claude Opus 4.6",
        .home_tx = "14.2M",
        .home_rx = "620k",
        .status_viewer = "Tailscale 100.64.0.12",
        .status_traffic = "TX 14.2M / RX 620k (SD)",
        .hdmi_detail = "1080p60",
        .hdmi_tone = 1U,
        .usb_detail = "HID+USB",
        .usb_tone = 1U,
        .link_badge = "-52",
        .link_tone = 1U,
        .sd_pill = "120K",
        .sd_tone = 1U,
        .ram_pill = "188K",
        .ram_tone = 1U,
        .sec_pill = "4h12m",
        .sec_tone = 2U,
        .sec_is_uptime = true,
    };
    check_home_row_case(layout, "3-icon +2 multi-actor row", &multi_overflow);
}

static void check_all_states(const char *layout)
{
    static const struct {
        uint8_t badge;
        uint8_t icon;
        const char *text;
    } headers[] = {
        {3U, JETKVM_ACT_ICON_TAILSCALE, "Tailscale"},
        {3U, JETKVM_ACT_ICON_CLOUD, "Cloud"},
        {3U, JETKVM_ACT_ICON_EYE, "LAN"},
        {3U, JETKVM_ACT_ICON_HOTSPOT, "Hotspot"},
        {1U, JETKVM_ACT_ICON_GEMINI, "View"},
        {1U, JETKVM_ACT_ICON_GEMINI, "3 View"},
        {1U, JETKVM_ACT_ICON_TAILSCALE, "You +2"},
        {2U, JETKVM_ACT_ICON_TAILSCALE, "You+Ctrl"},
        {2U, JETKVM_ACT_ICON_CLAUDE, "Control"},
        {2U, JETKVM_ACT_ICON_CLAUDE, "Ctrl +3"},
        {2U, JETKVM_ACT_ICON_OPENAI, "Ctrl +1"},
        {2U, JETKVM_ACT_ICON_CURSOR, "Control"},
        {1U, JETKVM_ACT_ICON_LOCAL, "View"},
        {0U, JETKVM_ACT_ICON_NONE, ""},
    };
    for (size_t i = 0; i < sizeof(headers) / sizeof(headers[0]); ++i) {
        check_header_fit(layout, headers[i].badge, headers[i].icon,
                         headers[i].text, false);
        check_header_fit(layout, headers[i].badge, headers[i].icon,
                         headers[i].text, true);
    }
    check_home_row_fit(layout);
}

int main(void)
{
    if (!host_ui_start()) {
        fprintf(stderr, "cannot create LVGL display\n");
        return 1;
    }
    loadScreen(SCREEN_ID_HOME_SCREEN);
    check_all_states("no strip");

    host_ui_start_buttons();
    static const uint16_t turns[] = {0, 90, 180, 270};
    for (size_t i = 0; i < sizeof(turns) / sizeof(turns[0]); ++i) {
        char layout[32];
        snprintf(layout, sizeof(layout), "strip at %u degrees",
                 (unsigned)turns[i]);
        jetkvm_screen_buttons_set_rotation(turns[i]);
        check_all_states(layout);
    }

    if (s_failures != 0) {
        fprintf(stderr, "activity screen fit: %d failures\n", s_failures);
        return 1;
    }
    printf("activity screen fit: OK\n");
    return 0;
}
