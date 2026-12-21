#include "jetkvm_screen_mac_faces.h"
#include "jetkvm_screen_face_draw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define W 240
#define H 240
#define BAR_H ((int)JETKVM_PORT_BAR_HEIGHT)

static int s_clip_x0 = 0;
static int s_clip_y0 = 0;
static int s_clip_x1 = W;
static int s_clip_y1 = H;
static int s_fb_stride = W;
static bool s_trace_peak_mode = false;

static inline uint16_t *fb_px_ptr(uint16_t *fb, int x, int y)
{
    return &fb[(y - s_clip_y0) * s_fb_stride + (x - s_clip_x0)];
}

#define COL_WHITE 0xf6f9fcU
#define COL_MUTE  0xa1b1bfU
#define COL_INK   0x11151cU
#define COL_BAR_BG   0x1b2330U
#define COL_BAR_RULE 0x3d4a57U
#define COL_BAR_LBL  0xf6f8ffU
#define COL_BAR_OK   0x64f5baU
#define COL_BAR_NO   0xff9374U
#define COL_BAR_UNK  0xa6b2c6U
#define COL_BAR_BUSY 0x7cd8ffU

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
    if (strcmp(name, "bambu_build_plate") == 0) {
        return JETKVM_BAMBU_FACE_BUILD_PLATE;
    }
    if (strcmp(name, "bambu_time_dial") == 0) {
        return JETKVM_BAMBU_FACE_TIME_DIAL;
    }
    if (strcmp(name, "bambu_thermals") == 0) {
        return JETKVM_BAMBU_FACE_THERMALS;
    }
    if (strcmp(name, "bambu_spool_rack") == 0) {
        return JETKVM_BAMBU_FACE_SPOOL_RACK;
    }
    if (strcmp(name, "bambu_layer_stack") == 0) {
        return JETKVM_BAMBU_FACE_LAYER_STACK;
    }
    if (strcmp(name, "bambu_job_ticket") == 0) {
        return JETKVM_BAMBU_FACE_JOB_TICKET;
    }
    if (strcmp(name, "unraid_array_bay") == 0) {
        return JETKVM_UNRAID_FACE_ARRAY_BAY;
    }
    if (strcmp(name, "unraid_container_wall") == 0) {
        return JETKVM_UNRAID_FACE_CONTAINER_WALL;
    }
    if (strcmp(name, "unraid_airwaves") == 0) {
        return JETKVM_UNRAID_FACE_AIRWAVES;
    }
    if (strcmp(name, "unraid_load_rings") == 0) {
        return JETKVM_UNRAID_FACE_LOAD_RINGS;
    }
    if (strcmp(name, "unraid_topology") == 0) {
        return JETKVM_UNRAID_FACE_TOPOLOGY;
    }
    if (strcmp(name, "unraid_strip_chart") == 0) {
        return JETKVM_UNRAID_FACE_STRIP_CHART;
    }
    if (strcmp(name, "home_net_overview") == 0 || strcmp(name, "home_net") == 0) {
        return JETKVM_NET_FACE_OVERVIEW;
    }
    if (strcmp(name, "home_net_bands") == 0 || strcmp(name, "wifi_bands") == 0) {
        return JETKVM_NET_FACE_BANDS;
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
    case JETKVM_BAMBU_FACE_BUILD_PLATE: return "bambu_build_plate";
    case JETKVM_BAMBU_FACE_TIME_DIAL: return "bambu_time_dial";
    case JETKVM_BAMBU_FACE_THERMALS: return "bambu_thermals";
    case JETKVM_BAMBU_FACE_SPOOL_RACK: return "bambu_spool_rack";
    case JETKVM_BAMBU_FACE_LAYER_STACK: return "bambu_layer_stack";
    case JETKVM_BAMBU_FACE_JOB_TICKET: return "bambu_job_ticket";
    case JETKVM_UNRAID_FACE_ARRAY_BAY: return "unraid_array_bay";
    case JETKVM_UNRAID_FACE_CONTAINER_WALL: return "unraid_container_wall";
    case JETKVM_UNRAID_FACE_AIRWAVES: return "unraid_airwaves";
    case JETKVM_UNRAID_FACE_LOAD_RINGS: return "unraid_load_rings";
    case JETKVM_UNRAID_FACE_TOPOLOGY: return "unraid_topology";
    case JETKVM_UNRAID_FACE_STRIP_CHART: return "unraid_strip_chart";
    case JETKVM_NET_FACE_OVERVIEW: return "home_net_overview";
    case JETKVM_NET_FACE_BANDS: return "home_net_bands";
    default: return "none";
    }
}

void jetkvm_face_family_bounds(uint8_t layout, uint8_t *first_out, uint8_t *last_out)
{
    uint8_t first = JETKVM_MAC_FACE_NONE;
    uint8_t last = JETKVM_MAC_FACE_NONE;
    if (jetkvm_is_mac_face(layout)) {
        first = JETKVM_MAC_FACE_PULSE;
        last = JETKVM_MAC_FACE_MOSAIC;
    } else if (jetkvm_is_bambu_face(layout)) {
        first = JETKVM_BAMBU_FACE_BUILD_PLATE;
        last = JETKVM_BAMBU_FACE_JOB_TICKET;
    } else if (jetkvm_is_unraid_face(layout)) {
        first = JETKVM_UNRAID_FACE_ARRAY_BAY;
        last = JETKVM_UNRAID_FACE_STRIP_CHART;
    } else if (jetkvm_is_network_face(layout)) {
        first = JETKVM_NET_FACE_OVERVIEW;
        last = JETKVM_NET_FACE_BANDS;
    }
    if (first_out != NULL) *first_out = first;
    if (last_out != NULL) *last_out = last;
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
    if (x < s_clip_x0 || x >= s_clip_x1 || y < s_clip_y0 || y >= s_clip_y1 || alpha == 0U) {
        return;
    }
    uint8_t sr = (uint8_t)((hex >> 16) & 0xFFU);
    uint8_t sg = (uint8_t)((hex >> 8) & 0xFFU);
    uint8_t sb = (uint8_t)(hex & 0xFFU);
    uint16_t *dst_p = fb_px_ptr(fb, x, y);
    if (alpha >= 254U) {
        *dst_p = pack_rgb565(sr, sg, sb);
        return;
    }
    uint16_t dst = *dst_p;
    uint8_t dr = (uint8_t)(((dst >> 11) & 0x1FU) * 255U / 31U);
    uint8_t dg = (uint8_t)(((dst >> 5) & 0x3FU) * 255U / 63U);
    uint8_t db = (uint8_t)((dst & 0x1FU) * 255U / 31U);
    uint32_t a = alpha;
    uint32_t inv = 255U - a;
    uint8_t rr = (uint8_t)((sr * a + dr * inv + 127U) / 255U);
    uint8_t rg = (uint8_t)((sg * a + dg * inv + 127U) / 255U);
    uint8_t rb = (uint8_t)((sb * a + db * inv + 127U) / 255U);
    *dst_p = pack_rgb565(rr, rg, rb);
}

