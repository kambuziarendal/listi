# Stored symbolic link targets in folder comparison

Linux host test of ee52ea1 against 50314c3. The baseline reported differing link targets as file content differences. The candidate displayed both stored targets without following either link. Distinct spellings of the same destination remained distinguishable, including dangling targets and escaped non-printable bytes.

Swapping roots swapped the labels; changing copy direction did not. The action plan proposed no link copies. Readback confirmed unchanged link targets and file contents. Haiku header syntax was checked; installed Haiku and remote providers were not tested.
