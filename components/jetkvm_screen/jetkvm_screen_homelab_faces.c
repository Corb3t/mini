#include "jetkvm_screen_face_draw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline bool hl_telem_has(const jetkvm_screen_mac_telemetry_t *t,
                                uint16_t bit)
{
    return (t->present_mask & JETKVM_TELEM_PRESENCE_TRACKED) == 0U ||
           (t->present_mask & bit) != 0U;
}

static inline bool bambu_idle_clean(const jetkvm_bambu_telemetry_t *b)
{
    return b->idle && !b->held && !b->done;
}

static void fmt_tenths_c(char *buf, size_t cap, uint16_t tenths)
{
    (void)snprintf(buf, cap, "%u.%u", (unsigned)(tenths / 10U), (unsigned)(tenths % 10U));
}

static void fmt_mbps_compact(char *buf, size_t cap, uint16_t tenths)
{
    if (tenths >= 1000U) {
        (void)snprintf(buf, cap, "%u", (unsigned)((tenths + 5U) / 10U));
    } else {
        fmt_tenths_c(buf, cap, tenths);
    }
}

static void fmt_bambu_layer(char *buf, size_t cap,
                            const jetkvm_bambu_telemetry_t *b, bool with_word)
{
    if (bambu_idle_clean(b)) {
        (void)snprintf(buf, cap, "No job");
    } else if (with_word) {
        (void)snprintf(buf, cap, "Layer %u/%u", (unsigned)b->layer,
                       (unsigned)b->total_layers);
    } else {
        (void)snprintf(buf, cap, "%u / %u", (unsigned)b->layer,
                       (unsigned)b->total_layers);
    }
}

static void render_homelab_missing(uint16_t *fb, bool printer, uint8_t issue,
                                   uint32_t bg, uint32_t accent, uint32_t fg)
{
    bool stale = (issue == JETKVM_LINK_ISSUE_STALE);
    jetkvm_fd_clear(fb, bg);
    jetkvm_fd_icon(fb, stale ? JETKVM_FD_ICON_CLOCK : JETKVM_FD_ICON_OFFLINE,
                   106.0f, 44.0f, 28.0f, accent, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_bold20, 120, 92,
                   stale ? (printer ? "Printer data stale" : "Server data stale")
                         : (printer ? "No printer data" : "No server data"),
                   fg, 1, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 120, 114,
                   stale ? (printer ? "Waiting for Bambu update" : "Waiting for Unraid update")
                         : (printer ? "Start Bambu collector" : "Start Unraid collector"),
                   accent, 1, 0);
    jetkvm_fd_fill_rrect(fb, 13.0f, 126.0f, 214.0f, 1.0f, 0.0f, fg, 0.22f);

    static const jetkvm_fd_icon_t p_ic[4] = {
        JETKVM_FD_ICON_PRINT, JETKVM_FD_ICON_LAYER,
        JETKVM_FD_ICON_CHAMBER, JETKVM_FD_ICON_SPOOL
    };
    static const char *const p_lbl[4] = { "Job", "Layer", "Temp", "AMS" };
    static const jetkvm_fd_icon_t s_ic[4] = {
        JETKVM_FD_ICON_CPU, JETKVM_FD_ICON_ARRAY,
        JETKVM_FD_ICON_DOCKER, JETKVM_FD_ICON_WIFI
    };
    static const char *const s_lbl[4] = { "Host", "Array", "Docker", "Net" };

    for (int i = 0; i < 4; ++i) {
        int x = 14 + (i % 2) * 112;
        int y = 144 + (i / 2) * 38;
        jetkvm_fd_icon(fb, printer ? p_ic[i] : s_ic[i], (float)x, (float)y, 18.0f, accent, 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, x + 23, y + 14,
                       printer ? p_lbl[i] : s_lbl[i], fg, 0, 0);
        jetkvm_fd_text(fb, &ui_font_font_bold20, x + 98, y + 15, "-", fg, 2, 0);
    }
}

static void draw_heat_pair(uint16_t *fb, const jetkvm_bambu_telemetry_t *b,
                           bool has_temps, int x, int y, uint32_t c1,
                           uint32_t c2, uint32_t fg, int wide)
{
    char buf[16];
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_NOZZLE, (float)x, (float)y, 18.0f, c1, 2.2f);
    if (has_temps) {
        (void)snprintf(buf, sizeof(buf), "%uC", (unsigned)b->nozzle_c);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, x + 22, y + 15, buf, fg, 0, 0);
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_BED, (float)(x + 76 + wide), (float)y, 18.0f, c2, 2.2f);
    if (has_temps) {
        (void)snprintf(buf, sizeof(buf), "%uC", (unsigned)b->bed_c);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, x + 98 + wide, y + 15, buf, fg, 0, 0);
}

static void draw_grid_vase(uint16_t *fb, const jetkvm_bambu_telemetry_t *b, uint32_t tick)
{
    const float cx = 62.0f;
    const float py = 140.0f;
    const float prx = 46.0f;
    const float pry = 18.0f;
    jetkvm_fd_diamond(fb, cx, py, prx, pry, 1.3f, 0x4c7d74U, true, 0x12352eU);
    for (int i = 1; i <= 4; ++i) {
        float j = (float)i / 5.0f;
        jetkvm_fd_line(fb, cx - prx + prx * j, py - pry * j,
                       cx + prx * j, py + pry - pry * j, 1.0f, 0x266052U, 1.0f);
        jetkvm_fd_line(fb, cx - prx + prx * j, py + pry * j,
                       cx + prx * j, py - pry + pry * j, 1.0f, 0x266052U, 1.0f);
    }

    int max_rings = 42;
    int top = 0;
    if (!bambu_idle_clean(b)) {
        if (b->total_layers > 0U) {
            top = (int)((uint32_t)b->layer * (uint32_t)max_rings / (uint32_t)b->total_layers);
        } else if (b->pct > 0U) {
            top = (int)((uint32_t)b->pct * (uint32_t)max_rings / 100U);
        }
    }
    if (top > max_rings) top = max_rings;

    for (int i = top + 1; i <= max_rings; ++i) {
        if ((i % 4) != 2) continue;
        float w = 14.0f + 7.5f * sinf((float)i * 0.19f) + 3.0f * cosf((float)i * 0.30f);
        jetkvm_fd_ellipse(fb, cx, py - 1.0f - (float)i * 1.45f, w, w * 0.34f,
                          1.1f, 0x326554U, false, 0U);
    }
    for (int i = 0; i <= top; ++i) {
        if (top == 0 && b->idle) break;
        float w = 14.0f + 7.5f * sinf((float)i * 0.19f) + 3.0f * cosf((float)i * 0.30f);
        uint32_t sc = (i == top) ? 0xa8ffd1U : ((i % 3 == 0) ? 0x65f0aaU : 0x39c88dU);
        uint32_t fc = (i == top) ? 0x0b523cU : 0x1c986eU;
        jetkvm_fd_ellipse(fb, cx, py - 1.0f - (float)i * 1.45f, w, w * 0.34f,
                          1.2f, sc, true, fc);
    }
    if (!b->done) {
        float w_top = 14.0f + 7.5f * sinf((float)top * 0.19f) + 3.0f * cosf((float)top * 0.30f);
        float ty = py - 1.0f - (float)top * 1.45f;
        float phase_x = (b->held || b->idle) ? 0.0f : sinf((float)tick * 0.7f) * w_top * 0.8f;
        float tx = cx + phase_x;
        jetkvm_fd_fill_rrect(fb, tx - 7.0f, ty - 19.0f, 14.0f, 8.0f, 2.0f, 0xe0eae9U, 1.0f);
        jetkvm_fd_triangle(fb, tx - 5.0f, ty - 10.0f, tx + 5.0f, ty - 10.0f, tx, ty - 4.0f, 0xffd88cU);
        jetkvm_fd_line(fb, tx, ty - 4.0f, tx, ty, 1.8f, b->held ? 0xff9c68U : 0x6dffb6U, 1.0f);
    }
}

static void render_bambu_build_plate(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x081914U;
    const uint32_t mint = 0x6dfbb3U;
    const uint32_t muted = 0xafccc3U;
    if (t->missing) {
        render_homelab_missing(fb, true, t->link_issue, bg, mint, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_bambu_telemetry_t *b = &t->bambu;
    bool has_temps = hl_telem_has(t, JETKVM_TELEM_BAMBU_TEMPS);
    uint8_t eff_pct = bambu_idle_clean(b) ? 0U : b->pct;
    uint32_t c = b->held ? 0xffb964U : mint;
    jetkvm_fd_clear(fb, bg);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_PRINT, 12.0f, 41.0f, 18.0f, c, 2.2f);
    const char *phase_txt = b->phase[0] ? b->phase : "Idle";
    int phase_w = jetkvm_fd_measure_text(&ui_font_font_book16, phase_txt, 0);
    int job_max = 227 - phase_w - 8 - 35;
    if (job_max < 54) job_max = 54;
    char job_short[28];
    jetkvm_fd_fit_text(&ui_font_font_book16, b->job[0] ? b->job : "X2D", 0,
                       job_max, job_short, sizeof(job_short));
    jetkvm_fd_text(fb, &ui_font_font_book16, 35, 56, job_short, JETKVM_FD_WHITE, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 56, phase_txt, c, 2, 0);

    draw_grid_vase(fb, b, t->tick);

    char buf[28];
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)eff_pct);
    jetkvm_fd_text(fb, eff_pct >= 100U ? &ui_font_display_bold34 : &ui_font_display_bold46,
                   227, 118, buf, c, 2, -2);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 140, b->eta[0] ? b->eta : "Ready", JETKVM_FD_WHITE, 2, 0);

    jetkvm_fd_meter(fb, 13.0f, 164.0f, 214.0f, 8.0f, eff_pct, mint, 0x2a463cU, 28, 2.0f);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_LAYER, 13.0f, 180.0f, 16.0f, muted, 2.2f);
    char mat_raw[28], mat_fit[28];
    (void)snprintf(mat_raw, sizeof(mat_raw), "%s %s", b->source[0] ? b->source : "AMS", b->material[0] ? b->material : "PLA");
    jetkvm_fd_fit_text(&ui_font_font_book16, mat_raw, 0, 96, mat_fit, sizeof(mat_fit));
    int mat_w = jetkvm_fd_measure_text(&ui_font_font_book16, mat_fit, 0);
    fmt_bambu_layer(buf, sizeof(buf), b, true);
    if (!bambu_idle_clean(b) &&
        35 + jetkvm_fd_measure_text(&ui_font_font_book16, buf, 0) + 8 > 227 - mat_w) {
        (void)snprintf(buf, sizeof(buf), "%u/%u", (unsigned)b->layer, (unsigned)b->total_layers);
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 35, 194, buf, JETKVM_FD_WHITE, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 194, mat_fit, mint, 2, 0);

    draw_heat_pair(fb, b, has_temps, 13, 205, 0xffac7dU, 0x7cd8ffU, JETKVM_FD_WHITE, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 220, "X2D", muted, 2, 0);
}

