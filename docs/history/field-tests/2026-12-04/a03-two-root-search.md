# Find files: two-folder search

Candidate: 271c8a5650d99ca71824073437168cb998252e12 (baseline: 2716041).

On a Linux filesystem, the production search walker with Haiku volume shims returned two hits for the first folder alone, unchanged from baseline. Adding the second folder returned three distinct hits, and the report named both folders. Content search found matches in both. Equal, aliased and nested folders did not duplicate hits. Denying access to either folder preserved hits from the other and marked coverage incomplete.

The second folder applies to a single search, not saved searches. Only one filesystem was tested; separate volumes, installed Haiku UI, BFS and clipboard delivery remain unverified.
