# Volumetric fog on the Mobile renderer

Issue #584. The Mobile renderer (`forward_mobile`) has distance, height and sky fog only: no froxel fog, no
`FogVolume`. Scenes built on heavy moving atmosphere (smoke, haze, dust, lit mist) lose it when they switch renderer.
Paulo picked (19 Dec): the Forward+ froxel fog on Mobile first, then a dynamic GI probe grid as its own job.

## What others ship

- Froxel fog: Wronski, "Volumetric Fog: Unified compute shader based solution to atmospheric scattering", SIGGRAPH
  2014 (Assassin's Creed IV); Hillaire, "Physically Based and Unified Volumetric Rendering in Frostbite", SIGGRAPH
  2015. Godot's Forward+ fog (`RendererRD::Fog`) is this method: density and lighting injected per froxel in
  compute, integrated front to back, one 3D texture lookup in the scene shader.
- Unreal Engine 5: the mobile renderer does not support Volumetric Fog (mobile rendering features table, current
  docs); Local Fog Volumes, analytic spheres with no shadows or local lights, are its mobile answer, at half resolution
  on mobile paths (`r.LocalFogVolume.HalfResolution`). Volumetric Fog itself is off below the High shadow scalability
  level on every platform.
- Arm, "Clustered volumetric fog" (2017): a fragment-shader ray march over 32 depth slices with a clustered light
  list, noting high register pressure on older Mali; fixed-function blending is cheap on tilers.
- Red Dead Redemption 2 (Bauer, SIGGRAPH 2019 Advances) pairs a froxel volume near the camera with a ray march far
  away; Godot's lead renderer dev notes (proposal #8580) that it was used for god rays and clouds, not local fog
  volumes or local lights.
- Tom Clancy's The Division Resurgence (2026, mobile) replaced full scattering with layered translucent planes at
  about 60% lower cost, at 30 fps.

No shipped mobile engine documents froxel fog with local lights and FogVolume shapes on phones, so the budget in the
issue (1.5 to 2 ms on 2022-24 mid-range phones) is unproven until a device run. The froxel method is still the right
base: its cost is fixed by the grid, not the screen, and it is what Forward+ already renders, so a scene keeps its
look when it switches renderer.

## Design

1. Same fog, smaller grid. Mobile runs `RendererRD::Fog::volumetric_fog_update()` unchanged: same shaders, same
   `Environment` and `FogVolume` properties, same fog materials. The grid follows
   `rendering/environment/volumetric_fog/volume_size` and `volume_depth`, capped on Mobile by
   `.../mobile/volume_size` (48: about 61x34 at 16:9) and `.../mobile/volume_depth` (32), about 66k froxels against
   Forward+'s default 64x64x64 (262k). That is the issue's 64x36x24 to 80x45x32 range.
2. Local lights without Forward+'s clusters. The fog shader finds omni, spot and area lights through the cluster
   buffer, which Mobile never builds (it pairs lights per object). Mobile builds a `ClusterBuilderRD` for the fog
   only, lights only (no decals or probes), from the same light buffers, while the fog is on. It is the same light
   list the Forward+ fog reads, so local lights and their shadows light the fog the same way.
3. The scene shader samples it. Mobile's scene shader reads the fog volume once per pixel
   (`volumetric_fog_sampling_inc.glsl`) and blends it in front of the distance and height fog, as Forward+ does
   (premultiplied colour, transmittance). A specialization bit (`sc_use_volumetric_fog`, the free bit 31 of
   `sc_packed_1`) removes the lookup from every pipeline while the fog is off. The fog length, detail spread and
   sampling mode ride in the three spare floats of `SceneData` (`shadow_texel_pad*`, Mobile only). Multiview (XR)
   projects with the combined frustum, as Forward+ does.
4. The sky already composites the fog (`SkyRD` reads the active fog), so the background gets it with no change.
5. Off by default: `rendering/environment/volumetric_fog/mobile/enabled` (startup). Off keeps Mobile byte-identical
   and compiles no fog shaders. On a device without the compute features the fog needs, it stays off with a warning.

With the fog off, `WeatherMap3D` hands its map-wide haze (rain, snow, aerosol) to the environment's exponential fog and
the sky whole, from the camera on (`FogVolume::is_drawn_by_renderer()`): distance fades as on Forward+, but there are no
shafts, no rain curtains, no local or valley fog, and the haze takes the sky's colour instead of being lit by the sun.
`docs/bench/mobile_parity --subject=haze` checks the amount.

Left for later: VoxelGI injection into the fog (Mobile has no `RenderBuffersGI`; the fog gets no VoxelGI), the
temporal filter's history on tilers (kept as in Forward+, measure first), and the analytic Local-Fog-Volume style
fallback for devices without compute.

`FogVolume.pixel_distance` stays a Forward+ feature: its near march composites in compute over an RGBA16F colour buffer
with storage, which Mobile's tile pass does not have. Mobile (and Forward+ with MSAA) therefore asks for the whole
volume in the froxels (`VolumetricFogSettings::pixel_volumes` off), so the near part is softer but never missing.

## Checks

- Lavapipe: Mobile vs Forward+ stills of the same fog scene (sun shadow shafts, a FogVolume box, an omni and a spot
  light) differ only by the grid size; Mobile with the setting off is byte-identical to main.
- Device: GPU time and memory on one Android and one iOS device are still owed (acceptance in #584).
