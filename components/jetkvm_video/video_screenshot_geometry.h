/* Sizes and pixel work of jetkvm_video_screenshot() that need no hardware:
 * the PPA scale of a region, the JPEG encode size, the edge padding, the
 * fingerprint and the JPEG size fields. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define VIDEO_SCREENSHOT_MAX_WIDTH 1280U
#define VIDEO_SCREENSHOT_MAX_HEIGHT 720U
/* PPA SRM scales in 1/16 steps, and for YUV420 output the driver clears the
 * odd 1/16 bit: a usable scale is a whole number of eighths. */
#define VIDEO_SCREENSHOT_SCALE_STEPS 8U
/* The YUV420 JPEG MCU. The encoder reads whole MCUs with a row stride equal
 * to the encode width. */
#define VIDEO_SCREENSHOT_MCU 16U
#define VIDEO_SCREENSHOT_PICTURE_MAX_BYTES \
    ((size_t)VIDEO_SCREENSHOT_MAX_WIDTH * VIDEO_SCREENSHOT_MAX_HEIGHT * 3U / 2U)
#define VIDEO_SCREENSHOT_SETTLE_CELL 8U
#define VIDEO_SCREENSHOT_SETTLE_THRESHOLD 2U
#define VIDEO_SCREENSHOT_SETTLE_MAX_COLS \
    (VIDEO_SCREENSHOT_MAX_WIDTH / VIDEO_SCREENSHOT_SETTLE_CELL)
#define VIDEO_SCREENSHOT_SETTLE_MAX_ROWS \
    (VIDEO_SCREENSHOT_MAX_HEIGHT / VIDEO_SCREENSHOT_SETTLE_CELL)
#define VIDEO_SCREENSHOT_SETTLE_MAX_CELLS \
    (VIDEO_SCREENSHOT_SETTLE_MAX_COLS * VIDEO_SCREENSHOT_SETTLE_MAX_ROWS)

typedef struct {
    uint8_t y;
    uint8_t u;
    uint8_t v;
} video_screenshot_settle_cell_t;

_Static_assert(VIDEO_SCREENSHOT_MAX_WIDTH % VIDEO_SCREENSHOT_MCU == 0 &&
               VIDEO_SCREENSHOT_MAX_HEIGHT % VIDEO_SCREENSHOT_MCU == 0,
               "the largest encode size is the largest picture");

typedef struct {
    /* The source block of the PPA pass: even offsets and sizes. */
    uint16_t source_x;
    uint16_t source_y;
    uint16_t source_width;
    uint16_t source_height;
    uint8_t scale_eighths;
    /* The picture, also the size in the JPEG header: even. */
    uint16_t width;
    uint16_t height;
    /* The PPA output picture and the JPEG encode size: whole MCUs. */
    uint16_t encode_width;
    uint16_t encode_height;
} video_screenshot_plan_t;

static inline uint32_t video_screenshot_align_mcu(uint32_t value)
{
    return (value + VIDEO_SCREENSHOT_MCU - 1U) & ~(VIDEO_SCREENSHOT_MCU - 1U);
}

/* The largest scale that fits the source in 1280x720 without upscaling; 0
 * when none does. */
static inline uint32_t video_screenshot_scale(uint32_t width, uint32_t height)
{
    for (uint32_t eighths = VIDEO_SCREENSHOT_SCALE_STEPS; eighths > 0U;
         eighths--) {
        if (width * eighths / VIDEO_SCREENSHOT_SCALE_STEPS <=
                VIDEO_SCREENSHOT_MAX_WIDTH &&
            height * eighths / VIDEO_SCREENSHOT_SCALE_STEPS <=
                VIDEO_SCREENSHOT_MAX_HEIGHT) {
            return eighths;
        }
    }
    return 0U;
}

/* The PPA scales in blocks of 16 input pixels. With YUV420 output it never
 * completes an operation whose last, partial block scales to an odd or
 * fractional size, and a blocking call then waits forever. The source span
 * loses two pixels at its end until that block scales to a whole even size;
 * the scaled span is then even and fits the encode stride. */
static inline bool video_screenshot_fit(uint32_t *source, uint32_t eighths,
                                        uint32_t *picture, uint32_t *encode)
{
    while (*source >= 2U) {
        const uint32_t scaled = *source * eighths /
                                VIDEO_SCREENSHOT_SCALE_STEPS;
        *picture = scaled & ~1U;
        *encode = video_screenshot_align_mcu(*picture);
        if (*picture < 2U) {
            return false;
        }
        if (scaled <= *encode &&
            (*source % 16U) * eighths % 16U == 0U) {
            return true;
        }
        *source -= 2U;
    }
    return false;
}

/* A region of width 0 is the whole frame. False for a region outside the
 * frame or a frame that no scale fits. */
