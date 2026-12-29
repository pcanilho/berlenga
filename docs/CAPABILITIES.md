# Engine capabilities

What Berlenga can do, grouped by capability, as the source for the docs site and README. One line per capability with
its main node or setting; the feature pages on the site carry every setting. Procedural open-world tech comes first.

Status: everything below **In progress** is on `main`. Opt-in capabilities say so; the rest are on when their node is
in the scene.

## Procedural worlds

### Terrain
- **Mountain generation** (`TerrainGenerator3D`): ranges raised from uplift maps, drawn ranges and noise, eroded by rivers to a steady shape, with branching gullies finer than the grid.
- **Rock layers and waterfalls** (`strata_enabled`): hard and soft bands give caprock waterfalls and level ledges.
- **Glacial valleys** (`glacial_enabled`, `moraine_age`): ice ages carve troughs, cirques and lake basins; moraines dam lakes and valleys fill flat.
- **Rivers, lakes and meanders** (`meander_age`, `river_runoff`): depressions fill and spill into lakes, rivers meander and leave oxbows.
- **Coasts and beaches** (`TerrainGuide3D` Coast, Beach): drawn bays, shores and islands with beaches toward their natural profile.
- **Guides and touch-ups** (`TerrainGuide3D`, `TerrainBrush3D`): draw ridges, valleys and rock bars before erosion; brush edits re-solve lakes and rivers.
- **Run-time edits** (`Landscape3D.add_crater`, `edit_heights`; `WorldGround.ground_edited`): craters and trenches cut while the game runs and saved with the scene; collision, plants, snow, weather and water follow.
- **Imported heightmaps** (`base_height_map`): another tool's heightmap becomes the ground, with rivers, rock, soil and detail worked out on it.
- **Climate maps** (`TerrainDataMap3D.bake_climate()`): temperature, rain and snow lines from height, slope and the prevailing wind, read by every system.
- **Terrain material** (`TerrainMaterial3D`): rock, soil, scree and sand from the generator's maps, scanned textures, erosion detail below the vertex spacing, kept under path tracing.
- **Ground page cache** (`rendering/terrain/virtual_texture/enabled`): the ground material baked into pages round the camera once and read back each frame, on Forward+ and Mobile.
- **Survey data** (`TerrainMaterial3D.surface_class_map`, `markings`; `Landscape3D.breaklines`; `VegetationField3D.plant_survey`): land cover maps, sealed surfaces, quays and kerbs, road markings and surveyed plants.

### Plants and trees
- **Plants placed by habitat** (`VegetationField3D`, `Biome`, `PlantSpecies`): species by slope, wetness, soil, climate and distance to water, the same for a given seed.
- **Plant species catalogue**: grasses, herbs, ferns, shrubs and trees from real field data, each with its season.
- **Trees that grow** (`TreeGenerator`): grown bud by bud competing for light, with bark, roots, lichen, broken limbs and veteran forms.
- **Seasons** (`WeatherMap3D.get_season()`): budburst, leaf colour, leaf fall and late frost from the date and climate.
- **Grass fields** (`GrassField3D`): dense grass that bends in wind, is trampled, floods and dries, with a far colour bake.
- **Ready-made setups** (`VegetationSetup`): a field's species, mix and shared settings in one resource.

### Rocks
- **Rock by rock type** (`RockGenerator.rock_type`, `RockField3D`): stones break along their rock type's joints and weather their own way.
- **Cliffs built of rock** (`RockField3D.cliff_kit`): steep faces are built of joint-bounded pillars and blocks.
- **Rockfall** (`RockField3D`): loose rock falls, rolls and settles into talus.

### Ground
- **Prints, ruts and mud** (`GroundSurface3D`): feet and wheels leave prints and ruts by the ground's bearing strength; mud splashes and fills.
- **Sand** (`GroundSurface3D`, `dunes_enabled`): ripples, coastal dunes and sand seas, wet and dry sand, rain pits, glints and wind-blown grains.
- **Forest floor** (`PlantGenerator.make_floor()`, `LeafFall3D`): leaf litter, moss and plants on and between stones; falling leaves drift and pile.

### Snow
- **Snowpack** (`SnowCover3D`): snow falls, settles, melts and slides with the weather; a climate bake lays a whole winter over the terrain.
- **Wind-shaped snow** (`wind_transport_enabled`, `spindrift_enabled`): scoured crests, filled lees, drifts behind obstacles, cornices and spindrift.
- **Snow surface** (`SnowSurface3D`): prints, ruts and bow waves; crusts that break into plates; suncups, slush and hoar frost.

## Living world

