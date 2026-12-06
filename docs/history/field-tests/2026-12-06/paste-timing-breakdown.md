# Where the small-file copy time went

A host-side review of six existing Haiku GUI runs (two per variant, 1,024 files) located 43.480 s of the 44.856 s mean gap between Listi c334fa61 and Tracker after the timestamp immediately before Paste. From that timestamp to the exact destination name set, Listi averaged 59.022 s, Tracker 15.543 s, and the rejected f42b57d9 variant 59.114 s. This measures the menu command, application, filesystem and observer together, not engine time alone.

Both drivers checked the same names after Paste, but navigation and application completion signals differed. A separate host check accepted the names of a same-size wrong-content file and rejected its bytes. Future paired runs should time exact names and independently verified content separately and record observer cost. No additional guest run or durability test was performed.