static void render_bambu_time_dial(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x1f1221U;
    const uint32_t sun = 0xffaf65U;
    const uint32_t pink = 0xff92bdU;
    const uint32_t cool = 0xe9cceeU;
    if (t->missing) {
        render_homelab_missing(fb, true, t->link_issue, bg, sun, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_bambu_telemetry_t *b = &t->bambu;
    bool has_temps = hl_telem_has(t, JETKVM_TELEM_BAMBU_TEMPS);
    uint8_t eff_pct = bambu_idle_clean(b) ? 0U : b->pct;
    jetkvm_fd_clear(fb, bg);

    const float cx = 120.0f;
    const float cy = 112.0f;
    const float r = 64.0f;
    jetkvm_fd_arc(fb, cx, cy, r, 11.0f, 135.0f, 270.0f, 0x503041U);
    if (eff_pct > 0U) {
        jetkvm_fd_arc(fb, cx, cy, r, 11.0f, 135.0f, 2.7f * (float)eff_pct, sun);
    }
    for (int i = 0; i < 31; ++i) {
        float ang = (135.0f + (float)i * 9.0f) * (float)M_PI / 180.0f;
        float r0 = (i % 5 == 0) ? 50.0f : 53.0f;
        float r1 = 56.0f;
        uint32_t tc = ((float)i * 100.0f / 30.0f <= (float)eff_pct && eff_pct > 0U) ? 0xffe8acU : 0x925572U;
        jetkvm_fd_line(fb, cx + r0 * cosf(ang), cy + r0 * sinf(ang),
                       cx + r1 * cosf(ang), cy + r1 * sinf(ang),
                       (i % 5 == 0) ? 1.8f : 1.2f, tc, 1.0f);
    }

    const char *lbl = b->held ? "PAUSED" : (b->done ? "COMPLETE" : (b->idle ? "IDLE" : "TIME LEFT"));
    jetkvm_fd_text(fb, &ui_font_font_book16, 120, 88, lbl, cool, 1, 0);
    const char *big = b->held ? (b->phase[0] ? b->phase : "Paused")
                              : (b->done ? b->elapsed : (b->time_str[0] ? b->time_str : "Ready"));
    jetkvm_fd_text(fb, strlen(big) > 7U ? &ui_font_font_bold20 : &ui_font_font_bold30,
                   120, 118, big, JETKVM_FD_WHITE, 1, -1);

    char buf[24];
    if (b->idle) {
        (void)snprintf(buf, sizeof(buf), "%s", b->eta[0] ? b->eta : "Standby");
    } else {
        (void)snprintf(buf, sizeof(buf), "%u%% done", (unsigned)eff_pct);
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 120, 141, buf, sun, 1, 0);

    fmt_bambu_layer(buf, sizeof(buf), b, false);
    int lw = jetkvm_fd_measure_text(&ui_font_font_book18, buf, 0);
    if (!bambu_idle_clean(b) && lw + 22 > 190) {
        (void)snprintf(buf, sizeof(buf), "%u/%u", (unsigned)b->layer, (unsigned)b->total_layers);
        lw = jetkvm_fd_measure_text(&ui_font_font_book18, buf, 0);
    }
    int lx = 120 - (22 + lw) / 2;
    if (lx < 14) lx = 14;
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_LAYER, (float)lx, 162.0f, 17.0f, pink, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book18, lx + 22, 177, buf, JETKVM_FD_WHITE, 0, 0);

    jetkvm_fd_fill_rrect(fb, 13.0f, 190.0f, 214.0f, 1.0f, 0.0f, 0x513648U, 1.0f);
    draw_heat_pair(fb, b, has_temps, 12, 203, sun, pink, JETKVM_FD_WHITE, -12);
    char mat_fit[16];
    jetkvm_fd_fit_text(&ui_font_font_book16, b->material[0] ? b->material : "PLA",
                       0, 74, mat_fit, sizeof(mat_fit));
    int mw = jetkvm_fd_measure_text(&ui_font_font_book16, mat_fit, 0);
    float sp_x = (float)(228 - mw - 18);
    if (sp_x < 136.0f) sp_x = 136.0f;
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_SPOOL, sp_x, 204.0f, 15.0f, 0x80edb6U, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 228, 218, mat_fit, 0x80edb6U, 2, 0);
}

static void render_bambu_thermals(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x0b1428U;
    const uint32_t ice = 0x78e3ffU;
    const uint32_t lime = 0xadf790U;
    if (t->missing) {
        render_homelab_missing(fb, true, t->link_issue, bg, ice, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_bambu_telemetry_t *b = &t->bambu;
    bool has_temps = hl_telem_has(t, JETKVM_TELEM_BAMBU_TEMPS);
    uint8_t eff_pct = bambu_idle_clean(b) ? 0U : b->pct;
    uint32_t c = b->held ? 0xffb964U : lime;
    jetkvm_fd_clear(fb, bg);

    char buf[24];
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)eff_pct);
    jetkvm_fd_text(fb, &ui_font_font_bold30, 12, 66, buf, JETKVM_FD_WHITE, 0, -1);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 54, b->eta[0] ? b->eta : "Ready", JETKVM_FD_WHITE, 2, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 70, b->phase[0] ? b->phase : "Idle", c, 2, 0);
    jetkvm_fd_fill_rrect(fb, 12.0f, 76.0f, 216.0f, 5.0f, 2.0f, 0x263652U, 1.0f);
    if (eff_pct > 0U) {
        jetkvm_fd_fill_rrect(fb, 12.0f, 76.0f, 2.16f * (float)eff_pct, 5.0f, 2.0f, ice, 1.0f);
    }

    static const char *const names[4] = { "Left", "Right", "Bed", "Air" };
    static const uint32_t cols[4] = { 0xff9b77U, 0xf7ce77U, 0x78e3ffU, 0xc4a3ffU };
    static const jetkvm_fd_icon_t ics[4] = {
        JETKVM_FD_ICON_NOZZLE, JETKVM_FD_ICON_NOZZLE,
        JETKVM_FD_ICON_BED, JETKVM_FD_ICON_CHAMBER
    };
    const uint16_t *series[4] = { b->hist_hot, b->hist_aux, b->hist_plate, b->hist_air };
    const uint16_t cur_v[4] = { b->nozzle_c, b->right_c, b->bed_c, b->chamber_c };
    int cnt = b->hist_count > 1U ? (int)b->hist_count : 60;
    if (cnt > (int)JETKVM_MAC_HIST_LEN) cnt = (int)JETKVM_MAC_HIST_LEN;

    for (int i = 0; i < 4; ++i) {
        int y = 88 + i * 28;
        jetkvm_fd_icon(fb, ics[i], 12.0f, (float)(y + 2), 16.0f, cols[i], 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 32, y + 16, names[i], cols[i], 0, 0);
        if (has_temps) {
            float vals[JETKVM_MAC_HIST_LEN];
            float lo = (float)cur_v[i] - 5.0f;
            float hi = (float)cur_v[i] + 5.0f;
            for (int k = 0; k < cnt; ++k) {
                float v = (b->hist_count > 0U) ? (float)series[i][k] : (float)cur_v[i];
                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
            if (hi - lo < 8.0f) hi = lo + 8.0f;
            for (int k = 0; k < cnt; ++k) {
                float v = (b->hist_count > 0U) ? (float)series[i][k] : (float)cur_v[i];
                vals[k] = v - lo;
            }
            (void)snprintf(buf, sizeof(buf), "%uC", (unsigned)cur_v[i]);
            jetkvm_fd_text(fb, &ui_font_font_book16, 118, y + 16, buf, JETKVM_FD_WHITE, 2, 0);
            jetkvm_fd_trace(fb, vals, cnt, 126.0f, (float)(y + 2), 100.0f, 18.0f,
                            hi - lo, cols[i], 2.0f, true, false, true);
        } else {
            jetkvm_fd_text(fb, &ui_font_font_book16, 118, y + 16, "--", JETKVM_FD_WHITE, 2, 0);
        }
    }

    jetkvm_fd_fill_rrect(fb, 13.0f, 200.0f, 214.0f, 1.0f, 0.0f, 0x32435dU, 1.0f);
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_LAYER, 12.0f, 207.0f, 16.0f, ice, 2.2f);
    fmt_bambu_layer(buf, sizeof(buf), b, false);
    jetkvm_fd_text(fb, &ui_font_font_book16, 34, 221, buf, JETKVM_FD_WHITE, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%s %s", b->source[0] ? b->source : "AMS", b->material[0] ? b->material : "PLA");
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 221, buf, lime, 2, 0);
}

