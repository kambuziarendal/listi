# Recent folders: optional frequency order

Private patch 5ccfa1dc6917 against c334fa61 adds “Most visited first” to the Recent folders sidebar. On Linux, visits A → B → A → C produced C, A, B by default and A, C, B when ranked by visit count. Ties use recency; refreshes and failed opens do not count. Counts apply only to the 64 retained folders and are not persisted across restarts.

The navigation-history suite passed 39 checks with no failures. This verifies host logic, not an installed Haiku build. Checkbox operation and opening same-named folders by their correct paths still need native testing.
