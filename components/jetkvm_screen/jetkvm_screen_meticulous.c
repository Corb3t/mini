#include "jetkvm_screen_face_draw.h"
#include "assets/meticulous_covers.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const uint32_t M_BLACK = 0x020303U;
static const uint32_t M_MILK = 0xf7f5efU;
static const uint32_t M_PAPER = 0xf5f4efU;
static const uint32_t M_INK = 0x181819U;
static const uint32_t M_PALE = 0xb4b6b5U;
static const uint32_t M_MINT = 0x91dfc3U;
static const uint32_t M_GOLD = 0xffcf63U;
static const uint32_t M_BLUE = 0x86cefcU;
static const uint32_t M_RED = 0xd84429U;
static const uint32_t M_RED_PAPER = 0xb8321bU;
static const uint32_t M_FOREST = 0x12644bU;

static float clamp01_m(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

static bool metic_is_before_brew(const jetkvm_meticulous_telemetry_t *b)
{
    return b->state == JETKVM_METIC_STATE_OFFLINE ||
           b->state == JETKVM_METIC_STATE_IDLE ||
           b->state == JETKVM_METIC_STATE_HEATING ||
           b->state == JETKVM_METIC_STATE_READY;
}

static bool metic_is_pulling(const jetkvm_meticulous_telemetry_t *b)
{
    return b->state == JETKVM_METIC_STATE_PREINFUSION ||
           b->state == JETKVM_METIC_STATE_BREWING;
}

static bool metic_is_ready(const jetkvm_meticulous_telemetry_t *b)
{
    return b->state == JETKVM_METIC_STATE_READY && b->ready_confirmed;
}

static bool metic_is_done(const jetkvm_meticulous_telemetry_t *b)
{
    return b->state == JETKVM_METIC_STATE_COMPLETE && b->shot_confirmed;
}

static const char *metic_status_label(const jetkvm_meticulous_telemetry_t *b)
{
    switch (b->state) {
    case JETKVM_METIC_STATE_OFFLINE: return "Offline";
    case JETKVM_METIC_STATE_IDLE: return "Idle";
    case JETKVM_METIC_STATE_HEATING: return "Heating";
    case JETKVM_METIC_STATE_READY: return b->ready_confirmed ? "Ready to brew" : "Stabilizing";
    case JETKVM_METIC_STATE_PREINFUSION: return "Preinfusion";
    case JETKVM_METIC_STATE_BREWING: return "Brewing";
    case JETKVM_METIC_STATE_FINISHING: return b->target_reached ? "Retracting" : "Finishing";
    case JETKVM_METIC_STATE_COMPLETE: return b->shot_confirmed ? "Brew complete" : "Settling";
    case JETKVM_METIC_STATE_PURGING: return "Purging";
    case JETKVM_METIC_STATE_ERROR: return "Shot error";
    default: return "Idle";
    }
}

static void metic_hint_str(const jetkvm_meticulous_telemetry_t *b, char *dst, size_t cap)
{
    if (b->state == JETKVM_METIC_STATE_OFFLINE) {
        (void)snprintf(dst, cap, "Machine unreachable");
    } else if (b->state == JETKVM_METIC_STATE_ERROR) {
        (void)snprintf(dst, cap, "%s", b->error_msg[0] ? b->error_msg : "Interrupted");
    } else if (metic_is_done(b)) {
        (void)snprintf(dst, cap, "Remove cup");
    } else if (b->state == JETKVM_METIC_STATE_FINISHING) {
        (void)snprintf(dst, cap, "Piston retracting");
    } else if (metic_is_ready(b)) {
        (void)snprintf(dst, cap, "Dial to brew");
    } else if (b->state == JETKVM_METIC_STATE_HEATING) {
        if (b->heat_eta_sec > 0U) {
            (void)snprintf(dst, cap, "Est. %um %02us",
                           (unsigned)(b->heat_eta_sec / 60U),
                           (unsigned)(b->heat_eta_sec % 60U));
        } else {
            (void)snprintf(dst, cap, "Warming chamber");
        }
    } else if (b->state == JETKVM_METIC_STATE_PURGING) {
        (void)snprintf(dst, cap, "Purging group");
    } else if (b->stage[0] != '\0') {
        (void)snprintf(dst, cap, "%s", b->stage);
    } else {
        (void)snprintf(dst, cap, "Target %u.%u g",
                       (unsigned)(b->target_yield_tenths / 10U),
                       (unsigned)(b->target_yield_tenths % 10U));
    }
}

static void metic_hero_val(const jetkvm_meticulous_telemetry_t *b,
                           char *val, size_t vcap, char *unit, size_t ucap,
                           float *prog_out)
{
    if (b->state == JETKVM_METIC_STATE_OFFLINE) {
        (void)snprintf(val, vcap, "--");
        unit[0] = '\0';
        *prog_out = 0.0f;
        return;
    }
    if (metic_is_before_brew(b)) {
        (void)snprintf(val, vcap, "%u.%u",
                       (unsigned)(b->water_temp_tenths / 10U),
                       (unsigned)(b->water_temp_tenths % 10U));
        (void)snprintf(unit, ucap, "C");
        float tgt = b->target_temp_tenths > 0U ? (float)b->target_temp_tenths : 930.0f;
        *prog_out = clamp01_m((float)b->water_temp_tenths / tgt);
        return;
    }
    (void)snprintf(val, vcap, "%u.%u",
                   (unsigned)(b->weight_tenths / 10U),
                   (unsigned)(b->weight_tenths % 10U));
    (void)snprintf(unit, ucap, "g");
    float goal = b->target_yield_tenths > 0U ? (float)b->target_yield_tenths : 360.0f;
    *prog_out = clamp01_m((float)b->weight_tenths / goal);
}

static void draw_status_pill(uint16_t *fb, int ox, int oy, int w,
                             const char *label, uint32_t col)
{
    int pw = 148;
    int px = ox + (w - pw) / 2;
    jetkvm_fd_stroke_rrect(fb, (float)px, (float)oy, (float)pw, 20.0f, 9.0f, 1.0f, 0x59595aU, 1.0f);
    char fit[24];
    jetkvm_fd_fit_text(&ui_font_font_book16, label, 0, pw - 12, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w / 2, oy + 15, fit, col, 1, 0);
}

static void draw_footer_3col(uint16_t *fb, int ox, int oy, int w, int h,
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
        jetkvm_fd_text(fb, &ui_font_font_book16, cx, ty, titles[i], M_PALE, 1, -1);
        jetkvm_fd_text(fb, &ui_font_font_book16, cx, vy, vals[i], cols[i], 1, -1);
    }
}

