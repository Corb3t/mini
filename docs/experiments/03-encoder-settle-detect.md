# Experiment 03: Settle Detection from Encoder Output

## Pre-Code Design Contract

### Hypothesis
Stock `settled_screenshot()` in `api_mcp.c` polls `api_screenshot()` with `fingerprint_only = true` every `80 ms` up to `1,200 ms`. Each probe holds a CSI capture buffer while PPA SRM downscales the full frame, costing the connected WebRTC viewer ~1 frame per probe, and at `1080p30` +/-1 LSB HDMI temporal dithering prevents exact-bit YUV420 fingerprints from ever matching so every input call burns all ~15 probes (`1,200 ms`) plus 1 final JPEG capture (`~9..15` lost viewer frames per input call).

While a WebRTC viewer is actively connected and receiving hardware H.264 output (`H264_QUALITY_QP_MIN = 28`, `Qstep = 16`), 1-LSB HDMI temporal dither quantizes to zero residual across skip macroblocks, while any real screen motion or UI animation produces non-zero coded macroblocks against the closed-loop reference frame. Replacing `fingerprint_only` PPA probes with a wait for a run of consecutive minimum-size P-frames (`>= 120 ms`, `4` P-frames at `30 fps`, `8` P-frames at `60 fps` within `p_min_bytes + 16 + p_min_bytes / 16` and below `64 + mb_count / 8`) before taking one final screenshot will reduce both settle latency and viewer frames lost to single-capture levels without reporting settled while the screen is still changing. When no viewer is connected, `settled_screenshot()` falls back to stock fingerprint probes.

### Primary Metric
1. **Settle latency / post-action MCP tool wall time (ms)** after UI input (`click`, `press_key`, `move_mouse`) at `1080p30` and `720p60`.
2. **Viewer frames lost per MCP input action** while a WebRTC viewer is connected.

### Kill Criterion
- **Kill the idea if it reports settled while the screen is still changing in any workload.** Tested across four workloads at both `1080p30` and `720p60`:
  1. Static desktop after discrete input change (expected: settles once change completes).
  2. Continuously scrolling terminal text (`60 fps`, expected: `0` settled reports, hits `1,200 ms` timeout).
  3. Fullscreen `60 fps` video playback (expected: `0` settled reports, hits `1,200 ms` timeout).
  4. Adversarial localized `15 Hz` (`60 ms` period) `200x40` badge animation on an otherwise `99%` static desktop (expected: `0` settled reports, hits `1,200 ms` timeout).

### Kconfig Option
- `CONFIG_JETKVM_EXP_ENCODER_SETTLE` (`bool`, `default n`).

## Method

- **Branch:** `exp/03-encoder-settle-detect` off `main` (`029bedb`).
- **Images flashed to `mac-mini-kvm` (`BOARD=wifi`, `MEMORY_OWNERS=1`, `VIDEO_TUNING=1`):**
  - Flag-OFF: `0.5.26-exp03off` (`6,153,632` B, SHA-256 `59ed6cea516cc29ca68c8bcda33f9b5a7c6b6eda9119b6c50c60e5c80af65c25`, `CONFIG_JETKVM_EXP_ENCODER_SETTLE=n`).
  - Flag-ON: `0.5.26-exp03on` (`6,155,184` B, SHA-256 `0abee2da836a37c5f025b95a872097be9b00fa6fa233b451a08cdf9d64d833a5`, `CONFIG_JETKVM_EXP_ENCODER_SETTLE=y`).
- **Protocol:** 3 alternating `off/on` pairs (`off-1`, `on-1`, `off-2`, `on-2`, `off-3`, `on-3`) on `mac-mini-kvm` with Linux Chromium software WebRTC H.264 decode connected across `1080p30` and `720p60`, followed by `combined_load --list=short` on `0.5.26-exp03on`.
- **Workloads per run and mode:**
  - `discreteUi`: 3 UI-mutating actions (`click`, `press_key`, `move_mouse`) on `view-latency` (`640x420` patch toggle + `120x60` pointer box).
  - `staticDither`: 2 `move_mouse` calls on `view-static` (dense multi-column syntax-highlighted IDE screen with hidden cursor).
  - `terminalScroll`: 2 `move_mouse` calls during continuous `60 fps` terminal log scrolling.
  - `fullscreenVideo`: 2 `move_mouse` calls during continuous `60 fps` fullscreen `testsrc2` MP4 playback.
  - `badge15Hz`: 2 `move_mouse` calls while an asynchronous loop mutates only the `200x40` right-column badge every `60 ms` (`~43..44` mutations per window) after `p_min_bytes` has already locked to the `12 B` static floor.
  - `noViewerFallback`: 1 `move_mouse` call after closing the WebRTC browser session.

## Kill Criterion Results

