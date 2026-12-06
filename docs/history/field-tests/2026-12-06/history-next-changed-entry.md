# Next changed entry in folder history

Linux host check, private patch d8c5b549e18e on c334fa61. Before the patch there was no navigation handler. With five preclassified rows, the handler selected indices 1, 3, 4 and then 1 again. Stale versions, pending confirmation, busy state and lists without marked changes left selection unchanged. This tested navigation, not change detection, a real history store or the installed Haiku window.
