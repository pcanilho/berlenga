### Added
- `PhysXHair3D.lod_strands_per_pixel`: hair that is small on screen places, shadows, sorts and draws only the strands the picture can show, in raster and path tracing, and moves the same at any size.

### Changed
- `PhysXSkinnedCloth3D` and `PhysXHair3D`: all the cloth and hair in a scene is simulated side by side on the GPU, with far fewer waits, and hair is sorted in about a third of the passes. Hair resting on a cloth follows it without a frame's delay.
