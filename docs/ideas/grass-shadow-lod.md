# Grass in the sun's shadow maps: coverage-preserving LOD per cascade

Status (13 Dec 2026): Paulo picked this (9 Dec). The coverage-preserving levels shipped on main from the Vegetation
side as shadow-only meshes (788a4620, `rendering/mesh_lod/lod_change/shadow_only_meshes`: herbs and grass blades kept
by a stable rank and widened 1/k, picked by each cascade's texel). This branch adds the other half, the screen-space
sun shadows (below).

## The cost

RTX 4090, meadow raster (8 Dec GPU trace, `meadow_raster`, cached cascades from PR 448 in the build):
shadow draws 9.1 ms a frame, cascade 0 3.3 ms, cascade 1 3.5 ms, cascade 2 1.9 ms, cascade 3 0.5 ms. The cached still
layer is copied in for 0.02 ms a cascade; what is left is what moves, and in the meadow that is the swaying grass and
plants, drawn whole in every cascade they reach. (The trace's 15 ms "Shadow Render (L3) (Copy)" event overlaps the
async sky levels: waiting, not shadow work.)

Caching cannot take the grass: its sway (0.3-0.8 m) is larger than a quarter texel in every cascade but the
kilometre-scale ones (`cached_motion_bound`, shadow-caching.md). Single-pass cascades (built, PC job shc5) cut draws
and passes, not blade triangles.

## What shipped engines do, newest first

- Unreal 5.7 Nanite Foliage (2025): VSM performance "requires you to disable animation in the distance"; far leaves
  become voxels. https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-foliage
- Fortnite Chapter 4 (Epic, 2023): grass not rendered into shadow maps at all, screen-space contact shadows only (the
  artists liked their softer intensity control); trees cast from hidden proxies (~60k vs 300k+ triangles); WPO in the
  shadow pass culled by distance from the camera; sun page caching abandoned (moving sun, animated trees).
  https://www.unrealengine.com/tech-blog/virtual-shadow-maps-in-fortnite-battle-royale-chapter-4
- Bend Studio screen-space shadows (Days Gone 2019, other Sony titles; SIGGRAPH 2023 talk, public sample code):
  per-pixel sun rays marched through the depth buffer for contact detail shadow maps miss.
  https://www.bendstudio.com/blog/inside-bend-screen-space-shadows/
- Background: stochastic simplification of aggregate detail (Cook, Halstead, Planck, Ryu, "Stochastic Simplification
  of Aggregate Detail", SIGGRAPH 2007): drop a fraction of many small elements and scale the rest so the total area
  (coverage) stays the same. No newer source does this for shadow maps specifically.

## Design (the recommended option)

1. Per cascade, a blade keeps full detail while it is wider than a shadow texel. Where a blade is thinner than a
   texel (its width / texel < 1), its shadow is only a contribution to the texel's average occlusion, so the cascade
   draws a fraction p of blades chosen by a stable per-blade hash (the same blades every frame, no shimmer), each
   widened by 1/p, so the covered area, and the filtered shadow, are unchanged in expectation (Cook et al. 2007).
2. The fraction and widening live in the grass cull job's shadow views (PR 441's JobView per view), so one job
   serves every cascade (multi-view jobs, single-pass branch).
3. Sway stays on: no frozen shadows.
4. Bend's screen-space shadows over the near field add the contact detail that coarser cascades lose (and that
   grass self-shadowing needs today too). Screen-space only, so nothing off-screen depends on them.
5. Switches: a setting per part, on by default after the PC gate; env overrides for the A/B.

## Proof

- Cloud: grass bench stills against a 16384 px shadow ground truth (`perf_gate --ref`, as for sub-texel grass in
  shadow-caching.md): LOD on must be no further from the reference than LOD off.
- PC: meadow raster, two interleaved launches each of off/on; shadow ms per cascade.
- Sizing line first: meadow raster with grass shadows off vs on (the share of 9.1 ms the grass is).

## Owners

Grass geometry and its cull job: the plants owner (PR 441). Cascades, the multi-view job and the screen-space pass:
the shadow caching thread.

## Built: screen-space sun shadows (9 Dec)

Paulo picked the grass shadow LOD (card, 9 Dec 13:34Z). Its first part, the screen-space shadows, is built:

