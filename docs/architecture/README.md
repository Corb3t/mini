# JetKVM Mini & Command Center Architecture Documentation

Technical architecture, process maps, data flow diagrams, and canonical data maps for the JetKVM Mini ecosystem. Covers how JetKVM Command Center (macOS menu bar app and cross-OS WebUI daemon), the Desk Vision dashboards (`desk-hub`), the embedded Device WebUI, and the ESP32-P4 JetKVM Mini firmware work together.

## System Context

```mermaid
flowchart LR
    subgraph Operator["Operator Devices"]
        MacApp["Command Center\nmacOS Menu Bar App\n(SwiftUI + WKWebView)"]
        Browser["Browser / Phone PWA\n(Command Center WebUI\nor Device WebUI)"]
        Agents["AI Agents\n(Claude, Codex, Gemini,\nMCP Clients)"]
    end

    subgraph ControlPlane["Local / Tailnet Control Plane"]
        ServePy["Command Center Daemon\n(serve.py :7890)\nHTTP + SSE"]
        DeskHub["Desk Vision Studio\n& Telemetry Collector\n(desk_hub.py :8787)"]
        Monitor["Fleet Health Monitor\n(jetkvm-monitor)"]
        Vault["Shared Config & Token Vault\n(~/.config/jetkvm-command-center/\n+ 1Password op://)"]
    end

    subgraph Hardware["JetKVM Mini (ESP32-P4)"]
        MiniHTTP["ESP-IDF HTTP/HTTPS/WS\n(/api/rpc, /api/screenshot,\n/api/mcp, /api/display/card)"]
        DeviceUI["Embedded Device WebUI\n(React/Vite XIP Pack\n+ WebRTC DataChannels)"]
        MiniHW["TC358743 HDMI-CSI\nTinyUSB HID / Virtual Media\nST7789 240x240 LCD\nMicroSD Audit Ledger"]
    end

    subgraph Target["Managed Target Host"]
        TargetOS["Target Computer\n(HDMI Out, USB HID/Storage,\nOptional OS Services Agent)"]
    end

    MacApp -->|"Tailscale HTTP/HTTPS\nBearer jk_... token"| MiniHTTP
    MacApp -->|"Confined WKWebView\nWebRTC + WS"| DeviceUI
    MacApp -->|"GET /api/telemetry\nPOST /api/pin-mini"| DeskHub
    MacApp -.->|"Read/Write 0600"| Vault

    Browser -->|"HTTP + SSE /api/events\nPOST /api/action"| ServePy
    Browser -->|"Direct WebRTC + Cookie"| DeviceUI
    ServePy -->|"Tailscale HTTP/HTTPS\nBearer jk_... token"| MiniHTTP
    ServePy -->|"GET /api/telemetry\nPOST /api/pin-mini"| DeskHub
    ServePy -.->|"Read/Write 0600"| Vault

    DeskHub -->|"POST /api/display/card\n2s-15s telemetry"| MiniHTTP
    Agents -->|"POST /api/mcp\nStreamable HTTP"| MiniHTTP
    Monitor -->|"1m/15m/1h health poll"| MiniHTTP

    MiniHTTP <--> MiniHW
    DeviceUI <--> MiniHW
    MiniHW <-->|"HDMI + USB HS"| TargetOS
```

## Surface Responsibility Matrix