static void draw_meticulous_machine(uint16_t *fb, const jetkvm_meticulous_telemetry_t *b,
                                    float x, float y, float k)
{
    uint32_t led = (metic_is_ready(b) || metic_is_done(b)) ? M_MINT :
                   metic_is_pulling(b) ? M_BLUE :
                   b->state == JETKVM_METIC_STATE_ERROR ? M_RED : M_GOLD;
    float piston_off = metic_is_pulling(b) ? 4.0f : (b->state == JETKVM_METIC_STATE_FINISHING ? 2.0f : 0.0f);

    jetkvm_fd_fill_rrect(fb, x + 6.0f * k, y + 6.0f * k, 86.0f * k, 146.0f * k, 3.0f, 0x222124U, 1.0f);
    jetkvm_fd_line(fb, x + 6.0f * k, y + 7.0f * k, x + 92.0f * k, y + 7.0f * k, 1.0f, 0x626264U, 1.0f);

    jetkvm_fd_fill_rrect(fb, x + 15.0f * k, y + 2.0f * k, 33.0f * k, 43.0f * k, 2.0f, 0x2e2d31U, 1.0f);
    jetkvm_fd_line(fb, x + 16.0f * k, y + 3.0f * k, x + 47.0f * k, y + 3.0f * k, 1.0f, 0x6d6a6eU, 1.0f);
    jetkvm_fd_fill_rrect(fb, x + 27.0f * k, y + (44.0f + piston_off) * k, 10.0f * k, 18.0f * k, 1.0f, 0xc8c7c5U, 1.0f);

    jetkvm_fd_fill_rrect(fb, x + 11.0f * k, y + 58.0f * k, 42.0f * k, 44.0f * k, 6.0f, 0x19181bU, 1.0f);
    jetkvm_fd_line(fb, x + 8.0f * k, y + 58.0f * k, x + 56.0f * k, y + 58.0f * k, 1.5f, 0x757276U, 1.0f);
    jetkvm_fd_fill_rrect(fb, x + 15.0f * k, y + 102.0f * k, 34.0f * k, 5.0f * k, 1.0f, 0xbab9b9U, 1.0f);
    jetkvm_fd_line(fb, x + 46.0f * k, y + 104.0f * k, x + 86.0f * k, y + 99.0f * k, 4.0f * k, 0x1a1a1cU, 1.0f);

    jetkvm_fd_dot(fb, x + 76.0f * k, y + 22.0f * k, 10.5f * k, 0x535257U);
    jetkvm_fd_dot(fb, x + 76.0f * k, y + 22.0f * k, 9.2f * k, 0x030304U);
    jetkvm_fd_arc(fb, x + 76.0f * k, y + 22.0f * k, 7.2f * k, 1.6f, -210.0f, 240.0f, led);

    jetkvm_fd_dot(fb, x + 77.0f * k, y + 43.0f * k, 6.8f * k, 0x0a0a0bU);
    jetkvm_fd_dot(fb, x + 77.0f * k, y + 43.0f * k, 5.2f * k, 0x2c2c2fU);

    jetkvm_fd_fill_rrect(fb, x + 2.0f * k, y + 148.0f * k, 94.0f * k, 12.0f * k, 2.0f, 0x161618U, 1.0f);
    for (int i = 0; i < 6; ++i) {
        float ly = y + (150.0f + (float)i * 1.8f) * k;
        jetkvm_fd_line(fb, x + 6.0f * k, ly, x + 92.0f * k, ly, 1.0f, 0x575559U, 0.8f);
    }
    jetkvm_fd_fill_rrect(fb, x + 1.0f * k, y + 160.0f * k, 96.0f * k, 10.0f * k, 1.0f, 0x262528U, 1.0f);

    if (metic_is_pulling(b) && b->weight_tenths > 0U) {
        jetkvm_fd_line(fb, x + 32.0f * k, y + 109.0f * k, x + 32.0f * k, y + 134.0f * k, 2.0f, 0xd68d40U, 1.0f);
    }
    jetkvm_fd_fill_rrect(fb, x + 20.0f * k, y + 132.0f * k, 24.0f * k, 18.0f * k, 5.0f, 0xf3f1e8U, 1.0f);
    jetkvm_fd_ellipse(fb, x + 32.0f * k, y + 132.0f * k, 12.0f * k, 2.2f * k, 1.0f, 0xffffffU,
                      true, b->weight_tenths > 0U ? 0xbd7131U : 0xc6c4bbU);
}

