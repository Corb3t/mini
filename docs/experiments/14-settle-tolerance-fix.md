# Step 4: Validate the Settle Tolerance Fix for Issue 266

## Hypothesis

Replacing `settled_screenshot()`'s exact 32-bit FNV frame hash on true upstream `8341fc9` with an `8 x 8` pixel per-cell comparison on the scaled `O_UYY_E_VYY` picture (cell changed iff `|mean_Y1 - mean_Y0| > 2` or `|mean_U1 - mean_U0| > 2` or `|mean_V1 - mean_V0| > 2`, settled iff `0` cells changed between two consecutive probes) eliminates Mac HDMI temporal-dithering timeouts (`>= 90%` static settle rate and `< 500 ms` median wall time at `1080p30` with a viewer) while producing `0` false settles across all `6` continuously changing workloads and `<= 80 ms` median settle regression on the non-dithering Valve Steam Deck dock.

## Method

1. **Firmware arms:**
   - **Stock:** True upstream `8341fc9` (`0.5.27-upstream`, unmodified, `5,801,744` B, SHA-256 `38fb21b43c52da91c1604e1a8f29cc7fc668268dd66a59777ad56666dbfb33ee`).
   - **Fix:** Branch `exp/14-upstream-settle-tolerance` (`ddfa3dd` off `8341fc9`, `0.5.27-settle266`, `5,798,048` B, SHA-256 `936658a32195ec4690c44732b4ca2b62a97cd3e27bdab61485e505f82da0c5d4`). The only firmware change is in `settled_screenshot()`'s settle comparison: divide the scaled `O_UYY_E_VYY` screenshot into `8 x 8` pixel cells (ignoring MCU padding past `width` and `height`), compute rounded per-cell means for luma (`Y`), even-row chroma (`V`), and odd-row chroma (`U`), treat a cell as changed when any of `|dY|`, `|dU|`, or `|dV|` exceeds `2` (locked threshold), and treat the screen as settled when `0` cells changed between two consecutive probes of matching dimensions. Host ASan/UBSan unit tests (`components/jetkvm_video/tests/test_screenshot_geometry.py`, `test_settle_cells`) passed before flashing.
2. **Test protocol on `Mac-mini.local`:**
   - Measured at both `1920x1080@30` and `1280x720@60` with one browser WebRTC viewer held open (zero `/auth/login-local` calls during any run, all MCP calls via `Authorization: Bearer` over `POST /api/mcp`), Tailscale ON, alternating `stock` and `fix` for `3` runs each (`6` flashes on `mac-mini-kvm`).
   - **Static settle tests:** `20` MCP `move_mouse` calls on the static IDE bench page per run per mode (`60` calls per arm per mode). Recorded wall time and whether each call settled before the `1.2 s` timeout (`MCP_SETTLE_DELAY_MS = 120 ms` + `MCP_SETTLE_TIMEOUT_US = 1,200 ms`, so post-deadline fallback calls take `>= 1,320 ms`).
   - **False-settle tests:** `10` MCP input calls per run per mode (`30` calls per arm per mode) on each of `6` continuously changing workloads: (1) scrolling terminal output, (2) full-screen video, (3) `15 Hz` badge animation, (4) single character changing at `15 Hz`, (5) `1 px` cursor blinking, and (6) color swap keeping luma equal. Any call settling before the `1.2 s` timeout counts as a false settle.
3. **Regression test on Valve Steam Deck dock:**
   - Scheduled only if the Mac mini dynamic and static clauses passed.

## Locked decision rule

The fix passes **only if all four clauses hold**:

1. `0` false settles in every dynamic workload (`6` workloads) at both `1080p30` and `720p60`.
2. At least `90%` of static calls on the Mac settle before the `1.2 s` timeout at `1080p30` with a viewer.
3. Median static settle wall time on the Mac at `1080p30` is `< 500 ms`.
4. On the Valve Steam Deck dock, median settle time is no worse than stock by more than one probe interval (`80 ms`).

If all four pass, write the `< 300`-word issue `#266` update draft at the end of this report. If any clause fails, state which rule failed and stop without tuning.

## Verdict

**FAIL (Clause 1 failed).**

Per the locked decision rule, testing stopped immediately after the Mac mini alternating runs without tuning thresholds, without running the Valve Steam Deck cable swap (Clause 4), and without rewriting the issue `#266` draft to endorse this `8 x 8` cell-mean patch.

