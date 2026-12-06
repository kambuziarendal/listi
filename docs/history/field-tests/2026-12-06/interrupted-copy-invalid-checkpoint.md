# Interrupted copy: invalid recovery checkpoints

Installed private Haiku candidate 4a4642ec3fbccf82, package SHA-256 b059e6cd0a1e5607ba33d7b89a2f4623b24b7c2165a2c9be2c8642fd7ebefd06. This is not a release or performance claim.

After the copying application was terminated, a truncated recovery record disabled resume. With the intact record restored, changing a saved prefix byte caused verification to reject the partial copy. A changed source likewise could not be resumed. None produced a destination file or reported successful delivery. Explicit fresh copies from the preserved originals succeeded.

The disposable-layer capacity guard stopped the first changed-source setup before a verdict. Only that unfinished case was repeated in a smaller disposable view with the same installed package and limits. The final suite exited zero; all 42 protected layers remained unchanged.
