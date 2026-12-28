### Fixed
- `StreetWater3D`: a new `resolution` while running no longer prints "Attempted to free invalid ID" (the old map was freed while materials still showed it).
- `GPUParticlesCollisionHeightField3D`: a field drawn while a mesh in it was still loading is drawn again until it is whole. With `UPDATE_MODE_WHEN_MOVED` rain fell through that mesh until the field moved.
