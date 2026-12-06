# Copy timing with a passive destination window

Installed Haiku guest, private experiment based on 1064ba44, 1,024 files and 686,752 bytes. With another window showing the destination, time to correct bytes was 57.819 s (reference) versus 60.702 s (candidate). In reverse order it was 57.853 s (candidate) versus 55.275 s (reference). The candidate was slower in both pairs, and also slower to the second exact listing. With a neutral passive window it took 48.349 s versus 47.335 s for the reference.

The final reference setup initially failed to select all sources before Copy; it contributed no timing. A fresh process verified the empty destination and selection before that arm ran. These are candidate/reference timings, not a Tracker comparison.
