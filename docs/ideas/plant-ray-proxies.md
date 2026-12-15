# Plant stand-ins for secondary and shadow rays

Gap analysis lever 3 (7 Dec 2026): the path tracer's bounce and shadow rays see the same alpha-tested, wind-captured
plants as the camera. Shipped titles give those rays a cheaper copy: static, coarser, and opaque where it can be. The
estimate was 2 to 4 ms on the meadow at 0.333 scale (trace 15.7 ms, RT scene upkeep 3.5 ms). The plant side (this
note) supplies the stand-ins and the data that says where each one is invisible. The RT side, which picks a
stand-in per ray and builds its BLASes, belongs to Mega Geometry.

## What the fork already does

- Wind-captured plants past `vertex_capture_rest_distance` (10 m) and out of view trace their shared rest mesh
  (`rt_vertex_far_rest`, docs/ideas/animated-foliage-ray-tracing.md). Tetrahedral cages are built and off.
- Opacity micromaps on leaves are built and off (`opacity_micromaps`), waiting for their 4090 A/B
  (docs/ideas/opacity-micromaps.md).
- PlantGenerator leaves are cards (one island per leaf). Each card's vertices carry its pivot, length (mm) and a
  stable rank (`_card_lods()`), and its mesh LODs drop cards by rank.
- With `rendering/pathtracing/mesh_lod`, rays use the raster's mesh LOD for the camera's distance (off by default).
- PR 440 traces with a path footprint (RAY_PATH_FOOTPRINT): every hit knows the width of its ray cone.

## Research (newest first)

- van Antwerpen, Gautron, Biddulph, Kubisch, Schmid, Stich, "Real-time Path Tracing of Massive Dynamic Foliage", HPG
  2026 (doi 10.1145/3820021, best paper 3rd). This covers 60 M animated plants at 60 fps on a 4090 (1440p to 4K with
  DLSS, 1 spp, 2 bounces, one shadow ray per hit):
  - Near and mid range: simplified rigid meshes and clusters. OMM-covered oriented boxes (three perpendicular quads)
    stand in for twigs and leaf clusters.
  - Past an animation cutoff, plants are static rigid instances.
  - Small far plants are stamped into the terrain. Large far plants are baked into aggregate meshes, and the farthest
    collapse to three OMM planes.
  - Dithering makes micro-triangles fully opaque or transparent, and the denoiser hides the switches.
  - Not solved: translucent foliage and close hero trees, which stay skinned.
  - Read through the Jon Peddie Research summary; the ACM page refused automated reads.
- Gruen, Benthin, Kern, McAllister (AMD), "Ray Tracing Massive Amounts of Animated Geometry", HPG 2026:
  tetrahedral cages over shared rest BLASes. This is already built here, and off.
- Leblanc and Conte, "Ray Tracing the World of Assassin's Creed Shadows", SIGGRAPH 2025 Advances:
  - The BVH holds low LODs, culls small vegetation and has no vertex animation.
  - For alpha-tested foliage, the opaque approximation scales each triangle by its average opacity. It costs about 60%
    of the alpha test reference and looks close to it.
  - Capping any-hit calls at 2 or 4 cost 85% and 90%; dithering gave nothing.
- NVIDIA, "Path Tracing Optimizations in Indiana Jones" (May 2025): opacity micromaps on jungle vegetation halved
  the trace pass. Dynamic vegetation BLASes are compacted once, then only refitted.
- Unreal Engine 5.7 (Nov 2025): ray tracing sees Nanite Foliage's fallback mesh, not its assemblies. User reports say
  this gives polygonal ray-traced shadows; Epic has not answered. World position offset stops past a culling radius
  (120 m), and instanced foliage has no WPO in ray tracing by default.

There is no 2025 or 2026 source with a per-ray criterion. NVIDIA and Ubisoft switch by distance, and Unreal uses one
fallback for every ray. That leaves a gap for the "no visual loss" rule, which the next section fills from the
fork's own footprint.

## What the rays pay for here (checked in the code, 7 Dec)

The path tracer makes a surface any-hit when its shader can discard for any reason other than the camera cut-out
(scene_shader_raytracing.cpp, `uses_alpha_clip`). Plant by plant:
- PlantGenerator plants, bamboo included: leaves are real geometry, cut to the leaf's outline, with no discard.
  They are opaque, so the alpha-test half of the lever does not apply. What they cost is triangles, capture and refit.
- GrassField3D blades: their only discard is the camera cut-out, so they are opaque too.
- TreeGenerator leaves: their fire discards sit in `// fire{ ... // }fire` blocks, compiled out until
  `WorldContracts.publish_fire_shading()` runs (PhysXFireSpread3D calls it), so they are opaque outside fires; their
  alpha-cut leaves use OMM (trees thread, 43b7a102). Correction from the trees thread, 7 Dec: an earlier reading of
  the shader here missed the markers.
- PlantImpostor cards: alpha-tested by design, and OMM's main target.

So for our plants, lever 3 is about triangles, capture and refit, not about the alpha test: a coarser, static copy
for wide rays (the NVIDIA 2026 route).

