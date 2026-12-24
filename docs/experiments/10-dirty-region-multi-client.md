# Experiment 10: Multi-Client Safety of the Dirty-Region Screenshot Baseline

## Code Audit of `exp/08-combined-mcp-123` (`e8d1908`)

1. **Where the baseline lives:**
   - File: `components/jetkvm_video/jetkvm_video_screenshot.c` (lines `84-106`, `447-575`).
   - Variable: `static screenshot_dirty_state_t *s_dirty`, lazily allocated once in `controlArena` PSRAM via `jetkvm_memory_policy_control_alloc(sizeof(*s_dirty))` under `s_call_mutex`.
   - Structure size: `s_dirty` holds **2 LRU slots** (`screenshot_dirty_slot_t slots[2]`), plus working buffers `probe[14400]` and `current[14400]` (`VIDEO_SCREENSHOT_GRID_MAX_COLS * VIDEO_SCREENSHOT_GRID_MAX_ROWS = 160 * 90 = 14,400` B per `8x8` luma cell grid), totaling `57,648` B in `controlArena`.
2. **What key it is stored under:**
   - File: `components/webrtc_transport/api_mcp.c` (lines `285-298`, `dirty_owner_tag()`).
   - Key formula: 32-bit FNV-1a hash of `run->call->identity.id` (`16`-hex-char / `8`-byte random persistent API token ID) concatenated with delimiter byte `0xff` and `run->call->header_agent` (the optional `X-JetKVM-Agent` HTTP request header, empty `""` when omitted). Zero hashes map to `1U`.
3. **Scope classification (global, per token, per MCP session, or per connection):**
   - **Per `(token_id, X-JetKVM-Agent)` pair inside a 2-slot LRU cache.**
   - It is **not global** across two distinct tokens (`A` and `B` hash to distinct non-zero `owner` tags and occupy `slots[0]` and `slots[1]`).
   - It is **not per MCP session**: `/api/mcp` issues no `Mcp-Session-Id` header, keeps no session table (`components/webrtc_transport/api_server.h:2-3`), and handling MCP `initialize` (`api_mcp.c:2538-2586`) does not clear or rotate `s_dirty`.
   - It is **not per TCP connection**: socket lifecycle has no link to `s_dirty`.

---

## Pre-Test Contract (Locked Before Writing Test Harness)

### Hypothesis

Because `s_dirty` keys its 2-slot LRU cache on `FNV-1a(token_id || 0xff || X-JetKVM-Agent)` rather than an MCP session ID or connection ID:
1. Two separate tokens `A` and `B` interleaving `screenshot` calls (`A -> screen change -> B -> A`, and swapped `B -> screen change -> A -> B`) will occupy `slots[0]` and `slots[1]` without colliding, and a third token `C` calling `zoom` (`request.dirty_region = false`) will not touch or evict `s_dirty->slots[0..1]`.
2. Revoking and recreating a token with the same name draws a fresh `8`-byte random `identity.id` (`esp_fill_random()` in `jetkvm_api_create_token()`), missing `s_dirty` and returning a full frame. Rebooting the Mini clears volatile PSRAM (`s_dirty == NULL`) and returns a full frame.
3. **Predicted failure mode:** When an MCP client disconnects and reconnects (new TCP connection plus a fresh MCP `initialize` handshake) using the **same token** (and same/empty `X-JetKVM-Agent`), its first `screenshot` call (`{}` without `full: true`) will hit the stale `s_dirty` slot from before the reconnect and return `unchanged` (or a partial crop) instead of a full frame, violating the reconnect full-frame requirement. Furthermore, more than 2 distinct tokens calling `screenshot` thrash the 2-slot LRU (evicting baselines back to full frames), and two client instances sharing one token without distinct `X-JetKVM-Agent` headers clobber each other's baseline and produce stale `unchanged` responses.

### Method

On `mac-mini-kvm` running `exp/08-combined-mcp-123` (`0.5.26-exp08on`, `1080p30`, static IDE workload with deterministic `mutate-badge` region updates on `Mac-mini.local`), mint three temporary API tokens (`A`, `B` with `control` role, `C` with `view` role, secrets held in process memory only and revoked in `finally`):
1. **Suite 1 (10 trials, `A -> Change -> B -> A`):**
   - Step 1: Token `A` calls `screenshot` with `{"full": true}`.
   - Step 2: Mutate `Mac-mini.local` `mutate-badge` to a new sequence/contrast state in a known screen region.
   - Step 3: Token `B` calls `screenshot` (`{}`).
   - Step 4: Token `A` calls `screenshot` (`{}`). Verify `A` receives a changed region covering the mutated badge (not `unchanged` and not a region missing the badge).
2. **Suite 2 (10 trials, swapped `B -> Change -> A -> B`):**
   - Repeat the 4-step sequence 10 times with `B` and `A` swapped.
3. **Suite 3 (10 trials, third token `C` calling `zoom` between steps):**
   - Repeat the 4-step sequence 10 times while token `C` calls `zoom` (`{"x": 640, "y": 260, "width": 320, "height": 240}`) after Step 1, after Step 2, and after Step 3.
4. **Lifecycle Case 1 (Reconnect with same token):**
   - Token `A` takes a full screenshot so its `s_dirty` slot is populated. Close the TCP socket, open a fresh TCP connection, run a fresh MCP `initialize` + `notifications/initialized` handshake with Token `A`, and call `screenshot` (`{}`). Check whether the response is a full `1200x670` frame.
5. **Lifecycle Case 2 (Revoke and recreate token with same name):**
   - Revoke Token `A` via `revokeApiToken`, create a new token via `createApiToken` with the exact same `name`, `role`, and `client`, run MCP `initialize`, and call `screenshot` (`{}`). Check whether the response is a full `1200x670` frame.
6. **Lifecycle Case 3 (Mini restart between Step 1 and Step 4):**
   - Token `A` takes a full screenshot (`Step 1`), mutate the host screen (`Step 2`), reboot `mac-mini-kvm`, wait for boot and HDMI lock, and call `screenshot` (`{}`) with Token `A`. Check whether the first screenshot after restart is a full `1200x670` frame.

