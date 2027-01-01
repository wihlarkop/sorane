import http.server
import json
import os
import threading

import pytest

from harness.util import until

pytestmark = pytest.mark.ui


class WeatherServer:
    def __init__(self, payload):
        self.payload = payload
        self.requests = []
        self.status = 200
        srv = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                srv.requests.append(self.path)
                self.send_response(srv.status)
                if srv.status == 200:
                    body = json.dumps(srv.payload).encode()
                    self.send_header("Content-Type", "application/json")
                else:
                    body = b"error"
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *args):
                pass

        self.httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.httpd.server_address[1]
        self.t = threading.Thread(target=self.httpd.serve_forever, daemon=True)
        self.t.start()

    @property
    def url_fmt(self):
        return f"http://127.0.0.1:{self.port}/%s?format=j1"

    def close(self):
        self.httpd.shutdown()
        self.httpd.server_close()
        self.t.join(5)


def lock_now(stack, ui, dsys):
    mark = stack.watch.mark()
    dsys.cmd("action", "lock")
    stack.watch.wait("screen", lambda kv: kv["state"] == "off", since=mark)
    ui.wait(lambda s: s["screen"] == 0, what="screen off")
    ui.wake()
    assert ui.wait(lambda s: s["screen"] == 1, what="screen on")["locked"] == 1


def maybe_shot(ui, name):
    shots_dir = os.environ.get("WEATHER_SHOTS_DIR")
    if shots_dir:
        os.makedirs(shots_dir, exist_ok=True)
        ui.cmd("shot", os.path.join(shots_dir, f"{name}.png"))


@pytest.mark.stack(settings={"ui.theme": "opensky-light"})
def test_weather_off_by_default_and_privacy_note(ui, dsys):
    assert dsys.get("weather.enabled") == "0"
    assert dsys.get("weather.city") == ""
    st = ui.state()
    assert st["wxcode"] == 0
    assert "°" not in " ".join(ui.texts())

    ui.page("display")
    texts = ui.rows().texts()
    assert "Weather on sky" in texts
    assert "Weather city" in texts
    assert "Weather privacy" in texts
    ui.tap_row("Weather privacy")
    assert ui.state()["modalk"] == "info"
    assert any("IP address" in t for t in ui.texts("top"))
    ui.back()


@pytest.mark.stack(settings={"ui.theme": "discfw-dark", "weather.enabled": "1"})
def test_discfw_dark_ignores_weather(ui):
    ui.cmd("weather", "113", "26")
    st = ui.state()
    assert st["wxcode"] == 0
    assert "26°" not in ui.texts()


@pytest.mark.stack(settings={"ui.theme": "opensky-light", "weather.enabled": "1", "lock.enabled": "1", "lock.unsynced": "show"})
def test_synthetic_weather_states_home_and_lock(stack, ui, dsys):
    # Clear day with temp
    ui.cmd("skyhour", "13")
    ui.cmd("weather", "113", "26")
    st = ui.wait(lambda s: s["wxcode"] == 113 and s["wxtemp"] == 26, what="clear day weather")
    assert "26°" in ui.texts()
    maybe_shot(ui, "01-clear-day-home")

    # Rainy day on Home
    ui.cmd("weather", "302", "18")
    ui.wait(lambda s: s["wxcode"] == 302 and s["wxtemp"] == 18, what="rainy day weather")
    assert "18°" in ui.texts()
    maybe_shot(ui, "02-rainy-day-home")

    # Unknown weather code falls back silently to clock sky
    ui.cmd("weather", "999", "20")
    ui.wait(lambda s: s["wxcode"] == 0, what="unknown code fallback")
    assert "20°" not in ui.texts()

    # Restore clear day and verify Lock screen too
    ui.cmd("weather", "113", "26")
    ui.wait(lambda s: s["wxcode"] == 113, what="clear day restored")
    lock_now(stack, ui, dsys)
    assert "26°" in ui.texts("top")
    maybe_shot(ui, "03-clear-day-lock")


@pytest.mark.stack(settings={"ui.theme": "opensky-dark", "weather.enabled": "1", "lock.enabled": "1", "lock.unsynced": "show"})
def test_snowy_night_home_and_lock(stack, ui, dsys):
    ui.cmd("skyhour", "23")
    ui.cmd("weather", "332", "-4")
    ui.wait(lambda s: s["wxcode"] == 332 and s["wxtemp"] == -4, what="snowy night")
    assert "-4°" in ui.texts()
    maybe_shot(ui, "04-snowy-night-home")

    lock_now(stack, ui, dsys)
    assert "-4°" in ui.texts("top")
    maybe_shot(ui, "05-snowy-night-lock")


