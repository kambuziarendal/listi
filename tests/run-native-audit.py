#!/usr/bin/env python3
"""Link native regression cases against the current Haiku build and run them."""
from pathlib import Path
import errno
import hashlib
import io
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile


ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
OUTPUT = ROOT / "build/native-audit-tests"
PLUGIN = ROOT / "plugins/archive_extra"
INSPECT = ROOT / "plugins/inspect"
MEDIA = ROOT / "plugins/media"
NET = ROOT / "plugins/net"
TOOLS = ROOT / "plugins/tools"
# Unit tests of the add-on's writers, linked without the plugin boundary.
WRITER_CASES = ("ar-writer", "arj-writer", "cab-writer", "lha-writer", "rar-store")
# Standalone C++17 tests of production queue/space headers; no UI objects or
# SettingsPath wrapper. Three need writable fixture directories at runtime.
QUEUE_CASES = """
background-copy-close deferred-reconnect-queue destination-resource-queue
live-volume-jobs new-bfs-copy-space operation-queue-priority
""".split()
REQUIRED = """
file-operation-faults fat-move-choice publication-receipt mounted-transfer-io scanner-media-loss trash-metadata directory-finalization copy-crash-recovery bfs-new-copy-exclusive bfs-replace-staging worker-lifecycle virtual-operation-faults archive-read-scope
operation-queue file-history subtitle-providers subtitle-download-window copy-destination-rate media-folder-hints media-folder-kind photo-calendar selection-quick-view copy-check-window copy-receipt copy-report-history job-error-activity removable-copy disk-actions archive-move-scaling directory-delivery terminal-delivery search-filters
archive-replacement archive-local-move-faults archive-local-move archive-copy-inputs archive-panel-version tar-edit-ownership tar-move-ownership same-file-type folder-compare compare-selected-copy duplicate-review checksum-manifest-core file-parts-core
archive-editor-faults archive-editor archive-move-faults archive-move
archive-folder-operations transfer-races transfer-preflight archive-ambiguity archive-metadata archive-volumes
sevenzip-backend archive-passwords archive-jobs ar-writer arj-writer rar-store
cab-writer lha-writer plugin-loader preferences-state stored-collection-faults message-store-faults recovery-inventory main-window-routing working-windows working-set-selection folder-tabs application-services settings-window
workspace-layout workspace-editor selection-action miller-columns navigation-history selection-model type-to-select commander-keys shortcut-hints
pane-filter pane-search-list pane-rejected-reveal-refresh file-list-export selection-summary selection-sort saved-places saved-searches saved-navigation-controller content-search-index content-search-index-bfs file-search offline-catalog
live-search query-builder search-history path-list path-list-menu search-results-view flat-view file-clipboard clipboard-text-file file-drop image-convert text-convert
inspector-content inspector-document inspector-editor inspector-photo
terminal-session terminal-dock bulk-rename bulk-rename-music bulk-rename-window rename-date-window rename-reference-review shelf shelf-collections
shelf-collections-window named-entry file-properties file-comment attribute-columns
attribute-columns-ui media-organizer board-status-details board-status-names album-model album-edition spoken-library srt folder-playback spoken-playback-seek recording-match music-columns music-tags music-recognition-store music-recognition-worker music-recognition-window music-attribute-write music-attribute-write-ui folder-size folder-peek adaptive-scroll properties-faults attribute-copy job-snapshot icon-cache
audit-io theme-text connection-defaults ssh-key-format folder-history folder-history-retention folder-history-window
""".split() + QUEUE_CASES

