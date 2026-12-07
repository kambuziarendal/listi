# Testing and verification

## Downloadable test packages

**0.38.2-6466** is the newer of the two [x86_64 test downloads](https://github.com/kambuziarendal/listi/blob/8cbea7cb2c19f9f15843f5cbe3782f3eb0183bb0/testing/README.md). In its [installed-package check](https://github.com/kambuziarendal/listi/blob/8cbea7cb2c19f9f15843f5cbe3782f3eb0183bb0/testing/evidence/0.38.2-6466.md), one Apply copied five approved files in both directions between local BFS folders. Two destinations changed after preview and were not overwritten; Cancel left the folders and baseline unchanged. The test also covered upgrading from 6435. It did not test remote synchronization, deletion mirroring or physical media. For the earlier package’s ten workflows, use the [6435 record](https://github.com/kambuziarendal/listi/blob/8cbea7cb2c19f9f15843f5cbe3782f3eb0183bb0/testing/evidence/0.38.2-6435.md).

## Product branch qualification

[PR #32](https://github.com/kambuziarendal/listi/pull/32) merged into `haiku-native` on December 7, 2026 at [`8cbea7c`](https://github.com/kambuziarendal/listi/commit/8cbea7cb2c19f9f15843f5cbe3782f3eb0183bb0). The required [Portable and Haiku native jobs](https://github.com/kambuziarendal/listi/actions/runs/47897325938) passed for that PR. They tested the merged source tree, not the two downloadable HPKGs. The 6466 package was built earlier from `90baa341857d`; its receipt records 61 folder-comparison checks and 62 application self-checks, not the full PR suite. The merge did not issue another release.

## Current published alpha

<a id="0382-1-alpha-qualification"></a>

The [December 3 release record](https://github.com/kambuziarendal/listi/releases/tag/v0.38.2-1) identifies the exact x86_64 HPKG and its SHA-256. At source `80a884b`, **147 required native suites** passed in Haiku under QEMU and **62 installed self-checks** passed; Linux passed **326 fault checks** normally and under ASan/UBSan and **25,000 seeded parser inputs**. These are results for that published binary, not for every later checkout or a physical USB device.

An implemented feature, a passing source test and a qualified installed package are distinct. Keep the environment, source revision and binary identity with the result; a retry passing does not explain the original failure.

- [Known limits and outstanding field findings](user/KNOWN-LIMITS.md)
- [Test procedures](development/TESTING.md) · [CI gates](development/CI.md) · [Package qualification](development/RELEASE.md)
- [Earlier releases and field evidence](history/release-qualification.md) · [Hardware observations from December 1](history/field-tests/2026-12-01/README.md)
- [Reporting a problem](https://github.com/kambuziarendal/listi/issues/new?template=bug_report.md)

### Historical releases and hardware

- <a id="0380-51-public-alpha"></a>[0.38.0-51 public alpha](history/release-qualification.md#0380-51-public-alpha)
- <a id="0380-50-public-alpha"></a>[0.38.0-50 public alpha](history/release-qualification.md#0380-50-public-alpha)
- <a id="0380-49-public-alpha"></a>[0.38.0-49 public alpha](history/release-qualification.md#0380-49-public-alpha)
- <a id="revision-49-source-and-test-package"></a>[Revision 49: source and test package](history/release-qualification.md#revision-49-source-and-test-package)
- <a id="what-the-evidence-covers"></a>[What the evidence covers](history/release-qualification.md#what-the-evidence-covers)
- <a id="private-revision-39-terminal-startup"></a>[Private revision 39: terminal startup](history/release-qualification.md#private-revision-39-terminal-startup)
- <a id="0380-37-alpha"></a>[0.38.0-37 alpha](history/release-qualification.md#0380-37-alpha)
- <a id="0380-23-alpha"></a>[0.38.0-23 alpha](history/release-qualification.md#0380-23-alpha)
- <a id="folder-refresh-measurements-0380-development"></a>[Folder refresh measurements (0.38.0 development)](history/release-qualification.md#folder-refresh-measurements-0380-development)
- <a id="hands-on-testing-on-physical-hardware"></a>[Hands-on testing on physical hardware](history/release-qualification.md#hands-on-testing-on-physical-hardware)
- <a id="physical-usb-disconnect-during-copy"></a>[Physical USB disconnect during copy](history/release-qualification.md#physical-usb-disconnect-during-copy)
- <a id="testing-in-haiku-vms"></a>[Testing in Haiku VMs](history/release-qualification.md#testing-in-haiku-vms)
- <a id="0361-3-package-results"></a>[0.36.1-3 package results](history/release-qualification.md#0361-3-package-results)
- <a id="0350-package-results"></a>[0.35.0 package results](history/release-qualification.md#0350-package-results)

### Individual test procedures

- <a id="native-regression-audit-and-smoke-test"></a>[Native regression audit and smoke test](development/TESTING.md#native-regression-audit-and-smoke-test)
- <a id="archive-selection-and-transfer-retries"></a>[Archive selection and transfer retries](development/TESTING.md#archive-selection-and-transfer-retries)
- <a id="hard-links-and-tracker-trash"></a>[Hard links and Tracker Trash](development/TESTING.md#hard-links-and-tracker-trash)
- <a id="inspector-quick-view-and-native-source-editing"></a>[Inspector, Quick view and native source editing](development/TESTING.md#inspector-quick-view-and-native-source-editing)
- <a id="tvískipt-and-smiðja-function-buttons"></a>[Tvískipt and Smiðja function buttons](development/TESTING.md#tvískipt-and-smiðja-function-buttons)
- <a id="flat-view"></a>[Flat View](development/TESTING.md#flat-view)
- <a id="bfs-attribute-columns"></a>[BFS attribute columns](development/TESTING.md#bfs-attribute-columns)
- <a id="file-operation-fault-and-job-result-tests"></a>[File operation fault and job-result tests](development/TESTING.md#file-operation-fault-and-job-result-tests)
- <a id="bulk-rename-and-undo"></a>[Bulk rename and undo](development/TESTING.md#bulk-rename-and-undo)
- <a id="moving-between-volumes"></a>[Moving between volumes](development/TESTING.md#moving-between-volumes)
- <a id="recovering-a-staging-directory"></a>[Recovering a staging directory](development/TESTING.md#recovering-a-staging-directory)
- <a id="staging-capacity"></a>[Staging capacity](development/TESTING.md#staging-capacity)
- <a id="native-release-evidence"></a>[Native release evidence](development/TESTING.md#native-release-evidence)
- <a id="ui-and-package-checks"></a>[UI and package checks](development/TESTING.md#ui-and-package-checks)

### Additional hardware reports

- <a id="physical-usb-field-report-0380-30-2026-11-25"></a>[Physical USB field report: 0.38.0-30, 2026-11-25](history/release-qualification.md#physical-usb-field-report-0380-30-2026-11-25)
- <a id="second-physical-usb-field-report-2026-11-25"></a>[Second physical USB field report, 2026-11-25](history/release-qualification.md#second-physical-usb-field-report-2026-11-25)

<a id="verification-limits"></a>
<a id="reporting-a-problem"></a>

See [known limitations](user/KNOWN-LIMITS.md) or [report a problem](https://github.com/kambuziarendal/listi/issues/new?template=bug_report.md).

<a id="folder-history-through-a-store-disconnect"></a>

[Folder history through a store disconnect](development/TESTING.md#folder-history-through-a-store-disconnect).
