### Fixed
- Dynamic resolution no longer drops to its lowest scale for a few seconds when the GPU leaves a frame's timestamp unwritten, as on a Mali-G68 while a scene loads. Such a frame counts as not measured.
