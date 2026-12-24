# Experiment 07: Region of Interest (ROI) QP Around the Pointer

## Pre-Code Contract

- **Branch:** `exp/07-pointer-roi-qp` (fork `Corb3t/mini` off `029bedb`)
- **Kconfig Option:** `CONFIG_JETKVM_EXP_POINTER_ROI_QP` (`bool`, `default n`)
- **Target Unit:** `mac-mini-kvm` (`jetkvm-mini-wireless`, ESP32-P4 rev 3 + ESP32-C5 SDIO Wi-Fi, `192.168.1.111`)

### Hardware Encoder Confirmation (`esp_h264` `1.4.1`)

Before writing code, we verified the pinned `espressif/esp_h264` `1.4.1` component and ESP32-P4 rev 3 H.264 silicon registers:
1. **Silicon & HAL Support Confirmed:** `esp_h264_enc_param_hw.h` exposes `esp_h264_enc_hw_cfg_roi()` and `esp_h264_enc_hw_set_roi_region()`, backed by ESP32-P4 hardware registers (`H264_ROI_CONFIG_REG`, `H264_ROI_REGION0..7_REG`, `H264_ROI_REGION0_3_QP_REG`, `H264_ROI_REGION4_7_QP_REG` in `h264_hal.c`). The hardware supports up to 8 rectangular macroblock (`16x16` px) ROI regions (`reg_idx = 0..7`) in either `ESP_H264_ROI_MODE_DELTA_QP` (signed offset from slice/macroblock rate-control QP) or `ESP_H264_ROI_MODE_FIX_QP`, plus a global `none_roi_delta_qp` offset applied to macroblocks outside all active ROI regions.
2. **Two Driver Bugs Found Pre-Code in `esp_h264` `1.4.1`:**
   - `h264_hal_set_roi_mode()` disable loop iterates `i = 0..7` (`H264_MAX_ROI_REG_NUM`) but calls `h264_ll_set_roi_reg(hal->dev, false, 0, 0, 0, 0, 0, 0)` with hardcoded `reg_idx = 0` instead of `i`, leaving regions `1..7` enabled when disabling ROI.
   - `h264_hw_enc_gop_mode_process()` (`esp_h264_enc_single_hw.c`) overwrites the hardware-accumulated `qp_sum` on IDR frames (`!hw_hd->frame_num`) with `qp * mb_width * mb_height`, masking ROI macroblock QP deltas when `qp_sum > 0`.

### Hypothesis

Under high-motion screen content (`tools/sprites` with `5000` moving sprites occupying `75% x 79%` of the frame) at constrained or rate-controlled bitrates, global H.264 rate control raises slice/macroblock QP (`QP 31..51`), visibly blurring static small UI text (`11 px`, `13 px`, `16 px` white-on-blue text in `(0, 0, 250, 450)`). Because a KVM operator's visual attention follows the cursor, mapping the latest normalized absolute pointer coordinates `(x, y)` (`0..32767` from `jetkvm_hid_input`) to a `20 x 14` macroblock (`320 x 224` px) hardware ROI rectangle (`reg_idx = 0`, `ESP_H264_ROI_MODE_DELTA_QP`, `roi_qp = -6`, `none_roi_delta_qp = +1`) before `esp_h264_enc_process()` will lower quantization error around the pointer and increase decoded text sharpness (full-reference PSNR against exact ground-truth canvas render and Tenengrad/Sobel edge gradient energy in the `250 x 450` text probe) at equal target/sent bitrate without adding PSRAM traffic or increasing hardware encode time.

### Primary Metric

1. **Decoded text sharpness near the pointer `(125, 200)` at equal bitrate** using the `tools/sprites` workload (`sprites.html?n=5000`, `250 x 450` text legibility region captured via `window.__kvmTestHooks.captureVideoRegion(0, 0, 250, 450)` at `1080p30` and `720p60`, tested at pinned equal target bitrate `rateKbps = 3500` via `CONFIG_JETKVM_VIDEO_TUNING` and at default `rateKbps = 0`):
   - **Full-reference luma PSNR (`dB`) and RMSE** of the pointer-covered text rows against the deterministic reference render.
   - **Tenengrad Sobel edge sharpness (`mean(Gx^2 + Gy^2)`)** of the decoded text patch.
2. **Hardware encode time per frame (`encodeMsPerFrame` from `/webrtc/stats` `videoEncode`)** and actual sent bitrate (`sentKbps`).

