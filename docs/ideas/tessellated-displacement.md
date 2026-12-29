# Tessellated displacement: fine rock and ground relief as real geometry

Status: research and design, 6 Dec 2026. Follows [mega-geometry.md](mega-geometry.md) and
[partitioned-tlas.md](partitioned-tlas.md). Roadmap item approved 6 Dec: "displacement micromaps on clusters for fine
rock and ground detail in PT".

## Why not displacement micromaps

- `VK_NV_displacement_micromap` is still a provisional (beta) extension, and NVIDIA has archived its sample:
  "The NVIDIA RTX Mega Geometry technology supercedes displaced Micro-Meshes"
  ([vk_displacement_micromaps](https://github.com/nvpro-samples/vk_displacement_micromaps)).
- The cluster extension takes opacity micromaps per cluster but has no displacement field
  (`VkClusterAccelerationStructureBuildTriangleClusterInfoNV` in the Vulkan headers): DMM can't go on clusters.
- What NVIDIA points to instead is tessellation with displacement generated into clusters every frame
  ([vk_tessellated_clusters](https://github.com/nvpro-samples/vk_tessellated_clusters),
  [RTX Mega Geometry announcement](https://developer.nvidia.com/blog/nvidia-rtx-mega-geometry-now-available-with-new-vulkan-samples),
  and [RTXMG](https://github.com/NVIDIA-RTX/RTXMG) for subdivision surfaces in D3D12). That is what we build.

## Sources

- **vk_tessellated_clusters** (NVIDIA, Vulkan): per frame, cull clusters, compute per-edge tessellation factors from
  projected edge length, take each triangle's pattern from a precomputed tessellation table (≤ 11 segments per edge,
  ≤ 128 triangles a pattern), split larger triangles recursively, displace the generated vertices, and instantiate one
  cluster template per pattern (templates built once at init for every pattern). Low-tessellation triangles are
  batched into "combined templates" (64 independent 1x1x1 triangles, or 16 2x2x2 patches whose lower configurations
  collapse edge midpoints) so a frame doesn't instantiate thousands of one-triangle clusters. The same lists feed mesh
  shaders for raster. Only primary-visible instances are tessellated (the sample notes shadows of off-screen instances
  change as they come into view).
- **Brian Karis, [How to tessellate](https://graphicrants.blogspot.com/2026/02/how-to-tessellate.html)** (Feb 2026,
  the table UE5 builds and uses): factors per edge from the undisplaced edge length projected to pixels over a dice
  rate (UE default 2 px), so neighbours agree without talking and there are no cracks; displacement only after dicing;
  patterns from intrinsic remeshing, sorted factors (under 20% of the permutations stored); splits with a wide
  branching factor, `SplitFactor = min(TessFactor / MaxDiceFactor, MaxSplitFactor)`; boundary barycentrics quantised
  symmetrically so shared edges match bit for bit.
- **Unreal Engine Nanite Tessellation**
  ([docs](https://dev.epicgames.com/documentation/unreal-engine/nanite-virtualized-geometry-in-unreal-engine)):
  "dynamic programmable displacement ... using a displacement map or procedural material", from a material
  Displacement output. Hardware ray tracing still traces Nanite's fallback mesh by default, so UE's path tracer does not
  see the displaced detail. Ours will.

## Where it applies here

- Ground: `TerrainMaterial3D` layers already carry scanned height textures (`TerrainMaterialLayer.height_texture`,
  used today only for height blending). Each layer needs a displacement range in metres; it comes from the scan's
  published data (physical size and height range) under the real-data rule, and a layer without one stays flat.
- Rocks: `RockField3D` stones and cliff beds, whose materials have scanned height maps the same way.
- Not plants: their detail is already geometry, and they are on the cluster path for wind.

## The fork's design

1. **A material displacement output.** Shaders write `DISPLACEMENT` (metres along the normal) in `vertex()` (done
   6 Dec: every renderer declares it, raster ignores it, the path tracer's material entry records `displaces`).
   `TerrainMaterial3D` writes its layers' blended height times each layer's scanned range; rock materials the same.
   No bound is declared: cluster BLASes compute their own bounds, and dicing runs inside a distance, not by culling.
2. **Dicing in compute, per frame.** For surfaces with displacement inside the dicing distance: per base triangle,
   edge factors from projected undisplaced length over `rendering/pathtracing/displacement_dice_rate` (2 px), the
   pattern from a tessellation table built by us (Karis's method; vk_tessellated_clusters' open table format), recursive
   splits past 11 segments. Generated points are barycentrics of the base triangle.
3. **Displacing.** A compute variant of the material's `vertex()` (the same code the path tracer's hit shader already
   re-runs on interpolated inputs, [displaced-hit-varyings.md](displaced-hit-varyings.md)) runs on each generated point
   and writes the displaced position.
4. **Clusters.** One cluster template per table pattern plus combined 1x1x1 / 2x2x2 templates, instantiated over the
   generated vertices into the cluster BLAS path that already exists (RTClusters), rebuilt every frame and written into
   the partitioned TLAS's global partition.
5. **Shading.** Hits map a cluster triangle back to its base triangle and barycentrics (cluster ID + pattern), so the
   material shades at the displaced point with the base triangle's varyings, as in the sample's hit shader.
6. **Raster (later).** The same lists drawn with mesh shaders, so raster and PT match at 100% crop.

## Step 3 in detail (6 Dec)

- **Jobs.** Each frame, surfaces whose material `displaces` within `rendering/pathtracing/displacement_distance` of
  the camera get a dice job (instance, surface, LOD). Others trace their plain BLAS as today.
- **Classify (compute, no material code).** Per base triangle: world positions from the mesh's vertex buffer and the
  instance transform; edge factors = undisplaced length projected at the nearer end's distance over the dice rate;
  edges over 11 split by the per-edge split factor (Karis), so subpatches meet their neighbours'; each (sub)patch looks
  up its pattern (`RTTessTable` on the GPU: patterns, triangles and vertices in one storage buffer). Output: patch
  records (base triangle, sub-triangle barycentrics, pattern) and a vertex count via an atomic.
- **Displace (compute, per displacing material).** Built like the hit groups: the material's `vertex()` with the
  path tracer's renames, inputs interpolated from the base triangle exactly as the hit shader interpolates them
  (`raytracing_custom_fragment_inc.glsl`), material uniforms and bindless textures from the same buffers. It writes
  `position + normal * DISPLACEMENT` per diced vertex. Its own uniform set holds only what it reads (geometries,
  materials, bindless textures, scene data, global uniforms), because RenderingDevice sets are per reflected format.
- **Build.** With clusters: one template per pattern (and the combined 1x / 2x templates), instantiated over each
  patch's vertices into a cluster BLAS per job (RTClusters' storage and scratch). Without clusters (lavapipe, other
  vendors): the diced indices and vertices build a regular BLAS, so the cloud can check dicing and displacement, and
  other GPUs still get the detail.
- **Shading.** Geometry data per job carries the patch records; the hit maps primitive -> patch -> base triangle and
  barycentrics, then shades as a hit on the base triangle at the displaced point.

## Step 3 revised: dice into a mesh, capture it (6 Dec)

The capture path already runs a material's raster `vertex()` on any point mesh that carries a surface's inputs (the
tetrahedral cages capture their corners this way), and hit shaders already shade captured meshes from their own
attribute buffers. So the diced points become such a mesh instead of a new compute variant of `vertex()`:

- **Dice (compute, no material code).** Classify as above, then write every generated point's inputs into a per-job
  dice mesh in the source surface's attribute layout (uncompressed): position, normal and tangent, UV, UV2, colour and
  custom channels interpolated from the base triangle at the point's barycentrics, and the diced triangles' indices.
  Capacity per job comes from the surface's projected bounds over the dice rate squared; a job over its capacity
  coarsens its rate (a budget, as Nanite's tessellation does) rather than drop triangles.
- **Displace = capture.** The capture draw runs over the dice mesh with the vertex count the dicing wrote (indirect),
  so every material's `vertex()`, uniforms, globals and textures apply unchanged, and `DISPLACEMENT` moves each point.
- **Build.** Unused capacity is written as inactive triangles (NaN positions, which the Vulkan spec makes inactive),
  so the BLAS (or cluster BLAS) builds over the capacity without a readback.
- **Shading.** Hits on a diced job read the dice mesh's attributes like any captured mesh: no mapping back to base
  triangles is needed (step 4 folds into this), and varyings come from the same re-run of `vertex()` on rest inputs.
  One thing does go back to the base triangle since 23 Dec: the shadow ray's lift (docs/ideas/bump-terminator.md).
- **Formats.** Compressed source surfaces (octahedral-packed or quantized positions) are diced after decoding in the
  same compute pass; skinned and blend-shape surfaces dice their deformed vertex buffer.

## Step 3b: tessellated cluster templates (7 Dec)

Until now a diced surface's capture rebuilt a classic BLAS over the dice mesh's whole capacity every frame. RTX Mega
Geometry's answer ([vk_tessellated_clusters](https://github.com/nvpro-samples/vk_tessellated_clusters), last updated
Nov 2026) is to build a cluster template
per table pattern once, then every frame only instantiate templates over the generated vertices and build one cluster
BLAS from the instantiated clusters, which skips the BLAS builder's spatial sort. The dice mesh already holds that
layout: every sub-triangle record's pattern has its vertices contiguous in table order and its triangles contiguous at
its first triangle. So, with `rendering/pathtracing/displacement_clusters` (off until the 4090 A/B) on a device with
`VK_NV_cluster_acceleration_structure`:

- **Templates, once.** Two per table config (the pattern and its mirror, since mirrored patterns are written with
  swapped winding), one single triangle (a base triangle left whole) and one combined template of 64 independent
  triangles (as the sample's combined low-tessellation templates): 574 templates from 16-bit pattern indices, with
  cluster ID 0.
- **Cluster lists, in the dice pass.** A new pass after the split writes one entry per run of 64 base triangles that
  are all whole (the combined template over their corners), else one per whole base triangle; the emit pass adds one
  entry per sub-triangle record (pattern, mirror, first vertex, first triangle). Counts come from an atomic, never read
  back.
- **Instantiation.** When the capture's positions are copied for the trace, a pass turns the list into the driver's
  instantiation records over those positions, with the entry's first triangle as cluster ID offset (so
  `gl_PrimitiveID + gl_ClusterIDNV` is the dice mesh triangle, and hit shading reads the dice mesh as before), and the
  bottom-level record. The instantiation reads its count from the GPU (`srcInfosCount`, new in
  `RD::ClusterBuildInfo::count_buffer`), into implicit storage sized for the job's capacity; one bottom-level build
  then makes every diced job's cluster BLAS, traced through `blas_create_from_cluster()`.
- **Without the extension** (lavapipe, other vendors) or with the setting off, nothing changes.
- **Checked on lavapipe (7 Dec)** with `BERLENGA_DICE_CLUSTER_CHECK=1`, which makes the dice passes write their lists
  on any device, reads them back and rebuilds every listed cluster's triangles from its template's indices plus its
  first vertex: on docs/bench/dice (`--pt`, `--coarse`, `--mm=4`, and a 64 px dice rate where every run of base
  triangles takes the combined template) every written dice mesh triangle came out of exactly one cluster, at its own
  index, with the same three indices (0 mismatched, 0 uncovered, 0 doubled). Raster and the plain-BLAS path are
  unchanged (`--mm` raster still identical to the earlier build). The builds themselves need the 4090.
- **Later:** the sample's 2x2x2 combined templates for the many two- and three-triangle patterns at low factors, and one
  instantiation for every job (needs a shared record array with a single GPU count).

## Steps

1. Tessellation table (done 6 Dec): NVIDIA's open table from vk_tessellated_clusters (Apache-2.0, built with Karis's
   method), vendored in `thirdparty/nv_tessellation_table`, read through `RTTessTable` (lookup of any factor order by
   rotation and mirror). Tests check all 286 patterns: they cover the triangle counter-clockwise, and edge k carries
   exactly its factor's equal segments, so neighbours meet without cracks.
2. `DISPLACEMENT` output and `displacement_max` in the shader language; `TerrainMaterial3D` and rock materials write
   it from layer height and the scans' ranges.
3. Compute dicing (classify, split, emit), table templates, instantiation into RTClusters. First part done 6 Dec:
   `RenderRaytracing::_dice_prepare` / `dispatch_dicing` (render_raytracing_dice.cpp, raytracing_dice.glsl) dice every
   displacing mesh instance surface with uncompressed vertices each frame (count, budget scale, emit, draw arguments),
   capture the dice mesh with an indirect draw and rebuild its BLAS in place. Settings
   `rendering/pathtracing/tessellated_displacement`, `displacement_dice_rate` (2 px), `displacement_triangle_budget`.
   The dice mesh's buffers are bound to the pass, not only addressed, so the render graph orders the capture draw and
   the index copy after it. Lavapipe check: a 4 m plane of 32 triangles traces the same relief as its 8192-triangle
   version. Splitting done 6 Dec: a base edge takes up to 176 segments; a triangle past 11 is cut into an N x N grid
   of sub-triangles whose corners on base edges snap to that edge's exact points (so neighbours with another N still
   meet), one record per sub-triangle, emitted by an indirect dispatch. Lavapipe: the 32-triangle plane's silhouette
   matches the 8192-triangle reference to 13 pixels in 61,000 (edge noise), no holes, smooth shadow edges. Still to
   do: skinned sources, cluster templates per pattern. Compressed sources done 6 Dec (d0bc7eea): they dice into an
   uncompressed mesh, and captures drawing another surface decode with that surface's bounds and UV scale. Dice
   meshes are sized from the triangles they needed a few frames before (x1.25, power-of-two steps, shrinking after 60
   quiet frames), the view's `displacement_triangle_budget` shared out in proportion.
   MultiMesh copies done 6 Dec: per copy, as NVIDIA's tessellated clusters tessellate per instance. Each view picks the
   copies whose mean edge (scaled bounds' area over the triangle count, at the bounds' nearest distance) spans more
   than the dice rate, largest first, at most `displacement_multimesh_copies` (64). Each gets a dice job and a capture
   entry of its own: the capture draws the dice mesh as that one instance (indirect draw, first instance = the copy,
   so vertex() reads its transform and custom data), the BLAS is rebuilt in place every frame, and the TLAS takes it
   under the MultiMesh's transform with that copy's record as instance data. The merged capture of the whole
   MultiMesh collapses those copies to its dead point (a skip list in the capture parameters) and is taken again when
   the set changes. Lavapipe (docs/bench/dice, `--mm`): a field of 16 or 144 copies of 32 triangles traces the same
   relief as copies of 8192 (silhouette within 0.3%, mean difference 0.5 to 1.3 of 255 against 7.9 with dicing off).
   Copies are separate objects, so a diced copy next to an undiced one does not share its edge (fine for rocks, which
   don't touch as meshes; terrain is mesh instances).
   `DISPLACEMENT_SPACING` (read-only, vertex()) done 6 Dec: in the diced capture, the metres between generated points
   at the point's distance (the dice rate's footprint); 0 elsewhere (raster and plain captures sample at the mesh's
   own vertices, whose spacing the material knows). Materials filter their height to it (a band-limited height, LEADR
   style), so PT gets every detail the dice rate can hold and nothing finer to alias. Lavapipe: a 10 cm ripple gated
   on it appears in the diced trace.
4. Hit-shader mapping back to base triangles.
5. PC A/B: valley ground and cliff close-ups, raster vs PT at 100% crop, perf_gate.
6. Raster path. Done 6 Dec as compute dicing plus an indexed indirect draw (the GPU-tessellation-by-compute scheme of
   Khoury, Dupuy and Riccio, "Adaptive GPU Tessellation with Compute Shaders", GPU Zen 2, 2019; Nanite tessellation
   also dices in compute, then rasterises in its own compute rasteriser): the renderer owns the dicer
   (`RTDisplacementDicer`, render_raytracing_dice.h), dices the view's displacing mesh surfaces before the raster
   passes and every pass (depth, shadows, colour) draws the dice mesh with the index count the dicing wrote, so the
   material's vertex() displaces the same points the path tracer captures. Lavapipe (docs/bench/dice): the
   32-triangle plane rastered matches the 8192-triangle one to 52 pixels in 256,000 (6,060 with dicing off).
   MultiMesh copies in raster (6 Dec): the same selection as the path tracer; the diced copies draw from their dice
   meshes as their own instance (first instance = the copy), the rest as ranges of instances around them (one
   indexed indirect draw per range, per LOD level and shadow surface), so no copy is drawn twice. Lavapipe, 144
   copies: the coarse field matches the dense one to 251 pixels (mean 0.10 of 255; 0.38 with dicing off at this
   density). A mesh-shader path stays the later option if the indexed draw's vertex cost shows on the 4090.

   Crowds (28 Dec): copies with instance bones (`bones_per_instance`, baked animations) displace at their mesh's own
   vertices, after the pose, and are never diced: raster, Mobile and the path tracer alike. Dicing one means posing the
   mesh first, a buffer of vertices and a dice job per figure and frame, which is what a crowd avoids. A figure close
   enough to need it belongs on a Skeleton3D, whose deformed vertices are diced. `DISPLACEMENT_SPACING` is 0 on them;
   the flag that says "diced" shares its bit with their bone count, so the shader reads it on lone meshes only.
   Lavapipe, 15 bent stems of 5 bones: 53 dB against skeletons in raster, 50 path traced (docs/bench/crowds
   states.tscn, case `undiced`).

## Emit pass registers (8 Dec)

MODE_EMIT held the base triangle's three points and the sub-triangle's three corners as `Point p[3]` / `sp[3]` (34
floats each) indexed at run time, so RDNA3 kept them in scratch: 256 VGPRs, 79 KB scratch, 8526 instructions (RADV
null device, RADV_FORCE_FAMILY=navi31, VK_KHR_pipeline_executable_properties). Only arrays indexed by constants become
registers (Mesa nir_opt_split_array_vars / nir_lower_vars_to_ssa; Collabora, "Optimizing memory access in NIR", 2026),
and spills cost occupancy (AMD GPUOpen, "Occupancy explained", GPC 2024). Every generated point is now a recipe (three
base indices, weights, exact or blended) and each attribute is built with selects just before it is stored, with the
same operations in the same order: 228 VGPRs, 0 scratch, 0 spills, 8182 instructions. Picking whole Points with selects
alone still spilled 143 VGPRs; re-reading the base points per vertex was worse (16k instructions). Parity:
BERLENGA_DICE_HASH=1 prints an order-independent hash of each dice mesh (split records reserve slots with atomics, so
raw buffers differ run to run); dice bench plane, --compressed and --mm hashes equal before and after.

## On main, and the forest demo's rate controller (20 Dec)

Re-cut onto main as step 3 of the NVIDIA forest demo port (docs/ideas/mega-geometry-forest.md): the dicer, splits,
`DISPLACEMENT_SPACING`, sizing, MultiMesh copies, raster dicing and dice-only cluster templates (main has the RD
cluster API but not RTClusters). Dice skip lists share the capture record word lists (binding 2); dice items run
every frame in the scheduler.

Bug found on the way: a dice mesh is added zero-filled, so past `cluster_culling_min_triangles` main queued a raster
cluster build of it (22 s on a 4-core cloud box) that held the only low-priority worker the capture pipeline's
compile waits on; dense displacing meshes (over ~4k diced triangles) never captured and traced flat. Dice meshes are
now marked `MeshStorage::mesh_set_no_clusters()`. Lavapipe, docs/bench/dice PT: 32-, 4050- and 8192-triangle planes
all trace the relief.

Rate controller: NVIDIA's vk_forest_ray_tracing (2c1831f8, Apache-2.0) `TerrainVk::applyTessellationRateAdaptation`
keeps the terrain's generated vertices near a target with one global pixels-per-segment rate: it holds while usage is
within 60-90% (every change re-tessellates everything, which shows as shimmer), settles to 70-80% at most 1% a frame
(usage ~ 1/rate^2), x1.3 past 95% or on a pool overflow, bounded to 1-256 px. Here the same law runs on
`displacement_triangle_budget` with the dice read-back's total (every 8 frames; between read-backs the last total is
carried to the current rate by the square law), bounded below by `displacement_dice_rate` (never finer than the
quality asked for) and above by 256 px. The per-surface share and the dice shader's own coarsening stay as the
overflow guard (the demo leaves holes there; we coarsen). `BERLENGA_DICE_RATE_STATS=1` logs each change.

## Terrain displacement (forest demo port step 3c, design 20 Dec)

What the demo does (vk_forest_ray_tracing `terrain_tessellation.h`, `terrainSampleTriplanarDisplacementMultiForGeometry`):
each material corner's zero-mean displacement map (normalised once on the GPU, `normalize_displacement.comp.glsl`)
is read triplanar at three fixed octaves with a mip from the footprint `distance / tessRate` (the on-screen vertex
spacing, so a rate change resamples a smooth surface instead of making detail crawl), plus a rock-only macro octave,
blended bilinearly between the four material-map corners, at one fixed base scale for every material.

What we have that the demo lacks: real ranges. The scan manifest (art-src terrain/layers/scans.cfg) gives each scan's
`displacement` (metres over the height map's range) and `midlevel` (the height map's value at the undisplaced
surface), read on 13 Dec from each scan's Poly Haven reference .blend (its Displacement node). dark_rock_02 0.175 m
at 0.64, rocks_ground_02 0.2 at 0.4, forest_ground_06 0.05 at 0.45, gravelly_sand 0.08, sand_03 0.02, rock_face_03
0.15, dry_ground_01 0.1, and so on. The engine does not read these keys yet.

Design:
1. `TerrainMaterialLayer.displacement` / `displacement_midlevel`, read by `load_scan_set` from those keys (0 = none:
   grass_001 has no reference).
2. The layer blend's own displacement in metres, sum b_i (h_i - mid_i) D_i / total, with the same height-blend
   weights the colour uses (overlay scans mixed by their masks as their heights are). Computing the blend in vertex()
   would duplicate the whole fragment blend; it is already computed once per texel by the virtual texture's bake.
   So the bake writes it to a fifth output (`BAKE_OUTPUT4`), stored in an eighth atlas (BC4 compressed, R8 raw;
   +0.5 byte a texel, ~20 MB at the default 24 x 24 pages), encoded over +-0.25 m (2 mm steps).
3. vertex() reads that atlas at the vertex with the footprint of `DISPLACEMENT_SPACING` (the dice rate's spacing,
   so the page level is the band limit, as the demo's footprint mip), and writes `DISPLACEMENT` along the
   heightfield normal. Raster and path tracer dice the same points (raster dicing). Where no page is baked the
   coarser level's value serves (the coarsest is always baked), so detail fades in, never pops from flat.
   Faces past the pages' max slope keep the cliff relief they already have (no layer displacement there yet).
4. `NORMAL` stays the undisplaced one: the scans' normal maps already shade this relief (as Nanite displacement keeps
   the material's normal map); the geometry adds silhouette, contact, occlusion and shadow.
5. Check: rocks bench close-up, raster vs PT at 100% crop, on vs `tessellated_displacement=false`; cost on the 4090.

As built (20 Dec, lavapipe, rocks bench `--world --world-size=512 --view=scree --no-rocks --overlay-scans=0`):
- The bake's relief on scree pages spans about -4 to +5 cm (rocks_ground_02: 0.2 m at midlevel 0.4, height-blended
  with its neighbours), so at a standing eye (1.7 m, 5 m off) on vs off differ in 274 of 130k pixels. From a low,
  grazing eye (0.35 m, 2 m off, 640x360) the skyline's silhouette carries the gravel's bumps, raster and path traced
  alike; the rest of the frame matches (PT mean 76.5 vs 77.0: the relief's own self-shadowing, 4 spp noise aside).
- Bug found on the way: until the first read-back of the needs, every displacing surface took its first-guess
  capacity (16 x its triangles, up to budget / 8) at once, unbounded in sum. A terrain of many chunks went several
  times past `displacement_triangle_budget` and ran the cloud box out of memory (15 GB, killed at the first PT
  frames; off peaked at 11 GB). Now a new or growing capacity takes at most the budget's room left in the frame
  (the proportional share-out from the last frame's total still applies on top); a surface left short coarsens its
  rate until its need arrives. On after the fix peaked at 10.9 GB, the rate controller then settling as before
  (frame 10 usage 1.17 -> x1.3).
- Cost on the 4090: pc-jobs next-batch-ptlas.md section 3.

## Valley memory growth on the 4090 (22 Dec, A9 run, V_r1_e1)

The valley raster launch was killed for VRAM growth (6.5 to 12.2 GB). When the shots started, the dicer made a dice
mesh for every terrain chunk with relief displacement in view, 375 of them, far chunks included. Each dice mesh copies
its source's base triangles uncompressed, so they took 3.8 GB at once (mesh category 4.0 to 7.9 GB, Mesh vertex /
attribute / index +375 buffers). Two fixes:
- A mesh instance is diced only while its mean triangle edge spans more than the dice rate at its bounds' nearest
  point, the test MultiMesh records already passed (`_dice_select_records()`, now `_dice_edge_pixels()`); a diced
  one keeps its dice mesh down to half the rate. Past the rate dicing adds no points, so nothing is lost.
- The base copy counts against `displacement_triangle_budget`: a new dice mesh past the budget waits (the surface
  draws undiced, as on its first frame), so the dice meshes' memory stays bounded whatever the scene.
Lavapipe dice bench `--row=40` (40 separate 4 m planes going away, raster): dice meshes 40 to 2 (Mesh vertex 99.5 to
6.0 MB, dice records 64.5 to 4 MB), GPU 352 to 102 ms. Stills: the far planes match (their edges are under 2 px);
1.2% of pixels differ, on the near shadow edges where the third plane is now drawn from its source.
The unnamed storage + index buffers that kept growing after that (about +400 and +200 MB a minute) are not dice
buffers (those are named "RT dice ..."); their sizes match cluster builds (index, table and local buffers, unnamed).

## Room for the eye (23 Dec)

The relief stands up to 25 cm off the ground, and nothing but the picture knows it. An eye nearer to the ground than that
was inside the raised surface, whose back faces are culled: the ground opened to the sky in ribbons (valley relief run,
the eye 12 to 15 cm off a cliff).

What others do: Call of Duty's terrain displacement does not move the collision either and is therefore kept small
(Etienne, Advances 2023, https://advances.realtimerendering.com/s2023/index.html). Unreal's tessellation leaves collision
alone too; users lower the displacement's centre by hand until feet fit
(https://forums.unrealengine.com/t/tessellation-breaks-landscape-collision/2297570). A short search of 2024 to 2026 talks
found no newer published answer. Lowering the relief until it never rises above the collision would leave every plant,
stone and prop placed on the ground floating over it.

Ours: `displacement_fade()` also keeps the relief under half the point's distance from the main camera. A surface whose
points move by at most half their distance from the eye never reaches it, so an eye outside the undisplaced ground stays
outside the raised one. With 25 cm of relief this touches ground within half a metre of the eye alone; the relief keeps
its shape there and is lower. Raster, shadows and the path tracer's captures share the function; undiced path traced
surfaces are captured again as the eye moves near them (`get_fade_stamp()`). Only shaders that declare
`displacement_max` have it, and not orthogonal views. Feet still sink by the relief's height at most.

Kept shadow maps count every such material as following the main camera, whether or not its own vertex code reads it, so
no shadow of relief from an earlier eye position stays behind. The bound holds at the vertices: a surface that is not
diced (over the triangle budget, or not eligible) keeps its full relief on corners half a metre or more away, and a long
triangle between them can still pass over an eye lying on the ground.

Check: docs/bench/dice `--coarse --bound --over=0.15`, the eye 10 cm under the relief's tops, raster and `--pt`: exits 1
when the sky shows along the frame's lower edge. In the Precheck.

## Displacement fade (23 Dec)

Dicing followed the edges' size on screen alone. The terrain's base edges are about a metre long, so they span the
2 px dice rate out to several hundred metres and ground far off was diced for centimetres of relief no pixel shows.

Technique: Unreal's Nanite displacement fade. `FDisplacementFadeRange` holds two sizes, "How large the max displacement
should be, in on-screen pixels" when the fade begins and when it ends
(https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/FDisplacementFadeRange); clusters under the
end size are not tessellated, which Epic calls the most important setting for a tessellated material
(https://forums.unrealengine.com/t/nanite-tessellation-performance-considerations/2688900). Ours:
- The bound is the shader's own `uniform float displacement_max` (mesh units), so vertex(), the capture and the dicer
  read one value. Without it nothing fades. `TerrainMaterial3D` fills it from its layers, overlays and surfaces: the
  largest `displacement * max(midlevel, 1 - midlevel)`, at most the 0.25 m its pages hold.
- `rendering/pathtracing/displacement_fade_start_pixels` 4, `displacement_fade_end_pixels` 1 (0: no fade). Epic's pages
  do not state Unreal's defaults; these are ours: at the end size the whole relief spans a pixel at most.
- The relief is scaled by `displacement_fade()` (scene_data_inc.glsl) before dicing stops, so nothing pops where it
  does. An edge is left whole once its nearest point is past the end distance, tested alike from both of its triangles
  and never split on the side of a surface whose box is past it, so no cracks and no lone points along that side.
- Every pass takes the main camera's distance, as the dicing does. In Unreal a shadow line can show between clipmap
  levels in the fade region (https://forums.unrealengine.com/t/clipmap-shadow-line-when-using-displacement-fade/2708782):
  not possible within a frame here, since each cascade draws the same faded relief.
- A path traced surface that displaces at its own vertices (undiced) is captured again as the camera moves through its
  fade range (`get_fade_stamp()`), and is rebuilt when it stops being diced.

Check: docs/bench/dice `--coarse --row=30 --bound --height=0.1 --eye=1.7 --fade-check`, judged by
tools/dice_fade_gate.py in the Precheck. Lavapipe, 640x360: diced surfaces 30 to 6; raster near ground 0 px changed, 53
px in the frame (0.023%, single pixels on the silhouette); fade off and on again 0 px. Path traced: on against off
35.3 dB, on against on again (noise alone) 35.7 dB.

Outside the view (23 Dec): the dice rate goes by distance, so ground beside and behind the camera was split as finely as
the ground in view, and at a standing eye that is most of it. NVIDIA's forest demo eases its terrain's off-screen
tessellation to a fifth between 1.3 and 2.5 times the frame's half size (vk_forest_ray_tracing,
shaders/terrain/terrain_tessellation.h, `TESS_OFFSCREEN_FACTOR`: that geometry "is still needed for RT shadows /
reflections / GI, but doesn't need pixel-density tessellation"). Ours, `displacement_off_view_scale` 5, eases over the
angle past the view's sides once the whole edge and its relief are outside (`edge_off_view()`: our base edges are a
metre long and can run from behind the camera into view). Only where the material bounds its relief.
The camera's back counts as a fifth side: in a 20 degree view the ground straight behind is only 10 degrees past the
others. `DISPLACEMENT_SPACING` widens by the same factor at the point's own direction (`dice_off_view()`), so relief that
is sampled five times coarser is also filtered for it, and its shadows don't crawl as the camera turns.
Its other limit, a smallest edge of 1 to 5 cm, is left out: it would drop near relief the scans hold.
