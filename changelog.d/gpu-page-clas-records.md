### Added

- `rendering/streaming/gpu_page_clas_records` (off): cluster acceleration structure build records of streamed geometry pages are written on the GPU from the pages, one job per loaded group, instead of encoded and uploaded per cluster.
- Precheck step "smoke streaming self-tests": the geometry streaming, CLAS pool and page CLAS record self-tests on lavapipe.
