# Missing XMP in duplicate images — installed Haiku

Private candidate 8d8e4635e154ae66 (0.38.2-1), not a release. In Find duplicate files, a same-content scan with the missing-XMP filter listed only Missing/Frame.jpg. A copy with two possible sidecars was counted as unverified, not missing. Neither a copy with an unambiguous sidecar nor a unique JPEG without a sidecar was listed. Two duplicate text files were counted as not examined for XMP.

Switching to name/size matching disabled the filter. An ordinary content scan still showed both duplicate groups. Before and after normal exit, all ten fixture files had identical names, inode numbers, modes, timestamps and content hashes. Suite exit: 0.
