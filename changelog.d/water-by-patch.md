### Added

- PhysXRiver3D: `may_hold_water_in()` tells whether a box may hold any of the river's water.

### Changed

- WorldWater: a batch of height reads leaves out the waters with none in its box, so the ground, grass and rain round the camera cost less where it is dry.
