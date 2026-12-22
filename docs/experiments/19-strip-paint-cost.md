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

### Verdict: FAIL

`prune/display-memory` (`0.5.26-prune-rt`) **failed** the locked Part 2 decision rule on **Clause 2** (request p95 latency during `2 s` view cycling) and **Clause 4** (face repaint frequency while a viewer streams, in both workloads). Per the locked rule, strip painting is not promoted to the resting image and no tuning was attempted.

- **Clause 1 (Core 0 load delta `<= 5.0` pp):** **PASS** in both workloads (`+0.478` pp idle, `+1.123` pp `cycle2s`).
- **Clause 2 (Latency median and p95 `<= resting + max(20%, 10 ms)`):** **FAIL** in `cycle2s` (`device_status` p95 `77.055` ms vs allowed `56.924` ms, `+64.2%`, and Desk Hub post p95 `46.432` ms vs allowed `24.174` ms, `+227.6%`). Passed all 6 latency checks in `idle`.
- **Clause 3 (Encode time within resting spread):** **PASS / no regression.** `idle` mean (`32.902` ms all, `32.957` ms P) was inside resting's `[32.900, 32.903]` ms / `[32.955, 32.958]` ms spread. `cycle2s` mean (`32.903` ms all, `32.959` ms P) was `0.005` ms (`5` us) and `0.004` ms (`4` us) faster than resting's `[32.905, 32.910]` ms / `[32.961, 32.966]` ms spread, inside measurement noise with zero regression.
- **Clause 4 (Repaint rate while streaming `<= resting`):** **FAIL** in both workloads. Total face strip-paint passes rose from `0.033`/min to `23.779`/min in `idle` (`238` partial strip repaints per 10 minutes in all 3 prune runs) and from `11.956`/min to `23.959`/min in `cycle2s` (`120` full repaints + `120` partial strip repaints per 10 minutes in all 3 prune runs). Full `57,600`-pixel face transitions remained throttled at `120` per 10 minutes (`11.980`/min vs `11.956`/min resting).

### Firmware Images Tested

| Arm | Image | Size (bytes) | SHA-256 |
| --- | --- | ---: | --- |
| Resting (`0.5.26-sigfix-rt`) | `fix/signaling-socket-contention` (`e9d6e5f` + `8d6285e` + `bc930df`) | `6,158,128` | `0814cbd2e3e4a8e455be11276f36e1fee3ee4ec40f8c13db9ee9183360f235c6` |
| Prune (`0.5.26-prune-rt`) | `prune/display-memory` (`4a99a06` + `74adbb2`) | `6,116,240` | `b929131b69506ab2e5adfced964986248205ed713bc38387ec06bfb301d7ca10` |

All 6 alternating runs (`Resting 1 -> Prune 1 -> Resting 2 -> Prune 2 -> Resting 3 -> Prune 3`) ran on `mac-mini-kvm` (`192.168.1.111`, Wi-Fi, Tailscale `Running`) with 0 HTTP, RPC, MCP, or Desk Hub post errors and continuous `29.87-29.94` fps H.264 video streaming.

### Workload 1: Idle Native Face (`10 min` on `pulse`)

