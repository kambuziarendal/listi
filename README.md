# Listi

Listi is a native file manager for Haiku, inspired by Directory Opus. Open a source folder on the left and a destination on the right. You can compare what is already there, copy just the files you need, and keep browsing while the job runs.

**[Download Listi 0.38.0-51 alpha for Haiku x86_64 (.hpkg)](https://github.com/kambuziarendal/listi/releases/download/v0.38.0-51/Listi-0.38.0-51-x86_64.hpkg)** · [Illustrated tour](docs/FEATURES.md) · [Workflow guide](docs/GUIDE.md)

## Which version should I try?

- **Packaged alpha:** Start with the HPKG above if you want to try Listi without building it. Each release has its own test results. [Revision 51](docs/VERIFICATION.md#0380-51-public-alpha) passed all 103 required test suites on emulated Haiku and all 62 self-checks in the installed package.
- **[Development branch](https://github.com/kambuziarendal/listi/tree/integration/roadmap-5506):** [Build this branch from source](#build-from-source) to try features before they're packaged. See the [tested milestone index](https://github.com/kambuziarendal/listi/blob/docs/reviewed-roadmap-5415/docs/ROADMAP.md#in-development) for features available there but not in the HPKG. Changes get targeted tests, including GUI checks on emulated Haiku, but not every commit goes through the full test suite and installed-package checks used for a release. Use copies of your files with either version.

![Listi on Haiku with the Lunar atlas folder on the left and Issue 01 on the right. The Copy and Move buttons name Issue 01 as their destination.](docs/screenshots/two-panels.png)

*Preparing an issue of the Lunar atlas: the folders stay in view, and the copy button names the destination. [Screenshot from revision 23.](docs/screenshots/CREDITS.md)*

## Basic workflow

Choose **View > Workspace > Tvískipt** for two panels. Open a folder in each, select files in the source, check the destination named on the copy button, then choose **Copy to other panel**. Switching tabs afterwards does not redirect the job. If a file already exists, you can decide what to do with that file rather than applying one answer to the whole queue.

Other ways to work:

- **Assemble a selection across folders.** Use recursive search or a live BFS query to find originals, then collect entries on the Shelf. The Shelf holds references; adding a file there doesn't move it.
- **Compare before copying.** Compare two folder trees and use SHA-256 to check file contents. Comparison reports differences without synchronising or deleting either side.
- **Work where the files are.** Open an archive in one panel and a local folder in the other, or connect to an SMB, SFTP, FTP or FTPS server. [The guide](docs/GUIDE.md) explains which operations each format or server supports.
- **Recover an earlier version.** On a local BFS volume, save versions of a folder manually or enable scheduled history through Deskbar. Restore an older file or tree to a new name without replacing the working copy. History isn't a substitute for a backup.

If you only need one folder, choose **Einn**. For a longer session, **Smiðja** keeps a shell or Inspector beside your files. [See the workspaces in use.](docs/FEATURES.md)

## Install

Open the [HPKG](https://github.com/kambuziarendal/listi/releases/download/v0.38.0-51/Listi-0.38.0-51-x86_64.hpkg) in HaikuDepot. For archive browsing on a stock installation, you may need `pkgman install libarchive`. The [release notes and SHA-256](https://github.com/kambuziarendal/listi/releases/tag/v0.38.0-51) identify the download; the [test results](docs/VERIFICATION.md#0380-51-public-alpha) describe what was checked.

**Test on copies of your files.** Disconnecting a FAT USB drive during a write can crash Haiku and leave data incomplete. Wait for the transfer to finish and unmount the volume before removal. This is not a beta or a fix for [the USB issue](docs/VERIFICATION.md#physical-usb-disconnect-during-copy).

## Build from source

On Haiku x86_64, from the repository root:

```sh
pkgman install haiku_devel python3 libarchive_devel zlib_devel curl_devel libssh2_devel samba4_devel sqlite_devel
make
make test
```

Use `make package` to build an HPKG in `dist/`. The [verification guide](docs/VERIFICATION.md) covers the full native test suite and its additional dependencies. Development uses LLM assistance for coding and testing. Hands-on testing includes intensive use on a physical PC running Haiku nightly and earlier testing on a ThinkPad X1 Carbon (6th Gen) running R1/beta6. The [field reports](docs/VERIFICATION.md#what-the-evidence-covers) are separate from automated VM results.

[Report a bug](https://github.com/kambuziarendal/listi/issues) · [Contribute](CONTRIBUTING.md) · [Roadmap](docs/ROADMAP.md) · [MIT licence](https://github.com/kambuziarendal/listi/blob/haiku-native/LICENSE) · [Third-party licences and RAR restrictions](docs/LICENSING.md)
