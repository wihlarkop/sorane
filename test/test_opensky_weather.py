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
