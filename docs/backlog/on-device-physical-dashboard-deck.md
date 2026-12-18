# Backlog Spec: On-Device Two-Button Physical Dashboard Deck Customization

Status: Core deck shipped in #21 and #22 (activity auto-switch in flight on feat/activity-auto-switch-deck). Post-audit hardening tracked in [audit-remediation-2026-12-18.md](audit-remediation-2026-12-18.md) (AUD-05, AUD-08, AUD-09).
Target components: `components/jetkvm_screen`, `components/webrtc_transport/api_http.c`, `apps/jetkvm-command-center`, `Corb3t/jetkvm-desk-vision`

## User Story

As a user interacting with the JetKVM Mini's physical `240x240` display and cycling through dashboards, I want to edit, show, re-organize, and hide dashboards using only the two physical buttons so I can customize my rotation directly at the device without touching the host computer.

## Problem and Design Position

Today `Tap Bottom` (`SW2`) on `home_screen` calls `jetkvm_screen_activity_cycle_view_mode()`, which steps through a hard-coded 9-view loop (`6` faces in the current telemetry family plus `Overview -> AI Ops -> Network -> Desk Hub`). Users cannot hide noisy faces, cannot reorder favorite views to the top of the loop, cannot mix families (such as `Unraid Array Bay` + `Bambu Build Plate` + `Overview`) in one rotation, and lose local layout overrides across reboots or remote pushes.

**Position:** Use a **Flat Deck + Quick Context Drawer** driven by `Hold Bottom (700 ms)` on any dashboard, backed by a 48-byte NVS `deck_v1` record, a 3-family PSRAM telemetry cache, and a monotonic `deckRevision` sync contract. Avoid deep nested menu trees because two buttons (`Top` = Back/Done, `Bottom` = Next/Cycle + `700 ms Hold` = Action) have no dedicated Up button.

Confidence: High. `jetkvm_screen_buttons.c` already implements `700 ms` hold detection (`HOLD_MS = 700`, `HOLD_SHOW_MS = 200`), rotation-aware `BUTTON_TOP` / `BUTTON_BOTTOM` mapping across `0/90/180/270` degrees, dark-screen wake suppression (`press_used = true`), and an animated `3 px` hold-progress track in the `26 px` button pillar. `Hold Bottom` on `home_screen` is currently unbound.

## 1. Two-Button Interaction Model

### Daily Navigation (Unchanged)

| Screen State | `Tap Top` (`SW3`) | `Hold Top (700 ms)` | `Tap Bottom` (`SW2`) | `Hold Bottom (700 ms)` |
| --- | --- | --- | --- | --- |
| Any active dashboard (`home_screen`) | Open `Menu` | Unused (reserved) | Next enabled view in Deck (`1..N`) | Open **Deck Quick Drawer** for current view |
| `Menu` -> `Dashboards` (secondary entry) | Back to `home_screen` | Unused | Move focus down | Open **All Views Checklist** |

### Mode A: Deck Quick Drawer (Overlay on Current Dashboard)

Triggered by `Hold Bottom (700 ms)` on any visible dashboard (the existing pillar hold-bar fills from `200 ms` to `700 ms` to confirm the gesture). Renders a high-contrast 4-row sheet (`202x184` clear of the `26 px` button pillar) with `Top = Done` and `Bottom = Next / Hold`:

1. **`Hide this view`** (disabled with `Last visible` badge when `enabled_count == 1`):
   - `Hold Bottom` removes the active view from the Deck, switches immediately to the next enabled view, shows a `1.5 s` confirmation pill (`Hidden · N in deck`), and schedules an NVS save.
2. **`Move position (slot k of N)`** (hidden when `enabled_count < 2`):
   - `Hold Bottom` enters **Grab & Shift Mode** right on the live dashboard preview.
3. **`Edit view options`**:
   - `Hold Bottom` opens the 4-row **View Options Sheet**.
