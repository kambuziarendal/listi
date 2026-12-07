# Install the Listi test build on Haiku x86_64

**Latest test package stored here: 0.38.2-6466.** [Download the HPKG](https://raw.githubusercontent.com/kambuziarendal/listi/a3efdd1519c742d2a60fdbb23b323154e856d29c/testing/packages/Listi-0.38.2-6466-x86_64.hpkg). This installs the package named `listi`; it upgrades an existing installation rather than installing a second copy.

1. Open Terminal in the download folder. Run `sha256sum Listi-0.38.2-6466-x86_64.hpkg`. The digest should be `29b15cb02d49d2f7750d1ce942302cf273a00a4f4fced626bd1c980bee7ea29a`.
2. If it matches, run `pkgman install ./Listi-0.38.2-6466-x86_64.hpkg` and review the package manager's proposal. The package declares the libarchive runtime it uses for document and archive inspection.
3. Open **Listi** from **Deskbar → Applications**. To try two-way sync, start with copies of two local folders. In **View → Compare folders…**, compare with SHA-256, save the baseline for that pair, then compare with SHA-256 again. Open **Review two-way sync…**, choose the direction for each file you want to copy and select **Apply approved**. Cancel makes no changes. The operation does not mirror deletions.

[What was verified on 6466](evidence/0.38.2-6466.md) · [SHA-256 checksums](packages/SHA256SUMS) · [Folder comparison guide](../docs/user/guide/search-and-compare.md)

**Previous test build:** [Download 0.38.2-6435](https://raw.githubusercontent.com/kambuziarendal/listi/82c7f03f4d3898098b9344807080cc55aa366839/testing/packages/Listi-0.38.2-6435-x86_64.hpkg) · [What was verified on 6435](evidence/0.38.2-6435.md). The two qualification records describe different installations. Neither is the full pull-request CI report. See the [qualification gates](../docs/development/CI.md) for what the workflow runs and the [0.38.2-1 release page](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1) for the tagged alpha.
