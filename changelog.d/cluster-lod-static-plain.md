### Fixed
- Path tracing: cached cluster LOD levels (`rendering/pathtracing/cluster_lod_static`) with cluster acceleration structures off build each level once on GPUs that support them, instead of rebuilding it for every instance every frame and skipping the trace.
