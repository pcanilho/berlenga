### Changed
- Path tracing: changing the sample count keeps every hit group: only the ray generation shader compiles again, instead of every custom material's hit group (minutes on large scenes, on the render thread when async_shader_compilation is off).

### Fixed
- Rendering: the pipeline cache's size checks and saves no longer run under the rendering device's lock, so a long pipeline compile on another thread no longer holds the render thread while the cache is read.