4. **`All dashboards (N shown)`**:
   - `Hold Bottom` opens the **All Views Checklist** (`22` total views: `4` built-in + `6` Mac + `6` Unraid + `6` Bambu).

Auto-exit: `15 s` of button inactivity closes any drawer/editor and returns cleanly to the active dashboard.

### Mode B: Grab & Shift Reorder Mode

- Visual state: Active dashboard stays live on screen with a crisp `2 px` cyan frame and top pill `MOVE  Slot k/N  (Top = Drop)`.
- `Tap Bottom`: Shifts the grabbed dashboard forward one slot (`k -> (k % N) + 1`), swapping with its neighbor and flashing the new slot index (`Slot 3/4 -> Slot 4/4 -> Slot 1/4`).
- `Tap Top` or `Hold Bottom`: Drops the dashboard at the current slot, increments `deck_revision`, commits to NVS, and removes the frame.

### Mode C: Per-Dashboard Edit Options Sheet

Zero text entry. Four compact enum rows (`Tap Bottom` steps row `1..4`, `Hold Bottom` cycles the focused value inline, `Tap Top` returns):

1. **`Port Bar`**: `Auto` (show on link issue or active KVM session) | `Always` | `Hidden` (applies per-view or deck-wide).
2. **`Auto-Cycle`**: `Off` | `10 s` | `30 s` | `60 s` (automatically pauses whenever `kvm_busy`, `viewer_streaming`, or backlight `brightness == 0`).
3. **`Trace Scale`**: `60s Rolling` | `Peak Emphasis` (controls history sparkline scaling on native faces).
4. **`Contrast`**: `Standard` | `High Contrast` | `Night Low-Glare`.

### Mode D: All Views Checklist (`Show / Hide`)

- Flat scrollable 5-row viewport ordered with live-populated telemetry families first (`Active Deck (N)`, then hidden views grouped by `Built-in`, `Unraid`, `Mac`, `Bambu`, plus a final `Reset Default Deck` row).
- Each row shows `[✓] #2 Array Bay` (if enabled, with its Deck slot number) or `[ ] Airwaves` (if hidden, with a live-data dot when telemetry for that family is fresh in PSRAM).
- `Tap Bottom` advances focus (wrapping at end).
- `Hold Bottom` toggles `[✓]` / `[ ]`. Newly enabled views append to slot `N + 1` (and can immediately be reordered via Grab & Shift). Toggling `[✓] -> [ ]` is refused if `enabled_count == 1`.
- `Tap Top` commits changes to NVS and returns to the active dashboard.

## 2. Firmware Architecture and Memory Budget

### Canonical View IDs (`uint8_t`, `0..21`)

- `0..3`: Built-in views (`0 = Overview`, `1 = AI Ops`, `2 = Network`, `3 = Classic Desk Card`)
- `4..9`: Mac native faces (`Pulse`, `Twin Dials`, `Channels`, `Traffic`, `Agent Watch`, `Mosaic`)
- `10..15`: Bambu X2D native faces (`Build Plate`, `Time Dial`, `Thermals`, `Spool Rack`, `Layer Stack`, `Job Ticket`)
- `16..21`: Unraid Homelab native faces (`Array Bay`, `Container Wall`, `Airwaves`, `Load Rings`, `Topology`, `Strip Chart`)

### Cross-Family PSRAM Telemetry Cache

Replace the single `s_mac_card` union slot in `components/jetkvm_screen/jetkvm_screen_activity.c` with a 3-family PSRAM array:

```c
typedef enum {
    JETKVM_FACE_FAMILY_MAC = 0,
    JETKVM_FACE_FAMILY_BAMBU = 1,
    JETKVM_FACE_FAMILY_UNRAID = 2,
    JETKVM_FACE_FAMILY_COUNT = 3,
} jetkvm_face_family_t;

static EXT_RAM_BSS_ATTR jetkvm_screen_mac_telemetry_t s_family_cards[JETKVM_FACE_FAMILY_COUNT];
```

