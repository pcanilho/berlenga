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

## Lighting

### Ray-traced GI as the base of the raster frame

- **Status:** Small gap / check
- **They show:** Digital Foundry: the whole lighting rests on ray-traced diffuse GI on every console, Series S included, with indirect bounce, occlusion and colour bleeding (characters bounce light onto what is near them). Some noise and stochastic breakup in motion.
- **We have:** Path tracing does all of it. The raster + selective RT tier is built: one ray-traced diffuse ray, radiance cache, denoiser, sky occlusion and reflections (raster-selective-rt-tier.md steps 1 and 2; PSNR against PT on the floor bench: 13.5 dB raster, 29.8 dB with the tier).
- **Gap:** The tier is off by default until the 4090 gate passes, so the default raster frame still lights with SSIL/SSAO and probes. Its 4090 cost is unmeasured.
- **Rough cost:** No new build: the 4090 gate in the queued run, then High turns it on.
- **Likely technique:** Raster primary + one RT diffuse ray at reduced rate + world radiance cache, as AC Shadows, idTech 8 and COD MW4 ship it.
- **Sources:** Olejnik, Variable Rate Ray Tracing (COD MW4, SIGGRAPH 2026); Leblanc and Conte (SIGGRAPH 2025 Advances); Sousa, idTech 8 (SIGGRAPH 2025)

### Time-of-day sun, sky and moon

- **Status:** Parity
- **They show:** A physically based sky evolved from RDR2's, long low-sun shadows and shafts, clouds that change the whole frame's light (Digital Foundry: thicker cover softens shadows and mutes colour).
- **We have:** SkyClock with ephemeris, physically based atmosphere, real moon geometry and stars (day-night.md steps 1 and 2), cloud shadows near and far, cloud sky occlusion, sky light from the cloud-lit sky.
- **Gap:** None found in technique. The sky's cost (#435, about 1 ms target) is the open item.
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
- **Likely technique:** A grade table keyed by sun elevation and weather (clear, overcast, rain, fog, night) whose LUTs blend at run time, camera side only so no light is faked. Rockstar's per-hour per-weather 'timecycle' sets are known from GTA V's data files; this is inferred, not published.
- **Sources:** No primary Rockstar source; our color-transfer-grade.md; Hable, Filmic Tonemapping Operators (2010) for the curve side

## Water

### Murky swamp and river water

- **Status:** Gap (technique inferred)
- **They show:** Inland and swamp water is opaque and brown-green: you cannot see the bed past a few tens of centimetres, while the open sea stays clear and blue.
- **We have:** The path tracer already has water as a participating medium (absorption + scattering, spectral free-flight tracking, `--scene=water --water=murky`), and raster fakes a dense medium as a diffuse surface of its multi-scatter colour (water.md step 1). Rivers, lakes and live water ship with clear-water defaults.
- **Gap:** No measured turbidity presets (swamp, tannin river, silty flood, clear spring) and nothing drives turbidity from the world (river flow speed, sediment from mud/debris flow, rain runoff).
- **Rough cost:** About 1 day (presets + contract read); 2 to 3 days with sediment from the flow.
- **Likely technique:** Inherent optical properties per water type: Jerlov water types and Kirk's absorption/scattering coefficients for humic and turbid inland water; Secchi depth as the check (Preisendorfer 1986). Same parameterisation as Unreal's Single Layer Water (absorption, scattering, phase g per metre).
- **Sources:** Kirk, Light and Photosynthesis in Aquatic Ecosystems (3rd ed.); Epic, Single Layer Water shading model docs; our docs/ideas/water.md

### Reeds and tall grass that boats and bodies push through

- **Status:** Gap
- **They show:** Airboats and people part swamp reeds and tall grass; the stems spring back behind them.
- **We have:** GrassField3D has a trample field (32 m around the camera, PhysX bodies in group `grass_trample`, 6 s recovery, Jahrmann and Wimmer 2017; grass.md stage 2.2). The path tracer sees it because it is the same captured vertex bend.
- **Gap:** VegetationField3D plants (reeds, sedge, rushes, ferns, crops) never read the field, the field only follows the camera, and a hull's footprint is a single radius, not its waterline shape.
- **Rough cost:** 2 to 3 days.
- **Likely technique:** Reuse the trample field: plants sample bend at their root and bend along it (length-preserving), hull movers splat an oriented box from the PhysX shape; a second field around each fast mover far from the camera. Ghost of Tsushima does the same with a per-blade displacement texture around the player.
- **Sources:** Jahrmann and Wimmer, Responsive Real-Time Grass Rendering for General 3D Scenes (I3D 2017); Wohllaib, Procedural Grass in Ghost of Tsushima (GDC 2021)

### Wet characters: rain on skin and a waterline after wading

