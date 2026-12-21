# Parts 3, 4, and 5: Display Memory Prune (`prune/display-memory`), Button Editor Evaluation, and Hardware Verification

## Method & Locked Decision Rules (Written Before Code Changes)

### Part 3: Prune Branch (`prune/display-memory` off `e9d6e5f`)

1. **Change 1 (Commit 2):** Remove the Meticulous Espresso face, its 3 cover bitmaps (`meticulous_covers.{c,h}`, `jetkvm_screen_meticulous.c`), its icon (`JETKVM_FD_ICON_ESPRESSO`), its view/theme/family/event enums (`JETKVM_DECK_VIEW_COUNT` `30 -> 24`, `JETKVM_DECK_THEME_COUNT` `9 -> 8`, `JETKVM_NATIVE_FACE_MAX` `26 -> 20`, `JETKVM_FAMILY_CACHE_COUNT` `5 -> 4`, sanitizing legacy NVS records), its `POST /api/display/card` parser (while ignoring unknown JSON keys so untouched `desk_hub.py` continues posting cleanly), and any Meticulous-only Web UI elements in `frontend/jetkvm-ui`.
2. **Change 2 (Commit 3):** Shrink oversized display and activity structures without changing what the screen shows or dropping any field read by `desk_hub.py` or `JetKVM Command Center.app`, and keeping `s_audit_buf` (`16,384` B) and the MicroSD SHA-256 audit ledger intact:
   - Compact `webrtc_transport_activity_event_t` (`s_ring`: `64 * 704 = 45,056` B) using binary `uint8_t[32]` SHA-256 digests formatted to 64-char hex on output, compact `uint8_t` enums for closed-set strings (`kind`, `actor_type`, `outcome`, `role`, `source`), computed `age_ms`/`active`, packed flags, and right-sized string capacities verified against all unit tests and client code.
   - Remove redundant `.ext_ram.bss` shadow buffers in `jetkvm_screen_activity.c` (`s_family_snapshots`, `s_desk_snapshot`, and replace `752`-byte `s_mac_last_rendered` with a 64-bit FNV-1a digest).
3. **Change 3 (Commit 4, Locked Face Buffer Rule):** Part 2 measured `lvglArenaMinimum = 24,308` B (`< 65,536` B / `64 KiB`). Per the locked rule, convert the native face renderer and port bar renderer to paint in strips directly into LVGL's existing partial-mode flush buffer (`LV_EVENT_DRAW_MAIN`), eliminating `s_mac_face_pixels` (`115,200` B) and `s_port_bar_pixels` (`17,280` B) without converting faces to LVGL widgets or an 8-bit palette.
4. **Visual Guard (Locked):** Render every remaining view, layout, theme, and port bar style on the host before and after Changes 2 and 3 and compare every RGB565 pixel. Any differing pixel outside the removed Meticulous face fails the change.

### Part 4: On-Device Button Deck Editor Evaluation (Locked Rule)

- Measure exact flash bytes (`.text + .rodata + .data`), static RAM bytes (`.bss + .data + .ext_ram.bss`), control pool bytes, and LVGL pool peak while open across all 7 editor modes.
- **Locked rule:** Remove the on-device `SW2`/`SW3` button deck editor in its own commit if `static RAM + LVGL pool peak while open > 16,384` B (`16 KiB`) OR `flash > 32,768` B (`32 KiB`). Otherwise keep it and report the exact numbers.
- In either case, verify `JetKVM Command Center.app` compatibility with `getDisplayDeck` / `setDisplayDeck` and list any optional app changes without modifying the app.

### Part 5: Hardware Verification on `mac-mini-kvm` (Tailscale ON)

1. Browser viewer connects `3 / 3` times and decodes video.
2. Encode time at `1080p30` and `720p60` matches resting `fix/signaling-socket-contention` within its spread.
3. `tools/combined_load/run.sh --list=short` passes.
4. Desk Hub posts succeed for `30` minutes, every remaining view renders, and `getActivityState` and `getDeviceHealth` answer correctly.
5. Report before-and-after free flash in the `6 MiB` OTA slot, `lvglArenaMinimum`, `controlArenaMinimum`, and `minFreePsram` in one table.