WRAPS = {
    "content-search-index-bfs": ["_ZN5Listi18ContentSearchIndex11DefaultPathEv"],
    "subtitle-providers": ["_ZN5Listi11SubtitleGetERKSsmm"],
    "subtitle-download-window": ["_ZN5Listi17FindCommonsTitlesERKSsS1_", "_ZN5Listi15FetchCommonsVttERKSsS1_",
                                 "_ZN5Listi18SearchArchiveItemsERKSsS1_", "_ZN5Listi20FindArchiveSubtitlesERKSsS1_",
                                 "_ZN5Listi15FetchArchiveVttERKSsS1_S1_"],
    "fat-move-choice": ["fs_stat_attr", "fs_read_attr", "pread"],
    "folder-playback": ["_ZN5Listi22ClassifyLocalMediaFileERKSsRK4stat", "_ZN12BSoundPlayer4StopEbb",
                        "_ZN5Listi11FolderMediaC1ERKNS_10SpokenPartElb", "_ZN5Listi14SameSpokenFileERKNS_10SpokenPartE"],
    "media-folder-kind": ["_Z12SettingsPathPKc"],
    "media-folder-hints": ["_Z12SettingsPathPKc"],
    "board-status-details": ["_ZN10BPopUpMenu2GoE6BPointbbb"],
    "archive-replacement": ["write"],
    "sevenzip-backend": ["dlopen"],
    "archive-editor": ["_ZNK7BRoster6LaunchEPK9entry_refPK8BMessagePi"],
    "archive-panel-version": ["_ZNK8BMessage10WasDroppedEv", "opendir", "_Z20PostMainWindowNoticePKc"],
    "archive-copy-inputs": ["openat", "write", "close"],
    "virtual-operation-faults": ["openat", "write", "close"],
    "archive-jobs": ["_ZNK8BMessage7FindRefEPKciP9entry_ref", "pread", "_Z14find_directory15directory_whichP5BPathbP7BVolume"],
    "transfer-preflight": ["opendir", "readdir", "closedir", "fstatat", "uname"],
    "disk-actions": ["_ZN8BMessage8AddInt64EPKcl"],
    "pane-search-list": ["lstat"],
    "stored-collection-faults": ["_ZN8BMessage10AddMessageEPKcPKS_"],
    "working-set-selection": ["_Z12SettingsPathPKc"],
    "search-history": ["_Z12SettingsPathPKc"],
    "folder-tabs": ["_ZN8BMessage10AddMessageEPKcPKS_"],
    "job-snapshot": ["_ZN8BMessage9AddStringEPKcS1_"],
    "folder-history": ["write", "fstat", "real_time_clock_usecs", "_ZNK8BMessage11FindMessageEPKciPS_"],
    "main-window-routing": ["_ZN5Listi19ReadHistorySettingsEv", "read"],
    "working-windows": ["stat", "_ZN10BPopUpMenu2GoE6BPointbbb"],
    "removable-copy": ["fsync", "write", "read", "close"],
    "directory-finalization": ["fsync", "fs_stat_dev"],
    "tar-edit-ownership": ["fchown"],
    "archive-move-faults": ["openat", "fsync"],
    "archive-editor-faults": ['openat', 'fsync', 'fs_stat_dev'],
    "archive-local-move-faults": ["openat"],
    "publication-receipt": ["openat", "fstat", "write"],
    "file-operation-faults": ['unlinkat', 'lstat', 'fs_stat_dev', 'openat', 'write', 'renameat', 'stat', 'close', 'fsync', '_ZN5BNode10RemoveAttrEPKc'],
    "trash-metadata": ["_ZNK5BNode8ReadAttrEPKcjlPvm", "_ZN5BNode9WriteAttrEPKcjlPKvm",
                       "_ZN6BEntry6MoveToEP10BDirectoryPKcb"],
    "recovery-inventory": ["lstat", "access", "write", "fsync", "fs_stat_dev"],
    "copy-crash-recovery": ["openat", "write", "renameat", "unlinkat", "fsync"],
    "bfs-new-copy-exclusive": ["openat"],
    "bfs-replace-staging": ["openat"],
    "bulk-rename-music": ["_Z12SettingsPathPKc"],
    "file-history": ["read", "pread", "fs_read_attr"],
    "bulk-rename": ["openat", "write", "renameat", "fstatvfs", "pread"],
    "message-store-faults": ["mkstemp", "write", "close", "fsync", "renameat"],
    "inspector-content": ["_ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_",
                          "_ZN5BView10DrawStringEPKc6BPointP16escapement_delta"],
    "selection-quick-view": ["posix_spawn", "_ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_",
                          "_ZN5BView10DrawStringEPKc6BPointP16escapement_delta"],
    "inspector-document": ['fsync'],
    "clipboard-text-file": ['write', 'close', 'fsync'],
    "archive-move-scaling": ['lstat', 'realpath'],
    "terminal-delivery": ["_ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl",
                          "_ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_"],
    "application-services": ['fsync', '_Z14find_directory15directory_whichP5BPathbP7BVolume', '_ZNK7BRoster6LaunchEPK9entry_refPK8BMessagePi'],
    "mounted-transfer-io": ['fs_stat_dev', 'openat', 'lstat', 'fstat', 'fsync', 'read'],
    "scanner-media-loss": ['fs_stat_dev', 'opendir', 'fstatat', 'readdir', 'stat', 'realpath'],
    "directory-delivery": ['_ZN8BMessage10AddMessageEPKcPKS_', '_ZNK8BMessage11FindMessageEPKciPS_', 'fstatat', 'opendir', 'readdir', '_ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl'],
    "operation-queue": ['_ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl', 'opendir', '_Z4beepv'],
    "copy-destination-rate": ['write'],
    "job-error-activity": ["time"],
    "flat-view": ['_ZN8BMessage10AddMessageEPKcPKS_', '_ZNK8BMessage11FindMessageEPKciPS_', '_ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl', 'opendir'],
    "shelf-collections-window": ["_ZN5Listi22ResolveShelfReferencesERSt6vectorINS_10ShelfEntryESaIS1_EE"],
    "duplicate-review": ["read"],
    "folder-compare": ['opendir'],
    "recording-match": ["_ZN5Listi14RunMusicLookupERKSsS1_S1_RKSt6atomicIbE"],
    "music-recognition-window": ["_Z12SettingsPathPKc", "_ZN5Listi14RunMusicLookupERKSsS1_S1_RKSt6atomicIbE"],
    "music-attribute-write-ui": ["_Z12SettingsPathPKc", "_ZN5Listi14RunMusicLookupERKSsS1_S1_RKSt6atomicIbE"],
    "music-attribute-write": ["_Z12SettingsPathPKc"],
    "music-recognition-store": ["_Z12SettingsPathPKc"],
    "album-model": ["_Z12SettingsPathPKc"],
    "album-edition": ["_ZN5Listi14RunMusicLookupERKSsS1_S1_RKSt6atomicIbE"],
    "music-columns": ["_Z12SettingsPathPKc"],
    "attribute-columns-ui": ["_ZN5Listi15PropertySession4ReadEv", "_ZN5BNode9WriteAttrEPKcjlPKvm"],
    "attribute-copy": ["openat", "fstat", "fstatat", "futimens", "pread"],
    "folder-peek": ["opendir"],
    "folder-size": ["fstatat"],
    "properties-faults": ['_ZN5BNode9WriteAttrEPKcjlPKvm', '_ZN5BNode4SyncEv', '_ZN8BMessage9AddStringEPKcS1_', 'fsync'],
}


