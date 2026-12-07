# Terminal pipeline: sender exit status

In the isolated host test, a sender initialization failure returned success without calling the roster. With source 81bd68ecd9515909 the same case returned 1 and made no roster call. The positive control called the roster and returned 0 both before and after. This verifies sender status only, not installed delivery or panel contents.
