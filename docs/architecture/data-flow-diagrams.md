# Data Flow Diagrams

End-to-end data flows across JetKVM Command Center (macOS menu bar and WebUI daemon), Desk Vision (`desk-hub`), Embedded Device WebUI, and the ESP32-P4 JetKVM Mini.

---

## 1. Fleet Discovery, Polling & Live UI Push

Shows how Tailscale peers are discovered, paired with target hosts, polled through serialized per-Mini sessions, and pushed to either `WKWebView` (macOS) or browser SSE (`serve.py`).

```mermaid
sequenceDiagram
    participant TS as Tailscale Daemon
    participant Host as Command Center Host\n(LiveFleetCoordinator / LiveFleetHub)
    participant Sess as JetKVMDeviceSession\n(Per-Mini FIFO Lock)
    participant Mini as JetKVM Mini\n(ESP32-P4 jk_api)
    participant UI as Shared Preact UI\n(WKWebView or Browser)

    Host->>TS: tailscale status --json\n(or /localapi/v0/status unix socket)
    TS-->>Host: Peers (*-kvm paired with host peers,\nDirect UDP vs DERP relay, Tailscale IPs)

    loop Every 4.5s (only while visible / SSE active)
        Host->>Host: Capture startEpoch = mutationEpoch[devId]
        Host->>Sess: Enqueue poll (includeScreenshots, forceMetadata)
        Sess->>Mini: POST /api/rpc (getVideoState, getUSBState,\ngetDeviceHealth, getActivityState {lite:true})
        Mini-->>Sess: JSON-RPC 2.0 responses
        opt Screenshot requested & window not occluded
            Sess->>Mini: GET /api/screenshot
            alt Capture ready
                Mini-->>Sess: 200 JPEG (max 1280x720)
            else No HDMI / Sleep / Busy
                Mini-->>Sess: 503 (Retry-After: 30 if queue full)
                Sess-->>Host: Retain last-known-good frame + age
            end
        end
        Sess-->>Host: PollSnapshot (with startEpoch)
        Host->>Host: Verify mutationEpoch[devId] == startEpoch\n(drop stale snapshot if mutation raced)
        alt Native macOS Host
            Host->>UI: evaluateJavaScript(__receiveLiveFleet)\n(elides unchanged base64 via keepCachedImage)
        else WebUI Daemon (serve.py)
            Host->>UI: SSE event: fleet (/api/events)
        end
    end
```

---

## 2. Video, Screenshot & HD Sub-Region Zoom Pipeline

Shows both capture sources on the ESP32-P4 (physical HDMI via Toshiba TC358743 vs USB OS Services guest video) and how Command Center maps letterbox-aware coordinates for `?region=x,y,w,h` HD crops.

```mermaid
flowchart LR
    subgraph Target["Target Host"]
        HDMIOut["HDMI Output\n(up to 1080p30;\n1080p60 with force flag)"]
        OSSvc["OS Services Agent\n(>= 0.4.7 over USB\nVendor 0xff/0x4a/0x01)"]
    end

    subgraph MiniCap["JetKVM Mini Capture & Encode (PSRAM ~21.8 MB)"]
        TC["Toshiba TC358743\nHDMI -> 2-Lane MIPI-CSI-2"]
        CSI["p4_csi_capture\nCircular DMA Ring"]
        H264["ESP32-P4 HW H.264\nEncoder"]
        PPA["PPA Scaler (Eighths)\n+ Crop Resolver"]
        JPEG["ESP32-P4 HW JPEG\nEncoder"]
        GuestBuf["Guest Video / Screenshot\nBuffer (<= 1 MiB JPEG)"]
    end

    subgraph Outputs["Consumers"]
        WebRTCOut["Embedded WebUI / Confined Window\n30fps H.264 WebRTC Track"]
        ScreenOut["Command Center / MCP Agents\nGET /api/screenshot\nGET /api/screenshot?region=x,y,w,h"]
    end

    HDMIOut --> TC --> CSI
    CSI --> H264 --> WebRTCOut
    CSI --> PPA --> JPEG --> ScreenOut

    OSSvc -->|"Guest Video Active\n(borrows idle PSRAM)"| GuestBuf
    GuestBuf --> WebRTCOut
    GuestBuf -->|"settle_ms + optional\nscreen elements text"| ScreenOut
```

