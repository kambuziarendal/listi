# Re-inspecting a pair after one file moves

On Linux at c334fa61b0646d9e, the pair inspector found a difference at byte zero (left 0x41, right 0x42). After the right file moved, the same comparison result was inspected again. Both byte and text views reported the missing right path instead of repeating the stale difference.

The adapter supplied the directory scan result; file movement and inspection used real files. Neither GUI behavior nor removal during a read was tested.
