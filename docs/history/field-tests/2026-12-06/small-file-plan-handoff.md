# Small-file copy: combining adjacent plan commits on Haiku BFS

The private candidate 2b545b1fbfccf212 combined the FULL SQLite transaction confirming file A with the transaction recording the start of B. B was not touched before commit. The first start and final confirmation remained separate. For 1,024 successful files, the plan therefore required 1,025 transactions instead of 2,048. This did not remove per-file recovery records, exclusive publication, file or directory syncs, or change the stored format. The comparison baseline was c334fa61b0646d9e.

| Median seconds from Copy, warm source | Baseline | Candidate | Tracker |
| --- | ---: | ---: | ---: |
| Exact destination names | 63.731 | 60.387 | 16.147 |
| First independent read matching every expected name and byte | 61.867 | 54.551 | 14.482 |

Each endpoint used a separate series with two runs per variant, reversed Listi ordering, and the same 1,024 files (686,752 bytes). In the byte series the ranges were 60.682 to 63.052 s for the baseline, 53.538 to 55.564 s for the candidate and 14.480 to 14.484 s for Tracker. Hash passes took 0.038 to 0.063 s. GUI idle and Tracker row count were not treated as content verification. All twelve comparisons had correct names and bytes, independent destination nodes and unchanged originals.

The private candidate was faster in all four paired comparisons, but still took 3.77 times Tracker's time to verified content. The small sample does not establish a general speedup. The baseline was retained; no product release was made.

Installed checks covered typed BFS attributes, Skip and Keep both. Killing the application during a copy left five confirmed, one uncertain and 94 untouched entries, with no replay on reopening. A native Haiku test rejected a handoff's second update, verified rollback and no premature completion event, and confirmed that the next destination remained untouched. Old rollback journals and current WAL recovery were tested after process death. This was not a power-loss test; an external GUI fault injector did not reproduce a failed commit.