| Component | Runtime & Stack | Primary Job | Transport to JetKVM Mini | Repo / Path |
| --- | --- | --- | --- | --- |
| **Command Center (macOS Menu Bar)** | Swift 5 + SwiftUI `MenuBarExtra(.window)` + locked `WKWebView` (zero-build Preact 11.2 / `htm` / Signals) | 2-second fleet glance, badge alerts, 2x2 paired Host + Mini LCD grid, Quick Switch, inline KVM, 12-domain Settings, detached WebRTC launcher | Direct Tailscale HTTP/HTTPS via `JetKVMDeviceSession` FIFO actor (`/api/rpc`, `/api/screenshot`, `/api/mcp`, `/api/display/card`, `/auth/*`) | `apps/jetkvm-command-center/Swift/` + `ui/` |
| **Command Center (WebUI Daemon)** | Python 3 stdlib `ThreadingHTTPServer` + SSE (`serve.py :7890`) serving the exact same `ui/` | Cross-OS browser & phone PWA fleet console (Expanded Multiviewer, Compact 620px Menubar Twin, Touch Phone) behind `tailscale serve` or Docker | Proxied Tailscale HTTP/HTTPS via per-Mini serialized `JetKVMDeviceSession` lock | `apps/jetkvm-command-center/serve.py` + `ui/` |
| **Desk Vision & Dashboards (`desk-hub`)** | Python 3 stdlib `ThreadingHTTPServer` (`desk_hub.py :8787`) + 36-face Web Studio | Collects live Mac, Unraid, Bambu Lab X2D, Docker, Tailscale, disk, and git telemetry and pushes native faces to Mini LCDs | Direct `POST /api/display/card` (out-of-band) + `getActivityState` poll; coordinates with Command Center via `GET /api/telemetry` & `POST /api/pin-mini` | `~/Developer/jetkvm-desk-vision/` |
| **Embedded Device WebUI** | React 19 + TypeScript + Vite compiled into firmware XIP pack (`web_app_pack.bin`) | Single-device 30fps WebRTC video/audio, low-latency binary `hidrpc`, xterm.js guest terminal, drag-and-drop file transfer, first-run setup, WebUI-only token/control methods | Local cookie-authenticated HTTP + WebSocket `/webrtc/signaling/client` + WebRTC DataChannels (`rpc`, `hidrpc`, `guest-terminal`, `guestfile_*`) | `frontend/jetkvm-ui/` |
| **JetKVM Mini Firmware** | ESP-IDF on ESP32-P4 (+ optional ESP32-C5 Wi-Fi coprocessor) | HDMI capture (Toshiba TC358743), H.264/JPEG hardware encoding, TinyUSB HID + Virtual Media, ST7789 240x240 LVGL LCD (22 deck views), API/MCP server, MicroSD SHA-256 audit chain | Origin server (HTTP/HTTPS, WebSocket, WebRTC, Tailscale, MQTT, USB OS Services v5) | `main/`, `components/` |
| **Fleet Health Monitor** | Python 3 + macOS `launchd` (`jetkvm-monitor`) | Continuous uptime and latency logging (`YYYY-MM-DD.jsonl`) plus Healthchecks.io heartbeat | `POST /api/rpc` (`getVideoState`, `getLocalVersion`) and `GET /api/screenshot?region=0,0,160,90` | `~/Developer/jetkvm-monitor/` |

## Document Index

1. **[System Architecture](./system-architecture.md)**: Layer-by-layer breakdown of the ESP32-P4 firmware, Embedded Device WebUI, shared Command Center UI (`bridge.js` 3-mode abstraction), macOS native host, `serve.py` daemon, `desk-hub` dashboards, packaging pipeline, and security boundaries.
2. **[Data Flow Diagrams](./data-flow-diagrams.md)**: Mermaid flowcharts and sequence diagrams for fleet discovery and polling, video and screenshot capture, interactive KVM and human-priority locking, dashboard and Mini LCD card coordination, and authentication plus audit hashing.
3. **[Process Maps](./process-maps.md)**: Operational process flows and state machines for device onboarding, day-2 operator workflows, menu bar badge priority, ESP32-P4 request admission and backoff, `mutationEpoch` / `occlusionState` guards, and the 22-view Display Deck auto-switching lifecycle.
4. **[Data Map & Interface Reference](./data-map.md)**: Storage ownership map (NVS, MicroSD, PSRAM, local config vaults, browser storage), complete HTTP/WS/SSE endpoint catalogs, WebBridge JS/Swift message catalog, and canonical JSON payload schemas.
