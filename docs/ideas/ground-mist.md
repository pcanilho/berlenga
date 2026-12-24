# Ground mist: banks and wisps drifting over a meadow

Gap (30 Nov, after the height fog, docs/ideas/height-fog.md): at dawn after a clear calm night the weather has two
mists and nothing between them. `VegetationMist3D` is a PhysX Flow fluid in 25 cm cells round the camera (tens of
metres, needs Flow). `valley_fog` fills the map's cold pools as a flat-topped sea, one density through it, and only
where a pool is deep enough. Over an open meadow there is nothing, and inside the valley fog there is no structure:
no banks thicker here and thinner there, no wisps lifting off the top, no drift with the air.

## What it is (observations)

- **Shallow radiation fog** forms first in a layer under about 2 m (the WMO's shallow fog, METAR MIFG; patches are
  BCFG), thickest over grass and in hollows, where the cooled air drains and pools (Whiteman 2000; Clements et al.
  2003). It can stay shallow for hours and then deepen: LANFEX IOP1 at Cardington held a shallow stable fog for 10 h
  with its top near 50 m by the end, 10 m wind under 1.75 m/s all night (Smith, Renfrew, Dorling, Price and Boutle,
  "Numerical modelling of the evolution of the boundary layer during a radiation fog event", QJRMS 2021). More shear
  made it shallower (25 to 30 m) and ended it sooner.
