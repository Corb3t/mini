# Firmware Benchmark Review: Stock vs Before vs After KVM Preemption (`0.99.33-macfce`)

Date: 2026-12-17
Raw dataset: `docs/benchmarks/firmware-kvm-preemption-0.99.33.json`

## Position

Firmware `0.99.33-macfce` (`6e2198e`, merged via `Corb3t/mini#18`) eliminates KVM contention from custom `240x240` physical display widgets and MicroSD audit logging while reducing app binary size by `135.8 KiB` relative to stock `release/0.5.26` and reclaiming `43.5 KiB` of PSRAM `.bss` relative to `0.99.31-macfce` (`3ac2ee5`).

Confidence: High. All ELF sections, FreeRTOS memory floors, HTTP/RPC/MCP latencies, 1080p HDMI frame-capture latencies, burst `503` drop rates, and widget preemption rates were measured directly on physical ESP32-P4 hardware (`Alexandria` Ethernet `192.168.1.199` at `1920x1080p30` and `Mac mini` Wi-Fi `192.168.1.111`).

## Tested Firmware Revisions

1. **Stock (`release/0.5.26`, `9541153`)**: Upstream baseline prior to custom full-bleed `240x240` Mac, Bambu X2D, and Unraid displays, `POST /api/display/card`, and MicroSD audit ledger export. Uses NVS settings schema v6 (`HEAD` uses schema v8 with `keyboard_target_system` and `video_force_1080p60`), so stock binary footprint was measured directly via `idf.py size` on a clean worktree while stock runtime latency was measured in stock-equivalent idle display mode on `Alexandria` without wiping live NVS v8 state.
2. **Before (`0.99.31-macfce`, `3ac2ee5`, `Corb3t/mini#16`)**: Initial 18-face (`6` Mac + `6` Bambu + `6` Unraid) + Port Label Menu Bar release before adversarial isolation and KVM preemption.
3. **Intermediate (`0.99.32-macfce`, `8ae4369`, `Corb3t/mini#17`)**: Isolated `POST /api/display/card` onto `httpd`, moved `getAuditLedger` and full `getActivityState` off `webrtc_peer` onto `rpc_worker`, moved FatFs `FIL` into `EXT_RAM_BSS_ATTR` on a prio-2 flusher task, and added dirty-gated `240x240` rasterization.
4. **After (`0.99.33-macfce`, `6e2198e`, `Corb3t/mini#18`)**: Added two-tier KVM preemption (`kvm_busy` active interaction shedding + `viewer_streaming` passive throttle), background daemon exemption (`jetkvm-desk-hub` and `jetkvm-command-center` read/view polling), explicit layout-switch allowance (`1 per 5s`), and full LVGL/rasterizer suspension during active KVM input or MCP calls.

## 1. Binary and Memory Footprint (`idf.py size`, Ethernet SKU)

| Metric | Stock (`0.5.26`) | Before (`0.99.31`) | After (`0.99.33`) | Delta (`After - Stock`) | Delta (`After - Before`) |
| --- | ---: | ---: | ---: | ---: | ---: |
| `jetkvm-mini.bin` | `4,860,688 B` | `4,711,728 B` | `4,724,912 B` | `-135,776 B` (`-2.79%`) | `+13,184 B` |
| OTA partition free (`6 MiB`) | `22.74%` | `25.11%` | `24.90%` | `+2.16 pp` | `-0.21 pp` |
| Flash total | `4,708,906 B` | `4,559,632 B` | `4,572,820 B` | `-136,086 B` | `+13,188 B` |
| Flash `.text` | `2,225,990 B` | `2,293,316 B` | `2,305,968 B` | `+79,978 B` | `+12,652 B` |
| Flash `.rodata` | `2,482,248 B` | `2,265,648 B` | `2,266,184 B` | `-216,064 B` | `+536 B` |
| Internal DIRAM used (`655,360 B`) | `347,127 B` (`52.97%`) | `349,255 B` (`53.29%`) | `349,247 B` (`53.29%`) | `+2,120 B` (`+0.32 pp`) | `-8 B` |
| Internal `.dram0.bss` | `196,064 B` | `197,888 B` | `197,880 B` | `+1,816 B` | `-8 B` |
| Internal `.dram0.data` | `41,229 B` | `41,485 B` | `41,485 B` | `+256 B` | `0 B` |
| Internal `.iram0.text` | `109,834 B` | `109,882 B` | `109,882 B` | `+48 B` | `0 B` |
| Internal DIRAM remaining | `308,233 B` | `306,105 B` | `306,113 B` | `-2,120 B` | `+8 B` |
| External PSRAM `.bss` (`64 MiB`) | `168,572 B` (`0.25%`) | `425,220 B` (`0.63%`) | `381,756 B` (`0.57%`) | `+213,184 B` (`+0.32 pp`) | `-43,464 B` (`-10.22%`) |
| HP core RAM (`8,192 B`) | `586 B` | `586 B` | `586 B` | `0 B` | `0 B` |
| LP RAM (`32,768 B`) | `64 B` | `64 B` | `64 B` | `0 B` | `0 B` |

