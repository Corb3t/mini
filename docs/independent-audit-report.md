# Independent Review, Audit, and Resource Report

## 1. Before-and-After Firmware Resource Measurements

Measured via Docker ESP-IDF v6.0.2 (`idf.py -B /build size`, `idf.py -B /build size-components`, and `stat -c "%s" /build/jetkvm-mini.bin`) against `origin/main` baseline (`f9d0976`).

### `BOARD=wifi` (6 MiB `ota_0` partition = `6,291,456 B`)

| Metric | Baseline (`f9d0976`) | After Implementation | Delta | Budget / Status |
|---|---:|---:|---:|---|
| `jetkvm-mini.bin` | `6,058,992 B` | `6,146,256 B` | `+87,264 B` (`+85.2 KiB`) | `141.8 KiB` free in `ota_0` (target `>= 130 KiB`: PASS) |
| DIRAM (Internal SRAM) | `382,735 B` | `382,967 B` | `+232 B` | `+0.23 KiB` (target `<= 2 KiB`: PASS) |
| External PSRAM `.bss` | `390,940 B` | `398,748 B` | `+7,808 B` (`+7.6 KiB`) | `0.59%` of 64 MiB PSRAM (5-family cache + preview latch) |
| `libjetkvm_screen.a` total | `412,589 B` | `491,752 B` | `+79,163 B` (`+77.3 KiB`) | Includes `28.5 KiB` indexed RGB565 Meticulous covers (`.rodata`, 0 B RAM) |

### `BOARD=ethernet` (6 MiB `ota_0` partition = `6,291,456 B`)

| Metric | After Implementation | Free / Margin |
|---|---:|---|
| `jetkvm-mini.bin` | `5,042,176 B` (`0x4cf000`) | `1,249,280 B` (`1,220 KiB` / `20%`) free in `ota_0` |
| DIRAM (Internal SRAM) | `380,561 B` | `274,799 B` (`41.9%`) remaining |
| External PSRAM `.bss` | `395,700 B` | `0.59%` of 64 MiB PSRAM |
| `libjetkvm_screen.a` total | `520,763 B` | `3,230 B` DIRAM, `375,233 B` Flash, `142,300 B` PSRAM |

## 2. Independent Review & Remediation Summary

Three independent read-only `second-opinion` agents audited the implementation from fresh context across all five required perspectives:

- **Agent `6ffdcd62-cc1b-4554-bbe2-9142e3f632b4`** — Embedded Firmware Engineering & Persistence (Perspective 1)
- **Agent `59084450-3a3b-48e0-b2d0-10c204eeb9d6`** — Two-Button Interaction Design & Visual Design (Perspectives 2 & 3, reviewing code + native `1x` & `2x` contact sheets)
- **Agent `adb3f607-7509-40cc-92b6-797ed8821578`** — Data Integrity, Integration & Companion Compatibility (Perspectives 4 & 5)

All Critical and High findings and all confirmed Medium/Low findings were remediated and re-verified.

### Perspective 1: Embedded Firmware Engineering & Persistence (`6ffdcd62-cc1b-4554-bbe2-9142e3f632b4`)

