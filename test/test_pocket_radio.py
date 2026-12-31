import pytest

pytestmark = pytest.mark.ui


@pytest.mark.parametrize("theme", ["opensky-light", "discfw-dark"])
def test_radio_offline_and_favorites(make_stack, theme):
    stack = make_stack(
        copy_music=True,
        settings={"ui.theme": theme},
        files={
            "music/.discfw/radio/Jazz.m3u8": (
                "#EXTM3U\n#EXTINF:-1,Example FM\nhttps://radio.example.org/live\n"
                "#EXTINF:-1,Rejected\nhttp://127.0.0.1/live\n"
            ),
            "music/Radio/Talk.pls": (
                "[playlist]\nTitle1=Example Talk\nFile1=https://radio.example.org/talk\n"
            ),
        },
    )
    ui = stack.ui
    queue_before = stack.mpd.pairs("playlistinfo")

    ui.page("playback")
    ui.tap_row("Pocket Radio")
    assert "Wi-Fi offline" in ui.texts()
    assert ui.rows().texts() == ["Example FM", "Example Talk"]
    ui.shot("radio-offline")

    ui.tap_row("Example FM")
    assert stack.mpd.pairs("playlistinfo") == queue_before
    ui.hold_row("Example FM")
    ui.tapt("All stations")
    ui.tap_row("Favorites")
    assert ui.rows().texts() == ["Example FM"]
    ui.shot("radio-favorites")
    ui.tapt("Favorites")
    ui.tap_row("Talk")
    assert ui.rows().texts() == ["Example Talk"]
    assert stack.mpd.pairs("playlistinfo") == queue_before


def test_radio_empty(ui):
    ui.page("playback")
    ui.tap_row("Pocket Radio")
    assert any("/media/sd/.discfw/radio/" in text for text in ui.texts())
    ui.shot("radio-empty")
