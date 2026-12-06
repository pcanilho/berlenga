### Added
- Path tracing: the pipelines a project traced are recorded and built during the next launch's first frames, so the first traced frame is traced instead of drawn raster while they compile (rendering/pathtracing/precompile/recorded_variants, on; RenderingServer.RENDERING_NOT_READY_PIPELINE_PRECOMPILE while they build) (#442).
- Path tracing: new materials' hit groups compile in parallel, so they are traced sooner after they appear (rendering/pathtracing/precompile/parallel_hit_groups, on) (#442).
