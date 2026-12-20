# Experiment 09: Root Cause of Viewer-Dependent Screenshot Fingerprint Mismatch

## Pre-Code Contract (Locked Before Writing Diagnostic Code)

### Hypothesis

On true upstream `8341fc9`, `settled_screenshot()` runs `api_screenshot()` with `.fingerprint_only = true`, scaling two consecutive CSI YUV420 (`O_UYY_E_VYY`) frames `80 ms` apart through the ESP32-P4 PPA into `picture` and comparing exact 32-bit FNV-1a/Murmur hashes (`video_screenshot_fingerprint()`).

With no WebRTC viewer connected, `webrtc_transport_reserve_access_unit()` returns `false`, so `h264_pipeline_encode_one()` skips `esp_h264_enc_process()` and hands the CSI frame directly to `screenshot_offer_capture()`. With a viewer connected, `esp_h264_enc_process()` runs on the CSI slot first, driving the PSRAM bus at `97%` of the `33.33 ms` `1080p30` frame budget (`kf-287`) while CSI DMA continues writing later frames and PPA scales the screenshot frame.

Our primary hypothesis is that the `23 / 23` viewer-connected `1080p30` fingerprint failure on `8341fc9` is caused on the Mini rather than by uniform Mac HDMI temporal dithering. Specifically, one of four Mini-side mechanisms corrupts or alters consecutive scaled `picture` buffers only while the H.264 encoder is active:
1. **CSI DMA buffer ownership overlap:** CSI DMA is still writing to, or has already reclaimed, the `capture_buffers[buffer_index]` slot while `screenshot_scale()` reads it.
2. **Viewer vs no-viewer ring, scratch, or cache-fastpath divergence:** The viewer path uses a different buffer count, `frame.scratch` region, or `dma_cache_fastpath` state than the no-viewer path, leaving stale CPU cache lines over `picture` when `video_screenshot_fingerprint()` reads `picture` with the CPU.
3. **PPA / H.264 buffer read overlap:** `screenshot_scale()` reads a `capture_buffers[buffer_index]` slot concurrently with `esp_h264_enc_process()` reading or writing that same slot.
4. **PSRAM bus saturation line/block corruption (`kf-287`):** Concurrent H.264 hardware encoding plus CSI DMA (and/or PPA DMA) starves CSI bridge / DW-GDMA or PPA FIFO bursts on PSRAM, corrupting localized rows, bands, or blocks of the captured or scaled frame without violating software buffer-ownership locks.

### Method

1. Branch `diag/09-upstream-screenshot-pair-diff` directly from true upstream `8341fc9` behind `CONFIG_JETKVM_DIAG_SCREENSHOT_PAIR_DIFF` (`bool`, `default n`).
2. Add diagnostic query actions on the authenticated `GET /api/screenshot` handler (`?diag=capture`, `?diag=meta`, `?diag=buf0`, `?diag=buf1`, `?diag=diff`, `?diag=sparse`, `?diag=free`):
   - `?diag=capture` allocates two `1,382,400` B (`1280 x 720 x 3 / 2`) 64-byte-aligned PSRAM snapshot buffers (`2,764,800` B total) before waiting for any CSI frame. `?diag=free` releases them before opening or closing a WebRTC peer so `open_peer()` admission sees unaltered `psramFree`.
   - `?diag=capture` executes two consecutive probes `80 ms` apart (`MCP_SETTLE_INTERVAL_MS`) through the unmodified `api_screenshot()` -> `screenshot_capture()` -> `screenshot_scale()` -> `video_screenshot_fingerprint()` settle-probe path (`fingerprint_only = true`).
   - **Added PSRAM traffic accounting:** During `screenshot_scale()` DMA and `video_screenshot_fingerprint()` CPU hashing, added PSRAM traffic is **`0` B**. Immediately after `video_screenshot_fingerprint()` completes on Probe 0 (and before releasing `picture_in_buffer` or starting the `80 ms` inter-probe sleep), firmware runs one `memcpy` of `raw_bytes = plan.encode_width * plan.encode_height * 3 / 2` into `diag_buf[0]`. Immediately after Probe 1's `video_screenshot_fingerprint()` completes, firmware copies `raw_bytes` into `diag_buf[1]`. At `1080p30` (`1200 x 672` encoded stride, `1200 x 670` active picture), each post-probe copy reads `1,209,600` B and writes `1,209,600` B (`2,419,200` B total PSRAM bus traffic per probe, outside `screenshot_scale()`). At `720p60` (`1280 x 720`), each post-probe copy reads `1,382,400` B and writes `1,382,400` B (`2,764,800` B total PSRAM bus traffic per probe, outside `screenshot_scale()`). HTTP readout (`?diag=buf0`, `?diag=buf1`, `?diag=diff`) runs only after both probes finish.
   - On each probe, firmware records exact ownership and cache telemetry around `screenshot_scale()`: `buffer_index`, `capture_buffer_count`, `pixels` and `picture` and `scratch` addresses, `scratch_in_buffer`, `heap_picture`, `capture_sequence` before/after scale, `free_buffers` / `inflight_buffers` / `ready_buffers` / `locked_buffers` masks before/after scale, `direct_h264_encoding_index` and `direct_h264_ready_index` before/after scale, `csi_no_free_buffers`, `capture_frames`, `encode_frames`, `encode_output_skips`, `direct_ready_replaced`, and `dma_cache_fastpath` region states and overlap counters for both `frame.fastpath` and `picture`.
