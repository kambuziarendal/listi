# Local comparison: names differing only by case

On a Linux host, baseline 02908c9 offered to copy files, subtrees and empty folders despite ambiguous sibling names. With the same fixture, candidate 82555cb blocked those actions in both directions, preserved the original names and contents, and kept unrelated actions available. An excluded spelling still protected its visible counterpart.

The advisory covers ASCII letter case only; it does not establish how either volume treats names. The Haiku-header syntax check passed. No installed Haiku UI or provider comparison was tested.
