# Heavy meshes by clusters on phones

24 Dec 2026. The Mobile renderer draws a heavy lone mesh (a tree, a scanned rock) by its clusters: those in view, each as
coarse as its distance allows. Forward+ has done so for a while (docs/ideas/gpu-driven-plants.md, steps 5a and 5c); this
is the same hierarchy drawn in a way every phone can run.

## Sources, latest first

- Arm, "Mori to Nanite: billions of triangles on mobile" (June 2026): a mesh of 634,000 triangles went from 5.0 to 38.2
  frames a second on a Mali-G925 once drawn by clusters. It gives no cost for the culling itself.
- Karis, "A Deep Dive into Nanite Virtualized Geometry" (SIGGRAPH 2021): the hierarchy's cut, a test per cluster.
- Wihlidal, "Optimizing the Graphics Pipeline with Compute" (GDC 2016): what survives is copied into one index buffer.
- Kuth, Oberberger, Kawala, Reitter, Michel, Chajdas and Meyer, "Towards Practical Meshlet Compression" (2024): indices
  decoded on the GPU from bits that say which corners name a new vertex.
- Cao, "NanoMesh" (Tencent, SIGGRAPH Advances 2024): clusters on phones, at most 128 triangles with 8-bit indices.
- NVIDIA, vk_lod_clusters: compressed clusters in memory, attributes and references as short offsets.
- Haar and Aaltonen, "GPU-Driven Rendering Pipelines" (SIGGRAPH 2015): clusters under one indirect draw.

## What is built

`ClusterCompactRD`, `cluster_compact.glsl`, setting `rendering/gpu_driven/cluster_culling_mobile` (on):

1. **Cull**, a thread per cluster: the hierarchy's cut, the view's planes, and for the camera the cone of a cluster that
   faces away.
2. **Allocate**, one thread: each surface and view gets a range of the frame's index buffer. Where the buffer is full the
   mesh is drawn whole, as before, and the buffer is larger a few frames later (4 MB at first, 32 MB at most).
3. **Copy**, a workgroup per cluster drawn: its indices, decoded from the packed clusters, into the range.

Then one indirect draw a surface and view. No draw count written by the GPU, no draw per cluster, at most four storage
buffers a pass: Vulkan 1.0 phones have no more. Shadow views are cut from the main camera's distance, at half a pixel of
error or the setting's, whichever is coarser.

Drawn whole still: MultiMeshes (culled per record, docs/ideas/mobile-multimesh-culling.md), skinned and blended meshes,
and any under `rendering/gpu_driven/cluster_culling_min_triangles` at its detail level. Pages, streaming and the software
rasterizer stay with Forward+.

## Leaves

