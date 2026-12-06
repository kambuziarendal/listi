# Guest metadata probe and host inspection order

Green, private guest QA, reference 9aec647c / trial a46378d9: qa3 exited 1 at the descriptor limit setup; qa4 exited 1 on descriptor/name metadata disagreement. Both handbacks confirmed 42 preserved links. In qa5/metadata.tsv, all 576 requested modes matched. Median setter + fsync + close was 2.216 ms for base and 2.338 ms for trial (288 observations each). This isolated result shows no speedup, not a copy completion time or a Tracker comparison.

Blend, Linux host c334fa61: AA1 and AA2 differ at zero-based offset 2. Reversing the supplied panel order reversed left/right bytes (31/32 to 32/31 hex), independent of selection order. Real file reads, no GUI sorting or released-build claim.
