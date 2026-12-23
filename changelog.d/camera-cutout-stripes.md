### Fixed
- Path tracing: the camera cut-out (`BaseMaterial3D.camera_cutout`) no longer leaves stripes where a surface lies close behind one that opens, and passes up to 32 surfaces along a camera ray instead of 4 (#750).
