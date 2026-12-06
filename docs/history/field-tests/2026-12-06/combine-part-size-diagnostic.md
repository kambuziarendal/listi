# Identifying a damaged part before combining files

On Linux, the production combine function from c334fa61b0646d9e and the candidate patch (SHA-256 291de3d8ed1021397099db3e0605b3c05bdd9b8e7e85843dc9612bd29f1b41da) both rejected a second part containing 0, 3 or 5 bytes instead of 4. The baseline returned a generic size error. The candidate identified part-00002 and reported the expected and actual byte counts in all three cases.

Both versions rejected a same-length part with the wrong SHA-256. None of the four rejected sets left a final output file. A valid three-part set reproduced all nine original bytes in both versions. This checks the function used by Combine, not the installed Haiku dialog or BFS.
