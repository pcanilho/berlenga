### Added
- Water mirrors the sun onto hulls, quay walls and the undersides of bridges, a moving net of light: `PhysXWaterSurface3D.reflected_light_enabled` with `BaseMaterial3D.water_light` on the surfaces it should reach. Off by default. Shaders use `BaseMaterial3D.get_water_light_shader_code()`.
- `sun_visibility_off_screen(world_position)` in spatial shaders: `sun_visibility()` for a point that may lie beside or behind the camera.

### Fixed
- Path tracer: a custom shader that calls `sun_visibility()` builds, and traces a ray toward the sun for it, through the clouds' shadow.