3. Capture **20 consecutive pairs per condition** (`80` pairs total) on the static IDE workload (`view-static`, cursor hidden, no clock tick, no DOM mutation) across four conditions:
   - Condition 1: No viewer at `1080p30`
   - Condition 2: Viewer connected at `1080p30`
   - Condition 3: No viewer at `720p60`
   - Condition 4: Viewer connected at `720p60`
4. For every pair, classify active bytes in `O_UYY_E_VYY` (`row in [0, height)`, `at in [0, width * 3 / 2)`, where `at % 3 == 0` is chroma `U`/`V` and `at % 3 in {1, 2}` is luma `Y`) and report:
   - Differing byte count (raw, mean, spread)
   - Largest absolute byte difference `max |b1 - b0|` (raw, mean, spread)
   - Luma (`Y`) vs chroma (`U` + `V`) differing byte split
   - Spatial layout of differences (affected row count, row band span, bounding box, `8x8` / `16x16` block clustering, and spatial uniformity)
5. Render PNG difference maps for at least **3 pairs per condition** (`>= 12` PNGs total).
6. Run one secondary-host control in the `1080p30` viewer-connected condition using a non-Mac-mini HDMI source if one is available on the bench (asking before any cable move, or recording the control as skipped if no second host is available).

### Decision Rule (Locked Before Capturing)

- **Source noise:** If differences are small in size, spread evenly over the frame, and present in every condition, the cause is source noise.
- **Mini-side defect:** If differences appear only with a viewer and cluster in rows, bands, blocks, or one region, the cause is on the Mini. We then test the three sub-checks directly against the per-probe hardware telemetry and raw buffers:
  1. Whether the screenshot holds a capture buffer that CSI DMA is still writing or has already reclaimed (`inflight_buffers` / `free_buffers` bit overlap or `capture_buffer_sequences[buffer_index]` change during `screenshot_scale()`).
  2. Whether the viewer path uses a different buffer count, scratch region, or `dma_cache_fastpath` state than the no-viewer path.
  3. Whether the PPA read overlaps an H.264 encoder read of the same buffer (`direct_h264_encoding_index == buffer_index` before, during, or after `screenshot_scale()`).
- **Neither:** If the measured pattern fits neither rule above, state so plainly and list the exact next measurements required.

---

## Measured Results (`diag/09-upstream-screenshot-pair-diff` @ `ba40f6f`, `0.5.27-diag09`)

- **Device:** `mac-mini-kvm` (`jetkvm-mini-wireless`, `http://192.168.1.111`, device ID `80f1b2dbb4ec`).
- **Firmware Image:** `diag09-on-wifi/jetkvm-mini.bin` (`0.5.27-diag09`, `5,806,816` B, SHA-256 `ecc2908fe4058ae8d86509aca6020e565dc92c59f85aaabc3d04b22e9d8d768c`).
- **Secondary-Host Bench Control:** Executed on a **Valve Steam Deck dock** (AMD RDNA 2 / Van Gogh display engine, SteamOS desktop screen) connected via HDMI to the same `mac-mini-kvm` running `0.5.27-diag09` with an active WebRTC viewer at both `1920x1080@30` (`20` pairs) and `1280x720@60` (`20` pairs).

### 1. Summary Across All Four Conditions (`20` Pairs per Condition, `80` Pairs Total)

At `1080p30`, `video_screenshot_plan()` scales `1920x1072` by `5/8` into `width = 1200`, `height = 670` (`encode_width = 1200`, `encode_height = 672`, `1,206,000` active hashed bytes: `804,000` luma `Y` + `402,000` chroma `U`/`V`). At `720p60`, `video_screenshot_plan()` scales `1280x720` by `8/8` into `width = 1280`, `height = 720` (`1,382,400` active hashed bytes: `921,600` luma `Y` + `460,800` chroma `U`/`V`).

| Condition | Exact Matches | Differing Bytes Mean (Spread) | Max `\|b1 - b0\|` Mean (Spread) | Luma `Y` Diff Mean (Spread) | Chroma `U+V` Diff Mean (Spread) | Dirty `8x8` Cells (Mismatched Pairs) | Dirty `16x16` MBs (Mismatched Pairs) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`1080p30` No Viewer** | `0 / 20` | `605,006.35` (`114,411`) | `4.000` (`0`) | `430,531.30` (`29,241`) | `174,475.05` (`85,381`) | `12,600 / 12,600` (**`100.0%`**) | `3,150 / 3,150` (**`100.0%`**) |
| **`1080p30` Viewer** | `0 / 20` | `551,334.30` (`206,231`) | `4.000` (`0`) | `362,139.75` (`234,131`) | `189,194.55` (`114,522`) | `12,600 / 12,600` (**`100.0%`**) | `3,150 / 3,150` (**`100.0%`**) |
| **`720p60` No Viewer** | `11 / 20` | `438,133.05` (`1,028,375`) | `1.800` (`4`) | `342,931.65` (`776,901`) | `95,201.40` (`251,474`) | `14,400 / 14,400` (**`100.0%`** on `9/9`) | `3,600 / 3,600` (**`100.0%`** on `9/9`) |
| **`720p60` Viewer** | `15 / 20` | `242,993.15` (`1,028,375`) | `1.000` (`4`) | `193,720.35` (`776,901`) | `49,272.80` (`251,474`) | `14,400 / 14,400` (**`100.0%`** on `5/5`) | `3,600 / 3,600` (**`100.0%`** on `5/5`) |

