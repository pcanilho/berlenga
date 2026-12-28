# Heavy meshes in a fixed budget on phones

24 Dec 2026. The Mobile renderer kept every detail level of every mesh in graphics memory for good. A generated birch takes
182 MB, of which a tree seen from afar draws less than 2. Now a heavy mesh keeps only its far levels, and its near ones
come from a file when a view needs them, inside a budget that never grows.

## Sources, latest first

- The GPU-driven rendering talk in Arm's Moving Mobile Graphics course (2026): the culling buffers of five
  large phone games take 1 to 60 MB; vertex data is what fills memory, 400 MB and more.
- Arm, "Mori to Nanite: billions of triangles on mobile" (June 2026): clusters on a Mali-G925 with the desktop renderer.
  Unreal's own table of mobile features lists no Nanite in any of its mobile paths.
- Google, Android distribution dashboard (page of October 2026, data of November 2025): 62% of phones have Vulkan 1.1 and
  27% Vulkan 1.3 or later. Mesh shaders are an extension on top.
- Unity 6 Mesh LOD: every level's indices sit in the mesh's own index buffer over the same vertices. Smaller than separate
  meshes, but all of it stays loaded.
- Unreal, static mesh LOD streaming (`r.MeshStreaming`, "Num Streamed LODs"): a mesh's near levels come and go under the
  same budget as texture mips, the far ones stay.
- Cao, "NanoMesh" (Tencent, SIGGRAPH Advances 2024): clusters on phones start from the coarsest and load finer ones by what
  culling asks for.
- Sander and Mitchell, "Progressive Buffers" (2005): vertices ordered so that a coarse level reads only the front of the
  buffer; the rest can be left out.

## Why not Forward+'s pool

Forward+ streams 128 KB pages (docs/ideas/geometry-streaming-pool.md). Its draws read them in a mesh shader, by device
address. Without mesh shaders a page would have to be read as a storage buffer in vertex(), one more than the Mobile
shader's 13, and phones with Vulkan 1.0 drivers allow 4. Its page files hold a hierarchy that leafy meshes do not have
here (docs/ideas/mobile-cluster-culling.md, "Leaves"). A level's own vertex and index buffers need nothing of the GPU.

A copy in system memory, which Forward+ starts from, saves nothing on a phone: it is the same memory. So the levels wait in
a file.

## What a level takes

Megabytes with every level from this one to the last (vertices, attributes and indices, vertices ordered as below):

| Error, m | Birch, bark | Birch, leaves | Second tree, bark | Second tree, leaves |
|---|---|---|---|---|
| 0 (full) | 86.3 | 88.1 | 63.0 | 181.2 |
| first level | 56.0 | 66.3 | 41.9 | 102.9 |
| 0.05 | 1.5 | 19.0 | 1.3 | 10.6 |
| 0.1 | 0.7 | 9.9 | 0.5 | 5.5 |
| 0.4 | 0.05 | 2.2 | 0.04 | 1.2 |

Small plants take 2 to 50 KB in all and are left alone.

## Design

- Which meshes: static triangle surfaces with levels of detail that take 1 MB or more. Bones, blend shapes, moving vertices,
  meshes made for in-place updates and those without coarser levels stay whole.
- Order: vertices go coarsest level first, so a level's vertices are the front of the buffer. The levels coarser than 1/64
  of the mesh (256 KB at least) are made with the mesh and never leave.
- File: every level's new vertices and its indices, compressed with zstd, under `user://mesh_levels` (on iOS in the
  app's caches: `user://` is backed up there). It is named by a
  digest of the arrays, so the next launch finds it, and read back once before it is trusted. Clusters are kept in a
  second file next to it and are not built again. A cluster file that can't be read leaves the mesh without clusters, not
  without its near levels.
- Asking: each pass clamps the level it picks to the finest one there and records what it wanted. All passes of a frame clamp
  alike, so the counts of the GPU culling agree with the index buffers. What is there changes only between frames.
- Budget: `rendering/streaming/mesh_level_budget_mb`, by default 1/16 of the phone's memory between 128 MB and 1 GB. The
  level whose error is largest on screen comes first; one that no view asked for in 30 frames goes when room is needed.
- Loading: two reads at a time on workers, 8 MB of upload a frame, straight into new buffers; the vertices already there are
  copied over on the GPU. Dropping copies the front into smaller buffers. Kept shadows are drawn again after either.
- Frames of a fixed length (`--fixed-fps`, movies) wait for the levels, so each launch draws the same pictures.
- Whole again: a mesh whose buffers are edited, handed to a script, drawn by an indirect MultiMesh or by a shader that reads
  `VERTEX_ID` leaves its levels for good. Its arrays read back as they were added, in the first order.
- Off in the editor and on Forward+.

## Results

Lavapipe, Mobile, 320x180, 24 Dec 2026. No phone has run it: no times are claimed.

One birch (all buffers of the scene, MB):

| Distance | Levels | Whole | Picture |
|---|---|---|---|
| 60 m | 16.1 | 203.0 | same |
| 25 m | 24.2 | 214.6 | same |
| 10 m | 111.2 | 238.8 | same |
| 4 m | 244.8 | 239.0 | same |

At 4 m every level is in, and the clusters pack 6 MB worse in this vertex order.

- Eight birches in a MultiMesh: 12.1 MB instead of 203.0 at 60 m, 93.8 instead of 210.5 at 10 m; the seven pictures compared
  are the same (the run without levels hit its time limit before the eighth).
- Two birches with kept shadows under a 64 MB budget (205.8 asked for): 59.3 MB used. Same pictures at 60 and 25 m, 23.0 dB
  at 10 m and 39.3 at 4 m: the price of too small a budget is coarser near trees.
- Two different trees on both sides of a camera that turns round every 45 frames, 160 MB: 5 loads, then none.
- Solid mesh with a hierarchy against its original triangles: 43.1 to 53.7 dB with levels, 43.8 to 54.0 without; 22.4 MB
  instead of 95.0 at 60 m.
- The parity scenes with plants, field, grass and shadow draw the same picture with and without.
- Loading a saved birch on a loading thread: 1.3 s with the files there and 1.7 s when they are written, 1.7 s without
  levels. Peak memory of the process, for two loads: 1.41 GB instead of 1.79. The three surfaces' files take 117 MB on disk.

Unit tests: `*MeshLevel*`.

## Limits

- A mesh is the unit. A near tree needs its finest level whole, and one hero tree can fill a small budget.
- The first launch writes the files. An export does not carry them: they would double what the package holds of each mesh.
  `mesh_level_cache_limit_mb` (2 GB) bounds the folder; the files used least recently go first. A project whose meshes
  need more writes some of them at every launch.
- A MultiMesh asks for the level of its nearest instance. One whose box holds the camera asks for the finest.
- A viewport drawn once and a probe draw what is there, which may be coarser than what they wanted.
- Outside fixed frames, a near level shows some frames after it is asked for: a jump of the camera shows the coarse one first.
