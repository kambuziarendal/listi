# Where the small-file copy spends its time

On 6 December 2026, guest 35269 copied 1,024 files (686,752 bytes) through the installed GUI using candidate c334fa61b0646d9e. Copy to all names visible took 63.769 s uninstrumented, 57.104 s with phase probes, and 60.331 s uninstrumented again. All three destinations matched the reference contents and contained 1,024 distinct nodes; the source was unchanged.

In the probed run, journal fsync calls accounted for 14.931 s of queue-thread wall time and other journal work for 9.971 s. The largest journal phase was creating the initial record (12.355 s, including 6.136 s outside its two fsync calls). These are costs, not predicted savings: the durability boundaries protect different recovery states.

The probe changed timing; this was neither a speedup nor a new Tracker comparison or crash test. The candidate remains unchanged.

**Which journal is worth optimizing?** In that same probed run, Paste to Listi's empty queue took 55.634 s. The 1,024 nonoverlapping calls to copy a regular file occupied 49.017 s of it. That leaves 6.617 s for *everything* outside those calls, including the job plan's per-file begin and confirm commits. It does not mean SQLite took 6.617 s. By contrast, the per-file recovery record consumed 24.902 s *inside* those calls; creating and filling the exclusive destination took another 11.913 s. Combining adjacent plan commits cannot directly remove time from those inner phases. A change might still affect them indirectly through I/O contention; that needs a new measurement.
