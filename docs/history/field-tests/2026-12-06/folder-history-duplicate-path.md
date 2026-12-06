# Duplicate paths in folder history
Linux host test against c334fa61; private patch SHA-256 9623d0e0826dea988a7c86ec45e84069329858edc39d0dc28b1519f6b969750a.

With a duplicate track entry in either synthetic version, the original listing silently returned three rows. The patched listing instead reported the duplicate path in both cases. Distinct track and sub/track entries retained the original comparison. Haiku-header syntax check passed. No physical history store, guest GUI or release tested.
