# Tetrahedral cages for ray tracing animated plants

Paulo's pick, 4 Dec 2026: cages first, then RTX Mega Geometry. The problem is in
[animated-foliage-ray-tracing.md](animated-foliage-ray-tracing.md). Wind-animated plants are vertex-captured
instance by instance, and each instance gets its own BLAS. On the bamboo shot that came to 488 M animated triangles
and about 62 GB.

## Source

Holger Gruen, Carsten Benthin, Michael Kern, David McAllister (AMD): Ray Tracing Massive Amounts of Animated
Geometry. Proc. ACM CGIT 9(4), art. 49, HPG 2026, DOI 10.1145/3820014. Authors' version:
https://gpuopen.com/download/TetrahedralMeshes_AuthorsVersion.pdf. Blog:
https://gpuopen.com/learn/ray-tracing-massive-amounts-animated-geometry/.

### The method

- Cage: a regular voxel grid over the asset. Empty voxels are dropped, and each remaining voxel is split into six
  tetrahedra (Freudenthal / Kuhn split). Tets that touch no geometry are dropped.
- μMesh: every triangle is clipped against the four planes of each tet it crosses. The pieces inside a tet form that
  tet's μMesh, with clipped vertices deduplicated and shared with neighbours. Clipping is required because
  neighbouring tets deform the same triangle differently. The paper's numbers:
  - clipping multiplies triangles by 1.3 to 2.3 and vertices by 1.4 to 3.7;
  - a tree with a 9x12x9 grid has 2.32k tets, and its triangles go from 1.58 M to 2.55 M.
- μBLAS: one static BLAS per μMesh, built once in rest pose and shared by every copy of the asset.
- Per instance and frame, only the cage's vertices move. Each tet is one ordinary instance in the TLAS, pointing at
  its μBLAS with the transform O·A·M⁻¹:
  - M = [v1-v0, v2-v0, v3-v0 | v0] is the rest tet;
  - A is the same matrix for the animated tet;
  - O is the object's transform.
  Inside a tet the map is affine, so rays stay straight. Normals take the inverse transpose.
- Cracks: neighbouring tets map their shared faces slightly differently, so about 0.01% of rays can slip through.
  Growing each tet by 2.5e-6 closes them. The paper's exactly watertight variant (4D barycentrics, procedural
  geometry) is 19 to 80 times slower and not for real time.
- Animation: a function over the cage vertices, or bones. With bones, a cage vertex takes the four largest weights
  of the nearest original vertex. Shading skins the hit triangle's rest normals.
- Numbers (RX 9070 XT, one primary and one shadow ray per pixel):
  - 25 trees: 209.7 MB, 2.96 ms. 500 grass clumps: 145.6 MB, 1.35 ms.
  - The showcase: 585 M uniquely animated triangles at 60 fps at 1080p.
  - The classic per-instance BLAS approach for the 25k-plant scene: up to 80 GB, over 300 ms of updates.
- Limits (blog): less suited to topology changes, very small-scale motion, or sharp deformations.
  - In our plants, leaf flutter (6 to 10 Hz per leaf, millimetre to centimetre scale) is small-scale motion. The
    cage carries the plant's bend and its branch sway; flutter then lives in the hit shader's normal (as raster
    already treats it as a shading-scale motion; the tree leaf material already traces it static).

## In this engine

1. **Cage builder (CPU, per mesh surface):** voxel grid, Kuhn split, clipping into μMeshes. It runs once per mesh
   with results cached by mesh, like the merged-MultiMesh bakes. Each piece is kept as an index range in one shared
   vertex and index buffer per mesh, so each μBLAS is a geometry range, not a separate allocation.
2. **Cage animation from the material's own vertex():** we don't write a wind function twice. Each cage vertex takes
   the vertex() inputs of its nearest mesh vertex (UV, UV2, COLOR, CUSTOM0 to 3, NORMAL): the paper's
   nearest-vertex rule for bone weights, applied to all vertex() inputs. The cage then goes through the existing
   vertex capture as a tiny point mesh, one capture per instance of only cage-vertex count (about 2k to 6k points,
   not 600k).