static void render_bambu_spool_rack(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x15151bU;
    const uint32_t fg = 0xfcfaf6U;
    const uint32_t mint = 0x75f6aeU;
    if (t->missing) {
        render_homelab_missing(fb, true, t->link_issue, bg, mint, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_bambu_telemetry_t *b = &t->bambu;
    bool has_temps = hl_telem_has(t, JETKVM_TELEM_BAMBU_TEMPS);
    bool has_spools = hl_telem_has(t, JETKVM_TELEM_BAMBU_SPOOLS);
    uint8_t eff_pct = bambu_idle_clean(b) ? 0U : b->pct;
    uint32_t c = b->held ? 0xffb862U : mint;
    jetkvm_fd_clear(fb, bg);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_SPOOL, 12.0f, 41.0f, 18.0f, c, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_bold20, 35, 57, "AMS 2 Pro", JETKVM_FD_WHITE, 0, 0);
    char buf[24];
    if (b->held) {
        (void)snprintf(buf, sizeof(buf), "%s", b->phase[0] ? b->phase : "Paused");
    } else if (b->idle && b->humidity >= 0) {
        (void)snprintf(buf, sizeof(buf), "RH %d%%", (int)b->humidity);
    } else {
        (void)snprintf(buf, sizeof(buf), "%s %s", b->source[0] ? b->source : "AMS", b->material[0] ? b->material : "PLA");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 56, buf, c, 2, 0);

    for (int i = 0; i < 4; ++i) {
        float x = 39.0f + (float)i * 54.0f;
        const jetkvm_bambu_spool_t *sp = &b->spools[i];
        bool sp_unknown = !has_spools ||
                          (!sp->empty && !sp->has_level &&
                           sp->slot[0] == '\0' && sp->material[0] == '\0' &&
                           sp->level == 0U);
        bool active = has_spools && (i == (int)b->active_spool);
        if (active) {
            jetkvm_fd_fill_rrect(fb, x - 25.0f, 64.0f, 50.0f, 80.0f, 8.0f, 0x274132U, 1.0f);
            jetkvm_fd_arc(fb, x, 90.0f, 21.0f, 2.0f, 0.0f, 360.0f, c);
        }
        jetkvm_fd_dot(fb, x, 90.0f, 17.5f, 0x3c3c44U);
        if (!sp_unknown && !sp->empty && sp->level > 0U) {
            uint32_t scol = sp->color_hex ? sp->color_hex : 0x38bdf8U;
            if (scol < 0x202020U) {
                jetkvm_fd_arc(fb, x, 90.0f, 14.0f, 7.0f, -90.0f, 3.6f * (float)sp->level, 0x64748bU);
            } else {
                jetkvm_fd_arc(fb, x, 90.0f, 14.0f, 7.0f, -90.0f, 3.6f * (float)sp->level, scol);
            }
        }
        jetkvm_fd_dot(fb, x, 90.0f, 8.0f, bg);
        jetkvm_fd_dot(fb, x, 90.0f, 4.0f, 0x64636bU);
        (void)snprintf(buf, sizeof(buf), "A%d", i + 1);
        jetkvm_fd_text(fb, &ui_font_font_book16, (int)x, 123, buf, active ? c : fg, 1, 0);
        if (sp_unknown || sp->empty) {
            (void)snprintf(buf, sizeof(buf), "--");
        } else if (sp->has_level) {
            (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)sp->level);
        } else {
            (void)snprintf(buf, sizeof(buf), "OK");
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, (int)x, 139, buf, active ? c : 0xd4d3d7U, 1, 0);
    }

    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)eff_pct);
    jetkvm_fd_text(fb, &ui_font_display_bold34, 12, 177, buf, fg, 0, -2);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 161, b->phase[0] ? b->phase : "Idle", c, 2, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 178, b->eta[0] ? b->eta : "Ready", fg, 2, 0);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_LAYER, 12.0f, 184.0f, 16.0f, 0xbea3ffU, 2.2f);
    fmt_bambu_layer(buf, sizeof(buf), b, true);
    jetkvm_fd_text(fb, &ui_font_font_book16, 34, 198, buf, fg, 0, 0);

    draw_heat_pair(fb, b, has_temps, 12, 206, 0xffbb82U, 0x7eeaffU, fg, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 221, "X2D", 0xaaaab8U, 2, 0);
}

static void render_bambu_layer_stack(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x162b89U;
    const uint32_t blue = 0x77eeffU;
    const uint32_t lemon = 0xfff788U;
    if (t->missing) {
        render_homelab_missing(fb, true, t->link_issue, bg, blue, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_bambu_telemetry_t *b = &t->bambu;
    bool has_temps = hl_telem_has(t, JETKVM_TELEM_BAMBU_TEMPS);
    bool idle_c = bambu_idle_clean(b);
    uint8_t eff_pct = idle_c ? 0U : b->pct;
    jetkvm_fd_clear(fb, bg);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_PRINT, 12.0f, 41.0f, 18.0f, lemon, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_bold20, 36, 57, "X2D", JETKVM_FD_WHITE, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 56, b->phase[0] ? b->phase : "Idle",
                   b->held ? 0xffb964U : lemon, 2, 0);

    int filled_n = 0;
    if (!idle_c) {
        if (b->total_layers > 0U) {
            filled_n = (int)(((uint32_t)b->layer * 20U) / (uint32_t)b->total_layers);
        } else if (eff_pct > 0U) {
            filled_n = (int)(((uint32_t)eff_pct * 20U) / 100U);
        }
    }
    if (filled_n > 20) filled_n = 20;

    for (int i = 0; i < 20; ++i) {
        float y = 166.0f - (float)i * 4.6f;
        bool filled = i < filled_n;
        uint32_t fill_c = (i + 1 == filled_n) ? lemon : blue;
        jetkvm_fd_diamond(fb, 48.0f, y, 34.0f, 12.0f, 1.3f,
                          filled ? 0x142c75U : 0x5e83dfU, filled, fill_c);
    }

    char buf[24];
    jetkvm_fd_text(fb, &ui_font_font_book16, 98, 82, "LAYER", blue, 0, 0);
    if (idle_c) {
        jetkvm_fd_text(fb, &ui_font_font_bold30, 97, 112, "--", JETKVM_FD_WHITE, 0, -1);
    } else {
        (void)snprintf(buf, sizeof(buf), "%u", (unsigned)b->layer);
        jetkvm_fd_text(fb, &ui_font_font_bold30, 97, 112, buf, JETKVM_FD_WHITE, 0, -1);
        (void)snprintf(buf, sizeof(buf), "/ %u", (unsigned)b->total_layers);
        jetkvm_fd_text(fb, &ui_font_font_book16, 166, 110, buf, 0xc0c9fcU, 0, 0);
    }
    uint16_t eff_z = idle_c ? 0U : b->z_tenths;
    (void)snprintf(buf, sizeof(buf), "%u.%u mm", (unsigned)(eff_z / 10U), (unsigned)(eff_z % 10U));
    jetkvm_fd_text(fb, &ui_font_font_book18, 98, 134, buf, blue, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)eff_pct);
    jetkvm_fd_text(fb, &ui_font_font_bold30, 97, 168, buf, lemon, 0, -1);

    jetkvm_fd_text(fb, &ui_font_font_book16, 12, 193, b->eta[0] ? b->eta : "Ready", JETKVM_FD_WHITE, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%s %s", b->source[0] ? b->source : "AMS", b->material[0] ? b->material : "PLA");
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 193, buf, blue, 2, 0);

    jetkvm_fd_fill_rrect(fb, 12.0f, 200.0f, 216.0f, 1.0f, 0.0f, 0x4660b4U, 1.0f);
    draw_heat_pair(fb, b, has_temps, 12, 206, lemon, blue, JETKVM_FD_WHITE, 56);
}

