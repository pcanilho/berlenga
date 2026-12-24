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

## Measured bytes (8 Dec)

The estimate undercounted. On the bamboo meadow (lavapipe, RT_MEM_STATS with real sizes) a captured merged entry took
8.9 MB of BLAS and 3.2 MB of buffers against the 20 + 64 B estimate: about 2.8x. A non-compacted ALLOW_UPDATE BLAS is
larger than a compacted one, the previous positions were not counted, and BVH sizes differ by driver. So a 4 GB budget
admitted about 11 GB, and video memory kept rising ~70-80 MB a frame while the plants within the budget distance were
captured for the first time (the 4090 showed the same slope, 7 Dec, 28.5 GB at frame 270 without a cap).

Unreal's resident ray tracing geometry pool (r.RayTracing.ResidentGeometryMemoryPoolSizeInMB) counts what the BLASes
really take. So does this budget now: each frame, the resident captured merged entries' vertex and previous-position
buffers plus their BLAS's size as the driver allocated it (RD acceleration_structure_get_memory_size; the compacted
size once dynamic compaction has run) are summed against the same entries' estimates, and the ratio (0.25 to 16,
kept until 16 MB of estimates exist) scales every candidate. The budget then holds in real bytes on any device, and a
compaction win lets more plants keep their capture. RT_MEM_STATS prints ratio and measured_mb.

Captures the budget cannot rest were not counted either: far-rest surfaces of instances whose nearest point lies within
the rest distance, and shaders without rt_vertex_far_rest. They are now reserved out of the budget first (estimate x
ratio), and only the room left goes nearest-first to the rest; when they fill it alone, every far-rest surface in view
past the rest distance rests. Bamboo meadow: 3.1-3.5 GB estimated are reserved, 2.8 GB of them plant cells of ~80
copies whose nearest corner is within 10 m (the whole cell counts as near), 0.3-0.5 GB never-resting shaders.
RT_MEM_STATS prints reserved_mb (near, never rest) and, every fourth print, the eight biggest as RT_MEM_RESERVED.

Next (not built): rest per merged chunk or per copy rather than per instance, so the far copies of a near cell can
rest; the cell's chunks are copy-ordered, so this needs spatially sorted copies or a per-copy rest split.
Deferred (8 Dec): at the 4090's default 6 GB the bamboo reserve (~3.3 GB estimated, x the measured ratio) fits, so
this only buys capture quality for farther plants, not the memory bound. The capture draw covers every copy anyway; a
split needs chunk bounds from copy transforms that GPU-written MultiMeshes don't keep on the CPU. Revisit if a PC
log shows reserved x ratio near the budget (RT_MEM_STATS reserved_mb, ratio).

## Near plants join the budget (14 Dec)

The 4090 bamboo meadow (build B, 14 Dec) held 1,922 captured merged chunks, about 9.4 MB each: 9.7 GB of BLAS and
8.4 GB of vertices against a 6 GB budget, and the frame went past 24 GB (DLSS RR OutOfVRAM). Of those, 1,916 were held
(traced, not refreshed that frame), so the 30-frame free never reached them. The cloud repro (lavapipe, RT_MEM_STATS=1)
showed why: the reserve was 19.6 GB estimated, 19.5 GB of it "near". A plant instance (a cell of about 80 bamboo
copies) counted as near when its box came within the 10 m rest distance, and a near instance kept every copy's
capture whatever the budget did. Never-resting shaders (grass blades) were 0.2 GB.

Shipped path tracers keep animated plant geometry far smaller. NVIDIA's massive dynamic foliage (van Antwerpen et
al., HPG 2026) turns plants past an animation cutoff into rigid instances. Unreal evaluates world position offset in
ray tracing only within a culling radius (r.RayTracing.Geometry.StaticMeshes.WPO.CullingRadius). Indiana Jones' dynamic
BLASes take 0.6 GB in all after compaction (NVIDIA, 2025).

So near far-rest surfaces are budget candidates too, nearest first; only shaders without rt_vertex_far_rest stay
reserved. Past the budget distance, a near surface rests in view or not, on its tetrahedral cages, which keep the sway
(Paulo's 7 Dec pick). The automatic budget is a sixteenth of the device's video memory budget, 256 MB to 1 GB (1 GB on
the 4090), the evidence-based target of the meadow VRAM work. RT_MEM_STATS still prints the near bytes, now as
candidates (`near candidates`), and RT_MEM_RESERVED lists the biggest near instances too.

Next: capture only the copies within the rest distance inside a near instance (copy positions classified on the GPU,
a capture capacity sized from the count a few frames before, as the dicer sizes its meshes), so the closest plants
keep their exact sway while the rest of their cell takes cages. Unreal does the same per instanced mesh: it simulates
world position offset in ray tracing for at most r.RayTracing.Geometry.InstancedStaticMeshes.SimulationCount instances
(capped at 256), bucketed by camera distance (a 5 m cluster radius), off by default
(r.RayTracing.Geometry.InstancedStaticMeshes.EvaluateWPO 0; engine source, InstancedStaticMesh.cpp,
GetDynamicRayTracingInstances). Built only if the 4090 rerun shows the cages' trace cost or look needs it.

## Weighed only as far as it reaches (24 Dec)

The budget is worked out once a frame from every instance in the ray list, and the walked grass bench asks for about
sixteen times what it gets. Only the nearest captures decide where it runs out, so `_update_capture_budget_records()`
now takes a limit: a quarter past last frame's distance. An instance beyond it whose captures may all rest is left out
unread. That answer is kept on the instance (`rt_budget_rests`) until its `rt_generation` changes. Surfaces that never
rest, and those split by record, are weighed at any distance, since they take room first or refresh their split.

The result is the same as weighing everything, as long as the distance found lies within the limit: what was left out
sorts behind it. When it does not (the budget grew, a camera cut, plants removed), the frame weighs everything after all.
`BERLENGA_PERSISTENT_VALIDATE=1` works out both each frame and prints an error where they differ.

Grass bench, path traced, clocks running, camera walking, lavapipe without GPU work: 3,780 of 26,604
instances weighed a frame, no frame of 900 weighed everything (`rt_budget_whole`), and no difference in a walk of 300
timed frames with the check on, nor while it settled before them. The step went from 6.0% to 2.2% of the main thread's
samples. Not timed on a GPU yet. Where the budget holds everything there is no limit, and the step costs what it did.
