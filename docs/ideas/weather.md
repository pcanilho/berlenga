# Weather: clouds, sky, wind, wetness, snow, fog, lightning

Research note, 7 Nov 2026. Which published methods fit an open world on this
fork. Some talks could only be read as abstracts; those are marked
(abstract).

## Published methods

### Volumetric clouds: Guerrilla's Nubis

Horizon Zero Dawn, SIGGRAPH Advances 2015.

- **Shapes** come from noise, not hand placement: a 128^3 Perlin-Worley base,
  a 32^3 Worley detail texture and a curl-noise texture.
- **Weather map**: one texture drives everything. Red is coverage, green is
  precipitation, blue is cloud type. Cloud type blends three height profiles.
- **Raymarch**: 64 steps, up to 128 toward the horizon. Steps stay cheap until
  they reach cloud, then full detail. Six cone samples toward the sun.
- **Lighting**: Beer's law, Henyey-Greenstein phase, and a "powder" term for
  dark edges.
- **Cost**: about 20 ms naive. Rendering at quarter resolution and updating 1
  pixel in 16 per frame, with reprojection, brought it to about 2 ms on PS4.

Nubis Evolved, Horizon Forbidden West, SIGGRAPH 2022 (abstract): clouds you
can fly through, superstorms, and lightning flashes inside clouds at "near
zero cost".

### Sky and atmosphere: Hillaire, EGSR 2020

Used in Unreal. Read from memory; the paper did not load. Small lookup tables
are rebuilt each frame:
- transmittance
- multiple scattering
- sky view
- an aerial perspective froxel volume

This gives a physically based sky at any time of day and altitude, plus
distance haze over terrain, at low cost.

### Wind, clouds and haze: Ghost of Tsushima, Advances 2021 (abstract)

- One wind system drives grass, trees, particles, clouds and haze.
- Sky irradiance probes come from sky visibility.
- Multiple scattering for haze, clouds and particles.

### Wetness and snow: The Last of Us Part II, Advances 2020 (abstract)

- Surface wetness as a material feature.
- Deformable snow, where characters leave trails.

Studio Gobo (2015): snow sparkle on a jittered 3D grid, anti-aliased so it
does not shimmer.

## Where we are

The current game already has these pieces, in game code:
- one storm rain source with rain rate R (Marshall-Palmer)
- one wind field (Kaimal spectrum, Shinozuka synthesis, gusts) driving rain,
  tape, cloth and iWave
- wet surfaces and puddles from iWave and street water
- lightning in the office scene
- traced haze through Godot's froxel fog, which the path tracer applies to
  camera rays

All of these are fixed per scene. An open world needs them to change across
space and time.

## What to take

| Item | Take | Game |
|---|---|---|
| Weather state | One weather map in the style of Nubis (coverage, precipitation, type), moving with the wind. It drives clouds, rain rate R, wetness, snow and wind strength in one place. The current storm node becomes a reader of it. | Open world |
| Clouds | Start from an existing Godot addon if the open-world project already uses one (SunshineClouds 2, a Godot 4 volumetric cloud compositor effect, is a candidate) rather than writing our own; otherwise Nubis-style raymarched clouds with temporal reprojection. Under path tracing, camera and bounce rays that reach the sky read the cloud layer. A cloud shadow map darkens the ground and sets sun visibility for next event estimation. | Open world |
| Sky | Hillaire's LUT sky and aerial perspective. Under path tracing, use the sky view table as the environment, importance sampled (the "sky sampling" item already on the Valence list). | Open world; distance haze helps both |
| Wind | Grow `wind.gd` into a world wind texture around the camera, read by foliage, particles, cloth (PhysX), clouds and water. | Both |
| Wetness | A wetness value per surface type that rises with R and dries over time, by porosity: darker albedo, lower roughness, puddles in low spots. It replaces per-scene flags. | Both |
| Snow | Accumulation from a top-down occlusion map (no snow under roofs or trees). Deformation from a render target of character and vehicle trails, as in The Last of Us Part II. Snow sparkle as in Studio Gobo. | Open world |
| Lightning | A short-lived emissive light in the path tracer (a bright directional or area light inside the cloud). Nubis-style internal cloud flashes. The office's raster flash keeps working. | Both |
| Fog | Froxel fog already traced. Add Hillaire aerial perspective for kilometre-scale distance, and height fog from the weather map. | Open world |

## Suggested order (open-world game, after the current engine list)

1. Weather map and world wind texture: the shared driver everything reads.
2. Hillaire sky and aerial perspective, sky importance sampling in the path
   tracer.
3. Clouds with a cloud shadow map.
4. Wetness model that replaces per-scene flags.
5. Snow accumulation and trails.
6. Lightning in clouds under path tracing.

## Step 1: the weather map and world wind (10 Nov 2026)

Research for this step, on top of the notes above.

- **Far Cry 6** (Ubisoft article and GDC 2022 abstract, Weick and Zhou): a
  weather manager reads hourly presets per region from a forecast, with
  per-region min/max curves. Static wetness is masked by a top-down "wetness
  shadow map"; dynamic objects ray cast for rain exposure. Puddles are terrain
  decals that grow from their centre. Indirect light fades with cloud cover.
  No numbers for transitions or drying.
- **Assassin's Creed 4** (Wronski, GDC 2014): rain occlusion from a 128x128
  top-down depth map (shared with world AO); wetness darkens albedo and raises
  gloss in the lighting pass; rain ripples in a 256x256 wrapped heightfield
  (about 0.6 ms); up to 320k GPU rain drops pushed by wind. The weather state
  machine itself is not in the slides.
- **Ghost of Tsushima** (Rockenbeck, GDC 2021, via Game Developer): one global
  wind vector plus Perlin noise, plus "vorticles" (small spheres of wind) that
  particles sum by brute force, hundreds at a time; no fluid solve. Grass reads
  a shared 2D noise wind (Wohllaib, GDC 2021).
- **God of War** (Renard, GDC 2019): a full 3D GPU fluid simulation of wind
  with motors (abstract only; the talk is members-only).
- **Godot addons** (code read): TCA_Weather_System keeps 0-1 floats (rain,
  snow, fog, cloud cover, wetness) and one wind vector with sine gusts, pushed
  per material with `set_shader_parameter`; presets snap, nothing is spatial.
  GodotWeatherSystem picks weighted random weather resources; Sky3D has no
  weather or wind. None of them is a map.
- **Wind science.** Mean wind with height: the log law
  u(z) = u10 ln(z/z0) / ln(10/z0), z0 the roughness length (0.0002 m sea,
  0.03 m open land, about 1 m city). Gusts: the Kaimal spectrum of IEC 61400-1,
  f S(f)/sigma^2 = 4 f L/U / (1 + 6 f L/U)^(5/3), with sigma_v = 0.8 sigma_u,
  sigma_w = 0.5 sigma_u and turbulence intensity I = 1/ln(z/z0); turned into a
  field by Taylor's frozen turbulence (the gust pattern drifts with the mean
  wind), as the game's `wind.gd` does in time only. Storm outflow: the
  Oseguera-Bowles downburst profile (NASA TM-100632, 1988), radial speed
  proportional to (R/r)(1 - exp(-(r/R)^2)).
- **Drying.** Penman's (1948) open-water wind function,
  E = 0.26 (1 + 0.54 u) (e_s - e_a) mm/day with vapour pressures in hPa and
  e_s from the Magnus formula: a 0.5 mm film dries in about 3 to 4 hours at
  15 C, 70% humidity and 3 m/s.
- **Sea growth.** Waves take time to grow to the fetch-limited sea: the Shore
  Protection Manual's duration, g t/U = 68.8 (g F/U^2)^(2/3).

What everyone shares: one place holds the weather, everything reads it. What
nobody here does: let it vary across the world. Nubis's map does, for clouds.

### What we build

`WeatherMap3D` (a new `weather` module, so every platform has it): a square
map, `extent` metres wide at `resolution` cells, that follows the camera (or a
target node) and snaps to its cells, Nubis-style.

- **State per cell**, refreshed on the CPU at `update_rate` Hz: mean wind at
  10 m (x, z), cloud cover, cloud type, rain rate (mm/h), and two quantities
  that integrate over time: the water film (mm) and puddle depth (mm).
  Wetness is the film over the surface's storage (`surface_storage`, mm);
  past it, water collects as puddles, which drain at `puddle_drain_rate` and
  evaporate.
- **Where the state comes from:** the base weather (`wind_speed`,
  `wind_direction`, `cloud_cover`, `cloud_type`, `rain_rate`, `temperature`,
  `humidity`), which the map eases toward over `transition_time`; cloud
  cover broken up by noise drifting with the steering wind; an optional
  painted map (Nubis channels: R cover, G rain, B type) over a world rect; and
  storm cells (`add_storm`) that drift with the steering wind and carry a rain
  core and a downburst outflow.
- **Gusts** are not stored: they are a sum of Kaimal-weighted waves drifting
  with the mean wind, the same few numbers on the CPU and in shaders, so
  every consumer sees the same gust at the same place and time.
- **Time:** `time_scale` makes weather run faster than the clock (a game day
  in an hour); drying, wave growth and storm drift use it.
