import base64
import json
import os
import sys
import time
from pathlib import Path
from playwright.sync_api import sync_playwright

CHROME_PATH = os.environ.get("PLAYWRIGHT_CHROME_PATH", "")
BASE_URL = os.environ.get("JETKVM_TEST_URL", "http://127.0.0.1:8920/")
OUT_DIR = Path(os.environ.get("JETKVM_AFTER_DIR", "/Users/corbet/.gemini/antigravity/brain/e1082c85-e3c0-4040-b7e7-d0d1b5c42ec6/scratch/after"))

SVG_1280 = (
    "data:image/svg+xml;base64,"
    + base64.b64encode(
        b'<svg xmlns="http://www.w3.org/2000/svg" width="1280" height="720" viewBox="0 0 1280 720">'
        b'<rect width="1280" height="720" fill="#182032"/>'
        b'<rect x="40" y="40" width="1200" height="640" rx="16" fill="#232d42" stroke="#4f6d9a" stroke-width="4"/>'
        b'<text x="640" y="360" fill="#eef4ff" font-size="42" font-family="sans-serif" text-anchor="middle">Simulated 1280x720 Host</text>'
        b"</svg>"
    ).decode("ascii")
)


def make_sim_device(dev_id, name, **overrides):
    now_ms = int(time.time() * 1000)
    base = {
        "id": dev_id,
        "name": name,
        "screen": "mac",
        "age": 0,
        "capturedAtMs": now_ms,
        "liveImage": SVG_1280,
        "model": "JetKVM Mini",
        "ip": "100.64.0.10",
        "lanIP": "192.168.1.10",
        "macAddress": "80:F1:B2:00:00:01",
        "host": f"{dev_id}.dog-basilisk.ts.net",
        "baseURL": f"http://{dev_id}.dog-basilisk.ts.net",
        "ssh": f"{dev_id}.dog-basilisk.ts.net",
        "tailscaleOnline": True,
        "latency": 12,
        "relay": False,
        "layout": "US",
        "quality": "Auto",
        "resolutionLabel": "1280 × 720",
        "fps": 30,
        "streamingViewers": 0,
        "viewerConnected": False,
        "usbState": "configured",
        "firmware": "0.5.5",
        "tokenConfigured": True,
        "tokenSource": "Simulated",
        "tokenRole": "Admin",
        "authError": None,
        "fault": None,
        "lcdPage": 0,
        "media": [],
        "ladder": [{"id": "ts", "tier": "Tailscale Direct UDP", "endpoint": "100.64.0.10:41641", "state": "Selected", "detail": "Direct"}],
        "isLive": True,
        "webUIControlActive": False,
        "liveAgents": [],
    }
    base.update(overrides)
    return base


def install_recorder(page, delay_ms=0):
    page.evaluate(
        """(delayMs) => {
          window.__recorded = [];
          window.__setSimulatedTransport((msg) => {
            return new Promise(resolve => {
              const entry = { deviceId: msg.id, op: msg.op, payload: msg, at: performance.now() };
              window.__recorded.push(entry);
              const finish = () => resolve({ ok: true, message: '' });
              if (delayMs > 0) setTimeout(finish, delayMs);
              else finish();
            });
          });
        }""",
        delay_ms,
    )


def get_recorded(page):
    return page.evaluate("() => window.__recorded || []")


def clear_recorded(page):
    page.evaluate("() => { window.__recorded = []; }")


def push_fleet(page, devices):
    page.evaluate(
        "(devices) => window.__receiveLiveFleet({ tailnet: 'dog-basilisk.ts.net', devices })",
        devices,
    )


def open_sim_console(page, dev_id="sim-a", devices=None, detached=False, theme="dark"):
    q = f"?data=live&node=console&id={dev_id}&theme={theme}&layout={'detached&detached=1' if detached else 'compact'}"
    page.goto(BASE_URL + q, wait_until="networkidle")
    page.wait_for_function("() => typeof window.__receiveLiveFleet === 'function'")
    push_fleet(page, devices or [make_sim_device("sim-a", "Host Alpha"), make_sim_device("sim-b", "Host Beta")])
    page.wait_for_selector(".op-stage-shell")