### Weather and wind
- **One weather map** (`WeatherMap3D`): wind, cloud cover, rain, wetness and season round the camera, read by every shader and system, raster and path traced.
- **Wind** (`terrain_wind_enabled`): gusts from a measured spectrum, faster over crests, calm in lees, along valleys, sheltered by canopies and buildings.
- **Rain and snowfall** (`RainFall3D`): real drop sizes and fall speeds, splashes, drips and haze; rain, sleet and snow by height.
- **Storms and lightning** (`add_storm`, `WeatherLightning3D`): drifting storm cells, lightning that strikes tall things and starts fires, thunder.
- **Wet surfaces**: materials darken and gloss as they wet, puddles fill and dry.

### Sky and clouds
- **Sun and moon clock** (`SkyClock`): sun, moon and stars placed from date, time and place.
- **Sky atmosphere** (`WeatherSkyMaterial`): multiple-scattering atmosphere with twilight and aerial perspective.
- **Volumetric clouds** (`cloud_evolution`, `cloud_reprojection`): clouds shaped by the weather map, forming and clearing, with matching shadows in raster and path tracing.
- **Night sky**: stars, moon phase, airglow and city skyglow.
- **Height fog and haze**: fog by height and haze from visibility and humidity, lit by the sun through cloud shadow.

### Water
- **Ocean** (`PhysXWaterSurface3D`): measured wave spectra in layers, swell under chop, whitecaps by wind speed, storm spray.
- **Shore waves and tide** (`shore_waves`, `tide_enabled`): swell breaks and runs up the beach; the tide moves swash and wet sand.
- **Rivers and waterfalls** (`PhysXRiver3D`, `PhysXWaterfalls3D`): currents, white water, mist and floods.
- **Live water** (`PhysXLiveWater3D`): water that flows, pools and pushes bodies, simulated on the GPU when set.
- **Refraction and caustics** (`rendering/pathtracing/refraction`, `caustics`): water and glass bend light; caustics on the bed, in raster too.

### Fire and smoke
- **Smoke and fire** (`PhysXFlow3D`): NVIDIA Flow gas that rests on the ground, pushes bodies and is traced as a medium; lit puffs where the GPU can't run Flow.
- **Spreading fire** (`PhysXFireSpread3D`): grass and litter burn at measured rates with the wind and slope; crowns torch, embers start spot fires.
- **Burning objects and buildings** (`PhysXBurnable3D`, `PhysXBuildingFire3D`): props char and break, rooms flash over, buildings collapse.

## Large worlds
- **Streamed ground** (`Landscape3D`): far ground in a few large tiles within a pixel of full detail, heights streamed coarse first.
- **World partition** (`WorldPartition3D`, `fast_geometry`): placed objects load and unload by cell on worker threads round the camera and streaming sources.
- **Streamed placement** (`VegetationField3D.streaming`): plants, grass and rocks placed in cells round the camera on worker threads.
- **Far stand-ins** (`HLOD3D`, `impostors`): static meshes merge per cell; far trees draw as octahedral impostors.
- **Streaming sources** (`StreamingSource3D`): load terrain, plants, rocks and collision ahead of a moving player or vehicle.
- **World cache** (`world/cache/enabled`): generated terrain, clouds and plants are stored and reloaded on the next launch.
- **Geometry streaming** (`rendering/streaming/geometry_streaming`, opt-in): mesh detail loads in fixed pages into one memory pool, drawn by raster and path tracing.
- **Software rasterizer** (`rendering/gpu_driven/software_raster`, opt-in): clusters of tiny triangles rasterized in compute.
- **Visibility buffer shading** (`rendering/forward_clustered/visibility_resolve`, `visibility_resolve_multimesh`, opt-in): the colour pass shades each pixel once from the triangle the depth prepass recorded there.
- **Paged leaves** (`rendering/gpu_driven/cluster_foliage_coverage_error`, opt-in): plant fields draw their leaves from streamed geometry pages.
- **Far from the origin** (`rendering/pathtracing/relative_origin_grid`): camera-relative tracing; double precision editor and templates.

## Rendering

