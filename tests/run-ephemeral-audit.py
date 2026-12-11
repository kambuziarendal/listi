#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run Listi's Haiku audit in a local throwaway overlay; never modify the base."""
import argparse
from contextlib import contextmanager
import hashlib
import platform
import re
import runpy
from pathlib import Path
import shlex
import socket
import subprocess
import tarfile
import sys
import tempfile
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, required=True,
                        help="quiescent Haiku image with native build tools and SSH enabled")
    parser.add_argument("--base-format", choices=("qcow2", "raw"), default="qcow2")
    parser.add_argument("--key", type=Path, required=True, help="private guest SSH identity")
    parser.add_argument("--user", default="user")
    parser.add_argument("--output", type=Path, required=True, help="new directory for audit evidence")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--qemu-img", default="qemu-img")
    parser.add_argument("--bios-dir", type=Path)
    parser.add_argument("--accel", choices=("kvm", "tcg", "hvf"), default="tcg")
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--provision-public-fixture", action="store_true",
                        help="install CI dependencies in the disposable public guest before auditing offline")
    parser.add_argument("--preflight", action="store_true", help="boot and verify an exported tree only")
    parser.add_argument("--qualify-package", action="store_true",
                        help="require the complete suite and test the exact newly installed HPKG")
    parser.add_argument("--extended-fixture", type=Path, metavar="DIRECTORY",
                        help="run opt-in local storage and network qualification; see docs/development/CI.md")
    parser.add_argument("tests", nargs="*", help="leave empty for the full native suite")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    if (args.qualify_package or args.extended_fixture) and (args.preflight or args.tests):
        parser.error("Package qualification requires the full suite.")
    if args.extended_fixture:
        args.qualify_package = True
    if args.qualify_package:
        if Path.cwd().resolve() != Path(__file__).resolve().parents[1]:
            parser.error("Run package qualification from this checkout's root.")
        if subprocess.check_output(["git", "status", "--porcelain"], text=True).strip():
            parser.error("Package qualification requires a clean checkout.")
    base = args.base.resolve(strict=True)
    key = args.key.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir()
    (output / "result.txt").write_text("incomplete\n")
    with tempfile.TemporaryDirectory(prefix="listi-native-") as temp:
        try:
            run(args, base, key, output, Path(temp))
        except Exception:
            (output / "result.txt").write_text("failed\n")
            raise
        mode = ("extended" if args.extended_fixture else "installed package" if args.qualify_package
                else "preflight" if args.preflight else "source audit")
        (output / "result.txt").write_text(f"passed: {mode} (exit 0)\n")


def run(args, base, key, output, scratch):
    overlay = scratch / "native.qcow2"
    archive = scratch / "source.tar"
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
    subprocess.run(["git", "archive", "--output", archive, revision], check=True)
    with archive.open("rb") as source:
        digest = hashlib.sha256()
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    qemu_version = subprocess.check_output([args.qemu, "--version"], text=True).splitlines()[0]
    (output / "source.txt").write_text(
        f"Exported commit: {revision}\nArchive SHA-256: {digest.hexdigest()}\n"
        f"Host: {platform.platform()}\nQEMU: {qemu_version}\n"
        f"Machine: pc; accel={args.accel}; RAM=2048 MiB; vCPUs={args.jobs}\n"
    )
    subprocess.run([args.qemu_img, "create", "-f", "qcow2", "-F", args.base_format,
                    "-b", base, overlay], check=True)
    if args.provision_public_fixture:
        with boot(args, key, overlay, output, scratch, provision=True) as (guest, ssh):
            script = Path(__file__).resolve().parents[1] / "ci/provision-haiku.sh"
            with script.open("rb") as source, (output / "provision.log").open("wb") as log:
                subprocess.run([*ssh, "bash -se"], stdin=source, stdout=log,
                               stderr=subprocess.STDOUT, check=True)
            # The SSH connection can drop during poweroff. Only continue once
            # QEMU itself exits cleanly, so the provisioned disk is quiescent.
            status = subprocess.run([*ssh, "sync && shutdown -q"], timeout=90)
            if status.returncode not in (0, 255) or guest.wait(timeout=90) != 0:
                raise RuntimeError("Provisioned guest did not power off cleanly.")
    with boot(args, key, overlay, output, scratch) as (_, ssh):
        audit(args, output, ssh, archive)


