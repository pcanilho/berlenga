# GTA VI technique gap backlog

Research note, 16 Dec 2026. Paulo asked for the GTA VI comparison to be kept as one list of features to work
on. This is technique parity only: what an engine needs to show the same kind of thing, never a recreation of
their content. **Nothing here is scheduled**: performance and fixes come first, and the look work is paused.

Sources, newest first: Digital Foundry's launch tech review and console comparison (Nov 2026), Digital
Foundry on the Extended Look (Aug 2026), Digital Foundry on trailer 2 (May 2025), trailer 1 (Dec 2023).
Rockstar publishes nothing on GTA VI's renderer, so every "they show" is read from footage and analysis;
items marked *inferred* guess the technique from what is visible. The one published Rockstar source in
the same lineage is Bauer's RDR2 sky talk (SIGGRAPH 2019 Advances). Our side was checked against fork main
7e31888e (docs/ideas and code), not memory.

The bigger gap is cost, not looks: GTA VI runs at 30 fps at about 1440p internal on a PS5, with a spatial
upscale; our path-traced sea alone costs 73 ms on a 4090.

## Top 5 to build when the look work resumes


1. **Murky swamp and river water** (Water): About 1 day (presets + contract read); 2 to 3 days with sediment from the flow.
2. **Ray-traced GI as the base of the raster frame** (Lighting): No new build: the 4090 gate in the queued run, then High turns it on.
3. **Wet characters: rain on skin and a waterline after wading** (Water): 2 to 3 days.
4. **Ground decals: grime, stains, cracks** (Ground): 2 to 3 days.
5. **Raster underwater light: sun shafts and bubbles** (Water): 3 to 4 days.

## Performance budget: a realistic 4090 target for each visual

Paulo (16 Dec): the point of the exercise is also a realistic cost target for each visual. The targets below are the
best published per-pass costs, scaled to the RTX 4090 at 1440p output with DLSS from about 0.67 to 0.75 (1.6 to
2.1 MP internal), and fitted inside one 60 fps frame (16.7 ms) for raster and for path tracing.

**GTA VI's whole frame.** Digital Foundry: 30 fps (33.3 ms) at about 1440p internal on a base PS5, no dynamic
resolution, a spatial upscale; PS5 Pro adds RT shadows and PSSR. Scaled as below that is roughly 8 ms of 4090 time at
native 1440p (an estimate: Rockstar publishes no numbers). Their raster plus ray-traced GI frame would fit in half
of our 60 fps budget; our raster meadow is 36.6 ms at 0.75 and our path traced meadow 56.6 ms (9 Dec).

**How console and older GPU numbers were scaled** (all approximate, per pass at the same resolution, then scaled by
pixel count):
- PS5 to 4090: divide by 4. Digital Foundry measured an RTX 4080 Super at 3.1 to 3.2 times a PS5 at matched
  settings (A Plague Tale: Requiem, Cyberpunk 2077, Alan Wake 2); a 4090 is about 1.25 times a 4080 Super at 4K
  (TechPowerUp relative performance). Ray-traced passes gain more on NVIDIA than raster ones, so 4 is conservative
  for RT work.
- PS4 or Xbox One to 4090: divide by about 10 to 12 (PS4 1.84 TFLOPS; no matched test exists, so this is the
  roughest factor and is used only for hair and fog, where newer numbers are missing).
- RTX 4070 to 4090: divide by about 2. RTX 2080 to 4090: divide by about 2.5 to 3. RTX 5080 to 4090: about equal.
  GTX 1080 to 4090: divide by about 4. (TechPowerUp relative performance, 1440p to 4K.)
- "Ours" is the latest valid 4090 number. Run 1 on 14 Dec produced none (A lost to a regression, B over 24 GB of
  video memory), so these are from 4 and 9 Dec and are all due a rerun in the queued run.