@pytest.mark.stack(settings={"ui.theme": "opensky-light", "lock.enabled": "1", "lock.unsynced": "show"})
def test_sunset_sleep_timer_home_and_lock(stack, ui, dsys):
    ui.cmd("skyhour", "14")
    mark = stack.watch.mark()
    dsys.cmd("sleep", "15")
    stack.watch.wait("sleep", lambda kv: kv["left"] == "900", since=mark)
    ui.wait(lambda s: s["sleepleft"] > 0, what="sleep timer active in UI")
    ui.wait(lambda s: s["toast"] == "", what="sleep toast dismissed")
    assert "15m" in ui.texts()
    maybe_shot(ui, "06-sleep-sunset-home")

    lock_now(stack, ui, dsys)
    assert "15m" in ui.texts("top")
    maybe_shot(ui, "07-sleep-sunset-lock")

    # Unlock and cancel sleep timer -> chip disappears
    ui.swipe(180, 300, 180, 150, 200)
    assert ui.state()["locked"] == 0
    mark = stack.watch.mark()
    dsys.cmd("sleep", "0")
    stack.watch.wait("sleep", lambda kv: kv["left"] == "0", since=mark)
    ui.wait(lambda s: s["sleepleft"] == 0, what="sleep timer cleared")
    assert "15m" not in ui.texts()


def test_weather_http_fetch_gating_and_parsing(make_stack):
    payload = {"current_condition": [{"temp_C": "22", "weatherCode": "200"}]}
    srv = WeatherServer(payload)
    try:
        # With Wi-Fi off, no request is made even if enabled + city set
        s1 = make_stack(
            settings={"ui.theme": "opensky-light", "weather.enabled": "1", "weather.city": "Kyoto"},
            wifi=False,
            env={"DISCUI_WEATHER_URL": srv.url_fmt},
        )
        s1.ui.wait(lambda st: st["nav"] == "home", what="home ready")
        assert srv.requests == []
        assert s1.ui.state()["wxcode"] == 0

        # With Wi-Fi on but city empty, NO auto IP geolocation request is made
        s_empty = make_stack(
            settings={"ui.theme": "opensky-light", "weather.enabled": "1", "weather.city": ""},
            files={"run/dhcp.wlan0.ssid": "TestNet\n"},
            env={"DISCUI_WEATHER_URL": srv.url_fmt},
        )
        s_empty.ui.wait(lambda st: st["nav"] == "home", what="home ready with empty city")
        assert srv.requests == []
        assert s_empty.ui.state()["wxcode"] == 0

        # With Wi-Fi on and city set, fetches manual city once and renders temperature
        s2 = make_stack(
            settings={"ui.theme": "opensky-light", "weather.enabled": "1", "weather.city": "Osaka, JP"},
            files={"run/dhcp.wlan0.ssid": "TestNet\n"},
            env={"DISCUI_WEATHER_URL": srv.url_fmt},
        )
        s2.ui.wait(lambda st: st["wxcode"] == 200 and st["wxtemp"] == 22, what="fetched weather")
        assert srv.requests == ["/Osaka%2C%20JP?format=j1"]
        assert "22°" in s2.ui.texts()
    finally:
        srv.close()


