# Small-file copy after indexed lookups and less frequent panel refreshes

On the same Haiku VM, installed Listi candidate `082340ac8d4d1de2` copied the 1,024-file corpus in 143.475 and 159.663 seconds from Copy to all destination names appearing. The queue was idle within another 0.12 seconds in both runs. Both copies matched the source hashes; the originals were unchanged and the queue reported no skips or errors.

Mean time fell from 260.158 to 151.569 seconds (41.7% less), but was still 9.2 times the earlier Tracker mean of 16.393 seconds. These are two runs per version, not randomized paired trials. The results do not isolate the contribution of either change or establish performance outside this VM.
