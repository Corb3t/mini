# Data Map & Interface Reference

Canonical data storage map, HTTP/WS/SSE endpoint catalogs, WebBridge message reference, and payload schemas across the JetKVM Mini ecosystem.

---

## 1. Data Storage & Ownership Map

```mermaid
erDiagram
    ESP32_NVS ||--o{ API_TOKEN_HASH : "stores up to 16 (SHA-256)"
    ESP32_NVS ||--|| DECK_CONFIG : "stores 48B CRC32-sealed deck"
    ESP32_NVS ||--|| LOCAL_AUTH : "stores PBKDF2 password hash"
    ESP32_NVS ||--|| DEVICE_SETTINGS : "stores Wi-Fi, Tailscale, MQTT, EDID, USB"
    MICROSD_CARD ||--o{ AUDIT_SEGMENT : "appends /jetkvm/audit/activity.jsonl"
    MICROSD_CARD ||--o{ VIRTUAL_MEDIA_ISO : "stores uploaded/downloaded images"
    CC_CONFIG_DIR ||--|| CC_CONFIG_JSON : "overrides + manualEntries (0600)"
    CC_CONFIG_DIR ||--|| CC_TOKENS_JSON : "host -> jk_... token vault (0600)"
    DESK_HUB_CACHE ||--|| PINS_JSON : "target -> face_id + push mode (0600)"
    BROWSER_STORAGE ||--|| LAYOUT_PREF : "jetkvm-cc-layout (wide|compact)"
```

| Store | Exact Path / Location | Owner | Format & Permissions | Contents |
| --- | --- | --- | --- | --- |
| **ESP32-P4 NVS** | On-device flash (`jk_access`, deck, settings namespaces) | JetKVM Mini Firmware | Encrypted/binary NVS | PBKDF2 local password, up to 16 SHA-256 API token hashes, 48-byte CRC32 Display Deck config, network/Wi-Fi/Tailscale/MQTT/EDID/USB/macros/WOL settings |
| **ESP32-P4 RAM / PSRAM** | On-device volatile memory | JetKVM Mini Firmware | In-memory rings & buffers | 7-day local session tokens + epoch, 64-entry audit ring, ~21.8 MB video capture/H.264 buffers, active display card snapshot + TTL, 16 KB guest terminal ring |
| **MicroSD (TF Card)** | `/jetkvm/audit/activity.jsonl` + media root | JetKVM Mini Firmware | FatFs over SDMMC | Tamper-evident SHA-256 chained JSONL audit segments (flushed every 5s by `jk_audit_sd`), uploaded/downloaded ISO/IMG virtual media files |
| **Command Center Config** | `~/.config/jetkvm-command-center/config.json` (or `COMMAND_CENTER_STATE_DIR`) | Shared by `Swift/` and `serve.py` | JSON, `0o600` atomic write | Per-device `overrides` (custom name, `opTokenRef`, widget recipe, screen type) and `manualEntries` |
| **Command Center Token Vault** | `~/.config/jetkvm-command-center/tokens.json` (or `JETKVM_TOKENS_FILE`) | Shared by `Swift/` and `serve.py` | JSON, `0o600` atomic write | Map of `host.lower() -> "jk_..."` Bearer tokens (also caches resolved `op://` values) |
| **macOS UserDefaults** | `app.corbet.jetkvm.commandcenter` | `Swift/` Native App | macOS plist | UI preferences, appearance mode, demo switcher visibility, synced mirror of live overrides |
| **Desk Hub Pin State** | `~/.cache/jetkvm-desk-hub/pins.json` | `desk_hub.py` | JSON, `0o600` | Per-Mini `face_id`, `mode` (`auto`, `pinned`, `paused_external`), and family preferences |
| **Browser LocalStorage** | `localStorage['jetkvm-cc-layout']` | Command Center WebUI | String (`wide` or `compact`) | Persisted shell layout preference in browser mode |
| **Monitor Logs** | `~/Library/Logs/jetkvm-monitor/YYYY-MM-DD.jsonl` | `jetkvm-monitor` | JSONL | 1m video health, 15m region screenshot, 1h firmware version telemetry |

---

## 2. Complete HTTP / WS / SSE Endpoint Catalog

### A. JetKVM Mini (`esp_http_server`, Core 0)