static void clear_fb(uint16_t *fb, uint32_t hex)
{
    uint16_t c = hex_rgb565(hex);
    int span = s_clip_x1 - s_clip_x0;
    for (int py = s_clip_y0; py < s_clip_y1; ++py) {
        uint16_t *row = fb_px_ptr(fb, s_clip_x0, py);
        for (int i = 0; i < span; ++i) {
            row[i] = c;
        }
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
    if (rx <= 0.05f && opa >= 0.999f) {
        float x_end = x + w;
        float y_end = y + h;
        if (fabsf(x - roundf(x)) < 0.01f && fabsf(y - roundf(y)) < 0.01f &&
            fabsf(x_end - roundf(x_end)) < 0.01f &&
            fabsf(y_end - roundf(y_end)) < 0.01f) {
            int ix0 = (int)roundf(x);
            int iy0 = (int)roundf(y);
            int ix1 = (int)roundf(x_end);
            int iy1 = (int)roundf(y_end);
            if (ix0 < s_clip_x0) ix0 = s_clip_x0;
            if (iy0 < s_clip_y0) iy0 = s_clip_y0;
            if (ix1 > s_clip_x1) ix1 = s_clip_x1;
            if (iy1 > s_clip_y1) iy1 = s_clip_y1;
            uint16_t c565 = hex_rgb565(hex);
            for (int py = iy0; py < iy1; ++py) {
                uint16_t *row = fb_px_ptr(fb, ix0, py);
                for (int px = ix0; px < ix1; ++px) {
                    row[px - ix0] = c565;
                }
            }
            return;
        }
    }
    int x0 = (int)floorf(x) - 1;
    int y0 = (int)floorf(y) - 1;
    int x1 = (int)ceilf(x + w) + 1;
    int y1 = (int)ceilf(y + h) + 1;
    if (x0 < s_clip_x0) x0 = s_clip_x0;
    if (y0 < s_clip_y0) y0 = s_clip_y0;
    if (x1 >= s_clip_x1) x1 = s_clip_x1 - 1;
    if (y1 >= s_clip_y1) y1 = s_clip_y1 - 1;
    if (x0 > x1 || y0 > y1) {
        return;
    }
    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float bx = w * 0.5f - rx;
    float by = h * 0.5f - rx;
    uint8_t full_alpha = (uint8_t)(clampf_v(opa, 0.0f, 1.0f) * 255.0f + 0.5f);
    for (int py = y0; py <= y1; ++py) {
        float dy = fabsf(((float)py + 0.5f) - cy) - by;
        bool y_inner = (dy <= -(rx + 0.5f));
        for (int px = x0; px <= x1; ++px) {
            float dx = fabsf(((float)px + 0.5f) - cx) - bx;
            if (y_inner && dx <= -0.5f) {
                blend_px(fb, px, py, hex, full_alpha);
                continue;
            }
            if (dx <= -(rx + 0.5f) && dy <= -0.5f) {
                blend_px(fb, px, py, hex, full_alpha);
                continue;
            }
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
    float inner_lim = radius - half - 1.5f;
    float inner_lim2 = inner_lim > 0.0f ? inner_lim * inner_lim : 0.0f;
    float outer_lim2 = outer * outer;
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
        float dy2 = dy * dy;
        for (int px = x0; px <= x1; ++px) {
            float dx = (float)px + 0.5f - cx;
            float r2 = dx * dx + dy2;
            if (r2 < inner_lim2 || r2 > outer_lim2) {
                continue;
            }
            float r = sqrtf(r2);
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

static uint32_t next_utf8_cp(const char **ps)
{
    const unsigned char *s = (const unsigned char *)*ps;
    unsigned char c0 = s[0];
    if (c0 < 0x80U) {
        *ps += 1;
        return c0;
    }
    if ((c0 & 0xE0U) == 0xC0U && (s[1] & 0xC0U) == 0x80U) {
        uint32_t cp = ((uint32_t)(c0 & 0x1FU) << 6) | (uint32_t)(s[1] & 0x3FU);
        *ps += 2;
        return cp >= 0x80U ? cp : 0xFFFDU;
    }
    if ((c0 & 0xF0U) == 0xE0U && (s[1] & 0xC0U) == 0x80U &&
        (s[2] & 0xC0U) == 0x80U) {
        uint32_t cp = ((uint32_t)(c0 & 0x0FU) << 12) |
                      ((uint32_t)(s[1] & 0x3FU) << 6) |
                      (uint32_t)(s[2] & 0x3FU);
        *ps += 3;
        return cp >= 0x800U ? cp : 0xFFFDU;
    }
    if ((c0 & 0xF8U) == 0xF0U && (s[1] & 0xC0U) == 0x80U &&
        (s[2] & 0xC0U) == 0x80U && (s[3] & 0xC0U) == 0x80U) {
        uint32_t cp = ((uint32_t)(c0 & 0x07U) << 18) |
                      ((uint32_t)(s[1] & 0x3FU) << 12) |
                      ((uint32_t)(s[2] & 0x3FU) << 6) |
                      (uint32_t)(s[3] & 0x3FU);
        *ps += 4;
        return (cp >= 0x10000U && cp <= 0x10FFFFU) ? cp : 0xFFFDU;
    }
    *ps += 1;
    return 0xFFFDU;
}

static uint32_t resolve_font_glyph(const lv_font_fmt_txt_dsc_t *dsc, uint32_t cp)
{
    uint32_t gid = font_lookup_glyph(dsc, cp);
    if (gid != 0U || cp < 0x20U) {
        return gid;
    }
    if (cp == 0x2013U || cp == 0x2014U || cp == 0x2212U) {
        gid = font_lookup_glyph(dsc, '-');
    } else if (cp == 0x2026U) {
        gid = font_lookup_glyph(dsc, '.');
    }
    if (gid == 0U) {
        gid = font_lookup_glyph(dsc, '?');
    }
    return gid;
}

static int measure_lv_text(const lv_font_t *font, const char *s, int letter_space)
{
    if (font == NULL || font->dsc == NULL || s == NULL) {
        return 0;
    }
    const lv_font_fmt_txt_dsc_t *dsc = (const lv_font_fmt_txt_dsc_t *)font->dsc;
    int total = 0;
    const char *p = s;
    while (*p != '\0') {
        uint32_t cp = next_utf8_cp(&p);
        uint32_t gid = resolve_font_glyph(dsc, cp);
        if (gid == 0U) {
            continue;
        }
        total += (int)((dsc->glyph_dsc[gid].adv_w + 8U) >> 4);
        if (*p != '\0') {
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
    const char *p = s;
    while (*p != '\0') {
        uint32_t cp = next_utf8_cp(&p);
        uint32_t gid = resolve_font_glyph(dsc, cp);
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

static float effective_trace_max(const float *vals, int count, float max_v)
{
    if (!s_trace_peak_mode || vals == NULL || count <= 0) {
        return max_v;
    }
    float peak = 0.0f;
    for (int i = 0; i < count; ++i) {
        if (vals[i] > peak) {
            peak = vals[i];
        }
    }
    float floor_v = max_v < 1.0f ? max_v : 1.0f;
    float zoomed = peak * 1.08f;
    return zoomed > floor_v ? (zoomed < max_v ? zoomed : max_v) : floor_v;
}

static void draw_bars(uint16_t *fb, const float *vals, int count,
                      float x, float y, float w, float h, uint32_t color,
                      float max_v, float gap, bool flip, float r)
{
    max_v = effective_trace_max(vals, count, max_v);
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
    max_v = effective_trace_max(vals, count, max_v);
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

static inline bool mac_telem_has(const jetkvm_screen_mac_telemetry_t *t,
                                 uint16_t bit)
{
    return (t->present_mask & JETKVM_TELEM_PRESENCE_TRACKED) == 0U ||
           (t->present_mask & bit) != 0U;
}

static void fmt_agents(char *buf, size_t cap, uint8_t n)
{
    (void)snprintf(buf, cap, "%u %s", (unsigned)n, n == 1U ? "agent" : "agents");
}

static void fmt_tenths(char *buf, size_t cap, uint32_t tenths)
{
    (void)snprintf(buf, cap, "%u.%u", (unsigned)(tenths / 10U), (unsigned)(tenths % 10U));
}

static void draw_port_glyph(uint16_t *fb, int8_t state, float x, float y, float sz)
{
    float s = sz / 24.0f;
    float sw = 3.0f * s;
    if (sw < 1.8f) sw = 1.8f;
    if (state > 0) {
        draw_line_aa(fb, x + 4.0f * s, y + 12.0f * s, x + 9.0f * s, y + 17.0f * s, sw, COL_BAR_OK, 1.0f);
        draw_line_aa(fb, x + 9.0f * s, y + 17.0f * s, x + 20.0f * s, y + 6.0f * s, sw, COL_BAR_OK, 1.0f);
    } else if (state == 0) {
        draw_line_aa(fb, x + 5.0f * s, y + 5.0f * s, x + 19.0f * s, y + 19.0f * s, sw, COL_BAR_NO, 1.0f);
        draw_line_aa(fb, x + 5.0f * s, y + 19.0f * s, x + 19.0f * s, y + 5.0f * s, sw, COL_BAR_NO, 1.0f);
    } else {
        draw_arc_aa(fb, x + 12.0f * s, y + 8.5f * s, 4.8f * s, sw * 0.9f, -175.0f, 225.0f, COL_BAR_UNK);
        draw_line_aa(fb, x + 12.0f * s, y + 13.3f * s, x + 12.0f * s, y + 16.0f * s, sw * 0.9f, COL_BAR_UNK, 1.0f);
        draw_dot_aa(fb, x + 12.0f * s, y + 19.8f * s, 1.4f * s, COL_BAR_UNK);
    }
}

static void draw_user_glyph(uint16_t *fb, float x, float y, float sz, uint32_t col)
{
    float s = sz / 24.0f;
    float sw = 2.2f * s;
    if (sw < 1.5f) sw = 1.5f;
    draw_arc_aa(fb, x + 12.0f * s, y + 7.5f * s, 4.2f * s, sw, 0.0f, 360.0f, col);
    draw_arc_aa(fb, x + 12.0f * s, y + 21.0f * s, 7.2f * s, sw, -165.0f, 150.0f, col);
    draw_line_aa(fb, x + 4.8f * s, y + 20.5f * s, x + 19.2f * s, y + 20.5f * s, sw, col, 1.0f);
}

static void draw_clock_glyph(uint16_t *fb, float x, float y, float sz, uint32_t col)
{
    float s = sz / 24.0f;
    float sw = 2.1f * s;
    if (sw < 1.5f) sw = 1.5f;
    draw_arc_aa(fb, x + 12.0f * s, y + 12.0f * s, 9.2f * s, sw, 0.0f, 360.0f, col);
    draw_line_aa(fb, x + 12.0f * s, y + 6.5f * s, x + 12.0f * s, y + 12.0f * s, sw, col, 1.0f);
    draw_line_aa(fb, x + 12.0f * s, y + 12.0f * s, x + 15.8f * s, y + 14.4f * s, sw, col, 1.0f);
}

static void draw_wifioff_glyph(uint16_t *fb, float x, float y, float sz, uint32_t col)
{
    float s = sz / 24.0f;
    float sw = 2.2f * s;
    if (sw < 1.5f) sw = 1.5f;
    draw_arc_aa(fb, x + 12.0f * s, y + 18.0f * s, 12.0f * s, sw * 0.9f, -138.0f, 96.0f, col);
    draw_arc_aa(fb, x + 12.0f * s, y + 18.0f * s, 7.2f * s, sw * 0.9f, -135.0f, 90.0f, col);
    draw_dot_aa(fb, x + 12.0f * s, y + 19.5f * s, 1.4f * s, col);
    draw_line_aa(fb, x + 2.5f * s, y + 2.5f * s, x + 21.5f * s, y + 21.5f * s, sw * 1.15f, col, 1.0f);
}

static void draw_pulse_mark(uint16_t *fb, float x, float y, float sz, uint32_t col)
{
    float s = sz / 24.0f;
    float sw = 2.2f * s;
    if (sw < 1.8f) sw = 1.8f;
    draw_line_aa(fb, x + 1.0f * s, y + 12.0f * s, x + 6.0f * s, y + 12.0f * s, sw, col, 1.0f);
    draw_line_aa(fb, x + 6.0f * s, y + 12.0f * s, x + 10.0f * s, y + 4.0f * s, sw, col, 1.0f);
    draw_line_aa(fb, x + 10.0f * s, y + 4.0f * s, x + 14.0f * s, y + 20.0f * s, sw, col, 1.0f);
    draw_line_aa(fb, x + 14.0f * s, y + 20.0f * s, x + 17.0f * s, y + 12.0f * s, sw, col, 1.0f);
    draw_line_aa(fb, x + 17.0f * s, y + 12.0f * s, x + 23.0f * s, y + 12.0f * s, sw, col, 1.0f);
}

static void port_bar_render_in_clip(uint16_t *fb_rgb565, int fb_height,
                                    int8_t hdmi_state, int8_t usb_state,
                                    int16_t sessions, uint8_t link_issue)
{
    if (fb_rgb565 == NULL || fb_height < BAR_H) {
        return;
    }
    int prev_y1 = s_clip_y1;
    if (s_clip_y1 > fb_height) {
        s_clip_y1 = fb_height;
    }
    uint16_t bg = hex_rgb565(COL_BAR_BG);
    uint16_t rule = hex_rgb565(COL_BAR_RULE);
    int y0 = s_clip_y0 > 0 ? s_clip_y0 : 0;
    int y1 = (BAR_H - 1) < s_clip_y1 ? (BAR_H - 1) : s_clip_y1;
    int span = s_clip_x1 - s_clip_x0;
    for (int y = y0; y < y1; ++y) {
        uint16_t *row = fb_px_ptr(fb_rgb565, s_clip_x0, y);
        for (int i = 0; i < span; ++i) {
            row[i] = bg;
        }
    }
    if ((BAR_H - 1) >= s_clip_y0 && (BAR_H - 1) < s_clip_y1) {
        uint16_t *rule_row = fb_px_ptr(fb_rgb565, s_clip_x0, BAR_H - 1);
        for (int i = 0; i < span; ++i) {
            rule_row[i] = rule;
        }
    }

    char sess_buf[12];
    if (sessions < 0) {
        (void)snprintf(sess_buf, sizeof(sess_buf), "?");
    } else if (sessions > 99) {
        (void)snprintf(sess_buf, sizeof(sess_buf), "99");
    } else {
        (void)snprintf(sess_buf, sizeof(sess_buf), "%d", (int)sessions);
    }

    const lv_font_t *lbl_font = &ui_font_font_book18;
    int hdmi_w = measure_lv_text(lbl_font, "HDMI", 0);
    int usb_w = measure_lv_text(lbl_font, "USB", 0);
    int sess_w = measure_lv_text(lbl_font, sess_buf, 0);
    const int badge_sz = 18;
    const int user_sz = 19;
    const int issue_sz = 19;
    const int inner_gap = 4;
    const int grp_gap = link_issue != JETKVM_LINK_ISSUE_NONE ? 8 : 13;
    int total_w = hdmi_w + inner_gap + badge_sz + grp_gap +
                  usb_w + inner_gap + badge_sz + grp_gap +
                  user_sz + 3 + sess_w +
                  (link_issue != JETKVM_LINK_ISSUE_NONE ? (grp_gap + issue_sz) : 0);
    int x = (W - total_w) / 2;
    if (x < 12) {
        x = 12;
    }
    const int text_y = 24;
    const float badge_y = 9.0f;
    const float icon_y = 8.5f;

    draw_text_lv(fb_rgb565, lbl_font, x, text_y, "HDMI", COL_BAR_LBL, 0, 0);
    x += hdmi_w + inner_gap;
    draw_port_glyph(fb_rgb565, hdmi_state, (float)x, badge_y, (float)badge_sz);
    x += badge_sz + grp_gap;

    draw_text_lv(fb_rgb565, lbl_font, x, text_y, "USB", COL_BAR_LBL, 0, 0);
    x += usb_w + inner_gap;
    draw_port_glyph(fb_rgb565, usb_state, (float)x, badge_y, (float)badge_sz);
    x += badge_sz + grp_gap;

    uint32_t sess_col = sessions < 0 ? COL_BAR_UNK : (sessions > 0 ? COL_BAR_BUSY : COL_BAR_LBL);
    draw_user_glyph(fb_rgb565, (float)x, icon_y, (float)user_sz, sess_col);
    x += user_sz + 3;
    draw_text_lv(fb_rgb565, lbl_font, x, text_y, sess_buf, sess_col, 0, 0);
    x += sess_w;

    if (link_issue == JETKVM_LINK_ISSUE_STALE) {
        x += grp_gap;
        draw_clock_glyph(fb_rgb565, (float)x, icon_y, (float)issue_sz, COL_BAR_UNK);
    } else if (link_issue == JETKVM_LINK_ISSUE_OFFLINE) {
        x += grp_gap;
        draw_wifioff_glyph(fb_rgb565, (float)x, icon_y, (float)issue_sz, COL_BAR_UNK);
    }
    s_clip_y1 = prev_y1;
}

void jetkvm_screen_port_bar_render(uint16_t *fb_rgb565, int fb_height,
                                   int8_t hdmi_state, int8_t usb_state,
                                   int16_t sessions, uint8_t link_issue)
{
    if (fb_rgb565 == NULL || fb_height < BAR_H) {
        return;
    }
    s_clip_x0 = 0;
    s_clip_y0 = 0;
    s_clip_x1 = W;
    s_clip_y1 = fb_height;
    s_fb_stride = W;
    port_bar_render_in_clip(fb_rgb565, fb_height, hdmi_state, usb_state,
                            sessions, link_issue);
    s_clip_y1 = H;
}

static void render_missing(uint16_t *fb, uint32_t bg, uint32_t fg, uint8_t link_issue)
{
    clear_fb(fb, bg);
    uint32_t dim = fg == COL_INK ? COL_INK : 0xafc0d0U;
    uint32_t hint_col = fg == COL_INK ? COL_INK : 0xf7c774U;
    draw_pulse_mark(fb, 102.0f, 68.0f, 36.0f, dim);
    draw_text_lv(fb, &ui_font_font_bold20, 120, 134, "Mac data unavailable", fg, 1, -1);
    draw_text_lv(fb, &ui_font_font_book16, 120, 162,
                 link_issue == JETKVM_LINK_ISSUE_STALE ? "Last update stale" : "No current reading",
                 dim, 1, 0);
    draw_text_lv(fb, &ui_font_font_book16, 120, 198, "Check the network", hint_col, 1, 0);
}

static float scale_net_bound(float peak)
{
    if (peak <= 0.8f) {
        return 1.0f;
    }
    if (peak <= 1.8f) {
        return 2.0f;
    }
    return fmaxf(5.0f, ceilf(peak / 5.0f) * 5.0f);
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
    *bound_out = scale_net_bound(max_dir);
    *net_bound_out = scale_net_bound(max_net);
    *agent_bound_out = max_ag;
}

static void render_pulse(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                         const float *h_cpu, const float *h_agents, float ag_bound)
{
    const uint32_t bg = 0x090e15U, lime = 0xc4ff53U, sky = 0x63dbffU;
    const uint32_t violet = 0xc9a2ffU, peach = 0xffab78U, rule = 0x29323cU;
    if (t->missing) {
        render_missing(fb, bg, COL_WHITE, t->link_issue);
        return;
    }
    clear_fb(fb, bg);
    char buf[24];
    bool has_cpu = mac_telem_has(t, JETKVM_TELEM_MAC_CPU);
    bool has_ram = mac_telem_has(t, JETKVM_TELEM_MAC_RAM);
    bool has_net = mac_telem_has(t, JETKVM_TELEM_MAC_NET);
    draw_icon(fb, ICON_CPU, 12.0f, 45.0f, 19.0f, lime, 2.2f);
    draw_text_lv(fb, &ui_font_font_bold20, 37, 62, "CPU", lime, 0, 0);
    draw_text_lv(fb, &ui_font_font_book16, 84, 61, "60 s", COL_MUTE, 0, 0);
    if (has_cpu) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->cpu);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_display_bold34, 228, 66, buf, COL_WHITE, 2, -2);
    for (int i = 0; i < 3; ++i) {
        draw_line_aa(fb, 13.0f, 75.0f + i * 18.0f, 227.0f, 75.0f + i * 18.0f, 1.0f, rule, 1.0f);
    }
    for (int i = 0; i < 7; ++i) {
        float gx = 13.0f + (float)i * 35.6f;
        draw_line_aa(fb, gx, 75.0f, gx, 111.0f, 1.0f, 0x1a2528U, 1.0f);
    }
    if (has_cpu) {
        draw_trace(fb, h_cpu, 60, 13.0f, 73.0f, 212.0f, 39.0f, 100.0f, lime, 2.3f, true, false, true);
    }

    draw_icon(fb, ICON_RAM, 12.0f, 122.0f, 19.0f, peach, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 38, 138, "RAM", COL_WHITE, 0, 0);
    draw_meter(fb, 85.0f, 125.0f, 78.0f, 12.0f, has_ram ? t->ram : 0, peach, 0x392c29U, 14, 2.0f);
    if (has_ram) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->ram);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 228, 140, buf, COL_WHITE, 2, -1);

    draw_line_aa(fb, 13.0f, 151.5f, 227.0f, 151.5f, 1.0f, rule, 1.0f);

    draw_icon(fb, ICON_DOWN, 11.0f, 161.0f, 19.0f, sky, 2.8f);
    if (has_net) {
        fmt_tenths(buf, sizeof(buf), t->down_tenths);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 35, 178, buf, sky, 0, -1);
    draw_icon(fb, ICON_UP, 100.0f, 161.0f, 19.0f, sky, 2.8f);
    if (has_net) {
        fmt_tenths(buf, sizeof(buf), t->up_tenths);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 124, 178, buf, sky, 0, -1);
    draw_text_lv(fb, &ui_font_font_book16, 228, 177, "MB/s", COL_MUTE, 2, 0);

    draw_line_aa(fb, 13.0f, 191.5f, 227.0f, 191.5f, 1.0f, rule, 1.0f);

    draw_icon(fb, ICON_MCP, 11.0f, 202.0f, 21.0f, violet, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 38, 219, "MCP", COL_WHITE, 0, 0);
    draw_line_aa(fb, 84.0f, 218.5f, 128.0f, 218.5f, 1.0f, 0x3d3154U, 1.0f);
    draw_trace(fb, h_agents, 60, 84.0f, 203.0f, 44.0f, 16.0f, ag_bound, violet, 1.6f, true, true, false);
    fmt_agents(buf, sizeof(buf), t->agents);
    draw_text_lv(fb, &ui_font_font_book18, 228, 219, buf, violet, 2, 0);
}

static void draw_dial(uint16_t *fb, float cx, icon_kind_t ic, const char *lbl,
                      int val, bool known, uint32_t col)
{
    const float start = -225.0f;
    const float cy = 85.0f;
    const float r = 37.0f;
    draw_arc_aa(fb, cx, cy, r, 8.5f, start, 270.0f, 0x2d364eU);
    if (known && val > 0) {
        draw_arc_aa(fb, cx, cy, r, 8.5f, start, 270.0f * clampf_v((float)val / 100.0f, 0.0f, 1.0f), col);
    }
    for (int i = 0; i < 11; ++i) {
        float ang = (start + (float)i * 27.0f) * (float)M_PI / 180.0f;
        float ca = cosf(ang), sa = sinf(ang);
        draw_line_aa(fb, cx + 27.5f * ca, cy + 27.5f * sa, cx + 30.5f * ca, cy + 30.5f * sa,
                     1.4f, (known && i * 10 <= val) ? col : 0x64718aU, 1.0f);
    }
    draw_icon(fb, ic, cx - 9.0f, 61.0f, 18.0f, col, 2.2f);
    char buf[16];
    if (known) {
        (void)snprintf(buf, sizeof(buf), "%d%%", val);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, (int)cx, 100, buf, COL_WHITE, 1, -1);
    draw_text_lv(fb, &ui_font_font_book16, (int)cx, 126, lbl, col, 1, 0);
}

static void render_twin_dials(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                              const float *h_down, const float *h_up, float bound)
{
    const uint32_t bg = 0x101525U, mint = 0x50efd1U, rose = 0xff839bU;
    const uint32_t blue = 0x6bbaffU, gold = 0xffcc65U;
    if (t->missing) {
        render_missing(fb, bg, COL_WHITE, t->link_issue);
        return;
    }
    clear_fb(fb, bg);
    bool has_cpu = mac_telem_has(t, JETKVM_TELEM_MAC_CPU);
    bool has_ram = mac_telem_has(t, JETKVM_TELEM_MAC_RAM);
    bool has_net = mac_telem_has(t, JETKVM_TELEM_MAC_NET);
    draw_dial(fb, 63.0f, ICON_CPU, "CPU", t->cpu, has_cpu, mint);
    draw_dial(fb, 177.0f, ICON_RAM, "RAM", t->ram, has_ram, rose);
    if (has_net) {
        draw_trace(fb, h_down, 60, 14.0f, 134.0f, 212.0f, 24.0f, bound, blue, 2.0f, true, false, false);
        draw_trace(fb, h_up, 60, 14.0f, 134.0f, 212.0f, 24.0f, bound, gold, 2.0f, false, false, false);
    }
    char buf[24];
    draw_icon(fb, ICON_DOWN, 11.0f, 165.0f, 18.0f, blue, 2.8f);
    if (has_net) {
        fmt_tenths(buf, sizeof(buf), t->down_tenths);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 35, 181, buf, blue, 0, -1);
    draw_icon(fb, ICON_UP, 99.0f, 165.0f, 18.0f, gold, 2.8f);
    if (has_net) {
        fmt_tenths(buf, sizeof(buf), t->up_tenths);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 122, 181, buf, gold, 0, -1);
    draw_text_lv(fb, &ui_font_font_book16, 228, 180, "MB/s", COL_MUTE, 2, 0);
    draw_line_aa(fb, 12.0f, 193.5f, 228.0f, 193.5f, 1.0f, 0x34405aU, 1.0f);
    draw_icon(fb, ICON_MCP, 12.0f, 203.0f, 21.0f, mint, 2.2f);
    draw_text_lv(fb, &ui_font_font_bold20, 41, 221, "MCP", COL_WHITE, 0, 0);
    fmt_agents(buf, sizeof(buf), t->agents);
    draw_text_lv(fb, &ui_font_font_bold20, 228, 221, buf, COL_WHITE, 2, -1);
}

static void render_channels(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                            const float *h_cpu, const float *h_ram,
                            const float *h_net, const float *h_agents,
                            float net_bound, float ag_bound)
{
    const uint32_t bg = 0x172d83U;
    if (t->missing) {
        render_missing(fb, bg, COL_WHITE, t->link_issue);
        return;
    }
    clear_fb(fb, bg);
    const icon_kind_t icons[4] = { ICON_CPU, ICON_RAM, ICON_NET, ICON_MCP };
    const char *labels[4] = { "CPU", "RAM", "NET TOTAL", "MCP" };
    const uint32_t cols[4] = { 0x82f5ffU, 0xffe492U, 0x93ffbcU, 0xffbaf0U };
    const float *series[4] = { h_cpu, h_ram, h_net, h_agents };
    const float maxes[4] = { 100.0f, 100.0f, net_bound, ag_bound };
    char vals[4][24];
    bool has_cpu = mac_telem_has(t, JETKVM_TELEM_MAC_CPU);
    bool has_ram = mac_telem_has(t, JETKVM_TELEM_MAC_RAM);
    bool has_net = mac_telem_has(t, JETKVM_TELEM_MAC_NET);
    if (has_cpu) {
        (void)snprintf(vals[0], sizeof(vals[0]), "%u%%", (unsigned)t->cpu);
    } else {
        (void)snprintf(vals[0], sizeof(vals[0]), "--");
    }
    if (has_ram) {
        (void)snprintf(vals[1], sizeof(vals[1]), "%u%%", (unsigned)t->ram);
    } else {
        (void)snprintf(vals[1], sizeof(vals[1]), "--");
    }
    if (has_net) {
        uint32_t net_t = (uint32_t)t->down_tenths + (uint32_t)t->up_tenths;
        (void)snprintf(vals[2], sizeof(vals[2]), "%u.%u MB/s",
                       (unsigned)(net_t / 10U), (unsigned)(net_t % 10U));
        if (12 + measure_lv_text(&ui_font_font_book16, vals[2], -1) > 108) {
            (void)snprintf(vals[2], sizeof(vals[2]), "%u MB/s",
                           (unsigned)((net_t + 5U) / 10U));
        }
    } else {
        (void)snprintf(vals[2], sizeof(vals[2]), "--");
    }
    fmt_agents(vals[3], sizeof(vals[3]), t->agents);
    bool has_row[4] = { has_cpu, has_ram, has_net, true };
    for (int i = 0; i < 4; ++i) {
        int y = BAR_H + 50 * i;
        if (i > 0) {
            draw_line_aa(fb, 12.0f, (float)y + 0.5f, 228.0f, (float)y + 0.5f, 1.0f, 0x4054a1U, 1.0f);
        }
        draw_icon(fb, icons[i], 12.0f, (float)(y + 6), 16.0f, cols[i], 2.2f);
        draw_text_lv(fb, &ui_font_font_book16, i == 2 ? 32 : 34, y + 20, labels[i], cols[i], 0, i == 2 ? -1 : 0);
        const lv_font_t *vf = i == 2 ? &ui_font_font_book16 : &ui_font_font_bold20;
        draw_text_lv(fb, vf, 12, y + 40, vals[i], COL_WHITE, 0, -1);
        draw_line_aa(fb, 111.0f, (float)y + 38.5f, 225.0f, (float)y + 38.5f, 1.0f, 0x5165aeU, 1.0f);
        if (has_row[i]) {
            draw_trace(fb, series[i], 60, 112.0f, (float)(y + 7), 113.0f, 30.0f, maxes[i], cols[i], 2.0f, true, i == 3, true);
        }
    }
}

static void render_traffic(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                           const float *h_down, const float *h_up, float bound)
{
    const uint32_t bg = 0x081b1dU, ice = 0x68fbe0U, yellow = 0xffdc65U, pale = 0xaac4c5U;
    if (t->missing) {
        render_missing(fb, bg, COL_WHITE, t->link_issue);
        return;
    }
    clear_fb(fb, bg);
    bool has_cpu = mac_telem_has(t, JETKVM_TELEM_MAC_CPU);
    bool has_ram = mac_telem_has(t, JETKVM_TELEM_MAC_RAM);
    bool has_net = mac_telem_has(t, JETKVM_TELEM_MAC_NET);
    char buf[24];
    draw_icon(fb, ICON_DOWN, 10.0f, 44.0f, 19.0f, ice, 2.8f);
    if (has_net) {
        fmt_tenths(buf, sizeof(buf), t->down_tenths);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 35, 61, buf, ice, 0, -1);
    draw_text_lv(fb, &ui_font_font_book16, 120, 59, "MB/s", pale, 1, 0);
    draw_icon(fb, ICON_UP, 145.0f, 44.0f, 19.0f, yellow, 2.8f);
    if (has_net) {
        fmt_tenths(buf, sizeof(buf), t->up_tenths);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 229, 61, buf, yellow, 2, -1);

    float b_down[30], b_up[30];
    for (int i = 0; i < 30; ++i) {
        b_down[i] = (h_down[i * 2] + h_down[i * 2 + 1]) * 0.5f;
        b_up[i] = (h_up[i * 2] + h_up[i * 2 + 1]) * 0.5f;
    }
    if (has_net) {
        draw_bars(fb, b_down, 30, 12.0f, 69.0f, 216.0f, 36.0f, ice, bound, 2.0f, false, 1.5f);
    }
    draw_line_aa(fb, 12.0f, 107.5f, 228.0f, 107.5f, 1.0f, 0x658888U, 1.0f);
    if (has_net) {
        draw_bars(fb, b_up, 30, 12.0f, 110.0f, 216.0f, 36.0f, yellow, bound, 2.0f, true, 1.5f);
    }

    draw_icon(fb, ICON_CPU, 12.0f, 155.0f, 17.0f, 0xa7c8ffU, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 32, 170, "CPU", COL_WHITE, 0, 0);
    if (has_cpu) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->cpu);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 113, 170, buf, COL_WHITE, 2, -1);
    fill_rrect(fb, 12.0f, 178.0f, 100.0f, 7.0f, 2.0f, 0x294448U, 1.0f);
    if (has_cpu) {
        fill_rrect(fb, 12.0f, 178.0f, (float)t->cpu, 7.0f, 2.0f, 0xa7c8ffU, 1.0f);
    }

    draw_icon(fb, ICON_RAM, 128.0f, 155.0f, 17.0f, 0xeba4ffU, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 148, 170, "RAM", COL_WHITE, 0, 0);
    if (has_ram) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->ram);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 229, 170, buf, COL_WHITE, 2, -1);
    fill_rrect(fb, 128.0f, 178.0f, 100.0f, 7.0f, 2.0f, 0x294448U, 1.0f);
    if (has_ram) {
        fill_rrect(fb, 128.0f, 178.0f, (float)t->ram, 7.0f, 2.0f, 0xeba4ffU, 1.0f);
    }

    draw_line_aa(fb, 12.0f, 194.5f, 228.0f, 194.5f, 1.0f, 0x2c494eU, 1.0f);
    draw_icon(fb, ICON_MCP, 12.0f, 203.0f, 21.0f, ice, 2.2f);
    draw_text_lv(fb, &ui_font_font_bold20, 40, 220, "MCP", COL_WHITE, 0, 0);
    fmt_agents(buf, sizeof(buf), t->agents);
    draw_text_lv(fb, &ui_font_font_bold20, 227, 220, buf, COL_WHITE, 2, 0);
}

static void render_agent_watch(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                               const float *h_calls)
{
    const uint32_t bg = 0x1a1029U, purple = 0xcea4ffU, hot = 0xff90caU;
    const uint32_t aqua = 0x6de8f5U, butter = 0xffe08dU;
    if (t->missing) {
        render_missing(fb, bg, COL_WHITE, t->link_issue);
        return;
    }
    clear_fb(fb, bg);
    bool blink = (t->tick % 9U) == 6U || t->agents == 0U;
    fill_rrect(fb, 36.0f, 46.0f, 4.0f, 8.0f, 0.0f, purple, 1.0f);
    fill_rrect(fb, 34.0f, 43.0f, 8.0f, 6.0f, 2.0f, hot, 1.0f);
    fill_rrect(fb, 13.0f, 63.0f, 50.0f, 13.0f, 3.0f, purple, 1.0f);
    fill_rrect(fb, 17.0f, 53.0f, 42.0f, 30.0f, 7.0f, purple, 1.0f);
    fill_rrect(fb, 22.0f, 58.0f, 32.0f, 20.0f, 4.0f, bg, 1.0f);
    fill_rrect(fb, 28.0f, blink ? 67.0f : 63.0f, 6.0f, blink ? 3.0f : 10.0f, 2.0f, aqua, 1.0f);
    fill_rrect(fb, 42.0f, blink ? 67.0f : 63.0f, 6.0f, blink ? 3.0f : 10.0f, 2.0f, aqua, 1.0f);
    fill_rrect(fb, 26.0f, 83.0f, 6.0f, 3.5f, 0.0f, purple, 1.0f);
    fill_rrect(fb, 44.0f, 83.0f, 6.0f, 3.5f, 0.0f, purple, 1.0f);

    char buf[24];
    draw_text_lv(fb, &ui_font_font_bold20, 76, 57, "MCP", purple, 0, 0);
    draw_text_lv(fb, &ui_font_font_book16, 228, 57, "60 s", 0xc5b2d6U, 2, 0);
    fmt_agents(buf, sizeof(buf), t->agents);
    draw_text_lv(fb, &ui_font_font_bold30, 75, 83, buf, COL_WHITE, 0, -1);
    (void)snprintf(buf, sizeof(buf), "%u calls", (unsigned)t->calls);
    draw_text_lv(fb, &ui_font_font_bold20, 13, 113, buf, hot, 0, -1);

    float b_calls[20];
    float max_c = 1.0f;
    for (int i = 0; i < 20; ++i) {
        b_calls[i] = h_calls[i * 3] + h_calls[i * 3 + 1] + h_calls[i * 3 + 2];
        if (b_calls[i] > max_c) max_c = b_calls[i];
    }
    draw_line_aa(fb, 115.0f, 112.5f, 227.0f, 112.5f, 1.0f, 0x493454U, 1.0f);
    draw_bars(fb, b_calls, 20, 115.0f, 93.0f, 112.0f, 20.0f, hot, max_c, 2.0f, false, 1.0f);

    fill_rrect(fb, 13.0f, 123.0f, 214.0f, 1.0f, 0.0f, 0x493454U, 1.0f);

    bool has_cpu = mac_telem_has(t, JETKVM_TELEM_MAC_CPU);
    bool has_ram = mac_telem_has(t, JETKVM_TELEM_MAC_RAM);
    bool has_net = mac_telem_has(t, JETKVM_TELEM_MAC_NET);
    draw_icon(fb, ICON_CPU, 12.0f, 133.0f, 19.0f, butter, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 39, 149, "CPU", COL_WHITE, 0, 0);
    draw_meter(fb, 87.0f, 136.0f, 75.0f, 13.0f, has_cpu ? t->cpu : 0, butter, 0x423157U, 14, 2.0f);
    if (has_cpu) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->cpu);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 228, 151, buf, COL_WHITE, 2, -1);

    draw_icon(fb, ICON_RAM, 12.0f, 166.0f, 19.0f, purple, 2.2f);
    draw_text_lv(fb, &ui_font_font_book16, 39, 182, "RAM", COL_WHITE, 0, 0);
    draw_meter(fb, 87.0f, 169.0f, 75.0f, 13.0f, has_ram ? t->ram : 0, purple, 0x423157U, 14, 2.0f);
    if (has_ram) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->ram);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 228, 184, buf, COL_WHITE, 2, -1);

    draw_icon(fb, ICON_DOWN, 12.0f, 201.0f, 19.0f, aqua, 2.8f);
    if (has_net) {
        fmt_tenths(buf, sizeof(buf), t->down_tenths);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 37, 218, buf, aqua, 0, -1);
    draw_icon(fb, ICON_UP, 101.0f, 201.0f, 19.0f, aqua, 2.8f);
    if (has_net) {
        fmt_tenths(buf, sizeof(buf), t->up_tenths);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_font_bold20, 124, 218, buf, aqua, 0, -1);
    draw_text_lv(fb, &ui_font_font_book16, 228, 217, "MB/s", 0xd6c3e3U, 2, 0);
}