Key constraints verified in firmware (`docs/api.md`, `components/jetkvm_video/`):
- **Wake-on-demand capture**: If HDMI capture is idle, the first `GET /api/screenshot` starts capture and keeps it awake for `30 s` after the last call.
- **Coordinate space**: Full screenshots scale by whole eighths to fit `1280x720` (e.g., `1920x1080` produces `1200x670`). Command Center decodes exact JPEG pixel dimensions (`ImageIO` / `naturalWidth x naturalHeight`) and maps clicks and `?region=x,y,w,h` crops in screenshot pixel space.
- **1080p60 protection**: The Mini refuses `1920x1080@60` (`out_of_range`) until `setForce1080p60Capture({enabled: true})` is called, after which it encodes every second frame (30fps).

---

## 3. Interactive KVM, WebRTC & Human-Priority Control Lock (`-32005`)

Shows the difference between direct WebRTC binary HID (Embedded Device WebUI) and inline HTTP/MCP control (Command Center / AI Agents), plus how human priority preempts API/agent input.

```mermaid
sequenceDiagram
    participant Human as Human in Device WebUI\n(or Confined WebRTC Window)
    participant CC as Command Center / AI Agent\n(Bearer Control Token)
    participant Mini as JetKVM Mini\n(jetkvm_api + TinyUSB)
    participant Target as Target Host OS

    Note over Human,Mini: Path A: Full WebRTC Session (Cookie Auth)
    Human->>Mini: WS /webrtc/signaling/client (SDP + ICE)
    Mini-->>Human: WebRTC H.264 Video + DataChannels\n(rpc, hidrpc, hidrpc-unreliable-*, guest-terminal)
    Human->>Mini: Binary HID report on hidrpc DataChannel
    Mini->>Mini: jetkvm_api_note_person_input()\nStarts 5s human-priority hold
    Mini->>Target: TinyUSB HID Keyboard / Mouse Report

    Note over CC,Mini: Path B: Inline KVM or AI Agent (Bearer Token)
    CC->>Mini: POST /api/mcp (click / type_text / press_key)\nor POST /api/rpc (keyboardReport)
    alt Within 5s of human input OR setPersonControl(true)
        Mini-->>CC: HTTP 409 / JSON-RPC error -32005\n(Human has control; aborts active type_text/macro)
    else Human idle & no explicit hold
        Mini->>Target: TinyUSB HID Report
        Mini->>Mini: Wait up to 1.2s for screen to settle
        Mini-->>CC: Result + fresh screenshot\n(+ OS Services screen elements if enabled)
    end
```

---

## 4. Dashboards (`desk-hub`) & Mini ST7789 LCD Widget Coordination

Shows how live homelab and Mac telemetry flows from `desk_hub.py` and Command Center into the Mini's `POST /api/display/card` endpoint without interfering with active KVM sessions.