def arm_control(page):
    btn = page.locator(".op-control-btn")
    btn.click()
    page.wait_for_function("() => document.querySelector('.op-stage-shell')?.dataset.capturing === 'true'")


def run_all():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    with sync_playwright() as p:
        launch_args = {"headless": True}
        if CHROME_PATH and Path(CHROME_PATH).exists():
            launch_args["executable_path"] = CHROME_PATH
        browser = p.chromium.launch(**launch_args)
        ctx = browser.new_context(viewport={"width": 620, "height": 478})
        ctx.route("**/api/**", lambda route: route.abort())
        page = ctx.new_page()

        open_sim_console(page, "sim-b")
        install_recorder(page, delay_ms=160)
        arm_control(page)
        page.keyboard.press("x")
        page.keyboard.press("y")
        page.keyboard.press("z")
        page.keyboard.press("Enter")
        time.sleep(0.05)
        push_fleet(page, [make_sim_device("sim-a", "Host Alpha")])
        page.wait_for_selector(".unavailable-console")
        time.sleep(0.4)
        page.keyboard.press("a")
        page.keyboard.press("Enter")
        time.sleep(0.1)
        rec = get_recorded(page)
        assert all(ev["deviceId"] == "sim-b" for ev in rec), f"Input leaked to wrong host: {rec}"
        assert not any(ev["op"] == "shortcut" and ev["payload"].get("keys") == "enter" for ev in rec), f"Queued Enter leaked after disappearance: {rec}"
        assert "Host Beta is no longer available" in page.locator(".unavailable-console").inner_text()
        print("PASS 1 · Host disappearance cancels queue and never falls back to another host")

        open_sim_console(page, "sim-a")
        install_recorder(page, delay_ms=250)
        arm_control(page)
        for ch in ["x", "y", "z", "Enter"]:
            page.keyboard.press(ch)
        page.wait_for_function("() => window.__recorded.length === 4", timeout=5000)
        rec = get_recorded(page)
        seq = [(e["op"], e["payload"].get("text") or e["payload"].get("keys")) for e in rec]
        assert seq == [("typeHid", "x"), ("typeHid", "y"), ("typeHid", "z"), ("shortcut", "enter")], f"Out of order: {seq}"
        status_txt = page.locator(".op-status-bar").inner_text()
        assert '"x"' not in status_txt and '"y"' not in status_txt and '"z"' not in status_txt, f"Typed char exposed: {status_txt}"
        print("PASS 2 · xyz + Return serialized strictly under 250ms acks with zero char exposure")

        clear_recorded(page)
        install_recorder(page, delay_ms=60)
        for key in ["a", "b", "ArrowLeft", "Backspace", "c", "Enter"]:
            page.keyboard.press(key)
        page.wait_for_function("() => window.__recorded.length === 6", timeout=4000)
        rec = get_recorded(page)
        seq = [(e["op"], e["payload"].get("text") or e["payload"].get("keys")) for e in rec]
        assert seq == [
            ("typeHid", "a"),
            ("typeHid", "b"),
            ("shortcut", "left"),
            ("shortcut", "backspace"),
            ("typeHid", "c"),
            ("shortcut", "enter"),
        ], f"Mixed sequence mismatch: {seq}"
        print("PASS 3 · Mixed text, arrows, Backspace, Return exact order")

        open_sim_console(page, "sim-b", detached=True)
        for key in ["ArrowLeft", "ArrowRight", "Escape", "m", "w"]:
            page.keyboard.press(key)
        assert page.locator(".op-stage-shell").get_attribute("data-device-id") == "sim-b"
        assert page.locator(".op-host-name").inner_text() == "Host Beta"
        assert page.locator(".back").count() == 0
        print("PASS 4 · Detached console stays strictly pinned to sim-b")

        open_sim_console(page, "sim-a")
        install_recorder(page, delay_ms=0)
        arm_control(page)
        page.keyboard.press("Escape")
        time.sleep(0.05)
        rec = get_recorded(page)
        assert len(rec) == 1 and rec[0]["payload"].get("keys") == "esc", f"Remote Escape not sent: {rec}"
        assert page.locator(".op-stage-shell").get_attribute("data-capturing") == "true"
        clear_recorded(page)
        page.keyboard.press("Control+Alt+Escape")
        assert page.locator(".op-stage-shell").get_attribute("data-capturing") == "false"
        assert len(get_recorded(page)) == 0
        arm_control(page)
        page.evaluate("() => window.dispatchEvent(new Event('blur'))")
        assert page.locator(".op-stage-shell").get_attribute("data-capturing") == "false"
        page.locator(".console-shortcuts-btn").click()
        page.wait_for_selector("dialog.keys")
        page.keyboard.press("Escape")
        page.wait_for_function("() => !document.querySelector('dialog')")
        active_tag = page.evaluate("() => document.activeElement?.tagName")
        assert active_tag == "BUTTON", f"Dialog close dropped focus to {active_tag}"
        print("PASS 5 · Remote Escape preserved, local release chord & blur release work, dialog restores focus")

        open_sim_console(page, "sim-a")
        install_recorder(page, delay_ms=0)
        arm_control(page)
        box = page.locator(".op-stage-shell").bounding_box()
        cx, cy = box["x"] + box["width"] / 2, box["y"] + box["height"] / 2

        clear_recorded(page)
        page.mouse.click(cx, cy)
        time.sleep(0.28)
        rec = get_recorded(page)
        assert len(rec) == 1 and rec[0]["op"] == "click" and rec[0]["payload"]["double"] is False and rec[0]["payload"]["right"] is False, rec

        clear_recorded(page)
        page.mouse.dblclick(cx, cy)
        time.sleep(0.28)
        rec = get_recorded(page)
        assert len(rec) == 1 and rec[0]["op"] == "click" and rec[0]["payload"]["double"] is True, rec

        clear_recorded(page)
        page.mouse.click(cx, cy, button="right")
        time.sleep(0.05)
        rec = get_recorded(page)
        assert len(rec) == 1 and rec[0]["op"] == "click" and rec[0]["payload"]["right"] is True, rec

        clear_recorded(page)
        page.mouse.move(box["x"] + 60, box["y"] + 60)
        page.mouse.down()
        page.mouse.move(box["x"] + box["width"] + 40, box["y"] + 160, steps=5)
        page.mouse.up()
        time.sleep(0.25)
        rec = get_recorded(page)
        assert len(rec) == 1 and rec[0]["op"] == "drag", rec
        d_pay = rec[0]["payload"]
        assert 0 <= d_pay["from_x"] < 1280 and 0 <= d_pay["to_x"] <= 1279, d_pay

        clear_recorded(page)
        page.mouse.move(cx, cy)
        page.mouse.wheel(0, 120)
        time.sleep(0.05)
        rec = get_recorded(page)
        assert len(rec) == 1 and rec[0]["op"] == "scroll" and rec[0]["payload"]["direction"] in ("up", "down") and 1 <= rec[0]["payload"]["amount"] <= 30, rec
        print("PASS 6 · Single-click, double-click, right-click, edge-clamped drag, and scroll wire payloads verified")

        img_box = page.locator(".op-stage-shell img.host-shot").bounding_box()
        clear_recorded(page)
        page.mouse.click(img_box["x"] + 2, img_box["y"] + 2)
        time.sleep(0.28)
        page.mouse.click(img_box["x"] + img_box["width"] - 2, img_box["y"] + img_box["height"] - 2)
        time.sleep(0.28)
        rec = get_recorded(page)
        assert len(rec) == 2, f"Expected 2 corner clicks, got {rec}"
        assert 0 <= rec[0]["payload"]["x"] <= 10 and 0 <= rec[0]["payload"]["y"] <= 10, rec[0]
        assert 1265 <= rec[1]["payload"]["x"] <= 1279 and 705 <= rec[1]["payload"]["y"] <= 719, rec[1]

        page.locator(".op-zoom-btn").click()
        page.wait_for_selector(".op-zoom-canvas.is-zoomed")
        zoom_dims = page.evaluate("() => { const c = document.querySelector('.op-zoom-canvas').getBoundingClientRect(); const v = document.querySelector('.op-zoom-viewport').getBoundingClientRect(); return [c.width / v.width, c.height / v.height]; }")
        assert 1.95 <= zoom_dims[0] <= 2.05 and 1.95 <= zoom_dims[1] <= 2.05, zoom_dims
        arm_control(page)
        clear_recorded(page)
        page.evaluate("() => { const v = document.querySelector('.op-zoom-viewport'); v.scrollLeft = v.scrollWidth - v.clientWidth; v.scrollTop = v.scrollHeight - v.clientHeight; }")
        page.mouse.click(box["x"] + box["width"] - 10, box["y"] + box["height"] - 10)
        time.sleep(0.26)
        rec = get_recorded(page)
        assert len(rec) == 1 and rec[0]["payload"]["x"] > 1200 and rec[0]["payload"]["y"] > 660, rec
        page.locator(".op-zoom-btn").click()
        print("PASS 7 · Corner clamping and 2x host-only zoom coordinate mapping verified")

        open_sim_console(page, "sim-a")
        install_recorder(page, delay_ms=0)
        arm_control(page)
        page.locator(".op-more-btn").click()
        page.locator(".op-more-menu button", has_text="Turn on privacy blur").click()
        page.mouse.move(cx, cy)
        blur_filter = page.evaluate("() => getComputedStyle(document.querySelector('.op-stage-shell img.host-shot')).filter")
        assert "blur(12px)" in blur_filter, f"Privacy blur defeated: {blur_filter}"
        assert page.locator(".op-stage-shell").get_attribute("data-capturing") == "false"
        clear_recorded(page)
        page.mouse.click(cx, cy)
        page.keyboard.press("a")
        time.sleep(0.25)
        assert len(get_recorded(page)) == 0
        page.locator(".op-recover-btn", has_text="Turn off blur").click()

        page.locator(".op-more-btn").click()
        page.locator(".op-more-menu button", has_text="Pause snapshot polling").click()
        clear_recorded(page)
        page.mouse.click(cx, cy)
        time.sleep(0.25)
        assert len(get_recorded(page)) == 0
        page.locator(".op-recover-btn", has_text="Resume").click()

        push_fleet(page, [make_sim_device("sim-a", "Host Alpha", capturedAtMs=int(time.time() * 1000) - 45000, age=45)])
        clear_recorded(page)
        page.mouse.click(cx, cy)
        time.sleep(0.25)
        assert len(get_recorded(page)) == 0
        assert page.locator(".op-recover-btn", has_text="Refresh").is_visible()

        push_fleet(page, [make_sim_device("sim-a", "Host Alpha", fault="No HDMI", liveImage=None, age=None)])
        clear_recorded(page)
        page.mouse.click(cx, cy)
        time.sleep(0.25)
        assert len(get_recorded(page)) == 0
        assert page.locator(".op-recover-btn", has_text="Wake USB").is_visible()

        push_fleet(page, [make_sim_device("sim-a", "Host Alpha", webUIControlActive=False)])
        arm_control(page)
        push_fleet(page, [make_sim_device("sim-a", "Host Alpha", webUIControlActive=True)])
        assert page.locator(".op-stage-shell").get_attribute("data-capturing") == "false"
        clear_recorded(page)
        page.keyboard.press("a")
        time.sleep(0.05)
        assert len(get_recorded(page)) == 0
        print("PASS 8 · Privacy blur, paused, stale, No HDMI, and Web UI takeover all block direct input safely")

        push_fleet(page, [make_sim_device("sim-a", "Host Alpha")])
        box_before = page.locator(".op-stage-shell").bounding_box()
        push_fleet(
            page,
            [
                make_sim_device(
                    "sim-a",
                    "Production-Rack-Primary-Database-Host-01-Very-Long-Name",
                    streamingViewers=3,
                    viewerConnected=True,
                    liveAgents=[{"agent": "Codex", "model": "o3", "action": "screenshot"}],
                    resolutionLabel="3840 × 2160",
                )
            ],
        )
        box_after = page.locator(".op-stage-shell").bounding_box()
        assert abs(box_before["y"] - box_after["y"]) <= 0.5, (box_before, box_after)
        assert abs(box_before["height"] - box_after["height"]) <= 0.5, (box_before, box_after)
        assert abs(box_before["width"] - box_after["width"]) <= 0.5, (box_before, box_after)
        assert page.locator(".op-stage-shell .viewer-overlay, .op-stage-shell .stamp").count() == 0
        assert page.locator(".op-viewers .eye-img").count() >= 1
        print("PASS 9 · Zero layout shift under concurrent viewers, long names, and changing telemetry")

        metrics = {}
        for theme in ("dark", "light"):
            page.goto(BASE_URL + f"?v=a&data=ideal&node=console&id=mini&theme={theme}&layout=compact", wait_until="networkidle")
            page.wait_for_selector(".op-stage-shell")
            page.screenshot(path=str(OUT_DIR / f"after-console-{theme}.png"))
            if theme == "dark":
                metrics = page.evaluate(
                    """() => {
                      const pop = document.querySelector('.popover').getBoundingClientRect();
                      const stage = document.querySelector('.op-stage-shell').getBoundingClientRect();
                      const visibleBtns = [...document.querySelectorAll('.popover button')].filter(b => {
                        const r = b.getBoundingClientRect();
                        return r.width > 0 && r.height > 0 && getComputedStyle(b).visibility !== 'hidden';
                      });
                      const overlays = document.querySelectorAll('.op-stage-shell .viewer-overlay, .op-stage-shell .stamp, .op-stage-shell .mcp-ring').length;
                      return {
                        popover: { w: Math.round(pop.width), h: Math.round(pop.height), area: Math.round(pop.width * pop.height) },
                        host: { w: Math.round(stage.width), h: Math.round(stage.height), area: Math.round(stage.width * stage.height) },
                        hostAreaPct: Number(((stage.width * stage.height) / (pop.width * pop.height) * 100).toFixed(1)),
                        visibleControls: visibleBtns.length,
                        controlLabels: visibleBtns.map(b => (b.innerText || b.getAttribute('aria-label') || '').trim()),
                        pixelOverlays: overlays
                      };
                    }"""
                )
        (OUT_DIR / "metrics.json").write_text(json.dumps(metrics, indent=2))
        print("AFTER METRICS:", json.dumps(metrics))
        assert metrics["host"]["w"] >= 580 and metrics["host"]["h"] >= 325, metrics
        assert metrics["pixelOverlays"] == 0, metrics
        assert metrics["visibleControls"] <= 12, metrics

        dpage = browser.new_page(viewport={"width": 960, "height": 640})
        dpage.goto(BASE_URL + "?detached=1&node=console&data=ideal&id=mini&theme=dark&layout=detached", wait_until="networkidle")
        dpage.wait_for_selector(".detached-console .op-stage-shell")
        dpage.screenshot(path=str(OUT_DIR / "after-detached-dark.png"))
        dpage.close()

        browser.close()
        print("ALL 9 INTERACTION AUDIT REGRESSION SCENARIOS PASSED")


if __name__ == "__main__":
    run_all()
