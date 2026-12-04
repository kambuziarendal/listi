# Two-sided conflict filter

On Linux, the ordinary comparison list at 6ac6604 hid both known late conflicts behind its display limit. Candidate 0fbd8f8 reopened the same saved baseline and filtered before applying that limit: a one-row view returned the first conflict at its original index and counted both. A zero-row view still counted both.

One-sided changes and converged files were excluded. Switching back restored the ordinary selection logic without changing the copy plan. No copy ran. The window and GUI regression source passed Haiku-header syntax checks; the installed Haiku UI was not tested.