static void render_metic_portrait(uint16_t *fb, const jetkvm_meticulous_telemetry_t *b,
                                  int ox, int oy, int w, int h)
{
    jetkvm_fd_clear(fb, M_PAPER);
    float k = h >= 210 ? 0.84f : 0.76f;
    float mx = (float)(ox + w) - 98.0f * k;
    float my = (float)(oy + (h >= 210 ? 28 : 16));
    uint32_t accent = (metic_is_ready(b) || metic_is_done(b)) ? M_FOREST :
                      (b->state == JETKVM_METIC_STATE_ERROR || b->state == JETKVM_METIC_STATE_OFFLINE) ? M_RED_PAPER :
                      0x7a5600U;

    jetkvm_fd_text(fb, &ui_font_font_bold20, ox + 1, oy + 18, "Meticulous.", M_INK, 0, -1);
    draw_meticulous_machine(fb, b, mx, my, k);

    int y = oy + (h >= 210 ? 58 : 48);
    jetkvm_fd_dot(fb, (float)(ox + 6), (float)(y - 5), 4.0f, accent);
    char fit[24];
    jetkvm_fd_fit_text(&ui_font_font_book16, metic_status_label(b), 0, (int)mx - ox - 20, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 15, y, fit, M_INK, 0, 0);

    char val[16], unit[8], vfull[32];
    float prog = 0.0f;
    metic_hero_val(b, val, sizeof(val), unit, sizeof(unit), &prog);
    (void)snprintf(vfull, sizeof(vfull), "%s%s", val, unit);
    jetkvm_fd_text(fb, &ui_font_display_bold34, ox, y + 37, vfull, M_INK, 0, -2);
    jetkvm_fd_meter(fb, (float)(ox + 1), (float)(y + 46), mx - (float)ox - 10.0f, 5.0f,
                    (int)(prog * 100.0f), accent, 0xd6d3caU, 12, 1.5f);

    char hint[32];
    metic_hint_str(b, hint, sizeof(hint));
    jetkvm_fd_fit_text(&ui_font_font_book16, hint, 0, (int)mx - ox - 8, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 1, y + 70, fit, accent, 0, -1);

    jetkvm_fd_line(fb, (float)(ox + 1), (float)(oy + h - 38), mx - 8.0f, (float)(oy + h - 38), 1.0f, 0xb8b6b1U, 1.0f);
    jetkvm_fd_fit_text(&ui_font_font_book16, b->profile[0] ? b->profile : "Default", 0, (int)mx - ox - 8, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 1, oy + h - 20, fit, 0x494948U, 0, -1);

    char meta[36];
    if (metic_is_done(b)) {
        (void)snprintf(meta, sizeof(meta), "Ratio 1:%u.%u",
                       (unsigned)(b->ratio_tenths / 10U), (unsigned)(b->ratio_tenths % 10U));
    } else if (metic_is_pulling(b) || b->state == JETKVM_METIC_STATE_FINISHING) {
        (void)snprintf(meta, sizeof(meta), "%u.%u bar  %u.%us",
                       (unsigned)(b->pressure_tenths / 10U), (unsigned)(b->pressure_tenths % 10U),
                       (unsigned)(b->elapsed_tenths / 10U), (unsigned)(b->elapsed_tenths % 10U));
    } else {
        (void)snprintf(meta, sizeof(meta), "%u.%ug -> %ug",
                       (unsigned)(b->dose_tenths / 10U), (unsigned)(b->dose_tenths % 10U),
                       (unsigned)(b->target_yield_tenths / 10U));
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 1, oy + h - 2, meta, M_INK, 0, -1);
}

