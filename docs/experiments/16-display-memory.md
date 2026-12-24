# Part 2: Display & Desk Hub Memory Inventory and 30-Minute LVGL Pool Soak (`fix/signaling-socket-contention` `e9d6e5f`)

## Method

1. **Baseline firmware:** `fix/signaling-socket-contention` (`e9d6e5f`, `jetkvm-mini-wireless`, `6,156,592` B packaged `.bin`, `134,864` B / `2.1%` free in the `6 MiB` OTA slot).
2. **Static & dynamic inventory:** Enumerate every Flash `.rodata`, Internal RAM (`.bss`/`.data`), Static PSRAM (`.ext_ram.bss`), LVGL Pool (`256 KiB` carve-out, `261,204` B usable `multi_heap`), Control Pool (`1,310,720` B carve-out), and General PSRAM Heap allocation belonging to the display and Desk Hub features using the `e9d6e5f`/`029bedb` Wi-Fi linker map (`jetkvm-mini.map`) and source code.
3. **Token-authenticated LVGL minimum counter:** On unmodified `e9d6e5f`, `/webrtc/stats` tracks `memoryBudget.lvglArenaMinimum` but rejects API tokens (`HTTP 401`, local-password cookie only), while the token-authenticated `POST /api/mcp` `device_status` tool (`components/webrtc_transport/api_mcp.c`) exposes `lvglArenaFree` and `controlArenaFree` without `lvglArenaMinimum` or `controlArenaMinimum`. Because local password logins are prohibited during testing, add a read-only Kconfig option `CONFIG_JETKVM_STATS_LVGL_POOL_MIN` (`default y`) that exposes `lvglArenaMinimum`, `lvglArenaCapacity`, `lvglArenaPeakUsed`, `lvglAllocatedBlocks`, `controlArenaMinimum`, `controlArenaCapacity`, and read-only `videoEncode` counters inside `device_status`.
4. **30-minute LVGL pool soak on `mac-mini-kvm`:** With Tailscale ON, one browser WebRTC viewer held open decoding video, and `com.corbet.jetkvm-desk-hub` posting `POST /api/display/card` every `15 s`:
   - Poll `device_status`, `getActivityState({"lite":true})`, and `getDisplayDeck` every `5 s` for `30` minutes (`360` samples) over Bearer token auth.
   - Cycle all `4` built-in SW2 views (`overview`, `ai_ops`, `network`, `desk_card`) plus native Desk Hub faces across the soak.
   - Open and close the physical SW2/SW3 button deck editor `3` times during the soak.
   - Record raw minimum, mean, spread, and peak values for `lvglArenaFree`, `lvglArenaMinimum`, `lvglArenaPeakUsed`, `controlArenaMinimum`, and `minFreePsram`.

## Locked Downstream Decision Rules

1. **Part 3 Face Buffer Rule (locked before measuring):**
   - If the lowest `lvglArenaMinimum` measured across the 30-minute soak stays `>= 65,536` B (`64 KiB`), leave `s_mac_face_pixels` and `s_port_bar_pixels` as they are.
   - If `lvglArenaMinimum` falls `< 65,536` B (`64 KiB`), convert the face renderer and port bar renderer to paint in strips directly into LVGL's existing partial-mode flush buffer (`LV_EVENT_DRAW_MAIN`), eliminating both `s_mac_face_pixels` (`115,200` B) and `s_port_bar_pixels` (`17,280` B) without converting faces to LVGL widgets or an 8-bit palette.
2. **Part 4 Button Deck Editor Rule (locked before measuring):**
   - Remove the on-device SW2/SW3 button deck editor if `static RAM + LVGL pool peak while open > 16,384` B (`16 KiB`) OR its flash cost `> 32,768` B (`32 KiB`). Otherwise keep it and report the exact numbers.

## Complete Display & Desk Hub Memory Inventory (`e9d6e5f`)

### 1. LVGL Pool (`JETKVM_MEMORY_LVGL_ARENA_BYTES = 262,144` B carve-out, `261,204` B usable `multi_heap`)

