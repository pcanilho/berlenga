### Added
- Path tracing: `rendering/pathtracing/shared_hit_lighting` (off): on devices with shader execution reordering, paths' hits evaluate their material in its own shader and are lit by one shader for all materials.
