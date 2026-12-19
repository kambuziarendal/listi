# Qualifying a Haiku x86_64 package

A merged change is available in source, not necessarily as a download. [GitHub releases](https://github.com/kambuziarendal/listi/releases) lists published packages; the [verification notes](../VERIFICATION.md) also cover test packages that were not released.

For a release asset, read its tagged release record. For a repository test HPKG, use its separate [package receipt and checksum](https://github.com/kambuziarendal/listi/blob/haiku-native/testing/README.md). Merging a tested source branch or passing PR checks does not publish a release. Rebuilding from the same source or version does not produce evidence for the downloaded artifact.

Use this procedure to qualify a specific binary:

1. Choose the exact commit to qualify. Use a clean release checkout on Haiku;
   save `git rev-parse HEAD` and check `git status --porcelain` is empty.
   Record `uname -a`, compiler version, optional tools and package revisions.
2. Source builds since the plugin split need a revision newer than the 6731
   test package before publication, because that package still includes the
   extra archive writers and Office excerpts. Bump `version` and `listi_build`
   in every `PackageInfo` file together. Qualify the core alongside all five
   add-on HPKGs: `listi_archive_extra`, `listi_inspect`, `listi_media`,
   `listi_net` and `listi_tools`.
   Check the upstream version in the root Makefile and the full revision in
   PackageInfo, `include/listi/BuildStamp.h`, the executable version resource,
   changelog and proposed tag.
   The Makefile’s `PUBLIC_PACKAGE_VERSION` identifies the separately published
   alpha, not the revision being built. Release notes should
   distinguish installed features, missing optional tools and known limitations.
3. Follow the [native audit and installed-package procedure](TESTING.md#qualify-an-installed-hpkg-on-haiku), or run the [disposable overlay package gate](TESTING.md#run-the-installed-package-gate). Save the outputs and identify which exact HPKG was installed and tested. Focused, skipped or inconclusive required checks are not passes.
4. Promote the **same HPKG** as a GitHub **prerelease** with its own version tag at the qualified commit, checksum, known limits and test summary. If the package differs from an existing public release, use a new revision; never replace the bytes behind an existing link. Download the asset without signing in and compare its SHA-256 to the installed candidate's digest.
5. Point the primary README download directly at that verified, versioned HPKG asset. GitHub's `releases/latest` is not a reliable selector for prereleases. Update the illustrated tour and workflow guide to match the installed app, identify older screenshots, and retain the alpha label, limitations and advice to test on copies. Check the download from the **default branch**. Repeat for the next qualifying candidate; do not advertise an unqualified build or a roadmap feature as part of the download.
