# Find files: TiB size bounds — 2026-12-06

Linux host test of CompileSearchFilters, base c334fa61 versus private patch e93a9c4e. The base rejected TiB. With the patch, 1 TiB and 1024 GiB produced identical inclusive bounds. The largest representable whole TiB value passed; overflow and reversed bounds were rejected. Existing MiB/GiB results were unchanged. SearchWindow.cpp passed a Haiku-header syntax check. GUI, saved searches and filesystem matches were not tested.
