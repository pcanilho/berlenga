### Changed

- Forward+: water and refracting glass that the opaque scene hides whole are no longer drawn. The two refraction layers draw such a surface up to five times a view, and water behind a hill paid its waves per vertex each time. Tested on the GPU against the same frame's depth (`rendering/transparency/cull_hidden_refraction`, on). `BERLENGA_HIDDEN_DRAWS_STATS=60` logs how many draws and triangles were left out.

### Fixed

- `PhysXWaterSurface3D` and `PhysXRiver3D`: water no longer vanishes at the edge of the view when a raised `water_level`, the tide, a high swell or live water lifts it out of its culling box.
