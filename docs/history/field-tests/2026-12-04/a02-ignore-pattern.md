# Filename exclusions in local folder comparisons

Linux host test, candidate ca546f4860b7155ce72e4f73921267cbabcfdb18 versus 3ad2124. With no exclusion, both revisions included temporary files in comparison results and copy plans. With the candidate's case-sensitive `*.tmp` filter, matching regular files on either side disappeared from rows, copy plans and Missing labels, including in subfolders. Reversing direction preserved the exclusions; clearing the filter restored the original plan.

Nonmatching files, directories and type conflicts remained visible. Invalid path patterns and unsupported scopes produced no copy candidates. Fixture contents and absent destinations were unchanged. Haiku-header syntax checks passed; no copy execution, installed Haiku UI test, settings persistence test or competitor timing was performed.
