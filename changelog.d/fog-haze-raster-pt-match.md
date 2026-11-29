### Added

- Environment: `volumetric_fog_ground_ambient` lights volumetric fog with the sky's lower hemisphere (the ground) as well as its zenith, so fog over sunlit snow or dark ground matches a path traced medium. WeatherMap3D turns it on while it drives the fog.

### Fixed

- WeatherMap3D: the map-wide haze and precipitation fog volumes no longer thin out with distance from the camera (FogMaterial's edge fade ramped across the whole box); raster haze now scatters as much sunlight as the traced haze.
