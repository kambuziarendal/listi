# Install the Listi test build on Haiku x86_64

1. Download [Listi 0.38.2-6435 (.hpkg)](https://raw.githubusercontent.com/kambuziarendal/listi/82c7f03f4d3898098b9344807080cc55aa366839/testing/packages/Listi-0.38.2-6435-x86_64.hpkg).
2. In the download folder, run `sha256sum Listi-0.38.2-6435-x86_64.hpkg` and compare the result with the [SHA-256 checksum](packages/SHA256SUMS).
3. If the checksum matches, run `pkgman install ./Listi-0.38.2-6435-x86_64.hpkg`. This upgrades an existing Listi installation; it does not install a second copy.
4. Open **Listi** from **Deskbar → Applications**.
