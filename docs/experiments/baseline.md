# Phase 1 Stock Baseline

## Bench Configuration and Recovery Proof

- **Target unit:** `mac-mini-kvm` (`http://192.168.1.111`, SKU `jetkvm-mini-wireless`, device ID `80f1b2dbb4ec`, ESP32-P4 rev 3, 32 MB PSRAM, 16 MB flash, ESP32-C5 Wi-Fi over SDIO).
- **HDMI and USB target host:** `Mac-mini.local` (`192.168.1.110`), serving deterministic fullscreen workloads (`static`, `terminal`, `video` via `ffmpeg` `testsrc2` 1080p60 MP4, and `latency`) from `host_workload_agent.py` on port `18991`.
- **Protected unit:** `alexandria-kvm` (`192.168.1.199` / `100.81.121.43`) was never queried for flashing or reconfigured.
- **Viewer harness:** Linux Chromium `156.0.8078.149` inside `jetkvm-bench-runner:local` with `SystemInfo.getInfo` confirming `videoDecoding == []` (pure software H.264 decode per `kf-500`).
- **Stock commit and image:** `029bedb` (`0.5.26-g0d04c`, `BOARD=wifi`, `MEMORY_OWNERS=1`, `VIDEO_TUNING=1`, `6,153,616` B, ELF SHA-256 `17b2f5bfe02865f79f4911fd111a56fb577f048c715b66563e708ba1b0abae11`, binary SHA-256 `ffe1347f508c1c6bf53d97fce69a474f4ef92e9c5ca84bcb6b015041b68ce9c1`).
- **Pre-experiment recovery proof:**
  1. Flashed stock `0.5.26-g0d04c` remotely over local HTTP update server (`offerVersion: 99.0.1`), confirmed boot in `69.0 s`.
  2. Flashed deliberate bad-boot image `0.5.26-badboot` (`6,153,664` B, binary SHA-256 `69f9a289f8b85a905898586656a43c22615c4b628f365bed807c646c5da5b59d`, calling `esp_restart()` before `esp_ota_mark_app_valid_cancel_rollback()`). Confirmed ESP-IDF second-stage bootloader rejected `ESP_OTA_IMG_PENDING_VERIFY` and rolled back to `0.5.26-g0d04c` automatically in `93.7 s`.
  3. Re-flashed stock `0.5.26-g0d04c` (`offerVersion: 99.0.3`) into the aborted slot and confirmed clean boot in `68.8 s`.

## Stock Tailscale-ON Peer Admission Failure (Measured Fact)

On stock `029bedb` with Tailscale enabled on `mac-mini-kvm`, `psramFree` drops to `5,848,200` B (`-181,112` B below the `6,029,312` B requirement of `4,194,304` B `JETKVM_MEMORY_PSRAM_ADMISSION_FLOOR_BYTES` plus `1,835,008` B `peer_materialization_bytes`).

| Condition | Trials | Answered | Connected | `wsOpenToFirstFrameMs` |
| --- | --- | --- | --- | --- |
| Stock `0.5.26-g0d04c`, Tailscale ON | 3 | `0 / 3` | `0 / 3` | `[null, null, null]` (10 s browser timeout, `admissionDenials` incremented on every offer) |

To measure the stock video, HID, MCP, and `combined_load` baselines without peer-admission refusal, Tailscale was paused via `setTailscaleConfig({ enabled: false, authKey: "" })` during stock measurements and restored afterward. The dedicated fix branch `fix/signaling-socket-contention` (`00-signaling-socket-contention.md`) eliminates this deficit with Tailscale enabled.

## Signaling Open to First Decoded Frame (Tailscale Paused on Stock)

