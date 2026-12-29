# Geometry streaming into a fixed memory pool (14 Dec)

Step 3 of the Nanite-class geometry path (Paulo picked "Start Nanite path in parallel now", 14 Dec; plan in the
"What the meadow should need in GPU memory" doc). Goal: only the cluster groups a view needs are in video memory, in
two pools of fixed size (geometry pages for raster and ray hit shading, cluster acceleration structures for rays), the
rest waits in system memory and later on disk. A mesh's coarsest level stays resident, so nothing ever vanishes: when
a pool is full, detail drops instead. Builds on step 2, cluster BLAS on main ([cluster-blas-main.md](cluster-blas-main.md)),
which builds on PR 441's cluster LOD hierarchy.

## Sources (newest first)

- **Unreal 5.9 Nanite technical details** (Epic docs, read 13 Dec 2026). Ray tracing over streamed clusters is
  `r.RayTracing.Nanite.Mode 2` (cluster acceleration structures). `CLASBufferSize` 512 MB default, 2048 max: a fixed
  CLAS pool. `CLAS.DemandDriven` 1: CLAS are built only for streamed pages that ray tracing uses, not every resident
  page. `CLAS.Reclaim` 1: CLAS of pages rays stop using are freed. `CLAS.QualityScaling` 1: above 85% pool use the
  ray detail drops, below 70% it comes back, never under 0.3 of the requested detail. Geometry pool is
  `r.Nanite.Streaming.StreamingPoolSize`; a pool too small never settles ("cache thrashing"). Per mesh "Minimum
  Residency (Root Geometry)".
- **nvpro vk_lod_clusters** (changelog to 28 Nov 2026; `docs/streaming.md`, `clas_allocation.md`,
  `hitbased_streaming.md`). Unit = cluster group. Per geometry an array of 64-bit group addresses, top bit set =
  missing, low bits = frame it was last requested (no duplicate requests). Coarsest group per geometry persistent,
  outside the budget. Each frame: traversal appends missing groups to a request list and an age filter appends
  unused ones to an unload list, read back a frame later; the host clamps loads to per-frame limits and the budget,
  uploads, then a device update pass patches addresses and builds CLAS. Rays keep positions only inside the CLAS
  (hit shaders read `gl_HitTriangleVertexPositionsEXT`); raster keeps them in the group. **Persistent CLAS
  allocator**: CLAS built into scratch first (real size known only on the device), then moved once into a bit-array
  allocator (128 B units, 32-unit minimum per group, free gaps binned by size); the host never schedules more loads
  than the worst-case free space read back. Compaction alternative moves everything on every unload and breaks BLAS
  caching. **Hit-based streaming** (11 Nov 2026): closest-hit writes `atomicMax` of (frame, inverted log2 ray cone
  width) per group; hits propagate to coarser resident groups one level a frame; load only where recently hit, unload
  fine to coarse after the age threshold (16 frames + 32); Zorah resident geometry 1049 -> 648 MiB, groups
  32,641 -> 18,188. Sun shadow rays register up to a path depth; AO and sky rays register nothing.
- **RTX Mega Geometry 2.0** (Sept 2026, RTX Kit 2026.3; Gears of War: E-Day first title). Clusters streamed from a
  continuous LOD hierarchy, AS built over what is resident; detail drops before memory runs out. Defaults 2 GB
  geometry + 2 GB CLAS. Zorah: 31 GB of mesh data, ~1.5 GB resident on a 5090 at 4K. Alan Wake 2's 0.9 beta patch
  saved ~1 GB on a 4090.
- **RTXMG 2.2.1 ClusterLOD** (6 Nov 2026): CLAS budget with adaptive error, 85% / 70%, 2% a frame (already on the
  stack as `_adapt_lod_budget`).
- **Nanite pipeline walkthrough** (June 2026, from UE source): root pages 32 KB (up to 64 clusters, no
  dependencies, always resident), streaming pages 128 KB (up to 512 clusters); disk pages a further compressed
  bitstream decoded on the GPU; transcode in two passes (independent, then parent-dependent vertices). 5.7 added RT
  streaming and CLAS. Ray tracing in older modes used a separate stream-out cut, usually coarser than the raster.
- Background: Karis et al., "Nanite: A Deep Dive", SIGGRAPH Advances 2021 (fixed pages, page dependencies, GPU
  requests, LRU); Akenine-Möller et al., ray cones (Ray Tracing Gems 2019) for hit widths.

## Design

### Pages

