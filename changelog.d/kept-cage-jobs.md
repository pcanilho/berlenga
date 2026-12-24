### Changed
- Path tracing: copies of plants bent through tet cages stay on the GPU between frames, and only the ones that change are sent again (`rendering/pathtracing/persistent_instances`)
