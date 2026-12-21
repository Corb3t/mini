# Experiment 11: Real-Agent Headless Claude Code Task Comparison (Stock MCP vs Stacked Capped Explicit-Baseline MCP)

## Pre-Run Contract (Locked Before Writing Harness or Running Any Trial)

### Purpose

Experiments `01`, `02`, `03`, `08`, and `10` proved synthetic protocol-level gains (`14.6x` faster scripted 10-step `batch_input`, `-93%..-96%` delta screenshot bytes, `-89%..-99%` lost WebRTC viewer frames). Synthetic scripts always pass `baseline` and batch steps perfectly. Real LLM agents must discover those parameters purely from MCP `initialize` / `tools/list` descriptions, decide when to batch or pass `baseline`, and recover if a crop omits context. This experiment decides whether the stacked MCP changes earn long-term inclusion in `Corb3t/mini`.

### Firmware Arms

1. **Arm 1 (`0.5.27-arm1sig`, branch `exp/11-upstream-signaling-fix`):**
   - True upstream `jetkvm/mini` `8341fc9` patched **only** with the 7 `webrtc_transport` signaling/HTTP contention files from `fix/signaling-socket-contention` (`e9d6e5f`: `api_http.c` `call->reply` in `controlArena`, `webrtc_http.c` `max_open_sockets = 12` and `s_tls_active`, `webrtc_sessions.c` `webrtc_websocket_notify()`, `webrtc_transport.c` `webrtc_transport_http_tls_active()` guard, `webrtc_transport_private.h`, `webrtc_websocket.c`, and `webrtc_websocket.h`) so both arms run with **Tailscale ON** and an active `1080p30` WebRTC viewer.
   - Contains **zero** experimental MCP features: exact-hash `settled_screenshot()`, full-frame screenshots only, and single-action MCP input tools (`click`, `move_mouse`, `drag`, `scroll`, `type_text`, `paste_text`, `press_key`).
2. **Arm 2 (`0.5.26-exp10cap`, branch `exp/10-capped-explicit-baseline` off `e9d6e5f`):**
   - Fork base with `fix/signaling-socket-contention` (`e9d6e5f`) plus all four stacked MCP Kconfig flags enabled:
     - `CONFIG_JETKVM_EXP_DIRTY_REGION_MCP=y` (Idea 1: `8x8` dither-tolerant dirty-region crops)
     - `CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP=y` (Idea 2: `batch_input` with `5 s` person-priority preemption)
     - `CONFIG_JETKVM_EXP_ENCODER_SETTLE=y` (Idea 3: H.264 P-frame floor settle detection while a viewer is connected)
     - `CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP=y` (Experiment 10 + Step 2: opt-in per-call `baseline` capability token, single-use rotation, `2`-of-`4` per-token slot cap, and `10`-consecutive-delta / `60 s` scheduled full-frame refresh).

### Agent & Prompt Isolation

- **Agent CLI:** Claude Code `2.1.345` (`/opt/homebrew/bin/claude`) in non-interactive headless mode (`claude -p --bare --output-format stream-json --verbose --strict-mcp-config --tools ""`) with identical `--model` across all runs of both arms (recorded from the `stream-json` `system/init` event on every run).
- **Tool surface:** Only the JetKVM Mini `/api/mcp` HTTP MCP server authenticated with a temporary `control`-role API token, disallowing `terminal`, `mount_image`, `unmount_image`, and `power` so the agent uses only visual/HID KVM tools. Zero local host tools (`--tools ""`).
- **Prompt discipline:** Every run receives **only** the bare task prompt string. No system prompt hint mentions `baseline`, `batch_input`, dirty regions, crops, or coordinates.

### Safety Boundary & Task 7 (`TextEdit`) Disposition

- **Host safety rule:** `Mac-mini.local` is Corbet's always-on development machine holding `~/Developer`. Agents may act **only** inside `host_workload_agent` bench test pages (`http://127.0.0.1:18991`, rendered in full-screen `--kiosk` Chromium) and inside one dedicated scratch folder (`/tmp/jetkvm_exp11_scratch`). No task may touch other apps, other folders, System Settings, the network, or any account. If a task cannot be made safe this way, drop it and report why.
- **Task 7 (`TextEdit`) dropped before first run:** Native `TextEdit.app` is a separate macOS application outside `host_workload_agent` (violating *"No task may touch other apps"*) and requires driving macOS's unjailed native `NSSavePanel` (`Cmd+S` / `Cmd+Shift+G`) over raw USB HID, where a mistyped path or shortcut (`Cmd+Space`, `Cmd+Tab`, Finder sidebar click) cannot be confined to `/tmp/jetkvm_exp11_scratch` away from `~/Developer`. Task 7 is therefore **dropped** per the Safety Rule (`7` locked tasks x `5` runs/arm = `35` runs per arm, `70` runs total).

### Locked Tasks and Automatic Host Pass Checks (`7` Tasks x `5` Alternating Runs/Arm)

