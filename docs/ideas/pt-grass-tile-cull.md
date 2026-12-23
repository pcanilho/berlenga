# Whole grass tiles out of the path tracer's way

Status: **tried and dropped, 23 Dec 2026.** Grass bench on a horizon view, 336,381 resting blades: none left the TLAS off screen
at 0.5 degrees, and 5,172 (1.5%) moved to the camera-only lane at 180 lines, where 4 pixels span eight times the angle they
do at 1440. Most blades stand within 40 m, where a blade off screen still shades what is on it and shows in reflections, so a
limit wide enough to matter would change the picture. One instance per tile ([mega-geometry-forest.md](mega-geometry-forest.md)) removes the same cost
for every tile, near ones too. The code is in commit fb51f1e9ae.

23 Dec 2026. Follows [pt-tiny-far-cull.md](pt-tiny-far-cull.md) and [grass-rest-variants.md](grass-rest-variants.md); found by
[perf-feature-audit.md](perf-feature-audit.md).

## Problem

A resting blade is one TLAS instance, written on the GPU: 901,000 of them in the valley, 649,000 in the bamboo meadow (4090
logs, 23 Dec). `offscreen_record_cull` and `tiny_far_cull` never saw them: `multimesh_tlas_records.glsl` skips the first for
rest variants and has no test for the second, and no grass asked for the first.

## What others do (newest first)

- NVIDIA, *Real-Time Path Tracing of Massive Dynamic Foliage* (HPG 2026) and its sample
  ([vk_forest_ray_tracing](https://github.com/nvpro-samples/vk_forest_ray_tracing)): a partitioned TLAS with clustered levels
  and opacity micromaps; errors are bounded in screen space.
- Unreal Engine 5 ([Ray Tracing Performance Guide](https://dev.epicgames.com/documentation/en-us/unreal-engine/ray-tracing-performance-guide-in-unreal-engine)):
  culls instances by distance or projected angle, in front of the camera and behind (mode 3, 1 degree; City Sample 0.5),
  and culls parts that share a Ray Tracing Group Id as one. Its advice for grass is to leave it out of ray tracing.

The group test is the one that fits: a tile's blades are of one size and stand together.

## Design

`RenderRaytracing::tile_view()` decides for a whole tile, on the CPU, before it adds an entry, a job or a record:

- **None**: the tile's bounds lie wholly outside the cull band (the frustum widened 15 degrees a side) by more than the longest
  shadow a blade can throw into view, and its largest blade looks smaller than the angle its MultiMesh asks for
  (`multimesh_set_rt_offscreen_cull()`, 0.5 degrees for `GrassField3D`). The shadow margin is ten radii, or two radii times
  the lowest sun's stretch if that is longer.
- **Camera only**: the largest blade is under `tiny_far_cull_pixels` at the tile's nearest point, counting the sun's stretch.
  The tile's instances take the tiny lane's mask.
- **All**: everything else.

The largest blade comes from the GPU: `rest_records_compact.glsl` keeps the longest axis of record x `RT_REST_TRANSFORM` over the
live copies and returns it with their count. The variant's own bounds and the node's scale do the rest.

A mask of 0 per blade would keep the instance in the TLAS build and in traversal; a tile left out costs nothing. Tiles stay
listed and keep their records while they are out, so turning the camera brings them back in the same frame.
