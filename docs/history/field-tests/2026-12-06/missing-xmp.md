# Missing XMP in duplicate-image groups

Linux host check against c334fa61, private patch SHA-256 prefix 4d91c6a99837. An image modified after observation was previously reported as having no sidecar; the patched check marked it unverified. In a separate four-row formatter fixture, only the verified missing-sidecar image appeared in the filtered report. Unverified and unexamined rows were counted separately, and the incomplete-scan notice remained visible.

No Haiku build, UI interaction or release qualification.
