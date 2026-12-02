#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Listi's optional read-only recognizer. One request and reply, both JSON."""
import json
import os
import re
import signal
import stat
import subprocess
import sys
import threading
import time
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode
from urllib.request import HTTPRedirectHandler, ProxyHandler, Request, build_opener

# Only load the shared reader shipped alongside this helper, even under python -I.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from listi_audio_format import audio_format

LOOKUP = "https://api.acoustid.org/v2/lookup"
MB_RELEASE = "https://musicbrainz.org/ws/2/release/"
MBID = re.compile(r"[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}")
MAX_RESPONSE = 8 * 1024 * 1024


class Failure(Exception):
    pass


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


class Services:
    def __init__(self):
        self.opener = build_opener(ProxyHandler({}), NoRedirect())
        self.next_call = {}

    def request(self, url, form=None):
        if form is not None and url != LOOKUP:
            raise Failure("Refusing to send lookup credentials to another endpoint.")
        service = "AcoustID" if form is not None else "MusicBrainz"
        time.sleep(max(0, self.next_call.get(service, 0) - time.monotonic()))
        self.next_call[service] = time.monotonic() + (0.5 if form is not None else 1.05)
        body = urlencode(form).encode("ascii") if form is not None else None
        req = Request(url, data=body, headers={"User-Agent": "Listi/0.38 (music recognition)",
                                              "Accept": "application/json"})
        try:
            with self.opener.open(req, timeout=15) as response:
                data = response.read(MAX_RESPONSE + 1)
        except HTTPError as exc:
            if exc.code in (429, 503):
                raise Failure(f"{service} is busy. Wait before trying again.") from None
            if service == "AcoustID" and exc.code in (400, 401, 403):
                raise Failure(f"AcoustID rejected the lookup (HTTP {exc.code}). "
                              "Check your application and user keys in settings.") from None
            raise Failure(f"{service} returned HTTP {exc.code}.") from None
        except (TimeoutError, URLError, OSError):
            raise Failure(f"Could not reach {service} securely.") from None
        if len(data) > MAX_RESPONSE:
            raise Failure(f"{service} response was too large.")
        return json.loads(data)


def fingerprint(path):
    if not audio_format(path):
        raise Failure("A selected file is not a supported local audio stream.")
    try:
        child = subprocess.Popen(["fpcalc", "-json", "-length", "120", path],
                                 stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                 stderr=subprocess.DEVNULL)
    except OSError:
        raise Failure("Install a working fpcalc (Chromaprint) to recognize music.") from None
    try:
        output, _ = child.communicate(timeout=90)
    except subprocess.TimeoutExpired:
        raise Failure("Fingerprint calculation timed out.") from None
    finally:
        if child.poll() is None:
            child.kill()
            child.wait()
    if child.returncode:
        raise Failure("fpcalc could not decode a selected audio file.")
    result = json.loads(output)
    duration = int(result["duration"])
    value = result["fingerprint"]
    if duration <= 0 or not isinstance(value, str) or not value:
        raise Failure("fpcalc returned no usable fingerprint.")
    return duration, value


def artist(credits):
    return "".join(c.get("name", "") + c.get("joinphrase", "")
                   for c in credits)


def valid_id(value):
    return isinstance(value, str) and MBID.fullmatch(value)


def match_release(release, allowed):
    # Album ordinal across discs, independent of file order and printed numbers.
    slots = []
    media = sorted(release.get("media", []), key=lambda m: m["position"])
    complete = release.get("medium-count", len(media)) == len(media)
    track_ids = set()
    for expected_disc, disc in enumerate(media, 1):
        tracks = sorted(disc.get("tracks", []), key=lambda t: t["position"])
        if (disc["position"] != expected_disc or disc.get("track-count") != len(tracks)
                or disc.get("track-offset", 0) != 0 or disc.get("pregap")
                or disc.get("data-tracks")):
            complete = False
        for expected_position, track in enumerate(tracks, 1):
            rec = track.get("recording", {})
            credits = track.get("artist-credit") or rec.get("artist-credit") or release.get("artist-credit", [])
            tid = track.get("id")
            if valid_id(tid):
                tid = tid.lower()
            if (not valid_id(tid) or tid in track_ids or not valid_id(rec.get("id"))
                    or track["position"] != expected_position):
                complete = False
            if valid_id(tid):
                track_ids.add(tid)
            slots.append((rec.get("id"), track.get("title") or rec.get("title", ""), artist(credits),
                          tid, expected_disc, expected_position))
    choices = [[i for i, slot in enumerate(slots) if slot[0] in ids] for ids in allowed]
    # Augment rather than greedily taking an occurrence another file needs.
    owners = {}
    def reserve(file_index, seen):
        for slot in choices[file_index]:
            if slot in seen:
                continue
            seen.add(slot)
            if slot not in owners or reserve(owners[slot], seen):
                owners[slot] = file_index
                return True
        return False
    for index in reversed(range(len(allowed))):
        if not reserve(index, set()):
            return None
    # A maximum matching alone is not an identity proof: one recording may
    # appear twice, or another fingerprint match may also fit. Only certify
    # forced placements; leaving an uncertain track unmapped is harmless.
    exact = {}
    if complete:
        remaining = {i: set(options) for i, options in enumerate(choices)}
        while remaining:
            forced = {i: next(iter(options)) for i, options in remaining.items()
                      if len(options) == 1}
            if not forced:
                break
            exact.update(forced)
            occupied = set(forced.values())
            remaining = {i: options - occupied for i, options in remaining.items()
                         if i not in forced}
    assignment = []
    for slot, index in sorted(owners.items()):
        _, title, credit, track_id, disc, position = slots[slot]
        row = {"title": title, "artist": credit, "track": slot + 1}
        if exact.get(index) == slot:
            row.update(track_id=track_id, disc=disc, position=position)
        assignment.append((index, row))
    return assignment


