# Experiment 02: Batched Input for MCP

## Hypothesis
Stock MCP executes one HID action per HTTP `tools/call` request and runs a post-action `settled_screenshot()` (`120 ms` delay plus up to `1,200 ms` of settle probes and full JPEG base64 transfer) after every single mouse move, click, key press, scroll, or typed string. A 10-step UI sequence therefore incurs 10 HTTP round-trips, 10 `getUsbDevices` / `sizes_only` checks, and 10 settle-and-encode cycles (`~15..18 s` at `1080p30` and `~7..12 s` at `720p60`), while costing the WebRTC viewer dozens of capture frames.

Adding a `batch_input` MCP tool (gated by `CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP`, `default n`) that validates and executes an ordered array of input steps (`move_mouse`, `click`, `drag`, `scroll`, `press_key`, `type_text`, `wait`) in one tool call, with a trailing `screenshot` option of `"none"`, `"region"`, or `"full"`, will cut 10-step task wall time by an order of magnitude while checking `api_input_allowed()` before and during every step so a person's WebRTC input preempts the batch immediately.

## Primary Metric
- **Wall time (ms) for a fixed 10-step UI interaction task** (also recording viewer frames lost, response bytes, and host-delivered HID event count across `screenshot: "full"`, `"region"`, and `"none"` at `1080p30` and `720p60`).

## Kill Criterion
- **Kill the idea if it breaks the rule that a person has priority.** Specifically:
  1. If a person has active control or sent input within the `5 s` holdoff window before `batch_input` starts, the call must be refused with `0` steps delivered.
  2. If a person sends any WebRTC HID event while `batch_input` is mid-execution, `batch_input` must abort immediately, release any held mouse button or running token macro, deliver `0` subsequent batch steps to the host, and return the person-priority refusal error.

## Method
- **Branch:** `exp/02-batched-input-mcp` (off `main` `029bedb`), gated by `CONFIG_JETKVM_EXP_BATCHED_INPUT_MCP` (`default n`).
- **Unit & Host:** `mac-mini-kvm` (`http://192.168.1.111`, Wi-Fi board) connected via HDMI + USB to `Mac-mini.local` (`192.168.1.110`), software-decode Linux Chromium `156.0.8078.149` viewer (`videoDecoding == []`).
- **Images Flashed in Alternating Order (`off-1, on-1, off-2, on-2, off-3, on-3`):**
  - Flag OFF (`0.5.26-exp02off`, `JETKVM_EXP_BATCHED_INPUT_MCP=n`): `6,153,632` B, SHA-256 `862e9f3578edc08df8817757f2f74ba11bc22961abb32566b5570eb1457dbdb3`.
  - Flag ON (`0.5.26-exp02on`, `JETKVM_EXP_BATCHED_INPUT_MCP=y`): `6,161,248` B, SHA-256 `083ebf0371be38c3152790a5d50a49adb34502b52c772ab076dafbd0a7bba097`.
- **Fixed 10-Step Task:**
  1. `move_mouse(240, 180)`
  2. `click(240, 180, "left")`
  3. `press_key("a")`
  4. `press_key("b")`
  5. `move_mouse(420, 260)`
  6. `click(420, 260, "left")`
  7. `type_text("ok")`
  8. `scroll(420, 260, "down", 2)`
  9. `move_mouse(600, 340)`
  10. `press_key("enter")`
  (`7` discrete `keydown` + `mousedown` events recorded by `host_workload_agent.py` on `Mac-mini.local`).
- **Live Person-Priority Preemption Test (Executed on Every Flag-ON Run):**
  Started a 10-step `batch_input` (`Digit1`, `wait 160 ms`, `Digit2`, `wait 160 ms`, `Digit3..Digit6`). At `+220 ms` mid-call, injected a real person WebRTC HIDRPC keypress (`KeyZ`, usage `0x1d`) from the connected browser viewer, then immediately attempted a second `batch_input` (`Digit9`) `+100 ms` later during the `5 s` holdoff window.

## Measured Numbers (3 Alternating Runs per Flag)

### Primary Metric: Fixed 10-Step Task Wall Time, Viewer Frames Lost, and Bytes