- **Status:** Gap (technique inferred)
- **They show:** Skin glistens and darkens in rain; hair and clothes soak after swimming or wading and dry over time; sweat on faces in heat.
- **We have:** Clothes: PhysX wet cloth from rain and from wading, with a tide line drawn in raster and PT (physx.md, Kissa 1996 wicking, Penman drying). Hair: wet hair from rain (hair.md stage 2o). BaseMaterial3D has `wetness_from_weather` and the rain bead functions.
- **Gap:** Skin has no wetness path: no rain film or beads, no waterline after wading or swimming, no sweat layer, no drying. Hair wetness comes from rain only, not from immersion.
- **Rough cost:** 2 to 3 days.
- **Likely technique:** Wetness as a per-character mask (rain catch from above + submersion height from the water contract), applied as darkened albedo and a water coat lobe (F0 0.02) over the skin BRDF, with beads from our `rain_surface_beads()`; drying by Penman as the cloth already does. Sweat is the same coat driven by exertion and heat.
- **Sources:** Lagarde, Water drop 2 and 3 (2013 blog series on wet surfaces); our physx.md (wading), hair.md 2o

### Raster underwater light: sun shafts and bubbles

- **Status:** Gap
- **They show:** Under water, sun shafts slant down through the surface waves and bubbles trail divers and boats.
- **We have:** Path traced: shafts and caustics come from the water medium. Raster: underwater fog, meniscus, baked sky and lamp beams under water (water.md 'Lamp beams under water'); water.md lists raster light shafts, raster caustics and bubbles as not built.
- **Gap:** Raster sun shafts, raster caustics and bubbles.
- **Rough cost:** 3 to 4 days.
- **Likely technique:** Feed the froxel volumetric fog under water with the sun shadowed by the wave surface (a caustic/shadow map from the water height field), the Frostbite unified volumetrics route; bubbles as Ihmsen's trapped-air particles spawned by hulls, swimmers and plunging lips.
- **Sources:** Hillaire, Physically Based and Unified Volumetric Rendering in Frostbite (SIGGRAPH 2015); Ihmsen et al., Unified Spray, Foam and Bubbles for Particle-Based Fluids (2012)

### Ray-traced reflections on water in the raster + RT tier

- **Status:** Gap
- **They show:** Digital Foundry: ray-traced reflections on rivers and small water, screen-space reflections on the large open water.
- **We have:** The raster + selective RT tier traces reflections for opaque surfaces under roughness 0.4 (raster-selective-rt-tier.md step 2, AC Shadows recipe). Puddles and standing water ride on opaque materials, so they already get traced reflections.
- **Gap:** Transparent water surfaces (rivers, lakes, sea) are not in that pass, so they keep SSR + probes in raster.
- **Rough cost:** 3 to 5 days.
- **Likely technique:** Trace one reflection ray per water pixel from the water's own depth/normal (a second G-buffer for the first transparent layer), denoise with the same reflection history; Battlefield V's hybrid tracing handled water this way.
- **Sources:** Deligiannis and Schmid, It Just Works: Ray-Traced Reflections in Battlefield V (GDC 2019); Leblanc and Conte, AC Shadows (SIGGRAPH 2025 Advances)

### Spray thrown up behind fast boats