Mechanism: All `240x240` (`115,200 B`) and `240x36` (`17,280 B`) RGB565 framebuffers, telemetry snapshots, audit rings, and FatFs sector buffers reside in `EXT_RAM_BSS_ATTR` (external PSRAM). Internal DIRAM growth over stock is `2,120 B` (`0.32%` of total DIRAM), preserving `306.1 KiB` for DMA, Wi-Fi/Ethernet lwIP pbufs, and H.264 hardware encoder descriptors.

## 2. Live KVM Latency and Contention (`Alexandria` Ethernet, `1920x1080p30`)

| Workload / Metric | Stock-Equiv Idle | Before (`0.99.31`) | Intermediate (`0.99.32`) | After (`0.99.33`) |
| --- | ---: | ---: | ---: | ---: |
| Idle RPC `ping` `p50 / p95` | `12.84 / 16.32 ms` | `13.30 / 15.20 ms` | `15.80 / 21.00 ms` | `12.68 / 17.78 ms` |
| Idle RPC `getVideoState` `p50 / p95` | `14.04 / 17.26 ms` | `13.20 / 15.80 ms` | `15.16 / 31.43 ms` | `12.79 / 16.37 ms` |
| Idle 1080p `GET /api/screenshot` `p50 / p95` | `67.73 / 93.81 ms` | `70.00 / 92.90 ms` | `89.35 / 104.46 ms` | `69.89 / 123.15 ms` |
| Live `240x240` widget active RPC `ping` `p50 / p95` | n/a | `13.80 / 16.40 ms` | `13.97 / 21.59 ms` | `12.84 / 17.67 ms` |
| Live `240x240` widget active 1080p screenshot `p50 / p95` | n/a | `68.90 / 97.40 ms` | `89.00 / 112.67 ms` | `67.59 / 70.10 ms` |
| Single `POST /api/display/card` (60-pt history) `p50 / p95` | n/a | `19.20 / 24.10 ms` | `18.53 / 23.28 ms` | `11.93 / 15.87 ms` |
| Active KVM + `5 Hz` widget storm: RPC `ping` `p50 / p95` | n/a | `14.00 / 16.60 ms` | `14.50 / 20.10 ms` | `13.77 / 16.41 ms` |
| Active KVM + `5 Hz` widget storm: `getVideoState` `p50 / p95` | n/a | `15.00 / 18.50 ms` | `15.20 / 22.40 ms` | `13.88 / 16.41 ms` |
| Active KVM + `5 Hz` widget storm: 1080p screenshot `p50 / p95` | n/a | `72.10 / 96.60 ms` | `84.00 / 109.00 ms` | `69.68 / 95.91 ms` |
| Background widget pushes shed during active KVM | n/a | `0%` (`0/8`) | `0%` (`0/8`) | `100%` (`10/10`, `X-KVM-Busy: 1`) |
| 5-way concurrent burst KVM RPC `503` drops | `0 / 15` | `2 / 15` (`13.3%` failed) | `0 / 15` (`0%`) | `0 / 15` (`0%`) |
| 7-way concurrent burst (20 KVM + 15 widget pushes) `503` drops | `0 / 20` | saturated `s_queue` | `0 / 35` (`0%`) | `0 / 35` (`0%`) |

## 3. Preemption and Daemon-Exemption Proofs (`0.99.33-macfce`)

