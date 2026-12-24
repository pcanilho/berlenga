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

- With `BERLENGA_VIS_STATS=1` the camera's prepass writes one more attachment (see "What the prepass costs"), `visibility_ids` (R32G32_UINT): x = 1 + instance data index with the MultiMesh record's low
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

## Phase 2 sizing and design (15 Dec 2026)

### What the numbers say

The 4090 run of 14 Dec (run 1, valley VA, unprofiled, rocks off, trees none, DLSS internal 853x480) printed
`lane_ratio=2.82` to `2.84`, past the 1.5 gate. To learn what a resolve could serve, the stats now also print
`VIS_CLASSES`: each class's share of the pixels and its own lane ratio. The classes are static (no discard, not moving),
discard (alpha clip or discard) and moving (the motion pass's test: moved, skinned, particles, MultiMesh with motion,
or a shader that writes motion vectors).

| Shot (cloud, lavapipe, 853x480) | Lane ratio | Static | Discard | Moving |
| --- | --- | --- | --- | --- |
| Valley S1 view, rocks off, trees none, plain ground layers | 2.49 | 99.9% (one Landscape3D) | 0.1% | 0% |
| Bamboo meadow (`--bamboo-shot --weather --wind=7,0`) | 2.5 | 2.2% | 0% | 97.8% |

- The valley's cost is one material: the terrain. A resolve for static opaque materials takes all of it.
- The meadow gets nothing: its pixels are wind-moved plants. A resolve would re-run the wind for three corners per
  pixel. Unreal 5.9's Nanite Foliage notes say the same, so plants stay in the forward pass.
- Why the terrain is this dense: Landscape3D picks its LOD against the output height (1440), not the render height
  (480 at DLSS 0.333). NVIDIA's DLSS guide asks for exactly this ("the ability to negatively bias the LOD for textures
  and geometry", DLSS Programming Guide 310.6, March 2026). So the triangles stay output-sized, and at the render
  resolution they are sub-pixel. That is the case a visibility resolve exists for.
- Seen on the way, for the terrain owner: in some frames the terrain counts as moved (`transform_status`). On those
  frames it leaves the opaque pass for the motion pass.

### Design

1. Prepass: the visibility IDs as in phase 1 (instance data index and `gl_PrimitiveID`), on whenever the resolve
   is on.
2. Which surfaces the resolve takes: static class only. Opaque, not moving, no MultiMesh culling record and no
   cluster draw (both lose the primitive ID), no screen or depth reads, single view, no MSAA. The colour pass
   skips them.
3. One draw per taken surface, over its projected screen rectangle, with a new shader version of the same material
   (`MODE_VISIBILITY_RESOLVE`). The fragment reads the pixel's ID, fetches the triangle's three indices and vertex
   attributes (storage views of the surface's buffers, decoded as the vertex input formats do), and runs the
   material's `vertex()` for each corner. The shader compiler emits the vertex code into the fragment stage too,
   with varyings as plain globals. The fragment then interpolates every varying with perspective-correct
   barycentrics (Burns and Hunt 2013) and runs the normal Forward+ fragment: lights, GI, shadows and fog.
4. Derivatives, exact where forward would differ. Custom shaders compute texture coordinates with arbitrary code, so
   analytic derivatives (Nanite, Wicked) would need automatic differentiation in the compiler. Instead the 2x2 quad
   decides:
   - If all four pixels hold triangles of the same surface and their planes meet within a depth tolerance (a
     continuous surface), each lane shades its own triangle once. The hardware derivatives are then finite
     differences of one continuous surface, close to what forward gets.
   - Otherwise (a silhouette, a seam or another surface), the quad loops over its distinct triangles. On each pass
     all four lanes evaluate that one triangle, extended past its edges exactly as forward's helper lanes do, and
     only the lanes that own it keep the result. These quads get forward's derivatives exactly.

   The lane saving comes from the continuous quads, which are most of a terrain.
5. A setting, `rendering/forward_clustered/visibility_resolve` (off), plus the same bench flags. Parity check: the
   resolve against forward, whole frame and worst tile, at 100% crop on the valley view. Then a 4090 line with the
   colour pass on/off in one launch.

Stages, each pushed and checked on lavapipe: (a) the shader compiler emits the vertex code and varyings for a fragment
resolve; (b) the resolve for a plain StandardMaterial3D mesh; (c) custom `vertex()` and CUSTOM attributes (the
terrain); (d) the colour-pass skip, the rectangles and the setting; (e) the valley parity and the 4090 line.

### As built (15 Dec 2026)

Branch `claude/visibility-buffer-resolve-1797303600`, on PR 441. Setting `rendering/forward_clustered/visibility_resolve`
(off). Differences from the plan above:

- One full-screen triangle per material batch (material set, shader and the element bits that pick a
  specialization), clipped by a scissor to the union of its elements' projected bounds on even pixels. Not one
  rectangle per surface: a terrain is one batch either way, and a batch keeps the material bound once.
- Derivatives: every quad loops over its distinct triangles of this material (all four lanes evaluate each), so
  results match forward at seams and inside surfaces alike. The continuous-quad shortcut (each lane its own triangle)
  is not built: it would trade exactness for lanes, and the 4090 line decides whether it is needed.
- Lanes from other materials or the background discard at the end (Godot does not enable demote to helper).
- Vertex fetch by buffer device address from a per-element table (set 1 binding 55, 192 bytes: index format and
  address, ten attribute streams with offset, stride and format). Formats decoded as the vertex input does; a missing
  stream reads the raster defaults. IDs at set 1 binding 54.
- The material compiles a second time with `suppress_varying_io` and `emit_varying_resolve_macros`: vertex()
  varyings become globals, each corner's copy is kept, then interpolated with the perspective barycentrics (flat and
  integer ones take the first corner, as the provoking vertex). Set 3 is created again against that version because
  its stage visibility differs.
