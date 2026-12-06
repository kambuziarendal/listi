# CSV and TSV conversion from the file menu

Private patch 61599c3e1f9d on c334fa61b0646d9e adds both directions to **Convert text to new file**. On Linux, both option IDs reached the real worker. Quoted fields and a trailing empty field survived a round trip; an occupied destination retained its inode and bytes. A malformed row after 80,000 bytes left no destination. Exclusive creation prevents overwrite but does not guarantee atomic visibility during the final copy.

Haiku build and menu interaction remain untested. An earlier attempt touched six files in the concurrent copy-performance tree. Reversal and replay were verified on copies only; this does not establish the identity of any concurrent build.

Installed Haiku follow-up: private candidate f47502c2b2b7dcf0 (package SHA-256 07276ea961b7fc4b601106c28bb5666216919a0db656f0d0238322c3954c1b29) passed both context-menu actions. Independent readback matched all 18 fields in both outputs, including embedded line breaks and empty fields. Return CSV was normalized, not byte-identical. Originals and the pre-existing destination were unchanged; a malformed final row left no partial output. This is candidate evidence, not a release or crash-atomicity claim.
