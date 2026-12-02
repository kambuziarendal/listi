# Roadmap

Listi is a native Haiku file manager for people who work with selections and a source and destination. A single folder window should still be useful without configuring a workspace. See the [feature tour](FEATURES.md) for what works today and the [changelog](../CHANGELOG.md) for what shipped. The directions below are not a release schedule.

## In the 0.38.1-1 alpha

The [0.38.1-1 public alpha](https://github.com/kambuziarendal/listi/releases/tag/v0.38.1-1) includes the workflows below. The [tested milestone index](https://github.com/kambuziarendal/listi/blob/docs/reviewed-roadmap-5415/docs/ROADMAP.md#in-development) links each published working branch to its guide and regression tests. It is separate from a beta release.

- **Local music and spoken audio.** Folder playback: an optional, detachable audio/video player for visible files in a local pane, independent of Album, M3U export and spoken bookmarks. This branch reads music tags without BFS attributes; AcoustID/MusicBrainz recognition is an explicit action, not a side effect of browsing. [Audiobooks and podcasts](SPOKEN.md) use local files and keep playback progress outside the media files.
- **Explicit media folder labels.** [Label an audio-only or video-only local BFS folder](GUIDE.md#label-a-local-media-folder) from Files. General Video, Movies and Series are separate choices. Local filename hints can be dismissed or turned off; browsing never assigns a label or starts an organizer. This is separate from player and library format support.
- **E-books.** The Ebook folder label is for EPUB reading; Audiobook is a distinct listening label. Inspector and Quick view render EPUB pages locally with Previous and Next.
- **Subtitles.** [Download subtitles](GUIDE.md#organize-media) retrieves a chosen caption track from Wikimedia Commons or Internet Archive; it does not open a search engine. Local SRT, VTT and ASS files work independently of both services.
- **Shortcut hints.** In Settings → Workflow, optionally show a command's keyboard shortcut briefly after using the mouse. The hint does not take focus. New and upgraded installations leave it off unless it was enabled.
- **Upload to servers.** The two-pane Copy workflow supports local regular files to FTP and implicit FTPS under server-assigned names. For an exact name, use SFTP on a server that supports non-replacing publication. See [network locations](GUIDE.md#network-locations) for the limits.

### Next file-management work

1. **Interrupted copies:** compare each named outcome with the files actually delivered and the originals retained. An explicit retry must not replace an unrelated file.
2. **One-way folder comparison:** extend one supported archive or server case at a time. A missing name is never an instruction to delete anything.
3. **Batch BFS attributes:** [Search already previews and applies typed values](GUIDE.md#filtering-and-search), with an outcome for each result. The next useful step is to reuse that preview for a selection made directly in a file panel.

## Build and test during alpha

There is no locked beta candidate. We build features in small increments, test them on Haiku, and merge alpha-ready changes. A public alpha is an installable package qualified from one exact build. The [development milestone index](https://github.com/kambuziarendal/listi/blob/docs/reviewed-roadmap-5415/docs/ROADMAP.md#in-development) distinguishes tested work from proposals. A broader stress and regression pass comes when we choose a future beta cutoff, not before each development increment.

## Trustworthy file operations

- **Ordinary local rename: verified on Haiku R1/beta6 (BFS, QEMU).** A file or populated folder can be renamed through the normal UI. Native tests also checked that contents and BFS attributes survive and that an occupied name is refused without offering Replace. We accept [Haiku’s check-then-rename race](GUIDE.md#rename-one-file-or-folder) for a single local rename, not for batch operations.
- **Interrupt a transfer without losing track of the originals.** Keep the browser usable when a device stops responding. Distinguish a cancellation request from a stopped write, report files already delivered, and leave enough information to inspect both sides before retrying. A physical FAT USB disconnect during a write has caused a kernel panic. Do not repeat that test. See the [USB incident record](VERIFICATION.md#physical-usb-disconnect-during-copy).
- **Check metadata as well as file bytes.** Exercise moves between archives, filesystems and server folders that represent names, ownership, attributes or timestamps differently. If the destination cannot preserve required information, retain the source and explain what happened.
- **Measure browsing under load.** Compare navigation and cancellation with Tracker on the same Haiku hardware, and measure trees of small files separately from large copies. The existing [folder refresh measurements](VERIFICATION.md#folder-refresh-measurements-0380-development) are from a VM, not a hardware comparison.
- **Publish test evidence with each alpha.** See [revision 51 and its limits](VERIFICATION.md#0380-51-public-alpha). Keep portable checks, native Haiku tests and installed-package tests distinct. Record which package, hardware or VM and filesystem were actually exercised; do not infer support for a different server or device. See [qualification gates](CI.md).

## Current limits in the packaged alpha

- **Bulk rename beyond regular files:** [Apply and Undo for ordinary local files](GUIDE.md#bulk-rename) must not be generalized to directories or special entries by replacing a reserved destination with a blind rename. Support additional entry types only where publication and recovery can preserve unrelated entries.
- **FTP and FTPS replacement or rename:** The upload path asks the server to create a new file with STOU; it does not rename a staged file over a chosen name. [RFC 959 §4.1.3](https://www.rfc-editor.org/rfc/rfc959#section-4.1.3) defines RNFR/RNTO without a no-overwrite option.

## Selected feature priorities

These are product priorities, not new conditions for public beta. The first prototype is the file board; the first deliverable on the music branch is album view with playlist export.

**Before and after a copy.** Among the new proposals, these two improvements take priority over additional views:

1. **Before:** if a check finds a problem, show a short count and let the user inspect the affected files and reasons. Reuse the FAT32 and filename checks. Do not scan remote trees while the user is selecting files. A different size does not prove a partial copy, and a preview does not reserve a destination name.
2. **After:** use the existing job reports to answer “Which files arrived?” Distinguish confirmed copies, skipped entries, failures and outcomes that could not be confirmed. Keep names, paths and diagnostics available on demand rather than showing a second log by default. Offer Undo only for a specific operation that can still be safely reversed.

**File board.** In one local BFS folder, show files as cards under Draft, In review and Done. Drag a card to change its status attribute, not its path. Reopening the folder should show the card in its new column at the same file location. Try this before expanding to Shelf collections, search results or grouping by another attribute such as project or client.

On this branch, [Details and the file board](GUIDE.md#file-board) use the same `Listi:Status` attribute. An ordinary click selects; the context menu changes the status of one writable local BFS file.

**Music, in delivery order:**

1. **Album view and M3U8 export.** Start offline with local tags and accepted recognition results. Show cover art when available, artist, album, year and known playing time. Group by disc, sort by track number and distinguish FLAC from MP3. Export just the selected tracks in displayed order; the playlist should open in a player without changing the audio files.
2. **BFS attributes and names from tags.** Keep accepted matches private to Listi by default. Offer an explicit action to write selected fields as BFS attributes for Tracker without rewriting embedded tags. Separately, reuse the bulk-rename preview for templates such as `{track} - {title}`, preserving extensions and identifying collisions before applying.
3. **Album health and artwork.** Show gaps in local numbering, inconsistent album-artist names and absent artwork. Report a track as missing from a release only against the chosen edition's track list. Prefer local artwork; offer a Cover Art Archive lookup for that edition. Show the cover in album view and Folder Peek; setting a folder icon is a separate choice.
4. **Find likely recordings across formats.** Compare acoustic fingerprints when available or calculate them on request. Label FLAC/MP3 matches as possible recordings of the same performance, not byte-identical duplicates or candidates for automatic deletion.

**Browse a selection in Quick view.** Choose **View → Browse selection in Quick view…** to step through only the selected files in displayed order. Escape returns to the same focus, scroll position and selection. Space remains a selection key. File-family operations are a separate increment.

**Photos and related files, in order:**

1. **Photo calendar.** Browse by EXIF capture day, month or year. Keep unknown capture dates in a separate group rather than substituting file modification time.
2. **File families, starting with RAW/JPEG pairs (after beta).** Show RAW, JPEG and XMP companions as a collapsible group. Reveal every member and let the user confirm or break the association. Extend later to video/subtitles, SVG/PNG exports and audio/CUE/artwork. Offer copying the group explicitly. Grouping alone does not select companions for move, rename or deletion; any family operation must show the filenames first and report partial results.

**Copy feedback.** On this branch, a [Workflow setting](GUIDE.md#panels-and-jobs) plays the Haiku system sound once when every item in a copy job is confirmed. It is off by default; partial, cancelled and skipped copies stay silent. For local copies with a known destination, **Operations > Details** displays measured transfer rates for the selected job and names its destination. This is separate from the existing per-volume time estimate shown before copying. The measurements do not identify a bottleneck. Failure sounds and per-destination throttling are separate ideas.

**Temporary folder sharing comes last.** Let the user explicitly share a folder for download on the local network. Preview what is included, offer a time-limited one-use link and let the user stop sharing. Ordinary browsing never starts a server.

## Ideas for later increments

For the existing folder and selection workflows, the first two ideas remain the priorities for discussion. None of these is a commitment for the beta.

| Task | Available today | Possible next step |
| --- | --- | --- |
| Bring one folder up to date from another | Download selected missing GitHub or FTP files to a local target after SHA-256 verification; compare by size or SHA-256; copy selected missing files in either local direction or from an open ZIP to a local folder after revalidation | Extend adapter coverage without inferring deletion from a missing name. |
| Tag a set of search results | Inspect typed BFS attributes, edit supported values and save live queries | Preview old and new attribute values across selected results before applying a batch edit. |
| Pick up a project where you left it | Working sets restore windows, layouts, tabs, surviving selections, local sort fields and directions, and optional CLI starting folders | Opening a set does not launch a shell or replay commands or jobs. |
| Follow up on a failed job | Reopen local copy/move, FTP download, local archive extraction and creation reports in Operations > Details > Saved copies. Extraction distinguishes privately staged members from a confirmed published folder, including cancellation and uncertain publication. Creation distinguishes private staging, a reserved output and confirmed publication without attesting archive members. Local moves record selected source/destination outcomes, including partial cleanup and recoverable Trash. FTP, move and archive history are offline and never retry authority; a local copy report can explicitly retry one verified failed regular file to a still-unused name | Extend retained results to other job types without treating an uncertain outcome as permission to retry. |
| See what changed since a saved version | Browse the folder timeline and restore a new copy | Compare current and saved text or images side by side without modifying either. |
| Reach an action without searching menus | Use the active panel's menus, buttons and shortcuts | Find actions, folders and working sets in one keyboard palette. |
| Review duplicate files | Review local regular files by verified SHA-256 contents, exact filename or byte length across chosen folders; name and size matches do not compare contents | Extend read-only matching to further columns or metadata, without treating matches as permission to delete. |

## Further feature work

These are proposed increments, not beta requirements. Start each increment by checking the current implementation and guide: extend the existing comparison, search-result panel, Shelf, Inspector and job queue rather than creating a second version. Ship and verify each tool independently.

1. **Checksums, then split and combine.** Start with SHA-256 manifest creation and verification using the existing hash implementation. Distinguish a mismatch from a missing or unreadable file; cross-check with an independent utility. Add CRC32 for interoperability and evaluate BLAKE3 against a real format or performance need. For splitting, record part order, size and hashes. Reassemble to a new file only. Test missing, reordered and changed parts, an occupied output name and cancellation; check the reconstructed bytes against the original.
2. **Conflict rules.** Extend per-file decisions with a preview for newer, larger, smaller and verified identical files. Start with skip and keep-both, not unattended replacement. Unknown times, changed identities and unavailable hashes must not count as matches. Do not enable replace unless the destination can enforce the condition at publication.
3. **Command output as a panel.** Reuse the search-result file list. Import paths relative to an explicit working folder, support NUL-separated output for names containing newlines, and report missing entries or an incomplete command. Verify that a path is treated as data, selection follows visible order and a stale entry cannot target a replacement. Shelf remains the place to retain references.
4. **Small inspection and navigation tools.** Add a read-only hex view selectable regardless of extension, with bounded reads on large files. Files > Properties now shows a per-entry logical-byte breakdown with partial totals, hard-link attribution and mounted-volume exclusions (see the [guide](GUIDE.md)). Find files (window and Smiðja panel) now offers optional, bounded, clearable search history. Extend Recent folders and pane navigation with optional history of selections and viewed files; exercise retention and missing paths.
5. **User actions before plugins.** Start with “send selection to program” using an argument vector; preview the exact selection. Then bind saved actions to buttons, shortcuts and file types and expose them in the planned keyboard palette. The private review build adds [indexed file selections through Haiku’s native scripting suite](GUIDE.md#read-a-file-selection-with-haiku-hey). Macro recording/playback and a plugin API are separate proposals. Replay must not bypass confirmations.
6. **Names and metadata.** Extend the existing bulk-rename preview with editable names as text, per-file diffs, templates and EXIF capture-date placeholders. Single-file Rename and batch prefix/suffix rules now support optional `{exifdate}` for each JPEG’s DateTimeOriginal. The optional `{mtime}` placeholder now uses each regular local file's modification date in the batch preview and in confirmed single-file Rename. Local New folder now suggests the first unused numbered name and creates only the confirmed name, exclusively. Extend batch rename to additional entry types only under the filesystem guarantees above. Start metadata writing with the planned typed BFS batch preview; evaluate EXIF, audio tags and PDF metadata one format at a time, initially on new copies. Verify with independent readers; mirroring to BFS is explicit, not an implicit second write.
7. **Matching, portable tags and sync.** Extend duplicate review with selectable column or metadata matching, distinguishing “same value” from verified equal content. Prototype an optional local hash-indexed tag catalog across volumes; test changed content, identical copies, offline volumes and a rebuild before treating it as durable. Start synchronization with the local one-way comparison plan above. Add ZIP and remote adapters independently, with preview, source revalidation and no inferred deletions. Test interrupted publication and retries; a read-only protocol remains read-only.

## Prepared for a later version

- **Selection summary:** The status bar shows the selected count, known file bytes and the range of modification dates. Unknown sizes and dates stay explicit. See the [guide](GUIDE.md).

## Possible future features

These suggestions have not been researched or scheduled. None adds a requirement for beta.

- **Natural-language BFS queries:** Find files → Query builder now interprets a limited local English phrase such as “images from last year over 5 MB”, with editable MIME family, threshold, modification dates and a read-only BFS preview.
- **File archaeology:** Folder Properties now groups logical bytes by modification age in Show breakdown. Last-opened dates remain a separate idea, only where reliable. An unknown access date is not evidence that a file is unused.
- **File comments:** Files > Properties now reads and edits the searchable `Media:Comment` attribute on regular BFS files. Tracker can show it as an image column. Listi preserves it on BFS copies; FAT copies omit it after confirmation.
- **Folder peek:** Available in the browser: select a local folder and choose View > Peek inside folder… (or hold F3 over it with Commander enabled) to preview its immediate entries without changing the selection, scroll position or keyboard focus.
- **Cross-session Undo:** The private review build targets [ten in-window Undo/Redo steps](GUIDE.md#undo-and-redo-file-actions) for eligible local file operations. Persisting that history after closing a window or restarting Listi is a separate idea.
- **Dry-run mode:** Explore a global switch that shows what each action would do in a readable log without changing files.
- **Find similar files:** Listi → Find similar files opens an editable draft from one local file’s stored MIME type, byte size and modification day. Artist-specific criteria remain a possible extension.
- **File provenance:** Optionally record a copy or download source and job identifier in searchable BFS attributes. Omit credentials and private URL parameters.
- **Copy receipts:** Operations → Details → Save copy receipt exports a portable SHA-256 manifest for verified regular files delivered to a local folder, including successful entries of a partial job.
- **Background integrity checks:** Explore using the Deskbar helper to compare file contents with saved SHA-256 values when modification times appear unchanged. Report a mismatch for inspection, not as proof of corruption.
- **Removable disk status:** Distinguish “copy finished” from “safe to unplug.” Show the latter only after the system confirms a successful unmount, never just because Listi's job has ended.
- **Per-disk time estimates:** Before a local panel Copy, Listi shows a rough duration based on known selected bytes and the last measured copy to that mounted volume. Unknown sizes and volumes with no history are identified. See [the guide](GUIDE.md) for the sampling and remount limits.
- **Ghost rows in folder comparison:** Implemented for completed local-to-local, local ZIP-to-folder, GitHub-to-local and positively validated FTP-to-local comparisons with the destination in either panel. The destination panel shows subdued, non-actionable “Missing here” rows for absent children while browsing the compared folders. ZIP labels are withdrawn when the archive revision is lost. GitHub labels are a checked tree snapshot, not a live view; account changes and observed loss of access or revision invalidate them. FTP labels carry the comparison time and require consistent typed MLSD listings; local browsing never queries the FTP source.
- **Pre-copy compatibility check:** Local Copy checks a confirmed FAT32 destination for regular files at or above 4 GiB, incoming names that differ only by ASCII case in the same target folder, and known names Haiku's FAT driver rejects, before writing. This includes nested entries; the [guide](GUIDE.md) specifies which punctuation, controls, dot names, reserved short names and driver-specific UTF-8 conversions are checked. Other filesystem or share rules and additional provable name conversions remain open. Use the actual volume or share rules where known; a clean check cannot reserve a name.
- **Protected files and folders:** Store an optional protection flag in a BFS attribute. Ask for extra confirmation before Listi moves or deletes a marked entry. The flag is a Listi safeguard, not a filesystem permission.
- **Deferred jobs:** Files can queue a one-shot regular-file copy to a verified BFS backup disk on its next mount. Operations provides cancellation and a result; see [the guide](GUIDE.md) for supported disk identities and restart behavior.
- **Column presets by file type:** Local Details offers optional Artist, Album and Track columns in music folders, or Sender, Subject and Date in mail folders. Both suggestions use stored MIME types and preserve manual columns; see [the guide](GUIDE.md#bfs-columns-and-searchable-attributes).
- **README in the folder header:** Available in local file panels. A short, collapsible plain-text excerpt from README.md or README.txt appears above the list when there is a readable note.
- **Batch conversion with the Translation Kit:** Local “Convert here” drops offer the installed output formats shared by the selected images. Each source and proposed output is shown before submitting the batch.
- **Commander keyboard layout:** Available under Settings > Workflow. Opt in to F5 for copy, F6 for move, F7 for a new folder and F8 for Move to Trash. The focused terminal keeps its function keys.

## Other directions

- **Navigate and organise:** link two roots by relative path without creating missing folders; find a previously visited folder by typing part of its path; explore explicit checklists and broader bulk-rename patterns.
- **Customise repeated work:** try an action that sends the selection to a chosen application, saved rename templates and opt-in drop rules with a preview. Keep ordinary browsing useful without them.
- **Integrate with Haiku:** investigate Tracker add-ons, a Shelf drop-zone Replicant and translation support. Listi coexists with Tracker. Optional, reversible desktop replacement would be a last milestone after a separate compatibility study, not a current release target.
- **Inspect and share:** explore labels, optional Git status and more search scopes. A temporary local download for selected files or a persistent cross-device folder sync would be separate, opt-in workflows, not side effects of browsing.
- **Extend archives and servers:** [Public GitHub repositories](GUIDE.md#browse-a-public-github-repository) can be browsed anonymously on their default branch, with exclusive single-file copies to local folders. [Optional private access](GUIDE.md#optional-access-to-private-github-repositories) uses a configured GitHub App device flow or a fine-grained read token in memory. Evaluate additional writable formats, metadata fidelity and interrupted transfers on more server implementations. A format that can be listed is not necessarily safe to edit.

The [detailed planning notes as of 0.38.0-49](https://github.com/kambuziarendal/listi/blob/ada74ccb370fadbfc55fda6c62e0dcb18f561af7/docs/ROADMAP.md) preserve earlier proposals, rationale and design constraints.

**Local media organization.** Preview BFS file groups without moving anything,
or explicitly collect unambiguous movies, episodes, subtitles and tagged MP3s.
See [Organize media](GUIDE.md#organize-media). Folder classification remains separate.