### Kill Criterion

Kill the idea if **hardware encode time (`encodeMsPerFrame`) rises** beyond the flag-off baseline spread at either `1080p30` or `720p60` (remembering `kf-287`: `1080p30` already uses ~97% of the `33.33 ms` frame budget on the PSRAM bus), or if `tools/combined_load/run.sh --list=short` regresses with `CONFIG_JETKVM_EXP_POINTER_ROI_QP=y`.

## Implementation Summary

- **Kconfig & Patch Stack:**
  - Added `CONFIG_JETKVM_EXP_POINTER_ROI_QP` (`default n`) in `components/jetkvm_video_quality/Kconfig`.
  - Patched the two pre-code driver bugs in `patches/esp_h264-1.4.1-pointer-roi-qp.patch` with a reverse-check guard in `CMakeLists.txt`.
- **Pointer Tracking & Hardware ROI Programming (`components/jetkvm_hid_input/jetkvm_hid_input.c`, `components/jetkvm_video/jetkvm_video.c`):**
  - Recorded the latest normalized absolute mouse report `(0..32767)` under `s_state_lock` (`jetkvm_hid_input_get_last_pointer()`).
  - Before `esp_h264_enc_process()` in `h264_pipeline_encode_one()`, `h264_hw_apply_pointer_roi()` converts `(norm_x, norm_y)` to macroblock coordinates, centers a clamped `20 x 14` macroblock (`320 x 224` px) rectangle on the pointer, caches `(roi_mb_x, roi_mb_y, roi_mb_w, roi_mb_h)` so MMIO registers are written only when the pointer moves across a macroblock boundary, and programs `esp_h264_enc_hw_cfg_roi(ESP_H264_ROI_MODE_DELTA_QP, none_roi_delta_qp = 1)` and `esp_h264_enc_hw_set_roi_region(reg_idx = 0, qp = -6)`.
- **Build Artifacts (`jetkvm-mini-wireless`):**
  - Flag-OFF (`0.5.26-exp07off`, `JETKVM_EXP_POINTER_ROI_QP=False`): `6,153,632` B, SHA-256 `92669503530fa7b4c847cc69c6f9ce2c9e845d95f06099c1719719c51b3d5dd4`
  - Flag-ON (`0.5.26-exp07on`, `JETKVM_EXP_POINTER_ROI_QP=True`): `6,155,232` B, SHA-256 `ba0a5a1763119d79507ef92fcd18f765147c9de76c9934cc318e16c8f6c463e3`

## Method

- **Alternating Order:** Three alternating `off/on` pairs (`off-1, on-1, off-2, on-2, off-3, on-3`) on `mac-mini-kvm` (`192.168.1.111`) with `Mac-mini.local` (`192.168.1.110`), testing both `1920x1080@30` and `1280x720@60` on every run, followed by `tools/combined_load/run.sh --list=short` on `0.5.26-exp07on`.
- **Pipeline-Matched Reference & `tools/sprites` Probe:**
  - For each mode, first loaded `sprites.html?n=0&hz=<hz>` (`0` moving sprites) at `qpMax = 18, rateKbps = 12000` (`QP = 18`) and captured `captureVideoRegion(0, 0, 250, 450)` through the exact same macOS CoreText rasterizer, HDMI cable, TC358743 YUV420 converter, and Chromium canvas decoder.
  - Switched `Mac-mini.local` to `sprites.html?n=5000&hz=<hz>`, positioned the pointer at `(125, 200)` (`x: 0..320 px, y: 80..304 px` ROI rectangle), waited `5.0 s` for rate control to settle, and measured an `8.8 s` window (`3` region captures per window) at `rateKbps = 3500` (`equalBitrate3500`) and `rateKbps = 0` (`defaultAutoRate`).
  - Evaluated both the **pointer-covered ROI text band (`x: 0..250, y: 88..312`)** and an **outside-ROI control text band (`x: 0..250, y: 330..445`)** on the exact same decoded frames.

## Measured Results

### 1. `1080p30` (`tools/sprites` `n = 5000`, Pointer at `(125, 200)`)

