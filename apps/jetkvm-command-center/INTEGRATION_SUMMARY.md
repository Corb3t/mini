# JetKVM Command Center — Integration Summary (v2.2)

## 1. Architectural Integration

We adopted the reference prototype's **native SwiftUI `MenuBarExtra(.window)` + locked-down local `WKWebView` (zero-build Preact 11.2.0 + `htm` 3.1.1 + `@preact/signals` 2.11.4)** surface while structuring the destination application (`apps/jetkvm-command-center/`) into two decoupled layers:

1. **Zero-Build Presentation Layer (`ui/`):**
   - Validated cleanly by `preact-htm/scripts/check.py ui` (`0` findings).
   - Packed at build time (`export_portable.py --native`) into `Contents/Resources/CommandCenter.htm` with a strict Content Security Policy (`default-src 'none'; script-src 'unsafe-inline' data:; style-src 'unsafe-inline'; img-src data:; connect-src 'none'`) for instant, non-persistent `file://` loading inside `WKWebView` with zero external subresource requests and zero runtime dependencies on `/Users/corbet/.codex/...`.
   - Prototype-only floating debug controls (`hud.js` / `.proto-hud`) and raw fixture names in shipped Live chrome are suppressed by default.

2. **Native Swift Host, Bridge & Service Boundary (`Swift/`):**
   - `Swift/Models.swift` - Pure Swift state types, `PureMenuBarRules.deriveBadge`, `JetKVMHostValidator` (strict Tailscale CGNAT `100.64.0.0/10` / `fd7a:115c:a1e0::/48` / `*.ts.net`, `inet_pton` IPv6, RFC hostname, `[user@]host[:port]` SSH URL, and `op://vault/item/field` validators), `_jetkvm._tcp` Bonjour TXT parser, and `PureLiveProjection.projectDevice`.
   - `Swift/Services.swift` - `JetKVMLiveTransportAdapter` enforcing live-mode arming, `X-JetKVM-Agent` self-identification, and Tailscale/HTTPS transport security across all `/api/rpc`, `/api/screenshot`, and `/api/mcp` requests, plus `PureSwiftSelfTests.run()`.
   - `Swift/KeychainAndDiscovery.swift` - Bounded non-blocking `SubprocessRunner`, `KeychainTokenStore`, and `TailscaleDiscovery` (`tailscale status --json` with explicit daemon error propagation).
   - `Swift/JetKVMDeviceSession.swift` - Non-reentrant FIFO `JetKVMDeviceSession` respecting ESP32-P4 queue depth, `503 Retry-After` backoff (`codex/api-busy-retry-hints`), 6-slot HID `keyboardReport`, dynamic `type_text` timeout, and `X-JetKVM-Agent` self-poll filtering.
   - `Swift/LiveTailscaleCoordinator.swift` - Origin- and port-pinned non-persistent `LiveWebRTCWindowManager`, collision-free manual endpoint slugs, TTL-bounded `op://` token cache, and `LiveFleetCoordinator` with per-device `mutationEpoch` guards and `NSWindow.occlusionState` bandwidth gating.
   - `Swift/WebBridge.swift` - Non-persistent `WKWebView` host with JSON-encoded JS bridge calls, unchanged-frame base64 elision, on-demand-only `NSPasteboard` reads, operation completion callbacks, `ServiceManagement` Launch at Login, and listener teardown.
   - `Swift/NativeWindowsAndApp.swift` - Menu-bar-only mode (`LSUIElement`), dual-controller `--window` desktop mode, detached native KVM session windows with `NSWindowDelegate` cleanup, 31-snapshot offline `--self-test` gate, and non-secret `--live-probe` (`--probe-out`).

---

## 2. Prior-Art & Adversarial Refinements Integrated (v2.2)

- **Last-Known-Good Frame Retention (Ubiquiti UniFi Remote + `rules/design.md`):** Preserves the last captured host JPEG across HTTP `503` / sleep transitions, badged honestly as `Last frame · Xm ago` instead of wiping crash/sleep context or mislabeling stale frames as live.
- **Exact Screenshot Pixel Coordinate Space (`kaaanata/jetkvm-cli` + `docs/api.md`):** Decodes actual JPEG dimensions via `ImageIO`, renders live screenshots with `object-fit: contain`, maps letterbox-aware coordinates for `?region=x,y,w,h` HD crops and MCP `click` (`count: 2` double-click), and blocks clicks on stale (`>30s`) frames.
- **HID Safety & 1080p60 Recovery (PiKVM + `docs/api.md`):** Polls `getKeyDownState` and `getKeyboardLedState`, warns when host `Caps Lock` is ON before typing passphrases, provides a 1-click `Release keys` panic reset (`keyboardReport`), diagnoses `1920×1080@60` (`out_of_range`) with 1-click `Allow 1080p60` (`setForce1080p60Capture`), and checks OS Services `>= 0.4.7` screenshot compatibility.
- **Privacy Blur Curtain (MeshCentral / KVMFleet):** `B` shortcut and titlebar eye toggle blur host screen thumbnails until hovered while keeping status lights and Mini LCD telemetry crisp.
- **Forward-Compatible `corbet/integration` Firmware Telemetry:** Opportunistically probes `getDeviceHealth`, `getActivityState({"lite": true})`, and `getAuditLedger` (caching `-32601` per firmware version so stock `0.5.0-p4.1` pays zero overhead), surfacing hardware uptime, active MCP agent/model names, and MicroSD SHA-256 hash-chain status automatically.

---

## 3. Live Tailscale Mode vs. Simulated Demo Mode

| Capability | Live Tailscale Mode (Default in App) | Demo Mode (`--demo` or Settings toggle) |
| --- | --- | --- |
| Device discovery & Tailscale health | **Live (`tailscale status --json`)** — pairs `*-kvm` peers with attached host computers, Direct UDP vs DERP relay, HTTP RTT, daemon error diagnostics | Simulated 4-device / 8-device / empty fixtures (`ui/data/*.js`) |
| API token storage | **Live macOS Keychain (`Security`)** or validated `op://vault/item/field` via `op read` | Not required |
| Host screen previews & zoom | **Live JPEG (`GET /api/screenshot` + `?region=x,y,w,h` HD crop)** — pauses when closed/occluded; retains stale last frame with age; never mixes simulated overlays | Animated vector OS feeds (`feeds.js`, `metrics.js`) |
| Physical JetKVM `240×240` display | **Live 1:1 ST7789 LVGL mirror (`POST /api/rpc`)** — real LAN IPv4, Wi-Fi SSID/RSSI or Ethernet MAC/IPv6, rotated `SW2`/`SW3` pillar, virtual `Home`/`Status`/`About`/`Menu`, remote backlight & rotation | Interactive 3-page simulated telemetry |
| KVM console, SSH, USB HID, OS Services, Jiggler & WOL | **Live host-confined WebRTC window, validated `ssh://` Terminal, `/api/mcp` (`press_key`, `type_text`, `click`, `terminal`), `keyboardReport` release keys, `wakeHost`, `setForce1080p60Capture`, `setJigglerState`, `sendWOLMagicPacket`, TF card Virtual Media** | Simulated actions & local audit log (`--self-test` touches zero network endpoints) |
