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
    css = (UI / "style.css").read_text()
    if "./assets/summit.webp" in css:
        css = css.replace("./assets/summit.webp", asset("summit.webp"))
    if native:
        css = css + "\n" + (UI / "native.css").read_text()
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

    for folder in [".", "data", "variants"]:
        for p in sorted((UI / folder).glob("*.js")):
            rel = p.relative_to(UI)
            js = p.read_text()
            js = js.replace(
                "d.screen === 'windows' ? './assets/pc.svg' : './assets/' + d.screen + '.svg'",
                "(" + json.dumps(screens) + ")[d.screen]",
            )
            if p.name == "hardware.js":
                for model in ["mini", "nas", "tower", "rack"]:
                    js = js.replace(f"./assets/{model}.svg", asset(f"{model}.svg"))
            js = re.sub(
                r"""from (['"])(\.\.?/[^'"]+)\1""",
                lambda m, parent=rel.parent: "from 'cc/" + posixpath.normpath(str(parent / m[2])) + "'",
                js,
            )
            imports["cc/" + str(rel)] = b64(js.encode())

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
