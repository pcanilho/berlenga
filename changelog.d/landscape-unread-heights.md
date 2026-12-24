### Fixed
- `Landscape3D`: a stone or plant placed where a paged landscape's heights are not read yet no longer prints a warning for each probe of the ground ("Vector3 cannot be normalized"), thousands on a large world.
- `RockField3D`: the points that seat a stone are made once for all worker threads; on a phone's processor a second thread could read them half made.
