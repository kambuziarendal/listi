# Volumes and panels

[Workflow guide](index.md)

## Mount or unmount a volume

Open **Disks**. Right-click an unmounted volume and choose **Mount** for normal access or **Mount read-only** to browse without writing to it. If Haiku refuses the read-only mount, Listi reports the error without retrying in writable mode. To unmount a mounted volume, right-click it and choose **Unmount**. Double-clicking a mounted volume still opens it. Listi does not offer to format unrecognized partitions.

Disks lists recognized disk partitions first, whether mounted or not, followed by other volumes. A mounted volume marked **(read-only)** can be browsed but not written to, including when mounted from Tracker. The label does not change its name or path.

Finish transfers before unmounting. If Haiku reports that the volume is busy, close files using it and retry. Unmount every mounted volume on a removable drive before unplugging it. This feature does not fix the known Haiku FAT crash on unexpected removal.

## Panel controls

Available actions depend on whether the location is local, in an archive or on
a network server. Unsupported actions are disabled.

### Browse corresponding folders

In Tvískipt, open a local root folder in each file panel and choose **View >
Link panel roots**. Open a folder in either tree to follow the same relative
path in the other. The active panel stays active. If the counterpart is
missing, is not a directory, or would lead through a symbolic link, the status
explains why the other panel did not follow. Going outside a root pauses
following until you browse back inside. **View > Return to linked roots**
opens both starting folders. Choose **Link panel roots** again to unlink
without moving either panel. Switching workspace, file tabs, or panel tools
also ends the link. The link is local to this window; it never copies files,
creates folders, or synchronizes changes.

## Right-click: the selection or the current folder

- **Selected files / This folder:** change the menu's target without leaving it.
  **This folder** is the panel's current directory, not a selected child folder.
- Right-clicking an unselected entry selects that entry. Right-clicking an
  already selected entry retains the multi-selection.
- **Selected files:** Open, applicable Open with/View/Edit, Copy/Cut, direct
  Copy/Move to the other panel, Rename, Duplicate, symbolic links, Trash or
  archive removal, archive actions and Properties as supported by the target.
- **This folder:** Sort by, View, New file (local), New folder, Paste here, Refresh, Terminal here
  and Properties where applicable.
- **Select same file type:** replace the selection with visible ordinary files
  sharing the clicked file's case-insensitive extension. Folders and links are
  excluded; it is not MIME detection. Recognized compressed-TAR suffixes remain
  distinct from a plain compressed stream.

For a local **New folder**, Listi suggests “New folder”, then “New folder 2”, “New folder 3”, and so on, choosing the first free name. Edit it or confirm it as shown. If someone takes that name first, Listi does not replace it or silently pick another.

![The local file menu with Selected files active, This folder available, and actions for the selected image](../../screenshots/file-context.png)

*Choose the target first: Selected files applies to the image; This folder acts on the containing folder.*

**Sorting and type selection are different:** sorting supports **Name, Size and
Modified**, each ascending or descending in the ordinary local Details view. Recursive Flat View also offers **File type** sorting.

## Navigation, views and selection

- **Select > Restore previous selection:** recover the previous selection in this panel’s current local folder. Only entries that are still visible and have the same identity can be selected again. This does not undo file operations.
- Independent Back/Forward history per panel; double-click folders, use an
  editable path, or go up with Backspace while browsing the list.
- **Go:** Parent, Root, Home, Desktop, Disks and Trash on the current volume.
- **Places:** save the current location under a name, rename it, forget it or
  reopen it. Saving a place is not saving credentials.
- **Same folder in other panel:** open the active location on the other side.
- **View:** Details, Icons, Mini icons (small icons beside filenames), Large icons, Thumbnails and Miller columns; optional folder tree per
  panel. Thumbnails shows still frames from supported local video files. If a
  frame cannot be decoded, the normal file icon remains. Details columns can
  also be used to choose sort order.
- **Group by file type:** in a local Details view, keep matching file extensions together.
  The Name cells show the group labels; folders, links and extensionless files have their own groups.
  Column headers still choose how files sort inside each group. Descending reverses the group
  order as well. Turn grouping off to return to the same sort across the whole list.
  **Remember view for this folder** keeps the grouping choice for the next visit.
- **Remember view for this folder / Use pane view for this folder:** save or clear
  the folder's display mode. In Details this also remembers the primary Name,
  Size, Modified or custom BFS attribute sort and its direction. A remembered
  attribute and any other custom columns you chose are shown again when you reopen that folder. Click a different standard
  or custom attribute header to update it. Secondary sort keys are not saved. Right-click empty space and open **View** to change modes (including Miller columns), remember a folder view, or use the workspace default.
