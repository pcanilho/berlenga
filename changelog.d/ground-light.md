### Added

- Spatial shaders: `GROUND_BOUNCE` and `GROUND_SUN`, the light the ground round a surface reflects onto it, and `SKY_VISIBILITY`, the share of the sky's ambient light that reaches it (raster, Forward+ and Mobile).

### Fixed

- Raster ground: faces that lean over their own foot, such as the undersides of fallen blocks, were pure black. They now take the sky and sun light the ground round them reflects.
- Raster ground: the hills' sky occlusion no longer darkens the light of ray-traced GI, SDFGI, lightmaps and probes, which hold the hills already.
