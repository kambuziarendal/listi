# Identifying the imported path list

Two Linux imports with identical entries produced identical summaries on c334fa61. Candidate 863221dd identified each source list separately from the working folder and escaped a newline in one filename. An incomplete NUL list still reported the missing terminator and one available entry.

The panel passed a Haiku-header syntax check; the GUI was not run.
