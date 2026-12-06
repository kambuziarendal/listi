# Copying manifest exceptions without repeating verification

On Linux, the private export patch (56fc45a91d72, stacked after the exception filter on c334fa61) added a clipboard command where the filter alone offered none. With synthetic completed results, the adapter returned exactly three records: Changed, Missing and Unreadable. Match was omitted. A newline in a filename remained distinguishable from a literal backslash followed by n. Busy, disabled and oversized requests preserved the previous contents.

Evidence: blend-manifest-avvikseksport-6212/host.log and product.patch. The window passed a Haiku-header syntax check; native clipboard interaction, hashing and installed GUI behavior were not tested.
