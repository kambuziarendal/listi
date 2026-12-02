#!/usr/bin/env python3
"""Run the compiled ftp-upload.cpp probe against disposable FTP and implicit FTPS servers."""
import argparse
import concurrent.futures
import hashlib
import logging
import os
from pathlib import Path
import subprocess
import tempfile
import threading
from urllib.parse import unquote, urlsplit

from pyftpdlib.authorizers import DummyAuthorizer
from pyftpdlib.handlers import FTPHandler, TLS_FTPHandler
from pyftpdlib.ioloop import IOLoop
from pyftpdlib.servers import FTPServer


def run_suite(client, directory, cert, key, tls):
    share = directory / ("secure" if tls else "plain")
    share.mkdir()
    account = DummyAuthorizer()
    account.add_user("listitest", "fixture-only", str(share), perm="elradfmwMT")
    commands = []
    fixture = {"mode": ""}
    base = TLS_FTPHandler if tls else FTPHandler

    class Handler(base):
        authorizer = account

        def handle(self):
            if tls:
                self.secure_connection(self.ssl_context)
            else:
                super().handle()

        def handle_ssl_established(self):
            # Implicit TLS: greet on the protected control channel.
            FTPHandler.handle(self)

        def pre_process_command(self, line, cmd, arg):
            if cmd in {"STOR", "STOU", "APPE", "MKD", "DELE", "RNFR", "RNTO"}:
                commands.append(cmd)
            return super().pre_process_command(line, cmd, arg)

        def ftp_STOU(self, line):
            mode = fixture["mode"]
            if mode == "unsupported":
                self.respond("502 Unique uploads unavailable.")
                return
            if mode == "bare" and line:
                self.respond("501 Use STOU without a name.")
                return
            return super().ftp_STOU(line)

        def respond(self, response, *args, **kwargs):
            if response.startswith(("125 FILE: ", "150 FILE: ")):
                if fixture["mode"] == "unreported":
                    response = response[:4] + "Opening data connection."
                elif fixture["mode"] == "absolute":
                    response = response[:10] + self.fs.cwd + "/" + response[10:]
            return super().respond(response, *args, **kwargs)

        def on_file_received(self, path):
            if fixture["mode"] == "arrival":
                (Path(path).parent / source.name).write_bytes(b"concurrent file")
            if fixture["mode"] == "changed":
                Path(path).write_bytes(b"!" + payload[1:])

    if tls:
        Handler.certfile, Handler.keyfile = str(cert), str(key)
        Handler.tls_control_required = Handler.tls_data_required = True
    loop = IOLoop()
    server = FTPServer(("127.0.0.1", 0), Handler, ioloop=loop)
    thread = threading.Thread(target=server.serve_forever,
                              kwargs={"timeout": 0.02, "handle_exit": False}, daemon=True)
    thread.start()
    scheme = "ftps" if tls else "ftp"
    url = f"{scheme}://127.0.0.1:{server.socket.getsockname()[1]}/"
    payload = bytes(range(256)) * 8192
    source = directory / "Grønn note 01.bin"
    source.write_bytes(payload)
    folder = share / "album"
    folder.mkdir()

    def drive(choice="unique", host=url, trusted=True):
        env = dict(os.environ)
        for option in ("SSL_CERT_FILE", "SSL_CERT_DIR", "CURL_CA_BUNDLE"):
            env.pop(option, None)
        if trusted:
            env.update(SSL_CERT_FILE=str(cert), SSL_CERT_DIR=str(cert.parent / "trust"), CURL_CA_BUNDLE=str(cert))
        process = subprocess.run([str(client), choice, host + "album", str(source)],
                                 env=env, capture_output=True, text=True, check=True, timeout=40)
        return dict(line.split(" ", 1) for line in process.stdout.splitlines() if " " in line)

    def run(mode, choice="unique", occupied=False, succeeds=False):
        fixture["mode"] = mode
        commands.clear()
        for path in folder.iterdir():
            path.unlink()  # Only this test's temporary directory.
        target = folder / source.name
        if occupied:
            target.write_bytes(b"existing file")
        report = drive(choice)
        assert source.read_bytes() == payload
        assert not ({"STOR", "APPE", "MKD", "DELE", "RNFR", "RNTO"} & set(commands)), commands
        assert report.get("COMPLETED") == ("1" if succeeds else "0"), (mode, report, commands)
        if succeeds:
            assert report["DONE"] == report["RECEIPT"]
            parts = urlsplit(report["DONE"])
            assert report["DONE"].startswith(url + "album/")
            actual = folder / unquote(parts.path).split("/")[-1]
            assert report["SHA256"] == hashlib.sha256(payload).hexdigest()
            assert report["BYTES"] == str(len(payload)) and actual.read_bytes() == payload
            assert actual.name != source.name
        else:
            assert "DONE" not in report, report
        if occupied:
            assert target.read_bytes() == b"existing file"
        if mode == "occupied":
            assert not commands and len(list(folder.iterdir())) == 1
        if mode == "arrival":
            assert target.read_bytes() == b"concurrent file" and "RNTO" not in commands
        if mode == "cancel":
            assert report["CANCELLED"] == "1" and "INSPECT" in report and not target.exists()
        if mode in ("unsupported", "unreported"):
            assert not any(p.stat().st_size for p in folder.iterdir())
        if mode == "changed":
            assert "INSPECT" in report and not target.exists()
        print(f"PASS {scheme} {mode}", flush=True)

    try:
        if tls:
            assert drive(trusted=False)["COMPLETED"] == "0" and not commands
            print("PASS ftps untrusted certificate rejects upload before writing", flush=True)
        run("unique", occupied=True, succeeds=True)
        run("ordinary", succeeds=True)
        run("occupied", "replace", occupied=True)
        run("arrival", succeeds=True)
        run("bare", succeeds=True)
        run("absolute", succeeds=True)
        run("unsupported")
        run("unreported")
        run("changed")
        run("cancel", "cancel")
        for path in folder.iterdir():
            path.unlink()
        fixture["mode"] = "concurrent"
        commands.clear()
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            reports = list(pool.map(lambda _: drive(), range(2)))
        names = {r["DONE"] for r in reports}
        assert len(names) == 2 and not (folder / source.name).exists()
        assert all(p.read_bytes() == payload for p in folder.iterdir())
        assert set(commands) == {"STOU"}
        print(f"PASS {scheme} two simultaneous unique uploads retain both copies", flush=True)
        payload = b""
        source.write_bytes(payload)
        run("empty", occupied=True, succeeds=True)
    finally:
        server.close_all()
        thread.join(2)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client", type=Path)
    args = parser.parse_args()
    logging.getLogger("pyftpdlib").setLevel(logging.ERROR)
    with tempfile.TemporaryDirectory(prefix="listi-ftp-upload-") as tmp:
        root = Path(tmp)
        cert, key = root / "fixture.crt", root / "fixture.key"
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1",
                        "-out", str(cert), "-keyout", str(key)], check=True, capture_output=True)
        trust = root / "trust"
        trust.mkdir()
        (trust / "test.pem").write_bytes(cert.read_bytes())
        subprocess.run(["openssl", "rehash", str(trust)], check=True)
        for tls in (False, True):
            run_suite(args.client.resolve(), root, cert, key, tls)


if __name__ == "__main__":
    main()