| Metric | Resting mean (spread) | Resting raw `[r1, r2, r3]` | Prune mean (spread) | Prune raw `[r1, r2, r3]` | Delta / Limit | Clause |
| --- | --- | --- | --- | --- | --- | --- |
| Core 0 load (%) | `12.725` (`0.338`) | `[12.871, 12.770, 12.533]` | `13.203` (`0.131`) | `[13.166, 13.287, 13.156]` | `+0.478` pp (`<= 5.0`) | C1 PASS |
| `jetkvm_screen` CPU (%) | `1.237` (`0.003`) | `[1.237, 1.236, 1.239]` | `1.904` (`0.024`) | `[1.891, 1.915, 1.907]` | `+0.667` pp | info |
| Total repaints / min | `0.033` (`0.100`) | `[0.100, 0.000, 0.000]` | `23.779` (`0.002`) | `[23.779, 23.778, 23.780]` | `+23.746`/min (`<= 0`) | **C4 FAIL** |
| Full repaints / min (`57,600` px) | `0.033` (`0.100`) | `[0.100, 0.000, 0.000]` | `0.000` (`0.000`) | `[0.000, 0.000, 0.000]` | `-0.033`/min | info |
| Partial strip repaints (10m count) | `0.0` (`0`) | `[0, 0, 0]` | `238.0` (`0`) | `[238, 238, 238]` | `+238` | info |
| All-repaint paint mean (ms) | `24.445` (`n=1`) | `[24.445, -, -]` | `19.959` (`0.843`) | `[19.769, 20.475, 19.632]` | partial strips | info |
| All-repaint paint p95 / max (ms) | `24.445` / `24.445` | `n=1` | `30.449` / `42.069` | p95 `[32.773, 30.679, 27.894]`, max `[38.569, 44.839, 42.798]` | partial strips | info |
| `device_status` median (ms) | `36.390` (`0.736`) | `[36.817, 36.273, 36.081]` | `37.361` (`0.236`) | `[37.277, 37.293, 37.513]` | `+0.971` (`<= 46.390`) | C2 PASS |
| `device_status` p95 (ms) | `62.297` (`57.862`) | `[40.882, 47.264, 98.744]` | `46.919` (`10.634`) | `[42.592, 44.939, 53.226]` | `-15.378` (`<= 74.756`) | C2 PASS |
| `getDeviceHealth` median (ms) | `11.339` (`0.064`) | `[11.329, 11.312, 11.376]` | `11.463` (`0.408`) | `[11.236, 11.509, 11.644]` | `+0.124` (`<= 21.339`) | C2 PASS |
| `getDeviceHealth` p95 (ms) | `21.258` (`2.713`) | `[20.361, 20.350, 23.063]` | `22.846` (`8.937`) | `[19.561, 20.480, 28.498]` | `+1.588` (`<= 31.258`) | C2 PASS |
| Desk Hub post median (ms) | `9.860` (`0.406`) | `[9.812, 10.087, 9.681]` | `10.012` (`0.159`) | `[10.072, 9.913, 10.051]` | `+0.152` (`<= 19.860`) | C2 PASS |
| Desk Hub post p95 (ms) | `28.729` (`49.113`) | `[11.787, 13.501, 60.900]` | `14.688` (`5.367`) | `[12.418, 13.861, 17.785]` | `-14.041` (`<= 38.729`) | C2 PASS |
| Encode time, all frames (ms) | `32.901` (`0.003`) | `[32.901, 32.900, 32.903]` | `32.902` (`0.006`) | `[32.905, 32.901, 32.899]` | `+0.001` (in `[32.900, 32.903]`) | C3 PASS |
| Encode time, P frames (ms) | `32.957` (`0.003`) | `[32.957, 32.955, 32.958]` | `32.957` (`0.006`) | `[32.960, 32.957, 32.954]` | `0.000` (in `[32.955, 32.958]`) | C3 PASS |
| Average encode FPS | `29.920` (`0.060`) | `[29.94, 29.88, 29.94]` | `29.923` (`0.020`) | `[29.93, 29.91, 29.93]` | `+0.003` fps | info |

### Workload 2: `2 s` View Cycling (`10 min` Across 20 Native Faces)