static void render_mosaic(uint16_t *fb, const jetkvm_screen_mac_telemetry_t *t,
                          const float *h_cpu, const float *h_net, const float *h_agents,
                          float net_bound, float ag_bound)
{
    const uint32_t cols[4] = { 0xd8ff5eU, 0xb9abffU, 0x6ce0ffU, 0xff9e64U };
    if (t->missing) {
        render_missing(fb, cols[0], COL_INK, t->link_issue);
        return;
    }
    clear_fb(fb, COL_INK);
    char buf[24];

    bool has_cpu = mac_telem_has(t, JETKVM_TELEM_MAC_CPU);
    bool has_ram = mac_telem_has(t, JETKVM_TELEM_MAC_RAM);
    bool has_net = mac_telem_has(t, JETKVM_TELEM_MAC_NET);

    fill_rrect(fb, 0.0f, 36.0f, 119.0f, 101.0f, 0.0f, cols[0], 1.0f);
    draw_icon(fb, ICON_CPU, 12.0f, 43.0f, 17.0f, COL_INK, 2.4f);
    draw_text_lv(fb, &ui_font_font_bold20, 33, 58, "CPU", COL_INK, 0, 0);
    if (has_cpu) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->cpu);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_display_bold34, 11, 90, buf, COL_INK, 0, -2);
    if (has_cpu) {
        float b_cpu[20];
        for (int i = 0; i < 20; ++i) {
            b_cpu[i] = (h_cpu[i * 3] + h_cpu[i * 3 + 1] + h_cpu[i * 3 + 2]) / 3.0f;
        }
        draw_bars(fb, b_cpu, 20, 12.0f, 98.0f, 95.0f, 29.0f, COL_INK, 100.0f, 1.5f, false, 1.0f);
    }

    fill_rrect(fb, 121.0f, 36.0f, 119.0f, 101.0f, 0.0f, cols[1], 1.0f);
    draw_icon(fb, ICON_RAM, 131.0f, 43.0f, 17.0f, COL_INK, 2.4f);
    draw_text_lv(fb, &ui_font_font_bold20, 152, 58, "RAM", COL_INK, 0, 0);
    if (has_ram) {
        (void)snprintf(buf, sizeof(buf), "%u%%", (unsigned)t->ram);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    draw_text_lv(fb, &ui_font_display_bold34, 130, 90, buf, COL_INK, 0, -2);
    int filled = has_ram ? (int)roundf((float)t->ram * 0.5f) : 0;
    for (int i = 0; i < 50; ++i) {
        float rx = 131.0f + (float)(i % 10) * 9.5f;
        float ry = 99.0f + (float)(i / 10) * 5.8f;
        fill_rrect(fb, rx, ry, 7.2f, 4.1f, 0.8f, COL_INK, i < filled ? 1.0f : 0.2f);
    }

    fill_rrect(fb, 0.0f, 139.0f, 119.0f, 101.0f, 0.0f, cols[2], 1.0f);
    draw_icon(fb, ICON_NET, 12.0f, 146.0f, 17.0f, COL_INK, 2.4f);
    draw_text_lv(fb, &ui_font_font_book16, 31, 160, "NET TOTAL", COL_INK, 0, -1);
    if (has_net) {
        uint32_t net_t = (uint32_t)t->down_tenths + (uint32_t)t->up_tenths;
        fmt_tenths(buf, sizeof(buf), net_t);
    } else {
        (void)snprintf(buf, sizeof(buf), "--");
    }
    const lv_font_t *net_f = &ui_font_font_bold30;
    int net_ls = -2;
    if (measure_lv_text(net_f, buf, net_ls) > 102) {
        net_f = &ui_font_font_bold20;
        net_ls = -1;
        if (measure_lv_text(net_f, buf, net_ls) > 104) {
            net_f = &ui_font_font_book18;
            net_ls = -1;
        }
    }
    draw_text_lv(fb, net_f, 11, 188, buf, COL_INK, 0, net_ls);
    draw_text_lv(fb, &ui_font_font_book16, 12, 203, "MB/s", COL_INK, 0, 0);
    draw_line_aa(fb, 12.0f, 226.5f, 107.0f, 226.5f, 1.0f, COL_INK, 0.24f);
    if (has_net) {
        draw_trace(fb, h_net, 60, 12.0f, 207.0f, 95.0f, 20.0f, net_bound, COL_INK, 2.1f, true, false, false);
    }

    fill_rrect(fb, 121.0f, 139.0f, 119.0f, 101.0f, 0.0f, cols[3], 1.0f);
    draw_icon(fb, ICON_MCP, 131.0f, 146.0f, 17.0f, COL_INK, 2.4f);
    draw_text_lv(fb, &ui_font_font_bold20, 152, 161, "MCP", COL_INK, 0, 0);
    (void)snprintf(buf, sizeof(buf), "%u", (unsigned)t->agents);
    draw_text_lv(fb, &ui_font_font_bold30, 130, 188, buf, COL_INK, 0, -2);
    draw_text_lv(fb, &ui_font_font_book16, 132, 203, t->agents == 1U ? "agent" : "agents", COL_INK, 0, 0);
    draw_line_aa(fb, 131.0f, 226.5f, 226.0f, 226.5f, 1.0f, COL_INK, 0.24f);
    draw_trace(fb, h_agents, 60, 131.0f, 207.0f, 95.0f, 20.0f, ag_bound, COL_INK, 2.2f, true, true, false);
}

