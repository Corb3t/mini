#include "jetkvm_screen_mac_faces.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static float chan_lin(uint8_t c8)
{
    float s = (float)c8 / 255.0f;
    return s <= 0.04045f ? (s / 12.92f) : powf((s + 0.055f) / 1.055f, 2.4f);
}

static float px_lum(uint16_t p)
{
    uint8_t r = (uint8_t)(((p >> 11) & 0x1FU) * 255U / 31U);
    uint8_t g = (uint8_t)(((p >> 5) & 0x3FU) * 255U / 63U);
    uint8_t b = (uint8_t)((p & 0x1FU) * 255U / 31U);
    return 0.2126f * chan_lin(r) + 0.7152f * chan_lin(g) + 0.0722f * chan_lin(b);
}

static float max_region_contrast(const uint16_t *fb, uint16_t bg,
                                 int x0, int y0, int x1, int y1)
{
    float lb = px_lum(bg);
    float best = 1.0f;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            float lf = px_lum(fb[y * 240 + x]);
            float hi = lf > lb ? lf : lb;
            float lo = lf > lb ? lb : lf;
            float cr = (hi + 0.05f) / (lo + 0.05f);
            if (cr > best) {
                best = cr;
            }
        }
    }
    return best;
}

static uint16_t s_fb[JETKVM_MAC_FACE_WIDTH * JETKVM_MAC_FACE_HEIGHT];
static uint16_t s_strip_fb[JETKVM_MAC_FACE_WIDTH * JETKVM_MAC_FACE_HEIGHT];
static uint16_t s_tile_buf[256 * 40];

static void assert_strip_matches(const jetkvm_screen_mac_telemetry_t *t)
{
    const int fw = (int)JETKVM_MAC_FACE_WIDTH;
    const int fh = (int)JETKVM_MAC_FACE_HEIGHT;
    jetkvm_screen_mac_face_render(s_fb, t);
    const int heights[2] = { 40, 17 };
    for (int hi = 0; hi < 2; ++hi) {
        int sh = heights[hi];
        memset(s_strip_fb, 0xA5, sizeof(s_strip_fb));
        for (int y0 = 0; y0 < fh; y0 += sh) {
            int y1 = y0 + sh;
            if (y1 > fh) y1 = fh;
            jetkvm_screen_mac_face_render_strip(
                s_strip_fb + y0 * fw, fw, 0, y0, fw, y1, t);
        }
        assert(memcmp(s_fb, s_strip_fb, sizeof(s_fb)) == 0);
    }
    memset(s_strip_fb, 0x5A, sizeof(s_strip_fb));
    for (int y0 = 0; y0 < fh; y0 += 37) {
        int y1 = y0 + 37;
        if (y1 > fh) y1 = fh;
        for (int x0 = 0; x0 < fw; x0 += 113) {
            int x1 = x0 + 113;
            if (x1 > fw) x1 = fw;
            memset(s_tile_buf, 0x3C, sizeof(s_tile_buf));
            jetkvm_screen_mac_face_render_strip(s_tile_buf, 256, x0, y0, x1, y1, t);
            for (int y = y0; y < y1; ++y) {
                memcpy(s_strip_fb + y * fw + x0,
                       s_tile_buf + (y - y0) * 256,
                       (size_t)(x1 - x0) * sizeof(uint16_t));
            }
        }
    }
    assert(memcmp(s_fb, s_strip_fb, sizeof(s_fb)) == 0);
}

static void assert_port_bar_strip_matches(uint8_t style, int8_t hdmi, int8_t usb,
                                          int16_t sessions, uint8_t issue,
                                          uint8_t contrast, uint32_t age_sec)
{
    const int fw = (int)JETKVM_MAC_FACE_WIDTH;
    const int bh = (int)JETKVM_PORT_BAR_HEIGHT;
    uint16_t ref[JETKVM_MAC_FACE_WIDTH * JETKVM_PORT_BAR_HEIGHT];
    uint16_t got[JETKVM_MAC_FACE_WIDTH * JETKVM_PORT_BAR_HEIGHT];
    memset(ref, 0, sizeof(ref));
    memset(got, 0xA5, sizeof(got));
    jetkvm_screen_port_bar_render_styled(ref, bh, style,
                                         hdmi, usb, sessions, issue, contrast, age_sec);
    for (int y0 = 0; y0 < bh; y0 += 11) {
        int y1 = y0 + 11;
        if (y1 > bh) y1 = bh;
        jetkvm_screen_port_bar_render_styled_strip(
            got + y0 * fw, fw, 0, y0, fw, y1,
            style, hdmi, usb, sessions, issue, contrast, age_sec);
    }
    assert(memcmp(ref, got, sizeof(ref)) == 0);
}

