# Part 2: Core 0 CPU and Latency Cost of Strip Painting (`19-strip-paint-cost`)

## Part 1: Pre-Test Password Mode Check

- Checked `mac-mini-kvm` (`192.168.1.111`) before any code or flash work.
- `GET http://192.168.1.111/device/status` returned `HTTP 200` (`{"isSetup":true,"factoryResetPending":false,"sku":"jetkvm-mini-wireless"}`).
- `GET http://192.168.1.111/device` returned `HTTP 401` (`{"error":"Authentication required"}`).
- **Result:** `mac-mini-kvm` is in password-protected mode (not no-password mode).

---

## Method & Locked Decision Rule (Written Before Code Changes)

### Hypothesis

Converting the `240x240` native Desk Hub faces from a full-frame `115,200`-byte LVGL image buffer (`s_mac_face_pixels`) to `LV_EVENT_DRAW_MAIN` strip painting into LVGL's partial flush buffer eliminates `132,480` B from `lvglArena`, but re-runs float anti-aliasing per strip on Core 0 (which also runs HTTP, MQTT, and Wi-Fi/SDIO). If strip painting adds substantial Core 0 CPU load or causes extra repaints while a viewer streams, it will raise Core 0 load or degrade HTTP/MCP/Desk Hub latency.

### Firmware Arms

Two Wi-Fi firmware images built with identical FreeRTOS run-time statistics and screen repaint counters behind `CONFIG_JETKVM_STATS_RUNTIME` (`default n`, enabled via `EXTRA_CONFIG` for Part 2 only) and exposed read-only through MCP `device_status`:

1. **Resting arm (`0.5.26-sigfix-rt`):** `fix/signaling-socket-contention` (`e9d6e5f`) + `device_status` counters (`8d6285e`) + `CONFIG_JETKVM_STATS_RUNTIME=y`.
2. **Prune arm (`0.5.26-prune-rt`):** `prune/display-memory` (`4a99a06`) + `CONFIG_JETKVM_STATS_RUNTIME=y`.

### Schedule & Hard Rules

- Alternating order, `3` runs per arm (`6` runs total): `Resting 1 -> Prune 1 -> Resting 2 -> Prune 2 -> Resting 3 -> Prune 3`.
- Ask Corbet before every flash, naming the unit (`mac-mini-kvm`) and exact image.
- Tailscale ON (`Running`), Desk Hub `POST /api/display/card` every `15 s`, and one browser viewer decoding live WebRTC video during every run.
- Zero passwords typed, set, printed, logged, or committed. All RPC/MCP/card traffic uses the Admin API token.

### Per-Run Workloads (`20` Minutes per Run)

1. **Workload 1 (Idle Native Face, `600 s` / `10 min`):** `activeView` held on native Desk Hub face `pulse`, with `POST /api/display/card` posting fresh telemetry every `15 s` (`40` posts).
2. **Workload 2 (`2 s` View Cycling, `600 s` / `10 min`):** `setDisplayDeck` switches `activeView` every `2 s` across the `20` native faces common to both images (`6` `mac_*`, `6` `bambu_*`, `6` `unraid_*`, `2` `home_net_*`), with `POST /api/display/card` posting every `15 s` (`40` posts).

During both workloads, the harness calls MCP `device_status` once per second (`~600` calls/workload) and RPC `getDeviceHealth` once per second (`~600` calls/workload), recording the wall-clock latency of every `device_status`, `getDeviceHealth`, and Desk Hub `POST /api/display/card` call.

### Measurements

- `jetkvm_screen` task CPU % per second on Core 0 (`100 * delta(screenTaskUs32) / delta(wallTimeUs)`).
- Total Core 0 CPU load % per second (`100 * (1 - delta(idle0Us32) / delta(wallTimeUs))`).
- Time per full face repaint as `mean`, `p95`, and `max` (ms), collected from per-repaint microsecond samples drained at `1 Hz` from the firmware's repaint ring buffer (`paintUs` = face pixel rendering time across the repaint pass, `refrUs` = full screen-task refresh pass time on repaint frames).
- Face repaint count per minute while a viewer streams (`delta(repaintCount) / 10.0`), verifying the existing streaming throttle still holds.
- Wall-clock request latency (`median` and `p95`, ms) of MCP `device_status`, RPC `getDeviceHealth`, and Desk Hub `POST /api/display/card`.
- Video encode time per frame (`ms/frame`, all frames and P-frames).

### Locked Pass Rule (All Four Clauses Must Hold in Both Workloads)

1. Mean Core 0 load on `prune` is no more than `5.0` percentage points above the resting image (`mean_core0_prune - mean_core0_resting <= 5.0`).
2. Median and p95 latency of `device_status`, `getDeviceHealth`, and Desk Hub posts on `prune` are each no worse than the resting image by more than `20%` or `10 ms`, whichever is larger (`lat_prune <= lat_resting + max(0.20 * lat_resting, 10.0)`).
3. Video encode time per frame on `prune` stays within the resting image's spread.
4. While a viewer streams, the face repaints no more often on `prune` than on the resting image.

If any clause fails in either workload, stop, report which clause failed, and do not tune.

---

## Results

*(Pending Part 2 instrumented builds and 6 alternating hardware runs.)*
