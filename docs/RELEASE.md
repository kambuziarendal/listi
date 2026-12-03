# Qualifying a Haiku x86_64 package

A merged change is available in source, not necessarily as a download. [GitHub releases](https://github.com/kambuziarendal/listi/releases) lists published packages; the [verification notes](VERIFICATION.md) also cover test packages that were not released.

For 0.38.2-1, qualify the final package, not a private review revision. The published release record is the authority for its digest and test results. The earlier [0.38.0-51 record](VERIFICATION.md#0380-51-public-alpha) shows the source, binary digest, installed tests and limits for that promotion. A rebuild with the same version number is not the same artifact.

Use this procedure to qualify a specific binary:

1. Choose the exact commit to qualify. Use a clean release checkout on Haiku;
   save `git rev-parse HEAD` and check `git status --porcelain` is empty.
   Record `uname -a`, compiler version, optional tools and package revisions.
2. Check the root Makefile version, PackageInfo version/revision, executable
   version resource, changelog and proposed tag agree. Release notes should
   distinguish installed features, missing optional tools and known limitations.
3. Run `make audit` on that checkout. Save its complete output and exit status.
   A focused subset, the smoke target, or a Linux build-tool check does not
   qualify a native package. Record any skipped optional checks by name and reason. A skipped required qualification check is not a pass.
4. Without changing the source, run `make package`. Check the HPKG filename,
   `package list -i <package.hpkg>` and `sha256sum <package.hpkg>`. Keep that
   artifact: building another container need not produce identical bytes.
5. Install that exact file with `pkgman install ./<package.hpkg>` in a
   disposable Haiku system or snapshot. Confirm `/boot/system/apps/Listi`
   matches the qualified build binary, check its version with `version` and
   run `/boot/system/apps/Listi --self-test`. Start the installed app outside
   the checkout, switch workspaces, and copy a disposable file using explicit
   source and destination panels. Compare both files to the expected bytes.
   Run `python3 tests/multiwindow-installed.py` from the checkout to check the installed app's window lifecycle, window-scoped selection and grouped Undo/Redo. For the two moved files, check bytes and typed attributes as well as names; a protected BFS replay need not preserve the inode. Record installation, actual outcomes and any untested configurations. The [native CI lane](CI.md#native-haiku-x86_64-in-a-disposable-overlay) automates package and executable comparison, the installed self-test and multiwindow checks in a disposable guest.
   Run `python3 tests/multiwindow-installed.py --selection-only` to check the [installed scripting guide](SCRIPTING.md) and both file panels in separate windows.
6. Promote the **same HPKG** as a GitHub **prerelease** with its own version tag at the qualified commit, checksum, known limits and test summary. If the package differs from an existing public release, use a new revision; never replace the bytes behind an existing link. Download the asset without signing in and compare its SHA-256 to the installed candidate's digest.
7. Point the primary README download directly at that verified, versioned HPKG asset. GitHub's `releases/latest` is not a reliable selector for prereleases. Update the illustrated tour and workflow guide to match the installed app, identify older screenshots, and retain the alpha label, limitations and advice to test on copies. Check the download from the **default branch**. Repeat for the next qualifying candidate; do not advertise an unqualified build or a roadmap feature as part of the download.