static void render_bambu_job_ticket(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0xfff6dfU;
    const uint32_t accent = 0xa32f0aU;
    if (t->missing) {
        render_homelab_missing(fb, true, t->link_issue, bg, accent, JETKVM_FD_INK);
        return;
    }
    const jetkvm_bambu_telemetry_t *b = &t->bambu;
    bool has_temps = hl_telem_has(t, JETKVM_TELEM_BAMBU_TEMPS);
    bool idle_c = bambu_idle_clean(b);
    uint8_t eff_pct = idle_c ? 0U : b->pct;
    bool retained_job = idle_c && b->job[0] != '\0' &&
                        strcasecmp(b->job, "Ready") != 0 &&
                        strcasecmp(b->job, "Idle") != 0 &&
                        strcasecmp(b->job, "X2D") != 0;
    jetkvm_fd_clear(fb, bg);

    jetkvm_fd_fill_rrect(fb, 0.0f, 36.0f, 240.0f, 32.0f, 0.0f, 0xff9342U, 1.0f);
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_PRINT, 12.0f, 43.0f, 18.0f, JETKVM_FD_INK, 2.2f);
    char job_short[28];
    jetkvm_fd_fit_text(&ui_font_font_bold20, b->job[0] ? b->job : "X2D", 0, 152,
                       job_short, sizeof(job_short));
    jetkvm_fd_text(fb, &ui_font_font_bold20, 36, 59, job_short, JETKVM_FD_INK, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 58, "X2D", JETKVM_FD_INK, 2, 0);

    char buf[24];
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)eff_pct);
    jetkvm_fd_text(fb, &ui_font_display_bold34, 12, 104, buf, JETKVM_FD_INK, 0, -2);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 86,
                   retained_job ? "Prev job" : (b->phase[0] ? b->phase : "Idle"),
                   accent, 2, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 105, b->eta[0] ? b->eta : "Ready", JETKVM_FD_INK, 2, 0);

    jetkvm_fd_meter(fb, 12.0f, 113.0f, 216.0f, 10.0f, eff_pct, JETKVM_FD_INK, 0xd9cfbbU, 36, 2.0f);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_CLOCK, 12.0f, 130.0f, 16.0f, JETKVM_FD_INK, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 35, 144,
                   (idle_c && b->elapsed[0] != '\0') ? "Last run" : "Elapsed",
                   JETKVM_FD_INK, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 144,
                   b->elapsed[0] ? b->elapsed : (idle_c ? "--" : "0m"),
                   JETKVM_FD_INK, 2, 0);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_LAYER, 12.0f, 152.0f, 16.0f, JETKVM_FD_INK, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 35, 166, "Layer", JETKVM_FD_INK, 0, 0);
    if (idle_c) {
        (void)snprintf(buf, sizeof(buf), "--");
    } else {
        (void)snprintf(buf, sizeof(buf), "%u / %u", (unsigned)b->layer, (unsigned)b->total_layers);
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 166, buf, JETKVM_FD_INK, 2, 0);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_SPOOL, 12.0f, 174.0f, 16.0f, accent, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 35, 188, "Material", JETKVM_FD_INK, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%s %s", b->source[0] ? b->source : "AMS", b->material[0] ? b->material : "PLA");
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 188, buf, accent, 2, 0);

    for (int i = 0; i < 24; ++i) {
        jetkvm_fd_fill_rrect(fb, 12.0f + (float)i * 9.0f, 198.0f, 5.0f, 1.5f, 0.0f, 0xa39a89U, 1.0f);
    }
    draw_heat_pair(fb, b, has_temps, 12, 206, accent, accent, JETKVM_FD_INK, 56);
}

static void draw_unraid_host_row(uint16_t *fb, const jetkvm_unraid_telemetry_t *u,
                                 bool has_host, int y, uint32_t c1, uint32_t c2,
                                 uint32_t fg)
{
    char buf[16];
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_CPU, 12.0f, (float)y, 17.0f, c1, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 33, y + 14, "CPU", fg, 0, 0);
    if (has_host) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)u->cpu);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_bold20, 111, y + 15, buf, fg, 2, -1);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_RAM, 126.0f, (float)y, 17.0f, c2, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 147, y + 14, "RAM", fg, 0, 0);
    if (has_host) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)u->ram);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_bold20, 227, y + 15, buf, fg, 2, -1);
}

static void draw_unraid_docks_row(uint16_t *fb, const jetkvm_unraid_telemetry_t *u,
                                  bool has_docker, int y, uint32_t c, uint32_t fg)
{
    char buf[20];
    if (has_docker) {
        (void)snprintf(buf, sizeof(buf), "%u/%u", (unsigned)u->running, (unsigned)u->total_containers);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    int count_w = jetkvm_fd_measure_text(&ui_font_font_bold20, buf, -1);
    int avail_px = (227 - count_w - 8) - 36;
    if (avail_px < 48) avail_px = 48;
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOCKER, 12.0f, (float)y, 18.0f, c, 2.2f);
    const char *lbl = (u->problem && u->problem_label[0]) ? u->problem_label : "Docker";
    if (u->problem && strcasecmp(lbl, "Containers stopped") == 0 &&
        jetkvm_fd_measure_text(&ui_font_font_book16, lbl, 0) > avail_px) {
        lbl = "Stopped";
    }
    char lbl_fit[24];
    jetkvm_fd_fit_text(&ui_font_font_book16, lbl, 0, avail_px, lbl_fit, sizeof(lbl_fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, 36, y + 15, lbl_fit, fg, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_bold20, 227, y + 16, buf, c, 2, -1);
}

static void draw_unraid_net_row(uint16_t *fb, const jetkvm_unraid_telemetry_t *u,
                                int y, uint32_t c, uint32_t fg)
{
    char dbuf[16], ubuf[16];
    if (u->wlan_present) {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_WIFI, 12.0f, (float)y, 18.0f, c, 2.2f);
        (void)snprintf(dbuf, sizeof(dbuf), "%u", (unsigned)u->wlan_clients);
        jetkvm_fd_text(fb, &ui_font_font_book16, 48, y + 10, dbuf, fg, 1, 0);
        jetkvm_fd_text(fb, &ui_font_font_book16, 48, y + 23, "cli", fg, 1, 0);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOWN, 72.0f, (float)(y + 1), 15.0f, c, 2.6f);
        fmt_mbps_compact(dbuf, sizeof(dbuf), u->down_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_book16, 90, y + 15, dbuf, fg, 0, 0);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_UP, 134.0f, (float)(y + 1), 15.0f, c, 2.6f);
        fmt_mbps_compact(ubuf, sizeof(ubuf), u->up_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_book16, 152, y + 15, ubuf, fg, 0, 0);
        jetkvm_fd_text(fb, &ui_font_font_book16, 227, y + 15, "Mb/s", c, 2, 0);
    } else if (u->net_present) {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_NET, 12.0f, (float)y, 18.0f, c, 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 34, y + 15, "LAN", fg, 0, 0);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOWN, 74.0f, (float)(y + 1), 15.0f, c, 2.6f);
        fmt_mbps_compact(dbuf, sizeof(dbuf), u->down_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_book16, 92, y + 15, dbuf, fg, 0, 0);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_UP, 134.0f, (float)(y + 1), 15.0f, c, 2.6f);
        fmt_mbps_compact(ubuf, sizeof(ubuf), u->up_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_book16, 152, y + 15, ubuf, fg, 0, 0);
        jetkvm_fd_text(fb, &ui_font_font_book16, 227, y + 15, "Mb/s", c, 2, 0);
    } else {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_OFFLINE, 12.0f, (float)y, 18.0f, c, 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 38, y + 15, "Check AP feed", fg, 0, 0);
    }
}

static void fmt_tb_pair(char *buf, size_t cap, const jetkvm_unraid_telemetry_t *u)
{
    char a[12], b[12];
    fmt_tenths_c(a, sizeof(a), u->used_tb_tenths);
    fmt_tenths_c(b, sizeof(b), u->total_tb_tenths);
    (void)snprintf(buf, cap, "%s/%s TB", a, b);
}

static void render_unraid_array_bay(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x15161aU;
    const uint32_t gold = 0xffb565U;
    const uint32_t aqua = 0x79dcecU;
    const uint32_t lime = 0xb4f184U;
    if (t->missing) {
        render_homelab_missing(fb, false, t->link_issue, bg, gold, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_unraid_telemetry_t *u = &t->unraid;
    bool has_host = hl_telem_has(t, JETKVM_TELEM_UNRAID_HOST);
    bool has_array = hl_telem_has(t, JETKVM_TELEM_UNRAID_ARRAY);
    bool has_docker = hl_telem_has(t, JETKVM_TELEM_UNRAID_DOCKER);
    jetkvm_fd_clear(fb, bg);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_ARRAY, 12.0f, 41.0f, 18.0f, gold, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_bold20, 36, 57, "Array", JETKVM_FD_WHITE, 0, 0);
    char buf[24];
    if (has_array) {
        fmt_tb_pair(buf, sizeof(buf), u);
    } else {
        (void)snprintf(buf, sizeof(buf), "-- TB");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 56, buf, gold, 2, 0);

    if ((t->present_mask & JETKVM_TELEM_PRESENCE_TRACKED) != 0U &&
        u->disk_count == 0U) {
        jetkvm_fd_fill_rrect(fb, 12.0f, 90.0f, 216.0f, 28.0f, 5.0f, 0x2b2d33U, 1.0f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 120, 109, "No disk telemetry",
                       JETKVM_FD_MUTE, 1, 0);
    } else {
        int ndisks = u->disk_count > 0U ? (int)u->disk_count : 4;
        if (ndisks > 4) ndisks = 4;
        for (int i = 0; i < ndisks; ++i) {
            int y = 64 + i * 20;
            const jetkvm_unraid_disk_t *dk = &u->disks[i];
            jetkvm_fd_fill_rrect(fb, 12.0f, (float)y, 216.0f, 17.0f, 4.0f, 0x2b2d33U, 1.0f);
            char lbl[16];
            if (dk->label[0]) {
                (void)snprintf(lbl, sizeof(lbl), "%.4s", dk->label);
            } else {
                (void)snprintf(lbl, sizeof(lbl), "D%u", (unsigned)(i + 1));
            }
            jetkvm_fd_text(fb, &ui_font_font_book16, 17, y + 13, lbl, JETKVM_FD_WHITE, 0, -1);
            jetkvm_fd_meter(fb, 54.0f, (float)(y + 4), 116.0f, 9.0f, dk->pct,
                            dk->fault ? 0xff7b6bU : gold, 0x494646U, 24, 1.5f);
            (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)dk->pct);
            jetkvm_fd_text(fb, &ui_font_font_book16, 212, y + 13, buf, JETKVM_FD_WHITE, 2, -1);
            jetkvm_fd_dot(fb, 221.0f, (float)y + 8.5f, 2.2f, dk->fault ? 0xff7b6bU : 0xe4bf85U);
        }
    }

    draw_unraid_host_row(fb, u, has_host, 150, aqua, 0xd6a9ffU, JETKVM_FD_WHITE);
    jetkvm_fd_fill_rrect(fb, 12.0f, 172.0f, 216.0f, 1.0f, 0.0f, 0x37373cU, 1.0f);
    draw_unraid_docks_row(fb, u, has_docker, 178, u->problem ? 0xff9874U : lime, JETKVM_FD_WHITE);
    draw_unraid_net_row(fb, u, 204, aqua, JETKVM_FD_WHITE);
}

