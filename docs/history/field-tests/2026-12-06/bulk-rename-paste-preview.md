# Pasting names into the bulk rename preview

A private candidate against c334fa61b0646d9e connects a column of clipboard names to the frozen source order in the existing preview. Code inspection found that pasting changes proposed names; applying them remains a separate action.

On Linux, an independent run of review.py compiled the candidate parser with the existing leaf-name checks and exercised target validation. LF/CRLF and byte-limit cases passed; invalid input was rejected without partial assignment. A swap was allowed, while duplicate targets and a chain ending at an occupied name were blocked (simulated occupancy).

This is host evidence, not an installed feature. Native build, clipboard interoperability, row mapping from a reverse-sorted Details panel and explicit Apply dispatch still need Haiku verification.

Delivery check: the private two-file patch (SHA-256 e24e3c374712a2dd1994ee3bdea60391d1159172962169b8de4b80a9df7f3800) applied cleanly to pristine baseline files and reproduced both reviewed files byte for byte. This is host replay, not a Haiku build or GUI result.