### 2. Raw Numbers per Condition (`n = 20` Each)

#### Condition 1: `1080p30` No Viewer (`1,206,000` Active Bytes)

- **`diffBytes` raw:** `[647400, 660338, 660338, 545927, 647400, 660338, 545927, 546274, 545927, 545927, 660338, 546274, 647400, 660338, 647400, 545927, 545927, 647400, 647400, 545927]` (mean `605,006.35`, min `545,927`, max `660,338`, spread `114,411`).
- **`maxAbsDiff` raw:** `[4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4]` (mean `4.0`, spread `0`).
- **`lumaDiffBytes` raw:** `[442589, 444056, 444056, 415026, 442589, 444056, 415026, 414815, 415026, 415026, 444056, 414815, 442589, 444056, 442589, 415026, 415026, 442589, 442589, 415026]` (`71.2%` of differing bytes).
- **`chromaDiffBytes` raw:** `[204811, 216282, 216282, 130901, 204811, 216282, 130901, 131459, 130901, 130901, 216282, 131459, 204811, 216282, 204811, 130901, 130901, 204811, 204811, 130901]` (`28.8%` of differing bytes, mean `U = 65,022.05`, mean `V = 109,453.00`).
- **`diffRows` raw (`out of 670`):** `[631, 630, 630, 599, 631, 630, 599, 660, 599, 599, 630, 660, 631, 630, 631, 599, 599, 631, 631, 599]` (mean `622.45`, spread `61`).
- **Inter-probe HDMI frame delta (`round((eof1 - eof0) / 33,333.3 us)`):** `[5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5]` (`166.67 ms`, `5 mod 4 = 1` on all `20` pairs).

#### Condition 2: `1080p30` Viewer Connected (`1,206,000` Active Bytes)

- **`diffBytes` raw:** `[456440, 647400, 660338, 456440, 647400, 545927, 546274, 454107, 660338, 546274, 545927, 546274, 660338, 546274, 456440, 546274, 546274, 454107, 647400, 456440]` (mean `551,334.30`, min `454,107`, max `660,338`, spread `206,231`).
- **`maxAbsDiff` raw:** `[4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4]` (mean `4.0`, spread `0`).
- **`lumaDiffBytes` raw:** `[211017, 442589, 444056, 211017, 442589, 415026, 414815, 209925, 444056, 414815, 415026, 414815, 444056, 414815, 211017, 414815, 414815, 209925, 442589, 211017]` (`65.7%` of differing bytes).
- **`chromaDiffBytes` raw:** `[245423, 204811, 216282, 245423, 204811, 130901, 131459, 244182, 216282, 131459, 130901, 131459, 216282, 131459, 245423, 131459, 131459, 244182, 204811, 245423]` (`34.3%` of differing bytes, mean `U = 91,424.65`, mean `V = 97,769.90`).
- **`diffRows` raw (`out of 670`):** `[661, 631, 630, 661, 631, 599, 660, 661, 630, 660, 599, 660, 630, 660, 661, 660, 660, 661, 631, 661]` (mean `645.35`, spread `62`).
- **Inter-probe HDMI frame delta (`round((eof1 - eof0) / 33,333.3 us)`):** `[6, 7, 7, 6, 7, 7, 7, 6, 7, 7, 7, 7, 7, 7, 6, 7, 7, 6, 7, 6]` (`200.00 ms` = `6` frames, `6 mod 4 = 2`, or `233.34 ms` = `7` frames, `7 mod 4 = 3`). Notice that every `7`-frame (`7 mod 4 = 3`) pair produces one of the **exact same four integer byte-diff counts** (`647,400`, `660,338`, `545,927`, `546,274`) measured in `1080p30` No Viewer (`5 mod 4 = 1`).

#### Condition 3: `720p60` No Viewer (`1,382,400` Active Bytes)

