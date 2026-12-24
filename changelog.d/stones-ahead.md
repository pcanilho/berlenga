### Added

- `RockField3D.request_obstacles()`: asks for the stones over a rectangle and has them placed on worker threads.

### Changed

- Plants, grass, the wind shelter and the damp rings round stones wait for their stones to be placed on worker threads: a frame no longer stops for seconds when new ground comes into reach on foot.
- The damp rings round stones read the ground's slope on a worker thread.

### Fixed

- `RockField3D`: a crash when the terrain was changed while the ground cover or frost map was being worked out on a worker.