```mermaid
flowchart TB
    subgraph Collectors["desk_hub.py (:8787) Background Collectors"]
        MacLoop["2s Fast Loop\nMach CPU, vm_stat RAM,\nnetstat en*, Mini getActivityState"]
        HomeLoop["5s / 15s Homelab Loop\nUnraid GraphQL/Metrics,\nBambuddy X2D, Docker/OrbStack,\nTailscale, Disk, Git, Edge Probe"]
    end

    subgraph HubState["desk_hub.py State & API"]
        Cards["Pre-built Mini Cards\n(18 Native Faces + 14 Legacy Feeds)\n~/.cache/jetkvm-desk-hub/pins.json"]
        AutoRoute["evaluate_auto_activity_face()\n(auto | pinned | paused_external)"]
        MacLoop --> Cards
        HomeLoop --> Cards
        Cards --> AutoRoute
    end

    subgraph CC["Command Center (Swift/ or serve.py + ui/displays.js)"]
        Studio["Mini Screen Widget Studio\n(6 Mac, 6 Unraid, 6 Bambu,\n14 Desk Hub, 3 On-Device, 4 Composite)"]
        PinSync["Coordinator Push Handler\n(livePushDisplayCard)"]
        Studio --> PinSync
    end

    subgraph MiniLCD["JetKVM Mini ST7789 240x240 LCD"]
        OOBCard["POST /api/display/card\n(Outside s_queue; max 8 KiB;\nX-Display-Activate: 1|0)"]
        BusyGate["KVM Busy / Streaming Throttle\n(X-Display-Throttled / deferred /\nretryAfterMs)"]
        Deck["22-View LVGL Display Deck\n(CRC32 NVS + 30s TTL Stale Guard)"]
        OOBCard --> BusyGate --> Deck
    end

    Cards -->|"GET /api/telemetry\n(populates deskHubCards in UI)"| CC
    PinSync -->|"1. Immediate push\nPOST /api/display/card"| OOBCard
    PinSync -->|"2. Handoff or Pause\nPOST /api/pin-mini\n(face_id or 'paused')"| AutoRoute
    AutoRoute -->|"Periodic refresh\n1.8s Mac / 3.8s Homelab / 15s Feed"| OOBCard
```

Coordination rules preventing push collisions:
- When the user picks a **native face** (`mac_*`, `unraid_*`, `bambu_*`) or a **Desk Hub feed** in Command Center's Widget Studio, Command Center pushes the card once to `POST /api/display/card` and immediately sends `POST /api/pin-mini` with that `face_id` so `desk-hub` keeps refreshing it.
- When the user picks a **Command Center-owned card** (`ondevice:*`, `composite:*`, or custom), Command Center pushes the card and sends `POST /api/pin-mini` with `face_id: "paused"` so `desk-hub` enters `paused_external` and does not overwrite the Mini's screen.
- If the Mini is actively streaming WebRTC or handling KVM input, `POST /api/display/card` returns `deferred` / `X-Display-Throttled`, causing both `desk-hub` and Command Center to back off (`2..30 s`) instead of contending with video or HID.

---

## 5. Authentication, Token Resolution & Tamper-Evident Audit Ledger

```mermaid
flowchart LR
    subgraph AuthSources["Token & Credential Resolution"]
        Env["Env Vars\n(JETKVM_TOKENS_JSON,\nJETKVM_TOKEN_*)"]
        OpCLI["1Password CLI\n(op read op://vault/item/field)"]
        VaultFile["Shared Local Vault\n~/.config/jetkvm-command-center/\ntokens.json (0600)"]
        LocalPw["Device Local Password\n(/auth/login-local -> Cookie)"]
    end

    subgraph MiniAuth["JetKVM Mini Auth & RBAC"]
        TSGate["Socket Gate\n(Tailscale-Only Optional)"]
        CookieChk["Local Session Cookie\n(PBKDF2 + 7d RAM + Epoch)"]
        TokenChk["Bearer jk_... Token\n(SHA-256 Constant-Time Lookup,\nMax 16 Tokens, Optional Expiry)"]
        Roles["Role Gate\nView < Control < Admin\n(WebUI-Only Blocked for Tokens)"]
    end

    subgraph Audit["Tamper-Evident Audit Pipeline"]
        Ring["64-Entry RAM Ring\n+ PSRAM Flush Buffer"]
        Chain["SHA-256 Hash Chain\nhash = SHA256(prev_hash + event)"]
        SD["MicroSD JSONL Segments\n/jetkvm/audit/activity.jsonl\n(jk_audit_sd 5s flush)"]
        AuditRead["Readers:\ngetAuditLedger (Admin RPC)\naudit_query (Admin MCP)\nGET /api/audit.jsonl"]
    end

    Env --> VaultFile
    OpCLI -->|"Cached in RAM\n+ tokens.json"| VaultFile
    VaultFile -->|"Authorization: Bearer jk_..."| TSGate
    LocalPw -->|"Cookie"| TSGate
    TSGate --> CookieChk
    TSGate --> TokenChk --> Roles
    Roles --> Ring --> Chain --> SD --> AuditRead
    CookieChk --> Ring
```
