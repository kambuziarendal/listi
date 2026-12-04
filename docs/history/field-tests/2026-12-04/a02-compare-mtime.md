# Local folder comparison: modification-time tolerance

Candidate: 648aaf24a319b9907ab19fbdcd33bf9748b95dde. Tested on small Linux directory trees with the production folder comparison code. No installed Haiku runtime was tested.

For equal-content files, timestamps were ignored by default. Exact comparison detected fractional differences. One- and two-second tolerances accepted the exact boundary and flagged a difference one nanosecond beyond it. Permission and time differences could appear together without scheduling an overwrite. Swapping roots swapped the displayed timestamps; reversing copy direction did not.

File contents, modes and modification times remained unchanged. An absent destination stayed absent. Nonlocal providers were stubbed; no remote runtime behavior was tested.