| Area | Raster ms | PT ms | Ours now (4090) | Best published, scaled | Note |
|---|---|---|---|---|---|
| Depth prepass + opaque (terrain, plants, ground clutter, props) | 5.5 | in trace | 10.8 raster meadow (9 Dec) | Plan note 4 Dec: 1.5 + 5.0; Witcher 4 demo dense foliage 60 fps on base PS5 (whole frame) | Grass, plants and ground detail share this. Ground clutter (GroundDetail3D, decals) gets at most 0.8 of it. |
| Sun and local light shadows | 2.5 | in trace | 9.1 raster meadow (9 Dec) | Fortnite Ch. 4: grass out of shadow maps, 60k-tri tree proxies (Epic 2023); GTA VI: shadow maps, RT shadows only on PS5 Pro | At night the sun share moves to many-light shadows. |
| GI, sky occlusion, reflections (RT tier) | 2.5 | in trace | not timed on 4090 | AC Shadows on RTX 4070 at 1440p: diffuse 1.9 + specular 3.2 + probes 1.0 = 6.1 ms, about 3 ms on a 4090; Lumen 4 ms at 1080p on consoles (GI, reflections, fog) is about 1.8 ms on a 4090 at 1440p | Includes RT reflections on water (about 0.5 of it). |
| Many local lights, shadowed (night) | 1.5 | in trace (ReSTIR DI) | PT light_reuse off by default; raster none | MegaLights on PS5 at 1080p: 5.51 ms for all direct light, 941 shadowed area lights (Narkowicz and Costa 2025), about 1.4 ms on a 4090 at 1080p | Night scenes only; takes the sun shadow share. |
| Sky and clouds | 1.0 | 1.0 | 10.7 raster, 13 PT at 0.75 (9 Dec) | Nubis Cubed on PS5: 2.1 ms at 60 Hz, 4 ms at 30 Hz, voxel clouds you can fly through (Schneider 2023), about 0.5 to 1 ms on a 4090; Hillaire sky 0.31 ms on a GTX 1080 at 720p | Paulo's rule: whole sky about 1 ms on the 4090. |
| Volumetric fog (incl. headlight beams, underwater shafts) | 0.5 | in trace (media) | not timed alone | AC4 froxel fog 1.1 ms total on Xbox One (Wronski 2014), under 0.2 ms on a 4090 at that grid; we allow 0.5 for a finer grid |  |
| Water surface: sea, rivers, lakes (sim + raster shading) | 0.8 | trace share | sea PT trace 72.7 at native 2560x1440, 1 spp (9 Dec) | Atlas (GDC 2019): wind waves 0.5 ms + interactive waves 0.6 ms on an RTX 2080, about 0.4 ms on a 4090 | Spray, wakes and bubbles: 0.3 within transparents. |
| Hair (leads and crowds) | 0.7 | trace share | not timed | Frostbite on PS4 at 900p: short hair 2.3 ms (sim 0.4 + render 1.9), long hair 9.2 ms (Tafuri 2019), about 0.25 and 0.9 ms on a 4090 per character | Crowds need strand LOD to stay inside this. |
| Transparents, particles, rain, spray | 0.6 | in trace | not timed alone | Plan note 4 Dec (water, transparents, particles 2.0 incl. water) |  |
| SSAO, contact shadows, post, DLSS upscale | 1.8 | RR 2.3 | DLSS RR 2.3 at 0.75, 0.9 at 0.333 (9 Dec) | Plan note 4 Dec | Exposure, tonemap and grade under 0.2. |
| Acceleration structures (captures, BLAS, TLAS) | - | 1.5 | about 2 (4 Dec) | Plan note 4 Dec; Alan Wake 2 Mega Geometry about 13% faster at 4K on a 4090 |  |
| Path trace (primary, 2 bounces, lights, all materials) | - | 7.0 | meadow 33.2 at 0.75 (16 ms/MP); sea 72.7 native (19.7 ms/MP), 9 Dec | Indiana Jones TraceMain 3.6 ms on RTX 5080 at 1080p after OMM (1.7 ms/MP); Cyberpunk Overdrive about 7.5 ms/MP whole frame native 4K on a 4090 | 7 ms at 1.64 to 2.07 MP is 3.4 to 4.3 ms/MP: a 4x to 5x cut. |
| ReSTIR reuse and final shading | - | 2.0 | +1.7 at 0.333 (9 Dec) | NVIDIA unified ReSTIR DI+GI 2026 |  |
| Raster passes kept under PT (water sim, particles, post, exposure) | - | 2.0 | not split | Plan note 4 Dec |  |
| Margin | 0.8 | 0.6 |  |  |  |

Totals: raster 16.7 ms for a day frame (many local lights replaces most of the sun shadow share at night); path traced 16.4 ms. GPU passes in series, CPU frame preparation beside them must also fit.

## Lighting

### Ray-traced GI as the base of the raster frame

- **Status:** Small gap / check
- **They show:** Digital Foundry: the whole lighting rests on ray-traced diffuse GI on every console, Series S included, with indirect bounce, occlusion and colour bleeding (characters bounce light onto what is near them). Some noise and stochastic breakup in motion.
- **We have:** Path tracing does all of it. The raster + selective RT tier is built: one ray-traced diffuse ray, radiance cache, denoiser, sky occlusion and reflections (raster-selective-rt-tier.md steps 1 and 2; PSNR against PT on the floor bench: 13.5 dB raster, 29.8 dB with the tier).
- **Gap:** The tier is off by default until the 4090 gate passes, so the default raster frame still lights with SSIL/SSAO and probes. Its 4090 cost is unmeasured.
- **Rough cost:** No new build: the 4090 gate in the queued run, then High turns it on.
- **4090 budget:** Raster RT tier 2.5 ms on the 4090 at 1440p output (AC Shadows 6.1 ms on a 4070, about 3 ms on a 4090). Ours: not yet timed on the 4090.
- **Likely technique:** Raster primary + one RT diffuse ray at reduced rate + world radiance cache, as AC Shadows, idTech 8 and COD MW4 ship it.
- **Sources:** Olejnik, Variable Rate Ray Tracing (COD MW4, SIGGRAPH 2026); Leblanc and Conte (SIGGRAPH 2025 Advances); Sousa, idTech 8 (SIGGRAPH 2025)