void jetkvm_fd_clear(uint16_t *fb, uint32_t hex)
{
    clear_fb(fb, hex);
}

void jetkvm_fd_fill_rrect(uint16_t *fb, float x, float y, float w, float h,
                          float r, uint32_t hex, float opa)
{
    fill_rrect(fb, x, y, w, h, r, hex, opa);
}

void jetkvm_fd_line(uint16_t *fb, float x0, float y0, float x1, float y1,
                    float width, uint32_t hex, float opa)
{
    draw_line_aa(fb, x0, y0, x1, y1, width, hex, opa);
}

void jetkvm_fd_dashed_line(uint16_t *fb, float x0, float y0, float x1, float y1,
                           float width, uint32_t hex, float dash_len, float gap_len)
{
    float dx = x1 - x0;
    float dy = y1 - y0;
    float total = hypotf(dx, dy);
    if (total < 0.5f || dash_len <= 0.0f) {
        return;
    }
    float ux = dx / total;
    float uy = dy / total;
    float step = dash_len + gap_len;
    for (float d = 0.0f; d < total; d += step) {
        float d1 = fminf(total, d + dash_len);
        draw_line_aa(fb, x0 + ux * d, y0 + uy * d, x0 + ux * d1, y0 + uy * d1, width, hex, 1.0f);
    }
}

