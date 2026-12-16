# Search, compare and find duplicates

[Workflow guide](index.md)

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

![Flat View showing six files from Publication and Field notes in one list](../../screenshots/flat-view.png)

### Find a file as you type

Choose **Go > Find file by name…** or press Command+Option+F. Type a literal
part of a filename to search regular files under Home on its own indexed
volume. The optional **Use current folder** scope searches the panel folder
instead. The search does not look in file contents, follow links into other
volumes, build an index, or interpret your text as a query formula.

Press Down from the field to select the first file, then use the arrow keys and
Enter to open it. **Show Original** selects the file in its original panel
folder. **Group by folder** folds matching files under their original paths;
folders without matches are not listed. Changing the text discards the old
list. Broad searches are bounded to 256 results and 50,000 index candidates;
an incomplete search is marked. Narrow the text if the list is incomplete.
Use advanced Find for other search modes.

### Recently modified files

Click **Recently modified** in the navigation sidebar, choose **Go > Recently
modified** in a panel to show the results there. Command+Shift+U uses the
active panel. The other panel stays where it was. Choose **Back to folder**
to return without opening a result. For a separate view instead, choose
**Go > Recently modified in separate window**.

From any folder, the view lists regular files modified in the last seven
days under your home folder, newest first. Each result shows its original
parent folder and local modification time. Trash, your home config folder, symbolic links and other
mounted volumes are not searched. Listi uses the volume's existing BFS
modification-time index when available and otherwise scans the home folder.
It does not keep a change log or build an index for this view.

Press Enter or double-click to open the selected file. Select **Show Original**
to reveal it in its parent folder. Choose **Refresh** (Command+L) or reopen the
view to pick up edits made by other apps, including while Listi was closed. If
more than 5,000 files match a complete scan, the view keeps the newest 5,000.
A stopped or incomplete scan is labeled as such; newer files may be missing.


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

To look up filenames when their source is disconnected, choose **Listi > Search > Offline
file catalog...**. Check **Source folder** and click **Catalog folder**. Listi
saves one snapshot of regular filenames, including subfolders on the same local
volume. **Replace catalog** takes a new snapshot; an incomplete scan does not
replace the old one. The limits are 5,000 files and 512 KiB of relative names.
After reopening Listi, enter part of a filename in **Name contains** and click
**Search catalog**. Results are last-known paths, not files you can open.
An offline source stays searchable. Listi does not check each file or monitor
the folder. Once the same source returns at its original path, **Refresh catalog**
rescans that saved folder and reapplies your name search, regardless of the
folder shown in **Source folder**. An unavailable or replaced source does not
overwrite the snapshot. Across a changed mount ID, recognition requires a BFS
snapshot with matching volume and folder identity; older snapshots do not
contain the volume proof. Use **Replace catalog** to explicitly choose a source.

Select a local regular file and choose its format explicitly: **Listi > Panels and folders > Import selected line-separated path list…** for one LF-terminated path per line, or **Import selected NUL path list…** for NUL-terminated paths. Use NUL when a name contains a newline. Line mode preserves spaces, quotes, shell characters and carriage returns literally; it does not strip CR or interpret escapes. Pick the working folder explicitly: relative paths use that folder; absolute paths keep their location. The panel lists available entries in input order and names missing or unavailable entries separately. Newlines in names display as `\n`; names are never interpreted as commands. **Copy references** follows visible row order; **Show original** rechecks file identity. A missing final delimiter, an empty record, a NUL inside a line or a read limit makes the import incomplete. Only complete preceding records are shown. Even a complete list says nothing about the producing command's exit status. **Close list** returns to the files.

To use text already on the system clipboard, open the intended local working folder and choose **Listi > Panels and folders > Paste paths as panel…**. Relative paths use that folder. For a terminal pipeline, use `listi-paths` for line-separated names or `find . -type f -print0 | listi-paths -0` for NUL-terminated names. Relative paths then use the sender’s working directory, not the displayed folder. These commands list references; they do not copy the files.

In **Workbench**, **Listi > Find files** (Command+Shift+F) opens **Search** in the active panel. Enter a name fragment and press Enter. Click **Files** to return to the same file list, then **Search** to resume without restarting. **Quick view** opens **Preview** in the opposite panel. Close a tool with **×**; closing the last tool removes the tab row. Outside Workbench, Find files still opens its own window.

Select one local regular file and choose **Listi > Search > Find similar files…** to
open **Find files > Query builder**. The draft uses its stored MIME type,
exact size in bytes and local modification day. Edit these fields before
choosing **Preview matches**. Clear either date to open that end of the range;
keep at least a size or exact type. Missing or unsupported values are noted
and omitted, never inferred from the filename. The search includes the
selected file’s folder and its subfolders on that query-capable volume; the
file itself can match. **Discard suggestion** returns to Results without searching.