@contextmanager
def boot(args, key, overlay, output, scratch, provision=False):
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
    network = "user,id=n0" if provision else "user,id=n0,restrict=on"
    prefix = "provision-" if provision else ""
    command = [args.qemu, "-machine", f"pc,accel={args.accel}", "-m", "2048",
               "-smp", str(args.jobs), "-display", "none", "-monitor", "none",
               "-audiodev", "driver=none,id=audit-audio", "-device", "intel-hda",
               "-device", "hda-duplex,audiodev=audit-audio",
               "-drive", f"file={overlay},format=qcow2,if=ide",
               "-netdev", f"{network},hostfwd=tcp:127.0.0.1:{port}-:22",
               "-device", "e1000,netdev=n0,romfile=",
               "-serial", f"file:{output / (prefix + 'serial.log')}"]
    if args.bios_dir:
        command.extend(["-L", str(args.bios_dir.resolve(strict=True))])
    ssh = ["ssh", "-F", "/dev/null", "-o", "ForwardAgent=no", "-o", "BatchMode=yes", "-o", "IdentitiesOnly=yes",
           "-o", "StrictHostKeyChecking=accept-new", "-o", "ConnectTimeout=3",
           "-o", f"UserKnownHostsFile={scratch / 'known-hosts'}",
           "-i", str(key), "-p", str(port), f"{args.user}@127.0.0.1"]
    with (output / (prefix + "qemu.log")).open("wb") as qemu_log:
        guest = subprocess.Popen(command, stdout=qemu_log, stderr=qemu_log)
        try:
            ready(guest, ssh)
            yield guest, ssh
        finally:
            if guest.poll() is None:
                guest.terminate()
                try:
                    guest.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    guest.kill()
                    guest.wait()


def ready(guest, ssh):
    deadline = time.monotonic() + 120
    while time.monotonic() < deadline:
        if guest.poll() is not None:
            raise RuntimeError(f"QEMU exited during boot ({guest.returncode}); see qemu.log")
        try:
            status = subprocess.run([*ssh, "uname -s"], capture_output=True,
                                    text=True, timeout=5)
            if status.returncode == 0 and status.stdout.strip() == "Haiku":
                return
        except subprocess.TimeoutExpired:
            pass
        time.sleep(2)
    raise RuntimeError("Guest did not answer SSH as Haiku within two minutes.")


def guest_phase_command(command):
    # Native applications can leave descendants holding their output handles.
    # Only tail writes to SSH; the command and its descendants write to a file.
    wrapper = """phase_log=$(mktemp) || exit $?
phase_pid=
log_pid=
cleanup() {
    if [ -n "$phase_pid" ]; then
        kill "$phase_pid" 2>/dev/null || :
    fi
    if [ -n "$log_pid" ]; then
        kill "$log_pid" 2>/dev/null || :
    fi
    rm -f -- "$phase_log"
}
trap cleanup EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM

bash -c "$1" </dev/null >"$phase_log" 2>&1 &
phase_pid=$!
tail -n +1 -s 0.1 --pid="$phase_pid" -f -- "$phase_log" &
log_pid=$!

phase_status=0
wait "$phase_pid" || phase_status=$?
phase_pid=
log_status=0
wait "$log_pid" || log_status=$?
log_pid=
if [ "$phase_status" -ne 0 ]; then
    exit "$phase_status"
fi
exit "$log_status"
"""
    return shlex.join(["bash", "-c", wrapper, "listi-guest-phase", command])


def run_guest_phase(ssh, command, log_path, *, timeout=None):
    with log_path.open("wb") as log:
        subprocess.run([*ssh, guest_phase_command(command)], stdout=log,
                       stderr=subprocess.STDOUT, check=True, timeout=timeout)


