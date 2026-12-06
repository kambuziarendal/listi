# Backup recovery after retry

On the privately installed Haiku candidate (source 4a4642ec3fbccf82), the retried backup and independently reopened copy matched in content (61,447 bytes; SHA-256 prefix c69df0b2) and three BFS attributes.

In the late-creation test, Listi created its file first. The user-added file survived and the independently recovered snapshot still matched after another write. This outcome does **not** demonstrate rejection of a late collision. These are candidate results, not a release claim.

Evidence: qa2/ram-proof/retry-{backup,publish}.log and qa2/late/actual-outcome.log. Guest handback confirmed all 42 protected disk identities unchanged.
