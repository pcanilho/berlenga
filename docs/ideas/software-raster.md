# Software rasterizer for small triangles (Nanite-class step, 15 Dec 2026)

Owner: shadow thread (visibility resolve owner). Asked via the coordinator: Paulo wants every Nanite-class step built in
the cloud. Related: [visibility-buffer.md](visibility-buffer.md) (phase 2 resolve, on main as PR 541),
[gpu-driven-plants.md](gpu-driven-plants.md) (cluster culling, step 5), [geometry-streaming-pool.md](geometry-streaming-pool.md)
(cluster pages).

## Problem

Hardware rasterizers shade and test in 2x2 quads and set up every triangle at a fixed cost, so triangles near or under a
pixel waste most of the pipeline. Our worst views are exactly that: the valley's 4090 line printed a lane ratio of 2.84
at DLSS's 853x480, and scanned rocks and cliffs under cluster LOD keep triangles near the output pixel size, which is
under a pixel at the render size (the DLSS guide asks for that LOD bias). The visibility resolve (PR 541) already removed
the quad cost from shading. This step removes it from rasterization.

## What the field does (newest first)

- **Unreal 5.7 Nanite** (source walk-through, traceyang.com, Jun 2026; Karis et al. SIGGRAPH 2021): cluster culling
  decides per cluster from its projected edge length whether the hardware or the software rasterizer draws it. The
  software path is one compute kernel (`ClusterRasterize`) that fetches and transforms the cluster's vertices into shared
  memory, then rasterizes a triangle per thread with fixed-point edge functions (vertices 4.8, half-edge constants 8.16,
  so shared edges agree bit for bit), a top-left fill rule and only incremental adds in the inner loop. A triangle's
  box is capped at 64x64 pixels; larger ones belong to hardware. Each covered pixel does one 64-bit
  `InterlockedMax` of `(depth << 32) | (cluster << 7 | triangle)` into the VisBuffer64 (reversed Z, so max is
  nearest), which is the depth test and the write in one atomic. Hardware triangles write the same buffer from their
  pixel shader. A later pass emits scene depth, stencil and velocity from it. 5.7 moved the hardware path to mesh
  shaders. World position offset and masked materials take a programmable path (per-bin dispatch), which Epic calls
  costly.
- **NVIDIA vk_lod_clusters** (nvpro-samples, Apache 2.0, updated Dec 2026): `render_raster_clusters_sw.comp.glsl`,
  "a very basic implementation": one workgroup per cluster (up to 128 triangles), vertices to shared memory, one thread
  per triangle, float edge functions over the triangle's pixel box, `imageAtomicMax` on an `r64ui` image. Small clusters
  go to it when culling is on (`--swraster`, on by default); "it pays off where triangles approach pixel size, for
  example Zorah at 3840x2160".
- **CuRast** (Schuetz, Lipp, Kristmann, Wimmer, EGSR 2026): a CUDA software rasterizer for billions of triangles with a
  64-bit depth+ID atomic-min visibility buffer and three stages by size: one thread per triangle up to a 128 pixel box,
  a warp per triangle up to 4096, 64x64 tile parts past that. 2 to 12 times faster than the hardware pipeline on dense
  meshes, 7 to 13 times slower on sparse ones (Sponza). Rejecting triangles that cover no sample centre cut 102.5 ms to
  74.1 ms on the Zorah close-up: many tiny triangles fall between samples.
- **Background:** Burns and Hunt 2013 (visibility buffer); Pineda 1988 (edge functions); the Vulkan spec's
  rasterization rules (sample at pixel centre, top-left tie rule, implementation sub-pixel precision, 8 bits on
  NVIDIA and lavapipe).

Agreed points: the split is by projected triangle size per cluster; the software pass is a compute kernel per cluster;
the depth test is a 64-bit atomic max of depth over ID; hardware keeps big triangles, moving geometry and masked
materials.

## Design

1. **Which geometry.** Surfaces the visibility resolve takes (static, opaque, no discard, unskinned, single view, no
   MSAA) whose `vertex()` leaves `VERTEX` and `POSITION` alone, drawn by main's cluster culling (step 5: a mesh with a
   cluster table, `_mm_cluster_element()`). Nanite keeps world position offset off its software path for the same
   reason: the compute pass needs positions without running the material. Not MultiMesh in the first cut (the resolve
   does not take MultiMesh yet either).
