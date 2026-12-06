# Final close on BFS

Reference 1064ba44; native mechanism probe on Haiku hrev59866+79, not an application benchmark. All 36 nonempty files released excess blocks only at final close. Keeping one descriptor instead of two won three of six alternating pairs; median paired saving was 0.807 ms per 128 placements. All 1,536 placements passed independent readback. Keep the verification order; no new Tracker timing.
