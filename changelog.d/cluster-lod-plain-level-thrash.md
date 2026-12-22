### Fixed

- Path tracing: cached cluster LOD levels built as plain BLASes (cluster acceleration structures off on a device that has them) no longer free each other's BLAS between instances, which skipped path tracing every frame.