| Workload | Mode | Changing Probes (3 Flag-ON Runs) | `encoder_settled` Count | Observed `p_min` (B) | Observed `p_last` Range (B) | Result |
| --- | --- | --- | --- | --- | --- | --- |
| `terminalScroll` (`60 fps`) | `1080p30` | 6 | `0` (`[0, 0, 0]`) | 12 | `84,656 .. 102,685` | PASS |
| `fullscreenVideo` (`60 fps`) | `1080p30` | 6 | `0` (`[0, 0, 0]`) | 12 | `39,726 .. 43,242` | PASS |
| `badge15Hz` (`200x40 @ 60 ms`) | `1080p30` | 6 | `0` (`[0, 0, 0]`) | 12 | `208 .. 1,508` | PASS |
| `terminalScroll` (`60 fps`) | `720p60` | 6 | `0` (`[0, 0, 0]`) | 12 | `22,052 .. 24,731` | PASS |
| `fullscreenVideo` (`60 fps`) | `720p60` | 6 | `0` (`[0, 0, 0]`) | 12 | `13,103 .. 14,331` | PASS |
| `badge15Hz` (`200x40 @ 60 ms`) | `720p60` | 6 | `0` (`[0, 0, 0]`) | 12 | `35 .. 1,448` | PASS |
| **Total Changing Probes** | **Both** | **36** | **`0` false settles** | **12** | **`35 .. 102,685`** | **PASS** |

When the WebRTC viewer disconnected, `3 / 3` flag-on runs reported `settle=probe_fallback` (`wallMs` mean `1,428.13 ms`, spread `6.60 ms`, raw `[1431.84, 1425.25, 1427.30]` vs flag-off mean `1,422.83 ms`, spread `11.79 ms`, raw `[1425.64, 1427.32, 1415.53]`).

## Alternating A/B Results

### `1080p30`

| Workload | Metric | Flag-OFF Mean (Spread) | Flag-OFF Raw | Flag-ON Mean (Spread) | Flag-ON Raw | Delta |
| --- | --- | --- | --- | --- | --- | --- |
| `discreteUi` (3 calls) | Mean call wall time (ms) | `1556.54` (`7.29`) | `[1553.74, 1554.85, 1561.03]` | `1009.61` (`554.37`) | `[764.15, 946.15, 1318.52]` | `-35.1%` (WIN) |
| `discreteUi` (3 calls) | Viewer frames lost (total) | `26.92` (`1.51`) | `[26.11, 27.62, 27.04]` | `2.86` (`0.71`) | `[3.16, 2.45, 2.96]` | `-89.4%` (`8.97 -> 0.95`/call, WIN) |
| `discreteUi` (3 calls) | Active encode time/frame (ms) | `39.827` (`0.167`) | `[39.817, 39.916, 39.749]` | `34.027` (`0.580`) | `[34.305, 34.051, 33.725]` | `-5.800 ms/frame` (WIN) |
| `staticDither` (2 calls) | Mean call wall time (ms) | `1530.64` (`4.00`) | `[1529.15, 1529.62, 1533.15]` | `1486.58` (`17.06`) | `[1485.91, 1495.44, 1478.38]` | `-2.9%` (timeout on dense text) |
| `staticDither` (2 calls) | Viewer frames lost (total) | `17.16` (`1.85`) | `[17.72, 17.81, 15.96]` | `1.86` (`0.42`) | `[2.11, 1.77, 1.69]` | `-89.2%` (`8.58 -> 0.93`/call, WIN) |
| `staticDither` (2 calls) | Active encode time/frame (ms) | `39.813` (`0.121`) | `[39.737, 39.858, 39.844]` | `33.591` (`0.002`) | `[33.590, 33.592, 33.592]` | `-6.222 ms/frame` (WIN) |
| `terminalScroll` (2 calls) | Viewer frames lost (total) | `17.62` (`2.00`) | `[18.70, 16.70, 17.46]` | `5.62` (`2.75`) | `[5.73, 4.19, 6.94]` | `-68.1%` (WIN) |
| `terminalScroll` (2 calls) | Active encode time/frame (ms) | `37.303` (`1.561`) | `[37.889, 37.693, 36.328]` | `33.401` (`0.247`) | `[33.299, 33.546, 33.357]` | `-3.902 ms/frame` (WIN) |
| `fullscreenVideo` (2 calls) | Viewer frames lost (total) | `16.43` (`0.58`) | `[16.69, 16.11, 16.48]` | `2.08` (`0.30`) | `[2.22, 1.92, 2.10]` | `-87.3%` (WIN) |
| `fullscreenVideo` (2 calls) | Active encode time/frame (ms) | `38.852` (`0.129`) | `[38.922, 38.841, 38.793]` | `33.495` (`0.195`) | `[33.559, 33.561, 33.366]` | `-5.357 ms/frame` (WIN) |
| `badge15Hz` (2 calls) | Viewer frames lost (total) | `18.42` (`0.20`) | `[18.45, 18.50, 18.30]` | `2.28` (`1.40`) | `[3.10, 2.04, 1.70]` | `-87.6%` (WIN) |
| `badge15Hz` (2 calls) | Active encode time/frame (ms) | `39.178` (`2.224`) | `[39.853, 37.729, 39.953]` | `33.589` (`0.008`) | `[33.585, 33.589, 33.593]` | `-5.589 ms/frame` (WIN) |

