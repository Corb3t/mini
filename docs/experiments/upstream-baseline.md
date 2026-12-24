# True Upstream Baseline (`jetkvm/mini` `8341fc9`)

## Build and Bench Configuration

- **Upstream commit:** `8341fc93493d8d941c3b92edc9a6d523716b76bf` (`upstream/main`: `Clean up combined-load known failures and align usability criteria (#257)`).
- **Target unit:** `mac-mini-kvm` (`http://192.168.1.111`, SKU `jetkvm-mini-wireless`, device ID `80f1b2dbb4ec`, ESP32-P4 rev 3, 32 MB PSRAM, 16 MB flash, ESP32-C5 Wi-Fi over SDIO).
- **HDMI and USB target host:** `Mac-mini.local` (`192.168.1.110`), serving `static`, `terminal`, `video` (`ffmpeg` `testsrc2` 1080p60 MP4), and `latency` workloads on port `18991`.
- **Viewer harness:** Linux Chromium inside `jetkvm-bench-runner:local` with `videoDecoding == []` (pure software H.264 decode per `kf-500`).
- **Firmware image:** `0.5.27-upstream` (`BOARD=wifi`, `USB_DEBUGGING=0`, `MEMORY_OWNERS=1`, `VIDEO_TUNING=1`, `5,801,744` B, ELF SHA-256 `e49c2ce07dd652bce84898e42b10c2b49a9090773815b75020af6fd4a7516672`, binary SHA-256 `38fb21b43c52da91c1604e1a8f29cc7fc668268dd66a59777ad56666dbfb33ee`).

## 1. Tailscale-ON Peer Admission and HTTP Contention (3-Way Comparison)

True upstream `8341fc9` (`5,801,744` B image, without fork Desk Hub / Command Center allocations) passed Tailscale-ON peer admission on all `3 / 3` trials and `3 / 3` trials under 4-worker HTTP keep-alive contention, plus `combined_load --list=short` with Tailscale left ON (`3m21s`, `0` glitches). This proves that `029bedb`'s Tailscale-ON peer-admission denial (`0 / 3`) was caused strictly by the ~`717 KiB` of fork-specific general-PSRAM allocations later reclaimed into `controlArena` and `lvglArena` on `fix/signaling-socket-contention` (`e9d6e5f`).

| Firmware | Tailscale ON Connected | `wsOpenToAnswer` Mean / Spread (`ms`) | `wsOpenToFirstFrame` Mean / Spread (`ms`) | TS ON + 4-Worker HTTP Connected | Contention `wsOpenToAnswer` Mean / Spread (`ms`) | Admission Denials | TS-ON `combined_load` (`short`) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **True Upstream `8341fc9`** (`0.5.27-upstream`) | **`3 / 3`** | `80.67` (`14`) `[86, 72, 84]` | `569.67` (`260`) `[401, 647, 661]` | **`3 / 3`** | `109.00` (`43`) `[94, 96, 137]` | `0` | **`PASS`** (`3m21s`, `0` glitches, `2046 KiB/s`) |
| **Fork Stock `029bedb`** (`0.5.26-g0d04c`) | `0 / 3` | `null` (10 s timeout) | `null` (10 s timeout) | `0 / 3` | `null` (10 s timeout) | `3+` (`-181 KiB` PSRAM) | `FAIL` (`open_peer` refused) |
| **Fork `fix/signaling-socket-contention`** (`e9d6e5f`) | **`3 / 3`** | **`47.33`** (`5`) `[45, 50, 47]` | `537.00` (`140`) `[608, 468, 535]` | **`3 / 3`** | **`52.33`** (`11`) `[58, 47, 52]` | `0` | **`PASS`** (`3m24s`, `0` glitches, `2046 KiB/s`) |

Notice that under 4-worker HTTP keep-alive contention, `fix/signaling-socket-contention` (`52.33 ms` `wsOpenToAnswer`) also cut signaling answer latency by `52.0%` relative to true upstream (`109.00 ms`), due to `max_open_sockets` `8 -> 12`, skipping idle-TLS sweeps when HTTPS is inactive, and waking `webrtc_websocket` immediately on `outbound_push()`.

## 2. `1080p30` `settled_screenshot()` Dithering Timeout Reproduction

On unmodified true upstream `8341fc9`, `settled_screenshot()` (`components/webrtc_transport/api_mcp.c:269-293`) hashes every byte of the `1280x720` (`1,382,400` B) PPA-downscaled `O_UYY_E_VYY` buffer with an exact-word FNV-1a bijection (`video_screenshot_fingerprint()` in `components/jetkvm_video/video_screenshot_geometry.h:172-193`).

