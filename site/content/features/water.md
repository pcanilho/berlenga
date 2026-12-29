---
title: "Water"
weight: 84
group: "Weather and water"
summary: "Refraction, caustics, open and storm seas, shore waves, rivers, waterfalls and floods."
share: "ocean-swell.jpg"
---

## Light in water

- **Water on phones** (no setting): water surfaces, rivers, waterfalls, wakes and floating bodies need no PhysX, so they build for Android, iOS, macOS and the web, and render with their reflections on the Mobile renderer.
- **Shorter water shaders on phones** (`physics/physx_3d/water/settled_uniforms`, on by default on phones): water settings that keep still are constants of the shader from the first frame on, which also makes it shorter to compile, and a scene without weather has no rain or gusts in it. The same scene asks for the same shader on every run and machine, so shaders baked ahead fit. A loading screen can wait for the last one (`is_shader_ready()`). The first change of a setting shows after a short compile in the background.
- **Water in VR** (no setting): the sea and lakes draw for both eyes in Forward+ and Mobile.
- **Each sea pixel shaded once on phones** (`rendering/shading/shade_once/enabled`; shader `render_mode shade_once`): on Mobile, the open sea's shape is drawn first and its pixels shaded after, so its small triangles never shade a pixel twice; any finely tessellated surface can ask for it.
- **Shadows on water** (always on): rivers, lakes and the sea take shadows from terrain, objects and clouds in raster, as they already do under path tracing, on the surface and inside the water, seen from above or below; path traced shadows pass through the water, so a shallow bed takes the depth's tint on the way down as well as up. The open sea's raster colour matches the path tracer's. At a low sun, waves shade their own lee sides (`wave_shadows`).
- **Refraction** (`rendering/pathtracing/refraction`): water and glass blocks bend light by their IOR, with total internal reflection and depth tint; glTF `KHR_materials_volume`, `KHR_materials_ior`.
- **Two-layer refraction** (`rendering/transparency/refraction_second_layer`): in raster, water and glass refract the water or glass behind them, so a pool shows through a falling stream.

  ![A pool with a checkered floor and coloured posts, refraction off and on](media/water-refraction.jpg)

  *Refraction off, then on: the posts shift at the surface and the floor darkens with depth.*

- **Murky water** (same setting): scattering media; `IOR`, `ABSORPTION` and `SCATTERING` in shaders; glTF `KHR_materials_scatter` draft.
- **Water types** (`water_type` on sea, lakes and rivers): measured water from clear open ocean through coastal and turbid water to clear springs, tannin rivers and blackwater swamps, raster and path traced; `get_water_sighting_range()`.
- **Scattering cap** (`rendering/pathtracing/medium_max_scatter_events`): past the first event, paths in water go on in the similar medium: fewer events, less noise, the multiple scattering kept.
- **River colour** (`PhysXRiver3D.dissolved_organic_absorption`, `clarity`): rivers carry dissolved organic matter and fine silt from measured stream data, and light leaving water follows the n-squared radiance law in raster and path tracing, so rivers read darker and browner, as real ones do.

  ![The pool with clear and with murky water](media/murky-water.jpg)

  *Murky water: a green glow fills the deep end.*

- **Caustics** (`rendering/pathtracing/caustics`, `caustics_by_need`, `caustics_own_pass`, `caustics_lookup_by_tile`, `camera_medium_once`, `radiance_cache_under_caustics`; raster `caustics_enabled`, `foam_shade`; `physics/physx_3d/water/caustics_map_size`): sunlight lines under rippled water. In raster, sunlight focused by the waves moves over the bed under clear water, following the scene's sun, and foam shades the sand beneath it while gaps in the swash lace stay lit, as under path tracing.

  ![A rippled pool, caustics off and on](media/caustics.jpg)

  *Caustics: bright lines on the pool floor.*

  ![Clear shallows over sand, raster, caustics_enabled off and on](media/water-raster-caustics.jpg)

  *Raster caustics: sunlight focused by the waves lies in a web over the sand of the shallows.*

