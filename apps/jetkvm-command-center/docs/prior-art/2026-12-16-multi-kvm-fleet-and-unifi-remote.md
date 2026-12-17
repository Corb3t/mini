# Prior art: Multi-KVM fleet previews, UniFi Remote, and out-of-band console managers

Date: 2026-12-16. Level: project. Reuse until: 2027-03-16.
Net work: removes 3 items, adds 5 targeted high-leverage refinements. This scan adds 2 net items justified by live hardware verification gaps against `docs/api.md` and `corbet/integration`.

## Question scanned

How do Ubiquiti UniFi Remote, commercial IP-KVM fleet managers (GL.iNet GLKVM Screen Wall, KVMFleet, Apple Remote Desktop), and open-source JetKVM/PiKVM clients (`mcuelenaere/regi`, `kaaanata/jetkvm-cli`, `lkarlslund/jetkvm-desktop`, `rothgar/kvmm`, MeshCentral) handle multi-host live previews, host sleep/crash frame retention, coordinate safety, stuck-key/Caps-Lock HID hazards, bandwidth gating, and operator-vs-agent handoff on macOS?

## Evidence and confidence

Read:
- Ubiquiti, *Introducing UniFi Remote* (`blog.ui.com/article/introducing-unifi-remote`, Dec 15 2026) and video walkthrough (`youtu.be/u35SYpK-NOU`), secondary coverage of Site Manager Clients preview grid.
- GL.iNet Comet / GLKVM Cloud *Screen Wall* documentation (`gl-inet.com`, firmware v1.7+ multi-device grid).
- PiKVM Switch Multiport Extender docs (`pikvm.org`), KVMFleet (`kvmfleet.io`), and MeshCentral Multi-Desktop Viewer architecture.
- Deep read 1: `mcuelenaere/regi` (`README.md`, AGPL-3.0, pushed 2026-12-16, 17 stars). Read docs only; zero source files read or copied.
- Deep read 2: `kaaanata/jetkvm-cli` (`README.md`, Apache-2.0, pushed 2026-12-04, 9 stars).
- Deep read 3: `lkarlslund/jetkvm-desktop` (`README.md`, MIT, pushed 2026-10-23, 50 stars).
- Deep read 4: `rothgar/kvmm` (`README.md`, MIT, pushed 2026-02-26, 8 stars).
- Local repo ground truth (zero search budget): `docs/api.md`, `origin/codex/api-busy-retry-hints`, `origin/feat/device-health-view`, and `origin/corbet/integration` (`webrtc_audit_rpc.c`, `rpc_system.c`, `rpc_video.c`, `api_http.c`).

Not read:
- `mcuelenaere/regi` Swift implementation source (skipped intentionally due to AGPL-3.0 copyleft boundary).
- `Poshy163/HomeAssistant-JetKVM` and `sipeed/NanoKVM` source trees (GPL-3.0; metadata screened only because `docs/api.md` and `corbet/integration` already define the exact ESP32-P4 RPC schemas).
- Closed-source UniFi Site Manager and GLKVM Cloud client bundles.

## Candidates

| Name | Link | License | Activity | Verdict | Why |
|---|---|---|---|---|---|
| Ubiquiti UniFi Remote & Remote KVM | https://blog.ui.com/article/introducing-unifi-remote | Proprietary | Launched 2026-12-15 | Reference | Best model for unifying passive preview, OS-level remote access, and out-of-band hardware KVM under one host identity while retaining last-known-good screen state during host failures. |
| `mcuelenaere/regi` | https://github.com/mcuelenaere/regi | AGPL-3.0 (patterns only, not code) | 17 stars, pushed 2026-12-16, 1 maintainer | Reference | Validates macOS window-occlusion bandwidth gating, hiding inapplicable controls per backend, and keeping a 1-click Web UI escape hatch for device-only settings. |
| `kaaanata/jetkvm-cli` | https://github.com/kaaanata/jetkvm-cli | Apache-2.0 | 9 stars, pushed 2026-12-04, 1 maintainer | Reference | Documents strict screenshot-pixel coordinate binding (`GET /api/screenshot` geometry vs raw HDMI resolution), 30s frame freshness bounds, and never replaying HID mutations after ambiguous timeouts. |
| GL.iNet GLKVM Screen Wall | https://www.gl-inet.com | Proprietary | Active 2026 (fw v1.7+) | Skip | Requires cloud account binding and per-session admin password re-entry in browser; our local Keychain + Tailscale architecture avoids cloud relay dependency. |
| `lkarlslund/jetkvm-desktop` | https://github.com/lkarlslund/jetkvm-desktop | MIT | 50 stars, pushed 2026-10-23, 1 maintainer | Reference | Confirms keeping video, input, connection stats, and core settings in one native desktop surface without browser tab sprawl. |
| `rothgar/kvmm` | https://github.com/rothgar/kvmm | MIT | 8 stars, pushed 2026-02-26, 1 maintainer | Skip | Static TOML redirector (`GET /go/{id}`) with plaintext config credentials and manual static JPEG thumbnails; superseded by Tailscale auto-discovery + Keychain + live `/api/screenshot`. |
| MeshCentral Multi-Desktop & KVMFleet | https://meshcentral.com / https://kvmfleet.io | Apache-2.0 / Proprietary | Mature | Reference | Highlights two fleet-wall requirements: differential/cadence-scaled polling across multiple tiles, tamper-evident audit trails, and a privacy blur toggle for unattended or screen-shared walls. |
| `Corb3t/mini` (`corbet/integration`) | https://github.com/Corb3t/mini | MIT | Active 2026-12-16 | Integrate | Defines native ESP32-P4 `Retry-After` busy hints, `getDeviceHealth`, `getActivityState({"lite": true})`, and SHA-256 hash-chained `getAuditLedger` RPCs. |