3. **TLAS:** each tet becomes an instance with the transform above. Per grove that is about 2k instances, so about
   1.5 M instances for the shot's 660 groves. That needs the persistent instance slots and a GPU pass that writes the
   instance records from the captured cage (no CPU round trip).
4. **Hit shading:** the tet instance's index gives the μMesh. Its triangle maps back to the source triangle (stored
   per μMesh triangle), so attributes, materials and the hit shader's vertex() re-run are unchanged. The normal
   follows the inverse transpose of the tet's matrix.
5. **Opt-in:** shaders marked `rt_vertex_far_rest` (vertex() only sways a real mesh) use cages instead of capture.
   This replaces the interim rest-mesh path past 10 m, so every plant keeps its sway, on screen or off.
6. **Checks:**
   - a sphere test for cracks;
   - a bamboo grove at 100% crop, capture against cage, raster against path tracing;
   - bench memory and time on the cloud and on the 4090.

Mega Geometry comes later as an NVIDIA path that can sit on top: the blog says cages coexist with partitioned TLAS and
cluster-based acceleration structures.

## Build order

1. The cage builder and μMesh clipping, with unit tests: area kept, every piece inside its tet, shared vertices
   deduplicated.
2. Static cages: tets with identity animation, traced and compared with the plain mesh.
3. Cage capture via vertex(), with the GPU instance writer.
4. Replace the far-rest path for opted-in shaders, then measure.

## Status

- Step 1 (4 Dec): `rt_build_tet_cage()` in `render_raytracing_tet_cage.h`, with tests: area kept per source triangle,
  pieces inside their tets, winding kept, barycentrics rebuild the positions, cage corners shared and on the grid,
  nearest mesh vertex exact.
