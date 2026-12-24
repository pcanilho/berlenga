### Fixed

- GrassField3D: a tile keeps what it knows of the ground under its undergrowth's shade (undergrowth_field) between its fills, and marks of the last flood are no longer looked for on ground far above any wave. New performance counters `grass_shade_grids`, `grass_shade_grids_kept`, `grass_flood_maps` and `grass_flood_maps_dry`.
- GrassField3D: blades stand on the ground's new heights after TerrainDataMap3D has baked it again.
