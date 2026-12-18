#!/usr/bin/env python3
import base64
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

SRC_ROOT = Path("/Users/corbet/.codex/visualizations/2026/12/17/01a2844f-5b50-76c0-9df1-59d766ad4812/.proto/jetkvm-themes-2026-12-18")
REPO_ROOT = Path(__file__).resolve().parent.parent
FFMPEG = "/opt/homebrew/bin/ffmpeg"
DIM = 96


def rgb888_to_rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def median_cut_quantize(rgb_bytes: bytes, n_colors: int = 256):
    pixels = [
        (rgb_bytes[i], rgb_bytes[i + 1], rgb_bytes[i + 2])
        for i in range(0, len(rgb_bytes), 3)
    ]
    buckets = [list(pixels)]
    while len(buckets) < n_colors:
        best_idx = -1
        best_range = -1
        best_chan = 0
        for idx, bkt in enumerate(buckets):
            if len(bkt) < 2:
                continue
            rmin = min(p[0] for p in bkt)
            rmax = max(p[0] for p in bkt)
            gmin = min(p[1] for p in bkt)
            gmax = max(p[1] for p in bkt)
            bmin = min(p[2] for p in bkt)
            bmax = max(p[2] for p in bkt)
            ranges = (rmax - rmin, gmax - gmin, bmax - bmin)
            chan = ranges.index(max(ranges))
            if ranges[chan] > best_range:
                best_range = ranges[chan]
                best_idx = idx
                best_chan = chan
        if best_idx < 0 or best_range == 0:
            break
        bkt = buckets.pop(best_idx)
        bkt.sort(key=lambda p: p[best_chan])
        mid = len(bkt) // 2
        buckets.append(bkt[:mid])
        buckets.append(bkt[mid:])

    palette_rgb = []
    for bkt in buckets:
        n = len(bkt)
        palette_rgb.append((
            sum(p[0] for p in bkt) // n,
            sum(p[1] for p in bkt) // n,
            sum(p[2] for p in bkt) // n,
        ))
    while len(palette_rgb) < n_colors:
        palette_rgb.append((0, 0, 0))

    palette_565 = [rgb888_to_rgb565(r, g, b) for (r, g, b) in palette_rgb]

    cache = {}
    indices = bytearray(len(pixels))
    for i, (r, g, b) in enumerate(pixels):
        key = (r >> 3, g >> 2, b >> 3)
        idx = cache.get(key)
        if idx is None:
            best_d = 1 << 30
            best_k = 0
            for k, (pr, pg, pb) in enumerate(palette_rgb):
                dr = r - pr
                dg = g - pg
                db = b - pb
                d = dr * dr * 2 + dg * dg * 4 + db * db
                if d < best_d:
                    best_d = d
                    best_k = k
            idx = best_k
            cache[key] = idx
        indices[i] = idx

    return palette_565, bytes(indices)


def decode_webp_to_rgb96(webp_bytes: bytes) -> bytes:
    proc = subprocess.run(
        [
            FFMPEG, "-hide_banner", "-loglevel", "error",
            "-i", "pipe:0",
            "-vf", f"scale={DIM}:{DIM}:flags=lanczos",
            "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1",
        ],
        input=webp_bytes,
        capture_output=True,
        check=True,
    )
    expected = DIM * DIM * 3
    if len(proc.stdout) != expected:
        raise RuntimeError(f"Expected {expected} bytes, got {len(proc.stdout)}")
    return proc.stdout


def main() -> int:
    covers_js = (SRC_ROOT / "themes" / "covers.js").read_text(encoding="utf-8")
    m = re.search(r"export const covers\s*=\s*(\{.*\})\s*;?\s*$", covers_js, re.S)
    if not m:
        raise RuntimeError("Could not parse covers.js")
    covers = json.loads(m.group(1))

    lora_dst = REPO_ROOT / "docs" / "lora-battle"
    lora_dst.mkdir(parents=True, exist_ok=True)
    for fname in ("plan.json", "style.md"):
        src_f = SRC_ROOT / "docs" / "lora-battle" / fname
        if src_f.exists():
            shutil.copy2(src_f, lora_dst / fname)

    cc_covers = REPO_ROOT / "apps" / "jetkvm-command-center" / "ui" / "assets" / "covers"
    cc_covers.mkdir(parents=True, exist_ok=True)

    names = ("lever", "bloom", "crema")
    encoded = []
    for name in names:
        uri = covers[name]
        b64 = uri.split(",", 1)[1]
        webp_bytes = base64.b64decode(b64)
        (cc_covers / f"{name}.webp").write_bytes(webp_bytes)
        rgb = decode_webp_to_rgb96(webp_bytes)
        pal, idx = median_cut_quantize(rgb, 256)
        encoded.append((name, pal, idx))

    assets_dir = REPO_ROOT / "components" / "jetkvm_screen" / "assets"
    assets_dir.mkdir(parents=True, exist_ok=True)

    hdr = """#pragma once

#include <stdint.h>

#define JETKVM_METIC_COVER_DIM 96U
#define JETKVM_METIC_COVER_COUNT 3U

typedef struct {
    const char *slug;
    const uint16_t *palette_rgb565;
    const uint8_t *indices;
} jetkvm_metic_cover_asset_t;

const jetkvm_metic_cover_asset_t *jetkvm_metic_cover_get(uint8_t cover_id);
"""
    (assets_dir / "meticulous_covers.h").write_text(hdr, encoding="utf-8")

    lines = [
        '#include "assets/meticulous_covers.h"',
        "",
    ]
    for name, pal, idx in encoded:
        lines.append(f"static const uint16_t s_cover_{name}_pal[256] = {{")
        for i in range(0, 256, 8):
            chunk = ", ".join(f"0x{c:04X}U" for c in pal[i:i + 8])
            lines.append(f"    {chunk},")
        lines.append("};")
        lines.append(f"static const uint8_t s_cover_{name}_idx[{DIM * DIM}] = {{")
        for i in range(0, len(idx), 16):
            chunk = ", ".join(f"0x{b:02X}U" for b in idx[i:i + 16])
            lines.append(f"    {chunk},")
        lines.append("};")
        lines.append("")

    lines.append("static const jetkvm_metic_cover_asset_t s_covers[JETKVM_METIC_COVER_COUNT] = {")
    for name, _, _ in encoded:
        lines.append(f'    {{"{name}", s_cover_{name}_pal, s_cover_{name}_idx}},')
    lines.append("};")
    lines.append("")
    lines.append("const jetkvm_metic_cover_asset_t *jetkvm_metic_cover_get(uint8_t cover_id)")
    lines.append("{")
    lines.append("    return &s_covers[cover_id < JETKVM_METIC_COVER_COUNT ? cover_id : 0U];")
    lines.append("}")
    lines.append("")

    (assets_dir / "meticulous_covers.c").write_text("\n".join(lines), encoding="utf-8")
    total_rodata = len(encoded) * (256 * 2 + DIM * DIM)
    print(f"Generated 3 Meticulous 96x96 indexed RGB565 covers: {total_rodata} bytes ({total_rodata / 1024:.1f} KiB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
