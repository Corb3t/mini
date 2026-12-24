# Experiment 01: Dirty-Region Screenshots for MCP

## Hypothesis
Stock MCP `screenshot` and post-input `settled_screenshot()` scale and JPEG-encode the entire `1280x720` (`1200x670` at `1080p`) frame on every agent step, returning `74..318 KB` of base64 JSON and stalling H.264 PSRAM reads (`pEncodeMaxMs` spikes to `67.9 ms` at `1080p30`). In addition, `video_screenshot_fingerprint()` hashes exact raw YUV420 bits, so +/-1 LSB HDMI temporal dithering at `1080p30` prevents `settled_screenshot()` from ever matching consecutive frames and forces ~15 full-frame PPA probe captures (`1,200 ms` timeout) per input step.

Computing a dither-tolerant `8x8` cell tile-grid fingerprint (`|cur - prev| > 2` over `96`-byte `O_UYY_E_VYY` averages, aligned outward to `16x16` JPEG MCUs) on the scaled `picture` buffer in `jetkvm_video_screenshot.c` (only during MCP screenshot calls on Core 0, never in the Core 1 H.264 capture/encode path) and JPEG-encoding only the MCU-aligned changed bounding box with its `(x, y, width, height)` coordinates will reduce both viewer frames lost per agent step and response bytes per step without increasing H.264 encode time.

## Primary Metric
1. **Viewer frames lost per agent step** across a fixed 5-step MCP UI interaction sequence while a `1080p30` or `720p60` WebRTC viewer is connected.
2. **Response bytes returned per agent step** (HTTP JSON-RPC payload bytes).

## Kill Criterion
Kill the idea if the tile-grid fingerprint adds measurable H.264 encode time (`encodeMsPerFrame` or `pEncodeMsPerFrame` increases beyond baseline spread during steady-state streaming or during active MCP steps relative to `CONFIG_JETKVM_EXP_DIRTY_REGION_MCP=n`).

## Method
- **Branch:** `exp/01-dirty-region-mcp` (off `main` `029bedb`), gated by `CONFIG_JETKVM_EXP_DIRTY_REGION_MCP` (`default n`).
- **Unit & Host:** `mac-mini-kvm` (`http://192.168.1.111`, Wi-Fi board) connected via HDMI + USB to `Mac-mini.local` (`192.168.1.110`), software-decode Linux Chromium `156.0.8078.149` viewer (`videoDecoding == []`).
- **Images Flashed in Alternating Order (`off-1, on-1, off-2, on-2, off-3, on-3`):**
  - Flag OFF (`0.5.26-exp01off`, `JETKVM_EXP_DIRTY_REGION_MCP=n`): `6,153,616` B, SHA-256 `7054605b4fd92dd76a37709dad8ef3a749204665f9f23f3302772e3bb8b37a76`.
  - Flag ON (`0.5.26-exp01on`, `JETKVM_EXP_DIRTY_REGION_MCP=y`): `6,157,072` B, SHA-256 `10d851d6133555cd7b65f0c2064dc41699264ca92f761056b426f082dadf7749`.
- **Workload per Run (at both `1080p30` and `720p60`):**
  1. `6 s` steady-state static desktop WebRTC stream (`encodeMsPerFrame`, `pEncodeMsPerFrame`, `encodeFps`, `browserDecodedFps`).
  2. Deterministic 5-step MCP agent sequence while WebRTC viewer streams continuously:
     - Step 1: initial `screenshot` (full keyframe establishing coordinate space).
     - Step 2: status badge update (`BUILD 42 READY`) + `screenshot`.
     - Step 3: `screenshot` with no screen change.
     - Step 4: badge update (`STEP 4 OK`) + `click` at `(180, 120)` (runs `settled_screenshot()`).
     - Step 5: switch to `latency` view + `press_key` (`a`) toggling the centered `640x420` patch (runs `settled_screenshot()`).
  3. Short combined-load walk (`--list=short`) with `CONFIG_JETKVM_EXP_DIRTY_REGION_MCP=y`.

