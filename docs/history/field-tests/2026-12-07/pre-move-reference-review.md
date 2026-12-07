# Review references before moving a file
Private revision 81cdacd09e799e4f, installed Haiku guest. The review found both references to Theme.wav (Notes.md:2 and Docs/Show.m3u8:2) and excluded the playlist entry for a different file of the same name. Reviewing Draft.wav found no references in the two examined documents. Neither review changed any of the six files. Only the subsequent manual move relocated Draft.wav, preserving inode, mode, timestamp and bytes. All original links still resolved correctly.

This checks local Markdown and M3U8 references below the selected directory, not arbitrary external references or automatic repair. All 62 self-tests passed.
