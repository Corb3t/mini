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