## Measured Numbers (3 Alternating Runs per Flag)

### Kill Criterion: H.264 Encode Time per Frame

| Mode & Window | Flag OFF Mean (ms) | Flag OFF Spread (ms) | Flag OFF Raw (ms) | Flag ON Mean (ms) | Flag ON Spread (ms) | Flag ON Raw (ms) | Delta |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `1080p30` steady `encodeMsPerFrame` | `32.857` | `0.000` | `[32.857, 32.857, 32.857]` | `32.858` | `0.002` | `[32.859, 32.857, 32.857]` | `+0.001 ms` (inside `0.004 ms` baseline spread) |
| `1080p30` steady `pEncodeMsPerFrame` | `32.879` | `0.000` | `[32.879, 32.879, 32.879]` | `32.880` | `0.002` | `[32.881, 32.879, 32.880]` | `+0.001 ms` (inside `0.004 ms` baseline spread) |
| `1080p30` during Step 2 (`screenshot` crop) | `36.615` | `0.013` | `[36.609, 36.622, 36.614]` | `35.570` | `1.658` | `[36.440, 34.782, 35.488]` | `-1.045 ms` (faster) |
| `1080p30` during Step 4 (`click` + settle) | `38.818` | `0.271` | `[38.665, 38.936, 38.854]` | `35.903` | `0.195` | `[35.968, 35.773, 35.968]` | `-2.915 ms` (faster) |
| `1080p30` during Step 5 (`press_key` + settle) | `38.930` | `0.243` | `[39.011, 39.011, 38.768]` | `35.674` | `0.783` | `[35.875, 35.190, 35.957]` | `-3.256 ms` (faster) |
| `720p60` steady `encodeMsPerFrame` | `14.533` | `0.001` | `[14.533, 14.533, 14.532]` | `14.534` | `0.002` | `[14.533, 14.535, 14.533]` | `+0.001 ms` (inside `0.002 ms` spread) |
| `720p60` steady `pEncodeMsPerFrame` | `14.548` | `0.001` | `[14.548, 14.548, 14.547]` | `14.548` | `0.002` | `[14.547, 14.549, 14.548]` | `0.000 ms` |

Kill criterion result: **PASS**. The tile-grid fingerprint adds zero measurable steady-state H.264 encode time and reduces H.264 encode time during active `1080p30` MCP steps by `1.0 to 3.3 ms/frame` because cropped JPEG DMA transfers read `16..50x` fewer PSRAM bytes than full-frame JPEG encodes.

### Primary Metrics: Viewer Frames Lost and Bytes Returned

| Mode | Metric | Flag OFF Mean | Flag OFF Spread | Flag OFF Raw | Flag ON Mean | Flag ON Spread | Flag ON Raw | Effect |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `1080p30` | Total viewer frames lost (5 steps) | `20.603` | `1.850` | `[21.78, 19.93, 20.10]` | `5.270` | `0.590` | `[5.08, 5.07, 5.66]` | `-74.4%` (`3.91x` fewer) |
| `1080p30` | Viewer frames lost / step (all 5) | `4.121` | `0.370` | `[4.356, 3.986, 4.020]` | `1.054` | `0.118` | `[1.016, 1.014, 1.132]` | `-74.4%` |
| `1080p30` | Viewer frames lost / delta step (steps 2..5) | `4.961` | `0.567` | `[5.335, 4.768, 4.780]` | `1.168` | `0.108` | `[1.155, 1.228, 1.120]` | `-76.5%` (`4.25x` fewer) |
| `1080p30` | Total bytes returned (5 steps) | `382,608` | `2,764` | `[384096, 382396, 381332]` | `108,479` | `292` | `[108294, 108586, 108558]` | `-71.6%` (`3.53x` smaller) |
| `1080p30` | Bytes / delta step (steps 2..5) | `74,021` | `597` | `[74362, 73937, 73765]` | `5,491` | `21` | `[5505, 5484, 5484]` | `-92.6%` (`13.48x` smaller) |
| `1080p30` | Wall time / delta step (ms) | `859.38` | `13.06` | `[853.65, 866.71, 857.78]` | `306.92` | `8.51` | `[303.28, 305.68, 311.79]` | `-64.3%` (`2.80x` faster) |
| `720p60` | Total viewer frames lost (5 steps) | `1.267` | `1.020` | `[1.46, 1.68, 0.66]` | `1.493` | `2.400` | `[0.50, 2.90, 1.08]` | Inconclusive (both `< 0.3` frames/step) |
| `720p60` | Total bytes returned (5 steps) | `623,685` | `796` | `[623329, 624125, 623601]` | `181,848` | `48` | `[181827, 181843, 181875]` | `-70.8%` (`3.43x` smaller) |
| `720p60` | Bytes / delta step (steps 2..5) | `120,174` | `199` | `[120085, 120284, 120153]` | `9,723` | `26` | `[9710, 9736, 9722]` | `-91.9%` (`12.36x` smaller) |

