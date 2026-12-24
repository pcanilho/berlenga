### Fixed
- Landscape3D: the GPU culls its clusters by how far the ground's material really moves them, a few metres, not by a third of the block (85 m on a block 256 m wide). Fewer triangles in the depth pass, the colour pass and the sun's shadows. `RenderingServer.mesh_set_motion_bounds()` now also holds under a material override if the instance states its own motion bound.
