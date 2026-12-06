# Copy rule preview: untested entries

Linux host probe against c334fa61 (private patch SHA-256 prefix 3da5a674af60). Of five visited entries, both runs reported one verified match, one content mismatch and one unavailable source. The patched run also accounted for the other two: one had no destination and one was no longer pending. Neither was counted as a rule mismatch.

The probe used the conflict inspector and did not start a copy or apply a rule. Haiku build and dialog rendering remain untested.