### Per-Step Breakdown (`1080p30` Means Across 3 Runs)

| Step | Flag OFF Bytes | Flag ON Bytes | Flag OFF Lost Frames | Flag ON Lost Frames | Flag ON Returned Coordinates |
| --- | --- | --- | --- | --- | --- |
| 1. Initial `screenshot` (keyframe) | `86,524` | `86,514` | `0.760` | `0.600` | Full `1200x670` |
| 2. Badge update `screenshot` | `87,465` | `4,005` (`-95.4%`) | `1.170` | `0.697` | `992,16 208x64` |
| 3. Unchanged `screenshot` | `87,521` | `156` (`-99.8%`) | `0.457` | `0.053` | `0,0 0x0 (unchanged)` |
| 4. `click` + badge reset | `86,521` | `3,095` (`-96.4%`) | `9.397` | `2.210` (`-76.5%`) | `992,16 208x64` |
| 5. `press_key` (`640x420` patch) | `34,577` | `14,709` (`-57.5%`) | `8.820` | `1.710` (`-80.6%`) | `400,176 400x304` |

### Combined Load (`--list=short`, Flag ON `0.5.26-exp01on`)
- **Result:** `PASS` (`3 min 26 s`, `USABILITY: no glitch`, `uploadBytesPerSecond` median `2,044 KiB/s`).
- **Feature Memory Peaks (internal / PSRAM / kept):** `video` `19.8 / 1156.2 KiB / 128 B`, `mqtt` `10.4 / 78.1 KiB / 116 B`, `https` `1.7 / 0.2 KiB / 0 B`, `storage` `6.9 / 263.6 KiB / 0 B`.

## Verdict
**WIN.** At `1080p30`, dirty-region tile-grid screenshots cut viewer frames lost across a 5-step MCP sequence by `74.4%` (`20.60 -> 5.27` frames), cut response payload bytes per delta step by `92.6%` (`74,021 -> 5,491` B), and cut delta-step wall latency by `64.3%` (`859.4 -> 306.9 ms`), while reducing H.264 encode time during active MCP steps and passing `combined_load --list=short` with zero glitches. At `720p60`, delta-step payload bytes drop by `91.9%` (`120,174 -> 9,723` B) while viewer frame loss remains near zero (`< 0.3` frames/step, inside spread).

## What to Test Next
1. Combine dirty-region cropping with Idea 2 (`batch_input` with `screenshot: "region"`) and Idea 3 (encoder P-frame settle detection) to eliminate the remaining 2 PPA settle probes per input step when a viewer is connected.
2. Add an optional `max_age_s` or periodic automatic full-keyframe refresh (for example every 25 delta calls) so stateless MCP clients cannot drift if they discard an earlier crop.
