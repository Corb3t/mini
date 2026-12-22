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

*(Pending Part 1 host verification and Part 2 hardware runs.)*
