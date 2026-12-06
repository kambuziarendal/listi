# Installed candidate and rollback

On Haiku R1/beta6 x86_64 (hrev59866+79), the installed Listi 0.38.2-1 package from source snapshot f756a30f13140747 matched the retained package byte for byte. Its application binary matched the previous Recently Modified trial.

Normal launch, two-pane copying with BFS attributes, UTF-16 conversion on copies and destination-collision handling passed. Recently Modified opened the correct original for both same-name files. The installed self-test passed all 62 checks; multiwindow and selection checks passed. After reinstalling the previous package, its binary matched the baseline, the test folder reopened and the originals were unchanged.

The first larger Recently Modified search took about one minute in this guest. The full native audit, network protocols, optional QOI support and physical hardware were not tested. This was not a release qualification.
