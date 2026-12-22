# Cluster BLAS on main: plan (14 Dec)

Step "cluster BLAS from the raster clusters on main" of the Nanite-class geometry path (Paulo picked "Start Nanite
path in parallel now", 14 Dec). Goal: the path tracer builds its ray geometry from the same cluster LOD hierarchy the
raster draws (PR 441), through cluster acceleration structures (VK_NV_cluster_acceleration_structure, RTX Mega
Geometry), with leaf-card meshes in the hierarchy too. This is the base a streaming thread builds on (cluster pages in
a fixed pool, Nanite and Mega Geometry 2.0 style), so the API below is shared before the code lands.

## Sources (newest first)

- nvpro `vk_lod_clusters` (4 Dec 2026): `streaming.md`, `clas_allocation.md`, `blas_sharing.md`, `blas_caching.md`,
  `blas_merging.md`, `hitbased_streaming.md`. Group is the streaming unit; persistent CLAS allocator; coarsest groups
  always resident; requests read back a frame later; hit-based ageing keeps groups only secondary rays reach.
- RTXMG 2.2.1 (6 Nov 2026, `docs/ClusterLOD.md`): per-instance cut, CLAS budget with adaptive error (85% / 70%, 2% a
  frame).
- Mega Geometry 2.0 (Sep 2026): clusters streamed into 2 GB AS + 2 GB geometry pools; Zorah 1.5 of 31 GB resident.
- Unreal 5.9 Nanite Foliage (Epic docs): far aggregate foliage as voxel bricks (4x4x4, up to 128 a cluster), chosen
  when their error is lower than triangles'; this replaced Nanite's older area preservation (surviving triangles grown
  to keep the covered area). Assemblies: parts encoded once in the hierarchy. Animation stops below 0.1 screen size.
- meshoptimizer 1.1 `clusterlod.h` (in thirdparty, used by PR 441): `simplify_dilate_borders` ("dilate open borders
  for each cluster to try to mitigate area loss; most useful for foliage"), `simplify_permissive` with
  `attribute_protect_mask`, `simplify_error_edge_limit` (remove subpixel triangles even when attribute error is high).
- AMD tetrahedral cages and NVIDIA massive dynamic foliage (HPG 2026): animated foliage traces a shared rest pose or
  rigid pieces past a cutoff; per-frame cluster rebuilds only where animation shows.

## What exists

- PR 441 (open, plants thread): cluster culling and a cluster LOD hierarchy per big mesh surface for the raster
  (`rendering/gpu_driven/cluster_lod`, clodBuild 128-triangle clusters, `simplify_permissive` off). Leaf-card meshes
  opt out with `RenderingServer.mesh_set_cluster_lod(mesh, false)` (vegetation_field_3d.cpp), because their shader
  shrinks cards with distance and grows the survivors, which a rest-shape hierarchy can't match.
- Stack `claude/cluster-lod-streaming-1797182659` (on PR 441 + main): RD cluster operations, the path tracer's
  `RTClusters` (cluster templates per animated surface, instantiated each frame), the per-copy DAG cut
  (`_dag_template`, `_partition_dag`, `_cut`, `_adapt_lod_budget`), partitioned TLAS by streaming cell, BLAS prewarm.
  About 4,000 lines in the four core files. All off by default; 4090 A/B lines in pc-jobs/next-batch-mega-geometry.md.

## Landing order (each its own PR on main, each green on the Precheck, each off until its 4090 line passes)

1. **PR 441 merges** (its own thread). Everything below needs its hierarchy.
2. **RD cluster acceleration structures.** Capability query, `cluster_get_build_sizes`, record encoders (template,
   instantiate, bottom level), cluster builds in the AS build batch, `blas_create_from_cluster`. Generic RD, no
   renderer change; lavapipe reports no support, so the Precheck covers only the fallbacks. Vulkan only.
3. **Path tracer cluster BLASes for animated surfaces.** `RTClusters` templates and per-frame instantiation, plus the
   per-copy DAG cut and CLAS budget (settings `pathtracing/cluster_lod`, `cluster_lod_pixel_error` 1.0,
   `cluster_lod_budget_mb` 2048). Captured copies under PR 518's capture budget trace a cut; OMM copies and merged
   MultiMesh copies keep plain templates.
4. **Leaves in the hierarchy** (below).
5. **Cached DAG-level BLASes for static instances** (`blas_caching.md`), only if the far-LOD 4090 line pays: per mesh
   the coarsest N levels (4) built once; each instance's TLAS record points at the level its conservative range test
   allows. Needs the persistent CLAS allocator, which is also what streaming needs, so it goes in here either way.
   Plain-BLAS version: setting `pathtracing/cluster_lod_static` (off). With cluster AS on, a cached level is a
   cluster BLAS over CLAS in the pool (PR 531): each page group's clusters are instantiated into scratch with implicit
   destinations plus `dst_sizes`, `ClasPool::update(loads)` moves them in (resident CLAS never move), and each level's
   BLAS lists the pool addresses of its cut. Groups are shared by levels (ref counted); levels and surfaces unused for
   120 frames are freed. Groups over 32 clusters, compressed or non-float32 positions fall back to the plain level.
   4090 A9 (22 Dec, rocks --still --rocks=24): CLAS levels 4.84 ms vs 5.70 off, image == off (108 dB). The plain
   levels with cluster AS off rebuilt every instance every frame ("BLAS argument is not valid", PT skipped): the level
   took the cluster branch whenever the device had clusters (is_enabled(), not the setting), use_static_level()
   refused, the level was marked cluster-unsupported, and the plain rebuild's cleanup cleared that mark, freeing the
   BLAS the previous instance had queued. Fixed: the branch follows the setting (is_active()), and dropping a plain
   level keeps the cluster state. Lavapipe has no cluster AS, so it never took that branch.

Partitioned TLAS by cell and BLAS prewarm (`instance_set_streaming_cell`, `instance_set_rt_prewarm`) go with step 1 of
the geometry path (shared plant geometry), not here.

## Leaves

The shader-side card reduction and a cluster hierarchy must not both act on one mesh. Plan:

- Leaf-card hierarchies are built for the geometry pages only (`RenderingServer.mesh_set_cluster_foliage()`, set by
  the plant generators) with `simplify_dilate_borders` on: meshoptimizer's foliage setting, the area preservation
  Nanite shipped as "Preserve Area" ("most useful for foliage where leaves tend to become disjoint triangles and
  quads ... scale each leaf up"). Each cluster keeps its own dilated positions in its page.
- ~~When a card mesh draws from pages, its shader's card reduction turns off for it~~ (15 Dec, IN_CLUSTER_PAGES).
  Replaced on 16 Dec: the pages keep the cards out of the hierarchy and follow the card reduction instead (below,
  "Leaf cards in the pages").
- Gate: PT and raster stills of the bamboo meadow and the trees bench at 100% crop, pages vs today's discrete card
  reduction, no 256 px crop under 45 dB; leaf coverage (alpha-tested pixel share) within 2% at 50, 150 and 400 px.
  Coordinate with the plants thread before changing their opt-out.
- Far foliage mass (voxels, as UE 5.7+ Nanite Foliage, or the HLOD impostors we have) takes over where the coverage
  bound below keeps too many triangles.

### Measured (15 Dec, cloud, leaf surfaces dumped from the meadow and trees bench)

Harness (not committed): clodBuild as the engine runs it (128-triangle clusters, partitions of 16, regular
simplification), cut at a 1 px error for a 60 degree, 1080p view, each cut rasterised alpha-tested (4x4 supersampled,
3 axes) against full detail. Coverage is cut/full; diff is the share of full coverage that differs.

| Surface | Config | 150 px span | 50 px span | 15 px span |
|---|---|---|---|---|
| fern 4.5k tris | no dilation | 12.5% tris, cov 0.885 | 0.8%, 0.193 | 0.8%, 0.185 |
| | dilated | 12.5%, 0.885 | 1.5%, 0.650 | 0.8%, 0.588 |
| | dilated + coverage 16 px² | 100%, 1.000 | 25%, 0.947 | 1.5%, 0.659 |
| bamboo leaves 174k | no dilation | 3.1%, 0.365 | 0.0%, 0.010 | 0.0%, 0.011 |
| | dilated | 6.2%, 0.853 | 0.8%, 0.757 | 0.1%, 0.940 (diff 0.40) |
| | dilated + coverage 16 px² | 41%, 0.995 | 23%, 0.978 | 4%, 0.816 |
| beech near leaves 4.7M | dilated | 1.0%, 1.044 (diff 0.21) | 0.2%, 0.955 (0.32) | 0.02%, 0.759 (0.50) |
| | dilated + coverage 16 px² | 6.2%, 1.036 (0.08) | 1.6%, 1.062 (0.13) | 0.4%, 0.981 (0.21) |

- Dilation is required: without it the bamboo leaves vanish past 50 px. Permissive simplification, the sloppy
  fallback, fold preservation and UV attribute weights changed these numbers by under 2%: the engine keeps regular
  simplification (seams kept) with normals as attributes.
- Dilation alone still loses 25-40% of the coverage at 50 px. The geometric error is a distance, and leaves are mostly
  open border: shifting every edge by under a pixel loses much of the area when the boundary is many times longer
  than the plant is wide on screen. `simplify_error_merge_additive` 0.5 helped bamboo at 150 px but not at 50 px.
- Coverage bound (`rendering/gpu_driven/cluster_foliage_coverage_error`, default 16 px²): a group's error is raised
  to sqrt(A / bound), A the area it lost against the original triangles it stands for, so where the cut draws it the
  lost area is under the bound in square pixels; errors are then made monotonic again. Plain triangle area gives the
  same cuts as alpha-weighted area, so the build needs no material. 4 px² keeps coverage within 1% to 50 px at
  about twice the triangles of 16 px²; 64 px² lands near dilation alone. The 4090 A/B picks the default (4, 16, 0).
- At 15 px the bound keeps 4-6% of the triangles of a bamboo clump: that range belongs to the far foliage step.

### Meadow gate (15 Dec, lavapipe, docs/bench/paged_leaves)

The bamboo meadow's species (bamboo near mesh x40, silver grass x400, mugwort x300, paspalum x400) with their own
plant materials, flagged as the field flags them, from standing height at 960x540; coverage = lit share of the still.
Reference: vertex path with mesh LOD threshold 0. Main with PR 554.

| Path | Coverage vs reference | PSNR | Worst 256 px crop |
|---|---|---|---|
| vertex path, own LODs | -0.2% | 38.9 dB | 36.5 dB |
| pages, default pixel error, frame 60 | -0.8% | 31.9 dB | 28.4 dB |
| pages, full detail, frame 75 (settled) | -0.2% | 35.9 dB | 31.9 dB |
| pages, full detail, frame 40 (pages still loading) | -4.8% | 30.7 dB | 27.7 dB |

- Settled coverage is within 2% on every path. No path reaches 45 dB crops against the reference, the vertex path
  with its own LODs included: alpha-tested cards differ pixel by pixel (paged plants skip the card reduction by
  design, IN_CLUSTER_PAGES). Judge crops on the 4090 at 2560x1440 against the same reference, not at 45 dB.
- While pages loaded, plants showed bare stalks for a few frames (frame 20: -14.8% coverage against the vertex path at
  the same frame). Two causes, both fixed (15 Dec, Paulo: no visible pop-in):
  1. MultiMesh jobs past their entry room (sized from what the last frame drew, which grows as pages arrive) dropped
     clusters that frame. Now each copy's cut takes its room as one block (a copy draws whole), the record is sized
     from the cut each copy draws once its pages are in (residency left out: row_settled() in
     geometry_page_traversal.glsl), and room is kept for every copy's root cut, which a copy that still does not fit
     draws instead (roots are always resident, as Nanite's root pages). Overflows: only on a surface's first paged
     frame, before any readback.
  2. Coarser stand-ins drawn for groups still loading lose thin blades (the coverage bound holds where a group is
     chosen for its error, not where it stands in closer). A streamed surface now draws from pages only once
     GeometryPageRaster has read back no request for it for WARM_FRAMES (4) frames; until then its jobs run for their
     requests and the vertex path draws it. Latched: later stand-ins are the usual streaming behind a moving view.
  With both, frame 20 matches the vertex path byte for byte and frames 30-50 stay within 0.2% coverage.
- A copy's block is sized by one walk over its rows and filled by a second (MODE_TRAVERSE_MM), so the block is only
  right while both walks agree. They now do by construction: the cut tests are `precise` (no multiply-add fusion at
  one call site and not the other). Writes stop at the block's end, an unfilled tail is written as empty entries
  (page address 0) that the task stage skips, and any disagreement is reported (PAGE_RASTER_STATS cut_mismatches,
  always 0). Before, a longer second walk wrote into the next copy's block or past the record into the next one's
  header (task arguments), and a shorter one left an earlier frame's entries in the tail, which under a moving view
  (records laid out anew each frame) point at other surfaces' pages. Prime suspect for the 22 Dec 4090 field-walk
  device loss (34 warps hung in one shader after ~420 frames; static lines passed); the next 4090 walk line checks. The page mesh stage also clamps a
  cluster's counts to its output limits.
- Found on the way: a paged MultiMesh handed back to the vertex path (record spilled, multi-view shadow job) drew
  nothing from its paged cull job (one band, no occlusion). It now gets a cull job of its own for the vertex path.
- Repeated paged runs are byte-identical.
- The meadow floor-walk bench (docs/bench/vegetation --floor) builds no foliage pages: its floor meshes are under
  rendering/gpu_driven/cluster_culling_min_triangles (4096).

### Leaf cards in the pages (16 Dec)

Whole fields (VegetationField3D, docs/bench/paged_leaves --field) showed what the meadow gate's near stands did not:
the horizon of a silver grass field went 35% thinner on pages (rows 120-135 of a 480x270 still: lit share 0.291 on the
vertex path, 0.187 on pages). Not the cut, the occlusion, the record room or instance state: pages at full detail drew
exactly what the vertex path draws with the card reduction off. The vertex path's card reduction grows the surviving
far cards up to 2.8x (1 / sqrt(0.125)) to hold the covered area, and the pages (IN_CLUSTER_PAGES) turned that off, so a
far plant swapping from the vertex path to pages lost area and the swap popped. The coverage-bound hierarchy cannot
win this back: cards smaller than a pixel lose area to any simplification, which border dilation does not recover
(the measurements above), and UE 5.7 moved such foliage to voxels for the same reason ([Nanite Foliage](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage),
[80.lv on UE 5.7](https://80.lv/articles/get-a-glimpse-of-nanite-foliage-with-voxel-representation-in-ue5-7)). Paulo
picked clustered LOD for far trees, not voxels.

So the pages follow the card reduction (SpeedTree's leaf reduction: cards drop out in rank order and the survivors grow;
Nanite's Preserve Area is the same idea inside one cluster hierarchy):

- `RenderingServer.mesh_set_cluster_foliage_cards(mesh, reach, min_rank)` (PlantGenerator.set_cluster_foliage() sets it
  from plant_pose()'s constants: reach 935 / 4 x 1.1, min_rank 0.125 x 1.1, only while the material runs the card
  reduction). The foliage build splits the card triangles (CUSTOM0 w >= 1) from the rest; the rest builds its hierarchy
  as before. Cards keep their own triangles: a card of length L and rank r has shrunk to its pivot past
  d = L x 0.001 x reach / r (scaled with the copy), never below min_rank. Cards are sorted by that distance (steps of
  2^(1/4)), then along a Morton curve of their pivots, into clusters of 128 triangles, 16 clusters a group. A card
  group's own error is minus the distance its last card leaves at; cards that never leave form root groups. Card
  groups hang under a root group's pages, so they stream like the rest.
- The raster traversal (geometry_page_traversal.glsl) draws a card row while the group's nearest point is nearer the
  main camera than that distance (every view, shadows included, as the shader measures from the main camera), asks for
  its own groups while wanted, and counts it in the settled cut. Card rows sit after the pixel rows, farthest first,
  so a MultiMesh copy walks the prefix of each (segment words 2 and 3; the record comes from the list slot).
- The path tracer's cut takes the same test from its camera; static levels keep every card row.
- The plant shader grows the survivors on pages too (card_reduction no longer reads IN_CLUSTER_PAGES).

Dropping a row only once every card in it has shrunk to nothing is exact: at full detail, pages and the vertex path
draw the same leaves.

White meadow grass (16 Dec, lavapipe): three gate runs between 12:53 and 13:23 UTC drew the whole silver grass
field white (albedo near 1, the same image in each run, every frame from 20 to 50); bamboo, mugwort and paspalum were
right. An earlier note blamed the card test's `?:` in plant_pose and the branch briefly wrote it as an if. That was
wrong: the test only scales card vertices in the vertex stage and cannot change a colour, and the same `?:` source
rendered correctly in 16 later runs (cold and warm world, Godot and Mesa caches, three runs at once under CPU load, and
the saved 11:49 build of the same line). Also ruled out: uninitialised global shader uniform memory (the buffer
pre-filled with 1 and 10000 renders the same) and world cache reuse (a filling run and a reusing run match). Not
reproduced since; the two builds that showed it were overwritten. A repeat must keep its binary and caches so it can be
bisected; the 4090 batch has a herb colour check. The line is back to the `?:` form.

Also fixed on the way: a MultiMesh job's room was capped at rows x copies, but the traversal asks for every copy's cut
plus root room for each; leaf-card meshes have many root rows (the cards that never leave), so such jobs overflowed
every frame and some copies drew only their roots. The cap now counts the roots, and the room is kept per copy (the
need read back over the copies that asked) times the job's list slots, so a change in how many copies are visible no
longer overflows it again.

Silver grass field, 12 m camera jump at frame 29, 480x270 lavapipe (docs/bench/paged_leaves --field --jump=29:12
--species=silver); reference: vertex path at mesh LOD threshold 0:

| Path | Frame 29 | Frame 35 | Frame 45 |
|---|---|---|---|
| vertex path, own LODs | +2.0% | +0.8% | +4.7% |
| pages before (no card rule) | -2% | -9% | -11% (horizon -35%) |
| pages, full detail | 0.0%, 40.4 dB | 0.0%, 40.3 dB | 0.0%, 40.1 dB |
| pages, default (coverage bound 16 px²) | -3.8% | -3.3% | -3.6% |
| pages, coverage bound 4 px² | -1.3% | -1.0% | -1.5% |

- 40 dB is this scene's floor between two runs of one path (wind and dithering). The vertex path's own LODs draw more
  than full detail (their flattened cards cover more).
- Meadow gate (960x540, the 15 Dec bench) on this head: pages at the default bound vs the vertex path +0.1% cover,
  40 dB at frames 40 and 50 (15 Dec: -0.8%, 31.9 dB against the reference). Whole field walking at 4 m/s, all four
  species, full detail: cover within 1% of the vertex path at full detail, differences are single alpha-tested pixels.
- What the default loses is silver's flower-head surface (no leaf cards, so it keeps the coverage-bound hierarchy):
  16 px² is a large share of a far plume at 480x270. The bound in pixels shrinks in world size as the resolution grows,
  so the 4090 lines at 2560x1440 pick the default as planned (4, 16, 0).

## API shared with the streaming thread

Unit of residency: the hierarchy's **group** (clodBuild group: contiguous clusters with one own sphere and error and one
parent sphere and error), as in `vk_lod_clusters`.

- Mesh storage, per surface with a hierarchy (exists on the stack): `mesh_surface_get_cluster_dag(surface,
  &index_buffer, &index_count, &index_16, &table)` returns the cluster count; the host table has one row per cluster
  (first index, triangle count, own sphere and error, parent sphere and error). To add for streaming:
  `mesh_surface_get_cluster_groups(surface)` (first cluster, cluster count, level, own and parent sphere and error,
  byte range of its vertices and indices) so a pager moves groups without parsing rows.
- Residency hook the path tracer calls, the streaming thread implements: `is_group_resident(surface, group)` and the
  group's CLAS address in the persistent allocator. The cut walks resident groups only and stops at the finest
  resident level; the coarsest level is always resident.
- Requests out: per frame, the groups the cut wanted but found missing, with a priority (projected error), written to
  a list the pager reads (CPU now; a GPU buffer read back a frame later once the cut moves to the GPU). Hits on a group
  refresh its age (hit-based ageing).
- Budgets: `cluster_lod_budget_mb` stays the per-frame CLAS cap; the pool sizes are the pager's settings.

## Not doing

- No per-copy cut for merged MultiMesh copies (one cut per merge is later work).
- No GPU cut until the CPU cut shows in RT_TLAS_CPU at open-world counts.

## Agreed with the streaming thread (14 Dec, their note docs/ideas/geometry-streaming-pool.md)

- Pages are 128 KB and hold whole groups of one surface. A group's worst case is clusters x (max_vertices x 40 B +
  128 triangles x 3 x 4 B) = about 6.6 KB a cluster, so the build caps `partition_size` at 16 clusters (106 KB worst
  case). meshopt's partitioner targets that size and can overshoot slightly, so the build checks every group's real
  bytes and splits an oversize group's run in two before the hierarchy is stored. The pager assigns page indices (their
  side of `mesh_surface_get_cluster_groups`).
- Residency: one 64-bit word per group, as in nvpro: the resident address, or the top bit plus the frame it was last
  requested. The cut reads it lock-free, traces resident groups, and skips a request already made this frame.
  Requests: (surface, group, priority = projected error / threshold), a CPU list for now.
- Persistent CLAS allocator (scratch build, then a move, 128 B units): the streaming thread writes it as a generic RD
  class (their step 5). Cached DAG levels (step 5 here) wait for it; nothing earlier needs it.

## Paged MultiMesh copies (15 Dec, plan)

Step 4 (PR 546) draws single-instance static surfaces from pages; plants are MultiMesh copies, so paged leaves need
copies. Sources: nvpro `vk_lod_clusters` (instances seeded into a GPU traversal, frustum/HiZ culled per instance;
distant instances that use one resident level skip the hierarchy walk), Nanite (instance cull, then a persistent
node/cluster cull), Haar and Aaltonen 2015 / Wihlidal 2016 (compacted visible lists, indirect dispatch).

- Records come from PR 441's MultiMesh cull (multimesh_cull.glsl): its per-view visible index list already applies
  the frustum, visibility range and thinning bands, so paged copies draw exactly the plants the vertex path would.
- Per record, the traversal only needs the rows whose own group can still be coarse enough to draw: a row draws only
  if its group error, scaled, over the record's nearest distance exceeds the threshold. Rows are emitted sorted by own
  group error, descending, so each record walks a prefix (binary search on the error); a far plant walks only its root
  rows (the per-instance LOD range of vk_lod_clusters, without a second structure).
- Passes per view: RECORDS (one thread per visible record: prefix length, allocate that many work items in a
  compacted list, bump an indirect dispatch), TRAVERSE_MM (indirect, one thread per (record, row) work item: the same
  resident cut as single instances, the record's transform from the MultiMesh buffer), FINISH. Entries carry the record
  index in their spare word; the mesh path's MultiMesh branch places the copy by it (the record buffer, as its non-paged
  MultiMesh draws do). Work items and entries are budgeted per frame; a job that overflows draws by the vertex path
  that frame (as step 4's spill).
- Cull spheres of copies grow by the mesh's declared displacement bound (custom AABB vs rest AABB, PR 441's
  ClusterJob.displacement), since wind moves leaves past their rest clusters.
- Gate: lavapipe meadow and bamboo shots, paged vs vertex path within step 4's 4-6 px at 1/255 with card reduction
  forced on both sides; then with IN_CLUSTER_PAGES (card reduction off on the paged side) against full detail.