def audit(args, output, ssh, archive):
    # Quote user-supplied test names for the remote shell. Makefile TESTS is
    # interpolated in a recipe, so admit only native fixture names here.
    if any(not re.fullmatch(r"[a-z0-9][a-z0-9-]*", name) for name in args.tests):
        raise ValueError("Invalid native test name.")
    unpack = "set -e; mkdir ~/listi-ephemeral; cd ~/listi-ephemeral; tar xf -"
    with archive.open("rb") as source, (output / "export.log").open("wb") as log:
        subprocess.run([*ssh, unpack], stdin=source, stdout=log,
                       stderr=subprocess.STDOUT, check=True)
    manifest = output / "source.sha256"
    with tarfile.open(archive) as tree, manifest.open("w") as hashes:
        for member in tree:
            if not member.isfile():
                continue
            digest = hashlib.sha256()
            with tree.extractfile(member) as blob:
                for block in iter(lambda: blob.read(1024 * 1024), b""):
                    digest.update(block)
            hashes.write(f"{digest.hexdigest()}  {member.name}\n")
    with manifest.open("rb") as hashes, (output / "verify.log").open("wb") as log:
        subprocess.run([*ssh, "cd ~/listi-ephemeral && sha256sum -c -"],
                       stdin=hashes, stdout=log, stderr=subprocess.STDOUT, check=True)
    remote = "set -e; cd ~/listi-ephemeral; uname -a"
    if args.qualify_package:
        image = archive.parent / "hardlinks.img"
        helper = Path(__file__).resolve().parents[1] / "ci/make-hardlink-image.py"
        subprocess.run([sys.executable, helper, image], check=True)
        with image.open("rb") as data:
            subprocess.run([*ssh, "set -eC; cd ~/listi-ephemeral; mkdir -p build; "
                                   "cat > build/qualification-links.img"], stdin=data, check=True)
        remote += '; export LISTI_QUALIFICATION_LINK_IMAGE="$PWD/build/qualification-links.img"'
        fat_image = archive.parent / "fat.img"
        with fat_image.open("xb") as data:
            data.truncate(64 * 1024 * 1024)
        subprocess.run(["mkfs.fat", "-F", "32", fat_image], check=True)
        with fat_image.open("rb") as data:
            subprocess.run([*ssh, "set -eC; cd ~/listi-ephemeral; cat > build/qualification-fat.img"],
                           stdin=data, check=True)
        remote += '; export LISTI_QUALIFICATION_FAT_IMAGE="$PWD/build/qualification-fat.img"'
    if not args.preflight:
        remote += ("; mkdir -p build; g++ ci/keep-audit-display.cpp -lbe -o build/keep-audit-display"
                   "; build/keep-audit-display")
        remote += "; " + shlex.join(["make", f"-j{args.jobs}", "audit",
                                     "TESTS=" + " ".join(args.tests)])
    run_guest_phase(ssh, remote, output / "audit.log")
    if not args.preflight:
        run_guest_phase(ssh, "set -eu; cd ~/listi-ephemeral; make check-catkeys",
                        output / "catkeys.log")

    if args.qualify_package:
        lines = (output / "audit.log").read_text().splitlines()
        required = runpy.run_path(str(Path(__file__).with_name("run-native-audit.py")))["REQUIRED"]
        receipts = runpy.run_path(str(Path(__file__).resolve().parents[1] / "ci/qualification_receipts.py"))
        receipts["validate_full_audit"](lines, required)
        package = """set -eu
cd ~/listi-ephemeral
mkdir -p build
g++ -std=c++17 tests/installed-folder-handler.cpp -lbe -o build/check-folder-handler
folder_preference=$(build/check-folder-handler)
make package
set -- dist/listi_archive_extra-*.hpkg
test "$#" -eq 1
extra=$PWD/$1
set -- dist/listi_inspect-*.hpkg
test "$#" -eq 1
inspect=$PWD/$1
set -- dist/Listi-*.hpkg
test "$#" -eq 1
pkgman install -R -y "$PWD/$1"
metadata=$(awk '$1 == "version" {print $2}' PackageInfo)
active=/boot/system/packages/listi-${metadata}-x86_64.hpkg
cmp "$1" "$active"
cmp src/objects.*-release/Listi /boot/system/apps/Listi
catattr -r META:FILE_TYPES /boot/system/data/mime_db/application/x-vnd.listi > /dev/null
build/check-folder-handler "$folder_preference"
docdir=/boot/system/documentation/packages/listi
for doc in LICENSE README.md CHANGELOG.md CONTRIBUTING.md; do
    cmp "$doc" "$docdir/$doc"
done
diff -r docs "$docdir/docs"
echo "Installed release and safety documentation matches source."
sha256sum "$1" "$active" /boot/system/apps/Listi
# The core alone, with the optional add-on, with an incompatible one and after removal.
probe=build/native-audit-tests/plugin-loader
addon=/boot/system/add-ons/Listi/listi_archive_extra
test ! -e $addon
$probe --installed absent
pkgman install -R -y "$extra"
cmp "$extra" /boot/system/packages/listi_archive_extra-${metadata}-x86_64.hpkg
test -e $addon
$probe --installed present
override=$HOME/config/non-packaged/add-ons/Listi
mkdir -p $override
cp build/native-audit-tests/plugins/future/listi_archive_extra $override/
$probe --installed incompatible
rm $override/listi_archive_extra
pkgman uninstall -y listi_archive_extra
test ! -e $addon
$probe --installed absent
documents=build/native-audit-tests/plugins/documents
addon=/boot/system/add-ons/Listi/listi_inspect
test ! -e $addon
$probe --installed-inspect absent $documents
pkgman install -R -y "$inspect"
cmp "$inspect" /boot/system/packages/listi_inspect-${metadata}-x86_64.hpkg
test -e $addon
$probe --installed-inspect present $documents
cp build/native-audit-tests/plugins/future/listi_inspect $override/
$probe --installed-inspect incompatible $documents
rm $override/listi_inspect
pkgman uninstall -y listi_inspect
test ! -e $addon
$probe --installed-inspect absent $documents
echo "TEST installed Listi --self-test"
/boot/system/apps/Listi --self-test
"""
        run_guest_phase(ssh, package, output / "installed.log")
        installed = (output / "installed.log").read_text().splitlines()
        for line, count in (("PASS installed absent: core works and names the missing package", 2),
                            ("PASS installed present: add-on loads and writes AR", 1),
                            ("PASS installed incompatible: rejected without a crash", 1),
                            ("PASS installed inspect absent: core names the missing package", 2),
                            ("PASS installed inspect present: add-on reads DOCX, XLSX and PPTX", 1),
                            ("PASS installed inspect incompatible: rejected without a crash", 1)):
            if installed.count(line) != count:
                raise RuntimeError(f"Installed plugin check missing: {line}")
        marker = "TEST installed Listi --self-test"
        if installed.count(marker) != 1:
            raise RuntimeError("Missing installed self-test start")
        receipts["validate_checks"](installed[installed.index(marker) + 1:])
        version = next(line.split()[1] for line in Path("PackageInfo").read_text().splitlines()
                       if line.startswith("version "))
        name = f"listi-{version}-x86_64.hpkg"
        guest_path = f"/boot/system/packages/{name}"
        with (output / name).open("wb") as package_file:
            subprocess.run([*ssh, "cat " + shlex.quote(guest_path)], stdout=package_file, check=True)
        digest = hashlib.sha256((output / name).read_bytes()).hexdigest()
        if f"{digest}  {guest_path}" not in installed:
            raise RuntimeError("Exported package differs from the installed artifact")
        run_guest_phase(ssh, "cd ~/listi-ephemeral && python3 -u tests/multiwindow-installed.py",
                        output / "installed-multiwindow.log", timeout=240)
        multiwindow = (output / "installed-multiwindow.log").read_text().splitlines()
        receipts["validate_installed_multiwindow"](multiwindow)
        selection_log = output / "installed-selection.log"
        run_guest_phase(ssh, "cd ~/listi-ephemeral && python3 -u tests/multiwindow-installed.py --selection-only",
                        selection_log, timeout=240)
        receipts["validate_installed_multiwindow"](selection_log.read_text().splitlines(), selection_only=True)
    if args.extended_fixture:
        # Host dependencies are opt-in. Nothing here uses a production service.
        helper = Path(__file__).resolve().parents[1] / "ci/run-extended.py"
        subprocess.run([sys.executable, helper, args.extended_fixture, output, *ssh], check=True)


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        print(f"Ephemeral audit failed: {error}", file=sys.stderr)
        raise SystemExit(error.returncode if error.returncode > 0 else 128 - error.returncode)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        raise SystemExit(f"Ephemeral audit failed: {error}") from error
