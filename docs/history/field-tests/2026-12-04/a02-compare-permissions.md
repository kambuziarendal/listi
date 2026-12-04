# A02: Compare local file permissions

Candidate: b14ae5c6076d418cea4e8a1cb089bf812be5e7be (baseline: 76c4e55). Linux host, ordinary local SHA-256 comparison.

With permission comparison enabled, files with identical bytes but different modes showed the two octal modes without offering an overwrite. Reversing copy direction preserved the labels; swapping the folders swapped them. With the option off, the previous result was preserved. The fixture verified that neither file changed.

Quick, remote and project modes did not claim to compare permissions. Directory exclusion regression and Haiku-header syntax checks passed. No installed Haiku runtime or nonlocal provider was tested.
