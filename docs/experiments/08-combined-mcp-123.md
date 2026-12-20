# Experiment 08: Combined Stacked Image of Ideas 1 + 2 + 3

## Hypothesis and Composition Architecture

Ideas `1` (`CONFIG_JETKVM_EXP_DIRTY_REGION_MCP`), `2` (`CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP`), and `3` (`CONFIG_JETKVM_EXP_ENCODER_SETTLE`) target three orthogonal bottlenecks in MCP agent control:

1. **Idea 2 (`batch_input`)** amortizes `N` sequential HTTP tool calls and `N` post-action settle waits down to `1` HTTP request and `1` trailing settle + screenshot, while checking `api_input_allowed()` before every step and every `20 ms` wait slice so a person at the console immediately preempts the batch.
2. **Idea 3 (`jetkvm_video_wait_encoder_settled`)** replaces `settled_screenshot()`'s `80 ms` PPA downscale polling loop with zero-PPA passive observation of the H.264 hardware encoder's P-frame byte stream (`<= p_min + 16` B for `120 ms` = `4` frames at `30 fps` / `8` frames at `60 fps`), falling back to tile-fingerprint probes only when no WebRTC viewer is active.
3. **Idea 1 (`dirty_region`)** fingerprints an `8x8` luma cell grid (`160 x 90 = 14,400` B in `controlArena`) on the single post-settle PPA capture and JPEG-encodes only the MCU-aligned (`16x16`) changed bounding box (or returns `0x0` unchanged with no JPEG), covering both mouse and keyboard screen updates without needing caller-guessed crop coordinates.

### Stacked Integration (`exp/08-combined-mcp-123` @ `fc44260`)

- `settled_screenshot_ex(run, screenshot, force_full)` waits on Idea 3's zero-PPA encoder settle detector when a viewer is active (or Idea 1's dither-tolerant tile probe when no viewer is connected), then performs a single `api_screenshot()` with `.dirty_region = true` and `.dirty_reset = force_full`.
- Single-step MCP actions (`click`, `move_mouse`, `press_key`, `type_text`, `drag`, `scroll`) call `after_action()` (`force_full = false`), getting zero-PPA settle plus dirty-region JPEG cropping.
- `batch_input` with `screenshot: "region"` (and no explicit caller `region` box) calls `after_action()` (`force_full = false`), replacing Idea 2 standalone's mouse-coordinate padded heuristic box with Idea 1's pixel-measured dirty bounding box after Idea 3's zero-PPA encoder settle.
- `batch_input` with `screenshot: "full"` calls `after_action_full()` (`force_full = true`), returning the full-frame JPEG after Idea 3's zero-PPA encoder settle while refreshing the caller's Idea 1 tile baseline.
- **Build Artifacts (`jetkvm-mini-wireless`):**
  - Flag-OFF (`0.5.26-exp08off`, all three flags `n`): `6,153,648` B, SHA-256 `3a5a32f752017d30b1d33fe76bfebea07868d49b81e43b7fb3b1aba72e1a3ec8`
  - Flag-ON (`0.5.26-exp08on`, all three flags `y`): `6,166,464` B (`+12,816` B flash), SHA-256 `4005148c7b68c0e8449766772ddc743bbd94b68e1103867bfde5530249295e3e`

## Measured Results (`3` Alternating `OFF / ON` Pairs on `mac-mini-kvm`)

### 1. Fixed 10-Step MCP Task: Full Stacked Staircase

