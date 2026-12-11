# Keep history of selected folders

[Workflow guide](index.md)

## Manual folder history

Open a local BFS folder, then choose **Files > Folder history > Folder history…**. The window
keeps that source even if you navigate elsewhere. A configured folder opens
its saved versions directly. For a manual history, click **Choose history
folder…** and select an existing dedicated BFS folder outside the source.
Connecting does not write. **Save version** records the current tree.

If the source has moved or no longer exists, choose **Files > Folder history > Open saved folder history…**
and select the history store itself. This read-only view shows the recorded source
path and can restore to a new location; it cannot save versions or enable automatic history.

Slide left to go back in time, right for newer versions, or use the arrows
for one step at a time. Scrolling over the timeline also steps between versions. The date identifies the saved folder, not the live
folder. Added and removed paths and changes to file bytes, link targets or
saved metadata (attributes, mode and modification time) are relative to the preceding version. The listing is read-only and is
limited to 2,048 entries per version. Changes are not annotated when truncated.
**Refresh** reloads saved versions. New versions follow save order even if the clock moves backward. Each shows its recorded date. See [older version ordering](settings-and-upgrades.md#folder-history-order).

![Folder history at version three with Contact sheet.txt marked Added](../../screenshots/history-timeline.png)

*Choose the version first. Restore file copies the selected file; Restore folder copies the whole saved version.*

Select a regular file and click **Restore file…**, or **Restore folder…** for
the entire version. Choose the containing folder and name the new copy.
Restore never merges, overwrites or writes into the original tree or store.
Browsing history alone does not restore anything.

To keep a particular version, select it on the timeline and click **Protect
version**. Its label shows **Protected**. To reverse that choice, click
**Unprotect version**. In the source folder's history window, **Clean up
versions…** shows how many older, unprotected versions can be removed.
Cancel keeps them all. **Remove versions** removes their timeline manifests;
the newest and protected versions stay restorable. Refresh and review again
if the history changed before confirmation. This is version cleanup, not
disk-space recovery: stored content objects, which can be shared by several
versions, are not deleted.

Use a quiet source and a trusted store. This is not an atomic live filesystem
snapshot or an in-place rollback. For optional scheduled points, see below.
Identical file bytes share an object independently of the name and BFS attributes. The store
is not encrypted, and the old standalone SQLite history prototype is not compatible
with this store. This version preserves typed BFS attributes, symlink text,
file, folder and symlink modification times, and ordinary file/folder permission bits;
not ownership, hard-link relationships or volume indexes.

Canceling a save before publication leaves existing points readable. An
interrupted save can leave complete, unreferenced blobs (or private temporary
files after a process crash); version cleanup does not remove these.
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

In **Files > Folder history > Folder history…**, select a version and a regular file, then
choose **Compare with current**. The read-only columns show saved and current content at
the same relative path. No restore is needed. Each side can show complete
UTF-8 text up to 256 KiB or a PNG or JPEG identified by its contents,
up to 8 MiB encoded and 4,194,304 pixels. A missing, damaged, unsupported
or oversized side shows its own error without hiding the other side.

## Automatic folder history (optional)

1. In Listi, choose **Files > Folder history > Automatic history settings…**. It starts off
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
4. Open the configured source folder and click **History…** beside the panel
   status. The indicator shows the saved version count, no versions yet, or
   an unavailable store. After a save, choose **Listi > Refresh** in the source
   folder to reread the count without leaving the folder. No reconnection is needed after restarting Listi or Haiku. Or
   right-click the folder background and choose **Folder history > Preview in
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
