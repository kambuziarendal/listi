# Opening a saved workspace after a tab folder moves

In installed Haiku build ea99b274c6e3d7c0, manually opening a saved three-tab workspace preserved the original paths, tab order and active tab. When the active folder had moved, its original path and “Cannot open: No such file or directory” appeared immediately. When an inactive folder had moved, the active folder opened normally; the missing-folder error appeared only on selecting its tab. Neither case silently substituted another directory.

The saved workspace hash and four marker files stayed unchanged. The preview gave no advance warning. Automatic session restoration and competitor behavior were not tested. No product change.
