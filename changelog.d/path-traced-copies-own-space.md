### Fixed
- Path tracing: the copies of a MultiMesh without colours or custom data run `vertex()` in their own space, as in raster. A varying made from `VERTEX`, or from the copy's origin, held the place in the whole MultiMesh when the material moves its vertices or the MultiMesh is merged (#1148).
- Path tracing: `ASSEMBLY_MATRIX` and `INSTANCE_ID` are a merged MultiMesh copy's own, so trees in one MultiMesh keep their own crown tones, and `fragment()` reads the node's `MODEL_MATRIX`, as in raster (#1148).
