# Listi USB interoperability: source and qualification, 30 November 2026

This is an application research branch, not a beta release. Its two application
snapshots start from the frozen 0.38.0-49 source. They do not install a kernel
module or change a system mount policy. The results below apply to installed
x86_64 Listi builds, the named Haiku revisions and the indicated drivers.

## Which source matches the experiment?

| Build | Source commit | What it identifies |
| --- | --- | --- |
| 0.38.0-49 | [be2c761](https://github.com/kambuziarendal/listi/commit/be2c7617aaddac1ca7f2985508f0bc1ad6eb88b0) | Frozen BFS reference, not a physical-media qualification. |
| 0.38.0-9050 | [afabbba](https://github.com/kambuziarendal/listi/commit/afabbba46af8558b1f4a6a9ab70c3da194ab3b64) | Isolated ordinary-copy experiment for stock read-only exFAT. It never enabled writes. |
| 0.38.0-9051 | [876905c](https://github.com/kambuziarendal/listi/commit/876905cb8f3e50018efebced358d884a19cfffae) | Separate queue experiment: display the actual transfer error, identify an earlier unread error after a later success, retain the report when dismissed. On +79, a full FAT32 destination and a later successful copy were differentiated; 69 queue checks and 62 self-tests passed. |
| 0.38.0-9167 | [3f2b150](https://github.com/kambuziarendal/listi/commit/3f2b150450164b240ccce4fe86130ed32facf7cd) | Combined transfer, scanner and ext-to-BFS attribute work. Entire 572-file input manifest checked before committing. |
| 0.38.0-9168 | [a60d51b](https://github.com/kambuziarendal/listi/commit/a60d51ba7217f44efab58b064689f1f5b05b279e) | Same inputs apart from PackageInfo and the nightly FAT attribute handling. Entire 572-file input manifest checked. |

## Changes in the combined source

* **File publication and recovery.** Creation of the exclusive final name counts
  as a mutation immediately, before its first metadata query. If publication
  fails, the receipt distinguishes partial work, retains the observed error and
  identifies the stage and final name as appropriate. A partial final file is
  not a successful move. The app does not clean up an uncertain path on retry.
  On FAT a temporary and a final filename may synthesize different execute bits;
  Listi pins the new output and still checks its identity, bytes, modification
  time and expected permissions. A changed destination retains the source.
* **Mounted-volume errors.** A hard I/O error returned while reading or
  enumerating an identified volume stops work on that volume. A directory row
  that simply disappeared, an access denial, or failure following a link to an
  unidentified target is not evidence that the listing's own volume was lost.
  Work on independent healthy volumes can continue. These are application
  responses to errors the kernel actually returns.
* **Metadata and access.** Recoverable moves do not discard original source
  access restrictions to force a successful transfer. Copies from supported ext
  mounts to new BFS entries preserve typed attributes, including empty ones;
  a newly published file must retain them independently of its stage. Existing
  merge directories are checked rather than overwritten. An unrepresentable
  source ACL is grounds for refusal, not for copying the children first. A
  private ext mount with a nonstandard driver name can still reject a copy
  *to* ext carrying a BFS attribute; two earlier destination-omission test
  expectations did not pass with that configuration.
* **Nightly stock FAT.** On hrev60507 the stock FAT module does not export
  attribute-directory hooks. The high-level iteration failure is ambiguous.
  Build 9168 tests the opened inode on known FAT without the advertised
  attribute capability; only an explicit unsupported result is evidence of
  absence. An inbound ordinary copy reports that metadata limitation; an
  outbound recoverable move need not enumerate nonexistent stage attributes.
  An unrelated error is not evidence of absent metadata.

## Installed application controls

The matrix uses one cross-volume Move of a tree from BFS to each target and
one Copy from the target back to BFS. A completed Move must preserve an
exact recoverable original in source Trash. Checks include normal remount,
names (including hidden entries), payloads, empty files, neighbours and
what the operation receipt actually reported.

| Installed build and OS | Filesystems/configuration | Observed result |
| --- | --- | --- |
| 9167, hrev59866+101 | FAT12/16/32 with a private FAT module, writable exFAT through fuse_exfat 1.4.0-1, private NTFS and ext2/3/4 modules, stock BFS | 18/18 normal transfers passed. Additional ext-to-BFS copies preserved a nonempty directory attribute and empty typed file and directory attributes on each ext format. NTFS permissions were also checked using a separate user. |
| 9167, hrev60507 | Stock modules, except explicit writable userland exFAT path | 8/18 passed. Both FAT directions failed on all three FAT formats; NTFS Move refused permission loss, Copy passed. ext Moves passed, all three reverse Copies refused directory attribute enumeration. BFS and writable exFAT passed both ways. FAT refusals could leave partial output, while retaining the source. |
| 9168, hrev60507 | Stock FAT12, FAT16, FAT32 | 6/6 passed. Each output and neighbour was reopened after normal remount. The Move kept the original in BFS Trash; the reverse Copy retained its independent source and reported unavailable attributes. This is not a nine-format retest. |

The stock exFAT kernel mount in the nightly matrix was read-only. The writable
exFAT numbers refer to the userland path, not the kernel implementation.
Read-only offline checks on unmounted images supplement the application
checks where available. An NTFS no-write check is not a full filesystem
repair/checker, and BFS was reopened natively rather than independently fscked.

## Build and review

Use the native Haiku x86_64 build environment and prerequisites in the
[build instructions](../README.md) and [qualification guide](CI.md).
Build with `make package`. On hrev60507 the 9168 application was compiled
from source with GCC 13.3.0 and matching development headers; link-time
names for SQLite and libssh2 resolved to their installed runtime libraries.
The stock FAT retest did not require replacing a driver. Historical artifact
digests identify what was installed; they are not a promise of deterministic
rebuilds:

| Build | HPKG SHA-256 | Installed executable SHA-256 |
| --- | --- | --- |
| 9167 | `5ac41eed5e4063d013ccaf07912ddd4a3bfdcb4d2310c37dbe5440d098cc9c20` | `28848fe55d5a35623d4e7d7b4d9fd612b68b2180469c23e8dedc23d60be4a2a3` |
| 9168 | `625770484202cdc3ce49958ceaab04520cc3275f489caea13e23edddf4a92970` | `d800346882de4a8cc44cbb7e62af29414f611ffdfbde2049f46403a9bb24fe03` |

Run `make test` and, on a suitable Haiku test system, use
`make audit TESTS="publication-receipt mounted-transfer-io scanner-media-loss removable-copy directory-finalization attribute-copy"`
for focused application controls. These include ordinary filesystem operation
and application-side error returns; they do not test a kernel that stalls
rather than returning. See [verification](VERIFICATION.md) for broader
coverage. Do not interpret the earlier frozen BFS audit (98 native suites
and 62 self-tests) as a fresh full audit of the later sources.

No physical USB hardware, abrupt removal, power loss, or historical kernel
freeze is qualified by this work. No release package is distributed here.