2. **The split.** In `multimesh_cull.glsl`'s cluster test, a visible cluster of a software-eligible job estimates its
   triangles' screen size: the cluster's projected radius over the square root of its triangle count, in pixels at the
   render size. Under `software_raster_max_edge_px` (setting, default 2, as Nanite's cut sits near a pixel or two) it
   is appended to the SW cluster list (set 1 binding 57: instance, element, cluster) instead of counted into the
   hardware draw. Bigger clusters draw by hardware as now.
3. **The software pass** (`visibility_raster_sw.glsl`, compute), after the camera prepass, one workgroup of 128 per
   listed cluster:
   - Vertex fetch through the resolve's element table (set 1 binding 55: index format and address, position stream
     with its format, compressed AABB), transformed by the instance's transform and the view projection, the same
     matrices and the same float operations as the vertex stage (the raster path's `MODEL_MATRIX`, `VIEW`,
     `PROJECTION` products), into shared memory.
   - One thread per triangle: backface test as the pipeline's cull mode, snap to 8 sub-pixel bits (the hardware's
     precision, so coverage matches it), integer edge functions with the top-left rule, depth from the plane through
     the three vertices at each pixel centre, as the rasterizer interpolates it.
   - Each covered pixel: `atomicMax` on VisBuffer64 (set 1 binding 56, a storage buffer of `uint64_t` per pixel,
     `GL_EXT_shader_atomic_int64`) of `(depth bits << 32) | id`. Godot uses reversed Z, so larger is nearer, as in
     Nanite. The ID is the visibility resolve's: element (instance data index) and global primitive (cluster's first
     index / 3 + local triangle).
   - Box capped at 64x64 pixels (Nanite); a bigger triangle in a listed cluster is drawn anyway with a slow loop rather
     than lost.
4. **Seeding and emit.** Before the pass, a compute pack seeds VisBuffer64 from the hardware prepass (depth bits over
   the visibility IDs), so one atomic decides against both. After it, a full-screen raster pass writes
   `gl_FragDepth` and the ID attachment where the software triangle won (stencil-free: depth test greater, fragments
   discarded elsewhere). Everything after the prepass (Hi-Z, SSAO, the resolve, the colour pass's depth-equal test)
   then sees one depth buffer, as Nanite's emit pass gives it.
5. **The hardware ID for cluster draws.** Today a cluster draw loses the global primitive (gl_PrimitiveID restarts per
   indirect draw), which is why the resolve skips cluster-drawn surfaces. For a non-MultiMesh cluster draw the
   fill writes the cluster's first triangle as its first instance (the draw's instance count is 1), and the vertex
   stage of a visibility-ID prepass adds it to `gl_PrimitiveID`. That lets the resolve take cluster-drawn static
   surfaces whether hardware or software drew their pixels.
