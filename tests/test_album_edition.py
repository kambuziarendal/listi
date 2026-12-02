# SPDX-License-Identifier: MIT
"""Offline release+CAA protocol tests; no network connection or music files."""
import importlib.util
import io
from pathlib import Path
import unittest
from unittest.mock import patch
from urllib.error import HTTPError
from urllib.request import Request

HELPER = Path(__file__).resolve().parents[1] / "tools/listi-album-edition.py"
spec = importlib.util.spec_from_file_location("album_edition", HELPER)
edition = importlib.util.module_from_spec(spec)
spec.loader.exec_module(edition)


def uuid(n):
    return f"00000000-0000-4000-8000-{n:012x}"


def medium(disc, *ids):
    return {"position": disc, "track-count": len(ids), "tracks": [
        {"id": uuid(track_id), "title": f"Æon {track_id}", "position": i}
        for i, track_id in enumerate(ids, 1)]}


class Response(io.BytesIO):
    status = 200


class EditionTest(unittest.TestCase):
    def test_two_editions_and_opt_in_front_art(self):
        calls = []

        def fetch(release, cover):
            calls.append((release, cover))
            if cover:
                return release.encode()
            # Out-of-order media must not change the per-disc reference order.
            discs = [medium(2, 4), medium(1, 2, 3)] if release == uuid(1) else [medium(1, 8)]
            return {"id": release, "title": "Same name", "media": discs}

        first = edition.lookup({"release_id": uuid(1), "cover": False}, fetch)
        self.assertEqual(calls, [(uuid(1), False)])
        self.assertTrue(first["complete"])
        self.assertEqual([(t["disc"], t["position"]) for t in first["tracks"]], [(1, 1), (1, 2), (2, 1)])
        self.assertEqual(first["cover_hex"], "")
        for release in (uuid(1), uuid(5)):
            result = edition.lookup({"release_id": release, "cover": True}, fetch)
            self.assertEqual(result["release_id"], release)
            self.assertEqual(bytes.fromhex(result["cover_hex"]), release.encode())
            self.assertEqual(calls[-2:], [(release, False), (release, True)])
        self.assertEqual([t["id"] for t in result["tracks"]], [uuid(8)])

    def test_only_a_complete_consistent_list_is_comparable(self):
        for update in ({"track-count": 3}, {"track-count": True}, {"track-offset": 1},
                       {"pregap": {"id": uuid(42)}}, {"position": 2},
                       {"data-tracks": [{"position": 3}]}, {"tracks": []}):
            row = dict(medium(1, 2, 3), **update)
            with self.subTest(update=update), self.assertRaises(edition.Unavailable):
                edition.track_list(uuid(1), {"id": uuid(1), "media": [row]})
        for row in ({"id": uuid(2)}, {"id": None}, {"position": 1}, {"title": ""}):
            disc = medium(1, 2, 3)
            disc["tracks"][1].update(row)
            with self.subTest(row=row), self.assertRaises(edition.Unavailable):
                edition.track_list(uuid(1), {"id": uuid(1), "media": [disc]})
        for bad in ({"id": uuid(2)}, {"medium-count": 2}, {"media": None}):
            data = dict({"id": uuid(1), "media": [medium(1, 2)]}, **bad)
            with self.assertRaises(edition.Unavailable):
                edition.track_list(uuid(1), data)

    def test_single_line_titles_preserve_typographic_spaces(self):
        disc = medium(1, 2)
        query = {"release_id": uuid(1), "cover": False}
        def fetch(release, _art):
            return {"id": release, "media": [disc]}

        for title in ("Symphonie n° 5", "Symphonie n°\u00a05", "Symphonie n°\u202f5",
                      "第一楽章\u3000アレグロ"):
            with self.subTest(title=title):
                disc["tracks"][0]["title"] = title
                result = edition.lookup(query, fetch)
                self.assertTrue(result["complete"])
                self.assertEqual(result["tracks"][0]["title"], title)
        for title in ("\u00a0\u202f\u3000", "A\nB", "A\rB", "A\tB", "A\x00B", "A\u0085B",
                      "A\u2028B", "A\u2029B", "A\u202eB"):
            with self.subTest(title=title):
                disc["tracks"][0]["title"] = title
                result = edition.lookup(query, fetch)
                self.assertFalse(result["complete"])
                self.assertEqual(result["tracks"], [])

    def test_outcomes_are_independent(self):
        document = {"id": uuid(1), "media": [medium(1, 2)]}
        for only_cover in (True, False):
            def fetch(release, art):
                if art == only_cover:
                    return b"front" if art else document
                raise edition.Unavailable("not available")
            result = edition.lookup({"release_id": uuid(1), "cover": True}, fetch)
            self.assertEqual(result["complete"], not only_cover)
            self.assertEqual(bool(result["tracks"]), not only_cover)
            self.assertEqual(bool(result["cover_hex"]), only_cover)

    def test_endpoints_http_failure_and_bounds(self):
        urls = []

        def open_response(req, timeout):
            urls.append(req.full_url)
            self.assertIn("Listi/", req.get_header("User-agent"))
            return Response(b"image" if "/front-250" in req.full_url else b'{"id":"ok"}')

        with patch.object(edition, "build_opener") as factory:
            factory.return_value.open.side_effect = open_response
            self.assertEqual(edition.request(uuid(1), False), {"id": "ok"})
            self.assertEqual(edition.request(uuid(1), True), b"image")
            self.assertEqual(urls, [edition.MB + uuid(1) + "?inc=recordings&fmt=json",
                                    edition.CAA + uuid(1) + "/front-250"])
            factory.return_value.open.side_effect = HTTPError(urls[1], 404, "", {}, None)
            with self.assertRaisesRegex(edition.Unavailable, "No front cover"):
                edition.request(uuid(1), True)
            factory.return_value.open.side_effect = lambda *_a, **_k: Response(b"x" * (edition.MAX_PICTURE + 1))
            with self.assertRaisesRegex(edition.Unavailable, "size"):
                edition.request(uuid(1), True)

    def test_redirects_stay_with_the_requested_release(self):
        release = uuid(1)
        req = Request(edition.CAA + release + "/front-250")
        handler = edition.ArtRedirect(release, True)

        def redirect(url):
            return handler.redirect_request(req, None, 307, "Redirect", {}, url)

        image = f"https://archive.org/download/mbid-{release}/cover.jpg"
        self.assertEqual(redirect(image).full_url, image)
        self.assertEqual(redirect(image.replace("https:", "http:")).full_url, image)
        for wrong in (image.replace("archive.org", "archive.org:80"), image.replace(release, uuid(2)),
                      image.replace("archive.org", "example.org"),
                      image.replace("archive.org", "user@archive.org")):
            with self.assertRaises(edition.Unavailable):
                redirect(wrong)
        with self.assertRaises(edition.Unavailable):
            edition.ArtRedirect(release, False).redirect_request(req, None, 307, "", {}, image)

    def test_malformed_request_cannot_select_an_endpoint(self):
        def unexpected(*_):
            self.fail("queried a service")
        for value in ("https://example.org", "", uuid(1) + "/../x"):
            with self.assertRaises(ValueError):
                edition.lookup({"release_id": value, "cover": True}, unexpected)
        with self.assertRaises(ValueError):
            edition.lookup({"release_id": uuid(1), "cover": "yes"}, unexpected)


if __name__ == "__main__":
    unittest.main()