| Mode | Configuration | Wall Mean (`ms`) | Wall Spread (`ms`) | Raw Wall (`ms`) | Viewer Frames Lost | Lost Spread | Total MCP Bytes | Speedup vs OFF |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `1080p30` | **Flag OFF** (10 sequential calls) | `15,964.49` | `1,220.98` | `[15536.9, 15598.7, 16757.9]` | `89.90` | `0.31` | `272,502` | `1.00x` |
| `1080p30` | **Flag ON: Sequential** (`Ideas 1+3` only, 10 calls) | `8,621.31` | `34.25` | `[8643.3, 8609.1, 8611.6]` | `10.01` (`-88.9%`) | `0.82` | `70,988` (`-73.9%`) | `1.85x` |
| `1080p30` | **Flag ON: `batch_input` `"full"`** (`Ideas 2+3`) | `1,438.94` | `120.54` | `[1464.9, 1365.7, 1486.2]` | `1.14` (`-98.7%`) | `1.25` | `25,744` (`-90.6%`) | **`11.09x`** |
| `1080p30` | **Flag ON: `batch_input` `"region"`** (**Stacked `1+2+3`**) | **`1,087.58`** | `35.76` | `[1110.0, 1074.2, 1078.6]` | **`0.94` (`-99.0%`)** | `1.06` | **`11,424` (`-95.8%`)** | **`14.68x`** |
| `1080p30` | **Flag ON: `batch_input` `"none"`** (`Idea 2`) | `705.49` | `29.84` | `[690.5, 720.3, 705.7]` | `0.50` (`-99.4%`) | `0.52` | `100` (`-99.96%`) | **`22.63x`** |
| `720p60` | **Flag OFF** (10 sequential calls) | `8,521.05` | `9,278.36` | `[7708.5, 4288.2, 13566.5]` | `2.79` | `5.98` | `353,444` | `1.00x` |
| `720p60` | **Flag ON: Sequential** (`Ideas 1+3` only, 10 calls) | `5,751.98` | `1,588.52` | `[5019.3, 5628.8, 6607.8]` | `0.37` (`-86.7%`) | `1.10` | `128,043` (`-63.8%`) | `1.48x` |
| `720p60` | **Flag ON: `batch_input` `"full"`** (`Ideas 2+3`) | `1,072.04` | `69.27` | `[1053.9, 1115.7, 1046.5]` | `0.09` (`-96.8%`) | `0.26` | `33,285` (`-90.6%`) | **`7.95x`** |
| `720p60` | **Flag ON: `batch_input` `"region"`** (**Stacked `1+2+3`**) | **`1,059.80`** | `26.95` | `[1048.9, 1054.6, 1075.9]` | **`0.00` (`-100%`)** | `0.00` | **`21,497` (`-93.9%`)** | **`8.04x`** |
| `720p60` | **Flag ON: `batch_input` `"none"`** (`Idea 2`) | `688.38` | `22.23` | `[685.4, 678.8, 701.0]` | `0.27` | `0.76` | `100` (`-99.97%`) | **`12.38x`** |

### 2. Comparison Against Standalone Single-Idea Builds (`1080p30`)

- **`batch_input` `"full"` improved by stacking Idea 3:** Standalone Idea 2 `"full"` took `2,186.4 ms` and lost ~`9` viewer frames because its trailing full screenshot still hit stock's `1,200 ms` `settled_screenshot()` dithering timeout. Adding Idea 3's zero-PPA encoder settle cut `"full"` wall time to **`1,438.9 ms` (`-34.2%`)** and viewer frame loss to **`1.14` frames (`-87%`)**.
- **`batch_input` `"region"` upgraded from heuristic mouse padding to true dirty-tile detection:** Standalone Idea 2 `"region"` cropped `+-160 px` around mouse coordinates (missing keyboard-only edits elsewhere on screen). Stacked `1+2+3` returned the exact pixel-measured dirty bounding box (`Changed region: 400,192 400x288 in 1200x670`, `settle=encoder_settled waited_ms=150 p_min=12 p_last=12 run=4/4`) in `1,087.6 ms` with `0.94` lost frames (`0.00` at `720p60`) and `11,424` B total payload (`-95.8%` vs stock).

### 3. Single-Step MCP Workloads (`discreteUi` and `fiveStep`)

