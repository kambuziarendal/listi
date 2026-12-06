# Confirming a one-sided folder update

Installed private Haiku candidate `6136506420fffa8e`, not a release. After restarting Listi, the tester compared two local folder pairs against saved SHA-256 baselines. A confirmed update copied one selected file in each direction. Independent readback verified the old target in both backup locations and matched each baseline byte for byte: only the selected row changed. A fresh comparison reported no content change for both delivered files.

Cancelling the preview left files and baselines untouched. Conflict, missing-counterpart and wrong-direction selections offered no update. Changing source or target after preview caused refusal, preserving the replacement and baseline. The other pair was untouched throughout. Suite exit 0; all 42 protected layers unchanged. This is not automatic sync, atomic replacement or a power-loss guarantee.
