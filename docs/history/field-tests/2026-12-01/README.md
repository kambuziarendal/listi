# Physical Haiku field report · December 1, 2026

The maintainer ran these tests in Listi on a physical x86_64 PC. The system
reported Haiku nightly **hrev60507**; an early About screenshot identified
Listi **0.38.0-9168**. The later round used fixtures supplied for private
build **0.38.0-9171**. The screenshots below do not show the installed package
revision or digest. The original observations and the later revision 9172
retest are recorded separately below. Neither is an emulator result.

## Findings at a glance

These numbers identify private field builds, not public releases. “Retest needed” means there is no later physical result in this report.

| Observation | Last reported on the physical PC | Outcome |
| --- | --- | --- |
| FAT32 move and return | 9168 to the 9172 round | The later receipt distinguished “copied instead” from “moved”; no independent byte/attribute comparison was reported. Double-clicking text failed; **Open with** worked. |
| ZIP member guidance and notifications | 9172 | The message identified the member and how to open it. Placement across windows still needed a retest. |
| Picture and video thumbnails | 9172 | Both appeared for the supplied fixtures. This checks thumbnail display, not playback. |
| Focus and conflict layout | 9173 | The tester observed a difference between stacked and detached Operations and found conflict choices hard to scan. The proposed retest below is not a pass. |
| Archived HPKG and single-panel Move action | Earlier round | No post-fix physical result recorded. |

## Moving a text file to FAT32 and back

1. On `-9168`, the tester **moved** `TEST.TXT` from Haiku to the FAT32 test
   volume, then **copied** it back to `/boot/home/TEST.TXT`. The return copy
   reported one completed, none skipped, no errors. No byte-for-byte comparison
   was reported.
2. After editing and saving the returned file, moving it out again failed
   while preserving `BEOS:TYPE`. The earlier diagnostic said “Read-only file
   system”; that message alone did not establish that the volume was read-only.
   In the later round, Move #1 explicitly named the attribute, said the original
   was retained and suggested using Copy. One failed job produced repeated
   explanations.
3. With a different file, `ANDRE.TXT`, Move #5 to the test volume reported
   **one completed, zero errors**. Listi said the original was in the source
   Trash. The tester saw the successful job above “Earlier error”.
4. Moving `ANDRE.TXT` **back** was a different failure: Move #6 reported
   **zero completed, one error**, because the test volume, now the source, had
   no supported writable Trash. Listi said “Nothing was deleted.” The status
   line showed a failed move, but the prominent explanation still named
   `TEST.TXT` and Move #1; the reason for #6 appeared twice in the activity
   log. The screenshot does not establish whether #6 created a destination copy.

[Screenshot: the successful outward move and the failed return](move-return.jpg).
These were mounted-volume operations, not a USB disconnect or power-loss test.

## Opening files and finding the current message

With the browser and Operations stacked, the tester double-clicked
`tekst æøå` inside a ZIP while the old Move #1 error was still present.
Operations came forward. “Needs attention” showed the old FAT32 error; the
instruction to copy the archive entry locally appeared only at the bottom.
Without a stack, Operations did not take focus. The local text copy opened
in the text editor and showed the correct contents.

[Screenshot: the old error above the new archive guidance](archive-notice.jpg).
Earlier in the same hardware session, the tester also reported that opening
an HPKG **inside an archive** did not launch the package installer, and that
the single-pane **Einn** layout offered **Move right** despite having no
right-hand pane. No post-fix physical result for either is claimed here.

## Video thumbnail versus Quick view

In a local folder with **Thumbnails** selected, `Kontroll.png` showed the
expected green-and-white checkerboard. `Testfilm.mp4` showed a generic
cassette icon rather than a frame from the clip. Selecting the same file
displayed its color pattern in **Quick view**. The fixture is 32 × 32 pixels,
three frames, 0.12 seconds long; the small preview and “0:00” are consistent
with that file. The screenshot shows a decoded frame, not playback over time.

[Screenshot: PNG thumbnail, MP4 icon and Quick view side by side](video-thumbnail.jpg).

