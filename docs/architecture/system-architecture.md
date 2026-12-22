# System Architecture

This document explains how each layer of the JetKVM ecosystem is built, how components isolate responsibilities, and how the shared Command Center presentation layer runs identically across the macOS menu bar app and the cross-OS WebUI daemon.

## 1. End-to-End Layered Architecture

```mermaid
flowchart TB
    subgraph L1["Layer 1: Presentation (Shared Zero-Build UI)"]
        UI["apps/jetkvm-command-center/ui/\nPreact 11.2 + htm 3.1 + Signals 2.11"]
        Views["Views: Snapshot Grid (a.js)\nQuick Switch (b.js)\nKVM Console & Sheets (panels.js)\n12-Domain Settings (device_settings.js)\nMini LCD Mirror (displays.js)"]
        Bridge["Transport Abstraction (bridge.js)\n3 Modes: Native WKWebView | Web SSE | Demo"]
        UI --> Views --> Bridge
    end

    subgraph L2["Layer 2: Command Center Hosts (Dual Runtime)"]
        subgraph MacHost["macOS Native App (Swift/)"]
            MB["MenuBarExtra + Native Windows\n(NativeWindowsAndApp.swift)"]
            WB["WebBridge (WKWebView)\nCSP: connect-src none"]
            Coord["LiveFleetCoordinator\n(mutationEpoch + occlusionState)"]
            SwiftSess["JetKVMDeviceSession Actor\n(FIFO Turn Serialization)"]
            WebRTCWin["LiveWebRTCWindowManager\n(Host/Port Confined)"]
            MB --> WB --> Coord --> SwiftSess
            Coord --> WebRTCWin
        end

        subgraph WebHost["Cross-OS WebUI Daemon (serve.py :7890)"]
            HTTPD["ThreadingHTTPServer\nStatic ui/ + Meta Token Injection"]
            SSE["SSE /api/events\n+ POST /api/action (Idempotent)"]
            PyHub["LiveFleetHub\n(4.5s Poll Loop + Viewer Liveness)"]
            PySess["JetKVMDeviceSession\n(Per-Mini threading.Lock)"]
            HTTPD --> SSE --> PyHub --> PySess
        end
    end

    subgraph L3["Layer 3: Telemetry & Dashboard Companion"]
        DeskHub["desk_hub.py (:8787)\n9 Homelab/Mac Probes + 2s Mach Loop\n36-Face Desk Vision Studio"]
    end

    subgraph L4["Layer 4: JetKVM Mini (ESP32-P4 Firmware)"]
        MiniHTTP["esp_http_server (Core 0)\nTailscale-Only Socket Gate"]
        ApiQueue["jk_api Worker (1 Active + 3 Queued)\n/api/rpc, /api/screenshot, /api/mcp"]
        OOB["Out-of-Band Handlers\n/api/display/card | /api/audit.jsonl"]
        WebRTC["esp_peer WebRTC (Core 1)\nH.264 + rpc/hidrpc/guest DataChannels"]
        DevUI["Embedded WebUI (frontend/jetkvm-ui)\nReact 19 + Vite XIP Pack"]
        Subsys["Hardware Subsystems\nTC358743 CSI -> H.264/JPEG\nTinyUSB HID + Virtual Media\nST7789 240x240 LVGL (22 Views)\nMicroSD SHA-256 Audit Ledger"]

        MiniHTTP --> ApiQueue --> Subsys
        MiniHTTP --> OOB --> Subsys
        MiniHTTP --> DevUI
        MiniHTTP --> WebRTC --> Subsys
    end

    Bridge -->|"webkit.messageHandlers.jetkvmHost"| WB
    Bridge -->|"fetch /api/action + EventSource /api/events"| SSE
    Coord <-->|"GET /api/telemetry\nPOST /api/pin-mini"| DeskHub
    PyHub <-->|"GET /api/telemetry\nPOST /api/pin-mini"| DeskHub
    SwiftSess -->|"Tailscale HTTP/HTTPS"| MiniHTTP
    PySess -->|"Tailscale HTTP/HTTPS"| MiniHTTP
    DeskHub -->|"POST /api/display/card"| OOB
    WebRTCWin -->|"Direct Cookie + WS + WebRTC"| MiniHTTP
```

---

## 2. JetKVM Command Center Shared UI (`apps/jetkvm-command-center/ui/`)