6. **Streamed pages (PR 546).** Page clusters (128 KB self-contained pages: 32 B PageCluster with 8-bit cluster-local
   indices, object-space float3 or quantized positions decoded by `mesh_page_quantized_position()`) come from
   GeometryPageRaster's traversal as (page address, cluster) pairs, not from main's cluster cull. The software pass
   reads a cluster through one accessor that takes either a main cluster row (index range into the mesh's cluster-order
   index buffer, positions through the element table) or a page pair (the `scene_forward_clustered_mesh_fetch_inc.glsl`
   helpers), so the page traversal can append small page clusters to the same SW list once 546 is on main. Clusters
   hold up to 128 triangles and vertices today; the pass is sized for 256 (the page format's u8 count).
7. **Switches.** `rendering/gpu_driven/software_raster` (off), `..._max_edge_px` (2). Env
   `BERLENGA_SW_RASTER=0/1`, `BERLENGA_SW_RASTER_ALL=1` (every eligible cluster software, for the parity check),
   `BERLENGA_VIS_STATS=1` adds `SW_RASTER clusters= triangles= pixels=`. Needs `shaderBufferInt64Atomics`
   (Vulkan 1.2 feature, enabled in the Vulkan driver when present; the pass is off without it).

## Proof

- Lavapipe parity: the same frame with the software pass on (all eligible clusters forced software) and off. The
  depth buffer and the visibility IDs should match except where two triangles tie on depth at a pixel (the atomic keeps
  the larger ID; the hardware keeps the first drawn), and the final image within the resolve's own floor (17 px, 1/255).
- Cloud cluster scene (/tmp/clustertest) and the valley trims of PR 541's check.
- 4090 line for plan-v25: the valley view, software raster off / on in one launch, prepass and frame GPU ms, lane
  ratio and the SW_RASTER line.

## As built (15 Dec 2026)

- Cluster split in `multimesh_cull.glsl` MODE_CLUSTER (job flag 16): a cluster wholly in front of the near plane, at most
  32 px in radius on screen, whose estimated mean edge (projected radius x sqrt(2 pi / triangles)) is at most
  `software_raster_max_edge_px`, is appended to the list at cull set 0 binding 15 instead of counted for a draw.
  The colour pass's re-cull never appends. Past the list's capacity clusters stay in hardware.
- Lone meshes drawn by clusters for the resolve (job flag 8, instance flag 17): the fill writes the cluster's first
  triangle as first instance, the vertex stage takes it back out of the instance index and the IDs carry it plus
  gl_PrimitiveID, so the resolve indexes the cluster index buffer. The resolve now takes these elements.
- `software_raster.glsl`: MODE_SEED packs the hardware prepass depth into a 64-bit buffer, MODE_RASTER takes one
  workgroup per cluster, one thread per triangle: the vertex stage's transform (doubles too), 8 sub-pixel bits rounded
  to even, top-left rule, clockwise front faces, z / w linear in screen space clipped to [0, 1], atomicMax of
  depth << 32 | (slot + 1) << 7 | triangle. `software_raster_emit.glsl` writes the won pixels' depth and IDs
  (y bit 30 set). A normal-roughness resolve variant (MODE_RENDER_DEPTH + MODE_RENDER_NORMAL_ROUGHNESS) fills those
  pixels' normals before SSAO/SSR read them; the colour pass's resolve shades them. All before the depth pyramid.
- Scene set 1 bindings 56/57 were not needed: the passes are their own shaders.
- Lavapipe, 640x360, 54 dense spheres + one near sphere + ground, TAA off, SSAO on, one frame each:
  cluster LOD on, edge 2 px: 126 clusters in software, 1 pixel differs (1/255) from software raster off.
  Cluster LOD off, every cluster that fits (BERLENGA_SW_RASTER_ALL=1): 2,641 clusters, 1 pixel differs (1/255).
- Not built yet: MultiMesh records, streamed page pairs (PR 546).

## Vertex reuse (16 Dec 2026, off by default)

Each thread used to fetch and transform its triangle's three corners, so a cluster of 128 triangles did 384 transforms
for at most 128 distinct vertices.
- Latest sources first: CuRast (Schuetz et al., EGSR 2026) still transforms per triangle and names "independently
  processing potentially shared vertices multiple times" as a cost, pointing at Nanite's per-vertex shared-memory pass
  as the improvement. Nanite (UE 5.7 source walkthrough, 2026) and NVIDIA's vk_lod_clusters
  (`render_raster_clusters_sw.comp.glsl`, `s_vertices`) both transform the cluster's own vertex list into shared memory,
  barrier, then rasterize one triangle per thread from local indices. Both need the cluster's local vertex list from
  the build; deduplicating at run time in shared memory (a hash per workgroup) is not what either does.
- As built: `_mesh_cluster_local_data()` (mesh_storage.cpp) runs after either cluster build (flat levels and the LOD
  hierarchy), on the worker: per cluster its distinct vertex indices in first-use order (at most 128, else the cluster
  keeps the per-corner path), and per triangle one uint of three 8-bit local corners plus the list length. Stored in a
  device-addressable buffer per level, `triangles + indices` uints (about 1.3x the cluster index buffer), only when
  `rendering/gpu_driven/software_raster` and `software_raster_vertex_reuse` are on as meshes load
  (env `BERLENGA_SW_RASTER_VERTEX_REUSE=0/1`). The job carries its address (uints 9-11).
- `software_raster.glsl`: if the cluster has a list, threads transform `lv = tid, tid + 128, ...` into shared
  `s_window` / `s_depth` / `s_behind`, `barrier()`, then each triangle reads its three corners from shared memory. The
  per-vertex maths is the same function as before, so the image does not change.
- Lavapipe, 640x360, the 54-sphere scene, every cluster in software (2,641 clusters): Software Raster stage median
  10.19 -> 8.57 ms and 10.80 -> 8.71 ms (two pairs, -16% / -19%), on vs off byte-identical. Cluster LOD on (126
  clusters listed): byte-identical, stage time unchanged (fixed seed and emit costs dominate). The 4090 decides
  (pc-jobs/next-batch-sw-vertex-reuse.md).

## Sources

- Karis, Stubbe, Wihlidal, "A Deep Dive into Nanite Virtualized Geometry", SIGGRAPH 2021 Advances.
- Nanite, End to End: Pipeline Walkthrough + Q&A (UE 5.7 source), traceyang.com/en/2026/06/11/nanite-end-to-end-pipeline-walkthrough-qa/
- NVIDIA nvpro-samples, vk_lod_clusters, shaders/render_raster_clusters_sw.comp.glsl (Apache 2.0), github.com/nvpro-samples/vk_lod_clusters
- Schuetz, Lipp, Kristmann, Wimmer, "CuRast: Cuda-Based Software Rasterization for Billions of Triangles", EGSR 2026,
  cg.tuwien.ac.at/research/publications/2026/SCHUETZ-2026-CURAST/
- Epic Games, "Nanite GPU Driven Materials", GDC 2024.
- Pineda, "A Parallel Algorithm for Polygon Rasterization", SIGGRAPH 1988.
- Burns and Hunt, "The Visibility Buffer", JCGT 2013.

## Longest-edge split (16 Dec 2026, off by default)

The split estimated a cluster's mean triangle edge from its projected radius and triangle count (a disc of T
triangles). Nanite keeps each cluster's edge length from the build (FPackedCluster `LODErrorAndEdgeLength`) and sends a
cluster to hardware once that edge, projected, passes `r.Nanite.MinPixelsPerEdgeHW` (32 px by default).
- As built: both cluster builders store the cluster's longest triangle edge (mesh units, float bits) in the table row's
  `range.z` (0: not stored, the estimate stays). With `rendering/gpu_driven/software_raster_edge_bound` (env
  `BERLENGA_SW_RASTER_EDGE_BOUND`, cluster job flag 32) the cull projects it at the cluster's nearest depth
  (`depth - radius`) and compares it with `software_raster_max_edge_px`, which then means the longest edge.
