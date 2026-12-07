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
- TreeGenerator leaves: the fire discards (burnt-up foliage, needle cast and dropped dead leaves) make every tree
  leaf any-hit in every frame, burning or not. That is a cost with nothing to show for it outside a fire.
- PlantImpostor cards: alpha-tested by design, and OMM's main target.

So lever 3 splits in two:
- **Opaque where nothing is cut.** A tree only needs any-hit where `fire_state_at` is non-zero. Everywhere else its
  leaves can be traced opaque, which is exact. This belongs to the trees thread (shader) and Mega Geometry (a
  per-instance force-opaque flag from a CPU-side "may discard" bit, such as VegetationFire's burnt area).
- **Coarser and static for wide rays.** This is the NVIDIA 2026 route, and the rest of this note.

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

### 3. Opaque-scaled card stand-in (only for alpha-tested cards: impostors, OMM-less GPUs)

Ubisoft's opaque approximation, made exact in its mean:
- Each card becomes an opaque copy scaled about its alpha-weighted centroid by the square root of its coverage, so
  its area times opacity is unchanged.
- Its UVs shrink the same way toward the centroid, so a hit shades with leaf texels, not the transparent margin.
- It uses the rest pose, opaque and no alpha test, as a separate mesh made once per plant mesh and shared by every
  instance.
- Its LODs drop cards by the existing rank and grow the survivors by the square root of the kept share, so coverage
  holds. These are Cook et al. 2007's stochastic simplification, as the raster card LODs already do.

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

- Plant side: 2 is already in the meshes. 3 waits until the RT side wants it for impostors or for GPUs without OMM.
- RT side: proposal sent to Mega Geometry through the coordinator, 7 Dec.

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
