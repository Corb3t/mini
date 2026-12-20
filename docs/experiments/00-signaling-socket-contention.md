# WebRTC Peer-Admission and Signaling Contention Fix (`fix/signaling-socket-contention`)

## Root Cause (Measured on `mac-mini-kvm`)

1. **PSRAM Peer-Admission Starvation:** `open_peer()` in `webrtc_transport.c` reserves `1,835,008` B on top of the `4,194,304` B `JETKVM_MEMORY_PSRAM_ADMISSION_FLOOR_BYTES`, requiring `psramFree >= 6,029,312` B. Custom firmware features allocated ~`717 KiB` in general PSRAM while pre-carved `controlArena` (`1,310,720` B) held `1,027,756` B minimum free and `lvglArena` (`262,144` B) held `160,776` B minimum free. With Tailscale running (`866,324` B), `psramFree` fell to `5,848,200` B (`-181,112` B deficit). Every browser SDP offer failed `jetkvm_memory_policy_try_reserve_peer()` with `ESP_ERR_NO_MEM`, triggering a `30 s` backoff and browser timeout (*"The KVM did not answer"*).
2. **HTTP Listener Socket Exhaustion and Signaling Latency:** `httpd` `max_open_sockets = 8` starved when browser asset loads overlapped background `/api/mcp` and `/webrtc/stats` clients. In addition, `open_peer()` queued `webrtc_transport_http_close_idle_tls()` onto `httpd` even when HTTPS was inactive, and `webrtc_websocket.c` waited on a `50 ms` periodic timer instead of waking immediately on `outbound_push()`.

## Implementation (`e9d6e5f`)

- Reclaimed `324,992` B (`+317.4 KiB`) from general PSRAM into pre-carved policy arenas:
  - `api_http.c`: `call->reply` (`131,072` B) moved to `controlArena`.
  - `webrtc_activity.c`: `s_ring` (`45,056` B) and `s_audit_buf` (`16,384` B) moved to `controlArena`.
  - `jetkvm_screen_activity.c`: `s_mac_face_pixels` (`115,200` B) and `s_port_bar_pixels` (`17,280` B) moved to `lvglArena` on `ESP_PLATFORM`.
- Raised `httpd` `max_open_sockets` from `8` to `12` (`OPEN_SOCKETS_PER_SERVER = 16`, `CONFIG_LWIP_MAX_SOCKETS = 32`).
- Guarded `webrtc_transport_http_close_idle_tls()` with `webrtc_transport_http_tls_active()`.
- Added `webrtc_websocket_notify()` called from `outbound_push()` for `WEBRTC_TRANSPORT_SESSION_LOCAL_CONTROLLED` sessions.

## Benchmark Comparison on `mac-mini-kvm` (`0.5.26-g0d04c` Stock vs `0.5.26-sigfix`)

Flashed image: `0.5.26-sigfix` (`6,156,592` B, ELF SHA-256 `f9aaf27198475ce62f1cb71453eb3e68e46379a5c1db42224e13d14dac5eb593`, binary SHA-256 `03fec0d845100bd57d4acedde07cf1559c9e3f60e39bdeaa548a2534da5c676d`). Tailscale status during test: `backendState: "Running"`, `online: true`, IP `100.123.147.117`.

| Scenario / Metric | Stock `0.5.26-g0d04c` (Tailscale ON) | Stock `0.5.26-g0d04c` (Tailscale Paused) | `0.5.26-sigfix` (Tailscale ON) | `0.5.26-sigfix` (Tailscale ON + 4 HTTP Pollers) |
| --- | --- | --- | --- | --- |
| Connection success | `0 / 3` (`0%`) | `4 / 4` (`100%`) | `3 / 3` (`100%`) | `3 / 3` (`100%`) |
| `admissionDenials` delta | `+3` (refused every offer) | `0` | `0` | `0` |
| WS open to SDP answer mean / spread (ms) | timeout (`> 10000`) | `62.25` / `13` (`[58, 69, 56, 66]`) | `47.33` / `3` (`[49, 46, 47]`) | `90.33` / `5` (`[88, 90, 93]`) |
| Offer to SDP answer mean / spread (ms) | timeout (`> 10000`) | n/a | `36.00` / `2` (`[37, 35, 36]`) | `79.67` / `4` (`[77, 81, 81]`) |
| WS open to first decoded frame mean / spread (ms) | timeout (`> 10000`) | `772.75` / `198` (`[681, 874, 676, 860]`) | `766.33` / `79` (`[774, 723, 802]`) | `834.33` / `519` (`[1020, 982, 501]`) |
| Concurrent `/webrtc/stats` poller (`ok` / `err` / max gap) | starved (`> 2000 ms` gap in Walk 2) | n/a | n/a | `140` / `0` / `346 ms` |
| `psramMinimum` watermark after runs (B) | `4,648,404` | `4,648,404` | `4,924,168` (`+275,764` B) | `4,924,168` |
| Policy arena failures (`control` / `lvgl` / `json` / `peer`) | `0 / 0 / 0 / 0` | `0 / 0 / 0 / 0` | `0 / 0 / 0 / 0` | `0 / 0 / 0 / 0` |
| `combined_load --list=short` (started with Tailscale ON) | `FAIL` (`allOff` `video on` timed out) | `PASS` (only when Tailscale pre-disabled) | `PASS` (`3 min 24 s`, `0` glitches, `2042 KiB/s` upload, `0` kept bytes on `video`/`https`/`storage`) | n/a |
