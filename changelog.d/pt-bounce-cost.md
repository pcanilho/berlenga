### Added
- Path tracing: first-bounce paths the radiance cache can answer end before the hit material runs (setting `rendering/pathtracing/radiance_cache_before_material`, on by default) (#440).
- Path tracing: `RAY_PATH_FOOTPRINT` fragment built-in, the ray cone footprint widened after a diffuse bounce, for material level of detail on bounce rays (#440).
- TerrainMaterial3D: `bounce_lod` picks the ground's detail level from the bounce ray footprint in path tracing (on by default) (#440).