### Decision Rule (Locked Before Testing)

Any single stale or missing region in the `3 x 10` multi-token trials, or any non-full first frame in the three lifecycle cases (same-token reconnect, same-name token revoke/recreate, Mini restart), is a **failure of the feature as built**. Do not average it away.

---

## Hardware Measurement Results (`exp/08-combined-mcp-123` @ `e8d1908`, `0.5.26-exp08on`)

- **Device:** `mac-mini-kvm` (`jetkvm-mini-wireless`, `http://192.168.1.111`, device ID `80f1b2dbb4ec`).
- **Firmware Image:** `exp08-on-wifi/jetkvm-mini.bin` (`0.5.26-exp08on`, `6,166,464` B, SHA-256 `4005148c7b68c0e8449766772ddc743bbd94b68e1103867bfde5530249295e3e`).
- **Workload & Ground-Truth Mutated Region:** `1920x1080@30` static IDE workload (`1200x670` scaled screenshot). Pre-suite calibration measured `#mutate-badge` at **`{"x": 992, "y": 16, "width": 208, "height": 64}`** in `1200x670` screenshot coordinates. All temporary tokens (`A`, `B`, `C`) were revoked on completion.

### 1. Multi-Token Interleaving Suites (`3 x 10` Trials)

| Suite | Order | Trials Passed | Step 1 Full (`1200x670`) Wall Mean (Spread) | Step 3 Other-Token `screenshot` Wall Mean (Spread) | Step 4 Target-Token `screenshot` Wall Mean (Spread) | Step 4 Returned Region (`n = 10`) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Suite 1** | `A (full) -> Change -> B -> A` | **`10 / 10` PASS** | `109.27 ms` (`58.88 ms`) | `84.69 ms` (`49.66 ms`) | `86.87 ms` (`35.49 ms`) | `992,16 208x64` on all `10 / 10` |
| **Suite 2** | `B (full) -> Change -> A -> B` | **`10 / 10` PASS** | `250.22 ms` (`1,372.71 ms`) | `83.00 ms` (`36.27 ms`) | `89.22 ms` (`44.81 ms`) | `992,16 208x64` on all `10 / 10` |
| **Suite 3** | `A (full) -> Change -> B -> A` + Token `C` `zoom` | **`10 / 10` PASS** | `195.20 ms` (`762.79 ms`) | `77.55 ms` (`7.91 ms`) | `111.28 ms` (`298.85 ms`) | `992,16 208x64` on all `10 / 10` |

#### Raw Wall Times (`ms`, `n = 10` per Suite)

- **Suite 1 (`A -> Change -> B -> A`):**
  - Step 1 (`A` full `1200x670`): `[94.62, 112.98, 96.06, 98.19, 100.95, 124.37, 126.93, 92.74, 151.62, 94.21]`
  - Step 3 (`B` `screenshot`): `[118.84, 88.87, 70.11, 104.50, 75.42, 79.25, 69.18, 75.61, 80.16, 84.95]` (Trial 1 returned `B`'s initial `1200x670` full frame, while Trials `2..10` returned `B`'s `992,16 208x64` crop)
  - Step 4 (`A` `screenshot`): `[82.92, 99.50, 67.90, 97.88, 95.74, 98.49, 66.87, 102.36, 67.09, 89.98]` (`10 / 10` returned `208x64` JPEG at `992,16`)
- **Suite 2 (`B -> Change -> A -> B`):**
  - Step 1 (`B` full `1200x670`): `[130.42, 129.37, 123.58, 99.10, 1466.65, 131.67, 127.73, 93.94, 97.04, 102.72]`
  - Step 3 (`A` `screenshot`): `[71.57, 65.09, 72.99, 101.36, 97.64, 89.59, 72.83, 77.58, 99.89, 81.46]` (`10 / 10` returned `208x64` JPEG at `992,16`)
  - Step 4 (`B` `screenshot`): `[99.15, 109.16, 98.47, 100.13, 73.43, 101.36, 64.74, 98.08, 64.35, 83.30]` (`10 / 10` returned `208x64` JPEG at `992,16`)
- **Suite 3 (`A -> Change -> B -> A` with Token `C` calling `zoom` `640,260 320x240` after Steps 1, 2, and 3):**
  - Step 1 (`A` full `1200x670`): `[100.17, 97.14, 859.93, 127.18, 132.35, 126.96, 116.04, 132.50, 130.60, 129.12]`
  - Step 3 (`B` `screenshot`): `[77.72, 77.46, 74.80, 78.59, 77.05, 76.47, 75.05, 76.40, 79.29, 82.71]` (`10 / 10` returned `208x64` JPEG at `992,16`)
  - Step 4 (`A` `screenshot`): `[109.43, 373.07, 77.40, 75.50, 77.94, 91.27, 77.79, 74.22, 76.31, 79.84]` (`10 / 10` returned `208x64` JPEG at `992,16`, all `30` interleaved `C` `zoom` calls succeeded without touching `s_dirty`)

### 2. Three Lifecycle Cases (First `screenshot` Afterward Must Be a Full Frame)

| Lifecycle Case | Measured Response on First `screenshot` (`{}`) | Returned JPEG Dimensions | `Mcp-Session-Id` Header | Verdict |
| :--- | :--- | :--- | :--- | :--- |
| **Case 1: Client reconnects with the same token (`A`)** | `"The screen is 1920x1080 (1200x670 screenshot). Changed region: 0,0 0x0 (unchanged)."` | **None (`hasImage: false`)** | `null` (not implemented) | **FAIL** |
| **Case 2: Token revoked and recreated with same name (`exp10-agent-a`)** | `"The screen is 1920x1080 and this image is 1200x670. Give coordinates as pixels in this image."` (`oldId = 94493aa4c5011b4e`, `newId = bff35885c6b12a81`) | **`1200 x 670` (full frame)** | `null` | **PASS** |
| **Case 3: Mini restart between Step 1 and Step 4 (`reboot({"force": true})`)** | `"The screen is 1920x1080 and this image is 1200x670. Give coordinates as pixels in this image."` (`uptimeMs: 28,711 -> 20,703`) | **`1200 x 670` (full frame)** | `null` | **PASS** |

