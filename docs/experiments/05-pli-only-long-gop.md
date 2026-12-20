# Experiment 05: Long GOP with Keyframes on PLI Only

## Pre-Code Design Contract

### Hypothesis
Stock firmware configures `esp_h264` with `H264_KEYFRAMES_PER_SECOND = 1` on the Wi-Fi board (`GOP = fps`, emitting one `~64..70 KB` IDR every `1.0 s`) and `2` on the Ethernet board (`GOP = fps / 2`, two IDRs per second). On a static desktop at `QP = 28`, pure skip P-frames are `12..40 B` (`~3..10 kbps`), so periodic IDR refresh accounts for over `97%` of static stream bandwidth (`~513..567 kbps` at `1080p30` and `~470..486 kbps` at `720p60`), while every `100..160 KB` keyframe burst on SDIO Wi-Fi increases queue occupancy and jitter.

The ESP32-P4 rev 3 H.264 hardware encoder (`h264_gop_conf_reg_t.gop_num`) natively supports infinite hardware GOP when `gop_num == 0`, and its SPS uses `pic_order_cnt_type = 2` with `log2_max_frame_num_minus4 = 4` (`MaxFrameNum = 256`), where non-IDR reference P-slices wrap 8-bit `frame_num` modulo `256`. Separating `bool cur_is_idr` / `bool need_first_idr` from `uint8_t frame_num` in `esp_h264_enc_single_hw.c` and programming `h264_hal_set_gop(&hw_hd->h264_hal, 0, true)` when `CONFIG_JETKVM_EXP_PLI_ONLY_GOP` is enabled will emit IDR keyframes strictly on initial stream start (`sync_idr`), incoming RTCP PLI (`webrtc_rtcp_has_video_pli` -> `handle_video_pli`), or encoder overflow/error recovery. On the static workload at equal `QP = 28.00`, steady-state bitrate should drop by over `95%` without degrading post-loss Wi-Fi recovery time beyond `2x` stock, because stock WebRTC recovery after mid-GOP packet loss is already driven by RTCP PLI.

### Primary Metric
1. **Steady-state bitrate (`kbps`) at equal `QP` (`28.00`) on the static desktop workload** at `1080p30` and `720p60` (measured over an `10 s` window after initial connection sync-IDR, spanning `> 256` frames so 8-bit `frame_num` wrap is exercised on every run).
2. **Recovery time (`ms`) after forced bidirectional `300 ms` UDP packet loss on Wi-Fi** (Linux kernel `tc` `u32` UDP drop filter to/from `mac-mini-kvm` during active `video` motion, measured from packet-loss clearance `t_loss_end` until `3` fresh video frames are decoded in Chromium, `4` loss events per run at `1080p30` and `720p60`).

### Kill Criterion
- **Kill the idea if mean recovery time after forced Wi-Fi packet loss is more than twice (`> 2.0x`) the flag-off baseline** in either `1080p30` or `720p60`, or if `frame_num` wrap past `255` causes decoder stalls or spontaneous PLIs on an loss-free stream.

### Kconfig Option
- `CONFIG_JETKVM_EXP_PLI_ONLY_GOP` (`bool`, `default n`).

## Implementation Summary

- **Branch:** `exp/05-pli-only-long-gop` (off `029bedb`)
- **Hardware H.264 Driver (`patches/esp_h264-1.4.1-pli-only-gop.patch`):**
  - Stock `esp_h264_enc_single_hw.c` coupled IDR slice emission and ISR DMA reference reconfiguration to `hw_hd->frame_num == 0` (`uint8_t`), making an infinite P-frame chain impossible because wrapping `frame_num` `255 -> 0` inadvertently turned frame `256` into an IDR or misaligned DMA reference buffers.
  - Added `cur_is_idr` and `need_first_idr` under `CONFIG_JETKVM_EXP_PLI_ONLY_GOP`, set `cfg_h264_hal.gop = 0` (`gop_conf.gop_num = 0`, documented in ESP32-P4 rev 3 silicon header `h264_struct.h` as infinite hardware GOP), and let `uint8_t frame_num` wrap `0..255` across non-IDR P-slices (`SPS log2_max_frame_num_minus4 = 4`, `pic_order_cnt_type = 2`) while resetting `frame_num = 0` and `cur_is_idr = true` only on initial open, `esp_h264_enc_force_idr()` (sync-IDR / RTCP PLI / FIR / slot recovery), or hardware encode error.
- **RTCP Feedback & PLI Cooldown (`components/webrtc_transport/rtcp_feedback.c`, `webrtc_transport.c`):**
  - Extended `webrtc_rtcp_has_video_pli()` under `CONFIG_JETKVM_EXP_PLI_ONLY_GOP` to recognize RTCP PSFB FIR (`PT=206, FMT=4`) alongside PLI (`PT=206, FMT=1`).
  - Reduced `WEBRTC_PLI_MIN_INTERVAL_US` from `250 ms` to `120 ms` under `CONFIG_JETKVM_EXP_PLI_ONLY_GOP` so consecutive loss bursts do not wait a quarter-second behind an earlier PLI cooldown.
