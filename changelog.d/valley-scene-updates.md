### Fixed

- `VegetationField3D` streaming its tiles sent its far colour and forest floor maps as new textures twice a second, which rebuilt the materials of the whole ground and marked every piece of it as changed (30 ms frames in a large valley). It also read its canopy map back from the GPU each time.

### Changed

- `WeatherMap3D` keeps the season it works out for a height, a metre at a time, until the climate moves. Trees near the camera, falling seeds and leaves walked the same year again on every read.
- `GrassField3D` sweeps its storm lodging grid in two seconds of weather time instead of twelve frames.
- `Landscape3D` hands its chunks' height ranges to the ground's virtual texture only after heights changed, not every 30 frames.
- `PhysXWaterSurface3D` looks for spray on the shore and on crests every fourth frame in calm water too, and sends no breaker records while nothing breaks.
- `--gpu-profile` prints its table in one write, so the frame that prints it is no longer 18 ms longer on Windows.
