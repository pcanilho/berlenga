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
GetDynamicRayTracingInstances). Built on 24 Dec, below.

## The nearest copies, by triangles (24 Dec)

Setting: `rendering/pathtracing/vertex_capture_triangle_budget` (400,000; 0 as before; read every frame).

On the 4090 the blowing bamboo meadow reached its 1 GB with the plants of a budget distance of 1.2 to 2.9 m, yet captured
6.4 to 7.3 million triangles: an instance is a cell of 66 to 96 copies, and one copy that near captured them all.
`dynamic_blas_update_triangle_budget` (1.5 million) let 36 of 150 groups refit a frame, so near plants moved about every
fourth frame, and capture and refits cost their full budget each frame all the same.

So the copies of a MultiMesh are budgeted one by one, by the triangles that have to be reshaped each frame:

- Nearest first over all MultiMeshes, until the budget is full. A MultiMesh's copies are looked at only when its box is
  nearer than the budget may reach (best-first search over two levels), so a frame looks at a few hundred copies, not at every
  plant. A copy that was captured last frame counts as a tenth nearer, so two at the edge don't trade places. Inside
  several boxes at once the one whose middle is nearest goes first. The nearest copy is always captured.
- The others of the same MultiMesh follow their tetrahedral cages. This is Unreal's
  r.RayTracing.Geometry.InstancedStaticMeshes.SimulationCount with a better fallback: there the instances past the count stand
  still.
- A plant's leaf sprays (`mesh_set_parts`) count with their stem and switch with it, then sway with its cage
  ([resting-parts-sway.md](resting-parts-sway.md)). A bamboo is 94 % sprays.
- The capture holds the listed copies side by side (RTCaptureDraw::record_list, as for owner records). Its hits read copy k's
  instance data as record k, so those records are packed the same way in a buffer of the view: no new binding, no new flag, no
  shader change.
- A plant eases from one to the other over 0.3 s, at the wind's pace. A cage bends a stem in straight pieces, and all sprays of
  a plant hang on one pose without a swing of their own, so a bamboo 8 m away jumped by 3 px (7 m/s) to 5 px (14 m/s) of a
  1080-line picture on the frame it changed over, twice what the wind moves it in 1/60 s. `capture_ease.glsl` blends the captured
  points and normals toward where the cage has them: the tet that holds the point at rest, moved by its captured corners, or the
  plant's pose for a spray. Both captures also write their points at rest while a plant is on its way. Leaving plants come on
  top of the budget, until they pass half of it (one always may); if more leave at once, the farthest change without easing. This
  keeps the shape continuous, as the geomorphs of terrain levels do (Hoppe 1998), where a dithered crossfade would trace two plants.
- The motion vectors of a captured plant follow the plant, not its place in the list: when the set changes, last frame's points are
  copied to where each one is now, and a newcomer has no motion that frame.
- Cost on the CPU: none while the same copies are captured. The MultiMesh keeps its slot in the ray tracing structure
  ([persistent-instances.md](persistent-instances.md), "Captured in part") and is entered again when the set changes.
- What stays as before: a MultiMesh without cages (skinned, transparent, displaced, moving records), one whose cages are not
  built yet (it is captured whole and counts as pending), and a scene whose plants all fit.

Checked on lavapipe. 57 bamboos (`docs/bench/plant_pose --many=5`, 1.5 million): 18.1 to 1.2 million captured triangles. One
bamboo captured and one caged in the same MultiMesh: 1.10 px off raster of the 40.8 px the wind moves them, all captured
1.13 px. 60 tinted columns (`docs/bench/cages --face-grove --tint --mode=rest --triangles=50000`): the 11 nearest captured, each
column in its own colour; the caged ones differ from full capture by the cages' own error (about 1 px at full detail, the level
rule of [cage-lod.md](cage-lod.md) past that). Not timed on the 4090 yet.
`docs/bench/plant_pose --changeover=picture` freezes the wind and lets one bamboo change over: every step differs from the frame
before by 20 levels of 255 (RMS), about half a pixel, and the last by 2, where it was 30 after steps of 5 with only the leaves
eased in their shader. `--changeover=motion` changes the captured set and its size: the vectors show no movement, as with all captured.

Counted in the bamboo meadow (`docs/bench/grass --bamboo-shot --weather --wind=7,0 --day=200`, default settings, lavapipe, surfaces shaded in
part with `BERLENGA_PT_HIT_WORK=1` so it fits a 16 GB machine): 965 MultiMeshes of plants, with the wind running (the bench stops
its clock at `--frames`; counts after that are of a still meadow). Until its cages are built a MultiMesh is captured whole:

