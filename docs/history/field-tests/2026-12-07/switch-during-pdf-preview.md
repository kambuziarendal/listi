# Switching files during PDF rendering

On Haiku R1/beta6 (VM, BFS), installed private revision `28bca649905d1592` displayed a vector PDF page after 1.198 s in a baseline run. In a second run, pressing Down while the PDF renderer was active selected the adjacent text file. The first screen sample showed the correct note 0.050 s after the keypress. All 65 samples matched the reference text region through 3.550 s. Both original files read back byte-for-byte unchanged.

This tests a change of selection during rendering, not just the final preview. The longest sampling gap was 0.133 s; shorter flashes cannot be excluded. These are observed VM timings, not physical disk or release benchmarks.
