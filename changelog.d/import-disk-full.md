### Fixed

- An import that cannot write its files (a full disk) says so, keeps the previous imported file, is tried again on the next scan, and `--import` exits with an error. It used to leave cut-off textures behind and report success.
