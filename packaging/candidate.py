#!/usr/bin/env python3
"""Prepare an immutable input, build once on Haiku, or verify the returned ZIP."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import secrets
import struct
import subprocess
import sys
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
ADDONS = ("archive_extra", "inspect", "media", "tools", "net")
ARCH = "x86_64"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def encode(value):
    return (json.dumps(value, indent=2, sort_keys=True) + "\n").encode()


def one(pattern, text):
    values = re.findall(pattern, text, re.M)
    require(len(values) == 1, "Missing or duplicate field: " + pattern)
    return values[0]


def fields(text, key):
    block = one(r"^" + key + r"\s*\{([^}]*)\}", text)
    return sorted(line.strip() for line in block.splitlines()
                  if line.strip() and not line.lstrip().startswith("#"))


def metadata(read):
    version = one(r"^version (\S+)$", read("PackageInfo"))
    upstream, revision = version.split("-")
    require(re.fullmatch(r"\d+\.\d+\.\d+", upstream) and re.fullmatch("[1-9][0-9]*", revision)
            and one(r"^VERSION := (\S+)$", read("Makefile")) == upstream, "Version mismatch")
    major, middle, minor = upstream.split(".")
    resource = (f"major = {major}, middle = {middle}, minor = {minor}, "
                f'variety = B_APPV_ALPHA, internal = {revision}, short_info = "Listi {version} alpha"')
    require(resource in read("src/Listi.rdef"), "Wrong application version resource")
    api = one(r"^#define LISTI_PLUGIN_API_VERSION (\d+)u?$", read("include/listi/PluginApi.h"))
    require(one(r'^#define LISTI_BUILD_VERSION "([^"]+)"$', read("include/listi/BuildStamp.h"))
            == version, "Binary build version mismatch")
    packages = []
    for addon in ("", *ADDONS):
        name = "listi_" + addon if addon else "listi"
        info = read(f"plugins/{addon}/PackageInfo" if addon else "PackageInfo")
        for key, value in (("name", name), ("version", version), ("architecture", ARCH)):
            require(one("^" + key + r" (\S+)$", info) == value, name + ": wrong " + key)
        provides, requires = fields(info, "provides"), fields(info, "requires")
        require(name + " = " + upstream in provides, name + ": wrong provided version")
        pins = [s for s in requires if s.startswith("listi")]
        expected = [f"listi_build == {version}", f"listi_plugin_api == {api}"] if addon else []
        require(pins == expected, name + ": wrong core/API dependencies")
        if not addon:
            require([s for s in provides if s.startswith("listi_")] ==
                    [f"listi_build = {version}", f"listi_plugin_api = {api}"], "Wrong core provides")
        filename = f"{name if addon else 'Listi'}-{version}-{ARCH}.hpkg"
        packages.append(dict(name=name, filename=filename, requires=requires, provides=provides))
    return dict(version=version, channel="alpha", architecture=ARCH, plugin_api=int(api),
                packages=packages)


def source(data, commit, checksum, destination=None, originals=None):
    require(re.fullmatch("[0-9a-f]{40}", commit) and digest(data) == checksum,
            "Unverified source archive")
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:") as archive:
        require(archive.pax_headers.get("comment") == commit, "Source commit mismatch")
        files = {}
        for member in archive:
            path = PurePosixPath(member.name)
            require(not path.is_absolute() and ".." not in path.parts and
                    path.parts[0] not in ("build", "dist", ".git") and
                    not any(p.startswith("objects.") for p in path.parts) and
                    path.suffix not in (".hpkg", ".o") and (member.isdir() or member.isfile()),
                    "Unexpected source entry: " + member.name)
            if member.isdir():
                continue
            require(str(path) not in files, "Duplicate source entry")
            files[str(path)] = archive.extractfile(member).read()
            if originals is not None:
                originals[path] = digest(files[str(path)])
            if destination:
                target = destination / path
                target.parent.mkdir(parents=True, exist_ok=True)
                with target.open("xb") as output:
                    output.write(files[str(path)])
                target.chmod(member.mode & 0o777)
        require(f'archive_revision = "{commit}"' in files["ci/build-identity.py"].decode(),
                "Build identity not pinned")
        spec = metadata(lambda name: files[name].decode())
        spec.update(commit=commit, source_sha256=checksum)
        return spec


def check_sources(root, originals):
    for path, expected in originals.items():
        current = root / path
        require(current.is_file() and not current.is_symlink() and
                digest(current.read_bytes()) == expected, "Source changed: " + str(path))


def prepare(path):
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=ROOT)
    require(not git("status", "--porcelain"), "Commit changes before preparing a set")
    commit = git("rev-parse", "HEAD").decode().strip()
    data = git("archive", "--format=tar", commit, "--", ".", ":(exclude)testing/packages")
    checksum = digest(data)
    spec = source(data, commit, checksum)
    with path.open("xb") as output:
        output.write(data)
    require(digest(path.read_bytes()) == checksum, "Source write failed")
    print("SOURCE ONLY", spec["version"], commit, checksum, path)


def check_info(output, package, spec):
    def values(key):
        return sorted(re.findall(r"^\t" + key + r": (.*)$", output, re.M))
    for key, expected in (("name", package["name"]), ("version", spec["version"]),
                          ("architecture", spec["architecture"])):
        require(values(key) == [expected], package["filename"] + ": wrong " + key)
    for key in ("provides", "requires"):
        # Haiku prints resolvable expressions without spaces around operators.
        def normalized(items):
            return sorted(re.sub(r"\s*([<>=!]+)\s*", r"\1", s) for s in items)
        require(normalized(values(key)) == normalized(package[key]),
                package["filename"] + ": wrong " + key)


def payloads(name):
    if name == "listi":
        return {"apps/Listi": "listi", "bin/listi-paths": "listi-paths",
                "add-ons/Tracker/Open current folder in Listi": "Tracker",
                "lib/listi/RefreshFolderRegistration": "RefreshFolderRegistration"}
    require(name in {"listi_" + addon for addon in ADDONS}, "Unknown package")
    result = {"add-ons/Listi/" + name: name}
    if name == "listi_tools":
        result["lib/listi/ListiHistory"] = "ListiHistory"
    return result


def check_elf(image, role, version, run):
    # ELF64 little-endian, executable or shared image. A string appended
    # to an old image, outside its loadable segments, is not a build stamp.
    require(len(image) >= 64 and image[:7] == b"\x7fELF\x02\x01\x01", role + ": invalid ELF")
    kind, machine, revision, _, ph, sh, _, size, ps, pn, ss, sn, _ = struct.unpack_from(
        "<HHIQQQIHHHHHH", image, 16)
    require(kind in (2, 3) and machine == 62 and revision == 1 and size == 64,
            role + ": expected x86_64 ELF")
    require(ph >= 64 and ps == 56 and pn and ph + pn * ps <= len(image)
            and sh >= 64 and ss == 64 and sn and sh + sn * ss <= len(image),
            role + ": incomplete ELF tables")
    for offset in range(sh, sh + sn * ss, ss):
        _, section, _, _, start, length = struct.unpack_from("<IIQQQQ", image, offset)
        if section != 8:  # SHT_NOBITS has no file contents.
            require(start + length <= len(image), role + ": truncated section")
    stamp = f"ListiBinary/{role}/{version}/{run}\0".encode()
    loaded = executable = False
    for offset in range(ph, ph + pn * ps, ps):
        segment, flags, start, _, _, length, memory, _ = struct.unpack_from("<IIQQQQQQ", image, offset)
        require(start + length <= len(image), role + ": truncated segment")
        if segment == 1:
            require(length <= memory, role + ": invalid load segment")
            executable |= bool(flags & 1 and length)
            loaded |= bool(flags & 4 and image.find(stamp, start, start + length) >= 0)
    require(executable and loaded, role + ": missing code or mismatched build stamp")


def binary_hashes(root, name, identity):
    hashes = {}
    for item, role in payloads(name).items():
        path = root / item
        require(path.is_file() and not path.is_symlink(), item + ": missing binary")
        image = path.read_bytes()
        check_elf(image, role, identity["version"], identity["build_id"])
        if role == "listi":
            require(("Listi " + identity["version"] + "\nBuild: source ").encode() in image and
                    (identity["commit"] + " (source archive)").encode() in image,
                    "Core executable does not identify this source")
        hashes[item] = digest(image)
    return hashes


def record_stage(root, name, marker):
    identity = json.loads(marker.read_bytes())
    hashes = binary_hashes(root, name, identity)
    for path in root.rglob("*"):
        if path.is_symlink() or not path.is_file():
            continue
        with path.open("rb") as stream:
            if stream.read(4) == b"\x7fELF":
                require(path.relative_to(root).as_posix() in hashes, "Unexpected ELF: " + str(path))
    # Record independently of the HPKG, then compare the extracted bytes.
    with (marker.parent / (name + ".sha256.json")).open("xb") as output:
        output.write(encode(hashes))
    target = root / "data/listi/builds"
    target.mkdir(parents=True, exist_ok=True)
    with (target / (name + ".json")).open("xb") as output:
        output.write(encode(identity))


def read_package(path, package, spec, marker, scratch):
    before = path.read_bytes()
    check_info(subprocess.check_output(["package", "list", "-i", path], text=True), package, spec)
    name = package["name"]
    stamp = f"data/listi/builds/{name}.json"
    payload = payloads(name)
    target = scratch / name
    target.mkdir()
    subprocess.run(["package", "extract", "-C", target, path, stamp, *payload], check=True)
    require((target / stamp).read_bytes() == marker, name + ": mixed build")
    identity = json.loads(marker)
    hashes = binary_hashes(target, name, identity)
    require(encode(hashes) == (scratch / (name + ".sha256.json")).read_bytes(),
            name + ": binary changed during packaging")
    require(before == path.read_bytes(), name + ": package changed during inspection")
    return before


def bundle(spec, run, contents):
    expected = {p["filename"] for p in spec["packages"]}
    require(set(contents) == expected and all(contents.values()), "Incomplete or extra package set")
    require(len(set(map(digest, contents.values()))) == len(expected), "Repeated package bytes")
    require(re.fullmatch("[a-f0-9]{32}", run), "Invalid build ID")
    rows = [dict(p, sha256=digest(contents[p["filename"]]), size=len(contents[p["filename"]]))
            for p in spec["packages"]]
    return encode(dict(spec, build_id=run, packages=rows))


def verify(spec, data, checksum):
    require(digest(data) == checksum, "ZIP digest mismatch")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        names = ["manifest.json"] + [p["filename"] for p in spec["packages"]]
        require(sorted(archive.namelist()) == sorted(names), "Missing, duplicate or extra ZIP entry")
        raw = archive.read("manifest.json")
        contents = {name: archive.read(name) for name in names[1:]}
        expected = bundle(spec, json.loads(raw)["build_id"], contents)
        require(raw == expected, "Manifest does not match source or package bytes")
    return digest(raw)


def build(data, commit, checksum, work):
    require(sys.platform.startswith("haiku") and os.uname().machine == ARCH,
            "Native Haiku x86_64 required")
    work.mkdir()
    root = work / "source"
    originals = {}
    spec = source(data, commit, checksum, root, originals)
    require((root / "packaging/candidate.py").read_bytes() == Path(__file__).read_bytes(),
            "Use the builder from this revision")
    run = secrets.token_hex(16)
    marker = work / "build.json"
    (root / "build").mkdir()
    (root / "build/ListiSet.h").write_text(f'#define LISTI_SET_ID "{run}"\n')
    stamp = encode(dict(build_id=run, version=spec["version"], commit=commit, source_sha256=checksum))
    marker.write_bytes(stamp)
    environment = dict(os.environ, LISTI_SET_MARKER=str(marker))
    for key in ("MAKEFLAGS", "MFLAGS", "GNUMAKEFLAGS", "MAKEOVERRIDES", "MAKEFILES", "VPATH",
                "GIT_DIR", "GIT_WORK_TREE", "OBJ", "OBJ_DIR", "OUT", "CFLAGS", "CXXFLAGS",
                "CPPFLAGS", "LDFLAGS", "CC", "CXX", "LISTI_PLUGIN_DIR"):
        environment.pop(key, None)
    probe = work / "check-expat"
    for args in (["python3", "ci/check-plugin-boundary.py"],
                 ["g++", "-std=c++17", "packaging/CheckExpat.cpp", "-o", probe],
                 [probe], ["make", "check-catkeys"],
                 ["make", "package"]):
        subprocess.run(args, cwd=root, env=environment, check=True)
    header = (root / "build/ListiBuildIdentity.h").read_text()
    require(commit + " (source archive)" in header and spec["version"] in header, "Wrong build header")
    dist = root / "dist"
    require(not dist.is_symlink() and sorted(p.name for p in dist.iterdir()) == sorted(p["filename"] for p in spec["packages"]),
            "Unexpected dist contents")
    contents = {}
    for package in spec["packages"]:
        path = dist / package["filename"]
        require(path.is_file() and not path.is_symlink(), "Not a regular HPKG")
        contents[path.name] = read_package(path, package, spec, stamp, work)
    check_sources(root, originals)
    manifest = bundle(spec, run, contents)
    output = work / f"Listi-{spec['version']}-{ARCH}.zip"
    with zipfile.ZipFile(output, "x") as archive:
        archive.writestr("manifest.json", manifest)
        for name, content in contents.items():
            archive.writestr(name, content)
    result = output.read_bytes()
    require(verify(spec, result, digest(result)) == digest(manifest), "ZIP readback failed")
    print("VERIFIED", output, digest(result), "manifest", digest(manifest))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="mode", required=True)
    sub.add_parser("prepare").add_argument("source", type=Path)
    stage = sub.add_parser("record-stage")
    stage.add_argument("root", type=Path)
    stage.add_argument("name")
    stage.add_argument("marker", type=Path)
    for mode in ("build", "verify"):
        cmd = sub.add_parser(mode)
        cmd.add_argument("source", type=Path)
        cmd.add_argument("commit")
        cmd.add_argument("source_sha256")
        cmd.add_argument("target", type=Path)
        if mode == "verify":
            cmd.add_argument("zip_sha256")
    args = parser.parse_args()
    if args.mode == "prepare":
        prepare(args.source)
    elif args.mode == "record-stage":
        record_stage(args.root, args.name, args.marker)
    else:
        data = args.source.read_bytes()
        if args.mode == "build":
            build(data, args.commit, args.source_sha256, args.target.resolve())
        else:
            spec = source(data, args.commit, args.source_sha256)
            print("VERIFIED manifest", verify(spec, args.target.read_bytes(), args.zip_sha256))


if __name__ == "__main__":
    main()