### 3. Supplementary Boundary Checks

1. **Two concurrent MCP client processes sharing one token (`A`) with no `X-JetKVM-Agent` header (STALE FAILURE CONFIRMED):**
   - Process 1 took `screenshot({"full": true})` (`1200x670`).
   - Host screen mutated (`SEQ_032_SHARED_TOKEN_RACE_CLR`).
   - Process 2 (separate TCP socket, separate `initialize`, same token `A`) called `screenshot({})` and received `Changed region: 992,16 208x64`, overwriting Token `A`'s single `s_dirty` slot.
   - Process 1 called `screenshot({})` and received **`Changed region: 0,0 0x0 (unchanged)`** while still holding the pre-mutation screen.
2. **Three distinct tokens (`A`, `B`, `C`) all calling `screenshot` against the 2-slot LRU (SAFE PERFORMANCE EVICTION CONFIRMED):**
   - Token `A` (`full: true`) -> Token `B` (`full: true`) -> Token `C` (`{}`) evicted `A`'s slot from `slots[2]`.
   - Token `A`'s next `screenshot({})` missed `slots[2]` and safely fell back to a full `1200x670` JPEG (no stale or missing region, though dirty-region bandwidth savings vanish whenever `>= 3` tokens poll `screenshot`).

---

## Overall Verdict

**FAIL as built** under the locked Decision Rule.

While two distinct tokens `A` and `B` never clobber each other (`30 / 30` interleaved trials passed), token revoke/recreate draws a fresh random `identity.id` (`PASS`), and Mini reboot clears `s_dirty` (`PASS`), **reconnecting an MCP client with the same token (`Lifecycle Case 1`) fails**: after a fresh TCP connection and fresh MCP `initialize` handshake, the client's first `screenshot({})` hits the pre-reconnect `(token_id, header_agent)` slot in `s_dirty` and returns `0,0 0x0 (unchanged)` with no JPEG instead of a full frame. Two concurrent MCP sessions sharing one token also overwrite each other's baseline and return stale `unchanged` results.

---

## Smallest Design That Fixes It (Not Implemented)

### Mechanism: Bind Dirty Baselines to Standard MCP `Mcp-Session-Id` Issued on `initialize`

1. **Mint `Mcp-Session-Id` on `initialize` (`components/webrtc_transport/api_mcp.c` + `api_http.c`):**
   - When `api_mcp_handle()` processes `"initialize"`, draw a non-zero 64-bit random session ID (`uint64_t session_id`, `esp_fill_random(&session_id, sizeof(session_id))`) and emit the standard MCP Streamable HTTP response header `Mcp-Session-Id: <16-lowercase-hex>`.
   - Record `(session_id, token_id_u64)` in the dirty-baseline LRU table with `valid = false` (or lazily bind on first `screenshot` only when `Mcp-Session-Id` is echoed and authenticated under the same `call->identity.id`).
2. **Require `(call->identity.id, Mcp-Session-Id)` match for dirty-region comparison:**
   - In `api_handler()`, read the incoming `Mcp-Session-Id` request header (`16` hex chars -> `uint64_t session_id`, `0` if absent or malformed).
   - On `screenshot` (`{}` without `full: true`):
     - If `session_id == 0` (stateless caller that omitted `Mcp-Session-Id`), run with `dirty_region = false` and return a full frame.
     - If `session_id != 0`, look up the slot whose `(token_id_u64, session_id)` matches **both** the authenticated token's 8-byte `identity.id` (preventing cross-token session probing) and `session_id`.
     - On a miss (first `screenshot` after `initialize`, reconnect with the same token, revoked/recreated token, Mini reboot, or LRU eviction), return a full frame and store the new `160 x 90` tile grid under `(token_id_u64, session_id)`.
     - On `DELETE /api/mcp` with `Mcp-Session-Id` (or when `revokeApiToken` removes `token_id_u64`), clear matching slots immediately.
3. **Why this is minimal and complete:**
   - Uses the MCP specification's own session header (`Mcp-Session-Id`), requiring zero custom client configuration (unlike `X-JetKVM-Agent`).
   - Fixes `Lifecycle Case 1` (reconnect runs `initialize` -> new `Mcp-Session-Id` -> guaranteed full first frame).
   - Fixes concurrent clients sharing one token (each `initialize` gets its own `Mcp-Session-Id` -> isolated baselines).
   - Preserves `Lifecycle Case 2` (token revoke/recreate changes `token_id_u64`) and `Lifecycle Case 3` (reboot clears `controlArena`).

### Exact Memory Cost per Client Against `controlArena`

Each per-session baseline slot (`screenshot_dirty_session_slot_t`) contains:
- `uint64_t session_id` (`8` B)
- `uint64_t token_id` (`8` B, raw 8 bytes of the 16-hex-char `identity.id`)
- `uint32_t last_seq` (`4` B)
- `uint16_t width` (`2` B)
- `uint16_t height` (`2` B)
- `uint8_t grid[14400]` (`14,400` B, `160 x 90` `8x8` luma averages)
- **Exact marginal cost per client slot:** **`14,424` B (`14.086 KiB`)** (`0` padding bytes).

Fixed shared working storage in `s_dirty` (independent of slot count `N`):
- `uint32_t seq` + probe metadata (`16` B) + `uint8_t probe[14400]` (`14,400` B) + `uint8_t current[14400]` (`14,400` B) = **`28,816` B (`28.141 KiB`)**.

Comparison against `controlArena` (`JETKVM_MEMORY_CONTROL_ARENA_BYTES = 1,310,720` B = `1,280 KiB`, logical `JETKVM_MEMORY_CONTROL_RUNTIME_HEADROOM_BYTES = 524,288` B = `512 KiB`, measured `controlArenaMinimum = 1,215,464` B on `0.5.26-exp08on`):