def unmount_fixture(mountpoint):
    # Haiku can still report B_BUSY just after the fixture process exits.
    # Retry only the normal unmount, never the test or a forced detach.
    busy = ": " + os.strerror(errno.EBUSY)
    for attempt in range(11):
        result = subprocess.run(["unmount", mountpoint], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True)
        if result.stdout:
            print(result.stdout, end="", flush=True)
        if result.returncode == 0:
            return
        if attempt == 10 or not result.stdout.rstrip().endswith(busy):
            result.check_returncode()
        time.sleep(0.5)


def run_hardlink_case(binary, name, seed):
    # Only mount a private copy; these tests deliberately rename/delete links.
    # Never recursively remove a directory if unmount or unregister failed.
    scratch = Path(tempfile.mkdtemp(prefix="listi-hardlinks-"))
    mountpoint, image = scratch / "volume", scratch / "hardlinks.img"
    mountpoint.mkdir()
    shutil.copyfile(seed, image)
    registration = subprocess.check_output(["diskimage", "register", image], text=True)
    match = re.search(r'"(/dev/disk/virtual/files/[0-9]+/raw)"', registration)
    try:
        if not match:
            raise RuntimeError(f"Cannot identify hard-link image device: {registration}")
        subprocess.run(["mount", "-t", "ext2", match[1], mountpoint], check=True)
        try:
            env = os.environ.copy()
            if name == "archive-copy-inputs":
                env["LISTI_ARCHIVE_ALIAS_DIR"] = str(mountpoint / "archive-aliases")
            elif name in ("inspector-document", "inspector-editor"):
                env["LISTI_EDITOR_LINK_PAIR"] = str(mountpoint / "move-pair")
            else:
                env["LISTI_DELETE_HARDLINK_FIXTURE"] = str(mountpoint / "deletion")
                env["LISTI_HARDLINK_TEST_PAIR"] = str(mountpoint / "move-pair")
            subprocess.run([binary], cwd=ROOT, check=True, timeout=90, env=env)
        finally:
            unmount_fixture(mountpoint)
    finally:
        if os.path.ismount(mountpoint):
            raise RuntimeError(f"Hard-link image still mounted at {mountpoint}")
        subprocess.run(["diskimage", "unregister", image], check=True)
        mountpoint.rmdir()
        image.unlink()
        scratch.rmdir()


