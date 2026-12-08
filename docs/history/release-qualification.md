# Release qualification and hardware evidence

Numbers below belong to the specified build, fixture and test inventory. See the [current package summary](../VERIFICATION.md) before comparing results.

## Subtitle provider field check

Separate live checks for *Sintel* saved Norwegian captions from Wikimedia Commons and Spanish captions from Internet Archive, with 26 timed cues in each file and the local video unchanged. The [download-dialog regression](https://github.com/kambuziarendal/listi/blob/80a884bd74be129e7137fec05487be13c499c575/tests/subtitle-download-window.cpp) covers provider selection, explicit save, occupied names and changed files. Neither result establishes availability for other titles.

## 0.38.0-51 public alpha

The [revision 51 prerelease](https://github.com/kambuziarendal/listi/releases/tag/v0.38.0-51) was built from [5e5effa](https://github.com/kambuziarendal/listi/commit/5e5effaf7083bb05cd18c63af5feebb808ca7011). The x86_64 HPKG is 4,456,546 bytes; SHA-256: `96d0fd1e9d0e1715808bf1ca60972fbcdb17b9cffda2fbb27158e1de62e20085`.

All 103 required native suites passed on Haiku R1/beta6 x86_64 in QEMU, followed by 62 self-checks in the installed package. Installed checks included two-panel file transfers, opening ordinary text on a mounted FAT image, independent browser windows, selectable operation reports and decoder-backed video thumbnails. These were virtual disks, not physical USB disconnect tests. The folder player and EPUB reader were separate development work at the time, not features of this HPKG.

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

<a id="revision-49-source-and-test-package"></a>

### Earlier private build with the same revision number

An earlier [revision 49 build](https://github.com/kambuziarendal/listi/commit/ada74ccb370fadbfc55fda6c62e0dcb18f561af7) was tested as a Haiku x86_64 package; it is not the [published revision 49 HPKG](#0380-49-public-alpha). The digest above distinguishes them.

- **Local Haiku VM:** All 96 required programs passed across multiple runs of the unchanged candidate. The tab-move check failed on the first run; a later Inspector screenshot check failed while the screen blanker was active. Both passed on rerun. The installed app passed 61 self-tests and the installed multiwindow test.
- **Optional network fixture:** The FTP metadata test timed out on a passive data connection. It passed on a fresh fixture with a wider forwarded passive-port range and a higher SSH descriptor limit.
- **Linux:** 258 transfer checks passed both normally and under ASan/UBSan; the seeded parser test passed 25,000 inputs.
- **Hosted CI:** Both required checks passed on [PR #14](https://github.com/kambuziarendal/listi/pull/14). The Haiku job initially failed when copying terminal history after narrowing the window; it passed on retry. The retry does not establish why the first check failed.

None of these checks tested a physical USB disconnect. See the [hardware findings](#physical-usb-disconnect-during-copy).

## What the evidence covers

The [December 1 physical Haiku field report](field-tests/2026-12-01/README.md)
records FAT32 transfer receipts, window focus, archive guidance and an initially
missing video thumbnail. In [the revision 9172 field
retest](field-tests/2026-12-01/README.md#physical-retest-with-the-revision-9172-field-package),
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

An earlier [qualification run](post-hardening-followup.md) measured the median time to copy 32 small files to a fresh destination: 351 ms versus 506 ms before the journal changes. That run also covered recovery after process termination. Neither test demonstrates power-loss durability or physical USB behaviour. For hosted results, check [GitHub Actions](https://github.com/kambuziarendal/listi/actions/workflows/qualification.yml) for the exact commit.

## Hands-on testing on physical hardware

Pre-release hands-on testing on Haiku identified failures that scripted checks had missed: an attributed screenshot could not be copied to a FAT stick, Inspector could identify a PNG without drawing it after discarding a text edit, and Einn inherited an oversized window. These observations motivated the revision 22 changes; they are not physical revalidation of the new package.

### Physical USB disconnect during copy

A physical disconnect was followed by a kernel panic ([field report](#physical-usb-field-report-0380-30-2026-11-25)). Separately, a Haiku hrev59866+79 VM entered the kernel debugger inside the FAT driver during an interrupted write. Tracker passed an ordinary FAT copy and clean unmount/remount check; that does not establish how it behaves during an unexpected disconnect. Haiku [ticket #19105](https://dev.haiku-os.org/ticket/19105) documents a related, previously fixed issue, not a verified fix for this crash.

Do not deliberately unplug a drive during a transfer. If a disconnect happens accidentally, report the Haiku revision, Listi version and any debugger message already visible. Physical hot-unplug qualification remains open.

## Testing in Haiku VMs

Much of the automated stress testing is LLM-assisted and runs in Haiku VMs. In the historical records below, “native” means the tests ran inside Haiku; it does not identify a bare-metal test. The [test procedures](../development/TESTING.md) are instructions, not additional results.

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


## Additional pre-merge VM and portable results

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

## Physical USB field report: 0.38.0-30, 2026-11-25

The tester unplugged the stick during Copy and dismissed the visible errors. The file remained red with “Needs attention”. Screenshots in the open folder could still be viewed. Attempting to open another folder on the disconnected stick was followed by a Haiku kernel panic. The photographed trace shows a directory reader, Listi directory scan frames and the FAT filesystem path. The root cause and exact FAT variant are not established. No post-remount checksums or BFS outcome were reported. Physical disconnect qualification failed for that build; at the time, a fix and hardware verification were required before beta.

## Second physical USB field report, 2026-11-25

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
