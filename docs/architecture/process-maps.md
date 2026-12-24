# Process Maps & State Machines

Operational process maps and state transitions covering device provisioning, day-2 operator workflows, request admission/backoff, and the 22-view Mini Display Deck.

---

## 1. Device Onboarding & Provisioning Process

End-to-end flow from unboxing a JetKVM Mini to full fleet visibility in Command Center and live dashboard telemetry from `desk-hub`.

```mermaid
flowchart TD
    Start(["Boot JetKVM Mini"]) --> Net{"Network Connected?\n(Ethernet or Wi-Fi)"}
    Net -- "No" --> SetupNet["NO_NETWORK LCD Page\n(BLE Wi-Fi Setup or AP Mode)"]
    SetupNet --> Net
    Net -- "Yes" --> SetupCheck{"First-Run Setup\nComplete?"}
    SetupCheck -- "No" --> LocalSetup["Open Embedded Device WebUI\nPOST /device/setup\n(Set Local Password or No-Auth)"]
    LocalSetup --> Tailscale
    SetupCheck -- "Yes" --> Tailscale["Join Tailscale Tailnet\n(Name peer <host>-kvm;\nOptional Tailscale-Only Access)"]
    Tailscale --> CreateTok["Embedded Device WebUI\nSettings > Agents and API\nEnable API + createApiToken\n(View / Control / Admin)"]
    CreateTok --> StoreTok["Store jk_... Token in Command Center\n(~/.config/jetkvm-command-center/tokens.json\nor 1Password op:// ref)"]
    StoreTok --> Discover["Command Center Auto-Discovery\n(tailscale status --json pairs <host>-kvm\nwith target <host>)"]
    Discover --> RoleProbe["POST /api/mcp tools/list\nAuto-detect Role (View/Control/Admin)\n+ Probe Firmware Capabilities"]
    RoleProbe --> DeskOpt{"Optional: Live LCD\nDashboards?"}
    DeskOpt -- "Yes" --> DeskCfg["Configure Target in desk-hub\n(or Pick Face in Widget Studio)"]
    DeskCfg --> Ready(["Operational in Fleet"])
    DeskOpt -- "No" --> Ready
```

---

## 2. Day-2 Operator Workflow & Menu Bar Badge State Machine

### Menu Bar Badge Priority (`PureMenuBarRules.deriveBadge`)
The macOS `MenuBarExtra` label evaluates fleet state in strict priority order so faults always preempt activity, and activity always preempts calm online counts.

```mermaid
stateDiagram-v2
    [*] --> Empty: totalDevices == 0
    Empty --> FaultAlert: tailscaleError != nil
    Empty --> OnlineCalm: Devices discovered

    state "Operational Fleet" as Op {
        FaultAlert: "display.trianglebadge.exclamationmark\n'N issues' (Alert)"
        BothActive: "eye.fill\n'P · M MCP'"
        HumanViewing: "eye.fill\n'P viewing'"
        AgentActive: "eye\n'M MCP'"
        OnlineCalm: "display.2\n'N' (Online count)"

        OnlineCalm --> AgentActive: activeMCPSessions > 0
        OnlineCalm --> HumanViewing: activePersonViewers > 0
        HumanViewing --> BothActive: activeMCPSessions > 0
        AgentActive --> BothActive: activePersonViewers > 0
        BothActive --> HumanViewing: MCP idle
        BothActive --> AgentActive: Human disconnected
        HumanViewing --> OnlineCalm: Human disconnected
        AgentActive --> OnlineCalm: MCP idle

        OnlineCalm --> FaultAlert: faultCount > 0 (excl. Needs token)
        AgentActive --> FaultAlert: faultCount > 0
        HumanViewing --> FaultAlert: faultCount > 0
        BothActive --> FaultAlert: faultCount > 0
        FaultAlert --> OnlineCalm: All faults cleared
    }
```

### Operator Triage & Control Flow

```mermaid
flowchart TD
    Glance["Glance at Menu Bar Badge\nor Open WebUI (:7890)"] --> Surface{"Choose Fleet View"}
    Surface -->|"Default"| Grid["Snapshot Grid (variants/a.js)\n2x2 Paired Host + Mini LCD\n+ Eye/Agent Corner Badges"]
    Surface -->|"Cmd+F"| Quick["Quick Switch (variants/b.js)\nInstant Filter by Name/IP/SSID/MAC"]

    Grid --> Action{"Operator Intent"}
    Quick --> Action

    Action -->|"Inspect / Quick Control\n(Space / Return)"| Console["Expanded Preview / Inline KVM\nDirect Click, Drag, Scroll, Type\n+ ?region HD Zoom + Release Keys"]
    Action -->|"Full 30fps Video /\nToken Admin"| WebRTC["Open Confined WebRTC Window\n(LiveWebRTCWindowManager)\nor Browser Popup to Device WebUI"]
    Action -->|"Configure Device\n(D)"| Settings["12-Domain Device Settings\n(device_settings.js)\nAllowlisted RPC + Local Auth Proxy"]
    Action -->|"Customize Mini LCD\n(V / Click LCD)"| Widget["Mini Screen Widget Studio\n6 Mac / 6 Unraid / 6 Bambu /\n14 Desk Hub / 3 On-Device / 4 Composite"]
    Action -->|"Audit / Pause Agents\n(M)"| Agents["API & MCP Access Panel\nLive Agents, SHA-256 Ledger,\nPause / Take Control / Global Pause"]
```

