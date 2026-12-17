#include "jetkvm_screen_mac_faces.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef JETKVM_MAC_FACES_HOST_TEST
#include "mac_faces_host_lvgl.h"
#else
#include "lvgl.h"
#include "ui/fonts.h"
#endif

LV_FONT_DECLARE(ui_font_font_bold20);
LV_FONT_DECLARE(ui_font_display_bold34);
LV_FONT_DECLARE(ui_font_display_bold46);

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define W 240
#define H 240

#define COL_WHITE 0xf6f9fcU
#define COL_MUTE  0xa1b1bfU
#define COL_INK   0x11151cU

uint8_t jetkvm_mac_face_from_name(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return JETKVM_MAC_FACE_NONE;
    }
    if (strcmp(name, "pulse") == 0 || strcmp(name, "mac_pulse") == 0) {
        return JETKVM_MAC_FACE_PULSE;
    }
    if (strcmp(name, "twin_dials") == 0 || strcmp(name, "mac_twin_dials") == 0) {
        return JETKVM_MAC_FACE_TWIN_DIALS;
    }
    if (strcmp(name, "channels") == 0 || strcmp(name, "mac_channels") == 0) {
        return JETKVM_MAC_FACE_CHANNELS;
    }
    if (strcmp(name, "traffic") == 0 || strcmp(name, "mac_traffic") == 0) {
        return JETKVM_MAC_FACE_TRAFFIC;
    }
    if (strcmp(name, "agent_watch") == 0 || strcmp(name, "mac_agent_watch") == 0) {
        return JETKVM_MAC_FACE_AGENT_WATCH;
    }
    if (strcmp(name, "mosaic") == 0 || strcmp(name, "mac_mosaic") == 0) {
        return JETKVM_MAC_FACE_MOSAIC;
    }
    return JETKVM_MAC_FACE_NONE;
}

const char *jetkvm_mac_face_name(uint8_t layout)
{
    switch (layout) {
    case JETKVM_MAC_FACE_PULSE: return "pulse";
    case JETKVM_MAC_FACE_TWIN_DIALS: return "twin_dials";
    case JETKVM_MAC_FACE_CHANNELS: return "channels";
    case JETKVM_MAC_FACE_TRAFFIC: return "traffic";
    case JETKVM_MAC_FACE_AGENT_WATCH: return "agent_watch";
    case JETKVM_MAC_FACE_MOSAIC: return "mosaic";
    default: return "none";
    }
}

static inline uint16_t pack_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)((((uint16_t)r & 0xF8U) << 8) |
                      (((uint16_t)g & 0xFCU) << 3) |
                      ((uint16_t)b >> 3));
}

static inline uint16_t hex_rgb565(uint32_t hex)
{
    return pack_rgb565((uint8_t)((hex >> 16) & 0xFFU),
                       (uint8_t)((hex >> 8) & 0xFFU),
                       (uint8_t)(hex & 0xFFU));
}

static inline void blend_px(uint16_t *fb, int x, int y, uint32_t hex, uint8_t alpha)
{
    if (x < 0 || x >= W || y < 0 || y >= H || alpha == 0U) {
        return;
    }
    uint8_t sr = (uint8_t)((hex >> 16) & 0xFFU);
    uint8_t sg = (uint8_t)((hex >> 8) & 0xFFU);
    uint8_t sb = (uint8_t)(hex & 0xFFU);
    if (alpha >= 254U) {
        fb[y * W + x] = pack_rgb565(sr, sg, sb);
        return;
    }
    uint16_t dst = fb[y * W + x];
    uint8_t dr = (uint8_t)(((dst >> 11) & 0x1FU) * 255U / 31U);
    uint8_t dg = (uint8_t)(((dst >> 5) & 0x3FU) * 255U / 63U);
    uint8_t db = (uint8_t)((dst & 0x1FU) * 255U / 31U);
    uint32_t a = alpha;
    uint32_t inv = 255U - a;
    uint8_t rr = (uint8_t)((sr * a + dr * inv + 127U) / 255U);
    uint8_t rg = (uint8_t)((sg * a + dg * inv + 127U) / 255U);
    uint8_t rb = (uint8_t)((sb * a + db * inv + 127U) / 255U);
    fb[y * W + x] = pack_rgb565(rr, rg, rb);
}

static void clear_fb(uint16_t *fb, uint32_t hex)
{
    uint16_t c = hex_rgb565(hex);
    for (int i = 0; i < W * H; ++i) {
        fb[i] = c;
    }
}

static float clampf_v(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void fill_rrect(uint16_t *fb, float x, float y, float w, float h,
                       float r, uint32_t hex, float opa)
{
    if (w <= 0.0f || h <= 0.0f || opa <= 0.0f) {
        return;
    }
    float rx = clampf_v(r, 0.0f, fminf(w, h) * 0.5f);
    int x0 = (int)floorf(x) - 1;
    int y0 = (int)floorf(y) - 1;
    int x1 = (int)ceilf(x + w) + 1;
    int y1 = (int)ceilf(y + h) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= W) x1 = W - 1;
    if (y1 >= H) y1 = H - 1;
    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float bx = w * 0.5f - rx;
    float by = h * 0.5f - rx;
    for (int py = y0; py <= y1; ++py) {
        float dy = fabsf(((float)py + 0.5f) - cy) - by;
        for (int px = x0; px <= x1; ++px) {
            float dx = fabsf(((float)px + 0.5f) - cx) - bx;
            float ox = dx > 0.0f ? dx : 0.0f;
            float oy = dy > 0.0f ? dy : 0.0f;
            float inside = fminf(fmaxf(dx, dy), 0.0f);
            float dist = sqrtf(ox * ox + oy * oy) + inside - rx;
            float cov = clampf_v(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                blend_px(fb, px, py, hex, (uint8_t)(cov * opa * 255.0f + 0.5f));
            }
        }
    }
}

