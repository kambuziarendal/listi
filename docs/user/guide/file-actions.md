# File actions and metadata

[Workflow guide](index.md)

## Select a DNG with its companions

Select one DNG or JPEG in a local folder and choose **Select > DNG family from DNG or JPEG (with XMP)**. For example, selecting `IMG_1234.DNG` adds visible files named
`IMG_1234.jpg`, `IMG_1234.jpeg` or `IMG_1234.xmp` in the same folder.
The part before the extension must match exactly, including case. Extensions
are case-insensitive. Hidden rows, folders and links are not added. If no
companions match, only the DNG stays selected. Use the regular Copy command
afterward if you want to copy the selection; selecting a DNG alone never
includes its companions.

Starting from a JPEG requires exactly one visible regular DNG with the same
stem. If none or more than one is visible, Listi leaves the JPEG selected by
itself. Check the folder filter if an expected DNG is not visible.

## Shelf and saved collections

**Shelf:** Select local entries and press Command+Shift+Y
(**Files > Transfer and clipboard > Add to Shelf**), or right-click the selection and choose **Add to Shelf**. **Copy path as text** copies the address rather than file references; multiple paths are separated by newlines. Open **Listi > Panels and folders > Show Shelf** to see their names,
original folders and status. You can also drop local entries onto the list.
Select one or more rows and click **Remove from Shelf** to remove just those
references. **Actions > Clear Shelf** removes every reference. Neither action deletes or
moves the original files. Closing and reopening the Shelf keeps its contents;
quitting Listi clears the working Shelf.

![Shelf showing Observation log.txt and Print checklist.md with their original folders and Ready status](../../screenshots/shelf.png)

*Check Original folder before acting: the log is in Field notes, while the checklist is in Publication. Adding them to the Shelf did not move either file.*

In the Shelf window, select one row and use **Actions > Move reference up**
or **Move reference down**. This swaps the row with its visible neighbor and
uses the resulting list as the working Shelf order. It does not move any files.

Use **Collections > Save current Shelf...** to keep a named snapshot of the
references in their working order. **Collections > Load** restores a snapshot to the working Shelf;
it does not start file jobs. Changes to the working Shelf are not written into
the saved snapshot until you save again and confirm replacement. Deleting a
collection only deletes its saved references.

To view a saved collection without replacing the working Shelf, choose
**Collections > Open in main-window tab** and its name. The **Collection** tab
in the active panel shows the saved order, original folders and reference
status at opening. Use **Files** to return to the same folder tab; choose
**Collection** to switch back, or **×** to close it. Each panel has one
read-only collection tab. Opening another saved collection there replaces
the snapshot, not the Files tab. Select one or more ready references and click
**Remember selection** to restore those same files next time you open this
named collection. To clear the remembered selection, deselect all rows and
click the button again. The selection follows verified BFS file identities,
not row positions. Missing, replaced or ambiguous references are not selected.
To select by a reusable rule, save a plain filename search under **Find files... > Saved searches**.
With a Collection tab active, choose **Select > Apply saved name rule** and the search name.
Its case-insensitive text is matched against the names in this collection, not the saved search folder.
The matches replace the current selection; zero matches clear it. The remembered selection is not
overwritten unless you choose **Remember selection**.

For a size rule, save a filename search with **Min size**, **Max size**, or both;
the name text is optional. Choose **Select > Apply saved size rule** in the
collection. Both bounds are inclusive and use the same units as Find files.
The rule checks current sizes of verified regular files in the collection, not
sizes at the time of the search. Extension and date filters, two-root searches,
content searches and BFS queries are not offered as collection rules.

With the Collection tab active, choose your saved selection action in **Files**
to send just the selected regular files to its application in collection order.
If a selected reference is unavailable or no longer identifies the original, nothing is sent.
This does not change collection order or automatically reopen the tab on startup.

To keep a collection with a project, choose **Collections > Export portable Shelf...**
and save a new file in a project folder containing all current Shelf entries. The file
stores relative paths in Shelf order and their BFS identities, not copies of your files.
After moving that entire project folder on the same BFS volume, choose
**Collections > Import portable Shelf...** and select the moved collection file.
Listi uses the file’s containing folder as the new root and verifies every reference.
A missing entry, a different file with the same name, or a copy on another volume
cannot silently replace the original: import fails without changing the working Shelf.
A successful import replaces only the working Shelf, not your saved collections.
Use **Save current Shelf...** if you also want a named snapshot.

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

## Convert plain text

