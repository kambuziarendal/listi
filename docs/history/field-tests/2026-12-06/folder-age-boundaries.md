# Folder properties: age boundaries

A Linux fixture on Listi c334fa61 compared five files against a fixed clock. Truncating timestamps to seconds put files one nanosecond short of 30 or 365 days in the older bucket and missed a future timestamp. Private patch 25468e1e (SHA-256 prefix) classified all five correctly. In order from youngest to oldest, followed by future dates, bucket totals changed from 16/3/12/0 to 1/6/8/16 bytes; both scans counted 31 bytes. Neither the Haiku dialog nor BFS was tested. No release change.
