# Visibility buffer for Forward+ (GPU-driven raster step 5d)

Paulo's pick (6 Dec): after colour-pass occlusion (5b) and cluster LOD (5c), a visibility buffer for the opaque
materials it can serve, kept only if the PC A/B of the colour pass shows the gain. Owner: GPU-driven plants thread.
Related: [gpu-driven-plants.md](gpu-driven-plants.md) (steps 1 to 5c), Mega Geometry's raster mesh-shader clusters
([raster-mesh-shader-clusters.md](raster-mesh-shader-clusters.md), on its branch).

## What it buys, and where

Forward+ already shades each pixel once behind the depth prepass (the colour pass tests depth equal). What a
visibility buffer removes on top of that:

- Quad overdraw. The GPU shades 2x2 quads; a triangle covering one pixel of a quad pays for four lanes, and a pixel
  on an edge between two triangles is shaded by both triangles' quads. With cluster LOD keeping triangles near the
  pixel size on rocks and cliffs, the forward colour pass can spend most of its lanes on helpers. Nanite measured
  helper lanes at 10 to 17% of lanes even after binning per 2x2 quad (GDC 2024); a forward pass on pixel-sized
  triangles runs far worse (each triangle pays a full quad: up to 4x).
- The second vertex pass. The colour pass runs vertex() again for everything the prepass drew (5b trims it to what
  is visible). A resolve reads three vertices per pixel instead, only where shading happens.
- Per-material draw cost: one shading dispatch per material instead of one draw per mesh and material.

What it does not buy: overdraw (the prepass already removes it), and nothing for custom shaders whose vertex()
outputs cannot be rebuilt per pixel cheaply.

Measurements that bound the gain (read 6 Dec):

| Source | Setup | Result |
| --- | --- | --- |
| Epic, "Nanite GPU Driven Materials" (GDC 2024) | Compute shading of the visibility buffer, Xbox Series X | Full-screen pixel shader per material 4.92 ms; compute 4.62; empty dispatches removed 3.93; with 2x2 software VRS 3.05 (-40%). 3,675 of 4,015 shading bins empty in City Sample. Analytic derivatives about 2% |
| cinevva, part 21 (May 2026) | WebGPU, Apple M-series, grass cards | Won 25% at 50k instances, lost 44% at 200k: random per-instance reads in the resolve (tile-based GPUs already hide overdraw) |
| praxis issue 45 (2026) | wgpu, M4 Pro, 2560x1440 | Visibility buffer and deferred within 16% of forward up to 4.6M triangles; deferred 33% faster at 27.4M |
| Burns and Hunt (JCGT 2013) | The original | Cache-friendly deferred shading: ID + depth, attributes fetched per pixel |

So: a win on discrete GPUs with small triangles and many materials, not a general one. The fork's scenes (scanned
rocks, cliffs, cluster LOD) are the small-triangle case. The first phase measures it before the resolve is built.

## Design

### Phase 1: the visibility target and the measurement (built)

- With `BERLENGA_VIS_STATS=1` the camera's prepass runs with normal-roughness (forced if nothing else needs it) and a
  second attachment, `visibility_ids` (R32G32_UINT): x = 1 + instance data index with the MultiMesh record's low
  byte on top, y = gl_PrimitiveID; 0 is background. Specialization bit `visibility_ids` (packed_1 bit 15) writes it;
  the record rides a flat varying at location 12 (vertex lighting's, never used in depth passes). The pipeline's
  blend state follows the framebuffer's colour attachment count (the ubershader key has no specialization; new RD
  call `framebuffer_format_get_color_attachment_count`). Single view, no MSAA, no VoxelGI.
- `visibility_stats.glsl` counts per 2x2 quad: covered pixels (resolve lanes), distinct triangles (forward lanes =
  4 x that), triangles covering one pixel of their quad, quads by distinct triangles. Printed at the next render:
  `VIS_STATS size= pixels= quads= tri_quads= single_px= quads_by_tris=1,2,3,4 forward_lanes= resolve_lanes=
  quad_efficiency= lane_ratio=`. A record or cluster-draw ID collision only merges two triangles inside one quad
  (undercounts forward lanes, so it errs against the visibility buffer).
- Frames with the stats on are bit-identical to off (lavapipe).
- Lavapipe, synthetic cluster scene (/tmp/clustertest, 960x540): lane ratio 1.30 with full-detail meshes, 1.23 with
  the cluster LOD hierarchy (5c), so the forward colour pass spends 23-30% more lanes than a resolve would there. The
  real number comes from the PC bamboo and valley shots.
- Lavapipe, real bamboo shot (docs/bench/grass --bamboo-shot --weather --wind=7,0 --day=200 --raster, 7 Dec 2026).
  The ratio depends only on coverage, so these hold on any GPU at the same size:
  1920x1080 lane ratio 1.22 (quad efficiency 0.82), 1280x720 1.28 (0.78), 960x540 1.33 (0.75). The ratio rises as
  the render shrinks, so upscaler input sizes are the worst case, and even 540p stays below the gate. The valley
  shot runs out of the cloud's memory at 1080p and at 720p; its lines stay in the PC batch.
- Gate for phase 2: build the resolve if the PC lane ratio on the valley or bamboo shot is at least 1.5 (Nanite's
  measured helper-lane share after binning is 10-17%, so a resolve has to save more than that plus its own
  attribute fetch, about 2% for analytic derivatives).

### Phase 2: the resolve (after the PC numbers)

- Materials that qualify: opaque, no custom vertex() outputs beyond the built-ins (StandardMaterial3D and the
  fork's terrain and rock materials, whose vertex() the shader compiler can run per corner), no discard after the
  prepass, no screen-reading.
- Per material, one shading pass over its pixels: a full-screen raster pass with depth test equal against a
  material-ID depth (Nanite's first scheme, which reuses the whole Forward+ fragment shader: clustered lights, GI,
  shadows), the fragment rebuilding its varyings from the three vertices (barycentrics and their screen derivatives
  analytically, Burns and Hunt; Schied and Dachsbacher 2015) instead of interpolators. Tiles with no pixel of the
  material are skipped by an indirect draw over classified 64x64 tiles (Nanite GDC 2024).
- The colour pass then draws only the materials that do not qualify.
- Later: compute shading bins per 2x2 quad (Nanite 2024) once the raster form shows the gain.

## Sources

- Burns and Hunt, "The Visibility Buffer: A Cache-Friendly Approach to Deferred Shading", JCGT 2(2), 2013.
- Schied and Dachsbacher, "Deferred Attribute Interpolation for Memory-Efficient Deferred Shading", HPG 2015.
- Epic Games, "Nanite GPU Driven Materials", GDC 2024,
  media.gdcvault.com/gdc2024/Slides/GDC+slide+presentations/Nanite+GPU+Driven+Materials.pdf
- Karis, Stubbe, Wihlidal, "A Deep Dive into Nanite Virtualized Geometry", SIGGRAPH 2021 Advances.
- cinevva, "Building an open world in the browser, part 21", May 2026,
  app.cinevva.com/blog/2026-05-06-open-world-browser-part-21-visibility-buffer
- praxis, "State of the art: visibility and the GPU-driven main pass", issue 45, 2026,
  github.com/gariasf/praxis/issues/45
