# Install the Listi test build on Haiku x86_64

**Latest test package: [Listi 0.38.2-6731 for Haiku x86_64](https://raw.githubusercontent.com/kambuziarendal/listi/1906b54fa2448d03957185ce4027686c93437ecd/testing/packages/Listi-0.38.2-6731-x86_64.hpkg).** This is a test build, separate from the [tagged alpha](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1).

1. From the download folder, run `sha256sum Listi-0.38.2-6731-x86_64.hpkg`. The expected SHA-256 is `0104ddbad2a7ea390434fbd2498b1af8ac3c9399547efc33d4c885ac5786bafc`.
2. If it matches, run `pkgman install ./Listi-0.38.2-6731-x86_64.hpkg` and review the proposal. The package is named `listi` and updates an existing installation in place.
3. Open **Listi** from Deskbar > Applications. To try the folder menu, right-click a folder and choose **Open in > New tab**. To try the Delete or Shift+Delete confirmation, select a disposable file and choose **Cancel** when prompted.

[What was tested on 6731](evidence/0.38.2-6731.md) · [All package checksums](packages/SHA256SUMS)

**Previous test build:** [Download 0.38.2-6466](https://raw.githubusercontent.com/kambuziarendal/listi/a3efdd1519c742d2a60fdbb23b323154e856d29c/testing/packages/Listi-0.38.2-6466-x86_64.hpkg) · [What was tested on 6466](evidence/0.38.2-6466.md).

**Older test build:** [Download 0.38.2-6435](https://raw.githubusercontent.com/kambuziarendal/listi/82c7f03f4d3898098b9344807080cc55aa366839/testing/packages/Listi-0.38.2-6435-x86_64.hpkg) · [What was verified on 6435](evidence/0.38.2-6435.md). Each qualification record describes a specific installation. Neither is the full pull-request CI report. See the [qualification gates](../docs/development/CI.md) for what the workflow runs and the [0.38.2-1 release page](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1) for the tagged alpha.
