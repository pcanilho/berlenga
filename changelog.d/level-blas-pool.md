### Added

- `rendering/streaming/level_blas_pool_mb` (0, off): the path tracer's cached cluster LOD level acceleration structures live in one fixed buffer, the levels unused longest giving way when it is full. New memory category `level_blas_pool`.
