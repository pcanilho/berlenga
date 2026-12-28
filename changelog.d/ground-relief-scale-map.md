### Changed

- Terrain: the near ground's vertices on cliffs and banks read how far the relief may push them from a small map of what the landscape already worked out, instead of sampling the relief eleven times in every pass (`rendering/terrain/material/relief_scale_from_map`, on). Path traced hits on the near ground too.
- Terrain: passes that keep only depth (shadow maps, the depth prepass) no longer work out the near ground's relief normal.
