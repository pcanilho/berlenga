### Fixed

- Path tracing: the camera cut-out (`BaseMaterial3D.camera_cutout`) keeps the exact distance of each surface it opens. It was rounded to 6 cm, so a ray often met the same wall again and could skip an object that should stay visible in the opening.

### Changed

- Path tracing with shader execution reordering: each surface the camera cut-out opens costs one traversal, not a reorder and a closest hit.
