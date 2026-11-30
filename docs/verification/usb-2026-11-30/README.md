# Listi USB transfer verification, 30 November 2026

These are results for specific x86_64 builds and driver combinations, not a release or a claim that a physical device is safe to unplug during a transfer. The same Listi binary produced different results on two Haiku revisions.

## Tested paths

The two actions were a cross-volume **Move** of a nested BFS directory to the test volume and a **Copy** from the volume to BFS. A passing move required the complete original in the source Trash, not merely its disappearance from the source panel. A passing copy required an unchanged source. Tests checked the operation receipt, reopened the volume after normal unmount/remount, compared names and file bytes (including empty files), and checked neighboring entries. Reverse copies used known complete input trees: they did not depend on a failed forward move having created a valid destination.

| Format | hrev59866+101, Listi 9167, Move / Copy | hrev60507, same Listi, Move / Copy |
| --- | --- | --- |
| FAT12, FAT16, FAT32 | Pass / Pass (patched FAT) | Refused / Refused (stock FAT) |
| exFAT | Pass / Pass (FUSE) | Pass / Pass (FUSE) |
| NTFS | Pass / Pass (patched NTFS) | Refused / Pass (stock NTFS) |
| ext2, ext3, ext4 | Pass / Pass (ext_priv5) | Pass / Refused (stock ext) |
| BFS | Pass / Pass | Pass / Pass |

* **Historical guest: 18/18.** See [batch receipts](W19-batch.log.txt), [installed identities](W19-identity.log.txt) and [offline checks and their limits](W20-offline.log.txt). A separate UID tested NTFS mode enforcement. Three additional copies from [ext2](W19-attrs-ext2.log.txt), [ext3](W19-attrs-ext3.log.txt) and [ext4](W19-attrs-ext4.log.txt) checked a directory attribute with a 29-byte value and two zero-length attributes, one on a file and one on a directory. The checks verified type as well as length. This is not a blanket ACL preservation claim.
* **Nightly reference: 8/18.** See the [per-action receipt extract](nightly-9167-receipts.txt) for eight formats. The separate FAT32 control opened a folder normally, then refused both operations. The Move kept its original and both guards but left a 39-byte hidden stage and an empty file on FAT32; an independent Copy of a complete tree reported three attribute errors. A refusal is not a successful transfer, even if the original survived.
* **What failed on nightly:** stock FAT would not enumerate the attributes that 9167 tried to verify. Stock NTFS could not confirm destination permissions for the Move. The stock ext driver could not enumerate attributes of the source directory on Copy. Successful transfers with a metadata-limitation notice are not proof that every attribute or ACL survived.
* Both writable exFAT rows used fuse_exfat 1.4.0-1. They do not describe the default read-only native mount. Offline NTFS inspection was limited; there was no complete offline BFS check.

## Comparing another result

Identify the running Haiku revision, installed Listi package and actual filesystem module, not just the volume label or driver basename. For 9167, the package SHA-256 is in the historical identity record; the launched executable on both systems was `28848fe55d5a35623d4e7d7b4d9fd612b68b2180469c23e8dedc23d60be4a2a3`. The nightly baseline used stock FAT SHA-256 `174488f89764389683ef0e9e25d1f8e3d8f3c616c45396bfa03952ec5be4494c` from the [pinned Haiku repository](https://haiku-repository.cdn.haiku-os.org/master/x86_64/r1~beta6_hrev60507/). Do not assume historical kernel modules are compatible with a different revision.

Use disposable images and ordinary menu operations for repeat checks. Record each direction separately, including any remaining destination files on error, whether the source went to Trash and whether unrelated entries survived. A kernel stop cannot be classified from a successful application-level error return. The physical directory-read incident remains unresolved; none of the results here involve surprise removal or identify the affected machine's exact current build.

## FAT retest on hrev60507 with Listi 9168

All [six FAT transfers](nightly-9168-fat-receipts.txt) passed with the stock FAT driver: Move from BFS and Copy back to BFS on FAT12, FAT16 and FAT32. After remount, the destination and neighboring entries matched the expected bytes. Moves retained the original tree in BFS Trash; copies left their FAT source intact. Copy reported the driver's attribute limitation. This was a FAT-only retest, not a new nine-format matrix. The installed executable SHA-256 was `d800346882de4a8cc44cbb7e62af29414f611ffdfbde2049f46403a9bb24fe03`.

See the [Listi source and build notes](https://github.com/kambuziarendal/listi/blob/bfacc2b956aac64b00091b3e3222b5aa21449571/docs/USB-INTEROPERABILITY.md) and the [experimental FAT, ext and NTFS driver patches and provenance](https://github.com/kambuziarendal/listi/tree/9d3b66b31514a3b3bf6b9c0a9892d6fbc3a9282d/prototypes/haiku-usb-drivers). The driver patches are separate from the stock module used in this retest.
