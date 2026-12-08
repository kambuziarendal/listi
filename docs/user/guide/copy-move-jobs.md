# Copy, move and recover jobs

[Workflow guide](index.md)

## Panels and jobs

The highlighted panel is the source. Direct Copy or Move uses the other panel
as the destination; clipboard Paste uses the active panel. Accepted jobs retain
their selected paths and target even if you navigate or switch workspace.

For one sound when an entire copy job is confirmed, enable **Play system sound
after a successful copy** in **Listi > Settings… > Workflow**. It is off by
default. Skipped, canceled or partial jobs stay silent. The job report is
still available whether or not the system can play the sound.

![Two files selected in Field notes, with the Copy button naming Issue 01 and the direction line showing its full path](../../screenshots/copy-destination.png)

*Copy → Issue 01 sends the two selected files to the folder on the right. Hover over the Copy button to check the full destination path before starting.*

In a writable local folder, use ordinary **Paste** (Command+V in the file
panel or **Paste here** in its context menu). File references keep their
copy/cut behavior. For copied text or an image the filename is already
selected: type e.g. `Notes.md` and press Enter, or keep
`Clipboard.txt` / `Clipboard.png`. Escape cancels. The prompt freezes the
contents when opened and never replaces an existing file. Pasting in an
editable text field still inserts text into that field.

If Haiku rejects a local document as mistakenly executable, ordinary double-click checks the file type and bytes. For a confirmed text document, Listi sends the original file to its assigned application, including a preference inherited from the Haiku text type. It does not change file permissions or associations. For an unrecognized file or unavailable handler, choose **Files > Open and edit > Open with...** to pick an application explicitly.

Open **Operations > Details** and choose a job by
number to review its result, even after another job has started. **Recent
activity** lists messages newest first with local timestamps. Select a row for its full receipt; a separate file-opening notice does not replace a job’s result. Dismissing the
newest notice does not dismiss older errors or remove them from the log. A
specific job shows its source and destination paths where available. Large
reports have multiple pages, with errors first.
For a local **Copy** with a known destination, select its job number to see
the destination folder and a graph of measured transfer rates in MiB/s.
After a successful local copy, click the destination path, or focus it with Tab and press Enter or Space, to open the folder in a new tab in the same Listi window. Your existing tab is kept. If the folder is missing or no longer matches the recorded destination, Listi does not open a replacement.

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

For **Files > Transfer and clipboard > Move to other panel** between local folders, choose **Move:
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
still exists. When a waiting job is canceled before starting, this window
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
A canceled job or one that failed before listing may have no member details.
Reports are historical: they do not reopen the archive, check today's output,
prompt for a password, offer a receipt or retry the job. The report retains
archive, member and destination names, not passwords, staged paths or tool output.

## Operations and copy conflicts

Choose **Listi > Settings… > Workflow > Errors and questions** to keep feedback
**In window** (the default) or use a **Pop-up dialog**. This choice is independent
of where Operations appears. Progress and successful jobs do not open dialogs;
you can still review job history in Operations.

If a job is waiting for an answer in another browser window, choose **Listi > Jobs > Pending job decisions…** in any browser. Select the job and choose **Show decision** to bring its decision dialog or Operations controls forward. Opening the list does not answer the question or enqueue the job again. You can close the browsing window you used to find the job; the window that started it still owns its queue.