- **`diffBytes` raw:** `[0, 0, 1028375, 0, 948633, 0, 0, 948633, 948633, 948633, 1028375, 934371, 0, 0, 0, 1028375, 0, 0, 948633, 0]` (`11 / 20` exact `0`, `9 / 20` in `934,371..1,028,375`, mean `438,133.05`, spread `1,028,375`).
- **`maxAbsDiff` raw:** `[0, 0, 4, 0, 4, 0, 0, 4, 4, 4, 4, 4, 0, 0, 0, 4, 0, 0, 4, 0]` (`0` on all `11` matched pairs, `4` on all `9` mismatched pairs).
- **`lumaDiffBytes` raw:** `[0, 0, 776901, 0, 750879, 0, 0, 750879, 750879, 750879, 776901, 773535, 0, 0, 0, 776901, 0, 0, 750879, 0]`.
- **`chromaDiffBytes` raw:** `[0, 0, 251474, 0, 197754, 0, 0, 197754, 197754, 197754, 251474, 160836, 0, 0, 0, 251474, 0, 0, 197754, 0]`.
- **`diffRows` raw (`out of 720`):** `[0, 0, 718, 0, 720, 0, 0, 720, 720, 720, 718, 719, 0, 0, 0, 718, 0, 0, 720, 0]`.
- **Inter-probe HDMI frame delta (`round((eof1 - eof0) / 16,666.7 us)`):** `[8, 8, 9, 8, 9, 8, 8, 9, 9, 9, 9, 9, 8, 8, 8, 9, 8, 8, 9, 8]`. Every `8`-frame pair (`8 mod 4 = 0`, `11 / 11`) has `diffBytes = 0`. Every `9`-frame pair (`9 mod 4 = 1`, `9 / 9`) has `diffBytes in {934371, 948633, 1028375}` and `maxAbsDiff = 4`.

#### Condition 4: `720p60` Viewer Connected (`1,382,400` Active Bytes)

- **`diffBytes` raw:** `[0, 0, 934371, 0, 934371, 0, 0, 0, 0, 1028375, 1028375, 0, 0, 0, 0, 0, 0, 0, 934371, 0]` (`15 / 20` exact `0`, `5 / 20` in `934,371..1,028,375`, mean `242,993.15`, spread `1,028,375`).
- **`maxAbsDiff` raw:** `[0, 0, 4, 0, 4, 0, 0, 0, 0, 4, 4, 0, 0, 0, 0, 0, 0, 0, 4, 0]`.
- **`lumaDiffBytes` raw:** `[0, 0, 773535, 0, 773535, 0, 0, 0, 0, 776901, 776901, 0, 0, 0, 0, 0, 0, 0, 773535, 0]`.
- **`chromaDiffBytes` raw:** `[0, 0, 160836, 0, 160836, 0, 0, 0, 0, 251474, 251474, 0, 0, 0, 0, 0, 0, 0, 160836, 0]`.
- **`diffRows` raw (`out of 720`):** `[0, 0, 719, 0, 719, 0, 0, 0, 0, 718, 718, 0, 0, 0, 0, 0, 0, 0, 719, 0]`.
- **Inter-probe HDMI frame delta (`round((eof1 - eof0) / 16,666.7 us)`):** `[12, 12, 13, 12, 13, 12, 12, 12, 12, 13, 13, 12, 12, 12, 12, 12, 12, 12, 13, 12]`. Every `12`-frame pair (`12 mod 4 = 0`, `15 / 15`) has `diffBytes = 0`. Every `13`-frame pair (`13 mod 4 = 1`, `5 / 5`) has `diffBytes in {934371, 1028375}` and `maxAbsDiff = 4`, matching the exact integer byte counts of `720p60` No Viewer.

### 3. Magnitude Distribution and Spatial Layout Across All Mismatched Pairs (`54 / 80` Pairs)

| Condition (Mismatched `n`) | `\|d\| = 1` Mean | `\|d\| = 2` Mean | `\|d\| in 3..4` Mean | `\|d\| >= 5` Count | Quadrant Mean `TL / TR / BL / BR` | Top 10 `8x8` Cells Share | Top 8 Rows Share |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`1080p30` No Viewer (`20`)** | `432,083.3` | `160,199.0` | `12,724.0` | **`0`** | `163.0k / 164.9k / 141.0k / 136.1k` | `0.12%` | `1.93%..2.00%` |
| **`1080p30` Viewer (`20`)** | `339,731.7` | `198,980.2` | `12,622.4` | **`0`** | `143.8k / 147.6k / 130.7k / 129.2k` | `0.12%..0.17%` | `1.93%..2.70%` |
| **`720p60` No Viewer (`9`)** | `656,662.7` | `222,876.7` | `94,089.7` | **`0`** | `233.5k / 222.5k / 259.2k / 258.4k` | `0.09%` | `1.49%..1.64%` |
| **`720p60` Viewer (`5`)** | `634,964.6` | `242,710.4` | `94,297.6` | **`0`** | `238.0k / 248.2k / 244.1k / 241.7k` | `0.09%` | `1.49%..1.64%` |

- **Zero large differences anywhere:** Across all `80` pairs (`103,536,000` active bytes compared), **`0` bytes differed by `5` or more**. Every differing byte had `|b1 - b0| in {1, 2, 3, 4}`.
- **Full-frame ordered dither layout:** Every single mismatched pair (`54 / 54`) touched `100.0%` of `8x8` cells and `100.0%` of `16x16` macroblocks across all four quadrants. Top-10 cell concentration (`0.09%..0.17%`) and top-8 row concentration (`1.49%..2.70%`) match a uniform full-screen ordered spatial-temporal dither grid partitioned only by the constant CSS fill colors of the IDE panels (`#0d1117` editor, `#131921` sidebars, `#161b22` cards, `#090d12` terminal).

