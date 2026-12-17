#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LVGL_VERSION_MAJOR 9
#define LVGL_VERSION_MINOR 0
#define LV_VERSION_CHECK(x, y, z) ((x) <= 9)
#define LV_ATTRIBUTE_LARGE_CONST
#define LV_FONT_SUBPX_NONE 0
#define LV_FONT_DECLARE(font_name) extern const lv_font_t font_name;

typedef enum {
    LV_FONT_FMT_TXT_CMAP_FORMAT0_FULL = 0,
    LV_FONT_FMT_TXT_CMAP_SPARSE_FULL = 1,
    LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY = 2,
    LV_FONT_FMT_TXT_CMAP_SPARSE_TINY = 3,
} lv_font_fmt_txt_cmap_type_t;

typedef struct {
    uint32_t bitmap_index;
    uint32_t adv_w;
    uint16_t box_w;
    uint16_t box_h;
    int16_t ofs_x;
    int16_t ofs_y;
} lv_font_fmt_txt_glyph_dsc_t;

typedef struct {
    uint32_t range_start;
    uint16_t range_length;
    uint16_t glyph_id_start;
    const uint16_t *unicode_list;
    const void *glyph_id_ofs_list;
    uint16_t list_length;
    uint8_t type;
} lv_font_fmt_txt_cmap_t;

typedef struct {
    const void *glyph_ids;
    const int8_t *values;
    uint32_t pair_cnt : 30;
    uint32_t glyph_ids_size : 2;
} lv_font_fmt_txt_kern_pair_t;

typedef struct {
    uint32_t last_letter;
    uint32_t last_glyph_id;
} lv_font_fmt_txt_glyph_cache_t;

typedef struct {
    const uint8_t *glyph_bitmap;
    const lv_font_fmt_txt_glyph_dsc_t *glyph_dsc;
    const lv_font_fmt_txt_cmap_t *cmaps;
    const void *kern_dsc;
    uint16_t kern_scale;
    uint16_t cmap_num;
    uint16_t bpp;
    uint16_t kern_classes;
    uint16_t bitmap_format;
    lv_font_fmt_txt_glyph_cache_t *cache;
} lv_font_fmt_txt_dsc_t;

typedef struct _lv_font_t {
    void *get_glyph_dsc;
    void *get_glyph_bitmap;
    int32_t line_height;
    int32_t base_line;
    uint8_t subpx;
    int8_t underline_position;
    int8_t underline_thickness;
    const void *dsc;
} lv_font_t;

static void *const lv_font_get_glyph_dsc_fmt_txt = NULL;
static void *const lv_font_get_bitmap_fmt_txt = NULL;

LV_FONT_DECLARE(ui_font_font_book16);
LV_FONT_DECLARE(ui_font_font_book18);
LV_FONT_DECLARE(ui_font_font_book20);
LV_FONT_DECLARE(ui_font_font_bold20);
LV_FONT_DECLARE(ui_font_font_book24);
LV_FONT_DECLARE(ui_font_font_bold30);
LV_FONT_DECLARE(ui_font_display_bold34);
LV_FONT_DECLARE(ui_font_display_bold46);
