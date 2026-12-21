# Forest follow-ups: DX12 sample, HPG 2026 paper, AMD RT-MLAS

Research only (21 Dec 2026). This note weighs three sources against the fork as it stands after the forest demo
port (PR 586, steps 1-5; see [mega-geometry-forest.md](mega-geometry-forest.md)), then ranks what is still
worth taking. Nothing here is ported yet.

## Sources

- nvpro-samples/dx12_forest_ray_tracing, commit 86e32b7b (30 Nov 2026): README, docs/IMPLEMENTATION_NOTES.md,
  docs/DX12_PORTING_GUIDE.md.
- "Real-time Path Tracing of Massive Dynamic Foliage", HPG 2026, DOI 10.1145/3820021. The ACM full text cannot
  be fetched here. Details come from the authors' summary on the NVIDIA blog (NVIDIA-RTX/Whitepapers
  blogs_demos/forest_blog) and the JPR summary of the talk. Where a detail is only in the paper, it is marked
  "paper, unverified".
- AMD RT-MLAS: the Khronos extension VK_AMDX_multi_level_acceleration_structure (Vulkan 1.4.369 registry,
  proposal document), GPUOpen AccelerationStructurePlayground README, GPC 2026 talk numbers as reported by
  wccftech and TechPowerUp.
- AMD "Ray Tracing Massive Amounts of Animated Geometry" (HPG 2026, tetrahedral cages), talk summary.

## What the DX12 sample adds over the Vulkan sample

The porting guide (section 13) says the host architecture is the same and only the API layer differs. There is
no new rendering technique. Three things the Vulkan sample did not show:

1. **SER hints.** `MaybeReorderThread` with 3 coherence bits. Primary hit hint is 0 (or the checkerboard
   environment tile), bounce hint is a depth bucket. The fork already reorders with a 2-3 bit hint
   (scene_raytracing_raygen.glsl `reorderThreadEXT(hitObject, ser_hint, end_hint ? 3u : 2u)`), keyed on the
   material and end-of-path state. Material keying is the better key for our long material shaders
   (NVIDIA SER whitepaper: key on what diverges in the hit shader). Nothing to take, except an A/B line.
2. **Shadow rays through HitObject.** On the DX12 preview runtime a RayQuery does not see OMM leaves, so the
   sample traces shadow rays with `HitObject::TraceRay`. Vulkan ray queries honour OMMs
   (VK_EXT_opacity_micromap), so this is a DX12 runtime limit only. Not relevant.
3. **Load-time GPU OMM bake in two passes.** Opacity first, then front and back sparse shading records per
   micro-triangle (UV, normal, AO, material). The fork bakes OMMs at runtime with the opacity pass only, and
   bakes plane and card colour into an atlas instead. See proposal 3.

The plant LOD layout also confirms what the fork does: the LOD-1 per-bone CLAS is shared by the intermediate
levels, each level only adds its own cluster BLAS; LOD 0 and the final 3-triangle OMM proxy are ordinary BLASes.

## What the HPG paper has that the port does not

| Paper item | Fork today | Gap |
|---|---|---|
| Feature-preserving edge contraction: first pass measures feature scale, second reapplies only contractions safely below the scale at which a feature vanishes. Keeps needles and isolated leaves. 1 px transition. | meshoptimizer simplify (clusterlod.h) with error bound, plus thinning bands for parts. | Yes: conifer needles and isolated leaves can vanish at a level that passes the error bound. |
| OMM proxy taken only when cheaper in memory than the triangles it replaces. | Cards always replace a whole level once the error allows. | Small: a sparse shoot can cost more as cards than as triangles. |
| Offline LOD-set pick that minimises memory (70 s for 230 models). | Fixed ladder per species (TREE_LODS). | Medium: memory, not frame time. |
| Skeleton merge bounded by worst-case wind deviation, merged bones tuned to the original's mean sway, motion crossfaded between levels. | Step 4 posed bone parts split by dominant bone, half-pixel joint rule; no bone merge, hard switch. | Yes: hard switch between posed parts and rest can pop under wind. |
| Dithered 2-state OMM with per-micro-triangle normal, UV, material, front and back, plus grazing-angle normal correction. | 2-state OMM, planes and cards shade from a 1024 atlas (texel cap 19 cm), no grazing correction. | Yes at grazing angles; see proposal 3. |
| Animation cutoff, stamps for small plants, per-group aggregation, quadtree partitions of 1024 rebuilt every frame. | Steps 1-3 of the port. | None. |