| Method | URI | Auth Layer | Queue | Purpose |
| --- | --- | --- | --- | --- |
| `POST` | `/device/setup` | Public (host check) | Direct | First-run local setup (password or no-auth) |
| `GET` | `/device/status` | Public (host check) | Direct | Boot/setup/login state and health check |
| `POST` | `/auth/login-local` | Public (IP rate-limited) | Direct | Authenticate local password, issue session cookie |
| `POST` | `/auth/logout` | Local cookie | Direct | Invalidate current local session |
| `POST` / `PUT` | `/auth/password-local` | Local cookie | Direct | Create or update local password (bumps session epoch) |
| `DELETE` | `/auth/local-password` | Local cookie | Direct | Disable local password authentication |
| `GET` | `/device`, `/device/capabilities`, `/cloud/state` | Local cookie | Direct | Device metadata, capabilities, and cloud status |
| `POST` | `/cloud/register` | Local cookie + OIDC | Direct | Register device with JetKVM cloud |
| `GET` (WS) | `/webrtc/signaling/client` | Local cookie + Origin check | Direct | WebSocket SDP/ICE signaling for WebRTC |
| `GET` / `POST` | `/webrtc`, `/webrtc/session`, `/webrtc/events`, `/webrtc/signal`, `/webrtc/stats`, `/diagnostics` | Local cookie | Direct | WebRTC session lifecycle and diagnostics |
| `POST` | `/storage/upload` | Local cookie | Direct | Resumable 2x24 KiB DMA streaming upload to MicroSD |
| `GET` / `POST` / `DELETE` | `/storage/upload/start`, `/storage/files`, `/storage/space`, `/storage/mount`, `/storage/unmount` | Local cookie | Direct | Local MicroSD storage and mount control |
| `POST` | `/api/rpc` | Bearer `jk_...` (role-checked) | `s_queue` (1+3) | JSON-RPC 2.0 single request (max 64 KiB) |
| `GET` | `/api/screenshot` | Bearer `jk_...` (`view`+) | `s_queue` (1+3) | JPEG capture (max 1280x720, optional `?region=x,y,w,h`) |
| `POST` | `/api/mcp` | Bearer `jk_...` (role-checked) | `s_queue` (1+3) | Streamable HTTP MCP server (`tools/list`, `tools/call`) |
| `POST` | `/api/display/card` | Bearer `jk_...` (`control`+) | Out-of-band | Push ST7789 card/telemetry (max 8 KiB, `X-Display-Activate: 1\|0`) |
| `GET` | `/api/audit.jsonl` | Bearer `jk_...` (`admin`) | Out-of-band | Stream MicroSD SHA-256 audit log (single-flight) |
| `GET` | `/`, `/static/*`, `/*` | Host check | Direct | Serve XIP-packed Embedded Device WebUI (`web_app_pack.bin`) |

### B. Command Center WebUI Daemon (`apps/jetkvm-command-center/serve.py`, default `127.0.0.1:7890`)

| Method | URI | Auth / Guard | Purpose |
| --- | --- | --- | --- |
| `GET` | `/api/status`, `/api/health` | Same-origin + Host check | Structured status `{checks: [{id, level, says, why, action}], checked_at}` |
| `GET` | `/api/fleet` | Same-origin + optional Tailscale ACL | Current fleet snapshot envelope; refreshes 12s viewer liveness timer |
| `GET` | `/api/events` | Same-origin + optional Tailscale ACL | SSE stream (`event: fleet`, 15s keepalive, 16-item ring per subscriber) |
| `POST` | `/api/action` | `X-Command-Center-Token` + optional `X-Idempotency-Key` | Executes 26 live actions (max 256 KiB JSON `{type, ...}`) |
| `GET` | `/*` | Contained to `ui/` | Serves static Preact UI (gzipped, injects `<meta name="cc-action-token">` in `index.html`) |

### C. Desk Vision / `desk-hub` (`~/Developer/jetkvm-desk-vision/desk_hub.py`, default `127.0.0.1:8787`)

| Method | URI | Auth / Guard | Purpose |
| --- | --- | --- | --- |
| `GET` | `/` (and static) | Loopback / Tailscale IP | Serves 36-face Desk Vision Studio (`index.html`) |
| `GET` | `/api/status` | Loopback / Tailscale IP | Collector health, `mini_targets[]`, `auto_push`, structured `checks[]` |
| `GET` | `/api/telemetry` | Loopback / Tailscale IP | Pre-built Mini cards (`cards`), `live_faces`, `mac_display`, `unraid_display`, `bambu_display` |
| `POST` | `/api/push-mini` | Loopback / Tailscale IP | Relay a card immediately to `<target_url>/api/display/card` and persist pin |
| `POST` | `/api/pin-mini` | Loopback / Tailscale IP | Set target `face_id` / `mode` (`auto`, `pinned`, `paused`), persist `pins.json`, trigger push |

---

## 3. Command Center Bridge & Action Reference

### JS -> Host Actions (`bridge.js` -> `Swift/WebBridge.swift` & `serve.py`)

