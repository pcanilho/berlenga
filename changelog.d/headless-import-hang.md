### Fixed
- A headless `--import` can no longer hang on a texture: a WorkerThreadPool pump thread takes no other task while it waits, and Betsy hands compression to the CPU when there is no rendering device (#519).