- **Clause 1 (`0` false settles across all `6` dynamic workloads at both modes): FAIL.** `0.5.27-settle266` produced `33 / 180` false settles across `3` workloads at `1080p30` (`cursor_1px_blink` `21 / 30`, `equal_luma_color_swap` `11 / 30`, `single_char_15hz` `1 / 30`) and `3 / 180` false settles across `2` workloads at `720p60` (`equal_luma_color_swap` `2 / 30`, `cursor_1px_blink` `1 / 30`). Unmodified stock `8341fc9` produced `0 / 360` false settles across every dynamic workload at both modes, proving every workload changed continuously.
- **Clause 2 (`>= 90%` static settle at `1080p30` with viewer): PASS.** `60 / 60` (`100.0%`) settled vs `0 / 60` (`0.0%`) on stock.
- **Clause 3 (`< 500 ms` median static settle at `1080p30` with viewer): PASS.** Median `462.35 ms` vs `1,491.36 ms` on stock.
- **Clause 4 (Steam Deck dock regression): SKIPPED** because Clause 1 already failed the build.

## Measured Results

### Static IDE Settle Performance (Mac mini with Viewer Open, Tailscale ON)

| Mode | Arm | Settled | Mean (ms) | Median (ms) | SD (ms) | Min..Max (ms) |
|---|---|---:|---:|---:|---:|---:|
| `1080p30` | Stock (`8341fc9`) | `0 / 60` (`0.0%`) | `1,492.66` | `1,491.36` | `11.47` | `1,475.31..1,568.94` |
| `1080p30` | Fix (`0.5.27-settle266`) | `60 / 60` (`100.0%`) | `464.34` | `462.35` | `12.20` | `427.88..491.63` |
| `720p60` | Stock (`8341fc9`) | `37 / 60` (`61.7%`) | `867.36` | `658.55` | `492.34` | `346.14..1,459.60` |
| `720p60` | Fix (`0.5.27-settle266`) | `60 / 60` (`100.0%`) | `405.81` | `405.89` | `11.98` | `369.55..451.59` |

#### Per-Run Static Breakdown (`20` calls per run, alternating Stock / Fix)

| Mode | Arm | Run | Settled | Median (ms) | Mean (ms) | Min..Max (ms) | Viewer Decoded Delta (frames) |
|---|---|---:|---:|---:|---:|---:|---:|
| `1080p30` | Stock | 1 | `0 / 20` | `1,491.46` | `1,495.37` | `1,479.95..1,568.94` | `3,517` |
| `1080p30` | Fix | 1 | `20 / 20` | `462.72` | `464.71` | `427.88..486.81` | `2,933` |
| `1080p30` | Stock | 2 | `0 / 20` | `1,491.27` | `1,491.92` | `1,475.31..1,503.70` | `3,454` |
| `1080p30` | Fix | 2 | `20 / 20` | `461.56` | `461.65` | `429.61..491.63` | `2,915` |
| `1080p30` | Stock | 3 | `0 / 20` | `1,491.81` | `1,490.71` | `1,479.10..1,496.51` | `3,401` |
| `1080p30` | Fix | 3 | `20 / 20` | `464.38` | `466.68` | `449.38..487.77` | `2,963` |
| `720p60` | Stock | 1 | `20 / 20` | `353.94` | `420.58` | `346.14..802.62` | `6,913` |
| `720p60` | Fix | 1 | `20 / 20` | `398.72` | `398.03` | `369.55..416.46` | `6,867` |
| `720p60` | Stock | 2 | `9 / 20` | `1,405.38` | `1,125.70` | `358.10..1,459.60` | `7,894` |
| `720p60` | Fix | 2 | `20 / 20` | `405.89` | `406.42` | `391.51..415.68` | `6,884` |
| `720p60` | Stock | 3 | `8 / 20` | `1,444.15` | `1,055.81` | `349.63..1,455.29` | `7,791` |
| `720p60` | Fix | 3 | `20 / 20` | `413.12` | `412.96` | `400.47..451.59` | `7,040` |

### Dynamic Workload False-Settle Results (`10` calls per run, `30` calls per workload per arm per mode)