- **Build Artifacts (`jetkvm-mini-wireless`):**
  - Flag-OFF (`0.5.26-exp05off`, `JETKVM_EXP_PLI_ONLY_GOP=False`): `6,153,616` B, SHA-256 `cfd2cea72f642a8051a876752b6330411db01437f9e129d64f55b9de82c299e2`
  - Flag-ON (`0.5.26-exp05on`, `JETKVM_EXP_PLI_ONLY_GOP=True`): `6,153,616` B, SHA-256 `72b33ba1747f473d1a8cb2a2d13af708f86ca6e7cac34951bb1a12c6f49f27b1`

## Method

- **Unit & Network:** `mac-mini-kvm` (`192.168.1.111`, ESP32-P4 rev 3 + ESP32-C5 SDIO Wi-Fi), HDMI + USB connected to `Mac-mini.local` (`192.168.1.110`).
- **Alternating Order:** Six remote OTA flashes in strict alternating pairs (`off-1, on-1, off-2, on-2, off-3, on-3`), testing both `1920x1080@30` and `1280x720@60` on every run:
  1. **Equal-QP Static Desktop Window (`10.0 s`):** After initial connection sync-IDR and `1.4 s` settle on the static IDE desktop workload (`view-static`), reset `/webrtc/stats` intervals and measured `10.0 s` (`300..301` frames at `1080p30`, `601..602` frames at `720p60`), ensuring every run crossed `frame_num` `255 -> 0` at least once (`1080p30`) or twice (`720p60`).
  2. **Forced Wi-Fi Packet-Loss Recovery (`4 x 300 ms` per mode per run = `12` trials/mode/flag):** Switched `Mac-mini.local` to full-screen `60 fps` `testsrc2` video motion, installed port-scoped bidirectional Linux `tc` `u32` UDP `action drop` filters on the active WebRTC UDP port for `300 ms` (`136..217` lost video RTP packets per burst), removed the drop filter at `t_clear`, and measured wall time until Chromium `inbound-rtp.framesDecoded` advanced by `>= 3` frames.
  3. **Combined Load Verification:** Ran `tools/combined_load/run.sh --list=short` on `0.5.26-exp05on`.

## Measured Results

### 1. Equal-QP Static Desktop (`10.0 s` Window)

| Mode | Metric | Flag OFF Mean (Spread) | Flag OFF Raw (`run1, run2, run3`) | Flag ON Mean (Spread) | Flag ON Raw (`run1, run2, run3`) | Delta |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `1080p30` | Mean QP | `28.00` (`0.00`) | `28, 28, 28` | `28.00` (`0.00`) | `28, 28, 28` | `0.00` (equal QP) |
| `1080p30` | Steady Bitrate (`kbps`) | `514.72` (`0.17`) | `514.72, 514.80, 514.63` | **`5.25`** (`2.91`) | `3.35, 6.14, 6.26` | **`-98.98%` (`-509.47 kbps`)** |
| `1080p30` | Access-Unit Bytes (`10 s`) | `644,855` (`170`) | `644815, 644790, 644960` | **`6,576`** (`3,640`) | `4200, 7689, 7840` | **`-98.98%`** |
| `1080p30` | IDR / P Frames (`10 s`) | `10.0 / 290.7` | `10/291, 10/290, 10/291` | **`0.0 / 301.0`** | `0/301, 0/301, 0/301` | `-10 IDRs / 10 s` |
| `1080p30` | Browser Decoded FPS | `30.03` (`0.02`) | `30.03, 30.04, 30.02` | `30.02` (`0.01`) | `30.03, 30.02, 30.02` | `-0.01 fps` |
| `1080p30` | Encode Time (`ms/frame`) | `32.865` (`0.001`) | `32.865, 32.866, 32.865` | `32.880` (`0.001`) | `32.880, 32.880, 32.879` | `+0.015 ms` |
| `1080p30` | Freezes / Spontaneous PLIs | `0 / 0` | `0/0, 0/0, 0/0` | **`0 / 0`** | `0/0, 0/0, 0/0` | `0` (`frame_num` wrap clean) |
| `720p60` | Mean QP | `28.00` (`0.00`) | `28, 28, 28` | `28.00` (`0.00`) | `28, 28, 28` | `0.00` (equal QP) |
| `720p60` | Steady Bitrate (`kbps`) | `490.95` (`5.76`) | `492.78, 492.92, 487.16` | **`8.25`** (`6.75`) | `5.76, 6.47, 12.51` | **`-98.32%` (`-482.70 kbps`)** |
| `720p60` | Access-Unit Bytes (`10 s`) | `615,165` (`7,402`) | `617632, 617632, 610230` | **`10,336`** (`8,468`) | `7212, 8115, 15680` | **`-98.32%`** |
| `720p60` | IDR / P Frames (`10 s`) | `10.0 / 591.7` | `10/592, 10/592, 10/591` | **`0.0 / 601.3`** | `0/601, 0/601, 0/602` | `-10 IDRs / 10 s` |
| `720p60` | Browser Decoded FPS | `60.02` (`0.09`) | `60.04, 60.06, 59.97` | `60.11` (`0.20`) | `60.06, 60.24, 60.04` | `+0.09 fps` |
| `720p60` | Encode Time (`ms/frame`) | `14.534` (`0.001`) | `14.534, 14.534, 14.533` | `14.547` (`0.004`) | `14.547, 14.545, 14.549` | `+0.013 ms` |
| `720p60` | Freezes / Spontaneous PLIs | `0 / 0` | `0/0, 0/0, 0/0` | **`0 / 0`** | `0/0, 0/0, 0/0` | `0` (`2x frame_num` wraps clean) |