In **Find files > Query builder**, enter a phrase such as `images from last year over 5 MB`
and click **Interpret phrase**. The supported English pattern is
`images|audio|videos from last year over N MB`, with a non-negative whole number
for N. This local builder is not a general language interpreter. It never runs
a search for an unrecognized phrase.

Review or edit the MIME family (`image/*`, `audio/*` or `video/*`), the strict
size threshold (one MB is 1,000,000 bytes), and both inclusive modification
dates. “Last year” means the previous local calendar year, not the last 365 days.
**Preview matches** runs the normal read-only BFS search in the chosen folder.
Type comes from indexed MIME metadata, not the filename extension. The resulting
BFS formula and file filters can also be edited in the normal search controls.

In the Find files window or Workbench Search panel, open **Saved searches** and turn on **Remember recent searches** to keep the last 12 distinct searches in one shared list. Choose a recent search to restore its folder and criteria, then press **Search** to run it. Recording is off by default. Turning it off keeps existing entries; **Clear search history** removes them without affecting named searches.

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

In **Find files**, run a non-live search to completion, enter a new **Collection name**
and click **Save results as collection**. This saves all displayed hits in their current
order, not just the selected rows. It does not rerun the search, replace an existing
collection or change the working Shelf. If any reference cannot be verified or the
result exceeds the Shelf limit (1024 entries), nothing is saved. Reopen the saved
set from **Show Shelf > Collections > Open in main-window tab**.

Advanced BFS queries can subscribe to live changes. Search results refer to
original files: deleting a result's file deletes the original. Right-click a result and choose **Show original in panel** to reveal that specific entry.

![Search results include the original folder of each observation file](../../screenshots/recursive-search.png)

*Use the folder shown with each hit to tell similarly named files apart before opening the original.*

Search is currently limited to one persistent local volume, 5,000 displayed
hits and 250,000 entries examined in the search scope. A BFS query also has a
separate limit on volume-wide work: if that limit is reached, the folder may
have matches the query did not reach.
Names are searched by default. For text inside files, select **Search file contents**,
enter literal text and press **Search**. This checks ordinary files in the chosen
folder and its subfolders, respects the file filters, and does not follow links.
It matches case-sensitive bytes, not wildcards or regular expressions. For local **.odt** documents it searches paragraph and heading text in the
document body, including styled spans, links, lists and table cells. Matches
do not cross paragraphs. Metadata, styles, filenames and embedded objects are
not body text. Encrypted or unsupported
documents are reported as skipped. The reader handles ordinary ZIP packages up
to 256 MiB, with a content.xml and extracted text of at most 4 MiB each.
Other file types use the existing literal byte search.

**Use persistent content index** optionally remembers signatures of small local
BFS files (3 bytes to 64 KiB). A new Listi process can use those signatures,
even for a different search phrase. For ODT files within that size range, the
signature is built from decoded paragraphs, never from raw ZIP bytes. When
the signature rules out the phrase, Listi skips extraction; a possible match
still requires decoding and checking the body. The search report counts ODT
extraction attempts (including unsuccessful ones). The status counts files the index ruled
out and files newly indexed. Possible matches are always read and checked;
short phrases, large files, unsupported revisions or an unavailable index use
ordinary scanning. Each search still walks the selected folders and verifies
current file access and revision. There is no background indexing. The private
cache stores hashed file revisions and byte-trigram signatures, not names,
search terms or full text. It uses at most 4,096 slots (about 1.5 MiB); slots
can be reused. Remove `Listi_content_trigrams_v1` in the user cache directory
with Listi closed to clear it.
Unreadable or changing files can make the result incomplete. Turn the option off
to return to name search. Archive-internal, remote and multi-volume search are
not supported.
Date filters apply to current files, not historical snapshots.

## Use a local search as a file list

In **Listi > Find files…**, choose the search folder and criteria, or load a
saved search, then choose **Open as file list**. This runs the current
criteria again in the originating panel, including **Search file contents**
when selected. Choose **Refresh** to check current contents again, or **Back**
to return to the previous location.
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
sides. Comparison is read-only: it does not repair or synchronize anything.
Ownership and BFS attributes are not compared. To compare permission bits for
regular files, turn on **Compare file permissions (local SHA-256)** and run
**Compare with SHA-256** between two local folders. If the contents match but
the permissions differ, the result row says so and its details show both modes
in octal. Content and type differences still take precedence. This setting
does not change permissions, authorize overwrites or add permissions to the
content baseline. Quick, remote and project copy comparisons do not compare
permission bits.