The entire Command Center user interface is a zero-build ES module tree (`index.html` with `<script type="importmap">` pointing to vendored Preact 11.2.0, `htm` 3.1.1, and `@preact/signals` 2.11.4 in `ui/vendor/preact/`).

### Core UI Modules
- **Root controller (`app.js`)**: Holds reactive signals for fleet state, selected device, active sheet, audit logs, and queued widget pushes. Registers global host push callbacks (`window.__receiveLiveFleet`, `__receiveLiveNotice`, `__receiveLiveOpDone`, `__receiveRegionZoom`, `__receiveGuestTerminal`, `__receiveDeviceSettings`, `__receiveRpcResult`, `__receiveLocalAuth`).
- **Transport abstraction (`bridge.js`)**: Detects runtime at startup and routes every user action through one of three backends:
  1. **Native macOS WKWebView** (`window.webkit?.messageHandlers?.jetkvmHost`): Posts JSON payloads to Swift and receives state updates via `evaluateJavaScript`.
  2. **WebUI Daemon** (`https?:` origin without native handler): Sends `POST ./api/action` with `X-Command-Center-Token` (injected into `<meta name="cc-action-token">`) and `X-Idempotency-Key`, while subscribing to `EventSource('./api/events')`.
  3. **Offline Demo Mode** (`file:` without native handler, or explicit `?data=ideal|empty|edge`): Runs in-memory fixtures (`ui/data/{ideal,empty,edge,settings_sim}.js`) with zero network traffic.
- **Surfaces & Views**:
  - **Snapshot Grid (`variants/a.js`)**: Primary 2x2 paired-screen view showing each host display (`16fr`) beside its physical JetKVM display (`9fr`), with top-right viewer/agent corner badges (`eyes.js`: `person`, `claude`, `codex`, `gemini`, `mcp`) and optional `Privacy blur` (`B`).
  - **Quick Switch (`variants/b.js`)**: Keyboard-first search/filter across name, hostname, Tailscale IP, LAN IP, Wi-Fi SSID, MAC, Device ID, OS, and model.
  - **Console & Modal Sheets (`panels.js`)**: Enlarged preview, inline Interactive KVM (pointer click, double-click, right-click, drag, wheel, keyboard), letterbox-aware `?region=x,y,w,h` HD zoom, USB Mouse Jiggler, `Release keys` panic reset, `Allow 1080p60` recovery, SSH / OS Services USB terminal, and the **Mini Screen Widget Studio**.
  - **12-Domain Device Settings (`device_settings.js`)**: Replaces routine use of JetKVM's default WebUI settings across `general`, `video`, `mouse`, `keyboard`, `media`, `os-services`, `hardware`, `network`, `tailscale`, `mqtt`, `access`, and `advanced`.
  - **1:1 Physical LCD Mirror (`displays.js`, `mac_faces.js`, `homelab_faces.js`, `data/widgets.js`)**: Hardware-accurate SVG mirror of the ST7789 240x240 display (including rotated `SW2`/`SW3` button strip, 6 Mac faces, 6 Unraid faces, 6 Bambu Lab X2D faces, 14 Desk Hub feeds, 3 on-device Mini hardware cards, and 4 composite recipes).

### Adaptive Shell Modes
- **`[data-shell="native"]`**: Used inside the macOS `WKWebView` popover (`native.css` hides simulated macOS chrome and fits `620 x 250..478 pt` dynamically via `syncHeight`).
- **`[data-shell="web"]`**: Used in browsers served by `serve.py`. Supports one-click switching between **Expanded Multiviewer** (`layout="wide"`, up to `1180 px`), **Compact Menubar Twin** (`layout="compact"`, `620 px`), **Detached Console** (`?detached=1`), and **Touch Phone PWA** (`manifest.webmanifest`, `<= 570 px` stacked controls).

---

## 3. Command Center Dual Hosts (`Swift/` vs `serve.py`)

Both hosts implement the same transport discipline, device discovery, RPC allowlisting, and `desk-hub` coordination, differing only in OS integration.