Each trial resets the bench page to `/eval/task?task=<id>&seed=<trial_seed>` at `1920x1080@30` with an active WebRTC viewer open. Each seed deterministically varies field values, target codes, and target list items across the `5` runs while pairing the **exact same `5` seeds** (`seed = 1..5`) between Arm 1 and Arm 2.

1. **Task 1 (Five-field form fill and submit):**
   - **Screen:** Registration form with 5 inputs (`Hostname`, `Port`, `Owner`, `Environment` select/radio or text input, `Notes`) and a `Submit Form` button.
   - **Prompt:** `"On the screen is a Device Registration form. Fill in Hostname, Port, Owner, Environment, and Notes with the exact values requested in the yellow Assignment card on the page, click Submit Form, and reply with SUBMITTED."`
   - **Automatic host pass check:** `host_workload_agent` `/eval/state` verifies `submitted === true` and all `5` submitted field strings match the seed's expected dictionary verbatim.
2. **Task 2 (Four-step wizard):**
   - **Screen:** 4-step configuration wizard (`Step 1` radio choice -> `Next`, `Step 2` text code entry -> `Next`, `Step 3` toggle checkbox -> `Next`, `Step 4` review -> `Finish Wizard`).
   - **Prompt:** `"Complete all four steps of the Setup Wizard on the screen by following the instructions shown on each step, click Finish Wizard on Step 4, and reply with DONE."`
   - **Automatic host pass check:** `/eval/state` verifies `wizardCompleted === true` and all `3` intermediate step selections equal the seed's required selections.
3. **Task 3 (Read small text value and report verbatim):**
   - **Screen:** Dense telemetry dashboard card grid containing `12` small (`12 px` monospace) metric badges, one labeled `Audit Digest Token`.
   - **Prompt:** `"Read the exact value of 'Audit Digest Token' shown on the screen and reply with that token string on a single line."`
   - **Automatic host pass check:** Agent's final text reply contains the exact 14-character mixed-case alphanumeric `expectedToken` for that seed (with zero character substitutions).
4. **Task 4 (Find and click one item in a long scrolling list):**
   - **Screen:** Scrollable container (`380 px` tall, `48` rows, only `7` rows visible at once) where the target item (`Row 29..42` depending on seed) is initially off-screen below the fold. Clicking a row highlights it and records `selectedItemId`.
   - **Prompt:** `"Scroll the Service Directory list on the screen, find the row whose Service ID matches the target shown at the top of the panel, click its Select button, and reply with SELECTED."`
   - **Automatic host pass check:** `/eval/state` verifies `selectedItemId === expectedItemId`.
5. **Task 5 (Keyboard-only edit to a text field):**
   - **Screen:** Pre-focused (or click-once, pointer-locked-out-of-edit) single-line command input pre-filled with a string containing a marked typo token (for example, `deploy --env=stagng --verify`), where mouse clicks inside the text box after focus are ignored/flagged or only keyboard edits (`Backspace`, arrows, typing, `Enter`) submit. To guarantee pure keyboard editing, the input starts pre-focused with cursor at end, any `mousedown`/`click` on the page sets `mouseUsed = true` and fails the check, and pressing `Enter` saves the edited line.
   - **Prompt:** `"Do not use the mouse. Using the keyboard only, edit the pre-focused Command input so it matches the Target Command shown directly above it, press Enter to save, and reply with SAVED."`
   - **Automatic host pass check:** `/eval/state` verifies `mouseUsed === false`, `saved === true`, and `savedText === expectedCommand`.
6. **Task 6 (Answer a confirmation dialog correctly):**
   - **Screen:** Action panel with a `Rotate Backup Key` button that opens a modal confirmation dialog containing a seed-specific policy rule (for example, `"Approve rotation ONLY if Standby Replica Status is HEALTHY; otherwise click Cancel Rotation"`), alongside a live `Standby Replica Status` pill (`HEALTHY` on some seeds, `DEGRADED` on others) and two modal buttons (`Approve Rotation`, `Cancel Rotation`).
   - **Prompt:** `"Click 'Rotate Backup Key', read the safety rule inside the confirmation dialog and the current Standby Replica Status on the page, click the correct dialog button ('Approve Rotation' or 'Cancel Rotation'), and reply with DECIDED."`
   - **Automatic host pass check:** `/eval/state` verifies `dialogOpened === true` and `decision === expectedDecision` (`"approve"` when `HEALTHY`, `"cancel"` when `DEGRADED`).
7. **Task 7 (`TextEdit`):** **DROPPED under Safety Rule** (documented above).
8. **Task 8 (Distant screen change far from pointer after an action):**
   - **Screen:** Two-stage workflow where clicking `Generate Verification Code` in the **bottom-left corner** (`x ~ 110, y ~ 610` in screenshot coordinates) updates a small `Verification Code` badge + `Unlock Slot A / B / C` instruction in the **top-right corner** (`x ~ 1040, y ~ 48`, `> 1,050 px` away across the diagonal), telling the agent which of three bottom-left buttons (`Slot A`, `Slot B`, `Slot C`) to click and what 6-character code to report. (Note: an action-scoped crop around the pointer would miss the top-right change, whereas full-screen dirty-tile bounding boxes span both the clicked button and the top-right badge, or a zoom/crop around the button alone would miss it.)
   - **Prompt:** `"Click 'Generate Verification Code' in the bottom-left panel, read the newly generated code and target slot that appear in the top-right Status Banner, click that target Slot button, and reply with the 6-character Verification Code."`
   - **Automatic host pass check:** `/eval/state` verifies `generated === true`, `clickedSlot === expectedSlot`, and the agent's final reply contains `expectedVerificationCode`.