### Time-of-day sun, sky and moon

- **Status:** Parity
- **They show:** A physically based sky evolved from RDR2's, long low-sun shadows and shafts, clouds that change the whole frame's light (Digital Foundry: thicker cover softens shadows and mutes colour).
- **We have:** SkyClock with ephemeris, physically based atmosphere, real moon geometry and stars (day-night.md steps 1 and 2), cloud shadows near and far, cloud sky occlusion, sky light from the cloud-lit sky.
- **Gap:** None found in technique. The sky's cost (#435, about 1 ms target) is the open item.
- **4090 budget:** Sky and clouds 1.0 ms in both renderers. Ours 10.7 ms raster, 13 ms PT at 0.75 (9 Dec, due a rerun).
- **Sources:** Bauer, RDR2 (SIGGRAPH 2019 Advances); Hillaire, A Scalable and Production Ready Sky and Atmosphere (EGSR 2020); our day-night.md, clouds.md

### Sky occlusion and specular occlusion

- **Status:** Parity
- **They show:** Interiors and alleys do not glow with sky light; reflections darken under cover.
- **We have:** PT traces it. RT tier: the diffuse SH doubles as sky occlusion and drives specular occlusion (on by default with the tier).
- **Gap:** Only through the RT tier default above.
- **Sources:** Our raster-selective-rt-tier.md step 2

### Many local lights at night, with shadows

- **Status:** Gap (technique inferred)
- **They show:** Night streets with many lamps, signs, car lights and windows, each lighting the scene; local lights mostly use shadow maps (Digital Foundry), RT shadows only on PS5 Pro.
- **We have:** PT: light visibility memory, light power culling and resampled light picking; ReSTIR DI (light_reuse) and ReSTIR GI built but off by default until the 4090 A/B. Raster: clustered lights with a shadow atlas, emissive surfaces lighting via the RT tier.
- **Gap:** Two parts: (1) PT ReSTIR DI still off by default; (2) raster has no cheap route for hundreds of shadowed local lights (the shadow atlas caps how many cast).
- **Rough cost:** (1) the queued 4090 A/B; (2) 5+ days.
- **4090 budget:** 1.5 ms raster at night (MegaLights 5.51 ms on PS5 at 1080p, about 1.4 ms on a 4090); PT ReSTIR DI inside the 2.0 ms reuse budget (ours +1.7 ms at 0.333, 9 Dec).
- **Likely technique:** Stochastic direct lighting with one or two traced shadow rays per pixel and a denoiser, so shadowed light count stops mattering: Unreal's MegaLights, run in the RT tier.
- **Sources:** Narkowicz and Costa, MegaLights: Stochastic Direct Lighting in Unreal Engine 5 (SIGGRAPH 2025 Advances); Bitterli et al., ReSTIR (SIGGRAPH 2020)

### Exposure for bright days and dark nights

- **Status:** Parity
- **They show:** Night stays dark but readable around bright lamps; HDR highlights above 1,500 nits.
- **We have:** Histogram metering, dark-scene key, Ward contrast-based eye curve through dusk, local exposure on a bilateral grid (exposure.md), natural lens vignetting.
- **Gap:** None in technique; the HDR output check is listed under Rendering.
- **Sources:** Ward 1994 (Graphics Gems IV); Wronski, Exposure Fusion (2022); our exposure.md

### Tonemapping and grade by weather and hour

- **Status:** Gap (technique inferred)
- **They show:** A consistent filmic look that shifts with hour and weather: warm golden hour, flat grey storms, saturated neon nights.
- **We have:** AgX and filmic tonemappers; ColorTransferGrade fits one 3D LUT from reference frames (color-transfer-grade.md). The light under it stays physical.
- **Gap:** One grade per shot: nothing blends grades by SkyClock hour and WeatherMap3D state, so a whole day uses one look.
- **Rough cost:** 2 days.
- **4090 budget:** Under 0.2 ms with exposure (a LUT blend).
- **Likely technique:** A grade table keyed by sun elevation and weather (clear, overcast, rain, fog, night) whose LUTs blend at run time, camera side only so no light is faked. Rockstar's per-hour per-weather 'timecycle' sets are known from GTA V's data files; this is inferred, not published.
- **Sources:** No primary Rockstar source; our color-transfer-grade.md; Hable, Filmic Tonemapping Operators (2010) for the curve side

## Water

### Murky swamp and river water

