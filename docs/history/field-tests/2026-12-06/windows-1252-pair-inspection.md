# Inspecting a Windows-1252 file pair
Linux host, revision c334fa61b0646d9e. Text inspection rejected the non-UTF-8 inputs and directed the user to byte inspection. For 636166e90a versus 636166e80a, byte inspection correctly reported offset 3, left E9 and right E8. Both files matched their original bytes after inspection. Component calls, not installed GUI actions.