- **Caustic cascades** (`rendering/pathtracing/caustics_cascades`): sun caustics out to 256 m, near lines unchanged.
- **Water rests unseen** (`physics/physx_3d/water/rest_when_unseen`): on Forward+ and path traced, a sea or lake that nothing sees, reads or stirs steps less often, and shows the waves of its own frame when it comes back into view.

## Sea and lakes

- **Clear water** (`clear_water`, `shore_depth_fade`): in raster, as under path tracing, the bed shows through the shallows of sea, lakes and rivers, refracted, and fades with depth; rivers fade softly into the bank at the waterline.

- **Path-traced ocean** (`PhysXWaterSurface3D`: `pathtraced_absorption`, `pathtraced_scattering`, `pathtraced_roughness`): waves refract, tint and scatter, with caustics on the seabed.

  ![Ocean shallows with floating crates, raster vs path traced](media/ocean.jpg)

  *Ocean: sand and caustic light through the water.*

- **Ocean swell** (`wave_cascades`, `wave_tile_breakup`): up to four wave layers give long swell under the chop, each layer blended so its tile never repeats (Heitz and Neyret 2018), whitecaps where they add up, on a shallow-water (TMA) spectrum; set `depth` to the real depth for open sea (the 3 m default damps long waves).

  ![Deep open sea under overcast sky with three wave layers, raster](media/ocean-swell.jpg)

  *Ocean swell: three wave layers run long swell under the chop, and no wave tile repeats.*

- **Measured wave spreading** (`wave_spreading`, `swell`): Donelan-Banner spreading as Horvath (2015) fits it, with swell; slopes at 14 m/s match Cox and Munk's measurements.

  ![Sea surface height from above, 160 m at 14 m/s, four spreading models](media/ocean-spreading.jpg)

  *Wave spreading: cos² gave long parallel crests; the measured spreading breaks them up, and swell adds long crests back.*

- **One-pass ocean transform** (`physics/physx_3d/water/shared_memory_fft`): each wave layer's transform runs whole in shared memory, two passes a step instead of one per stage, eight points at a time in registers; the same waves.

- **Whitecaps by wind speed** (`whitecap_auto`; `whitecap_cover_scale`): whitecap cover follows the wind speed as measured at sea (Monahan 1980), whatever the wave settings.

  ![Sea from above at 6, 14 and 20 m/s, fixed whitecap threshold and whitecap_auto](media/whitecaps.jpg)

  *Whitecaps: with a fixed threshold the cover barely changes with the wind; now it grows from none at 6 m/s to many at 20 m/s.*

- **Storm seas** (`crest_spray`, `crest_spray_amount`): above 9 m/s of wind, breaking crests throw puffs of spume downwind; above 14 m/s, gale foam lies in thin broken streaks along the wind.

  ![Storm sea at 20 m/s looking downwind, without and with storm spray, raster](media/water-storm-seas.jpg)

  *Storm seas: at 20 m/s spume blows off the far crests and foam lies in broken streaks along the wind.*

- **Torn spray sheets** (`crest_sheets`): in a gale the wind tears thin sheets of water off folding crests, in raster and path tracing.

  ![A gale sea from 2 m up across the wind, without and with torn spray sheets, raster](media/water-spray-sheets.jpg)

  *Torn spray sheets: veils of spray stream downwind off the folding crests.*

- **Crisp sea foam** (`foam_crisp`, `foam_relief`): sharp patch edges, torn lobed holes and bubble relief, up close and at range; distant foam keeps its lace in raster instead of turning to flat white sheets.

  ![Sea foam on a rough sea a few metres away, without and with crisp foam, raster](media/water-foam-crisp.jpg)

  *Crisp sea foam: soft foam turns into torn patches with ragged holes, floating rafts and raised bubble relief.*

