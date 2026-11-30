# Haiku filesystem drivers used in the Listi USB study

These are **source patches**, not part of the Listi application or a Haiku
release. They capture the exact FAT, ext and NTFS source variants used for
the beta6 emulated USB qualification. No package, installer, replacement
kernel module or hardware-support claim is supplied.

## Reconstructing and reviewing the sources

The three patches are independent and each applies directly to the same
[Haiku base commit](https://github.com/haiku/haiku/tree/874f0cea9d07c6091817acf8e2cef61f2b2c453f).
There are no unpublished prerequisite patches. From a clean checkout of
that commit, set PATCH_DIR to the absolute path of this directory:

```sh
git apply --check "$PATCH_DIR/fat.patch" "$PATCH_DIR/ext2.patch" "$PATCH_DIR/ntfs.patch"
git apply "$PATCH_DIR/fat.patch" "$PATCH_DIR/ext2.patch" "$PATCH_DIR/ntfs.patch"
sha256sum --check "$PATCH_DIR/verification/patched-files.sha256"
```

The last command is run from the Haiku source root. It verifies the complete
contents of all 28 modified files. The FAT and ext directories were compared
with their complete native-build source trees; the NTFS changes were checked
against the six modified files in the final native-build tree. The historical
kernel modules were built natively on x86_64 beta6 hrev59866+79. The ext and
NTFS builds reused existing native objects; a clean-room or byte-reproducible
rebuild is not claimed. This is a downstream research snapshot, not a submission
to Haiku. See [source notices](licenses/FILE-NOTICES.txt), the [Haiku license
overview](licenses/HAIKU.md), [Be Sample Code License](licenses/BE-SAMPLE-CODE.txt)
and [GPLv2](licenses/GPL-2.txt). The original files retain their individual
licenses; Listi's repository license does not replace them.

## What is different

* **FAT12/16/32** (canonical module name `fat`): acquire and validate primary
  and mirror FAT buffers before modification; balance references and return
  the underlying I/O error. Separate vnode identity reservation, initialization
  and publication; keep directory references valid during sync. Serialize file
  size updates and avoid truncating another writer's extension during error
  recovery. An uncertain flush is an error, not a guarantee that nothing was
  written. FAT is not transactional. On disposable media the driver-only
  control used an alias; it preserved long names, payloads and guard files
  after normal remount on all three formats, followed by
  [independent offline reads and FAT checks](verification/fat-offline.txt).
  Listi integration subsequently used the canonical module, not the alias.
* **ext2/3/4** (`ext_priv5`, explicitly selected): account for prior blocks
  during incremental file growth, preserve allocation accounting on ENOSPC,
  include [Jérôme Duval's last-block-group correction](https://github.com/haiku/haiku/commit/0d494852f5fdcc4396bc015c0dc8629107176dff),
  and initialize the inode's timestamp precision before writing new timestamps.
  Directory xattrs now use the iterator just as file xattrs do. Name, size,
  buffer and read errors are distinguished from an empty list; filesystem
  access ACLs are not silently turned into ordinary copied attributes. Tests
  covered readback on ext2/3/4, 128- and 256-byte inodes, full media, fractional
  timestamps, inline and external attribute data and a refused ACL. An actual
  concurrent edit still stopped the application's move without retiring its
  source. See the matrix below for the narrower common integration test.
* **NTFS** (canonical module name `ntfs`): include the [upstream directory
  reference fix by Philippe Houdoin and David Beckman](https://github.com/haiku/haiku/commit/e9ade57f61b587a9c6599cf4effadaa37ad7822f),
  flush pending metadata and ask the device to flush. Do not acknowledge
  an unconfirmed flush. Create NTFS3 security descriptors for representable
  POSIX permissions and verify changes by readback. Do not flatten an unrelated
  Windows DACL. A second unprivileged user could read but not write the 0644
  file and could neither read nor write the 0600 file; an unrepresentable
  ownership change was refused, with the original retained and the destination
  absent. ACLs were independently decoded after clean unmount. This is not a
  general Windows domain identity or POSIX ACL translation layer.
* **exFAT and BFS**: no local driver patch. Read/write exFAT tests used the
  separately packaged `fuse_exfat` 1.4.0-1 via userlandfs, *not* Haiku's
  automatically selected, read-only native exFAT module. BFS was the native
  source/return filesystem. The app-level handling of transfer metadata and
  unsupported permissions is separate from these driver patches.

## Integration and limits

On x86_64 beta6 hrev59866+101, installed Listi 0.38.0-9167 completed
[18 of 18 panel operations](verification/panel-summary.txt): move a nested
tree out from BFS and copy a complete tree back, for FAT12, FAT16, FAT32, NTFS,
userland exFAT, ext2, ext3, ext4 and BFS. Verification included normal
unmount/remount, exact names and bytes, recoverable originals and unrelated
guards. The ext tests included empty file/directory attributes and a nonempty
directory attribute. The [offline checks](verification/offline-checks.txt)
are format-specific: the NTFS check is limited, BFS had native readback and
not an offline fsck. The FAT log omits the build host's directory prefix.

| Integration input | SHA-256 of the historical test artifact |
| --- | --- |
| Listi HPKG, 0.38.0-9167 | `5ac41eed5e4063d013ccaf07912ddd4a3bfdcb4d2310c37dbe5440d098cc9c20` |
| FAT kernel module | `bcd08cce69f8b5997f9be9d253292a97656b0584eb68229101edbc239760e807` |
| ext_priv5 kernel module | `2bb292ca5e7eda07c195ab5b741e9cbfcd00b6e427f50b0cd46ba3a42cd76cac` |
| NTFS kernel module | `9f8f11b913f7aa6affbaac6694470d1fc74246238f58ffa6e5c1184139b93a58` |
| fuse_exfat HPKG | `41e36488bfb53678fa0889387e347ad300d8d4fee9ddb0706b7dc656291d4b77` |

Do not transfer the 18/18 result to stock drivers. On nightly hrev60507 the
same -9167 application, official kernel modules and the specified userland
exFAT route passed **8/18**: the six FAT operations refused, as did the NTFS
move and three ext return copies. Refused FAT operations could leave partial
output; the move originals survived. Newer app candidates are separate results.
These tests do not establish physical-device behavior, power-loss durability,
ABI compatibility with other Haiku revisions or a cause/fix for a reported
physical directory-read failure.
