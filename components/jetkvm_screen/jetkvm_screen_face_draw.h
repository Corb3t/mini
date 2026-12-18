#pragma once

#include "jetkvm_screen_mac_faces.h"

#ifdef JETKVM_MAC_FACES_HOST_TEST
#include "mac_faces_host_lvgl.h"
#else
#include "lvgl.h"
#include "ui/fonts.h"
#endif

LV_FONT_DECLARE(ui_font_font_bold20);
LV_FONT_DECLARE(ui_font_display_bold34);
LV_FONT_DECLARE(ui_font_display_bold46);

#define JETKVM_FD_WHITE 0xf6f9fcU
#define JETKVM_FD_MUTE  0xa1b1bfU
#define JETKVM_FD_INK   0x11151cU

typedef enum {
    JETKVM_FD_ICON_CPU = 0,
    JETKVM_FD_ICON_RAM = 1,
    JETKVM_FD_ICON_NET = 2,
    JETKVM_FD_ICON_DOWN = 3,
    JETKVM_FD_ICON_UP = 4,
    JETKVM_FD_ICON_MCP = 5,
    JETKVM_FD_ICON_OFFLINE = 6,
    JETKVM_FD_ICON_NOZZLE = 7,
    JETKVM_FD_ICON_BED = 8,
    JETKVM_FD_ICON_CHAMBER = 9,
    JETKVM_FD_ICON_LAYER = 10,
    JETKVM_FD_ICON_SPOOL = 11,
    JETKVM_FD_ICON_CLOCK = 12,
    JETKVM_FD_ICON_PRINT = 13,
    JETKVM_FD_ICON_WIFI = 14,
    JETKVM_FD_ICON_DOCKER = 15,
    JETKVM_FD_ICON_ARRAY = 16,
    JETKVM_FD_ICON_TOWER = 17,
    JETKVM_FD_ICON_ESPRESSO = 18,
    JETKVM_FD_ICON_HDMI = 19,
    JETKVM_FD_ICON_USB = 20,
    JETKVM_FD_ICON_ROUTER = 21,
    JETKVM_FD_ICON_ALERT = 22,
} jetkvm_fd_icon_t;

void jetkvm_fd_clear(uint16_t *fb, uint32_t hex);
void jetkvm_fd_vgrad(uint16_t *fb, int x, int y, int w, int h,
                     uint32_t top_hex, uint32_t bot_hex);
void jetkvm_fd_fill_rrect(uint16_t *fb, float x, float y, float w, float h,
                          float r, uint32_t hex, float opa);
void jetkvm_fd_stroke_rrect(uint16_t *fb, float x, float y, float w, float h,
                            float r, float sw, uint32_t hex, float opa);
void jetkvm_fd_grid(uint16_t *fb, int x, int y, int w, int h, int step,
                    uint32_t hex, float opa, bool dotted);
void jetkvm_fd_blit_i8_rgb565(uint16_t *fb, int dx, int dy, int dw, int dh,
                              const uint16_t *pal, const uint8_t *idx,
                              int sw, int sh, bool circular);
void jetkvm_fd_apply_contrast(uint16_t *fb, int y_start, uint8_t contrast_mode);
void jetkvm_fd_line(uint16_t *fb, float x0, float y0, float x1, float y1,
                    float width, uint32_t hex, float opa);
void jetkvm_fd_dashed_line(uint16_t *fb, float x0, float y0, float x1, float y1,
                           float width, uint32_t hex, float dash_len, float gap_len);
void jetkvm_fd_dot(uint16_t *fb, float cx, float cy, float r, uint32_t hex);
void jetkvm_fd_arc(uint16_t *fb, float cx, float cy, float radius, float stroke_w,
                   float start_deg, float sweep_deg, uint32_t hex);
void jetkvm_fd_ellipse(uint16_t *fb, float cx, float cy, float rx, float ry,
                       float stroke_w, uint32_t stroke_hex, bool has_fill, uint32_t fill_hex);
void jetkvm_fd_diamond(uint16_t *fb, float cx, float cy, float rx, float ry,
                       float stroke_w, uint32_t stroke_hex, bool has_fill, uint32_t fill_hex);
void jetkvm_fd_triangle(uint16_t *fb, float x0, float y0, float x1, float y1,
                        float x2, float y2, uint32_t hex);
void jetkvm_fd_text(uint16_t *fb, const lv_font_t *font, int x, int y_base,
                    const char *s, uint32_t hex, int align, int letter_space);
int jetkvm_fd_measure_text(const lv_font_t *font, const char *s, int letter_space);
void jetkvm_fd_fit_text(const lv_font_t *font, const char *src, int letter_space,
                        int max_px, char *dst, size_t cap);
void jetkvm_fd_meter(uint16_t *fb, float x, float y, float w, float h,
                     int val_pct, uint32_t color, uint32_t track,
                     int count, float gap);
void jetkvm_fd_trace(uint16_t *fb, const float *vals, int count,
                     float x, float y, float w, float h, float max_v,
                     uint32_t color, float sw, bool area, bool steps, bool end_dot);
void jetkvm_fd_icon(uint16_t *fb, jetkvm_fd_icon_t kind, float x, float y,
                    float size, uint32_t hex, float stroke);

void jetkvm_screen_homelab_face_render(uint16_t *fb_rgb565,
                                       const jetkvm_screen_mac_telemetry_t *t);