static inline bool video_screenshot_plan(uint16_t frame_width,
                                         uint16_t frame_height,
                                         uint16_t x, uint16_t y,
                                         uint16_t width, uint16_t height,
                                         video_screenshot_plan_t *plan)
{
    const uint32_t frame_right = frame_width & ~1U;
    const uint32_t frame_bottom = frame_height & ~1U;
    uint32_t left = 0U;
    uint32_t top = 0U;
    uint32_t right = frame_right;
    uint32_t bottom = frame_bottom;
    if (width != 0U) {
        if (height == 0U || (uint32_t)x + width > frame_width ||
            (uint32_t)y + height > frame_height) {
            return false;
        }
        left = x & ~1U;
        top = y & ~1U;
        right = ((uint32_t)x + width + 1U) & ~1U;
        bottom = ((uint32_t)y + height + 1U) & ~1U;
        right = right < frame_right ? right : frame_right;
        bottom = bottom < frame_bottom ? bottom : frame_bottom;
    }
    if (right < left + 2U || bottom < top + 2U) {
        return false;
    }
    uint32_t source_width = right - left;
    uint32_t source_height = bottom - top;
    const uint32_t eighths = video_screenshot_scale(source_width,
                                                    source_height);
    uint32_t picture_width = 0U;
    uint32_t picture_height = 0U;
    uint32_t encode_width = 0U;
    uint32_t encode_height = 0U;
    if (eighths == 0U ||
        !video_screenshot_fit(&source_width, eighths, &picture_width,
                              &encode_width) ||
        !video_screenshot_fit(&source_height, eighths, &picture_height,
                              &encode_height)) {
        return false;
    }
    *plan = (video_screenshot_plan_t) {
        .source_x = (uint16_t)left,
        .source_y = (uint16_t)top,
        .source_width = (uint16_t)source_width,
        .source_height = (uint16_t)source_height,
        .scale_eighths = (uint8_t)eighths,
        .width = (uint16_t)picture_width,
        .height = (uint16_t)picture_height,
        .encode_width = (uint16_t)encode_width,
        .encode_height = (uint16_t)encode_height,
    };
    return true;
}

/* O_UYY_E_VYY: a line has 3 bytes per pixel pair, one chroma byte (U and V
 * lines alternate) and two luma bytes. The encoder reads the encode size, so
 * the columns and lines past the picture repeat its edge; stale memory there
 * would bleed into the edge blocks. */
static inline void video_screenshot_pad(uint8_t *pixels, uint32_t width,
                                        uint32_t height,
                                        uint32_t encode_width,
                                        uint32_t encode_height)
{
    const size_t line = (size_t)encode_width * 3U / 2U;
    const size_t edge = ((size_t)width / 2U - 1U) * 3U;
    for (uint32_t row = 0U; row < height; row++) {
        uint8_t *bytes = pixels + (size_t)row * line;
        for (size_t at = edge + 3U; at < line; at += 3U) {
            bytes[at] = bytes[edge];
            bytes[at + 1U] = bytes[edge + 2U];
            bytes[at + 2U] = bytes[edge + 2U];
        }
    }
    for (uint32_t row = height; row < encode_height; row++) {
        memcpy(pixels + (size_t)row * line,
               pixels + (size_t)(height - 2U + (row & 1U)) * line, line);
    }
}

/* Every step is a bijection of the state, so two pictures that differ in
 * one word always differ in the result. Padding is not hashed. */
static inline uint32_t video_screenshot_fingerprint(const uint8_t *pixels,
                                                    uint32_t width,
                                                    uint32_t height,
                                                    uint32_t encode_width)
{
    const size_t line = (size_t)encode_width * 3U / 2U;
    const size_t used = (size_t)width * 3U / 2U;
    uint32_t hash = 2166136261U;
    for (uint32_t row = 0U; row < height; row++) {
        const uint8_t *bytes = (const uint8_t *)__builtin_assume_aligned(
            pixels + (size_t)row * line, 4);
        size_t at = 0U;
        for (; at + 4U <= used; at += 4U) {
            uint32_t word;
            memcpy(&word, bytes + at, sizeof(word));
            hash = (hash ^ word) * 16777619U;
        }
        for (; at < used; at++) {
            hash = (hash ^ bytes[at]) * 16777619U;
        }
    }
    hash ^= hash >> 16;
    hash *= 0x85ebca6bU;
    hash ^= hash >> 13;
    hash *= 0xc2b2ae35U;
    hash ^= hash >> 16;
    return hash;
}