- Front facing from the sign of the triangle's framebuffer area: resolved surfaces are never mirrored, so their
  pipelines are clockwise.
- Colour passes with motion vectors resolve too (variants in shader group 1, enabled on first use): the previous
  vertex is the same fetch, screen positions interpolate like the other varyings.
- Taken: static, non-MultiMesh, unskinned, opaque surfaces without discard, lightmap, vertex lighting, point size,
  stencil or DEPTH writes, single view, no MSAA. Everything else draws forward as before.
- Debug: `BERLENGA_VIS_STATS=1` prints `VIS_RESOLVE elements=N/M batches=B`; `BERLENGA_VIS_RESOLVE_SKIP=1` leaves
  the resolved pixels unshaded (coverage check).

Lavapipe parity: grass bench 17 px off by 1/255 (terrain and water resolved); a test scene with custom varyings,
FRONT_FACING, TAA, a moving camera and a spinning sphere, 94 px off by at most 2/255.

## Decision research (8 Dec, newest first)

What shipped work in 2025-2026 says about the phase 2 call:

| Source | What it did | What it means here |
| --- | --- | --- |
| Microsoft GDK, "Variable Rate Compute Shaders in DOOM: The Dark Ages" (Apr 2026) | id Tech 8 swapped Doom Eternal's forward opaque pass for "a compute-heavy deferred pipeline (visibility buffer + deferred texturing + deferred lighting)". Hardware VRS stopped paying in it, so id built VRS for compute: 1 to 2 ms at 60 Hz, about 30% off the heaviest deferred passes | The newest AAA move is towards the visibility buffer, on dense static worlds. Moving to compute shading loses hardware VRS, so any resolve we build in compute needs its own rate control to keep that gain |
| Sousa, SIGGRAPH 2025 Advances (id) | Opaque lights tile-binned, transparents clustered, a world-space light grid for rays | Lighting binning is independent of the geometry path; nothing to port |
| Unreal 5.9 docs, Nanite Foliage (experimental) | Each World Position Offset material is its own raster bin and dispatch, with worst-case bounds and extra overdraw; Epic moves foliage to GPU-skinned bones (about 0.1 ms per 100k bones) and to voxels at a distance; alpha masking "works poorly" | Plants whose vertex() moves the geometry are the visibility buffer's worst case (each pixel would re-run the wind for three corners). Our plants and grass stay in the forward pass, as phase 2 already planned |
| Epic knowledge base, "Nanite Compute Material Optimizations" (Jul 2025) | Compute materials (since 5.4), 1x1 shade binning against 2x2 quads | Compute shading bins are Epic's current form, not the full-screen raster per material; our "later" step |
| Assassin's Creed Shadows (Lopez, GDC 2025; Ubisoft, Apr 2026) | GPU-driven micropolygon geometry with ray traced GI | No published detail on its opaque shading path (the talk is video only); nothing to lean on either way |

Decision as it stands: the bamboo meadow measured 1.22 to 1.33 on the cloud. The ratio depends only on coverage, so
the 4090 gives the same and the bamboo shot cannot open phase 2. Its colour cost is plants and grass, which the
visibility buffer would not serve anyway (Epic's WPO finding above). Only the valley (scanned rock, cliffs, terrain
under cluster LOD) can still reach 1.5, and only its PC VIS_STATS lines decide. If it does, phase 2 is built for
rock, cliff and terrain materials only, with compute shading bins and a rate control in the Doom: The Dark Ages
manner. If it does not, phase 2 is dropped and the note says so.

