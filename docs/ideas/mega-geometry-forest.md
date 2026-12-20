# NVIDIA's path-traced forest demo against the fork (19 Dec 2026)

Paulo asked (19 Dec) for the whole demo to be analysed, terrain quality included, with findings before any port.
This note reads the demo's source and compares every technique with what the fork has on main, on open PRs and on
branches. Nothing here is ported yet.

## Sources (newest first)

- NVIDIA, "Into the Woods: Bringing Animated Forests to Real-Time Path Tracing", blog, 17 Dec 2026
  (github.com/NVIDIA-RTX/Whitepapers, blogs_demos/forest_blog), with its VRAM and frame pipeline figures.
- nvpro-samples/vk_forest_ray_tracing, Apache 2.0, read at 2c1831f8 (30 Nov 2026): IMPLEMENTATION_NOTES.md,
  docs/REFERENCE.md, libs/ommlod (IMPLEMENTATION_NOTES.md, INTEGRATION_NOTES.md) and the shaders named below.
  dx12_forest_ray_tracing is the same demo on the DXR preview.
- Schmid, Bickford, Gautron, Kubisch (NVIDIA), "Clustered Geometry and Partitioned TLAS Launch in DirectX 12",
  28 Oct 2026 (same Whitepapers repo): clusters, templates (636 tessellation patterns) and PTLAS are now cross-vendor
  in DXR (preview); Vulkan still has only the NV extensions.
- van Antwerpen, Gautron, Biddulph, Kubisch, Schmid, Stich, "Real-time Path Tracing of Massive Dynamic Foliage",
  HPG 2026, doi 10.1145/3820021. The ACM text still does not fetch from the cloud; the blog and the code are the
  primary sources here, and they match the summaries already in plant-assemblies.md step 7.
- nvpro-samples/vk_tessellated_clusters (the terrain tessellator's origin; its table is already vendored in the fork
  on the Mega branch as thirdparty/nv_tessellation_table).

## What the demo is

- 25 km2, 60 M independently wind-animated plants from 29 SpeedTree models, path traced at 2560x1440 with DLSS RR to
  3840x2160, over 60 fps on an RTX 4090 (i9-14900K), 1 spp, 2 bounces, NEE + MIS for sun and sky.
- 6.0 GB of scene and structure memory: material textures 1.39 GB, PTLAS and update scratch 1.01, plant instances
  (locations, states, index data) 0.83, terrain (maps, stamp baking, clusters) 0.79, LOD 0 geometry and BLASes 0.57,
  LOD 1+ geometry, CLASes and BLASes 0.44, instance management 0.43, render targets 0.20, wind 0.15, OMMs 0.12, other
  0.14. Full detail would be about 16 billion instances; geometry reuse plus OMMs cut LOD asset, instance and AS
  memory 8x. The fork's meadow content target is 4.1 GB process (vram-budget.md).
- PTLAS alone cuts total frame time 25% against a full TLAS rebuild each frame.
- Limits the authors list: no per-vertex skinning (close views), no streaming (the whole 25 km2 of maps and placements
  stays resident), grass blades are future work (ground cover is scattered tufts near the camera), only terrain and
  plants go through the scene management.

## Comparison, technique by technique

Verdicts: **have** (the fork does this or better), **branch** (built in the fork, not on main), **gap** (missing,
worth porting), **skip** (not worth it here, with the reason).

### Acceleration structures and instance management

1. **Partitioned TLAS, partitions from a quadtree of instance counts.** Plants sit in leaf zones of a 2D quadtree;
   counts are summed bottom-up each frame and a zone gets its own partition when its subtree fits 1,024 instances
   and its parent does not (lock-free hash from zone to partition index, overflow goes global). Only changed
   instances are written; partitions keep their index while their zone stays selected. Distant, small or off-camera
   plants stop animating, so their partitions stop rebuilding. The update path (`UPDATE_INSTANCE`) is compiled out;
   every change is a `WRITE_INSTANCE`.
   Fork: **branch**. PTLAS was built 6 Dec on claude/mega-geometry-restack-1796694053 (partitioned-tlas.md there):
   fixed 128 m cells, movers to the global partition after two consecutive writes, back after 60 quiet builds,
   BLAS swaps as `UPDATE_INSTANCE`. Never on main, never run on the 4090. Main builds every TLAS in full each frame;
   the 9 Dec judge put +6.1 ms outside the trace on the extra instances of merged tiles (vram-budget.md), and grass
   alone is about 1 M TLAS rows since PR 528/536. **Gap, the largest one**: port to main, with the demo's
   count-driven partitions (cells adapt to density; a meadow cell and a bare hill cell differ by 1000x) in place of
   fixed cells.
