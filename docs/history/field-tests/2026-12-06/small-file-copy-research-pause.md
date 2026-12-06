# Small-file copying: why we are pausing

Further optimization of local small-file copies is paused, not abandoned. The last retained private reference is `9aec647c`. The trials below did not change the product baseline (`c334fa61`) or produce a release.

## What the tests established

The ordinary Haiku/BFS test copied 1,024 files totalling 686,752 bytes into a fresh destination. Timing ran from **Copy** until an independent observer found the expected names and verified every byte. In the [last paired series](sql-reuse-final-and-date-filter.md), the retained Listi reference took **41.43 s** in median, versus **12.52 s** for Tracker: a **28.91 s gap**. The result describes this workload, not a typical folder or a large-file transfer.

- **What helped:** [Writing the journal record and its end marker together](journal-six-pairs-and-edited-archive.md) beat the previous private reference in all six pairs and reduced the median by 2.85 s. Process-interruption and name-collision checks still passed.
- **What did not justify adoption:** [Reusing SQL statements](sql-reuse-final-and-date-filter.md) won only three of six pairs. A separate [metadata probe](metadata-probe-and-pair-order.md) found no speedup; it was not a whole-copy benchmark.
- **What a faster path gave up:** In a [separate single-write experiment](single-write-diagnostic.md), Listi took 20.01 s versus Tracker's 12.28 s. When interrupted during publication it could leave a partial destination without a complete staged copy to recover. This is not an equivalent replacement. The interruption tests concerned process termination, not power loss.

## Why pause, and where to resume

The [three reference profiles](reference-profile-three-runs.md) put journal work at roughly 12–13 s and placing the finished files under their destination names at roughly 10–11 s. These are costs, not savings available for the taking. The measured gap is noticeable for a thousand tiny files, but we have not established how often it affects ordinary use. More small changes have no demonstrated path to Tracker speed with the same recovery and collision behavior.

Revisit this later. Start with a representative everyday folder on the same filesystem and measure time to correct output. If the delay matters there, investigate a design that removes or overlaps a measured multi-second cost. Compare it against the retained reference and Tracker on the same workload, and repeat the interruption and occupied-name checks before treating a faster result as a product improvement.