## Design

### 1. Where a stand-in cannot be seen

A stand-in differs from the leaf it replaces by at most the leaf's own size: its outline and where its opacity
sits. The difference is hidden when what the ray resolves at that hit is wider than the leaf:

- Bounce rays: the path footprint at the hit (PR 440's cone width) is at least the card length.
- Shadow rays (sun and lights): the penumbra at the receiver, light angular size times the occluder-to-receiver
  distance, or the receiver's own footprint, whichever is wider, is at least the card length. The sun is 0.53
  degrees across, so a 10 cm bamboo leaf is already blurred away 11 m above its receiver.
- Primary rays: never. The camera keeps the exact plant.

The same rule covers motion: a static rest-pose stand-in is invisible where the plant's sway bound (PR 448's
`vertex_motion_bound`, which 4f928b1d sets from the wind) is under that width as well.

### 2. LOD data the rays can use (plant side, mostly there)

PlantGenerator meshes already carry what a footprint-driven choice needs:
- mesh LODs keyed by their error in mesh units: meshoptimizer for stems, card rank for leaves;
- per-card length and rank (CUSTOM0).

The RT side can pick, per instance and per ray class, the coarsest LOD whose error is under the footprint, as the
raster does per pixel. No new plant data is needed for opaque plants.

### 3. The stand-in PlantGenerator builds (built)

`PlantGenerator.ray_proxies` (on) builds one stand-in per generated mesh that has leaf cards:
- Leaf cards: the quarter ranked first (the plant shader's own card reduction keeps a quarter where a card spans a
  pixel), on their coarsest LOD that still holds all of them (the flattened four-triangle cards). Each survivor grows
  about its pivot so that together they cover exactly the area all the cards did. This is stochastic simplification of
  aggregate detail (Cook et al. 2007), normalised exactly because a plant with a few dozen cards of very different
  sizes drifts far from the expected 1/sqrt(1/4).
- Other surfaces: the coarsest LOD whose error is within the largest card and which keeps the surface's area to 5%.
  meshoptimizer collapses whole twigs narrower than its error, and a stand-in that loses them leaks light. In practice
  the stems stay at full detail.
- It is opaque like the plant, keeps the plant's materials and the rest pose, and clears the card ranks in CUSTOM0 so
  nothing shrinks them again.
- It is handed to the engine through Mega Geometry's `ArrayMesh.set_ray_proxy_mesh`, and `set_ray_proxy_size` with the
  largest card length (m). Both are called by name, so nothing happens until Mega's API lands.
- `BERLENGA_RAY_PROXY_STATS=1` prints triangles and area per surface (`RAY_PROXY`). Cloud, textures off:

| Preset | Leaf triangles | Leaf area m2 | Stem triangles | Largest card |
|---|---|---|---|---|
| Bamboo | 347,480 -> 43,432 | 15.885 -> 15.885 | 31,934 (kept) | 0.109 m |
| Cocksfoot | 728 -> 28 | 0.0425 -> 0.0425 | 600 -> 300 | 0.371 m |
| Bracken | 19,444 -> 812 | 0.953 -> 0.953 | 2,480 (kept) | 0.119 m |
| Bramble | 33,432 -> 924 | 1.374 -> 1.374 | 7,040 (kept) | 0.110 m |

Bamboo's stand-in has 20% of the plant's triangles; a grove's static BLAS is shared by every copy.

### 4. What the RT side would do (Mega Geometry; proposal)

- Each plant gets the exact BLAS (captured or rest) and the stand-in BLAS. They are two instance-mask bits in one TLAS,
  or one cluster template each.
- A ray chooses its mask from its footprint against the plant's largest card length, bucketed: primary takes exact;
  wide-footprint secondary and shadow rays take the stand-in.
- Where OMM is on, the stand-in mainly saves capture, refit and triangles. Where it is off (or on GPUs without OMM), it
  also removes any-hit entirely.

## Validation

- Plant side, cloud: per-card coverage against a brute-force raster count of the same texture, and stand-in area
  times opacity equal to the card's.
- RT side, PC: 16 spp PT stills, stand-ins on vs off, worst 256 px tile at least 45 dB on the bamboo, meadow and
  valley shots. Trace and upkeep timings go through tools/perf_gate.py.

## Status

- Plant side: 2 is already in the meshes; 3 is built (PR 441 branch).
- RT side: Mega Geometry's docs/ideas/plant-ray-proxies-rt.md (the API, a shared static BLAS, a bounce-only mask bit,
  the per-instance shadow band).

## Sources

- van Antwerpen et al., "Real-time Path Tracing of Massive Dynamic Foliage", HPG 2026, doi.org/10.1145/3820021;
  summary: jonpeddie.com/news/amd-nvidia-rework-foliage-rendering/
- Gruen, Benthin, Kern, McAllister, "Ray Tracing Massive Amounts of Animated Geometry", HPG 2026,
  gpuopen.com/learn/ray-tracing-massive-amounts-animated-geometry/