| Mode | Metric | Mean (ms) | Spread (ms) | Raw Runs (ms) |
| --- | --- | --- | --- | --- |
| `1080p30` | WS 101 open to SDP answer | 62.25 | 13 | `[58, 69, 56, 66]` |
| `1080p30` | WS 101 open to first decoded frame | 772.75 | 198 | `[681, 874, 676, 860]` |
| `1080p30` | Page navigation to first decoded frame | 1478.25 | 190 | `[1390, 1577, 1387, 1559]` |
| `720p60` | WS 101 open to SDP answer | 68.00 | 39 | `[59, 58, 97, 58]` |
| `720p60` | WS 101 open to first decoded frame | 660.50 | 230 | `[630, 587, 608, 817]` |
| `720p60` | Page navigation to first decoded frame | 1384.75 | 180 | `[1336, 1345, 1342, 1516]` |

## Screen Workloads (3 x 8 s Windows per Mode and Workload)

### `1080p30`

| Workload | Metric | Mean | Spread | Raw Runs |
| --- | --- | --- | --- | --- |
| Static desktop | Encode time/frame (ms) | 32.863 | 0.004 | `[32.864, 32.860, 32.864]` |
| Static desktop | P-frame encode time (ms) | 32.886 | 0.004 | `[32.887, 32.883, 32.887]` |
| Static desktop | Max P-frame encode time (ms) | 33.154 | 0.297 | `[33.186, 32.990, 33.287]` |
| Static desktop | Encoder FPS | 30.00 | 0.12 | `[30.04, 29.92, 30.03]` |
| Static desktop | Browser decoded FPS | 30.12 | 0.13 | `[30.04, 30.17, 30.15]` |
| Static desktop | Bitrate (kbps) | 566.6 | 1.6 | `[566.1, 566.1, 567.7]` |
| Static desktop | Mean QP | 28.00 | 0.00 | `[28, 28, 28]` |
| Static desktop | Browser lost packets | 0 | 0 | `[0, 0, 0]` |
| Static desktop | Browser NACK count | 0.00 | 0.00 | `[0, 0, 0]` |
| Static desktop | Browser freeze count | 0 | 0 | `[0, 0, 0]` |
| Static desktop | Browser freeze duration (ms) | 0 | 0 | `[0, 0, 0]` |
| Scrolling terminal | Encode time/frame (ms) | 32.847 | 0.020 | `[32.856, 32.850, 32.836]` |
| Scrolling terminal | P-frame encode time (ms) | 32.939 | 0.013 | `[32.944, 32.942, 32.931]` |
| Scrolling terminal | Max P-frame encode time (ms) | 33.250 | 0.099 | `[33.187, 33.286, 33.278]` |
| Scrolling terminal | Encoder FPS | 29.37 | 0.04 | `[29.39, 29.38, 29.35]` |
| Scrolling terminal | Browser decoded FPS | 29.17 | 0.38 | `[29.39, 29.01, 29.10]` |
| Scrolling terminal | Bitrate (kbps) | 11711.5 | 412.5 | `[11921.4, 11704.2, 11508.9]` |
| Scrolling terminal | Mean QP | 37.65 | 0.24 | `[37.73, 37.73, 37.49]` |
| Scrolling terminal | Browser lost packets | 0 | 0 | `[0, 0, 0]` |
| Scrolling terminal | Browser NACK count | 3.33 | 5.00 | `[0, 5, 5]` |
| Scrolling terminal | Browser freeze count | 0 | 0 | `[0, 0, 0]` |
| Scrolling terminal | Browser freeze duration (ms) | 0 | 0 | `[0, 0, 0]` |
| Fullscreen video | Encode time/frame (ms) | 32.909 | 0.000 | `[32.909, 32.909, 32.909]` |
| Fullscreen video | P-frame encode time (ms) | 32.918 | 0.001 | `[32.918, 32.918, 32.917]` |
| Fullscreen video | Max P-frame encode time (ms) | 33.086 | 0.047 | `[33.064, 33.083, 33.111]` |
| Fullscreen video | Encoder FPS | 30.03 | 0.03 | `[30.03, 30.04, 30.01]` |
| Fullscreen video | Browser decoded FPS | 30.03 | 0.28 | `[30.03, 30.17, 29.89]` |
| Fullscreen video | Bitrate (kbps) | 9864.1 | 316.9 | `[10014.1, 9881, 9697.2]` |
| Fullscreen video | Mean QP | 28.00 | 0.00 | `[28, 28, 28]` |
| Fullscreen video | Browser lost packets | 0 | 0 | `[0, 0, 0]` |
| Fullscreen video | Browser NACK count | 0.33 | 1.00 | `[0, 1, 0]` |
| Fullscreen video | Browser freeze count | 0 | 0 | `[0, 0, 0]` |
| Fullscreen video | Browser freeze duration (ms) | 0 | 0 | `[0, 0, 0]` |

