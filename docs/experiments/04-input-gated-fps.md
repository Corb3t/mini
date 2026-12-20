# Experiment 04: Input-Gated Frame Rate

## Pre-Code Design Contract

### Hypothesis
On an idle static desktop with an active WebRTC session, stock firmware runs the ESP32-P4 hardware H.264 encoder on every HDMI refresh (`30 fps` at `1080p30`, `60 fps` at `720p60`). At `1080p30`, each frame occupies the encoder and PSRAM DMA bus for `~32.86 ms` out of every `33.33 ms` period (`~986 ms/s` encoder busy time, leaving only `~14 ms/s` or `1.4%` wall-time encode headroom), contending with concurrent PSRAM and SDIO traffic during virtual-media uploads (`kf-287`).

When consecutive P-frames are at their skip floor (`coded_bytes <= p_min_bytes + 48 + p_min_bytes / 8` with `p_min_bytes <= 64 + mb_count / 8` for at least `max(8, fps / 2)` consecutive P-frames) and no HID event has arrived for `1,000 ms`, gating frame submission in `direct_h264_pipeline_encode_task` down to `3 fps` (`330,000 us` minimum frame interval) while still offering skipped completed captures to `screenshot_offer_capture()` will free `~880+ ms/s` of wall-time encoder and PSRAM bus headroom during an active WebRTC session plus `/storage/upload`. Waking `direct_h264_encode_task` synchronously at the `jetkvm_hid_input` submission boundary (before USB HID report delivery and host HDMI scanout) and exiting gated mode immediately on either HID arrival or P-frame size growth above the floor threshold will preserve full-rate video playback and keep HID-to-photon input latency within one frame of stock.

### Primary Metric
1. **Encode time headroom during an active WebRTC session plus concurrent `12 MiB` `/storage/upload`:**
   - Wall-time encode headroom (`1000 - encodeBusyMsPerSec` in `ms/s`, and encoder busy duty `%`), per-frame encode headroom (`framePeriodMs - pEncodeMsPerFrame`), and concurrent `/storage/upload` throughput (`KiB/s`) at `1080p30` and `720p60`, alongside idle-session headroom outside `/storage/upload`.
2. **HID input latency (`ms` from HID keypress send to first changed decoded frame)** measured waking from the gated low-rate state (`1.65 s` idle gap before every probe) at `1080p30` and `720p60`.

### Kill Criterion
- **Kill the idea if HID input latency gets worse by more than one frame** (`> +33.33 ms` over `flag-off` at `1080p30`, or `> +16.67 ms` over `flag-off` at `720p60`).
- **Kill the idea if fullscreen video playback ever drops below full rate** (`encodeFps` or `browserDecodedFps` dropping below full `30 fps` / `60 fps` during `video` playback with zero HID activity).

### Kconfig Option
- `CONFIG_JETKVM_EXP_INPUT_GATED_FPS` (`bool`, `default n`).

## Method

- **Branch:** `exp/04-input-gated-fps` off `main` (`029bedb`).
- **Images flashed to `mac-mini-kvm` (`BOARD=wifi`, `MEMORY_OWNERS=1`, `VIDEO_TUNING=1`):**
  - Flag-OFF: `0.5.26-exp04off` (`6,153,632` B, SHA-256 `6055266d22e26b63516a4a80c172f398d88b3485625125ccdb62992932e3ac92`, `CONFIG_JETKVM_EXP_INPUT_GATED_FPS=n`).
  - Flag-ON: `0.5.26-exp04on` (`6,155,120` B, SHA-256 `e350ba90d0f337b61b3e887f57589b954f4155e5a6fb3d0baada990d9f325bac`, `CONFIG_JETKVM_EXP_INPUT_GATED_FPS=y`).
- **Protocol:** 3 alternating `off/on` pairs (`off-1`, `on-1`, `off-2`, `on-2`, `off-3`, `on-3`) on `mac-mini-kvm` at `1080p30` and `720p60`, followed by `combined_load --list=short` on `0.5.26-exp04on`.
- **Measurements per run and mode:**
  - `sessionUpload`: Active WebRTC session on `static` desktop (`1.8 s` after last HID event) concurrent with a `12 MiB` (`12,582,912` B) HTTP `POST /storage/upload` to TF card.
  - `idleStatic`: `4.0 s` active WebRTC session on `static` desktop (`1.8 s` after last HID event) with no upload running.
  - `videoPlayback`: Zero-HID transition from gated `static` to fullscreen `60 fps` `video` via host HTTP `/control`, measuring a `6.0 s` steady window to verify P-frame-growth wakeup and full-rate sustained playback.
  - `hidLatency`: `4` visual patch-toggle keypress probes (`12` probes per mode), each preceded by a `1,650 ms` zero-HID idle gap so every probe wakes the encoder from its gated `3 fps` state.

