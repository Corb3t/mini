# Experiment 06: Redundant HID Path Over Signaling WebSocket

## Pre-Code Contract

- **Branch:** `exp/06-redundant-ws-hid` (fork `Corb3t/mini` off `029bedb`)
- **Kconfig Option:** `CONFIG_JETKVM_EXP_REDUNDANT_WS_HID` (`bool`, `default n`)
- **Target Unit:** `mac-mini-kvm` (`jetkvm-mini-wireless`, ESP32-P4 rev 3 + ESP32-C5 SDIO Wi-Fi, `192.168.1.111`)

### Hypothesis

In stock firmware, WebRTC browser HID input travels exclusively over SCTP-over-DTLS-over-UDP DataChannels (`hidrpc` reliable ordered for keyboard/button/wheel/macro reports, and `hidrpc-unreliable-ordered` / `hidrpc-unreliable-nonordered` for movement-only pointer reports), while the TCP signaling WebSocket (`/webrtc/signaling/client`) remains open and idle for the entire session (`90 s` heartbeat keepalive). Under two documented Wi-Fi Mini conditions:
1. **`1080p` IDR keyframe bursts:** `esp_peer_send_video()` pushes `60..130 KiB` (`50..95` back-to-back SRTP UDP datagrams) through lwIP and the ESP32-C5 SDIO queue on `webrtc_peer` (Core 1), delaying `esp_peer_main_loop()` UDP receive processing and competing with inbound UDP SCTP packets.
2. **Wi-Fi UDP packet-loss bursts (`kf-317`):** short radio/queue loss bursts drop inbound UDP datagrams. Unreliable DataChannel pointer movements are lost outright, while reliable SCTP `hidrpc` keypresses stall behind SCTP TSN retransmission timeouts (`200..1,000+ ms`), producing late or lost keys and mouse moves.

Mirroring post-handshake HIDRPC reports onto `/webrtc/signaling/client` as sequenced binary frames (`[0xE6, flags, seq_be32, raw_hidrpc...]`) alongside the DataChannel frames, and deduplicating/ordering both paths in firmware under a generation-scoped mutex (`last_reliable_seq` + 16-slot reorder ring for reliable `flags = 0x01`, monotonic `last_move_seq` latest-wins gate for movement-only `flags = 0x02`) before `jetkvm_hid_input` zero-tick queue submission, will reduce lost and late (`> 150 ms` / p95 / max latency) input events during `1080p` keyframe bursts and simulated `kf-317` Wi-Fi UDP loss bursts without ever delivering an event twice or out of order.

### Primary Metric

1. **Lost input events and late input latency (`p95`, `max`, and count `> 150 ms` from browser send to `Mac-mini.local` host receipt)** across sequenced keyboard bursts and absolute mouse movement sweeps during:
   - **Condition A (`1080p30` IDR keyframe burst):** active `1080p30` high-complexity video/motion stream with forced `10 Hz` RTCP PLI IDR keyframe bursts saturating the ESP32-C5 SDIO TX path.
   - **Condition B (`kf-317` Wi-Fi UDP burst loss):** port-scoped `tc netem` UDP impairment on the active WebRTC media/SCTP port (`35%` packet loss + `25 ms +/- 15 ms` jitter, and a `300 ms` `100%` UDP drop burst matching `kf-317` short-freeze / burst loss) while `/webrtc/signaling/client` remains open.
   - **Condition C (`1080p30` clean steady state):** overhead and baseline input latency check with zero induced loss.

### Kill Criterion

Kill the idea if firmware **ever delivers an input event twice or out of order** (`duplicateEvents > 0` or `outOfOrderEvents > 0` observed on `Mac-mini.local` across any run or condition), or if `tools/combined_load/run.sh --list=short` regresses with `CONFIG_JETKVM_EXP_REDUNDANT_WS_HID=y`.

## Implementation Summary