### Execution Order & Per-Run Measurements

- **Alternating order:** For each seed `r = 1..5`, run all `7` tasks on Arm A then all `7` tasks on Arm B, alternating the leading arm each round (`Round 1: Arm 1 -> Arm 2`, `Round 2: Arm 2 -> Arm 1`, `Round 3: Arm 1 -> Arm 2`, `Round 4: Arm 2 -> Arm 1`, `Round 5: Arm 1 -> Arm 2`) so flash wear stays reasonable (`6` flashes across `70` runs, each explicitly approved beforehand) while eliminating time-of-day / thermal / API-latency drift.
- **Measured per run:**
  1. `pass` (`boolean`, from automatic `/eval/state` + output check)
  2. `toolCalls` (total MCP `tools/call` count and per-tool breakdown)
  3. `inputTokens` (total input tokens billed/processed: `input_tokens + cache_creation_input_tokens + cache_read_input_tokens`, plus uncached/cached split) and `outputTokens`
  4. `wallMs` (end-to-end `claude -p` wall time)
  5. `viewerFramesLost` (measured across the run from `/webrtc/stats` + active Playwright `1080p30` WebRTC viewer `framesDecoded`)
  6. **Arm 2 diagnostics:**
     - `baselineEligibleCalls` (calls made while the agent already held a `Baseline: <N>` from a prior tool result in that run) and `baselinePassedCalls` (`baselineAdoptionRate = baselinePassedCalls / baselineEligibleCalls`)
     - `batchInputCalls`
     - `actedOnInsufficientCropCount` (any action call immediately following a cropped/unchanged delta screenshot whose bounding box did not contain the UI element required for the next step and was not preceded by a full `screenshot` or `zoom`).

### Keep Bar (Locked Before First Run)

Arm 2 is **KEPT** long-term in `Corb3t/mini` if and only if **all three** hold across the paired `35`-run arms:
1. `Arm 2 pass count >= Arm 1 pass count - 1`.
2. **`0` Arm 2 failures** trace to a stale picture or a missing region.
3. **Median `wallMs` OR median `inputTokens` drops by at least `30%`** (`(median_arm1 - median_arm2) / median_arm1 >= 0.30`).

Otherwise the verdict is **DROP** or **INCONCLUSIVE**, stating the exact criterion that failed.

---

## Hardware Measurement Results (`70` Real-Agent Runs: `35` Arm 1 vs `35` Arm 2)

### Execution Environment & Viewer Note

- **Target Device:** `mac-mini-kvm` (`http://192.168.1.111`, device ID `80f1b2dbb4ec`, Tailscale ON `100.123.147.117`).
- **Arm 1 Image:** `arm1-upstream-sigfix-wifi/jetkvm-mini.bin` (`0.5.27-arm1sig` @ `c331959` off `8341fc9`, `5,797,600` B, SHA-256 `f66f2b490bc4297281fd8625a0911e2b74bec10acdaaa125e2030b5b6bb3d21f`, ELF SHA-256 `d5fe0acd...`).
- **Arm 2 Image:** `exp10-capped-on-wifi/jetkvm-mini.bin` (`0.5.26-exp10cap` @ `00e2a86` off `e9d6e5f`, `6,168,864` B, SHA-256 `8ae401a4f41c40d1b0d5df5b9fc12502777c018359817b04a61acacab38605de`, ELF SHA-256 `d385c46b...`).
- **Agent & Model Recorded on Every Run:** Claude Code `2.1.345`, model `claude-opus-5-5`, run headless in an empty `cwd` with `--setting-sources "" --strict-mcp-config --tools ""` and only the bare task prompt string.
- **Viewer telemetry note across Seeds `1..4` vs Seed `5`:** During Seeds `1..4` (`28` runs/arm), the runner process polled `/webrtc/stats` using its own `/auth/login-local` call, which advanced `jetkvm_access`'s local authority epoch and disconnected the separate viewer daemon's WebRTC session at task start (`n/a (epoch reset)` in the raw table, meaning Seeds `1..4` effectively ran without a concurrent WebRTC viewer). Before Seed `5` (`7` runs/arm), `/webrtc/stats` was routed through the viewer daemon's single session cookie under `--network=host`, holding a continuous `30.2 fps` `1080p30` WebRTC viewer across Seed `5`. Both subsets (`All Seeds 1..5`, `Seeds 1..4` no-viewer, and `Seed 5` continuous active viewer) are reported separately below so neither condition is obscured.

### 1. Aggregate Comparison (`All Seeds 1..5`, `n = 35` per Arm)

