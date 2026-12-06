# Filtering manifest verification results

Linux host comparison against c334fa61, private patch SHA-256 c12c165cce150f13936a71931f1f7d716123257dc1653449dfcb57a53ec847ca. With synthetic verification results, hiding matching entries reduced four rows to three exceptions; disabling the filter restored all four. The summary remained “1 of 4 entries match”. With all entries matching, the filtered list was empty and the verified summary remained visible.

This exercised result rendering, not file hashing, the installed package, or the Haiku window.
