### Changed

- TerrainMaterial3D compiles `ground_deform_patch` in: ruts, prints and mud leave every ground shader but the patch's own, a fifth to a quarter of the path tracer's ground hit shader. No picture change.
- Path tracing: rays past a diffuse bounce use a hit shader of their own where a material reads `RAY_IS_DIFFUSE` (`rendering/pathtracing/diffuse_hit_groups`, on). TerrainMaterial3D leaves its overlays' fine noise, normals and glints out there and keeps their means; mirrors keep everything.
