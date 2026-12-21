# Listi 0.39 alpha: installed-package runs on Haiku hrev60670

**Status: four attempts were made (archive extras, inspect, media, tools), each over two guests. Five rows are listed; the network row was not attempted. None of the five counts as a pass. This is a partial result, not a release qualification.**

| Item | Value |
| --- | --- |
| Tested source | `b6fc80f5c61ad27a5f0a6113f0ee92cb6c79667f` (branch `candidate/0.39-alpha`, not moved by this report) |
| Package version | 0.39.0-8746, six HPKGs (core plus `archive_extra`, `inspect`, `media`, `net`, `tools`) built from that commit |
| Haiku | hrev60670, x86_64, built December 19, 2026 |
| Environment | QEMU (TCG) guest, fresh disk overlay per attempt, audio device present but no host sound |
| Date | December 21, 2026 |

## How each run was done

Each attempt is made over two fresh guests, by hand through the user interface.

1. Guest A: install all six HPKGs in **one** `pkgman` transaction, read back the active package hashes, start Listi, check which add-ons are loaded, run the target plugin's main action, run a folder copy, then run the main action of the other plugins that could be run.
2. Guest B (new overlay): install the same set again with no overrides, confirm six active packages, start a new Listi process and repeat the target action.

Inputs differ between the archive attempt and the other three:

- **Archive extras:** the menu (Files > Archives > Create archive) was used in guest A and the keyboard shortcut (Shift+Alt+B) in guest B.
- **Inspect, media and tools:** both the menu and the keyboard shortcut were used in guest A before the restore; guest B repeated the action with the shortcut (Shift+Alt+P, Alt+J, Alt+T).

## Results

| Run | What was done and observed | Outcome |
| --- | --- | --- |
| Archive extras | Menu Files > Archives > Create archive in guest A, Shift+Alt+B in guest B, Microsoft Cabinet. `Archive.cab` (131 bytes) was created, opened as a folder, and both files were copied out byte for byte. | Blocked, not passed (see below). No product fault seen in the nine checks. |
| Inspect | **View > Quick view** (menu) and Shift+Alt+P (shortcut) each showed the EPUB cover page, then page 2 of 4 after Next and page 1 of 4 after Previous. Repeated in a new process on guest B. | Blocked, not passed. No product fault seen. |
| Media | **View > Play from this folder** (menu) and Alt+J (shortcut) each played track 1 (positions 0:00:00 to 0:00:03 of 0:00:04), moved on to track 2 by itself and ended with “Finished: track2.wav”. Repeated in a new process on guest B. | Blocked, not passed. No product fault seen. |
| Network | Not attempted. | Blocked. See the SMB note. |
| Tools | **Listi > Terminal here > Active lister** (menu), Alt+T (shortcut, actually pressed) and **External terminal window**. With the right panel on a folder named `Test mappe`, `pwd` printed exactly `/boot/home/Test mappe`; with the left panel active, Alt+T opened a CLI in `/boot/home/fx`. The external window was separate from Listi. Repeated in a new process on guest B. | Blocked, not passed. No product fault seen. |

Common checks in every run, all observed to succeed: six packages installed in one transaction (return code 0) and the same six hashes on both guests; only add-ons from `/boot/system/add-ons/Listi` loaded; Files > Transfer and clipboard > Copy Left → Right copied a folder named `Case ID` (two files) to an empty folder with identical contents; the same plugin actions worked in a second guest after a fresh install.

## SMB is BLOCKED, not passed

A read-only network share check could not be run. The Samba server (`smbd`) in the test guest panicked on start on this Haiku revision, and two start methods failed the same way. The cause is not established; one hypothesis (process forking and mutex ownership in the C library interacting with Samba's event library) is unproven. No SMB result exists for this build, so every run above that would need the network peer is marked **blocked**, not passed. Nothing here is evidence for or against Listi's SMB code.

## Register count

The test register counts **0 of 20** declared passes. Four of the five listed rows were attempted and are recorded as blocked because the network peer check is missing; the network row is recorded as blocked without an attempt; none is recorded as passed. There is no clean pass, no 20/20 result and no release decision in this report.

## Limits

- One attempt per run, tested by hand; no second tester.
- `listi_build` and plugin API version were read from the package manifest, not separately inside the guest. The guest accepted all dependencies.
- Page counters and playback positions were read from screenshots.
- No sound output was checked, by design.
- The menu path for copy is **Copy Left → Right** (Shift+Alt+C); there is no item named “copy to other panel”.
- The keyboard shortcut for opening a terminal at the current folder (Alt+T) was pressed only in the tools run; in the other runs the terminal action was run from the menu.
- The guests' serial log showed `runtime_loader: Cannot open file libarchive.so` lines in the guests where archive features were used, including a guest B, and in none of the guests without archive use. No startup failure was found: all six packages installed and activated, Listi started and archives opened. The source tries `libarchive.so` and then `libarchive.so.13`, so a fallback to the versioned file is likely, but which file was actually loaded was not verified.
- Listi printed `warning: unknown epub version: 3.0` while rendering the sample EPUB, and the media player logged “Last buffer” decoder messages at the end of each track. Both were seen and not investigated; rendering and playback succeeded.
- Some UI steps were repeated after a mis-click or after a terminal window opened in the wrong place in the guest. The results above come from completed, observed steps.
- Known and separate: a Haiku revision 60677 or later attribute-removal change affects “Remove label”; Listi's Abort action has no sound output in the guest.