- **Out to everything:** global shader uniforms (`weather_wind_map`,
  `weather_state_map`, `weather_map_rect`, `weather_gusts`), so any shader,
  raster or path traced, reads the same weather; and `get_wind_at()`,
  `get_rain_at()`, `get_wetness_at()`, `get_puddle_at()`, `get_cloud_cover_at()`
  for scripts and C++.
- **First readers:** PhysXWaterSurface3D (`follow_weather`: wind speed and
  direction at the sea, with duration-limited wave growth), PhysXCloth3D and
  PhysXHair3D (their wind, when a map exists), and a bench material that
  darkens and glosses with wetness (to check raster against path tracing).

Not in this step: clouds and their shadows (step 3), the sky (step 2), rain
occlusion under roofs (the AC4 / Far Cry 6 top-down map, with step 4),
snow, lightning.

### Checks (docs/bench/weather, `--test`)

- Log law, u10 8 m/s over z0 0.03 m: 5.79, 8.00 and 9.91 m/s at 2, 10 and
  40 m (formula 5.78, 8.00, 9.91).
- Gusts at 10 m over 60 s: sigma_u / U 0.138. The IEC value 0.165 is for a
  10 minute record; a minute holds 70% of the Kaimal variance
  ((1 + 6 n)^(-2/3) at n = L / (U 60 s)), which gives 0.138. sigma_v / sigma_u
  0.86 (0.8), sigma_w / sigma_u 0.57 (0.5); peak 10.7 m/s on 8.
- Storm, R 1000 m, outflow 15 m/s: 0, 10.4, 14.9, 15.0, 14.0 and 11.5 m/s at
  0, 500, 1000, 1121, 1500 and 2000 m.
- An hour of 5 mm/h leaves the film full and 2.7 mm of puddle (5 in, 0.5
  held, 2 drained); at 15 C, 70% and 3 m/s the puddles go in 1.3 h and the
  surface is dry after 5.3 h (Penman 0.12 mm/h).
- Sea after the weather jumps from 4 to 15 m/s over 20 km of fetch (SPM 2.7 h
  to full growth): its wind is 8.7, 10.6 and 12.2 m/s after 20, 60 and 120
  minutes.
- One map update, 128 x 128 cells and a storm, rows on the worker threads:
  about 1 ms on the 4 cloud cores (4 updates a second by default).
- The wet street (bench `--view=street`): raster and path traced frames
  match at 100% crop; path tracing adds the reflections in the puddles.

## Step 1b: wind near the ground (10 Nov 2026)

The weather map holds the mean wind in 32 m cells and gusts as long Kaimal
waves. Vegetation needs two more things: wind that drops inside a forest and
behind buildings, and small gusts that sweep across a field.

### Published methods

- **Inside a canopy**, the mean wind falls off exponentially from its top:
  `u(z) = u(hc) exp(a (z / hc - 1))` (Inoue 1963; Cionco 1965). Cionco's
  attenuation coefficient `a` runs from about 1 for open orchards to 2 to 3
  for crops and most forests and about 4 for dense stands (Cionco 1978).
- **Above a canopy** the log law still holds, but from a displaced ground:
  `u(z) = u*/k ln((z - d) / z0)`, with `d` about 0.7 `hc` and `z0` about
  0.1 `hc` (Raupach 1994).
- **Turbulence in canopies** is driven by coherent sweeps from the shear at
  the canopy top, not by the mean wind (Finnigan 2000; the mixing-layer
  analogy of Raupach, Finnigan and Brunet 1996). The sweeps travel at about
  1.8 times the wind at the top, and they are what makes honami, the waves
  that run across a crop (Inoue 1955; Py, de Langre and Moulia 2006). At
  the top of a crop the speed varies by 0.3 to 0.5 of its mean.
- **Behind an obstacle** there is a recirculating cavity about 1.5 to 2.5
  heights long (Hosker 1984). Behind dense windbreaks the wind is 0.6 to 0.8
  of the open wind at 10 heights and nearly all of it by 20 (Heisler and
  DeWalle 1988).
- **Games**:
  - Ghost of Tsushima (Wohllaib and Rockenbeck, GDC 2021) and Horizon Zero
    Dawn (van Muijden, GDC 2017) push grass with wind noise that travels
    across fields, so gusts are visible as patches.
  - Unreal's wind source and Unity's wind zones are uniform with pulsing
    gusts. Neither has shelter unless artists place local wind volumes.

### As built

- **A shelter square**:
  - It is 512 m wide with 2 m cells and follows the camera.
  - Per cell it holds canopy height, Cionco's `a`, the lee factor, and the
    height of the obstacle that sets the lee.
  - It rebakes when canopies or obstacles change, when the camera has moved
    64 m, or when the wind turns by 3 degrees. A bake with one wall takes
    7.6 ms on the cloud CPU.
- **Canopies** come from `add_canopy()` (round stands) or a `canopy_map`
  image over a world rect, for vegetation that places whole forests.
  - Inside a canopy: Cionco's profile.
  - Above it: the displaced log law, which meets the open-ground wind at a
    blending height of 60 m (or 4 `hc`).
- **Obstacles** come from `add_shelter_box()` and from visible nodes in the
  `weather_shelter` group.
  - Each cell marches upwind and keeps the strongest lee: 0.15 of the open
    wind through a 2-height cavity, then recovery over 6 heights.
  - The lee fades out between one and two obstacle heights.
- **Gust patches** are two-octave value noise of `gust_patch_size` (6 m)
  that travels at 1.8 times the 1 m wind.
  - They scale the mean so its spread is `gust_patch_strength` (0.35).
  - They fade out above twice their size, where the Kaimal gusts carry the
    turbulence alone.
  - Under shelter, the gusts scale with the square root of the shelter
    factor, since turbulence drops more slowly than the mean.
- **Shaders get the same wind.** `get_wind_shader_code()` returns
  `weather_wind(world_pos, height)` over the global uniforms. It uses the
  same noise bits (an integer hash with a 1024-cell period) and the same
  formulas as `get_wind_at()`.

### Checks (docs/bench/weather, `--test=shelter`)

- Forest 20 m tall with `a` 2.5, at 8 m/s:
  - At 2 m: 0.36 m/s (open ground: 5.78 m/s).
  - At 20 m: 3.41 m/s (open ground: 8.95 m/s).
  - At 80 m: the same as open ground.
  - Inside, the profile matches `exp(a (z / hc - 1))` to three decimals.
- A 10 m wall, wind at 2 m:
  - 1.00 two heights upwind.
  - 0.15 at 1 height downwind.
  - 0.49 at 5, 0.78 at 10, 0.96 at 20.
- Gust patches at 2 m: the spread is 0.35 of the mean. The correlation is
  0.93 at 1 m, 0.36 at 4 m and 0 by 8 m, so the patches are about 6 m
  across.
- The shader code against `get_wind_at()` at 25 points, with gusts,
  patches and a wall: 0.009 m/s mean difference, 0.014 m/s at worst.

Limits:
- The lee runs straight downwind, with no spreading of the wake and no
  speed-up over roofs or round corners.
- Canopies are uniform per cell, with no gaps from single trees.
- The shelter does not move with moving obstacles until `rebake_shelter()`.

## Step 3: clouds and cloud shadows (10 Nov 2026)

Next steps toward crisp crests and richer cloud light: [clouds.md](clouds.md).

Research for this step. The Frostbite and Nubis 2022/2023 slides were read in
full this time; Unreal and HDRP are from their documentation as remembered.

- **Frostbite** (Hillaire, Physically Based Sky, Atmosphere and Cloud
  Rendering, SIGGRAPH 2016 course). Measured extinction: stratus 0.04 to
  0.06 per metre, cumulus 0.05 to 0.12, albedo near 1. A 2D weather texture
  (R density, G type) and a type texture (x type, y height) give the
  vertical profile. Energy-conserving step:
  (S - S exp(-sigma_t d)) / sigma_t instead of S d. Phase: a mix of two
  Henyey-Greenstein lobes (forward and back). Multiple scattering by
  Wrenninge's octaves: scattering times a^n, extinction times b^n, phase
  eccentricity times c^n, with a <= b. Sun visibility from four samples
  towards the sun at growing distance. Ambient from a top and bottom sky
  colour. Cloud shadows: a 2D transmittance texture seen from the sun,
  projected on the world and used for opaque, transparent, particles and GI.
  0.91 ms at 720p, half resolution, 16 samples, with temporal reprojection.
- **Nubis 2017** (Schneider, Nubis: Authoring Real-Time Volumetric
  Cloudscapes): weather map with coverage, type (0 stratus, 0.5
  stratocumulus, 1 cumulus) and precipitation; a height gradient per type;
  density = a Perlin-Worley base remapped by coverage, then eroded by Worley
  detail at the edges; Beer's law, a silver-lining second lobe, "powder" dark
  edges. 54 to 96 steps with early out, about 2 ms on PS4.