static inline bool video_screenshot_settle_compare_and_update(
    const uint8_t *pixels, uint32_t width, uint32_t height,
    uint32_t encode_width, video_screenshot_settle_cell_t *cells, bool compare)
{
    const size_t line = (size_t)encode_width * 3U / 2U;
    const uint32_t cols =
        (width + VIDEO_SCREENSHOT_SETTLE_CELL - 1U) / VIDEO_SCREENSHOT_SETTLE_CELL;
    const uint32_t rows =
        (height + VIDEO_SCREENSHOT_SETTLE_CELL - 1U) / VIDEO_SCREENSHOT_SETTLE_CELL;
    bool changed = false;
    for (uint32_t cy = 0U; cy < rows; cy++) {
        const uint32_t y0 = cy * VIDEO_SCREENSHOT_SETTLE_CELL;
        uint32_t y1 = y0 + VIDEO_SCREENSHOT_SETTLE_CELL;
        if (y1 > height) {
            y1 = height;
        }
        const uint32_t h_px = y1 - y0;
        const uint32_t half_h = h_px / 2U;
        for (uint32_t cx = 0U; cx < cols; cx++) {
            const uint32_t x0 = cx * VIDEO_SCREENSHOT_SETTLE_CELL;
            uint32_t x1 = x0 + VIDEO_SCREENSHOT_SETTLE_CELL;
            if (x1 > width) {
                x1 = width;
            }
            const uint32_t w_px = x1 - x0;
            const uint32_t p0 = x0 / 2U;
            const uint32_t p1 = x1 / 2U;
            uint32_t y_sum = 0U;
            uint32_t c0_sum = 0U;
            uint32_t c1_sum = 0U;
            for (uint32_t r = y0; r < y1; r++) {
                const uint8_t *row_ptr = pixels + (size_t)r * line;
                uint32_t *c_dst = (r & 1U) == 0U ? &c0_sum : &c1_sum;
                for (uint32_t p = p0; p < p1; p++) {
                    const size_t off = (size_t)p * 3U;
                    *c_dst += row_ptr[off];
                    y_sum += row_ptr[off + 1U];
                    y_sum += row_ptr[off + 2U];
                }
            }
            const uint32_t n_y = w_px * h_px;
            const uint32_t n_c = (p1 - p0) * half_h;
            const uint8_t mean_y = (uint8_t)((y_sum + n_y / 2U) / n_y);
            const uint8_t mean_v = (uint8_t)((c0_sum + n_c / 2U) / n_c);
            const uint8_t mean_u = (uint8_t)((c1_sum + n_c / 2U) / n_c);
            video_screenshot_settle_cell_t *cell =
                &cells[(size_t)cy * cols + cx];
            if (compare) {
                const int dy = (int)mean_y - (int)cell->y;
                const int du = (int)mean_u - (int)cell->u;
                const int dv = (int)mean_v - (int)cell->v;
                if (dy > (int)VIDEO_SCREENSHOT_SETTLE_THRESHOLD ||
                    dy < -(int)VIDEO_SCREENSHOT_SETTLE_THRESHOLD ||
                    du > (int)VIDEO_SCREENSHOT_SETTLE_THRESHOLD ||
                    du < -(int)VIDEO_SCREENSHOT_SETTLE_THRESHOLD ||
                    dv > (int)VIDEO_SCREENSHOT_SETTLE_THRESHOLD ||
                    dv < -(int)VIDEO_SCREENSHOT_SETTLE_THRESHOLD) {
                    changed = true;
                }
            }
            cell->y = mean_y;
            cell->u = mean_u;
            cell->v = mean_v;
        }
    }
    return compare && !changed;
}

/* The encoder writes the encode size into SOF0. With the picture size there,
 * decoders drop the padding of the edge MCUs. Returns the header length (the
 * end of the SOS segment), 0 when the header has no SOF0 before SOS. */
static inline size_t video_screenshot_jpeg_set_size(uint8_t *jpeg,
                                                    size_t size,
                                                    uint16_t width,
                                                    uint16_t height)
{
    if (size < 4U || jpeg[0] != 0xffU || jpeg[1] != 0xd8U) {
        return 0U;
    }
    bool sized = false;
    size_t at = 2U;
    while (at + 4U <= size && jpeg[at] == 0xffU) {
        const uint8_t marker = jpeg[at + 1U];
        const size_t length = ((size_t)jpeg[at + 2U] << 8) | jpeg[at + 3U];
        if (length < 2U || at + 2U + length > size) {
            return 0U;
        }
        if (marker == 0xc0U) {
            if (length < 8U) {
                return 0U;
            }
            jpeg[at + 5U] = (uint8_t)(height >> 8);
            jpeg[at + 6U] = (uint8_t)height;
            jpeg[at + 7U] = (uint8_t)(width >> 8);
            jpeg[at + 8U] = (uint8_t)width;
            sized = true;
        }
        at += 2U + length;
        if (marker == 0xdaU) {
            return sized ? at : 0U;
        }
    }
    return 0U;
}
