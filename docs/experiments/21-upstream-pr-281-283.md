# Upstream PRs 281 and 283 on the Fork (`21-upstream-pr-281-283`)

## Method and Locked Decision Rule (Written Before Any Hardware Test)

### Background and Hypotheses

Upstream `jetkvm/mini` has two open Wi-Fi transport pull requests that target faults the fork has measured itself:

- **PR 281** (`f4893d2`, `webrtc_transport: service HID and audio between video packets and back off UDP ENOBUFS`): adds a weak `esp_peer_video_packet_sent()` hook so the peer task services up to two queued datagrams, keyboard changes and up to four audio packets at most every `3 ms` inside `esp_peer_send_video()`, and replaces `10 ms` tick sleeps on UDP `ENOBUFS`/`ENOMEM` with `1, 2, 4, 8, 8, 8, 8 ms` `esp_timer` backoff (`39 ms` cap). Upstream tested it in simulation only and asks for a hardware check of `peer_task_stack_high_watermark` on the `16 KB` peer stack.
- **PR 283** (`0d5d871`, `Hold video back on a weak Wi-Fi link instead of dropping packets in the C5`): ships a new ESP32-C5 network adapter image that waits up to about `100 ms` for a Wi-Fi TX buffer (`MAX_WIFI_STA_TX_RETRY` `2 -> 100`) and passes frames up to `300` bytes while ESP-Hosted throttles. The P4 rewrites the C5 at every boot when the embedded image differs.

