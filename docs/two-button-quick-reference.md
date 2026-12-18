# JetKVM Mini Two-Button Quick Reference

The JetKVM Mini uses two physical buttons whose logical roles (`Top` and `Bottom`) automatically follow display rotation (`0`, `90`, `180`, `270` degrees).

- **Tap threshold:** release under `700 ms`
- **Hold threshold:** hold `700 ms` (visual progress bar appears after `200 ms`, release is consumed after activation)
- **Inactivity timeout:** `15 s` closes any customization overlay without persisting uncommitted previews
- **First press when dark:** wakes the display and consumes that press

## Normal Dashboard

| Input | Action |
|---|---|
| Tap Top | Open system menu |
| Tap Bottom | Advance to next enabled dashboard (wraps around, shows `1.4 s` name + `slot/count` pill, pauses auto-switch for `30 s`) |
| Hold Bottom | Open Customization Drawer for the active dashboard |

## Customization Drawer (Quick Menu)

Cursor starts on **Theme** (`1/5`). Scrollable 4-row window across 5 actions:

1. **Theme** — live full-screen theme preview for the active dashboard
2. **Move dashboard** — grab-and-move slot reordering
3. **Hide dashboard** — remove active dashboard from cycle (blocked when only 1 dashboard remains, settings and theme preserved for restore under All dashboards)
4. **All dashboards** — categorized 30-view checklist + Reset defaults
5. **View options** — per-view and display-wide settings

| Input | Action |
|---|---|
| Tap Bottom | Move highlight to next row (wraps) |
| Hold Bottom | Activate highlighted row |
| Tap Top | Close drawer |

## Live Theme Picker

Renders the active dashboard with its live telemetry latched while you compare themes. Previewing never writes to flash.

| Input | Action |
|---|---|
| Tap Bottom | Preview next compatible theme immediately |
| Hold Bottom | Apply previewed theme to this dashboard and exit |
| Tap Top | Cancel preview and restore previously committed theme |
| 15 s Idle | Cancel preview and restore previously committed theme |

## Dashboard Reordering

Shows the active dashboard inside a cyan move frame with its live slot badge (`#3/8`). Changes stay in RAM until dropped.

| Input | Action |
|---|---|
| Tap Bottom | Shift dashboard forward one slot (wraps last slot to `#1`, preserving relative order of other dashboards) |
| Tap Top or Hold Bottom | Drop dashboard, save to NVS, show `Saved slot N/M` confirmation, and exit |
| 15 s Idle | Cancel uncommitted shifts and restore pre-reorder order |

## All Dashboards Checklist

Grouped by 6 categories (`JetKVM`, `Mac mini`, `Bambu X2D`, `Unraid`, `Home Net`, `Meticulous`) plus **Reset defaults** (row 7).

- Inside a category: **Tap Bottom** advances, **Hold Bottom** toggles enabled/disabled (min-1 guard prevents disabling the last enabled dashboard), **Tap Top** returns to categories.
- **Reset defaults** opens a deliberate confirmation screen defaulting to **Keep current**. Confirming **Reset defaults** restores the default deck only and never touches Wi-Fi, credentials, or device factory settings.

## View Options

Header indicates scope: `View: <Name>` for rows 1-4 (per-dashboard) and `Display (All)` for rows 5-14 (device-wide).

- **Per-dashboard:** `Layout`, `Theme`, `Primary`, `Details`
- **Display-wide:** `Strip Style` (`Port Labels`, `Twin Ports`, `Smart Alert`, `Link Stats`), `Status Strip` (`Always`, `Auto`, `Hidden`), `Auto-Cycle` (`Off`, `10s`, `30s`, `60s`), `Chart Range` (`60s`, `30s`, `15s`), `Chart Scale` (`60s`, `Peak`), `Contrast` (`Std`, `High`, `Night`), `Auto-Switch` (`On`, `Off`), `Default Theme`, `Orientation`, `Brightness`
