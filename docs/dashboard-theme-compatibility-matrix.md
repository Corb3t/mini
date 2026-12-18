# Dashboard, Layout, and Theme Compatibility Matrix

The JetKVM Mini separates four independent concepts:

1. **Dashboard family** — telemetry source (`JetKVM`, `Mac mini`, `Bambu X2D`, `Unraid`, `Home Net`, `Meticulous`)
2. **View / layout** — which readings and chart composition are prioritized (30 views, IDs `0..29`)
3. **Theme** — visual design language applied to a view (per-dashboard override or inherited `Default Theme`)
4. **Status strip** — persistent 34 px connection bar (`Port Labels`, `Twin Ports`, `Smart Alert`, `Link Stats`) with `Always`, `Auto`, or `Hidden` visibility

## 30-View Deck Catalog & Theme Compatibility

| ID | Slug | Family | Label | Native Layout | Compatible Themes |
|---:|---|---|---|---:|---|
| 0 | `overview` | JetKVM | Overview | — | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 1 | `ai_ops` | JetKVM | AI Ops | — | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 2 | `network` | JetKVM | Network | — | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 3 | `desk_card` | JetKVM | Desk Card | — | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 4 | `pulse` | Mac mini | Mac Pulse | 1 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 5 | `twin_dials` | Mac mini | Twin Dials | 2 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 6 | `channels` | Mac mini | Channels | 3 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 7 | `traffic` | Mac mini | Traffic | 4 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 8 | `agent_watch` | Mac mini | Agent Watch | 5 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 9 | `mosaic` | Mac mini | Mosaic | 6 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 10 | `bambu_build_plate` | Bambu X2D | Build Plate | 7 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 11 | `bambu_thermals` | Bambu X2D | Thermals | 8 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 12 | `bambu_spool_rack` | Bambu X2D | Spool Rack | 9 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 13 | `bambu_time_dial` | Bambu X2D | Time Dial | 10 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 14 | `bambu_layer_stack` | Bambu X2D | Layer Stack | 11 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 15 | `bambu_job_ticket` | Bambu X2D | Job Ticket | 12 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 16 | `array_bay` | Unraid | Array Bay | 13 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 17 | `container_wall` | Unraid | Containers | 14 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 18 | `load_rings` | Unraid | Load Rings | 15 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 19 | `airwaves` | Unraid | Airwaves | 16 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 20 | `drive_temps` | Unraid | Drive Temps | 17 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 21 | `homelab_pulse` | Unraid | Homelab Pulse | 18 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 22 | `home_net_overview` | Home Net | Home Net | 19 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 23 | `home_net_bands` | Home Net | Wi-Fi Bands | 20 | Classic, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 24 | `meticulous_machine` | Meticulous | Espresso Machine | 21 | Meticulous, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 25 | `meticulous_dial` | Meticulous | Brew Dial | 22 | Meticulous, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 26 | `meticulous_cover` | Meticulous | Profile Cover | 23 | Meticulous, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 27 | `meticulous_graph` | Meticulous | Shot Graph | 24 | Meticulous, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 28 | `meticulous_scale` | Meticulous | Cup Scale | 25 | Meticulous, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |
| 29 | `meticulous_glance` | Meticulous | Espresso Glance | 26 | Meticulous, SwiftUI, Material, Cyberpunk, Vice Coast, Blueprint, Pixel Grove |

## Default Theme Inheritance Rules

- Setting a view's theme to `default` inherits `defaultTheme` (`classic`, `swiftui`, `material`, `cyberpunk`, `vice_coast`, `blueprint`, or `pixel_grove`).
- When `defaultTheme` is `classic`, Meticulous views (`24..29`) resolve to the dedicated `meticulous` visual language so espresso dashboards always render in their tailored aesthetic unless explicitly overridden to one of the six Theme Lab languages.
- `meticulous` is valid only as a per-view theme on Meticulous views and is rejected as a global `defaultTheme`.

## Status Strip Styles

| Style ID | Slug | Behavior |
|---:|---|---|
| 0 | `port_labels` | Explicit `HDMI` / `USB` text labels with check/cross/unknown glyphs and viewer count |
| 1 | `twin_ports` | Compact pill badges with HDMI, USB, viewer, and network status icons |
| 2 | `smart_alert` | Priority banner highlighting the highest-severity issue (`TELEMETRY OFFLINE`, `NO HDMI SIGNAL`, `USB NOT CONFIGURED`, `DATA STALE`, active viewers, or `ALL LINKS OK`) |
| 3 | `link_stats` | Compact dot-coded `HDMI`/`NO VID`, `HID`/`USB-`, and `LIVE Nv` / `<age>s Nv` / `OFF Nv` |
