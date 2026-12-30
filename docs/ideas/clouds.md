# Clouds: crisp crests and richer light (research, 19 Nov 2026)

The goal: cumulus with crisp, sunlit top crests, dark creases between billows, a bright silver lining
toward the sun and a soft glow inside, at the level the best current open-world skies show. Our clouds
already follow Nubis 2015/2017 and Frostbite (see [weather.md](weather.md), steps 3 to 3f). This note
names what the newer published work adds, compares it with our code, and lists build options.

## What is published

### The open-world sky that started the question
- **No technical talk or paper on its clouds exists yet.** What it shows (trailer observations): far
  more micro detail on the billows than the studio's previous game, stronger occlusion between billows,
  towering storm cells with lightning lit from inside, time-of-day lighting with long shadows and shafts.
- **The same studio's previous talk is the best evidence of the pipeline it grew from**: Bauer, "Creating
  the Atmospheric World of Red Dead Redemption 2", Advances SIGGRAPH 2019 (slides read):
  - 32 x 32 km cloud map (512^2, two layers) plus a 1x128 height LUT per cloud type; detail carved from
    the low frequency shape with one 3D Perlin-Worley read, displaced by two 2D noise reads (xy and xz).
  - Shading: single scattering plus two Wrenninge octaves; artist-weighted HG lobes, cloud g = 0.8, and
    a **back-scatter floor**: `phase = max(phase, 1/pi * rescale(min, max, extinction))`, because HG alone
    leaves the side away from the sun dead.
  - Ambient: the clear sky's average from a low resolution paraboloid, visibility reusing the sun ray's
    sample. Cloud shadow map 768^2 ESM with mips. A 2D **cirrus layer at 8 km** with the same shading.
  - Half resolution march, blue-noise start, reconstruction over 4 frames, dithered upscale with TAA.
- Observers of its second trailer describe the step from that pipeline as "more micro-detail, better
  occlusion, more complex patterns"; the studio has confirmed neither the technique nor ray tracing.

### Star Engine (Star Citizen)
- No talk on its planetary clouds is public. Its own monthly report (June 2022) only says the Gen12
  renderer ported "atmospheric and volumetric cloud rendering"; press on the CitizenCon 2953 demo cites
  multiple scattering and RT GI. Gas clouds in space are VDB volumes (CitizenCon 2948). Nothing to copy.

### Nubis Cubed (Schneider, Advances SIGGRAPH 2023; full deck read)
The most detailed public account of crisp, close-up cumulus. Relevant parts:
- **Dimensional profile**: a 0..1 field from the outside to the core of each cloud (an SDF of the
  cloud's envelope). It is eroded by detail noise to make the density, and it drives the lighting.
- **Up-rez detail noise**: one 128^3 RGBA texture: low and high frequency **"Curly-Alligator" wisps**
  (Alligator noise distorted by curl noise) and low and high frequency **billows** (inverted Worley).
  - `wispy = lerp(n.r, n.g, profile)`: high frequency at the thin edges, low frequency inside.
  - `billowy = lerp(n.b * 0.3, n.a * 0.3, pow(profile, 0.25))`: rounded at the edge, finer at the core.
  - `composite = lerp(wispy, billowy, type)`; density = `ValueErosion(profile, composite)`.
  - **Sharpening**: `density = pow(density, lerp(0.3, 0.6, density_scale))`, more in thin areas.
  - **"Twice folded" noise** for the last 150 m: `1 - pow(abs(abs(n.g*2-1)*2-1), 4)` (wisps) and
    `pow(abs(abs(n.a*2-1)*2-1), 2)` (billows): higher frequency without another texture read.
  - Mip by distance: `log2(1 + distance * scale)`, 15% faster with no visible loss. 0.5 m precision from
    an 8 m voxel profile.
- **Lighting = direct + ambient + secondary**:
  - Multiple scattering as a probability field: `ms = profile * exp(-tau_sun * k)`, with `k` relaxed
    from 0.25 to 0.05 toward the sun and deep inside: **dark edges and the inner glow**.
  - Ambient: `pow(1 - profile, 0.5) * exp(-summed_density_up)`: light only enters the outer shell.
  - Light march: the **first two samples** in the view march as before (fine detail at the surface),
    the rest from a 256x256x32 grid of summed density toward the sun, rebuilt over 8 frames (0.1 to
    0.2 ms): 40% faster and long shadows between clouds.
  - Lightning: `pow(1 - d/r, 12) * (1 - saturate(density * 5))`.
- Ray march: sphere tracing on a compressed SDF; 4.2 ms to 1.3 ms. Cost 10 ms at 960x540 on PS5 when
  flying through the voxel clouds (worst case), which is why the voxel volume itself is not for us.

### Phase function: Jendersie and d'Eon, "An Approximate Mie Scattering Function for Fog and Cloud
Rendering" (SIGGRAPH 2023 Talks, NVIDIA)
- `phase = (1 - w_D) HG(g_HG) + w_D Draine(alpha, g_D)`, all four fitted to the droplet diameter d
  (5 to 50 um; cumulus about 10 to 20 um). Matches 95% of Mie's forward energy, so the bright, narrow
  **silver lining** comes from the measured droplet size instead of a hand-set 0.8 lobe. Analytic
  sampling (useful for the path tracer). Does not model the glory or fogbow backscatter.
- Fits (Eq. 4 to 7, checked against the PDF):
  `g_HG = exp(-0.0990567 / (d - 1.67154))`, `g_D = exp(-2.20679 / (d + 3.91029) - 0.428934)`,
  `alpha = exp(3.62489 - 8.29288 / (d + 5.52825))`, `w_D = exp(-0.599085 / (d - 0.641583) - 0.665888)`.
  At d = 15 um: g_HG 0.993, g_D 0.579, alpha 25.1, w_D 0.493: half the light in a lobe under a degree
  wide (the lining right at the sun's edge), the other half in a broad Draine bulk.

### Also checked
- Hillaire, "Physically Based and Scalable Atmospheres in Unreal Engine" / PBS 2020: same octave
  multiple scattering as ours. UE5 VolumetricCloud leaves shape and light to the material.
- Recent papers (path graphs for media, arXiv 2404.11894; neural multiple scattering, arXiv 2401.14051):
  offline or trained per volume; not for a sky shader.

## Our clouds today (weather_clouds.cpp, weather_sky_material.cpp)

| Area | Now | What the crests need | Gap |
|---|---|---|---|
| Detail noise | 32^3, one channel, Worley fbm, tile = shape_scale / 8 (375 m), so about 12 m a texel | 128^3 RGBA wisps + billows, a few metres a texel at 2 to 5 km | **Large**: billows blur into a soft edge |
| Detail blend | wispy below, billowy above, by height; domain warp by itself | wisp/billow frequency by depth into the cloud (profile), plus by type | Medium |
| Sharpening | none | pow sharpening of thin density; folded noise near | Medium |
| Light march | 6 steps from 25 m doubling, shape only (no detail) | first samples a few metres, with detail, so each billow shades its neighbour | **Large**: crests and creases lit the same, so they read flat |
| Multiple scattering | three Wrenninge octaves + uniform two-stream diffuse on tau | add the profile-based field: dark edges, inner glow | **Large** |
| Ambient | sky colour by height in the column | outer shell only (`pow(1 - profile, 0.5)`), dimmed under cloud above | Medium |
| Phase | 0.7 HG(0.8) + 0.3 HG(-0.3) | HG + Draine at a droplet size; back-scatter floor | Medium: silver lining too broad and dim |
| High cloud | none | cirrus / altocumulus layer at 6 to 10 km | Missing (new weather field: contract needed) |
| Resolution | half res, 16-frame reprojection | same or 4-frame; check crest softness at 100% crop | Check |
| Long shadows | light march reaches 1.6 km (6.4 km at low sun) | voxel summed density or the shadow bake | Small (low sun only) |
| Path tracing | camera and bounce rays read the same sky shader | changes stay in the shared GLSL, so parity holds | Check per change |

The dimensional profile is the key missing piece, and we nearly have it: `shape` in `wc_extinction`
(the cover-remapped noise before detail erosion, 0 at the edge, 1 at the core) plays the same role
and costs nothing extra to hand to the lighting.

## Build options

1. **Crisp crests (shape)**: a 128^3 RGBA detail texture made once on the CPU like today's (Curly-
   Alligator wisps, inverted Worley billows, low and high frequency each); Nubis Cubed's composite over
   our `shape` as the profile, sharpening, folded noise near the camera, distance mips. Light march's
   first two samples short (about 4 m and 12 m) and with detail.
2. **Light that models depth (lighting)**: Nubis's multiple-scattering probability field and shell
   ambient from `shape`, HG + Draine phase at `cloud_droplet_size` (default 15 um), RDR2's back-scatter
   floor. Replaces the uniform two-stream diffuse, keeping an overcast deck's brightness.
3. **High cloud layer**: a 2D cirrus / altocumulus layer at 6 to 10 km, shaded by the same model, its
   cover from a new WeatherMap3D field (written contract; water + weather owner informed).

Each change is in the shared GLSL (sky march, radiance pass, path traced misses), on by default, and
checked with `docs/bench/sky` and `docs/bench/weather --view=clouds` as raster and path traced 100%
crops before and after, with the cost per frame.

## Sources
- Bauer, Creating the Atmospheric World of Red Dead Redemption 2: A Complete and Integrated Solution,
  Advances in Real-Time Rendering, SIGGRAPH 2019 (slides_public_release.pptx).
- Schneider, Nubis Cubed: Methods (and Madness) to Model and Render Immersive Real-Time Voxel-Based
  Clouds, Advances in Real-Time Rendering, SIGGRAPH 2023.
- Schneider, Nubis, Evolved, Advances 2022; Schneider 2015 and 2017 (see weather.md).
- Jendersie and d'Eon, An Approximate Mie Scattering Function for Fog and Cloud Rendering, SIGGRAPH 2023
  Talks: https://research.nvidia.com/labs/rtr/approximate-mie
- Wrenninge et al., Oz: The Great and Volumetric, SIGGRAPH 2013 Talks (octave multiple scattering).
- Hillaire, Physically Based Sky, Atmosphere and Cloud Rendering in Frostbite, PBS 2016; Physically Based
  and Scalable Atmospheres in Unreal Engine, EGSR 2020.
- Cloud Imperium, Star Citizen Monthly Report June 2022 (Gen12 cloud rendering port).

## As built (19 Nov 2026; Paulo picked all three)

- **Detail** (`weather_clouds.cpp`): `DETAIL_SIZE` 128, RGBA. r, g: Curly-Alligator wisps (Alligator noise as
  Side Effects' anoise, strongest feature minus the second; domain moved by curl noise, Bridson et al. 2007),
  low and high frequency; b, a: inverted Worley billows, low and high. Each channel equalised. Made once on the
  CPU (about 2 s on 4 cores). In `wc_extinction_p`: wisps blend low to high frequency toward the thin edge,
  billows from rounded at the edge to finer inside, wisps to billows with height and type; erosion times
  `cloud_detail_strength` (1.5); Nubis's sharpening `pow(shape, mix(cloud_edge_sharpness, 1, profile))`
  (0.45). The profile (shape before erosion) goes out to the lighting.
- **Light march** (`weather_sky_material.cpp`): two detailed samples toward the sun (0 to 16 m, 16 to 64 m),
  read at the billows' scale (64 m or four pixels' footprint: finer, the noise shading itself showed as grain
  on far cloud faces), then coarse steps doubling from 64 m. Behind 85% opacity the coarse march's first
  75 m stand in for them.
- **Lighting**: HG + Draine phase at `cloud_droplet_size` (15 um), hoisted out of the march (fixed per ray);
  floor `cloud_back_scatter` (0.5) / 4 pi away from the sun (Bauer 2019). Nubis's multiple scattering field:
  the two-stream diffuse times `mix(0.25, 1, smoothstep(0, 0.6, profile))` (dark edges), times
  `exp(-cloud_surface_occlusion * tau_near)` (0.6; billows shade the scattered light, crests lit, creases dim),
  absorbed more slowly toward the sun deep inside (inner glow). Ambient through the outer shell,
  `mix(0.35, 1, sqrt(1 - profile)) * 1.25`.
- **High layer**: `WeatherMap3D.high_cloud_cover` (0.25 base), `high_cloud_height` (8 km),
  `high_cloud_optical_depth` (1), `get_high_cloud_cover_at`, contract `WorldWeather.high_cloud_cover_at`
  (world-contracts.md, world-links.md). Driver: dry air thins it to 0.3 of the base, rain set on the map
  thickens it and eases four times faster than the rain (the sheet arrives first), each storm spreads an anvil
  shield 2.5 radii downwind along the wind aloft. Drifts with `get_wind_aloft` at its height; drawn as one
  read where the ray crosses the sheet (fibres: the wisp channels stretched 8:1 along the wind), ice phase
  HG g = 0.75 (Baum et al. 2005). Shades the ground only in the cloud shadow bake, by its own optical depth.

Checks (lavapipe, 960x540):
- Crests (`docs/bench/sky --sky --time=16 --pitch=14 --fov=22 --yaw=160 --reproject`, cover 0.35, type 0.75):
  billows now have defined rims and darker creases where before they were one soft tone.
- `docs/bench/weather --view=clouds`: raster and path traced differ by the same amount as before (mean 8/255
  at 24 frames each, before and after): the clouds are in the shared sky shader.
- Cost: frame times with the march on every pixel (sky bench, 12 frames, twice each) 601/567 ms before,
  587/588 after; clear sky 207 and 227. No measurable change on lavapipe; the GPU cost goes on the PC queue.

Open: the march's uniform steps (tens of metres through a cloud) leave the near shading noisy where the
occlusion is strong; Schneider 2015's adaptive refinement (step back and take short steps once inside cloud)
is the next step for crisper edges and would let `cloud_surface_occlusion` go back up to about 1.2, which
looked best in close views. The horizontal banding under the far cloud bases predates this work.

## Round 2 (20 Nov 2026; Paulo picked everything listed)

1. **Adaptive refinement** (Schneider 2015; Hillaire 2016): long steps through clear air; on reaching cloud,
   one step back and steps of `cloud_refine` (0.33) of a long one while inside, long again after four empty
   short steps (iteration cap three times the step count). The grain on far faces went with it, so
   `cloud_surface_occlusion` is back up to 1.0.
2. **Sky light shaded from above**: one coarse read 100 m over the sample, ambient times
   `mix(0.4, 1, exp(-tau_up))` (Nubis Cubed scales ambient by the summed density toward the sky;
   SunshineClouds2 reads the density one step up). Undersides and the lee of towers darken.

SunshineClouds2 (MIT, code read 20 Nov): its punch comes from art terms on top of the same Schneider model:
transmittance raised to a "lighting sharpness" power, HG raised to a power, a powder term `pow(density, k)`,
a density-weighted adaptive step `mix(max, min, pow(density, 0.1))`, light steps spaced quadratically, a
painted coverage and tint mask. We take the ambient-from-above read; the sharpening powers are not
energy-conserving and would split raster from path traced bounces, so they stay out.

Cost (lavapipe, crest view, 40 reprojected frames): 800 ms a frame before round 1, 1084 after refinement: the
short steps inside cloud are the cost the next two items (sun shadow grid, empty-space skipping) pay back.

3. **Sun shadow grid** (Nubis Cubed's light voxel grid, Schneider 2023): `WeatherMap3D` bakes the optical
   depth toward the sun out of the layer for a 128 x 128 x 32 box (32 km across, cloud base to top) round the
   camera, from the top level down, one level a frame on worker threads: each voxel marches only to the next
   level's height (steps of at most 128 m) and adds that level's value where its path meets it (bilinear); off
   the box's side it marches the rest. Rebaked every four shadow intervals, sliding with the drift between.
   The sky's light march keeps its first 512 m (detail to 64 m, then 64/128/256 m shape steps) and reads the
   grid once 512 m along the path for the rest: a small cloud keeps its own shading (a first try that read the
   grid at the sample itself blurred it, 256 m texels), and shadows now reach right out of the layer, so
   at a low sun towers shade the clouds behind them over kilometres. `cloud_light_grid_enabled` switches it
   for A/B checks; outside the box the march is as before.
   Cost (lavapipe, `--view=clouds`, raster, frames 30 to 60): 836 ms a frame without, 750 to 773 with (the
   bake shares the same CPU there). Bake about 0.37 s of CPU in all, spread over 32 frames. PT parity: sky
   mean difference 4/255 on `clouds_wide`.

4. **Empty-space skipping: tried, not kept.** A 2D map over the grid's box of the distance from each 256 m
   column to the nearest column holding any cloud (16 points x 8 heights per column, grown by one, chamfer
   distance), leaped by the march in clear sky. No visible change, but at fair-weather cover (0.3) 54% of
   columns hold some cloud and only 7% stay clear after the safety margin (2% at the crest view's cover), so
   it saved 3 to 4%, within the bench's noise. The clear-sky steps were already cheap (the cover read and one
   shape read, then out); the frame's cloud cost is inside the clouds (short steps, each with its light
   samples). A 3D occupancy grid fares no better at these sizes. Not worth its code; the light grid stays the
   saving.

5. **Banding under the far cloud bases: fixed.** It was not the clouds (a prefiltered far-cloud density, tried
   first, left it unchanged and smeared the mid-distance clouds, so it was dropped). It was the sky's own far
   ground, past the scene, lit through the cloud shadow map from one texel per pixel: there neighbouring
   pixel rows meet the ground kilometres apart, so single 160 m texels of cloud shadow showed as dark
   horizontal streaks. The sky shadow map now has mipmaps and the ground read takes the mip of the pixel's
   footprint (t times the pixel's angle over the sine the ray meets the ground at). The air's shafts read as
   before. PT parity: sky mean difference 5/255 on `clouds_wide`.

6. **Altocumulus mid layer** (names and driver agreed with the weather owner): `WeatherMap3D.mid_cloud_cover`
   (0.15), `mid_cloud_height` (4500 m, slab middle), `mid_cloud_thickness` (400 m), `mid_cloud_optical_depth`
   (4, vertical at full cover), `mid_cloud_drift` (wind aloft at its height), `get_mid_cloud_cover_at`,
   `get_mid_cloud_optical_depth_at`; contract `WorldWeather.mid_cloud_cover_at`. Out of `cloud_cover`. Humid air
   thickens it, dry air thins it to 0.2, rain dialled in thickens it into an altostratus sheet (eases 2x faster
   than the rain, after the cirrus at 4x); it never starts rain. Storms add a band round their anvils. Shades the
   ground by its own optical depth in the shadow bake. Drawn as its own thin volume (as layered volumetric
   clouds in Flight Simulator and Unreal): 8 steps across the slab, cloudlets from the detail texture's billows
   (300 by 450 m cells, rows across the wind: Ludlam's cellular convection), rounded top and bottom, lit like
   the cumulus (octaves, two-stream diffuse, sky light) with two sun samples through the slab. Not yet: the mid
   sheet dimming the cumulus' sun beneath it.

## Round 3: single clouds, groups and cauliflower crests (20 Nov 2026)

Review of round 2's frames: puffs with flat, sheared sides; far rows of the same flat-bottomed pancake; little
grouping; crests read as soft lumps. Causes found, each fixed:

1. **One noise threshold over the whole sky** made every cloud the same kind of blob, packed evenly. Cumulus are
   placed as single clouds instead (`cells_at()` on the CPU, `wc_cells` on the GPU): a grid of
   `WeatherMap3D` cells (1200 m), at most one cloud a cell, jittered centre, kept where the local cover beats the
   cell's draw (the cover and its cluster noise vary, so some stretches hold many clouds and others few). Sizes
   skew small (Plank 1969's exponential spread); height follows width by type (humilis about half as tall as
   wide, congestus taller). Each cloud is an envelope: straight-sided body, domed top, plus three thermal bubbles
   off its axis (Neyret 1997's rising thermals). The envelope remaps the shape noise as Nubis's coverage does, so
   the noise still carves the edge. Decks (cover above about 0.7) keep the continuous noise.
2. **Presence tested against the cover at the sample** cut a cloud by a vertical wall wherever it crossed a change
   in cover (the far "blocks"). The test now fades over a margin and shrinks the cloud toward thinner cover.
3. **Crests as an erosion after the remap** only roughened the skin of one round dome. Turrets now cut into the
   envelope itself, from billows in the cloud's own frame (about four across it, finer octaves inside), fully over
   its top half and less down the sides, so the outline becomes a cluster of rounded crests and the walls bulge.
   `cloud_turret_strength` (0.9). The world-scale billows add smaller lobes on top.
4. **The fine billow erosion bored pits**: it eroded by the inverted Worley (1 at the feature points), which
   removes each billow's centre and leaves a cracked cotton surface. It now erodes by one minus that, so the
   feature points stay as bulges (as Schneider 2015 flips the noise with height).
5. **Shear** default 0.4 (was 1): towers lean a little instead of smearing sideways.

Cost on lavapipe the same or lower (clouds view 1078 to 1058 ms, towers 1170 to 1006, fair weather 976 to
785): fewer, more compact clouds. Turrets are detail level, left out of the CPU shadow bake like the other
erosion (bake against a 10 m march still 0.002). Shadow share of the ground by cover 0.2/0.4/0.6/0.8/1.0:
4/9/26/72/94% (was 0/10/29/71/94).

PhysX Flow was considered for the shapes: it simulates a grid tens of metres across, so a sky of clouds
kilometres wide would need either a coarse grid with no crests or far more memory than a frame has; the
procedural model above is what every shipped sky uses. Not yet: the mid sheet dimming the cumulus' sun.

Round 3 follow-ups (docs review of 118c13bc):

6. **Flat bases**: the lowest 120 m of a cumulus read the shape noise (and its turrets) at that height, so the
   outline drops straight to the condensation level instead of rounding up underneath; no side turrets in the
   lowest quarter. Clouds high in a frame from the ground are near ones, seen from below: their bases are on
   the same level, higher in the frame by perspective.
7. **Sky light: the hemisphere, not the zenith.** The cloud's sky light was the zenith radiance, the darkest
   part of the sky; a cumulus in another's shadow at a low sun came out near black, darker than the sky behind
   it. Now the zenith (0.4) plus two reads 30 degrees up (0.3 each), one 30 degrees round from the sun's
   azimuth (its glow, not its aureole) and one opposite, in both atmosphere models. Shadowed clouds read grey,
   about the sky's brightness.
8. **Bench**: the weather bench's ground was 12 km across, so the wide view from 520 m saw past its edge (a grey
   band under the horizon). Now 60 km.

## Round 2 leftovers (20 Nov 2026)

1. **22 and 46 degree ice halos** (Tape 1994, "Atmospheric Halos"; Greenler): randomly oriented hexagonal
   columns refract through 60 degree faces with a minimum deviation near 22 degrees (21.7 red to 22.4 blue) and
   through 90 degree faces near 46. The cirrus phase gets one lobe a ring, per channel: nothing inside the
   minimum (a sharp red inner rim), an exponential tail outward, normalised over the sphere. The colours overlap
   through the tail, so the ring is pale, not a rainbow. `cloud_halo_strength` (0.08) is the 22 degree ring's
   share of the single scattering, the 46 degree ring a fifth of it. Shown only where a slow noise (25 km
   patches) says the sheet's ice is columns, so rings show as arcs over some of the sky. Raster and PT match.
   Bench: weather `--view=shafts --cover=0.05 --high-cover=0.7 --sun-yaw=0`.
2. **The mid sheet dims the cumulus' sun**: read once a pixel where the view ray crosses the middle of the
   cumulus layer, followed up the sun to the sheet, two-stream transmission as in the ground's shadow bake. Under
   a full altocumulus sheet far cumulus lose about 6% of their brightness (the sheet is thin, optical depth 4 at
   full cover, and most light comes through scattered).

## Round 4 (20 Nov 2026; Paulo: all three)

1. **Light bounced between clouds** (cloud-to-cloud interreflection). The sun light grid's bake also stores how
   much of each 256 m texel is sunlit cloud (its opacity across a texel times the two-stream sun reaching it).
   Building the texture blurs that at two reaches, 1.3 and 3.3 km (a cone's footprint widening with distance, as
   voxel cone tracing reads coarser mips further out; Crassin et al. 2011), leaving out the texel itself, and
   stores it as the grid's green channel. The march adds sun x 0.7 x that share as diffuse light, entering the
   shell as the sky's light does: the shaded side of a tower facing a sunlit neighbour warms. `cloud_bounce`
   (1.0). Frame cost unchanged within noise (one more read of a texture already bound); the bake adds one
   extinction read a texel and two box blurs. Raster and PT match.

2. **Cumulus that grow and dissolve.** Each cell keeps its own clock (a cycle per cloud lifetime, give or take a
   fifth, offset per cell); each cycle draws a new cloud from the cell (position, size, presence). A cloud is
   born thin, widens over the first fifth of its life and rises over the first third as its thermals climb,
   lives, then over its last quarter dissolves from the edges in, its billows turning to wisps as it mixes with
   dry air (fair-weather cumulus last some 10 to 40 minutes; Plank 1969). CPU (shadows) and GPU agree; frozen
   clouds sit in mid life as before. While evolving, more cells hold a cloud (2.9 times the cover, 2.2 frozen) so
   the cover's share of sky holds (shadow share by cover 0.2 to 1.0: 4/9/25/71/94%). Raster and PT match.
   Bench: weather `--cloud-time=S` strips.

3. **Sunshine Clouds 2 compared** (Bonkahe, MIT, v2.7, a Godot compositor compute effect; source read). What it
   does and what we take:
   - Shape: Perlin-Worley coverage remap with a painted height gradient, curl-noise domain advection iterated
     three times (stronger low in the cloud), and a wind sweep that drags the lowest part downwind. We already
     warp by the detail's own billows and curl; the base sweep runs against the shear (bases lag upwind in
     reality), so not taken.
   - Lighting: Beer's law with an exponentiated HG, a powder term pow(density, k) and a "sun up" weight that
     treats the air above a height as cloud when the sun is low. Stylisation; Nubis Cubed's multiple-scattering
     probability field (which we use) replaced powder for the same dark edges. Not taken.
   - Ambient: one density read above the sample (as ours since round 2, credited there).
   - Worth taking, both new capabilities, not look tweaks: **point lights in the clouds** (each point light marched
     three steps through the cloud toward it, HG phase, falloff to a radius) for fires, city glow and flares
     under a deck at night; and **density effectors** (spheres that add or remove density with a falloff) for
     smoke plumes feeding a cloud or a blast punching a hole. Both cross systems (fire, lightning, the weather
     map's contract), so they go to Paulo as a choice first.

4. **Point lights and density effectors in the clouds** (Paulo picked both; names agreed with the weather owner;
   both after Sunshine Clouds 2, Bonkahe 2025, MIT).
   - `WeatherMap3D.add_cloud_light(position, color, energy, reach)` (and `set_`/`remove_`, `get_cloud_lights()`),
     at most eight, -1 when full. The march adds, per light in reach, three extinction reads toward it over at
     most 600 m, inverse-square falloff times a smooth window to the reach (Karis 2013), HG 0.6 through the thin
     part plus the two-stream diffuse rest, as the sun. Energy is in the sun's units times square metres. Lights
     the clouds only: a scene adds its own OmniLight3D for the ground. The sky now marches clouds at night when
     any cloud light is present (it skipped the clouds with no sun before).
   - Fires light their clouds by themselves: each WorldFire plume registers a light 30 m above its base, colour
     of a flame (1, 0.62, 0.32), energy a third of its heat release as light spread over the sphere. Fires and a
     scene's lights share the eight slots by brightness.
   - Lightning stays on its own full-resolution glow: a flash lasts a few frames and the half-resolution,
     reprojected march would smear it. Flashes are listed in `get_cloud_lights()` (`lightning` true) so readers
     see every light in the clouds in one place.
   - `add_cloud_effector(position, radius, strength)` (and `set_`/`remove_`, `get_cloud_effector_at`, contract
     `WorldWeather.cloud_effector_at`), at most eight. Strength -1..1, linear falloff to the radius: positive adds
     to the cloud's envelope, negative scales the density down. Effectors ride the cumulus drift. CPU (shadow bake,
     `get_cloud_density_at`) and GPU agree. Fires do not add effectors: their clouds already grow from the plume
     (fire clouds, 19 Nov).
   - Bench: weather `--cloud-light=x,y,z,E,R[,r,g,b]`, `--cloud-effector=x,y,z,R,S`, `--sun-energy=0`; checks in
     `--test=clouds` (hole clears the thickest cloud to 0, an adding effector makes cloud in clear air, slots full
     at eight). Raster and PT match.

## Round 5: lenticulars, wave clouds (20 Nov 2026; Paulo: all extra kinds, every one driven by the weather)

Research. Lenticulars (altocumulus standing lenticularis, and their stratocumulus and cirrocumulus kin) are the
condensed crests of mountain waves: stable air crossing a ridge oscillates at the buoyancy frequency, the waves
stand still over the ground, and where a moist layer is lifted past saturation it condenses into a smooth lens
that air flows through. No published game technique models them physically (Vimont et al. 2020 simulate
orographic cloud on a coarse grid offline; flight simulators place them from weather data), so we build from the
meteorology:
- Linear mountain wave theory (Smith 1980, Tellus 32): the terrain's 2D FFT times exp(i m z), non-hydrostatic
  m^2 = (k^2 + l^2)(N^2 - s^2) / s^2 with s = U k + V l; m takes the sign of s (energy upward), imaginary where
  waves cannot propagate (they decay). Checked against Queney's analytic ridge (1948): lift +236 m upwind,
  -270 m downwind at a quarter vertical wavelength for 250 m expected.
- Flow blocking: only the top U / N of the terrain lifts the air (dividing streamline, Sheppard 1956; Smith 1989).
- Saturation: lifted air cools 9.8 K/km and its dew point 1.8 K/km, so it saturates after 125 m per kelvin of
  dew point depression; past that the moist adiabat condenses about 2 g/kg per km near 0 C (6% less per kelvin
  colder); extinction 1.5 LWC / (rho r_e), droplets 10 um, ice 30 um below -25 C (Stephens 1978).
- Humidity aloft: Manabe and Wetherald's (1967) RH profile from the ground humidity, moistened within the mid and
  high layers: saturated in their clouds, 0.93 at their edges, drier further out, with thin sheets 350 m apart in
  the mid layer (the stepped humidity that stacks plates).

As built:
- `WeatherMountainWaves` (weather_mountain_waves.cpp): a 51 km square at 400 m round the camera, its heights
  sampled through the terrain-wind terrain source over two ticks, derived again when the wind aloft turns 5
  degrees or changes a tenth (a few ms, main thread). Displacement at 2, 3.5, 5 and 7 km, one RGBA float texture.
- The sky marches two thin slabs (round the mid layer and round the high layer) only where the field's largest
  lift can reach saturation (`get_wave_cloud_slab`, refreshed twice a second); none when the air is dry or calm,
  so it costs nothing then. 16 coarse steps over at most 8 km of path; where the lift comes within 150 m of
  saturation, four fine samples (the moisture read once a step). Lit as the mid layer. Not jittered: a jittered
  thin edge broke into dots.
- CPU: `get_wave_cloud_density_at`; the cloud shadow bake marches both slabs (8 steps each), so lenses shade
  the ground.
- Wind: `get_mountain_wave_velocity_at` (w = U . grad eta) joins `get_wind_at` above the boundary layer, blended
  over 300 m (Valence's rule); linear theory has no rotors, so no lee turbulence.
- Connected: terrain (heights), wind aloft (U), temperature (N, condensate, ice), humidity and the mid/high
  layers' moisture (driven by humidity, rain and storms), time of day through all of these.
- Contract: `WorldWeather.mountain_wave_at`, `mountain_wave_velocity_at`, `wave_cloud_density_at`;
  `WeatherMap3D.wave_clouds` (on).
- Cost (lavapipe raster, lenticular view): 566 to 595 ms against 529 ms with wave clouds off, about 10% while
  lenses are on screen; zero with empty slabs. Raster and PT match.
- Bench: weather `--view=lenticular` (a Witch of Agnesi ridge 2 km high; a test stand-in, not for docs frames),
  `--no-wave-clouds`. It prints the slabs, a top-down map, the wave wind aloft against the ground, and a dry run.
- Shading (later 20 Nov): the sun read through the whole lens (to 700 m) and the sky light shaded by the cloud
  above the point, so crowns are lit and bellies darker. Next: stacked plates showing more clearly, iridescence near the
  sun; then a docs frame over real terrain from the showcase scene.

## Round 6: stratus and stratocumulus from the weather (20 Nov 2026)

Research: the boundary layer's cloud is layered while the air is stable and convective once the ground heats
(Stull 1988, 11.2): morning stratus burns off into cumulus, evening cumulus spreads into stratocumulus. Wind or
drier air mixes a stratus layer into stratocumulus (Wood 2012, Mon. Wea. Rev. 140). Stratocumulus is closed cells
1.5 to 3 km across a 300 to 500 m deep layer, thick in the middle and thin at the sinking rim, lined into rolls
along a mixing wind (Atkinson and Zhang 1996). The base sits at the lifting condensation level, 125 m per kelvin
of dew point depression (Espy), so it rises through the day as the air dries.

- Type from the weather (`WeatherMap3D.cloud_regime_from_weather`, on): heating H = the day's warming curve times
  (1 - 0.7 cover), 1 with no clock. Stable type = 0.05 (stratus) in calm humid air, 0.22 (stratocumulus) once the
  wind passes about 6 m/s or the air dries below 0.9. Convection (H, cut by rain) blends to `cloud_type`, the
  afternoon's own type. While it rains the layer stays nimbostratus. `get_convective_heating`.
- Base: `cloud_base_height` plus the condensation level now minus that of the default air (15 C, 0.7), never under
  the ground below the camera plus 30 m (a base on the ground is fog, the mist's job). `get_cloud_base_now`;
  contract `WorldWeather.cloud_base_at` (default 1500).
- Shape: below type 0.36 the single clouds give way to one sheet (`layered_share`), whose noise is lifted so an
  overcast layer closes; it reaches down to a broken sky (cover 0.15 to 0.45). Stratocumulus modulates the sheet
  by Worley cells (F2 - F1) in the wind frame, 1800 m, stretched up to 3x into rolls by the wind. Cumulus
  (type above 0.36) is unchanged.
- Bench: weather `--test=clouds` prints the type, heating and base over a day for calm, windy, dry and rainy air;
  `--view=clouds --type=0.05|0.2 --wind=8`. Raster and PT match (640 px).
- Cells as heaps (later 20 Nov; docs declined straight extruded rolls): each cell's top highest in its middle and
  lower toward the rim (top at 0.25 to 1 of the layer by the cell value, roughened by the shape noise), so a roll is
  a row of rounded lumps with thin darker gaps; rolls stretched at most 2x.
- Air under a deck: the light the deck transmits diffusely (two-stream, minus the direct beam) now lights the air
  below it as a source (F / 2 pi, isotropic). Before, only the air's own multiple scattering lit it, so the
  horizon under an overcast was a dark band below both the deck and the ground.
- Cell shading (docs: even grey discs): cell middles dense (the remap tripled, liquid water 0.2 to 0.5 g/m3) with a
  soft thin rim, and the base sags under each middle (rims up to 15% of the layer higher), so cells show darker
  bases and centres, bright rims and lumps along the underside.
- Next: cumulus base detail (per cloud sag, scud under humid bases).

## Round 7: cirrocumulus and cirrostratus (20 Nov 2026)

Research: cirrocumulus is the cirrus layer broken into grains and ripples under one degree across, by shallow
instability or Kelvin-Helmholtz billows where the shear across the layer overcomes its stability (Ludlam 1967;
WMO International Cloud Atlas, Cc stratiformis/undulatus); the ripples lie across the shear. Cirrostratus is the
extensive, nearly featureless veil of a warm front's shield or an anvil, and the cloud of halos (Atlas, Cs
nebulosus/fibratus; Tape 1994).

- Cirrocumulus share (`WeatherMap3D.get_cirrocumulus_share`): gradient Richardson number Ri = N^2 / S^2 between
  the mid and high layers, N from the 6.5 K/km lapse at the layer's temperature, S from `get_wind_aloft` (so from
  `wind_shear_aloft`); ramp 1 - smoothstep(2, 20, Ri). Default shear 1.5 m/s/km gives none; 5 and up most.
- Sky (march_cirrus): in patches (14 km noise) of the sheet where it is not a veil, the fibres give way by that
  share to grains, the detail noise's billows broken by its finer octave, 1.8 by 2.7 km per 128 texels (cells
  about 200 m, ripples across the wind), soft edges.
- Cirrostratus: where the sheet's cover passes 0.55 to 0.9 the fibres merge into a veil (0.7 + 0.3 of the fibre),
  and halos there run 1.4x (0.7x on bare cirrus).
- Connected: humidity and coming rain (the high cover's driver) make the veil; the jet's shear makes the grains.
- Raster and PT match (640). Raster shows the half-res reconstruction's stepped edge on fine grains (the known
  dotted rim issue, on the improvements card); PT is smooth.
- Bench: weather `--view=clouds_up` (50 degrees up), `--shear-aloft=S`, `--high-cover=C`.
- No lattice (docs: one regular diamond lattice, the texture tiling every 1.8 km): two reads 1.37x apart in scale
  and 23 degrees apart, blended by a 6 km noise; both domain-warped by the texture's coarse octave (rows bend, part,
  merge); the grain threshold wanders on 2.5 km, so ripples break into gaps and run together.