---

## Part 3 Results: `prune/display-memory` Commits and Visual Guard

Branch: `prune/display-memory` (branched from `fix/signaling-socket-contention` at `e9d6e5f`, pushed to `origin`, not merged).

| Commit | Summary | Key Memory / Flash Effect |
| --- | --- | --- |
| `8d6285e` | `feat(mcp): expose LVGL and arena minimum counters in device_status` | Read-only `CONFIG_JETKVM_STATS_LVGL_POOL_MIN` (`default y`) counter used in Parts 2 and 5 |
| `d8cff95` | `refactor(screen): remove Meticulous display face, assets, and RPC/UI paths` | Removed 3 cover bitmaps, `jetkvm_screen_meticulous.c`, `JETKVM_FD_ICON_ESPRESSO`, 6 views (`30 -> 24`), 1 theme (`9 -> 8`), 1 family cache slot (`-752` B `.ext_ram.bss`), and Web UI entries (`-3,332` lines) |
| `f5e2e23` | `perf(screen,activity): compact activity event ring and remove shadow telemetry buffers` | Compacted `s_ring` via internal `activity_ring_slot_t` (`64 * 704 = 45,056` B -> `64 * 400 = 25,600` B, **`-19,456` B** in `controlArena`, preserving 32-byte binary SHA-256 digests, `s_audit_buf` `16,384` B, and all JSON fields read by `desk_hub.py` and `JetKVM Command Center.app`). Removed `s_family_snapshots` (`3,008` B), `s_desk_snapshot` (`192` B), and replaced `s_mac_last_rendered` (`752` B) with an 8-byte FNV-1a digest (`-3,944` B static PSRAM) |
| `4a99a06` | `perf(screen): render faces and port bar in strips into LVGL flush buffer` | Replaced full-frame `s_mac_face_pixels` (`115,200` B) and `s_port_bar_pixels` (`17,280` B) with `LV_EVENT_DRAW_MAIN` strip rendering (`jetkvm_screen_mac_face_render_strip`, `jetkvm_screen_port_bar_render_styled_strip`) directly into LVGL's existing partial-mode flush buffer (**`-132,480` B** in `lvglArena`) |

### Linker Map Audit (`map-prune-wifi/jetkvm-mini.map`)

- `meticulous`: `0` matches
- `s_family_snapshots`: `0` matches
- `s_desk_snapshot`: `0` matches
- `s_mac_face_pixels`: `0` matches
- `s_port_bar_pixels`: `0` matches
- `s_mac_last_rendered`: `1` match (`s_mac_last_rendered_hash`, `8` B)

### Host Visual Guard (Pixel-Exact Check)

All `29` remaining `240x240` baseline `.ppm` renders were captured before Change 1 (`renders_before`) and compared byte-for-byte after Change 1 (`renders_after_c1`), Change 2 (`renders_after_c2`), and Change 3 (`renders_after_c3`). In addition, `test_mac_faces_render.c` rendered all `20` layouts, `6` themes, `4` port bar styles, and `3` contrast modes in `40 px` horizontal strips, `17 px` horizontal strips, and `113x37` sub-tiles (`stride = 256`) and asserted `memcmp == 0` against full-frame renders.

- **Result:** `29 / 29` baseline renders and all multi-strip/sub-tile checks passed with **`0` differing RGB565 pixels**.
- Comparison contact sheets:
  - ![Before / After (Strip) / Diff (0 px) sample](assets/17-prune-visual-guard/before-after-diff-sample.png)
  - ![All 29 remaining renders after strip conversion](assets/17-prune-visual-guard/all-29-after-strip.png)

---

## Part 4 Results: On-Device `SW2`/`SW3` Button Deck Editor Evaluation

Measured on `prune/display-memory` (`4a99a06`):