| Setting | Metric | Flag OFF Mean (Spread) | Flag OFF Raw (`run1, run2, run3`) | Flag ON Mean (Spread) | Flag ON Raw (`run1, run2, run3`) | Delta |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `rateKbps=3500` | **Encode Time (`ms/frame`)** | `33.011` (`0.018`) | `33.022, 33.004, 33.008` | **`33.061`** (`0.022`) | `33.071, 33.049, 33.063` | **`+0.050 ms` (KILL)** |
| `rateKbps=3500` | P-Frame Encode (`ms/frame`) | `33.056` (`0.017`) | `33.066, 33.049, 33.053` | `33.111` (`0.017`) | `33.120, 33.103, 33.111` | `+0.055 ms` |
| `rateKbps=3500` | Sent Bitrate (`kbps`) | `19,688.8` (`354.7`) | `19873.4, 19518.7, 19674.4` | `21,917.7` (`112.9`) | `21980.7, 21904.7, 21867.8` | `+2,228.9 kbps` (`+11.3%`) |
| `rateKbps=3500` | Mean Frame QP | `51.00` (`0.00`) | `51.00, 51.00, 51.00` | `49.30` (`0.01`) | `49.30, 49.31, 49.30` | `-1.70` |
| `rateKbps=3500` | Encoded / Decoded FPS | `29.72 / 29.72` | `30.01, 29.44, 29.71` | `29.02 / 28.78` | `29.11, 29.06, 28.90` | `-0.70 / -0.94 fps` |
| `rateKbps=3500` | AU Slot Drops (`8.8 s`) | `2.67` (`5`) | `0, 5, 3` | `9.00` (`2`) | `8, 9, 10` | `+6.33 drops` |
| `rateKbps=3500` | **Pointer ROI PSNR (`dB`)** | `18.411` (`0.031`) | `18.403, 18.400, 18.431` | **`43.506`** (`0.288`) | `43.496, 43.367, 43.655` | **`+25.095 dB`** (`RMSE 30.6 -> 1.7`) |
| `rateKbps=3500` | **Pointer ROI Tenengrad** | `11,909.4` (`55.5`) | `11941.7, 11886.2, 11900.2` | **`46,621.1`** (`11.8`) | `46624.1, 46625.4, 46613.6` | **`3.91x`** (ref `46,321`) |
| `rateKbps=3500` | Outside Control PSNR (`dB`) | `16.280` (`0.053`) | `16.269, 16.259, 16.312` | `16.296` (`0.012`) | `16.301, 16.298, 16.289` | `+0.016 dB` (unchanged) |
| `rateKbps=0` | **Encode Time (`ms/frame`)** | `33.018` (`0.017`) | `33.028, 33.015, 33.011` | **`33.054`** (`0.015`) | `33.053, 33.047, 33.062` | **`+0.036 ms` (KILL)** |
| `rateKbps=0` | Sent Bitrate (`kbps`) | `19,762.8` (`43.0`) | `19735.0, 19775.3, 19778.0` | `21,920.8` (`95.0`) | `21957.5, 21862.5, 21942.4` | `+2,158.0 kbps` (`+10.9%`) |
| `rateKbps=0` | Pointer ROI PSNR (`dB`) | `18.434` (`0.003`) | `18.432, 18.435, 18.434` | `43.537` (`0.252`) | `43.704, 43.455, 43.452` | `+25.103 dB` |

### 2. `720p60` (`tools/sprites` `n = 5000`, Pointer at `(125, 200)`)

