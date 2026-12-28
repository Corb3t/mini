# Telemetry Source and Availability Matrix

Every dashboard separates real hardware/API readings from missing, stale, offline, and simulated states. No firmware or companion code manufactures live readings when a source is unreachable.

## Source Matrix

| Family | Primary Source | Transport & Mode | Freshness TTL | Missing / Offline Behavior | Notes |
|---|---|---|---|---|---|
| **JetKVM Native** | On-device ESP32-P4 state (`jetkvm_screen_activity.c`) | Local hardware state (HDMI sync, USB HID config, Ethernet/Wi-Fi link, WebRTC sessions, local MCP agent count) | Real-time | Unknown ports render `?`, missing HDMI signal renders `No Sig` (not unplugged cable), unconfigured USB renders `Unplug` / `USB-` | Distinguishes Wi-Fi vs Ethernet board variant at compile time (`JETKVM_BOARD_WIFI`) |
| **Mac mini** | `desk_hub.py` host probes (`psutil`, `sysctl`, MCP logs) | `POST /api/display/card` (`layout: pulse..mosaic`) | `30 s` | Renders `Offline` / `--` after TTL expiry | Merges local MCP session count with host telemetry |
| **OS Services Service 7 (USB fallback)** | `ipkvm-os-services` read-only host telemetry (`status`) | USB Service ID 7 (`pulse` every `15 s`, 60-sample history in RAM) | `45 s` | Yields while any external HTTP or MQTT card's TTL is fresh; omitted when Service 7 is disconnected | Zero-config fallback when Desk Hub is offline; also readable via MCP `host_status` (`View`) |
| **LAN MQTT Display Cards** | Home Assistant / LAN automation publishers | MQTT `<base>/<device_id>/display/card/set` and fleet `<base>/display/card/set` (QoS 0, non-retained) | Payload `ttl_sec` (`5..3600 s`) | Retained messages dropped; deferred during active KVM input | Preempts USB Service 7 fallback while within `ttl_sec` |
| **Display Card Mirror Cache** | Latest accepted card from USB Service 7, MQTT, or HTTP | `GET /api/display/card` (`View` role, PSRAM cache) | Reports `elapsed_sec` since ingest | Returns `{"available":false}` until first accepted card | Consumed by Command Center without creating MCP audit entries |
| **Unraid Homelab** | `desk_hub.py` -> Alexandria GraphQL / metrics collector | `POST /api/display/card` (`layout: array_bay..homelab_pulse`) | `45 s` | Renders `Offline` / `--` after TTL expiry | Triggers `JETKVM_DECK_EVENT_HOMELAB_DOWN` on rising `problem` edge |
| **Home Network** | `desk_hub.py` `probe_home_network()` (`HOME_NETWORK_METRICS_FILE`, Unraid Wi-Fi metrics, or non-stale Unraid LAN fallback) | `POST /api/display/card` (`layout: home_net_overview`, `home_net_bands`) | `45 s` | Preserves actual source file timestamp (`min(mtime, collected_at)`), omits absent numeric metrics (`None` -> `--`), renders `Offline / No telemetry` when unreachable | Records explicit `source` (`file`, `unraid_wifi`, `unraid_lan_fallback`) |
| **Bambu X2D** | `desk_hub.py` -> Bambuddy local API | `POST /api/display/card` (`layout: bambu_build_plate..bambu_job_ticket`) | `30 s` | Renders `Offline` / `--` after TTL expiry | Triggers `JETKVM_DECK_EVENT_BAMBU_DONE` / `JETKVM_DECK_EVENT_BAMBU_ALERT` on rising edges |
| **Meticulous Espresso** | `desk_hub.py` `probe_meticulous()` (`GET /api/v1/history/stats` + strictly read-only Engine.IO v4 `GET` polling) | `POST /api/display/card` (`layout: meticulous_machine..meticulous_glance`) | `15 s` active brew, `30 s` idle/heating | Clears `verified_ready` and shot completion flags on offline transition, renders `Machine unreachable` / `--` | Strictly observational: zero `42[...]` emissions and zero mutating HTTP calls |

## Meticulous Operational State Contract

| State | Trigger Condition | Verified Ready (`ready_confirmed`) | Shot History Plotted |
|---|---|---|---|
| `offline` | HTTP unreachable or `missing: true` | `false` | No |
| `idle` | Machine idle, outside 600 s post-shot retention | `false` | No |
| `heating` | Status `heating` or `water filling` | `false` | Warm-up ramp only |
| `ready` | Explicit machine status `click to start` and `not extracting` (never inferred from temperature alone) | `true` | Warm-up ramp only |
| `preinfusion` | `extracting: true` with preinfusion/bloom/fill stage | `false` | Live pressure/flow/weight |
| `brewing` | `extracting: true` (ramp, extraction, decline) | `false` | Live pressure/flow/weight |
| `finishing` | Status `retracting` (`target_reached` tracked separately from `shot_confirmed`) | `false` | Live pressure/flow/weight |
| `complete` | Status `finished` or `totalSavedShots` increment after active pull (retained 600 s for review) | `false` | Retained completed shot curve |
| `purging` | Status `purge` or `click to purge` | `false` | No |
| `error` | Fault/abort status or mid-pull abort before 50% target yield | `false` | Retained up to error |

## Companion Preview Honesty

- JetKVM Web UI (`DisplayDeckSetting.tsx`) and Command Center (`MiniDeckPreview`) label their miniature 240x240 previews explicitly as `Simulated preview` so simulated UI previews are never mistaken for live hardware framebuffer captures.
- Hardware button-strip geometry is verified from `components/jetkvm_screen/jetkvm_screen_buttons.c` (`STRIP_WIDTH = 26 px`, `STRIP_CLEAR = 34 px`). Companion docs (`jetkvm-desk-vision/AGENTS.md`) have been updated to match `26 px`.