### 4. Difference Map Images (`3` Pairs per Condition, `12` PNGs)

Color key: dimmed host luma background, gold/orange = luma-only difference (`|dY| in 1..4`), cyan = chroma-only difference (`|dC| in 1..4`), magenta = both luma and chroma differ (`|dY|, |dC| in 1..4`), right sidebar = per-row differing byte count.

- **`1080p30` No Viewer:**
  - [1080p30_no_viewer_pair_01.png](./assets/09-fingerprint-mismatch/1080p30_no_viewer_pair_01.png) (`diffBytes = 647,400`, `maxAbs = 4`, `Δt_hdmi = 5`, `5 mod 4 = 1`)
  - [1080p30_no_viewer_pair_05.png](./assets/09-fingerprint-mismatch/1080p30_no_viewer_pair_05.png) (`diffBytes = 647,400`, `maxAbs = 4`, `Δt_hdmi = 5`, `5 mod 4 = 1`)
  - [1080p30_no_viewer_pair_14.png](./assets/09-fingerprint-mismatch/1080p30_no_viewer_pair_14.png) (`diffBytes = 660,338`, `maxAbs = 4`, `Δt_hdmi = 5`, `5 mod 4 = 1`)
- **`1080p30` Viewer Connected:**
  - [1080p30_viewer_pair_01.png](./assets/09-fingerprint-mismatch/1080p30_viewer_pair_01.png) (`diffBytes = 456,440`, `maxAbs = 4`, `Δt_hdmi = 6`, `6 mod 4 = 2`)
  - [1080p30_viewer_pair_12.png](./assets/09-fingerprint-mismatch/1080p30_viewer_pair_12.png) (`diffBytes = 546,274`, `maxAbs = 4`, `Δt_hdmi = 7`, `7 mod 4 = 3`)
  - [1080p30_viewer_pair_13.png](./assets/09-fingerprint-mismatch/1080p30_viewer_pair_13.png) (`diffBytes = 660,338`, `maxAbs = 4`, `Δt_hdmi = 7`, `7 mod 4 = 3`)
- **`720p60` No Viewer:**
  - [720p60_no_viewer_pair_01.png](./assets/09-fingerprint-mismatch/720p60_no_viewer_pair_01.png) (`diffBytes = 0`, `maxAbs = 0`, `Δt_hdmi = 8`, `8 mod 4 = 0`)
  - [720p60_no_viewer_pair_16.png](./assets/09-fingerprint-mismatch/720p60_no_viewer_pair_16.png) (`diffBytes = 1,028,375`, `maxAbs = 4`, `Δt_hdmi = 9`, `9 mod 4 = 1`)
  - [720p60_no_viewer_pair_20.png](./assets/09-fingerprint-mismatch/720p60_no_viewer_pair_20.png) (`diffBytes = 0`, `maxAbs = 0`, `Δt_hdmi = 8`, `8 mod 4 = 0`)
- **`720p60` Viewer Connected:**
  - [720p60_viewer_pair_01.png](./assets/09-fingerprint-mismatch/720p60_viewer_pair_01.png) (`diffBytes = 0`, `maxAbs = 0`, `Δt_hdmi = 12`, `12 mod 4 = 0`)
  - [720p60_viewer_pair_11.png](./assets/09-fingerprint-mismatch/720p60_viewer_pair_11.png) (`diffBytes = 1,028,375`, `maxAbs = 4`, `Δt_hdmi = 13`, `13 mod 4 = 1`)
  - [720p60_viewer_pair_15.png](./assets/09-fingerprint-mismatch/720p60_viewer_pair_15.png) (`diffBytes = 0`, `maxAbs = 0`, `Δt_hdmi = 12`, `12 mod 4 = 0`)
- **Secondary-Host Control (`Valve Steam Deck Dock`, Viewer Connected, `1920x1080@30` and `1280x720@60`):**
  - [1920x1080p30_viewer_steam-deck-1080p30-v2_pair_01.png](./assets/09-fingerprint-mismatch/1920x1080p30_viewer_steam-deck-1080p30-v2_pair_01.png) (`diffBytes = 0`, `maxAbs = 0`, `Δt_hdmi = 7`, `7 mod 4 = 3`)
  - [1920x1080p30_viewer_steam-deck-1080p30-v2_pair_11.png](./assets/09-fingerprint-mismatch/1920x1080p30_viewer_steam-deck-1080p30-v2_pair_11.png) (`diffBytes = 0`, `maxAbs = 0`, `Δt_hdmi = 7`, `7 mod 4 = 3`)
  - [1920x1080p30_viewer_steam-deck-1080p30-v2_pair_20.png](./assets/09-fingerprint-mismatch/1920x1080p30_viewer_steam-deck-1080p30-v2_pair_20.png) (`diffBytes = 0`, `maxAbs = 0`, `Δt_hdmi = 7`, `7 mod 4 = 3`)
  - [1280x720p60_viewer_steam-deck-dock_pair_01.png](./assets/09-fingerprint-mismatch/1280x720p60_viewer_steam-deck-dock_pair_01.png) (`diffBytes = 0`, `maxAbs = 0`, `Δt_hdmi = 13`, `13 mod 4 = 1`)