def test_weather_auto_city_from_timezone_and_picker(make_stack):
    payload = {"current_condition": [{"temp_C": "28", "weatherCode": "113"}]}
    srv = WeatherServer(payload)
    try:
        # Auto-derive city from time.zone when weather.city is empty
        s1 = make_stack(
            settings={
                "ui.theme": "opensky-light",
                "weather.enabled": "1",
                "weather.city": "",
                "time.zone": "Asia/Jakarta",
            },
            files={"run/dhcp.wlan0.ssid": "TestNet\n"},
            env={"DISCUI_WEATHER_URL": srv.url_fmt},
        )
        s1.ui.wait(lambda st: st["wxcode"] == 113 and st["wxtemp"] == 28, what="auto Jakarta weather")
        assert srv.requests == ["/Jakarta?format=j1"]

        # Display page shows Auto · Jakarta and picker opens Regions -> Asia
        s1.ui.page("display")
        rows = s1.ui.rows()
        wx_row = next(r for r in rows.items if r.text == "Weather city")
        assert wx_row.sub == "Auto · Jakarta"
        s1.ui.row(wx_row.i, how="")
        maybe_shot(s1.ui, "display-weather-auto")

        s1.ui.row(wx_row.i)
        assert s1.ui.state()["nav"].endswith(">weather_picker")
        maybe_shot(s1.ui, "weather-picker-regions")

        s1.ui.tap_row("Asia")
        assert s1.ui.state()["nav"].endswith(">weather_cities")
        maybe_shot(s1.ui, "weather-picker-asia")

        # Tapping a city in picker saves weather.city and triggers refresh
        s1.ui.tap_row("Tokyo")
        until(lambda: "/Tokyo?format=j1" in srv.requests, "picker city weather fetch")
        assert s1.sys.get("weather.city") == "Tokyo"

        # Switching back to Auto and changing time.zone triggers auto-city refresh
        s1.ui.tap_row("Weather city")
        s1.ui.tap_row("Auto (from timezone)")
        until(lambda: srv.requests.count("/Jakarta?format=j1") >= 2, "auto restore fetch")
        s1.sys.set("time.zone", "America/Argentina/Buenos_Aires")
        until(lambda: "/Buenos%20Aires?format=j1" in srv.requests, "tz change weather fetch")
    finally:
        srv.close()


@pytest.mark.stack(settings={"ui.theme": "opensky-light", "weather.enabled": "1", "lock.enabled": "1", "lock.unsynced": "show"})
def test_weather_minicard_home_and_lock(stack, ui, dsys):
    # Home Day weather mini-card opens on temp pill tap and dismisses on outside tap & Back
    ui.cmd("skyhour", "13")
    ui.cmd("weather", "113", "26")
    ui.wait(lambda s: s["wxcode"] == 113 and s["wxtemp"] == 26, what="clear day weather")
    ui.tapt("26°")
    st = ui.wait(lambda s: s["modal"] == 1, what="weather card opened on home")
    assert st["modalk"] == "custom"
    texts = ui.texts("top")
    assert "Clear" in texts
    assert "26°" in texts
    assert "Refresh" in texts
    maybe_shot(ui, "08-weather-card-day-home")

    # Outside tap dismisses cleanly
    ui.tap(20, 180)
    assert ui.wait(lambda s: s["modal"] == 0, what="dismissed by outside tap")["nav"] == "home"

    # Re-open and dismiss with Back
    ui.tapt("26°")
    ui.wait(lambda s: s["modal"] == 1, what="weather card reopened")
    ui.back()
    assert ui.state()["modal"] == 0

    # Lock screen Night weather mini-card
    ui.cmd("skyhour", "23")
    ui.cmd("weather", "200", "14")
    ui.wait(lambda s: s["wxcode"] == 200 and s["wxtemp"] == 14, what="thunder night weather")
    lock_now(stack, ui, dsys)
    ui.tapt("14°")
    st = ui.wait(lambda s: s["modal"] == 1, what="weather card opened on lock")
    assert st["locked"] == 1
    texts = ui.texts("top")
    assert "Thunderstorm" in texts
    assert "14°" in texts
    maybe_shot(ui, "09-weather-card-night-lock")

    ui.back()
    st = ui.wait(lambda s: s["modal"] == 0, what="lock weather card dismissed")
    assert st["locked"] == 1


def test_weather_minicard_manual_refresh(make_stack):
    payload = {"current_condition": [{"temp_C": "20", "weatherCode": "113"}]}
    srv = WeatherServer(payload)
    try:
        s = make_stack(
            settings={"ui.theme": "opensky-light", "weather.enabled": "1", "weather.city": "Kyoto"},
            files={"run/dhcp.wlan0.ssid": "TestNet\n"},
            env={"DISCUI_WEATHER_URL": srv.url_fmt},
        )
        s.ui.wait(lambda st: st["wxcode"] == 113 and st["wxtemp"] == 20, what="initial weather")
        s.ui.tapt("20°")
        s.ui.wait(lambda st: st["modal"] == 1, what="weather card open")
        texts = s.ui.texts("top")
        assert "Kyoto" in texts
        assert "Clear" in texts
        assert any("Updated" in t for t in texts)

        srv.payload = {"current_condition": [{"temp_C": "24", "weatherCode": "302"}]}
        s.ui.tapt("Refresh")
        s.ui.wait(lambda st: st["wxcode"] == 302 and st["wxtemp"] == 24, what="manual refresh updated")
        texts = s.ui.texts("top")
        assert "24°" in texts
        assert "Rain" in texts
        assert len(srv.requests) >= 2
    finally:
        srv.close()