2. **GPU-driven instance writes and an indirect PTLAS build.** Compute passes pick LODs, allocate persistent
   instance indices from a ring free list (buckets by part count, garbage collection pass, no CPU read-back), write
   the records and the operation counts; the PTLAS build reads its counts from GPU memory. CPU work per frame is a
   fixed list of dispatches.
   Fork: **partial**. GPU-written TLAS records exist (RTXPT 1.9 port, `gpu_tlas_records`, default on since PR 528)
   and rest-variant grass writes its own rows (PR 536), but the instance list, slots and TLAS finalisation are CPU
   work (RT_TLAS_CPU finish/finalize 1.7 s over 60 frames on one 14 Dec valley line). Goes with item 1.
3. **Cluster acceleration structures shared across LODs.** LOD 1 builds one CLAS per bone (per rigid part); every
   intermediate LOD only builds a new cluster BLAS over the same CLASes, so animation simplifies (fewer moving
   groups) without another copy of the geometry. LOD 0 and the last LOD keep plain BLASes.
   Fork: **branch / open PR**. PR 544 (cluster BLASes and the cluster LOD cut on main) and the paged leaves branch,
   held for the 4090 A/B. The demo's use differs: clusters there are a rest-pose library recombined per motion group,
   not a per-frame rebuild of animated surfaces. That use only pays once trees animate as rigid parts (item 5).
4. **Opacity micromaps.** Two-state, baked once at load on the GPU (cached on disk), shared within a tree, across its
   LODs and across models of a species.
   Fork: **have, off**. Micromaps on foliage and merged MultiMeshes (PR 562), on main, default off until the 4090
   A/B. Sharing across models of a species is not done (a micromap per surface and LOD).

### Plant level of detail

5. **Rigid-part animation with a motion-aware bone merge schedule.** No skinning anywhere: each bone's part is a
   rigid instance whose transform is computed statelessly from the wind field, time, the skeleton and per-bone
   rigidity (no per-branch simulation state). With distance, bones whose motion arc (corner distance x maximum sway
   angle) is smallest merge into their parent; the reduced skeleton is refitted so every LOD follows the same wind.
   Past the animation cutoff a plant is one rigid instance.
   Fork: **gap**. Rigged trees (TreeWind3D, 47-48 bones) are captured whole per tree within the wind range, about
   0.8 GB of capture per deer-wood beech (far-trees-pt memory, PR 579), and rest in their bind pose past the
   screen-size rule. The demo's model would trace a near tree as its bone parts over shared rest geometry: no
   capture, no per-frame BLAS build, motion error bounded on screen. Needs item 1 first (instance counts).
6. **Screen-error LOD with OMM proxies at the intermediate levels.** meshoptimizer collapse history kept per mesh so
   any error level re-extracts on demand; an OBB tree over the leaves (SAH split on the principal axis) decides per
   node whether three OMM cards cost fewer bytes than the source triangles (bake) or not (flatten). 1 px for edge
   collapse, 4 px for OMMs and instance merging (paper).
   Fork: **partial**. Thinning bands by record (step 6), per-record levels (7a), three planes per plant at the last
   level (7d). No OMM cards between the thinned shoots and the planes.
7. **Per-fragment shading records on OMM cards.** The bake traces the source leaves and stores, per micro-triangle
   fragment and side, the leaf's UV, normal, AO and material; the hit shades the real leaf texture through that
   record, and the DLSS guides describe the leaf, not the card.
   Fork: **partial**. The 7d planes bake albedo, back light and normal into an atlas per tree (nearest leaf per
   texel) and a crown visibility ratio. The demo's records keep leaf texture resolution at any plane size; worth
   comparing at 100% crop on the 4090 before deciding.
8. **Previous-frame pixel coverage demotes LOD.** Every single-instance plant counts the pixels its primary hits
   covered last frame; under a threshold it drops a LOD and stops animating (occluded or hidden plants). An adaptive
   budget pulls LOD distances in (to 0.5x) while the instance pool is over 97% full, back under 95%.
   Fork: **gap** for the coverage test (the fork's rules are distance, screen size, view and shadow reach); the
   capture budget with hysteresis covers the second.

### Far field

9. **Aggregation.** Plants are binned into groups (a 128 m cell x a size layer). Past the animation cutoff a group
   with medium or large plants switches to one BLAS that merges each plant's coarsest form (three OMM triangles from
   its box) and is traced as one instance. Group states change on the GPU per frame.
   Fork: **gap**. The 7d planes are one TLAS row per tree, and far grass copies one row each (PR 536). Aggregating
   the planes of a cell's rested trees costs three triangles a tree plus the shared micromaps and removes a row per
   tree. For grass the demo has no answer (blades are future work); the same group idea applied to rested
   rest-variant copies would copy blade geometry per cell, so it needs a measured cost first (item 10 may beat it).