### Path tracing
- **Path tracer** (`Environment.pathtracing_enabled`): light, shadow, reflection and refraction from one light transport; off until turned on.
- **Many lights**: a light grid round the camera samples every light by importance; emissive surfaces are lights.
- **Sky light sampling** (`rendering/pathtracing/sky_light_sampling`): the sky is sampled as a light, so open scenes clean up faster.
- **Radiance cache** (`radiance_cache`, `radiance_cache_every_bounce`): paths end on cached light at every bounce.
- **Light reuse** (`light_reuse`, `indirect_reuse`, opt-in): ReSTIR DI and GI share samples across pixels and frames.
- **Animated plants traced** (`tet_cages`): swaying plants traced through tetrahedral cages, one structure shared by every instance.
- **Opacity micromaps** (`opacity_micromaps`): cut-out leaves traced without any-hit shaders.
- **Persistent instances** (`persistent_instances`): unchanged objects cost no per-frame work.
- **Cluster geometry** (`cluster_acceleration_structures`, opt-in): RTX Mega Geometry cluster structures with a cluster LOD cut per copy.
- **Partitioned structures** (`partitioned_tlas`, opt-in): each frame rebuilds only the parts of the scene's top-level structure whose instances changed.
- **Far plants** (`mesh_lod_ray_cards`, `mesh_lod_plane_aggregates`, `bone_part_merge`): plants step from full parts to ray cards to crossed planes, swaying as rigid parts.
- **Plants as one structure** (`merge_plant_parts`): a plant's parts traced together, resting or swaying.
- **Pipeline and shader lists** (`precompile/project_list`, `shader_cache/project_list`): a project ships its path tracing pipelines and the shaders it writes at run time, so players' devices don't compile them in play.
- **Grass tiles** (`grass_patches`): a resting tile of grass traced as one structure.
- **Tessellated displacement** (`tessellated_displacement`): shader relief split finely by its size on screen, the same in Forward+ and path traced.
- **Inline shadow rays** (`inline_shadow_rays_auto`): shadow rays run inline when no material needs its own shadow test.
- **Shadow roulette** (`shadow_transmittance_roulette`, opt-in): shadow rays through dense grass end early by Russian roulette.
- **Wavefront path core** (`path_core`, opt-in): bounces sorted by material, each shaded by its own compute kernel.
- **Media** (`medium_max_scatter_events`): fog, smoke, water and snow haze traced as participating media.
- **Materials**: subsurface scattering, clearcoat, thin transmission, strand hair and wet surfaces, matching raster.

### Denoising and frame generation
- **DLSS Ray Reconstruction**: clean, stable path traced frames from few samples (Windows).
- **DLSS Frame Generation** (`rendering/streamline/frame_generation`): generated frames with the UI kept sharp (Windows).

### Raster
- **Ray-traced GI tier** (`rendering/raytraced_gi/enabled`, opt-in): ray-traced diffuse bounce and reflections for raster frames. It can lose the graphics card in large landscapes. Leave it off there; path tracing isn't affected.
- **Sun shadows** (`directional_shadow/screen_space_shadows`, on by default): screen-space contact shadows; every cascade cached and redrawn only where it changed.
- **Lamp shadows** (`positional_shadow/single_pass_lamps`): what moves in all lamps' shadows drawn in one pass.
- **Exposure** (`CameraAttributes`): histogram auto exposure, local exposure, eye adaptation, night vision and natural vignetting.
- **HDR output** (`display/window/hdr/output_encoding`): HDR on Windows, Linux (Wayland), macOS, iOS and Android; HDR10 output keeps frame generation running in HDR.
- **Lit transparents**: weighted blended transparency, two-layer refraction and lit smoke in raster.
- **Stochastic texture filtering** (`rendering/textures/stochastic_filtering`): one texture read per ground layer where the frame is averaged afterwards.

### Mobile renderer
- **Lighting** (`volumetric_fog/mobile/enabled`, `sdfgi/mobile/enabled`, `Environment.ssao_enabled`): froxel fog, bounced light and ambient occlusion on phones.
- **Smoke shadows from lamps** (`Light3D.smoke_shadow_enabled`, off by default): omni and spot lights cast soft shadows through particle smoke, on Forward+ too.
- **Cached shadows** (`rendering/lights_and_shadows/mobile/cached_shadows`): still casters of sun and lamp shadows kept in a cache.
- **Plant culling** (`rendering/gpu_driven/multimesh_culling_mobile`): MultiMesh culling, level of detail and range fades per instance, in VR too.
- **Upscaling** (`Viewport.scaling_3d_mode`): GSR 1 and FSR 1, or temporal upscaling with GSR 2 (not on Android yet) and MetalFX on Macs and iPhones, with dynamic resolution.
- **Mesh clusters** (`rendering/gpu_driven/cluster_culling_mobile`): heavy meshes draw only the clusters in view.
- **Mesh level streaming** (`rendering/streaming/mesh_levels`): heavy meshes load their near levels of detail inside a memory budget.
- **Float colours** (`rendering/viewport/mobile_color_format`): glow and tonemapping see bright lights as on Forward+.
- **Thermal steps** (`rendering/quality/thermal/enabled`, opt-in): a hot phone lowers the render size first, then the frame rate.
- **Compressed scans** (`rendering/textures/scans/compress`): scanned textures as ASTC and EAC on phones.
- **Water on phones**: water surfaces, rivers and wakes without PhysX, with their reflections.