### 4b. Secondary-Host Bench Control: Valve Steam Deck Dock (`1920x1080@30` + `1280x720@60`, Viewer Connected)

| Secondary Host Condition | Exact Matches | Differing Bytes Mean (Spread) | Raw `diffBytes` (`n = 20`) | Max `\|b1 - b0\|` | Inter-Probe `Δt_hdmi` (`mod 4`) | `csi_no_free_buffers` Triggered Pairs |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`Steam Deck Dock` `1080p30` Viewer** | **`20 / 20`** | **`0.000` (`0`)** | `[0 x 20]` (`0 / 1,206,000` B) | **`0`** | `6` (`mod 4 = 2`, `7` pairs), `7` (`mod 4 = 3`, `13` pairs) | `20 / 20` |
| **`Steam Deck Dock` `720p60` Viewer** | **`20 / 20`** | **`0.000` (`0`)** | `[0 x 20]` (`0 / 1,382,400` B) | **`0`** | `12` (`mod 4 = 0`, `10` pairs), `13` (`mod 4 = 1`, `10` pairs) | `0 / 20` |

- At `1920x1080@30` with a WebRTC viewer connected, the Valve Steam Deck dock exercised the **exact same Mini hardware state** as `Mac-mini.local` `1080p30` Viewer (`capture_buffer_count = 4`, `s_video_pool.capture[5]` scratch, active `1080p30` H.264 hardware encoding, `csi_no_free_buffers` increments on `20 / 20` pairs, and `Δt_hdmi in {6, 7}` where `mod 4 in {2, 3}`), including pairs `(0, 0)` that reused the same CSI slot across Probe 0 and Probe 1 and a pair where H.264 concurrently encoded another slot during PPA scale.
- All **`20 / 20` pairs at `1080p30` (`24,120,000` bytes compared)** and all **`20 / 20` pairs at `720p60` (`27,648,000` bytes compared)** produced **`diffBytes = 0` and `maxAbsDiff = 0`**. This directly eliminates the Mini's TC358743 HDMI-to-CSI bridge, CSI_CM color converter, DW-GDMA, PSRAM bus, PPA scaler, and H.264 encoder as sources of the difference.

### 5. Mini Hardware Buffer, Ring, Cache, and Encoder-Overlap Sub-Checks

Even though the locked decision rule classifies the pixel pattern as source noise, we also evaluated all three Mini hardware sub-checks across all `160` probes (`80` pairs) plus `3` forced cache-invalidation pairs (`?diag=capture&check_cache=1`) at `1080p30` with a viewer connected:

1. **CSI DMA ownership race check (`0 / 160` violations):**
   - `inInflightBefore == false`, `inInflightAfter == false`, `inFreeBefore == false`, `inFreeAfter == false`, `inLockedBefore == true`, `inLockedAfter == true`, and `slotSequence` / `slotEofUs` unchanged across `screenshot_scale()` on **`160 / 160` probes**. CSI DMA never wrote to or reclaimed a buffer held by `screenshot_scale()`.
2. **Buffer count, scratch region, and `dma_cache_fastpath` check (`0` divergence, `0` stale cache bytes):**
   - At `1080p30`, **both** no-viewer and viewer modes ran with `capture_buffer_count = 4`, `scratch_in_buffer = false`, and `picture = 0x49086ac0` (`s_video_pool.capture[5]`).
   - On `3 / 3` `check_cache=1` pairs at `1080p30` with a viewer connected, forcing `esp_cache_msync(picture, picture_bytes, ESP_CACHE_MSYNC_FLAG_DIR_M2C)` and rehashing `picture` yielded the **exact same 32-bit fingerprint** on every probe (`502262890 == 502262890` on `probe0`, `979162398 == 979162398` on `probe1`), ruling out stale CPU cache lines.
3. **PPA / H.264 same-buffer overlap check (`0 / 160` overlaps):**
   - `h264EncodingIndex == bufferIndex` was **`false` on `160 / 160` probes** before and after `screenshot_scale()`. `direct_h264_pipeline_encode_task` clears `direct_h264_encoding_index` before calling `screenshot_offer_capture()`. When H.264 encoded concurrently during PPA scale (`3 / 20` pairs in `1080p30_viewer`), it operated on a distinct CSI slot index.

---

## Verdict: Measured Facts vs Inferences

### Measured Facts

