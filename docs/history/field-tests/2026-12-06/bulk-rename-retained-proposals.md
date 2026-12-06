# Correcting a rejected bulk rename without repasting

On private candidate e1ee7b69300bc93e in Haiku, a destination claimed after preview caused Apply to reject both rows without changing any files. Reopening Bulk rename restored the proposals. Editing only the blocked row and applying again completed both renames without reselecting files or pasting the names again.

Disk inspection confirmed both expected names, contents and metadata; the occupied destination and unselected control stayed unchanged. Native tests, not the GUI run, covered partial and uncertain execution: neither allowed plan reuse. This verifies an in-session retry, not persistence across restarts or behavior in a public release.