| Concurrent Session Slots (`N`) | Total `s_dirty` Bytes (`28,816 + 14,424 * N`) | Delta vs Current 2-Slot `s_dirty` (`57,648` B) | Share of `512 KiB` `controlRuntimeHeadroom` | Share of `1,280 KiB` `controlArena` | Remaining `controlArenaMinimum` |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`N = 2`** | `57,664` B (`56.31 KiB`) | `+16` B | `11.00%` | `4.40%` | `1,215,448` B (`1,186.96 KiB`) |
| **`N = 4`** (recommended default) | `86,512` B (`84.48 KiB`) | `+28,864` B (`+28.19 KiB`) | `16.50%` | `6.60%` | `1,186,600` B (`1,158.79 KiB`) |
| **`N = 8`** | `144,208` B (`140.83 KiB`) | `+86,560` B (`+84.53 KiB`) | `27.51%` | `11.00%` | `1,128,904` B (`1,102.45 KiB`) |
| **`N = 16`** (`JETKVM_API_TOKEN_MAX`) | `259,600` B (`253.52 KiB`) | `+201,952` B (`+197.22 KiB`) | `49.51%` | `19.81%` | `1,013,512` B (`989.76 KiB`) |

`N = 4` slots (`86,512` B total, `14,424` B per client, `16.50%` of `controlRuntimeHeadroom`) covers 4 concurrent MCP agent sessions without LRU thrashing while keeping over `1.15 MiB` free at `controlArena` low-water mark. Exceeding `N` concurrent sessions degrades gracefully to full-frame screenshots via LRU eviction and never produces a stale or missing region.

---

## Implemented Fix & Hardware Verification: Explicit Per-Call `baseline` Capability Token (`exp/10-explicit-baseline-mcp`)

### Why Opt-In Per-Call `baseline` Beats `Mcp-Session-Id`

An HTTP session header (`Mcp-Session-Id`) fixes reconnects and separate sessions sharing a token, yet still guesses what image the model currently holds in context. When a long agent session compacts its context window, the earlier full-frame JPEG disappears from model memory while the HTTP session remains alive and the server keeps returning deltas against a forgotten frame.

Making delta screenshots **opt-in per call via an explicit `baseline` integer** closes that gap along with reconnect, shared tokens, forked subagents, eviction, and reboot under one invariant: **the server never returns `unchanged` or a crop unless the caller presents the live capability number from the exact frame it holds.**

### Implementation Summary (`exp/10-explicit-baseline-mcp`, `CONFIG_JETKVM_EXP_EXPLICIT_BASELINE_MCP`, `default n`)

Built on top of `exp/08-combined-mcp-123` (`e8d1908`) across four files (`components/webrtc_transport/Kconfig`, `components/jetkvm_video/include/jetkvm_video.h`, `components/jetkvm_video/jetkvm_video_screenshot.c`, and `components/webrtc_transport/api_mcp.c`):

1. **4-Slot `controlArena` LRU (`86,512` B total):**
   - `VIDEO_SCREENSHOT_BASELINE_SLOTS = 4U`, `sizeof(screenshot_dirty_slot_t) = 14,424` B (`uint64_t token_key`, `uint32_t baseline_id`, `uint32_t last_seq`, `uint16_t width`, `uint16_t height`, `uint8_t grid[14400]`, plus `4` B alignment tail), plus `28,816` B shared working buffers (`probe[14400]` and `current[14400]`), allocated once in `controlArena`.
2. **Boot-Random Seed + `(token_key, baseline_id)` Binding:**
   - `s_dirty->next_baseline` seeds at allocation from `100000U + (esp_random() % 800000000U)` (`100000..999999999`, positive 9-digit integers exact in IEEE-754 `double` and `int32_t`).
   - Slot lookup requires matching `baseline_id`, 64-bit FNV-1a `token_key` of `call->identity.id`, `plan->width`, and `plan->height`. Any omitted, `null`, `<= 0`, unknown, evicted, cross-token, or pre-reboot `baseline` misses `s_dirty->slots[0..3]` and encodes a full frame into the LRU victim slot.
3. **Single-Use Rotation on Every Capture:**
   - Every successful capture (full frame, dirty crop, or `0,0 0x0 unchanged`) advances `next_baseline_id()` and overwrites `slot->baseline_id` with the new number, retiring the consumed number immediately. Two forked subagents inheriting the same `baseline` from a parent prompt cannot clobber each other: the first consumes `B -> B_next1`, and the second presenting retired `B` automatically receives a full frame (`B_next2`).
4. **Uniform Tool Schema & Self-Prompting Result Text:**
   - Optional `baseline` (`type: "integer"`) added to `screenshot`, `click`, `move_mouse`, `drag`, `scroll`, `type_text`, `paste_text`, `press_key`, `batch_input`, and `power`, validated in `call_tool()` before executing any HID side effects (non-integer values fail cleanly with `"baseline must be an integer"`).
   - On `batch_input`, omitting `screenshot` defaults to `"region"` when `baseline` is provided and `"full"` when `baseline` is omitted.
   - Every screenshot result appends `Baseline: <N> (pass baseline: <N> for only the changed region)`.

### Hardware Verification Results (`0.5.26-exp10on`, `1a7f88a`)

- **Device:** `mac-mini-kvm` (`http://192.168.1.111`, device ID `80f1b2dbb4ec`).
- **Firmware Image:** `exp10-on-wifi/jetkvm-mini.bin` (`0.5.26-exp10on`, `6,164,784` B, SHA-256 `8c3f905a7d4c081c9f425e21d7bad18b3d6942920cf9531ba1a2eb74695f58b4`, ELF SHA-256 `ab6c8fd2026c87fb046326d5de8c4dfb680134e1c85e26eba99653c8f0d69ea7`).
- **Workload:** `1920x1080@30` static IDE workload (`1200x670` scaled screenshot), `#mutate-badge` calibrated at `{"x": 992, "y": 16, "width": 208, "height": 64}`. Five temporary API tokens (`A..E`) were minted and revoked on completion.

