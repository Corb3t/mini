/*
 * SPDX-FileCopyrightText: 2026
 * SPDX-License-Identifier: MIT
 */

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "driver/jpeg_encode.h"
#include "driver/ppa.h"
#include "esp_attr.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_private/esp_cache_private.h"
#include "esp_timer.h"

#include "dma_cache_fastpath.h"
#include "jetkvm_memory_policy.h"
#include "jetkvm_video.h"
#include "video_screenshot.h"
#include "video_screenshot_geometry.h"

#define SCREENSHOT_OWNER "screenshot"
#define SCREENSHOT_DEMAND_US (INT64_C(30) * 1000 * 1000)
#define SCREENSHOT_FRAMES_FLOWING_MS 1000U
#define SCREENSHOT_WAIT_SLICE_MS 100U
#define SCREENSHOT_JPEG_QUALITY 80U
#define SCREENSHOT_JPEG_RETRY_QUALITY 50U
#define SCREENSHOT_JPEG_MAX_BYTES (512U * 1024U)
#define SCREENSHOT_JPEG_HEADER_BYTES (4U * 1024U)
#define SCREENSHOT_JPEG_TIMEOUT_MS 500

_Static_assert(JETKVM_VIDEO_SCREENSHOT_MAX_WIDTH == VIDEO_SCREENSHOT_MAX_WIDTH &&
                   JETKVM_VIDEO_SCREENSHOT_MAX_HEIGHT ==
                       VIDEO_SCREENSHOT_MAX_HEIGHT,
               "the largest screenshot of both sources");

static const char *TAG = "screenshot";

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
/* Under s_lock. */
static struct {
    int64_t demand_until_us;
    bool wanted;
    bool frame_ready;
    video_screenshot_frame_t frame;
} s_handoff;
static uint32_t s_owned_frames;
static TickType_t s_last_frame_tick;

static uint32_t s_init_state;
static uint32_t s_pauses;
static jetkvm_video_guest_screenshot_t s_guest_screenshot;
static StaticSemaphore_t s_call_mutex_storage;
static StaticSemaphore_t s_frame_signal_storage;
static SemaphoreHandle_t s_call_mutex;
static SemaphoreHandle_t s_frame_signal;
/* Under s_call_mutex. */
static ppa_client_handle_t s_ppa;
static jpeg_encoder_handle_t s_jpeg;

#if CONFIG_JETKVM_DIAG_SCREENSHOT_PAIR_DIFF
static struct {
    uint8_t *buffers[2];
    size_t capacity;
    int8_t active_slot;
    bool check_cache;
    jetkvm_video_diag_pair_meta_t meta;
} s_diag_pair = {
    .active_slot = -1,
};

static void diag_pair_free_locked(void)
{
    for (size_t i = 0; i < 2U; i++) {
        heap_caps_free(s_diag_pair.buffers[i]);
        s_diag_pair.buffers[i] = NULL;
    }
    s_diag_pair.capacity = 0U;
    s_diag_pair.active_slot = -1;
    s_diag_pair.check_cache = false;
    memset(&s_diag_pair.meta, 0, sizeof(s_diag_pair.meta));
}
#endif

bool video_screenshot_offer(const video_screenshot_frame_t *frame)
{
    __atomic_store_n(&s_last_frame_tick, xTaskGetTickCount(),
                     __ATOMIC_RELAXED);
    if (!__atomic_load_n(&s_handoff.wanted, __ATOMIC_ACQUIRE)) {
        return false;
    }
    bool taken = false;
    portENTER_CRITICAL(&s_lock);
    if (s_handoff.wanted && !s_handoff.frame_ready) {
        s_handoff.frame = *frame;
        s_handoff.frame_ready = true;
        s_handoff.wanted = false;
        __atomic_fetch_add(&s_owned_frames, 1U, __ATOMIC_ACQ_REL);
        taken = true;
    }
    portEXIT_CRITICAL(&s_lock);
    if (taken) {
        xSemaphoreGive(s_frame_signal);
    }
    return taken;
}

static bool screenshot_claim(video_screenshot_frame_t *frame)
{
    bool claimed = false;
    portENTER_CRITICAL(&s_lock);
    if (s_handoff.frame_ready) {
        *frame = s_handoff.frame;
        s_handoff.frame_ready = false;
        claimed = true;
    }
    portEXIT_CRITICAL(&s_lock);
    return claimed;
}

static void screenshot_return_frame(const video_screenshot_frame_t *frame)
{
    /* A PPA window that is not the whole registered buffer passes its cache
     * sync to IDF and leaves the buffer out of the fast path; the next CSI
     * and H.264 syncs of it would all be real ones. */
    dma_cache_fastpath_stats_t stats;
    if (dma_cache_fastpath_is_enabled() &&
        dma_cache_fastpath_get_stats(frame->fastpath, &stats) == ESP_OK &&
        stats.state != DMA_CACHE_FASTPATH_STATE_DEVICE_EXCLUSIVE) {
        esp_err_t error = dma_cache_fastpath_device_rearm(frame->fastpath);
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "capture buffer %d fast path rearm failed: %s",
                     frame->buffer_index, esp_err_to_name(error));
        }
    }
    frame->release(frame->release_arg, frame->buffer_index);
}