- **Save named folder layout...** (main browser window): enter a new name to save the
  current local folder's view mode, primary sort and direction, custom attribute columns,
  and file-type grouping. Temporary Music/Mail column presets are not saved. In another
  local folder choose **Apply named folder layout** and the saved name. That folder now
  remembers its own copy, including after Quit. Saving a name does not change the source
  folder's settings. Applying it does not change other folders or panel defaults.
- **Folder notes:** A local folder with a readable `README.md` shows an
  excerpt above its file list. If there is no usable Markdown note, Listi
  tries `README.txt`. The header reads at most the first 192 bytes of each
  candidate as plain UTF-8, folds whitespace and marks a shortened excerpt
  with an ellipsis. Empty excerpts, binary prefixes and links are not shown.
  Use **Hide README.md** or **Show README.md** (or the corresponding
  `.txt` button) to collapse or expand notes in just that panel. The README
  remains an ordinary file: select it for Quick view or open it as usual.
- **Type to select:** with the file list focused, type the beginning of a file or folder name to select it without opening it. After a one-second pause, the next letter starts a new match. This also works in icon views and Miller columns.
- **All, None, Invert:** apply to the visible list; filtered-out entries do not
  silently rejoin the selection when revealed.
- **Selection summary:** selected file bytes, folder/link counts and unavailable
  sizes are distinguished. Folder contents and link targets are not recursively
  included in that byte total. The status bar also shows the oldest and newest
  local modification dates among the selected visible entries. A single day is
  shown once; missing dates are marked rather than treated as January 1970.
- **Filter this folder** defaults to **Literal**, which matches text without regard to case, including letters such as Å and Æ. In a local Files panel, choose **Glob** to match whole names with case-sensitive wildcards such as `*.txt`, `file?.pdf`, or `[ab]*`. In Literal mode, `*.txt` is literal text. Choose **Regex** to search names with a case-sensitive POSIX extended expression, for example `\.(jpg|png)$`. Regex allows up to 128 bytes and does not support counted repeats or backreferences. A draft expression that cannot be applied leaves the previous list and selection in place. Clear or Escape removes the filter text; Enter returns to the list. No mode searches subfolders; use **Listi > Find files…** for that.
  The filter is a literal name match, not a wildcard expression.
- **Keyboard selection:** Space toggles the focused entry; icon views also
  support arrows, Shift+arrows for range selection, Home/End and Enter to open.
  Tab switches panels in the dual-panel workspaces.

![The pattern-selection confirmation reporting two visible text matches before replacing the selection](../../screenshots/pattern-selection.png)

*Review the visible match count before selecting the files.*

## Search and comparison controls

- **Save / Forget search:** keep named criteria rather than frozen result rows.
- **Show original in panel:** navigate from a search hit back to its location.
- For a local name or content search, enter another absolute folder path in
  **Second folder (optional)** to search both once. The folders share the search
  limits, and overlapping folders are not searched twice. Each hit keeps its
  original location. **Save**, **Recent** (with **Remember recent searches** on),
  and **Open as file list** preserve both folders and the criteria. A file list
  only makes matches actionable after a complete scan; use Find files to see
  partial matches. Clear the second folder before switching to a BFS formula.
  BFS formulas and live updates use one folder.
- An incomplete local name or content search can still show matches. Its status
  gives the skipped count and, when available, the first skipped path and why it
  was skipped. Hover over the status to read the full message.
- **Copy results report** copies the displayed paths in their current order,
  with their count, requested folders and search status. Stop a running or live search first.
  Each path is on one line and uses percent encoding for exact filename bytes,
  including spaces (`%20`), newlines (`%0A`), and literal percent signs
  (`%25`). A report over the 4 MiB clipboard limit is not copied.
- **Use creation date / Include Trash / Live:** explicit search choices where
  applicable. Clear filters removes the extension/size/date conditions without
  clearing the name, BFS formula or search root.
- **Show matching entries:** include matches in folder-comparison results rather
  than displaying differences alone. Select a result for paths, digests and
  error details. Size-only equality is not content verification.

## Tools and preferences

- **View > Show function buttons:** toggle the button bank in Tvískipt or
  Smiðja. Each remembers its own choice. **Full action buttons** can be
  changed only while **Show function buttons** is checked. Hiding the buttons
  preserves the selected mode. If the buttons do not fit, use
  **View > Function actions** instead.
