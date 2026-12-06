# Small-file copy and byte inspection
9aec647c vs 1064ba44 vs Tracker: five runs each on 1024 files; results.py verified names, contents, originals and Listi receipts. Median to correct bytes 43.151 vs 45.858 vs 12.553 seconds. All five paired changes positive. See samlet-journal-6294/qa for raw evidence.
Independent Linux host inspection, base c334fa61, patch e2accbfd1d20739dce7f9d9f1ca98a81790e4b79a246a81a3d244eb99dc1e5cc: equal files report 0, 1 and 262144 bytes per file; first difference and oversize refusal preserved. No Haiku window test.