## Sources

- NVIDIA, DLSS Super Resolution Programming Guide 310.6, March 2026 (geometry and texture LOD bias under
  upscaling), github.com/NVIDIA/DLSS/blob/main/doc/DLSS_Programming_Guide_Release.pdf
- Wicked Engine, "Wicked Engine's graphics in 2024" (visibility buffer, surface and lighting resolves), wickedengine.net.

- Burns and Hunt, "The Visibility Buffer: A Cache-Friendly Approach to Deferred Shading", JCGT 2(2), 2013.
- Schied and Dachsbacher, "Deferred Attribute Interpolation for Memory-Efficient Deferred Shading", HPG 2015.
- Epic Games, "Nanite GPU Driven Materials", GDC 2024,
  media.gdcvault.com/gdc2024/Slides/GDC+slide+presentations/Nanite+GPU+Driven+Materials.pdf
- Karis, Stubbe, Wihlidal, "A Deep Dive into Nanite Virtualized Geometry", SIGGRAPH 2021 Advances.
- cinevva, "Building an open world in the browser, part 21", May 2026,
  app.cinevva.com/blog/2026-05-06-open-world-browser-part-21-visibility-buffer
- Microsoft Game Dev, "How Variable Rate Compute Shaders Improved GPU Performance in DOOM: The Dark Ages", Apr 2026,
  developer.microsoft.com/games/articles/2026/04/variable-rate-compute-shaders-doom-the-dark-ages/
- Sousa et al., id Software, SIGGRAPH 2025 Advances,
  advances.realtimerendering.com/s2025/content/SOUSA_SIGGRAPH_2025_Final.pdf
- Epic Games, Nanite Foliage (Unreal 5.9 docs), dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage
- Epic Games, "Nanite Compute Material Optimizations", knowledge base, Jul 2025.
- Lopez, "Rendering Assassin's Creed Shadows", GDC 2025; Ubisoft, "Inside Anvil", Apr 2026.
- praxis, "State of the art: visibility and the GPU-driven main pass", issue 45, 2026,
  github.com/gariasf/praxis/issues/45

## Materials that move vertices past the mesh's box (23 Dec 2026)

The resolve shades each material inside the screen rectangle of its surfaces' boxes. A material that moves vertices can
draw outside it, and those pixels kept no colour. Such a material (not `mesh_cull_safe`) now takes the whole screen. The
GPU culls also grow a box by what the node declares (`extra_cull_margin`, `custom_aabb`, `vertex_motion_bound`), as the
CPU cull does (`MeshStorage::instance_get_declared_reach()`). Test: `tools/raster_switches.py -- --cases` and `--lifted`.

## Phase 3: MultiMeshes and moving plants (24 Dec 2026)

`rendering/forward_clustered/visibility_resolve_multimesh`, off until the 4090 has timed it with the prepass below: with `prepass_compute_raster`, which needs it, it gains 2.2 ms a frame in the meadow, nothing by itself, and cost 48 ms on the valley's floor before that prepass (software-raster.md). It turns the "worst case" of the
decision above round. A plant's wind already runs for every vertex of every triangle the colour pass draws, and most of its
triangles show less than a pixel. In the meadow (1280x720) the colour pass draws 4.4 million triangles, about 7.7 million
`vertex()` runs, for 603,000 covered pixels, 90% of them moving plants. Three corners for each triangle a pixel block
shows come to 3.5 million runs, and to about 1.2 million with the corners shared over the block (below).

- **What a pixel names.** The IDs stay 64 bits. The first word is as in phase 1: the element, and the triangle's low byte.
  In the second, bits 31-30 = `11` say a MultiMesh's record, and the other 30 bits hold the record (with its mesh part, or its
  cluster), the LOD band and the rest of the triangle. It names the record and not its place in the cull's list, because the
  second phase of the occlusion test writes the lists again. `10` is a record drawn forward: its key marks it as seen.
  A MultiMesh with too many records and triangles for 30 bits is drawn forward.
- **What its draw had bound.** Transforms, instance state, parts and index buffers are read by address, from a block per
  MultiMesh. So one draw shades every MultiMesh of a material (Wihlidal, "Nanite GPU Driven Materials", GDC 2024).
