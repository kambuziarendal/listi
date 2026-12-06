# Small files: incremental directory entries

On Haiku BFS, Listi tried inserting verified new ordinary files into an open Details view without rereading the entire directory. Changes to an already visible row, ambiguous events and failed identity checks retained the full refresh. The copy engine and its durable recovery protocol were unchanged.

In normal one-window use, target scans fell from 28 to 24 and entries read from 14,978 to 13,620. That did not establish a copy-speed improvement: for 1,024 files, median Copy-to-verified-bytes was 47.784 s for reference 1064ba44, 47.164 s for the private trial, and 14.670 s for Tracker (three runs each). The trial was slower in two of three pairs. With a second window kept on the target, both trial runs were slower, by 2.883 and 2.578 s.

In a separate series without the byte observer, the first confirmed exact visible list took 51.501, 50.007 and 8.513 s respectively (two runs each). All 30 corpus runs passed independent name, content, node and original-file checks; all 25 Listi reports were reopened. Sorting and keyboard focus survived external edits. A deliberately dropped final create was recovered by one already-scheduled reconciliation, without a manual refresh. This does not establish detection of an entirely silent event stream.

The trial was not integrated. c334fa61 remains the product base and 1064ba44 the private performance reference. A separate phase trace attributed 16.693 s wall time to journal phases, including 13.583 s off the queue thread's CPU; that alone does not identify storage wait.
