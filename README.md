# Listi

A native file manager for Haiku, inspired by Directory Opus. Open two folders side by side, see exactly where your files will go, and keep browsing while a copy runs.

**[Download the 0.38.2-1 alpha for Haiku x86_64 (.hpkg)](https://github.com/kambuziarendal/listi/releases/download/v0.38.2-1/Listi-0.38.2-1-x86_64.hpkg)** · [Release notes and SHA-256](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1)

[First launch](#first-launch) · [Features in pictures](docs/FEATURES.md) · [Keyboard shortcuts](#keyboard-shortcuts) · [Scripting with hey](docs/SCRIPTING.md) · [Workflow guide](docs/GUIDE.md) · [Roadmap](docs/ROADMAP.md) · [Test results and known limits](docs/VERIFICATION.md)

## First launch

1. **Install.** Open the downloaded HPKG in HaikuDepot (or run `pkgman install ./Listi-0.38.2-1-x86_64.hpkg` in the download folder). Launch **Listi** from Deskbar → Applications.
2. **Choose a layout.** On a fresh profile, **Listi setup** offers four layouts. Pick **Tvískipt** for two file panels, then **Apply setup**. Prefer one folder? Pick **Einn**. **Skip** leaves the current layout alone. Reopen the introduction from **Help → Layout introduction…**, or switch directly from **View → Workspace**.
3. **Try a copy.** Open a folder of test files in one panel and a different folder in the other. Click a file in the first panel; it is now the source. Check the destination named on the copy button, then choose **Files → Copy to other panel**. Read the result under **Details**. Switching tabs does not redirect a job you already started.

![A Listi window showing the Lunar atlas folder and the Issue 01 destination.](docs/screenshots/two-panels.png)

*The copy button names the destination. This [older screenshot](docs/screenshots/CREDITS.md) illustrates the two-panel workflow, not the exact appearance of this alpha.*

## Keyboard shortcuts

| In a file window | Shortcut |
| --- | --- |
| Find an action, place or working set by name | **Command+Shift+K** |
| Copy selected files to the opposite panel | **Command+Shift+C** |
| Rename the selection | **Command+R** |
| Undo / redo a supported file action | **Command+Z** / **Command+Shift+Z** |
| Preview the selected file in Quick view | **Command+Shift+P** |
| Open another file window | **Command+Shift+N** |

Want shortcut hints as you go? Turn on **Show keyboard shortcuts after mouse actions** in **Listi → Settings… → Workflow**. The optional Commander function keys are configured there too; they are off by default.

## Basic workflow

- **Compare before copying.** [Compare two folders](docs/GUIDE.md#folder-comparison), or compare a TAR and a folder in either panel order to see what is missing. TAR comparison is read-only; it does not queue a copy or synchronise anything.
- **Recover from an interruption.** An [interrupted FTP download report](docs/GUIDE.md#read-an-interrupted-ftp-download-report) distinguishes files copied, cancelled and not processed; simply reading it does not reconnect. A new copy is an explicit action: use **Skip** if the destination should keep a file already there.
- **Undo a local change.** The [file Undo/Redo history](docs/GUIDE.md#undo-and-redo-file-actions) keeps up to ten jobs per open window, including supported group renames and moves. It is not a general undo for copies, deletions or USB transfers. [Folder history](docs/GUIDE.md#manual-folder-history) is a separate way to restore an earlier saved version under a new name.
- **Collect or preview files.** Find originals with recursive search or a live BFS query, then collect references on the Shelf without moving them. Preview images, text, EPUB pages and media; or use **Smiðja** to put more tools beside your files. [Illustrated feature tour](docs/FEATURES.md).
- **Work in archives and on servers.** Open an archive in one panel and a local folder in the other, or connect to SMB, SFTP, FTP or FTPS. [The guide](docs/GUIDE.md) distinguishes what each backend can read and write.

## Install

The [versioned HPKG](https://github.com/kambuziarendal/listi/releases/download/v0.38.2-1/Listi-0.38.2-1-x86_64.hpkg) is for **Haiku x86_64**. If archive browsing is unavailable on a stock installation, install libarchive with `pkgman install libarchive`. The installed README, illustrated tour, [scripting guide](docs/SCRIPTING.md), workflow guide and roadmap are also available offline under `/boot/system/documentation/packages/listi/` on a system-wide installation.

**Use copies of your files for alpha testing.** A physical FAT/USB disconnect during a write has crashed Haiku. Finish the transfer and unmount normally before removal. This alpha does not claim to fix [the physical USB issue](docs/VERIFICATION.md#physical-usb-disconnect-during-copy).

### Which version should I try?

Use the linked HPKG to try the last alpha before the next round of hands-on testing. For a source checkout, follow [Build from source](#build-from-source); a commit or roadmap entry is not proof a feature shipped. The [roadmap](docs/ROADMAP.md) separates available work from open decisions. This release is not a beta or a feature freeze.

## Build from source

On Haiku x86_64, from the repository root:

```sh
pkgman install haiku_devel python3 libarchive_devel zlib_devel curl_devel libssh2_devel samba4_devel sqlite_devel
make
make test
```

Use `make package` to build an HPKG in `dist/`. The [verification guide](docs/VERIFICATION.md) covers the full native test suite and its additional dependencies. Development uses LLM assistance for coding and testing. Hands-on testing includes intensive use on a physical PC running Haiku nightly and earlier testing on a ThinkPad X1 Carbon (6th Gen) running R1/beta6. The [field reports](docs/VERIFICATION.md#what-the-evidence-covers) are separate from automated VM results.

[Report a bug](https://github.com/kambuziarendal/listi/issues) · [Contribute](CONTRIBUTING.md) · [Roadmap](docs/ROADMAP.md) · [MIT licence](https://github.com/kambuziarendal/listi/blob/haiku-native/LICENSE) · [Third-party licences and RAR restrictions](docs/LICENSING.md)