- **Terminal here:** **Active lister** (Command+T) starts a shell in the active
  local folder. Choose **Left CLI** or **Right CLI** to open or focus the shell
  belonging to that file panel, even if the other panel is active. Both can run
  together. Navigating a file panel does not change its shell's working
  directory. Use **Terminal here** again from a different local folder to
  replace its docked shell after confirmation. Opening a saved working set
  does not launch a shell. Choose **Left CLI** or **Right CLI** to start a fresh
  shell in that CLI's saved starting folder. If no folder was saved or it no
  longer exists, Listi uses the panel folder. **Active lister** still starts
  here. Working sets do not store commands, history or jobs.
- **Listi > Terminal dock position:** move the shared CLI dock below, right, above or left of the
  file panels. The **Move** control on either docked CLI cycles these positions.
  **Detach CLI** moves only that shell to its own window. **Dock CLI** or the
  detached window's close button returns it to the dock. Moving a CLI preserves
  running commands, shell state and scrollback. **Close CLI** ends only that
  shell.
- **Detached Listi CLI** (Command+Shift+T) opens or focuses the active lister's
  CLI in its own window. To do this in one click, add **CLI in its own window**
  under **View > Workspace > Customize workspace…**. **External terminal
  window** launches the separate terminal application configured in Settings.

  ![Shell docked below the Lunar atlas file panels](../../screenshots/terminal.png)

  *Check the shell’s working directory with `pwd`. Browsing to another folder above does not redirect a running shell.*

- **View as hex:** select one local regular file and choose **Files > Open and edit > View as hex** or use its context menu. Each read-only page shows up to 256 bytes with hexadecimal offsets and printable ASCII. Use **Previous page** and **Next page** to browse. This also works for text files and names without extensions; it does not change how files normally open.
- **Open with:** open one file with another application, or change the Haiku default for that file type.
- **Properties:** inspect metadata and explicitly save supported local typed
  attributes or ordinary permissions; opening the window alone changes nothing.
- **Workspace defaults:** All workspaces start in Details. Change each default in **Listi > Settings**. A remembered
  folder view takes priority. **View > Active pane view > Use workspace default**
  clears the current folder and panel overrides.
- **Settings:** show/hide file icons, Size/Modified columns, the action button
  bank and the command field where the workspace exposes them; choose list font,
  file/folder/link colors, editor and terminal applications.
- **Command field:** type a command and press Enter to run it in a separate
  terminal, starting in the active local folder. For example, `pwd` prints
  that folder’s path. The shell stays open after the command finishes.
  Showing the field does not start a shell or run anything.

## Navigation, selection and native tools

**Select > By pattern** previews the number of visible
names matching a case-sensitive shell pattern, for example `*.pdf`. A question
mark matches one character: `?.pdf` matches `å.pdf`. The command
includes matching files, folders, links and visible dotfiles, never the
parent row. Choose **Select** to replace the panel selection, or **Cancel**
to keep it. Zero matches leave the selection alone. Changing the panel or
its listing invalidates the preview. This command neither changes the name
filter nor searches inside folders.

In a local Files panel with a name filter applied, **Select > Use filter as selection**
selects the visible matches and clears the filter so you can see the rest of the
folder. It uses the current Literal, Glob, or Regex mode without asking for another pattern.
If there are no selectable matches, it leaves the filter and selection alone.

Panels offer details, icon and thumbnail views, history, saved places and optional
folder trees. Switching workspace retains the panel objects rather than
restarting file work. **Select same file type** replaces the active panel's
selection with visible ordinary files sharing an extension; it is not MIME or
content detection. `.jpg` and `.jpeg` remain distinct.

## BFS columns and searchable attributes

In Properties select an attribute and click **Show in Details**. The originating
panel switches to Details and displays that attribute for each ordinary local
file or directory. Choose up to four columns. **Remember view for this folder**
in Details saves them for that folder, even when sorting by Name, Size or
Modified. Adding or clearing columns in a remembered folder updates that
folder's choice. Without a remembered view, the choice is temporary for the
panel. **Clear attribute columns** removes the custom columns; if their
removal takes away the primary sort, the list returns to Name. Missing and empty values have distinct labels. In ascending order,
unavailable values sort before numbers, which sort before text. Numbers sort
by value; numeric-looking strings remain text. Long values are previews, not
editors.

## Make an attribute searchable

**Make searchable…** names the volume before creating an index there. This is a
volume-wide action, not a change to the current folder. Listi supports the BFS
index types string, signed 32/64-bit integer, float and double. It checks an
existing index instead of replacing it, and checks whether a native query
returns the selected entry. Creating an index does not rewrite or backfill old
attributes. Use Find files' volume query mode to search an indexed attribute.
