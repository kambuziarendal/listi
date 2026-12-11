# A tour of Listi

Pick a task below to see how it works on Haiku. If you're new to Listi, start with two folders: the highlighted panel is the source, and the other panel shows where a copy will go.

[Install on Haiku](../../README.md#install) · [Detailed workflow guide](guide/index.md) · [Release history](../../CHANGELOG.md)

This tour describes the product branch. For the workflows actually exercised on a particular package, see [feature and package status](../feature-status.md). Start with copies on BFS. The copy example shows the 0.38.2-1 alpha; other images are from revisions 23 and 49. [Screenshot notes and credits](../screenshots/CREDITS.md) · [Verification records and field limits](../VERIFICATION.md)

[Browse](#browse-in-a-window-that-fits) · [Find and select](#find-and-select-the-right-files) · [Transfer](#copy-move-and-recover) · [Folder history](#keep-history-of-selected-folders) · [Preview and edit](#look-inside-a-file) · [Organize](#organize-files-across-folders) · [Archives and servers](#work-inside-archives-and-on-servers) · [Haiku tools](#use-haikus-tools-without-losing-your-place)

## Browse in a window that fits

Choose **View > Workspace**. Switching layouts keeps your locations, selections and accepted jobs.

| Choose | When you want to… |
| --- | --- |
| **Single** | Open one folder in a compact window. Switch back to a larger workspace to recover its previous size. |
| **Tree** | Keep a folder tree or shortcuts beside one file list. |
| **Dual** | Keep a source and a destination side by side. Tab changes which panel is active. |
| **Workbench** | Browse two locations with independent sidebars and tools such as search, Inspector or a shell. |

![A compact Single window listing the Lunar atlas folder with its History (3) button](../screenshots/einn.png)

*One folder, one window: the status line gives access to three saved versions.*

**Choose what the folder shows.** Under **View > Active pane view**, use Details to sort a list, Thumbnails to browse pictures and supported local videos, or Miller columns to keep ancestor folders visible. Remember a view for a particular folder without changing the workspace default. Details loads large folders in batches, so you can navigate before every row appears.

**Keep your place.** Each panel has its own Back and Forward history. Type a path, revisit Recent folders or choose a saved Place from Go. Duplicate, name or reorder folder tabs; reopen a closed tab at the tab strip. **Window > Detach tab to Single window** moves the active tab to its own compact window. Open another browser with **Files > Windows > New window** or **Open in new window**. Name windows and switch among them in **Window > Open windows…**.

**Reuse a setup.** A *working set* reopens selected windows with their folders and tabs: preview its contents before adding those windows to your desktop. A *workspace profile* saves an arrangement of tools, not open folders. Customize buttons, panel orientation, filters and sidebars, or use **Help > Layout introduction…** to choose a starting layout. [Workspace controls](guide/windows-layouts-tabs.md#custom-workspaces) · [Window and tab behavior](guide/windows-layouts-tabs.md#folder-tabs)

## Find and select the right files

| If you need… | Use | What you get |
| --- | --- | --- |
| A shorter list | **Filter this folder** | Visible names matching a literal fragment. Select All, None and Invert work on this list. |
| A group of similar files | **Select > By pattern…** or **Same file type** | Preview the count for a wildcard such as `*.png`, or select visible ordinary files with the same extension. Checkmarks in Details distinguish selection from focus. |
| One list of a local tree | **Flat View** | Sort by subfolder, name, type, size or date across nested folders. Stop a scan to keep partial results; this is not a live search. |
| Matches across subfolders | **Listi > Find files…** | Combine name, extension, size and dates. Save criteria, or use a BFS formula with Live updates. Open results as a file panel, preview a hit or use **Show original**. |

![Find files shows Observations.md and Observation log.txt with their different original folders](../screenshots/recursive-search.png)

*Search reaches into Field notes without changing the folder open in the file panel.*

Type the start of a name to focus an entry; Space toggles selection. Filtered-out entries do not silently rejoin a selection. A search result refers to the original file, not a copy; the list is not a paste destination. [Filtering and search](guide/search-and-compare.md#filtering-and-search)

## Copy, move and recover

1. In **Dual**, open the destination on one side and select files on the other. **Copy to other panel** (Command+Shift+C) uses the target shown at the button. For another window, **Files > Transfer and clipboard > Copy to window…** lets you choose its writable local folder. Accepted jobs do not follow later navigation.
2. On a name conflict, choose for **this file** unless you explicitly apply the choice to the rest. **Keep both** proposes a numbered name when a local copy or move would replace an existing regular file. Dragging onto a highlighted local subfolder offers Copy or Move; clipboard Paste targets the active folder.
3. Read the one-line result. **Listi > Operations > Details** shows paths and results; recent activity lists the newest event first with its time. Pause/resume, cancel a running or waiting job, or cancel the queue. Cancellation does not undo completed files.

![Two files selected in Field notes, with Issue 01 named as their copy destination](../screenshots/copy-destination.png)

*Check the destination before starting the copy: the button names Issue 01, and its tooltip gives the full path.*

**Moving between disks:** Listi copies and checks a root before sending its original to the source volume's Trash. If no supported source Trash is available, use Copy. If FAT cannot store a selected file's Haiku attributes during a move, choose **Copy without attributes** or **Cancel move**. Copying this way leaves the original in its folder with its attributes. The receipt counts a copy, not a move. Verify important copies after remounting. Unmount a FAT drive before removal; see [known limits](KNOWN-LIMITS.md).

**After an interrupted FTP download:** [Read the saved report](guide/copy-move-jobs.md#read-an-interrupted-ftp-download-report) to see what arrived before starting another copy.

**Getting something back:** Trash Restore previews original destinations and does not replace existing files. Permanent deletion is separate. After a stopped job, **Review interrupted operations…** shows recorded paths without first probing a missing disk; it does not replay or delete anything. [Transfer results and recovery](guide/copy-move-jobs.md#panels-and-jobs)

<a id="go-back-to-an-earlier-version"></a>

## Keep history of selected folders

Open a local BFS folder and choose **Files > Folder history > Folder history…**. Choose a dedicated BFS history folder outside the source and save a version. To save changed trees periodically instead, use **Automatic history settings…**: enable the helper for up to three source/store pairs. Its clock in Deskbar opens settings, even with Listi closed.

In a configured folder the version count is clickable. Right-click the background to choose a separate history window or a read-only preview in the other panel. Drag the timeline, use the arrows or scroll between dates. Additions, removals and changes are relative to the preceding version; browsing never restores anything.

![Folder history timeline at version three, showing Contact sheet.txt as Added and separate file and folder restore buttons](../screenshots/history-timeline.png)

*The selected date shows which entries changed. Nothing is restored until you choose a restore action.*

Choose **Restore file…** for one regular file or **Restore folder…** for the whole saved version. Pick a containing folder and confirm the proposed unused name. There is no in-place rollback, merging or overwrite. The helper stops at its limits rather than deleting old versions; this is neither an atomic snapshot nor an independent backup. [Setup, limits and restore](guide/folder-history.md#automatic-folder-history-optional)

## Look inside a file

**Quick view** (Command+Shift+P) uses the space of the opposite panel without navigating it. **View > Inspector panel** keeps a preview beside the panels, while **Files > Open and edit > View** opens a separate viewer.

- **Images:** fit, zoom to actual pixels or pan. Read recognized JPEG EXIF data locally; showing GPS coordinates is a separate choice. Drop an image on a local panel and choose **Convert here** for a new file. JPEG turns transparency white; choose PNG to retain it.
- **PDF, audio and video:** turn PDF pages or play a short media sample with installed Haiku codecs. In the Thumbnails grid a supported local video shows a still frame. If Haiku cannot decode it, the file keeps its normal icon. Use Quick view to preview the clip. Selecting the file does not start playback. For full playback in Listi, select a local audio or video file and choose [**View > Play from this folder…**](guide/music-and-media.md#folder-player). **MediaPlayer** opens it in a separate app.
- **Audiobooks and podcasts:** [Resume an audiobook or find an unplayed episode](AUDIOBOOKS-PODCASTS.md).
- **Music and photos:** [Show artist names, export an M3U8 playlist or browse a picture folder by date](guide/music-and-media.md).
- **EPUB e-books and subtitles:** Use Previous and Next in Inspector for an unprotected reflowable [EPUB](guide/preview-and-edit.md#photos-pdf-and-media). Choose [Download subtitles…](guide/music-and-media.md#subtitles) to choose an available track for a local video before saving it.
- **Text and code:** Markdown and HTML are shown as source. Choose **Edit** for supported writable local UTF-8 files up to 256 KiB. Find and replace, jump to a line, wrap text, undo or detach the draft. Save checks for external changes; Discard leaves the original alone. **Edit in external editor** is a separate command.

![Listi editing palette.py beside the project files, with syntax colors, Detach and Done controls](../screenshots/source-editor.png)

*Edit the selected source file without leaving the list. Detach keeps the draft open in its own window.*

[Preview controls and editor limits](guide/preview-and-edit.md#inspect-and-edit-a-file)

## Organize files across folders

**Collect without copying.** Add local files from different folders to the **Shelf**, or drop them on its sidebar. Save a named collection, relink a missing original, or copy, move or archive the whole Shelf. Removing a reference does not delete its file.

**Name and create.** Right-click a writable folder's background for **New file** or **New folder**. Duplicate creates a copy; a symbolic link points to the original. Preview a [bulk rename](guide/file-actions.md#bulk-rename) or [undo a supported local file job](guide/file-actions.md#undo-and-redo-file-actions).

**Compare and share a list.** **Listi > Panels and folders > Compare folders…** compares names and sizes or reads contents for SHA-256. The initial comparison writes nothing. For local SHA-256 comparisons, permission and modification-time checks are optional; BFS attributes are not compared. With a saved local baseline, [Review two-way sync](guide/search-and-compare.md#review-a-two-way-sync) lets you approve individual directions in one Apply. It never deletes a missing counterpart. A TAR can be compared with a folder without extracting or copying anything. **Copy as** puts names or paths on the clipboard; **Export file list…** writes selected or visible entries to a new CSV. Pasting clipboard text or an image into a writable folder can instead create a new text file or PNG. [Comparison](guide/search-and-compare.md#folder-comparison) · [CSV export](guide/file-actions.md#export-a-file-list)

![Folder comparison with Observations.md marked Different content and two unequal SHA-256 digests](../screenshots/folder-compare.png)

*Both copies are 258 bytes. Comparing their contents reveals the edit that a size check would miss.*

## Work inside archives and on servers

**Archives.** Open a supported archive like a folder. The 6466 test package requires a libarchive ABI 13 provider and was checked by extracting a ZIP member. **Files > Archives** creates an archive from a selection or extracts to a new folder. Change format and compression for one job, or save preferences separately. Supported ZIP and 7z creation can use AES-256; 7z can also encrypt names.

![Create archive dialog showing Observations.md.zip in the Issue 01 destination with ZIP selected](../screenshots/create-archive.png)

*For an ordinary ZIP, confirm the destination and filename. Format options stay one click away.*

Supported local formats can be rebuilt under a new name with selected additions, renames or removals. Choose **Edit** on a supported regular member to work on a private copy and save a separate archive. To open an ordinary member in its associated application, copy it to a local folder and open the copy. Listi's notice names the member and the archive. An archived Haiku package can instead be opened in HaikuDepot without installing it. Retained working copies can be resumed later. Decrypted working copies can remain on disk. Reading a format does not imply it is writable: examples include selected multipart archives (read only) and single-volume RAR5 (Store writer). [ZIP, 7z, TAR, RAR, ISO and other formats](guide/archives.md#archives) · [Archive editing](guide/archives.md#editing-an-archive-member)

**Servers.** **Listi > Connections > Connect to server…** opens SMB, SFTP, FTP or FTPS in a panel. Browse, preview or transfer against a local folder using the usual queue. Supply passwords separately from the URL; Advanced includes the SMB domain and SSH keys/known hosts. A second login cannot silently change the account used by an existing route. Plain FTP is unencrypted. FTP and implicit FTPS support browsing, comparison and downloads. To upload a local regular file, choose **Server name (keep both)** on a server that supports STOU. The server chooses an unused name; Listi checks the uploaded bytes. FTP folder uploads and moves are not supported. Network copies do not carry BFS attributes; available timestamps, operations and recovery depend on the server. [Connections and transfer limits](guide/servers-and-github.md#network-locations)

**Browse GitHub without a clone.** Enter a [repository URL](guide/servers-and-github.md#browse-a-public-github-repository) in a panel to browse the default branch or copy a selected file into the other local panel. Public browsing needs no account; [private access](guide/servers-and-github.md#optional-access-to-private-github-repositories) is opt-in and read-only.

## Use Haiku's tools without losing your place

**Properties and file types.** Inspect a local entry's size, timestamps and permissions, edit supported typed BFS attributes, or add an attribute column to Details. **Make searchable…** checks or creates a supported volume index; it does not backfill old values. **Open with…** can launch an app once or explicitly change the type default. **File type and icon…** opens Haiku FileTypes for the item. Add a folder to Haiku's Open/Save panel favorites independently of Listi Places.

**Use the selection in a script.** Haiku's `hey` can count the active or opposite panel's selected rows and return a selected local path by index in display order. The commands act on a particular browser window, not a global selection. [Scripting Listi with hey](SCRIPTING.md)

**Terminals and preferences.** Start **Listi > Terminal here** in the active local folder. Keep separate left and right shells, move the dock or detach a running CLI without losing scrollback. Launch an external terminal or use the optional command field for a separate shell. Settings also control fonts, colors, columns, default views, action buttons and preferred applications.

![A shell docked under the two file panels showing the Lunar atlas working directory and its files](../screenshots/terminal.png)

*The left panel’s shell keeps its working directory as you browse.*

[Haiku attributes and queries](guide/volumes-and-panels.md#bfs-columns-and-searchable-attributes) · [Tools and preferences](guide/volumes-and-panels.md#tools-and-preferences) · [Verification and known limits](../VERIFICATION.md)
