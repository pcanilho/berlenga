### Fixed
- PhysXWaterSurface3D: with `physics/physx_3d/water/settled_uniforms` on, a scene asks for the same water shader on every run and every machine, so a list of shaders baked ahead holds the one a phone draws. (#1256)

### Added
- `PhysXWaterSurface3D.is_shader_ready()`: true once the water is drawn with the last shader it makes, for a loading screen to wait on. (#1256)
