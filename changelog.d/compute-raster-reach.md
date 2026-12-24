### Added

- `RenderingServer.get_perf_feature_counters()`: how many of the sun shadows' and of the depth prepass's triangles the compute rasterizer draws, out of all of them. `--verbose` prints why the hardware drew the others (`COMPUTE_RASTER_REACH`). (#1004)

### Changed

- The compute rasterizer also draws trees whose finest level has over 65,536 triangles: 95% of a meadow's shadow triangles instead of 85%. (#1004)
