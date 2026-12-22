# Prune Final Verification Without Strip Painting (`20-prune-final`)

## Method and Locked Decision Rule (Written Before Code Changes)

### Background and Hypothesis

Report 19 (`docs/experiments/19-strip-paint-cost.md`) showed that `LV_EVENT_DRAW_MAIN` strip painting (`4a99a06` on `prune/display-memory`) failed locked Clause 2 (p95 latency on `device_status` and Desk Hub posts during `2 s` view cycling) and locked Clause 4 (`23.78`/min idle and `23.96`/min `cycle2s` face repaints while a viewer streamed). Branch `prune/keep-face-buffer` reverts `4a99a06`, returning `s_mac_face_pixels` (`115,200` B) and `s_port_bar_pixels` (`17,280` B) to the LVGL pool as at `e9d6e5f`, while keeping:

- Meticulous face, cover art, icon, and RPC/UI removal (`d8cff95`)
- Compact `s_ring` activity buffer and shadow telemetry buffer removal (`f5e2e23`)
- LVGL and arena minimum counters (`8d6285e`, plus explicit `lvglAllocationFailures` count)
- Optional FreeRTOS run-time statistics and face repaint counters (`CONFIG_JETKVM_STATS_RUNTIME`, `default n`, adapted to buffered `jetkvm_screen_mac_face_render`)
- JetKVM Command Center Meticulous cleanup (`66b3237`)

Hypothesis: keeping the LVGL face and port bar buffers eliminates the extra partial repaints and `cycle2s` p95 latency regression while preserving flash, `controlArena`, and static PSRAM savings and keeping the LVGL pool low point at or above `23 KiB` (`23,552` bytes) with zero allocation failures.

### Firmware Arms

Two Wi-Fi firmware images built with `CONFIG_JETKVM_STATS_RUNTIME=y` (`default n`, enabled via `EXTRA_CONFIG` for Part 2 only):

1. **Resting arm (`0.5.26-sigfix-rt`):** `fix/signaling-socket-contention` (`e9d6e5f` + `8d6285e` + `bc930df`).
2. **Prune keep-buffer arm (`0.5.26-keepbuf-rt`):** `prune/keep-face-buffer` with `CONFIG_JETKVM_STATS_RUNTIME=y`.

A clean `prune/keep-face-buffer` Wi-Fi image (`0.5.26-keepbuf`, `CONFIG_JETKVM_STATS_RUNTIME` off) is built from the same commit for `combined_load --list=short` and Part 4 if Part 2 passes.

### Schedule and Workload

- Alternating order, `3` runs per arm (`6` runs total): `Resting 1 -> KeepBuf 1 -> Resting 2 -> KeepBuf 2 -> Resting 3 -> KeepBuf 3`. Ask before every flash, naming the unit (`mac-mini-kvm`) and exact image.
- Each run lasts `10` minutes (`600 s`) with Tailscale `Running`, one browser WebRTC viewer decoding live video, `setDisplayDeck` changing `activeView` every `2 s` across the `20` common native faces (`6` `mac_*`, `6` `bambu_*`, `6` `unraid_*`, `2` `home_net_*`), Desk Hub `POST /api/display/card` every `15 s` (`40` posts), and `1 Hz` MCP `device_status` plus `1 Hz` RPC `getDeviceHealth`.
- After the `6` alternating runs, run `tools/combined_load` short walk (`--list=short`) once on `prune/keep-face-buffer`.

### Locked Pass Rule (All Five Conditions Must Hold)

1. **Latency:** 3-run mean median and p95 latency for `device_status`, `getDeviceHealth`, and Desk Hub `POST /api/display/card` on `prune/keep-face-buffer` are each no worse than resting by more than `20%` or `10 ms`, whichever is larger (`lat_keepbuf <= lat_resting + max(0.20 * lat_resting, 10.0)`).
2. **Face repaints:** 3-run mean face repaints per minute (`repaintsPerMin`) on `prune/keep-face-buffer` are no more than `1.0` above resting (`repaintsPerMin_keepbuf <= repaintsPerMin_resting + 1.0`).
3. **Encode time:** 3-run mean video encode time per frame (`encodeAllMs` and `encodePMs`) on `prune/keep-face-buffer` is within `0.1 ms` of resting (`abs(encode_keepbuf - encode_resting) <= 0.100`).
4. **LVGL pool floor:** Lowest `lvglArenaMinimum` across all `3` `prune/keep-face-buffer` runs is at least `23 KiB` (`23,552` bytes), with `0` LVGL allocation failures (`lvglAllocationFailures == 0` and `floorsOk == true`).
5. **Combined load:** `tools/combined_load` short walk (`--list=short`) passes once on `prune/keep-face-buffer`.