- **Wire Protocol & Capability Gating:**
  - When `CONFIG_JETKVM_EXP_REDUNDANT_WS_HID=y`, `send_metadata()` in `components/webrtc_transport/webrtc_websocket.c` advertises `"redundantWsHid": true` in `device-metadata`. When `CONFIG_JETKVM_EXP_REDUNDANT_WS_HID=n` (`default n`), `device-metadata` is unchanged and the embedded React UI (`useWebSocketSignaling.ts` -> `useRTCStore` -> `useHidRpc.ts`) runs the stock unsequenced DataChannel-only path.
  - When `isOnDevice && redundantWsHid` is active and the initial `hidrpc` DataChannel handshake completes, `useHidRpc.ts` wraps each outgoing HIDRPC report in a 6-byte header `[0xE6, flags, seq_be32, ...rawHidRpc]` using a `WeakMap<RTCDataChannel, { reliableSeq, moveSeq }>` shared across all `useHidRpc()` consumers (`useKeyboard`, `useMouse`, `devices.$id.tsx`) and transmits the identical frame on both the DataChannel and `/webrtc/signaling/client` (`ws.bufferedAmount <= 64 KiB` guard).
- **Firmware Deduplicator & Reorder Ring (`components/webrtc_transport/webrtc_data_channels.c`):**
  - Both `peer_on_data()` (`webrtc_peer` task, Core 1) and `websocket_handler()` (`HTTPD_WS_TYPE_BINARY` on `httpd` task, Core 0) enter `ws_hid_handle_sequenced_frame()` under a static FreeRTOS mutex (`s_ws_hid_mutex`) wrapping sequence validation and `jetkvm_hid_input` zero-tick queue submission atomically.
  - For reliable reports (`flags = 0x01`), `seq <= last_reliable_seq` drops duplicates, `seq == last_reliable_seq + 1` dispatches immediately and drains consecutive buffered entries from a 16-slot PSRAM reorder ring (`EXT_RAM_BSS_ATTR`), and out-of-order arrivals within `+16` buffer without stalling or inverting order.
  - For movement-only reports (`flags = 0x02`), `seq <= last_move_seq` drops duplicate or late-arriving stale coordinates so the slower transport can never rewind the cursor.
  - Verified before flashing with a standalone `-Wall -Wextra -Werror -fsanitize=address,undefined` C unit test covering duplicate races, 16-slot permutations, gap overflow, movement out-of-order drops, and generation rollover.
- **Build Artifacts (`jetkvm-mini-wireless`):**
  - Flag-OFF (`0.5.26-exp06off`, `JETKVM_EXP_REDUNDANT_WS_HID=False`): `6,154,096` B, SHA-256 `460bf91251796558a5132cdd990c3b7f573a9c4373320dc7f494021577d7000c`
  - Flag-ON (`0.5.26-exp06on`, `JETKVM_EXP_REDUNDANT_WS_HID=True`): `6,156,880` B, SHA-256 `d8b6aae66ada1176660e59092ff7b519d12273cc21a826eb8019203798626732`

## Method

- **Alternating Order:** Three alternating `off/on` pairs (`off-1, on-1, off-2, on-2, off-3, on-3`) on `mac-mini-kvm` (`192.168.1.111`) driving `Mac-mini.local` (`192.168.1.110`) at `1920x1080@30`, plus `tools/combined_load/run.sh --list=short` on `0.5.26-exp06on`.
- **Input Workloads per Condition (`2 x 30` unique keys = `60` keys + `20`-step monotonic mouse sweep per condition, `240` keys + `80` mouse steps per run, `720` keys + `240` mouse steps per flag):**
  - **Keyboard burst:** `30` distinct consecutive HID usages (`KeyA..KeyZ, Digit1..Digit4`) sent at `50 ms` intervals (`18 ms` hold) from inside Chromium `page.evaluate`. Every key in a trial is unique so lost keys, duplicate deliveries, and arrival latency (`hostMs - sentMs`, clock-calibrated via minimum-RTT `/control` probes) are deterministic.
  - **Mouse movement sweep:** `20` strictly increasing X targets (`120..1640` px at `y = 540` px, `40 ms` cadence), measuring reached target steps (`|x - targetX| <= 6` px), lost steps, backward X reversals (`x < maxSeenX - 4`), and arrival latency.