- `servers/rendering/renderer_rd/effects/screen_space_shadows.{h,cpp}` and `shaders/effects/screen_space_shadows.glsl`,
  a GLSL port of Bend Studio's `bend_sss_gpu.h` with its `BuildDispatchList()` (thirdparty/bend_sss, Apache 2.0):
  60 samples a pixel, 4 hard samples, 8 fading ones, thickness 0.005 (one pixel since 24 Dec, below), contrast 4 (the original's starting values).
- Runs after the light buffers are written, before the opaque pass, from the depth pre-pass towards directional
  light 0 when it casts shadows; written to an R8 texture at the internal size. The scene shader multiplies it into
  light 0's shadow (set 1 binding 50; a 1x1 white texture when not made this frame). Not with MSAA or multiview.
- Settings `rendering/lights_and_shadows/directional_shadow/screen_space_shadows` (on) and `..._thickness` (0, one pixel; 0.005 before 24 Dec);
  env `BERLENGA_SCREEN_SPACE_SHADOWS=0/1`.
- Cloud check (shadow_cache bench, lavapipe, shot 120): against the same frame with a 16384 px 32-bit shadow map,
  the whole frame goes from 39.06 to 39.18 dB, and the 586 pixels it darkens are nearer the reference (mean error
  22.2 to 20.3). It only darkens; off is the frame without it.
- Edge pixels ignored (Bend's `IgnoreEdgePixels`, 22 Dec): with it off, far flat ground at a grazing view showed
  1 px dark lines along its depth bands (survey terrain bench `--lines`, plateau 35-66 m away; no shadow map setting
  changed them, `BERLENGA_SCREEN_SPACE_SHADOWS=0` removed them). With it on, the lines are gone, contact shadows at the
  foot of casters are unchanged, and the dotted dark rim on lit cylinder silhouettes goes too (whole frames differ by
  0.006-0.008 grey levels on average).
- Pitfalls: `texelFetch` on a texture needs `GL_EXT_samplerless_texture_functions`; reading the 1x1 stand-in at
  `gl_FragCoord` is out of bounds (0, black), so the fetch is clamped to its size.

## Meadow check against a ground truth (13 Dec): fails

Grass bench `--bamboo-shot --weather --wind=0,0 --day=200 --raster` at 1280x720 on lavapipe (sun low in front, backlit
foliage), main 7eff3197 + this branch. Ground truth: the same frame with a 16384 px 32-bit shadow map, screen-space
shadows off. PSNR of the whole frame against it:

| screen-space shadows | PSNR | pixels changed | their mean error off -> on |
|---|---|---|---|
| off | 35.77 dB | - | - |
| on, thickness 0.005 (default) | 28.72 dB | 70,797 | 7.21 -> 20.17 |
| on, thickness 0.001 | 28.72 dB | 105,749 | 4.81 -> 14.34 |
| on, thickness 0.0002 | 28.60 dB | 137,494 | 4.45 -> 12.53 |

The march darkens the backlit leaves and blades far past what a sharp shadow map shows: in a layered sward every ray
towards the sun crosses nearer blades in the depth buffer, and the thickness assumption makes each of them a slab. The
shadow_cache bench (solid casters, sun overhead) was the opposite case and improved (39.06 -> 39.18 dB). As built it is
a visual loss in vegetation, so it does not go on by default.

Paulo's pick (card, 13 Dec 21:12Z): ship it opt-in. `directional_shadow/screen_space_shadows` now defaults to off; a
scene of solid casters (stones, buildings) can turn it on, or `BERLENGA_SCREEN_SPACE_SHADOWS=1` for a test.

Default flipped on (Paulo's pick, card 16 Dec 09:20Z). Measured against the path tracer on the grass bench (16 Dec,
meadow bands, display space), the near sward was the larger error: raster near +39% brighter than PT with the sun in
front, +17% with screen-space shadows on (+26% -> +10% with the sun behind), far bands unchanged. With the near-grass
sky occlusion on main (b448f64573) the near band is +30% off and +7% on. The backlit-leaf darkening above remained the
known cost until 23 Dec (below). `BERLENGA_SCREEN_SPACE_SHADOWS=0` or the setting turns it off.

## Leaves lit from behind (23 Dec)

A leaf with the sun behind it shadowed itself: light through it leaves for the sun from its far side, but the march
starts at the near one, the only side the depth buffer has, and its first hit is the leaf. Every such leaf lost its
transmitted light, alone in the open too (raster_switches `--backlit`: 30.6 dB on against off). Unreal lowers contact
shadows on subsurface materials for the same reason (`DeferredLightingCommon.ush`, by the opacity over the hit distance).
Here a material with `BACKLIGHT` takes the contact shadow only where the light reaches the side in view: by the triangle's
own plane (plants bend their normals), in full from 14 degrees above it, none from below. Materials without backlight get
nothing from behind and are as before.

- Against the path tracer (raster_switches `--still`, 960x540; reference `--pt=4 --shots=3`), over the pixels contact
  shadows change: mean error 24.5 before, 17.4 after, 16.7 with them off; bias -18.5, -5.5, -1.3 grey levels. The rest is
  leaves in front of leaves (the slab the thickness assumes).
- The meadow keeps what the 16 Dec pick was made for (grass bench `--close --raster`, sun in front, near sward's mean):
  31.1 off, 26.8 before, 27.6 after.

## Only what is thinned is widened (23 Dec)

The cull picks the blades and the material widens them, each by its own test, so a draw the cull left alone cast blades
up to 1 / keep_min (4) times as wide: a tile under 64 blades (too light for a cull job), any tile with
`gpu_driven/shadow_thinning` or `gpu_driven/multimesh_culling` off, and a job past the cull buffers' size. The vertex
shader now gives `SHADOW_TEXEL` only to draws that read a cull list, and the scene data gives none with the thinning
off. Test: `tools/raster_switches.py --only shadow_thinning,multimesh_culling -- --blades --shots=20`: the small patches
in front are the same with each switch, the large one behind differs by which blades cast, not by how dark it is.

## Contact shadows one pixel deep, and thin casters clear of the bias (24 Dec)

Raster turf round a crater showed black, blocky tufts where the path traced frame shows thin blades. Two faults hid each other:

- **The wedges.** The contact shadows take every surface in the depth buffer for a slab 0.5% of its distance deep. At 10 m that is
  5 cm, thirty times a blade's width, so each blade shades a wedge behind it. The depth buffer says nothing about depth behind a
  surface, so the material says it: surfaces with `render_mode thin_shadow_caster` count as one pixel deep, `2 / (|P11| * height)`
  of the distance, and all others keep `screen_space_shadows_thickness`.
- **Why not one pixel for everything.** That was tried first. Against a sharp 16K shadow map, stones on the ground, a person's feet and
  a railing lost most of their contact shadow: they really are deeper than a pixel. Unreal likewise sets contact shadows by primitive,
  with a flag in its G-buffer; Unity HDRP has one thickness for the scene.
- **How a pixel knows.** The depth prepass writes stencil bit 0x40 for thin casters and clears it for everything else, so a stone in
  front of a blade removes the mark. Materials' own stencil only acts in the colour passes, so the bit is free there. After the prepass
  the marks go to an R8 mask and the bit is cleared. The march keeps the mark in the lowest bit of each depth it reads. A view without
  thin casters takes the old path and pays nothing. Reflection probes have no stencil: everything there keeps the scene's thickness.
- **Kept cascades.** The push follows the light's bias and the blur, so a sun whose `shadow_blur` changes, or a new filter quality, now
  redraws the cascades that were kept.
- **The lost shadows.** With the wedges gone turf came out too light: the shadow map had lost its short shadows. A receiver is moved
  towards the sun by the depth bias and along its normal by the normal bias, so a caster nearer than that casts nothing. Turf is
  3 to 7 cm high. Lower bias for all brings acne back on the ground. So the caster moves instead: `render_mode thin_shadow_caster`
  draws the surface into a directional light's shadow maps nearer to the light by the depth bias and the normal bias. Blades and
  herbs use it: their own acne is hidden, since each is a pixel or two wide. Lamps' shadows are unchanged.

Crater rim, 1920x1080, against the path traced frame (its mean 38.9, 3.85% black; the turf alone 42.3). "Blurred" compares the
light over 4 pixels, not where each blade lies:

| | PSNR | Blurred | Mean | Black | Turf, blurred | Turf, mean |
|---|---|---|---|---|---|---|
| No contact shadows | 23.2 dB | 29.0 dB | 43.2 | 1.3% | 25.3 dB | 52.8 |
| 0.5% deep (before) | 23.3 dB | 33.6 dB | 39.1 | 7.3% | 34.2 dB | 43.7 |
| One pixel deep, casters not moved | 23.5 dB | 31.6 dB | 41.3 | 3.8% | 29.3 dB | 48.2 |
| Moved by the depth bias | 23.8 dB | 32.4 dB | 40.6 | 4.0% | 31.1 dB | 46.7 |
| Moved by both (built) | 24.2 dB | 33.6 dB | 39.5 | 4.3% | 34.5 dB | 44.5 |
| Moved by the depth and twice the normal bias | 24.5 dB | 33.8 dB | 37.9 | 4.6% | 36.7 dB | 40.4 |
| Low bias for everything | 24.1 dB | 32.4 dB | 38.3 | 4.5% | 34.4 dB | 42.9 |

Twice the normal bias scores a little higher here but has no reason behind it, and darkens past the path traced mean.

The arms above were drawn with one pixel for every surface, and the crater scene gave its grass no `data_map`, so the blades stood at
height 0 (the same in every row). Drawn again with one, a higher sun and more exposure (`view.gd -- --grass --only-after --exposure=3.4
--sun=-300:420:-120 --spp=16`), casters moved by both in every raster row, against the path traced frame (mean 88.8, its turf 80.2):

| | Blurred | Mean | Turf, blurred | Turf, mean |
|---|---|---|---|---|
| Everything 0.5% deep | 27.2 dB | 81.2 | 24.9 dB | 68.6 |
| Everything one pixel deep | 29.9 dB | 83.6 | 28.7 dB | 73.5 |
| Thin casters one pixel deep, the rest 0.5% (built) | 29.8 dB | 83.4 | 28.7 dB | 73.5 |

The turf is the same as with one pixel for all, and stones, shoes and a railing on bare ground are the same, pixel for pixel, as with 0.5% for all
(1280x720, four views). Raster turf is still darker than the path traced one, which adds the light passed on from blade to blade.