static void render_metic_dial(uint16_t *fb, const jetkvm_meticulous_telemetry_t *b,
                              int ox, int oy, int w, int h)
{
    jetkvm_fd_clear(fb, M_BLACK);
    float cx = (float)(ox + w / 2);
    float cy = (float)(oy + h / 2);
    float r = (float)(h < w ? h : w) * 0.5f - 3.0f;
    uint32_t c = (metic_is_ready(b) || metic_is_done(b)) ? M_MINT :
                 (b->state == JETKVM_METIC_STATE_ERROR || b->state == JETKVM_METIC_STATE_OFFLINE) ? M_RED : M_GOLD;

    for (int i = 0; i < 60; ++i) {
        float ang = (float)(i * 6) * (float)M_PI / 180.0f;
        float sa = sinf(ang), ca = -cosf(ang);
        float inner = r - (i % 5 == 0 ? 8.5f : 4.0f);
        jetkvm_fd_line(fb, cx + sa * inner, cy + ca * inner, cx + sa * r, cy + ca * r,
                       i % 5 == 0 ? 1.5f : 1.0f, i % 5 == 0 ? 0x939393U : 0x484848U, 1.0f);
    }

    char val[16], unit[8];
    float prog = 0.0f;
    metic_hero_val(b, val, sizeof(val), unit, sizeof(unit), &prog);
    float deg = metic_is_pulling(b) ? (float)(b->elapsed_tenths * 6U) * 0.1f :
                (metic_is_ready(b) || metic_is_done(b)) ? 0.0f : (320.0f * prog - 160.0f);
    float rad_a = deg * (float)M_PI / 180.0f;
    float p0x = cx + sinf(rad_a) * (r - 15.0f), p0y = cy - cosf(rad_a) * (r - 15.0f);
    float p1x = cx + sinf(rad_a) * r, p1y = cy - cosf(rad_a) * r;
    jetkvm_fd_line(fb, p0x, p0y, p1x, p1y, 2.6f, c, 1.0f);
    jetkvm_fd_dot(fb, p0x, p0y, 2.0f, c);

    char fit[24];
    jetkvm_fd_fit_text(&ui_font_font_book16, b->profile[0] ? b->profile : "METICULOUS", 0, 120, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, (int)cx, (int)cy - 46, fit, M_MILK, 1, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, (int)cx, (int)cy - 26,
                   metic_is_pulling(b) ? "Pressure" : (metic_is_before_brew(b) ? "Water" : "Yield"),
                   M_PALE, 1, 0);

    char big[20];
    if (metic_is_pulling(b)) {
        (void)snprintf(big, sizeof(big), "%u.%u",
                       (unsigned)(b->pressure_tenths / 10U), (unsigned)(b->pressure_tenths % 10U));
        (void)snprintf(unit, sizeof(unit), "bar");
    } else {
        (void)snprintf(big, sizeof(big), "%s", val);
    }
    jetkvm_fd_text(fb, &ui_font_display_bold34, (int)cx - 6, (int)cy + 6, big, M_MILK, 1, -2);
    if (unit[0]) {
        jetkvm_fd_text(fb, &ui_font_font_book16, (int)cx + 38, (int)cy - 8, unit, c, 0, 0);
    }

    char st_line[36];
    if (metic_is_pulling(b)) {
        (void)snprintf(st_line, sizeof(st_line), "Brewing %u.%us",
                       (unsigned)(b->elapsed_tenths / 10U), (unsigned)(b->elapsed_tenths % 10U));
    } else {
        (void)snprintf(st_line, sizeof(st_line), "%s", metic_status_label(b));
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, (int)cx, (int)cy + 28, st_line, c, 1, 0);

    char sub[36];
    if (metic_is_pulling(b)) {
        (void)snprintf(sub, sizeof(sub), "%u.%u g",
                       (unsigned)(b->weight_tenths / 10U), (unsigned)(b->weight_tenths % 10U));
    } else {
        metic_hint_str(b, sub, sizeof(sub));
    }
    jetkvm_fd_fit_text(&ui_font_font_book16, sub, 0, 128, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, (int)cx, (int)cy + 48, fit, M_MILK, 1, -1);
}

