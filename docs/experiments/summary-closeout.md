# JetKVM Mini Experiment Campaign Closeout Summary

## Step Results

| Step | Deliverable | Verdict / Outcome | Key Measured Result |
|---|---|---|---|
| **1. Archive experiment branches** | `12` annotated `archive/*` tags pushed to `Corb3t/mini` | **DONE** | All `12` branches tagged with measured verdicts and pushed to `origin`, with `0` branches deleted. |
| **2. Client auth audit** | `docs/experiments/12-client-auth-audit.md` | **CLEAN (0 background password logins)** | `8` API tokens active on `mac-mini-kvm`. Zero periodic/background clients in `/Users/corbet/Developer` call `/auth/login-local`. Only matches are on-demand user-triggered password rotation/removal in `apps/jetkvm-command-center`. |
| **3. Viewer stall & reconnect soak** | `docs/experiments/13-viewer-stall-soak.md` | **REPRODUCED ON UPSTREAM (Wi-Fi link)** | Cond A (`8341fc9`, 60m idle): `17` periodic stalls every `102.5 s` (`13` gaps `> 5 s`, max `29 s`, `19` WS `1006`/`1005` closes, `0` reboots) while `rssi = -60..-58 dBm`, then `0` stalls after `rssi` shifted to `-68 dBm`. Cond B (`8341fc9`, 60m + MCP): `0` outages (`359/359` OK). Cond C (`e9d6e5f`, 60m + MCP): `0` outages (`359/359` OK). |
| **4. Settle tolerance fix (`#266`)** | `docs/experiments/14-settle-tolerance-fix.md` | **FAIL (Clause 1 failed)** | Static Mac `1080p30`: `60/60` (`100%`) settled, median `462.35 ms` vs stock `0/60` (`1,491.36 ms`) (Clauses 2 & 3 PASS). Dynamic false settles: `33/180` at `1080p30` (`cursor_1px_blink` `21/30`, `equal_luma_color_swap` `11/30`, `single_char_15hz` `1/30`) and `3/180` at `720p60` (`equal_luma_color_swap` `2/30`, `cursor_1px_blink` `1/30`) vs stock `0/360` (Clause 1 FAIL). Stopped without tuning or Steam Deck swap per locked rule. |
| **5. Fork value review** | `docs/experiments/15-fork-value-review.md` | **RECOMMEND OPTION 2 (Slimmed fork)** | Fork adds `+356.3 KiB` flash (`2.1%` / `134.9 KiB` free in `6 MiB` OTA slot vs `8%` / `494.1 KiB` upstream). `e9d6e5f` fixes PSRAM (`psramMin` `4.35 MB` vs upstream `3.76 MB`). Removing Meticulous faces (`39.4 KiB`), MicroSD audit ledger (`~40..55 KiB`), and embedded WebUI overrides (`21.0 KiB`) doubles OTA headroom while keeping active Desk Hub and `getDeviceHealth` workflows. |

## Archive Tags Pushed to `Corb3t/mini`

All `12` annotated tags exist on `origin` (`Corb3t/mini`). No branches were deleted.

1. `archive/exp/01-dirty-region-mcp` (`d22edfd`)
2. `archive/exp/02-batched-input-mcp` (`ddad242`)
3. `archive/exp/03-encoder-settle-detect` (`396e484`)
4. `archive/exp/04-input-gated-fps` (`d5cdc20`)
5. `archive/exp/05-pli-only-long-gop` (`7377990`)
6. `archive/exp/06-redundant-ws-hid` (`3f58028`)
7. `archive/exp/07-pointer-roi-qp` (`f0c38ec`)
8. `archive/exp/08-combined-mcp-123` (`e8d1908`)
9. `archive/exp/10-explicit-baseline-mcp` (`21d569a`)
10. `archive/exp/10-capped-explicit-baseline` (`713b1cb`)
11. `archive/exp/11-upstream-signaling-fix` (`c331959`)
12. `archive/diag/09-upstream-screenshot-pair-diff` (`ba40f6f`)

*(The Step 4 validation branch `exp/14-upstream-settle-tolerance` at `ddfa3dd` is also pushed to `origin` for reference.)*

## Upstream Drafts Waiting for Your Review (None Posted)

1. **Issue `#266` root-cause update (`< 300` words):** `docs/experiments/09-fingerprint-mismatch-root-cause.md` under `## Proposed issue update`. Left unchanged after Step 4 Clause 1 failed so it does not recommend the failed `8 x 8` cell-mean threshold.
2. **New upstream issue on periodic Wi-Fi stalls (`245` words):** `docs/experiments/13-viewer-stall-soak.md` under `## Proposed new issue`.

## Resting Firmware Confirmed on `mac-mini-kvm`

- **Unit:** `mac-mini-kvm` (`jetkvm-mini-wireless`, LAN `192.168.1.111`, Tailscale `100.123.147.117`). `alexandria-kvm` was never touched.
- **Image:** `fix/signaling-socket-contention` (`e9d6e5f`, reported `systemVersion: "0.5.26-sigfix"`, `6,156,592` B, SHA-256 `03fec0d845100bd57d4acedde07cf1559c9e3f60e39bdeaa548a2534da5c676d`).
- **Tailscale:** `backendState: "Running"`, `self.online: true` (`100.123.147.117`).
- **Browser viewer verification:** Confirmed connected and decoding `1920x1080@30` physical HDMI video (`viewerDecodedDelta = 41` frames during post-flash check, `videoState.ready = true`, `streaming = 1`).