static void render_unraid_container_wall(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x0a1c23U;
    const uint32_t mint = 0x63f4c7U;
    const uint32_t warn = 0xffa575U;
    const uint32_t cyan = 0x75dafaU;
    if (t->missing) {
        render_homelab_missing(fb, false, t->link_issue, bg, mint, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_unraid_telemetry_t *u = &t->unraid;
    bool has_host = hl_telem_has(t, JETKVM_TELEM_UNRAID_HOST);
    bool has_array = hl_telem_has(t, JETKVM_TELEM_UNRAID_ARRAY);
    bool has_docker = hl_telem_has(t, JETKVM_TELEM_UNRAID_DOCKER);
    uint32_t st = u->problem ? warn : mint;
    jetkvm_fd_clear(fb, bg);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOCKER, 12.0f, 41.0f, 20.0f, st, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_bold20, 38, 58, "Docker", JETKVM_FD_WHITE, 0, 0);
    char buf[28];
    if (has_docker) {
        (void)snprintf(buf, sizeof(buf), "%u/%u", (unsigned)u->running, (unsigned)u->total_containers);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_bold30, 227, 63, buf, st, 2, -1);

    if (!has_docker) {
        (void)snprintf(buf, sizeof(buf), "No container data");
    } else if (u->problem && u->problem_label[0]) {
        (void)snprintf(buf, sizeof(buf), "%s", u->problem_label);
    } else if (u->total_containers == 0U && u->running == 0U) {
        (void)snprintf(buf, sizeof(buf), "No containers");
    } else if (u->total_containers > u->running) {
        (void)snprintf(buf, sizeof(buf), "%u active, %u idle",
                       (unsigned)u->running, (unsigned)(u->total_containers - u->running));
    } else {
        (void)snprintf(buf, sizeof(buf), "All running");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 13, 79, buf, st, 0, 0);

    for (int i = 0; i < 16; ++i) {
        float x = 12.0f + (float)(i % 8) * 27.5f;
        float y = 86.0f + (float)(i / 8) * 24.0f;
        uint8_t cs = has_docker ? u->cells[i] : 0U;
        uint32_t fill = (cs == 2U) ? warn : ((cs == 1U) ? mint : 0x1d3840U);
        jetkvm_fd_fill_rrect(fb, x, y, 23.0f, 20.0f, 4.0f, fill, 1.0f);
        if (cs == 2U) {
            jetkvm_fd_line(fb, x + 7.5f, y + 6.0f, x + 15.5f, y + 14.0f, 2.2f, bg, 1.0f);
            jetkvm_fd_line(fb, x + 15.5f, y + 6.0f, x + 7.5f, y + 14.0f, 2.2f, bg, 1.0f);
        } else if (cs == 1U) {
            jetkvm_fd_triangle(fb, x + 9.0f, y + 5.5f, x + 9.0f, y + 14.5f, x + 16.0f, y + 10.0f, bg);
        } else {
            jetkvm_fd_fill_rrect(fb, x + 8.5f, y + 7.0f, 2.2f, 6.0f, 0.8f, 0x4f7882U, 1.0f);
            jetkvm_fd_fill_rrect(fb, x + 12.5f, y + 7.0f, 2.2f, 6.0f, 0.8f, 0x4f7882U, 1.0f);
        }
    }

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_ARRAY, 12.0f, 141.0f, 18.0f, 0xf4ce73U, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 36, 155, "Array", JETKVM_FD_WHITE, 0, 0);
    jetkvm_fd_fill_rrect(fb, 92.0f, 145.0f, 78.0f, 9.0f, 3.0f, 0x2a4445U, 1.0f);
    if (has_array && u->capacity > 0U) {
        jetkvm_fd_fill_rrect(fb, 92.0f, 145.0f, 0.78f * (float)u->capacity, 9.0f, 3.0f, 0xf4ce73U, 1.0f);
    }
    if (has_array) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)u->capacity);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_bold20, 227, 157, buf, JETKVM_FD_WHITE, 2, -1);

    draw_unraid_host_row(fb, u, has_host, 166, cyan, 0xd8a6ffU, JETKVM_FD_WHITE);
    jetkvm_fd_fill_rrect(fb, 12.0f, 191.0f, 216.0f, 1.0f, 0.0f, 0x324a4cU, 1.0f);
    draw_unraid_net_row(fb, u, 200, cyan, JETKVM_FD_WHITE);
}

static void render_unraid_airwaves(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x121435U;
    const uint32_t blue = 0x78d9ffU;
    const uint32_t pink = 0xff9cb7U;
    const uint32_t yellow = 0xffdb83U;
    if (t->missing) {
        render_homelab_missing(fb, false, t->link_issue, bg, blue, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_unraid_telemetry_t *u = &t->unraid;
    jetkvm_fd_clear(fb, bg);

    char buf[28];
    int cnt = u->hist_count > 1U ? (int)u->hist_count : 60;
    if (cnt > (int)JETKVM_MAC_HIST_LEN) cnt = (int)JETKVM_MAC_HIST_LEN;
    float rx[JETKVM_MAC_HIST_LEN], tx[JETKVM_MAC_HIST_LEN];
    float max_v = u->net_bound_mbps > 5U ? (float)u->net_bound_mbps : 10.0f;
    for (int i = 0; i < cnt; ++i) {
        rx[i] = (u->hist_count > 0U) ? (float)u->hist_rx_tenths[i] * 0.1f : (float)u->down_mbps_tenths * 0.1f;
        tx[i] = (u->hist_count > 0U) ? (float)u->hist_tx_tenths[i] * 0.1f : (float)u->up_mbps_tenths * 0.1f;
        if (rx[i] > max_v) max_v = rx[i];
        if (tx[i] > max_v) max_v = tx[i];
    }

    if (u->wlan_present) {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_WIFI, 12.0f, 40.0f, 22.0f, blue, 2.3f);
        (void)snprintf(buf, sizeof(buf), "%u clients", (unsigned)u->wlan_clients);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 40, 58, buf, JETKVM_FD_WHITE, 0, -1);
        jetkvm_fd_text(fb, &ui_font_font_book16, 227, 57, "Wi-Fi", blue, 2, 0);
        static const char *const b_lbl[3] = { "2.4G", "5G", "6G" };
        static const uint32_t b_col[3] = { 0xff9cb7U, 0x78d9ffU, 0xffdb83U };
        float tot_c = u->wlan_clients > 0U ? (float)u->wlan_clients : 1.0f;
        for (int i = 0; i < 3; ++i) {
            float bx = 12.0f + (float)i * 74.0f;
            jetkvm_fd_text(fb, &ui_font_font_book16, (int)bx, 78, b_lbl[i], b_col[i], 0, -1);
            (void)snprintf(buf, sizeof(buf), "%u", (unsigned)u->wlan_bands[i]);
            jetkvm_fd_text(fb, &ui_font_font_book16, (int)(bx + 66.0f), 78, buf, JETKVM_FD_WHITE, 2, 0);
            jetkvm_fd_fill_rrect(fb, bx, 82.0f, 66.0f, 4.0f, 2.0f, 0x394062U, 1.0f);
            jetkvm_fd_fill_rrect(fb, bx, 82.0f, 66.0f * (float)u->wlan_bands[i] / tot_c, 4.0f, 2.0f, b_col[i], 1.0f);
        }
        jetkvm_fd_trace(fb, rx, cnt, 13.0f, 92.0f, 213.0f, 32.0f, max_v, blue, 2.2f, true, false, false);
        jetkvm_fd_trace(fb, tx, cnt, 13.0f, 92.0f, 213.0f, 32.0f, max_v, pink, 2.2f, true, false, false);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOWN, 12.0f, 131.0f, 17.0f, blue, 2.8f);
        fmt_mbps_compact(buf, sizeof(buf), u->down_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 33, 146, buf, blue, 0, -1);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_UP, 96.0f, 131.0f, 17.0f, pink, 2.8f);
        fmt_mbps_compact(buf, sizeof(buf), u->up_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 117, 146, buf, pink, 0, -1);
        jetkvm_fd_text(fb, &ui_font_font_book16, 227, 145, "Mb/s", 0xc8c9ebU, 2, 0);
    } else if (u->net_present) {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_NET, 12.0f, 40.0f, 22.0f, blue, 2.3f);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 40, 58, "Unraid LAN", JETKVM_FD_WHITE, 0, 0);
        jetkvm_fd_text(fb, &ui_font_font_book16, 227, 57, "Live", blue, 2, 0);
        (void)snprintf(buf, sizeof(buf), "%.12s %.6s (60s)",
                       u->host[0] ? u->host : "Server",
                       u->net_label[0] ? u->net_label : "LAN");
        jetkvm_fd_text(fb, &ui_font_font_book16, 13, 77, buf, 0xc8c9ebU, 0, 0);
        jetkvm_fd_trace(fb, rx, cnt, 13.0f, 86.0f, 213.0f, 38.0f, max_v, blue, 2.2f, true, false, false);
        jetkvm_fd_trace(fb, tx, cnt, 13.0f, 86.0f, 213.0f, 38.0f, max_v, pink, 2.2f, true, false, false);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOWN, 12.0f, 131.0f, 17.0f, blue, 2.8f);
        fmt_mbps_compact(buf, sizeof(buf), u->down_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 33, 146, buf, blue, 0, -1);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_UP, 96.0f, 131.0f, 17.0f, pink, 2.8f);
        fmt_mbps_compact(buf, sizeof(buf), u->up_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 117, 146, buf, pink, 0, -1);
        jetkvm_fd_text(fb, &ui_font_font_book16, 227, 145, "Mb/s", 0xc8c9ebU, 2, 0);
    } else {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_OFFLINE, 102.0f, 48.0f, 34.0f, pink, 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 120, 106, "No Wi-Fi data", JETKVM_FD_WHITE, 1, 0);
        jetkvm_fd_text(fb, &ui_font_font_book16, 120, 130, "Check the AP feed", blue, 1, 0);
    }

    bool has_host = hl_telem_has(t, JETKVM_TELEM_UNRAID_HOST);
    bool has_array = hl_telem_has(t, JETKVM_TELEM_UNRAID_ARRAY);
    bool has_docker = hl_telem_has(t, JETKVM_TELEM_UNRAID_DOCKER);
    jetkvm_fd_fill_rrect(fb, 12.0f, 155.0f, 216.0f, 1.0f, 0.0f, 0x393c65U, 1.0f);
    draw_unraid_host_row(fb, u, has_host, 161, blue, pink, JETKVM_FD_WHITE);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_ARRAY, 12.0f, 184.0f, 17.0f, yellow, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 35, 198, "Array", JETKVM_FD_WHITE, 0, 0);
    if (has_array) {
        fmt_tb_pair(buf, sizeof(buf), u);
    } else {
        (void)snprintf(buf, sizeof(buf), "-- TB");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 198, buf, yellow, 2, 0);

    draw_unraid_docks_row(fb, u, has_docker, 206, u->problem ? pink : blue, JETKVM_FD_WHITE);
}

