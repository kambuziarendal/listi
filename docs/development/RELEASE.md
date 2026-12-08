# Qualifying a Haiku x86_64 package

A merged change is available in source, not necessarily as a download. [GitHub releases](https://github.com/kambuziarendal/listi/releases) lists published packages; the [verification notes](../VERIFICATION.md) also cover test packages that were not released.

For a release asset, read its tagged release record. For a repository test HPKG, use its separate [package receipt and checksum](https://github.com/kambuziarendal/listi/blob/haiku-native/testing/README.md). Merging a tested source branch or passing PR checks does not publish a release. Rebuilding from the same source or version does not produce evidence for the downloaded artifact.

Use this procedure to qualify a specific binary:

1. Choose the exact commit to qualify. Use a clean release checkout on Haiku;
   save `git rev-parse HEAD` and check `git status --porcelain` is empty.
   Record `uname -a`, compiler version, optional tools and package revisions.
2. Check the upstream version in the root Makefile and the full revision in
   PackageInfo, the executable version resource, changelog and proposed tag.
   The Makefile’s `PUBLIC_PACKAGE_VERSION` identifies the separately published
   alpha, not the revision being built. Release notes should
   distinguish installed features, missing optional tools and known limitations.
3. Follow the [native audit and installed-package procedure](TESTING.md#qualify-an-installed-hpkg-on-haiku), or run the [disposable overlay package gate](TESTING.md#run-the-installed-package-gate). Save the outputs and identify which exact HPKG was installed and tested. Focused, skipped or inconclusive required checks are not passes.
4. Promote the **same HPKG** as a GitHub **prerelease** with its own version tag at the qualified commit, checksum, known limits and test summary. If the package differs from an existing public release, use a new revision; never replace the bytes behind an existing link. Download the asset without signing in and compare its SHA-256 to the installed candidate's digest.
5. Point the primary README download directly at that verified, versioned HPKG asset. GitHub's `releases/latest` is not a reliable selector for prereleases. Update the illustrated tour and workflow guide to match the installed app, identify older screenshots, and retain the alpha label, limitations and advice to test on copies. Check the download from the **default branch**. Repeat for the next qualifying candidate; do not advertise an unqualified build or a roadmap feature as part of the download.

### Refresh the Undo screenshots

Add `--capture-screenshots` to the [installed-package gate](TESTING.md#run-the-installed-package-gate) for a release. This reuses its disposable desktop and the exact installed binary; it does not start another VM. The two-file Cut/Paste test captures the destination window before and after **Undo move: 2 files**, after checking that the visible filenames match the expected state. The test still runs Redo and checks the files and their attributes.

Open both PNGs under the gate output's `screenshots/`. Check legibility, visible filenames and the absence of unrelated windows before using them. Keep them with the run's `source.txt` and installed-package digest. Update the [screenshot credits](../screenshots/CREDITS.md) when replacing images in the tour. This option refreshes the Undo pair, not every feature illustration.

### Retire the flat documentation layout

Keep the old `docs/*.md` redirect pages and their anchors through the first published HPKG with the chapter folders. When the primary README download points to that package, inspect its installed documentation and remove the README's flat-package note. At the following release, review the redirect pages for retirement: update remaining repository references, check published release notes and other known inbound links, and preserve redirects still used as external entry points.