- **Crest glow** (`crest_glow`): low sun shines through a thin line along the high crest tops in the water's own colour, scaled to the sea's chop, in raster; path tracing already scatters through them.

  ![A low sun ahead over a moderate sea from 1.3 m up, without and with crest glow, raster](media/water-crest-glow.jpg)

  *Crest glow: the low sun lights the thin top of the near wave crest in the water's own turquoise.*

- **Spilling rollers** (`roller_strength`): breaking crests carry a raised, churning roller of white water.
- **Ocean detail** (`detail_waves`, `far_filter`; `bubble_strength`): short ripples down to 8 cm; on every wave cascade, waves smaller than a pixel pass into the surface roughness, so near and far sun glitter keeps the right width, and the far sea mirrors the sky through their mean Fresnel instead of turning into a pale sheet; whitecaps age into lace with bubble grain, and a turquoise bubble plume glows under fresh foam.

  ![Sun glitter on a moderate sea from 2 m up, without and with detail waves, raster](media/water-ocean-detail.jpg)

  *Ocean detail: the sun's path breaks into fine glints instead of a few smooth streaks.*

  ![A fresh whitecap seen steeply from 4 m up, raster](media/water-bubble-plume.jpg)

  *Ocean detail: a turquoise bubble plume glows under a fresh whitecap.*

  ![The far sea toward a low sun from 1.3 m up, without and with far filtering, raster](media/water-far-sea.jpg)

  *Far filtering: grainy far crests and dark posts along the horizon settle into smooth distant sea.*

- **Lake ripples** (automatic from `fetch`): on short fetches the wave grid gets finer, up to 256 points, so lakes keep their short wind ripples and sun glitter; open sea is unchanged.

  ![A lake looking into the sun, raster, with wind ripples and glitter](media/lake-ripples.jpg)

  *Lake ripples: short wind waves and sun glitter on a lake, where the surface used to lie flat.*

- **Impulse waves** (`WorldWater.wave()`): avalanches, slides and calving ice send waves across lakes that shoal and reflect off the shores.
- **Oasis springs** (`OasisSprings3D`): still spring pools in the desert, each sized by its spring's water balance and with its own outline, with sand boils heaving at the vents, in clear spring water, and only where the ground is hollowed.
- **Sea caves** (`PhysXSeaCaveWater3D`, `wavelets`): the sea's own water runs inside sea caves, handed over softly at the arch, with waves reflecting off the walls and small wavelets rippling the water inside.

  ![Water inside a sea cave looking out to the sea, wavelets off and on, raster](media/water-sea-cave-wavelets.jpg)

  *Sea cave wavelets: off, the cave water is glassy; on, small wavelets break up the glitter and ripple the water inside.*

- **Cave pools** (`seabed_probe_height`): pool water under a cave roof measures the real floor beneath it, so a shallow pool thins out to its rim.
- **Underground reflections** (`screen_reflections`): with `raster_reflections` off, still water and streams mirror the cave around them in raster; rivers keep clear water.
- **Raster reflections** (`raster_reflections` on PhysXWaterSurface3D and PhysXRiver3D): raster sea and rivers reflect the sky and the sun's glitter by the exact Fresnel term, matching the path tracer, and omni and spot lights glint on all raster water; raster waterfalls, white water, sea foam and wet sand take the scene's shadows, sky light and cloud shadows; the water's own colour is lit by sun and sky, so the sea darkens at dusk, and the bed is lit through the surface's Fresnel transmission, as under path tracing.

  ![Raster sea toward the sun, before and with raster_reflections](media/water-reflections.jpg)

  *Raster reflections: the flat dark sea now shows the sky and a band of sun glitter.*

  ![A raster waterfall in a shaded gorge, before and lit by the scene](media/waterfall-lighting.jpg)

  *Waterfall lighting: the raster fall no longer glows white in the shade of the gorge.*

  ![Shore foam in shade, raster, before and lit by the scene](media/sea-foam-lighting.jpg)

  *Foam lighting: shore foam in shade is no longer bright white.*

