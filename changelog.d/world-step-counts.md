### Added

- The landscape and grass benches print `WORLD_STEP` lines: how many leaves and seeds moved, how often and in what time, and how many river lookups were refused at once. (#972)

### Fixed

- `PhysXRiver3D`: a river that turns almost straight back no longer reports water far away from the turn, and refuses far places as fast as any other. (#972)
