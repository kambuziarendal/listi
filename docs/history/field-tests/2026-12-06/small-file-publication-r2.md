# Small-file copy: reusing the metadata descriptor (6 December 2026)

Reusing the checked read descriptor removed one metadata open per file but did not improve the installed copy workflow. From Copy to all 1,024 destination names, candidate f42b57d9cddbf609 took 63.548 and 57.670 s; baseline c334fa61b0646d9e took 63.443 and 57.659 s; Tracker took 15.898 and 15.492 s. The candidate averaged 3.86 times Tracker's time. Two runs per variant; do not select this change for speed.

All six runs passed name, size, hash and distinct-node checks; originals remained unchanged. The candidate preserved typed attributes and reported an injected attribute-read failure as partial. The interruption check covered process termination, not physical power loss. Evidence: smaafil-publisering-6196-r2/RESULT.md, qa/{T1,A1,L1,T2,L2,A2}-copy.log and qa/publication-{A,B}.json.
