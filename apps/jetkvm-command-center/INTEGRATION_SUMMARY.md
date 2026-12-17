# JetKVM Command Center — Integration Summary

## 1. Architectural Integration

We adopted the reference prototype's **native SwiftUI `MenuBarExtra(.window)` + locked-down local `WKWebView` (zero-build Preact 11.2.0 + `htm` 3.1.1 + `@preact/signals` 2.11.4)** surface while structuring the destination application (`apps/jetkvm-command-center/`) into two decoupled layers:

1. **Zero-Build Presentation Layer (`ui/`):**
   - Validated cleanly by `preact-htm/scripts/check.py ui` (`0` findings).
   - Packed at build time (`export_portable.py --native`) into `Contents/Resources/CommandCenter.htm` for instant, non-persistent `file://` loading inside `WKWebView` with zero external requests and zero runtime dependencies on `/Users/corbet/.codex/...`.
   - Prototype-only floating debug controls (`hud.js` / `.proto-hud`) were removed from the shipped application interface per integration guidelines.

2. **Native Swift Host, Bridge & Service Boundary (`Swift/`):**
   - `Swift/Models.swift` — Pure Swift state types, `PureMenuBarRules.deriveBadge` dynamic menu bar icon/badge derivation (`2 MCP`, `3 issues`, or online count), JSON-RPC 2.0 request types, and `_jetkvm._tcp` Bonjour TXT parser (`id`, `setup`, `version` matching `components/jetkvm_mdns/jetkvm_mdns_core.c`).
   - `Swift/Services.swift` — `JetKVMDeviceTransport` protocol + `JetKVMLiveTransportAdapter` implementing the repository's `docs/api.md` contracts (`POST /api/rpc` with Bearer auth, `GET /api/screenshot?region=x,y,w,h`, and TLS/Tailscale cleartext guard), **explicitly disarmed by default in Demo Mode** so no real devices, Tailscale peers, SSH hosts, or MCP endpoints are contacted unless live mode is explicitly armed.
   - `Swift/WebBridge.swift` — Non-persistent `WKWebView` host enforcing strict single-file navigation policy, native `NSPasteboard` read/write bridge (`jetkvmHost`), menu bar state synchronization, and detached native macOS KVM console window spawning.
   - `Swift/NativeWindowsAndApp.swift` — Supports both menu-bar-only mode (`LSUIElement`) and `--window` desktop review mode, detached native KVM session windows, and the 26-snapshot automated native + WebKit verification gate (`--self-test`).

---

## 2. What Was Reused, Adapted, and Preserved

### Reused Self-Contained from `jetkvm-caption-2026-12-16`
- **2×2 Paired-Screen Device Grid (`ui/variants/a.js`, `ui/style.css`, `ui/native.css`):** Exact `620×478` native geometry where all 4 pairs fit without scrolling (`178.4×100.3 pt` 16:9 host screen beside `100.3×100.3 pt` physical JetKVM display, `20 pt` single-line caption below with `19 pt` hardware illustration, OS label, status dot, and MCP indicator).
- **Quick Switch (`ui/variants/b.js`):** Searchable keyboard-first list (`⌘F`) above a live paired preview stage.
- **Visual Assets & Licenses (`ui/assets/`, `ui/vendor/preact/`, `THIRD_PARTY_NOTICES.md`):** Vector hardware enclosures (`mini.svg`, `nas.svg`, `tower.svg`, `rack.svg`), OS vector frames (`mac.svg`, `unraid.svg`, `pc.svg`, `server.svg`, `linux.svg`), Draw Things FLUX.2 [klein] 4B wallpapers (`coral.webp`, `blue.webp`, `summit.webp` + `docs/lora-battle/` records), animated SVG feeds (`feeds.js`, `metrics.js`), physical JetKVM Mini & Standard vector displays (`displays.js`), and MIT/Apache-2.0 vendored Preact/htm/Signals notices.
- **WAAPI FLIP Motion Engine (`ui/motion.js`):** Spring `.bezel` and `.row-highlight` selection glides, cross-container `transfer()` screen flights across Grid ↔ Quick Switch ↔ Console, tile-origin `previewMotion` modal zoom-in/out, 2× focal `zoomMotion`, diagonal `.capture` refresh sweep, `stampMotion`, `numberMotion`, and `prefers-reduced-motion` / `prefers-reduced-transparency` support.

