# Saving a complete archive coverage report

Linux host check on c334fa61 with two-root and coverage patches; export patch SHA-256 prefix 390c28f914cb. The preview showed 2,000 exception rows. Export from the same scan matched all 2,005 expected paths: 2,003 absent, one unknown and one matched. Escaping preserved line breaks, tabs, quotes and backslashes in names.

An existing report remained byte-identical. A 1,024-byte file-size limit triggered a write failure and the partial report was removed. This does not establish atomic publication. The Haiku build, save dialog and slow-device responsiveness were not tested.
