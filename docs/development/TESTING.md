# Testing Listi

Run only on disposable data. The [release evidence](../VERIFICATION.md) records completed runs; commands here describe how to obtain new evidence.

## Native regression audit and smoke test

Build inside Haiku x86_64 with the dependencies listed in the
[README](../../README.md#build-from-source), using a disposable test profile with Haiku's
`app_server` running. The full audit exercises optional features too: install
the p7zip native engine and the LHA and ARJ tools for archive coverage.
The 6466 package itself requires `lib:libarchive >= 13`, `cmd:mutool` and
`cmd:pdftoppm`; these are runtime dependencies, not optional test fixtures.

From a clean checkout:

```sh
make audit >../native-audit.log 2>&1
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

Use `make audit-sanitize fuzz-parsers` on a POSIX host for the portable fault and seeded parser checks. Do not count those as Haiku results.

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

### Archive selection and transfer retries

Run these native cases against the same build:

```sh
python3 tests/run-native-audit.py archive-panel-version archive-jobs archive-copy-inputs virtual-operation-faults file-operation-faults
```

- `archive-panel-version` replaces the ZIP behind a displayed root or subfolder, or just a middle part of a split archive. It checks the panel commands, clipboard, drag, absence of output, and both ZIPs' contents before and after an explicit reload and reselection.
- `archive-jobs` makes the second of three references from a native file picker unreadable. It checks that the ZIP is unchanged and reopens it after a successful retry to verify all chosen files and the original member.
- `archive-copy-inputs` and `virtual-operation-faults` count staging writes for a second, 1 MiB file after Skip All. The first uses a real ZIP; the second uses a simulated SFTP provider, not a live server. If the second target is free, the same tests require a real staging attempt, an explicit error on injected ENOSPC, and a complete copy on retry.

The destination-view regressions use two ZIP archives with the same path and
different contents. Flat View transfers and incoming drops must use the version
shown by the receiving panel or Miller column. The external-editor tests check the
file reference handed to a simulated editor and reopen the ZIP after an automatic
save. The archive jobs tests cover canceling format inspection before a picker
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

In the hard-link probe documented by December 3, 2026 (disposable Haiku R1/beta6 x86_64 VM), BFS supported the typed attribute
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

1. In each workspace select a source and use **View > Quick view**. In a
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

With both panels open, select files and toggle **View > Show function buttons**.
Check that the bank hides and returns without changing the window frame, active
panel, selection, or command field, with the bank at the top and at the bottom.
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
The UI fixture opens Properties and two panels looking at the same folder. It
checks stored, empty and missing values, adds a second column without touching
an open edit draft, then sorts and clears the columns. Clearing restores the
original panel view without changing the other panel. The separate attribute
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

Exercise edits, manual overrides, swaps and chains from Files > Files and folders > Bulk rename.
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

**Exact-name FTP and FTPS uploads:** Use a writable test account. Request both a free
exact name and an exact name occupied by a file with different bytes. Verify refusal
before any remote mutation, no stage or new name, and unchanged bytes at
the occupied name. As a read control, download the existing file and compare
its contents. An earlier pyftpdlib control accepted RNTO over an existing
file; the client must not rely on the server to reject that operation.

**Recovery from earlier builds.** An interrupted rename from an older build may have left a hidden
`.listi-recovery-rename-*` review record in the affected folder. Open **Listi > Jobs > Review interrupted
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
On restart, **Listi > Jobs > Review interrupted operations…** reads Listi's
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

<a id="native-release-evidence"></a>

## Run the installed package gate

Use a clean checkout, Python 3, QEMU, OpenSSH, zstd, e2fsprogs and dosfstools on a disposable Linux host.
Never use an unreviewed checkout on a persistent workstation or runner: the
orchestration scripts themselves run on the host. The public CI workflow uses
GitHub-hosted throwaway runners only, never a persistent self-hosted runner,
never pull_request_target. No deployment rights, write tokens, secrets,
agent forwarding, caches or reusable host credentials are needed.

Hosted CI needs no repository variables: it fetches the public x86_64 beta6
guest and its public guest-only SSH test identity from
[anyvm-org/haiku-builder v2.0.3](https://github.com/anyvm-org/haiku-builder/releases/tag/v2.0.3).
Both SHA-256 digests are pinned in `ci/fetch-public-fixtures.sh`. Never use
this identity for other guests or services. The first boot of the disposable
overlay has outbound NAT to install test dependencies; that script, like the
rest of the PR, is not trusted host code. After a clean poweroff the same
overlay boots with restricted networking for source export, build and tests.
The workflow uploads an early preflight log even if fixture validation fails.
Package versions resolved at provisioning time are recorded in the native audit.

To run this same lane locally in a clean checkout on a disposable Linux host:

```sh
fixture=$(mktemp -d)
bash ci/fetch-public-fixtures.sh "$fixture" &&
python3 tests/run-ephemeral-audit.py --base "$fixture/haiku.qcow2" \
  --key "$fixture/guest-identity" --output "$fixture/evidence" \
  --provision-public-fixture --qualify-package
```

Alternatively prepare a powered-off **test-only** standalone qcow2 image (no backing file)
with a fresh Haiku x86_64 installation, GUI app_server, OpenSSH, GCC, Python
3, Make, Haiku build tools, development headers and required optional codecs.
See [native build dependencies](#native-regression-audit-and-smoke-test).
Enable SSH for account `user` with a dedicated key pair for this image only.
The base should not contain Listi, prior checkouts, personal credentials,
host mounts or user data. Verify locally before using it as a public fixture:

```sh
test -z "$(git status --porcelain)" && \
python3 tests/run-ephemeral-audit.py --base /path/to/haiku.qcow2 \
  --key /path/to/fixture-only-key --output /path/to/new-evidence --qualify-package
```

This exports committed source, compares the source-file SHA-256 manifest in
the guest, builds and runs the full native audit with its built-in self-test,
rejects explicit skipped cases, builds a new HPKG, installs it *in the overlay*,
compares both installed package and executable byte-for-byte with the build,
checks that Listi supports Folder without becoming its default handler, compares
the packaged release and safety documents, and reruns the installed self-test.
The installed multiwindow test covers startup and relaunch, a window's
`hey` selection, a grouped file Undo/Redo, detach and closing the last window.
The installed selection test reads all three shell recipes from the packaged
[scripting guide](../user/SCRIPTING.md). It discovers one of two windows, navigates,
and passes three local paths as separate arguments to the real `ls`, including
a filename with a trailing newline.
Keep source.txt (host, QEMU, commit and source archive digest), source.sha256,
verify.log, audit.log, installed.log, installed-multiwindow.log, installed-selection.log, the tested HPKG
and result.txt. The wrapper requires one
completion per selected program, rejects failed/skipped receipts and checks the
built and installed self-test counts against the PASS lines (a gate floor of 58 each, not a published package’s exact count).
The optional `--preflight` mode validates boot and export only. A missing, incomplete, failed, focused or preflight result is not an installed
package pass. Preserve the process exit status as well as those logs. A timed-out GitHub job is not green. For local automation wrap
the command in an appropriate process-group timeout (e.g. GNU timeout 150m).
Focused or preflight-only runs are not accepted for package qualification.
Package qualification generates a prelinked ext2 image without mounting it on the
host. The native runner mounts a fresh copy for each of `archive-copy-inputs`
and `file-operation-faults`, and for the shared-file Inspector document and editor
checks. A separate disposable FAT32 image is used by `fat-move-choice`. The
archive and file-operation logs must show that both archive aliases
were tested and that refusing Trash for two linked names preserved the third.
The test records whether the Tracker string actually exists on the three-link
inode, separately from checking its value on the normal Trash volume. An absent
attribute on ext2 does not prove that a present attribute was preserved there.

Qualification artifacts are retained for 14 days and are not published as releases. Power-loss and physical USB behavior are not tested here.

## Qualify an installed HPKG on Haiku

If you are qualifying directly on Haiku instead of using the automated overlay, run the [full native audit](#native-regression-audit-and-smoke-test) on the clean release checkout and retain its log and exit status. Without changing source, run `make package`. Record the filename, `package list -i <package.hpkg>` and `sha256sum <package.hpkg>`; keep these exact bytes.

Install the HPKG with `pkgman install ./<package.hpkg>` in a disposable Haiku system or snapshot. Compare the installed package and executable to the build, check `version /boot/system/apps/Listi`, and run `/boot/system/apps/Listi --self-test`. Start the installed app outside the checkout. Switch workspaces and copy a disposable file between two panels; read both files back. Run `python3 tests/multiwindow-installed.py` and its `--selection-only` mode. Verify the grouped move by names, bytes and typed attributes; an eligible BFS replay need not preserve the inode. Record the installation, observed outcomes and untested configurations.

<a id="workflow-checks-for-the-installed-alpha"></a>

## Workflow checks for an installed package

These checks exercise user workflows; they are not a pass record. For the exact two-way sync, upgrade and archive checks run on the 6466 test HPKG, see the [installed-package receipt](https://github.com/kambuziarendal/listi/blob/8cbea7cb2c19f9f15843f5cbe3782f3eb0183bb0/testing/evidence/0.38.2-6466.md).

- Run the three examples in the installed [scripting guide](../user/SCRIPTING.md) against two windows. Verify which window answered, the resulting folder after navigation, and the exact argument bytes passed to `ls` for filenames with spaces, quotes and newlines.

- For file history, exercise a two-file move, Undo and Redo as one job. Check both names and bytes, typed BFS attributes, the unrelated target file and the behavior with an occupied name. See [file history checks](#bulk-rename-and-undo). The [installed multiwindow test](https://github.com/kambuziarendal/listi/blob/haiku-native/tests/multiwindow-installed.py) gets both selected paths through `hey`, invokes the actual Files menu commands and checks the result against the installed app.
- Run `folder-compare` and `compare-selected-copy` on Haiku. A complete plain local TAR on either side may show **Missing here** in the local folder, but must not offer a copy. Creating a local file replaces its marker; replacing the TAR must withdraw the stale markers without modifying either side.
- Run `copy-receipt`, `copy-report-history` and `operation-queue`. Reopen an interrupted **FTP download** under **Saved copies**: distinguish **Copied**, **Cancelled** and **Not processed**. Reading the report must not contact the server or retry. Start a new panel copy for missing items and use **Skip** to preserve an occupied target. Separately, **Preview retry…** for a failed **local** Copy must offer only eligible files. A changed source, replaced destination folder or occupied name must prevent the retry.

## UI and package checks

Automated tests do not replace installed-package checks in Haiku. Relevant
workflows should also be exercised through the interface, including conflicts,
cancellation, compact windows, light/dark appearance, workspace switching and
settings compatibility. A source-built executable and an installed package are
separate artifacts and should be identified separately.

## Folder history through a store disconnect

In a disposable Haiku guest, configure a test source, save at least two versions
and confirm the source panel shows their count. With the history browser closed,
temporarily take only the test store offline. Leave and revisit the source
without restarting Listi: the badge must say unavailable, not zero versions.
Open it to check the explanation. Return the same store, navigate to an
unconfigured folder and back in the same window: its count must recover without
switching applications. In the neighboring preview, step to the older version
and back; closing it must return the previous folder without writing either one.

## Host-driven interruption matrix

For the optional host-driven network interruption matrix, set
`LISTI_NETWORK_TEST_BINARY` to the absolute path of the freshly linked
`network-interruptions` test in the Haiku guest. Set
`LISTI_NETWORK_KNOWN_HOSTS` to the guest's known-hosts file for the disposable
SFTP fixture. This avoids testing a binary left by an older checkout.

See the [extended lane](CI.md#extended-explicitly-configured-disposable-environment-only) for the isolated fixture.

## Bug hunts: test the transition, not just the feature

For each affected user journey, use the installed application and follow at
least one realistic sequence **without resetting the window between steps**.
Include the relevant non-happy path (for example Discard, conflicting files
or unsupported metadata), then perform the next ordinary action. Verify both
the resulting data and what the user actually sees. A successful exit, a
correct filename or a responsive window does not prove the preview rendered.

- For Inspector: capture the initial text preview, edit and discard, select a
  known PNG, switch back to the same text and hide/show Inspector. Compare
  content, margins and scrollbars at the same panel width, and verify the file
  on disk did not change. Use real menu/pointer/keyboard input for the path
  being evaluated; scripting that bypasses the control is not UI evidence.
- For removable media: use representative files **with** native attributes,
  not just plain bytes. Check the source, destination and visible job outcome,
  including a successful job after a failed one. Distinguish VM coverage from
  physical hardware and explicitly list any untested combination.
- When a user finds something a hunt missed, retain the shortest sequence and
  a failure criterion in the relevant regression set. Report which steps were
  actually observed; do not extrapolate from an isolated feature test.
