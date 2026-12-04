# Recent searches: two-folder recall

Candidate: 790f59a087f38ccaa3a38f3300094f124735daf2 (baseline: 271c8a5).

On Linux, the production history store reopened a legacy single-folder entry and two distinct folder pairs. Replaying each pair with its filters returned both expected files. Repeating a pair moved it to the top without adding a duplicate. The baseline recorder collapsed entries differing only in the second folder.

The probe used real filesystem persistence but a host substitute for Haiku BMessage. Syntax checks with Haiku headers passed; native serialization, the Recent menu and an installed Haiku package were not exercised.