static void draw_line_aa(uint16_t *fb, float x0, float y0, float x1, float y1,
                         float width, uint32_t hex, float opa)
{
    float half = width * 0.5f;
    float minx = fminf(x0, x1) - half - 1.5f;
    float maxx = fmaxf(x0, x1) + half + 1.5f;
    float miny = fminf(y0, y1) - half - 1.5f;
    float maxy = fmaxf(y0, y1) + half + 1.5f;
    int ix0 = (int)floorf(minx);
    int ix1 = (int)ceilf(maxx);
    int iy0 = (int)floorf(miny);
    int iy1 = (int)ceilf(maxy);
    if (ix0 < 0) ix0 = 0;
    if (iy0 < 0) iy0 = 0;
    if (ix1 >= W) ix1 = W - 1;
    if (iy1 >= H) iy1 = H - 1;
    float vx = x1 - x0;
    float vy = y1 - y0;
    float len2 = vx * vx + vy * vy;
    for (int py = iy0; py <= iy1; ++py) {
        float fy = (float)py + 0.5f - y0;
        for (int px = ix0; px <= ix1; ++px) {
            float fx = (float)px + 0.5f - x0;
            float t = len2 > 1e-6f ? clampf_v((fx * vx + fy * vy) / len2, 0.0f, 1.0f) : 0.0f;
            float dx = fx - t * vx;
            float dy = fy - t * vy;
            float dist = sqrtf(dx * dx + dy * dy) - half;
            float cov = clampf_v(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                blend_px(fb, px, py, hex, (uint8_t)(cov * opa * 255.0f + 0.5f));
            }
        }
    }
}

static void draw_dot_aa(uint16_t *fb, float cx, float cy, float r, uint32_t hex)
{
    int x0 = (int)floorf(cx - r - 1.5f);
    int y0 = (int)floorf(cy - r - 1.5f);
    int x1 = (int)ceilf(cx + r + 1.5f);
    int y1 = (int)ceilf(cy + r + 1.5f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= W) x1 = W - 1;
    if (y1 >= H) y1 = H - 1;
    for (int py = y0; py <= y1; ++py) {
        float dy = (float)py + 0.5f - cy;
        for (int px = x0; px <= x1; ++px) {
            float dx = (float)px + 0.5f - cx;
            float dist = sqrtf(dx * dx + dy * dy) - r;
            float cov = clampf_v(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                blend_px(fb, px, py, hex, (uint8_t)(cov * 255.0f + 0.5f));
            }
        }
    }
}

static void draw_arc_aa(uint16_t *fb, float cx, float cy, float radius, float stroke_w,
                        float start_deg, float sweep_deg, uint32_t hex)
{
    if (sweep_deg <= 0.0f) {
        return;
    }
    if (sweep_deg > 360.0f) {
        sweep_deg = 360.0f;
    }
    float half = stroke_w * 0.5f;
    float outer = radius + half + 1.5f;
    int x0 = (int)floorf(cx - outer);
    int y0 = (int)floorf(cy - outer);
    int x1 = (int)ceilf(cx + outer);
    int y1 = (int)ceilf(cy + outer);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= W) x1 = W - 1;
    if (y1 >= H) y1 = H - 1;
    float a0 = start_deg * (float)M_PI / 180.0f;
    float a1 = (start_deg + sweep_deg) * (float)M_PI / 180.0f;
    float sx0 = cx + radius * cosf(a0);
    float sy0 = cy + radius * sinf(a0);
    float sx1 = cx + radius * cosf(a1);
    float sy1 = cy + radius * sinf(a1);
    for (int py = y0; py <= y1; ++py) {
        float dy = (float)py + 0.5f - cy;
        for (int px = x0; px <= x1; ++px) {
            float dx = (float)px + 0.5f - cx;
            float r = sqrtf(dx * dx + dy * dy);
            float ang = atan2f(dy, dx) * 180.0f / (float)M_PI;
            float rel = fmodf(ang - start_deg, 360.0f);
            if (rel < 0.0f) rel += 360.0f;
            float dist;
            if (rel <= sweep_deg) {
                dist = fabsf(r - radius) - half;
            } else {
                float d0 = hypotf((float)px + 0.5f - sx0, (float)py + 0.5f - sy0) - half;
                float d1 = hypotf((float)px + 0.5f - sx1, (float)py + 0.5f - sy1) - half;
                dist = fminf(d0, d1);
            }
            float cov = clampf_v(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                blend_px(fb, px, py, hex, (uint8_t)(cov * 255.0f + 0.5f));
            }
        }
    }
}

static uint32_t font_lookup_glyph(const lv_font_fmt_txt_dsc_t *dsc, uint32_t cp)
{
    for (uint32_t i = 0; i < dsc->cmap_num; ++i) {
        const lv_font_fmt_txt_cmap_t *cm = &dsc->cmaps[i];
        if (cp < cm->range_start || cp >= cm->range_start + cm->range_length) {
            continue;
        }
        uint32_t rel = cp - cm->range_start;
        if (cm->type == LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY) {
            return cm->glyph_id_start + rel;
        }
        if (cm->type == LV_FONT_FMT_TXT_CMAP_SPARSE_TINY && cm->unicode_list != NULL) {
            for (uint32_t k = 0; k < cm->list_length; ++k) {
                if (cm->unicode_list[k] == rel) {
                    return cm->glyph_id_start + k;
                }
            }
        }
    }
    return 0U;
}

static int measure_lv_text(const lv_font_t *font, const char *s, int letter_space)
{
    if (font == NULL || font->dsc == NULL || s == NULL) {
        return 0;
    }
    const lv_font_fmt_txt_dsc_t *dsc = (const lv_font_fmt_txt_dsc_t *)font->dsc;
    int total = 0;
    size_t len = strlen(s);
    for (size_t i = 0; i < len; ++i) {
        uint32_t cp = (unsigned char)s[i];
        uint32_t gid = font_lookup_glyph(dsc, cp);
        if (gid == 0U) {
            continue;
        }
        total += (int)((dsc->glyph_dsc[gid].adv_w + 8U) >> 4);
        if (i + 1U < len) {
            total += letter_space;
        }
    }
    return total;
}