Do not tune after seeing data. If any condition fails, restore `fix/signaling-socket-contention` and report why.

---

## Results

### Overall Verdict: PASS (All 5 Locked Conditions Met)

`prune/keep-face-buffer` (`046c95e`) passed every locked condition against `fix/signaling-socket-contention` (`0.5.26-sigfix-rt`) across `6` alternating `10`-minute hardware runs (`3` per arm) plus `tools/combined_load --list=short`, while keeping `+46,560` B of free flash in the `6 MiB` OTA slot (`181,424` B free on clean `0.5.26-keepbuf` vs `134,864` B on clean `0.5.26-sigfix`) and `+21,505` B higher mean `controlArenaMinimum`.

### Part 1: Branch, Archive Tag, and Host Pixel Verification

- **Branch:** `prune/keep-face-buffer` (`046c95e`), created from `prune/display-memory` (`66b3237`) with commit `4a99a06` reverted so `s_mac_face_pixels` (`115,200` B) and `s_port_bar_pixels` (`17,280` B) return to the LVGL pool as at `e9d6e5f`.
- **Archive tag:** `archive/prune-strip-paint` pushed on `prune/display-memory` (`66b3237`) recording the Report 19 FAIL verdict.
- **Host tests:** `test_webrtc_activity.c`, `run_static_test.sh`, `audit-chain.mjs`, `jetkvm_screen` `run_host_tests.sh`, `run_mac_faces_host_test.sh`, and Command Center `check.py` plus `serve.py --self-test` all passed.
- **Host pixel comparison:** All `29 / 29` remaining views rendered on the host matched the baseline `.ppm` renders with `0` differing pixels.

### Part 2: Hardware Comparison (`0.5.26-sigfix-rt` vs `0.5.26-keepbuf-rt`)

- **Target unit:** `mac-mini-kvm` (`192.168.1.111`, device ID `80f1b2dbb4ec`, `jetkvm-mini-wireless`).
- **Resting image (`0.5.26-sigfix-rt`):** `6,158,128` B, SHA-256 `0814cbd2e3e4a8e455be11276f36e1fee3ee4ec40f8c13db9ee9183360f235c6`.
- **Keep-buffer image (`0.5.26-keepbuf-rt`):** `6,115,216` B, SHA-256 `e915cb87c8a255e6c96e8b6ae88228800bf1460e91b012657d73380e862f653b`.
- **Clean release candidate (`0.5.26-keepbuf`, `CONFIG_JETKVM_STATS_RUNTIME` off):** `6,110,032` B, `181,424` B free in the `6 MiB` (`6,291,456` B) OTA slot, SHA-256 `363fe02e8ad50fd586977d39e6c960ea74e8a4cc47d3a8db8f424f038e217234`.
- **Order:** Alternating `Resting 1 -> KeepBuf 1 -> Resting 2 -> KeepBuf 2 -> Resting 3 -> KeepBuf 3`, `10` minutes per run, Tailscale `Running`, one headless Chromium WebRTC viewer decoding video, `2 s` view cycling across all `20` common native faces, Desk Hub `POST /api/display/card` every `15 s`, `1 Hz` MCP `device_status`, `1 Hz` RPC `getDeviceHealth`.

#### Locked Condition Evaluation

