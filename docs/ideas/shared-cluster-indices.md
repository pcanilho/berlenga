# Clusters without a second copy of the triangles

24 Dec 2026. A mesh drawn by clusters (gpu-driven-plants.md, step 5a) needs each cluster's triangles side by side, so the
renderer kept a second index buffer in cluster order beside the mesh's own. In the valley that copy was 440 MB, as much
as the meshes' own indices and levels together. The triangles are the same, only their order differs, so plants and trees
are now written in cluster order when they are made, and the clusters draw from the mesh's own indices.

## Sources, latest first

- AMD GPUOpen, "Meshlet compression" (2024): packed indices save the most memory, but decoding them costs draw time on
  desktop. Here the desktop's indices stay plain, for the fixed-function draw, and the saving is in not storing them twice.
- Kuth et al., "Towards Practical Meshlet Compression" (2024): used where a compute pass reads the indices, on Mobile
  (mobile-cluster-culling.md, "Memory").
- NVIDIA, vk_lod_clusters: raster and ray tracing read one set of clusters.
- meshoptimizer: `meshopt_buildMeshlets` for the clusters, `meshopt_optimizeMeshlet` for the order inside one.

## How it works

- `SurfaceTool::order_arrays_for_clusters()` runs last when a plant or a tree is made. Every level of 4,096 triangles or
  more is cut into meshoptimizer's clusters (128 vertices, 128 triangles) and written cluster by cluster. Lighter levels
  are drawn whole and stay in vertex cache order.
- The order also says where each cluster starts (`servers/rendering/storage/cluster_order.h`). A triangle can be written in
  three rotations that draw the same; only a cluster's first triangle begins with its lowest vertex index. No table, no flag
  in the mesh format, and it survives saving and loading.
- `MeshStorage` reads the starts back on the worker that would have built the clusters, which is also less work than
  building them. Indices in any other order give themselves away: a run past 128 triangles or vertices, or runs of a few
  triangles. The renderer then builds the clusters and keeps a copy, as before.
- `mesh_surface_get_clusters()` and `mesh_surface_get_cluster_index_buffer()` hand out the mesh's own buffer. Editing a
  surface's indices in place drops its clusters.

## The table

Forward+ kept 112 bytes a cluster: spheres and errors of the cluster's group and of the finer one repeated in every row, a
cone with its apex. It now reads the rows Mobile does (`ClusterPack`): 40 bytes a cluster, each group once beside them (20
bytes), the cone in 4 bytes. One format for both renderers; only what a row's data word points at differs, plain indices
here and packed triangles there. The cone is tested from the cluster's sphere instead of its apex, as meshoptimizer gives
it for a perspective view, which lets a few more clusters through. The last word of a row is kept for how far its vertices
bend.

## Cost

Drawn whole, a level in cluster order runs its vertex shader more often than in vertex cache order: 0.91 to 0.95 times a
triangle instead of 0.79 on a smooth grid, as clusters share no vertices. Drawn by clusters it already did. So only levels
heavy enough for clusters are reordered, and none under the Compatibility renderer, which has no clusters.

## Tried and dropped

Cutting clusters out of the order the triangles already had, by dynamic programming: with bounds as tight as the built
clusters', an oak needed 21,000 instead of 9,027 and a spruce over 41,900 instead of 16,644. On desktop each cluster is a
draw.

## Measured (cloud, software Vulkan)

| | Before | After |
|---|---|---|
| Tree near the camera: cluster indices | 74.3 MB | 6.5 MB |
| Same: clusters kept, camera triangles | 5,263, 672,000 | 5,261, 672,000 |
| Same: pictures | | 93 dB, no pixel off by more than 2 of 255 |
| Same: cluster table | 6.5 MB | 2.4 MB |
| Stand of brambles: cluster indices | 0.9 MB | 0.3 MB |
| Same: pictures | | 61 dB, 19 of 518,400 pixels off by more than 16 |
| Same: path traced, 2 and 24 samples | | 47 and 57 dB: noise, the averages match |

The 6.5 MB left is one mesh with a hierarchy; with `cluster_lod` off none is left.

A solid rock of a million triangles with the new cone test: 591 clusters instead of 589 at 25 m, 649 instead of 625 at 7 m
at a coarse setting, the picture the same to the pixel.

## Left

- A mesh with a cluster hierarchy (solid rock, scanned objects) still has its own buffer: it holds the coarser clusters too.
- Imported models are not reordered yet.
- Shadow jobs that cull for several cascades at once draw a mesh's levels whole, clusters or not. In the meadow over half
  of the triangles in those shadow passes come from levels heavy enough for clusters (4,096 triangles or more): 55 to 58%
  in the near cascades (`heavy_ktris` in `MM_CULL_VIEW`). Next step: cluster jobs that carry the cascade with each record.
- Meshes with bones keep their own triangle order: skinning reads the arrays as they were given.
