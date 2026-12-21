# Step 3: 60-Minute Viewer Stall and Reconnect Soak

## Hypothesis

Holding one browser WebRTC viewer open on `mac-mini-kvm` (`192.168.1.111`, Tailscale ON at `100.123.147.117`) for `60` minutes reproduces one or more viewer outages (`> 5.0 s` decoded-frame gap, peer reconnect, or silent Mini reboot) under at least one of three conditions: idle on true upstream `8341fc9` (Condition A), `0.1 Hz` MCP `screenshot` + `click` on true upstream `8341fc9` (Condition B), or `0.1 Hz` MCP `screenshot` + `click` on fork resting image `fix/signaling-socket-contention` `e9d6e5f` (Condition C).

## Method

1. **Target device:** `mac-mini-kvm` (`jetkvm-mini-wireless`, device ID `80f1b2dbb4ec`, LAN `192.168.1.111`, Tailscale `100.123.147.117` enabled and verified online before each condition). `alexandria-kvm` is never touched.
2. **Host workload:** `Mac-mini.local` displaying the static bench page at `1920x1080@30`, with display sleep inhibited (`caffeinate -dimsu`) for the entire soak.
3. **Three 60-minute (`3,600 s`) conditions:**
   - **Condition A:** True upstream `8341fc9` (`0.5.27-upstream`, unmodified), Tailscale ON, idle browser viewer on static desktop.
   - **Condition B:** True upstream `8341fc9` (`0.5.27-upstream`, unmodified), Tailscale ON, same viewer plus `1` scripted MCP `screenshot` and `1` scripted MCP `click` every `10` seconds via `Authorization: Bearer` over `POST /api/mcp`.
   - **Condition C:** Fork resting image `fix/signaling-socket-contention` (`e9d6e5f`, `0.5.26-sigfix`), Tailscale ON, same as Condition B.
4. **Zero local password logins during any test:** One headless Chromium viewer session is established before `t = 0` (`framesDecoded >= 15`, `rpc` DataChannel open). No password is passed to the soak loop, and zero `/auth/login-local` calls execute during any 60-minute run.
5. **1 Hz telemetry logging (`3,600` samples per condition):**
   - Browser WebRTC stats from the open Chromium tab (`pc.getStats()` + WebSocket/RTCPeerConnection event hooks): `framesDecoded`, `deltaDecoded`, `gapSeconds`, `freezeCount`, `totalFreezesDuration`, `packetsLost`, `nackCount`, `pliCount`, `connectionState`, `iceConnectionState`, `reconnectCount`, and WebSocket close code/reason.
   - Token-authenticated Mini telemetry via `POST /api/rpc` (`Authorization: Bearer`): `getVideoLogStatus` (peer state, generation, access-unit counters, PSRAM free/minimum/largest, internal heap free/minimum/largest, HDMI bridge setups/faults) and `getWifiSettings` (on `8341fc9`) / `getDeviceHealth` (on `e9d6e5f`) for Wi-Fi RSSI (plus C5 link/retry counters where exposed by firmware).
   - Mini uptime (`nowMs` from `/webrtc/stats?bitrate=1` via the already-open browser tab session, zero `/auth/login-local` calls, cross-checked against `getDeviceHealth.uptimeSeconds` on Condition C and monotonic `generation`/`access_units_sent`).
   - On any outage, immediately capture the Mini `/diagnostics` ZIP (`diagnostics.json`) via the open browser tab session.

## Locked decision rule

- Any gap of `> 5.0` seconds without decoded frames, any peer reconnect, and any Mini reboot each count as an outage.
- Zero outages in all three conditions means the Experiment 11 outages did not reproduce, and the report states that plainly.
- One or more outages requires a per-outage timeline with surrounding logged browser and Mini state, plus cause attribution (`Wi-Fi link`, `Mini`, `host`, or `unknown`).
- If one or more outages occur on upstream `8341fc9` (Condition A or B), include a `< 300`-word issue draft under `## Proposed new issue` at the end of this report. Do not post it to `jetkvm/mini`.

## Results

*(Pending Corbet's approval to flash true upstream `8341fc9` for Conditions A and B, followed by `e9d6e5f` for Condition C.)*
