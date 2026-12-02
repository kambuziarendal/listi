# Listi

A native file manager for Haiku, inspired by Directory Opus. Open two folders side by side, see exactly where your files will go, and keep browsing while a copy runs.

**[Download the 0.38.2-1 alpha for Haiku x86_64 (.hpkg)](https://github.com/kambuziarendal/listi/releases/download/v0.38.2-1/Listi-0.38.2-1-x86_64.hpkg)** · [Release notes and SHA-256](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1)

[First launch](#first-launch) · [Features in pictures](docs/FEATURES.md) · [Keyboard shortcuts](#keyboard-shortcuts) · [Scripting with hey](#scripting-listi-with-hey) · [Workflow guide](docs/GUIDE.md) · [Roadmap](docs/ROADMAP.md) · [Test results and known limits](docs/VERIFICATION.md)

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
- **Recover from an interruption.** A [saved copy receipt](docs/GUIDE.md#panels-and-jobs) distinguishes delivered, interrupted and unattempted files for supported transfers. A new copy is an explicit action: use **Skip** if the destination should keep a file already there.
- **Undo a local change.** The [file Undo/Redo history](docs/GUIDE.md#undo-and-redo-file-actions) keeps up to ten jobs per open window, including supported group renames and moves. It is not a general undo for copies, deletions or USB transfers. [Folder history](docs/GUIDE.md#manual-folder-history) is a separate way to restore an earlier saved version under a new name.
- **Collect or preview files.** Find originals with recursive search or a live BFS query, then collect references on the Shelf without moving them. Preview images, text, EPUB pages and media; or use **Smiðja** to put more tools beside your files. [Illustrated feature tour](docs/FEATURES.md).
- **Work in archives and on servers.** Open an archive in one panel and a local folder in the other, or connect to SMB, SFTP, FTP or FTPS. [The guide](docs/GUIDE.md) distinguishes what each backend can read and write.

## Install

The [versioned HPKG](https://github.com/kambuziarendal/listi/releases/download/v0.38.2-1/Listi-0.38.2-1-x86_64.hpkg) is for **Haiku x86_64**. If archive browsing is unavailable on a stock installation, install libarchive with `pkgman install libarchive`. The installed README, illustrated tour, workflow guide and roadmap are also available offline under `/boot/system/documentation/packages/listi/` on a system-wide installation.

**Use copies of your files for alpha testing.** A physical FAT/USB disconnect during a write has crashed Haiku. Finish the transfer and unmount normally before removal. This alpha does not claim to fix [the physical USB issue](docs/VERIFICATION.md#physical-usb-disconnect-during-copy).

### Which version should I try?

Use the linked HPKG to try the last alpha before the next round of hands-on testing. For a source checkout, follow [Build from source](#build-from-source); a commit or roadmap entry is not proof a feature shipped. The [roadmap](docs/ROADMAP.md) separates available work from open decisions. This release is not a beta or a feature freeze.

## Scripting Listi with hey

Use Haiku's `hey` to ask a running Listi file window what is selected, or to navigate one of its panels. No Listi-specific scripting language is needed. To **open** a browser from Terminal, use the normal command line, for example `/boot/system/apps/Listi --new-window "/boot/home/Music"`. To **address** an existing browser, send a property request to the application signature `application/x-vnd.Kambuzi-Lister` and specify its window. Programs in the examples below are run by your shell, not by Listi.

### 1. Find the file window you mean

Suppose the active panel in your intended window is showing `/boot/home`. This POSIX shell fragment counts all windows, skips auxiliary windows without a matching source path, refuses an ambiguous match, and displays the chosen window's actual scripting suite. Use it as the beginning of either script below. Change `wanted` to the exact path Listi reports.

```sh
app=application/x-vnd.Kambuzi-Lister
wanted=/boot/home
source_is() {
    # hey -o prints a string followed by one newline. Preserve filename newlines.
    record=$(hey -o "$app" get SourcePath of Window "$1" && printf .) || return 1
    record=${record%?}
    [ "${record%?}" = "$2" ]
}
total=$(hey -o "$app" count Window) || exit 1
case $total in ''|*[!0-9]*) exit 1 ;; esac
w=; i=0
while [ "$i" -lt "$total" ]; do
    if source_is "$i" "$wanted"; then
        [ -z "$w" ] || { echo "More than one matching file window" >&2; exit 1; }
        w=$i
    fi
    i=$((i + 1))
done
[ -n "$w" ] && source_is "$w" "$wanted" || { echo "No unique file window" >&2; exit 1; }
hey "$app" getsuites of Window "$w" || exit 1
```

Look for **`suite/vnd.Kambuzi-Lister`**. Use the normal reply for discovery; use `-o` for a single typed result in a script. If your build does not list the selection properties, it does not provide this selection interface. A window index is **not a persistent ID**: opening or closing windows can change which window it identifies. Rediscover it after a change; do not resolve identical paths by guessing.

| Window property | Request and result |
| --- | --- |
| `Workspace` | **get** → string: `Einn` (single panel), `Askr` (tree and file list), `Tvískipt` (two file panels), or `Smiðja` (workbench). Change workspace in **View → Workspace**, not by setting this property. |
| `SourcePath`, `DestinationPath` | **get** → string; **set** with a string requests navigation and returns the panel path. A returned address is not proof that the listing loaded, or that the address is a local filename. |
| `PathReady` | **get** → boolean: neither panel is scanning. Also true after a failed scan. |
| `Busy` | **get** → boolean: this window's operations queue has queued or running work. Not a directory-readiness check or a receipt for any particular job. |
| `SourceSelection`, `DestinationSelection` | **count** → int32; **get** with one zero-based index → one string containing a local path. Read-only; the order is the panel's displayed order. |

**Source** follows the active panel; **Destination** is the opposite panel, not necessarily the right one. In Tvískipt, **Listi → Switch panel** exchanges their roles without losing the two selections. Selection requests apply to the current Files page, not a hidden tab, another window, or an auxiliary page. Destination selection is unavailable in a single-panel layout even if a destination path can be read.

### 2. Navigate and wait for a usable listing

After recipe 1, this changes only the source panel. Use an existing local folder. In a two-panel workspace you can similarly request `set DestinationPath of Window "$w" to "$folder"`.

```sh
folder=/boot/home/Music
source_is "$w" "$wanted" || exit 1
hey "$app" set SourcePath of Window "$w" to "$folder" || exit 1
tries=0
while [ "$tries" -lt 10 ]; do
    ready=$(hey -o "$app" get PathReady of Window "$w") || exit 1
    [ "$ready" = true ] && break
    sleep 1
    tries=$((tries + 1))
done
[ "$ready" = true ] && source_is "$w" "$folder" || exit 1
n=$(hey -o "$app" count SourceSelection of Window "$w") || exit 1
case $n in ''|*[!0-9]*) exit 1 ;; esac
printf 'Selected rows: %s\n' "$n"
```

A successful count of **0** means a usable panel with no selected rows. A failed count is **not zero**: the panel may still be scanning, unavailable, or not showing Files. For older path properties, inspect the full reply's `error` field when diagnosing a set; do not rely on an empty `-o` result or the setter alone.

### 3. Pass the current selection to a local tool

Select several local entries in the intended file window, then start with recipe 1 using its current source folder. This fragment builds one argument per selected entry and calls `ls -ld` **once**. If an entry cannot be read, it exits without invoking the tool on a partial list.

```sh
source_is "$w" "$wanted" || exit 1
n=$(hey -o "$app" count SourceSelection of Window "$w") || exit 1
case $n in ''|*[!0-9]*) exit 1 ;; 0) exit 0 ;; esac
set --
i=0
while [ "$i" -lt "$n" ]; do
    record=$(hey -o "$app" get SourceSelection "$i" of Window "$w" && printf .) || exit 1
    record=${record%?}       # remove our dot
    path=${record%?}         # remove only hey's terminating newline
    set -- "$@" "$path"
    i=$((i + 1))
done
source_is "$w" "$wanted" || exit 1
ls -ld -- "$@"
```

The dot prevents command substitution from stripping newlines that belong to a filename. Quoting `"$@"` preserves spaces, quotes and embedded or trailing newlines without parsing a list or using `eval`. Virtual rows (for example, ZIP members) count, but indexed **get** returns an error rather than a fake local path. Out-of-range indices, unmounted entries and local entries whose recorded device/inode no longer matches also fail. Each call reads the current view: keep the window, panel, sort and selection unchanged while collecting. Neither a second path check nor a matching count makes the sequence an atomic snapshot.

## Build from source

On Haiku x86_64, from the repository root:

```sh
pkgman install haiku_devel python3 libarchive_devel zlib_devel curl_devel libssh2_devel samba4_devel sqlite_devel
make
make test
```

Use `make package` to build an HPKG in `dist/`. The [verification guide](docs/VERIFICATION.md) covers the full native test suite and its additional dependencies. Development uses LLM assistance for coding and testing. Hands-on testing includes intensive use on a physical PC running Haiku nightly and earlier testing on a ThinkPad X1 Carbon (6th Gen) running R1/beta6. The [field reports](docs/VERIFICATION.md#what-the-evidence-covers) are separate from automated VM results.

[Report a bug](https://github.com/kambuziarendal/listi/issues) · [Contribute](CONTRIBUTING.md) · [Roadmap](docs/ROADMAP.md) · [MIT licence](https://github.com/kambuziarendal/listi/blob/haiku-native/LICENSE) · [Third-party licences and RAR restrictions](docs/LICENSING.md)
