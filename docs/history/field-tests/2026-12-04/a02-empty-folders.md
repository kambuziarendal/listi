# Creating an empty folder from a local comparison

Linux host, candidate 02908c9a77deab0eb0aca215906188d8ff38a1a7 versus 650f709. The baseline offered review only. The candidate created a missing top-level folder in the selected destination. Reopening it confirmed it was empty and had permissions set by the process umask rather than copied from the source.

Hidden or filtered children prevented the action. Cancellation, changed sources, occupied names and a replaced destination root did not overwrite existing entries or undo earlier success. Reverse direction created the folder only in the chosen destination.

Haiku header syntax checks passed. Installed Haiku GUI and filesystem behavior, and races after final revalidation, remain untested.
