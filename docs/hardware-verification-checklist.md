# Hardware Verification Checklist (JetKVM Mini Bench)

No production devices were flashed and no OTA updates or live Meticulous control commands were executed during this implementation. All verification completed so far is host-side (ASan C unit tests, LVGL host renderer across 4 orientations, interactive two-button simulator, companion UI tests, and Docker ESP32-P4 firmware builds).

Run the following checklist on an authorized bench JetKVM Mini before shipping to production devices.

## 1. Pre-Flash & Boot Verification

- [ ] Build and flash bench firmware (`BOARD=wifi` and `BOARD=ethernet`) via approved bench procedure.
- [ ] Confirm clean boot on existing `deck_v1` NVS record (upgrade path): existing enabled dashboards (`0..21`) and order survive boot with `defaultTheme: classic`.
- [ ] Confirm `GET /api/status` and `getDisplayDeck` JSON-RPC return `revision`, `activeTheme`, `defaultTheme`, `themes`, `portBarStyle`, `traceRange`, and `enabledFamilies`.

## 2. Physical Two-Button Interaction (All 4 Orientations)

Repeat key gestures at `0`, `90`, `180`, and `270` degrees:

- [ ] **Wake from dark:** Let display sleep, press Bottom or Top once. Display wakes and consumes the press without switching dashboards or opening menus.
- [ ] **Manual cycle:** Tap Bottom repeatedly. Advances through enabled dashboards, wraps around, shows `1.4 s` `<Label> N/M` pill, pauses auto-switch for `30 s`.
- [ ] **Quick drawer:** Hold Bottom (`700 ms`, progress bar appears at `200 ms`). Drawer opens with cursor on `Theme` (`1/5`). Release is consumed (no accidental double activation).
- [ ] **Live Theme Picker:** Activate `Theme`. Tap Bottom to cycle all compatible themes while live telemetry remains latched. Confirm Tap Top and `15 s` idle timeout both cancel without writing NVS. Confirm Hold Bottom applies theme and survives reboot.
- [ ] **Reorder:** Activate `Move dashboard`. Tap Bottom to shift forward and wrap around. Confirm Tap Top or Hold Bottom drops and saves (`Saved slot N/M`), keeping the same dashboard active. Confirm `15 s` idle timeout discards uncommitted shifts.
- [ ] **Visibility & min-1 guard:** Hide a dashboard from Quick Drawer, verify next valid dashboard activates, restore it under `All dashboards`, and verify its previous theme is intact. Attempt to hide the last remaining dashboard and verify `Keep at least 1 view` blocks it.
- [ ] **Reset defaults:** Open `All dashboards` -> `Reset defaults`. Verify cursor defaults to `Keep current`. Confirming `Reset defaults` resets deck only and preserves Wi-Fi/Tailscale/auth.
- [ ] **Orientation & Brightness:** In `View options`, hold Bottom on `Orientation` and `Brightness`. Verify immediate smooth rotation/brightness change (zero 1-second freeze), accurate percentage scaling, and persistence across dim/wake and reboot.
- [ ] **Existing system safety:** Verify Tap Top opens System Menu, `Advanced -> Local Access` retains its `5 s` hold, `Advanced -> Reset Config` retains its `10 s` hold, and Wi-Fi Hotspot QR works on `BOARD=wifi`.

## 3. Live Telemetry & Meticulous Espresso (Strictly Read-Only)

- [ ] Point `desk_hub.py` at local read-only Meticulous endpoint (`METICULOUS_URL`). Confirm network capture shows only `GET /api/v1/history/stats` and Engine.IO v4 `GET` polling / `POST 40` / `POST 1` (zero `42[...]` control emissions).
- [ ] Observe machine heating (`Heating`), verified ready (`Ready to brew` only on `click to start`), extraction (`Preinfusion` -> `Brewing` -> `Finishing`), and completion (`Brew complete`, retained for review). Confirm status is legible from seated desk distance.
- [ ] Disconnect telemetry source and confirm stale/offline indicators (`DATA STALE`, `TELEMETRY OFFLINE`, `Machine unreachable`, `--`) appear without displaying fake zeroes.

## 4. Companion Sync & Multi-Device Isolation

- [ ] Open JetKVM Web UI (`DisplayDeckSetting`) and Command Center (`Mini Dashboard Deck & Themes`). Verify order, visibility, theme, and status strip edits sync to the Mini.
- [ ] Perform a physical edit on the Mini while Web UI / Command Center is open, then trigger a companion edit. Verify `-32009` conflict reloads the Mini's authoritative state.
- [ ] Configure two Minis with different themes and orders, reboot both, and confirm preferences remain independent.

## 5. Resource, Load & KVM Regression Gate

- [ ] Run `tools/combined_load/run.sh <bench>` (`short`) plus targeted `integration` / `e2e` tests while cycling dashboards, previewing themes, and streaming H.264 + USB HID over WebRTC.
- [ ] Confirm zero dropped frames, zero HID stalls, zero LVGL/heap corruption, and zero watchdog resets.
- [ ] Verify rollback to prior v1 firmware boots cleanly from `deck_v1` without NVS errors.
