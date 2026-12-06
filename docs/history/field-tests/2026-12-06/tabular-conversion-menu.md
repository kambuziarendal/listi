# CSV and TSV conversion from the file menu

Private patch 61599c3e1f9d on c334fa61b0646d9e adds both directions to **Convert text to new file**. On Linux, both option IDs reached the real worker. Quoted fields and a trailing empty field survived a round trip; an occupied destination retained its inode and bytes. A malformed row after 80,000 bytes left no destination. Exclusive creation prevents overwrite but does not guarantee atomic visibility during the final copy.

Haiku build and menu interaction remain untested. An earlier attempt touched six files in the concurrent copy-performance tree. Reversal and replay were verified on copies only; this does not establish the identity of any concurrent build.