- Halo check: the 22 and 46 degree rings show through the veil toward the sun (raster and PT). Sun-facing frame:
  weather `--view=shafts --cover=0.05 --high-cover=1.0` (sun 20 degrees up, 13 left of the view).

## Round 8: storm details, rain shafts and shelf clouds (20 Nov 2026)

Research: rain's visible extinction from its rate, sigma = 0.31 R^0.67 per km (Atlas 1953, visibility in rain);
heavy rain falls in shafts a few km across that slant downwind as the drops fall at about 7 m/s. A shelf cloud
(arcus) forms on a storm's gust front where its cold outflow lifts the warm moist inflow ahead of it to
saturation below the storm's base: a smooth, low wedge along the leading edge (Doswell 1985; WMO International
Cloud Atlas, arcus). Mammatus (next): pouches under an anvil from sublimation and evaporation into drier air
below it (Schultz et al. 2006, Mon. Wea. Rev. 134).

- Rain shafts (sky, `march_rain_shafts`): under each storm's base, the storm's rain (its peak rate times growth,
  `State.storm_rain`) over a core with an edge, exp(-(r/R)^4), broken into curtains by two octaves of noise (900
  and 260 m), slanted by the low wind over 7 m/s (`rain_slant`). Lit by the sky's light under the clouds (a third
  under the storm's shield) and the sun where the cover toward it is thin (HG 0.6). 14 steps over the chord,
  composited with the cloud layers by distance. Cost on lavapipe within noise (558 to 601 ms a frame).
- Shelf cloud (`shelf_drop`, CPU and GLSL): the base drops up to 450 m (`SHELF_DROP`, scaled by outflow / 15 m/s and
  growth) along the gust front, which runs ahead of the core by 1.1 radii plus 0.04 per m/s of outflow on the side
  the storm moves (`State.storm_dir`, the wind that steers storms); sharp at the front, rising back over 1.2 x 0.6
  radii; there the cover is raised to one continuous sheet and the type taken to stratus, so it reads as a smooth
  wedge. `WeatherMap3D.get_cloud_base_at` (and `WorldWeather.cloud_base_at`) include it.
- Connected: storm rain rate, outflow, the steering wind, the low wind, the sun.
- Raster and PT match (640). Near the camera the rain is the haze's and RainFall3D's; distant shafts draw against
  the sky only (terrain in front of a shaft hides it, as it should; a shaft in front of far terrain is not drawn yet).
- Bench: weather `--storm=x,z,R,mm,outflow` (grown 15 min, the storm moving about 9 km), `--wind-dir=x,z`.
- Review fixes (later 20 Nov; docs: a doughnut shelf, no storm above it, even shafts):
  - Cumulonimbus body (`storm_body_at` / `wc_storm_body`): one tower about 1.5 core radii across from the base to
    the storm's height (top_height at type 1 times growth, 7.5 km over the base by default), leaning downwind,
    spreading from 78% of its height into an anvil about 3 core radii across centred 1.6 radii downwind, flat under
    the tropopause (Houze 1993, 8). Solid through (the lifted noise times the envelope), outline the noise's. Single
    cells fade out within 1.8 body radii (the updraft's subsidence keeps other towers away). Under the anvil's
    footprint the column's type is the storm's, so its height is not cut.
  - Shelf as a solid wedge: from the lowered base to 400 m above the storm's base, smooth underneath, its upper face
    the noise's; single cells give way there. Arc narrowed to about +-55 degrees of the storm's motion.
  - Shafts: three curtain octaves (1.2 km, 400 m, 130 m) thresholded so lighter gaps open between heavier sheets;
    24 steps.
  - Mammatus (`march_mammatus`): lobes hang up to 500 m under the body's anvil (from 78% of the storm's height) on a
    jittered 1.6 km grid, where the anvil overhangs (away from the tower) and the more the drier the air (the
    ground humidity, as the sub-anvil air's proxy); 16 steps over a 700 m slab; lit by the light under the anvil and
    the sun through their skin. Composited with the low march by distance. Subtle under a high sun; they show best
    with a low sun (a sunset frame).
  - Cost unchanged on lavapipe (538 ms a frame with a storm in view). Raster and PT match. The raster speckle on a
    distant sunlit tower face is the half-res reconstruction (improvements card).
- Second review (docs, 20 Nov evening: a heap of loose puffs, a jellyfish anvil, no mammatus, cirrus like motion
  blur). Research: Schneider, "Nubis: Authoring Real-Time Volumetric Cloudscapes" (Advances 2015) and "Real-Time
  Volumetric Superstorms" (GDC 2022) model a storm as one envelope with its own density and only the edge eroded;
  photos and the Atlas: an anvil is a thin ice sheet with a flat ceiling, a sharp upwind edge, spreading far
  downwind; ice anvils are optically about 10 deep near the core and 1 or 2 downstream (Lilly 1988; Garrett 2005).
  - Tower: narrower at the base (0.75 core radii) widening to 1.1 by 60% of its height, a hard outline (the last
    tenth of the radius), shaped by the shape noise for its bulges plus a read 1.6 times finer for kilometre
    cauliflower lobes; the cumulus erosion at a fifth of its strength there. A soft rim let the erosion bore through
    the whole tower into foam.
  - Anvil: a fan from a sharp upwind edge, widening 0.35 core radii per radius downwind to about 7.5 radii, a flat
    top under the tropopause and a flat ceiling below, at a tenth of the tower's density and thinning downwind
    (`r_thin`). Mammatus sag into its underside (a 1.6 km jittered grid, up to 500 m, where it overhangs and the
    drier the air); the separate mammatus march is gone.
  - The crowd: raising the type under the anvil made every single cell there a congestus as tall as the tower. Now
    the storm's column height is a separate bound (`storm_column_type`, also in `get_cloud_top_at`) and the cells
    keep their own type's height; cells fade out within 1.8 to 3 core radii of the tower.
  - The storm body has its own density (0.1 per metre in the tower), not the surrounding cover's and type's.
  - Cirrus: fibres warped by a 20 km noise (they hook and bend instead of all converging) and a fibril read 3.3 times
    finer inside each streak.
  - Raster and PT match (640). 1.1 s a frame on lavapipe with the storm in view at 960x540 (the stills used to read
    as foam because 3 frames are not enough for the reprojection: review stills use 24).

## Light grid contrast (20 Nov 2026; scene: grid on dulled sunlit rims at dawn)

- Reproduced in the weather bench (`--view=shafts --sun-up=8 --cover=0.45 --type=0.9`, A/B with
  `--sky-params=cloud_light_grid_enabled:0`): with the grid the brightest 1% of the sky fell from 136 to 92.
- Cause 1, a leak at the read: the sky reads the grid's depth 512 m along the sun path, trilinearly. Between levels
  that mixed paths a level apart, which against a low sun start hundreds of metres apart along it, and texels whose
  centres lie inside a cloud, so clear paths took on their neighbours' clouds. Fixes: the read lands on a level's
  centre (the march runs on to where the path crosses one), the stored depth is the least over each texel's
  3x3x3 neighbours, and the bake chains levels by the nearest voxel instead of bilinearly (the bilinear chain blurred
  again at every level). Rims back to 106.
- The rest is not a fault of the grid: the bake agrees with a 32 m CPU march to 24 km (mean depth 50.27 against
  50.33 over 1,176 sampled voxels, and of the 489 whose fine march is clear only 3 read over 3 in the grid). Without
  the grid the shader's doubling steps (several km long far out, read at a coarse mip that the coverage remap turns
  to zero) miss the clouds 8 to 24 km toward a low sun, so clouds stood sunlit that the clouds between them and the
  sun shade. The bounce term adds about 3 levels to the darkest tenth (interreflection, as designed).
- Raster and PT match (640).

## Storm review 3 (20 Nov 2026; docs: mottled cylinder, decal mammatus, no shelf or shaft at 30 km)

- Tower (`storm_tower` / `wc_storm_tower`): a core column (0.5 to 0.7 core radii) and eight rising bubbles, each
  a thermal 0.7 to 1.4 radii across, at its own height (14% to 88%) and bearing round the axis, larger higher up,
  plus a crown over the axis; outlines hard over their last fifth, jittered a little by the shape noise. A Cb reads
  as a few huge rounded towers, each lit on its sun side and grey in shadow, which the bubbles' own shape gives the
  light march; the finer lobe noise (an even mottle over a cylinder) is gone, and with it one texture read.
- Mammatus: packed (cells 0.6 to 0.8 of the 1.6 km grid, neighbours overlap), up to 700 m deep, not at the anvil's
  thin side edges; the sheet over them is denser (0.45 of the tower's) so the underside is one surface, and the
  pouches denser still (0.7), so each shades its lower half (Schultz et al. 2006: they carry the anvil's falling,
  evaporating ice).
- Rain shaft: the heavy core 1.5 radii across under the tower (it filled the whole base as a grey wall), curtains
  thresholded more sharply, lit at two thirds of the open sky's light under the shield (rain is lighter than the
  base above it).
- Shelf: its top a smooth slope rippled by the noise at large scale, its face lightly eroded (laminar), not a
  frilled grainy rim.
- Raster and PT match (640). Review stills: storm 15 km (`--storm=0,-24000,...`) and 20 km (`0,-30000`), 24 frames.

## Storm review 4 (20 Nov 2026; docs: figurine tower, UFO shelf, repeating mammatus, faint shaft)

- Proportions: the tower 1.5 core radii across at its base (about 7.5 km for R 2.5 km), widening to 2.4 by 85% of
  its height into an anvil that starts 1.6 radii wide and widens 0.4 per radius downwind; twelve bubbles (0.6 to 1.9
  radii across) set 0.45 to 1.0 radii off the axis, and the cumulus erosion back at 45% for a cauliflower skin.
  Cells fade 2.6 to 3.8 radii out.
- The "brim" round the base was not the shelf: the storm's raised cover made a flat-topped deck there. The deck now
  gives way round the tower as the single cells do.
- Shelf: only along the leading front (cos 0.65 to 0.92 of the storm's motion, about 40 degrees each side), just
  outside the tower (1.5 radii plus 0.04 per m/s of outflow), a wedge whose top is lowest at the leading edge and
  rises about 1.5 km back toward the storm.
- Mammatus: a fifth of the grid cells hold none, sizes 0.45 to 0.85 of the cell and depths 0.25 to 1 vary, in
  patches about 6 km across.
- Rain shaft: lit at two fifths of the open sky's light under the shield, so it stands as a dark curtain.
- Raster and PT match (640).

## Storm review 5 and snow shafts (20 Nov 2026)

- Shelf: tapers in height toward both ends of its arc (the leading front, about 30 degrees each side) and rises
  from a low leading edge back to the tower's base; its face in tiers (bands a quarter of its height, lighter and
  denser) over a smooth underside, lightly eroded (laminar). The flat slab across the whole base is gone.
- Mammatus: bell-shaped pouches ((1 - r^2)^1.5) that curve out of the sheet, at the sheet's density, instead of
  hemispheres with a hard rim at a higher density (read as dark craters from the side).
- Snow shafts: each storm's snow share is the weather's own rain/snow split (`get_rain_share_at` under it,
  `State.storm_snow`, `cloud_storm_snow`). Snow's extinction follows SnowFall3D.snowfall_extinction (about 2 km of
  visibility at 1 mm/h of water, 200 m at 3 mm/h; fitted 0.00196 r^2.1, capped at 5 mm/h); flakes fall at about
  1 m/s, so the shaft trails seven times further downwind than rain; its veils are softer. Nimbostratus while it
  snows was already the case (the regime reads the total precipitation). Bench `--temp=C`.
- Raster and PT match (640).

## Storm review 6 and winter convection (20 Nov 2026; docs: dome shelf, slab snow shaft, smudged winter tower)

- Shelf: a long, low arc wider than the tower (centred 1.9 radii out plus 0.04 per m/s of outflow, along the
  leading front over a wider angle, smoothstep 0.15 to 0.6 of the alignment), its top low at the leading edge and
  tapered toward the ends of the arc, sharp underside, tiered lighter face. The anvil's downwind overhang keeps a
  thin sheet (density 0.25) so it reads as one surface.
- Snow shafts: flakes fall about 1 m/s against 6 to 9 m/s for rain, so the shaft slants 3.5 times further downwind;
  a soft core (exp(-r) in place of exp(-r^2)), wider curtain thresholds and a 500 m fade below the base, so it is a
  veil trailing downwind and not a slab with a hard edge.
- Winter convection is shallow: snow thunderstorms and lake-effect cells top out at 3 to 6 km against 10 to 15 km
  in summer (Market et al. 2002, thundersnow climatology; Niziol et al. 1995, lake-effect snow). The storm's height
  scales by a cold factor from 0.45 at -10 C to 1 at 20 C (the air temperature at the ground from the weather), and
  the anvil's downwind length scales with it, so a winter storm is a low, lit tower with a short anvil.
- Grain (the half-resolution reconstruction): each pixel is drawn every 16th frame, and its exponential mean over
  4 samples stopped reducing noise there, so thin hard-edged cloud (the shelf, about 500 m thick seen at a few
  degrees through 600 m march steps) kept a grain however long a still ran (256 frames as grainy as 96). Two fixes in
  the engine: the sky shader reads REPROJECTION_FRAME (the frame number whose low four bits pick the pixel each 4x4
  block draws; the Bayer order now follows it), so each pixel's march starts form a golden-ratio (R1) sequence over
  its revisits instead of unrelated noise; and the mean runs over 12 revisits, the min/max history clamp still
  following moving cloud. Tripling the march steps was tried and only thinned the holes, at three times the cost.
  Review stills are 192 frames (about 1.1 s at 174 Hz).
- Raster and PT match (640).

## Storm review 7 (21 Nov 2026; docs: mushroom ring, grain, contour bands)

- Grain on the shelf: a render with the march start fixed showed step banding and dots, and one with the shelf's
  detail erosion off came out smooth: even a light erosion (0.15) over a dense, thin, hard-edged wedge seen at a few
  degrees read as grain. The shelf is laminar (Doswell 1985: the lifted inflow condenses smoothly), so it now has no
  detail erosion, its face shaped by its tiers alone. Inside cloud the short step also stays under 0.4% of the
  distance (100 m at 25 km), with the iteration cap raised to four times the steps.
- Shelf: hung from the storm's base instead of a ring further out. From under the tower (0.85 core radii) it slopes
  down to a sharp leading edge just ahead of the tower's base (1.45 radii plus 0.02 per m/s of outflow), its top
  flush with the base, along the leading side (about 70 degrees each way), the edge bulging 0.25 radii in and out
  along the front (outflow surges), so it is one cloud with the base and not a saucer.
- Contour bands under the anvil (and swirls on towers): the light grid's read stepped up a level wherever the read
  height crossed one, a jump in shading along height contours of a sloping underside. The read now also takes the
  next level up a level's climb further along the path (one march sample across the gap) and blends by where the
  height falls between the two, so the shading is continuous at each crossing.
- Snow veils stay lighter than rain's curtains under the shield (three quarters of the sky's light against two
  fifths): flakes scatter nearly everything they intercept. Their curtains keep more contrast.
- Storm towers billow all the way down (no fair-weather wisps on their sides).
- Bench `--fov=D` frames a whole storm.

## Side view and the anvil's upwind edge (21 Nov 2026)

- The side view's tower reads dark and streaky because the sun sits on the anvil's downwind side there: the anvil
  shades the tower's sunlit face and only crests poking out of its shadow catch the sun (the light grid was ruled
  out: the same with it off). Lit from the other side (`--wind-dir=-1,0 --storm=9600,-22000,...`) it is solid.
- The anvil's upwind edge was a cut wall. It now bulges upwind (the overshooting outflow spreads a little against
  the wind), deepest at mid-depth (0.35 core radii), roughened by the noise.

## Cumulus base detail: sag and scud (21 Nov 2026; Paulo's pick)

- Flat bases are right: a field of cumulus shares one condensation level, level to tens of metres (Stull,
  Practical Meteorology 2017, ch. 6). What breaks them up is below.
- Sag: each cloud's base dips under its middle, where the updraft core brings moister air that condenses a little
  lower: up to 5% of the cloud's height and at most 150 m (BASE_SAG), a parabola across the cloud, a random
  0.4 to 1 per cloud. The base's softness is now in the cloud's own height (sagged), not the column's.
- Scud (cumulus fractus, pannus): ragged fragments 20 to 450 m under the bases of cumulus and decks
  (SCUD_DEPTH) where the air under them is near saturation, from eddies and rain-cooled air (WMO International
  Cloud Atlas; Houze, Cloud Dynamics 2014). The share is State::scud, from the weather: the relative humidity at the
  ground (none under 82%, all by 97%) or rain falling (all by 3 mm/h). The rags are the shape noise at an eighth
  of its scale, thresholded, raised under a cloud or a deck; their top and bottom wander with the same noise, so
  no straight walls; the cumulus wisps erode them. Bench `--humidity=H`.