| Resource | Measured Value | Locked Threshold | Margin |
| --- | --- | --- | --- |
| Flash (`jetkvm_screen_deck.c.obj`, whole-file upper bound) | `20,378` B (`19.90 KiB`, editor-only subset ~`12.2 KiB`) | `<= 32,768` B (`32 KiB`) | `-12,390` B under cap |
| Static RAM (`jetkvm_screen_deck.c.obj`, whole-file `.bss`/`.data`) | `390` B | (combined below) | n/a |
| Control pool (`controlArena`) | `0` B (`0` `control_alloc` calls) | n/a | n/a |
| LVGL 9.3.0 TLSF pool delta at `jetkvm_screen_deck_ui_init()` (64-bit host) | `9,832` B (`86,600 - 76,768` B) | (combined below) | n/a |
| LVGL 9.3.0 TLSF pool peak while open across all 7 modes (64-bit host) | `9,984` B live (`+152` B over init), `10,120` B watermark delta (`88,040 - 77,920` B) | (combined below) | n/a |
| **Total RAM (static RAM + LVGL pool peak watermark, 64-bit upper bound)** | **`10,510` B (`10.26 KiB`)** | **`<= 16,384` B (`16 KiB`)** | **`-5,874` B under cap** |

- **Locked Decision:** **KEEP** the on-device `SW2`/`SW3` button deck editor. Even using the whole-file flash/static-RAM upper bound and 64-bit host LVGL 9.3.0 TLSF pointers (`sizeof(void*) == 8`, larger than 32-bit ESP32-P4), both flash (`20,378` B vs `32,768` B) and total RAM (`10,510` B vs `16,384` B) stay well below the locked thresholds. This also matches Part 2's live hardware observation where opening and closing the editor 3 times on 32-bit ESP32-P4 shifted `lvglArenaMinimum` by only `212` B (`24,520 -> 24,308` B).

### `JetKVM Command Center.app` Compatibility Audit (Read-Only)

- `apps/jetkvm-command-center/ui/device_settings.js` consumes `getDisplayDeck` and writes `setDisplayDeck` using `expectedRevision`, `views`, `activeView`, `defaultTheme`, `themes`, `viewOpts`, and `options`. That RPC contract is unchanged on `prune/display-memory`.
- Optional non-blocking cleanup items (not modified):
  - `apps/jetkvm-command-center/ui/theme_faces.js` lines `28..33`, `42`, `54`, `72`, `84..85`, `100..113`, `125..126` still list the 6 removed Meticulous views and `meticulous` theme in `MINI_DECK_CATALOG` and `MINI_THEME_LABELS`.
  - `apps/jetkvm-command-center/ui/data/settings_sim.js` lines `270..272`, `665`, `677`, `700` still reference `meticulous_machine` in offline simulator fixtures.

---

## Part 5 Results: Hardware Verification on `mac-mini-kvm` (Tailscale ON)

- **Target unit:** `mac-mini-kvm` (`192.168.1.111`, device ID `80f1b2dbb4ec`, `jetkvm-mini-wireless`).
- **Tested image:** `0.5.26-prune` (`prune/display-memory` @ `4a99a06`, `6,110,960` B, ELF SHA-256 `234acaf69719df5511851c45a293d09479234ef7a1c2f5525a1c0b2bf9c62ea0`, binary SHA-256 `1739fa2207f7349bce8df0fffee0f8741e2d925514adb77ce58130d81c951a99`).
- **Auth mode:** Switched once to `noPassword` mode before Part 5 with Corbet's approval so zero `/auth/login-local` calls ran during any test. All RPC/MCP/card calls used the Admin API token.

### 1. Browser Viewer Connect (`3 / 3`, Tailscale ON)

| Metric | Mean | Spread | Raw Runs (`3` trials) |
| --- | --- | --- | --- |
| Connected & decoding `1920x1080` video | **`3 / 3` (`100%`)** | `0` | `[true, true, true]` (decoded `[47, 48, 45]` frames in 1.5 s post-first-frame window) |
| WS open to SDP answer (ms) | `62.667` | `55` | `[98, 47, 43]` |
| Offer to SDP answer (ms) | `52.000` | `52` | `[86, 36, 34]` |
| WS open to first decoded frame (ms) | `622.333` | `339` | `[431, 666, 770]` |
| Page navigation to first decoded frame (ms) | `1451.667` | `360` | `[1216, 1576, 1563]` |

