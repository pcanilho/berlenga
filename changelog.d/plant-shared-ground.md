### Added

- `VegetationField3D.get_stream_tiles()` (the tiles that stand) and `get_stream_ground_stats()` (how often tiles share the ground they are placed over).

### Fixed

- `VegetationField3D` streaming: after a respawn or a fast travel the ground stood bare for over ten seconds. Tiles now share the ground they are placed over, come nearest and in view first, and those of the place left behind are dropped. Every plant stands where it did.
