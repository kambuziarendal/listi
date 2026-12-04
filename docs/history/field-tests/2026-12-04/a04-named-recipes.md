# Named bulk rename recipes — host test

Candidate: db83a796b031351ff1939430b231e7c72e982ae9. On Linux, two concurrent saves preserved both named recipes and the existing quick recipe. After reopening, literal and regex recipes produced the expected previews for a fresh selection without changing any files. Stale updates, duplicate names, invalid input and a corrupt store were rejected without changing stored bytes.

The probe used the product store with BMessage and BFS stand-ins. Haiku-header syntax passed; native menu interaction, serialization, Apply and undo remain untested.