| Symbol / Object Group | File | Size (Bytes) | When Allocated | Holds |
|---|---|---:|---|---|
| `s_mac_face_pixels` | `components/jetkvm_screen/jetkvm_screen_activity.c` | `115,200` | Once in `jetkvm_screen_activity_init()` via `lv_malloc_zeroed` | Full-screen `240 x 240` RGB565 native Desk Hub face canvas |
| `s_port_bar_pixels` | `components/jetkvm_screen/jetkvm_screen_activity.c` | `17,280` | Once in `jetkvm_screen_activity_init()` via `lv_malloc_zeroed` | Top `240 x 36` RGB565 HDMI/USB/session port status bar canvas |
| Base 12-screen UI tree + button pillar (`objects.*`, `strip`, `top_icon`, `bottom_icon`, `hold_hint`, `track`, `fill`, `home_marks`, `top_dot`, `bottom_dot`, `menu_label`, `qr_mark`) | `components/jetkvm_screen/jetkvm_screen.c`, `jetkvm_screen_buttons.c`, generated `ui/` | `~62,620` (`69,432` upstream peak) | Once in `ui_init()` + `jetkvm_screen_buttons_init()` | Upstream 12-screen / 183-object LVGL graph plus physical button strip |
| Home header & status pills (`s_net_tx_label`, `s_net_rx_label`, `s_net_link_label`, `s_home_pill_row`, `s_pill_sd`, `s_pill_sd_label`, `s_pill_ram`, `s_pill_ram_label`, `s_pill_sec`, `s_pill_sec_icon`, `s_pill_sec_label`, header activity icons) | `components/jetkvm_screen/jetkvm_screen_activity.c` | Included in LVGL object heap (measured in soak) | Once in `jetkvm_screen_activity_init()` on `objects.home_screen` | Live TX/RX, SD/RAM/security pills, viewer/agent header badges |
| AI Ops view panel (`s_view_ai_panel`, `s_ai_viewer_icon`, `s_ai_viewer_label`, `s_ai_count_label`, `3 x` `s_ai_rows`/`s_ai_icons`/`s_ai_labels`, `s_ai_foot_label` = `14` objects) | `components/jetkvm_screen/jetkvm_screen_activity.c` | Included in LVGL object heap | Once in `jetkvm_screen_activity_init()` | Built-in View `2` (`ai_ops`) viewer + active agent list |
| Network view panel (`s_view_net_panel`, `s_net_big_tx`, `s_net_big_rx`, `16 x` `s_net_bars`, `s_net_meta_label` = `20` objects) | `components/jetkvm_screen/jetkvm_screen_activity.c` | Included in LVGL object heap | Once in `jetkvm_screen_activity_init()` | Built-in View `3` (`network`) TX/RX readout + 16-bar sparkline |
| Desk Hub card panel (`s_view_desk_panel`, `s_desk_title_label`, `s_desk_state_label`, `s_desk_value_label`, `16 x` `s_desk_bars`, `4 x` `s_desk_rows`/`s_desk_row_keys`/`s_desk_row_vals` = `32` objects) | `components/jetkvm_screen/jetkvm_screen_activity.c` | Included in LVGL object heap | Once in `jetkvm_screen_activity_init()` | Built-in View `4` (`desk_card`) structured card fallback |
| Floating canvas image wrappers (`s_mac_face_img`, `s_port_bar_img` = `2` objects) | `components/jetkvm_screen/jetkvm_screen_activity.c` | Included in LVGL object heap | Once in `jetkvm_screen_activity_init()` | `lv_image` wrappers pointing at `s_mac_face_pixels` and `s_port_bar_pixels` |
| Deck menu & toast overlay (`s_modal_card`, `s_hdr_row`, `s_hdr_title`, `s_hdr_badge`, `4 x` `s_rows`/`s_row_left`/`s_row_right`, `s_hint_bar`, `s_hint_label`, `s_theme_card`, `s_theme_top_row`, `s_theme_name_lbl`, `s_theme_pos_lbl`, `s_theme_hint_lbl`, `s_reorder_frame`, `s_reorder_top_pill`, `s_reorder_top_label`, `s_reorder_top_badge`, `s_reorder_bot_pill`, `s_reorder_bot_label`, `s_toast_box`, `s_toast_label` = `29` objects) | `components/jetkvm_screen/jetkvm_screen_deck.c` | Included in LVGL object heap (exact delta isolated in Part 4) | Once in `jetkvm_screen_deck_ui_init()` on `lv_layer_top()` (dynamic label strings updated while open) | On-device SW2/SW3 deck editor modal, theme picker, reorder overlay, and event toast |