- Leblanc and Conte, "Ray Tracing the World of Assassin's Creed Shadows", SIGGRAPH 2025 Advances,
  advances.realtimerendering.com/s2025/
- NVIDIA, "Path Tracing Optimizations in Indiana Jones: Opacity Micromaps and Compaction of Dynamic BLASs", May 2025,
  developer.nvidia.com/blog/path-tracing-optimizations-in-indiana-jones-opacity-micromaps-and-compaction-of-dynamic-blass
- Epic Games forums, "Bad raytraced shadows with voxelised Nanite Foliage in 5.7",
  forums.unrealengine.com/t/bad-raytraced-shadows-with-voxelised-nanite-foliage-in-5-7/2696233
- Cook, Halstead, Planck, Ryu, "Stochastic Simplification of Aggregate Detail", SIGGRAPH 2007.

## Grass: a sward shell per blade tile (built 8 Dec, plant side)

GrassField3D blades are shaped in vertex(), so they never rest and each tile is its own capture. The Mega Geometry
thread's note (docs/ideas/grass-ray-standin.md on the cluster-LOD stack) and research: NVIDIA's HPG 2026 foliage paper
stamps small distant plants into the terrain, Unreal 5.7 stops WPO in rays past a radius and traces Nanite Foliage's
fallback, and nobody traces far blades one by one. The engine side is `RenderingServer.instance_set_ray_proxy_instance`
(Mega, stack 630dcb57): a proxy instance that is never rastered takes the target's diffuse bounces, and inside the
camera band it takes every ray while the target's blades leave the TLAS and the captures.

The plant side's shell is the raster far shell's sward (`_shell_mesh()`: voxel columns, as Unreal 5.7's Nanite
Foliage voxels and Loubet and Neyret 2017):
- **Near areas:** one shell per 16 m area, built with 1 m columns from every meadow layer: the tallest layer's column
  where several grow, the lower layers' where only they do. Mega asked for this union (8 Dec): nested shells per layer
  would be two or three overlapping BLASes, and a ray stops at the outer one anyway. Each layer's near tiles link to
  the area shell under their middle, through Mega's shared proxy (one proxy, many targets). The neighbouring areas'
  shells cover a tile's edges.
- **Far rings:** each ring tile (the widest field's only) gets a shell of its own, with 1.5 m columns and at most 42 a
  side.
- **Heights and colour:** heights come from the rules, the clumps and the season at the blades' mean height, as the
  far shell's do. The colour is the far ground's `grass_ground()`.
- **Faces:** static and opaque. Only the outer faces are front faces (`cull_back`), so a bounce ray leaving a blade
  inside the sward passes out through the top and is not shut in.
- **Lifetime:** an area shell lives under one of its linked tiles. It moves to another linked tile when that one
  goes, and is freed with the last. Ring shells are children of their tile.
- **Proxy size:** the sward's mean standing height (0.26 m on the grass bench), which is the shell's own shape
  error. The raster takes its far shell at about the same distance (a 0.27 m pixel at 250 m at 1080p).
- **Switch and debugging:** `GrassField3D.ray_shells` (on). It acts only with `rendering/pathtracing/ray_proxies`
  on. `BERLENGA_RAY_PROXY_STATS=1` prints `GRASS_RAY_SHELL` per shell. `BERLENGA_RAY_SHELL_SHOW=1` builds the shells
  without the link, so raster draws them and you can look at their shape.

Grass bench (cloud): 56 shells, 35,442 triangles in all (the first build had a shell per layer tile: 227 shells,
36,692 triangles), against about 9,000 blades per near tile. Raster frames are byte-identical with and without the
shells, because the link never draws them.

Path traced on lavapipe (stack build, 480x270, 2 spp, 12 frames, `--no-ray-shells` as the reference):
- **Diffuse lane:** with the shell on the proxy's diffuse lane everywhere (Mega's first rule), the near sward comes
  out 11 to 16% brighter (row means 22.9 vs 25.2 and 19.2 vs 22.3). A bounce ray leaving a blade hits the opaque
  shell top from inside the blades' volume and sees lit grass colour where the blades would have shadowed it.
- **Band-only rule:** outside the camera band the shell takes no rays and the target's exact blades keep the
  diffuse lane; inside the band the shell takes every ray. Near rows then match (38.8 dB). Mega was asked (8 Dec) to
  make this the rule for instance links; it is (stack a28c3b07bb, no flag). Rerun on that build: default band
  vs no shells 94.1 dB on the near third (rows identical), camera band 1 px matches the local test at 89.7 dB.
- **Band at 1 px with band-only:** far rows within about 3%, 8x8-smoothed 36.7 dB (2 spp noise bounds it; the 4090
  gate at 45 dB is the judge). Merged BLAS 1,396 -> 1,328 MB, measured 1,776 -> 1,682 MB, with captures 2,500 ->
  2,442 MB, pending surfaces 307 -> 0.

Open: the 4090 A/B (lines in next-batch-gpu-driven.md) on a build with this branch and stack >= a28c3b07bb. Mega's
camera-band size rule decides where the blades leave.