- **Status:** Gap (technique inferred)
- **They show:** Inland and swamp water is opaque and brown-green: you cannot see the bed past a few tens of centimetres, while the open sea stays clear and blue.
- **We have:** The path tracer already has water as a participating medium (absorption + scattering, spectral free-flight tracking, `--scene=water --water=murky`), and raster fakes a dense medium as a diffuse surface of its multi-scatter colour (water.md step 1). Rivers, lakes and live water ship with clear-water defaults.
- **Gap:** No measured turbidity presets (swamp, tannin river, silty flood, clear spring) and nothing drives turbidity from the world (river flow speed, sediment from mud/debris flow, rain runoff).
- **Rough cost:** About 1 day (presets + contract read); 2 to 3 days with sediment from the flow.
- **4090 budget:** Raster: no added cost (a preset). PT: scattering events capped so water stays inside the trace's 7 ms; the sea alone is 72.7 ms native today (9 Dec).
- **Likely technique:** Inherent optical properties per water type: Jerlov water types and Kirk's absorption/scattering coefficients for humic and turbid inland water; Secchi depth as the check (Preisendorfer 1986). Same parameterisation as Unreal's Single Layer Water (absorption, scattering, phase g per metre).
- **Sources:** Kirk, Light and Photosynthesis in Aquatic Ecosystems (3rd ed.); Epic, Single Layer Water shading model docs; our docs/ideas/water.md

### Reeds and tall grass that boats and bodies push through

- **Status:** Gap
- **They show:** Airboats and people part swamp reeds and tall grass; the stems spring back behind them.
- **We have:** GrassField3D has a trample field (32 m around the camera, PhysX bodies in group `grass_trample`, 6 s recovery, Jahrmann and Wimmer 2017; grass.md stage 2.2). The path tracer sees it because it is the same captured vertex bend.
- **Gap:** VegetationField3D plants (reeds, sedge, rushes, ferns, crops) never read the field, the field only follows the camera, and a hull's footprint is a single radius, not its waterline shape.
- **Rough cost:** 2 to 3 days.
- **4090 budget:** Under 0.1 ms GPU (the field upload); CPU 0.13 ms a frame measured in the cloud.
- **Likely technique:** Reuse the trample field: plants sample bend at their root and bend along it (length-preserving), hull movers splat an oriented box from the PhysX shape; a second field around each fast mover far from the camera. Ghost of Tsushima does the same with a per-blade displacement texture around the player.
- **Sources:** Jahrmann and Wimmer, Responsive Real-Time Grass Rendering for General 3D Scenes (I3D 2017); Wohllaib, Procedural Grass in Ghost of Tsushima (GDC 2021)

### Wet characters: rain on skin and a waterline after wading

- **Status:** Gap (technique inferred)
- **They show:** Skin glistens and darkens in rain; hair and clothes soak after swimming or wading and dry over time; sweat on faces in heat.
- **We have:** Clothes: PhysX wet cloth from rain and from wading, with a tide line drawn in raster and PT (physx.md, Kissa 1996 wicking, Penman drying). Hair: wet hair from rain (hair.md stage 2o). BaseMaterial3D has `wetness_from_weather` and the rain bead functions.
- **Gap:** Skin has no wetness path: no rain film or beads, no waterline after wading or swimming, no sweat layer, no drying. Hair wetness comes from rain only, not from immersion.
- **Rough cost:** 2 to 3 days.
- **4090 budget:** No measurable cost (a material lobe).
- **Likely technique:** Wetness as a per-character mask (rain catch from above + submersion height from the water contract), applied as darkened albedo and a water coat lobe (F0 0.02) over the skin BRDF, with beads from our `rain_surface_beads()`; drying by Penman as the cloth already does. Sweat is the same coat driven by exertion and heat.
- **Sources:** Lagarde, Water drop 2 and 3 (2013 blog series on wet surfaces); our physx.md (wading), hair.md 2o

### Raster underwater light: sun shafts and bubbles

- **Status:** Gap
- **They show:** Under water, sun shafts slant down through the surface waves and bubbles trail divers and boats.
- **We have:** Path traced: shafts and caustics come from the water medium. Raster: underwater fog, meniscus, baked sky and lamp beams under water (water.md 'Lamp beams under water'); water.md lists raster light shafts, raster caustics and bubbles as not built.
- **Gap:** Raster sun shafts, raster caustics and bubbles.
- **Rough cost:** 3 to 4 days.
- **4090 budget:** Inside the 0.5 ms fog budget plus 0.1 ms for bubbles.
- **Likely technique:** Feed the froxel volumetric fog under water with the sun shadowed by the wave surface (a caustic/shadow map from the water height field), the Frostbite unified volumetrics route; bubbles as Ihmsen's trapped-air particles spawned by hulls, swimmers and plunging lips.
- **Sources:** Hillaire, Physically Based and Unified Volumetric Rendering in Frostbite (SIGGRAPH 2015); Ihmsen et al., Unified Spray, Foam and Bubbles for Particle-Based Fluids (2012)

