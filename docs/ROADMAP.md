# Roadmap

Listi is a native Haiku file manager for people who work with selections and a source and destination. A single folder window should still be useful without configuring a workspace. See the [feature tour](FEATURES.md) for what works today and the [changelog](../CHANGELOG.md) for what shipped. The directions below are not a release schedule.

## Before beta: trustworthy file operations

- **Ordinary local rename: verified on Haiku R1/beta6 (BFS, QEMU).** A file or populated folder can be renamed through the normal UI. Native tests also checked that contents and BFS attributes survive and that an occupied name is refused without offering Replace. We accept [Haiku’s check-then-rename race](GUIDE.md#rename-one-file-or-folder) for a single local rename, not for batch operations.
- **Interrupt a transfer without losing track of the originals.** Keep the browser usable when a device stops responding. Distinguish a cancellation request from a stopped write, report files already delivered, and leave enough information to inspect both sides before retrying. A physical FAT USB disconnect during a write has caused a kernel panic. Do not repeat that test. See the [USB incident record](VERIFICATION.md#physical-usb-disconnect-during-copy).
- **Check metadata as well as file bytes.** Exercise moves between archives, filesystems and server folders that represent names, ownership, attributes or timestamps differently. If the destination cannot preserve required information, retain the source and explain what happened.
- **Measure browsing under load.** Compare navigation and cancellation with Tracker on the same Haiku hardware, and measure trees of small files separately from large copies. The existing [folder refresh measurements](VERIFICATION.md#folder-refresh-measurements-0380-development) are from a VM, not a hardware comparison.
- **Closed BFS package qualified.** See the [tested artifact and its limits](VERIFICATION.md#closed-bfs-test-candidate). Public beta remains on hold pending the physical FAT/USB issue. For subsequent candidates: Keep portable checks, native Haiku tests and installed-package tests distinct. Record which package, hardware or VM and filesystem were actually exercised; do not infer support for a different server or device. See [qualification gates](CI.md).

## Operations withheld in beta

- **Bulk rename on Haiku:** Keep the preview; applying or undoing a batch is unavailable, even as an opt-in. The old worker had a separate failure mode without a competing rename: it had to append and flush recovery intent before each forward and rollback step. If the journal stops accepting writes after the first rename, rollback can fail before attempting to restore that name, leaving a partially renamed group for manual review. A warning about concurrent renames does not cover this outcome. Separately, an exclusive create reserves only the initial entry; another writer can replace that entry before the later rename. Temporary names for cycles do not remove this race. Qualify interruption and recovery, and verify on each supported filesystem that a competing file survives both forward renames and rollback. Check BFS attributes, indexes and node-monitor notifications before enabling writes.
- **FTP and FTPS writes:** Keep these connections read-only. [RFC 959 §4.1.3](https://www.rfc-editor.org/rfc/rfc959#section-4.1.3) defines RNFR/RNTO without a no-overwrite option. Revisit uploads only for adapters with a documented conditional publication operation, tested with concurrent writers.

## Candidates after beta 1

The first two ideas are the priorities for discussion. None of these is a commitment for the beta.

| Task | Available today | Possible next step |
| --- | --- | --- |
| Bring one folder up to date from another | Download selected missing GitHub or FTP files to a local target after SHA-256 verification; compare by size or SHA-256; copy selected missing files in either local direction or from an open ZIP to a local folder after revalidation | Extend adapter coverage without inferring deletion from a missing name. |
| Tag a set of search results | Inspect typed BFS attributes, edit supported values and save live queries | Preview old and new attribute values across selected results before applying a batch edit. |
| Pick up a project where you left it | Working sets restore windows, layouts, tabs, surviving selections, local sort fields and directions, and optional CLI starting folders | Opening a set does not launch a shell or replay commands or jobs. |
| Follow up on a failed job | Reopen local copy, FTP download, local archive extraction and creation reports in Operations > Details > Saved copies. Extraction distinguishes privately staged members from a confirmed published folder, including cancellation and uncertain publication. Creation distinguishes private staging, a reserved output and confirmed publication without attesting archive members. FTP and archive history are offline and never retry authority; a local copy report can explicitly retry one verified failed regular file to a still-unused name | Extend retained results to other job types without treating an uncertain outcome as permission to retry. |
| See what changed since a saved version | Browse the folder timeline and restore a new copy | Compare current and saved text or images side by side without modifying either. |
| Reach an action without searching menus | Use the active panel's menus, buttons and shortcuts | Find actions, folders and working sets in one keyboard palette. |
| Review duplicate files | Compare folder contents; the Duplicate command makes a copy | Group files in chosen locations by size, verify their contents, then show candidates with their metadata. Review is not permission to delete. |

## Post-beta feature plan

These are proposed increments, not beta requirements. Start each increment by checking the current implementation and guide: extend the existing comparison, search-result panel, Shelf, Inspector and job queue rather than creating a second version. Ship and verify each tool independently.

1. **Checksums, then split and combine.** Start with SHA-256 manifest creation and verification using the existing hash implementation. Distinguish a mismatch from a missing or unreadable file; cross-check with an independent utility. Add CRC32 for interoperability and evaluate BLAKE3 against a real format or performance need. For splitting, record part order, size and hashes. Reassemble to a new file only. Test missing, reordered and changed parts, an occupied output name and cancellation; check the reconstructed bytes against the original.
2. **Conflict rules.** Extend per-file decisions with a preview for newer, larger, smaller and verified identical files. Start with skip and keep-both, not unattended replacement. Unknown times, changed identities and unavailable hashes must not count as matches. Do not enable replace unless the destination can enforce the condition at publication.
3. **Command output as a panel.** Reuse the search-result file list. Import paths relative to an explicit working folder, support NUL-separated output for names containing newlines, and report missing entries or an incomplete command. Verify that a path is treated as data, selection follows visible order and a stale entry cannot target a replacement. Shelf remains the place to retain references.
4. **Small inspection and navigation tools.** Add a read-only hex view selectable regardless of extension, with bounded reads on large files. Files > Properties now shows a per-entry logical-byte breakdown with partial totals, hard-link attribution and mounted-volume exclusions (see the [guide](GUIDE.md)). Find files (window and Smiðja panel) now offers optional, bounded, clearable search history. Extend Recent folders and pane navigation with optional history of selections and viewed files; exercise retention and missing paths.
5. **User actions before plugins.** Start with “send selection to program” using an argument vector; preview the exact selection. Then bind saved actions to buttons, shortcuts and file types and expose them in the planned keyboard palette. Prototype Haiku BMessage scripting with one documented command before deciding whether external control, macro recording/playback or a plugin API merits long-term compatibility. Replay must not bypass confirmations.
6. **Names and metadata.** Extend the existing bulk-rename preview with editable names as text, per-file diffs, templates and EXIF capture-date placeholders. Single-file Rename and the read-only batch prefix/suffix preview now support optional `{exifdate}` for each JPEG’s DateTimeOriginal. The optional `{mtime}` placeholder now uses each regular local file's modification date in the batch preview and in confirmed single-file Rename. Local New folder now suggests the first unused numbered name and creates only the confirmed name, exclusively. Applying batch renames stays gated by the filesystem guarantees above, including cycles and rollback. Start metadata writing with the planned typed BFS batch preview; evaluate EXIF, audio tags and PDF metadata one format at a time, initially on new copies. Verify with independent readers; mirroring to BFS is explicit, not an implicit second write.
7. **Matching, portable tags and sync.** Extend duplicate review with selectable column or metadata matching, distinguishing “same value” from verified equal content. Prototype an optional local hash-indexed tag catalog across volumes; test changed content, identical copies, offline volumes and a rebuild before treating it as durable. Start synchronization with the local one-way comparison plan above. Add ZIP and remote adapters independently, with preview, source revalidation and no inferred deletions. Test interrupted publication and retries; a read-only protocol remains read-only.

## Prepared for a later version

- **Selection summary:** The status bar shows the selected count, known file bytes and the range of modification dates. Unknown sizes and dates stay explicit. See the [guide](GUIDE.md).

## Possible future features

These suggestions have not been researched or scheduled. None adds a requirement for beta.

- **Natural-language BFS queries:** Find files → Query builder now interprets a limited local English phrase such as “images from last year over 5 MB”, with editable MIME family, threshold, modification dates and a read-only BFS preview.
- **File archaeology:** Folder Properties now groups logical bytes by modification age in Show breakdown. Last-opened dates remain a separate idea, only where reliable. An unknown access date is not evidence that a file is unused.
- **File comments:** Files > Properties now reads and edits the searchable `Media:Comment` attribute on regular BFS files. Tracker can show it as an image column. Listi preserves it on BFS copies; FAT copies omit it after confirmation.
- **Folder peek:** Available in the browser: hold F3 over a local folder to preview its immediate entries without changing the selection, scroll position or keyboard focus.
- **Undo journal:** Record moves and renames. Offer reversal only when the original operation can still be safely undone without overwriting another entry.
- **Dry-run mode:** Explore a global switch that shows what each action would do in a readable log without changing files.
- **Optional sounds:** Use Haiku system sounds for events such as a long copy finishing or a job failing, rather than playing a sound for each file.
- **Find similar files:** Listi → Find similar files opens an editable draft from one local file’s stored MIME type, byte size and modification day. Artist-specific criteria remain a possible extension.
- **File provenance:** Optionally record a copy or download source and job identifier in searchable BFS attributes. Omit credentials and private URL parameters.
- **Copy receipts:** Operations → Details → Save copy receipt exports a portable SHA-256 manifest for verified regular files delivered to a local folder, including successful entries of a partial job.
- **Background integrity checks:** Explore using the Deskbar helper to compare file contents with saved SHA-256 values when modification times appear unchanged. Report a mismatch for inspection, not as proof of corruption.
- **Removable disk status:** Distinguish “copy finished” from “safe to unplug.” Show the latter only after the system confirms a successful unmount, never just because Listi's job has ended.
- **Per-disk time estimates:** Use observed transfer speeds for each destination disk to estimate duration before a copy. Distinguish a rough estimate from a disk with no history.
- **RAW and JPEG pairs:** Let photographers treat a matching pair as one entry for copy, move or deletion, or split it. Show both filenames before acting and report partial completion.
- **Shortcut hints:** After a mouse action, briefly show its keyboard shortcut without moving focus.
- **Ghost rows in folder comparison:** Implemented for completed local-to-local, local ZIP-to-folder, GitHub-to-local and positively validated FTP-to-local comparisons with the destination in either panel. The destination panel shows subdued, non-actionable “Missing here” rows for absent children while browsing the compared folders. ZIP labels are withdrawn when the archive revision is lost. GitHub labels are a checked tree snapshot, not a live view; account changes and observed loss of access or revision invalidate them. FTP labels carry the comparison time and require consistent typed MLSD listings; local browsing never queries the FTP source.
- **Pre-copy compatibility check:** List known problems before writing anything: files at or above 4 GiB on FAT32, names the destination rejects, and names that collide under its case rules. Use the actual volume or share rules where known; a clean preview cannot reserve a name.
- **Protected files and folders:** Store an optional protection flag in a BFS attribute. Ask for extra confirmation before Listi moves or deletes a marked entry. The flag is a Listi safeguard, not a filesystem permission.
- **Deferred jobs:** Queue a copy for when a chosen backup disk reconnects. Recognise the intended volume rather than its label alone, recheck the source and destination, and notify the user of the outcome.
- **Column presets by file type:** Suggest music columns (artist, album, track) or mail columns (sender, subject, date) based on folder contents. Keep an explicit user layout in preference to the preset.
- **README in the folder header:** Available in local file panels. A short, collapsible plain-text excerpt from README.md or README.txt appears above the list when there is a readable note.
- **Batch conversion with the Translation Kit:** Extend “Convert here” with a choice of output formats supported by installed translators for the selected inputs. Preview the results before converting multiple files.
- **Commander keyboard layout:** Available under Settings > Workflow. Opt in to F5 for copy, F6 for move, F7 for a new folder and F8 for Move to Trash. The focused terminal keeps its function keys.

## Other directions

- **Navigate and organise:** link two roots by relative path without creating missing folders; find a previously visited folder by typing part of its path; explore explicit checklists and broader bulk-rename patterns.
- **Customise repeated work:** try an action that sends the selection to a chosen application, saved rename templates and opt-in drop rules with a preview. Keep ordinary browsing useful without them.
- **Integrate with Haiku:** investigate Tracker add-ons, a Shelf drop-zone Replicant and translation support. Listi should coexist with Tracker; replacing it would need a separate compatibility study.
- **Inspect and share:** explore labels, optional Git status and more search scopes. A temporary local download for selected files or a persistent cross-device folder sync would be separate, opt-in workflows, not side effects of browsing.
- **Extend archives and servers:** [Public GitHub repositories](GUIDE.md#browse-a-public-github-repository) can be browsed anonymously on their default branch, with exclusive single-file copies to local folders. [Optional private access](GUIDE.md#optional-access-to-private-github-repositories) uses a configured GitHub App device flow or a fine-grained read token in memory. Evaluate additional writable formats, metadata fidelity and interrupted transfers on more server implementations. A format that can be listed is not necessarily safe to edit.

The [detailed planning notes as of 0.38.0-49](https://github.com/kambuziarendal/listi/blob/ada74ccb370fadbfc55fda6c62e0dcb18f561af7/docs/ROADMAP.md) preserve earlier proposals, rationale and design constraints.
