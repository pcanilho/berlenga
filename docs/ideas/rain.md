# Rain: falling, ringing, dripping, wetting, running off

Research note, 18 Nov 2026, written before the code. Goal: every piece of rain, driven by one
weather source (`WeatherMap3D`), on by default, in raster and under path tracing, with no loss of
detail under path tracing. Snow is docs/ideas/snow.md; water bodies docs/ideas/water.md; the
ground's wetness docs/ideas/material-wetness.md.

## What was missing (audit, 18 Nov)

- No falling rain: SnowFall3D draws flakes, nothing draws drops or streaks.
- No rings on water: the sea, lakes, pools, rivers and puddles ignored the rain on them.
- Rivers and lakes kept one discharge and one level whatever the weather.
- No drips from leaves or eaves, no splashes on the ground.
- Leaves never got wet (tree leaves had no wetness at all; ground plants dried with the ground).
- No runoff beyond the ground patch and the live-water windows.
- Rain and snow did not split by temperature with height.

## One source

`WeatherMap3D` owns the precipitation. New on it (all world positions, all on by default):

| Getter | Unit | Model |
| --- | --- | --- |
| `get_air_temperature_at`, `get_air_humidity_at` | deg C, 0..1 | the live air less 6.5 K/km (ICAO standard atmosphere) above the map's ground height (world links) |
| `get_rain_share_at` | 0..1 | Jennings et al. 2018 logistic in the air's temperature and humidity at that height (`rain_fraction()`) |
| `get_rainfall_at`, `get_snowfall_at` | mm/h | the cell's rate times the share, times one less the share |
| `get_canopy_water_at`, `get_canopy_wetness_at`, `get_canopy_drip_at` | mm, 0..1, mm/h | Rutter interception (below) |
| `get_ground_water_input_at` | mm/h | throughfall plus drip under canopy, rainfall elsewhere |

Shader globals: `weather_rain_map` (R precipitation mm/h, G canopy wetness, B drip mm/h) on the
map's rect (`weather_rain_rect`), and `weather_precip_phase` (temperature, lapse K/m, humidity,
ground height) so shaders split rain and snow at any height. The path tracer reads the same
through rt_params 75 to 79. `BaseMaterial3D::get_rain_functions_code()` hands any shader the same
functions, from one GLSL file (`raytracing_rain_inc.glsl`) the path tracer includes, so raster and
path tracing run the same lines.

Rain and snow agree: SnowFall3D draws `1 - share` of the precipitation, RainFall3D draws `share`
(sleet is both), drops stop on the snowpack's surface, and no rings form on snow or ice.

## Step 1: rings on water

Published methods:
- Lagarde 2013 ("Water drop 2b", Remember Me): ring layers, a jittered grid where each cell runs one
  ring at a time, period its life, random phase. Cheap, tileless, the standard in shipped games.
- Tatarchuk 2006 (ATI ToyShop): ripple normal maps animated by a simulation; tiles visibly.
- Simulated height fields (FluidNinja, Derelicts): beautiful but limited to a small window.

The physics: Marshall and Palmer (1948) drop sizes, N(D) = 8000 exp(-L D), L = 4.1 R^-0.21;
Atlas, Srivastava and Sekhon (1973) terminal speed v = 9.65 - 10.3 exp(-0.6 D). The flux of drops
per square metre between two sizes is their product's integral, in closed form (about 3,000 per
second above 0.5 mm at 10 mm/h). Each impact sends out a gravity-capillary packet (Le Mehaute 1988)
near water's dispersion minimum (wavelength about 1.7 cm, 0.23 m/s), height falling with the
square root of radius and viscous damping.