Select one or more local text files in their folder. Right-click, open **Convert text to new file** and choose the source encoding, destination encoding and **LF** or **CRLF** in one menu choice. Use the encoding the source was saved with; Listi does not guess. For example, **Windows-1252 → UTF-8 (LF)** creates `notes.txt.utf8-lf.txt` beside `notes.txt`.

Conversion reads the whole file. It preserves empty lines and whether the last line ended in a newline. It treats CR, LF and CRLF as line endings. Invalid input, NUL characters and characters the target cannot encode are reported instead of being silently replaced. Existing files are never overwritten. Check **Operations** for individual results if some files in a batch could not be converted.

Use **UTF-16LE** for little-endian files or **UTF-16BE** for big-endian files when converting to UTF-8. A matching byte-order mark is consumed, and files without a mark are read in the selected order. A conflicting mark is rejected. UTF-16 output always starts with a byte-order mark and uses filenames such as `notes.txt.utf16le-lf.txt` or `notes.txt.utf16be-lf.txt`. An initial UTF-8 byte-order mark is kept for UTF-8 output, replaced for UTF-16 output and omitted for Windows-1252.

The same menu offers **CSV → TSV** and **TSV → CSV**. For example, converting `notes.csv` creates `notes.csv.tsv` alongside it. Quoted delimiters, doubled quotes and line breaks inside a quoted field remain part of that field. Malformed input and an occupied output name are reported rather than replaced.

## Drag files and convert images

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
For QOI previews, thumbnails and conversion, install the optional QOI Image
Translator from HaikuDepot. Listi does not include a QOI codec.

Select a format to preview every source path and proposed output path. Two
images named `cover.png` and `cover.bmp`, for example, would both produce
`cover.jpg`. A duplicate or occupied output name blocks **Convert**. Choose
another format if that resolves the conflict, or cancel and change the
selection or receiving folder. Canceling the check or preview writes nothing
to the receiving folder.

Confirm **Convert** to submit one job. Listi rechecks the sources and
destination and creates each new file without replacing existing entries.
The originals remain unchanged; output permissions are limited by both the
source permissions and the process creation mask. If a file changes or
conversion stops partway through, already converted files stay in place.
**Operations > Details** lists the results for individual files.

## Send the selection to a chosen application

In **View > Workspace > Customize workspace… > Selection action**, name the button,
choose a native application, then **Save**. Select local regular files and click
the button, choose its name in **Files**, or find it in the command palette.
The application receives the active panel’s selected files in display order as
file references, not shell text. This does not change file associations. Edit
the same fields to rename or retarget it; **Remove action > Save** removes it.
The action is a private preference shared across windows, not part of an imported layout.

## Rename one file or folder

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
behavior: Haiku checks whether the name is free, then performs the rename in
a separate step. If another program creates that exact name between the two
steps, the rename can overwrite its entry. This narrow race is possible even
though you never chose Replace.

## Trash or permanently delete a selection

With files or folders selected in the local file list, press **Delete** for
**Move to Trash**, or **Shift+Delete** for **Delete permanently...**. Read the
confirmation before continuing. Cancel leaves the selection on disk. Permanent
deletion bypasses Trash and cannot be undone. On ext4, where Listi cannot use
Trash, Delete shows the existing permanent-deletion question instead; it does
not delete automatically. The commands are also under
**Files > Files and folders** by default; **Command+D** still means Move to Trash.
These keys also work on selected local search results, but not on Disks or
inside an archive. In an SFTP folder or inside an SMB share, **Shift+Delete**
asks for confirmation just like **Files > Files and folders > Delete permanently...**.
Server permissions still apply. Plain **Delete** does not remove remote files.
Neither key removes an SMB share, FTP/FTPS or GitHub content, or archive members.
Delete in a text field or terminal is not a file command.

## Undo and redo file actions

In the Files panel, choose **Undo** (Command+Z) or **Redo**
(Command+Shift+Z) from the **Files** menu. The label names the action
and the file or number of files. In a text field these shortcuts edit
the text instead. Wait for Operations to finish first. Each window remembers
up to ten jobs until it closes. One move of several files, or one bulk rename,
is one step. A new successful file action after Undo discards the redo branch.

One eligible bulk rename can also survive a clean application exit.
If the first file window is the last one closed and its next step is Undo for
a verified bulk rename on the fixed boot BFS volume (no Redo pending), the
first file window on the next launch can offer that Undo. Choose it explicitly.
The original folder, files, revisions, attributes and required target names
are checked again; nothing runs automatically. No restart history is promised
after a system reboot, a crash, an unavailable checkpoint or a damaged record.
This does not recover earlier steps or make an activity report replayable.

