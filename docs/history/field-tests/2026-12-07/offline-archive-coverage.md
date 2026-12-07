# Checking archive coverage after sources return

Private installed Haiku candidate 8228f81a7397fcdf (0.38.2-1), not a release. Unlike the preceding online archive check, this trial parked three local source folders and restarted Listi. Catalog search retained eight names; even after the folders returned, the catalog correctly described them as a snapshot, not verified content.

Checking the returned pairs against the same independently prepared SHA-256 manifest distinguished matching paths from coverage of the four requested versions:

| Sources | Matching paths | Versions covered |
| --- | --- | --- |
| A+B | 5/8 | 4/4 |
| B+C | 5/8 | 4/4 |
| A+C | 4/8 | 3/4 |

A same-name, same-size XMP failed its digest check. B was necessary for this fixture; Listi did not automatically recommend a pair. Verification covered manifest paths, not unknown locations. All eight files were unchanged on readback. This tested local folders on one disposable BFS layer, not physical disk swaps or their duration.