| Category | Action Types |
| --- | --- |
| **Fleet & Polling** | `liveRefresh`, `liveSetPollPaused`, `liveSaveSettings`, `liveClearToken`, `liveAddManual`, `liveRemoveManual` *(Swift)* |
| **Interactive KVM & HID** | `liveRemoteClick`, `liveRemoteDrag`, `liveRemoteScroll`, `liveShortcut`, `liveReleaseKeys` *(Swift)*, `liveTypeHid`, `liveRegionZoom`, `liveWake`, `liveSendWOL`, `liveSetJiggler`, `liveSetForce1080p60` *(Swift)* |
| **OS Services & Virtual Media** | `liveSetOsDisplay`, `liveGuestTerminal`, `livePushGuestClipboard`, `livePullGuestClipboard`, `liveToggleMedia` |
| **Mini LCD & Widgets** | `liveCycleLcd`, `liveSetLcdPage` *(Swift)*, `liveSetDisplayRotation`, `liveSetBacklight`, `livePushDisplayCard` |
| **12-Domain Device Settings** | `liveLoadCategory`, `liveCallRpc` (70 allowlisted writes + category reads), `liveLocalAuth` |
| **Native macOS Shell Only** | `copy`, `requestClipboard`, `syncState`, `syncHeight`, `openDetachedConsole`, `liveOpenWebUI`, `liveOpenWebRTCWindow`, `liveOpenSSH`, `setLaunchAtLogin`, `setDemoScenariosVisible` |

### Host -> JS Callbacks (`Swift/WebBridge.swift` & `bridge.js` response dispatcher)
`window.__receiveLiveFleet`, `window.__receiveLiveNotice`, `window.__receiveLiveOpDone`, `window.__setHostSurfaceVisible`, `window.__receiveHostCapabilities`, `window.__receiveLaunchAtLogin`, `window.__receiveClipboardRead`, `window.__receiveRegionZoom`, `window.__receiveGuestTerminal`, `window.__receiveDeviceSettings`, `window.__receiveRpcResult`, `window.__receiveLocalAuth`.

---

## 4. Canonical Payload Schemas

### Fleet Envelope (`GET /api/fleet`, SSE `event: fleet`, `__receiveLiveFleet`)
```json
{
  "tailnet": "example.ts.net",
  "devices": [ { "id": "...", "name": "...", "ip": "100.x.y.z", "fault": null } ],
  "pollingPaused": false,
  "tokenStoreName": "tokens.json",
  "tailscaleError": null,
  "deskHubConnected": true,
  "deskHubCards": { "mac_pulse": { "title": "MAC MINI", "tag": "LIVE", "value": "14%" } }
}
```

### Display Card Payload (`POST /api/display/card`)
```json
{
  "title": "MAC MINI",
  "tag": "LIVE",
  "value": "14%",
  "tone": 1,
  "bars": [12, 14, 18, 15],
  "rows": [["RAM", "18/32G"], ["NET", "1.4 MB/s"], ["MCP", "0 active"]],
  "ttl_sec": 30,
  "layout": "mac_pulse",
  "telemetry": { "cpuPct": 14, "ramPct": 56, "netTxBps": 120000, "netRxBps": 1400000 }
}
```
Field clamps enforced by both `desk_hub.py` and Command Center: `title <= 24 chars`, `value <= 18 chars`, `bars <= 16 ints (0..100)`, `rows <= 3 pairs ([k <= 12, v <= 16])`, `ttl_sec` clamped to `5..3600` (default `30`).

### API & MCP RBAC Summary (`components/jetkvm_api/api_core.c`)

| Role | JSON-RPC Methods (`/api/rpc`) | MCP Tools (`/api/mcp`) | Other Endpoints |
| --- | --- | --- | --- |
| **View** | 19 read methods (`getVideoState`, `getUSBState`, `getDeviceHealth`, `getActivityState`, `getDisplayDeck`, `getKeyDownState`, etc.) | `screenshot`, `zoom`, `network_summary`, `device_status` | `GET /api/screenshot` |
| **Control** | View + 21 control methods (6 input-locked HID reports/macros + wake, WOL, jiggler, virtual media, clipboard, `setDisplayDeck`) | View + `click`, `move_mouse`, `drag`, `scroll`, `type_text`, `paste_text`, `press_key` *(input-locked)* + `copy_text`, `power`, `mount_image`, `unmount_image`, `terminal` | `POST /api/display/card` |
| **Admin** | View + Control + all remaining ~100 configuration, network, Tailscale, MQTT, TLS, OTA, `getAuditLedger`, and `factoryReset` methods | View + Control + `audit_query`, `list_methods`, `call_method` | `GET /api/audit.jsonl` |
| **WebUI Only** *(no token)* | `createApiToken`, `revokeApiToken`, `getApiAccess`, `setApiAccessEnabled`, `setPersonControl`, `setUsbDebuggingState`, `setVideoStreamPaused` | None | `/device/setup`, `/auth/*`, `/webrtc/*`, `/storage/upload` |
