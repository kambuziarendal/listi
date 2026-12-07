# File workflows worth trying

Research note, 6 December 2026. The proposals and observations below describe that date, not a list of features still missing. For current implementation and package coverage, see the [feature status](../feature-status.md). None of the measurements below is a release test.

## Before moving a file, show what points to it

An existing [Listi album playlist](../user/guide/music-and-media.md#albums-and-m3u8-playlists) can be played by another application. The documented absolute paths survive moving the playlist but not moving its audio files. Keeping Listi's own bookmarks and companion files together does not answer the reverse question: *which independently authored files in this project point to the selected item?*

In a small filesystem experiment a relative M3U8 entry and a Markdown link both pointed to a 440 Hz WAV. Moving the track broke both links. Putting a different, equally long 660 Hz recording at the old path made both paths resolve again, but neither resolved to the intended content. Both files were 16,044 bytes; their SHA-256 digests differed. This was a synthetic path-resolution check, not a test of Listi or a media player.

A useful first interaction would be a read-only list of affected documents and lines in the explicitly selected project, before a move or rename. Start with local M3U8 entries and ordinary Markdown links. Show where the scan did not reach. Do not silently rewrite documents or treat a same-name replacement as the original. Compare false alerts, missed references and manual lookups against an ordinary move before considering a repair action.

The basic idea is not new: the [beets playlist plugin](https://beets.readthedocs.io/en/stable/plugins/playlist.html) can update playlists in its configured directory, [Obsidian](https://help.obsidian.md/links) updates links in its vault, [TagSpaces](https://docs.tagspaces.org/linking/) understands relative document links, and [Oil](https://github.com/stevearc/oil.nvim) integrates language-server file operations. The question is whether an ordinary file manager can make consequences across different formats visible without requiring an application-specific library.

## Ask which archive disk to fetch, not just where a name was seen

Current product references: [offline name catalog](../user/guide/search-and-compare.md#filtering-and-search), [explicit photo-family selection](../user/guide/file-actions.md#select-a-dng-with-its-companions), and [XMP sidecars in duplicate groups](../user/guide/search-and-compare.md#review-duplicate-files). A different task starts with the desired collection: *which of my cataloged disks do I need to assemble these particular versions?*

In a three-directory model, A held the raw image and JPEG but a different sidecar under the right name. B held the JPEG, right sidecar and audio; C held the raw image and audio. A+B and B+C were the only complete two-source choices. A+C contained every name but not every requested version. This was an enumerated fixture on one filesystem, not a physical media or backup test.

Prototype a suggested retrieval order; distinguish **last seen**, **verified on return**, and **unknown**. Confirm the source and the family members on mounting. Two paths do not establish two independent backups. Do not infer deletion authority from a catalog. Measure media changes, missing members and false declarations of completeness.

[VVV](https://sourceforge.net/projects/vvvapp/) already catalogs offline media. [NeoFinder](https://www.cdfinder.de/guide/5/5.3/find_duplicates.html) already finds files unique within selected catalogs and supports checksum verification. [git-annex whereis](https://git-annex.branchable.com/git-annex-whereis/) explicitly distinguishes location records from current verification, and [numcopies](https://git-annex.branchable.com/git-annex-numcopies/) handles copy policy. An offline tree or copy count on its own would not be a differentiator.

## One exploratory interaction: browse by how a sound feels

Given one short snare hit, audition five alternatives from other folders and keep a choice on the Shelf. A useful substitute is not necessarily the same recording or song. [Sononym](https://www.sononym.net/) searches by example; [XO](https://www.xlnaudio.com/products/xo) arranges one-shots by sonic similarity. For a file manager, try a small local collection, no library import, no workstation features, and no automatic playback during normal browsing. Compare the time to the first usable alternative, and how many suggestions listeners actually choose, against ordinary preview and filename search. A map is optional; useful audio results are not.

## What not to count twice

- [Directory Opus file collections](https://docs.dopus.com/doku.php?id=basic_concepts:virtual_file_system:file_collections), [XYplorer Paper Folders](https://www.xyplorer.com/release_14.30.php) and [broot staging](https://dystroy.org/broot/staging-area/) already cover different forms of collecting items. Listi has a Shelf.
- [Total Commander's plugin catalog](https://www.ghisler.com/plugins.htm) includes disk catalogs and playlist viewers. [Double Commander](https://doublecmd.github.io/doc/en/multirename.html) has interactive multi-rename. [Dolphin service menus](https://develop.kde.org/docs/apps/dolphin/service-menus/) can add type-specific actions. Do not equate absence from a default menu with impossibility.
- [Tracker queries](https://www.haiku-os.org/docs/userguide/en/queries.html) are already native, live searches. A smaller opportunity would be to drop one file onto a saved Listi rule to see which condition failed, much as [git check-ignore -v](https://git-scm.com/docs/git-check-ignore) identifies the matching pattern and line.
- [Eagle Mode](https://eaglemode.sourceforge.net/) already navigates by zoom, and [Hydrus](https://hydrusnetwork.github.io/hydrus/duplicates.html) distinguishes alternates and false positives. If Listi borrows the gesture, try zooming from one calendar image to its companions and differences. Do not build a new desktop merely to show larger thumbnails.

These observations compare documented workflows, not timings or exhaustive plugin inventories. No claim of market-wide uniqueness or superiority follows without a matched, end-to-end comparison.
