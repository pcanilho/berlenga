### Changed
- The pipeline cache keeps one file per shader instead of one per engine build. Builds share the files of unchanged shaders, less of it stays in memory, and once it reaches rendering/rendering_device/pipeline_cache/max_size_mb the shaders unused for the longest make room.

### Fixed
- A pipeline cache that reached its size limit was no longer saved, so every later launch compiled the newest pipelines again.

### Removed
- The project settings rendering/rendering_device/pipeline_cache/kept_builds and seed_from_previous_build: every build now shares the cache.
