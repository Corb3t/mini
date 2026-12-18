#!/usr/bin/env python3
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
OUT_DIR = REPO_ROOT / "docs" / "visual-qa"
FFMPEG = "/opt/homebrew/bin/ffmpeg"
SIM_BIN = Path("/tmp/jk-sim-build/jetkvm_mini_simulator")


def read_ppm(path: Path):
    data = path.read_bytes()
    end = data.index(b"\n255\n") + 5
    return 240, 240, data[end:]


def write_png(path: Path, w: int, h: int, rgb: bytes):
    raw = bytearray()
    stride = w * 3
    for y in range(h):
        raw.append(0)
        raw.extend(rgb[y * stride:(y + 1) * stride])

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")
    path.write_bytes(png)


def make_contact_sheet(tiles, cols: int, out_path: Path, scale: int = 1, pad: int = 8):
    rows = (len(tiles) + cols - 1) // cols
    tw = 240 * scale
    th = 240 * scale
    W = cols * tw + (cols + 1) * pad
    H = rows * th + (rows + 1) * pad
    buf = bytearray([14, 18, 28] * (W * H))
    for idx, rgb in enumerate(tiles):
        r = idx // cols
        c = idx % cols
        ox = pad + c * (tw + pad)
        oy = pad + r * (th + pad)
        for y in range(240):
            for sy in range(scale):
                dst_row = (oy + y * scale + sy) * W * 3
                src_row = y * 240 * 3
                if scale == 1:
                    buf[dst_row + ox * 3:dst_row + (ox + 240) * 3] = rgb[src_row:src_row + 720]
                else:
                    for x in range(240):
                        px = rgb[src_row + x * 3:src_row + x * 3 + 3]
                        for sx in range(scale):
                            p = dst_row + (ox + x * scale + sx) * 3
                            buf[p:p + 3] = px
    write_png(out_path, W, H, bytes(buf))


EXPORTER_C = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jetkvm_screen_deck.h"
#include "jetkvm_screen_mac_faces.h"

static uint16_t s_fb[240 * 240];