The paper's own limits: rigid animation only, translucency left as future work. The fork already traces leaf
transmission, so we are past the paper there.

## AMD RT-MLAS and tet cages

- **RT-MLAS** adds up to two extra instance levels (TLAS -> MDLAS -> MDLAS -> BLAS). Only the final instance's
  mask, flags and SBT offset count. RDNA4 only, experimental, needs a pipeline flag and new SPIR-V queries, no
  serialization. Cradle demo on an RX 9070, 10k cradles: 47.2 MiB / 0.97 ms with a BLAS per component, 11.6 MiB /
  1.60 ms with one BLAS per cradle, 3.6 MiB / 0.43 ms with MLAS. AMD's forest demo (40k+ animated plants, 60 fps
  1080p on a 9070 XT) moved from build-limited to traversal-limited with it.
- No NVIDIA driver exposes it, so it does nothing for the 4090 target. The fork's assemblies (parts under
  records, PR 537 onward) are a software two-level scheme on top of a flat TLAS, and PTLAS zones (PR 586) cover
  the rebuild cost that MLAS attacks. Worth keeping in mind as an RD seam: if MLAS or a cross-vendor equivalent
  ships, `RenderingDevice` could expose "instance of instances" and the assembly path would map onto it.
- **Tet cages (HPG 2026, 3rd best paper):** 25k plants, 2.8 B triangles at full LOD, 500 M traced, over 60 fps
  1080p; BVH memory 80 GB -> 1.7 GB (47x), update 300 ms -> 3.3 ms (about 90x). The fork has tet cages
  ([tetrahedral-cages.md](tetrahedral-cages.md), [cage-lod.md](cage-lod.md)), off by default and CPU-bound in
  cage building. AMD's numbers say the GPU path is the win; ours was never measured with GPU cage builds.

## Ranked proposals

1. **Feature-preserving simplifier for plant LODs (paper).** Two-pass edge contraction: measure each feature's
   vanish scale, then allow only contractions below it, at the 1 px transition. Applies to mesh LODs of every
   plant (raster and PT), biggest gain on conifers and sparse shrubs. Research then build; no new engine bits.
   Cost: offline bake time. Gate: per-species stills at the switch distance vs full mesh, 100% crops.
2. **Bone merge with crossfade for posed parts (paper).** Merge bones while worst-case wind deviation stays under
   the pixel bound, tune merged bones to the original's mean sway, crossfade motion across the switch. Cuts the
   number of posed part BLASes (step 4) and removes the hard switch. Needs the 4090 numbers for step 4 first to
   size the gain.
3. **Shading records instead of the card atlas (paper + DX12 bake).** Per-micro-triangle front/back UV, normal and
   material from the OMM bake, plus grazing-angle normal correction. Lifts the 19 cm texel cap on cards and
   planes without a 2048 atlas (64 MB per mesh). Costs a storage buffer per proxy and a hit-shader path.
4. **Cost-aware proxy pick and memory-optimal LOD set (paper).** Keep a leaf's triangles where cheaper than
   cards; choose the LOD set per species to minimise memory under the error rule. Memory lever, small code.
5. **GPU tet cage build A/B (AMD HPG).** Measure the fork's cages with the build on the GPU against posed bone
   parts on the 4090 stand bench. Only if step 4 numbers disappoint.
6. **SER hint A/B (DX12).** One 4090 line: material key (ours) vs depth bucket (demo). Expect ours to win.
7. **RT-MLAS: design note only.** No 4090 benefit. Revisit if a cross-vendor extension appears.

