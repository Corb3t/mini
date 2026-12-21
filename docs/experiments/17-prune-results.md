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

## Results

*(Pending Parts 3, 4, and 5 execution.)*
