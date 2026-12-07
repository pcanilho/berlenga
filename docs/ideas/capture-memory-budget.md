# A memory budget for captured plants in path tracing

7 Dec 2026, frame graph thread.

## Problem

Wind-animated plants are vertex-captured, so each copy in a MultiMesh chunk keeps its own positions, normals and BLAS
(merged MultiMesh entries). The 4090 rerun on fd7d944c showed the bamboo meadow's buffers growing ~60 MB a frame
for 270 frames, from 12 GB to 28.5 GB. Past ~24 GB, frames jumped from 165 to 230-340 ms.

It is not a leak. RT_MEM_STATS on the lavapipe grass meadow shows 3285 merged entries built by frame 35, then their
previous-position buffers, flat at 3.49 GB. The bamboo meadow holds about 2,500 chunks. Each is first-built when the
dynamic build budget (500k triangles a frame) reaches it, about one a frame, and nothing caps the total. Mega
Geometry's merge cut (b19f2f86, 508d5ccb: attributes and indices once per chunk, one rest block) shrinks each chunk,
but the total still grows with the plants in view.

## What engines do

- Unreal Engine: world position offset in ray tracing is evaluated only near the camera
  (r.RayTracing.Geometry.StaticMeshes.WPO.CullingRadius; the performance guide gives 120 m). Instanced components
  leave it off by default because "each instance effectively gets its own BLAS". Streamed ray tracing geometry
  lives in a capped pool (r.RayTracing.ResidentGeometryMemoryPoolSizeInMB). Dynamic updates are capped per frame
  (r.RayTracing.DynamicGeometry.MaxUpdatePrimitivesPerFrame).
  https://dev.epicgames.com/documentation/en-us/unreal-engine/ray-tracing-performance-guide-in-unreal-engine
- Indiana Jones and the Great Circle (NVIDIA, 2025): dynamic vegetation BLASes are refitted, not rebuilt, and
  compacted, which brought the Peru scene from 1027 to 606 MB. OMMs have a fixed 128 MB budget.
  https://developer.nvidia.com/blog/path-tracing-optimizations-in-indiana-jones-opacity-micromaps-and-compaction-of-dynamic-blass
- AMD, Gruen et al., HPG 2026 (DOI 10.1145/3820014): tetrahedral cages. The dense geometry stays static and shared,
  and only the cage moves. Their scene went from ~80 GB to 1.7 GB. This engine has it as rendering/pathtracing/tet_cages
  (docs/ideas/tetrahedral-cages.md).
- NVIDIA, van Antwerpen et al. 2026 (DOI 10.1145/3820021), real-time path tracing of massive dynamic foliage: a
  partitioned TLAS, clustered LOD and OMMs (Mega Geometry, its own thread).

## Design

rendering/pathtracing/vertex_capture_memory_budget_mb (0: a quarter of the device's video memory budget, at least
1 GB; -1: no cap). Once a frame, before the views are planned, the estimated size of every captured far-rest surface
in view and beyond the rest distance is summed. Per copy that is 20 bytes a vertex and ~64 bytes a BLAS triangle.
Over the budget, the surfaces are sorted by distance, and from the distance where the sum passes the budget on,
surfaces in view rest: no capture, and they follow tetrahedral cages (Paulo's pick, 7 Dec), whether or not
tet_cages is on. The shared rest mesh stands in until a cage is built. Off-view resting is unchanged (cages only with
tet_cages).
While the budget is exceeded, merged entries unused for 30 frames are freed instead of waiting the cache's TTL
(3600 frames).

Only far-rest surfaces move. A surface whose rest mesh is not a stand-in (a grass blade's unit strip) is never
rested by the budget, so nothing is skipped. Those need cages or a smaller per-copy size if they ever fill the
budget alone.

Paulo's pick (7 Dec card): shrink first (Mega Geometry's cut), then cages past the budget. Cages cost trace time
(bamboo with tet_cages: 250 against 166 ms on the 4090, 7 Dec), so cage traversal cost is the next lever.