- **Unit of residency for callers: the group** (clodBuild group), as agreed with step 2: `is_group_resident(surface,
  group)`, group CLAS address. **Unit of memory: a fixed 128 KB page** (Nanite's streaming page size), holding whole
  groups of one surface, packed in level order and then by position, so pages fill with groups that load together.
  A group never crosses a page; group size is capped by the clodBuild config so the largest group fits (32 clusters
  of 128 triangles with 40-byte vertices is ~94 KB). Fixed pages make the pool a slot array: no fragmentation, no
  defragmentation, no sparse binding (the fork's Vulkan driver keeps sparse features off on purpose).
- **Page contents are self-contained**: per cluster a header (vertex offset, triangle count, sphere, error), local
  vertices in the surface's attribute layout (position float3, then the surface's own normal/tangent, UV, colour
  streams, unchanged formats), 8-bit local indices. No reference to the mesh's full vertex buffer, so a streamed
  surface frees it.
- **Root pages**: the coarsest level of every surface, outside the pool (like Nanite's root pages and nvpro's
  persistent groups), always resident, counted in the memory report as `geometry_root`.
- Positions stay float32 in this step (no quantization), so pages are bit-exact with today's meshes and stills compare
  byte for byte. Quantized positions and the GPU-decoded disk bitstream are later steps.

### Pools (fixed size, allocated once)

- `geometry_pool`: page slots for raster and hit shading. Setting `rendering/streaming/geometry_pool_mb`.
- `clas_pool`: cluster acceleration structures of resident groups that rays use, persistent allocator as nvpro's
  (scratch build, then one move; bit array of 128 B units). Shared with step 2's step 5 (cached DAG-level BLASes),
  which needs the same allocator. Setting `rendering/streaming/clas_pool_mb`.
- Default **auto**: `clas_pool` = VRAM / 48, clamped 256 MB to 2 GB (4090: 512 MB, Unreal's CLAS default; a 12 GB
  card: 256 MB). `geometry_pool` = VRAM / 24 since 28 Dec (4090: about 970 MB; it was VRAM / 48, see "Hidden pages"). Within the content target of the VRAM doc (mesh and records 0.4 GB, AS and ray geometry 0.6 GB).
- **Quality scaling** on both pools, Unreal 5.9's numbers: above 85% use the error threshold grows 2% a frame, below
  70% it shrinks back, never past 1 / 0.3 of the requested detail. The views ask for detail; the pools decide what
  fits. A view never waits: missing groups draw at their finest resident ancestor.

### Requests and eviction

- Every user of the hierarchy reports groups it wanted but found missing, with a priority (projected error over the
  threshold, larger first): the path tracer's CPU cut now, the raster's GPU traversal through a request buffer read
  back a frame later (nvpro and Nanite both do this). The 64-bit per-group word: resident address, or top bit plus
  the frame last requested, so one group is requested once a frame.
- The pager (render thread) sorts requests by priority, clamps to `streaming/max_page_uploads` (default 64 pages =
  8 MB a frame) and to free slots plus evictable slots, uploads through the staging ring, then one compute pass
  patches the residency table and queues CLAS builds for groups rays use.
- **Eviction**: least recently used page whose groups have no resident finer group (fine to coarse, as nvpro unloads;
  a parent can't leave while a child is in). "Used" = requested by raster traversal or hit by a ray: closest-hit
  writes `atomicMax(frame)` on the group (nvpro hit-based streaming; sun shadow rays to depth 1, AO/sky rays never).
- **CLAS demand-driven + reclaim** (Unreal 5.9): a resident group gets a CLAS only when a ray cut includes it; its CLAS
  is freed after 16 + 32 frames without hits, while its page may stay for the raster.

### Raster

- Streamed surfaces draw only through the mesh-shader path (stack's raster mesh-shader clusters, step 6), which
  already fetches attributes in the mesh stage by device address: it reads them from the page instead of the vertex
  buffer. Materials are unchanged (vertex() runs in the mesh stage as today). Surfaces without a hierarchy, and
  devices without mesh shaders, keep today's resident buffers.

### Ray tracing

- CLAS are built from the page's positions. Hit shading needs attributes: with streaming, a cluster's ID is its slot in
  a per-frame cluster record table (page address, vertex offset, local index offset), and `RT_STREAMED_CLUSTERS`
  hit code fetches from the page (positions from `gl_HitTriangleVertexPositionsEXT` where the device has it).

### Open world (Mortal Plane, 44 km bowl)

- Streaming is per surface and per view, independent of where the world is; WorldPartition3D loads and frees meshes
  by cell and the pager only sees surfaces that exist. A surface freed by a cell drops its pages and root pages at
  once. Root pages grow with the number of loaded meshes, not their detail: the far ring's HLOD stand-ins keep their
  own small meshes.
- Double precision builds: page positions are object-local float, unchanged.

### Source of pages

- **Stage A (RAM)**: pages are built on the mesh build worker after the hierarchy (PR 441's `_cluster_build_task`)
  and kept in system memory; the surface's full vertex and index buffers are freed from video memory once pages
  exist. RAM holds everything, as vk_lod_clusters does.
- **Stage B (disk)**: the importer writes each mesh's pages to a page file next to the imported resource; the pager
  reads them on a WorkerThreadPool task (low priority, like WorldPartition3D cells). RAM holds root pages and the
  page table only. A 44 km world needs this: RAM, not VRAM, becomes the limit at that scale.

## Memory estimate (cloud, before any build)

| item | 4090 (24 GB) | 12 GB card |
| --- | --- | --- |
| geometry_pool | 512 MB | 256 MB |
| clas_pool | 512 MB | 256 MB |
| CLAS build scratch (one frame's loads: 64 pages, ~2,000 clusters) | ~16 MB | ~16 MB |
| residency table + cluster records (1 M groups x 8 B, 2 M clusters x 16 B) | ~40 MB | ~40 MB |
| root pages (coarsest level, ~1-2 clusters per surface; 20,000 surfaces) | ~60 MB | ~60 MB |
| **total, fixed** | **~1.14 GB** | **~0.63 GB** |

Today's resident mesh vertex/index buffers of streamed surfaces go away; the meadow's merged copies and captures are
other steps (shared plant BLAS, capture budget PR 518). Numbers are estimates until the RD memory report prints
`geometry_pool`, `clas_pool`, `geometry_root` from a lavapipe run.

## Decision (Paulo, 14 Dec)

"Do them all if applicable": fixed Nanite-style pages for the geometry pool, kept in RAM first (stage A) and then in
page files on disk (stage B), and nvpro's per-group persistent allocator for the CLAS pool, where sizes are only known
on the device. Per-group blocks for the geometry pool are the one part left out: that pool can't grow (no sparse
binding), so variable blocks would fragment it.

## Steps (each off by default until its 4090 line passes, each a PR green on the Precheck)

1. **Pages**: build self-contained pages from the hierarchy on the worker; `mesh_surface_get_cluster_groups` (step 2
   adds it) plus page index per group. Lavapipe check: rebuilding every cluster from pages equals the source triangles
   exactly.
2. **GeometryPagePool** (RD-side, generic): fixed slot buffer, staging uploads, residency table, LRU with the
   fine-to-coarse rule, memory report categories. Headless test: random request streams never exceed the pool, never
   evict a parent of a resident child, settle for a still view.
3. **Requests and quality scaling**: CPU request API for the PT cut, GPU request buffer + readback, per-frame caps,
   85/70 scaling. Implements `is_group_resident` / group CLAS address for step 2.
4. **Raster** reads pages in the mesh stage (needs PR 441 and the mesh-shader path on main).
5. **Rays**: CLAS pool with the persistent allocator, demand-driven builds, reclaim, hit-based ageing,
   `RT_STREAMED_CLUSTERS` hit fetch.
6. **Disk pages** (stage B), a full step of this plan (Paulo, 14 Dec: "do them all"): the 44 km world needs RAM
   freed as much as video memory.

Gate for each visual step: PT and raster stills streamed vs resident at 100% crop once settled, byte-identical (pool
large enough) and no 256 px crop under 45 dB with the pool at a quarter of the need; settle time after a 1.5 km
teleport; memory report lines.

## State (14 Dec)

Built and tested in the cloud, not yet wired to any surface (that needs PR 441's hierarchy and step 2 on main):

- `servers/rendering/storage/geometry_page_builder.*`: pages from groups (step 1). Unit test: every cluster's
  triangles read back byte for byte, parents before children, oversize groups refused.
- `servers/rendering/storage/geometry_page_residency.*`: slots, coarse-to-fine loads, fine-to-coarse LRU eviction,
  per-frame cap, quality scaling (step 2). Unit tests include 400 frames of random demand (rules hold every frame) and
  a still view that settles to zero traffic.
- `servers/rendering/storage/clas_pool_allocator.*`: host reference of the per-group CLAS allocator (128 B units,
  32-unit minimum, best fit, worst-case gap count for the host guarantee). Unit test: 4,000 random loads and unloads,
  exact books, no overlap, a refusal only when no largest-group gap is left.
- `servers/rendering/renderer_rd/storage_rd/geometry_page_pool.*`, `geometry_streaming.*`: the fixed pool buffer
  (device address + AS build input), root buffer per surface, 64-bit residency words mirrored to a buffer, requests by
  group (steps 2-3). `BERLENGA_GEOMETRY_STREAMING_SELFTEST=1` on lavapipe: 23 pages through a 34-slot pool, every
  page read back identical, words match, a second surface evicts 12 pages of the first and fully loads.
- Stage B: `servers/rendering/storage/geometry_page_file.*` (one file per hierarchy: tables, root pages, 16-byte
  aligned page blobs; bounds checked before sizing anything), `GeometryStreaming::add_surface_from_file`: streamed
  pages read on low priority worker tasks, slots held and kept from eviction while a read is in flight, a group's
  word turns resident only once its page and every page it depends on are on the device. Unit test: file round trip,
  truncated file refused. Self-test stage B on lavapipe: settles in 3 frames, 0 order violations, pages identical.
  Not yet written by an importer (the hierarchy is built at mesh_add_surface on PR 441; the importer step goes in
  when that lands).
- Settings `rendering/streaming/geometry_pool_mb` (0 auto), `max_page_uploads` 64, `min_page_age_frames` 16.
  Memory report keys `geometry_pool`, `geometry_root` (tools/vram_gate.py counts them with mesh + multimesh).

### Step 5, device side of the CLAS pool (15 Dec)

Unblocked by main's RD cluster acceleration structures (#527). Built on the cloud, not yet used by the path tracer
(the PT cut instantiates every frame until the cluster BLAS owner's cached-levels step and streaming RT use it):

- RD: `CLUSTER_OPERATION_MOVE_OBJECTS` (`VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_MOVE_OBJECTS_NV`, explicit
  destinations, `max_moved_bytes`, `cluster_encode_move()`), and `ClusterBuildInfo::dst_sizes` (the build writes each
  structure's real size: an implicit-destination CLAS build into scratch then says what each group needs).
- `servers/rendering/renderer_rd/storage_rd/clas_pool.*` + `shaders/clas_pool.glsl`: nvpro's per-frame order with
  plain atomics (no subgroup operations, so lavapipe runs the same code): unload bits, free gaps per 4 MB sector
  (empty sectors skip the scan), gaps binned by size, each load takes a gap of its size or up to 16 units bigger
  (the whole gap, no slivers), else a max-size gap (its tail stays free unless smaller than 32 units), then one move
  build whose record count the GPU writes. Host budget `guaranteed_loads()`: max-size gaps of the last status read
  back, minus loads sent since; a load within it always finds a place.
- Buffer "CLAS pool" = memory category `clas_pool` (tools/vram_gate.py counts it with the acceleration structures).
  Setting `rendering/streaming/clas_pool_mb` (0 auto: VRAM / 48, 256 MB - 2 GB).
- `BERLENGA_CLAS_POOL_SELFTEST=1` (lavapipe): 80 updates of random loads and unloads against a fake pool address
  with a carry in the low word; every update checks no overlap, device bits = live allocations, sizes cover the CLAS,
  per-cluster addresses, used units, and no load within the budget left unplaced.

## Not doing (now)

- No sparse buffers or pool growth: fixed pools, quality scaling instead.
- No voxel far foliage (Unreal 5.9 Nanite Foliage): later step of the geometry path.
- Skinned and captured surfaces keep today's per-frame cluster rebuilds; streaming covers static hierarchies first.

## Step 4 plan, raster reads pages in the mesh stage (15 Dec)

Waits for PR 441 and the mesh shading series (raster-mesh-shader-clusters.md, "On PR 441's head") on main, and for
the cluster BLAS owner's surface wiring (page files 0001-0003, cluster BLAS branch). Checked against nvpro
vk_lod_clusters (4 Dec 2026: `traversal.glsl`, `render_raster_clusters.mesh.glsl`, raster_twopass_culling.md) and
Nanite (Karis 2021; UE 5.7 notes). Both draw a GPU-made cluster list with a mesh shader that reads each cluster from
streamed memory by device address; Nanite and vk_lod_clusters pass rejected nodes and clusters from the first to the
second occlusion pass (reject lists) instead of traversing twice.

1. **Traversal (compute, per view).** For each visible instance of a streamed surface, walk its groups from the roots:
   a cluster draws when its own error projects under the threshold and its group's parent error does not (the same
   cut as the path tracer's, one threshold per view, quality scaling 85/70 as today). Only resident groups (64-bit
   word) are entered; closure under parents means the coarsest resident ancestor always exists. Missing groups append
   (surface, group, error/threshold) to the request buffer the residency already reads. Output: a cluster list
   (instance, page slot, cluster in page) and indirect mesh task counts.
2. **Task stage.** One lane per listed cluster: frustum, normal cone and Hi-Z (PR 441's pyramid, phase 1/2 as the
   meshlet path), using the cluster's sphere and cone. Pages gain them: PageCluster grows to 32 bytes (sphere, cone
   axis + cutoff packed); GeometryPageBuilder/GeometryPageFile version 2.
3. **Mesh stage.** Page address = pool base + slot x 128 KB. Positions are float3 at `stream_offsets[0]`; normal/tangent
   and attributes keep the surface's formats; triangles are u8 local indices at `index_offset`. The mesh fetch include
   (scene_forward_clustered_mesh_fetch_inc.glsl) gets a page branch: same vertex() code, different base addresses
   and index reads. Foliage pages read their per-cluster dilated positions the same way.
4. **Shadows.** The same traversal per shadow view, error threshold in the light's projection.
5. **Two-pass occlusion with reject lists**, as vk_lod_clusters and Nanite: phase 1 records occluded groups and a
   per-group bitmask of occluded clusters; phase 2 tests only those against the new pyramid.

Gate: raster stills streamed vs resident with a pool that holds every page and threshold 0 are byte-identical; then
the 4090 A/B (pool 8 MB vs resident) at 100% crop. Streamed surfaces never take the vertex path once their full
buffers are freed, so devices without mesh shading keep the resident buffers (geometry_streaming stays off there).

### Step 4 as built (15 Dec)

Branch `claude/project-thread-qajf2f`, stacked on the cluster BLAS PR (544). Setting `rendering/streaming/raster_pages`
(off, read every frame) and `rendering/streaming/raster_pixel_error` (0.25 since 23 Dec, 1.0 before: see "Displaced
surfaces").

- **Traversal** `geometry_page_traversal.glsl`, host `storage_rd/geometry_page_raster.*`. One job per (view,
  streamed instance), one thread per hierarchy row, the same resident cut as `rt_cluster_cut.h` (so raster and path
  tracer agree on what a group is). Per-surface tables (`MeshStorage::mesh_surface_get_page_raster_table()`: fetch
  header, 16-word rows with both spheres and errors, groups, page group and index in it) live in one buffer. Output per
  job: a record in the draw buffer (task arguments, header address, entries of page address + cluster in page).
- **Ordering.** The residency words moved into one shared buffer (`GeometryStreaming::get_words_buffer()`, offset per
  surface), and the traversal reads both the words and the pool through bindings, so the RenderingDevice graph puts it
  after the frame's word and page uploads, and the draws after it (device address reads are invisible to the graph).
- **Requests and touches** go to a list (deduplicated per group per frame with stamps; touches at most every 4
  frames), read back asynchronously and handed to the residency at the next render's begin. A page drawn by the raster
  can't be evicted under it: eviction needs `min_page_age_frames` (16) without a touch, far past the read-back delay.
- **Draw.** The mesh shading path's page variant (`SHADER_GROUP_MESH_PAGES`, `MESH_PAGES`): 128-vertex/128-triangle
  outputs (clusterlod's clusters), one task lane per entry, culling by the PageCluster sphere and cone, Hi-Z and the
  two-phase prepass lists as the meshlet path. The mesh stage reads the page's streams with the surface's own formats;
  compressed meshes' pages carry the mesh's own position stream too (unorm16 with the tangent angle; `CLUSTER_DAG_VERSION`
  2 sizes groups for it). Materials that move vertices draw paged too, unculled (paged leaves with wind).
- **Shadows.** Shadow views cut in the light's projection: error against a shadow texel (dual paraboloid: see "Page path gaps closed").
- **Not on this path:** MultiMesh copies, skinned/blend shape, particles (multiview: see "Page path gaps closed"). `VERTEX_ID` is the page's vertex.
- **Lavapipe gate** (rocks bench, `/tmp` copy of docs/bench/cluster_lod with `--tangents`/`--compress` options): at
  full detail, pages vs resident stills differ by 4-6 pixels at 1/255 (plain, tangents, compressed formats), as the
  meshlet path does; with no forced loads the raster's own requests bring every page in (0 -> 7 resident by frame 30);
  at 1 px error the cut looks the same as full detail at 100% crop. The resident side must run with mesh LOD threshold 0
  for that compare (PR 441's raster cluster LOD otherwise coarsens it).

## Step 5a, hit-based streaming for the path tracer (15 Dec)

Source: NVIDIA vk_lod_clusters "Hit-based Streaming" (docs/hitbased_streaming.md, Nov 2026). Their numbers: residency
drops 14-44% with it, and **most of that comes from the LoD adjustment** (ray cone widths); hit ageing alone saves 1-4%
and costs frame time. Their shadow rays run a minimal closest-hit to register (sun, to depth 1), AO and sky rays never.

What this fork does (setting `rendering/streaming/hit_streaming`, restart, off; needs `geometry_streaming` and clusters):

- **Report.** Closest hits on a streamed hierarchy copy (`RT_GEOM_FLAG_STREAMED_HIERARCHY` 8192) at path depth <= 2,
  caustic photons excluded, call `rt_geometry_hit_report()` after `rt_texture_cone()` (the same place texture
  streaming reports its footprint): the copy's template is found by its index buffer address in a per-frame hash,
  the hit triangle's cluster by binary search over the template's cluster first triangles, and its page group's
  residency word gets one entry a frame (stamp + slot per word, `atomicMax` of frame << 16 | inverted log2 width, so
  the narrowest cone of the frame wins). One buffer, PT set 0 binding 61 (`RTClusters::HitHeader`), bound so the
  read-back orders after the trace.
- **Read back.** Each frame's first cluster flush reads last frame's entries (16384 at most) and resets the count;
  entries become `GeometryStreaming::hit_group()`: a touch in the same LRU the raster traversal's touches feed, and
  a demand width (narrowest hit, relaxed x2 per 16 frames, gone after 48 frames: nvpro's smoothing and age).
  Word indices from before a words relayout are dropped (`get_words_serial()`).
- **Cut.** Copies whose bounds reach into the camera frustum swept towards the shadow-casting directional lights
  (frustum planes facing away from every sun) keep the camera metric's cut and touches: direct view and direct sun
  shadows lose nothing, and shadow rays stay as they are (no closest-hit on them). Other copies, reached only by
  bounces, trace a hierarchy group h finer than its simplification only while rays recently hit h, or the clusters
  simplified from h, with a cone narrower than h's simplification error (nvpro's LoD adjustment and demand flood,
  one level per round trip). The test depends on h alone, asked both by h's rows and by the rows simplified from
  h, so the cut stays crack-free; terminal groups always pass. Their groups age by hits only.
- Stats: `BERLENGA_GEOMETRY_STREAMING_STATS` prints `GEOMETRY_HIT_STATS` every 60 frames.
- The cloud has no cluster extension: compile, spirv-val and the cut replay only; the 4090 line compares residency
  and a 100% crop of a bounce-lit scene with it off and on.

## Step 5b, path traced levels from resident pages (15 Dec)

Static copies trace cached LOD levels (StaticSurface, one cluster BLAS per level over ClasPool slots). With
`rendering/streaming/path_traced_pages` (restart, off) a streamed surface's levels build their CLAS from the triangles
the resident pages hold instead of instantiating templates over the mesh's vertices, as vk_lod_clusters builds its
streamed CLAS straight from loaded geometry:

- RD: `CLUSTER_OPERATION_BUILD_TRIANGLES` + `ClusterTriangleRecord` (Vulkan BUILD_TRIANGLE_CLUSTER_NV): u8 local
  indices at page + index_offset, float3 positions at page stream 0 + first_vertex * 12.
- The record's cluster ID is the template cluster's first triangle, so a hit's `gl_PrimitiveID + gl_ClusterIDNV`
  still indexes the hierarchy's triangles. Pages keep each cluster's triangle order (localize_cluster), and the load
  checks `PageCluster.source_cluster` and the triangle count against the template.
- `use_static_level()` asks GeometryStreaming for the level's missing groups and touches resident ones (once per
  level per frame). A level builds once all its groups' pages are in; a group whose page leaves or moves unloads its
  CLAS and frees the levels built on it (`group_page_address`), so a level never traces a slot whose page is gone.
- Loads in one flush run as two cluster builds into the same built arrays: template instantiations first, page
  triangles second (`ClasPool::Load.first_built` follows).
- Hits read the hit cluster from its page (`RT_STREAMED_CLUSTERS`, compiled in when the setting is on): the level's
  geometry entry carries `streamed_clusters_address` (RT_GeometryData grows 160 -> 168 bytes), a per-surface table
  {first triangle, PageCluster offset, page address} per hierarchy cluster, rows written as each group's CLAS is built.
  `rt_resolve_streamed()` binary searches the hit triangle's row and rewrites the GeometryData to the page: 8-bit
  local indices (index_format 3, address biased by the cluster's first triangle), positions at stream 0, normal/tangent
  and attribute streams at the cluster's first vertex. Any layout mismatch leaves the mesh's own buffers answering.
  Called where hit shading loads a geometry: closest hit data, TBN-only paths, SSS probe, curvature, any-hit, custom
  fragment, inline and query shadows (fog's ray query shadows too).
- Emissive light sampling (5c-2, 15 Dec) samples the traced level's own triangles: each built level carries a
  triangle table (`StaticLevel::light_table`: {first triangle, level triangles before it} per level cluster) in
  `RT_GeometryData::emissive_triangles_address` (176 bytes), `primitive_count` is the level's triangle count, and
  `lights_emissive_sample()` / `rt_emissive_hit_weight()` resolve the picked or hit triangle through
  `rt_resolve_streamed()` like hit shading. Before, it picked full-detail triangles from the mesh buffers under any
  level, so light samples landed beside or inside the coarser surface rays hit and the MIS densities of the two
  strategies described different surfaces (Veach 1997, ch. 9: the weights need both densities of the same point).
  Per-instance hierarchy cuts (deformed copies) still sample the full-detail triangles of their own copy.
- Page data is a byte copy of the mesh's streams, so on vs off is the same image. Next: step 5c drops the mesh buffers
  of streamed surfaces.
- Foliage (dilated positions) and non-float3 page positions stay on templates.

## Step 5d, page CLAS records written on the GPU (15 Dec)

vk_lod_clusters (4 Dec 2026, `stream_update_scene.comp.glsl`) writes the CLAS build infos of the groups it loads on
the GPU, straight from the loaded group data; the host only sends patches. 5b encoded a driver record per cluster on
the CPU, uploaded it, and wrote the hit table one 16-byte row per cluster (one `buffer_update` each). Now, with
`rendering/streaming/gpu_page_clas_records` (restart, off until the 4090 A/B):

- RD `cluster_get_triangle_record_layout()`: the record size and where the cluster ID, the counts (bit fields of one
  word, found from the driver's own struct) and the index and vertex addresses sit. The Vulkan driver fills it from
  `VkClusterAccelerationStructureBuildTriangleClusterInfoNV`.
- `storage_rd/page_clas_records.*` + `shaders/page_clas_records.glsl`: one 32-byte job per loaded group (page address,
  cluster count, first record, hit table address, first PageCluster and position stream offsets). One workgroup per
  group copies the prototype record (`cluster_encode_triangles()` with the common fields) and patches the cluster ID
  (the template cluster's first triangle, read from the hit table), the PageCluster's counts and the page addresses.
- The host keeps its per-cluster check against the template (source cluster, triangle count) and the build limits,
  and writes a group's hit table rows in one update when its clusters are consecutive hierarchy clusters (always, from
  the builder), with or without the setting.
- Check: `BERLENGA_PAGE_CLAS_RECORDS_SELFTEST=1` writes 40 records from a fake page in a real buffer (two groups, one
  past a workgroup's 32 lanes) and compares them byte for byte with `cluster_encode_triangles()`: lavapipe 0 errors.
  The builds themselves need the 4090 (no cluster acceleration structures in the cloud). Precheck runs it with the
  other streaming self-tests ("smoke streaming self-tests").
- Quantized pages (16 Dec): jobs are 48 bytes; the pass also decodes a quantized cluster's positions into the flush's
  positions buffer (docs/ideas/geometry-page-quantization.md "As built").
- End to end on the real loads (16 Dec): `BERLENGA_PAGE_CLAS_RECORDS_VERIFY=1` makes `_flush_static()` also encode
  every record and decode every quantized position on the host, read the GPU's back after the pass (a stall, check
  only) and print `PAGE_CLAS_RECORDS_VERIFY ... record_mismatches=N position_mismatches=N`. Needs cluster acceleration
  structures, so it runs on the 4090 (next-batch-mega-geometry.md, "GPU-written page CLAS records").
- Default plan: on by default once the 4090 run shows 0 mismatches over a fly-through and stills byte-identical to the
  host path; the host path stays for devices whose record layout the pass can't patch (layout size 0 or over 64 B).

## Page files compressed (15 Dec)

Page files (stage B) stored every page raw. Shipped engines compress streamed geometry on disk: Unreal's pak files
compress Nanite's streaming pages with the platform codec (Oodle) on top of Nanite's own encoding, and nvpro
vk_lod_clusters (4 Dec 2026 README) compresses each group losslessly (bit-packed positions and UVs, meshoptimizer's
meshlet codec for indices) and decodes it on the CPU before upload, "fast enough to sit in the streaming path".
GPU pages stay as they are (raster and hits read them directly).

- Page file format 2: each page (and root page) stored zstd-compressed (Godot's `Compression::MODE_ZSTD`, core, so
  servers can use it) when that makes it smaller; `PageEntry::raw_size` (was padding) is the page's own size, 0 =
  stored raw. `read_page()` decodes on the streaming worker that reads it; `load_tables()` decodes root pages. The
  version is part of the file names, so old files are rebuilt once.
- Measured: gate scene (24 rocks, 72-byte vertices) 263.3 MB of pages -> 118.8 MB on disk (2.22x); the 14 Dec export
  test's sphere 1.40x. Decode 0.07 ms a page (1.4 GB/s, one core). A byte-plane shuffle before zstd (Blosc's filter)
  did worse on these meshes (1.27-1.35x: vertices are not in spatial order), so it is not used.
- Check: unit test (pages stored compressed read back byte for byte); lavapipe gate scene at a 6 MB pool (73
  evictions, so pages are read again from disk) with page files vs pages in RAM: stills byte-identical, twice (first
  run writes the files, second reads existing ones).
- Next lossy step, not taken: quantized positions in GPU pages (Nanite's per-cluster quantization) would also shrink
  the pool, but every page reader (mesh stage, hit resolve, CLAS builds from float3) must decode; it changes the image,
  so it needs a precision rule and a 4090 A/B.

## Level BLAS pool (15 Dec)

Each cached cluster LOD level (StaticLevel, one cluster BLAS) had a buffer of its own, outside any fixed pool and
re-created as pages come and go. nvpro vk_lod_clusters (blas_caching.md, 4 Dec 2026) keeps its cached BLASes in a
persistent space the host suballocates, sized from the cluster BLAS prebuild ("very good, only depending on the number
of clusters"). With `rendering/streaming/level_blas_pool_mb` (restart, 0 = off, as before):

- One buffer "Level BLAS pool" (RD memory category `level_blas_pool`, counted with the acceleration structures by
  tools/vram_gate.py), one alignment larger so ranges start at an aligned address whatever offset the allocator gives
  it. `DeferredRangeAllocator` (servers/rendering/storage): first fit, free ranges coalesced, a freed range back only
  after `get_frame_delay() + 1` frames (lesson 28). Unit tests: tests/servers/rendering/test_deferred_range_allocator.cpp.
- Conditions from the cluster BLAS owner: never evict a level traced this frame; evict only through
  `_static_free_level()` (group refs, the leaf branch's emissive table); a rebuild makes a new view RID so persistent
  TLAS slots re-push their rows; the view is freed before its range goes back.
- When a level does not fit: evict the levels unused longest (one list a flush, sorted by last use) until the
  largest contiguous run of free and waiting ranges would hold it (a sum of scattered ranges would evict forever), and count
  a fallback (`level_pool_fallbacks` in RT_STATIC_PAGES); its copies keep the nearest coarser built level, full detail
  last (5c-1's order). It builds a few frames later when the evicted ranges come back.
- Cloud: compiles, allocator tests pass; the builds need cluster acceleration structures (4090 line).

## Step 5c, streamed surfaces without resident mesh buffers (15 Dec plan)

Goal, as Nanite and vk_lod_clusters: a streamed static surface's GPU mesh buffers go; only root pages stay resident,
everything finer lives in the geometry pool. Every GPU consumer of those buffers must read pages first:

| Consumer | Today | Needed |
|---|---|---|
| PT levels 1+ (static copies) | pages (5b) | done |
| PT level 0 (near static copies) | mesh BLAS | 5c-1: leaves as a page-built level (done below) |
| PT level still loading | full-detail mesh BLAS | 5c-1: nearest coarser built level (done below) |
| PT hit attributes | pages for page-built levels (5b) | done |
| PT emissive sampling | the traced level's triangles, from pages (5c-2) | done (15 Dec) |
| PT captured/deformed copies (vertex() capture) | capture draw reads mesh buffers | out of scope: deforming surfaces keep their buffers (Nanite: WPO meshes stream too, but our capture is a raster draw; revisit with raster pages) |
| Raster, mesh shading passes | pages when streaming/raster_pages (step 4) | 5c-3: every pass the surface draws in (prepass, shadows, colour, motion) on the page path; vertex-path fallbacks (wind, MultiMesh copies, resolve-keyed) keep buffers |
| Fog ray queries | pages via rt_resolve_streamed (5b) | done |
| OMM | LOD 0 templates only | streamed surfaces trace without OMM (any-hit still decides; same image, cost on the 4090 A/B) |

5c-4 frees the GPU vertex/attribute/index buffers of surfaces whose every consumer above is page-capable (static, not
captured, no skin/blend, raster pages + path traced pages on), keeping the host copy for re-upload (editor edits,
a setting turned off). Order: 5c-1, 5c-2, 5c-3, then 5c-4 behind its own restart setting, A/B'd on the 4090.

### 5c-1 as built

- `RTDagLevels.streamed` (path traced pages on, the surface streams): `_surface_lod()` sends level 0 through
  `process_surface_dag_level()` too, which asks `use_static_level()` for slot `STATIC_LEAF_LEVEL` (threshold 0: rows
  with no refinement, the leaves).
- A streamed level still loading is stood in by the nearest coarser level already built (`p_build` false: nothing
  asked for or loaded), so the trace shows what is resident, as streamed LOD does. Only when none is built does the
  mesh's own BLAS stand in (until 5c-4 that is still there).
- `_flush_static()`: group membership tests binary search the sorted level group lists (leaf levels have many groups).

### 5c-4 design (needs the owners of the buffer users)

Freeing a surface's GPU buffers outright breaks 41 direct uses outside MeshStorage (vertex arrays, LOD index buffers,
RT geometry rows, meshlet fetch headers, VB resolve tables) and every cached device address. The design that keeps them
all correct is on-demand residency of the mesh buffers themselves, as Nanite keeps a fallback mesh only where a
non-Nanite path asks for it:

- MeshStorage keeps the surface's buffer bytes on the host (RAM, not VRAM) once it streams; `mesh_get_surface()` reads
  that copy instead of reading the GPU back.
- Each surface gets a `buffer_generation`. Every accessor of its GPU buffers (`mesh_surface_get_vertex_buffer`,
  `_attribute_buffer`, `_index_buffer`, `_index_array`, `_vertex_arrays_and_format`, the cluster DAG and page raster
  tables) first makes them resident (re-upload from the host copy, generation + 1) and stamps the frame.
- Caches holding device addresses or RIDs of those buffers key on the generation (RT geometry rows, static level
  vertex_address already does, meshlet fetch headers, VB resolve element table, cluster templates).
- Surfaces whose buffers went unasked for `N` frames (every draw and trace came from pages) drop them, behind a restart
  setting (`rendering/streaming/release_mesh_buffers`, off). Eligible: streamed, static (no skin, blend shapes or
  captures), not foliage. (Emissive surfaces were excluded while light sampling read full-detail triangles; it
  samples the traced level since 5c-2, and the path tracer's buffer holds keep whatever its rows still read.)
- Raster: surfaces only qualify while every pass they draw in takes the page path (mesh shading device,
  `raster_pages` on, no vertex-path fallback such as MultiMesh copies or resolve-keyed elements).

#### Owners' conditions (15 Dec, via the coordinator)

- 441: no 441 cache keys on the generation (it reads through accessors per frame). The cluster DAG levels
  (`cluster_levels`, no host copy since 819b7de3) are never released (indices only, small). Re-residency creates NEW
  RIDs so RD's dependency tracking drops stale uniform sets (render_forward_clustered.cpp ~4525/4544). Release waits
  for the frame ring (lesson 28). 4090 smoke before the A/B; time the upload hitch on the first frame after a re-ask.
- PT clusters: usage by HOLDS, not accessor calls: every cache entry storing an address or RID of the buffers (RT
  geometry rows, 544 cluster hit rows, OMM templates, resolve tables) holds the surface and drops it on rebuild or
  free; release only at holds == 0 and N frames unasked, by a deferred free after rows are rewritten. No re-upload
  inside a draw list: residency requests in fill/prepare, draw-time accessors assert and fall back; re-uploads
  budgeted like page loads. Not on a 544 cluster-BLAS level unless its hits read pages; the 5c-1 mesh-BLAS stand-in
  holds.
- VB resolve: element table rebuilt every frame (no key), but `mesh_surface_get_vertex_fetch()` (541) and the LOD
  index buffers are residency-making accessors. Resolve-keyed prepasses stay on the vertex path (not eligible). A
  re-upload lands before the depth prepass (frame graph transfer), so requests go in fill/prepare.

#### 5c-4 as built (15 Dec)

- Setting `rendering/streaming/release_mesh_buffers` (restart, off). Surfaces on their way to pages (a hierarchy
  build started), static triangles without skin or blend shapes, keep `BufferHost`: the bytes as uploaded (vertex
  with the normal padding, attribute, index, LOD indices) and the creation flags. Cluster DAG levels, meshlets and
  page tables are never released.
- `update_buffer_residency()` runs once a frame in `RendererCompositorRD::begin_frame()`, before any list: releases a
  surface whose buffers went unasked for 60 frames (past the frame ring; RD frees deferred too) with no holder and no
  build pending, and restores those a draw asked for last frame. Release frees the buffers (their vertex arrays,
  index arrays and uniform sets go with them) and drops the surface's vertex array versions.
- Asking: the accessors (`get_vertex_arrays_and_format`, `get_index_array`, `get_index_buffer`, `get_vertex_fetch`,
  `get_meshlets`) restore and stamp. `_fill_instance_data()` asks for every element off the page path (before any
  draw list). A draw that finds the buffers gone with no page draw possible skips the element and asks for next frame
  (`released_skips` in PAGE_RASTER_STATS); no buffer is made inside a draw list.
- Restore makes NEW RIDs, bumps `buffer_generation` and `rt_invalidation_counter`, and rewrites the meshlet header's
  buffer addresses.
- Holds: `mesh_surface_hold_buffers()` / `_drop_buffers_hold()`, and by buffer RID (`mesh_buffer_hold()` /
  `mesh_buffer_drop_hold()`, a no-op once the surface or that buffer went) for holders that keep only an address.
  Scripts asking for the RD RIDs, and in-place region updates, drop the host copy (never released).
- Path tracer (15 Dec, PT cluster owner): its accessors restore and stamp only. Every geometry row names the buffers
  its addresses point into (`RTGeometrySources`, already checked by the RT validation layer): a row written this
  frame marks them used (`mesh_buffer_use()`); a persistent slot that keeps its rows holds them by RID until it is
  disabled, rewritten, freed or reset. Emissive sampling reads rows, so it follows. Cluster BLAS instances and static
  cluster levels hold the vertex buffer their queued CLAS builds read. BLASes and OMMs need nothing once built.
  Lavapipe (3 streamed bamboo meshes, PT 1 spp, raster pages on): traced frames keep the buffers (released=0 to
  frame 120); hidden they are released (frame ~180, 5.7 MB); shown again they are restored (2.6 ms) and the trace
  differs from the release-off run by as much after the release (322 of 129600 px) as before it (298), i.e. launch noise.
- Page-only levels (15 Dec): a level built from pages whose streams match its row's layout (the CPU twin of
  `rt_resolve_streamed()`'s check, `_rt_level_reads_pages_only()`; mixed page layouts in one surface never qualify)
  writes its row without the mesh's vertex/attribute sources, so the row marks and holds nothing of the mesh; its
  index source is the hierarchy's buffer (never released). Page-built `StaticSurface`s no longer hold or check the
  vertex buffer (only template surfaces instantiate from it), and a streamed surface's later frames take the vertex
  buffer RID from the level entry instead of the mesh's accessors, which would restore released buffers. Emissive
  sampling resolves from pages since 5c-2. Not reachable on lavapipe (no cluster acceleration structures): judged
  on the 4090 (pc-jobs/next-batch-mega-geometry.md, MESH_BUFFER_STATS released > 0 while far copies trace).
- Lavapipe raster (rocks, raster pages on, `BERLENGA_GEOMETRY_STREAMING_STATS`): the rock's buffers released at frame
  ~152, still byte-identical to release off; `BERLENGA_MESH_BUFFER_FLIP=200,230` (frames off the page path) restores
  them (0.2 ms) and the still after matches again, also with the vertex path to the end. Path traced: held, never
  released, as intended for now.

## Streaming gate (15 Dec)

`docs/bench/geometry_streaming/run_gate.sh BINARY [OUT]` (about 8 minutes on lavapipe, 1280x720, raster pages): two
fields of 12 distinct rocks each (320-segment spheres, ~100k triangles, 72-byte vertices) 1.5 km apart; the camera
settles in field A, teleports to B. Three runs: pool 256 MB ("big"), a quarter of the pages field A needs ("quarter"),
and the big pool at the pixel error the quarter run scaled to ("scaled").

Pass rule, replacing the plan's "no crop under 45 dB at a quarter of the need": `page_overflows=0` and
`scaled_differing_px=0`. A short pool must cost exactly what its quality scaling says and nothing else; the scaling's
own visual cost (`min_crop_db`) is reported, not gated, since at a quarter it is the 85/70 rule running into the
0.3 floor (UE's `r.Nanite.Streaming.QualityScaling` minimum, 3.33x the error), which no crop threshold can make
lossless.

Lavapipe, PR 546 + the two fixes below: `page_overflows=0 scaled_differing_px=0 settle_frames=25
quarter_settle_frames=29 min_crop_db=27.9 quarter_scale=3.333 quarter_pool_mb=6 need_pages=194`.

What it caught:
- Pool slots were not 128 KB aligned when the pool buffer is suballocated (any pool under ~8 MB on lavapipe; VMA
  places small buffers at any 256 B offset). Residency words keep the group's index in the low bits of the page
  address, so the mesh stage read pages at wrong addresses: a segfault in lavapipe's JIT, a device loss on a GPU.
  The pool now allocates one page more and starts slot 0 at the first aligned address (`slot_base`).
- With 72-byte vertices the old page layout estimate (16-byte cluster records) overflows a page ("Group 90 needs
  131088 bytes"); the leaves thread's fix (32-byte records + alignment slack, CLUSTER_DAG_VERSION 3) makes it 0.
  At 40 or 56 bytes the rocks' groups stay under a page (max 120 KB), which is why the leaves bench found it first.

## Dry run (23 Dec): the cluster path without the extension

Path traced pages, page CLAS records, the level pool and hit streaming run only where clusters do
(`rendering/pathtracing/cluster_acceleration_structures` on a device with VK_NV_cluster_acceleration_structure). Every
4090 line of 22 Dec compared nothing because its overrides left that setting out, and no cloud run could have shown it.

`BERLENGA_CLUSTER_DRY_RUN=1` plans all of it on any ray tracing device: the driver reports RTX limits, a build writes
only the addresses and sizes it would report, and instances of cluster BLASes hold a real BLAS shrunk to a point
(lavapipe crashes in a TLAS with many inactive instances). Pages load, compute passes write the records, pools fill and
evict. The clusters are missing from the image, so its pictures and times prove nothing.
`docs/bench/cluster_lod --meshes=24 --fly=300` with `cluster_lod_pixel_error` scaled by (height / 1440) picks the levels
of a 1440p view at 160x90. The Precheck runs it ("smoke cluster dry run"); judge a 4090 line on the same figures first:
resident > 0, built_levels and held_levels past frame 180, and registered > 0 for swaying copies only (still copies
trace cached levels, never hit streaming).

The still run reads its pages from page files, as the default `geometry_page_cache` does; cold and warm runs load the same
pages and levels as one from system memory.

What it found:
- Cached levels that only persistent instance slots trace expired after 120 frames, plain or cluster. The caches now ask
  the slots, and a slot is told when its level goes.
- A slot kept the first level its copy got: full detail when the level was still loading, and the same level however far
  the camera went. A slot now waits for its level and keeps it only while the camera moves less than the distance to the
  next switch (`lod_keep`, as MultiMesh records do).
- Quantized positions failed wherever the host decodes them (GPU records off, or the verify mode): the host copy of a
  page ended before the position blocks.
- Compressed meshes (unorm16 positions) never took the page path, though pages hold their positions as floats.
- With `release_mesh_buffers`, a copy falling back to full detail while its level loads took a cached BLAS that RD had
  freed with the released buffers: path tracing skipped that frame. The cache now checks the BLAS still exists.
- (28 Dec) A tet cage's piece mesh of 4,096 triangles or more got clusters and pages like any mesh. No draw asks for it, so
  `release_mesh_buffers` freed its buffers, and with them the cage's BLASes, once no kept instance had traced the cage for 60
  frames; the cage itself stays for 120. In between, each BLAS compaction logged "Instance references a BLAS that is not valid" for
  every tet (36,535 lines in the river valley), and an instance that
  came back would trace a cage without its BLASes (read from the code; the bench's picture did not show it). The pieces get no clusters now.
- Page-built levels ignored the page pool's pressure. They now coarsen with `quality_scale()`, as the raster's and the
  captured copies' cuts do.

## Page path gaps closed (15 Dec): omni dual paraboloid, multiview

- **Dual paraboloid** omni shadow halves draw from pages. Page-only shader version
  `SHADER_VERSION_MESH_PAGES_DEPTH_PASS_DP` (MESH_PAGES + MODE_DUAL_PARABOLOID; the vertex code's paraboloid mapping
  and `dp_clip` run in the mesh stage as they do in the vertex stage). The task stage keeps a cluster when its sphere
  reaches the half's side (view z x `dual_paraboloid_side` <= radius, as the fragment's `dp_clip` test) and the light's
  range; normal cones and occlusion are off there (no projection matrix places a paraboloid). The cut: x = v.xy /
  (1 + |v.z|) maps a radian to between a quarter (centre) and half (rim) of the half's size, so the view's threshold
  is that of a 90-degree perspective (y scale 1), the rim's, finest anywhere on the half. The mesh path block of the
  draw loop now covers PASS_MODE_SHADOW_DP too (it also skips released mesh buffers there).
  Lavapipe (gate scene `--omni=dp`, the omni turned a hair a frame so the atlas redraws as pages stream): at full
  detail (pixel error 0, mesh LOD threshold 0) byte-identical to the vertex path; at 1 px error worst crop 50.4 dB.
- **Multiview** (XR): the seven page versions again with USE_MULTIVIEW (group SHADER_GROUP_MESH_PAGES_MULTIVIEW, on
  first use), used when the device has `multiviewMeshShader` (RD `MeshShaderCapabilities::multiview_supported`,
  enabled at device creation; NVIDIA has it, lavapipe does not). One cut for every eye from the centre camera,
  threshold from the eye projection that magnifies most; the frustum test uses the combined projection (holds every
  eye), cones and occlusion are off (one draw for both eyes). Without the feature, multiview keeps the vertex path.
  Cloud: every variant compiles and passes spirv-val; a draw needs the 4090 (`--xr=1` on the gate scene through the
  Native mobile interface). Seen on the way: the fork's XR path logs uniform-set/texture-type errors on lavapipe
  with streaming OFF too (not this branch), so the 4090 line waits on that being fixed.

## Every kind of prepass draws the pages (27 Dec)

With the visible-record filter (on by default) one culled MultiMesh in view makes the prepass write triangle IDs, and
with an upscaler the moving surfaces' prepass writes their motion vectors. Neither had a page version, so a paged
surface fell back to the vertex path there, at the mesh's own level of detail, while the colour pass kept drawing its
pages. The colour pass tests depth EQUAL: where the two surfaces are not the same to the bit, nothing is shaded. Seen
as whole far tiles of rock in black, with specks of the right colour.

Six page versions close it: IDs, motion, both, each without and with normal and roughness, in shader groups of their own
that compile on first use. The fragment stage's `gl_PrimitiveID` then holds what the mesh stage writes, which it must
([Vulkan, PrimitiveId](https://docs.vulkan.org/refpages/latest/refpages/source/PrimitiveId.html), VUID 04332). Unreal
does the same by construction: Nanite's depth, velocity and shading all come from one visibility buffer.

A page pipeline compiles on first use, and the two passes' are rarely ready in the same frame. So a surface goes to its
pages only once the prepass has its pipeline and every colour draw had its own the last time; the colour pass then follows
what the prepass drew (`_pages_pass_agrees()`). A colour draw that needs another specialization from one frame to the next
keeps the last pipeline until the new one is compiled. A new copy of a mesh whose buffers were released has nothing else to
be drawn from, so it takes the pages in its first frame (64 copies put in place of the bench's rocks: 128 draws skipped before, none
now, and no buffers made again). The visibility resolve leaves paged surfaces out: a page triangle's
number says nothing about the mesh's own index buffer.

The gate now also runs with the IDs on and asks for the same stills (`ids_differing_px=0`; every rock was a hole before).
Its bench takes `--prepass=normals,motion` for the other versions; `BERLENGA_VIS_STATS=1` makes any prepass write the IDs.

## A full pool and the pages above the drawn ones (28 Dec)

On the 4090, raster valley, a pool too small for the view stopped at a scale of 3.09 with 610 pages waiting and no reads.
The scale rises while the pages in use hold more than 85% of the slots; they were counted at 76%. The count took the drawn
pages alone. A page can't leave while one below it is resident, so the coarser pages above the drawn ones held the rest of
the slots without being counted, and nothing could be evicted either. They now count as used in every frame that uses a page below
them, so the scale goes on rising until the view fits. Unit test: 15 slots, a tree of 63 pages.

## Hidden pages (28 Dec)

On the 4090 (28 Dec, settings otherwise as shipped) pages made the river valley's high view 6 ms faster and its floor 10 ms
slower: the opaque pass there went from 15.2 to 23.4 ms and the prepass from 3.0 to 4.7 ms, with 1,835 page draws a frame. The
high view hides little, the floor most of what is in the frustum.

The page draws were written for two-phase occlusion against the depth pyramid (Karis, "Nanite", SIGGRAPH 2021; nvpro
vk_lod_clusters), but the renderer only set it up when the meshlet path drew the opaque passes
(`rendering/mesh_shading/meshlets` and `opaque_passes`, both off by default). A paged MultiMesh's cull job has no occlusion of
its own either, as it leaves that to the clusters. So at default settings nothing hidden was ever skipped. Now a paged surface
in the camera's opaque list is enough, with `rendering/mesh_shading/occlusion_culling` (on by default) as the switch. Three
faults showed up once it ran:

- The colour pass's pyramid was only built when some GPU-culled MultiMesh or cluster draw asked for it.
- The prepass's second phase dropped a paged MultiMesh's clusters in a frame where the GPU culls had a second phase too.
- `textureSize()` of a level that differs per invocation gets the first invocation's answer on llvmpipe, so clusters in view
  were taken for hidden (101 pixels of sky in the bench). The size now comes from level 0.

`RenderingServer.get_perf_feature_counters()` has `paged_surfaces`, `page_clusters_held_back`, `page_clusters_tested` and
`page_clusters_hidden`. The bench takes `--wall`, `--copies` and `--step`; the gate's `hidden_differing_px` compares the
test on and off with a camera that jumps aside every frame, and `hidden_clusters` shows that it ran.

The pool: 486 MB (VRAM / 48) could not hold the high view even at the coarsest scale (4,224 pages wanted, 3,895 slots), and the
floor (3,374) stayed above the 70% it takes for detail to come back. With 2 GB the high view settled at 813 MB at full
detail, which VRAM / 24 holds below the 85% mark.

Not timed on a 4090 yet. Copies wholly hidden still go through the traversal; only their clusters are rejected.

What is left to draw is counted too (28 Dec): `page_ktris_drawn`, the thousands of triangles of the pieces the colour pass
drew, and `page_clusters_small`, those of the pieces under 16 pixels across. A piece's circle is the measure, so it is a little
generous. In the landscape bench, its valley floor cut down for the cloud (stones within 150 m, 960x540, a quarter of the
pages still on their way): 9,297 pieces drawn of 15,523, 1.09 million triangles, 3,474 pieces under 16 pixels. Slot 15's
floor drew 308,604 pieces of 366,904 on 2.07 million pixels; at the same 118 triangles each that is about 36 million.

## Displaced surfaces and the error budget (23 Dec)

Two faults seen on lavapipe in the rocks scene with raster pages on, both general:

- A surface whose material writes `VERTEX` is simplified by errors measured on its rest shape. That holds for sway and
  small offsets, not for a surface the shader makes: a flat grid raised to a heightfield (ground prints, snow), a water
  grid, a cloth read from a texture. There every group's error is 0, so the coarsest cut draws. The resident raster
  cluster LOD (on by default) and the path tracer's cluster LOD of captured surfaces had it too. Unreal's
  landscape builds its Nanite mesh from the heightfield itself, not a flat grid raised in the material (Epic, "Bringing
  Nanite to Fortnite Battle Royale in Chapter 4"), as Landscape3D does here. Rule (`MeshStorage::mesh_surface_cluster_lod_holds()`): under such a material the
  hierarchy stands in only if the mesh brings LODs of its own (also made on the rest shape), if its owner called
  `RenderingServer.mesh_set_cluster_lod(mesh, true)` (Landscape3D, TreeWind3D's pieces) or if it is a foliage hierarchy.
  Otherwise the raster draws the hierarchy's leaves, still culled by cluster, the pages leave it to its buffers, and the
  path tracer traces the whole captured copy.
- The pages allowed 1 px of error where the resident cluster LOD allows 0.25 (`cluster_lod_threshold_scale` x the mesh LOD
  threshold), and ignored `lod_bias`. Same default now, and the bias divides it.

`docs/bench/displaced_lod` (Precheck "smoke displaced LOD") holds both: grids raised by the material and grids with a high
LOD bias differ from the whole draw by 0 px, by clusters and from pages. Before: 13,839 and 6,380 of 28,800.
