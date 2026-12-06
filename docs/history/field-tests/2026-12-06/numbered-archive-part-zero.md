# Numbered archive part zero

Linux host, private patch 231bb5e8 against c334fa61. With numbered 7z or RAR volumes 0, 1 and 2 present, requesting part 2 formerly reported that part 1 was missing. The patched finder rejects part 0 explicitly. With only 1 and 2 it finds both; with only 2 it still reports the missing first volume. Classic .rar plus .r00 remains valid. Volume discovery only: no extraction, GUI or installed Haiku build tested.
