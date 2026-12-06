# Verified duplicate groups across two folders

Linux host fixture, private patch e52afa706721 on c334fa61. Six files yielded three SHA-256 groups before filtering. The production filter retained only the cross-folder pair (original / renamed); identically named files with different bytes were not paired. It preserved incomplete-scan status and rejected identical, nested and aliased roots.

This identifies positive content matches, not missing originals or independent backups. Native Haiku build and GUI scanning remain untested.
