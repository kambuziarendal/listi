# Open a saved collection in a main-window tab

On installed Haiku, Listi 0.38.2-1 build `4aef4a09a65bc775` opened a saved collection from Shelf in a read-only Collection tab next to Files, leaving Shelf empty. Build `821c62cbb4e03257` had verified saved order in Shelf, not a separate panel.

Three entries named Note.txt retained their saved order and distinct source identities. Switching panels and closing Collection preserved both folder tabs and the selected control file. Collection records and originals were unchanged. This tested explicit opening of one collection, not session restoration, concurrent collections or competitor parity.
