# One-sided baseline comparison

On Linux, candidate `6c122f031a9fda64da489d19174f7e72a819104b` distinguished changed and unchanged surviving files using each side’s own saved digest. Baseline `42c2ee4` identified the missing counterpart but did not verify the survivor. Both copy directions kept the path in Review without a write action. A denied read left content unknown; cancellation and replacement invalidated the comparison. Fixture contents and saved baseline bytes were checked after the run.

The probe used production comparison and storage code with Linux platform shims. Haiku header syntax checks passed; the installed Haiku application was not tested.
