# Backlog: JetKVM Mini Audit Remediation (2026-12-18)

Status: Completed (all AUD-01 through AUD-11 items merged to main across Corb3t/mini and Corb3t/jetkvm-desk-vision, with live ESP32-P4 hardware combined-load bench verification queued for next physical flash)
Baseline: `Corb3t/mini` `622da17..cde7e6d` (`main`, 69 commits), open PR #20 `3517d9a` (`jetkvm_menubar_viewer_indicators`), and `Corb3t/jetkvm-desk-vision` `f58f299`

## Position and Audit Reconciliation

Hold public or multi-user exposure of `apps/jetkvm-command-center/serve.py`, release tagging of `main`, and merge of PR #20 until Wave 0 (`AUD-01` to `AUD-03`) and Wave 1 (`AUD-04` to `AUD-07`) land. Core ESP32-P4 firmware memory isolation, FreeRTOS stack margins, DTLS certificate identity, SCTP SACK coalescing, lwIP `127.0.0.1` broadcast filtering, role tables, and zero-`innerHTML` UI hygiene passed both audits with zero memory-corruption findings. Confidence: High.

### Code-Verified Audit Adjustments

Keep verified facts apart from auditor speculation:

- **Refuted (Fable #7a Keychain prompt hypothesis):** Fable flagged the `CFBundleIdentifier` change from `com.corbet.jetkvm.commandcenter` to `app.corbet.jetkvm.commandcenter` in PR #20 (`3517d9a`) as a plausible macOS Keychain token-loss risk. Code verification of `apps/jetkvm-command-center/Swift/KeychainAndDiscovery.swift:104-200` confirms PR #11 (`b91e1df`) already migrated Swift token storage off macOS Keychain to `0600` `~/.config/jetkvm-command-center/tokens.json` plus 1Password `op://` CLI reads. No Keychain item signature prompt exists in Swift.
- **Confirmed (Fable #7b bundle launch and legacy UserDefaults):** `apps/jetkvm-command-center/build.sh:168-186` on PR #20 launches `$HOME/Applications/JetKVM Command Center.app` during `--run` and `--window` whenever an installed copy exists, silently running a stale binary instead of `.build/`. `LiveTailscaleCoordinator.swift:2414-2445` also reads legacy `UserDefaults(suiteName: "com.corbet.jetkvm.commandcenter")` without persisting a one-time migration write.

### Post-Benchmark Drift (`6e2198e` `0.99.33` to `cde7e6d` `main`, Ethernet SKU)

Measured by Codex across matched Ethernet builds before and after `#21`..`#24`:

| Metric | `6e2198e` (`0.99.33`) | `cde7e6d` (`main`) | Delta |
| --- | ---: | ---: | ---: |
| Binary (`jetkvm-mini.bin`) | `4,720,768 B` | `4,747,776 B` | `+27,008 B` |
| Free OTA slot (`6 MiB`) | `24.97%` | `24.54%` | `-0.43 pp` |
| Embedded UI pack | `1,442,627 B` | `1,446,515 B` | `+3,888 B` |
| External PSRAM `.ext_ram.bss` | `381,756 B` | `384,708 B` | `+2,952 B` |
| Internal DIRAM used | `348,509 B` | `348,893 B` | `+384 B` |
| URI slots used per full listener | `34/36` | `34/36` | `0` (`35/36` with diagnostic discard) |

Notes on drift:
- `#21` expanded telemetry slots from `3 x 732 B` to `7 x 736 B` in PSRAM (`+2,952 B` after linker fill) and added `+384 B` internal `.bss` (`304 B` deck state, `28 B` activity, `12 B` callbacks, `2 B` flags, `38 B` padding).
- Preemption holdoff in `webrtc_activity.h:20` is `3,500 ms` (with a separate `5,000 ms` `retryAfterMs` hint), not the `10 s` stated in `docs/benchmarks/firmware-kvm-preemption-0.99.33.md`.
- Explicit alternating remote layout switches render `10/10` during `kvm_busy` via the pending-layout exception while ordinary same-layout background pushes render `0/10`.
- Five intermediate latency pairs in the historical benchmark doc lack backing JSON entries, and a second post-change sample series shows live/storm screenshot `p95` of `137.28 / 169.40 ms` versus `70.10 / 95.91 ms`. Current hardware latency, `503` incidence, and heap minima remain unmeasured on `cde7e6d`.

## Active Worktree Collision and Sequencing Rules

Parallel feature work is active on `feat/activity-auto-switch-deck` in `Corb3t/mini` (editing `components/jetkvm_screen/*`, `components/webrtc_transport/api_http.c`, `frontend/jetkvm-ui/src/components/DisplayDeckSetting.tsx`, `frontend/jetkvm-ui/src/utils/displayDeck.ts`, and `frontend/jetkvm-ui/tests/display-deck.mjs`) and `feat/activity-driven-auto-switch` in `Corb3t/jetkvm-desk-vision` (editing `desk_hub.py`). Follow `AGENTS.md` (one focused change per PR) using two lanes:

- **Lane A (Safe immediately, zero overlap with active feature branches):** `AUD-01`, `AUD-02`, `AUD-03` (on PR #20), `AUD-06` (UI and `webrtc_audit_rpc.c` first), and `AUD-07`.
- **Lane B (Sequence after `feat/activity-auto-switch-deck` and `feat/activity-driven-auto-switch` merge):** `AUD-04`, `AUD-05`, `AUD-06` (`api_http.c` storage/export paths), `AUD-08`, `AUD-09`, and `AUD-10` (staged upstream rebase last).

## Summary Queue

| ID | Priority | Source | Lane | Target Repo / Area | One-Line Goal |
| --- | --- | --- | --- | --- | --- |
| `AUD-01` | `P0` | Fable #1, Codex §4.3/4.4/4.8 | Lane A | `Corb3t/mini` (`serve.py`) | Block DNS rebinding, `op://` SSRF exfiltration, `100.x` slug collision, duplicate idempotency, and header parse crashes |
| `AUD-02` | `P1` | Codex §1/4.9 | Lane A | `Corb3t/mini` (`frontend/jetkvm-ui`) | Fix `infobar-lock-toggles.mjs` store stub regression so `npm run test:unit` passes `21/21` |
| `AUD-03` | `P1`/`P2` | Codex §3.2/3.4/4.2/4.14, Fable #7b | Lane A (PR #20) | `Corb3t/mini` (`apps/jetkvm-command-center`) | Add activity freshness to viewer badges, fix `390x844` footer overflow, fix `build.sh --run/--window` bundle target, fix snapshot count |
| `AUD-04` | `P1` | Fable #2 | Lane B | `Corb3t/mini` (`webrtc_transport`) | Replace spoofable daemon HTTP headers with server-side token attributes and always audit non-daemon full screenshots |
| `AUD-05` | `P1` | Codex §3.1/3.3/4.1/4.12/4.13, Fable #4/#5 | Lane B | `Corb3t/jetkvm-desk-vision` + `Corb3t/mini` | Preserve true upstream sample age, track field presence, normalize `idle: true`, and handle `deferred` + `retryAfterMs` |
| `AUD-06` | `P1`/`P2` | Fable #3/#11/#12/#13d/#13f, Codex §3.5/4.7 | Lane A/B | `Corb3t/mini` (`webrtc_transport`, `jetkvm-ui`) | Reset hydration on MicroSD swap, lock export against rotation, fence torn tail lines, and fix Audit Console verification and scroll |
| `AUD-07` | `P1`/`P2`/`P3` | Fable #6/#13a/#13b/#13e, Codex §3.9/3.10/3.12 | Lane A | `Corb3t/mini` (`apps/jetkvm-command-center`) | Key native RPC replies by `requestId`, add `mutationEpoch` checks, guard CSP rewrite, and fix contrast/overflow polish |
| `AUD-08` | `P1`/`P2` | Codex §2/4.5/4.6/4.10, Fable #9/#10 | Lane B | `Corb3t/mini` (`jetkvm_screen`, `api_http.c`, `jetkvm-ui`, `docs`) | Protect customized decks from remote pushes, gate NVS saves on `viewer_streaming` with error retry, reject NUL slugs, reconcile benchmark doc |
| `AUD-09` | `P2`/`P3` | Codex §3.6/3.7/3.8/3.11/4.11, Fable #13c | Lane B | `Corb3t/mini` (`jetkvm_screen`, `api_http.c`) | Widen network total to 32-bit, fix UTF-8 truncation and glyph fallback, fix face overlaps and hidden Port Bar contrast |
| `AUD-10` | `P2` | Fable #8 + stack note | Lane B | `Corb3t/mini` (`esp_peer`, `webrtc_transport`, `jetkvm-ui`, `Swift`) | Execute 3-step `upstream/main` rebase, migrate `getLocalAccess`/`setLocalAccess`, and audit `webrtc_stats_json.c:153` stack usage |
| `AUD-11` | `P3` | Fable P3, Codex §1/§4 | Per PR | `Corb3t/mini` + `Corb3t/jetkvm-desk-vision` | Land permanent automated regression tests covering every audit finding |

---

## Wave 0: P0 Security, CI Unblockers, and PR #20 Merge Gate

### `AUD-01`: Harden `serve.py` Against DNS Rebinding, `op://` Exfiltration, Host Collisions, and Duplicate Dispatch

- **Priority and source:** `P0` (Fable #1, Codex §4.3, §4.4, §4.8)
- **Target repo and lane:** `Corb3t/mini`, Lane A (Immediate, then rebase into PR #20)
- **Verified locations (`cde7e6d`):** `apps/jetkvm-command-center/serve.py:3151-3165, 3218-3226, 3284-3325, 3765-3783, 3847-3858`
- **Mechanism:**
  1. `_check_origin` accepts missing `Origin` and any `Origin` matching `Host`, while `_check_tailscale_acl` bypasses ACL checks on loopback when `allowed_users` is empty. In Safari and Firefox, an attacker page DNS-rebinding `evil.example` to `127.0.0.1` passes both checks and can invoke `liveTypeHid`, `liveGuestTerminal`, `liveCallRpc`, or `livePullGuestClipboard`.
  2. `liveAddManual` accepts unvalidated hosts and `op://` references, triggers `self.vault.resolve_op_ref` (`op read`), and sends the resolved secret as a `Bearer` token to the attacker host on `refresh_now`.
  3. `liveAddManual` derives `slug = cleaned_host.split(".")[0].split(":")[0].lower()`, turning both `100.64.0.5` and `100.99.0.6` into `"100"` and silently replacing the first entry.
  4. `liveAddManual` accepts spaces, unsupported schemes, and port `99999`. Malformed bracketed IPv6 hosts, malformed `Origin`, and non-numeric `Content-Length` raise uncaught `ValueError`.
  5. `handle_action` reads `self._idempotency` under `self._lock`, releases the lock during `_execute_action`, and writes afterward, allowing concurrent identical `X-Idempotency-Key` calls to execute twice.
- **Fix specification:**
  1. Validate `Host` against a strict allowlist (`127.0.0.1`, `localhost`, `[::1]`, configured bind host, and local Tailscale MagicDNS FQDN) before routing.
  2. Require a per-launch random capability token header (`X-Command-Center-Token`, injected only into same-origin bootstrap HTML) on `/api/action`.
  3. Reject `op://` resolution over HTTP `serve.py` by default (leaving interactive `op://` resolution in the native Swift app), and validate all manual hosts against the same Tailscale rules as `JetKVMHostValidator` (`100.64.0.0/10`, `fd7a:115c:a1e0::/48`, `*.ts.net`, `http`/`https`, ports `1..65535`).
  4. Derive manual device IDs from canonical normalized `host[:port]` (for example `100-64-0-5`) and upsert strictly by exact canonical endpoint.
  5. Reserve in-flight idempotency keys under `self._lock` with a wait event bound to `(action_type, dev_id, payload_hash)` and bounded TTL.
  6. Catch `ValueError` on `Content-Length`, `Origin`, and URL parsing and return HTTP `400` or `403`.
- **Verification gate:** Add DNS-rebinding `Host`/`Origin`, `op://` rejection, dual `100.x` IP, barrier-synchronized duplicate idempotency, and malformed header cases to `serve.py --self-test`. Run `apps/jetkvm-command-center/build.sh --check`.

### `AUD-02`: Fix Firmware WebUI Unit Test Regression in `infobar-lock-toggles.mjs`

- **Priority and source:** `P1` CI blocker (Codex §1, §4.9)
- **Target repo and lane:** `Corb3t/mini`, Lane A (Immediate)
- **Verified locations (`cde7e6d`):** `frontend/jetkvm-ui/tests/infobar-lock-toggles.mjs:14-41`, `frontend/jetkvm-ui/src/components/InfoBar.tsx:12`
- **Mechanism:** `InfoBar.tsx` renders `ActivityStatusBar`, which imports `useAgentStore`, `useFailsafeModeStore`, and `useUiStore`. The virtual `\0stores` stub in `infobar-lock-toggles.mjs` omits those exports, causing `npm run test:unit` to fail (`20/21` pass).
- **Fix specification:** Export inert `useAgentStore`, `useFailsafeModeStore`, and `useUiStore` selectors in `infobar-lock-toggles.mjs` (or stub `ActivityStatusBar` in that focused lock test and cover `ActivityStatusBar` in its own unit file).
- **Verification gate:** `cd frontend/jetkvm-ui && npm run test:unit` exits `0` (`21/21` files passing).

### `AUD-03`: Unblock PR #20 Viewer Freshness, Phone Footer Overflow, and `build.sh` Bundle Launch

- **Priority and source:** `P1`/`P2` PR #20 merge blockers (Codex §3.2, §3.4, §4.2, §4.14, Fable #7b)
- **Target repo and lane:** `Corb3t/mini`, Lane A (On branch `jetkvm_menubar_viewer_indicators` `3517d9a`, rebased on `main`)
- **Verified locations (`3517d9a`):** `apps/jetkvm-command-center/serve.py:1172-1179, 1388-1392, 3165-3170`, `Swift/JetKVMDeviceSession.swift:333-338`, `Swift/LiveTailscaleCoordinator.swift:2414-2445`, `Swift/NativeWindowsAndApp.swift:308, 591`, `ui/app.js:1295-1310`, `ui/style.css:598, 634-636`, `build.sh:168-186`
- **Mechanism:**
  1. Repeated `getActivityState` failures (30 consecutive errors while other polls stay healthy) leave `_live_agents` and viewer counts cached in `serve.py` without a freshness indicator, pinning the 3D person and MCP eye badges active.
  2. On a `390x844` mobile viewport, the Device Settings footer pushes the `44 px` gear button to `x = 413.41 px` across all 12 categories.
  3. `build.sh --run` and `--window` launch `$HOME/Applications/JetKVM Command Center.app` instead of `.build/` whenever an installed bundle exists. `NativeWindowsAndApp.swift` hardcodes `31` in its snapshot summary despite writing `36` PNGs. `LiveTailscaleCoordinator.swift` reads legacy `UserDefaults` without writing a one-time migration.
- **Fix specification:**
  1. Track `activityConfirmedAtMs` and `activityFresh` in `serve.py` (matching Swift failure clearing), hide live viewer/agent counts when stale, and display last-confirmed age.
  2. Reserve fixed button widths and truncate status text in the `390 px` footer so every control stays within `<= 390 px`.
  3. Have `build.sh --run` and `--window` launch `.build/` (keeping `~/Applications` for `--install`), persist one-time `legacyUD` migration, and count written snapshot PNGs dynamically.
- **Verification gate:** `apps/jetkvm-command-center/build.sh --check`, 30-failure activity poll recovery check, and Playwright `390x844` overflow check across all 12 settings tabs with PR screenshots.

---

## Wave 1: P1 Operational Truth, Audit Integrity, and Command Center State Safety

### `AUD-04`: Remove Spoofable HTTP Header Daemon Audit Suppression

- **Priority and source:** `P1` (Fable #2)
- **Target repo and lane:** `Corb3t/mini`, Lane B (After `feat/activity-auto-switch-deck` merges)
- **Verified locations (`cde7e6d`):** `components/webrtc_transport/webrtc_activity.c:1377-1417`, `components/webrtc_transport/api_http.c:998-1025, 2473-2478`, `components/webrtc_transport/tests/test_webrtc_activity.c:887`
- **Mechanism:** Any bearer token whose client string is not `claude`, `codex`, `cursor`, `windsurf`, or `mcp` can send `User-Agent: jetkvm-desk-hub/1.0` or `X-JetKVM-Agent: jetkvm-command-center` to skip `kvm_busy` marking and keep full-frame `GET /api/screenshot` and `get*`/`list*`/`is*` RPC reads out of the MicroSD audit ledger.
- **Fix specification:** Determine daemon poll status from a server-side token attribute set by an Admin rather than request headers. Always audit full-frame screenshots for non-daemon tokens, and replace `test_webrtc_activity.c:887` with a negative test proving header-only spoofing still writes audit records.
- **Verification gate:** `tools/run_all_tests.sh firmware` and targeted `tools/integration/run.sh <bench>` audit checks.

### `AUD-05`: Preserve Upstream Telemetry Age, Track Field Presence, Normalize Idle, and Handle `deferred`

- **Priority and source:** `P1` (Codex §3.1, §3.3, §4.1, §4.12, §4.13, Fable #4, #5)
- **Target repo and lane:** `Corb3t/jetkvm-desk-vision` + `Corb3t/mini`, Lane B (Immediately after `feat/activity-auto-switch-deck` and `feat/activity-driven-auto-switch` merge)
- **Verified locations:** `desk_hub.py:952, 972-978, 1021-1073, 1125-1129, 1422, 2344-2398, 2488-2516`, `components/webrtc_transport/api_http.c:1432-1462, 1473-1490, 1931, 2077-2165, 2266-2268`, `components/jetkvm_screen/jetkvm_screen_activity.c:263, 1834-1840`, `components/jetkvm_screen/jetkvm_screen_homelab_faces.c:28, 263-286, 402, 455, 558-575`
- **Mechanism:**
  1. When Unraid (`metrics.sh`) or Bambu probes fail, `desk_hub.py` stamps `collected_at` with loop time and replays cached payloads with `ttl_sec: 45`. Firmware computes freshness from HTTP arrival time (`updated_ms = now_ms`), flipping hour-old `STALE` cards back to `LIVE` (`5m`, `All running`).
  2. Empty or partial telemetry payloads set `missing = false` with zero-filled structs, displaying `0°C`, four slots `OK`, `0/0 All running`, and `0% CPU/RAM`. Sending `idle: true` with stale layer/job fields keeps `272/400` and old `Job Ticket` elapsed times unless cleared upstream.
  3. `desk_hub.py` sets `slot["activated"] = True` even when firmware returns `{"ok":true,"deferred":true,"kvmBusy":true,"retryAfterMs":5000}`, ignores `retryAfterMs`, and omits `X-Display-Activate`.
- **Fix specification:**
  1. Emit `age_sec` from true collector success time or Unraid metrics `mtime`, expire cached payloads past TTL in `desk_hub.py`, and set firmware `updated_ms = now_ms - age_sec * 1000` on receipt.
  2. Track field presence bitmasks separately from numeric `0` so missing inputs withhold healthy verdicts (`--` or `No data`), and normalize `idle: true` in firmware ingestion (clear layer counts and label any retained job as previous).
  3. In `desk_hub.py`, keep `slot["activated"] = False` on `deferred: true`, respect `retryAfterMs`, and send `X-Display-Activate: 0|1` on every card push.
- **Verification gate:** Simulated `3,600 s` collector stall test in `desk_hub.py`, `host_renderer` PNG inspection of missing/partial/idle states, and `components/jetkvm_screen/tests` host suite.

### `AUD-06`: MicroSD Audit Chain Hot-Swap/Rotation Safety and Honest Audit Console UI

- **Priority and source:** `P1`/`P2` (Fable #3, #11, #12, #13d, #13f, Codex §3.5, §4.7)
- **Target repo and lane:** `Corb3t/mini`, Lane A (`frontend/jetkvm-ui`, `webrtc_audit_rpc.c`) and Lane B (`api_http.c` SD hydration/export)
- **Verified locations (`cde7e6d`):** `components/webrtc_transport/api_http.c:342-373, 1053-1127`, `components/webrtc_transport/webrtc_activity.c:2172`, `components/webrtc_transport/webrtc_audit_rpc.c:490-537`, `components/jetkvm_virtual_media/jetkvm_virtual_media.c:4547-4566`, `frontend/jetkvm-ui/src/utils/auditChain.ts:32-52`, `frontend/jetkvm-ui/src/components/AuditConsoleModal.tsx:264-276, 313-363, 424, 610`
- **Mechanism:**
  1. `s_sd_hydrated` never clears when a MicroSD write detects card removal, causing a swapped blank or pre-populated card to chain onto the old card's tail hash or fork duplicate `seq` numbers.
  2. `audit_export_task` releases `s_audit_io_mutex` before streaming 4 KiB chunks while segment rotation can rename segments mid-export. Torn non-newline-terminated tail lines before reboot glue onto the next append, and back-to-back calls can starve hydration.
  3. `verifyEventsChainClient` compares adjacent `prevHash` only when `ev.seq === prevSeq + 1`, returning `intact: true` on empty lists, `seq` gaps, duplicate `seq`, short/non-hex hashes, or altered fields. `AuditConsoleModal.tsx` shows `SHA-256 Verified` before load and on 0-row filtered views, labels RPC timeouts `"MicroSD Read Error"`, and crushes the scroll list to `16 px` inside `overflow-hidden` at `620x322` and `620x478`.
- **Fix specification:**
  1. Clear `s_sd_hydrated` on card-absent errors and re-anchor on the new card's tail (or genesis if empty). Hold `s_audit_io_mutex` (or abort on segment rotation generation mismatch) during export. Fence torn tail lines with a newline/marker at hydration and guarantee bounded hydration completion.
  2. Update `verifyEventsChainClient` to validate 64-char hex hashes, reject duplicate `seq` and unexpected `seq` gaps (taking `isFiltered` explicitly), and label client verification honestly (`Linkage Checked` versus server `Tail SHA-256 Verified (32 KiB)`).
  3. Distinguish `Loading`, `RPC Timeout`, `RAM Only`, `Filtered Subset`, `Tail Verified`, and `Chain Break` in `AuditConsoleModal.tsx`, and allow the modal body to scroll cleanly at `620x322` and `620x478`.
- **Verification gate:** C host tests for MicroSD swap, torn-tail hydration, and export-vs-rotation. New `frontend/jetkvm-ui/tests/audit-chain.mjs` unit tests and Playwright `620x322` + `620x478` modal layout verification with PR screenshots.

### `AUD-07`: Command Center RPC Correlation, Epoch Guards, CSP Build Assertion, and Viewport Polish

- **Priority and source:** `P1`/`P2`/`P3` (Fable #6, #13a, #13b, #13e, Codex §3.2, §3.9, §3.10, §3.12, §4.2, §4.14)
- **Target repo and lane:** `Corb3t/mini`, Lane A (Immediate after or alongside PR #20)
- **Verified locations (`cde7e6d`):** `apps/jetkvm-command-center/ui/app.js:84, 250-262, 998-1008`, `ui/views.js:37-49`, `ui/displays.js:225-241`, `ui/style.css:4-5, 106, 110, 143, 431`, `ui/native.css:10, 14`, `Swift/WebBridge.swift`, `Swift/LiveTailscaleCoordinator.swift:2051-2215`, `Swift/NativeWindowsAndApp.swift:299, 570`, `export_portable.py:28-31`
- **Mechanism:**
  1. A single global `pendingRpcResolve` resolves device B's `invokeDeviceRpc` promise with device A's late reply. `__receiveDeviceSettings` overwrites `deviceSettingsState` without verifying `payload.id === selected.peek()?.id`.
  2. `LiveTailscaleCoordinator.swift` writes background poll snapshots without checking `mutationEpoch` or device membership after removal or token clear.
  3. `export_portable.py` performs an unguarded `str.replace` for `connect-src 'none'`, silently shipping `connect-src 'self'` if `ui/index.html` changes.
  4. Long machine names overlap by `48.26 px` at `620 px` and hide `Demo` on `390x844`. `main` shows `"No HDMI signal"` beside `HDMI 1920 x 1080` when a preview JPEG is absent. Dark-mode selected row contrast measures `4.29:1` (`< 4.5:1`), and `620x322` 1-row mode scrolls by `5 px`.
- **Fix specification:**
  1. Key pending native RPC promises in a `Map` by `requestId` echoed from `WebBridge.swift`, and guard `__receiveDeviceSettings` by active device ID.
  2. Check `mutationEpoch` and device presence before committing snapshots in `LiveTailscaleCoordinator.swift`.
  3. Raise `RuntimeError` in `export_portable.py` if `connect-src 'none'` is absent after rewrite.
  4. Ellipsize long machine names outside the `Demo` pill container, align missing-preview copy with PR #20, lighten dark-mode selected text above `4.5:1`, and reclaim `5 px` vertical padding in 1-row native mode.
- **Verification gate:** `apps/jetkvm-command-center/build.sh --check`, `ux_probe.py` at `390` and `1440`, and `620x322` zero-scroll check with PR screenshots.

---

## Wave 2: Physical Deck Hardening, Preemption Contract, and 240x240 LCD Polish

### `AUD-08`: Deck Remote-Push Protection, NVS Retry/Streaming Gate, Slug Validation, and Benchmark Reconciliation

- **Priority and source:** `P1`/`P2` (Codex §2, §4.5, §4.6, §4.10, Fable #9, #10)
- **Target repo and lane:** `Corb3t/mini`, Lane B (After `feat/activity-auto-switch-deck` merges)
- **Verified locations (`cde7e6d`):** `components/webrtc_transport/api_http.c:2042-2046`, `components/jetkvm_screen/jetkvm_screen_deck.c:217-225, 465-535, 735, 846-894, 1275-1292`, `components/jetkvm_screen/jetkvm_screen.c:1832-1858`, `frontend/jetkvm-ui/src/utils/displayDeck.ts:110-122, 347`, `docs/benchmarks/firmware-kvm-preemption-0.99.33.md`
- **Mechanism:**
  1. `req_force_activate` defaults to `true` for any caller other than `jetkvm-desk-hub`, allowing Control card pushes to re-add hidden views, switch active slots, and persist the undo to NVS (violating `on-device-physical-dashboard-deck.md` §3.1).
  2. `deck_save_worker_task` clears `s_nvs_dirty = false` before NVS I/O and never restores it on failure. `deck_spawn_save_worker_if_needed` gates on `s_kvm_busy` only, allowing NVS flash writes while `viewer_streaming` (stalling non-IRAM code with `SPI_FLASH_AUTO_SUSPEND` off) and on `active_slot`-only auto-cycle ticks.
  3. Non-string entries in `views[]` throw `TypeError` in `displayDeck.ts`. Embedded-NUL slugs fail TS catalog checks but match C prefix strings.
  4. `firmware-kvm-preemption-0.99.33.md` reports a `10 s` holdoff and `100%` deferral while code uses `3,500 ms`, exempts alternating remote layout switches (`10/10` rendered), and predates `#21..#24` (`+27.0 KiB` binary, `+2,952 B` PSRAM BSS, `+384 B` DIRAM).
- **Fix specification:**
  1. Default `forceActivate` to `false` and never append hidden views to a customized deck from `POST /api/display/card`.
  2. Restore `s_nvs_dirty = true` under lock with backoff on NVS failure, add `!viewer_streaming` to the NVS save gate, and skip NVS saves for `active_slot`-only auto-cycle/auto-switch ticks.
  3. Validate `typeof v === "string"` in `displayDeck.ts` and reject embedded NUL bytes across both TS and C.
  4. Coalesce rapid remote layout switches while `kvm_busy` (preserving immediate local SW2/SW3 button response) and append a `0.99.33` to `HEAD` drift addendum to `docs/benchmarks/firmware-kvm-preemption-0.99.33.md`.
- **Verification gate:** `components/jetkvm_screen/tests` NVS fault-injection and customized-deck tests, `frontend/jetkvm-ui/tests/display-deck.mjs` malformed-input cases, and `tools/combined_load/run.sh <bench>` (`short`) per `AGENTS.md`.

### `AUD-09`: `240x240` ST7789 Overflow, UTF-8 Truncation, Face Overlap, and Contrast Fixes

- **Priority and source:** `P2`/`P3` (Codex §3.6, §3.7, §3.8, §3.11, §4.11, Fable #13c)
- **Target repo and lane:** `Corb3t/mini`, Lane B (After `feat/activity-auto-switch-deck` merges)
- **Verified locations (`cde7e6d`):** `components/webrtc_transport/api_http.c:1217-1226`, `components/jetkvm_screen/jetkvm_screen_mac_faces.c:401-432, 612, 939-940, 1103-1104, 1395-1427, 1509-1518`, `components/jetkvm_screen/jetkvm_screen_homelab_faces.c:168-172, 229-230, 493-496, 820-821, 918-923`, `components/jetkvm_screen/jetkvm_screen_deck.c:1439-1456, 1554-1562`, `components/jetkvm_screen/jetkvm_screen_activity.c:1323-1334`
- **Mechanism:**
  1. `down_tenths + up_tenths` uses `uint16_t` addition on `Channels` and `Mosaic`, wrapping `3276.8 + 3276.8 MB/s` (`65536` tenths) to `0.0`.
  2. `copy_json_str` truncates by raw bytes mid-UTF-8 codepoint, `Job Ticket` blanks non-ASCII filenames (`東京⛄.3mf`), and `AI Ops` truncates `100.64.0.12` to `100.6...`.
  3. `Build Plate` layer `1024/1280` overlaps `A2 PETG-CF` by `14 px`, `Time Dial` clips `16 px`, Unraid `"Containers stopped"` collides with `101/120`, `Move Channels 22/22` (`34 px`) clips inside the `26 px` reorder pill, and hidden Port Bar drops `Job Ticket` / `Mosaic` / `Strip Chart` header contrast to `1.04:1`..`2.00:1`.
- **Fix specification:** Widen total throughput math and formatter to `uint32_t`, rewind `copy_json_str` to UTF-8 codepoint boundaries with ASCII fallback glyphs on ST7789, prioritize full Tailscale IP visibility in `AI Ops`, tighten column layouts on `Build Plate` / `Time Dial` / `Container Wall`, split slot index from view name in the `26 px` Grab & Shift pill, and switch to high-contrast foreground colors when `port_bar_mode == HIDDEN`.
- **Verification gate:** `host_renderer` PNG inspection across all 18 faces and deck overlays at boundary inputs (`6500 MB/s`, `1024/1280`, `101/120`, `22/22`, UTF-8 filenames, Port Bar hidden) with PR screenshots.

---

## Wave 3: Upstream Rebase and Stack Hygiene

### `AUD-10`: Three-Step Rebase onto `upstream/main` and `getLocalAccess` Migration

- **Priority and source:** `P2` (Fable #8 and stack hygiene note)
- **Target repo and lane:** `Corb3t/mini`, Lane B (Dedicated rebase PRs after feature and Wave 0 to 2 bugfix PRs land)
- **Verified locations:** `third_party/esp_peer/src/core/sctp.c`, `dtls_common.h`, `dtls_srtp*.c`, `components/webrtc_transport/api_http.c`, `webrtc_sessions.c`, `webrtc_http.c`, `webrtc_stats_json.c:153`, `components/jetkvm_screen/jetkvm_screen_tailscale_only.c`, `frontend/jetkvm-ui/`, `apps/jetkvm-command-center/Swift/JetKVMDeviceSession.swift:462, 906-928`
- **Mechanism:** `git merge-tree main upstream/main` conflicts in 28 files across `esp_peer` (SCTP SACK timing, DTLS cert serial/ciphers), HTTP/session handlers, and frontend stores. Upstream also removed `get/setTailscaleOnlyAccess` in favor of `getLocalAccess`/`setLocalAccess`, silently leaving `JetKVMDeviceSession.swift` on stale cached values and breaking `jetkvm_screen_tailscale_only.c`. Separately, `webrtc_stats_json.c:153` places an `856 B` summary struct on the caller stack.
- **Fix specification:**
  1. Stage 1: Reconcile `third_party/esp_peer` SCTP SACK and DTLS cert changes and pass `tools/tests/test_esp_peer_*`.
  2. Stage 2: Reconcile `webrtc_transport` (`api_http.c`, `webrtc_sessions.c`, `webrtc_http.c`), move `webrtc_stats_json.c:153` off stack if called from constrained tasks, and ensure `/api/display/card` and `/api/audit.jsonl` enforce upstream's `local_access` gate.
  3. Stage 3: Reconcile `frontend/jetkvm-ui` and migrate `JetKVMDeviceSession.swift`, `serve.py`, and `jetkvm_screen_tailscale_only.c` to `getLocalAccess`/`setLocalAccess`.
- **Verification gate:** Full `tools/run_all_tests.sh`, `npm run test:unit`, `apps/jetkvm-command-center/build.sh --check`, `tools/combined_load/run.sh <bench> --list=full`, and full `integration` + `e2e` suites per `AGENTS.md`.

---

## Wave 4: Permanent Regression Suite Checklist

### `AUD-11`: Permanent Automated Test Additions (Land With Each PR Above)

- **Priority and source:** `P3` (Fable P3, Codex §1 and §4 probes)
- **Checklist:**
  - [x] `serve.py --self-test`: DNS-rebinding `Host`/`Origin` rejection, `op://` HTTP rejection, dual `100.x` IP manual entries, concurrent duplicate `X-Idempotency-Key`, and malformed header `400` responses (`AUD-01`).
  - [x] `frontend/jetkvm-ui/tests/infobar-lock-toggles.mjs`: passing UI unit suite (`AUD-02`).
  - [x] `serve.py` / Playwright: 30-failure `getActivityState` stale-badge recovery and `390x844` phone footer bounds (`AUD-03`).
  - [x] `components/webrtc_transport/tests/test_webrtc_activity.c`: header-only daemon spoof cannot suppress screenshot or RPC audit records (`AUD-04`).
  - [x] `components/webrtc_transport/tests/test_api_busy.py` & `test_display_card_helpers.py`: display-card `deferred`, `throttled`, and `activate:false` paths (`AUD-05`, `AUD-08`).
  - [x] `Corb3t/jetkvm-desk-vision`: `3,600 s` stale-collector expiry and `deferred` + `retryAfterMs` handling (`AUD-05`).
  - [x] C host tests: MicroSD swap after hydration, export racing segment rotation, and torn tail line append (`AUD-06`).
  - [x] `frontend/jetkvm-ui/tests/audit-chain.mjs`: empty list, `seq` gap, duplicate `seq`, non-hex hash, and filtered-view status (`AUD-06`).
  - [x] Command Center tests: `requestId` RPC correlation, late settings reply guard, Swift `mutationEpoch` guard, and `export_portable.py` missing-CSP error (`AUD-07`).
  - [x] `components/jetkvm_screen/tests`: remote push against customized deck, NVS save fault retry, and `viewer_streaming` NVS save gate (`AUD-08`).
