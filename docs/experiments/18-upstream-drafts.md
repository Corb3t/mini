# Upstream Issue Drafts

Drafts only. Neither draft has been posted to `jetkvm/mini` or `jetkvm/os-services`.

---

## Draft 1: `jetkvm/mini` (Token-authenticated display status card RPC)

**Proposed title:** Proposal: token-authenticated RPC to show a structured status card on the Mini display

**Body:**

The JetKVM Mini already has a 240x240 display and token-authenticated JSON-RPC over HTTP. Today, the display only shows local device status (HDMI, USB, viewer count, network). A small token-authenticated RPC for a structured status card would let host scripts or homelab collectors show target-machine telemetry on the screen without touching firmware or pushing bitmaps.

Proposed shape:

- Method: `setDisplayCard` (Control or View-scoped token, or a dedicated display capability) with a small JSON payload: `title` (short string), `value` (primary metric string), up to four `rows` (`label`, `value`), `severity` (`ok`, `info`, `warn`, `error`, mapped to theme colors on the Mini), and `ttlSec` (after which the card marks itself stale or falls back to the default screen).
- Rendering stays on the Mini. The client sends small structured values (typically under 512 bytes), never raw images or fonts.
- Memory footprint is bounded. In local testing on an ESP32-P4 Wi-Fi Mini, storing one fixed-size card struct costs 192 bytes of static PSRAM and renders directly into LVGL's existing partial-mode flush buffer without allocating a separate full-screen framebuffer.
- On JetKVM hardware without a physical screen, the same RPC state can surface as a compact status card in the web UI so the interface stays consistent across models.

This is intentionally narrow: one card, fixed field limits, no arbitrary layout language, and no background polling from the Mini.

Before anyone writes a PR, would the maintainers want a minimal `setDisplayCard` RPC like this in `jetkvm/mini`?

---

## Draft 2: `jetkvm/os-services` (Service ID 7 for structured host status)

**Proposed title:** Proposal: Service ID 7 (`status`) for structured target-host telemetry

**Body:**

`PROTOCOL.md` currently defines service IDs `0` through `6` (`session`, `clipboard`, `audio`, `input`, `file`, `video`, `console`). I would like to propose service ID `7` (`status`) so the host daemon can publish small structured status records about the target computer directly to the KVM.

Proposed flow:

- Under `Service registration`, the sender registers service `7` with a capabilities message advertising its supported record fields and minimum update interval.
- The sender then publishes compact structured records (for example a title, up to four labeled key-value pairs, a severity level, and a TTL) well within the 64 KiB non-video message limit defined in `Envelope`.
- The KVM owns presentation. A Mini can draw the record on its 240x240 LCD, a screenless KVM can display it in its web UI, and a headless deployment can forward it over MQTT.

Why this is safe for existing KVMs:

- Under `Errors and session end`, a receiver skips any message whose service ID or message kind it does not recognize.
- Under `Service registration`, every service other than `session` stays off until registered, so older receivers never receive unsolicited status traffic.
- Under `session.config`, senders ignore unknown configuration members, keeping negotiation forward-compatible.

Why this is useful:

- Status travels over the existing USB link with no network path, no IP discovery, and no API token management on the target host. That makes host health visible even when the target's network stack is down or isolated.

Before anyone writes code or a schema PR, would you want service ID `7` (`status`) added to `PROTOCOL.md`?
