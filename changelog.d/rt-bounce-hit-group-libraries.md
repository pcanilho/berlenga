### Fixed

- Path tracing: switching `rendering/pathtracing/path_core` or the sample count no longer rebuilds every bounce hit group; they share their pipeline libraries with the other variants, as the camera's hit groups already did.

### Added

- Environment variable `BERLENGA_RT_LIBRARY_LOG`: one line per ray tracing pipeline library the driver builds, with its time, shaders, specialization constants and SPIR-V hash, to tell changed shaders from pipeline cache misses.
