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

The hierarchy measures its error as a distance, and a leaf is mostly edge: at the Medium and Low mesh LOD thresholds (2
and 4 px) a tree's crown went thin and then bare, on Forward+ too. The bound foliage pages already had
(`rendering/gpu_driven/cluster_foliage_coverage_error`, the area a group may lose) now holds for any mesh of thin open
pieces, found by its open edges: a quarter or more of them.

One tree of 159,000 leaves, 36 m away, against its original triangles:

| Setting | Triangles, camera | Shadows | Likeness (PSNR) |
|---|---|---|---|
| Low, detail levels | 195,890 | 295,058 | 31.0 dB |
| Low, clusters without the bound | 46,496 | 30,495 | 28.9 dB, bare |
| Low, clusters | 132,694 | 135,646 | 31.6 dB |
| Medium, detail levels | 367,499 | 563,389 | 31.6 dB |
| Medium, clusters | 382,613 | 473,340 | 35.4 dB |
| High, detail levels | 672,429 | 1,039,928 | 32.5 dB |
| High, clusters | 737,213 | 473,340 | 36.9 dB |

The leaves stay on Forward+ too: 35.1 dB at Medium, where they were thin before.

Far away the levels already fit; near, where a tree fills the view and reaches past it, the gain is larger.
`docs/bench/mobile_parity --subject=plants`, a tree 20 m off with its crown above the frame: 3,349,214 to 348,673
triangles for the camera, 5,303,725 to 1,999,311 for the shadows in the frames that draw most.

## Memory

Forward+ keeps the hierarchy as a table of 112 bytes a cluster and a second index buffer. On the Mobile renderer it is one
packed buffer (`ClusterPack`, `cluster_pack.h`), and nothing else of it stays in graphics memory:

- A bit per corner says whether it names a vertex for the first time; any other corner is a short count back (Kuth et al.).
- The vertices are differences from the lowest of their run. A cluster of leaves takes them from all over the mesh, but a
  leaf's own follow one another, so runs of a few near vertices take a few bits each.
- Each cluster picks its own widths. The sphere and error that a group of clusters shares are stored once, the cone in 32
  bits without its apex.

Buffers of the whole scene with the tree above (3.05 million triangles), without clusters 177 MB:

| Setting | Table and index buffer | Packed | Clusters add |
|---|---|---|---|
| Low | 268 MB | 202 MB | 25 MB, was 91 |
| Medium | 277 MB | 211 MB | 34 MB, was 100 |
| High | 282 MB | 216 MB | 39 MB, was 105 |

What is left is the packed hierarchy (6.6 million triangles over all levels) and the frame's index buffer, which follows
what is drawn. The pictures are the same to the pixel. The mesh's own index buffers stay: the whole-mesh path draws from
them.

## Cost

- Memory: see below.
- The hierarchy is built on a worker thread when the mesh is loaded; until then the mesh is drawn whole.
- Times need a phone: docs/ideas/mobile-phone-checks.md.
