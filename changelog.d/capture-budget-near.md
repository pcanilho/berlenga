### Fixed
- Path tracer: plants near the camera no longer bypass the vertex capture memory budget; captures are kept nearest-first and the rest trace their rest pose through cages, and the automatic budget is a sixteenth of VRAM, 256 MB to 1 GB (rendering/pathtracing/vertex_capture_memory_budget_mb) (#518).