### `720p60`

| Workload | Metric | Mean | Spread | Raw Runs |
| --- | --- | --- | --- | --- |
| Static desktop | Encode time/frame (ms) | 14.532 | 0.001 | `[14.532, 14.532, 14.531]` |
| Static desktop | P-frame encode time (ms) | 14.546 | 0.002 | `[14.547, 14.546, 14.545]` |
| Static desktop | Max P-frame encode time (ms) | 14.649 | 0.006 | `[14.645, 14.650, 14.651]` |
| Static desktop | Encoder FPS | 59.97 | 0.14 | `[59.95, 60.05, 59.91]` |
| Static desktop | Browser decoded FPS | 59.89 | 0.64 | `[59.95, 60.18, 59.54]` |
| Static desktop | Bitrate (kbps) | 469.7 | 3.4 | `[471, 470.6, 467.6]` |
| Static desktop | Mean QP | 28.00 | 0.00 | `[28, 28, 28]` |
| Static desktop | Browser lost packets | 0 | 0 | `[0, 0, 0]` |
| Static desktop | Browser NACK count | 0.67 | 2.00 | `[2, 0, 0]` |
| Static desktop | Browser freeze count | 0 | 0 | `[0, 0, 0]` |
| Static desktop | Browser freeze duration (ms) | 0 | 0 | `[0, 0, 0]` |
| Scrolling terminal | Encode time/frame (ms) | 14.543 | 0.005 | `[14.541, 14.546, 14.542]` |
| Scrolling terminal | P-frame encode time (ms) | 14.570 | 0.006 | `[14.566, 14.572, 14.572]` |
| Scrolling terminal | Max P-frame encode time (ms) | 14.821 | 0.232 | `[14.951, 14.793, 14.719]` |
| Scrolling terminal | Encoder FPS | 59.47 | 0.40 | `[59.45, 59.68, 59.28]` |
| Scrolling terminal | Browser decoded FPS | 59.68 | 0.21 | `[59.57, 59.68, 59.78]` |
| Scrolling terminal | Bitrate (kbps) | 11880.6 | 88.0 | `[11855, 11937.4, 11849.4]` |
| Scrolling terminal | Mean QP | 39.65 | 0.14 | `[39.73, 39.62, 39.59]` |
| Scrolling terminal | Browser lost packets | 0 | 0 | `[0, 0, 0]` |
| Scrolling terminal | Browser NACK count | 0.00 | 0.00 | `[0, 0, 0]` |
| Scrolling terminal | Browser freeze count | 0 | 0 | `[0, 0, 0]` |
| Scrolling terminal | Browser freeze duration (ms) | 0 | 0 | `[0, 0, 0]` |
| Fullscreen video | Encode time/frame (ms) | 14.558 | 0.004 | `[14.560, 14.559, 14.556]` |
| Fullscreen video | P-frame encode time (ms) | 14.563 | 0.004 | `[14.565, 14.564, 14.561]` |
| Fullscreen video | Max P-frame encode time (ms) | 14.664 | 0.032 | `[14.682, 14.661, 14.650]` |
| Fullscreen video | Encoder FPS | 59.99 | 0.17 | `[60.02, 60.06, 59.89]` |
| Fullscreen video | Browser decoded FPS | 60.03 | 0.30 | `[59.89, 60.19, 60.02]` |
| Fullscreen video | Bitrate (kbps) | 6695.1 | 141.3 | `[6774.1, 6678.4, 6632.8]` |
| Fullscreen video | Mean QP | 28.00 | 0.00 | `[28, 28, 28]` |
| Fullscreen video | Browser lost packets | 0 | 0 | `[0, 0, 0]` |
| Fullscreen video | Browser NACK count | 0.00 | 0.00 | `[0, 0, 0]` |
| Fullscreen video | Browser freeze count | 0 | 0 | `[0, 0, 0]` |
| Fullscreen video | Browser freeze duration (ms) | 0 | 0 | `[0, 0, 0]` |

