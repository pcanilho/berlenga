### Changed
- `RainFall3D`, `SnowFall3D`: walking in rain or snow no longer redraws everything round the camera from above in every frame. The field that stops the drops moves in steps of 4 m and is kept between them.
- `GPUParticlesCollisionHeightField3D` (Forward+): the copies of a MultiMesh outside the field are not drawn, and meshes take the level of detail that fits its texels.
- `GPUParticlesCollisionHeightField3D` that updates every frame: what sways in place by a declared `vertex_motion_bound` stays in the kept layer, and MultiMeshes that come and go have it drawn again every 30 frames at most.
