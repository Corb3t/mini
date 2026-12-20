import json
import os
from pathlib import Path

from playwright.sync_api import expect, sync_playwright

from test_interaction_audit import (
    BASE_URL,
    CHROME_PATH,
    make_sim_device,
)


def _sample_unraid_telemetry():
    return {
        "missing": False,
        "stale": False,
        "ttl_sec": 900,
        "age_sec": 272,
        "host": "Alexandria",
        "cpu": 14,
        "ram": 58,
        "used_tb": 89.8,
        "total_tb": 109.1,
        "capacity": 82,
        "disks": [
            {"label": "D1", "pct": 84, "fault": False},
            {"label": "D2", "pct": 81, "fault": False},
            {"label": "D3", "pct": 83, "fault": False},
            {"label": "NVME", "pct": 46, "fault": False},
        ],
        "running": 47,
        "total": 82,
        "problem": False,
        "problem_label": "",
        "lan": {"iface": "LAN", "down": 18.4, "up": 3.2, "bound": 50, "rx": [14, 18.4], "tx": [2.8, 3.2]},
        "history": {"cpu": [12, 14], "ram": [57, 58]},
        "tick": 12,
    }


def _unraid_card(age_sec, ttl_sec=900, telemetry=None):
    tel = _sample_unraid_telemetry() if telemetry is None else telemetry
    return {
        "title": "Alexandria · Array Bay",
        "tag": "LIVE",
        "value": "82%",
        "tone": 1,
        "bars": [12, 14],
        "rows": [["Array", "89.8/109.1 TB"], ["Docker", "47/82"], ["CPU / RAM", "14% · 58%"]],
        "ttlSec": ttl_sec,
        "ageSec": age_sec,
        "mode": "unraidface",
        "faceId": "unraid_array_bay",
        "layout": "unraid_array_bay",
        "telemetry": tel,
    }


def test_unraid_telemetry_ttl_and_stale_copy():
    shot_dir_raw = os.environ.get("JETKVM_UNRAID_SHOT_DIR", "").strip()
    shot_dir = Path(shot_dir_raw) if shot_dir_raw else None
    if shot_dir:
        shot_dir.mkdir(parents=True, exist_ok=True)

    with sync_playwright() as p:
        options = {"headless": True}
        if CHROME_PATH and Path(CHROME_PATH).exists():
            options["executable_path"] = CHROME_PATH
        browser = p.chromium.launch(**options)
        ctx = browser.new_context(viewport={"width": 620, "height": 478}, service_workers="block")
        posted_actions = []

        def _handle_api(route):
            req = route.request
            if req.url.endswith("/api/action") and req.method == "POST":
                posted_actions.append(json.loads(req.post_data or "{}"))
                route.fulfill(status=200, content_type="application/json", body='{"ok":true}')
                return
            route.abort()

        ctx.route("**/api/**", _handle_api)
        page = ctx.new_page()
        page.set_default_timeout(5000)

        page.goto(BASE_URL + "?v=a&data=live&node=devices&theme=dark&layout=compact", wait_until="networkidle")
        page.wait_for_function("() => typeof window.__receiveLiveFleet === 'function'")

        live_card = _unraid_card(age_sec=272, ttl_sec=900)
        alex = make_sim_device(
            "alex",
            "Alexandria",
            screen="unraid",
            widgetMode="unraidface",
            widgetFaceId="unraid_array_bay",
            deskCard=live_card,
        )
        mini = make_sim_device("mini", "Mac mini", screen="mac")
        page.evaluate(
            "({devices, cards}) => window.__receiveLiveFleet({ tailnet: 'dog-basilisk.ts.net', devices, deskHubCards: cards, deskHubConnected: true })",
            {"devices": [alex, mini], "cards": {"unraid_array_bay": live_card}},
        )

        tile_lcd = page.locator('[data-unit="alex"] svg.lcd')
        expect(tile_lcd).to_contain_text("89.8/109.1 TB")
        expect(tile_lcd).to_contain_text("47/82")
        txt = tile_lcd.text_content() or ""
        assert "No server data" not in txt
        assert "Server data stale" not in txt

        page.locator('[data-unit="alex"]').click()
        page.locator(".target .lcd-pill").click()
        stage_lcd = page.locator("dialog.lcd .lcd-stage svg.lcd")
        expect(stage_lcd).to_contain_text("89.8/109.1 TB")
        expect(stage_lcd).to_contain_text("47/82")
        stage_txt = stage_lcd.text_content() or ""
        assert "No server data" not in stage_txt
        assert "Server data stale" not in stage_txt

        if shot_dir:
            page.locator("dialog.lcd .lcd-stage").screenshot(path=str(shot_dir / "unraid-live-272s.png"))

        posted_actions.clear()
        page.locator("dialog.lcd .widget-push-btn").click()
        page.wait_for_function("() => true")
        push_ops = [a for a in posted_actions if a.get("type") == "livePushDisplayCard"]
        assert len(push_ops) == 1
        assert push_ops[0]["card"]["ttlSec"] == 900
        assert push_ops[0]["card"]["ageSec"] == 272

        stale_card = _unraid_card(age_sec=950, ttl_sec=900)
        alex_stale = make_sim_device(
            "alex",
            "Alexandria",
            screen="unraid",
            widgetMode="unraidface",
            widgetFaceId="unraid_array_bay",
            deskCard=stale_card,
        )
        page.evaluate(
            "({devices, cards}) => window.__receiveLiveFleet({ tailnet: 'dog-basilisk.ts.net', devices, deskHubCards: cards, deskHubConnected: true })",
            {"devices": [alex_stale, mini], "cards": {"unraid_array_bay": stale_card}},
        )
        expect(stage_lcd).to_contain_text("Server data stale")
        expect(stage_lcd).to_contain_text("Waiting for Unraid update")
        assert "Start Unraid collector" not in (stage_lcd.text_content() or "")

        if shot_dir:
            page.locator("dialog.lcd .lcd-stage").screenshot(path=str(shot_dir / "unraid-stale-950s.png"))

        missing_card = _unraid_card(age_sec=0, ttl_sec=900, telemetry={"missing": True})
        alex_missing = make_sim_device(
            "alex",
            "Alexandria",
            screen="unraid",
            widgetMode="unraidface",
            widgetFaceId="unraid_array_bay",
            deskCard=missing_card,
        )
        page.evaluate(
            "({devices, cards}) => window.__receiveLiveFleet({ tailnet: 'dog-basilisk.ts.net', devices, deskHubCards: cards, deskHubConnected: false })",
            {"devices": [alex_missing, mini], "cards": {"unraid_array_bay": missing_card}},
        )
        expect(stage_lcd).to_contain_text("No server data")
        expect(stage_lcd).to_contain_text("Start Unraid collector")

        if shot_dir:
            page.locator("dialog.lcd .lcd-stage").screenshot(path=str(shot_dir / "unraid-missing.png"))

        browser.close()


if __name__ == "__main__":
    test_unraid_telemetry_ttl_and_stale_copy()
    print("UNRAID TELEMETRY TTL & STALE COPY CHECKS PASSED")