#### 1. Multi-Token Interleaving Suites (`3 x 10` Trials)

Step 1 calls `screenshot({})` (no `baseline`, receiving a full `1200x670` frame and `B_1`), Step 2 mutates `#mutate-badge`, Step 3 exercises the second token (alternating full `{}` on odd trials and `{baseline}` delta on even trials), and Step 4 calls `screenshot({baseline: B_1})` on the target token.

| Suite | Order | Trials Passed | Step 1 Full (`1200x670`) Wall Mean (Spread) | Step 3 Other-Token `screenshot` Wall Mean (Spread) | Step 4 Target-Token `screenshot({baseline})` Wall Mean (Spread) | Step 4 Returned Region & Rotation (`n = 10`) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Suite 1** | `A -> Change -> B -> A(baseline)` | **`10 / 10` PASS** | `112.59 ms` (`42.43 ms`) | `92.73 ms` (`52.63 ms`) | `77.16 ms` (`32.00 ms`) | `992,16 208x64` + rotated `Baseline` on `10 / 10` |
| **Suite 2** | `B -> Change -> A -> B(baseline)` | **`10 / 10` PASS** | `115.11 ms` (`44.93 ms`) | `88.20 ms` (`37.91 ms`) | `76.59 ms` (`35.77 ms`) | `992,16 208x64` + rotated `Baseline` on `10 / 10` |
| **Suite 3** | `A -> Change -> B -> A(baseline)` + Token `C` `zoom` | **`10 / 10` PASS** | `107.90 ms` (`36.43 ms`) | `94.42 ms` (`66.51 ms`) | `78.32 ms` (`6.24 ms`) | `992,16 208x64` + rotated `Baseline` on `10 / 10` |

Raw wall times (`ms`, `n = 10` per suite):
- **Suite 1:**
  - Step 1 (`A` full): `[124.18, 132.60, 93.38, 131.00, 99.45, 125.34, 94.93, 118.71, 90.17, 116.09]`
  - Step 3 (`B` interleaved): `[120.88, 68.25, 97.36, 98.70, 94.26, 91.05, 106.32, 74.92, 103.21, 72.33]`
  - Step 4 (`A` delta): `[81.97, 67.05, 71.20, 99.05, 73.06, 82.45, 79.31, 68.18, 82.15, 67.14]`
- **Suite 2:**
  - Step 1 (`B` full): `[93.52, 138.01, 98.33, 119.73, 93.08, 128.88, 99.12, 132.51, 129.47, 118.42]`
  - Step 3 (`A` interleaved): `[99.43, 65.38, 103.29, 74.65, 102.03, 99.70, 103.26, 69.52, 96.11, 68.61]`
  - Step 4 (`B` delta): `[67.72, 67.76, 78.92, 67.27, 72.51, 65.78, 65.79, 101.55, 82.33, 96.25]`
- **Suite 3 (`30 / 30` interleaved `C` `zoom` calls succeeded):**
  - Step 1 (`A` full): `[102.47, 96.01, 131.59, 95.66, 100.14, 97.78, 98.28, 95.16, 131.44, 130.47]`
  - Step 3 (`B` interleaved): `[110.75, 76.60, 109.48, 77.89, 134.37, 67.86, 112.04, 76.58, 102.72, 75.90]`
  - Step 4 (`A` delta): `[77.94, 81.21, 78.54, 77.19, 78.59, 79.21, 74.97, 80.03, 78.99, 76.51]`

#### 2. Lifecycle & Capability-Token Safety Matrix (`All Checks PASS`)

| Safety / Lifecycle Check | Test Sequence Executed on Hardware | Observed Result | Verdict |
| :--- | :--- | :--- | :--- |
| **Lifecycle Case 1: Same-token reconnect** *(failed on `exp/08`)* | Prime `A` (`unchanged` confirmed live), close TCP socket, fresh `initialize`, call `screenshot({})` | Returned full `1200x670` JPEG + fresh `Baseline: 409331343` | **PASS** |
| **Lifecycle Case 2: Same-name token revoke + recreate** | Revoke `2c8fced2f4b1c24c`, recreate `exp10-agent-a` (`e87d10f1ff3f3804`), test both old `baseline` replay and `{}` | Both returned full `1200x670` JPEGs | **PASS** |
| **Lifecycle Case 3: Mini restart between Step 1 & Step 4** | Prime `B = 409331371`, mutate screen, `reboot({"force": true})` (`uptimeMs: 153,132 -> 20,372`), replay `baseline: 409331371` and `{}` | Boot seed rotated to `671783175`, both calls returned full `1200x670` JPEGs | **PASS** |
| **Shared-token 2-process isolation** *(failed on `exp/08`)* | Two separate clients sharing Token `A` take `screenshot({})` (`B_1 != B_2`), screen mutates, Process 2 takes delta, Process 1 takes delta | Both Process 2 and Process 1 received `992,16 208x64` crops (no stale `unchanged`) | **PASS** |
| **Forked-subagent single-use rotation** | Two clients sharing Token `A` both pass the exact same inherited `baseline: B_parent` after screen change | Child 1 consumed `B_parent` and got `992,16 208x64` crop, Child 2 replaying `B_parent` got a full `1200x670` frame | **PASS** |
| **Unchanged-call rotation** | `screenshot({})` -> `B_0`, static `screenshot({baseline: B_0})` -> `0,0 0x0 (unchanged)` + `B_1`, then replay `B_0` | `B_1 != B_0` on `unchanged`, replaying retired `B_0` returned a full `1200x670` frame | **PASS** |
| **Cross-token capability binding** | Token `B` passes Token `A`'s live `baseline: 409331323` after screen mutation, then Token `A` passes `409331323` | Token `B` missed (`token_key` mismatch) and got full `1200x670` without consuming `A`'s slot, Token `A` then got its `208x64` crop | **PASS** |
| **4-slot concurrent LRU + 5th-client eviction** | `A, B, C, D` take full frames, screen mutates, all 4 pass `baseline`, then 5th token `E` takes full frame and screen mutates again | All `4 / 4` (`A..D`) hit `208x64` delta crops concurrently, `E` evicted oldest `A`, `B..E` (`4 / 4`) hit deltas, evicted `A` safely received full `1200x670` | **PASS** |
| **Context compaction & action-tool `baseline`** | Omit `baseline` on same socket while slot is warm, pass unknown `87654321`, `click` without `baseline`, then `click` with `baseline` after mutation | Omitted/unknown returned full `1200x670`, `click` without `baseline` returned full `1200x670`, `click` with `baseline` returned `208x64` crop + rotated `Baseline` | **PASS** |
| **Schema & input validation** | `tools/list` across all 10 tools + `baseline: "not_an_int"`, `42.5`, `0`, `-7`, `null` | All 10 tools advertise optional integer `baseline`, strings/floats fail with `"baseline must be an integer"`, `0`/`-7`/`null` return full `1200x670` | **PASS** |

