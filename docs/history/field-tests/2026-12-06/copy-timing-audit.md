# Small-file copy: independent timing audit, 6 December 2026

A host-side audit of six existing Haiku runs checked the interval from Copy to all 1,024 expected names appearing at the destination. Listi ab778d0bfa51cfb5 took 267.983 and 252.333 seconds; 082340ac8d4d1de2 took 143.475 and 159.663 seconds. The mean fell 41.74%, but remained 9.25 times the historical Tracker mean (16.791 and 15.996 seconds). This is not a new head-to-head run. Queue idle and Tracker's displayed row count are different endpoints; neither measures durable completion.

All six saved manifests agreed on 686,752 bytes and 1,024 independent copies. All timing runs used empty targets. A separate host-side Skip oracle rejected a same-size overwrite even when names and counts matched. This validates the oracle, not installed Listi's conflict handling.
