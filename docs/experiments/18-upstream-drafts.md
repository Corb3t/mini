# Upstream Issue Drafts

Drafts only. Neither draft has been posted to `jetkvm/mini` or `jetkvm/os-services`.

Verification references:
- Draft 1 stock display behavior checked against `jetkvm/mini` commit `8341fc9` (`components/jetkvm_screen/README.md`, `jetkvm_screen.c`, `ui/screens.h`). Desk Card static symbol sizes (`192` B `s_desk_card` in static PSRAM, `124` B static widget handles) come from the 32-bit ESP32-P4 firmware build on `prune/display-memory`. The `36`-widget LVGL pool cost (`8,928` B live / `7,808` B peak delta, `9,244` B combined upper bound, `0` B image buffer) was measured in a 64-bit host build of LVGL 9.3.0, not on the Mini.
- Draft 2 protocol facts checked against `jetkvm/os-services` `PROTOCOL.md` at commit `ab9a0e20423089d15fd58dda7f2f472ab07291bd` (`ab9a0e2`).

---

## Draft 1: `jetkvm/mini` (Token-authenticated display status card RPC)

**Proposed title:** Proposal: token-authenticated RPC to show a structured status card on the Mini display

**Body:**

The JetKVM Mini already has a 240x240 display and token-authenticated JSON-RPC over HTTP. Today, the display shows either a live HDMI input preview (in screen mode) or local device pages: the home screen (cloud state and active session count, IPv4 address, Wi-Fi SSID or Ethernet IPv6/MAC address, and USB/HDMI status) plus on-device menu, status, about, hotspot QR, and regulatory pages. There is no way for a client to show structured telemetry from the target computer.

Proposed shape:

- Method: `setDisplayCard`, requiring a `Control` token or a dedicated display permission (`View` is read-only and cannot write to the physical screen). Payload fields: `title` (short string), `value` (primary metric string), up to four `rows` (`label`, `value`), `severity` (`ok`, `info`, `warn`, `error`, mapped to theme colors on the Mini), and `ttlSec` (after which the card marks itself stale or returns to the default screen).
- Rendering stays on the Mini. The client sends small structured values (typically under 512 bytes), never raw images or fonts.
- Client cards carry a visible marker on the screen so they cannot pose as device messages.
- Memory footprint is fixed and needs no image buffer. In the 32-bit ESP32-P4 firmware build, the card uses 192 bytes of static PSRAM for the card struct and 124 bytes of static widget handles. In a 64-bit host build of LVGL 9.3.0 (not measured on the Mini, so an upper bound for 32-bit ESP32-P4), the card view's 36 LVGL widgets use 8,928 bytes in the LVGL pool (9,244 bytes combined upper bound).
- On JetKVM hardware without a physical screen, the same RPC state can surface as a compact status card in the web UI so the interface stays consistent across models.

This is intentionally narrow: one card, fixed field limits, no arbitrary layout language, and no background polling from the Mini.

Before anyone writes a PR, would the maintainers want a minimal `setDisplayCard` RPC like this in `jetkvm/mini`?

---

## Draft 2: `jetkvm/os-services` (Service ID 7 for structured host status)

**Proposed title:** Proposal: Service ID 7 (`status`) for structured target-host telemetry

**Body:**

`PROTOCOL.md` defines services 0 to 6: `session`, `video`, `clipboard`, `terminal`, `file`, `update` and `accessibility`. I would like to propose service 7, `status`, so the sender can publish small structured records about the target computer.

Gating. Following the pattern of `video_snapshot` and `clipboard_primary`, the KVM adds an optional `status_enabled` member to `session.config`. The sender registers service 7 only when it is true. A KVM that omits it never receives status traffic, and senders already ignore unknown members.

Messages. `status.capabilities` registers the service. `status.record` carries one record: a title, up to four labeled values, a severity and a TTL in seconds. Records stay far below the 64 KiB limit for non-video payloads.

Presentation stays with the KVM. A KVM with a screen can draw the record. One without a screen can show it in its web UI or forward it over MQTT.

Why it helps. Status arrives over the existing USB link with no network path, no IP discovery and no token setup on the target. Health stays visible even when the target's network is down.

Defense in depth. Under Errors and session end, a receiver still skips unknown services, so a misbehaving sender cannot break an older KVM.

Would you want service 7 in `PROTOCOL.md` before anyone writes code or a schema PR?