static void draw_text_lv(uint16_t *fb, const lv_font_t *font, int x, int y_base,
                         const char *s, uint32_t hex, int align, int letter_space)
{
    if (font == NULL || font->dsc == NULL || s == NULL || s[0] == '\0') {
        return;
    }
    const lv_font_fmt_txt_dsc_t *dsc = (const lv_font_fmt_txt_dsc_t *)font->dsc;
    int width = measure_lv_text(font, s, letter_space);
    int cur_x = x;
    if (align == 1) {
        cur_x = x - width / 2;
    } else if (align == 2) {
        cur_x = x - width;
    }
    for (size_t i = 0; s[i] != '\0'; ++i) {
        uint32_t cp = (unsigned char)s[i];
        uint32_t gid = font_lookup_glyph(dsc, cp);
        if (gid == 0U) {
            continue;
        }
        const lv_font_fmt_txt_glyph_dsc_t *gd = &dsc->glyph_dsc[gid];
        const uint8_t *bm = dsc->glyph_bitmap + gd->bitmap_index;
        int gx = cur_x + gd->ofs_x;
        int gy = y_base - gd->ofs_y - gd->box_h;
        uint32_t bit_idx = 0U;
        for (int row = 0; row < (int)gd->box_h; ++row) {
            for (int col = 0; col < (int)gd->box_w; ++col) {
                uint8_t byte = bm[bit_idx >> 1];
                uint8_t nib = (bit_idx & 1U) == 0U ? (byte >> 4) : (byte & 0x0FU);
                if (nib > 0U) {
                    blend_px(fb, gx + col, gy + row, hex, (uint8_t)(nib * 17U));
                }
                ++bit_idx;
            }
        }
        cur_x += (int)((gd->adv_w + 8U) >> 4) + letter_space;
    }
}

typedef enum {
    ICON_CPU = 0,
    ICON_RAM = 1,
    ICON_NET = 2,
    ICON_DOWN = 3,
    ICON_UP = 4,
    ICON_MCP = 5,
    ICON_OFFLINE = 6,
} icon_kind_t;

static void draw_icon(uint16_t *fb, icon_kind_t kind, float x, float y,
                      float size, uint32_t hex, float stroke)
{
    float s = size / 24.0f;
    float sw = stroke * s;
    if (sw < 1.2f) sw = 1.2f;
#define L(ax, ay, bx, by) draw_line_aa(fb, x + (ax) * s, y + (ay) * s, x + (bx) * s, y + (by) * s, sw, hex, 1.0f)
    switch (kind) {
    case ICON_CPU:
        L(6, 4, 18, 4); L(18, 4, 18, 20); L(18, 20, 6, 20); L(6, 20, 6, 4);
        L(9, 9, 15, 9); L(15, 9, 15, 15); L(15, 15, 9, 15); L(9, 15, 9, 9);
        L(8, 1, 8, 4); L(16, 1, 16, 4); L(8, 20, 8, 23); L(16, 20, 16, 23);
        L(1, 8, 4, 8); L(1, 16, 4, 16); L(20, 8, 23, 8); L(20, 16, 23, 16);
        break;
    case ICON_RAM:
        L(2, 5, 22, 5); L(22, 5, 22, 17); L(22, 17, 2, 17); L(2, 17, 2, 5);
        L(5, 17, 5, 20); L(9, 17, 9, 20); L(15, 17, 15, 20); L(19, 17, 19, 20);
        L(7, 9, 7, 13); L(12, 9, 12, 13); L(17, 9, 17, 13);
        break;
    case ICON_NET:
        L(7, 3, 7, 20); L(2, 15, 7, 20); L(12, 15, 7, 20);
        L(17, 21, 17, 4); L(12, 9, 17, 4); L(22, 9, 17, 4);
        break;
    case ICON_DOWN:
        L(12, 2, 12, 21); L(4, 13, 12, 21); L(20, 13, 12, 21);
        break;
    case ICON_UP:
        L(12, 22, 12, 3); L(4, 11, 12, 3); L(20, 11, 12, 3);
        break;
    case ICON_MCP:
        L(5, 6, 19, 6); L(19, 6, 21, 10); L(21, 10, 21, 16); L(21, 16, 19, 20);
        L(19, 20, 5, 20); L(5, 20, 3, 16); L(3, 16, 3, 10); L(3, 10, 5, 6);
        L(12, 6, 12, 2); L(12, 2, 14, 2);
        L(9, 12, 9, 14); L(15, 12, 15, 14);
        L(1, 12, 1, 15); L(23, 12, 23, 15);
        break;
    case ICON_OFFLINE:
        L(3, 3, 21, 21);
        draw_arc_aa(fb, x + 12.0f * s, y + 18.0f * s, 12.0f * s, sw, -140.0f, 100.0f, hex);
        draw_arc_aa(fb, x + 12.0f * s, y + 18.0f * s, 7.0f * s, sw, -135.0f, 90.0f, hex);
        draw_dot_aa(fb, x + 12.0f * s, y + 20.0f * s, 1.5f * s, hex);
        break;
    }
#undef L
}

static void draw_meter(uint16_t *fb, float x, float y, float w, float h,
                       int val_pct, uint32_t color, uint32_t track,
                       int count, float gap)
{
    float step = (w + gap) / (float)count;
    float seg_w = step - gap;
    for (int i = 0; i < count; ++i) {
        float left = x + step * (float)i;
        fill_rrect(fb, left, y, seg_w, h, 1.0f, track, 1.0f);
        float frac = clampf_v((float)val_pct * (float)count / 100.0f - (float)i, 0.0f, 1.0f);
        if (frac > 0.0f) {
            fill_rrect(fb, left, y, seg_w * frac, h, 1.0f, color, 1.0f);
        }
    }
}

static void draw_bars(uint16_t *fb, const float *vals, int count,
                      float x, float y, float w, float h, uint32_t color,
                      float max_v, float gap, bool flip, float r)
{
    if (count <= 0 || max_v <= 0.0f) {
        return;
    }
    float step = (w + gap) / (float)count;
    float bw = step - gap;
    for (int i = 0; i < count; ++i) {
        float bh = roundf(clampf_v(vals[i] / max_v, 0.0f, 1.0f) * h);
        if (bh >= 1.0f) {
            fill_rrect(fb, x + (float)i * step, flip ? y : (y + h - bh), bw, bh, r, color, 1.0f);
        }
    }
}

