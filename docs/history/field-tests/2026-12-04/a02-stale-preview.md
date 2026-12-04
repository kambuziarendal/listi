# A02: Destination edited after copy preview

Installed Listi on Haiku, revision 40932bd44518. This is a readback of the earlier A01 project-copy trial, not a rerun on the current candidate.

Review project copies proposed stale-target.incoming. Between preview and Confirm copy, the destination changed from the eight bytes of “original” to the 24 bytes of “new destination revision”. Direct filesystem checks after confirmation found the same inode and all 24 edited bytes; the proposed sibling was absent.

The receipt (“0 copied, 3 not confirmed copied”) covered three invalidated rows. It does not establish whether an unaffected row in the same plan would proceed.
