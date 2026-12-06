# Paste paths as a panel

Installed private Haiku candidate `cedaf54f0822b81c`, not a release. StyledEdit supplied three LF-separated paths through the system clipboard, without a trailing newline. The panel resolved two and identified the missing path. Show original selected the relative path under the active panel (inode 8146766); opening it in StyledEdit confirmed its contents differed from its namesake under the process working directory.

The test tree and all 92 clipboard bytes were unchanged. Suite exit: 0. This checks plain text pasted from the clipboard, not command output or filenames containing LF.
