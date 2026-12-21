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
   Fork: **ported (step 5c)** for the coverage test (the fork's rules were distance, screen size, view and shadow
   reach); the capture budget with hysteresis covers the second. What the demo really does (forest_3_register_plants,
   forest_6_write_instances, raytrace_utils.h `updatePixelCounter`): the beauty raygen adds 4 to a 16-bit counter per
   TLAS instance at the primary hit (and the first bounce hit) on a 2x2 pixel grid; the counter ping-pongs each
   frame. Under `animMinimalScreenCoverage` (2 px) a plant keeps its last PTLAS entry (no animation write); under
   `minimalScreenCoverage` (2 px) a single-node plant drops one LOD and its animation fades out. Fork form: plants of a
   split owner (RecordSplit: plants under records, rigged plants) count per record into binding 62 (per geometry
   entry its first slot and copy divisor, so a capture of many plants resolves the hit's copy to its record), read
   back async; a plant **in the camera's frustum** under 2 px rests from its capture (rigid, as budget-rested plants)
   until it takes 4 px (hysteresis: a capture set change rebuilds the capture). Out of view the existing
   shadow-reach rule decides. Primary and first-bounce hits, as the demo. `rendering/pathtracing/coverage_rest` (default on, acts only under mesh_lod),
   A/B env `RT_COVERAGE_REST=0`, stats `BERLENGA_COVERAGE_STATS=N`.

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
    Fork: **have, richer** (rechecked in step 5e: the first read missed it). RockField3D.ground_blend (default on,
    ground_blend_height 0.45 m x the stone's own band scale, rock_generator.cpp): over the band the stone takes the
    ground layer's colour and roughness from the generator's geology, hollows first and proud parts last, with a
    thinning dust above, a damp darker foot, the band rising on the uphill side, normals turning toward the ground's,
    following the slope under the stone (custom data packs ground height and slope). The demo's band is 3 to 12 cm
    with a mean-colour shift that keeps the prop's detail; the fork's already keeps detail by blending per texel by
    cavity. Nothing to port. (The demo's other half, a fade to the ground's flat colour before a prop shrinks away at its
    cutoff, belongs to its shrink-out; the fork's stone cells end on a visibility-range fade instead. Whether far
    stones pop there is a separate look check, not part of this port.)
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

## Step 5d design: intermediate OMM cards (items 6-7)

Source: the demo's `libs/ommlod` (Apache 2.0, NVIDIA 2026; INTEGRATION_NOTES.md, IMPLEMENTATION_NOTES.md,
include/ommlod.h, src/ommlod_omm.cpp) and its caller src/forest/plant_lod/plant_lod_omm_proxy.cpp.

**What ommlod does.** `ommlod_createOmmProxies` splits a plant's leaf triangles into an OBB tree (PCA principal
axis, SAH split) until a node holds no more triangles than its cards would, or is under the target card size
(`targetError x targetOmmScale`, defaults 0.04 x 10). Per leaf node a byte-cost test (source triangles at 42 B
against 3 card triangles at 64 B plus their micromap and fragment records) either keeps ("flattens") the source
triangles or replaces them by three cards, one per OBB plane (or 3 quads with `ommlod_OmmFlagQuad`). A card is a
micromap target: the demo bakes, per micro-triangle, opacity by ray-marching the leaf group's source triangles
along the card normal inside [minDistance, maxDistance], and per fragment (4^S micro-triangles) a sparse record of
the leaf hit (UV, normal, AO, material) that the hit shader shades with the real leaf texture (item 7).

**Fork form.** The fork already has the last level (step 7d): three crossed planes per plant, baked on the CPU into
an albedo / back-light / normal / coverage atlas with crown occlusion (PlantGenerator.add_ray_planes,
plant_impostor.cpp), opacity from the coverage by the runtime OMM bake, swapped in by RS
`mesh_set_parts_ray_planes` at their error. Step 5d adds the level between the thinned shoots and those planes:
1. Vendor `ommlod_omm.cpp` + its headers as thirdparty/ommlod (proxy generation only: no simplifier, skeleton,
   GPU or CPU bake), with Eigen's 3x3 `SelfAdjointEigenSolver` replaced by Godot's `Basis::diagonalize()` (its
   only Eigen use). Credit line in README References and COPYRIGHT.txt.