### `720p60`

| Workload | Metric | Flag-OFF Mean (Spread) | Flag-OFF Raw | Flag-ON Mean (Spread) | Flag-ON Raw | Delta |
| --- | --- | --- | --- | --- | --- | --- |
| `discreteUi` (3 calls) | Mean call wall time (ms) | `797.08` (`638.68`) | `[724.05, 514.25, 1152.93]` | `675.76` (`467.84`) | `[967.12, 499.28, 560.87]` | Inconclusive (`9/9` settled in `121..653 ms`, spreads overlap) |
| `discreteUi` (3 calls) | Viewer frames lost (total) | `0.47` (`1.22`) | `[0.00, 0.20, 1.22]` | `0.33` (`0.68`) | `[0.68, 0.00, 0.32]` | Inconclusive (`< 0.5` frames) |
| `discreteUi` (3 calls) | Active encode time/frame (ms) | `15.966` (`0.322`) | `[15.936, 15.820, 16.142]` | `14.980` (`0.253`) | `[14.836, 15.089, 15.016]` | `-0.986 ms/frame` (WIN) |
| `staticDither` (2 calls) | Mean call wall time (ms) | `793.25` (`276.07`) | `[967.38, 691.31, 721.06]` | `1153.30` (`912.34`) | `[1441.65, 1465.30, 552.96]` | Inconclusive (`p_last = 31..34 B` vs `28 B` threshold) |
| `staticDither` (2 calls) | Viewer frames lost (total) | `1.49` (`3.50`) | `[0.12, 3.62, 0.72]` | `0.11` (`0.32`) | `[0.00, 0.00, 0.32]` | Inconclusive (spreads overlap) |
| `badge15Hz` (2 calls) | Viewer frames lost (total) | `4.70` (`4.14`) | `[3.52, 7.36, 3.22]` | `0.01` (`0.02`) | `[0.00, 0.00, 0.02]` | `-99.8%` (WIN) |
| `badge15Hz` (2 calls) | Active encode time/frame (ms) | `16.199` (`0.077`) | `[16.217, 16.151, 16.228]` | `14.729` (`0.009`) | `[14.735, 14.726, 14.727]` | `-1.470 ms/frame` (WIN) |
| `fullscreenVideo` (2 calls) | Active encode time/frame (ms) | `16.299` (`0.013`) | `[16.306, 16.293, 16.298]` | `14.744` (`0.071`) | `[14.771, 14.762, 14.700]` | `-1.555 ms/frame` (WIN) |

## Combined Load Walk (Flag-ON)

- `tools/combined_load` `--list=short` on `0.5.26-exp03on`: **`PASS`** in `3 min 25 s`, `USABILITY: no glitch`, `uploadBytesPerSecond: 2046 KiB/s` median over `12 s`, `0` kept bytes on `https` and `storage` (`256 B` video, `116 B` mqtt, matching stock baseline).

## Verdict

- **Verdict: WIN at `1080p30` (viewer frame preservation, PSRAM encode contention, and `discreteUi` settle latency), INCONCLUSIVE on `720p60` wall time.**
- **Mechanism confirmed:** The ESP32-P4 hardware CAVLC encoder emits exact `12 B` pure-skip P-slices (`00 00 00 01` + slice header + `mb_skip_run`) when all macroblocks quantize to zero residual at `QP >= 28`. Eliminating the `80 ms` `fingerprint_only` PPA SRM downscale probe loop removes `14..15` full-frame PSRAM reads per `1.2 s` settle window, cutting `1080p30` viewer frame loss by `68%..89%` across every workload (`8.97 -> 0.95` lost frames/call on `discreteUi`) and removing `3.9..6.2 ms/frame` of PSRAM bus inflation from concurrent H.264 encodes.
- **Untuned boundary observed:** On `view-static` (dense multi-column syntax-highlighted text), occasional static P-frames measured `31..40 B` (`1` non-skip macroblock out of `3,600..8,160`) against the pre-committed `p_min + 16 + p_min / 16 = 28 B` threshold, causing `staticDither` to wait for the `1,200 ms` timeout on `4 / 6` `720p60` probes and `6 / 6` `1080p30` probes while still avoiding PPA probe frame loss. Per experimental rules, the threshold was not retuned after viewing the data.

## What to Test Next

1. Test a 1-macroblock tolerance (`p_min + 32` = `44 B` at `p_min = 12 B`), or require `3` of `4` frames at `<= 28 B` with none exceeding `44 B`, verifying on `720p60` `badge15Hz` (whose smallest active mutation frame was `35 B` on `1` probe and `51..1,448 B` on the other `5` probes) whether `44 B` preserves `0` false settles on `720p60` localized high-frequency badges.
2. Combine `CONFIG_JETKVM_EXP_ENCODER_SETTLE` with `CONFIG_JETKVM_EXP_DIRTY_REGION_MCP` (Idea 1) so the single post-settle capture also encodes only the changed tile bounding box.
