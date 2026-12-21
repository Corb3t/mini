# Step 4: Validate the Settle Tolerance Fix for Issue 266

## Hypothesis

Replacing `settled_screenshot()`'s exact 32-bit FNV frame hash on true upstream `8341fc9` with an `8 x 8` pixel per-cell comparison on the scaled `O_UYY_E_VYY` picture (cell changed iff `|mean_Y1 - mean_Y0| > 2` or `|mean_U1 - mean_U0| > 2` or `|mean_V1 - mean_V0| > 2`, settled iff `0` cells changed between two consecutive probes) eliminates Mac HDMI temporal-dithering timeouts (`>= 90%` static settle rate and `< 500 ms` median wall time at `1080p30` with a viewer) while producing `0` false settles across all `6` continuously changing workloads and `<= 80 ms` median settle regression on the non-dithering Valve Steam Deck dock.

## Method

1. **Firmware arms:**
   - **Stock:** True upstream `8341fc9` (`0.5.27-upstream`, unmodified, `5,801,744` B, SHA-256 `38fb21b43c52da91c1604e1a8f29cc7fc668268dd66a59777ad56666dbfb33ee`).
   - **Fix:** Branch `exp/14-upstream-settle-tolerance` off `8341fc9` (`0.5.27-settle266`). The only firmware change is in `settled_screenshot()`'s settle comparison: divide the scaled `O_UYY_E_VYY` screenshot into `8 x 8` pixel cells (ignoring MCU padding past `width` and `height`), compute rounded per-cell means for luma (`Y`), even-row chroma (`V`), and odd-row chroma (`U`), treat a cell as changed when any of `|dY|`, `|dU|`, or `|dV|` exceeds `2` (locked threshold), and treat the screen as settled when `0` cells changed between two consecutive probes of matching dimensions.
2. **Test protocol on `Mac-mini.local`:**
   - Measure at both `1920x1080@30` and `1280x720@60` with one browser WebRTC viewer held open (established before `t = 0`, zero `/auth/login-local` calls during any test, all MCP input calls via `Authorization: Bearer` over `POST /api/mcp`), Tailscale ON, alternating `stock` and `fix` for `3` runs each (`6` flashes).
   - **Static settle tests:** `20` MCP input calls (`move_mouse` on the static IDE bench page) per run per mode (`60` calls per arm per mode). Record wall time and whether each call settled before the `1.2 s` timeout (`MCP_SETTLE_DELAY_MS = 120 ms` + `MCP_SETTLE_TIMEOUT_US = 1,200 ms`, so post-deadline fallback calls take `>= 1,320 ms`).
   - **False-settle tests:** `10` MCP input calls per run per mode (`30` calls per arm per mode) on each of `6` continuously changing workloads: (1) scrolling terminal output, (2) full-screen video, (3) `15 Hz` badge animation, (4) single character changing at `15 Hz`, (5) `1 px` cursor blinking, and (6) color swap keeping luma equal. Any call settling before the `1.2 s` timeout counts as a false settle. Verify on Stock Run 1 that Stock itself has `0 / 10` settles on all `6` dynamic workloads.
3. **Regression test on Valve Steam Deck dock:**
   - After Corbet physically moves HDMI from `Mac-mini.local` to the Valve Steam Deck dock (`1080p30`), repeat the `20`-call static settle test on `stock` and `fix` in alternating order (`3` runs each).

## Locked decision rule

The fix passes **only if all four clauses hold**:

1. `0` false settles in every dynamic workload (`6` workloads) at both `1080p30` and `720p60`.
2. At least `90%` of static calls on the Mac settle before the `1.2 s` timeout at `1080p30` with a viewer.
3. Median static settle wall time on the Mac at `1080p30` is `< 500 ms`.
4. On the Valve Steam Deck dock, median settle time is no worse than stock by more than one probe interval (`80 ms`).

If all four pass, write the `< 300`-word issue `#266` update draft at the end of this report. If any clause fails, state which rule failed and stop without tuning.

## Results

*(Pending implementation, build, Mac mini alternating runs, and morning Steam Deck regression.)*