---

## 3. Request Admission, Backoff, Epoch & Auto-Heal Process

Because the ESP32-P4 runs a single serialized API worker (`jk_api`, 1 active + 3 queued), Command Center uses five layered protections to prevent request storms, stale UI overwrites, and silent video blackouts.

```mermaid
flowchart TD
    Trigger["Poll Tick (4.5s) or\nUser Action"] --> VisGate{"Window Visible /\nSSE Subscribers > 0?"}
    VisGate -- "No" --> SkipScreen["Skip /api/screenshot\n(18s Tailscale-only tick;\n27s metadata if CC widgets)"]
    VisGate -- "Yes" --> EpochCap["Capture startEpoch =\nmutationEpoch[devId]"]
    EpochCap --> Actor["Acquire Per-Mini FIFO Lock\n(JetKVMDeviceSession)"]
    Actor --> BusyChk{"In busyBackoffUntil\nWindow?"}
    BusyChk -- "Yes (non-forced)" --> KeepLKG["Skip RPC/Screenshot;\nKeep Last-Known-Good Frame"]
    BusyChk -- "No" --> SendReq["Send HTTP Request\n(X-JetKVM-Agent:\njetkvm-command-center)"]

    SendReq --> Resp{"HTTP Status"}
    Resp -- "503 Queue Full\n(Retry-After: 30)" --> SetBackoff["Set busyBackoffUntil (2..30s)\nRetry once if Retry-After <= 2s"]
    Resp -- "409 / -32005" --> PersonLock["Set 5s cachedPersonControlUntil\nSurface Human Control Badge"]
    Resp -- "401 / -32001" --> AuthEvict["If op:// backed, evict cached token;\nSurface Token Invalid Fault"]
    Resp -- "503 No HDMI\n(No Retry-After)" --> HealChk{"OS Services Display\nMismatch Detected?"}
    HealChk -- "Yes" --> AutoHeal["Auto-Heal OS Services\nReset capture_display to ''\n(fallback to avail[0])"]
    HealChk -- "No" --> Diag1080{"1920x1080@60\nout_of_range?"}
    Diag1080 -- "Yes" --> Offer1080["Offer 1-Click Allow 1080p60\n(setForce1080p60Capture)"]
    Diag1080 -- "No" --> KeepLKG

    Resp -- "200 OK" --> EpochVerify{"mutationEpoch[devId]\n== startEpoch?"}
    EpochVerify -- "No (Mutation Raced)" --> Discard["Discard Stale Poll Snapshot"]
    EpochVerify -- "Yes" --> Commit["Commit Snapshot & Push to UI\n(Elide unchanged JPEG base64)"]
```

---

## 4. Mini Display Deck & Auto-Activity Routing State Machine

How the ST7789 240x240 display transitions across its 22 deck views, handles `desk-hub` vs Command Center ownership, and guards against displaying stale metrics as live.

```mermaid
stateDiagram-v2
    [*] --> AutoMode: Boot / Default

    state "desk-hub Push Ownership" as Ownership {
        AutoMode: "mode = auto\nRoutes by live activity\n(Bambu print/alert > Unraid issue > Mac default)"
        PinnedMode: "mode = pinned\nLocked to specific face_id\n(via POST /api/pin-mini lock=true)"
        PausedExternal: "mode = paused_external\nCommand Center owns LCD\n(ondevice / composite / custom card)"

        AutoMode --> PinnedMode: POST /api/pin-mini (lock=true or legacy feed)
        PinnedMode --> AutoMode: POST /api/pin-mini (face_id='auto')
        AutoMode --> PausedExternal: POST /api/pin-mini (face_id='paused')
        PinnedMode --> PausedExternal: POST /api/pin-mini (face_id='paused')
        PausedExternal --> AutoMode: POST /api/pin-mini (face_id='auto' or native face)
    }

    state "On-Device LCD Rendering (ST7789)" as LCD {
        LiveCard: "Live Telemetry Rendered\n(age < ttl_sec, default 30s)"
        Throttled: "Push Deferred\n(KVM busy / WebRTC streaming;\nreturns retryAfterMs)"
        StaleCard: "Honest Stale/Offline Fallback\n('Last update stale' / clock icon)"

        LiveCard --> Throttled: KVM input or WebRTC active
        Throttled --> LiveCard: Backoff elapsed & fresh card accepted
        LiveCard --> StaleCard: age >= ttl_sec OR payload stale=true
        StaleCard --> LiveCard: Fresh POST /api/display/card
    }
```
