# Testing and verification

Listi is alpha software that works directly on files. Tests provide evidence for
specific cases, not proof that every filesystem, server or archive variant is
safe. Use disposable fixtures and independent backups.

## 0.38.2-1 alpha qualification

For the published x86_64 HPKG, use the [0.38.2-1 release record](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1) to identify its source, SHA-256 and completed checks. A private review build, a source test or an older installed package does not qualify the final binary. The last public alpha before this version was [0.38.0-51](#0380-51-public-alpha).

The following checks exercise the new workflows; they are not a pass record:

- Run the three examples in the installed [scripting guide](SCRIPTING.md) against two windows. Verify which window answered, the resulting folder after navigation, and the exact argument bytes passed to `ls` for filenames with spaces, quotes and newlines.

- For file history, exercise a two-file move, Undo and Redo as one job. Check both names and bytes, typed BFS attributes, the unrelated target file and the behaviour with an occupied name. See [file history checks](#bulk-rename-and-undo). The [installed multiwindow test](https://github.com/kambuziarendal/listi/blob/haiku-native/tests/multiwindow-installed.py) gets both selected paths through `hey`, invokes the actual Files menu commands and checks the result against the installed app.
- Run `folder-compare` and `compare-selected-copy` on Haiku. A complete plain local TAR on either side may show **Missing here** in the local folder, but must not offer a copy. Creating a local file replaces its marker; replacing the TAR must withdraw the stale markers without modifying either side.
- Run `copy-receipt`, `copy-report-history` and `operation-queue`. Reopen an interrupted **FTP download** under **Saved copies**: distinguish **Copied**, **Cancelled** and **Not processed**. Reading the report must not contact the server or retry. Start a new panel copy for missing items and use **Skip** to preserve an occupied target. Separately, **Preview retry…** for a failed **local** Copy must offer only eligible files. A changed source, replaced destination folder or occupied name must prevent the retry.

Separate live subtitle checks for *Sintel* saved Norwegian captions from Wikimedia Commons and Spanish captions from Internet Archive, with 26 timed cues in each file and the local video unchanged. The [download-dialog regression](https://github.com/kambuziarendal/listi/blob/haiku-native/tests/subtitle-download-window.cpp) covers provider selection, explicit save, occupied names and changed files. Neither result establishes availability for other titles. The [physical FAT/USB incident](#physical-usb-field-report-0380-30-2026-11-25) remains a separate beta limitation.

## 0.38.0-51 public alpha

The [revision 51 prerelease](https://github.com/kambuziarendal/listi/releases/tag/v0.38.0-51) was built from [5e5effa](https://github.com/kambuziarendal/listi/commit/5e5effaf7083bb05cd18c63af5feebb808ca7011). The x86_64 HPKG is 4,456,546 bytes; SHA-256: `96d0fd1e9d0e1715808bf1ca60972fbcdb17b9cffda2fbb27158e1de62e20085`.

All 103 required native suites passed on Haiku R1/beta6 x86_64 in QEMU, followed by 62 self-checks in the installed package. Installed checks included two-panel file transfers, opening ordinary text on a mounted FAT image, independent browser windows, selectable operation reports and decoder-backed video thumbnails. These were virtual disks, not physical USB disconnect tests. The folder player and EPUB reader were separate development work at the time, not features of this HPKG.

<a id="closed-bfs-test-candidate"></a>

## 0.38.0-50 public alpha

The [revision 50 prerelease](https://github.com/kambuziarendal/listi/releases/tag/v0.38.0-50) was built from commit `775a92632bb9cc6e1bb735ae18ea7c8e6a110c54`. Its x86_64 HPKG has SHA-256 `9c726d34ee06b6de60fb404d988cfe2437eccc982267fe0d8e2f372d047d89ee`.

On emulated Haiku hrev59866+79, all 103 required native suites passed without skips. The installed package passed 62 self-checks. When a selected Cut/Paste destination was replaced, the originating window showed the refusal, neither destination received files, and a fresh attempt succeeded. Installed checks also covered panel copy, FAT conflict handling, archive guidance, opening an archived HPKG and image/video thumbnail pixels.

These results do not qualify a physical USB disconnect, all codecs, a clean-machine dependency install or every filesystem. Use copies, finish writes and unmount before removal. On physical FAT media, if double-click treats a text document as executable, use **Open with**. Later private test builds are not part of this release.

## 0.38.0-49 public alpha

On November 30, 2026, [commit be2c761](https://github.com/kambuziarendal/listi/commit/be2c7617aaddac1ca7f2985508f0bc1ad6eb88b0) passed the full native audit in QEMU on Haiku R1/beta6 x86_64 (hrev59866+79): 98 of 98 suites and 62 of 62 built-in checks, with no skipped cases. The exact HPKG from that closed BFS test was published on December 1 as the [0.38.0-49 public alpha](https://github.com/kambuziarendal/listi/releases/tag/v0.38.0-49):

| Package | SHA-256 |
| --- | --- |
| `Listi-0.38.0-49-x86_64.hpkg` | `f034f0080fac58d8b950a21de602a1402657dc789461c2877b37d4f45881e9d7` |

A separate, fresh BFS guest installed that file with its declared dependencies. The installed package, Listi executable and history helper matched the build hashes. The installed app passed all 62 self-tests. Panel copy and move were checked by reopening the destination, checking the source was retained or removed as appropriate, and verifying an unrelated file remained unchanged. The multiwindow test, including archive browsing, passed with the optional libarchive package installed.

Publishing those same bytes did not add a physical FAT/USB retest or qualify a public beta. The [disconnect incident](#physical-usb-disconnect-during-copy) remains unresolved. The revision number alone does not distinguish earlier private builds from this package; use the digest above.

## Revision 49: source and test package

An earlier [revision 49 build](https://github.com/kambuziarendal/listi/commit/ada74ccb370fadbfc55fda6c62e0dcb18f561af7) was tested as a Haiku x86_64 package; it is not the [published revision 49 HPKG](#0380-49-public-alpha). The digest above distinguishes them.

- **Local Haiku VM:** All 96 required programs passed across multiple runs of the unchanged candidate. The tab-move check failed on the first run; a later Inspector screenshot check failed while the screen blanker was active. Both passed on rerun. The installed app passed 61 self-tests and the installed multiwindow test.
- **Optional network fixture:** The FTP metadata test timed out on a passive data connection. It passed on a fresh fixture with a wider forwarded passive-port range and a higher SSH descriptor limit.
- **Linux:** 258 transfer checks passed both normally and under ASan/UBSan; the seeded parser test passed 25,000 inputs.
- **Hosted CI:** Both required checks passed on [PR #14](https://github.com/kambuziarendal/listi/pull/14). The Haiku job initially failed when copying terminal history after narrowing the window; it passed on retry. The retry does not establish why the first check failed.

None of these checks tested a physical USB disconnect. See the [hardware findings](#physical-usb-disconnect-during-copy).

## What the evidence covers

The [December 1 physical Haiku field report](https://github.com/kambuziarendal/listi/blob/haiku-native/docs/field-tests/2026-12-01/README.md)
records FAT32 transfer receipts, window focus, archive guidance and an initially
missing video thumbnail. In [the revision 9172 field
retest](https://github.com/kambuziarendal/listi/blob/haiku-native/docs/field-tests/2026-12-01/README.md#physical-retest-with-the-revision-9172-field-package),
the tester confirmed both video and image thumbnails; notification placement
remained inconsistent. These are hardware observations, not VM qualification
of a public package.

On November 30, 2026, the maintainer reported intensive use of Listi on a
physical PC running Haiku nightly. He reproduced some bugs already reported
during the audit and encountered no additional bugs in his own use. The exact
Haiku nightly build and Listi revision were not recorded in this report. This
is a field observation, not a test result for a specific beta package.

Listi has been used and tested repeatedly on a physical ThinkPad X1 Carbon
(6th Gen) running Haiku R1/beta6. Reports from hands-on use have led to fixes,
including the [revision 22 examples](#hands-on-testing-on-physical-hardware).
The [physical media reports](#physical-usb-field-report-0380-30-2026-11-25)
record specific incidents and an ext4 retest, not a count of testing sessions.

Automated Haiku tests also run in GitHub Actions, using QEMU. For example,
the [revision 46 merge run](https://github.com/kambuziarendal/listi/actions/runs/45904527947)
passed Portable and Haiku native: 91 native cases, 58 built-in checks in the
build tree and again in the installed package, and the installed multiwindow
test. [PR #7](https://github.com/kambuziarendal/listi/pull/7) records separate
network and hard-link checks outside that default inventory. These results are
version-specific; they do not establish physical power-loss durability.

## Private revision 39: terminal startup

In one Haiku R1/beta6 hrev59866+79 VM run, the terminal-dock test timed out.
The guest debugger logged a libroot mutex assertion inside `fork()`, called
from Listi’s terminal startup. The unchanged test passed on retry. This was
not a FAT or physical USB test. Intermittent terminal startup remains open;
the retry is not evidence of a fix.

## 0.38.0-37 alpha

The Haiku x86_64 package self-test passed (58 checks). In a Haiku VM, after a clean BFS unmount and remount, switching to the former background tab showed Disks instead of reopening the old path. Native folder-tabs, main-window-routing, removable-copy and operation-queue cases exited successfully. These results do not establish safe removal during writes. See the [FAT incident record](#physical-usb-disconnect-during-copy).

## 0.38.0-23 alpha

The [release notes](https://github.com/kambuziarendal/listi/releases/tag/v0.38.0-23) identify the source, package digest and checks for this revision. The package is the tested binary, not a rebuild of the documentation branch. Local native tests run inside Haiku; they are not physical USB tests or hosted CI results. In particular, a successful copy to NTFS does not establish safe removal if the mounted volume still reports “device busy.”

## Folder refresh measurements (0.38.0 development)

On Haiku R1/beta6 x86_64 in QEMU, we copied 120 files of 64 KiB into an open folder on a throttled virtual USB disk. The panel started 78 and 77 directory scans in two baseline runs, versus 30 and 31 with the [refresh change](https://github.com/kambuziarendal/listi/commit/a85d258040e8d4e185c03cdf85b4465fcffed0fb). Every copied file matched its source. This counts scans, not UI latency or elapsed copy time. Separate GUI checks covered navigation away during a copy, external folder changes, cancellation and the final listing. The built-in self-test passed 58 of 58 checks.

An earlier [qualification run](POST-HARDENING-FOLLOWUP.md) measured the median time to copy 32 small files to a fresh destination: 351 ms versus 506 ms before the journal changes. That run also covered recovery after process termination. Neither test demonstrates power-loss durability or physical USB behaviour. For hosted results, check [GitHub Actions](https://github.com/kambuziarendal/listi/actions/workflows/qualification.yml) for the exact commit.

## Hands-on testing on physical hardware

Pre-release hands-on testing on Haiku identified failures that scripted checks had missed: an attributed screenshot could not be copied to a FAT stick, Inspector could identify a PNG without drawing it after discarding a text edit, and Einn inherited an oversized window. These observations motivated the revision 22 changes; they are not physical revalidation of the new package.

### Physical USB disconnect during copy

A physical disconnect was followed by a kernel panic ([field report](#physical-usb-field-report-0380-30-2026-11-25)). Separately, a Haiku hrev59866+79 VM entered the kernel debugger inside the FAT driver during an interrupted write. Tracker passed an ordinary FAT copy and clean unmount/remount check; that does not establish how it behaves during an unexpected disconnect. Haiku [ticket #19105](https://dev.haiku-os.org/ticket/19105) documents a related, previously fixed issue, not a verified fix for this crash.

Do not deliberately unplug a drive during a transfer. If a disconnect happens accidentally, report the Haiku revision, Listi version and any debugger message already visible. Physical hot-unplug qualification remains open.

## Testing in Haiku VMs

Much of the automated stress testing is LLM-assisted and runs in Haiku VMs. In the historical records below, “native” means the tests ran inside Haiku; it does not identify a bare-metal test. The commands later in this document are instructions, not additional results.

### 0.36.1-3 package results

The [candidate HPKG](https://github.com/kambuziarendal/listi/releases/tag/v0.36.1-3) was installed on Haiku R1/beta6 x86_64 in a VM (hrev not recorded). The installed executable matched the tested build. All 71 native test cases and 58 built-in checks passed. The VM record also mentions the cases below. The record does not give separate outcomes for them.

| Additional check (same package and VM) | Individual outcome |
| --- | --- |
| Full destination disk | Not individually recorded |
| Change folder contents during a copy | Not individually recorded |
| Rename and undo | Not individually recorded |
| Restore files with colliding names from Trash | Not individually recorded |

The installed app refused a move between disks. During an explicit copy, disconnecting the virtual USB device late in the write left the job pending for over 100 seconds, even after cancellation was requested. It did not report success. After cold restart, the original, an unrelated destination file and an earlier completed copy matched their expected bytes. This was a virtual USB disconnect, not the [physical USB test](#physical-usb-disconnect-during-copy).

### 0.35.0 package results

The [published HPKG](https://github.com/kambuziarendal/listi/releases/tag/v0.35.0) is the exact package tested on Haiku R1~beta6 hrev59866+79, x86_64, with GCC 13.3.0. Its tag identifies the source; the default branch includes newer documentation than the copy inside the package.

- All 71 default native audit cases passed. The build-tree self-test and the installed self-test each passed 58 of 58 checks; the executables matched byte for byte.
- The installed GUI switched through all four workspaces. A two-panel copy preserved the expected bytes. Selecting `*.txt` previewed two matches; copying the selection transferred only those two entries and left all originals intact.
- This was one disposable VM, not a physical-device pilot, an extended soak test, a same-version upgrade test or a fresh real-server network test.

## Native regression audit and smoke test

Build inside Haiku x86_64 with the dependencies listed in the
[README](../README.md#build-from-source), using a disposable test profile with Haiku's
`app_server` running. The full audit exercises optional features too: install
the p7zip native engine, LHA and ARJ tools and the package providing
`cmd:pdftoppm` for archive and preview coverage.

From a clean checkout:

```sh
make audit >native-audit.log 2>&1
```

This builds the application, links and runs all cases in the runner's required
list, and finally runs the build-tree `Listi --self-test`. Check the exit
status of **make**; a build error, missing required case or object, failed
assertion, timeout or failed self-test makes the audit fail. The log records
the selected set, compiler version, OS, system packages and Git revision and
working-tree status. Use a clean Git checkout (with Git installed) for
version-pinned evidence. An exported source tree reports its revision as
unknown. Keep the log even on failure; tests after the first failure have
not run. A case passing means the executable exited successfully; any optional
subchecks it explicitly skipped are not verified. This is not an installed-package
or network qualification.

For a quick iteration, or to rerun selected cases:

```sh
make test
make audit TESTS="selection-model search-filters"
```

`make test` builds and runs only the built-in smoke test. A focused audit still
ends with the self-test but does not qualify the full suite. To check the
failure path in a disposable checkout, request `TESTS=no-such-case`; make
must exit nonzero. To exercise a failing executable without touching any
existing assertion, create `tests/intentional-failure.cpp` containing only
`int main() { return 1; }` and select `TESTS=intentional-failure`; this
must also exit nonzero without printing a final pass.

After building, `python3 tests/run-native-audit.py [case ...]` is equivalent
to the audit step without the application rebuild. It asks the native build
for its exact target, objects, compiler, include and link flags.

For the archive-input and transfer-preflight regressions, run:

```sh
python3 tests/run-native-audit.py archive-copy-inputs transfer-preflight file-clipboard shelf
```

The archive test also exercises the separate Extract command. To include real
hard-link aliases, point `LISTI_ARCHIVE_ALIAS_DIR` at a disposable directory
on a mounted test image. Provide two pairs of empty files: `original.zip`
hard-linked to `other.zip`, and `plain.7z.002` hard-linked to `payload.bin`.
The test writes archive bytes through these names. The preflight test checks
that a window can process Cancel while its worker is reading a merge tree.

For the restore, search and partition-list checks, run
`file-operation-faults`, `pane-search-list` and `disk-actions` with the
same runner. The disk test uses a disposable filesystem image, not a USB device.

The pre-merge candidate following `e0bd3b4` was tested locally on Haiku
R1/beta6 x86_64 in QEMU. Nineteen selected native programs and all 58
built-in checks passed. The observations below are from the build tree, not
GitHub Actions, an installed package, or a physical USB device.

| Workflow | Failure and recovery observed |
| --- | --- |
| Archive Copy and Extract | A collision on a later member stopped the first replacement too. The ZIP bytes and member list were unchanged. Real hard-link aliases on ext2, including a middle 7z part, were protected; a nested target swapped while queued was rejected with the source fingerprint unchanged. An independent replacement and extraction to a new folder succeeded. |
| Pane search | On a transient I/O error, two of three hits were selectable and the pane reported partial results. A replaced or vanished hit was not selectable. Reload recovered all three. |
| Trash restore | Swapping the parent for a different directory at the confirmed path left the payload and original-path metadata in Trash. A fresh confirmation restored the payload to the newly confirmed directory. |
| Local transfer preflight | For 128 and 4,096 files, with and without an overlap, the window thread never opened the incoming merge tree for enumeration. It handled Cancel during a paused worker scan. Cancellation and overlap both left the first output unwritten; disjoint mixed paste succeeded in the clipboard case. |
| Disk list | Dropping the partition offset on both mounted and unmounted fixture rows produced a visible reload message instead of a selectable disk. Reload returned the full identity; the normal mount and unmount checks passed. |

The separate Linux portable run passed 89 transfer checks both normally and
under ASan/UBSan, plus 25,000 seeded parser inputs. No physical disconnect or
power-loss test is included.

### Archive selection and transfer retries

Run these native cases against the same build:

```sh
python3 tests/run-native-audit.py archive-panel-version archive-jobs archive-copy-inputs virtual-operation-faults file-operation-faults
```

- `archive-panel-version` replaces the ZIP behind a displayed root or subfolder, or just a middle part of a split archive. It checks the pane commands, clipboard, drag, absence of output, and both ZIPs' contents before and after an explicit reload and reselection.
- `archive-jobs` makes the second of three references from a native file picker unreadable. It checks that the ZIP is unchanged and reopens it after a successful retry to verify all chosen files and the original member.
- `archive-copy-inputs` and `virtual-operation-faults` count staging writes for a second, 1 MiB file after Skip All. The first uses a real ZIP; the second uses a simulated SFTP provider, not a live server. If the second target is free, the same tests require a real staging attempt, an explicit error on injected ENOSPC, and a complete copy on retry.

The destination-view regressions use two ZIP archives with the same path and
different contents. Flat View transfers and incoming drops must use the version
shown by the receiving pane or Miller column. The external-editor tests check the
file reference handed to a simulated editor and reopen the ZIP after an automatic
save. The archive jobs tests cover cancelling format inspection before a picker
or name dialog opens, and rejecting a changed archive on submission.

Full package qualification builds a disposable ext2 image with real hard links
on the Linux host. The Haiku runner mounts private copies for the archive alias,
Trash and Inspector hard-link tests. The gate requires receipts for both pairs, the outside third
link, and the *observed* presence or absence of the Tracker attribute. An ext2
test with no such attribute is not evidence that it was written there: genuine
Tracker restore-path strings are checked separately on the native Trash volume.

### Hard links and Tracker Trash

Tracker stores the original path as a typed attribute on the inode. Two names
of the same file cannot safely record two different paths there. Listi
therefore refuses to trash or restore a multiply linked non-directory entry,
rather than overwrite or clear a sibling's metadata. This does not prevent
trashing a directory that contains hard links: the restore path belongs to
the directory entry being moved, not its children.

On a disposable Haiku R1/beta6 x86_64 VM, BFS supported the typed attribute
and native Trash but did not create a hard link. On each of the ext2 and ext4
images, three prelinked names shared one inode, but writing and reading back the Tracker string did
not work and the native Trash lookup returned entry not found. On FAT, Trash
lookup succeeded but typed attributes and hard-link creation did not. On NTFS,
none of the three probes succeeded. We did not find the whole combination
on these five volumes. Other drivers were not tested;
the guard uses the observed link count, not a filesystem-name allowlist.

For Shelf collections, run:

```sh
python3 tests/run-native-audit.py shelf shelf-collections shelf-collections-window
```

To test a restart and mount cycle, use a disposable BFS
volume and keep the test program and settings file on a different volume. With
the fixture mounted, run `shelf-collections --save-reference STORE FILE`.
Run `shelf-collections --check-reference STORE FILE ready` from a separate
process. Unmount the fixture and check for `missing`. Mount an unrelated BFS
volume with the same label and filename: the reference must still be missing
and the decoy file unchanged. Unmount it. After remounting the original on
the same device path, check for `ready` again using the current absolute file
path. Use the full path to the test binary in `build/native-audit-tests`.

Network integration tests require disposable local services and explicit fixture
setup. These are not part of the default `make audit` set. Diagnostic probes under
[`tests/probes`](https://github.com/kambuziarendal/listi/tree/haiku-native/tests/probes) have historical reproduction exit meanings and
must not be mistaken for normal passing regressions.

### Inspector, Quick view and native source editing

After building on Haiku, run the inspector tests against the linked native
objects. PDF page tests require `pdftoppm`; media support depends on the codecs
and audio output present on the test machine.

```sh
python3 tests/run-native-audit.py inspector-content inspector-document inspector-editor inspector-photo
```

Also test the installed app with disposable files:

1. In each workspace select a source and use **Listi > Quick view**. In a
   two-panel workspace try both active panels. Change the selection, then
   toggle Quick view off. Both original paths and selections should survive;
   Space must still select. A permanent Inspector and a temporary Quick view
   should not change one another's saved settings.
2. Preview a script, HTML and Markdown. None should execute. Choose **Edit**,
   change the draft, then select another file in the main window. Try both the
   main window's Quit and app-level Quit: an unsaved draft must stay open.
   Exercise Find/Replace, undo/redo, go to line, wrap, Save and Cancel. Check
   the original bytes, line endings and a typed BFS attribute after saving.
   Try a read-only file, random bytes, a truncated preview and an unknown
   extension. A rejected edit must not change the source.
3. While a draft is open, change the source externally or replace the entry
   with a different file at the same path. A failed save must preserve the
   other file and the draft. The document tests also inject sync failures and
   check restoration or retention of the original-byte recovery file.
4. Inspect an image at fit and at actual size, then zoom and drag. Try a JPEG
   with known camera and GPS attributes. Coordinates must not appear until
   requested. Switch quickly between an image, a PDF and text; late replies
   must not replace the current preview.
5. Select audio/video without starting playback, play and stop an inline sample,
   and open a local clip in **MediaPlayer**. Try an unavailable codec or audio
   device separately. Seeing a frame is not evidence of audible output.

### Tvískipt and Smiðja function buttons

With both panes open, select files and toggle **View > Show function buttons**.
Check that the bank hides and returns without changing the window frame, active
pane, selection, or command field, with the bank at the top and at the bottom.
Hide the bank, make the window too small for it, and enable **View > Show function buttons** again.
Check that configured actions remain available in **View > Function actions** without enlarging
the frame. Restart Listi to check that the toggle is remembered independently
of Smiðja. Run the `preferences-state` native test for settings compatibility.

### Flat View

Run `python3 tests/run-native-audit.py flat-view file-search live-search shelf`.
The Flat View fixture scans local files with duplicate
names and a directory-link cycle. It injects an unreadable branch, exercises
filtering and frozen Shelf selection, and stops a deliberately paused scan.
For a manual workspace check, select files in either panel, set a panel filter,
and choose **View > File view > Flat View**. Confirm that results appear in
that panel without opening a window, and the opposite panel remains usable.
In the installed app, include duplicate names in two subfolders, an extensionless
README, mixed-case extensions and files of different dates and sizes (e.g. 2
and 10 bytes). Click each of the five headings twice. Check both directions,
path-based ties and the extensionless group. Select one duplicate before
sorting, then copy its full path to confirm the selection still targets it.
Choose the original view in the panel selector and check that its selection and filter are restored.

### BFS attribute columns

Run `python3 tests/run-native-audit.py attribute-columns attribute-columns-ui file-properties properties-faults`.
The UI fixture opens Properties and two panes looking at the same folder. It
checks stored, empty and missing values, adds a second column without touching
an open edit draft, then sorts and clears the columns. Clearing restores the
original pane view without changing the other pane. The separate attribute
test creates and removes its own disposable BFS index.

### File operation fault and job-result tests

On Haiku, run `python3 tests/run-native-audit.py file-operation-faults operation-queue bulk-rename`
after building. These tests use disposable entries to check staged output after
short/interrupted writes, permission errors during writing or source removal,
partial batches and job results when UI notifications are delayed or lost.
To check the interval before an operation is queued, also run
`main-window-routing selection-model file-drop`. The fixtures keep a scanned
row selected while replacing the entry at that pathname. File actions must
refuse the replacement without clearing the preceding clipboard.

Injected syscall failures also run when normal permission bits alone would not
prevent the test user from writing.

### Bulk rename and undo

Exercise edits, manual overrides, swaps and chains from Files > Bulk rename.
Preview and Close must not write. Apply a valid plan, read back the actual
names, bytes and typed BFS attributes, then choose the **Undo bulk rename**
entry in **Files** and repeat the readback. Keep an unrelated file in the folder throughout.
Check a stale source and a target occupied after preview; neither may be
silently renamed or overwritten. Cancel at a partial stage and interrupt a
separate disposable test process; inspect the reported per-file outcome and
recovery record rather than inferring success from a new name alone.
Run `python3 tests/run-native-audit.py file-history rename-date-window bulk-rename bulk-rename-window operation-queue` on a private Haiku build. Use
a writable fixture on the boot BFS volume: undo and redo ordinary renames and
a same-volume move, then occupy the destination or substitute a byte-identical
source before each direction. Verify the unrelated file by node and contents.
Undo a partly skipped move and check that only delivered files move back.
Check the eleventh job evicts the oldest step, a new successful job cuts redo,
and Command+Z in a text field changes text, not file history.

On Haiku R1 beta 6 (hrev59866+79, BFS in QEMU), the two-writer test
confirmed that rename can replace the entry installed after exclusive create.
For single local Rename, try both a file and a populated folder. With an unused
name, verify success, the original node and BFS attributes at the new name,
and unchanged contents. With an occupied name, verify refusal, no Replace
prompt, and unchanged entries at both names. This check does not promise
protection from another writer creating the target between check and rename.

**FTP and FTPS:** Use a writable test account. Try to upload to both a free
name and a name occupied by a file with different bytes. Verify refusal
before any remote mutation, no stage or new name, and unchanged bytes at
the occupied name. As a read control, download the existing file and compare
its contents. An earlier pyftpdlib control accepted RNTO over an existing
file; the client must not rely on the server to reject that operation.

**Recovery from earlier builds.** An interrupted rename from an older build may have left a hidden
`.listi-recovery-rename-*` review record in the affected folder. Open **Listi → Review interrupted
operations…** to see the journal path and check its identity before reading
it. It records
the frozen folder, planned names, entry identities and each flushed rename
intent, including rollback. An intent does not prove that a rename took
place. Show hidden files, inspect the original, target and temporary names,
and compare their current filesystem identities with the record. If an
identity is absent, ambiguous, or on a remounted/reassigned device, do not
guess. Keep the record and entries until the correct mapping is confirmed.
Listi never replays the record or deletes unrelated entries on restart.
A successful filesystem flush is not a guarantee against power loss.

### Moving between volumes

A local Move across filesystem devices copies each verified root, then retains
the original in its source volume's Trash. Unsupported source Trash and
interrupted transfers must leave the source untouched. Exercise regular files
and directory trees, and separately test archive-member moves, Copy between the
same two volumes and same-volume Move. Removable regular-file streaming can
withdraw from blocked reads, writes and flushes. Filesystem metadata and
directory enumeration calls do not have the same cancellation guarantee.

The opt-in native test uses a writable volume distinct from `/tmp`:

```sh
LISTI_TEST_VOLUME=/path/to/test-volume python3 tests/run-native-audit.py cross-volume-move
```

Use a dedicated disposable volume for disk-full checks. Never fill an
ordinary working volume to exercise a failure path.

### Recovering a staging directory

A failed archive operation reports if Listi cannot remove its staging folder.
On restart, **Listi → Review interrupted operations…** reads Listi's
private stage and bulk rename inventory without probing affected volumes.
**Check local paths** optionally checks whether an entry and its parent still
match. The review can be closed while a check is pending. It never resumes, relocates or
deletes an entry. A missing or substituted name is not safe to reuse.
A match is only advisory, especially after devices are remounted.
In the destination you can also look for hidden `.Listi-archive-stage-*` directories
in the affected destination. The name alone does not establish ownership.
Inspect the contents and compare them with the source and destination before
removing anything. Listi does not delete staging-looking names on restart.
Only identities belonging to live operations are excluded from listings and
search. Regular-file staging can leave `.listi-copy-*` files when driver I/O
remains pending after cancellation; check them after reconnecting.

### Staging capacity

Network and archive spools, decoded 7z data, private archive copies and
Listi-controlled writer outputs check the live available capacity of the
backing volume before growing staged files. Multiple temporary files on the
same volume draw on the same available space. The reserve is 0.25% of volume
capacity, at least one volume block and at most 16 MiB. Haiku growth
checks also leave a 256 KiB allowance for filesystem preallocation and
extent metadata. Known transfer
lengths also bound actual spooled bytes. There is no fixed maximum file size
introduced by the reserve.

The external LHA and ARJ codecs own their scratch writes. Listi checks the
shared reserve before launch, while waiting and before accepting output, and
stops the codec if space runs low. Haiku does not provide the per-child file
size resource limit needed to guard each external write. Other processes
and buffered filesystem metadata may also allocate between checks. This is
not a global filesystem quota or a guarantee against every full-volume
event.

The opt-in `staging-budget` test requires a disposable BFS volume of at most
128 MiB, separate from `/tmp`. It writes real data into two files until the
shared reserve rejects more bytes. Never point it at a working volume.

## Native release evidence

Run `make audit` on Haiku in a clean checkout. An opt-in local alternative
uses a disposable QEMU overlay of an existing Haiku image with SSH, compiler
and Listi build dependencies already installed:

```sh
python3 tests/run-ephemeral-audit.py --base /path/to/haiku.qcow2 \
  --key /path/to/private-test-key --output /path/to/new-audit-output
```

The runner exports and verifies the committed source, records logs, uses
loopback-only SSH and discards the overlay. `--preflight` verifies boot and
export without compilation. It does not configure hosted CI. Run
`make audit-sanitize fuzz-parsers` separately on a POSIX host with ASan/UBSan
support for the portable transfer fault suite and seeded URL/digest tests.

Save the complete native log and
process status. For an exported tree, pair the log with the exported commit
and a verified file manifest, since Git metadata is not included. The runner
reports the source revision when available, executable digest, compiler,
selected cases and package inventory. Check fixture output for explicit skips,
particularly when a case needs a second volume or optional archive tooling.
Run the opt-in network suite separately against disposable servers for each
protocol you intend to qualify.

Build the package separately, record the HPKG digest, install it on the test
system, confirm the installed executable digest and repeat the relevant
app self-tests and UI operations against that executable. QEMU exercise with
USB hot-unplug is not a physical test. Record physical combinations separately,
using normal copies, clean eject, remount and content comparison. Never deliberately disconnect physical media during a transfer. A passing
source audit alone does not qualify an installed artifact, another architecture,
another filesystem, or physical device behavior.

## UI and package checks

Automated tests do not replace installed-package checks in Haiku. Relevant
workflows should also be exercised through the interface, including conflicts,
cancellation, compact windows, light/dark appearance, workspace switching and
settings compatibility. A source-built executable and an installed package are
separate artifacts and should be identified separately.

## Verification limits

- A test source or a previous successful run is not a fresh qualification of the
  current checkout. Record the commit, binary and environment for each run.
- Results do not cover every removable device, filesystem, NAS, server or WAN
  condition. Archive capabilities depend on installed engines.
- Concurrent edits, partial moves and power loss require special care; Listi is
  not a transactional backup system and does not promise universal undo.
- Performance claims need documented hardware, datasets and cache conditions.

For behaviour and known limits, see the [workflow guide](GUIDE.md).

## Reporting a problem

[Open an issue](https://github.com/kambuziarendal/listi/issues) with the Listi and
Haiku versions, exact reproduction steps, error messages and whether files were
changed or left in a partial state. Prefer a minimal synthetic example. Do not
include passwords, private filenames or private file contents in a public report.

For the optional host-driven network interruption matrix, set
`LISTI_NETWORK_TEST_BINARY` to the absolute path of the freshly linked
`network-interruptions` test in the Haiku guest. Set
`LISTI_NETWORK_KNOWN_HOSTS` to the guest's known-hosts file for the disposable
SFTP fixture. This avoids testing a binary left by an older checkout.

### Folder history through a store disconnect

In a disposable Haiku guest, configure a test source, save at least two versions
and confirm the source pane shows their count. With the history browser closed,
temporarily take only the test store offline. Leave and revisit the source
without restarting Listi: the badge must say unavailable, not zero versions.
Open it to check the explanation. Return the same store, navigate to an
unconfigured folder and back in the same window: its count must recover without
switching applications. In the neighbouring preview, step to the older version
and back; closing it must return the previous folder without writing either one.

### Physical USB field report: 0.38.0-30, 2026-11-25

The tester unplugged the stick during Copy and dismissed the visible errors. The file remained red with “Needs attention”. Screenshots in the open folder could still be viewed. Attempting to open another folder on the disconnected stick was followed by a Haiku kernel panic. The photographed trace shows a directory reader, Listi directory scan frames and the FAT filesystem path. The root cause and exact FAT variant are not established. No post-remount checksums or BFS outcome were reported. Physical disconnect qualification failed; beta remains on hold pending a fix and hardware verification.

### Second physical USB field report, 2026-11-25

During another transfer **to** the USB stick, the tester removed it and Listi froze. MímisSendir also crashed. The tester could switch to the workspace containing Telegram but not back, could not take a screenshot, and reported that Telegram subsequently crashed. The photo records the unsent account, not a debugger trace. The installed Listi revision, kernel state, file integrity and cause are unknown. Record this separately from the earlier panic and the ext4 reports. Beta remains blocked. Investigate on a disposable Haiku VM before requesting another hardware disconnect.

A separate disposable Haiku R1~beta6 VM (hrev59866+79) running the installed
0.38.0-33 package entered the kernel debugger during an interrupted FAT USB
write. The captured serial trace shows a kernel page fault during
`dosfs_write` under Listi's `_kern_write`. This is not a returned I/O error:
Listi cannot acknowledge it, retry it, or restore the desktop. This finding
does not identify what happened on the tester's second physical run, establish
a problem with ext4, or demonstrate that Listi alone triggers the fault. Do not
request another physical disconnect as a routine beta check on this system.

Physical retest reported on 2026-11-25: copying to ext4 and deleting on ext4 worked, and a newly mounted volume appeared immediately in an open @disks panel. This does not verify interrupted USB writes.

On hrev59866+79, installed Listi -36 moved two affected browser windows to
Disks after a normal BFS image unmount and kept an unrelated window in place.
A suspended tab, however, reopened the old path after remount. In a separate
Tracker observation a normal RAM-disk unmount entered the kernel debugger
during window-state saving. That was not a FAT write or a physical USB test;
it does not establish a common cause.