## Kill Criterion Results

| Check | Mode | Flag-OFF Mean (Spread) | Flag-OFF Raw | Flag-ON Mean (Spread) | Flag-ON Raw | Kill Limit | Result |
| --- | --- | --- | --- | --- | --- | --- | --- |
| HID wake latency (ms) | `1080p30` | `155.33` (`18.75`) | `[155.80, 164.47, 145.72]` | `150.74` (`7.42`) | `[147.13, 154.55, 150.53]` | `<= 188.66` (`+33.33`) | PASS (`-4.59 ms`) |
| HID wake latency (ms) | `720p60` | `94.89` (`1.67`) | `[95.92, 94.50, 94.25]` | `92.18` (`8.33`) | `[92.80, 87.70, 96.03]` | `<= 111.56` (`+16.67`) | PASS (`-2.71 ms`) |
| Zero-HID `video` encode FPS | `1080p30` | `29.93` (`0.20`) | `[29.85, 29.88, 30.05]` | `29.92` (`0.34`) | `[30.05, 29.71, 30.00]` | Full `~30 fps` | PASS |
| Zero-HID `video` decoded FPS | `1080p30` | `29.93` (`0.20`) | `[29.85, 29.88, 30.05]` | `29.75` (`0.62`) | `[29.88, 29.38, 30.00]` | Full `~30 fps` | PASS |
| Zero-HID `video` encode FPS | `720p60` | `59.96` (`0.17`) | `[59.90, 59.90, 60.07]` | `59.98` (`0.14`) | `[59.92, 59.95, 60.06]` | Full `~60 fps` | PASS |
| Zero-HID `video` decoded FPS | `720p60` | `59.95` (`0.34`) | `[60.06, 59.73, 60.07]` | `60.03` (`0.19`) | `[59.92, 60.11, 60.06]` | Full `~60 fps` | PASS |

All 12 individual HID wake probes at `1080p30` (`[139.0, 138.3, 174.1, 137.1, 171.4, 167.3, 143.0, 136.5, 146.2, 145.9, 169.6, 140.4]`) and `720p60` (`[96.0, 90.4, 90.6, 94.2, 87.7, 79.4, 95.0, 88.7, 90.9, 91.2, 107.9, 94.1]`) woke immediately at submission time without adding a frame of latency.

## Alternating A/B Results

### `1080p30`

| Scenario | Metric | Flag-OFF Mean (Spread) | Flag-OFF Raw | Flag-ON Mean (Spread) | Flag-ON Raw | Delta |
| --- | --- | --- | --- | --- | --- | --- |
| `sessionUpload` (`12 MiB`) | Wall encode headroom (ms/s) | `988.30` (`15.82`) | `[995.63, 989.45, 979.81]` | `1000.00` (`0.00`) | `[1000, 1000, 1000]` | `+11.70 ms/s` (stock already pauses video on upload) |
| `sessionUpload` (`12 MiB`) | Encode FPS during upload | `0.35` (`0.48`) | `[0.13, 0.32, 0.61]` | `0.00` (`0.00`) | `[0, 0, 0]` | Stock pauses video |
| `sessionUpload` (`12 MiB`) | Upload speed (KiB/s) | `1510.97` (`1021.1`) | `[1622.8, 1965.6, 944.5]` | `1638.43` (`578.6`) | `[1989.5, 1514.9, 1410.9]` | Inconclusive (spreads overlap) |
| `idleStatic` (no upload) | Wall encode headroom (ms/s) | `13.92` (`7.75`) | `[11.68, 11.16, 18.91]` | `640.71` (`571.85`) | `[330.13, 690.03, 901.98]` | `+626.79 ms/s` (`46.0x`, WIN) |
| `idleStatic` (no upload) | Encoder busy duty (%) | `98.61%` (`0.77`) | `[98.83, 98.88, 98.11]` | `35.93%` (`57.19`) | `[66.99, 31.00, 9.80]` | `-62.68 pp` (WIN) |
| `idleStatic` (no upload) | Encode FPS | `30.00` (`0.23`) | `[30.07, 30.08, 29.85]` | `10.93` (`17.40`) | `[20.38, 9.43, 2.98]` | `-63.6%` (`2.98 fps` steady) |
| `idleStatic` (no upload) | Bitrate (kbps) | `512.97` (`0.50`) | `[512.8, 512.8, 513.3]` | `171.53` (`137.80`) | `[261.4, 129.6, 123.6]` | `-66.6%` (WIN) |
| `idleStatic` (no upload) | Browser `freezeCount` | `0.00` (`0`) | `[0, 0, 0]` | `3.67` (`7`) | `[4, 0, 7]` | `+3.67` (WebRTC `>150 ms` cadence counter) |

