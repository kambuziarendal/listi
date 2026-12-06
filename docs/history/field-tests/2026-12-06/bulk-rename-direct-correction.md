# Direct correction after a rejected bulk rename

Private candidate 1ed00456053e3c8c, installed Haiku GUI: after a competing file claimed the second name, one click on “Correct names…” reopened both retained proposals. Editing one row did not touch disk. A separate Apply renamed both originals with verified contents and metadata; the competing file and control file were unchanged.

After actual partial publication, no correction was offered, even after reselecting the source paths. Disk verification accounted for all seven files, including a published target and retained recovery data, despite the summary reporting zero completed. Native tests passed; suite exit 0. Closing the originating window during an active job was not tested.
