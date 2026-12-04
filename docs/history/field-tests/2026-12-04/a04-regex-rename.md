# Regular expressions in bulk rename

Linux host test, candidate 312162b against f19def1. Literal matching remained the default. Opt-in regex preview expanded capture groups, handled repeated matches and detected occupied targets. Invalid patterns produced no submittable names, even with manual overrides. All fixture names, contents and inodes remained unchanged.

The recipe test reopened old settings in literal mode, restored a saved regex setting and preserved it after an invalid save. Haiku-header syntax passed; native UI, filesystem rename and undo were not exercised.
