### Added

- Path tracing: `BERLENGA_CLUSTER_DRY_RUN=1` plans cluster acceleration structure work (streamed pages, CLAS records, level pool, hit streaming) on devices without the extension, for tests. The Precheck runs it.

### Changed

- Path tracing: cached cluster LOD levels built from streamed pages coarsen when the page pool is full.
- Path tracing: static copies of compressed meshes trace levels built from streamed pages too.

### Fixed

- Path tracing: static copies kept the first cluster LOD level they got (full detail while it loaded), whatever the camera did afterwards.
- Path tracing: cached cluster LOD levels no longer expire while static copies still trace them.
- Geometry streaming: quantized positions work with `gpu_page_clas_records` off.
