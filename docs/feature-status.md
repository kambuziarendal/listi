# Which package was tested?

For the current test download and its verification record, see the [test package guide](https://github.com/kambuziarendal/listi/blob/haiku-native/testing/README.md). For the earlier two-way sync build, see the [0.38.2-6466 installed-package record](https://github.com/kambuziarendal/listi/blob/8cbea7cb2c19f9f15843f5cbe3782f3eb0183bb0/testing/evidence/0.38.2-6466.md). It covers reviewed two-way sync on local BFS, including late changes and a saved baseline reopened after Apply. The [earlier 6435 record](https://github.com/kambuziarendal/listi/blob/8cbea7cb2c19f9f15843f5cbe3782f3eb0183bb0/testing/evidence/0.38.2-6435.md) covers ten workflows on that package. Neither record is a release note for the [0.38.2-1 alpha](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1).

## Earlier candidate checks

The five entries below retain their original candidate status and package identity. They do not establish whether the public alpha has or lacks a particular feature.

| Feature | Status |
|---|---|
| recently-modified | candidate-tested |
| find-file-by-name | candidate-tested |
| linked-panels | candidate-tested |
| archive-folder-coverage | candidate-tested |
| find-similar-delivery | candidate-tested |

## What was verified

- **recently-modified** (source `ab778d0bfa51cfb5`): Open Recently modified after an external edit; open or reveal the right one of two files with the same name.
- **find-file-by-name** (source `ab778d0bfa51cfb5`): Type a narrower name; open the intended document and verify zero hits cannot reopen an old result.
- **linked-panels** (source `ab778d0bfa51cfb5`): Follow matching folders from either root; a missing counterpart leaves the other panel in place.
- **archive-folder-coverage** (source `d95a979edf823fd9`): Compare by content, copy the missing XMP, then rescan: all five originals have a verified counterpart.
- **find-similar-delivery** (source `d95a979edf823fd9`): Save criteria from a sample, reopen after a file changes date, and copy only the two current matches.

The [evidence register](feature-evidence.tsv) records the source ID, tested package SHA-256, public comparison digest and user action. These were local VM tests, not physical-device results. The two groups of tests used different candidate packages.

For this table, **released** requires evidence for the distributed package, **candidate-tested** means the action was observed in an identified installed candidate, **implemented but untested** means there is code without that check, and **idea** is a proposal only. When preparing a release, compare the tested artifact with the actual release record; the offline documentation check cannot do that external verification for you.

The register also accepts retrospective `distributed-test` rows for installed test downloads. Add these **after** building and testing the HPKG. Use the workflow and observation from the first-party receipt, full build commit, tested HPKG SHA-256, a blank public comparison digest, and repository-relative paths to the tracked HPKG and receipt. For example, the 6435 DOCX inspection row names `testing/packages/Listi-0.38.2-6435-x86_64.hpkg` and `testing/evidence/0.38.2-6435.md`. The docs check hashes the download itself and matches the tested digest and full commit against the referenced receipt’s `Installed package SHA-256` and `Build source` identity rows. These rows are neither release claims nor evidence about a later build; historical private candidates need no published artifact.

[Installation and first-party results for the downloadable test packages](https://github.com/kambuziarendal/listi/blob/haiku-native/testing/README.md).