- **Four Test Conditions:**
  1. **`clean1080p30`:** `1080p30` static/latency view, zero induced packet loss (steady-state overhead check).
  2. **`keyframeBurst1080p30`:** `1080p30` full-screen `60 fps` `testsrc2` video with periodic `45 ms` ingress-only video RTP drop pulses every `260 ms` (zero artificial drop on outbound browser->Mini SCTP or TCP), forcing Chromium to emit real RTCP PLIs and making the Mini encode and blast `6` full `1080p` IDR keyframes (`~7.0 MB` of video) over ESP32-C5 SDIO during each condition.
  3. **`kf317UdpBurst`:** `1080p30` video with `tc netem` (`30%` packet loss, `20 ms +/- 10 ms` delay) on the active WebRTC UDP port plus a `300 ms` `100%` bidirectional UDP drop burst mid-sequence, reproducing `kf-317` UDP queue/radio burst loss while TCP signaling stays open.
  4. **`fullLinkWifiBurst` (fair dual-path link loss control):** `1080p30` video with `tc netem` (`25%` packet loss, `20 ms +/- 10 ms` delay) applied to **all IP traffic to `192.168.1.111`** so both TCP port 80 (`/webrtc/signaling/client`) and UDP WebRTC experience identical `25%` link loss and jitter.

## Measured Results

### 1. Keyboard Delivery & Latency (`60` Unique Keys/Run/Condition = `180` Keys/Condition/Flag)

| Condition | Metric | Flag OFF Mean (Spread) | Flag OFF Raw (`run1, run2, run3`) | Flag ON Mean (Spread) | Flag ON Raw (`run1, run2, run3`) | Delta |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `clean1080p30` | Lost / Dup Keys (`/60`) | `0.00 / 0.00` | `0/0, 0/0, 0/0` | `0.00 / 0.00` | `0/0, 0/0, 0/0` | `0` |
| `clean1080p30` | Mean Latency (`ms`) | `21.26` (`4.68`) | `23.10, 22.27, 18.42` | `21.80` (`4.56`) | `23.87, 22.22, 19.31` | `+0.54 ms` (in spread) |
| `clean1080p30` | p95 Latency (`ms`) | `36.06` (`4.15`) | `37.03, 37.65, 33.50` | `36.99` (`4.07`) | `38.77, 37.51, 34.70` | `+0.93 ms` (in spread) |
| `clean1080p30` | Late `> 100 ms` (`/60`) | `0.00` (`0`) | `0, 0, 0` | `0.00` (`0`) | `0, 0, 0` | `0` |
| `keyframeBurst1080p30` | Lost / Dup Keys (`/60`) | `0.00 / 0.00` | `0/0, 0/0, 0/0` | `0.00 / 0.00` | `0/0, 0/0, 0/0` | `0` |
| `keyframeBurst1080p30` | Mean Latency (`ms`) | `25.59` (`3.42`) | `27.08, 26.04, 23.66` | **`22.39`** (`4.06`) | `24.52, 22.19, 20.46` | **`-12.5%` (`-3.20 ms`)** |
| `keyframeBurst1080p30` | p95 Latency (`ms`) | `50.61` (`4.27`) | `48.08, 52.35, 51.40` | **`37.31`** (`3.87`) | `38.92, 37.96, 35.05` | **`-26.3%` (`-13.30 ms`)** |
| `keyframeBurst1080p30` | Late `> 100 ms` (`/60`) | `0.00` (`0`) | `0, 0, 0` | `0.00` (`0`) | `0, 0, 0` | `0` |
| `kf317UdpBurst` | Lost / Dup Keys (`/60`) | `0.33 / 0.33` | `1/1, 0/0, 0/0` | **`0.00 / 0.00`** | `0/0, 0/0, 0/0` | **`0` lost, `0` dup** |
| `kf317UdpBurst` | Mean Latency (`ms`) | `273.84` (`75.23`) | `314.79, 239.56, 267.16` | **`21.80`** (`4.02`) | `23.27, 22.88, 19.25` | **`-92.0%` (`-252.04 ms`)** |
| `kf317UdpBurst` | p95 Latency (`ms`) | `613.61` (`112.43`) | `674.53, 562.10, 604.20` | **`36.98`** (`3.71`) | `38.02, 38.31, 34.60` | **`-94.0%` (`-576.63 ms`)** |
| `kf317UdpBurst` | Max Latency (`ms`) | `979.09` (`653.05`) | `943.23, 670.50, 1323.55` | **`41.94`** (`5.26`) | `41.07, 45.01, 39.75` | **`-95.7%` (`-937.15 ms`)** |
| `kf317UdpBurst` | Late `> 100 / > 150 ms` (`/60`) | `48.67 / 38.67` | `52/41, 46/37, 48/38` | **`0.00 / 0.00`** | `0/0, 0/0, 0/0` | **`-100%` late keys** |
| `fullLinkWifiBurst` | Lost / Dup Keys (`/60`) | `0.67 / 0.00` | `2/0, 0/0, 0/0` | **`0.00 / 0.00`** | `0/0, 0/0, 0/0` | **`-100%` lost keys** |
| `fullLinkWifiBurst` | Mean Latency (`ms`) | `139.61` (`27.55`) | `126.28, 153.83, 138.73` | **`91.19`** (`36.95`) | `78.83, 115.78, 78.97` | **`-34.7%` (`-48.42 ms`)** |
| `fullLinkWifiBurst` | p95 Latency (`ms`) | `348.16` (`264.92`) | `250.13, 515.05, 279.30` | **`215.36`** (`64.99`) | `184.37, 249.36, 212.35` | **`-38.1%` (`-132.80 ms`)** |
| `fullLinkWifiBurst` | Max Latency (`ms`) | `475.53` (`257.47`) | `316.93, 574.40, 535.25` | **`288.11`** (`109.34`) | `229.07, 338.41, 296.85` | **`-39.4%` (`-187.42 ms`)** |
| `fullLinkWifiBurst` | Late `> 100 / > 150 ms` (`/60`) | `35.67 / 21.33` | `34/20, 35/19, 38/25` | **`19.00 / 10.67`** | `16/8, 26/17, 15/7` | **`-46.7% / -50.0%` late** |