static void draw_trace(uint16_t *fb, const float *vals, int count,
                       float x, float y, float w, float h, float max_v,
                       uint32_t color, float sw, bool area, bool steps, bool end_dot)
{
    if (count < 2 || max_v <= 0.0f) {
        return;
    }
    float px_arr[JETKVM_MAC_HIST_LEN];
    float py_arr[JETKVM_MAC_HIST_LEN];
    int n = count > (int)JETKVM_MAC_HIST_LEN ? (int)JETKVM_MAC_HIST_LEN : count;
    for (int i = 0; i < n; ++i) {
        px_arr[i] = x + w * (float)i / (float)(n - 1);
        py_arr[i] = y + h - clampf_v(vals[i] / max_v, 0.0f, 1.0f) * h;
    }
    if (area) {
        int ix0 = (int)floorf(x);
        int ix1 = (int)ceilf(x + w);
        int bot = (int)floorf(y + h);
        if (ix0 < 0) ix0 = 0;
        if (ix1 >= W) ix1 = W - 1;
        if (bot >= H) bot = H - 1;
        for (int col = ix0; col <= ix1; ++col) {
            float t = clampf_v(((float)col - x) / fmaxf(1.0f, w) * (float)(n - 1), 0.0f, (float)(n - 1));
            int idx = (int)floorf(t);
            int next = idx + 1 < n ? idx + 1 : idx;
            float frac = t - (float)idx;
            float top_f = steps ? py_arr[idx] : (py_arr[idx] + (py_arr[next] - py_arr[idx]) * frac);
            int top = (int)ceilf(top_f);
            if (top < 0) top = 0;
            for (int row = top; row <= bot; ++row) {
                blend_px(fb, col, row, color, 43U);
            }
        }
    }
    for (int i = 1; i < n; ++i) {
        if (steps) {
            draw_line_aa(fb, px_arr[i - 1], py_arr[i - 1], px_arr[i], py_arr[i - 1], sw, color, 1.0f);
            draw_line_aa(fb, px_arr[i], py_arr[i - 1], px_arr[i], py_arr[i], sw, color, 1.0f);
        } else {
            draw_line_aa(fb, px_arr[i - 1], py_arr[i - 1], px_arr[i], py_arr[i], sw, color, 1.0f);
        }
    }
    if (end_dot) {
        draw_dot_aa(fb, x + w, py_arr[n - 1], sw + 1.2f, color);
    }
}

static void fmt_agents(char *buf, size_t cap, uint8_t n)
{
    (void)snprintf(buf, cap, "%u %s", (unsigned)n, n == 1U ? "agent" : "agents");
}

static void fmt_tenths(char *buf, size_t cap, uint16_t tenths)
{
    (void)snprintf(buf, cap, "%u.%u", (unsigned)(tenths / 10U), (unsigned)(tenths % 10U));
}

static void render_missing(uint16_t *fb, uint32_t bg, uint32_t accent, uint32_t fg)
{
    clear_fb(fb, bg);
    draw_icon(fb, ICON_OFFLINE, 102.0f, 14.0f, 36.0f, accent, 2.2f);
    draw_text_lv(fb, &ui_font_font_bold30, 120, 77, "No Mac data", fg, 1, -1);
    draw_text_lv(fb, &ui_font_font_book16, 120, 101, "Reconnect the Mac mini", fg, 1, 0);
    const icon_kind_t icons[4] = { ICON_CPU, ICON_RAM, ICON_NET, ICON_MCP };
    const char *labels[4] = { "CPU", "RAM", "NET", "MCP" };
    for (int i = 0; i < 4; ++i) {
        int x = 13 + (i % 2) * 111;
        int y = 133 + (i / 2) * 49;
        draw_icon(fb, icons[i], (float)x, (float)y, 20.0f, accent, 2.2f);
        draw_text_lv(fb, &ui_font_font_book16, x + 26, y + 16, labels[i], fg, 0, 0);
        draw_text_lv(fb, &ui_font_font_book20, x + 95, y + 16, "-", fg, 2, 0);
    }
}

static void prepare_series(const jetkvm_screen_mac_telemetry_t *t,
                           float *cpu, float *ram, float *down, float *up,
                           float *net, float *agents, float *calls,
                           float *bound_out, float *net_bound_out, float *agent_bound_out)
{
    int n = t->hist_count;
    float max_dir = 0.1f;
    float max_net = 0.1f;
    float max_ag = 4.0f;
    for (int i = 0; i < (int)JETKVM_MAC_HIST_LEN; ++i) {
        int src = i - ((int)JETKVM_MAC_HIST_LEN - n);
        if (n <= 0) {
            cpu[i] = (float)t->cpu;
            ram[i] = (float)t->ram;
            down[i] = (float)t->down_tenths * 0.1f;
            up[i] = (float)t->up_tenths * 0.1f;
            agents[i] = (float)t->agents;
            calls[i] = 0.0f;
        } else {
            int idx = src < 0 ? 0 : (src >= n ? n - 1 : src);
            cpu[i] = (float)t->hist_cpu[idx];
            ram[i] = (float)t->hist_ram[idx];
            down[i] = (float)t->hist_down_tenths[idx] * 0.1f;
            up[i] = (float)t->hist_up_tenths[idx] * 0.1f;
            agents[i] = (float)t->hist_agents[idx];
            calls[i] = (float)t->hist_calls[idx];
        }
        net[i] = down[i] + up[i];
        if (down[i] > max_dir) max_dir = down[i];
        if (up[i] > max_dir) max_dir = up[i];
        if (net[i] > max_net) max_net = net[i];
        if (agents[i] > max_ag) max_ag = agents[i];
    }
    *bound_out = fmaxf(5.0f, ceilf(max_dir / 5.0f) * 5.0f);
    *net_bound_out = fmaxf(5.0f, ceilf(max_net / 5.0f) * 5.0f);
    *agent_bound_out = max_ag;
}

