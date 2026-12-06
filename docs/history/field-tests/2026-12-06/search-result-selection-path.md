# Selected search result: path display

On Linux, a harness compiled the selection handler from c334fa61 before and after private patch 202a7d54. A filename containing a newline previously split the label across two lines. After the change the label stayed on one line and differed from a literal backslash followed by n. Both selections read the expected bytes from separate files. Empty and multiple selections retained their labels and button states.

Syntax checking against Haiku headers passed. The search engine and opening a result in the installed Haiku window were not tested.