### `720p60`

| Scenario | Metric | Flag-OFF Mean (Spread) | Flag-OFF Raw | Flag-ON Mean (Spread) | Flag-ON Raw | Delta |
| --- | --- | --- | --- | --- | --- | --- |
| `sessionUpload` (`12 MiB`) | Wall encode headroom (ms/s) | `993.68` (`1.05`) | `[993.26, 993.46, 994.31]` | `998.27` (`0.85`) | `[998.63, 998.41, 997.78]` | `+4.59 ms/s` (stock already pauses video on upload) |
| `sessionUpload` (`12 MiB`) | Upload speed (KiB/s) | `1590.80` (`957.2`) | `[1926.6, 1876.4, 969.4]` | `1550.30` (`764.5`) | `[1228.3, 1429.8, 1992.8]` | Inconclusive (spreads overlap) |
| `idleStatic` (no upload) | Wall encode headroom (ms/s) | `128.31` (`2.82`) | `[129.44, 128.86, 126.62]` | `956.61` (`0.03`) | `[956.61, 956.62, 956.59]` | `+828.30 ms/s` (`7.46x`, WIN) |
| `idleStatic` (no upload) | Encoder busy duty (%) | `87.17%` (`0.28`) | `[87.06, 87.11, 87.34]` | `4.34%` (`0.00`) | `[4.34, 4.34, 4.34]` | `-82.83 pp` (WIN) |
| `idleStatic` (no upload) | Encode FPS | `59.98` (`0.18`) | `[59.91, 59.94, 60.09]` | `2.98` (`0.00`) | `[2.98, 2.98, 2.98]` | `-95.0%` (WIN) |
| `idleStatic` (no upload) | Bitrate (kbps) | `489.73` (`6.40`) | `[485.7, 492.1, 491.4]` | `0.90` (`0.30`) | `[0.7, 1.0, 1.0]` | `-99.8%` (WIN) |
| `idleStatic` (no upload) | Browser `freezeCount` | `0.00` (`0`) | `[0, 0, 0]` | `5.33` (`1`) | `[6, 5, 5]` | `+5.33` (WebRTC `>150 ms` cadence counter) |

## Combined Load Walk (Flag-ON)

- `tools/combined_load` `--list=short` on `0.5.26-exp04on`: **`PASS`** in `3 min 20 s`, `USABILITY: no glitch`, `uploadBytesPerSecond: 2044 KiB/s` median over `12 s`, `0` kept bytes on `https` and `storage` (`128 B` video, `116 B` mqtt).

## Verdict

- **Verdict: INCONCLUSIVE on `/storage/upload` throughput (stock `jetkvm_virtual_media_http` already pauses WebRTC video encoding during TF-card uploads), WIN on idle WebRTC session PSRAM/encoder headroom (`13.9 -> 640.7 ms/s` at `1080p30`, `128.3 -> 956.6 ms/s` at `720p60`), with both kill criteria passed.**
- **Key mechanism and trade-off:** Synchronous wake at `jetkvm_hid_input` submission eliminates wake latency penalties (`-4.59 ms` at `1080p30`, `-2.71 ms` at `720p60`), and non-floor P-frame detection restores full `30 / 60 fps` video playback without HID input. However, gating RTP transmission to `3 fps` (`333 ms` inter-frame interval) exceeds Chromium's WebRTC `inbound-rtp` freeze threshold (`max(3 * avg_interval, avg_interval + 150 ms)`), incrementing browser `freezeCount` on static screens even though no motion is occurring.

## What to Test Next

1. Test an `8..10 fps` (`100..125 ms` interval) gated floor instead of `3 fps` (`330 ms`): `10 fps` still frees `67%` of `1080p30` and `83%` of `720p60` PSRAM bus time while staying below Chromium's `150 ms` WebRTC freeze-counter threshold.
2. Benchmark concurrent non-upload PSRAM workloads that do not pause WebRTC video (OS Services file transfer, guest clipboard, and MCP JPEG screenshots during an active `1080p30` viewer session).