### Preserved & Integrated from Destination Capabilities
- **Type Clipboard via USB HID (`Shortcuts` dialog):** Text/passphrase input with `Mask` toggle, native macOS clipboard read via Swift bridge, and keystroke progress bar for pre-boot / FileVault / BIOS entry.
- **Virtual Media Quick-Shelf (`JetKVM settings` dialog):** Mount and eject TF Card / microSD ISOs and rescue images (`macos-recovery-27.img`, `unraid-7.0.1-usb-rescue.img`, `virtio-win-0.1.266.iso`, `proxmox-ve_8.3-1.iso`) with `ISO` target indicator.
- **One-Click USB HID Wake Recovery (`No HDMI` hosts):** Selecting a `No HDMI` device (`Builder`) upgrades the primary action to `Wake USB` (`wakeHost`), animating `Negotiating HDMI EDID…` and restoring live capture.
- **Interactive 3-Page Physical JetKVM LCD (`displays.js`):** Clicking the physical JetKVM screen in Console or Expanded Preview cycles `Page 1 (IP, MAC, USB/HDMI)` → `Page 2 (Resolution, FPS & Bitrate)` → `Page 3 (Tailscale IP, SoC Temp & Firmware)`.
- **MCP Governance Enhancements (`MCP activity` page):** Added Global `Pause all MCP` kill-switch (`⌘⇧.`), pending elevated HID request approval (`Approve once` / `Deny`), and an **Activity Log** filterable by `All`, `Operator`, and `AI Agents`.
- **Tailscale RTT Bars & Transport Failover Ladders (`Tailscale` & `Device details` dialogs):** Visual WireGuard RTT bars (amber threshold on DERP relay / high latency) and multi-tier failover ladders (`Tailscale Direct UDP` / `LAN Bonjour _jetkvm._tcp` / `Tailscale DERP`).
- **Bonjour `_jetkvm._tcp` Onboarding & Detached macOS KVM Windows:** Quick-pair discovered Bonjour units in `Add a demo KVM` and pop out any host console into its own native macOS `NSWindow`.

---

## 3. Live Tailscale Mode vs. Simulated Demo Mode

| Capability | Live Tailscale Mode (Default in App) | Demo Mode (`Online`, `Issues`, `Empty`) |
| --- | --- | --- |
| Device discovery & Tailscale health | **Live (`tailscale status --json`)** — pairs `*-kvm` peers with attached host computers, Direct UDP vs DERP relay, HTTP RTT | Simulated 4-device / 8-device / empty fixtures (`ui/data/*.js`) |
| API token storage | **Live macOS Keychain (`Security`)** or in-memory `op read` (`op://`) | Not required |
| Host screen previews & zoom | **Live JPEG (`GET /api/screenshot` + `?region=x,y,w,h` HD crop)** — pauses when closed; never mixes simulated overlays | Animated vector OS feeds (`feeds.js`, `metrics.js`) |
| Physical JetKVM `240×240` display | **Live 1:1 ST7789 LVGL mirror (`POST /api/rpc`)** — real LAN IPv4, Wi-Fi SSID/RSSI or Ethernet MAC/IPv6, rotated `SW2`/`SW3` pillar, virtual `Home`/`Status`/`About`/`Menu`, remote backlight & rotation | Interactive 3-page simulated telemetry |
| KVM console, SSH, USB HID, OS Services, Jiggler & WOL | **Live native WebRTC window, `ssh://` Terminal, `/api/mcp` (`press_key`, `type_text`, `click`, `terminal`), `wakeHost`, `setJigglerState`, `sendWOLMagicPacket`, TF card Virtual Media** | Simulated actions & local audit log (`--self-test` touches zero network endpoints) |
