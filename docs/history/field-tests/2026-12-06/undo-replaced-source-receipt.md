# Undo identifies the replaced source

On Haiku, private candidate 1ba4505c0fdf641a named north.txt in the undo receipt after another writer replaced it. The previous candidate named the unaffected south.txt. Neither row was processed, disk state matched the pre-undo snapshot, and Undo remained available. This does not establish the receipt behavior for target-name collisions.
