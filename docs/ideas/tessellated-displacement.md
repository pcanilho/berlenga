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

## Steps

1. Tessellation table (done 6 Dec): NVIDIA's open table from vk_tessellated_clusters (Apache-2.0, built with Karis's
   method), vendored in `thirdparty/nv_tessellation_table`, read through `RTTessTable` (lookup of any factor order by
   rotation and mirror). Tests check all 286 patterns: they cover the triangle counter-clockwise, and edge k carries
   exactly its factor's equal segments, so neighbours meet without cracks.
2. `DISPLACEMENT` output and `displacement_max` in the shader language; `TerrainMaterial3D` and rock materials write
   it from layer height and the scans' ranges.
3. Compute dicing (classify, split, emit), table templates, instantiation into RTClusters.
4. Hit-shader mapping back to base triangles.
5. PC A/B: valley ground and cliff close-ups, raster vs PT at 100% crop, perf_gate.
6. Mesh-shader raster path.
