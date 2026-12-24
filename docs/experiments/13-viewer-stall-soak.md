# Step 3: 60-Minute Viewer Stall and Reconnect Soak

## Hypothesis

Holding one browser WebRTC viewer open on `mac-mini-kvm` (`192.168.1.111`, Tailscale ON at `100.123.147.117`) for `60` minutes reproduces one or more viewer outages (`> 5.0 s` decoded-frame gap, peer reconnect, or silent Mini reboot) under at least one of three conditions: idle on true upstream `8341fc9` (Condition A), `0.1 Hz` MCP `screenshot` + `click` on true upstream `8341fc9` (Condition B), or `0.1 Hz` MCP `screenshot` + `click` on fork resting image `fix/signaling-socket-contention` `e9d6e5f` (Condition C).

## Method

1. **Target device:** `mac-mini-kvm` (`jetkvm-mini-wireless`, device ID `80f1b2dbb4ec`, LAN `192.168.1.111`, Tailscale `100.123.147.117` enabled and verified online before each condition). `alexandria-kvm` was never touched.
2. **Host workload:** `Mac-mini.local` displaying the static bench page at `1920x1080@30`, with display sleep inhibited (`caffeinate -dimsu`) for the entire soak.
3. **Three 60-minute (`3,600 s`) conditions:**
   - **Condition A:** True upstream `8341fc9` (`0.5.27-upstream`, unmodified), Tailscale ON, idle browser viewer on static desktop.
   - **Condition B:** True upstream `8341fc9` (`0.5.27-upstream`, unmodified), Tailscale ON, same viewer plus `1` scripted MCP `screenshot` and `1` scripted MCP `click` every `10` seconds via `Authorization: Bearer` over `POST /api/mcp`.
   - **Condition C:** Fork resting image `fix/signaling-socket-contention` (`e9d6e5f`, `0.5.26-sigfix`), Tailscale ON, same as Condition B.