| Setting | Metric | Flag OFF Mean (Spread) | Flag OFF Raw (`run1, run2, run3`) | Flag ON Mean (Spread) | Flag ON Raw (`run1, run2, run3`) | Delta |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `rateKbps=3500` | **Encode Time (`ms/frame`)** | `14.563` (`0.002`) | `14.564, 14.562, 14.562` | **`14.604`** (`0.004`) | `14.602, 14.606, 14.604` | **`+0.041 ms` (KILL)** |
| `rateKbps=3500` | Sent Bitrate (`kbps`) | `17,349.7` (`64.1`) | `17308.8, 17367.3, 17372.9` | **`25,907.0`** (`150.8`) | `25963.1, 25945.5, 25812.3` | **`+8,557.3 kbps` (`+49.3%`)** |
| `rateKbps=3500` | Mean Frame QP | `51.00` (`0.00`) | `51.00, 51.00, 51.00` | `47.10` (`0.01`) | `47.10, 47.10, 47.09` | `-3.90` |
| `rateKbps=3500` | Encoded / Decoded FPS | `60.03 / 60.03` | `60.04, 60.08, 59.98` | **`44.14 / 44.00`** | `44.09, 44.35, 43.98` | **`-15.89 / -16.03 fps`** |
| `rateKbps=3500` | AU Slot Drops (`8.8 s`) | `0.00` (`0`) | `0, 0, 0` | **`139.33`** (`3`) | `139, 138, 141` | **`+139.33 drops`** |
| `rateKbps=3500` | **Pointer ROI PSNR (`dB`)** | `17.615` (`0.145`) | `17.669, 17.652, 17.524` | **`24.667`** (`4.301`) | `23.419, 23.141, 27.442` | **`+7.052 dB`** |
| `rateKbps=3500` | **Pointer ROI Tenengrad** | `12,991.2` (`181.9`) | `12936.4, 12927.6, 13109.5` | **`49,475.7`** (`1,252.7`) | `49673.6, 50003.1, 48750.4` | **`3.81x`** (ref `47,084`) |
| `rateKbps=3500` | Outside Control PSNR (`dB`) | `15.611` (`0.138`) | `15.701, 15.568, 15.563` | `15.633` (`0.220`) | `15.772, 15.576, 15.552` | `+0.022 dB` (unchanged) |
| `rateKbps=0` | **Encode Time (`ms/frame`)** | `14.563` (`0.003`) | `14.564, 14.561, 14.563` | **`14.606`** (`0.008`) | `14.603, 14.605, 14.611` | **`+0.043 ms` (KILL)** |
| `rateKbps=0` | Sent Bitrate (`kbps`) | `17,389.7` (`9.5`) | `17393.5, 17391.6, 17384.0` | `25,862.4` (`405.0`) | `26016.8, 25958.5, 25611.8` | `+8,472.7 kbps` (`+48.7%`) |
| `rateKbps=0` | Encoded / Decoded FPS | `60.00 / 60.00` | `60.06, 59.95, 59.99` | `44.04 / 44.12` | `44.38, 44.19, 43.56` | `-15.96 / -15.88 fps` |

## Kill-Criterion Check & Root-Cause Analysis

1. **Encode Time Kill Criterion Triggered:**
   - At `1080p30`, `encodeMsPerFrame` rose `+0.050 ms/frame` (`33.011 -> 33.061 ms`, `2.8x` the `0.018 ms` baseline spread, with zero range overlap `[33.004..33.022]` vs `[33.049..33.071]`), consuming `15.5%` of the remaining `0.322 ms` `1080p30` frame budget (`kf-287`).
   - At `720p60`, `encodeMsPerFrame` rose `+0.041 ms/frame` (`14.563 -> 14.604 ms`, `20.5x` the `0.002 ms` baseline spread, zero overlap).
   - Per our pre-registered rule ("Kill it if encode time rises. Do not tune until a number looks good"), the idea is **KILLED**.