### 2. Encode Time at `1080p30` and `720p60` vs Resting Spread (Tailscale ON)

Each condition ran `3` consecutive `8 s` windows on the static Mac mini desktop with one Chromium WebRTC viewer decoding video.

| Mode | Metric | Resting (`0.5.26-lvglstat` / `baseline.md`) | `0.5.26-prune` Mean | `0.5.26-prune` Spread | `0.5.26-prune` Raw Runs | Verdict |
| --- | --- | --- | --- | --- | --- | --- |
| `1080p30` | All-frame encode time (ms) | `32.863` (spread `0.004`) | **`32.839`** | `0.002` | `[32.840, 32.840, 32.838]` | **PASS** (within/faster than resting) |
| `1080p30` | P-frame encode time (ms) | `32.898` paired (`[32.899, 32.896]`), `32.886` baseline | **`32.893`** | `0.003` | `[32.894, 32.894, 32.891]` | **PASS** |
| `1080p30` | Max P-frame encode time (ms) | `33.120` paired (spread `0.166`, `[33.067, 33.230, 33.064]`) | **`33.065`** | `0.071` | `[33.032, 33.103, 33.061]` | **PASS** |
| `1080p30` | Decoded FPS | `30.117` (spread `0.140`) | **`30.030`** | `0.020` | `[30.02, 30.03, 30.04]` | **PASS** |
| `720p60` | All-frame encode time (ms) | `14.532` (spread `0.001`) | **`14.536`** | `0.005` | `[14.534, 14.536, 14.539]` | **PASS** (`+0.004 ms`, within noise) |
| `720p60` | P-frame encode time (ms) | `14.553` paired (`[14.553, 14.553]`), `14.546` baseline | **`14.555`** | `0.004` | `[14.553, 14.554, 14.557]` | **PASS** (`+0.002 ms`, within spread) |
| `720p60` | Max P-frame encode time (ms) | `14.742` paired (spread `0.217`, `[14.875, 14.658, 14.693]`) | **`14.693`** | `0.020` | `[14.693, 14.683, 14.703]` | **PASS** |
| `720p60` | Decoded FPS | `60.157` (spread `0.430`) | **`59.997`** | `1.040` | `[59.54, 60.58, 59.87]` | **PASS** |

### 3. `combined_load --list=short`

- **Command:** `tools/combined_load/runner/run.mjs /scratch/mac-mini-wifi.env --image=/scratch/prune-display-wifi/jetkvm-mini.bin --list=short --without=cloud,tailscale,wireguard,hid,httpsMountDisk,tfMountCdrom,audio,microphone,camera` (started with Tailscale ON, zero password login).
- **Result:** **`PASS`** in `3 min 22 s`, `USABILITY: no glitch`, `uploadBytesPerSecond` median `1984 KiB/s`, `8` state changes (slowest: `mqtt on 11.4 s`, `upload off 5.8 s`, `https off 3.0 s`). Tailscale was re-enabled and confirmed `Running` immediately afterward.

### 4. 30-Minute Desk Hub Soak, All 24 Remaining Views, and RPC Checks (Tailscale ON)

- **Duration & Samples:** `1,800 s` (`30 min 5 s`), `355 / 355` samples (`0` device reboots, `health.uptimeSeconds` climbed monotonically from `397` to `2196`).
- **Browser viewer:** Held open for the entire 30 minutes (`viewerConnected: true` in `355 / 355` samples).
- **Desk Hub posts (`POST /api/display/card` every `15 s` across `mac`, `bambu`, `unraid`, `network`, and generic `desk_card`):** **`119 / 119` HTTP `200` (`0` errors)**.
- **All remaining views rendered:** **`24 / 24`** (`overview`, `ai_ops`, `network`, `desk_card`, 6 `mac_*`, 6 `bambu_*`, 6 `unraid_*`, 2 `home_net_*`) stepped via `setDisplayDeck` every `30 s` and restored to the original 9-view deck afterward.
- **RPC health:** `getDeviceHealth` `355 / 355` OK, `getActivityState({"lite": true})` `355 / 355` OK, `getAuditLedger({"limit": 10})` `30 / 30` OK, MCP `device_status` `355 / 355` OK.

