# Create, browse and edit archives

[Workflow guide](index.md)

## Archive controls

- Favorite formats appear directly; others are grouped under **More formats**.
  Under **Change format…**, use **Format preferences…** to set a favorite, a default or **Ask for a format every time**. Choose a compression level per
  format where supported. Changing format updates the proposed extension.
  Open dialogs can save different preferences independently. If two dialogs choose
  different values for the same preference, the later dialog reports the conflict
  instead of overwriting the first choice.
- Choose an output folder and name. Extraction proposes a new “... extracted”
  folder rather than merging silently into an existing destination.
- AES-256 protection for supported ZIP/7z creation, with optional filename
  encryption for 7z. Before confirming a new 7z archive, Listi reopens the
  destination and lists its contents without prompting again. If this check
  fails or is cancelled, inspect the destination and retained recovery stage.
  Listing does not test every member's data.
- **Forget archive passwords:** explicitly clear the in-memory password cache
  and pending creation tokens; this does not delete decrypted working copies.
- **Resume archive edits**, **Save archive as**, **Open working folder** and **Start
  from current archive:** manage retained external-editor sessions. Decrypted
  working copies may remain on disk; read the recovery notes below.

![Create archive dialog with ZIP selected and an output path in Issue 01](../../screenshots/create-archive.png)

*Read the output path before creating the ZIP: the folder shown here is where the new archive will appear.*

## Archives

The 6466 test package requires libarchive ABI 13. Some formats also need additional libraries or engines. Listi can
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
- **Optional package for source builds after 0.38.2:** creating and editing
  Unix ar, ARJ, CAB, LHA and RAR5 archives needs the `listi_archive_extra`
  package, installed beside Listi. Browsing and extraction work without it.
  Listi finds it without a restart, and refuses an add-on built for another
  plugin API version. The 6731 test package and earlier releases include these
  writers and need no add-on.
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
- Writing single-volume RAR5 archives with Store (no compression) requires
  both `listi_archive_extra` and the p7zip RAR5 reader. Ordinary existing
  RAR5 files, including supported compressed members, can be edited if their
  metadata can be retained.
  Rebuilding may increase the file size. RAR4, encrypted or multipart RAR,
  recovery records and unsupported metadata are not writable.
- Remote, split and nested archives cannot be edited in place.

If a write to the new archive fails after its name is claimed, the new file may
be incomplete. Consult Job Details before opening or retrying it. The original
archive stays at its original path.

## Editing an archive member

Choose **Edit** on a supported regular member to open a private working copy.
Save in the external editor, then enter an unused sibling filename in Listi
and click **Save archive as**. Saving in the external editor never triggers
a write into the original archive. If the original changes, Listi refuses
to rebase the working copy silently.

Working copies and recovery records remain under
`~/config/settings/Listi_archive_edits/edit-*/`. **Decrypted contents are not
encrypted at rest.** Keeping a copy, closing or canceling does not remove it.
Use **Files > Archives > Resume archive edits** to resume a retained session.
After closing edit windows and preserving needed work, remove obsolete copies
manually. This is not write-back from arbitrary Open or Open With applications.