**Modified time (local SHA-256)** optionally checks the modification times of
regular files whose SHA-256 hashes match. Choose **Exact observed time** to
compare all reported timestamp digits, or allow up to one or two seconds of
absolute difference. A difference equal to the tolerance is allowed. The
tolerance affects only this comparison; Listi does not infer filesystem
precision. Reported differences show both observed times in UTC, alongside
any permission difference. This does not change files or add timestamps to
the content baseline.

For an ordinary comparison of two local folders, **Exclude filename glob
(local files)** accepts one case-sensitive filename pattern, such as `*.tmp`.
It matches the whole filename at any depth, not a folder path. Matching
regular files are omitted on both sides: they do not become result rows,
**Missing here:** labels, or copy candidates. Directories, special entries
and file type conflicts stay visible with the filename filter.

Use **Exclude directory glob (local folders)** to skip directory contents on
both sides before scanning them. For example, `build*` matches whole directory
names at any depth. A file named `build.log` is not excluded by the directory
pattern. If a matching directory has a file or link at the same path on the
other side, the type conflict remains visible. An included file under a
missing parent can still be copied, but that plan creates only the parent
folders it needs and never copies the excluded subtrees. The two folders
chosen as the roots are always scanned.

Each field accepts one case-sensitive name glob. Clear both fields to compare
everything. Filtered comparisons do not use or update the saved baseline and
cannot start a project copy review.

**Reuse comparison criteria.** With two local folder paths, choose **Save
profile…** and select the comparison method. This replaces the single
saved profile, which keeps the method, both exclusion patterns, permission
checking and modification time tolerance. **Load profile and compare** runs
a new read-only comparison of the paths currently in the window, using the
current copy direction. The profile does not store folder paths, direction,
results, selections, baseline history or project copy settings. Review the
fresh results before selecting any files to copy.

**See which side changed.** For two separate local folders, choose **Compare with
SHA-256**, then **Save baseline for this pair**. This remembers the contents of
regular files present on both sides, by relative path. Listi keeps the latest
baseline for each folder pair in your settings, not in either folder. Saving
again replaces only that pair's baseline. A baseline from an older version is
still used for its original pair until you save a new one for that pair.
Running a comparison does not save anything. Open the same folders in either panel order
and choose **Compare with SHA-256** again, even after restarting Listi. Left
and right in the history refer to the folders as shown in the current comparison.

The **Since baseline** column distinguishes a left-only or right-only edit from
a conflict: both contents changed and still differ. If both changed to identical
bytes, they converged. Use **Show matching entries** to see those rows. If a
saved baseline is available, **Only two-sided conflicts** shows just the files
that changed on both sides and still differ. It does not change the copy plan.
If a previously paired regular file is now present on only one side, the history
names the missing side and compares the remaining file against that side's
saved SHA-256. It reports the remaining content as unknown if it cannot be
verified, and does not infer what happened to the missing file. The copy plan
marks it for review instead of offering to copy it back. A new path has no
paired history. An unrecognized folder pair,
incomplete comparison, or comparison with exclusions cannot establish this history.
Listi neither chooses a winner nor changes either original. This is content
and presence history, not a record of renames, deletions, timestamps or attributes.

### Review a two-way sync

Start with the saved pair and a fresh SHA-256
comparison of the two local folders, without exclusions. Choose **Review two-way sync…**. Every row starts skipped. Left and right refer to the roots shown in that comparison, not
to whichever panel currently has focus. Select a row and approve its copy
direction, or leave it skipped. You can approve left-to-right for one file
and right-to-left for another in the same review. If both copies changed,
inspect them before choosing a source; skipping is always an option.

Cancel closes the preview without writing files or advancing the baseline.
**Apply approved** attempts the approved rows and reports their outcomes separately.
A new destination must still be free. Replacing an existing file requires
a supported fixed local BFS target and a verified backup of its previous contents.
If a file changed after the preview, compare again rather than relying on an
old approval. A refused row need not prevent an independent row from finishing.
Only confirmed deliveries advance their file pairs in the saved baseline. If the receipt reports a baseline save failure, compare again: the files may already have been copied.
This is not a mirror: Listi does not delete files, infer renames or choose a
conflict winner automatically.