![Open Files menu with Undo move: 2 files enabled and Redo disabled](../../screenshots/undo-two-files.png)

*Cover notes.txt and Observations.txt were moved together. Choose Undo once to return both to Field notes.*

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

## Bulk rename

Select two or more entries in one local
folder and choose **Files > Files and folders > Bulk rename...**. Enter a prefix, suffix, case-sensitive replacement or sequence number, then
choose **Update preview** to compare current and proposed names.
Rules preserve extensions. To date several proposals, turn on **Expand {mtime}
in prefix and suffix**, enter `{mtime}-` as the prefix, then update the
preview. Each regular file uses its own local modification date. A row without
the required file date is blocked. For the camera date instead, enable **Expand
{exifdate} in prefix and suffix** and use `{exifdate}-` as the prefix. Each
JPEG uses its own EXIF DateTimeOriginal; a missing or invalid date is reported
on that row, without substituting the modification date. Update the preview
to reread the files and check for occupied names. Find and replacement text
are literal by default. Individual **Set name** overrides are always literal.

To supply a column of names, copy one complete filename per displayed row to the clipboard. In the ordinary preview, choose **Paste names…**, then check each original and proposed name before **Apply rename**. An invalid filename or wrong row count leaves the previous proposals intact. Pasting never renames a file by itself.

Enable **Regular expression** to replace every match in the name before its
extension. For example, find `^IMG_([0-9]+)$` and replace with `Photo-$1` to
propose `Photo-0042.JPG` for `IMG_0042.JPG`. In the replacement, `$0` inserts
the entire match, `$1` through `$9` insert captured groups (empty if absent),
and `$$` inserts a dollar sign. The pattern is a case-sensitive POSIX extended
regular expression of up to 128 bytes. Counted repeats and pattern backreferences
are not supported. An empty Find field still skips replacement. Invalid
patterns block **Apply rename** when you update the preview.

Enter a **Recipe name** and choose **Save recipe** to keep a named set of
rules. Choose **Load named…** to select a saved name. To update a recipe,
load it first and save under the same name; a change saved from another
window requires reloading before saving again. To rename a saved recipe, load
it, edit **Recipe name**, and choose **Rename recipe**. This changes only the
saved name, not the rules or files. With the name blank,
**Save recipe** replaces the quick recipe. **Load quick recipe** opens
that slot, including recipes saved by earlier versions.

Recipes include the replacement mode but not selected files or individual
**Set name** edits. Loading replaces the current rules and manual edits,
then checks a fresh preview for the current selection.
**Close** leaves the files unchanged. Use **Apply rename** only after reviewing
the new names and making sure no rows are blocked.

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
recovery material remains, read **Operations > Details** or, after reopening Listi, **Listi > Jobs >
Review interrupted operations** before trying again.

## Properties, file comments and attributes

**Files > File tools > Properties** pins one local entry and exposes timestamps, numeric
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

![Local Properties lists typed BFS attributes for the photograph, including Media:Width and its photo credit](../../screenshots/properties.png)

*Inspect the stored attribute value and type before editing or adding a Details column.*

## File types, favorites and Open with

**Listi > Panels and folders > Add to Haiku file panel favorites…** adds the active local folder to
the favorites in Haiku Open and Save panels. Choose another name if one is
already taken. This does not modify Listi Places.

**Files > File tools > File type and icon…** opens Haiku FileTypes for one selected local
file or folder. Use it for that item's icon, type or preferred application,
rather than changing the default for every file of its type. Select the
original item, not a symbolic link.