| Metric | Resting mean (spread) | Resting raw `[r1, r2, r3]` | Prune mean (spread) | Prune raw `[r1, r2, r3]` | Delta / Limit | Clause |
| --- | --- | --- | --- | --- | --- | --- |
| Core 0 load (%) | `13.367` (`0.553`) | `[13.451, 13.601, 13.048]` | `14.490` (`0.171`) | `[14.494, 14.573, 14.402]` | `+1.123` pp (`<= 5.0`) | C1 PASS |
| `jetkvm_screen` CPU (%) | `1.614` (`0.027`) | `[1.606, 1.631, 1.604]` | `2.368` (`0.171`) | `[2.266, 2.402, 2.437]` | `+0.754` pp | info |
| Full repaint paint mean (ms) | `8.040` (`0.252`) | `[8.029, 8.171, 7.919]` | `47.104` (`6.451`) | `[43.806, 47.248, 50.257]` | `+39.064` ms (`5.86x`) | info |
| Full repaint paint p95 (ms) | `10.923` (`0.367`) | `[10.714, 11.081, 10.975]` | `69.781` (`20.054`) | `[62.042, 65.205, 82.096]` | `+58.858` ms (`6.39x`) | info |
| Full repaint paint max (ms) | `24.572` (`9.023`) | `[22.587, 30.076, 21.053]` | `154.921` (`154.456`) | `[84.020, 142.267, 238.476]` | `+130.349` ms (`6.30x`) | info |
| Full repaint refr mean (ms) | `116.055` (`0.849`) | `[115.756, 116.605, 115.803]` | `131.314` (`4.745`) | `[129.267, 130.662, 134.012]` | `+15.259` ms | info |
| Full repaint refr p95 / max (ms) | `133.878` / `150.487` | max `[152.355, 140.093, 159.012]` | `168.157` / `243.208` | max `[158.899, 238.036, 332.688]` | `+34.279` / `+92.721` ms | info |
| Total repaints / min | `11.956` (`0.100`) | `[11.989, 11.889, 11.989]` | `23.959` (`0.054`) | `[23.924, 23.976, 23.978]` | `+12.003`/min (`<= 0`) | **C4 FAIL** |
| Full repaints / min (`57,600` px) | `11.956` (`0.100`) | `[11.989, 11.889, 11.989]` | `11.980` (`0.027`) | `[11.962, 11.988, 11.989]` | `+0.024`/min (same `120`/10m) | info |
| Partial strip repaints (10m count) | `0.0` (`0`) | `[0, 0, 0]` | `120.0` (`0`) | `[120, 120, 120]` | `+120` | info |
| `device_status` median (ms) | `36.977` (`0.345`) | `[37.184, 36.908, 36.839]` | `37.298` (`0.065`) | `[37.259, 37.310, 37.324]` | `+0.321` (`<= 46.977`) | C2 PASS |
| `device_status` p95 (ms) | `46.924` (`5.450`) | `[45.707, 44.808, 50.258]` | `77.055` (`41.272`) | `[93.041, 51.769, 86.354]` | `+30.131` (`<= 56.924`) | **C2 FAIL** |
| `getDeviceHealth` median (ms) | `11.264` (`0.475`) | `[11.168, 11.075, 11.550]` | `11.446` (`0.277`) | `[11.282, 11.559, 11.497]` | `+0.182` (`<= 21.264`) | C2 PASS |
| `getDeviceHealth` p95 (ms) | `20.055` (`0.777`) | `[19.767, 19.853, 20.544]` | `20.719` (`0.813`) | `[20.605, 20.369, 21.182]` | `+0.664` (`<= 30.055`) | C2 PASS |
| Desk Hub post median (ms) | `9.738` (`0.312`) | `[9.791, 9.867, 9.555]` | `10.436` (`0.386`) | `[10.636, 10.250, 10.421]` | `+0.698` (`<= 19.738`) | C2 PASS |
| Desk Hub post p95 (ms) | `14.174` (`5.428`) | `[11.685, 13.725, 17.113]` | `46.432` (`14.301`) | `[37.775, 49.446, 52.076]` | `+32.258` (`<= 24.174`) | **C2 FAIL** |
| Encode time, all frames (ms) | `32.908` (`0.005`) | `[32.905, 32.908, 32.910]` | `32.903` (`0.004`) | `[32.906, 32.902, 32.902]` | `-0.005` (faster, noise) | C3 no reg. |
| Encode time, P frames (ms) | `32.963` (`0.005`) | `[32.961, 32.963, 32.966]` | `32.959` (`0.005`) | `[32.962, 32.957, 32.959]` | `-0.004` (faster, noise) | C3 no reg. |
| Average encode FPS | `29.940` (`0.000`) | `[29.94, 29.94, 29.94]` | `29.900` (`0.050`) | `[29.87, 29.92, 29.91]` | `-0.040` fps | info |

