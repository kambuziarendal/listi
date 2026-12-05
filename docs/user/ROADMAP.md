# Roadmap

Listi is a native Haiku file manager for people who work with a selection, a source and a destination. A single folder window should still be useful without configuring a workspace. The [feature tour](FEATURES.md) and [guide](guide/index.md) describe the application; the directions below are not a release schedule.

For delivered changes, see the [changelog](../../CHANGELOG.md). For unresolved safety boundaries, read [Known limits](KNOWN-LIMITS.md).

## Next file-management work

The next navigation increments are **Recently modified**, **filename search as you type**, and **linked panels**. See the [ordered implementation plan](../development/file-workflow-delivery.md) for scope, test cases, and later work; this is not a release announcement.

| Task | Available now | Possible next increment |
| --- | --- | --- |
| Convert plain text | The local text editor preserves the existing UTF-8 encoding and line endings when saving. Separate installed candidates also produced verified new files in Windows-1252, UTF-8 and UTF-16 with selected line endings; this is not a claim about the published package. | Qualify the integrated conversion flow and add CSV ↔ TSV as a separate case that preserves quoted fields. |
| Compare folders in one direction | Read-only missing rows for local folders, local ZIP or plain TAR, GitHub snapshots and positively validated FTP listings. Selected missing-file copies from eligible sources are a separate confirmed action; TAR is display-only. | Extend one safe adapter or copy case at a time, without automatic sync or deletion. |
| Tag a selection | Search can preview typed BFS attribute changes and report outcomes for individual results. | Reuse the preview for a selection made directly in a file panel. |
| Check a transfer | Local copy checks include known FAT32 size and filename limits. Local copy conflict previews can skip verified identical files or apply the chosen size or date rule. A preview does not reserve a name. | Add compatibility checks where the destination's actual rules are known. Never use size alone as proof of a partial or identical copy. |
| Review the outcome | Saved local copy/move, FTP download and local archive creation/extraction reports can be inspected without repeating the job. | Extend retained results to other job types without treating an uncertain outcome as permission to retry. |
| Review duplicates | Local files can be compared by verified SHA-256 contents, exact filename or byte length; cross-format acoustic matches are suggestions, not byte equality. | Extend read-only matching to additional columns or metadata. Do not infer that a file should be deleted. |
| Review file families (after beta) | Quick view steps through a selection in display order. Photo calendar groups images by known capture date or Unknown. | Start with RAW/JPEG/XMP companions. Show all names and let the user confirm or break the group before offering a copy. Grouping must not implicitly select companions for move, rename or deletion. |

Several earlier proposals already have a local implementation. The [workflow guide](guide/index.md) covers the selection summary, a collapsible folder README, Folder peek, Commander keys, image conversion on drop and a one-shot copy on the next mount of a verified BFS backup disk. The query builder accepts a limited English phrase for an editable BFS query; it is not a general natural-language search service. [BFS columns](guide/volumes-and-panels.md#bfs-columns-and-searchable-attributes) and searchable file comments use actual typed attributes, not a portable tag catalog.

## Field follow-up

- Recheck notices and pending decisions with Operations stacked and detached. Verify that the right window keeps focus and that the conflict choices remain legible in narrow windows. See [the physical field observations and retest criteria](../history/field-tests/2026-12-01/README.md#operations-focus-and-conflict-layout-after-the-9173-field-delivery).
- Keep the [physical FAT/USB limitation](KNOWN-LIMITS.md) separate from the improved clean-unmount and error-handling paths. Compare ordinary browsing and cancellation with Tracker using the same hardware and dataset; existing [refresh measurements](../history/release-qualification.md#folder-refresh-measurements-0380-development) are VM results.
- Evaluate a dedicated Tracker **Open in Listi** action separately from the package's existing Folder support, without changing the user's default application. See [the usability follow-up](../history/usability-review-0.38.0-23.md#what-happened-to-the-unchecked-items).

## Other directions

- **Document conversion (possible later):** “Convert here” could create a PDF copy of a DOCX or ODT file using an optional local converter. It would use the full document, not the text shown in Quick view, and leave both the source and existing destination files untouched. This is separate from plain-text conversion and is not scheduled.
- **Navigation and inspection:** extend Recent folders with optional history of selections or viewed files; explore linked navigation between two roots without creating missing folders. The current command palette already finds enabled actions, saved places, recent folders and working sets. One file can be inspected in read-only hex pages. Folder history already compares supported current and saved text or images without restoring them.
- **Repeated work:** Listi already imports line- or NUL-delimited path lists and can [send a selection to a chosen application](guide/file-actions.md#send-the-selection-to-a-chosen-application). Explore file-type bindings, saved rename templates, opt-in drop rules, checklists and macros. Replay must not bypass confirmations. A plugin API is a separate proposal.
- **Tags, protection and provenance:** explore a portable tag catalog for identical files across volumes, explicit provenance attributes for copies or downloads, and a Listi-only protection flag. Test offline volumes, changed contents, name reuse and rebuilding an index. Do not record credentials or private URL parameters. Additional metadata writers should first operate on new copies and be checked with independent readers.
- **Integrity and recovery:** SHA-256 manifests, SFV verification, split/combine, saved receipts and in-window file Undo are already separate workflows. Consider additional interoperable checksum formats when there is a concrete use case, background verification of stored hashes, a global dry run or cross-session file Undo. A hash mismatch is a reason to inspect, not proof of corruption.
- **Views and artwork:** Details and the local file board share the `Listi:Status` attribute. Consider additional groupings such as project or client, broader scopes for search, Git status, and optional folder icons from chosen artwork. Local album artwork and an explicit lookup for the chosen edition do not set a folder icon.
- **Desktop and sharing:** explore Tracker integrations, a Shelf drop-zone Replicant and translation support. Listi coexists with Tracker. Optional, reversible desktop replacement requires a separate compatibility study. Temporary folder sharing comes last: preview the files, issue a time-limited one-use download link and let the user stop sharing. Persistent cross-device sync would be a separate opt-in feature. Ordinary browsing should never start a server.

The [historical development milestone index](https://github.com/kambuziarendal/listi/blob/518d92b2cffa309938ef70015f3ab0cc351319dc/docs/ROADMAP.md#in-development) and the [planning notes as of 0.38.0-49](https://github.com/kambuziarendal/listi/blob/ada74ccb370fadbfc55fda6c62e0dcb18f561af7/docs/ROADMAP.md) preserve earlier proposals and branch-level evidence; they are not release records for this candidate.
