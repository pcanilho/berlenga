### Changed
- Path tracing: MultiMesh copies (plants, grass, rocks) trace as instances of their mesh's one shared BLAS by default (`rendering/pathtracing/multimesh_merged_blas_max_triangles` 65536 -> 256), with their top-level records, per-copy level of detail and off-screen cull written on the GPU (`rendering/pathtracing/gpu_tlas_records`, now on).
- Vulkan: acceleration structures built to be compacted keep their full-size storage in a memory pool of their own, so the space they free doesn't fragment the blocks other data lives in.
- `RD_MEMORY_REPORT` prints the free space inside allocator blocks as ranges (count, largest, mean).
