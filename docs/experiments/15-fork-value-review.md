# Step 5: Fork Value Review (`Corb3t/mini` `029bedb` / `e9d6e5f` vs Upstream `8341fc9`)

## Question

Does maintaining Corbet's custom firmware fork (`029bedb` plus `fix/signaling-socket-contention` `e9d6e5f`) earn its keep compared to running a slimmed fork or stock upstream `jetkvm/mini` (`8341fc9`), given that the signaling fix exists only because fork-only features consumed PSRAM and upstream passed Tailscale-ON browser admission `3 / 3`?

## Method

1. Diff fork base `029bedb` against true upstream `8341fc9` (`git diff 8341fc9..029bedb`) and inspect the signaling fix delta (`029bedb..e9d6e5f`).
2. Compare exact Wi-Fi firmware binary sizes, `idf.py size` memory summaries, `size-components.txt`, and GNU `ld` `.map` object contributions between unmodified upstream `8341fc9` (`map-upstream-wifi`) and the fork (`map-wifi`).
3. Enumerate every fork-only feature and report its exact flash size delta, general PSRAM (`.ext_ram.bss` and runtime heap) cost, policy arena (`controlArena` / `peerArena` / `socketArena`) cost, and whether any active client from Step 2 (`12-client-auth-audit.md`) uses it, with exact file and runtime evidence.
4. Recommend one of three options: Option 1 (keep fork on `fix/signaling-socket-contention`), Option 2 (keep a slimmed fork with named features removed), or Option 3 (run stock upstream and stop maintaining the fork). Separate measured facts from inferences. Do not switch the resting image on `mac-mini-kvm`.

## Evaluation criteria

- Every feature's byte cost must trace directly to linker map symbols, component sizes, or binary diffs.
- Client usage must cite verified Step 2 code paths and running process/LaunchAgent evidence.
- Features unused by any active client or consuming disproportionate flash/PSRAM relative to the `6 MiB` OTA partition ceiling and PSRAM headroom count against keeping them in the fork.

## Overall Measured Footprint (`jetkvm-mini-wireless`)

| Metric | Upstream `8341fc9` | Fork `029bedb` (`map-wifi`) | Fork `e9d6e5f` (`0.5.26-sigfix`) | Delta (`029bedb` vs `8341fc9`) |
|---|---:|---:|---:|---:|
| Firmware `.bin` size | `5,797,392` B (`0x587610`) | `6,153,680` B (`0x5de5b0`) | `6,156,592` B (packaged) | `+356,288` B (`+347.9 KiB`) |
| Free in `6 MiB` (`6,291,456` B) OTA slot | `494,064` B (`8%`) | `137,776` B (`2%`) | `134,864` B (`2.1%`) | `-356,288` B (`-6%`) |
| Flash `.text` | `2,398,034` B | `2,612,068` B | `~2,613,000` B | `+214,034` B |
| Flash `.rodata` | `3,223,208` B | `3,364,368` B | `~3,364,500` B | `+141,160` B |
| Internal DIRAM used | `380,199` B (`58.01%`) | `383,945` B (`58.59%`) | `~384,000` B | `+3,746` B |
| Static External RAM (`.ext_ram.bss`) | `178,732` B | `398,748` B | `~191,000` B (reclaimed) | `+220,016` B (`+214.9 KiB`) |
| Measured 60m Soak `psramMin` (Step 3) | `3,757,604` B (`Cond B`) | Blocked Tailscale viewer (`0 / 3`) | `4,346,972` B (`Cond C`) | `+589,368` B headroom on `e9d6e5f` |

## Per-Feature Breakdown (`8341fc9..029bedb` + `e9d6e5f`)