### 2. Forced Bidirectional `300 ms` Packet-Loss Recovery (`video` Motion)

| Mode | Metric | Flag OFF Mean (Spread) | Flag OFF Run Means (`run1, run2, run3`) | Flag ON Mean (Spread) | Flag ON Run Means (`run1, run2, run3`) | Ratio (`ON / OFF`) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `1080p30` | Recovery Time (`ms`) | `141.18` (`59.96`) | `111.32, 171.28, 140.94` (`min..max 53.73..228.31`) | `173.53` (`56.70`) | `176.96, 200.17, 143.47` (`min..max 96.62..284.81`) | **`1.23x`** (`<= 2.0x` PASS) |
| `1080p30` | Trials Recovered | `12 / 12` | `4/4, 4/4, 4/4` (`nackSum=19, pliSum=0`) | `12 / 12` | `4/4, 4/4, 4/4` (`nackSum=24, pliSum=0`) | `100%` |
| `720p60` | Recovery Time (`ms`) | `105.02` (`60.61`) | `86.67, 144.50, 83.89` (`min..max 53.29..176.57`) | `102.83` (`28.91`) | `114.55, 108.31, 85.64` (`min..max 53.29..177.36`) | **`0.98x`** (`<= 2.0x` PASS) |
| `720p60` | Trials Recovered | `12 / 12` | `4/4, 4/4, 4/4` (`nackSum=17, pliSum=0`) | `12 / 12` | `4/4, 4/4, 4/4` (`nackSum=17, pliSum=0`) | `100%` |

## Kill-Criterion Check

1. **Post-loss recovery ratio:** `1.23x` at `1080p30` (`173.53 ms` vs `141.18 ms`, inside overlapping run-to-run spread `56.70..59.96 ms`) and `0.98x` at `720p60` (`102.83 ms` vs `105.02 ms`). Both are well below the `2.0x` kill threshold (`282.36 ms` at `1080p30`, `210.04 ms` at `720p60`).
2. **8-bit `frame_num` wrap stability:** Every `1080p30` run encoded `301` consecutive P-frames (crossing `255 -> 0`) and every `720p60` run encoded `601..602` consecutive P-frames (crossing `255 -> 0` twice) with `0` freezes, `0` dropped frames, and `0` spontaneous browser PLIs.
3. **`combined_load --list=short` (`0.5.26-exp05on`):** **`PASS`** (`3 min 23 s`, `USABILITY no glitch`, `uploadBytesPerSecond = 2046 KiB/s`, `video` PSRAM `1156.8 KiB` / `128 B` kept).

## Verdict

- **WIN on static/idle desktop bandwidth (`-98.98%` at `1080p30`, `-98.32%` at `720p60` at identical `QP = 28.00`), PASS on `300 ms` packet-loss recovery (`1.23x` at `1080p30`, `0.98x` at `720p60`, both inside run spread and well below `2.0x`).**
- **Mechanism:** Eliminating the `1 Hz` (`Wi-Fi`) / `2 Hz` (`Ethernet`) unconditional `~64 KiB` IDR refresh removes `98..99%` of steady-state RTP/SDIO traffic when the host screen is static while keeping full `30.02` / `60.11 fps` responsiveness (unlike Idea 4's FPS gating, `33 ms` / `16.7 ms` P-frame cadence continues uninterrupted, so Chromium's `150 ms` `inbound-rtp` freeze counter remains `0`). During `300 ms` (`140..217` packet) Wi-Fi outages, `esp_peer`'s `1 MiB` / `1536`-packet RTP send queue repairs the entire gap via RTCP NACK retransmission in `103..174 ms` without even needing an IDR, while unrecoverable gaps fall back to RTCP PLI / FIR (`120 ms` cooldown).

## What We Would Test Next

1. **Outages exceeding the `1536`-packet (`1 MiB`) RTP NACK retransmission cache (`>= 1.5..2.0 s` blackout at high motion):** Force NACK cache eviction so recovery must complete a full RTCP PLI -> forced hardware IDR round-trip under heavy Wi-Fi loss, and verify whether PLI retransmission pacing in Chromium ever delays recovery when the PLI packet itself encounters loss.
2. **Long-duration (`30+ minute`) macroblock drift / quantization accumulation soak:** Verify whether ESP32-P4 hardware integer motion compensation exhibits any subtle chroma/luma drift after `> 50,000` consecutive P-frames without an IDR, and whether a very long safety ceiling (e.g., `GOP = 600..1800` frames = `20..60 s`, or IDR only after `N` high-motion frames followed by settle) captures `> 97%` of the bandwidth win while bounding worst-case drift.
