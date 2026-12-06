# Find files identifies the invalid date field

On Linux, the filter parser previously gave the same hint for either invalid date. With the private patch (SHA-256 169f08b310464b99e18a94c26dde1bc891f56d9fb03380d0c8eb6cbc41415063) against c334fa61, entering 2025-02-29 in each field in turn identified From or Through correctly. A valid leap day, open bounds and a reversed interval retained their previous behavior. Neither the Haiku dialog nor file search was exercised.