static void render_metic_cover(uint16_t *fb, const jetkvm_meticulous_telemetry_t *b,
                               int ox, int oy, int w, int h)
{
    jetkvm_fd_clear(fb, M_BLACK);
    uint32_t hot = (metic_is_ready(b) || metic_is_done(b)) ? M_MINT :
                   (b->state == JETKVM_METIC_STATE_ERROR || b->state == JETKVM_METIC_STATE_OFFLINE) ? M_RED : M_GOLD;
    draw_status_pill(fb, ox, oy + 1, w, metic_status_label(b), hot);

    char fit[24];
    jetkvm_fd_fit_text(&ui_font_font_bold20, b->profile[0] ? b->profile : "Lever Classic", 0, w - 8, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_bold20, ox + w / 2, oy + 41, fit, M_MILK, 1, -1);

    int img_sz = h >= 210 ? 104 : 88;
    int ix = ox + (w - img_sz) / 2;
    int iy = oy + 48;
    jetkvm_fd_fill_rrect(fb, (float)(ix - 3), (float)(iy - 3), (float)(img_sz + 6), (float)(img_sz + 6), 4.0f, 0x262528U, 1.0f);
    const jetkvm_metic_cover_asset_t *cov = jetkvm_metic_cover_get(b->cover_id);
    jetkvm_fd_blit_i8_rgb565(fb, ix, iy, img_sz, img_sz,
                             cov->palette_rgb565, cov->indices,
                             JETKVM_METIC_COVER_DIM, JETKVM_METIC_COVER_DIM, false);

    char val[16], unit[8], mid_line[40];
    float prog = 0.0f;
    metic_hero_val(b, val, sizeof(val), unit, sizeof(unit), &prog);
    if (metic_is_before_brew(b)) {
        (void)snprintf(mid_line, sizeof(mid_line), "%s %s / %uC",
                       val, unit, (unsigned)(b->target_temp_tenths / 10U));
    } else {
        (void)snprintf(mid_line, sizeof(mid_line), "%s %s / %ug",
                       val, unit, (unsigned)(b->target_yield_tenths / 10U));
    }
    jetkvm_fd_text(fb, &ui_font_font_book18, ox + w / 2, oy + h - 22, mid_line, M_MILK, 1, -1);

    char hint[32];
    metic_hint_str(b, hint, sizeof(hint));
    jetkvm_fd_fit_text(&ui_font_font_book16, hint, 0, w - 8, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w / 2, oy + h - 3, fit, hot, 1, -1);
}