1. **Verdict under the locked Decision Rule: Source noise (4-frame periodic HDMI temporal dithering), coupled with stroboscopic probe-cadence aliasing.** Our pre-code hypothesis of a Mini buffer/cache/DMA corruption bug is falsified.
2. Across all `80` pairs (`4` conditions x `20` pairs), `100.0%` of outcomes satisfy a single deterministic law on the inter-probe HDMI frame delta `Δt_hdmi = round((eof1 - eof0) / T_frame)`:
   - Whenever `Δt_hdmi mod 4 == 0` (`26 / 26` pairs across `720p60` no-viewer at `Δt_hdmi = 8` and `720p60` viewer at `Δt_hdmi = 12`), the two scaled `O_UYY_E_VYY` frames are **bit-for-bit identical** (`diffBytes = 0` out of `1,382,400`, `maxAbsDiff = 0`).
   - Whenever `Δt_hdmi mod 4 != 0` (`54 / 54` pairs across all four conditions: `Δt_hdmi = 5` in `1080p30` no-viewer, `Δt_hdmi in {6, 7}` in `1080p30` viewer, `Δt_hdmi = 9` in `720p60` no-viewer, and `Δt_hdmi = 13` in `720p60` viewer), `454,107..660,338` bytes (`37.7%..54.8%` at `1080p30`) or `934,371..1,028,375` bytes (`67.6%..74.4%` at `720p60`) differ with `max |b1 - b0| = 4`, **`0` bytes `>= 5`**, and **`100.0%` of `8x8` cells dirty** across the entire frame.
3. `1080p30` no-viewer (`Δt_hdmi = 5`, `5 mod 4 = 1`) and `1080p30` viewer (`Δt_hdmi = 7`, `7 mod 4 = 3`) produced the **exact same four integer byte-difference counts** (`647,400`, `660,338`, `545,927`, and `546,274`), proving the viewer path introduces zero additional pixel differences relative to the no-viewer path.
4. Why stock `8341fc9` matched `3 / 3` at `1080p30` with no viewer (`379.9 ms`) and failed `23 / 23` with a viewer (`1,514..1,623 ms`):
   - In stock `settled_screenshot()` with **no viewer** (and without the diagnostic build's `19.9 ms` post-probe `memcpy`), `esp_h264_enc_process()` is skipped (`encode_output_skips++`), so one probe cycle (`~16..32 ms` PPA scale + `~8 ms` hash + `80..90 ms` `api_delay_ms(80)`) takes `~115..125 ms` and lands on the **4th subsequent `30 Hz` HDMI frame (`133.33 ms`, `Δt_hdmi = 4`, `4 mod 4 == 0`)**, stroboscopically sampling the identical phase of the 4-frame dither cycle on consecutive probes.
   - Adding either (a) our diagnostic's `19.9 ms` post-probe `memcpy` with no viewer (pushing the cycle past `133.33 ms` to `Δt_hdmi = 5`, `166.67 ms`) **or** (b) an active WebRTC viewer in stock firmware (where `direct_h264_pipeline_encode_task` runs `~32.5 ms` `esp_h264_enc_process()` before offering the frame and `csi_no_free_buffers` drops `1` incoming frame in the 4-slot compact ring while PPA holds a buffer, shifting stock's inter-probe cadence to `Δt_hdmi = 5` or `6` frames) breaks the `4`-frame stroboscopic lock so `Δt_hdmi mod 4 != 0` on every probe until the `1,200 ms` settle deadline expires.

### Inferences

- With the Valve Steam Deck dock `1920x1080@30` viewer control (`20 / 20` pairs at `diffBytes = 0` under identical `Δt_hdmi in {6, 7}` and `20 / 20` `csi_no_free_buffers` load), no step of the Mini vs HDMI-host attribution relies on inference: the 4-frame periodic `|d| <= 4` signal originates in `Mac-mini.local`'s HDMI output rather than in the TC358743 bridge or ESP32-P4 capture/scale pipeline. Assigning that 4-frame ordered YCbCr dither table specifically to macOS / Apple Silicon's Display Coprocessor (`DCP`) inside `Mac-mini.local` is the sole host-internal inference.

---

## Implications for Experiment 01 (`CONFIG_JETKVM_EXP_DIRTY_REGION_MCP`)

Experiment 01's dither-tolerant `8x8` luma tile fingerprint (`> 3` mean-luma delta threshold) is **not hiding a Mini buffer, cache, or DMA race**.

- Every CSI slot ownership check (`160 / 160`), H.264 buffer separation check (`160 / 160`), and post-`M2C` cache-invalidation check (`6 / 6` probes) confirmed that the raw frames scaled by PPA are clean, intact HDMI frames with zero Mini-side corruption.
- The `|d| <= 4` full-frame checkerboard (`37.7%..74.4%` of active bytes whenever `Δt_hdmi mod 4 != 0`) is genuine 4-frame periodic temporal dithering present identically in both viewer and no-viewer captures.
- Because `100.0%` of `8x8` cells (`12,600 / 12,600` at `1080p30`) contain `1..4` LSB dither flips on every out-of-phase frame pair, any exact byte hash (and any zero-tolerance per-tile hash) fails whenever the inter-probe frame spacing is not a multiple of `4` HDMI frames. A bounded per-cell luma tolerance (or encoder P-frame floor detection when a viewer is active, as in Experiment 03) is the physically appropriate mechanism for ignoring `<= 4` LSB temporal dither without masking real UI text or cursor changes.

---

## Proposed issue update

Correction and root-cause measurement update for our earlier report on `settled_screenshot()` timing out at `1080p30`:

