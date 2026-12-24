### Fixed

- Path tracing: `rendering/pathtracing/tiny_far_cull` also leaves out the copies of a MultiMesh that the GPU enters (`gpu_tlas_records`). They stayed in every shadow and bounce ray before.
