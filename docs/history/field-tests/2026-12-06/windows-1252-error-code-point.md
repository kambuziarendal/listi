# Windows-1252 export errors

Linux host, production stream converter, base c334fa61 and private patch 81e8cf6a3904 (SHA-256 prefix). Three inputs previously returned the same generic error. The candidate rejected all three and identified U+0100, U+1F642 and U+10FFFF respectively. Valid input produced identical bytes (c6 80 e9 0a). This check did not exercise Haiku, the job window or destination-file creation.
