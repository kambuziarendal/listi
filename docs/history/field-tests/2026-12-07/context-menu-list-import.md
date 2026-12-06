# Importing a path list from its file menu

On the privately installed Haiku candidate e8933c6c69fdaa76, both line-separated and NUL-separated lists resolved relative paths against the explicitly selected folder. Show original selected the expected inode and opened the expected text, not the same-named decoy. The NUL case included a newline in a folder name.

The first scripted picker attempts did not finish; the subsequent original-selection checks passed. After a selected list was replaced, the menu action was rejected. Final comparison found no unresolved targets created and no unintended changes to file identities, contents or metadata. This is installed-candidate evidence, not a release claim.