| Condition | Metric | Resting Mean | KeepBuf Mean | Locked Bar | Verdict |
| --- | --- | --- | --- | --- | --- |
| 1. Latency | `device_status` median (ms) | `37.081` | `36.991` | `<= 47.081` | **PASS** |
| 1. Latency | `device_status` p95 (ms) | `53.558` | `47.905` | `<= 64.270` | **PASS** |
| 1. Latency | `getDeviceHealth` median (ms) | `11.849` | `11.429` | `<= 21.849` | **PASS** |
| 1. Latency | `getDeviceHealth` p95 (ms) | `24.838` | `21.205` | `<= 34.838` | **PASS** |
| 1. Latency | Desk Hub post median (ms) | `10.235` | `10.223` | `<= 20.235` | **PASS** |
| 1. Latency | Desk Hub post p95 (ms) | `21.897` | `16.875` | `<= 31.897` | **PASS** |
| 2. Repaints | `repaintsPerMin` | `11.823` | `11.877` | `<= 12.823` | **PASS** |
| 3. Encode time | `encodeAllMs` (ms) | `32.907` | `32.910` | `32.907 +/- 0.100` | **PASS** (`+0.003` ms) |
| 3. Encode time | `encodePMs` (ms) | `32.963` | `32.966` | `32.963 +/- 0.100` | **PASS** (`+0.003` ms) |
| 4. LVGL pool | Lowest `lvglArenaMinimum` across 3 runs | `24,488` B | `24,488` B | `>= 23,552` B (`23 KiB`), `0` alloc fails, `floorsOk == true` | **PASS** (`0` fails, `true`) |
| 5. Combined load | `tools/combined_load --list=short` | n/a | `PASS` (`3 min 25 s`, `0` glitches) | `PASS` | **PASS** |

#### Full 3-Run Means, Spreads, and Raw Numbers

| Metric | Resting Mean | Resting Spread | Resting Raw (`[r1, r2, r3]`) | KeepBuf Mean | KeepBuf Spread | KeepBuf Raw (`[r1, r2, r3]`) | Delta (`KeepBuf - Resting`) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Core 0 load mean (%) | `14.278` | `1.243` | `[13.508, 14.575, 14.751]` | `13.727` | `0.788` | `[13.367, 13.658, 14.155]` | `-0.551` |
| `jetkvm_screen` CPU mean (%) | `1.650` | `0.029` | `[1.639, 1.642, 1.668]` | `1.673` | `0.017` | `[1.667, 1.667, 1.684]` | `+0.023` |
| Full repaint paint mean (ms) | `12.062` | `10.081` | `[8.338, 18.419, 9.428]` | `8.819` | `1.093` | `[8.403, 8.559, 9.496]` | `-3.242` |
| Full repaint paint median (ms) | `8.245` | `0.761` | `[7.948, 8.709, 8.079]` | `8.157` | `0.328` | `[8.098, 8.023, 8.351]` | `-0.088` |
| Full repaint paint p95 (ms) | `16.234` | `7.738` | `[12.953, 15.057, 20.691]` | `15.615` | `4.155` | `[14.060, 14.569, 18.215]` | `-0.619` |
| Repaints per minute | `11.823` | `0.334` | `[11.989, 11.826, 11.655]` | `11.877` | `0.234` | `[11.990, 11.884, 11.756]` | `+0.053` |
| Partial repaints total | `0.0` | `0` | `[0, 0, 0]` | `0.0` | `0` | `[0, 0, 0]` | `0.0` |
| `device_status` median (ms) | `37.081` | `0.825` | `[36.823, 36.798, 37.623]` | `36.991` | `0.177` | `[37.090, 36.970, 36.913]` | `-0.090` |
| `device_status` p95 (ms) | `53.558` | `17.279` | `[46.739, 49.916, 64.018]` | `47.905` | `1.050` | `[48.014, 47.326, 48.376]` | `-5.652` |
| `getDeviceHealth` median (ms) | `11.849` | `0.835` | `[11.560, 11.591, 12.395]` | `11.429` | `0.136` | `[11.499, 11.425, 11.363]` | `-0.420` |
| `getDeviceHealth` p95 (ms) | `24.838` | `8.719` | `[21.031, 23.734, 29.750]` | `21.205` | `0.767` | `[20.842, 21.609, 21.163]` | `-3.634` |
| Desk Hub post median (ms) | `10.235` | `0.521` | `[9.916, 10.352, 10.437]` | `10.223` | `0.398` | `[10.128, 10.469, 10.071]` | `-0.012` |
| Desk Hub post p95 (ms) | `21.897` | `21.149` | `[13.874, 16.795, 35.023]` | `16.875` | `7.046` | `[20.070, 17.530, 13.024]` | `-5.023` |
| `encodeAllMs` (ms) | `32.907` | `0.008` | `[32.910, 32.908, 32.902]` | `32.910` | `0.005` | `[32.908, 32.913, 32.908]` | `+0.003` |
| `encodePMs` (ms) | `32.963` | `0.009` | `[32.967, 32.964, 32.958]` | `32.966` | `0.004` | `[32.965, 32.968, 32.964]` | `+0.003` |
| Avg encode FPS | `28.673` | `2.700` | `[29.93, 28.86, 27.23]` | `29.640` | `0.840` | `[29.93, 29.90, 29.09]` | `+0.967` |
| `lvglArenaMinimum` (B) | `24,508.0` | `52` | `[24540, 24496, 24488]` | `24,516.0` | `52` | `[24540, 24520, 24488]` | `+8.0` |
| `controlArenaMinimum` (B) | `1,006,393.3` | `67,652` | `[961292, 1028944, 1028944]` | `1,027,898.7` | `61,504` | `[986896, 1048400, 1048400]` | `+21,505.3` |
| `minFreePsram` (B) | `4,634,069.3` | `1,040,668` | `[5319268, 4304340, 4278600]` | `4,345,725.3` | `159,228` | `[4444376, 4307652, 4285148]` | `-288,344.0` |
| `lvglAllocationFailures` | `0` | `0` | `[0, 0, 0]` | `0` | `0` | `[0, 0, 0]` | `0` |