- Step 2 (4 Dec): `rendering/pathtracing/tet_cages` (off while in development). A static surface whose shader has
  `rt_vertex_far_rest` is traced through its cage: the pieces become one internal mesh with the source's attributes
  interpolated per piece vertex, one BLAS per tet over its index range, one TLAS instance per tet, each grown by
  2.5e-6 about its centre. Cages are built on the CPU, one a frame, the plain mesh standing in meanwhile.
  - The plants bench bamboo (`--close=127`): 270k culm triangles become 1919 tets and 513k pieces (x1.9, inside the
    paper's x1.3 to x2.3); leaves 384k into 299 tets and 426k pieces (x1.1).
  - Path traced against the plain mesh at 640x360: mean difference 0.008/255 (side view) and 0.07/255 (top view).
    The 0.06% of pixels that differ lie on grazing silhouettes, most likely because piece vertices store normalised normals: the hit's
    interpolated normal turns by under a degree where neighbouring normals diverge, and the facing test flips there.

- Step 3 (4 Dec): cages move. An off-view rested surface with a built cage captures its cage corners through its own
  `vertex()` (a point mesh, one point per corner, carrying the nearest vertex's inputs); `tet_cage_transforms.glsl`
  writes each tet's transform O·A·G·M⁻¹ (since step 4b, the whole TLAS record; see below). Instances of a MultiMesh each get their
  own transforms; every copy still shares the per-tet BLASes. Caged moving surfaces skip persistent slots. Skinned and
  blend-shape surfaces keep far-rest (their deformation runs before `vertex()`).
  - Check: a column bent hard in `vertex()` (one MeshInstance3D, three MultiMesh records), path traced at 640x360
    with every surface forced to rest: caged, 0.3% of pixels differ from the full capture, all single pixels on
    silhouettes and shadow edges (the cage is piecewise linear); frozen far-rest differs on 6.9%.

- Step 4, first numbers (4 Dec, lavapipe, so relative only): `docs/bench/cages`, a 4224-triangle swaying column,
  three in view and a grove behind the camera, 320x180, 1 spp. The cage has 144 tets, so each moving copy is 144 TLAS
  instances.

  | behind the camera | full capture | far-rest (frozen) | cages |
  |---|---|---|---|
  | 300 + 60 copies | 889 ms, 528 MB | 42 ms, 52 MB | 173 ms, 145 MB |
  | 900 + 60 copies | | 50 ms, 53 MB | 325 ms, 295 MB |

  Cages cost a quarter of full capture's memory and a fifth of its time here, and keep the motion far-rest drops.
  Over far-rest they add about 0.25 MB and 0.25 ms per copy on lavapipe, nearly all of it the TLAS (52k to 140k
  instances), whose build runs on the CPU there. The vertex capture of the corners took 5 ms for 960 copies. The real
  cost of a TLAS this size needs the PC; until then `tet_cages` stays off by default.

- Step 4b (4 Dec): the CPU work per copy removed, and coarser cages.
  - The GPU writes the cage tets' TLAS records whole (transform, custom index, mask, hit group and flags, BLAS
    address) into a block after the CPU's records (`TLASBuild::appended_records`, Vulkan and D3D12), so the CPU
    writes nothing per tet per frame. `RenderingDevice::acceleration_structure_instance_encode()` gives the driver's
    record layout; BLAS addresses are re-encoded when compaction moves them (`acceleration_structure_get_relocation_serial()`).
  - Copies of a MultiMesh share one entry per tet: the hit reads its record's MultiMesh index from a table
    (`RT_GEOM_FLAG_CAGE_RECORD`, `rt_cage_records`) instead of a 160-byte entry per tet per copy.
  - Cage resolution follows the mesh: about 256 triangles per tet, at least 6 cells across
    (`triangles_per_tet`, `min_cells_per_axis`). The test column falls from 382 tets to 54.
  - Lavapipe, 3000 copies behind the camera, 160x90: full capture 8046 ms and 3709 MB, far-rest 49.5 ms and 53 MB,
    cages 172 ms and 226 MB. The coarser cage shows at an extreme bend (2148 px of a 640x360 frame differ from full
    capture, on silhouettes); plant sway is far smaller. A 4090 rerun decides the default.
- Default review (6 Dec): cages replace far-rest (frozen) for off-view `rt_vertex_far_rest` surfaces, so against
  today's default they add memory and time (about 0.25 MB and 0.25 ms a copy on lavapipe) and buy off-view sway in
  shadows and bounces; against full capture they save about three quarters. With partitioned TLASes (on by default
  where the GPU has them) the moving path was off and cages traced frozen, one CPU instance per tet; fixed: the GPU
  now writes partitioned records (docs/ideas/partitioned-tlas.md, "Cages in partitioned mode"). Default stays off
  until the 4090 run: cages vs far-rest vs full, PTLAS on, time, memory and frame difference.
- Next, cage resolution from the plant's bend (Vegetation, 3cf98f69: `PlantGenerator.get_bend_bounds()` and
  `GrassField3D.get_bend_bounds()`, angle, largest vertex move and reach per wind speed). A cage is piecewise linear, so
  a stem bent through angle a over reach r, cut into n cells along it, strays from the true arc by about r a / (8 n^2)
  (the sagitta of each cell's chord). For a tolerance e, n = sqrt(r a / (8 e)): a 13 m bamboo culm at 7 m/s (move
  1.54 m, a about 0.24) needs 6 cells for 1 cm, the 20 m/s bend (4.65 m) about 11. Today's fixed minimum of 6 cells
  per axis holds the 7 m/s case; the builder will take n along the plant's height from these bounds.

