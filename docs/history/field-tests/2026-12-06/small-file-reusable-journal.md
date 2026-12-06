# Small-file copy: reusing a recovery journal on local BFS

A private Listi build reused a journal file across successive planned copies, but still created an exclusive stage, synchronized each recovery phase and published each destination exclusively. A 1,024-file job used 13 journal files. No product change was released.

| From Copy to first independent read matching every expected name and byte | Median | Range (three runs each) |
| --- | ---: | ---: |
| Listi baseline c334fa61b0646d9e | 57.750 s | 56.839 to 63.356 s |
| Private build 1064ba44c7061507 | 47.253 s | 46.821 to 47.534 s |
| Tracker | 13.136 s | 11.687 to 13.385 s |

All nine runs used the same 1,024 warm-source files (686,752 bytes) and passed independent byte, node and original-file checks. The private build saved 10.498 s (18.2%) against baseline but remained 34.117 s behind Tracker. These are single-guest measurements, not general speed guarantees. Separate instrumented runs measured 28.564 versus 17.701 s across the four journal phases; exclusive publication still took 13.499 s in the private build.

Typed attributes, Skip and Keep both were checked. Killing the private copy process after 262,144 of 8,388,608 destination bytes left a complete named stage and one confirmed, one uncertain and one untouched plan item. Reopening did not replay the copy. This tested process interruption, not physical power loss. The baseline remains the product reference.
