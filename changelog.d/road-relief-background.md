### Added

- RoadRelief3D: background_build makes a road's surface on a worker thread, for streets built ahead while the game runs (is_building(), built).

### Changed

- RoadRelief3D: builds faster; terms set to zero are skipped and the frame is looked up once per build.