Hypothesis B: PR 281 cuts send-slot drops (`accessUnitsNoSlot`, about `1`/min in Report 20's soak) and key latency during `1080p` keyframe bursts (Report 06: `50.61 ms` stock p95), without exhausting the peer task stack.

Hypothesis C: PR 283 cuts RTP retransmissions on a weak `2.4 GHz` link without adding link refresh failures or Wi-Fi disconnects.

### Firmware Arms

All four arms are Wi-Fi images built by `tools/combined_load/runner/build.mjs` with `tools/benches/mac-mini-wifi.env` (`MEMORY_OWNERS=1`, `VIDEO_TUNING=1`, `USB_DEBUGGING=1`, identical on every arm). Each arm also gets a clean release build (`BOARD=wifi`, every other build argument at its default) for the flash table.

| Arm | Branch | Contents | Bench version |
| --- | --- | --- | --- |
| A | `exp/21-arm-a` | fork `main` (`a986922`) merged with upstream `main` (`3fccf2a`) | `0.5.27-exp21a` |
| B | `exp/21-arm-b` | arm A + PR 281 (`f4893d2`) | `0.5.27-exp21b` |
| C | `exp/21-arm-c` | arm A + PR 283 (`0d5d871`) | `0.5.27-exp21c` |
| D | `exp/21-arm-d` | arm A + PR 281 + PR 283 | `0.5.27-exp21d` |

### Gates Before Any Hardware Test

1. **Flash headroom:** Stop if any arm's image leaves less than `100 KiB` (`102,400` B) free in the `6 MiB` (`6,291,456` B) OTA slot. Both the bench image and the clean image are reported. If the two disagree on the gate, stop and ask Corbet which one governs.
2. **Host tests:** The full host suite (`Dockerfile` target `host-tests`, which runs `tools/run_all_tests.sh` after `idf.py reconfigure`) runs on each arm. A suite that fails on B, C or D but passes on A stops that arm.
3. **Unit and approvals:** `mac-mini-kvm` (`192.168.1.111`, device ID `80f1b2dbb4ec`) only. `alexandria-kvm` is never queried or touched. Ask Corbet before every flash, naming the unit and the exact image (version, size, SHA-256), and before every Wi-Fi band change.
4. **C5 rewrite:** After any flash of an image whose embedded C5 image differs from the one on the unit (every move onto or off arm C or D), wait until the Mini answers `/webrtc/stats?details=1` with `uptimeSeconds` counting, Wi-Fi `connected = true`, the expected `version`, and Tailscale `Running`. Do nothing else until then.
5. **Starting state:** Before the first flash, record the running version, image SHA-256 (if the matching artifact exists), configured Wi-Fi band, active channel and RSSI, and Tailscale state. These are restored at the end.

### Shared Soak Workload (Every 30-Minute Run)

- One headless Chromium WebRTC viewer decoding live `1920x1080` video for `1,800 s`, Tailscale `Running`, Desk Hub posting normally.
- The target `Mac-mini.local` shows the same full-screen moving test picture in every run of every arm.
- `1 Hz` logging of `/webrtc/stats?details=1`: encoder fps, `accessUnitsNoSlot`, `rtpRetransmits`, `peerTaskStackHighWatermark`, Wi-Fi `rssiDbm`, channel, `disconnects`, disconnect reason, `linkRefreshFailures`, plus browser decoded fps and dropped frames.
- Counter results are per-run deltas (last sample minus first sample). `peerTaskStackHighWatermark` is the lowest sampled value.

### Protocol B (Arm B Against Arm A, Band as Found at Start)

- **Order:** `A1 -> B1 -> A2 -> B2 -> A3 -> B3`, one `30`-minute soak each.
- **Keyframe burst windows:** In each soak, at `t = 480 s`, `960 s` and `1,440 s`, run the Report 06 `keyframeBurst1080p30` condition: `45 ms` drop pulses on video RTP arriving at the viewer every `260 ms`, which make Chromium send real PLIs, while the viewer sends `60` unique keys (`2 x 30`, `KeyA..KeyZ, Digit1..Digit4`, `50 ms` interval, `18 ms` hold). Latency is browser send to `Mac-mini.local` key receipt, clock-calibrated by minimum-RTT probes. `180` keys per soak, `540` per arm. The p95 is taken per soak, then averaged over the `3` soaks.
- **Locked pass rule (all four must hold):**
  1. **Send-slot drops:** 3-run mean `accessUnitsNoSlot` delta on B `<= 0.5 x` the 3-run mean on A.
  2. **Keyframe burst key latency:** 3-run mean key p95 on B `<= 0.8 x` the 3-run mean on A.
  3. **Peer stack:** lowest `peerTaskStackHighWatermark` on B across all `3` soaks `> 2,048` B.
  4. **Combined load:** `tools/combined_load/run.sh mac-mini-wifi --list=short` passes once on arm B.
- **Not evaluable:** If arm A's 3-run mean `accessUnitsNoSlot` delta is below `10`, Clause 1 cannot show a halving. Protocol B is then reported **INCONCLUSIVE**, never PASS.
- Lost or duplicated keys on B count as a failure of Clause 2.

### Protocol C (Arm C Against Arm A, Weak 2.4 GHz Link)

- **Band:** Ask Corbet, then pin `mac-mini-kvm` to `2.4ghz`. Run a `10`-minute idle preflight with no test running. The link counts as weak only if the preflight median `rssiDbm` is `<= -65` dBm. If it is stronger, stop and report. Do not move the unit or the access point to make it weaker.
- **Order:** `A1 -> C1 -> A2 -> C2 -> A3 -> C3`, one `30`-minute soak each, shared workload, no keyframe burst windows and no artificial drops.
- **Locked pass rule (all three must hold):**
  1. **Retransmits:** 3-run mean `rtpRetransmits` delta on C `<= 0.5 x` the 3-run mean on A.
  2. **Link refresh:** total `linkRefreshFailures` delta over the `3` C soaks `<=` the total over the `3` A soaks.
  3. **Disconnects:** total Wi-Fi `disconnects` delta over the `3` C soaks `<=` the total over the `3` A soaks.
- **Not evaluable:** If arm A's 3-run mean `rtpRetransmits` delta is below `50`, Protocol C is **INCONCLUSIVE**, never PASS.

### Protocol D (Only If B and C Both PASS)

- Arm D runs Protocol B against a fresh arm A on the starting band, then Protocol C against a fresh arm A on `2.4 GHz`, with the same order, counts and clauses. D passes only if it meets every clause of both.

### Fixed Rules

- Do not tune after seeing data. No change to thresholds, workloads, durations, the test picture, unit placement or build flags once the first soak starts.
- A soak with a Wi-Fi disconnect still counts (Protocol C counts disconnects). A soak whose viewer harness crashed is rerun once, in the same slot, and the rerun is recorded.
- When testing ends for any reason: restore the starting image and Wi-Fi band on `mac-mini-kvm`, wait for the C5 rewrite and full boot, confirm Tailscale `Running`, and ask Corbet to turn the password back on.
- No upstream pull request, review or comment.

### Amendment 1 (2026-12-22, Written Before Any Hardware Data Existed)

Corbet approved these changes after the headroom gate stopped the experiment. At the time of writing, no image from this experiment had been flashed, no soak had run, and no hardware measurement of any arm existed. The only data were build sizes and host test results. All thresholds above are unchanged.

1. **Build option, identical on every arm:** `CONFIG_JETKVM_HDMI_BRIDGE_LT7911EXS_EMBED_FIRMWARE=n` is set in `sdkconfig.defaults` by one commit on `exp/21-arm-a`, and that commit is merged into `exp/21-arm-b`, `exp/21-arm-c` and `exp/21-arm-d`. Upstream PR 205 embeds the `38,120` B LT7911EXS bridge firmware, and `mac-mini-kvm` carries the TC358743, so the image is never used on this unit. The gate stays as written: every bench and clean image must leave at least `102,400` B free, or the experiment stops again. Each generated sdkconfig must show the option off.
2. **Protocol B runs in two stages:**
   - **Stage 1:** the six alternating `30`-minute soaks (`A1 -> B1 -> A2 -> B2 -> A3 -> B3`) without keyframe burst windows, judged on Clause 1 (send-slot drops), Clause 3 (peer stack) and Clause 4 (short combined load list), plus the Clause 1 not-evaluable rule.
   - **Stage 2:** Clause 2 (keyframe burst key latency), with the burst windows as specified above, run only if Stage 1 passes.
   - Passing Stage 1 alone is reported as **STAGE 1 PASSED**, never as an overall pass.
   - Protocol D's Protocol B half follows the same two stages.
3. **Restore image:** The starting image is matched by commit and version, not by SHA-256, because a rebuild need not reproduce the original bytes.

### Amendment 2 (2026-12-22, Written Before Any Soak Data Existed)

Corbet approved these soak validity rules before any soak or trial had run. All thresholds are unchanged.

1. **Reboot:** A soak in which the Mini reboots counts as a failure of that arm and is never rerun away. A reboot is a drop in `uptimeSeconds` from `getDeviceHealth`, polled at `1 Hz`. `/webrtc/stats` has no `uptimeSeconds` field. The Gate 4 post-flash check uses the same source.
2. **Viewer stopped or open gap:** A soak in which the viewer stops for any other reason, or which ends with a decode gap over `5 s` still open, is not used for the drop comparison. It is recorded and rerun once in the same slot. If the same arm has a second such soak, stop and ask Corbet.
3. **Wi-Fi disconnect:** A soak with a Wi-Fi disconnect still counts, as already locked.
4. **Logger behavior** (`docs/experiments/tools/soak_logger.mjs`, `soak_lib.mjs`, tests in `soak_lib.test.mjs`):
   - It exits with status `3` and writes no soak if the viewer decodes no frames within `60 s`.
   - A decode gap still open when the run ends counts, as `openGapAtEndSec` and in `maxNoDecodeGapSec`.
   - Frame counts are summed per peer connection, so a browser reconnect gives no negative frame rate. `peerConnections` and `reconnects` are recorded.
   - A reconnect is recorded but does not by itself invalidate a soak. Rules 1 and 2 decide validity.
5. **Trial:** One `10`-minute arm A run with the fixed logger and the real viewer checks the harness. It is labeled a trial and never counted as a soak.

### Amendment 3 (2026-12-22, Written Before Any Soak Data Existed)

Corbet approved these rules after the arm A trial and before the picture check or any soak. All thresholds are unchanged.

1. **Moving picture:** `sprites.html?n=500&hz=30`, the copy from upstream `3fccf2a`, open full screen in Google Chrome Beta on `Mac-mini.local` from `~/jetkvm-sprites/sprites.html` (SHA-256 `a4b871c89849f6c076a15818c058bdcafee39b466d5fe27bf20c9074b4c93767`, identical to `tools/sprites/sprites.html` in arm A). The same browser window is used for every soak.
   - **Browser:** Corbet reported on `2026-12-23` that the page runs in Google Chrome (stable), not Chrome Beta, version `159.0.8154.113`. A screenshot at `15:02:19Z` shows Google Chrome's menu bar, and the page counter (`frames=33960`) had run without a break since the Command-R of the picture check at `14:43:26Z`. So the `n=500` check ran in this Google Chrome window. This machine (`Corbets-MacBook-Pro`) is not `Mac-mini.local`, so its own browser says nothing about the target.
   - **Fallback:** if the picture check averages below `29` fps decoded, the page is reopened by Corbet with `n=250` and checked once more, and that value is locked for every soak. If it is still below `29`, stop and ask.
2. **Picture check:** One `3`-minute arm A run, labeled a check and never counted as a soak. Its page frame rate (frames advanced divided by seconds from Command-R to the after-screenshot) is the expected rate. Every soak must advance within `2 %` of that rate.
3. **Clients:** Antigravity, Codex and JetKVM Command Center are paused. Desk Hub (`jetkvm-desk-hub`) and `jetkvm-monitor` stay on in every soak. The last-used time of every API token is recorded before and after each soak, and any other client that was used during a soak is flagged.
4. **Before each soak, in order:**
   1. Confirm the HDMI signal is `1920x1080` at `30` Hz (`hdmiReceiver` in `/webrtc/stats?details=1`). If it is missing, wait `60 s` and check once more, then stop and ask.
   2. Take one screenshot through the Mini (`tools/target_screen.mjs`, one frame of the Mini's video) and confirm the sprites page fills the screen.
   3. Only then send Command-R once through the Mini (`keyboardReport`, left GUI + R, then release), so every soak starts from the same first frame. That is the only input sent to the Mac.
5. **After each soak:** Take a second screenshot and record the page's `frames` and `late` counts. No screenshot is taken during a soak.
6. **Unused soaks, single rerun:** A soak is not used if the page is missing or covered, if it did not advance within `2 %` of the checked rate, or if the HDMI signal dropped during it. It is rerun once in the same slot. If it happens twice, stop and ask.
7. **Automatic wake:** The Mini web page sends `wakeHost` by itself, including one Shift press, when a session opens to no HDMI signal (upstream `a86ee33` #268 and `0889a77` #269, the same on every arm). This automatic wake is allowed. A probe at about `2026-12-23T04:03Z` (`23:03` local) opened a session while the Mac sent no HDMI signal (`tmdsClock = false`, `sync = false`), so it may have sent that wake and Shift press to the Mac.
8. **Short combined load list after B3:** `tools/combined_load --list=short` once on the same `0.5.27-exp21b.2` image with the Report 20 exclusions: `--without=cloud,tailscale,wireguard,hid,httpsMountDisk,tfMountCdrom,audio,microphone,camera`. Turn Tailscale back on if the list turned it off.
9. **Flashes:** Approved for `mac-mini-kvm` only, with the full SHA-256 verified before each: arm A `0.5.27-exp21a.2` (`1629dff4f643c347af04d0951e90bbad177c27a113856bde940eae530d18f4c3`), arm B `0.5.27-exp21b.2` (`f25b45963dccbd8a391077b6396be251ac068a70cab60e0778d0ff946f4cd758`), in the order `A1, B1, A2, B2, A3, B3` including any allowed rerun, then the restore image `0.5.27-fork-a986922` (`27939136cd2ba9ee34418b993b1f822c42d57d1e2d1f139d87599e676e6f119c`). Gate 4 is passed after every flash. The installer's `webrtc_udp_port_range` message counts as known only if a field check shows nothing else changed.
10. **On anything unexpected:** Stop the soaks, restore `0.5.27-fork-a986922` if the Mini is reachable, and report. No Stage 2, no Protocol C and no band change.

### Amendment 4 (2026-12-23, Written Before Any Soak Data Existed)

Corbet set these rules after the `n=250` picture check and before any soak. No soak has run. All thresholds are unchanged.

- **Why:** Upstream merged PR 283 on `2026-12-23` as `ccd40e0`. It has the same patch ID as the PR head used in arm C (`f8cb9411…`), and its `c5_network_adapter_zlib.bin` is byte-identical (SHA-256 `c3e196de5bccf992c49dd24cea1a454f57f69f2b3a9c69cec59b008150cc744a`). The only other new upstream commit, `6060d3e` (#282), changes files under `tools/` only. Arm C now holds the firmware the fork will get from upstream. The question becomes whether PR 281 helps on top of it.

1. **Stage 1 arms:** Arm D against arm C, in the order `C1, D1, C2, D2, C3, D3`. Arm C takes the place of arm A, and arm D the place of arm B, in every Stage 1 clause:
   1. **Send-slot drops:** 3-run mean `accessUnitsNoSlot` delta on D `<= 0.5 x` the 3-run mean on C. If C's 3-run mean is below `10`, the result is **INCONCLUSIVE**, never PASS.
   2. **Peer stack:** lowest `peerTaskStackHighWatermark` on D across all `3` soaks `> 2,048` B.
   3. **Combined load:** `--list=short` with the Report 20 exclusions passes once on arm D `0.5.27-exp21d.2`, run after D3.
   - Stage 2 (key latency) is not run. Passing Stage 1 is reported as Stage 1 passed, never as an overall pass.
2. **Protocol C:** Recorded as not run, because upstream has already merged PR 283.
3. **Picture:** `n=250` and the page rate band `29.30` to `30.50` fps stay locked. No further picture check.
4. **Fresh boot:** Every soak starts within `10` minutes of a fresh boot (`uptimeSeconds <= 600` at the logger's first sample). The installer skips an image that is already running, so for a rerun on the same arm Corbet approves the Mini `reboot` command, once per allowed rerun.
5. **Signal strength:** The median `rssiDbm` is recorded for each soak. If the two soaks of a pair (`C1/D1`, `C2/D2`, `C3/D3`) differ by more than `5` dB, stop after that pair and ask Corbet.
6. **Antigravity:** A soak during which the `anti-gravity` token is used (its `lastUsedAt` moves during the soak) is not used and follows the single rerun rule.
7. **HDMI during a soak:** The logger now records `hdmiReceiver` `sync`, width, height and fps every second, and marks a soak `hdmi-signal-lost` if any sample is not `1920x1080` at `30` Hz (tests in `soak_lib.test.mjs`). That soak is not used (Amendment 3 rule 6).
8. **Flashes approved, to `mac-mini-kvm` only, with the full SHA-256 verified before each:** arm C `0.5.27-exp21c.2` (`9bc3a9c043eb4db38fc66c8475627aa93f834d8a5ca244aad933fecd98abf1b8`), arm D `0.5.27-exp21d.2` (`9b7451f41e95474a0b94891295f00d55108935647733005553402ad4034e33a0`), and at the end the restore image `0.5.27-fork-a986922` (`27939136cd2ba9ee34418b993b1f822c42d57d1e2d1f139d87599e676e6f119c`). The first arm C flash and the restore both rewrite the C5 Wi-Fi chip, so nothing is done to the Mini until Gate 4 passes.
9. **After the first arm C flash:** Confirm the sprites page still fills the screen at `n=250`. If it does not, stop and tell Corbet. Every other rule from Amendments 1 to 3 still applies.

### Amendment 5 (2026-12-23, Written After C1 Data Existed and Before Any Arm D Data)

Corbet set these rules after C1 had run and before any arm D flash or soak. They change the client rules only. All thresholds are unchanged.

1. **C1 counts.** It ran with no API token in use: no token's `lastUsedAt` moved during it, Desk Hub included.
2. **No API clients:** Every remaining soak (`D1, C2, D2, C3, D3`) must match C1. Desk Hub stays off for all of them. Corbet reports Desk Hub normally posts every `15 s`, so its silence since `16:23Z` means it is stopped.
3. **Any token use voids a soak:** If any API token's `lastUsedAt` moves during a soak, that soak is not used and follows the single rerun rule. This replaces the client list in Amendment 3 rule 3 and the Antigravity rule in Amendment 4 rule 6.
4. **Scope:** The Stage 1 result describes the Mini without Desk Hub traffic.
5. **Run-to-run spread on one arm:** The unused C1 attempt had `1,303` send-slot drops and the counted C1 had `796`, on the same image `0.5.27-exp21c.2`. One arm can vary this much between runs. The pass rule does not change because of it. The final report lists the drops of every soak and says plainly if the difference between arms is no larger than the difference between runs of the same arm.

---

## Results

### Status: Stage 1 Incomplete by Corbet's Decision, Mini Restored

The Mini runs the restore image `0.5.27-fork-a986922`. `alexandria-kvm` was never queried.

### Part 1b: Rebuild With `CONFIG_JETKVM_HDMI_BRIDGE_LT7911EXS_EMBED_FIRMWARE=n` (Amendment 1)

- **Option commit:** `c49880a` on `exp/21-arm-a`, merged into B (`cc118c1`), C (`e94ec18`) and D (`a6f0423`). `sdkconfig.defaults` is identical on all four arms.
- **Generated sdkconfig:** On all `8` images, `build/config/sdkconfig.json` has `JETKVM_HDMI_BRIDGE_LT7911EXS_EMBED_FIRMWARE: false` and `sdkconfig.h` defines no `CONFIG_JETKVM_HDMI_BRIDGE_LT7911EXS_EMBED_FIRMWARE`. These were read from an export stage that reused the image build's cached layers.
- **Firmware blob:** The first and last `512` B of `lt7911exs_hdmi.bin` appear in none of the `8` `.bin` files.

| Arm | Commit | Bench version | Bench image (B) | Bench free (B) | Clean image (B) | Clean free (B) | Gate |
| --- | --- | --- | --- | --- | --- | --- | --- |
| A | `c49880a` | `0.5.27-exp21a.2` | `6,142,656` | `148,800` | `6,138,384` | `153,072` | pass |
| B | `cc118c1` | `0.5.27-exp21b.2` | `6,146,128` | `145,328` | `6,141,856` | `149,600` | pass |
| C | `e94ec18` | `0.5.27-exp21c.2` | `6,136,256` | `155,200` | `6,131,984` | `159,472` | pass |
| D | `a6f0423` | `0.5.27-exp21d.2` | `6,139,728` | `151,728` | `6,135,440` | `156,016` | pass |

- The option saves `45,984` B on every arm, which is `7,864` B more than the `38,120` B firmware file because the flash-sync code drops out too.

| Arm | Bench SHA-256 | Clean SHA-256 |
| --- | --- | --- |
| A | `1629dff4f643c347af04d0951e90bbad177c27a113856bde940eae530d18f4c3` | `c60115d09bd92fc4826b535c001636e513adf2172b00bf29ae791dae84ba7999` |
| B | `f25b45963dccbd8a391077b6396be251ac068a70cab60e0778d0ff946f4cd758` | `185c47b59f64fe9c5df97252fa2bbbfb2b26d86dfb6ad85a40e69f4829b2aa17` |
| C | `9bc3a9c043eb4db38fc66c8475627aa93f834d8a5ca244aad933fecd98abf1b8` | `4f113d1a7c4667d78100b81fc8ee4fbbc0da35d3009a222adaba2ac6cfbd754e` |
| D | `9b7451f41e95474a0b94891295f00d55108935647733005553402ad4034e33a0` | `875017449e6d21624b0d78428e91bb9d71550dd3bf254a113c2226b75fb0e568` |

| Arm | Host suites passed | Failed | Note |
| --- | --- | --- | --- |
| A | `91` | `1` | `tools/combined_load` unit test `250` (Linux input watch) |
| B | `91` | `1` | same |
| C | `91` | `1` | same |
| D | `92` | `0` | the same subtest passed this time |

- Subtest `250` failed on A, B and C in both rounds and on D in round 1, then passed on D in round 2. It is flaky under local Docker on macOS and is not caused by either PR.

### Starting State and Restore Image

- **Running build (`getLocalVersion`, 2026-12-22, `claude-code` token, control role):** `sku = jetkvm-mini-wireless`, `systemVersion = 0.5.27-fork-a986922`, device ID `80f1b2dbb4ec`. That is fork `main` after PR 44, not `0.5.26-keepbuf`.
- The control-role token gets `401` on `/webrtc/stats` and needs the admin role for `getWifiSettings` and `getTailscaleStatus`.
- **Recorded with the password off (2026-12-22, through the web UI's RPC channel, before any flash):**
  - `getLocalVersion`: `0.5.27-fork-a986922`, `jetkvm-mini-wireless`. `getDeviceID`: `80f1b2dbb4ec`.
  - `getWifiSettings`: band `5ghz`, channel `100`, RSSI `-65` dBm, connected, not applying.
  - `getTailscaleStatus`: `backendState = Running`, logged in, `100.123.147.117`.
  - `getAutoUpdateState`: `false` (off, so nothing to turn off or restore).
  - `getUsbDebuggingState`: `enabled = false`, `active = false`.
  - `getDeviceHealth`: `uptimeSeconds = 28,613`, `resetReason = software`.
  - **Build flags:** `/webrtc/stats?details=1` has no `memoryOwners` and no `videoTuning`, so the running image has neither `MEMORY_OWNERS` nor `VIDEO_TUNING`. That matches the clean flavor.
- **Restore image chosen:** clean `0.5.27-fork-a986922` from `a986922`, `6,180,960` B, SHA-256 `27939136cd2ba9ee34418b993b1f822c42d57d1e2d1f139d87599e676e6f119c` (matched by commit and version, per Amendment 1).
- **Restore images (commit `a986922`, version `0.5.27-fork-a986922`, worktree `~/.worktrees/jetkvm-mini/restore-a986922`):**
  - Clean: `6,180,960` B, SHA-256 `27939136cd2ba9ee34418b993b1f822c42d57d1e2d1f139d87599e676e6f119c`.
  - Bench flags (`MEMORY_OWNERS`, `VIDEO_TUNING`, `USB_DEBUGGING`): `6,185,248` B, SHA-256 `10548132c1dc7650ada16384f413c27dc06ec6d0edd8d35fc46409b0a199323b`.
  - The flavor that matches the running image is chosen once its stats can be read.

### Part 2: Arm A Flash and Harness Trial (Not a Soak)

- **Flash (approved by Corbet for this one flash):** `0.5.27-exp21a.2`, commit `c49880a`, `6,142,656` B. The full SHA-256 `1629dff4f643c347af04d0951e90bbad177c27a113856bde940eae530d18f4c3` was verified right before flashing. It was installed as an update by `tools/integration/lib/install.mjs` from a stand-in update server at `2026-12-23T03:25:44Z`, taking `67 s`.
- **Installer settings restore:** The installer reported `the Mini did not store networkSettings ... again` and exited `2`. A field-by-field check found one added field, `webrtc_udp_port_range = ""`, which comes from upstream #260 in arm A. Every existing value was unchanged. `getUpdateApiUrl` is back to `https://api.jetkvm.com`, and `getAutoUpdateState` is `false`. `getDevChannelState` is `false`. `getUsbDebuggingState` is `enabled = false`.
- **Gate 4 (`wait_boot.mjs`, `getDeviceHealth` source):** ready at `2026-12-23T03:33:07Z`: rebooted (`uptimeSeconds` `391` below `28,783`), counting, version `0.5.27-exp21a.2`, Wi-Fi connected on `5ghz` channel `100` at `-65` dBm, Tailscale `Running`. The first Gate 4 attempt timed out because the logger's page RPC didn't wait for the data channel. That was fixed, a test was added, and the rerun passed.
- **Trial (`trial-armA-not-a-soak`, `600 s`, real headless Chromium viewer, never counted as a soak):**
  - `601` device samples, `0` poll errors, `601` `getDeviceHealth` samples, `0` reboots (`uptimeSeconds` `426 -> 1,026`).
  - Every rule field had a real value (`missingRuleFields = []`): `accessUnitsNoSlot` delta `7`, `rtpRetransmits` delta `39`, lowest `peerTaskStackHighWatermark` `7,876` B, Wi-Fi `disconnects` delta `0`, `linkRefreshFailures` delta `0`.
  - Viewer: `1` peer connection, `0` reconnects, `1920x1080`, decoded fps mean `29.983`, median `30.000`, p5 `29.940`, `17` one-second samples below `29.5`, `17,990` frames decoded, `0` dropped, `0` packets lost, `0` freezes, longest decode gap `1.003 s`, `0.07 s` open at end. Encoder fps mean `30`.
  - Wi-Fi `5ghz` channel `100`, RSSI `-65` dBm throughout. Tailscale `Running` at start and end.
  - Desk Hub: the `jetkvm-desk-hub` token's `lastUsedAt` advanced from `03:33:43Z` to `03:43:42Z`.
  - `accessUnitsStalled`, `nackCount` and `pliCount` read `null`. No pass rule uses them.
  - **Other clients seen:** `anti-gravity` (`api`) last used at `03:43:33Z` and `jetkvm-command-center` (`daemon`) at `03:39:34Z`, both during the trial.

### Part 3: Picture Check

- **`2026-12-23T04:03Z`:** The Mac sent no HDMI signal (`cable5v = true`, `tmdsClock = false`, `sync = false`) for at least `30 s`. `accessUnitsSent` stayed at `18,037` after the trial.
- **`2026-12-23T04:11Z`:** The signal was back at `1920x1080` and `30` Hz. A `target_screen.mjs` probe without Command-R gave a full `1920x1080` frame, so the tool works. The frame showed the Mac's desktop with a Terminal window, another app and the Dock, not the sprites page. The Terminal showed the page started with `sprites.html?n=5000&hz=30` in a Chrome Beta kiosk window, not `n=500`. No input was sent. The picture check did not run.
- **`2026-12-23T14:42:05Z`:** A screenshot without Command-R showed the sprites page full screen with `n=500 frames=8610 late=6`. At `14:42:49Z` it read `frames=9960 late=6`.
- **First Command-R attempt (`14:42:49Z`):** The Mini refused it with `Invalid params`, because `keyboardReport` needs exactly `6` key slots and the tool sent `1`. No key reached the Mac. `target_screen.mjs` now sends `[0x15, 0, 0, 0, 0, 0]`, always sends the release report, and has a `--reload-only` mode, so the screenshot is checked before Command-R is sent.
- **Mini reboot found before the check:** `getDeviceHealth` read `uptimeSeconds = 23,711` and `resetReason = power_on` at `14:43:27Z`, so the Mini powered on again at about `08:08Z`. Gate 4 had read `391` s at `03:33:07Z`. This happened on arm A with no soak or check running. The Mini came back on `0.5.27-exp21a.2`, `5ghz` channel `100` and Tailscale `Running`. The cause is not known. A `power_on` reset is a loss of supply, not a firmware panic or watchdog.
- **Picture check (`picture-check-armA-not-a-soak`, never counted as a soak):** Command-R was sent at `14:43:26.369Z`. The logger ran `180 s`. The after-screenshot at `14:46:33.861Z` read `n=500 frames=5610 late=0`.
  - **Page rate:** `5,610` frames in `187.5 s` is `29.92` fps. Command-R did reset the page.
  - **Decoded at the viewer:** mean `28.79` fps, median `29`, p5 `24.35`, `117` one-second samples below `29.5`, `5,153` frames decoded, `4` dropped, `81` packets lost, `9` freezes, longest decode gap `1.434 s`. `1` peer connection, `0` reconnects, validity `[]`.
  - **Device:** `0` poll errors, `0` reboots, `accessUnitsNoSlot` delta `221`, `rtpRetransmits` delta `1,672`, lowest `peerTaskStackHighWatermark` `7,876` B, Wi-Fi `disconnects` `0`, `linkRefreshFailures` `0`, RSSI `-70` to `-69` dBm, encoder fps mean `30`.
  - **Clients:** `jetkvm-desk-hub` advanced to `14:46:25Z`. `anti-gravity` (`api`, view role) was last used at `14:43:27Z`, the second the check started, although Antigravity was reported paused. No other token moved.
  - **`15:02:19Z` (no input sent):** The page was still `n=500` (`frames=33960 late=0`), and the macOS menu bar and the window's title bar covered the top of the screen. The `n=250` check did not start.
  - **`15:04:58Z` (no input sent, after Corbet reported the page reopened):** Full screen with no menu bar, but still `n=500 frames=38730 late=0`. The count had not broken since `14:43:26Z`, so the page was not reloaded with `n=250`. The `n=250` check did not start. `target_screen.mjs` got a `--settle` option, because a frame taken `2 s` after connecting was too blurred to read.
  - **Outcome:** Mean decoded fps `28.79` is below `29`, so Amendment 3 rule 1 applies: Corbet reopens the page with `n=250` and the check runs once more. That value is then locked.
- **`n=250` reopen:** The kiosk window had no address bar, so Corbet quit it and reopened `file:///Users/corbet/jetkvm-sprites/sprites.html?n=250&hz=30` in Google Chrome `159.0.8154.113` kiosk mode with the same flags. A screenshot at `15:11:32Z` showed `n=250 frames=1410 late=2`, full screen. HDMI `1920x1080` at `30` Hz.
- **`n=250` check (`picture-check-n250-armA-not-a-soak`, never counted as a soak):** Command-R at `15:11:44.138Z`, logger `180 s`, after-screenshot at `15:14:57.807Z` reading `n=250 frames=5790 late=0`.
  - **Page rate:** `5,790` frames in `193.7 s` is `29.90` fps. This is the expected rate. The `2 %` band is `29.30` to `30.50` fps.
  - **Decoded at the viewer:** mean `29.69` fps, median `29.94`, p5 `22`, `89` one-second samples below `29.5`, `5,222` frames decoded, `0` dropped, `74` packets lost, `11` freezes, longest decode gap `2.016 s`. `2` peer connections and `1` reconnect (recorded, does not invalidate under Amendment 2).
  - **Device:** `2` poll errors of `181`, `0` reboots (`uptimeSeconds` `25,409 -> 25,589`), `accessUnitsNoSlot` delta `83`, `rtpRetransmits` delta `1,804`, lowest `peerTaskStackHighWatermark` `7,876` B, `disconnects` `0`, `linkRefreshFailures` `0`, RSSI `-75` to `-73` dBm, `5ghz` channel `100`, Tailscale `Running`.
  - **Clients:** only `jetkvm-desk-hub` moved during the check. `anti-gravity` was last used at `15:09:55Z`, before it.
  - **Outcome:** `29.69 >= 29`, so `n=250` is locked.

### Part 4: Stage 1

- **A1 flash (`2026-12-23T15:16:03Z`):** The full SHA-256 of arm A `0.5.27-exp21a.2` matched. `tools/integration/lib/install.mjs` exited `0` with no output, because it installs nothing when the Mini already runs an image with the same ELF hash. The Mini did not reboot: `uptimeSeconds` went `25,665 -> 26,267`, `resetReason` stayed `power_on`. Gate 4 timed out at `15:26:10Z` on `rebooted = false`. Every other check passed (version, Wi-Fi `5ghz` channel `100`, Tailscale `Running`). No input was sent to the Mac and A1 did not start.
- Every B soak starts from a fresh boot after its flash. Without a reboot, A1 would start `7.3 h` after a power-on reset, so the A and B arms would not start from the same state.

- **Amendment 4 applies from here.** A1 was never run.
- **First C1 attempt (`15:34:46Z`):** The installer was started from the arm C worktree, which has no `node_modules`. It failed to launch its browser before contacting the Mini. The Mini was not touched. The installer now runs from the arm A worktree for every arm. `tools/integration/lib` and `tools/combined_load/runner` are identical in arms A, C and D.
- **C1 flash:** The full SHA-256 matched `9bc3a9c043eb4db38fc66c8475627aa93f834d8a5ca244aad933fecd98abf1b8`. Installed from `15:35:18Z` in `75 s` (exit `0`). Gate 4 ready at `15:36:46Z`: `uptimeSeconds = 30`, `resetReason = software`, `0.5.27-exp21c.2`, `5ghz` channel `100`, Tailscale `Running`. No settings field changed. HDMI `1920x1080` at `30` Hz.
- **C1 page check:** `n=250 frames=45960 late=2`, full screen, no menu bar. Command-R at `15:37:04.891Z`.
- **C1 (not used):**
  - Logger first sample at `uptimeSeconds = 52` (fresh boot rule met). `1` poll error, `0` reboots, HDMI `0` bad samples of `1,800`.
  - `accessUnitsNoSlot` delta `1,303`, `rtpRetransmits` `718`, lowest peer stack `7,876` B, `disconnects` `0`, `linkRefreshFailures` `0`, RSSI median `-70` dBm (min `-74`), channel `100`.
  - Viewer: decoded mean `29.30` fps, `52,666` frames, `0` reconnects, longest decode gap `2.553 s`, `0.111 s` open at end.
  - Page: `n=250 frames=54390 late=0` at `16:07:18.573Z`, `1,813.7 s` after Command-R, so `29.99` fps (inside `29.30` to `30.50`).
  - **Not used:** the `anti-gravity` token's `lastUsedAt` moved from `15:23:06Z` to `16:02:31Z`, inside the soak (Amendment 4 rule 6). Its uses today: `14:43:27Z`, `15:09:55Z`, `15:23:06Z`, `16:02:31Z`.

- **After Corbet stopped every Gemini and Antigravity process on both Macs (reported about `16:24Z`):** the `anti-gravity` token was still used at `16:23:47Z`, `16:25:21Z` and `16:28:58Z` (`getApiAccess` polled each minute from `16:25Z` to `16:33Z`). No process on `Corbets-MacBook-Pro` held a connection to the Mini. The `monitor` token was last used on `2026-12-11`, although `jetkvm-monitor` is running. The C1 rerun did not start.

- **Corbet confirmed the Antigravity MCP was paused.** A `5`-minute watch from `16:47:02Z` saw no `anti-gravity` use (last `16:44:00Z`).
- **C1 rerun reboot (approved, once):** `reboot` with `force = false` sent at `16:52:15Z` (`uptimeSeconds` `4,559` before). Gate 4 ready at `16:52:56Z`. Afterwards `uptimeSeconds = 38`, `0.5.27-exp21c.2`, `5ghz`, Tailscale `Running`, no settings field changed, HDMI `1920x1080` at `30` Hz. Page `n=250`, full screen. Command-R at `16:53:13.581Z`.
- **C1 (rerun):**
  - Logger first sample at `uptimeSeconds = 56`. `0` poll errors, `0` reboots, HDMI `0` bad samples of `1,801`, validity `[]`.
  - `accessUnitsNoSlot` delta `796`, `rtpRetransmits` `591`, lowest peer stack `8,676` B, `disconnects` `0`, `linkRefreshFailures` `0`, RSSI median `-67` dBm (min `-74`), channel `100`.
  - Viewer: decoded mean `29.54` fps, `53,180` frames, `0` reconnects, longest decode gap `1.003 s`.
  - Page: `n=250 frames=54390 late=0` at `17:23:26.970Z`, `1,813.4 s` after Command-R, so `29.99` fps.
  - **Tokens:** no token's `lastUsedAt` moved during the soak, including `anti-gravity` and `jetkvm-desk-hub`. Desk Hub made no call to the Mini for the whole soak, unlike the trial, both picture checks and the first C1 attempt.
  - After the reboot, `getApiAccess` showed older `lastUsedAt` values (`anti-gravity` `16:18:35Z`, Desk Hub `16:23:08Z`) than before it (`16:44:00Z`). The Mini seems to keep the latest use in memory and write it to flash only now and then. A token use inside a soak is still seen, because no soak contains a reboot.

- **Corbet ruled that C1 counts** and asked for Desk Hub to be running from D1 on. Before the D1 flash, `getApiAccess` was polled each minute from `19:31:37Z` to `19:37:54Z`. Desk Hub's token stayed at `16:23:08Z` and no other token moved. The D1 flash did not start. The Mini still runs `0.5.27-exp21c.2` (`uptimeSeconds = 9,943`).

- **Amendment 5 applies from here.** Desk Hub stayed off. Each soak below ran with `stage1.sh`, which flashes the arm, waits for Gate 4, checks the settings fields, HDMI and the page, sends Command-R, logs `1,800 s`, then reads the counter.
- **D1 flash:** The full SHA-256 matched `9b7451f41e95474a0b94891295f00d55108935647733005553402ad4034e33a0`. Installed from `20:31:48Z` in `68 s`. Gate 4 ready at `20:33:08Z`: `uptimeSeconds = 28`, `0.5.27-exp21d.2`, `5ghz`, Tailscale `Running`. No settings field changed. HDMI `1920x1080` at `30` Hz. Page `n=250`, no menu bar. Command-R at `20:33:25.383Z`.
- **D1 (counted):**
  - Logger first sample at `uptimeSeconds = 46`. `0` poll errors, `0` reboots, HDMI `0` bad samples of `1,801`, validity `[]`.
  - `accessUnitsNoSlot` delta `519`, `rtpRetransmits` `26`, lowest peer stack `7,856` B, `disconnects` `0`, `linkRefreshFailures` `0`, RSSI median `-69` dBm (min `-79`), channel `100`.
  - Viewer: decoded mean `29.71` fps, `53,473` frames, `0` reconnects, longest decode gap `1.003 s`.
  - Page: `n=250 frames=54360 late=0` at `21:03:38.551Z`, so `29.98` fps. No token moved.
  - RSSI pair C1/D1: `-67` and `-69`, `2` dB apart.
- **C2 flash:** SHA-256 matched. Installed from `21:03:41Z` in `66 s`. Gate 4 ready at `21:04:59Z` (`uptimeSeconds = 27`, `0.5.27-exp21c.2`, `5ghz`, Tailscale `Running`). No settings field changed. HDMI and page as above. Command-R at `21:05:16.252Z`.
- **C2 (counted):**
  - Logger first sample at `uptimeSeconds = 44`. `0` poll errors, `0` reboots, HDMI `0` bad of `1,801`, validity `[]`.
  - `accessUnitsNoSlot` delta `831`, `rtpRetransmits` `72`, lowest peer stack `8,500` B, `disconnects` `0`, `linkRefreshFailures` `0`, RSSI median `-70` dBm (min `-82`), channel `100`.
  - Viewer: decoded mean `29.54` fps, `53,165` frames, `0` reconnects, longest decode gap `1.029 s`.
  - Page: `n=250 frames=54399 late=0` at `21:35:29.824Z`, so `30.00` fps. No token moved.
- **D2 flash:** SHA-256 matched. Installed from `21:35:32Z` in `71 s`. Gate 4 ready at `21:36:54Z` (`uptimeSeconds = 30`, `0.5.27-exp21d.2`, `5ghz`, Tailscale `Running`). No settings field changed. Page before Command-R: `n=250 frames=57630 late=2`. Command-R sent at `21:37:12.005Z`.
- **D2 (not used):**
  - The page did not reload. The after-screenshot at `22:07:26Z` read `n=250 frames=112170 late=2`: the counter ran on from `57,630` without a break and `late` kept its old value. The page ran the whole time at `54,540` frames in about `1,819 s`, about `30.0` fps, but the soak did not start from the first frame as the method requires.
  - `soak.sh` piped the Command-R step through `tail`, so a failure exit would not have been seen. The step now writes its output to a file and stops on a failure exit. A key that is accepted but does not reload the page is still only seen in the after-screenshot.
  - **Decision (Claude, on procedure only):** D2 is not used and gets the single rerun after a reboot (Amendment 4 rule 1). Its device numbers are recorded for completeness: `accessUnitsNoSlot` delta `660`, `rtpRetransmits` `27`, lowest peer stack `8,416` B, RSSI median `-73` dBm, `0` reboots, `0` poll errors, HDMI `0` bad, decoded mean `29.63` fps, no token moved. They do not enter clause 1.
  - RSSI pair C2/D2 (not used): `-70` and `-73`, `3` dB apart.
- **D2 rerun reboot (approved, once):** `reboot` with `force = false` at `22:08:37Z` (`uptimeSeconds` `1,931` before). Gate 4 ready at `22:09:08Z` (`uptimeSeconds = 26`, `0.5.27-exp21d.2`, `5ghz`, Tailscale `Running`). Page `n=250 frames=115950 late=5`. Command-R at `22:09:26Z`.
- **D2r (not used, viewer stopped):**
  - Page: `n=250 frames=54398 late=0` after the soak, so Command-R did reset the page and the page rate was `30.00` fps.
  - Device: `0` reboots (`uptimeSeconds` `47 -> 1,846`), `5` poll errors, HDMI `0` bad of `1,796`, `disconnects` `0`, `linkRefreshFailures` `0`, RSSI median `-73` dBm (min `-75`), channel `100`, lowest peer stack `8,320` B, no token moved.
  - Video: `accessUnitsSent` `38,866` (every other soak sent `53,168` to `53,480`), `accessUnitsNoSlot` `743`, `rtpRetransmits` `4,475`. The viewer had `11` peer connections (`10` reconnects), decoded `33,740` frames, and its longest gap without a decoded frame was `255.6 s`. The trouble ran from `22:21:54Z` to about `22:36:35Z` (Mini uptime `793` to about `1,673`).
  - **Cause, on this MacBook (`Corbets-MacBook-Pro`), which runs the viewer and the logger:** `pmset -g log` shows `Display is turned off` at `22:21:54Z`, the same second, with the viewer's Chrome for Testing releasing its `WebRTC has active PeerConnections` assertion. The MacBook then went into `Maintenance Sleep` and `DarkWake` cycles and woke at `22:35:54Z` (`Wake from Deep Idle ... lid ... multi-touch/HID Activity`), `41 s` before the trouble ended. The video loss came from the viewer host, not from the firmware.
  - **Rule:** The viewer stopped for a reason other than the Mini (Amendment 2 rule 2), so D2r is not used. It is the second unused soak on arm D after D2, so the rule says stop and ask Corbet.
- **Stopped:** At `23:08:45Z`, Claude stopped the soaks under Amendment 3 rule 10 when it first saw D2r, before the cause was known. C3 had been flashed (SHA-256 matched, installed from `22:39:41Z` in `67 s`, Gate 4 at `22:41:10Z`, `uptimeSeconds = 38`) and its soak had run from `22:41:26Z` for about `27` minutes. It was stopped before its end, has no result and is not used. D3, the short combined load list, Protocol C and Stage 2 did not run.
- **Restore:** The full SHA-256 matched `27939136cd2ba9ee34418b993b1f822c42d57d1e2d1f139d87599e676e6f119c`. Installed from `23:08:50Z` in `72 s`. The installer exited `2`: it could not store the old settings again (`setNetworkSettings: Invalid network settings`). Gate 4 ready at `23:10:14Z`: `uptimeSeconds = 30`, `resetReason = software`, `0.5.27-fork-a986922`, `5ghz` channel `100`, Tailscale `Running`. The only settings field that changed is `getNetworkSettings.webrtc_udp_port_range` (`''` to absent, a field the older image does not have). Auto update off, dev channel off, USB debugging off, update API `https://api.jetkvm.com`, `MEMORY_OWNERS` and `VIDEO_TUNING` absent.

#### Stage 1 Soaks

| Soak | Arm | Status | `accessUnitsNoSlot` | Lowest peer stack (B) | RSSI median (dBm) | `accessUnitsSent` | Reconnects |
| --- | --- | --- | --- | --- | --- | --- | --- |
| C1 (first) | C | not used: token used | `1,303` | `7,876` | `-70` | | `0` |
| C1 | C | counted | `796` | `8,676` | `-67` | `53,203` | `0` |
| D1 | D | counted | `519` | `7,856` | `-69` | `53,480` | `0` |
| C2 | C | counted | `831` | `8,500` | `-70` | `53,168` | `0` |
| D2 | D | not used: page did not reload | `660` | `8,416` | `-73` | `53,340` | `0` |
| D2r | D | not used: viewer host slept | `743` | `8,320` | `-73` | `38,866` | `10` |
| C3 | C | stopped at about 27 min | | | | | |
| D3 | D | not run | | | | | |

- **Clause 1 (D mean `accessUnitsNoSlot` at most half the C mean):** not decided. It needs three counted soaks per arm. Counted so far: C `796` and `831` (mean `813.5`), D `519`. Within-arm spread on C is `1,303` against `796` (`507`) when the unused first C1 is included, and `35` across the two counted C soaks. The one counted D soak is `294.5` below the C mean, smaller than that `507` within-arm spread. D at `519` is above half the C mean (`406.75`).
- **Clause 2 (lowest D peer stack above `2,048` B):** not decided. Every D soak so far, used or not, stayed at `7,856` B or above.
- **Clause 3 (short combined load on D):** not run.
- No overall result. Stage 1 is incomplete and the result describes the Mini without Desk Hub traffic.

#### Corbet's Decision (2026-12-23, After D2r)

Corbet decided that Stage 1 stays incomplete. D2r is not counted and no more soaks run. Report 21 ends here for Stage 1.

- **Clause 1 could not have passed on these numbers without a large C3.** Suppose D2 and D3 had both matched D1 at `519` drops. The D mean would be `519`, so clause 1 would need a C mean of at least `1,038`, a C sum of at least `3,114`. With C1 at `796` and C2 at `831`, C3 would have needed at least `1,487` drops. No counted C soak came near that. The unused first C1, at `1,303`, came closest.
- **Arm D with and without the unused soaks:**

  | Arm D soaks used | Drops (`accessUnitsNoSlot`) | Mean | Lowest peer stack (B) |
  | --- | --- | --- | --- |
  | Counted only (D1) | `519` | `519` | `7,856` |
  | All D soaks (D1, D2, D2r) | `519`, `660`, `743` | `640.7` | `7,856` |

  Against the counted C mean of `813.5`, D is `36 %` lower counting only D1 and `21 %` lower counting every D soak. The unused D soaks would have moved the D mean up, away from the clause 1 threshold.
- **D2 was ruled unused after its count was visible.** The evaluation printed its `660` drops before Claude decided it was not used. The decision rested on the page not reloading, but it was not made blind to the number.
- **Input delay was not measured.** Stage 2 (key latency) did not run. Lower input delay is the main claim of pull request 281, and this report has no data on it.

#### Soak Scripts Committed After Stage 1

The scripts that ran Stage 1 are in `docs/experiments/tools/exp21/` (`soak.sh`, `stage1.sh`, `finish.sh`, `evaluate.py`, `decide.py`, `fields.sh`, `fieldcmp.py`, `page_rpc.mjs`). They read the work folder from `EXP21_DIR`. Two checks were added after Stage 1 stopped and have not run on a soak:

- **Host awake (`host_awake.sh`):** `soak.sh` refuses to start (exit `17`) unless this MacBook runs on AC power with its lid open. It then holds `caffeinate -dims` until the soak ends and checks that the display, idle and system sleep assertions are held. Tested here on AC power with the lid open, and with fake `pmset` and `ioreg` outputs for battery power and a closed lid.
- **Counter restart (`restart_check.py`):** `target_screen.mjs --confirm-restart=5` grabs one frame `5 s` after Command-R. `soak.sh` stops (exit `16`) unless that frame was taken within `10 s` of Command-R, reads `n=250`, and shows no more frames than `30.5` per second since Command-R. Six unit tests cover it, including D2's counter that ran on.

### Part 1: First Build Round (Stopped at Gate 1)

Arm B's bench image left `99,344` B free, below the `102,400` B gate, while its clean image left `103,632` B. Corbet ruled that neither image governs and approved Amendment 1.

- **Upstream refs:** upstream `main` `3fccf2a`, PR 281 head `f4893d2`, PR 283 head `0d5d871`, fork `main` `a986922`. Every merge was clean, with no conflicts.
- **Worktrees:** `~/.worktrees/jetkvm-mini/exp-21-arm-{a,b,c,d}`.

#### Image Sizes and Free Space in the `6 MiB` (`6,291,456` B) OTA Slot

| Arm | Commit | Bench image (B) | Bench free (B) | Clean image (B) | Clean free (B) | Gate (`>= 102,400` B free) |
| --- | --- | --- | --- | --- | --- | --- |
| A | `c3c0f17` | `6,188,640` | `102,816` (`100.4` KiB) | `6,184,352` | `107,104` (`104.6` KiB) | pass / pass |
| B | `a85654f` | `6,192,112` | **`99,344`** (`97.0` KiB) | `6,187,824` | `103,632` (`101.2` KiB) | **FAIL** / pass |
| C | `b19c170` | `6,182,224` | `109,232` (`106.7` KiB) | `6,177,968` | `113,488` (`110.8` KiB) | pass / pass |
| D | `db27c33` | `6,185,696` | `105,760` (`103.3` KiB) | `6,181,424` | `110,032` (`107.5` KiB) | pass / pass |

- PR 281 adds `3,472` B to the image (B minus A). PR 283 removes `6,416` B, because its C5 adapter image is `6,408` B smaller. D is smaller than A.
- Bench images carry `MEMORY_OWNERS=1`, `VIDEO_TUNING=1` and `USB_DEBUGGING=1`, which cost `4,288` B over clean on every arm.

| Arm | Bench SHA-256 | Clean SHA-256 |
| --- | --- | --- |
| A | `4fe6b58fbc90f256bf7306b2ef4644f869d982b323cb9f58bbf823e9a7257c0b` | `e2ff3131536fd82e34c8bb74f58262ddc4f986de30713fd8538fa90d05ea0765` |
| B | `07877e5a0748b74e3f69f943dbb3d2f4b51265548a0643c88646243be786bf7d` | `904fdfe5ea44a15d1d5db54699a129da36d685e9367c3c31b0a0e52bc1161a2b` |
| C | `a5fa59b6451da3d7408e7672883649a3c4864046c66928c786aee1537bc281a5` | `8f6e26c80c119c6dea5d77246c54ed1225120542485a03d42377e5ad22d1b318` |
| D | `f4a3359a019b90fb864dfea1abe8d2e7795926bc1cca442b647622ba618087fe` | `c207ec67aabf9e00872a17e8453fb8a7b19ac5fb110d3389b4d73c66b87d532a` |

#### Host Tests (`Dockerfile` Target `host-tests`, Local Docker on the Mac Mini)

| Arm | Suites passed | Suites failed | Failing subtest |
| --- | --- | --- | --- |
| A | `91` | `1` | `tools/combined_load` unit test `250` |
| B | `91` | `1` | same |
| C | `91` | `1` | same |
| D | `91` | `1` | same |

- The one failure is identical on all four arms: `the Linux watch reports each move of a mouse that sends 250 at once ...` fails with `the watch wrote 0 lines` (`283` pass, `1` fail in that suite). The test needs a Linux input device, which local Docker on macOS does not give the container. Because it fails on A too, Gate 2 does not stop any arm.
- PR 281's new suites ran and passed on B and D inside `components/webrtc_transport/tests/run_host_tests.sh`, including `turns within a video send: interval, bounded receive, sound, full queue, service video, disconnect: OK`.

### Harness Notes (Measured Facts Before Any Hardware Test)

- The Report 06 bench (`bench_exp06.mjs`, `host_workload_agent.py`) and the Report 20 soak logger were never committed. Protocol B's keyframe burst windows need them rebuilt, plus a key receipt agent on `Mac-mini.local` and a way to drop video RTP pulses at the viewer (`dnctl`/`pfctl` with `sudo` on the Mac, or a Linux container with `NET_ADMIN`).
- `mac-mini-kvm` answers `401 Authentication required` on `/device` and `/webrtc/stats`. The starting image and band can't be read until the password is off.
- The clean `0.5.26-keepbuf` image from Report 20 (SHA-256 `363fe02e...`) isn't on disk. If it is still the running image, restoring it means rebuilding `046c95e`, and the rebuilt hash may differ.
