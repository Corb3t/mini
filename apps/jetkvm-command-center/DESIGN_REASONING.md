# JetKVM Command Center — Design Reasoning

## 1. Product Interpretation

Managing four to ten heterogeneous machines (macOS, Unraid, Windows, Proxmox, Linux/BSD) over Tailscale, SSH, JetKVM hardware, and MCP agents creates a specific operational problem: context-switching tax. Opening separate browser tabs for each JetKVM web UI, checking `tailscale status` in a terminal, and guessing whether an AI agent currently holds USB HID control breaks flow.

A permanent macOS menu bar utility must answer four questions within two seconds of clicking its menu bar icon:
1. **Is the fleet calm, or is something broken?**
2. **What is happening on each computer's screen AND on its physical JetKVM display right now?**
3. **Is an AI agent currently driving any machine, and do I need to approve or take over?**
4. **How do I jump straight into KVM, SSH, hardware key injection, or virtual media with one click?**

---

## 2. Structural Exploration (3 Distinct Concepts Evaluated)

Before writing UI code, we evaluated three structurally different menu bar architectures:

| Criterion | Concept A: Master-Detail Sidebar | Concept B: 2×2 Bento Tile Wall | Concept C: Dual-Optic Rack Strip (Selected) |
|---|---|---|---|
| **Time to understand network state** | Slow (requires clicking each host to see its screen) | Medium (all screens visible, but cramped) | **Fastest** (top operational finding banner + all screens & LCDs visible simultaneously) |
| **Host + OS recognition** | Good (sidebar icons) | Fair (badges compete with small thumbnails) | **Immediate** (24×24 hardware cutout + OS badge + authentic live desktop) |
| **Simultaneous Host + JetKVM LCD visibility** | Good for 1 host only | Poor (at ~480 pt popover width, 2-col 16:9 tiles shrink to ~200×112 pt, leaving no room for side-by-side LCDs) | **Excellent** (each row pairs a ~290×162 pt 16:9 host screen beside a true-aspect 240×240 Mini or 240×280 Standard physical display) |
| **Action efficiency** | Medium (select host, then click action) | Poor (hover overlays or tiny icon clusters) | **1-click** (`KVM`, `SSH`, and folded `Actions` menu per row, plus `⌘⇧.` global MCP kill-switch) |
| **Scalability (8–12+ devices)** | Good (scrolling list) | Poor (grid becomes postage stamps) | **Strong** (`Standard` vs `Compact Rack` toggle + instant search + `All`/`Attention`/`MCP Active` filter) |
| **Native macOS fit & finish** | High | Low (feels like a web dashboard) | **High** (single popover surface, hairline dividers, system materials, anchored inspectors) |

### Why Concept C Won
The **Dual-Optic Rack Strip** borrows from broadcast multiviewers and Apple's native utility restraint:
- **Minimal hardware chrome, maximum screen area:** Each machine's identity header is a single 24 pt strip (hardware cutout thumbnail, status dot, clickable machine name for copyable Tailscale/LAN/MAC details, OS tag, optional MCP pill, latency readout, and 2 primary actions + folded Actions menu). Over 78% of each row is dedicated to the live host screen and physical JetKVM IPS display.
- **Faithful hardware differentiation without mode switching:** JetKVM Mini units render in a bead-blasted silver anodized square aluminum bezel (`240×240` IPS with physical side page-button tick), while Standard JetKVM / PoE units render in a chamfered dark gunmetal CNC zinc vertical bezel (`240×280` touch IPS). Clicking any JetKVM display cycles its real hardware status pages (`Network/IP` → `Video Stream FPS/Bitrate` → `SoC Temp/Firmware/RTT`).
- **Zero container soup & zero list shifting:** All secondary tools (Machine Details with per-field Copy, Hardware Key Macros & Clipboard Typing, Virtual Media ISO Shelf, Tailnet Quick Paths, and Device Discovery) open in anchored `.popover` surfaces so inspecting one host never pushes sibling rows around.

---

## 3. Beyond-Requirements Capabilities (Exercising Restraint)

