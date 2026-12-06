# Copy conflict preview: destination minus source

Linux host check, base c334fa61, private patch SHA-256 ff1630eefdd72d655081cfcaef3b02155c0dae58cfa2f62becb89b9d079f600c. The previous row showed two sizes without a difference. With the patch, 2 → 7 bytes showed +5, 7 → 2 showed -5, and two empty files showed 0. Missing size stayed Unknown. The host harness compiled the row formatting logic; it did not exercise a Haiku GUI, copy files or apply a conflict rule.