static void screenshot_release(const video_screenshot_frame_t *frame)
{
    screenshot_return_frame(frame);
    __atomic_fetch_sub(&s_owned_frames, 1U, __ATOMIC_ACQ_REL);
}

esp_err_t video_screenshot_drain(uint32_t timeout_ms)
{
    video_screenshot_frame_t frame;
    if (screenshot_claim(&frame)) {
        screenshot_release(&frame);
    }
    const int64_t deadline_us = esp_timer_get_time() +
                                (int64_t)timeout_ms * 1000;
    while (__atomic_load_n(&s_owned_frames, __ATOMIC_ACQUIRE) != 0U) {
        if (esp_timer_get_time() >= deadline_us) {
            ESP_LOGE(TAG, "drain timeout: a screenshot holds a capture buffer");
            return ESP_ERR_TIMEOUT;
        }
        /* A whole tick: the screenshot caller can have a lower priority. */
        vTaskDelay(1);
    }
    return ESP_OK;
}

bool video_screenshot_demand_active(void)
{
    portENTER_CRITICAL(&s_lock);
    const int64_t until_us = s_handoff.demand_until_us;
    portEXIT_CRITICAL(&s_lock);
    return esp_timer_get_time() < until_us;
}

static void screenshot_demand_extend(void)
{
    const int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    const bool started = now_us >= s_handoff.demand_until_us;
    s_handoff.demand_until_us = now_us + SCREENSHOT_DEMAND_US;
    portEXIT_CRITICAL(&s_lock);
    if (started) {
        ESP_LOGI(TAG, "demand: capture held for %" PRId64 " s",
                 SCREENSHOT_DEMAND_US / 1000000);
    }
}