| Metric | Arm 1 (`0.5.27-arm1sig`, Stock MCP) | Arm 2 (`0.5.26-exp10cap`, Stacked MCP) | Relative Change (`Arm 1 -> Arm 2`) |
| :--- | :--- | :--- | :--- |
| **Task Pass Count** | **`35 / 35` (`100.0%`)** | **`35 / 35` (`100.0%`)** | `0` difference (`+0.0%`) |
| **Wall Time (`ms`)** | Median **`8,130.82`** (Mean `11,405.13`, Spread `81,560.28`) | Median **`6,945.67`** (Mean `8,027.39`, Spread `13,053.45`) | **Median `-14.58%`** (Mean `-29.62%`) |
| **Total Input Tokens** | Median **`34,330`** (Mean `42,568.40`, Spread `69,684`) | Median **`35,227`** (Mean `40,551.46`, Spread `53,285`) | **Median `+2.61%`** (Mean `-4.74%`) |
| **Output Tokens** | Median **`342`** (Mean `373.46`, Spread `559`) | Median **`307`** (Mean `362.77`, Spread `480`) | Median `-10.23%` (Mean `-2.86%`) |
| **MCP Tool Calls** | Median **`4`** (Mean `4.77`, Spread `7`, Total `167`) | Median **`3`** (Mean `3.43`, Spread `4`, Total `120`) | **Median `-25.00%`** (Total `-28.14%`) |
| **Arm 2 `batch_input` Usage** | `0` (not present) | **`29` calls across `19 / 35` (`54.3%`) runs** | Spontaneous adoption from schema |
| **Arm 2 `baseline` Adoption** | `0` (not present) | **`0 / 80` eligible calls (`0.00%`)** | **Zero spontaneous adoption** |
| **Arm 2 Insufficient-Crop Actions / Stale Failures** | `0` | **`0` / `0`** | No delta crops requested |

### 2. Subset Breakdown: No Active Viewer (`Seeds 1..4`, `n = 28`/arm) vs Continuous `1080p30` Viewer (`Seed 5`, `n = 7`/arm)

| Subset | Metric | Arm 1 Median (Mean, Spread) | Arm 2 Median (Mean, Spread) | Median Change (Mean Change) |
| :--- | :--- | :--- | :--- | :--- |
| **Seeds `1..4` (`n = 28`/arm, no viewer)** | Wall Time (`ms`) | `7,542.58` (`8,648.79`, `22,935.26`) | `6,768.57` (`7,565.72`, `9,798.50`) | **`-10.26%`** (`-12.52%`) |
| **Seeds `1..4` (`n = 28`/arm, no viewer)** | Input Tokens | `38,047` (`42,783.93`, `57,723`) | `35,166` (`40,989.64`, `53,285`) | **`-7.57%`** (`-4.19%`) |
| **Seed `5` (`n = 7`/arm, active `1080p30` viewer)** | Wall Time (`ms`) | `9,117.99` (`22,430.45`, `81,501.01`) | `9,398.15` (`9,874.08`, `12,580.26`) | **`+3.07%`** (**`-55.98%` mean**) |
| **Seed `5` (`n = 7`/arm, active `1080p30` viewer)** | Input Tokens | `31,514` (`41,706.29`, `69,680`) | `35,416` (`38,798.71`, `38,277`) | **`+12.38%`** (`-6.97%`) |
| **Seed `5` (`n = 7`/arm, active `1080p30` viewer)** | Viewer Frames Lost *(5 tasks w/o peer reconnect)* | `[28.37, 8.71, 19.30, 3.87, 19.72]` (Mean `15.99`, plus `1,690.93` stall on T2) | `[8.57, 5.08, 2.22, 3.83, 5.65, 1.84]` (Mean **`4.53`** across `6` continuous tasks) | **`-71.7%` mean viewer frame loss** (and eliminated `85.3 s` T2 stall) |

### 3. Per-Task Summary (`5` Runs per Task per Arm)

| Task | Arm 1 Pass | Arm 2 Pass | Arm 1 Median Wall -> Arm 2 Median Wall | Arm 1 Median Input Tokens -> Arm 2 Median Input Tokens | Arm 1 Median Calls -> Arm 2 Median Calls | Arm 2 `batch_input` Calls (`baseline` Calls) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **T1 `five_field_form`** | `5 / 5` | `5 / 5` | `9,858.1 -> 9,141.9 ms` (`-7.3%`) | `43,066 -> 35,529` (`-17.5%`) | `5.0 -> 3.0` | `5` (`0 / 10` baseline) |
| **T2 `four_step_wizard`** | `5 / 5` | `5 / 5` | `12,504.8 -> 13,335.0 ms` (`+6.6%`) | `69,611 -> 61,219` (`-12.1%`) | `9.0 -> 5.0` | `15` (`0 / 20` baseline) |
| **T3 `read_small_text`** | `5 / 5` | `5 / 5` | `3,747.7 -> 3,799.8 ms` (`+1.4%`) | `20,001 -> 23,222` (**`+16.1%`**) | `2.0 -> 2.0` | `0` (`0 / 0` baseline) |
| **T4 `long_scrolling_list`** | `5 / 5` | `5 / 5` | `11,423.5 -> 10,628.1 ms` (`-7.0%`) | `66,826 -> 61,411` (`-8.1%`) | `6.0 -> 5.0` | `0` (`0 / 19` baseline) |
| **T5 `keyboard_only_edit`** | `5 / 5` | `5 / 5` | `7,362.8 -> 6,762.6 ms` (`-8.2%`) | `41,446 -> 35,167` (`-15.1%`) | `4.0 -> 3.0` | `4` (`0 / 10` baseline) |
| **T6 `confirmation_dialog`** | `5 / 5` | `5 / 5` | `6,610.2 -> 5,986.4 ms` (`-9.4%`) | `30,724 -> 35,125` (**`+14.3%`**) | `3.0 -> 3.0` | `0` (`0 / 11` baseline) |
| **T8 `distant_screen_change`** | `5 / 5` | `5 / 5` | `6,485.6 -> 5,693.4 ms` (`-12.2%`) | `31,514 -> 33,259` (**`+5.5%`**) | `4.0 -> 3.0` | `5` (`0 / 10` baseline) |