| Mode | Workload & Metric | Flag OFF Mean (Spread) | Flag OFF Raw | Flag ON Mean (Spread) | Flag ON Raw | Delta |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `1080p30` | `discreteUi` (3 input calls) Viewer Frames Lost | `27.19` (`0.19`) | `[27.08, 27.21, 27.27]` | **`2.64`** (`0.18`) | `[2.56, 2.74, 2.62]` | **`-90.3%`** |
| `1080p30` | `discreteUi` Mean Call Wall (`ms`) | `1,550.20` (`8.85`) | `[1556.1, 1547.3, 1547.3]` | **`996.09`** (`1.90`) | `[995.1, 997.0, 996.2]` | **`-35.7%`** |
| `1080p30` | `discreteUi` Total Payload (`B`) | `82,126` (`2,192`) | `[83266, 81074, 82038]` | **`31,547`** (`0`) | `[31547, 31547, 31547]` | **`-61.6%`** |
| `1080p30` | `fiveStep` Viewer Frames Lost / Delta Step | `4.71` (`0.25`) | `[4.83, 4.58, 4.73]` | **`0.87`** (`0.28`) | `[0.91, 0.70, 0.99]` | **`-81.5%`** (vs `1.32` on Idea 1 alone) |
| `1080p30` | `fiveStep` Payload / Delta Step (`B`) | `66,074` (`690`) | `[65644, 66244, 66334]` | **`7,935`** (`4`) | `[7933, 7937, 7934]` | **`-88.0%`** |
| `1080p30` | `fiveStep` Wall / Delta Step (`ms`) | `852.76` (`0.25`) | `[852.7, 852.9, 852.7]` | `790.22` (`21.57`) | `[784.2, 782.5, 804.0]` | `-7.3%` *(see dense-text note)* |
| `720p60` | `discreteUi` Viewer Frames Lost | `0.78` (`1.30`) | `[1.30, 0.00, 1.04]` | **`0.00`** (`0.00`) | `[0.00, 0.00, 0.00]` | `-100%` |
| `720p60` | `discreteUi` Total Payload (`B`) | `106,745` (`412`) | `[106518, 106786, 106930]` | **`57,006`** (`48`) | `[57026, 57014, 56978]` | **`-46.6%`** |
| `720p60` | `fiveStep` Payload / Delta Step (`B`) | `113,953` (`186`) | `[113889, 114075, 113894]` | **`6,269`** (`29`) | `[6280, 6251, 6277]` | **`-94.5%`** |

**Dense-text interaction note (measured fact):** On `fiveStep` Step 4 (`click` on `view-static` dense IDE code text), 1 to 2 macroblocks occasionally coded non-skip (`p_last = 31..40 B` vs Idea 3's strict `p_min + 16 = 28 B` ceiling), causing Idea 3 to wait out `1,200 ms` passively before capturing 1 dirty-cropped frame. That passive wait still cut lost viewer frames to `0.87`/step (beating Idea 1 standalone's `1.32`/delta-step because zero PPA settle probes ran), while widening Idea 3's skip margin from `+16 B` to `+32 B` (`44 B`) would recover the `~300 ms` single-click wall time on high-contrast code editors as well.

## All Three Kill-Criterion Checks and `combined_load`

1. **Idea 1 Kill Criterion (Steady Encode Overhead):** **PASS.** `1080p30` steady encode was `32.862 ms` (OFF, `[32.863, 32.861, 32.863]`) vs `32.865 ms` (ON, `[32.862, 32.866, 32.866]`), and `720p60` was `14.532 ms` vs `14.532 ms` (`0.000 ms` delta).
2. **Idea 2 Kill Criterion (Person Priority):** **PASS (`3 / 3` runs).** Live WebRTC person `KeyZ` preempted mid-batch in `20..26 ms` (`[246.4, 240.2, 243.0]` ms total from `220 ms` injection), delivered `0` post-person agent HID events on all `3` runs, and rejected follow-up agent batches during the `5 s` person holdoff.
3. **Idea 3 Kill Criterion (Zero False Settles on Moving Screens):** **PASS (`0 / 12` calls).** `0` false `encoder_settled` verdicts across `terminal` (`[0, 0, 0]`) and `video` (`[0, 0, 0]`) at both `1080p30` and `720p60`.
4. **`combined_load --list=short` (`0.5.26-exp08on`):** **`PASS`** (`3 min 22 s`, `USABILITY no glitch`, `uploadBytesPerSecond = 2,044 KiB/s`, `video` `19.8 KiB` internal / `1,154.9 KiB` PSRAM / `256 B` kept).

## Verdict

- **CLEAR STACKED WIN.** Combining Ideas `1 + 2 + 3` into one firmware image cuts a 10-step MCP workflow at `1080p30` from `15,964 ms`, `89.90` lost viewer frames, and `272.5 KB` down to **`1,088 ms` (`14.7x` faster), `0.94` lost viewer frames (`-99.0%`), and `11.4 KB` (`-95.8%`)** with `screenshot: "region"`, and fixes standalone Idea 2's `"full"` screenshot mode (`2,186 -> 1,439 ms`, `8.97 -> 1.14` lost frames).