void jetkvm_fd_dot(uint16_t *fb, float cx, float cy, float r, uint32_t hex)
{
    draw_dot_aa(fb, cx, cy, r, hex);
}

void jetkvm_fd_arc(uint16_t *fb, float cx, float cy, float radius, float stroke_w,
                   float start_deg, float sweep_deg, uint32_t hex)
{
    draw_arc_aa(fb, cx, cy, radius, stroke_w, start_deg, sweep_deg, hex);
}

void jetkvm_fd_ellipse(uint16_t *fb, float cx, float cy, float rx, float ry,
                       float stroke_w, uint32_t stroke_hex, bool has_fill, uint32_t fill_hex)
{
    if (rx <= 0.5f || ry <= 0.5f) {
        return;
    }
    int x0 = (int)floorf(cx - rx - stroke_w - 1.5f);
    int y0 = (int)floorf(cy - ry - stroke_w - 1.5f);
    int x1 = (int)ceilf(cx + rx + stroke_w + 1.5f);
    int y1 = (int)ceilf(cy + ry + stroke_w + 1.5f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= W) x1 = W - 1;
    if (y1 >= H) y1 = H - 1;
    float half = stroke_w * 0.5f;
    for (int py = y0; py <= y1; ++py) {
        float dy = ((float)py + 0.5f - cy) / ry;
        for (int px = x0; px <= x1; ++px) {
            float dx = ((float)px + 0.5f - cx) / rx;
            float n = sqrtf(dx * dx + dy * dy);
            float scale = fminf(rx, ry);
            float sd = (n - 1.0f) * scale;
            if (has_fill && sd < 0.5f) {
                float fc = clampf_v(0.5f - sd, 0.0f, 1.0f);
                blend_px(fb, px, py, fill_hex, (uint8_t)(fc * 255.0f + 0.5f));
            }
            if (stroke_w > 0.0f) {
                float sc = clampf_v(0.5f - (fabsf(sd) - half), 0.0f, 1.0f);
                if (sc > 0.0f) {
                    blend_px(fb, px, py, stroke_hex, (uint8_t)(sc * 255.0f + 0.5f));
                }
            }
        }
    }
}

void jetkvm_fd_diamond(uint16_t *fb, float cx, float cy, float rx, float ry,
                       float stroke_w, uint32_t stroke_hex, bool has_fill, uint32_t fill_hex)
{
    if (rx <= 0.5f || ry <= 0.5f) {
        return;
    }
    if (has_fill) {
        int y0 = (int)floorf(cy - ry);
        int y1 = (int)ceilf(cy + ry);
        if (y0 < 0) y0 = 0;
        if (y1 >= H) y1 = H - 1;
        for (int py = y0; py <= y1; ++py) {
            float t = 1.0f - fabsf((float)py + 0.5f - cy) / ry;
            if (t <= 0.0f) continue;
            float hw = rx * t;
            int x0 = (int)floorf(cx - hw);
            int x1 = (int)ceilf(cx + hw);
            if (x0 < 0) x0 = 0;
            if (x1 >= W) x1 = W - 1;
            for (int px = x0; px <= x1; ++px) {
                float edge = hw - fabsf((float)px + 0.5f - cx);
                float cov = clampf_v(edge + 0.5f, 0.0f, 1.0f);
                if (cov > 0.0f) {
                    blend_px(fb, px, py, fill_hex, (uint8_t)(cov * 255.0f + 0.5f));
                }
            }
        }
    }
    if (stroke_w > 0.0f) {
        draw_line_aa(fb, cx - rx, cy, cx, cy - ry, stroke_w, stroke_hex, 1.0f);
        draw_line_aa(fb, cx, cy - ry, cx + rx, cy, stroke_w, stroke_hex, 1.0f);
        draw_line_aa(fb, cx + rx, cy, cx, cy + ry, stroke_w, stroke_hex, 1.0f);
        draw_line_aa(fb, cx, cy + ry, cx - rx, cy, stroke_w, stroke_hex, 1.0f);
    }
}

void jetkvm_fd_triangle(uint16_t *fb, float x0, float y0, float x1, float y1,
                        float x2, float y2, uint32_t hex)
{
    int minx = (int)floorf(fminf(x0, fminf(x1, x2))) - 1;
    int maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2))) + 1;
    int miny = (int)floorf(fminf(y0, fminf(y1, y2))) - 1;
    int maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2))) + 1;
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx >= W) maxx = W - 1;
    if (maxy >= H) maxy = H - 1;
    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (fabsf(area) < 1e-4f) return;
    float sgn = area > 0.0f ? 1.0f : -1.0f;
    for (int py = miny; py <= maxy; ++py) {
        float fy = (float)py + 0.5f;
        for (int px = minx; px <= maxx; ++px) {
            float fx = (float)px + 0.5f;
            float e0 = ((x1 - x0) * (fy - y0) - (y1 - y0) * (fx - x0)) * sgn;
            float e1 = ((x2 - x1) * (fy - y1) - (y2 - y1) * (fx - x1)) * sgn;
            float e2 = ((x0 - x2) * (fy - y2) - (y0 - y2) * (fx - x2)) * sgn;
            if (e0 >= -0.5f && e1 >= -0.5f && e2 >= -0.5f) {
                blend_px(fb, px, py, hex, 255U);
            }
        }
    }
}

void jetkvm_fd_text(uint16_t *fb, const lv_font_t *font, int x, int y_base,
                    const char *s, uint32_t hex, int align, int letter_space)
{
    draw_text_lv(fb, font, x, y_base, s, hex, align, letter_space);
}

int jetkvm_fd_measure_text(const lv_font_t *font, const char *s, int letter_space)
{
    return measure_lv_text(font, s, letter_space);
}