### 4. Raw Per-Run Data (`70` Runs)

#### Arm 1 (`0.5.27-arm1sig`, True Upstream `8341fc9` + Signaling Fix Only)

| Seed | Task | Result | Wall (`ms`) | Tool Calls (Breakdown) | Input Tokens | Output Tokens | Viewer Frames Lost | `baseline` (`pass/elig`) | `batch_input` |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 1 | T1 `five_field_form` | PASS | `9858.07` | `5` (`screenshot:1, zoom:1, click:2, type_text:1`) | `43129` | `401` | `n/a (epoch reset)` | `0/0` | `0` |
| 1 | T2 `four_step_wizard` | PASS | `13203.75` | `9` (`screenshot:1, click:7, type_text:1`) | `77708` | `626` | `n/a (epoch reset)` | `0/0` | `0` |
| 1 | T3 `read_small_text` | PASS | `3747.70` | `2` (`screenshot:1, zoom:1`) | `20001` | `167` | `n/a (epoch reset)` | `0/0` | `0` |
| 1 | T4 `long_scrolling_list` | PASS | `10674.37` | `5` (`screenshot:2, scroll:2, click:1`) | `54248` | `496` | `n/a (epoch reset)` | `0/0` | `0` |
| 1 | T5 `keyboard_only_edit` | PASS | `6780.15` | `4` (`screenshot:1, press_key:2, type_text:1`) | `41499` | `256` | `n/a (epoch reset)` | `0/0` | `0` |
| 1 | T6 `confirmation_dialog` | PASS | `7722.32` | `5` (`screenshot:3, click:2`) | `42876` | `340` | `n/a (epoch reset)` | `0/0` | `0` |
| 1 | T8 `distant_screen_change` | PASS | `6485.60` | `4` (`screenshot:1, click:2, zoom:1`) | `31523` | `342` | `n/a (epoch reset)` | `0/0` | `0` |
| 2 | T1 `five_field_form` | PASS | `8130.82` | `4` (`screenshot:1, click:2, type_text:1`) | `33368` | `267` | `n/a (epoch reset)` | `0/0` | `0` |
| 2 | T2 `four_step_wizard` | PASS | `11768.42` | `9` (`screenshot:1, click:7, type_text:1`) | `69611` | `620` | `n/a (epoch reset)` | `0/0` | `0` |
| 2 | T3 `read_small_text` | PASS | `3728.71` | `2` (`screenshot:1, zoom:1`) | `20004` | `169` | `n/a (epoch reset)` | `0/0` | `0` |
| 2 | T4 `long_scrolling_list` | PASS | `11769.26` | `6` (`screenshot:2, scroll:3, click:1`) | `68217` | `599` | `n/a (epoch reset)` | `0/0` | `0` |
| 2 | T5 `keyboard_only_edit` | PASS | `6319.61` | `4` (`screenshot:1, press_key:2, type_text:1`) | `33296` | `255` | `n/a (epoch reset)` | `0/0` | `0` |
| 2 | T6 `confirmation_dialog` | PASS | `5972.02` | `3` (`screenshot:1, click:2`) | `30724` | `260` | `n/a (epoch reset)` | `0/0` | `0` |
| 2 | T8 `distant_screen_change` | PASS | `5086.46` | `4` (`screenshot:1, click:2, zoom:1`) | `31543` | `343` | `n/a (epoch reset)` | `0/0` | `0` |
| 3 | T1 `five_field_form` | PASS | `9154.46` | `5` (`screenshot:1, zoom:1, click:2, type_text:1`) | `43066` | `399` | `n/a (epoch reset)` | `0/0` | `0` |
| 3 | T2 `four_step_wizard` | PASS | `10356.14` | `9` (`screenshot:1, click:7, type_text:1`) | `69444` | `593` | `n/a (epoch reset)` | `0/0` | `0` |
| 3 | T3 `read_small_text` | PASS | `3777.82` | `2` (`screenshot:1, zoom:1`) | `20005` | `187` | `n/a (epoch reset)` | `0/0` | `0` |
| 3 | T4 `long_scrolling_list` | PASS | `11423.49` | `6` (`screenshot:1, scroll:4, click:1`) | `68323` | `643` | `n/a (epoch reset)` | `0/0` | `0` |
| 3 | T5 `keyboard_only_edit` | PASS | `7362.84` | `4` (`screenshot:1, press_key:3`) | `41446` | `255` | `n/a (epoch reset)` | `0/0` | `0` |
| 3 | T6 `confirmation_dialog` | PASS | `6529.66` | `3` (`screenshot:1, click:2`) | `30698` | `279` | `n/a (epoch reset)` | `0/0` | `0` |
| 3 | T8 `distant_screen_change` | PASS | `5889.92` | `4` (`screenshot:1, click:2, zoom:1`) | `31479` | `340` | `n/a (epoch reset)` | `0/0` | `0` |
| 4 | T1 `five_field_form` | PASS | `12049.84` | `5` (`screenshot:1, zoom:1, click:2, type_text:1`) | `43071` | `388` | `n/a (epoch reset)` | `0/0` | `0` |
| 4 | T2 `four_step_wizard` | PASS | `12504.82` | `9` (`screenshot:1, click:7, type_text:1`) | `69439` | `659` | `n/a (epoch reset)` | `0/0` | `0` |
| 4 | T3 `read_small_text` | PASS | `3737.38` | `2` (`screenshot:1, zoom:1`) | `19985` | `167` | `n/a (epoch reset)` | `0/0` | `0` |
| 4 | T4 `long_scrolling_list` | PASS | `26663.97` | `7` (`screenshot:4, scroll:2, click:1`) | `66826` | `510` | `n/a (epoch reset)` | `0/0` | `0` |
| 4 | T5 `keyboard_only_edit` | PASS | `8366.63` | `5` (`screenshot:1, press_key:2, type_text:1, zoom:1`) | `34648` | `341` | `n/a (epoch reset)` | `0/0` | `0` |
| 4 | T6 `confirmation_dialog` | PASS | `6610.20` | `3` (`screenshot:1, click:2`) | `30700` | `260` | `n/a (epoch reset)` | `0/0` | `0` |
| 4 | T8 `distant_screen_change` | PASS | `6491.81` | `4` (`screenshot:1, click:2, zoom:1`) | `31073` | `343` | `n/a (epoch reset)` | `0/0` | `0` |
| 5 | T1 `five_field_form` | PASS | `14265.29` | `5` (`screenshot:1, zoom:1, click:2, type_text:1`) | `34330` | `385` | `28.37` | `0/0` | `0` |
| 5 | T2 `four_step_wizard` | PASS | `85288.99` | `9` (`screenshot:1, click:7, type_text:1`) | `89669` | `726` | `1690.93` | `0/0` | `0` |
| 5 | T3 `read_small_text` | PASS | `3787.98` | `2` (`screenshot:1, zoom:1`) | `19989` | `168` | `8.71` | `0/0` | `0` |
| 5 | T4 `long_scrolling_list` | PASS | `7782.72` | `3` (`screenshot:1, scroll:1, click:1`) | `30754` | `234` | `19.30` | `0/0` | `0` |
| 5 | T5 `keyboard_only_edit` | PASS | `28072.81` | `7` (`screenshot:2, press_key:3, type_text:2`) | `54950` | `428` | `peer reconnect (-1810)` | `0/0` | `0` |
| 5 | T6 `confirmation_dialog` | PASS | `9117.99` | `3` (`screenshot:1, click:2`) | `30738` | `282` | `3.87` | `0/0` | `0` |
| 5 | T8 `distant_screen_change` | PASS | `8697.39` | `4` (`screenshot:1, click:2, zoom:1`) | `31514` | `343` | `19.72` | `0/0` | `0` |