## HID Input Latency (HID Keypress Send to First Changed Decoded Frame)

Each run fires 4 visual patch-toggle keypress probes (`12` probes per mode) after 1 warm-up probe.

| Mode | Aggregation | Mean (ms) | Spread (ms) | Raw Values (ms) |
| --- | --- | --- | --- | --- |
| `1080p30` | 3 run means (4 probes/run) | 140.99 | 2.43 | `[141.95, 141.50, 139.52]` |
| `1080p30` | All 12 probes | 140.99 | 15.6 | `[143.8, 136.8, 149.2, 138, 143.4, 140.9, 142.5, 139.2, 133.6, 137.9, 144.9, 141.7]` |
| `720p60` | 3 run means (4 probes/run) | 111.80 | 54.00 | `[121.20, 134.10, 80.10]` |
| `720p60` | All 12 probes | 111.80 | 180.6 | `[93.3, 95.8, 165.5, 130.2, 86.2, 97.4, 100.7, 252.1, 76.7, 85.4, 71.5, 86.8]` |

Note on `720p60` spread: two single probes (`165.5 ms` and `252.1 ms`) coincided with periodic background host polling on `Mac-mini.local`. In the prior uncontended 3-run pass, `720p60` run means were `[80.15, 85.62, 85.18]` ms (mean `83.65 ms`, spread `5.47 ms`), matching Run 3 above (`80.10 ms`).

## MCP Tool Call Wall Times and Viewer Frames Lost per Screenshot

### Viewer Frame Loss During `screenshot` and `zoom`

| Mode | Tool | Metric | Mean | Spread | Raw Runs |
| --- | --- | --- | --- | --- | --- |
| `1080p30` | `screenshot` | Viewer frames lost / call | 1.568 | 0.395 | `[1.305, 1.700, 1.700]` |
| `1080p30` | `screenshot` | Encoder frames lost / call | 1.568 | 1.000 | `[1.305, 1.200, 2.200]` |
| `1080p30` | `screenshot` | Peak P-encode time during call (ms) | 67.917 | 2.385 | `[67.234, 67.066, 69.451]` |
| `1080p30` | `zoom` | Viewer frames lost / call | 1.328 | 1.895 | `[2.510, 0.615, 0.860]` |
| `1080p30` | `zoom` | Encoder frames lost / call | 0.662 | 0.650 | `[1.010, 0.615, 0.360]` |
| `1080p30` | `zoom` | Peak P-encode time during call (ms) | 37.945 | 0.026 | `[37.954, 37.954, 37.928]` |
| `720p60` | `screenshot` | Viewer frames lost / call | 1.590 | 2.690 | `[0, 2.080, 2.690]` |
| `720p60` | `screenshot` | Encoder frames lost / call | 1.730 | 1.770 | `[0.920, 1.580, 2.690]` |
| `720p60` | `screenshot` | Peak P-encode time during call (ms) | 31.374 | 1.465 | `[32.091, 30.626, 31.404]` |
| `720p60` | `zoom` | Viewer frames lost / call | 1.530 | 2.830 | `[0, 1.760, 2.830]` |
| `720p60` | `zoom` | Encoder frames lost / call | 0.110 | 0.330 | `[0, 0, 0.330]` |
| `720p60` | `zoom` | Peak P-encode time during call (ms) | 25.991 | 16.240 | `[31.404, 31.404, 15.164]` |