| # | Severity | Area & File | Finding | Remediation & Verification |
|---:|---|---|---|---|
| 1 | **Critical** | `jetkvm_screen_deck.c`, `jetkvm_screen_activity.c`, `api_http.c` | `jetkvm_screen_deck_trigger_event()` called LVGL `deck_show_toast()` directly from `httpd` task without LVGL ownership, plus unsynchronized 64-bit `s_toast_until_ms` reads | **Fixed:** Queued event toasts in `s_pending_toast_msg` under `deck_lock()`, drained exclusively in `jetkvm_screen_deck_tick()` on `screen_task` (gated on `!kvm_busy && !viewer_streaming`), and made `s_toast_until_ms` atomic. Verified by ASan unit test in `test_jetkvm_screen_deck.c`. |
| 2 | **High** | `jetkvm_screen.c`, `local_display_settings.{h,c}` | `deck_cycle_hw_rotation()` called `screen_display_rotation()` while `screen_task` held non-recursive `preview_mutex`, causing 1000 ms timeout deadlock and NVS bypass | **Fixed:** Added `local_display_set_rotation()` and atomic `s_pending_deck_rotation` drained in `screen_task` right after `local_display_tick()` before taking `preview_mutex`. Compiled cleanly for both boards. |
| 3 | **High** | `jetkvm_screen.c`, `local_display_settings.{h,c}` | `deck_get_hw_brightness()` / `deck_cycle_hw_brightness()` mixed `0..255` raw PWM with `0..100%` UI scale and bypassed NVS `"settings"` | **Fixed:** Added `local_display_set_max_brightness()`, accurate `0..100%` <-> `0..255` rounding, and atomic `s_pending_deck_brightness` drained before `preview_mutex`. |
| 4 | **Medium** | `jetkvm_screen_activity.c` | Unsynchronized `s_themed_native_active` across tasks and `s_public_fullbleed` overwrite on `set_desk_card()` / `MAC_FACE_NONE` / `set_view_mode()` | **Fixed:** Made `s_themed_native_active` atomic, preserved it in `s_public_fullbleed` updates, and cleared it in `jetkvm_screen_activity_set_view_mode()`. |
| 5 | **Medium** | `jetkvm_screen_deck.c` | `activeView`-only `setDisplayDeck` bumped `deck_revision` in RAM without scheduling NVS save | **Fixed:** Incremented `deck_revision` only when `persist_changed && s_deck.customized != 0U`. Verified in `test_jetkvm_screen_deck.c`. |
| 6 | **Medium** | `jetkvm_screen_activity.c` | Deferred switch under `kvm_busy` unhid `s_mac_face_img` before rendering | **Fixed:** Deferred `update_view_visibility()` in `on_deck_view_synced()` when `!immediate && s_pending_layout_switch`. |
| 7 | **Medium** | `jetkvm_screen_deck.c` | Single `(s_last_event_bit, s_last_event_ms)` allowed alternating events to bypass 30 s cooldown; remote auto-switch ignored `manual_dwell` | **Fixed:** Replaced with per-bit `s_last_event_ms[8]` and added `manual_dwell` check to `on_remote_native()` / `on_remote_desk_card()`. Verified in `test_jetkvm_screen_deck.c`. |
| 8 | **Medium** | `api_http.c` | `clamp_tenths_u16()` and Meticulous/Network parsers lacked NaN and upper-bound clamps | **Fixed:** NaN-safe `!(v > 0.0)` / `!(t10 < 65000.0)` checks and explicit upper bounds for `clients_*`, `aps_*`, `heat_eta_sec`, `fill_u16_positive_series()`, and history arrays. |
| 9 | **Medium** | `jetkvm_screen_themes.c`, `jetkvm_screen_activity.c` | `downsample_u8`/`u16` lacked `JETKVM_MAC_HIST_LEN` clamp; themed native/offline faces displayed `ETH` on Wi-Fi and zeroes when offline | **Fixed:** Clamped `n <= JETKVM_MAC_HIST_LEN`, gated Wi-Fi vs Ethernet via `JETKVM_BOARD_WIFI`, and rendered `--`/`?` for offline/unknown states. |
| 10 | **Low** | `jetkvm_screen_deck.c`, `jetkvm_screen_mac_faces.c`, `jetkvm_screen_activity.c` | New edits collapsed NVS retry backoff; Desk Card status strip passed `age_sec = 0`; `port_bar_render_styled()` ignored `contrast_mode` | **Fixed:** Preserved `max(s_nvs_due_ms, due)` during active failure backoff, passed real `desk_age`, and applied `jetkvm_fd_apply_contrast()` on status strips. |

