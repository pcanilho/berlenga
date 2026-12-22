### Added
- Geometry streaming: page draws of materials that move vertices in `vertex()` (plant sway) cull clusters by spheres grown by the reach the mesh declares in its custom AABB, without normal cones; with no declared box they still draw every listed cluster.