2. **Why Equal Bitrate Failed & Third `esp_h264` `1.4.1` Silicon/HAL Bug Uncovered:**
   - **Rate-control ceiling saturation (`QP = 51`):** Under `n = 5000` sprites, stock firmware is already pinned at `ESP_H264_QP_MAX = 51.00` (`19.69 Mbps` at `1080p30`, `17.35 Mbps` at `720p60`). Because non-ROI macroblocks cannot exceed `QP = 51`, `none_roi_delta_qp = +1` (`51 + 1 -> 51`) saves zero non-ROI bits, so every extra bit inside the ROI adds directly to total output bitrate. At `1280x720`, `sprites.html`'s moving sprite window starts at `X = 0.19 * 1280 = 243 px`, overlapping `x = 243..320 px` of the `320 x 224 px` ROI box, driving Wi-Fi output from `17.35 Mbps` to `25.91 Mbps`, saturating the ESP32-C5 SDIO TX path (`139` AU slot drops / `8.8 s`), and dropping `720p60` to `44.14 fps`.
   - **Verified 7-bit Sign-Magnitude Hardware Register Format in ESP32-P4 TRM v1.0 & Upstream Bug Report:**
     - Checked directly against **ESP32-P4 Technical Reference Manual (Version 1.0), Chapter 42, Section 42.5.1.6 ("Region of Interest (ROI)", pp. 2343-2344)**:
       - When `H264_x_ROI_MODE == 1` (`ESP_H264_ROI_MODE_DELTA_QP`), `H264_x_ROI_REGIONn_QP[6:0]` (`0x0044`, `0x0048`, `0x0090`, `0x0094`) uses **7-bit sign-magnitude**: `bits [5:0]` store the offset magnitude (`0..51`) and `bit 6` stores the sign (`0` = positive offset, `1` = negative offset).
       - `H264_x_NO_ROI_REGION_QP[6:0]` (`0x004C`, `0x0098`) uses the identical **7-bit sign-magnitude** layout (`bits [5:0]` = `0..51`, `bit 6` = sign).
     - Notice the measured `meanQp` values: `49.30..49.31` at `1080p30` (`8,160` total MBs, `280` ROI MBs, `245` P-frames + `9` IDRs) and `47.09..47.10` at `720p60` (`3,600` total MBs, `280` ROI MBs, `380` P-frames + `6` IDRs).
     - Computing the exact macroblock average when the `280` ROI macroblocks are quantized at **`QP = 0`** on P-frames (and `51 * mb_cnt` on IDRs due to `!hw_hd->frame_num` overwriting `H264_RC_STATUS2_REG.H264_FRAME_QP_SUM` in `esp_h264_enc_single_hw.c` and `esp_h264_enc_dual_hw.c`):
       - `1080p30`: `(245 * (8160 - 280) * 51 + 9 * 8160 * 51) / (254 * 8160) = 49.3078` (measured: `49.30..49.31`).
       - `720p60`: `(380 * (3600 - 280) * 51 + 6 * 3600 * 51) / (386 * 3600) = 47.0953` (measured: `47.09..47.10`).
     - In `esp_h264` `v1.4.1` (`a8e1281e`) and current `espressif/esp-h264-component` `master` (`b4f229b5`), `h264_ll_set_roi_reg()` and `h264_ll_set_roi_cfg()` write C two's-complement `int8_t qp = -6` (`0x7A = 0b1_111010`), which silicon decodes as `-58` (`51 - 58 -> QP = 0`), while `master` commit `1855d9dd` added two's-complement `h264_ll_sign_extend7()` on readback (making software `set -> get` tests return `-6` while hardware receives `-58`).
     - **Reported all three bugs (`h264_ll.h` sign-magnitude mismatch, `v1.4.1` `h264_hal_set_roi_mode` `reg_idx = 0` clear loop, and `esp_h264_enc_single_hw.c` / `esp_h264_enc_dual_hw.c` I-frame `qp_sum` overwrite) to Espressif:** https://github.com/espressif/esp-h264-component/issues/32
3. **`combined_load --list=short` (`0.5.26-exp07on`):** **`PASS`** (`3 min 26 s`, `USABILITY no glitch`, `uploadBytesPerSecond = 1984 KiB/s`, `video` PSRAM `1156.8 KiB` / `256 B` kept). On normal desktop/video content without `5000`-sprite saturation, the walk passed without glitches.

## Verdict

- **KILLED.**
- Hardware ROI delta-QP works on ESP32-P4 rev 3 silicon and improved pointer-region text sharpness by `+25.10 dB` PSNR (`3.91x` Tenengrad at `1080p30`, while outside-ROI control text stayed within `0.02 dB`), but **encode time rose** (`+0.050 ms/frame` at `1080p30`, `+0.041 ms/frame` at `720p60`), equal bitrate broke whenever global rate control saturated at `QP = 51`, and `720p60` dropped from `60.03 fps` to `44.14 fps` (`139` AU slot drops) when the ROI rectangle overlapped `5000`-sprite motion over Wi-Fi SDIO.

## What We Would Test Next

1. **Fix `h264_ll_set_roi_reg()` / `h264_ll_set_roi_cfg()` sign-magnitude encoding (`qp < 0 ? (0x40 | (-qp & 0x3f)) : (qp & 0x3f)`)** in `esp_h264` and verify via `rc_status2.frame_qp_sum` that `qp = -6` produces `MB_QP = 45` (`meanQp = 50.80` at `1080p30`) rather than `MB_QP = 0` (`meanQp = 49.31`).
2. **Gate ROI activation on `last_slice_qp <= 45` (non-saturated rate control) and test at moderate sprite counts (`n = 800..1500`)** where `slice_qp` sits at `34..42`, allowing closed-loop rate control (`none_roi_delta_qp = +1..+2`) to hold `sentKbps` strictly equal without overflowing Wi-Fi SDIO throughput or adding CAVLC bitstream DMA time.