**Files > Open and edit > Open with...** offers installed native applications for one local
regular file. **Open once** does not change associations. To change what Haiku uses for other files of the displayed type, select an application and choose **Set type default**. This changes the Haiku association, not just Listi, and does not open the file. A file with its own preferred application keeps that override. If the type is unknown, use **Open once** instead. Remote/archive members
must be copied locally for that dialog; ordinary archive Edit has its own
[save-back workflow](archives.md#editing-an-archive-member).

![Open with dialog showing ShowImage, WebPositive and WonderBrush for a JPEG](../../screenshots/open-with.png)

*Open once leaves Haiku’s type default alone; changing the default is a separate button.*

## Copy paths as text

**Copy as** in the file context menu copies human-readable text, one item per
line, without shell quoting. In Details and Flat View the lines follow the visible
sort order, including when you filter the list or select only some rows. Names retain their extensions. Relative paths
start at the displayed folder (the root in Flat View); this option is disabled
in search results. A newline in a filename remains a newline in the text.

## Export a file list

In a Files panel (including a search list), choose **Files > File tools > Export file list…**.
Choose selected or all visible items and review the count and first three rows.
Both choices use the filtered order and values captured when the window opened.
Save to a new filename; existing files are not replaced. Import the CSV as UTF-8
with comma separators and double-quote text delimiters. Times are UTC; unknown
values and folder sizes are empty. To prevent formula evaluation, exported text
starting with a tab or line break, or whose first non-whitespace character is
`=`, `+`, `-` or `@`, receives a leading apostrophe. This changes only the CSV.

## SHA-256 manifests

In a Files panel, select the local regular files to include and choose
**Files > File tools > Create SHA-256 manifest…**. Save the new manifest in the same
folder or a common parent of the files. Paths in it are relative to the
manifest, so you can move the set together. Existing files are not replaced.

To check the files later, select just the manifest and choose **Files > File tools > Verify
SHA-256 manifest**. Each entry is reported as a match, changed, missing or
unreadable. Only a complete check with every entry matching reports success.
Verification does not write to the files or the manifest.

## SFV (CRC-32) manifests

For exchange with SFV tools, select local files, choose **Files > File tools > Create SFV
manifest…**, and save to a new filename in their folder or a common parent.
Each record contains a relative filename and its eight-digit CRC-32/IEEE.
Use **Files > File tools > Verify SFV manifest** on a received manifest to see which files
match, changed, are missing or could not be read. Verification never writes.
CRC-32 detects accidental damage; it is not a cryptographic digest.

Spaces inside filenames are preserved. Listi accepts semicolon comments,
blank lines, CRLF or LF, and relative subfolders written with either slash
style. Paths cannot traverse links or leave the manifest folder. SFV has
no standard filename escapes: Listi refuses to export literal backslashes,
colons, controls, names starting with a semicolon, or paths with leading or
trailing spaces. Use SHA-256 manifests for these names instead.

## Split and combine files

Select one local regular file and choose **Files > File tools > Split file…**. Enter the
maximum number of bytes per part and a **new** set folder. Listi streams the
file into numbered parts and saves `manifest.listi-parts` last. It records
the order, sizes and SHA-256 digests of the parts and the size and digest
of the original. Keep the manifest and parts together; moving the entire set
is fine. An empty source produces a manifest with no parts. A set can contain
up to 10,000 parts.

To reconstruct the bytes, select **manifest.listi-parts**, choose **Files > File tools >
Combine file parts…**, then choose a **new** output filename. Existing names
are never replaced. Listi checks every part and the whole file before reporting
success. This restores file contents only, not permissions or BFS attributes.

Canceling a split may leave a folder of parts without a manifest; start again
in a new folder. Before combining, Listi creates a sibling marker named
`<output>.listi-incomplete` (a shorter hash-based name for very long names).
The marker names the output. Do not use that output while the marker exists.
Listi removes the marker only after the verified output is flushed, or after
a failed or canceled combine leaves no output. If the app or system stops
abruptly, the marker can remain alongside an incomplete file. Retry under a
new name; neither the old output nor its marker is replaced.

## File board

In Details, **Board status** appears automatically when a file in the current BFS folder has a stored status, including an explicitly saved Draft. Files without the attribute do not trigger the column. You can still choose `Listi:Status` explicitly as an attribute column.
A normal click still selects. To change one writable file, right-click its row
and choose **Set board status > Draft, In review, or Done**. An unmarked file has a blank status cell and no checked menu item. Choosing **Draft** explicitly saves it. Opening or dismissing the menu does not mark the file. Unrecognized attributes are not overwritten by this menu.

Open a local BFS folder and choose **View > File board…**. The board shows
the files directly in that folder; it does not follow links or open subfolders.
Files without a status start in **Draft**. Drag a card to **In review** or
**Done**, or drag it back to an earlier column. A file with an unreadable or
unrecognized status is left out and counted in the notice. **Refresh** rereads
the folder if another program changes it.

On the startup BFS volume, **Undo status change** reverses the last successful
drag in this board window. If the file had no status, Undo removes the status
attribute rather than writing “Draft”. It refuses a replaced file or a status
that no longer matches. Closing the board discards the undo step. Other
volumes are not held open for undo.

The board stores the column on the file itself in the string attribute
`Listi:Status`. It does not move, rename or rewrite the file. Close the board
and open it again to see the saved status. If a status cannot be saved, the
board reports the problem rather than showing a successful move.