def run_mounted_io_case(binary, name):
    # Mocks inject returned errors into app calls only. Both filesystems stay
    # healthy; never operate on a caller-supplied disk.
    scratch = Path(tempfile.mkdtemp(prefix="listi-mounted-io-"))
    image, mountpoint = scratch / "media.img", scratch / "volume"
    mountpoint.mkdir()
    filesystem = "fat" if name == "fat-move-choice" else "bfs"
    variable = "LISTI_TEST_FAT_MOVE_DIR" if filesystem == "fat" else "LISTI_TEST_MOUNT_ROOT"
    if filesystem == "fat":
        shutil.copyfile(os.environ["LISTI_QUALIFICATION_FAT_IMAGE"], image)
    else:
        with image.open("xb") as stream:
            stream.truncate(16 * 1024 * 1024)
        subprocess.run(["mkfs", "-q", "-t", "bfs", image, "ListiIOQA"], check=True)
    registration = subprocess.check_output(["diskimage", "register", image], text=True)
    try:
        device = re.search(r'"(/dev/disk/virtual/files/[0-9]+/raw)"', registration)
        if not device:
            raise RuntimeError(f"Cannot identify file device for {image}: {registration}")
        subprocess.run(["mount", "-t", filesystem, device[1], mountpoint], check=True)
        try:
            if name == "destination-resource-queue":
                # Its assertion checks distinct st_dev, not just distinct paths.
                with tempfile.TemporaryDirectory(dir=scratch) as first, \
                     tempfile.TemporaryDirectory(dir=mountpoint) as second:
                    subprocess.run([binary, first, second], cwd=ROOT, check=True, timeout=90)
            else:
                cases = [["row"], ["readdir"]] if name == "scanner-media-loss" else [[]]
                for args in cases:
                    subprocess.run([binary, *args], cwd=ROOT, check=True, timeout=90,
                                   env={**os.environ, variable: str(mountpoint)})
        finally:
            unmount_fixture(mountpoint)
    finally:
        if os.path.ismount(mountpoint):
            raise RuntimeError(f"Scratch media still mounted: {mountpoint}")
        subprocess.run(["diskimage", "unregister", image], check=True)
    mountpoint.rmdir()
    image.unlink()
    scratch.rmdir()


def run_disk_actions(binary):
    # Never format a supplied device. When no fixture was supplied, use only
    # the new file in our private directory and unregister that same file.
    folder = Path(tempfile.mkdtemp(prefix="listi-disk-audit-"))
    image = folder / "volume.bfs"
    try:
        with image.open("xb") as stream:
            stream.truncate(32 * 1024 * 1024)
        subprocess.run(["mkfs", "-q", "-t", "bfs", image, "ListiMountQA"], check=True)
        registration = subprocess.check_output(["diskimage", "register", image], text=True)
        try:
            device = re.search(r'"(/dev/disk/virtual/files/[0-9]+/raw)"', registration)
            if device is None:
                raise RuntimeError(f"Cannot identify file device for {image}: {registration}")
            subprocess.run([binary], cwd=ROOT, check=True, timeout=90,
                           env={**os.environ, "LISTI_TEST_DISK_DEVICE": device.group(1)})
        finally:
            # On cleanup failure leave the backing file available for inspection.
            subprocess.run(["diskimage", "unregister", image], check=True)
    except BaseException:
        print(f"Disk audit fixture retained at {folder}", file=sys.stderr)
        raise
    image.unlink()
    folder.rmdir()


def run_tar_edit_ownership(binary):
    # Use an independent TAR writer/reader, not the production libarchive adapter.
    with tempfile.TemporaryDirectory(prefix="listi-tar-owner-") as folder:
        path = Path(folder) / "owners.tar.gz"
        with tarfile.open(path, "w:gz") as archive:
            directory = tarfile.TarInfo("shared")
            directory.type = tarfile.DIRTYPE
            directory.mode = 0o1777
            directory.mtime = 1700000000.125
            directory.pax_headers["ctime"] = "1710000000.123456789"
            archive.addfile(directory)
            for name in ("keep", "remove", "old-name"):
                header = tarfile.TarInfo(name)
                if name == "keep":
                    header.pax_headers["LIBARCHIVE.creationtime"] = "1690000000.987654321"
                    header.pax_headers["atime"] = "1710000001.987654321789"
                    header.pax_headers["ctime"] = "1710000002.123456789987"
                    header.pax_headers["mtime"] = "1700000001.375123456789"
                    header.mode = 0o4750
                    header.mtime = 1700000001.375
                header.uid, header.gid = 1001, 2002
                header.uname, header.gname = "original-owner", "original-group"
                header.size = len(name)
                archive.addfile(header, io.BytesIO(name.encode()))
        original = path.read_bytes()
        subprocess.run([binary, path], cwd=ROOT, check=True, timeout=90)
        assert path.read_bytes() == original
        with tarfile.open(path.with_name("updated-owners"), "r:gz") as archive:
            assert sorted(archive.getnames()) == ["keep", "new-name", "shared"]
            directory = archive.getmember("shared")
            assert directory.isdir() and directory.mode == 0o1777
            assert directory.pax_headers["ctime"] == "1710000000.123456789"
            assert "atime" not in directory.pax_headers
            renamed = archive.getmember("new-name")
            assert all(key not in renamed.pax_headers for key in ("atime", "ctime", "LIBARCHIVE.creationtime"))
            assert directory.mtime == 1700000000.125
            assert archive.extractfile("new-name").read() == b"old-name"
            member = archive.getmember("keep")
            assert (member.uid, member.gid) == (1001, 2002)
            assert (member.uname, member.gname) == ("original-owner", "original-group")
            assert member.pax_headers["LIBARCHIVE.creationtime"] == "1690000000.987654321"
            assert member.pax_headers["atime"] == "1710000001.987654321"
            assert member.pax_headers["ctime"] == "1710000002.123456789"
            assert member.mode == 0o4750 and member.pax_headers["mtime"] == "1700000001.375123456"
            assert archive.extractfile(member).read() == b"keep"

        with tarfile.open(path, "w:gz") as archive:
            header = tarfile.TarInfo("old-name")
            header.pax_headers["SCHILY.xattr.user.provenance"] = "preserve-me"
            archive.addfile(header)
        original = path.read_bytes()
        subprocess.run([binary, path, "unsupported"], cwd=ROOT, check=True, timeout=90)
        assert path.read_bytes() == original


