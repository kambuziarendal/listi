# Protecting a folder history version on Haiku

Passed on a locally built candidate based on 18caf18164e7 (source ID 862e9f31f79f0b72), not the unchanged installed package. The installed version created the three starting points. The candidate protected the oldest point and retained its protection after a fresh application launch.

Cancelling cleanup preserved all three manifests. Confirming removed only the older unprotected manifest. The newest and protected manifests and their contents remained identical; restoring the protected point produced the expected file bytes without changing the live originals. This tests manual history retention, not disk reclamation: the discarded point’s content object remained on disk.