void jetkvm_fd_fit_text(const lv_font_t *font, const char *src, int letter_space,
                        int max_px, char *dst, size_t cap)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    if (src == NULL || src[0] == '\0' || max_px <= 0) {
        dst[0] = '\0';
        return;
    }
    size_t slen = strlen(src);
    size_t n = slen < cap - 1U ? slen : cap - 1U;
    if (n < slen && ((unsigned char)src[n] & 0xC0U) == 0x80U) {
        while (n > 0U && ((unsigned char)src[n - 1U] & 0xC0U) == 0x80U) {
            --n;
        }
        if (n > 0U && (unsigned char)src[n - 1U] >= 0xC0U) {
            --n;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
    if (measure_lv_text(font, dst, letter_space) <= max_px) {
        return;
    }
    if (cap <= 3U) {
        dst[0] = '\0';
        return;
    }
    while (n > 0U) {
        --n;
        while (n > 0U && ((unsigned char)dst[n] & 0xC0U) == 0x80U) {
            --n;
        }
        if (n + 2U >= cap) {
            continue;
        }
        dst[n] = '.';
        dst[n + 1U] = '.';
        dst[n + 2U] = '\0';
        if (measure_lv_text(font, dst, letter_space) <= max_px) {
            return;
        }
    }
    dst[0] = '\0';
}

void jetkvm_fd_meter(uint16_t *fb, float x, float y, float w, float h,
                     int val_pct, uint32_t color, uint32_t track,
                     int count, float gap)
{
    draw_meter(fb, x, y, w, h, val_pct, color, track, count, gap);
}

void jetkvm_fd_trace(uint16_t *fb, const float *vals, int count,
                     float x, float y, float w, float h, float max_v,
                     uint32_t color, float sw, bool area, bool steps, bool end_dot)
{
    draw_trace(fb, vals, count, x, y, w, h, max_v, color, sw, area, steps, end_dot);
}

void jetkvm_fd_icon(uint16_t *fb, jetkvm_fd_icon_t kind, float x, float y,
                    float size, uint32_t hex, float stroke)
{
    if (kind <= JETKVM_FD_ICON_OFFLINE) {
        draw_icon(fb, (icon_kind_t)kind, x, y, size, hex, stroke);
        return;
    }
    float s = size / 24.0f;
    float sw = stroke * s;
    if (sw < 1.2f) sw = 1.2f;
#define HL(ax, ay, bx, by) draw_line_aa(fb, x + (ax) * s, y + (ay) * s, x + (bx) * s, y + (by) * s, sw, hex, 1.0f)
    switch (kind) {
    case JETKVM_FD_ICON_NOZZLE:
        HL(6, 2, 18, 2); HL(18, 2, 18, 7); HL(18, 7, 6, 7); HL(6, 7, 6, 2);
        HL(4, 10, 20, 10); HL(20, 10, 20, 15); HL(20, 15, 4, 15); HL(4, 15, 4, 10);
        HL(8, 15, 11, 20); HL(11, 20, 13, 20); HL(13, 20, 16, 15);
        HL(12, 21, 12, 22);
        break;
    case JETKVM_FD_ICON_BED:
        HL(2, 19, 22, 19);
        HL(4, 15, 20, 15);
        HL(6, 11, 5, 7); HL(5, 7, 7, 3);
        HL(12, 11, 11, 7); HL(11, 7, 13, 3);
        HL(18, 11, 17, 7); HL(17, 7, 19, 3);
        break;
    case JETKVM_FD_ICON_CHAMBER:
        HL(8, 5, 8, 13); HL(14, 5, 14, 13);
        draw_arc_aa(fb, x + 11.0f * s, y + 5.0f * s, 3.0f * s, sw, 180.0f, 180.0f, hex);
        draw_arc_aa(fb, x + 11.0f * s, y + 16.0f * s, 5.0f * s, sw, 0.0f, 360.0f, hex);
        HL(11, 9, 11, 17);
        HL(17, 5, 21, 5); HL(17, 9, 20, 9);
        break;
    case JETKVM_FD_ICON_LAYER:
        HL(2, 7, 12, 2); HL(12, 2, 22, 7); HL(22, 7, 12, 12); HL(12, 12, 2, 7);
        HL(2, 12, 12, 17); HL(12, 17, 22, 12);
        HL(2, 17, 12, 22); HL(12, 22, 22, 17);
        break;
    case JETKVM_FD_ICON_SPOOL:
        draw_arc_aa(fb, x + 12.0f * s, y + 12.0f * s, 9.0f * s, sw, 0.0f, 360.0f, hex);
        draw_arc_aa(fb, x + 12.0f * s, y + 12.0f * s, 3.0f * s, sw, 0.0f, 360.0f, hex);
        HL(12, 21, 22, 21);
        break;
    case JETKVM_FD_ICON_CLOCK:
        draw_arc_aa(fb, x + 12.0f * s, y + 12.0f * s, 9.5f * s, sw, 0.0f, 360.0f, hex);
        HL(12, 6, 12, 12); HL(12, 12, 16, 14);
        break;
    case JETKVM_FD_ICON_PRINT:
        HL(4, 20, 4, 4); HL(4, 4, 20, 4); HL(20, 4, 20, 20);
        HL(1, 21, 23, 21);
        HL(9, 4, 9, 9); HL(9, 9, 12, 12); HL(12, 12, 15, 9); HL(15, 9, 15, 4);
        HL(8, 17, 16, 17); HL(10, 14, 14, 14);
        break;
    case JETKVM_FD_ICON_WIFI:
        draw_arc_aa(fb, x + 12.0f * s, y + 20.0f * s, 14.0f * s, sw, -135.0f, 90.0f, hex);
        draw_arc_aa(fb, x + 12.0f * s, y + 20.0f * s, 9.5f * s, sw, -135.0f, 90.0f, hex);
        draw_arc_aa(fb, x + 12.0f * s, y + 20.0f * s, 5.0f * s, sw, -135.0f, 90.0f, hex);
        draw_dot_aa(fb, x + 12.0f * s, y + 20.0f * s, 1.6f * s, hex);
        break;
    case JETKVM_FD_ICON_DOCKER:
        HL(2, 7, 12, 2); HL(12, 2, 22, 7); HL(22, 7, 22, 17); HL(22, 17, 12, 22);
        HL(12, 22, 2, 17); HL(2, 17, 2, 7);
        HL(2, 7, 12, 12); HL(12, 12, 22, 7); HL(12, 12, 12, 22);
        HL(7, 4.5f, 17, 9.5f);
        break;
    case JETKVM_FD_ICON_ARRAY:
        HL(4, 3, 20, 3); HL(20, 3, 22, 13); HL(22, 13, 22, 20); HL(22, 20, 2, 20);
        HL(2, 20, 2, 13); HL(2, 13, 4, 3);
        HL(2, 13, 22, 13);
        draw_dot_aa(fb, x + 6.5f * s, y + 16.5f * s, 1.2f * s, hex);
        draw_dot_aa(fb, x + 11.0f * s, y + 16.5f * s, 1.2f * s, hex);
        break;
    case JETKVM_FD_ICON_TOWER:
        HL(3, 3, 21, 3); HL(21, 3, 21, 10); HL(21, 10, 3, 10); HL(3, 10, 3, 3);
        HL(3, 14, 21, 14); HL(21, 14, 21, 21); HL(21, 21, 3, 21); HL(3, 21, 3, 14);
        draw_dot_aa(fb, x + 6.0f * s, y + 6.5f * s, 1.1f * s, hex);
        draw_dot_aa(fb, x + 9.0f * s, y + 6.5f * s, 1.1f * s, hex);
        draw_dot_aa(fb, x + 6.0f * s, y + 17.5f * s, 1.1f * s, hex);
        draw_dot_aa(fb, x + 9.0f * s, y + 17.5f * s, 1.1f * s, hex);
        break;
    case JETKVM_FD_ICON_HDMI:
        HL(3, 7, 21, 7); HL(21, 7, 21, 14); HL(21, 14, 18, 17);
        HL(18, 17, 6, 17); HL(6, 17, 3, 14); HL(3, 14, 3, 7);
        HL(7, 12, 17, 12);
        break;
    case JETKVM_FD_ICON_USB:
        HL(12, 20, 12, 4); HL(9, 7, 12, 4); HL(15, 7, 12, 4);
        HL(12, 15, 6, 11); HL(6, 11, 6, 8);
        HL(12, 13, 18, 9); HL(18, 9, 18, 7);
        draw_dot_aa(fb, x + 12.0f * s, y + 20.0f * s, 2.0f * s, hex);
        break;
    case JETKVM_FD_ICON_ROUTER:
        HL(3, 14, 21, 14); HL(21, 14, 21, 20); HL(21, 20, 3, 20); HL(3, 20, 3, 14);
        HL(6, 14, 6, 7); HL(18, 14, 18, 7);
        draw_dot_aa(fb, x + 7.0f * s, y + 17.0f * s, 1.2f * s, hex);
        draw_dot_aa(fb, x + 11.0f * s, y + 17.0f * s, 1.2f * s, hex);
        draw_arc_aa(fb, x + 12.0f * s, y + 10.0f * s, 5.0f * s, sw, -140.0f, 100.0f, hex);
        break;
    case JETKVM_FD_ICON_ALERT:
        HL(12, 3, 22, 20); HL(22, 20, 2, 20); HL(2, 20, 12, 3);
        HL(12, 9, 12, 14);
        draw_dot_aa(fb, x + 12.0f * s, y + 17.2f * s, 1.3f * s, hex);
        break;
    default:
        break;
    }
#undef HL
}

void jetkvm_fd_vgrad(uint16_t *fb, int x, int y, int w, int h,
                     uint32_t top_hex, uint32_t bot_hex)
{
    if (fb == NULL || w <= 0 || h <= 0) {
        return;
    }
    int x0 = x < s_clip_x0 ? s_clip_x0 : x;
    int y0 = y < s_clip_y0 ? s_clip_y0 : y;
    int x1 = x + w > s_clip_x1 ? s_clip_x1 : x + w;
    int y1 = y + h > s_clip_y1 ? s_clip_y1 : y + h;
    int r0 = (int)((top_hex >> 16) & 0xFFU), g0 = (int)((top_hex >> 8) & 0xFFU), b0 = (int)(top_hex & 0xFFU);
    int r1 = (int)((bot_hex >> 16) & 0xFFU), g1 = (int)((bot_hex >> 8) & 0xFFU), b1 = (int)(bot_hex & 0xFFU);
    int denom = h > 1 ? (h - 1) : 1;
    for (int py = y0; py < y1; ++py) {
        int dy = py - y;
        uint8_t r = (uint8_t)(r0 + (r1 - r0) * dy / denom);
        uint8_t g = (uint8_t)(g0 + (g1 - g0) * dy / denom);
        uint8_t b = (uint8_t)(b0 + (b1 - b0) * dy / denom);
        uint16_t px = pack_rgb565(r, g, b);
        uint16_t *row = fb_px_ptr(fb, x0, py);
        for (int px_x = x0; px_x < x1; ++px_x) {
            row[px_x - x0] = px;
        }
    }
}

void jetkvm_fd_stroke_rrect(uint16_t *fb, float x, float y, float w, float h,
                            float r, float sw, uint32_t hex, float opa)
{
    if (fb == NULL || w <= 0.0f || h <= 0.0f || sw <= 0.0f) {
        return;
    }
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    draw_line_aa(fb, x + r, y, x + w - r, y, sw, hex, opa);
    draw_line_aa(fb, x + r, y + h, x + w - r, y + h, sw, hex, opa);
    draw_line_aa(fb, x, y + r, x, y + h - r, sw, hex, opa);
    draw_line_aa(fb, x + w, y + r, x + w, y + h - r, sw, hex, opa);
    if (r >= 1.5f) {
        draw_arc_aa(fb, x + r, y + r, r, sw, 180.0f, 90.0f, hex);
        draw_arc_aa(fb, x + w - r, y + r, r, sw, 270.0f, 90.0f, hex);
        draw_arc_aa(fb, x + w - r, y + h - r, r, sw, 0.0f, 90.0f, hex);
        draw_arc_aa(fb, x + r, y + h - r, r, sw, 90.0f, 90.0f, hex);
    }
}

void jetkvm_fd_grid(uint16_t *fb, int x, int y, int w, int h, int step,
                    uint32_t hex, float opa, bool dotted)
{
    if (fb == NULL || step <= 1) {
        return;
    }
    uint8_t a = (uint8_t)(clampf_v(opa, 0.0f, 1.0f) * 255.0f + 0.5f);
    int x1 = x + w > s_clip_x1 ? s_clip_x1 : x + w;
    int y1 = y + h > s_clip_y1 ? s_clip_y1 : y + h;
    if (dotted) {
        for (int py = y; py < y1; py += step) {
            if (py < s_clip_y0) continue;
            for (int px = x; px < x1; px += step) {
                if (px >= s_clip_x0) blend_px(fb, px, py, hex, a);
            }
        }
        return;
    }
    int py_start = y < s_clip_y0 ? s_clip_y0 : y;
    for (int px = x; px < x1; px += step) {
        if (px < s_clip_x0) continue;
        for (int py = py_start; py < y1; ++py) {
            blend_px(fb, px, py, hex, a);
        }
    }
    int px_start = x < s_clip_x0 ? s_clip_x0 : x;
    for (int py = y; py < y1; py += step) {
        if (py < s_clip_y0) continue;
        for (int px = px_start; px < x1; ++px) {
            blend_px(fb, px, py, hex, a);
        }
    }
}

void jetkvm_fd_blit_i8_rgb565(uint16_t *fb, int dx, int dy, int dw, int dh,
                              const uint16_t *pal, const uint8_t *idx,
                              int sw, int sh, bool circular)
{
    if (fb == NULL || pal == NULL || idx == NULL || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) {
        return;
    }
    float cx = (float)dx + (float)dw * 0.5f;
    float cy = (float)dy + (float)dh * 0.5f;
    float rad2 = (float)(dw < dh ? dw : dh) * 0.5f;
    rad2 *= rad2;
    for (int y = 0; y < dh; ++y) {
        int py = dy + y;
        if (py < s_clip_y0 || py >= s_clip_y1) continue;
        int sy_fp = (y * (sh - 1) * 256) / (dh > 1 ? (dh - 1) : 1);
        int sy0 = sy_fp >> 8;
        int sy1 = sy0 + 1 < sh ? sy0 + 1 : sy0;
        int fy = sy_fp & 255;
        for (int x = 0; x < dw; ++x) {
            int px_x = dx + x;
            if (px_x < s_clip_x0 || px_x >= s_clip_x1) continue;
            if (circular) {
                float ddx = (float)px_x + 0.5f - cx;
                float ddy = (float)py + 0.5f - cy;
                if (ddx * ddx + ddy * ddy > rad2) continue;
            }
            int sx_fp = (x * (sw - 1) * 256) / (dw > 1 ? (dw - 1) : 1);
            int sx0 = sx_fp >> 8;
            int sx1 = sx0 + 1 < sw ? sx0 + 1 : sx0;
            int fx = sx_fp & 255;

            uint16_t c00 = pal[idx[sy0 * sw + sx0]];
            uint16_t c10 = pal[idx[sy0 * sw + sx1]];
            uint16_t c01 = pal[idx[sy1 * sw + sx0]];
            uint16_t c11 = pal[idx[sy1 * sw + sx1]];

            int w00 = (256 - fx) * (256 - fy);
            int w10 = fx * (256 - fy);
            int w01 = (256 - fx) * fy;
            int w11 = fx * fy;

            unsigned r = (unsigned)((((c00 >> 11) & 31) * w00 + ((c10 >> 11) & 31) * w10 +
                                     ((c01 >> 11) & 31) * w01 + ((c11 >> 11) & 31) * w11) >> 16);
            unsigned g = (unsigned)((((c00 >> 5) & 63) * w00 + ((c10 >> 5) & 63) * w10 +
                                     ((c01 >> 5) & 63) * w01 + ((c11 >> 5) & 63) * w11) >> 16);
            unsigned b = (unsigned)(((c00 & 31) * w00 + (c10 & 31) * w10 +
                                     (c01 & 31) * w01 + (c11 & 31) * w11) >> 16);
            *fb_px_ptr(fb, px_x, py) = (uint16_t)((r << 11) | (g << 5) | b);
        }
    }
}

void jetkvm_fd_apply_contrast(uint16_t *fb, int y_start, uint8_t contrast_mode)
{
    if (fb == NULL || contrast_mode == 0U || y_start < 0 || y_start >= H) {
        return;
    }
    int y0 = y_start > s_clip_y0 ? y_start : s_clip_y0;
    int y1 = s_clip_y1;
    int span = s_clip_x1 - s_clip_x0;
    for (int py = y0; py < y1; ++py) {
        uint16_t *row = fb_px_ptr(fb, s_clip_x0, py);
        for (int i = 0; i < span; ++i) {
            uint16_t px = row[i];
            unsigned r = (px >> 11U) & 0x1FU;
            unsigned g = (px >> 5U) & 0x3FU;
            unsigned b = px & 0x1FU;
            if (contrast_mode == 1U) {
                r = r < 6U ? (r >> 1U) : (r + ((r * 7U) >> 5U));
                g = g < 12U ? (g >> 1U) : (g + ((g * 7U) >> 5U));
                b = b < 6U ? (b >> 1U) : (b + ((b * 7U) >> 5U));
                if (r > 31U) r = 31U;
                if (g > 63U) g = 63U;
                if (b > 31U) b = 31U;
            } else if (contrast_mode == 2U) {
                r = (r * 5U) >> 3U;
                g = (g * 4U) >> 3U;
                b = (b * 3U) >> 3U;
            }
            row[i] = (uint16_t)((r << 11U) | (g << 5U) | b);
        }
    }
}

static const char *face_short_header(const jetkvm_screen_mac_telemetry_t *t)
{
    if (jetkvm_is_unraid_face(t->layout)) {
        if (t->unraid.host[0] != '\0') {
            return t->unraid.host;
        }
        return "UNRAID";
    }
    if (jetkvm_is_bambu_face(t->layout)) {
        if (t->bambu.job[0] != '\0') {
            return t->bambu.job;
        }
        return "BAMBU X2D";
    }
    switch (t->layout) {
    case JETKVM_MAC_FACE_TWIN_DIALS: return "MAC DIALS";
    case JETKVM_MAC_FACE_CHANNELS: return "CHANNELS";
    case JETKVM_MAC_FACE_TRAFFIC: return "TRAFFIC";
    case JETKVM_MAC_FACE_AGENT_WATCH: return "MCP WATCH";
    case JETKVM_MAC_FACE_MOSAIC: return "MAC MOSAIC";
    default: return "MAC PULSE";
    }
}

static float srgb_chan_lin(uint8_t c8)
{
    float s = (float)c8 / 255.0f;
    return s <= 0.04045f ? (s / 12.92f) : powf((s + 0.055f) / 1.055f, 2.4f);
}

static float rgb565_luminance(uint16_t px)
{
    uint8_t r = (uint8_t)(((px >> 11) & 0x1FU) * 255U / 31U);
    uint8_t g = (uint8_t)(((px >> 5) & 0x3FU) * 255U / 63U);
    uint8_t b = (uint8_t)((px & 0x1FU) * 255U / 31U);
    return 0.2126f * srgb_chan_lin(r) + 0.7152f * srgb_chan_lin(g) +
           0.0722f * srgb_chan_lin(b);
}

static void render_minimal_top_bar(uint16_t *fb_rgb565,
                                   const jetkvm_screen_mac_telemetry_t *t,
                                   uint8_t issue)
{
    uint16_t bg = fb_rgb565[BAR_H * W + 12];
    for (int y = 0; y < BAR_H; ++y) {
        uint16_t *row = fb_rgb565 + y * W;
        for (int x = 0; x < W; ++x) {
            row[x] = bg;
        }
    }
    bool light_bg = rgb565_luminance(bg) > 0.18f;
    uint32_t hdr_col = light_bg ? COL_INK : 0xd0dce8U;
    uint32_t dot_col;
    if (light_bg) {
        dot_col = issue == JETKVM_LINK_ISSUE_OFFLINE ? 0x450a0aU :
                  issue == JETKVM_LINK_ISSUE_STALE ? 0x451a03U : 0x052e16U;
    } else {
        dot_col = issue == JETKVM_LINK_ISSUE_OFFLINE ? COL_BAR_NO :
                  issue == JETKVM_LINK_ISSUE_STALE ? 0xfbbf24U : COL_BAR_OK;
    }
    const char *st = issue == JETKVM_LINK_ISSUE_OFFLINE ? "OFF" :
                     issue == JETKVM_LINK_ISSUE_STALE ? "STALE" : "LIVE";
    int st_w = measure_lv_text(&ui_font_font_book16, st, 0);
    int max_hdr_w = W - 44 - st_w;
    char hdr[32];
    jetkvm_fd_fit_text(&ui_font_font_book16, face_short_header(t), 0,
                       max_hdr_w, hdr, sizeof(hdr));
    draw_text_lv(fb_rgb565, &ui_font_font_book16, 14, 23, hdr, hdr_col, 0, 0);
    draw_text_lv(fb_rgb565, &ui_font_font_book16, W - 14, 23, st, dot_col, 2, 0);
    draw_dot_aa(fb_rgb565, (float)(W - 22 - st_w), 17.5f, 3.2f, dot_col);
}

static uint32_t port_state_col(int8_t st)
{
    return st > 0 ? COL_BAR_OK : (st == 0 ? COL_BAR_NO : COL_BAR_UNK);
}

static void port_bar_render_styled_in_clip(uint16_t *fb_rgb565, int fb_height,
                                           uint8_t style, int8_t hdmi_state,
                                           int8_t usb_state, int16_t sessions,
                                           uint8_t link_issue, uint8_t contrast_mode,
                                           uint32_t age_sec)
{
    if (fb_rgb565 == NULL || fb_height < BAR_H) {
        return;
    }
    if (style == 0U) {
        port_bar_render_in_clip(fb_rgb565, fb_height, hdmi_state, usb_state,
                                sessions, link_issue);
        if (contrast_mode != 0U) {
            jetkvm_fd_apply_contrast(fb_rgb565, 0, contrast_mode);
        }
        return;
    }

    int prev_y1 = s_clip_y1;
    if (s_clip_y1 > fb_height) {
        s_clip_y1 = fb_height;
    }
    uint16_t bg = hex_rgb565(COL_BAR_BG);
    uint16_t rule = hex_rgb565(COL_BAR_RULE);
    int y0 = s_clip_y0 > 0 ? s_clip_y0 : 0;
    int y1 = (BAR_H - 1) < s_clip_y1 ? (BAR_H - 1) : s_clip_y1;
    int span = s_clip_x1 - s_clip_x0;
    for (int y = y0; y < y1; ++y) {
        uint16_t *row = fb_px_ptr(fb_rgb565, s_clip_x0, y);
        for (int i = 0; i < span; ++i) {
            row[i] = bg;
        }
    }
    if ((BAR_H - 1) >= s_clip_y0 && (BAR_H - 1) < s_clip_y1) {
        uint16_t *rule_row = fb_px_ptr(fb_rgb565, s_clip_x0, BAR_H - 1);
        for (int i = 0; i < span; ++i) {
            rule_row[i] = rule;
        }
    }

    uint32_t h_col = port_state_col(hdmi_state);
    uint32_t u_col = port_state_col(usb_state);
    uint32_t s_col = sessions < 0 ? COL_BAR_UNK : (sessions > 0 ? COL_BAR_BUSY : COL_BAR_LBL);
    char sess_buf[12];
    if (sessions < 0) (void)snprintf(sess_buf, sizeof(sess_buf), "?");
    else if (sessions > 99) (void)snprintf(sess_buf, sizeof(sess_buf), "99");
    else (void)snprintf(sess_buf, sizeof(sess_buf), "%d", (int)sessions);

    if (style == 1U) {
        fill_rrect(fb_rgb565, 10.0f, 6.0f, 52.0f, 23.0f, 6.0f, 0x161b26U, 1.0f);
        jetkvm_fd_icon(fb_rgb565, JETKVM_FD_ICON_HDMI, 15.0f, 9.0f, 17.0f, h_col, 2.2f);
        draw_port_glyph(fb_rgb565, hdmi_state, 39.0f, 10.0f, 15.0f);

        fill_rrect(fb_rgb565, 68.0f, 6.0f, 52.0f, 23.0f, 6.0f, 0x161b26U, 1.0f);
        jetkvm_fd_icon(fb_rgb565, JETKVM_FD_ICON_USB, 73.0f, 9.0f, 17.0f, u_col, 2.2f);
        draw_port_glyph(fb_rgb565, usb_state, 97.0f, 10.0f, 15.0f);

        fill_rrect(fb_rgb565, 128.0f, 6.0f, 56.0f, 23.0f, 6.0f, 0x161b26U, 1.0f);
        draw_user_glyph(fb_rgb565, 134.0f, 9.0f, 17.0f, s_col);
        draw_text_lv(fb_rgb565, &ui_font_font_book16, 156, 23, sess_buf, s_col, 0, 0);

        uint32_t net_c = link_issue == JETKVM_LINK_ISSUE_OFFLINE ? COL_BAR_NO :
                         link_issue == JETKVM_LINK_ISSUE_STALE ? COL_BAR_UNK : COL_BAR_OK;
        fill_rrect(fb_rgb565, 190.0f, 6.0f, 40.0f, 23.0f, 6.0f, 0x161b26U, 1.0f);
        if (link_issue == JETKVM_LINK_ISSUE_STALE) {
            draw_clock_glyph(fb_rgb565, 201.0f, 9.0f, 17.0f, net_c);
        } else if (link_issue == JETKVM_LINK_ISSUE_OFFLINE) {
            draw_wifioff_glyph(fb_rgb565, 201.0f, 9.0f, 17.0f, net_c);
        } else {
            draw_dot_aa(fb_rgb565, 210.0f, 17.5f, 5.0f, net_c);
        }
    } else if (style == 2U) {
        const char *msg = "ALL LINKS OK";
        uint32_t col = COL_BAR_OK;
        uint32_t pill = 0x0f251bU;
        if (link_issue == JETKVM_LINK_ISSUE_OFFLINE) {
            msg = "TELEMETRY OFFLINE";
            col = COL_BAR_NO;
            pill = 0x2c1117U;
        } else if (hdmi_state == 0 && usb_state == 0) {
            msg = "NO HDMI  USB OFF";
            col = COL_BAR_NO;
            pill = 0x2c1117U;
        } else if (hdmi_state == 0) {
            msg = "NO HDMI SIGNAL";
            col = 0xfbbf24U;
            pill = 0x2b200cU;
        } else if (usb_state == 0) {
            msg = "USB NOT CONFIGURED";
            col = 0xfbbf24U;
            pill = 0x2b200cU;
        } else if (link_issue == JETKVM_LINK_ISSUE_STALE) {
            msg = "DATA STALE";
            col = 0xfbbf24U;
            pill = 0x2b200cU;
        } else if (sessions > 0) {
            msg = sessions == 1 ? "1 VIEWER ACTIVE" : "VIEWERS ACTIVE";
            col = COL_BAR_BUSY;
            pill = 0x122238U;
        } else if (hdmi_state < 0 || usb_state < 0) {
            msg = "PORTS UNKNOWN";
            col = COL_BAR_UNK;
            pill = 0x222630U;
        }
        fill_rrect(fb_rgb565, 10.0f, 5.0f, 220.0f, 25.0f, 7.0f, pill, 1.0f);
        draw_dot_aa(fb_rgb565, 22.0f, 17.5f, 4.0f, col);
        char fitted[28];
        jetkvm_fd_fit_text(&ui_font_font_book16, msg, 0, 184, fitted, sizeof(fitted));
        draw_text_lv(fb_rgb565, &ui_font_font_book16, 33, 23, fitted, col, 0, 0);
    } else {
        draw_dot_aa(fb_rgb565, 14.0f, 17.5f, 3.5f, h_col);
        draw_text_lv(fb_rgb565, &ui_font_font_book16, 22, 23,
                     hdmi_state > 0 ? "HDMI" : (hdmi_state == 0 ? "NO VID" : "VID?"),
                     h_col, 0, 0);
        draw_dot_aa(fb_rgb565, 84.0f, 17.5f, 3.5f, u_col);
        draw_text_lv(fb_rgb565, &ui_font_font_book16, 92, 23,
                     usb_state > 0 ? "HID" : (usb_state == 0 ? "USB-" : "USB?"),
                     u_col, 0, 0);
        char right_s[36];
        if (link_issue == JETKVM_LINK_ISSUE_OFFLINE) {
            (void)snprintf(right_s, sizeof(right_s), "OFF  %sv", sess_buf);
        } else if (link_issue == JETKVM_LINK_ISSUE_STALE) {
            (void)snprintf(right_s, sizeof(right_s), "%lus  %sv",
                           (unsigned long)(age_sec > 999U ? 999U : age_sec), sess_buf);
        } else {
            (void)snprintf(right_s, sizeof(right_s), "LIVE %sv", sess_buf);
        }
        uint32_t rc = link_issue == JETKVM_LINK_ISSUE_OFFLINE ? COL_BAR_NO :
                      link_issue == JETKVM_LINK_ISSUE_STALE ? COL_BAR_UNK : s_col;
        draw_text_lv(fb_rgb565, &ui_font_font_book16, 229, 23, right_s, rc, 2, -1);
    }
    if (contrast_mode != 0U) {
        jetkvm_fd_apply_contrast(fb_rgb565, 0, contrast_mode);
    }
    s_clip_y1 = prev_y1;
}

void jetkvm_screen_port_bar_render_styled(uint16_t *fb_rgb565, int fb_height,
                                          uint8_t style, int8_t hdmi_state,
                                          int8_t usb_state, int16_t sessions,
                                          uint8_t link_issue, uint8_t contrast_mode,
                                          uint32_t age_sec)
{
    if (fb_rgb565 == NULL || fb_height < BAR_H) {
        return;
    }
    s_clip_x0 = 0;
    s_clip_y0 = 0;
    s_clip_x1 = W;
    s_clip_y1 = fb_height;
    s_fb_stride = W;
    port_bar_render_styled_in_clip(fb_rgb565, fb_height, style, hdmi_state,
                                   usb_state, sessions, link_issue, contrast_mode,
                                   age_sec);
    s_clip_y1 = H;
}

void jetkvm_screen_port_bar_render_styled_strip(uint16_t *dst_rgb565, int dst_stride_px,
                                                int clip_x0, int clip_y0,
                                                int clip_x1, int clip_y1,
                                                uint8_t style, int8_t hdmi_state,
                                                int8_t usb_state, int16_t sessions,
                                                uint8_t link_issue, uint8_t contrast_mode,
                                                uint32_t age_sec)
{
    if (dst_rgb565 == NULL || dst_stride_px <= 0) {
        return;
    }
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < 0) clip_y0 = 0;
    if (clip_x1 > W) clip_x1 = W;
    if (clip_y1 > BAR_H) clip_y1 = BAR_H;
    if (clip_x0 >= clip_x1 || clip_y0 >= clip_y1) {
        return;
    }
    s_clip_x0 = clip_x0;
    s_clip_y0 = clip_y0;
    s_clip_x1 = clip_x1;
    s_clip_y1 = clip_y1;
    s_fb_stride = dst_stride_px;
    port_bar_render_styled_in_clip(dst_rgb565, BAR_H, style, hdmi_state,
                                   usb_state, sessions, link_issue, contrast_mode,
                                   age_sec);
    s_clip_x0 = 0;
    s_clip_y0 = 0;
    s_clip_x1 = W;
    s_clip_y1 = H;
    s_fb_stride = W;
}

