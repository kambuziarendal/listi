# RAW sidecars and copy descriptor pressure

Linux host, c334fa61 vs private patch 29da7484: duplicate comparison on pre-grouped, byte-identical NEF and CR2 pairs now reports differing XMP sidecar bytes. JPEG and TXT controls were unchanged. This used real sidecar reads, not the scanner, decoder or GUI.

Haiku native process probe, 1064ba44 vs b4ee90a0: with a per-process limit of 32 and identical additional load, the baseline opened the staging file at 30 occupied descriptors; the candidate occupied all 32 and failed with EMFILE. Both retained the original, empty stage and readable Writing record without publication. This is a copy availability regression, not data loss or a whole-system crash.