- Build cost (13 Dec). Steady frames spend about 0.5% of the cages bench's CPU in the engine (perf, lavapipe), so the
  CPU cost of cages is their build: a 660k-triangle surface (a grove's size) took about 3 s of CPU on the cloud box
  for its three levels, all on the render thread in one frame (the 4090 batch saw 133 ms of builds per 60 frames on
  the meadow). Changes, each against the established method:
  - Point location in Kuhn's split (Freudenthal's triangulation, as in piecewise linear continuation and simplex
    noise): the tet holding a point is given by the order of its coordinates in the cell. A triangle whose three
    corners lie strictly inside one tet (by 1e-7 in barycentrics, so the neighbours' clips leave nothing of area) is
    its own piece, with no clipping against the cell's six tets. Most triangles are far smaller than a cell.
  - Piece vertices are keyed by their source triangle, so they are deduplicated in a short per-triangle list instead
    of a map over the whole mesh. The ids come out in the same order.
  - Together: 3005 to 605 ms for the three levels of that surface, and every output array identical (hash of all of
    them, four test meshes).
  - The build runs on the worker pool, as engines build streamed assets off the render thread; the mesh traces
    without its cage meanwhile and counts as pending, as it did while queued. Its piece meshes upload one level a
    frame, then the BLASes and tables land in the next frame. Lavapipe, 640k-triangle column: the render thread
    spends 196 ms over 4 frames (the largest level's upload about 106 ms) instead of about 3 s in one.
  - `rendering/pathtracing/tet_cage_async_build` (on). Off, the frame that starts a build waits for it, so each cage
    lands on the same frame in every launch: images are bit-identical to the synchronous build (cages bench, 0 px
    at 640x360, and the 640k column). With it on, launches differ only by the frame a cage lands on (LOD history:
    about 400 px at 47-52 dB on the cages bench). The cages bench builds synchronously unless `--async-builds`; the
    grass bench takes `--cage-sync`. `RT_CAGE_BUILD_STATS=1` prints each build's worker and render thread time.
  - Upload budget (15 Dec): one step a view made a meadow's 144 small grass cages take about 580 views to land (each
    has three levels and a BLAS step), and every surface waiting on one counts as pending, so stills and the Precheck
    memory stage waited about 25 minutes on lavapipe at 2.6 s a frame. Steps now run oldest first while the view's
    bytes stay within `rendering/pathtracing/tet_cage_upload_budget_mb` (8 MB; a level's piece arrays, and the BLAS
    step at all its levels' bytes); the view's first step always runs, so a grove's tens-of-MB level still lands one a
    view. It matches the geometry pool's pace (`rendering/streaming/max_page_uploads`, 64 pages of 128 KB = 8 MB a frame,
    geometry-streaming-pool.md). 0 restores one step a view.
  - The first frames (24 Dec): since the near plants' triangle budget (vertex_capture_triangle_budget) every plant group
    near the camera is captured whole until its cages are there, so how soon they come is a cost a player sees: at a
    start, and at every new kind of plant walked up to. A bamboo meadow asks for 97 at once. Counted there, 90 of them:
    29 ms of worker time and 2.75 MB each on average, the largest 320 ms and 23.5 MB. Three things held them up, none of
    them the work itself:
    - Eight builds under way at most, two of them on workers, started once a view, and each takes several frames to read
      its mesh back: two a frame at best. Now as many as 32 MB of source meshes allow, 32 at most, on up to half
      of the threads the worker pool gives to low priority tasks (2 to 8), which terrain and plant tiles share.
    - Three vertices a triangle. Pieces now share the vertices they have on the mesh's own vertices and edges, where
      every attribute is the same from both sides: 2 to 3 times fewer bytes to upload and to keep, the same picture.
    - First come, first served. Now the nearest plants' go first, and those the camera left
      behind last.
    - Counted again, default settings, 32 worker threads: all 97 there by frame 40, before by frame 95.
    - Not done: the finished cages on disk. The paper cuts them in a preprocessing step, and the world cache could hold
      them, but it would save only the worker time: about a frame for a plant walked up to, about a second and a half of
      two threads at a start.

## Step 3 design (4 Dec)

What the code has, and how cage animation fits it:

- **Capture.** `_record_rt_capture()` draws a surface's own vertex arrays through its material's capture pipeline:
  one instance per MultiMesh record, `vertex()` output stored per point in the capture arena. A cage capture is the
  same draw with the cage's point mesh bound instead: one point per cage corner carrying its nearest mesh vertex's
  vertex() inputs (UV, UV2, COLOR, CUSTOM0-3, NORMAL), so the material's own wind moves it. Its request has
  `vertex_count` = cage corners (a few thousand), no TBN and no rest block. It reuses the scheduler and the stamps
  that decide when a surface is recaptured.
- **Tet transforms.** A compute pass reads each instance's captured corners and writes, per tet, the 3x4 transform
  O·A·M⁻¹: M⁻¹ is the rest tet's inverse (built with the cage), A the captured tet, O the capture-to-world transform.
  The tet grows by 2.5e-6 about its centre.
- **TLAS records.** Instances are written by `RenderingDevice` on the CPU (`_tlas_write_instances`, or the keyed
  GPU buffer of persistent slots). It gets an optional transform patch per build: a storage buffer of 3x4
  transforms and the instance keys they replace, copied into the records after they're staged and before the
  build, in the same command buffer. No round trip to the CPU; the CPU still writes everything else (BLAS, mask,
  hit group, custom index), which don't change while a plant sways.
- **Shading.** Normals already follow the instance transform's inverse transpose; the hit's vertex() re-run sees the
  rest attributes of the piece mesh, as it does for the plain rest mesh today.

## Corners take the plant's motion, not one leaf's (24 Dec)

A dump of the grass bench's cages in a 7 m/s wind (captured corners, jobs, tables) showed corners up to 2 m away from
where the plant's bend puts them, on plants 1.8 m wide. The cause is the plant shader's leaf card block, not the wind. A
card scales about its own pivot: past a few metres some cards shrink to nothing and the rest grow up to 2.8 times
(card reduction). A cage corner stands up to a cell off the mesh with the inputs of its nearest vertex, so it ran the
same code and was pulled onto that leaf's pivot, or thrown out from it, and took every leaf in the tets around it along. The
card's swing about its base did the same at a smaller scale.

Two costs came of it: far plants were traced torn, and the cage's level pick (cage-lod.md) read the tearing as sway,
so those plants never left L0. In that dump 1,000 of 13,131 copies would sit at L0 at 1080p, with 88 % of the records.

`IN_RT_CAGE` is a built-in, true only while a cage's corners are captured (a flag of the capture's draw, so no shader
version is added). The plant shader leaves its card block out there. The bend, the trample, snow, fire and the far scale
stay, and the cage's leaves keep their full size, all of them, as a rested or rigid copy's do. The paper's cages carry
bones alone, which have no such term; it lists small motion and sharp deformations as what cages do not suit.

Checked in the cages bench (`--plant=18 --face-grove --mode=cage --budget=1 --near=20 --far=36 --fov=14 --wind=7`, bramble
leaves 20 to 28 m away): the corners' largest distance from the best affine fit of the plant's pose falls from 1.34 m
to 0.21 m, which is the canes' own sway, and the mean difference to a full capture of every vertex from 7.3 to 6.1 levels of 255 (one
frame, 2 samples). Bracken 2 to 14 m away: 5,030 records at frame 60 instead of 7,957.

The meadow of `docs/bench/grass --undergrowth=bracken --wind=7,0` (13,131 caged copies, frame 75), its corners read back
and put through the level pick at the 1 px tolerance of a 1920x1080 picture: 74,128 records before, 17,312 after, of
which 13,131 are the one record every copy needs. Copies at the finest level: 454 before, 35 after. A level for each
block of a cage instead of each copy would have left 54,424 before; after, it leaves 16,792, so it isn't built.
