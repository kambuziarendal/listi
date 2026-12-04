# Saved comparison after swapping folders

Linux host test with Haiku settings and volume shims. At 6c122f0, swapping the two folders hid saved history. At bd4611361143c7250fb04a12b09929a2642e6cc8, paired and one-sided rows used the history of the physical folder rather than its previous screen position. Missing counterparts remained review-only. Unrelated and recreated folders were rejected; the saved history was byte-for-byte unchanged.

Haiku header and installed-test syntax checks passed. No installed Haiku GUI test was run.