static void render_metic_graph(uint16_t *fb, const jetkvm_meticulous_telemetry_t *b,
                               int ox, int oy, int w, int h)
{
    jetkvm_fd_clear(fb, M_BLACK);
    uint32_t st_col = (metic_is_ready(b) || metic_is_done(b)) ? M_MINT : M_MILK;
    draw_status_pill(fb, ox, oy + 1, w, metic_status_label(b), st_col);

    char left_s[20], right_s[20];
    if (metic_is_before_brew(b)) {
        (void)snprintf(left_s, sizeof(left_s), "%u.%uC",
                       (unsigned)(b->water_temp_tenths / 10U), (unsigned)(b->water_temp_tenths % 10U));
        (void)snprintf(right_s, sizeof(right_s), "%uC target",
                       (unsigned)(b->target_temp_tenths / 10U));
    } else {
        (void)snprintf(left_s, sizeof(left_s), "%u.%us",
                       (unsigned)(b->elapsed_tenths / 10U), (unsigned)(b->elapsed_tenths % 10U));
        (void)snprintf(right_s, sizeof(right_s), "%u.%u g",
                       (unsigned)(b->weight_tenths / 10U), (unsigned)(b->weight_tenths % 10U));
    }
    jetkvm_fd_text(fb, &ui_font_font_bold20, ox + 2, oy + 46, left_s,
                   metic_is_before_brew(b) ? M_GOLD : M_MILK, 0, -1);
    jetkvm_fd_text(fb, &ui_font_font_book18, ox + w - 2, oy + 46, right_s,
                   metic_is_before_brew(b) ? M_PALE : M_GOLD, 2, -1);

    int gy = oy + 56;
    int gh = h - 56 - 44;
    for (int i = 0; i < 5; ++i) {
        float ly = (float)gy + (float)gh * (float)i / 4.0f;
        jetkvm_fd_dashed_line(fb, (float)(ox + 3), ly, (float)(ox + w - 3), ly, 1.0f, 0x434646U, 3.0f, 4.0f);
    }

    int n = b->hist_count > JETKVM_MAC_HIST_LEN ? JETKVM_MAC_HIST_LEN : (int)b->hist_count;
    if (n > 1 && !metic_is_before_brew(b)) {
        float p_arr[JETKVM_MAC_HIST_LEN], f_arr[JETKVM_MAC_HIST_LEN], w_arr[JETKVM_MAC_HIST_LEN];
        float goal = b->target_yield_tenths > 0U ? (float)b->target_yield_tenths : 360.0f;
        for (int i = 0; i < n; ++i) {
            p_arr[i] = clamp01_m((float)b->hist_pressure[i] / 100.0f);
            f_arr[i] = clamp01_m((float)b->hist_flow[i] / 50.0f);
            w_arr[i] = clamp01_m((float)b->hist_weight_tenths[i] / goal);
        }
        jetkvm_fd_trace(fb, f_arr, n, (float)(ox + 4), (float)gy, (float)(w - 8), (float)gh, 1.0f, M_BLUE, 2.0f, false, false, true);
        jetkvm_fd_trace(fb, p_arr, n, (float)(ox + 4), (float)gy, (float)(w - 8), (float)gh, 1.0f, M_MINT, 2.0f, false, false, true);
        jetkvm_fd_trace(fb, w_arr, n, (float)(ox + 4), (float)gy, (float)(w - 8), (float)gh, 1.0f, M_GOLD, 2.0f, false, false, true);
    } else if (metic_is_before_brew(b) && b->state != JETKVM_METIC_STATE_OFFLINE) {
        float tgt = b->target_temp_tenths > 0U ? (float)b->target_temp_tenths : 930.0f;
        float r = clamp01_m((float)b->water_temp_tenths / tgt);
        float ramp[8];
        for (int i = 0; i < 8; ++i) {
            ramp[i] = 0.25f + (r - 0.25f) * ((float)i / 7.0f);
        }
        jetkvm_fd_trace(fb, ramp, 8, (float)(ox + 4), (float)gy, (float)(w - 8), (float)gh, 1.0f, M_GOLD, 2.2f, true, false, true);
    }

    char c0[16], c1[16], c2[16];
    if (metic_is_before_brew(b)) {
        (void)snprintf(c0, sizeof(c0), "%u.%ug",
                       (unsigned)(b->dose_tenths / 10U), (unsigned)(b->dose_tenths % 10U));
        (void)snprintf(c1, sizeof(c1), "%ug", (unsigned)(b->target_yield_tenths / 10U));
        (void)snprintf(c2, sizeof(c2), "%s", metic_is_ready(b) ? "Dial" : "Heat");
        draw_footer_3col(fb, ox, oy, w, h, "Dose", c0, M_MILK, "Yield", c1, M_MILK, "Start", c2, M_MINT);
    } else {
        (void)snprintf(c0, sizeof(c0), "%u.%u",
                       (unsigned)(b->flow_tenths / 10U), (unsigned)(b->flow_tenths % 10U));
        (void)snprintf(c1, sizeof(c1), "%u.%ub",
                       (unsigned)(b->pressure_tenths / 10U), (unsigned)(b->pressure_tenths % 10U));
        (void)snprintf(c2, sizeof(c2), "%u.%ug",
                       (unsigned)(b->weight_tenths / 10U), (unsigned)(b->weight_tenths % 10U));
        draw_footer_3col(fb, ox, oy, w, h, "Flow", c0, M_BLUE, "Press", c1, M_MINT, "Weight", c2, M_GOLD);
    }
}

