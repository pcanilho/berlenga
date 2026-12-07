# Ray tracing wind-animated plants

The path tracer builds wind-animated surfaces from a vertex capture: the raster `vertex()` runs, its output is copied
into a BLAS of the instance's own, and that BLAS is rebuilt or refitted as the plant moves. That is exact, but its
memory and upkeep grow with every animated instance.

## What it cost (issue 430)

The grass bench's bamboo meadow shot, measured 4 Dec 2026:

- 488 M animated triangles were captured each frame. About 660 bamboo groves, at about 600k triangles each, were
  40 to 80 m away. In the path tracer, the impostors past 45 m swap in the full mesh. The grass blades came to only about 3 M.
- Plants in the frame were about 30 M of those triangles; the rest only cast shadows and bounce light into it.
- Each captured instance holds two vertex blocks (displaced and rest), its attributes, a replicated index buffer,
  previous positions, and a BLAS. On the 4090, path tracing took about 62 GB of video memory (24 GB card): 41.5 s a
  frame.

## What others do

- Unreal Engine: world position offset is not evaluated in ray tracing past a culling radius
  (`r.RayTracing.Geometry.StaticMeshes.WPO.CullingRadius`, 120 m by default). Instanced foliage has no WPO in ray
  tracing at all by default, because each displaced instance needs its own BLAS (Epic's ray tracing performance
  guide).
- Indiana Jones and the Great Circle (NVIDIA blog, May 2025): opacity micromaps on vegetation. Its dynamic vegetation
  BLASes are compacted once and then only refitted, never rebuilt. BLAS memory fell 41% and trace time halved.
- Real-time Path Tracing of Massive Dynamic Foliage (van Antwerpen, Gautron, Biddulph, Kubisch, Schmid, Stich; 2026,
  DOI 10.1145/3820021). It combines a partitioned TLAS, automatic clustered LOD and opacity micromaps, and runs to tens
  of millions of plants. This is RTX Mega Geometry; The Witcher 4's forests use it. On D3D12 it is the cross-vendor
  CLAS/PTLAS preview (Oct 2026; the sample's total AS memory fell from 7.5 GB to 774 MB). On Vulkan it is NVIDIA's
  cluster and partitioned acceleration structure extensions.
- Ray Tracing Massive Amounts of Animated Geometry (AMD, HPG 2026, DOI 10.1145/3820014).
  - Each asset sits in a coarse tetrahedral cage, and its pieces are built once as rest-pose mini-BLASes shared by
    every copy.
  - Only the cage animates. A ray entering a tetrahedron is mapped into rest space.
  - For 25,000 swaying plants, memory fell from 80 GB to 1.7 GB, and the per-frame update from over 300 ms to 3.3 ms.
  - It uses plain ray tracing.
  - Motion is piecewise-linear per cage cell, not per vertex.

## Built (interim)

`render_mode rt_vertex_far_rest` marks a `vertex()` that only moves a real mesh, such as the plant shader's wind. Past
`rendering/pathtracing/vertex_capture_rest_distance` (10 m), such surfaces outside the view are traced from their rest
mesh, which every instance shares. Everything in view keeps its captured motion; only the shadows and bounced light
of the rested plants stop moving.

A surface in view with no capture yet is also traced from its rest mesh until its capture arrives, instead of
dropping out. It still counts as pending, so stills wait for the capture.

On the bamboo shot, the animated geometry falls from 488 M triangles to about 60 M. Paulo picked this option on 4 Dec.

## Next

Paulo picked on 4 Dec: tetrahedral cages first, then Mega Geometry. Cages keep every plant's sway on any GPU.
Mega Geometry's clustered LOD and partitioned TLAS follow as an NVIDIA path on Vulkan, on top of the cages. Each
gets its own research note before it is built.

Lossless savings remain on the table either way: entries of a single instance can bind the mesh's own index and
attribute buffers instead of copies.

## Merged MultiMesh memory (7 Dec)

On the 4090, the bamboo shot held about 200 swaying MultiMesh chunks merged for the path tracer. Each held 46.5 MB of
merged vertices, about 42 MB of attributes copied once per copy, its own replicated index buffer and a merged BLAS:
18.7 GB of buffers and 10 GB of acceleration structures, steady from frame to frame.

Only positions and normals move. Unreal's dynamic ray tracing geometry also writes positions alone, and reads the
mesh's own index and vertex factory data for the rest. RTX Mega Geometry instantiates clusters from shared templates,
with only the vertex positions per copy. The merge now does the same:

- Attributes are no longer copied. A merged entry points at the source mesh's attribute buffer and sets
  `RT_GEOM_FLAG_SHARED_ATTRIBUTES`. The hit reads copy r's vertex r * V + v at row v (`rt_attribute_vertex()`). The
  copy count comes from `instance_data_primitive_divisor`, which every merge now sets.
- Replicated indices depend only on the source surface, its LOD and the copy, so every merge of the same surface
  shares one buffer (`RTSharedReplicatedIndices`). Each BLAS reads its first N * I indices. A merge with more copies
  starts a buffer 1.5 times bigger, and older entries keep theirs until they let it go.

- A capture that keeps `vertex()`'s inputs (the rest pose) held them for every copy, in the node's space. Raster gives
  `vertex()` the mesh's own vertex, with MODEL_MATRIX = node x instance. A merge of plain 3D records now stores the
  source's V vertices once (`RT_GEOM_FLAG_REST_SOURCE`), and the hit folds the copy's transform into the model
  matrices (`RT_GEOM_FLAG_INSTANCE_XFORM`), as raster does. The captured position and normal are put back in the
  node's space after `vertex()`. Billboards, particles and compressed sources keep every copy's rest block.
  This also fixes varyings that read VERTEX directly: before, they saw the instance's offset. The displaced varyings
  bench now offsets its tiles off the checker grid. There the merged tiles' error against raster falls from 3.96 to
  2.59, the plain mesh's level.

Lavapipe grass bench PT at a fixed 30 fps: buffers fall from 1607 MB to 1226 MB (attributes and indices), then to
966 MB (rest). The first step is pixel-identical apart from noise (92 dB). The rest step changes the grass varyings
toward raster's: the error against raster falls from 19.0 to 18.6.