Only four high-leverage daily capabilities were added beyond the core prompt:
1. **Type Clipboard via USB HID:** Essential for unlocking FileVault, BitLocker, LUKS, or BIOS passwords before any OS or clipboard agent is running. Includes masking toggle and simulated keystroke progress.
2. **Virtual Media Quick-Shelf:** Mount/eject ISOs stored on each JetKVM's TF Card or microSD (`ubuntu-24.04.2`, `proxmox-ve_8.3`, `virtio-win`, `macos-recovery`) directly from the menu bar without opening the web UI.
3. **One-Click HDMI EDID Wake Recovery:** When a Windows or Mac host drops HDMI signal (TC358743 unlocked), clicking `Send USB Wake HID` runs an optimistic slow-command handshake (`No Signal` → `EDID Sync…` → `1080p60 Locked`) and restores the live feed.
4. **Global MCP HID Kill-Switch (`⌘⇧.`) & Person/Agent Audit Split:** Immediately freezes all AI agent USB HID input across the fleet while keeping screen-read visibility, paired with an activity log filterable by `All`, `Operator`, and `AI Agents`.

---

## 4. What Works vs. What Is Simulated vs. Production Integration

### Fully Working in This Prototype
- Native macOS SwiftUI `MenuBarExtra(.window)` + `--window` interactive review mode + native `Settings` scene (`⌘,`) + standalone interactive `Live KVM Session` windows.
- Live animated host screens (macOS M4 Xcode build + ANE activity, Unraid parity sync + 8 drive bay temps + Docker containers, Windows 11 CAD/CUDA viewport, Proxmox VE TTY1 + VM stats, plus 4 additional hosts in the 8-host scale scenario).
- Interactive physical JetKVM Mini (`240×240`) and Standard JetKVM (`240×280`) displays with click-to-cycle 3-page telemetry.
- Interactive workflows: scenario switcher (`Normal`, `Incident & MCP Approval`, `Growing Network (8 Hosts)`, `Tailnet Disconnected`, `First-Run Empty`), Standard/Compact density switch, search/filtering, HDMI wake recovery, MCP approve/deny/pause/resume, global HID kill-switch, hardware key macros, Type Clipboard via USB HID, virtual media mount/eject, Tailscale/LAN/MAC copy buttons, and Bonjour/Tailnet device discovery pairing.
- Full Light & Dark mode, Reduce Motion / Reduce Transparency support, Swift Charts latency view with pointer hover + keyboard/VoiceOver Inspect slider, and 26 automated `--self-test` assertions.

### Simulated (No Real Infrastructure Touched)
- Tailscale peer status, MagicDNS, WireGuard RTT, and DERP failover ladders (driven by deterministic JSON fixtures + subtle local simulation timer).
- Host video feeds and JetKVM telemetry (rendered deterministically in SwiftUI over Draw Things generated wallpapers/cutouts).
- SSH Terminal launch & JetKVM Web Settings launch (copies the exact `ssh user@host.ts.net` or settings URL to clipboard and shows a toast instead of spawning real SSH sessions or opening real device URLs).
- MCP agent sessions, tool calls, and permission gates.

### Required for Production Integration
1. **Discovery & Transport:** Poll `tailscale status --json` (or local Tailscale LocalAPI socket) plus `NWBrowser` for `_jetkvm._tcp` Bonjour TXT records (`device_id`, `firmware`, `setup_state`).
2. **Live Video & Display Mirror:** Subscribe to each JetKVM's WebRTC H.264 stream (decoded via `VideoToolbox` into `CVPixelBuffer` / Metal layer) and poll/stream JetKVM RPC status (`getVideoState`, `getUSBState`, `getNetworkState`) to drive the physical LCD mirror.
3. **USB HID & Virtual Media:** Wire `sendHardwareKey`, `typeClipboardAsHID`, and `toggleVirtualMedia` to JetKVM's JSON-RPC over WebRTC data channel / HTTPS API with 1Password-backed device auth tokens.
4. **MCP Broker / Guard:** Expose a local policy proxy (or subscribe to JetKVM's MCP audit hook) so `Pause MCP`, `Approve Once`, and `⌘⇧.` enforce real HID mutex locks between human operators and AI agents.
5. **SSH & Settings:** Replace the simulated clipboard copy with `NSWorkspace.shared.open` (`ssh://` or AppleScript/Terminal profile launch) and `https://<magicdns>/settings`.