Mechanism note: on `1080p30`, `settled_screenshot()` in `api_mcp.c` hashes exact raw YUV420 bits (`video_screenshot_fingerprint()`). Apple Silicon HDMI temporal dithering (+/-1 LSB) prevents consecutive frames from ever producing equal fingerprints at `1080p30`, so every input tool (`move_mouse`, `click`, `drag`, `scroll`, `press_key`, `type_text`, `paste_text`) burns the full `1,200 ms` `MCP_SETTLE_TIMEOUT_US` (~15 PPA probe captures) before encoding the final JPEG.

### MCP Tool Wall Time and Response Bytes (`1080p30`)

| Tool | Wall Mean (ms) | Wall Spread (ms) | Raw Wall (ms) | Mean Bytes | Spread Bytes |
| --- | --- | --- | --- | --- | --- |
| `device_status` | 25.47 | 3.97 | `[28.0, 24.3, 24.1]` | 1177 | 0 |
| `network_summary` | 33.58 | 6.95 | `[37.8, 32.1, 30.9]` | 5592 | 362 |
| `audit_query` | 54.42 | 20.46 | `[47.9, 47.4, 67.9]` | 3912 | 6 |
| `list_methods` | 17.89 | 3.92 | `[19.6, 18.4, 15.7]` | 2754 | 0 |
| `call_method` | 18.91 | 3.49 | `[19.5, 20.4, 16.9]` | 653 | 0 |
| `move_mouse` | 1536.87 | 14.04 | `[1545.1, 1531.1, 1534.4]` | 77593 | 0 |
| `click` | 1595.47 | 30.71 | `[1584.2, 1587.4, 1614.9]` | 77952 | 172 |
| `drag` | 1820.15 | 2.73 | `[1821.9, 1819.2, 1819.4]` | 77748 | 228 |
| `scroll` | 1585.17 | 1.95 | `[1585.7, 1585.9, 1583.9]` | 78168 | 68 |
| `press_key` | 2096.66 | 1444.73 | `[3059.0, 1614.3, 1616.7]` | 77744 | 468 |
| `type_text` | 1623.11 | 110.53 | `[1696.0, 1587.8, 1585.5]` | 77982 | 240 |
| `copy_text` | 29.80 | 17.89 | `[25.7, 40.8, 22.9]` | 107 | 96 |
| `paste_text` | 1625.17 | 13.27 | `[1628.7, 1630.0, 1616.8]` | 78144 | 240 |
| `terminal` | 401.12 | 82.88 | `[454.7, 376.8, 371.8]` | 110 | 0 |
| `zoom` | 83.02 | 129.60 | `[83.2, 102.3, 169.5, 43.3, 39.9, 59.9]` | 5163 | 0 |
| `screenshot` | 697.04 | 1507.02 | `[217.9, 247.5, 1717.8, 241.7, 1546.5, 210.8]` | 206388 | 2416 |

Uncontended `screenshot` subset at `1080p30` (excluding `2` call(s) queued behind external host daemon `/api/mcp` lock): mean `229.48 ms`, spread `36.76 ms`, raw `[217.9, 247.5, 241.7, 210.8]`.

### MCP Tool Wall Time and Response Bytes (`720p60`)