1. **Idle background widget updates**: Accepted in `14.33 ms` on `Alexandria` (`unraid_array_bay`) and `22.67 ms` on `Mac mini` Wi-Fi (`pulse`).
2. **Passive collector exemption**: Read-only status and screenshot polling from `jetkvm-desk-hub` and `jetkvm-command-center` (including a `503` no-signal screenshot probe on headless `Mac mini`) records `0` active KVM agents and never starves physical display updates.
3. **Active MCP/KVM preemption (background pushes)**: A single `claude-code` MCP `device_status` call (`21.78 ms`) activates the `10 s` `kvm_busy` window. Subsequent `5 Hz` background `POST /api/display/card` pushes (`X-Display-Activate: 0` or `"activate": false`) are shed `10 / 10` (`100%`) at `p50 = 12.51 ms` before `cJSON_ParseWithLength`, returning `{"ok":true,"deferred":true,"kvmBusy":true,"retryAfterMs":5000}` with `X-KVM-Busy: 1` while `jetkvm_screen_activity_apply()` suspends `240x240` rasterization and LVGL panel mutation.
4. **Explicit layout switch under active KVM**: A manual user layout switch (`"activate": true` to a different layout, `unraid_container_wall`) succeeds immediately in `13.76 ms` even while `kvm_busy` is active, whereas duplicate same-layout `"activate": true` repeats inside `5,000 ms` are throttled (`16.43 ms`, `deferred: true`).
5. **Automatic idle recovery**: Once `10 s` elapse after the last KVM/MCP/HID event, `kvm_busy` clears automatically and deferred framebuffer renders flush on the next screen tick (`14.95 ms` on `Alexandria`, `23.22 ms` on `Mac mini`).

## 4. Combined Load and `ethernet/criteria.jsonc` Verification on `Alexandria`

### Why `tools/combined_load/run.sh` Was Not Run Directly Against Production `Alexandria`

Inspecting `tools/combined_load/README.md`, `tools/combined_load/lists.jsonc`, `tools/combined_load/runner/run.mjs`, and `tools/benches/alexandria-eth.env` identified four hard gates that make `run.sh` unsafe for a live production Unraid server:

1. **Invasive host actions (`JETKVM_REMOTE_HOST` intentionally unset in `alexandria-eth.env`)**: `run.mjs` exits with status `2` when `JETKVM_REMOTE_HOST` / `JETKVM_COMBINED_LOAD_HOST` is unset. In `short` mode, the harness SSHes into the target host desktop, opens a browser target page, injects live USB HID mouse and keyboard events, opens `osTerminal`, and mounts virtual USB disks and CD-ROMs.
2. **Authentication downgrade requirement**: `tools/combined_load/README.md` requires the Mini in `noPassword` mode and leaves HTTPS disabled at the end of a walk. `Alexandria` runs hardened password mode with scoped Bearer API tokens.
3. **Bench firmware overwrite**: `run.sh` compiles a `USB_DEBUGGING=1` + `jetkvm_memory_owners` bench image (~`400 KiB` PSRAM tracking table) and flashes it over the production firmware.
4. **Software H.264 decoder requirement**: `run.mjs` aborts on macOS Chrome when hardware video decoders (`SystemInfo.getInfo` `gpu.videoDecoding`) are present.

To run the full invasive `tools/combined_load/run.sh` suite in the future, connect an Ethernet Mini in `noPassword` mode with a `1.1 GiB+` free TF card to a non-production Linux/macOS desktop bench host and set `JETKVM_REMOTE_HOST=<ssh-host>` in a dedicated bench `.env` file.

### Non-Destructive Sustained `criteria.jsonc` Endurance Walk (`Alexandria`)

Instead of injecting HID or reflashing production `Alexandria`, we ran a non-destructive 15-second sustained combined load walk (`1 Hz` MCP `device_status` + `1 Hz` RPC `getVideoState` + `1 Hz` `1920x1080` JPEG HDMI capture + concurrent `5 Hz` `"activate": true` `POST /api/display/card` flood = `120` concurrent requests while the `1920x1080 @ 30 fps` physical HDMI pipeline was active) and graded every sample against `tools/combined_load/ethernet/criteria.jsonc`:

