### Fixed
- Geometry drawn from streamed pages (`rendering/streaming/raster_pages`) skips what is hidden behind other geometry at default settings, instead of only with the meshlet path on. `RenderingServer.get_perf_feature_counters()` counts it (`paged_surfaces`, `page_clusters_held_back`, `page_clusters_tested`, `page_clusters_hidden`).

### Changed
- `rendering/streaming/geometry_pool_mb` at `0` takes a twenty-fourth of the video memory budget (it was a forty-eighth), so a large landscape keeps its detail.
