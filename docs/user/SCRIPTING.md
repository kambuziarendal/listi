# Scripting Listi with hey

Use Haiku's `hey` to ask a running Listi file window what is selected, or to navigate one of its panels. No Listi-specific scripting language is needed. To **open** a browser from Terminal, use the normal command line, for example `/boot/system/apps/Listi --new-window "/boot/home/Music"`. To **address** an existing browser, send a property request to the application signature `application/x-vnd.Kambuzi-Lister` and specify its window. Programs in the examples below are run by your shell, not by Listi.

For a first read-only request, open one Listi file window and type `hey -o application/x-vnd.Kambuzi-Lister get Workspace of Window 0`. The reply is the layout name. If several windows are open, do not assume window 0 is the right one; use the lookup below. [First launch](../../README.md#first-launch) · [Window names and layouts](guide/windows-layouts-tabs.md#window-names-and-layouts)

## 1. Find the file window you mean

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
| `Workspace` | **get** → string: `Einn` (single panel), `Askr` (tree and file list), `Tvískipt` (two file panels), or `Smiðja` (workbench). Change workspace in **View > Workspace**, not by setting this property. |
| `SourcePath`, `DestinationPath` | **get** → string; **set** with a string requests navigation and returns the panel path. A returned address is not proof that the listing loaded, or that the address is a local filename. |
| `PathReady` | **get** → boolean: neither panel is scanning. Also true after a failed scan. |
| `Busy` | **get** → boolean: this window's operations queue has queued or running work. Not a directory-readiness check or a receipt for any particular job. |
| `SourceSelection`, `DestinationSelection` | **count** → int32; **get** with one zero-based index → one string containing a local path. Read-only; the order is the panel's displayed order. |

**Source** follows the active panel; **Destination** is the opposite panel, not necessarily the right one. In Tvískipt, **Listi > Switch panel** exchanges their roles without losing the two selections. Selection requests apply to the current Files page, not a hidden tab, another window, or an auxiliary page. Destination selection is unavailable in a single-panel layout even if a destination path can be read.

## 2. Navigate and wait for a usable listing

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

## 3. Pass the current selection to a local tool

![Reading the selection with hey in Terminal](../screenshots/hey-selection.png)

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

## Using an ordinary menu command

With `app` and `w` from the window lookup, `hey "$app" do MenuItem All of Menu Select of MenuBar of Window "$w"` is the same **Select > All** used in the file list. It changes the selection; it does not copy or launch the files. To read the other panel without changing focus, use `hey -o "$app" count DestinationSelection of Window "$w"` and substitute `DestinationSelection` in the indexed reads above.

For **Files** and **Listi**, look up a unique command label from the top menu
rather than spelling out its group. For example, this reads the enabled state
without creating a link, whether the command is direct or in **File tools**:

```sh
hey -o "$app" get Enabled of MenuItem "Create symbolic link..." of Menu Files of MenuBar of Window "$w"
```

Haiku searches submenus by label. A script that names an old group explicitly
needs the current path. [Menu settings](guide/settings-and-upgrades.md#choose-what-appears-directly-in-files-and-listi)
do not change Listi’s window scripting properties.

Menu commands use the visible label and the normal UI rules, including disabled commands and confirmation prompts. A scripted menu lookup does not open a menu: the file Undo/Redo labels and their enabled states are refreshed when the **Files** menu opens. Do not use a cached label as a history API. There is no separate property to undo a file by name. For a reusable toolbar button that sends selected files straight to a native Haiku application, see [Send the selection to a chosen application](guide/file-actions.md#send-the-selection-to-a-chosen-application).

## Open a terminal path list as a panel

Run the pipeline from the directory its relative paths refer to. For example:

```sh
find . -name '*.txt' -print0 | listi-paths -0
```

Without `-0`, supply one path per line. With `-0`, terminate each path with NUL;
this also works for names containing line breaks. Input is limited to 32 KiB.
Listi opens a new window with the available entries and reports unresolved
paths separately. Select a row and choose **Show original** to reveal the file.
The command neither writes a list file nor uses the clipboard. An exit status
of zero means Haiku accepted the request, not that the producer succeeded,
the paths exist, or the panel finished opening.