def recognize(request, read=fingerprint, fetch=None):
    paths, client = request.get("paths"), request.get("client")
    if not isinstance(client, str) or not client.strip():
        raise Failure("An AcoustID application key is required.")
    if not isinstance(paths, list) or not 1 <= len(paths) <= 256:
        raise Failure("Select between 1 and 256 local audio files.")
    for path in paths:
        if not isinstance(path, str) or not os.path.isabs(path) or not stat.S_ISREG(os.lstat(path).st_mode):
            raise Failure("Select only local regular files.")
    if len(set(paths)) != len(paths):
        raise Failure("The selection contains duplicate paths.")
    fetch = fetch or Services().request
    tracks, editions = [], []
    for path in paths:
        duration, value = read(path)
        form = {"client": client, "duration": duration, "fingerprint": value,
                "meta": "recordings releasegroups releases", "format": "json"}
        user = request.get("user")
        if user is not None and not isinstance(user, str):
            raise Failure("Enter a valid AcoustID user key in settings.")
        if user and user.strip():
            form["user"] = user.strip()
        reply = fetch(LOOKUP, form)
        if reply.get("status") != "ok":
            reason = str(reply.get("error", {}).get("message", "")).lower()
            if any(word in reason for word in ("rate", "limit", "wait", "too many")):
                raise Failure("AcoustID is busy. Wait before trying again.")
            raise Failure("AcoustID rejected the lookup. Check the application key and "
                          "set or update your AcoustID user key in settings.")
        matches, releases = {}, {}
        for result in reply["results"]:
            for rec in result.get("recordings", []):
                rid = rec.get("id")
                if not valid_id(rid):
                    continue
                matches.setdefault(rid, {"recording_id": rid, "artist": artist(rec.get("artists", [])),
                                         "title": rec.get("title", "")})
                candidates = list(rec.get("releases", []))
                for group in rec.get("releasegroups", []):
                    candidates.extend(group.get("releases", []))
                for release in candidates:
                    eid = release.get("id")
                    if valid_id(eid):
                        releases.setdefault(eid, set()).add(rid)
        tracks.append({"path": path, "matches": list(matches.values())})
        editions.append(releases)
    reports = []
    ordered_albums = set()
    for eid in editions[0]:
        if not all(eid in releases for releases in editions):
            continue
        release = fetch(MB_RELEASE + eid + "?inc=recordings+artist-credits&fmt=json")
        if release.get("id") != eid:
            raise Failure("MusicBrainz returned an unexpected release.")
        assignment = match_release(release, [r[eid] for r in editions])
        if assignment:
            media = release.get("media", [])
            complete = sum(d.get("track-count", len(d.get("tracks", []))) for d in media) == len(paths)
            if complete and all(idx == track["track"] - 1 for idx, track in assignment):
                ordered_albums.add(eid)
            reports.append({"id": eid, "title": release.get("title", ""),
                            "artist": artist(release.get("artist-credit", [])),
                            "year": (release.get("date") or "")[:4], "country": release.get("country") or "",
                            "tracks": [dict(track, path=paths[idx]) for idx, track in assignment]})
    reports.sort(key=lambda report: report["id"] not in ordered_albums)
    return {"status": "ok", "tracks": tracks, "releases": reports}


def main():
    parent = os.getppid()
    def watch_parent():
        while os.getppid() == parent:
            time.sleep(0.5)
        os.kill(os.getpid(), signal.SIGTERM)
    def cancel(*_):
        raise SystemExit(1)
    signal.signal(signal.SIGTERM, cancel)
    threading.Thread(target=watch_parent, daemon=True).start()
    try:
        reply = recognize(json.load(sys.stdin))
    except Failure as exc:
        reply = {"status": "error", "message": str(exc)}
    except OSError:
        reply = {"status": "error", "message": "Could not access a selected local file."}
    except (ValueError, KeyError, TypeError, AttributeError, OverflowError):
        reply = {"status": "error", "message": "Invalid request or unrecognized service response."}
    try:
        output = json.dumps(reply, ensure_ascii=False).encode("utf-8")
    except UnicodeEncodeError:
        output = b'{"status":"error","message":"Invalid Unicode in path or lookup response."}'
    sys.stdout.buffer.write(output + b"\n")


if __name__ == "__main__":
    main()
