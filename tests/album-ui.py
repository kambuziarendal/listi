#!/usr/bin/env python3
"""Acceptance checkpoints for a real Listi and MediaPlayer session on Haiku.

Run in an isolated guest with both applications closed. The fixture ZIP holds
three synthetic, independently decoded clips for a two-disc 2024 album, a PNG
sidecar cover, and a manifest of original hashes. The only UI action scripted here is native menu invocation; use the
actual picker and physical mouse (or QMP) for selection and Save/Cancel.
"""
import argparse
import hashlib
import json
import re
from pathlib import Path
import subprocess
import time
import zipfile


LISTI = "application/x-vnd.Listi"
PLAYER = "application/x-vnd.Haiku-MediaPlayer"
TRACKS = ("Zulu Åsen.flac", "Maskert mellomsang.mp3", "Alpha Blå kveld.mp3")
SELECTED = (TRACKS[0], TRACKS[2])
EXPECTED_ORDER = "Disc 1: Første spor, Andre spor; Disc 2: Tredje spor"
COVER = "cover.png"
EXISTING = "album.m3u8"
SAVED = "selected set.m3u8"
CANCELLED = "cancelled set.m3u8"
SENTINEL = b"Existing playlist fixture; must remain intact.\n"


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def hey(signature, *args):
    output = subprocess.check_output(
        ["hey", "-o", signature, *map(str, args)],
        encoding="utf-8", timeout=4, stderr=subprocess.DEVNULL)
    return output.strip()


def windows(signature, property_name):
    result = {}
    for index in range(int(hey(signature, "count", "Window") or 0)):
        try:
            result[index] = hey(signature, "get", property_name, "of", "Window", index)
        except subprocess.CalledProcessError:
            pass  # The window need not expose this property.
    return result