| # | Fork-Only Feature | Flash Delta (Linker Map) | General PSRAM (`.ext_ram.bss` / Heap) | Policy Arena / LVGL Heap (`e9d6e5f`) | Active Client Usage (Step 2) | Evidence |
|---|---|---:|---:|---:|---|---|
| 1 | **Desk Hub LCD faces, 4-view SW2 switcher, bold fonts, covers, and icons** (`jetkvm_screen_mac_faces.c`, `jetkvm_screen_homelab_faces.c`, `jetkvm_screen_themes.c`, `jetkvm_screen_deck.c`, `jetkvm_screen_activity.c`, `font_display_bold{46,34}.c`, `ui_font_font_book24.c`, `activity_icons.c`, `jetkvm_screen.c`, `jetkvm_screen_buttons.c`, `libm` float math, plus `/api/display/card` + `getDisplayDeck`/`setDisplayDeck`) | **`+196,140` B** (`~191.5 KiB`) excl. Meticulous | `029bedb`: `+141,888` B `.ext_ram.bss`<br>`e9d6e5f`: **`+9,408` B** `.ext_ram.bss` | `+132,480` B LVGL heap (`s_mac_face_pixels` `115,200` B + `s_port_bar_pixels` `17,280` B) | **YES (Active every `15 s`)** | `jetkvm-desk-vision/desk_hub.py` (`com.corbet.jetkvm-desk-hub` LaunchAgent on `Mac-mini.local`) posts `POST /api/display/card` every `15 s`. |
| 2 | **Meticulous Espresso LCD face & cover art** (`meticulous_covers.c` `+29,246` B + `jetkvm_screen_meticulous.c` `+10,114` B) | **`+39,360` B** (`38.4 KiB`) | `0` B | `0` B | **NO** | Zero clients in `/Users/corbet/Developer` push Meticulous shot telemetry to `mac-mini-kvm`. Only used if manually triggered via `/api/display/card`. |
| 3 | **Activity tracker & SHA-256 MicroSD Audit Ledger + MCP/RPC audit tools** (`webrtc_activity.c` `+27,084` B, `webrtc_audit_rpc.c` `+7,688` B, `stdio_vfs.c` `+14,288` B, share of `api_http.c` `+28,090` B and `api_mcp.c` `+4,472` B) | **`+81,622` B** (`79.7 KiB`) upper bound (incl. `api_http.c` + `api_mcp.c` shared endpoints) | `029bedb`: `+75,552` B `.ext_ram.bss`<br>`e9d6e5f`: `~2,000` B `.ext_ram.bss` | `controlArena`: `s_ring` (`64` events) + `s_audit_buf` (`16,384` B) | **PARTIAL:** `getActivityState` **YES**, `audit_query`, `audit_verify`, `getAuditLedger` **NO** | `desk_hub.py` (`15 s`) and `JetKVM Command Center.app` (`4.5 s` / `27 s`) call `getActivityState`. Zero background clients call `audit_query`, `audit_verify`, or `getAuditLedger`. |
| 4 | **Embedded WebUI / Command Center UI & Antigravity preset** (`web_app_pack.bin.S.obj`) | **`+20,996` B** (`20.5 KiB`) | `0` B | `0` B | **Interactive browser only** | Browser WebUI (`12`-domain settings, audit viewer, jewel badges, Antigravity `mcp_config.json` snippet). |
| 5 | **Device Health & C5 Wi-Fi Link Telemetry** (`getDeviceHealth`, View-role `device_status` MCP tool, MQTT health, `/webrtc/stats` Wi-Fi counters: `jetkvm_board_network.c` `+4,488` B, `webrtc_stats_json.c` `+1,054` B, `jetkvm_c5_wifi.c` `+906` B, `jetkvm_mqtt.c` `+524` B) | **`+6,972` B** (`6.8 KiB`) | `+2,572` B `.ext_ram.bss` | `0` B | **YES (`getDeviceHealth`)** | `JetKVM Command Center.app` polls `getDeviceHealth` (`4.5 s` / `27 s`). `jetkvm-monitor/monitor.py` uses stock `getVideoState`, `/api/screenshot`, and `getLocalVersion`. |
| 6 | **Protocol, API & stability fixes** (`kf-272` SCTP delayed SACK `+548` B, `503 Retry-After`, single-frame region crop `rpc_video.c` `+724` B, deferred NVS `last_used_at`, unique DTLS cert `#187`, `kf-349` OS Services filter, virtual media / OTA / memory-owners `+6,356` B) | **`+7,628` B** (`7.4 KiB`) | `0` B | `0` B | **Passive / All clients** | Benefits every browser viewer, MCP client, and `jetkvm-monitor` (`?region=0,0,160,90`). |
| 7 | **Host-only macOS `apps/jetkvm-command-center`** | **`0` B** | **`0` B** | **`0` B** | **YES (Active on MacBook Pro)** | `JetKVM Command Center.app` runs on host macOS with zero Mini firmware cost. |
| 8 | **Signaling contention & PSRAM reclamation (`e9d6e5f`)** | **`~+1,000` B** | **Reclaims `~336 KiB`** general PSRAM (`132,480` B LVGL + `131,072` B `call->reply` + `~73 KiB` activity) | Moves `call->reply` (`128 KiB`) + `s_ring`/`s_audit_buf` into `controlArena` | **Required for Tailscale + Fork** | Restored Tailscale-ON browser viewer admission from `0 / 3` (`029bedb`) to `100%` (`e9d6e5f`). |

## Measured Facts vs Inferences

### Measured facts

