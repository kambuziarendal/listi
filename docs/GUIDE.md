# Workflow guide

This guide covers **Listi 0.38.2-1 for Haiku**. For the earlier public alpha, see the [0.38.0-51 guide](https://github.com/kambuziarendal/listi/blob/v0.38.0-51/docs/GUIDE.md). Finish the write and unmount before removing a FAT drive. [Physical USB incident and field limit](VERIFICATION.md#physical-usb-disconnect-during-copy).

**Start with a task**

- [Compare the four workspaces](#choose-a-workspace) · [Stack or tile windows](#independent-file-windows)
- [Open two folders or save a working set](#window-names-and-layouts) · [Move a tab to another window](#folder-tabs)
- [Copy or move a selection and check the result](#panels-and-jobs) · [Compare two folders](#folder-comparison)
- [Find files across folders](#filtering-and-search) · [Collect originals on the Shelf](#navigation-selection-and-native-tools)
- [Music, video, audiobooks and photos](#music-video-audiobooks-and-photos)
- [Preview or edit a file](#inspect-and-edit-a-file) · [Work inside an archive](#archives) · [Connect to a server](#network-locations)
- [Save and restore a folder version](#manual-folder-history) · [Set up automatic history](#automatic-folder-history-optional)
- [Read an interrupted FTP download report](#read-an-interrupted-ftp-download-report) · [Undo or redo a file action](#undo-and-redo-file-actions)
- [Read a panel selection with hey](#read-a-file-selection-with-haiku-hey) · [Complete scripting guide](SCRIPTING.md)

For a shorter introduction, see the [feature tour](FEATURES.md). The [screenshot notes](screenshots/CREDITS.md) identify the builds shown; some controls differ between versions.

## Music, video, audiobooks and photos

- **Play a folder:** Select a local song or video and choose [View → Play from this folder…](#folder-player). The player continues in pane order. To keep a list for later, export a playlist from Album view instead.
- **Make a playlist:** In [View → Album view…](#albums-and-m3u8-playlists), Command-click the tracks you want and choose **Export Selected Tracks…**. The M3U8 lists them in display order and points to the original files.
- **See artist names:** In a local Details folder containing mostly audio, choose [View → Music columns (Artist, Title, Album, Track)](#music-and-mail-columns). Listi reads Haiku attributes and local tags without looking anything up online.
- **Resume a book or find an episode:** Open your library folder and choose [View → Audiobooks… or View → Podcasts…](SPOKEN.md). Resume a book at its saved part and time, choose an embedded chapter when available, or find unplayed episodes.
- **Find subtitles:** [Add a subtitle beside a video](#subtitles) or choose **Files → Download subtitles…** to look for timed captions on Wikimedia Commons or Internet Archive.
- **Browse pictures by date:** Open a local picture folder and choose [View → Photo calendar…](#photo-calendar). Browse by day, month or year using JPEG capture dates. Photos without a usable date appear under **Unknown**.

## Window names and layouts

Open **View → Command palette…** (Command+Shift+K) to search enabled menu
actions, saved places, the active panel’s recent folders and named working
sets together. Type part of a name or path, use ↑ or ↓ and press Enter.
Folders open in the active panel. Actions use the normal menu flow; a
working set opens its usual preview for confirmation. Esc cancels.

The file window title follows the active folder. Use **Window > Name window…**
for a role such as “Invoices”; the name stays put while you navigate. **Use
folder name** restores the automatic title. Neither choice changes the source
or destination of a file operation.

**Window > Open windows…** lists the file manager, detached Listi CLIs, editors
and standalone previews. Select a row to see its full location, rename it or
activate it. Equal names are allowed; the number identifies that open window.
A CLI shows where its shell started, not the shell’s current directory. Docking
a CLI removes its floating window from the list without stopping the shell.
Names normally last for the life of the window. To reuse a layout, choose
**Window > Save working set…**, name it and select the file windows to include.
**Open working set…** previews the number of windows and their active panel locations before opening them. It adds new windows with their saved names, positions,
layouts and folder tabs. Each local tab restores its sort field and direction.
When Details was sorted by a custom attribute, Listi reopens that column by
name; an older set with only an unnamed custom slot falls back to Name.
Each tab restores its own selection after its listing completes.
Missing entries stay unselected. Local files are matched by identity, archive members
require the saved archive version, and server entries are matched by their listed paths.
Older sets without selections still open normally. If only some windows were queued,
retry in the same dialog to open just the remaining ones. Opening a set does not close other windows, launch
shells, repeat file operations or overwrite the saved set. If a folder is
unavailable, reconnect its volume and reload, or enter another location.

Select local files and choose **Files > Copy to window…** to copy to the
active file panel of another window. The chooser shows each window's name,
ID and current writable local folder. Navigation after ordering the copy
does not redirect it. Search results and virtual locations are not destinations.

On a fresh installation, the optional setup previews **Einn**, **Askr**,
**Tvískipt** and **Smiðja**. Choose visible tools and whether explicit external
folder requests should open windows, add tabs or ask each time. Navigation
within a panel is unchanged. **Apply setup** saves the choices; **Skip** or
**Cancel** keeps the current settings. Reopen the setup through **Help > Layout
introduction…**. Existing preferences are not reset on upgrade.

Opening **Einn**, switching to it, or detaching a tab to it gives you a compact single-panel window. Resize it normally. Switching back in the same window restores the previous multi-panel frame. To save versions while Listi is closed, see [automatic folder history](#automatic-folder-history-optional). The helper remains off until you enable it in its settings.

### Choose a workspace

Switch under **View > Workspace**. The examples below use the same project folders so you can compare what changes.

![Einn showing the three files in Field notes](screenshots/workspace-einn.png)

*Einn: use a single list when you only need one folder.*

![Askr with Field notes selected in the folder tree beside its file list](screenshots/askr.png)

*Askr: switch between branches in the tree without losing sight of the project hierarchy.*

![Tvískipt with Field notes on the left and Publication on the right](screenshots/tviskipt.png)

*Tvískipt: keep source and destination in view. Here the Copy button names Publication as the destination.*

[![Smiðja with the src folder tree, tests in Flat View, a C++ header open for editing, two docked terminals and a Shelf title tab](screenshots/smidja.png)](screenshots/smidja.png)

*Smiðja at work on Listi itself: browse src on the left, scan tests in Flat View and edit the selected header in the Inspector. The terminals are open in src and tests; the Shelf shares the window stack. Select the image to see all 2560 × 1440 pixels.*

### Folder tabs

Each file pane has its own folder tabs, separate from the Files, Search and Preview tools in Smiðja. **Window > Folder tabs** opens a new tab in the selected folder (otherwise here), duplicates a tab with its current state, renames or moves it, closes it, or reopens the last tab closed in that pane. A single tab stays hidden unless **Always show folder tabs** is selected or the last closed tab can be reopened from the strip. The last file tab cannot be closed on its own; close the window instead.

Click a tab name to switch to it, or click its **×** to close that tab without switching first. The **…** menu shows tabs that do not fit and lets you reopen the last closed tab.

![Field notes and Publication tabs below the menu in one file window](screenshots/tabs.png)

*Click Field notes to return to the other folder in this pane. These tabs switch folders, not windows.*

While browsing files, use **Command+Option+T** for a new tab, **Command+Option+[** and **Command+Option+]** to cycle, and **Command+Option+W** to close a tab. Command+T and Command+Shift+T still open the terminal. The tab strip is for navigation, not a file-drop target: drop onto the file view of a real folder. Switching tabs does not redirect an already queued copy.

**Window → Detach tab to Einn window** opens a compact single-pane window and moves the active tab, including its navigation history, filter, view and selection. If you detach the only tab, the original pane opens your home folder. The new window keeps its own queue and uses session-local layout preferences; its layout does not change the initial browser’s saved workspace. Right-click a folder tab to detach that specific tab or move it to the opposite file panel. **Window → Move tab to window** moves the active tab into the active file panel of the window you choose. The source window stays open, including any jobs running there. The CLI label identifies its owning tab; when you move that tab its CLI follows it without restarting the shell. A running file operation and the other pane’s CLI stay in the original window. You can switch the detached window from Einn to any other workspace. Closing the original window does not close a detached file window. Tabs belong to the current session unless you explicitly save their window in a working set.

### Independent file windows

Choose **Files → New window** (Command+Shift+N) to browse the active folder in another native window. The new browser uses the saved workspace layout and starts its own history, selection, filter and operation queue; Command+N still creates a folder. Choose **Open in new window** from Files or a folder’s context menu to start in the selected folder. The windows can show the same location, and Haiku’s usual Stack & Tile controls work on them.

![Field notes and Publication window title tabs sharing one frame](screenshots/stack.png)

*Stack: use Haiku’s title tabs above the menu to bring either independent Listi window to the front.*

![Two Listi windows tiled side by side, each with its own title and menus](screenshots/tile.png)

*Tile: keep both windows visible. Unlike Tvískipt, each side is a separate browser with its own operation queue.*

From Terminal, use `/boot/system/apps/Listi --new-window [directory]`. Without a directory it opens the default location. In Preferences, the separate-window launch option controls whether launching Listi again from Tracker or Deskbar opens a browser; selecting an existing window only activates it.

To have other applications open folders in Listi, choose **Listi** under
**FileTypes → Folder → Preferred application**. Installing Listi does not
change your current choice. Select **Tracker** there to switch back. This
setting applies when an application asks Haiku which app should open a folder;
it does not replace the desktop or redirect requests sent directly to Tracker.

**Close window** (Command+W) closes that browser; **Quit Listi** (Command+Q) requests application-wide shutdown. Close a browser’s CLI sessions and finish or cancel its file operations first. Closing the last browser normally quits Listi. Additional browsers keep layout changes for the session; global preferences, Places, and saved searches are shared.

## Mount or unmount a volume

Open **Disks**. Right-click an unmounted volume and choose **Mount** to make it available, or right-click a mounted volume and choose **Unmount**. Double-clicking a mounted volume still opens it. Listi does not offer to format unrecognized partitions.

Finish transfers before unmounting. If Haiku reports that the volume is busy, close files using it and retry. Unmount every mounted volume on a removable drive before unplugging it. This feature does not fix the known Haiku FAT crash on unexpected removal.

## Panel controls

Available actions depend on whether the location is local, in an archive or on
a network server. Unsupported actions are disabled.

### Right-click: the selection or the current folder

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
  excluded; it is not MIME detection. Recognised compressed-TAR suffixes remain
  distinct from a plain compressed stream.

For a local **New folder**, Listi suggests “New folder”, then “New folder 2”, “New folder 3”, and so on, choosing the first free name. Edit it or confirm it as shown. If someone takes that name first, Listi does not replace it or silently pick another.

![The local file menu with Selected files active, This folder available, and actions for the selected image](screenshots/file-context.png)

*Choose the target first: Selected files applies to the image; This folder acts on the containing folder.*

**Sorting and type selection are different:** sorting supports **Name, Size and
Modified**, each ascending or descending in the ordinary local Details view. Recursive Flat View also offers **File type** sorting.

### Navigation, views and selection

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
- **Remember view for this folder / Use pane view for this folder:** save or clear
  a folder-specific display-mode override. This is not a saved workspace or a
  promise to remember every column, tree or sort setting per folder. Right-click empty space and open **View** to change modes (including Miller columns), remember a folder view, or use the workspace default.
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
- **Filter this folder** matches literal text without regard to case, including letters such as Å and Æ. It filters only the visible names in this pane. Use **Listi → Find files…** to search subfolders. Clear or Escape removes the filter; Enter returns to the list.
  The filter is a literal name match, not a wildcard expression.
- **Keyboard selection:** Space toggles the focused entry; icon views also
  support arrows, Shift+arrows for range selection, Home/End and Enter to open.
  Tab switches panels in the dual-panel workspaces.

![The pattern-selection confirmation reporting two visible text matches before replacing the selection](screenshots/pattern-selection.png)

*Review the visible match count before selecting the files.*

### Search and comparison controls

- **Save / Forget search:** keep named criteria rather than frozen result rows.
- **Show original in panel:** navigate from a search hit back to its location.
- **Use creation date / Include Trash / Live:** explicit search choices where
  applicable. Clear filters removes the extension/size/date conditions without
  clearing the name, BFS formula or search root.
- **Show matching entries:** include matches in folder-comparison results rather
  than displaying differences alone. Select a result for paths, digests and
  error details. Size-only equality is not content verification.

### Tools and preferences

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
- **Dock position:** move the shared CLI dock below, right, above or left of the
  file panels. The **Move** control on either docked CLI cycles these positions.
  **Detach CLI** moves only that shell to its own window. **Dock CLI** or the
  detached window's close button returns it to the dock. Moving a CLI preserves
  running commands, shell state and scrollback. **Close CLI** ends only that
  shell.
- **Detached Listi CLI** (Command+Shift+T) opens or focuses the active lister's
  CLI in its own window. To do this in one click, add **CLI in its own window**
  under **View > Workspace > Customize workspace…**. **External terminal
  window** launches the separate terminal application configured in Settings.

  ![Shell docked below the Lunar atlas file panels](screenshots/terminal.png)

  *Check the shell’s working directory with `pwd`. Browsing to another folder above does not redirect a running shell.*

- **View as hex:** select one local regular file and choose **Files > View as hex** or use its context menu. Each read-only page shows up to 256 bytes with hexadecimal offsets and printable ASCII. Use **Previous page** and **Next page** to browse. This also works for text files and names without extensions; it does not change how files normally open.
- **Open with:** open one file with another application, or change the Haiku default for that file type.
- **Properties:** inspect metadata and explicitly save supported local typed
  attributes or ordinary permissions; opening the window alone changes nothing.
- **Workspace defaults:** All workspaces start in Details. Change each default in **Listi > Settings**. A remembered
  folder view takes priority. **View > Active pane view > Use workspace default**
  clears the current folder and panel overrides.
- **Settings:** show/hide file icons, Size/Modified columns, the action button
  bank and the command field where the workspace exposes them; choose list font,
  file/folder/link colours, editor and terminal applications.
- **Command field:** type a command and press Enter to run it in a separate
  terminal, starting in the active local folder. For example, `pwd` prints
  that folder’s path. The shell stays open after the command finishes.
  Showing the field does not start a shell or run anything.
- **Operations:** file jobs appear at the bottom of the browser by default. To make progress, errors and conflict prompts easier to see, choose the separate window in Settings. You can stack, tile or minimize it. A decision appears at the top of its browser. Choose **Review decision** to answer it. A stacked Operations tab may come forward; a detached window does not take focus. The same job controls are available in either location: pause/resume,
  cancel, skip a conflict or choose **Keep both** when offered. For a local copy
  or move onto an existing regular file, Keep both gives the incoming file a
  separate numbered name. Listi does not move the existing file aside to replace
  it. For a new file, allow space for both the staging file and the final copy.
  During publication the **new** name may be visible before all bytes arrive.
  If interrupted, consult the job report before using the new file.
- The live queue lists the active job and the jobs waiting behind it. Each job
  has its own progress bar. Waiting bars stay empty; an active transfer with
  an unknown total shows the bytes reported so far instead of a percentage.
  **Hide queue** folds the rows away but leaves the job counts visible.
  Conflict questions and their answer buttons stay visible even with the queue folded.
  Use **Show details** for full paths, conflict previews, repeat choices and
  finished jobs in **Recent activity**.
- At a local Copy file conflict, choose **Preview identical files…** to
  inspect the pending source and destination pairs, including files in folders
  that can merge. Only **Verified identical** matches the proposed skip rule:
  both files were read and their SHA-256 hashes matched. **Different** and
  **Unknown** are not matches. This snapshot checks file contents, not BFS
  attributes. Close the preview without applying to leave the question unanswered.
  Choose **Skip verified matches** to use only the matches shown, for this copy
  job only. Listi rechecks each pair's identity and contents when it reaches
  that conflict. Replaced files, changed or unreadable pairs and other
  nonmatches still use ordinary conflict handling. If the preview cannot keep
  both files open within its descriptor budget, it marks that pair **Unknown**. **Details** identifies
  each file actually skipped by the rule. Manual Skip, Keep both and Abort
  remain available at ordinary conflicts.
- To keep files by modification time instead, choose **Preview newer destinations…**.
  **Destination newer** means the existing file was modified strictly later
  than the incoming source, even if their contents differ. **Source newer**,
  **Same modification time** and **Unknown** are not matches. Choose **Skip
  newer destinations** to skip only the matches shown for this job. Listi
  rechecks both files against the preview, including their identities, times
  and contents. A changed or replaced file returns to the normal conflict
  question; **Details** identifies the files the rule actually skipped.
- To compare file lengths, choose **Preview by size → Destination larger than source…**
  or **Destination smaller than source…**. The preview lists source and
  destination paths with their exact byte counts. Zero is a known size;
  **Same size** does not mean the contents are identical. Close to leave the
  job waiting, or choose **Skip larger destinations** or **Skip smaller destinations**
  to skip only the displayed matches in this copy. Equal, unknown, changed
  or replaced pairs still require an ordinary decision. **Details** records
  which files the size rule actually skipped.
- In either the time or size preview, choose **Keep both for matches** to
  copy each still-matching source under a free numbered name (for example,
  `Photo (2).jpg`). The existing destination is not replaced. If a suggestion
  is already taken, Listi checks for another free name. A changed pair goes
  back to ordinary conflict handling. Closing the preview makes no decision,
  and the choice never carries to another job. **Details** shows the actual
  destination of each completed rule copy.
- Existing folders can merge. A folder with a different on-disk spelling is
  not merged automatically on retry; use a separate name if both should survive.
- When downloading network folders, new local folders start private. Check **Details** after interruption: existing folders keep their permissions. If a destination grants group or other access that the source does not grant, choose a different destination.
- **Files → Check before copying…** checks the local selection against the folder
  in the other panel without copying anything. Open **Show details** for names
  and reasons. Existing names are checked at the top level; on confirmed FAT32,
  Listi also applies the copy worker’s name and file-size checks. This is a
  snapshot, not a reservation. Use the ordinary Copy command when ready.
- Before choosing **Files → Copy to other panel**, look for **Rough copy time**
  beside the copy command or in the transfer direction line. It uses the selected
  files’ listed sizes and the most recent measured copy to that mounted volume.
  **No history for this volume** means no usable sample; **size unknown** means
  the total is not known (for example, a selection includes a folder or link).
  Listi does not scan the source tree or write a test file for the estimate.
- Only fully completed local copies with at least 64 KiB delivered and 1 ms
  of active regular-file copying update the estimate. Staging and publication
  time count, but delivered bytes count only once; pauses, queue time and waits
  for answers do not count. Cancelled, failed and skipped jobs do not train it.
  Different sources, file sizes or competing I/O can change the actual duration.
  Recent timings can survive a Listi restart within the same boot; a remounted
  volume starts without history rather than inheriting a speed by name or port.
  An unavailable estimate never disables copying.
- To schedule a backup rather than copy now, mount the backup disk, open its
  existing destination folder in the other Files panel, select regular local
  files outside that disk, and choose **Files → Copy when backup disk reconnects**.
  **Operations** lists the source selection and destination. Wait for **Waiting
  for reconnect** while Listi records SHA-256 fingerprints. You can browse,
  run ordinary copies, or select that waiting job and choose **Cancel selected**.
- The destination must be writable BFS. For a disk device, Listi requires both
  its BFS volume ID and a hardware-reported, globally unique SCSI logical-unit
  identifier (IEEE registered NAA on a fixed-media device). For a Haiku disk
  image, unmount and remount the **same registered image device**. Unregistering
  it ends the job: an image reopened by filename could be a different disk.
  Labels, mount paths and USB ports are not identities. Disks without a supported
  identity can still be copied to immediately.
- When that disk is mounted again, even at a different path, Listi checks the
  original folder and every selected source revision, fingerprint and target
  name before copying. A changed source, replaced folder or occupied name stops
  the selection. Files are never replaced; a race or cancellation during the
  copy can leave already delivered files. See **Operations → Details** for the
  actual outcome. A job is single-use and belongs to this window. It is not
  saved or replayed when Listi or Haiku restarts. Cancel waiting jobs before
  closing the window normally.
- Before a local copy to a confirmed FAT32 volume, Listi checks the sizes of the
  selected regular files, including files inside selected folders. One file of
  **4 GiB or more** stops the whole selection before anything is copied.
  **Operations > Details** names the files and their sizes. Reselect without
  those files, or choose a filesystem that accepts them. The largest FAT32 file
  is 4,294,967,295 bytes.
- The same check stops the whole copy if two incoming file or folder names
  differ only by ASCII letter case in the same destination folder (for example,
  `Photo.JPG` and `photo.jpg`). **Details** shows both sources and their
  intended target paths. Rename or reselect the sources, or use another
  destination. The same names in different target folders do not collide.
- Listi also stops before writing when a selected or nested entry has a
  name that Haiku's FAT driver rejects: `"`, `*`, `:`, `<`, `>`, `?`, `\`,
  `|`, ASCII control bytes below space, only dots and spaces, or a leading
  dot with no other dot (for example, `.profile`, but not `.profile.old`).
  It checks reserved short names such as `CON`, `prn.txt`, `COM0` and `LPT9.X`:
  the bases CON, PRN, AUX, NUL, COM0–9 and LPT0–9, optionally followed by a
  one-to-three-character extension of ASCII letters, digits or underscores.
  On the tested Haiku R1 beta 6 revision (hrev59866+79), this includes short
  extensions such as `é` that convert without requiring a numbered alias.
  It does not reject longer names merely for starting with one of those bases.
  On that revision, a character outside the Basic Multilingual Plane (such as
  the camera in `📷.jpg`) cannot be encoded. For other well-formed UTF-8 names,
  the driver selects its short-name conversion from the **whole name**. Its
  default table rejects bytes 0x7F through 0xA0, including DEL: `CÖN.txt`
  fails, but `cön.JPG` works. Characters in the driver's Japanese ranges select
  a different conversion: `CÖN.日本` does not fail that byte check. These
  conversion-specific checks are not assumed on other system revisions.
  For a symbolic link, only its own name is checked; the target is not followed.
  **Details** shows the source, intended destination and reason. Rename or
  reselect the source, or choose another destination.

These checks use the mounted FAT volume's readable disk geometry, not its
label. They do not predict other generated short names, every encoding failure or
all spelling changes: for example, the driver can accept a trailing space or
dot but store the name without it. A clean check does not reserve space or
names; ordinary conflict and copy-time checks still apply. If FAT32 cannot be
confirmed, Listi uses ordinary copy handling.

- A regular copy to FAT can ask **Copy without attributes**: the file bytes can
  be copied, but the FAT volume cannot store the Haiku attributes on the source.
  Consent applies only to this copy job on that volume; the original retains
  its attributes either way. For a selected BFS file moved to FAT, Listi can
  verify a filename-derived MIME type on the final file. If FAT cannot represent
  the source attributes, choose **Copy without attributes** to copy that file
  instead, or **Cancel move**. A copy made this way leaves the original in its
  folder, not in Trash. Other selected files are decided separately.
- If double-clicking a FAT text file reports “File is mistakenly marked as executable”, right-click the same file and choose **Open with…** to select your text editor. This is an opening error, not a failed transfer.
- After an ordinary successful copy the status line shows what went where.
  **Details** retains the results. A **Failed** row marks an operation on that
  entry, not damage to the original file.

### Send the selection to a chosen application

In **View → Workspace → Customize workspace… → Selection action**, name the button,
choose a native application, then **Save**. Select local regular files and click
the button, choose its name in **Files**, or find it in the command palette.
The application receives the active panel’s selected files in display order as
file references, not shell text. This does not change file associations. Edit
the same fields to rename or retarget it; **Remove action → Save** removes it.
The action is a private preference shared across windows, not part of an imported layout.

### Read a file selection with Haiku hey

Listi publishes `suite/vnd.Kambuzi-Lister` on each browser window. In a
two-panel window, Source means the active file panel and Destination means the
opposite panel. Count with `count SourceSelection`; use `get SourceSelection 0`
for the first selected row in display order. Use `DestinationSelection` the same
way. Each call reads the current selection, not a saved snapshot. Virtual rows
count, but cannot be retrieved as local filenames. An unavailable panel, an
unfinished scan, an out-of-range index or a replaced file is an error.

See [Scripting Listi with hey](SCRIPTING.md) for the full command guide and examples. To discover the commands, use `hey application/x-vnd.Kambuzi-Lister getsuites of Window 0` with a browser window open.

This shell example opens a folder in window 0, explicitly selects all visible
entries and passes the first selected local path to Haiku's `ls` as one argument:

```sh
app=application/x-vnd.Kambuzi-Lister
w=0
folder=/boot/home/Music
hey "$app" set SourcePath of Window "$w" to "$folder" || exit 1
for attempt in 1 2 3 4 5 6 7 8 9 10; do
    ready=$(hey -o "$app" get PathReady of Window "$w") || exit 1
    [ "$ready" = true ] && break
    sleep 1
done
[ "$ready" = true ] || exit 1
[ "$(hey -o "$app" get SourcePath of Window "$w")" = "$folder" ] || exit 1
hey "$app" do MenuItem All of Menu Select of MenuBar of Window "$w" || exit 1
n=$(hey -o "$app" count SourceSelection of Window "$w") || exit 1
[ "$n" -gt 0 ] || exit 0
# Keep any newlines belonging to the filename. Remove only our sentinel
# and the one newline printed by hey -o.
record=$(hey -o "$app" get SourceSelection 0 of Window "$w" && printf .) || exit 1
path=${record%?}
ls -ld -- "${path%?}"
```

### Custom workspaces

Open **View > Workspace > Customize workspace…**, or go straight to **Modules** with **Listi > Settings > Workspaces > Customize current workspace layout…**. The four built-in presets
still work without changing any settings.

- **Action buttons:** remove buttons you rarely use and move the others into
  your preferred order. Removing a button does not remove its menu command
  or keyboard shortcut.
- **Toolbars:** edit an ordered collection of named button bars. For example,
  select **File actions**, choose **Between panels** and click **Update toolbar**.
  Enter **Foto**, choose **Top**, and click **New toolbar**. Pick a command and
  click **Add button** for each button you want. An optional label belongs only
  to that occurrence. **Move to toolbar** preserves its identity; removing a
  button does not delete its command. Use **Earlier** and **Later** to change
  order without dragging. Top, bottom, left, right and between are available;
  between uses the bottom in a single-panel workspace.
- **Selection action:** use **New action** and **Keep in draft** to configure
  multiple programs, then place them on the **Toolbars** tab. Profiles store
  placement, not executable paths. Unknown actions cannot launch. **Save**
  applies the draft; **Cancel** discards it. Reset restores the standard bank
  without deleting your profiles or private actions.
- **Modules:** place the button bank and command line above or below the panels,
  position the folder trees and name filters, or move the preview before or
  after the file panels. Arrange the panels side by side or vertically. The
  preset still determines which tools are available. Enable compact buttons
  to reflow the bank in a narrow window; turn the option off to keep the
  standard grid. Resizing does not choose another folder or file view. Stacked
  panels with a preview and both toolbars need more vertical space; side-by-side
  panels are a better fit for shorter screens.
- **Askr and Smiðja sidebars:** right-click a sidebar or open **Sidebar** in the
  panel's display menu to choose **File tree**, **Shortcuts**, **Shortcuts
  above tree**, **Shelf**, **Recent folders**, or **Hide sidebar**. To bring a hidden sidebar back
  in its last mode, right-click an empty area of the file panel and choose
  **Show sidebar**. Choices are remembered separately for each sidebar.
  **Recent folders** lists successful visits in this panel during the current session, most recent first. Click a location to return to it.
  Right-click a folder in the file panel or tree and choose **Add to shortcuts…**.
  Right-click a shortcut in the sidebar and choose **Remove shortcut**, or
  right-click it under **Go → Places**. Both use the same saved destinations.
  The **Shelf** sidebar shows the same references as the Shelf window. Drop
  files onto it, or right-click to add the selected files, remove a reference
  or open the Shelf window for transfer, archive and collection actions.
- **Smiðja preview:** select a file to inspect an image, plain text, source
  code, Markdown or HTML source, a PDF or EPUB page, or audio/video supported by the
  installed decoders. Use the page buttons for PDF and EPUB or **Play preview** for a
  media sample of up to 15 seconds. Selecting media does not start playback.
- **Profiles:** name the current draft and choose **Create**. Later, select a
  profile and choose **Load** to use it or **Update** to replace its saved
  layout. Profiles remember layout, not open directories or selected files.

**Save** applies the draft and its profile changes together. **Cancel** or Escape
discards both. **Reset layout**, followed by **Save**, restores the standard layout
without deleting named profiles, folder-specific views, colours or application
choices.

### Commander shortcuts

Select a local folder and choose **View > Peek inside folder…**; close the preview with Escape or its close button. With Commander shortcuts enabled and the file list focused, point at a local folder and hold **F3** to peek at up to 12 immediate entries. Release F3 to dismiss the preview without navigating, selecting the folder or moving the list. Folder links are not followed.

Peek shows a small album cover beside that same list when it finds usable local
artwork. It checks cover, folder and front images before supported embedded
art (see the album format table), including tracks in numbered disc folders. For a quick preview it
examines at most 512 entries, eight sidecar candidates and eight audio files.
If the album window explicitly fetched an edition cover earlier in this Listi
session, Peek can reuse the last such image for the same folder only when all
its local tracks still match the same saved release. Otherwise it shows just
the list. Folder peek never looks up artwork online, changes a folder icon or writes to
the files.

To learn keyboard equivalents, enable **Show keyboard shortcuts after mouse actions** in
**Listi > Settings… > Workflow**. A short hint appears in the browser after you click a
supported command with a shortcut. It does not take focus. The option is off by default.

Enable **Commander shortcuts (F3, F5 to F8)** in **Listi > Settings… > Workflow**.
In the focused file list, F5 copies to the other panel, F6 moves to the other
panel, F7 opens the new-folder prompt, and F8 opens the normal **Move to
Trash** flow. The same selection, destination and confirmation rules apply as
for the Files menu. The option is off by default and leaves modified keys,
text fields and focused terminals unchanged.

### Archive controls

- Favourite formats appear directly; others are grouped under **More formats**.
  Under **Change format…**, use **Format preferences…** to set a favourite, a default or **Ask for a format every time**. Choose a compression level per
  format where supported. Changing format updates the proposed extension.
  Open dialogs can save different preferences independently. If two dialogs choose
  different values for the same preference, the later dialog reports the conflict
  instead of overwriting the first choice.
- Choose an output folder and name. Extraction proposes a new “... extracted”
  folder rather than merging silently into an existing destination.
- AES-256 protection for supported ZIP/7z creation, with optional filename
  encryption for 7z.
- **Forget archive passwords:** explicitly clear the in-memory password cache
  and pending creation tokens; this does not delete decrypted working copies.
- **Resume archive edits**, **Save archive as**, **Open working folder** and **Start
  from current archive:** manage retained external-editor sessions. Decrypted
  working copies may remain on disk; read the recovery notes below.

![Create archive dialog with ZIP selected and an output path in Issue 01](screenshots/create-archive.png)

*Read the output path before creating the ZIP: the folder shown here is where the new archive will appear.*

## Inspect and edit a file

Choose the view that fits the task:

- **View > Quick view** (Command+Shift+P) shows the current selection next to the active panel in any workspace. In a two-panel layout, it temporarily replaces the other panel on screen. Move through the active list to inspect another file. If another program saves the selected file, click **↻** (Reload preview from file) to read it again without changing your selection. Toggle Quick view off to return to the previous layout; the other panel has not navigated away. Space still selects files.
- To compare selected files without moving the selection, select them in a local file pane and choose **View > Browse selection in Quick view…**. Use the left and right arrows to step through just those files, in the order shown in the pane, not the order you selected them. **Esc** returns to the same selection, focus and scroll position. This command does not assign a new shortcut to Space; Space still selects files in the list.
- From a file’s context menu, **Preview in other panel** (or **Preview beside file list** in a single-panel workspace) opens Quick view without toggling it off. Click **×** or press **Esc** to return to the file list. **Preview in window** opens a separate viewer.
- **View** (Command+Shift+V) opens a separate viewer for one file. Escape or Command+W closes it. **View > Inspector panel** keeps an inspector in a two-panel layout instead.
- **View > Detach Inspector** moves the live Inspector into a resizable window. Put it beside the browser or on another screen. It follows selections in its own browser, not in other Listi windows. Closing the Inspector window or choosing **Dock Inspector** returns it to that browser. An open text draft stays with the Inspector.
- **Edit** (Command+E) opens a supported local text file for editing inside the lister. You can also click **Edit** in its preview. Use **Detach** to move the live draft into a separate editor window, or **Done** to return to the preview. For the configured external editor, use **Files > Edit in external editor**.

### Text, source code and unknown formats

Plain text, code, Markdown and HTML display as text; scripts do not run.
The panel previews the first 256 KiB of a long file; the separate viewer can
show up to 1 MiB. Neither can save a truncated preview over the original.

In the preview, choose **Edit**. For an unfamiliar format, **Try as text…**
opens it only if the complete file passes UTF-8 and binary-content checks.
The editor accepts writable local regular files up to 256 KiB, including any
UTF-8 byte-order mark and line endings. Read-only files, files with set-user-ID
or set-group-ID permissions, symbolic links, archive members, network entries
and files with mixed or classic CR endings cannot be edited here. Archive editing has a separate
[save-back workflow](#editing-an-archive-member).

The editor colours recognised code, markup and Markdown without changing the
file. Above 128 KiB or 4,096 colour runs it uses plain text to keep editing
responsive. Use **Search > Find and replace…** (Command+F) for literal text,
**Find next** (Command+G), or **Go to line…** (Command+L). **View > Wrap lines**
changes the display only. Undo and redo are available in the Edit menu.
An asterisk in the window title marks unsaved changes. **Save** (Command+S)
preserves the original UTF-8 marker, LF or CRLF convention and BFS attributes.
If the file has multiple hard links, Save asks before changing the contents
under all those names. Cancel leaves the draft open and the file untouched.
Listi checks the link count again just before writing. This is not a lock
against another process creating a link during the write.
Closing with edits offers **Discard**, **Cancel** or **Save**.

![Editor showing palette.py beside the file list](screenshots/source-editor.png)

*Use Detach to give the draft its own window. Done takes you back to the preview.*

If the source was replaced or its bytes changed, Listi refuses the save and
keeps the edit open. Copy your edited text somewhere safe before reopening
the file. Listi writes a private original-byte recovery file in the same
folder before changing the original node; the folder must permit creating it.
If restoration cannot be verified, the error gives its path. After an
interrupted save, look for a hidden file beginning with
`.Listi-text-recovery-` in that folder. Compare it with the source before
restoring anything. This is not a version history or a lock against every
application that already has the file open.

### Photos, PDF and media

When converting an image on drop, choosing JPEG puts transparent pixels on a white background. Choose PNG instead to retain transparency when the PNG translator is available. Conversion writes a new file; it does not modify the original.

- **Photos:** open **Image…** for **Fit to window**, **Actual pixels (100%)**, **Zoom in** or **Zoom out**. Scroll over the image to zoom; drag it to pan. These controls do not crop or resize the original file.
- **Camera information:** for a JPEG with recognised EXIF tags, **Image… > Camera details…** can show the camera, lens, capture time and exposure settings. **Show GPS coordinates…** is a separate, explicit choice when location tags are present. The coordinates do not appear in ordinary camera details; no map or network lookup is used to interpret the tags.
- **PDF:** use **Previous** and **Next** to inspect individual pages.
- **E-books:** Inspector and selection Quick view display unprotected, reflowable EPUB books using HaikuPorts’ local MuPDF renderer (`mupdf_tools`, command `mutool`). Use **Previous** and **Next** to read in spine order; the caption shows the current and last layout pages. These page numbers depend on the preview layout, not a printed edition. Text and supported images come from the book itself. Preview does not open a reader, fetch online resources, save a reading position, or change the book. DRM, interactive content and other e-book formats are not supported. The input limit is 64 MiB.
- **Audio or video:** To play a full local audio or video file in Listi, select it and choose [**View > Play from this folder…**](#folder-player). Playback continues in pane order. For a sample of up to 15 seconds, choose **Play preview**; **Stop preview** ends it early. Both use installed Haiku codecs. **MediaPlayer** opens a local file in a separate player. Selecting a file alone does not start playback.

![The selected Earth photograph displayed next to its file list](screenshots/photo-quick-view.png)

*Browse the list to change the preview without opening each photograph in a separate application.*

![The first page of a Lunar atlas guide displayed in the right-hand Quick view](screenshots/pdf-preview.png)

*Read a PDF page beside the folder it belongs to.*

## Panels and jobs

The highlighted panel is the source. Direct Copy or Move uses the other panel
as the destination; clipboard Paste uses the active panel. Accepted jobs retain
their selected paths and target even if you navigate or switch workspace.

For one sound when an entire copy job is confirmed, enable **Play system sound
after a successful copy** in **Listi > Settings… > Workflow**. It is off by
default. Skipped, cancelled or partial jobs stay silent. The job report is
still available whether or not the system can play the sound.

![Copy and Move buttons point from the active list to Issue 01](screenshots/two-panels.png)

*Read the destination on the button before copying. Here it is Issue 01, not the folder containing the selection.*

In a writable local folder, use ordinary **Paste** (Command+V in the file
panel or **Paste here** in its context menu). File references keep their
copy/cut behaviour. For copied text or an image the filename is already
selected: type e.g. `Notes.md` and press Enter, or keep
`Clipboard.txt` / `Clipboard.png`. Escape cancels. The prompt freezes the
contents when opened and never replaces an existing file. Pasting in an
editable text field still inserts text into that field.

If Haiku rejects a local document as mistakenly executable, ordinary double-click checks the file type and bytes. For a confirmed text document, Listi sends the original file to its assigned application, including a preference inherited from the Haiku text type. It does not change file permissions or associations. For an unrecognized file or unavailable handler, choose **Files > Open with...** to pick an application explicitly.

Open **Operations > Details** and choose a job by
number to review its result, even after another job has started. **Recent
activity** lists messages newest first with local timestamps. Select a row for its full receipt; a separate file-opening notice does not replace a job’s result. Dismissing the
newest notice does not dismiss older errors or remove them from the log. A
specific job shows its source and destination paths where available. Large
reports have multiple pages, with errors first.
For a local **Copy** with a known destination, select its job number to see
the destination folder and a graph of measured transfer rates in MiB/s.
Read up to 24 intervals from oldest to newest. The label shows the last
measurement and the peak in that graph. Rates count payload blocks written
to the target, not an estimate of disk flush speed or a delivery receipt.
Pauses and time spent answering questions do not count. While waiting or
after cancellation, a previous reading remains a *last* measurement.
A copy with no measured data shows
no rate, not an estimated speed. Selecting another job switches the graph
to that job; it does not pool copies to the same disk. The measurements
describe this copy, not the maximum speed of the destination. They stay
with the job in this window and are not added to saved copy reports.

The current window keeps the newest 24 finished jobs. In addition, Listi saves
the newest 24 reports of each kind in your user settings (`Listi_copy_reports/`):
local copies, local moves, FTP-to-local downloads, local archive extractions and local archive creations.
These include outcomes, not file contents.
After restarting, open **Operations > Details**, click **Saved copies** and
choose a timestamped job in the **Job** menu. This only reads the reports; it
does not open the recorded source files or start a job. **Clear finished**
clears the window’s list; it does not remove saved copies or recovery records.

For **Files > Move to other panel** between local folders, choose **Move:
_first selected name_**. The report identifies each **Selected entry** and its
intended or chosen destination. A directory rename can be recorded as one
move without listing its contents. For a copy followed by source cleanup,
read the individual entries too: **Copied; source retained** is not a finished
move, and a partially completed folder can contain moved, retained or skipped
children. A successful cross-volume move records the original's Trash path.
**Cancelled** and **Not processed** do not undo earlier entries. A lost rename
reply, interrupted cleanup or failed directory flush can leave a name change
unconfirmed. The report records what was observed, not where the files are now.
Opening it does not revisit either path, offer a receipt or retry the move.
Network and archive operations are not classified as local moves.

For **Files > Archives > Create archive…**, choose **Create archive: _output
name_**. The report shows the requested destination, number of selected inputs
and what happened to the **single archive output**. Private staging did not
create a destination file. A name already occupied was not replaced. If the
job reserved a name but could not confirm the write, the file may be incomplete.
A recorded write can also lack final identity, directory-flush or recovery
confirmation. **Archive published and confirmed** means the job completed
those checks at the time, not that Listi verified each member or that the file
still exists. When a waiting job is cancelled before starting, this window
can still show its selected inputs as **Not processed**. Those pages are not
saved. The durable report contains no source list, password, staging paths or
raw tool output. Viewing it does not open any files from the job or offer
retry or a checksum receipt.

For **Files > Archives > Extract to folder…**, choose **Extract archive: _folder name_**.
The report identifies the local archive and the requested output folder.
**Extracted** means Listi recorded that member's completion and confirmed
publication of the folder. Extracting selected members lists only that
selection and its observed descendants, not other archive contents.
**Staged; not published** is not a delivery: Listi prepares the tree privately
before publishing the new folder. If publication or the final directory check
failed, the report distinguishes that uncertainty from a confirmed extraction.
A cancelled job or one that failed before listing may have no member details.
Reports are historical: they do not reopen the archive, check today's output,
prompt for a password, offer a receipt or retry the job. The report retains
archive, member and destination names, not passwords, staged paths or tool output.

### Read an interrupted FTP download report

In **Operations > Details > Saved copies**, choose the ordinary **FTP download** in the **Job** menu.
Each selected item has a number, a filename and its intended local target
where safe to retain. Read **Copied**, **Skipped**, **Failed**, **Cancelled**,
**Not processed** and any unconfirmed publication separately. A published file
whose directory could not be flushed is not a confirmed durable delivery.
Folder contents can be incomplete even when visible children were copied.
This is what the job recorded, not a check of today's files. Viewing does not
contact the server or offer a retry. Reports omit the server, login, remote
parent folders and raw transport messages; URL-like names may be withheld.
An explicit **Save copy receipt…** can still verify recorded, safely named
regular-file deliveries against the local files.

If you cancel halfway through downloading the second of three files, the first
can be **Copied**, the second **Cancelled** and the third **Not processed**.
To continue, inspect the destination and start a new panel copy of the missing
files. If an unfamiliar file now occupies a target name, choose **Skip** to
keep it and continue with the other files.

### Retry a failed local copy

For a partially failed local copy, choose **Preview retry…**. The preview
checks failed entries on the current report page. If necessary, cancel the
preview and use **Next** to inspect another page. A regular file is eligible
only with a recorded source revision, the original destination folders and
a still-unused target name. Changed, unverified, copied, skipped, partial and
unprocessed entries are not retried. Old or incomplete details do not grant
permission to copy. Select one eligible file and choose **Confirm retry**;
**Cancel** queues nothing. The worker checks the source revision and folder
identities again and creates the final name exclusively. A retry records a
separate copy job; it does not edit the original report. Source revisions use
filesystem identity, size, modification and change times; they are not content
hashes or a snapshot of lost source data.

### Recovery and transfer limits

**Listi → Review interrupted operations…** shows recorded paths without touching
the affected volumes. Choose **Check local paths** for an optional identity
check. You can close the review while a check is pending. It never resumes
the job or deletes a file.

**Moving between local volumes:** Listi copies and checks each root before
moving its intact original into the source volume's Trash. If the source
volume has no supported Trash, use **Copy** instead. On removable media,
remount the destination before verifying important copies. **Compare folders**
in SHA-256 mode checks file contents, not permissions or BFS attributes.
Move within one volume keeps its usual behavior.

For a local move, **Moved** means Listi committed the move. **Copied; source
retained** means the destination copy was made but Listi did not remove that
source entry. **Published; directory flush failed** means the target was
changed, but its persistence after restart is unknown. Compare the target with
the retained source before retrying. **Partially completed** means some changes were made inside the
folder: check its individual entries. **Skipped** identifies an entry passed
over, **Failed** includes the problem, and **Not processed** is not a success.
Other providers can give a job-level error or a recovery path rather than
confirm the state of every file. Concurrent external edits are not prevented.

For a same-server move or rename, Details lists both paths. If the reply is
lost, Listi checks both names and the available identity. **Move unconfirmed**
means it could not prove where that entry ended up; inspect both paths before
selecting it again. If the server supplies no stable destination folder ID,
verified upload bytes do not prove the folder stayed the same throughout the job.
On download, an observed tightening of source folder permissions stops further
publication. Earlier deliveries stay where they were written; an existing
destination folder keeps its own permissions.

To upload to FTP or implicit FTPS, select local regular files, open the server
folder in the other panel and choose **Copy**. **Server name (keep both)** asks
the server to create a new file using STOU. Listi reports the actual name in
Operations after reading the bytes back and verifying their SHA-256. It will
not replace a file or rename over a competing upload. If the server does not
support STOU or cannot identify the new file, Listi reports failure; after an
interruption inspect the reported destination before retrying. FTP folder uploads
and moves are not supported.

Use SFTP for an exact destination name. The server must support publishing the
verified temporary file without replacing an existing name. If its filesystem
refuses that step, Listi reports the failure instead of falling back to an
overwriting rename. Keep the source and check the destination before retrying.

Folder downloads and comparisons verify visible files only. Even with MLSD,
the server may hide entries.

Haiku's native
same-volume move to an unused local name likewise checks the name before a
separate rename. A competing process creating that name in between is not
protected by the check.

**Cancel job** requests cancellation of the running job only. In Details you
can cancel a selected waiting job, or choose **Cancel all** to discard waiting
jobs and request cancellation of the running one. A cancellation request does
not mean an in-flight write has stopped, and it does not undo completed work.
See the [virtual USB result](VERIFICATION.md#0361-3-package-results) and the
[physical USB incident record](VERIFICATION.md#physical-usb-disconnect-during-copy).

Cancelling an upload does not start another
download to verify or remove temporary files. Keep the local source and inspect the destination and any reported recovery
paths before deleting staged files or retrying.

If Listi stops unexpectedly during a local copy or move, compare the source
and destination before retrying. A hidden `.listi-copy-*` sibling in the
destination folder can be an unfinished file, not a backup. Other entries
may already be at their final names. Do not delete a source, or restore or
delete a staging file, based on its name alone. Verify the file contents and
any BFS attributes you need. Local copies report a zero-length typed
attribute as an error rather than silently omitting it.

Trash and permanent deletion are separate actions. Trash restore does not
overwrite an existing file and requires the original parent folder to exist.
Reinstalling an older application package does not undo file operations.

## Navigation, selection and native tools

**Select > By pattern** previews the number of visible
names matching a case-sensitive shell pattern, for example `*.pdf`. A question
mark matches one character: `?.pdf` matches `å.pdf`. The command
includes matching files, folders, links and visible dotfiles, never the
parent row. Choose **Select** to replace the panel selection, or **Cancel**
to keep it. Zero matches leave the selection alone. Changing the panel or
its listing invalidates the preview. This command neither changes the
literal name filter nor searches inside folders.

Panels offer details, icon and thumbnail views, history, saved places and optional
folder trees. Switching workspace retains the panel objects rather than
restarting file work. **Select same file type** replaces the active panel's
selection with visible ordinary files sharing an extension; it is not MIME or
content detection. `.jpg` and `.jpeg` remain distinct.

**Shelf:** Select local entries and press Command+Shift+Y
(**Files > Add to Shelf**), or right-click the selection and choose **Add to Shelf**. **Copy path as text** copies the address rather than file references; multiple paths are separated by newlines. Open **Listi > Show Shelf** to see their names,
original folders and status. You can also drop local entries onto the list.
Select one or more rows and click **Remove from Shelf** to remove just those
references. **Actions > Clear Shelf** removes every reference. Neither action deletes or
moves the original files. Closing and reopening the Shelf keeps its contents;
quitting Listi clears the working Shelf.

![Shelf showing Observation log.txt and Print checklist.md with their original folders and Ready status](screenshots/shelf.png)

*Check Original folder before acting: the log is in Field notes, while the checklist is in Publication. Adding them to the Shelf did not move either file.*

Use **Collections > Save current Shelf...** to keep a named snapshot of the
references. **Collections > Load** restores a snapshot to the working Shelf;
it does not start file jobs. Changes to the working Shelf are not written into
the saved snapshot until you save again and confirm replacement. Deleting a
collection only deletes its saved references.

On BFS, load and **Refresh** check volume and file identity. They can find a
rename in the known parent directory or use the volume's indexed name search
after a same-volume move that kept its name. Automatic lookup is bounded and
does not search other volumes or assume a replacement at the old path is the
original. A move that also changed the name, an unavailable volume, or an
unverifiable reference can require manual attention. Select one unavailable
row and choose **Relink...** to point it at a file or folder you recognize,
then save again to keep that change. On filesystems without a supported
identity proof, reloaded paths require explicit relinking. If **Add to Shelf** finds a
different file at an existing reference’s path, it leaves the whole selection untouched.
Relink the old reference, or remove it before adding the new file.

In the Shelf window’s **Actions** menu, **Copy all...** and **Move all...** act on the whole Shelf, not just
highlighted rows. Choose a destination folder and follow progress in
Operations. Copy leaves the originals and the Shelf references in place.
Relink or remove unavailable references before submitting another job.

**Actions > Create archive...** opens the archive dialog for the whole Shelf. Choose
the destination, archive name and format. Use **Change format...** if the
format options are hidden. Each entry appears at the top level under its
original name. If two entries have the same name, remove one reference
before packing. Creating an archive leaves the originals and Shelf unchanged.

Local drag-and-drop asks Copy here, Move here or Cancel for the receiving
folder shown in the confirmation. In Details, icons and Miller columns, drag
over an outlined local folder to target it directly. Empty space or an entry
without an outline targets the current panel or column folder. Links, archives
and the parent entry are not subfolder targets. Duplicate and symbolic
link creation are local, single-entry actions; links can be relative or absolute.
Archive and network drops remain copy-only.

**Convert here:** Select one or more local images and drag them onto the
receiving local panel or folder. Choose **Convert here**. Listi checks each
image's contents with the installed Haiku translators. The **Format** menu
offers only output formats available for every selected image, excluding
each image's current format. An unsupported file is not silently skipped.

Select a format to preview every source path and proposed output path. Two
images named `cover.png` and `cover.bmp`, for example, would both produce
`cover.jpg`. A duplicate or occupied output name blocks **Convert**. Choose
another format if that resolves the conflict, or cancel and change the
selection or receiving folder. Cancelling the check or preview writes nothing
to the receiving folder.

Confirm **Convert** to submit one job. Listi rechecks the sources and
destination and creates each new file without replacing existing entries.
The originals remain unchanged; output permissions are limited by both the
source permissions and the process creation mask. If a file changes or
conversion stops partway through, already converted files stay in place.
**Operations > Details** lists the results for individual files.

### Rename one file or folder

Select one local file or folder and choose **Files > Rename**. Enter a new
name in the same folder. For a regular local file, turn on **Expand {mtime} in
name** and enter, for example, `{mtime}-notes.txt`. **New name** shows the
exact result, such as `2024-02-29-notes.txt`, using the file's modification
date in local time, not the photo capture date. **Rename** submits that name;
**Cancel** writes nothing. With expansion off, `{mtime}` is literal text. An
unavailable date cannot be expanded, and if the date has changed when you
confirm, refresh and preview again.

For a JPEG, enable **Expand {exifdate} in name** and enter, for example,
`{exifdate}-camera.JPG`. This uses the camera calendar date from EXIF
**DateTimeOriginal**, without a time-zone conversion. With a capture date of
2026-01-02, the preview shows `2026-01-02-camera.JPG`, even if its modification
date is different. Missing, unreadable or invalid capture dates block expansion;
Listi does not substitute another tag, the modification date or today. Expansion is off by default.

If the chosen name is already taken, Listi refuses the
rename without offering to replace the other entry. This uses ordinary Haiku
behaviour: Haiku checks whether the name is free, then performs the rename in
a separate step. If another program creates that exact name between the two
steps, the rename can overwrite its entry. This narrow race is possible even
though you never chose Replace.

### Undo and redo file actions

In the Files panel, choose **Undo** (Command+Z) or **Redo**
(Command+Shift+Z) from the **Files** menu. The label names the action
and the file or number of files. In a text field these shortcuts edit
the text instead. Wait for Operations to finish first. Each window remembers
up to ten jobs until it closes. One move of several files, or one bulk rename,
is one step. A new successful file action after Undo discards the redo branch.

History covers safe bulk renames and eligible local file renames and
same-volume moves. It does not recover deletions, replaced contents,
cross-volume moves or remote operations. Only files Listi can still identify
are eligible. For ordinary renames and moves this means single-link regular
files on the writable boot BFS volume. Listi limits the number of identities
it keeps open. If only part of a completed job can be undone, the receipt
shows how many files are covered and Listi asks before replaying that subset.
Ordinary renames and moves do not read file contents to record a step. A
future-dated or otherwise unverifiable revision is not recorded.
Listi checks the file and its attributes during replay. It does not keep other
volumes busy: an open handle on a secondary BFS volume can block unmount, and
a saved name and inode number alone cannot distinguish a reused inode.
Directory renames and moves are not recorded.

A file that was skipped is not moved by Undo. If a file was edited or its
parent was replaced, or the required name is now occupied, Listi refuses
rather than overwrite the new occupant. Check **Operations > Details** for
the result before doing anything else. On BFS, a protected replay can create
a new node with the verified contents and attributes; open handles still
refer to the old node. If a name changes during capture and Listi cannot
establish what moved, it keeps the recovery copy and reports its location
rather than retrying. History is not restored after a crash.

### Bulk rename

Select two or more entries in one local
folder and choose **Files > Bulk rename...**. Enter a prefix, suffix, case-sensitive replacement or sequence number, then
choose **Update preview** to compare current and proposed names.
Rules preserve extensions. To date several proposals, turn on **Expand {mtime}
in prefix and suffix**, enter `{mtime}-` as the prefix, then update the
preview. Each regular file uses its own local modification date. A row without
the required file date is blocked. For the camera date instead, enable **Expand
{exifdate} in prefix and suffix** and use `{exifdate}-` as the prefix. Each
JPEG uses its own EXIF DateTimeOriginal; a missing or invalid date is reported
on that row, without substituting the modification date. Update the preview
to reread the files and check for occupied names. Original filenames, replacement text and
individual **Set name** overrides stay literal.

For two or more supported local music tracks, turn on **Rename from tags** in
the same dialog. The default template `{track} - {title}` previews a name
such as `2 - Blue Hour.FLAC`, keeping the original extension exactly. Edit the
template and choose **Update preview** to try another combination of `{track}`,
`{title}`, `{artist}` and `{album}`. Each field uses a current, privately
accepted match if available, otherwise its stored Tracker attribute or
embedded tag. No online lookup runs. Missing fields, invalid names and
collisions block Apply; read the status next to the affected track. Ordinary
rename rules and individual overrides are not used while this mode is on.
Only **Apply rename** queues the displayed names. The job rechecks them
before renaming and does not write tags or change the audio data. A privately
accepted match is tied to the original file, not transferred to the new name.

For a swap, select each row, type its complete new
name and click **Set name**. The preview permits a name another selected row
will release, but rejects duplicate outputs and occupied, unrelated names.
**Update preview** and **Close** do not change any files. When all changed
rows are valid, **Apply rename** submits the displayed names to Operations.
It does not use a later selection. The whole batch is a single
[Undo or Redo step](#undo-and-redo-file-actions), including swaps.

Only ordinary, single-link regular files can move in a batch. A directory,
symbolic link or multiply linked file that would change name blocks Apply;
a row left unchanged is not copied. On BFS the replacement file gets a new
node identity, so an already open file descriptor does not follow it to the
new name. Allow enough disk space for the changed files and their attributes;
Listi copies and verifies them before discarding the captured originals.
A batch is not atomic: intermediate names can be visible. On failure or
cancellation, Listi tries to restore captured files to free original names. It
does not overwrite an occupied name or remove a possibly changed output. If
recovery material remains, read **Operations > Details** or, after reopening Listi, **View >
Review interrupted operations** before trying again.

**Files > Properties** pins one local entry and exposes timestamps, numeric
ownership, ordinary octal permissions and supported typed BFS attributes. Saves
are explicit. System namespaces, unsupported binary data and metadata beyond the
editor's limits remain read-only; this is not a MIME editor or bulk attribute tool.
Detected concurrent changes block editing, but checks cannot lock out all other
programs or guarantee power-loss atomicity.

For a regular BFS file, choose **File comment…**, type in the value field and
click **Save comment**. Open **File comment…** again to read or edit it.
**Discard draft** leaves the stored value alone. The comment is a UTF-8 text
attribute named `Media:Comment`, not part of the file contents. In Tracker's
list view, image files can show it under **Attributes > Image file > Comment**.
The available columns depend on the file's MIME type.

In **Listi > Find files**, select **BFS formula**. For example,
`(name=="*.png")&&(Media:Comment=="Harbor light")` finds matching PNG names
with that exact comment. The name condition uses the standard BFS name index;
saving a comment does not create a volume-wide index. A Listi copy to BFS
preserves the comment. FAT cannot store it: confirming the copy transfers the
file contents without the comment or other BFS attributes.

Folder Properties opens with the folder name, location and dates. Contents are not counted until requested. **Advanced details…** opens permissions and attributes without applying changes. Click **Calculate folder size** to count logical bytes in
regular files below it. **Show breakdown** groups unique regular files by modification age at scan start (in whole seconds, using 24-hour days). Each row shows its count, exact logical bytes and an approximate share of counted bytes. Future dates and unknown dates (zero or invalid timestamps) are separate. Partial scans show only counted files. This is not access history. The same view lists immediate files and folders
by their known byte contribution, largest first. A folder's row includes
its descendants; the rows add up to the displayed total. Hard links to the
same file count once: when the file appears under multiple immediate
entries, its bytes go to the first entry by name (case-sensitive). Symbolic links
and special entries are skipped; mounted volumes on other devices are not
scanned. This is not allocated disk space, and does not include attributes or
directory metadata. **Cancel scan** stops after the current filesystem call and
keeps the partial total and the rows reached so far. An omitted volume,
a read error or a detected change also leaves a partial total. Affected rows
show partial coverage; if the selected folder or its path changed during
the scan, the whole breakdown is marked as no longer current. **Show
omissions** lists affected paths and reasons, with a notice if the list is
limited. The scan does not write data
and is not a filesystem snapshot.

![Local Properties lists typed BFS attributes for the photograph, including Media:Width and its photo credit](screenshots/properties.png)

*Inspect the stored attribute value and type before editing or adding a Details column.*

**Listi > Add to Haiku file panel favorites…** adds the active local folder to
the favorites in Haiku Open and Save panels. Choose another name if one is
already taken. This does not modify Listi Places.

**Files > File type and icon…** opens Haiku FileTypes for one selected local
file or folder. Use it for that item's icon, type or preferred application,
rather than changing the default for every file of its type. Select the
original item, not a symbolic link.

**Files > Open with...** offers installed native applications for one local
regular file. **Open once** does not change associations. To change what Haiku uses for other files of the displayed type, select an application and choose **Set type default**. This changes the Haiku association, not just Listi, and does not open the file. A file with its own preferred application keeps that override. If the type is unknown, use **Open once** instead. Remote/archive members
must be copied locally for that dialog; ordinary archive Edit has its own
save-back workflow described below.

![Open with dialog showing ShowImage, WebPositive and WonderBrush for a JPEG](screenshots/open-with.png)

*Open once leaves Haiku’s type default alone; changing the default is a separate button.*

**Copy as** in the file context menu copies human-readable text, one item per
line, without shell quoting. In Details and Flat View the lines follow the visible
sort order, including when you filter the list or select only some rows. Names retain their extensions. Relative paths
start at the displayed folder (the root in Flat View); this option is disabled
in search results. A newline in a filename remains a newline in the text.

### Export a file list

In a Files panel (including a search list), choose **Files → Export file list…**.
Choose selected or all visible items and review the count and first three rows.
Both choices use the filtered order and values captured when the window opened.
Save to a new filename; existing files are not replaced. Import the CSV as UTF-8
with comma separators and double-quote text delimiters. Times are UTC; unknown
values and folder sizes are empty. To prevent formula evaluation, exported text
starting with a tab or line break, or whose first non-whitespace character is
`=`, `+`, `-` or `@`, receives a leading apostrophe. This changes only the CSV.

### Save a copy receipt

In **Operations → Details**, select the finished Copy job and choose **Save copy receipt…**.
Review the output name in the job’s destination folder, then choose **Save receipt**.
Listi checks the current files against SHA-256 digests captured during delivery. It includes
only confirmed regular files with matching content and revision. Skipped, changed, missing
or unverified entries are omitted, with a count and up to 100 examples. If none qualify,
no file is created. An existing receipt is never replaced.

Keep the receipt with the copied tree. Its paths are relative, so after moving the set
you can use **Files → Verify SHA-256 manifest** again. This verifies file contents,
not attributes, folder contents or future disk durability. Receipts are available while
the corresponding job report is retained, for copies to local folders, not uploads.

### SHA-256 manifests

In a Files panel, select the local regular files to include and choose
**Files → Create SHA-256 manifest…**. Save the new manifest in the same
folder or a common parent of the files. Paths in it are relative to the
manifest, so you can move the set together. Existing files are not replaced.

To check the files later, select just the manifest and choose **Files → Verify
SHA-256 manifest**. Each entry is reported as a match, changed, missing or
unreadable. Only a complete check with every entry matching reports success.
Verification does not write to the files or the manifest.

### SFV (CRC-32) manifests

For exchange with SFV tools, select local files, choose **Files → Create SFV
manifest…**, and save to a new filename in their folder or a common parent.
Each record contains a relative filename and its eight-digit CRC-32/IEEE.
Use **Files → Verify SFV manifest** on a received manifest to see which files
match, changed, are missing or could not be read. Verification never writes.
CRC-32 detects accidental damage; it is not a cryptographic digest.

Spaces inside filenames are preserved. Listi accepts semicolon comments,
blank lines, CRLF or LF, and relative subfolders written with either slash
style. Paths cannot traverse links or leave the manifest folder. SFV has
no standard filename escapes: Listi refuses to export literal backslashes,
colons, controls, names starting with a semicolon, or paths with leading or
trailing spaces. Use SHA-256 manifests for these names instead.

### Split and combine files

Select one local regular file and choose **Files → Split file…**. Enter the
maximum number of bytes per part and a **new** set folder. Listi streams the
file into numbered parts and saves `manifest.listi-parts` last. It records
the order, sizes and SHA-256 digests of the parts and the size and digest
of the original. Keep the manifest and parts together; moving the entire set
is fine. An empty source produces a manifest with no parts. A set can contain
up to 10,000 parts.

To reconstruct the bytes, select **manifest.listi-parts**, choose **Files →
Combine file parts…**, then choose a **new** output filename. Existing names
are never replaced. Listi checks every part and the whole file before reporting
success. This restores file contents only, not permissions or BFS attributes.

Cancelling a split may leave a folder of parts without a manifest; start again
in a new folder. Before combining, Listi creates a sibling marker named
`<output>.listi-incomplete` (a shorter hash-based name for very long names).
The marker names the output. Do not use that output while the marker exists.
Listi removes the marker only after the verified output is flushed, or after
a failed or cancelled combine leaves no output. If the app or system stops
abruptly, the marker can remain alongside an incomplete file. Retry under a
new name; neither the old output nor its marker is replaced.

### BFS columns and searchable attributes

In Properties select an attribute and click **Show in Details**. The originating
pane switches to Details and displays that attribute for each ordinary local
file or directory. Choose up to four columns per pane for the session. This
does not change remembered folder views or the other pane. **Clear attribute
columns** in the pane's view selector removes them and restores the regular
view. Missing and empty values have distinct labels. In ascending order,
unavailable values sort before numbers, which sort before text. Numbers sort
by value; numeric-looking strings remain text. Long values are previews, not
editors.

### Albums and M3U8 playlists

Open a local music folder and choose **View → Album view…**. The window
groups local music tracks by album and disc, then orders them by track
number. It also reads immediate disc folders such as `CD1` or `Disc 2`.
It uses accepted recognition choices, stored Haiku fields and local tags;
opening the window never looks up an album online or changes a track. Local cover artwork,
year and playing time are shown when available. An untagged track keeps its
filename, and an incomplete album total is labelled as known time.

The local checks use only the files in this folder and its disc folders:

- Each named album compares its **album artist** tags, not the performers of
  individual songs. Two different known values are shown as inconsistent.
  Untagged values are unknown, not disagreements.
- Each identified disc shows numbers skipped **between its locally numbered
  tracks**. For example, 1 and 4 leave the local gap 2-3. Unnumbered tracks
  are counted separately and might account for a gap. An unknown album or
  disc cannot be checked reliably. Neither a gap nor a continuous sequence
  says whether the release is complete.
- **Local cover** describes artwork for the open folder: a recognized cover
  file at its root or embedded artwork from the tracks. “Not found” means
  the local reader found none; “could not display” means it found a cover
  candidate but no usable image. The check does not fetch, write or set artwork.

Album view, Music columns and **Rename from tags** use these local readers:

| Files | Embedded metadata | Embedded cover |
| --- | --- | --- |
| MP3 | ID3v1/v2 | ID3 picture |
| FLAC | Vorbis comments, STREAMINFO duration | FLAC picture |
| Ogg Vorbis (.ogg, .oga) and Ogg Opus (.opus, .ogg, .oga) | Vorbis comments or OpusTags; codec identified from the stream | METADATA_BLOCK_PICTURE |
| M4A | Common iTunes title, artist, album, album artist, track, disc and date atoms | JPEG/PNG in covr |
| AAC (.aac) | ADTS stream; ID3 fields if present, otherwise names and Haiku fields only | ID3 picture if present |
| WAV | RIFF/WAVE INFO title, artist, product (album), track and date when present | No embedded cover; sidecar only |

The reader does not invent a title or playing time. Untagged files may still
have accepted recognition data or Haiku attributes. Album view skips invalid
new-format containers and uses Haiku’s installed media readers for duration
when the local reader cannot supply it. For M4B chapters, listening bookmarks
and played episodes, see [Audiobooks and Podcasts](SPOKEN.md).

**Compare edition** is a separate online check. First use **Choose edition…**
(or **Recognize music…** in the file browser), look up the local recordings,
select the exact release and click **Use selection**. The album window shows
its MusicBrainz release ID, not the release group. A title alone, an individual
recording choice or an older saved choice without an ID does not identify an
edition. If the folder mixes accepted releases, choose one before comparing.

Click **Compare edition** to request the selected release’s track list.
Missing entries are grouped by disc. Listi needs a complete edition list and
a unique release-track match for every local file; uncertain matches and
service errors do not count as missing tracks. To compare another edition,
use **Choose edition…** again; accepting it clears the previous result.
Local numbering checks remain available offline.

Local artwork is shown first. **Look up cover…** explicitly requests the
selected release’s Cover Art Archive image as well as its track list. A
returned image is a temporary preview; nothing is written to the music,
its attributes or the folder icon. Changing the accepted edition restores
the local view and does not trigger a network request.

Click a track, then Command-click to select other, nonadjacent tracks.
**Export Selected Tracks…** writes a UTF-8 M3U8 playlist with those tracks
in display order, not click order. Its absolute paths still work if you move
the playlist, but not if you move the music. Pick a new filename: cancelling
writes nothing, and even confirming replacement cannot overwrite an existing
file. A changed track or a path that cannot fit on a UTF-8 line is rejected.

### Music and mail columns

Two **View** commands offer columns suited to the current local Details
panel. Neither applies automatically:

- **Music columns (Artist, Title, Album, Track)** is in the main View menu
  and the pane's View selector. Use it in a local Details folder where more
  than half the directly listed regular files are audio. Files with the supported music extensions
  do not need a stored MIME type. Listi first uses the typed Haiku fields
  `Audio:Artist`, `Media:Title`, `Audio:Album` and `Audio:Track`, then fills
  missing fields from supported local tags. Missing values stay
  blank. Browsing and showing these columns never contacts a music service.
- **Mail columns (Sender, Subject, Date)** uses the same majority rule for
  `text/x-email`, `text/x-partial-email` and `message/rfc822` combined.
  Sender and Subject are the stored strings `MAIL:from` and `MAIL:subject`.
  Date is the message timestamp `MAIL:when` (type `TIME`, signed 32- or
  64-bit seconds). It displays in local time and sorts by the original
  timestamp. Listi does not parse message headers or use file modification
  time as a substitute. An RFC822 file without attributes has blank cells.

Both suggestions use the full directory listing, not just the filtered rows.
An empty folder or a tie does not qualify. Folders and links do not count.
Existing custom columns keep their position, width and sort order. Music
fields are additional display columns. The mail preset shares the four
attribute slots with custom columns. Select the preset again to remove it.
Leaving the folder or choosing a new custom attribute removes the preset.
The other pane and saved workspace profiles are unchanged.

To compare local recordings without a network lookup, right-click tracks in different
supported formats, or one folder containing them, and choose **Find possible
recording matches…**. Listi compares the tracks directly inside the folder
(up to 256). It reuses fingerprints from earlier comparisons while the files
are unchanged and Listi is running. For other files this action runs local
Chromaprint (`fpcalc`) through Python 3. It samples up to the first two
minutes and checks duration. The decoder must support the stream: two Vorbis
files named .ogg and .oga are not a cross-format pair, while Vorbis and Opus
can be compared even if both use .ogg. Short, repetitive or unreadable audio may have
no usable fingerprint; those tracks are listed separately. A pair is a
possible recording of the same performance, not proof of byte equality.
The results offer no delete action and do not change the files.

To identify music without usable tags, right-click one or more supported local
music files, or one album folder, and choose **Recognize music…**. An album
lookup uses its directly contained tracks, not subfolders (up to 256 tracks).
Register your own [AcoustID application](https://acoustid.org/new-application)
and enter its key in the dialog. A personal user key is optional; keys stay
in memory until Listi quits. Choose **Look up** to start. Online recognition
requires Python 3 and the **chromaprint** package (provides `fpcalc`); neither
is needed to read tags already present in your files. If a selected stream
cannot be decoded, select the playable tracks and retry.
Listi sends an acoustic fingerprint and duration to AcoustID, not audio files
or filenames; release details come from MusicBrainz. Cancel to discard the
lookup, or inspect the available recordings and editions and apply your
choice. Choosing a release shows the corresponding track titles and numbers
in Details. Accepted matches are kept in Listi's private settings, bound to
the original files; they take precedence for the fields they supply. Neither
recognition nor showing the columns writes music tags or BFS attributes.

To share selected fields with Tracker, reopen **Recognize music…** on one
local BFS track whose match you have already accepted. Choose **Write accepted
fields…**. This needs no new lookup. Compare each stored value with the
accepted value, check only the changes you want (none start checked), then
choose **Write selected fields**. Artist, title and album are written as text
(`Audio:Artist`, `Media:Title`, `Audio:Album`); `Audio:Track` is a signed
32-bit integer. Fields with incompatible types are left alone. Cancel leaves
the file untouched. A read-only volume cannot be written. If the file or choice
changes after preview, reopen it to review the current values. If a write stops
partway through, the dialog reports how many fields were confirmed. The audio
data, embedded tags and filename are never edited by this action.

**Make searchable…** names the volume before creating an index there. This is a
volume-wide action, not a change to the current folder. Listi supports the BFS
index types string, signed 32/64-bit integer, float and double. It checks an
existing index instead of replacing it, and checks whether a native query
returns the selected entry. Creating an index does not rewrite or backfill old
attributes. Use Find files' volume query mode to search an indexed attribute.

## Label a local media folder

Open the folder in the active Files pane and choose **Files → Media type of
current folder…**. Listi checks the files when you ask, not while you browse.
If Haiku recognizes every file as audio, choose **Music**, **Podcast** or
**Audiobook** yourself. If every file contains video, choose **Video**.
The choice is about the folder, not the genre of its tracks. An audio-only
MP4 counts as audio if the installed reader recognizes its tracks.

For a folder of EPUB books, choose **Ebook** instead of **Audiobook**.
Listi checks the EPUB ZIP, package and reading order, not the filename or
title. Recognition needs the local libarchive and Expat readers. Encrypted
books, archives over 256 MiB and unsupported packages are not offered. A folder mixing
an EPUB with a spoken recording cannot take either book label. Nothing is
marked automatically. To read a book, reopen the folder type command,
select a title and choose **Open in Inspector**. **Audiobook** opens the
listening library instead. Neither choice changes normal file double-clicks.

**Video** is a general label, including for personal recordings. Choose
**Movies** or **Series** only if you want that meaning. These two choices
also allow companions matched to a video's name, such as `Title.en.srt`
or `Title.nfo`. A subtitle, cover or filename on its own is not evidence
that the folder's files are videos.

All direct entries count, including hidden ones. An empty folder, a mix of
audio and video, an unrecognized or unrelated file, a symbolic link or a
subfolder prevents a new label. Listi does not follow links or descend.
Only writable folders on local BFS can be marked.

The choice is saved as the folder's `Listi:MediaFolderKind` attribute.
Reopen the same command to see the saved label, open a corresponding audio
view, or choose **Remove label**. Listi leaves an unrecognized attribute
value alone. No label changes what happens when you double-click a file.

If the browser includes the media organizer, the saved **Movies** or
**Series** label offers a button to open it for this folder. **Video** does
not enable that button. No organizer opens just because you enter the folder.

The active Files pane can show a yellow suggestion based on local names:
for example, several numbered episodes of the same show, a video with a
matching subtitle, or several music files. A lone MP4 is not a reason to
suggest a movie. Browsing does not decode videos for this check, write a
label or open an organizer. **Edit folder tags…** opens the content check;
you still choose the label. **Dismiss** hides the suggestion for that
folder without changing it. To switch off the strip everywhere, clear
**Settings → Workflow → Show media folder suggestions**.

## Filtering and search

A panel's name filter is a local view filter, not recursive search or shell
wildcard expansion. Hidden rows are deselected; Select All and file operations
act on visible selections. New navigation clears the filter; refreshing the same
folder preserves it.

Click a Flat View column heading (Name, Subfolder, File type, Date modified, or Size)
to sort; click it again to reverse the order. File type groups filename extensions,
with — for files without an extension. Equal values are ordered by full path.

Choose **Flat View** in the panel’s view selector to show a recursive snapshot in the
active file panel. The other panel stays as it was. The **Subfolder** column distinguishes
identical filenames; `.` means the starting folder itself. Filter by a literal
name or relative-folder fragment without rescanning. Filtered-out files are
deselected. Choose **Refresh** to rescan the same folder with the filter intact.

![Flat View showing six files from Publication and Field notes in one list](screenshots/flat-view.png)

*Read Subfolder to identify the original location: Cover.svg belongs to Publication, while Crater sketches.svg belongs to Field notes.*

Select files and click **Add to Shelf** to collect references to those exact
originals. If an original is unavailable or has been replaced since the scan,
the selection is not added. Double-click or press Enter to open a result. You can also
select multiple rows and use the file clipboard or copy them to the opposite panel.
Select a row to show its original in the Inspector.
Choose the previous view in the panel’s view selector to return to its file list and selection. To scan another folder, navigate there and choose **Flat
View** again.

The scan runs in the background and lists regular files on the same persistent
local volume. It does not follow symbolic links or enter Trash. **Stop scan**
keeps the rows received so far. A stopped scan, unreadable branch or scan limit
(5,000 results or 250,000 entries examined) is reported as incomplete.

Select a local regular file and choose its format explicitly: **Listi → Import selected line-separated path list…** for one LF-terminated path per line, or **Import selected NUL path list…** for NUL-terminated paths. Use NUL when a name contains a newline. Line mode preserves spaces, quotes, shell characters and carriage returns literally; it does not strip CR or interpret escapes. Pick the working folder explicitly: relative paths use that folder; absolute paths keep their location. The panel lists available entries in input order and names missing or unavailable entries separately. Newlines in names display as `\n`; names are never interpreted as commands. **Copy references** follows visible row order; **Show original** rechecks file identity. A missing final delimiter, an empty record, a NUL inside a line or a read limit makes the import incomplete. Only complete preceding records are shown. Even a complete list says nothing about the producing command's exit status. **Close list** returns to the files.

In **Smiðja**, **Listi > Find files** (Command+Shift+F) opens **Search** in the active panel. Enter a name fragment and press Enter. Click **Files** to return to the same file list, then **Search** to resume without restarting. **Quick view** opens **Preview** in the opposite panel. Close a tool with **×**; closing the last tool removes the tab row. Outside Smiðja, Find files still opens its own window.

Select one local regular file and choose **Listi → Find similar files…** to
open **Find files → Query builder**. The draft uses its stored MIME type,
exact size in bytes and local modification day. Edit these fields before
choosing **Preview matches**. Clear either date to open that end of the range;
keep at least a size or exact type. Missing or unsupported values are noted
and omitted, never inferred from the filename. The search includes the
selected file’s folder and its subfolders on that query-capable volume; the
file itself can match. **Discard suggestion** returns to Results without searching.

In **Find files → Query builder**, enter a phrase such as `images from last year over 5 MB`
and click **Interpret phrase**. The supported English pattern is
`images|audio|videos from last year over N MB`, with a non-negative whole number
for N. This local builder is not a general language interpreter. It never runs
a search for an unrecognised phrase.

Review or edit the MIME family (`image/*`, `audio/*` or `video/*`), the strict
size threshold (one MB is 1,000,000 bytes), and both inclusive modification
dates. “Last year” means the previous local calendar year, not the last 365 days.
**Preview matches** runs the normal read-only BFS search in the chosen folder.
Type comes from indexed MIME metadata, not the filename extension. The resulting
BFS formula and file filters can also be edited in the normal search controls.

In the Find files window or Smiðja Search panel, open **Saved searches** and turn on **Remember recent searches** to keep the last 12 distinct searches in one shared list. Choose a recent search to restore its folder and criteria, then press **Search** to run it. Recording is off by default. Turning it off keeps existing entries; **Clear search history** removes them without affecting named searches.

**Listi > Find files** combines a name fragment or BFS formula with extension,
size and date criteria. Saved searches store criteria, not copies of results.
In Search, select the result rows you want and click **Preview attributes…**.
Enter an attribute name, choose a supported Properties type and proposed value,
then click **Preview**. Each row compares its original path and current typed
value with the proposal. A missing attribute is distinct from an empty string
(`""`); incompatible types are not converted. Moved, replaced or unreadable
results cannot supply a current value. This is a snapshot, not a write or
permission check. **Cancel** or close before applying to leave all files untouched.

Click **Apply to eligible results** to save the previewed value on the
eligible originals. Editing the name, type or value requires a new preview.
Each write rechecks file identity and the exact old attribute (including
absence) and uses the same recovery record and readback as Properties.
Rows show individual outcomes. A failure does not undo successful rows and
is not counted as a verified save. Inspect any reported recovery record
before retrying an uncertain write; preview again before applying again.

Advanced BFS queries can subscribe to live changes. Search results refer to
original files: deleting a result's file deletes the original. Right-click a result and choose **Show original in panel** to reveal that specific entry.

![Search results include the original folder of each observation file](screenshots/recursive-search.png)

*Use the folder shown with each hit to tell similarly named files apart before opening the original.*

Search is currently limited to one persistent local volume, 5,000 displayed
hits and 250,000 entries examined in the search scope. A BFS query also has a
separate limit on volume-wide work: if that limit is reached, the folder may
have matches the query did not reach.
Content, archive-internal, remote and multi-volume search are not supported.
Date filters apply to current files, not historical snapshots.

### Use a local search as a file list

In **Listi > Find files…**, choose the search folder and criteria, or load a
saved search, then choose **Open as file list**. The query replaces the file
list in the originating pane; **Back** returns to the previous location.
Each row refers to its original file and shows its original folder in Details.
Use normal multiple selection, Copy, preview or Add to Shelf. For a live BFS
predicate, additions and removals update the list without transferring a
selection to a replacement file. If an update is incomplete, the last complete
list and its selection stay visible, marked stale. The panel cannot use those
rows for file operations until a complete refresh. Reload retries the same criteria.

A search is not a physical folder. To paste or drop files, navigate to an
actual destination folder. Opening a saved search reruns the criteria; no
files are copied into the saved search.

## Folder comparison

**View > Compare folders...** (also under **Listi**) compares relative names and types recursively.
The left and right paths, result labels and details refer to the physical panels,
not to which panel is active when you open the comparison.
Size mode does not verify equal content; SHA-256 mode reads content on both
sides. Comparison is read-only: it does not repair or synchronise anything.
Permissions, ownership and BFS attributes are not compared.

For two local folders, the **Copy plan** column shows regular files missing
at the destination as copy candidates, marks missing folders separately and
keeps destination-only entries. The default source is the left folder. To use
the right folder as source, select **Copy from right to left** and run the
comparison. Changing direction discards the old plan, not the panel locations. A different type, size or checked
content is a conflict, not a replacement suggestion. If a file or link blocks
a destination folder, its missing descendants are conflicts too. Source-only
links and special files are not copy candidates. Use **Show matching entries**
to inspect equal-size pairs; in size mode their contents are unchecked.

After a complete local comparison, the destination panel shows subdued **Missing
here:** rows below the real entries. Close the comparison and browse an existing
subfolder to see its own missing children. A trailing slash marks a missing folder.
These labels refer to the source as it was compared: they cannot be selected,
opened, dragged or used in file actions. The panel rechecks absence on navigation
and refresh, so an arriving file appears as a real entry instead. Opening another
comparison clears the previous labels. The panel shows up to 128 missing entries
per folder; use the comparison window for the full plan.

An incomplete comparison does not confirm any copy candidates. Nested roots,
other server folders and non-ZIP archive sources still compare without offering copies.
For an FTP source and a local destination, choose the direction from the FTP panel.
The **Copy plan** column identifies files and folders missing
locally, blocked paths and conflicts. A local name not listed on FTP is kept;
the server may hide entries, so omission does not establish absence. Listi
marks a name as local-only when the FTP server confirms the exact name is missing. A failed
listing does not mean an empty folder. Use **Show matching entries** to see
size-only or SHA-256 matches. Quick mode never enables FTP downloads. Choose
**Compare with SHA-256** to read and fingerprint missing regular files reported
by MLSD with a known size. After both visible listings have been rechecked,
select the desired candidates, review the paths and confirm. Each download is
staged and checked against its planned bytes before exclusive local publication.
Changed or incomplete downloads and occupied names are not accepted as copies.
The server is never modified.

After two successful, consistent MLSD listings, the local panel can show
**Missing here (FTP snapshot):** labels for ordinary files and folders the
server actually advertised. The local comparison date and time appear above
the labels. This also works in size-only mode and inside matching local
subfolders. A displayed name is not a file: it cannot be selected, opened,
dragged or copied. A real local entry takes its place if it arrives.
Local browsing does not contact FTP, so the timestamp is not a live status
indicator. A changed or failed listing observed later, loss of the connection,
or leaving the FTP source clears the old snapshot. Compare again from the
current source to get fresh labels. Failed, incomplete or LIST-only scans
do not produce labels.

With a GitHub repository folder in one panel and a local folder in the other,
open **View > Compare folders...**. GitHub is the source whichever side it
is on. **Compare names and sizes** shows missing local files and folders,
local-only entries to keep and conflicts; use **Show matching entries** to
see equal-size files marked unchecked. **Compare with SHA-256** reads the
listed Git blobs and local file contents to verify equal-size pairs, and hashes
ordinary GitHub files missing locally to prepare downloads. Links
and submodules are not followed. The scan walks the selected default-branch
tree and rechecks its revision and the local inventory before confirming the
results. A failed or truncated listing is not an empty folder.

After either comparison, the local panel marks ordinary files and folders
that are absent there as **Missing here (GitHub snapshot):**. Open an
existing local subfolder to see its own missing children. These labels cannot
be selected, opened, dragged or copied. They describe the last checked Git
tree, not a live listing: browsing the local destination makes no GitHub
requests. Compare again for fresh results. If a later GitHub request reveals
a changed tree or an incomplete listing, the old labels disappear. Logging
out or changing accounts discards the previous session's labels. If GitHub
denies previously available signed-in access, Listi also clears cached
GitHub panel and tab details.

Quick mode, comparison and selection never write. After a complete SHA-256
comparison, select missing files and choose **Copy selected** in the indicated
direction. Review the source, local destination, files and any required folders.
**Cancel** at this point writes nothing. **Confirm copy** downloads only the
selected files. Listi checks the downloaded bytes against the plan, rechecks
access and the selected default-branch tree, and claims each local name
exclusively. A changed tree, failed transfer, occupied name or replaced
parent is not an approval to copy. Inspect each row for its outcome, including
folders already created. Public repos need no login; private ones use the
current GitHub access. Logging out closes GitHub comparisons and prevents
further publication. An interrupted write cleans up its own incomplete output
when the local target still identifies that file. The repository is never modified.

To see what is missing locally from an uncompressed **.tar**, open the TAR in
one panel and the local folder in the other. Choose **Compare folders** and
set the direction **from the TAR to the local folder**, whichever panel contains the TAR. After a complete
comparison, **Missing here:** labels show absent files and folders. Enter an
existing local subfolder to see its missing children. The labels disappear
when the names appear locally or the archive is replaced. This preview offers
no copy or delete action. Compressed TARs do not supply these labels.

An open local .zip archive (including an internal folder) can be the source
for a local destination. Choose the direction from the ZIP panel and compare.
The local panel shows the same subdued **Missing here:** labels for confirmed
missing files and folders, including the immediate children of matching subfolders.
The labels remain read-only after closing the comparison. If the ZIP changes or
becomes unavailable, its labels disappear; compare again for the new archive.
To make an actual copy, select missing regular files in the comparison and
review **Confirm copy**. The archive is
read-only; a changed archive invalidates the remaining selections. The
preview compares listed relative names: it does not check whether the target
can accept a particular name or file. Scanning and selection write nothing. Select the desired candidates and choose
**Copy selected left to right** or **Copy selected right to left**. Only regular files whose source revision and
containing folders still match the comparison can be copied, and only to an
unused name. For a right-to-left copy, or when a left-to-right selection needs
new folders, review both roots, the necessary subfolders and selected files, then choose **Confirm copy** or **Cancel**. Copying
creates only the folders needed for the selected files; it does not copy
unselected siblings or empty folders. A folder that appears independently
after comparison is not accepted in place of a planned new folder.

Listi holds the source and observed containing folders open to detect replaced
entries. If the live identity limit is reached, finish the current batch and
compare again. Each selected row reports its outcome, including any folders
created before a failure or cancellation. Cancel stops the remaining work
without rolling back completed copies or created folders. No existing entries
are deleted or replaced.

![Folder comparison shows two different SHA-256 digests for Observations.md](screenshots/folder-compare.png)

*Select a difference to inspect both digests. Equal file sizes alone would miss this change.*

Keep both folders idle for meaningful results. Comparison is not a snapshot;
remote checks depend on the server's metadata, and hashing can download entire
files. Limits are 100,000 entries per side, 256 levels and 5,000 displayed rows;
truncation and incomplete scans are reported.

## Review duplicate files

Open **View > Find duplicate files…**. The active local folder is initially listed.
Use **Add folders…** or **Remove from scan** to choose what to search. Removing
a folder from the list does not remove it from disk. Subfolders are included;
the scan does not follow links inside them or cross into other mounted volumes.
Overlapping folders count each path once.

Choose a match mode, then **Scan**:

- **Same contents (SHA-256)** is the default. Listi reads regular files with
  a shared size and groups matching SHA-256 digests, regardless of filename.
- **Same file name (exact)** compares only the filename, including its extension.
  Names must match byte for byte, including case: `Report.txt` is different
  from `report.txt`. Files can have different sizes and bytes. This mode checks
  that candidates are readable but does not read or compare their contents.
- **Same file size (bytes)** groups readable regular files by their exact
  length in bytes, including zero-byte files. Names can differ. No contents
  are read or compared; equal size is not proof of equal contents.

The read-only report shows full paths, sizes and modification times. Switching
modes clears the report; choose **Scan** again to run the new comparison.
Separate hard links can name the same underlying data.
A skipped or changed file is not a verified match. Results describe the scan,
not subsequent edits. Choose smaller folders if the 50,000-entry limit is reached;
the report shows at most 2,000 matching paths.

## Archives

Available formats depend on optional system libraries and engines. Listi can
browse many formats, but reading, creation and editing are different
capabilities. A successful listing does not establish member-data integrity.

- To open an ordinary member in its system application, copy it to a local
  folder first and open the copy. The browser identifies the member and its
  archive without extracting or editing either one. Opening an archived Haiku
  package in HaikuDepot is a separate action.
- Supported local single-volume writers include ZIP, 7z, TAR, TAR with gzip,
  xz, bzip2, LZMA, lzip or Unix compress (.tar.Z), CPIO and XAR. Zstandard/LZ4 wrappers are gated by the
  installed engine rather than universally promised. Reading support is broader
  than writing support.
- Local edits are saved as a **new sibling archive**. Add or remove entries,
  rename a member or create a folder, then enter an unused archive name and
  choose **Save archive as**. The original archive is not updated. Open the new
  archive for further changes. Move operations that require removing files
  from a source after updating an archive are unavailable; use Copy instead.
- Unix ar archives support flat regular files; Debian packages and static libraries
  are not rebuilt as generic ar. Portable ARJ creation requires p7zip, with the
  optional HaikuPorts arj package for compression. LHA/LZH writing requires the
  optional lha tool and libarchive. Single-volume Microsoft Cabinets support
  Store and MSZIP. Empty folders cannot be represented. Listi can create ISO
  9660 data discs; rebuilding requires a matching Listi image digest.
- Without p7zip, the fallback 7z reader can report older dates as the Unix epoch.
  Listi treats a timestamp reported in second zero as unknown rather than setting
  a potentially incorrect date on the extracted file. Install p7zip for exact dates.
- Supported encrypted ZIP, 7z and RAR inputs use a masked password flow.
  Passwords are kept in process memory rather than saved in settings.
- Selected local multipart 7z and RAR naming families are supported for reading.
  All parts must remain together and unchanged. This does not imply split ZIP,
  split creation or repair support.
- Rebuilding needs scratch space for extracted contents and the new archive.
  Format-specific limitations still apply. For example, recognized extended
  ACLs, sparse records and unrepresentable file flags prevent a TAR rebuild.
- With the p7zip RAR5 reader installed, Listi writes single-volume RAR5 using
  Store (no compression). Ordinary existing RAR5 files, including supported
  compressed members, can be edited if their metadata can be retained.
  Rebuilding may increase the file size. RAR4, encrypted or multipart RAR,
  recovery records and unsupported metadata are not writable.
- Remote, split and nested archives cannot be edited in place.

If a write to the new archive fails after its name is claimed, the new file may
be incomplete. Consult Job Details before opening or retrying it. The original
archive stays at its original path.

### Editing an archive member

Choose **Edit** on a supported regular member to open a private working copy.
Save in the external editor, then enter an unused sibling filename in Listi
and click **Save archive as**. Saving in the external editor never triggers
a write into the original archive. If the original changes, Listi refuses
to rebase the working copy silently.

Working copies and recovery records remain under
`~/config/settings/Listi_archive_edits/edit-*/`. **Decrypted contents are not
encrypted at rest.** Keeping a copy, closing or cancelling does not remove it.
Use **Files > Archives > Resume archive edits** to resume a retained session.
After closing edit windows and preserving needed work, remove obsolete copies
manually. This is not write-back from arbitrary Open or Open With applications.

## Browse a public GitHub repository

Enter the repository URL, for example `https://github.com/github/gitignore`,
in a panel’s path field and press Enter. Open folders as usual; Listi reads
the default branch through GitHub’s public API. No clone, token or sign-in is
needed. To download a file, open its local destination folder in the other
panel, select one ordinary file in the GitHub panel, and choose **Files >
Copy to other panel**. An occupied destination name is not replaced.

This is a read-only view of the Git tree, not a checkout. It does not follow
symlinks or submodules, switch branches, or download entire folders. A Git LFS
pointer is a repository file, not the large object it refers to. Failed or
incomplete listings are reported as errors. If GitHub limits anonymous
requests, wait before reloading the folder.

### Optional access to private GitHub repositories

Public browsing does not need an account. For a private repository, open
**Listi > Sign in to GitHub…**. Choose one of these read-only workflows:

- **GitHub App:** enter the public client ID for the Listi GitHub App (or
  use the ID prefilled from `LISTI_GITHUB_CLIENT_ID`) and click **Sign in
  with browser**. Listi opens **https://github.com/login/device** in your
  ordinary browser. Enter the short code displayed in Listi there, check the
  app name and approve. **Cancel sign-in** abandons a pending request. If a
  code expires or you deny access, start again to get a fresh code. This
  uses a GitHub App user token, not an installation token: only repositories
  available to both your account and the app installation are accessible.
- **Fine-grained personal access token:** on GitHub, go to **Settings >
  Developer settings > Personal access tokens > Fine-grained tokens**.
  Choose the appropriate resource owner, **Only select repositories**, an
  expiry, and **Contents: Read-only** with the required **Metadata:
  Read-only**. Leave other permissions ungranted. Enter the token only in
  Listi’s masked **Fine-grained read token** field and click **Use token**.
  This is a separate fallback: access is governed by that token and any
  organization approval, not by a Listi app installation. Listi issues
  read requests; it cannot reduce the privileges of a token issued elsewhere.

After Listi displays **Signed in as** and your account name, enter the
repository URL in the panel and use the same folder navigation and single-file
copy as above. Existing destination files are not overwritten. Listi keeps
the credential in RAM for this process; it does not save it in settings.
**Log out** clears local authorization, GitHub panel listings and GitHub
navigation history (including suspended tabs). It does not remove copies you
deliberately saved to disk, sign out your browser, or revoke a grant at
GitHub. Use GitHub’s settings if you want to revoke it there as well.

**App owner setup:** This source tree has no registered Listi client ID.
The owner must create a **GitHub App** under the owner’s **Settings >
Developer settings > GitHub Apps > New GitHub App**. Give it a Listi name
and its real homepage. Enable **Device Flow**, disable unneeded webhooks,
grant repository **Contents: Read-only** and required **Metadata: Read-only**
only, and leave account/organization permissions unset. Choose the intended
installation audience. Install the app in the account or organization
holding the private repository, choosing **Only select repositories**.
Provide the app’s **Client ID** (not its numeric App ID, client secret or
private key) to Listi users. Paste the ID in the sign-in window or set the
public `LISTI_GITHUB_CLIENT_ID` environment variable before launching Listi.
No client secret, private key, broad OAuth `repo` scope, or token in a
command line is needed.

## Network locations

SMB, SFTP, FTP and FTPS use the panel and job interface. Capabilities and recovery
behaviour vary by protocol and server. Comparison or previews can cause network
reads, including downloading complete files. Keep credentials out of shared URLs,
screenshots and bug reports. A failed first login can be retried from **Connect**
without restarting. After a successful directory listing, that server account
stays bound for the session so existing panels and queued jobs keep their account.
FTP browsing warns when entries have unknown types and omits them rather than
opening them as regular files.

A network copy transfers file contents, not Haiku BFS attributes. Downloads
apply available portable permissions and modification time. Uploads verify the
staged file contents before publication; an upload is not a promise to retain
source permissions, timestamps or other metadata on the server. Remote
progress can show the current file and bytes without a total. Job Details
distinguishes bytes acknowledged by the transport, verification of the staged
file, and publication under the final name. If publication is unknown, inspect
the final name and any reported recovery paths before retrying.

For a panel Copy, Rename, Move or Delete of a network entry, Listi rechecks the type and
the size, timestamp and provider identity that the selected row actually
supplied. With no stable server ID, a replacement with matching metadata
may be indistinguishable. This check does not lock out changes between the
last lookup and the server operation. Panel transfers retain the destination
identity from the displayed listing through queuing. Recursive Delete rechecks
the enclosing directories after listing and before removal. The server removes
by path, not by identity: a receipt confirms the request, not that a concurrent
replacement was impossible. FTP and implicit FTPS allow uploads of local regular
files to server-assigned names, not remote rename, replacement or deletion.

An SFTP transfer reuses its authenticated connection for the job, not the
metadata returned by earlier requests. It checks the named entry without
following its final symlink. It still enumerates a selected directory to
verify its contents; a special file outside that directory is not part of
the copy. Copy and Move reject a network destination inside any selected
source folder on the same server, before transferring the first entry.

When the SFTP server is on this computer, its folders may also be visible
in the local pane under different paths. Before copying in either direction,
Listi checks the whole selection for overlap. If it cannot distinguish the
destination from a selected source, it stops before asking about conflicts.
This can happen even with separate empty folders, or when updating a backup
that contains an unchanged subfolder alongside an edited file. Differences
outside that subfolder do not identify it. Listi limits how much data it
reads to distinguish folders: a difference outside the inspected bytes
may not be detected. If both folders are available locally, open both
in local panes and copy there instead. If a file changes during the
comparison, wait until the save finishes and retry.

Downloads cannot replace an existing local file. Uploads cannot replace an existing remote file:
none of the supported providers can atomically replace only the specific file
you selected. Upload under a different name instead.

For SFTP, open **Connect** and enter the address and username. Under **Advanced**,
**SSH private key** defaults to the first readable `id_ed25519`, `id_ecdsa` or
`id_rsa` in Haiku’s `~/config/settings/ssh/` directory, then `~/.ssh/`. For a custom login key, enter
its path (not its `.pub` file). For an encrypted key, Connect opens a masked passphrase prompt. You may also
fill **SSH key passphrase** under Advanced. Do not put it in **Password**. The passphrase is used locally to
unlock the key; it is not sent as the server password or saved to disk.
**SSH known hosts** identifies the server: keep the default if it already contains
a trusted key for the address you entered, or select a known_hosts file obtained
from the server administrator. An unknown or changed host key stops the connection
before your login key is checked. Verify the server fingerprint before trusting
a new key. For a nonstandard port the trusted entry must match that exact
`[host]:port` (a hashed entry also works). A key trusted for port 22 does not
authorize a different port. If Listi tries a local SSH agent, you can cancel
while it waits for the agent. If the agent times out after 20 seconds, Listi
can still try a password you supplied if the server accepts that method.
Choosing Cancel stops the attempt without trying the password.

## File board

In Details, **Board status** shows the same status for local BFS files.
A normal click still selects. To change one writable file, right-click its row
and choose **Set board status → Draft, In review, or Done**. A missing status
means Draft; unrecognized attributes are not overwritten by this menu.

Open a local BFS folder and choose **View → File board…**. The board shows
the files directly in that folder; it does not follow links or open subfolders.
Files without a status start in **Draft**. Drag a card to **In review** or
**Done**, or drag it back to an earlier column. A file with an unreadable or
unrecognized status is left out and counted in the notice. **Refresh** rereads
the folder if another program changes it.

The board stores the column on the file itself in the string attribute
`Listi:Status`. It does not move, rename or rewrite the file. Close the board
and open it again to see the saved status. If a status cannot be saved, the
board reports the problem rather than showing a successful move.

## Manual folder history

Open a local BFS folder, then choose **Files → Folder history…**. The window
keeps that source even if you navigate elsewhere. A configured folder opens
its saved versions directly. For a manual history, click **Choose history
folder…** and select an existing dedicated BFS folder outside the source.
Connecting does not write. **Save version** records the current tree.

If the source has moved or no longer exists, choose **Files → Open saved folder history…**
and select the history store itself. This read-only view shows the recorded source
path and can restore to a new location; it cannot save versions or enable automatic history.

Slide left to go back in time, right for newer versions, or use the arrows
for one step at a time. Scrolling over the timeline also steps between versions. The date identifies the saved folder, not the live
folder. Added and removed paths and changes to file bytes, link targets or
saved metadata (attributes, mode and modification time) are relative to the preceding version. The listing is read-only and is
limited to 2,048 entries per version. Changes are not annotated when truncated.
**Refresh** reloads saved versions. Versions created since 0.38.0-42 follow save order even if the clock moves backward. Each still shows
its recorded date. Existing versions keep their previous order.

![Folder history at version three with Contact sheet.txt marked Added](screenshots/history-timeline.png)

*Choose the version first. Restore file copies the selected file; Restore folder copies the whole saved version.*

Select a regular file and click **Restore file…**, or **Restore folder…** for
the entire version. Choose the containing folder and name the new copy.
Restore never merges, overwrites or writes into the original tree or store.
Browsing history alone does not restore anything.

Use a quiet source and a trusted store. This is not an atomic live filesystem
snapshot or an in-place rollback. For optional scheduled points, see below.
Identical file bytes share an object independently of the name and BFS attributes. The store
is not encrypted, and the old standalone F12 SQLite prototype is not compatible
with this store. This version preserves typed BFS attributes, symlink text,
file, folder and symlink modification times, and ordinary file/folder permission bits;
not ownership, hard-link relationships or volume indexes.

Canceling a save before publication leaves existing points readable. An
interrupted save can leave complete, unreferenced blobs (or private temporary
files after a process crash); there is no removal or retention action.
An interrupted restore can leave an incomplete **new** file or folder; Listi reports
its path and never removes or overwrites an existing destination. Inspect an
interrupted folder's BFS attributes (for example, with
`catattr Listi:RestoreIncomplete /path/to/copy`). Listi writes this marker
before restoring any contents and clears it only after the copy has been
flushed and the restored names still match their recorded objects. On local
BFS, Listi also compares each regular file's final size, mode, modification
time and status-change time with the revision recorded after writing it.
When those timestamps are coarse or coincide, it rereads that file and
checks its saved SHA-256 digest. A moved subtree, an observed revision
change, or a file that cannot be verified leaves the copy marked incomplete.
These checks are not an atomic snapshot and cannot prevent a later edit. If the point already has that attribute, Listi uses the first unused
numeric suffix instead. After a failure, restore to another new path; do not
use a marked copy. If there is no room to write the marker or the process
stops before it is written, only the empty destination may remain.
Use a destination parent that other processes do not edit. When a
connected history folder is gone or replaced, close the history window and
reopen it to explicitly connect again.

In **Files → Folder history…**, select a version and a regular file, then
choose **Compare with current**. The read-only columns show saved and current content at
the same relative path. No restore is needed. Each side can show complete
UTF-8 text up to 256 KiB or a PNG or JPEG identified by its contents,
up to 8 MiB encoded and 4,194,304 pixels. A missing, damaged, unsupported
or oversized side shows its own error without hiding the other side.

## Automatic folder history (optional)

1. In Listi, choose **Files → Automatic history settings…**. It starts off
   and nothing is monitored until you enable it. **How it works** opens the built-in walkthrough.
2. Set up to three source/history pairs. Use **Choose…** or enter absolute
   paths. Each source and each existing, dedicated history folder must be
   on local BFS and separate from all other selected folders. Use an empty
   history folder or one already connected to that source in Listi.
3. Click **Enable automatic history**. A small clock appears in Deskbar’s
   status tray. Click it for settings and the latest check result. The
   helper runs at low priority even when Listi is closed, starts after
   roughly one minute, and checks about hourly while Haiku is running.
   **Run now** requests a check immediately. Click **Versions…** beside a
   configured source to open its saved versions directly, even if Listi was closed.
4. Open the configured source folder and click **History…** beside the pane
   status. The indicator shows the saved version count, no versions yet, or
   an unavailable store. After a save, choose **Listi → Refresh** in the source
   folder to reread the count without leaving the folder. No reconnection is needed after restarting Listi or Haiku. Or
   right-click the folder background and choose **Folder history → Preview in
   other panel** in a two-panel workspace. The opposite folder is kept intact;
   close the preview with **×** to return to it. **Open in window** also
   provides restore actions. Pick a containing folder, check the suggested
   unused path, then choose **Restore copy**. If the store identity changes, review the
   automatic settings instead of silently opening the replacement.
5. Click **Disable** to stop the helper and remove its Deskbar icon. The
   selected paths and saved points are kept, and manual history is unchanged.
   Disable before editing or reconfirming the selection.

Unchanged trees do not create points. The helper processes folders one at a
time. It refuses to follow a replaced directory, cross mounted volumes, or
automatically write past 24 total points or about 512 MiB per history folder.
Each check also has bounds on entries (2,048), reads (256 MiB, including
copying), metadata (4 MiB) and active work (90 seconds per folder; a blocked
filesystem call can take longer); it leaves a target-volume reserve of about
512 MiB. Manual points and unused blobs count towards the automatic limits.
If a limit is reached, review the result in Deskbar. To continue with new
points without touching old ones, disable and choose a new empty history
folder. There is no automatic deletion, rotation or catching up for time the
computer was off. Folder history is not an independent backup.

## Settings and older versions

The 0.31.1 naming update retains existing workspace values and settings aliases.
Saved search criteria written since 0.30 use a newer store format: 0.29 and older
cannot read it. Those versions preserve the file and disable saved-search changes;
upgrading restores access. Do not replace the store with a stale backup merely
to make an older version read it.

### Photo calendar

In a local picture folder, choose **View → Photo calendar…**. Group by Day,
Month or Year, then choose a date and a filename to see its image. The calendar
reads this folder only. It uses the JPEG EXIF capture date, not the file's
modification time; images without a valid capture date appear under **Unknown**.

### Folder player

**Play from this folder…** (View) opens a small player below the active local
file pane. Double-click still opens audio or video in its default Haiku application.
The player starts with the selected media file, or the first visible one,
and continues in the displayed order without entering subfolders. Only this
explicit command checks the visible files for media tracks. A renamed file
or a file without an extension can play; a misleading extension cannot turn
audio into video or make an unreadable file playable. Use Play/Pause,
Previous, Next or the position slider. Detach opens the same controls in a
small window; Attach returns them without restarting. Close stops playback.
No playlist, library or listening bookmark is saved.
For video, Picture shows or hides the moving image without interrupting the
sound. Video without an audio track uses its own clock. Supported formats
depend on installed Haiku codecs.

Turn off **Settings → Workflow → Allow built-in audio and video playback**
to stop the player and disable playback in Listi, including Inspector clips
and **Play from time** in spoken views. External opening, reading metadata
and manually saving bookmarks remain available.

### Organize media

Choose **Files → Organize media…** in a local folder, including a mixed one.
Preview all media, just movies, or just series. Nothing changes until **Apply**.

- **Group by BFS attribute** shows files grouped by `Listi:MediaGroup`.
  Apply adds only missing string attributes; existing values and unrelated
  attributes stay intact. No file changes name or location.
- **Collect into folders** shows each old name and proposed target. For example,
  `Island.S02E03.mp4` and `Island.S02E03.nb-NO.srt` go into
  `Island - Season 02/` as `Island - S02E03.mp4` and
  `Island - S02E03.nb-NO.srt`. A movie needs an explicit trailing year;
  MP3 naming needs artist, album, track and title. Only exact-stem SRT, VTT
  and ASS files, optionally with a language suffix, follow a unique video.
  Unknown files, directories and links are not collected.

Collect makes exclusive copies and keeps the confirmed originals in Haiku
Trash. Allow space for the copies. An occupied target or stale preview is
not permission to replace anything. After a partial result, inspect the
reported destinations and Trash before previewing again.

### Subtitles

To add subtitles yourself, put the file beside the video. For example,
`Island.S02E03.nb.srt` belongs next to `Island.S02E03.mp4`. SRT, VTT and ASS
are recognized; a subtitle that could belong to more than one video stays put.

For a public film with timed captions, select one local video and choose
**Files → Download subtitles…**. Enter a language code and choose a source:

- **Wikimedia Commons:** enter a public file title or find titles by prefix.
  For example, try `Sintel` and `nb` (Norwegian Bokmål), then select
  `Sintel movie 4K.webm`.
- **Internet Archive:** search by film title, select the edition by title and item ID,
  then find its tracks and select an original SRT or VTT in your language.
  If you already know the public item ID, you can skip the title search. For
  example, `Sintel` → `sintel_esp` → `sintel_es.srt` gives the Spanish track.

Choose **Download** to check the timed text, then **Save subtitle** to create
the displayed `Video.language.vtt` beside the video without replacing an
existing file. The VTT includes the source and any supplied credits or rights information.
A missing license is not a grant of reuse rights. See [Internet Archive’s terms](https://archive.org/about/terms.php).
Only the public lookup fields and track selection are sent, never the local video, its name,
path or hash. Neither source covers every film or cut; check sync in your player.