| Tool | Wall Mean (ms) | Wall Spread (ms) | Raw Wall (ms) | Mean Bytes | Spread Bytes |
| --- | --- | --- | --- | --- | --- |
| `device_status` | 37.65 | 43.91 | `[66.1, 22.2, 24.7]` | 1176 | 0 |
| `network_summary` | 33.60 | 7.01 | `[36.9, 29.9, 34.0]` | 6101 | 33 |
| `audit_query` | 84.22 | 34.08 | `[103.8, 79.2, 69.7]` | 3899 | 44 |
| `list_methods` | 26.51 | 24.41 | `[16.9, 21.4, 41.3]` | 2754 | 0 |
| `call_method` | 19.86 | 0.70 | `[19.6, 19.7, 20.3]` | 652 | 0 |
| `move_mouse` | 434.39 | 20.52 | `[447.0, 429.7, 426.5]` | 138209 | 0 |
| `click` | 489.05 | 14.63 | `[486.8, 497.5, 482.9]` | 138373 | 444 |
| `drag` | 725.30 | 10.90 | `[719.4, 730.3, 726.2]` | 138212 | 0 |
| `scroll` | 483.11 | 47.58 | `[469.7, 513.6, 466.0]` | 138423 | 540 |
| `press_key` | 518.08 | 56.30 | `[555.1, 498.8, 500.4]` | 138352 | 444 |
| `type_text` | 501.69 | 25.18 | `[517.0, 491.8, 496.3]` | 138169 | 96 |
| `copy_text` | 20.53 | 5.61 | `[24.2, 18.6, 18.7]` | 75 | 0 |
| `paste_text` | 535.02 | 76.89 | `[577.1, 500.3, 527.7]` | 138668 | 444 |
| `terminal` | 396.28 | 38.17 | `[392.3, 417.4, 379.2]` | 110 | 0 |
| `zoom` | 55.12 | 40.83 | `[41.9, 53.8, 44.6, 82.8, 46.2, 61.3]` | 19001 | 1392 |
| `screenshot` | 624.18 | 2020.03 | `[350.3, 338.3, 2263.1, 243.0, 268.1, 282.2]` | 318709 | 4384 |

Uncontended `screenshot` subset at `720p60` (excluding `1` call(s) queued behind external host daemon `/api/mcp` lock): mean `296.40 ms`, spread `107.28 ms`, raw `[350.3, 338.3, 243.0, 268.1, 282.2]`.

## Combined Load (`--list=short`, 3 Runs on Stock `0.5.26-g0d04c`)

Command flags: `--list=short --without=cloud,tailscale,wireguard,hid,httpsMountDisk,tfMountCdrom,audio,microphone,camera` on `mac-mini-kvm` (`wifi` board).

| Metric | Mean | Spread | Run 1 | Run 2 | Run 3 |
| --- | --- | --- | --- | --- | --- |
| Verdict | `3 / 3 PASS` | 0 | `PASS` | `PASS` | `PASS` |
| Walk duration (s) | 202.67 | 1.00 | 202 | 203 | 203 |
| Usability glitches (count) | 0.33 | 1 | 1 (`3 s` upload < 1 MB/s) | 0 | 0 |
| `uploadBytesPerSecond` median (KiB/s) | 1363.33 | 2046 | 0 | 2044 | 2046 |
| `video` peak internal / PSRAM (KiB) | 21.70 / 1157.07 | 0.0 / 0.4 | 21.7 / 1156.8 | 21.7 / 1157.2 | 21.7 / 1157.2 |
| `video` kept bytes after off | 0 | 0 | 0 | 0 | 0 |
| `mqtt` peak internal / PSRAM (KiB) | 8.83 / 84.20 | 4.7 / 0.0 | 5.7 / 84.2 | 10.4 / 84.2 | 10.4 / 84.2 |
| `mqtt` kept bytes after off | 38.67 | 116 | 116 | 0 | 0 |
| `https` peak internal / PSRAM (KiB) | 3.30 / 1.40 | 0.0 / 0.0 | 3.3 / 1.4 | 3.3 / 1.4 | 3.3 / 1.4 |
| `https` kept bytes after off | 0 | 0 | 0 | 0 | 0 |
| `storage` peak internal / PSRAM (KiB) | 6.23 / 263.60 | 1.6 / 0.0 | 5.7 / 263.6 | 5.7 / 263.6 | 7.3 / 263.6 |
| `storage` kept bytes after off | 0 | 0 | 0 | 0 | 0 |
| `https on` settle (s) | 2.53 | 0.10 | 2.6 | 2.5 | 2.5 |
| `video on` settle (s) | 2.53 | 0.40 | 2.8 | 2.4 | 2.4 |
| `mqtt on` settle (s) | 10.87 | 1.00 | 10.6 | 10.5 | 11.5 |
| `upload off` settle (s) | 5.60 | 0.70 | 5.9 | 5.7 | 5.2 |
