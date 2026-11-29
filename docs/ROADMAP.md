# Roadmap

Listi is a native Haiku file manager for people who work with selections and a source and destination. A single folder window should still be useful without configuring a workspace. See the [feature tour](FEATURES.md) for what works today and the [changelog](../CHANGELOG.md) for what shipped. The directions below are not a release schedule.

## Before beta: trustworthy file operations

- **Interrupt a transfer without losing track of the originals.** Keep the browser usable when a device stops responding. Distinguish a cancellation request from a stopped write, report files already delivered, and leave enough information to inspect both sides before retrying. A physical FAT USB disconnect during a write has caused a kernel panic. Do not repeat that test. See the [USB incident record](VERIFICATION.md#physical-usb-disconnect-during-copy).
- **Check metadata as well as file bytes.** Exercise moves between archives, filesystems and server folders that represent names, ownership, attributes or timestamps differently. If the destination cannot preserve required information, retain the source and explain what happened.
- **Measure browsing under load.** Compare navigation and cancellation with Tracker on the same Haiku hardware, and measure trees of small files separately from large copies. The existing [folder refresh measurements](VERIFICATION.md#folder-refresh-measurements-0380-development) are from a VM, not a hardware comparison.
- **Qualify what users install.** Keep portable checks, native Haiku tests and installed-package tests distinct. Record which package, hardware or VM and filesystem were actually exercised; do not infer support for a different server or device. See [qualification gates](CI.md).

## Operations withheld in beta

- **Local rename on Haiku:** Single rename is unavailable: a preflight lookup cannot bind a replacement to the entry the user saw, or reserve an unused name through the rename syscall. Re-enable it only with an enforceable destination guarantee.
- **Bulk rename on Haiku:** Keep the preview, but do not apply or undo a batch. An exclusive create reserves only the initial directory entry; another writer can replace that entry before the later rename. Temporary names for cycles do not remove this race. Decide whether to support only filesystems with an atomic no-replace operation or keep the feature preview-only. Before enabling writes, verify on each supported filesystem that a competing file survives both forward renames and rollback, and check BFS attributes, indexes and node-monitor notifications.
- **FTP and FTPS writes:** Keep these connections read-only. [RFC 959 §4.1.3](https://www.rfc-editor.org/rfc/rfc959#section-4.1.3) defines RNFR/RNTO without a no-overwrite option. Revisit uploads only for adapters with a documented conditional publication operation, tested with concurrent writers.

## Candidates after beta 1

The first two ideas are the priorities for discussion. None of these is a commitment for the beta.

| Task | Available today | Possible next step |
| --- | --- | --- |
| Bring one folder up to date from another | Compare two folders by size or SHA-256 without changing either | Preview a one-way copy plan, choose entries and recheck them before copying. A missing name alone must never authorize deletion. |
| Tag a set of search results | Inspect typed BFS attributes, edit supported values and save live queries | Preview old and new attribute values across selected results before applying a batch edit. |
| Pick up a project where you left it | Working sets reopen saved windows, layouts and folder tabs | Restore finer details such as selection, sort order and a shell's starting folder without replaying commands or jobs. |
| Follow up on a failed job | Read the current window's results or review recorded interrupted operations | Retain completed job details across restarts and prepare an explicit retry for failed entries only. |
| See what changed since a saved version | Browse the folder timeline and restore a new copy | Compare current and saved text or images side by side without modifying either. |
| Reach an action without searching menus | Use the active panel's menus, buttons and shortcuts | Find actions, folders and working sets in one keyboard palette. |
| Review duplicate files | Compare folder contents; the Duplicate command makes a copy | Group files in chosen locations by size, verify their contents, then show candidates with their metadata. Review is not permission to delete. |

## Other directions

- **Navigate and organise:** link two roots by relative path without creating missing folders; find a previously visited folder by typing part of its path; explore explicit checklists, on-demand folder-size scans and broader bulk-rename patterns.
- **Customise repeated work:** try an action that sends the selection to a chosen application, saved rename templates and opt-in drop rules with a preview. Keep ordinary browsing useful without them.
- **Integrate with Haiku:** investigate Tracker add-ons, a Shelf drop-zone Replicant and translation support. Listi should coexist with Tracker; replacing it would need a separate compatibility study.
- **Inspect and share:** explore labels, optional Git status and more search scopes. A temporary local download for selected files or a persistent cross-device folder sync would be separate, opt-in workflows, not side effects of browsing.
- **Extend archives and servers:** evaluate additional writable formats, metadata fidelity and interrupted transfers on more server implementations. A format that can be listed is not necessarily safe to edit.

The [detailed planning notes as of 0.38.0-49](https://github.com/kambuziarendal/listi/blob/ada74ccb370fadbfc55fda6c62e0dcb18f561af7/docs/ROADMAP.md) preserve earlier proposals, rationale and design constraints.
