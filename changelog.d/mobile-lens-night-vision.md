### Added
- Mobile renderer: natural vignetting (`CameraAttributes.natural_vignetting`, on for physical cameras) and night vision (`CameraAttributes.night_vision`), as on Forward+. They cost nothing while they are off.

### Fixed
- Night vision with FXAA: the edges FXAA smooths no longer keep their daylight colour.
- `RenderingServer.sky_bake_panorama()` and `environment_bake_panorama()` wrote half precision pixels into a full precision image, which some drivers turn into a wrong or black picture: water's far mirror and the sky in baked lightmaps took it.