Recommended order: 1, then 3, then 2 after the step 4 numbers; 4 with 1; 5-7 as GPU lines only.

## As built: proposal 1, plant levels that keep their cover (21 Dec)

Paulo picked "All, in ranked order", then, after the measurement below, "Width-keeping stem levels".

**What the paper's simplifier is.** NVIDIA's code (`libs/ommlod/src/ommlod_simplifier.cpp` with a patched
meshoptimizer, `meshopt_simplifyWithRecord`) runs meshoptimizer once to its end and records every collapse. A first
walk of each triangle's collapse chain finds the error at which each connected piece vanishes; every collapse above
3% of that is undone. So a piece never loses more than detail far finer than itself.

**Where the fork lost cover.** Trees were already safe: wood is simplified piece by piece within half its radius,
and leaves are thinned with area kept (Cook et al. 2007). `PlantGenerator`'s herbs were not. Their non-leaf
surfaces (stems, flowers, heads) took `ImporterMesh::generate_lods`, meshoptimizer with pruning. Probe
`/tmp/flod` (cloud): each level is rasterised at its own switch distance (1 px = its error, 4x4 samples, three axes)
against the full mesh. Stem cover at the first and last levels:

| Species | Before, first level | Before, last level |
|---|---|---|
| horsetail | 74% | 0% |
| fern | 82% | 5% |
| bracken | 88% | 12% |
| yarrow | 88% | 12% |

**The paper's rule alone** keeps all of that cover, but it never simplifies a thin tube. On those ten species the
far stems and flowers carried 29,356 triangles against 3,061.

**As built** (`PlantGenerator::_feature_lods`):

- Stems, the tubes `_add_stem` and `_add_stem_along` build, get their own levels:
  - Rings are dropped where the centre line and radius stay within half the level's error (Douglas-Peucker).
  - Once the error reaches half the radius, five sides become three. This is TreeGenerator's rule for wood.
  - The three-sided stem is widened to the same mean width. For a convex section the mean width is its perimeter
    over pi (Cauchy's formula), so cover seen from around the stem is kept. Its vertices are appended to the
    surface and used only by those levels.
- Everything else takes the paper's contraction or the importer's own simplification (normals weighted, copies
  welded within 60 degrees, no pruning), whichever keeps the area with fewer triangles.
  - No level may keep under 95% of the area. The paper's contraction alone lost 22% of heather petals at 0.03 mm.
- `BERLENGA_PLANT_LODS=meshopt` restores the importer's chain for A/B.
- Stages are now `plant_sets_v17` and `plant_variants_v14`.

**Probe after:**
- Stem cover stays between 92% and 110% at every level, on every species.
- Petals and heads keep 98% to 100%.
- Horsetail stems go 9,110 -> 2,112 triangles, bracken 3,040 -> 510.

**Stills** (plants bench `--close=P --patch --far=25 --raster --taa`, lavapipe 1920x1080, against the same view with
`mesh_lod/lod_change/threshold_pixels=0`):

- Green cover matches full detail:
  - Timothy: 1,405 px against 1,402 (the old chain had 1,359).
  - Yarrow, without TAA: 8,302 against 8,369 (the old chain had 7,571, 9.5% short).
- PSNR on 4x-averaged frames:
  - Yarrow: 57.9 dB, against 58.8 for the old chain.
  - Timothy: 53.8 dB, against 60.4.
  - Timothy without shadows: 62.7 dB, against 67.0.
- At 100% the crops read the same.
- The lower PSNR comes from stems sitting up to the level's error off their full-detail line. The new levels spend
  Godot's 1 px budget where the old chain's measured errors left it unused. Switching levels in 4x and 8x later
  gave 64.9 and 65.6 dB (shadows off), at about the old chain's triangle total. So the levels follow the engine's
  1 px contract as they are.
- The path tracer traces LOD 0, so it does not change (`rendering/pathtracing/mesh_lod` off by default). Checked: yarrow patch at 25 m, 4 spp, new against old chain 107.8 dB.