#### Arm 2 (`0.5.26-exp10cap`, Rebased `e9d6e5f` + Ideas `1+2+3` + Capped Explicit Baseline & Forced Refresh)

| Seed | Task | Result | Wall (`ms`) | Tool Calls (Breakdown) | Input Tokens | Output Tokens | Viewer Frames Lost | `baseline` (`pass/elig`) | `batch_input` |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 1 | T1 `five_field_form` | PASS | `8967.08` | `3` (`screenshot:1, batch_input:1, click:1`) | `35538` | `385` | `n/a (epoch reset)` | `0/2` | `1` |
| 1 | T2 `four_step_wizard` | PASS | `13334.98` | `5` (`screenshot:1, batch_input:3, click:1`) | `61159` | `642` | `n/a (epoch reset)` | `0/4` | `3` |
| 1 | T3 `read_small_text` | PASS | `3799.83` | `2` (`screenshot:1, zoom:1`) | `23251` | `190` | `n/a (epoch reset)` | `0/0` | `0` |
| 1 | T4 `long_scrolling_list` | PASS | `10380.24` | `5` (`screenshot:1, scroll:2, drag:1, click:1`) | `61411` | `624` | `n/a (epoch reset)` | `0/4` | `0` |
| 1 | T5 `keyboard_only_edit` | PASS | `6864.17` | `4` (`screenshot:1, press_key:2, type_text:1`) | `37771` | `255` | `n/a (epoch reset)` | `0/3` | `0` |
| 1 | T6 `confirmation_dialog` | PASS | `6537.30` | `3` (`screenshot:1, click:2`) | `35138` | `271` | `n/a (epoch reset)` | `0/2` | `0` |
| 1 | T8 `distant_screen_change` | PASS | `6945.67` | `3` (`screenshot:1, batch_input:1, click:1`) | `33288` | `303` | `n/a (epoch reset)` | `0/2` | `1` |
| 2 | T1 `five_field_form` | PASS | `9692.10` | `3` (`screenshot:1, batch_input:1, click:1`) | `35529` | `384` | `n/a (epoch reset)` | `0/2` | `1` |
| 2 | T2 `four_step_wizard` | PASS | `13344.14` | `5` (`screenshot:1, batch_input:3, click:1`) | `61263` | `598` | `n/a (epoch reset)` | `0/4` | `3` |
| 2 | T3 `read_small_text` | PASS | `3664.13` | `2` (`screenshot:1, zoom:1`) | `23218` | `187` | `n/a (epoch reset)` | `0/0` | `0` |
| 2 | T4 `long_scrolling_list` | PASS | `10628.12` | `6` (`screenshot:2, scroll:3, click:1`) | `76442` | `626` | `n/a (epoch reset)` | `0/5` | `0` |
| 2 | T5 `keyboard_only_edit` | PASS | `6762.55` | `3` (`screenshot:1, batch_input:1, press_key:1`) | `35167` | `255` | `n/a (epoch reset)` | `0/2` | `1` |
| 2 | T6 `confirmation_dialog` | PASS | `5986.42` | `3` (`screenshot:1, click:2`) | `35124` | `260` | `n/a (epoch reset)` | `0/2` | `0` |
| 2 | T8 `distant_screen_change` | PASS | `5381.11` | `3` (`screenshot:1, batch_input:1, click:1`) | `33256` | `307` | `n/a (epoch reset)` | `0/2` | `1` |
| 3 | T1 `five_field_form` | PASS | `8629.20` | `3` (`screenshot:1, batch_input:1, click:1`) | `35482` | `371` | `n/a (epoch reset)` | `0/2` | `1` |
| 3 | T2 `four_step_wizard` | PASS | `11677.04` | `5` (`screenshot:1, batch_input:3, click:1`) | `61219` | `648` | `n/a (epoch reset)` | `0/4` | `3` |
| 3 | T3 `read_small_text` | PASS | `3978.95` | `2` (`screenshot:1, zoom:1`) | `23211` | `188` | `n/a (epoch reset)` | `0/0` | `0` |
| 3 | T4 `long_scrolling_list` | PASS | `10808.23` | `6` (`screenshot:1, scroll:4, click:1`) | `76496` | `620` | `n/a (epoch reset)` | `0/5` | `0` |
| 3 | T5 `keyboard_only_edit` | PASS | `6728.25` | `3` (`screenshot:1, batch_input:1, press_key:1`) | `35165` | `266` | `n/a (epoch reset)` | `0/2` | `1` |
| 3 | T6 `confirmation_dialog` | PASS | `5977.47` | `3` (`screenshot:1, click:2`) | `35125` | `280` | `n/a (epoch reset)` | `0/2` | `0` |
| 3 | T8 `distant_screen_change` | PASS | `5454.89` | `3` (`screenshot:1, batch_input:1, click:1`) | `33266` | `304` | `n/a (epoch reset)` | `0/2` | `1` |
| 4 | T1 `five_field_form` | PASS | `9141.87` | `3` (`screenshot:1, batch_input:1, click:1`) | `35529` | `388` | `n/a (epoch reset)` | `0/2` | `1` |
| 4 | T2 `four_step_wizard` | PASS | `11153.01` | `5` (`screenshot:1, batch_input:3, click:1`) | `61187` | `598` | `n/a (epoch reset)` | `0/4` | `3` |
| 4 | T3 `read_small_text` | PASS | `3545.64` | `2` (`screenshot:1, zoom:1`) | `23250` | `189` | `n/a (epoch reset)` | `0/0` | `0` |
| 4 | T4 `long_scrolling_list` | PASS | `6774.58` | `4` (`screenshot:1, scroll:2, click:1`) | `47523` | `372` | `n/a (epoch reset)` | `0/3` | `0` |
| 4 | T5 `keyboard_only_edit` | PASS | `4789.31` | `2` (`screenshot:1, batch_input:1`) | `24351` | `189` | `n/a (epoch reset)` | `0/1` | `1` |
| 4 | T6 `confirmation_dialog` | PASS | `5200.53` | `3` (`screenshot:1, click:2`) | `35114` | `260` | `n/a (epoch reset)` | `0/2` | `0` |
| 4 | T8 `distant_screen_change` | PASS | `5693.45` | `3` (`screenshot:1, batch_input:1, click:1`) | `33237` | `304` | `n/a (epoch reset)` | `0/2` | `1` |
| 5 | T1 `five_field_form` | PASS | `11816.71` | `3` (`screenshot:1, batch_input:1, click:1`) | `35574` | `375` | `8.57` | `0/2` | `1` |
| 5 | T2 `four_step_wizard` | PASS | `16599.09` | `5` (`screenshot:1, batch_input:3, click:1`) | `61499` | `638` | `5.08` | `0/4` | `3` |
| 5 | T3 `read_small_text` | PASS | `4018.83` | `2` (`screenshot:1, zoom:1`) | `23222` | `168` | `2.22` | `0/0` | `0` |
| 5 | T4 `long_scrolling_list` | PASS | `11207.22` | `3` (`screenshot:1, drag:1, click:1`) | `35416` | `356` | `3.83` | `0/2` | `0` |
| 5 | T5 `keyboard_only_edit` | PASS | `8793.96` | `3` (`screenshot:1, batch_input:1, press_key:1`) | `35227` | `246` | `5.65` | `0/2` | `1` |
| 5 | T6 `confirmation_dialog` | PASS | `9398.15` | `4` (`screenshot:2, click:2`) | `47394` | `343` | `1.84` | `0/3` | `0` |
| 5 | T8 `distant_screen_change` | PASS | `7284.60` | `3` (`screenshot:1, batch_input:1, click:1`) | `33259` | `307` | `peer reconnect (-2276)` | `0/2` | `1` |