static void render_pulse(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                         const float *h_cpu, const float *h_agents, float ag_bound)
{
    const uint32_t bg = 0x090e15U, lime = 0xc4ff53U, sky = 0x63dbffU;
    const uint32_t violet = 0xc9a2ffU, peach = 0xffab78U, rule = 0x29323cU;
    if (t->missing) {
        render_missing(fb, bg, lime, COL_WHITE);
        return;
    }
    clear_fb(fb, bg);
    char buf[24];
    draw_icon(fb, ICON_CPU, 12.0f, 14.0f, 21.0f, lime, 2.2f);
    draw_text_lv(fb, &ui_font_font_bold20, 40, 31, "CPU", lime, 0, 0);
    draw_text_lv(fb, &ui_font_font_book16, 40, 50, "60 s", COL_MUTE, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->cpu);
    draw_text_lv(fb, &ui_font_display_bold46, 228, 51, buf, COL_WHITE, 2, -2);
    for (int i = 0; i < 3; ++i) {
        draw_line_aa(fb, 13.0f, 63.0f + i * 22.0f, 227.0f, 63.0f + i * 22.0f, 1.0f, rule, 1.0f);
    }
    for (int i = 0; i < 7; ++i) {
        float gx = 13.0f + (float)i * 35.6f;
        draw_line_aa(fb, gx, 63.0f, gx, 107.0f, 1.0f, 0x1a2528U, 1.0f);
    }
    draw_trace(fb, h_cpu, 60, 13.0f, 60.0f, 212.0f, 48.0f, 100.0f, lime, 2.4f, true, false, true);

    draw_icon(fb, ICON_RAM, 12.0f, 119.0f, 21.0f, peach, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 40, 136, "RAM", COL_WHITE, 0, 0);
    draw_meter(fb, 85.0f, 123.0f, 78.0f, 13.0f, t->ram, peach, 0x392c29U, 14, 2.0f);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->ram);
    draw_text_lv(fb, &ui_font_font_bold20, 228, 138, buf, COL_WHITE, 2, -1);

    draw_line_aa(fb, 13.0f, 148.5f, 227.0f, 148.5f, 1.0f, rule, 1.0f);

    draw_icon(fb, ICON_DOWN, 11.0f, 160.0f, 20.0f, sky, 2.8f);
    fmt_tenths(buf, sizeof(buf), t->down_tenths);
    draw_text_lv(fb, &ui_font_font_bold20, 35, 177, buf, sky, 0, -1);
    draw_icon(fb, ICON_UP, 100.0f, 160.0f, 20.0f, sky, 2.8f);
    fmt_tenths(buf, sizeof(buf), t->up_tenths);
    draw_text_lv(fb, &ui_font_font_bold20, 124, 177, buf, sky, 0, -1);
    draw_text_lv(fb, &ui_font_font_book16, 228, 176, "MB/s", COL_MUTE, 2, 0);

    draw_line_aa(fb, 13.0f, 189.5f, 227.0f, 189.5f, 1.0f, rule, 1.0f);

    draw_icon(fb, ICON_MCP, 11.0f, 201.0f, 23.0f, violet, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 40, 219, "MCP", COL_WHITE, 0, 0);
    draw_trace(fb, h_agents, 60, 84.0f, 201.0f, 44.0f, 17.0f, ag_bound, violet, 1.6f, true, true, false);
    fmt_agents(buf, sizeof(buf), t->agents);
    draw_text_lv(fb, &ui_font_font_book18, 228, 219, buf, violet, 2, 0);
}

static void draw_dial(uint16_t *fb, float cx, icon_kind_t ic, const char *lbl, int val, uint32_t col)
{
    const float start = -225.0f;
    const float cy = 61.0f;
    const float r = 44.0f;
    draw_arc_aa(fb, cx, cy, r, 10.0f, start, 270.0f, 0x2d364eU);
    if (val > 0) {
        draw_arc_aa(fb, cx, cy, r, 10.0f, start, 270.0f * clampf_v((float)val / 100.0f, 0.0f, 1.0f), col);
    }
    for (int i = 0; i < 11; ++i) {
        float ang = (start + (float)i * 27.0f) * (float)M_PI / 180.0f;
        float ca = cosf(ang), sa = sinf(ang);
        draw_line_aa(fb, cx + 33.0f * ca, cy + 33.0f * sa, cx + 36.0f * ca, cy + 36.0f * sa,
                     1.5f, i * 10 <= val ? col : 0x64718aU, 1.0f);
    }
    draw_icon(fb, ic, cx - 10.0f, 34.0f, 20.0f, col, 2.2f);
    char buf[16];
    (void)snprintf(buf, sizeof(buf), "%d%%", val);
    draw_text_lv(fb, val == 100 ? &ui_font_font_bold20 : &ui_font_font_bold30,
                 (int)cx, 79, buf, COL_WHITE, 1, -1);
    draw_text_lv(fb, &ui_font_font_book16, (int)cx, 108, lbl, col, 1, 0);
}

