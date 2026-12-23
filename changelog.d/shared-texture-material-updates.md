### Added

- `BERLENGA_FRAME_CPU_STATS=N`: every N frames, prints where a frame's CPU time goes (physics, process, frame setup and its steps, viewports, the wait for the GPU) and which shaders, parameters and nodes made materials and instances update.

### Fixed

- Several grass fields in one scene no longer make every plant material rebuild each frame. A shader global texture set more than once a frame is applied once, and only if it changed.
- Setting a material parameter to the value it already has no longer rebuilds the material's uniforms.
- Materials follow a shader global texture that was removed and added again in the same frame.
- Path tracing follows a material's array parameter that was changed in place and set again.
