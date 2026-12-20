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