static void render_twin_dials(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                              const float *h_down, const float *h_up, float bound)
{
    const uint32_t bg = 0x101525U, mint = 0x50efd1U, rose = 0xff839bU;
    const uint32_t blue = 0x6bbaffU, gold = 0xffcc65U;
    if (t->missing) {
        render_missing(fb, bg, mint, COL_WHITE);
        return;
    }
    clear_fb(fb, bg);
    draw_dial(fb, 63.0f, ICON_CPU, "CPU", t->cpu, mint);
    draw_dial(fb, 177.0f, ICON_RAM, "RAM", t->ram, rose);
    draw_trace(fb, h_down, 60, 14.0f, 121.0f, 212.0f, 29.0f, bound, blue, 2.1f, true, false, false);
    draw_trace(fb, h_up, 60, 14.0f, 121.0f, 212.0f, 29.0f, bound, gold, 2.1f, false, false, false);
    char buf[24];
    draw_icon(fb, ICON_DOWN, 11.0f, 158.0f, 19.0f, blue, 2.8f);
    fmt_tenths(buf, sizeof(buf), t->down_tenths);
    draw_text_lv(fb, &ui_font_font_bold20, 35, 174, buf, blue, 0, -1);
    draw_icon(fb, ICON_UP, 99.0f, 158.0f, 19.0f, gold, 2.8f);
    fmt_tenths(buf, sizeof(buf), t->up_tenths);
    draw_text_lv(fb, &ui_font_font_bold20, 122, 174, buf, gold, 0, -1);
    draw_text_lv(fb, &ui_font_font_book16, 228, 173, "MB/s", COL_MUTE, 2, 0);
    draw_line_aa(fb, 12.0f, 187.5f, 228.0f, 187.5f, 1.0f, 0x34405aU, 1.0f);
    draw_icon(fb, ICON_MCP, 12.0f, 200.0f, 24.0f, mint, 2.2f);
    draw_text_lv(fb, &ui_font_font_bold20, 43, 219, "MCP", COL_WHITE, 0, 0);
    fmt_agents(buf, sizeof(buf), t->agents);
    draw_text_lv(fb, &ui_font_font_bold20, 228, 219, buf, COL_WHITE, 2, -1);
}

static void render_channels(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                            const float *h_cpu, const float *h_ram,
                            const float *h_net, const float *h_agents,
                            float net_bound, float ag_bound)
{
    const uint32_t bg = 0x172d83U;
    if (t->missing) {
        render_missing(fb, bg, 0xa6f6ffU, COL_WHITE);
        return;
    }
    clear_fb(fb, bg);
    const icon_kind_t icons[4] = { ICON_CPU, ICON_RAM, ICON_NET, ICON_MCP };
    const char *labels[4] = { "CPU", "RAM", "NET TOTAL", "MCP" };
    const uint32_t cols[4] = { 0x82f5ffU, 0xffe492U, 0x93ffbcU, 0xffbaf0U };
    const float *series[4] = { h_cpu, h_ram, h_net, h_agents };
    const float maxes[4] = { 100.0f, 100.0f, net_bound, ag_bound };
    char vals[4][24];
    (void)snprintf(vals[0], sizeof(vals[0]), "%u%%", (unsigned)t->cpu);
    (void)snprintf(vals[1], sizeof(vals[1]), "%u%%", (unsigned)t->ram);
    uint16_t net_t = (uint16_t)(t->down_tenths + t->up_tenths);
    (void)snprintf(vals[2], sizeof(vals[2]), "%u.%u MB/s", (unsigned)(net_t / 10U), (unsigned)(net_t % 10U));
    fmt_agents(vals[3], sizeof(vals[3]), t->agents);
    for (int i = 0; i < 4; ++i) {
        int y = 60 * i;
        if (i > 0) {
            draw_line_aa(fb, 12.0f, (float)y + 0.5f, 228.0f, (float)y + 0.5f, 1.0f, 0x4054a1U, 1.0f);
        }
        draw_icon(fb, icons[i], 12.0f, (float)(y + 9), 18.0f, cols[i], 2.2f);
        draw_text_lv(fb, &ui_font_font_book16, i == 2 ? 33 : 36, y + 24, labels[i], cols[i], 0, i == 2 ? -1 : 0);
        const lv_font_t *vf = i < 2 ? &ui_font_font_bold30 : (i == 2 ? &ui_font_font_book16 : &ui_font_font_bold20);
        draw_text_lv(fb, vf, 12, y + 50, vals[i], COL_WHITE, 0, -1);
        draw_line_aa(fb, 111.0f, (float)y + 46.5f, 226.0f, (float)y + 46.5f, 1.0f, 0x5165aeU, 1.0f);
        draw_trace(fb, series[i], 60, 112.0f, (float)(y + 11), 113.0f, 35.0f, maxes[i], cols[i], 2.1f, true, i == 3, true);
    }
}

static void render_traffic(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                           const float *h_down, const float *h_up, float bound)
{
    const uint32_t bg = 0x081b1dU, ice = 0x68fbe0U, yellow = 0xffdc65U, pale = 0xaac4c5U;
    if (t->missing) {
        render_missing(fb, bg, ice, COL_WHITE);
        return;
    }
    clear_fb(fb, bg);
    char buf[24];
    draw_icon(fb, ICON_DOWN, 10.0f, 13.0f, 20.0f, ice, 2.8f);
    fmt_tenths(buf, sizeof(buf), t->down_tenths);
    draw_text_lv(fb, &ui_font_font_bold30, 35, 31, buf, ice, 0, -1);
    draw_text_lv(fb, &ui_font_font_book16, 120, 29, "MB/s", pale, 1, 0);
    draw_icon(fb, ICON_UP, 145.0f, 13.0f, 20.0f, yellow, 2.8f);
    fmt_tenths(buf, sizeof(buf), t->up_tenths);
    draw_text_lv(fb, &ui_font_font_bold30, 229, 31, buf, yellow, 2, -1);

    float b_down[30], b_up[30];
    for (int i = 0; i < 30; ++i) {
        b_down[i] = (h_down[i * 2] + h_down[i * 2 + 1]) * 0.5f;
        b_up[i] = (h_up[i * 2] + h_up[i * 2 + 1]) * 0.5f;
    }
    draw_bars(fb, b_down, 30, 12.0f, 41.0f, 216.0f, 45.0f, ice, bound, 2.0f, false, 1.5f);
    draw_line_aa(fb, 12.0f, 89.0f, 228.0f, 89.0f, 1.0f, 0x658888U, 1.0f);
    draw_bars(fb, b_up, 30, 12.0f, 92.0f, 216.0f, 45.0f, yellow, bound, 2.0f, true, 1.5f);

    draw_icon(fb, ICON_CPU, 12.0f, 148.0f, 18.0f, 0xa7c8ffU, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 33, 163, "CPU", COL_WHITE, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->cpu);
    draw_text_lv(fb, &ui_font_font_bold20, 113, 164, buf, COL_WHITE, 2, -1);
    fill_rrect(fb, 12.0f, 173.0f, 100.0f, 8.0f, 2.0f, 0x294448U, 1.0f);
    fill_rrect(fb, 12.0f, 173.0f, (float)t->cpu, 8.0f, 2.0f, 0xa7c8ffU, 1.0f);

    draw_icon(fb, ICON_RAM, 128.0f, 148.0f, 18.0f, 0xeba4ffU, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 149, 163, "RAM", COL_WHITE, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->ram);
    draw_text_lv(fb, &ui_font_font_bold20, 229, 164, buf, COL_WHITE, 2, -1);
    fill_rrect(fb, 128.0f, 173.0f, 100.0f, 8.0f, 2.0f, 0x294448U, 1.0f);
    fill_rrect(fb, 128.0f, 173.0f, (float)t->ram, 8.0f, 2.0f, 0xeba4ffU, 1.0f);

    draw_line_aa(fb, 12.0f, 193.5f, 228.0f, 193.5f, 1.0f, 0x2c494eU, 1.0f);
    draw_icon(fb, ICON_MCP, 12.0f, 201.0f, 23.0f, ice, 2.2f);
    draw_text_lv(fb, &ui_font_font_bold20, 41, 219, "MCP", COL_WHITE, 0, 0);
    fmt_agents(buf, sizeof(buf), t->agents);
    draw_text_lv(fb, &ui_font_font_bold20, 227, 219, buf, COL_WHITE, 2, 0);
}

