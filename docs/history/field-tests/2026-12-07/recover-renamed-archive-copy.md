# Recover a renamed archive copy

On installed private Haiku revision `28bca649905d1592`, a two-folder content scan identified the renamed archive counterpart and excluded a same-name, same-size file with different bytes. After navigating to the reported folder, copying the match into an empty folder recovered all 19 expected bytes. Independent readback confirmed all eight existing files were unchanged.

The original remained readable and both folders were on one BFS volume. This does not establish recovery after original loss or from an independent backup.