static void mac_face_render_in_clip(uint16_t *fb_rgb565,
                                    const jetkvm_screen_mac_telemetry_t *t)
{
    s_trace_peak_mode = (t->trace_scale_mode == 1U);

    int8_t hdmi_s = t->port_status_set ? t->hdmi_state : -1;
    int8_t usb_s = t->port_status_set ? t->usb_state : -1;
    int16_t sess = t->port_status_set ? t->sessions : -1;
    uint8_t issue = t->link_issue;
    if (issue == JETKVM_LINK_ISSUE_NONE && t->missing) {
        issue = JETKVM_LINK_ISSUE_OFFLINE;
    }
    bool show_port_bar = true;
    if (t->port_bar_mode == 2U) {
        show_port_bar = false;
    } else if (t->port_bar_mode == 1U) {
        show_port_bar = (issue != JETKVM_LINK_ISSUE_NONE) ||
                        (hdmi_s == 0) || (usb_s == 0) || (sess > 0);
    }

    bool used_modern_renderer = false;
    if (t->theme_id >= 2U && t->theme_id <= 7U) {
        jetkvm_screen_themed_face_render(fb_rgb565, t, show_port_bar);
        used_modern_renderer = true;
    } else if (jetkvm_is_network_face(t->layout)) {
        jetkvm_screen_network_face_render(fb_rgb565, t, show_port_bar);
        used_modern_renderer = true;
    } else if (jetkvm_is_bambu_face(t->layout) || jetkvm_is_unraid_face(t->layout)) {
        jetkvm_screen_homelab_face_render(fb_rgb565, t);
    } else {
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
    s_trace_peak_mode = false;

    if (show_port_bar) {
        port_bar_render_styled_in_clip(fb_rgb565, H, t->port_bar_style,
                                       hdmi_s, usb_s, sess, issue,
                                       t->contrast_mode, t->age_sec);
    } else if (!used_modern_renderer) {
        render_minimal_top_bar(fb_rgb565, t, issue);
    }
    jetkvm_fd_apply_contrast(fb_rgb565, 0, t->contrast_mode);
}

void jetkvm_screen_mac_face_render(uint16_t *fb_rgb565,
                                   const jetkvm_screen_mac_telemetry_t *t)
{
    if (fb_rgb565 == NULL || t == NULL) {
        return;
    }
    s_clip_x0 = 0;
    s_clip_y0 = 0;
    s_clip_x1 = W;
    s_clip_y1 = H;
    s_fb_stride = W;
    mac_face_render_in_clip(fb_rgb565, t);
}

void jetkvm_screen_mac_face_render_strip(uint16_t *dst_rgb565, int dst_stride_px,
                                         int clip_x0, int clip_y0,
                                         int clip_x1, int clip_y1,
                                         const jetkvm_screen_mac_telemetry_t *t)
{
    if (dst_rgb565 == NULL || dst_stride_px <= 0 || t == NULL) {
        return;
    }
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < 0) clip_y0 = 0;
    if (clip_x1 > W) clip_x1 = W;
    if (clip_y1 > H) clip_y1 = H;
    if (clip_x0 >= clip_x1 || clip_y0 >= clip_y1) {
        return;
    }
    s_clip_x0 = clip_x0;
    s_clip_y0 = clip_y0;
    s_clip_x1 = clip_x1;
    s_clip_y1 = clip_y1;
    s_fb_stride = dst_stride_px;
    mac_face_render_in_clip(dst_rgb565, t);
    s_clip_x0 = 0;
    s_clip_y0 = 0;
    s_clip_x1 = W;
    s_clip_y1 = H;
    s_fb_stride = W;
}