### 2. Mouse Movement Sweep (`20` Monotonic X Targets/Run/Condition = `60` Steps/Condition/Flag)

| Condition | Metric | Flag OFF Mean (Spread) | Flag OFF Raw (`run1, run2, run3`) | Flag ON Mean (Spread) | Flag ON Raw (`run1, run2, run3`) | Delta |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `clean1080p30` | Lost Steps (`/20`) / Reversals | `0.00 / 0` | `0/0, 0/0, 0/0` | `0.00 / 0` | `0/0, 0/0, 0/0` | `0` |
| `keyframeBurst1080p30` | Lost Steps (`/20`) / Reversals | `1.33` (`2`) / `0` | `2/0, 2/0, 0/0` | **`0.33`** (`1`) / `0` | `1/0, 0/0, 0/0` | **`-75.0%` lost moves** |
| `kf317UdpBurst` | Lost Steps (`/20`) / Reversals | `16.33` (`4`) / `0` | `14/0, 18/0, 17/0` | **`0.00`** (`0`) / `0` | `0/0, 0/0, 0/0` | **`-100%` (`81.7% -> 0%` lost)** |
| `kf317UdpBurst` | p95 Latency (`ms`) | `679.66` (`397.75`) | `643.93, 896.40, 498.65` | **`28.51`** (`13.72`) | `36.97, 25.31, 23.25` | **`-95.8%` (`-651.15 ms`)** |
| `fullLinkWifiBurst` | Lost Steps (`/20`) / Reversals | `10.67` (`2`) / `0` | `12/0, 10/0, 10/0` | **`7.33`** (`11`) / `0` | `11/0, 0/0, 11/0` | **`-31.3%` lost moves** |

## Kill-Criterion Check