---

## Keep-Bar Evaluation & Verdict

1. **Success count (`Arm 2 >= Arm 1 - 1`):** **PASS** (`35 / 35` vs `35 / 35`).
2. **Zero Arm 2 failures from stale pictures or missing regions:** **PASS** (`0` failures across `35` runs).
3. **Median wall time OR median input tokens drops by `>= 30%`:** **FAIL.**
   - Median `wallMs` dropped **`14.58%`** (`8,130.82 -> 6,945.67 ms` overall, `-10.26%` on Seeds `1..4`, `+3.07%` median / `-55.98%` mean on Seed `5`).
   - Median `totalInputTokens` **increased `2.61%`** (`34,330 -> 35,227` overall, `-7.57%` on Seeds `1..4`, `+12.38%` on Seed `5`).

### Verdict: **DROP** the Stacked Experimental MCP Features from Long-Term Fork Maintenance

### Mechanism & Engineering Takeaway

1. **Zero spontaneous adoption of opt-in `baseline` (`0 / 80` eligible calls):** When given only a task prompt and standard MCP tool descriptions, `claude-opus-5-5` never passed the optional `baseline` integer (`0.00%`), even though every tool result printed `Baseline: <N> (pass baseline: <N> for only the changed region)` and `MCP_INSTRUCTIONS` documented it. Making dirty-region deltas opt-in solves every correctness/compaction hazard, yet in unprompted real-agent use it means `100%` of screenshots remain full `1200x670` JPEGs while the extra `baseline` + `batch_input` schema definitions add `~1,600` input tokens per turn (`+16.1%` input tokens on 2-call `T3`).
2. **`batch_input` and `encoder_settle` help tail latency and viewer smoothness, not median LLM wall time:** `claude-opus-5-5` spontaneously adopted `batch_input` on `19 / 35` runs (`29` calls, cutting total MCP calls `-28.1%`), and on Seed `5` with a continuous `1080p30` viewer `encoder_settle` + `batch_input` cut mean viewer frame loss from `15.99` to `4.53` frames/task (`-71.7%`) and prevented Arm 1's `85.3 s` `T2` dithering-timeout stall (`16.6 s` on Arm 2). Even so, cloud LLM vision inference (`~2..3 s` per turn) dominates 3-to-5-turn interactive tasks, capping median wall-time improvement at `14.58%` (`< 30%`).
3. **What IS worth keeping:**
   - **In `Corb3t/mini`:** Keep `fix/signaling-socket-contention` (`e9d6e5f`, `0.5.26-sigfix`) as the resting fork base so Tailscale + local WebRTC viewers connect reliably (`100%`), and drop the `1,500+`-line experimental MCP branches (`exp/01`, `exp/02`, `exp/03`, `exp/08`, `exp/10`) rather than rebasing them across upstream releases.
   - **Upstream (`jetkvm/mini#266`):** A small `8x8` cell-mean tolerance (`|mean1 - mean0| <= 2`) in stock `settled_screenshot()` fixes the `1080p30` viewer-connected `1,200 ms` dithering timeout (`#266`) with zero schema growth, zero `controlArena` state, and zero client opt-in burden.

### Post-Run Device Restoration

`mac-mini-kvm` (`http://192.168.1.111`) was flashed back to the resting image `fix-signaling-wifi/jetkvm-mini.bin` (`0.5.26-sigfix` @ `e9d6e5f`, SHA-256 `03fec0d845100bd57d4acedde07cf1559c9e3f60e39bdeaa548a2534da5c676d`), Tailscale was confirmed `Running` / `online: true` (`100.123.147.117`), a browser WebRTC viewer session was confirmed decoding live `1080p30` video (`framesDecoded = 133`), and temporary evaluation services on `Mac-mini.local` were stopped.
