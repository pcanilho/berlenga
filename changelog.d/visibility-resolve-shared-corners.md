### Changed

- The Forward+ visibility resolve runs a material's `vertex()` once per pixel and triangle instead of three times: the four pixels of a block each work out one corner and share it.