static void render_metic_scale(uint16_t *fb, const jetkvm_meticulous_telemetry_t *b,
                               int ox, int oy, int w, int h)
{
    jetkvm_fd_clear(fb, M_BLACK);
    uint32_t c = (b->state == JETKVM_METIC_STATE_ERROR || b->state == JETKVM_METIC_STATE_OFFLINE) ? M_RED :
                 (metic_is_before_brew(b) && !metic_is_ready(b)) ? M_GOLD : M_MINT;
    draw_status_pill(fb, ox, oy + 1, w, metic_status_label(b), c);

    int sx = ox + 6;
    int sy = oy + (h >= 210 ? 44 : 36);
    int lift = metic_is_done(b) ? 12 : 0;
    for (int i = 0; i < 8; ++i) {
        jetkvm_fd_line(fb, (float)sx, (float)(sy + 78 + i * 3), (float)(sx + 88), (float)(sy + 78 + i * 3),
                       1.0f, i % 2 ? 0x416559U : 0x5e9382U, 1.0f);
    }

    float goal = b->target_yield_tenths > 0U ? (float)b->target_yield_tenths : 360.0f;
    float pct = clamp01_m((float)b->weight_tenths / goal);
    float top_y = (float)(sy + 26 - lift);
    float bot_y = (float)(sy + 72 - lift);
    jetkvm_fd_fill_rrect(fb, (float)(sx + 16), top_y, 56.0f, bot_y - top_y, 6.0f, M_BLACK, 1.0f);
    jetkvm_fd_stroke_rrect(fb, (float)(sx + 16), top_y, 56.0f, bot_y - top_y, 6.0f, 2.0f, M_MINT, 1.0f);
    if (pct > 0.01f) {
        float fill_h = (bot_y - top_y - 8.0f) * pct;
        jetkvm_fd_fill_rrect(fb, (float)(sx + 20), bot_y - 4.0f - fill_h, 48.0f, fill_h, 3.0f, 0x90502cU, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx + 20), bot_y - 4.0f - fill_h, 48.0f, 4.0f, 2.0f, M_GOLD, 1.0f);
    }
    if (metic_is_pulling(b) && b->weight_tenths > 0U) {
        jetkvm_fd_line(fb, (float)(sx + 44), (float)sy, (float)(sx + 44), top_y + 4.0f, 2.2f, M_GOLD, 1.0f);
    }

    int rx = ox + (w * 3) / 4 - 4;
    jetkvm_fd_text(fb, &ui_font_font_book16, rx, sy + 24,
                   metic_is_before_brew(b) ? "Water" : "In cup", M_PALE, 1, 0);
    char val[16], unit[8], full[32];
    float prog = 0.0f;
    metic_hero_val(b, val, sizeof(val), unit, sizeof(unit), &prog);
    (void)snprintf(full, sizeof(full), "%s%s", val, unit);
    jetkvm_fd_text(fb, &ui_font_font_bold30, rx, sy + 56, full, M_MILK, 1, -1);
    char hint[32], fit[24];
    metic_hint_str(b, hint, sizeof(hint));
    jetkvm_fd_fit_text(&ui_font_font_book16, hint, 0, 108, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, rx, sy + 78, fit, c, 1, -1);

    char c0[16], c1[16], c2[16];
    if (b->state == JETKVM_METIC_STATE_OFFLINE) {
        draw_footer_3col(fb, ox, oy, w, h, "Dose", "--", M_PALE, "Yield", "--", M_PALE, "Target", "--", M_PALE);
    } else if (metic_is_before_brew(b)) {
        (void)snprintf(c0, sizeof(c0), "%u.%ug",
                       (unsigned)(b->dose_tenths / 10U), (unsigned)(b->dose_tenths % 10U));
        (void)snprintf(c1, sizeof(c1), "%ug", (unsigned)(b->target_yield_tenths / 10U));
        (void)snprintf(c2, sizeof(c2), "%uC", (unsigned)(b->target_temp_tenths / 10U));
        draw_footer_3col(fb, ox, oy, w, h, "Dose", c0, M_MILK, "Yield", c1, M_GOLD, "Target", c2, M_MINT);
    } else {
        (void)snprintf(c0, sizeof(c0), "%u.%us", (unsigned)(b->elapsed_tenths / 10U), (unsigned)(b->elapsed_tenths % 10U));
        (void)snprintf(c1, sizeof(c1), "%u.%ub", (unsigned)(b->pressure_tenths / 10U), (unsigned)(b->pressure_tenths % 10U));
        (void)snprintf(c2, sizeof(c2), "%u.%u", (unsigned)(b->flow_tenths / 10U), (unsigned)(b->flow_tenths % 10U));
        draw_footer_3col(fb, ox, oy, w, h, "Time", c0, M_MILK, "Press", c1, M_MINT, "Flow", c2, M_BLUE);
    }
}