static void render_unraid_load_rings(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x080e16U;
    static const uint32_t cols[3] = { 0x94f756U, 0xff878eU, 0x61dfffU };
    static const uint32_t tracks[3] = { 0x253921U, 0x421f2bU, 0x142d43U };
    static const char *const lbls[3] = { "CPU", "RAM", "Array" };
    static const jetkvm_fd_icon_t ics[3] = {
        JETKVM_FD_ICON_CPU, JETKVM_FD_ICON_RAM, JETKVM_FD_ICON_ARRAY
    };
    if (t->missing) {
        render_homelab_missing(fb, false, t->link_issue, bg, cols[0], JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_unraid_telemetry_t *u = &t->unraid;
    bool has_host = hl_telem_has(t, JETKVM_TELEM_UNRAID_HOST);
    bool has_array = hl_telem_has(t, JETKVM_TELEM_UNRAID_ARRAY);
    bool has_docker = hl_telem_has(t, JETKVM_TELEM_UNRAID_DOCKER);
    const uint8_t vals[3] = { u->cpu, u->ram, u->capacity };
    const bool known[3] = { has_host, has_host, has_array };
    jetkvm_fd_clear(fb, bg);

    const float cx = 68.0f;
    const float cy = 102.0f;
    char buf[16];
    for (int i = 0; i < 3; ++i) {
        float r = 46.0f - (float)i * 12.5f;
        int y = 44 + i * 39;
        jetkvm_fd_arc(fb, cx, cy, r, 9.0f, -90.0f, 360.0f, tracks[i]);
        if (known[i] && vals[i] > 0U) {
            jetkvm_fd_arc(fb, cx, cy, r, 9.0f, -90.0f, 3.6f * (float)vals[i], cols[i]);
        }
        if (known[i]) {
            float rad = (float)vals[i] * 2.0f * (float)M_PI / 100.0f;
            jetkvm_fd_dot(fb, cx + r * sinf(rad), cy - r * cosf(rad), 2.5f, bg);
        }
        jetkvm_fd_icon(fb, ics[i], 138.0f, (float)y, 16.0f, cols[i], 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 159, y + 14, lbls[i], cols[i], 0, 0);
        if (known[i]) {
            (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)vals[i]);
        } else {
            (void)snprintf(buf, sizeof(buf), "--");
        }
        jetkvm_fd_text(fb, &ui_font_font_bold20, 138, y + 34, buf, JETKVM_FD_WHITE, 0, -1);
    }
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_TOWER, cx - 9.0f, cy - 9.0f, 18.0f, JETKVM_FD_WHITE, 2.2f);

    jetkvm_fd_fill_rrect(fb, 13.0f, 165.0f, 214.0f, 1.0f, 0.0f, 0x273242U, 1.0f);
    draw_unraid_docks_row(fb, u, has_docker, 174, u->problem ? 0xffb677U : cols[0], JETKVM_FD_WHITE);
    draw_unraid_net_row(fb, u, 203, cols[2], JETKVM_FD_WHITE);
}

static void render_unraid_topology(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0x1d1331U;
    const uint32_t violet = 0xcbabffU;
    const uint32_t gold = 0xffda7dU;
    const uint32_t mint = 0x68f2c7U;
    const uint32_t warn = 0xff9b86U;
    if (t->missing) {
        render_homelab_missing(fb, false, t->link_issue, bg, violet, JETKVM_FD_WHITE);
        return;
    }
    const jetkvm_unraid_telemetry_t *u = &t->unraid;
    bool has_host = hl_telem_has(t, JETKVM_TELEM_UNRAID_HOST);
    bool has_array = hl_telem_has(t, JETKVM_TELEM_UNRAID_ARRAY);
    bool has_docker = hl_telem_has(t, JETKVM_TELEM_UNRAID_DOCKER);
    uint32_t c = u->problem ? warn : mint;
    jetkvm_fd_clear(fb, bg);

    for (int i = 0; i < 3; ++i) {
        float y = 42.0f + (float)i * 15.0f;
        jetkvm_fd_fill_rrect(fb, 13.0f, y, 48.0f, 12.0f, 3.0f, violet, 1.0f);
        jetkvm_fd_dot(fb, 19.0f, y + 6.0f, 2.2f, bg);
        jetkvm_fd_fill_rrect(fb, 27.0f, y + 4.0f, 28.0f, 4.0f, 1.0f, bg, 1.0f);
    }

    char buf[24];
    jetkvm_fd_text(fb, &ui_font_font_bold20, 74, 58, u->host[0] ? u->host : "Unraid", JETKVM_FD_WHITE, 0, 0);
    if (has_host) {
        (void)snprintf(buf, sizeof(buf), "CPU %u%%", (unsigned)u->cpu);
    } else {
        (void)snprintf(buf, sizeof(buf), "CPU --");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 74, 80, buf, violet, 0, 0);
    if (has_host) {
        (void)snprintf(buf, sizeof(buf), "RAM %u%%", (unsigned)u->ram);
    } else {
        (void)snprintf(buf, sizeof(buf), "RAM --");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 80, buf, violet, 2, 0);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_ARRAY, 12.0f, 94.0f, 18.0f, gold, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 36, 109, "Array", JETKVM_FD_WHITE, 0, 0);
    if (has_array) {
        fmt_tb_pair(buf, sizeof(buf), u);
    } else {
        (void)snprintf(buf, sizeof(buf), "-- TB");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 109, buf, gold, 2, 0);

    jetkvm_fd_line(fb, 120.0f, 117.0f, 120.0f, 128.0f, 2.0f, c, 1.0f);
    jetkvm_fd_line(fb, 120.0f, 128.0f, 60.0f, 128.0f, 2.0f, c, 1.0f);
    jetkvm_fd_line(fb, 60.0f, 128.0f, 60.0f, 141.0f, 2.0f, c, 1.0f);
    if (u->wlan_present || u->net_present) {
        jetkvm_fd_line(fb, 120.0f, 128.0f, 180.0f, 128.0f, 2.0f, violet, 1.0f);
        jetkvm_fd_line(fb, 180.0f, 128.0f, 180.0f, 141.0f, 2.0f, violet, 1.0f);
    } else {
        jetkvm_fd_dashed_line(fb, 120.0f, 128.0f, 180.0f, 128.0f, 1.8f, 0xc5bcd2U, 4.0f, 4.0f);
        jetkvm_fd_dashed_line(fb, 180.0f, 128.0f, 180.0f, 141.0f, 1.8f, 0xc5bcd2U, 4.0f, 4.0f);
    }
    jetkvm_fd_dot(fb, 120.0f, 128.0f, 3.8f, JETKVM_FD_WHITE);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOCKER, 48.0f, 142.0f, 24.0f, c, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 60, 182, "Docker", c, 1, 0);
    if (has_docker) {
        (void)snprintf(buf, sizeof(buf), "%u/%u", (unsigned)u->running, (unsigned)u->total_containers);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_bold20, 60, 203, buf, JETKVM_FD_WHITE, 1, -1);
    const char *dock_sub;
    if (!has_docker) {
        dock_sub = "no data";
    } else if (u->problem && u->problem_label[0]) {
        dock_sub = strcasecmp(u->problem_label, "Containers stopped") == 0 ?
                       "stopped" : u->problem_label;
    } else if (u->total_containers == 0U && u->running == 0U) {
        dock_sub = "none";
    } else {
        dock_sub = "running";
    }
    char sub_fit[24];
    jetkvm_fd_fit_text(&ui_font_font_book16, dock_sub, 0, 100, sub_fit, sizeof(sub_fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, 60, 222, sub_fit, c, 1, 0);

    if (u->wlan_present) {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_WIFI, 168.0f, 142.0f, 24.0f, violet, 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 180, 182, "Wi-Fi", violet, 1, 0);
        (void)snprintf(buf, sizeof(buf), "%u cli", (unsigned)u->wlan_clients);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 180, 203, buf, JETKVM_FD_WHITE, 1, 0);
        fmt_mbps_compact(buf, sizeof(buf), u->down_mbps_tenths);
        char sbuf[32];
        (void)snprintf(sbuf, sizeof(sbuf), "%.12s Mb/s", buf);
        jetkvm_fd_text(fb, &ui_font_font_book16, 180, 222, sbuf, violet, 1, 0);
    } else if (u->net_present) {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_NET, 168.0f, 142.0f, 24.0f, violet, 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 180, 182, "LAN", violet, 1, 0);
        fmt_mbps_compact(buf, sizeof(buf), u->down_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 180, 203, buf, JETKVM_FD_WHITE, 1, 0);
        jetkvm_fd_text(fb, &ui_font_font_book16, 180, 222, "rx Mb/s", violet, 1, 0);
    } else {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_OFFLINE, 168.0f, 142.0f, 24.0f, violet, 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 180, 182, "Wi-Fi", violet, 1, 0);
        jetkvm_fd_text(fb, &ui_font_font_book18, 180, 203, "No data", JETKVM_FD_WHITE, 1, 0);
        jetkvm_fd_text(fb, &ui_font_font_book16, 180, 222, "Check AP", violet, 1, 0);
    }
}

