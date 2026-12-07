# Copy conflict review: destination larger than source

Private installed Haiku build 069bb1a5a2ad5a94, not a release. The initial preview was too narrow to show the size difference beside the filename. Cancelling that run left all files unchanged. The corrected preview opened at 890 pixels and could be widened to 1105.

Of five selections, only the larger destination matched (+4 bytes). Equal and smaller destinations did not match; the missing destination and file/directory conflict were identified separately. Preview did not modify any files. Applying the skip rule skipped one match, not all five. Two manual skips, one new copy and one rejected type conflict completed the job. The receipt matched independent disk inspection; existing files and the out-of-scope control were unchanged.
