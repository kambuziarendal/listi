# A16 — terminal working directory after panel navigation

Installed Listi 18caf18 on Haiku. Opening the terminal in First and navigating the active panel to Next left the running shell in First. Cancelling the new-shell confirmation preserved its process ID and session variable. Confirming **Start new CLI** opened a different shell in Next without the variable.

An independent reader verified all four marker files: the initial, post-navigation and post-cancel writes existed only in First; the post-confirmation write existed only in Next. Panel navigation does not silently redirect a running shell. Long-running commands and tab movement were not tested.