static void render_unraid_strip_chart(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t)
{
    const uint32_t bg = 0xf1f4eaU;
    const uint32_t teal = 0x006550U;
    const uint32_t blue = 0x1b4bafU;
    const uint32_t red = 0xa9370fU;
    if (t->missing) {
        render_homelab_missing(fb, false, t->link_issue, bg, teal, JETKVM_FD_INK);
        return;
    }
    const jetkvm_unraid_telemetry_t *u = &t->unraid;
    bool has_host = hl_telem_has(t, JETKVM_TELEM_UNRAID_HOST);
    bool has_array = hl_telem_has(t, JETKVM_TELEM_UNRAID_ARRAY);
    bool has_docker = hl_telem_has(t, JETKVM_TELEM_UNRAID_DOCKER);
    jetkvm_fd_clear(fb, bg);

    int cnt = u->hist_count > 1U ? (int)u->hist_count : 60;
    if (cnt > (int)JETKVM_MAC_HIST_LEN) cnt = (int)JETKVM_MAC_HIST_LEN;
    float hc[JETKVM_MAC_HIST_LEN], hr[JETKVM_MAC_HIST_LEN];
    float rx[JETKVM_MAC_HIST_LEN], tx[JETKVM_MAC_HIST_LEN];
    float max_net = u->net_bound_mbps > 5U ? (float)u->net_bound_mbps : 10.0f;
    for (int i = 0; i < cnt; ++i) {
        hc[i] = (u->hist_count > 0U) ? (float)u->hist_cpu[i] : (float)u->cpu;
        hr[i] = (u->hist_count > 0U) ? (float)u->hist_ram[i] : (float)u->ram;
        rx[i] = (u->hist_count > 0U) ? (float)u->hist_rx_tenths[i] * 0.1f : (float)u->down_mbps_tenths * 0.1f;
        tx[i] = (u->hist_count > 0U) ? (float)u->hist_tx_tenths[i] * 0.1f : (float)u->up_mbps_tenths * 0.1f;
        if (rx[i] > max_net) max_net = rx[i];
        if (tx[i] > max_net) max_net = tx[i];
    }

    char buf[24];
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_CPU, 12.0f, 47.0f, 17.0f, teal, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 33, 61, "CPU", teal, 0, 0);
    if (has_host) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)u->cpu);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_bold20, 111, 62, buf, JETKVM_FD_INK, 2, -1);
    jetkvm_fd_fill_rrect(fb, 120.0f, 67.0f, 107.0f, 1.0f, 0.0f, 0xb7c5beU, 1.0f);
    if (has_host) {
        jetkvm_fd_trace(fb, hc, cnt, 121.0f, 42.0f, 104.0f, 24.0f, 100.0f, teal, 2.0f, true, false, true);
    }

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_RAM, 12.0f, 82.0f, 17.0f, blue, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 33, 96, "RAM", blue, 0, 0);
    if (has_host) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)u->ram);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    jetkvm_fd_text(fb, &ui_font_font_bold20, 111, 97, buf, JETKVM_FD_INK, 2, -1);
    jetkvm_fd_fill_rrect(fb, 120.0f, 102.0f, 107.0f, 1.0f, 0.0f, 0xb7c5beU, 1.0f);
    if (has_host) {
        jetkvm_fd_trace(fb, hr, cnt, 121.0f, 77.0f, 104.0f, 24.0f, 100.0f, blue, 2.0f, true, false, true);
    }

    if (u->wlan_present || u->net_present) {
        jetkvm_fd_icon(fb, u->wlan_present ? JETKVM_FD_ICON_WIFI : JETKVM_FD_ICON_NET,
                       12.0f, 117.0f, 18.0f, teal, 2.2f);
        if (u->wlan_present) {
            (void)snprintf(buf, sizeof(buf), "%u cli", (unsigned)u->wlan_clients);
        } else {
            (void)snprintf(buf, sizeof(buf), "LAN");
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, 35, 132, buf, JETKVM_FD_INK, 0, 0);
        jetkvm_fd_trace(fb, rx, cnt, 121.0f, 113.0f, 104.0f, 24.0f, max_net, teal, 2.0f, true, false, false);
        jetkvm_fd_trace(fb, tx, cnt, 121.0f, 113.0f, 104.0f, 24.0f, max_net, red, 1.9f, false, false, false);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOWN, 12.0f, 147.0f, 16.0f, teal, 2.8f);
        fmt_mbps_compact(buf, sizeof(buf), u->down_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 32, 162, buf, teal, 0, -1);
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_UP, 94.0f, 147.0f, 16.0f, red, 2.8f);
        fmt_mbps_compact(buf, sizeof(buf), u->up_mbps_tenths);
        jetkvm_fd_text(fb, &ui_font_font_bold20, 114, 162, buf, red, 0, -1);
        jetkvm_fd_text(fb, &ui_font_font_book16, 227, 161, "Mb/s", JETKVM_FD_INK, 2, 0);
    } else {
        jetkvm_fd_icon(fb, JETKVM_FD_ICON_OFFLINE, 12.0f, 132.0f, 18.0f, red, 2.2f);
        jetkvm_fd_text(fb, &ui_font_font_book16, 38, 147, "Check Wi-Fi feed", JETKVM_FD_INK, 0, 0);
    }

    jetkvm_fd_fill_rrect(fb, 12.0f, 173.0f, 216.0f, 1.0f, 0.0f, 0xafbbb7U, 1.0f);

    jetkvm_fd_icon(fb, JETKVM_FD_ICON_ARRAY, 12.0f, 181.0f, 17.0f, JETKVM_FD_INK, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 35, 195, "Array", JETKVM_FD_INK, 0, 0);
    if (has_array) {
        fmt_tb_pair(buf, sizeof(buf), u);
    } else {
        (void)snprintf(buf, sizeof(buf), "-- TB");
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, 227, 195, buf, JETKVM_FD_INK, 2, 0);

    if (has_docker) {
        (void)snprintf(buf, sizeof(buf), "%u/%u", (unsigned)u->running, (unsigned)u->total_containers);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    int count_w = jetkvm_fd_measure_text(&ui_font_font_bold20, buf, -1);
    int avail_px = (227 - count_w - 8) - 35;
    if (avail_px < 48) avail_px = 48;
    const char *dlbl = (u->problem && u->problem_label[0]) ? u->problem_label : "Docker";
    if (u->problem && strcasecmp(dlbl, "Containers stopped") == 0 &&
        jetkvm_fd_measure_text(&ui_font_font_book16, dlbl, 0) > avail_px) {
        dlbl = "Stopped";
    }
    char dlbl_fit[24];
    jetkvm_fd_fit_text(&ui_font_font_book16, dlbl, 0, avail_px, dlbl_fit, sizeof(dlbl_fit));
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_DOCKER, 12.0f, 206.0f, 17.0f, u->problem ? red : JETKVM_FD_INK, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, 35, 220, dlbl_fit,
                   u->problem ? red : JETKVM_FD_INK, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_bold20, 227, 221, buf, JETKVM_FD_INK, 2, -1);
}

