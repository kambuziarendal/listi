#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Read MusicBrainz release tracks and, only on request, the release's front art."""
from http.client import HTTPException
import json
import re
import signal
import sys
import unicodedata
from urllib.error import HTTPError, URLError
from urllib.parse import urlsplit
from urllib.request import HTTPRedirectHandler, ProxyHandler, Request, build_opener

MB = "https://musicbrainz.org/ws/2/release/"
CAA = "https://coverartarchive.org/release/"
MBID = re.compile(r"[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}")
MAX_PICTURE = 1024 * 1024
MAX_TRACKS = 2048


class Unavailable(Exception):
    pass


def identifier(value):
    if isinstance(value, str) and MBID.fullmatch(value.lower()):
        return value.lower()
    return ""


class ArtRedirect(HTTPRedirectHandler):
    """CAA can serve a specific release's image through the Internet Archive."""
    def __init__(self, release, art):
        self.release = release
        self.art = art

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        url = urlsplit(newurl)
        # Some archive redirects advertise the legacy http spelling. Upgrade
        # a permitted destination before issuing a request; never fetch HTTP.
        if url.scheme == "http" and url.port is None:
            url = url._replace(scheme="https")
            newurl = url.geturl()
        if (not self.art or url.scheme != "https" or url.username is not None
                or url.password is not None or url.port not in (None, 443)):
            raise Unavailable("Unexpected service redirect.")
        host = url.hostname or ""
        if host == "coverartarchive.org":
            allowed = url.path.startswith(f"/release/{self.release}/")
        else:
            allowed = (host == "archive.org" or host.endswith(".archive.org")) and (
                f"/mbid-{self.release}/" in url.path)
        if not allowed:
            raise Unavailable("Unexpected cover art redirect.")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def request(release, art):
    service = "Cover Art Archive" if art else "MusicBrainz"
    url = (CAA + release + "/front-250" if art else
           MB + release + "?inc=recordings&fmt=json")
    opener = build_opener(ProxyHandler({}), ArtRedirect(release, art))
    req = Request(url, headers={
        "User-Agent": "Listi/0.38 (https://github.com/kambuziarendal/listi)",
        "Accept": "image/*" if art else "application/json",
    })
    limit = MAX_PICTURE if art else 6 * 1024 * 1024

    def expired(*_):
        raise Unavailable(service + " lookup timed out.")

    # Socket timeouts alone do not bound a slow trickle or DNS resolution.
    old = signal.signal(signal.SIGALRM, expired)
    signal.alarm(20)
    try:
        with opener.open(req, timeout=12) as response:
            if response.status != 200:
                raise Unavailable(service + " returned an incomplete response.")
            data = response.read(limit + 1)
        if len(data) > limit:
            raise Unavailable(service + " response exceeded the size limit.")
        if art:
            if not data:
                raise Unavailable("Cover Art Archive returned an empty image.")
            return data
        return json.loads(data)
    except HTTPError as error:
        if error.code == 404:
            raise Unavailable("No front cover available for this release." if art
                              else "MusicBrainz did not find this release.") from None
        if error.code in (429, 503):
            raise Unavailable(service + " is busy. Try again later.") from None
        raise Unavailable(f"{service} returned HTTP {error.code}.") from None
    except (ValueError, OSError, URLError, HTTPException, RecursionError):
        raise Unavailable(service + " response unavailable or invalid.") from None
    finally:
        signal.alarm(0)
        signal.signal(signal.SIGALRM, old)


def track_list(release, document):
    incomplete = "Incomplete MusicBrainz track list; missing tracks cannot be confirmed."
    if not isinstance(document, dict) or identifier(document.get("id")) != release:
        raise Unavailable("MusicBrainz returned a different or unidentified release.")
    media = document.get("media")
    if not isinstance(media, list) or not media or len(media) > MAX_TRACKS:
        raise Unavailable(incomplete)
    for field in ("medium-count", "media-count"):
        if field in document and (type(document[field]) is not int or document[field] != len(media)):
            raise Unavailable(incomplete)
    tracks = []
    ids = set()
    discs = set()
    for medium in media:
        if not isinstance(medium, dict):
            raise Unavailable(incomplete)
        disc, rows, count = (medium.get(k) for k in ("position", "tracks", "track-count"))
        # Do not claim to have covered bonus data or pregap tracks if present.
        if (type(disc) is not int or not 1 <= disc <= len(media) or disc in discs
                or not isinstance(rows, list) or not rows or type(count) is not int
                or count != len(rows) or len(tracks) + count > MAX_TRACKS
                or medium.get("track-offset", 0) != 0 or medium.get("pregap")
                or medium.get("data-tracks")):
            raise Unavailable(incomplete)
        discs.add(disc)
        positions = set()
        for row in rows:
            if not isinstance(row, dict):
                raise Unavailable(incomplete)
            track_id = identifier(row.get("id"))  # Release track MBID, not recording MBID.
            title, position = row.get("title"), row.get("position")
            if (not track_id or track_id in ids or not isinstance(title, str) or not title.strip()
                    or any(not c.isprintable() and unicodedata.category(c) != "Zs" for c in title)
                    or len(title.encode("utf-8")) > 512
                    or type(position) is not int
                    or not 1 <= position <= count or position in positions):
                raise Unavailable(incomplete)
            tracks.append({"id": track_id, "title": title, "disc": disc, "position": position})
            ids.add(track_id)
            positions.add(position)
    tracks.sort(key=lambda t: (t["disc"], t["position"]))
    return tracks


def lookup(query, fetch=request):
    release = identifier(query.get("release_id"))
    cover = query.get("cover")
    if not release or type(cover) is not bool:
        raise ValueError("Expected an exact release MBID and a cover choice.")
    result = {"release_id": release, "complete": False, "tracks": [], "cover_hex": "",
              "list_status": "", "cover_status": ""}
    try:
        result["tracks"] = track_list(release, fetch(release, False))
        result["complete"] = True
        result["list_status"] = "MusicBrainz track list for this release."
    except Unavailable as problem:
        result["list_status"] = str(problem)
    if cover:
        try:
            result["cover_hex"] = fetch(release, True).hex()
            result["cover_status"] = "Cover Art Archive front cover for this release."
        except Unavailable as problem:
            result["cover_status"] = str(problem)
    return result


if __name__ == "__main__":
    try:
        data = json.loads(sys.stdin.buffer.read(1025))
        result = lookup(data)
        sys.stdout.buffer.write(json.dumps(result, ensure_ascii=False).encode("utf-8"))
    except (ValueError, AttributeError, TypeError):
        sys.exit(1)