- **Finer water mesh up close** (`mesh_detail`).
- **Boat wakes** (`PhysXWaterWake3D.dispersive`, `breaking_slope`): waves stepped with deep-water dispersion in Fourier space form the Kelvin pattern, a 19.5 degree wedge of transverse and diverging waves. However many physics ticks a drawn frame covers, they take one GPU step.

  ![Wake heights from above at 4, 6 and 10 m/s, before and now](media/boat-wakes.jpg)

  *Boat wakes: before, a flat wedge; now transverse and diverging waves form the Kelvin pattern.*

## Shore

- **Sea tide** (`PhysXWaterSurface3D.tide_enabled`, `tide_m2_amplitude`, `tide_m2_phase` and the other constituents): the sea rises and falls by a tide gauge's harmonic constants on the weather's clock, and the shore, swash and wet beach sand follow the level without a rebuild.

  ![A beach and the sea from above at low and high tide, raster](media/water-tide.jpg)

  *Sea tide: at high water the sea covers most of the beach.*
- **Shore waves** (`shore_waves`; `open_sea_beyond`, `terrain_source`): swell turns with the seabed, grows in the shallows, breaks and runs up the sand (Stockdon run-up); lakes get shore waves from their own wind only, and a generated world's sea breaks on every coast, in sections that spill, show lit faces under the lip and tear open into lace foam.

  ![Waves breaking on a beach, raster](media/shore-waves.gif)

  *Shore waves: swell breaks into foam on the beach.*

  ![Surf breaking in sections onto a sandy beach, raster](media/shore-surf.jpg)

  *Surf: breakers open into torn lace foam over sand ripples in the shallows.*

  ![Waves run up a sloping beach and draw back](media/shore-runup.gif)

  *Run-up: the wash climbs the sand and drains back.*

- **Wave groups** (`shore_wave_groups`): shore waves arrive in sets with their own Rayleigh heights, so each breaks at its own place.
- **Plunging breakers** (`shore_wave_curl`, `shore_spray`, `shore_spray_amount`): the crest throws a sheet of water that lands ahead and sinks into the bore, with spray where it is thin and where it lands. Torn foam streams with the thrown water, and the sheet has ridges and a ragged edge.

  ![A plunging breaker throwing a sheet of water with spray, raster](media/shore-curl.jpg)

  *Plunging breakers: the sheet thrown off the crest, with spray along its thin edge.*

- **Breakers off the main thread** (`physics/physx_3d/water/breakers_thread`): plunging lips are built on the surface's own thread.
- **Breakers on the GPU** (`physics/physx_3d/water/breakers_gpu`; `breakers_gpu_samples`, `breakers_gpu_root`, `breakers_gpu_splash`, `breakers_crest_spacing`): plunging lips shaped on the GPU, with roots on the drawn surface and splash-up ahead of each landing jet.

- **Shore wetness** (`contact_wetness` on PhysXWaterSurface3D and PhysXRiver3D): sand, rocks and plants stay wet up to where the waves ran or the river reached, and dry with the weather.
- **Rock contact foam** (`contact_foam`): white water rings where the sea meets stacks, boulders and cliff feet, widening as each wave arrives, and washes over rock tops just under the surface.

## Rivers

Rivers, currents, waterfalls and floods: [Rivers and currents]({{< relref "rivers" >}}).

## Under water

- **Camera under water** (path traced automatically; raster with `underwater_enabled`): fog, scattering, Snell's window, image split at the water line. In raster, omni and spot lights glow and scatter in the water, as under path tracing.

  ![Under water near crates, raster vs path traced](media/underwater.jpg)

  ![The camera dives through the water surface](media/underwater-dive.gif)

  *Under water: light scattering and the surface seen from below.*

- **Bubbles** (`PhysXWaterBubbles3D`): air bubbles from moving bodies, entries, propellers and breath, sized and rising as measured, growing toward the surface, reflecting the water's light and catching the sun.
- **Light shafts** (`rendering/pathtracing/caustics_volume`; raster `underwater_caustic_shafts`): sunlight focused by the waves runs down through the water in shafts, seen from below.
