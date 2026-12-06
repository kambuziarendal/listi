# Combine: identify invalid manifest records

On Linux, Listi c334fa61 and private patch 9775fc7aa217 were tested with two real parts. Both rejected duplicate, swapped, extra and malformed records without output and reconstructed the valid input byte-for-byte. Instead of one generic error the patch identified wrong order, extra records or malformed fields and named the expected part where applicable. Haiku GUI and BFS were not tested.