static void render_metic_glance(uint16_t *fb, const jetkvm_meticulous_telemetry_t *b,
                                int ox, int oy, int w, int h)
{
    jetkvm_fd_clear(fb, M_MILK);
    int band = h - 98;
    const jetkvm_metic_cover_asset_t *cov = jetkvm_metic_cover_get(b->cover_id);
    jetkvm_fd_blit_i8_rgb565(fb, ox, oy + 2, w - 64, band,
                             cov->palette_rgb565, cov->indices,
                             JETKVM_METIC_COVER_DIM, JETKVM_METIC_COVER_DIM, false);
    jetkvm_fd_fill_rrect(fb, (float)(ox + 6), (float)(oy + 8), 104.0f, 22.0f, 3.0f, M_BLACK, 1.0f);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 12, oy + 24, "Meticulous.", M_MILK, 0, 0);

    jetkvm_fd_fill_rrect(fb, (float)(ox + w - 64), (float)(oy + 2), 64.0f, (float)band, 0.0f, 0xe7e4daU, 1.0f);
    draw_meticulous_machine(fb, b, (float)(ox + w - 60), (float)(oy + 4), (float)band / 176.0f);

    char fit[24];
    jetkvm_fd_fit_text(&ui_font_font_bold30, metic_status_label(b), -1, w - 2, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_bold30, ox, oy + h - 54, fit, M_INK, 0, -1);

    char val[16], unit[8], full[32], hint[32];
    float prog = 0.0f;
    metic_hero_val(b, val, sizeof(val), unit, sizeof(unit), &prog);
    (void)snprintf(full, sizeof(full), "%s%s", val, unit);
    jetkvm_fd_text(fb, &ui_font_font_bold20, ox, oy + h - 25, full, M_INK, 0, -1);
    metic_hint_str(b, hint, sizeof(hint));
    jetkvm_fd_fit_text(&ui_font_font_book16, hint, 0, w - 90, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 1, oy + h - 25, fit, M_INK, 2, -1);

    jetkvm_fd_meter(fb, (float)(ox + 1), (float)(oy + h - 12), (float)(w - 2), 7.0f,
                    (int)(prog * 100.0f), M_INK, 0xc8c8c4U, 20, 2.0f);
}

void jetkvm_screen_meticulous_render(uint16_t *fb_rgb565,
                                     const jetkvm_screen_mac_telemetry_t *t,
                                     bool show_port_bar)
{
    if (fb_rgb565 == NULL || t == NULL) {
        return;
    }
    int ox = 12;
    int oy = show_port_bar ? 40 : 12;
    int w = 216;
    int h = show_port_bar ? 192 : 216;

    jetkvm_meticulous_telemetry_t b = t->meticulous;
    if (t->missing) {
        b.state = JETKVM_METIC_STATE_OFFLINE;
    }

    switch (t->layout) {
    case JETKVM_METIC_FACE_DIAL:
        render_metic_dial(fb_rgb565, &b, ox, oy, w, h);
        break;
    case JETKVM_METIC_FACE_COVER:
        render_metic_cover(fb_rgb565, &b, ox, oy, w, h);
        break;
    case JETKVM_METIC_FACE_GRAPH:
        render_metic_graph(fb_rgb565, &b, ox, oy, w, h);
        break;
    case JETKVM_METIC_FACE_SCALE:
        render_metic_scale(fb_rgb565, &b, ox, oy, w, h);
        break;
    case JETKVM_METIC_FACE_GLANCE:
        render_metic_glance(fb_rgb565, &b, ox, oy, w, h);
        break;
    case JETKVM_METIC_FACE_MACHINE:
    default:
        render_metic_portrait(fb_rgb565, &b, ox, oy, w, h);
        break;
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
    draw_footer_3col(fb_rgb565, ox, oy, w, h,
                     "Ping", pstr, n->latency_tenths > 600U ? gold : white,
                     "Loss", lstr, n->loss_hundredths > 100U ? red : teal,
                     "Wi-Fi", cstr, sky);
}
