# Listi

A native file manager for Haiku, inspired by Directory Opus. Open two folders side by side, see exactly where your files will go, and keep browsing while a copy runs.

**[Download the 0.38.2-1 alpha for Haiku x86_64 (.hpkg)](https://github.com/kambuziarendal/listi/releases/download/v0.38.2-1/Listi-0.38.2-1-x86_64.hpkg)** · [Release notes and SHA-256](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1)

[First launch](#first-launch) · [Workflow guide](docs/user/guide/index.md) · [Known limits](docs/user/KNOWN-LIMITS.md)

## Why Listi?

1. **See where your files will go.** With *Field notes* on the left and *Issue 01* on the right, the copy button names *Issue 01*. You can change tabs after starting the copy without redirecting it.

   ![Field notes selection with Issue 01 named on the copy button](docs/screenshots/copy-destination.png)

2. **See what actually arrived.** A stopped FTP download can report **Copied**, **Cancelled** and **Not processed** for three different files. [Save a SHA-256 receipt](docs/user/guide/copy-move-jobs.md#save-a-copy-receipt) to check delivered files. For a failed *local* copy, [preview a retry](docs/user/guide/copy-move-jobs.md#retry-a-failed-local-copy) before starting a new job.

   ![File transfer report on Haiku](docs/screenshots/transfer-result.png)

3. **Keep history of selected folders.** Let the Deskbar helper save versions of a BFS folder, even with Listi closed. Pick a date on the [timeline](docs/user/guide/folder-history.md) and restore a separate copy with its saved BFS attributes, without replacing today's files.

   ![A saved version of Lunar atlas with a newly added file marked in the timeline](docs/screenshots/history-timeline.png)

4. **Undo a job, not one file at a time.** Move two eligible files together, then choose **Undo move: 2 files** to put both back. [File history](docs/user/guide/file-actions.md#undo-and-redo-file-actions) also covers eligible renames and bulk renames, including name swaps.

   ![Two-file move before Undo](docs/screenshots/undo-before.png)

   [After Undo](docs/screenshots/undo-after.png) · [Watch the 12-second recording](docs/screenshots/undo-move.gif). Both files returned with their original contents; the installed alpha incorrectly marked the first row “Failed”.

5. **Compare without unpacking.** Compare a local TAR or ZIP against a folder: **Missing here** shows which names are absent without creating anything. [Folder comparison](docs/user/guide/search-and-compare.md#folder-comparison) also works with GitHub snapshots and confirmed FTP listings. TAR comparison is read-only.

   ![TAR archive beside a destination folder with missing entries marked](docs/screenshots/tar-missing-entries.png)

Browse the [illustrated tour](docs/user/FEATURES.md) for more workflows, or open the [documentation index](docs/README.md).

## First launch

1. **Install.** Open the downloaded HPKG in HaikuDepot (or run `pkgman install ./Listi-0.38.2-1-x86_64.hpkg` in the download folder). Launch **Listi** from Deskbar > Applications.
2. **Choose a layout.** On a fresh profile, **Listi setup** offers four layouts. Pick **Tvískipt** for two file panels, then **Apply setup**. Prefer one folder? Pick **Einn**. **Skip** leaves the current layout alone. Reopen the introduction from **Help > Layout introduction…**, or switch directly from **View > Workspace**.
3. **Try a copy.** Open a folder of test files in one panel and a different folder in the other. Click a file in the first panel; it is now the source. Check the destination named on the copy button, then choose **Files > Copy to other panel**. Read the result under **Details**. Switching tabs does not redirect a job you already started.

## Keyboard shortcuts

| In a file window | Shortcut |
| --- | --- |
| Find an action, place or working set by name | **Command+Shift+K** |
| Copy selected files to the opposite panel | **Command+Shift+C** |
| Rename the selection | **Command+R** |
| Undo / redo a supported file action | **Command+Z** / **Command+Shift+Z** |
| Preview the selected file in Quick view | **Command+Shift+P** |
| Open another file window | **Command+Shift+N** |

[All keyboard shortcuts](docs/user/SHORTCUTS.md). Want shortcut hints as you go? Turn on **Show keyboard shortcuts after mouse actions** in **Listi > Settings… > Workflow**.

## Basic workflow

- **Compare before copying.** [Compare folders](docs/user/guide/search-and-compare.md#folder-comparison) side by side, including a read-only comparison from a local TAR archive.
- **Recover from an interruption.** [Read the saved FTP download report](docs/user/guide/copy-move-jobs.md#read-an-interrupted-ftp-download-report) before deciding what to copy again.
- **Undo a local change.** [Undo or redo a supported file job](docs/user/guide/file-actions.md#undo-and-redo-file-actions), or [restore a separate copy of an earlier folder version](docs/user/guide/folder-history.md#manual-folder-history).
- **Play and organize media.** [Play full files, export a playlist or find subtitles](docs/user/guide/music-and-media.md); [resume an audiobook or find an unplayed episode](docs/user/AUDIOBOOKS-PODCASTS.md); or [browse photos by capture date](docs/user/guide/music-and-media.md#photo-calendar).
- **Collect or preview files.** Find originals with recursive search or a live BFS query, then collect references on the Shelf without moving them. Preview images, text, EPUB pages and media; or use **Smiðja** to put more tools beside your files. [Illustrated feature tour](docs/user/FEATURES.md).
- **Work in archives and on servers.** Open an archive in one panel and a local folder in the other, [browse a public GitHub repository without cloning it](docs/user/guide/servers-and-github.md#browse-a-public-github-repository), or connect to SMB, SFTP, FTP or FTPS. [The guide](docs/user/guide/index.md) distinguishes what each backend can read and write.

## Install

The [versioned HPKG](https://github.com/kambuziarendal/listi/releases/download/v0.38.2-1/Listi-0.38.2-1-x86_64.hpkg) is for **Haiku x86_64**. If archive browsing is unavailable on a stock installation, install libarchive with `pkgman install libarchive`. The installed README, illustrated tour, [scripting guide](docs/user/SCRIPTING.md), workflow guide and roadmap are also available offline under `/boot/system/documentation/packages/listi/` on a system-wide installation. The published HPKG keeps the original flat documentation layout; the chapter folders in this repository apply to packages built from the reorganized source.

**Use copies of your files for alpha testing.** A physical FAT/USB disconnect during a write has crashed Haiku. Finish the transfer and unmount normally before removal. This alpha does not claim to fix [the physical USB issue](docs/user/KNOWN-LIMITS.md).

### Which version should I try?

Use the linked HPKG to try the last alpha before the next round of hands-on testing. For a source checkout, follow [Build from source](#build-from-source); a commit or roadmap entry is not proof a feature shipped. See the [roadmap](docs/user/ROADMAP.md) for proposed work and the [verification summary](docs/VERIFICATION.md) for test results. This release is not a beta or a feature freeze.

## Build from source

On Haiku x86_64, from the repository root:

```sh
pkgman install haiku_devel python3 libarchive_devel zlib_devel curl_devel libssh2_devel samba4_devel sqlite_devel
make
make test
```

Use `make package` to build an HPKG in `dist/`. The [testing guide](docs/development/TESTING.md#native-regression-audit-and-smoke-test) covers the full native test suite and its additional dependencies. Development uses LLM assistance for coding and testing. Hands-on testing includes intensive use on a physical PC running Haiku nightly and earlier testing on a ThinkPad X1 Carbon (6th Gen) running R1/beta6. The [field reports](docs/VERIFICATION.md#what-the-evidence-covers) are separate from automated VM results.

[Report a bug](https://github.com/kambuziarendal/listi/issues) · [Contribute](CONTRIBUTING.md) · [Roadmap](docs/user/ROADMAP.md) · [MIT license](LICENSE) · [Third-party licenses and RAR restrictions](docs/development/LICENSING.md)
