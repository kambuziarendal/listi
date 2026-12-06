# Backup recovery after retry

On the privately installed Haiku candidate (source 4a4642ec3fbccf82), the retried backup and independently reopened copy matched in content (61,447 bytes; SHA-256 prefix c69df0b2) and three BFS attributes.

In the late-creation test, Listi created its file first. The user-added file survived and the independently recovered snapshot still matched after another write. This outcome does **not** demonstrate rejection of a late collision. These are candidate results, not a release claim.

Evidence: qa2/ram-proof/retry-{backup,publish}.log and qa2/late/actual-outcome.log. Guest handback confirmed all 42 protected disk identities unchanged.

The completed installed-candidate test also covered three distinct failures between backup verification and publication:

- Terminating Listi left the original intact. The saved copy was independently recovered before restarting Listi; a new, explicitly approved copy succeeded.
- When another file took the destination name before capture, Listi reported one failure and left that file, the moved original and the backup unchanged. Restoring through the panel preserved bytes, typed attributes, mode, ownership and modification time, but produced a new creation time.
- With zero of 40,960 BFS blocks free, Listi reported no space and published nothing. While the volume was still full, reopening confirmed the original inode and correct backup. A new copy succeeded after space was freed.

These results do not establish atomic replacement, automatic resume or power-loss recovery.