#### 3. Stacked Performance (`1080p30` Active WebRTC Viewer, `n = 3`) & Memory Headroom (`combined_load` Short)

- **5-step explicit-baseline MCP sequence (`1080p30` viewer connected, `n = 3`):**
  - Mean delta response bytes: **`5,312.7` B** (spread `4,145` B, raw `[8072, 3939, 3927]` B, `-92.8%` vs `74,021` B full frames).
  - Total 5-step viewer frames lost: **`3.653` frames** (spread `1.260`, raw `[3.78, 2.96, 4.22]`), mean delta-step viewer frames lost **`0.727` frames/step** (spread `0.213`, raw `[0.853, 0.640, 0.688]`).
  - Mean delta-step wall time (including two settled input steps): **`787.11 ms`** (spread `242.60 ms`, raw `[696.66, 939.26, 725.42]`).
- **10-step `batch_input({steps, baseline})` (`1080p30` viewer connected, `n = 3`):**
  - Wall time: **`1,096.66 ms`** (spread `51.94 ms`, raw `[1077.02, 1128.96, 1084.00]`, matching `exp/08`'s `1,087.6 ms`, `14.56x` faster than stock `15,964.5 ms`).
  - Payload bytes: **`15,314.7` B** (spread `536` B, raw `[15672, 15136, 15136]` B for the `752x400` dirty box at `48,80`, `-94.4%` vs `272.5 KB` sequential).
  - Viewer frames lost: **`1.457` frames** (spread `0.590`, raw `[1.20, 1.79, 1.38]`, `-98.4%` vs `89.90` sequential).
- **Measured `controlArena` Cost & `combined_load --list=short`:**
  - With all `4` baseline slots active (`86,512` B `s_dirty` allocated in `controlArena`), `/webrtc/stats` reported `controlArenaFree = 1,180,504` B (`1,152.84 KiB`), `controlArenaMinimum = 1,133,400` B (`1,106.84 KiB` low-water free out of `1,310,720` B), `controlAllocationFailures = 0`, and `admissionDenials = 0`.
  - With `s_dirty` primed in `controlArena` prior to starting the walk, `tools/combined_load/run.sh --list=short` completed in **`3m23s`** with **`PASS`**, **`USABILITY: no glitch`**, and **`1,986 KiB/s`** median upload throughput.
- **Wrap-Up Device State:** `mac-mini-kvm` was restored to starting firmware `stock-029bedb-wifi/jetkvm-mini.bin` (`0.5.26-g0d04c`, SHA-256 `ffe1347f508c1c6bf53d97fce69a474f4ef92e9c5ca84bcb6b015041b68ce9c1`, `appElfSha256 = 17b2f5bf...`) with Tailscale re-enabled and live `1920x1080@30` MCP `screenshot` verified.

---

## Step 2 Addendum: Per-Token Slot Cap (`2 / 4`) and Forced Full-Frame Refresh (`10` Deltas or `60 s`)

### Pre-Code Contract (Locked Before Writing C Code)

#### Locked Parameters (Do Not Tune)

1. **Base branch:** Rebased onto `fix/signaling-socket-contention` (`e9d6e5f`) on branch `exp/10-capped-explicit-baseline` so all testing runs with **Tailscale ON** and an active WebRTC viewer.
2. **Per-token slot cap (`2` of `4` slots):**
   - `VIDEO_SCREENSHOT_BASELINE_SLOTS = 4U`, `VIDEO_SCREENSHOT_MAX_SLOTS_PER_TOKEN = 2U`.
   - One token (`token_key`) may hold at most `2` of the `4` baseline slots.
   - When a token already holds `2` slots and needs a third slot (`slot == NULL`), firmware evicts that same token's oldest slot (`min last_seq` for `token_key`) and never evicts another token's slot.
   - When a token holds `1` slot and needs a second slot, it takes a free (`baseline_id == 0U`) or `>= 60 s`-expired slot if one exists. When all other slots belong to live (`< 60 s`) tokens, it reuses its own existing slot rather than evicting another live token.
   - Cross-token eviction of a live slot occurs only when the requesting token currently holds `0` slots (`owned_count == 0`) and all `4` slots are occupied, preferring the oldest slot of any token currently holding `2` slots before falling back to global LRU oldest.
3. **Forced full-frame refresh (`10` consecutive deltas or `60 s` age):**
   - `VIDEO_SCREENSHOT_MAX_CONSECUTIVE_DELTAS = 10U`, `VIDEO_SCREENSHOT_MAX_FULL_AGE_US = (60LL * 1000000LL)`.
   - Each slot records `uint8_t delta_count` (`0` on every full frame, incremented by `1` on each cropped or `unchanged` delta response) and `int64_t full_time_us` (`esp_timer_get_time()` timestamp of that chain's last full frame).
   - When a call presents a matching `(token_key, baseline_id, width, height)` slot whose `delta_count >= 10U` (chain has produced `10` consecutive deltas, so this `11`th delta request in the chain triggers refresh) **or** `(now_us - slot->full_time_us) >= 60,000,000 us`, firmware encodes a full frame, resets `delta_count = 0U` and `full_time_us = now_us`, rotates `slot->baseline_id`, sets `screenshot->dirty_scheduled_full = true`, and emits `"scheduled full frame"` plus the new `Baseline` number in the tool text.

#### Hypothesis

1. Under a `500 ms` noisy polling token `M` calling `screenshot({})` without `baseline`, `M` is confined to its own slot(s) and never evicts concurrent delta chains on tokens `A`, `B`, and `C` (`10 / 10` trials).
2. Opening three concurrent chains under one token evicts that token's own oldest chain on the third open while leaving other tokens' slots intact (`10 / 10` trials).
3. After seeding a chain (`delta_count = 0`) and issuing `10` consecutive delta calls (`delta_count` reaching `10`), the `11`th call passing `baseline` in that chain returns a scheduled full frame with a new `Baseline` (`10 / 10` trials), as does any delta request made at `61` seconds (`>= 60 s`) after the chain's last full frame (`10 / 10` trials).
4. All Experiment 10 safety and lifecycle invariants continue to pass `100%` with Tailscale enabled, `s_dirty` grows by `+32` B (`86,512 -> 86,544` B in `controlArena`), and `combined_load --list=short` passes with Tailscale ON.

#### Method

On `mac-mini-kvm` running `exp/10-capped-explicit-baseline` with **Tailscale ON**:
1. **Noisy client (`10` trials):** Start background loop on Token `M` calling `screenshot({})` (no `baseline`) every `500 ms`. Concurrently run `10` trials where Tokens `A`, `B`, and `C` each seed a chain, mutate `#mutate-badge`, and execute delta steps passing their respective `baseline` numbers. Verify `A`, `B`, and `C` receive deltas (never evicted to full frames) on every eligible step across all `10` trials.
2. **Same-token cap (`10` trials):** While Tokens `B` and `C` hold live baselines, Token `A` opens three chains (`c1`, `c2`, `c3` via `screenshot({})`). Mutate `#mutate-badge` and call `screenshot({baseline})` on `c1`, `c2`, `c3`, `B`, and `C`. Verify `c1` (oldest of `A`) was evicted to a full frame while `c2`, `c3`, `B`, and `C` all return valid deltas (`10 / 10`).
3. **Refresh by count (`10` trials):** Seed a chain with `screenshot({})`, execute `10` consecutive delta calls (`1..10` passing rotated `baseline`), and execute the `11`th call passing `baseline`. Verify calls `1..10` return deltas and call `11` returns a `1200x670` full frame whose text announces a scheduled full frame and a rotated `Baseline` (`10 / 10`).
4. **Refresh by age (`10` trials):** Seed chains (`4 + 4 + 2 = 10` trials across `3` waves of `61.2 s` using up to `4` distinct tokens concurrently), wait `61` seconds, and request `{baseline}`. Verify all `10 / 10` return a `1200x670` scheduled full frame with a rotated `Baseline` (plus a `< 60 s` control confirming deltas still hit before `60 s`).
5. **Full Experiment 10 safety matrix + Tailscale-ON `combined_load --list=short`:** Rerun all `3 x 10` interleaving suites, cross-token isolation, shared-token 2-process, forked-subagent single-use rotation, compaction, reconnect, revoke/recreate, Mini restart, record `controlArena` telemetry, and run `tools/combined_load/run.sh --list=short` with Tailscale ON.

#### Decision Rule (Locked Before Coding)

Any single failure in the `4 x 10` cap/refresh suites, any single stale or missing region in the Experiment 10 safety matrix, or any glitch/failure in Tailscale-ON `combined_load --list=short` fails the build. Do not tune parameters after seeing data.

### Hardware Measurement Results (`exp/10-capped-explicit-baseline` @ `00e2a86`, `0.5.26-exp10cap`, Tailscale ON)

- **Resting Image Baseline (`fix/signaling-socket-contention` @ `e9d6e5f`):** `fix-signaling-wifi/jetkvm-mini.bin` (`0.5.26-sigfix`, `6,156,592` B, SHA-256 `03fec0d845100bd57d4acedde07cf1559c9e3f60e39bdeaa548a2534da5c676d`, ELF SHA-256 `f9aaf271...`). Verified **Tailscale ON** (`backendState = "Running"`, `online = true`, `100.123.147.117`) and an active browser WebRTC viewer connecting and decoding `1080p30` video (`connectToVideoMs = 5,231 ms` initial, `3,981 ms` post-test restore, `controlArenaMinimum = 1,065,208` B).
- **Capped Explicit-Baseline Firmware Image:** `exp10-capped-on-wifi/jetkvm-mini.bin` (`0.5.26-exp10cap`, `6,168,864` B, SHA-256 `8ae401a4f41c40d1b0d5df5b9fc12502777c018359817b04a61acacab38605de`, ELF SHA-256 `d385c46b...`). All tests below ran with **Tailscale ON** (`backendState = "Running"`, `online = true`) and an active `1080p30` WebRTC viewer connected.

#### 1. Slot Cap and Forced Refresh Suites (`4 x 10` Trials)

| Suite | Trials Passed | Key Raw Measurements & Observed Behavior | Verdict |
| :--- | :--- | :--- | :--- |
| **1. Same-token slot cap (`2 / 4`)** | **`10 / 10` PASS** | Token `A` opened 3 chains (`c1, c2, c3`) while Tokens `B` and `C` held live baselines. On `10 / 10` trials, `c3` evicted `A`'s own oldest chain `c1` (returning a non-scheduled `1200x670` full frame on `c1`), while `c2`, `c3`, `B`, and `C` all returned `992,16 208x64` delta crops. | **PASS** |
| **2. Noisy client (`M` @ `500 ms` no-baseline)** | **`10 / 10` PASS** | Token `M` fired **`68` full-frame `screenshot({})` calls** (`0` errors, per-trial counts `[6, 7, 7, 7, 5, 6, 9, 5, 6, 7]`, mean `6.5`, spread `4`) concurrently with Tokens `A`, `B`, and `C`. All **`60 / 60` eligible delta steps** (`3` tokens x `2` delta steps/trial x `10` trials) returned exact `208x64` crops or `0,0 0x0 unchanged` deltas (`0` evictions by `M`). | **PASS** |
| **3. Refresh by count (`10` deltas -> `11`th call)** | **`10 / 10` PASS** | Across `10 / 10` chains, calls `1..10` returned `10` consecutive deltas, call `11` returned a `1200x670` JPEG with `"The screen is 1920x1080 and this image is 1200x670 (scheduled full frame). Give coordinates as pixels in this image. Baseline: <N>..."`, and call `12` resumed returning deltas. | **PASS** |
| **4. Refresh by age (`61 s` -> scheduled full)** | **`10 / 10` PASS** | Across `3` parallel waves (`4 + 4 + 2 = 10` chains), delta requests at `[61700, 62306, 62632, 62822, 62365, 62145, 62036, 61960, 61442, 61349] ms` (mean `62,075.7 ms`, spread `1,473 ms`) all returned `1200x670` scheduled full frames with rotated `Baseline` IDs (Wave 2 also confirmed scheduled refreshes reset `full_time_us`). A `< 60 s` control at `55,084 ms` continued returning an `unchanged` delta (`true`). | **PASS** |

#### 2. Full Experiment 10 Safety Matrix Re-Verification (Tailscale ON + Active Viewer)

- **Suite 1 (`10x` `A -> Change -> B -> A(baseline)`):** **`10 / 10` PASS** (`992,16 208x64` on all `10`).
  - Step 1 full (`ms`): mean `304.95`, spread `1,371.53`, raw `[198.16, 1515.99, 159.97, 174.09, 174.30, 178.21, 166.18, 161.43, 144.46, 176.76]`.
  - Step 3 `B` (`ms`): mean `144.61`, spread `87.75`, raw `[194.13, 128.90, 149.97, 123.84, 171.79, 115.91, 168.02, 106.38, 164.46, 122.68]`.
  - Step 4 `A` delta (`ms`): mean `129.87`, spread `61.37`, raw `[127.29, 164.91, 133.52, 125.10, 128.10, 103.54, 129.60, 125.24, 131.34, 130.06]`.
- **Suite 2 (`10x` `B -> Change -> A -> B(baseline)`):** **`10 / 10` PASS** (`992,16 208x64` on all `10`).
  - Step 1 full (`ms`): mean `165.41`, spread `20.96`, raw `[170.93, 155.99, 153.44, 169.14, 170.15, 174.40, 166.57, 164.58, 166.49, 162.40]`.
  - Step 3 `A` (`ms`): mean `149.52`, spread `84.82`, raw `[167.23, 129.11, 176.02, 135.36, 168.26, 127.05, 186.28, 101.46, 166.63, 137.77]`.
  - Step 4 `B` delta (`ms`): mean `126.51`, spread `45.42`, raw `[110.35, 149.15, 127.05, 129.14, 134.03, 129.71, 117.59, 136.85, 103.73, 127.51]`.
- **Suite 3 (`10x` `A -> Change -> B -> A(baseline)` + Token `C` `zoom`):** **`10 / 10` PASS** (`992,16 208x64` on all `10`).
  - Step 1 full (`ms`): mean `168.04`, spread `21.69`, raw `[185.17, 169.58, 164.87, 163.48, 164.25, 164.45, 167.36, 168.21, 165.98, 167.01]`.
  - Step 3 `B` (`ms`): mean `283.71`, spread `1,487.30`, raw `[155.51, 113.32, 1599.47, 144.58, 159.34, 114.41, 156.07, 117.98, 164.23, 112.17]`.
  - Step 4 `A` delta (`ms`): mean `116.41`, spread `28.37`, raw `[112.97, 114.79, 115.76, 130.17, 113.50, 135.38, 110.97, 107.01, 112.43, 111.14]`.
- **All lifecycle & isolation invariants:** Cross-token binding (**PASS**), shared-token 2-process isolation + forked-subagent single-use rotation (**PASS**), context compaction / unknown baseline (**PASS**), same-token reconnect (**PASS**), same-name revoke + recreate (**PASS**), and Mini `reboot({"force": true})` with pre-reboot `baseline` replay (**PASS**).

#### 3. `controlArena` Cost & Tailscale-ON `combined_load --list=short`

- **Static `s_dirty` allocation size:** `sizeof(screenshot_dirty_slot_t) = 14,432` B (`+8` B/slot for `int64_t full_time_us` and `uint8_t delta_count`), `4` slots + `28,816` B shared working grids = **`86,544` B (`84.52 KiB`, `16.51%` of `512 KiB` `controlRuntimeHeadroom`, `6.60%` of `1,280 KiB` `controlArena`)**.
- **Measured runtime low-water mark (Tailscale ON + active WebRTC viewer + all 4 slots populated):** `controlArenaMinimum = 987,964` B (`964.81 KiB` free, vs `1,065,208` B on `0.5.26-sigfix`, net low-water delta `-77,244` B), `controlAllocationFailures = 0`, `admissionDenials = 0`.
- **Tailscale-ON `combined_load --list=short` (with `s_dirty` primed in `controlArena`):** Completed in **`3m23s`** with **`PASS`**, **`USABILITY: no glitch`**, and **`2,044 KiB/s`** median upload throughput.
- **Resting Image Restored:** `mac-mini-kvm` was restored to `fix-signaling-wifi/jetkvm-mini.bin` (`0.5.26-sigfix` @ `e9d6e5f`) with Tailscale ON and live browser WebRTC video confirmed (`connectToVideoMs = 3,981 ms`).