| Mode | Workload | Stock `[R1, R2, R3]` | Stock Total | Stock Med Wall (ms) | Fix `[R1, R2, R3]` | Fix Total | Fix Med Wall (ms) | Clause 1 |
|---|---|---|---:|---:|---|---:|---:|---|
| `1080p30` | `scrolling_terminal` | `[0, 0, 0]` | `0 / 30` | `1,521.8` | `[0, 0, 0]` | `0 / 30` | `1,524.7` | PASS |
| `1080p30` | `fullscreen_video` | `[0, 0, 0]` | `0 / 30` | `1,499.7` | `[0, 0, 0]` | `0 / 30` | `1,558.7` | PASS |
| `1080p30` | `badge_15hz` | `[0, 0, 0]` | `0 / 30` | `1,491.2` | `[0, 0, 0]` | `0 / 30` | `1,522.7` | PASS |
| `1080p30` | `single_char_15hz` | `[0, 0, 0]` | `0 / 30` | `1,491.3` | `[1, 0, 0]` | `1 / 30` | `1,524.8` | **FAIL** |
| `1080p30` | `cursor_1px_blink` | `[0, 0, 0]` | `0 / 30` | `1,491.4` | `[7, 7, 7]` | `21 / 30` | `1,068.8` | **FAIL** |
| `1080p30` | `equal_luma_color_swap` | `[0, 0, 0]` | `0 / 30` | `1,490.9` | `[1, 4, 6]` | `11 / 30` | `1,511.1` | **FAIL** |
| `720p60` | `scrolling_terminal` | `[0, 0, 0]` | `0 / 30` | `1,519.2` | `[0, 0, 0]` | `0 / 30` | `1,574.5` | PASS |
| `720p60` | `fullscreen_video` | `[0, 0, 0]` | `0 / 30` | `1,463.5` | `[0, 0, 0]` | `0 / 30` | `1,497.2` | PASS |
| `720p60` | `badge_15hz` | `[0, 0, 0]` | `0 / 30` | `1,439.4` | `[0, 0, 0]` | `0 / 30` | `1,451.7` | PASS |
| `720p60` | `single_char_15hz` | `[0, 0, 0]` | `0 / 30` | `1,424.4` | `[0, 0, 0]` | `0 / 30` | `1,439.4` | PASS |
| `720p60` | `cursor_1px_blink` | `[0, 0, 0]` | `0 / 30` | `1,438.2` | `[0, 1, 0]` | `1 / 30` | `1,452.1` | **FAIL** |
| `720p60` | `equal_luma_color_swap` | `[0, 0, 0]` | `0 / 30` | `1,433.6` | `[1, 0, 1]` | `2 / 30` | `1,437.2` | **FAIL** |

## Measured Facts vs Inferences

### Measured facts

1. Stock `8341fc9` never false-settled on any dynamic workload (`0 / 360`), while timing out on `60 / 60` (`100%`) of static Mac `1080p30` calls and `23 / 60` (`38.3%`) of static Mac `720p60` calls with a viewer open.
2. `0.5.27-settle266` (`8 x 8` cell mean `(Y, U, V)` with threshold `> 2`) settled `120 / 120` (`100%`) static Mac calls across `1080p30` (median `462.35 ms`) and `720p60` (median `405.89 ms`).
3. `0.5.27-settle266` false-settled `21 / 30` times on `cursor_1px_blink` at `1080p30` (`1 / 30` at `720p60`), `11 / 30` times on `equal_luma_color_swap` at `1080p30` (`2 / 30` at `720p60`), and `1 / 30` times on `single_char_15hz` at `1080p30`.
4. All raw per-call logs are archived in the campaign scratch directory under `results/step4_settle/{stock,fix}_run{1,2,3}_{1080p30,720p60}.json`.

### Inferences

1. **Spatial dilution in `8 x 8` cells explains `cursor_1px_blink` and `single_char_15hz`:** At `1080p30`, PPA scales `1920 x 1080` down by `5 / 8` to `1200 x 675` before the settle probe. A `1 px` wide blinking caret spans at most `1 x 8` pixels inside a `64`-pixel cell (`<= 12.5%` of the cell area), and bilinear downscaling attenuates its contrast further so the `64`-pixel cell mean shifts by `<= 2` luma counts. At `720p60`, the unscaled `1280 x 720` capture preserves the full `1 px` caret contrast, which matches the sharp drop in `cursor_1px_blink` false settles from `21 / 30` at `1080p30` to `1 / 30` at `720p60`.
2. **Temporal aliasing and chroma subsampling explain `equal_luma_color_swap`:** The `4`-color `66 ms` cycle (`264 ms` full period) sits right next to the `~240..270 ms` viewer-active inter-probe interval at `1080p30`, allowing consecutive probes to occasionally sample the same color phase or a pair whose `4:2:0` subsampled `8 x 8` cell mean `(U, V)` differs by `<= 2`.
3. **Why a per-pixel bounded-delta check differs from a cell mean:** Experiment 09 measured Mac HDMI dithering at `+-1..2` LSBs per pixel (`max_diff = 1..3` on `Y`, `0..2` on `U`/`V`). A per-pixel `|p1 - p0| > T` outlier count (instead of a `64`-pixel spatial mean) would not dilute a `1 px` blinking caret across `63` unchanged neighbor pixels, though that remains an untested hypothesis and was intentionally not tuned or tested here.

## Issue 266 Draft Status

Per the locked decision rule, the issue `#266` update draft in `docs/experiments/09-fingerprint-mismatch-root-cause.md` was **not** rewritten to recommend this `8 x 8` cell-mean patch because Clause 1 failed. Keep the root-cause draft in `09-fingerprint-mismatch-root-cause.md` as the draft to post, or note in it that naive `8 x 8` cell-mean tolerance fails on `1 px` blinking carets and `4:2:0` equal-luma color swaps.