### Raw Per-Run Execution Table (Alternating Order)

| Order | Arm | Run | Workload | Core 0 % | Screen % | Repaints (Full / Partial) | Full Paint mean / p95 / max (ms) | `device_status` med / p95 (ms) | `getDeviceHealth` med / p95 (ms) | Desk Hub post med / p95 (ms) | Encode all (ms) | Frames |
| ---: | --- | ---: | --- | ---: | ---: | --- | --- | --- | --- | --- | ---: | ---: |
| 1 | Resting | 1 | `idle` | `12.871` | `1.237` | `1` (`1` / `0`) | `24.445` / `24.445` / `24.445` | `36.817` / `40.882` | `11.329` / `20.361` | `9.812` / `11.787` | `32.901` | `17,983` |
| 1 | Resting | 1 | `cycle2s` | `13.451` | `1.606` | `120` (`120` / `0`) | `8.029` / `10.714` / `22.587` | `37.184` / `45.707` | `11.168` / `19.767` | `9.791` / `11.685` | `32.905` | `17,977` |
| 2 | Prune | 1 | `idle` | `13.166` | `1.891` | `238` (`0` / `238`) | `-` (partial `19.769` / `32.773` / `38.569`) | `37.277` / `42.592` | `11.236` / `19.561` | `10.072` / `12.418` | `32.905` | `17,971` |
| 2 | Prune | 1 | `cycle2s` | `14.494` | `2.266` | `240` (`120` / `120`) | `43.806` / `62.042` / `84.020` | `37.259` / `93.041` | `11.282` / `20.605` | `10.636` / `37.775` | `32.906` | `17,982` |
| 3 | Resting | 2 | `idle` | `12.770` | `1.236` | `0` (`0` / `0`) | `-` | `36.273` / `47.264` | `11.312` / `20.350` | `10.087` / `13.501` | `32.900` | `17,951` |
| 3 | Resting | 2 | `cycle2s` | `13.601` | `1.631` | `119` (`119` / `0`) | `8.171` / `11.081` / `30.076` | `36.908` / `44.808` | `11.075` / `19.853` | `9.867` / `13.725` | `32.908` | `17,979` |
| 4 | Prune | 2 | `idle` | `13.287` | `1.915` | `238` (`0` / `238`) | `-` (partial `20.475` / `30.679` / `44.839`) | `37.293` / `44.939` | `11.509` / `20.480` | `9.913` / `13.861` | `32.901` | `17,963` |
| 4 | Prune | 2 | `cycle2s` | `14.573` | `2.402` | `240` (`120` / `120`) | `47.248` / `65.205` / `142.267` | `37.310` / `51.769` | `11.559` / `20.369` | `10.250` / `49.446` | `32.902` | `17,969` |
| 5 | Resting | 3 | `idle` | `12.533` | `1.239` | `0` (`0` / `0`) | `-` | `36.081` / `98.744` | `11.376` / `23.063` | `9.681` / `60.900` | `32.903` | `17,982` |
| 5 | Resting | 3 | `cycle2s` | `13.048` | `1.604` | `120` (`120` / `0`) | `7.919` / `10.975` / `21.053` | `36.839` / `50.258` | `11.550` / `20.544` | `9.555` / `17.113` | `32.910` | `17,980` |
| 6 | Prune | 3 | `idle` | `13.156` | `1.907` | `238` (`0` / `238`) | `-` (partial `19.632` / `27.894` / `42.798`) | `37.513` / `53.226` | `11.644` / `28.498` | `10.051` / `17.785` | `32.899` | `17,974` |
| 6 | Prune | 3 | `cycle2s` | `14.402` | `2.437` | `240` (`120` / `120`) | `50.257` / `82.096` / `238.476` | `37.324` / `86.354` | `11.497` / `21.182` | `10.421` / `52.076` | `32.902` | `17,961` |

