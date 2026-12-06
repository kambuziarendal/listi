# Fixed journal: small-file copy regression
Installed Haiku GUI, 1,024 files, three runs per variant. Median time until correct names and bytes: reference 1064ba44 47.503 s, fixed journal 16a540ae 51.003 s, Tracker 13.614 s. Candidate lost 3.500 s versus reference and trailed Tracker by 37.389 s. Not a release or a performance improvement.