static void save_ppm(const char *dir, const char *name) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    fprintf(fp, "P6\n240 240\n255\n");
    for (int i = 0; i < 240 * 240; ++i) {
        uint16_t px = s_fb[i];
        uint8_t rgb[3] = {
            (uint8_t)((((px >> 11) & 31) * 255) / 31),
            (uint8_t)((((px >> 5) & 63) * 255) / 63),
            (uint8_t)(((px & 31) * 255) / 31),
        };
        fwrite(rgb, 3, 1, fp);
    }
    fclose(fp);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    jetkvm_screen_mac_telemetry_t fam[6];
    memset(fam, 0, sizeof(fam));

    /* 0: Mac */
    fam[0].layout = JETKVM_MAC_FACE_PULSE;
    fam[0].port_status_set = true; fam[0].hdmi_state = 1; fam[0].usb_state = 1;
    fam[0].present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_MAC_CPU | JETKVM_TELEM_MAC_RAM | JETKVM_TELEM_MAC_NET | JETKVM_TELEM_MAC_MCP;
    fam[0].cpu = 42; fam[0].ram = 64; fam[0].down_tenths = 214; fam[0].up_tenths = 68; fam[0].agents = 2; fam[0].calls = 54; fam[0].hist_count = 30;
    for (int i = 0; i < 30; ++i) { fam[0].hist_cpu[i] = (uint8_t)(24 + (i * 3) % 44); fam[0].hist_down_tenths[i] = (uint16_t)(120 + i * 5); }

    /* 1: Unraid */
    fam[1].layout = JETKVM_UNRAID_FACE_ARRAY_BAY;
    fam[1].port_status_set = true; fam[1].hdmi_state = 1; fam[1].usb_state = 1;
    fam[1].present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_UNRAID_HOST | JETKVM_TELEM_UNRAID_ARRAY | JETKVM_TELEM_UNRAID_DOCKER | JETKVM_TELEM_UNRAID_NET;
    snprintf(fam[1].unraid.host, 16, "ALEXANDRIA");
    fam[1].unraid.cpu = 18; fam[1].unraid.ram = 56; fam[1].unraid.capacity = 81;
    fam[1].unraid.running = 46; fam[1].unraid.total_containers = 46; fam[1].unraid.down_mbps_tenths = 3120;

    /* 2: Home Net */
    fam[2].layout = JETKVM_NET_FACE_OVERVIEW;
    fam[2].port_status_set = true; fam[2].hdmi_state = 1; fam[2].usb_state = 1;
    fam[2].present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_NET_LINK | JETKVM_TELEM_NET_TRAFFIC | JETKVM_TELEM_NET_WIFI;
    fam[2].net.online = true; fam[2].net.wan_up = true; fam[2].net.health_pct = 99;
    fam[2].net.down_mbps_tenths = 4285; fam[2].net.up_mbps_tenths = 1124; fam[2].net.latency_tenths = 114;
    fam[2].net.clients_total = 42; fam[2].net.clients_2g = 14; fam[2].net.clients_5g = 21; fam[2].net.clients_6g = 7;
    fam[2].net.aps_online = 3; fam[2].net.aps_total = 3; snprintf(fam[2].net.gateway, 18, "UDM-Pro");
    fam[2].net.hist_count = 24;
    for (int i = 0; i < 24; ++i) { fam[2].net.hist_down_tenths[i] = (uint16_t)(2800 + i * 70); fam[2].net.hist_up_tenths[i] = (uint16_t)(700 + i * 20); }

    /* 3: Bambu */
    fam[3].layout = JETKVM_BAMBU_FACE_BUILD_PLATE;
    fam[3].port_status_set = true; fam[3].hdmi_state = 1; fam[3].usb_state = 1;
    fam[3].present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_BAMBU_STATE | JETKVM_TELEM_BAMBU_TEMPS | JETKVM_TELEM_BAMBU_SPOOLS;
    fam[3].bambu.pct = 68; fam[3].bambu.layer = 150; fam[3].bambu.total_layers = 220; fam[3].bambu.nozzle_c = 220; fam[3].bambu.bed_c = 60;
    snprintf(fam[3].bambu.job, 24, "Mini Stand"); snprintf(fam[3].bambu.eta, 18, "34m left");

    /* 4: Meticulous */
    fam[4].layout = JETKVM_METIC_FACE_MACHINE;
    fam[4].port_status_set = true; fam[4].hdmi_state = 1; fam[4].usb_state = 1;
    fam[4].present_mask = JETKVM_TELEM_PRESENCE_TRACKED | JETKVM_TELEM_METIC_STATE | JETKVM_TELEM_METIC_TEMPS | JETKVM_TELEM_METIC_SHOT | JETKVM_TELEM_METIC_PROFILE;
    fam[4].meticulous.state = JETKVM_METIC_STATE_BREWING;
    fam[4].meticulous.cover_id = 0; fam[4].meticulous.water_temp_tenths = 932; fam[4].meticulous.target_temp_tenths = 930;
    fam[4].meticulous.dose_tenths = 180; fam[4].meticulous.target_yield_tenths = 360; fam[4].meticulous.weight_tenths = 246;
    fam[4].meticulous.pressure_tenths = 86; fam[4].meticulous.flow_tenths = 21; fam[4].meticulous.elapsed_tenths = 192; fam[4].meticulous.ratio_tenths = 20;
    snprintf(fam[4].meticulous.profile, 24, "Lever Classic"); snprintf(fam[4].meticulous.stage, 18, "Decline");
    fam[4].meticulous.hist_count = 24;
    for (int i = 0; i < 24; ++i) {
        fam[4].meticulous.hist_pressure[i] = (uint8_t)(22 + (i < 10 ? i * 7 : (23 - i) * 5));
        fam[4].meticulous.hist_flow[i] = (uint8_t)(10 + (i % 6) * 4);
        fam[4].meticulous.hist_weight_tenths[i] = (uint16_t)(i * 16);
    }

    /* 5: Native JetKVM */
    fam[5].layout = JETKVM_MAC_FACE_NONE;
    fam[5].port_status_set = true; fam[5].hdmi_state = 1; fam[5].usb_state = 1; fam[5].sessions = 1;
    fam[5].native_dev.view_id = JETKVM_DECK_VIEW_OVERVIEW;
    fam[5].native_dev.eth_up = true; fam[5].native_dev.cloud_up = true;
    snprintf(fam[5].native_dev.ip, 20, "100.84.12.9"); snprintf(fam[5].native_dev.res, 16, "1080p60");

    const char *fnames[6] = {"mac", "unraid", "homenet", "bambu", "meticulous", "jetkvm"};
    const char *tnames[6] = {"swiftui", "material", "cyberpunk", "vice_coast", "blueprint", "pixel_grove"};
    for (int f = 0; f < 6; ++f) {
        for (int ti = 0; ti < 6; ++ti) {
            jetkvm_screen_mac_telemetry_t x = fam[f];
            x.theme_id = (uint8_t)(2 + ti);
            x.port_bar_mode = 2U;
            jetkvm_screen_mac_face_render(s_fb, &x);
            char nm[64];
            snprintf(nm, sizeof(nm), "theme_%s_%s", fnames[f], tnames[ti]);
            save_ppm(dir, nm);
        }
    }

    const char *mlays[6] = {"machine", "dial", "cover", "graph", "scale", "glance"};
    const uint8_t mstates[3] = {JETKVM_METIC_STATE_HEATING, JETKVM_METIC_STATE_READY, JETKVM_METIC_STATE_BREWING};
    const char *msnames[3] = {"heating", "ready", "brewing"};
    for (int li = 0; li < 6; ++li) {
        for (int si = 0; si < 3; ++si) {
            jetkvm_screen_mac_telemetry_t x = fam[4];
            x.layout = (uint8_t)(JETKVM_METIC_FACE_MACHINE + li);
            x.theme_id = JETKVM_DECK_THEME_METICULOUS;
            x.port_bar_mode = 2U;
            x.meticulous.state = mstates[si];
            x.meticulous.ready_confirmed = (mstates[si] == JETKVM_METIC_STATE_READY);
            if (mstates[si] == JETKVM_METIC_STATE_HEATING) {
                x.meticulous.water_temp_tenths = 784;
                x.meticulous.heat_eta_sec = 74;
                x.meticulous.weight_tenths = 0;
            } else if (mstates[si] == JETKVM_METIC_STATE_READY) {
                x.meticulous.water_temp_tenths = 930;
                x.meticulous.weight_tenths = 0;
            }
            x.meticulous.cover_id = (uint8_t)(si % 3);
            jetkvm_screen_mac_face_render(s_fb, &x);
            char nm[64];
            snprintf(nm, sizeof(nm), "metic_%s_%s", mlays[li], msnames[si]);
            save_ppm(dir, nm);
        }
    }

    const char *snames[4] = {"port_labels", "twin_ports", "smart_alert", "link_stats"};
    for (int ps = 0; ps < 4; ++ps) {
        jetkvm_screen_mac_telemetry_t x = fam[0];
        x.theme_id = JETKVM_DECK_THEME_SWIFTUI;
        x.port_bar_mode = 0U;
        x.port_bar_style = (uint8_t)ps;
        if (ps == 2) { x.hdmi_state = 0; }
        if (ps == 3) { x.sessions = 1; }
        jetkvm_screen_mac_face_render(s_fb, &x);
        char nm[64];
        snprintf(nm, sizeof(nm), "strip_%s", snames[ps]);
        save_ppm(dir, nm);
    }
    return 0;
}
'''


def main() -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    png_dir = OUT_DIR / "screens"
    png_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory() as tmp_s:
        tmp = Path(tmp_s)
        inc = tmp / "inc"
        inc.mkdir()
        comp = REPO_ROOT / "components" / "jetkvm_screen"
        shutil.copy2(comp / "tests" / "mac_faces_host_lvgl.h", inc / "lvgl.h")
        src_c = tmp / "export_qa.c"
        src_c.write_text(EXPORTER_C, encoding="utf-8")
        exe = tmp / "export_qa"
        subprocess.run([
            "cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter",
            "-DJETKVM_MAC_FACES_HOST_TEST", "-DJETKVM_DECK_NO_LVGL", "-DLV_LVGL_H_INCLUDE_SIMPLE=1",
            f"-I{inc}", f"-I{comp / 'include'}", f"-I{comp}", f"-I{comp / 'tests'}",
            str(src_c),
            str(comp / "jetkvm_screen_deck.c"),
            str(comp / "jetkvm_screen_orientation.c"),
            str(comp / "jetkvm_screen_mac_faces.c"),
            str(comp / "jetkvm_screen_homelab_faces.c"),
            str(comp / "jetkvm_screen_themes.c"),
            str(comp / "jetkvm_screen_meticulous.c"),
            str(comp / "assets" / "meticulous_covers.c"),
            str(comp / "ui" / "fonts" / "ui_font_font_book16.c"),
            str(comp / "ui" / "fonts" / "ui_font_font_book18.c"),
            str(comp / "ui" / "fonts" / "ui_font_font_book20.c"),
            str(comp / "ui" / "fonts" / "ui_font_font_book24.c"),
            str(comp / "ui" / "fonts" / "ui_font_font_bold30.c"),
            str(comp / "assets" / "font_bold20.c"),
            str(comp / "assets" / "font_display_bold34.c"),
            str(comp / "assets" / "font_display_bold46.c"),
            "-lm", "-o", str(exe),
        ], check=True)
        ppm_dir = tmp / "ppms"
        ppm_dir.mkdir()
        subprocess.run([str(exe), str(ppm_dir)], check=True)

        for p in sorted(ppm_dir.glob("*.ppm")):
            w, h, rgb = read_ppm(p)
            write_png(png_dir / f"{p.stem}.png", w, h, rgb)

        theme_tiles = [read_ppm(ppm_dir / f"theme_{f}_{t}.ppm")[2]
                       for f in ("mac", "unraid", "homenet", "bambu", "meticulous", "jetkvm")
                       for t in ("swiftui", "material", "cyberpunk", "vice_coast", "blueprint", "pixel_grove")]
        make_contact_sheet(theme_tiles, 6, OUT_DIR / "contact-sheet-themes-1x.png", scale=1)
        make_contact_sheet(theme_tiles, 6, OUT_DIR / "contact-sheet-themes-2x.png", scale=2)

        metic_tiles = [read_ppm(ppm_dir / f"metic_{l}_{s}.ppm")[2]
                       for s in ("heating", "ready", "brewing")
                       for l in ("machine", "dial", "cover", "graph", "scale", "glance")]
        make_contact_sheet(metic_tiles, 6, OUT_DIR / "contact-sheet-meticulous-1x.png", scale=1)
        make_contact_sheet(metic_tiles, 6, OUT_DIR / "contact-sheet-meticulous-2x.png", scale=2)

        strip_tiles = [read_ppm(ppm_dir / f"strip_{s}.ppm")[2]
                       for s in ("port_labels", "twin_ports", "smart_alert", "link_stats")]
        deck_ppms = Path("/tmp/jk-deck-screens")
        for dn in ("deck-01-quick-270", "deck-05-theme-picker-270", "deck-02-reorder-270", "deck-03-options-270"):
            p = deck_ppms / f"{dn}.ppm"
            if p.exists():
                w, h, rgb = read_ppm(p)
                write_png(png_dir / f"{dn}.png", w, h, rgb)
                strip_tiles.append(rgb)
        make_contact_sheet(strip_tiles, 4, OUT_DIR / "contact-sheet-strips-and-ux-2x.png", scale=2)

        if SIM_BIN.exists():
            demo_dir = tmp / "demo"
            demo_dir.mkdir()
            steps = [
                "tick 50",
                "tap_bottom",
                "scenario heating",
                "scenario ready",
                "scenario normal",
                "hold_bottom",
                "hold_bottom",
                "tap_bottom",
                "tap_bottom",
                "tap_bottom",
                "hold_bottom",
                "hold_bottom",
                "tap_bottom",
                "hold_bottom",
                "tap_bottom",
                "tap_top",
                "rotate 0",
                "rotate 90",
                "rotate 270",
            ]
            script = []
            for idx, cmd in enumerate(steps):
                script.append(cmd)
                script.append(f"frame {demo_dir / f'f{idx:03d}.ppm'}")
            script.append("quit")
            subprocess.run([str(SIM_BIN)], input="\n".join(script) + "\n", text=True, check=True, stdout=subprocess.DEVNULL)
            subprocess.run([
                FFMPEG, "-y", "-hide_banner", "-loglevel", "error",
                "-framerate", "1.2", "-i", str(demo_dir / "f%03d.ppm"),
                "-vf", "scale=480:480:flags=neighbor,format=yuv420p",
                "-c:v", "libx264", "-pix_fmt", "yuv420p",
                str(OUT_DIR / "two-button-demo.mp4"),
            ], check=True)

    html = """<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>JetKVM Mini Visual QA Gallery</title>
<style>body{font-family:system-ui,sans-serif;background:#0b1019;color:#e2e8f0;margin:24px;}
h1,h2{color:#38bdf8;} img{border:1px solid #334155;border-radius:8px;max-width:100%;image-rendering:pixelated;}
.grid{display:grid;gap:16px;}</style></head><body>
<h1>JetKVM Mini Dashboard Customization — Visual QA Gallery</h1>
<p>Rendered directly from production C RGB565 firmware renderers at native 240×240 resolution.</p>
<h2>1. Six Theme Lab Design Languages × Six Dashboard Families (2×)</h2>
<img src="contact-sheet-themes-2x.png" alt="Theme matrix 2x">
<h2>2. Meticulous Espresso — Six Layouts × Heating / Ready / Brewing (2×)</h2>
<img src="contact-sheet-meticulous-2x.png" alt="Meticulous matrix 2x">
<h2>3. Four Status Strip Styles & Physical Two-Button Overlays (2×)</h2>
<img src="contact-sheet-strips-and-ux-2x.png" alt="Status strips and overlays 2x">
<h2>4. Interactive Two-Button Demo Recording</h2>
<video controls width="480" height="480" src="two-button-demo.mp4"></video>
</body></html>"""
    (OUT_DIR / "gallery.html").write_text(html, encoding="utf-8")

    zip_path = OUT_DIR / "jetkvm-mini-visual-qa.zip"
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as zf:
        for f in sorted(OUT_DIR.rglob("*")):
            if f.is_file() and f != zip_path:
                zf.write(f, f.relative_to(OUT_DIR))

    print(f"Visual QA complete: {len(list(png_dir.glob('*.png')))} native PNGs + contact sheets + gallery + demo MP4")
    return 0


if __name__ == "__main__":
    sys.exit(main())