- Lavapipe, 54-sphere scene, image unchanged either way (1 px 1/255). Cluster LOD off: 2,609 -> 2,580 clusters listed at
  2 px. Cluster LOD on: at 2 px the longest edges of the hierarchy's clusters are all longer, 126 -> 0 listed; at 4 /
  8 / 16 px 127 / 158 / 163. The threshold for the longest edge is therefore not the mean-edge 2 px; the 4090 job
  sweeps 2-32 px on the valley rocks before any default.

## Moving plants in the sun's shadow maps (24 Dec 2026, on by default)

The clusters above are static opaque meshes in the camera's prepass. The meadow's cost is elsewhere: GPU-culled
MultiMeshes whose `vertex()` moves them with the wind, drawn into the sun's shadow maps and the depth prepass. On the
4090 (Nsight) these passes are held by the vertex stage: few vertex warps are in flight and each vertex is a long chain
of dependent work. Without the plants' motion the shadows went from 12.7 to 5.3 ms.

Counted (meadow, 1280x720, settled; triangles after the per-record cull, longest edge as the 99th percentile of each
level, in texels of its map):

| map (texel) | triangles | vertices per triangle | under 16 | under 32 | 64 to 128 | in levels of 16 triangles or fewer |
|---|---|---|---|---|---|---|
| 1.5 cm | 21.2 M | 1.4 | 72% | 87% | 8% | 23% |
| 2.9 cm | 7.0 M | 1.8 | 96% | 96% | 0% | 40% |
| 14.7 cm | 1.5 M | 1.7 | 99% | 99% | 0% | 58% |

### What the field does (2024-2026)

- Unreal 5.7 to 5.9, Nanite Foliage and the programmable rasterizer: World Position Offset runs in the compute
  rasterizer, a cluster's vertices posed once into group-shared memory, then its triangles; clusters over about 32
  pixels an edge go to the hardware. Virtual shadow maps draw through the same path.
- CuRast (EGSR 2026): small triangles in one compute stage, larger ones passed on to later stages by size.
- NVIDIA vk_lod_clusters: the same split, with 32 or 64 bit edge functions by triangle size.
- NVIDIA's mesh shader advice, and our own trial of it on the plants: a mesh path that culls nothing only repeats the
  vertex pipeline, and lost.

### Design