10. **Stamping small plants into the terrain.** Past their distance, ground-cover and small-plant groups are not
    instanced at all: a bake traces each group top-down and stores its height and material as a delta map, XORed into
    the live stamp map when the group enters or leaves that state (XOR undoes itself, no bookkeeping). The terrain
    tessellator reads the stamp map, so the far canopy of herbs is relief and colour of the ground.
    Fork: **have** (re-checked 20 Dec, step 3). The demo stamps a small plant (type below medium) once its height is
    under 4 px at 1080p and 60 degrees (`terrainStampingDisplacementErrorInPixels`, plant_lod_bake.cpp; height x
    234), and not before the stamp map's texel is under 4 px (2.5 m texels at its 0.4 texel/m: past about 585 m).
    For a 0.4 m sward that is about 94 m. The fork's grass ends sooner (meadow radius 50 m, blades thinned per blade
    from 60% of it), and small plants stop at `detail_pixels` 3 px. Past them the fork already has the stamp's
    content: `far_shell` (GrassField3D and VegetationField3D, default on, to 500 m) drapes one surface over the
    ground at the cover's expected height in its far colour, from each cell's rules, so there is no per-plant
    instance left in the range where the demo stamps, and nothing to measure against an aggregate for grass. The
    XOR delta maps are the demo's bookkeeping for groups that switch state; the shell is rebuilt from rules
    instead. Not ported.

### Terrain geometry