| Capability | macOS Native App (`Swift/`) | Cross-OS WebUI Daemon (`serve.py`) |
| --- | --- | --- |
| **Window / Transport** | `MenuBarExtra(.window)` + detached `NSWindow` + `.nonPersistent()` `WKWebView` (`CommandCenter.htm`, CSP `connect-src 'none'`) | Python 3 stdlib `ThreadingHTTPServer` (`127.0.0.1:7890` default) serving `ui/` + `GET /api/events` SSE + `POST /api/action` |
| **Discovery** | `TailscaleDiscovery` (`tailscale status --json`) + `_jetkvm._tcp` Bonjour TXT parser + manual endpoints | `tailscale status --json` CLI -> fallback to `/var/run/tailscale/tailscaled.sock` `/localapi/v0/status` -> `--tailscale-fixture` |
| **Token Vault** | `KeychainTokenStore` reads/writes `~/.config/jetkvm-command-center/tokens.json` (`0o600`) and resolves `op://` refs via `op read` (evicted on screen sleep or `Token invalid`) | `TokenVault` checks env vars (`JETKVM_TOKENS_JSON`, `JETKVM_TOKEN_*`) -> in-memory `op://` cache -> `~/.config/jetkvm-command-center/tokens.json` (`0o600`) -> `op read` |
| **Per-Mini Serialization** | Swift `actor JetKVMDeviceSession` with non-reentrant FIFO `withExclusiveTurn`, `httpMaximumConnectionsPerHost = 1`, `11s` request timeout | `JetKVMDeviceSession._lock` (`threading.Lock`), `11s` default timeout (`15s` for slow scan/update RPCs) |
| **Polling & Bandwidth Gate** | `4.5s` loop gated by `NSWindow.occlusionState` (`trackedWindows`); pauses screenshots when hidden/occluded | `4.5s` loop gated by SSE subscriber count + `12s` viewer liveness window (`touch_viewer()`) |
| **WebRTC Full Console** | `LiveWebRTCWindowManager` opens a `.nonPersistent()` `WKWebView` confined strictly to `targetHost` and `allowedPort` | Browser `window.open()` directly to the Mini's Tailscale/HTTPS URL |
| **Security Controls** | `JetKVMLiveTransportAdapter` blocks non-Tailscale cleartext HTTP; `WebBridge` accepts messages only from main-frame `file://` | `_check_origin` enforces same-origin + trusted Host; `X-Command-Center-Token` per-process secret; optional `Tailscale-User-Login` ACL (`COMMAND_CENTER_ALLOWED_USERS`); `X-Idempotency-Key` LRU |

---

## 4. Desk Vision Studio & `desk-hub` (`~/Developer/jetkvm-desk-vision/`)

`desk_hub.py` is a zero-dependency Python 3 server (`127.0.0.1:8787`, restricted to loopback and Tailscale CGNAT/IPv6 peers) that serves two roles:
1. **Desk Vision Studio (`index.html`)**: Local browser studio previewing 36 dashboard faces across Standard JetKVM (`300x240`) and JetKVM Mini (`240x240`, `218x240` active canvas beside the `22 px` right button strip).
2. **Continuous Telemetry Collector & Pusher**:
   - **2s fast loop (`mac_metrics_loop` + `mac_fast_push_loop`)**: Samples Darwin Mach CPU%, `sysctl`/`vm_stat` RAM, `netstat -ibn` throughput, and Mini MCP activity (`getActivityState {lite: true}`), pushing native Mac/Unraid/Bambu faces to configured `MINI_TARGETS`.
   - **5s / 15s homelab loop (`collector_loop`)**: Runs 9 read-only probes (`probe_macbook`, `probe_drawthings`, `probe_tailscale_and_minis`, `probe_orbstack`, `probe_corbet_app`, `probe_disk`, `probe_alexandria` Unraid GraphQL/metrics, `probe_bambuddy` Bambu Lab X2D, `probe_git_repos`).
   - **Coordination with Command Center**: Exposes `GET /api/telemetry` (ingested by both `Swift/` and `serve.py`) and `POST /api/pin-mini` so Command Center can hand off native face selection to `desk-hub` or pause `desk-hub` auto-push (`face_id: "paused"`) when pushing a custom/composite/on-device card.

---

## 5. JetKVM Mini Firmware & Embedded Device WebUI