### Perspectives 2 & 3: Two-Button Interaction Design & Visual Design (`59084450-3a3b-48e0-b2d0-10c204eeb9d6`)

| # | Severity | Area & File | Finding | Remediation & Verification |
|---:|---|---|---|---|
| 1 | **High** | `jetkvm_screen_deck.c`, `jetkvm_screen_buttons.c` | `REORDER` hid `hold_hint` (`OK`) and committed uncommitted shifts on 15 s idle timeout | **Fixed:** Preserved explicit spec `Tap Top or Hold Bottom drops and exits`, restored `hold_hint = LV_SYMBOL_OK` in `REORDER`, and snapshotted order so 15 s idle timeout restores pre-reorder state. |
| 2 | **High** | `jetkvm_screen_activity.c` | Status strip collided with live `REORDER` frame and `THEME` preview | **Fixed:** Suppressed `port_bar` while `REORDER` or `THEME` overlay is active. Verified in regenerated `contact-sheet-strips-and-ux-2x.png`. |
| 3 | **High** | `jetkvm_screen_buttons.c` | `HOLD_HINT_Y = 219` crowded `BOTTOM_ICON_Y = 202` | **Fixed:** Bumped `HOLD_HINT_Y` to `222` in `buttons.c` without altering `jetkvm_screen_orientation.c` contract (`test_jetkvm_screen_orientation.c` passes). |
| 4 | **High** | `jetkvm_screen_deck.{h,c}` | Opening `QUICK` during a transient view left transient canvas behind modal; remote `apply_update()` did not clear `s_theme_preview_active`; `effective_theme()` lacked `preview_view` check | **Fixed:** Added `preview_view` to snapshot, checked `view_id == snap->preview_view`, cleared `s_theme_preview_active` on mutating remote updates, and synced active view when clearing transient view in `hold_bottom()`. Verified in `test_jetkvm_screen_deck.c`. |
| 5 | **High** | `jetkvm_screen_deck.c` | Theme Picker hint truncated (`Top:Cancel Tap:Next Hol...`) and clipped `p`/`y` descenders | **Fixed:** Shortened all hints to fit `<= 170 px` at `0/180 deg` (`Top:X Tap:Next Hold:OK`), increased `s_theme_card` to `52 px`, `s_theme_hint_lbl` to `18 px`, and `book16` labels to `20 px`. Verified in `contact-sheet-strips-and-ux-2x.png`. |
| 6 | **Medium** | `jetkvm_screen_themes.c` | `Vice Coast` scrim overflow on `428.5 Mb/s`; `Cyberpunk` dropped non-`%` units; `Material` truncated `100.84.12.9`; `SwiftUI`/`Blueprint`/`Pixel Grove` wide-number crowding | **Fixed:** Added `pick_hero_font()` dynamic sizing, dynamic `Vice Coast` scrim width, `Cyberpunk` unit rendering, and `book16` IP fallback in `Material`/`SwiftUI`. Verified in `contact-sheet-themes-1x.png`. |
| 7 | **Medium** | `jetkvm_screen_meticulous.c` | `"Press dial to brew"` truncated on 3 layouts; `Graph`/`Scale` showed stale shot data before brew; `M_RED` contrast on paper < 4.5:1 | **Fixed:** Shortened to `"Dial to brew"`, gated `Graph`/`Scale` shot curves and footer on `!metic_is_before_brew(b)`, darkened `M_RED_PAPER` to `0xb8321b` (>5.5:1), and used amber/gold for normal Heating/Brewing. Verified in `contact-sheet-meticulous-1x.png`. |
| 8 | **Medium** | `jetkvm_screen_deck.c` | Hide toast lacked recovery hint; `QUICK`/`ALL_VIEWS` badges hid off-screen rows; disabled rows brightened when focused | **Fixed:** Updated Hide toast to `"Hidden (restore in All)"`, displayed cursor index (`1/5`, `1/7`), dimmed muted rows even when focused, and labeled row 7 `"Open"`. |
| 9 | **Medium** | `jetkvm_screen_buttons.c`, `jetkvm_screen_deck.c` | Fullbleed hold-progress strip showed blank icon; `QUICK` top icon showed `<`; `THEME` cancel from `OPTIONS` exited completely | **Fixed:** Added `LV_SYMBOL_EDIT` on fullbleed hold strip, `LV_SYMBOL_CLOSE` on `QUICK`, and `s_theme_return_mode` so `OPTIONS -> Theme -> Cancel` returns to `OPTIONS`. |
| 10 | **Low** | `jetkvm_screen_themes.c`, `jetkvm_screen_deck.c` | Unknown `sessions < 0` rendered `0`; dark Bambu spool color made dark-mode text invisible; confirming inherited theme pinned override | **Fixed:** Rendered `?` for `sessions < 0`, added outlined swatch dots + `dark_safe_swatch()`, and preserved `JETKVM_DECK_THEME_DEFAULT` when confirming an inherited theme. |

