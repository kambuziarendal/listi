# Pasting names into the bulk rename preview

A private candidate against c334fa61b0646d9e connects a column of clipboard names to the frozen source order in the existing preview. Code inspection found that pasting changes proposed names; applying them remains a separate action.

On Linux, an independent run of review.py compiled the candidate parser with the existing leaf-name checks and exercised target validation. LF/CRLF and byte-limit cases passed; invalid input was rejected without partial assignment. A swap was allowed, while duplicate targets and a chain ending at an occupied name were blocked (simulated occupancy).

This is host evidence, not an installed feature. Native build, clipboard interoperability, row mapping from a reverse-sorted Details panel and explicit Apply dispatch still need Haiku verification.