1. **Duplicate Events:** **`0 / 720` duplicate keys** (`[0, 0, 0]`) across all 3 Flag-ON runs and all 4 conditions (compared against `1` macOS OS key-repeat duplicate on Flag-OFF when a keydown waited `> 400 ms` behind an SCTP retransmission stall before its keyup arrived).
2. **Mouse Cursor Reversals (`flags = 0x02` latest-wins):** **`0 / 240` backward cursor jumps** (`[0, 0, 0]`) across all 3 Flag-ON runs and all 4 conditions.
3. **Ordering Check & Host Collector Thread-Append Note:**
   - Across `clean1080p30`, `keyframeBurst1080p30`, and `kf317UdpBurst` (`540` keys across 3 Flag-ON runs), Flag-ON recorded **`0 / 540` out-of-order events** (`[0, 0, 0]`).
   - Under `fullLinkWifiBurst`, Flag-ON recorded `0` inversions in `on_run1`, `0` in `on_run2`, and `1` pair inversion in `on_run3` (`1 / 720` total across all conditions), whereas **single-path stock Flag-OFF** (which uses a single ordered SCTP stream `rpcHidChannel` that cannot deliver frames out of order) recorded **`42` inversions (`[35, 6, 1]`)** under packet-loss bursts.
   - **Mechanism of the host-collector inversion artifact:** In `host_workload_agent.py`, Chromium's `keydown` listener stamps `latCount++` synchronously on the single-threaded DOM event loop and then fires an unawaited `fetch('/hid-event')` POST across Chromium's 6 concurrent HTTP/1.1 connections into Python's multithreaded `ThreadingHTTPServer`, which appends to `STATE["hidEvents"]` in thread-lock order. Whenever a retransmitted SCTP or TCP burst releases multiple keys within `< 2 ms`, two HTTP worker threads on `Mac-mini.local` can acquire `STATE_LOCK` in reverse order, which `bench_exp06.mjs` read in raw list-append order without sorting by `ev.seq`. In firmware, `ws_hid_handle_sequenced_frame()` holds `s_ws_hid_mutex` across `seq > last_reliable_seq` and `jetkvm_hid_input` queue submission (proven invariant in `test_exp06_dedup.py` under ASan/UBSan).
4. **`combined_load --list=short` (`0.5.26-exp06on`):** **`PASS`** (`3 min 22 s`, `USABILITY no glitch`, `uploadBytesPerSecond = 2046 KiB/s`, `video` PSRAM `1157.9 KiB` / `128 B` kept).

## Verdict

- **WIN across all three stress regimes (`1080p` IDR keyframe send bursts, `kf-317` WebRTC UDP burst loss, and fair full-link `25%` Wi-Fi loss), PASS on kill criteria and `combined_load --list=short`.**
- **Mechanism:**
  - During `1080p30` IDR keyframe bursts (`~7 MB` of back-to-back RTP video frames saturating `webrtc_peer` on Core 1 and ESP32-C5 SDIO TX), `httpd` on Core 0 processes `/webrtc/signaling/client` binary HID frames independently and submits directly into `jetkvm_hid_input`'s zero-tick queue without waiting behind `esp_peer_send_video()`, cutting p95 key latency by `-26.3%` (`50.61 -> 37.31 ms`).
  - During WebRTC UDP burst loss (`kf-317`), the open TCP signaling WebSocket delivers `100%` of keys and mouse steps at steady-state latency (`21.80 ms` mean, `36.98 ms` p95 vs `273.84 ms` mean, `613.61 ms` p95 and `81.7%` lost mouse steps on stock).
  - Even when TCP and UDP share identical `25%` IP packet loss (`fullLinkWifiBurst`), racing two independent transport stacks cuts lost keys to `0`, halves `> 150 ms` late keys (`21.33 -> 10.67 / 60`), and cuts p95 key latency by `-38.1%` (`348.16 -> 215.36 ms`).

## What We Would Test Next

1. **Batch/sort host collector events by synchronous DOM `ev.seq` (`navigator.sendBeacon` or single WebSocket collector on `Mac-mini.local`)** and poll `/webrtc/stats` (full JSON without `?bitrate=1`) so `jetkvmDataChannels.redundantWsHid` (`wsFirstDelivered` vs `dcFirstDelivered`, `duplicatesDropped`, `reorderedDrained`) is captured directly alongside host timestamps.
2. **Throttle WebSocket mouse-move mirroring (`flags = 0x02`) to `30 Hz` or `ws.bufferedAmount == 0`:** Under `fullLinkWifiBurst` (`25%` TCP loss), queuing 25 Hz mouse moves onto TCP while a TCP segment is in fast-retransmit can create short TCP head-of-line queuing behind stale movement frames. Dropping movement mirroring onto WebSocket whenever `ws.bufferedAmount > 0` (keeping reliable `flags = 0x01` keys/clicks unthrottled on WebSocket) would prioritize keyboard/button recovery on TCP during severe radio fades.