- **Without an active WebRTC viewer (`esp_h264_enc_process` idle, `3` calls on `view-static`):** `move_mouse` settled on the second probe in **`379.93 ms`** (spread `8.51 ms`, raw `[380.65, 383.82, 375.31]` ms), producing three identical `78,565` B JPEGs (`0 / 3` timeouts).
- **With an active WebRTC viewer at `1080p30` (`5` targeted calls + `18` baseline MCP input calls = `23 / 23` calls on `view-static`):** **`100%` (`23 / 23`) hit the `1,200 ms` `MCP_SETTLE_TIMEOUT_US` ceiling.**
  - Targeted 5-call probe (`3x move_mouse`, `2x press_key`): wall mean **`1,560.52 ms`** (spread `108.98 ms`, raw `[1533.62, 1522.36, 1514.41, 1623.39, 1608.81]` ms), viewer frames lost mean **`8.922`** (spread `1.36`, raw `[9.53, 9.26, 8.96, 8.17, 8.69]`), encoder frames lost mean **`8.922`** (`[8.53, 9.26, 8.96, 9.17, 8.69]`), `pEncodeMax` **`66.39 ms`** (`2x` frame budget), final JPEG sizes fluctuating `78,184..78,641` B (`[78565, 78641, 78189, 78560, 78184]`).
- **Filed upstream on `jetkvm/mini`:** https://github.com/jetkvm/mini/issues/266

## 3. Signaling Open to First Decoded Frame (Tailscale Paused, Matching Phase 1 Method)

| Mode | Metric | Mean (ms) | Spread (ms) | Raw Runs (ms) |
| :--- | :--- | :--- | :--- | :--- |
| `1080p30` | WS 101 open to SDP answer | `70.25` | `23` | `[69, 59, 82, 71]` |
| `1080p30` | WS 101 open to first decoded frame | `767.00` | `478` | `[895, 837, 429, 907]` |
| `1080p30` | Page navigation to first decoded frame | `1465.25` | `471` | `[1568, 1526, 1148, 1619]` |
| `720p60` | WS 101 open to SDP answer | `74.75` | `35` | `[64, 66, 99, 70]` |
| `720p60` | WS 101 open to first decoded frame | `602.25` | `509` | `[865, 356, 404, 784]` |
| `720p60` | Page navigation to first decoded frame | `1321.25` | `518` | `[1588, 1070, 1143, 1484]` |

## 4. Screen Workloads (`3 x 8 s` Windows per Mode and Workload)

### `1080p30`

| Workload | Encode Time (`ms/frame`) | Max P-Encode (`ms`) | Encoder / Browser FPS | Bitrate (`kbps`) | Mean QP | Lost / NACK / Freezes |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| Static desktop | `32.857` (`0.000`) `[32.857, 32.857, 32.857]` | `32.921` | `30.00 / 30.13` | `528.0` (`0.1`) `[528.0, 528.0, 527.9]` | `28.00` | `0 / 0.67 / 0 (0 ms)` |
| Scrolling terminal | `32.837` (`0.015`) `[32.835, 32.831, 32.846]` | `33.255` | `29.35 / 29.40` | `11849.2` (`104.8`) `[11807.4, 11912.2, 11827.9]` | `37.45` | `0 / 0.33 / 0 (0 ms)` |
| Fullscreen video | `32.892` (`0.001`) `[32.891, 32.892, 32.892]` | `33.018` | `29.98 / 29.98` | `9709.3` (`302.8`) `[9871.2, 9688.3, 9568.4]` | `28.00` | `0 / 1.00 / 0 (0 ms)` |

### `720p60`

| Workload | Encode Time (`ms/frame`) | Max P-Encode (`ms`) | Encoder / Browser FPS | Bitrate (`kbps`) | Mean QP | Lost / NACK / Freezes |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| Static desktop | `14.529` (`0.000`) `[14.529, 14.529, 14.529]` | `14.579` | `60.05 / 60.17` | `475.9` (`0.4`) `[476.1, 475.8, 475.7]` | `28.00` | `0 / 0.00 / 0 (0 ms)` |
| Scrolling terminal | `14.526` (`0.003`) `[14.528, 14.525, 14.525]` | `14.646` | `59.37 / 59.45` | `11852.2` (`268.0`) `[11971.9, 11703.9, 11880.9]` | `39.55` | `0 / 3.67 / 0 (0 ms)` |
| Fullscreen video | `14.550` (`0.000`) `[14.550, 14.550, 14.550]` | `14.600` | `59.97 / 59.93` | `6677.2` (`137.5`) `[6747.8, 6673.5, 6610.3]` | `28.00` | `0 / 0.00 / 0 (0 ms)` |

Steady-state encode times on true upstream (`32.857..32.892 ms` at `1080p30`, `14.526..14.550 ms` at `720p60`) match fork stock `029bedb` (`32.847..32.909 ms` at `1080p30`, `14.532..14.558 ms` at `720p60`) within `0.017 ms/frame`.

## 5. HID Input Latency (HID Keypress Send to First Changed Decoded Frame)

