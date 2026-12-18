# Deck Persistence, Backward Compatibility, and Rollback Strategy

## Storage Architecture (Dual-Record NVS)

The firmware stores dashboard deck configuration in the `jk_display` NVS namespace using two separate records:

| NVS Key | Magic | Version | Size | Contents |
|---|---|---:|---:|---|
| `deck_v1` | `JKD1` (`0x31444B4A`) | `1` | `48 B` | Legacy 22-view order (`0..21`), `enabled_mask`, `active_slot`, `customized`, `auto_switch_off`, `auto_cycle_sec`, `port_bar_mode`, `contrast_mode`, `trace_scale_mode`, `deck_revision`, `crc32` |
| `deck_v2` | `JKD2` (`0x32444B4A`) | `2` | `128 B` | Full 30-view order (`0..29`), 32-bit `enabled_mask`, `active_slot`, `customized`, `auto_switch_off`, `auto_cycle_sec`, `port_bar_mode`, `port_bar_style`, `contrast_mode`, `trace_scale_mode`, `trace_range_mode`, `default_theme`, `event_mask`, `themes[30]`, `view_opts[30]`, `deck_revision`, `crc32` |

Both struct sizes are enforced at compile time (`_Static_assert(sizeof(jetkvm_screen_deck_nvs_t) == 48U)` and `_Static_assert(sizeof(jetkvm_screen_deck_nvs_v2_t) == 128U)`).

## Write Strategy & Flash Wear Protection

- **Debounced worker:** On-device edits and companion RPC updates mark the deck dirty and schedule an async NVS save worker (`deck_save`) after a `3 s` debounce (`JETKVM_DECK_NVS_DEBOUNCE_MS`).
- **Reorder transaction:** Shifting a dashboard across multiple positions stays entirely in RAM until dropped (`Tap Top` or `Hold Bottom`), avoiding flash writes per tap.
- **Theme preview non-persistence:** Previewing themes never dirties NVS. Only explicit `Hold Bottom` apply writes to flash.
- **KVM & stream gating:** NVS saves are deferred while `kvm_busy` or `viewer_streaming` is active so flash writes never stall video capture or HID input.
- **Exponential retry backoff:** Failed NVS writes retry at `3 s -> 6 s -> 12 s -> 24 s`. New edits during a failure preserve the active backoff deadline instead of collapsing retry spacing.
- **Dual write:** Every save seals and writes `deck_v2`, then projects the compatible `0..21` subset into `deck_v1` with the matching `deck_revision`.

## Boot Load & Reconciliation

On boot (`jetkvm_screen_deck_nvs_load(restore)`):

1. Read both `deck_v2` and `deck_v1` and validate magic, version, bounds, uniqueness, enabled mask, and CRC32.
2. If `deck_v2` is valid and (`!v1_ok` or `v2.deck_revision >= v1.deck_revision`), load `deck_v2`.
3. Else if `deck_v1` is valid (first boot after upgrading from v1 firmware, or after rolling back to v1 and editing on v1), promote `deck_v1` via `jetkvm_deck_nvs_v1_to_v2()`, preserving all v1 view IDs (`0..21`), order, and options while initializing `default_theme = classic`, `themes[*] = default`, `port_bar_style = port_labels`, and `trace_range_mode = 60s`.
4. If both records are corrupt or missing, seed the safe default deck without crashing.

## Backward Compatibility & Companion Synchronization

- **ID stability:** Existing view IDs `0..21` are never renumbered. New Home Network (`22..23`) and Meticulous (`24..29`) views occupy IDs `22..29`.
- **Legacy companion safety:** An older web UI or Command Center that calls `setDisplayDeck` without `themes`, `defaultTheme`, `viewOpts`, `portBarStyle`, `traceRange`, or `eventMask` leaves those v2 fields intact on the Mini.
- **Forward compatibility:** `frontend/jetkvm-ui/src/utils/displayDeck.ts` preserves unknown valid slugs (`^[a-z0-9_]{1,32}$`) in `views`, `themes`, and `viewOpts` across round-trips.
- **Optimistic concurrency:** `expectedRevision` returns JSON-RPC `-32009` (`Deck revision changed on device`) when physical edits on the Mini advance `deck_revision` ahead of a companion client. Both JetKVM Web UI and Command Center reload device state on `-32009`.
- **Per-device isolation:** Each Mini persists its own `jk_display` NVS namespace independently; `desk_hub.py` also tracks per-Mini `PREFERRED_FACES` across all 6 families.

## Rollback Procedure

1. Flashing previous v1 firmware requires no NVS wipe.
2. On boot, v1 firmware ignores `deck_v2` and reads `deck_v1`, which already contains the user's `0..21` dashboard order, options, and revision.
3. If the user later upgrades back to v2 firmware after editing on v1, `v1.deck_revision > v2.deck_revision` triggers clean promotion of the newer `deck_v1` record.
4. On-device **Reset defaults** resets only `deck_v2`/`deck_v1` to default deck settings and leaves Wi-Fi, Tailscale, auth, and `local_display_settings` untouched.
