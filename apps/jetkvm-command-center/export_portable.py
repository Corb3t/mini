#!/usr/bin/env python3
from pathlib import Path
import base64
import json
import posixpath
import re
import sys

HERE = Path(__file__).resolve().parent
UI = HERE / "ui"


def b64(data: bytes, mime: str = "text/javascript") -> str:
    return f"data:{mime};base64," + base64.b64encode(data).decode()


def asset(name: str) -> str:
    path = UI / "assets" / name
    mime = "image/svg+xml" if name.endswith(".svg") else "image/webp"
    return b64(path.read_bytes(), mime)


def build(native: bool, out_path: Path) -> None:
    doc = (UI / "index.html").read_text()
    doc = doc.replace("./assets/app-icon.svg", asset("app-icon.svg"))
    doc = doc.replace('<link rel="manifest" href="./manifest.webmanifest">\n', "")
    doc = re.sub(r'<link rel="modulepreload" href="[^"]+">\n?', "", doc)
    doc = doc.replace(
        "script-src 'self' 'unsafe-inline' data:; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; manifest-src 'self'",
        "script-src 'unsafe-inline' data:; style-src 'unsafe-inline'; img-src data:; connect-src 'none'",
    )
    if "connect-src 'none'" not in doc:
        raise RuntimeError("Expected CSP connect-src 'none' after rewrite in index.html")
    raw_css = (UI / "style.css").read_text()
    if native:
        if "url(./assets/summit.webp)" not in raw_css:
            raise RuntimeError("Expected url(./assets/summit.webp) in style.css")
        css = raw_css.replace("url(./assets/summit.webp)", "none") + "\n" + (UI / "native.css").read_text()
    else:
        css = raw_css.replace("./assets/summit.webp", asset("summit.webp"))
    doc = doc.replace('<link rel="stylesheet" href="./style.css">', "<style>" + css + "</style>")

    pattern = r'<script type="importmap">(.*?)</script>'
    raw_map = json.loads(re.search(pattern, doc, re.S)[1])["imports"]
    imports = {
        k: b64((UI / v.lstrip("./")).read_bytes())
        for k, v in raw_map.items()
    }

    screens = {
        k: asset(("pc" if k == "windows" else k) + ".svg")
        for k in ["windows", "mac", "linux", "server", "unraid"]
    }
    screen_needle = "d.screen === 'windows' ? './assets/pc.svg' : './assets/' + d.screen + '.svg'"
    replaced_screens = 0
    replaced_hw = 0
    replaced_eyes = 0

    for folder in [".", "data", "variants"]:
        for p in sorted((UI / folder).glob("*.js")):
            rel = p.relative_to(UI)
            js = p.read_text()
            if screen_needle in js:
                replaced_screens += js.count(screen_needle)
                js = js.replace(screen_needle, "(" + json.dumps(screens) + ")[d.screen]")
            if p.name == "hardware.js":
                for model in ["mini", "nas", "tower", "rack"]:
                    token = f"./assets/{model}.svg"
                    if token not in js:
                        raise RuntimeError(f"Expected {token} in hardware.js")
                    replaced_hw += 1
                    js = js.replace(token, asset(f"{model}.svg"))
            if p.name == "eyes.js":
                for eye_kind in ["person", "claude", "codex", "gemini", "mcp"]:
                    token = f"./assets/eye-{eye_kind}.webp"
                    if token not in js:
                        raise RuntimeError(f"Expected {token} in eyes.js")
                    replaced_eyes += 1
                    js = js.replace(token, asset(f"eye-{eye_kind}.webp"))
            js = re.sub(
                r"""from (['"])(\.\.?/[^'"]+)\1""",
                lambda m, parent=rel.parent: "from 'cc/" + posixpath.normpath(str(parent / m[2])) + "'",
                js,
            )
            imports["cc/" + str(rel)] = b64(js.encode())

    if replaced_screens != 1 or replaced_hw != 4 or replaced_eyes != 5:
        raise RuntimeError(
            f"Bundler asset replacement mismatch: screens={replaced_screens}, hw={replaced_hw}, eyes={replaced_eyes}"
        )

    doc = re.sub(
        pattern,
        lambda _: '<script type="importmap">' + json.dumps({"imports": imports}) + "</script>",
        doc,
        flags=re.S,
    )
    doc = doc.replace('<script type="module" src="./app.js"></script>', '<script type="module">import "cc/app.js"</script>')
    notices = "\n\n".join(p.read_text() for p in sorted((UI / "vendor/preact").glob("LICENSE*.txt")))
    doc = doc.replace("</body>", "<!--\n" + notices.replace("--", "- -") + "\n--></body>")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(doc)
    print(f"wrote {out_path} ({out_path.stat().st_size} bytes)")


if __name__ == "__main__":
    is_native = "--native" in sys.argv
    out_arg = None
    if "--out" in sys.argv:
        idx = sys.argv.index("--out")
        if idx + 1 < len(sys.argv):
            out_arg = Path(sys.argv[idx + 1])
    if out_arg is None:
        out_arg = (
            HERE / ".build/JetKVMCommandCenter.app/Contents/Resources/CommandCenter.htm"
            if is_native
            else HERE / ".build/JetKVM Command Center.html"
        )
    build(native=is_native, out_path=out_arg)
