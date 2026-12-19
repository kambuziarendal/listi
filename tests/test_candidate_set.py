"""Portable tests: synthetic package bytes only. No Haiku packaging or installation."""
import importlib.util
import io
import json
import struct
from pathlib import Path
from unittest import TestCase, main
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[1]
loader = importlib.util.spec_from_file_location("candidate", ROOT / "packaging/candidate.py")
candidate = importlib.util.module_from_spec(loader)
loader.loader.exec_module(candidate)


def read(path):
    return (ROOT / path).read_text()


def listing(spec, row):
    text = f"\tname: {row['name']}\n\tversion: {spec['version']}\n\tarchitecture: x86_64\n"
    for key in ("requires", "provides"):
        for value in row[key]:
            text += f"\t{key}: " + (value.replace(" ", "") if key == "requires" else value) + "\n"
    return text


class CandidateSet(TestCase):
    def setUp(self):
        self.spec = candidate.metadata(read)
        self.spec.update(commit="a" * 40, source_sha256="b" * 64)
        self.payload = {p["filename"]: p["name"].encode() for p in self.spec["packages"]}
        self.run = "c" * 32
        self.manifest = candidate.bundle(self.spec, self.run, self.payload)

    def archive(self, manifest, contents):
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as output:
            output.writestr("manifest.json", manifest)
            for name, data in contents:
                output.writestr(name, data)
        return buffer.getvalue()

    def test_six_exact_pins_and_metadata(self):
        self.assertEqual(len(self.payload), 6)
        for row in self.spec["packages"]:
            text = listing(self.spec, row)
            candidate.check_info(text, row, self.spec)
            for old, new in (("x86_64", "x86"), ("lib:libgcc_s", "lib:other"),
                             (self.spec["version"], "0.38.2-6731")):
                with self.assertRaises(ValueError):
                    candidate.check_info(text.replace(old, new), row, self.spec)
        for addon in candidate.ADDONS:
            path = f"plugins/{addon}/PackageInfo"
            for key in ("listi_build", "listi_plugin_api"):
                with self.subTest(addon=addon, key=key), self.assertRaises(ValueError):
                    candidate.metadata(lambda f: read(f).replace(key + " == ", key + " >= ")
                                       if f == path else read(f))

    def test_direct_runtime_capabilities(self):
        # A manifest copied from incomplete metadata would agree with the HPKG.
        # Check each consumer independently, before comparing the two.
        common = {"haiku >= r1~beta6", "lib:libstdc++", "lib:libgcc_s"}
        direct = {
            "listi": {"lib:libarchive >= 13", "lib:libcurl", "lib:libexpat",
                      "lib:libssh2", "lib:libsqlite3"},
            "listi_inspect": {"lib:libarchive >= 13", "lib:libexpat",
                              "cmd:mutool", "cmd:pdftoppm"},
            "listi_net": {"lib:libcrypto", "lib:libsmbclient"},
            "listi_media": set(), "listi_tools": set(), "listi_archive_extra": set(),
        }
        for row in self.spec["packages"]:
            with self.subTest(package=row["name"]):
                requirements = [s for s in row["requires"] if not s.startswith("listi_")]
                self.assertEqual(requirements, sorted(common | direct[row["name"]]))
                text = listing(self.spec, row)
                for item in direct[row["name"]]:
                    line = "\trequires: " + item.replace(" ", "") + "\n"
                    with self.assertRaises(ValueError):
                        candidate.check_info(text.replace(line, ""), row, self.spec)

    def test_archive_round_trip_and_rejection(self):
        rows = list(self.payload.items())
        data = self.archive(self.manifest, rows)
        self.assertEqual(candidate.verify(self.spec, data, candidate.digest(data)),
                         candidate.digest(self.manifest))
        with self.assertRaises(ValueError):
            candidate.verify(self.spec, data, "0" * 64)
        with self.assertRaises(zipfile.BadZipFile):
            candidate.verify(self.spec, data[:-32], candidate.digest(data[:-32]))
        for bad in (rows[1:], rows + [("old.hpkg", b"old")],
                    rows[:-1] + [(rows[-1][0], b"other build")]):
            data = self.archive(self.manifest, bad)
            with self.assertRaises(ValueError):
                candidate.verify(self.spec, data, candidate.digest(data))
        with self.assertWarns(UserWarning):
            data = self.archive(self.manifest, rows + rows[:1])
        with self.assertRaises(ValueError):
            candidate.verify(self.spec, data, candidate.digest(data))
        for key in ("commit", "architecture", "plugin_api", "version", "source_sha256"):
            changed = json.loads(self.manifest)
            changed[key] = "other"
            data = self.archive(candidate.encode(changed), rows)
            with self.assertRaises(ValueError):
                candidate.verify(self.spec, data, candidate.digest(data))

    def test_partial_and_repeated_input(self):
        rows = list(self.payload.items())
        for bad in (dict(rows[1:]), dict(rows, old=b"stale"),
                    dict(rows, **{rows[1][0]: rows[0][1]})):
            with self.assertRaises(ValueError):
                candidate.bundle(self.spec, self.run, bad)

    def image(self, role, run=None):
        version = self.spec["version"]
        payload = f"ListiBinary/{role}/{version}/{run or self.run}\0".encode()
        if role == "listi":
            payload += (f"Listi {version}\nBuild: source 123, "
                        f"{self.spec['commit']} (source archive)").encode()
        length = 120 + len(payload)
        return (struct.pack("<16sHHIQQQIHHHHHH", b"\x7fELF\x02\x01\x01", 3, 62, 1, 0, 64,
                            length, 0, 64, 56, 1, 64, 1, 0)
                + struct.pack("<IIQQQQQQ", 1, 5, 0, 0, 0, length, length, 4096)
                + payload + bytes(64))

    def test_each_binary_with_current_package_marker(self):
        identity = dict(version=self.spec["version"], commit=self.spec["commit"], build_id=self.run)
        marker = candidate.encode(identity)
        checked = []
        for row in self.spec["packages"]:
            entries = candidate.payloads(row["name"])
            images = {item: self.image(role) for item, role in entries.items()}
            ledger = candidate.encode({item: candidate.digest(data) for item, data in images.items()})

            def inspect(payload, stamp=marker, record=ledger, last=b"one"):
                reads = [b"one", stamp, *payload.values(), record, last]
                with patch.object(candidate.subprocess, "check_output", return_value=listing(self.spec, row)), \
                        patch.object(candidate.subprocess, "run"), patch.object(Path, "mkdir"), \
                        patch.object(Path, "is_file", return_value=True), \
                        patch.object(Path, "is_symlink", return_value=False), \
                        patch.object(Path, "read_bytes", side_effect=reads):
                    return candidate.read_package(Path("pkg"), row, self.spec, marker, Path("scratch"))

            self.assertEqual(inspect(images), b"one")
            for options in (dict(stamp=b"old"), dict(record=b"changed"), dict(last=b"two")):
                with self.assertRaises(ValueError):
                    inspect(images, **options)
            for item, role in entries.items():
                checked.append(role)
                image = images[item]
                old = self.image(role, "d" * 32)
                for bad in (old, old + image, image[:18] + b"\xb7\x00" + image[20:],
                            image[:4], image[:80], image[:-1], self.image("other")):
                    with self.subTest(role=role), self.assertRaises(ValueError):
                        inspect({**images, item: bad})
        self.assertEqual(len(set(checked)), 10)

    def test_source_readback(self):
        original = {Path("PackageInfo"): candidate.digest(read("PackageInfo").encode())}
        candidate.check_sources(ROOT, original)
        with patch.object(Path, "read_bytes", return_value=b"other revision"), self.assertRaises(ValueError):
            candidate.check_sources(ROOT, original)

    def test_existing_work_directory_never_reused(self):
        with patch.object(candidate.sys, "platform", "haiku1"), \
                patch.object(candidate.os, "uname") as system, \
                patch.object(candidate.subprocess, "run") as run:
            system.return_value.machine = "x86_64"
            with self.assertRaises(FileExistsError):
                candidate.build(b"", "", "", ROOT)
            run.assert_not_called()


if __name__ == "__main__":
    main()