- **Status:** Gap (technique inferred)
- **They show:** Fast boats and jet skis throw a rooster tail and side sheets of spray that fall back as foam.
- **We have:** Kelvin wakes, buoyancy, foam, plunging lips and whitewater potentials in the water and MPM code; spray exists for mud, snow and clods.
- **Gap:** No hull spray emitter on boats: nothing turns hull speed against the water into spray sheets and a rooster tail.
- **Rough cost:** 2 to 3 days.
- **Likely technique:** Spawn ballistic spray particles along the hull waterline where relative normal speed passes a threshold (Ihmsen's potentials), rooster tail from the prop wash, fall back into the foam field; render as lit droplets (raster) and as the existing particle path in PT.
- **Sources:** Ihmsen et al. 2012 (above); Kozin et al., The Technical Art of Sea of Thieves (SIGGRAPH 2018 talks)

## Fog and night

### Headlight and lamp beams in night fog (check)

- **Status:** Small gap / check
- **They show:** Night drives in mist and rain: car headlight cones and street lamps show clear beams in the air.
- **We have:** Raster froxel volumetric fog with shadowed spot and omni lights (async since Dec), PT participating media for haze, weather-driven haze and ground mist (height-fog.md, ground-mist.md).
- **Gap:** Never checked on a frame: no night fog shot with a car's spot lights in either renderer.
- **Rough cost:** One PC shot (raster and PT pair); fixes only if the beams read weak.
- **Likely technique:** Froxel fog (Wronski 2014, Hillaire 2015) already; if beams are weak, raise spot light volumetric energy from measured headlamp intensity, not by hand.
- **Sources:** Wronski, Volumetric Fog (SIGGRAPH 2014 Advances); Hillaire 2015

### City lights to the horizon

- **Status:** Gap (technique inferred)
- **They show:** Street lamps, traffic and window lights stay visible almost to the horizon at night.
- **We have:** City skyglow on cloud bases and night air (skyglow.md), emissive surfaces as PT lights (PR 105), light visibility memory and power culling for PT light selection.
- **Gap:** Lamps past the light cull distance vanish: no far-light stand-ins.
- **Rough cost:** 2 to 3 days.
- **Likely technique:** Each placed lamp also writes one emissive point sprite (instanced, physically scaled radiance, size clamped to a pixel) used past the cull range; same placement data as the lamps. Rockstar has not published its method; GTA V's data files carry separate distant-light sets (modding documentation), so this is inferred.
- **Sources:** No primary source found; our skyglow.md for the far glow

### Coloured light through glass in raster shadows

- **Status:** Small gap / check
- **They show:** Coloured light passes through bottles, stained and tinted glass (Digital Foundry, Extended Look).
- **We have:** The path tracer transmits coloured light through Transmission materials. Raster shadow maps are opaque or cut out.
- **Gap:** Raster has no coloured transmissive shadows.
- **Rough cost:** 2 days.
- **Likely technique:** Coloured stochastic shadow maps: transmissive casters write a stochastic depth plus a tint, filtered at lookup.
- **Sources:** McGuire and Enderton, Colored Stochastic Shadow Maps (I3D 2011)

## Ground

### Ground clutter: small scattered geometry

- **Status:** Small gap / check (technique inferred)
- **They show:** Ground reads as heavy and lived-in: pebbles, twigs, leaves, litter, cans and debris, each with its own contact shadow.
- **We have:** GroundDetail3D (grit, gravel, pebbles, litter, twigs, clods, snow clumps as real geometry near the camera, seen by both renderers; ground-detail.md), RockField3D down to 8 cm, forest floor cards.
- **Gap:** Natural ground is covered; built ground is not: no urban clutter kinds (litter, paper, cans, cigarette ends, leaves in gutters, broken glass) for streets, kerbs and car parks.
- **Rough cost:** 2 to 3 days (new kinds and a street placement rule in GroundDetail3D).
- **Likely technique:** Same GroundDetail3D route (GPU-written MultiMesh records the BLAS sees), placed by wind and kerb sheltering (gutters, corners, lee of walls) from the weather contract.
- **Sources:** Our ground-detail.md; Raad et al., Real-time procedural resurfacing using GPU mesh shader (Eurographics 2025)

### Ground decals: grime, stains, cracks

- **Status:** Gap (technique inferred)
- **They show:** Roads and pavements carry oil stains, tyre marks, cracks, patched tarmac and grime that break up repetition.
- **We have:** Godot Decal nodes, and the path tracer reads decals (raytracing_decals_inc.glsl). RoadRelief3D gives road relief; scans for materials.
- **Gap:** No procedural decal scatter: decals are hand placed. Nothing places grime and stains by rule (junction braking zones, parking bays, kerb lines, under trees).
- **Rough cost:** 2 to 3 days.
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
- **Likely technique:** Material displacement on tessellated clusters (Unreal 5.4+ Nanite tessellation), shared with placement so plants sit on the drawn ground (Horizon's rule).
- **Sources:** Epic, Nanite Tessellation docs (UE 5.4+); van Muijden 2017

## Sky and weather

### Volumetric clouds you can fly through

- **Status:** Small gap / check
- **They show:** Procedural volumetric clouds tied to the weather; aircraft fly through them (Digital Foundry launch review). Rockstar's sky lineage is RDR2's, which it did publish.
- **We have:** Nubis-style clouds with every cloud kind driven by the weather (clouds.md: cumulus cells, storms, cirrus, halos, lightning lit from inside, virga, contrails), sky cost work (#435).
- **Gap:** Camera inside and above the cloud layer is untested at aircraft speed and height, and its cost unmeasured.
- **Rough cost:** One bench run (flight path through a storm cell), fixes after.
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
- **Likely technique:** Vertex animation textures for far crowds and simplified cars on instanced records, as in Epic's City Sample (Mass + VAT).
- **Sources:** Epic, City Sample project documentation (2022)

## Vehicles

### Car paint with metallic flakes

- **Status:** Gap
- **They show:** Paint said to rival Forza: deep clear coat with sparkling metallic flake.
- **We have:** Clearcoat in raster and PT (clearcoat-thin-transmission.md).
- **Gap:** No flake layer: metallic paints read as smooth metal under a coat.
- **Rough cost:** 2 days.
- **Likely technique:** Statistical flake model: a flake normal distribution per texel footprint with glints, under the clear coat.
- **Sources:** Golla and Klein, An Efficient Statistical Data Representation for Real-Time Rendering of Metallic Effect Car Paints (2017); Ershov et al., Rendering Pearlescent Appearance (2001)

### Body damage: dents and parts that come off

- **Status:** Gap (technique inferred)
- **They show:** Panels deform, parts detach, damage changes handling.
- **We have:** PhysX vehicle and drivetrain, PhysXDestructible3D for props.
- **Gap:** Vehicle bodies do not deform.
- **Rough cost:** 4 to 5 days.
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
