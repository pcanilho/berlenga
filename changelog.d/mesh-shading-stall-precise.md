### Fixed

- Mesh shading: the mesh and vertex paths compute clip positions without fused multiply-adds (`precise`), so shadow maps drawn by either path match depth for depth.
- Mesh shading: meshlet builds wait until a surface has lived a few frames, run a few at a time, and a dropped surface's build is never waited on by the render thread.
- RockField3D: `build_area` prints its progress every 10 seconds on long builds.
