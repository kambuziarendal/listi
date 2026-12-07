# Terminal output as a file panel — installed Haiku candidate

Private revision 81bd68ecd9515909, HPKG SHA-256 6927a34530ddd8afe6f1b3cea3ee4e0dea8b856d03df51f9bfb31e6003258043. Not a release.

Cold launch opened the installed app rather than the development copy; the window survived Terminal exit. Both newline-delimited input and a warm NUL-delimited pipe resolved the original relative to the producer's directory, not the other pane. The NUL case included a newline in the filename. Each panel marked the missing path unresolved. Producer exit 7 and sender exit 0 showed that submission does not establish producer success. Unterminated NUL input exited 2 without opening a third window. Input files and clipboard change count were unchanged.
