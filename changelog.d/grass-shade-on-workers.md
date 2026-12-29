### Changed
- GrassField3D: the undergrowth's shade on a new tile (undergrowth_field) is worked out in the tile's worker task and no longer on the main thread. New performance counter `grass_shade_grids_worker`.
