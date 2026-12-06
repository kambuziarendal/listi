# Archive copy name with an existing RAR volume

Linux host component test, c334fa61b0646d9e. The production name validator accepted Mix.rar in an empty directory, then rejected it with status 2 when MIX.r00 was present. Remix.rar and Mix.zip remained available. Moving the volume out restored acceptance; readback preserved its original bytes (6f6c64207265636f7264696e672070617274). This covers name validation, not archive writing or the GUI.
