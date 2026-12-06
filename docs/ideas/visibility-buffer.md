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

### Phase 1: the visibility target and the measurement (building)

- The depth prepass writes, for surfaces that qualify, a 64-bit ID per pixel next to depth: the render element (draw)
  index and gl_PrimitiveID (cluster draws: the index range start gives the triangle; MultiMesh: the record from the
  instance index). One more prepass variant of the scene shader, one more attachment (R32G32_UINT).
- A compute pass over the target counts, per 2x2 quad, the distinct triangles in it: lanes the forward colour pass
  spends = 4 x triangles per quad, lanes a visibility resolve spends = covered pixels. Printed with
  BERLENGA_VIS_STATS=1, per material bin too, so the PC run gives quad efficiency on the bamboo and valley shots
  before any resolve exists.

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