def wait_for(observe, description, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            value = observe()
            if value is not None:
                return value
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
            pass
        time.sleep(0.2)
    raise RuntimeError(f"Did not observe {description}")


def verify_fixture_files(root):
    manifest = json.loads((root / "fixture-oracle.json").read_text(encoding="utf-8"))
    tracks = manifest["tracks"]
    require(tuple(item["name"] for item in tracks) == TRACKS,
            "Fixture is missing the expected tracks in numeric track order")
    require(tuple(item["tags"]["disc"] for item in tracks) == ("1", "1", "2")
            and all(item["tags"]["date"] == "2024" for item in tracks),
            "Expected one two-disc album with 2024 metadata")
    for item in tracks:
        path = root / "album" / item["name"]
        raw = path.read_bytes()
        require(len(raw) == item["bytes"] and hashlib.sha256(raw).hexdigest() == item["sha256"],
                f"Audio changed: {path}")
    cover = manifest["cover"]
    raw = (root / "album" / COVER).read_bytes()
    require(cover["name"] == COVER and len(raw) == cover["bytes"]
            and hashlib.sha256(raw).hexdigest() == cover["sha256"],
            "Cover changed")
    print("PASS three audio files and sidecar cover match original SHA-256", flush=True)


def prepare(root, fixture):
    root.mkdir()
    album = root / "album"
    album.mkdir()
    with zipfile.ZipFile(fixture) as bundle:
        (root / "fixture-oracle.json").write_bytes(bundle.read("fixture-oracle.json"))
        for name in (*TRACKS, COVER):
            (album / name).write_bytes(bundle.read(f"album/{name}"))
    (album / EXISTING).write_bytes(SENTINEL)
    verify_fixture_files(root)


def launch(app, path):
    process = subprocess.Popen([str(app), str(path)], stdin=subprocess.DEVNULL,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                               start_new_session=True)
    print(f"Launched {app}: PID {process.pid}", flush=True)


def expect_album_status(prefix):
    def matching_status():
        for index, title in windows(LISTI, "Title").items():
            if title == "Listi: Album":
                status = hey(LISTI, "get", "Text", "of", "View", "album status", "of", "Window", index)
                return status if status.startswith(prefix) else None
        return None

    status = wait_for(matching_status, f"Album view status {prefix!r}")
    print(f"PASS Album view status: {status}", flush=True)


def menu_item_index(label, route):
    count = int(hey(LISTI, "count", "MenuItem", *route))
    matches = []
    for index in range(count):
        try:
            name = hey(LISTI, "get", "Label", "of", "MenuItem", index, *route)
        except subprocess.CalledProcessError:
            continue  # Native separator items have no label.
        if name == label:
            matches.append(index)
    require(len(matches) == 1, f"Expected one menu item labeled {label!r}; found {len(matches)}")
    return matches[0]


def invoke_album_menu(browser, label):
    # Resolve labels by index: hey parses bare "View" as a scripting token.
    menu_bar = ("of", "MenuBar", "of", "Window", browser)
    view = menu_item_index("View", menu_bar)
    route = ("of", "Menu", view, *menu_bar)
    item = menu_item_index(label, route)
    hey(LISTI, "do", "MenuItem", item, *route)


def open_album(root, app, label):
    album = root / "album"
    launch(app, album)

    def ready_browser():
        for index, value in windows(LISTI, "SourcePath").items():
            if value == str(album) and hey(LISTI, "get", "PathReady", "of", "Window", index) == "true":
                return index
        return None

    browser = wait_for(ready_browser, "ready local album folder")
    invoke_album_menu(browser, label)
    print("Click … in the Music panel to open the album tools.", flush=True)
    expect_album_status("3 tracks.")
    print(f"PASS opened native Album view; expected row order: {EXPECTED_ORDER}", flush=True)
    print("Verify the view shows Bølgeblikk, 2024, and the blue/orange geometric cover.", flush=True)
    print("Use real mouse input: click Tredje spor, then Command-click Første spor. "
          "Verify Andre spor is not highlighted.", flush=True)


def verify_untouched(album):
    require((album / EXISTING).read_bytes() == SENTINEL, "Existing playlist was modified")
    require(not (album / CANCELLED).exists(), "Cancelled save created a file")


def verify_saved(root):
    album = root / "album"
    verify_untouched(album)
    playlist = album / SAVED
    lines = playlist.read_bytes().decode("utf-8").splitlines()
    require(lines and lines[0] == "#EXTM3U", f"Missing UTF-8 M3U header: {lines!r}")
    entries = [line for line in lines[1:] if line and not line.startswith("#")]
    expected = [album / name for name in SELECTED]
    actual = [(album / entry).resolve(strict=True) for entry in entries]
    require(actual == expected, f"Expected exactly {expected!r} in display order, found {actual!r}")
    print(f"PASS independent UTF-8 M3U8 readback: {entries!r}", flush=True)
    verify_fixture_files(root)
    return playlist


def check_player(playlist):
    """Ask the real player's scripting interface what it resolved and is playing."""
    launch("/boot/system/apps/MediaPlayer", playlist)
    def player_window():
        for index, title in windows(PLAYER, "Title").items():
            if title in SELECTED:
                return index
        return None

    window = wait_for(player_window, "MediaPlayer loading a selected track")
    route = ("of", "Window", window)
    count = int(hey(PLAYER, "count", "PlaylistTrack", *route))
    uris = [hey(PLAYER, "get", "URI", "of", "PlaylistTrack", i, *route) for i in range(count)]
    expected = {"file://" + str(playlist.parent / name) for name in SELECTED}
    require(count == 2 and set(uris) == expected, f"Unexpected player queue: {uris!r}")
    print(f"PASS real player resolved exactly two local files: {uris!r}", flush=True)
    def position():
        # hey -o does not support MediaPlayer's B_INT64_TYPE reply on Haiku.
        reply = subprocess.check_output(["hey", PLAYER, "get", "Position", *map(str, route)],
                                        encoding="utf-8", timeout=4)
        match = re.search(r'"result" \(B_INT64_TYPE\) : (-?\d+)', reply)
        require(match is not None, f"Missing player position: {reply!r}")
        return int(match.group(1))

    played = set()
    for _ in uris:
        def current():
            uri = hey(PLAYER, "get", "URI", "of", "CurrentTrack", *route)
            return uri if uri in expected - played else None
        uri = wait_for(current, "the next selected track")
        hey(PLAYER, "do", "Play", *route)
        first = position()
        def advanced():
            now = position()
            return now if now > first and current() == uri else None
        last = wait_for(advanced, f"advancing playback time for {uri}")
        played.add(uri)
        print(f"PASS playing {uri} ({first} → {last} microseconds)", flush=True)
        if played != expected:
            hey(PLAYER, "do", "Next", *route)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("step", choices=("prepare", "open", "picking", "cancelled", "existing",
                                         "saved", "play", "player-track"))
    parser.add_argument("root", type=Path)
    parser.add_argument("--fixture", type=Path, help="fixture ZIP used by prepare")
    parser.add_argument("--app", default="/boot/system/apps/Listi", help="Listi executable used by open")
    parser.add_argument("--menu-label", default="Album panel", help="View menu item used by open")
    parser.add_argument("--expect-track", choices=SELECTED, help="required player title at checkpoint")
    args = parser.parse_args()
    root = args.root.resolve()
    album = root / "album"
    if args.step == "prepare":
        if not args.fixture:
            parser.error("prepare requires --fixture")
        prepare(root, args.fixture)
    elif args.step == "open":
        open_album(root, args.app, args.menu_label)
    elif args.step == "picking":
        expect_album_status("2 selected. Choose where to save the playlist.")
    elif args.step in ("cancelled", "existing"):
        expect_album_status("Playlist export cancelled." if args.step == "cancelled"
                            else "Playlist not saved:")
        verify_untouched(album)
        require(not (album / SAVED).exists(), "Unexpected new playlist")
        verify_fixture_files(root)
        print(f"PASS {args.step} checkpoint: no new playlist; existing target untouched", flush=True)
    elif args.step in ("saved", "play"):
        expect_album_status("Playlist saved.")
        playlist = verify_saved(root)
        if args.step == "saved":
            return
        check_player(playlist)
        verify_fixture_files(root)
    else:
        if not args.expect_track:
            parser.error("player-track requires --expect-track")

        def loaded_track():
            titles = windows(PLAYER, "Title").values()
            return args.expect_track if args.expect_track in titles else None

        title = wait_for(loaded_track, f"MediaPlayer opening {args.expect_track!r}")
        print(f"PASS MediaPlayer loaded {title!r}", flush=True)
        verify_fixture_files(root)


if __name__ == "__main__":
    main()
