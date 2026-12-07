### Added
- Path tracing: `rendering/pathtracing/radiance_cache_every_bounce` (off by default) runs the radiance cache at every bounce, as NVIDIA's SHaRC: paths read it at any rough surface past the first hit, and training paths record several surfaces and end in the cache, so cells hold light past the bounce limit.
