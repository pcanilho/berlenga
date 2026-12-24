### Added
- Path tracing: a limit on the memory of new acceleration structures per frame, nearest first (`rendering/pathtracing/blas_build_memory_budget_mb`, 0 picks it from the GPU's memory). After a camera jump far geometry appears over a few frames instead of all at once.
### Fixed
- Path tracing: running out of video memory while building acceleration structures no longer prints an error per surface or gives up on their opacity micromaps; what is missing is built once there is room.
