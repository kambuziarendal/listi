# Small-file recovery journal audit — 2026-12-06

On Listi c334fa61b0646d9e, a four-file trace recorded 20 opens, 20 closes, 20 syncs and four deletions for private recovery records alone. The copy plan already persists the selected files. This makes recording per-file transitions in the job plan worth testing; the trace does not establish how much wall time it would save.

A host-only SQLite 3.46.1 WAL/FULL process-termination model passed six handoff cases: before and after confirmation, rejected successor, before and after commit, and last item without a successor. Unconfirmed work was not reported as copied. This is not an installed implementation, a physical power-loss test or evidence of a Haiku speedup.