- **Operations:** file jobs appear at the bottom of the browser by default. To move the job list, choose **Workflow > File operations > Separate window** in Settings. You can stack, tile or minimize it. With in-window feedback, a decision appears at the top of its browser. Choose **Review decision** to answer it. A stacked Operations tab may come forward; a detached window does not take focus. The same job controls are available in either location: pause/resume,
  cancel, skip a conflict or choose **Keep both** when offered. For a local copy
  or move onto an existing regular file, Keep both gives the incoming file a
  separate numbered name without moving the existing file. A single ordinary local BFS
  copy can instead offer [Back up and replace](#replace-one-local-file-with-a-backup).
  For a new file, allow space for both the staging file and the final copy.
  During publication the **new** name may be visible before all bytes arrive.
  If interrupted, consult the job report before using the new file.
- The live queue lists the active job and the jobs waiting behind it. Each job
  has its own progress bar. Waiting bars stay empty; an active transfer with
  an unknown total shows the bytes reported so far instead of a percentage.
  **Hide queue** folds the rows away but leaves the job counts visible.
  Conflict questions and their answer buttons stay visible even with the queue folded.
  Use **Show details** for full paths, conflict previews, repeat choices and
  finished jobs in **Recent activity**.
- To reorder a waiting local copy, select it in **Active and queued** and
  choose **Queue order > Move to front** or **Queue order > Move to back**.
  This affects only the owning window's waiting queue. The running job
  continues, and a job whose destination is busy may still be passed over.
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
- To compare file lengths, choose **Preview by size > Destination larger than source…**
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

## Check the destination and estimate copy time

- **Files > Transfer and clipboard > Check before copying…** checks the local selection against the folder
  in the other panel without copying anything. Open **Show details** for names
  and reasons. At the top level, the check distinguishes an occupied name from
  a destination that is the source entry itself and cannot be copied. It also
  warns when the destination folder is a selected folder or one of its subfolders.
  On confirmed FAT32, Listi applies the copy worker’s name and file-size checks.
  This is a snapshot, not a reservation. For an unused destination name and one regular
  file of at least 8 MiB between fixed local BFS volumes, it also estimates
  space for both the staging copy and the complete final file. The ordinary
  Copy command rechecks that space after waiting in the queue, before writing.
  Multiple selections, folders, and replacements do not get this space estimate.
- Before choosing **Files > Transfer and clipboard > Copy to other panel**, look for **Rough copy time**
  beside the copy command in the Files menu. It uses the selected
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

## Replace one local file with a backup

When copying one regular file between fixed local BFS volumes, **Back up and replace**
can be offered for an existing regular file owned by you and without other hard links.
Listi stages the incoming file and independently copies, reads back and syncs the
existing revision. The confirmation shows its path inside a visible **Listi backup-…**
folder beside the destination. **Abort** here keeps the backup and leaves the target alone.

Choose **Publish replacement** to check both entries again. Listi moves the old entry
to the backup folder, then creates the new destination exclusively. It never writes
through a newly arrived file. If a different file arrives during capture itself, the
job stops and reports the capture folder; inspect it before moving anything back.
The captured inode is kept as well as the snapshot
because a different application might still have that inode open for writing.

This is not an atomic swap. If the job stops, inspect the destination and backup
folder. The destination may be absent, complete, or only partially written.
Use the file in **Saved** (**Saved revision** if the original was named **Saved**) to
recover the old revision, copying it to an unused name first. Listi does not replay
a replacement automatically. Before the confirmation appears a backup can still be
incomplete; the existing destination has not yet been moved.

## Copy when a backup disk reconnects

- To schedule a backup rather than copy now, mount the backup disk, open its
  existing destination folder in the other Files panel, select regular local
  files outside that disk, and choose **Files > Transfer and clipboard > Copy when backup disk reconnects**.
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
- When Listi verifies the returning disk, **Backup disk verified; queued**
  means the copy is waiting its turn on that volume, including behind copies
  from other windows. You can still cancel it before it starts. Before copying,
  Listi rechecks the disk, original folder, selected source revisions and
  fingerprints, and target names. A removed or changed disk, changed source,
  replaced folder or occupied name stops the selection. Files are never replaced; a race or cancellation during the
  copy can leave already delivered files. See **Operations > Details** for the
  actual outcome. A job is single-use and belongs to this window. It is not
  saved or replayed when Listi or Haiku restarts. Cancel waiting jobs before
  closing the window normally.

## FAT32 copy checks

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
- A name that Haiku's FAT driver rejects stops the selection before copying. **Operations > Details** shows the source, destination and reason. Rename or reselect the source, or choose a different destination. For a symbolic link, only the link's own name is checked.

| FAT filename check | Examples and limits |
| --- | --- |
| Reserved characters or names | Quotes, asterisk, colon, angle brackets, question mark, backslash, vertical bar, ASCII control bytes below space, names made only of dots and spaces, or a leading dot with no other dot. For example, `.profile` fails but `.profile.old` does not fail this check. |
| Reserved short names | CON, PRN, AUX, NUL, COM0 through COM9 and LPT0 through LPT9. A one- to three-character extension of ASCII letters, digits or underscores is also checked: `prn.txt`, `COM0`, `LPT9.X`. A longer name merely starting with a reserved base is not rejected by this rule. |
| Short-name conversion on Haiku R1 beta 6 (hrev59866+79) | Short extensions such as `é` that convert without a numbered alias also count. Non-BMP characters such as the camera in `📷.jpg` cannot be encoded. For other well-formed UTF-8 names, conversion depends on the **whole name**. The default table rejects bytes 0x7F through 0xA0, including DEL: `CÖN.txt` fails but `cön.JPG` works. The Japanese ranges select another conversion: `CÖN.日本` does not fail that byte check. These conversion-specific checks are not assumed on other system revisions. |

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

## Read an interrupted FTP download report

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

## Retry a failed local copy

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

## Continue an interrupted local copy

After restarting Listi, choose **Listi > Jobs > Review saved jobs…** and select the
interrupted copy in the **Job** menu. Opening the list does not touch the
source or destination. Choose **Review remaining files…** to check the entire
recorded selection, not just the displayed page. In the ready-files list,
select only the files you want. Command-click to select files individually.
**Copy selected** submits those files together
as one new job. It stays disabled until you select at least one file.
**Cancel** queues nothing.

This applies to selected local regular files that had not started, or failed
before publication with a verified source revision. Listi requires the
original destination folder and unused target names. Previously delivered
files are never included; the preview distinguishes matching revisions from
entries that need inspection. Changed or occupied names, folders, partial
outputs and entries without resume records require a fresh decision. If a
ready file changes before confirmation, review again. A later change while
queued is checked by the worker; it does not authorize replacement.

For a selection of two or more regular files on fixed local BFS volumes,
Listi saves the copy plan before it starts copying. If Listi quits unexpectedly
before it saves the final report, look for **Interrupted copy plan** in the
same Job menu. A file that had started but had no confirmed outcome is not
offered for another copy, even if its target name is now free. Inspect it
separately. If Listi cannot save the initial plan, it does not start the copy.

Continuing creates a new job and leaves the original report unchanged.
This resumes between files, not from a byte offset inside a file.
Older reports do not acquire a resume selection.

## Recovery and transfer limits

**Listi > Jobs > Review interrupted operations…** shows recorded paths without touching
the affected volumes. Choose **Check local paths** for an optional identity
check. Opening the window or checking paths never starts a copy. You can
close the review while a check is pending.

An ordinary copy of one regular file of at least 8 MiB between fixed local
BFS volumes can keep a private checkpoint when interrupted. The target must
have been unused when the copy started. If the source, part and target still
qualify, **Check local paths** makes one checkpoint available for review.
Choose **Review partial copy…**, check the exact paths, then choose **Verify
and resume**. Listi checks the source revision, its complete SHA-256 and the
saved bytes before copying the remaining source bytes into the part. Saving
the checkpoint also requires a full source read during the original job.
Publishing to a new BFS
file writes the full verified part to an exclusively created name. The
result shows source suffix, verification reads and publication separately.
The review estimates free space for both the missing suffix and a new complete
file on the same volume. The private part stays until publication is confirmed.
This is not a reservation: Listi checks again after waiting and before writing.
If available space is too low or cannot be checked, the saved part and journal
remain unchanged so you can check local paths and retry. Listi never replaces
an occupied destination in this flow.

If interrupted again, check the paths again before retrying. If publication
started but could not be confirmed, inspect both the target and the private
part rather than resuming automatically. This does not apply to moves,
folders, multiple selections, replacements, removable disks or network jobs.
Use **Review saved jobs…** for the separate option to resume between files.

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
See the [virtual USB result](../../VERIFICATION.md#0361-3-package-results) and the
[physical USB incident record](../../VERIFICATION.md#physical-usb-disconnect-during-copy).

Canceling an upload does not start another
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

## Save a copy receipt

In **Operations > Details**, select the finished Copy job and choose **Save copy receipt…**.
Review the output name in the job’s destination folder, then choose **Save receipt**.
Listi checks the current files against SHA-256 digests captured during delivery. It includes
only confirmed regular files with matching content and revision. Skipped, changed, missing
or unverified entries are omitted, with a count and up to 100 examples. If none qualify,
no file is created. An existing receipt is never replaced.

Keep the receipt with the copied tree. Its paths are relative, so after moving the set
you can use **Files > File tools > Verify SHA-256 manifest** again. This verifies file contents,
not attributes, folder contents or future disk durability. Receipts are available while
the corresponding job report is retained, for copies to local folders, not uploads.

### Update one changed side of a saved folder pair

In **View > Compare folders…**, compare separate local folders with SHA-256
and save a baseline for the pair. When one regular file later changes on one
side, set the copy direction from that side and compare with SHA-256 again.
Select the row and choose **Update selected file…**. Review both full paths.
Nothing is written unless you choose **Confirm update**. This action keeps a
verified backup of the existing file in the destination folder before publishing
the reviewed version. The result gives its location.

A successful delivery advances only that row in this pair's baseline. Run a
new comparison before another update. If saving the baseline itself could not
be confirmed, read the result and compare again; the file may already have been
delivered. A different folder pair, missing file or two-sided conflict is never
resolved by this action. Updates require owned, ordinary single-link targets
on supported fixed local BFS. Attributes and ownership are preserved by copying,
but are not used to choose which side changed.