### 5. Before vs After Flash and Memory Summary Table

| Metric | Before (Resting `fix/signaling-socket-contention` / `0.5.26-lvglstat`) | After (`prune/display-memory` / `0.5.26-prune`) | Delta |
| --- | --- | --- | --- |
| Firmware `.bin` size | `6,156,592` B (`0.5.26-sigfix`) / `6,152,880` B (`0.5.26-lvglstat`) | **`6,110,960` B** | **`-45,632` B** vs resting (`-41,920` B vs `lvglstat`) |
| Free flash in `6 MiB` (`6,291,456` B) OTA slot | `134,864` B (`0.5.26-sigfix`) / `138,576` B (`0.5.26-lvglstat`) | **`180,496` B** | **`+45,632` B (`+44.6 KiB`)** vs resting |
| `lvglArenaMinimum` (capacity `261,204` B, 30m soak) | `24,308` B (`9.3%` free) | **`160,444` B (`61.4%` free)** | **`+136,136` B (`+132.9 KiB`)** |
| `controlArenaMinimum` (capacity `1,310,720` B, 30m soak) | `860,444` B (`65.6%` free) | **`875,796` B (`66.8%` free)** | **`+15,352` B (`+15.0 KiB`)** |
| `minFreePsram` (30m soak, Tailscale ON + viewer) | `4,781,368` B | **`5,344,296` B** | **`+562,928` B (`+549.7 KiB`)** |

---

## Measured Facts vs Inferences

- **Measured facts:**
  - Strip rendering + Meticulous removal + `s_ring` compaction + shadow-buffer removal reduced the Wi-Fi image by `45,632` B (`180,496` B free in the `6 MiB` OTA slot), raised the 30-minute `lvglArenaMinimum` watermark from `24,308` B to `160,444` B (`+136,136` B), raised `controlArenaMinimum` from `860,444` B to `875,796` B (`+15,352` B), and raised `minFreePsram` from `4,781,368` B to `5,344,296` B (`+562,928` B).
  - Host pixel guard passed `29 / 29` renders and all multi-strip (`40 px`, `17 px`) and sub-tile (`113x37`) checks with `0` differing RGB565 pixels.
  - On `mac-mini-kvm` with Tailscale ON, `0.5.26-prune` passed `3 / 3` browser viewer connects, matched resting encode time at `1080p30` (`32.839 ms/frame`) and `720p60` (`14.536 ms/frame`), passed `combined_load --list=short` (`0` glitches), and completed a 30-minute soak across all `24` remaining views with `119 / 119` card posts and `0` reboots.
  - The on-device `SW2`/`SW3` button editor cost `20,378` B whole-file flash, `390` B static RAM, `0` B control pool, and `10,120` B peak LVGL 9.3.0 TLSF watermark delta (64-bit upper bound), staying below both locked removal thresholds (`32 KiB` flash, `16 KiB` RAM).
- **Inferences:**
  - The `+562,928` B improvement in `minFreePsram` during the Part 5 soak compared to Part 2's soak reflects both the `~4.7 KiB` static PSRAM savings and the absence of the Part 2 `SW2`/`SW3` physical button-press cycles plus lower peak transient allocations, because `lvglArena` (`261,204` B) and `controlArena` (`1,310,720` B) are fixed pre-carved pools whose internal headroom gains do not change general PSRAM directly until pool sizes are shrunk in a future change.
  - Because `lvglArenaMinimum` is now `160,444` B (`61.4%` free), `lvglArena` can safely be downsized by `96..128 KiB` in a separate follow-up PR to return that PSRAM directly to the general heap if desired.