- `scene_compute_raster.glsl` includes the Forward+ vertex stage unchanged (`scene_forward_clustered_vertex_inc.glsl`,
  as the visibility resolve does) with its inputs and outputs as plain globals, and calls `vertex_stage_main()` with the
  instance the hardware would have given it. So the cull lists, the parts under records, the cascade of each record, the
  instance state and the emulated doubles are decoded by the one piece of code that already does it.
- A workgroup of 64 threads poses one meshlet of one copy (64 vertices, 124 triangles: the mesh shading path's meshlets,
  mesh_storage_meshlets.cpp), then each thread rasterizes triangles. Where a level is a single small meshlet it takes up
  to 16 copies, or the small levels would leave most threads idle.
- Triangles: the raster rules of `software_raster.glsl`, now shared (`software_raster_inc.glsl`), in 32-bit edge
  functions for boxes up to 126 texels, with each row's ends found from its edges (thin blades cover little of their
  box). Larger ones go, already posed, to a list the hardware draws. If the list is full, 64-bit edge functions.
- Depth: one 32-bit word a texel, `atomicMax`, reversed Z. After the pass's other draws a full-screen triangle writes it
  with the depth test on, so what the pass held already (kept layers, hardware draws) stays where it is nearer.
- One indirect dispatch per material and pass, as Nanite's raster bins. The meadow has 4,400 to 8,000 draws in a frame,
  and dispatches of a few workgroups each leave the GPU partly idle. The draws go to a table by address: what the push
  constant held, the meshlets, and the MultiMesh's buffers that its uniform set held. `MODE_COMPUTE_RASTER_COUNT`
  turns each culled indirect draw into its workgroups, summed within blocks of 64 draws; `MODE_COMPUTE_RASTER_ARGS` sums
  the blocks and writes the dispatch. A workgroup's 64 threads then find its block and its draw by comparing 64 sums at a
  time. Nothing is read back.
- Uniform sets: `ShaderStageSPIRVData::raster_set_layouts` lays a compute shader's sets out as the raster stages', and
  the Vulkan driver makes raster sets visible to compute, so the material's and the pass's sets are bound as they are.
- Meshlets are built at a surface's first use by the pass (`mesh_surface_want_meshlets()`), from its geometry read back
  over a few frames, so only plants that are drawn this way take the memory. Until then the hardware draws.
- A material's compute version compiles on a worker at its first draw; until then, or if it fails, the hardware draws.
- Left to the hardware: materials that discard, use alpha or write depth; streamed pages; levels whose
  triangles are over 64 texels on average; passes of few triangles; lamps' maps; and passes past 128 MB of depth words in
  all (`over_limit` in the stats: an 8192 atlas drawn in one pass is past it).
- MultiMeshes drawn by clusters: see the next section, whose cluster meshlets the shadow maps take too.

Setting `rendering/gpu_driven/shadow_compute_raster`, environment `BERLENGA_COMPUTE_RASTER=0/1` (CPU devices need the 1).
Turning the setting off at run time gives the hardware's draws back, so one launch can compare the two.
`BERLENGA_MM_CULL_STATS=1` prints a `COMPUTE_RASTER` line: passes, batches (dispatches), draws, memory, what was refused
and why.

### Checked

`docs/bench/compute_raster` on lavapipe, 960x540, the pass on against off: swaying tufts, flowers and sails past the
triangle limit, a mirrored node, boards, a cut-out material and clustered spheres. 35 of 518,400 pixels differ with four
cascades and 122 with one, scattered single pixels in both directions: texels whose centre lies on an edge, or depths one
rounding step apart. With the limit on lamps' maps lifted, a spot light standing among the plants differs in 26: the
perspective divide holds, and triangles that cross the near plane go to the hardware's list, which clips them. The
camera's depth pass below relies on it.

With `--patches=150` the same fields are strips, 300 draws in two dispatches: 43 pixels differ with four cascades, 116
with one.

### Levels that draw nothing