static void render_agent_watch(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                               const float *h_calls)
{
    const uint32_t bg = 0x1a1029U, purple = 0xcea4ffU, hot = 0xff90caU;
    const uint32_t aqua = 0x6de8f5U, butter = 0xffe08dU;
    if (t->missing) {
        render_missing(fb, bg, purple, COL_WHITE);
        return;
    }
    clear_fb(fb, bg);
    bool blink = (t->tick % 9U) == 6U || t->agents == 0U;
    fill_rrect(fb, 40.0f, 16.0f, 4.0f, 10.0f, 0.0f, purple, 1.0f);
    fill_rrect(fb, 37.0f, 12.0f, 10.0f, 8.0f, 2.0f, hot, 1.0f);
    fill_rrect(fb, 13.0f, 35.0f, 58.0f, 15.0f, 3.0f, purple, 1.0f);
    fill_rrect(fb, 18.0f, 23.0f, 48.0f, 35.0f, 8.0f, purple, 1.0f);
    fill_rrect(fb, 23.0f, 29.0f, 38.0f, 23.0f, 5.0f, bg, 1.0f);
    fill_rrect(fb, 30.0f, blink ? 40.0f : 35.0f, 7.0f, blink ? 3.0f : 11.0f, 2.0f, aqua, 1.0f);
    fill_rrect(fb, 47.0f, blink ? 40.0f : 35.0f, 7.0f, blink ? 3.0f : 11.0f, 2.0f, aqua, 1.0f);
    fill_rrect(fb, 28.0f, 58.0f, 7.0f, 4.0f, 0.0f, purple, 1.0f);
    fill_rrect(fb, 49.0f, 58.0f, 7.0f, 4.0f, 0.0f, purple, 1.0f);

    char buf[24];
    draw_text_lv(fb, &ui_font_font_bold20, 85, 28, "MCP", purple, 0, 0);
    draw_text_lv(fb, &ui_font_font_book16, 228, 28, "60 s", 0xc5b2d6U, 2, 0);
    fmt_agents(buf, sizeof(buf), t->agents);
    draw_text_lv(fb, &ui_font_font_bold30, 83, 61, buf, COL_WHITE, 0, -1);
    (void)snprintf(buf, sizeof(buf), "%u calls", (unsigned)t->calls);
    draw_text_lv(fb, &ui_font_font_bold20, 13, 97, buf, hot, 0, -1);

    float b_calls[20];
    float max_c = 1.0f;
    for (int i = 0; i < 20; ++i) {
        b_calls[i] = h_calls[i * 3] + h_calls[i * 3 + 1] + h_calls[i * 3 + 2];
        if (b_calls[i] > max_c) max_c = b_calls[i];
    }
    draw_bars(fb, b_calls, 20, 115.0f, 73.0f, 112.0f, 24.0f, hot, max_c, 2.0f, false, 1.0f);

    fill_rrect(fb, 13.0f, 111.0f, 214.0f, 1.0f, 0.0f, 0x493454U, 1.0f);

    draw_icon(fb, ICON_CPU, 12.0f, 124.0f, 21.0f, butter, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 41, 141, "CPU", COL_WHITE, 0, 0);
    draw_meter(fb, 87.0f, 127.0f, 75.0f, 15.0f, t->cpu, butter, 0x423157U, 14, 2.0f);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->cpu);
    draw_text_lv(fb, &ui_font_font_bold20, 228, 143, buf, COL_WHITE, 2, -1);

    draw_icon(fb, ICON_RAM, 12.0f, 162.0f, 21.0f, purple, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 41, 179, "RAM", COL_WHITE, 0, 0);
    draw_meter(fb, 87.0f, 165.0f, 75.0f, 15.0f, t->ram, purple, 0x423157U, 14, 2.0f);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->ram);
    draw_text_lv(fb, &ui_font_font_bold20, 228, 181, buf, COL_WHITE, 2, -1);

    draw_icon(fb, ICON_DOWN, 12.0f, 201.0f, 20.0f, aqua, 2.8f);
    fmt_tenths(buf, sizeof(buf), t->down_tenths);
    draw_text_lv(fb, &ui_font_font_bold20, 37, 218, buf, aqua, 0, -1);
    draw_icon(fb, ICON_UP, 101.0f, 201.0f, 20.0f, aqua, 2.8f);
    fmt_tenths(buf, sizeof(buf), t->up_tenths);
    draw_text_lv(fb, &ui_font_font_bold20, 124, 218, buf, aqua, 0, -1);
    draw_text_lv(fb, &ui_font_font_book16, 228, 217, "MB/s", 0xd6c3e3U, 2, 0);
}

