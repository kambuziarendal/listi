# Saved comparisons for independent folder pairs

Linux host fixture, separate save and reopen processes. At bd46113, saving a second pair displaced the first pair's history. At 6ac6604, both pairs and a legacy comparison reopened independently. Saving with panels reversed updated only the intended pair. A denied save preserved all three records byte for byte.

A corrupt pair record was reported rather than masked by legacy history. Replacing a root at the same path invalidated that comparison without disturbing the other pair. Installed Haiku and GUI behavior were not tested.
