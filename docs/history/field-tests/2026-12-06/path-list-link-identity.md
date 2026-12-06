# Path list import preserves link identity
Linux host, c334fa61b0646d9e. Through a directory alias, the importer resolved current.wav (inode 3309641) and its target take.wav (3309640), with zero unresolved entries. After moving the recording, the link retained inode 3309641 and only the direct recording path was unresolved. This tests import, not opening or playback; no guest qualification.