Counted on one meadow frame that draws all four cascades (640x360, defaults, every workgroup's work read back): 38% of
the 3.8 million meshlet copies posed for the shadow maps were a single triangle with three equal corners. A tree's twig
surface ends its ladder in such a level where the twig is too thin to show (`tree_generator.cpp`), so that
the surface keeps the same levels as its leaves. They were culled, listed, posed and thrown away one by one, in the
camera's depth prepass too.

- `MeshStorage` marks a level whose triangles all have two equal indices (`mesh_surface_lod_draws_nothing()`).
- A surface whose nearest copy is at such a level is left out of the render list, on Forward+ and Mobile.
- A MultiMesh whose far copies reach one keeps its cull job, but the job's last bands hold the number of the first empty
  one (`Job::flags`, bits 8-11): the cull drops those copies, and no draw commands are made for the bands.

The same frame of the meadow, before and after (`PERF_FEATURES`):

| | before | after |
|---|---|---|
| culling jobs | 6,366 | 4,831 |
| parts under the records of those jobs | 108.9 M | 79.0 M |
| parts tested one by one | 976,127 | 579,338 |
| parts drawn, all views | 3.38 M | 2.06 M |
| thousands of triangles for the shadow maps | 33,470 | 32,034 |

The empty levels also showed a fault: dots of sky in the crowns near the camera. A material without a `vertex()` of its
own shares the shadow material, and the camera's depth prepass then drew the shadow mesh at the level picked on the
surface. A twig's shadow mesh has two shadow-only levels in front, so level 1 was a thin tube there and nothing in the
colour pass: depth without colour. The prepass now draws the shadow mesh only where its levels are the surface's own
(`surface_depth`), else the surface. With that, leaving the empty levels out changes no pixel.

`cull_empty` in `PERF_FEATURES` counts the draws left out. There is no setting: no pixel depends on these triangles.

Also looked at, and not built: testing the copies against the sun's depth (Nanite's virtual shadow maps do). With the
map's own final depth, the best case, 42% of the nearest cascade's triangles are hidden, but with the margin the wind's
sway needs (20 to 50 texels) almost none are: foliage lets too much light through.

## Moving plants in the camera's depth prepass (24 Dec 2026, off: a gain in the meadow, the valley to be timed again)

The same rasterizer for the raster meadow's largest pass: 5.1 ms of 19.8 on the 4090 (main batch 4, 1440p from 0.75, the
grass clock stopped), where the sun's shadow maps take 3.2 ms in compute and 1.6 in hardware (10.4 before, A34). Setting
`rendering/gpu_driven/prepass_compute_raster`; it takes the MultiMeshes the visibility resolve shades
(`rendering/forward_clustered/visibility_resolve_multimesh`, visibility-buffer.md), since those need nothing from the
prepass but depth and an ID.

- 64 bits a pixel, `atomicMax` (Karis, "Nanite", SIGGRAPH 2021): the depth above; below it the workgroup's number in the
  pass + 1 (25 bits) and the triangle in the workgroup (7 bits). Nanite's low word names a visible cluster in a list.
  Here no list is written: the dispatches were made from running sums (batch, block of 64 draws, draw, cluster command),
  and those sums, searched the other way, say which draw, copy and meshlet a number was.
- The emit pass does that search once per pixel (`compute_raster_visibility_inc.glsl`) and writes depth and the visibility
  ID the hardware would have written for the same triangle, so the resolve, its tiles, the visible-record filter and
  the statistics do not know which of the two drew it. A meshlet's triangles are not in the index buffer's order: the
  meshlet buffer keeps each one's place there.
- Both phases of the two-phase occlusion cull: hardware draws, compute, emit; then the second phase's cull against a
  pyramid that holds both; then the same again with the second phase's commands.
- MultiMeshes drawn by clusters: their commands are one per cluster that shows, and a cluster of up to 128 triangles is
  too large for a workgroup. Each cluster is split into meshlets of 64 vertices (`MeshStorage::cluster_meshlets()`) once
  the pass first meets its mesh, from the clusters read back over a few frames, so that the clusters of rocks, terrain and
  buildings carry none. The counting pass sums over the commands.
- Normals and roughness: the hardware writes them with the depth. Where an effect reads them (SSAO, SSR, SSIL, GI, the
  screen's normal texture) the resolve's normal-roughness variant writes them for the pixels compute drew, now over the
  materials' tiles; where nothing reads them, that is skipped.
- Left to the hardware, besides what the shadow maps leave: what the resolve does not take, draws that write their
  motion vectors in the prepass, objects in the camera cut-out's reach, surfaces with a next pass or an overlay (drawn
  against the exact depth again), and what waits for a pipeline.
- A level is left to the hardware for its large triangles by the distance its band starts at, not by the nearest copy's.

### Checked

