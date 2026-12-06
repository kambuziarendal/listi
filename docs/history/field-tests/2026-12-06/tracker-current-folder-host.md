# Open the current Tracker folder in Listi

Host check against c334fa61, private patch 4faf16b937fc. The baseline package script staged no Tracker add-on. On Linux the patched staging step built a shared object against a Be API stub. Calling its exported process_refs sent the displayed directory reference, not the selected file, to Listi's signature. The stub covered success, already-running and two failure paths.

This verifies sender behavior only. Native compilation, Tracker menu discovery, roster delivery and the folder actually appearing in Listi remain untested. No product package was published.
