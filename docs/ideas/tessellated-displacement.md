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

## Steps

1. Tessellation table (done 6 Dec): NVIDIA's open table from vk_tessellated_clusters (Apache-2.0, built with Karis's
   method), vendored in `thirdparty/nv_tessellation_table`, read through `RTTessTable` (lookup of any factor order by
   rotation and mirror). Tests check all 286 patterns: they cover the triangle counter-clockwise, and edge k carries
   exactly its factor's equal segments, so neighbours meet without cracks.
2. `DISPLACEMENT` output and `displacement_max` in the shader language; `TerrainMaterial3D` and rock materials write
   it from layer height and the scans' ranges.
3. Compute dicing (classify, split, emit), table templates, instantiation into RTClusters. First part done 6 Dec:
   `RenderRaytracing::_dice_prepare` / `dispatch_dicing` (render_raytracing_dice.cpp, raytracing_dice.glsl) dice every
   displacing mesh instance surface with uncompressed vertices each frame (count, budget scale, emit, draw arguments),
   capture the dice mesh with an indirect draw and rebuild its BLAS in place. Settings
   `rendering/pathtracing/tessellated_displacement`, `displacement_dice_rate` (2 px), `displacement_triangle_budget`.
   The dice mesh's buffers are bound to the pass, not only addressed, so the render graph orders the capture draw and
   the index copy after it. Lavapipe check: a 4 m plane of 32 triangles traces the same relief as its 8192-triangle
   version. Splitting done 6 Dec: a base edge takes up to 176 segments; a triangle past 11 is cut into an N x N grid
   of sub-triangles whose corners on base edges snap to that edge's exact points (so neighbours with another N still
   meet), one record per sub-triangle, emitted by an indirect dispatch. Lavapipe: the 32-triangle plane's silhouette
   matches the 8192-triangle reference to 13 pixels in 61,000 (edge noise), no holes, smooth shadow edges. Still to
   do: skinned sources, cluster templates per pattern. Compressed sources done 6 Dec (d0bc7eea): they dice into an
   uncompressed mesh, and captures drawing another surface decode with that surface's bounds and UV scale. Dice
   meshes are sized from the triangles they needed a few frames before (x1.25, power-of-two steps, shrinking after 60
   quiet frames), the view's `displacement_triangle_budget` shared out in proportion.
   MultiMesh copies done 6 Dec: per copy, as NVIDIA's tessellated clusters tessellate per instance. Each view picks the
   copies whose mean edge (scaled bounds' area over the triangle count, at the bounds' nearest distance) spans more
   than the dice rate, largest first, at most `displacement_multimesh_copies` (64). Each gets a dice job and a capture
   entry of its own: the capture draws the dice mesh as that one instance (indirect draw, first instance = the copy,
   so vertex() reads its transform and custom data), the BLAS is rebuilt in place every frame, and the TLAS takes it
   under the MultiMesh's transform with that copy's record as instance data. The merged capture of the whole
   MultiMesh collapses those copies to its dead point (a skip list in the capture parameters) and is taken again when
   the set changes. Lavapipe (docs/bench/dice, `--mm`): a field of 16 or 144 copies of 32 triangles traces the same
   relief as copies of 8192 (silhouette within 0.3%, mean difference 0.5 to 1.3 of 255 against 7.9 with dicing off).
   Copies are separate objects, so a diced copy next to an undiced one does not share its edge (fine for rocks, which
   don't touch as meshes; terrain is mesh instances).
   `DISPLACEMENT_SPACING` (read-only, vertex()) done 6 Dec: in the diced capture, the metres between generated points
   at the point's distance (the dice rate's footprint); 0 elsewhere (raster and plain captures sample at the mesh's
   own vertices, whose spacing the material knows). Materials filter their height to it (a band-limited height, LEADR
   style), so PT gets every detail the dice rate can hold and nothing finer to alias. Lavapipe: a 10 cm ripple gated
   on it appears in the diced trace.
4. Hit-shader mapping back to base triangles.
5. PC A/B: valley ground and cliff close-ups, raster vs PT at 100% crop, perf_gate.
6. Raster path. Done 6 Dec as compute dicing plus an indexed indirect draw (the GPU-tessellation-by-compute scheme of
   Khoury, Dupuy and Riccio, "Adaptive GPU Tessellation with Compute Shaders", GPU Zen 2, 2019; Nanite tessellation
   also dices in compute, then rasterises in its own compute rasteriser): the renderer owns the dicer
   (`RTDisplacementDicer`, render_raytracing_dice.h), dices the view's displacing mesh surfaces before the raster
   passes and every pass (depth, shadows, colour) draws the dice mesh with the index count the dicing wrote, so the
   material's vertex() displaces the same points the path tracer captures. Lavapipe (docs/bench/dice): the
   32-triangle plane rastered matches the 8192-triangle one to 52 pixels in 256,000 (6,060 with dicing off).
   MultiMesh copies in raster (6 Dec): the same selection as the path tracer; the diced copies draw from their dice
   meshes as their own instance (first instance = the copy), the rest as ranges of instances around them (one
   indexed indirect draw per range, per LOD level and shadow surface), so no copy is drawn twice. Lavapipe, 144
   copies: the coarse field matches the dense one to 251 pixels (mean 0.10 of 255; 0.38 with dicing off at this
   density). A mesh-shader path stays the later option if the indexed draw's vertex cost shows on the 4090.
