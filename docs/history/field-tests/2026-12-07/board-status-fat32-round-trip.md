# Board status after a FAT32 round trip

Installed Haiku candidate `28bca649905d1592`: copying a 35-byte file from BFS to a FAT32 RAM disk and back preserved its contents, but not its Board status.

Listi warned before dropping attributes. Cancel left the destination empty. Accepting the warning produced one copy; an independent read of the FAT32 image confirmed its contents. Back on BFS, the returned file appeared under Draft because it had no stored status. The original retained Done.

This tests one status attribute and a normal panel copy, not physical media, interrupted writes or a public release.
