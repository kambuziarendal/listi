# SPDX-License-Identifier: MIT
import hashlib
import importlib.util
import io
import json
import os
import time
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import wave
from unittest.mock import MagicMock, patch
from urllib.error import HTTPError
from urllib.parse import parse_qs

HELPER = Path(__file__).resolve().parents[1] / "tools/listi-music-lookup.py"
spec = importlib.util.spec_from_file_location("music_lookup", HELPER)
music = importlib.util.module_from_spec(spec)
spec.loader.exec_module(music)


def mbid(n):
    return f"00000000-0000-0000-0000-{n:012x}"


class Lookup(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.paths = [str(Path(temp.name) / name) for name in ("β ;$.wav", "雪.wav")]
        for path in self.paths:
            Path(path).write_bytes(b"unchanged")
        self.request = {"paths": self.paths, "client": "dummy-local-only", "user": "dummy-user"}

    def test_album_candidates(self):
        calls = []
        def fetch(url, form=None):
            calls.append(url)
            if form:
                self.assertEqual(url, music.LOOKUP)
                self.assertEqual(set(form), {"client","user","duration","fingerprint","format","meta"})
                # First file has two candidates; second file requires recording 1.
                ids = [1, 2] if form["fingerprint"] == "synthetic0" else [1]
                return {"status":"ok", "results":[{"score":0.99, "recordings":[
                    {"id":mbid(i),"title":str(i),"artists":[{"name":"Björk"}],
                     "releasegroups":[{"releases":[{"id":mbid(n)} for n in (7,8,9)]}]}
                    for i in ids]}]}
            edition = next(n for n in (7,8,9) if mbid(n) in url)
            order = {7:[1,2,3],8:[2,1],9:[1]}[edition]
            return {"id":mbid(edition),"title":"Same title","date":"2007-12","country":"NO","artist-credit":[{"name":"Björk"}],
                    "media":[{"position":i,"tracks":[{"position":1,"title":f"{edition}:{rec}",
                             "recording":{"id":mbid(rec)}}]} for i,rec in enumerate(order,1)]}
        result = music.recognize(self.request,
                    lambda p:(123,"synthetic"+str(self.paths.index(p))),fetch)
        self.assertEqual([t["path"] for t in result["tracks"]], self.paths)
        self.assertEqual(result["tracks"][0]["matches"][0]["artist"], "Björk")
        self.assertEqual(len(calls),5)
        self.assertEqual([r["id"] for r in result["releases"]],[mbid(8),mbid(7)])
        for r,expected in zip(result["releases"], [self.paths, self.paths[::-1]]):
            self.assertEqual([t["track"] for t in r["tracks"]],[1,2])
            self.assertEqual([t["path"] for t in r["tracks"]],expected)
            self.assertEqual((r["year"],r["country"]),("2007","NO"))
            self.assertEqual({t["title"].split(":")[0] for t in r["tracks"]}, {"8" if expected == self.paths else "7"})
        self.assertTrue(all(Path(p).read_bytes()==b"unchanged" for p in self.paths))

    def test_no_match_and_untrusted_ids(self):
        result=music.recognize(self.request, lambda p:(10,"local"), lambda *a:{
            "status":"ok","results":[{"recordings":[{"id":"https://elsewhere.invalid"}]}]})
        self.assertEqual(result["releases"],[])
        self.assertTrue(all(not t["matches"] for t in result["tracks"]))

    def test_transport(self):
        service=music.Services()
        service.opener=MagicMock()
        service.opener.open.return_value.__enter__.return_value.read.return_value=b'{"status":"ok"}'
        with patch.object(music.time,"monotonic",return_value=100), patch.object(music.time,"sleep") as sleep:
            for url,form in [(music.LOOKUP,{"client":"dummy"} )]*2 + [(music.MB_RELEASE+mbid(3),None)]*2:
                service.request(url,form)
            self.assertEqual(sleep.call_args_list[1].args,(0.5,))
            self.assertAlmostEqual(sleep.call_args_list[3].args[0],1.05)
        req=service.opener.open.call_args_list[0].args[0]
        self.assertEqual(req.get_method(),"POST")
        self.assertNotIn("dummy",req.full_url)
        self.assertEqual(req.data,b"client=dummy")
        self.assertIsNone(music.NoRedirect().redirect_request(None,None,None,None,None,None))
        service.opener.open.side_effect=HTTPError(music.LOOKUP,403,"secret",{},None)
        with self.assertRaisesRegex(music.Failure,"HTTP 403"):
            service.request(music.LOOKUP,{"client":"dummy"})

    def test_optional_user_in_actual_post(self):
        for user in (None, "", "dummy+user&key"):
            request = dict(paths=self.paths[:1], client="dummy-client")
            if user is not None:
                request["user"] = user
            service = music.Services()
            service.opener = MagicMock()
            service.opener.open.return_value.__enter__.return_value.read.return_value = (
                b'{"status":"ok","results":[]}')
            music.recognize(request, lambda p: (30, "local"), service.request)
            req = service.opener.open.call_args.args[0]
            self.assertEqual((req.get_method(), req.full_url), ("POST", music.LOOKUP))
            fields = parse_qs(req.data.decode())
            self.assertEqual(fields["client"], ["dummy-client"])
            self.assertEqual(fields.get("user"), [user] if user else None)
            self.assertNotIn("dummy", str(req.headers))
            with self.assertRaises(music.Failure):
                service.request(music.MB_RELEASE + mbid(1), fields)
            service.opener.open.assert_called_once()

    def test_safe_service_guidance(self):
        for reason, hint in [("invalid user dummy-secret", "user key"),
                             ("rate limit dummy-secret", "Wait")]:
            with self.assertRaisesRegex(music.Failure, hint) as error:
                music.recognize(self.request, lambda p: (30, "local"),
                                lambda *a: {"status":"error","error":{"message":reason}})
            self.assertNotIn("dummy-secret", str(error.exception))

    def test_main_writes_literal_utf8(self):
        path = Path(self.paths[0]).with_name("🎼.wav")
        path.write_bytes(b"synthetic fixture")
        title = "Finale 𝄞"
        request = dict(self.request, paths=[str(path)])
        service_reply = {"status": "ok", "results": [{"recordings": [
            {"id": mbid(1), "title": title}]}]}
        output = io.BytesIO()
        with patch.object(music.sys, "stdin", io.StringIO(json.dumps(request))), \
             patch.object(music.sys, "stdout", io.TextIOWrapper(output, encoding="ascii")) as stream, \
             patch.object(music.threading, "Thread"), patch.object(music.signal, "signal"), \
             patch.object(music.subprocess, "Popen") as decoder, \
             patch.object(music.Services, "request", return_value=service_reply):
            decoder.return_value.communicate.return_value = (b'{"duration":30,"fingerprint":"local"}', None)
            decoder.return_value.returncode = 0
            music.main()
            raw = stream.buffer.getvalue()
        self.assertIn(str(path).encode("utf-8"), raw)
        self.assertIn(title.encode("utf-8"), raw)
        self.assertEqual(json.loads(raw)["tracks"][0]["matches"][0]["title"], title)

    def test_error_contract(self):
        request=dict(self.request,paths=["relative"])
        reply=subprocess.run([str(HELPER)],input=json.dumps(request),text=True,capture_output=True,check=True)
        self.assertEqual(json.loads(reply.stdout)["status"],"error")
        self.assertNotIn(request["client"],reply.stdout+reply.stderr)

    def test_cancel_stops_fpcalc(self):
        directory = Path(self.paths[0]).parent
        fake = directory / "fpcalc"
        fake.write_text("#!/bin/sh\necho $$ > child.pid\nexec sleep 30\n")
        fake.chmod(0o755)
        env = dict(os.environ, PATH=str(directory) + os.pathsep + os.environ["PATH"])
        with subprocess.Popen([str(HELPER)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              cwd=directory, env=env) as helper:
            try:
                helper.stdin.write(json.dumps(self.request).encode())
                helper.stdin.close()
                marker = directory / "child.pid"
                deadline = time.monotonic() + 5
                while not marker.exists() and time.monotonic() < deadline:
                    time.sleep(0.02)
                child = int(marker.read_text())
                helper.terminate()
                helper.wait(timeout=3)
                with self.assertRaises(ProcessLookupError):
                    os.kill(child, 0)
            finally:
                if helper.poll() is None:
                    helper.kill()

    @unittest.skipUnless(shutil.which("fpcalc"),"fpcalc unavailable")
    def test_real_synthetic_wav(self):
        path=self.paths[0]
        with wave.open(path,"wb") as wav:
            wav.setparams((1,2,11025,0,"NONE","not compressed"))
            wav.writeframes((b"\0\0"*55+b"\x00\x20"*55)*12531)
        before=hashlib.sha256(Path(path).read_bytes()).digest()
        duration,fp=music.fingerprint(path)
        self.assertGreaterEqual(duration,120)
        self.assertTrue(fp)
        self.assertEqual(before,hashlib.sha256(Path(path).read_bytes()).digest())


if __name__ == "__main__":
    unittest.main()
