# Opening the offline guide from Help

A local Haiku candidate linked the changed menu and window code against the installed Listi executable (0.38.2-1, build 18caf18164e7). This retest used the normal file window and system-installed documentation, not a rebuilt HPKG.

Help > Offline workflow guide listed an overview and 11 chapters. Opening the overview and the copy/move chapter displayed text matching the installed Markdown files apart from trailing newlines. A controlled request for a missing chapter produced a readable error. All twelve guide files retained their original hashes.

The preview displays plain Markdown, without clickable links. This result does not establish behavior in a released package or a per-user installation.
