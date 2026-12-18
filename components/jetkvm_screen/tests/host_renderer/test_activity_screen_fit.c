#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <lvgl.h>

#include "assets/activity_icons.h"
#include "host_ui.h"
#include "jetkvm_screen_activity.h"
#include "jetkvm_screen_buttons.h"
#include "jetkvm_screen_orientation.h"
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

static bool tree_has_text(lv_obj_t *root, const char *needle)
{
    if (root == NULL) {
        return false;
    }
    if (lv_obj_check_type(root, &lv_label_class)) {
        const char *txt = lv_label_get_text(root);
        if (txt != NULL && strcmp(txt, needle) == 0) {
            return true;
        }
    }
    uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; ++i) {
        if (tree_has_text(lv_obj_get_child(root, (int32_t)i), needle)) {
            return true;
        }
    }
    return false;
}

static bool tree_has_substr(lv_obj_t *root, const char *sub)
{
    if (root == NULL) {
        return false;
    }
    if (lv_obj_check_type(root, &lv_label_class)) {
        const char *txt = lv_label_get_text(root);
        if (txt != NULL && strstr(txt, sub) != NULL) {
            return true;
        }
    }
    uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; ++i) {
        if (tree_has_substr(lv_obj_get_child(root, (int32_t)i), sub)) {
            return true;
        }
    }
    return false;
}

static void check_children_fit(const char *layout,
                               const char *view_name,
                               lv_obj_t *panel,
                               const lv_area_t *bounds)
{
    uint32_t n = lv_obj_get_child_count(panel);
    for (uint32_t i = 0; i < n; ++i) {
        lv_obj_t *child = lv_obj_get_child(panel, (int32_t)i);
        if (lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) {
            continue;
        }
        lv_area_t cbox;
        lv_obj_get_coords(child, &cbox);
        if (cbox.x1 < bounds->x1 || cbox.x2 > bounds->x2 ||
            cbox.y1 < bounds->y1 || cbox.y2 > bounds->y2) {
            ++s_failures;
            fprintf(stderr,
                    "%s: %s child %u overflows panel (child=%d..%d,%d..%d panel=%d..%d,%d..%d)\n",
                    layout, view_name, (unsigned)i,
                    (int)cbox.x1, (int)cbox.x2, (int)cbox.y1, (int)cbox.y2,
                    (int)bounds->x1, (int)bounds->x2, (int)bounds->y1, (int)bounds->y2);
        }
    }
}

static void check_switchable_views_fit(const char *layout,
                                       bool has_strip,
                                       uint16_t degrees)
{
    jetkvm_screen_activity_view_t view = {
        .badge_kind = 3U,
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
    jetkvm_screen_desk_card_t card = {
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
        .activate = false,
    };
    jetkvm_screen_set_desk_card(&card);
    jetkvm_screen_activity_apply(&view);

    static const struct {
        uint8_t mode;
        const char *name;
    } modes[] = {
        {JETKVM_HOME_VIEW_AI_OPS, "AI Ops view"},
        {JETKVM_HOME_VIEW_NETWORK, "Network view"},
        {JETKVM_HOME_VIEW_DESK_HUB, "Desk Hub view"},
    };
    const jetkvm_screen_rect_t pillar =
        jetkvm_screen_pillar_rect(degrees, 0, 52, 26, 188);

    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        jetkvm_screen_activity_set_view_mode(modes[i].mode);
        lv_obj_update_layout(objects.home_screen);
        lv_obj_t *panel = jetkvm_screen_activity_view_panel(modes[i].mode);
        if (panel == NULL || lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN)) {
            ++s_failures;
            fprintf(stderr, "%s: %s panel missing or hidden\n", layout, modes[i].name);
            continue;
        }
        lv_area_t box, inside;
        lv_obj_get_coords(panel, &box);
        lv_obj_get_content_coords(objects.home_screen, &inside);
        bool clear = !has_strip ||
                     box.x2 < pillar.x || box.x1 >= pillar.x + pillar.w ||
                     box.y2 < pillar.y || box.y1 >= pillar.y + pillar.h;
        if (box.x1 < inside.x1 || box.x2 > inside.x2 ||
            box.y2 > inside.y2 || !clear) {
            ++s_failures;
            fprintf(stderr,
                    "%s: %s overlaps bounds or strip (panel=%d..%d,%d..%d inside=%d..%d,%d..%d pillar=%d,%d %dx%d)\n",
                    layout, modes[i].name,
                    (int)box.x1, (int)box.x2, (int)box.y1, (int)box.y2,
                    (int)inside.x1, (int)inside.x2, (int)inside.y1, (int)inside.y2,
                    pillar.x, pillar.y, pillar.w, pillar.h);
        }
        check_children_fit(layout, modes[i].name, panel, &box);
    }

    lv_obj_t *ai_panel = jetkvm_screen_activity_view_panel(JETKVM_HOME_VIEW_AI_OPS);
    if (!tree_has_substr(ai_panel, "100.64.0.12 (TS)")) {
        ++s_failures;
        fprintf(stderr, "%s: AI Ops did not preserve full Tailscale IP\n", layout);
    }

    lv_obj_t *desk_panel = jetkvm_screen_activity_view_panel(JETKVM_HOME_VIEW_DESK_HUB);
    if (!tree_has_text(desk_panel, "14m ago") || tree_has_substr(desk_panel, "STALE")) {
        ++s_failures;
        fprintf(stderr, "%s: Desk Hub aged state did not render '14m ago' cleanly\n", layout);
    }

    card.age_sec = 0U;
    jetkvm_screen_set_desk_card(&card);
    jetkvm_screen_activity_apply(&view);
    if (!tree_has_text(desk_panel, "Live")) {
        ++s_failures;
        fprintf(stderr, "%s: Desk Hub live state did not render 'Live'\n", layout);
    }

    snprintf(card.tag, sizeof(card.tag), "SIM");
    card.age_sec = 840U;
    jetkvm_screen_set_desk_card(&card);
    jetkvm_screen_activity_apply(&view);
    if (!tree_has_text(desk_panel, "Sim 14m ago")) {
        ++s_failures;
        fprintf(stderr, "%s: Desk Hub aged simulated state did not render 'Sim 14m ago'\n", layout);
    }

    jetkvm_screen_activity_set_view_mode(JETKVM_HOME_VIEW_OVERVIEW);
    lv_obj_update_layout(objects.home_screen);
}

static void check_all_states(const char *layout, bool has_strip, uint16_t degrees)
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
    check_switchable_views_fit(layout, has_strip, degrees);
}

int main(void)
{
    if (!host_ui_start()) {
        fprintf(stderr, "cannot create LVGL display\n");
        return 1;
    }
    loadScreen(SCREEN_ID_HOME_SCREEN);
    check_all_states("no strip", false, 0);

    host_ui_start_buttons();
    static const uint16_t turns[] = {0, 90, 180, 270};
    for (size_t i = 0; i < sizeof(turns) / sizeof(turns[0]); ++i) {
        char layout[32];
        snprintf(layout, sizeof(layout), "strip at %u degrees",
                 (unsigned)turns[i]);
        jetkvm_screen_buttons_set_rotation(turns[i]);
        check_all_states(layout, true, turns[i]);
    }

    if (s_failures != 0) {
        fprintf(stderr, "activity screen fit: %d failures\n", s_failures);
        return 1;
    }
    printf("activity screen fit: OK\n");
    return 0;
}
