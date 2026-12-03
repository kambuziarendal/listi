# Local quick-filter regex — 2026-12-04

Linux host test, candidate `90e8336` against `63d3d40`. With Regex selected, the image-extension pattern matched only the two lower-case JPG and PNG entries; the baseline treated the pattern literally and found none. An incomplete edit retained the previous filter and selected file identities. Correcting the pattern to PNG narrowed the result to one file; clearing it restored all rows without adding marks.

The fixture exercised the production pane model with Linux libc regex. Haiku header syntax checks passed; native regex behavior, menu rendering and saved-tab round trips were not tested in an installed Haiku package.