- **It forms only in near still air:** fog formed when the vertical velocity variance at 2 m fell to 0.002 to 0.005
  m2/s2 or less, and a rise above that could clear it (Price, "On the formation and development of radiation fog: an
  observational study", Boundary-Layer Meteorology 172, 2019).
- **It is patchy where the ground and the wind vary:** in LANFEX's hilly Shropshire site the fog was thin and spatially
  varying, then deeper and confined to the valleys; one night's "patchy fog" came with variable and relatively strong
  wind (Smith et al., "Sub-km scale numerical weather prediction model simulations of radiation fog", QJRMS 2021;
  Price et al., "LANFEX", BAMS 2018). Valleys fog earlier and longer than hills.
- **What moves it:** the nocturnal stable layer is full of submeso motions (meanders, wave-like structures, drainage
  pulses) on horizontal scales from about 10 m to kilometres and times of a minute to an hour, their time scale
  growing about linearly with size, often not along the mean wind and moving faster than it (Mahrt, "Characteristics
  of submeso winds in the stable boundary layer", BLM 130, 2009; Mahrt and Mills, "Horizontal diffusion by submeso
  motions in the stable boundary layer", Env. Fluid Mech. 9, 2009; mean nocturnal wind there about 2.5 m/s). This
  is what carries a bank across a field and why the edges are ragged.
- **Extinction:** 144.7 LWC^0.88 per km (Kunkel 1984): mist under 0.004 /m, thin ground fog 0.01 to 0.05, thick
  fog to 0.2 (vegetation.md). Droplets near 10 um, forward scattering (g about 0.8).
- **After sunrise** a shallow fog thins and goes within one to three hours, or lifts into stratus (Smith et al.
  2021; Roach et al. 1976).

## What engines do

- **Froxel fog with noise** (Wronski, "Volumetric Fog", SIGGRAPH 2014 Advances, Assassin's Creed IV): one octave of
  Perlin noise animated by the wind times an exponential fall-off with height; mist painted per level for swamps; a
  frustum grid of 160x90x64 to 128.
- **Density volumes** (Hillaire, "Physically based and unified volumetric rendering in Frostbite", SIGGRAPH 2015):
  participating media volumes with their own noise, voxelised into the same froxels; the analytic fog beyond.
- **Unreal:** Exponential Height Fog for the far part, volumetric fog with Volume-domain materials (3D noise) and
  Local Fog Volumes for the near banks, the height fog's Start Distance where the froxels end.
- **Red Dead Redemption 2** (Bauer, "Creating the atmospheric world of Red Dead Redemption 2", SIGGRAPH 2019
  Advances): a froxel volumetric system with height layers and noise for its famous valley mist (slides not
  readable here; abstract only).
- All of them: a static density shape times noise that scrolls with the wind. None models where mist forms.

## Plan

`WeatherMap3D.ground_mist`, a contract every system can read, drawn in the froxels near the camera and handed to the
height fog past them:

1. **Where and how much (CPU, the map's cells):** a mist depth per cell from the same physics as valley fog (air at
   the dew point near the ground on a clear, calm night: humidity, wind under about 3 m/s at 10 m with
   Price's still-air limit as a smooth gate, little cloud, sun under about 15 degrees; forms over about an hour,
   burns off over one to three after sunrise). Deeper where the ground is lower than its surroundings (the cold-pool
   propensity the map already has), wetter, or grassed (shallow layers 1 to 3 m on the flat, up to the pool depth in
   hollows). `get_ground_mist_at(position)` gives extinction; `get_ground_mist_depth_at()` the top.
2. **Banks (the froxels):** a fog shader round the camera over the map's ground (the haze ground bake), the top of
   the layer per point = cell depth times a lognormal bank field of two octaves at about 60 m and 20 m, its mean 1,
   advected by the ground wind as a frozen pattern plus a slow drift off the wind (Mahrt's submeso meander: a second
   octave moving at its own direction and speed) and slow evolution (time scale linear with scale). Density flat
   inside the bank, a soft top 1 to 2 m thick.
3. **Wisps:** at the top, a third noise stretched along the wind (about 6 m by 1.5 m) and lifted, so the top frays
   into tendrils that rise and fade; more with a light breeze, none in dead calm.
4. **Light:** white, forward scattering, multiple scattering added as the valley fog does.
5. **Far:** the mean density and depth go into the height fog past the froxels (height-fog.md), so a meadow in mist
   stays misty to the horizon.
6. **Checks:** a dawn meadow with a hollow: banks thicker in the hollow, drift over time, wisps at the top; raster
   and path traced at 100% crop (the path tracer reads the froxels on its camera rays).

## As built (30 Nov)

`WeatherMap3D.ground_mist` (on), `ground_mist_density` (0.03 /m), `ground_mist_depth` (2 m), `ground_mist_override`
(-1 follows the weather), `get_ground_mist_amount`, `get_ground_mist_at` and `get_ground_mist_depth_at` (the mean
over the banks), in weather_ground_mist.cpp.
- The amount follows the night: humidity, a calm wind, a clear sky and the sun under 4 to 18 degrees; it forms with a
  1 h time constant and goes with 45 min (sooner in a wind).
- A 128 x 128 grid of the ground round the camera, over the froxels' reach, each texel's hollow measured against the
  ground 30 m round it; rebaked when the camera moves an eighth of the way out.
- The fog shader: banks of two octaves (60 m with the wind, 20 m meandering off it at 0.4 m/s, evolving over 2 min
  and 40 s), lognormal cut at 0.4 of the mean so about a third of the ground lies clear, mean depth kept; a soft top;
  wisps 6 m by 1.5 m along the wind rising off the top in a breeze. Multiple scattering as the valley fog adds it.
- Past the froxels: the mean layer into the height fog over level ground (relief under 4 to 12 times its depth).

## Fixes after the first scouts (1 Dec)

The scene's dawn valley scouts showed soft round blobs that did not follow the ground, a gap along the river, and grey
veils on steep slopes.
- The ground grid was 128 x 128 over the froxels' 3 km, 24 m texels: too coarse for hollows or a 2 m layer on rough
  ground. It is 512 x 512 now (5.9 m), the hollow still against the ground 30 m round.
- The cold air drains off slopes (katabatic flow) and pools on the flat and in hollows (Whiteman 2000), where the air
  is still enough for fog (Price 2019): the layer thins from 6 to 19 degrees (no measured fog-slope limit found).
- Lakes and deep pools carry the mist on their water (lakes found on a 64 x 64 coarse grid, each texel queried only in
  and next to them); rivers need no query, their channels are hollows and the mist stands over their water. Not on
  the sea: its surface does not cool through the night.
- Bank edges: domain warp of 8 m at 15 m and a third octave at 6 m (weights 0.644, 0.322, 0.161 keep the field's
  variance, so the lognormal constants hold; checked in numpy).
- The bake runs about 2 ms a frame into a second grid (the water queries cost about 16 us each); only the first runs
  at once, without the water.
- The froxels themselves blur the banks: Godot's 64 x 64 grid is 7.5 px a froxel at 480 wide, and the wisps (6 m)
  are under a froxel past 200 m. Assassin's Creed IV used 160 x 90 x 64 to 128 (Wronski 2014); at 160 x 128 the banks'
  edges read (bench --fog-froxels=160,128). Raising Ultra's grid is the quality presets' row.
- Height fog past the froxels: only over level ground (relief under 4 to 12 times the depth in the 3 km grid), so not
  in a valley ringed by mountains, nor from a valley out to sea (the seabed counts as ground).

Dome cloud over the same dawn (clouds): the lee-wave lenses read the column's humidity from the air at the ground now,
which at a humid dawn is saturated by the night's cooling; the whole profile read moist and a lens a kilometre deep
stood over the sea. The column and the cumulus base now read the day's air (its mean, and the afternoon peak over
the dew point the vapour keeps; Stull 1988): the residual layer keeps the day's air while a shallow inversion cools.

## Per-pixel mist near the camera (plan, 1 Dec)

Even at 160 x 128 froxels a froxel is 12 px wide at 1920, and the mist's banks (a 2 m layer, edges frayed at 6 m)
still read as soft blobs close to the camera. Paulo chose to draw the near part per pixel.

What others do:
- **Unreal Local Fog Volumes** (UE 5.3+ docs, "Local Fog Volumes"): spheres of height fog plus radial fog integrated
  analytically per pixel, culled in 128 px screen tiles, lit by "fast analytical integrals" with no shadows. With
  volumetric fog on they are voxelised into the froxels instead (r.LocalFogVolume.RenderIntoVolumetricFog). No noise:
  the analytic form is what makes it per pixel, so it cannot carry banks.
- **Per-pixel ray marching of a noise field** is how real-time clouds keep their detail: Schneider, "The real-time
  volumetric cloudscapes of Horizon Zero Dawn" (SIGGRAPH 2015 Advances), and Hillaire, "Physically Based Sky,
  Atmosphere and Cloud Rendering in Frostbite" (SIGGRAPH 2016 PBS course): a jittered march per pixel, the noise
  evaluated at every step, the jitter resolved by temporal accumulation.
- **Froxels** (Wronski 2014; Hillaire 2015) keep the lighting and shadowing of every light at low cost, but blur
  the density to the grid.

What we build: a generic FogVolume option, `pixel_distance`. Inside that distance from the camera the volume's own
fog shader is marched per pixel at full resolution against the depth buffer; past it the froxels carry it, with a
cross-fade over the last 20% so the two sum to one. The density is high frequency and the light is not, so each
march step reads its light from the froxels (every light, shadows, sky, multiple scattering, as the froxel pass
computed it, stored per unit scattering in a light cache) and only the density, albedo and emission come from the
shader per pixel. This split is our choice; no source above describes it, but it keeps the near mist lit exactly as
the far mist. The pass runs after the sky and the specular merge and before the screen copy, so refraction sees the
mist behind it. Under path tracing it runs over the traced image (the froxels the trace reads leave the volume out
within the distance), so the path traced mist keeps the same detail; its light cache is then the traced froxel light.

Limits: overlapping per-pixel volumes are composited in turn, not marched together; transparent surfaces inside the
distance are drawn over the near mist.

As built (1 Dec): `FogVolume.pixel_distance` (RenderingServer.fog_volume_set_pixel_distance), the MODE_PIXEL variant of
the fog volume shader (the material's fog() moved into a function both variants call), the light cache written by the
froxel density pass (every froxel within the distance is lit, as the march needs light where the froxels now hold no
density). Steps are cosine spaced over the clipped segment (dense at the camera and at the surface the ray ends on,
where a ground layer lies), 8 to 48, jittered per pixel and frame by interleaved gradient noise (Jimenez 2014) for TAA.
`WeatherMap3D.ground_mist_pixel_distance` 3000 m (the whole mist: the step count does not grow with the distance, so
the cost is per pixel, not per metre).

The march showed what the froxels hid: the bank field's lognormal tail (8 times its mean at the 99th percentile) drew
the tops as cones up to 16 m. A shallow fog lies under the surface inversion that cooled it (Stull 1988), so the field
now sets where the mist lies and a bank is flat topped: rising over its edge to 0.75 of the depth, to 1.25 where the
field is four times its mean, scaled to keep the mean depth (0.452, numpy over the noise). No measured profile of
bank tops was found.

## Banks brighter than the dawn (2 Dec)

- **Fault** (scene, e680d86a, sun 7 degrees up): the banks were near-white flat patches over near-black ground, far
  brighter than the sky.
- **Cause.** The light scattered many times inside a bank came in as a fixed emission, valley_fog_multiple_scatter x
  (0.2 + 1.5 sun sine): an absolute radiance that ignored the scene's light, its shadows and its exposure. At a low
  sun it was several times the single scattering the froxels lit the bank with (the same term lit the valley fog).
- **Fix.** The higher octaves are carried on the froxel's own light (sun through its shadows, sky, GI) as a gain on
  the albedo: ALBEDO = 1 + ms. Wrenninge et al.'s octaves (2013) scale the scattering by a per octave, a <= b to keep
  energy and 0.5 their example; summed from the second octave on that is a / (1 - a) = 1
  (WeatherMap3D::VALLEY_FOG_MS_OCTAVES). No measured figure for a ground fog bank's multiple-scattering share was
  found; the octave sum is the production approximation. A bank can no longer outshine what lights it.

## The fluid's block budget on slopes (2 Dec)

- **Fault.** The showcase rockfall run: "Main/Mist/Flow: the gas has used all 547 max_blocks and is being cut off",
  63 cells over 48 x 39.7 x 48 m. The pool was sized for flat ground (span squared over a block's footprint, times
  6: two block rows of layer, three times over for the gas drifting past the cells).
- **Cause.** NVIDIA Flow's grid is sparse: 32x16x16-cell blocks are allocated where gas or its air is, from a pool
  fixed when the grid is made (max_blocks; a new size restarts the grid). The mist follows the ground, so on a
  slope it stacks over as many more block rows (4 m tall at 0.25 m cells) as the ground rises under each 8 m block
  footprint: on that 40 m slope about four rows, not two.
- **Fix.** VegetationMist3D sizes the pool from the ground under its cells: per cell the steepest rise to a
  neighbour over a block's length, plus twice mist_depth, in block rows plus one; the flat pool times the mean of
  those over two (at least the old pool; at most 4096). When the patch moves a full range onto ground that needs a
  quarter more it regrows the pool once (never shrinks, since each resize restarts the grid). That slope: about
  1100 blocks.

## No mist, no simulation (23 Dec)
The cells' emitters stayed on at a trace (0.0005) so that old mist cleared, and one emitter keeps a Flow grid
simulating. So the patch ran in every scene, in a July noon too: 7 to 10 ms of GPU time without a name in the valley's
raster profile on the 4090, and 1.7 to 4.7 ms a frame on the main thread. Now the trace runs for 15 s after the last
cell over 0.002 (0.6% of the light across the whole patch), which couples a dense layer down to it at 0.5 a second,
and then the emitters go off: Flow frees the blocks and the grid idles. Check: mist bench `--test`. The GPU time after
the change is not measured yet.

## The pool, measured (24 Dec)

In the valley's 12 views on the 4090 the mist's grid went from 1,168 to 4,096 blocks (0.8 GB more) under a cliff, and
kept them in every view after it: the budget above took the mean number of block rows under a cell times the whole patch,
three times over, and the pool never shrank.

Mist bench, `--pool` (three grounds, the camera jumping between them, the node's own 24 m range, 240 frames, lavapipe),
blocks used at most:

| Ground | Calm | Wind 3 m/s | Old pool | Pool now |
|---|---|---|---|---|
| Flat | 234 | 413 | 547 | 547 |
| 45 degree slope | 284 | 628 | 1,064 | 805 |
| Cliff, 60 m | 490 | | 1,064 | |
| Cliff, 200 m | | 676 | about 2,600, by its formula | 1,560 |

- **Three times is for the flat layer's drift**, and wind needs it. The rows along a face are filled once: the rise adds
  one and a half times its own rows, no multiple of the patch.
- **Strong wind on a slope.** Radiation mist is gone by 4 m/s, but a ridge in the cloud keeps its mist at any wind
  (hill fog). There the wind carries the gas off the falling ground into rows of air, about 58 blocks more for each m/s
  on the 45 degree slope: 809 used at 6 m/s, 1,333 at 15 (measured with room to spare, `--pool --places=slope
  --blocks=2400 --wind=V`). Past 3 m/s a face's share grows with the mean wind where the camera stands (which is faster
  over a slope than the weather's own). Flat ground takes 511 at 10 m/s and keeps its 547. A wind that has risen by 2 m/s
  sizes the pool again where the walker stands; it restarts only for a quarter more.

  | Weather's wind | Slope: used | Slope: pool | 60 m cliff: used | 60 m cliff: pool |
  |---|---|---|---|---|
  | 6 m/s | 809 | 1,032 | 934 | 1,032 |
  | 10 m/s | 1,037 | 1,287 | 1,046 | 1,287 |
  | 15 m/s | 1,333 | 1,605 | 1,185 | 1,605 |

- **Phones** cap the budget (`max_blocks_limit`, 64). A size that leaves the cap as it was no longer restarts the grid.
- **A pool goes back at a jump.** A new size restarts the grid, which would blink the mist a walker stands in, so there it
  still only grows. Where the camera jumps a whole patch, or there was no mist to see, none of the gas in the grid is in
  view: the pool takes the new ground's size, larger or smaller.
- Should the gas need more than this, Flow's cells grow coarser until it fits (`auto_cell_size`); none is cut off.
