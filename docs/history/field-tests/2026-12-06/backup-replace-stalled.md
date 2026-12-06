# Back up and replace: no completion receipt

On installed private Haiku candidate 4a4642ec3fbccf82 (binary SHA-256 prefix 73d647195bb1d68c), Files > Copy Left → Right offered Back up and replace for an existing destination. Selecting it left the job running at 0%. After a cancellation request it still reported Busy. Independent disk readback found the original destination, source and control unchanged, including hashes and recorded attributes. No visible backup appeared.

The environment also stalled during independent test-directory creation. This run does not isolate a product defect or qualify replacement, recovery, or full-disk handling. The guest was returned with all 42 protected layers unchanged. No public release was tested.
