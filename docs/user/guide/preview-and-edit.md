# Preview and edit files

[Workflow guide](index.md)

## Inspect and edit a file

Choose the view that fits the task:

- **View > Quick view** (Command+Shift+P) shows the current selection next to the active panel in any workspace. In a two-panel layout, it temporarily replaces the other panel on screen. Move through the active list to inspect another file. If another program saves the selected file, click **↻** (Reload preview from file) to read it again without changing your selection. Toggle Quick view off to return to the previous layout; the other panel has not navigated away. Space still selects files.
- To compare selected files without moving the selection, select them in a local file panel and choose **View > Browse selection in Quick view…**. Use the left and right arrows to step through just those files, in the order shown in the panel, not the order you selected them. **Esc** returns to the same selection, focus and scroll position. This command does not assign a new shortcut to Space; Space still selects files in the list.
- From a file’s context menu, **Preview in other panel** (or **Preview beside file list** in a single-panel workspace) opens Quick view without toggling it off. Click **×** or press **Esc** to return to the file list. **Preview in window** opens a separate viewer.
- **View** (Command+Shift+V) opens a separate viewer for one file. Escape or Command+W closes it. **View > Inspector panel** keeps an inspector in a two-panel layout instead.
- **View > Detach Inspector** moves the live Inspector into a resizable window. Put it beside the browser or on another screen. It follows selections in its own browser, not in other Listi windows. Closing the Inspector window or choosing **Dock Inspector** returns it to that browser. An open text draft stays with the Inspector.
- **Edit** (Command+E) opens a supported local text file for editing inside the lister. You can also click **Edit** in its preview. Use **Detach** to move the live draft into a separate editor window, or **Done** to return to the preview. For the configured external editor, use **Files > Open and edit > Edit in external editor**.

## Text, source code and unknown formats

Plain text, code, Markdown and HTML display as text; scripts do not run.
The panel previews the first 256 KiB of a long file; the separate viewer can
show up to 1 MiB. Neither can save a truncated preview over the original.

In the preview, choose **Edit**. For an unfamiliar format, **Try as text…**
opens it only if the complete file passes UTF-8 and binary-content checks.
The editor accepts writable local regular files up to 256 KiB, including any
UTF-8 byte-order mark and line endings. Read-only files, files with set-user-ID
or set-group-ID permissions, symbolic links, archive members, network entries
and files with mixed or classic CR endings cannot be edited here. Archive editing has a separate
[save-back workflow](archives.md#editing-an-archive-member).

The editor colors recognized code, markup and Markdown without changing the
file. Above 128 KiB or 4,096 color runs it uses plain text to keep editing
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

![Editor showing palette.py beside the file list](../../screenshots/source-editor.png)

*Use Detach to give the draft its own window. Done takes you back to the preview.*

If Listi detects a replacement or a change in the file’s contents before
writing, it refuses the save and keeps the edit open. Copy your edited text
somewhere safe before reopening the file.

Listi writes a private original-byte recovery file in the same
folder before changing the original node; the folder must permit creating it.
If restoration cannot be verified, the error gives its path. After an
interrupted save, look for a hidden file beginning with
`.Listi-text-recovery-` in that folder. Compare it with the source before
restoring anything. This is not a version history.

If another program already has the file open and writes to it while Listi
saves or rolls back a failed save, Listi may overwrite that program’s
changes.

## Photos, PDF and media

When converting an image on drop, choosing JPEG puts transparent pixels on a white background. Choose PNG instead to retain transparency when the PNG translator is available. Conversion writes a new file; it does not modify the original.

- **Photos:** open **Image…** for **Fit to window**, **Actual pixels (100%)**, **Zoom in** or **Zoom out**. Scroll over the image to zoom; drag it to pan. These controls do not crop or resize the original file.
- **Camera information:** for a JPEG with recognized EXIF tags, **Image… > Camera details…** can show the camera, lens, capture time and exposure settings. **Show GPS coordinates…** is a separate, explicit choice when location tags are present. The coordinates do not appear in ordinary camera details; no map or network lookup is used to interpret the tags.
- **Office add-on:** in source builds since the plugin split, PowerPoint, Excel and Word text needs the `listi_inspect` package, built by `make package`. Without it the preview says which package to install, and the file is not changed. Listi finds the package without a restart (select the file again) and refuses an add-on built for another plugin API version. The 6731 test package and earlier test builds that preview these files need no add-on.
- **PowerPoint (.pptx):** select a presentation to read text from its first slide. Use **Previous** and **Next** to move through the saved slide order. The read-only excerpt shows up to 64 KiB of text per slide, not slide layout, images, animations or speaker notes.
- **Excel (.xlsx):** select a workbook to see a read-only cell excerpt in workbook order. Each sheet heading is followed by rows of cell addresses and stored values. Numbers are shown without spreadsheet formatting; formula results are labeled as cached, never recalculated. The preview shows up to 16 worksheets, 8 nonempty rows per sheet, 6 cells per row and 192 UTF-8 bytes per cell. It does not load external links or run macros.
- **Word (.docx):** select a document to read a text excerpt of its body paragraphs (up to 64 KiB). This is not a rendered page or an editor. Formatting, pictures, headers and comments are not shown. Listi does not run macros or fetch document links.
- **PDF:** use **Previous** and **Next** to inspect individual pages. Pages are rendered by `pdftoppm`; in source builds after 6731 it is not installed with Listi, so run `pkgman install cmd:pdftoppm` if the preview asks for it.
- **E-books:** Inspector and selection Quick view display unprotected, reflowable EPUB books using HaikuPorts’ local MuPDF renderer (`mupdf_tools`, command `mutool`; in source builds after 6731, install it with `pkgman install mupdf_tools`). Use **Previous** and **Next** to read in spine order; the caption shows the current and last layout pages. These page numbers depend on the preview layout, not a printed edition. Text and supported images come from the book itself. Preview does not open a reader, fetch online resources, save a reading position, or change the book. DRM, interactive content and other e-book formats are not supported. The input limit is 64 MiB.
- **Audio or video:** To play a full local audio or video file in Listi, select it and choose [**View > Play from this folder…**](music-and-media.md#folder-player). Playback continues in panel order. For a sample of up to 15 seconds, choose **Play preview**; **Stop preview** ends it early. Both use installed Haiku codecs. **MediaPlayer** opens a local file in a separate player. Selecting a file alone does not start playback.

![The selected Earth photograph displayed next to its file list](../../screenshots/photo-quick-view.png)

*Browse the list to change the preview without opening each photograph in a separate application.*

![The first page of a Lunar atlas guide displayed in the right-hand Quick view](../../screenshots/pdf-preview.png)

*Read a PDF page beside the folder it belongs to.*
