### Added
- Path tracing: cached cluster LOD levels of static copies (`rendering/pathtracing/cluster_lod_static`) are built from CLAS in the fixed CLAS pool when cluster acceleration structures are on; levels share resident page groups and are freed after 120 unused frames.
