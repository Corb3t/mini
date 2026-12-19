from pathlib import Path

from playwright.sync_api import expect, sync_playwright

from test_interaction_audit import (
    CHROME_PATH,
    clear_recorded,
    get_recorded,
    install_recorder,
    make_sim_device,
    open_sim_console,
    push_fleet,
)


def test_keyboard_tools():
    with sync_playwright() as p:
        options = {"headless": True}
        if CHROME_PATH and Path(CHROME_PATH).exists():
            options["executable_path"] = CHROME_PATH
        browser = p.chromium.launch(**options)
        ctx = browser.new_context(viewport={"width": 960, "height": 640}, service_workers="block")
        ctx.route("**/api/**", lambda route: route.abort())
        ctx.add_init_script("""Object.defineProperty(navigator, 'clipboard', {
          value: {readText: async () => window.testClip}
        })""")
        page = ctx.new_page()
        page.set_default_timeout(5000)
        alpha = make_sim_device("sim-a", "Host Alpha", screen="unraid")
        beta = make_sim_device("sim-b", "Host Beta", screen="windows")
        open_sim_console(page, devices=[alpha, beta], detached=True)
        install_recorder(page)
        page.locator(".console-shortcuts-btn").click()
        tools = page.locator("dialog.keys .keyboard-tools")

        def button(name):
            return tools.get_by_role("button", name=name, exact=True)

        button("Custom shortcut").click()
        picker = tools.get_by_label("Shortcut key")
        send = button("Send shortcut")
        expect(send).to_be_disabled()
        picker.select_option("F12")
        send.click()
        button("Alt").click()
        button("Ctrl").click()
        picker.select_option("Delete")
        expect(tools.locator(".kbd-group kbd")).to_have_text(["Ctrl", "Alt", "Delete"])
        send.click()
        events = get_recorded(page)
        assert [(e["deviceId"], e["op"], e["payload"]["keys"]) for e in events] == [
            ("sim-a", "shortcut", "f12"), ("sim-a", "shortcut", "ctrl+alt+delete")
        ], events
        button("Presets").click()
        clear_recorded(page)

        field = tools.get_by_label("Text to type via USB HID")
        type_keys = button("Type keystrokes")
        allow = tools.locator(".hid-confirm input")
        field.evaluate(r"""element => {
          const data = new DataTransfer()
          data.setData('text/plain', 'first\r\nsecond\r\n')
          element.dispatchEvent(new ClipboardEvent('paste', {clipboardData: data, bubbles: true, cancelable: true}))
        }""")
        expect(field).to_have_value("first\nsecond\n")
        expect(tools.locator(".hid-confirm")).to_contain_text("2 × Enter")
        expect(type_keys).to_be_disabled()
        allow.check()
        expect(type_keys).to_be_enabled()
        button("Remove final Enter").click()
        expect(field).to_have_value("first\nsecond")
        expect(allow).not_to_be_checked()
        expect(type_keys).to_be_disabled()
        allow.check()
        field.fill("first\nthird")
        expect(allow).not_to_be_checked()
        expect(type_keys).to_be_disabled()
        assert not get_recorded(page)
        allow.check()
        type_keys.click()
        expect(allow).not_to_be_checked()
        expect(type_keys).to_be_disabled()

        page.evaluate("() => { window.testClip = 'one\\ttwo' }")
        button("Read clipboard").click()
        expect(field).to_have_value("one\ttwo")
        expect(tools.locator(".hid-confirm")).to_contain_text("1 × Tab")
        expect(type_keys).to_be_disabled()
        allow.check()
        type_keys.click()

        tools.get_by_label("Mask", exact=True).check()
        expect(field).to_have_attribute("type", "password")
        field.fill("masked sample")
        type_keys.click()
        expect(field).to_have_value("")
        expect(type_keys).to_be_disabled()
        events = get_recorded(page)
        assert [(e["deviceId"], e["op"], e["payload"]["text"]) for e in events] == [
            ("sim-a", "typeHid", text) for text in ("first\nthird", "one\ttwo", "masked sample")
        ], events
        clear_recorded(page)

        tools.get_by_label("Mask", exact=True).uncheck()
        field.fill("x" * 2001)
        expect(tools.get_by_role("alert")).to_contain_text("2,000")
        expect(type_keys).to_be_disabled()
        field.fill("draft")
        page.evaluate("() => { window.testClip = 'x'.repeat(2001) }")
        button("Read clipboard").click()
        expect(tools.get_by_role("alert")).to_contain_text("2,000")
        expect(field).to_have_value("draft")
        expect(type_keys).to_be_disabled()

        field.fill("only for alpha")
        expect(type_keys).to_be_enabled()
        push_fleet(page, [dict(alpha, webUIControlActive=True), beta])
        expect(tools.get_by_role("status")).to_contain_text("Another session")
        expect(tools.locator(".key-chip").first).to_be_disabled()
        expect(type_keys).to_be_disabled()
        page.evaluate("() => window.selectDevice('sim-b')")
        expect(page.locator("dialog.keys")).to_contain_text("Host Alpha")
        expect(type_keys).to_be_disabled()
        assert not get_recorded(page)

        open_sim_console(page, devices=[alpha, beta])
        install_recorder(page)
        page.locator(".console-shortcuts-btn").click()
        field.fill("only for alpha")
        page.evaluate("() => window.selectDevice('sim-b')")
        expect(page.locator("dialog.keys")).to_contain_text("Host Beta")
        expect(field).to_have_value("")
        expect(type_keys).to_be_disabled()
        assert not get_recorded(page)
        tools.get_by_role("button", name="Security options").click()
        events = get_recorded(page)
        assert [(e["deviceId"], e["op"], e["payload"]["keys"]) for e in events] == [
            ("sim-b", "shortcut", "ctrl+alt+del")
        ], events
        browser.close()


if __name__ == "__main__":
    test_keyboard_tools()
    print("PASS Keyboard shortcuts, paste confirmation, masking, size limits, lock, and target change")