### Perspectives 4 & 5: Data Integrity & Companion Integration (`adb3f607-7509-40cc-92b6-797ed8821578`)

| # | Severity | Area & File | Finding | Remediation & Verification |
|---:|---|---|---|---|
| 1 | **Critical** | `jetkvm-desk-vision/desk_hub.py` | `get_meticulous_display_snapshot()` emitted `verified_ready`/`shot_completed` while `evaluate_auto_activity_face()` read `ready_confirmed`/`shot_confirmed` | **Fixed:** Unified keys in `evaluate_auto_activity_face()` and added end-to-end self-test assertions in `desk_hub.py --self-test` (PASS). |
| 2 | **High** | `jetkvm-desk-vision/desk_hub.py` | `get_home_network_display_snapshot()` emitted `problem` while `evaluate_auto_activity_face()` read `online`/`degraded` | **Fixed:** Emitted `online`/`degraded` explicitly and checked `problem`/`degraded` in `evaluate_auto_activity_face()`. Verified in `desk_hub.py --self-test`. |
| 3 | **High** | `jetkvm-desk-vision/desk_hub.py` | `totalSavedShots` bump could force `complete` mid-brew; `completed_at = 0.0` lacked `> 0` guard; `temp_c`/`target_yield_g` fabricated `0.0`/`36.0` | **Fixed:** Gated `new_shot` on transition from active pull, cleared `verified_ready` on `complete`, guarded `completed_at > 0.0`, kept `target_weight_reached` consistent with brew state, and defaulted `temp_c`/`target_yield_g` to `None`. |
| 4 | **High** | `jetkvm-desk-vision/desk_hub.py` | Socket.IO failure past TTL left `verified_ready` stuck; `evaluate_auto_activity_face()` ignored `stale` | **Fixed:** Cleared `verified_ready` past TTL, cleared completion flags on offline, and excluded `stale` snapshots from auto-switch. Verified in `desk_hub.py --self-test`. |
| 5 | **High** | `jetkvm-desk-vision/desk_hub.py` | `build_mini_card()` wrote string `"stale"` instead of boolean `True` and tagged missing cards `"LIVE"` | **Fixed:** Assigned boolean `True`, tagged missing/offline cards `"OFFLINE"`, and unified `age >= ttl` across snapshots. |
| 6 | **High** | `jetkvm-desk-vision/desk_hub.py` | `probe_home_network()` stamped `now_i` on old files and fell back to stale Unraid LAN without source tag | **Fixed:** Propagated `min(file_mtime, doc_ts)`, kept absent values as `None`, skipped stale Unraid fallback, and recorded `source`. |
| 7 | **High** | `apps/jetkvm-command-center/ui/device_settings.js` | Partial `setDisplayDeck` patches omitted `activeView` and ignored `-32009` conflict | **Fixed:** Sent full normalized payload (`views`, `activeView`, `defaultTheme`, `themes`, `viewOpts`, `options`) and reloaded on `-32009`. |
| 8 | **High** | `frontend/jetkvm-ui/src/utils/displayDeck.ts`, `DisplayDeckSetting.tsx` | Dropped unknown firmware slugs; retained prior Mini's `deck` state on switch; accepted `"meticulous"` as `defaultTheme` | **Fixed:** Preserved valid unknown slugs (`^[a-z0-9_]{1,32}$`), cleared `setDeck(null)` + added error banner, rejected `"meticulous"` as `defaultTheme`. Verified in `tests/display-deck.mjs` (6/6 PASS). |
| 9 | **Medium** | `apps/jetkvm-command-center/ui/theme_faces.js`, `device_settings.js`, `settings_sim.js` | Missing slug alias normalization, `transientView`, and `display_deck` capability check | **Fixed:** Added `canonicalMiniDeckSlug()`, `transientView` support, `display_deck` capability check, and simulator `expectedRevision` / `reset` fixes. Verified via `preact-htm check.py` and `build.sh --check` (36 snapshots PASS). |
| 10 | **Medium** | `jetkvm-desk-vision/desk_hub.py` | `PREFERRED_FACES` persistence and auto-switch omitted `"network"` and `"meticulous"` | **Fixed:** Added both families to `_ensure_preferred_faces()`, `_known_native_face_family()`, `_load_persisted_pins()`, and `evaluate_auto_activity_face()`. |