# Encode and inspect the fixed-width newc headers without libarchive.
def cpio_member(name, inode, uid, gid, payload):
    fields = (inode, 0o100640, uid, gid, 1, 1700000000, len(payload),
              0, 0, 0, 0, len(name) + 1, 0)
    header = b"070701" + b"".join(f"{value:08x}".encode() for value in fields)
    header += name.encode() + b"\0"
    return header + bytes(-len(header) % 4) + payload + bytes(-len(payload) % 4)

def cpio_headers(data):
    result = {}
    pos = 0
    while True:
        assert data[pos:pos + 6] == b"070701"
        fields = [int(data[pos + i:pos + i + 8], 16) for i in range(6, 110, 8)]
        size, name_size = fields[6], fields[11]
        name = data[pos + 110:pos + 109 + name_size].decode()
        if name == "TRAILER!!!":
            return result
        pos = (pos + 110 + name_size + 3) & ~3
        assert name not in result
        result[name] = fields[2], fields[3], data[pos:pos + size]
        pos = (pos + size + 3) & ~3



def run_cpio_edit_ownership(binary):
    with tempfile.TemporaryDirectory(prefix="listi-cpio-owner-") as folder:
        path = Path(folder) / "owners.cpio"
        source = (cpio_member("old-name", 1, 123, 456, b"rename me") +
                  cpio_member("keep", 2, 345, 678, b"keep me") +
                  cpio_member("TRAILER!!!", 0, 0, 0, b""))
        path.write_bytes(source)
        path.chmod(0o444)
        subprocess.run([binary, path, "read-only"], cwd=ROOT, check=True, timeout=90)
        assert path.read_bytes() == source
        path.chmod(0o664)
        if os.geteuid() == 0:
            os.chown(path, 2191, 2192)
            subprocess.run([binary, path, "deny-owner"], cwd=ROOT, check=True, timeout=90)
            assert path.read_bytes() == source
        before = path.stat()
        subprocess.run([binary, path, "rename"], cwd=ROOT, check=True, timeout=90)
        assert path.read_bytes() == source
        updated = path.with_name("updated-owners")
        after = updated.stat()
        assert (after.st_uid, after.st_gid, after.st_mode) == (before.st_uid, before.st_gid, before.st_mode)
        assert cpio_headers(updated.read_bytes()) == {"new-name": (123, 456, b"rename me"),
                                              "keep": (345, 678, b"keep me")}


def run_cpio_move_ownership(binary):
    # Distinct numeric owners cannot be inferred from the current account.
    trailer = cpio_member("TRAILER!!!", 0, 0, 0, b"")
    memo = cpio_member("memo", 1, 123, 456, b"move me")
    keep = cpio_member("keep", 2, 789, 321, b"retained")
    with tempfile.TemporaryDirectory(prefix="listi-cpio-move-") as folder:
        src, dst = Path(folder) / "source.cpio", Path(folder) / "target.cpio"
        src.write_bytes(memo + keep + trailer)
        dst.write_bytes(keep + trailer)
        subprocess.run([binary, src, dst], cwd=ROOT, check=True, timeout=90)
        assert src.read_bytes() == memo + keep + trailer and dst.read_bytes() == keep + trailer
        assert cpio_headers(src.read_bytes())["memo"] == (123, 456, b"move me")


def run_tar_move_ownership(binary):
    # No provider can commit both logical archive names. Inputs with distinct
    # ownership, permissions and subsecond timestamps must survive a refusal.
    with tempfile.TemporaryDirectory(prefix="listi-tar-move-") as folder:
        src, dst = Path(folder) / "source.tar", Path(folder) / "target.tar"
        for path, name in ((src, "memo"), (dst, "keep")):
            with tarfile.open(path, "w") as archive:
                member = tarfile.TarInfo(name)
                member.uid, member.gid = 1001, 2002
                member.uname, member.gname = "owner", "group"
                member.mode = 0o4750
                member.pax_headers = {"mtime": "1700000001.123456789"}
                member.size = len(name)
                archive.addfile(member, io.BytesIO(name.encode()))
        source_before, dest_before = src.read_bytes(), dst.read_bytes()
        local_item = Path(folder) / "local-item"
        local_item.write_bytes(b"original bytes")
        local_item.chmod(0o640)
        os.utime(local_item, ns=(1700000000125000000,) * 2)
        info = local_item.stat()
        out = Path(folder) / "unpack"
        out.mkdir()
        for source, target in ((src, dst), (src, out), (local_item, dst)):
            subprocess.run([binary, source, target], cwd=ROOT, check=True, timeout=90)
            assert src.read_bytes() == source_before and dst.read_bytes() == dest_before
            assert local_item.read_bytes() == b"original bytes" and not list(out.iterdir())
            after = local_item.stat()
            assert (after.st_ino, after.st_mode, after.st_uid, after.st_gid, after.st_mtime_ns) == (
                info.st_ino, info.st_mode, info.st_uid, info.st_gid, info.st_mtime_ns)


