# Named folder layouts in installed Haiku Listi

2026-12-05. Candidate `2e42fde597ea0434` added named local folder layouts to baseline `a124ffa5cb0a91fa`. We saved A's Details view, ascending size sort, file-type groups and QA:Priority column, then applied it to B. After quitting and directly reopening B, its view persisted and the column showed B's own values. A, control folder C, global defaults and all 18 fixture files were unchanged.

Three native tests and 62 self-checks passed. This narrows the A09 folder-layout gap; Directory Opus and Dolphin were references, not tested for parity. No product release.