11. **Adaptive per-frame tessellation into cluster templates.** No static terrain mesh: each frame compute passes
    tile the heightmap (coarse 8x8-cell tiles with quad templates where edge factors allow; fine cells otherwise;
    cells past 8 subdivisions split into triangles by a persistent kernel with a checkerboard diagonal hint so
    neighbours agree), write displaced positions (height + stamps + band-limited material displacement) and
    instantiate CLASes from prebuilt templates, then build terrain BLASes from CLAS lists (4x4 coarse tiles each).
    A rate controller reads last frame's vertex use and holds the rate while use is 60-90% of budget (1% steps,
    x1.3 on overflow), because every rate change re-tessellates the whole terrain and reads as crawling.
    Fork: **branch**. Landscape3D on main traces static chunk meshes, one BLAS per (chunk, level, edge mask), picked
    at 1 px by projected error, relief below the vertex spacing only as normals. The Mega branch built tessellated
    displacement on 6-7 Dec (tessellated-displacement.md there: `DISPLACEMENT` vertex output, compute dicing
    crack-free, cluster templates from NVIDIA's table, raster dicing too), not on main, its 4090 run left a hang at
    exit. **Gap**: this is the terrain quality lever. Real displaced relief near the camera (pebbles, terracette
    risers, rill banks, scanned heights) gives true silhouettes, shadows and occlusion in PT, which normal maps
    cannot, and it is what "path tracing must not remove detail" asks for on the ground.
12. **Displacement band-limited to the vertex spacing.** Each displacement octave reads the mip whose texel matches
    distance / rate, so a rate change resamples a smooth surface instead of making detail crawl; props are seated on
    the same band-limited surface and re-seated as it flattens with distance.
    Fork: **have** for shading (LEADR-filtered far relief, footprint fades). Needed again with item 11.

### Terrain shading

13. **Stochastic tiling.** Simplex-grid tiling with a random rotation and offset per vertex, normals counter-rotated.
    Fork: **have** (hex tiling, tm_hex, and stochastic texture filtering PR 490).
14. **Material boundaries.** The material id map is sampled with a fixed per-position jitter disk (seeded on x, y,
    z so cliffs break up vertically), so variant boundaries dither; strata are a second rock variant swapped before
    the material loads; break-up fields add world-space octaves, each faded by its wavelength against the pixel
    footprint. Fork: **have** (Mishkinis height blend, geology, varnish, aspect weathering, 9 m / 2.2 m tone,
    footprint fades); height blending is the better rule for boundaries.
15. **Props blend into the ground.** Scattered rocks and props fade toward the ground colour with distance, and
    inside a contact band (up to 12 cm, noisy edge) shift their mean colour to the ground's while keeping their own
    detail; the ground colour comes from the terrain type's material mixed with the aerial map.
    Fork: **gap, small**. Not found in the rocks or ground detail code; the fork's rocks carry silt and varnish but no
    contact band.
16. **Water.** Puddles and open water in the terrain hit shader with measured extinction, wind ripples and foam.
    Fork: **have** (Valence water, puddles, ocean), more complete.

### Path tracing and DLSS RR

17. **Albedo guide flattened for sub-pixel foliage.** Once a pixel covers more than a leaf (2 to 15 cm of world per
    pixel), the diffuse albedo guide fades toward grey: RR divides the beauty by that guide, and a guide that lands on
    a different leaf each frame makes RR blotch in shaded canopy. Costs some canopy micro-contrast, ramped so near
    foliage keeps the true guide.
    Fork: **ported (step 5a, off until the 4090 A/B)**. The demo applies it to every primary hit, not only foliage
    (raytrace_beauty_gi.rgen.glsl, `dlssGuideFlattenMax * smoothstep(0.02, 0.15, hitT * pixelAngle)`), on by
    default at 0.5 (`RendererSettings::kDlssGuideFlattenMax`; "the stability gain flattens out above ~0.75"). The
    fork runs it as a small compute pass after the trace and before RR (raytracing_rr_guide_flatten.glsl), so
    every path that writes the guide (hits, peels, mirror replacement, raster first hits) is covered by one rule;
    setting `rendering/pathtracing/rr_albedo_guide_flatten` (default 0 = true guide; the demo's value is 0.5). It
    trades far micro-contrast, so the no-visual-loss rule waits for the 4090 crops.
18. **Guide cleanup before RR.** Depth snapped to log-spaced levels (foliage fragments share a depth), 3x3 weighted
    normal median across depth edges only, roughness and specular albedo clamps, motion vectors dilated from the
    nearest fragment in 3x3 (thin geometry). Fork: **not ported**. The demo ships the pass switched off
    (`GuideCleanup::enabled{false}` in src/postprocess/guide_cleanup.hpp, an ImGui checkbox only; no scene config
    turns it on), with roughness and specular clamps off even when enabled. Its motion vector dilation duplicates
    what DLSS does itself when Streamline's `motionVectorsDilated` is false (the fork's setting, dlss.cpp), and the
    depth snap and normal median alter guides the fork's no-visual-loss rule protects. Revisit only if the 4090
    crops show RR history loss on needles that item 17 does not fix.
19. **Aerial perspective after RR.** The fog is marched after the surface trace at reduced resolution; its
    transmittance rides through DLSS in the colour alpha (alpha upscaling averages it), and the haze is composited
    after the resolve. Fork: to check against the fork's fog order under RR.
20. **Lighting.** 1 spp, 2 bounces, NEE + MIS, a 2D light grid for local lights, one shared shadow-ray budget,
    Hanika's terminator fix. Fork: **have** more (ReSTIR, light visibility memory, radiance caches, terminator).
21. **Wind.** A 2D GPU velocity solver (emitters, downwash, dust, water disturbance) drives plant deflection.
    Fork: **have** (WeatherMap3D wind, PhysX Flow).
22. **Run-time BC compression** of baked maps. Fork: **have** (BC7 scans PR 491, BC5 PR 573).

## What to port, in order

1. **Partitioned TLAS on main** with count-driven quadtree partitions and GPU-written writes (items 1-2). The
   measured -25%, and the base for 3, 4 and 5. Starts from the Mega branch code, re-cut on current main.
2. **Far aggregation** (item 9): rested trees' planes merged per cell; grass far field measured both ways
   (aggregate vs stamps) before choosing. Measured 20 Dec: no grass instances lie where the demo would stamp
   (item 10), the far shell already covers it.
3. **Terrain: adaptive tessellated displacement into cluster templates** for Landscape3D (items 11-12), from the
   Mega branch's dicing and templates, with the demo's coarse/fine/split tiling and rate controller; stamps
   (item 10) ride on it.
4. **Rigid-part tree animation with bone merging** (item 5), replacing whole-tree skinned captures.
5. **Small ones**: RR guide flattening and cleanup (17-18), coverage-feedback LOD demotion (8), intermediate OMM
   cards with per-fragment shading records (6-7), props' ground contact band (15).

Each perf lever stays off until its 4090 A/B; each lands with raster and PT 100% crops against the current look.
Licence: Apache 2.0 code may be adapted into MPL 2.0 fork files with its notice kept, and credited in the README
References.