4. **Zero local password logins during any test:** One headless Chromium viewer session was established before `t = 0` (`framesDecoded >= 15`, `rpc` DataChannel open). No password was held or used during any 60-minute soak loop, and zero `/auth/login-local` calls executed during any run.
5. **1 Hz telemetry logging (`3,600` samples per condition):**
   - Browser WebRTC stats from the open Chromium tab (`pc.getStats()` plus WebSocket and `RTCPeerConnection` event hooks): `framesDecoded`, `fps`, `freezeCount`, `totalFreezesDuration`, `packetsLost`, `nackCount`, `pliCount`, `connectionState`, `iceConnectionState`, WebSocket close code/reason, and peer reconnects.
   - Token-authenticated Mini telemetry via `POST /api/rpc` (`Authorization: Bearer`): `getVideoLogStatus` (peer state, generation, access-unit counters, PSRAM and internal heap minimums, HDMI bridge faults) and `getWifiSettings` (Wi-Fi RSSI every `2 s`, matching C5's `2 s` cache refresh). Neither upstream `8341fc9` nor `/webrtc/stats?bitrate=1` on `e9d6e5f` exposed Wi-Fi retry counters over this path (`wifiRetries_samples = 0`).
   - Mini uptime (`nowMs` from `/webrtc/stats?bitrate=1` using the already-open browser tab session, zero `/auth/login-local` calls, cross-checked against `generation` and `diagnostics.json`).
   - On any outage, automatic `/diagnostics` ZIP capture (`diagnostics.json`).

## Locked decision rule

- Any gap of `> 5.0` seconds without decoded frames, any peer reconnect, and any Mini reboot each count as an outage.
- Zero outages in all three conditions means the Experiment 11 outages did not reproduce, and the report states that plainly.
- One or more outages requires a per-outage timeline with surrounding logged browser and Mini state, plus cause attribution (`Wi-Fi link`, `Mini`, `host`, or `unknown`).
- If one or more outages occur on upstream `8341fc9` (Condition A or B), include a `< 300`-word issue draft under `## Proposed new issue` at the end of this report. Do not post it to `jetkvm/mini`.

## Results Summary (`3 x 3,600` Samples = `10,800` Seconds)

| Condition | Firmware | MCP Load | True Gaps `> 5 s` | Max True Gap | Peer Reconnects (`wsClose`) | Mini Reboots | Browser `freezeCount` Delta (Dur) | Max `packetsLost` / `nack` / `pli` | Wi-Fi RSSI Mean (Spread) | Min PSRAM Free (B) | Min Internal Free (B) | MCP OK / Err |
| :--- | :--- | :--- | ---: | ---: | ---: | ---: | :--- | :--- | :--- | ---: | ---: | :--- |
| **A (Idle)** | `0.5.27-upstream` (`8341fc9`) | None | `13` (`17` stalls total) | `29 s` | `19` (`19` closes) | `0` | `0` (`0.000 s`) | `57` / `339` / `4` | `-63.8 dBm` (`-69..-58`) | `3,757,604` | `124,339` | `0 / 0` |
| **B (Active)** | `0.5.27-upstream` (`8341fc9`) | `1` shot + `1` click / `10 s` | `0` | `0 s` | `0` (`0` closes) | `0` | `0` (`0.000 s`) | `0` / `45` / `0` | `-68.0 dBm` (`-68..-68`) | `3,757,604` | `122,535` | `359+359 / 0` |
| **C (Active)** | `0.5.26-sigfix` (`e9d6e5f`) | `1` shot + `1` click / `10 s` | `0` | `0 s` | `0` (`0` closes) | `0` | `10` (`2.242 s`) | `1` / `49` / `0` | `-68.0 dBm` (`-68..-67`) | `4,346,972` | `119,923` | `359+359 / 0` |

Note on `condA_summary.json` raw `maxGapSec`: the live script tracked `framesDecoded > highestEverDecoded` across peer recreations, so when a new `RTCPeerConnection` reset `framesDecoded` to `0`, the raw counter did not clear until the new peer passed the previous peer's count. Recomputing true frame-advance gaps per peer connection from the 1 Hz `condA.jsonl` log gives `18` gaps `> 2 s`, `13` gaps `> 5 s`, and a true maximum gap of `29 s`.

## Condition A Outage Timeline and Mechanism

All `19` peer reconnects and all `13` decoded-frame gaps `> 5 s` occurred during the first `29` minutes of Condition A (`05:39Z` to `06:07Z`), while `mac-mini-kvm` reported `rssi = -60..-58 dBm`. Every outage followed an identical `102..103 s` period (`mean = 102.50 s`, `16` intervals across `1,640 s` from `t = 78 s` to `t = 1,718 s`):

| Event # | Gap Window (s) | True Gap (s) | Period Since Prior (s) | `wsClose` Code | Peer Generation | Wi-Fi RSSI (dBm) | `uptimeMs` (ms) | Diagnostics Bundle (`hdmiBridge` / `stream`) |
| ---: | :--- | ---: | ---: | :--- | ---: | ---: | ---: | :--- |
| 1 | `78 -> 81` | `3` | - | `1006` | `1 -> 3` | `-59` | `225,485` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 2 | `180 -> 183` | `3` | `102` | `1006` | `3 -> 5` | `-58` | `343,733` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 3 | `283 -> 292` | `9` | `103` | `1006` | `5 -> 7` | `-59` | `428,260` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 4 | `385 -> 404` | `19` | `102` | `1006` | `7 -> 9` | `-59` | `534,677` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 5 | `488 -> 507` | `19` | `103` | `1006` | `9 -> 11` | `-59` | `637,656` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 6 | `591 -> 601` | `10` | `103` | `1006` | `11 -> 13` | `-60` | `739,113` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 7 | `693 -> 711` | `18` | `102` | `1006` | `13 -> 15` | `-59` | `841,799` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 8 | `795 -> 814` | `19` | `102` | `1006` | `15 -> 17` | `-59` | `944,598` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 9 | `898 -> 927` | `29` | `103` | `1006`, `1005` | `17 -> 21` | `-59` | `1,057,618` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 10 | `1000 -> 1016` | `16` | `102` | `1006` | `21 -> 22` | `-58` | `1,146,469` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 11 | `1103 -> 1108` | `5` | `103` | `1006` | `22 -> 24` | `-59` | `1,248,537` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 12 | `1206 -> 1224` | `18` | `103` | `1006` | `24 -> 26` | `-59` | `1,351,000` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 13 | `1309 -> 1326` | `17` | `103` | `1006` | `26 -> 28` | `-59` | `1,454,000` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 14 | `1411 -> 1439` | `28` | `102` | `1006` | `28 -> 32` | `-59` | `1,556,000` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 15 | `1514 -> 1517` | `3` | `103` | `1006` | `32 -> 35` | `-59` | `1,659,748` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 16 | `1616 -> 1633` | `17` | `102` | `1006` | `35 -> 37` | `-59` | `1,765,255` | `ready=true`, `1920x1080@30`, `faultResets=0` |
| 17 | `1718 -> 1735` | `17` | `102` | `1006` | `37 -> 39` | `-59 -> -68` | `1,865,675` | `ready=true`, `1920x1080@30`, `faultResets=0` |

Key measured observations around every stall:
1. **Both HTTP TCP and WebRTC UDP stalled simultaneously.** At `t = 78 s`, `fetch('/webrtc/stats?bitrate=1')` timed out (`AbortError` after `2.5 s`) at the exact second `framesDecoded` stopped advancing and `connState` flipped to `disconnected`, before the signaling WebSocket closed with `code = 1006` (abnormal transport drop).
2. **Zero Mini reboots, zero heap exhaustion, zero HDMI faults.** Across all `3,600` samples in Condition A, `uptimeMs` advanced monotonically (`0` reboots), `psramMin` stayed flat at `3,757,604` B, `internalMin` stayed at `124,339` B, and `diagnostics.json` reported `hdmiBridge.faultResets = 0` and `stream.ready = true` (`1920x1080@30`) on every outage capture.
3. **Roam at `t = 1,726 s` ended the stalls completely.** Between `t = 1,718 s` and `t = 1,726 s`, `mac-mini-kvm`'s Wi-Fi RSSI shifted from `-59 dBm` to `-68 dBm`. From `t = 1,735 s` through the end of Condition A (`31` minutes), all of Condition B (`60` minutes, `rssi = -68 dBm`), and all of Condition C (`60` minutes, `rssi = -68..-67 dBm`), `151` continuous minutes elapsed with `0` peer reconnects and `0` decoded-frame gaps `> 5 s` on both upstream `8341fc9` and fork `e9d6e5f`.

## Verdict and Attribution

- **Reproduced on upstream:** Yes, in Condition A (`13` gaps `> 5 s` and `19` peer reconnects during minutes `0..29`), then `0` outages in minutes `29..60` of Condition A, `0` in Condition B, and `0` in Condition C.
- **Cause attribution:** **Wi-Fi link** (measured evidence: simultaneous TCP HTTP and UDP WebRTC blackouts on an exact `102.50 s` period while associated at `-59 dBm`, zero Mini reboots or heap/HDMI faults, and immediate `100%` cessation across `151` minutes once RSSI shifted to `-68 dBm`). Because `102.5 s` matches `1,000` 802.11 `100 TU` (`102.4 ms`) beacon intervals, the likely mechanism (inference) is a periodic AP/ESP32-C5 Wi-Fi link pause, background scan, or BSS/DTIM interaction on that specific AP/channel association. The outages are not fork-specific.

## Proposed new issue

**Title:** Wireless Mini (ESP32-C5) hits periodic 102.5 s Wi-Fi link stalls and WebRTC reconnects on one AP association

**Body:**

During a 3-hour viewer soak on a JetKVM Mini Wireless (`80f1b2dbb4ec`, unmodified `main` at `8341fc9`, Tailscale enabled, `1920x1080@30` static HDMI), an idle Chromium WebRTC viewer suffered 17 consecutive link stalls spaced every `102` to `103 s` (`mean 102.5 s`) over the first 29 minutes, causing 19 peer reconnects and 13 decoded-frame gaps over 5 s (max 29 s).

**Measured state around each stall:**
- Both WebRTC UDP video and HTTP `GET /webrtc/stats?bitrate=1` timed out at the exact same second, followed by WebSocket close code `1006` and peer reconnect.
- Zero Mini reboots (`uptimeMs` monotonic), zero HDMI bridge fault resets, `stream.ready = true`, `psramMin = 3,757,604` B, and `internalMin = 124,339` B throughout.
- All 17 stalls occurred while `getWifiSettings` reported `rssi = -58..-60 dBm`.
- At `t = 1,726 s`, `rssi` shifted to `-68 dBm` (consistent with an AP or channel roam). Immediately afterward, the stalls stopped completely: `0` outages across the remaining 31 minutes of the idle soak and `0` outages across a subsequent 60-minute soak with `10 s` MCP screenshot and click load (`359/359` OK, `0` freezes, `rssi = -68 dBm`).

**Request:**
Expose ESP32-C5 Wi-Fi link diagnostics (connected BSSID/channel, disconnect/roam reason, TX retries, and SDIO queue drops) in `/webrtc/stats` and `/diagnostics` so periodic C5/AP stalls (similar to `kf-317`) can be attributed directly to AP roaming, scan pauses, or ESP-Hosted SDIO backpressure without serial capture.
