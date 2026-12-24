### Added
- `RenderingServer.get_perf_feature_counters()` also counts, for the path tracer, the copies that `vertex()` moves by what a hit on them has to work out (`rt_moving_*`), and the copies whose light only a share of the shadow rays filters (`rt_thin_*`).
