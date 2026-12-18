# Third-Party Notices & Asset Provenance — JetKVM Command Center

JetKVM Command Center (`apps/jetkvm-command-center`) is licensed under the repository's MIT License (`LICENSE`).

## Vendored JavaScript Modules (`ui/vendor/preact/`)

Vendored zero-build ES modules (`ui/vendor/preact/versions.json`):

| Package | Version | License | License File |
| --- | --- | --- | --- |
| `preact` (`preact.mjs`, `hooks.mjs`) | 11.2.0 | MIT | `ui/vendor/preact/LICENSE-preact.txt` |
| `htm` (`htm.mjs`, `htm-preact.mjs`) | 3.1.1 | Apache-2.0 | `ui/vendor/preact/LICENSE-htm.txt` |
| `@preact/signals` (`signals.mjs`) | 2.11.4 | MIT | `ui/vendor/preact/LICENSE-signals.txt` |
| `@preact/signals-core` (`signals-core.mjs`) | 1.14.5 | MIT | `ui/vendor/preact/LICENSE-signals.txt` |
| `preact-iso` (license notice retained) | 2.12.2 | MIT | `ui/vendor/preact/LICENSE-preact-iso.txt` |

## Visual Assets & Provenance (`ui/assets/` and `Art/`)

- **Vector Hardware & OS Screens (`ui/assets/*.svg`, `ui/displays.js`, `ui/feeds.js`, `ui/metrics.js`):** Original vector illustrations created for JetKVM Command Center (`mini.svg`, `nas.svg`, `tower.svg`, `rack.svg`, `mac.svg`, `unraid.svg`, `pc.svg`, `server.svg`, `linux.svg`, plus SVG physical JetKVM Mini and Standard JetKVM displays).
- **Desktop Wallpapers (`ui/assets/blue.webp`, `ui/assets/coral.webp`, `ui/assets/summit.webp`):** Generated locally via Draw Things using **FLUX.2 [klein] 4B** (Apache-2.0 license). Battle plan and grading records are preserved in `docs/lora-battle/` (`plan.json`, `selection.md`, `blue.json`, `coral.json`, `summit.json`).
- **3D Optical Viewer & Agent-Eye Cutouts (`ui/assets/eye-person.webp`, `eye-claude.webp`, `eye-codex.webp`, `eye-gemini.webp`, `eye-mcp.webp`):** Generated locally via `drawthings-local-studio/scripts/dt_generate.py` (`hardware-qwen` preset on **Qwen Image 2512 + Lightning 2512 + Studio Realism**, Apache-2.0), promoted in `Corb3t/visual-vault` under `jetkvm-command-center/eye-*`, with source PNGs, `.cutout.png` masters, and JSON sidecars preserved in `Art/` and `Specs/eye-*.json`.
- **Additional Studio Hardware Cutouts & Wallpapers (`Art/` & `Specs/`):** Generated locally on port `7865` via `drawthings-local-studio/scripts/dt_generate.py` using **Qwen Image 2512 + Lightning 2512** (Apache-2.0), **Z-Image Turbo 1.0** (Apache-2.0), and **FLUX.2 [klein] 4B** (Apache-2.0), with full JSON generation sidecars preserved alongside each PNG.
