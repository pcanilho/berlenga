### Changed
- The pipeline cache keeps one file per shader instead of one per engine build. Builds share the files of unchanged shaders, less of it stays in memory, and once it reaches rendering/rendering_device/pipeline_cache/max_size_mb the shaders unused for the longest make room. On phones the limit is 128 MB (max_size_mb.mobile).

### Fixed
- A pipeline cache that reached its size limit was no longer saved, so every later launch compiled the newest pipelines again.
- Windows: renaming a file over another replaces it in one step, so a program killed meanwhile no longer loses both.

### Removed
- The project settings rendering/rendering_device/pipeline_cache/kept_builds and seed_from_previous_build: every build now shares the cache.
