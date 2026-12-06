# Tab counts in the saved working-set preview

Linux host, base c334fa61, private patch SHA-256 8c0d7834328317ec626ded0c6a3817b6ce9c03226dc7c836e5d38f26aad6cfed. With two saved windows, the production preview showed only the active folder in each pane. The candidate showed “/two (3 tabs)” for the three-tab pane and left the single-tab pane unchanged. Queuing the windows reduced the remaining count from two to one to zero and disabled Open at zero. Haiku-header syntax passed; native GUI, storage and window opening were not tested.
