# Local comparison: excluding directories

Candidate: 76c4e55f372acb47a612395360a47ca93cc64f8e, compared with ca546f4.

A Linux host fixture compared temporary directory trees with the same scan-entry limit. The baseline exhausted the limit; the candidate skipped matching subtrees and completed. Excluded descendants were absent from copy plans in both directions, while a file-versus-directory conflict at the exclusion boundary remained visible. Filename filtering still worked and fixture payloads were unchanged.

Haiku-header syntax checks passed. The installed Haiku interface and actual application copying were not tested.