| Mode | Variant | Wall Mean (ms) | Wall Spread (ms) | Raw Wall (ms) | Lost Frames Mean (Spread) | Bytes Mean | Host Events | Speedup vs Flag OFF |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `1080p30` | Flag OFF (10 sequential calls) | `17,084.62` | `2,808.74` | `[18477.52, 17107.57, 15668.78]` | `89.83` (`0.93`) | `358,327` | `7 / 7` | `1.00x` |
| `1080p30` | Flag ON (`screenshot: "full"`) | `2,186.38` | `12.83` | `[2182.45, 2194.76, 2181.93]` | `8.57` (`0.45`) | `34,324` | `7 / 7` | **`7.81x` (`-87.2%`)** |
| `1080p30` | Flag ON (`screenshot: "region"`) | `889.66` | `10.48` | `[896.06, 887.35, 885.58]` | `0.72` (`0.39`) | `35,770` | `7 / 7` | **`19.20x` (`-94.8%`)** |
| `1080p30` | Flag ON (`screenshot: "none"`) | `705.48` | `13.00` | `[702.61, 713.41, 700.41]` | `0.00` (`0.00`) | `100` | `7 / 7` | **`24.22x` (`-95.9%`)** |
| `720p60` | Flag OFF (10 sequential calls) | `9,795.01` | `5,161.37` | `[7116.66, 12278.03, 9990.34]` | `3.43` (`4.50`) | `490,378` | `7 / 7` | `1.00x` |
| `720p60` | Flag ON (`screenshot: "full"`) | `1,095.36` | `160.77` | `[1039.07, 1047.17, 1199.84]` | `0.73` (`2.18`) | `48,303` | `7 / 7` | **`8.94x` (`-88.8%`)** |
| `720p60` | Flag ON (`screenshot: "region"`) | `860.44` | `17.88` | `[857.71, 870.75, 852.87]` | `0.35` (`0.50`) | `29,109` | `7 / 7` | **`11.38x` (`-91.2%`)** |
| `720p60` | Flag ON (`screenshot: "none"`) | `692.26` | `5.67` | `[695.13, 689.46, 692.20]` | `0.14` (`0.42`) | `100` | `7 / 7` | **`14.15x` (`-92.9%`)** |

Raw lost viewer frames at `1080p30`:
- Flag OFF: `[89.29, 90.22, 89.99]`
- Flag ON (`full`): `[8.44, 8.86, 8.41]`
- Flag ON (`region`, auto-cropped to `80,20 680x480`): `[0.92, 0.53, 0.71]`
- Flag ON (`none`): `[0.00, 0.00, 0.00]`

### Kill Criterion: Live Person-Priority Preemption (3 Runs)

| Run | Mid-Batch Preempted | Abort Wall Time (ms, person key at `220 ms`) | Follow-Up Holdoff Refused | Host Events Observed | Post-Person Agent Events | Verdict |
| --- | --- | --- | --- | --- | --- | --- |
| `on_run1` | `true` (`isError: true`) | `239.19` (`+19.2 ms` reaction) | `true` (`isError: true`) | `["Digit1", "KeyZ"]` | `0` | `PASS` |
| `on_run2` | `true` (`isError: true`) | `250.50` (`+30.5 ms` reaction) | `true` (`isError: true`) | `["Digit1", "KeyZ"]` | `0` | `PASS` |
| `on_run3` | `true` (`isError: true`) | `247.79` (`+27.8 ms` reaction) | `true` (`isError: true`) | `["Digit1", "KeyZ"]` | `0` | `PASS` |

Kill criterion result: **PASS** (`3 / 3` runs). Mid-batch person WebRTC input aborted the batch within `19..31 ms` with zero post-person agent events reaching the host.

### Combined Load (`--list=short`, Flag ON `0.5.26-exp02on`)
- **Result:** `PASS` (`3 min 22 s`, `USABILITY: no glitch`, `uploadBytesPerSecond` median `2,044 KiB/s`).
- **Feature Memory Peaks (internal / PSRAM / kept):** `video` `15.9 / 1156.4 KiB / 128 B`, `mqtt` `10.4 / 78.2 KiB / 116 B`, `https` `1.7 / 0.2 KiB / 0 B`, `storage` `7.3 / 263.6 KiB / 0 B`.

## Verdict
**WIN.** `batch_input` cuts fixed 10-step UI task wall time at `1080p30` from `17,085 ms` to `2,186 ms` (`7.81x` faster) with `screenshot: "full"`, `890 ms` (`19.20x` faster, `0.72` viewer frames lost vs `89.83`) with `screenshot: "region"`, and `705 ms` (`24.22x` faster, `0.00` viewer frames lost) with `screenshot: "none"`, while strictly preserving person priority (`19..31 ms` preemption, `0` post-person agent events) and passing `combined_load --list=short` with zero glitches.

## What to Test Next
1. Pair `batch_input`'s `"region"` mode with Idea 1's tile-grid dirty bounding box so keyboard-only batches (`type_text`, `press_key` shortcuts) automatically return the changed UI region without needing pointer bounds or explicit `region` coordinates.
2. Pair `batch_input`'s `"full"` mode with Idea 3's encoder P-frame settle detector to eliminate the `8.57` lost viewer frames from the trailing `1080p30` `settled_screenshot()`.