For two local folders, the **Copy plan** column shows regular files missing
at the destination as copy candidates, marks missing folders separately and
keeps destination-only entries. The default source is the left folder. To use
the right folder as source, select **Copy from right to left** and run the
comparison. Changing direction discards the old plan, not the panel locations. A different type, size or checked
content is a conflict, not a replacement suggestion. Select a local type
conflict to see the observed entry kind on the physical left and right,
such as a regular file, directory, symbolic link, or named pipe. If a file or
link blocks a destination folder, its missing descendants are conflicts too. Source-only
links and special files are not copy candidates. Paired local symbolic links
compare their stored target strings only. A result can report different link
targets even when both spellings would reach the same file. Select a row to
see the physical left and right target strings, including relative or dangling
targets. Quotes enclose the stored bytes; control and non-ASCII bytes can
appear as escapes. Listi never follows either link or proposes overwriting
it. Use **Show matching entries** to see matching links and equal-size file
pairs; in size mode file contents are unchecked.

After an ordinary comparison of two local folders, select a single row for a
regular file present on both sides and choose **Inspect first text difference…**.
The detail pane shows the first differing line and nearby lines, labeled left
and right. It distinguishes end of file and a missing final newline. For binary
files or an unsupported text encoding, choose **Inspect first byte difference…**.
It shows the zero-based byte offset and each side's byte in hexadecimal, or
end of file if one file stops there. Byte inspection does not decode text.
Neither preview edits files or shows a full diff. Each file must be no larger
than 256 KiB. If either file changed since comparison, compare again before
inspecting.

The text view accepts plain UTF-8. In the current source build, it also
compares body text excerpts from two ODT files or two DOCX files. DOCX
requires `listi_inspect`. If an excerpt is truncated, matching text does
not mean the rest of the documents match.

To compare two files directly, select exactly two local regular files in the
same **Files** panel and choose **View > Inspect selected file pair…**. Their
names can differ. The first file in the panel's current display order is
left, and the second is right. The window labels both paths, opens in text mode
and also offers byte inspection. It leaves the selection and files unchanged.
If either file changes, refresh the panel and select the pair again.

An ordinary local comparison marks sibling names that differ only in ASCII
letter case as **Potential case collision**, whether both spellings are in
one folder or split between the compared folders. The exact spellings stay
separate. Select a row to see the names involved. Listi does not offer copy
or creation actions for those names or paths below affected folders, even
if an exclusion hides one spelling. This is a warning about names that can
collide on a case-insensitive filesystem, not a test of either volume's rules.

A missing, verified empty top-level folder in an ordinary local comparison
can be selected and created at the destination. Review the scope and confirm
first. Listi creates only the directory, with default permissions; it does
not copy source permissions, timestamps, attributes or contents. A filtered
listing does not make a nonempty folder eligible. If a source changes or a
destination appears after the comparison, that creation is skipped; earlier
completed items are kept.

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

**Update a local project without replacing files.** In **View > Compare folders...**,
check the two local folders and the copy direction, then choose **Review project copies…**.
Listi compares regular files by content (hashing equal-size pairs). For example,
if both folders contain different versions of `notes.txt`, the plan proposes
`notes.txt.incoming` beside the existing destination file. A source-only file
keeps its name. Review the source, destination, relative output names and new
parent folders, then choose **Confirm copy** or **Cancel**. Identical files,
destination-only entries and empty folders are left alone. This is not a mirror
or an in-place replacement. Compare the two versions yourself before discarding either.
If the proposed name is occupied or the original destination or source revision
changes, Listi does not overwrite anything for that row. Other rows can still
succeed; check each outcome before planning another update.

To see what is missing locally from an uncompressed **.tar**, open the TAR in
one panel and the local folder in the other. Choose **Compare folders** and
set the direction **from the TAR to the local folder**, whichever panel contains the TAR. After a complete
comparison, **Missing here:** labels show absent files and folders. Enter an
existing local subfolder to see its missing children. The labels disappear
when the names appear locally or the archive is replaced. This preview offers
no copy or delete action. Compressed TARs do not supply these labels.

![TAR on the left and a local folder on the right, labeling Illustrations and Star chart.txt as missing](../../screenshots/tar-missing-entries.png)

*Published edition already contains Contents.txt. The two gray labels describe what is absent; they are not local files.*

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

![Folder comparison shows two different SHA-256 digests for Observations.md](../../screenshots/folder-compare.png)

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
  Within each group, the first path whose BFS attributes can be read is the
  reference. Each other path shows whether its attributes match in name, type
  and value. Differences name up to eight attributes. **Not verified** does
  not mean the attributes match. A content match alone is not a reason to
  discard a copy. For JPEG, DNG, PNG and TIFF filenames the report also checks
  same-folder XMP sidecars. The stem must match exactly; the extension ignores
  case. Each verified sidecar is compared by SHA-256 to the first verified
  sidecar in that group. Missing, ambiguous or unverified sidecars are not
  matches. This compares sidecar bytes, not the entire photo family.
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
