### Added

- Spatial shaders: `GROUND_BOUNCE` and `GROUND_SUN`, the light the ground round a surface reflects onto it (raster, Forward+ and Mobile).

### Fixed

- Raster ground: faces that lean over their own foot, such as the undersides of fallen blocks, were pure black. They now take the sky and sun light the ground round them reflects.