**Build reference:** the HPKG distributed for the later round was
`Listi-0.38.0-9171-x86_64.hpkg`, SHA-256
`aa8c3114d8a3649e26ccc5543e1ce65dd5649d6b9afccff3b448c129f5715106`.
This identifies the supplied package, not a checksum measured on the tester's PC.

## Physical retest with the revision 9172 field package

These are the maintainer's observations on the physical machine after
receiving `Listi-0.38.0-9172-x86_64.hpkg`. The supplied HPKG's SHA-256 was
`4c3803f9c46f3da85f8433d1d20ef78a54ac3152107ea92a07cfd325d3b5d884`;
the screenshots do not independently identify the installed binary.

- **Move to FAT32:** At 03:16:33, job #1 reported creating a file. At
  03:17:37, Move #2 showed `TESTstyle.txt → /LISTITES.T/TESTstyle.txt`
  with **0 moved, 1 copied instead, 0 skipped, 0 errors**. Listi said the
  original stayed in place. No independent comparison of bytes or attributes
  was reported for this physical run.
- **Opening a file:** At 03:19:50, Listi reported “Could not open
  application: File is mistakenly marked as executable”. This was a later
  open error, not the outcome of Move #2. The tester later confirmed that
  **double-clicking a text file on the FAT32 volume `/LISTITES.T` failed,
  but right-clicking the same file and choosing Open with opened it**.
  The error did not name the file; its exact permissions were not checked
  on the physical machine. The detached Operations window did not come
  to the front, unlike the tester's earlier stacked case.
  [Screenshot: detached Operations and the timestamped receipts](9172-detached-operations.jpg).
- **Archive guidance:** Opening `Tekst ÆØÅ.txt` inside
  `Listi-filtest-4950.zip` displayed both names and instructed the tester to
  copy the member to a local folder, then open the copy. This guidance
  appeared at the top of the **file window**, with **Open operations** and
  **Dismiss notice**; the tester had seen other notifications in
  **Operations**. The wording worked, but the tester wanted one consistent
  place to look for notifications. [Screenshot: archive guidance in the file
  window](9172-archive-guidance.jpg).
- **Video and image thumbnails: passed on hardware.** The tester confirmed
  that both the test video and the image had thumbnails in the folder grid.
  This is a direct report, not a new screenshot or a playback test. It
  closes the earlier generic-video-icon observation for the tested file,
  not for every format or codec.

## Operations focus and conflict layout after the 9173 field delivery

The tester reported that the conflict notice **also appears in the file
window**. What differs is which window comes to the front automatically:
Operations comes forward when stacked with the file window, but not when
detached. Both screenshots show a stack; the detached behavior is the
tester's observation. The supplied field package was revision 9173; neither
screenshot identifies the installed binary.

- [Stacked Operations: Move #4 waiting for a decision](9173-stacked-conflict.jpg).
  The destination already contains `Tekst ÆØÅ.txt`. The incoming and
  existing files are listed as 29 bytes each. The tester found the decision
  hard to scan: large vertical gaps separate the two files and the suggested
  new name, and **Keep both**, **Skip**, and **Abort** are spread across the
  width of the window.
- [Stacked file window: the banner for decision #5](9173-file-window-decision.jpg).
  The banner above the file panes names the destination conflict and offers
  **Review decision**. This is a different job from #4, not a before/after
  sequence. Neither image shows what happens when that button is pressed.

**Retest target, not a result:** trigger a name collision from the file
window, first stacked, then with Operations detached behind it. In both
cases the file window should stay in front with the decision visible. An
explicit **Review decision** should bring the matching job forward. Check
that the two paths, proposed name and answer buttons are easy to compare
without unnecessary spacing at both the pictured width and a narrower width.

The tester agreed with keeping focus in the file window and asked for a
more noticeable banner. Emphasize the kind of notice (for example,
**Needs a response**) and keep its message and action on one line when
they fit. At narrower widths the text should wrap without hiding the
reason or the action.