### 2. Control Pool (`JETKVM_MEMORY_CONTROL_ARENA_BYTES = 1,310,720` B)

| Symbol | File | Size (Bytes) | When Allocated | Holds |
|---|---|---:|---|---|
| `s_ring` (`64 x webrtc_transport_activity_event_t`) | `components/webrtc_transport/webrtc_activity.c` | `45,056` (`64 * 704` B) | Lazily on first `act_lock()` via `jetkvm_memory_policy_control_alloc` | 64-entry in-memory ring of recent viewer/API/MCP activity events |
| `s_audit_buf` | `components/webrtc_transport/webrtc_activity.c` | `16,384` | Lazily on first `act_lock()` via `jetkvm_memory_policy_control_alloc` | MicroSD JSONL hash-chained audit batch flush buffer |
| Transient `webrtc_transport_activity_snapshot_t` | `components/webrtc_transport/webrtc_audit_rpc.c` / `api_http.c` | `~51,600` (transient) | Per full `getActivityState` / `audit_query` call, freed on return | Full copy of `s_ring[64]`, `s_actors[16]`, `s_series_60s[60]`, `s_series_60m[60]` |

### 3. Static PSRAM (`.ext_ram.bss`)

| Symbol | File | Size (Bytes) | When Allocated | Holds |
|---|---|---:|---|---|
| `s_family_cards[5]` | `components/jetkvm_screen/jetkvm_screen_activity.c` | `3,760` (`5 * 752` B) | Static at boot | Latest per-family native telemetry (`mac`, `bambu`, `unraid`, `network`, `meticulous`) |
| `s_family_snapshots[5]` | `components/jetkvm_screen/jetkvm_screen_activity.c` | `3,760` (`5 * 752` B) | Static at boot | Screen-task shadow copy of `s_family_cards` before copying into stack `render_t` |
| `s_preview_snapshot` | `components/jetkvm_screen/jetkvm_screen_activity.c` | `752` | Static at boot | Latched theme-preview telemetry snapshot |
| `s_mac_last_rendered` | `components/jetkvm_screen/jetkvm_screen_activity.c` | `752` | Static at boot | Last rendered `jetkvm_screen_mac_telemetry_t` used only for `memcmp` dirty check |
| `s_desk_card` | `components/jetkvm_screen/jetkvm_screen_activity.c` | `192` | Static at boot | Latest generic `POST /api/display/card` payload under `desk_lock` |
| `s_desk_snapshot` | `components/jetkvm_screen/jetkvm_screen_activity.c` | `192` | Static at boot | Screen-task shadow copy of `s_desk_card` |
| `s_actors[16]` | `components/webrtc_transport/webrtc_activity.c` | `4,096` (`16 * 256` B) | Static at boot | Per-actor cumulative call, byte, and duration stats |
| `s_series_60m[60]` | `components/webrtc_transport/webrtc_activity.c` | `3,360` (`60 * 56` B) | Static at boot | 60-minute network and MCP history buckets |
| `s_tokens[16]` | `components/webrtc_transport/webrtc_activity.c` | `2,112` (`16 * 132` B) | Static at boot | Per-token cached MCP client and model headers |
| Activity static helper buffer (`.ext_ram.bss.2`) | `components/webrtc_transport/webrtc_activity.c` | `2,048` | Static at boot | Activity summary/scratch static buffer |
| `s_audit_line_buf` | `components/webrtc_transport/webrtc_activity.c` | `1,536` | Static at boot | Single JSONL audit line formatting scratch buffer |
| `s_series_60s[60]` | `components/webrtc_transport/webrtc_activity.c` | `960` (`60 * 16` B) | Static at boot | 60-second network and API throughput sparkline |

### 4. General PSRAM Heap & Internal RAM (Display Pipeline + Module Statics)

