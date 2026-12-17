# HANDOFF — JetKVM Command Center 2.2 (macOS MenuBar + Multi-OS WebUI Parity)

- **Date:** 2026-12-16
- **macOS menu bar app:** `~/Applications/JetKVM Command Center.app` (`bash apps/jetkvm-command-center/build.sh --install`)
- **Multi-OS Tailscale WebUI daemon:** `python3 apps/jetkvm-command-center/serve.py` (or `bash apps/jetkvm-command-center/build.sh --serve --host 127.0.0.1 --port 7890`, `Dockerfile` + `compose.yaml` for Docker on `alexandria`, `com.corbet.jetkvm-command-center-web.plist` for Mac mini `launchd` behind `tailscale serve`)
- **Verification commands:**
  - Unified Preact + WebUI daemon + Swift + 31-snapshot gate: `bash apps/jetkvm-command-center/build.sh --check`
  - WebUI Daemon unit/integration self-test: `python3 apps/jetkvm-command-center/serve.py --self-test`
  - Cross-screen task budget gate (desktop + touch phone): `uv run ~/.agent-config/skills/webapp-testing/scripts/jobs.py apps/jetkvm-command-center/docs/jobs.yaml`
  - WCAG contrast, target size (`>= 44 px` phone), focus ring & layout probe: `uv run ~/.agent-config/skills/webapp-testing/scripts/ux_probe.py http://127.0.0.1:7890/?data=ideal`
  - Lighthouse mobile + desktop gate: `~/.agent-config/bin/lh http://127.0.0.1:7890/?data=ideal full`
- **Shared macOS & WebUI capabilities:**
  1. **Single Shared Presentation Layer (`ui/`):** Both macOS (`MenuBarExtra` `WKWebView` via `CommandCenter.htm`) and browsers across Windows, Linux, iPadOS, iOS, and Android run the exact same zero-build Preact 11.2.0 + `htm` 3.1.1 + `@preact/signals` 2.11.4 UI, tokens, hardware illustrations, 1:1 ST7789 `240×240` display mirror, and WAAPI FLIP motion (`ui/motion.js`).
  2. **Adaptive Cross-OS WebUI Shell:** Removes simulated macOS Finder chrome; adds a one-click **Expanded Multiviewer** <-> **Compact (`620 px` Menubar Twin)** toggle (`W`), live `deriveFleetBadge` status pill and tab title, installable standalone PWA manifest (`ui/manifest.webmanifest`), and full-bleed `100dvh` touch phone layout (`<= 767 px`) with `>= 44 px` targets and bottom-anchored sheets.
  3. **Tailscale Auto-Discovery & Single-Flight Polling (`LiveTailscaleCoordinator.swift` & `serve.py`):** Discovers `jetkvm*` / `*-kvm` peers from `tailscale status --json` or `/var/run/tailscale/tailscaled.sock`, pairs attached hosts, serializes HTTP/RPC/MCP traffic to 1 in-flight request per ESP32-P4 Mini, broadcasts live fleet updates over SSE (`/api/events`), and pauses `/api/screenshot` polling automatically whenever zero UI windows/tabs are open.
  4. **Zero-Leak Secret Storage & Shared Config:** Keeps `jk_...` Bearer tokens and `op://` references off the browser (using macOS Keychain on macOS, `op read` for 1Password references, or `0600` Server Vault on Linux/Docker) and syncs `~/.config/jetkvm-command-center/config.json` between the macOS menu bar app and `serve.py`.
  5. **Cross-Platform Action Parity:** Interactive WebRTC `Live KVM` window/popup, detached `?detached=1` console windows, live USB OS Services Browser Shell + `ssh://` launch + command copy, USB HID macros & clipboard typing, direct remote click-through, native HD `?region=` zoom crops, Jiggler, Layer-2 Wake-on-LAN, Virtual Media mount/eject, and `/api/status` health reporting.