def build_configuration():
    result = subprocess.run(
        ["make", "-s", "--no-print-directory", "listi-audit-config"],
        cwd=SRC, check=True, stdout=subprocess.PIPE, text=True,
    )
    config = {}
    for line in result.stdout.splitlines():
        if line.startswith("listi:"):
            field, value = line[6:].split("=", 1)
            config[field] = value
    for field in ("target", "compiler", "objects", "flags", "libraries"):
        if not config.get(field):
            raise ValueError(f"Native build configuration lacks {field}")
    return config


def git_version():
    if not shutil.which("git") or not (ROOT / ".git").exists():
        return "unknown (not a Git checkout or git unavailable)"
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    changes = subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT, text=True)
    return revision + (" (dirty)" if changes else " (clean)")


def file_digest(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def write_documents(folder):
    """Small independent DOCX, XLSX and PPTX inputs for the plugin-loader case."""
    package = "http://schemas.openxmlformats.org/package/2006"
    office = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
    word = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
    sheet = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
    slide = "http://schemas.openxmlformats.org/presentationml/2006/main"
    draw = "http://schemas.openxmlformats.org/drawingml/2006/main"

    def types(part, kind):
        return (f'<Types xmlns="{package}/content-types"><Override PartName="/{part}" ContentType='
                f'"application/vnd.openxmlformats-officedocument.{kind}.main+xml"/></Types>')

    def links(kind, *targets):
        return (f'<Relationships xmlns="{package}/relationships">' +
                "".join(f'<Relationship Id="r{i}" Type="{office}/{kind}" Target="{target}"/>'
                        for i, target in enumerate(targets, 1)) + "</Relationships>")

    def page(text):
        return (f'<p:sld xmlns:p="{slide}" xmlns:a="{draw}"><p:cSld><p:spTree><p:sp><p:txBody>'
                f'<a:p><a:r><a:t>{text}</a:t></a:r></a:p>'
                '</p:txBody></p:sp></p:spTree></p:cSld></p:sld>')

    documents = {
        "sample.docx": {
            "[Content_Types].xml": types("word/document.xml", "wordprocessingml.document"),
            "word/document.xml": f'<w:document xmlns:w="{word}"><w:body><w:p><w:r>'
                                 '<w:t>Plugin paragraph</w:t></w:r></w:p></w:body></w:document>'},
        "sample.xlsx": {
            "[Content_Types].xml": types("xl/workbook.xml", "spreadsheetml.sheet"),
            "xl/workbook.xml": f'<workbook xmlns="{sheet}" xmlns:r="{office}"><sheets>'
                               '<sheet name="Plugin" sheetId="1" r:id="r1"/></sheets></workbook>',
            "xl/_rels/workbook.xml.rels": links("worksheet", "worksheets/a.xml"),
            "xl/worksheets/a.xml": f'<worksheet xmlns="{sheet}"><sheetData><row r="1">'
                                   '<c r="A1"><v>4711</v></c></row></sheetData></worksheet>'},
        "sample.pptx": {
            "[Content_Types].xml": types("ppt/presentation.xml", "presentationml.presentation"),
            "ppt/presentation.xml": f'<p:presentation xmlns:p="{slide}" xmlns:r="{office}"><p:sldIdLst>'
                                    '<p:sldId id="256" r:id="r1"/><p:sldId id="257" r:id="r2"/>'
                                    '</p:sldIdLst></p:presentation>',
            "ppt/_rels/presentation.xml.rels": links("slide", "slides/one.xml", "slides/two.xml"),
            "ppt/slides/one.xml": page("First slide"),
            "ppt/slides/two.xml": page("Second slide")},
    }
    folder.mkdir(parents=True, exist_ok=True)
    for name, parts in documents.items():
        with zipfile.ZipFile(folder / name, "w", zipfile.ZIP_DEFLATED) as archive:
            for part, text in parts.items():
                archive.writestr(part, text)
    return folder


def build_plugins(compiler):
    """Return folders with: garbage, a non-plugin, a wrong API version, the real
    add-ons, each add-on under the other's name, and Office documents."""
    folders = [OUTPUT / "plugins" / kind
               for kind in ("garbage", "foreign", "future", "current", "swapped")]
    for folder in folders:
        folder.mkdir(parents=True, exist_ok=True)
    garbage, foreign, future, current, swapped = folders
    for name in ("listi_archive_extra", "listi_inspect", "listi_media", "listi_net", "listi_tools"):
        (garbage / name).write_text("not an executable image\n")
        subprocess.run([*compiler, "-shared", "-fPIC", "-x", "c++", "-", "-o", foreign / name],
                       input="int unrelated;\n", text=True, check=True)
    for folder, extra in ((current, ""), (future, "-O2 -DLISTI_PLUGIN_BUILD_API_VERSION=999u")):
        for source in (PLUGIN, INSPECT, MEDIA, NET, TOOLS):
            subprocess.run(["make", "-s", "-B", f"OUT={folder}",
                            *([f"CXXFLAGS={extra}"] if extra else [])], cwd=source, check=True)
    shutil.copyfile(current / "listi_inspect", swapped / "listi_archive_extra")
    shutil.copyfile(current / "listi_archive_extra", swapped / "listi_inspect")
    return [*folders, write_documents(OUTPUT / "plugins/documents")]


def run():
    names = sys.argv[1:] or REQUIRED
    for name in names:
        if not re.fullmatch(r"[a-z0-9][a-z0-9-]*", name) or not (ROOT / "tests" / f"{name}.cpp").is_file():
            raise ValueError(f"Missing or invalid native test: {name}")
    config = build_configuration()
    compiler = shlex.split(config["compiler"])
    version = subprocess.check_output([*compiler, "--version"], text=True).splitlines()[0]
    print("Commit:", git_version())
    print("System:", platform.platform(), platform.machine())
    print("Compiler:", version)
    app = SRC / config["target"]
    print("Executable:", app)
    print("Executable SHA-256:", file_digest(app))
    print("Selected:", " ".join(names), "+ Listi --self-test")
    print("Case status is process exit status; fixture SKIP messages are not executed coverage.")
    packages = Path("/boot/system/packages")
    # Versioned package filenames record the installed environment, including optional backends.
    print("System packages:", " ".join(sorted(p.name for p in packages.glob("*.hpkg"))) or "unknown",
          flush=True)

    all_objects = [SRC / item for item in shlex.split(config["objects"])]
    for path in [app, *all_objects]:
        if not path.is_file():
            raise ValueError(f"Missing native build product: {path}; run make audit to build first")
    objects = [p for p in all_objects if p.name not in {"App.o", "SelfTest.o", "VirtualTest.o"}]
    OUTPUT.mkdir(parents=True, exist_ok=True)
    # The gate's own test uses a minimal tree without plugins.
    plugin_fixtures = build_plugins(compiler) if PLUGIN.is_dir() else []
    if plugin_fixtures:
        # The application and the other cases find the freshly built add-on here.
        os.environ["LISTI_PLUGIN_DIR"] = str(plugin_fixtures[3])
    elif "plugin-loader" in names:
        raise ValueError(f"Missing plugin sources: {PLUGIN}")
    for name in names:
        print("TEST", name, flush=True)
        inputs = [] if name in QUEUE_CASES else objects
        if name == "virtual-operation-faults":
            inputs = [SRC / "JobReportStore.cpp", SRC / "DirectoryFinalization.cpp",
                      SRC / "RemovableCopy.cpp",
                      SRC / "VirtualOperation.cpp", SRC / "VirtualFile.cpp",
                      SRC / "VirtualLocation.cpp", SRC / "Sha256.cpp",
                      SRC / "FolderCompare.cpp",
                      SRC / "RecoveryInventory.cpp", SRC / "MessageStore.cpp"]
        writer_flags = []
        if name in WRITER_CASES:
            inputs = [*inputs, *(PLUGIN / f"{writer}.cpp" for writer in
                                 ("ArWriter", "ArjWriter", "CabWriter", "LhaWriter", "RarStore")),
                      ROOT / "tests/support/DirectHostServices.cpp"]
            writer_flags = [f"-I{PLUGIN}", f"-I{SRC}"]
        wraps = list(WRAPS.get(name, []))
        has_settings = any(path.name == "ApplicationServices.o" for path in inputs)
        if has_settings and "_Z12SettingsPathPKc" not in wraps:
            inputs = [*inputs, ROOT / "tests/support/CopyReportSettings.cpp"]
            wraps.append("_Z12SettingsPathPKc")
        binary = OUTPUT / name
        subprocess.run([
            *compiler, *shlex.split(config["flags"]), *writer_flags, ROOT / "tests" / f"{name}.cpp",
            *inputs, *shlex.split(config["libraries"]),
            *(["-lgame"] if name == "folder-peek" else []),
            *(f"-Wl,--wrap={symbol}" for symbol in wraps),
            "-o", binary,
        ], cwd=SRC, check=True)
        if (name in ("archive-copy-inputs", "file-operation-faults", "inspector-document", "inspector-editor")
                and os.getenv("LISTI_QUALIFICATION_LINK_IMAGE")):
            run_hardlink_case(binary, name, os.environ["LISTI_QUALIFICATION_LINK_IMAGE"])
        elif (name in ("scanner-media-loss", "mounted-transfer-io", "destination-resource-queue")
              or (name == "fat-move-choice" and os.getenv("LISTI_QUALIFICATION_FAT_IMAGE"))):
            run_mounted_io_case(binary, name)
        elif name in ("deferred-reconnect-queue", "new-bfs-copy-space"):
            with tempfile.TemporaryDirectory(prefix="listi-queue-") as folder:
                subprocess.run([binary, folder], cwd=ROOT, check=True, timeout=90)
        elif name in ("media-folder-kind", "media-folder-hints"):
            import runpy
            script = "run.py" if name == "media-folder-kind" else "run-hints.py"
            runpy.run_path(str(ROOT / "tests/media-folder-kind" / script))["run"](binary, ROOT)
            if name == "media-folder-kind":
                runpy.run_path(str(ROOT / "tests/ebook-kind/native-cases.py"))["run"](binary, ROOT)
        elif name == "folder-peek":
            with tempfile.TemporaryDirectory(prefix="listi-commander-") as tmp:
                settings = Path(tmp) / "settings"
                for phase in ("initial", "restart"):
                    subprocess.run([binary, settings, phase], cwd=ROOT, check=True, timeout=90)
        elif name == "selection-action":
            with tempfile.TemporaryDirectory(prefix="listi-selection-") as tmp:
                folder = Path(tmp).resolve()
                fixture = ROOT / "tests/selection-action"
                receiver = folder / "Receiver"
                subprocess.run([*compiler, "-std=c++17", fixture / "receiver.cpp", "-lbe",
                                "-o", receiver], check=True)
                resources = folder / "receiver.rsrc"
                subprocess.run(["rc", "-o", resources, fixture / "receiver.rdef"], check=True)
                subprocess.run(["xres", "-o", receiver, resources], check=True)
                subprocess.run(["mimeset", "-f", receiver], check=True)
                for side in ("left", "right"):
                    (folder / side).mkdir()
                    for leaf in ("01 'blå'.txt", "02 two words.txt", "ignored.bin"):
                        (folder / side / leaf).write_text(side + leaf)
                (folder / "left/transfer-only.bin").write_text("toolbar transfer fixture")
                for phase in ("create", "named", "restart"):
                    if phase == "named":
                        private_settings = (folder / "settings").read_bytes()
                    subprocess.run([binary, folder, phase], check=True, timeout=90)
                    if phase == "named":
                        assert (folder / "right/transfer-only.bin").read_bytes() == b"toolbar transfer fixture"
                        assert (folder / "left/transfer-only.bin").read_bytes() == b"toolbar transfer fixture"
                        (folder / "settings").write_bytes(private_settings)
        elif name == "disk-actions" and not os.environ.get("LISTI_TEST_DISK_DEVICE"):
            run_disk_actions(binary)
        elif name == "tar-edit-ownership":
            run_tar_edit_ownership(binary)
            run_cpio_edit_ownership(binary)
        elif name == "tar-move-ownership":
            run_tar_move_ownership(binary)
            run_cpio_move_ownership(binary)
        elif name == "working-set-selection":
            with tempfile.TemporaryDirectory(prefix="listi-cli-") as folder:
                subprocess.run([binary, "--media-button", folder], cwd=ROOT, check=True, timeout=90)
                for addons, expected in ((Path(folder) / "absent", "Install listi_tools"),
                                         (plugin_fixtures[0], "cannot be loaded"),
                                         (plugin_fixtures[2], "uses plugin API 999")):
                    subprocess.run([binary, "--unavailable-cli", folder, expected],
                                   env={**os.environ, "LISTI_PLUGIN_DIR": str(addons)},
                                   cwd=ROOT, check=True, timeout=90)
            subprocess.run([binary], cwd=ROOT, check=True, timeout=90)
        elif name == "plugin-loader":
            subprocess.run([binary, *plugin_fixtures], cwd=ROOT, check=True, timeout=90)
        else:
            subprocess.run([binary], cwd=ROOT, check=True, timeout=90)
        print("PASS", name, flush=True)
    print("TEST Listi --self-test", flush=True)
    subprocess.run([app, "--self-test"], cwd=ROOT, check=True, timeout=120)
    print(f"PASS Listi --self-test; {len(names)} selected native cases exited successfully", flush=True)


if __name__ == "__main__":
    try:
        run()
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        sys.exit(f"Native audit failed: {error}")
