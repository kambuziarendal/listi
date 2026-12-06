# Three instrumented small-file copies

Haiku guest GUI, instrumented reference 9aec647c. All three destinations matched the 1,024-file manifest (686,752 bytes, 1,024 independent nodes). Engine wall time was 39.66–41.61 seconds; journal operations accounted for 12.12–12.93 seconds and publication for 9.83–11.45 seconds. These are diagnostic timings, not removable costs or a speedup. The suite exited nonzero after collecting the profiles. No uninstrumented candidate or paired Tracker result is established by this series.