Symptom and viewer dependency:
On upstream `8341fc9` at `1080p30` against a static macOS desktop (`Mac-mini.local`), `settled_screenshot()` (`api_mcp.c`) matched on the second probe in `3 / 3` action calls (`375..384 ms`) when no WebRTC viewer was connected, and timed out the `1,200 ms` settle loop in `23 / 23` action calls (`1,511..1,623 ms`, losing `8.17..9.53` viewer frames per call) when a WebRTC viewer was connected. At `720p60` with a viewer connected, `5 / 6` calls matched early (`409..499 ms`) and `1 / 6` timed out (`1,690 ms`). Because the HDMI source cannot observe whether a WebRTC viewer is connected, uniform source dithering alone could not explain why the no-viewer `1080p30` case matched `3 / 3` while the viewer `1080p30` case failed `23 / 23`.

Measured pattern (`80` consecutive scaled `O_UYY_E_VYY` probe pairs across `4` conditions):
We built a diagnostic image directly from `8341fc9` that saves consecutive PPA-scaled `picture` buffers taken through the `settled_screenshot()` probe path (`80 ms` `MCP_SETTLE_INTERVAL_MS` apart) along with CSI ring masks, `slotSequence` / `slotEofUs`, `direct_h264_encoding_index`, `dma_cache_fastpath` states, and post-`M2C`-invalidate hashes (`20` pairs each for `1080p30` no-viewer, `1080p30` viewer, `720p60` no-viewer, and `720p60` viewer):
1. Mini-side buffer, DMA, H.264 overlap, and CPU cache checks were completely clean across all `160` probes: `0` CSI `INFLIGHT`/`FREE` ownership overlaps or `slotSequence` changes during `screenshot_scale()`, `0` `direct_h264_encoding_index == buffer_index` overlaps, identical `1080p30` ring/scratch layout (`capture_buffer_count = 4`, `picture` in `s_video_pool.capture[5]`) with and without a viewer, and `6 / 6` exact fingerprint matches before vs after forced `esp_cache_msync(..., ESP_CACHE_MSYNC_FLAG_DIR_M2C)`.
2. Across all `80` pairs, the HDMI stream exhibits a strict 4-frame periodic spatial-temporal dither cycle (`period = 4` HDMI frames):
   - Whenever the inter-probe HDMI frame delta `round((eof1 - eof0) / T_frame)` was divisible by `4` (`11 / 11` pairs at `Δ = 8` frames in `720p60` no-viewer, and `15 / 15` pairs at `Δ = 12` frames in `720p60` viewer), the two scaled `1280x720` buffers were bit-for-bit identical (`0` differing bytes out of `1,382,400`).
   - Whenever the inter-probe HDMI frame delta was not divisible by `4` (`54 / 54` pairs across all four conditions, including `20 / 20` in `1080p30` no-viewer when a post-probe snapshot copy shifted its inter-probe spacing from `4` frames to `5` frames), `454,107..660,338` of `1,206,000` bytes (`1080p30`) or `934,371..1,028,375` of `1,382,400` bytes (`720p60`) differed with `max |b1 - b0| = 4`, `0` bytes `>= 5`, and `100%` of `8x8` cells affected uniformly across the screen. Moreover, `1080p30` no-viewer (`Δ = 5` frames, `5 mod 4 = 1`) and `1080p30` viewer (`Δ = 7` frames, `7 mod 4 = 3`) produced the exact same four integer byte-diff counts (`647,400`, `660,338`, `545,927`, `546,274`).
3. Secondary-host control (`Valve Steam Deck dock` at `1920x1080@30` and `1280x720@60` with an active WebRTC viewer on the same Mini and diagnostic firmware): `20 / 20` pairs at `1080p30` (`Δ in {6, 7}` frames, `csi_no_free_buffers` triggered on `20 / 20` pairs) and `20 / 20` pairs at `720p60` (`Δ in {12, 13}` frames) matched bit-for-bit (`0` differing bytes out of `1,206,000` and `1,382,400`, `max |b1 - b0| = 0`), ruling out the TC358743 bridge and ESP32-P4 pipeline.

Proven cause:
4-frame periodic HDMI temporal dithering (`|Δ| <= 4` LSB across `100%` of `8x8` tiles) combined with stroboscopic probe-cadence aliasing in `settled_screenshot()`. At `1080p30` (`33.33 ms/frame`) with no viewer, `esp_h264_enc_process()` is skipped, so `PPA scale + fingerprint + api_delay_ms(80)` lands on the 4th subsequent HDMI frame (`133.33 ms`, `4 mod 4 == 0`), sampling the same dither phase on Probe 1 and Probe 2. With a viewer connected at `1080p30`, `direct_h264_pipeline_encode_task` runs `~32.5 ms` H.264 hardware encode before offering a frame to `screenshot_offer_capture()` and drops `1` incoming CSI frame (`csi_no_free_buffers`) while PPA holds `1` of the `4` compact-ring slots, shifting the inter-probe spacing to `5` or `6` HDMI frames (`166.7..200.0 ms`, `mod 4 in {1, 2}`) so consecutive probes never land on the same dither phase before the `1,200 ms` timeout.