1. **Flash headroom is the real ceiling on the fork, not PSRAM:** After `e9d6e5f`, `0.5.26-sigfix` actually holds `+589,368` B *more* minimum general PSRAM (`4,346,972` B vs `3,757,604` B) than upstream `8341fc9` during a 60-minute viewer + MCP soak. However, the fork binary uses `6,156,592` B out of `6,291,456` B (`97.9%`), leaving only **`134,864` B (`2.1%`)** free in the `6 MiB` OTA slot, compared to **`494,064` B (`8%`)** free on upstream `8341fc9`.
2. **Desk Hub + LCD assets account for `66%` (`235.5 KiB`) of the entire `+356.3 KiB` fork flash delta.** Meticulous espresso art alone (`meticulous_covers.c` + `jetkvm_screen_meticulous.c`) uses `39,360` B (`38.4 KiB`) of flash with zero active clients on `mac-mini-kvm`.
3. **MicroSD audit ledger + MCP audit tools (`webrtc_audit_rpc.c`, `stdio_vfs.c`, audit HTTP/MCP handlers) add `~40..60 KiB` flash and `~16 KiB`+ `controlArena`** with zero active background clients in Step 2.
4. **Two live user workflows depend on fork-only endpoints:**
   - `com.corbet.jetkvm-desk-hub` (`jetkvm-desk-vision/desk_hub.py`) actively pushes `POST /api/display/card` and reads `getActivityState` every `15 s`.
   - `JetKVM Command Center.app` actively polls `getActivityState` and `getDeviceHealth` (though it degrades gracefully when those RPCs are absent, losing the Desk Hub card and extended health telemetry).
5. **Step 3 proved viewer stalls are not fork-specific:** Condition C (`0.5.26-sigfix`, `e9d6e5f`) ran `60` minutes with `0` outages and `359 / 359` MCP calls succeeded, matching Condition B on upstream `8341fc9`.
6. **None of the experimental MCP features (Experiments 01..11) met their keep bar:** Experiment 11 failed the `30%` wall/token reduction bar (`-5.8%` wall, `-5.3%` input tokens), and Step 4 failed Clause 1 (`36` false settles across dynamic workloads). None of them belong in the fork.

### Inferences

1. **At `134 KiB` (`2.1%`) free flash, the full fork is one or two upstream releases away from overflowing the `6 MiB` OTA slot.** Upstream `jetkvm/mini` regularly adds UI bundles, protocol handlers, and ESP-IDF/Wi-Fi updates, so rebasing `029bedb` onto future upstream commits will quickly hit `check_sizes.py` failure unless flash is trimmed.
2. **Every rebase carries ongoing maintenance cost:** Rebase conflicts cluster in `api_http.c`, `webrtc_transport.c`, `jetkvm_screen.c`, and `frontend/jetkvm-ui`. Removing unused fork features cuts both flash pressure and merge-conflict surface.

## Recommendation

**Recommend Option 2: Keep a slimmed fork (rebased onto current upstream + `e9d6e5f` PSRAM reclamation), removing unused flash-heavy features.**

### Why Option 2 beats Option 1 and Option 3

- **Why not Option 1 (keep full fork as-is):** `134.9 KiB` (`2.1%`) free flash is too tight to survive upcoming upstream rebases, and `~100..120 KiB` of that flash is spent on features no active client uses (`meticulous_covers.c` / `jetkvm_screen_meticulous.c`, MicroSD SHA-256 audit ledger + `audit_query`/`audit_verify`, and custom embedded WebUI bloat that duplicates the native macOS `JetKVM Command Center.app`).
- **Why not Option 3 (drop fork entirely for stock upstream):** Stock upstream breaks `com.corbet.jetkvm-desk-hub` (`POST /api/display/card` + `getActivityState`) and removes `getDeviceHealth` telemetry used by `JetKVM Command Center.app`, both of which are actively running today. If you decide you no longer want the live Mac mini Desk Hub LCD screen, Option 3 becomes immediately viable with zero data loss and `494 KiB` (`8%`) free flash.

### Concrete Trim List for Option 2 (Estimated `~100..125 KiB` Flash Reclaimed, Doubling Free OTA Headroom to `~250 KiB`)

1. **Remove Meticulous Espresso face & cover bitmaps** (`meticulous_covers.c`, `jetkvm_screen_meticulous.c`): recovers **`39.4 KiB`** flash, zero impact on any active client.
2. **Remove MicroSD SHA-256 Audit Ledger + `audit_query`/`audit_verify` MCP tools** (`webrtc_audit_rpc.c`, MicroSD `stdio_vfs` ledger path, audit HTTP export): recovers **`~40..55 KiB`** flash and `16 KiB`+ `controlArena`, keeping only the lightweight in-memory `getActivityState` summary used by `desk_hub.py` and `JetKVM Command Center.app`.
3. **Drop embedded custom WebUI overrides (`frontend/jetkvm-ui` fork changes)** and keep the macOS `JetKVM Command Center.app` as the rich UI: recovers **`21.0 KiB`** flash and eliminates the highest-churn upstream rebase conflict zone.
4. **Keep:**
   - `fix/signaling-socket-contention` (`e9d6e5f` PSRAM reclamation into LVGL heap and `controlArena`).
   - Desk Hub core (`POST /api/display/card`, 4-view SW2 switcher, Mac/Homelab faces, `getActivityState`).
   - `getDeviceHealth` + C5 Wi-Fi link counters + small protocol fixes (`kf-272` SACK, `503 Retry-After`, single-frame region crop, deferred NVS `last_used_at`, unique DTLS cert `#187`).

The resting image on `mac-mini-kvm` was **not** switched and remains on `fix/signaling-socket-contention` (`0.5.26-sigfix`, `e9d6e5f`) per your instruction.
