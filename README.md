# Listi

A native file manager for Haiku, inspired by Directory Opus. Open two folders side by side, see where your files will go, and keep browsing while a copy runs.

**[Download and install the 0.38.2-6731 test package for Haiku x86_64](https://github.com/kambuziarendal/listi/blob/haiku-native/testing/README.md)** to try grouped Files and Listi menus, optional pop-up questions, and opening a folder in a new tab from its context menu. Use copies of your files.

**[Download the 0.38.2-1 alpha for Haiku x86_64 (.hpkg)](https://github.com/kambuziarendal/listi/releases/download/v0.38.2-1/Listi-0.38.2-1-x86_64.hpkg)** if you want the tagged release instead. [Release notes and SHA-256](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1) · [Feature status by version](docs/feature-status.md)

[Documentation](docs/README.md) · [First launch](#first-launch) · [Features in pictures](docs/user/FEATURES.md) · [Keyboard shortcuts](#keyboard-shortcuts) · [Scripting with hey](docs/user/SCRIPTING.md) · [Workflow guide](docs/user/guide/index.md) · [Roadmap](docs/user/ROADMAP.md) · [Test results and known limits](docs/VERIFICATION.md)

The maintainer [repeated five workflows on two physical Haiku machines](docs/VERIFICATION.md#december-8-field-test-two-physical-haiku-machines). Feedback from the first round prompted UI changes, including the folder’s **Open in** menu. The report separates the hardware observations from the later QEMU checks of 0.38.2-6731.

## First launch

1. **Install.** From the folder containing the 6731 test HPKG, run `pkgman install ./Listi-0.38.2-6731-x86_64.hpkg`. This updates Listi in place. Launch **Listi** from Deskbar > Applications.
2. **Choose a layout.** On a fresh profile, **Listi setup** offers four layouts. Pick **Dual** for two file panels, then **Apply setup**. Prefer one folder? Pick **Single**. The 6731 test package and earlier call these **Tvískipt** and **Einn**. **Skip** leaves the current layout alone. Reopen the introduction from **Help > Layout introduction…**, or switch directly from **View > Workspace**.
3. **Try a copy.** Open a folder of test files in one panel and a different folder in the other. Click a file in the first panel; it is now the source. Check the destination named on the copy button, then choose **Files > Copy to other panel**. Read the result under **Details**. Switching tabs does not redirect a job you already started.

![Two files selected in Field notes, ready to copy to Issue 01.](docs/screenshots/copy-destination.png)

*The copy button names the destination. Here the selected files will go to Issue 01.*

## Keyboard shortcuts

| In a file window | Shortcut |
| --- | --- |
| Find an action, place or working set by name | **Command+Shift+K** |
| Copy selected files to the opposite panel | **Command+Shift+C** |
| Rename the selection (default shortcut) | **Command+R** |
| Undo / redo a supported file action | **Command+Z** / **Command+Shift+Z** |
| Preview the selected file in Quick view | **Command+Shift+P** |
| Open another file window | **Command+Shift+N** |

[All keyboard shortcuts](docs/user/SHORTCUTS.md). Want shortcut hints as you go? Turn on **Show keyboard shortcuts after mouse actions** in **Listi > Settings… > Workflow**. The optional Commander function keys are configured there too; they are off by default.

## Basic workflow

- **Compare before copying.** [Compare folders](docs/user/guide/search-and-compare.md#folder-comparison) side by side, including a read-only comparison from a local TAR archive.
- **Recover from an interruption.** [Read the saved FTP download report](docs/user/guide/copy-move-jobs.md#read-an-interrupted-ftp-download-report) before deciding what to copy again.
- **Undo a local change.** [Undo or redo a supported file job](docs/user/guide/file-actions.md#undo-and-redo-file-actions), or [restore a separate copy of an earlier folder version](docs/user/guide/folder-history.md#manual-folder-history).
- **Play and organize media.** [Play full files, export a playlist or find subtitles](docs/user/guide/music-and-media.md); [resume an audiobook or find an unplayed episode](docs/user/AUDIOBOOKS-PODCASTS.md); or [browse photos by capture date](docs/user/guide/music-and-media.md#photo-calendar).
- **Collect or preview files.** Find originals with recursive search or a live BFS query, then collect references on the Shelf without moving them. Preview images, text, EPUB pages and media; or use the **Workbench** layout (**Smiðja** in the 6731 package) to put more tools beside your files. [Illustrated feature tour](docs/user/FEATURES.md).
- **Work in archives and on servers.** Open an archive in one panel and a local folder in the other, or connect to SMB, SFTP, FTP or FTPS. [The guide](docs/user/guide/index.md) distinguishes what each backend can read and write.

## Install

The [public alpha HPKG](https://github.com/kambuziarendal/listi/releases/download/v0.38.2-1/Listi-0.38.2-1-x86_64.hpkg) is for **Haiku x86_64**. For the current test package, pkgman resolves libarchive for DOCX excerpts and archive browsing. If using the older public alpha, install the runtime separately with `pkgman install libarchive` if needed. The installed README, illustrated tour, [scripting guide](docs/user/SCRIPTING.md), workflow guide and roadmap are also available offline under `/boot/system/documentation/packages/listi/` on a system-wide installation. The 0.38.2-1 alpha keeps the older flat documentation layout; the current test package uses the chapter folders. Building with `make package` stages the README and guides from your checkout, but not the repository’s `testing/` directory. Download instructions and package receipts therefore open on GitHub.

**Use copies of your files for alpha testing.** A physical FAT/USB disconnect during a write has crashed Haiku. Finish the transfer and unmount normally before removal. This alpha does not claim to fix [the physical USB issue](docs/user/KNOWN-LIMITS.md).

### Which version should I try?

The [test package guide](https://github.com/kambuziarendal/listi/blob/haiku-native/testing/README.md) lists each download, its SHA-256 checksum and the tested source revision. A test package is not a tagged release. To build the checkout yourself, follow [Build from source](#build-from-source).

## Build from source

On Haiku x86_64, from the repository root:

```sh
pkgman install haiku_devel python3 libarchive_devel zlib_devel curl_devel libssh2_devel samba4_devel sqlite_devel
make
make test
```

Use `make package` to build an HPKG in `dist/`. The [testing guide](docs/development/TESTING.md#native-regression-audit-and-smoke-test) covers the full native test suite and its additional dependencies. Development uses LLM assistance for coding and testing. The [field reports](docs/VERIFICATION.md#what-the-evidence-covers) record earlier use on a physical Haiku nightly PC and a ThinkPad X1 Carbon (6th Gen) running R1/beta6; they are not physical-machine checks of this test build.

[Report a bug](https://github.com/kambuziarendal/listi/issues) · [Contribute](CONTRIBUTING.md) · [Roadmap](docs/user/ROADMAP.md) · [MIT license](LICENSE) · [Third-party licenses and RAR restrictions](docs/development/LICENSING.md)