### Ray-traced reflections on water in the raster + RT tier

- **Status:** Gap
- **They show:** Digital Foundry: ray-traced reflections on rivers and small water, screen-space reflections on the large open water.
- **We have:** The raster + selective RT tier traces reflections for opaque surfaces under roughness 0.4 (raster-selective-rt-tier.md step 2, AC Shadows recipe). Puddles and standing water ride on opaque materials, so they already get traced reflections.
- **Gap:** Transparent water surfaces (rivers, lakes, sea) are not in that pass, so they keep SSR + probes in raster.
- **Rough cost:** 3 to 5 days.
- **4090 budget:** About 0.5 ms of the 2.5 ms RT tier budget (DF: GTA VI traces only rivers and small water).
- **Likely technique:** Trace one reflection ray per water pixel from the water's own depth/normal (a second G-buffer for the first transparent layer), denoise with the same reflection history; Battlefield V's hybrid tracing handled water this way.
- **Sources:** Deligiannis and Schmid, It Just Works: Ray-Traced Reflections in Battlefield V (GDC 2019); Leblanc and Conte, AC Shadows (SIGGRAPH 2025 Advances)

### Spray thrown up behind fast boats

- **Status:** Gap (technique inferred)
- **They show:** Fast boats and jet skis throw a rooster tail and side sheets of spray that fall back as foam.
- **We have:** Kelvin wakes, buoyancy, foam, plunging lips and whitewater potentials in the water and MPM code; spray exists for mud, snow and clods.
- **Gap:** No hull spray emitter on boats: nothing turns hull speed against the water into spray sheets and a rooster tail.
- **Rough cost:** 2 to 3 days.
- **4090 budget:** 0.3 ms inside transparents and particles.
- **Likely technique:** Spawn ballistic spray particles along the hull waterline where relative normal speed passes a threshold (Ihmsen's potentials), rooster tail from the prop wash, fall back into the foam field; render as lit droplets (raster) and as the existing particle path in PT.
- **Sources:** Ihmsen et al. 2012 (above); Kozin et al., The Technical Art of Sea of Thieves (SIGGRAPH 2018 talks)

## Fog and night

### Headlight and lamp beams in night fog (check)

- **Status:** Small gap / check
- **They show:** Night drives in mist and rain: car headlight cones and street lamps show clear beams in the air.
- **We have:** Raster froxel volumetric fog with shadowed spot and omni lights (async since Dec), PT participating media for haze, weather-driven haze and ground mist (height-fog.md, ground-mist.md).
- **Gap:** Never checked on a frame: no night fog shot with a car's spot lights in either renderer.
- **Rough cost:** One PC shot (raster and PT pair); fixes only if the beams read weak.
- **4090 budget:** Inside the 0.5 ms fog budget (AC4 1.1 ms on Xbox One for the whole froxel fog).
- **Likely technique:** Froxel fog (Wronski 2014, Hillaire 2015) already; if beams are weak, raise spot light volumetric energy from measured headlamp intensity, not by hand.
- **Sources:** Wronski, Volumetric Fog (SIGGRAPH 2014 Advances); Hillaire 2015

### City lights to the horizon

- **Status:** Gap (technique inferred)
- **They show:** Street lamps, traffic and window lights stay visible almost to the horizon at night.
- **We have:** City skyglow on cloud bases and night air (skyglow.md), emissive surfaces as PT lights (PR 105), light visibility memory and power culling for PT light selection.
- **Gap:** Lamps past the light cull distance vanish: no far-light stand-ins.
- **Rough cost:** 2 to 3 days.
- **4090 budget:** Under 0.2 ms (one instanced sprite per lamp).
- **Likely technique:** Each placed lamp also writes one emissive point sprite (instanced, physically scaled radiance, size clamped to a pixel) used past the cull range; same placement data as the lamps. Rockstar has not published its method; GTA V's data files carry separate distant-light sets (modding documentation), so this is inferred.
- **Sources:** No primary source found; our skyglow.md for the far glow

### Coloured light through glass in raster shadows

- **Status:** Small gap / check
- **They show:** Coloured light passes through bottles, stained and tinted glass (Digital Foundry, Extended Look).
- **We have:** The path tracer transmits coloured light through Transmission materials. Raster shadow maps are opaque or cut out.
- **Gap:** Raster has no coloured transmissive shadows.
- **Rough cost:** 2 days.
- **4090 budget:** Under 0.3 ms of the 2.5 ms shadow budget.
- **Likely technique:** Coloured stochastic shadow maps: transmissive casters write a stochastic depth plus a tint, filtered at lookup.
- **Sources:** McGuire and Enderton, Colored Stochastic Shadow Maps (I3D 2011)

## Ground

### Ground clutter: small scattered geometry

- **Status:** Small gap / check (technique inferred)
- **They show:** Ground reads as heavy and lived-in: pebbles, twigs, leaves, litter, cans and debris, each with its own contact shadow.
- **We have:** GroundDetail3D (grit, gravel, pebbles, litter, twigs, clods, snow clumps as real geometry near the camera, seen by both renderers; ground-detail.md), RockField3D down to 8 cm, forest floor cards.
- **Gap:** Natural ground is covered; built ground is not: no urban clutter kinds (litter, paper, cans, cigarette ends, leaves in gutters, broken glass) for streets, kerbs and car parks.
- **Rough cost:** 2 to 3 days (new kinds and a street placement rule in GroundDetail3D).
- **4090 budget:** At most 0.8 ms of the 5.5 ms opaque budget, shadows included.
- **Likely technique:** Same GroundDetail3D route (GPU-written MultiMesh records the BLAS sees), placed by wind and kerb sheltering (gutters, corners, lee of walls) from the weather contract.
- **Sources:** Our ground-detail.md; Raad et al., Real-time procedural resurfacing using GPU mesh shader (Eurographics 2025)

### Ground decals: grime, stains, cracks

- **Status:** Gap (technique inferred)
- **They show:** Roads and pavements carry oil stains, tyre marks, cracks, patched tarmac and grime that break up repetition.
- **We have:** Godot Decal nodes, and the path tracer reads decals (raytracing_decals_inc.glsl). RoadRelief3D gives road relief; scans for materials.
- **Gap:** No procedural decal scatter: decals are hand placed. Nothing places grime and stains by rule (junction braking zones, parking bays, kerb lines, under trees).
- **Rough cost:** 2 to 3 days.
- **4090 budget:** Under 0.3 ms (clustered decals in the opaque pass).
- **Likely technique:** Clustered decals (idTech 6) placed by rules from road graph and traffic data, with an atlas of CC0 scans; Horizon-style placement rules for density.
- **Sources:** Sousa, Wronski and Geffroy, The Devil is in the Details: idTech 666 (SIGGRAPH 2016 Advances); van Muijden, GPU-based Procedural Placement in Horizon Zero Dawn (GDC 2017)

### Contact shadows and AO

- **Status:** Parity
- **They show:** Small objects sit on the ground with tight contact shadows and occlusion.
- **We have:** Bend-style screen-space shadows (grass-shadow-lod.md), visibility-bitmask SSAO, RT GI tier sky occlusion, and in PT all of it is traced.
- **Gap:** None found.
- **Sources:** Our grass-shadow-lod.md, ssao-visibility-bitmask.md

### Displaced terrain at mid distance

- **Status:** Small gap / check (technique inferred)
- **They show:** Dirt roads, verges and tracks keep real relief (ruts, potholes, stones) well past the near field.
- **We have:** Mud, sand and snow near field 1.56 cm geometry to 8 m, cliff and bank displacement in Landscape3D, RoadRelief3D, mud ruts.
- **Gap:** Between 8 m and the far field the ground is a heightfield with normal maps only.
- **Rough cost:** 4 to 6 days (with the Nanite-class path's clusters).
- **4090 budget:** Under 0.5 ms inside opaque, through the cluster path.
- **Likely technique:** Material displacement on tessellated clusters (Unreal 5.4+ Nanite tessellation), shared with placement so plants sit on the drawn ground (Horizon's rule).
- **Sources:** Epic, Nanite Tessellation docs (UE 5.4+); van Muijden 2017

## Sky and weather

### Volumetric clouds you can fly through

- **Status:** Small gap / check
- **They show:** Procedural volumetric clouds tied to the weather; aircraft fly through them (Digital Foundry launch review). Rockstar's sky lineage is RDR2's, which it did publish.
- **We have:** Nubis-style clouds with every cloud kind driven by the weather (clouds.md: cumulus cells, storms, cirrus, halos, lightning lit from inside, virga, contrails), sky cost work (#435).
- **Gap:** Camera inside and above the cloud layer is untested at aircraft speed and height, and its cost unmeasured.
- **Rough cost:** One bench run (flight path through a storm cell), fixes after.
- **4090 budget:** 1.0 ms with the sky (Nubis Cubed 2.1 ms at 60 Hz on PS5, about 0.5 to 1 ms on a 4090).
- **Likely technique:** Schneider's adaptive steps inside cloud; Nubis Cubed for fly-through.
- **Sources:** Bauer, Creating the Atmospheric World of Red Dead Redemption 2 (SIGGRAPH 2019 Advances); Schneider, Nubis Cubed (SIGGRAPH 2023 Advances)

### Local weather: rain over one district, storms seen from afar

- **Status:** Parity
- **They show:** Rain falls in one area while another stays dry; storms and lightning visible from far off.
- **We have:** WeatherMap3D with drifting storm cells carrying rain (weather.md), lightning in the cloud lights, rain map per area.
- **Gap:** None found.
- **Sources:** Our weather.md, clouds.md

### Rain drops on glass and windscreens

- **Status:** Parity
- **They show:** Drops bead, merge and run on windows and windscreens; wipers clear them.
- **We have:** `rain_glass()`: static beads, Kaneda runners with pinning and pearling trails, wind lean, slipstream and wipers, thin-lens refraction in PT (rain.md step 4, built 22 Nov).
- **Gap:** Built, but never shot from a car interior on the 4090 at night (headlights and street lamps through drops).
- **Rough cost:** One PC shot.
- **Sources:** Our rain.md

### Wet roads and puddles

- **Status:** Parity
- **They show:** Roads darken, pond and mirror lights after rain.
- **We have:** Wet materials, standing water in relief, street water, rain ripples, traced reflections on puddles in the RT tier, PT throughout (street-water.md, material-wetness.md).
- **Gap:** None found.
- **Sources:** Our street-water.md, material-wetness.md

## Vegetation

### Trees that break when hit

- **Status:** Gap
- **They show:** Trees and bushes are knocked down by vehicles at speed (Digital Foundry launch review).
- **We have:** Measured wind sway, branches that break under snow load, PhysXDestructible3D and Blast for props.
- **Gap:** Trees and shrubs are static to vehicles: no break or fall on impact.
- **Rough cost:** 3 to 4 days.
- **4090 budget:** No standing GPU cost; CPU on impact only.
- **Likely technique:** On a contact impulse above the trunk's break moment (wood modulus of rupture times section), swap the instance for a PhysX rigid trunk hinged at the break with the assembly's parts; shrubs bend via the trample field.
- **Sources:** NVIDIA Blast SDK docs; our trees.md (break moment)

### Dense rural vegetation and grass

- **Status:** Parity
- **They show:** Very dense rural vegetation with natural terrain.
- **We have:** GrassField3D carpets, VegetationField3D, 31 tree species, Nanite-class assemblies, HLOD and clustered far trees.
- **Gap:** Look parity; the gap is cost (meadow PT frame).
- **Sources:** Our grass.md, plant-assemblies.md

## Characters

### Strand hair on every bystander

- **Status:** Gap
- **They show:** Strand hair with physics on all characters, crowds included; reacts to wind and water.
- **We have:** Strands with TressFX-style sim and deep shadows for leads, cards for crowds (hair.md 2p), wet from rain.
- **Gap:** Crowds get cards, not strands. Hair does not react to immersion.
- **Rough cost:** 5+ days (strand LOD by screen size, shared sim for crowds).
- **4090 budget:** 0.7 ms for all hair on screen (Frostbite PS4: short hair 2.3 ms, about 0.25 ms on a 4090).
- **Likely technique:** Screen-size strand LOD that culls and widens strands with distance, sim on guide strands only.
- **Sources:** Tafuri, Strand-based Hair Rendering in Frostbite (SIGGRAPH 2019 Advances); Epic, Groom LOD docs

### Sweat and makeup on skin

- **Status:** Small gap / check
- **They show:** Sweat sheen and makeup layers on faces (Digital Foundry, trailer 2 and Extended Look).
- **We have:** PT subsurface scattering, MetaHuman pilot for faces.
- **Gap:** No sweat or makeup layer (sweat folds into the wet skin item).
- **Rough cost:** With wet skin.
- **Likely technique:** Coat lobe with its own mask; makeup as an albedo/roughness layer.
- **Sources:** Lagarde 2013

### Far crowds and traffic

- **Status:** Gap (technique inferred)
- **They show:** Traffic and pedestrians stay visible to the horizon with no pop.
- **We have:** HLOD impostors for trees; WorldPartition3D streaming.
- **Gap:** No far stand-ins for animated people or moving cars.
- **Rough cost:** 4 to 6 days.
- **4090 budget:** Under 0.5 ms (instanced VAT records).
- **Likely technique:** Vertex animation textures for far crowds and simplified cars on instanced records, as in Epic's City Sample (Mass + VAT).
- **Sources:** Epic, City Sample project documentation (2022)

## Vehicles

### Car paint with metallic flakes

- **Status:** Gap
- **They show:** Paint said to rival Forza: deep clear coat with sparkling metallic flake.
- **We have:** Clearcoat in raster and PT (clearcoat-thin-transmission.md).
- **Gap:** No flake layer: metallic paints read as smooth metal under a coat.
- **Rough cost:** 2 days.
- **4090 budget:** No measurable cost (a material lobe).
- **Likely technique:** Statistical flake model: a flake normal distribution per texel footprint with glints, under the clear coat.
- **Sources:** Golla and Klein, An Efficient Statistical Data Representation for Real-Time Rendering of Metallic Effect Car Paints (2017); Ershov et al., Rendering Pearlescent Appearance (2001)

### Body damage: dents and parts that come off

- **Status:** Gap (technique inferred)
- **They show:** Panels deform, parts detach, damage changes handling.
- **We have:** PhysX vehicle and drivetrain, PhysXDestructible3D for props.
- **Gap:** Vehicle bodies do not deform.
- **Rough cost:** 4 to 5 days.
- **4090 budget:** Under 0.1 ms GPU per damaged car (vertex offsets).
- **Likely technique:** Dent field per vehicle driven by PhysX contact impulses, applied as vertex offsets (the captured-vertex route so PT sees it); panels on breakable joints. Rockstar has not published its method; BeamNG's node-beam soft body is the high bar.
- **Sources:** BeamNG soft-body physics docs; our displaced-hit-varyings.md (captured vertices)

### Off-road ground deformation

- **Status:** Parity
- **They show:** Mud races deform the terrain.
- **We have:** Mud ruts, prints, debris flow, vehicles in mud (mud.md, ground-deform.md).
- **Gap:** None found.
- **Sources:** Our mud.md

## Rendering

### Upscaling and frame rate

- **Status:** Ahead
- **They show:** 1440p internal, simple spatial upscale, 30 fps on PS5 (PSSR on Pro).
- **We have:** DLSS with Ray Reconstruction, frame generation, dynamic resolution in progress.
- **Gap:** We are ahead on image reconstruction; behind on cost (PT sea 73 ms on a 4090).
- **Sources:** Digital Foundry, Extended Look (Aug 2026) and launch tech review

### HDR output above 1,500 nits

- **Status:** Small gap / check
- **They show:** HDR highlights past 1,500 nits.
- **We have:** Engine has HDR output plumbing in the rendering context (inherited from Godot).
- **Gap:** Not checked with the PT + DLSS output path.
- **Rough cost:** Half a day check.
- **Likely technique:** HDR10 (PQ) swapchain after tonemap.

## Footage and analysis read

- Digital Foundry launch tech review (Nov 2026), summarised at https://vgtimes.com/gaming-news/175004-ray-tracing-realistic-physics-and-30-fps-digital-foundry-takes-a-technical-deep-dive-into-gta-6.html and https://www.neogaf.com/threads/digital-foundry-grand-theft-auto-6-digital-foundry-tech-review-the-game-of-the-generation.1703495/page-3
- Digital Foundry console comparison, summarised at https://sixthstar.net/guides/gta-6-graphics/
- Digital Foundry on the Extended Look (Aug 2026): https://cpstesters.com/gta-6-an-extended-look-analysis-perhaps-the-most-impressive-showcase-weve-ever-seen-in-real-time-rendering/ and https://www.purexbox.com/news/2026/08/in-depth-gta-6-analysis-hints-at-potential-resolution-and-fps-targets-for-the-full-game
- Digital Foundry on trailer 2 (May 2025): https://libertycity.net/news/gta-6/8997-digital-foundry-analyzes-gta-6s-second.html
- Weather and the "downgrade" reports (overcast weather, not a downgrade): https://www.gta6track.com/news/gta-6-no-graphics-downgrade-digital-foundry-weather

These are secondary summaries of Digital Foundry's videos; the videos themselves were not transcribed.

## Per-pass cost sources

- Narkowicz and Costa, MegaLights (SIGGRAPH 2025 Advances): https://www.advances.realtimerendering.com/s2025/content/MegaLights_Stochastic_Direct_Lighting_2025.pdf
- Schneider, Nubis Cubed (SIGGRAPH 2023 Advances): https://advances.realtimerendering.com/s2023/Nubis%20Cubed%20(Advances%202023).pdf
- Tafuri, Strand-based Hair Rendering in Frostbite (SIGGRAPH 2019 Advances): https://www.advances.realtimerendering.com/s2019/hair_presentation_final.pdf
- Wronski, Volumetric Fog (SIGGRAPH 2014 Advances): https://www.advances.realtimerendering.com/s2014/wronski/bwronski_volumetric_fog_siggraph2014.pdf
- Interactive Water Simulation in Atlas (GDC 2019): https://gpuopen.com/gdc-presentations/2019/gdc-2019-agtd6-interactive-water-simulation-in-atlas.pdf
- AC Shadows (SIGGRAPH 2025 Advances), Indiana Jones, Cyberpunk, Lumen, Fortnite, Hillaire: see engine-frame-budgets.md Sources
- Digital Foundry RTX 4080 Super vs PS5 (via DSOGaming): https://www.dsogaming.com/pc-performance-analyses/nvidia-geforce-rtx-4080-super-3x-faster-sony-ps5/
- Our numbers: fork/pc-results/9dec/judge_1a71b98d.md, engine-frame-budgets.md, realtime-path-tracing-budget.md, sea-pt Nsight 9 Dec
