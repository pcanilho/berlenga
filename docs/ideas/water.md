# Water bodies: rivers, waterfalls, lakes and ocean

Research note, 7 Nov 2026. What shipped engines do for open-world water, and
what the fork could take. Sources are public talks, docs and press; Crimson
Desert has no technical talk, so its entries are press-level.

## What others do

### Crimson Desert (Pearl Abyss, BlackSpace)

- FFT ocean plus a shallow water simulation. The simulation runs water over
  terrain: rivers around rocks and sea waves at the shore (80.lv, GamesRadar).
- Water reacts to characters and objects. Ice arrows freeze river water into
  a chunk that drifts downstream and breaks on rocks. Only the parts of a body
  or horse that touch the water get wet (GamesRadar hands-on).
- Rendering: per-pixel RT diffuse GI and hybrid SSR plus RT reflections
  (Digital Foundry via VGTimes). Nothing public on refraction, caustics or
  foam.

### Unreal Engine Water plugin

- Water bodies are splines:
  - Ocean: a closed loop.
  - Lake: a closed loop at one height.
  - River: an open spline with per-point width, depth and velocity.
- River velocity is written into a flow map. Rivers have no waves.
- Waves are Gerstner, 16 by default, set by wind angle, spread and steepness.
  They fade in shallow water.
- Terrain is carved under each body from a depth curve.
- A tiled water mesh covers the bodies; a far mesh covers the horizon.

### Fluid Flux (Unreal add-on)

A 2D shallow water simulation that handles slopes and waterfalls, with
caustics on slopes and the surface drawn as 128x128 mesh tiles. Published
detail on how it is baked or run at runtime is thin.

### Horizon Forbidden West (Guerrilla, SIGGRAPH 2022)

- No runtime fluid sim. Houdini simulations of small areas are baked, then
  instanced and blended at runtime.
- Breaking waves are artist-laid wavefronts (curves baked to a grid, streamed
  with world tiles). A compute shader builds the wave mesh from one baked
  cross-section per frame.
- Rivers: standing waves, eddies and ripples are baked 3D deformation volumes
  placed procedurally by Houdini. These also form the waterfall impacts.
- Foam is per vertex, so mesh density limits it.
- Artist control was preferred over pulling shapes from a simulation.

### FFT ocean in Godot

GodotOceanWaves (MIT, 2Retr0) is an inverse FFT ocean in Godot compute:
- JONSWAP/TMA spectrum, Stockham FFT, several cascades to hide tiling.
- Foam where the surface folds (negative Jacobian), spray as GPU particles.
- It already runs on RenderingDevice, so it is a reference that fits the fork
  directly.

### iWave (Tessendorf)

Interactive ripples from a convolution kernel on a height grid, with
obstacles as a mask. Good for local interaction, not for open ocean. The
current game already uses it for puddles.

## What this means for the fork

The split agreed in the PhysX discussion still holds:
- iWave for puddles and local ripples.
- PhysX fluids only for hero splashes that read the iWave height.
- An FFT ocean for the open world only.

Rivers and waterfalls fit into that split as below.

| Item | Method | Game |
|---|---|---|
| Rivers | Spline water bodies (width, depth, velocity) baked to a flow map. The surface scrolls normals and foam along the flow (two-phase flow mapping). A shallow water sim (Crimson Desert, Fluid Flux) is the upgrade for water that must react: run it in a window around the camera, baked flow outside. | Open world |
| Waterfalls | Horizon's approach: a mesh sheet with flow-scrolled material, baked deformation at the impact, spray particles, and mist from the same lit sprite and traced haze system the current game uses for steam. | Open world |
| Lakes | Flat body plus iWave around the player and Gerstner or small FFT waves. | Open world |
| Ocean | FFT cascades, fading in shallow water. One FFT domain already in the PhysX module as `PhysXWaterSurface3D` (step 3 research); more cascades to hide tiling are still to add. | Open world |
| Puddles, gutters, wet streets | iWave as today. | Current game |
| Interaction | iWave in a window around the player for wakes and ripples. PhysX hero splashes read its height. | Both |
| Path traced water | Refraction already comes from the traced transparency in NVIDIA's code. Missing: Beer-Lambert absorption and scattering inside the water (the "water medium" item already on the Valence list), so deep water darkens and tints by depth. | Both |
| Caustics | A plain path tracer can't find caustics from small lamps through water. Built for the sun as a caustics map traced from the light (step 2 below). | Open world |
| Streaming | Flow maps, baked deformations and water tiles stream with world cells, like Horizon's wavefront grid. | Open world |

## Suggested order (open-world game, after the current engine list)

1. Water medium in the path tracer: absorption and scattering by depth.
2. Spline rivers and lakes with flow maps, streamed with the world.
3. FFT ocean cascades.
4. Waterfalls: sheet, impact, spray and mist.
5. Shallow water sim near the camera, where the game needs water to react.
6. Caustics.

## Step 1 design: refraction and a water medium in the path tracer (9 Nov)

### What the path tracer does today

- Water drawn with alpha blending is peeled straight through: no bending, no Fresnel split
  between reflection and refraction, no darkening or tint with depth.
- Opaque water shaders (the game's puddles and drains) reflect only.
- Transmission (#153, #155) is thin-walled: light passes straight on, with no medium behind.
- `brdf_inc.glsl` has GGX reflection only. There is no BTDF, no IOR and no notion of being inside
  a medium. The smoke volume (`raytracing_volume_inc.glsl`) already does delta tracking with a
  Henyey-Greenstein phase, so scattering inside water can reuse it later.

### How others do it

- **glTF.** `KHR_materials_transmission` with `KHR_materials_volume` (`thicknessFactor`,
  `attenuationColor`, `attenuationDistance`) and `KHR_materials_ior` describe a solid dielectric.
  Light inside is absorbed by Beer-Lambert, `T = attenuationColor ^ (d / attenuationDistance)`,
  so `sigma_a = -ln(attenuationColor) / attenuationDistance`.
- **Unreal Single Layer Water.** It takes absorption and scattering coefficients per metre and a
  phase G, which is the physical description of water. Raster only, but it is the parameter set
  artists already know.
- **Falcor and RTXPT.** StandardBSDF with specular transmission, IOR and volume absorption. Nested
  media are tracked with an interior list and nested priorities (Schmidt and Budge 2002), so a ray
  knows which medium it is in when it hits the next interface.
- **Offline renderers** (Arnold, Cycles, RenderMan): a rough dielectric BTDF (Walter et al. 2007)
  picks reflection or refraction by Fresnel and handles total internal reflection. Shadow rays
  through glass and water skip the refraction offset (Arnold's transmit shadows), since a path
  tracer cannot find lights through a bending interface by itself.
- **Pure water** (Pope and Fry 1997) absorbs about 0.35 per metre in red, 0.06 in green and 0.01
  in blue. That is why clear water turns blue-green with depth. Lakes, rivers and the sea add
  dissolved matter and sediment on top.

### Plan

1. **Material.** The Transmission section gains `thin_walled` (on by default, so nothing
   changes), `ior` (1.33 for water), `attenuation_color` and `attenuation_distance`, matching
   glTF. Custom shaders get `IOR` and `ATTENUATION` (absorption per metre), so the game's own
   water shaders can use them. Raster keeps Godot's screen-space Refraction, with the offset taken
   from the IOR.
2. **BSDF.** A rough dielectric lobe (Walter et al. 2007): a GGX VNDF half vector, then
   reflection or refraction picked by the exact dielectric Fresnel for the IOR, with total
   internal reflection. It replaces the thin lobe when `thin_walled` is off.
3. **Medium tracking.** The path payload carries the current medium: absorption in fp16 RGB and
   the IOR. Refracting into a front face enters it, and leaving through a back face exits. One
   medium at a time in v1. Nested priorities and cameras under water come later.
4. **Absorption.** Every segment inside the medium is multiplied by `exp(-sigma_a * t)`. That
   covers camera, bounce and shadow rays. A shadow ray from a point under water passes the
   surface straight, weighted by `(1 - F)` and the absorption to its hit distance. This is the
   transmit-shadow approximation: sunlight reaches the riverbed tinted, without caustics.
5. **Scattering** (later step): the existing smoke delta tracking with a homogeneous medium,
   for murky water and light shafts under the surface.
6. **Ray Reconstruction.** The refracted path's hit distance and albedo go in the specular guides,
   as for glass. This needs the PC check.
7. **Setting.** `rendering/pathtracing/refraction` (on). Off traces these surfaces as today.
8. **Test scene.** `docs/bench/materials --scene=water`: a pool sloping from 0 to 4 m with a
   checker floor and coloured posts, sun and sky. Depth tint is checked against Beer-Lambert at
   known depths, and raster is shown next to it.

Caustics stay out of step 1. Without them, the bed under bright sun is evenly lit rather than
patterned. Options after step 1: a projected caustic texture from the surface normals, or the
ray traced caustics of Ray Tracing Gems II ch. 30.

## Step 1 as built: refraction and depth tint (9 Nov)

- **Material.** Transmission has `transmission_thin_walled` (on by default), `transmission_ior`,
  `transmission_attenuation_color` and `transmission_attenuation_distance`. glTF
  `KHR_materials_volume` (a thickness above 0 turns thin-walled off) and `KHR_materials_ior` are
  imported and exported; an imported IOR also sets `specular` so F0 matches it.
- **Record.** The IOR takes the spare byte of `emission_indirect_transmission` (1 to 3 in steps of
  2/255). The absorption goes in the last word, renamed `medium`: a 9-bit log code per channel
  (2^-12 to 2^12 per metre, about 3% steps), with bit 29 set so the word is never 0 and is a normal
  float. New flag `RT_MAT_FLAG_VOLUME`. Such surfaces are traced with culling off, since rays leave
  the water through its back faces.
- **Lobe.** `sampleDielectricRefraction()` in `brdf_inc.glsl`: a GGX VNDF half vector, `refract()`
  with eta 1/IOR on front faces and IOR on back faces, weight (1 - F) G2/G1 with the exact dielectric
  Fresnel. The base lobes keep the surface's F0 reflection, as for thin glass. At total internal
  reflection the lobe reflects the rest, (1 - F0 Fresnel) G2/G1, so looking up from below past the
  critical angle is a mirror. The eta^2 radiance scaling is left out; it cancels on the way out.
- **Medium tracking.** A refracted continuation sets `MEDIUM_CHANGE_FLAG` (payload bit 17) and puts
  the new medium code in `bsdf_pdf` (0 when leaving). Raygen keeps the code per sample, multiplies
  each segment inside by `exp(-sigma t)` (the surface it reached and all it sends back), then
  switches medium. One medium at a time; the camera starts outside.
- **Shadows.** A shadow ray that leaves a medium through a back face is multiplied by
  `exp(-sigma t)` to that face, in the any-hit shader and in ray-query shadows (fog), on top of the
  surface's (1 - F0) tint. The bend is ignored (transmit shadows), so the floor is evenly lit.
- **Raster.** The screen is read where the view ray refracted by the IOR meets the depth buffer,
  falling back to straight behind when that point is in front of the surface, and tinted by
  `color^(d / distance)` with d the distance to that point.
- **Setting.** `rendering/pathtracing/refraction` (on). Off traces these surfaces as thin glass.
- **Test scenes.** `docs/bench/materials --scene=water` (pool sloping 0.1 to 4 m, checker floor,
  posts) and `--scene=water_depths` (unshaded white tiles under 0.25 to 4 m, orthogonal view, linear
  tone mapping) to read Beer-Lambert off the pixels.
- **Not yet.** Shader outputs for IOR and absorption (custom water shaders stay thin), scattering,
  caustics, nested media and a camera under water. Shadow rays inside the water that never cross
  its surface (a lamp under water) are not absorbed.

## Step 1b as built: scattering and shader water (9 Nov)

- **Parameters.** glTF's draft `KHR_materials_scatter` (open PR #2579, volumetric mode):
  `transmission_scatter_strength`, `transmission_scatter_color` (the multi-scatter albedo, the
  colour the medium looks after many bounces) and `transmission_scatter_anisotropy` (Henyey-Greenstein
  g). The attenuation colour and distance now give the extinction; the single-scatter albedo from
  Kulla and Conty's fit, `s = 4.09712 + 4.20863 c - sqrt(9.59217 + 41.6808 c + 17.7126 c^2)`,
  `albedo = (1 - s^2) / (1 - g s^2)`, splits it into scattering and absorption. Computed on the CPU
  and stored as unorm8 albedo plus g in a new word; `RT_MaterialData` grows to 160 bytes.
- **Medium code.** A path entering a base material medium carries `RT_MEDIUM_CODE_GEOMETRY` (bit 30)
  plus the TLAS entry, and raygen reads the medium from that entry's material (raygen now binds the
  geometry and material buffers). Shader media carry the inline extinction code.
- **Tracking.** Spectral one-sample MIS free flight (Wilkie et al. 2014; Miller, Georgiev and Jarosz
  2019): the collision distance is drawn on a random channel and weighed by the mean of the three
  channel densities. A collision before the surface replaces it with a scattering event: every
  light through `rt_volume_direct()` (shared with the smoke, now taking g) and a Henyey-Greenstein
  continuation. No collision: transmittance over the mean no-collision probability. Clear water
  (no scattering) keeps exact Beer-Lambert; the depth tiles still match within 1%.
- **Raster.** Kulla and Conty's idea in reverse: a dense medium looks like a diffuse surface of its
  multi-scatter colour, so the surface gets that albedo in the share `1 - T` the depth hides.
- **Shader outputs.** `IOR` (1 or more turns the surface into a medium boundary) and `ABSORPTION`
  (per metre) with `TRANSMISSION`; path traced only, no scattering. Such shaders are traced from both
  sides and their shadows are absorbed leaving the medium.
- **Test scene.** `--scene=water --water=murky|shader`.
- **Limits.** Multiple scattering ends at the bounce limit, so dense media come out darker than
  they would with no limit. Sky light reaches a scattering point only through further bounces, not as
  a light sample. Murky water is noisy at low sample counts.

## Step 2: caustics from the sun (9 Nov)

### Why a plain path tracer misses them

Under water, a point's sun sample is a shadow ray straight up through the surface. The real light
reached it along a bent path through a ripple, which a straight ray never finds (the sun is a
point-like source seen through a specular surface: a specular-diffuse-specular path). So the floor
is evenly lit, tinted by depth.

### Techniques looked at

- **Photon mapping** (Jensen 2001): trace photons from the light, gather them at the visible
  points. Every real-time caustics method below is a version of it.
- **Ray-guided water caustics** (Gruen, Ray Tracing Gems 2019; Yang and Ouyang, Ray Tracing Gems II
  ch. 30, 2021, NVIDIA's UE4 RTX branch, shipped in JX3): draw the water from the light into a
  caustics map, trace one refracted ray per texel, and turn the landing points into light: splatted
  footprints sized by the spread of neighbouring rays ("photon difference scattering"), or a mesh of
  the landing points ("procedural caustic mesh"); cascades like shadow maps for oceans. Lights the
  screen in a deferred pass, so it is not seen in reflections, and only one bend counts.
- **Adaptive anisotropic photon scattering** (same chapter): photons with ray differentials through
  several bounces for glass and metal objects, splatted on screen. For glass objects, later.
- **Manifold next event estimation** (Hanika, Droske and Fascione 2015; Blender Cycles "shadow
  caustics" since 3.2): at the floor point, Newton-solve for the point on the water surface that
  bends the sun towards it. Per pixel and exact, but it needs smooth geometric normals and their
  derivatives. Game water gets its ripples from normal maps and shaders (iWave, FFT normals), which
  it cannot use.

### What was built

The ray-guided caustics map, but feeding the path tracer's sun light instead of the screen:

1. **Photons.** Raygen shoots one photon a pixel from the first directional light across a square of
   `rendering/pathtracing/caustics_area` metres (default 16), centred on the surface the middle of the
   screen showed last frame (at least half the width ahead of the camera, so it works for a close
   third-person view and a far isometric one alike), jittered every frame. A photon hitting the front of a medium's surface (Transmission not thin-walled, or a shader
   writing `IOR`) is bent there by the surface's own shading normal, so normal maps and shader
   ripples count. The closest-hit shader reports the surface instead of shading it
   (`CAUSTIC_PHOTON_FLAG`).
2. **A straight twin.** From the same entry point a second photon goes on unbent. Both land on the
   first surface past the medium and add to the light-space texel above their landing point
   (512 x 512, bilinear). The straight twins also add their depth.
3. **The ratio.** A texel's bent count over its straight count is how much the surface focuses the sun
   there: 1 under flat water, above 1 in the bright lines, below 1 between them. The twins replace the
   footprint sizing of the published methods: the same jittered photons give both counts, so no
   neighbour lookups or areas are needed, and they cancel where a texel's photons were blocked.
4. **Use.** The sun's shadow ray already crosses the water straight, with Fresnel and Beer-Lambert
   absorption (step 1). `lights_evaluate_directional()` multiplies the sunlight by the ratio at the
   shaded point, at every bounce, so caustics also show in reflections and light the pool by bounce.
   A point whose texel saw no straight twin, or whose depth is more than 0.3 m off theirs, keeps the
   plain sun.
5. **No extra pass.** The map has three slots: a frame adds to one, reads the one the last frame
   wrote, and each pixel's thread clears a share of the one it read last frame. One frame of delay.
6. **Radiance cache.** A rough surface the first bounce reaches normally reads the radiance cache
   and stops. Under water that averaged the lines away within a few frames, since a 0.25 m cell holds
   a whole ripple. Points the map covers shade on instead. Since 28 Dec only after a glossy bounce
   ("The radiance cache under caustics", below).
7. **Setting.** `rendering/pathtracing/caustics` (on). Off, or with refraction off, is the old even
   light.

### Limits

- One directional light. Lamps under or over water cast none (a point-light version would need a
  cube map or MNEE).
- One bend: light reflected off the surface onto walls, and light bent twice, is missing.
- The rasterizer draws no caustics.
- Sharpness against reach: 512 texels over 16 m is 3 cm a texel. At 32 m the lines of small ripples
  blur into soft bands; at 8 m they are sharp. About 8 photons a texel at 1080p; the denoiser and
  accumulation smooth the rest.
- Caustics stop at the square's edge (cascades, as the chapter does, would extend it).

### Caustic cascades (10 Nov)

The caustics map now uses cascades, as shadow maps do, and as Yang and Ouyang (Ray Tracing Gems II
ch. 30) extend it to oceans. The setting is `rendering/pathtracing/caustics_cascades`, default 3.

- **Coverage.** There are three squares around the same centre: `caustics_area`, then 4 and 16
  times it. With the default area that is 16, 64 and 256 m.
- **Cascade 0 is unchanged.** It is 512 texels and takes one photon from every pixel, so the near
  lines are exactly as sharp and as noisy as before.
- **The outer two cascades** are 256 texels each (25 cm and 1 m texels). Each takes one extra photon
  from a quarter of the pixels; which quarter rotates every frame on a 2 x 2 pattern. That keeps
  about eight photons a texel in every cascade.
  - Cost: half again the photon rays, which is a small share of a frame. The GPU timing goes on the
    PC queue.
  - Memory: 9 MiB becomes 13.5 MiB.
- **Lookup.** A point reads the finest cascade that covers it. Across a cascade's outer 8% it blends
  into the next one out instead of into the plain sun. The outermost still fades to the plain sun.
  - A texel with no straight photon, or with photons landing at another depth, falls through to the
    coarser cascade.
  - The coarse texels cannot hold small ripples, so far out the caustics are the swell's broad
    bands. That matches what the eye resolves at that distance.
- **Packing.** The cascade count rides in the existing caustics state parameter (bits 3 and 4), so
  no new `rt_params` slot is used.
- **Check.** On the cloud bench's default view (lavapipe, PT), 1 cascade against 3 differ only past
  the 16 m square, where the swell's bands now show on the sand. Inside it the image differs only
  by noise.

## Step 3 research: flow, rivers and buoyancy (9 Nov)

### What the fork already has (PhysX module, #113)

Missed in the first pass of this note: `modules/water/` already holds most of an
ocean (one FFT domain, no extra cascades yet), so the ocean is not a new build.

- `PhysXWaterSurface3D`: Tessendorf FFT ocean (fetch-limited JONSWAP, choppiness, whitecap foam
  that stays with the water), plus a local ripple layer (a damped shallow-water wave equation that
  bodies disturb), shore swash, wet sand, `recenter()` for an endless sea, and a raster caustics map.
  `sample_height()` gives the same surface on the CPU.
- `PhysXBuoyancy3D`, `PhysXBoat3D`, `PhysXWaterWake3D`, `PhysXWaterSpray3D`: probe buoyancy
  (density x g x area x depth per sample point), drag, outboard thrust, a sliding wake grid, spray.

Gaps:
1. **No flow anywhere.** No river, no current: the surface, foam and buoyancy drag all assume still
   water.
2. **The path tracer sees it as alpha glass.** The surface material is `unshaded` with `blend_mix`
   alpha, so path tracing peels it and gets none of steps 1 to 2 (bending, depth tint, murk,
   caustics). Its vertex displacement already reaches the path tracer (vertex capture).
3. **No river geometry.** Nothing builds a river mesh from a path.

### How engines and games do flow

| Who | How flow is defined | Storage | Surface | Notes |
|---|---|---|---|---|
| Valve, Left 4 Dead 2 / Portal 2 (Vlachos 2010, Grimes 2011) | Houdini: field from plane normals, attractors for upwellings, curl for vortices; painted direction masks | 256² DXT5, RG = flow (length = speed), A = colour mask; about 4 texels per metre | Normal map scrolled along flow in two layers half a phase apart, noise offsets the phase to hide the pulse; normal strength scaled down with speed; debris uses offset interval so it is undistorted at the peak; foam lookup distorted again by the flowed normal | The basis of everything below. 2 extra fetches, 21 ALU |
| Unreal Water plugin | River spline, per point `RiverWidth`, `Depth`, `WaterVelocityScalar` | All water bodies rendered into one world "water info texture" (velocity packed as magnitude + angle, `r.Water.MaxFlowVelocity` 1024) | Flow-mapped normals and foam | One texture for rivers, lakes and ocean is how bodies meet |
| Unity HDRP water | Painted current map | RG direction, B influence | Current translates the FFT swell/agitation bands; foam follows with "current influence" | Current moves the simulated waves, not just a scrolled normal |
| Crest (Unity) | Flow inputs: area, spline (per-point speed), paint, texture (RG velocity) | Flow is a simulation layer in its camera-centred LOD textures | Flow transports waves, foam, normals and caustics; streams can bake a shallow-water sim to a texture | Closest to what the fork needs |
| Waterways (Godot addon, Arnklit) | Bezier river mesh; bake raycasts the river for obstacles, dilates to a distance field, takes its gradient turned 90 degrees as flow (round obstacles), "pressure" = blocked share across the width | RG flow + B foam, R distance + G pressure, in the river's UV2 | Catlike two-phase with jump offsets and two scales (2x octave near the camera); speed = base + steepness + distance-from-bank + pressure | Godot 3 only (forks: TokisanGames, .NET port for 4.2) |
| Horizon Zero Dawn / Forbidden West | Houdini river tool: spline rolled down terrain, never uphill; width/depth ramps; Forbidden West bakes local sims to deformation flipbooks | Vertex colour flow and foam | Flowed normals, baked deformations for standing waves and impacts | Artist control preferred over runtime sim |
| Sea of Thieves (SIGGRAPH 2018) | FFT ocean; shallow water GPU sim (Mei 2007) for streams and waterfalls | Sim textures | Foam from FFT choppiness and depth intersection, blurred with feedback | |
| Proland (Yu, Neyret, Bruneton, Holzschuch 2009) | Velocity from a stream function stored on the banks; interpolated by distance to nearby banks | Procedural | Wave sprites carried by particles, faded in and out (no pulsing, no contrast loss) | Stateful particles; best quality, costs a particle system |
| BeamNG, CryEngine, Unigine | Spline rivers with a scalar speed (BeamNG); flowmap painting tools (Unigine) | | | Nothing new |

### Techniques for the flowing surface

- **Two-phase flow maps** (Vlachos; formulas from Flick's Catlike Coding article): per phase
  `progress = fract(t + phase)`, `uv = uv0 - flow * (progress + offset)`, weight `1 - |1 - 2 progress|`,
  phase B shifted half a cycle and half a tile; noise added to `t` hides the pulse; a "jump"
  `(t - progress) * jump` (about 0.24, 0.21) shifts the texture each cycle so it does not repeat.
  Stateless, cheap, works in any shader, including a ray-tracing hit shader.
- **Its weaknesses and fixes:**
  - Contrast loss at the crossover (two half-weight copies): Mikkelsen's hex-tiling (JCGT 2022)
    sharpens blend weights with an exponent and renormalises; for normals, blend in surface-gradient
    form (sum the height derivatives, not the unit normals), as Flick's derivative maps do. Variance
    restoration (Burley 2019, Heitz and Neyret 2018) assumes independent samples, which two phases of
    one texture are not, so it would over-correct.
  - Stretching: the cycle bounds it; speed scales distortion, not time.
  - One scale looks fake: two octaves at different tilings and speeds (Waterways).
- **Lagrangian advection** (Yu et al. 2009/2011; Bousseau et al. 2007 bidirectional): textures or
  sprites carried by particles, faded in and out. Best spectrum, but needs per-frame state, so it does
  not run in a hit shader. Not now.
- **Water surface wavelets** (Jeschke et al. 2018): wave amplitudes advected on a grid, reflections
  and diffraction round obstacles. Strong for interactive open water, heavy (a 4096² amplitude grid);
  research-grade, not shipped. Not now.

### Generating the flow

- From a **river path**: direction = path tangent, speed from per-point velocity, width and depth
  (Unreal, BeamNG, Waterways, Horizon).
- Round **obstacles**: Waterways' distance-field heuristic works but is not mass-conserving. Better:
  solve a **stream function** across the river (Laplace on a grid, each bank held at a constant, the
  difference = discharge, rocks held at their bank's value): depth-averaged velocity
  `u = (dpsi/dy, -dpsi/dx) / depth` goes round rocks and speeds up through narrows. This is the bank
  stream function Proland interpolates, solved properly once at bake time. A few hundred Jacobi or
  multigrid sweeps on the GPU, done in the editor.
- From a **simulation**: shallow-water bake (Crest streams, Fluid Flux, Sea of Thieves). The ripple
  layer here is a wave equation without advection, so it cannot give currents; a full SWE solver is
  the later upgrade for water that must react.

### What PhysX and NVIDIA's own research bring

The PhysX team published the method for exactly this kind of water, built for games on the GPU:

- **Chentanez and Müller 2010**, "Real-time Simulation of Large Bodies of Water with Small Scale
  Details" (SCA): a shallow-water heightfield solved on the GPU (semi-Lagrangian advection of
  velocity, height update from the divergence, stabilised against overshoot at steep fronts), with
  particles spawned where the surface breaks or overturns for spray and splashes, and two-way
  coupling with rigid bodies (bodies displace the water and feel its drag and buoyancy). Müller's
  GDC 2008 talk "Fast Water Simulation for Games Using Height Fields" is the simpler wave-equation
  form our ripple layer already is.
- **Chentanez, Müller and Kim 2014**, "Coupling 3D Eulerian, Heightfield and Particle Methods"
  (SCA): the same heightfield where water is shallow and calm, a 3D grid only where it gets violent
  (waterfalls, rapids), particles for spray. The heightfield part is what fits an open world.
- **Solenthaler, Bucher, Chentanez, Müller and Gross 2011**, "SPH Based Shallow Water Simulation"
  (VRIPHYS): the particle version, for water that runs over arbitrary terrain.

What the module already has that this builds on: the ripple layer is a heightfield on a sliding grid
around the player (Müller 2008's wave equation), bodies already push it (`submit_sphere()`), and
`PhysXBuoyancy3D` already reads its height. Turning that grid into Chentanez and Müller's
shallow-water solve adds advection, so it carries a current, and wakes and eddies form behind rocks
and boats; outside the grid the baked stream-function flow takes over, the same way the FFT ocean
takes over past the ripple square today. `PhysXParticleFluid3D` (PhysX 5 PBD particles) or
`PhysXWaterSpray3D` gives the spray where the solve marks breaking water, and NVIDIA Flow
(`PhysXFlow3D`) the mist over rapids and falls. Unreal's Fluid Flux plugin runs the same kind of
shallow-water solve over the whole river, which is the heavy end.

### Buoyancy

- Probe buoyancy, as `PhysXBuoyancy3D` and every engine read (Crest, godot4-oceanfft, Habrador)
  do: per probe `F = rho g area depth`, applied at the probe, so it rights itself. Triangle clipping at
  the waterline (Kerner, Just Cause 3; Arc Blanc 2025) is for hero boats only (about 1 ms per hull).
- **What is missing is the current.** Drag must use the velocity relative to the water,
  `v_rel = v_body - v_flow` (Kerner; Arc Blanc: `F_d = -1/2 Cd rho A |v_rel| v_rel`), so debris
  drifts downstream, spins in eddies and piles up at rocks.
- Water height and flow reach physics from a CPU copy: `sample_height()` already does this for the
  ocean; the flow bake is static, so a CPU copy of it is free.

### Plan

One world-space water info layer, as Unreal and Crest do, so rivers, lakes and the sea meet in one
place and every consumer (surface shader, path tracer, buoyancy, foam) reads the same flow:

1. **Path-traced water surface.** `PhysXWaterSurface3D`'s material writes `TRANSMISSION`, `IOR` and
   `ABSORPTION` under path tracing, so the ocean and lakes get bending, depth tint, murk and
   caustics from steps 1 to 2. Also what the engine-rendered logo needs.
2. **Flow.** A `flow` input on `PhysXWaterSurface3D`: a flow texture (RG velocity in m/s over the
   surface's extent) or constant current. The surface shader runs two-phase flow with noise, jumps,
   two octaves and surface-gradient blending; foam is carried by the same flow. The FFT ocean's
   waves are carried along too (HDRP, Crest).
3. **Rivers.** A `PhysXRiver3D` (Path3D with per-point width, depth, speed) builds its mesh and bakes
   its flow with the stream-function solve above (rocks from collision), and joins a lake or the sea
   by writing into the same water info layer.
4. **Buoyancy in the current.** `PhysXBuoyancy3D` drags against `v_body - v_flow`.

## Step 3a as built: path-traced water surface (9 Nov)

`PhysXWaterSurface3D`'s shader now has a path-traced copy (`#if defined(RT)`, compiled only for
the path tracer). It drops `unshaded` and the blend, and writes `TRANSMISSION` (1 minus foam),
`IOR` 1.33, `ABSORPTION` (`pathtraced_absorption`, default 0.45/0.09/0.05 per meter) and the
per-pixel wave normal, with `ALPHA` scissor for the swash edge. Both faces bound the medium, so
the path tracer enters the water at the top and leaves at the underside, and steps 1 to 2 apply
as they are: bending, total internal reflection, Beer-Lambert depth tint, and sun caustics on the
sand. Foam stays an opaque rough white layer. The raster shader is unchanged.

Two engine fixes it needed:

1. **Render modes of the path-traced copy.** The path tracer took `unshaded` and `fog_disabled`
   from the raster shader, so the water came out flat white. They now come from the shader's own
   `#if defined(RT)` variant (`RTClassification`), like its outputs already did.
2. **Varyings at a hit.** For captured (vertex-displaced) geometry the path tracer re-runs
   `vertex()` at the hit point to get the varyings, but that point is already moved. The water's
   `vertex()` added its mesh offset and read its rest position there, so every shore lookup
   (depth, swash, shore foam) landed several meters off and foam covered the shallows. The
   path-traced copy of `vertex()` now inverts the displacement instead: four fixed-point steps of
   `rest = hit - offset(rest)`, which converge while the waves don't fold (the usual way to look up a
   choppy FFT surface by world position). Any shader that both displaces and reads its pre-displacement
   position in a varying meets the same thing; storing the rest position at capture time would fix
   it for all of them (issue #169). Done: the capture now keeps the rest pose and hits re-run
   `vertex()` on it, so the water's inversion is gone ([displaced-hit-varyings.md](displaced-hit-varyings.md)).

Bench: `docs/bench/water_surface` (sloping sand, rocks, three floating boxes; `--view=beach|under`,
`--raster`). At 100% crop the sand checker shows through the path-traced water, bent by the waves
and crossed by caustics; with caustics off it matches the raster pattern. Deep water reads dark
teal rather than blue, since a shader can't yet give the water a scattering colour (the
Transmission section's scatter is material-only); a shader `SCATTER` output is the follow-up.

## Step 3a follow-up: scattering from shaders, caustics edge (9 Nov)

1. **SCATTERING and SCATTERING_ANISOTROPY shader outputs.** A shader medium only absorbed, so deep
   water went black under path tracing: its blue body colour is light scattered back up. Unreal's
   Single Layer Water material takes the same three inputs (absorption, scattering coefficients,
   phase g). The medium code a hit hands raygen carries the extinction (absorption plus scattering);
   the single-scatter albedo and g, which don't fit in the payload, go into a one-uint-a-pixel image
   (`rt_medium_image`, binding 50) written by the hit that entered the medium and read by raygen
   right after, flagged by `RT_MEDIUM_CODE_SCATTER`. Shadow rays leaving the medium attenuate by the
   extinction. `PhysXWaterSurface3D` writes `pathtraced_scattering` (default 0.05, 0.08, 0.12 per
   metre: clear coastal water) with g 0.85 (Petzold's ocean measurements are about 0.9).
2. **Caustics map edge.** Near the border of the caustics square, photons bent out of it are lost
   while none bend in from outside, so the bent/straight ratio dipped into a dark line on the sand.
   The ratio now fades to the plain sun over the outer 8% of the map.

## Step 3b as built: baked flow (9 Nov)

Paulo picked baked flow everywhere plus a live shallow-water solve near the player; this is the baked
half.

- **`current`** (m/s) on `PhysXWaterSurface3D`. With a measured seabed (`seabed_from_floor`, or a
  `surface_mesh` footprint) the flow over the simulated square is solved once, on the CPU, when the
  seabed or the current changes: the depth-weighted stream function above, `div(grad(psi) / h) = 0`
  by SOR, dry cells as walls (each dry patch one psi value: banks take theirs from the square's edge,
  islands the value that sends no net flow round them, updated Gauss-Seidel after each sweep or the
  two fight and diverge), the square's edge integrating the current's flux with inflow and outflow
  scaled to match. About 400 sweeps on a 160 x 160 grid, about 90 ms. Velocity `(dpsi/dz, -dpsi/dx) / h`, depth
  floored at 25 cm and speed capped at 4x the current. Past the square, and without a seabed, the
  flow is the current.
- **The surface is carried along it.** Every ocean texture read (height, choppy displacement,
  slopes, foam) goes through two-phase flow: two copies offset along the local flow for one
  `flow_period` (2 s) each and restarted half a period apart, weights `1 - |1 - 2p|`, the phase
  shifted by low-frequency noise so the restarts don't pulse in step. The foam lace is carried with
  the same phases. The CPU `sample_height()` does the same, so floaters ride the drawn waves.
- **Buoyancy in the current.** `PhysXBuoyancy3D` drags against `v_body - sample_flow()`, so floaters
  drift downstream and turn round rocks with the flow. On the bench (`--view=river --current=1,0`) the
  boxes drift about 3 m in the first 10 s, accelerating towards the current.
- Path tracing reads the same shader, so the moving surface is the same there.

Not yet: wakes and eddies behind rocks (potential flow has none; the live solve, step 3c, brings
them), foam spawned where the flow speeds up.

## Step 3c as built: live flow near the player (9 Nov)

The other half of Paulo's pick: the simulated square (the ripple grid) now solves the shallow-water
equations, so the flow there is live.

**Method.** Chentanez and Müller 2010's heightfield solver on the existing ripple grid, which
replaces the iWave-style wave equation (for small waves on still water the two are the same; the
shallow-water equations linearise to the wave equation with `c^2 = g h`):
- Staggered grid: surface height at cell centres, velocity on faces (each cell stores its +x and +z
  face).
- Velocity is the baked flow plus a live part. The baked flow goes in as face fluxes taken from the
  stream function at cell corners, so every cell's inflow and outflow cancel exactly: with nothing
  disturbing it the water stays flat, and a cleared or re-centred grid restarts from the baked flow.
  The square's edge passes the baked flux (still water in, the cell's height out).
- Two compute passes a tick. Height from the face fluxes with the upwind face depth (their eq. 4-6),
  the live part's depth capped at `0.45 dx^2 / (g dt^2)` for stability (their `h_avgmax` plays the
  same role). Then face velocities: semi-Lagrangian self-advection, gravity from the new heights
  (their eq. 8), the `|v| <= 0.5 dx / dt` clamp.
- Advection uses Catmull-Rom interpolation clamped to the four nearest values (the monotone cubic
  of Fedkiw, Stam and Jensen 2001) instead of their modified MacCormack, which needs one more pass;
  both keep eddies from smearing out the way plain bilinear does.
- **Wall friction.** Faces running along dry ground are slowed (`wall_friction`, 1.5/s). Without
  it the walls are slippery and potential flow has no reason to separate; with it the flow leaves
  rocks in shear layers that roll up into a wake. On the river bench the wake behind the rock
  starts as a recirculation bubble and after about 30 s meanders like the start of a vortex street.
- Damping (`damping`) acts on the live part only, so the baked current never decays.
- No moving wet/dry fronts yet (the swash pass still draws run-up), no overshoot fix (no breaking
  waves at these speeds).

**Where it shows.** The surface's two-phase flow reads the live velocity texture instead of the
baked one when it runs, so waves and foam swirl round rocks; `sample_flow()` adds the read-back
live velocity, so floaters and `PhysXBuoyancy3D` feel the eddies; the path tracer uses the same
shader and heights. `live_flow` off is the baked flow of step 3b.

**Bench.** `--view=wake --current=1,0 --tracers=4000` drops flecks along lanes upstream of the rock
and carries them with `sample_flow()`: off, the streaks part round the rock and close behind it;
on, they roll up in its wake. `--node=live_flow:false` for the comparison, `--pt-from=N` to settle at
raster speed and path trace the last frames.

**Cost.** Two passes over the grid a tick (160 x 160: 25,600 cells, a 4 x 4 cubic per face) plus
one readback of the state for the CPU while a current runs; a still lake costs the same as the old
wave equation's one pass did, twice.

## Step 3d as built: white water from the flow (9 Nov)

**How others do it.** Offline and in Houdini, white water is spawned from Ihmsen, Akinci, Akinci
and Teschner's whitewater potentials (Unified Spray, Foam and Bubbles for Particle-Based Fluids,
2012): air is trapped where neighbouring water moves past each other, at wave crests, and only
where the water has the energy to churn. Chentanez and Müller 2010 spawn foam particles on their
heightfield at steep, rising crests. Shallow-water river tools (Fluid Flux) keep a foam map that
the simulation fills where flow is fast or turbulent and that advects with the water. Hydraulics
gives the other trigger: water foams through chutes and hydraulic jumps, where the flow is
supercritical (Froude number `|v| / sqrt(g h)` above about 1; Chanson's measurements of air
entrainment in jumps).

**What was built.** A foam amount per cell of the live grid (the state's spare channel), in the
height pass:
- carried with the water (semi-Lagrangian, the cell-centre velocity), fading over
  `flow_foam_persistence` (8 s);
- made at `flow_foam` times `energy * max(trapped_air, supercritical)`: `trapped_air` from the
  mean change of velocity to the four neighbours over 25 cm (0.15 to 0.6 m/s), `supercritical`
  from the Froude number (0.8 to 1.6), `energy` from speed (0.5 to 1.5 m/s), so still and slow
  water never foams;
- written to the live velocity texture's blue channel; the surface draws it as foam with the same
  lace breakup as whitecaps, faded out over the square's last 6 %. Path tracing reads the same.

On the river bench at 1 m/s the rock's two shear layers trail foam lines a few metres downstream
that wander with the wake. Off: `flow_foam` 0.

## The full live version (documented, not built)

Paulo asked for this to be written down: the whole river, lake and flooded street as a live
shallow-water simulation, the way Fluid Flux does it in Unreal, rather than only a window near the
player.

**What it would do that the chosen design can't:** water that changes volume and goes where the
ground lets it. A river rising in a storm and spilling over its banks, a dam breaking, rain filling
a street and draining into gutters, a tide coming in over flats, a ship's bow wave reaching both
banks, debris piling up and backing the water up behind it.

**Method.** Chentanez and Müller 2010 on the GPU: water height and velocity per cell on a grid over
the terrain heightfield; semi-Lagrangian advection of velocity, height from the divergence of the
flux, their overshoot fix at steep fronts, wet/dry fronts that move. Two-way coupling with PhysX
bodies (bodies displace water and feel its drag and buoyancy, as `submit_sphere()` and
`PhysXBuoyancy3D` already do), particles spawned where the surface breaks (PhysX PBD particles or
`PhysXWaterSpray3D`), NVIDIA Flow mist over falls. Where a 3D effect is needed (a waterfall's
plunge) Chentanez, Müller and Kim 2014 add a local 3D grid.

**Making it fit an open world.**
- *Sparse tiles:* only tiles with water, or next to it, exist and step; a river 5 km long and 30 m
  wide at 0.5 m cells is about 600,000 cells, a few milliseconds a step on a desktop GPU, far less
  than a dense grid over the map.
- *Level of detail:* fine cells near the player, coarser further out, and tiles past a few hundred
  metres stepped less often (or frozen to their baked state) since nobody sees the difference.
- *Streaming:* tiles saved with the world chunk and restored on load; a river's sources keep
  feeding water in at fixed rates so it settles back to its baked state when nothing disturbs it.
- *Rendering and physics:* the surface reads tile height and velocity instead of the baked flow;
  the path tracer reads it through the same shader; `sample_height()` / `sample_flow()` read a CPU
  copy of the tiles near bodies.

**Costs and risks.** GPU time every frame for water nobody is looking at, memory for every wet tile,
stability at high speeds (the CFL limit makes fast rapids need small steps), and save-game size. It
also makes water nondeterministic across machines unless stepped in fixed point, which matters for
multiplayer.

**Path from the chosen design.** The live window near the player (next step) is this same solver on
one tile set; turning it into the full version is mostly the tile manager (allocation, LOD,
streaming) around it, plus sources and sinks. Hand-placed live areas (a flood scene, a hero river)
are the step between: the same tiles, only where a level designer marks them.

## Step 4 research: rivers from a path (9 Nov)

Goal: draw a path, get a river. Its surface runs downhill, it is as wide and deep as the path
says, it flows along the path and round rocks, it foams where it is steep, it carries what floats
in it, and it joins a lake or the sea. Everything built in steps 1 to 3 (path-traced medium,
caustics, baked flow, live flow, white water, buoyancy against the current) should work on it
unchanged.

### How engines and tools build rivers

| Who | Authoring | Surface along the river | Ground | Flow | Physics | Joins |
|---|---|---|---|---|---|---|
| Unreal Water plugin (`WaterBodyRiver`) | Spline; per point `Depth`, `River Width`, `Velocity` (sign = direction), audio intensity; optional curl noise | Points may have different heights (lakes may not); no waves on rivers | Carves the Landscape through an edit-layer brush: elevation curve (default S-curve) times per-point depth, channel edge offset, ramp width, falloff by angle or width, blend modes (alpha, min, max), blur, terracing | Velocity written to a flow map along the spline | Depth and flow are queryable for gameplay and buoyancy | Rivers are meant to connect lakes and the sea; "River to Lake" and "River to Ocean" transition materials; all bodies share one water mesh and one water info texture |
| Crest (Unity) | Spline at the water surface; per-point flow speed | `RegisterHeightInput` sets the water level from the spline | None | `RegisterFlowInput` moves the water along the spline; FFT waves can run along it | Shared with the ocean | Lakes are spline-shaped height inputs over the global sea; example scene joins two lakes with a river |
| Waterways (Godot 3 addon) | Bezier `Curve3D` with a width per point, step count | Follows the curve | None; the river sits where it is drawn | Bakes a flow map in the ribbon's UV2: raycasts the collision for obstacles, distance field, gradient turned 90 degrees, a "pressure" pass for narrows, a foam pass | None built in | None |
| Horizon Zero Dawn (Houdini tool, 2017 talk) | A curve plus the terrain | Curve snapped to terrain, then a running minimum along it: "it only goes down; rather than going over the hill, it cuts the hill" | Edges projected back to the terrain; width from a ramp, narrower where steep (canyons); bed let "slide down" the terrain | Vertex colour flow | | Reservoirs and cascades where it would otherwise climb |
| Horizon Forbidden West (Malan 2022) | As above | Local Houdini sims baked to flipbook deformation volumes (128 layers) for standing waves round rocks, eddies, ripples, placed procedurally and reviewed by artists | | | | Waterfalls: separate system, not covered |
| BeamNG, Torque 3D | 3D spline; width per node (BeamNG depth is global; Torque per node) | Flat by default; nodes rotated to slope it (Torque) | None; artist hides the edges under terrain by hand | One scalar `FlowMagnitude` force for the whole river | Density and viscosity for buoyancy and drag | None |
| Proland (Yu et al. 2009) | A graph of bank curves with a stream-function value per bank, plus an axis curve | Terrain mesh | Elevation layer under the river | Velocity from the stream function interpolated between the nearest banks, evaluated per point, no global solve; wave sprites carried by screen-space particles | | |

What they agree on: the river is a spline with width, depth and speed per point; its surface is
not flat; flow follows the spline; the river owns its own surface mesh. Where they differ is the
ground: Unreal carves its own landscape, Horizon edits the terrain in Houdini, everyone else sits on
whatever ground is there.

### What papers add

- **Peytavie et al. 2019, Procedural Riverscapes.** River types after Rosgen (A, B, C, D, E, F, G).
  Cross-sections are unit-area templates scaled per point by discharge over speed (continuity). Bends
  get an asymmetric section (deep on the outside, a shallow bar on the inside), straights a
  symmetric one, braided reaches several channels. The surface is checked to fall monotonically
  along the river; where the bed is steeper than a threshold they level it and insert a cascade with
  a plunge pool. Rapids: turbulence on steep straights; vortices behind rocks.
- **Génevaux et al. 2013, Terrain Generation Using Procedural Models Based on Hydrology.** River
  primitives blended into the terrain: the river's height is its axis height plus a cross profile of
  the distance to the axis, blended with the ground by a compact weight `(1 - d^2/r^2)^k`. Also the
  discharge law `Q = 0.42 A^0.69` (drainage area A, from Dunne and Leopold).
- **Kipfer and Westermann 2006, Realistic and Interactive Simulation of Rivers.** SPH particles
  over terrain with a surface built from them, 3,000 to 20,000 particles at 12 to 68 fps. Shows a
  whole river can be simulated, at a particle budget that would not cover a game river; the
  heightfield route (Chentanez and Müller, step 3c) is what scales.
- **Yu, Neyret, Bruneton and Holzschuch 2009.** The bank stream function (step 3 above): the same
  quantity the fork already solves at bake time.

### What hydraulics adds

Rivers obey a few rules that make the authoring easier and the result believable:

- **Continuity.** Without tributaries the discharge `Q = width x depth x speed` is the same all
  along the river. So narrows are fast, pools are slow, and the author only has to give the flow
  once: set `discharge`, and each point's width and depth decide its speed. (A tributary is a second
  river whose mouth adds to it.)
- **Manning's equation** (uniform open-channel flow): `v = R^(2/3) S^(1/2) / n`, with `R` the
  hydraulic radius (area over wetted perimeter, about the depth for a wide river), `S` the surface
  slope and `n` the roughness (about 0.03 for a clean natural channel, 0.05 for a weedy or stony one,
  0.013 for concrete). With `Q` and the width known it gives the depth for each slope; or with the
  depth known, the speed. Example: 6 m wide, 0.8 m deep, `n = 0.035`: slope 0.2% gives 0.9 m/s
  (Froude 0.3, calm); slope 3% gives 3.6 m/s (Froude 1.3, supercritical). The white water from step
  3d already keys on Froude above 0.8, so steep reaches foam by themselves.
- **Across the channel** (divided-channel method, Chow 1959): with the same slope everywhere across,
  each strip's discharge goes as `d^(5/3)`, so the flow is fastest over the deep middle and slows to
  nothing at the banks. Integrated across, that is the stream function's profile from bank to bank:
  `psi(n) = Q * int_0^n d^(5/3) / int_0^W d^(5/3)`.
- **Leopold hydraulic geometry** (Leopold and Maddock 1953): downstream, width grows as `Q^0.5`, depth
  as `Q^0.4`, speed as `Q^0.1`. Gives sensible defaults when the author only sets the discharge.
- **Slope limits.** Gravel rivers run about 0.1% to 2%; above about 4% to 6% a river becomes steps
  and pools (Rosgen A); where the ground drops more steeply than that, the surface should step: a
  cascade or a fall, as Peytavie and Horizon do.

### Design for the fork

**A `PhysXRiver3D` node built on the parts we have.** The key move, from Waterways: run everything in
the river's own *strip* coordinates. Unroll the river along its arc length `s` and across its width
`n`; the strip is a rectangle. In the strip:

- the **baked flow** is the stream-function solve already in `_bake_flow()`, with the left bank held
  at 0 and the right bank at `Q`, the cross profile from the `d^(5/3)` rule as the start, rocks found
  by raycast as before;
- the **live flow** is the same shallow-water solver (step 3c) on a window of the strip around the
  player; heights are measured from the river's rest surface, which slopes, so the solver itself does
  not need to know about slope (gravity and bed friction balance in the base flow; the solver works
  on the disturbance, exactly as on the flat surface today). Bends add metric terms of order
  `width / radius`, small for any river that is not a hairpin; ignored at first;
- **white water**, flow foam and the two-phase flowed normals read the strip textures through the
  ribbon's UV, so the shader code is shared with `PhysXWaterSurface3D`;
- the **path tracer** sees an ordinary mesh with the water medium (steps 1 to 3a), so bending, depth
  tint, murk and caustics come for free. The surface is real geometry, so a slope or a step is no
  problem for it.

**Surface height.** Each path point's height is snapped to the ground (or taken from the path), then
a running minimum downstream, so it never climbs (Horizon, Peytavie). Where the drop between points
is steeper than `max_slope` the surface steps: a cascade, with a plunge pool and white water at its
foot. Between points the surface follows Manning's slope.

**Authoring.** `Curve3D` points carry `width`, `depth` and optionally `speed`; one `discharge` for the
river; `roughness` (Manning `n`). Two of width, depth and speed decide the third by continuity. Points
are spaced by curvature for the ribbon (Waterways' step count), about 4 flow texels per metre (Valve's
density).

**Buoyancy and physics.** `PhysXBuoyancy3D` today points at one `PhysXWaterSurface3D`. The river
offers the same `sample_height()` and `sample_flow()` (height from the strip, flow from the strip
textures turned back into world space), and buoyancy accepts either body, so floaters drift
downstream, catch on rocks and spin in eddies. The river's CPU copy is the same strip grid.

**Joins.** The river's last point snaps to the lake's or sea's `water_level`; its ribbon fades into
that surface over a short band (Unreal's transition materials do the same); its outflow later feeds
the lake's current as an inflow jet. Tributaries: a river whose mouth lies on another river adds its
discharge downstream.

**Level of detail.** The ribbon is cut into chunks along `s` with visibility ranges; flow textures
are per chunk; the live window and the CPU copy only exist near the player. A 5 km river at 4 texels
per metre and 30 m wide is about 2.4 M texels of baked flow (about 19 MB at RGBA16F), streamed by
chunk.

### The open choice: what does the river do to the ground?

1. **Sit on the ground.** The river raycasts the existing collision for its bed and banks, as the
   seabed and rocks do today. Works on any terrain, mesh or city canal, needs no terrain system; the
   ground must already have a channel, or the water clips into it. Edges where the surface meets the
   ground get the shore fade and foam that lakes already have.
2. **Also build a channel.** As 1, plus the node can generate its own bed and bank mesh with
   collision from the cross-section (trapezoid, or asymmetric at bends after Peytavie), skirted down
   into the ground. Good for flat ground, blockouts and city canals.
3. **Carve the terrain.** Unreal's way: the river writes its channel into a terrain heightmap. Godot
   has no terrain in core; it would need an adapter per terrain addon (Terrain3D, HTerrain) or an
   exported height image to import. Most work, and the one an open world wants long term.

Recommendation: 1 and 2 now (2 as an option on the same node); 3 later as an adapter, since its
input is the same cross-section that 2 builds.

### Plan

1. `PhysXRiver3D`: path, per-point width/depth/speed, discharge, roughness; surface by running
   minimum and Manning; ribbon mesh with strip UVs; shared water material (path traced).
2. Baked flow in the strip: `d^(5/3)` cross profile, stream-function solve round rocks; flowed
   normals and foam.
3. Cascades where the drop is too steep; white water from Froude at their foot.
4. Buoyancy reads rivers; `sample_height()` / `sample_flow()` on the river.
5. Live flow window in the strip (solver reused); joins to a lake or the sea.
6. Option: the generated channel (choice 2). Later: terrain carving adapter (choice 3).

## Step 4a as built: the river node (9 Nov)

`PhysXRiver3D` (a `Path3D`): curve from source to mouth, `widths` and optional `depths` per curve
point, one `discharge`, Manning `roughness`, `max_slope`, `snap_to_ground`.

- **Ground.** With `snap_to_ground` the river raycasts the static ground once per cross-section
  sample (every `step_length` along, `cross_segments` across), the same way the ocean measures its
  seabed. It sits on whatever ground is there: terrain, a mesh, a city canal.
- **Surface.** Where no depth is given, the surface is the height at which the measured
  cross-section carries the discharge: Manning's equation over the divided channel,
  `Q = sum(d^(5/3) dn) S^(1/2) / n`, solved by bisection per section. `S` is the bed slope averaged
  over about 10 m, leaving out steps steeper than `max_slope`; counting a fall in the average
  drained the water either side of it to a film. Then a running minimum downstream, so it never
  climbs, and drops steeper than `max_slope` are flagged as cascades: the ribbon itself becomes the
  falling sheet.
- **Flow.** Continuity across: each sample carries `Q d^(5/3) / sum(d^(5/3) dn)`, so the speed is
  `Q d^(2/3) / sum(...)`: fastest over the deep middle, zero at the waterline, faster in narrows. In
  the bench (6 m3/s, parabolic channel 6 m wide, 0.5% slope) that is about 1.8 m/s mean; floating
  boxes drift downstream along the core.
- **White water.** Froude number from the mean speed and mean depth,
  `smoothstep(0.8, 1.6, Fr)` as in step 3d, and 1 at every cascade; carried downstream, fading as
  `exp(-ds / (v persistence))`, so the foam trails 10 to 20 m below the fall. Across, it gathers in
  the fast core; at a cascade it spans the river.
- **Mesh and shader.** One ribbon, built on the CPU: UV = (arc length, distance across), UV2 = flow
  (m/s), COLOR = depth, foam, fade past the banks. All three reach the path tracer's hit shader, so
  the river needs no textures and is not affected by the displaced-shader issue. The shader runs
  two-phase flowed ripples (value-noise slopes, three octaves, blended as surface gradients and
  renormalised) that get rougher with speed, and the same flowed foam lace as the ocean. Under path
  tracing it writes the same water medium as `PhysXWaterSurface3D` (IOR 1.33, absorption,
  scattering), a little murkier by default.
- **Buoyancy.** `PhysXBuoyancy3D` accepts a river as its water: height and flow come from
  `sample_height()` / `sample_flow()`, which find the section from the curve's closest offset and
  interpolate across.

Not yet: the stream-function solve round rocks inside the river (a rock now only makes a dry patch
in the cross-section), the live window, joins to lakes and the sea, the optional channel mesh, and
carving terrain.

## Step 4b as built: the river as a carve brush (9 Nov)

Paulo's choice (18:28): ground shaping goes through a Berlenga deformation layer (terrain note,
section A+) that keeps the uncarved heights, stacks brushes and writes to Terrain3D (by name) or a
mesh ground. The river is its first brush; it never edits terrain itself.

- `carve` on: the channel floor is `carve_depth` under the uncarved ground at the centre, with a
  running minimum downstream (Horizon's "it cuts the hill"). The section is a trapezoid, the floor
  40% of the width, banks smoothstepped up to the ground; past the banks the brush rises at
  `carve_bank_slope` and fades over `carve_falloff` (Génevaux et al.'s compact blend weight, here a
  smoothstep). At bends the floor shifts towards the outer bank by `curvature x width^2 / 4`, at most
  a quarter of the half width (Peytavie et al.'s asymmetric section for type C reaches); curvature is
  averaged over about 6 m.
- Brushes: one per 64 m world tile, `rect`, `cell_size`, `size`, `heights`, `mask`, `mode = "lower"`
  (the ground goes down to the height, blended by the mask, never up), re-sent on `carve_changed`.
- `base_height_source`: a node answering `base_height_at(world_xz)` with the uncarved ground. Without
  it the river would measure its own carved channel on the next rebuild and cut deeper each time.
- The water uses the carved profile for its Manning depth, so its surface and flow match the channel
  the deformer will leave. In the bench (flat valley floor, `--carve`) the bench script plays the
  deformer: it lowers its mesh ground to the brushes and rebuilds the collision.

## Step 4c: flow round rocks (9 Nov)

Until now each cross-section shared the discharge out by itself (`d^(5/3)`), so a rock only made a
dry patch: the water beside it ran straight on, and nothing foamed at it.

**What others do.** Waterways (Godot 3) bakes a flow map round obstacles from a distance field
turned 90 degrees, plus a "pressure" pass for narrows and a foam pass. Proland (Yu et al. 2009)
interpolates a stream function between the banks. Peytavie et al. 2019 put vortices behind rocks;
Horizon Forbidden West places baked Houdini flipbooks for standing waves and eddies round rocks.
Flood models (LISFLOOD-FP, Bates and De Roo 2000; Hunter et al. 2005) drop inertia from the shallow
water equations where friction dominates, which is the river's normal state: the *diffusive wave*.

**Built: a diffusive-wave stream function in the river's strip.** With friction in charge, the unit
discharge follows the surface gradient, `q = -K grad(eta)`, `K = d^(5/3) / (n sqrt(S))` (Manning).
Continuity makes `q` the curl of a stream function `psi`; that `q / K` is a gradient gives
`div(grad(psi) / K) = 0`. This is the ocean's flow bake (step 3, weight `1 / d`) with Manning's
weight `1 / d^(5/3)` instead, and the difference matters: in a straight reach its solution is
exactly the divided channel's `d^(5/3)` profile (fast middle, still banks), where the `1 / d`
weight would flatten the speed across the river. Round a rock the same equation parts the water,
speeds it up past the rock's sides and slows it in front and behind.

- Solved on the ribbon's own grid (`step_length` along, `cross_segments` across) in strip
  coordinates, with the bend's metric `h = 1 - curvature n`: along-faces weigh `1 / (h K ds^2)`,
  across-faces `h / (K dn^2)`. `psi` is 0 on the right bank and the discharge on the left; both
  ends keep their own section's profile; a rock is an island whose single `psi` is chosen so no
  net flow goes round it (as the ocean bake). SOR from the section profiles, so a river with no
  rocks needs no iterations at all.
- Velocity: along `= dpsi/dn / d`, across `= -dpsi/ds / (h d)`. The mesh's UV2 and
  `sample_flow()` now carry both, so ripples, foam and floating bodies swing round rocks.
- White water per sample instead of per section: the local Froude number, every cascade, and the
  water touching a rock (its upstream pillow and the shear lines past its sides, more the faster
  it runs). It is carried downstream along the local flow and fades at the mean current's pace,
  so the two trails from each rock close in behind it, as on a real river.
- Rocks are found by the ground rays. A carving river measures the uncarved terrain (which has no
  rocks), so `obstacle_collision_mask` adds rays against rocks on their own physics layers.

**Not in it.** The diffusive wave has no inertia, so no eddies shed behind a rock, no standing
wave over a submerged boulder and no hydraulic jump. Those need the shallow water equations with
their advection term: the live window (next).

## Step 4d: the live window on a river (9 Nov)

The design above put the live flow in the river's strip coordinates. Built instead on a world
square, because the solver, its textures, readback, foam and body coupling already exist for
`PhysXWaterSurface3D` (step 3c) and work unchanged:

- **The same solver.** `PhysXRiver3D` owns a `WaterSolver` (Chentanez and Müller 2010's
  heightfield shallow water, water_ripple.glsl) on a square of `live_domain_size` (48 m) and
  `live_grid_resolution` (192) round the point of the river the camera looks at, or round
  `live_follow`. Its smallest ocean layer runs with zero amplitude (a river has no wind sea).
- **Fed from the river.** Each cell's still depth is the river's depth there (cells off the
  river are walls); the baked face fluxes are differences of the river's stream function (step
  4c) at cell corners, so the baked flow enters the live solve divergence-free and, left alone,
  stays put. The river's psi grows towards its left bank, the ocean's the other way, so it goes in
  negated. Moving a quarter of the square re-centres it and restarts it from the baked flow.
- **On a sloping surface.** The solver carries only the disturbance on the river's own surface:
  gravity and bed friction balance in the baked flow, so the live part needs neither. What it
  adds by itself is the velocity head, `v^2 / 2g`, that Manning's normal depth leaves out: a
  tilt of 10 to 25 cm across the window where the river speeds up. Kept, that would step the
  surface at the window's edge and slide with it, so the window's mean plane (least squares over
  its wet cells, refitted at each readback) is taken out and only local motion stays.
- **What it gives.** Wall friction along rocks separates the flow into shear layers that roll
  up: behind each rock a recirculation bubble, then within 10 to 20 s a meandering wake (the start
  of a von Kármán street), drawn by the live flow foam (`flow_foam`, 0.25 by default on a river,
  since a river runs fast everywhere). The shader reads the live height (vertex rise and per-pixel
  slope), the total velocity (ripples and foam ride it) and the live foam; `sample_height()` and
  `sample_flow()` add the read-back live parts, so floaters swirl in the eddies, and floating
  bodies push the live water as on the sea.
- **Limits.** A river's source or mouth inside the window has no flux in or out there (water
  piles at the end); joins to lakes and the sea come next and give the mouth somewhere to go.
  Past the square's edge the baked flow carries on.

## Step 4e: joins to lakes, the sea and other rivers (9 Nov)

**What others do.** Unreal's water bodies are meant to connect: a river's last spline point sits
on the lake or ocean, and "River to Lake" / "River to Ocean" transition materials blend the
river's surface into the other body's over the overlap; all bodies share one water mesh. Crest
joins lakes with a river by height inputs over a global sea. Hydraulics adds three things:

- **Level pool / backwater.** A river can't run below the water it flows into: near the mouth the
  water ponds back until its own normal depth rises above that level (the M1 backwater curve of
  gradually varied flow, Chow 1959; the level pool is its usual first approximation).
- **The plume.** Outflow into still water is a turbulent jet (Rajaratnam 1976, Turbulent Jets): a
  potential core a few widths long at the mouth speed, then a centreline speed falling as
  `x^(-1/2)` while the half-width grows by about 0.1 per metre, a Gaussian profile across; in
  shallow water bed friction wears it down over about `2h / c_f` (Giger, Dracos and Jirka 1991,
  shallow jets). River plumes at sea add buoyancy (Horner-Devine, Hetland and MacDonald 2015);
  not modelled.
- **Confluences.** Below a junction the discharges add (continuity); Best 1987's confluence zones
  (stagnation at the corner, flow deflection, a separation zone below the side bank, a shear layer
  between the two streams) are inertial, so they belong to the live window.

**Built.**
- `mouth_target` on `PhysXRiver3D`: a `PhysXWaterSurface3D` (lake or sea) or another
  `PhysXRiver3D`. The mouth is the first section over that water whose own surface has come down
  to its level; the river's surface never falls below that level (level pool), and past the mouth
  the ribbon fades out over `mouth_blend` (6 m) into the other water, foam with it.
- Into a lake or the sea: the river registers its mouth (`set_inflow()`: point, heading, width,
  discharge). The water surface bakes each inflow as Rajaratnam's plane jet over its simulated
  square into a plume texture added to its flow: waves and foam ride it, `sample_flow()` includes
  it, so floaters are carried out from the mouth. The live water does not simulate the plume.
- Into another river: the main river adds the tributary's discharge from the join down
  (`get_discharge_at()`), so it runs deeper or faster below it (Manning with the new discharge),
  and its stream function steps by that discharge on the bank the tributary joins from. The
  tributary takes the main river's surface at the join as its level; when the main river is
  rebuilt it re-reads it (only a change over 1 cm wakes it, so the two settle).
- Bench: `docs/bench/river --joins` (a lake basin at the bottom of the valley and a stony creek
  joining below the step), `--view=joins|mouth`. On it the main river carries 6 m3/s down to the
  junction and 8 below it, ponds to the lake level about 2 m before the shore, and its plume still
  runs at about 1.6 m/s 20 m out into the lake.

**Not yet.** A lake's outlet (a river whose source is a lake's shore) works by drawing the river from
there, but the lake does not drain towards it. Lakes have no level budget (inflow does not raise
them).

## Step 4f: waterfalls (9 Nov)

Until now a fall was a cascade: the ribbon draped down the cliff at whatever
slope the ground had. A real fall leaves the lip and drops free.

### What the hydraulics says

- **Brink depth.** At a free overfall the flow passes through critical depth
  a few critical depths upstream, and at the lip the depth is
  `y_b = 0.715 y_c`, with `y_c = (q^2/g)^(1/3)` (Rouse 1936; Chanson,
  *The Hydraulics of Open Channel Flow*). So the surface draws down over about
  `4 y_c` before the lip. The water leaves the lip at `v0 = q / y_b`.
- **The nappe.** Past the lip the water falls freely, so its path is a
  projectile: `x = v0 t`, `y = -g t^2 / 2`. Its thickness thins as it speeds
  up: `t = q / |v|`, `|v| = sqrt(v0^2 + (g t)^2)`.
- **Break-up.** A falling sheet takes in air at its surfaces, spreads by a few
  per cent of the fall, and breaks into clumps and droplets once the
  disturbances reach its core (Ervine and Falvey 1987; Ervine, Falvey and
  Withers 1997). For a nappe the break-up length is about
  `L_b = 6 q^0.32` m, with `q` in m^2/s (Horeni 1956, as used by Castillo
  2006 and Carrillo 2020). Below `L_b` the fall arrives as white streaks,
  not a sheet.
- **Plunge pool.** The jet enters at `v = sqrt(v0^2 + 2 g H)`, carries air
  down, and the pool boils white over a few jet thicknesses to a few metres.
  Spray is thrown up at a good fraction of the impact speed. Mist is the
  finest drops, whose fall speed is a few cm/s (Stokes), carried out by the
  air the fall drags down with it, the "waterfall wind".

### How others do it

- **Games.** Most waterfalls are hand-placed meshes with scrolling textures,
  plus particles at the foot (Unreal Water tutorials, community UE5 setups).
  Horizon Forbidden West's water talk (Malan, SIGGRAPH 2022) leaves
  waterfalls out except for baked 2D impact effects on the pool.
- **Particle fluids.** Bagar, Scherzer and Wimmer (EGSR 2010) render an SPH
  waterfall and class each particle as water or foam by its Weber number
  `We = rho v^2 l / sigma`. That is too costly for a river system, but it
  confirms the idea that speed decides whiteness.

### Design for the fork

1. Find falls in the river: a run of cascade sections that drops more than
   `fall_min_height` (default 1.5 m), and only where the free jet stays clear
   of the ground (a steep chute stays a cascade).
2. Find the lip by bisecting ground raycasts between the last high section
   and the next one. Draw the surface down to `0.715 y_c` over `4 y_c`.
3. Build a curtain mesh, a thin slab with two faces `q/|v|` apart, so the
   path tracer sees a real sheet of water. One column per wet cross sample
   follows the projectile from that sample's own `q`. UV carries the travel
   time, so the streaks move with the water and stretch as it speeds up.
   Aeration grows to white over `L_b`, and past it the sheet breaks up
   (alpha holes from noise).
4. Hide the ribbon under the jet. White water starts where the jet lands.
5. Add spray (GPUParticles3D, launched from the impact line at a share of the
   impact speed) and optional mist (a PhysXFlowEmitter3D at the foot, fed
   into the scene's PhysXFlow3D, so it is traced under path tracing). Both
   scale with the fall's power `rho g Q H`.
6. `get_waterfalls()` reports each fall: lip, height, impact point and speed,
   and break-up length.

### As built

`fall_min_height`, `fall_spray`, `fall_mist`, `fall_material`, `get_waterfalls()`.
Bench: `docs/bench/river --falls` (views `fall`, `fallfront`), a 6 m cliff with
6 m^3/s on a 5 m river. It reports q = 1.2 m^2/s, lip speed 3.2 m/s,
impact 10.6 m/s, throw 3.3 m and break-up length 6.4 m, so this sheet arrives
just whole. Under path tracing the sheet refracts and keeps the raster streaks
at 100% crop. Mist needs a build with NVIDIA Flow and a PhysXFlow3D in the
scene, so it is not shown in the cloud shots. Limits: the lip is taken as
level across the river, each column's jet is independent (no contraction of
the sheet), and the live window does not see the fall.

**Raster lighting (11 Nov).** The raster sheet and the river's white water
were drawn unshaded with a fixed light direction, so a cascade or a fall in a
shaded valley glowed flat white (pixels about 194 on a dark hillside) while the
path tracer lit it properly. Foam is a rough diffuse scatterer, so both now
take the scene's lights, shadows and sky: the fall sheet is a lit material,
and the river keeps its open-water look (own colour, sky and sun reflections)
as EMISSION while its white water goes to a lit ALBEDO. The reflection term is
linear in the colour, so the split is exact and open water is unchanged.
PhysXWaterSurface3D's raster foam (whitecaps, shore foam, the rim) and wet
sand take the same split: open water stays as it was, foam and wet sand are lit.
In the water bench with the sun turned down (`--sun-energy=0.1`) the surf no
longer glows brighter than the sand beside it; in full sun the frame barely
changes.

**Open water's body light (11 Nov).** The open water's own colour (deep and
shallow tint) was still emission at a fixed brightness, so with the sky clock
the sea glowed blue at dusk and at night. It is now that colour times the light
a level white diffuse surface would return under the sun and the baked sky
(irradiance over pi): the sun from the light the reflections already track, the
sky's irradiance summed from the same small panorama, cos-weighted. With the
reflections off (no baked sky), the colour is drawn as set, as before.

## Step 5a: ocean wave cascades and the TMA spectrum (9 Nov)

### Problem

The ocean was one FFT tile (`ocean_domain_size`, 40 m by default). A tile holds
no wave longer than itself, and its longest waves repeat visibly. A strong wind
over open water should raise long, tall swell. At 14 m/s a fully developed sea
peaks near 165 m wavelength and has `Hs = 0.22 U^2 / g`, about 4.4 m
(Pierson-Moskowitz). The tile gave 1.1 m.

### How others do it

- **Several tiles of growing size, each with its own band of the spectrum.**
  Unity HDRP Water has three bands: swell, agitation and ripples. Crest sums
  wave cascades per LOD. Sea of Thieves (SIGGRAPH 2018) and the Godot FFT
  ocean write-ups by Jump Trajectory and others use 3 to 4 cascades, cutting
  each tile's lowest few modes and handing them to the next, larger tile. That
  hides the repeat, because no tile's own fundamental shows.
- **Spectrum in finite depth: TMA** (Bouws et al. 1985). JONSWAP times the
  Kitaigorodskii depth factor `Phi(w_h)`, `w_h = w sqrt(d/g)`. Horvath
  ("Empirical directional wave spectra for computer graphics", DigiPro 2015)
  gives the piecewise form used here, and recommends TMA as the base spectrum
  for shallow seas.

### As built

- `wave_cascades` (1 to 4, default 1, unchanged) and `wave_cascade_ratio`
  (default 6): cascade `i` is a tile `ocean_domain_size * ratio^i`. Each cascade
  keeps waves shorter than a quarter of its tile (`k >= 8 pi / L_i`) and hands
  longer ones to the next. For N >= 32 and ratio <= 8, the next tile's Nyquist
  limit stays above the split.
- Each extra cascade is an ocean-only `WaterSolver` (a resting 8x8 ripple grid)
  with a `k_min` / `k_max` band in the spectrum init. Its height, displacement,
  derivative and foam textures are summed in the surface shader (foam takes the
  most of any), and its readbacks are summed in `sample_height()` (the choppy
  displacement inversion included) and `sample_vertical_speed()`.
- The spectrum init multiplies by TMA's `Phi`. Shallow `depth` (3 m by default)
  now takes energy out of waves longer than about 7 s. For open water, set
  `depth` to the real depth.
- Bench: `docs/bench/water_surface --view=sea` prints `Hs` from 40 s of
  `sample_height()` at one point. At 14 m/s and depth 60 m: 1 cascade 1.09 m,
  3 cascades 3.55 m (fetch-limited, near the shallows), against 4.4 m for a
  fully developed sea.
- Limits: shore foam and swash still see cascade 0 only (the breaking-waves
  step will use all of them); caustics are from cascade 0; whitecaps are per
  cascade, not from the summed Jacobian.

## Step 5b: breaking shore waves (9 Nov)

### What the sea had

The FFT ocean fades out in the shallows (`shallow_fade_depth`), and the shore
had swash, wet sand and shore foam driven by the ocean's height at the
waterline. No wave turned toward the beach, grew, or broke.

### How others do it

- **Horizon Forbidden West** (Malan, SIGGRAPH 2022): artists draw shape, guide
  and animation curves per beach. A Coons patch interpolates the wavefronts,
  and one hand-animated breaking cross-section (a 2D texture, rising at 0.27,
  steepening at 0.4, curling into foam at 0.5) is played along them. It looks
  superb, but it is authored per beach.
- **Procedural shore waves** (Sea of Thieves, Crest, Unreal community tools):
  a distance field to the shore steers Gerstner-like trains toward it, with
  heights shaped by depth and foam where they break.
- **Physics.** Linear wave theory gives everything needed:
  - Dispersion `w^2 = g k tanh(k h)`, using the explicit inverse of Fenton and McKee 1990.
  - Ray theory: the phase obeys the eikonal `|grad S| = k(h)`, so crests turn to follow the depth contours.
  - Shoaling from energy flux: `H = H0 sqrt(cg0 / cg)`.
  - Depth-limited breaking at `H / h = 0.78` (McCowan 1894). Inside the surf zone the height stays near that limit, as a bore.

### As built

- `shore_waves`, `shore_wave_height` (0.8 m), `shore_wave_period` (8 s) and
  `shore_wave_direction` (the wind's by default). There are two trains: the
  second is 1.13 times the period, 0.6 times the height, and 8 degrees round,
  so the waves come in sets.
- A CPU bake over the ripple grid runs whenever the seabed is measured:
  - The phase is solved by fast sweeping (Zhao 2005) from the edges the waves come in through, and dry cells are filled from their wet neighbours.
  - The gradient gives `k` and the direction of travel. The height is the shoaled height, capped at `0.78 h`, and fades out deeper than a quarter of the deep-water wavelength, where the FFT ocean carries the sea.
  - The results go into two RGBA float textures.
- Shader: each train is a trochoid riding `S - w t`. Where `H` reaches the
  breaker limit, the profile is skewed shoreward (`cos(th - a cos th)`, which
  steepens the front), and the crest and a trailing band behind it turn white.
  Heights vary slowly along the crests. Normals use the analytic slope.
  `shore_signal()` (the moving waterline) includes them.
- `sample_height()` and `sample_vertical_speed()` include them, at the resting
  point, without the horizontal sway.
- Bench: `docs/bench/water_surface --view=surf --node=shore_waves:true`.
  `--profile` prints the surface along the beach: troughs of -0.6 m over about
  2 m of water, crests of +0.2 m over the last half metre, travelling in.
- Limits: there is no plunging curl (the profile only steepens). The GPU
  swash's run-up still reads the FFT ocean, while the visible edge follows
  the shore waves through `shore_signal()`. There is no reflection off steep
  shores, and no wave-current interaction.

### Fronts that cross behind a pier (24 Dec)

A swell that runs along a pier wraps round its end from both sides. The eikonal equation keeps only the front that
arrives first, so the direction of travel flipped from one cell to the next where the two met: a hard line down the lee,
with the reflections cut along it.

Real waves diffract there. Coastal models that carry rays rather than waves put that back by smoothing the wave field
over a fraction of a wavelength: Holthuijsen, Herman and Booij, [Phase-decoupled refraction-diffraction for spectral wave
models](https://repository.tudelft.nl/record/uuid:20b470ad-388c-47fa-9d5f-fcfe34b47369) (2003), used by
[SWAN](https://swanmodel.sourceforge.io/online_doc/swantech/node29.html).

The first try did that to the phase, one implicit diffusion step along each axis, skipped beside land. It made a new fault:
the grid column touching the pier's end stayed as it was and the next one was smoothed in full, which left a crease beside
the pier. The surface folded there and drew a white thread that stood still in deep water. Per layout, neighbouring cells
whose direction of travel differs by more than half of k (sheet 160 x 160 over 120 x 44 m, 7.5 s waves):

| Layout | Ray theory alone | Diffusion step | Rounded fronts |
|---|---|---|---|
| Pier along the waves | 17 | 86 | 0 |
| Breakwater across them | 1 | 81 | 0 |
| Open beach | 0 | 0 | 0 |

`_shore_round_fronts()` instead gives the eikonal equation a little viscosity, |grad phase|^2 - v laplacian(phase) = k^2,
which rounds fronts into each other and leaves a straight wave climbing by k. With phase = -v ln(psi) (Hopf and Cole) it
is the linear screened Poisson equation v^2 laplacian(psi) = k^2 psi: Gurumoorthy, Peter, Guan and Rangarajan, [A fast
eikonal equation solver using the Schrodinger wave equation](https://arxiv.org/abs/1403.1937) (2014), and for distances
Belyaev and Fayolle, [Accuracy improvements for convolutional and differential distance function
approximations](https://arxiv.org/abs/2412.09200) (2024). psi runs out of a float's range a few wavelengths in, so each
cell is solved relative to its own phase, in the eikonal's own sweep order. Where a neighbour is land the wave runs on as
it goes there. Two rounds from ray theory's answer move the phase by up to 0.07 radians (1% of a wave) on this grid. With
cells of 8 to 12 m the last few before the waterline move by about 2 radians: k times the cell passes 2 there, too coarse
for either answer.

The sweeps before it took the mean of a cell's two sides for both. On a grid of 0.75 x 0.28 m cells that made waves along
x 47% too long, and as much too fast. They now take each side as it is.

The bake takes 14 ms before and 18 ms after on a busy cloud core (160 x 160 cells), with its two wave trains on two
threads. A tide or a new seabed baked it twice over; it does so once now, so those got cheaper.

Not modelled: the lower waves right in the lee of a wide obstacle, and the crossing pattern where two fronts of equal
height pass through each other.

### The living waterline (9 Nov)

Paulo asked for a waterline that is not a ruler-straight line. What each
water already had, and what this step adds:

- **Sea and lakes** already break the line: `shore_signal()` moves it with the
  waves (now including the shore waves), swash runs up and back, the wet sand
  band darkens behind it, and the shore foam lace is broken by noise lobes.
- **Rivers** had none of that: the edge was where the flat surface met the
  bank. The river shader now:
  - laps the edge with noise that rides the flow phases (`edge_lap_height`,
    `edge_lap_scale`), plus a slow breathing term, so the line creeps up and
    back along the bank;
  - adds a static relief (`edge_relief`, three octaves) for small stones and
    hollows, so the line is ragged even where the bank is steep;
  - draws a thin foam band in the last few centimetres (`edge_foam`).
- These are shading effects on the depth the river already stores, so they
  cost a few noise lookups per pixel and work the same raster and path traced.

## Step 5c: run-up and curling breakers (9 Nov)

### Run-up

The swash used to read only the FFT ocean, so the breaking shore waves reached
the waterline but the film on the sand ignored them. It now adds the shore
waves' surface rise at the waterline (the same phases, heights and clock as
the material), and caps the reach with the empirical 2% run-up of Stockdon et
al. (2006):

`R2 = 1.1 (0.35 b sqrt(H0 L0) + 0.5 sqrt(H0 L0 (0.563 b^2 + 0.004)))`

with the deep-water height H0, wavelength L0 = g T^2 / 2 pi and the local
beach slope b. For 0.8 m, 8 s swell on a 1:11 beach that is about 0.6 m
vertical, roughly 7 m up the sand.

### Curling breakers: how others do it

- **Fournier and Reeves (1986)**: particle orbits that tilt and flatten in
  shallow water, plus a phase term that speeds up the top of the orbit, so the
  crest overtakes the face and overhangs.
- **Horizon Forbidden West (Malan, SIGGRAPH 2022)**: one hand-animated breaking
  cross-section stored in a texture (rows are frames: rising at 0.27,
  steepening at 0.4, curling into foam at 0.5) and played along authored
  wavefronts on a finely tessellated strip. Overhangs come straight from the
  displacement.
- **Thurey et al. (2007)**: steep fronts of a shallow-water solver are tracked
  as lines that spawn particle sheets for the falling lip, then drops and foam.
- **Which breakers plunge**: the surf similarity (Iribarren) number
  `xi = tan b / sqrt(H0 / L0)` (Battjes 1974): spilling below about 0.5,
  plunging from 0.5 to 3.3, surging above.

### As built

A procedural cross-section in the spirit of Malan's, driven by physics instead
of authored curves:
- The bake stores, per cell and train, how far the wave is through breaking
  (its unbroken shoaled height over the breaker height 0.78 h: 1 at the break
  point, rising shoreward) and the surf similarity number from the local
  slope.
- As a wave breaks its crest sharpens and its trough flattens, as in cnoidal
  waves: `((1 + cos) / 2)^q` with q from 1 to 2.5, kept zero-mean.
- On plunging beaches the crest is thrown shoreward by up to 0.7 / k (a
  fraction of the wavelength) over the steepening face, so the surface folds
  over; then the lip falls by up to 1.6 times the amplitude onto the water
  ahead and turns white, over one stage of breaking, and the wave runs on as a
  bore.
- Normals come from differences of the full displacement, so the underside of
  the lip faces down. The raster pass draws both sides of the surface inside
  the plunge; the path tracer sees the folded geometry as it is (the folded
  layer's winding is reversed, which is the right way round for the water
  under the lip).
- `shore_wave_curl` scales it; `mesh_detail` (1-4) refines the mesh. The fold
  needs cells of about a tenth of the wave height: 0.1 m cells for a 1 m
  breaker.
- A profile check of the cross-section through one period (0.8 m, 8 s swell,
  1:11 beach) shows the crest overtaking the face and the lip hooking down for
  about a second before the bore.

Limits: no air tube is resolved in the raster pass (the water is drawn without
depth, so the lip and face blend), no spray sheet from the lip (both added in
Step 5e, which replaced this fold with separate lip geometry), and the stage is a
function of depth, so every crest plunges at the same place along a ray.

Path tracing check: the first build drew fans of long triangles over the surf
under path tracing only. The lip and drop weights were written as
`exp(-pow(x, 2.0))`, and GLSL leaves `pow` undefined for a negative base: on
lavapipe it gives NaN for half of every period, which raster drops silently
and the BLAS built from the captured vertices turns into fans. They are now
`exp(-x * x)`. Raster and path traced frames of the curl view then match (100%
crop), and the whitecaps at sea land in the same places under both.

## Step 5d: whitecaps across cascades, and a performance pass (9 Nov)

### Whitecaps where the cascades add up

Each cascade's foam pass sees only its own band, so the chop riding a long
swell crest, where the waves really break, never folded in any one of them.
The material now also takes the Jacobian of the summed displacement
(Tessendorf's folding test on all cascades together) and whitens the crests
where it drops below `foam_threshold`. The persistent foam stays per cascade
(the cascades' tiles differ, so one persistent map cannot follow all of them).
At 14 m/s with three cascades the whitecap cover in the bench's sea view went
from 0.01% to 0.18% of the water. (Monahan's fit gives about 3% at that wind;
`foam_threshold` raises it.)

Shore foam, swash and caustics still read cascade 0 only, on purpose: near the
shore the long swell is carried by the shore waves (adding the long FFT
cascades as well would count it twice), and caustics come from the curvature
of the short waves.

### Performance pass

Measured in the cloud (software Vulkan, so GPU numbers are only relative), bench
`docs/bench/water_surface --view=beach --perf --node=wave_cascades:3
--node=shore_waves:true`, with `--gpu-profile` (the water passes are now
labelled: Water ripples, FFT ocean, blits, foam, shore foam, swash, caustics).

- CPU: the node's physics tick takes 0.22 ms with three cascades and shore
  waves; `sample_height()` costs 1.2-1.3 us a call. The shore wave bake runs
  once per seabed measure.
- GPU, share of the frame: the water material's transparent pass is the
  largest (about 90 ms of 244 ms in software), then the FFT (three cascades,
  three times one), then the ripple grid.
- Done: the fragment reads the cascades' derivatives and displacement once
  and shares them between the normal and the foam (they were read twice for
  the whitecaps), and skips the shore waves' extra normal samples where no
  shore wave reaches. The transparent pass went from 91 ms to 69 ms (-25%).
- Fixed: with `step_mode` per frame, the swash never got the shore waves'
  clock.
- Not done: running the larger cascades on 64x64 grids would quarter their FFT
  work, but their shortest waves (a quarter of the first tile) would get only
  2.7 samples per wavelength and lose about 30% of their height in the
  interpolation. On a real GPU three 128x128 FFTs cost a fraction of a
  millisecond, so the quality stays.
- For the PC: `--gpu-profile` on the RTX 4090 for real timings, with
  `mesh_detail` 1 and 3, raster and path traced (the BLAS refit grows with the
  mesh).

## Step 5e: plunging lips and spray (10 Nov)

### Why a rebuild

Step 5c folded the surface itself: the crest was pushed shoreward over the
face. A heightfield mesh can only fold as finely as its cells, so the lip was
a smear at `mesh_detail` 1 and needed 0.1 m cells (detail 3 to 4) to read,
with no air tube and no spray.

### How others do it

- **Thurey, Muller-Fischer, Schirm and Gross (2007)**: find the steep fronts of
  the heightfield as lines, and at each point along them emit a thin sheet
  (cross-sections joined into a ribbon) that follows a ballistic path off the
  crest and lands on the water ahead. The surface stays a heightfield; the lip
  is separate geometry.
- **Ihmsen, Akinci, Akinci and Teschner (2012)**: spray is born where three
  potentials meet: kinetic energy, wave-crest curvature (thin, fast edges)
  and trapped air (impacts). Each is clamped to a range,
  `phi(I) = (min(I, max) - min(I, min)) / (max - min)`, and the product
  sets the droplet rate.
- **Mead and Black (2001)**: the tubes measured at surf breaks are about twice
  as long as they are high when fully curled. That bounds the throw.
- Houdini's FLIP whitewater and Unreal's Water plugin both split it the same
  way: a surface, plus particles where the surface would have to break.

### As built

- Crest lines: marching squares over the ripple grid at the phase where each
  train's crest sits. Each piece runs the same way along its crest.
- Every 0.2 m along a crest line, a cross-section ring of 18 vertices: an outer
  sheet and an inner sheet 9 points along a ballistic path, closed into a tube
  of water. The throw is `w min(0.5 / k, 2 Hc)`, the drop the water height at
  the landing point, so the flight time is `sqrt(2 drop / g)` and the jet
  speed the throw over it. The lip grows over the first 45% of breaking and
  sinks into the bore it lands in.
- The material's face is warped into a bore-like front (the crest at the front
  of the period, the front width `3 amp k / 2 pi` of it), so the lip leaves a
  steep face, and the lip rides 3 cm clear of that face so the two water
  surfaces never cross.
- Spray: the kinetic, crest and trapped-air potentials from Ihmsen, 60 and 220
  droplets per second per metre at the lip edge and the landing, drawn by one
  GPUParticles3D with up to 512 emission points (systematic resampling by
  rate). `shore_spray` and `shore_spray_amount` control it.
- The lip is the built-in water shader compiled with `BREAKER_LIP`: the same
  colours, foam and path traced water medium, white toward the edge.
  `get_breaker_stats()` returns crest points, vertices, triangles, spray rate
  and CPU time.

### Cost

Cloud CPU, lavapipe, the `--view=lip` bench:

| Setting | Frame | Lips CPU |
| --- | --- | --- |
| `mesh_detail` 1 | 175 ms | none |
| `mesh_detail` 1 + lips | 191 ms | 2.4 to 3.9 ms (about 1,100 crest points, 20k vertices) |
| `mesh_detail` 2 | 201 ms | none |
| `mesh_detail` 3 | 230 ms | none |

Lips with the coarse mesh cost less than either finer mesh and show the tube,
which the finer meshes never did. GPU numbers wait for the desktop.

### Path tracing check

The first lips drew dark squares under path tracing only. A front/back face
debug view showed them as back-face hits: where the lip thinned towards
nothing at its ends, the inner sheet met the outer one and a ray picked either.
The sheet now keeps at least 2 cm, which removed them. While chasing it the lip
also lost its alpha test (an alpha-tested material is cut again in the
any-hit pass, which does not see the lip's varyings), got tangents, a
rebuilt (not refitted) BLAS since its topology changes every tick, and
per-triangle winding checked against its normals.

Limits: the lip is one sheet per crest line (no splash-up jet after it
lands) and spray droplets are lit spheres without motion blur.

### Lip build on worker threads (10 Nov)

The audit proposed moving the ring build to a compute pass. Profiling it
first (lavapipe cloud, 4 cores, `--view=lip`, about 1,100 crest points and
20k vertices) showed where the tick went: about 2.2 ms building rings, 1 ms
in the marching squares that find the crest lines, and 0.6 to 1 ms in the
mesh upload. Each ring reads the surface height twice (`sample_height`:
ripple readback, every ocean cascade with its choppy inversion and flow
phases, wakes, shore waves). A compute port would have to duplicate all of
that in GLSL and keep it in step with the CPU path the buoyancy and the
material share, or read the mesh back, so it was not taken.

Instead the marching pass now only lists the live crest pieces and their
slots in the mesh arrays (a prefix sum of their ring and index counts), and
each piece builds its rings straight into its slot on the WorkerThreadPool.
The spray emitters are joined in piece order after. Height samples read the
node's height once on the main thread (`_sample_height_at`), so workers
never touch the scene tree. The output is bit-identical: hashes of the
vertices, normals, tangents, colours, indices and spray totals match the
single-thread build tick for tick.

| Build | Lips CPU per tick (mean) |
|---|---|
| Before (one thread) | 4.6 ms |
| Worker threads | 3.0 to 3.3 ms |

The ring build alone goes from about 2.4 ms to 0.6 to 1.2 ms on 4 cores
that lavapipe also uses; a desktop CPU with more free cores gains more.
What is left is the marching squares and the mesh upload.

### Each wave breaks at its own place (10 Nov)

**Before.** Each shore train was one regular wave: every crest had the same
height, so it shoaled the same way and broke where it reached 0.78 of the
depth. Along any line toward the beach every crest plunged at the same spot.
Only the beat between the two trains varied the surf.

**Published methods.** A real sea's individual wave heights follow a Rayleigh
distribution (Longuet-Higgins 1952), and they come in groups, because a narrow
spectrum is a carrier wave under a slowly varying envelope (Longuet-Higgins
1984). The random-wave surf models are built on that:

- Battjes and Janssen (1978) take the fraction of waves already broken at
  each depth from a Rayleigh distribution clipped at the breaker height.
- Thornton and Guza (1983) weight the Rayleigh distribution by the chance
  that each wave breaks, which matches field data.
- Wave-by-wave models (Mase and Iwagaki 1982) carry each wave on its own and
  break it where its own height reaches the breaker index.

That last approach is the one that fits here, because the surface is drawn
crest by crest.

**What the fork does now.**

- Each train's crests carry a height factor *r* from the envelope of five
  close frequencies around the carrier (spread 0.15 cycles per wave), taken
  as a function of the wave count `theta / 2 pi`. That count travels with the
  crests, so a wave keeps its own height all the way in.
- The envelope's mean square is 1. The individual heights are therefore
  Rayleigh, with `shore_wave_height` as their rms, so the wave energy is the
  same as before. They come in sets: about five bigger-than-rms waves every twelve or so (checked over 20,000 waves: mean r 0.90, 90th percentile 1.51, both as Rayleigh).
- The bake is unchanged. A wave of *r* times the baked height shoals to *r*
  times its unbroken height, so its stage (how far past breaking it is) is
  *r* times the baked stage. Once broken, it is held at the breaker height,
  as Thornton and Guza's saturated surf zone does.
- A bigger wave is steeper offshore, so its surf similarity number is
  divided by sqrt(*r*): big sets spill on the outer bars, and small waves run
  in and plunge closer to the sand.
- The material, `sample_height` (so buoyancy follows) and the lips all
  apply the same function.
- `shore_wave_groups` blends to regular waves. At 0 the surf is the same as
  before.

The run-up is left as it was. At the waterline every wave is already held at
the breaker height, and the swash already runs the crests above the usual
ones further up.

## The camera under water: research (9 Nov)

### What the fork has today

- **Path tracing:** the water is a real medium (refraction, Beer-Lambert, scattering, total internal
  reflection in the dielectric lobe), but raygen starts every camera ray outside any medium. A camera
  under the surface traces its first segment as if in air, then treats the underside as the way
  *into* the water: no fog between the eye and the first surface, and the world above comes out
  dark (absorbed on a path that never happened). A ray that misses everything inside clear water
  is not absorbed either.
- **Raster:** the PhysX water shader is unshaded and alpha blended. From below it draws the
  underside with the same tint as the top. Nothing fogs what is under the water, and the image does
  not split where the surface crosses the lens.

### How others do it

- **Crest (Unity, MIT, code read).** `UnderwaterRenderer` draws the water surface into a mask
  (front faces above, back faces below) plus a horizon line from the camera's far plane against the
  sea level, so each pixel knows if it is under water. A full screen pass fogs those pixels:
  `lerp(scene, scatter_colour, 1 - exp(-density * distance))` with a density per channel; the scatter
  colour comes from the sun and ambient light at the camera's depth. The surface seen from below is
  shaded by the ocean shader itself: Fresnel worked out on the air side through Snell's law, so it
  reaches 1 past the critical angle (total internal reflection), and the reflected part is the
  scatter colour. A meniscus darkens three pixels each side of the mask's edge across the lens.
- **Unity HDRP water.** A full screen pass with an absorption distance and a scattering colour; if
  volumetric fog is on the water goes into the volumetric buffer and gets light shafts from shadows.
  The water line across the lens is drawn from a per pixel "is underwater" buffer that custom passes
  can read. Docs do not mention total internal reflection.
- **Unreal Water.** Each water body has an underwater post process material, switched on when the
  camera is inside the body (the water height under the camera). It fogs with the Single Layer Water
  material's absorption and scattering. Splitting the image at the water line is left to the
  material.
- **Godot add-ons (code read).** tessarakkt's godot4-oceanfft checks the camera against the wave
  height and swaps in a volumetric fog (one grey density, so no colour shift with distance) and a
  full screen tint; no water line. Boujie Water Shader uses a FogVolume. Ben K's waterline shader
  (0BSD) is a full screen quad that compares each pixel's near plane point with the water height,
  and for a displaced surface rebuilds the exact triangle under the point, since a bilinear read of
  the height map misses the creases of the mesh.
- **Offline path tracers.** PBRT and Mitsuba make the camera's medium a scene setting. Cycles
  finds it: before the camera rays it casts a probe ray and keeps a volume stack from the faces it
  crosses (front face in, back face out), so a camera that dips into a volume needs no setup.

### Plan

- **Path tracing, Cycles' way.** Each pixel probes straight up from its point on the near plane
  (the same plane raster clips at, so the water line splits the lens in the same place). The first
  medium surface it meets decides: its back face means the pixel starts inside that medium, with
  that surface's extinction and scattering; a front face or nothing means air. Other surfaces (a
  pier, a boat's hull) are passed through. Camera rays then start at the near plane. Misses inside
  clear water are absorbed. One probe a pixel a frame, only with refraction on.
- **Raster, Crest's way, with the path tracer's numbers.** The fog and the underside use the
  water's own `pathtraced_absorption` and `pathtraced_scattering`, so both modes agree:
  - A full screen pass under the water fogs what is behind each pixel: transmittance
    `exp(-sigma_t d)` per channel, plus single scattering of the sun (Henyey-Greenstein phase with the
    water's anisotropy, the sun refracted at the surface) and the sky, each dimmed by the depth it
    crossed, in closed form along the ray. Surfaces under water lose the light the water took on
    the way down.
  - Per pixel near plane test against the displaced surface (the same heights the mesh uses, with
    the choppy offset inverted), so the image splits at the water line, with a thin meniscus.
  - The underside: refraction of the screen up through the surface (Snell's window), exact
    dielectric Fresnel from the water side reaching 1 at 48.6 degrees, the reflected part the
    water's own in-scattered light, and the fog of the distance to it.
  - Only when the camera is near or under the water, so above water costs nothing.
- **Reuse:** the surface heights, normals and foam from `PhysXWaterSurface3D`'s shader, its
  medium parameters, and the path tracer's medium tracking from step 1.
- **Not in this step:** raster light shafts (the path tracer has them), raster caustics on the
  floor, fogging transparent objects under water in raster (Crest needs a per-material fog for that
  too), underwater bubbles and particles.

## The camera under water: as built (9 Nov)

- **Path tracing.** Raygen starts each pixel's camera ray on the near plane (where raster clips) and
  first calls `rt_camera_medium()`: a probe straight up through the caustic photon mode of the hit
  shader, which now reports a medium surface's back face with its medium code (sign bit set, so
  photons still read it as not entering) and leaves its scattering in `rt_medium_image`. The first
  medium surface met decides; other surfaces are passed through (up to 4). The probe starts 1 cm
  below the point, so a surface within the trace's 1 mm minimum distance is not skipped (it left a
  band of unfogged floor along the water line). The path then starts in
  that medium, so fog, scattering, the surface from below (refraction, Fresnel, total internal
  reflection) and shadows out of the water all come from the existing medium tracking. A camera ray
  that misses everything inside clear water is now absorbed (black) instead of seeing the sky. Only
  with `rendering/pathtracing/refraction` on.
- **Raster.** `PhysXWaterSurface3D.underwater_enabled` (on) and `underwater_meniscus` (0.35). While
  the camera is within reach of the waves the node shows two more materials built from the water
  shader's own source (`#define UNDERWATER_FOG`, `UNDERWATER_SURFACE`), copying its parameters each
  frame:
  - *Fog pass:* a full screen quad (2 mm mesh, so the path tracer has nothing in its way), drawn
    first among transparents. Per pixel: the near plane point against the displaced surface
    (`surface_height_world()`, choppy offset inverted) splits the image; the meniscus darkens a two
    pixel band there; just above the line, looking down, the part of the ray under the water is
    fogged too (the mesh's straight triangles and the filtered heights disagree by millimetres
    there, Ben K's crease problem). Under the water: `scene x light_at_depth x exp(-sigma_t d) + in-scatter`, d
    clipped where the ray reaches the surface. In-scatter is single scattering in closed form along
    the ray: the sun refracted into the water (Snell, IOR 1.33, Fresnel transmission, the first
    visible DirectionalLight3D) with the Henyey-Greenstein phase of `pathtraced_scattering_anisotropy`,
    dimmed by `exp(-sigma_t z / mu)`; the sky (the environment's irradiance from above, baked with
    `sky_bake_panorama` every few seconds) isotropic, dimmed by `exp(-1.2 sigma_t z)`.
  - *Underside pass* (the water material's next pass): the screen read along the refracted ray
    (Snell's window), exact Fresnel from the water side (1 past 48.6 degrees), the mirror below as a
    16 step screen-space march (fogged by its own distance), falling back to the water's in-scatter;
    foam as a lit, rough layer; then the fog of the distance to the camera.
  - The plain surface pass skips its underside while the camera is under (`underwater_camera_below`
    from `sample_height()` at the camera).
  - *When it is drawn.* Only with the camera under the water at its own place, or within half a metre (and a quarter of
    the highest waves) above it, by the heights `sample_height()` reads. It was drawn up to four times
    `wave_amplitude` over the mean level, 4 m by default: to anyone wading, on a pier or in a boat.
    `docs/bench/water_visible --wade` checks six heights.
  - *Not a sheet to refract.* The fog pass ignores the depth, so the two-layer refraction leaves it out
    (`is_refraction_layer()`), as any `depth_test_disabled` material: it shaded the whole screen once more, into a copy
    that the surface seen from below covers.
- **Bench.** `docs/bench/water_surface --view=submerged|waterline|up` (slope 12 degrees by default
  there; waterline with 0.3 m waves), `--cam-dy=M`, and `--dive=M --seq=N` to lower the camera through
  the surface over a sequence.
- **Compared (960x540, 16 spp, 16 to 32 frames):** water column and rock within about 10% between
  raster and path tracing. Raster's floor is darker and has no caustics; its mirror past the
  critical angle only shows what is on screen. Shots: /mnt/project-files/fork/water/underwater/.
- **Not built:** fog on transparent objects under water in raster. Raster light shafts ("Light shafts
  through the waves") and bubbles ("Bubbles") came on 22 Dec. With several cameras the node follows the active one.

## Step 5f: directional spreading and a shared-memory FFT (10 Nov, audit item 5)

### Problem

- The spectrum spread its energy about the wind as `cos^2 theta` (and a 4% back lobe), the same at every
  wavelength. Measured seas are narrowest at the spectrum's peak and wider above and below it, so the
  dominant waves run with the wind while short waves cross at wide angles. At 14 m/s our sea's slopes were
  2.7 times steeper along the wind than across it; Cox and Munk (1954, sun glitter) measured about 1.5.
- No way to ask for swell: long, nearly parallel crests from a storm far away.
- Each cascade's FFT ran one dispatch per butterfly stage for each of its four transforms: 8 log2(N)
  dispatches a step, through global memory each time (48 at N = 64, 64 at N = 256), times the cascades.

### Published methods

- **Horvath, "Empirical directional wave spectra for computer graphics" (DigiPro 2015), section 6.**
  Compares cos^2, Mitsuyasu, Hasselmann (both `Q(s) |cos(theta/2)|^2s` with a measured `s(w)`) and
  Donelan-Banner (`b / (2 tanh(b pi)) sech^2(b theta)`, `b(w / wp)` piecewise; he uses the first branch
  below 0.56 wp too). His default: TMA spectrum and Donelan-Banner spreading. Swell (section 6.1): the
  spreading times `Q(s) |cos(theta/2)|^2s` with `s = 16 tanh(wp / w) swell^2`, normalised again (a
  quadrature for Donelan-Banner; for Hasselmann the exponents add, closed form).
- **FFT on the GPU:** a line's whole radix-2 Stockham FFT in one workgroup's shared memory, log2(N)
  stages with barriers, several transforms batched in one dispatch (Flügge 2017, "Realtime GPGPU FFT ocean
  water simulation"; GodotOceanWaves; Crest and Atlas batch all cascades in a texture array).

### As built

- `PhysXWaterSurface3D.wave_spreading`: Donelan-Banner (default), Hasselmann, or Cos2 (the old one,
  kept as the opt-out). `swell` 0..1 for the first two. The spectrum init evaluates them per mode, the
  swell product normalised by a 64-point quadrature; regenerated in place like a wind change.
- `water_fft_rows.glsl`: rows then columns, all four transforms of a step along z: 2 dispatches a step
  per cascade, the same field as `water_fft.glsl`. Radix 8 since 24 Dec, see "The waves' transform on a phone". Up to N = 1024 (shared memory); larger grids,
  and the project setting `physics/physx_3d/water/shared_memory_fft` off, take the per-stage passes. On by default since
  the RTX 4090 A/B (22 Dec, build 656fb6e0, valley S1 path traced): dispatches 1054 -> 514 and command lists
  446 -> 326 a frame, GPU 46.22 vs 46.76 ms and frame median 57.89 vs 57.64 ms (separate launches, noise), stills
  52 dB apart (same field).

### The waves' transform on a phone (24 Dec 2026)

The first shared memory version did one butterfly level at a time: every point was read twice and written once a
level, 24 trips through shared memory for N = 256. A desktop GPU has a small fast memory for that. On Mali it is
ordinary cached memory behind the load/store unit, so the trips were most of the cost.

- **Method:** radix 8 Stockham (Govindaraju et al., "High Performance Discrete Fourier Transforms on Graphics
  Processors", SC 2008) in its two tier form: a thread holds eight points in registers, works three levels out at
  once, and shared memory only carries points between stages. Newest measurements: Bergach, "Beating vDSP",
  arXiv:2603.27569 (2026), on an Apple GPU at N = 4096: radix 8 is a fifth faster than radix 4, and radix 16 needs
  more registers than a thread should hold.
- **N = 256** is 8 x 8 x 4: two trips, one write and one read each. N = 128 ends on a radix 2 stage, 512 is 8 x 8 x 8,
  1024 is 8 x 8 x 8 x 2.
- **A group takes 1024 points**, so 4 lines of 256. Before, a group always had 256 threads, and a 128 line left half
  of them idle. On columns, neighbouring threads load neighbouring lines, which share a cache line.
- **Built once per size** (`WaterFFTRows`): N is a constant in the shader, so strides, groups and stages are too. The
  sea, the surface waves and the wake each hold one.
- **Written out, not looped:** a register array indexed by a loop variable can go through the stack.

Arm's offline compiler, Mali-G68, cycles a point at N = 256, loops counted whole:

| | arithmetic | load/store, at worst |
|---|---|---|
| one level at a time | 5.9 | 28 |
| radix 8 | 1.1 | 5.5 |

Both keep every thread of a core busy: the new one needs exactly 32 registers, the most a thread may take before a core
runs half as many. Radix 16 would pass that. The angles stay below pi, where Vulkan bounds the error of sin and cos.

A sea of one 256 and one 128 cascade with a boat's wake transforms 917,504 points a step: at most 7.7 ms before, 1.3 ms
now on that GPU. "At worst" assumes no two threads share a cache line. These are counts, not timings on a phone.

`docs/bench/water_fft` checks every size from 8 to 1024 against the exact sum of a few waves: the largest error is
0.6 millionths of the waves' height, 1.4 with one level at a time.

### Results (lavapipe, `docs/bench/water_surface --view=sea_top --height-out`, 3 cascades, 14 m/s)

| Spreading | Hs | slope variance z / x (wind mostly along z) |
|---|---|---|
| Cos2 (before) | 1.13 m | 2.72 |
| Donelan-Banner | 1.09 m | 1.41 |
| Hasselmann | 1.12 m | 1.17 |
| Donelan-Banner, swell 0.8 | 1.09 m | 2.55 |

Cox and Munk's upwind / crosswind slope variance at 14 m/s is 1.48: Donelan-Banner matches it. The
wave height is unchanged (the spreading only moves energy between directions).

FFT cost: lavapipe runs workgroups on CPU threads, where 256-thread barriers are costly: 247 against
210 ms a frame at N = 256 with 3 cascades. That says nothing about a GPU, where this layout is the
standard fast one (64 dispatches a step become 2). So the setting ships OFF, and goes on by default once
the PC times it faster (PC queue).

## Step 5g: whitecap cover from the wind (10 Nov, audit item 6)

### Problem

Whitecaps came from a fixed Jacobian threshold (`foam_threshold`, 0.7). How much of the sea that whitens
depends on the spectrum, the choppiness, the cascades, the fetch and now the spreading, not on the wind
alone, so the same threshold gave 0.18% cover at 14 m/s with three cascades (step 5d) where the sea shows
about 3%, and changing any wave setting changed the foam with it.

### Published methods

- **Monahan and O'Muircheartaigh, "Optimal power-law description of oceanic whitecap coverage dependence
  on wind speed" (J. Phys. Oceanogr. 10, 1980).** From open-ocean photographs: cover
  `W = 3.84e-6 U10^3.41` (fraction): 0.1% at 6 m/s, 1% at 10 m/s, 3% at 14 m/s, 8% at 20 m/s. Later
  surveys (Anguelova and Webster 2006, Callaghan et al. 2008) keep the cubic law with a spread of about a
  factor of 3 at one wind (sea temperature, a rising or falling sea), and a threshold near 3-4 m/s.
- **Dupuy and Bruneton, "Real-time animation and rendering of ocean whitecaps" (SIGGRAPH Asia 2012).**
  Whitecaps where the Jacobian of the choppy displacement falls below a threshold, which they set from
  the Jacobian's statistics so the cover matches the measured coverage at that wind.
- Engines: Crest and UE water take a fixed foam threshold or coverage slider; HDRP's water reads the
  simulation's foam with a wind-speed-dependent amount curve, artist set.

### As built

- The foam pass sums its foam over the grid (one atomic per workgroup), read back each step with the
  height. The cascades draw their foam over each other (max), so the share left clear is the product of
  each one's: `cover = 1 - prod(1 - c_i)`.
- `PhysXWaterSurface3D.whitecap_auto` (on by default) steers the threshold each step, an integral
  controller in log cover (the cover spans decades with the wind, and a threshold step changes it by a
  factor): `threshold -= 0.08 ln(cover / W) dt`. The same threshold goes to every cascade's foam pass and
  the material's summed-crest test. It holds Monahan's cover whatever the waves' settings, and follows
  the wind as the weather changes it. Below about 3 m/s the target is under 0.01%, and the threshold
  runs down until the sea is clear.
- `whitecap_cover_scale` (1) scales the target, inside the measured spread. `whitecap_auto` off keeps the
  fixed `foam_threshold` (the opt-out); with it on, `foam_threshold` is the starting point.
- `get_whitecap_cover()`, `get_whitecap_target_cover()`, `get_effective_foam_threshold()` for a bench.

### Results (lavapipe, `docs/bench/water_surface --view=sea_top --whitecaps=4,...,20`, 15 s a wind, mean of the last 7.5 s)

Share of the sea under foam (mean foam on the grids; the material's lace erosion keeps the mean):

| U (m/s) | Monahan | fixed 0.7, 3 cascades (before) | auto, 3 cascades | auto, choppiness 1.5 | fixed 0.7, 1 cascade |
|---|---|---|---|---|---|
| 4 | 0.04% | 0.10% | 0.05% | 0.01% | 0.31% |
| 6 | 0.17% | 0.30% | 0.18% | 0.18% | 0.68% |
| 8 | 0.46% | 0.56% | 0.49% | 0.47% | 1.37% |
| 10 | 0.99% | 0.96% | 0.99% | 0.98% | 1.99% |
| 12 | 1.84% | 1.29% | 1.85% | 1.83% | 2.63% |
| 14 | 3.11% | 1.67% | 3.12% | 3.11% | 3.77% |
| 17 | 6.03% | 2.36% | 6.05% | 5.98% | 5.20% |
| 20 | 10.5% | 3.03% | 10.4% | 10.3% | 6.21% |

The fixed threshold grew the cover 30 times from 4 to 20 m/s where the sea grows it 240 times, and
moved with the cascades and the choppiness; steered, the cover is on Monahan's curve within 1-8% from
6 m/s up (4 m/s still settling from a far start at choppiness 1.5). The threshold stays between 0.68 and
0.77 with three cascades (0.54-0.64 at choppiness 1.5). Cost: one atomic per 64 texels in the foam
pass and a 4-byte readback with the existing ones.

## Step 5h: dispersive boat wakes with the Kelvin pattern (11 Nov, audit item 9)

### Problem

The wake grid that travels with a boat (`PhysXWaterWake3D`, `water_wake.glsl`) runs the plain wave
equation at one speed (`wave_speed`, 2.2 m/s). Every wavelength travels at that speed, so a moving hull
makes a Mach cone: a V whose angle changes with the boat's speed, with no transverse waves behind the
stern and no feathered diverging waves on its arms. Real deep water is dispersive (`omega^2 = g k`: long
waves are faster), and that alone makes the Kelvin pattern: a wedge of half-angle 19.47 degrees at any
speed (Thomson 1887), transverse waves of wavelength `2 pi U^2 / g` inside it and short diverging waves
on its edges, narrowing at high hull Froude numbers (Rabaud and Moisy 2013).

### Published methods

- **Water Surface Wavelets (Jeschke et al., SIGGRAPH 2018)**, the audit's suggestion. Wave amplitude on
  a 4D grid (position x direction x wavenumber), advected at the group speed, the height rebuilt from a
  precomputed profile buffer. It carries waves over kilometres at about 8 ms for 4096^2 x 16 on a
  laptop GPU. Its phases are random per direction, so it cannot build patterns made by interference:
  the paper says wake patterns that depend on "constructive interference between coherent phases" are
  impractical with it. The Kelvin pattern is one, so it does not give what the audit promised. Not used.
- **Water Wave Packets (Jeschke and Wojtan, SIGGRAPH 2017).** Lagrangian packets with exact
  dispersion: Kelvin wakes come out right, but a boat wake takes millions of packets (0.5-2 fps in the
  paper). Too slow for a game.
- **iWave (Tessendorf 2004)** and **dispersion kernels (Canabal et al., SIGGRAPH Asia 2016).** A height
  grid with the vertical-derivative operator `sqrt(-laplacian)` as a convolution kernel, so the grid
  has deep-water dispersion and moving sources leave Kelvin wakes. A short kernel gets long waves wrong
  (its transform is smooth at k = 0 where `|k|` has a cusp), which is what Canabal et al. fix with
  fitted kernels.
- **eWave (Tessendorf 2014)**, the same equation stepped in Fourier space with an exponential
  integrator: every mode is an exact oscillator at `omega = sqrt(g k)`, so dispersion is exact at every
  wavelength the grid holds and the step is unconditionally stable. It costs two FFTs a step. A moving
  pressure patch on it is the classic Havelock problem, whose linear answer is the Kelvin wake.
- Engines: UE water, Crest and HDRP draw boat wakes as foam trails, decals or a non-dispersive ripple
  sim; Crest's dynamic waves are the wave equation at one speed, like ours was.

### Plan

eWave on the wake grid, keeping everything else the grid does (it slides with the boat, foam, the hull
bands, propeller wash, breaking):

1. The hull is a pressure head `d(x)` (its dip, as before). The surface oscillates about `-d`:
   `h_tt = -g sqrt(-laplacian) (h + d)`. A hull at rest still sits in its dip; a moving one radiates the
   Kelvin pattern. No more pulling the height toward the dip.
2. Each step: a spatial pass shifts the state as the grid slides and packs `z = (h + d) + i v`; one
   complex FFT (rows, then columns, the shared-memory shader the ocean uses); a mode pass splits `H`
   and `V` by Hermitian symmetry and turns each mode by `omega dt`; the inverse FFT; a spatial pass
   takes `h = Re - d`, damps a border band (the grid is periodic in Fourier space; the band keeps waves
   from wrapping), and does the foam and breaking as before.
3. `dispersive` (on by default) is the opt-out; off keeps the wave equation. With it on the grid side
   is a power of two (192 cells rounds up to 256, the size growing to keep the cell size), and
   `wave_speed` is unused.
4. Bench: a boat crossing calm sea at 4, 6 and 10 m/s, the wake heights read back from above; measure
   the wedge angle against 19.47 degrees and the transverse wavelength against `2 pi U^2 / g`.

### As built

As planned, with three things learned on the bench:

- The exact step loses no energy on its own, so the wave equation's damping (0.25/s) took the transverse
  waves out 30 m behind the boat. With `dispersive` an eighth of `damping` applies.
- Dispersive waves near the bow are steep (slope 0.3-0.4) and the old foam threshold (slope 0.08) turned
  the whole wedge white. `breaking_slope` (0.3, where whitecapping starts; Stokes' limit is about 0.44)
  replaces `foam_slope` with it on: the bow waves break, the Kelvin waves stay glassy.
- The grid is periodic in Fourier space; the border band is 15% of the side (10% before) so long waves
  are gone before they wrap.

The step is pass 1 (slide, foam, the dip, pack) + row/column FFT + mode pass + row/column FFT + pass 2,
each its own compute list (a barrier inside one list re-pushes the last push constant onto the FFT
pipeline, which has none). 256^2 by default.

### Results (lavapipe, `docs/bench/water_surface --boat=U --wake-out`, an 8 m x 2.4 m hull, 15 s in)

Wedge half-angle: the outermost offset where the wave envelope still reaches a quarter of its peak,
median over 16-48 m behind the bow. Transverse wavelength: zero up-crossings along the track.

| U (m/s) | hull Froude | wedge, wave equation (before) | wedge, dispersive | transverse wavelength, dispersive (theory) |
|---|---|---|---|---|
| 4 | 0.45 | 32.2 | 21.8 | 9.0 m (10.2) |
| 6 | 0.68 | 21.4 | 19.5 | 23.8 m (23.1) |
| 10 | 1.13 | 12.9 | 12.3 | longer than the grid (64.0) |

Before, the wedge was a Mach cone (`asin(2.2 / U)`: 33 degrees at 4 m/s, 13 at 10), filled with a flat
raised plateau and no transverse waves. Now it holds near Kelvin's 19.5 degrees up to a hull Froude
number of about 0.7, with transverse waves of the right length, then narrows as ships' wakes do at
high Froude numbers (Rabaud and Moisy 2013: the angle falls about as 1 / Froude past 0.6). The path traced frame
shows the waves in the sun's glitter path (no denoiser here). The raster frame does not show a glitter
path on this bench's sea at all, wake or not: a raster sun-specular question for later, not the wake.

Cost: two 256^2 complex FFTs and three 256^2 passes a step, about what one ocean cascade's FFT costs
(the GPU timing goes on the PC queue). The CPU side is unchanged.


### A drawn frame's ticks in one step (27 Dec)

The wake ran its whole step, four FFT passes among it, every physics tick: a phone at 15 fps did four rounds a frame.
eWave (Tessendorf 2014) turns each wavelength by any time exactly, so only the hull's moving dip needs the ticks. The dip
is taken as a straight line in time, T(t) = T0 + T' t, from the first tick's place to the last's; then h = T(t), h' = T'
is an exact solution of the forced wave at every wavelength (the particular solution for a linear forcing), so the step
takes it off the field, turns the rest by the frame's time and puts it back. Foam is still churned in tick by tick. A hull
that moves more than half its beam within a frame steps more often. With one tick a frame it is the old step to the bit.

`docs/bench/water_surface/wake_steps_test.gd`, an 8 m hull turning at 6 m/s for 8 s on lavapipe, one step a frame against
one a tick (rms of the difference over the wake's own rms):

| fps | GPU steps, before and now | height | hull foam |
|---|---|---|---|
| 60 | 480, 480 | 0 | 0 |
| 30 | 481, 241 | 0.012 | 0.016 |
| 15 | 483, 121 | 0.022 | 0.044 |
| 7.5 | 488, 89 | 0.14 | 0.11 |

`PhysXWaterWake3D.get_step_count()` counts the steps. The heights are read back at most once a step.

## Step 5i: raster reflections from above (11 Nov, bug)

The raster surface seen from above was `unshaded`: a tint shaped by a fixed pseudo-light, with no sky and
no sun in it (an old fix for blown-out blending, when the surface was lit as if opaque and then blended
over the lit floor). So a raster sea showed no glitter path and no sky at grazing angles, where the path
tracer shows both, and boat wakes were nearly invisible in raster.

Now, still unshaded and still blended (so the old blow-out cannot come back), the surface adds what it
reflects and lets through only the rest: `out = old (1 - F) + F sky(r) + sun`, written for blend_mix.

- `F`: the exact unpolarized Fresnel term, air into water (2% looking down, most of the light at grazing).
- Sky: a 128 x 64 radiance panorama of the environment's sky (`sky_bake_panorama`), baked again every
  four seconds, read along the reflected ray (turned up to the horizon where a steep wave points it down).
- Sun: a GGX lobe at `pathtraced_roughness` (Bruneton, Neyret and Holzschuch 2010 light the sea with a
  microfacet sun the same way), its roughness widened by how fast the normal turns across the pixel
  (geometric specular antialiasing, Tokuyoshi and Kaplanyan 2019): close up the glints are sharp, far
  out they merge into a glitter path instead of flickering.
- None on foam or dry sand. `PhysXWaterSurface3D.raster_reflections` (on) is the opt-out.

Rivers (`PhysXRiver3D`) had the same unlit raster look and now share the code
(`water_raster_reflections.h`: the GLSL and the sun and sky lookup), with their own `raster_reflections`.
Waterfall sheets keep the tint.

Unresolved: raster cloud shadows do not dim the glitter (an unshaded material does not read the light's
shadow); the path tracer's do.

## Lakes lay flat (11 Nov, bug)

A lake's fetch is its own size, so at 4 m/s on a 200 m lake the JONSWAP peak is about 0.5 m long (Hs about 3 cm).
The FFT tile is 40 m with 64 or 128 points, so the peak fell below two cells and only the spectrum's tail under it
was kept: the bench measured Hs 0.00 m and a low camera saw a flat sheet. The ocean grid is now raised until the
peak spans four cells, up to 256 (Hs 0.02 m, ripples and glitter visible). Open sea is unchanged.

## Research: the scene mirrored in raster water (11 Nov, not built)

The showcase found that a calm raster lake reads as flat blue from a low camera. Raster water (Step 5i) reflects
only the sky panorama and the sun, so mountains and trees never mirror in it. Godot's SSR only runs for opaque
surfaces, and the water is blended. Path tracing already mirrors the scene.

How others do it:
- Unreal 5: water uses the Single Layer Water shading model, drawn in its own pass after the opaques. Screen-space
  reflections (or Lumen) trace against the scene's depth, and the sky and reflection captures fill the gaps.
- Unity HDRP water: screen-space reflections on the water surface, with reflection probes and the sky behind.
- Crest (Unity): planar reflections (a second camera mirrored in the water plane) in its built-in pipeline
  version, and the render pipeline's SSR in newer versions.
- Sea of Thieves and many open-world games: SSR on water, with a cubemap or sky fallback.

The two methods:
1. **SSR marched inside the water shader.** A transparent Godot shader can read the opaque scene
   (`hint_screen_texture`) and its depth (`hint_depth_texture`). March the reflected ray in screen space with a
   perspective-correct DDA (McGuire and Mara, *Efficient GPU Screen-Space Ray Tracing*, JCGT 2014), refine the hit
   by bisection, and fade near the screen edges and by thickness. Where the ray misses, keep today's sky and sun.
   For a lake seen from a low camera, the mountains above it are on screen, which is the best case for SSR.
   It misses whatever is off screen, and objects drawn after the water (other transparents).
   Cost: one march per water pixel, about 24 to 32 depth reads. Estimated 0.2 to 0.5 ms at 1440p with half the
   screen as water on a high-end GPU, to be measured on the PC.
2. **Planar reflections.** Draw the scene again from a camera mirrored in the water plane, into a texture the water
   samples, distorted by the wave normal. This is exact for flat water and also shows off-screen objects, but it
   costs a second scene pass (roughly 30 to 100% of the frame's opaque cost per reflecting plane). It needs one
   pass per water height, so every lake at a different level costs its own pass.

Recommendation: method 1, with `raster_scene_reflections` as an opt-out and the sky panorama as the fallback.
Planar stays a possible later option for a single hero plane. Not built until Paulo picks it.

**Built (24 Nov, Paulo's ocean queue).** Method 1 on the sea: with `raster_reflections` on, PhysXWaterSurface3D
lays `water_screen_over_sky()` (the rivers' screen march, 18 Nov) over its mirrored sky, as the rivers already did:
the stacks, cliffs, hulls and far shore where the screen holds them, the sky panorama elsewhere. The march reaches
240 m on the sea (24 on rivers), its 24 steps growing with the square of their index. The opt-out is the existing
`screen_reflections` uniform. Moonlight on raster water: `find_sun()` now picks the brightest shown directional light
every second, so the moon takes over when a sky clock hides the sun.

**Fixed (24 Dec): fans of sky behind reeds.** The march ended as a miss at the first silhouette it passed behind, so the
water under every reed blade mirrored the bare sky where its neighbours mirrored the mountain. Now a step covered by
something nearer the eye than the water itself is skipped (a ray leaving the eye can't meet it), and past any other
silhouette the march goes on. Marching behind surfaces is an option of the kajiya renderer's depth march; the usual
alternative, giving up to the probe or sky (Unity's URP and HDRP pages, read Dec 2026), is what drew the fans. It reads
no more depth where nothing stands in front. Test: `docs/bench/water_surface/reeds_test.gd` (-s): the sky the reeds
add to a lake that mirrors a dark hill, 22% of its pixels before and 0.2% after (lavapipe, 480 x 270). Not timed on a
graphics card yet.

**Fixed (27 Dec): a river's far reach mirrored the sky where hills stand.** Side by side the path traced river was dark and the raster
one bright. The path tracer is right: from that camera the mirrored ray leaves the far water 4 to 7 degrees up, and the ground alone
fills the mirror to 7 to 24 degrees, the trees more. The river's march gave up after 24 m. Its steps are now even across the screen,
from the water to the screen's edge (perspective-correct, McGuire and Mara 2014), so the same 24 steps are centimetres long on near water
and tens of metres on far water, and both rivers and seas march to 4 km.

A trunk or a crown before the hill left specks of sky in the mirror: the ray met the hill behind the trunk, where the screen holds no
depth of it, and came out too far behind to count as a hit. Such a ray ends its 4 km behind the hill, and its last step stands on the
pixel that shows the ray's own direction, so what is drawn there covers the sky it would mirror and is taken instead. In a test view
of 160 trunks before a hill (lavapipe, 960 x 540) the bright pixels went from 385 to 13; trunks before the open sky mirror as before.

**Cheaper steps (30 Dec).** A phone test without the mirror (Galaxy S25, ship demo at half size) took about a fifth off the
sea, some 3 of 15 ms. The march takes 22 of its 24 steps on a mean pixel, nearly all in front of the scene. Every step worked out
its metres along the ray, its place on the screen and the view z of the depth it read, with a division for each. The ray's place on
the screen and its depth buffer value are both linear along the screen (McGuire and Mara 2014), so a step in front of the scene is now
one read and one compare, and metres are worked out only behind it. The halvings run along the screen too.

- Arm's compiler, Mali-G68, a step in front of the scene in the harbour's own sea shader: arithmetic 0.83 to 0.42 cycles,
  load/store (the limit; spilled registers) 5.3 to 0. Times 22 steps, about 115 load/store cycles a pixel beside the 286 of the
  rest. No phone has timed it yet.
- Same picture: six harbour views (1170x540, Mobile) have at most 0.2% of their values more than 2 of 255 apart and 0.003% more
  than 24, single pixels on the edges of what is mirrored. Without the march 2 to 7% and up to 3% differ. Two river views (Mobile,
  Forward+) and an orthogonal camera: none or next to none. `reeds_test.gd` passes.
- Looked at and left: skipping empty stretches with a pyramid of nearest depths (Uludag, GPU Pro 5, 2014; AMD's FidelityFX SSSR;
  Unreal's HZB). With tiles of 64 pixels it halves the steps, 21.7 to 10.9, but needs a pass and a texture of its own, and a step is
  cheap now.

## Step 5j: multigrid flow bakes (11 Nov, audit item 10)

The flow bakes solve a stream function: `div(grad(psi) / h) = 0` over the sea or lake's simulated square
(the current round islands and along shores) and `div(grad(psi) / K)` with the bend metric over a river
(round rocks). Both used SOR, which needs a few hundred to a few thousand sweeps and grows with the grid
squared. Now both call `FlowPoisson::solve` (`water/flow_poisson.h`): conjugate gradients in double,
preconditioned by one symmetric multigrid V-cycle (McAdams, Sifakis and Teran 2010; the cycle after
Briggs, Henson and McCormick, A Multigrid Tutorial).

- Levels: 2 x 2 aggregates with the Galerkin coarse operator, which on this stencil is just "add up the
  conductances crossing between aggregates, drop those inside one from the diagonal". Banks, fixed edges
  and dry ground fall out on their own (no conductance), so no geometric special cases.
- Unsmoothed aggregation undershoots the smooth error, so the coarse correction is scaled by 1.8 (the
  over-correction of Braess 1995): CG iterations 30 -> 14 at 320 x 320. One forward Gauss-Seidel sweep
  before, one backward after, so the preconditioner stays symmetric. Levels in float, CG in double.
- Islands (a rock, an islet: one unknown psi set so no net flow goes round it) are extra unknowns
  coupled to their wet neighbours, preconditioned with Jacobi beside the V-cycle.
- Rivers: the strip equation is now in its symmetric finite-volume form (along a face K_f dn_f / (h_f
  ds), across K_f h_f ds / dn, the metric h at the face rather than at the cell), which CG needs. It
  shifts the flow round rocks on a bend by up to 0.07 m/s of 3.8 (mean 0.01); the old form was not
  conservative there.
- `physics/physx_3d/water/multigrid_flow` (on) is the opt-out, back to SOR.

Timings (cloud CPU, `docs/bench/water_surface --current=0.6,0.2 --bake-time=N`, whole bake):

| Grid | SOR | Multigrid |
|---|---|---|
| 160 x 160 | 62 ms | 10 ms |
| 320 x 320 | 515 ms | 50 ms |
| River bench, 25 x 201 (`--bake-time`) | solve about 6 ms, rebuild 12 ms | solve 1.5 ms, rebuild 7.5 ms |

The sea's flow is the same to 0.4 mm/s (fastest 2.1 m/s), since the equation did not change there.

## Step 5k: waterfall mist on every build (11 Nov, audit item 11)

Mist only existed with NVIDIA Flow: each fall fed a `PhysXFlowEmitter3D`, which does nothing without a
`PhysXFlow3D` in the scene, so the bench, the showcase and every build without Flow had spray and no mist.

Now `PhysXWaterMist3D`: the finest drops (radius about 20 um) as a small grid of liquid water content
(g/m^3) over a world-aligned box, stepped on the CPU at 15 Hz.

- Physics per drop size: Stokes settling, 2/9 rho_w g r^2 / mu (4.8 cm/s at 20 um); evaporation time
  r^2 / (2 G (1 - RH)) from the diffusional growth law r dr/dt = G (S - 1), G about 1e-10 m^2/s (Rogers
  and Yau, A Short Course in Cloud Physics, ch. 7): 13 s at 85%, a minute at 97%, humidity from the
  WeatherMap3D; extinction 3 Q LWC / (4 rho_w r) with Q about 2 (0.075 /m per g/m^3 at 20 um).
- Air: the spray wind a fall drags down leaves the impact as a wall jet (Glauert 1956: thickening about
  0.1 r, slowing as it spreads), at about 0.3 of the impact speed, never back into the cliff, with some of
  it rising near the impact (the billow up the fall's face); plus the WeatherMap3D's wind.
- Steps: semi-Lagrangian advection (Stam, Stable Fluids, 1999), explicit turbulent diffusion (0.5 m^2/s),
  evaporation, the source. Parallel over z slabs.
- Source: a share of the fall's water that grows with the square of the impact speed (atomisation by the
  jet), `1e-5 (v / 10 m/s)^2` of the mass flow, `fall_mist_amount` to scale it.
- Raster: a FogVolume over the box with the grid as its density texture. FogVolumes need the
  Environment's volumetric fog: while a mist is live and it is off, the mist turns it on at density 0
  (no fog of its own), ambient inject 1 (lit by the sky) and 200 m reach, and puts it back after (as
  WeatherMap3D's haze layers do, so it works with or without a weather node).
- Path tracing: RTVolumes gained dense boxes (up to five, one atlas, density in r; `emission.w` holds the
  count and switches `rt_volume_fetch` to them), traced by the same delta tracking and ratio tracking as
  Flow's gas (Woodcock; Novak et al. 2014), albedo 0.999, Henyey-Greenstein g 0.85 for drops this size.
  A frame where a PhysXFlow3D publishes its gas traces that instead (one medium a frame).
- A scene with a PhysXFlow3D keeps the Flow emitter (a full fluid solve) instead of the grid.

River bench `--falls --view=fall --mist` (6 m fall, 40 x 20 x 40 cells): step 0.46 ms + texture 0.17 ms
of CPU, 15 times a second (about 0.3 ms a frame at 30 fps). Near the foot about 2.7 g/m^3, 0.7 five
metres up. Raster and path tracing agree to about a third on how much the mist brightens the far bank
(+9 and +14 grey levels): Godot's froxel fog is coarser. GPU cost of the traced mist: PC queue.

Not done: rainbows (a Mie lobe at 138 degrees needs a spectral phase function; HG has none).

## Step 6a: contact falls (11 Nov, first of three waterfall stages)

Gap analysis : most falls the terrain generator makes are not free
drops. The water stays on a steep face (horsetail or slide), and the river drew those as a plain ribbon.

### What a contact fall shows

- **White from part-way down.** On a steep chute the turbulent boundary layer grows from the lip; where it
  reaches the surface, air is drawn in and the flow turns white (the inception point). Upstream of it the
  water is clear and glassy. Smooth chutes (Wood, Ackers and Loveless 1983; Chanson, "Self-aerated flows on
  chutes and spillways", J. Hydraulic Eng. 119(2), 1993): `L_i / k_s = 13.6 (sin a)^0.0796 F*^0.713`, with
  `F* = q / sqrt(g sin a k_s^3)` and `k_s` the rock roughness. Below it the mean air concentration grows to
  an equilibrium `C_e = 0.9 sin a` (Chanson 1993, up to about 75 degrees). On rock with `k_s` 0.1 to 0.3 m
  and q of 0.1 to 0.7 m^2/s, `L_i` is 2 to 8 m: a tall face is white for nearly all of its height.
- **Bulking.** Aerated water swells: depth `d = d_w / (1 - C)`, so the white sheet is two to ten times
  thicker than clear water at the same discharge.
- **Ledges throw spray.** Where the face steps out (a rock bed), the sheet hits the step at near the speed
  it has gathered and splashes; each ledge is a small plunge.
- **Mist off the face.** Fine drops leave the aerated surface the whole way down, so a tall contact fall
  carries a thin veil, densest at the ledges and the foot.
- **Speed.** Steep thin films reach their friction-limited speed within metres; they do not accelerate as
  a free jet. Uniform equilibrium flow on chutes: `V = (8 g q sin a / f)^(1/3)` (Darcy-Weisbach friction on the
  depth `q / V`; Chanson 1993), with `f` about 0.1 to 0.3 on rough or stepped rock.

### How others do it

Shipped games use hand-placed meshes with panning white textures and particles at the foot (UE: Niagara plus
panning meshes; Unity HDRP's Glacier sample: deformer plus animated decals; Horizon: impact effects only).
None tie whiteness to the flow. Hydraulics gives the inception point and the air content directly, so the
fork can.

### Design

1. **Classify.** A cascade run taller than `fall_min_height` whose free jet would hit the face is a contact
   fall (today it is dropped). When the terrain generator's per-fall record is available (`type`,
   `face_profiles`, `ledges`), use it instead of the mesh.
2. **Follow the face.** The ribbon keeps draping down the face, resampled with a centripetal Catmull-Rom
   spline where it is steep (no polyline corners).
3. **Aeration.** Per section: friction-limited speed and clear-water depth from Manning on the bed slope;
   distance from the lip; `C = 0` above the inception point, rising to `C_e = 0.9 sin a` over a few `L_i`
   below it. Whiteness and opacity from `C`; thickness `d_w / (1 - C)`. Streak texture scrolled at the
   section's speed.
4. **Ledges.** Where the bed slope drops sharply going down (convex-concave step), an impact: spray from
   the existing GPU spray at a share of the speed there, scaled by the local flow power.
5. **Mist.** The existing mist grid takes a line source along the face (strength from speed squared and
   air content), not only a point at the foot.
6. **Report.** `get_waterfalls()` lists contact falls with `type = "contact"`, `inception_length`,
   `air_concentration`.

### As built

- `PhysXWaterfalls3D` (modules/water) reads `get_waterfalls()` from its `source` (TerrainGenerator3D)
  and drapes a sheet down every fall that is not a free plunge (`type` cascade, horsetail or tiered).
- The sheet covers the wet part of the lip only: the brink points no higher than 1.5 critical depths over the
  lowest one (a gorge's lip line runs up its walls). Each column follows the ground under it, sampled every
  0.25 m with the source's `get_height()`; without one, it falls back to the record's three face profiles,
  smoothed with a centripetal Catmull-Rom spline. A first build that only used the profiles left 30% of the
  sheet under the ground on the valley layout (gorge walls); following the ground leaves 3%.
- Per row: speed from `dv/ds = (g sin a - f v^3 / 8q) / v` (`friction_factor` 0.2), so the sheet speeds up on
  the steep part and slows on the foot; air 0 above the inception point and towards `0.9 sin a` below it over
  about 1.5 m (the surface whitens right at the inception point; a first build with 5 m left a 16 m main-river
  cascade with its inception at 11 m clear all the way down); it leaves over 6 m, since bubbles rise out more slowly
  than they are drawn in, so the water stays white across a ledge; thickness `q / v / (1 - C)`. Rows every 0.5 m, each
  vertex kept above the rock under it (a ledge's brink between rows 1 m apart cut through the sheet).
- Width and shape across (look fix, 11 Nov; the first build drew a flat strip the width of the wetted lip with
  saw-tooth edges, because its outer columns were 1 to 2 m apart and the river fall shader cut holes along the
  edge with a hard threshold): the water runs `4 sqrt(Q)` m wide (hydraulic geometry of steep channels,
  width about `a Q^0.5`, Leopold and Maddock 1953), at most the wetted lip, centred where the lip shares put it.
  Across it the flow per metre is a parabola, `1.5 q (1 - (2u - 1)^2)`, so the middle is thick and white and the
  sides thin out. Columns are 0.15 to 0.4 m apart, each following the ground, and run `wet_margin` (0.6 m) past
  the water on both sides.
- Own shader (`get_contact_shader_code()`): each vertex carries its distance inside the water's edge. The edge
  wanders with the face (two octaves of noise fixed to the rock, down the face, a share of the half-width), so
  the sheet narrows and widens as it goes down; the water fades in over 15 cm, so no step shows. Past the edge
  the rock is wet in patches: darker and glossy (wet surfaces lose albedo and roughness, Lagarde 2013), drawn as
  a dark, low-roughness veil. White water has fine lumps and thin spots riding the flow; near the margins the
  film is thinner, less white and more see-through. Path tracing uses the same edge as a cut-out and the wet veil
  as partial coverage.
- Spray (`GPUParticles3D`) at each ledge of the record and at the foot, scaled by `0.5 rho Q v^2`: drops, and soft
  camera-facing puffs that rise, spread and fade (the drops alone read as dots from a few metres); a
  `PhysXWaterMist3D` box over the face with a line source along it, only for falls carrying at least
  `mist_min_discharge` (0.2 m3/s): a trickle wets the rock but throws no measurable mist.
- Rivers draw their own falls from their beds. `PhysXRiver3D.fall_exclusions` takes the lips drawn here, so a
  contact fall is not also drawn as a free jet leaving the face.
- `get_contact_falls()` reports per fall `inception_length`, `air_at_foot`, `air_peak`, `impact_speed`, ledges
  and rows. Opt-out: `contact_falls = false`.

## Step 6b: tall plunge falls, the broken column and its veil (12 Nov, second waterfall stage)

Gap: the valley's 338 m fall (Q 3.9 m3/s, 14 m lip) is drawn by its river as the short-fall curtain: a thin,
hard-edged white slab, whole from top to bottom. The scene's mist at its foot is a block with a hard outline.

### What a tall free fall shows

- **The sheet breaks up within metres.** A nappe disintegrates once its surface disturbances reach the core:
  `L_b = 6 q^0.32` m (Horeni 1956, as used by Castillo et al. 2015 and Carrillo 2020). At q = 0.28 m2/s that is
  4 m. Below it the fall is no longer a sheet but clumps and streaks ("comets": a dense head with a trail of
  spray) inside a growing cloud of drops.
- **Clumps slow to their terminal speed.** Air drag `F = 0.5 rho_a Cd A v^2` caps each piece at
  `v_t = sqrt(8 rho_w g r / (3 rho_a Cd))`: about 9 m/s for 2.5 mm raindrop-sized drops (Gunn and Kinzer 1949),
  20 to 30 m/s for decimetre clumps. Speed down the column follows
  `v^2 = v_t^2 + (v_0^2 - v_t^2) exp(-2 g z / v_t^2)`: a 338 m fall lands near 25 m/s, not the free-fall 81 m/s.
  The generator's record already says so (impact 9 m/s for the finest share).
- **The column spreads.** A turbulent jet spreads at about its turbulence intensity, a few per cent of its
  length (Ervine and Falvey 1987), and drag on the smaller drops widens it further; the slowest drops drift with
  the wind by `wind * fall time`. Tall falls read as a widening, wind-bent veil (Yosemite, Angel Falls), whiter
  at the core.
- **Spray and mist.** The impact throws spray at a share of the landing speed; the finest drops stay airborne
  and rise as a cloud (the "waterfall wind" the column drags down spreads along the pool). Mist also leaves the
  column all the way down.

### How others do it

- Film: layered sheet, instanced streak particles and volumes for spray and mist (DreamWorks, "How to Train
  Your Dragon: The Hidden World", 2019 talk on its procedural waterfalls).
- Games: panning meshes for the top, particle streaks (ribbons or stretched billboards) for the broken water,
  sprite or volumetric mist at the foot (UE Niagara setups; realtimevfx "Season" waterfall breakdown).
- No engine ties the break-up height or the column's speed to the flow; hydraulics gives both.

### Design

1. `PhysXWaterfalls3D` takes free falls too (`type` plunge, or `free` true). Rivers drop their own curtain for
   them through `fall_exclusions`, as for contact falls.
2. **Jet.** Columns across the lip follow the projectile from the lip speed. The same sheet mesh and shader as
   the contact falls; air rises to white over `L_b`, and past `L_b` the sheet loses coverage (noise riding the
   flow) until it is gone by about `2 L_b`.
3. **Broken column.** GPU particles launched across the lip width at the break-up point with the jet's speed and
   direction, each with its own terminal speed from a size spread, quadratic drag, a lateral kick of a few per
   cent of its speed, and the weather's wind. Drawn as velocity-stretched soft streaks (white, lit, partly
   see-through), so the column reads as falling water and widens and bends on its own.
4. **Foot.** Spray and puffs at the landing (stage 1's), at the landing speed the drag gives.
5. **Veil.** A `PhysXWaterMist3D` the height of the column with a line source along it plus the foot source,
   so mist hangs along the fall and drifts with the wind. Its box gets soft walls (the density fades to zero
   over the last cells), which also fixes the hard-edged block.
6. **Report.** `get_plunge_falls()`: break-up length, landing speed, column width at the foot, drift.

### Built (12 Nov)

- `PhysXWaterfalls3D.plunge_falls` (on by default) takes the `plunge` records. The record's `top` is the bed cell
  above the drop, which on the valley sits 44 m back from the edge, so the brink is found by walking downstream
  until the ground falls away. The jet leaves at the brink depth 0.715 y_c; its sheet is the contact sheet's mesh
  and shader with `COLOR.a` carrying the unbroken share (1 to `L_b`, 0 at `2 L_b`), torn by noise riding the flow,
  and no wet rock beside it.
- The column is one `GPUParticles3D` with its own particle shader: clumps launched over the break-up zone
  (0.75 to 1.8 `L_b`), terminal speeds 9 to 26 m/s with size, drag `a = g - g |u| u / v_t^2` on the speed
  relative to the air, a 5 % kick, a per-clump eddy (`column_turbulence`) and the WeatherMap3D wind times
  `wind_exposure` (0.3: the column is in its cliff's lee and drags its own air down; at full exposure the
  valley's wind carried it 160 m back into the mountain). The cliff under the brink is sampled at 16 heights,
  so clumps blown against it run down its face instead of through the rock.
- Streaks: a camera-facing quad turned round the velocity, a dense head and a tail of spray. Never thinner than
  1.5 pixels, trading width for opacity (Persson's phone-wire AA), so a far column is a veil, not speckle. Traced:
  stochastic transparency (Enderton et al. 2010), because thousands of faint streak edges used up the four traced
  transparency layers and the column all but vanished under PT.
- A CPU ensemble of 192 clumps runs the same physics for the report and the spray and veil placement.
- Valley fall r1_19m: lip 7.9 m of water at 2.4 m/s, `L_b` 4.8 m, lands at 16.9 m/s mean (free fall 81 m/s),
  slowest clumps 37 s, column 23 m wide at the foot, 9 m of wind drift, 40,000 streaks.
- Veil: `PhysXWaterMist3D.column_height` / `column_share` feed a share of the mist evenly up the column; its rate
  grows with the fall's height (drops stripped all the way down). Every mist box now fades to nothing over its
  last three cells at the sides and top, which removes the hard-edged block.
- Open: GPU cost on the PC (40k quads, alpha blended); the stage 3 work (mist wetting rock, sound).

### Faces that lean into the jet (12 Nov, bug)

The glacial valley's tall fall (338 m) left gaps: a dry stretch under the brink, the column hidden in places, a
stub at the foot. The ground profile down the fall's centre line showed why: the face is not a cliff but a slope of
about 70 degrees (3.5 m down for each metre out), so the free jet (2.5 m/s off the lip, 2.5 m out after a 5 m drop)
is inside the rock within a few metres of the lip, and the column's clumps were pushed out of the face all the way
down, riding just over a heightfield whose drawn mesh can stand in front of them. Real water there keeps contact
with the rock: a horsetail fall, not a plunge. The face search for the column also stopped at 80 m out, so a face
running further out than that read as no face at all.

- At 96 heights down the drop the face's run out from the lip is set against the free jet's,
  `v0 sqrt(2 d / g)` (drag only shortens it). The jet meets the face where the rock stands beyond it at four heights
  in a row, so a rounded brink the water clears does not count.
- Meeting within `2 L_b` or 15 % of the drop: the fall is built as a contact fall from the brink. Further down: the
  column falls free to the meeting height and lands on the rock there, and a contact sheet starts at that point and
  runs to the foot.
- A handed-over sheet fans out down the face at the jet's turbulence rate (3 % of its travel, as the plunge sheet
  spreads), thinner as it widens; the generator's own contact falls keep their width.
- The column's face search reaches the whole run of the fall plus 40 m.
- Valley fall r1_19m: now a 338 m contact fall from the brink, unbroken to the foot.

### Brink, ledges and veil (13 Nov)

- White water stays white: a sheet fed by a run steeper than a river cascade (0.08 over the last 8 m before the
  lip) starts at the equilibrium air for that run and has no clear stretch. Bubbles rise out over metres, not in
  the second the water takes to reach the face; the clear film had drawn a dark gap under the white rapid.
- PhysXRiver3D draws its surface down to brink depth (0.715 y_c, Rouse 1936) before a lip another node draws, over
  4 y_c and at least one section, as at its own falls; it stood at full depth up to the hidden stretch.
- `PhysXWaterfalls3D.surface` (a Landscape3D): with `cliff_relief` the drawn rock stands off the heightfield, so
  each sheet point moves by `get_cliff_point(base) - base` and runs over the ledges; the heightfield clamp is skipped
  where it moved.
- A tall drop handed from a plunge to the rock throws the plunge's foot veil (impact speed, the fanned width, the
  height factor); the face's line source had spread its mist over a 380 m box to almost nothing.
- Hanging valley (0f47d01d): its 389 m fall becomes a contact fall from the brink (face 116 m out over the drop);
  at 0.03 m3/s off a 0.39 km2 catchment it is a thread with no mist, which is right for that flow.

## Sources

- Wood, Ackers and Loveless, General method for critical point on spillways, J. Hydraulic Eng. 109(2), 1983;
  Chanson, Self-aerated flows on chutes and spillways, J. Hydraulic Eng. 119(2), 1993.
- Leopold and Maddock, The hydraulic geometry of stream channels, USGS Professional Paper 252, 1953.
- Lagarde, Water drop 2b: dynamic rain and its effects (wet surfaces), 2013:
  https://seblagarde.wordpress.com/2013/04/14/water-drop-2b-dynamic-rain-and-its-effects/
- Stockdon, Holman, Howd and Sallenger, Empirical parameterization of setup, swash, and runup, Coastal Engineering 53 (2006).
- Battjes, Surf similarity, Coastal Engineering Proceedings (1974).
- Fournier and Reeves, A simple model of ocean waves, SIGGRAPH 1986.
- Malan, Water in Horizon Forbidden West, SIGGRAPH Advances 2022.
- Thurey, Muller-Fischer, Schirm and Gross, Real-time breaking waves for shallow water simulations, Pacific Graphics 2007.
- Mead and Black, Predicting the breaking intensity of surfing waves, Journal of Coastal Research SI 29 (2001).

- Chentanez and Müller, Real-time Simulation of Large Bodies of Water with Small Scale Details, SCA
  2010: https://matthias-research.github.io/pages/publications/hfFluid.pdf
- Chentanez, Müller and Kim, Coupling 3D Eulerian, Heightfield and Particle Methods for Interactive
  Simulation of Large Scale Liquid Phenomena, SCA 2014:
  https://matthias-research.github.io/pages/publications/hybridsim_preprinted.pdf
- Solenthaler et al., SPH Based Shallow Water Simulation, VRIPHYS 2011:
  https://matthias-research.github.io/pages/publications/SPHShallow.pdf
- Ihmsen, Akinci, Akinci and Teschner, Unified Spray, Foam and Bubbles for Particle-Based Fluids,
  The Visual Computer 28 (2012)
- Chanson, air entrainment in hydraulic jumps (University of Queensland reports):
  https://core.ac.uk/download/15116299.pdf
- Fedkiw, Stam and Jensen, Visual Simulation of Smoke, SIGGRAPH 2001 (monotone cubic interpolation
  in semi-Lagrangian advection): https://web.stanford.edu/class/cs237d/smoke.pdf
- Fluid Flux (Unreal shallow-water rivers): https://80.lv/articles/fluid-flux-a-cool-water-simulation-system-for-unreal-engine/

- 80.lv, Crimson Desert's BlackSpace engine features:
  https://80.lv/articles/pearl-abyss-demonstrated-crimson-desert-s-blackspace-engine-tech-advancements
- GamesRadar (via Yahoo), Crimson Desert engine hands-on:
  https://tech.yahoo.com/gaming/articles/saw-dirty-little-secrets-crimson-140000043.html
- VGTimes on Digital Foundry's Crimson Desert analysis:
  https://vgtimes.com/gaming-news/149317-digital-foundry-dazzled-by-crimson-deserts-blackspace-engine-tech.html
- Epic, Water system and water body actors:
  https://dev.epicgames.com/documentation/en-us/unreal-engine/water-system-in-unreal-engine
- 80.lv, Fluid Flux waterfall:
  https://80.lv/articles/real-time-waterfall-simulation-made-with-the-fluid-flux-add-on/
- Malan, Water in Horizon Forbidden West, SIGGRAPH Advances 2022:
  https://advances.realtimerendering.com/s2022/SIGGRAPH2022-Advances-Water-Malan.pdf
- 2Retr0, GodotOceanWaves: https://github.com/2Retr0/GodotOceanWaves
- Vlachos, Water Flow in Portal 2, SIGGRAPH 2010:
  https://www.advances.realtimerendering.com/s2010/Vlachos-Waterflow(SIGGRAPH%202010%20Advanced%20RealTime%20Rendering%20Course).pdf
- Grimes, Making and Using Non-Standard Textures, GDC 2011:
  https://www.hlportal.de/files/GDC2011_BronwenGrimes_NonstandardTextures.pdf
- Flick, Texture Distortion (Catlike Coding): https://catlikecoding.com/unity/tutorials/flow/texture-distortion/
- Mikkelsen, Practical Real-Time Hex-Tiling, JCGT 2022: https://jcgt.org/published/0011/03/05/paper.pdf
- Burley, On Histogram-preserving Blending for Randomized Texture Tiling, JCGT 2019:
  https://www.jcgt.org/published/0008/04/02/paper.pdf
- Yu, Neyret, Bruneton, Holzschuch, Scalable Real-Time Animation of Rivers, 2009:
  https://artis.inrialpes.fr/Publications/2009/YNBH09/ ; Proland river plugin:
  https://proland.inrialpes.fr/doc/proland-4.0/river/html/index.html
- Bousseau et al., Video Watercolorization using Bidirectional Texture Advection, 2007:
  https://core.ac.uk/download/50362841.pdf
- Jeschke et al., Water Surface Wavelets, 2018:
  https://pub.ista.ac.at/group_wojtan/projects/2018_Jeschke_WaterSurfaceWavelets/WaterSurfaceWavelets.pdf
- Unreal water spline metadata:
  https://docs.unrealengine.com/4.27/API/Plugins/Water/UWaterSplineMetadata/index.html ;
  r.Water.MaxFlowVelocity: https://indxzero.github.io/ue544cvarwiki/articles/r.water.maxflowvelocity
- Unity HDRP current map:
  https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.2/manual/water-create-a-current-in-the-water-system
- Crest flow: https://docs.crest.waveharmonic.com/Manual/Simulation/Flow.html
- Arnklit, Waterways (Godot): https://github.com/Arnklit/Waterways
- tessarakkt, godot4-oceanfft (probe buoyancy): https://github.com/tessarakkt/godot4-oceanfft
- Simon Schreibt, River 2k19 (Horizon-style Houdini river): https://simonschreibt.de/gat/river ;
  80.lv, Horizon Zero Dawn procedural rivers: https://80.lv/articles/horizon-zero-dawn-procedural-rivers-wires/
- Ang, The Technical Art of Sea of Thieves, SIGGRAPH 2018:
  https://history.siggraph.org/wp-content/uploads/2022/09/2018-Talks-Ang_The-Technical-Art-of-Sea-of-Thieves.pdf
- Kerner, Water interaction model for boats in video games (Just Cause 3):
  https://gamedeveloper.com/programming/water-interaction-model-for-boats-in-video-games
- Arc Blanc, real-time ocean and solid coupling, 2025: https://www.arxiv.org/pdf/2503.03326
- Tessendorf, Interactive Water Surfaces (iWave):
  https://jtessen.people.clemson.edu/reports/papers_files/Interactive_Water_Surfaces.pdf
- Khronos, KHR_materials_volume:
  https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_materials_volume/README.md
- Epic, Single Layer Water shading model:
  https://dev.epicgames.com/documentation/en-us/unreal-engine/single-layer-water-shading-model-in-unreal-engine
- Schmidt and Budge, Simple Nested Dielectrics in Ray Traced Images, 2002:
  https://escholarship.org/content/qt9h83s3m0/qt9h83s3m0_noSplash_693fb7df0433335e068723e435d6a371.pdf
- Falcor path tracer (nested dielectrics, StandardBSDF):
  https://github.com/NVIDIAGameWorks/Falcor/blob/master/docs/usage/path-tracer.md
- Arnold, transmission and nested dielectrics:
  https://help.autodesk.com/cloudhelp/ENU/AR-Core/files/ac-shading/ac-surface-shaders/ac-standard-surface/ac-transmission/arnold_user_guide_ac_transmission_ac_nested_dielectrics_html.html
- Walter, Marschner, Li, Torrance, Microfacet Models for Refraction through Rough Surfaces, 2007.
- Pope and Fry, Absorption spectrum of pure water, Applied Optics, 1997.
- Yang and Ouyang, Real-Time Ray Traced Caustics, Ray Tracing Gems II ch. 30, 2021:
  https://developer.download.nvidia.com/ray-tracing-gems/rtg2-chapter30-preprint.pdf
- Gruen, Ray-Guided Volumetric Water Caustics in Single Scattering Media with DXR, Ray Tracing Gems
  ch. 14, 2019.
- Hanika, Droske and Fascione, Manifold Next Event Estimation, EGSR 2015.
- Blender manual, Cycles shadow caustics (MNEE): https://docs.blender.org/manual/en/latest/render/cycles/object_settings/object_data.html#caustics
- Jensen, Realistic Image Synthesis Using Photon Mapping, 2001.
- Epic, Water body actors (river spline, landscape carving):
  https://dev.epicgames.com/documentation/unreal-engine/water-body-actors-in-unreal-engine
- Crest, water bodies and water inputs: https://crest.readthedocs.io/en/4.20/user/water-bodies.html ;
  https://crest.readthedocs.io/en/4.20/user/water-inputs.html
- BeamNG river editor: https://documentation.beamng.com/world_editor/tools/river_editor/
- Torque 3D river editor:
  https://docs.torque3d.org/for-designers/editors/world-editor/spline-based-tools/river-editor
- Peytavie, Dupont, Guérin, Cortial, Benes, Gain, Galin, Procedural Riverscapes, CGF 2019:
  https://www.cs.purdue.edu/homes/bbenes/papers/Peytavie19CGF.pdf
- Génevaux, Galin, Guérin, Peytavie, Benes, Terrain Generation Using Procedural Models Based on
  Hydrology, ACM ToG 2013: https://www.cs.purdue.edu/homes/bbenes/papers/Genevaux13ToG.pdf
- Kipfer and Westermann, Realistic and Interactive Simulation of Rivers, Graphics Interface 2006.
- Chow, Open-Channel Hydraulics, McGraw-Hill 1959 (Manning's equation, divided-channel method).
- Leopold and Maddock, The Hydraulic Geometry of Stream Channels, USGS Professional Paper 252, 1953.
- Rosgen, A Classification of Natural Rivers, Catena 22, 1994.
- Dunne and Leopold, Water in Environmental Planning, 1978.
- Crest underwater (MIT): https://github.com/wave-harmonic/crest (UnderwaterRenderer,
  UnderwaterEffectShared.hlsl, OceanReflection.hlsl ApplyReflectionUnderwater)
- Unity HDRP, underwater view:
  https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/water-underwater-view.html
- Epic, FUnderwaterPostProcessSettings:
  https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/Water/FUnderwaterPostProcessSettings
- tessarakkt, godot4-oceanfft OceanEnvironment.gd: https://github.com/tessarakkt/godot4-oceanfft
- Boujie Water Shader: https://github.com/Chrisknyfe/boujie_water_shader
- Ben K, Godot waterline shader: https://mcspider.codeberg.page/godot-waterline-shader.html
- Blender Cycles, volume stack initialisation from the camera (kernel/integrator/volume_stack.h).
- Pharr, Jakob, Humphreys, PBRT 4th ed., 11.3 Media (camera medium).
- Rouse, Discharge characteristics of the free overfall, Civil Engineering 6, 1936; Chanson, The Hydraulics
  of Open Channel Flow, 2nd ed., 2004 (free overfall, nappe flow).
- Ervine and Falvey, Behaviour of turbulent water jets in the atmosphere and in plunge pools, Proc. ICE 83,
  1987; Ervine, Falvey and Withers, Pressure fluctuations on plunge pool floors, J. Hydraulic Research 35, 1997.
- Castillo, Turbulence and break-up length of rectangular falling jets (Horeni 1956 `L_b = 6 q^0.32`),
  IAHR 2006; Carrillo, Castillo et al., Water 13(11) 1593, 2021: https://www.mdpi.com/2073-4441/13/11/1593
- Bagar, Scherzer and Wimmer, A Layered Particle-Based Fluid Model for Real-Time Rendering of Water, EGSR 2010:
  https://www.cg.tuwien.ac.at/research/publications/2010/bagar2010/bagar2010-draft.pdf
- Malan, Real-time water in Horizon Forbidden West, SIGGRAPH 2022 Advances:
  https://advances.realtimerendering.com/s2022/SIGGRAPH2022-Advances-Water-Malan.pdf
- Cox and Munk, Measurement of the roughness of the sea surface from photographs of the sun's glitter, JOSA 44, 1954.
- Flügge, Realtime GPGPU FFT ocean water simulation, TU Hamburg-Harburg, 2017.
- Donelan, Hamilton and Hui, Directional spectra of wind-generated waves, Phil. Trans. R. Soc. A 315, 1985.
- Hasselmann, Dunckel and Ewing, Directional wave spectra observed during JONSWAP 1973, J. Phys. Oceanogr. 10, 1980.
- Horvath, Empirical directional wave spectra for computer graphics, DigiPro 2015:
  https://dl.acm.org/doi/10.1145/2791261.2791267
- Bouws, Guenther, Rosenthal and Vincent, Similarity of the wind wave spectrum in finite depth water (TMA),
  J. Geophys. Res. 90, 1985.
- Unity HDRP Water System, simulation bands: https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/water-water-system-simulation.html
- Ang, Catling et al., The Technical Art of Sea of Thieves, SIGGRAPH 2018 Talks.
- Fenton and McKee, On calculating the lengths of water waves, Coastal Engineering 14, 1990.
- Zhao, A fast sweeping method for eikonal equations, Math. Comp. 74, 2005.
- McCowan, On the highest wave of permanent type, Phil. Mag. 38, 1894; Dean and Dalrymple, Water Wave Mechanics
  for Engineers and Scientists (shoaling, refraction, breaking).

## Raster seabed fade with depth (12 Nov)

The showcase valley's sea is a shelf that deepens from the beach to about 17 m at the end of the measured seabed
(the generator's world rectangle). In raster the sea surface had a fixed alpha (`water_color.a`), so the shelf
showed through it at every depth: a pale, glint-free band along the coast that stopped in a straight line where the
seabed ends and open sea begins. The path tracer already absorbs light along the path through the water (its
`pathtraced_absorption` medium).

Fix (raster only): the surface's opacity follows Beer-Lambert transmittance of light from the bed, down and back
up along the view, `T = exp(-sigma d (1 + 1 / mu))`, with `sigma` the mean of `pathtraced_absorption` (so raster
and path tracing fade the bed alike), `d` the still-water depth and `mu` the cosine of the view to the vertical.
Alpha goes from the water's own value over the shallows to opaque where the bed is gone. The swash film and the
waterline's cut-out are unchanged. Same technique as depth-based water opacity in UE's single-layer water and
HDRP's water (absorption distance).

## Every water body takes shadows (15 Nov, bug)

Paulo saw the river under the big fall stay bright in the cliff's shadow. In raster the open water of PhysXRiver3D
and PhysXWaterSurface3D (lakes, the sea) is drawn as emission, its own bounded look: lit as a whole PBR surface
and blended over the lit floor it had blown out. But the sun's share of that emission (the glitter's GGX lobe and
the sun's light on the body colour) came from uniforms, so no shadow map, terrain shadow or cloud projector ever
reached it. Foam, wet sand, the contact sheets, the plunge columns and spray were already lit as surfaces and took
shadows; the path tracer traces its own shadows for all of them.

- How engines do it: water shaders take the main light's shadow attenuation for the sun specular and the
  sunlit part of the scattering, and keep the sky reflection unshadowed (Unity HDRP water samples the directional
  shadow for its specular and its scattering; UE's single-layer water applies the directional light's shadow to
  its direct lighting while reflections come from captures and SSR).
- Built: the sun's two terms move to light(). The fragment hands the body colour's weight, the glitter's normal,
  weight and roughness (widened by the screen derivatives there, since light() has none) to light() through
  varyings; light() adds them for the directional light under `ATTENUATION` and `LIGHT_COLOR`, which carry the
  shadow maps, the light's exposure normalisation and the cloud projector. The sky's share of the body light and
  the mirrored sky stay in the emission, since water in shadow still mirrors the sky. Foam keeps a Lambert term in
  the same light().
- Under 0.6 cloud cover the sea now darkens under the cloud shadows like the beach beside it.

## Shadows in the water (15 Nov, bug)

With the camera under the water, the raster light scattered in the water toward the eye was the sun's
everywhere: a bay under a cliff, or under a cloud shadow, glowed as if lit. The surface and the bed took their
shadows (#286 and the scene's own lights); the medium between them did not, while the path tracer lit it only
where the sun reached.

How others do it: Crest reads the shadow maps into its own data before the transparent pass and uses a soft
term for the scattering in the volume; Unreal's Single Layer Water leaves its medium unshadowed (its docs say
moving under the water projects no shadowing) and relies on Volumetric Fog for shafts; froxel fog (Wronski
2014, Hillaire 2015) is the general answer, but Godot's fog density and absorption are grey, and water's
absorption is strongly per channel, so the medium stays in our own pass.

What we build: a spatial stage function, `sun_visibility(world_position)` (vec3), the first directional
light's shadow (one hardware PCF tap from the cascade over the point) times its projector (the cloud shadow),
at any point; Forward+ and Mobile read the shadow atlas, Compatibility returns 1. The underwater pass marches
the sun's share over the near water (24 steps, about five mean free paths), each step lit as far as the
light reached where its refracted ray entered the water (the shadow map holds the shadow above the surface;
beneath it the refracted ray bends away from the map's), integrated in closed form within the step, and
jittered per pixel and frame (interleaved gradient noise, Jimenez 2014). The camera-to-surface stretch seen
from below and the foam's sun from below take the same light.

Left for later: the sky's share is still unoccluded (a cliff hides part of the sky too; the terrain's sky
map could be read here), and an underwater rock's own shadow in the medium (the march reads the light at
the surface only).

## Light shafts through the waves (22 Dec, visual gap backlog)

Under the water the raster medium was lit evenly between shadows: the waves' focusing showed on the bed
(the caustics map) but not in the water above it, where it draws the moving shafts every underwater shot
has. The path tracer gets them from its own medium (refracted shadow rays through the real surface).

Research (latest first; no 2024-2026 talk or paper on raster underwater shafts turned up):
- Unity HDRP 17.2 and Crest (2025 docs): caustics on surfaces only, from a texture with a focal or
  "virtual plane" depth; nothing in the water volume. Unreal 5.x Water: shafts only from Volumetric Fog with
  the light's shadow, without the waves' focusing.
- Yang and Ouyang, "Ray-guided volumetric water caustics in single scattering media with DXR" (Ray Tracing
  Gems II ch. 30, 2021): refracted rays from a light-space map, their bundles turned into volume light.
- Prast 2013 (TU Wien thesis, light shafts and caustics), Ernst, Akenine-Moller and Jensen 2005
  (interpolated warped caustic volumes), Iwasaki, Dobashi and Nishita 2002 (illumination volumes for
  underwater optical effects): the shaft is the volume swept by a refracted ray bundle; its irradiance is the
  bundle's area at the surface over its area at depth.
- Our caustics map (step 2 above, after Evan Wallace's WebGL water, 2011) already holds that ratio per
  texel at one reference depth.

What we build (raster, `PhysXWaterSurface3D.underwater_caustic_shafts`, off by default): the shadowed march
(24 steps) multiplies each step's sun by the focusing at that point. To first order the bundle's area
changes linearly with the slant distance s along the refracted ray, so with R the map's ratio at the
reference slant s_ref the ratio at s is 1 / |1 + (s / s_ref)(1 / R - 1)|: 1 just under the surface,
sharpening to R at the reference depth and past a focus beyond it, the same ray's value all along, which
is what stretches the pattern into shafts along the sun. Capped at 64 like the map, faded where the bed
lookup fades (the map's edge and the grid's last eighth, and from 3 to 8 reference depths down, where the
sun's 0.53 degree disc blurs the pattern, as the bed lookup already assumes). One texture read per step, inside the existing march and its budget (0.5 ms fog); nothing
changes when off.

Checked (22 Dec, lavapipe, water_surface bench): in the 3 m shallows (`--view=submerged`, `--view=up`) the shafts
are faint, a few levels at most, since the in-scattered sun is a small share of a short path; 8 m down in open sea
(`--view=deep`) they show plainly, fanning up toward the sun. The per-pixel jitter of the march leaves a fine dot
pattern that TAA resolves.

Path tracer (`rendering/pathtracing/caustics_volume`, off by default). Before it the path traced frame of
`--view=deep` had no shafts: the caustics map (raytracing_caustics_inc.glsl) holds the bent-over-straight ratio where
photons land on a surface, a point in the water only read it at the landing depth, the water's own sun light
(rt_volume_direct) never read it at all, and open sea with no floor got no map.

Research (latest first): no 2024-2026 paper or engine release does volumetric water caustics in a path tracer
that we found; HDRP 17 and Crest draw caustics on surfaces only. The established methods are beam volumes:
adaptive beam tracing (Liktor and Dachsbacher, I3D 2011: light-space grid of beams, in-scattering accumulated per
beam) and ray-guided volumetric water caustics (Gruen, Ray Tracing Gems 2019 ch. 14: each water triangle and the
triangle its refracted rays land on bound a beam, its compression ratio a(top) / a(bottom), in-scattering accumulated
over tessellated beam hulls; 2.1-4.6 ms on a 2080 Ti), and photon beams (Jarosz et al. 2011) in offline renderers.

What we build: a column map over cascade 0's square (256 texels, three slots, 4 uints a texel: bent, straight, and
the straight photons' surface and landing depths; 3 MiB). Each sun photon that enters water already traces its bent
and straight landings; both twins are also deposited at one depth below the surface, 2 m or the nearer of their
floors, so the ratio there is the beam's compression at that depth. A point in the water, in the medium's sun light
and in every sun light under water, reads the landing map first (floors, unchanged) and else the column map, with
the beam's area linear in depth between the surface and the map's depth (the same 1 / |1 + (s / s_map)(1 / R - 1)|
as raster, Gruen's beam evaluated per point). Fades from 6 to 16 m down. No rays added.

Checked (22 Dec, lavapipe, `--view=deep`, 8 spp): shafts fan up toward the sun as in raster; the frame's mean moved
by less than 1%. They cover the caustics square (`caustics_area`, 16 m by default) around where the camera looks;
past it the water takes the plain sun.

## Bubbles (22 Dec, visual gap backlog)

Under the water nothing rose: no trail behind a swimmer or a boat, no burst where something fell in. The plume
under whitecaps is drawn by the water shader as milkiness (`bubbles_under`); single bubbles were missing.

Research (latest first): shipped open worlds show bubbles as particles emitted by swimmers, divers, hulls and
splashes (no 2024-2026 talk on how; the backlog item notes divers' and boats' trails). The physics is old and
measured:
- Where air is trapped: Ihmsen et al. 2012 (Unified Spray, Foam and Bubbles) spawn trapped air where the water's
  relative velocity is high and kinetic energy large; for a body breaking the surface that is the Froude onset our
  white water already uses (`WaterBodyContacts::foam_for`, Ageorges et al. 2019).
- Size spectrum under breaking waves: Deane and Stokes 2002 (Nature 418): count per radius goes as a^-3/2 below the
  Hinze scale (about 1 mm, fragmentation by turbulence stops) and a^-10/3 above it.
- Rise speed (Clift, Grace and Weber 1978; the 2025 review Gas bubble dynamics, arXiv 2501.02988): natural water carries
  surfactants that make small bubbles' interfaces rigid, so they rise like solid spheres (Schiller and Naumann
  1933 drag): about 0.1 m/s at 1 mm across, 0.2 m/s at 2 mm. Larger ones deform, and Mendelson's 1967 wave
  analogy sqrt(2 sigma / (rho d) + g d / 2) takes over (0.23 m/s at 5 mm, 0.707 sqrt(g d) for caps, Davies and
  Taylor 1950). We take the smaller of the two.
- Growth on the way up: Boyle, r ~ p^-1/3 (a bubble from 10 m comes up 26% wider).
- Breath: 15 breaths a minute and a 0.5 L tidal volume at rest, compressed to the depth's pressure. A breath is
  metered by volume, so its bubbles are drawn by the volume they carry (the spectrum times a^3): a few hundred,
  most of the air in the centimetre ones.
- Look: an air pocket seen from water reflects totally past 48.6 degrees from its axis (silver rim), and lets the
  view through its middle.

What we build: `PhysXWaterBubbles3D`, one GPUParticles3D per water body, emitted from the CPU (`emit_particle`)
for bodies breaking the surface (`entrainment_rate`), falling in (`entry_bubbles` and the cavity's air while it
sinks), PhysXBoat3D propellers (`propeller_rate`) and bodies with the meta `bubble_breath`. Each particle carries
its time to the surface, radius and rise speed; the particle shader grows it by Boyle and retires it at the
surface. The draw mesh is a small sphere with water-side Fresnel as a mirror and the see-through share hashed away
(discard), so raster and the path tracer draw the same bubbles. The rates per area are not measured (no source
gives bubble counts per body); they are settings. Cost: a few thousand ten-segment spheres, inside the 0.1 ms
budget. Left out: the zigzag of millimetre bubbles (path instability above Re about 600) and bubbles from
plunging breakers, which the plume shading covers.

Check (22 Dec, submerged bench, flat white bubbles so only coverage differs): raster at 960x540 and at 2x
downsampled agree (column excess 107k and 85k). The path tracer first drew 27k with the upper column missing:
with dynamic compaction on, the bubbles' BLAS was only refitted, and a bubble born after the last build (a
collapsed triangle at build time) was never hit. A `rt_blas_rebuild` switch on the draw shader drew the full
column (86k). The engine now rebuilds every particle system's BLAS each frame with dead particles left out as
inactive (NaN) triangles (issue 642), so the switch was dropped. Checked without it (23 Dec, lavapipe with
#705): a minimal scene's 4 m column covers the same as with dead particles collapsed, and on this bench, with
the bubbles flat red in clear water, the path traced column runs unbroken to the surface as it did with the
switch. Compare colour, not brightness, across builds: flat bubbles and their background changed brightness in
between. Lit, raster's bubbles first read about four times the path tracer's: raster's mirror reflected the
radiance map of the sky above the water. Raster now reflects the water's own light field in closed form, from
the light and medium the underwater pass uses (uw_inscatter): single scattering along the reflected ray, then at
the surface Snell's window (the sky through the surface, Fresnel from below, radiance raised n^2) or past it the
surface's total internal reflection of the water below. Without the sun that gives 7.9k on the column against
the path tracer's 10.4k (32 spp, noise about 3k). The sun is added as a glint: a normalised spherical Gaussian
around the refracted sun, widened by the normal's spread over the pixel (Kaplanyan et al. 2016), weighted by the
Fresnel at the half vector, so a sub-pixel bubble shows a mirror sphere's average E F(h) / 4 pi. With it the
column reads 34k: sunlit bubbles sparkle. The path tracer shows no sun on the bubbles at all, also at roughness
0.06 where it samples the sun directly (issue 648), so on this point raster is ahead of it.

## Clear water you can see into, shadowed (15 Nov, research for Paulo)

Paulo: water should be partly transparent and shadow itself, for instance on a beach (examples he pointed
at: Derelicts, an indie survival game on UE5, and FluidNinja LIVE 2 for UE5).

Where we are. The path tracer already does this physically: the surface refracts, the water absorbs per
channel, scatters, and every ray to the sun is a shadow ray, so a beach shows the sand through the
shallows, a cliff's shadow darkens the water body and the bed under it, and caustics form. The raster
surface is an alpha-blended tint over the bed (an early version that read the screen texture blew out, and
alpha blending replaced it), so on the water bench the raster shallows read milky where the path tracer
shows clear water over sand, and a shadow across the water only darkens the surface's sun terms (#286),
not the water below it. The underwater passes since read the screen texture without trouble.

What others do:
- Unreal, Single Layer Water: a pass after the lighting reads the scene colour and depth behind the
  surface and applies a homogeneous medium (absorption and scattering per channel in 1/m, Schlick phase).
  Its docs say the medium projects no shadowing; shafts come from Volumetric Fog. Studios on it (Photon
  Water, LightSpeed) add their own underwater volumetric lighting.
- Crest (Unity): refraction off the camera colour texture with per-channel depth fog, subsurface terms for
  the sun, and the shadow maps read into its own data before the transparent pass: a hard term that blocks
  the specular and a soft term for the scattering in the volume, tinted by a shadow colour. Caustics from a
  texture with a focal depth.
- HDRP water: refraction with a maximum distance, absorption distance, scattering from ambient, height,
  displacement and the direct light; caustics that take the directional light's shadow.
- Fluid Flux 2 (UE5, the beach demos): shallow-water simulation blended with wave profiles near the shore,
  listed features include wave shadow.
- Real-Time Underwater Spectral Rendering (Monzón et al., Eurographics 2024): spectral attenuation and
  scattering for underwater, the reference for per-channel colour.

Proposal (raster; the path tracer needs nothing):
1. See-through water: the surface reads the scene behind it (colour and depth), offset by the refracted
   ray, and dims it per channel by Beer-Lambert over the real path through the water (down to the bed and
   back along the view), adding the scattered light; the Fresnel reflection on top. Shallows show the sand,
   deep water turns to the water's own colour, both matching the path tracer.
2. Shadows in the water from above: the scattered light marched along that refracted path with
   `sun_visibility` (as under water, #287), so a cliff's or a cloud's shadow darkens the water body itself.
3. Waves shadowing: the displaced surface casts the sun's shadow onto the troughs and the bed (and the
   caustics take the shadow maps, as HDRP's do).

Step 1 built (15 Nov): `clear_water` (shader parameter, on). The open surface seen from above reads the screen
behind it at the refracted point (the bed's depth from the solver's seabed, else from the screen; a point
showing something in front of the water halves the offset twice, then takes the straight pixel) and passes
it through the medium: the bed's light dimmed on its way down (as the underwater pass does) and along the
refracted path, plus the sun and sky scattered along it, the sun's as far as `sun_visibility` lets it
reach the surface. The path length follows the solver's seabed, not the screen's depth, which jumped from
pixel to pixel where the waves bend the offset (a stepped edge across the shallows). The open water's own
sun body term (#286) is off in this mode, its sun being inside the medium's light; glitter, reflections,
foam and wet sand are as before. The light in the water is now set every frame (also in the editor), not
only near the camera. Rivers follow.

Step 1b (15 Nov): rivers too. The clear-water code moved into water_raster_reflections.h
(`water_clear_through`, with `water_light_in_water` deriving the refracted sun and the sky's radiance from the
raster reflection uniforms both shaders already share), and PhysXRiver3D's shader uses it with the ribbon's
own depth for the bed (`clear_water`, on). The waterline's foam lace (edge_foam) now shows as the thin line it
was meant to be; under the old tint's low alpha it was barely visible.

Step 2 (15 Nov): shadows in the water from above. `water_clear_through` marches the sun's scattered light
along the refracted path (12 steps over about four mean free paths, jittered per pixel and frame), each
step lit as far as its refracted sun ray entered the water (`sun_visibility`), as the underwater pass does.
A shadow across deep water now darkens the water body itself; on the bench's open sea the raster colour
now matches the path tracer's (median 58/109/107 against 45/112/116). Shallow water shows little change:
there the bed's own light, already shadowed, dominates.

27 Dec: 4 steps instead of 12, along the whole path, ending where equal shares of the light have been scattered
(distance sampling by transmittance: Kulla and Fajardo, "Importance Sampling Techniques for Path Tracing in
Participating Media", EGSR 2012). Each step is integrated in closed form, so unshadowed water gets the same light from
any number of steps; even ones gave the first about a third of it, equal shares give each a quarter. On the ship example the
picture stays within 49 dB of the 12 steps in its worst 128 px block (two shots of the same frame: 50.5 dB), and Arm's
compiler counts 183 cycles of maths for a surf pixel on Mali-G68 where it was 220.

Step 3 (15 Nov): waves shadowing themselves. `wave_shadows` (on): from each surface point the sun's ray is
marched over the resting heights (6 jittered steps, far enough to climb 2.5 m); the length it spends inside
crests in front dims the sun on foam and wet sand (Beer-Lambert) and removes the glitter on the lee sides
(heightfield self-shadowing, as relief mapping's: Policarpo and Oliveira 2006, Tatarchuk 2006). Subtle on
the bench's chop; it matters with swell at a low sun. Cost: six height lookups per pixel of water.
Since 27 Dec only pixels whose result can show march: foam, wet sand, water that is not clear, and the glitter's own lobe
(past exp(-7) of its peak nothing is left to dim). Same picture to 1 of 255.
Raster caustics are not part of this: the caustic map (water_caustics_map.glsl) stores a tone-mapped
focusing excess, not an energy-conserving ratio, and nothing draws it in raster today; making it physical
first is its own piece of work.

Found on the way (bug): the surface lies on the ground as a swash film wherever the ground stands above
it, so over a block standing out of the water the mesh's triangles were drawn up its faces from the
waterline to its top (dark teeth, raster and path traced). The film now lies only on ground less steep
than about 35-50 degrees (the slope of the seabed texture over 0.7 m).

## Storm seas (15 Nov, research for Paulo)

Paulo asked for bigger open-ocean waves, as in Sea of Thieves and Black Flag, and then for parity with
FluidNinja LIVE 2's beach and landscape water. Order picked: storm seas, raster caustics, live shallow water
on terrain, then a world wet map and bodies pushing water by their shape.

**What those games do.**
- Sea of Thieves (Ang et al., "The Technical Art of Sea of Thieves", SIGGRAPH 2018 talks): a Tessendorf FFT
  ocean. Crest colour from a wave peak mask taken from the choppy displacement (thin peaks have shorter
  light paths), mixed by view angle and sun direction. Foam at peaks and around objects (depth buffer),
  blurred over frames with feedback; more foam in storms. Shallow-water splashes from a GPU shallow-water
  solver (Mei et al. 2007).
- Assassin's Creed III and IV (fxguide 2012 and 2013; Ricour, Game Developer 2013): Tessendorf FFT tiles
  projected from the camera. Sea states follow the Beaufort scale 0-12: each level sets the waves' surface
  scale, height scale, choppiness and foam decay (foam keyed at 0, 3, 7 and 12). Crests lit by a cheap test
  of view, sun and slope so back-lit crests look thinner and brighter. Spray from depth probes along the hull.
  No separate rogue-wave model: storms are the higher Beaufort levels.
- FluidNinja LIVE 2 (manual 2.06): a 2D fluid solver painted by moving objects (bones, mesh distance fields)
  that drives the water mesh, a wet map with fade-out, and caustics. Water follows the landscape's height
  gradient, fills pits and follows river splines. No breaking surf, foam particles or open-ocean storms.

**What we have.** Four FFT cascades of a fetch-limited JONSWAP/TMA spectrum, directional spreading with
swell, choppiness, whitecap cover steered to Monahan's fit, shore breakers, spray off lips, the weather's
wind (`follow_weather`).

**Finding: storm height.** At 22 m/s over 500 km of fetch the bench sea measured Hs 2.8 m, against about
8 m from JONSWAP. The cause is `depth`, 3 m by default: the spectrum's TMA factor treats the whole sea as
3 m deep and holds the long waves down. With `depth` 80 the same storm measures Hs 7.8 m. Open sea needs
its real depth; the bench's new `--view=storm` (and `storm_sun`) sets a deep gale with no floor.

**Built (15 Nov).**
- Foam streaks: from Beaufort 7 to 9 (14 to 22 m/s) fading foam breaks up along the wind (lace stretched
  ten to one) and trails downwind of its patches, each third-of-a-metre lane by its own distance so the
  trails read as lines (the finest cascade's foam only: the long cascades' metre-wide cells smear).
  Shader uniforms `foam_streaks` and `foam_streak_dir`, set from the wind.
- Crest spray (spume): `crest_spray` (on), `crest_spray_amount` (6000). Every fourth physics tick, 384
  resting points within 40 m of the camera (none nearer than 8 m) are tested with the summed cascades'
  Jacobian on the CPU readback, as the shader's whitecaps; folding ones become emission points for droplets
  thrown downwind at a quarter to half the wind speed, rising 0 to 1 at Monahan et al.'s (1986) and Andreas's
  (1998) spume onset, 9 m/s, full by 20 m/s. Drawn with the surf spray's droplet. Cost on the cloud CPU:
  0.14 ms a physics frame.
- Whitecap steering: the threshold starts from a fit of the bench's converged thresholds against the wind
  (6 m/s 0.729, 9 0.747, 12 0.761, 15 0.779, 18 0.797, 22 0.824: 0.694 + 0.0059 U) and follows wind changes
  by it; the measured cover (persistent foam, filling as 1 - exp(-t / persistence) after a start) is divided
  by that fill before steering. Before, a storm's cover overshot to 21% against a 14.5% target for seconds.
- Ocean height, displacement and derivative textures are created cleared (were undefined until a cascade's
  first step).
- Second pass (docs declined the first pair: at slider size the two halves looked the same; the streaks
  were only the fading whitecap foam drawn out, and 2 to 4 cm droplets vanish past a few metres).
  Spume puffs: the crest emitters also feed soft camera-facing blots 1.2 to 3.5 m across with ragged
  noise edges, an eighth as many as the droplets, thrown nearly flat downwind at 0.2 to 0.4 U, held low
  (gravity 2.5 m/s^2, damping 1 to 2), growing and thinning over 2 s, lit from behind; the falls' spray
  puffs' technique. Windrows: value noise stretched about fifty to one along the wind (filaments a
  third of a metre across, tens of metres long, wandering by a slow noise), cut high and gathered into
  bands, over the whole sea at foam_streaks; past where a filament is under a pixel (2 mrad footprint
  from the grid centre, since the vertex stage calls foam_at_with and has no derivatives) it fades to
  its mean cover. Bench `--view=storm_low`: 3.5 m up looking downwind at 20 m/s. The puffs face the
  camera by `render_mode billboard_particles`, which the path tracer also honours (a vertex() billboard is
  not run for traced particles: they showed as flat bright rectangles; the falls' puffs had the same bug).
- Third pass (docs: the windrows ran as smooth unbroken ribbons in one half of the frame, cut off along a
  hard line by the banding noise, and the whitecaps looked smaller with streaks on). Windrows now: three
  octaves stretched about thirty to one (filaments about a quarter metre across), broken along their
  length every few metres by a second noise, and only gently denser in places (0.6 to 1, no band that
  ends). The whitecaps' lace is no longer stretched along the wind (that thinned them in a gale); the
  streaks carry their own structure. `foam_streaks` is a material uniform the node sets from
  `wind_speed` (smoothstep 14 to 22 m/s), not a property.

**Tried and dropped.** The sun's path in the water traced to the real surface toward the sun (a crest with
the sun behind it lit through its thin top, the effect Sea of Thieves and Black Flag fake with a peak
mask): no visible change on the clear open sea in raster (mean difference 0.05/255) and none to match in
the path tracer either; the water is too clear for a few metres of path to show. Not worth four extra
height lookups a pixel.

**Fixed (15 Nov).** In a storm's first second wide white patches showed and cleared within about two
seconds. Not the persistent foam (each cascade's cover stayed under 1% from the start) but the material's
crest foam, the Jacobian of the summed cascades: the cascades' Gaussian draws were seeded by mode index
alone, and every extra cascade carries the same index band (4 to 24) on a tile `wave_cascade_ratio` times
larger, so the cascades were scaled copies of one field. At the start their slopes added in phase and the
sum read as folded; the long waves drifted apart over a couple of seconds. The banded cascades now salt the
seed with their tile size (independent draws, as the random-phase model asks; Tessendorf 2001). Bench
storm view, mean brightness of the sea at frame 8: 120 before, 36 after (90 frames: 88 either way). The
first cascade keeps its draws, so a one-cascade sea is unchanged; multi-cascade seas show different (equally
likely) waves.
Bigger, steeper storm waves than the spectrum gives are an art choice: `wave_amplitude` 1.6 and `choppiness`
1.4 give the Black Flag look on the bench.

## Raster caustics (15 Nov, FluidNinja parity step 2)

The light-space caustics map (water_caustics_map.glsl) has been drawn since the first water pass but stored
a tone-mapped "excess light" in 8 bits and had no reader; the bed under clear raster water was lit evenly.

**Established technique.** Wallace's WebGL Water (2011) and Unity HDRP's water system (2022.2) both rasterise
the surface's grid refracted onto a plane a fixed distance under it (HDRP's "virtual plane distance") and
read the ratio of a triangle's area before and after as the light's concentration there, summed with
additive blending; HDRP then scales the lit underwater scene by it. Caustics mapping (Shah, Konttinen and
Pattanaik 2007) is the same splat taken from the light's view onto real receivers. Crest scrolls a
painted caustic texture by a focal depth (not physical). Our map is already the first kind, with an
orthographic light-space projection like a shadow map, so any receiver can look it up.

**Built.**
- The map stores the physical ratio: R = irradiance at the reference depth over a flat surface's (1 even,
  0 none, up to 64 at a focus) in RGBA16F, G the water mask. Receivers read R + (1 - G), so dry texels
  read 1.
- The ocean's heights in the map are read at world positions (they were read relative to the map's centre,
  so the pattern was out of phase with the drawn waves wherever the centre was not a whole tile away).
- The map follows the scene's sun (the light the water is drawn with); `caustics_sun_direction` only
  when no sun is up.
- Clear water reads it: the bed point seen through the surface goes back up its refracted sun ray and down
  to the reference depth, and the map's ratio scales only the sun's share of that bed's light (the sun
  over sun plus sky after both have crossed the water down to it), times sun_visibility there, so shaded
  beds and the sky's light stay as they were. `caustics_reference_depth` sets where the pattern is sharpest.
- The map's ocean heights are read with a cubic B-spline (Sigg and Hadwiger, GPU Gems 2 ch. 20, four
  bilinear taps): bilinear heights have one slope per texel and focused the light onto the texel edges as
  a square grid.
- Only the first ocean cascade and the ripples shape the map (longer cascades barely focus at a few metres).

**Drawn only where it is seen (23 Dec 2026).** On a 4090 the maps of a sea and its lakes took 1.5 to 2.1 ms a frame in a
valley view that shows none of that water. The principle is Unreal's virtual shadow maps': the pixels of the depth
buffer say what has to be drawn. HDRP's manual (17.2) says nothing on skipping hidden caustics, and no newer talk or
shipped game on it was found.
- `RendererRD::VisibleDraws` (Forward+): after the opaque pass, a compute pass tests every pixel's segment from the near
  plane to the opaque depth against a box round the water each map lights, and writes the map's indirect draw
  arguments, empty when no pixel sees into the box. The test and the draw are in the frame that reads the map, so there
  is no readback and no stale map.
- The box is the map's grid (or the simulated square, if the water ends there) plus the sideways shift of the view and
  the sun down to 8 reference depths, where the pattern has faded.
- A map already drawn since the last step is not drawn again for the next view or frame.
- `get_caustics_texture()` hands the map to others, so from then on it is drawn every step. The Mobile renderer also
  draws it every step.
- Bench `docs/bench/water_visible`: a pool behind a wall draws nothing, and the first frame past the wall is the same,
  bit for bit, as with the map drawn every step (also with 4x MSAA and at scale 0.67).
- A path traced view whose trace peels no transparency layers draws the water in the transparent pass after it, so the
  same test runs there, against the traced depth (bench `--pt`). So it does for what the camera is under water in. Until
  the first draw the map holds even light.

**Water at rest while no view sees it (23 Dec 2026).** On a 4090 the raster valley (1920x1080) spent 1.4 ms a frame on
waves, foam and wet sand of a sea and lakes that its view hardly shows. What newer engines do:
- Crest 5 (release notes 5.4 to 5.10, 2024 to 2026) drops all its passes when no water chunk is visible, and the wave
  generation dispatches of culled water with them.
- Unreal culls its water mesh by occlusion queries (`r.Water.WaterMesh.OcclusionCulling`), whose answers come frames
  late, so tiles can pop in. Assassin's Creed Shadows' render graph (REAC 2025) skips passes whose producer says they
  have nothing to make. No newer shipped game with published water timings was found.

Here (`physics/physx_3d/water/rest_when_unseen`, on, Forward+ with per-frame stepping):
- A surface rests once no view has seen it for 30 frames, nobody outside has read it steadily for 60 (`sample_height()`
  and its kind, the water contracts: a floating body keeps its water awake; a question about a dry place, or one look
  now and then, does not, and a slow map drawn from the water, such as wet ground or bent grass, says that it only
  glances: `WorldWaterGlance`), and what stirred it has faded: three time constants
  of the ripples' damping after the last body or splash, one second after a new level, bed, grid or spectrum. Breaking
  lips, crest sheets and impact spray are placed from the heights read back, so near the camera they keep it awake too
  (lips as near as makes the lag more than a pixel). The distance is measured to the lips' own crests, on the thread
  that builds them. Until 24 Dec it was measured to their box, the whole simulated square, 4 km wide in the valley, so
  the sea never rested there: its surf breaks 3 km from the walk.
- At rest it takes one full step in eight, without the ripples, which stand still. Foam, wet sand and the
  readbacks then cover the eight frames' time. In the other seven only the clock moves.
- The waves are a function of the clock alone. `VisibleDraws` takes them as indirect dispatches: if a pixel of the
  view being drawn sees into the water's box, the transforms run in that frame, before the caustics map and
  the surface that read them. So the first frame back shows the waves it would have shown.
  The box reaches from the surface to the bed and to the caustics' depth, and to the camera when it is
  under water deeper than both: the light round a diver comes through these waves.
- A box that was seen is reported back some frames later, only to wake the water. Probes and stereo views count
  all water in view as seen. A traced view (path tracing, or a raster view with ray-traced effects) counts all of the
  world's water as seen, since its rays leave the view, and gets the waves before its acceleration structure is built.
- `is_resting()` and `get_awake_reason()` say what a surface does. The performance counters `water_steps` and
  `water_steps_rested` sum it over all bodies of water: in the valley's walk (24 Dec, cloud) the sea rests in every frame
  (2 to 20 of 60 before) and the nearest lake in about half (none before; there spray breaks on rocks near the camera).
  A resting sea saves the graphics card's work. The processor's part, 5% of the main thread there, is mostly the rest:
  spray on rocks, the contact map's rays, the lips.
- Checked on lavapipe (`docs/bench/water_visible -- --hidden=130`, against `--awake`): with foam off the first frame past
  the wall is the same bit for bit, plain, in a storm with three cascades, under water, with 4x MSAA and when path
  tracing starts in that frame; with foam 1.2% of the pixels differ. A floating box behind the wall moves the same.
  The swash of a beach at rest (`swash.gd`, 10 s) keeps its film within 2%, its reach within 2% and its wetness within 6%.
  Surf (`lips.gd`): lips within reach and a steady reader keep the sea awake, far lips and a glance do not. In the
  first picture after turning to surf 119 m away the lips match a sea that never rested, and 0.1% of the pixels differ, in
  the foam and in the film the waves leave on the sand.
  From 25 m down in 40 m of water (`--deep --shown=5`), looking at the floor, the water steps and the picture is the same
  bit for bit.
  In the landscape valley's usual view the sea and its three lakes all rest. 4090 times pending.
- Known limits: in the first frame back foam and wet sand can be seven frames old, and so can the water's own
  shadow map, which is drawn before the test.

**Water no pixel sees is not drawn (24 Dec 2026).** The refraction's two layers and the transparent pass draw every
surface that reads the screen up to five times a view. In depth the water's pixel shader is short (251 instructions on
RADV) and its `vertex()` long: 25,000 instructions, 66,000 in colour. So a sea or a lake behind a hill, every pixel of it
hidden, still paid for all its vertices five times: on a 4090 the valley's slope, where the view shows no water, spent
about 1 ms in those passes. What others do:
- Unreal's water mesh is a quadtree of tiles, tested one by one with occlusion queries (`r.Water.WaterMesh.OcclusionCulling`).
  Epic's own warning is that the answers come late, so tiles can pop in when the camera turns.
- A published 4070 measurement of a displaced ocean mesh (rtryan98.github.io, "Ocean rendering, part 2", March 2026): most of the
  time is vertices. Levels of detail took the depth pass from 1.47 to 0.16 ms. No occlusion test there.

Here (`rendering/transparency/cull_hidden_refraction`, on, Forward+): `VisibleDraws`, which already tests the water's
textures against the frame's own depth, also takes the view's screen-reading surfaces, with their bounds, and writes the
arguments of their indirect draws. Bounds that no pixel's segment from the near plane to the opaque depth meets get an
empty draw in all five passes of that frame. Nothing is late, and the picture cannot change: every pixel of such a
surface fails the depth test. The test first leaves out, for each group of 8 x 8 pixels, the boxes its frustum
cannot meet, so more boxes cost little.
- Always drawn: MultiMeshes, particles, materials without a depth test, that write their own depth or the stencil, or that
  place themselves on the screen (`POSITION`, a camera-facing billboard, a matrix of their own), instances that ignore
  culling, stereo views, probes and a multisampled depth that nothing resolved.
- So a surface's bounds must hold what its `vertex()` draws; before, bounds too small only showed at the edge of the view.
  The river's box now holds its standing waves and its live water (twice the highest the last readback holds, at least
  1 m). The sea's box stood at the node, not at the water: it now follows `water_level` and the tide, and has room for the
  wind sea's and the swell's crests (1.25 significant heights: one crest in 270,000 is higher, Longuet-Higgins 1952) and for the surf's highest wave.
- `BERLENGA_HIDDEN_DRAWS_STATS=N` logs every N frames how many draws and triangles were left out.
- Checks: `docs/bench/water_visible`, with the setting on against off, and its `placed.gd` for the bounds.

## Live water on terrain (15 Nov, FluidNinja parity step 3, research)

Paulo's ask: water that flows, fills and floods over the ground as FluidNinja LIVE 2 and Fluid Flux
show it (a stream finding its way down a slope, a hollow filling into a pond, rain running off and
pooling, a dam breaking). What exists: the live window (step 3c, Chentanez and Müller 2010 on the
ripple grid) solves shallow water inside a water body's square, but has no moving wet/dry fronts and
never leaves its body. "The full live version" above is the plan this starts.

**How others do it.**
- Fluid Flux (Unreal): a 2D shallow-water simulation on render targets over the landscape, with
  sources, slopes and falls, drawn as mesh tiles; its coastline and waterfall showcases are the
  reference look (80.lv articles, ImaginaryBlend forum thread).
- Virtual pipes (O'Brien and Hodgins 1995; Mei, Decaudin and Hu 2007 on the GPU; Štava et al. 2008
  for interactive terrain): per cell a water height and four outflow fluxes, accelerated by the
  height difference to each neighbour and scaled down when they would drain the cell below zero. It
  conserves volume exactly, never goes negative, wets and dries without special cases, and stays
  stable on cliffs, which is why city and terrain games use it for floods. Its weakness is inertia:
  waves are damped and eddies do not form.
- Chentanez and Müller 2010 (our live window): semi-Lagrangian velocities, better waves and eddies,
  needs extra care at wet/dry fronts and steep slopes (their overshoot fix, depth clamps).

**Proposal.** A new node, a hand-placed live area over any ground (`PhysXLiveWater3D`): a square of
up to about 256 m at 0.25 to 1 m cells. It reads the ground's heights once (physics ray casts, so
terrain, rocks and buildings all count) and keeps them as a texture. Water comes from sources (point
inflows in m^3/s, area springs), from rain (the weather's rain rate) and from the edges of water
bodies it touches, and leaves by sinks and soaking in. The solver is the pipe model, with velocity
from the fluxes for flow-aligned foam and drag. The surface is a displaced grid using the shared
water shader (clear water, shadows, caustics, foam where it runs fast or falls), traced by the path
tracer through vertex capture. A CPU readback gives `sample_height()` and `sample_flow()` for
buoyancy. Later, the same tiles stream over a whole world (tile manager, LOD, sleeping tiles) as
"The full live version" lays out.

### Built (15 Nov): `PhysXLiveWater3D`, placed live areas

- A Node3D holding a `size` grid of `cell_size` cells (default 64 x 64 at 0.5 m). Ground comes from
  physics ray casts against static bodies on `ground_collision_mask`; cells with no ground drain.
  `update_ground()` re-reads it and keeps the water, so a wall that breaks lets the water through.
- Solver: the virtual pipe model on the CPU (Mei, Decaudin and Hu 2007), `friction` damping the
  fluxes, CFL substeps (at most 16 a tick), `open_edges` letting water leave at the border.
  Volume is conserved exactly: a 1.5 m^3/s spring matches the stored plus lost volume to the litre.
- Water in: `fill_rect` + `fill_height` at start, `sources` (x, y, z, m^3/s), `add_water()`, rain in
  mm/h (or the WeatherMap3D rate with `rain_from_weather`), `infiltration_rate` soaking it away.
- Surface: a grid mesh with the river shader (shadows, clear water, reflections), depth and foam
  per vertex, velocity in UV2 so foam and normals follow the flow. Foam appears where the water runs
  faster than `foam_speed` and supercritically (Froude above 1.5). Dry vertices sit just under the
  ground, so wet/dry edges move with the water.
- Queries for gameplay and buoyancy: `sample_depth()`, `sample_height()`, `sample_flow()`,
  `get_total_volume()`, `get_volume_out()`, `get_cost_ms()`.
- Cost: about 3 ms a tick for 160 x 160 cells on the cloud CPU (peaks near 11 ms in a dam break).
- Bench: `docs/bench/live_water` with `--scene=spring|dam|rain`, `--view=overview|low`, `--break=s`.
- Not yet: GPU solver, depth over 3 m shading (the river depth encoding), muddy water colour,
  streaming over a whole world (step c, only if wanted).

### Built (14 Dec): the placed live water's solver on the GPU

The coverage audit of 14 Dec found the live water's CPU solver at 1.2 to 3 ms a tick (11 ms in a dam break), the
first step of "The full live version" not yet built. Research first (newest first):
- Fluid Frenzy (Unity, docs updated 12 Dec 2026): two GPU solvers, "Flux" (virtual pipes, mass kept) and "Flow"
  (height and velocity); the state stays on the GPU; the CPU's copy comes back by asynchronous readback "a few
  frames" behind, with an interval, a cap on reads in flight and time slicing; floaters and flow mapping read it.
- lisyarus/webgpu-shallow-water (2026): virtual pipes in WebGPU compute, six stages a step (boundary flows, flow
  acceleration, outflow scaling, water advection, per-cell velocity, particles); one fixed dt.
- Fluid Flux 3 (Unreal, Nov 2024 devlog) and Unreal's Niagara Fluids shallow water template publish no solver
  detail; no newer talk covers a GPU pipe solver for games. Mei, Decaudin and Hu 2007 is the method itself.

Built: `live_water.glsl` runs the CPU step's arithmetic unchanged, one cell per invocation, three passes a substep
in one compute list (water in: poured, rain and soaking, sources; the four outflows scaled to what the cell holds;
the depth, the mean flow, white water and what left over the edges). The state (depth, velocity, foam, loss) is
one buffer, read back asynchronously each tick in one copy. The CPU keeps choosing the substeps (CFL on its copy
plus what was poured since), and sends only what changed: the ground and the whole state after a measure, the
bodies' heights, the sources' inflow per cell (recomputed and compared, sent when it moves), water poured with
`add_water()` (joins at the next tick). Drawing, `sample_*`, `get_total_volume()` and contact wetness read the CPU
copy, as before. Streaming areas stay on the CPU (their edges trade water with sleeping tiles every substep).
`LiveWaterGPU` holds the device objects (render thread), as GroundRipplesGPU does.

- Setting `physics/physx_3d/water/live_water_gpu`, on since 23 Dec; the 4090 still has to time it.
  `is_solving_on_gpu()`; with no rendering device (`--headless`) it solves on the CPU.
- Parity (lavapipe, dam break, 158 x 158 cells, 200 ticks, `BERLENGA_LIVE_WATER_GPU_SYNC=1` so both step from the
  same water): every depth identical (max difference 0.0 m), loss 210.075 vs 210.082 m^3 (summation order).
- Asynchronous (the default): the copy runs about 3 ticks behind on lavapipe; frames by eye the same water.
- Main-thread cost (dam break, cloud CPU, mean from tick 31): CPU 4.53 ms a tick (worst 6.9), GPU 0.085 ms
  (worst 0.31), which includes rebuilding the surface mesh from the copy.
- Bench: live_water `--gpu`, `--dump=path` (volume, loss, depth every 0.5 m; prints the main-thread cost and the
  frame GPU time). PC job pc-jobs/next-batch-live-water-gpu.md.
- Not yet: the surface drawn straight from the GPU state (vertex shader reading it, so no mesh rebuild and no
  readback for drawing); streaming tiles on the GPU; level of detail.

### Built (15 Nov): wet and dry fronts in the live window (step b)

The live window (rivers, lakes and sea round the camera) now lets its water run up onto dry ground
and drain back, after Chentanez and Müller 2010 section 5:
- Ground up to 1 m above the still water (`RUNUP_BAND` in water_ripple.glsl) is simulated too; a dry
  cell's height is its ground. Before, only cells under still water were simulated and a cell never
  emptied below 2 cm, so a wake or splash stopped dead at the still waterline.
- A face carries water only out of a cell that holds some (upwind depth), at most a quarter of it
  per tick, so no cell goes below its ground; a face between a dry cell and water lower than its
  ground carries no velocity.
- Dry cells render as before (the neighbouring water continued under the ground), so static
  shorelines look the same. River bank vertices now take the live height (the ribbon's margin), and
  the river hands the window its signed depth (banks and rocks keep their real height; zero made
  them flood as flat white blocks).
- Bench: water_surface `--view=runup --splash=6,4 --node=wind_speed:1` (mounds dropped near the
  shore every 2 s run up the sand and drain back within about 2 s).

## Wet where water has been (15 Nov, FluidNinja parity step 4a, research)

Paulo's ask (FluidNinja parity): ground, rocks and props stay dark and glossy where water ran over
them, then dry out: a wave's reach on the sand, a flood's high-water line, splashes on a rock, a
character's footprints out of a stream. What exists: `WeatherMap3D` wetness (rain film and puddles,
material-wetness.md) in 32 m cells over 4 km, read by BaseMaterial3D Wetness, terrain, grass, plants
and hair, raster and path traced. The sea draws its own wet sand behind the swash. Nothing records
contact with water.

**How others do it.** The film-industry "wet map" (Houdini wetmap, Thinkbox Stoke's wetmap field,
RealFlow collider wet maps): per texel, wetness = max(wetness, contact) each step, then an
exponential decay toward dry. FluidNinja LIVE 2 does the same on a render target round the player,
written by its fluid's density, faded over time, read by the landscape and props. Fluid Flux reads
its simulation depth for the shore's wetness. Drying speed in reality depends on air temperature,
humidity and wind (evaporation); sand dries in minutes, rock in tens of minutes.

**Plan.**
- `WeatherMap3D` gains a contact wetness layer: a square of fine texels (default 512 over 64 m,
  12.5 cm) that follows the camera, published as global `weather_contact_map` + `weather_contact_rect`.
  Texel = max(texel, contact), decaying with a drying time from the weather (slower while it rains or
  in cold, still air; `contact_dry_time` at 20 C as the base).
- Writers: `add_contact_wetness(pos, radius, amount)` for scripts and bodies, `PhysXLiveWater3D`
  (its wet cells each tick), the live window of seas, lakes and rivers (wet cells, done on the GPU
  by the ripple pass), and spray/splash particles landing.
- Readers: the existing `weather_wetness()` helpers take max(weather, contact): BaseMaterial3D,
  TerrainMaterial3D, grass, plants; the path tracer the same through three new rt_params.
- Cost: one more texture read where wetness is already read; a 512^2 R8 texture update a frame.

### Built (15 Nov): contact wetness

- `WeatherMap3D` `contact_wetness_*` (on by default; 512 texels over 64 m round the camera, R8),
  globals `weather_contact_map` / `weather_contact_rect`, `add_contact_wetness()`,
  `add_contact_wetness_grid()`, `get_contact_wetness_at()`, `get_contact_drying_time()`.
- Drying: `contact_wetness_dry_time` (600 s) at 20 C, half humidity, 2 m/s, scaled by the vapour
  deficit (Magnus) and Penman's wind function; none while it rains. Grids stamp bilinearly, so
  0.5 m cells leave soft edges.
- Readers: BaseMaterial3D and TerrainMaterial3D (shared `weather_wetness_at`), GrassField3D, the
  path tracer (rt_params 64 to 67, RT_PARAM_COUNT 68). Plants and hair still read the rain only.
- Writer: `PhysXLiveWater3D` stamps its wet cells each tick. Sea, lake and river live windows not yet.
- Bench: live_water `--wet --scene=spring --stop=300 --frames=720` (the gully stays dark after the
  spring stops and the water soaks away; `--dry=8` shows it dry). Raster and path traced match.

## Live water over the whole world (15 Nov, FluidNinja parity step 3c)

Paulo picked "both, streaming first". The plan in "The full live version" (sparse tiles, level of
detail, streaming) asks for a tile manager round the solver. How others do it:
- Fluid Flux (Unreal) runs its shallow-water simulation in a "simulation domain" that follows the
  player, with the state outside it baked or frozen; its "coastline" and "river" setups keep a
  static base state the live domain starts from.
- Clipmaps for terrain and the toroidal update of snow and wetness maps (as our WeatherMap3D cells
  and SnowCover3D do): a camera-centred grid shifted in whole cells, keeping what overlaps.
- Sparse tiles with sleep/wake (Bridson and Müller-Fischer's sparse grids; Chentanez and Müller
  2011 "Real-time Eulerian water simulation using a restricted tall cell grid" freezes inactive
  regions): only tiles with water are kept; inactive ones are not stepped.

**Built.** `PhysXLiveWater3D.streaming`: the area becomes a window of world-aligned cells that
follows the camera (or `stream_follow`) in steps of an eighth of its size; the node moves itself.
- Cells leaving the window fall asleep in tiles of 32 x 32 cells (ground and depth, NAN ground =
  not measured): kept, drawn with the same surface (one mesh per tile, with a row and column from
  the next tiles so they meet), not stepped. Cells coming in wake from their tile with their water at
  rest, or have their ground measured (one ray each).
- The edge is no wall: outside it the pipes see the sleeping water or dry ground just beyond, and
  water that flows over it is added to that sleeping cell (so it piles only until level with the
  water inside). Volume is kept: 30 m^3 in, 30.0 awake plus asleep after walking 100 m away and back.
- Tiles with no water are dropped; `max_sleeping_tiles` (4096, about 32 MB) caps memory, past it
  water leaving the window is counted lost. Sources are world positions while streaming and wait
  while outside the window. Rain and soaking in only act inside it.
- Cost: as a placed area of the same size (about 1.2 ms a tick for 96 x 96 cells on the cloud CPU),
  plus one ray per new cell when the window steps (a strip of an eighth of the window).
- Known limits: water outside the window is still (a stream cut by the window's edge stops there
  and a pond forms at the edge until the window comes); no level of detail yet (far water is drawn,
  not simulated); not saved with the game.
- Bench: live_water `--scene=stream` (a 240 m hillside; the marker walks 100 m away and back).

## Bodies pushing water (15 Nov, FluidNinja parity step 4b)

Paulo's ask: legs, boats and props moving through any water push it aside: a heap at the front, a
hollow and a wake behind, the level standing up against a leg. How others do it:
- FluidNinja LIVE: "interaction" spheres placed on a character's bones (and on props) are written
  into the fluid each frame as density and velocity sources.
- Crest (Unity ocean): a `SphereWaterInteraction` component per limb or hull section, a set of
  spheres that push the dynamic wave layer in proportion to their speed and how deep they sit.
- Height-field solvers with bodies: Chentanez and Müller 2010 ("Real-time simulation of large
  bodies of water with small scale details", section 6) and Thürey et al. 2007 put the body's
  displaced height into the column's pressure head: water flows out of the space a body takes and
  heaps round it, volume kept by construction.

**Built.** `PhysXWaterPusher3D`, a node under the body (or `target`):
- Its spheres come from a `Skeleton3D` (spheres of `bone_radius` along each bone) or from the
  body's `CollisionShape3D` children (sphere; a row along a capsule or cylinder; a grid through a
  box; others their bounds). `max_spheres` per water (16, at most 48) of those under the surface.
- Every live water, sea and river in the tree gets them (rescanned every 2 s). Live water takes
  them as displacement (`PhysXLiveWater3D.submit_sphere`): per cell, the sphere's height under the
  surface is added to the pipe head, so water flows out of the body's space; a sphere thinner than a
  cell spreads its submerged volume over the four nearest cells, so a leg 24 cm across still moves
  water on 50 cm cells. The drawn surface and `sample_height` include it (the level stands round a
  leg rather than dipping into it). Sea and rivers take the spheres in their ripple layer (as
  buoyant bodies already do), pushed harder near the surface and when moving
  (`rest_strength` at rest, full at `reference_speed`).
- Result (live_water `--scene=wade`, legs walking 1.5 m/s through a 0.6 m pond): volume kept
  exactly (227.11 m^3 all run); on 25 cm cells the surface 0.4 m ahead of the legs stands 10 cm above
  the water beside them and 5 cm below behind, with a white wake; on 50 cm cells 1.5 cm and the wake
  is too fine to draw. No measurable cost (a few spheres in a solver step of about 3 ms).
- Known limits: the surface is drawn through the body's space, so an open hull would show water
  inside it (no mask yet); speed comes from the body's motion between frames, not its rotation.
- Benches: live_water `--scene=wade [--no-pusher] [--view=wade_close]`; water_surface `--wader
  [--wader-nopush] --view=wader`.

## Seas and rivers wet the ground (15 Nov, FluidNinja parity step 4a, the rest)

The contact wet map (above) took only live water. The sea already kept its own wet sand behind the swash
(water_swash.glsl, `wet_sand_dry_time` 12 s, drawn by the sea's material over the floor), but nothing else
on the shore knew: rocks, plants and props stayed dry, and the sand dried in seconds. Same approach as for
live water (the wet map is fed by whatever the water covered), here from the swash pass's wetness channel.

**Built.** `PhysXWaterSurface3D.contact_wetness` and `PhysXRiver3D.contact_wetness` (on; the river with
`live_flow`): the swash texture's wetness (RGBA32F on the ripple grid) is read back every eighth step
(async, as the other readbacks; about 1 MB for 256^2 cells) while a WeatherMap3D with contact wetness is
active, and written with `add_contact_wetness_cells()` over land and still water shallower than 0.5 m
(deeper cells skipped, so a pier or hull over open water is not wetted from below), faded over the grid's
outer eighth. The river drops the two reads after its window moves. Result (water_surface `--contact
--view=runup --node=shore_waves:true`): the sand reads wet from the water up to 2.5 m past the still
waterline (where the run-up reached) and dry beyond; river `--live --contact`: the banks and shallows
round the rocks.
Known limit: the wet map is 2D, so anything at that spot is wetted whatever its height (a bridge over a
shallow river bank).

## River profile from hydraulics (15 Nov, Fab idea 1 stage 1)

Paulo's pick "All four ideas to water", first item; references in
[water-river-hydraulics-reference.md](water-river-hydraulics-reference.md). Until now the river's
surface was a running normal depth (Manning per section, then a running minimum down the river), so
it never pooled behind a bump, never drew down before a step, and could not jump.

### Built: `gradually_varied_flow`, `bend_superelevation` (both on)

- **Standard step method** (Chow 1959 ch. 10). Energy `E = z + Q²/(2gA²)`, friction slope
  `Sf = (Q/K)²` with Manning conveyance, averaged over each half-metre step. Sections are measured on
  the bare ground (rocks are obstacles, not the channel), each taking the widest section within
  ±1 m at the same absolute height but never across a step, so one narrow section cannot choke the
  river.
- **Two passes.** Subcritical from each downstream control upstream; supercritical from each
  upstream control down. Where both exist the one with the larger specific force
  `M = Q²/(gA) + ∫d²/2 dn` wins; where fast water gives way to slow, that section is a hydraulic
  jump's toe, recorded with its upstream Froude number. The sequent depth comes out of the momentum
  balance itself (Bélanger), not a formula.
- **Controls.** Critical depth (found by bisection on `Q²T/(gA³) = 1`) at the brink of every step
  and fall, unless the pool below drowns it; the existing brink drawdown (0.715 y_c, Rouse 1936)
  still finishes the lip. Through a cascade's own sections the surface only falls.
- **Foot of a step** (under `fall_min_height`): the water lands fast and shallow, at Rand's (1955)
  depth for a free overfall, `y1 = 0.54 h (y_c/h)^1.275`, kept as an energy fraction so it fits the
  real section. It runs on until the tailwater's momentum holds it, then jumps. A waterfall at or
  over `fall_min_height` plunges into the pool it has scoured instead (natural falls dig one), so
  its foot keeps the pool level.
- **Jump roller.** Fr1 ≥ 1.7: white water over about 6 sequent depths (Peterka 1958), stronger the
  higher Fr1. Below 1.7 the jump is undular (Chanson 1995): no roller; its undulations are stage 2.
- **Supercritical lace.** Fast water alone now foams to at most 0.4 (lace, as past a rock) instead
  of a solid sheet; cascades, plunges and rollers stay fully white. A long fast reach keeps its
  texture.
- **Bend superelevation.** Surface tilt across each section `-curvature · U²/g` (Chow 17-4), held
  to half the mean depth over the half width. Mesh, `sample_height` and the depth across all use it.
- `get_section` adds `froude`, `critical_height`, `jump`, `superelevation`.

### Results (river bench, raster)

- Default river: the mild upper reach is unchanged within a few cm; the 1.2 m step now draws down
  to critical over its last 2 m, leaves as a small free fall, and lands as Fr 3 water that runs
  12 m before a Fr1 1.6 jump (tailwater shallower than the sequent depth: a repelled jump, as on a
  real drop structure). `--view=jump` shows it side on.
- Low roughness (`--river=roughness:0.012`, supercritical everywhere): no false jumps; the fast
  reach is lace, not a white sheet.
- `--falls`: the 6 m fall and its pool are unchanged.
- Cost: bake only (once per rebuild, never per frame): the bench river's rebuild goes from 15.5 ms
  to 33.8 ms on the cloud CPU, the bisections on the real sections being most of it.

Next (stage 2, shader): standing waves `U² = (g/k) tanh(kh)` over bed features, undular jump
waves for Fr1 1–1.7, cross-waves at `sin β = 1/Fr` from bank changes, and a Froude/regime debug
overlay.

## Ocean detail: ripples, foam, bubbles (15 Nov, research for Paulo)

Paulo: the references show much more detailed crests and foam than our sea. Bench baseline
(`--view=sea --node=wave_cascades:3`, `--view=storm_low`): near water smooth and rubbery; foam flat
noise blots.

**Why it looks smooth.** The finest FFT tile is `ocean_domain_size` (40 m) on `ocean_grid_resolution`
(64 by default, raised to at most 256 by the peak rule): its Nyquist wavelength is 2 L / N, 1.25 m at
64. Nothing shorter exists, yet in the gravity range the slope spectrum is flat per octave
(Phillips saturation, `S(k) = alpha / (2 k^3)`, mean square slope per band `alpha / 2 ln(k2 / k1)`), so
the missing short waves carry about half of the sea's slope: Cox and Munk (1954) measured a total
`sigma^2 = 0.003 + 5.12e-3 U` (0.054 at 10 m/s), ours resolves well under half of it. The Ocean
Optics Web Book ("numerical resolution") shows the same: a sampled sea is too smooth unless the
unresolved slope is put back.

**What others do.**
- Cascades down to centimetres: War Thunder (NVIDIA CGDC 2015) splits the spectrum into 4 cascades
  from about 5 m to 1 km, 128 to 512 texels; OceanPro (UE5) three bands, swell, wind waves, ripples;
  HDRP a separate "Ripples" band with its own local wind; Crest adds a detail normal map.
- The rest into the BRDF: Bruneton, Neyret and Holzschuch, "Real-time Realistic Ocean Lighting using
  Seamless Transitions from Geometry to BRDF" (Eurographics 2010): waves too small for a pixel are
  filtered out of the geometry and their slope variance added to the reflectance's (Beckmann)
  roughness, so the far sea keeps the right glitter and nothing shimmers. Dupuy and Bruneton 2012 do
  the same for whitecaps.
- Foam look: Crest draws a foam texture with its own normals ("Foam Normal Strength"), and a
  separate bubble layer under it ("Foam Bubbles Color", "Foam Bubbles Parallax", "to give feeling of
  volume"). War Thunder: foam thickness from surface stretching (squeezed thicker, stretched thinner)
  and bubbles plus "milkiness" added to the refraction colour. Meta Meow (80.lv, 2024): procedural
  foam as Voronoi bubble cells, thick foam as a scattering base eroded by a height map. Sea of
  Thieves (SIGGRAPH 2018): peak foam blurred with feedback, blended with authored textures; crest
  colour from a peak mask. FluidNinja: no open-ocean foam (its strength is the live 2D solver).
- Physics of the look: decaying sea foam drains into a network of Plateau borders around ever larger
  cells (Weaire and Hutzler, The Physics of Foams, 1999), which is the lace an old whitecap leaves;
  fresh whitecaps are solid. Under a whitecap the entrained bubble plume (Czerski et al.) scatters
  strongly and glows turquoise through the water above it.

**Plan (Paulo picked all three, 15 Nov).**
1. A detail cascade: an FFT tile of `8 L / N` metres (5 m at the defaults) on 128 texels carrying the
   band from the finest cascade's Nyquist down to about 8 cm, normals only (the mesh cannot carry
   it). Faded out by the pixel's footprint, and the faded slope variance (`alpha_J / 2 ln(k2/k1)`,
   alpha_J from the fetch law) added to the roughness (Bruneton 2010), so the far sea glitters right
   instead of shimmering.
2. Foam as foam: fresh foam solid; as it fades it drains to a Voronoi network of borders (cells about
   a metre) instead of value noise; a fine bubble-cell layer (centimetres) gives it texture and its
   own normals, fading to its mean with the footprint. Thickness from the Jacobian: squeezed foam
   thicker, stretched thinner.
3. Bubbles under foam: the foam amount read again along the refracted view at about half a metre down
   (parallax), smooth, lighting the water body turquoise in raster; in the path tracer the same
   amount raises the water's scattering.

### Built (15 Nov)

- `detail_waves` (on): the detail tile `8 pi / k_min` (5 m at the defaults) on 128 texels, its band
  from cascade 0's Nyquist (k_min = pi N / L) to about 8 cm, foam pass off. In the fragment its
  derivatives join the per-pixel normal, shown by the share of the band (in log k) a pixel can hold:
  `clamp(ln(pi / (2 footprint) / k_min) / ln(k_max / k_min))`, footprint from `fwidth`. The rest of
  its slope variance (`get_detail_slope_variance()`, Phillips with the fetch's alpha) is added to the
  water's GGX alpha squared (raster reflections and the path tracer's roughness).
- Foam (`foam_structure`): holes open per Voronoi cell as the foam drains (radius per cell, two
  scales, cells warped), then broken strands along the borders; bubble cells of a few cm give grain
  and their own dome normals (`foam_bubble_normal`); thickness by the Jacobian (x1.2 squeezed, x0.85
  stretched). Every layer fades to its mean cover past the pixel footprint. The old value-noise lace
  is gone (`foam_breakup` now only drives the shore foam).
- Bubbles (`bubbles_under`): the persistent foam read along the refracted view at 0.3 and 0.7 m
  (`bubble_depth` 0.6), mixed into the body colour (both the sky's and the sun's part) as
  `bubble_color` (0.40, 0.82, 0.78) at `bubble_strength` 1.2; the path tracer's scattering gains
  `bubble_scattering` (4 /m) times the same share.
- Checked on the water bench: `--view=sea --node=wave_cascades:3`, `--view=storm`,
  `--view=storm_low`, raster before/after and path traced (8 spp on the cloud CPU, no denoiser:
  noisy, but the lace, grain and plume all show; denoised PT frames go on the PC list). Cost: one
  128^2 FFT a step and a few Voronoi lookups where there is foam; GPU timing on the PC list.

## Camera-centred water mesh, displaced ripples (15 Nov, research for Paulo)

Paulo asked for more geometry on the ocean and water bodies. Today the open sea (`render_extent` past the
simulated square) draws `_build_extended_plane`: a uniform core of `ocean_grid_resolution * mesh_detail`
cells over the simulated square (40 m / 64 = 62 cm between vertices at defaults), then square rings 15%
further apart each. The core follows the camera smoothly (no snapping, see `_update_mesh_offset`). Nothing
near the camera is finer than 62 cm, so the short waves only exist in the per-pixel normal: crests and chop
have no silhouette closer than that, and the path tracer (which traces the mesh) sees them flat.

What others do:
- Geometry clipmaps (Losasso and Hoppe 2004; GPU Gems 2 ch. 2, Asirvatham and Hoppe): nested square rings
  around the viewer, each twice the spacing of the one inside it, snapped to its own grid, with a geomorph
  band at each ring's outer edge so vertices slide onto the coarser ring's positions (no T-junction cracks,
  no pops).
- Crest (Unity, Huw Bowles, "Crest: novel ocean rendering techniques", SIGGRAPH 2017/2019): the same
  nested LOD rings, spacing doubling per LOD, geomorphing, and each ring samples only the wave cascades its
  vertex spacing can carry (shape LODs matched to geometry LODs).
- Unreal Water (UE5): a quadtree of water tiles with LOD by distance; Sea of Thieves (Rare, "The Technical
  Art of Sea of Thieves", SIGGRAPH 2018): FFT on a camera-centred, LOD'd grid.
- Projected grid (Johanson 2004): a screen-space grid projected onto the sea; uniform in screen space but
  swims badly and is poor for path tracing (it only covers the view).

Choice: keep the existing smooth-following radial mesh (its seamless, crack-free single grid already avoids
the clipmap's stitching and the projected grid's view dependence) and replace its uniform core with
geometric spacing from the camera: the step starts at `near_mesh_step` (3 cm) at the camera and grows 5% per
ring to the horizon. That is the clipmap's spacing law (spacing proportional to distance) as one continuous
grid: no LOD seams or geomorph bands to tune. At 3 cm and 5% growth a 2 km reach takes about 166 rings
(about 110k vertices), against about 23k today: a few hundred kB of vertex buffer, cheap on any GPU.
Swimming (vertices sliding over the waves as the camera moves) stays below what the eye sees as long as the
waves a ring carries are at least four of its steps long, which the next point enforces.

Displaced ripples: the detail cascade (#304, normals only) also produces height and displacement. The vertex
shader adds them where the local step can carry them, with the same log-band share as the fragment's normal
(Bruneton, Neyret and Holzschuch 2010), using the vertex step at that distance instead of the pixel
footprint, so the geometry gains the ripples near the camera and hands them back to the normal and the
roughness further out. Under path tracing the hit re-runs the vertex shader on the rest pose, so the traced
surface carries them too.

Lakes (a `surface_mesh` footprint mesh) stay on their even grid for now; the same spacing law for them needs
the footprint clipped per frame (stage 2).

### Built (16 Nov): `near_mesh_step`, off by default
Raster at 100% crop (storm_glitter from 1.4 and 2 m): almost no visible change. The waves shorter than the
old core's 31 to 62 cm are millimetres high, and the per-pixel normal already shows them; the near mesh moves
the glints a little, no more. Cost: about five times the vertices (110k against 23k); on the cloud's software
renderer a raster frame took 115 s against 75 s, a PT frame 548 s against 431 s. So it ships off; 0.03 for
cameras right at the water (a swimmer, a boat's rail), and GPU and PT checks on the PC list.

### Revised (16 Nov): never coarser than the core, about 1.5 to 2 times the vertices
The near rings now grow 8% each only until they reach the even core's spacing (domain / grid resolution),
keep that spacing out to the core's edge, then grow 15% as before: finer near the camera, nowhere coarser
than without it. Count at defaults (40 m, 64 cells): 42k vertices against 22k for a 3 km sea, 48k against
27k for 8 km. A water-level scout (eye 1 m, 5 m/s, crests against a low sun, a box cutting the surface)
showed no visible difference either, so it stays off by default.

Coverage: only the open sea mesh. Lakes (`surface_mesh` footprint) use an even grid over the footprint;
the same law would need the camera-following mesh with the footprint as a wet mask (discarding outside it)
or a per-frame re-mesh of the footprint. Rivers (`PhysXRiver3D`) build their own ribbon at the section
spacing, and `PhysXLiveWater3D` draws one vertex per simulation cell (its `cell_size`), so their geometry
is set by their simulations. For all of them the visible gap is the same as the sea's: not triangle density
but crest shape (see "Sharper crests and breaking lips").


## Sharper crests and breaking lips on the open sea (16 Nov, research for Paulo)

The finer mesh (#307, #308) showed that triangle density is not what the reference water has over ours: the
waves finer than our mesh are millimetres high. The difference is crest shape. Real wind seas have sharp,
tall crests and flat troughs, and at whitecap steepness the crest spills or plunges. Ours are linear FFT
waves with one global `choppiness`.

What others do:
- Tessendorf FFT seas (Sea of Thieves, Black Flag, Crest, Atlas) all start from the same linear waves and get
  the sharp look from horizontal (choppy) displacement, raised per sea state (Black Flag keys choppiness to
  the Beaufort level). Crest and Sea of Thieves add no breaking geometry in deep water: whitecaps are foam
  and spray. Black Flag adds spray sheets and particle splashes where crests fold.
- Second-order Stokes waves (Stokes 1847; Fenton 1985): each wave's crest is raised and its trough
  flattened by about (k a^2 / 2) cos 2 theta. In an FFT sea the second-order correction (the "bound
  harmonics"; Tick 1959, Creamer et al. 1989 transform) can be approximated from the summed slope:
  crests up by about a quarter of the local steepness squared times the wavelength. Measured ocean crests
  are about 10 to 20% higher than linear theory at Hs-scale steepness (Forristall 2000).
- Breaking in deep water: a crest breaks once its steepness passes about 0.14 (ak about 0.44; the Stokes
  limit) or its particle speed reaches the crest speed (Barthelemy et al. 2018). Most deep water breakers
  spill (a turbulent roller rides down the front face); plunging lips in deep water are rare and short
  (Duncan 1981, Melville 1982).
- Procedural breakers in graphics: Thürey et al. 2007 (a parametric curl along a wave front, for shallow
  water), Mihalef et al. 2004, Jeschke and Wojtan's water wave packets (2017) for detail, and the Fournier
  and Reeves 1986 crest skew we use on shore breakers (`shore_wave_curl`, step 5c, already plunges with a
  folded lip mesh).
- Spray sheets: Black Flag and Uncharted 4 tear camera-facing particle sheets off folding crests; our
  `crest_spray` already finds those points (the Jacobian test on the CPU readback) and throws droplets and
  spume puffs from them.

Options, cheapest first:
1. Crest sharpening (shader only): a second-order Stokes lift from the summed slope (crests higher, troughs
   flatter), and choppiness raised locally where the sea is steep rather than everywhere. Cost: a few ALU
   per vertex, no textures. One PR.
2. Spilling rollers: where a crest folds, a turbulent roller of white water riding down its front face,
   as a displaced bulge with churned foam and a short rough lip, from the same Jacobian. Shader plus the
   foam pass. One or two PRs.
3. Plunging lips and spray sheets on storm crests: lip ribbons along the folding crest lines found on the
   CPU (the shore breaker's lip mesh, reused), falling over and tearing into spray sheets. The biggest
   visual change in a gale and the most work (several PRs, a particle system per crest).

### Built (16 Nov): crests checked, spilling rollers (`roller_strength`, on)
- Crest sharpening: not needed as a separate term. The choppy FFT displaces points horizontally, a
  first-order Lagrangian (Gerstner) surface, whose Eulerian profile already carries the second-order Stokes
  crest-up, trough-flat shape (`a cos(kx) + (k a^2 / 2) cos(2kx)` up to a mean shift). Adding a Stokes lift
  on top would double it. Steeper seas remain `choppiness` and `wave_amplitude` (the Black Flag approach).
- Rollers: where the summed displacement folds (the crest foam's Jacobian test), the crest gains a mass of
  churned white water as geometry, a quarter of the crest's height at full fold (Duncan 1981: rollers are
  0.1 to 0.3 of the wave height), boiling with two drifting noise octaves and thrown a little ahead along
  the wind. The vertex stage raises it (so the path tracer sees it); per pixel its churn's slope is
  analytic (value-noise gradient; screen derivatives gave 2x2 blocks). Material uniform `roller_strength`
  (1; 0 = off). Cost: one more derivative and displacement lookup set per vertex on the open sea.

### Revised (16 Nov): rollers from the docs review
The first rollers read as snow on rocks from 8 m up: a smooth white mound with the aged lace's dark holes
in it, the foam smeared down its steep sides, and the crest spume as pasted puffs. A low view across the
wind (bench `storm_roller`, 1.75 m) showed a second fault: almost no rollers near the camera at all.
- Height from the local mean: the crest was measured from mean sea level, so the chop breaking in a swell
  trough (in a gale, hundreds of metres of sea at once) got none. The chop's crest (the two shortest
  cascades) and the swell's are now counted each from its own mean (`roller_crest`), at half that height
  on average (about a fifth of the wave's height, inside Duncan's 0.1 to 0.3).
- Lasting: the fold lasts a fraction of a second, a spilling roller several seconds. Fresh dense persistent
  foam on the crest keeps the roller going after the fold; it fades as that foam drains and as the foam
  slides off the crest.
- Gentle sides: the fold weight ramps over a wider band with a smooth step, so the mound no longer rises
  within one mesh cell (the cliffs the foam smeared down).
- Fresh right through: the roller fills the foam to solid (no lace holes); two more churn octaves (about
  13 and 5 cm) in the per-pixel slope give it a bubbly, broken surface.
- Spume sheets only from a near-gale (14 to 20 m/s, Beaufort 7 to 8), at two thirds of their old opacity.
- Eased toward 40 cm (16 Nov, later): measured from the local mean, a gale's metres-high crests raised the
  full share as a faceted white peak over a few 60 cm mesh cells. The height now eases toward 40 cm
  (`0.4 tanh(h / 0.4)`, per `roller_strength`): a lumpy churning band on the crest that reads at 1.75 m in
  the `storm_roller` view, without the peak.
- Rounded band (16 Nov, docs review of #312): the lumps still ended in cones, as the fold and the fresh foam
  are sharp at a point and the mesh raised one or two vertices under it. The roller's extent and crest are
  now blurred over five taps 1.2 m apart, centred 0.4 m upwind (lower at the front, where it spills), and
  its geometric churn is in lobes about 2 m across; the fine churn stays in the slope only. Forward throw
  0.25 of the height (was 0.4). Cost: ten more foam and height lookups per open-sea vertex, and per pixel
  under foam.
- Solid where it rises (16 Nov, docs review of #313): an aged lace hole lifted onto the band's face showed as a
  dark notch with a hard rim, since the fill only ran where foam was already above 5%. The fill is now tied
  to the vertex raise (a varying, as a share of the 40 cm cap): wherever the band rises, it is white.

## Torn spray sheets on the open sea (16 Nov, Paulo's pick)

The plunging lips (branch `claude/ocean-lips`) read as fins and logs on the FFT's gentle faces, so the open sea
finishes its breakers with what a gale shows instead: thin sheets of water torn off the folding crests by the
wind, flying downwind, tearing apart into streaks and droplets.

How it happens:
- Veron 2015 (Annual Review of Fluid Mechanics, "Ocean spray"): above about 7 to 10 m/s the wind tears spume
  off the crests directly, as sheets and ligaments that break into droplets of 20 µm to a few mm; the amount
  grows steeply with the wind.
- Troitskaya et al. 2017 (Scientific Reports 7, "Bag-breakup fragmentation as the dominant mechanism of
  sea-spray production in high winds"): filmed from 10 to 35 m/s, most spray comes from small canopies of
  water the wind lifts off the crests and inflates until they burst (bag breakup), then the rims tear into
  ligaments and drops. Each event lasts a fraction of a second.
- Erinin et al. 2019 (JFM, plunging breaker spray): the sheets and ligaments are thrown up at a few m/s and
  fall back within about a second.

What games do: Assassin's Creed IV: Black Flag and Uncharted 4 tear camera-facing particle sheets off folding
crests. We already throw droplets and spume puffs from the crests the Jacobian test finds (`crest_spray`).

What fits the fork: a camera-facing particle is a card the path tracer can only face with `billboard_particles`
(no stretch along the velocity), so the sheets are real geometry instead, rebuilt each physics tick on the CPU
like the shore breakers' lips:
- Spawned at the strongest folds of the same crest sample `crest_spray` uses, from a near-gale up
  (`smoothstep(12, 20, wind)`), 8 to 30 m in front of the camera, a few dozen alive at once (`crest_sheet_amount`).
- Each sheet is a ribbon fed from its root on the crest for about half a second: each row is the water
  that left the root at one moment, thrown downwind at 0.3 to 0.5 of the wind's speed and up at 2.5 to 5 m/s,
  then falling with the wind's push (the droplets' law), so the sheet curls over downwind and falls back. Its
  span (2 to 5 m, across the wind, jittered) stretches as it flies.
- The shader tears it: streaks along the flow, holes that open as the sheet ages, a fraying rim; the
  path-traced branch uses stochastic alpha (as the falls' sheets), the raster one blends. Thin water lit
  from behind (backlight), no shadows cast.
- `crest_sheets` (off by default until the GPU cost is measured on the PC), `crest_sheet_amount`.

## River standing waves (16 Nov, Fab idea 1 stage 2)

Stage 1 gave the river a hydraulic profile (`gradually_varied_flow`): backwater, drawdown, supercritical
reaches and jump toes with their Froude number. Stage 2 adds the standing surface patterns that profile
implies. Both are stationary in the world (the water moves, the pattern stays), so they are baked once per
rebuild.

- **Undular jumps** (Fr1 from 1 to 1.7; Chanson and Montes 1995, Chanson 2009 "Current knowledge in
  hydraulic jumps"): no roller, a train of smooth stationary waves downstream of the toe, five to ten of
  them, decaying. Their wavelength is the one whose phase speed equals the current downstream: from linear
  dispersion `U2^2 = (g/k) tanh(k h2)`, that is `Fr2^2 kh = tanh(kh)` (Lemoine 1948's linear theory, the
  classic estimate for undular jumps and Favre waves). First crest height grows with Fr1; we take
  `0.4 (y2 - y1)`, capped at 0.3 y2, decaying over about four wavelengths. Above Fr1 1.7 the roller
  (stage 1) carries most of the energy away and only a weak tail (a third) is left. Wavelengths are
  1 to 5 m, finer than the river's 1 m sections, so the train is evaluated in the shader from per-vertex
  parameters (amplitude, wavenumber, toe position, decay): height in the vertex stage, slope per pixel.
- **Cross-waves in supercritical flow** (Ippen 1951, Ippen and Dawson 1951 "Design of channel
  contractions"; the shallow-water analogue of supersonic flow): a wall that turns into fast flow by a small
  angle theta raises the depth along a front at the Mach angle `sin beta = 1/Fr`, by
  `dy/y = Fr^2 theta / sqrt(Fr^2 - 1)` in linear theory, and the front reflects off the far wall. Along
  each characteristic the disturbance is carried unchanged, so the depth at a point is the sum of the wall
  angles where the characteristics through it left the walls: from each wall directly and after one to
  three reflections (each reflection losing a fifth). Width changes of the channel set the wall angles.
  This makes the diamond patterns of fast water in narrowing and widening channels. Baked into the mesh
  heights at section spacing (their period along the river, `2B / tan beta`, is several metres). The
  section mean is subtracted so the 1D profile stays as stage 1 solved it.
- **Froude overlay**: a debug view colouring the water by its Froude number (blue subcritical, green
  near critical, red supercritical, white at jump toes), for tuning rivers in the editor.
- Built (16 Nov), `standing_waves` (on by default). On the river bench the jump below the step (Fr1 1.64)
  gets a train about 10 cm high and 1.8 m long (bench view `train`). Two fixes from the first look: waves
  shorter than six sections were raised in the mesh as faceted terraces, so they are now in the per-pixel
  slope only (the mesh carries them from six sections a wavelength, fully past that), fading at the banks;
  and the crests were ruler straight, so they now bow downstream mid-channel by a quarter wavelength at the
  banks, as in photographs of undular jumps. Bodies still ride the full train (`sample_height`).
  Cross-waves with `--narrows` (5 m to 3.5 m below the step) reach about 10 cm in the Fr 1.7 to 2.4 water,
  but that water is white from the step on this bench, so they show only in clear fast water (a smooth
  chute). `get_section()` gives `wave_amplitude`, `wave_length` and `cross_waves`.
- Later: V-shaped wakes behind rocks in fast water (the same characteristics from each obstacle), cross-
  waves in supercritical bends (Knapp 1951: they double the outer bank's superelevation).

## Lake outlets (16 Nov, Fab idea 2)

Step 4e left a lake's outlet river drawing its own `discharge` from nowhere: the lake did not drain
towards it, and its level did not answer to what flows in.

**What the hydraulics says.**
- A lake drains over the highest point of its outlet channel, the sill, as a **broad-crested weir**: the
  water speeds up to critical depth (two thirds of the head) over the crest, so the discharge follows
  from the head alone, `Q = Cd (2/3)^(3/2) b sqrt(g) H^(3/2)` with H the lake level above the sill and b
  the crest width (Henderson 1966, Open Channel Flow, ch. 6; Bos 1976, Discharge Measurement
  Structures). Cd is about 0.85 for a rough natural sill (1.0 for a smooth long crest). A 6 m wide sill
  under 30 cm of head passes about 1.4 m3/s; under 60 cm, about 4.
- **Level budget.** In steady state a lake's level sits where its outlets pass what flows in (rivers,
  plus the rain and seepage of its catchment): `sum Q_out(level) = Q_in`. Because Q grows as H^(3/2), a
  lake is self-levelling: doubling the inflow raises it by only 1.59 times the head (a flood raises a
  big lake a few tens of centimetres). Its time to settle is the volume between the two levels over the
  change in flow: hours for a small lake, days for a large one, so a steady level per inflow is right for
  a game (no level that creeps during play).
- **Approach flow.** Towards the outlet the lake's water converges as a sink in a half plane: speed
  `Q / (pi r h)` at distance r, depth h, until it reaches the river's speed at the sill. It is slow
  (a few cm/s 20 m out) but it is what carries leaves, foam and floaters to the outlet, and the
  surface lines bunching towards the lip are the visual cue of an outlet.

**Plan.**
- `PhysXRiver3D.source_lake` (a `PhysXWaterSurface3D`): the river's discharge comes from the lake head
  over its sill (the highest bed in its first 12 m, or `outlet_crest` if set), with `outlet_coefficient`
  (0.85). No head, no flow.
- The river registers its outlet with the lake (`set_outflow`): the lake adds the half-plane sink to its
  flow texture next to the inflow plumes, so waves, foam and floaters drift to the outlet.
- `PhysXWaterSurface3D.level_from_flows` (off): the lake's level settles where its outlets pass its
  inflows plus `catchment_inflow` (m3/s); the outlet rivers rebuild when it moves more than a centimetre.

**Built (16 Nov).** As planned, plus the **drowned sill**: the weir law assumes the water goes critical on
the crest, which holds only if the channel below can carry it away (steep enough). On a mild channel the
normal depth stands above critical, the sill is drowned, and the discharge is the one whose energy at the
sill (normal depth plus velocity head, over the real cross-section) the lake's level just reaches. The lake
drains by the same law (the weir coefficient scaled by the share the channel lets through), so its level
budget and approach flow agree with the river. On the river bench (`--outlet`, `--view=outlet`, a basin above
a 5 m sill on a 0.5% channel): a 0.30 m head passes 1.2 m3/s free but 0.41 drowned, and the river starts 2 cm
below the lake; with `level_from_flows` and 3 m3/s of `catchment_inflow` the lake settles 0.79 m above the
sill (outlet passing 3.04). Approach flow 2, 5 and 10 m from the sill: 14, 2.4 and 0.5 cm/s. Not yet: lakes
filling or draining over time (the steady level is applied at once), and a chain of lakes settles only
through the 1 cm rebuild loop between each pair.

## Buoyancy from shapes with densities (16 Nov, Fab idea 3)

`PhysXBuoyancy3D` floats a body on six probe points sharing a footprint area and a hull height: right
for a box-like hull, wrong for anything else (a ball, a log, a ship whose air inside is what floats it),
and the body's mass is set by hand, so whether it floats is a tuning accident.

**What others do.**
- *Pontoons* (Unreal Water's `BuoyancyComponent`): spheres placed on the hull, each pushed up by the
  water it displaces (the submerged cap of the sphere), with drag per pontoon. Simple and stable; the
  designer places them.
- *Voxels* (common in Unity water assets, and Habrador's "make a realistic boat" series): the hull's volume
  cut into small cells; each cell's submerged share comes from the water height at its centre, so a long
  hull feels the waves along its length and a tilted body is righted by its own geometry.
- *Exact waterline* (Kerner 2015, "Water interaction model for boats in video games", Gamasutra; Just
  Cause 3): every hull triangle clipped against the water, pressure integrated over the wet part, plus
  slamming and viscous terms. The best for hero boats; heavy for debris.
- *Planing* (Savitsky 1964): lift on a fast hull rising with speed squared. For speedboats; not now.

**Plan.** A `shapes` mode beside the probe points: the body's collision shapes are its volume.
- Spheres are pontoons: the exact submerged cap, `pi x^2 (3R - x) / 3` for a depth x into the sphere,
  pushed at its centroid.
- Boxes, cylinders and capsules are cut into cells (up to `max_cells` a body, 32 by default, more along
  the long axis), each the exact share of the shape's volume; a cell's submerged share is its depth into
  the water at its centre over its vertical extent, clamped. Cells in one column share a water sample.
- Other shapes: their bounding box at three quarters' fill, as now.
- Each `CollisionShape3D` may carry a density (`buoyancy_density` metadata, kg/m3): wood about 500, ice
  917, steel 7850, 0 for air (it displaces water but weighs nothing, so a steel shell around an air box
  floats). With `mass_from_densities`, the body's mass and centre of mass come from them; otherwise the
  shapes share the body's mass. Then a log floats with half its volume out, a ball of ice with a tenth,
  and a steel block sinks, with no tuning.
- Drag per wet cell, on the cell's frontal area (its volume to the two thirds), against the flow, as now.
- Later: the exact waterline for hero hulls (Kerner), planing lift (Savitsky), ragdoll bones' shapes.

**Built (16 Nov).** `volume_mode` Shapes on `PhysXBuoyancy3D`, with `max_cells`, `mass_from_densities`,
`default_density`, and two damping terms the first runs showed were missing: a body dropped 1 m dived metres
under (the probe mode's linear drag is tuned for floating, not diving), so **form drag** `0.5 rho Cd A |v| v`
(`drag_coefficient`, 1), and floating bodies bobbed for over 15 s, so **wave radiation damping** (`wave_damping`,
0.2 of critical for the waterline stiffness `rho g A_wp`, spread over the waterline; Faltinsen 1990 gives 0.1
to 0.3 for barge-like hulls). Bench `docs/bench/buoyancy --report` after 14 s on calm water (`--still`):
wood box 0.500 submerged (expect 0.500), ice ball 0.920 (0.917), log 0.600 (0.600), cork capsule 0.240
(0.240), steel hull (a 2 cm steel shell round a 4 x 1 x 1.6 m air box, 2763 kg) 0.409 (0.409), steel block
sinks. With the bodies dimpling the water, within 3% (their own dimple lowers them a little); in 6 m/s wind
waves within 4%. The probe mode is unchanged and stays the default.

## Lamp beams under water, raster (16 Nov, Fab idea 4)

The path tracer scatters every light in the water: a diver's torch or a submerged lamp draws a beam in the
murk. The raster underwater pass scatters only the sun and the sky, so lamps under the water light what they
hit but leave the water between dark.

**What others do.**
- Froxel volumetric fog (Wronski 2014, Assassin's Creed IV; Hillaire 2015, Frostbite): every light injected
  into a camera-aligned 3D grid, integrated along the view. Godot's Volumetric Fog is this, but its medium is
  grey (one density, one albedo), and water absorbs strongly per channel (red is gone within metres), which is
  why the underwater medium is our own pass (see "Shadows in the water").
- Analytic in-scattering of a point light (the "airlight" integral): without extinction the single scattering
  along a ray past a point light has a closed form in arctangents (Macklin 2010, "Faster fog"); with
  extinction, Sun, Ramamoorthi, Narasimhan and Nayar 2005 ("A practical analytic single scattering model")
  tabulate it. Water's extinction is too strong to drop, and spot cones and the Henyey-Greenstein phase
  break the closed forms.
- Ray marching per light inside its range (Unity HDRP's and many engines' local volumetric lights; Crest's
  underwater lights): a few jittered samples on the part of the ray inside the light's sphere, each taking the
  light's attenuation, its cone, the phase, and the water's extinction both ways. Cheap for a handful of lamps.

**Plan.** The underwater pass takes up to four lamps: the `OmniLight3D` and `SpotLight3D` nodes under the
surface nearest the camera, found every half second. For each, the view ray is clipped to the light's range
sphere and marched in 12 jittered steps; each step adds `sigma_s HG(cos) E exp(-sigma_t (r + t))`, E the
light's irradiance there by Godot's own falloff (`(1 - (r/range)^4)^2 r^-decay`, pi x energy x colour, the
spot's cone and rim), so the beam matches what the lamp lights on surfaces. No lamp shadows in the medium yet
(a rock does not cut a beam).

**Built (16 Nov).** As planned (`uw_lamps()` in the underwater fog and underside passes; the node keeps the four
nearest lamps under the surface, rescanning the tree every 30 frames while the camera is under). Bench
`docs/bench/water_surface --view=submerged --lamps --sun-energy=0.15`: an omni lamp now glows in the water and a
spot's lit patch on the floor sits under a faint cone, as in the path-traced frame; the path tracer's halo is
wider (it scatters more than once; raster is single scattering). A spot seen side-on stays faint in both: the
water's phase (Henyey-Greenstein, g 0.85) sends little light sideways. Cost: 12 steps a lamp a pixel, only
where the ray crosses the lamp's range. Not yet: lamp shadows in the medium, lamps seen through the surface
from above.

## Waterfall sheets near black in shade, path traced (16 Nov, bug)

The big fall's sheet read nearly black in deep shade under path tracing (a tenth of the rock beside it) and white
in sun. Reproduced on the valley's 336 m fall from below (`--time=16.5 --cam=620,-60,-1380 --look=545,112,-1470`):
sheet 1.0, rock 9.1 (sRGB mean); raster 44.

- **Cause.** The contact sheet's traced material wrote a fractional ALPHA, so the tracer took it as a blended
  layer (a transparency peel): such a layer is shaded with its direct light and goes on to indirect light only
  with a chance, which in shade, with no sun on it, left it close to black. The mist, the bounce count (2 or 6)
  and the falling clumps made no difference; making the sheet opaque did.
- **Fix: stochastic transparency** (Enderton et al. 2010), as the falling clumps already do: each 2.5 cm cell of
  the sheet is water or nothing, with the cover as the chance (`ALPHA_SCISSOR_THRESHOLD`), so the sheet is an
  opaque surface lit by the sky and bounces like the rock beside it; the samples of a pixel average to the same
  cover, wet rock included. Same frame after: sheet 45, rock 9.1 (raster 44).
- **Also wrong, fixed with it.** The sheet and the river's falling ribbon wrote IOR and ABSORPTION, making each
  the boundary of a medium: a path that went in through the water and left through one of the sheet's gaps
  (threads, tongues, wet rock) never left the water, and every later segment was absorbed as if under water. Both
  are thin walls now (thin-walled transmission, as BaseMaterial3D's Transmission with thin_walled on): straight
  through, tinted by `exp(-absorption * thickness)` (`film_thickness`, `sheet_thickness`, 0.1 m). A film
  centimetres deep bends a ray by less than its own thickness, so the refraction was invisible anyway. On the
  river bench's fall in shade (`--falls --view=fallfront --sun=-35,180`) the sheet matches, and a cyan glow along
  its lip, light trapped in the medium, is gone.
- The river bench takes `--fall-run=M` (a sloping face) and `--sun=P,Y`.

## Crisp foam on the open sea (16 Nov, Paulo's pick: "all three, crispy foam first")

Paulo asked whether the sea surface could be better, and for "crispy foam". Next to Sea of Thieves, Black
Flag, Atlas and Crest our foam reads soft: a blobby outline (the foam amount comes from a low-resolution
texture, bilinear), a translucent fringe (thin foam fades in over amounts 0.02 to 0.35), and a grey, noisy
fill (the bubble grain darkens it to about 0.6). The holes and strands themselves are already sharp.

What the references do:
- **Threshold the amount against a fine pattern** (Sea of Thieves, Ang SIGGRAPH 2018; Atlas, GDC 2019;
  Unreal's water foam mask): the simulation says how much foam, a high-frequency pattern says where, and a
  narrow step between them gives a hard, pixel-sharp edge whatever the simulation's resolution.
- **Foam has thickness** (Crest "foam 3D lighting"): a normal from the foam's gradient, so the rims of
  patches and holes catch the sun on one side and darken on the other. It reads as a raised white skin on
  the water, which is most of what "crisp" means at a distance.
- **White, not grey**: the grain is a small modulation on a bright sheet.

Plan (shader only, no new textures):
1. `foam_crisp` (0 to 1, default 1): the outline is a threshold of the amount roughened by fine noise,
   with a step about a pixel wide (from the footprint), so edges are crisp and ragged, not blobby; thin foam
   is a sparse but opaque web rather than a translucent haze; the grain darkens at most 20 %.
2. `foam_relief` (0 to 1, default 0.5): the foam's screen-space gradient (dFdx/dFdy of the coverage, solved
   for world xz) tilts the normal as a 3 cm thick skin, so rims light up toward the sun.
Cost: two extra noise reads per foam pixel and two derivatives; no extra texture reads.

Built (16 Nov): a hard threshold of the amount (first try) lost the faint haze and scattered specks over clear
water; a threshold spread evenly over 0 to 1 (per cell) kept the share but turned thin foam into square flakes.
Kept: the density stepped against a ragged threshold near 0.32 for the patches' edges, max'd with 0.8 of the
soft density so the haze stays. Relief from screen derivatives as planned.

Docs review: at normal viewing distance off and on were near identical: past a few metres the structure's detail
is under a pixel and the edge softens again. Fix: after the foam is read, its edge is stepped once more at the
pixel's own scale (fwidth of the foam, as signed-distance text is sharpened), keeping 0.8 of the soft value.
Bench `--view=storm_foam_close`: 1.5 m above gale foam, riding the sea, low side sun.
Check: off/on pair at whitecap distance (storm_foam) and close (storm_plume), PT frame.

Docs review 2: straight seams and polygonal patches up close, plus near-round holes. Ruled out by bench tests:
detail waves, breaker lips, underwater passes, spray, wave shadows, depth order (depth_prepass_alpha,
depth_draw_always), mesh folds (a Jacobian limiter), the shadow map and the sun share (light() split into its terms).
Cause: each hole's radius came from the nearest Voronoi cell only (Worley's F1 with a per-cell value), and a hole
wider than its cell was cut along the straight bisector to the next cell. Fix: every feature of the 3x3
neighbourhood carves its own hole (the usual fix for per-cell radii; a radius under one cell keeps the 3x3 search
exact), min'd together, with the edge wandered by lobe noise in proportion to the radius at all three scales.

## Terrain holes and shore queries (16 Nov)

Terrain holes (TerrainGenerator3D add_hole, cave mouths) leave the heightfield's collision open (NaN heights), so the
sea's seabed rays fell through onto nothing and read the constant depth: open water showing through a hole above
the waterline. `terrain_source` names the terrain: a ray that finds nothing where `is_hole()` is true takes the
terrain's own height (`get_height`), and a static floor under the hole (a sea cave's, later) is used as it is. The
seabed is measured again when `holes_changed` names a rectangle over the simulated square. Rivers and live water
already treat a ray that finds nothing as dry.

For the sand's shore coupling (ground stage 4): `sample_depth()` (the drawn surface over the measured seabed) and
`sample_swash()` (the swash texture's run-up film and wet sand, read back every 8th step once asked for).
Test: `docs/bench/water_surface/holes_test.gd` (-s).

Docs review 3 (close frame): near holes were clean ovals, one wedge, stair-stepped rims with a dark outline.
- Holes: each layer warps its own cell space by noise a few times finer than the cells (film rupture stretched by
  surface strain: the walls between holes bend, no straight border is left) and tears each edge in lobes plus a
  finer tear, both in proportion to the hole's size; the radius cap drops to 0.65 cells so a hole's reach with its
  tear stays inside the 3x3 search (a larger one was cut straight where the search ended: the wedge).
- Rafts: unruptured film left as islands well inside the larger holes (only where the point is deep in a hole, so
  no hairline gap at the rim), faded before they shrink to pixel specks.
- The foam amount is a bilinear texture: up close its contours run straight across each texel. Its lookup is
  wandered by smooth noise about a texel long.
- Rims: the pixel step spans about three pixels (fwidth is per 2x2 quad), and the relief reads the foam before the
  step (the step's one-pixel jump tilted the normal hard over every rim: the dark outline).

## Short-crested shore waves (16 Nov)

Sand's shore frame showed a straight line through the surf foam, parallel to the beach: the plunging breaker's
crest and the trough where its lip lands, both exactly long-crested over a straight beach (one direction per train,
the eikonal phase from a plane wave). Real swell spreads over a range of directions (directional spreading, e.g.
Longuet-Higgins' cos^2s), so crests are short: they bend, and a breaker peels and breaks unevenly along its length.
Fix: the baked phase wanders by up to about a fifth of a wave, slowly along the crest (1.5 wavelengths) and more
slowly across it (4 wavelengths); the gradient (direction of travel) follows it, and the CPU lip sheets and
sample_height read the same baked phase, so the lips stay on their crests.

## Crest glow (raster, 16 Nov; Paulo's pick 2 of 3)

Research: Atlas (GDC 2019, "Wakes, Explosions and Lighting: Interactive Water Simulation in Atlas") approximates
light scattered through a crest as k1 H <L,-V>^4 (0.5 - 0.5 L.N)^3 + k2 <V,N>^2; Crest and Sea of Thieves use the
same shape of term (a forward lobe toward the sun, weighted by how far the face turns from it and by height).
The path tracer already scatters through crests, so this is raster only.
Built: light() adds LIGHT_COLOR * ATTENUATION * colour * <L,-V>^4 (0.5 - 0.5 L.N)^3 for the sun, not through the
wave self-shadow (the light crosses the crest on purpose). The colour is the water's single-scattering albedo
(pathtraced_scattering / sigma_t, so it matches what the path tracer scatters) times crest_glow, the height above
still water (smoothstep 0..1.5 m, from the vertex), the open water's share (no foam, sand, swash or lips).
The k2 <V,N>^2 term is left out: the open water's body light (sun_body) already carries it.
Bench: water_surface --view=storm_sun --sun-pitch=10 (into a low sun); crest_glow:0 for off.

### Round 2: only the thin top of the crests (16 Nov, docs review)

Docs declined round 1: the glow was a broad tint over whole mid-field wave faces. The fixed height window
(0 to 1.5 m above still water) caught half of a 2.5 m sea. A test that weighted by the length the sun's ray crossed
in the water (the self-shadow march) was no better: at a 10 degree sun nearly every lee face is crossed by a
short path, so it stayed broad, and the crest tops (where the ray crosses nothing) lost the glow entirely.
Built: Atlas's height term made relative to the chop itself. v_crest is the height of the two shortest cascades
from their own mean (as roller_crest()): a crest thin enough to pass light is a wave of the chop, wherever the long
swell under it puts it. The C++ measures that chop's rms height from the CPU grids it already reads back
(`crest_sigma`, a few times a second; the JONSWAP integral over the same bands until the first readback), and the
glow weight is smoothstep(1.5, 2.5, height / sigma): a thin line along the high crests' tops, in a calm or a gale
alike. The whole sea's sigma (1.5 m in the bench gale) was the wrong scale: the long swell carries most of it,
and no chop crest reached the threshold. 1.0 to 2.0 sigma still lit whole wave faces; 1.8 to 3.0 lit nothing.
Bench: water_surface --view=storm_crest (camera 1.3 m up riding the sea, sun 10 degrees up straight ahead, clear
sky with a crisp disc); --frames=420; --water=crest_glow:0 for off; --node=caustics_enabled:false
--node=crest_sheets:false keep the cloud renders quick (neither shows here).

## Everything on by default (16 Nov, Paulo's standing rule)

Paulo: every feature ships on; the desktop trims cost later, and tests switch off what they do not need. On now:
`crest_sheets`, `caustics_enabled` (raster; PT caustics were already on), `shore_waves`, and on WeatherMap3D
`cloud_evolution` and `aerosol_haze`. Shore waves on by default meant every lake would get the open sea's 0.8 m
swell, so enclosed water (a surface_mesh outline) now takes at most its own wind sea's rms wave (H_rms = 2 sqrt 2
sigma from the fetch-limited JONSWAP integral), re-baked when the wind moves it by a tenth; a still pond gets none.
Left off: ReSTIR DI and GI (`light_reuse`, `indirect_reuse`) until they are checked under PT with Ray Reconstruction
on the PC (the cloud has no denoiser); `follow_weather`, `open_sea_beyond`, `seabed_from_floor`, `level_from_flows`,
river `carve`, spray `water_collision` and buoyancy `mass_from_densities` are scene wiring, not features (each
changes what an authored scene means: its wind, its edge, its level, its ground).

## Far-sea filtering on every cascade (16 Nov, Paulo's pick 3 of 3)

Research: Bruneton, Neyret and Holzschuch 2010 ("Real-time Realistic Ocean Lighting using Seamless Transitions
from Geometry to BRDF"): waves smaller than a pixel leave the normal and go into the BRDF's roughness as slope
variance, so the far sea keeps its glitter width and nothing aliases. Only the detail band did this so far.
Built: each cascade knows its band of wavenumbers (`cascade_k_lo`/`cascade_k_hi`) and its mean square slope
(`cascade_variance`: the Phillips saturation range, 0.5 alpha ln(hi / max(lo, k_peak)) amplitude squared, with
k_peak = 0.77 g / U^2). The fragment finds the wavenumber a pixel can still show from its footprint
(fwidth of the rest position), keeps the shown fraction of each cascade's slope (in log k) in the normal and adds
the hidden fraction's variance to the roughness (sqrt(sqrt(a^2 + hidden))). Foam still reads the full field.
`far_filter` (shader uniform, on) turns it off for comparisons.
Status: in every crest glow render (on); a dedicated far-sea before/after and PT pair are next.

### Round 3: artefacts in the low-sun frame (17 Nov, docs review)

Docs passed the glow but declined the frame for artefacts. Found and fixed:
- Dark hard-edged holes in the sun's path: the raster glitter was D F / (4 n.v) with no masking term, so it
  peaked as a facet turned from a low sun and then cut to nothing at n.l = 0. Now the height-correlated Smith
  visibility (Heitz 2014) times n.l, which fades both ways (water_raster_sun_light()).
- Thin bright posts along distant crests: the far rings of the open sea mesh (steps growing 15% a ring) took the
  short chop at their sparse vertices as random spikes, whose faces caught the sun. Each vertex now keeps only the
  share of each cascade its step can carry (four steps a wavelength, far_shown() at the step), on the open mesh
  with or without a near step; the normal and roughness keep the rest (Bruneton 2010).
- Aliased horizon dashes and stair-stepped foam rims: the bench rendered without anti-aliasing; storm_crest
  shots use --taa (as the game does), and far_filter keeps the far glitter as roughness.
- The sun: a warm (1.0, 0.84, 0.64) disc 0.8 degrees across with a tight glow, not a grey blob.

## Far sea: the mean Fresnel of the hidden slopes (17 Nov)

Checked `far_filter` against a path-traced frame of the `sea` view. The path-traced far sea is darker than
either raster frame (rows just under the horizon about 92 against 135 with the filter off and 151 on). With
the filter on, the normal near the horizon is nearly level, so the mirrored sky took the full grazing
Fresnel (close to 1) and the far band turned a pale grey sheet. Scaling the hidden variance changed nothing:
the raster sky mirror ignored roughness.

Fix (Bruneton, Neyret and Holzschuch 2010, section 4: the reflectance is the Fresnel averaged over the
visible slopes, not the Fresnel of the mean normal): `water_raster_reflect` takes three Gauss-Hermite slopes
along the view's tilt (0 and plus or minus sqrt(3) sigma, weights 2/3, 1/6, 1/6), sigma from the pixel's
roughness (the hidden variance included), each weighted by the area it turns toward the eye (n_k.v over
n_k.n). Facets facing the eye mirror less and a higher sky, so the band under the horizon drops to about 118,
nearer the path-traced frame, and keeps the swell's dark troughs. Near water is unchanged (its roughness is
small). Cost: two more panorama reads per raster water pixel.

## Waterfall stage 3a: mist wets the rock (17 Nov)

A surface in waterfall mist takes drops at the flux LWC v_d, where v_d is the deposition velocity of cloud
drops on rough surfaces: Stokes settling (1.2 cm/s at 20 um) plus impaction, about 2% of the wind speed
(fog interception on forests and rough ground, Lovett 1984; Katata et al. 2008 measured 2 to 8 cm/s). It looks
wet once a film of about 50 g/m^2 fills the pores near the surface (Lagarde 2013's wet porous surfaces), and
dries over the weather's contact drying time T (Magnus vapour deficit and Penman wind function, already in
WeatherMap3D). Where the two balance the wetness is F / (F + C / T): 1 g/m^3 of mist in a 3 m/s spray wind
gives 0.07 g/m^2/s against 0.08 drying, so about half wet; the foot of a fall, at 2 to 3 g/m^3, is soaked.
`PhysXWaterMist3D.wet_surfaces` (on) writes that per column of its box (the densest cell, where a face in the
column meets it; the air's speed there is the source's jet plus the wind) into the weather's contact wetness
every half second; the contact map's own drying takes it back off once the mist goes. Every material that
reads the weather's wetness (terrain, rocks, BaseMaterial3D with wetness on, and the path tracer's copy of
those lines) darkens and smooths there. River bench: `--falls --contact` (`--mist-dry` for the rock without it).
Limit: the contact map is a square round the camera (64 m by default), so a fall farther off stays dry.


## Waterfall stage 3b: the roar (17 Nov)

A waterfall's sound is mostly the ringing of the air bubbles its plunge drags under. Each newly formed
bubble is a damped oscillator at its Minnaert frequency, f = 3.26 / r (r in m), so the size of the bubbles
sets the pitch and their count the level.

- **Technique.** Bubble synthesis after van den Doel 2005 ("Physically based models for liquid sounds",
  ACM TAP), the model later used by Moss et al. 2010 ("Sounding Liquids", SIGGRAPH) and Zheng and James
  2009 ("Harmonic fluids"). Each bubble is a sine of amplitude a ~ r (a pulsating bubble radiates
  p ~ rho r^3 omega^2 eps / R, with omega ~ 1/r and the same starting excursion eps at every size), damping
  d = 0.13 / r + 0.0072 r^-1.5 (viscous and thermal losses plus radiation), and a pitch that rises as it
  nears the surface, f(t) = f0 (1 + 0.1 d t).
- **Sizes.** Measured breaking-wave plumes (Deane and Stokes 2002, Nature) follow r^-1.5 below the Hinze
  scale (about 1 mm) and r^-3.3 above it. Radii run from 0.25 mm up to a largest size that grows with the
  impact speed, r_max = 1.5 mm per m/s, held to 3 to 30 mm. A 16 m/s plunge therefore rings down to about
  130 Hz, and a 3 m/s cascade stays above 1 kHz: tall falls rumble and small ones hiss.
- **Count.** Air enters at about a tenth of the water's flow (Bin 1993). That is far more bubbles than can
  be rung one by one, so up to 20000 a second are rung, which is past the point where they overlap into a
  steady roar.
- **Loop.** Six seconds at 44.1 kHz, built once per fall when the river builds. Rings run past the end and
  wrap round to the start, so the loop has no seam. A 20 Hz high-pass removes any offset, and the loop is
  normalised to -3 dBFS.
- **Level.** The acoustic power is about 3e-7 of the jet's kinetic power, ½ρQv². The level at 10 m
  (unit_size) on a half sphere over the pool is mapped so that 80 dB SPL plays at 0 dB.
  `fall_sound_volume_db` offsets it.
- **Rejected.** Recorded loops: they cannot follow a fall's size and are not free at quality. Filtered noise
  has no bubble texture. Per-particle bubbles from the live water are costly, and the plunge pool is not
  resolved at bubble scale.
- `PhysXRiver3D.fall_sound` (on): one AudioStreamPlayer3D at each fall's foot, not in the editor.
- **Checked** on the river bench's 6 m cliff (`--falls --sound-wav=`): peak near 240 Hz, then about
  -6 dB an octave from 400 Hz to 3.2 kHz, the slope of surf noise (Knudsen). An amplitude ~ r^1.5 gave
  -9 dB an octave and a dull rumble, so it was dropped. The level swings 8 dB across 50 ms windows, and the
  loop's seam step is the size of an ordinary sample step. The level at 10 m is 82 dB SPL, which plays at
  +2 dB. Built in well under a second.
- Open: little above 6 kHz, where real falls also hiss from drops landing on the pool. That could come
  from the spray particles later.

## Foam crackle at close range (17 Nov, docs on sand's shore frame)

The swash foam in the shore frame showed a dark crackle of cells with hard edges. Each layer was switched off in
turn with the ground bench's new `--water=uniform:value`. The shore-foam texture, the crisp step and the relief were
not the cause, and nor was the grain as cover. The cause was the bubbles' dome normal (`foam_bubble_normal`): fbm at
about 6 cm with finer octaves, differenced 1 cm apart and tilting the foam's normal by up to about 0.3. Lit, that
gave a crackle of ±30% shading cells at 1 to 2 cm a pixel. The tilt is now a uniform, `foam_grain_tilt`, at 0.15
(was 0.6).

Foam also damps the short waves under it: the film's surface elasticity acts as a slick does (Alpers and Hühnerfuss
1989). So a foam sheet's normal blends toward the mesh's longer-wave normal by its cover. Before and after crop:
fork/water/shore-foam/.

## Rock contact foam (17 Nov, Paulo's pick: "Build a rock contact foam layer")

**The gap.** A sea stack or a boulder standing in the sea has no white water at its foot (sea-stack frames,
`fork/water/sea-stack/stack_fine_grid.png`). Shore foam comes from the ripple grid's depth, whose cells are metres
wide on a large sea (16 m on the 2 km coast world), so a stack a few metres across never reaches it, and a steep
face has no shallow band for the depth threshold to find.

**How others do it.**
- Crest (Unity): an `OceanDepthCache` renders chosen layers top-down, orthographically, into a sea-floor
  heightfield around an island ("Camera Max Terrain Height", "Layers"); its foam simulation then adds foam in water
  shallower than "Shoreline Foam Max Depth", scaled by "Shoreline Foam Strength", while "Foam Fade Rate" ages it.
  Dynamic objects register a `SeaFloorDepthInput`. A depth threshold only: the band's width follows the slope, so a
  vertical face gets almost none.
- Unreal (Water plugin and most shipped oceans): foam from the distance to the nearest surface (the global
  distance field, `DistanceToNearestSurface`), a band of a set width round anything that pierces the water, broken
  up by a panning noise. The width holds on vertical faces, which is what a stack needs.
- HDRP Water: foam generators placed by hand (boxes or textures), plus the simulation's own foam.
- The physics: waves meeting a steep face reflect (a vertical wall doubles the amplitude at its foot, a standing
  wave), and surge, collapse or plunge against it rather than spilling across a shallow band; the breaker type
  follows the Iribarren number xi = tan(alpha) / sqrt(H / L0) (Battjes 1974), so beaches (gentle) spill over a
  wide band and rock faces (steep) churn a narrow ring at the contact that grows as each crest arrives.

**What we build (both ideas together, near the camera).**
1. A contact map: a top-down height of every static body in `contact_foam_mask` over a square round the camera
   (`contact_foam_extent`, 96 m at 0.25 m), measured by rays the way the seabed is (one coarse pass at 1 m, then
   0.25 m only where the coarse pass found something near the waterline), re-centred when the camera has moved an
   eighth of the square, and spread over several physics ticks so a move never stalls a frame.
2. A distance transform (exact Euclidean, Felzenszwalb and Huttenlocher 2012, carrying the nearest seed) from every
   cell standing above the water: the horizontal distance to the contact, as Unreal's distance-field foam.
3. The face's steepness at that nearest contact (the drop beside it), so the ring is full on rock faces and
   absent on beaches, which the shore foam already covers (Iribarren: surging and collapsing against steep faces,
   spilling on gentle ones).
4. Submerged rock tops within `contact_foam_depth` of the surface wash white as crests pass over them (Crest's
   depth threshold, kept to rocks by the same steepness).
5. In the water shader: a ring of `contact_foam_width` at the contact that widens as the local wave height rises
   (the wash of each arriving crest), broken into lace by the foam's own noise, drifting slowly; it joins the foam
   before the normal damping and the crisp step, so it shades, damps the chop and path traces as the other foam does.

On by default (`contact_foam`), mask all layers; the rays skip anything not static, as the seabed's do.

### Round 2: lace, the wave side, and a ghost over a boulder (17 Nov, docs review)

Docs declined the first frames: the foam read as a flat, even, hard-edged sheet, and a translucent ghost of the
right boulder's outline sat on the water behind it.
- The ring is now the open sea's own foam structure (foam_structure, the crisp foam's holes and torn strands) read at
  a contact amount that drains with distance, so it is churned against the rock and opens into lace further out.
  The lace had first come out flat because its pixel footprint was measured from the ripple grid's centre (hundreds
  of metres away on a large sea): it now takes the pixel's own size where the water is drawn.
- Thicker where the waves strike: the side of the rock facing the wave direction (the distance field's gradient
  against the wind) gets 1.7 times the width, the lee a longer, thinner trail.
- Rock shoulders just under the surface stay churned between crests (aerated water over shallow rock).
- The ghost was the clear water's refraction (not the foam): where a rock hides the refracted point, the shortened
  offset it falls back to was used for the path length too, a point off the refracted ray, which tinted the water
  there deeper in the rock's outline; and the filtered colour read pulled the rock's edge into a dotted outline. The
  fallback keeps the refracted path's length, reads the colour at the texel it tested, and the test covers all four
  texels the filtered read blends (textureGather).

## Water underground in raster: screen-space reflections (18 Nov, rocks' cave frames)

Underground (`raster_reflections` off) the water has no sky to mirror, so in raster a still rimstone pool or a cave
stream read as bare floor: the bed through clear water and nothing on top. The rivers also dropped clear water
when `raster_reflections` was off, leaving a flat tint. In a lit cave, what shows still water is its mirror of the
walls, the formations and the lamps.

Technique: screen-space reflection (Sousa, "Secrets of CryEngine 3 graphics technology", SIGGRAPH 2011: a linear
march in view space with a binary refinement; McGuire and Mara, "Efficient GPU screen-space ray tracing", JCGT
2014, for the depth test with a thickness). Unreal's Single Layer Water and HDRP's water both use SSR with a probe
or sky fallback. Here the fallback is the dark around: the water is underground, and no sky is baked.

- `water_screen_reflect()` (water_raster_reflections.h): the mirror ray from the surface point, 24 steps growing
  with the square of their index (fine near the water, where contact matters) and jittered per pixel. A hit is a
  pass behind the screen's depth by less than a thickness that grows with the step. Five halvings refine it. The
  colour is read there, faded at the screen's edge and at the march's end, and weighted by the exact Fresnel (air
  into water). A miss gives the dark around.
- Used by PhysXWaterSurface3D and PhysXRiver3D when `raster_reflections` is off and the material's
  `screen_reflections` is on (the default). The water itself is not in the depth buffer (it is transparent), so the
  march cannot meet the surface it starts from.
- PhysXRiver3D now keeps clear water with `raster_reflections` off.
- Cost: up to 29 depth reads per water pixel, only on sky-less water.

## Crisp river surface (18 Nov, Paulo: "like the ocean ... crispy foam, ripples ... too smooth")

The river shader gets the open sea's techniques (see "Crisp foam on the open sea" and "Ocean detail"):
- `foam_crisp` (1): the white water's soft amount is torn by the sea's foam structure (holes at three scales,
  strands along their borders, rafts, bubble grain), its edge stepped against a ragged threshold and again at
  the pixel's own scale; a third of the soft amount stays as milky haze. `foam_relief` (0.5) and
  `foam_grain_tilt` (0.15) tilt the normal at the rims and over the bubbles; foam damps the ripples under it.
  Not rotated to the local current: turning world coordinates by an angle that varies over the water combs
  the pattern into hairlines wherever the current turns (seen on the creek bench).
- `ripple_detail` (1): three capillary octaves (about 5, 2.3 and 1 cm) under the ripples, each faded where
  finer than the pixel, the faded slope variance added to the raster GGX alpha squared (Bruneton, Neyret and
  Holzschuch 2010). The path tracer draws every octave.
Shader uniforms; benches switch them off with `--water=foam_crisp:0.0 --water=ripple_detail:0.0`.
Shots: /mnt/project-files/fork/water/river-crisp/ (creek bench, raster and PT, 100% crops).

### River vs ocean open water (18 Nov, Paulo: "the rest of the surface ... more shading? how is the ocean comparing?")

Side by side (river rocks bench vs water_surface `--view=river`), the ocean's open water reads busier mostly
because of its bed caustics (water_caustics_map.glsl, a light-space map of the FFT and ripple heights); the
river's live solver runs with caustics off and its ripples are procedural in the shader, so its bed was lit flat.
- `caustics_strength` (1): sun caustics from the river's own ripples, raster only (the path tracer finds its
  own). For the bed point seen through the water, the refracted sun ray is traced back to where it entered the
  surface; the bed's sun scales by 1 / |det(I + z (1 - 1/n) H)|, H the ripples' Hessian by finite differences of
  their slope (both flow phases, so the pattern rides the current), z the path under water. This is the
  area-ratio form of Wallace's WebGL water caustics (2011) in closed form, without a light-space map. Capped at
  4x where the rays cross; faded where the 12 cm ripple cells drop under a few pixels; only the sun that reaches
  the bed (sun_visibility). Cost: six ripple_slope calls per clear-water pixel.
Bench switch: `--water=caustics_strength:0.0`.

### Next round: research (18 Nov)

Candidates for the river after the caustics, best first:
1. Dispersive surface waves on the live solver: Jeschke and Wojtan, "Generalizing Shallow Water Simulations with
   Dispersive Surface Waves" (ACM ToG 2023). Each step splits the height into bulk flow (shallow water) and surface
   waves by a depth-dependent diffusion (alpha = h^2/64); the waves step with an exact Airy integrator in Fourier
   space (omega = sqrt(g k tanh(k h)), four depth samples), are carried by the bulk velocity and added back. Real
   ripples that reflect and diffract round boulders and wakes, instead of only procedural noise. Reported: 512^2
   on a laptop RTX 2080 at about 100 fps sim-only; the decomposition is 87% of it (128 diffusion substeps), so
   replace it with a few-level Gaussian pyramid. The FFT is already in the solver (water_fft.glsl).
2. Caustics from a light-space map, shared by raster and PT: render the river's ripple field once per frame into
   the solver's caustics map (water_caustics_map.glsl, Wallace's area-ratio on a refracted grid) instead of six
   slope evaluations per pixel; then the path tracer reads the same map for the sun's next-event on beds under
   water (caustic maps as in Ray Tracing Gems II ch. 30), so PT shows the pattern without photon paths. Full
   unbiased alternative, heavier: ReSTIR BDPT with caustics (Hedstrom et al., NVIDIA 2025).
3. Real displacement near the camera: the near river's mesh subdivided by distance so ripples and the
   standing waves are geometry with a constant on-screen cost (Planet Coaster 2, Frontier 2024).
4. Small optimisations: skip the clear-through march and caustics where foam is about 1; evaluate the ripple
   field's two phases once and reuse them for the caustics' centre sample.

Why the river's caustics are a closed form and the sea's a light-space map (one water technique): both are the same
area-ratio caustics. The sea's heights live in the solver's textures (FFT and ripple grid), so it rasterises them
into a map once per frame. The river's ripples exist only in its shader (flow-mapped procedural slope), so it
evaluates the same determinant in place. The white water where the sun enters (live flow foam at x_in) shades
the bed (Valence's review). The path tracer does not find these lines yet (normals only, no caustic paths; PT
crop 18 Nov), which is candidate 2 above: move the river's field into the shared map and read it in PT.

### Path-traced caustics on the river (18 Nov, Paulo picked "All four, in order"; item 1)

The path tracer already traces caustic photons (raytracing_caustics_inc.glsl: Gruen 2019, Yang and Ouyang RTG II
ch. 30) through the river's own shader normals. On the 640x360 cloud frames the river bed still showed only
grain, for three reasons, now fixed:
- Photon density: one photon a pixel is about one a texel at 640x360 (512^2 cascade 0), and a bright line is a
  density estimate. Each cascade now gets at least RT_CAUSTICS_MIN_PHOTONS (4) a texel a frame, up to 6 photons a
  pixel, stratified in strips. At 1080p it is still one a pixel, so no cost there.
- Sun disc: photons now start from a point on the sun's disc (the light's angular radius, at least the real
  sun's 0.27 degrees). It blurs by angle x depth, as a real sun does; the mean is unchanged (river crop means
  83.3/98.0/83.5 off vs 84.1/98.6/84.0 on).
- Moving water in an accumulated still: the river bench's --pt-freeze stops the clock when path tracing starts,
  so the still holds one instant instead of averaging a second of moving lines.
Result at 640, 32 frames: the bed shows the ripple-scale light pattern; finer lines need more samples (PC).
Rocks' riffle check (stream_riffle_*960): the raster glint in the cave is the known raster sky-ambient excess
underground, not a PT loss; PT shows the expected sparse glints.

Refraction march bands (rocks' stream riffle, 18 Nov): the river's screen-space refraction marched ten fixed steps and
took the first past the scene, so stones under the water read back as stacked horizontal bands. It now bisects the
crossing (4 steps, as the screen reflections do) and gives up where the refined point lies well behind the screen's
surface. Not jittered: without a temporal filter the per-pixel start dithered into teeth. The vertical comb
streaks behind stones (Valence's review) were the refraction after all (gone with refraction off; the same with
screen reflections off or a q_last fallback): rays passing behind a stone converge on its silhouette, stretching it
down over every row behind it. Where the bisection's last bracket spans a jump in the screen's depth (a silhouette,
not a face the ray meets) the straight-through pixel stands in. A few faint teeth remain on small stones.
PT caustic bank lines: fading the bent count to the straight twin's over the first 15 cm of water (Valence's
shift diagnosis) left the lines unchanged on the river rocks bench, so the cause is elsewhere (back to Valence).
surface (a thickness test). Not jittered: without a temporal filter the per-pixel start dithered into teeth. The
vertical striations left on stone sides seen through the water are the same with screen reflections off and are
not the march (sent to rocks: likely the stones' texture on steep faces).

## Sea tiles that do not repeat (18 Nov, Paulo: "All geometry that repeats ... good quality noise")

### Problem

The finest wave cascade is a 40 m FFT tile and repeats exactly: the same crests, glints and whitecaps come back
every 40 m. Measured from straight above (water_surface bench, `--view=storm_glitter --cam=0,160,-200,0,0,-200.01
--raster`, high-passed frame): the image's autocorrelation has its strongest peak at exactly 40 m (0.11). The other
tiles made it worse: their sides were whole multiples (40, 240, 1440 m; the 5 m detail tile is 40 / 8), so the sum
repeated every 240 m and the detail lined up with cascade 0 every 40 m.

### Techniques looked at

- Cascades of unrelated sizes (Tessendorf 2001 on patch sizes; 2Retr0's GodotOceanWaves picks unrelated sizes).
  Stops tiles lining up with each other, but each tile still repeats by itself.
- Hex or triangle tiling with random offsets per cell: Mikkelsen, hex-tiling (JCGT 2022); Heitz and Neyret,
  tiling and blending (HPG 2018). For a Gaussian field (an FFT sea is a sum of many independent waves) blending
  copies by w / sqrt(sum w^2) keeps the variance, so no washed-out seams. Chosen.
- Spatially varying amplitude (gusts): wind's cat's paws already do this to the short waves.

### As built (`PhysXWaterSurface3D.wave_tile_breakup`, on)

- The plane is cut into equilateral triangles (two rows per tile side); each corner reads the tile at its own
  random offset (an integer hash of the corner), blended by barycentric weight over sqrt(sum w^2). Offsets only,
  never rotations, so waves keep running with the wind. Cascade 0 and the detail tile only: a swell tile's few
  long waves stay correlated across a triangle, so three copies in step would raise them by up to sqrt(3).
- The swell cascades are detuned instead: each tile is ratio + 0.382 times the last (6.382), and the detail tile
  40 / 7.382, ratios whose continued fractions are all ones (1 / phi^2), so no two tiles line up for kilometres.
- CPU twin (`_tile_blend_sample`) in the height reads, so boats ride the surface that is drawn.
- Result: the 40 m autocorrelation falls from 0.11 to -0.02 (no peak left above 0.03); the high-passed contrast
  changes by 3%; with one cascade Hs is unchanged (0.91 m both). Cost: three reads instead of one for cascade 0 and
  the detail tile.
- Not blended: the shore swash and shore foam passes (they already read the ocean grid-relative) and the
  light-space caustics map.


### Ripples that bounce off boulders (19 Nov; item 2 of Paulo's four)

PhysXRiver3D `live_surface_waves` (on) and `live_surface_wave_strength` (1): a dispersive surface-wave layer over
the live window (water_surface_waves.glsl), after Jeschke and Wojtan, "Generalizing Shallow Water Simulations with
Dispersive Surface Waves" (ACM ToG 2023). The shallow-water grid keeps the bulk flow; the surface waves run on a
512^2 grid over the same 48 m window (9.4 cm cells), stepped exactly in Fourier space with Airy's dispersion
omega^2 = g k tanh(k d) at four depths (0.15, 0.4, 1, 2.5 m) blended per cell in log depth, carried
semi-Lagrangian by the live velocity, held at zero in dry cells (so they reflect off banks and wrap round
stones) and damped in a 24-cell sponge at the window's edge (the transform wraps). One-way: the paper splits the
bulk's own high frequencies off; the live grid's 25 cm cells hold none worth splitting, so the layer is fed by:
- stagnation head 0.5 v^2 / g of the arriving water on a stone's upstream face (ship-wake pressure patch);
- turbulence: p' ~ u'^2 / g with u' = l |grad v| (Prandtl mixing length, l one live cell), as value noise over
  3 fine cells redrawn every 0.15 s. This is what makes the visible ripples: the stagnation head of a 0.5-1 m/s
  stream is millimetres.
Cost per step: 3 small passes, a one-field and a four-field 512^2 shared-memory FFT (water_fft_rows.glsl).
Bench switch: `--river=live_surface_waves:false`. Raster and PT read the same slope (river shader live_waves).
Not yet on PhysXWaterSurface3D (lakes, sea shallows).
Trough fix (19 Nov, docs review): the slope is softly held under 0.3 (capillary-gravity breaking steepness;
Stokes' limit 0.44). Steeper facets turned away from the eye sent path-traced rays through the surface into the
bed, which drew dark speckled troughs in PT and not in raster.

### Real ripple geometry near the camera (19 Nov; item 3 of Paulo's four)

PhysXRiver3D `live_near_mesh_spacing` (0.1 m, on; 0 keeps the coarse ribbon). Same approach as Planet Coaster 2's
water and the usual "dense near the camera, coarse far" water meshes (Frostbite, UE Water's quadtree): the
ribbon strips inside the live window are cut into ~10 cm quads, attributes bilinear between the section
samples, and rebuilt when the window recentres. The surface waves' height is then added in vertex() (raster
and PT both run it), so their crests stand up as real geometry with silhouettes against stones and banks; the
slope is still drawn per pixel. Cracks: dense strips share their section rows exactly, and the seam with the
coarse ribbon lies 1.5 strips outside the window, where the live heights have faded to zero. Budget: about
200,000 quads; past that the spacing grows and the waves' heights fade (they need ~1.5 wave cells a vertex).
Heights are depth-limited, softly, to amplitude 0.39 d (McCowan's H = 0.78 d breaking limit): without it the
last wet cell at a stone's foot stood up as a spike.
Bench switch: `--no-near-mesh`.
Foam on the wave facets (19 Nov, docs review of eaaa4bff): foam stood on steep facets as jagged shards, and
its crisp edge drew the triangles' edges. Now white water damps the waves' height under it in vertex() (as
it already damped their slope per pixel: the film's elasticity), so foam lies on a calm sheet. Footprint-scaled
detail uses an analytic footprint (distance and the smooth surface's tilt; orthographic aware) instead of fwidth,
and the crisp step's width is the pattern's world gradient (chain rule) times that footprint, so neither jumps
from facet to facet. Raster and PT checked on the creek bench.

## Oasis spring pools (19 Nov, coordinator: VegetationField3D springs 900 m apart want still pools)

What they are. Desert oases are fed by artesian springs where a confined aquifer (the Nubian Sandstone under
Egypt's Western Desert depressions, the Great Artesian Basin under Lake Eyre) reaches the surface along faults.
Siwa alone has about 200 springs ("ain", eye) and four salt lakes downstream of them. The forms that matter for
the look:
- Pool springs: a round to lobed pool a few metres to a few tens of metres across, often walled or cut into a
  terrace, water clear to blue-green over pale sand or limestone, 1-4 m deep at the vent, shelving to a shallow
  rim. Siwa's Cleopatra and Juba springs are this kind.
- Sand boils: at the vents the upwelling fluidises the bed sand into small craters that pulse and "dance"; the
  surface above shows a faint dome of upwelling and rings (the classic look, also every sand-boil photograph).
- Mound springs (Lake Eyre): carbonate (tufa) builds a low mound with the pool on top and a tail of wetland
  downhill. A variant for later, not the default.
- Around them: a ring of reeds (Phragmites) and sedges, date palms behind, a white salt crust where the outflow
  spreads and evaporates (the sabkha). The outflow is a channel to the gardens or a seep into the sand.

Size from the water balance (the established way, a spring pool at steady state): the pool grows until
evaporation and seepage take what the spring gives, A = Q / (E + I). Open-water evaporation in the Western Desert
is about 2-3 m a year (6-8 mm a day in summer); seepage I on a sand bed is of the same order. A small spring of
0.05 L/s (1600 m3 a year) holds about 300-800 m2: a pool 20-30 m across. The pool is set by its discharge and the
climate's evaporation, not picked by hand; a dry season lowers the level by evaporation alone.

What we have. PhysXWaterSurface3D already draws a small still pool (#354: no shore rim without waves), with any
outline (surface_mesh), a measured seabed (shallow rims, dry shore), clear water seen through (raster bed march,
PT medium), received shadows, registered with WorldWater as a provider (height, depth, flow 0,
sediment), wind ripples from the weather and rain rings. A pool per spring is configuration, not new rendering.

Scope (confirmed 19 Nov; items 1 and 2 built as OasisSprings3D, bench docs/bench/oasis):
1. OasisSprings3D (water module): reads the springs (position, water level, optional discharge, default 0.05 L/s)
   from a source node (VegetationField3D.get_springs() or a plain array), and for each places a
   PhysXWaterSurface3D sized by A = Q / (E + I) (E from WorldWeather's temperature through a Hargreaves-type pan
   estimate, I a setting), its outline a disc broken by low-frequency noise (no two pools the same shape: the
   no-repetition rule), seabed measured, wind amplitude low, clear water.
2. The vent: a sand boil on the bed (a small crater in the measured bed with a slow pulse in the bed's normal and a
   faint upwelling dome and ring on the surface), raster and PT alike.
3. Hand-offs, not Valence's: the basin itself (terrain-gen or the ground's TerrainDeformer3D carves the hollow
   under each spring to the measured depth profile), the salt crust and wet sand ring (ground/sand), reeds
   (vegetation; it already places the palms along the water).
4. Later, not now: outflow channels (a PhysXRiver3D from the pool's lip), mound springs, level falling through a
   dry season.

As built: springs are a PackedVector4Array (x, level, z, discharge L/s), the layout VegetationField3D.get_springs()
returns. Hargreaves needs the day's temperature range, which the climate does not carry (its
daily_temperature_spread is the day-to-day spread), so it is a setting (diurnal_range, 14 K for a desert). Siwa's
climate gives 1.7 m a year. get_outline() hands the shore to the ground: the hollow must meet it, or the water
ends in a wall where the bed is still below the level. The boil cannot cut into the bed (a disc lying on it), so
the throat reads as a pit by its dark sand in suspension inside a 7 cm cone; terrain carving a real pit under each
vent (get_vents) would add the depth.

Parity pass (19 Nov, docs check failed it on PT bands and milky water, and on a smooth bowl, a white wall and
identical boils in raster):
- The bands were the path tracer's, not the pool's. Under flat water (no wind, no medium, a plain bed) they stayed,
  and went with `rendering/pathtracing/caustics` off or a 64 m caustics area: the outer caustics cascades take their
  photons from one pixel of each 2 x 2 block, but each photon was jittered inside that pixel only, so a frame's
  photons covered every other column and row. The straight twins sampled that comb at one phase and the bent ones,
  shifted by refraction in proportion to the depth (0.22 h at a 55 degree sun), at another, so the bent-over-straight
  ratio swung with the depth into bands along the contours. Each photon now spreads over its whole 2 x 2 block.
  The PT pool also showed coloured grain at 4 to 8 samples: each sample takes the reflection or the refraction by
  Fresnel, which the denoiser and accumulation resolve.
- Spring water: groundwater out of sandstone has no CDOM and few particles, so the pools take pure water's
  absorption (Pope and Fry 1997, 0.36, 0.065, 0.02 per metre) and a fifth of the default scattering; raster and
  the path tracer read the same values.
- Raster faults: the smooth bowl and the white wall were the bench's own hollow (now TerrainGenerator3D's carving,
  `--synthetic` keeps the old one); the boils now differ in size by vent (0.65 to 1.45) with darker throats.
- Uncarved ground: a spring whose floor stands above its level (at the eye and at the pool's centre) gets no pool,
  with a warning, instead of a film of water with a dark rim lying on the dune.

## Impulse waves (19 Nov, snow's request: WorldWater.wave for avalanches into lakes)

What they are. A landslide, avalanche, rockfall or calving front entering water pushes up a leading crest and
trough that run out across the basin (Heller and Hager 2010, the impulse product method snow already uses for the
height; Fritz et al. 2004). In a lake or bay most of them are long waves: their length (period times speed) is many
times the depth, so they travel at sqrt(g h), shoal, run up the far shore and reflect.

Technique. The ripple layer is a shallow-water solver (Chentanez and Mueller 2010), which carries long waves
exactly, so the wave is seeded as an initial condition rather than painted on: one sine period of height H/2
(crest leading, zero net volume), flat across the width with cosine-tapered ends, plus the progressive long-wave
velocity u = eta c / h on the faces so it runs one way (a height-only hump would split into two half waves). Its
length is the period times sqrt(g h) at the entry depth, at least eight cells; its height at most 0.78 h (solitary
wave breaking, McCowan). Two impulse slots carry it to the GPU (a negative radius marks it), so no new buffers.
Water with no solver (a river's ribbon) gets a splash of the crest's height through impulse(). Test:
docs/bench/water_surface/wave_test.gd (-s): 0.5 m, 4 s in 4 m of water arrives where sqrt(g h) puts it (within
0.6 m after 2 s), holds 0.24 of its 0.25 m crest and leaves 0.006 m behind.

## River plumes and settling (19 Nov, coordinator's ask after mud's debris flows)

What happens. A tributary, a slipping bank or a debris flow puts its load in at one side of a river, and the load
runs down that bank as a plume: a brown ribbon against clear water that widens slowly and reaches the far bank only
after some tens of channel widths (the plumes below confluences in every aerial photograph; Rhine and Mosel at
Koblenz, Rio Negro and Solimoes for kilometres). Where the water slackens (eddies by the banks, pools, the inside of
bends) the silt drops out and lays a skin of mud on the bed.

Technique. Depth-averaged advection-diffusion, the standard model for transverse mixing (Elder 1959; Fischer, List,
Koh, Imberger and Brooks 1979, Mixing in Inland and Coastal Waters, ch. 5; Rutherford 1994, River Mixing):
- Along: each lane of the river's cross samples carries its load at its own speed (semi-Lagrangian), so the fast
  thread outruns the banks.
- Across: eps_t = 0.6 d u* for natural channels (0.15 in straight flumes; Rutherford gives 0.3 to 1.0), u* from
  Manning (u n sqrt(g) / d^(1/6)); flux weighted by the shallower depth, solved implicitly per section (Thomas), so
  any step is stable and mass is kept. The mixing length is about 0.4 u W^2 / eps_t: a 20 m river 1 m deep at
  1 m/s (u* 0.11) mixes over about 2.4 km, some 120 widths.
- Settling: Krone's (1962) deposition rate w_s C (1 - tau_b / tau_d), tau_d 0.1 Pa (Mehta and Partheniades 1975:
  0.06 to 0.15 for cohesive silt and clay); w_s by Stokes for 13 um silt (0.15 mm/s) and five times slower for ash
  and char, the same as the lake e-folding times already used. The fast thread (tau_b about 10 Pa) carries its load
  on; slack lanes by the banks drop theirs. What settles is kept as a deposit in kg/m2,
  `WorldWater.sediment_deposit_at()`, for the ground to lay as silt.
- Secondary currents in bends (helical flow, which pushes a plume to the outer bank) are left out: they need a 3D
  velocity the ribbon does not carry.

The shading reads the load from a sections-by-lanes texture (its third channel the section's half extent, so the
shader finds the lane from its distance across), in raster and the path tracer alike.

## Sea-cave water (20 Nov, Paulo: "research the latest techniques ... first")

The question: the ocean plane runs on under sea cliffs, so inside a sea cave passage it shows a flat copy of the sea's
waves; CaveNetwork3D already solves the surge in the passage (a 1D long wave: delay sqrt(g h), Green's law, damping).
How do engines and games put the right water in an enclosed space?

Two parts, everywhere:
1. Take the open sea out of the space.
   - Crest (Unity): clip surface data, an extra LOD channel the surface reads, written from signed-distance primitives,
     convex hulls or a texture; above 0.5 the surface is cut (surface only; "Portals and Volumes" also remove the
     underwater volume). https://crest.readthedocs.io/en/stable/user/clipping.html
   - Unity HDRP: Water Excluder, a mesh marking screen pixels that get no water (raster only; from above only).
     https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@15.0/manual/WaterSystem-waterexcluder.html
   - Unreal Water plugin: Water Body Exclusion Volume hides overlapping water bodies and fails water queries inside.
     https://dev.epicgames.com/documentation/unreal-engine/water-body-actors-in-unreal-engine
   - Ship games (Assassin's Creed IV Black Flag, Sea of Thieves): a hull-shaped mask drawn first (depth or stencil)
     so the sea is not drawn inside the hull. https://simonschreibt.de/gat/black-flag-waterplane/ ,
     https://history.siggraph.org/?p=84316
   Screen masks (stencil, excluder) do not reach the path tracer; a clip the surface shader evaluates in world space
   (Crest's signed-distance primitives) does, as the alpha-scissored surface our water already uses for PT shadows.
2. Put the enclosed water's own surface there: a separate body with its own level (Crest water bodies, Unreal custom
   water bodies). For waves meeting walls the research method is Water Surface Wavelets (Jeschke, Skrivan,
   Mueller-Fischer, Chentanez, Macklin, Wojtan, SIGGRAPH 2018: wave packets that reflect off obstacles, any scale), and
   for detail on top of a shallow-water level, Jeschke and Wojtan 2023, "Generalizing Shallow Water Simulations with
   Dispersive Surface Waves" (SIGGRAPH 2023). https://visualcomputing.ist.ac.at/publications/2018/WSW/ ,
   https://research.nvidia.com/labs/prl/shallow-water-simulation

Plan for the fork:
- Clip: the ocean (PhysXWaterSurface3D) reads a list of capsules (the sea caves' passage segments, radius = half width,
  from CaveNetwork3D) and cuts its surface inside them where rock is overhead, in raster and in the path tracer's
  any-hit (as the scissored medium), a few decimetres in from the mouth so the seam sits under the arch.
- Surface: PhysXSeaCaveWater3D (branch valence/sea-cave) draws the surge's level, width and current with the river's
  surface, no state of its own; it overlaps the cut by the same margin so no gap shows.
- Later, if the cave water should slosh and reflect: wave packets (Water Surface Wavelets) on that surface, the
  passage walls as reflectors, fed by the sea's waves at the mouth.

Built (20 Nov, Paulo picked "also add wall-reflecting waves"):
- The cut starts at the arch, not the mouth: CaveNetwork3D finds `covered_from`, the first point along the passage with
  the ground over the arch's crown (+0.3 m). Before it the passage is open to the sky and the sea's own waves go on.
- A hard cut at the arch showed a line where the sea's raster look (sky reflection) met the cave surface's. The two
  now cross-fade over `fade_length` (4 m) in from the arch: raster blends by alpha (sea alpha x (1 - w), cave surface
  alpha x w); the path tracer, which has no blending, keeps one surface per sample (stochastic transparency, Enderton
  et al. 2010) over 2 mm cells of a PCG hash, which a pixel's jittered samples average. A dithered raster cross-fade
  (LOD style) was tried first: without TAA it shows as stipple.
- Wavelets on PhysXSeaCaveWater3D, on the CPU (a cave is small): a grid of 0.5 m along x 12 across (the passage's width
  as -1..1, so it follows the walls) x 16 directions; semi-Lagrangian steps at the group speed of 1.5 m waves over the
  local depth plus the surge's current; a back-trace that leaves the width or the back of the cave is mirrored there
  (direction mirrored, wall_reflection 0.85 of the height kept); at the mouth the sea's short waves come in (rms =
  the surge history's rms x wave_inflow_share 0.5, cos^2 spread round the passage); 2% angular diffusion a step;
  decay over 12 s. Height = sum over directions of amplitude x the profile buffer (one periodic line, 51.2 m, waves
  0.6 to 4 m with a Phillips k^-3 spectrum, deep-water dispersion over 4 m, unit variance), each direction offset by a
  fixed random phase. Drawn as geometry (rows every 0.25 m, 17 lanes), so the path tracer has the real waves; steep
  faces (slope > 0.35) break white.

## High-water marks (22 Nov, coordinator: WorldWater.high_water_at for vegetation's wrack lines)

Vegetation strings wrack lines (drift litter, silt, combed grass) along the last flood's highest water. Rivers and
lakes answer `WorldWater.high_water_at` through `contract_water_high_water_at`.

- **Stage at another flow.** At-a-station hydraulic geometry (Leopold and Maddock 1953, USGS PP 252): depth ~ Q^0.40,
  width ~ Q^0.26, speed ~ Q^0.34. The fitted 0.40 folds in the spread over the banks, which a fixed-width Manning
  channel (Q^0.6) leaves out, so each section's flood stage is its bed plus depth x (Q_flood / Q)^0.40.
- **Which flood.** The season's mark is the median annual flood (QMED in the Flood Estimation Handbook, about the
  bankfull flow, a 1.5 to 2 year return: Leopold, Wolman and Miller 1964). `flood_peak_ratio` (default 6) sets it as a
  multiple of the base flow; real rivers range from a few times their mean flow to twenty and more for small steep
  catchments. The default 6 is a judgement for mid-size temperate rivers. `flood_peak_day` (default 110, late April)
  dates it: snowmelt in spring; set winter days for rain-fed rivers.
- **Storms.** A storm that lifts a section (river) or the level (lake) above the season's mark leaves its own mark with
  its time on the weather's clock (`time_scale`), kept for a year. The highest mark answers, as the contract says.
- **Lakes.** A lake whose outlets set its level (`level_from_flows`) solves the same broad-crested weir for the flood
  inflow (flood_peak_ratio times the rivers' base flow plus the catchment's). Still water: no direction. A lake at a
  fixed level answers no mark. The mark answers over the lake's domain; past the shore the ground stands above it.
- **Reach.** A river answers within three flood half-widths of its centre line, enough for any floodplain the
  section's width implies; vegetation compares the ground with the mark, so higher ground takes none.
- **The sea's strandline (22 Nov).** Wrack on a beach lies where the storm's swash reaches: the 2% exceedance run-up
  of Stockdon, Holman, Howd and Sallenger (2006, Coastal Engineering 53), R2 = 1.1 (0.35 b sqrt(H0 L0) + sqrt(H0 L0
  (0.563 b^2 + 0.004)) / 2), L0 = g T^2 / 2 pi, b the foreshore slope (WorldGround's, read 2 m either side; 0.1 when
  no ground answers); on dissipative beaches (Iribarren under 0.3) R2 = 0.043 sqrt(H0 L0). The year's storm waves are
  `storm_wave_ratio` (default 4: annual-maximum over typical Hs on exposed Atlantic and North Sea coasts, about 6-10 m
  over 1.5-2.5 m) times the waves the shore gets now (shore_wave_height, capped by the wind sea, so a lake's fetch
  caps its own), on `storm_day` (default 15, mid-January); their period grows as the square root of the height (storm
  seas keep a steepness near 1 in 25). Higher waves seen in the last year leave their own line. The direction is up
  the beach (the swash's). Every water surface without outlets and with shore_waves answers this, so fixed-level lakes
  get their wind-wave strandline too. No tides or surge in the sea yet: when they come, the still level becomes the
  spring high tide plus the surge.
- **Only near the water (24 Dec 2026).** The sea answered for every place in its reach, 4 km inland too, and read the ground four
  times for the beach's slope each time: most of what the grass fields' flood maps cost. A reader can now say how low
  its ground is, `high_water_at(position, least)`: a water whose highest mark anywhere (`contract_water_high_water_top()`:
  for the sea the run-up on the steepest beach) lies below that is not asked. The flood maps pass the lowest ground of a cell and
  the eight round it, less 20 m. Ground above the mark never showed it. What changes
  is the border between two waters' marks (a river's with the sea's, a high lake's with a river's), where the bilinear
  map mixed two heights up to 361 m apart: compared at each metre on nine maps of the valley walk, 57 to 90 of 147,456
  places lose their mark, none of them under the mark of its own cell, and 269 to 479 gain one, 88 to 97% of them under
  it. Places that disagree with their own cell's mark fall from 1,203-1,380 to 839-968 a map.
- **On its own shore (24 Dec 2026).** Enclosed water (a `surface_mesh` outline) answered its mark for the whole square round
  its outline, so a lake at 450 m marked a valley floor 325 m below it as flooded. Inundation maps count low ground only
  where it is connected to the water (NOAA, Detailed Method for Mapping Sea Level Rise Inundation, 2017).
  A lake keeps each ripple cell's distance to its outline (a vector distance transform, Danielsson 1980). Past the outline
  its mark holds up to 100 m, never on ground below the still level (a rim keeps that dry; for a lake fed over a weir the
  level its base flow keeps, so a beach under a flood keeps its mark), and a storm's only as far as the
  swash runs up a beach of that slope. A lake's storm also took the open sea's 11 s swell; it now takes its own wind
  sea's period, so a 200 m lake at 4 m/s keeps a mark 3 to 7 cm over the still level where it was 30 to 75 cm.
  Test: `docs/bench/water_surface/lake_marks_test.gd`.

## White water round bodies in the water (24 Nov, Paulo: "only if realistic")

**The gap.** Every other white water persists and fades (whitecaps, shore foam, rock contact foam, live-flow foam, boat
hull and propeller foam), but a body that is not a boat (a character wading or running through the shallows, a wheel
fording, a floating prop drifting in a current) only pushes ripples. Paulo's bar: foam only where it would really form.

**The physics.** White water round a surface-piercing body is air entrained where the free surface breaks against it:
the bow wave spills over and the lee cavity ventilates. Both are set by the Froude number on the body's width,
Fr = U / sqrt(g D), U the speed of the water past it.
- Ageorges, Peixinho and Perret (2019, Phys. Rev. Fluids 4, 064801, "Flow and air-entrainment around partially
  submerged vertical cylinders"): air is entrained in the cavity behind the cylinder past a critical speed, and the
  flow changes regime at Fr_D about 1.2 (drag then linear in Fr). Gonçalves et al. (2015) studied the low range, Fr_D
  0.07 to 0.36. Chaplin and Teigen (2003): the run-up and lee cavity grow as Fr^2; Keough et al. (2016): the
  bow fountain's height ~ Fr^2; Hay (1947): fully ventilated at larger Fr.
- So slow wading (a 0.5 m wide body at 1 m/s: Fr 0.45) makes ripples and no white water; running through the shallows
  (3.5 m/s: Fr 1.6), a wheel fording a stream or a post in a fast current does churn it. Falling in entrains air in
  the impact crown and cavity on the same measure with the entry speed.
- Lifetime: it is the sea's own bubbly foam, draining in seconds as the whitecaps do (Callaghan, Deane and Stokes 2013, two regimes of whitecap foam decay), so it
  fades with the surface's own foam persistence and rides with the water.

**How others do it.** Crest registers foam inputs (`RegisterFoamInput`, "Add From Texture") into its persistent foam
sim, faded by `Foam Fade Rate`; moving objects otherwise only make dynamic waves. Sea of Thieves draws foam round
objects from the depth buffer, blurred over frames with feedback (Ang et al. 2018). Both add it unconditionally; we
gate it by the Froude number.

**What we build.**
1. `WaterBodyContacts` (the bodies in `world_contact`) measures each piercing body's speed through the water, its
   horizontal speed against the water's flow and its vertical speed against the surface's rise and fall, and its
   Fr on its width. Foam is churned in at `body_foam` per second times smoothstep(0.8, 2.0, Fr) (none below the
   onset, full where the bow wave breaks and the lee ventilates), over a patch growing from the body's radius to twice
   it with Fr (the run-up and cavity ~ Fr^2). Falling in through the surface does the same once, on the entry speed.
2. Sea and lakes (`PhysXWaterSurface3D`): a fine persistent foam grid round the camera (the boat wakes' solver, foam
   only, 48 m at 25 cm; the shore ripple grid is 16 m a cell on a generated coast, far too coarse), fading over
   `foam_persistence`, read with the wakes' foam so it shades, damps the chop and path traces as all foam does. It
   runs only while there is foam on it.
3. Rivers (`PhysXRiver3D`): straight into the live window's flow foam, which is already carried with the current and
   fades over `flow_foam_persistence`, so the white water trails downstream of a wading leg.

`body_foam` (1, on) on both; 0 = off.

## Remote swell (24 Nov, Paulo's pick from the ocean gap analysis)

**The gap.** `swell` only narrows the local wind sea's spreading (Horvath 2015's swell term): the long waves still run
with the wind, at the wind sea's own peak. A real open sea is nearly always two systems at once: the local wind sea
and swell from a distant storm, longer, more regular and from its own direction. Their crossing is the lumpy,
criss-crossed look of open water in Black Flag and Sea of Thieves.

**The established method.** Two-peaked (bimodal) sea-state spectra: Ochi and Hubble (1976, six parameters, a swell and
a wind-sea generalised Pierson-Moskowitz peak summed), Torsethaugen (1993, two JONSWAP peaks, the North Sea design
spectrum in DNV-RP-C205). Horvath (2015, "Empirical directional wave spectra for computer graphics", section 6.1)
recommends the same sum for graphics. Each system keeps its own directional spreading; swell that has travelled far is
very narrow: Mitsuyasu's cos^2s(theta / 2) with Goda's (1985) s_max 75 for long-decay swell (10 for wind waves, 25 for
short-decay swell), s = s_max (w / wp)^5 below the peak and s_max (w / wp)^-2.5 above. A swell's frequency spectrum is
JONSWAP with a sharper peak (gamma 3 to 7); Goda's (1988) significant-height form sets it straight from Hs and Tp:
S(f) = beta Hs^2 Tp^-4 f^-5 exp(-1.25 (Tp f)^-4) gamma^r, beta = 0.0624 / (0.230 + 0.0336 gamma - 0.185 / (1.9 +
gamma)) (1.094 - 0.01915 ln gamma), so its variance is Hs^2 / 16.

**What we build.** `swell_height` (Hs, m), `swell_period` (Tp, s) and `swell_direction` (the direction it travels,
world xz, independent of the wind) on PhysXWaterSurface3D. The spectrum pass adds the swell term (gamma 5, s_max 75,
the TMA depth factor as the wind sea's) to every cascade's band, unscaled by `wave_amplitude` (that is the wind sea's).
Default on for open sea: Hs 1.2 m at 11 s, a moderate North Atlantic swell (the common case: Young 1999, "Wind
generated ocean waves"; Semedo et al. 2011, J. Climate 24, swell dominates the open ocean most of the year), crossing
the default wind at 37 degrees. Enclosed water (a `surface_mesh` lake) gets none. The rock contact foam's wave height
takes both systems (variances add). Changing them regenerates h0 in place, like the wind (no rebuild).

## Wave impact spray on rocks and cliffs (24 Nov, Paulo's pick from the ocean gap analysis)

**The gap.** A crest meeting a sea stack or a cliff foot draws the rock contact foam ring (swelling as it arrives) but
throws nothing up the face: the white column that is the signature shot of a rocky coast in a swell.

**The physics.** Peregrine (2003, "Water-wave impact on walls", Annu. Rev. Fluid Mech. 35): gentle waves are
"perfectly reflected" (a standing wave, the water rising and falling at the face); a wave breaking or about to break
as it reaches the face focuses into a vertical jet ("flip-through"), or slams an air pocket, or arrives broken as an
air-water mixture; the wave's shape just before impact decides which. A freely breaking wave already moves at two to
three times sqrt(g (h + H)), and the wall can drive "water velocities many times greater"; the jet "rapidly breaks
up into drops", and for large waves "there is always a substantial entrainment of air". Impulsive wall pressures
grow as the wave nears breaking at the wall (Takahashi, Tanimoto and Shimosako 1994's impulsive pressure coefficient);
depth-limited breaking is McCowan's H / h = 0.78. The ramp from 0.4 below is our judgement, not a measured onset.

**How others do it.** Black Flag and Sea of Thieves trigger splash effects where waves meet rocks and hulls (hull
depth probes in Black Flag); Crest leaves it to the user's particle systems. None ties it to the breaking state.

**What we build (`impact_spray`, on).**
1. Sites: the rock contact map's water cells 0.1 to 0.6 m from a steep face (steepness over 0.5, so beaches, which
   spill their waves, are left to the shore breakers), each with the direction out of the face.
2. Every fourth physics tick, 384 sites within 90 m of the camera: a crest arriving (the surface up by a good part of
   half the significant height and still rising), breaking by H / h (0.4 to 0.78, H about twice the crest's rise,
   h the seabed's still depth there) or by the whitecap fold test, times the face's exposure to the waves' travel
   (both the wind sea and the remote swell, by variance; 0.3 on flanks the waves bend round to).
3. The jet: droplets launched up the face, leaning a quarter out over the water, at (1.5 + 1.5 breaking) sqrt(g H)
   (peaking 1.1 to 4.5 wave heights up), carried a little downwind; and the white cloud of broken water, soft puffs
   as wide as the jet is high (the crest spume's), slower and held up longer. Gentle reflection makes none.
`impact_spray_amount` (8000) caps the droplets alive; the cloud gets a sixteenth. The rate follows the impacting share.

## Waves reflected off cliffs, sheltered behind stacks (24 Nov, Paulo's pick from the ocean gap analysis)

**The gap.** The FFT sea runs through rock as if it were not there: no choppy, confused water in front of a cliff where
the reflected waves cross the incoming ones, and no calmer water in the lee of a stack or a headland.

**The established methods.**
- Reflection. In front of a reflecting wall the sea is the incident waves plus their reflection: for a straight
  vertical wall the reflected field is the incident one mirrored across the wall (the method of images; a partial
  standing wave with the reflection coefficient Kr, Dean and Dalrymple, "Water Wave Mechanics for Engineers and
  Scientists", ch. 4). Heights double at the face (an antinode), the horizontal motion into it cancels. Kr is near 1
  for a smooth vertical wall and falls on slopes with the surf similarity parameter (Battjes 1974; Seelig and Ahrens
  1981): beaches reflect little, natural steep rock somewhat less than a wall.
- Shelter. Behind a barrier the waves reach the shadow only by diffraction round its ends. Penney and Price (1952)
  showed Sommerfeld's half-plane solution applies to water waves behind a semi-infinite breakwater (Wiegel 1962's
  diagrams); the amplitude is one half on the geometric shadow line and falls into the shadow with the Fresnel
  parameter v = e sqrt(2 / (lambda s)) (e how far into the shadow, s the distance behind the edge), as in optics'
  knife-edge diffraction (ITU-R P.526's fit J(v) = 6.9 + 20 log10(sqrt((v - 0.1)^2 + 1) + v - 0.1) dB). A narrow stack
  (both edges within a Fresnel zone) casts almost no shadow; a wide cliff a deep one.
- In graphics, reflection and diffraction come from wave simulations (Jeschke and Wojtan's water wave packets 2017
  and surface wavelets 2018, iWave/eWave grids, Crest's dynamic waves): costly over a large sea, and they carry only
  the waves the grid resolves. The image and Fresnel-zone forms act on the FFT sea itself.

**What we build (near the camera, over the rock contact map, now 16 m of distance range).**
1. Reflection (`wave_reflection`, 0.8): every ocean read (height, displacement, derivatives, the filtered normal)
   adds kr times the sea at the point's mirror image across the nearest face, the vectors and the displacement's
   Jacobian mirrored (R = I - 2 n n^T, J' = R J R). kr = wave_reflection on vertical faces (contact steepness 0.5 to
   0.9; beaches none), eased off between 8 and 16 m from the face (the map's reach; a finite face's reflection also
   spreads). Raster and path tracing draw the same geometry; sample_height() adds it too, so floaters feel it.
2. Shelter (`wave_shelter`, on): on 1 m cells, up the waves' travel (the wind sea and remote swell by variance) to
   the first rock standing out of the water within eight wavelengths; the rock's two edges across the travel give
   two half-plane amplitudes, summed up to 1. Stored in the contact map's alpha, it multiplies the ocean's fade (so
   height, chop, normals and foam all calm alike, raster and path traced, and sample_height() matches). Rebuilt when
   the map is re-measured or the waves turn by 5 degrees or lengthen by 15%.
Limits: the map covers 96 m round the camera, so a headland's lee beyond it is not seen; the shore waves (ray-traced
over the seabed) already refract round headlands on their own.

## Lamps above the water (24 Nov, Paulo: "would we get two distinct lighted zones?")

A spot or a torch shone onto clear water from above should give two zones: the patch on the surface (its
glint, already drawn by Godot's own lighting of the water) and the patch on the bed, smaller and dimmer, joined by
a beam in the water. Raster had neither of the last two right: the clear-water view showed the bed as Godot lit it,
straight through the air with no surface and no water on the way down, and the lamp scattered nothing in the water.
Lamps under the water were handled only with the camera under it ("Lamp beams under water").

**What the physics says.**
- At a flat surface the light bends toward the vertical (Snell, n = 1.33) and loses its Fresnel reflection. The
  bent tube of rays is squeezed: a lamp at height a over a bed at depth b lights the bed below it as a lamp at
  a + b/n straight overhead would (the paraxial limit). Off to the side the exact spread is
  E_h = I T sin(i) / (rho d rho/d i), with rho = a tan(i) + b tan(t) and
  d rho/d i = a / cos^2(i) + b / cos^2(t) * cos(i) / (n cos(t)) (the ray-tube or "n^2 law of radiance" result;
  Mobley, Light and Water, 1994, ch. 4; the same geometry as the Snell window seen from below).
- The one ray from the lamp to a point under the water is found from sin(i) = n sin(t) along the lamp-to-point
  plane: one unknown (where it crosses the surface), solved by Newton's method from the paraxial point in three
  or four steps (as Hanika et al. 2015, Manifold Next Event Estimation, solve the general case per path).
- The water then absorbs and scatters per channel over the water leg only; a beam is the single scattering of
  that light along the view ray (Nishita et al. 1987; as the sun's in-scatter and the underwater lamp beams).

**What others do.** Games draw lamp beams in water with froxel fog (Wronski 2014; Godot's Volumetric Fog), which
has no surface to bend at and a grey medium, or with hand-placed light-shaft cards. Neither refracts.

**Built (raster).** WaterRasterReflections (sea and rivers) hands the shader the four omni or spot lights whose
light comes nearest the camera, in Godot's own terms (range window, falloff exponent, spot cone and rim). In the
clear-water view:
- water_lamp_at: the lamp's light at a point in the water, bent at a level surface (Newton), Fresnel, the tube's
  spread above, the spot's cone along the ray in the air. A lamp under the water shines straight.
- water_lamp_beams: 12 jittered steps along the refracted view ray within each lamp's range, the phase
  (Henyey-Greenstein, the water's own anisotropy) and the extinction on both legs.
- water_lamp_bed: the bed's lamp light as Godot drew it on the screen, put right: each lamp's share of the bed's
  light (its straight irradiance on a level bed against the sun's and sky's, the bed's colour cancelling) times
  the bent irradiance through the water over the straight one.

**Limits, said plainly.** No shadow shafts in the raster beams: a spatial shader cannot read a lamp's shadow map
(Godot keeps them in its own atlas). The path tracer draws the shafts. No lamp caustics in raster (the sun's come
from a projected map; a lamp's would need its own). The surface is taken as level for the bend (waves move the
patch on the bed in the path tracer only).

**Built (path tracer).** The sun's caustics map (bent photons over straight twins; Gruen 2019, Yang and Ouyang 2021)
gains a lamp map: the one omni or spot light whose light reaches nearest the map's centre, brightest by the inverse
square. Its photons leave the lamp evenly over the tangent plane of its axis (a spot's cone, an omni light's lower
60 degrees), each weighted by the lamp's intensity that way and its texel's solid angle (cos^3), so a photon bent into
another texel brings its own power; the map is the lamp's perspective view, the depth its distance. A point lit by
that lamp multiplies its shadow ray's light by bent over straight. Under flat water this is the bend itself (the
patch on the bed drawn in toward the vertical and brighter), under waves the moving lines. Dry surfaces within 30 cm
of the lamp (its housing, its glass) let the photons through, as the lamp's shadow rays see it past them. While a
lamp's photons meet no water, one pixel in sixteen probes for it. 
**Later the same night (Paulo: "All three").** Four lamps at once: the four brightest round the map's centre,
each with its own map of 256 texels across (the same memory as the one 512 map). The beam in the water bends too: a
scattering point in the water lit by a lamp over it probes straight up for the surface, solves the same refraction
point as the raster (Newton), spreads the light as the bent tube does, and casts two shadow rays, the water leg up
through the surface and the air leg on to the lamp (rt_volume_bent in the raygen). So the beam narrows toward the
vertical under the surface as the patch on the bed does. Waves move the patch's lines (the map) but the beam's bend
takes the surface as level over each point.

On phones (29 December 2026): the bed's lamps are summed as they go. Their values were kept in two arrays indexed in a loop, which a
phone's compiler puts in memory for every pixel, and a pixel out of a lamp's range still traced its bent ray (four Newton steps).
Now it skips that lamp: the light is zero past the range, and the bent path is never shorter than the straight one. Arm's offline
compiler, Mali-G68, the harbour demo's sea: 299 to 286 load/store cycles, its limit. The picture is the same bit for bit under one, two
and four lamps.

## The sea's any-hit pass (22 Nov, a sea-cave PT frame lost the GPU)

At a sea cave the path-traced frame cost grew with pixels times samples, about 72 ms of 83 at 480x270 and one sample. No sea property changed it. The sea writes ALPHA (the shoreline cut-out) and TRANSMISSION, so it gets its own any-hit shader. That shader ran the whole surface (FFT cascades, foam, shore trains, rings) for every candidate: the camera's ray, each bounce, and each shadow ray crossing the water. At a cave almost every path crosses the sea several times. NVIDIA's ray tracing best practices say to keep any-hit shaders minimal: alpha test and little else.

Built: `IN_ANY_HIT` is a constant built-in (true only in the any-hit stage, false in raster and the closest hit), so the compiler drops the branch a stage never takes. The sea's any-hit pass computes only the coverage (clip capsules, shore signal, edge softness) and the light it lets through. The foam's share of a shadow comes from the mesh's own foam (v_foam): the per-pixel lace is finer than a shadow shows. The river shader (physx_river_3d.cpp, also the sea caves' and PhysXLiveWater3D's) takes the same branch: the lapping waterline, the bank fade and the sediment, without the ripples, foam structure or live waves.

## Grazing sea under the path tracer (25 Nov, coordinator: raster and PT water disagree at night)

With the sun off, the path traced sea reflected about a third less sky toward the horizon than raster, and at
8 m/s about half. Debug views ruled out the sky itself (mirror mode shows it at full strength) and the far-sea
filter. The cause is the lobe the slopes finer than the pixel go to. Raster mirrors the sky over three
Gauss-Hermite slopes of a Gaussian (Cox and Munk 1954; Bruneton, Neyret and Holzschuch 2010). The path tracer
widened a GGX lobe of the same variance, and GGX's long tail of steep facets is what the eye sees at a grazing
view: they face it, so their Fresnel is low. A Monte Carlo of both at roughness 0.26 and n.v = 0.04 gives 0.62
for the Gaussian (raster's quadrature: 0.65) and 0.41 for GGX with Smith masking; multiple-scattering
compensation (Turquin 2019) only wins back 0.05, so the loss is the distribution, not the energy.

Built: under the path tracer the water draws one facet per path from that Gaussian, weighted by the area it
turns toward the ray (rejection on the projected area, which is linear in the slope), and keeps a GGX lobe of
`pathtraced_glint_roughness` (0.1) for the sun's next-event estimate. The passes average to the filtered sea.
The swash's rough edge keeps its GGX roughness. Raster's sun and lamp glitter lobe moved from GGX to Beckmann
(alpha^2 = 2 sigma^2, Walter et al. 2007's Smith fit) to match: GGX's tail had lit the whole near sea with a
sheen of a sun far off its mirror direction.

Result (sky only, horizon rows): calm sea, raster 121 / PT 84 before, 135 after; 8 m/s, raster 91 / PT 54
before, 123 after, and within 10% of raster from 40 px below the horizon down. The sun's path narrows to its
waves in both renderers. The last strip at the horizon of a windy sea is now brighter in PT than raster;
raster there hides more slope (its footprint is unbounded at grazing, the path tracer's caps at 50 pixels).

## Sky light in the water under the path tracer (25 Nov, same mismatch)

Seen from above with the sun off, the path traced water was nearly black (raster: teal), and a rock's shade on
the sea kept 13% of the lit water against raster's 50%. A land surface lit by the same sky matched raster
exactly, so the sky was right and the water lost it. A debug colouring of the sky by bounce showed no path
leaving the water upward ever reached it.

- **The surface met from below.** The water shader writes NORMAL for both faces facing up. The engine flips a
  back face's normal before the shader's code, as raster does, so a shader that replaces NORMAL must flip it
  itself. Left facing up, the refraction lobe saw the ray arrive from behind and dropped the path: nothing left
  the water by refraction, so the bed and the water saw no sky, and the sun's light off the bed never left
  either. Fixed in the shader.
- **Next event estimation of the sky through the interface.** Forward-scattering water (g ~ 0.85) needs
  several scatters to turn a downward ray round, so the sky reached its scattering events rarely within the
  bounce budget. Each scattering event in a medium now samples one cosine-weighted direction up to the
  surface's back face (its geometric normal), refracts it out with the exact Fresnel transmittance and traces on
  to the sky as a diffuse bounce, so the miss shader gives the sky exactly as an escaping path gets it.
  The path's own escape straight after that event (out through the surface, then a miss) is dropped in
  raygen, so the sky is not counted twice. This is the environment's share of what manifold next event
  estimation (Hanika, Droske and Fascione 2015) does for lights behind a refracting surface; the lamps
  already have their own (`rt_volume_bent()`).

Result: the sky-only water from above went from (4, 5, 6) to (6, 24, 27), and the rock's shade from 13% to 28% of
the lit water. Against the level land surface's sky share, the path tracer now reads about 0.6 of the
expected sky-lit water and raster about 1.6.

### Its cost, and the light probe path (8 Dec)

On the sea bench (CPU driver, 320x180, 16 spp) the custom sea made the trace about 6x the standard material's
(2.7 s to 17-20 s a frame); caustics off changed nothing, refraction off brought it back to 2.7 s. Each scattering
event in the water traced the probe up to the surface and the air leg to the sky, and both ran the whole water
closest hit (waves, foam lace, rings, reflections) only for a distance, a geometric normal and the medium flags.

`rendering/pathtracing/medium_probe_light_path` (restart, on): probes that only ask where the water's surface is
(`MEDIUM_PROBE_FLAG` with the photon flag: this sky light, the lamps' `rt_volume_bent()`, `rt_medium_gap_start()`)
run the material's `IN_ANY_HIT` branch in its closest hit, the light path the water shader already keeps for its
any-hit (coverage, TRANSMISSION from the mesh's foam, IOR, ABSORPTION, SCATTERING); the air leg is a visibility ray
(terminate on first hit, skip closest hit: only a miss counts, and only the miss shader runs). Sources: NVIDIA, "Best
Practices for Using NVIDIA RTX Ray Tracing (Updated)" (2022, rev. 2023: end visibility rays on the first hit, keep
any-hit minimal, simplify shading where rays are incoherent); NVIDIA Q&A on Capcom's RE Engine path tracing (July 2026:
light visibility tests instead of material lookups). No shipped game's in-water sky light was found documented (2024-26);
analytic single scattering under a flat surface (Premoze and Ashikhmin 2001; Monzon et al., EG 2024, downwelling
attenuation) was not taken: it loses the shade of rocks and shores over the water that this sampling exists for.
The air leg is exact; the probe differs only where the per-pixel foam lace is fully opaque (the mesh foam stands in).
The scattering a probe writes to the pixel's medium image (no bubbles) is rewritten by the next entering hit, or the
camera's own medium probe, before anything reads it.

That gave about 5% (16.9 to 16.1 s, image 63.9 dB): the probes were not the cost. Scattering off brought the frame to
5.6 s, so the scattering events were, and each one first traced its segment to the surface beyond, ran that surface's
whole closest hit (material and light samples), then drew the collision and dropped the shading.
`rendering/pathtracing/medium_free_flight_first` (restart, on): past the camera ray, a segment in a scattering medium
draws its collision before the trace (the same channel pick and exponential draw) and traces only that far; a hit is
the no-collision case, a miss short of t_far is the collision. This is the order PBRT's volumetric path tracer and
production renderers use (Fong et al., "Production Volume Rendering", SIGGRAPH 2017 course): the medium interaction is
decided before the surface is shaded. Same estimator, so the image matches in expectation: 12.6 s against 17.2 s (both
off), mean colour within 0.2%, the difference pure noise (PSNR rises 12 dB per 4x4 average: 24.4, 36.3, 42.6, 48.3 dB).

## The sea's trace cost on the 4090, and the open sea's any-hit (9 Dec, coordinator: performance)

Nsight GPU trace of the sea bench (`--view=sea --spp=1`, native 2560x1440, 3 bounces): the trace is 72.7 ms of an
89 ms frame (the export lists two frames' dispatches; 145 ms was their sum). The simulation, FFT and the BLAS
updates are about 1.5 ms together. Per million pixels (20 ms) it is close to the meadow's (16-24 ms), with the same
shape: shader issue at 8% of peak, the register file 95% allocated (about 15 warps an SM), L2 hits 98%. The GPU waits
on rays.

The sea is alpha-tested (the shoreline cut-out), so every candidate a ray meets anywhere on the ocean, kilometres
from any shore, runs the any-hit's shore_signal() (wave heights, the shore wave, five noise layers, the swash). Shadow
rays run any-hit on everything anyway (gl_RayFlagsNoOpaqueEXT, for the transmitted shadow). NVIDIA's best practices put
marking geometry opaque, and keeping any-hit minimal, near the top.

Built: the any-hit's deep-water early out. shore_signal() is the depth less at most the swash's reach and the edge
jitter (offset <= swash_reach x activity, jitter >= -swash_edge_breakup x activity; the run-up, a B-spline of
non-negative run-ups, only adds), and the coverage is smoothstep(0, soft, signal) with soft <= shore_edge_softness. So
where depth_r() >= activity x (swash_reach + swash_edge_breakup) + shore_edge_softness the coverage is exactly 1, and
the test is skipped: the same image to the bit, one depth lookup instead of the whole test for nearly every candidate.

Not built: an opaque open sea in the BLAS. The mesh follows the camera and the shore is fixed in the world, so the
triangles that need a test change every frame; splitting them into an opaque and a tested geometry, or a per-triangle
opacity micromap, means rebuilding index lists or micromaps each frame. Sized first: `WATER_RT_ANYHIT=opaque` (env,
timing only: it loses the cut-out) traces the sea with no any-hit for camera and bounce rays, and `=full` restores the
whole test, so one PC run gives today's cost, the early out's, and the ceiling a geometric split could reach.

Also built, off by default (it changes the image): `rendering/pathtracing/medium_max_scatter_events` (restart, -1 =
no limit). The 8 Dec runs above found the scattering events, not the probes, to be most of the water's cost (16.9 s
to 5.6 s with scattering off), and each event adds a sun shadow ray and the sky probe and its air leg. Past the cap
the water stops scattering the path and attenuates it by the similarity relation, sigma_a + sigma_s (1 - g) (van de
Hulst 1980; Wyman, Patterson and Bigio 1989, the same reduction water_sediment.h uses): the strongly forward light
(g ~ 0.9) counts as unscattered, the rest is lost. RTX Remix's translucent materials only absorb with distance. Cloud
check (sea view, 320x180, 4 spp, cap 1): the open water comes out about 9% darker than the full walk, as the lost
multiple scattering predicts. Paulo judges it on PC frames against a 1024 spp reference before it can be a default.

### Scattering past the cap: the similar medium (13 Dec)

The cap above dropped the multiple scattering: past it the water only absorbed, with sigma_a + sigma_s (1 - g) as
its extinction. The forward light was kept, the rest was lost, and the open sea came out about 9% darker. The sea's
water is a strong scatterer in blue: sigma_a (0.202, 0.058, 0.026) /m, sigma_s (0.092, 0.102, 0.124) /m, g 0.90.
That gives a single-scattering albedo of 0.31, 0.64 and 0.83, so in blue most of the light the walk carries has
scattered several times.

Technique: the first-order similarity relation used as a medium to walk, not as an extinction. Water and the
similar medium (scattering sigma_s (1 - g), isotropic phase, the same absorption) share their diffusion-limit
transport: the same reduced scattering and absorption. So their multiple scattering agrees, while the similar
medium needs about 1 / (1 - g) fewer events: ten times fewer for g = 0.9. Sources: van de Hulst 1980 and Wyman,
Patterson and Bigio 1989. Zhao, Wu, Ramamoorthi and Bala ("High-Order Similarity Relations in Radiative Transfer",
SIGGRAPH 2014) use these relations to speed up Monte Carlo rendering, with first-order speed-ups of 3x to 8x. They
also note where first order fails: optically thin regions and regions near a boundary, where the low orders carry
the look (section 4.2). In the sea those orders are the first events under the surface, so the hybrid keeps them
exact:
- The first N events (rendering/pathtracing/medium_max_scatter_events) take the water's own phase function. This
  keeps the sun's shafts, the glow round the refracted sun and Snell's window.
- Past them the path walks the similar medium. It draws its free flights with the reduced extinction, scatters
  isotropically, and does both light samples at each event (the sun's shadow ray and the sky through the surface)
  with g = 0.
- A shadow ray that leaves the water from such an event is dimmed by the similar medium's extinction.
  SHADOW_SIMILAR_MEDIUM_FLAG (bit 30 of a shadow ray's input) tells the any-hit to use sigma_a + sigma_s (1 - g).
  Without the flag, the sun reaching a point 10 m down would be counted with the full extinction: exp(-1.5) instead
  of exp(-0.38) in blue, the forward-scattered sunlight lost again.
- Cap 0 walks the similar medium from the first event: the cheapest setting, and the one that loses the shafts.

No newer source: neither the 2024-26 shipped path tracers nor the talks give a cheaper estimator for water's own
scattering. RTX Remix's translucent materials only absorb with distance. Monzon, Gutierrez, Akkaynak and Muñoz
("Real-Time Underwater Spectral Rendering", Eurographics 2024) split the light the same way: exact single scattering
with shadows, and an analytic multiple-scattering term from the diffuse attenuation Kd (Preisendorfer, Mobley) with
no shadows, checked against a spectral path tracer. Their analytic term assumes a horizontally even sea and a flat
bed. The similar walk keeps the real geometry (shading, the bed, rocks), so it is the one built here; theirs is the
fallback should the walk's remaining events still cost too much.

Off by default until 28 Dec (below), when it was judged against the full walk's high-sample reference.

Tried and dropped (14 Dec): the bed reached through the similar medium lighting itself through it too (its sun
shadow rays with SHADOW_SIMILAR_MEDIUM_FLAG, carried to the hit by a payload bit). Lavapipe sea view, 320x180, 16 spp
x 4 frames, mean of the water rows against the uncapped walk (R, G, B): cap 1 went from 0.969 0.947 0.948 to 1.000
1.025 1.035, cap 0 from 0.978 0.963 0.980 to 1.039 1.085 1.100. It overshoots: the bed's direct sun is the unscattered
beam, which the full extinction counts right; the similar medium's extinction only stands for the diffuse light. So
the bed keeps the full extinction, and the cap's few-percent darkening is not its shadow. Left for the 4090 judge
against the 256 spp reference, where cap 2 (0.989 0.980 0.976 here) is the likely pick. (Wrong: the uncapped walk it was held
against is itself too dark. See the next section.)

### The similar walk judged against a long reference: on by default (28 Dec)

Why: on the 4090 a camera under the valley's river costs 117 to 123 ms of trace, against 24 without the water.

`docs/bench/water_scatter`: a channel 4 m deep, boulders, banks, a hull; HDR averages held against 20 to 64 frames of
16 samples without a limit, 8 bounces and 8 water segments. The budget as shipped is 3 and 4. Found:

- **The full walk is too dark as shipped.** At g = 0.9 a path needs tens of events to turn round, and the budget ends
  it after a few. The 13 and 14 Dec checks used that walk as their reference, which hid what follows.
- **The limited walk lost the same light.** Once a path walks the similar medium it finds none of the light the water
  only turns a little. That light has to come with the sun's own ray, through the similar medium's extinction, at every
  point from which the walk goes on in it: the surfaces met there (the 14 Dec change, right in kind) and the last event
  that still has the water's own phase function. SHADOW_SIMILAR_MEDIUM_FLAG now marks both.
- **First order was too coarse.** sigma_s (1 - g), even in every direction, treats all forward light as never having
  scattered and came out 2 to 17% too bright once the light above was counted. The second order keeps the phase
  function's first two moments: sigma_s (1 - g^2) with anisotropy g / (1 + g), the delta-Eddington scaling (Joseph,
  Wiscombe and Weinman 1976), as Zhao et al. 2014 suggest for higher orders.
- StandardMaterial3D's water ignored the flag in both shadow walks (any-hit and inline).

Brightness against the reference, the error of 10x10 pixel tiles, and the noise of one frame:

| Scene | No limit, before | 1 event, now the default |
| --- | --- | --- |
| Milky water, camera in it | 0.85, 17%, 1.10 | 1.00, 3%, 0.34 |
| Three times as murky | 0.71, 30%, 1.59 | 1.07, 9%, 0.24 |
| The same water as the first, from the bank | 0.98, 7%, 0.18 | 0.99, 4%, 0.12 |
| Clear sea water, a shader of its own | 0.94, 8%, 0.91 | 1.00, 3%, 0.44 |
| Four times that | 0.89, 14%, 1.88 | 1.03, 6%, 0.34 |

No channel is more than 8% off (the first version of this change lost a third of the red in the last row).

Counted (`BERLENGA_PT_LEAF_COUNT`, one sample, own shader): points lit in water 31,988 to 22,641 in clear water and
72,867 to 39,923 in the murky one, each a sun ray, a probe and an air leg.

On the 4090 (v0.1.1, first order, without the light fixes; under the river, trace): no limit 118 ms, 2 events 109, 1 event
106, none 99. The card ran 1.24 times slower than usual in that session and the times are divided by that. So a limit of 1
takes about a tenth off, and some 75 ms more than the same spot without water (24) are not its scattering events.

Counted in the valley under the river (640x360, no plants, no limit, one frame, a pixel): 1 camera segment, 2.3 in water,
0.2 in air; 2.2 points lit in water, each a sun ray and a probe; 2.0 surfaces met, 1.1 light rays and 0.9 sky rays from
them. 68,482 of the 108,000 probes for caustics entered water (63%): from the next frame on those tiles send every
photon, up to 1.7 million a frame, three rays or more for each that enters water. How much of the 75 ms they are is not
measured (row RIVER_SPLIT).

### An opaque open sea per ray type (13 Dec)

The cut-out is not the only reason the sea runs its any-hit everywhere. The water writes TRANSMISSION, so its
entry has RT_MAT_FLAG_CUSTOM_TRANSMITTANCE, and _rt_geometry_opaque() leaves any such surface non-opaque for every
ray: shadow rays need the any-hit to pass the sun through the surface (Fresnel, then the water's extinction on the
way out). Making the open sea opaque is therefore a per-ray-type question:
- Camera and bounce rays (and the medium probes): on deep triangles the any-hit only accepts. These rays can take
  the sea as opaque.
- Light shadow rays from under the water: every crossing needs the any-hit. These rays must keep it.

Geometry flags, instance flags and opacity micromap states are per geometry or per instance, not per ray. The ray
flags that act per ray (OpaqueKHR, NoOpaqueKHR, ForceOpacityMicromap2StateEXT) apply to every instance a ray meets
(Vulkan spec, "Ray Opacity Culling"; the instance and micromap overrides come before them). The design that fits the
Vulkan rules:
- One BLAS with an opacity micromap of special indices only. VkAccelerationStructureTrianglesOpacityMicromapEXT
  allows micromap = VK_NULL_HANDLE when every index is a VkOpacityMicromapSpecialIndexEXT. The indices are FULLY_OPAQUE
  on triangles deeper than the shoreline test can reach (the any-hit's own early-out bound, made conservative over
  the triangle by a min-depth pyramid) and FULLY_UNKNOWN_OPAQUE elsewhere. They are written by a compute pass each
  frame, since the mesh follows the camera. NVIDIA's best practices: flag geometry opaque wherever possible, and
  split opaque and non-opaque triangles, which may stay in one BLAS.
- Two TLAS instances of it. The radiance instance has mask RT_VIS_MASK alone, so camera and bounce rays meet it with
  its micromap. The shadow twin has DISABLE_OPACITY_MICROMAPS, so the geometry's non-opaque flag rules and the
  any-hit runs as today. Its mask is the one bit that camera, bounce and shadow rays all leave out of the main TLAS
  (bit 1, the transparent camera lane, which only the transparent TLAS and the reflection motion-vector query read),
  and light shadow rays add that bit.
- Build flags: ALLOW_DISABLE_OPACITY_MICROMAPS, needed for the twin. Either ALLOW_OPACITY_MICROMAP_UPDATE, so a
  refit takes the new indices, or a rebuild every frame.
- Needs rendering/pathtracing/opacity_micromaps (off on main) and a device with VK_EXT_opacity_micromap. Lavapipe
  has none, so nothing of it can be checked in the cloud. Without micromaps the sea traces as today.

Measured first, by the profile-first rule. BERLENGA_RT_RADIANCE_OPAQUE=1 (env, timing only) traces camera and
bounce rays with gl_RayFlagsOpaqueEXT, so they run no any-hit at all. That is a tight ceiling for the design above:
only the shore band's few triangles would keep theirs. The sea bench has no other alpha-tested casters, and its cut-out
is drawn solid. The micromap build follows only if the 4090 shows the ceiling is worth it.

## Water in the editor

The editor runs no solver (PhysXWaterSurface3D builds no wave textures there), so a lake or sea shows as still
water with the game's own material. Two things drew it black: the reflection uniforms (sun, baked sky, lamps) were
only set while the game ran, so the surface mirrored nothing; and per-pixel normals read the wave textures that the
editor never builds. In the editor, the node now feeds the reflections through the editor's own camera
(WorldContracts::get_view_camera) and uses the flat sheet's own normal, which is exact for still water. Built
without PhysX, TerrainGenerator3D's water sheets take a clear-water StandardMaterial3D (transmission as a volume,
IOR 1.33, attenuation from the same absorption) in place of a bare grey mesh.

A new water node (a lake just dug) has no sky bake of its own for its first frames: it takes the last panorama any
water node baked of the same sky, and while none has landed yet it draws unmirrored (its own colour, as with
raster_reflections off) instead of a black mirror of the missing sky.

## Tide (3 Dec, Paulo's pick: "Build a measured tide")

The sea had one still level. A real coast rises and falls twice a day and its range swings between springs and
neaps every 14.77 days, which moves the waterline, the surf zone and the band of wet sand.

Technique: harmonic tide prediction, the method every national tide table uses (Pugh 1987, "Tides, Surges and
Mean Sea-Level", ch. 4; Schureman 1958, "Manual of Harmonic Analysis and Prediction of Tides"). The height is a sum
of constituents f H cos(V + u - g):
- H and g: a tide gauge's measured amplitude and Greenwich phase lag for each constituent (its harmonic constants).
- V: the equilibrium argument at Greenwich from the Doodson numbers, built from the mean sun's hour angle
  T = 180 deg + 15 deg/h UT and the mean longitudes of the moon (s), sun (h) and lunar perigee (p) (Meeus 1998,
  ch. 25 and 47). M2 V = 2T - 2s + 2h; S2 2T; N2 2T - 3s + 2h + p; K1 T + h - 90; O1 T - 2s + h + 90.
- f and u: the nodal modulation over the moon's 18.61-year node cycle N (Pugh 1987, Table 4.3).

Five constituents (M2, S2, N2, K1, O1). Their defaults are a real gauge's: NOAA CO-OPS station 8443970, Boston
(harcon, 5-year vector average 2015-2019): M2 1.371 m / 109.2 deg, S2 0.208 / 146.2, N2 0.305 / 76.7,
K1 0.143 / 205.6, O1 0.116 / 187.1. Another coast uses its own gauge's constants in the tide_* properties.

Checked against NOAA's own prediction for Boston (28 high and low waters in December 2026). With M2 + S2 only, the
turns were 25 min rms and the heights 0.27 m rms. N2 brings in the perigee springs (NOAA's largest daily range that
month is 4.11 m on 25 Dec, against 2.39 m at the 17 Dec neap), and K1 + O1 bring in the diurnal inequality. With
all five the turns are 11 min rms and the heights 8 cm rms. The spring range comes out at 4.03 m. The neap range
comes out 0.35 m low at 2.04 m, which the smaller constituents left out would close (docs/bench/water_surface/tide_test.gd).

Wiring (PhysXWaterSurface3D tide_enabled, on for the generated sea):
- The time is the active WeatherMap3D's SkyClock (get_julian_day, UT). With no clock the sea stays at its mean level.
- The surface follows in 2 cm steps. A 1.4 m semidiurnal tide moves at most 0.2 mm/s, so at real time that is one
  step every couple of minutes. Each step is one pass over the ripple grid, with no rebuild:
  - The per-cell depths are the mean level's plus the tide, so the waterline, swash, shore foam band, wet sand,
    is_wet and sample_depth all follow.
  - The shore waves' shoaling is baked again.
  - The solver's rest level and the material's water_level move.
- The seabed is measured once at the mean level and kept. A remeasure or a footprint resets that copy.
- Left out: storm surge (the weather's pressure and wind set-up), and shallow-water constituents (M4 is 0.02 m at
  Boston).

TerrainGenerator3D knobs (same day): changing sea_level, river_runoff or river_month after the auto generation built
its water now generates the ground again and rebuilds the water, once per frame at most. The coast follows the sea
level, and the channels are cut to the flows.

## Shader feature variants (7 Dec, coordinator: the water shader's compile time)

The surface's shader (about 117 KB of GLSL per pipeline) took 20 to 50 s per pipeline on lavapipe, two pipelines
per surface, and every water node paid for every feature whether it used it or not: Godot's shader compiler keeps
code behind a `uniform bool` (a dynamic branch), and a `false` constant in its place did not help either (measured:
the driver still compiled it).

Technique: static feature permutations, as Unity's `shader_feature` keywords (a variant only for the keyword sets
materials use; Unity manual, "Shader keywords" and "Declaring and using shader keywords in HLSL") and Unreal's static
switch parameters (a permutation per material instance; UE5 docs, "Material Parameter Expressions") do, and as
Godot's own BaseMaterial3D does by writing a shader per feature set. Godot's shading language has no user
specialisation constants, so the variants are preprocessor ones: `#ifdef WATER_HAS_<feature>` round the code, with
`WF_<uniform>` standing for the uniform where the feature is in and `false` where it is out.

- Features: shore waves, detail waves, rock contact foam (with wave reflection and the lee), flow (baked or live
  flow, advection, plumes), shore ground. Each joins the node's variant the first time the node turns it on and
  stays in (one compile, not one per toggle). Underwater, caustics, lamps and rain stay dynamic: they switch as the
  camera moves.
- Contact foam joins only once the contact map holds a rock face, wash or lee: an empty map reads as open sea in all
  three of its functions, so leaving it out changes nothing. It was most of the cost (lee_at() runs inside every wave
  sample through fade_r()).
- The surface is held back (undrawn) until its first step has settled its features, at most four frames, so the
  first variant compiled is the one kept.
- Off switch: physics/physx_3d/water/shader_feature_variants (on). Off compiles every feature, as before.
- 24 Dec: the normal and foam per vertex (NORMAL_MODE_PER_VERTEX, and the editor's still sheet) are a feature too. The
  path tracer runs vertex() in its hit shaders, so the any-hit held the whole foam for a branch the default never
  takes. The rock and body foam is read once instead of twice, and both phases of the current go through one call of
  the foam's pattern, which compilers inline at every call. Measured on a small sea, SPIR-V instructions after
  spirv-opt with the variant's flags folded: the vertex part alone takes the any-hit from 86,190 to 39,464 and the
  closest hit from 311,037 to 248,318, and that pipeline's build on lavapipe from 119 s to 88 s.
- 24 Dec: Forward+ compiles the shore ground into every water. A sea over generated ground had it and a lake beside it
  did not, so one scene built the largest hit shader twice for four texel fetches. It adds 1.1% to the lake's closest
  hit (344,884 to 348,620 instructions, measured as above) and nothing runs while its uniform is off.
- Measured (lavapipe, Mesa shader cache off, 320x180): a default sea's two pipelines 89 s and 92 s with every feature,
  29 s and 36 s as its variant; frames identical (bit for bit). The water_surface bench's river view (rock, shore
  waves, detail) uses those features, so it compiles about what it did; its frames differ run to run by the same
  32 dB with either setting (the simulation is not bit-repeatable).

## The plunging lips' CPU cost (14 Dec, audit item 8; Paulo: "own thread now, GPU if the 4090 says")

### Where the time goes

Surf bench (`docs/bench/water_surface --view=lip --raster --breakers`), per tick, cloud CPU. Under lavapipe
(contended): crest search 2.7 ms, rings 1.6, mesh packing 1.5, spray 0.5. Headless: search 2.6 ms, of which
1.75 ms fills the wave state at about 24,000 candidate nodes (n = 160: almost the whole grid on this beach), and
0.8 ms walks the cells for crests. The search costs that much with no lip alive. The lips are small: 2,000-20,000
vertices (about 4,000-26,000 triangles), 18-vertex rings every 20 cm of crest.

### How others do it

No shipped game builds breaker geometry on the CPU each tick. Horizon Forbidden West (Malan, SIGGRAPH 2022) plays
one authored breaking cross-section along wavefront curves in the vertex shader. 2XKO's rolling shore waves
(Unreal Fest, March 2026) are a procedural vertex-shader displacement. Unreal's Water plugin draws its waves in
the material and has no plunging lip. Crest and HDRP run the whole sea on the GPU. NVIDIA's ray tracing best
practices (updated) for geometry whose topology changes: rebuild the BLAS rather than refit, or keep a fixed
topology with inactive (NaN) triangles.

### Step 1 (built): the lips on their own thread

`physics/physx_3d/water/breakers_thread` (on): the tick that built the lips now starts `_breakers_compute()` on
the surface's own thread (not the worker pool, whose queue stalled the tick for 95-160 ms on 9 Dec) and goes on.
The compute also packs the mesh into the renderer's layout (`RenderingServer::mesh_create_surface_data_from_arrays()`,
what `ArrayMesh::add_surface_from_arrays()` runs on the caller's thread). The node's internal process, later in
the same frame, waits for it and hands over the mesh and the spray, so the frame that is drawn is the one the
tick built, as before. Everything that rebuilds a grid the compute reads (shore waves and ground, seabed, readback
caches, wave obstacles, the next tick) waits for it first. Wakes are read through their own locked caches, and
nodes are freed only after process. Off, the tick builds and hands over in place, as before.

### Step 2 (built 14 Dec, `breakers_gpu`, on since 23 Dec): the lips bent on the GPU

The lips are already drawn with the water shader (`BREAKER_LIP`), which has the whole surface height (cascades,
wakes, reflections, shore waves) and the shore wave field (`shore_wave_tex_*`). So the lip can be a fixed mesh of
ring slots whose vertex() builds each ring from a small per-crest table (`add_ring()` in GLSL), as Horizon plays its
cross-section along curves: the CPU keeps only the crest search, a table of a few hundred crest pieces a tick. The
path tracer already re-runs vertex() on captured meshes. Unused slots collapse to NaN (NVIDIA's inactive
triangles). The winding per triangle (now picked on the CPU) becomes a fixed winding plus the shader turning the
ring's order where the sheet folds. The 4090 timing of step 1 decides it.

As built: the breaker thread writes one 16-float record per ring (crest, travel, jet speed u, flight tau_max, crest
height, sink, thickness, growth, face width and sharpness, splash age and thickness) into an RGBA32F texture, 256
records a row. The template mesh is ring slots of 2 (samples + 1) vertices whose UV2 is (slot, vertex); the shader
rebuilds `add_ring()`'s cross-section, and a gap record between segments gives NaN so its quads drop out. One fixed
winding is enough: the CPU's winding test reduces to the crest direction's sign, which the mesh is rebuilt for.
Under path tracing the lip is `rt_vertex_dynamic` (captured each frame). Lavapipe, curl view, frame 60: CPU and GPU
lips match (the remaining pixel differences are spray particles, which differ run to run).

### The GPU lips' look options (14 Dec, Paulo: "room for improvement whilst we revamp it?"), all off until judged

- Denser curl: `breakers_gpu_samples` (8 = the CPU's; 16-24 cost only vertices).
- Root on the drawn surface (`breakers_gpu_root`): the crest height from `surface_offset()` this frame instead of
  the CPU readback, as Horizon and Guerrilla's 2024 rolling waves get for free by bending the ocean mesh itself. On
  lavapipe at 30 fps no visible change: the readback heights already sit on the drawn surface there.
- Splash-up (`breakers_gpu_splash`): a second tube per slot. Data: the first splash-up "can rise as high as the
  original plunging crest elevation" and later ones decay (Bonmarin 1989, JFM 202); jet tip 1.90-2.01 m/s vs crest
  1.31 m/s at impact, about 28 degrees below horizontal, splash toe 1.64-1.80 m/s (Erinin, Liu, Wang and Duncan 2023,
  Plunging breakers Part 1, tables 2-3); droplets over 0.29-0.40 of a period (Part 2). Model: parcels leave the
  touchdown point (which travels with the crest) with vertical speed g tau_hit (back up to the crest's height) and a
  lead over the crest of 0.6 u (toe lead 0.25-0.37 c over jet lead 0.45-0.53 c); the sheet is where the parcels
  launched over the time since touchdown are now, thinning over 0.29-0.40 T. Time since touchdown comes from the
  stage at the lip's own rate (tau_hit over 0.45 of stage), an approximation. Not modelled: second and later
  splash-ups, the splash thrown backward. Tang, Adcock and Mostert (arXiv 2510.02486, Oct 2025) model the splash's
  drops as two colliding rims (ligament and end-pinch breakup, rim speed alpha times the phase speed), for spray
  rates, not shape; a lead for the spray if it ever follows the splash sheet.
- Crest spacing (`breakers_crest_spacing`, 0.2 m): 0.1 m gives about 1.3x the rings on the curl view.


### The lip up close (24 Dec)

From a few metres the lip was a flat white sheet with a straight end: its white water was a smooth number per vertex
mixed straight to white, its normal had no detail, and it stopped dead on the line where two fronts meet.

- Foam carried with the water. Water at a point of the sheet was thrown tau seconds ago, from where the crest stood
  then: crest - c tau along the wave's travel. That place names the parcel for as long as it flies, so the foam
  (`wf_structure()`, the pattern of the white water beside it) is read there and streams down the sheet while the crest
  runs on. The ring's record carries c in its flag (1 + c).
- Drawn out along the throw, with bubble relief and ridges across the crest, as a jet runs out in streaks.
- The edge ends in tongues a few decimetres wide, of torn foam only (raster: the sheet's alpha; the path tracer, whose
  lip writes no alpha, keeps the even edge apart from the mesh's own tongues before it lands).
- The foam trailing behind the bore is counted back from the crest. It was counted from the phase's zero, but a steep
  front puts the crest up to 0.4 of a wave ahead of that: clear water behind the bore, then foam from a hard line. Its
  fall-off is gentler behind steep fronts (3 a wave, not 5), so it reaches as far as it did.
- The end where two fronts meet needs nothing of its own. The straight cut went once the fronts round into each other (see
  "Fronts that cross behind a pier"). A taper by |grad phase| / k was tried and taken out: it reached 0 of 23,063 slices of
  the lip in the harbour.

The shape itself is still the measured one above (Erinin, Liu, Wang and Duncan 2023). No newer talk on drawing a
plunging lip was found than those already listed.

## River water is not pure water (22 Dec, the far shallow river read as land)

A smooth reach 0.5 m deep, seen 300 to 1000 m away at about 23 degrees, showed its bed (RGB 99, 91, 77) and read as
land. At that angle the surface reflects only about 8% (Fresnel), so what the eye gets is nearly all the light coming
up out of the water. Two things were wrong with that light, in raster and path tracer alike.

### 1. The water was nearly pure

The river took pure water plus a hand-set tint (absorption 0.6, 0.14, 0.1 per metre, scattering 0.09). Real rivers
carry dissolved organic matter (CDOM, the tea colour) and a fine wash load at every flow, and those dominate their
optics:

- **Dissolved organic matter.** The median absorption at 440 nm over 110 Waikato river sites, 2018-2023, is 0.96 per
  metre (Waikato Regional Council, Regional river water quality monitoring programme: data report 2023, TR24-09, 2024).
  The spectrum is not one exponential: Brezonik et al. 2015 (Remote Sensing of Environment 157, 199-215) fit 400-460
  nm and 460-650 nm apart; for waters under 5 per metre at 440 nm, S = 0.0088 and 0.009 per nm. At the bands (650, 550,
  450 nm) 0.96 gives 0.15, 0.36 and 0.88 per metre: far more than pure water in the green and blue (0.065, 0.02).
- **Wash load, from clarity.** Black disc visibility is 4.8 over the beam attenuation at 550 nm (Davies-Colley 1988;
  Zaneveld and Pegau 2003). In 96 New Zealand rivers at baseflow it spans 0.25 to 10.75 m, 7% under 1.2 m and 31% over
  4 m, and suspended matter gives 87% of the attenuation on average (Davies-Colley and Close 1990, Hydrobiologia 208,
  "Water colour and clarity of New Zealand rivers under baseflow conditions"). Default 3 m, about the middle: c(550) =
  1.6 per metre; less pure water and the CDOM leaves 1.2 for particles, taken as mineral fines at their own absorption
  and scattering per kg/m3 (water_sediment.h, Babin et al. 2003): about 5.5 mg/L, the turbidity of a few NTU those
  surveys report.
- **Pure water** itself now: Pope and Fry 1997 absorption (0.36, 0.065, 0.02) and Morel 1974 scattering (0.0022 at 500
  nm, as lambda^-4.32: 0.0007, 0.0015, 0.0035).

Built: `PhysXRiver3D.dissolved_organic_absorption` (440 nm, per metre, 0.96) and `clarity` (black disc, m, 3; 0 = no
wash load). The wash load adds to the sediment contract's load, so a flood still browns it on top. A peat or blackwater
stream is 5-25 per metre (Brezonik et al. 2015); a glacial river's clarity is under 0.5 m; a spring-fed chalk stream's
over 5.

### 2. The light out of the water was 1.78 times too bright

Radiance crossing from water into air spreads into a solid angle n squared larger, so the radiance above is the
radiance below over n^2 = 1.78 (Nicodemus 1963; Mobley 1994, Light and Water, 4.3; Veach 1997, 5.2). This is the bulk of
why a wet or submerged bed reads darker than the same bed dry: Lekner and Dorf 1988's 1 - p, p = 0.475, is the same
factor with the surface's mean reflectance. Neither renderer had it:

- **Path tracer.** The refraction lobe left the eta^2 scale out, "it cancels once a path leaves the medium again". It
  does for a path that leaves through the surface by the lobe, but not for light found by next event estimation in the
  water: the sun and lamps through the surface come in as irradiance (power), which is right as it is. So the bed and
  the water's own sun-lit glow came out n^2 too bright from the air, while the sky-in-water estimate
  (`rt_water_sky_direct`), which also left n^2 out, happened to cancel. Now the lobe carries PBRT's radiance-mode scale
  (n_i / n_t)^2 (not for caustic photons, which carry power), and the sky-in-water estimate takes its n^2.
- **Raster.** `water_clear_through_ex()` (bed, its caustics, in-scattered sun and sky, the turbid two-stream) and
  `water_lamp_beams()` now return their light over n^2; the underwater surface's view up through Snell's window takes
  n^2. The surface's own transmittance stays the blend's.

Left to the path tracer only: the light the surface reflects back down onto the bed (1 / (1 - 0.48 R), a few percent
over a dark bed).

### 3. Checked against measured rivers: silt scattered too little (22 Dec, Paulo: "compare with photos")

Photos mix in exposure, white balance and sky, so the check uses measured water colour instead: GLORIA (Lehmann et
al. 2023, Scientific Data 10, 100; PANGAEA 10.1594/PANGAEA.948492, CC BY 4.0), the global set of in situ remote
sensing reflectance with its own water quality. Its rivers (249 spectra, mostly US coastal plain rivers and the Red
River in Viet Nam; 155 unflagged with a_CDOM(440), Secchi depth and Rrs, 142 also with TSS) were run through the
medium with each one's own measured dissolved matter and load (Lee et al. 2002 for Rrs from b_b / (a + b_b), Lee
et al. 2005 for K_d, Lee et al. 2015 for the Secchi depth). Ratios, model over measured, medians (IQR):

| particles | Rrs(550) | red / green (measured 0.99) | Secchi depth |
| --- | --- | --- | --- |
| b* 0.2 m2/g, g 0.95 (before) | 0.21 (0.08-0.41) | 1.27 | 1.09 |
| b* 0.45 m2/g, g 0.924 (now) | 0.74 (0.27-1.42) | 1.28 | 0.66 |

- Hue was already right after section 1: olive to brown, as measured; the old pure-water default was navy, its blue
  over green about ten times the rivers'.
- Brightness was not: about five times too dark. The mass-specific scattering of 0.2 m2/g was under half the
  measured: Babin et al. 2003 (L&O 48, 843) measured b*(555) of 0.42-0.54 m2/g in mineral-dominated coastal water;
  Neukermans et al. 2012 (L&O 57, 124) a median c*(650) of 0.45 and b_b*(650) of 0.010 m2/g (b_b / b about 0.022).
  And the particles' g of 0.95 was not the backscattering ratio of 0.02 that its comment cited: that is Petzold's
  average particle phase function, g 0.924 (b_b / b 0.0183; Mobley, Sundman and Boss 2002). HG at 0.95 backscatters
  about 0.011. Both are measured values now (water_sediment.h); the rivers' own spread of a factor of five in Rrs
  for the same load and dissolved matter covers what is left.
- A river set by `clarity` (black disc, so beam attenuation) keeps its clarity: the wash load behind it falls by about
  half, and its backscattering per unit attenuation rises about 1.3 times. A flood's load in kg/m3 is now about twice
  as opaque, as measured (a few centimetres of visibility at a few hundred mg/L).

## What a phone pays for a water pixel, and the foam's noise (24 Dec)

Arm's offline compiler (cycles on a Mali-G68, the phone tests' slower GPU) over every pass the ship demo draws in a
frame put the sea's surface shader first, well ahead of the smoke, the fluid and the waves' own compute passes. With
the demo's settings and every loop written out, a pixel without foam costs about 230 cycles; one with foam cost up to 690. The difference is
`wf_structure()`: one call is a few hundred values of a hash (three layers of holes, each with four octave sums and
nine cells of three values, then rafts, scum and grain), and a pixel can call it for the sea's foam and again for the
shore's.

**What others do.** Lattice noise reads its random numbers from a table (Perlin 1985; Olano 2005 for GPUs). Hashes
took over in shaders to save a texture and to never repeat. Measured side by side, the table is still the faster one
(Valdenegro-Toro and Pincheira 2019, "Implementing Noise with Hash Functions for Graphics Processing Units": 4.6 ms
against 6.2 and 7.0 for the best hashes). No newer comparison on phone GPUs turned up.

**Built.** `wf_lattice`, 256 x 256 cells of the same hash (red: the cell; green and blue: the two offsets the holes
read), made once and shared by every water shader. A noise value is one gather of its four corners, blended in the
shader with the same weights as before: the sampler's own filter has 8 bit weights, whose steps the foam's relief
(the foam's screen derivatives) would show up close. Compatibility reads the four corners one by one. The pattern is
the same as before over cells 0 to 255 and repeats from there (below 0 too), per octave; the octaves differ in size and
angle, so their sum doesn't repeat with them.

The table is each shader's default texture. The path tracer ignored those and read white, so a path traced river's foam
came out as a flat sheet; it now falls back to the shader's default as rasterization does, for every custom shader.

Parts multiplied by zero are skipped, which changes nothing: the bubble grain (past about 26 m from the camera), the
rafts (18 m), the clumps (79 m), the strands and scum of thin foam, and every layer where the foam is too thin to pass its threshold.

Inside a cell 16 bits are enough (`mediump`), which a phone does twice as many of.

One call: about 220 cycles before, 70 after. The worst water pixel in the demo: 690 to 370. (The compiler counts a
loop's body once: loops have to be written out before counting, `[[unroll]]` and spirv-opt's `--loop-unroll`.) Over one lattice the new
noise is the old one to 2 in 255; over 60 m of foam the mean cover is 98.98 against 98.40 of 255.

**Where it runs in the demo** (default settings, Mobile; share of the screen where the whole pattern is worked out,
before and after): boat 13.1% and 10.7%, beach from above 20.6% and 14.2%, by the pier 45.8% and 26.0%. The water
covers 41%, 59% and 54%.

**Next.** The water without its foam: "A pixel of surf works the wave out once" below. The noise sum itself: "The foam's
noise sum in one read".

## A pixel of surf works the wave out once (phones, 24 Dec)

**Problem.** The counts above left the surf out: the demo's surf shader is only built once its waves have been baked.
With it, a water pixel without foam costs 414 cycles on a Mali-G68. Most of that is one function asked again and again:
`shore_wave()` ran 11 or 12 times a pixel (once for the foam, four times for the normal's differences, once for each
of the six steps toward the sun), and the still water's depth was looked up up to 11 times at one spot.

**Method.** Split what changes slowly along a wave from what changes fast. Over a few metres only the phase moves; the
height, the breaking stage and the shape of the front hardly do (the same split as in wave textures and other
crest-following models: Jeschke and Wojtan 2017, "Water Wave Packets"; Jeschke et al. 2020, "Making Procedural Water
Waves Boundary-aware"). A `ShoreTrain` holds the slow part for one spot, `shore_profile()` gives the wave at a phase.

- **The march to the sun** reads the phase and the height anew at each step (one lookup for both trains) and takes the
  rest from the pixel's own spot. Ripples and wakes are read as before. It ends where the ray stands above the
  highest water it can meet, as a heightfield's maximum mipmaps end a ray (Tevs, Ihrke and Seidel 2008): the waves' and
  ripples' highest point from the CPU's copies, the wakes' from theirs, and the surf's highest crest within 6.5 m, baked.
- **The normal** takes three points round the pixel instead of four, 8 cm off, each with its own slow part. Moving only the
  phase was cheaper still (206 cycles in all) but lost the glints where the wave dies against a pier: there the
  height changes within a few centimetres, and the drawn surface with it. The phase comes from its gradient, not from
  lookups, whose 8 bit filter weights are too coarse for differences this small.
- **The depth** at the pixel's spot is looked up once. Water deeper than the edge can ever move skips the edge, swash and
  wet sand (as the path tracer's any-hit does).

**Counts.** Loops written out, surf, no foam, all six steps: 414 cycles before, 245 after. In the demo's harbour the surf
reaches everywhere, so most rays still take five or six steps; without surf fewer are left.

**Where it runs in the demo** (default settings, Mobile; share of the water that skips the shore's edge): boat 86%,
beach from above 78%, by the pier 68%.

**The look.** Without surf not one pixel changes (water bench, Mobile and Forward+). With surf, on one frozen moment of the
demo, the march changes 0.3 to 1.1% of the pixels by more than 8 of 255 and the normal 1 to 4%, in the glints on steep faces.

### The lip is the sea's water

The breaking lip's sheet was painted in the water's flat tint while the sea round it showed the light and silt in the
water, so breakers over a silty beach carried bright blue strips. In raster the lip is now a sheet of that same water:
what lies behind shows through as much of it as the view crosses, and it scatters the light such a sheet does. The
path tracer always did this. It also mirrored only sky, on both faces, where the sea beside it mirrors the beach: now
only the face turned to the eye mirrors, and with the sea's own screen reflections. Where the sheet still rides the
crest it is not drawn; it comes in as it parts from the wave.

A pier's step no longer counts as the slope a wave breaks over. It made the waves plunge along the pier and end there as if
cut; now the curl dies down over the last three metres before a wall.

## What the vertices hand to the pixels (phones, 27 Dec)

A GPU counts what passes from a vertex to a pixel in vectors of four, and a lone float takes a whole one. An Adreno 830
passes 28, and the renderer keeps 15 for itself. The water's shader declared 13 of its own and its breaking lips one or two more:
on a Galaxy S25 (25 Dec) the lips' material was refused ("29 used, maximum supported is 28") and they were not drawn. The
sea itself just fitted.

- **Packed**: the vertices' normal, places and six single values share three vectors. The sea uses 3 and the lips 5.
- **Counted right**: a varying set in `fragment()` for `light()` never leaves the pixel, and the shader compiler already
  made it a plain variable. The limit's check counted it all the same (5 of the water's 13).
- **Tested**: `BERLENGA_MAX_SHADER_VARYINGS=28` gives a desktop a phone's limit; `docs/bench/water_surface/varyings_test.gd`
  compiles every kind of the sea's shader under it (tools/precheck.sh).

## The foam's noise sum in one read (phones, 25 Dec)

**Problem.** With the wave worked out once, a foam pixel of the demo's surf still costs 375 cycles on a Mali-G68, 130 of them
the foam. It asks `wf_fbm()` 24 times, and each is three octaves: three gathers and their blends.

**What others do.** Shipped seas read tiled foam textures (Sea of Thieves, SIGGRAPH 2018; Crest and Unreal's Water plugin), which
show their repeat or lose the torn edges and bubbles. Baking the procedural function itself keeps them, if it repeats
exactly. Noise with a lattice taken modulo its size does (Perlin 2002; Gustavson and McEwan, "Tiling simplex noise and flow
noise in two and three dimensions", JCGT 2022), but turned octaves, which hide the grid, normally break the period.

**Method.** The octaves are turned and scaled by matrices of whole numbers: ((2, -1), (1, 2)) is 2.24 times finer at 27
degrees, ((1, -5), (5, 1)) is 5.1 times finer at 79 degrees. A whole-number matrix sends every period of the lattice to a
period, so the sum repeats exactly every 32 cells. It is baked once at 1024 x 1024 in half floats with mipmaps (2.7 MB,
rows on the worker threads), and `wf_fbm()` is one read.

- **The level** is two finer than the pixel's own. At the pixel's own level the foam's holes and grain wash out; the thresholds
  after the sum need its contrast. Two was picked over 1.5 (up to 5.5% of the pixels off in a grazing view) and 2.5.
- **Up close**, where a pixel is under a quarter of a texel, the sum is worked out as before. There the straight lines between
  texels would show in the relief and the torn edges. Both are the same function, so nothing marks the change. The path
  tracer gives no pixel size and always works it out.
- **No visible repeat**: the reads use scales from 0.5 to 38 and two turns, so their periods never line up.

**Counts.** Loops written out, surf and foam, Mali-G68: 375 cycles before; 306 where every read finds the table, 390 where none
does (the check and the mipmap level cost 15). Texture unit 113 to 85.

**The look.** Seven views from 1.2 to 30 m: mean brightness within 2%. The foam's pattern is a new one, because its octaves turn
by other angles; its size, contrast and density are the same.

**What it reaches.** Over 99% of the foam's reads find the table in three views of the ship demo's harbour (720 lines).

## The screen march's projection stepped (phones, 27 Dec)

A ray's clip position is linear along it, so the raster sea's screen reflections work it out once and step it, as McGuire
and Mara do ("Efficient GPU Screen-Space Ray Tracing", JCGT 2014), instead of a matrix a sample. A depth's view z takes the
inverse projection's z and w rows only. 24 samples on a Mali-G68: 239 to 229 cycles. Same picture: at most 0.002% of
the pixels differ by more than 3 of 255.

## Settled uniforms (phones, 27 Dec)

**Problem.** The sea's shader has some 140 uniforms and chooses between its features with them at run time. A GPU skips the
branches a scene never takes, but gives every pixel registers for the hungriest one, and spills the rest to memory. A
Galaxy S25 draws the ship demo's sea many times slower than its counted work explains.

**What others do.** Drivers turn uniforms into constants when a shader branches on them (Mesa's
[inlinable uniforms](https://android.googlesource.com/platform/external/mesa3d/+/4f144dc92ce/src/compiler/nir/nir_inline_uniforms.c),
in radeonsi, Zink and lavapipe). Crawford and O'Boyle measured what a value known ahead saves in shipped shaders
([Specialization Opportunities in Graphical Workloads](https://www.pure.ed.ac.uk/ws/files/140939179/Specialization_Opportunities_CRAWFORD_DOA09072019_AFV.pdf),
PACT 2019). Phones' drivers cannot be relied on for it, so the node does it.

**Method** (`water_settled_shader.h`, setting `physics/physx_3d/water/settled_uniforms`, on for phones).

- The node's numbers and vectors become constants of the source its shader is compiled from. The general source is never
  compiled, unless the scene keeps changing its water: see "From the first frame" below.
- Gusts are ruled out the same way (`weather_possible`: no weather map, no cat's paws): a fifth of the instructions left.
- The shore waves' four lookups for a pixel (the wave, and its tangents 8 cm round it) share one call in a loop. With only
  the phase moved at the three outer points the glints at the foot of a pier went out, so the wave is looked up at each.
- Rain is ruled out by the node (`rain_possible`): a scene with no weather map and no `RainFall3D` compiles without the
  raindrop rings, close to half of the shader's instructions on an Adreno 830 with loops written out (Mesa's ir3).
- Colours stay uniforms (the renderer converts them), and so do textures and arrays.

**From the first frame.** The settled shader used to follow three seconds after the general one. On a Galaxy S25's first
start that came at second 53: the phone's driver built the general sea and its lips six times first, 7 to 13 s each, one
after the other, and the harbour stood still for 20 s. So the general one is left out:

- The surface waits undrawn, as it already did for its features, until a first settled shader is compiled. What the node
  itself sets in its first frames stays a uniform in it (the clock, the wakes' places, the crest's threshold, the sky's
  light, the lamps' count: measured in the ship demo). Three seconds later a last one takes in those that kept still.
- A constant that changes becomes a uniform for good. The shader on screen stays until the one without that constant is
  compiled, so the first change of a setting shows late by one short build and every later one at once. Going back to the
  general shader on the next frame, as before, would now mean waiting for its compile. After eight such changes the general
  one is compiled in the background and stays.
- What a dive sets (`underwater_*`) is never a constant, so it shows in its own frame.
- The lips and the underwater passes are built from the settled source too, and wait for it rather than be built twice.

Other engines avoid the first-use wait by compiling ahead ([Unreal's PSO precaching](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine))
or with ubershaders. Here the ubershader is the long build, so the scene's own short one goes first.

Checked in the cloud with empty caches (ship demo, Mobile): the sea and its lips are built from four sources, all settled;
before, five sources, three of them general. The sea is first drawn on frame 13. The surface's picture is the general
shader's to the rounding; the lips' differs from it by as much as two frames of either do. Not timed on a phone yet.

**The same on every run** (28 Dec). A list of shaders compiled ahead only helps when the next machine asks for the same
sources ([Unreal's bundled PSO caches](https://dev.epicgames.com/documentation/en-us/unreal-engine/manually-creating-bundled-pso-caches-in-unreal-engine)
hold what a recorded run asked for, no more). The sea's source used to depend on the run: two laps of one scene at different
frame rates ended with different ones.

- Measured numbers stay uniforms (the crest's height, the sky's light read back from the GPU, the foam's threshold).
- So does every number of more than four digits: it was computed, and its last digits belong to the maths library.
  Switches, whole numbers and typed values such as 0.65 become constants.
- What a scene can still set is decided by what is in it: a wake's place stays a uniform where a `PhysXWaterWake3D` is
  registered, the lamps' count where there is a lamp, the clip shapes where there is a clipper, the bodies' foam where
  `body_foam` is on. Before, it was whether it had moved within three seconds.
- The values that arrive once (the sun found, the sky baked) no longer count as a change.

Price in the ship demo's sea, all branches counted, Mali-G68: arithmetic 156 to 163 cycles, load and store 280 to 303, spilled
bytes 438 to 418. The load and store count moves by some 15 between equal programs. Not timed on a phone. Test:
`docs/bench/water_surface/settled_same_test.gd` (one scene at three frame rates); the ship demo was compared at a fixed 60
frames a second and in real time.
Over two and a half laps of it no constant changed after the last shader, made 4.4 s in. A loading screen waits for that one
with `is_shader_ready()`.

**Counts.** Ship demo, surf and foam, loops written out, Mali-G68: 640 cycles of arithmetic, 692 of load and store and 275 of
texture as the phone runs it; 295, 296 and 108 with the constants in. Spilled bytes 586 to 418. Not timed on a phone yet.

**Compatibility** can't link this shader: too many textures ([#1184](https://github.com/pcanilho/berlenga/issues/1184)). Any new table
adds to the count, so one that only the Mobile renderer reads must not be declared elsewhere.

## Caustic photons by need (path tracer, 24 Dec)

**Problem.** As soon as any material in a scene could bound a medium, every pixel sent the sun's photons: at 1080p one
into cascade 0 and one from a quarter of the pixels into each outer cascade, 1.5 rays a pixel. Each starts 2 km up and
ends in the full material shader of whatever it meets, unsorted, whether water is within 256 m or not. On the valley's
grassy slope nearly all of them met plants. The rays an image costs were counted there without these. No time on a
graphics card yet: `rendering/pathtracing/caustics` off gives the most this can bring.

**What others do.** Yang and Ouyang (Ray Tracing Gems II, ch. 30, 2021) steer the photons by feedback: textures in
light space hold what the last frame's photons brought, a ray density is made from them, and each texel's is blended
with its neighbours' so that emission spreads to where caustics move next. Gruen's ray-guided water caustics (Ray
Tracing Gems, 2019) and Kougianos and Moustakas's cascaded caustic maps (Computers and Graphics 98, 2021) draw the water
from the sun first and start photons only on it. A search on 24 Dec found nothing newer for real-time water. The lamps'
maps here already did it a lamp at a time: one pixel in sixteen probes while the lamp's photons meet no water.

**Built** (`rendering/pathtracing/caustics_by_need`, on, followed at run time).
- Each cascade's square has 16 x 16 tiles beside its map. A photon entering water marks the tile it was aimed at for 16
  frames; the marks move with the square.
- A photon aimed at a marked tile, at one of the eight round it, or where last frame's square did not reach, goes as
  before. In the rest one 4 x 4 cell's pixel sends it, another pixel each frame. These probes mark water and draw
  nothing, so a dry tile's texels stay empty, and the lookup gives the plain sun there, as the dry photons' ratio of 1 did.
- Each photon has random numbers of its own, so one left out does not change the next.

**Checked** (docs/bench/caustics_by_need, lavapipe, 320 x 180, the same random numbers on and off; photons counted by
`BERLENGA_PT_LEAF_COUNT`, line `RT_SUN_PHOTON_COUNT`):

| view | photons left out | pixels that differ |
| --- | --- | --- |
| no water within 300 m | 93.7% | 0 |
| pool, close | 66% | 0 |
| pool's edge | 66% | 0 |
| pond 90 m away | 53% | 0 |
| walking up to the pool (3 stills) | 86, 80, 62% | 0, 7 (by 1 of 255), 0 |
| a cut to the pool, 2 and 6 frames after | 69, 66% | 208, 1 |
| the sun turned by 40 degrees, 2 and 20 frames after | 66, 68% | 213, 1 |
| water appears in view, 2, 18 and 40 frames after | 74, 70, 69% | 2856, 0, 0 |

**A photon on dry ground asks for a distance only** (24 Dec). A hit used to run its whole material before it reported a
photon, though only a surface that lets light through has more to say than how far away it is. Now a shader that never
writes `TRANSMISSION`, and a `BaseMaterial3D` without refraction or transmission, reports as soon as the triangle is
known. `BERLENGA_PT_LEAF_COUNT` prints how many did (`RT_SUN_PHOTON_HIT_COUNT`): 91% with the bench's pool in view,
where the rest met the water or glass. Pictures equal to the pixel before and after (dry lawn, pool and pool's edge
with `--shaders --by-need=0`, on lavapipe). Not timed on a graphics card.

**Limit.** Water that appears where the ground was dry has no caustics until a probe finds it (under 16 frames).
Water that flows in from beside a wet tile has them at once. A puddle far smaller than a tile (1, 4 and 16 m) may be
missed for a while; its share of the photons was too small to draw a line before.

## Caustics that cost dry ground nothing (path tracer, 28 Dec)

**Problem.** On an RTX 4090 in the path traced valley at 1920x1080 (27 Dec) caustics cost 5.6 ms of 28.5 in a high view and 6.8 of
28.1 on a slope (time of the trace), where hardly any water is in sight. Sending a tenth of the photons (`caustics_by_need`) saved none of
it: 28.1 to 28.4 ms by need, 28.1 to 29.0 with every photon. Two reasons, both read from the code and neither timed alone yet:
- A graphics card runs 32 neighbouring threads as one group, which waits for its last ray. One pixel in 4 x 4 still probed, so
  every group held two rays and none was spared.
- A lookup on dry ground read twelve values of a cascade's map, found nothing and went on to the next cascade: up to 36 reads at
  a lit point, and again before the radiance cache. With every photon sent the first cascade answered. In the bench's dry
  view by need asked 96,457 maps where every photon asked 51,309.

**What others do.** NVIDIA's `vk_gltf_renderer` (`docs/caustics.md`, 2026) traces its photons in a dispatch before the path
tracer, 262,144 of them, and gives 0.3 ms for it. The transparents' light grid here lost most of its cost by leaving the main
trace (docs/ideas/pt-light-grid-pass.md).

**Built.**
- `rendering/pathtracing/caustics_own_pass` (on, restart): two launches before the trace, timed as `PT Caustic Photons`. The first
  has a thread a pixel and sends the wet tiles' photons. The second has a thread a probe (3/32 of the pixels) and nothing
  else. The variant is one raygen beside the trace's own hit shaders: the light grid's sample mode with the depth composite's flag, which
  only a camera segment reads. The trace's raygen loses the photons' code: 16,737 to 13,549 instructions (RADV navi31,
  offline, gas and water in, no Ray Reconstruction guides), registers unchanged.
- `rendering/pathtracing/caustics_lookup_by_tile` (off, followed at run time): 64 x 64 bits a cascade beside its map. A
  straight photon sets the bit of each tile from which a lookup could read it. A lookup reads one word first and stops
  where its bit is not set; it would have found no straight photon there, which is what it answers without them too.

**Measured** (RTX 4090, 28 Dec, the path traced valley at 1920 x 1080, own pass off against on): the whole GPU frame takes 37.3
against 32.6 ms in the high view, 40.7 against 33.8 on the slope and 55.0 against 47.3 on the valley floor. The photons' pass
itself takes 0.3 to 1.2 ms, and leaving caustics out altogether would save another 0.5 to 1.1. Lookups by tile saved 0 to 0.15 ms,
inside the spread, so they went off: the reads were never the cost, the photons' rays at the head of every path were.

**Checked** (docs/bench/caustics_by_need, lavapipe, `--own-pass=0 --by-tile=0` against both on): 0 pixels differ in all 14
stills, and the photons sent, probes and photons into water are equal in number. Lookups that one read answered
(`RT_CAUSTICS_LOOKUP_COUNT`): 100% with no water within 300 m, 24 to 29% with the pool filling the view.

**Tried and dropped.** Probing in blocks of 8 x 8 pixels, so that whole groups send or skip. A block's photons land side by
side, so a small frame looked at a tile once in 16 frames instead of every frame, and water that came into view was lit evenly for
longer: 147 pixels differ six frames after a cut, by up to 19 of 255, against 1 pixel by 1.

**Off.** Nothing runs without water in the scene (the variant is not even built) or with `rendering/pathtracing/caustics` off. The ray-traced GI
tier sends no photons, as before. Raster has caustics of its own.

## The camera's medium, once a frame (path tracer, 28 Dec)

**Problem.** Whether the camera is under water was asked by every pixel: a ray straight up from its point of the near plane, which
runs the water's whole material where it meets it (`rt_camera_medium()`). In the valley's river at 1920x1080 that is 2,073,600 rays a
frame for one answer, in any scene with water, whether the camera is in it or not. They hid in `RT_SUN_PHOTON_HIT_COUNT`: 5.7
million hits ran their material, where the photons and the rays that look for the water's surface make 3.6.

**What others do.** Cycles tests once, before it renders, whether the near plane's bounds touch any volume's (`cam.is_inside_volume`,
`scene/camera.cpp`); only then does each camera path look for the volumes it starts in. Water's bounds tell less, as a river's box holds the
air over it too, so here the test is made with rays.

**Built** (`rendering/pathtracing/camera_medium_once`, on, followed at run time). Nine points of the near plane ask, a thread each, in the
photons' pass before the trace (`rt_camera_medium_sample()`). A point's answer counts only where no surface lies within the plane's
diagonal above or below it, nor on the way to the middle point. The pixels take the answer if all nine agree. Otherwise, as with the
water line across the lens, every pixel asks as before; so do an orthogonal camera's, and all of them without `caustics_own_pass`.

**Checked** (docs/bench/caustics_by_need, lavapipe, on against off): 0 pixels differ in 20 stills: dry, pool, edge, the sun turned, under
water, the line across the lens, just over it, and a dive frame by frame. `RT_CAMERA_MEDIUM_COUNT`: 35 rays against 230,400
(320x180, 4 samples); 230,418 with the line across the lens. Not timed on a graphics card.

## The radiance cache under caustics (path tracer, 28 Dec)

**Problem.** Caustics took 13 to 18 ms of a frame with the camera in the valley's river (RTX 4090, 1920x1080, 28 Dec): 6.6 to 7.9 for
the photons' pass, the rest in the trace. A point that the map covers never read the radiance cache ("Water caustics", step 6), so that
a cell would not average the lines away. Under water that is nearly every point, so each bounce there ran its material, its light
rays and its sky ray.

**What others do.** SHaRC (NVIDIA, `docs/Integration.md`) asks for a segment longer than a voxel, and for a glossy lobe compares the lobe's cone
with the voxel; after a diffuse bounce nothing else is asked. Such a path sees the bed's light spread over an area, which is what
a cell holds. Only a path that still shows the lines needs them sharp.

**Built** (`rendering/pathtracing/radiance_cache_under_caustics`, on, followed at run time). After a diffuse bounce or a scattering event in water a
path may end in the cache where caustics light the surface. After a glossy lobe it may not, as before. Straight and mirrored views
never read the cache.

**Checked** (docs/bench/water_scatter with `--caustics=1`, 192x108, lavapipe, against 8 bounces and 8 water segments without the cache;
the usual 3 and 4 are too dark by themselves, "none" below):

| view | none | cache kept out of caustics | cache under caustics |
| --- | --- | --- | --- |
| under water, brightness (noise) | -4.6% (70.1%) | -7.0% (69.4%) | -4.9% (68.4%) |
| three times as murky | | -8.2% (46.5%) | -6.4% (45.6%) |
| own shader, four times as murky | | -3.7% (63.5%) | -3.1% (61.7%) |
| from the bank | | -1.2% (25.0%) | -0.6% (24.9%) |

Under water the cache answers 53,985 hits a frame instead of 32,011, and the caustics maps are asked 131,123 times instead of 358,131.
In docs/bench/river, camera under water with silt, 480x270: 16,934 hits answered instead of 84 (`RT_RADIANCE_CACHE_COUNT`). Not timed on
a graphics card.

## The foam's pattern read from a table (phones, 27 Dec)

**Problem.** The sea took 39 to 71 ms of a Galaxy S25's frame at half size, over ten times what its calculations
account for. Mesa's compiler for that phone's Adreno 830 counts its pixel shader at 64,000 instructions. Qualcomm's spec
sheet names a possible cost at each multiple of 2,000, one filling of the instruction cache, and its guide calls
fitting it "usually critical". `wf_structure()` was 11,000 of them.

**Method.** The pattern depends on three things: the place, how much foam is left, and the pixel's size. So it is
worked out once, by the same text in a compute shader (`water_foam_table.glsl`): 15.36 cells a side at 1,024 texels, ten
amounts in three RGBA layers (the fourth channel of a layer is again the first of the next, so one read holds both amounts to
blend), and mip levels in place of the pixel's size. Hexagons from random places of the table, mirrored at random, keep it from
repeating (Heitz and Neyret 2018, "High-Performance By-Example Noise using a Histogram-Preserving Blending Operator";
Mikkelsen 2022, "Practical Real-Time Hex-Tiling"). Their seams are narrow: a wide blend averages torn foam into fog.
17 MB of video memory, shared by every water.

**Where.** The Mobile renderer only, seas and rivers. The path tracer, Forward+ and Compatibility work the pattern out as before.

**Against the pattern itself.** Mean cover of 0 to 1 foam at 1.2 cm a pixel: 127.1 against 126.6 of 255; at 3 cm 128 against
122. From 8 cm on the table is brighter (128 against 104, and 85 at 20 cm): its levels keep the mean of the near foam, which
the pattern's own fades lose. Closer than 7 mm a pixel (about 3 m) torn edges are softer.

The sea with the table: 9,200 instructions fewer. The table assumes the default `foam_detail_scale` for the size of the
bubbles against the holes, and `foam_crisp` 1.

**The normal's lookups, also only there.** The ripples' slope took four B-spline reads (sixteen taps) for its differences;
the spline's own derivative takes eight (Sigg and Hadwiger 2005) and is exact. The shore waves' tangents looked the wave up
again at three points 8 cm round the pixel. Moving only the wave's phase there saved a seventh of the program, but the sun's
glints at the foot of a pier went out, so the wave is looked up at all four points, in one loop with one copy of the lookup.

**The shore's grids, smoothed beforehand.** The still-water depth and the shore waves (three textures) are baked a value a
cell and drawn as a smooth cubic B-spline, four taps a read (Sigg and Hadwiger 2005, "Fast Third-Order Texture Filtering"):
48 taps a pixel for the shore waves alone. They change only when the shore is baked again, so on the Mobile renderer the
spline is worked out then, at three times the cells (twice from 257 cells a side, once from 385), and the pixel reads it
with one bilinear tap. Between those texels the surface is straight for a third of a cell. The swash still reads the
values cell by cell, from its own copy.

Counted on one and the same shader of the ship demo's sea, four taps against one, with Mesa's compiler for the Adreno 830:
15,052 to 14,293 instructions, 222 to 189 texture reads, and 48 to 32 registers, so six groups of pixels run at once
instead of four. On a Mali-G68: 163.75 to 151.25 cycles of arithmetic, 41.75 to 35.75 of texture reads; its 312 of load and store,
the bound, do not move. At 160 cells a side: 7 MB more video memory and about 8 ms of one processor core a bake.

**Tried on the Mali-G68 and left out (counted, 27 Dec).** The sea's shader there keeps more values than fit in 64 registers and
spills 416 bytes of them; load and store, 314 cycles, is the bound. No one function causes it: the largest, the seen-through
water, holds 118. All arithmetic of the sea in 16 bits, too coarse for positions and so only a bound on what it could give: 256
cycles, and nothing on the Adreno 830. The shadow steps' points as one line in view space: 302. The surface's own depth from
`gl_FragCoord`: 292, and no fewer instructions on the Adreno. What is left there is fewer pixels or fewer features.

## The sea in the Compatibility renderer (27 Dec)

Compatibility has no compute shaders, so the solver never runs there: no wind waves, ripples, wakes, solver foam, swash,
caustics or live flow. The sea's shader still declared their textures, about fifty with the rest, and OpenGL links no program that
reads more than its limit in one stage: 32 in Mesa, and 16 is all that OpenGL ES 3 promises (`GL_MAX_TEXTURE_IMAGE_UNITS`).
The sea was not drawn at all.

- `WATER_NO_SOLVER`, set there, leaves the solver's textures out, and the wind's maps that only roughen its detail waves.
  What reads them gets the value the empty ones held; the ripples' level is the still water's. Features declare their own
  textures only when compiled in.
- What the CPU makes stays: shore waves, contact foam, the baked current, the fine ground at the shore, the clip capsules, the
  sky and the foam's noise. The still depth and the chop's fade, which came from the solver, are one half-float texture
  made by the node (`_push_still_depth()`); an unbound one read as one metre of water everywhere.
- The contact foam, the re-measured floor and the tide are kept up there too (`_update()` used to end where there is no solver).
- Things float: until the first wave heights were read back, `sample_height()` divided by the size of a tile that did not exist yet and gave
  NaN. Without a solver that never ended, and the ship sank. The height is now the still level, the tide and the shore waves.
- 5 textures with no feature on, 9 with shore waves and contact foam, 12 with everything. Beside them the renderer binds
  the screen, its depth, the sky, the sun's shadow and the rain's map: 17 with every feature on at once, one over the promise,
  so a device that has only 16 needs one feature off.
- `Config::get_material_texture_unit()`: the renderer takes the last 11 units of the 16 and a material counted up from the
  first, so a sixth texture could meet the renderer's own. Such textures now go to the units past the fragment stage's.

Checked: `compatibility_test.gd` (every kind links, with and without its features), and the ship demo's harbour on Mesa: the sea is there,
the ship floats, the foam lies along the quays with contact foam switched on, and
the picture with units laid out as on a device with 16 is the same. `tide_test.gd` passes there. Not run on a phone.

## Cheaper light under water (28 December 2026)

After the limit on scattering events the valley's river still takes 71 ms of trace on the RTX 4090, against 24 without the water.

**Where the sky is looked for.** Each point lit in the water sends a ray up to find the surface and, refracted out of it, one to the
sky. Directions were drawn evenly by cosine, and 44% of them met a level surface past the critical angle, where the light only
turns back. 85% of them now fall in Snell's window (sin below 1 / 1.333), the rest anywhere, for a wave's tilted face; the weight is
the mixture's, so nothing is lost (`rt_water_sky_direct()`). Past the limit, in the similar medium, every second event samples
the sky, at twice the weight. `docs/bench/water_scatter`, 192 samples against the long references:

| Water | Brightness before, now | Noise before, window, window and every second | Rays to the surface |
| --- | --- | --- | --- |
| Milky | 1.00, 1.00 | 0.34, 0.32, 0.33 | -17% |
| Three times as murky | 1.06, 1.06 | 0.24, 0.22, 0.23 | -29% |
| From the bank | 0.99, 0.99 | 0.12, 0.12, 0.12 | -11% |
| Own shader, four times as murky | 1.03, 1.03 | 0.34, 0.31, 0.32 | -32% |

More of the probes now go on to the sky, so the two rays together should be about as many as before in milky water and an eighth
fewer in murky water (worked out from the angles, not counted). The gain in time will be small; what is sure is the lower noise.

**The river's any-hit.** Of 6.6 million light rays under the river, 6.5 million ran its surface's any-hit shader (4090), and each worked
out the lapping waterline and the bank's relief: nine lookups of value noise. In water deeper than those can reach (0.22 m by
default), away from the bank's fade, they can't change the answer, and are now skipped, as PhysXWaterSurface3D's do since its own
early out. `rt_full_anyhit` on the river's material brings the whole test back. Two launches differ as much with the same setting
(55 of 129,600 pixels) as with it on and off (41). On the software renderer the time does not change.

**Left as it is.** The sun's photons take 6.5 to 8.7 ms there. A map gets about eight a texel a frame and keeps nothing from the
frame before, so fewer would show as grain in the lines.