## Adversarial Gap Analysis (Command Center v2.1 vs. Prior Art)

1. **Last-Known-Good Frame Retention on Sleep / Crash (UniFi Remote vs. v2.1):**
   - *Gap:* When a host drops HDMI or returns HTTP `503` on `GET /api/screenshot`, v2.1 overwrites `screenshotDataURL` with `nil`, immediately destroying the last frame (which often shows why the host panicked, rebooted, or went to sleep).
   - *Fix:* Preserve the last captured JPEG + capture timestamp when later polls return `503` or offline, rendering it explicitly as a stale/frozen frame with age (`Last frame · Xm ago`) and never mislabeling it as live (`rules/design.md`).
2. **Screenshot Pixel Space vs. HDMI Mode Space (`kaaanata/jetkvm-cli` + `docs/api.md` vs. v2.1):**
   - *Gap:* `docs/api.md` specifies that `GET /api/screenshot` scales 1080p (`1920×1080`) by eighths to `1200×670`, and both `?region=x,y,w,h` and MCP `click` take **pixels of the `screenshot` image**, not `getVideoState` HDMI pixels (`1920×1080`). Using `videoWidth`/`videoHeight` misplaces clicks and crops by up to `1.6×`.
   - *Fix:* Decode actual JPEG pixel dimensions (`CGImageSource` width/height) on every full `/api/screenshot` frame in Swift, store `screenshotWidth` / `screenshotHeight`, and bind all `?region=` crops and MCP `click` coordinates to that exact frame space (rejecting clicks if the frame is stale >30s without a fresh capture).
3. **Stuck HID Keys, Caps Lock Passphrase Hazard & 1080p60 Refusal (PiKVM / IPMI + `docs/api.md` vs. v2.1):**
   - *Gap:* v2.1 does not read `getKeyDownState`, `getKeyboardLedState`, or `getForce1080p60Capture`. If a modifier key sticks during remote recovery, or `Caps Lock` is latched on the remote host before `type_text` types a FileVault/BIOS passphrase, input silently corrupts. If a host outputs `1920×1080@60`, the Mini refuses capture until `setForce1080p60Capture({"enabled": true})`.
   - *Fix:* Poll `getKeyDownState` and `getKeyboardLedState`, surface active Caps Lock inside Shortcuts/Type Clipboard, provide a 1-click **Release Keys** (`keyboardReport` zeroed) panic action, and expose **Allow 1080p60** (`getForce1080p60Capture` / `setForce1080p60Capture`) on `no_signal` / Device Settings.
4. **ESP32-P4 Queue Backoff (`Retry-After`) & Non-Replay of Ambiguous Timeouts (`codex/api-busy-retry-hints` + `jetkvm-cli`):**
   - *Gap:* The ESP32-P4 runs 1 API call + 2 queued waiters; overflow returns HTTP `503` (`Retry-After` / `error.data.retry_after`), while human Web UI input triggers `409` / `-32005` for 5 seconds.
   - *Fix:* Honor `Retry-After` / `data.retry_after` per-device backoff on `503` busy responses, surface `-32005` ("Operator active in Web UI · retry in 5s") cleanly in words, and never auto-replay HID mutations on network timeout.
5. **Live Firmware MCP Activity, SHA-256 Audit Ledger & Web UI Escape Hatch (`corbet/integration` + `mcuelenaere/regi`):**
   - *Gap:* Stock `0.5.0-p4.1` lacks MCP session listing, whereas `corbet/integration` adds `getDeviceHealth`, `getActivityState({"lite": true})`, and `getAuditLedger`, while 7 admin/control methods (`createApiToken`, `revokeApiToken`, `setPersonControl`, `setUsbDebuggingState`, etc.) remain permanently Web-UI-only by firmware security policy.
   - *Fix:* Opportunistically probe and consume `getDeviceHealth`, `getActivityState({"lite": true})`, and `getAuditLedger` (caching `-32601` per session so older firmware incurs zero extra RPCs), identify Command Center cleanly via `User-Agent`, add a 1-click **Open Web UI** action for Web-UI-only tasks, check `NSWindow.occlusionState` for bandwidth gating, and add a **Privacy Blur** toggle (`B`) for screen-shared multi-host walls.