void jetkvm_screen_homelab_face_render(uint16_t *fb_rgb565,
                                       const jetkvm_screen_mac_telemetry_t *t)
{
    switch (t->layout) {
    case JETKVM_BAMBU_FACE_BUILD_PLATE:
        render_bambu_build_plate(fb_rgb565, t);
        break;
    case JETKVM_BAMBU_FACE_TIME_DIAL:
        render_bambu_time_dial(fb_rgb565, t);
        break;
    case JETKVM_BAMBU_FACE_THERMALS:
        render_bambu_thermals(fb_rgb565, t);
        break;
    case JETKVM_BAMBU_FACE_SPOOL_RACK:
        render_bambu_spool_rack(fb_rgb565, t);
        break;
    case JETKVM_BAMBU_FACE_LAYER_STACK:
        render_bambu_layer_stack(fb_rgb565, t);
        break;
    case JETKVM_BAMBU_FACE_JOB_TICKET:
        render_bambu_job_ticket(fb_rgb565, t);
        break;
    case JETKVM_UNRAID_FACE_ARRAY_BAY:
        render_unraid_array_bay(fb_rgb565, t);
        break;
    case JETKVM_UNRAID_FACE_CONTAINER_WALL:
        render_unraid_container_wall(fb_rgb565, t);
        break;
    case JETKVM_UNRAID_FACE_AIRWAVES:
        render_unraid_airwaves(fb_rgb565, t);
        break;
    case JETKVM_UNRAID_FACE_LOAD_RINGS:
        render_unraid_load_rings(fb_rgb565, t);
        break;
    case JETKVM_UNRAID_FACE_TOPOLOGY:
        render_unraid_topology(fb_rgb565, t);
        break;
    case JETKVM_UNRAID_FACE_STRIP_CHART:
        render_unraid_strip_chart(fb_rgb565, t);
        break;
    default:
        break;
    }
}

static void draw_net_footer_3col(uint16_t *fb, int ox, int oy, int w, int h,
                                 const char *t0, const char *v0, uint32_t c0,
                                 const char *t1, const char *v1, uint32_t c1,
                                 const char *t2, const char *v2, uint32_t c2)
{
    const char *titles[3] = {t0, t1, t2};
    const char *vals[3] = {v0, v1, v2};
    const uint32_t cols[3] = {c0, c1, c2};
    int ty = oy + h - 22;
    int vy = oy + h - 3;
    for (int i = 0; i < 3; ++i) {
        int cx = ox + (w * (2 * i + 1)) / 6;
        jetkvm_fd_text(fb, &ui_font_font_book16, cx, ty, titles[i], 0xb4b6b5U, 1, -1);
        jetkvm_fd_text(fb, &ui_font_font_book16, cx, vy, vals[i], cols[i], 1, -1);
    }
}

void jetkvm_screen_network_face_render(uint16_t *fb_rgb565,
                                       const jetkvm_screen_mac_telemetry_t *t,
                                       bool show_port_bar)
{
    if (fb_rgb565 == NULL || t == NULL) {
        return;
    }
    const uint32_t bg = 0x07131aU, teal = 0x54f3ceU, sky = 0x63dbffU;
    const uint32_t gold = 0xffcf63U, red = 0xff6b7aU, white = 0xf6f9fcU, muted = 0x8ea4b5U;
    int ox = 12;
    int oy = show_port_bar ? 40 : 12;
    int w = 216;
    int h = show_port_bar ? 192 : 216;

    jetkvm_fd_clear(fb_rgb565, bg);
    const jetkvm_network_telemetry_t *n = &t->net;
    if (t->missing || !n->online) {
        jetkvm_fd_icon(fb_rgb565, JETKVM_FD_ICON_OFFLINE, 102.0f, (float)(oy + h / 2 - 40), 36.0f, red, 2.3f);
        jetkvm_fd_text(fb_rgb565, &ui_font_font_bold20, 120, oy + h / 2 + 16, "Home Network", white, 1, 0);
        jetkvm_fd_text(fb_rgb565, &ui_font_font_book16, 120, oy + h / 2 + 40, "Offline / No telemetry", red, 1, 0);
        return;
    }

    uint32_t st_col = n->degraded ? gold : teal;
    jetkvm_fd_icon(fb_rgb565, JETKVM_FD_ICON_ROUTER, (float)ox, (float)(oy + 2), 18.0f, st_col, 2.2f);
    char fit[24];
    jetkvm_fd_fit_text(&ui_font_font_book16, n->gateway[0] ? n->gateway : "Home Net", 0, w - 92, fit, sizeof(fit));
    jetkvm_fd_text(fb_rgb565, &ui_font_font_book16, ox + 24, oy + 17, fit, white, 0, 0);
    jetkvm_fd_text(fb_rgb565, &ui_font_font_book16, ox + w - 2, oy + 17,
                   n->degraded ? "Degraded" : "Healthy", st_col, 2, 0);

    if (t->layout == JETKVM_NET_FACE_BANDS) {
        char buf[40];
        (void)snprintf(buf, sizeof(buf), "%u", (unsigned)n->clients_total);
        jetkvm_fd_text(fb_rgb565, &ui_font_display_bold34, ox + 2, oy + 62, buf, white, 0, -2);
        jetkvm_fd_text(fb_rgb565, &ui_font_font_book16, ox + 64, oy + 58, "Wi-Fi clients", muted, 0, 0);

        const char *bnames[3] = {"2.4 GHz", "5 GHz", "6 GHz"};
        const uint16_t bvals[3] = {n->clients_2g, n->clients_5g, n->clients_6g};
        const uint32_t bcols[3] = {gold, sky, teal};
        uint16_t bmax = 1U;
        for (int i = 0; i < 3; ++i) {
            if (bvals[i] > bmax) bmax = bvals[i];
        }
        for (int i = 0; i < 3; ++i) {
            int ry = oy + 78 + i * 32;
            jetkvm_fd_text(fb_rgb565, &ui_font_font_book16, ox + 2, ry + 14, bnames[i], bcols[i], 0, 0);
            jetkvm_fd_meter(fb_rgb565, (float)(ox + 72), (float)(ry + 4), 104.0f, 10.0f,
                            (int)((uint32_t)bvals[i] * 100U / bmax), bcols[i], 0x162b38U, 12, 2.0f);
            (void)snprintf(buf, sizeof(buf), "%u", (unsigned)bvals[i]);
            jetkvm_fd_text(fb_rgb565, &ui_font_font_bold20, ox + w - 2, ry + 15, buf, white, 2, 0);
        }
        (void)snprintf(buf, sizeof(buf), "APs %u/%u   Health %u%%",
                       (unsigned)n->aps_online, (unsigned)n->aps_total, (unsigned)n->health_pct);
        jetkvm_fd_text(fb_rgb565, &ui_font_font_book16, ox + w / 2, oy + h - 4, buf, muted, 1, 0);
        return;
    }

    char dstr[20], ustr[20], pstr[20];
    (void)snprintf(dstr, sizeof(dstr), "%u.%u", (unsigned)(n->down_mbps_tenths / 10U), (unsigned)(n->down_mbps_tenths % 10U));
    (void)snprintf(ustr, sizeof(ustr), "%u.%u", (unsigned)(n->up_mbps_tenths / 10U), (unsigned)(n->up_mbps_tenths % 10U));
    jetkvm_fd_icon(fb_rgb565, JETKVM_FD_ICON_DOWN, (float)ox, (float)(oy + 32), 18.0f, teal, 2.4f);
    jetkvm_fd_text(fb_rgb565, &ui_font_font_bold30, ox + 22, oy + 52, dstr, teal, 0, -1);
    jetkvm_fd_icon(fb_rgb565, JETKVM_FD_ICON_UP, (float)(ox + 114), (float)(oy + 32), 18.0f, sky, 2.4f);
    jetkvm_fd_text(fb_rgb565, &ui_font_font_bold30, ox + 136, oy + 52, ustr, sky, 0, -1);
    jetkvm_fd_text(fb_rgb565, &ui_font_font_book16, ox + w - 2, oy + 68, "Mbps", muted, 2, 0);

    int gy = oy + 76;
    int gh = h >= 210 ? 56 : 44;
    if (n->hist_count > 1U) {
        float hd[JETKVM_MAC_HIST_LEN], hu[JETKVM_MAC_HIST_LEN];
        int cnt = n->hist_count > JETKVM_MAC_HIST_LEN ? JETKVM_MAC_HIST_LEN : (int)n->hist_count;
        float mx = 100.0f;
        for (int i = 0; i < cnt; ++i) {
            if ((float)n->hist_down_tenths[i] > mx) mx = (float)n->hist_down_tenths[i];
            if ((float)n->hist_up_tenths[i] > mx) mx = (float)n->hist_up_tenths[i];
        }
        for (int i = 0; i < cnt; ++i) {
            hd[i] = (float)n->hist_down_tenths[i] / mx;
            hu[i] = (float)n->hist_up_tenths[i] / mx;
        }
        jetkvm_fd_trace(fb_rgb565, hd, cnt, (float)ox, (float)gy, (float)w, (float)gh, 1.0f, teal, 2.0f, true, false, true);
        jetkvm_fd_trace(fb_rgb565, hu, cnt, (float)ox, (float)gy, (float)w, (float)gh, 1.0f, sky, 1.8f, false, false, false);
    }

    int fy = gy + gh + 10;
    jetkvm_fd_line(fb_rgb565, (float)ox, (float)fy, (float)(ox + w), (float)fy, 1.0f, 0x1d3545U, 1.0f);
    (void)snprintf(pstr, sizeof(pstr), "%u.%u ms", (unsigned)(n->latency_tenths / 10U), (unsigned)(n->latency_tenths % 10U));
    char lstr[16], cstr[16];
    (void)snprintf(lstr, sizeof(lstr), "%u.%02u%%", (unsigned)(n->loss_hundredths / 100U), (unsigned)(n->loss_hundredths % 100U));
    (void)snprintf(cstr, sizeof(cstr), "%u / %uAP", (unsigned)n->clients_total, (unsigned)n->aps_online);
    draw_net_footer_3col(fb_rgb565, ox, oy, w, h,
                         "Ping", pstr, n->latency_tenths > 600U ? gold : white,
                         "Loss", lstr, n->loss_hundredths > 100U ? red : teal,
                         "Wi-Fi", cstr, sky);
}