- Raster and PT match (640).
- Cost (24 Dec): the rags make the layer 410 m deeper, and rain or humid air hangs them under every cloud. In rain a ray took 87
  steps instead of 30 (`cloud_debug_cost`, cover 0.95), its cloud samples only 4.9 instead of 3.2: most of the added steps are
  short ones through a rag that the erosion then removes, or through the clear air beside it. Each searched the cells twice
  and read the shape noise first. Under the bases and their sag nothing but a rag can be, so its own noise is read before all
  else (Schneider 2015's cheap sample, by kind of cloud), and `wc_rag_extinction()` erodes it without the rest; under a closed deck,
  which counts in full, the search for the cloud above is left out. Software renderer, 480x270, 8 mm/h: `Sky Half Res
  (Reprojected)` 234 to 214 ms (164 without rain), `Sky Quarter Res` 412 to 331, the sky's cube 92 to 73. At most 0.7% of the
  pixels differ, by 1 or 2 of 255 (rounding). In the raster
  valley (rain in 24 of 24 timed frames) `Sky Half Res (Reprojected)` went from 389 to 342 ms a drawn frame, the untouched passes
  within 2 to 6%. Reading that noise ahead of the cover's as well gained nothing.

## Lake-effect snow bands

- When: cold air crossing open water at least 13 K warmer than the air at 850 hPa (Niziol et al. 1995, Wea.
  Forecasting 10), here the water against the air 1.5 km up on the 6.5 K/km lapse (from 10 to 16 K), ice-free
  water (above about 1 C) and a wind of 5 m/s or more. Water temperature is the weather's own
  (`get_water_temperature`, the climate a month late; `water_temperature` overrides it).
- Fetch field (WeatherLakeEffect): 64 x 64 cells of 2 km round the camera; each is open water where WorldWater's
  surface stands a metre or more over the terrain (puddles do not count), sampled over a few ticks. For the wind's
  direction each cell holds the water crossed upwind (km, each km weighted by exp(-s / 60 km) for its distance s
  back), so the cloud and snow reach 50 to 100 km inland and fade; water past the square's edge continues as the
  edge holds (a sea). A second channel holds how near the cell lies to the largest fetch across the wind within
  16 km: the axis a single band forms on. Rebuilt when the wind turns by 5 degrees.
- Form, by U / L (wind over the longest fetch, m/s per km; Laird, Kristovich and Walsh 2003, MWR 131, as cited
  by Laird and Kristovich 2004): vortices up to 0.02 (left out), a shoreline band 0.02 to 0.06, band and
  widespread cover together to 0.11, wind-parallel rolls above. The rolls' spacing is 2.75 times the convective
  layer's depth (Kristovich 1993), the depth 1.5 to 3.5 km with the instability. U is the 10 m wind times 1.4
  (above the surface layer's drag).
- Effect: cover rises toward 0.95 and the type toward cumulus congestus along the bands (cover_type_at and
  wc_cover_type, so shadows, the cells and the sky agree); the weather's cells add 4 mm/h of water at full
  strength (2 to 8 cm of snow an hour), so get_snowfall_at, wet ground and snow cover follow. The sky draws the
  falling snow from afar as veils under the band (march_lake_snow: 16 steps from 1.5 to 30 km, the storms'
  snow visibility, Rasmussen et al. 1999), trailing downwind as the flakes fall; near the camera the falling
  snow's particles draw it.
- Bench: `--view=lake_effect` (a 30 km by 200 km lake, 6 C water, -8 C air, wind down its length, camera 14 km
  aside of the band); `--test=clouds` checks the band on the axis and none aside, snowfall under it, the cover,
  no band with the water under 10 K over the air aloft, and rolls with the wind across the lake.

## Lenticular plates and iridescence

- Technique: Altocumulus lenticularis duplicatus (pile of plates). Each plate is a moist layer lifted
  over the lee wave crest; dry layers between them stay clear. Implemented as vertical gaps every
  400 m (offset by 4 km noise) inside the wave layer, faded in by a 9 km stack mask so some lenses
  stay single. Applied in `wave_plate_gaps` (CPU) and `wc_wave_sigma` (GLSL), so shadows and the
  view march agree.
- Iridescence: lens edges hold young, small, uniform droplets, which diffract sunlight into pastel
  bands near the sun (Gedzelman and Lock 2003, "Simulating coronas in color"). Airy pattern
  [2 J1(v)/v]^2 per RGB wavelength (0.65/0.55/0.45 um), luminance-normalised, droplet radius 1 um
  at the edge to 6 um inside. Only within about 35 degrees of the sun, only on thin parts of the
  plate (`cloud_iridescence`, default 0.6). Raster and PT share the sky shader.
- Docs review (21 Nov): plate ends stepped and plates dotted. The lens march took four fixed samples per
  coarse step (125 m) and lit each coarse step once, so a plate's end and the 100 m gaps fell between
  samples. Now eight samples per step, jittered per revisit (the 12-revisit reprojection averages them), and
  the sun's light read at each sample. The tint covers both forward lobes and its difference from white is
  doubled (the lens's depth along a ray mixes droplet sizes and greys it); droplets 1.5 to 5 um; default
  0.8. PT matches raster at 192 frames; at 30 frames each pixel has had two revisits and shows the dots.
- A hard round cut in the lens near its end (in the 1920 shots, older than the plates): the lens march stopped
  8 km into the slab, so a lens running on beyond that ended on the sphere where the cap met it (and lenses
  further along a ray were never drawn). It now runs up to 16 km in a fixed 32 coarse steps (a count that varied
  between pixels stepped the plates' gaps), each step tested on the largest lift at its middle and both ends.

## Review 11 (21 Nov 2026; docs: plates gone, rainbow fringe, boxy cloudlet, lake band a flat wall)

- **Plates from humidity sheets.** The pile of plates is now moist and dry sheets 220 m apart in the dew depression
  (wave_plate_depression(), wc_plate_dep()), stacked where a 9 km noise says so and fading 1.5 thicknesses from the
  layer's middle: a lens condenses as one plate where the air is uniform and as a pile where it is layered, as
  observed ("pile d'assiettes"; Ludlam 1980, Clouds and Storms). The old cut-out gaps went: they left a puffy blob
  once the march reached 16 km. The wave march is fixed at 32 steps over at most 16 km (a step count that varied with
  the range stepped the plates).
- **Smooth crests.** mountain_wave_eta() reads the displacement grid with a cubic B-spline (16 taps on the CPU, 4
  bilinear taps in GLSL; Sigg and Hadwiger 2005): linear reads put kinks at the grid lines into the lens outlines.
- **Iridescence** is a softer tint (1 + 1.6 (tint - 1), clamped), only on the thin edge (profile 0 to 0.08 and
  out by 0.9), with the droplet radius wandering 2.5 um over 700 m so the bands are not drawn by a ruler.
- **Mid-layer cloudlets.** A thin cover thinned the cloudlets by raising the billows' threshold until only their
  peaks were left, the fine octaves' cells of a few texels, drawn as blocks (one read as letters). The threshold now
  stops at a 0.3 cover and a thinner cover fades the cloudlets instead; the cover is read through a 300 m warp and
  near texels are smoothed (Quilez's improved texture interpolation). The mid cover itself and the stratocumulus
  cells are domain-warped (Quilez) so no edge runs straight for kilometres.
- **Lake band.** Snow curtains in three octaves (2.5 km, 800 m, 250 m stretched across the view) wander 1.5 km,
  fade in over the 100 to 700 m under the base, and the cover share is 0.8 so the band breaks into cells; the bench's
  shadow grid spans 60 km so the band's shadow has no straight edge.

## Distant shafts in front of terrain (21 Nov 2026; Paulo's pick)

The storms' rain and snow shafts and the lake-effect veils are marched in the sky shader, so they show only where
the sky shows: a shaft standing between the camera and a far ridge vanishes in front of the ridge and reappears above
it. Engines that draw far precipitation composite it against the depth buffer: Nubis and Red Dead Redemption 2's
volumetrics (Schneider 2015, 2017; Bauer 2019) march the view ray only up to the scene depth and blend the result
over the opaque scene; Hillaire's aerial perspective (2020) does the same for the air.

- **Technique.** A depth-limited ray march over the scene: one screen-covering quad in the transparent pass reads
  the depth texture, marches the same shaft functions as the sky (shared GLSL) from 1.5 km to the scene's depth, and
  blends premultiplied over the terrain. Where there is no geometry the sky already draws the shaft, so the pass
  skips sky pixels.
- **Light.** The same terms as the sky: the sky's light under the base (ambient_bottom) and the sun through the cover
  with the drops' Henyey-Greenstein phase. The march runs with unit lights (ambient (1, 0, 0), sun (0, 1, 0)), so one
  march returns both weights; the material's own lighting supplies the lights: the sky's irradiance on a sideways
  normal (half sky, half ground, as ambient_bottom) through ALBEDO, the sun's colour through light(). The cloud
  uniforms are copied from the sky material each tick (WeatherMap3D distant_shafts, weather_shafts.cpp).
- **Bench.** --no-distant-shafts for the A/B; a storm before the lenticular view's ridge:
  `--view=lenticular --storm=3000,16000,2500,20,8 --cam=14000,700,24000,11100,600,12360 --fov=35`.
- **Wave clouds, same day.** Scene's scout on a 1636 m crest got lenses of optical depth 0.09 with an 838 m wave:
  the moist layer's clear air fell to RH 0.5 to 0.68 away from its altocumulus patches, so a lee wave over a gap
  needed 600 m and more of lift. The layer's clear air now keeps RH 0.8 once its cover is 0.3 (wave_layer_rh()):
  350 m of lift condenses a lens anywhere along a moist layer, as on wave days.
- **Path tracing.** Hidden while the environment path traces: the tracer has its own media, and a screen quad would be
  hit by camera rays.
- **Cost.** Early-outs per storm on the ray's chord through the shaft's column and per pixel on sky depth; 24 steps
  a storm, 16 for lake snow, as in the sky.

## Review 12 (22 Nov 2026; docs: stair-stepped edges everywhere, melted-clay lens, no iridescence, no band)

- **The common cause of the stair steps and the smooth cotton balls.** With the reprojection the cloud pass draws one
  pixel of each 4x4 block a frame, so dFdx(EYEDIR) there spans four screen pixels: the noise was read at four
  pixels' footprint (detail gone), and every revisit sent its ray through the same pixel centre, so a cloud's hard
  edge (a lens, a turret) came out as a staircase. The derivative is now quartered, and each revisit moves the ray
  inside its pixel on an R2 sequence (Roberts 2018): the resolve's running mean becomes the pixel's coverage, the
  sub-pixel jitter TAA and Nubis use for edges.
- **Lens as a stack.** The moist layer is flat-topped (exp(-d^4), about 800 m deep with sharp edges, as under an
  inversion) where a Gaussian's tails let a strong wave condense a 1.5 km blob; the dry sheets between plates are
  3 K drier (375 m more lift), so they stay clear as gaps instead of embossing grooves.
- **Iridescence** 2.2 times the Airy tint's difference from white, over the edge's first 15 % of depth and out to
  40 degrees from the sun.
- **Lake band.** The bench view is clear apart from the band (a cold outbreak's sky), seen from 16 km aside looking up
  it; the dark plane drawn for the lake (the water is the LakeStub contract) is hidden. The veils march to 60 km.
- **Distant shafts' light.** The irradiance on a sideways normal is about twice ambient_bottom (the bright horizon and
  sunlit ground in full): halved, so a veil keeps one brightness across the horizon.

## Review 12 leftovers (22 Nov 2026; Paulo: fix the three visible flaws)

- **Plates inside the lens.** The dry sheets' gaps now close where the lift is large (wave_plate_x(): gone by 400 m of lift over saturation), so plates
  show at a lens's edges and merge inside it, as the Atlas describes the pile of plates.
- **Seam at the horizon.** The far veils drawn over the ground lacked the air in front of them: each veil now keeps
  the environment fog's transmittance to its depth (the ground behind carries its own fog), its ambient normal tilts
  45 degrees up (the ground's half was warmer than ambient_bottom) and its ambient is scaled 0.38, measured on one
  lake-effect veil just above and just below the horizon (80 vs 83 grey).
- **Lens outline and the oval.** The lenses read the mid layer's moisture at the altocumulus patches' scale, with their
  saturated cores, so lift condensed only inside patches: each lens's outline was a patch's, and one small patch over a
  bump of lift made a perfectly elliptical saucer (the "ghost oval"). The lenses now read the layer's moisture at three
  times that scale and without the cores: broad and smooth, so the outline follows the wave's crest, a long lens
  tapering at its ends, as observed. (A moist floor of 0.88 was tried first: it flooded the cirrus wave slab with
  streaks; the floor stays 0.8.)

## Review 13 (22 Nov 2026; docs: stepped cumulus, streaky plate edge, lens as a contrail, lake wall)

- **One root cause for the steps and streaks.** The reprojection's history clamp (Karis 2014 min/max box over the
  drawn pixels) took its 3x3 box round the nearest drawn pixel, which changes every 4 pixels. Wherever one sample's
  noise pulled the box in, the converged history was cut along that 4-pixel grid: edges came out stair-stepped (the
  same at --no-reprojection, since that flag's frames differed by 0.1 grey) and plate edges as short vertical streaks.
  Measured on an 8x zoom of a cumulus edge: column-to-column jumps every 4th column of 1.9 against 0.3 to 0.7; now
  0.7 to 0.95, flat. The box is now bilinear in the pixel's position (the four drawn pixels about it, each with its own
  3x3 box; 16 fetches instead of 9), so it moves smoothly and the clamp still follows motion. Quilez's smoothing of the
  shape texels was tried first, changed nothing, and was dropped (its cost bought nothing).
- **Iridescent plate tip.** The plates' streak noise was stretched 7:1 along the wind, which drew the thin tip as
  brush strokes; now about 2.5:1, with a 25 m wander instead of 40.
- **Lake band wall.** Still open: the far veil drawn over the ground reads as a flat grey strip with a toothed foot.
- **Lenses that end.** The test ridge was 80 km of near-uniform crest, so its lee wave was the same along it and every
  lens one bar the ridge's length, seen along it as a contrail. Moisture stretched along the wind (streamlines) was
  tried and changed nothing, since the layer is near saturation everywhere and the lift alone sets the outline. The
  ridge now has summits some 16 km apart with saddles under half their height, as a range has; the lenses form over
  the summits, a few km long, and the bench view looks up the wind from downwind.

## Review 14 (22 Nov 2026; docs: zebra iridescence, soft plate, serrated edge)

- **Iridescence as zebra contours.** A single droplet size per point drew the Airy pattern's higher orders, whose
  rings crowd as the size grows, so each small change of size was a new hard ring; and the size wandered 2.5 um over
  700 m, so the rings ran across the edge. The tint now averages three sizes (8 % spread; Gedzelman and Lock 2003 need a
  narrow but not single size), and the size follows the depth in from the edge, wandering 0.6 um over 2.5 km: pastel
  pink and green bands along the outline.
- **Soft plate.** The plate's water was uniform inside the lens. It now varies in fibres, the detail noise stretched
  6:1 along the wind and flattened 3:1 in height (sigma x 0.3 to 1.7), read at the pixel footprint so far lenses keep
  their mean. One more texture read per fine sample.
- **Lake band veil.** The bench view moved 4 km further back and looks higher, so the veil meets the ground near the
  horizon instead of standing over the near ground as a strip. The veil drawn over near ground is unchanged.

## Review 15 (22 Nov 2026; docs: lake veil jagged and striped, smear columns in the band's base)

- **Smear columns.** The band's field (wc_lake_effect) was read bilinearly over its coarse cells, so the band's edge
  was a polygon of straight runs and the cumulus over it stood those up as flat vertical facets. Now a cubic B-spline
  read (four bilinear reads, Sigg and Hadwiger 2005, as the wave field), on the CPU too.
- **Stripes in the veil.** The curtains' finest octave was stretched along the view so its streaks would stand up;
  that made the pattern follow the camera and each pixel column a ray down one long streak. Isotropic now: the
  density is the same all the way down, so the sheets stand upright by themselves.
- **Grain over the ground.** The pass over the scene has no temporal resolve, so its interleaved-gradient jitter
  stood as a fixed diagonal grain. It now steps at mid-step with 32 steps (16 in the sky): each step's ends follow
  the pixel's depth, which changes smoothly over the ground, so the veil is smooth. Path tracing has no
  over-ground veil (the pass is raster only), as before.

## Haboob dust wall in the cloud march (design, 22 Nov 2026; Paulo's haboob pick, sand's contract)

Technique: a participating medium of mineral dust marched with the low cloud, its shape a density current's head
(Simpson 1997, "Gravity Currents": the raised head about twice the following flow's depth, a nose lifted off the
ground by friction, lobes and clefts along the front from the lobe-and-cleft instability, Kelvin-Helmholtz billows
rolling back along the top behind the head; Benjamin 1968 for the head-to-depth ratio). Optics from the contract
(sand, 22 Nov): mass extinction 0.6 m2/g at 550 nm, per-channel 0.97/1.0/1.04, single-scattering albedo 0.92 at 550
falling to 0.85 in blue, Henyey-Greenstein g 0.75 (dust's forward peak; Dubovik et al. 2002 AERONET dust).

- Reads (GPU, contract): weather_dust_map over weather_map_rect: R column g/m2, G top above ground (m, already with the
  nose), B head share 0..1. Concentration c = R / (0.9 G) uniform to 0.8 G, smoothstep to 0 at G (matches
  dust_concentration_at). Read with the cubic B-spline (the band field's lesson: bilinear cells stand up as facets).
- Shape at the head (B > 0): lobes and clefts along the front as a 1D noise along the front tangent (gradient of R)
  at 300 to 800 m (Simpson's lobe spacing scales with the head height, about 1 to 2 heights), moving the top by
  +-25 % and cutting clefts down to the nose; the nose: density lifted off the ground in the first 50 to 150 m ahead
  of the foot (the foot trails the nose); billows: a 3D detail noise advected with the outflow on the top surface,
  the cumulus detail texture at the dust's scale, so the top reads as rolling cauliflower like the photos (Phoenix
  2011, Khartoum). Body behind the head: smooth, a slight erosion of the top only.
- March: its own slab from the ground to max top (<= 3 km), entered only where the map's R > 0 along the ray (a coarse
  pre-pass over the map at the cumulus' coarse steps, as the wave slab). Composited with cloud_over by depth, under
  the cumulus. 24 coarse steps, refined at the edge; jitter per revisit as the other layers.
- Light: as the low cloud, Wrenninge's octaves for multiple scattering with the dust's albedo per channel (that is
  what turns it brown-orange: blue is absorbed more at each scattering), sun transmittance through the dust toward the
  sun (two reads), ambient from above and the ground. Sun dims inside by the column (the sky and haze readers get it
  from sand's layer).
- PT: the same density function in the PT medium (as the clouds' PT path), so raster and PT agree.
- Cost: zero when no dust (R == 0 everywhere: a uniform flag from WeatherMap3D, like cloud_lake.x). Bench: sand's
  haboob bench; my checks: 100% crops of the head, raster against PT 640.

## PT parity for the veils over the ground (22 Nov 2026)

Path tracing lost the snow and rain veils over distant ground, for two reasons. First, its camera rays stopped at a
fixed 10 km, so ground beyond that was sky. They now go to the camera's far plane, as raster draws. Second, the
veil pass (a full-screen quad that marches the medium to the scene's depth) was switched off under path tracing,
since blend surfaces are traced there and the pass has no place in the ray-traced scene. Now any material whose
shader writes POSITION (a screen-space overlay, no world geometry) stays out of the TLAS, and is drawn over the
traced frame against the traced depth even under path-traced transparency, lit from the trace's light cache. The
lake view's veil row now matches raster (84 grey at the horizon in both). Under Ray Reconstruction the overlay is
drawn into the colour before the denoiser; a layer of its own is left for later if it smears.

## Haboob dust wall: as built (22 Nov 2026)

What changed from the design above, and why:

- Profile: the contract's exponential one (c = R / (Hs (1 - e^-3)) exp(-h / Hs), Hs = G / 3, none above G), mixed toward
  uniform to the top by 0.7 of the head share (the head is turbulent and well mixed; Simpson 1997).
- Billows inside the dust averaged away along the ray (a wall is only a few optical depths across), and changing them
  changed nothing on screen. They now erode the outline instead: the shape (how far inside the dust, across the map and
  up to the top) less the billow octaves of the detail texture, remapped (Schneider 2015), the inside kept at its
  density. The outline itself is domain-warped (Quilez): the map read up to 400 m off, a couple of kilometres apart,
  changing with height, so the face bulges and leans instead of standing as the map's smooth ring.
- Light: Wrenninge's octaves keep the forward peak in every order, so seen with the sun behind, the face came out at a
  sixth of a thick medium's reflectance: a dull grey. Now single scattering with the full phase plus the many
  scatterings by the similarity relations (van de Hulst; Joseph, Wiscombe and Weinman 1976): reduced depth f tau with
  f = 1 - a g, isotropic, scaled so a deep wall reflects the two-stream R = (1 - s) / (1 + s),
  s = sqrt((1 - a) / (1 - a g)). The sunlit face is now tan and bright, the shaded side sky-lit.
- March: a coarse log scan of the map (48 reads) finds where the ray meets dust, then 96 even steps of 30 to 150 m over
  that stretch only.
- Over the ground: the veil overlay marches the same function from the camera to the depth; under PT it draws over the
  traced frame, so raster and PT agree. The weather bench's haboob view now takes its sun from SkyClock (Phoenix,
  5 July, 14 degrees up) as the game does: with a hand-set white light the sky (which reddens the sun through the air)
  and the overlay (lit by the scene's light) disagreed. Over and above the horizon now match within a few per cent.
- Bench: --view=haboob, with dust_emission_scale 10 (a strong event: visibility under a kilometre in the head).
- 22 Nov, later: the wall steps back inside weather_dust_near (PhysXHaboobFront3D's billows), fading over the outer
  fifth of the cylinder and the top fifth of its height. The erosion's shape across the map is now the column's own
  depth (3 g/m2 to full), not a share of the largest column: with sand's heavier head that share eroded the wake and
  the dust over the ground near the camera away, so the ground under the wall showed through bare (sand's scout: its
  shadowed ground near black). The overlay's sun no longer counts SkyClock's dust dimming twice (atmo_sun_smoke).
- 22 Nov, round 2: the erosion fades inward (strength times 1 - 0.7 shape): eroded as deeply inside, the top read as
  holes punched into the dust rather than lobes standing out. The checker grain along the edges in earlier stills was
  the bench's 24 frames (each 4x4 sky cell drawn about once); at 192 frames it converges.

## Storm body: no mushroom cloud (22 Nov 2026)

The haboob bench's storm (core radius 1.5 km, 12 km tall) stood as a thin stem under a round, flat cap: a mushroom
cloud. Two causes. The body scaled with the core radius alone, so a small rain core made a narrow tower; a mature
cumulonimbus is about as wide as it is tall (5 to 15 km; Houze 2014, ch. 8), so the body's radius is now the core
radius or 0.3 of the height, whichever is larger (storm_body_at, wc_storm_body, and the tall column's reach,
storm_column_type / wc_storm_column). And the extinction returned nothing where the low cover was zero, which the
storm's cover gives only within a couple of core radii: the anvil, meant to fan out 7 radii downwind, was cut to a
round cap over the tower. The early out now keeps the storm's column. Seen from the side the anvil now spreads
downwind as a fan with billowed edges; raster and PT match.
- Then the storm's cirrus shield: centred 2.5 core radii downwind with a 3-radius spread, it now lay under the wider
  anvil as a streaked sheet, a collar round the tower. It now starts where the anvil body ends (4 to 6.5 body radii
  downwind, centred at 7), so the anvil thins downwind into cirrus (Lilly 1988), as the shield over a real storm.

## Sunset light on the mid and high layers (22 Nov 2026)

- The altocumulus' sun past their neighbours: the rest of the path out of the slab toward the sun was taken at the
  cloudlets' mean density, so a low sun's 7 km slant left every cloudlet dark. A broken layer passes light through
  its gaps: per cloudlet spacing (700 m) 1 - c + c exp(-tau_cell), raised to the spacings crossed (binary-mixture
  transport; Pomraning 1991, Barker and Davies 1992). Midday unchanged (within 1%).
- Each layer's sun through the air above its own height: the sky handed every layer the low base's sun; the mid
  (and wave) and high layers now take Bruneton's transmittance at their heights over the base's.
- Measured at a 4 degree sun, the clouds still dim as much as the sky does. The rest is the bench, not the clouds:
  its hand-set white sun lights the aerosol froxels (the first 1.5 km of haze, drawn over the sky in raster) at
  full strength, a grey veil over a sunset sky; with the veil off over the sky raster matches PT (5th/50th/95th
  percentile 21/31/49 against 22/30/47). The game drives the light from SkyClock (reddened, dimmed), as the haboob
  view now does. PT has no froxels over the sky: it lacks that first 1.5 km of haze (small at a clear sky's 40 km).
- Bench fix: the shafts view takes its sun from SkyClock under 10 degrees up (or with --sky-clock), as the game
  does; the haboob view uses the same helper (_clock_sun). The sunset altocumulus now read peach over a violet sky,
  raster and PT within a few levels (PT a little more contrast, without the near haze over the sky).

## Altocumulus in rows (23 Nov 2026, Paulo: "aligned rows")

The cloudlets came from one tile of the detail texture (2.4 by 3.6 km), and over a full sky the repeats lined up into
rows; Worley cells are also evenly spaced and alike, a lattice even without the repeat. Fixed with the standard
anti-tiling and clustering: the read warped (up to 450 m over 5 km) with each region on its own slice of the 3D
texture (Quilez, "texture repetition"), and the cover modulated by a two-octave noise (1.8 km, 700 m) so cloudlets
gather in groups with clear gaps, their fine-octave share varying by region (large rounded in one group, small ragged
in the next). Raster and PT agree; midday look kept.

## Lenticulars: smooth lens, crisp rim (23 Nov)

Docs declined a landscape frame where a near lens looked combed (streaks through the whole sheet) and stacked plates
showed as comb teeth. Lenticulars are laminar: smooth and glassy in photographs, striations only faint at the thin rim
(Ludlam 1980; Houze 2014). The fibre grain (0.3 to 1.7, stretched 6:1 along the wind) now acts only in the rim, at 0.75
to 1.25 and 2.5:1; the rim jitter is 10 m of lift read at 4 by 2.4 km (25 m at fine scale cut plate ends into teeth).
The rim is crisp from adiabatic droplets (Brenguier et al. 2000): the drops form on a fixed number of nuclei, so their
radius grows as the cube root of the water (10 um at 150 m past saturation, from 3 um), and the extinction as its 2/3
power, CPU and shader alike. Raster and PT agree; clouds tests pass.

## Virga and fallstreaks (23 Nov)

Ice crystals fall from the mid layer's thicker cloudlets at about 1 m/s (Heymsfield 1975, cirrus uncinus generating
cells) and sublimate in the drier air below. In subsaturated air a crystal's radius squared shrinks linearly with the
fall, so the trail's extinction tapers linearly to nothing at the fall length L = 330 m / (1 - s_ice), s_ice = 1.1 RH
at half the base height (250 m to 3 km). The wind changes under the layer (the mid layer's wind against the low wind),
so a crystal d metres down has drifted (du/dz) d^2 / 2v from its cell: the hooked trail (Marshall 1953, "Precipitation
trajectories and patterns"). Each sample follows that parabola back up to its cell and takes that cloudlet's density
(so the streaks keep the grouping and their fine streaks bend with the hook). Only glaciated layers shed much (base
colder than about -10 C; 12 % at warmer bases), and some regions of cells, not all. `cloud_virga` (shader, default 1)
scales it. Faint from the ground under a fair sky, as in photographs; best seen side on from high ground or at a low
sun. Raster and PT agree; clouds tests pass. Not in the shadow bake (optically thin).

## Ridge cumulus drawn as a thunderstorm (23 Nov)

A docs still with clear weather (landscape --weather=clear, June, 10:30) showed a dark grey tower with a round top
over the trees. The ridge cumulus (WeatherMap3D._update_ridge_clouds: fair-weather cumulus over crests where the
morning upslope winds meet, Banta 1990) and young fire clouds ride the storm list to raise the cover round them, and
the cumulonimbus body (round 9) took every storm in that list as deep convection: a 0.6 cover ridge cloud grew a 7 km
tower with an anvil and cirrus shield. Storms now carry a deep share (Storm::deep, State::storm_deep,
cloud_storm_deep): 1 for add_storm(), 0 for ridge cumulus, a fire cloud's pyroCb share for fire clouds. Only the deep
share has a tower, anvil, tall column and shield; the cover raise is unchanged.

## Contrails (23 Nov, Paulo: virga, contrails, sun dogs in that order)

Formation by the Schmidt-Appleman criterion (Schumann 1996): a trail forms below T_LM = -46.46 + 9.43 ln(G - 0.053) +
0.72 ln^2(G - 0.053) C (G about 1.5 Pa/K at 250 hPa, scaled by pressure), raised a little with humidity; the air's
temperature from the weather's lapse rate with the tropopause's -56.5 C floor, so a warm summer airmass gets fewer.
Humidity over ice at cruise level: a mean of 0.5 + 0.4 RH(ground) with a 60 km noise of +-0.4 (ice-supersaturated
regions over roughly a sixth of the sky; Gierens et al. 1999), raised in the high layer's moist patches. Subsaturated
over ice: the trail sublimates in 10 s to 5 min (a short line behind the aircraft); supersaturated: it persists up to
40 min, spreading about 1 m/s (shear, turbulence) with its ice growing (optical depth 0.1 to 0.5; Schumann 2005,
Heymsfield 2010), drifting with the wind at 10.5 km (State::contrail_wind). Flights are procedural: 12 slots round
the camera's 40 km cell, each flown every 20 minutes on a hashed straight track at 9.5 to 12 km, 240 m/s;
cloud_contrail_traffic scales how many slots fly (0 for a world without aircraft). Each pixel evaluates 36 tracks
analytically (no march): the age where the ray meets the track's level, the lateral offset after the drift, a
Gaussian column blurred to the pixel's footprint. Lit as the cirrus. Raster and PT agree; clouds tests pass.

## Sun dogs and tangent arcs (oriented ice crystals)

Technique: the minimum deviation of a 60 degree prism in the Bravais effective index (Bravais 1847, Tape 1994
"Atmospheric Halos", Greenler 1980 "Rainbows, Halos and Glories"). A crystal whose axis is fixed in space bends
light as a prism of index n' = sqrt(n^2 - sin^2 b) / cos b, b the ray's angle to the axis, so the bright edge sits
at D_min = 2 asin(n'/2) - 60 deg measured in the plane normal to the axis.

- Plates float with their c axis near vertical (wobble about 1.6 deg): their minimum lies at the sun's height,
  22 deg out at a low sun and further as it climbs, so the sun dogs (parhelia). They vanish past about 61 deg sun,
  where n' passes 2.
- Columns float with their c axis horizontal, every bearing: at each view the axis normal to the sun-view plane
  matches, weighted by the density of bearings that give it; the upper and lower tangent arcs, the gull wing over
  the 22 deg halo at a low sun.
- Dispersion from ice's index for red, green and blue (1.307, 1.311, 1.317): a sharp red inner edge, a bright core
  falling off outward and a faint white tail.
- Added to the cirrus sheet's single scattering beside the random 22 and 46 deg halos, scaled with them; the
  strength is cloud_parhelia_strength (0.03 of the beam for plates, three times that for columns).

Bench: weather --view=shafts --sun-up=12 --cover=0.02 --high-cover=0.7 --fov=100 (the tangent arc: add
--cam=0,60,0,0,637,-1000). Raster and path traced agree.

## Storm towers: silver rim and turret relief (23 Nov)

Two faults on a storm tower seen against the sun or on its shaded side (r28): a flat dark cut-out with no rim, and
no relief between its turrets.

- Silver rim. The tower's edge went from nothing to its full 0.1 per metre in a few metres, so the zone at an
  optical depth near 1, where forward scattering makes a silver lining (Bouthors et al. 2008), was far under a pixel.
  Real cloud edges carry a transition zone of evaporating droplets in entrained air (the "twilight zone", Koren et al.
  2007; the subsiding shell, Heus and Jonker 2008). The tower and each turret now have a tenuous shell
  (cloud_storm_shell 120 m deep, cloud_storm_shell_density 0.0015 per metre, torn into wisps by the shape noise):
  seen edge-on it is near optical depth 1, so near the sun it glows. Wider (300 m) blurred the outline into a haze.
- Turret relief. The ambient light read the cloud 100 m straight up, so a tower's whole wall, under more tower, took
  one flat tone. Sky visibility now comes from four density probes over the upper hemisphere at
  cloud_sky_occlusion_reach (250 m): up, and 35 degrees up toward the camera and either side (ambient occlusion from
  a few density probes, as production volume rendering and Nubis Cubed estimate it). Crests see sky, creases do not.
  It helps every cumulus too: brighter crests over darker bottoms in the towers view, raster and path traced alike.

Bench: weather --view=shafts --sun-up=18 --cover=0.15 --high-cover=0 --wind=1 --storm=-3000,-20000,2500,30,10
--fov=70 (backlit), --view=towers (relief); A/B with --sky-params=cloud_sky_occlusion_reach:0,cloud_storm_shell_density:0.

## Lenticulars: crisp rim, separate plates (24 Nov; docs: soft near rim, plates without sky between)

- **Droplet count.** The lens's droplets were a fixed 10 um at 150 m of lift, which at its water is some 30 per cm^3.
  Wave clouds carry 100 to 300 (Heymsfield and Miloshevich 1993), so the radius now comes from the water over a fixed
  150 per cm^3 (adiabatic: r^3 = LWC / (4/3 pi rho_w N)), about 6 um inside and 2 um at the edge. The extinction nearly
  doubles and the lens turns opaque within metres of its edge: a near lens has a defined rim, not a soft fade
  (wc_wave_sigma(), wave_extinction_at() on the CPU).
- **Analytic edge.** The lens march places the edge between samples, at the linear crossing of the lift past
  saturation, and counts only that share of the interval (an analytic coverage instead of a whole fine step).
- **Plates.** The dry sheets of a pile are 5 K drier (was 3) and their gaps stay open through the lens up to 900 m
  of lift (closed from 120 m before), so a pile reads as plates with sky between them, each with its own ends. Seen
  from below they overlap; from the lens's height they separate.

Bench: weather --view=lenticular (far), --cam=9000,300,11570,5000,4800,11570 (under a near lens),
--cam=17000,3600,11570,3150,4000,11570 (the pile from its own height).

## Lenticular rim from below: measured (24 Nov; docs: rim still soft, plates combed)

A column through the bench lens (WeatherMap3D.get_wave_cloud_density_at, z = 8000, every 250 m): the optical depth
straight up rises from 0 at the outline to 4 about 1 km in (0.4, 1.2, 1.9, 3.1, 4.0), peaking near 5.7 in the middle;
the lens is about 500 m deep, its extinction up to 0.027 per metre (0.25 g/m3 at 150 droplets per cm^3). The lift past
saturation grows about 0.15 m per metre inward, so the water and the depth both grow from zero over that kilometre.
Seen from below the edge is therefore optically thin for about a kilometre, a translucent taper (where the
iridescence shows); edge-on, along kilometres of lens, it is opaque at once and crisp. Tried and dropped: a sharper
moist layer (exp(-d^8)) and smooth rounded plate sheets 350 m apart; neither sharpened the rim, and the plates read
worse. A crisper rim from below needs a steeper lift at the outline or more water than the lift gives, which the
physics here does not support without an artistic edge term.

## Lenticular rim: the moisture rides the streamlines (24 Nov; Paulo: steeper wave crests)

The cause of the soft rim above was the moisture, not the lift. Long's model (Long 1953; Durran 1986, "Mountain waves",
in Mesoscale Meteorology and Forecasting) has each streamline carry its upstream properties: air at height z, displaced
by eta, came from z0 = z - eta. The dew point depression was read at z itself, so the moist layer stood still while the
wave lifted the air through it, and the lens saturated level by level from its outline (the kilometre-wide translucent
taper). Now it is read at z0 (wave_extinction_at() on the CPU, wc_wave_extinction_l() and march_wave() on the GPU): the
moist layer is lifted with the air, so the whole layer saturates together where the lift first exceeds its deficit,
the lens reaches its full depth within metres of its edge (a crisp rim from below as well as edge-on), and its top and
bottom follow the streamlines (the smooth, almond outline of photographs). The plates' sheets are read at z0 too, so
they bend with the wave instead of cutting it at fixed heights.

Cost: the layers' cover noise is not read per sample. The layers vary over kilometres, so their moisture is read once a coarse step at its xz (wc_wave_layers()) and only the height part
(the layer weights and the temperature at z0, wc_wave_depression_l()) per sample; the sun and sky probes reuse the
step's read. Bench lens 102 s against 107 s before (lavapipe, 48 frames): no extra cost.

## Sky under TAA and temporal upscalers: accumulate unjittered (24 Nov)

The reprojected sky (sky_reproject.glsl) kept its history in the jittered view, so with TAA, FSR2 or DLSS on every frame
resampled the whole history by the jitter's step: a sub-pixel shift that even the Catmull-Rom read softens, compounding
over the 192 frames the accumulation runs. Under TAA the clouds lost their edges and billows (horizontal gradient energy
1.13 without TAA, 0.78 with it). Now the accumulation is in the unjittered view (the jitter taken back out of P[2][0]
and P[2][1]), so a still camera reads its history at the same pixel centres, untouched. The output goes out unjittered
under the TAA resolve (which keeps jittered frames as they are: an unjittered sky is the same image every frame,
1.04) and, for a temporal upscaler that is told the jitter (FSR2, MetalFX temporal, DLSS), is read once at this
frame's jitter in a second pass (the sign checked: the other sign measured softer under FSR2). The 4-pixel checker in
the PC stills (DLSS on) is likely this; to be confirmed on the PC. Path traced (no jitter) is unchanged.

## Sky light under the clouds: a cloud ambient occlusion map (24 Nov; Paulo: dense clusters should darken the ground)

The cloud shadow cut only the sun. The sky light on surfaces (raster's ambient and reflections, and the path tracer's
bounces that leave the scene) read the radiance map, the sky as the camera sees it, so ground under a cluster the
camera saw from the sun kept the full blue sky fill. Technique: a cloud ambient occlusion map, as Unreal Engine's sky
light Cloud Ambient Occlusion (a top-down map of how much sky each spot sees through the clouds). Here it is baked
with the light grid (WeatherMap3D._build_cloud_sky_map(), the same 32 km box, 256 m texels): each column's optical
depth (the grid's extinction summed up, plus the mid and high sheets and wave clouds) and its mean height; for 32
cosine-weighted directions from the ground, the slant depth where each meets the cloud, the two-stream diffuse
transmission 1 / (1 + 0.1125 tau) as the cloud shadow uses, averaged. Published as weather_cloud_sky_map and
weather_cloud_sky_rect (WeatherMap3D.cloud_sky_occlusion, on), bound to the forward clustered scene shader (set 0,
bindings 25 and 26) and to the path tracer (rt_params 97 to 99, bindless). Both take a point's visibility against the
camera's, at most 1: the radiance map already holds the clouds over the camera.

Measured: under scattered cumulus the map reads 0.42 at the darkest; under an isolated cumulus the sky it hides is a
cone of some 20 degrees, a tenth of the cosine-weighted sky, so the ground's darkening there stays the sun's (the
physics: cumulus shadows are the sun cut). Under a storm (0.18 to 0.23) the fill drops by a few percent of the ground's
brightness at 7 km in the bench (path traced 2%, raster 1.3%: the path tracer's sky share is larger). Under a full
overcast the camera is under it too and nothing changes, as the radiance map is already overcast. Per direction in
the path tracer (the cloud along each ray against the camera's) was tried: capped at 1 it biased the mean dark, and
uncapped it would light single rays by the map's bright cloud many times over; it uses the same hemisphere ratio as
raster.

## Cloud shadow to the horizon: a far cascade from the column map (24 Nov; bug: far ground sunlit under an overcast)

The cloud shadow map (the sun's projector) spans 6 km round the camera; past it the sun was uncut, so under an overcast
the ground from about 3 km to the horizon lay in full sun. Technique: a coarse far cloud shadow past the detailed one,
as engines extend a cloud shadow map over a large extent at a low resolution. It is read from the cloud sky map's
columns (32 km, 256 m): where the sun's ray from the point reaches the column's mean cloud height, the slant depth
tau / sun.y and the same two-stream transmission the near map stores. The near map holds where it reaches and blends
into the far one over its outer tenth (no seam); past the column map (16 km out) the clouds' mean (the map's last mip
of the transmission straight up, so scattered cloud is not darkened as a deck). Raster (directional_cloud_projector(),
also sun_visibility()) and the path tracer (lights_directional_projector_color()) read it alike. Checked: the near
ground and the sky are bit-identical to before; the overcast bench's sunlit band at the horizon is gone in both, and
distant cumulus now shade the far fields. Not yet: the froxel fog's and the path tracer's volume beam past the map,
and the Mobile renderer.

## Sky reflection map: time-sliced cloud pass (29 Nov; Paulo: speed first)

Measured on the cloud bench (clouds_wide, 640x360, raster): the sky took about 930 of 990 ms a frame, and empty sky is
cheap (with no cloud cover the cloud passes cost 160 ms), so skipping the air between clouds would gain little. Two
thirds of it was the radiance map's half-resolution pass (256 x 256 octmap texels, every one marched through the
clouds every frame, while the view's own pass is reprojected and marches a sixteenth of its pixels a frame).
Technique: time slicing of the real-time sky capture, as Unreal spreads its sky light real-time capture over frames
(and Frostbite updates its sky probe over several). In real-time mode the half-resolution pass now draws into its own
texture, kept between frames (it used to share the radiance map's mip 1, which the filter overwrote every frame), one
band of rows a frame (rendering/reflections/sky_reflections/realtime_time_slices, 4; 1 is the old behaviour). The
full-resolution pass, the atmosphere's quarter-resolution pass and the filtering still run every frame. The whole map
is redrawn at once when what it sees jumps: the material, the exposure baked into it (2%), the camera (50 m) or the
sun (0.5 degree). Result: radiance map 652 -> 312 ms, frame 1028 -> 784 ms. A still view comes out the same (raster
max 10/255 on 25 pixels near the horizon, where the aerial perspective reads the map; PT within its noise); with
the clouds moving the map trails by up to 3 frames, some 0.01 degree for a cloud drifting at 10 m/s 3 km off, far
under one of its 0.7 degree texels.

## Far cloud shadow in the air (29 Nov; the cloud shadow's "not yet")

The far cloud shadow (24 Nov) reached the ground and surfaces, not the air. Two gaps, both under an overcast:
- Path tracer: the haze's sun beam (lights_directional_projector_beam(), the traced aerosol's in-scattering) was 1
  outside the 6 km cloud map, so haze kilometres out glowed as in full sun. It now takes the far beam past the map
  (blended over its outer tenth as the surfaces' far shadow): exp(-tau / sun.y) over the cloud sky map's column the
  sun's ray reaches (lights_cloud_far_beam()); past the column map (16 km), the clouds' mean diffuse transmission
  (the map keeps no mean of the beam; under a deck that is lighter than the beam, for broken cloud close).
- Raster: past the froxels (1.5 km) the air is the exponential fog coloured by the sky's radiance map (aerial
  perspective), and that map's air was drawn without the clouds' shadow (the shadow march costing too much there).
  The map's air now reads the shadow from the cloud shadow map, one read a step and the cover's mean past it, as the
  view's own sky does when the map is present (atmo_radiance_shadow_steps, 12; 0 is the old behaviour). The ambient
  the map gives under an overcast drops with it.
The froxel fog itself stays within the near map (its length is 1500 m against the map's 2.4 km before its blend).
Measured (clouds_wide, cover 0.85, 640x360): horizon band raster 60 -> 53, PT 78 -> 58 (the PT's white far haze
under the deck is gone and the two now agree); with cover 0.3 raster within 2/255 (6 on the ground). Cost within the
bench's noise.

## Cumulonimbus and cumulus shape (29 Nov; a storm-approach frame read as built shapes)

Faults: the tower a straight-walled cylinder widening upward, its base on a flat disc (the shelf ring), no rain shaft
to the ground, the anvil a round lid; near cumulus with furry cotton-wool edges and hard cut bottoms.

References: WMO International Cloud Atlas (cumulonimbus calvus/capillatus, incus, arcus, praecipitatio, flanking
line); Doswell 2001 (supercell morphology: flanking line on the rear flank, anvil sheared downwind at the
tropopause); Fujita 1985 (downburst rain foot); Schneider, Nubis Cubed (Advances 2023: billowy cumulus edges, wisps
only where the cloud dissolves).

Built:
- Tower: tapering updraft, broad low down and narrowing to a domed top (0.95 to 0.68 core radii), its radius wandering
  round the axis and up it by three low harmonics; sixteen cauliflower turrets set on the wall, smaller higher up,
  and an overshooting top, all blended as metaballs (Wyvill et al. 1986; summed fields, so turrets fuse with fillets
  instead of reading as balls on a column). Widening upward it stood as a column under a lid.
- Flanking line: three towers stepping down (0.55, 0.40, 0.25 of the height) from the main updraft along the rear
  flank, across the storm's motion and a little behind it.
- Anvil: fans out downwind from little wider than the tower's top (half width 1.1 radii growing 0.45 per radius
  downwind) and overshoots less upwind (0.9 radii): a sheared wedge, not a round lid. Seen with the wind toward the
  camera any anvil is overhead; a side view needs the wind across the view (the bench's --storm-wind-turn).
- Shelf: kept close under the base (leading edge 1.3 radii) and to the front's middle (about 45 degrees each way),
  with a lumpy underside; wider and further out it read as a plate seen level from afar.
- Rain shaft: lit at a quarter of the sky's light under the shield (the storm's darkest part), its edge feathered
  and wandering, and spread into a rain foot over the lowest third of the fall.
- Cumulus: the detail's domain warp at a quarter for cumulus (it drew billows into strands, the fur), billows from a
  third of the way into the base, the base's softness 7% of the height (was 4%) and the flat-base lift 70 m (was 120).

## Wind-drawn cloud, fibrous anvil, lumpy cumulus base (30 Nov; a stormy reference clip and the storm scout)

- Wind-drawn cloud (`WeatherMap3D.cloud_wind_stretch`, 1): in a strong wind the boundary layer's cloud streams out
  along it: cloud streets and wind-row stratocumulus run 2 to 4 times longer than wide in winds of 10 m/s and more
  (LeMone 1973; Etling and Brown 1993, boundary-layer roll vortices). The low cover noise, the shape noise, the
  cumulus cells and the detail are read in a frame squeezed along the wind (`wind_stretch()`, `wc_stretch`), from
  none at 5 m/s to 2.5 times at 15 m/s; the stratocumulus cells' own sc_roll already did this for their cells.
- Anvil detail: the anvil is ice (cirriform), so its erosion is the fibrous kind, not billows; billowed, its
  underside read from the side as one smooth grey lump.
- Lumpy cumulus base: the thermals feeding a cumulus reach the condensation level unevenly, so its underside
  undulates under the coarse billows (two scales, 100 to 400 m and half that, up to 220 m deep, measured from the
  cloud's own sagged base) instead of lying on one plane. One flat plane read from below as a textureless grey lump;
  90 m dents from b0 missed the sag of a big cumulus and did not change the light enough. Not the scud under it, the
  shelf or the storm's body.
- Shelf top: ragged and softer (the noise moves it by 0.3 of its height, the fade over its top 45%): flat and
  sharp, the shelf seen side-on from afar read as a plate at the tower's foot.
- Virga as fibres: the fall streaks thresholded into separate trails (Heymsfield 1975: trails of single generating
  cells, tens of metres to a few hundred across), narrowing as they fall (only the cloudlet's thicker middle still
  sheds further down). Spread evenly each cloudlet hung over one smear its full width.

## Storm tower cost: turrets out of reach in height (30 Nov; Paulo: further optimisations)

Each storm tower is a metaball sum (Wyvill et al. 1986) of a tapering wall and seventeen turrets, evaluated for every
cloud sample near the storm. A turret's field (1 - (0.7 x)^2)^2 is exactly zero past x = 1/0.7 of its radius, and its
edge shell past 1 + shell/radius, while the distance x is never less than its height part alone. So a turret whose
height is out of that reach is skipped before its bearing, its lumps and its trig: at any one height most of the
seventeen. Exact: the storm-approach frame is bit-identical (pixel difference 0), and the sky pass is about 4%
faster on the software renderer (res_buffers 570 to 545 ms, two runs each). On a GPU the saving is coherent, since
neighbouring pixels sample similar heights.

The flanking line's towers were gated at 1.3 of their radius, but a tower reaches about 1.9 (its widest turret's
offset plus its radius, plus the edge shell): the gate cut their outer turrets off in flat vertical faces. Gated at
the full reach now.

## Dark bases and crisper crests: Nubis's in-scattering probability (30 Nov; Paulo: further improvements)

Schneider's Nubis (SIGGRAPH 2017 Advances, the slides on dark edges and bases) scales the multiply scattered light
by an in-scattering probability, the product of two terms:

- depth: 0.05 + pow(density, remap(height, 0.3, 0.85, 0.5, 2.0)). Light has had room to scatter many times only some
  way into a cloud, and the exponent climbs with height, so the edges of crests and turrets darken more sharply
  than the soft flanks lower down.
- vertical: pow(remap(height, 0.07, 0.14, 0.1, 1.0), 0.8). Less light scatters into a cloud from below, so the bottom
  of each cloud is dim: the dark flat base under a sunlit body.

We had the depth term only, at one exponent (on the envelope profile, floored at 0.25). Both terms are now in the
diffuse field, the height being the fraction of the cloud type's depth over its base. The sky light and the bounce
stay as they were, so a base in shade still reads the ground and sky light under it.

## Far cloud edges: the long steps search with the cheap sample (30 Nov; Paulo: cleaner edges)

Schneider (Horizon Zero Dawn, SIGGRAPH 2015 Advances) marches with cheap samples, the base shape alone, and on
reaching cloud steps back and switches to full samples. Our long steps read the eroded cloud instead. Since the
erosion only takes density away, the base shape is a superset of what the short steps see, and a long step that
landed in a thin eroded edge (far away a long step is hundreds of metres) found it only some frames: the far edges
and thin crests were a stipple the reprojection took many revisits to settle. The long steps now read the shape
without its erosion (and skip the detail reads in the clear air round the clouds); only the short steps read the
detail. A hit after a run of short steps goes back no further than where they ended, so a hole the erosion opened
inside the shape is not walked twice.

Storm-approach frame after 48 frames (3 revisits a pixel): visibly less grain on far edges and tower crests, high-pass
RMS over the clouds 5.2 to 4.6 (192 frames of the old march: 2.9), the clouds about 2% brighter (thin edges that were
missed now drawn). Cost within the run-to-run noise of the software renderer (res_buffers 531 to 560 ms in one A/B,
whole frame 1202 to 1161 ms in another). The grain left over the faces is the light march's, not the edges'.

## Grain over far cloud faces: measured, not changed (30 Nov)

Storm-approach frame after 48 frames, high-pass RMS over the clouds 4.63 (192 frames: 2.86, so most of it settles
with the reprojection's revisits, about 3 s at 60 fps on a still view). Tests with the sky parameters:
cloud_steps 256 gives 3.79 at twice the frame time; cloud_surface_occlusion 0 gives 3.78 but flattens the crests
(the near billows' shading of the scattered light is the detail itself); cloud_sky_occlusion_reach 0 gives 4.57.
A storm core is about 0.06 per metre, so one 70 m short step goes from clear to opaque. Bounding each short step's
optical depth to 0.5 (adaptive ray marching, Munoz, "Higher Order Ray Marching", CGF 2014) gave 4.26 at 15% more
frame time: not kept. The mottling left on the far flanking towers at 192 frames is their billows at about three
pixels, real detail. Next if wanted: a cheaper estimate of the near shading than two eroded samples per step.

One read at the midpoint of the first 64 m toward the sun (128 m footprint) in place of the two near reads: 6% faster
frame, but the grain rose to 5.23 (from 4.63): the coarser read swings more with where the view step lands. Not kept.

## City skyglow on clouds (30 Nov; waiting on Paulo's pick)

Research and the recommended build: [skyglow.md](skyglow.md).

## Clouds sheared by a ridge cumulus' own base (2 Dec 2026; docs hero aerial)

- **Fault.** Over the mountains the hero frame showed a cumulus cut by a straight vertical wall, a flat grey disc under
  it, and a dark flat lens floating under a dissolving cloud. With upslope_winds off all three went away, so the ridge
  cumulus were the cause.
- **Cause.** A ridge cumulus sets its own base (ground plus half the lifting condensation level over its crest), here
  kilometres above the map's 990 m, and base_at() levels the sky's base to it over about a shield radius. The single
  clouds (cells_at) measured their height from the base at each sample, so a cloud straddling that step was sheared:
  part of it lifted by the step (the wall), its lower part left as a slab (the disc, the lens).
- **Fix.** Each cloud reads the base, and the cloud type (which storms and ridge cumulus also raise), at its own
  middle, so the whole cloud has one base and one height. The early-out bounds take the range of bases and the highest
  type within the cells' reach (three cells), and the march's top reaches the type each storm raises. Ridge cumulus
  raise the type to a congestus (0.8, a cloud as tall as the layer) instead of a cumulonimbus' 0.9 (three times it):
  they have no tower or anvil (deep 0). A fire cloud goes from 0.8 to 0.9 as it goes deep.
- **Result** (hero aerial repro without trees, 960x540): the wall and the disc are gone; the central cumulus is one
  cloud on one base.
- **The dark lens** under a dissolving ridge cumulus (not the flat-base stretch: tying that to the cloud's life changed
  nothing). Probed with the bench's `--cloud-ray=X,Y,W,H` (the density along one pixel's ray): it was the deck, the
  stratiform layer a storm spreads round its core, drawn under a cumulus-type cell that has none. A congestus or a
  ridge cumulus has no shield or anvil to spread (WMO International Cloud Atlas, cumulus congestus; deep 0 here), so
  the deck now gives way under storms of cumulus type (below 0.85), over the same Gaussian reach as their cover, on
  the CPU and GPU alike. The lens and the wisp of deck over it are gone; cumulonimbus keep their deck.

## Passing shower (2 Dec 2026; vegetation shot)

- `WeatherMap3D.add_shower(position, radius = 1300, rain_rate = 12, lifetime = 1500, age = 0)`: one convective cell
  under a cumulus congestus (type 0.8), no tower, anvil or shield (deep 0), no downburst outflow, drifting with the
  steering wind as storms do. Its rain draws as the storms' curtains under the base from afar.
- Data:
  - Radar-tracked convective cells carry rain above 1 mm/h over an effective radius of 2 to 4 km, with peak and size
    growing with duration (Moseley, Henneberg and Haerter 2019, from LES tracks matched to radar detection limits).
  - A cell is counted from 40 dBZ, about 12 mm/h by Z = 300 R^1.4, and a single cell lives 25 min on average
    (Goudenhoofdt and Delobbe 2013, Belgian radar).
  - Rain falls off from the core roughly exponentially (von Hardenberg, Ferraris and Provenzale 2003). The map keeps
    its Gaussian core for every storm; its 1/e radius of 1300 m puts the 1 mm/h edge 2 km out.
- Not measured: no figure for a single shower's cloud fraction was found, so the core's cover is 0.85 (near solid, as
  photographs of single showers show).
- A smaller radius gives a narrower shaft; a few hundred metres is below what radar resolves as a cell.

## A shower's shaft from a dry eye (2 Dec 2026; vegetation's bamboo shot)

- **Fault.** A 500 m shower (add_shower) 1.8 km ahead darkened the deck but drew no rain shaft, only a hairline.
- **Cause.** The shafts' curtains threshold three noise octaves at 1.2 km, 400 m and 130 m, sized for storms a few
  kilometres across. A shower's whole core (about 900 m) read a single value of the coarse octave, and below the
  threshold the shaft was cut away except for a sliver.
- **Fix.** Under 1 km of radius a cell's curtains scale with it (radius / 1000), so a shower keeps several sheets with
  gaps between them. Storms of 1 km and more are unchanged. No measured spacing for a single shower's curtains was
  found. The proportion keeps the storms' look, which came from photographs of shafts.
- **Bench.** Weather `--view=clouds_wide --cam=0,2,0,0,200,-2000 --shower=0,-1800,500` (new `--shower=x,z[,R]`, aged
  10 min). The shaft is drawn by the same functions in the sky and in the distant-shafts pass over the scene, from
  1.5 km out.

## A storm's shaft leans by the shear, not the wind (2 Dec 2026; the bamboo shot again)

- **Fault.** After the curtain fix the bamboo shot still drew no shaft, and the sky bench showed none under the shot's
  0.65 deck either.
- **Cause.** The shafts leaned by the ground wind over the drops' fall speed (7 m/s), so at 7 m/s the drops of a 1.5 km
  base landed 1.5 km downwind of the cell. In the bamboo view the wind blows toward the eye: the shaft hung from 1.8 km
  out at the base to 300 m at the ground and crossed the view only above about 42 degrees, out of the frame. It also
  landed 1.5 km from the rain the ground gets (WeatherMap3D puts a storm's rain under its cell).
- **Physics.** Each drop falls with the air round it, and the cell rides the steering wind (get_cloud_steering, the
  log profile at 1 km). Against the cell a drop drifts by the difference between the wind it falls through and the
  cell's motion, so the trail slopes by the shear alone (Marshall, "Precipitation trajectories and patterns", J.
  Meteor. 10, 1953). The virga already lean this way (low wind against the mid layer's).
- **Fix.** New `cloud_storm_slant`: the mean of the log profile from the ground to the base, u10 (ln(H / z0) - 1) /
  ln(10 / z0), less the steering wind, over 7 m/s. At 7 m/s over grass (z0 0.03 m) with a 1.5 km base the foot
  trails about 150 m upwind of the cell, so the shaft hangs under its cloud and lands on the ground's rain. Snow keeps
  its 3.5 times longer trail. `cloud_rain_slant` (the ground wind's, for the virga and the lake bands, which are tied
  to the ground) is unchanged.
- **Seen.** Sky bench, the bamboo weather (cover 0.65, type 0.3, scale 15000, sun 12 degrees up), eye 0.42 m up, a
  500 m shower 1.8 km out: the shaft now stands in the frame and darkens the horizon behind it by about 20%. Looking
  toward a low sun the air in front glows and the shaft's own light (the sky's light under its shield) is near the
  darker sky's, so a shower this close reads as a grey veil over the horizon rather than a hard column; a 500 m
  shower 1.8 km away also spans about 30 degrees of the view.

## Reprojection off was never off (3 Dec 2026; the bamboo shot's light boxes)

`cloud_reprojection = false` took the CLOUD_REPROJECTION define out but cut `"half_res_reprojection, "` from the
render mode, which ends `half_res_reprojection;`: the cut never matched. So every sky with it off still drew a
sixteenth of its pixels a frame at full resolution and reprojected the rest, with a march start fixed per pixel
(the define's per-frame step was gone): a 4-pixel lattice at cloud edges, and over short clips straight-edged
boxes where slots had not filled in (the light rectangles by the sun in the bamboo shot). Now the cut takes the
render mode's last entry with its comma, and the scattering model's quarter pass is added after
`render_mode use_half_res_pass` either way. Sky bench, raster, low sun behind a stratocumulus deck: edge
high-pass 4.94 before, 2.34 after (2x supersampling had given 2.71); the path-traced frame matches.

## The storm hero's streaks, cumulus bottoms and base (3 Dec 2026; a docs storm-approach frame)

Four faults in the docs' storm hero (landscape bench, storm 17 km ahead, sun 16:30 in July, 960x540 repro):
- Diagonal, even banding top left: the cirrus sheet's fibres were read at the mip of the ray's own footprint, but a
  pixel seen at a slant covers 1 / cos(angle to the sheet's normal) more of the sheet (ray differentials; Igehy,
  "Tracing Ray Differentials", SIGGRAPH 1999). Under-filtered, the fibrils aliased into parallel bands. Both fibre
  reads now take that slant factor (capped at 20). At 960 wide they read as soft fibres, no comb.
- Round cumulus bottoms: a base sag of up to 150 m and base lumps up to 220 m deep. Measured: cumulus bases are level
  to tens of metres over a field (Stull, Practical Meteorology 2017, ch. 6; WMO International Cloud Atlas, cumulus:
  base "nearly horizontal"). Now BASE_SAG 40 m and lumps 50 m, under 90 m together; the CPU mirror and the march's
  early-out follow.
- The flat disc under the tower: probed with the landscape bench's --cloud-ray (now several rays and runs of cloud)
  and the new --cloud-side side view. It is the storm body's own flat base at 1500 m, seen from below at 2.8 degrees
  through 17 km of air, the tower being widest low down. Removing the outflow (no shelf) did not change it. Lighting
  the base by the ground in the cloud's own shadow (cover over the point instead of the sky's mean) changed 154
  pixels by at most 16/255, so it was not kept: the disc's tone is the air in front, not the cloud's light.
- Fair-weather white tower: a sunlit cumulonimbus top is white by measurement (deep convective clouds, optical depth
  over 100, reflect about 0.9 and are a standard bright calibration target), and 17 km of haze lifts a dark base
  toward the horizon's grey (Koschmieder: contrast falls as exp(-3.912 d / V), about 19% left at 17 km with 40 km
  visibility). The faint rain shaft is the open point (owned by the precipitation shafts, not the cloud shape).

## The rain shaft's light under the shield (4 Dec 2026; the storm hero's faint shaft)

The shaft's extinction is measured (Atlas 1953, sigma 0.31 R^0.67 per km): 40 mm/h gives 3.6 per km, so a core
a few km across is opaque and its visibility is set by its own light against the sky behind it, then by the air
in front (Koschmieder, about 19% of the contrast left at 17 km with 40 km visibility). That light was the sky's
under-cloud light cut to an unmeasured quarter under the storm's shield. It is now what comes down through the
storm cloud: the two-stream diffuse transmission 1 / (1 + 3/4 (1 - g) tau) (Bohren 1987), g 0.85 as the cloud march
uses, at tau 100, where deep convective clouds become radiatively invariant (Doelling et al. 2013, IEEE TGRS 51(3),
which classes deep convection from tau 70): 0.082 of the sky's light at the core, a third of the old quarter. Snow
shafts keep three quarters (no measurement of the light inside a snow shaft found; documented and skipped).
Weather bench `--view=shafts --sun-up=18 --cover=0.15 --high-cover=0 --wind=1 --storm=-3000,-20000,2500,30,10
--fov=70 --raster`, 960x540: the shaft under the tower darkens by at most 4/255 (backlit, its light is mostly the
sun's forward scatter); nothing else changes. The path tracer's camera rays run the same sky shader.

## A click on the cloud bases (3 Dec 2026; the home page's valley loop)

In the docs' valley loop every cloud's shaded underside brightened by about 9/255 in one frame (frame 122 of 264;
a smaller step at 248), and far bases read lighter and flatter than near ones. Two hard edges in the cloud light
grid (the baked optical depth toward the sun, Nubis Cubed's light voxel grid):
- In time: each new bake (every 4 s of game time) replaced the old at once, while the clouds had evolved since the
  old one was baked. Now the new bake fades in over 1 s (kLightGridFade) with the old one still read and blended,
  as probe and voxel lighting updates are blended over frames instead of swapped. Two textures take turns, so the
  one fading is never rewritten. Skipped when the box's levels change (the old reads would not line up).
- In distance: the grid spans 32.8 km round the camera. Past it the light march stopped after its doubling steps,
  some 2 km toward the sun, short of a big cloud's top behind its base. It now carries on to the cumulus layer's top
  (light_march_to_top(), up to 8 more doubling steps), and over the box's outer tenth the grid hands over to that
  march (and the bounce fades), so no line rings the camera.
Sky bench, 35 degree sun, cumulus out past the box: far bases within 4/255 of before (the effect is small in a still
with a high sun); path traced frame matches. The fade is checked in code; the loop's re-render on the PC is the
moving check.

## Even bright rings round every deck patch (4 Dec 2026; the bamboo shot, both modes)

Backlit (sun 12 degrees up behind the deck), every patch of the stratocumulus deck had an even bright rim of one
width with a sharp inner edge and a flat tone inside, on every side. Cause: the deck's cells were made dense through
their middles by min(3 d, 1) on the remapped density, so a cell's density rose over the outer third of its remap and
then stood flat: a flat-toned disc inside a rim of constant width (only the thin rim lets the sun through, so it
glowed), with a crease where the clamp began. A real cell's optical depth keeps growing toward its thick middle
(tau ~ H^(5/3) for an adiabatic cloud; Brenguier et al. 2000, JAS 57, 803), so the clamp is now a smooth
saturation 3 d / (1 + 2 d): as steep at the rim, full at the middle, no crease. Sky bench, bamboo deck at cover
0.65, sun 12 degrees, looking 35 degrees up: the rims now grade into the cells and the flat inner discs are gone;
raster and path traced agree.

## The haze sky, raster against path traced (4 Dec 2026; the sky bench, 12 degree sun)

Raster's sky came out brighter than the path tracer's (the shafts view at 12 degrees, 40 km dry visibility,
humidity 0.6). The reference is the sky shader drawing all of the haze itself (froxels cut to 1 m), whose
single scattering was checked against an independent integral of the same air to 2%, and a plane-parallel
Monte Carlo of the same air, haze (Henyey-Greenstein g 0.6, albedo 0.9) and ground (albedo 0.3), all orders,
next event to the sun. Under the game's own sun (SkyClock), PT lands within 1 to 4% of that reference over
the sky. Raster is 7 to 23% over it.

- The sun light was never dimmed by the haze, only by smoke and dust. The light at the ground is the beam
  through the haze's column: exp(-sigma H air mass), 0.48 at 12 degrees for 40 km (Chapman's thin-layer air mass,
  as the sky takes it). The near haze and the ground were lit by the sun above the haze, twice too bright at a
  low sun. SkyClock now takes WeatherMap3D.get_aerosol_transmittance (from the camera's height) with the smoke.
- The multiple scattering table (Hillaire 2020, Psi_ms) was baked for clean air, so the haze's higher orders
  were missing from the sky. WeatherSkyMaterial now bakes that table and the sky irradiance table with the
  haze's grey share in the air, on a worker, whenever the haze moves by a tenth. Small effect here (+3 to 6%).
- Most of raster's excess was the bench, not the engine. The froxels blend each frame into their history
  (temporal reprojection, 0.9 a frame), and the bench's sky clock searches for the sun's height over some 18
  frames before it settles, the first ones before its exposure (x4.7 at 12 degrees) and before the haze dimmed the
  light. Eight frames later over half of that light was still in the froxels, which is why their brightness did
  not follow the exposure (x1 against x4.7 changed them by only 1.3x). Found by cutting the sun, sky and GI from
  the froxels in turn: with all three cut they still glowed, and with reprojection off they went dark. The bench
  now holds the froxels' history off while the clock searches (_clock_sun). A game sees the same lag for some 20
  frames after any jump of the light (0.1 s at 174 Hz), as in stock Godot.
- Settled (40 frames, or the fixed bench), raster sits +10%, +14%, +4% over PT down the sky. All of it is the
  haze's sky light: with the froxels' ambient off raster is -8%, -5%, -10%. A proper integral of the radiance map
  times the phase (12 directions drawn from Henyey-Greenstein) gives raster's figure or a little more, so raster's
  sky light is the faithful one; the path tracer's sky rows do not move with 0 or 3 bounces, which suggests its
  haze takes no sky light. Not kept: the estimator was no better than stock.
- Still open, the sun's light alone (sky black, 12 degree sun, top row): the sky shader's own single scattering
  of the first 1.5 km is 0.035 (Cornette-Shanks; 0.038 with Henyey-Greenstein at this angle, cos 0.67), the
  froxels 0.054 (+42%), the path tracer 0.028 (-27%), the same light, extinction and phase. The ratio of froxels to
  PT falls from 2.0 to 1.6 as the haze thickens from 40 km to 12 km visibility, so something scales with the
  optical depth on one side. Next: the froxels' thin-fog path and PT's haze next event, each against the
  analytic figure.

Bench: docs/bench/weather --view=shafts --sky-clock, --env-props=tonemap_mode:0,tonemap_exposure:0.25 for linear
frames; --env-props=volumetric_fog_enabled:1,volumetric_fog_length:1 hands the whole haze to the sky.

## Fibrous low decks, the clip's look (3 Dec 2026; research only, waits on Paulo's card)

The bamboo clip's sky against ours (frame 330, sky patch): fine detail energy at 1 to 2 px is 0.0096 in the clip
and 0.0145 in ours, and both have streaks along a similar direction (structure-tensor anisotropy about 2). So the
detail is not missing. What differs is its character: the clip's deck breaks into soft streaks drawn along the wind,
ours into lumpy, bright-rimmed bodies.

- Today the wind stretch (`wind_stretch()`, cloud_wind_stretch) stretches the cover and shape noise only. The
  Curly-Alligator wisps (Nubis 2017; Schneider, "Nubis: Authoring Real-Time Volumetric Cloudscapes with the Decima
  Engine", SIGGRAPH Advances 2017) are read unstretched in low cloud. Only the cirrus sheet reads them stretched
  (8:1 along the wind).
- Measured at stratocumulus top (Malinowski et al. 2013, "Physics of Stratocumulus Top (POST)", ACP 13, 12171):
  - The entrainment interfacial layer is a few metres to tens of metres deep: 12 and 18 m in TO10, 67 and 127 m in
    TO13 (Sect. 4.1).
  - Shear across it is about 4 m/s per 30 m, or 0.133 1/s (Sect. 3.1).
  - Temperature filaments are about 20 cm wide (Sect. 3.3).
  - The paper gives no along-wind to across-wind ratio for filaments or holes.
- Candidate: read the low deck's wisp channels in the same stretched frame as its shape, with the stretch set by
  the shear across the layer times a filament's life (a passive line sheared at rate S for time t lengthens by
  about S t). Neither a measured filament lifetime at deck edges nor a measured aspect ratio has been found yet,
  so no number goes in until one is.
- Measured anisotropy under shear (Denby et al. 2022, "Characterising the shape, size and orientation of
  cloud-feeding coherent boundary-layer structures", QJRMS 148, LES of RICO trade cumulus, 25 m grid):
  - With the RICO wind (about 2 m/s change over the sub-cloud layer) the moisture and updraft structures are about
    1500 m along the shear against 500 m across (Fig. 3), an along-to-across ratio of 2 to 3; without shear under 2
    at all heights and with no lasting direction (Sect. 4.1, Fig. 9).
  - They lie along the ambient wind, which is also the shear direction (Sect. 4.1), and tilt about 40 degrees from
    vertical with shear against about 15 without (Sect. 4.5).
- Lifetime of a shallow cloud (Romps et al. 2021, "On the Life Cycle of a Shallow Cumulus Cloud", JAS 78, 2823):
  median 15 +/- 2 min from stereo cameras and LES alike (Sect. 3a); the last remnants sit aloft, the base rising as
  the cloud dies (Sect. 4). The paper measures no tilt or stretch.
- What this sets: the low deck's wisp channels may be read stretched along the wind by at most 3 to 1 (Denby's
  sheared case), falling to 1 with no shear, the same frame as the shape noise. A passive line sheared at POST's
  0.13 1/s for a 15 min life would stretch about 120 times, far past any measured cloud aspect, so the shear-times-
  life estimate is dropped: mixing ends a filament long before that, and the measured 2 to 3 is the bound.
- Adopted (Paulo, 3 Dec, from a before/after on the sky bench): _cloud_stretch() ramps from 3 m/s to 2.5 times at
  10 m/s (was 5 to 15 m/s), times cloud_wind_stretch, held to 3. At the default, 7 m/s gives 1.9 (was 1.16).

## Sky cost: two cheap exits in the cumulus density (4 Dec 2026; issue 435)

A PC profile put the sky's half-resolution pass at about 110 ms a frame, and the PC fog comparison at 250 ms a frame
on both lights. The sky bench on the CPU renderer (480x270, 14 frames, the shafts view, half-res pass timestamped)
puts the cost in the per-sample density of the cumulus, read at every step of the march through clear air as well as
through cloud. Two exits, each leaving the frame unchanged (largest pixel difference 1 in 255, rounding):

- In clear air between single clouds (no cell's cloud, no storm, the cover under the deck's threshold for this type,
  no fractus at this height) every term after the cells is zero, so the density returns before the shape noise is
  read: Schneider 2015's cheap sample, one step earlier.
- The single-cloud grid read the cover at each neighbouring cell's middle (two 4-octave noises) before testing
  whether the sample lay inside that cell's cloud at all. The test against the cloud's widest outline now comes
  first, so in a sparse sky the cover is read for the one cell a sample can fall in rather than up to nine.

Half-res pass, the last three of 14 frames: cover 0.25, 506/565/534 ms before, 296/276/262 ms after (about -48%);
cover 0.45 (the bench default, where the deck term keeps the gaps live), 448/442/503 before, 385/345/323 after
(about -23%). The PC rerun of the S1/S2 profile lines waits for a build with these.

## Contour rings in the far deck, non-reprojected sky (4 Dec 2026; the bamboo loop)

Frame 140 of the path traced bamboo loop showed oval contour bands in the thin far deck. The bench had turned the
sky's temporal reprojection off and raised the march to 128 steps. Without reprojection every half-res pixel is
marched every frame from a fixed per-pixel start offset (interleaved gradient noise, Jimenez 2014) that is never
averaged, so where a thin deck spans only a few steps the sample count jumps between neighbouring pixels and, through
the upsample, reads as contours: the banding that per-frame start offsets plus temporal accumulation remove
(Hillaire 2015, Frostbite; Schneider 2015, Nubis). The benches now keep reprojection on at default steps (1f1500f3).
Still check, sky bench clouds view 960x540 cover 0.6, against reprojection at 256 steps over 96 frames: old
settings mean 1.4 / p99 18 in 255, new mean 1.7 / p99 21, old against new mean 0.8; the same clouds, with less fine
streak banding in the new one. The reprojected path is also the cheap one (1 pixel in 16 per frame).

## Sky cost: the cover baked to a map, a cheaper cell test (4 Dec 2026; issue 435)

The cumulus density read the cloud cover at every sample as two 4-octave value noises (the cover and the cluster
noise), and again at the middle of each neighbouring cell the sample could fall in: about a quarter of the sky pass.
Nubis reads its coverage from a weather-map texture (Schneider 2015) and Unreal's clouds keep a top-down texture of
the same kind; WeatherMap3D now bakes the two noises on worker threads into a 1024 square map of 60 m texels round
the camera (61 km across, the noises' finest octave several texels wide), two bakes 3 s of evolution apart that the
sky blends, so the noises evolve smoothly; outside the map the sky computes them as before
(WeatherMap3D.cloud_cover_map, on by default). The single clouds' grid also passes a neighbour cell whose cloud
middles all lie out of reach (middles 0.15 to 0.85 into a cell, reach at most 0.95 cells) before any hash.
Sky bench, shafts view, 480x270, last 14 of 44 frames, CPU renderer: cover 0.25 260 to 220 ms (-15%), cover 0.45
293 to 268 ms (-9%); the frames match to mean 0.02 in 255 (a few edge pixels up to 17). The cell test is pixel exact
and below this renderer's noise; both have switches (--no-cover-map, --no-cell-prune) for the PC profile.
The cover bake runs at high priority: as a low priority task it waited minutes behind long low priority jobs.

## Sky cost: what the fastest cloud renderers do (4 Dec 2026; issue 435, research for the next cut)

The bamboo shot's sky costs 79 ms raster and 124 ms path traced on the 4090 (half-res reprojected pass, 1080p
internal), against about 1 ms wanted. Sources and what each does about cost:

- Nubis Cubed (Schneider, SIGGRAPH Advances 2023; Horizon Forbidden West, PS5). Clouds stored as a voxel grid
  (NVDF, 512 x 512 x 64 voxels, -256 m to 4096 m: dimensional profile, detail type, density scale) with a separate
  signed distance field (BC1, 0.5 byte a texel). Cost on PS5: base 10 ms, with voxel lighting 6.1 ms, with the
  adaptive SDF march 2.2 ms (other scenes 12 to 8.2 to 4.0, 10 to 8.0 to 4.0). Voxel lighting: "calculate and store
  summed density for some samples", 0.1 to 0.2 ms every 8 frames, "reduces render time by 40%". The march:
  step = max(sdf_distance, max(1, sqrt(distance_from_camera) * 0.08)) + jitter; density and light are sampled only
  where the SDF is negative. Resolution: under 200 m 480 x 270, past it 960 x 540 (saves about 50%).
- Nubis, Evolved (Schneider, SIGGRAPH 2022): the SDF march alone (cone step mapping, Dummer 2006, with distance
  step mapping; sphere tracing, Hart 1995) took the clouds from 4.2 ms to 1.3 ms.
- Horizon Zero Dawn (Schneider 2015) and Nubis (2017): a quarter-area buffer, one pixel in 16 refreshed a frame,
  the rest reprojected; long steps in clear air with a cheap sample, short steps in cloud; about 2 ms on PS4.
- Frostbite (Hillaire 2016): the same reprojected quarter-area trace, a shadow map of the clouds for the light.
- Unreal 5 volumetric clouds: a conservative density output and an empty-space skipping volume
  (r.VolumetricCloud.EmptySpaceSkipping, evaluated at voxel corners), plus a cloud shadow map for the light.
- Hogfeldt 2016 (arXiv 1609.05344): early termination, level of detail by distance, reprojection.

What this sky already has: the quarter-area option (reprojection_resolution Half), the cheap sample on long steps,
the 2D cover map, a light grid (optical depth toward the sun, 128 x 128 x 32 over 32.8 km) read past 512 m along the
light path. What it lacks, and where the cost is: every sample, in clear air too, builds the cloud procedurally (the
cell grid, the cover, the shape noise), and nothing skips empty space, so the view steps dominate (halving them cut
the pass 37%; the light march 6%). Plan, in Nubis Cubed's order of gain:

1. Empty-space distance grid: the light grid's bake also takes the cloud's base shape (the superset the cheap sample
   reads) at each voxel's corners and centre, marks a voxel occupied where any is positive, dilates by one voxel,
   and stores the distance to the nearest occupied voxel (a chamfer transform, metres). Clear-air steps jump by it,
   less a margin, as Nubis's max(sdf, step). Unreal's corner sampling is the conservative test.
2. Adaptive step length by distance (Nubis's sqrt law) in place of the fixed count over the path.
3. More of the light from voxels: the light grid read nearer than 512 m where its depth is reliable.

Step 1 built (5 Dec 2026): the empty-space grid. The light grid's bake also marks each voxel occupied where the
cloud's base shape is positive at its centre or a corner of its lower face, now or 30 s of evolution ahead (the grid
is read until the next bake lands), dilates by a voxel, and stores per voxel the Chebyshev distance to occupied
cells (the gap between cells on each axis, a lower bound on the Euclidean distance, so a jump of it in any direction
is safe; Hart 1995). Clear-air long steps jump by it, in whole long steps so the samples stay on the same lattice:
the frame is unchanged (sky bench, low sun, cover 0.6: largest difference 6 in 255 at 3 pixels; cover 0.25: 1).
A first version that jumped by the exact distance moved every later sample and changed the low-sun frame round the
sun (p99 14); a two-voxel dilation changed nothing, so it was the sample placement, not missed cloud. CPU renderer:
-11% at cover 0.6, within noise at 0.25 (its clear air is already the cheap sample); WeatherSkyMaterial cloud_skip
0 turns it off for the PC A/B.

Where the rest goes (5 Dec, CPU renderer, low sun, cover 0.6): long steps only (cloud_refine 1) -52%, so the short
in-cloud steps are half the pass; detail noise strength 0 -1%, light steps 6 to 1 +7% (noise), bounce off -2%. Each
in-cloud sample rebuilds the cloud's base shape (cells, cover, shape noise, turrets) for itself and for its two
detailed light samples, and that, not the detail or the lighting, is what costs. The 4090 split (next_slot.md,
Clouds #435, with cloud_refine:1 and cloud_light_near:0) decides the next step before it is built.

Step 2 design, Nubis Cubed's voxel step: bake the base shape round the camera into a 3D texture on the GPU and keep
only the detail per sample. The detail erosion needs per sample: the base shape, the cloud's height fraction (hc),
its decay, and its erosion class (storm tower, anvil, shelf, plain); the cover and type come from the cover map.
Four channels, RGBA16F: shape, hc, decay, class. Baked by a Godot canvas shader running the same WeatherClouds GLSL
into a 2D atlas of slices (a SubViewport, a few slices a frame, two copies blended as the cover map's), so the bake
is the march's own code and cannot drift from it. Resolution: the shape noise's texel is cloud_shape_scale / 128
(about 47 m at the default), so voxels of 48 m horizontally; round the camera out to 12 km (512 square) at 48 m and
the levels at 32 m, a clipmap ring past it at 4x for the far deck (about 100 MB at full height; to be cut by the
cloud layer's actual depth). Storm bodies and shelves keep the procedural path at first.

## Sky cost: the air from a sky-view table, the shafts per pixel (6 Dec 2026; issue 435)

The scattering sky marches the air per pixel in the quarter-resolution pass: 48 steps under the cloud tops out to
60 km, each reading the cloud shadow map (the shafts), 8 more out to the deck's far fade, and 32 through the clear
air above, plus the far ground. The 4090 measured that pass at about 6 ms raster and 9 ms path traced (bamboo shot).

- Hillaire, A Scalable and Production Ready Sky and Atmosphere Rendering Technique (EGSR 2020): the distant sky is
  marched once per frame into a latitude and longitude table about the camera's up (192 x 108 in the paper), its
  latitude mapped v = 0.5 + 0.5 sign(l) sqrt(|l| / (pi / 2)) so texels crowd the horizon, and the screen reads it;
  the sun's disk is drawn after. 0.14 ms on screen on a GTX 1080. With volumetric shadows on, the paper marches per
  pixel instead: the table's texels are too coarse for shadow shafts.
- Unreal Engine 5 (Volumetric Cloud docs, "Achieving Cinematic Quality"): the cloud shadow's sun shafts are baked into
  the same fast sky table, and the docs ask for 256 x 256 or turning the table off (r.SkyAtmosphere.FastSkyLUT 0) for
  defined shafts.

So a table that carries the shafts loses them unless it is as fine as the screen, and over the whole sphere it would
then cost more than the quarter-res pass (a 60 degree view at 480 pixels is 0.125 degree a pixel). The split that
keeps every shaft: the table holds what lies past the shafts' stretch, the pass marches only that stretch.

1. Sky-view table, 256 x 128, RGBA16F, baked each frame by a canvas shader running the same atmo_march: for each
   direction, the light from where the ray leaves the 60 km shafts' stretch to the top of the air or the far ground
   (the 8 far steps under the deck, whose shadow there is already the cover's mean, and the 32 clear-air steps), with
   its transmittance in alpha. Longitude absolute, not about the sun: the moon is a second light. Latitude Hillaire's
   quadratic mapping.
2. The pass marches 0 to 60 km as now, then adds its transmittance times the table. Directions that never meet the
   deck (the camera over the cloud tops) read the whole ray from the table.
3. The radiance cubemap pass reads the table too.

Expected: the 40 steps past the shafts and the far ground leave the pass, about 40% of it; nothing in the 60 km
where the shafts are changes. The aerosol's start (atmo_aerosol.w, the froxels' reach) lies inside the near stretch,
so the table always holds the aerosol in full. Check: pixel diff, low sun and overcast, raster and path traced.

Newer work checked (6 Dec 2026), for what it changes here:
- Mueller, Smolder (IO Interactive, 007 First Light; SIGGRAPH Advances 2026): prebaked volumes as a one-level sparse
  grid of 4 x 4 x 4 bricks (stored 5 x 5 x 5 so trilinear reads stay in a brick), 4 bits a voxel with a min and max
  per brick ("basically no quality loss"; 2 bits lost shadow detail), a one-bit-per-brick mask walked with
  Amanatides and Woo's traversal for empty space, a low-resolution baked occlusion grid for the ambient, and moment
  shadow maps (4 moments, 16 bit) after Beer shadow maps (Hillaire) proved too coarse for non-uniform density.
  For this sky: the empty-space mask and the baked ambient occlusion match steps 1 and 3 above; the brick
  compression is the memory route if the voxel grid grows to Nubis Cubed's 512 square.
- Olajos, Doggett, Goswami, Environmental Volumetric Neural Shading of Clouds (HPG 2026; after Mullia et al.,
  RNA, TOG 2025): an MLP shades single cloud meshes, 0.3 to 3 ms; 21 to 23 dB against the reference. Per asset
  and well below this sky's quality bar, so not used.
- Hillaire 2020 remains the sky-view table's source; Unreal 5's current docs still bake cloud-shadow shafts into the
  fast sky table and advise turning it off for defined shafts, which is why the shafts' stretch stays per pixel here.

## Sky cost: the cells' reach, and what the voxel shape lost (6 Dec 2026; issue 435)

The voxel shape (Nubis Cubed's grid, 48 m voxels) measured -17% on the CPU renderer with every sample reading it, but
small clouds vanished and crisp edges softened: the shape is the shape noise thresholded against each cloud's
envelope, and the noise's finest read is about 29 m (the second octave, 0.618 of the 47 m texel), so 48 m voxels
interpolate across the threshold. Keeping the view samples computed brought the clouds back but left the lit edges
shifted (43 dB worst 256 px tile, under the perf gate's 45) for about 3%. Nubis Cubed's grid is 8.5 m (512 over
4.35 km); that density over this sky's 12 km is not affordable, so the grid stays for the far light samples only, if
the gate passes, and the view samples need an exact cut instead.

The exact cut: wc_cells walks the nine neighbouring cells of the cumulus lattice per sample, hashing each cloud's draw
(cycle, centre, size, presence) before most fail the distance test. A small table baked each frame on the lattice
(8 texels a cell, 64 cells round the camera) holds per texel a 9-bit mask of the neighbours whose largest possible
outline (grow 1.3, full age and keep) reaches the texel, for the evolve a few frames either side. wc_cells walks only
the set bits; an empty mask is clear air at once. Conservative by construction, so the frame is the same (the same
idea as Unreal's empty-space volume and Smolder's brick mask, applied to the cell search). WeatherMap3D
cloud_cell_mask; bench --no-cell-mask.

Measured (6 Dec 2026, CPU renderer, sky bench low sun, cover 0.6; tools/perf_gate.py against all three off):
- Cells' reach: the frame identical (99 dB), the half-res cloud pass -12%, its sky setup -11%. Kept, on.
- Sky-view table: that first run did not exercise it (the bench builds the table only with the sun from SkyClock,
  --sky-clock, and its canvas shader then failed to compile on an early return; fixed in 0b2bd1d3). Measured again
  (sky bench, --sky-clock, cover 0.6, 60 frames at 30 fps): the table written (every sampled texel set), 70.6 dB worst
  tile, the quarter-res air pass -23%, sky setup -6%, the half-res cloud pass -6%. Kept, on; WeatherMap3D
  sky_view_table off undoes it.
- Voxel shape for the light, ambient and occlusion samples (view samples computed): a further 2 to 4% and 44.96 dB,
  under the gate; with the near light samples too, 43.09 dB. Not shipped; the code is parked
  (fork/clouds/parked_6dec in the project files). A grid that keeps the edges needs voxels near the shape noise's
  finest octave (about 15 m), Nubis Cubed's density, which this sky's 12 km box cannot afford without a clipmap.

## Sky cost: lighting at a lower rate where the cloud is hidden (6 Dec 2026; issue 435)

Where an in-cloud sample's time goes after the cells' reach (CPU renderer, sky bench, low sun, cover 0.6; each part off
once): the sky occlusion's four probes -18%, the two detailed near light samples -15%, both -28%, the coarse light
march 6 to 1 steps -4%, bounce none; the short in-cloud steps themselves (cloud_refine 1) -47%. Run to run noise 3 to 6%.

Mueller (Smolder, IO Interactive, SIGGRAPH Advances 2026) found the same in his volumes: the lighting, not the density
reads, was most of a sample, and he lit at half and quarter rate once a wave's transmittance fell under a threshold,
sharing samples across the wave and blending them with per-pixel blue noise (about 50% in heavy scenes, "extremely
close" to full rate). The sky pass is a fragment shader without wave intrinsics, so here the sharing is along the ray:
- the sky occlusion (a 250 m quantity) is kept from the last sample within a quarter of its reach, half once the
  transmittance is under 0.5 (cloud_light_lod 1);
- the detailed near light samples every other sample once the transmittance is under 0.35 (cloud_light_lod 2).
The reprojection's jitter moves where the kept samples fall every frame, which averages them as Smolder's noise does.

Measured (6 Dec 2026, CPU renderer, sky bench low sun, cover 0.6, against level 0): level 1 within run-to-run noise
(+1.7%, 57.6 dB); level 2 -9.6% on the half-res cloud pass, 56.0 dB worst 256 px tile (gate 45). Default 2;
WeatherSkyMaterial cloud_light_lod 0 is the old path for the PC A/B (bench --sky-params=cloud_light_lod:0).

## Sky cost: why a near voxel clipmap was not built (6 Dec 2026; issue 435)

Nubis Cubed's grid (8.5 m, 4.35 km square, 64 levels) holds authored clouds that move with the wind; the per-sample
up-rez noise stays procedural. This sky's clouds are drawn from cells that grow, live and dissolve (cloud_evolve), so
any grid of their shape must be baked again as they change, not only scrolled.

- What a grid can hold without losing edges: voxels near the shape noise's finest octave (about 15 m); 48 m voxels
  failed the gate (above). A clipmap keeps 15 m only near the camera and coarsens outward, but this sky's detail is
  noise-limited, not footprint-limited: at the 4090's 2560 px over 60 degrees a pixel is 0.8 m at 2 km and 4 m at
  10 km, so a coarser far level loses the same edges the 48 m grid lost.
- The bench shots' cloud samples lie mostly 2 to 15 km out (the bamboo shot looks up at bases 1.5 km above; the sky
  bench looks 5 degrees over the horizon). A clipmap of 15 m levels reaching 2 km holds few of them.
- 15 m over the 12 km box and the cloud layer's depth is about 85 million voxels, rebaked as the clouds evolve: the
  bake alone exceeds the march's own samples a frame (about a million at half res with 1 in 16 pixels traced).

So the grid route stops at what a grid can hold exactly: the empty-space distances (cloud_skip), the cells' reach mask
and the light grid. The cuts that keep every edge are fewer traced pixels (the 8 x 8 block, below) and less work per
sample computed exactly once (the cell walk's per-cloud constants, the lighting rate).

## Sky cost: a lower refresh rate for clouds that do not need it (plan, 6 Dec 2026; issue 435)

Goal: the cloud pass at 1 to 2 ms on the 4090 (bamboo shot, 2560 x 1440; measured 28.6 ms in "Sky Half Res
(Reprojected)" at cover 0.25, build a0a49a26). Per-sample cuts since then (cells' reach, light LOD) are worth tens of
percent; the rest has to come from tracing fewer pixels a frame.

What engines do: Horizon Zero Dawn and Nubis (Schneider 2015, 2017) and Frostbite (Hillaire 2016) march one pixel in
16 a frame and reproject the rest; Nubis Cubed (2023) splits by distance (under 200 m at 480 x 270, past it 960 x 540);
Unreal 5 (r.VolumetricRenderTarget.Mode 2) traces at quarter resolution and reconstructs at full. None caches the
view's clouds in a world-anchored panorama: a panorama as fine as the screen (0.047 degree a texel at half
resolution) is about 15 million texels for the upper hemisphere, more to refresh than the screen's own samples;
coarser, it loses the edges the screen shows. Panoramas serve the radiance cubemap, not the view.

So the cache is the screen's own history, refreshed at a lower rate where the clouds allow:
1. 8 x 8 blocks (built, rendering/environment/sky/reprojection_block): one pixel in 64 a frame. The history follows
   the cloud layer's drift and the camera's move (RenderingServer.sky_set_reprojection_layer, the point where the view
   meets the layer seen from last frame's camera), so a pixel waiting 64 frames keeps up with the wind.
2. 16 x 16 for tiles the history already holds, 4 x 4 for tiles it does not: the pass keeps its 4 x 4 grid, and a
   tile marches this frame if it is its turn in a 16 x 16 order (one tile in 16) or last frame's camera did not see it
   (a turn or a cut). Other tiles discard at once. Pixels the camera has just revealed so fill at today's rate; the
   rest refresh one in 256 a frame (about 4 s at 60 fps; the clouds' life is minutes and their drift is followed).
3. Accumulation: a pixel's running mean keeps its window of 12 samples, now 12 visits of 256 frames; the history clamp
   to the drawn neighbours still bounds stale values, so a cloud that changed shows within a frame where its tile is
   marched, and within a 16 x 16 cycle elsewhere.

Expected on the 4090 (cost taken as proportional to marched pixels, as the 4 x 4 to 2 x 2 change measured on the CPU
renderer, -50%): 28.6 ms at one in 16; about 7 ms at one in 64; about 1.8 ms at one in 256 plus the revealed tiles
(a 6 degree a second turn reveals 0.2% of the width a frame) and the resolve (one full-resolution compute pass, about
0.3 ms). Before the per-sample cuts, so the 1 to 2 ms target is in reach at step 2. Risks: under fast camera motion the
layer reprojection is exact only for clouds near the layer's height, and the clamp then pulls stale pixels toward
their neighbours' samples (softer, not wrong); the turn A/B in next-batch-clouds.md measures it.

Measured (6 Dec 2026, CPU renderer, sky bench low sun, cover 0.6, 600 frames at a fixed 30 fps, against 4x4):
- 8 x 8 blocks: the cloud pass -47% still, -42% turning at 6 degrees a second; 36 dB worst 256 px tile still, 35 dB
  turning (gate 45). The clouds a little softer and their edges a pixel or two off where they lie far from the layer's
  height. An option (rendering/environment/sky/reprojection_block 8x8), off by default; the 4090 A/B decides.
- 16 x 16 settled: -80% still and turning, but 32 dB still and 25 dB turning: tiles drawn at different moments show
  as a 4 x 4 checker in drifting cloud (the single layer plane does not follow clouds at other heights and distances
  for 256 frames), and the revealed side of a turn streaks. Kept as an option only.
- What it lacks is each pixel's own cloud distance for the reprojection, as Unreal's volumetric render target keeps
  (the tracing depth of the clouds' front, reprojected per pixel): a plane is right only for clouds on it. Next step:
  the pass writes the transmittance-weighted cloud distance beside its colour, and the resolve reprojects each pixel
  with it (drift and camera move both), which is what a longer refresh period needs.
- 4 x 4 is unchanged by all of it (99 dB against the build before).

## Sky cost: each pixel reprojected at its own cloud distance (7 Dec 2026; issue 435)

The 8 x 8 and 16 x 16 options now carry each pixel's distance to its clouds (the sky shader writes it as
REPROJECTION_DEPTH, the transmittance-weighted distance the march already keeps for the air in front; a second target
of the half-res pass), and the resolve reprojects each pixel at that distance, drifted with the wind, reading last
frame's depths where its direction lands and once more where that distance lands (as Unreal's volumetric render
target keeps its tracing depth). Clear sky has no depth and stays at infinity: through the layer plane it slid with the
wind, and tiles drawn at different moments showed as a checker in clear sky. The running mean's window is held to the
same time as 4 x 4's (about 6 s: 3 revisits at 8 x 8, each sample taken whole at 16 x 16), where 12 revisits had
reached 13 s and 51 s back.

Measured (CPU renderer, sky bench, low sun, cover 0.6, 600 frames at 30 fps, against 4 x 4):
- 8 x 8: -47% still, -51% turning; worst tile 36.7 dB still, 37.3 dB turning (were 36.0 and 35.4).
- 16 x 16 settled: -81% still, -82% turning; 32.5 dB still, 26.0 dB turning (were 32.0 and 24.7).
- The floor: 4 x 4 against itself one revisit later (frame 616) is 50.4 dB; 8 x 8 against itself one revisit later
  (frame 664) 42.3 dB. 8 x 8 against 4 x 4 at the same moments stays near 37 dB, so beyond its own grain (fewer
  samples a pixel) a systematic difference remains: the sunlit gaps and lit edges come out dimmer. A shift between the
  two images explains almost none of it (0.2 dB). To find next: whether it is the history clamp over the wider spacing
  or the sample pattern.
Both stay options, off by default; 4 x 4 unchanged (74 dB against the build before, the CPU renderer's own run-to-run
difference).

Where the rest of the 8 x 8 difference comes from (7 Dec 2026, same bench):
- 4 x 4 is not a true image of drifting clouds either: its history does not follow the drift and its min/max clamp
  pulls it to this frame's samples, and with the clamp removed 4 x 4 itself moves 37 dB. Two reasonable temporal
  filters differ that much on drifting cloud, so the gate against 4 x 4 measures the filters' difference as well as
  any loss.
- Frozen clouds (--wind=0, cloud_evolution off, 900 frames), where every block size should converge to one image:
  without the clamp 8 x 8 matches 4 x 4 at 44.0 dB; with it, 40.7 dB; 4 x 4 with and without its clamp differ by
  39 dB. So the bias is the clamp's: a min/max box of single noisy samples 8 pixels apart pulls converged history
  toward their extremes. 8 x 8 and 16 x 16 now widen the box by half its range (their pixels follow the clouds through
  the depth reprojection, so the clamp only has to catch change): frozen 42.3 dB, drifting 37.2 dB, turning 37.8 dB.
- Left for the 4090: whether the remaining difference is visible. next-batch-clouds.md carries still and turning shots
  of both for a side-by-side look.

## Sky cost: the radiance map composed once a cycle (7 Dec 2026; issue 435)

Inside "Setup Sky" (new timestamps: Sky Octmap Quarter Res, Sky Octmap Half Res, Sky Octmap, Sky Radiance Filter), on
the CPU renderer's sky bench: the half-res octmap band 220 ms (the clouds, a quarter of the map a frame), the filter
107 ms, the full-res octmap 3 ms, the quarter-res 11 ms; the view's cloud pass is 225 ms beside them. The band is
time-sliced already (realtime_time_slices 4, as Unreal's real-time sky capture), but the full pass and the filter ran
every frame over a map whose half-res part had changed by one band. They now run once the cycle's last band is drawn
(rendering/reflections/sky_reflections/realtime_filter_per_cycle, on): the filter -55 to -71%, the full octmap -56 to
-69%; the frame 71 dB (fixed sun) and 59 dB (SkyClock sun) against every frame. The map changes every 4 frames instead
of a band a frame. On the 4090 at 2560 x 1440 the view's pass dominates (the map is a fixed 256 square), so this is
worth about a millisecond there; next-batch-clouds.md section D measures it.

## Sky cost: the radiance map's clouds over 16 frames (7 Dec 2026; issue 435)

With the map composed once a cycle, a longer cycle cuts the half-res band (the clouds) and the filter together. Same
bench, fixed 30 fps, against 4 bands: 8 bands the half-res octmap -34%, GPU total -8.5%, 69 dB; 16 bands -61%, GPU
total -16%, 66 dB (worst tile 66 dB). realtime_time_slices now defaults to 16. What it costs is lag, not detail: the
map changes every 16 frames (0.27 s at 60 fps; clouds drift a few metres), and it is still drawn whole when the
camera moves 50 m, the sun turns, the material or the exposure changes (Unreal's real-time sky capture is time-sliced
the same way, its cost spread over several frames; Epic's sky light docs). On the 4090 the map is a fixed 256 square
beside a 2560 x 1440 view, so the gain there is smaller; next-batch-clouds.md section D has the 4-band line.

## Sky cost: a bound before each cloud's bumps (7 Dec 2026; issue 435)

wc_cells adds three bumps to each cloud's outline (five hashes and a sine and cosine each). They only raise the
outline, each at most to 1 / 0.6, so a cloud that cannot beat the best cloud so far even with them is passed, and a
sample already past the clamp at 1 without them (a cloud's core, where the in-cloud steps spend their time) skips them
(cloud_cell_bound, on; exact). Lavapipe, fixed 30 fps: the cloud pass -2 to -6%, inside this bench's run-to-run spread
(two runs of the same build differ by 4% and 78 dB; on against off 74 to 76 dB, the same floor). next-batch-clouds.md
section C has the off line for the 4090.

## Sky cost: the 1 ms plan, and why the passes are latency-bound (7 Dec 2026; issue 435)

Target (Paulo, 7 Dec): the whole sky about 1 ms on the 4090 at 1440p, raster and path traced, never at the cost of looks
(2 to 3 ms where a stage would lose quality). Reference: Horizon Zero Dawn about 2 ms on PS4 (4x4 reprojection of a
quarter-res buffer, tiling noise textures, a 2D weather map); Nubis Evolved 4.2 to 1.3 ms on PS5 with distance-field
steps; Nubis Cubed 2.1 ms (60 Hz) to 4 ms (30 Hz) on PS5 with voxel density, voxel light (0.1 to 0.2 ms every 8 frames,
-40%) and a near/far split (-50%). No SIGGRAPH 2025 Advances or Talks session covered clouds; GTA VI and RDR2 have no
published cloud costs. Plan with stages and budgets: the Sky at 1 ms doc (claude.ai artifact VQUXyuaxAoBabcCrCqPMmB).

The 4090 tier 1 logs (meadow storm shot, 2560 x 1440, DLSS 0.75) say the sky passes are limited by their longest rays,
not by how many there are: the reflection band at 4 bands (4 times the pixels of 16 bands) costs 11.8 against 7.9 ms;
16x16 settled marches a quarter of 8x8's rays at the same cost (11.4 against 12.1 ms); 4x4 to 8x8 cut 14.6 ms of sky
timestamps but 7 ms of raster frame. At 8x8 about 32 000 rays are marched a frame, a sixth of what the 4090 keeps in
flight, so the pass lasts as long as its longest marches (grazing rays through the deck: up to 192 long steps and 768
iterations, each in-cloud sample with its light reads). Fewer rays no longer help there. What does: cheaper samples
(stage 2), shorter worst-case marches, more rays in flight (a ray split into segments composited front to back, as a
froxel integration is, or the pass on the async compute queue beside other work). Lavapipe is throughput-bound, so it
measures stage 2 but not these; next-batch-clouds.md section F has the 4090's own split.

## Sky cost: the march split into segments, and where each pixel's cost goes (7 Dec 2026; issue 435)

The 4090's sky passes are bound by their longest marches (above). The engine's async compute sky now runs a sky shader
that reads REPROJECTION_SEGMENT as K invocations a pixel (rendering/environment/sky/march_segments, default 4; ray
segmentation in parallel volume rendering, docs/ideas/async-sky.md). The march side: each segment takes a run of whole
long steps of the cumulus march, so its samples lie on the one-segment lattice, starts from transmittance 1 and clips
its last step at the stretch's end. The mid and high layers, rain shafts, dust and lake snow go in the last segment from
under or inside the cumulus, in the first from above; the air behind goes in the last. ALPHA is now the opacity in every
pass (the engine composites by it); the full resolution pass reads 1 - HALF_RES_COLOR.a.

Lavapipe, sky bench low sun cover 0.6, 480 x 270, 60 frames at a fixed 30 fps: raster against the build before 99 dB
(unchanged); compute K=1 against raster 65 dB; K=4 against K=1 49.5 dB (48.6 dB worst tile; the light and detail gates
that read the running transmittance see 1 at each segment's start), and three times the work: a segment behind thick
cloud cannot stop early or drop its light reads, since it does not know the cloud in front. The CPU renderer is
throughput bound, so this is its worst case; on the 4090 the extra work fills idle lanes and the A/B there decides
(next-batch-clouds.md: RD_SKY_SEGMENTS=1 against 4). Next, from the parallel volume rendering literature: early ray
termination across segments (the front segments' opacity passed back), researched before it is built.

Cost per pixel (WeatherSkyMaterial cloud_debug_cost 1, sky bench --debug-cost --no-reprojection: iterations, cloud
samples and density reads per pixel, calibrated by a ramp): mean 40 iterations, p99 131, max 217 (of 768 allowed);
cloud samples mean 7.6, p99 41; density reads mean 119, p99 641, max 838. About 12 density reads per cloud sample go
to its light (two detailed near reads, the coarse sun march, the grid, the sky occlusion's four), so the longest pixels
are those with many cloud samples, each with its light; the 32-lane wave's slowest pixel averages 49 iterations and
137 reads. Unreal's caps for comparison: 768 view samples a ray (r.VolumetricCloud.ViewRaySampleMaxCount), the count
growing with the path to 15 km (DistanceToSampleMaxCount), a mean-transmittance stop. cloud_refine_relax 3 trims the
p99 iterations 6% (131 to 123). The 4090 split gained grid64 (the light grid read at 64 m: the most a finer baked light
could save) and noocc (sky occlusion off) to price those reads there.

Early ray termination with split rays, research (7 Dec 2026): sort-last parallel volume rendering loses it, "not effective
for sort-last volume rendering" (Moloney, Ament, Weiskopf, Moller, Sort-First Parallel Volume Rendering, IEEE TVCG 2011,
sec. 5.1); TeraRecon's pipelined renderer keeps each ray whole so its compositor can stop it (EP1209629A1); the one
mechanism that passes occlusion between pieces is Moloney's depth buffer updated between chunks of bricks (more than
twice as fast with six updates). Gao, Shen et al. (IEEE Vis 2004) reuse visibility across time steps (temporal occlusion
coherence), conservatively. For the sky that maps to two engine options, both the frame graph thread's: segments marched
in chunks with the front segments' transmittance shared between chunks (Moloney's update, a barrier a chunk), or last
frame's transmittance at each segment's start read back per pixel (Gao's temporal coherence) to seed the gates and stop
segments hidden last frame. Neither is built until the 4090 says whether K=4's extra work costs there.

The engine's continuous version of Moloney's update landed (segment_front_transmittance, 9efdd6eb). The cumulus march
calls it with t = 1 before the loop (a hidden segment marches nothing), after each cloud sample and every fourth clear
long step, and its light detail, lighting LOD, sky occlusion, step relax and stop gates read the segment's transmittance
times the front's. Lavapipe, same shot: compute K=1 unchanged (99 dB); K=4 shared 50.1 dB against K=1 and +96% half
pass time, against +180% unshared (49.5 dB). The 4090 A/B (section F: K=4 shared, K=4 unshared, K=1, raster) decides.

A fixed-resolution sparse sky, proposed by the optimisation survey (7 Dec 2026): a march at a resolution independent of the
upscaler's scale, reused over 8 to 16 frames, and the radiance map a small cubemap a face a frame (Horizon Zero Dawn about
2 ms; Assassin's Creed Shadows cited, but no published sky or cloud cost or method was found: the GDC 2025 talk's content
is not online). Already in place: the 8x8 block marches one pixel in 64 a frame and reuses each over 64 frames at its own
cloud depth (16x16 settled, one in 256, an option), and the radiance map's band is time-sliced over 16 frames and filtered
once a cycle. The 4090 logs say pixel count is not the cost: a quarter of the rays (settled) cost the same as 8x8, and the
radiance band at four times the pixels 1.5 times. Fewer rays at a fixed lower resolution would not shorten the frame;
shorter worst-case rays (segments, above) and cheaper samples would. Section F measures both.

## Sky cost: the sky's light from a baked field (8 Dec 2026; issue 435)

Where an in-cloud sample's reads go (cost view above): two detailed near reads toward the sun, the coarse sun march and
grid, one read 100 m up for the sky light, and four probes at the occlusion's reach (250 m) for the sky visibility. On
the CPU renderer the sky light's reads are the largest share: the probes off -20% (42.7 dB), the 100 m read off -25%
(36 dB); the near sun reads off -14% (36 dB). The sky light is a smooth quantity: each probe averages hundreds of metres.

What the reference renderers do: Nubis Cubed (Schneider, Advances 2023) takes its ambient from the summed density toward
the sky stored in its voxel grid, not from probes per sample; Unreal 5 keeps a cloud sky occlusion map (SkyAO,
r.VolumetricCloud.SkyAO.*, 512 texels by default, 10 trace samples) for the sky light on the ground, and inside the
cloud only scales its multiple scattering octaves; voxel cone tracing (Crassin et al. 2011) reads a prefiltered grid at
the cone's width. No 2024 to 2026 shipped title or talk with a newer method was found (SIGGRAPH 2025 had no cloud talk).

Built (WeatherMap3D.cloud_sky_vis, off until the 4090 and the frames pass; weather_cloud_sky_vis.cpp): the five reads
baked round the camera once per cloud_shadow_interval into 64 m voxels (192 square, 12.3 km, 32 levels over the layer)
by a canvas shader running the sky's own cloud functions, as the parked voxel shape was. Four voxels to a probe's reach,
so the grid holds them without aliasing, where 48 m voxels could not hold the shape's 29 m octave. The view-dependent
side probes (toward the camera and either side) come from three baked azimuths, 120 degrees apart, through a first
order Fourier series (exact at the three). Past the grid, and blended over its outer tenth, the probes are computed as
before; the read slides with the clouds' drift since the bake. Per sample: 4 texture taps in place of 5 cloud
evaluations. cloud_sky_vis_grid 0 on the sky material reads the computed probes again (in-launch A/B).

Measured (8 Dec 2026, CPU renderer, sky bench low sun cover 0.6, 60 frames at 30 fps; the field ready on frame 2): the
frame 56.5 dB against the computed probes (55.1 dB worst 256 px tile, over the gate's 45), the half-res cloud pass -3%
against a base in the same session (lavapipe's spread is about 4%, and its texture reads cost almost what the cloud
evaluations do, as the parked voxel shape showed). The 4090, where a texture tap is far cheaper than a cloud evaluation,
decides: next-batch-clouds.md section F, shot skyvis.

## Sky cost: fewer long steps on grazing paths (8 Dec 2026; issue 435)

A grazing path through the deck takes up to three times cloud_steps long steps (the count grows with the root of the
path past 5 km), the longest marches of the frame. Unreal ramps its view samples with the traced distance up to a cap
reached at 15 km (r.VolumetricCloud.DistanceToSampleMaxCount, ViewRaySampleMaxCount 768); Nubis Cubed lengthens its
steps with the root of the distance from the camera. cloud_steps_grazing_max (default 3, today's frame) caps the growth.
CPU renderer, sky bench low sun cover 0.6: 2 -5% half-res pass, 65 dB; 1.5 -14%, 55.7 dB (worst tile 55.5, over the
gate). The far deck's steps were finer than its aerial perspective shows. The 4090 decides (section F: grazing2,
grazing15); a default change waits for its numbers and a path traced frame.
The three switches together (baked sky light, grazing cap 1.5, fine-step relax 3), same shot: half-res pass -17% to -23%
against the two bases either side, the radiance band -13%, 48.6 dB (47.3 dB worst tile, over the gate). Section F: stack.

## Sky cost: the cell table (8 Dec 2026; issue 435)

Pricing the parts of a cloud sample on the CPU renderer by evaluating each twice: the detail erosion's texture reads +5%
on the half-res pass (+16% on the radiance band); the cumulus cell search so large that its doubled shader ran the
compiler out of memory. Each sample walks up to nine neighbouring cells (fewer with the cells' reach mask) and for each
that can reach it draws the cell's cloud from about twenty hashes, reads the cover noise at the cell's middle in sparse
skies, and with storms its type and base.

Horizon's answer is a 2D weather map read once a sample (Schneider 2015, 2017), which presumes a continuous coverage
field; Nubis Cubed bakes the whole density into voxels. This sky's cumulus are discrete clouds with their own outlines,
heights and lives, so the exact equivalent is a table of each cell's draw, the per-instance data a renderer keeps in a
buffer instead of deriving it per vertex. WeatherMap3D.cloud_cell_table (off by default; needs the cells' reach mask): each frame a
canvas shader runs wc_cell_params and wc_cell_bump (the same functions the march falls back to) for the 64 x 64 cells
of the mask's window and stores, 7 texels a cell: the cloud's middle, size and draw; its age and height and sag hashes;
its frame offset hashes and the cover at the cell's middle; its type and base at its middle (with storms); its three
bumps. wc_cells fetches them; a cell outside the window, or a table baked for another evolve, is drawn as before.
The same clouds to the table's half floats (a cloud's middle within 0.3 m). Off until the 4090 A/B; bench --cell-table,
sky material cloud_cell_table_on 0 to read the draws computed in the same launch.
Measured (CPU renderer, sky bench low sun cover 0.6, two pairs): 55.7 dB against the draws computed (57.8 dB worst
tile); the half-res pass -2% and -11%, the radiance band -3% and -12% (lavapipe's texel fetches cost much of what the
hashes do; the 4090 decides, section F shot celltable). With it off the frame is 70 dB from the build before (the bump
offset now multiplied in another order).

## Sky cost: what bounds the 4090 passes (Nsight, 8 Dec 2026; issue 435)

Meadow raster, 1440p at realtime 0.75, build 40c39c52, settled frame: GPU frame 58.5 ms, of which Sky Half Res
(Reprojected) 15.4-16.2 ms, Sky Octmap Half Res 9.9-11.2 ms (40-60 ms in the first frames, the whole map at once),
quarter and resolve under 0.2 ms.

Whole-frame counters say the GPU is mostly empty: SM throughput 17% of peak, warps inactive with the SM idle 44% of the
time, about 1.1 thread groups resident per SM on the main queue, compute warps 2.7% of peak. The passes are tiny: the 8x8
block marches one ray per 8x8 pixels, 240 x 135 = 32,400 rays, about 1,000 warps, where the 4090 holds 128 SMs x 48
warps; the octmap band is 128 x 8 = 1,024 rays, 32 warps. So each pass is one wave, and lasts as long as its longest
warp's chain of dependent instructions, with two or fewer warps per scheduler to hide latency. This matches the earlier
4090 findings: 4x more rays (4x4 block) cost about 1.85x, the settled mode's 4x fewer rays cost the same as 8x8.

The cost maps (bench --debug-cost, lavapipe, cover 0.6 low sun) give the gap between what lavapipe measures (the sum)
and what the 4090 pays (the longest warp): mean ray 118 density reads, longest 32-ray warp 838 (7x the mean); the mean
warp's longest ray is 1.15-1.43x the mean ray as a warp's rays spread from adjacent to four pixels apart. So a lavapipe
saving reaches the 4090 only as far as it shortens the longest rays (grazing, thick cloud); scripts/warp model in the
clouds thread's scratch (warpmodel.py) prices that.

Does the octmap need a refresh every frame? It is not redrawn every frame: one band of 1/16 is, and drawing it less
often would not shorten the frames that draw it, since 32 warps cost the longest ray either way. The levers are the same
as for the view pass.

Plan, in the order of what each saves on a one-wave pass:
1. Overlap the two passes: they share no data (the band writes its own texture), so with no barrier between them, or one
   dispatch for both, the frame pays about the longer (16 ms) instead of the sum (27 ms). No image change.
2. Run them beside the frame: compute on the main queue was active 34.5% of the frame against 16% on the async queue, and
   the async queue showed no resident thread groups in the sampled counters, so the passes look serialised with the
   graphics work. Started at the top of the frame on the async queue (the inputs are last frame's and the camera), the
   rest of the frame fills the idle SMs. Owner: the frame graph (async-sky.md).
3. Shorten the longest warp: march each ray with K invocations (REPROJECTION_SEGMENT, the k4 launch; Smolder, SIGGRAPH
   2026 Advances, also splits volumes into at most 4 segments a pixel and leans on wave intrinsics); cap a ray's samples
   (Unreal's view and reflection sample caps); the grazing step cap (grazing15 shot).
4. The octmap's rays at reflection grade: cloud_radiance_refine 1 (octmap -54% lavapipe, 40 dB unfiltered, to be judged
   on the filtered radiance) and a lower sample cap for the band, as Unreal's reflection capture does.
Correction (coordinator, same day): the capture ran with --gpu-profile, which keeps the async groups on the main queue
and serialises the passes, so the queue split and the back-to-back passes above are artefacts of profiling. Unprofiled,
the two passes are separate async groups that can already overlap; 1 and 2 wait on a clean trace without --gpu-profile.
The per-pass serial costs and the one-wave reading stand, so 3 and 4 are the work.
Cloud checks: pixel-identical frames for 1 and 2, the frame graph's RD_GRAPH_STATS for the barrier, and warpmodel.py on
the cost maps for 3 and 4.

### 8 Dec evening: segments on the 4090, workgroups, and a sample budget

The PC's segments test (40c39c52) made the sky much slower: Sky Half Res (Reprojected) 12.5 ms at K=1, 68.9 at K=4,
70.9 at K=4 without sharing, 120.7 at K=8; the octmap band 8.0, 15.4, 14.3, 25.4. The segments are the workgroup's z, so
they run on the same SMs as K=1 while the split about doubles the work (lavapipe +96%). The octmap band shows the real
bound: 1,024 rays in 8x8 groups is 16 workgroups, so about 16 of the 4090's 128 SMs get sky work at all. That fits the
earlier 4090 numbers (4x the rays through 4x the groups cost 1.85x; 4x the octmap rows 1.5x) and the landscape's same
pass at 36% SM against the meadow's 2-3%. So the lever is more workgroups for the same rays: RD_SKY_GROUP=8x4|4x4 (the
compute passes' workgroup; default 8x8), frames identical on lavapipe (4x4 99 dB; 8x4 75.6 dB, the runs' own spread).
Splitting a pass into row bands would not give short async dispatches (each band's rays still run to their end on few
SMs); bounded dispatches need the march split in time with the ray's state kept between dispatches (wavefront path
tracing: Laine, Karras and Aila, HPG 2013), the next design if the frame graph's async coupling needs it (NVIDIA,
"Advanced API Performance: Async Compute and Overlap": don't use long async workloads unless they finish before the sync
queue depends on them).
A per-ray sample budget (past N in-cloud samples the fine steps take the long step) was tried and dropped: inside thick
cloud the long steps still sample, so even a budget of 1 left the longest rays' samples (53) and reads (838) unchanged; a
real cap needs growing steps, a visible change.
4090 (build 38918589, meadow raster, settled; Sky Half Res (Reprojected) and Sky Octmap Half Res): 8x8 12.7 and 8.1 ms,
8x4 12.3 and 7.6, 4x4 9.1 and 6.5. 4x4 is the default (compute_group 2): about 5 ms a frame, identical frames.

## Sky shader size and compile time (8 Dec 2026; issue 435)

On the 4090 each new sky variant held its first frame for about 150 s compiling (three variants, about 50 s each in
the driver). Measured without a GPU on Mesa's RADV null device (navi31, RADV_DEBUG=shaderstats, the SPIR-V the engine
hands the driver dumped on lavapipe with MESA_SPIRV_DUMP_PATH; the terrain and path tracing threads' method), the
cloud-marching variants of the sky were 362k instructions, 1.9 MB of code and 81-91 s to compile; the GPU's instruction
cache holds a small fraction of that (NVIDIA, "Improving GPU Performance by Reducing Instruction Cache Misses", 2024).
The SPIR-V's call graph showed why: GLSL drivers inline every call, and the cloud density (cells, shape, erosion, a few
thousand instructions) was called from 16 places in the march and 7 more in the air's cloud shadow, and some of those
inside constant-count loops the driver may unroll (one copy per trip).

Cut, frames identical (lavapipe 75.6 dB against the previous build, the runs' own spread):
- The two sets of four sky-occlusion probes come from one loop; the two near light samples from one loop; the march
  to the layer's top from one call site; the cloud lights' loop bounded by their count.
- Loops reading the density take their count from kept(n) (WeatherClouds' GLSL: n plus a uniform that is always 0), a
  count the driver cannot see as constant, so it keeps the loop rolled; [[dont_unroll]] replaces it where the shading
  language has it. The storm and effector loops are bounded by their counts instead of 8 with a break.
RADV: 362k -> 240k instructions, 1.9 -> 1.25 MB, compile 81-91 s -> 35 s for the cloud variants. Lavapipe, as a side
effect: Sky Half Res (Reprojected) -17%, Sky Octmap Half Res -28%.
9 Dec: [[dont_unroll]] (shading language, 223bf3f6) replaces kept(); the air's march takes its three stretches from one
call site and both lights' cloud shadow from one. RADV: the quarter-resolution variants 140k -> 88k and 88k -> 53k
instructions (compile 13 -> 4 s, 12 -> 3 s); cloud variants 240k, compile 35 -> 30 s. Frames identical (75.6 dB).
9 Dec, later: every coarse lighting read of a cloud sample (the sun path's coarse steps, the light grid's next level,
the march to the layer's top, the read 100 m above, the four sky probes) comes from one loop and one call site of the
density: their points do not depend on what the others read, so the loop walks them as phases in their old order, each
summed as before. The three sky-light marches over the clouds (ambient_top) from one site too. RADV: cloud variants
240k -> 150k instructions (1.25 -> 0.78 MB), compile 30 -> 15-17 s; frames identical (99 dB); lavapipe sky passes
unchanged (+1-2%, within its spread). What is left of the density in the cloud variant: the view sample, the two near
samples (detailed) and the cloud lights' loop.

## Sky cost: split lighting, a pixel's lighting over several threads (9 Dec 2026; issue 435)

The meadow PT frame (a8a59ab5, 1440p at 0.75, --gpu-profile) spends about 13 ms on the sky: Sky Half Res (Reprojected)
9.7 ms, Sky Octmap Half Res 3.3 ms, the air (Sky Quarter Res, from the sky-view table) 0.45 ms. The clean trace of the
same scene at 0.333 (nsight10_meadow_pt_033, --gpu-markers) has the two cloud passes at 6.6 and 3.5 ms in a 24.5 ms frame,
only partly beside other work. At 0.333 the view pass marches about 1,600 rays and the band 1,024, so they cost as long
as their longest rays, not by count (the one-wave reading above). The cost maps (lavapipe, cover 0.6 low sun) put most of
a long ray in its lighting: the worst rays make 838 density reads, 107 of them the view march and 731 the lighting (the
sun's path, the near samples, the read above, the sky probes) of their 54 in-cloud samples.

Research: no 2025-2026 cloud talk gives a cheaper route the sky does not already take (SIGGRAPH 2026 Advances has no
cloud talk; the WebGPU cloud renderers of 2025, Loboda ERK 2025 at 2.6 ms on an RX 7900 XT and TU Wien's weBIGeo at about
2.25 ms, march long steps then short ones, cheap samples first, half resolution with temporal accumulation). Smolder (Mueller,
IO Interactive, SIGGRAPH 2026 Advances) runs its volumes' lighting wave-cooperatively: once the transmittance falls,
threads share the lighting work at half or quarter rate through LDS. Here the threads to share with are idle on the 4090
(a one-wave pass), so the split goes the other way: more threads per pixel.

Split lighting: rendering/environment/sky/march_segments (now switched per frame, compiled again on change) gives each
pixel K invocations (the existing segment composite, z of the workgroup). With the weather sky's cloud_segment_split 1
(default) each walks the same view march (the cheap part, about an eighth of a long ray) and lights its own runs of four
samples (n >> 2 mod K, so the lighting LOD's reuse keeps its neighbour); the composite adds the shares (all but the last
invocation return opacity 0 and only their share of the cumulus light, seen through the air and the other layers in
front; the last carries the opacity, the depth and everything else). The longest chain drops from all of a ray's
lighting to about 1/K of it plus the view march; total work grows (the view march, the other layers and the air in front
run K times), which a one-wave pass has room for. Distance segments (cloud_segment_split 0) stay as they were.
Lavapipe (480x270, cover 0.6, 4x4 groups, RD_SKY_ASYNC=compute): K=2 and K=4 against K=1 55.2 and 55.1 dB (worst tile
53 dB; with one sample in K instead of runs of four, K=4 fell to 44 dB through the reuse spacing). Lavapipe measures the
sum, so it pays the extra work: half-res pass +66% (K=2), +139% (K=4). The 4090 line is pc-jobs/next-batch-sky-split.md.

## The CPU cloud bakes read the sky's cover map (9 Dec 2026)

The valley's slow-pool trace showed the CPU cloud bakes (the ground's cloud shadow, the sky's 40 km cloud shadow
and the light grid) taking 0.4 to 3.4 s each, every few seconds. Sampling the bake threads (gdb on a symbol build of
the weather bench) put about 65% of their time in `cover_type_at`: the two cover noises (the wind-stretched cover
noise and the cluster noise, each a rotated multi-octave value noise) computed at every density sample and again
at every cell centre `cells_at` looks at.

How shipped engines do it: Unreal's volumetric clouds render their sun shadow as a "Beer shadow map" on the GPU
from the same material the clouds march (Hillaire, Physically Based and Unified Volumetric Rendering in Frostbite,
SIGGRAPH 2015; Hillaire, SIGGRAPH 2020 Physically Based Shading course, Unreal's sky and clouds); Frostbite bakes its
cloud shadow texture on the GPU from the clouds' own 2D weather data (Hillaire 2016, Physically Based Sky,
Atmosphere and Cloud Rendering in Frostbite); Guerrilla's Nubis Cubed (2023) reads its 2D cloud map, baked once, in
every later pass and time-slices the rest. The common thread: the 2D cloud-type field is baked once and every
consumer reads it, it is never recomputed per sample.

Done: `WeatherClouds::cover_type_at` reads the cover map the sky already reads (the two bakes that bracket the
evolve, blended as `wc_cover_map` blends them, filtered as the sky's linear sampler), where it covers the point;
elsewhere, and with `cloud_cover_map` off, it computes the noises as before. The CPU's clouds now match the sky's
exactly where the sky uses the map. Env BERLENGA_CLOUD_CPU_COVER_MAP=0 restores the noises (A/B).

Cloud box, weather bench headless, `update_cloud_shadow()` (all three bakes, synchronous; low priority pool):
10.2 to 12.3 s before, 5.6 to 7.4 s after (-46%). The ground cloud shadow is byte-identical (8-bit); 12,288 density
queries over 24 km differ by at most 0.003 /m (where the map's 60 m texels smooth the noise), sums within 0.03%.

Still open: the rest of the bakes' time (shape noise reads, cells, wave clouds) is next; a GPU bake of the sky's
40 km shadow (no CPU reader needs it) and skipping bakes while clouds and sun stand still are the larger steps.

### Each cloud drawn once a round (24 Dec 2026)

The three bakes still kept about 1.5 cores of the cloud box busy without pause in the bamboo meadow (its clouds evolve and
the bakes go by the clock: a ground shadow a second, the sky's every 2 s, the light grid every 4 s). A sampler put the time
in the cumulus cells: `cells_at` drew the same few thousand clouds (their place, size, age, crown) again at every sample.

- `WeatherClouds::CellTable`: a bake draws every cell under its box once, on its first row, and all its samples look them
  up. Under a sun so low that the box holds more than 65,536 cells the samples draw them as before.
- `extinction_at` tests what is cheap first: above the highest cloud the surroundings can hold it returns before the cover
  is read, and between the clouds before the shape noise is.
- The light grid's occupancy test shares a voxel's corners with its neighbour.

Values are unchanged: ten weathers (fair, frozen, broken, mixed, stratocumulus, overcast, storms, an effector, a low sun,
mixed sizes), 70 baked shadow maps and light grids, bit for bit equal with the cover map off (with it on, two runs of the
same build differ too, since the map lands on another tick). Processor time in the meadow, per round: ground shadow 434 to
270 ms, the sky's 844 to 560, light grid 2,560 to 1,150: 1.5 cores to about 0.85.

Skipping rounds is not a saving: with evolving clouds a second changes 4.5% of the ground shadow's texels by over 2%.

What is left belongs on the GPU, as in shipped engines. Unreal's volumetric cloud draws its Beer shadow maps there, and
Nubis Cubed fills a 256 x 256 x 32 grid of summed density there over 8 frames for 0.1 to 0.2 ms. In order of ease: the
sky's 40 km shadow (nothing on the processor reads it), the light grid (its post stage and skip grid would move with it),
the ground shadow last (gameplay reads it on the processor, so it needs a read back a few frames late).

`PERF_FEATURES` counts it: `cloud_bakes`, `cloud_bakes_drawn` (equal to it) and `cloud_bake_us`.

## Sky cost: split lighting lit side by side, and the relaxed short steps on by default (10 Dec 2026; issue 435)

The 4090 run on d5117884 (meadow PT and raster at 0.75) put split lighting k2/k4 4 to 12% slower than k1 in the
half-res pass. The cause is in the warp, not the work: the compute group is 4x4 pixels by K invocations
(local_size_z = K), so a pixel's invocations sit in the same warp, and each lit its own runs of samples as the
march reached them. In SIMT a branch costs every lane the time of the lanes that take it, so while one
invocation lit its run the others waited, and the warp still ran every sample's lighting, plus each invocation's
march. Smolder (Mueller, SIGGRAPH 2026 Advances) gets its gain from lighting cooperatively across a wave, which
needs the lanes to light at the same time; Laine et al. 2013 (Megakernels considered harmful) is the general
case: divergent work in one kernel runs at the cost of its union.

Done: a dense sample's lighting inputs (point, distance, cover, step, visibility, extinction, profile, weight) go
into four register slots (selects, not an indexed array, which would go to memory), and a lighting loop runs
when they are due: at once with one invocation a pixel (the frame is byte-identical, 99 dB, and lavapipe cost
within its run-to-run spread), and with split lighting every K runs of four, when each invocation holds its own
run, so the pixel's invocations light their runs together, side by side. Lavapipe cannot show this (it measures
summed work: k2 +63..71% as before, 53 dB worst tile); the 4090 line decides.

Also from the same run, the unshipped cuts stacked on lavapipe (async compute sky, cover 0.6 shafts, two launches
each): cell table, baked sky probes, grazing cap 1.5 and relax 3 together -19..-23% half res, -8..-19% octmap,
47.1 dB worst tile; relax 3 alone -13% half res, -10.5% octmap, 48.3 dB; the cell table, the sky probes and the
grazing cap each within the 4% spread. cloud_refine_relax now defaults to 3 (the short steps lengthen up to three
times as the view's transmittance falls from 0.7 to 0.15, where a sample's share of the pixel is small); it also
shortens the longest rays (the ones deep in thick cloud), which is what bounds the 4090's sky passes.

## A ray's sample budget with growing steps (13 Dec 2026; PT gap lever 1)

The 4090's sky passes are one wave each, so they last as long as their longest rays (above). Research, latest first:
Unreal 5.6 still caps a view ray's samples (r.VolumetricCloud.ViewRaySampleMaxCount, 768, with the count growing with
the path to DistanceToSampleMaxCount); Frostbite (Hillaire 2016) and Nubis Cubed (Schneider 2023) grow their light steps
geometrically; Smolder (Mueller, SIGGRAPH 2026 Advances) shares a long ray's lighting across the wave instead (built here
as split lighting, 9 Dec). A plain cap (stop after N samples) was tried and dropped earlier: it cuts a cloud off. So the
budget here does not stop the ray: past cloud_sample_budget dense samples the march stops stepping back for short steps,
and every further step, clear or cloudy, is cloud_sample_growth (1.5) times the last, from one long step. A ray's samples
are then bounded (about log of the remaining path) and the far part of a long ray is still integrated, coarsely
(energy-conserving steps, so it keeps its opacity).

Default off (0). Lavapipe, 480x270, raster, no reprojection, against budget 0: weather bench --view=clouds_up, budget 16
77.6 dB (worst 32 px tile 58.8 dB), the longest ray's density reads 233 -> 198 (-15%); budget 8 48.5 dB (worst tile
36.8 dB, visible). --view=shafts --cover=0.6 --sun-up=8: budget 24 and 32 identical, 16 98.2 dB (worst tile 80 dB), 12
78.9 dB (62 dB). Few rays here take more than 16 samples, so lavapipe's sum barely moves; the 4090 pays the longest ray,
which is what the budget bounds. The cost map (--debug-cost) shows the radiance, not the cost, over the near clouds in
the shafts view, so its numbers there are not used. The 4090 A/B (meadow PT sky passes, budget 0 / 16 / 24 through the
grass bench's --sky-params) decides the default.

## Sky cost: a lighting budget a ray, and where the longest rays go (13 Dec 2026; issue 435)

Built on the sample budget (PR 475). Research, latest first: Unreal 5.5/5.6 bounds its view rays by sample count and
distance (r.VolumetricCloud.ViewRaySampleMaxCount, DistanceToSampleCountMax) and scales its shadow samples down along
the view ray (ShadowViewSampleCountScale); Nubis Cubed (Schneider 2023) reads a baked light field instead of marching
toward the sun; the HPG 2026 neural cloud shading paper replaces the light march with a small network (a later
option). The common move is to spend full lighting on the first samples of a ray only.

`cloud_light_budget` (0 off, the default): a ray's cloud samples past it are lit as the samples behind 85% of the
pixel's cover already are (no near detail reads, no sky probes, the grid read at the sample itself); outside the light
grid's box they also skip the coarse sun march and take four doubling steps from 256 m to the layer's top (16 reads
to 4). Lavapipe, 480x270, async compute sky, vs off:

| view | budget | half res | worst 32 px wave, reads p99 | worst 256 px tile |
|---|---|---|---|---|
| clouds_up | 8 | -4 to -8% | 182 -> 159 (-13%) | 49.0 dB |
| clouds_up | 16 | ~0 | 182 | 96 dB |
| shafts (low sun, cover 0.6) | 8 / 16 | within noise | unchanged | 75.6 / 76 dB |

Where the longest rays go: the cost map's top half (sky only; the bottom half is ground, which polluted earlier
maxima) in the low-sun horizon view shows the longest rays are clear-air long steps out to the far horizon (130 to 210
iterations, under 13 cloud samples), not lighting. A step budget (steps growing 1.1x past N iterations, as Frostbite
and Unreal's distance caps) cut the longest rays' iterations by half at N 64 but lost the far clouds (31.7 dB; N 96
36.9 dB; N 128 62 dB for -4%): not shipped. The exact lever for those rays is empty-space skipping past the light
grid's box, from the cells' reach mask (76.8 km window, 8 texels a 1.2 km cell): next.

Tried next (13 Dec, not shipped): a far empty-space skip on the cell lattice (per cell of the cells' 77 km window,
the Chebyshev radius of the block no cell's largest outline can reach and no deck can form in, read by the long
steps in clear air past the light grid's box, whole steps only). Frames byte-identical, but it never fired: every
cell's own cloud outline (0.2 to 0.95 cells round a middle inside the cell) reaches its cell, and at cover 0.3 and
up nearly every cell's cloud is present (present = cover x 2.9 against a uniform draw), so no cell is provably
clear; the gaps are between the clouds inside the cells, which the light grid's 3D skip already covers near the
camera. The grazing cap (cloud_steps_grazing_max 1.5) cuts the longest rays' iterations 210 -> 186 (wave p99
167 -> 154, 55 dB). The far horizon's long rays stay the open item: a far-field cache (the clouds past the light
grid's box marched into a low-rate panorama, Nubis's and Unreal's distant-cloud approach) is the next candidate.

## Sky cost: the far clouds from a panorama (14 Dec 2026; issue 435, plan stage 1)

Stage 1 of the 1 ms plan. The longest rays of the sky passes are the grazing ones over the horizon (130 to 210
clear-air iterations at a low sun, up to 200 km of path), and on the 4090 a pass costs its slowest warp, so they
set its time. Far clouds change slowly on screen: Nubis (Schneider, SIGGRAPH 2015, 2017; Nubis Cubed 2023) and
Frostbite (Hillaire 2016) keep their far skies over many frames, and Unreal's real-time sky light capture is
time-sliced over frames. A search for newer primary work (2025 and 2026 talks and engine notes) found no newer far
cloud cache; a 2026 engine blog (Cinevva) describes blending a baked horizon cubemap past a fade distance, the same
idea without parallax.

Built (rendering/environment/sky/far_panorama, off; RD_SKY_PANORAMA overrides): a cylindrical band of directions
(far_panorama_size 4096x640 over far_panorama_elevation -10 to 35 degrees) drawn by the sky shader's own half-res
pass (AT_PANORAMA_PASS), a band of columns a frame (far_panorama_frames 64), on async compute where the radiance
band runs. It holds the cumulus past cloud_far_split (12 km) from where it was started: premultiplied colour,
transmittance, and an opacity-weighted depth. Two take turns (read the last finished, draw the next). The screen and
radiance map passes march the cumulus up to the split and put the panorama's far clouds behind it, read along the
parallax (the direction from the panorama's origin to the point at its depth), while the camera stays within
cloud_far_panorama_reach (5%) of the split from that origin. A sun jump over a degree or another sky starts over.
The near side marches the whole ray's lattice of long steps up to the first past the split and the panorama from
there (marched with the steps of its own 12 km, the near side took eight times as many through clear air), so the
two together sample what the whole ray would. cloud_far_panorama_blend (a running mean over the turns) is off: it
kept the warm-up panorama (37.7 dB against the march; 46.1 dB without it). cloud_far_panorama 2 and 3 show the far
clouds alone, as read and as marched.

Lavapipe (480x270, panorama 2048x320 over 16 frames, frozen clouds, async compute variants):

| view | half res | octmap | worst 256 px tile |
|---|---|---|---|
| shafts, sun 12, cover 0.6, reprojected | -47% | -36% | 48.3 dB |
| shafts, no reprojection | -48% | -26% | 46.1 dB |
| fair, sun 40, cover 0.35, no reprojection | -57% | -24% | 48.7 dB |
| clouds overhead | -1% | -28% | 77.3 dB |

Mean march iterations a pixel -12 to -20%, but the 99th percentile only -2 to -8%: the longest rays left are the
near ones through cloud, so the 4090 (slowest warp) may gain less than lavapipe's summed work. The panorama itself
cost 490 to 560 ms a frame on lavapipe at this size (41k rays a frame, more than the 480x270 screen's): the 4090 line
(pc-jobs/next-batch-sky-far-panorama.md) measures it on the async queue, beside the frame, with splits 8, 12 and 20 km.

Found on the way: since the sky's uniforms became a ring of two (frame overlap), one buffer of the ring could keep
another viewport's lights (the boot splash's), and once the splash had gone every other frame drew no clouds at all.
Fixed in PR 509; 4090 sky timings taken since then measured about half the cloud work.

## Sky cost: plan stages 2, 4 and 5 (14 Dec 2026; issue 435)

Stage 2 (a 2D cloud map and tiling 3D noise) is already in: the cover map bake (cover and cluster channels round the
camera, 60 m texels, read by the sky and the CPU bakes) and the tiling noise volumes. What was left to bake was the
cell walk (wc_cells): run twice over, it moved the half-res pass by 0 to 0.6% on lavapipe (noise about 5%), so it is
under 3% of the cost and a bake of it gains nothing.

Stage 4 (distance-field steps; Hart 1996, Nubis Cubed 2023's max(sdf, step), Moinet and Neyret 2025's bounded
jumps) is the empty-space grid already in (cloud_skip, 128x128x32, whole long steps only): mean iterations -18%,
the 99th percentile -2%. Tried on top of it and parked (fork/clouds/parked_14dec/clear_reach.diff): an exact
analytic clearance, the gap to the nearest of the nine cells' widest outlines and the cover map's slope (per channel,
baked) to the deck threshold, jumped in whole long steps. Frames identical (99 dB), but mean iterations -0.5% (fair),
0 with a deck (cover 0.6: the deck may sit anywhere), the 99th percentile unchanged, and the pass 11 to 12% slower
from the extra reads. The cells are 1.2 km and every cell may hold a cloud, so no point is more than about half a cell
from an outline, a long step or two: the clear air left on the longest rays is between clouds, not round them.
Also tried and dropped: a whole-grid jump that also ended the short steps early (-1 to -3% iterations, 53.6 dB) and
fewer empty short steps before a long one (+3 to 4% slower).

cloud_debug_cost 2 splits a pixel's iterations by kind (red long steps in clear air / 1024, green short steps that
found nothing / 512, blue samples / 8192). Shafts view (sun 12, cover 0.6): mean 37.7 long, 15.6 empty short, 1.9
samples; at the 99th percentile 65 long, 76 empty short. The longest rays are grazing ones that skim cloud edges: the
long steps' cheap sample finds an edge, the short steps walk four empties and go back to long steps, over and over.
What shortens them is fewer such rays (the far panorama, stage 1) or a cheaper short step, not longer jumps.

Stage 5 (a near/far split) is stage 1's split: cloud_far_split (12 km) marches the near clouds every frame and takes
the far ones from the panorama; the 4090 line takes splits of 8, 12 and 20 km.

## Cell table and baked sky light on by default (RTX 4090, 22 Dec 2026)

A9 891cb8a6, grass bench meadow (bamboo sky), 2560x1440 at realtime 0.75, in-launch shots against three default
bases (k1, off, off_end): path traced, Sky Half Res (Reprojected) 11.02 ms (bases within 0.015 ms) -> 10.31 ms with
WeatherMap3D.cloud_cell_table (-6%), 10.51 ms with cloud_sky_vis (Octmap +0.09 ms); raster flat (5.85 and 5.84 vs
5.84-5.93 ms). Video memory +0.2 MB (table) and +18 MB (bake). The sky band matches the bases at their own spread.
Both are on by default; the grass and weather benches take --no-cell-table and --no-sky-vis for A/Bs. The grazing cap
(cloud_steps_grazing_max 1.5: half-res pass -14% path traced, -20% raster) stays at 3: that shot's far clouds sit
behind depth of field, so it needs a sharp horizon frame first. march_segments 2 and 4 cost more on both paths and
stay at 1.

## Sky cost: the cloud passes wait on instruction fetches (23 Dec 2026; issue 435)

The Nsight captures of 9 Dec read again, by which unit asks the L2 cache for what. The half-resolution cloud pass
(raster, 6.25 ms) runs 0.15 warp instructions a clock per SM, and its L2 requests come from the instruction and constant
cache of the GPC (GCC) 6.8% of the unit's peak against the texture units' 0.9%; the path traced frame's pass 10.7% against
2.7%, the radiance band 8.4% against 1.0%. The L2 hits (99%), so these are code and constants, not memory. The air's quarter
resolution pass, a small shader, runs its SMs at 32% with 0.4%. So the "one wave, longest ray" reading above
stands for how long the wave lasts, and this is why each step of it is slow: about one instruction fetched from the L2
for each one run. It also explains why four times the rays cost only 1.5 to 1.85 times as much (more rays share each fetch).

An SM's instruction cache is 128 KB on Volta and 46 KB on Turing, 16 bytes an instruction (Jia et al. 2019,
arXiv 1903.07486): some 8,000 instructions at best. NVIDIA's own case (blog, "Improving GPU Performance by Reducing
Instruction Cache Misses", 2024) lost its misses when the hot code went from 39,360 to 16,912 instructions. Ours, by RADV's
null device (navi31, final code; the number of instructions differs from NVIDIA's compiler, the ratios should hold):

| half-resolution compute pass | instructions | code | the march loop |
|---|---|---|---|
| before | 198,226 | 1.11 MB | three copies of the density, about 16,000 each |
| one call site for all lighting reads (point lights too) | 146,658 | 0.82 MB | two copies |
| `cloud_merged_march` | 119,572 | 0.66 MB | 16,400 in all, one copy |
| `cloud_merged_march` + `specialized_compute` | 73,819 | 0.39 MB | about 8,000 in all, one copy |
| the same, one copy of the wave march, no debug march | 52,349 | 0.27 MB | about 8,000 |

The radiance band: 140,707 before, then 114,909, 101,399 and 64,148. Leaving the showers out as well would give 56,428
and 49,704 (loop 8,260), but every sky with a shower would then lose the small version.

What else filled it, found by replacing one call at a time with zeros in the SPIR-V: the wave clouds' march, called once per
slab (9,500 instructions a copy; now one copy run twice), and the debug view of the far clouds, a whole second cumulus
march (9,000; now left out of the small version, as are the dust storms). The radiance band goes from 64,148 to 51,615.
The wave slabs carry no `hint_specialize`: a sky over terrain has them set nearly always, even with no wave cloud in
sight, so it would have lost the small version. Code that never runs costs few fetches, so this step mostly buys
compile time and fewer live registers; the march loop is what the fetches wait on.

Two techniques, both leaving the image as it is:
- **One loop, one density read a turn** (`WeatherSkyMaterial.cloud_merged_march`). The march's step and the reads of a
  sample's lighting (near, coarse, light grid, to the top, 100 m up, four sky probes, point lights) were nested loops,
  each call site a whole copy of the density. Now one loop runs one density read a turn, either the march's next step or
  the next read of the sample in flight. This is loop merging, or iteration delaying (Han and Abdelrahman, "Reducing Branch
  Divergence in GPU Programs", 2011; the while-while against if-if traversal loops of Aila and Laine 2009; Damani et al.,
  "Speculative Reconvergence for Improved SIMT Efficiency", CGO 2020): rays marching and rays lighting also share the
  same instructions in the same turn instead of waiting for each other.
- **A second version of the shader for the usual sky** (`rendering/environment/sky/specialized_compute` and the
  shading language's `hint_specialize`). Close to half of the density's code serves storms, lake-effect bands, density
  effectors and scud, which most skies do not have; branches skip it, but it sits between the parts that run. The
  engine compiles the compute passes again with the hinted uniforms as constants at their defaults, so the driver
  drops it, and uses that version while a material has them all there. A storm switches back to the general version by
  itself, with no compilation to wait for. A passing shower stays in the small version: it has no tower, anvil or
  shelf, so what only deep storms have is gated by its own uniform (`cloud_storm_deep_count`). With that, clear air
  between the clouds is also passed before the shape noise under a shower, as it already was without one. Specialising
  shaders on the uniform values they mostly run with: Crawford and O'Boyle, "Specialization Opportunities in Graphical
  Workloads", PACT 2019; the general version standing in until the small one has compiled is how ubershaders are used
  (Godot 4.4's own, Dolphin 2017).

Looked for and not found: a newer shipped or published way to cut a cloud march's cost than those already here. The
SIGGRAPH 2026 Advances course has one volume talk (Smolder, Mueller), used above for split lighting; the Unreal 5.8 and 5.9
release notes have nothing on clouds.

Image, lavapipe, raster, 480x270, 150 frames, both on: fair sky 70.7 dB against both off (largest difference 3 of 255),
a deep storm with a light in the clouds 70.2 dB (2), a passing shower against main before the change 66.3 dB (4). Two
runs of one build differ by about 75 dB. After the wave and debug change: fair sky 74.2 dB (2), lenticular view 66.3 dB (2). The path traced frame, 320x180: 90.5 dB (1).

Both are off until the 4090 has timed them.

The two open horizon levers, judged on a sharp horizon frame (weather bench --view=shafts --fov=30 --cover=0.5, raster,
960x540, lavapipe, still camera) against a cap of 6; share of sky pixels off by more than 2 of 255, and the worst 60-row
band:

| | pixels off | worst band | at the far clouds' edges |
|---|---|---|---|
| `cloud_steps_grazing_max` 3 (default until 23 Dec) | 0.07% | 57.1 dB | the reference |
| 2 | 0.34% | 50.8 dB | clean |
| 1.5 | 1.22% | 47.3 dB | stippled: rejected |
| 3 with `far_panorama` | | 49.4 dB | clean |

So 2 is the default since 23 Dec; the 4090 still has to time it. The panorama with the camera flying sideways at 60 m/s (--fly=60,0,0, 640x360, 240 frames):
47.8 dB against the march, worst 60-row band 41.6 dB, the clouds in place; one far edge a little rougher at 7 times
enlargement. Its speed is what is left to measure.

## Hidden sky: clouds behind the ground are not marched (23 Dec 2026)

Valley raster on the RTX 4090 (1920x1080 to 1440p): the screen's cloud pass costs 3.1 ms, and about 3% of the picture is
sky. The pass runs beside the opaque pass on the async compute queue, before the frame's depth is known, so it drew the
clouds behind the mountains too.

What others do: Unreal's volumetric cloud and Smolder (Mueller, SIGGRAPH Advances 2026: "we just stop the raymarch when
we reach the pixel's depth") trace after the opaque pass and end each ray at its depth. Nubis (Schneider 2015 to 2023)
keeps its pixels over 16 frames, as here. Waiting for the depth would cost this pass its place beside the opaque pass,
and a pixel that is never drawn has no history to show when what hid it moves aside. Nothing newer on either was found.

Built (rendering/environment/sky/skip_hidden, on; RD_SKY_SKIP_HIDDEN=0 off):
- After the sky draw, sky_hidden_mask.glsl marks each 8 x 8 block of the screen that has sky within 32 pixels of it, and
  carries how long the block's direction has been on screen. The path tracer hands it the mask of its after-trace sky.
  The mask is laid over the screen as the sky's own passes are; under dynamic resolution the frame fills only the top left
  of the depth, and each block reads its share of that part.
- Next frame's half resolution pass looks its pixels up there through last frame's camera, and keeps the history where no
  sky is near and the direction has been on screen for 192 frames (all the samples a pixel's mean holds).
- The hidden part is drawn as well for 64 frames in a row, one 8x8 block's worth, then kept for 256: a hidden pixel is at most
  320 frames old (5 s at 60 fps), the same while the camera turns. In a row, so that neighbours are of one age, as where the sky
  shows. First each 21st frame drew it, which left neighbouring pixels up to 1,344 frames apart. The clouds had moved and changed in
  between, and an uncovered cloud had a jagged edge for a second. All of the part in a frame: the pass lasts as long as its longest
  ray (above, "what bounds the 4090 passes"), so a share of the hidden rays each frame would cost as much as all of them.
- The quarter resolution pass (0.5 ms, the air) leaves out the same parts. It has no history: they keep the last full
  frame's colour, at most 20 frames old, 4 in a turn. It is drawn whole while the exposure moves.

Measured on lavapipe, on against off:
- Sky that shows, with the ridge or board in front: 0 px differ in a compute pass with a frozen sky, at most 3 of 255 in the
  weather sky.
- Two thirds of the view uncovered in one frame (weather bench --sky-hidden=630, clouds drifting, the sun moving 0.05 degrees a
  second, with the drift fix below and alternate frames): 42.2 dB in the first frame, 42.6 dB 16 frames later, 44.5 dB after 64.
  8 x 8 against itself one revisit later is 42.3 dB. The far clouds are whole at once; the edge of the nearest cloud is a pixel or two
  harder for about a second. With each 21st frame drawn it was 34.7 dB and the edges were jagged.
- The same after 400 frames of a 12 degree a second turn (async_sky bench --wall --reveal): 42.2 dB.
- The path tracer (async_sky bench --pt --wall --reveal, a see-through pane in front of the sky): 56.3 dB with the ridge in
  front, 46.8 dB in the frame it goes, noise included.
- The cloud pass with the board in front: about 125 ms to 50 ms, the air pass about halved, with a third of the view
  still sky.

### After a jump of the camera (24 Dec 2026)

Two pictures of a 4090 run, each taken after the camera had been put elsewhere, showed torn cloud edges, and black squares of
8 x 8 pixels past a ridge. Both are the reprojected half resolution pass:

- The history followed the camera however far it went. 600 m to the side under a layer 1500 m up, it bent the clouds of the old
  place over the new view and kept them for a second. Unreal and Unity drop the history at a camera cut, which their games or
  cameras announce. Here a move of over 50 m in a frame, by which the layer also moves more than a sixteenth of the picture, starts the
  history again. A fast flight's slow frame stays under it, and a turn alone never counts: the history is right there. The clouds'
  own drift counts as well. Under a fast weather clock (`--drift=200`, metres a frame) the history starts again on every frame and
  the sky is one frame's pixels, interpolated: soft, 39 dB from the settled sky. Followed at that speed, the history was torn, 28 to 29 dB.
- The mask of the hidden sky is read where a pixel's direction was, the history where its cloud was. After a jump these
  are different places: a pixel could be left out as hidden and have its history off the screen, so nothing was drawn at
  all. Hidden sky is now skipped only while the layer moves by no more than a block of the mask, and a pixel without
  history shows the nearest edge of it and starts anew.

`docs/bench/async_sky --jump=F` (640x360, lavapipe, still clouds), the first frame after the jump against the settled sky of a
camera that was there from the start:

| | before | now |
|---|---|---|
| Forward+ | 24.3 dB, 869 black pixels | 38.1 dB, none |
| Mobile | 30.2 dB | 37.8 dB |
| path traced (320x180) | 30.1 dB | 33.7 dB |

A slow walk (`--move=0.1`) and a turn of 9 degrees a frame past the ridge (`--whip`) give the same picture to the bit as before.
The Precheck repeats the three rows.

## Two frames' rays together, every second frame (23 Dec 2026)

RTX 4090, 1920x1080 to 1440p, the tree of 22 Dec: the screen's cloud pass costs 2.7 to 3.1 ms in the meadow and the valley, raster and
path traced, the air pass 0.5 ms and the radiance map's band 0.4 to 1.8 ms.

Research, newest first: Smolder (Mueller, SIGGRAPH Advances 2026) traces every pixel every frame and lowers the lighting rate behind
dense smoke, which is in (6 Dec). Muth's thesis (TU Wien 2026) marches at half resolution with at most 32 samples a ray: 2.25 ms at
worst for 1280x720 rays on a 5070 Ti, far cheaper a ray than ours, because its clouds are baked weather data read from textures and end
in a fog; ours are evaluated, change shape and keep edges at 15 m (6 Dec, why a baked clipmap was not built). The Unreal 5.8 notes have nothing on clouds. Unreal's real-time sky
capture spreads its steps, clouds among them, over frames, one kind of work in each. No cheaper march was found; what is left
is when the rays run.

The pass lasts as long as its longest ray ("what bounds the 4090 passes"), with most of the GPU idle: four times the rays through four
times the groups cost 1.85 times as much, four times the radiance map's rows 1.5 times. So rays are cheaper by the batch.

Built (rendering/environment/sky/alternate_frames, on; RD_SKY_ALTERNATE=0 off; 8x8 blocks only):
- Odd frames draw two pixels of each 8x8 block, four rows apart. That is one regular grid of 8x4 blocks, so the pass stays one
  dispatch. Each pixel keeps its 64 frame period, its jitter and its place in the running mean. A sky shader reads the rows'
  spacing as REPROJECTION_BLOCK_HEIGHT.
- Even frames draw no rays for the screen. The resolve moves the history along; the few pixels a slow turn reveals show the history's
  edge for that frame, marked by a negative distance so that the next samples replace them.
- Even frames draw two bands of the time-sliced radiance map, so the two batches do not meet in one frame. The first far shadow
  cascade is drawn in even frames too, by the same counter (the renderer's; the engine's stands still over an extra draw).
- A view whose edge moves by more than a block (8 pixels) a frame draws every frame, as before, as does a new projection or a camera
  that moves the layer that far (a cut, a flight close to it). A view not drawn
  in the last frame does not wait for its turn.
- The resolve's clamp takes five rows instead of three, so its box is as tall as before.

Found on the way: black dots along sunlit rims with 8x8 blocks, on and off alike, none with 4x4. The Catmull-Rom read of the history
rings below zero beside a rim many times brighter than the sky, and was cut to black there. The read is now held to the range of its
nearest four pixels (the deringing in AMD's FSR 2).

Measured on lavapipe (compute passes, 640x360, 200 frames), PSNR against 4x4 blocks and against each other:

| view | off, against 4x4 | on, against 4x4 | on against off |
|---|---|---|---|
| clouds drifting | 43.5 dB | 43.3 dB | 46.3 dB |
| frozen | 42.8 dB | 42.3 dB | 45.7 dB |
| turning 3 degrees a second | 43.6 dB | 43.7 dB | 45.7 dB |
| sharp horizon, low sun (deringed) | 34.7 dB | 34.3 dB | 40.6 dB |

At 100% on the horizon view the thin lit rims are kept better with it on, since a box sees twice the rows. The bench's test sky, thin
stripes toward the horizon, comes closer to 4x4 too (32.6 dB off, 33.4 on). The 4090 has not timed it.

## Clouds on the wind under the reprojection (24 Dec 2026)

A near cumulus drifting on the wind smeared and kept a dotted fringe, however long the camera stood still. Three causes:
- Clear sky has no distance, so beside a cloud it stood still while the cloud moved into it: the leading edge advanced only at
  the pixels just drawn, as a grid of dots. A pixel without a distance now takes the nearest one of the 3x3 round it (velocity
  dilation, Karis, "High Quality Temporal Supersampling", SIGGRAPH 2014). This was nearly all of it.
- The drift reached the sky with the rest of the weather's state, four times a second (WeatherMap3D.update_rate): a cloud
  overhead stepped 1.3 pixels at 360 lines, and each step left a grid in the half-filled blocks. What moves on the wind now goes out
  every frame (set_cloud_motion); the clouds' growth stays at the state's rate, with the cover map that blends by it.
- 4x4 blocks kept the sky at infinity: no drift and no parallax. They carry distances now, as 8x8 and 16x16 do.

Measured on lavapipe, a cumulus overhead, 640x360, still camera, 210 frames, against the clouds with every pixel drawn (which are not
free of noise themselves):

| blocks | before | after |
|---|---|---|
| 8x8 (default) | 35.5 dB, worst tile 23.6 | 45.6 dB, worst tile 38.8 |
| 4x4 | 44.9 dB, worst tile 36.6 | 47.6 dB, worst tile 39.5 |

A distance is cleared when a sample meets no cloud. Kept, as before, the clear sky a cloud had left went on moving with it, and with the
drift in fractions of a pixel a frame it showed as a darker patch behind the cloud (700 frames).

Tried and left out: carrying the distances to a random one of the nearest pixels, so that they move a fraction of a pixel a frame on
average. It did not cure the patch, and left the cloud's trailing edge ragged.

## The resolve without its copies (24 Dec 2026)

Around the clouds' reprojection stood three copies of the whole screen and, under an upscaler, one more pass over all of it: the new
resolve copied to be next frame's history, its distances likewise, and the result copied or resampled for the sky draw to read.

- Two resolves take turns, as Unreal's volumetric render target does: this frame's is written from last frame's, and nothing is copied.
- Under a temporal upscaler the resolve is read at the frame's jitter (Catmull-Rom, held to the range of its four neighbours). The sky draw
  does that itself now, so only where the sky shows; in a meadow most of the screen is ground. A resolve kept at half the screen's
  resolution (`rendering/environment/sky/reprojection_resolution`) still has a pass of its own.
- The search for a gap in the history stops at the first one it finds.

One 16 MB texture less at 1920x1080. On an RTX 4090 the resolve and what follows it took 0.58 ms in the meadow (raster, 1920x1080
drawn); what of it is left has not been timed there.

The picture: without an upscaler no byte differs from before (weather bench, broken clouds with shafts, 90 frames, 640x360). With FSR2 at
0.75, 23 pixels of 230,400 differ by more than 8 of 255 (at most 14). That is rounding FSR2 makes larger: a 0.05% change in brightness gives
22 pixels (at most 15).

## The cover map ahead of time on one worker (24 Dec 2026)

The cover map is baked for three seconds ahead while the sky blends the two it has, so nothing waits for it. Yet it was a high priority task
for every worker at once, and the frame's own tasks queued behind it: on an RTX 4090 at 30 steps a second the meadow had a frame about 8 ms
longer every 90 frames (five shots, 13 of 13 such frames; none with the clock stopped).

- A bake ahead of the sky takes one worker (0.2 to 0.3 s of one core here). Where that is more than half the lead, the next one takes twice as
  many. The first bake and those after a jump of the camera's or the clock's still take all of them: the sky has no map until then.
- High priority stays. As a low priority task it waited for minutes behind the long jobs.
- The bake writes the texture's bytes on the worker and hands them over; the main thread copied 8 MB twice.
- The texture a pair lets go of takes the next map, where each bake made a new one. (No longer: see "The cover map goes up from its worker".)

The values are the same. `--verbose` prints each bake's time, its workers and whether the texture was kept.

## The air in blocks under the reprojection (24 Dec 2026)

Reprojected, the half resolution pass draws one screen pixel of each 8x8 block. The projection turned its ray to that pixel, but
the uv stayed at the block's center, and the clear sky behind the clouds (`QUARTER_RES_COLOR`) is read by uv. So all 64 pixels of a
block got the same air: flat blocks that no number of frames settled, seen where the air changes fast, round the sun. `SCREEN_UV` and
volumetric fog in that pass had the same fault. The uv now goes to the drawn pixel (`reproject_uv`, sky.glsl).

Mobile on lavapipe, 320x148, clear sky beside the sun, the step from one column to the next, of 255:

| | at a block's edge | elsewhere |
|---|---|---|
| before, frame 200 | 6.9 | 0.3 |
| after, frame 200 | 0.9 | 0.8 |

## The fog over the sky, once (24 Dec 2026)

The same weather gave Forward+ a sky up to half again as bright toward the sun as Mobile's. By design the two split the
haze differently: on Forward+ the froxels draw its first 1.5 km and the sky's air the rest, on Mobile, without froxels, the sky
draws all of it. The sum should agree.

Measured on a clear sky (sun 45 degrees up, 32 km visibility, the green channel in linear light, 27 directions), against the
haze's own arithmetic: the sky's part fits on both. A bare fog box of the same density in front of a white wall dims it as
exp(-density x distance) says, to 2.5%. The sky behind the froxels was dimmed by three times that: `sky_finish()` laid the
environment's fog over the output of every sky pass, and WeatherSkyMaterial's air goes through three (quarter resolution, half
resolution, the screen). Godot's shader does the same.

The fog is now added in the screen's pass only, which holds the whole sky. A sky shader's own `FOG` still applies in the
passes that write it. The environment's exponential fog at a `fog_sky_affect` between 0 and 1 had the same fault, on Mobile too.

| | before | now |
|---|---|---|
| the sky behind the froxels, share left at 40 degrees up (0.893 by the arithmetic) | 0.722 | 0.897 |
| Forward+ sky over Mobile sky, 27 directions | 1.08 to 1.52 | 0.92 to 1.07 |

What is left has two known causes: the froxels scatter with Henyey-Greenstein and the sky with Cornette-Shanks (at g 0.6, 27%
apart straight at the sun), and the froxels take the sun's light as the scene sets it, not dimmed by the haze above.

`docs/bench/sky_fog` draws one even sky in one pass and in three behind each fog; the Precheck runs it on both renderers. The
engine before fails it: 0.35 of the sky left for 0.61 behind the froxels, 0.24 for 0.50 behind the exponential fog.

## The sky holds the textures it reads (24 Dec 2026)

The valley's test pictures of an RTX 4090 had clouds in squares where the settled sky has none, with a resting camera, only in the shots
taken after the weather had run. The bench stops the weather and draws one more frame for the picture.

Stopped weather needs one cover map, not a pair, so `_step_cover_map()` lets both bakes go at once. It kept the older one until the sky had
its successor and dropped the newer one. The sky hears of either at the next push, up to a quarter of a second later (`update_rate`), and a
sampler whose texture is freed reads its white default: full cover everywhere. The reprojection takes the few pixels it draws in such a frame
into the whole block, so they became squares. While the weather runs the pair hands over in turn and nothing is freed early.

`WeatherSkyMaterial` now holds each cloud texture it was given until the next one comes, whatever its maker does with it: the cover map's
two, the light grid's two, the skip grid, the shadow map and the wave and lake fields.

The cells' table (`cloud_cell_table`) copies the sky's cloud uniforms, the cover map with them, and it was made before the push of the same
physics step. So in a push frame it could still read the map the push took away. While the weather ran it was also baked for the evolve
before the push, and the sky, which takes the table only at its own evolve, worked every cell out itself in those frames, up to four a
second. The push now comes first.

Check: `docs/bench/weather/held_textures.gd` stops running weather four times and asks each frame that the textures given to the sky and
the table are alive and that the table has the sky's evolve (a minute on lavapipe, no sky drawn; in the Precheck's tests as
`held_textures`). Without either change the sky's two maps are freed in 11 and 22 of 251 frames. With the first alone the table's are freed
in 2 and 2 of 243 and it is late in 4 of 290. With both, none.

## The cover map goes up from its worker (24 Dec 2026)

Every three seconds a new cover map landed, and the main thread wrote its 8 MB into the texture the pair had let go of: a physics step
of 1.5 to 5 ms on a cloud processor, a long frame every 90. Writing into a texture that exists is ordered with the frames that read it, so it
belongs to the frame. A new texture is nobody's yet: the engine makes it on the calling thread and sends its texels over the transfer queue
([Khronos' Vulkan tutorial](https://docs.vulkan.org/tutorial/latest/Synchronization/Transfer_Queues_Streaming/02_non_blocking_uploads.html) and Unity's
[asynchronous texture upload](https://docs.unity3d.com/Manual/AsyncTextureUpload.html) do the same).

The worker that bakes the last row now makes the texture, and the main thread takes over the reference. The spare texture is gone, 8 MB
less held, and so is the list of retired ones, since the sky's material holds what it reads. The texels are the same.

The cells' table, the shafts, the sky-view table and the sky's visibility copy the material's parameters once a step. A script that sets
something of the weather in `_process` pushes the sky on to the next maps after that, and the copies would read freed ones for a frame. So
the material also keeps the textures it has let go of until the step's copies are taken anew (`release_replaced_textures()`). The check pushes
every frame half of the time: 2 of 223 frames without this, none with it. In such a frame the table is still of the evolve before, and the
sky works its cells out itself.

Check: `BERLENGA_SLOW_TICK_MS=1` with `docs/bench/weather/held_textures.gd` prints each weather step over 1 ms with its parts; the Precheck counts
those with the cover map: 14 and 15 in a run before, 0 to 4 in six runs after, for 13 maps.
Those left are the main thread put aside while it starts the worker, on four busy cores.

## The Mobile renderer's passes from a small shader (27 Dec 2026)

A Galaxy S25 (Adreno 830) lost its device the first time it drew the weather sky. The last frame's profile has 806 ms for the
radiance map's half resolution pass, about 16,000 texels, where a texel marches 18 steps with 24 density reads on average. The
same shader took it 28 s to compile, with the app standing still.

An Adreno runs a shader from an instruction cache of 16 KB, and Qualcomm's guides call fitting it critical. The Mobile renderer
draws these passes by raster (its phones have no derivatives in compute), so it had the general code, about 200,000 instructions
by RADV's count, while Forward+ had the small one of 23 Dec.

`rendering/environment/sky/mobile/specialized_passes` gives raster the same treatment, a step further: a version of the shader for
each set of `hint_specialize` uniforms that a material leaves at their defaults, not only for all of them. A storm keeps its deep
cumulus code and still loses the lake bands and the dust. Mesa does this inside its drivers (inlinable uniforms), and Crawford
and O'Boyle measured it across engines (PACT 2019).

Versions compile on a worker. Until the first is there the passes are cleared (air, no clouds) and the reprojection's history
starts with the first clouds; when the weather changes the set, the version drawn so far stands in for the next, and only its new
kinds of cloud are late. `get_rendering_not_ready_reasons()` reports the compiles, so a loading screen can wait for them.

| lavapipe, Mobile, the default weather sky | general | small |
| --- | --- | --- |
| the four passes' pipelines | 27.1 s | 9.6 s |
| picture after 140 frames, 480 x 222 | | every pixel the same |

`BERLENGA_SKY_LAYER_VARIANTS=0` goes back.

### The kinds of cloud a phone's sky lacks (29 Dec)

A sky full of clouds takes 49 ms of a Galaxy S25's GPU at half size, 42 of them in the march (142 and 100 on a Galaxy A35). Its
shader was still far past the instruction cache, and what filled it was mostly not in the sky. Leaving out one kind at a time,
the half resolution pass counted by Mesa's compiler for the Adreno 830 (spills are values that found no register and go through
memory) and by Arm's for the Mali-G68 (cycles):

| left out | instructions | spills, writes / reads | Mali arithmetic / load and store |
| --- | --- | --- | --- |
| nothing | 117,971 | 321 / 339 | 977 / 1060 |
| mountain wave clouds | 89,615 | 265 / 177 | 758 / 873 |
| storms and showers | 91,552 | 91 / 38 | |
| the mid and high sheets, contrails | 84,190 | 183 / 139 | |
| towns' and cloud lights | 112,246 | 293 / 312 | |
| waves, storms and lights: the usual fair sky, with thin sheets | 61,999 | 27 / 27 | 700 / 663 |
| all of them | 50,151 | 0 / 0 | 491 / 530 |

So on Mobile the wave slabs, the storms' count, the two sheets' covers and the counts of cloud lights and towns carry the hint as
well (`HINT_SPECIALIZE_MOBILE`). Each set has its own version there, so a sky that has one of them loses only that one. The slabs
are now sent as zero where no wave cloud can form, which over most terrain is most of the time. Forward+ keeps its hints: it has
one small version, and a sky over terrain would lose it whenever a wave cloud can form.

Contrails stay in the code: their traffic is not zero by default.

### Clear air in a small loop (29 Dec)

With clouds in view the half resolution march takes 43 ms of a Galaxy S25's GPU a frame. Halving the long steps takes it to 26,
while leaving out about half of the shader's instructions, few of them in the march's loop, takes it from 46 to 41 only. So the time goes
with the turns of the loop, and each turn runs the whole density: far more code than the 16 KB cache holds, fetched again each
turn, for every pixel of a group as long as one of them needs it. Most turns are long steps through clear air.

On Mobile those now have a loop of their own (`wc_clear_air()`): the empty-space grid first, then the cells' own outlines from
the cell table, and nothing else. It ends at the first point that may hold cloud, and the density's loop goes on from there. A
group's pixels also reach their clouds before the long code runs, where they used to run it for each other's clear air; Aila and
Laine's while-while traversal (HPG 2009) does the same for rays.

It passes only points where the density returns zero before its noise, on the same steps, so the picture stays. It rests with
storms, lake bands, fractus and effectors, whose clouds reach out of their cells. `cloud_clear_loop` false goes back.

| lavapipe, 640 x 296, cover 0.45, mean over the sky | before | after |
| --- | --- | --- |
| turns of the density's loop a pixel | 45.7 | 19.4 |
| density reads a pixel, lighting included | 57.6 | 31.1 |

Not timed on a phone yet, and on the CPU no faster.

The picture with the loop against without, settled, two launches: 54.8 dB at cover 0.45, 56.2 at 0.2, 48.4 at 0.7, 45.4 at 0.9.
Two launches of the old march differ as much (48.6 and 45.7 at 0.7 and 0.9): the maps bake on worker threads.


### What the clouds' loop holds (30 Dec)

A Galaxy S25 (Adreno 830) draws some versions of this sky wrong: smooth clouds without their erosion, right only in the first
pixels of each 8 x 8 group, and no haze in front of them. A Galaxy A35 and lavapipe draw every version right. The S25's driver
reports 48 of 48 registers and values parked in memory for every version, right and wrong ones alike, and in the wrong ones what
crosses the march's loop comes back changed. Rewriting single expressions moved the fault about and never cured it.

So the loop has to hold less. Mesa's compiler for the same chip, asked for the fullest point of the half resolution program
(half registers; the chip has 384):

| | before | after | spill writes before / after |
| --- | --- | --- | --- |
| the usual fair sky | 455 | 372 | 25 / 25 |
| every kind of cloud | 511 | 386 | 226 / 88 |

The fullest point is a noise loop inside the density read, where the march's state, a sample's lighting state and the sky's own
values are all alive. What went:

- the sun's and the sky's colours: the march sums the three shares (sun, sky from below, sky from above) and the colours are
  read after it, as are the air behind the clouds and the higher layers' sun;
- a sample's point, the next read's point, the light grid's level and the baked sky's values, each worked out again from the
  distance along the ray;
- twelve switches and small numbers, now bits of one word, and eight shares and optical depths, now half floats in pairs.

Moving statements alone changes nothing: a compiler already does that. The picture stays: 43 to 45 dB against the old loop at
320 x 148, as much as two launches of the old one differ, and 37 dB (two launches 38) under a storm, a town and two lights in the
clouds at night. Not proven on the S25 yet.