### Frame pacing
- **Pipeline precompilation** (`rendering/pathtracing/precompile/*`): path tracing and raster pipelines compiled before they are drawn.
- **Dynamic resolution** (`rendering/scaling_3d/dynamic_resolution`): under DLSS the render size follows a frame-rate target.
- **Fewer GPU switches** (`rendering/rendering_device/engine_order`): each frame's work ordered for the fewest copy, draw and compute switches.
- **Async compute**: sky, fog and acceleration structure builds beside the main work; frame overlap.
- **Stall reports**: long GPU waits and frame stalls are reported instead of hanging silently.

## Physics and characters
- **PhysX 5** (Physics Engine: PhysX): Godot's bodies on PhysX 5, collision cooked on the loading thread.
- **Vehicles** (`PhysXVehicle3D`, `PhysXMotorcycle3D`, `PhysXTank3D`): wheeled and tracked vehicles that sink in mud, sand and snow.
- **Cloth** (`PhysXCloth3D`, `PhysXSkinnedCloth3D`): sewn garments and flags that tear and stir the air.
- **Destruction** (`PhysXDestructible3D`): Blast fracture for rock, wood and buildings.
- **Particle fluids** (`PhysXParticleFluid3D`): pours, splashes, foam and bubbles.
- **Animated crowds** (`MultiMesh.baked_animation`, `BakedBoneAnimation`): baked animations played on hundreds of figures in one MultiMesh, with root motion, on every renderer.
- **Far crowd figures as cards** (`crowd_animation/impostor`, `MultiMesh.impostor`; off by default): small, far figures of a crowd draw as lit cards that keep their animation and shadows.
- **Crowds between steps** (`MultiMesh.advance_animated_instances()`): a crowd moved in simulation steps draws smoothly in between, blended on the GPU.
- **Strand hair** (`PhysXHair3D`, `binding_mesh`): simulated strands bound to a deforming mesh, raster and path traced.

## Tools and platforms
- **Editor tools**: generate, sculpt, paint masks, draw rivers, World Map, shot lists; long builds show progress.
- **Boot splash** (`application/boot_splash/show_progress`): the splash draws while the main scene loads, with progress through warm-up.
- **Platforms**: editor on Windows and Linux (x86_64, arm64), macOS raster only; export templates for Windows, Linux, Web, Android, macOS and iOS (PhysX on Windows, Linux, Android, macOS and iOS; Jolt on the Web).
- **C++ and Rust** (GDExtension): the fork's API file ships with each release, single and double precision.
- **Quality levels** (`rendering/quality/level`): Low to Ultra, with a first-run pick.
- **Phone haptics** (`Haptics`, `HapticPattern`, `.ahap` loader; settings `input_devices/haptics/enabled`, `intensity`, `min_interval_ms`, `low_power_scale`, `debug_log`): presets, transients, continuous events and patterns with intensity and sharpness curves; capability queries and a tier. iOS: Core Haptics and UIKit feedback generators, everything (live parameter changes too). Android, richest first: primitive compositions (API 31+, transients only; sharpness picks the primitive), basic envelopes (API 36, sharpness kept, transients become 2 shortest ramps), amplitude waveforms (sharpness dropped, transients become 12 ms pulses, curves in 20 ms steps), on/off waveforms (strength dropped, 20 ms pulses); attack, decay and release are dropped. Presets below API 33 use View haptic feedback. Web: `navigator.vibrate()` on/off timings. Desktop, editor and headless: silent no-ops. `Input.vibrate_handheld()` keeps its platform calls behind the same switches.
- **Phone audio sessions** (`AudioSession`; settings `audio/general/ios/*`, `audio/general/android/session_category`, `duck_others`, `audio/general/mobile/silence_bus_on_other_audio`, `pause_on_headphones_unplugged`): runtime category, interruptions with a should-resume flag (iOS 27 lifecycle notifications where built with that SDK), output route and route changes, other-audio hint (mutes the `Music` bus by default), media services reset on iOS, Android audio focus with `USAGE_GAME` (Ambient takes none, as before).

## In progress
On branches, waiting on a GPU check before they merge.
- **Enhanced ReSTIR**: full path reuse for direct and indirect light.
- **Sampling budgets**: sky samples, cloud lighting and bounce light selection sized to the frame.
- **DLSS preset** as a player setting.
