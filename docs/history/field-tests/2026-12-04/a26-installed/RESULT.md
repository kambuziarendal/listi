# A26: Find and open the last entry

Installed Listi 18caf18 on Haiku BFS displayed all 512 entries in a new folder (511 empty files and one text marker sorted last). Opening the folder, including application launch, took 2.812 s. Applying a literal filter took 0.216 s and returned only the marker. Files > Edit opened it in 0.140 s; the editor showed the expected text. An independent directory and byte readback confirmed the fixture remained unchanged.

Pass for this folder size. Timings include UI polling and describe one run, not a load test or competitor benchmark.