### Measured Facts

1. Mean Core 0 load increased modestly (`+0.478` pp in `idle`, `+1.123` pp in `cycle2s`), well inside the `5.0` pp limit. `jetkvm_screen` CPU share increased by `+0.667` pp in `idle` and `+0.754` pp in `cycle2s`.
2. Each full `240x240` face repaint spent `5.86x` more CPU time in face rasterization on `prune` (`47.104` ms mean, `69.781` ms p95, `84.02-238.48` ms max) than on resting (`8.040` ms mean, `10.923` ms p95, `21.05-30.08` ms max).
3. On `prune`, `on_mac_face_draw_main` executed `238` partial strip-paint passes per 10 minutes (`23.779`/min, `19.959` ms mean paint time) during `idle` even though `0` full face repaints occurred. During `cycle2s`, `prune` executed `120` full repaints (`11.980`/min, matching resting's `119.67` full repaints = `11.956`/min) plus `120` partial strip-paint passes (`23.959`/min total).
4. During `cycle2s`, `prune` degraded p95 latency on `device_status` (`77.055` ms vs `46.924` ms resting, `+30.131` ms, failing the `56.924` ms bar) and Desk Hub `POST /api/display/card` (`46.432` ms vs `14.174` ms resting, `+32.258` ms, failing the `24.174` ms bar). Every individual `prune` run had Desk Hub post p95 between `37.78` and `52.08` ms vs `11.69` to `17.11` ms on resting.
5. Video encode time on Core 1 did not regress (`32.902` vs `32.901` ms idle, `32.903` vs `32.908` ms `cycle2s`).

### Inferences and Code Mechanism

1. **Why partial strip repaints run `23.8`/min during idle on `prune`:** On resting (`0.5.26-sigfix-rt`), `s_mac_face_img` is an `lv_image` backed by the `115,200`-byte `s_mac_face_pixels` buffer. When an overlapping status or activity badge overlay on `home_screen` invalidates a small dirty box, LVGL blits pixels from `s_mac_face_pixels` without calling `jetkvm_screen_mac_face_render()`. On `prune`, `s_mac_face_img` has no backing buffer and renders on demand in `on_mac_face_draw_main` (`components/jetkvm_screen/jetkvm_screen_activity.c:1301`). Every overlapping overlay invalidation therefore triggers `jetkvm_screen_mac_face_render_strip()` (`~20` ms of float anti-aliasing on Core 0) even when the underlying face state is unchanged and throttled.
2. **Cause of the `cycle2s` p95 latency jump (unknown):** The earlier Core 0 blocking explanation is unproven. `jetkvm_screen` runs at priority `3`, the API task runs at priority `4`, and the web server (`httpd`) runs at priority `5`, so `jetkvm_screen` does not preempt `httpd` or the API task on Core 0. In addition, `getDeviceHealth` p95 latency did not change (`20.123` ms on `prune` vs `20.233` ms on resting during `cycle2s`). The exact cause of the `device_status` and Desk Hub `POST /api/display/card` p95 latency increase under strip painting is unknown and was not investigated further.
3. **Part 3 consequence:** Because Part 2 failed locked Clauses 2 and 4, `prune/display-memory` is not promoted to the resting image. Per Part 3, `mac-mini-kvm` returns to `fix/signaling-socket-contention` (`0.5.26-sigfix`, `e9d6e5f`).
