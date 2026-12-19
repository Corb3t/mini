from datetime import datetime, timedelta, timezone
from pathlib import Path

from playwright.sync_api import expect, sync_playwright

from test_interaction_audit import (
    CHROME_PATH,
    arm_control,
    clear_recorded,
    get_recorded,
    install_recorder,
    open_sim_console,
)


def hold_first_input(page):
    page.evaluate(
        """() => {
          window.__recorded = []
          window.__setSimulatedTransport(msg => {
            window.__recorded.push({deviceId: msg.id, op: msg.op, payload: msg})
            if (window.__recorded.length === 1) {
              return new Promise(resolve => { window.__ackFirst = resolve })
            }
            return {ok: true}
          })
        }"""
    )


def test_quick_control():
    with sync_playwright() as p:
        options = {"headless": True}
        if CHROME_PATH and Path(CHROME_PATH).exists():
            options["executable_path"] = CHROME_PATH
        browser = p.chromium.launch(**options)
        ctx = browser.new_context(viewport={"width": 960, "height": 640}, service_workers="block")
        ctx.route("**/api/**", lambda route: route.abort())
        page = ctx.new_page()
        page.set_default_timeout(5000)
        page.clock.install()
        open_sim_console(page, detached=True)
        install_recorder(page)
        arm_control(page)
        stage = page.locator(".op-stage-shell")
        box = stage.bounding_box()
        x, y = box["x"] + box["width"] / 2, box["y"] + box["height"] / 2

        page.clock.pause_at(datetime.now(timezone.utc) + timedelta(seconds=1))
        page.mouse.click(x, y)
        page.keyboard.press("a")
        page.clock.run_for(300)
        events = get_recorded(page)
        assert [e["op"] for e in events] == ["click", "typeHid"], events
        assert events[1]["payload"]["text"] == "a"

        clear_recorded(page)
        page.mouse.click(x - 80, y)
        page.mouse.click(x + 80, y)
        page.clock.run_for(300)
        events = get_recorded(page)
        assert [e["op"] for e in events] == ["click", "click"], events
        assert all(not e["payload"]["double"] for e in events)
        assert events[0]["payload"]["x"] < events[1]["payload"]["x"]
        page.clock.resume()

        clear_recorded(page)
        page.keyboard.press("Shift+Space")
        events = get_recorded(page)
        assert [(e["op"], e["payload"].get("keys")) for e in events] == [("shortcut", "shift+space")], events

        clear_recorded(page)
        page.keyboard.press("Control+Shift+Equal")
        assert get_recorded(page)[0]["payload"]["keys"] == "ctrl+shift+Equal"

        hold_first_input(page)
        page.keyboard.press("x")
        page.keyboard.press("y")
        page.keyboard.press("Control+Alt+Escape")
        expect(stage).to_have_attribute("data-capturing", "false")
        arm_control(page)
        page.keyboard.press("z")
        assert len(get_recorded(page)) == 1
        page.evaluate("() => window.__ackFirst({ok: true})")
        page.wait_for_function("() => window.__recorded.length >= 2")
        events = get_recorded(page)
        assert [(e["deviceId"], e["payload"].get("text")) for e in events] == [
            ("sim-a", "x"), ("sim-a", "z")
        ], events

        hold_first_input(page)
        page.keyboard.press("b")
        page.keyboard.press("Enter")
        page.evaluate("() => window.__ackFirst({ok: false, message: 'Test failure'})")
        expect(stage).to_have_attribute("data-capturing", "false")
        expect(page.locator(".op-status-bar")).to_contain_text("Test failure")
        page.keyboard.press("c")
        assert [e["op"] for e in get_recorded(page)] == ["typeHid"]
        browser.close()


if __name__ == "__main__":
    test_quick_control()
    print("PASS Quick control click ordering, distinct taps, Shift+Space, rearm, and failed delivery")