| Frame | Waiting for cages | On their cages | Split by copy | Thousand vertices by copy, drawn / held | Plants captured whole, drawn / held | Grass tiles, drawn / held |
|---|---|---|---|---|---|---|
| 10 | 956 | 7 | 2 | 400 / 237 | 1,910 / 4,875 | 275 / 8,677 |
| 50 | 352 | 568 | 33 | 472 / 308 | 969 / 3,148 | 604 / 942 |
| 95 | 0 | 926 | 22 | 407 / 272 | 188 / 171 | 1,290 / 2,037 |
| 105 | 0 | 932 | 16 | 429 / 190 | 135 / 224 | 1,328 / 1,998 |

(Counted before the cages came sooner, [tetrahedral-cages.md](tetrahedral-cages.md); they are all there by frame 40 since.) Then
about 0.6 million plant vertices are captured a frame, and a third to a half of the plants' captures wait a frame or two: the
grass tiles near the camera, 3.3 million vertices, take most of what `dynamic_blas_update_triangle_budget` lets a frame refit.
Fewer rows a blade for the rays was looked at and left (24 Dec). The largest distance between a six segment blade and one of
three, over every lean the wind gives it, is 2 to 3% of its height: for a 0.6 m blade under one pixel (1080 lines, NVIDIA's limit
in their HPG 2026 foliage paper) only from 10 to 17 m on. The tiles captured lie within 6 m, where it is 2 to 4 pixels.
`RT_MEM_STATS=N` prints these counts: `RT_COPY_SPLIT` (MultiMeshes by state) and `RT_CAPTURE_REACH` (captures drawn and held
back, by why they are captured), with `cages_queued` beside the cages.

## Read only where it can matter (24 Dec)

Both budgets are worked out once a frame from every instance in the ray list, on workers, and that is bound by cache
misses. Most instances have no say in it. What an instance could ask is now read once and kept on it (`rt_budget_kind`)
until its `rt_generation` changes, and `_update_capture_budget_records()` leaves out:

- instances without a surface to capture;
- those out of view and past the rest distance whose captures may all rest: they rest already;
- past the memory budget's distance, those that rest as a whole. The limit is a quarter past last frame's distance. What was
  left out sorts behind it, so the result is the same while the distance found lies within it; when it does not (a camera
  cut, plants removed), the frame reads everything after all (`rt_budget_whole`).

A MultiMesh in view is listed at any distance under the triangle budget, to rest on its cages or to wait for them. Surfaces
that never rest are always read, since they take room first. The instances are also fetched ahead of their turn.

`BERLENGA_PERSISTENT_VALIDATE=1` works the budget out again from every instance each frame and prints an error where a
distance, the number of MultiMeshes by copy or by record, or of those waiting for cages differs.

Grass bench, path traced, clocks running, camera walking, lavapipe without GPU work (counts and processor shares only):

- 7,372 of 26,602 instances read a frame. The step went from 6.5% to 5.0% of the main thread's samples. No difference with
  the check on while the scene settled and in a walk of 300 timed frames.
- With `vertex_capture_triangle_budget` 0 the memory budget decides alone, and the limit does most: 3,780 of 26,604
  read, 6.0% to 2.2% (measured before the triangle budget was joined). With the triangle budget on, that meadow stays within its
  memory, so there is no limit to use.
- No frame needed the second pass, not even with the camera jumping 40 m a frame inside the meadow. Not timed on a GPU.

## The list the budget leaves behind (24 Dec)

The budget reads every instance of the view once a frame. It now also lists those with a surface that could rest on an
animated cage (`cage_instances`; a flag of the instance, found when its surfaces change), and `_collect_cage_captures()` asks
only those, where it used to ask every instance again. On the valley's slope on a 4090 that was 200,000 instances for 3,632
captured surfaces (batch 6, 24 Dec). It is the usual split of a scene into compact lists by what a pass needs, as Unreal's
mesh passes have. When the budget did not run for a view (no cap, or a second view in the frame) every instance is asked.

What each surface needs (its layout, draw parameters and pose) is now worked out on the worker pool too, as if at the start
of the arena; the render thread only gives out the places, in the order of the instances.

Path traced meadow, lavapipe on 4 cores with no GPU work: 2,059 of 26,549 instances asked (`rt_cages_asked`), 2,154 surfaces
captured (`rt_cages_captured`). The step went from about 2.5 to
1.05 ms a frame ("cage corners" in the `RT_CAPTURE_PLAN_USEC` line). Not timed on a 4090.
`BERLENGA_PERSISTENT_VALIDATE=1` asks every instance as well and reports a list that lacks one.
