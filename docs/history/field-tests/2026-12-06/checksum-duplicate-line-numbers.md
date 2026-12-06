# Duplicate filenames in checksum manifests

Linux host test of Listi 0.38.2-1 (c334fa61), private patch SHA-256 9cd30a0f307c3196174d4c934c2f980b55ef6c5d0db43dd0243b922431f2243f. Previously, both verifiers reported a duplicate without locating it. With the patch, the SHA-256 verifier identified lines 2 and 3; the SFV verifier identified lines 3 and 5, counting comments and blank lines. Distinct names with identical bytes still matched in both formats. No Haiku UI or release build was tested.
