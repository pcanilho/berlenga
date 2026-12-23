### Added
- `RenderingServer.global_shader_parameter_set_region()`: tells the path tracer which part of the world a global shader uniform's field reaches, so surfaces outside it keep their traced geometry when it changes.

### Fixed
- Path tracing: a landscape with a `GroundSurface3D` no longer has its geometry captured and refitted again and again while nothing on it moves.
