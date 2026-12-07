# Known limits

For features demonstrated in a VM on a private package, check the [candidate status and tested user actions](../feature-status.md) before relying on them in the public alpha.

**Removable FAT drives:** Finish the write, unmount every mounted volume on the drive and wait for Haiku to confirm before removing it. If Haiku reports the volume is busy, do not unplug it. A physical disconnect during Copy was followed by a kernel panic. Handling a returned I/O error or passing a clean-unmount test cannot establish what happens if the kernel itself stops responding. Do not deliberately repeat the disconnect test.

| Situation | What to do or expect | Evidence and last relevant check |
| --- | --- | --- |
| Physical FAT/USB disconnect | Open beta blocker. Ordinary copying and clean remounting are different tests. | [Physical report, November 25](../history/release-qualification.md#physical-usb-field-report-0380-30-2026-11-25); [separate VM and ext4 results](../history/release-qualification.md#second-physical-usb-field-report-2026-11-25). No confirmed hardware fix. |
| Another writer claiming a name | Avoid concurrent writers to the same target during an ordinary rename or same-volume move. Haiku's check and rename are separate: refusal of an already occupied name does not close that race. | [Two-writer check on hrev59866+79](../development/TESTING.md#bulk-rename-and-undo). |
| Saving in the built-in text editor | Save checks the named file and keeps recovery bytes before updating the open node. This preserves attributes, but an already-open writer may still change it. Inspect the reported recovery file if restoration is unverified. | [Editor save design](../development/DESIGN.md#preview-and-editing-boundaries); [native editor checks](../development/TESTING.md#inspector-quick-view-and-native-source-editing). |
| Power loss | A flushed file or a successful process-restart recovery is not a guarantee that data survives a power cut. Keep independent backups. | [Process-interruption and staging evidence](../history/post-hardening-followup.md); no power-loss qualification. |
| Exact destination names on FTP/FTPS | A server-assigned upload name is supported. Do not rely on ordinary FTP rename to avoid overwriting another writer. Use a supported non-replacing destination when an exact name matters. | [Protocol checks](../development/TESTING.md#bulk-rename-and-undo); [RFC 959](https://www.rfc-editor.org/rfc/rfc959#section-4.1.3). |
| Intermittent terminal startup | An unchanged test passed on retry; the cause of the earlier assertion is not established as fixed. | [Private revision 39 on Haiku in QEMU](../history/release-qualification.md#private-revision-39-terminal-startup). |
| Notifications and conflicts | Newer releases improved receipts and layout. Consistent notice placement, focus when Operations is detached and conflict readability still need a physical retest. | [Field builds 9172 and 9173](../history/field-tests/2026-12-01/README.md#findings-at-a-glance). |
| Text file on physical FAT opens as executable | If double-click fails, use **Open with**. Later VM tests passed for their files; that does not close the hardware observation. | [Revision 9172 field retest](../history/field-tests/2026-12-01/README.md#physical-retest-with-the-revision-9172-field-package). |

For a new problem, [file a report](https://github.com/kambuziarendal/listi/issues/new?template=bug_report.md) with the Listi and Haiku versions, what you saw and whether files changed. Use synthetic examples; do not include private paths or data.