Built: Lagarde's layers, one per drop-size class (0.5 to 1, 1 to 2, over 2 mm), with the class's
flux setting how many cells are live. Impacts beyond one ring per cell, and rings finer than the
pixel, add their slope variance to the roughness instead (Bruneton, Neyret and Holzschuch 2010's
split of resolved and unresolved slopes): heavy rain dulls a pond's reflections as it does in life
and no ring aliases. The path tracer draws every ring (footprint 0). On the sea and lakes
(PhysXWaterSurface3D), rivers and live water (PhysXRiver3D, PhysXLiveWater3D) and the ground's
standing water (GroundSurface3D's ruts and puddles).

## Step 2: falling rain (RainFall3D)

Published methods:
- Garg and Nayar 2006 (SIGGRAPH, photorealistic rain streaks): a drop seen through a camera
  exposure is a streak of length v times exposure; its brightness is the refracted environment.
- Tariq 2007 (NVIDIA rain), Wronski 2014 (AC4 rain occlusion), Lagarde 2013: camera-following
  volumes of particles, occluded by a top-down depth map.

Built: a GPU particle box round the camera, sizes drawn from Marshall-Palmer, each drop relaxing
to terminal speed in the weather's wind plus eddies (`weather_wind()`, as SnowFall3D) so rain slants
with the wind; streaks one exposure long, refracting (transmission, IOR 1.33) under path tracing.
A top-down height field (GPUParticlesCollisionHeightField3D) keeps rain out from under roofs and
trees. Splashes where a drop lands: a crown when the Yarin and Weiss (1995) splash parameter
K = We Oh^-0.4 is over 2,100, a Worthington jet on water, otherwise nothing. The rain also thickens
the air: extinction from the same drop sizes (geometric optics, Q = 2), about 1.5 per km at
10 mm/h, set on the weather's haze.

What falls is what costs (24 Dec 2026). The box holds the most drops ever drawn (200,000), and every one used to be
simulated, drawn and, path traced, rebuilt into the ray structures each frame, hidden or not. GPU particle systems
elsewhere run their live count only: Niagara keeps a GPU instance count for its dispatches and draws
([FNiagaraGPUInstanceCountManager](https://dev.epicgames.com/documentation/unreal-engine/API/Plugins/Niagara/FNiagaraGPUInstanceCountManager)),
and NVIDIA's ray tracing advice is to rebuild a particle BLAS each frame with the live count rather than carry dead
particles as degenerate triangles
([best practices](https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/)). Here the
processor already knows the count, from the rain rate, so nothing is read back or sorted: the drops are numbered in
the order they show, and `GPUParticles3D.active_amount` cuts the simulation, the draw and the BLAS to the first ones
(`particle_share.h`, in 64 steps). With no rain that is one drop. It
grows with the rate only in the faintest drizzle, since above about 0.04 mm/h every drop shows and only their size and
speed change; snow's flakes follow its rate throughout (0.3 mm/h draws 9,375 of 120,000). SnowFall3D's flakes and blowing snow do the same; drips sleep when nothing drips. A
drop that wakes starts anew, spread between the ground and the top of the box, so a sudden downpour does not land all
at once. One hidden particle always runs, which keeps the shaders, buffers and hit groups ready for the first drop.

## Step 3: rivers and lakes rise

PhysXRiver3D `rain_response` (on): every 10 s it reads WeatherRunoff3D's discharge at its upstream
end and adds it to its own; when that moves by a tenth it rebuilds, and depth and speed follow by
Manning as they already do. Lakes with `level_from_flows` add the runoff reaching them (less what
their rivers bring) to their inflow, so their level settles higher in a storm and their outlets run
harder. Follow-up: the lake's own storage (level-pool routing, the Puls method) would add the hours
of lag a large lake has; today the lag comes from the catchment's reservoirs only.

## Step 4: drips and splashes

Published methods: Tate's law (a pendant drop leaves at about 4.5 mm from a leaf tip or a gutter's
edge); Rutter et al. 1971 and 1975 canopy interception, the standard in hydrology: storage C fills
with the rain caught (1 - p of it, free throughfall p = 0.25), drains as D = Ds exp(b (C - S)) when
past capacity S (Ds = 0.0014 mm/min, b = 3.7 per mm, S = 1 mm), and evaporates at the wet canopy's
rate (Penman with the aerodynamic term about four times a field's: Stewart 1977, Gash 1979).

Built: the weather map keeps C per cell (`get_canopy_*`). RainFall3D drips from canopy cells at
their drip rate and from eaves it finds by casting down a grid round the camera (roofs with open sky
above and drop below), the eaves draining a roof store over `roof_drain_time`. The drips keep falling
after the rain stops, as under real trees.

## The shelter while nothing falls (24 Dec)

The shelter height field is the scene under it drawn from above. While its camera stands still the renderer keeps what
does not move; a camera that walks sees another field every frame, so every plant under the 32 m of the rain's and the
16 m of the snow's was drawn whole again, twice a frame, in dry weather too. OpenMW's precipitation occlusion map is drawn
only while a weather particle system is active (its merge request 1328), and so is this one now: with nothing in the air
the field stays where it was, hidden from other particles, and moves to the camera and is drawn before the particles of the
first frame that has any. `docs/bench/rain/shelter_test.gd` starts rain and snow after a dry walk to a roof the field never
saw. PERF_FEATURES counts `height_field_draws`, `height_field_ktris` and `shelter_idle`.

## The shelter while it rains (24 Dec)

On the RTX 4090 (raster, valley, on foot, dry, before the section above) this height field took 151 to 405 ms of card time
a frame, 278 on average, of about 320. Two reasons, and both held in rain after that fix:

- Its pass set up no view for the GPU cull, so every copy of every plant tile it touches was drawn whole, at full detail.
- It moved with the camera, and what stands still in it is kept only while it stands still.

What it does now is what engines do for the sun's shadow, the same picture from another direction:

- **Copies culled one by one, detail by the texel**, as a cascade's kept layer. A field of 20 m over 2,000 copies keeps 43.
- **Steps instead of sliding.** The field snaps to 4 m in the world (`ShelterPlace`), larger by a step than what it covers.
  Cascades snap to texels for steadiness, clipmaps (Unreal's virtual shadow maps) to pages to keep them. The first
  update after a step draws straight into the kept layer when the last layer had been of use.
- **What sways where it stands is kept** when it declares how far (`vertex_motion_bound`): grass and trees. Unreal stops such
  materials from invalidating its shadow pages past a distance (`r.Shadow.Virtual.Cache.MaxMaterialPositionInvalidationRange`).
  Drops land on a crown as it stood at the last step. What moves its vertices by an undeclared amount (waves, the
  ground patch with its prints) and what goes places is drawn on every frame, over the layer.
- **New plant tiles wait.** A walk brings and drops about a hundred grass tiles a second. A new one is drawn over the layer, and
  one that has gone stays in it, until the layer is 30 frames old. Anything else that goes or changes has the layer
  drawn again at once.

Counted in the valley, 80 m on foot in rain, 400 frames, on lavapipe with the draws skipped: the whole field was drawn 62 times
(`height_field_whole`), once in 1.3 m of way, where it was drawn in every frame. The render thread's preparation of the field went
from 17 to 29 ms a frame to about 0.5. No plant tiles had arrived in that cloud run, only the grass, so it says nothing about the triangles saved,
and there is no 4090 time yet.

Counted again at 60 fps steps (`--fixed-fps 60`), 4 m/s, 4 to 23 plant tiles there:

| | frames | draws a frame | drawn whole |
|---|---|---|---|
| rain, standing | 300 | 1.0 | 2 |
| rain, walking | 300, 500 | 1.1 | 32, 30 |
| snow after rain, standing (drips and flakes, a field each) | 300 | 2.0 | 4 |
| snow after rain, walking | 300, 500 | 2.1 | 43, 61 |

Most draws are only what moves, about 1.1 million triangles, nearly all of them the ground patch. The 4090 drew the old
field's 780 million in about 180 ms, so by that rate a patch is a quarter of a millisecond (an estimate).

**Plants that arrive.** VegetationField3D keeps the plants of several tiles in one MultiMesh, written when a tile comes or
goes, and what was written counted as moving for 90 frames, as a shadow's casters do: up to 50 of them were drawn on every
frame over a layer that could have held them. A MultiMesh now counts as moving for 8 frames, then waits for the layer's next
drawing like a new one, unless it had been written in the 90 frames before: one written again and again stays among the
moving ones. `docs/bench/rain/arrivals_test.gd`: one written once was drawn 91 times, now 31. The layer is
still drawn again for tiles at most once in 30 frames.

`docs/bench/rain/shelter_test.gd`: rain and snow each draw it 8 times in 30 m, and stop on the same roofs.
`docs/bench/heightfield_cache` compares the field itself, texel for texel: kept against drawn whole (`--cache=0`), and copies
culled against a node each (`--single`).

Left: the ground patch round the player, a million triangles, is still drawn on every frame. A scrolling field (only the new
strip drawn, as clipmaps do) would save more of each step.

## What a splash costs (24 Dec)

At 8 mm/h the box holds its 200,000 drops, 23,000 of them in view at 1080p. A streak is 1.5 pixels wide, and all of them
together shade under a million pixels. The splashes, 3,000 in view, shaded 2.6 million, more than the picture has: a
splash's quad spanned everything its droplets would ever reach (0.4 by 0.08 m), and one pixel in several thousand held
one of its eight droplets (a millimetre across, a sixteenth of a pixel at the median distance).

Particle trimming is the known cure for quads that are mostly empty: Persson's
[particle trimmer](https://www.humus.name/index.php?ID=266) (2009) hugs the sprite's opaque part with a polygon, and Unreal's Niagara
does it from the texture ([sprite cutouts](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/NiagaraSpriteRendererProperties)),
frame by frame of a flipbook. A splash has no texture, but its droplets are ballistic, so the particle step knows where
all eight are: `rain_splash_box()` puts the quad round them, the crown or the jet, half a pixel wider, and hands the
rectangle to the material in the particle's colour. That is 0.3 million pixels, with the same picture: over
ten moments on the software renderer 15 to 33 pixels of two million differ, by 1 or 2 of 255 but for a single dot.

Four faults hid in the old one, and the comparison showed them:

- A splash started under the ground. The engine tells a particle where it touched something at the place it had before this step;
  the step was taken first, so the push out of the ground fell 10 cm short.
- It then climbed. The quad's centre was read back as the impact on the next step, half the splash's height higher each
  time, out of the ground and up to half a metre into the air.
- Its last contact counted for the drop that took its place at the top of the box, which splashed in the sky.
- Its seed was interpolated over the quad, and a rounding of a seed is another seed: every pixel drew another splash, so the
  droplets were noise. It is `flat` now.

`docs/bench/rain/splash_test.gd` paints every splash's rectangle: 28% of an open floor, none over the horizon; before, 88%
and some in the sky. In the raster valley (640x360 at 0.75, rain in 24 of 24 timed frames, 200,000 drops) the transparent
pass went from 224 to 194 ms on the software renderer; in the dry under the same clouds it is 29.

## Step 4b: rain and drips on moving bodies (built 23 Nov; Paulo: PhysX for rain)

Gap: drops land on the shelter heightfield (the topmost surface, rendered once round the camera) and a height map
of snow and water, so rain and eave drips fell through a person or a car under them, and a moving car kept the
dry patch where it stood.
Published methods: GPU particle systems collide drops with analytic shapes (sphere, capsule, box) sent each frame
next to the scene's depth or distance field (Godot's GPUParticlesCollision nodes, Unreal Niagara's analytic and
scene-depth collision); a physics engine's broadphase picks the bodies near the camera. PhysX's own GPU particles
(PxPBDParticleSystem, Macklin et al. 2014) would need CUDA and a read-back for every drop; a drop needs no fluid
forces, so the analytic shapes do the same work on every GPU.
Built (RainFall3D `body_collision`, on): each frame the physics space's broadphase (PhysX's scene query where
PhysX is the physics server) returns the bodies round the camera; the 16 nearest that are not static send their
sphere, capsule, cylinder, box and convex (as its box) shapes to the rain and drip particles, which land on them
with the same splash as on the ground (Yarin and Weiss crown past K = 2100). Test (scratch rainbody): an invisible
60 m roof 2 m up, camera under it: rain gone under it with the bodies on, falling through with them off; a car
and a person in rain.
Left: the drops' run-off along a body (a car roof's streams), drips off moving bodies, the same for snow.

## Step 5: wet plants

Leaves stay wet while the canopy holds water, after the ground has begun to dry, and the water
stands on waxy leaves as beads (contact angles 90 to 150 degrees on most leaves: Wang et al. 2014)
rather than as a film: small bright caps (Lagarde's "Water drop 4a"). Built as `rain_surface_beads()`
(5 mm cells, contact radius 0.6 to 1.3 mm, on upward faces), faded to its mean cover finer than the
pixel in raster and drawn at full detail under path tracing. On ground plants (PlantGenerator),
their impostors, and tree leaves and falling leaves (BaseMaterial3D `wetness_canopy`).

## Step 6: world-scale runoff (WeatherRunoff3D)

Published methods: Priority-Flood depression filling (Barnes, Lehman and Mulla 2014), D8 steepest
descent flow directions (O'Callaghan and Mark 1984), the SCS curve number for the share that runs off
(NRCS NEH 630, chapter 10), TR-55 shallow concentrated flow speed v = 4.918 sqrt(s) ft/s, and
Leopold and Maddock (1953) hydraulic geometry for channel speed, v = 0.63 Q^0.1. Routing as linear
reservoirs, implicit in time so any step is stable.

Built: a 4 km grid (256 cells) round the camera, baked from the terrain's heights; each step takes
`get_ground_water_input_at`, the curve number's runoff, and routes it down the D8 tree. Read by the
rivers and lakes above, and folded into the weather map's wetness so ground with runoff flowing over
it is wet where the rain did not fall (both renderers, no new parameters).

## More systems rain should reach (scan, 18 Nov)

- Rain occlusion for the ground and puddles (Wronski 2014, AC4; Far Cry 6): the shelter height field
  RainFall3D already renders could keep the ground dry under roofs and dense trees. Next.
- Dust: rain suppresses PhysX Flow dust and wets sand (sand stage 4 pore water already follows the
  weather); vehicle dust should stop on wet ground.
- Rain on snow: liquid share on a snowpack should densify and melt it (snow thread).
- Gutters and downpipes: eaves found by RainFall3D could feed pipe outlets and splash pads.
- Rain audio: impact sounds by surface (leaves, water, roofs, ground) from the same impact flux.
- Windscreens and glass: drops and runs on vertical glass (Lagarde's "Water drop 4b", streaks).
- Wet characters and cloth (PhysX wet cloth exists; worn clothing is PhysX's open card).
- Mud: rain fills ruts (mud reads the ground's standing water) and softens the clay.

## Step 7: rain on every surface (plan, 22 Nov)

Split with world-links (approved by Paulo, 22 Nov). World-links owns the inputs: the GLSL include
`weather_surface_rain(world_pos, world_normal)` (x catch mm/h by ISO 15927-3 plus the vertical share, shelter and
canopy drip; y wetted age; zw fall line in world xz; zero with no weather map, outer faces only), wipers and
slipstream uniforms, wall streaks, haze curtains and the puddle level input. This thread owns the shading, raster
and path tracer from one source (raytracing_rain_inc.glsl), in this order:

1. **Rings without a WeatherMap3D.** RainFall3D with only `rainfall_rate_override` draws rain but no rings, since
   every ring reader samples the weather map. When no map is published (`weather_rain_rect.z` 0) the readers fall
   back to the rain RainFall3D publishes (global `weather_rain_fallback`: mm/h liquid), and the path tracer reads
   the same value. One source still: the map wins whenever it exists.
2. **Footstep ripples in puddles.** The ground's standing water answers `WorldWater.disturb`: each step or splash
   becomes one capillary-gravity packet (the ring of `rain_ring_slope()`, Le Mehaute 1988) at its point, amplitude
   from the strength, kept in a short ring buffer (16 latest, about 2 s each) published as a small texture so the
   raster and the path tracer read the same impacts. Water bodies already answer disturb with their ripple solver.
3. **`standing_water` on BaseMaterial3D** (Lagarde 2013, "Water drop 3b", accumulated water): a level in the
   relief (heightmap or albedo luminance) fills from the puddle level input; under it the surface is water's
   (F0 0.02, roughness 0.02, flat normal, darkened albedo by porosity), above it the wet film; `rain_ripples()` on
   the filled part. Off by default per material, on for the materials that should pond (roads, pavers, roofs).
4. **Drops and rivulets on glass** (Transmission and alpha glass): the game's look (scripts/fx/rain_on_glass.gd)
   rebuilt procedurally so it costs no CPU simulation. Static drops: `rain_surface_beads()` on any face, density
   from the catch, contact angle and size from the wetted age (fresh rain small beads, older merge to bigger caps).
   Runners: Kaneda (1993) paths on the fall line, a drop sliding once it passes the critical size (Bond number
   about 0.6 on glass, about 3 mm), in jerks between pinning sites, leaving a bead trail (Rayleigh-Plateau
   pearling at about 4.5 widths) behind it; wind leans them along `zw`. Mist (sub-pixel droplets) is a roughness
   term the runners wipe clear. Raster: the bead slope bends the refracted screen UV. Path tracer: a drop is a thin
   lens, so the ray refracts twice (air to water at the bead normal, n 1.33; water to air at the flat pane
   normal) instead of going straight through the thin Transmission; shadow rays through glass stay transmissive.
5. **Hook up the catch** once world-links pushes the include: every surface above reads `weather_surface_rain()`
   instead of the vertical rain alone; until then they read the vertical rain times the face's upward share.

Each step lands with a raster and path-traced pair from the rain bench (docs/bench/rain) at 100% crop.

Built (22 Nov): 1 (`weather_rain_fallback`, rt_param 87), 2 (GroundWaterImpacts, `water_impacts`, rt_param 88; rain
bench pond, ground bench `--test=puddles`), 3 (`wetness_standing_water`, relief `rain_standing_relief()`: value noise
at 2.6, 0.8 and 0.25 m, since built surfaces pond in broad settlement hollows first; a heightmap's own relief is not
read yet) and 4 (`rain_glass()`; rain bench `--glass`). The glass reads world-links' `weather_surface_rain()` (catch,
film, wind push) and, on moving bodies, `rain_slipstream` and `rain_wipe`. A drop in the path tracer is a water coat
(clearcoat at half strength: water's F0 is half the coat's) whose normal the thin transmission lobe refracts through
twice (`rain_drop_refract()`). Falling drops in the path tracer now use the raster's Garg and Nayar average: an IOR on
the single camera-facing quad left rays inside a water volume past it.