### ESP32-P4 Firmware (`main/`, `components/`)
- **Hardware variants**: Ethernet variant (ESP32-P4 + RMII Ethernet) and Wireless variant (ESP32-P4 + ESP32-C5 Wi-Fi coprocessor over SDIO/hosted). Both include a **Toshiba TC358743** HDMI-to-MIPI-CSI-2 bridge (`0x0f`, 2 CSI lanes), USB2 High-Speed TinyUSB gadget, MicroSD (SDMMC) slot, and ST7789 240x240 SPI LCD.
- **Core pinning & memory**:
  - **Core 0**: `esp_http_server` (HTTP + optional HTTPS via `httpd_ssl_listen`), `jk_api` worker task (`16 KiB` internal RAM), `jk_audit_sd` MicroSD flush task, TinyUSB HID/MSC device task.
  - **Core 1**: `esp_peer` WebRTC transport, H.264/JPEG capture & encoding (~21.8 MB PSRAM reserved at boot for 6 capture slots + H.264 DB buffer).
- **API admission vs out-of-band**:
  - `/api/rpc`, `/api/screenshot`, and `/api/mcp` share a single serialized worker (`jk_api`) with a 3-slot queue (`API_QUEUE_LENGTH = 3`). Overflow returns HTTP `503` with `Retry-After: 30`.
  - `POST /api/display/card` and `GET /api/audit.jsonl` bypass `s_queue` so LCD refreshes and audit exports never block interactive KVM or MCP calls.
- **OS Services (USB Vendor Protocol v5)**: Optional guest agent running on the target computer over USB vendor interface (`0xff/0x4a/0x01`). Supplies guest-rendered video (borrowing idle PSRAM capture buffers), guest screenshots (up to 1 MiB, OS Services `>= 0.4.7`), accessibility screen elements for MCP agents, clipboard sync, file drop, and up to 4 guest shell terminals (1 shared by API/MCP, 3 for WebUI).

### Embedded Device WebUI (`frontend/jetkvm-ui/`) vs Command Center
The Mini embeds a React 19 + TypeScript + Vite SPA compiled into XIP flash (`web_app_pack.bin`). Command Center replaces day-to-day fleet monitoring, settings, and quick HID/MCP actions, while the Embedded Device WebUI remains authoritative for:
- **First-run provisioning & local password management** (`/device/setup`, `/auth/*`).
- **WebUI-only security & control methods** (blocked for all Bearer tokens): `createApiToken`, `revokeApiToken`, `getApiAccess`, `setApiAccessEnabled`, `setPersonControl`, `setUsbDebuggingState`, `setVideoStreamPaused`.
- **Full-frame 30fps WebRTC video, low-latency binary `hidrpc`, xterm.js `guest-terminal`, drag-and-drop `guestfile_*`, and direct MicroSD `/storage/upload`**.

---

## 6. Build, Packaging & Deployment Pipeline

```mermaid
flowchart LR
    UI["apps/jetkvm-command-center/ui/\n(Zero-build Preact/htm/Signals)"]
    Check["preact-htm/scripts/check.py"]
    Export["export_portable.py --native\n(Inline JS/CSS/Assets +\nCSP connect-src none)"]
    SwiftC["xcrun swiftc (7 Swift files)\n+ AppIcon.icns + Info.plist"]
    AppBundle["~/Applications/\nJetKVM Command Center.app"]

    ServePy["serve.py + ui/"]
    Docker["Dockerfile + compose.yaml\n(alexandria Unraid\n+ tailscaled.sock :ro)"]
    Launchd["com.corbet.jetkvm-command-center-web.plist\n(Mac mini launchd\nbehind tailscale serve)"]

    UI --> Check
    Check --> Export --> SwiftC --> AppBundle
    UI --> ServePy
    ServePy --> Docker
    ServePy --> Launchd
```

- **macOS build (`apps/jetkvm-command-center/build.sh`)**: Runs `check.py`, packs `ui/` into `Contents/Resources/CommandCenter.htm` via `export_portable.py --native`, compiles all 7 Swift files with bare `xcrun swiftc -parse-as-library -O`, signs the bundle, and installs to `~/Applications/JetKVM Command Center.app` (`--install`).
- **Verification gates**: `build.sh --check` runs `serve.py --self-test` plus the Swift binary's offline `--self-test` (31-snapshot WebKit + pure Swift unit test gate with zero network calls). `build.sh --live-probe` captures non-secret live Tailscale telemetry.
- **WebUI deployment**: Runs on Mac mini via `launchd` (`127.0.0.1:7890` exposed over `tailscale serve`) or on `alexandria` via Docker (`compose.yaml`, mounting `./data:/data` and `/var/run/tailscale/tailscaled.sock:ro`).