Memory cost: `2 x sizeof(jetkvm_screen_mac_telemetry_t)` (~`1.2 KiB`) in external PSRAM (`.ext_ram.bss`), `0 B` in internal DIRAM, and `0` extra framebuffers (reuses `s_mac_face_pixels` `115,200 B` and `s_port_bar_pixels` `17,280 B`). This allows a single Mini's physical Deck to mix Unraid, Bambu, Mac, and built-in views with instant local switching.

### NVS Persistence Schema (`48 B`)

Stored in NVS namespace `"jk_screen"`, key `"deck_v1"`:

```c
#define JETKVM_DECK_MAGIC 0x4A4B4431UL /* "JKD1" */
#define JETKVM_DECK_MAX_VIEWS 22U

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t version;
    uint8_t active_slot;
    uint8_t count;
    uint8_t auto_cycle_sec;
    uint8_t port_bar_mode;
    uint8_t contrast_mode;
    uint8_t trace_scale_mode;
    uint8_t reserved;
    uint32_t deck_revision;
    uint32_t enabled_mask;
    uint8_t order[JETKVM_DECK_MAX_VIEWS];
    uint16_t pad;
    uint32_t crc32;
} jetkvm_screen_deck_nvs_t;
```

Flash wear protection: NVS writes occur only when closing the Deck Quick Drawer / Checklist (if dirty) or after a `3,000 ms` debounce timer following Grab & Shift drop, never on every raw button tap.

## 3. Two-Way Sync with `desk-hub` and `JetKVM Command Center`

1. **Device edits win over background telemetry pushes**:
   - Background telemetry pushes (`POST /api/display/card` with `"activate": false` or `X-Display-Activate: 0`) update `s_family_cards[family]` in PSRAM and mark the active view dirty if its family matches, **without** changing `active_slot`, `enabled_mask`, or `order[]`.
   - `POST /api/display/card` responses include `"deckRevision": <u32>`, `"activeView": "<slug>"`, and `"enabledFamilies": ["unraid","bambu"]` so `desk-hub` automatically pushes telemetry for whichever families are enabled in the Mini's physical Deck.
2. **RPC inspection and Studio sync**:
   - Add `getDisplayDeck` (View role+) and `setDisplayDeck` (Control/Admin role) to `/api/rpc`.
   - `setDisplayDeck` accepts an optional `expectedRevision` (`409 Conflict` on mismatch unless `force: true`) so `JetKVM Command Center` Widget Studio reflects physical button edits in real time and never silently clobbers an on-device layout customization.
3. **KVM preemption compliance**:
   - Physical button events run entirely on `jetkvm_screen` (Core 0, priority 3) using static LVGL widgets in the existing LVGL PSRAM arena.
   - Auto-cycle and background telemetry renders remain 100% suspended during `kvm_busy`, while local physical button presses render immediately because a person is physically standing at the Mini pressing `SW2`/`SW3`.

## 4. Verification Plan

1. **Host renderer & state-machine unit tests (`components/jetkvm_screen/tests/`)**:
   - Verify `deck_v1` CRC validation, corrupt-blob fallback to default deck, `min 1 visible` hide guard, wrap-around Grab & Shift reordering, cross-family switching (`unraid_array_bay -> bambu_build_plate -> overview`), `15 s` idle drawer close, and `0/90/180/270` degree button-role mapping under Linux ASan.
   - Render `240x240` PNG snapshots of Modes A, B, C, and D via `host_renderer` and verify zero text clipping against the `26 px` button pillar.
2. **API & sync tests (`components/webrtc_transport/tests/`)**:
   - Verify `activate: false` updates PSRAM family telemetry without mutating `active_slot` or `order[]`, and verify `setDisplayDeck` `expectedRevision` conflict handling.
3. **Hardware & Command Center gates**:
   - Verify `build.sh --check`, `lh a11y`, `ux_probe.py`, and `jobs.py` after adding the Deck order/visibility chips to `JetKVM Command Center` Widget Studio.
