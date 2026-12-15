# Quantized positions in geometry pages (15 Dec 2026, research, not built)

Streaming pages (docs/ideas/geometry-streaming-pool.md) hold float32 positions, a byte copy of the mesh. Every
production cluster renderer stores fewer bits. This note sets the precision rule, the memory it saves and the worst
error it can show, so Paulo can decide before anything is built (no-visual-loss rule).

## What shipped engines and samples do

- **Unreal Nanite** (UE 5.x, `NaniteEncode.cpp`, as walked through in "Nanite, End to End", Tracey Yang, Jun 2026,
  and the Nanite technical details page): positions snap to one grid per mesh, step 2^-P cm, in object space. Each
  cluster stores its integer minimum corner and a bit width per axis (ceil log2 of its range); vertices store
  offsets. Auto P = 7 - round(mean log2 of leaf cluster box size in cm), floor P = 4 (step 1/16 cm), clamped to
  [-20, 43], lowered while any cluster needs more than 21 bits an axis. So a step is about 1/128 of a leaf cluster.
  Epic: "anything over 10 bits is a rare case" (forum, Mike Weiss). Disk pages are a further lossless bitstream
  (~50%), decoded on the GPU. Average 14.4 bytes per input triangle on disk.
- **nvpro vk_lod_clusters** (4 Dec 2026): disk groups drop 7 float mantissa bits by default
  (`compressedpositionbits`, `scene_quantization.hpp`, meshoptimizer's quantizeFloat) then bit-pack, decoded on the
  CPU. The GPU keeps float32. Separately, `claspositionbits` (default 0) truncates CLAS positions
  (`positionTruncateBitCount`, VK_NV_cluster_acceleration_structure) to shrink CLAS memory; the raster must then see
  the same truncated positions (`HYBRID_POSITION_TRUNCATE_BITS`), else raster and rays disagree.
- **Kuth et al., "Towards Practical Meshlet Compression"** (2024, arXiv 2404.06359): the same scheme for mesh
  shaders: one global quantization grid (so shared border vertices of neighbouring meshlets snap identically and no
  cracks open), per-meshlet offsets with their own bit widths, decoded in the mesh shader.
- Nothing newer turned up in a 2025-2026 search (talks, release notes) that changes the rule; the UE 5.6-5.9 notes
  touch Nanite foliage, tessellation and ray tracing, not position encoding. Two searches only, so treat this as
  "none found", not "none exists".

## Measured on our pages (lavapipe gate scene, 24 rocks, 3.5 M page vertices, 42k clusters)

Leaf clusters average 14.9 cm across, so Nanite's auto rule gives P = 4 (its floor): step 0.625 mm, error up to
0.31 mm. Per-cluster bit widths on the same grid:

| P | step | worst error | position bits a vertex | bytes saved a vertex |
|---|---|---|---|---|
| 4 (Nanite auto here) | 0.625 mm | 0.31 mm | 23.3 | 9.1 of 12 |
| 6 | 0.156 mm | 0.078 mm | 29.3 | 8.3 |
| 8 (proposed) | 0.039 mm | 0.020 mm | 35.3 | 7.6 |

These rocks carry 70-byte vertices (two float custom streams), so positions are 17% of a page and the saving is
11-13%. A plain mesh vertex (float3 position, packed normal and tangent, float2 UV: 28-32 bytes) saves 24-27% at
P = 8, so the pool holds about a third more geometry at the same size.

## Worst error in pixels

The error is at most half a step in world space, fixed per mesh, so it grows as the camera gets closer. At 1440p
with a 60-degree vertical field of view one pixel spans 0.73 mm at 1 m.

| rule | worst error | 1 px at | at 0.25 m | at 1 m | at 10 m |
|---|---|---|---|---|---|
| Nanite auto (P = 4 here) | 0.31 mm | 0.43 m | 1.7 px | 0.43 px | 0.04 px |
| P = 6 | 0.078 mm | 0.11 m | 0.43 px | 0.11 px | 0.01 px |
| **P = 8 (proposed)** | 0.020 mm | 0.03 m | 0.11 px | 0.03 px | 0.003 px |

Proposed rule: **P = max(Nanite's auto rule, 8)**, a step of at most 1/256 cm, with Nanite's downgrade when a
cluster would need more than 21 bits per axis (logged; it only happens for single meshes over ~80 m). That keeps
silhouettes within a tenth of a pixel down to a quarter of a metre from the camera at 1440p, below what TAA or DLSS
resolve. Nanite's own auto rule would save about 1.5 bytes more a vertex and shows up to 1.7 px at 0.25 m.

## What building it takes (only if Paulo says yes)

1. Page format 3: per cluster an int32 minimum corner and three bit widths; positions bit-packed after the streams.
   Builder quantizes once; the root pages, page files (already zstd) and the round-trip tests follow.
2. Every reader decodes the same way: the mesh stage (raster pages), the hit resolve (`rt_resolve_streamed`), and
   the CLAS builds, which need float3: decode a loaded group into a scratch buffer before its build (as
   vk_lod_clusters builds from a transient position buffer), in the step 5d record pass.
3. Raster, rays and the resident vertex path must agree: the hierarchy's own vertex buffer stays float32, so a
   surface's page draws and vertex-path draws can differ by up to the error above; the streaming gate becomes a
   PSNR gate for that pair (byte-identical stays the gate between pool sizes).
4. Setting off by default until the 4090 A/B: 100% crops of the closest rock at 0.25-1 m, page path vs vertex path.
