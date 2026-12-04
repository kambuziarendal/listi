# Local comparison: identifying type conflicts

On Linux, candidate 650f709 was compared with ee52ea1 using the same directory, symlink, FIFO and socket conflicts against regular files. The previous revision gave no reason; the candidate named both physical types in each selected row. Swapping roots reversed the labels; changing copy direction did not.

The comparison did not open the conflicting links or special nodes for payload reads or offer to copy them. Ordinary copy candidates and source data were unchanged. This was a host test, not an installed Haiku runtime test.