#### Flash and Pool Summary (Clean Builds, `CONFIG_JETKVM_STATS_RUNTIME` Off)

| Metric | Resting (`0.5.26-sigfix`, `e9d6e5f`) | Prune Keep-Buffer (`0.5.26-keepbuf`, `046c95e`) | Delta |
| --- | --- | --- | --- |
| Firmware `.bin` size | `6,156,592` B | `6,110,032` B | `-46,560` B |
| Free flash in `6 MiB` (`6,291,456` B) OTA slot | `134,864` B (`131.7 KiB`) | `181,424` B (`177.2 KiB`) | `+46,560` B (`+45.5 KiB`) |
| Lowest `lvglArenaMinimum` (3-run instrumented) | `24,488` B | `24,488` B | `0` B |
| Mean `controlArenaMinimum` (3-run instrumented) | `1,006,393` B | `1,027,899` B | `+21,505` B |

#### `tools/combined_load --list=short`

- **Command:** `tools/combined_load/runner/run.mjs /scratch/mac-mini-wifi.env --image=/scratch/part2-keepbuf-rt-wifi/jetkvm-mini.bin --list=short --without=cloud,tailscale,wireguard,hid,httpsMountDisk,tfMountCdrom,audio,microphone,camera`
- **Result:** **`PASS`** in `3 min 25 s`, `USABILITY: no glitch`, `8` state changes (slowest: `mqtt on 11.4 s`, `upload off 7.5 s`, `https off 3.2 s`). Tailscale was re-enabled immediately afterward and confirmed `Running`.

### Measured Facts vs Inferences

- **Measured facts:**
  - Reverting `4a99a06` eliminated all partial face repaints (`0` across all `3` runs) and returned face repaint rate (`11.877`/min vs `11.823`/min resting) and paint time (`8.157` ms vs `8.245` ms median) to resting levels.
  - All `6` latency metrics (`device_status`, `getDeviceHealth`, and Desk Hub post median and p95) passed below their locked limits and had lower 3-run means and narrower spreads than resting.
  - Video encode time matched resting within `0.003` ms (`32.910` vs `32.907` ms all frames, `32.966` vs `32.963` ms P frames).
  - `lvglArenaMinimum` stayed at or above `24,488` B (`>= 23,552` B) across all `3` runs with `0` LVGL allocation failures and `floorsOk == true`.
  - Clean `0.5.26-keepbuf` (`046c95e`) saves `46,560` B of flash (`181,424` B free in the `6 MiB` OTA slot).
  - `minFreePsram` difference (`-288,344` B mean) is well inside the resting arm's own run-to-run spread (`1,040,668` B, driven by Resting Run 1 at `5,319,268` B vs Runs 2 and 3 at `4,304,340` and `4,278,600` B).
- **Inferences:**
  - Keeping `s_mac_face_pixels` and `s_port_bar_pixels` in the LVGL pool preserves all of the flash, `controlArena`, and maintenance benefits of Meticulous removal, `s_ring` compaction, and shadow-buffer removal without reintroducing the strip-painting latency or repaint regressions seen in Report 19.
