# Explain partial local search results

Candidate cf694c0, baseline 90e8336. On Linux with Haiku API shims, a non-root name search returned two hits and one unreadable folder; a content search returned three hits and one unreadable file. The candidate preserved the hits and reported the first skipped path and its permission error. Restoring access yielded four hits and no stale warning. Link targets and private staging stayed excluded.

This exercises the search walker. Native Haiku message delivery and tooltip rendering were not runtime tested.