| Symbol | File | Domain | Size (Bytes) | When Allocated | Holds |
|---|---|---|---:|---|---|
| `screen->render_buffer` | `components/jetkvm_screen/jetkvm_screen.c` | General PSRAM heap | `JETKVM_SCREEN_FLUSH_BUFFER_PIXELS * 2` | Once in `screen_init()` | LVGL partial-mode RGB565 strip render buffer |
| `screen->viewport_buffer` | `components/jetkvm_screen/jetkvm_screen.c` | Internal DMA RAM | `JETKVM_SCREEN_FLUSH_BUFFER_PIXELS * 2` | Once in `screen_init()` | SPI2 ST7789 DMA transfer viewport |
| `screen->preview_buffers[2]` | `components/jetkvm_screen/jetkvm_screen.c` | General PSRAM heap | `230,400` (`2 * 115,200` B) | Once in `screen_preview_resources_init()` | Double-buffered `240 x 240` HDMI preview frames |
| Screen task stack (`SCREEN_TASK_STACK_BYTES`) | `components/jetkvm_screen/jetkvm_screen.c` | Task stack | `16,384` | Once in `jetkvm_screen_start()` | LVGL / ST7789 task stack |
| `jetkvm_screen_activity.c` `.bss` (`s_desk_mutex_buf` `84`, `s_tx_hist` `64`, `s_net_bars` `64`, `s_desk_bars` `64`, `s_local_mcp_hist` `60`, `s_family_updated_sec` `40`, pointers/flags) | `components/jetkvm_screen/jetkvm_screen_activity.c` | Internal RAM (`.bss`) | `738` | Static at boot | Desk/activity mutex, local MCP/TX histories, LVGL widget handles |
| `jetkvm_screen_deck.c` `.bss` (`s_deck` `128`, `s_deck_mutex_buf` `84`, `s_last_event_ms` `64`, `s_pending_toast_msg` `36`, `s_reorder_saved_order` `30`, `s_rows`/`s_row_left`/`s_row_right` `48`, `s_theme_compat_list` `9`, state/pointers) | `components/jetkvm_screen/jetkvm_screen_deck.c` | Internal RAM (`.bss`) | `592` | Static at boot | Deck NVS mirror, deck mutex, event timestamps, editor state and handles |
| `webrtc_activity.c` `.bss` (`s_mutex_buf` `84`, `s_chain_hash` `65`, `s_cur_minute` `56`, `s_viewer_peer` `49`, `s_totals` `40`, counters) | `components/webrtc_transport/webrtc_activity.c` | Internal RAM (`.bss`) | `512` | Static at boot | Activity mutex, SHA-256 chain head, current minute bucket, totals |
| `jetkvm_screen_buttons.c` `.bss`/`.data` (`parts` `128`, `screens` `52`, `s_buttons` `32`) | `components/jetkvm_screen/jetkvm_screen_buttons.c` | Internal RAM (`.bss`/`.data`) | `212+` | Static at boot | Physical SW2/SW3 debounce state and button strip geometry |

### 5. Flash `.rodata` & `.data` Font and Image Assets (Display & Desk Hub)

| Asset File | Key Symbols | Size (Bytes) | Domain | Holds |
|---|---|---:|---|---|
| `components/jetkvm_screen/assets/meticulous_covers.c` | `s_cover_{lever,crema,bloom}_{idx,pal}`, `s_covers` | `29,220` | Flash `.rodata` | `3 x` `96 x 96` indexed espresso cover bitmaps + RGB565 palettes |
| `components/jetkvm_screen/assets/font_display_bold46.c` | `ui_font_display_bold46` (`glyph_bitmap` `26,291`) | `27,136` | Flash `.rodata` + `36` B `.data` | 46 px bold numeric/hero face font |
| `components/jetkvm_screen/assets/font_display_bold34.c` | `ui_font_display_bold34` (`glyph_bitmap` `17,833`) | `19,183` | Flash `.rodata` + `36` B `.data` | 34 px bold metric face font |
| `components/jetkvm_screen/assets/activity_icons.c` | `12 x 900` B + `4 x 784` B + `2 x 576` B icon maps | `15,790` | Flash `.rodata` | Viewer, model, network, SD, RAM, shield, and arrow badge bitmaps |
| `components/jetkvm_screen/ui/` `ui_font_font_book24.c` | `ui_font_font_book24` (`glyph_bitmap` `8,250`) | `9,540` | Flash `.rodata` + `36` B `.data` | 24 px book display font |
| `components/jetkvm_screen/assets/font_bold20.c` | `ui_font_font_bold20` (`glyph_bitmap` `6,378`) | `7,688` | Flash `.rodata` + `36` B `.data` | 20 px bold display font |
| `components/jetkvm_screen/assets/font_home_address_small.c` | `ui_font_home_address_small` (`glyph_bitmap` `994`) | `1,182` | Flash `.rodata` + `36` B `.data` | Compact home-screen IP/hostname font |

