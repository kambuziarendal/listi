# Reopening a named two-folder search

Candidate f19def1, compared with 790f59a. On Linux, a named search saved to disk and reopened with both folders and its filters intact. Rerunning the saved definition and its file-list criteria returned the same two original file identities. Changing only the second folder persisted; a stale edit was rejected without altering the file.

With the second folder missing, the search returned the first hit and marked coverage partial. Restoring the folder restored both hits. Single-folder records remained readable. The older reader refused the new paired record without rewriting it.

The host test used real files and a stand-in for Haiku message serialization. Haiku-header syntax checks passed; the installed app and its UI were not exercised. Live and indexed searches remain single-folder only.