## 3. Automated Test & Build Verification Commands

| Check | Exact Command | Result |
|---|---|---|
| Firmware deck, button, orientation, LVGL & UI contracts (ASan) | `bash components/jetkvm_screen/tests/run_host_tests.sh` | **PASS** |
| Native 240x240 face renderer (26 layouts, 6 themes, 10 Meticulous states, 4 status strips) | `bash components/jetkvm_screen/tests/run_mac_faces_host_test.sh` | **PASS** |
| Home address, Local Access, Hotspot QR & activity fit (`wifi` + `ethernet`) | `TMPDIR=$(mktemp -d) bash components/jetkvm_screen/tests/run_home_address_host_test.sh` | **PASS** |
| LVGL 2-button deck overlay (0/90/180/270 deg + Theme Picker + Reorder + All Views + Options) | `/tmp/jk-sim-build/jetkvm_deck_screen_test /tmp/jk-deck-screens` | **PASS** |
| Visual QA gallery (62 native PNGs, 1x/2x contact sheets, gallery HTML, zip, demo MP4) | `python3 tools/render_visual_qa.py` | **PASS** |
| JetKVM Web UI deck unit suite | `node frontend/jetkvm-ui/tests/display-deck.mjs` | **PASS (6/6)** |
| Command Center zero-build Preact/htm lint | `python3 ~/.gemini/config/skills/preact-htm/scripts/check.py apps/jetkvm-command-center/ui` | **PASS (clean)** |
| Command Center Swift + live WebKit snapshot gate | `bash apps/jetkvm-command-center/build.sh --check` | **PASS (36 snapshots)** |
| `jetkvm-desk-vision` read-only telemetry & auto-switch self-test | `python3 /Users/corbet/Developer/jetkvm-desk-vision/desk_hub.py --self-test` | **PASS** |
| Docker ESP32-P4 firmware (`BOARD=wifi`) | `docker build --build-arg BOARD=wifi --target firmware -t jetkvm-mini-after-wifi:local .` | **PASS (exit 0)** |
| Docker ESP32-P4 firmware (`BOARD=ethernet`) | `docker build --build-arg BOARD=ethernet --target firmware -t jetkvm-mini-after-ethernet:local .` | **PASS (exit 0)** |
| Docker full repository host-test suite (`tools/run_all_tests.sh`) | `docker buildx build --target host-tests --build-arg TEST_RUN=after-remediation-1 --output type=local,dest=/tmp/jk-ht-after .` | **PASS (status 0, `OVERALL: ALL TESTS PASS`)** |
