# Tree shadow levels

Shadow-only LOD levels for trees: the near sun cascades draw a tree's wood at their own texel's detail, from the
tree's own vertices, while the camera keeps its chain unchanged.

## Problem

- The sun's cascades take the coarser of the camera's LOD and the LOD whose error fits one texel (`shadow_texel_lod`).
- A tree's camera chain starts at 5 cm (`TREE_LODS`), but the near cascades' texels are 1.5 and 3 cm (meadow: cascade widths 31 and 60 m at 2048 texels). So every tree within the camera's LOD 0 range drew its full wood into cascades 0 and 1.
- Full wood includes the bark relief: a stand beech has 863 thousand bark triangles, against 22 thousand at 5 cm.
- Beech stand bench (`--stands --plot=0 --raster`, 1280x720): 137.6 M shadow triangles against 82.9 M on screen.
- A plain bias is not free. Taking 4x coarser shadow LODs cut the stand to 51.9 M, but lost detail against a 16384 px shadow map: 24.16 dB down to 23.26 dB, mean error 7.5 to 8.5/255. The 5 cm level halves the leaves.

## Sources

- Fortnite Chapter 4's virtual shadow maps (Epic tech blog, 2023):
  - Trees cast through hidden "shadow proxy" meshes of about 60 thousand triangles, against 300 thousand and more for the visible tree.
  - Epic later judged artist proxies unnecessary with a Nanite LOD clamp, except for trees near the camera.
- Indiana Jones and the Great Circle (REAC 2025): sun cascades without GPU triangle culling ended with "a lot of small triangles".
- Hand-made proxies are lossy: a card or a coarse hull changes the shadow's shape, for example the 2-triangle cards of WinterCrownWorks' ShadowProxyMesh (2026). The no-loss version keeps the tree's own geometry and drops only what a texel cannot hold. That is the same rule as the cascades' texel LOD and main's plant shadow levels (Cook et al. 2007 coverage).

## Design

- **Engine.** A negative key in `ArrayMesh.add_surface_from_arrays`' `lods` is a shadow-only level at its absolute error.
  - Shadow-only levels must be finer than every camera level, so they sort first.
  - `mesh_surface_get_lod(..., p_shadow)` skips them except in shadow passes.
  - They share the surface's vertex buffer: only an index buffer each. Main's plant shadow meshes, by contrast, are a second `ArrayMesh`.
  - Compatibility skips them.
  - Switch: `rendering/mesh_lod/lod_change/shadow_only_meshes`, as the plants' shadow meshes.
- **Trees.** `_bark_lods` adds two shadow levels before `TREE_LODS`, for trees only. Shrubs already start at 5.4 mm, and far meshes start at their first thinned level.
  - 1.2 cm: the bark relief left out; each piece of wood simplified within the error and half its radius (meshoptimizer, as the camera levels); no wood dropped.
  - 2.5 cm: the same, and twigs under 3 mm across left out (as the shrubs' first level).
  - A level less than a tenth smaller than the one before is not kept.
- **Leaves keep LOD 0 in shadow.** The tree ladder keeps every leaf below 5 cm (keep is about error^-0.95 from 0.5 at 5 cm), so a shadow leaf level would only swap lobed leaves for their twins.

## Proof

Beech stand, on vs off, both against a 16384 px 32-bit ground truth (ground truth drawn with the levels off).

## Results (lavapipe, 13 Dec)

Beech stand (`STAND_BEECH`), 1280x720 raster. The ground truth is a 16384 px 32-bit shadow map with the levels off.

| View | Shadow triangles off -> on | Off vs ground truth | On vs ground truth |
|---|---|---|---|
| Aerial (`--plot=0`), first cut | 131.9 M -> 127.9 M (-3%) | 24.163 dB | 24.155 dB |
| Inside (`--inside`), first cut | 204.7 M -> 180.1 M (-12%) | 25.610 dB | 25.574 dB |
| Inside, bark relief kept | 180.6 M | | 25.578 dB |
| Inside, quarter error (shipped) | 183.4 M (-10.4%) | | 25.609 dB |

- The first cut simplified the wood within the level's full error. The worst tiles were trunks shading themselves, because the shadow wood sat up to a texel off the drawn bark.
- Keeping the relief did not help. Simplifying within a quarter of the level's error did: it is as close to the ground truth as no levels. So the shadow levels simplify within a quarter of their error.
- A near stand beech's wood: 1.09 M triangles, against 0.73 M at the 1.2 cm shadow level and 22 thousand at the camera's 5 cm.
- Next lever (built 15 Dec, below): the thin twigs keep their full ring count in shadow. Each is a 3-sided tube already simplified along its axis to a quarter of its radius; at a near cascade's texel the axis could take the level's error.

## Follow-up (14 Dec): where the rest goes, and foliage levels tried

- Inside the stand, each surface was taken out in turn (index LODs kept). Foliage is 57% of the 183.4 M shadow
  triangles, wood 34%, and every other surface under 1%. That estimate of the twig lever was wrong for trees grown without instanced shoots (see 15 Dec).
- Foliage shadow-only levels: Cook et al. 2007 pruning, with survivors grown by 1/sqrt(keep) and the keep bounded by
  the level's error over the mean leaf length, as the camera levels do. At 1.2 cm, 183.4 M -> 167.7 M (-8.6%) and
  25.504 dB against the ground truth (no levels: 25.610; worst tile 20.207 vs 20.382). At 2.5 cm, 169.2 M and
  25.406 dB (worst tile 19.994). Rejected: removing whole leaves changes the dappled pattern by a leaf's size,
  which is more than a texel, so the shadow visibly differs. That matches the 4x LOD bias test.

## Twig axis at the level's error (15 Dec)

- Where the shadow wood goes on one open-grown beech without instanced shoots (`--test --presets=1`): the 1.2 cm
  shadow level holds 3.13 M of the wood's 4.27 M triangles, and parts under 1 cm of radius are 2.93 M of them, in
  239 thousand parts. Twigs are most of the shadow wood, not a few percent.
- Each is a plain `_tube()`: 3 sides, mostly 3 rings. meshoptimizer either keeps every ring (error under half the
  radius) or collapses the tube, so the twigs kept their rings. `_tube_axis_shadow_level()` simplifies the rings along
  the axis (Douglas and Peucker on the ring centres and radii) and joins the kept rings with the tube's own quads.
- Within a quarter of the level's error (the wood's rule) almost nothing goes (-2.4%): a twig bends more than 3 mm.
  Within the whole error, the shadow wood drops 36% on that beech (3.13 M -> 2.01 M) and 39% on the second preset.
  A twig is thinner than a near texel, so its shadow is a line that may move by the error; the quarter rule is for
  thick wood shading itself.
