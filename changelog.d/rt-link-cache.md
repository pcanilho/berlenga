### Changed
- Path tracing pipeline links go through the pipeline cache (rendering/pathtracing/precompile/cache_links), so a second launch of the same build can skip them, and the log splits library build time from link time (RT_LINK lines).
- The pipeline cache keeps the newest three builds' files (rendering/rendering_device/pipeline_cache/kept_builds) instead of only the current one, and a new build starts from the previous build's file (seed_from_previous_build), so two builds used in turn no longer wipe each other's cache and a new build's first launch reuses unchanged pipelines.