The hierarchy measures its error as a distance and thins a mesh by collapsing edges. A leaf is mostly edge, so a tree went
thin at the Medium and Low mesh LOD thresholds (2 and 4 px) and then bare, on Forward+ too. A mesh of thin open pieces
(an eighth or more of its edges open, counted by position, a card's two faces as one) therefore gets no hierarchy: its own
detail levels are cut into clusters each. Generated trees enlarge the leaves each level keeps.

Leaf cover kept, the pixels a birch covers against its full mesh (Mobile, thresholds of 1, 2 and 4 px):

| Distance | Hierarchy, its lost area bounded in square pixels | Own levels by clusters |
|---|---|---|
| 15 m | 99, 95, 85% | 100, 100, 97% |
| 36 m | 96, 87, 55% | 96, 97, 98% |
| 90 m | 85, 45, 25% | 95, 95, 95% |

Bounding the loss as a share of the group's own area as well (a tenth) kept the cover too, but the groups then stay fine:
1.9 million camera triangles for a tree 36 m away at Low, where its own level has 196,000.

The picture is the one without clusters (67 dB or better), so what clusters save on a leafy mesh is what lies outside the
view. `docs/bench/mobile_parity --subject=plants`, a tree 20 m off with its crown above the frame, in the frames that
draw most: 3,349,214 to 718,462 triangles for the camera, 5,303,725 to 4,649,294 for the shadows.

Solid meshes (rocks, scans) take the hierarchy. A rock of 1.05 million triangles against its full mesh, with its own detail
levels and with clusters:

| Distance, threshold | Triangles, camera | Likeness (PSNR) |
|---|---|---|
| 7 m, 0 px | 1,050,624 to 720,573 | the same |
| 7 m, 1 px | 525,312 to 294,774 | 47.2 to 52.7 dB |
| 7 m, 4 px | 131,326 to 128,582 | 38.2 to 41.4 dB |
| 25 m, 1 px | 65,662 to 141,031 | 48.2 to 49.7 dB |
| 25 m, 4 px | 16,414 to 48,507 | 40.2 to 45.0 dB |

## Memory

Forward+ keeps the hierarchy as a table of 112 bytes a cluster and a second index buffer. On the Mobile renderer it is one
packed buffer (`ClusterPack`, `cluster_pack.h`), and nothing else of it stays in graphics memory:

- A bit per corner says whether it names a vertex for the first time; any other corner is a short count back (Kuth et
  al.).
- The vertices are differences from the lowest of their run. A cluster of leaves takes them from all over the mesh, but a
  leaf's own follow one another, so runs of a few near vertices take a few bits each.
- Each cluster picks its own widths. The sphere and error that a group of clusters shares are stored once, the cone in 32
  bits without its apex.

Buffers of a whole scene with one tree of 159,000 leaves, without clusters 177 MB. The hierarchy's columns were measured
on the tree's 3.05 million triangles before leafy meshes left it (6.6 million over all its levels):

| Setting | Hierarchy, table and index buffer | Hierarchy, packed | Own levels, packed (now) |
|---|---|---|---|
| Low | 268 MB | 202 MB | 201 MB |
| Medium | 277 MB | 211 MB | 207 MB |
| High | 282 MB | 216 MB | 218 MB |

What is left is the packed clusters and the frame's index buffer, which grows to what is drawn and shrinks again after 600
frames that needed half of it or less. Packed or not, the pictures are the same to the pixel. The mesh's own index buffers
stay: the whole-mesh path draws from them.

## Cost

- The hierarchy is built on a worker thread when the mesh is loaded; until then the mesh is drawn whole.
- Times need a phone: docs/ideas/mobile-phone-checks.md.

## What waits in line holds no arrays (24 Dec)

A surface's clusters are cut on a worker, a few at a time. Until its turn each held a copy of the surface's arrays, and
so did each heavy surface until its detail levels were written to their file. A scene that grows or loads its plants
adds hundreds of surfaces before its first frame, when nothing collected finished work: the valley's 22 plant sets kept
about 630 MB of copies of what the device already held. On a phone both come out of one memory, and these copies are of
the kind the system counts against the game.

- **Clusters**: the line holds at most 32 MB of arrays (Unreal bounds its build queues by memory in the same way,
  `FMemoryBoundQueuedThreadPoolWrapper`). A surface past that waits with nothing but its number. Its arrays stay in its
  own vertex and index buffers and come back through the device's asynchronous downloads when the line has room, 4 MB a
  frame, without stalling. A surface freed meanwhile costs nothing; intermediate meshes of a growing plant often are.
  Checked by a hash of the arrays before and after for each of the valley's surfaces: the same bytes. Mobile only: the
  desktop renderers' hierarchies name their page files by the arrays.
- **Detail files**: a new surface also collects the finished files, not only a drawn frame, and more workers write while
  more than 32 MB waits (up to half the pool).
- With `--verbose` the line reports itself once it is empty: `MESH_CLUSTER_QUEUE`.

The valley's plants, Mobile renderer, 4 cores, the engine's own memory:

| | before | after |
|---|---|---|
| first launch, peak | 813 MB | 633 MB |
| first launch, 120 frames later | 536 MB | 242 MB |
| next launch, peak | 775 MB | 488 MB |
| next launch, plants ready | 525 MB | 237 MB |