`docs/bench/compute_raster --resolve`, lavapipe, 960x540, `BERLENGA_COMPUTE_RASTER=2` against `1`, so that only the
prepass's rasterizer differs. Pixels of 518,400:

| | differ by more than 8 of 255 | between two runs with `1` |
|---|---|---|
| picture | 27 | 9 |
| picture, 323 draws (`--patches=150`), camera moving | 43 | |
| picture, SSAO and TAA, camera moving | 30 | |
| normals (`--view=normals`) | 18 | 0 |

Motion vectors, every pixel (`--motion`, camera moving): 13 differ, 10 by more than a hundredth of a pixel, none by a
whole pixel; 0 between two runs with `1`.

A frame whose colour pass is another than the last's (fog switched on, a first area light) draws its MultiMeshes forward
at the prepass's exact depth, which compute's depth does not meet to the last bit, so in that frame the hardware draws
them all. `--change=fog` takes the picture in that frame: 8 pixels differ; `--change=area`: 10.

The Precheck draws two scenes of `docs/bench/raster_switches` with it on (`prepass_compute_raster`).

On the 4090 (batch 6, 24 Dec, the meadow at 1440p from 0.75 with its clock running, 240 frames a row in one launch, profiled;
means of the frame, of the depth pass with its compute part, and of the colour pass with the resolve's passes):

| | frame | depth pass | colour pass |
|---|---|---|---|
| neither | 19.20 ms, 19.47 | 5.2 ms | 3.4 ms |
| `visibility_resolve_multimesh` | 18.88 ms | 5.3 ms | 3.8 ms |
| and `prepass_compute_raster` | 17.24 ms, 16.88 | 3.1 ms | 4.4 ms |

The resolve gains nothing by itself in the meadow; it pays because it lets the depth pass go to compute, 2.2 ms a frame in
all. The stills differ from each other no more than two with the same settings do.

On the valley's floor the same build lost 48 ms a frame to the resolve: 90.7 and 89.7 ms with it, 42.6 and 42.7 without (same
launch, on and off by turns), all of it in the depth pass (4.8 to 52.6 ms). Nothing reads normals there, and the IDs came only
with a depth pass that writes them, so the terrain's whole material ran for every layer drawn. The IDs have a depth pass of their
own now (visibility-buffer.md, "What the prepass costs"). Both settings stay off until the 4090 has timed that. The Precheck
times that pass over a ground with a costly `fragment()` (`--costly-ground`): 13 times the plain depth pass before.

The meadow (`docs/bench/grass --bamboo-shot --raster`, 1280x720): 3,984 draws in 210 dispatches a phase; 43 levels whose
triangles are too large and 54 whose meshlets were still being built stay with the hardware.

No GPU time is known yet.

### What it reaches in the meadow

Counted with `COMPUTE_RASTER_REACH` ([perf-feature-audit.md](perf-feature-audit.md)) in the bamboo meadow, 640x360 on
lavapipe, thousand triangles of the records the GPU's cull kept:

| | shadows, in compute | of all | depth prepass, in compute | of all |
|---|---|---|---|---|
| as first built | 31,686 | 37,078 (85%) | 11,983 | 13,898 (86%) |
| coarser levels of the heaviest meshes too | 33,311 | 37,078 (90%) | 12,328 | 13,890 (89%) |
| levels up to 262,144 triangles | 35,691 | 37,453 (95%) | 13,854 | 14,041 (99%) |

Five tree meshes of 77,000 to 259,000 triangles had been left out whole: a mesh over 65,536 got no meshlets at all, though
most of its levels are lighter. The largest tree's take an estimated 4 MB with all its levels, 6 MB with what the depth
prepass needs. What stays with the hardware is mostly triangles over the size limit (1,393 of the shadows'), which it
draws faster. The second row's still differs from the first's in one pixel of 230,400, by 8 of 255.

### Sources

- Wihlidal, "Nanite GPU-Driven Materials", GDC 2024 (bins; read through the notes at scthe.github.io).
- Epic Games, "Nanite Foliage" and "Nanite Virtualized Geometry", Unreal Engine 5.9 documentation; "Bringing Nanite to
  Fortnite Battle Royale in Chapter 4", Unreal Engine tech blog.
- Schuetz, Lipp, Kristmann, Wimmer, "CuRast", EGSR 2026, arXiv 2604.21749.
- NVIDIA nvpro-samples, vk_lod_clusters. Kubisch, "Introduction to Turing Mesh Shaders" (meshlet sizes).
