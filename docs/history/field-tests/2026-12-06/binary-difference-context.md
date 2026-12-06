# First differing byte: surrounding context

On Linux, the comparison function from c334fa61b0646d9e reported offset 6 and bytes 06 / FF. With private patch 71364af8f81a it also showed 02 03 04 05 before the difference and 07 08 09 0A after it on both sides. The host fixture checked truncated context, end of file on either side, NUL, embedded LF and unchanged output for equal files.

This exercised the compiled comparison function, not the Haiku window or native file-identity checks.
