# Mobile renderer: SSAO, water reflections, water without PhysX (#595)

Goal: outdoor scenes keep contact shading and reflective water when they switch from Forward+ to Mobile.
Every piece is opt-in. With everything off, Mobile output stays byte-identical, and Forward+ does not change.

## 1. Water without the PhysX SDK (first)

The water nodes (`PhysXWaterSurface3D`, `PhysXRiver3D`, wake, spray, mist, waterfalls, sea cave water, live water,
buoyancy, boats, oasis springs, the raster reflection helper) make no PhysX SDK calls. They draw through
RenderingServer/RenderingDevice, and bodies go through `PhysicsServer3D`. They were built only because they sat in
`modules/godot_physx`, which needs the SDK and only builds on Windows and Linux.

- They now live in `modules/water`, which builds on every platform with 3D and 3D physics.
- Class names, setting names (`physics/physx_3d/water/*`) and files keep the names they were published under, so
  scenes and projects load unchanged.
- The one compile-time link was waterfall mist into a scene's `PhysXFlow3D` gas grid. It is now reached by class name
  (ClassDB). Without the PhysX module, a waterfall uses its own `PhysXWaterMist3D` grid, as it already did when a
  scene had no Flow grid.
- The moved files keep their Expat licence (the PhysX module's), and `modules/water/LICENSE` carries it.
  New files are MPL 2.0.
- Open: whether every water shader and compute pass runs under the Mobile renderer (Vulkan and Metal). Check on
  lavapipe with `--rendering-method mobile`, then on phones.

## 2. SSAO on Mobile

Sources, newest first:
- Unreal Engine 5 mobile renderer (`r.Mobile.AmbientOcclusion`, `r.Mobile.AmbientOcclusionTechnique`).
  - GTAO is the default and runs at half resolution (downsample 2). Full-resolution SSAO is the alternative.
  - The AO texture is read in the mobile base pass pixel shader ("an extra sampler ... in mobile base pass pixel
    shader"), so it shades ambient light only, like the deferred path. This needs scene depth before the base pass.
  - https://indxzero.github.io/ue544cvarwiki/articles/r.mobile.ambientocclusiontechnique
  - https://indxzero.github.io/ue544cvarwiki/articles/r.mobile.ambientocclusion
- Godot Forward+: ASSAO-derived SSAO (`ss_effects`), read in the scene shader as ambient occlusion.
- Godot Compatibility: depth-only AO in `post.glsl`, applied after shading, so it also darkens direct light.

Plan: follow the shipped mobile approach (Unreal), and Forward+ for the AO term.
- When `Environment.ssao_enabled` is on: a depth-only prepass on Mobile, then half-resolution AO from depth, with
  normals rebuilt from depth, few samples, and a depth-aware blur and upsample. Reuse `ss_effects` where it fits.
  The scene shader reads AO into ambient only, at the sampler the "skipping ssao" note left open.
- The depth prepass is shared with water (its depth tint and reflections) and with the froxel fog from #585.
  One depth resolve serves all of them (the issue's bandwidth rule).
- Quality levels follow `environment_set_ssao_quality`. Off means no prepass, the same subpasses as today, and
  byte-identical output.
- The post-shading depth-only variant (Compatibility-style) is not built. It darkens sunlit surfaces, and the
  shipped mobile engine reads AO in the base pass.

## SSAO's cost on a phone (24 Dec 2026)

Measured with GPU timestamps on real phones, `docs/bench/mobile_smoke` at 2340x1080, half-size SSAO at the default quality:
17.9 ms on a Galaxy A35 (Mali-G68), 3.5 ms on a Galaxy S25 (Adreno 830).

Arm's offline compiler (Mali Offline Compiler 2026.7, Mali-G68; the longest path at quality Medium) says where it goes:

| Pass | Cycles a thread | Threads | Estimate at 3.8 Gcycles/s | After |
|---|---|---|---|---|
| Gather, visibility bitmask | 71.3 | 1/4 of the pixels | 11.8 ms | 39.0 cycles, 6.5 ms |
| Normals from depth | 3.4 | every pixel | 2.3 ms | a quarter of the pixels, 0.6 ms |
| Interleave | 2.0 | every pixel | 1.3 ms | |
| Blur, two passes | 2.0 | 1/4 of the pixels, twice | 0.7 ms | |

The sum, 16 ms, is close to the measured pass, so the counts can steer the work between phone runs.

- The gather took an arc tangent, two cosines and a sine for each end of each of its 24 slabs. The slice's integral has a
  closed form in the direction's own sine and cosine (`vb_sectors()`), with one polynomial for the angle. A sample stays in
  the slice's plane, so two coordinates replace three. The sector maths is marked `mediump`: Mali runs it two at a time.
- The sky and everything past the fade-out skip the scan, and a far pixel doesn't take the same texel twice.
- Half-size SSAO reads a quarter of the normals up to Medium quality, so only those are rebuilt. (High and above also read
  the ones between, for edges.)

The picture stays the same: 87 dB between the two in the `ssao` and `glass` shots, no channel off by more than 2 of 255.

## 3. Water reflections on Mobile

- Screen-space planar reflections (SSPR), Ghost Recon Wildlands:
  https://remi-genin.github.io/posts/screen-space-planar-reflections-in-ghost-recon-wildlands/
  - Mirror each depth pixel across the water plane, project it, and store the source pixel in a uint hash buffer
    with an atomic max (the closest source wins).
  - Resolve the hash into colour.
  - Fill holes by stretching at the screen edge and by temporal reprojection.
  - About 0.3 to 0.4 ms on consoles at quarter resolution.
  - The mobile port (compute, URP):
    https://github.com/ColinLeung-NiloCat/UnityURP-MobileScreenSpacePlanarReflection
- The water shader's existing screen march with a sky fallback (`water_screen_over_sky()`) serves non-flat
  water, such as rivers and slopes.
- Plan: flat water (lakes and the sea's mean plane) uses SSPR. Other water uses the short march, falling back to
  the reflection probe or sky. Both read the shared resolved colour and depth after the opaque pass.

## Budgets (unproven until timed on phones)

About 1 to 1.5 ms for SSAO, and 1 to 1.5 ms for water covering a third of the screen, with fog on. Targets are
Adreno 6xx and 7xx, Mali-G7x and G7xx, and Apple A14 or later. Timing needs one Android phone and one iPhone
(the scenes and settings: [mobile-phone-checks.md](mobile-phone-checks.md)). Planar reflections wait for what the screen
march costs there (23 Dec 2026).
