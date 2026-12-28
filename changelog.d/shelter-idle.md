### Changed
- `RainFall3D` and `SnowFall3D` leave their shelter height field alone while nothing falls: walking redrew every plant round the camera from above twice a frame, in dry weather too. Other `GPUParticles3D` near the camera no longer collide with that field in dry weather.