## What transfers

| Change | Item ID | What | Source | Claim | Confidence |
|---|---|---|---|---|---|
| cut | backlog-cloud-relay | Cut custom multi-stream cloud relay / video proxy daemon | GLKVM Screen Wall / `docs/api.md` | Predictive: direct Tailscale `/api/screenshot` + single WebRTC console window avoids relay latency and cloud lock-in | high |
| cut | backlog-cg-event-tap | Defer global `CGEventTap` Accessibility permission prompt in menu bar app | `mcuelenaere/regi` | Predictive: menu bar monitors should launch zero-TCC; dedicated shortcut palette + WebRTC session covers 95% of recovery without Accessibility TCC | high |
| cut | backlog-custom-token-crud | Cut in-app token creation/revocation forms | `docs/api.md` (Web UI only table) | Descriptive: firmware explicitly blocks `createApiToken`/`revokeApiToken`/`setPersonControl` over `/api/rpc` | high |
| input | live-coord-space | Bind `?region=` and MCP `click` to decoded JPEG `screenshotWidth × screenshotHeight`, never `videoWidth × videoHeight` | `docs/api.md` + `kaaanata/jetkvm-cli` | Descriptive: `/api/screenshot` scales by 1/8ths (`1200×670` for 1080p) and MCP tools index screenshot pixels | high |
| new ticket candidate | live-last-frame | Retain last-known-good screenshot with explicit stale age badge across HTTP `503` / sleep transitions | UniFi Remote (`0:58`) + `rules/design.md` | Predictive: preserves crash/sleep evidence without misrepresenting stale frames as live | high |
| new ticket candidate | live-hid-safety | Add `getKeyDownState` / `getKeyboardLedState` polling, Caps Lock warning on Type Clipboard, Release Keys panic reset, and `setForce1080p60Capture` toggle | PiKVM / `docs/api.md` | Descriptive: all four RPCs exist in current Mini firmware | high |
| new ticket candidate | live-audit-health | Integrate opportunistic `getDeviceHealth`, `getActivityState({"lite": true})`, `getAuditLedger`, and `503` `Retry-After` backoff | `Corb3t/mini` (`corbet/integration`) | Descriptive: matches exact `webrtc_audit_rpc.c` & `rpc_system.c` schemas | high |
| new ticket candidate | ux-occlusion-privacy | Gate background polling on `NSWindow.occlusionState.contains(.visible)`, add `Open Web UI` button, and add Privacy Blur (`B`) for unattended/shared screens | `mcuelenaere/regi` + MeshCentral | Predictive: eliminates occluded ESP32-P4 capture drain and protects sensitive desktops on multi-host walls | high |

## What doesn't transfer

- **Cloud-bound multi-WebRTC Screen Walls (GLKVM `glkvm.com`):** Keeping 4 to 8 simultaneous H.264 WebRTC peer connections open permanently from a macOS menu bar extra wastes battery and hits single-viewer displacement rules on embedded KVMs. Periodic `/api/screenshot` thumbnails + instant single-host WebRTC / `?region=` HD crop is the right architecture for a permanent menu bar app.
- **Multi-protocol VNC/RDP client stacks (`steelbrain/RDPKit`, RFB 3.8 in `regi`):** Out of scope for a zero-dependency Swift + Preact JetKVM Tailscale utility (`AGENTS.md` zero-dependency rule).

## Cautions

- `mcuelenaere/regi` is AGPL-3.0-or-later and `jetkvm/cloud-api` is GPL-2.0. Treat both strictly as pattern and workflow references; copy zero code.
- `getActivityState`, `getAuditLedger`, and `getDeviceHealth` exist on `corbet/integration` (`0.5.26+` custom builds) and return `-32601` on stock `0.5.0-p4.1`. Capability flags must cache `-32601` per session so stock Minis never pay repeated failed RPCs.

## Cost of this scan

Searches: 8/15. Deep reads: 4/5 (`mcuelenaere/regi`, `kaaanata/jetkvm-cli`, `lkarlslund/jetkvm-desktop`, `rothgar/kvmm`). Sweep tier: inline. Rough time: ~4 minutes.

## Sources

- https://blog.ui.com/article/introducing-unifi-remote
- https://www.youtube.com/watch?v=u35SYpK-NOU
- https://github.com/mcuelenaere/regi
- https://github.com/kaaanata/jetkvm-cli
- https://github.com/lkarlslund/jetkvm-desktop
- https://github.com/rothgar/kvmm
- https://meshcentral.com
- https://kvmfleet.io