- Beech stand inside view, lavapipe, against the 16384 px ground truth (MultiMesh GPU culling off for the run, see
  below): 62.73 M -> 61.57 M shadow triangles (-1.8%), 25.617 -> 25.615 dB. The stand's trees now draw most twigs
  through instanced shoots (trees.md 9j), whose prototype twigs are not in the bark mesh, so the stand gains less.
- Same view with MultiMesh GPU culling on (the cull fix PR 554 merged in), ground truth also culled: 49.49 M -> 48.11 M
  shadow triangles (-2.8%), 25.577 -> 25.574 dB; base vs twigs 45.2 dB.
- Prototype twigs tried and dropped: a shadow-only two-ring level on the shoot prototypes' twig surface gave
  62.73 M -> 60.83 M (-3.0%) but 24.883 dB, and the camera's visible triangles moved too (36.76 M -> 36.48 M), so a
  negative key on a MultiMesh part's mesh changes more than its shadow. Not shipped; reported to the parts owner.

## Needle trees: side shoots left to their sprays (24 Dec)

- **Problem.** The camera's wood levels for near trees (5.4, 12 and 25 mm, far-plant-shadow-levels.md) hardly shrank a
  needle tree's wood: 91, 85 and 80% of a spruce's triangles stayed, 18 MB of indices a level. A lake shore with its open
  and stand-grown spruces, firs and pines held 180 MB more in level indices than without them.
- **Why.** A spruce has 200 thousand side shoots, tubes of six triangles 3 to 6 mm across: two thirds of its wood. A tube of
  six triangles cannot be simplified. Each sits on the axis of its own two crossed needle sprays, whose image already has
  the twig up its middle.
- **Sources.** Cook, Halstead, Planck and Ryu, "Stochastic Simplification of Aggregate Detail" (SIGGRAPH 2007), on
  leaving out pieces no larger than a pixel. Unreal 5.7's Nanite Foliage (2025) also stops drawing twigs and needles as separate
  triangles at a pixel, and draws a voxel of the whole there. Here the spray is that whole.
- **Design.** Such a shoot has a role of its own (`ROLE_SPRAYED`), given only where its sprays are really placed (not shed,
  not browsed). A level leaves it out where it is under half the level's error across: half a pixel, as the shrubs' twigs.
  A camera wood level is kept only if it leaves out a quarter or more of what is drawn without it. The path tracer draws the
  full wood, as before.

| Level data of one near tree, MB | Before | After | Wood kept, before (5.4, 12, 25 mm) | After |
|---|---|---|---|---|
| Norway spruce | 64.2 | 18.2 | 91, 85, 80% | none, 17, 12% |
| Silver fir | 54.2 | 12.9 | 83, 79, 77% | none, 11%, none |
| Scots pine | 22.0 | 7.2 | 85, 78, 73% | none, 20, 15% |

Beech, birch and sycamore maple are the same as before.

One tree against the same tree at full detail (lavapipe, 1280x720, 40 degree field, 8x MSAA, sun shadows):

| Distance | Spruce triangles, before and after (M) | Before, after (dB) | Fir triangles (M) | Before, after (dB) |
|---|---|---|---|---|
| 9 m | 2.77, 2.94 | 40.8, 41.0 | 2.22, 2.48 | 37.0, 39.1 |
| 14 m | 2.77, 2.94 | 39.7, 39.7 | 2.16, 1.09 | 34.8, 33.7 |
| 20 m | 2.66, 1.46 | 37.3, 35.5 | 2.16, 1.09 | 35.8, 34.8 |
| 30 m | 2.57, 1.37 | 35.1, 34.3 | 2.12, 1.09 | 34.5, 35.0 |
| 45 m | 2.57, 1.37 | 34.8, 34.3 | 2.12, 1.09 | 34.8, 35.0 |

Yew and larch, in the same scene: closer to full detail than before up to 9 m (yew 44.3 dB against 42.3, larch 40.7 against
38.1) and within 1.8 dB beyond, at 20 m with 1.69 M triangles instead of 3.11 M (yew) and 1.13 M instead of 2.02 M (larch).

The lake shore scene at the same frame, with the changes batched beside this one: 3.0 GB of video memory instead of 4.0.
A tree's detail levels are also held once in main memory until its clusters are built, so they shrink there as well.

Frame means move by at most 0.4 of 255. The first cut left the shoots out below a whole pixel: at 9 m dark twigs were
missed between the needles (35.5 dB against 40.8), so half a pixel stands.
