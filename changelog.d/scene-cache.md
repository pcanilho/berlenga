### Changed
- The world cache keeps its pieces across rebuilds that leave the generators alone (its key is the generator source code, not the executable), evicts least recently used pieces first, and reports per-stage hits, misses and compute time in `TerrainGenerator3D.get_world_cache_stats()` (#458).

### Added
- Plants built on their own (`PlantGenerator.generate_variants`, `make_bamboo`, `make_bamboo_edge`) load from the world cache on later launches (#458).