static void render_mosaic(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                          const float *h_cpu, const float *h_net, const float *h_agents,
                          float net_bound, float ag_bound)
{
    const uint32_t cols[4] = { 0xe2ff75U, 0xc8bcffU, 0x88e6ffU, 0xffb38aU };
    if (t->missing) {
        render_missing(fb, cols[0], COL_INK, COL_INK);
        return;
    }
    clear_fb(fb, COL_INK);
    char buf[24];

    fill_rrect(fb, 0.0f, 0.0f, 119.0f, 119.0f, 0.0f, cols[0], 1.0f);
    draw_icon(fb, ICON_CPU, 11.0f, 10.0f, 19.0f, COL_INK, 2.4f);
    draw_text_lv(fb, &ui_font_font_bold20, 34, 26, "CPU", COL_INK, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->cpu);
    draw_text_lv(fb, &ui_font_display_bold34, 10, 64, buf, COL_INK, 0, -2);
    float b_cpu[20];
    for (int i = 0; i < 20; ++i) {
        b_cpu[i] = (h_cpu[i * 3] + h_cpu[i * 3 + 1] + h_cpu[i * 3 + 2]) / 3.0f;
    }
    draw_bars(fb, b_cpu, 20, 12.0f, 73.0f, 95.0f, 34.0f, COL_INK, 100.0f, 1.5f, false, 1.0f);

    fill_rrect(fb, 121.0f, 0.0f, 119.0f, 119.0f, 0.0f, cols[1], 1.0f);
    draw_icon(fb, ICON_RAM, 132.0f, 10.0f, 19.0f, COL_INK, 2.4f);
    draw_text_lv(fb, &ui_font_font_bold20, 155, 26, "RAM", COL_INK, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->ram);
    draw_text_lv(fb, &ui_font_display_bold34, 131, 64, buf, COL_INK, 0, -2);
    int filled = (int)roundf((float)t->ram * 0.5f);
    for (int i = 0; i < 50; ++i) {
        float rx = 133.0f + (float)(i % 10) * 9.7f;
        float ry = 75.0f + (float)(i / 10) * 6.8f;
        fill_rrect(fb, rx, ry, 7.4f, 4.8f, 0.8f, COL_INK, i < filled ? 1.0f : 0.2f);
    }

    fill_rrect(fb, 0.0f, 121.0f, 119.0f, 119.0f, 0.0f, cols[2], 1.0f);
    draw_icon(fb, ICON_NET, 11.0f, 131.0f, 19.0f, COL_INK, 2.4f);
    draw_text_lv(fb, &ui_font_font_book16, 32, 146, "NET TOTAL", COL_INK, 0, -1);
    uint16_t net_t = (uint16_t)(t->down_tenths + t->up_tenths);
    fmt_tenths(buf, sizeof(buf), net_t);
    draw_text_lv(fb, strlen(buf) >= 5U ? &ui_font_font_bold30 : &ui_font_display_bold34,
                 10, 180, buf, COL_INK, 0, -2);
    draw_text_lv(fb, &ui_font_font_book16, 12, 197, "MB/s", COL_INK, 0, 0);
    draw_trace(fb, h_net, 60, 12.0f, 203.0f, 95.0f, 25.0f, net_bound, COL_INK, 2.2f, true, false, false);

    fill_rrect(fb, 121.0f, 121.0f, 119.0f, 119.0f, 0.0f, cols[3], 1.0f);
    draw_icon(fb, ICON_MCP, 132.0f, 131.0f, 19.0f, COL_INK, 2.4f);
    draw_text_lv(fb, &ui_font_font_bold20, 155, 147, "MCP", COL_INK, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%u", (unsigned)t->agents);
    draw_text_lv(fb, &ui_font_display_bold34, 131, 180, buf, COL_INK, 0, -2);
    draw_text_lv(fb, &ui_font_font_book16, 133, 197, t->agents == 1U ? "agent" : "agents", COL_INK, 0, 0);
    draw_trace(fb, h_agents, 60, 133.0f, 203.0f, 95.0f, 25.0f, ag_bound, COL_INK, 2.4f, true, true, false);
}

void jetkvm_screen_mac_face_render(uint16_t *fb_rgb565,
                                   const jetkvm_screen_mac_telemetry_t *t)
{
    if (fb_rgb565 == NULL || t == NULL) {
        return;
    }
    float h_cpu[JETKVM_MAC_HIST_LEN];
    float h_ram[JETKVM_MAC_HIST_LEN];
    float h_down[JETKVM_MAC_HIST_LEN];
    float h_up[JETKVM_MAC_HIST_LEN];
    float h_net[JETKVM_MAC_HIST_LEN];
    float h_agents[JETKVM_MAC_HIST_LEN];
    float h_calls[JETKVM_MAC_HIST_LEN];
    float bound = 5.0f, net_bound = 5.0f, ag_bound = 4.0f;
    prepare_series(t, h_cpu, h_ram, h_down, h_up, h_net, h_agents, h_calls,
                   &bound, &net_bound, &ag_bound);

    switch (t->layout) {
    case JETKVM_MAC_FACE_TWIN_DIALS:
        render_twin_dials(fb_rgb565, t, h_down, h_up, bound);
        break;
    case JETKVM_MAC_FACE_CHANNELS:
        render_channels(fb_rgb565, t, h_cpu, h_ram, h_net, h_agents, net_bound, ag_bound);
        break;
    case JETKVM_MAC_FACE_TRAFFIC:
        render_traffic(fb_rgb565, t, h_down, h_up, bound);
        break;
    case JETKVM_MAC_FACE_AGENT_WATCH:
        render_agent_watch(fb_rgb565, t, h_calls);
        break;
    case JETKVM_MAC_FACE_MOSAIC:
        render_mosaic(fb_rgb565, t, h_cpu, h_net, h_agents, net_bound, ag_bound);
        break;
    case JETKVM_MAC_FACE_PULSE:
    default:
        render_pulse(fb_rgb565, t, h_cpu, h_agents, ag_bound);
        break;
    }
}