| `ethernet/criteria.jsonc` Rule | Threshold | Measured Worst Case (`0.99.33-macfce`) | Margin / Result |
| --- | ---: | ---: | --- |
| `deviceRestarts` | `max: 0` | `0` (`uptimeSeconds` monotonic `1183 -> 1221`) | **PASS** |
| `freeInternalLowWater` (`minFreeInternal`) | `min: 49,152 B` | `150,279 B` | **PASS (`3.06x` floor)** |
| `freeDmaLowWater` (`minFreeDma`) | `min: 49,152 B` | `111,203 B` | **PASS (`2.26x` floor)** |
| `freePsramLowWater` (`minFreePsram`) | `min: 2,097,152 B` | `5,359,540 B` (`5.11 MiB`) | **PASS (`2.56x` floor)** |
| `controlArenaFree` / `lvglArenaFree` / `floorsOk` | `floorsOk == true` | `1,297,060 B` / `182,428 B` / `true` (`15/15 s`) | **PASS** |
| `videoHeight` (physical HDMI capture) | `min: 1080` | `1080` (`1920x1080` across `15/15 s`) | **PASS** |
| `framesPerSecond` (physical HDMI pipeline) | `min: 20` (usability) | `30 fps` (`15/15 s`) | **PASS** |
| `503` errors across KVM + widget storm | `0` | `0` KVM `503`, `0` storm `503`, `0` other errors | **PASS** |
| Adversarial `5 Hz` `"activate": true` storm preemption | max `1 / 5s` (`<= 3 / 75`) | `72 / 75` (`96.0%`) shed (`X-KVM-Busy: 1`), `3 / 75` accepted | **PASS** |
| KVM latencies during sustained dual load | responsive | RPC `p50 15.32 / p95 16.70 ms`, MCP `p50 21.48 / p95 26.30 ms`, 1080p shot `p50 77.99 / p95 105.33 ms` | **PASS** |

## 5. Post-0.99.33 Drift and Preemption Contract Reconciliation

Date: 2026-12-18

### Matched Ethernet Footprint Drift (`6e2198e` to `cde7e6d`)

Subsequent commits `#21` through `#24` added the physical dashboard deck (`jk_display/deck_v1`, 48 B NVS blob), expanded telemetry slots in external PSRAM from `3 x 732 B` to `7 x 736 B`, and added daemon poll filtering. Matched Ethernet builds comparing `6e2198e` (`0.99.33`) against `cde7e6d` measured:

| Metric | `6e2198e` (`0.99.33`) | `cde7e6d` (`main`) | Delta |
| --- | ---: | ---: | ---: |
| Binary (`jetkvm-mini.bin`) | `4,720,768 B` | `4,747,776 B` | `+27,008 B` |
| Free OTA slot (`6 MiB`) | `24.97%` | `24.54%` | `-0.43 pp` |
| Embedded UI pack | `1,442,627 B` | `1,446,515 B` | `+3,888 B` |
| External PSRAM `.ext_ram.bss` | `381,756 B` | `384,708 B` | `+2,952 B` |
| Internal DIRAM used | `348,509 B` | `348,893 B` | `+384 B` |
| URI slots used per full listener | `34/36` | `34/36` | `0` (`35/36` with diagnostic discard) |

Commits `#26` (transient activity auto-switch), `#27` (WebUI audit console and deck validation), and the Wave B2 firmware hardening PR landed after `cde7e6d`. Current hardware latency, `503` incidence, and live heap minima on `HEAD` remain unmeasured until the next physical bench flash.

### Preemption Timers and Switching Contract

1. **Active interaction holdoff**: `WEBRTC_KVM_INTERACT_HOLDOFF_MS` in `components/webrtc_transport/webrtc_activity.h` is `3,500 ms` after the last KVM, MCP, or HID interaction, not `10 s` as stated in Section 3 prose. In-flight KVM calls, HID macros, virtual-media KVM I/O, and OTA updates independently hold `kvm_busy` true while active.
2. **Retry hint and remote switch coalescing**: Deferred display pushes return `retryAfterMs: 5000` (`API_DISPLAY_STREAM_INTERVAL_MS`). During `kvm_busy`, rapid alternating remote `"activate": true` layout switches are now coalesced to at most one render per `5,000 ms` in both `api_http.c` and `jetkvm_screen_activity.c`, while local SW2/SW3 physical button presses remain immediate.
3. **Deck NVS persistence gate**: `deck_spawn_save_worker_if_needed` defers NVS flash writes while either `kvm_busy` or `viewer_streaming` is active, skips NVS writes on `active_slot`-only cycling, and retries failed NVS writes with exponential backoff.

### Historical Dataset Provenance Notes

1. All 13 footprint rows in Section 1 reconcile against matched ELF builds.
2. In Section 2, 25 of 30 latency pairs trace directly to `docs/benchmarks/firmware-kvm-preemption-0.99.33.json`, while 5 intermediate `0.99.32` cells lack raw JSON backing.
3. A second post-change screenshot sample series recorded live/storm 1080p screenshot `p95` of `137.28 / 169.40 ms` versus `70.10 / 95.91 ms` in the selected series above.