- **Nubis Evolved 2022 / Nubis Cubed 2023**: step length grows with distance
  (3 m near plus 60 m per 16 km); light = direct (transmittance times
  phase) + multiple scattering (a second, wider phase) + ambient
  (pow(1 - profile, 0.5) times exp(-ambient density)). 2023 moves to authored
  voxel clouds with signed distance fields for empty-space skipping (2.2 to
  4 ms); voxels are authored per scene, so we keep the procedural map and use
  its idea in a cheap form: steps stay long until cloud is reached.
- **Unreal 5** (VolumetricCloud component): a layer between two altitudes on
  a round planet, a material for density, and cloud shadows from a "beer
  shadow map" (front depth, mean extinction, maximum optical depth) applied
  to the sun on surfaces and in the atmosphere.
- **Unity HDRP** (Volumetric Clouds): the cloud shadow is rendered into the
  sun's cookie, a texture projected along the sun with a size and offset in
  metres. Any surface lit by the sun gets it for free.
- **Godot addons** (code read): SunshineClouds2 (MIT) is a CompositorEffect
  that raymarches at reduced resolution with a temporal ping-pong, Beer and
  Henyey-Greenstein; no shadows on the scene and nothing the path tracer can
  see, since it draws over the finished frame.
- **Under path tracing.** Our tracer already gets the sky shader for camera
  rays that miss (the screen sky texture) and the radiance map for bounce rays,
  so clouds written in a sky shader appear in both. What it lacks is the
  sun's shadow from the clouds.

### What we build

1. **Directional light projector** (core). `DirectionalLight3D` gains a
   projector, as HDRP's cookie: `light_projector` (already on Light3D, until
   now hidden for directional lights), `projector_size` and
   `projector_offset` in metres in the light's plane. The texture is
   projected along the light; outside it the light is untouched. Raster
   (Forward+ and Mobile) multiplies the sun's colour by it, and the path
   tracer multiplies its sun sample by the same texture, so both match. This is
   a general feature: cloud shadows, canopy dapples, a stained-glass sun.
2. **Cloud layer in WeatherMap3D**: `cloud_base_height`,
   `cloud_thickness` (cumulonimbus tops grow from it), `cloud_density`.
   One density function, Nubis style, used in three places: the CPU
   (`get_cloud_density_at`, `get_sun_visibility_at`), the shadow bake and the
   sky shader. Cover and type come from the same drifting noise and storms
   the map already has, evaluated at any distance (the map only covers a few
   km; clouds reach the horizon). Shape noise is a tiling 3D Perlin-Worley
   (base) and Worley (detail) texture made once on the CPU.