static void screenshot_init(void)
{
    uint32_t expected = 0U;
    if (__atomic_compare_exchange_n(&s_init_state, &expected, 1U, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        s_call_mutex = xSemaphoreCreateMutexStatic(&s_call_mutex_storage);
        s_frame_signal = xSemaphoreCreateBinaryStatic(&s_frame_signal_storage);
        __atomic_store_n(&s_init_state, 2U, __ATOMIC_RELEASE);
        return;
    }
    while (__atomic_load_n(&s_init_state, __ATOMIC_ACQUIRE) != 2U) {
        vTaskDelay(1);
    }
}

/* Rounds *bytes up to whole cache lines, which a DMA output buffer needs.
 * No wait for memory: the caller holds a capture buffer, and a capture
 * teardown waits for that buffer. */
static void *screenshot_alloc(size_t *bytes, uint32_t caps)
{
    size_t alignment = 0;
    if (esp_cache_get_alignment(caps, &alignment) != ESP_OK ||
        alignment == 0U) {
        return NULL;
    }
    *bytes = (*bytes + alignment - 1U) & ~(alignment - 1U);
    jetkvm_memory_policy_reservation_t reservation = {0};
    if (!jetkvm_memory_policy_reserve_psram(SCREENSHOT_OWNER, *bytes,
                                            &reservation)) {
        return NULL;
    }
    void *memory = heap_caps_aligned_alloc(alignment, *bytes, caps);
    jetkvm_memory_policy_release(&reservation);
    return memory;
}

static jetkvm_video_screenshot_result_t screenshot_wait_frame(
    uint32_t timeout_ms, video_screenshot_frame_t *frame)
{
    const TickType_t start = xTaskGetTickCount();
    const TickType_t last_frame = __atomic_load_n(&s_last_frame_tick,
                                                  __ATOMIC_RELAXED);
    if ((last_frame == 0U ||
         start - last_frame > pdMS_TO_TICKS(SCREENSHOT_FRAMES_FLOWING_MS)) &&
        timeout_ms < JETKVM_VIDEO_SCREENSHOT_COLD_START_MS) {
        timeout_ms = JETKVM_VIDEO_SCREENSHOT_COLD_START_MS;
    }
    const TickType_t wait = pdMS_TO_TICKS(timeout_ms);
    (void)xSemaphoreTake(s_frame_signal, 0);
    portENTER_CRITICAL(&s_lock);
    s_handoff.wanted = true;
    portEXIT_CRITICAL(&s_lock);

    jetkvm_video_screenshot_result_t result =
        JETKVM_VIDEO_SCREENSHOT_NO_SIGNAL;
    for (;;) {
        if (screenshot_claim(frame)) {
            return JETKVM_VIDEO_SCREENSHOT_OK;
        }
        if (jetkvm_video_guest_owns_display()) {
            result = JETKVM_VIDEO_SCREENSHOT_GUEST_SWITCHING;
            break;
        }
        if (jetkvm_video_capture_suspended()) {
            result = JETKVM_VIDEO_SCREENSHOT_SUSPENDED;
            break;
        }
        if (__atomic_load_n(&s_pauses, __ATOMIC_ACQUIRE) != 0U) {
            result = JETKVM_VIDEO_SCREENSHOT_SESSION_START;
            break;
        }
        const TickType_t elapsed = xTaskGetTickCount() - start;
        if (elapsed >= wait) {
            break;
        }
        TickType_t slice = wait - elapsed;
        if (slice > pdMS_TO_TICKS(SCREENSHOT_WAIT_SLICE_MS)) {
            slice = pdMS_TO_TICKS(SCREENSHOT_WAIT_SLICE_MS);
        }
        (void)xSemaphoreTake(s_frame_signal, slice > 0U ? slice : 1U);
    }

    portENTER_CRITICAL(&s_lock);
    s_handoff.wanted = false;
    portEXIT_CRITICAL(&s_lock);
    if (screenshot_claim(frame)) {
        if (result == JETKVM_VIDEO_SCREENSHOT_NO_SIGNAL) {
            return JETKVM_VIDEO_SCREENSHOT_OK;
        }
        screenshot_release(frame);
    }
    return result;
}

static esp_err_t screenshot_scale(const video_screenshot_frame_t *frame,
                                  const video_screenshot_plan_t *plan,
                                  uint8_t *picture, size_t picture_bytes)
{
    if (s_ppa == NULL) {
        const ppa_client_config_t config = {
            .oper_type = PPA_OPERATION_SRM,
            .max_pending_trans_num = 1,
            /* The burst of the LCD preview: short enough that the H.264
             * encoder's PSRAM reads do not stall behind it. */
            .data_burst_length = PPA_DATA_BURST_LENGTH_64,
        };
        esp_err_t error = ppa_register_client(&config, &s_ppa);
        if (error != ESP_OK) {
            return error;
        }
    }
    const float scale = (float)plan->scale_eighths /
                        (float)VIDEO_SCREENSHOT_SCALE_STEPS;
    /* The input range and standard are the LCD preview's. The output is the
     * full-range BT.601 YCbCr of JFIF, which the JPEG header declares. */
    const ppa_srm_oper_config_t operation = {
        .in = {
            .buffer = frame->pixels,
            .pic_w = frame->width,
            .pic_h = frame->height,
            .block_w = plan->source_width,
            .block_h = plan->source_height,
            .block_offset_x = plan->source_x,
            .block_offset_y = plan->source_y,
            .srm_cm = PPA_SRM_COLOR_MODE_YUV420,
            .yuv_range = PPA_COLOR_RANGE_LIMIT,
            .yuv_std = PPA_COLOR_CONV_STD_RGB_YUV_BT709,
        },
        .out = {
            .buffer = picture,
            .buffer_size = picture_bytes,
            .pic_w = plan->encode_width,
            .pic_h = plan->encode_height,
            .block_offset_x = 0,
            .block_offset_y = 0,
            .srm_cm = PPA_SRM_COLOR_MODE_YUV420,
            .yuv_range = PPA_COLOR_RANGE_FULL,
            .yuv_std = PPA_COLOR_CONV_STD_RGB_YUV_BT601,
        },
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_0,
        .scale_x = scale,
        .scale_y = scale,
        .mirror_x = false,
        .mirror_y = false,
        .rgb_swap = false,
        .byte_swap = false,
        .alpha_update_mode = PPA_ALPHA_NO_CHANGE,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    return ppa_do_scale_rotate_mirror(s_ppa, &operation);
}

static jetkvm_video_screenshot_result_t screenshot_encode(
    const video_screenshot_plan_t *plan, uint8_t *picture,
    jetkvm_video_screenshot_t *screenshot, uint32_t *quality)
{
    if (s_jpeg == NULL) {
        const jpeg_encode_engine_cfg_t config = {
            .timeout_ms = SCREENSHOT_JPEG_TIMEOUT_MS,
        };
        esp_err_t error = jpeg_new_encoder_engine(&config, &s_jpeg);
        if (error != ESP_OK) {
            s_jpeg = NULL;
            ESP_LOGE(TAG, "JPEG encoder unavailable: %s",
                     esp_err_to_name(error));
            return error == ESP_ERR_NO_MEM ? JETKVM_VIDEO_SCREENSHOT_NO_MEMORY :
                                             JETKVM_VIDEO_SCREENSHOT_FAILED;
        }
    }
    const size_t raw_bytes = (size_t)plan->encode_width *
                             plan->encode_height * 3U / 2U;
    size_t capacity = raw_bytes + SCREENSHOT_JPEG_HEADER_BYTES;
    if (capacity > SCREENSHOT_JPEG_MAX_BYTES) {
        capacity = SCREENSHOT_JPEG_MAX_BYTES;
    }
    uint8_t *jpeg = screenshot_alloc(&capacity, MALLOC_CAP_SPIRAM);
    if (jpeg == NULL) {
        return JETKVM_VIDEO_SCREENSHOT_NO_MEMORY;
    }

    const uint32_t qualities[] = {SCREENSHOT_JPEG_QUALITY,
                                  SCREENSHOT_JPEG_RETRY_QUALITY};
    uint32_t jpeg_size = 0;
    esp_err_t error = ESP_FAIL;
    for (size_t i = 0; i < sizeof(qualities) / sizeof(qualities[0]); i++) {
        /* The driver writes the header with the CPU and the payload with
         * DMA after it, and invalidates the payload only once DMA is done.
         * A dirty line of this memory's last owner, evicted meanwhile, would
         * overwrite DMA output. */
        error = esp_cache_msync(jpeg, capacity,
                                ESP_CACHE_MSYNC_FLAG_DIR_C2M |
                                ESP_CACHE_MSYNC_FLAG_INVALIDATE);
        if (error != ESP_OK) {
            break;
        }
        const jpeg_encode_cfg_t config = {
            .width = plan->encode_width,
            .height = plan->encode_height,
            .src_type = JPEG_ENCODE_IN_FORMAT_YUV420,
            .sub_sample = JPEG_DOWN_SAMPLING_YUV420,
            .image_quality = qualities[i],
        };
        *quality = qualities[i];
        error = jpeg_encoder_process(s_jpeg, &config, picture,
                                     (uint32_t)raw_bytes, jpeg,
                                     (uint32_t)capacity, &jpeg_size);
        /* ESP_ERR_INVALID_STATE: the output did not fit. */
        if (error != ESP_ERR_INVALID_STATE) {
            break;
        }
    }
    size_t header = error == ESP_OK ?
        video_screenshot_jpeg_set_size(jpeg, jpeg_size, plan->width,
                                       plan->height) : 0U;
    if (header == 0U) {
        ESP_LOGE(TAG, "JPEG encode %ux%u failed: %s",
                 plan->encode_width, plan->encode_height,
                 error == ESP_OK ? "no SOF0" : esp_err_to_name(error));
        heap_caps_free(jpeg);
        return JETKVM_VIDEO_SCREENSHOT_FAILED;
    }
    /* The header was written by the CPU; a DMA reader of the buffer must
     * see it. */
    (void)esp_cache_msync(jpeg, header, ESP_CACHE_MSYNC_FLAG_DIR_C2M |
                                        ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    screenshot->jpeg = jpeg;
    screenshot->jpeg_size = jpeg_size;
    return JETKVM_VIDEO_SCREENSHOT_OK;
}

static jetkvm_video_screenshot_result_t screenshot_finish(
    const jetkvm_video_screenshot_request_t *request,
    jetkvm_video_screenshot_t *screenshot,
    const video_screenshot_plan_t *plan, uint8_t *picture,
    uint32_t *quality)
{
    if (request->fingerprint_only) {
        screenshot->fingerprint = video_screenshot_fingerprint(
            picture, plan->width, plan->height, plan->encode_width);
        if (!request->jpeg_if_unchanged ||
            screenshot->fingerprint != request->unchanged_fingerprint) {
            return JETKVM_VIDEO_SCREENSHOT_OK;
        }
    }
    if (__atomic_load_n(&s_pauses, __ATOMIC_ACQUIRE) != 0U) {
        return JETKVM_VIDEO_SCREENSHOT_SESSION_START;
    }
    video_screenshot_pad(picture, plan->width, plan->height,
                         plan->encode_width, plan->encode_height);
    return screenshot_encode(plan, picture, screenshot, quality);
}

static jetkvm_video_screenshot_result_t screenshot_capture(
    const jetkvm_video_screenshot_request_t *request,
    jetkvm_video_screenshot_t *screenshot)
{
    const int64_t wait_start_us = esp_timer_get_time();
    video_screenshot_frame_t frame;
    jetkvm_video_screenshot_result_t result =
        screenshot_wait_frame(request->timeout_ms, &frame);
    if (result != JETKVM_VIDEO_SCREENSHOT_OK) {
        return result;
    }
    const int64_t frame_us = esp_timer_get_time();
    screenshot->source_width = frame.width;
    screenshot->source_height = frame.height;
    video_screenshot_plan_t view;
    if (!video_screenshot_plan(frame.width, frame.height, 0, 0, 0, 0, &view)) {
        screenshot_release(&frame);
        ESP_LOGE(TAG, "no screenshot size for %ux%u", frame.width,
                 frame.height);
        return JETKVM_VIDEO_SCREENSHOT_FAILED;
    }
    screenshot->width = view.width;
    screenshot->height = view.height;
    screenshot->shown_width = view.source_width;
    screenshot->shown_height = view.source_height;
    if (request->sizes_only) {
        screenshot_release(&frame);
        return JETKVM_VIDEO_SCREENSHOT_OK;
    }
    video_screenshot_plan_t plan = view;
    if (request->crop_width != 0U &&
        !video_screenshot_plan(frame.width, frame.height, request->crop_x,
                               request->crop_y, request->crop_width,
                               request->crop_height, &plan)) {
        screenshot_release(&frame);
        return JETKVM_VIDEO_SCREENSHOT_INVALID_REGION;
    }
    screenshot->jpeg_width = plan.width;
    screenshot->jpeg_height = plan.height;

    size_t picture_bytes = (size_t)plan.encode_width * plan.encode_height *
                           3U / 2U;
    size_t alignment = 0;
    if (esp_cache_get_alignment(MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA,
                                &alignment) != ESP_OK || alignment == 0U) {
        screenshot_release(&frame);
        return JETKVM_VIDEO_SCREENSHOT_FAILED;
    }
    picture_bytes = (picture_bytes + alignment - 1U) & ~(alignment - 1U);
    const size_t lead =
        (alignment - (uintptr_t)frame.scratch % alignment) % alignment;
    uint8_t *heap_picture = NULL;
    uint8_t *picture = frame.scratch + lead;
    if (frame.scratch_bytes < lead + picture_bytes) {
        heap_picture = screenshot_alloc(&picture_bytes,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA);
        picture = heap_picture;
        if (picture == NULL) {
            screenshot_release(&frame);
            return JETKVM_VIDEO_SCREENSHOT_NO_MEMORY;
        }
    }
    uint32_t quality = 0;
#if CONFIG_JETKVM_DIAG_SCREENSHOT_PAIR_DIFF
    const int8_t diag_slot = s_diag_pair.active_slot;
    const bool diag_active = (diag_slot == 0 || diag_slot == 1) &&
                             s_diag_pair.buffers[diag_slot] != NULL;
    jetkvm_video_diag_probe_t *diag_probe =
        diag_active ? &s_diag_pair.meta.probes[diag_slot] : NULL;
    if (diag_probe != NULL) {
        memset(diag_probe, 0, sizeof(*diag_probe));
        diag_probe->buffer_index = frame.buffer_index;
        diag_probe->scratch_in_buffer = frame.scratch_in_buffer;
        diag_probe->heap_picture = heap_picture != NULL;
        diag_probe->pixels_addr = (uintptr_t)frame.pixels;
        diag_probe->scratch_addr = (uintptr_t)frame.scratch;
        diag_probe->picture_addr = (uintptr_t)picture;
        diag_probe->picture_alloc_bytes = picture_bytes;
        diag_probe->wait_us = frame_us - wait_start_us;
        diag_probe->at_offer = frame.offer_ring;
        if (frame.sample_ring != NULL) {
            frame.sample_ring(frame.release_arg, frame.buffer_index,
                              &diag_probe->before_scale);
        }
        dma_cache_fastpath_stats_t fp_stats = {0};
        if (dma_cache_fastpath_get_stats(frame.fastpath, &fp_stats) == ESP_OK) {
            diag_probe->fastpath_state_before = (uint32_t)fp_stats.state;
            diag_probe->fastpath_passthrough_before = fp_stats.passthrough_calls;
            diag_probe->fastpath_overlap_before =
                fp_stats.unexpected_overlap_calls;
        }
        dma_cache_fastpath_global_stats_t g_stats = {0};
        dma_cache_fastpath_get_global_stats(&g_stats);
        diag_probe->global_overlap_before = g_stats.unexpected_overlap_calls;
    }
    const int64_t scale_start_us = esp_timer_get_time();
#endif
    const esp_err_t error = screenshot_scale(&frame, &plan, picture,
                                             picture_bytes);
#if CONFIG_JETKVM_DIAG_SCREENSHOT_PAIR_DIFF
    if (diag_probe != NULL) {
        diag_probe->scale_us = esp_timer_get_time() - scale_start_us;
        if (frame.sample_ring != NULL) {
            frame.sample_ring(frame.release_arg, frame.buffer_index,
                              &diag_probe->after_scale);
        }
        dma_cache_fastpath_stats_t fp_stats = {0};
        if (dma_cache_fastpath_get_stats(frame.fastpath, &fp_stats) == ESP_OK) {
            diag_probe->fastpath_state_after = (uint32_t)fp_stats.state;
            diag_probe->fastpath_passthrough_after = fp_stats.passthrough_calls;
            diag_probe->fastpath_overlap_after =
                fp_stats.unexpected_overlap_calls;
        }
        dma_cache_fastpath_global_stats_t g_stats = {0};
        dma_cache_fastpath_get_global_stats(&g_stats);
        diag_probe->global_overlap_after = g_stats.unexpected_overlap_calls;
    }
#endif
    /* At 1080p30 the capture ring has no buffer to spare: capture drops a
     * frame in each frame period in which the screenshot holds one. The
     * buffer goes back before the fingerprint and the JPEG encode unless
     * the picture is in it. */
    const bool picture_in_buffer = heap_picture == NULL &&
                                   frame.scratch_in_buffer;
    if (!picture_in_buffer) {
        screenshot_return_frame(&frame);
    }
    const int64_t held_us = esp_timer_get_time() - frame_us;
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "PPA scale %ux%u+%u+%u -> %ux%u failed: %s",
                 plan.source_width, plan.source_height, plan.source_x,
                 plan.source_y, plan.width, plan.height,
                 esp_err_to_name(error));
        result = error == ESP_ERR_NO_MEM ?
            JETKVM_VIDEO_SCREENSHOT_NO_MEMORY :
            JETKVM_VIDEO_SCREENSHOT_FAILED;
    } else {
        result = screenshot_finish(request, screenshot, &plan, picture,
                                   &quality);
#if CONFIG_JETKVM_DIAG_SCREENSHOT_PAIR_DIFF
        if (diag_probe != NULL && result == JETKVM_VIDEO_SCREENSHOT_OK) {
            const size_t raw_bytes = (size_t)plan.encode_width *
                                     plan.encode_height * 3U / 2U;
            if (raw_bytes <= s_diag_pair.capacity) {
                const int64_t copy_start_us = esp_timer_get_time();
                memcpy(s_diag_pair.buffers[diag_slot], picture, raw_bytes);
                diag_probe->copy_us = esp_timer_get_time() - copy_start_us;
                diag_probe->fingerprint = screenshot->fingerprint;
                if (s_diag_pair.check_cache) {
                    (void)esp_cache_msync(picture, picture_bytes,
                                          ESP_CACHE_MSYNC_FLAG_DIR_M2C);
                    diag_probe->uncached_fingerprint =
                        video_screenshot_fingerprint(
                            picture, plan.width, plan.height,
                            plan.encode_width);
                    diag_probe->uncached_checked = true;
                }
                diag_probe->valid = true;
                if (diag_slot == 0) {
                    s_diag_pair.meta.source_width = frame.width;
                    s_diag_pair.meta.source_height = frame.height;
                    s_diag_pair.meta.width = plan.width;
                    s_diag_pair.meta.height = plan.height;
                    s_diag_pair.meta.encode_width = plan.encode_width;
                    s_diag_pair.meta.encode_height = plan.encode_height;
                    s_diag_pair.meta.scale_eighths = plan.scale_eighths;
                    s_diag_pair.meta.line_bytes =
                        (size_t)plan.encode_width * 3U / 2U;
                    s_diag_pair.meta.used_line_bytes =
                        (size_t)plan.width * 3U / 2U;
                    s_diag_pair.meta.active_bytes =
                        s_diag_pair.meta.used_line_bytes * plan.height;
                    s_diag_pair.meta.raw_buffer_bytes = raw_bytes;
                    s_diag_pair.meta.added_psram_copy_bytes_per_probe =
                        raw_bytes * 2U;
                }
            }
        }
        s_diag_pair.active_slot = -1;
#endif
    }
    if (picture_in_buffer) {
        screenshot_return_frame(&frame);
    }
    __atomic_fetch_sub(&s_owned_frames, 1U, __ATOMIC_ACQ_REL);
    heap_caps_free(heap_picture);
    if (result == JETKVM_VIDEO_SCREENSHOT_OK && screenshot->jpeg != NULL) {
        ESP_LOGI(TAG,
                 "%ux%u of %ux%u+%u+%u at %u/8 q=%" PRIu32 " bytes=%u "
                 "wait_ms=%" PRId64 " scale_us=%" PRId64
                 " total_us=%" PRId64 "%s",
                 plan.width, plan.height, plan.source_width,
                 plan.source_height, plan.source_x, plan.source_y,
                 plan.scale_eighths, quality, (unsigned)screenshot->jpeg_size,
                 (frame_us - wait_start_us) / 1000, held_us,
                 esp_timer_get_time() - frame_us,
                 heap_picture != NULL ? " heap" : "");
    }
    return result;
}

static jetkvm_video_screenshot_result_t screenshot_take(
    const jetkvm_video_screenshot_request_t *request,
    jetkvm_video_screenshot_t *screenshot)
{
    if (jetkvm_video_capture_suspended()) {
        return JETKVM_VIDEO_SCREENSHOT_SUSPENDED;
    }
    if (jetkvm_video_guest_owns_display()) {
        const jetkvm_video_guest_screenshot_t provider =
            __atomic_load_n(&s_guest_screenshot, __ATOMIC_ACQUIRE);
        if (provider == NULL) {
            return JETKVM_VIDEO_SCREENSHOT_GUEST_VIDEO;
        }
        if (jetkvm_video_screenshot_paused()) {
            return JETKVM_VIDEO_SCREENSHOT_SESSION_START;
        }
        return provider(request, screenshot);
    }
    if (!jetkvm_video_is_hdmi_connected()) {
        return JETKVM_VIDEO_SCREENSHOT_NO_SIGNAL;
    }
    if (__atomic_load_n(&s_pauses, __ATOMIC_ACQUIRE) != 0U) {
        return JETKVM_VIDEO_SCREENSHOT_SESSION_START;
    }
    screenshot_demand_extend();
    jetkvm_video_screenshot_result_t result =
        screenshot_capture(request, screenshot);
    screenshot_demand_extend();
    return result;
}

jetkvm_video_screenshot_result_t jetkvm_video_screenshot(
    const jetkvm_video_screenshot_request_t *request,
    jetkvm_video_screenshot_t *screenshot)
{
    if (request == NULL || screenshot == NULL) {
        return JETKVM_VIDEO_SCREENSHOT_FAILED;
    }
    *screenshot = (jetkvm_video_screenshot_t) {0};
    screenshot_init();
    xSemaphoreTake(s_call_mutex, portMAX_DELAY);
    jetkvm_video_screenshot_result_t result =
        screenshot_take(request, screenshot);
    xSemaphoreGive(s_call_mutex);
    return result;
}

bool jetkvm_video_screenshot_pause(uint32_t timeout_ms)
{
    screenshot_init();
    __atomic_fetch_add(&s_pauses, 1U, __ATOMIC_ACQ_REL);
    if (xSemaphoreTake(s_call_mutex, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        return false;
    }
#if CONFIG_JETKVM_DIAG_SCREENSHOT_PAIR_DIFF
    diag_pair_free_locked();
#endif
    xSemaphoreGive(s_call_mutex);
    return true;
}

void jetkvm_video_screenshot_resume(void)
{
    __atomic_fetch_sub(&s_pauses, 1U, __ATOMIC_ACQ_REL);
}

bool jetkvm_video_screenshot_paused(void)
{
    return __atomic_load_n(&s_pauses, __ATOMIC_ACQUIRE) != 0U;
}

void jetkvm_video_set_guest_screenshot(jetkvm_video_guest_screenshot_t provider)
{
    __atomic_store_n(&s_guest_screenshot, provider, __ATOMIC_RELEASE);
}

void jetkvm_video_screenshot_free(jetkvm_video_screenshot_t *screenshot)
{
    if (screenshot == NULL) {
        return;
    }
    heap_caps_free(screenshot->jpeg);
    screenshot->jpeg = NULL;
    screenshot->jpeg_size = 0;
}

#if CONFIG_JETKVM_DIAG_SCREENSHOT_PAIR_DIFF
esp_err_t jetkvm_video_diag_pair_prepare(void)
{
    screenshot_init();
    xSemaphoreTake(s_call_mutex, portMAX_DELAY);
    if (s_diag_pair.buffers[0] != NULL && s_diag_pair.buffers[1] != NULL) {
        s_diag_pair.active_slot = -1;
        memset(&s_diag_pair.meta, 0, sizeof(s_diag_pair.meta));
        xSemaphoreGive(s_call_mutex);
        return ESP_OK;
    }
    diag_pair_free_locked();
    size_t alignment = 64U;
    (void)esp_cache_get_alignment(MALLOC_CAP_SPIRAM, &alignment);
    if (alignment == 0U) {
        alignment = 64U;
    }
    const size_t bytes = (VIDEO_SCREENSHOT_PICTURE_MAX_BYTES + alignment - 1U) &
                         ~(alignment - 1U);
    s_diag_pair.buffers[0] = heap_caps_aligned_alloc(alignment, bytes,
                                                     MALLOC_CAP_SPIRAM);
    s_diag_pair.buffers[1] = heap_caps_aligned_alloc(alignment, bytes,
                                                     MALLOC_CAP_SPIRAM);
    if (s_diag_pair.buffers[0] == NULL || s_diag_pair.buffers[1] == NULL) {
        diag_pair_free_locked();
        xSemaphoreGive(s_call_mutex);
        return ESP_ERR_NO_MEM;
    }
    s_diag_pair.capacity = bytes;
    xSemaphoreGive(s_call_mutex);
    return ESP_OK;
}

void jetkvm_video_diag_pair_free(void)
{
    screenshot_init();
    xSemaphoreTake(s_call_mutex, portMAX_DELAY);
    diag_pair_free_locked();
    xSemaphoreGive(s_call_mutex);
}

void jetkvm_video_diag_pair_begin_probe(uint8_t slot, bool check_cache)
{
    screenshot_init();
    xSemaphoreTake(s_call_mutex, portMAX_DELAY);
    if (slot < 2U && s_diag_pair.buffers[slot] != NULL) {
        if (slot == 0U) {
            memset(&s_diag_pair.meta, 0, sizeof(s_diag_pair.meta));
        }
        s_diag_pair.active_slot = (int8_t)slot;
        s_diag_pair.check_cache = check_cache;
    } else {
        s_diag_pair.active_slot = -1;
    }
    xSemaphoreGive(s_call_mutex);
}

void jetkvm_video_diag_pair_finish_pair(void)
{
    screenshot_init();
    xSemaphoreTake(s_call_mutex, portMAX_DELAY);
    s_diag_pair.active_slot = -1;
    jetkvm_video_diag_pair_meta_t *m = &s_diag_pair.meta;
    if (!m->probes[0].valid || !m->probes[1].valid ||
        s_diag_pair.buffers[0] == NULL || s_diag_pair.buffers[1] == NULL) {
        m->valid = false;
        xSemaphoreGive(s_call_mutex);
        return;
    }
    m->fingerprint_matched =
        m->probes[0].fingerprint == m->probes[1].fingerprint;
    m->diff_bytes = 0U;
    m->luma_diff_bytes = 0U;
    m->chroma_diff_bytes = 0U;
    m->u_diff_bytes = 0U;
    m->v_diff_bytes = 0U;
    m->max_abs_diff = 0U;
    m->max_luma_abs_diff = 0U;
    m->max_chroma_abs_diff = 0U;
    m->sum_abs_diff = 0U;
    m->diff_rows = 0U;
    m->first_diff_row = -1;
    m->last_diff_row = -1;
    m->min_diff_x = -1;
    m->max_diff_x = -1;

    const uint8_t *b0 = s_diag_pair.buffers[0];
    const uint8_t *b1 = s_diag_pair.buffers[1];
    const size_t line = m->line_bytes;
    const size_t used = m->used_line_bytes;
    for (uint16_t row = 0U; row < m->height; row++) {
        const uint8_t *r0 = b0 + (size_t)row * line;
        const uint8_t *r1 = b1 + (size_t)row * line;
        bool row_has_diff = false;
        for (size_t at = 0U; at < used; at++) {
            const uint8_t v0 = r0[at];
            const uint8_t v1 = r1[at];
            if (v0 == v1) {
                continue;
            }
            const uint8_t d = v0 > v1 ? (uint8_t)(v0 - v1) : (uint8_t)(v1 - v0);
            row_has_diff = true;
            m->diff_bytes++;
            m->sum_abs_diff += d;
            if (d > m->max_abs_diff) {
                m->max_abs_diff = d;
            }
            const size_t mod = at % 3U;
            const int32_t px = (int32_t)((at / 3U) * 2U + (mod == 2U ? 1U : 0U));
            if (m->min_diff_x < 0 || px < m->min_diff_x) {
                m->min_diff_x = px;
            }
            const int32_t px_hi = mod == 0U ? px + 1 : px;
            if (px_hi > m->max_diff_x) {
                m->max_diff_x = px_hi;
            }
            if (mod == 0U) {
                m->chroma_diff_bytes++;
                if ((row & 1U) == 0U) {
                    m->u_diff_bytes++;
                } else {
                    m->v_diff_bytes++;
                }
                if (d > m->max_chroma_abs_diff) {
                    m->max_chroma_abs_diff = d;
                }
            } else {
                m->luma_diff_bytes++;
                if (d > m->max_luma_abs_diff) {
                    m->max_luma_abs_diff = d;
                }
            }
        }
        if (row_has_diff) {
            m->diff_rows++;
            if (m->first_diff_row < 0) {
                m->first_diff_row = (int32_t)row;
            }
            m->last_diff_row = (int32_t)row;
        }
    }
    m->valid = true;
    xSemaphoreGive(s_call_mutex);
}

bool jetkvm_video_diag_pair_get_meta(jetkvm_video_diag_pair_meta_t *out)
{
    if (out == NULL) {
        return false;
    }
    screenshot_init();
    xSemaphoreTake(s_call_mutex, portMAX_DELAY);
    *out = s_diag_pair.meta;
    const bool ok = s_diag_pair.meta.valid;
    xSemaphoreGive(s_call_mutex);
    return ok;
}

const uint8_t *jetkvm_video_diag_pair_get_buffer(uint8_t slot,
                                                 size_t *out_bytes)
{
    if (slot >= 2U || out_bytes == NULL) {
        return NULL;
    }
    *out_bytes = 0U;
    if (!s_diag_pair.meta.valid || s_diag_pair.buffers[slot] == NULL) {
        return NULL;
    }
    *out_bytes = s_diag_pair.meta.raw_buffer_bytes;
    return s_diag_pair.buffers[slot];
}
#endif
