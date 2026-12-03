# Field tests — 2026-12-04

## Move a waiting copy to the back

Candidate 9129621 (baseline 8135827), Linux host fixture: 50/50 runs passed. Moving a waiting retry to the back changed dispatch from 1,3,5,4,2,6 to 1,3,5,2,6,4. Other jobs retained their order and none used the busy destination before release. Stale selections were rejected. This verifies queue logic, not native Haiku menus or file I/O in an installed package.