- **Where.** A compute pass lists the 8x8 tiles each material shows in. Each material is one indirect draw of square points,
  one per tile, so no pixel block is shaded twice along a diagonal (tiled deferred texturing for foliage: Guerrilla,
  "Adventures with Deferred Texturing in Horizon Forbidden West", GDC 2022).
- **Shared corners.** Each pixel of a 2x2 block runs `vertex()` for one corner of its triangle and reads the other two from
  its neighbours (subgroup quad broadcast): one run a pixel in place of three. A block that shows several triangles takes
  them in turn. The best a block could do is three runs for each triangle, 0.9 million; the fourth pixel's run is idle. The
  terrain and plain meshes (phase 2) gain by it too.
- **Culls.** Draws the resolve takes are left out of the colour pass's second cull.
- **Compiles.** The material's shader and pipeline are made on worker threads. Until then its surfaces are drawn forward.
  The pipeline also follows the colour pass (targets, separate specular, fog, area lights), so an element is ready for the
  view's last colour pass; a frame whose pass turns out another draws its MultiMeshes forward and asks again.
- **One pose in two shaders.** The flutter's phases came from `fract(sin(dot(position)) * 43758)`. One rounded bit in the
  position is another phase there, and the fragment stage rounds differently from the vertex stage, so some leaves stood in
  another pose than the one the prepass drew. The phases now come from an integer hash (PCG, Jarzynski and Olano 2020) of
  the bits the plant and its mesh store. Any second shader that poses plants, a compute rasterizer too, needs this.

Counted in the cloud, no GPU time yet. Meadow: 1,849 of 2,000 opaque elements resolve, in 215 draws. Three stills at
1280x720 against the setting off: 21, 191 and 277 pixels of 921,600 differ by more than 4 levels of 255. Filling the table takes
about 2 ms of processor time a frame on the cloud machine, whose cores all draw meanwhile; some 1,800 draws are no longer
recorded for it. Looking each mesh up once a frame instead of once per MultiMesh changed nothing. `BERLENGA_VIS_STATS=1` prints a
`VIS_RESOLVE` line; the performance counters are `resolved_multimeshes` of `resolve_offered`, and `resolve_left_*` by reason. The ceiling is the opaque pass, 2.9 ms on the 4090 (1920x1080).
Counted again on batch 6 with those counters (640x360): 1,947 of 1,956 MultiMesh surfaces. While the meadow still fills in,
138 more were left out because they fade in (`dither_fade`).

### What the prepass costs (24 Dec 2026)

First 4090 times (batch 6, 1920x1080): with `prepass_compute_raster` the meadow gains 2.2 ms. The valley floor lost 48 ms a
frame, all of it in the depth prepass: 52.6 ms against 4.8. The resolve pass itself, 24.3 ms, cost what the opaque pass did.

- **Cause.** The valley ran without ambient occlusion, reflections or GI, so nothing read normals and its prepass wrote depth
  alone. The IDs had only one form of the prepass, the one that writes normals. Turning the resolve on made every surface run its
  own whole `fragment()`, for every pixel it draws, those another surface then hides included. The meadow draws with ambient
  occlusion: its prepass wrote normals either way, so its times never showed this.
- **What others write there.** Depth and a name for the triangle, no material output: Nanite (depth, cluster and triangle in 64
  bits; of a material it runs what moves the vertex or cuts the pixel), Capcom's RE Engine (32 bits of depth, 25 of cluster, 7 of
  triangle: REAC 2025), Guerrilla's foliage in Horizon Forbidden West (GDC 2022).
- **Cure.** A form of the prepass with depth and IDs alone, taken by a view whose normals nothing reads. A material runs its
  discard and no more (`IN_DEPTH_ONLY_PASS` is true there), and one without a discard or a `vertex()` of its own is drawn with the
  shared shadow material. Surfaces the resolve shades keep their own index buffer, not the shadow mesh's, as the IDs name its
  triangles. The prepass that also writes motion vectors has the same form.
- **Counted** (lavapipe, `docs/bench/raster_switches --no-ao`, 640x360): the prepass draws as many triangles, vertices and pixels
  with the resolve on as off (409,463, 892,207 and 362,272), so it is what runs per pixel that differed, not what is drawn.
- **To tell which form ran:** the performance report's `prepass_writes`. 0: depth; 1: depth and IDs; 2: normals; 3: normals and
  IDs. Only 2 and 3 run whole materials.
- **Test:** `tools/raster_switches.py --only visibility_resolve_multimesh -- --no-ao`. The pictures match with it on and off, as they
  did with the fault: `--costly-ground` with `--most-depth-time 6` compares the pass's time instead, 13 times the plain one before.