3. **Cloud shadow**: `sun_light` names a DirectionalLight3D. The map marches
   the base shape along the sun ray through the layer for each texel of a
   square around the camera (Frostbite's transmittance texture), on the
   worker threads, about once a second. Between bakes the projector offset
   slides with the cloud drift, so shadows move smoothly. The result goes in
   that light's projector.
4. **`WeatherSkyMaterial`**: Godot's physical sky plus raymarched clouds,
   rendered at half resolution (fewer steps for the radiance map).
   Energy-conserving steps, two-lobe phase, three Wrenninge octaves,
   six-sample sun march, Nubis ambient. The map pushes the cloud state to it
   each frame.

Off by default: a light without a projector and a sky without this
material are upstream Godot.

Two choices made while checking:
- **Cover means share of sky.** The shape noise is equalised (each value
  equally common) and stretched twice vertically, so a column sees about one
  value of it; cover 0.4 then clouds about half the ground at the sun's
  zenith (shadows at their edges included) instead of nearly all of it.
- **Light under and inside clouds** is not exp(-tau): clouds barely absorb,
  so what they scatter mostly goes on. The shadow uses the two-stream
  diffuse transmission 1 / (1 + 3/4 (1 - g) tau), g = 0.85 (Bohren 1987,
  Multiple scattering of light and some of its observable consequences, Am.
  J. Phys. 55), which leaves about an eighth of the sun under a thick
  cumulus, as measured under broken cloud. In the sky the same term lights
  the cloud's shaded side, with the Wrenninge octaves and the sky's ambient.

### Checks (docs/bench/weather)

- Projector (`--view=projector`): an 8 x 8 checker with a red corner on a
  sun at 60 degrees lands on the same ground in raster and path traced
  frames, the same way round.
- Share of the ground below half sun, sun overhead, type 0.6: cover 0.2,
  0.4, 0.6, 0.8 and 1.0 give 16, 31, 50, 71 and 97% (mean sun 0.86, 0.71,
  0.57, 0.40, 0.24).
- Thickest column at cover 0.6: optical depth 65, peak extinction
  0.076 per metre (Frostbite cumulus 0.05 to 0.12).
- Baked shadow against a 10 m march at 200 points: mean difference 0.014.
- One bake, 256 x 256 texels, 12 steps, on the worker threads: 26 ms of
  the 4 cloud cores, in the background once a second.
- After a minute of drift, a point at a shadow's edge followed 861 m
  downwind reads the same sun (0.398 and 0.398).
- `--view=clouds` and `--view=clouds_low`: raster and path traced frames show
  the same clouds (with `pathtracing_sky_shader_enabled`) and the same cloud
  shadows on the fields; path tracing adds the box shadows past the raster
  shadow distance. GPU cost waits for the PC.

## Step 3b: clouds drawn a sixteenth at a time (10 Nov 2026)

**Technique**: temporal reprojection of the cloud pass, as Guerrilla ships it (Schneider, "The
Real-time Volumetric Cloudscapes of Horizon Zero Dawn", Advances 2015; "Nubis: Authoring
Real-Time Volumetric Cloudscapes", Advances 2017). Each frame the clouds are marched for one
pixel of every 4x4 block, in a Bayer order that visits all 16 in 16 frames. A resolve keeps
the other 15 from last frame, found by turning each pixel's view direction into last frame's
camera (the sky is at infinity, so the rotation is enough), and fills what last frame didn't
see from this frame's samples. Before it, every half resolution pixel was marched every frame.

As built:
- A sky shader render mode, `half_res_reprojection` (with `use_half_res_pass`): the half
  resolution pass is drawn at a quarter of each axis with the projection shifted to the frame's
  pixel, and `sky_reproject.glsl` (compute) resolves it into a full resolution image that
  `HALF_RES_COLOR` reads. Multiview (XR) keeps the plain half resolution pass.
- History through a Catmull-Rom filter from 9 bilinear taps (Jimenez, Filmic SMAA, 2016), as
  TAA does, so turning the camera doesn't blur the clouds a little more each frame.
- A drawn pixel is averaged with what it held (half and half). The march's jitter changes every
  frame (a golden-ratio step), so the stipple a fixed jitter left in the half resolution clouds
  settles into a smooth image.
- `WeatherSkyMaterial.cloud_reprojection`, on by default.

Results (lavapipe, `--view=clouds`, 960x540, 100% crops in the PR):
- Quality: full resolution clouds with their edges sharper, and no stipple. Turning the camera at
  20 degrees a second, they stay as sharp as without reprojection.
- Work: the march runs for 1/16 of the screen's pixels a frame instead of 1/4, so the march
  costs 4x less. It is 64 steps, each with 6 light steps and 3D noise reads, against a
  resolve of 9 reads per pixel.
- Lavapipe runs compute shaders on the CPU, where the full resolution resolve costs more than
  the march it saves (153 against 101 ms a frame). That tells us nothing about a GPU, so the
  GPU time is on the PC queue. If it costs more there, the default flips to off.
- Path traced, camera rays that miss show the same clouds as before (mean difference 1.5/255,
  sample noise).

## Step 3c: clouds that do not repeat (10 Nov 2026)

Paulo saw the clouds repeat in a grid. Cause: the shape noise is one tile, 3 km wide (64^3), read
once, so the same clouds came back every 3 km to the horizon (`--view=cloud_map`: an 8 x 8 lattice
over 24 km). The cover noise could not hide it (it only moves the threshold, by 0.35 at most), and
its value-noise lattice sat on the world's axes. The weather map's cells play no part: the sky
reads the cover noise directly, at any distance.

Published fixes compared:
- **A bigger weather map deciding where clouds are** (Nubis: a 2D map over the play area, the 3D
  noise only shapes them). Right for authored weather, but the map is finite and the sky reaches
  40 km; we have that already as cover noise plus storms.
- **Domain warping** (Perlin 1985; Quilez, "Warping") the tile's lookup by a noise that never
  repeats. Tried: the lattice still showed, and enough warp to hide it sheared the clouds.
- **Two reads at an irrational ratio of scales** (the idea behind Quilez's "texture repetition"
  and Wang-tile style aperiodic tiling): the sum of two tiles whose periods are 1 and 1.618 never
  repeats. Chosen. One more 3D texture read a step.

As built (`weather_clouds.cpp`, CPU and sky GLSL in step):
- The shape is read twice: turned 36.87 degrees, and turned 73.74 degrees at 1.618x the size. The
  sum of two even values is triangular, so its CDF (s^2/2 below 1, 1 - (2-s)^2/2 above) makes it
  even again: cover still means share of sky (shadow share at cover 0.2/0.4/0.6/0.8/1.0: 16, 33,
  52, 73, 95%, before 16, 31, 49, 69, 96%).
- Shape noise 128^3 (Nubis's size) instead of 64^3: 23 m texels instead of 47, so near clouds
  lose the blocky facets. 2 MB, made once.
- The cover noise's octaves are turned against each other and the axes (Quilez's fbm rotation).
- Cost: shadow bake 26 to 44 ms in the background once a second (two reads, a bigger texture);
  the sky march reads the shape twice per step. GPU time on the PC queue.

## Step 3d: clouds as slabs (11 Nov 2026)

The landscape bench's wide shot showed the clouds as boxy, flat-faced slabs. Two causes, both
reproduced in `docs/bench/weather --view=clouds_wide` (its clear weather, sun and camera):

- **Columns cut flat.** The shape noise was read at half its horizontal rate in height (`y * 0.5`),
  so a feature was about 1.5 km tall in a layer about 1.1 km deep: each cloud was one column through
  the whole layer, cut flat by the height profile at its base and top, with vertical walls. Read at
  `y * 0.7` now: clouds still tower (Nubis keeps a vertical stretch for cumulus) but end at their own
  heights, with rounded tops. The CPU density reads the same. Shadow share against cover (0.2 to 1.0)
  goes from 16/33/52/73/95% to 27/47/66/82/96% (columns now vary in height).
- **Far noise read too coarse.** The march read the noise at the scale of its step, which at grazing
  angles is hundreds of metres (64 steps over up to 40 km): a mip 4 or 5 levels down, a few texels
  across, whose trilinear blend thresholded is a box. It now reads at the pixel's footprint
  (distance times the pixel's angle, from the derivatives of the view direction), as texture
  filtering does; the jitter and the reprojection average along the ray. No cost.
- Tried and left out: up to 3 times the steps along long horizon paths (Hillaire 2016 scales the
  count with the path length): less grain at the horizon, but about 20% more frame time on lavapipe.
- Not the cause: the reprojection (with it off, the slabs show the same after 200 frames), the 12 h
  of drift, the Sky's process mode, the frame time.

## Step 3e: clouds that grow and dissolve (16 Nov 2026)

Paulo's pick (11 Nov): clouds should change over time, not only slide with the wind, in raster and path
traced frames, with an opt-out. Today the shape noise and the cover noise are fixed in the frame of the drift:
a cloud keeps its outline for as long as one watches, and only the weather's cover changes it.

### How others do it

- **Horizon Zero Dawn** (Schneider, Advances 2015): everything is "animated in a given wind direction"; the
  weather map's channels (coverage, precipitation, type) are changed by a weather simulation during play, and
  that is where clouds form and clear. The talk closes with making clouds evolve as the next step.
- **Nubis Evolved** (Advances 2022, Horizon Forbidden West): the abstract names fast spinning superstorms;
  the slides could not be fetched from the cloud machine, so nothing is taken from them here.
- **Vimont et al., Interactive Meso-scale Simulation of Skyscapes** (Eurographics 2020): a layered Eulerian
  atmosphere (about 200 m cells) carries temperature, humidity, water and wind; water condenses and evaporates
  by relaxing to saturation (Tetens' formula), at 0.1 per second; convection from the moist static energy
  between layers. Clouds form and clear by themselves, at 1.3 to 6.75 s a step on 32 CPU cores: far too slow
  for us, but its rendering idea is ours already (procedural noise for the detail over a coarse field that
  changes), and its lifecycle is a relaxation of a coarse field, which a cheap model can copy.
- **Harris et al., Simulation of Cloud Dynamics on Graphics Hardware** (Graphics Hardware 2003) and
  **Dobashi et al. 2000** (cellular automaton clouds): simulated grids, bounded volumes, not a sky to the horizon.
- **Unreal 5** (VolumetricCloud): animation is left to the user's density material. **HDRP** volumetric clouds
  scroll the shape and the erosion noise with the wind at their own speed multipliers, and an altitude
  distortion leans the clouds downwind with height; nothing forms or clears by itself.
- **Real clouds**: fair-weather cumulus (humilis) mostly dissolve a few minutes after forming; larger cumulus
  last tens of minutes. Turrets rise at about the updraft speed (1 to 5 m/s) and evaporate at the top and edges.
  Turbulent eddies of size l turn over in a time that goes as l^(2/3) (Kolmogorov), so small detail changes
  faster than whole clouds.

### What fits the fork

All of it in the one density function (`weather_clouds.cpp`), so the sky march, the shadow bake and the CPU
readers (`get_cloud_density_at`, `get_sun_visibility_at`) agree, and the path tracer sees the same clouds through
the sky shader. One clock, `cloud_time`, pushed by the map like the drift.

1. **Lifecycle in the cover noise.** Each octave of the cover noise moves through time as a stack of
   independent slices, blended by smoothstep from one to the next over `cloud_lifetime` (default 15 min for the
   largest octave); each finer octave turns over faster by Kolmogorov's 2.03^(-2/3) per step down in size.
   Clouds form, swell and clear where the cover noise rises and falls. A plain blend of two slices is flatter
   halfway (the whole sky would pulse); the blend divides by the length of its weights instead (Heitz and
   Neyret 2018, variance-preserving blending), so the noise keeps its spread and cover still means share of
   sky. Cost: two value noises per octave instead of one, on a 2D field.
2. **Shapes that churn.** The plan was turrets rising: the shape noise read with a vertical offset growing at
   the updraft speed inside the fixed height profile. Measured, the whole sky pulsed with it (share of cloud over
   64 km 32 to 46% over an hour, against 45 to 47% for frozen clouds moved to other places): one height slice
   of a 128^3 tile holds noticeably more or less cloud than the next, and every cloud in the sky reads the same
   slice. Built instead: the second of the two shape reads slides across against the first at `cloud_churn`
   (1.5 m/s), so their sum, the clouds, reshape, while each read still averages over the tile's whole area.
3. **Detail that boils.** The edge erosion noise rises at twice `cloud_churn` (a 32^3 tile far smaller than a
   cloud, so no pulse), so the edges churn faster than
   the shapes (smaller eddies turn over faster), as Nubis and HDRP scroll their erosion noise on its own.

Left out for now: wind shear (tops leaning downwind, HZD and HDRP): it changes the drift, which the shadow bake
slides by, so it needs the bake to know the height of each shadow's cloud.

Off: `cloud_evolution` false keeps today's frozen shapes (the opt-out). The shadow bake already runs once a
second and slides between bakes; a lifecycle of minutes changes little in a second, so it still matches.

### As built (16 Nov)

`WeatherMap3D.cloud_evolution` (off by default until the GPU cost is measured on the PC), `cloud_lifetime` (900 s), `cloud_churn` (1.5 m/s), `set_cloud_time()`;
the map advances the clock with weather time and hands the sky `cloud_evolve` and `cloud_churn`. The CPU density,
the shadow bake and the sky shader share the code, so path traced frames (which read the sky shader) match.

Checks (`docs/bench/weather --test`, cover 0.4, variation 0.35):
- Share of cloud at 1950 m over 64 km through an hour: 42.8 to 47.1% (frozen, the same window at eight other
  places: 45.2 to 46.6%). The rising version gave 32 to 46%.
- Ground whose cloud shadow changed since minute 0: 8% after 1 min, 25% after 5, 36% after 15 (fair-weather
  cumulus mostly last a few minutes).
- Shadow share at cover 0.2 to 1.0, the 10 m march against the bake (0.011) and the off switch (density unchanged
  after an hour) as before.
- `--view=clouds --cloud-time=0/120/300`: holes close and open, clouds reshape; raster and path traced frames at
  300 s show the same clouds and shadows.
- Cost (lavapipe, 960x540, clouds view, reprojection off, so the march runs for every half resolution pixel):
  112 against 102 ms a frame (+10%), the cover noise's second slice per octave. With reprojection on the march
  is a quarter of that in theory, but the default path measured the same share: 238 against 217 ms a frame
  (+10%, reprojection on, 120 frames). So it ships off until the PC's GPU number is in. GPU time on the PC queue. The shadow bake: 48 ms (52 before, noise).
- `--cloud-time=S` and `--frozen` on the weather bench.

## Step 3f: clouds of many sizes (19 Nov 2026)

At low cover the shape noise (one Worley-Perlin field at one scale) cut cumulus of one size at an even spacing,
which read as rows of equal puffs toward the horizon. Real fair-weather cumulus are not like that: their sizes
follow a steep falling distribution, many small clouds and a few large ones (Plank 1969, J. Appl. Meteor. 8,
46-67; later power-law fits by Benner and Curry 1998), and they cluster. Nubis gets the same effect from its
hand-painted weather map; we have no painter, so the shape field does it.

As built: a second read of the same 3D shape texture, 2.6 times larger (1/0.382), on a rotated lattice so its
cells never line up with the first, is blended in by a slow value-noise mask. The blend of two near-uniform
noises uses the trapezoid CDF of their sum, so the mixed field keeps the first's distribution and the cover
threshold keeps meaning the same share of sky. The CPU density (shadow bake, path tracer sky) runs the same code.
`WeatherMap3D.cloud_size_mix` (1, on; 0 gives the old single size).

Checks (`docs/bench/sky --sky --time=13 --pitch=8 --fov=70`, cover 0.15, type 0.3): big and small clouds with
uneven gaps; sky share of cloud 0.256 at mix 0 and 0.241 at mix 1. Cost: one more texture read per march step.

## Season state (11 Nov)

One state of the year for every system that follows it: trees (budburst, colour, leaf fall), ground plants
(browning), snow and water. `WeatherMap3D.get_season()`; trees and plants keep their own per-species thresholds.

- **Date**: the SkyClock's (`sky_clock`), or `season_day`. No second calendar.
- **Climatology, not only running sums.** The game and the benches never run a whole year, so a state made only
  from accumulators would start empty on any date. The sums run day by day over a climatological year: a harmonic
  through the `ClimateRecipe`'s January and July means and lapse rates (as TerrainGenerator3D's water balance),
  shifted by `season_anomaly`, the live air's departure from the climate averaged over about a month of weather
  time. Jumping to a date gives its state at once; a cold spell still delays spring.
- **Keys**: `photoperiod_h` (Forsythe et al. 1995, CBM model); `forcing`, degree days above 5 C since 1 January,
  and `chilling`, days of 0 to 5 C since 1 November (Cannell and Smith 1983); `senescence`, from the first day
  after midsummer under 13.2 h, `sum max(0, 20 - T) (P / 13.2)^2` (Delpierre et al. 2009); `snow_depth`,
  `snow_cover`, `snow_line_m` from a degree-day snowpack (Hock 2003) since 1 August, snow share by a normal spread
  of daily means about the rain/snow threshold (Jennings et al. 2018); `soil_frost`, freezing degree days under
  less than about 20 cm of snow, thawed back by warm days (the frost index of Nelson and Outcalt 1987, simplest
  form); `soil_moisture`, a daily Thornthwaite and Mather (1957) bucket with Thornthwaite (1948) evaporation,
  spun up a year.
- Site values at `ground_height`; `get_season_at_height()` for another height. Ground snow at a place stays
  SnowCover3D's.

## Freezing rain and glaze (22 Nov 2026)

Trees built the provider (f0ae0c62a3: `warm_nose_temperature`, its melt curve after Stewart and King 1987, Jones's
1998 accretion, a 0.3 mm/h per K thaw after Hock 2003, the rain map's alpha, BaseMaterial3D `glaze`). Weather's
review added:

- **One split for every reader.** `liquid_share(T, RH, height above ground, nose, base)` is the phase; the contract's
  `rain_share_at` (it still read the plain Jennings split, so cloth and hair saw snow), the snowpack's cells (through
  the snapshot's `liquid_share_at`; they took snow and the twigs glaze from the same fall), its
  `get_snowfall_rate_at`, SnowFall3D's melted share (the sleet look) and the canopy (less the freezing share) all read
  it now.
- **Ice pellets: Bourgouin's (2000) energy method**, as NCEP runs it (`CALWXT_BOURG`). A layer's area is
  g dz ln(T / 273.15) J/kg. Drops stay liquid where the cold layer's area is under 46 + 0.66 PA, freeze to pellets
  over 66 + 0.66 PA, the expected share between (NCEP draws at random). PA from the nose's peak, linear over a 1 km
  layer; NA from 0 C at `warm_nose_base` (m above the map's ground, default 1000) down to the point's air. Ground at
  or above the base is in the warm air: rain, no glaze. -3 C under a 1 km base glazes; -10 C under 1.5 km pellets.
- The glaze runs in its own pass, so it accretes and thaws with `canopy_water_enabled` off too.
- `ice_storm_glaze` (mm): every cell holds at least that much, for tests and set pieces.
- Checks: links bench `--test`, six `glaze:` checks.
- The GPU's rain share (the raindrop rings: raster `weather_rainfall_at`, the path tracer's ground rings) reads the
  same split: `rain_liquid_share_nose()` in raytracing_rain_inc.glsl, fed by the global `weather_warm_nose` (peak C,
  base m) and under PT by rt_params 85 and 86. Rain bench: `--view=pond --temp=-3 --warm-nose=4` keeps the rings
  that `--temp=-3` alone (snow) stops.
- Follow-ups: the thaw could shed faster in wind (observed shedding is sudden); a ground glaze (black ice) from the
  film freezing.

## Sources

- Schneider, The Real-time Volumetric Cloudscapes of Horizon Zero Dawn,
  SIGGRAPH Advances 2015:
  https://advances.realtimerendering.com/s2015/
- Nubis, Evolved, SIGGRAPH Advances 2022 (abstract):
  https://advances.realtimerendering.com/s2022/
- Hillaire, A Scalable and Production Ready Sky and Atmosphere Rendering
  Technique, EGSR 2020: https://sebh.github.io/publications/egsr2020.pdf
- Patry, Real-Time Samurai Cinema (Ghost of Tsushima), SIGGRAPH Advances 2021:
  https://advances.realtimerendering.com/s2021/
- Naughty Dog, The Technical Art of The Last of Us Part II, SIGGRAPH Advances
  2020: https://advances.realtimerendering.com/s2020/
- Bourgouin, A method to determine precipitation types, Weather and Forecasting 15, 2000; NCEP's
  implementation: https://www.nco.ncep.noaa.gov/pmb/codes/nwprod/sref.v7.1.8/sorc/sref_post.fd/CALWXT_BOURG.f
- Jones, A simple model for freezing rain ice loads, Atmospheric Research 46, 1998; CRREL's summary:
  https://coldregionsresearch.tpub.com/IceStorm98/IceStorm980016.htm
- Studio Gobo, Sparkly but not too Sparkly, SIGGRAPH Advances 2015:
  https://advances.realtimerendering.com/s2015/
- Ubisoft, Simulating Tropical Weather in Far Cry 6 (article), and Weick and
  Zhou, GDC 2022 (abstract):
  https://www.ubisoft.com/en-us/company/how-we-make-games/technology/articles/simulating-tropical-weather-in-far-cry-6
- Wronski, Assassin's Creed 4: Black Flag, Lighting, Weather and Atmospheric
  Effects, GDC 2014.
- Rockenbeck, Blowing from the West: Simulating Wind in Ghost of Tsushima, GDC
  2021: https://www.gamedeveloper.com/design/using-vorticles-to-simulate-wind-in-i-ghost-of-tsushima-i-
- Renard, Wind Simulation in God of War, GDC 2019 (abstract):
  https://gdcvault.com/play/1025972/Wind-Simulation-in-God-of
- IEC 61400-1 (2005), Annex B: Kaimal turbulence model.
- Oseguera and Bowles, A Simple Analytic 3-Dimensional Downburst Model Based on
  Boundary Layer Stagnation Flow, NASA TM-100632 (1988).
- Penman, Natural evaporation from open water, bare soil and grass, Proc. R.
  Soc. A 193 (1948).
- US Army CERC, Shore Protection Manual (1984), wave growth.
- TCA_Weather_System (MIT): https://github.com/kS222138/TCA_Weather_System
- Hillaire, Physically Based Sky, Atmosphere and Cloud Rendering in
  Frostbite, SIGGRAPH 2016 Physically Based Shading course.
- Schneider, Nubis: Authoring Real-Time Volumetric Cloudscapes with the
  Decima Engine, SIGGRAPH Advances 2017.
- Schneider, Nubis Evolved (2022) and Nubis Cubed (2023), SIGGRAPH Advances:
  https://advances.realtimerendering.com/
- Wrenninge, Kulla and Lundqvist, Oz: The Great and Volumetric, SIGGRAPH 2013
  talk (multiple scattering octaves).
- Unity HDRP, Volumetric Clouds (cloud shadows through the sun's cookie).
- SunshineClouds2 (MIT): https://github.com/Bonkahe/SunshineClouds2
- Cionco, A mathematical model for air flow in a vegetative canopy, J. Appl. Meteor. 4 (1965); Cionco, Analysis of canopy index values for various canopy densities, Boundary-Layer Meteorol. 15 (1978).
- Raupach, Simplified expressions for vegetation roughness length and zero-plane displacement, Boundary-Layer Meteorol. 71 (1994).
- Raupach, Finnigan and Brunet, Coherent eddies and turbulence in vegetation canopies: the mixing-layer analogy, Boundary-Layer Meteorol. 78 (1996).
- Finnigan, Turbulence in plant canopies, Annu. Rev. Fluid Mech. 32 (2000).
- Py, de Langre and Moulia, A frequency lock-in mechanism in the interaction between wind and crop canopies, J. Fluid Mech. 568 (2006).
- Hosker, Flow and diffusion near obstacles, in Atmospheric Science and Power Production (1984).
- Heisler and DeWalle, Effects of windbreak structure on wind flow, Agric. Ecosyst. Environ. 22/23 (1988).

## Snow and the water film (10 Nov)

- Falling snow no longer adds to the rain film. Only the rain share of the precipitation fills it. That share is `rain_fraction()`, the complement of the Jennings et al. (2018) snowfall fraction that `SnowCover3D` also uses, at the eased air temperature and humidity.
- Where a snowpack lies, the film is fed by what leaves the pack instead: rain through it plus its melt. `SnowCover3D` passes its runoff grid with `set_surface_water_source()` after each update. The map resamples it onto its own cells on the main thread before the parallel cell pass, so the workers never read the pack.
- The snow thread can read `get_air_temperature()` and `get_air_humidity()`, which give the eased state the cells use.
- It can also read `get_canopy_closure_at()` for interception. This takes the shelter canopy's Cionco coefficient as a leaf area index and passes it through Beer's law, with an extinction of 0.5 (Monsi and Saeki 1953).

## Lightning and thunder (10 Nov)

A storm on the weather map makes lightning at a rate set by how tall its cloud is. Each strike is a
lit channel, so path tracing gets its light from the channel. Its thunder is built from the same
channel and arrives late by its distance.

### Published methods

- **Flash rate.** Price and Rind (1992) fitted flashes per minute to cloud top height H (km). Over
  land the rate is 3.44e-5 H^4.9, and over sea it is 6.57e-6 H^4.9. Global and regional climate
  models still use this fit, for example WRF's lightning option and NOAA's HWRF code
  (`module_ltng_cpmpr92z.F`). A 9 km cumulonimbus gives about 1.6 flashes a minute, and a 12 km one
  about 7.
- **Cloud-to-ground share.** Price and Rind (1993) give the ratio of in-cloud to ground flashes from
  the cold cloud depth d (km, from the freezing level to the top):
  Z = 0.021 d^4 - 0.648 d^3 + 7.493 d^2 - 36.54 d + 63.09. The ground share is 1/(1+Z), which is
  about 15% for a 9 km top on a 15 C day.
- **Channel shape.** Reed and Wyvill (1994) built the channel as a random walk whose segments turn
  from their parent by about 16 degrees, normally distributed, with branches that split off and die
  out. Games still use this method. Kim and Lin (2004) grow the channel with the dielectric breakdown
  model (Niemeyer, Pietronero and Wiesmann 1984), which is more faithful but solves a Laplace field
  on a grid. That is too slow for strikes kilometres long. We take the random walk at two scales: a
  coarse walk steered to the strike point, then midpoint jitter for the fine kinks, the
  multi-scale tortuosity Few describes.
- **Timing.** The stepped leader takes about 20 ms to come down and is faint. Then 3 to 5 return
  strokes, a geometric mean of about 60 ms apart, run up the same channel (Rakov and Uman 2003). Only
  the first stroke lights the branches, because later strokes follow the dart leader down the main
  channel. Light rises in about 15 microseconds (Guo and Krider 1982), far shorter than a frame. So we
  integrate each stroke's light over the frame, the way a camera exposure would, instead of
  sampling it. About a third of flashes carry a continuing current that keeps the channel glowing for
  tens to hundreds of milliseconds.
- **In-cloud flashes** light the cloud from inside. We use the same two-stream diffusion as the
  sunlight in the clouds: flux falls as 1/(1 + 3/4 (1-g) tau) through the cloud, over 4 pi r^2.
- **Thunder.** Few (1969) explained the thunder signature: each straight piece of a tortuous channel
  sends out an N-wave. Its period is set by the relaxation radius R0 = (E/(pi p0))^1/2, where E is
  the energy per metre and p0 the air pressure, and the loudest frequency is about 0.63 c/R0.
  Ribner and Roy (1982), and later Blanco et al. (2009, "Modelling digital thunder"), add up those
  N-waves along a generated channel, each delayed by its distance at the speed of sound. A piece seen
  broadside gives a short loud clap. A piece seen end-on spreads its sound over its own length,
  which gives the rumble. Air absorbs the high frequencies (ISO 9613-1), so far thunder is a low
  growl.

### Other engines

- From their documentation and talks, the common game approach (Unreal sky plugins, Unity weather
  assets) is a flashing directional light, a bolt mesh or ribbon, and a recorded thunder sample
  played after a distance delay. We have not read their code. Flight simulators and recent open
  world games also glow the clouds from inside, which is the in-cloud glow above.
- We found none that ties the flash rate to cloud height, builds the thunder from the channel, or
  lights the scene from the channel itself under path tracing. Under path tracing a sky-wide
  directional flash is light with no source, so we do not use one.

### Plan

- **`WeatherLightning3D`**, a node in the weather module. It reads the active WeatherMap3D's
  storms. For each storm it takes H as the cloud base plus the cumulonimbus top that the cloud model
  already draws, and draws Poisson strikes at the Price and Rind rate times the storm's growth
  envelope and `rate_scale`. The rate is per real second, so `advance()` does not spray strikes.
  The freezing level comes from the map's air temperature at 6.5 K/km, which sets the ground share.
- **A ground strike** lands near the storm core, and a physics ray finds what it hits, so tall things
  are hit. The channel is built as tubes with an opaque emissive StandardMaterial3D, which the fork's
  path tracer samples as a light (emissive next event estimation). The main channel and the branches
  get separate materials, so later strokes light only the main channel. The tube width holds at least
  about one and a half pixels.
- **Raster lighting.** The raster has no emissive lights, so a light stands in for the channel. It
  gives the channel's irradiance at the camera: the sum over the channel's pieces of radiance times
  projected area over r^2, in the direction of that sum. Ground flashes more than 400 m away use a
  directional light from that direction. Like the sun, a source that far is close to parallel across
  the scene, and its cascaded shadow maps stay sharp, where an omni light's cube map spread over
  kilometres kept no shadow detail (10 Nov fix). Nearer flashes use an omni light. Either is off
  under path tracing, where the channel itself lights the scene, so the light is never counted
  twice.
- **Cloud glow.** WeatherSkyMaterial gets up to four flash points, drawn in the full resolution pass
  so cloud reprojection does not smear them. They are kept out of the radiance map, so they do not
  light the scene twice.
- **Thunder** is synthesized on a worker thread from the channel the player saw. The samples are
  Ribner and Roy N-waves with Few's period, delayed at c = 331.3 + 0.606 T m/s for the map's air
  temperature, and grouped in distance bands with a low-pass filter for air absorption. It plays
  through an AudioStreamPlayer3D at the nearest channel point, starting when the first sound
  arrives. No recorded audio is bundled.
- **Script API.** `strike(position, cloud_to_ground)` for scripted strikes, and a `struck` signal
  for gameplay and the showcase scene.

### Costs

- **CPU.** A strike is a few thousand points and a mesh of about 20k triangles, made once. Thunder
  for a strike 5 km away is about 15 s of 22 kHz mono, synthesized on a worker thread in a few ms.
- **GPU.** The raster pays for one omni light while a flash lasts. Path tracing pays for one more
  emissive mesh in the light list, and a new bottom-level structure per strike. The PC queue should
  time both.

## Precipitation haze (10 Nov)

The snowstorm needs falling and blowing snow to thin the air. Rain can do the same later. This
section adds a hook, not a fog system: precipitation nodes push an extinction, and the map passes it
to the fog both renderers already read.

### Published methods

- **Unreal.** Exponential Height Fog takes a density and a height fall-off and lights the distance
  with the sky cubemap. Volumetric Fog uses froxels (Wronski 2014, Hillaire 2015) for the lit,
  shadowed fog near the camera. Weather plugins drive both from their precipitation.
- **Unity HDRP.** Volumetric fog sets an attenuation distance (the visibility) and a base height
  with a fall-off. Local Volumetric Fog boxes add patches.
- **Koschmieder.** Visibility V = 3.912 / sigma, at a 2% contrast threshold. The snow thread gives
  sigma for falling and blowing snow from its own research.

### Design

- **API.** `WeatherMap3D.set_precipitation_extinction(source, sigma, height_scale, albedo, centre,
  radius)` and `clear_precipitation_extinction(source)`. Sources add up, so rain and snow both count.
  `get_precipitation_extinction_at(position)` reads the sum back.
- **The uniform part** (`height_scale <= 0`) goes into the environment's exponential fog, at its
  value at the camera. The fog takes the sky's colour for its share of the extinction (aerial
  perspective): precipitation scatters back the sky's light, with an albedo near 1. The path tracer
  applies this fog on every segment, as the raster does.
- **Each layer** (`height_scale > 0`) becomes a lit FogVolume, with density sigma exp(-(y - ground) / H)
  (FogMaterial's fall-off is exp2, so falloff = 1 / (H ln 2)). The froxel fog lights it with the
  sun, its shadows and the ambient light. The path tracer reads the froxels on camera segments.
- **The environment is put back as it was** when the last source clears. Its own fog density counts
  only if its fog was on. If volumetric fog was off, it is turned on just for the layers, with its own
  density at 0 and its reach raised from 64 to 300 m.
- **Limit.** A layer reaches only as far as the froxel fog: 300 m, or the environment's own reach if
  that is more. Beyond it, only the uniform part hazes the distance. An analytic height-fog integral
  in `fog_inc.glsl` (Unreal's) would carry the layer to any distance. It is the next step if a
  far-off ground blizzard is needed.
- **Local layers follow the terrain (30 Nov).** A local layer (radius > 0) set at one base height stood
  as a bank as deep as the ground's fall downhill of its centre. The map now samples WorldGround's
  height on a 64 x 64 grid over the circle and draws the layer with a fog shader over the ground under
  each point. In a wind it is streaked along the wind (8 m by 2 m noise, lognormal, mean kept) and
  drifts with the 2 m wind: turbulence over a canopy sweeps suspended drops into streaks (Raupach,
  Finnigan and Brunet 1996), as blown sand and snow form streamers (Baas and Sherman 2005).
- **Rain splash spray (30 Nov).** A downpour leaves white spray over the ground and tall grass,
  thicker in a wind. Splashes throw secondary drops from tens of micrometres to millimetres (Stow and
  Stainer 1977; Yarin 2006); the fine ones (about 50 um, settling at 0.3 m/s) stay up. RainFall3D
  pushes them as a layer: sigma = 1.5 eta R / (v_s r) with eta = 5% of the rain's mass (an estimate),
  0.014 per m at 10 mm/h; an assumed doubling by 10 m/s of wind; height 0.3 m plus 0.05 m per m/s
  (eddy diffusivity k u* z over the settling speed). Radiation fog (VegetationMist3D) still mixes out
  above about 4 m/s, as it should.

## Godrays (12 Nov 2026)

Paulo picked all three stages ("All, plus traced PT haze").

Shafts of light (crepuscular rays) are sunlight scattered towards the eye by particles in the air,
seen where shadowed and lit air sit side by side along the view. They need two things: something in the
air (aerosol haze, mist, precipitation), and a shadow that reaches into that air (clouds, ridges, trees).
Clear air alone (Rayleigh only, about 0.012 /km) scatters too little over a scene to show them.

What other engines do:
- **Unreal 5**: Volumetric Fog (froxels, Wronski 2014 / Hillaire 2015) takes the sun's shadow maps, its
  light function and the volumetric clouds' shadow map; the Sky Atmosphere takes the cloud shadow into
  its aerial perspective for shafts at kilometre scale.
- **HDRP**: volumetric fog lit through the sun's cookie, which is where the volumetric clouds put their
  shadow.
- **Frostbite** (Hillaire 2015, "Physically based and unified volumetric rendering"): froxel fog with
  participating media from the weather, lit by shadow maps and light projections.
- Screen-space radial blur (Mitchell, GPU Gems 3 ch. 13) is cheap but is not lighting: rejected.

Stages:
1. **Froxel fog through the cloud shadow, and weather haze.** The fork's cloud shadow is a projector on
   the sun (DirectionalLight3D). The volumetric fog now samples it per froxel (binding 22, the sRGB decal
   atlas), as surfaces do. WeatherMap3D `aerosol_haze` adds background aerosol: extinction from
   Koschmieder (3.912 / visibility), grown with relative humidity as (1 - RH)^-0.35 (Hänel 1976), albedo
   0.9, thinning over `haze_height` (1.2 km), through the existing haze layers (a FogVolume the froxels
   light). Path tracing reads the same froxels on camera segments.
   Found on the way: Godot's froxel fog stores each froxel's density as fixed point at 1/1024 per metre
   and its scattering in 11 bits (1/2047), and skips any volume thinner than 0.001 /m, so haze below
   about 4 km visibility vanished entirely (a 5e-4 /m layer changed no pixel). The density sum is now at
   1/65536 (still 32768 /m of headroom in the int), the skip is gone, and both writes use stochastic
   rounding (a PCG hash per froxel and frame) that the temporal reprojection averages, so the sums are
   unbiased however thin the fog.
2. **Shafts across the sky**: the cloud shadow in the atmosphere's aerial perspective (Hillaire 2020 LUT,
   Unreal's "cloud shadow on atmosphere"), for rays beyond the froxel range.
3. **Traced haze under path tracing**: a real medium with equiangular sampling of the sun's segment
   (Kulla and Fajardo 2012), its shadow rays reading the cloud projector.

Stage 2 built (17 Nov 2026). The sky's march (atmosphere.cpp, `atmo_scatter`) now runs in two stretches:
under the cloud tops, `atmo_cloud_shadow_steps` (24; 12 for the air in front of a cloud, none for the
radiance map) steps, each reading the sun's transmittance through the deck: three steps of the base cloud
shape (`wc_extinction` without the detail erosion, as the shadow bake) along the sun's ray, read at the
step's scale. The beam takes exp(-tau); the multiply scattered light takes the deck's diffuse transmission
1 / (1 + 3/4 (1 - g) tau) (two-stream, as the clouds' own diffuse term), so air under overcast is not lit as
if clear. Past 20 to 60 km the steps are kilometres apart and single shadows would band at the horizon, so
the shadow turns to its mean over the cover there (1 - 0.9 cover for the beam). The ground past the scene
takes the shadow too.
Found on the way: the sky's air had only Hillaire's clear-air Mie (visibility about 200 km) while the froxels
drew the weather's aerosol (`haze_visibility`, 40 km dry, more with humidity) out to 1.5 km, so the haze, and
any shaft in it, stopped where the froxels end. WeatherMap3D now hands the sky its aerosol
(`WeatherSkyMaterial.set_aerosol`: extinction, albedo 0.9, scale height, and the froxels' reach as where it
starts, so the two never overlap): scattering with g 0.6 as the froxels do, the sun's light through it by
the air mass of a thin exponential layer (1 / sqrt(mu^2 + 2H / (pi R))), and the sun's disc and the stars
dimmed by it. It is left out of the transmittance and multiple scattering tables (baked once for all skies).
Bench: `docs/bench/weather --view=shafts` (`--no-sky-shadow` for the air without it); `docs/bench/sky
--aerosol=km --look-sun --params=name:value,...`.
Fix (17 Nov, docs declined the first pair: no shafts visible). The shader read the cloud shape at the
march's step length (a kilometre), where the noise's mips are a uniform grey, so the shadow was a uniform
dimming. Now WeatherMap3D bakes a second cloud shadow for the sky (Unreal's cloud shadow map on the
atmosphere; Hillaire 2016): 40 km square in the sun's plane, 256 texels (160 m), 16 steps through the deck
per texel on the worker threads every two shadow intervals, the beam exp(-tau) in red and the diffuse in
green, sliding with the drift between bakes. One read per step, so 48 steps under the deck (most within
60 km). Without a map (no WeatherMap3D) the shader still marches the clouds itself, coarser.
Where they read (weather bench `--view=shafts --sun-up=D`): looking toward a sun 20 to 35 degrees up behind
broken cumulus (cover about 0.45) with the aerosol haze on; strongest with gaps near the sun. Under 12
degrees the deck is too thick along the sun's path and the air under it is mostly in shadow.
Round 3 (17 Nov, docs: shafts too weak). The froxels lit the haze under a cloud with the projector's value,
which is the cloud's diffuse transmission (1 / (1 + 3/4 (1 - g) tau), about 0.3 under a thick cumulus) as if
it were the sun's beam, with the forward phase peak: the air in the cloud's shadow stayed a third as bright as
the lit air. The cloud map now carries alpha 254 as a mark, and the froxels take the beam exp(-tau) back out
of it for the phase-weighted sun term, the rest scattered evenly (1 / 4 pi). Surfaces are unchanged.
Spec for shots (weather bench `--view=shafts --sun-up=22 --cover=0.35 --haze-km=25 --sun-yaw=-5`): camera
low, looking about 13 degrees up toward a sun 20 to 25 degrees up and within about 5 degrees of the view's
centre, behind the edge of broken cumulus (cover 0.3 to 0.35); `haze_visibility` 25 km. Thicker cover or a
sun under 15 degrees hides the sun behind the deck; thinner haze (40 km) keeps the shafts faint.


Stage 3 built (17 Nov 2026): traced haze under path tracing. Under PT the camera rays only read the froxels,
whose cells are tens of metres deep at a kilometre and are smeared over frames, so the shafts came out as a
soft veil, and bounce rays (reflections, the light under trees) saw no haze at all. Now, under PT, WeatherMap3D
hides the aerosol's FogVolume and hands the path tracer the medium instead: extinction at the base, albedo
0.9, scale height and base height (`weather_haze_medium`, rt_params 80 to 84). Other haze layers (rain, blowing
snow) stay in the froxels. This is a real medium, as Unreal's path tracer does with height fog
(`r.PathTracing.HeightFog`) and as PBRT and Mitsuba treat a homogeneous or exponential medium:
- **Distances drawn exactly.** Optical depth along a ray in an exponential atmosphere has a closed form,
  a (1 - exp(-k t)) / k with k = d.y / H, which inverts in closed form, so free flights need no delta or
  ratio tracking (Novák et al. 2018, "Monte Carlo methods for volumetric light transport simulation", for
  the estimators).
- **The sun on every segment.** Each segment, to the surface or out to the froxels' reach for a ray that
  reaches the sky, takes one next-event estimate. It is drawn at a distance in proportion to sigma T over the
  segment and weighted by 1 - T. The sun comes through its traced shadow ray and through the clouds' direct
  beam: exp(-tau) recovered from the cloud map, as the froxels do since round 3. The phase is Henyey-Greenstein
  with g 0.6. The path's own collision is drawn independently and only decides whether it scatters there and
  goes on along the phase function. That carries the sky's, the clouds' and the ground's light on the haze
  (multiple scattering), so the clouds' diffuse is not added again as a term. Lighting only the collisions was
  far noisier for the same mean (thin haze scatters 20% of rays over 1.5 km).
- **Equiangular sampling** (Kulla and Fajardo 2012) is for point lights. The sun is directional, so distance
  sampling in proportion to the transmittance is the right one for it. Lamps are lit through the same
  next-event estimate (one light picked from the grid). Equiangular sampling for lamp beams is left for when a
  night street needs it.
- Checked on the shafts spec (960x540, 128 spp, lavapipe): crepuscular rays fan out from the gap with the
  shadow wedges between them, where the froxel version showed a uniform veil. The 100% crop of the near posts
  keeps every edge (traced, froxel PT and raster side by side). Cost: about 1.7 times the froxel PT frame in
  the cloud (one more shadow ray per segment). GPU cost on the PC list.
- `WeatherMap3D.traced_haze` (on); weather bench `--froxel-haze` for the froxel layer under PT.
## Raster haze against the traced haze (29 Nov)

The snow trench bench showed the raster sky 6% darker than path traced. Not exposure: the plain sky scenes match to a
tenth of a level, and with the traced haze off the PT sky drops to the raster's. Two raster faults in the haze:

- **The froxel haze thinned with distance.** FogMaterial's edge fade is `pow(clamp(-2 SDF / smallest side), fade)`, a
  ramp across the whole half-box. The map-wide layer's box follows the camera, so its air thinned toward the froxels'
  1.5 km reach. A sun-only probe (black sky, linear tonemap) gave raster 25.7, PT 30.1, and the single-scatter integral
  of the contract's medium 29.8 (sRGB). Map-wide boxes now reach four times the froxels' reach with a 1% fade: 28.6 to 29.9.
- **Its ambient light was the zenith alone.** For an isotropic share the in-scatter is the mean radiance over the whole
  sphere (Hillaire 2015, Frostbite; Unreal's sky light feeds volumetric fog its lower hemisphere too). Over snow the
  lower half is sunlit ground, far brighter than the sky. `Environment.volumetric_fog_ground_ambient` averages the
  radiance map's nadir in (the weather sky draws the near ground there with WorldGround's albedo, as the PT sees it).

Result, sky PT/raster 1.068 to 1.005, horizon 1.095 to 1.026. The surfaces' remaining 4 to 10% (shade on the trench
floor) is snow lit by snow: the PT with one bounce matches raster there, and raster has no GI for it.

## Spin-up cost (issue 431, 4 Dec)

The landscape bench's 12 h spin-up is 720 steps of 60 s. Main-thread profile (cloud, gdb samples): sea-spray source
reads 34% (`_spray_sources` asks WorldWater for every cell; each PhysXRiver3D answers through `_locate` and
`Curve3D::get_closest_offset`, 21 rivers), valley fog's basin search and the foehn's upwind march about a third,
waiting on the parallel cell rows the rest.

Exact fixes (same arithmetic, so the same state):
- Foehn: the march to the crest reads only the terrain and the wind's direction; its crest, distance and foot per cell
  are kept while `cell_height`, the direction, the step count and the cell size are unchanged, and found in parallel
  rows when they change.
- Valley fog: when no floor is saturated the basin search is skipped (every target 0); otherwise it runs in parallel
  rows (each cell reads only the saturated tops).
- `BERLENGA_WEATHER_REFERENCE=1` in the environment runs the old serial, uncached paths, for checking.

Measured (cloud, valley layout, `--weather=clear --snow=none`, same binary): WeatherMap3D spin-up 20.3 s with the
reference paths, 14.1 s with the fixes (-31%). The bench's "weather spin-up state hash" (10890 values round the camera)
is identical in both runs.

Next:
1. Spray: the river reads cannot be skipped without changing the result (river cells are water, not land, for the
   transport). Ask the water owner for a cheaper exact `_locate` (a plan bound only holds if a point far along the
   tangent is rejected, which changes results in degenerate cases), or a water generation counter so the scan can
   reuse rows while no provider changed.
2. If still large: cache the spun-up state in the world cache keyed by the map's inputs (needs a full state
   serialisation and a check that a restored state advances exactly as the original).

Spray scan, river answers memoised (6 Dec). A gdb profile of the warm spin-up (cloud, valley, `--weather=clear
--snow=none`) put 61% of the main thread in `_spray_sources`, almost all of it in `PhysXRiver3D::_locate` (the closest
point on each of 21 river curves) for points the scan had asked before: every cell is read again about 45 times in
12 h. `_locate` now keeps its answer per exact query point (memoisation, Michie 1968, "Memo functions and machine
learning", Nature 218), in 16 shards with a mutex each, and drops them when anything the search reads changes: a
rebuild of the sections (before and after), the curve (its change signal, ahead of the rebuild), `bank_margin` or
the global transform. A hit is the stored result of the same arithmetic, so answers are unchanged to the bit; in
double builds only points a float holds exactly use it. Measured, same binary otherwise: WeatherMap3D spin-up 13.6 s
to 9.6 s warm (17.0 s to 9.9 s cold), whole spin-up 15.3 s to 11.1 s, state hash unchanged (fab48d91...).

Spray scan, river reads on workers (7 Dec). The memo leaves each first read of a cell, and the rows refreshed
every step, on the main thread. `WorldWater::heights_at` now answers a batch of points: producers that say their
height reads may run on several threads (`contract_water_parallel_height_reads`, so far PhysXRiver3D, which bakes
its curve and settles its transform there first) are read on the WorkerThreadPool while the main thread waits; the
rest (the sea's readback, ground patches' buried-water cache, caves, data maps, live water, falls) stay serial.
`_top_at`'s rule is a minimum (nearest surface above) and a maximum (nearest below), which do not depend on the
order producers are read in, so the heights are height_at's to the bit. Ground heights and the breaking reads stay
on the main thread (GroundSurface3D and the sea keep unguarded caches). Cloud valley bench, 4 cores: WeatherMap3D
spin-up 9.3 s to 6.6 s, state hash unchanged (fab48d91...).

Cloud noise volumes in the world cache (6 Dec). The shape (128^3) and detail (128^3 RGBA) noise of the cloud sky take
no inputs but were made on every launch, most of it the serial rank sort that equalises each channel: 1.0 s and
3.6 s on the cloud's 4 cores. They now go in the world cache as the floats made (stages `cloud_shape_noise`,
`cloud_detail_noise`; the key holds the executable's stamp, so a build that changes the noise makes it again):
18 ms and 76 ms warm, state hash unchanged. Without the terrain module (no world cache) they are made as before.

## Empty maps (24 Dec)

WeatherMap3D, SnowCover3D and GroundSurface3D keep their maps published whatever the weather, and the shared shader
lines (`BaseMaterial3D.get_wetness_shader_code()` and its relatives) only asked whether a map was published. So on a dry
summer day every plant, blade, rock and ground material still fetched wetness, frost (twice), rain, contact wetness and
snow (nine taps), and worked out the snow's subgrid drifts (five 3D noises) for a depth of zero. In a path traced hit of
`PlantGenerator`'s plants that was 57% of the material's code and 14% of the whole hit:

| closest hit, RADV navi31, no water or gas in the scene | instructions | registers | memory reads |
|---|---|---|---|
| plant as it was | 25,149 | 185 | 2,964 |
| without fire, mud, rain, frost, salt and snow | 21,673 | 184 | 2,536 |
| with a plain colour for a material | 19,038 | 181 | 1,612 |

Now each map has a bool global beside it, "something lies on it" (`EmptyEffectMaps`, `scene/resources/empty_effect_maps.h`):
`weather_wet_lies`, `weather_frost_lies`, `weather_rain_lies`, `weather_contact_lies`, `weather_spray_lies`,
`snow_near_lies`, `snow_world_lies` and `plant_mud_lies`. The node that writes the map sets it with the texture, from the
very texels it uploads, and the shader lines return at once what an empty map gives. A branch on a value that is the same
for every pixel costs next to nothing and splits no threads; the code stays in the shader, so this saves time, not size.
Snow asks both its tiers: the near square hides the world tier's snow, so an empty near square alone may not be skipped.
Where snow lies elsewhere on the map, `snow_cover_at()` leaves before its noises when the depth here is zero.

- Same picture: the skipped lines would have returned zero.
- A map with one wet texel is read everywhere, as before.
- A game that publishes maps of its own under these names keeps them read: the globals are true until a node says
  otherwise.
- Setting `rendering/shading/skip_empty_effect_maps` (on). It can change while the game runs.
- Counted by `effect_maps` and `effect_maps_empty` (docs/ideas/perf-feature-audit.md); with `--verbose` a line lists
  the maps each time the answer changes. The landscape bench's valley (`--weather=clear --snow=none`, July, 11:00)
  skips 5 of 5.
- Not timed on a graphics card yet.

NVIDIA's advice for hit shaders is the reason to look here at all: few dependent memory reads and no code for what a hit
does not need ("Best Practices for Using NVIDIA RTX Ray Tracing", developer.nvidia.com). No newer source
found treats weather layers in hit shaders.
