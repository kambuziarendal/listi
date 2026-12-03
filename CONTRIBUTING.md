# Contributing

Listi is a native Haiku development alpha. Small, focused changes with clear
behavior and reproducible tests are welcome.

## Where to start

Use `haiku-native`, the default branch, as the base for pull requests. The
[qualification guide](docs/development/CI.md) explains how to run the portable and native
checks and how they differ from [package qualification](docs/development/RELEASE.md).
For a documentation-only change, check links, anchors, package names and
commands against the version the page describes.

## Keeping changes small

Before adding a file action, trace it from its UI entry points to the operation
that owns it. For example, a new way to start a move should reuse the existing
move and conflict handling, not grow its own copy. If the existing boundary no
longer fits, extract the smallest useful piece and test the old callers before
switching them. Keep unrelated cleanup out of the feature diff.

If a change requires several subsystems to switch at once, lay out compatible
steps first. Each step should build, preserve existing workflows and be
reviewable on its own.

Before review, run `git diff --check BASE HEAD`, where `BASE` is the
commit your change builds on. For C++ changes, if clang-format and its Git
helper are installed, use `git clang-format --diff BASE HEAD` to inspect
formatting on the changed lines without rewriting unrelated code. These
checks do not replace native compilation or regression tests.

## Bugs and testing

Use the [bug report template](https://github.com/kambuziarendal/listi/issues/new?template=bug_report.md). Protect personal filenames and test file operations with disposable data. The [testing guide](docs/development/TESTING.md#bug-hunts-test-the-transition-not-just-the-feature) explains how to verify real workflows and recovery.

## Public documentation

- Use relative links to documents that ship together. Write menu paths as **Menu > Item**, match visible labels exactly, and use US English and “panel” in prose. Keep detailed instructions in one guide and link there from summaries.
- Write documentation, issue summaries and release notes in English. Product
  names and third-party credits retain their original spelling.
- Say how a result was obtained: distinguish hands-on hardware testing from
  automated VM runs, and identify LLM assistance where relevant. Keep private
  conversations, internal approvals and raw tool logs out of public reports.
- Keep local machine paths, private service addresses and internal acceptance
  logs out of public documentation and release assets.
- Distinguish what is in the source tree from what is in the downloadable
  package and from proposed features. Link a release by tag and use the exact
  HPKG asset name in installation examples.
- Use real, version-labeled screenshots, descriptive alternative text and
  attribution for the images they contain. Preserve reproducible tests and
  useful limitations alongside feature descriptions.
- Keep documentation links and package staging valid when moving or removing
  files. Keep implementation changes separate from editorial cleanup.