static int count_non_bg(const uint16_t *fb, uint16_t bg, int x0, int y0, int x1, int y1)
{
    int n = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            if (fb[y * 240 + x] != bg) {
                ++n;
            }
        }
    }
    return n;
}

static void write_ppm(const char *path, const uint16_t *fb)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    fprintf(fp, "P6\n240 240\n255\n");
    for (int i = 0; i < 240 * 240; ++i) {
        uint16_t p = fb[i];
        uint8_t rgb[3] = {
            (uint8_t)(((p >> 11) & 0x1FU) * 255U / 31U),
            (uint8_t)(((p >> 5) & 0x3FU) * 255U / 63U),
            (uint8_t)((p & 0x1FU) * 255U / 31U),
        };
        fwrite(rgb, 1, 3, fp);
    }
    fclose(fp);
}

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : NULL;
    assert(jetkvm_mac_face_from_name("pulse") == JETKVM_MAC_FACE_PULSE);
    assert(jetkvm_mac_face_from_name("mac_twin_dials") == JETKVM_MAC_FACE_TWIN_DIALS);
    assert(jetkvm_mac_face_from_name("channels") == JETKVM_MAC_FACE_CHANNELS);
    assert(jetkvm_mac_face_from_name("traffic") == JETKVM_MAC_FACE_TRAFFIC);
    assert(jetkvm_mac_face_from_name("agent_watch") == JETKVM_MAC_FACE_AGENT_WATCH);
    assert(jetkvm_mac_face_from_name("mosaic") == JETKVM_MAC_FACE_MOSAIC);
    assert(jetkvm_mac_face_from_name("unknown") == JETKVM_MAC_FACE_NONE);

    jetkvm_screen_mac_telemetry_t t;
    memset(&t, 0, sizeof(t));
    t.cpu = 42;
    t.ram = 68;
    t.down_tenths = 124;
    t.up_tenths = 28;
    t.agents = 2;
    t.calls = 22;
    t.tick = 1;
    t.hist_count = 60;
    for (int i = 0; i < 60; ++i) {
        t.hist_cpu[i] = (uint8_t)(20 + (i * 37) % 65);
        t.hist_ram[i] = (uint8_t)(64 + (i % 8));
        t.hist_down_tenths[i] = (uint16_t)(30 + (i * 19) % 140);
        t.hist_up_tenths[i] = (uint16_t)(10 + (i * 11) % 50);
        t.hist_agents[i] = (uint8_t)((i % 15) < 5 ? 1 : 2);
        t.hist_calls[i] = (uint8_t)((i % 4) == 0 ? 2 : 0);
    }

    static const struct {
        int8_t hdmi;
        int8_t usb;
        int16_t sessions;
        uint8_t issue;
    } bar_cases[JETKVM_MAC_FACE_COUNT] = {
        { 1, 1, 0, JETKVM_LINK_ISSUE_NONE },
        { 1, 1, 1, JETKVM_LINK_ISSUE_NONE },
        { 0, 1, 0, JETKVM_LINK_ISSUE_NONE },
        { 1, 0, 0, JETKVM_LINK_ISSUE_NONE },
        { 0, 0, 0, JETKVM_LINK_ISSUE_NONE },
        { 1, 1, 2, JETKVM_LINK_ISSUE_STALE },
    };

    for (uint8_t layout = 1; layout <= JETKVM_MAC_FACE_COUNT; ++layout) {
        t.layout = layout;
        t.missing = false;
        t.port_status_set = true;
        t.hdmi_state = bar_cases[layout - 1].hdmi;
        t.usb_state = bar_cases[layout - 1].usb;
        t.sessions = bar_cases[layout - 1].sessions;
        t.link_issue = bar_cases[layout - 1].issue;
        jetkvm_screen_mac_face_render(s_fb, &t);
        uint16_t bar_bg = s_fb[0];
        uint16_t body_bg = s_fb[40 * 240 + 239];
        assert(count_non_bg(s_fb, bar_bg, 0, 0, 240, 35) > 200);
        assert(count_non_bg(s_fb, body_bg, 0, 36, 120, 138) > 150);
        assert(count_non_bg(s_fb, body_bg, 120, 36, 240, 138) > 150);
        assert(count_non_bg(s_fb, body_bg, 0, 138, 120, 240) > 150);
        assert(count_non_bg(s_fb, body_bg, 120, 138, 240, 240) > 150);
        if (out_dir != NULL) {
            char p[256];
            snprintf(p, sizeof(p), "%s/%s.ppm", out_dir, jetkvm_mac_face_name(layout));
            write_ppm(p, s_fb);
        }
    }

    t.layout = JETKVM_MAC_FACE_PULSE;
    t.missing = true;
    t.port_status_set = true;
    t.hdmi_state = -1;
    t.usb_state = -1;
    t.sessions = -1;
    t.link_issue = JETKVM_LINK_ISSUE_OFFLINE;
    jetkvm_screen_mac_face_render(s_fb, &t);
    assert(count_non_bg(s_fb, s_fb[0], 0, 0, 240, 35) > 200);
    assert(count_non_bg(s_fb, s_fb[40 * 240], 0, 36, 240, 240) > 600);
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/missing.ppm", out_dir);
        write_ppm(p, s_fb);
    }

    assert(jetkvm_mac_face_from_name("bambu_build_plate") == JETKVM_BAMBU_FACE_BUILD_PLATE);
    assert(jetkvm_mac_face_from_name("unraid_array_bay") == JETKVM_UNRAID_FACE_ARRAY_BAY);
    uint8_t f0 = 0, l0 = 0;
    jetkvm_face_family_bounds(JETKVM_BAMBU_FACE_SPOOL_RACK, &f0, &l0);
    assert(f0 == JETKVM_BAMBU_FACE_BUILD_PLATE && l0 == JETKVM_BAMBU_FACE_JOB_TICKET);
    jetkvm_face_family_bounds(JETKVM_UNRAID_FACE_TOPOLOGY, &f0, &l0);
    assert(f0 == JETKVM_UNRAID_FACE_ARRAY_BAY && l0 == JETKVM_UNRAID_FACE_STRIP_CHART);

    jetkvm_screen_mac_telemetry_t tb;
    memset(&tb, 0, sizeof(tb));
    tb.port_status_set = true;
    tb.hdmi_state = 1;
    tb.usb_state = 1;
    tb.sessions = 1;
    tb.tick = 4;
    tb.bambu.pct = 68;
    tb.bambu.layer = 272;
    tb.bambu.total_layers = 400;
    tb.bambu.z_tenths = 544;
    tb.bambu.nozzle_c = 220;
    tb.bambu.right_c = 38;
    tb.bambu.bed_c = 60;
    tb.bambu.chamber_c = 34;
    tb.bambu.active_spool = 1;
    tb.bambu.humidity = 15;
    snprintf(tb.bambu.job, sizeof(tb.bambu.job), "Ribbed vase");
    snprintf(tb.bambu.phase, sizeof(tb.bambu.phase), "Printing");
    snprintf(tb.bambu.eta, sizeof(tb.bambu.eta), "41m left");
    snprintf(tb.bambu.time_str, sizeof(tb.bambu.time_str), "41m");
    snprintf(tb.bambu.elapsed, sizeof(tb.bambu.elapsed), "2h 26m");
    snprintf(tb.bambu.material, sizeof(tb.bambu.material), "PLA");
    snprintf(tb.bambu.source, sizeof(tb.bambu.source), "A2");
    static const uint32_t sp_cols[4] = { 0xb699ffU, 0x56db84U, 0xfb644aU, 0xfbefcfU };
    static const uint8_t sp_lvls[4] = { 57, 74, 83, 28 };
    for (int i = 0; i < 4; ++i) {
        snprintf(tb.bambu.spools[i].slot, sizeof(tb.bambu.spools[i].slot), "A%d", i + 1);
        snprintf(tb.bambu.spools[i].material, sizeof(tb.bambu.spools[i].material), "PLA");
        tb.bambu.spools[i].color_hex = sp_cols[i];
        tb.bambu.spools[i].level = sp_lvls[i];
        tb.bambu.spools[i].has_level = true;
    }
    tb.bambu.hist_count = 60;
    for (int i = 0; i < 60; ++i) {
        tb.bambu.hist_hot[i] = (uint16_t)(218 + (i % 5));
        tb.bambu.hist_aux[i] = (uint16_t)(36 + (i % 4));
        tb.bambu.hist_plate[i] = (uint16_t)(59 + (i % 3));
        tb.bambu.hist_air[i] = (uint16_t)(33 + (i % 3));
    }
    for (uint8_t layout = JETKVM_BAMBU_FACE_BUILD_PLATE; layout <= JETKVM_BAMBU_FACE_JOB_TICKET; ++layout) {
        tb.layout = layout;
        tb.missing = false;
        jetkvm_screen_mac_face_render(s_fb, &tb);
        uint16_t bar_bg = s_fb[0];
        uint16_t body_bg = s_fb[239 * 240 + 239];
        assert(count_non_bg(s_fb, bar_bg, 0, 0, 240, 35) > 200);
        assert(count_non_bg(s_fb, body_bg, 0, 36, 240, 240) > 1500);
        if (out_dir != NULL) {
            char p[256];
            snprintf(p, sizeof(p), "%s/%s.ppm", out_dir, jetkvm_mac_face_name(layout));
            write_ppm(p, s_fb);
        }
    }

    jetkvm_screen_mac_telemetry_t tu;
    memset(&tu, 0, sizeof(tu));
    tu.port_status_set = true;
    tu.hdmi_state = 1;
    tu.usb_state = 1;
    tu.sessions = 0;
    tu.unraid.cpu = 12;
    tu.unraid.ram = 56;
    tu.unraid.capacity = 82;
    tu.unraid.used_tb_tenths = 898;
    tu.unraid.total_tb_tenths = 1091;
    tu.unraid.running = 47;
    tu.unraid.total_containers = 82;
    snprintf(tu.unraid.host, sizeof(tu.unraid.host), "Alexandria");
    tu.unraid.disk_count = 4;
    static const char *const dlbls[4] = { "ARR", "SCR", "SYS", "USB" };
    static const uint8_t dpcts[4] = { 82, 49, 45, 14 };
    for (int i = 0; i < 4; ++i) {
        snprintf(tu.unraid.disks[i].label, sizeof(tu.unraid.disks[i].label), "%s", dlbls[i]);
        tu.unraid.disks[i].pct = dpcts[i];
    }
    for (int i = 0; i < 16; ++i) {
        tu.unraid.cells[i] = i < 9 ? 1U : 0U;
    }
    tu.unraid.net_present = true;
    tu.unraid.down_mbps_tenths = 258;
    tu.unraid.up_mbps_tenths = 126;
    tu.unraid.net_bound_mbps = 50;
    tu.unraid.hist_count = 60;
    for (int i = 0; i < 60; ++i) {
        tu.unraid.hist_cpu[i] = (uint8_t)(10 + (i * 13) % 45);
        tu.unraid.hist_ram[i] = (uint8_t)(54 + (i % 6));
        tu.unraid.hist_rx_tenths[i] = (uint16_t)(40 + (i * 23) % 280);
        tu.unraid.hist_tx_tenths[i] = (uint16_t)(15 + (i * 11) % 140);
    }
    for (uint8_t layout = JETKVM_UNRAID_FACE_ARRAY_BAY; layout <= JETKVM_UNRAID_FACE_STRIP_CHART; ++layout) {
        tu.layout = layout;
        tu.missing = false;
        jetkvm_screen_mac_face_render(s_fb, &tu);
        uint16_t bar_bg = s_fb[0];
        uint16_t body_bg = s_fb[239 * 240 + 239];
        assert(count_non_bg(s_fb, bar_bg, 0, 0, 240, 35) > 200);
        assert(count_non_bg(s_fb, body_bg, 0, 36, 240, 240) > 1500);
        if (out_dir != NULL) {
            char p[256];
            snprintf(p, sizeof(p), "%s/%s.ppm", out_dir, jetkvm_mac_face_name(layout));
            write_ppm(p, s_fb);
        }
    }

    tu.layout = JETKVM_UNRAID_FACE_ARRAY_BAY;
    tu.missing = true;
    jetkvm_screen_mac_face_render(s_fb, &tu);
    assert(count_non_bg(s_fb, s_fb[239 * 240 + 239], 0, 36, 240, 240) > 600);
    tb.layout = JETKVM_BAMBU_FACE_BUILD_PLATE;
    tb.missing = true;
    jetkvm_screen_mac_face_render(s_fb, &tb);
    assert(count_non_bg(s_fb, s_fb[239 * 240 + 239], 0, 36, 240, 240) > 600);

    tb.missing = false;
    tb.bambu.idle = true;
    tb.bambu.done = false;
    tb.bambu.held = false;
    tb.bambu.pct = 0U;
    tb.bambu.layer = 0U;
    tb.bambu.total_layers = 0U;
    tb.bambu.z_tenths = 0U;
    snprintf(tb.bambu.job, sizeof(tb.bambu.job), "Ready");
    snprintf(tb.bambu.phase, sizeof(tb.bambu.phase), "Idle");
    snprintf(tb.bambu.eta, sizeof(tb.bambu.eta), "RH 16%%");
    snprintf(tb.bambu.time_str, sizeof(tb.bambu.time_str), "Ready");
    for (uint8_t layout = JETKVM_BAMBU_FACE_BUILD_PLATE;
         layout <= JETKVM_BAMBU_FACE_JOB_TICKET; ++layout) {
        tb.layout = layout;
        jetkvm_screen_mac_face_render(s_fb, &tb);
        assert(count_non_bg(s_fb, s_fb[239 * 240 + 239], 0, 36, 240, 240) > 1000);
    }

    jetkvm_screen_mac_telemetry_t t_net = t;
    t_net.missing = false;
    t_net.down_tenths = 32768U;
    t_net.up_tenths = 32768U;
    t_net.layout = JETKVM_MAC_FACE_CHANNELS;
    jetkvm_screen_mac_face_render(s_fb, &t_net);
    assert(count_non_bg(s_fb, s_fb[40 * 240 + 239], 12, 145, 108, 185) > 80);
    t_net.layout = JETKVM_MAC_FACE_MOSAIC;
    jetkvm_screen_mac_face_render(s_fb, &t_net);
    uint16_t divider_px = s_fb[140 * 240 + 119];
    for (int y = 165; y < 200; ++y) {
        assert(s_fb[y * 240 + 119] == divider_px);
    }
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/proof_mosaic_6553.ppm", out_dir);
        write_ppm(p, s_fb);
    }
    t_net.down_tenths = 65000U;
    t_net.up_tenths = 65000U;
    jetkvm_screen_mac_face_render(s_fb, &t_net);
    for (int y = 165; y < 200; ++y) {
        assert(s_fb[y * 240 + 119] == divider_px);
    }

    jetkvm_screen_mac_telemetry_t tb_edge = tb;
    tb_edge.missing = false;
    tb_edge.bambu.idle = false;
    tb_edge.bambu.pct = 80U;
    tb_edge.bambu.layer = 1024U;
    tb_edge.bambu.total_layers = 1280U;
    snprintf(tb_edge.bambu.job, sizeof(tb_edge.bambu.job), "\xe6\x9d\xb1\xe4\xba\xac\xe2\x9b\x84.3mf");
    snprintf(tb_edge.bambu.phase, sizeof(tb_edge.bambu.phase), "Printing");
    snprintf(tb_edge.bambu.source, sizeof(tb_edge.bambu.source), "A2");
    snprintf(tb_edge.bambu.material, sizeof(tb_edge.bambu.material), "PETG-CF");
    tb_edge.layout = JETKVM_BAMBU_FACE_BUILD_PLATE;
    jetkvm_screen_mac_face_render(s_fb, &tb_edge);
    assert(count_non_bg(s_fb, s_fb[40 * 240 + 239], 35, 42, 130, 62) > 40);
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/proof_build_plate_1024.ppm", out_dir);
        write_ppm(p, s_fb);
    }
    tb_edge.layout = JETKVM_BAMBU_FACE_TIME_DIAL;
    jetkvm_screen_mac_face_render(s_fb, &tb_edge);
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/proof_time_dial_petgcf.ppm", out_dir);
        write_ppm(p, s_fb);
    }
    tb_edge.layout = JETKVM_BAMBU_FACE_JOB_TICKET;
    jetkvm_screen_mac_face_render(s_fb, &tb_edge);
    assert(count_non_bg(s_fb, s_fb[40 * 240 + 200], 36, 42, 150, 64) > 50);
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/proof_utf8_job_ticket.ppm", out_dir);
        write_ppm(p, s_fb);
    }

    tb_edge.bambu.idle = true;
    tb_edge.bambu.layer = 272U;
    tb_edge.bambu.total_layers = 400U;
    tb_edge.bambu.pct = 68U;
    snprintf(tb_edge.bambu.job, sizeof(tb_edge.bambu.job), "Ribbed vase");
    snprintf(tb_edge.bambu.elapsed, sizeof(tb_edge.bambu.elapsed), "2h 26m");
    for (uint8_t layout = JETKVM_BAMBU_FACE_BUILD_PLATE;
         layout <= JETKVM_BAMBU_FACE_JOB_TICKET; ++layout) {
        tb_edge.layout = layout;
        jetkvm_screen_mac_face_render(s_fb, &tb_edge);
        assert(count_non_bg(s_fb, s_fb[239 * 240 + 239], 0, 36, 240, 240) > 800);
    }

    jetkvm_screen_mac_telemetry_t tu_prob = tu;
    tu_prob.missing = false;
    tu_prob.unraid.problem = true;
    tu_prob.unraid.running = 101U;
    tu_prob.unraid.total_containers = 120U;
    snprintf(tu_prob.unraid.problem_label, sizeof(tu_prob.unraid.problem_label),
             "Containers stopped");
    tu_prob.layout = JETKVM_UNRAID_FACE_CONTAINER_WALL;
    jetkvm_screen_mac_face_render(s_fb, &tu_prob);
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/proof_container_wall_stopped.ppm", out_dir);
        write_ppm(p, s_fb);
    }
    tu_prob.layout = JETKVM_UNRAID_FACE_TOPOLOGY;
    jetkvm_screen_mac_face_render(s_fb, &tu_prob);
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/proof_topology_stopped.ppm", out_dir);
        write_ppm(p, s_fb);
    }
    tu_prob.layout = JETKVM_UNRAID_FACE_STRIP_CHART;
    jetkvm_screen_mac_face_render(s_fb, &tu_prob);
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/proof_strip_chart_stopped.ppm", out_dir);
        write_ppm(p, s_fb);
    }

    jetkvm_screen_mac_telemetry_t t_partial;
    memset(&t_partial, 0, sizeof(t_partial));
    t_partial.present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_UNRAID_HOST;
    t_partial.layout = JETKVM_UNRAID_FACE_ARRAY_BAY;
    jetkvm_screen_mac_face_render(s_fb, &t_partial);
    assert(count_non_bg(s_fb, s_fb[239 * 240 + 239], 0, 36, 240, 240) > 600);
    t_partial.layout = JETKVM_UNRAID_FACE_CONTAINER_WALL;
    jetkvm_screen_mac_face_render(s_fb, &t_partial);
    assert(count_non_bg(s_fb, s_fb[239 * 240 + 239], 0, 36, 240, 240) > 600);

    static const uint8_t issues[3] = {
        JETKVM_LINK_ISSUE_NONE, JETKVM_LINK_ISSUE_STALE, JETKVM_LINK_ISSUE_OFFLINE
    };
    for (uint8_t layout = 1U; layout <= JETKVM_UNRAID_FACE_STRIP_CHART; ++layout) {
        jetkvm_screen_mac_telemetry_t th =
            jetkvm_is_bambu_face(layout) ? tb :
            (jetkvm_is_unraid_face(layout) ? tu : t);
        th.layout = layout;
        th.missing = false;
        th.port_bar_mode = 2U;
        for (size_t ii = 0U; ii < 3U; ++ii) {
            th.link_issue = issues[ii];
            jetkvm_screen_mac_face_render(s_fb, &th);
            uint16_t top_bg = s_fb[0];
            float hdr_cr = max_region_contrast(s_fb, top_bg, 12, 4, 160, 32);
            float st_cr = max_region_contrast(s_fb, top_bg, 160, 4, 232, 32);
            assert(hdr_cr >= 4.5f);
            assert(st_cr >= 4.5f);
            if (out_dir != NULL && ii == 0U &&
                (layout == JETKVM_BAMBU_FACE_JOB_TICKET ||
                 layout == JETKVM_MAC_FACE_MOSAIC ||
                 layout == JETKVM_UNRAID_FACE_STRIP_CHART)) {
                char p[256];
                snprintf(p, sizeof(p), "%s/proof_hidden_%s.ppm", out_dir,
                         jetkvm_mac_face_name(layout));
                write_ppm(p, s_fb);
            }
        }
    }

    jetkvm_screen_mac_telemetry_t tn;
    memset(&tn, 0, sizeof(tn));
    tn.port_status_set = true;
    tn.hdmi_state = 1;
    tn.usb_state = 1;
    tn.sessions = 0;
    tn.net.online = true;
    tn.net.wan_up = true;
    tn.net.health_pct = 99;
    tn.net.down_mbps_tenths = 4285;
    tn.net.up_mbps_tenths = 1124;
    tn.net.latency_tenths = 114;
    tn.net.loss_hundredths = 0;
    tn.net.clients_total = 42;
    tn.net.clients_2g = 14;
    tn.net.clients_5g = 21;
    tn.net.clients_6g = 7;
    tn.net.aps_online = 3;
    tn.net.aps_total = 3;
    snprintf(tn.net.gateway, sizeof(tn.net.gateway), "UDM-Pro");
    tn.net.hist_count = 16;
    for (int i = 0; i < 16; ++i) {
        tn.net.hist_down_tenths[i] = (uint16_t)(3000 + i * 80);
        tn.net.hist_up_tenths[i] = (uint16_t)(800 + i * 25);
    }
    for (uint8_t layout = JETKVM_NET_FACE_OVERVIEW; layout <= JETKVM_NET_FACE_BANDS; ++layout) {
        tn.layout = layout;
        assert_strip_matches(&tn);
        assert(count_non_bg(s_fb, s_fb[239 * 240 + 239], 0, 36, 240, 240) > 600);
    }

    for (uint8_t layout = JETKVM_MAC_FACE_PULSE; layout <= JETKVM_MAC_FACE_MOSAIC; ++layout) {
        jetkvm_screen_mac_telemetry_t tc = t;
        tc.layout = layout;
        assert_strip_matches(&tc);
        tc.contrast_mode = 1U;
        assert_strip_matches(&tc);
        tc.contrast_mode = 2U;
        assert_strip_matches(&tc);
    }
    for (uint8_t layout = JETKVM_BAMBU_FACE_BUILD_PLATE; layout <= JETKVM_BAMBU_FACE_JOB_TICKET; ++layout) {
        tb.layout = layout;
        assert_strip_matches(&tb);
    }
    for (uint8_t layout = JETKVM_UNRAID_FACE_ARRAY_BAY; layout <= JETKVM_UNRAID_FACE_STRIP_CHART; ++layout) {
        tu.layout = layout;
        assert_strip_matches(&tu);
    }

    for (uint8_t theme = 2U; theme <= 7U; ++theme) {
        jetkvm_screen_mac_telemetry_t tt = t;
        tt.theme_id = theme;
        tt.port_bar_mode = 2U;
        assert_strip_matches(&tt);
        assert(count_non_bg(s_fb, s_fb[239 * 240 + 239], 0, 0, 240, 240) > 1000);

        tt.port_bar_mode = 0U;
        for (uint8_t pstyle = 0U; pstyle < 4U; ++pstyle) {
            tt.port_bar_style = pstyle;
            assert_strip_matches(&tt);
            assert(count_non_bg(s_fb, s_fb[0], 0, 0, 240, 36) > 80);
            for (uint8_t cm = 0U; cm <= 2U; ++cm) {
                assert_port_bar_strip_matches(pstyle, 1, 1, 1, 0, cm, 12U);
            }
        }
    }

    printf("Native 240x240 face renderer host tests passed (20 layouts + 6 themes + 4 status strips + multi-strip pixel guard)\n");
    return 0;
}