| Mode | Aggregation | Mean (`ms`) | Spread (`ms`) | Raw Values (`ms`) |
| :--- | :--- | :--- | :--- | :--- |
| `1080p30` | 3 run means (`4` probes/run) | `150.72` | `3.72` | `[149.55, 153.17, 149.45]` |
| `1080p30` | All `12` probes | `150.73` | `32.60` | `[165.2, 144.0, 144.3, 144.7, 144.4, 151.7, 172.0, 144.6, 171.4, 140.9, 139.4, 146.1]` |
| `720p60` | 3 run means (`4` probes/run) | `83.94` | `5.75` | `[84.02, 86.77, 81.02]` |
| `720p60` | All `12` probes | `83.94` | `22.60` | `[90.5, 89.1, 75.0, 81.5, 95.3, 80.0, 80.5, 91.3, 89.1, 80.5, 72.7, 81.8]` |

## 6. MCP Tool Wall Times and Viewer Frames Lost

### Viewer Frame Loss During `screenshot` and `zoom`

| Mode | Tool | Viewer Frames Lost / Call | Encoder Frames Lost / Call | Peak P-Encode (`ms`) |
| :--- | :--- | :--- | :--- | :--- |
| `1080p30` | `screenshot` | `2.313` (`0.36`) `[2.16, 2.52, 2.26]` | `2.147` (`1.36`) `[1.66, 3.02, 1.76]` | `67.659` (`1.091`) |
| `1080p30` | `zoom` | `0.560` (`0.035`) `[0.555, 0.58, 0.545]` | `0.727` (`0.975`) `[1.055, 0.08, 1.045]` | `37.576` (`0.295`) |
| `720p60` | `screenshot` | `1.623` (`0.37`) `[1.68, 1.41, 1.78]` | `1.457` (`0.87`) `[1.68, 0.91, 1.78]` | `30.784` (`0.243`) |
| `720p60` | `zoom` | `0.517` (`1.08`) `[0.35, 1.14, 0.06]` | `0.683` (`0.29`) `[0.85, 0.64, 0.56]` | `20.392` (`15.733`) |

### Upstream MCP Tool Wall Times (`1080p30` vs `720p60`)

| Tool | `1080p30` Wall Mean (`ms`) | `1080p30` Spread (`ms`) | `1080p30` Mean Bytes | `720p60` Wall Mean (`ms`) | `720p60` Spread (`ms`) | `720p60` Mean Bytes |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `list_methods` | `17.75` | `7.69` | `2,671` | `18.41` | `6.00` | `2,671` |
| `call_method` | `16.75` | `5.67` | `340` | `15.39` | `1.83` | `339` |
| `move_mouse` | **`1,525.06`** | `29.81` | `78,521` | `418.42` | `22.63` | `139,608` |
| `click` | **`1,588.67`** | `5.56` | `78,356` | `488.01` | `10.64` | `139,468` |
| `drag` | **`1,819.10`** | `4.47` | `78,619` | `716.37` | `12.09` | `139,455` |
| `scroll` | **`1,573.23`** | `32.46` | `78,526` | `523.15` | `147.96` | `139,846` |
| `press_key` | **`1,621.36`** | `0.99` | `78,541` | `890.88` | `1206.26` | `139,421` |
| `type_text` | **`1,584.85`** | `1.50` | `78,447` | `466.91` | `19.21` | `139,430` |
| `copy_text` | `15.69` | `1.93` | `204` | `15.38` | `0.80` | `204` |
| `paste_text` | `16.56` | `3.18` | `186` | `16.13` | `2.19` | `186` |
| `terminal` | `14.38` | `1.73` | `221` | `14.74` | `1.67` | `221` |
| `zoom` | `92.93` | `63.86` | `5,163` | `237.03` | `1052.33` | `19,535` |
| `screenshot` | `223.60` | `24.17` | `207,738` | `253.50` | `58.24` | `319,842` |

*(Note: on true upstream `8341fc9`, `paste_text` rejects immediately without calling `settled_screenshot()` when OS Services clipboard is disconnected, explaining why `paste_text` took `16.6 ms` on `8341fc9` versus `1,625.2 ms` on `029bedb`.)*

## 7. Combined Load (`--list=short`, 3 Runs TS-Paused + 1 Run TS-ON)

| Run | Tailscale | Verdict | Duration (`s`) | Usability Glitches | `uploadBytesPerSecond` (`KiB/s`) | `video` Peak Int / PSRAM (`KiB`) | `video` Kept (`B`) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| Run 1 | Paused | `PASS` | `204` (`3m24s`) | `1` (`3 s` upload `< 1 MB/s`) | `1,980` | `21.3 / 1157.6` | `128` |
| Run 2 | Paused | `PASS` | `201` (`3m21s`) | `0` (`no glitch`) | `2,044` | `21.5 / 1157.6` | `0` |
| Run 3 | Paused | `PASS` | `205` (`3m25s`) | `0` (`no glitch`) | `2,044` | `21.5 / 1157.6` | `0` |
| TS-ON Run | **Enabled** | **`PASS`** | `201` (`3m21s`) | **`0` (`no glitch`)** | **`2,046`** | `21.5 / 1157.6` | **`0`** |