2. `PlantGenerator.add_ray_cards(mesh, error)`: flattened parts -> `ommlod_createOmmProxies` with
   `ommlod_OmmFlagQuad` at the level's error; kept source triangles stay as they are (their own materials), each
   OBB leaf's 3 quads are baked with the step-7d plane baker generalised from the plant box to the leaf's oriented
   box and its own source triangles (`perSourceTriangleGroup`), into one atlas per plant, tile size from the
   card's fragment level. Same ray-plane material, so the runtime OMM bake and the crown shade carry over.
3. RS `mesh_set_parts_ray_cards(mesh, cards_mesh, error)`; `_push_part_levels` picks per record parts, cards or
   planes by error x scale against the pixel threshold, as it picks planes now.
4. Per-fragment shading records (item 7) stay out: the atlas keeps the nearest leaf's albedo, normal and back light
   per texel, at a texel size the card's fragment level sets, which is what a fragment record resolves to. The 4090
   crops of the 7d planes against the shoots (pc-jobs next-batch-far-trees-pt.md section 3) decide whether the
   real leaf texture through records is needed.
Gate: lavapipe stills of a stand at 60-150 m with cards against shoots (mean and 100% crops), traced triangle
counts, then a 4090 line.

**As built (20 Dec).**
- thirdparty/ommlod with two patches: Jacobi eigen solve instead of Eigen; no C++ exceptions (Godot builds without).
- `PlantGenerator.add_ray_cards(mesh, error, atlas_size = 1024)` in plant_impostor.cpp. The OBB tree is cut over
  the shoots, not every leaf triangle. Each shoot record stands in by 4 of its triangles and goes whole to the leaf
  most of them land in. On a beech's 7.0 M triangles ommlod took 17 s on one core; this way it takes 3.3 s.
- Every leaf is baked (ommlod_OmmFlagQuad without node flattening). Its axes come from ommlod's quads, and its box is
  refitted to its own shoots. Its 3 cards are rectangles through the box centre, not ommlod's enclosing squares: they
  are textured from an atlas, not micromap-indexed.
- The bake is add_ray_planes()'s, generalised. The shared parts moved into `CrownLight` (13 sky directions and the
  leaves' shadow maps) and `_ray_proxy_material()`; the planes' output is unchanged.
- The cards' own shade among themselves comes from the same 13 shadow maps, drawn from their two-state coverage. A
  texel's shade is the leaves' visibility over the cards' visibility, as for the planes.
- Atlas: tiles packed on shelves, each with a 2-texel gutter holding its edge colour and no coverage. The back faces
  sit in the lower half, as the plane shader reads them.
- Texel: a quarter of the target error (1 px when the level is taken at 4 px), coarsened until the atlas fits.
- Level error: the parts' area-weighted mean distance to their leaf's nearest card, or 4 texels if that is larger.
- Trees call it after add_ray_planes, with a quarter of the planes' error. Stages bumped: plant_sets_v16,
  plant_variants_v13.
- Beech (seed 7):

  | | before | after |
  |---|---|---|
  | Triangles | 7.0 M parts | 8,034 cards in 1,339 leaves |
  | Atlas | | 1024x976 |
  | Texel | | 19 cm (atlas-bound) |
  | Error | planes 1.55 m | cards 0.76 m |
  | Bake time | planes 5.4 s | cards 8.3 s |

- At atlas 1024 the cards take over at half the planes' distance. A 2048 atlas would take them over at a quarter,
  for 4x the texture memory (about 64 MB per tree mesh uncompressed): that is the 4090's call.
- Renderer: RS `mesh_set_parts_ray_cards` is one more ray-only part under records. `_push_part_levels` picks a band
  per record: planes if their test passes, else cards if theirs passes, else parts. Captured assemblies drop the
  cards as they drop the planes. Setting `rendering/pathtracing/mesh_lod_ray_cards` (default on, acts only with
  mesh_lod).

