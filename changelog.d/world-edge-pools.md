### Fixed
- `TerrainGenerator3D`: a waterfall's pool centred past the edge of the world no longer leaves a hole without a height inside it. Fallen blocks stood in it at no height, and each printed warnings ("Vector3 cannot be normalized").
- `RockField3D`: the points that seat a stone are made once for all worker threads; on a phone's processor a second thread could read them half made.
- `CaveNetwork3D`: the ground of an entrance by the edge of the world joins the landscape there (its slope was read past the edge, where there is none).