## 30-Minute LVGL Pool Soak Results

Measured on `mac-mini-kvm` (`192.168.1.111`, Tailscale `Running` at `100.123.147.117`) running `0.5.26-lvglstat` (`8d6285e`, `e9d6e5f` + `CONFIG_JETKVM_STATS_LVGL_POOL_MIN=y`, `6,152,880` B, SHA-256 `a55614263bd8d540ded567ec976bb803f7afb3df3bc94eab5b375eec3bc73569`) over `1,800 s` (`358` samples at `5 s` cadence, `0` poll errors, `com.corbet.jetkvm-desk-hub` active on `Mac-mini.local`, deck views cycled every `45 s`, browser viewer active during `t = 0..172 s` decoding `4,797` `1080p30` P-frames at mean `33.141 ms/frame`, and `3` physical `SW2`/`SW3` deck-editor open/close cycles performed by Corbet during `t = 45..130 s`).

### Summary Table (`358` Samples)

| Metric | Capacity (B) | Lowest Free / Min (B) | Max (B) | Mean (B) | Median (B) | Spread / SD (B) |
|---|---:|---:|---:|---:|---:|---:|
| **`lvglArenaMinimum`** | `261,204` | **`24,308`** | `24,520` | `24,314.02` | `24,308` | `212` range |
| `lvglArenaFree` | `261,204` | `30,612` | `31,288` | `31,234.49` | `31,252` | `54.14` SD (`676` range) |
| `lvglArenaPeakUsed` | `261,204` | `236,684` | **`236,896`** | `236,889.98` | `236,896` | `212` range |
| `controlArenaMinimum` | `1,310,720` | **`860,444`** | `961,292` | `862,416.91` | `860,444` | `100,848` range |
| `minFreePsram` | `33,554,432` | **`4,781,368`** | `4,844,392` | `4,782,676.85` | `4,781,368` | `63,024` range |
| `minFreeInternal` | `655,360` | **`119,251`** | `123,983` | `119,308.22` | `119,251` | `4,732` range |

### Raw `lvglArenaMinimum` Transitions

| Elapsed Time | Active View | Viewer Connected | `lvglArenaFree` (B) | `lvglArenaMinimum` (B) | `lvglAllocatedBlocks` | Event |
|---:|---|---|---:|---:|---:|---|
| `0 s` | `overview` | `true` | `31,288` | `24,520` | `2,366` | Baseline after boot with viewer + Desk Hub active |
| `50 s` | `twin_dials` | `true` | `31,216` | `24,312` | `2,366` | Physical SW2/SW3 deck editor cycle (`-208` B new low water) |
| `96 s` | `network` | `true` | `31,220` | `24,308` | `2,366` | Subsequent deck editor cycle (`-4` B new low water, held to `1,800 s`) |

### Locked Decision Rule Outcome for Part 3

- **Measured `lvglArenaMinimum` = `24,308` B (`23.74 KiB`) < `65,536` B (`64 KiB`).**
- **Decision:** Convert both the `240 x 240` native face renderer (`s_mac_face_pixels`, `115,200` B) and the `240 x 36` port bar renderer (`s_port_bar_pixels`, `17,280` B) to strip rendering directly into LVGL's existing partial-mode flush buffer (`LV_EVENT_DRAW_MAIN`), freeing `132,480` B (`129.4 KiB`) from the LVGL pool without converting faces to LVGL widgets or an 8-bit palette.
