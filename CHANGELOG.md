# Changelog

What changed in this fork, newest first. Upstream Godot's own changes are in its release notes.

Every pull request adds its entry as a file in `changelog.d/` (see [changelog.d/README.md](changelog.d/README.md)), in one of: Added, Changed, Fixed, Removed. Write what changes for someone using the engine, in one line, with the PR number. The release workflow publishes those entries as the release notes and moves them here under that release's heading.

## Unreleased

## v0.1.3 (2026-12-29)

### Fixed
- Shader baker: Mobile exports from a PC hold the weather sky's shaders that phones look for. The key depended on the editor's GPU.
- Shader baker: exports for Apple devices no longer hold the sky's compute shaders, which Metal can't compile or use.
- After an export, shaders that the editor hadn't compiled yet work without a restart.
- Shader baker: Mobile exports hold the shaders of ambient occlusion, contact shadows, subsurface scattering, temporal upscaling and the boot splash, instead of leaving them to the device. (#1200)
- Mobile no longer compiles the shaders of SSIL and screen-space reflections when ambient occlusion is first drawn. (#1200)
- Path tracing: with `rendering/streaming/release_mesh_buffers`, no more "Instance references a BLAS that is not valid" for swaying plants that leave the view.
- TerrainDataMap3D: `bake_climate()` in play replaced the climate while plant and grass workers could still read it, and rock workers its precipitation. New signal `climate_applying`, emitted just before; streamed plants are placed again for the new climate.
- Compatibility renderer: `WeatherSkyMaterial` draws its sky and clouds. Its shader did not compile there.
- Compatibility renderer: a sky shader's half and quarter resolution passes (`use_half_res_pass`, `use_quarter_res_pass`) are drawn, for the screen and for the radiance map. `HALF_RES_COLOR` and `QUARTER_RES_COLOR` read black before. With several views (XR) they still do.
- Compatibility renderer: a sky shader's own functions can read `AT_CUBEMAP_PASS`, `AT_HALF_RES_PASS` and `AT_QUARTER_RES_PASS`.
- Crowds: far figures no longer vanish when the impostor of a `BakedBoneAnimation` is baked again while its crowd is drawn, and a bake that fails keeps the last one.
- Forward+: a moving animated crowd (MultiMesh with baked bones) no longer loses most of its sun shadow with `single_pass_cascades` on.
- Shadows of plants and crowds between two forms no longer change a little when what casts them comes to rest.
- The shadow of a material with a dithered distance fade no longer changes its dots when what casts it comes to rest.
- Displaced materials on animated crowds with 4 to 7, 12 to 15, ... bones no longer read a `DISPLACEMENT_SPACING` meant for diced meshes.
- A shader that changes during play and is replaced again before it is compiled (`set_shader_when_ready()`, `Shader.set_code_when_ready()`, the sea's shader on phones) no longer holds the frame until the thrown-away one has finished compiling.
- Freeing a node with its own surface material before it was drawn, or at any time with `--headless`, no longer prints `Parameter "material" is null`.
- PhysXFlow3D: the Mobile renderer no longer builds the gas's light grid for `surface_glow`, which only Forward+ reads.
- PhysXFlow3D: a hidden node's gas is no longer drawn. Before, `hide()` on it or a parent left the smoke in the picture at its full cost.
- iOS export: the app links MetalFX, so the MetalFX scaling modes no longer fall back to FSR 1 or GSR 2 on iPhones that have it. (#1274)
- Metal: MetalFX's passes have a GPU time of their own in the profiler. (#1274)
- MetalFX scaling no longer loses a frame's picture where it is the first work in a command buffer. (#1274)
- Mobile: particles stay in the picture when a temporal upscaler starts, and moving things keep their motion on a frame where smoke or gas remakes its shadow. (#1280)
- Mobile: a spatial shader whose `fragment()` or `light()` calls a function of its own that reads `TIME` compiles again. Broken since 0.1.2. (#1288)
- Mobile renderer: a lamp with a size or a projector that goes out of view no longer makes every material near it compile one more pipeline.
- Streamed meshes: a full pool lowers the detail again instead of leaving pages waiting for good. The coarser pages above the drawn ones now count as used.
- A material that a shader uniform moves no longer leaves trails under TAA or a temporal upscaler when its `vertex()` reads last frame's value where `PREVIOUS_FRAME` is true: such a material counts as moving, and Mobile sets `PREVIOUS_FRAME` (always false there before). (#1289)
- Path tracing: with that limit, the bed and what stands under water came out too dark, and so did water made with StandardMaterial3D.
- A draw that needs a pipeline queued at low priority compiles it at once, instead of waiting for a free worker. While a scene's shaders compiled on a first start, the loading screen could stand still for seconds.
- PhysXWaterSurface3D: with `physics/physx_3d/water/settled_uniforms` on, a scene asks for the same water shader on every run and every machine, so a list of shaders baked ahead holds the one a phone draws. (#1256)
- Streamed geometry (rendering/streaming/geometry_streaming, off by default): no pages are built and no memory pool of 256 MB or more is made on a device that can't draw or trace from them.
- Geometry drawn from streamed pages (`rendering/streaming/raster_pages`) skips what is hidden behind other geometry at default settings, instead of only with the meshlet path on. `RenderingServer.get_perf_feature_counters()` counts it (`paged_surfaces`, `page_clusters_held_back`, `page_clusters_tested`, `page_clusters_hidden`).
- `LeafFall3D` and `SeedDown3D` report the bounds of the leaves and seeds in the air instead of a box 20 km high.
- The first import of a project no longer prints "Unrecognized binary resource file" for text resources (`.tres`) that have no saved UID yet.
- `PhysXWaterSurface3D`: the underwater view's full-screen fog and underside are drawn only with the camera in the water or about half a meter over it, no longer up to 4 m above any water. They also made every water pixel of the frame shade twice.
- Forward+: a screen-reading material with `depth_test_disabled` (the underwater fog, a full-screen overlay) no longer takes part in the two-layer refraction, which shaded it an extra time.
- The copies of a MultiMesh filled with `set_instance_transform()` have no motion vectors in their first frame. They seemed to come from the MultiMesh's origin.
- Weather: the frame no longer waits for the shaders of the sky's tables on a first start. The sky draws without them until they are compiled.

### Added
- `--record-shaders-for ios` (or `android`) records the project's shader list on a computer with the phone's project settings, which can change the shaders.
- Crowds: a project's own shader can draw the cards of far figures (`AnimatedImpostor.material`, `#include "berlenga/crowd_card.gdshaderinc"`), with baked lamps read by world position or a look per figure from `INSTANCE_CUSTOM`. `AnimatedImpostor.bake()` takes standard materials for surfaces whose shader it can't read (#1244).
- Crowds: figures moved in simulation steps are drawn smoothly between them. `MultiMesh.advance_animated_instances()` starts a step and `animated_instances_fraction` says how far along it is; the GPU blends the placements, so they are only sent at the steps (#1245).
- `DITHER_COORD` in `fragment()` of spatial shaders: `FRAGCOORD.xy` for a dither, which in a shadow pass counts the light's own texels.
- Diagnostic setting `rendering/terrain/virtual_texture/raster_leave_out_test`: leaves chosen parts out of the ground's page shader (one bit each), to time what each costs.
- `RenderingServer.get_compiled_shaders()` names each shader that a launch had to compile itself, to find what an export's shader baker misses. (#1200)
- `RenderingServer.get_perf_feature_counters()`: `page_ktris_drawn` and `page_clusters_small`, the triangles streamed geometry draws in the colour pass and its pieces under 16 pixels.
- `PhysXWaterSurface3D.is_shader_ready()`: true once the water is drawn with the last shader it makes, for a loading screen to wait on. (#1256)
- Profiler: FSR 1, GSR 1 and MetalFX spatial have a GPU time of their own, in place of a share of "Tonemap". (#1279)
- `BERLENGA_PEEL_REUSE_STATS=N` prints, every N frames, the surfaces that refract the scene and how many of their pixels are shaded once.

### Changed
- Shader baker: exports for Metal hold the scene shaders in half precision only, the one every Metal device uses. (#1200)
- Close-up bark finds the trunks near the camera in a list of the cells that draw trees, instead of looking through every cell of plants a few times a second.
- Path tracing: a small ray query looks for blended surfaces before a path walks through them, so a scene with a little spray or glass no longer sends a second full ray for every step of every path. The picture is the same; `rendering/pathtracing/blended_layer_probe` turns it off.
- Path tracing: `BERLENGA_PT_LEAF_COUNT=N` also prints `RT_LAYER_COUNT` (how many path steps looked for blended surfaces, and how many were spared the walk) and `RT_BLENDED_MATERIAL` (which materials those surfaces have).
- Boot splash: the whole default splash (mark, ring, lettering and the step's name) scales with the window and the display's density, so it covers the same share of a 1080p and a 4K screen and reads on phones. The step's name is nearly twice as large at 1080p, and the image is stored sharper. The Web page, Android's start view and the iOS launch screen follow. A custom image keeps its stretch mode. (#1264)
- Depth-only passes compile a material's `fragment()` only up to its last statement that may discard or write `DEPTH`. The second refraction layer of the water needed its whole surface shader for that, half a minute of driver time on a first start.
- PhysXFlow3D: the Mobile renderer draws gas at half the resolution, only over the part of the view it covers, and blends it into the frame along the edges of what stands in it (`physics/physx_3d/flow/mobile_resolution_divisor`, 1 for the full resolution).
- PhysXFlow3D: the Mobile renderer draws gas in one march that skips empty air, with its light worked out once a frame on a grid, instead of in two marches.
- PhysXFlow3D: on the Mobile renderer, a view with no gas in it is no longer copied out and back.
- GrassField3D: the undergrowth's shade on a new tile (undergrowth_field) is worked out in the tile's worker task and no longer on the main thread. New performance counter `grass_shade_grids_worker`.
- Terrain with a grass tint: the ground reads the sward's cover once a pixel, works no turf out where none shows, and fades streaks finer than a pixel to their mean. Same picture near the camera, less shimmer far off.
- Terrain: the ground's noise and the scree's loose stones take their random values from one 2 MB table instead of a hash (`rendering/terrain/material/noise_from_table`, on). Stones and patterns lie differently, with the same look. Compatibility keeps the hash.
- Terrain: the search for the nearest scree stones looks at the ten cells that can matter instead of 27, from lists made once (8 MB, Forward+ only).
- Terrain: the noise of the cliffs' relief, terracettes and bare patches hashes its eight corners together, about a fifth of the operations for the same values.
- Terrain: the cliffs' relief skips the noise that can't change it at a point (a third of the calls), in the ground's shader and in Landscape3D.
- Terrain pages: the ground's page shader no longer carries the rock joints' code, which it never draws (45,123 to 43,527 instructions on RADV; pictures identical).
- The terrain virtual texture bakes a frame's pages together, up to four at a time (two on Mobile), and no longer one after the other; its bake pass gets a shader without the camera's code.
- Shadow passes and material bakes no longer wait for each other through feedback buffers that none of them writes.
- Terrain: the near ground's vertices on cliffs and banks read how far the relief may push them from a small map of what the landscape already worked out, instead of sampling the relief eleven times in every pass (`rendering/terrain/material/relief_scale_from_map`, on). Path traced hits on the near ground too.
- Terrain: passes that keep only depth (shadow maps, the depth prepass) no longer work out the near ground's relief normal.
- `examples/ship_harbour` has one loading screen, at the start: every stop is made and drawn behind it, and it waits for the sea's last shader, so nothing is made, freed or compiled on the way.
- `examples/ship_harbour`: rubber pillars stand in the ship's way, bend under the hull and spring back, in place of the fenders beside it.
- `examples/ship_harbour`: the benchmark names the shaders the phone had to build.
- `examples/ship_harbour`: test builds have a button that switches the upscaler, and compare GSR 1, GSR 2 and MetalFX in the harbour after the lap.
- Path traced shadow and sky rays run inside the hit shader in scenes with grass and leaves too, once every leaf's material tells the light it lets through (`rendering/pathtracing/inline_shadow_rays_auto_thin_casters`, on).
- GrassField3D's far sward is cut out only where the climate or a frost map can leave ground bare; elsewhere it is an opaque surface.
- Forward+: with ambient occlusion, reflections or global illumination on, normals and roughness are drawn after the depth instead of with it, so each material runs only for the pixels that show (`rendering/forward_clustered/normals_after_depth`, on).
- Vegetation: walking through planted ground costs the processor less. A plant cell's wind bound is worked out once, its records are set in one call, and the plants under a changed trample map are found through the scene's box tree.
- MultiMesh: the records buffer is made when the records are set, or before the next frame draws, so with motion vectors on it is made once and not twice.
- VegetationField3D: when the wind's bound changes, the streamed plant cells take their new one 256 a step and no longer all in one frame, and plants that leave the stream go within half of `stream_budget_msec`, the rest in the next steps. New performance counter `plant_kinds_left_in`.
- TreeGenerator: the worker that grows a close-up tree also works out how far it can sway. Before, the frame that first drew it read the whole mesh back from the GPU. New performance counter `plant_sway_read_back`: meshes still read back for this.
- Path tracing: the sun's caustic photons are sent in a pass of their own before the trace, those that only look for water packed together, instead of at the head of every pixel's path (`rendering/pathtracing/caustics_own_pass`, on).
- Path tracing: where only a few bright spots make the sky uneven, such as a thin cloud's edge in front of the sun, surfaces the camera sees trace their second sky ray only toward those spots (`rendering/pathtracing/sky_light_sampling_by_need`).
- Path tracing: a path scatters once in water with the water's own phase function and then goes on in a similar medium with far fewer events (`rendering/pathtracing/medium_max_scatter_events`, now 1, was -1). Water comes closer to a long reference, with less noise and fewer rays.
- Path tracing: under water, the rays that look for the sky go where light can leave the water, so there is less noise, and in murky water fewer rays. A river's surface no longer works out its shoreline for light rays in mid-stream.
- Rocks (`RockField3D`, `RockGenerator`): what a whole stone shares goes to its pixels packed, 15 numbers a vertex in place of 26.
- Terrain: close-up scree stones take 30 to 50% fewer cell searches a pixel in both renderers, for the same picture (#1259).
- Path tracing with many plants takes less processor time: buffers that rest are no longer followed one by one each frame, captured plants are found without a search, and the resting copies' record jobs stay on the GPU.
- Shaders: reading a shader's text takes about half the time, so scenes with many or long shaders load sooner on every start. Nothing about the compiled shaders changes.
- Path tracing: where the only gas is a waterfall's mist, the simulated smoke's code is left out of the shaders, a sixth of the ray generation shader. `rendering/pathtracing/simulated_gas_elision` turns it off.
- Forward+: a view that needs normals for nothing but ambient occlusion rebuilds them from its depth, so no material runs a second time for them (`rendering/forward_clustered/ssao_normals_from_depth`, on).
- `rendering/streaming/geometry_pool_mb` at `0` takes a twenty-fourth of the video memory budget (it was a forty-eighth), so a large landscape keeps its detail.
- Path tracing: haze lit by the sun sends no shadow ray from points above everything that could shade them, with the same picture to the bit. `rendering/pathtracing/sun_clearance_map` turns it off.
- GrassField3D, VegetationField3D: a change of the trample map redraws the kept sun shadows of the plants and grass tiles near the texels that changed, and no longer those of every plant within the rect round all of them (the whole map, each frame, when walking beside water). New performance counter `plants_pressed_anew`.
- Path tracing: walking through planted ground costs the processor less. Places that plants give up in the kept list of traced objects are used again instead of the whole list being written anew, and only the plant jobs that changed are sent to the graphics card.
- Path tracer: whether the camera is under water is found once a frame, not by every pixel (`rendering/pathtracing/camera_medium_once`).
- Path tracer: indirect light under water ends in the radiance cache where caustics fall, too (`rendering/pathtracing/radiance_cache_under_caustics`). It is less noisy, and closer to a long reference.

### Improved
- A `TerrainMaterial3D` writes its shader once after its properties are set, not once for each. Loading or copying one took seconds: on a first start of a large valley, 49 s went to the copy that `GroundSurface3D` draws round the character.

## v0.1.2 (2026-12-29)

### Fixed
- Shader baker: an editor on a GPU without subgroup arithmetic, such as an Intel Mac's, still bakes the Mobile shaders that phones look for.
- `PhysXCloth3D`: cloths that get wet or burn share one shader per material and keep it, so a piece of cloth touching water no longer makes the game wait for its shader to compile again.
- `Viewport.VRS_TEXTURE` no longer crashes phones whose density map works with subsampled images only, such as the Galaxy A35 (Mali-G68). They draw at the full rate (#1210).
- Forward+ falls back to the Mobile renderer, with a warning, on iPhones and iPads with an A13 or older, which have no subgroup arithmetic. Its scene shader can't compile there.
- Intel Macs: the Mobile renderer no longer hangs the graphics card, and its shadows and ambient occlusion are right. MoltenVK's Metal heaps and argument buffers are off there. Set `MVK_CONFIG_USE_MTLHEAP=1` or `MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=1` to turn them back on.
- iPhone and iPad: the steady frame rate goes back up within seconds after a cut to a much lighter scene. It could wait up to a minute when the faster rate had failed several times before.
- A baked shader that a device can't use (an older GPU or system than it was baked for) is compiled on the device; what it draws was missing before (#1213).
- Metal: Forward+ drew nothing on Apple graphics chips without Metal 3 argument buffers (A13 and older, simulators, virtual Macs).
- MetalFX temporal upscaling got the jitter of the camera in the wrong unit, so it lost the detail that jitter brings, and could run before its motion vectors were written (#1212).
- Mobile: motion vectors of a new, teleported or reset object no longer start from its old place, and those of materials that move with `TIME` count that movement (#1216).
- The editor finds the export templates of its release after installing them; v0.1.1 needed the folder renamed.
- `PhysXWaterSurface3D` draws in the Compatibility renderer again: its shader asked for more textures than OpenGL allows and didn't link. It has its shore waves, foam and reflections there, and no wind waves, which need compute shaders (#1184).
- Compatibility: a material with more than five textures no longer shares texture units with the renderer's own on devices with 16 of them.
- `PhysXWaterSurface3D.sample_height()` no longer gives NaN before the first wave heights are read back, nor where compute shaders are missing (Compatibility, headless runs), where nothing floated.
- A loading screen that turns 3D off (`Viewport.disable_3d`) can now wait for the scene's shaders: they are compiled while it shows, including those that temporal anti-aliasing or upscaling, SSR, SSAO, SSIL and SDFGI need. They were only asked for at the first 3D frame, which then froze until they were ready (31 s once, for a large water shader).
- Ship harbour example: the sea giant has a body below the water, instead of hanging above it.
- SSAO and SSIL left the picture's last column or row unwritten at some sizes, 1920 and 3840 pixels wide among them: a black line at the right edge with SSAO, no indirect light there with SSIL.
- Texture streaming: rasterized materials tell the streamer again which detail they need. Since 24 December every streamed texture stayed at its coarsest allowed size (512 px of a 4K one), however close the camera was.
- Texture streaming in the Mobile renderer no longer needs subgroup arithmetic, which Apple chips up to the A13 don't have.
- PhysXFlow3D: `terrain_path` is read again, so smoke lies on a terrain without a collision shape.
- Compute shaders no longer hang the graphics card in a macOS virtual machine on an Intel Mac. Its virtual card gives Apple as its vendor, so it missed the memory barriers that Intel and AMD Macs get.
- `PhysXWaterWake3D`: the hull's foam starts at the bow; it used to start a tenth of the hull's length ahead of it.
- Spray and river sediment no longer log a texture format warning at every upload on phones. (#1191)

### Changed
- Path tracing: with DLSS Ray Reconstruction, half of the samples a frame light what their first bounce hits (`rendering/pathtracing/bounce_ray_rate`, now 0.5). 1.0 brings back the light of every sample. Without it, or with more than 4 samples a pixel, every sample still does.
- `examples/ship_harbour` shows every stop once behind its loading screen, so nothing is compiled on the way; the giant's hair is made once instead of on every lap.
- `examples/ship_harbour`: the bow foam follows the ship's own shape, the giant's hair streams in the breeze, and a smoke pot on the pier casts its shadow on the stone.
- `examples/ship_harbour`: the benchmark's results name every frame over 50 ms with what happened in it, and give the processor's time beside the graphics chip's.
- Mobile: the weather sky draws the air into a small table of directions, a few rows a frame, instead of marching it for every pixel (`rendering/environment/sky/mobile/quarter_res_table`), and keeps its clouds at half resolution (#1203).
- `WeatherMap3D` without a `sun_light` finds the sky's sun itself for the clouds' shadow in the air and their light, which it marched for every pixel before (#1203).
- Mobile: `SCALING_3D_MODE_FSR2` uses GSR 2 in place of bilinear scaling (#1216).
- Nsight guide: how to get the path tracer's shaders by name (`docs/NSIGHT.md`), and `tools/nsight.py` runs under `python -I`.
- Releases go by the Berlenga version: the log, the export templates and their folder, and the file properties. The editor adds the Godot version it is compatible with, "0.1.2 (Godot 4.8.dev)", and `--version` prints both. Addons, GDExtensions and `project.godot` keep the Godot version.
- Water: on phones the shore's depth and waves are smoothed once when the shore is baked, not at every pixel. (#1177)
- Phones: the sea is drawn with its short shader from the first frame, so the long general one is no longer compiled there. The breaking lips and the view under water are made from the same source. (#1190)
- `PhysXWaterSurface3D`: with several physics steps in a frame, the breaking lips are rebuilt once, on the last one, and no step waits for the one before. (#1191)

### Added
- Crowds: the far figures of an animated `MultiMesh` are drawn as lit cards of six triangles that keep their walk (`AnimatedImpostor`, `MultiMesh.impostor`, `impostor_pixels`, `impostor_fade`), on Forward+, Mobile and Compatibility. Chosen per crowd: `crowd_animation/impostor` in the import, or an `AnimatedImpostor` in the `MultiMesh`. They begin at `rendering/mesh_lod/lod_change/crowd_impostor_pixels`.
- `examples/ship_harbour` has a benchmark: one lap by itself, a results screen, and a Share button.
- `examples/ship_harbour_ios` is the Xcode project that Xcode Cloud turns into the iPhone demo app.
- Linux, Windows and Intel Mac editors bake shaders for iOS, macOS and visionOS exports (`shader_baker/enabled`), so an iPhone doesn't turn them into Metal source at its first launch. Metal libraries still need a Mac with Xcode's Metal toolchain (#1213).
- Sky shaders: `QUARTER_RES_TABLE` and `quarter_res_table()` (#1203).
- Mobile: temporal upscaling. `Viewport.SCALING_3D_MODE_GSR2` (Snapdragon GSR 2, on any GPU) and `SCALING_3D_MODE_METALFX_TEMPORAL` (Apple), with motion vectors for what moves by itself and with dynamic resolution (#1216).
- `RenderingServer.get_perf_feature_counters()` counts `temporal_upscales`, `object_motion_draws` and `object_motion_listed` (#1216).
- `docs/NSIGHT.md`: how to find out why a pass is slow with NVIDIA Nsight Graphics, and `tools/nsight.py`, which captures a view from the command line and prints what its shader threads wait for.
- `tools/nsight.py shaders`: writes which shaders and source lines an Nsight capture's threads were in and what they waited for, without Nsight's window. `capture` takes project settings with `--setting`.
- `physics/common/slow_frames_ticks_per_second`: the physics rate while frames are slow, 30 on phones, off elsewhere. (#1192)
- Omni and spot lights cast soft shadows through particle smoke on the Forward+ and Mobile renderers, and the smoke shades itself in them: `Light3D.smoke_shadow_enabled` with `rendering/lights_and_shadows/smoke_shadows/max_lamps`, off by default (#1211).

## v0.1.1 (2026-12-28)

### Changed
- Path tracing: a camera cut that builds many acceleration structures at once hands them to the GPU in up to eight submissions, so none comes near the time limit of Windows (`rendering/rendering_device/acceleration_structure/submission_scratch_size_mb`).
- Animation: finds the current key of evenly spaced (imported, baked) tracks directly instead of searching the whole track.
- Snow: the avalanche release check skips cells where no new snow or weak layer lies, so bare ground costs almost nothing.
- WorkerThreadPool: low priority tasks (plant tiles, cloud shadow maps, terrain maps) may use up to half of the threads while those have nothing else to do, instead of 30% at all times (threading/worker_pool/low_priority_idle_thread_ratio). Split-up ones hand the thread back when a frame's task waits.
- Mesh clusters are tested in one compute dispatch for all views of a pass, and only for the MultiMesh instances that are in it (`rendering/gpu_driven/cluster_culling_batched`, on). A forest around the camera no longer has the clusters of the trees out of view tested. The picture is the same.
- macOS: Berlenga.app has its own app id, `dev.berlenga.editor`, so macOS no longer takes it for Godot. Settings and projects are untouched. macOS may ask again which app opens project files.
- Linux: windows report themselves as Berlenga (X11 class `Berlenga`, Wayland app id `dev.berlenga.Editor`). A launcher or window rule you made for `Godot` needs the new name.
- Help > Community opens Berlenga's discussions on GitHub. The Forum entry, which opened Godot's forum, is gone.
- Send Docs Feedback and the "contribute a description" links in the class reference now lead to Berlenga's issues.
- Report a Bug, Suggest a Feature and the editor's crash message now lead to Berlenga's issues, and a C++ source line in the Output panel or the debugger opens in Berlenga's source.
- Dialogs, tooltips, file types and command-line messages say Berlenga where they mean this engine. Godot stays where it is meant: credits, licence, its documentation, project versions and file formats.
- Path tracing: the code that walks through blended surfaces is left out while a scene has none, over a quarter of the ray generation shader. `rendering/pathtracing/blended_layer_elision` turns it off.
- Path tracing: with rendering/pathtracing/bounce_light_selection on, the one light ray of a bounce is traced from one place in the shader whether it goes to the light or to the sky, so pixels that chose differently no longer wait for two traces. Still off by default.
- Less video memory for culled plants, water caustics and terrain bakes; instance buffers a busy frame needed go back afterwards.
- Path tracing: less processor time a frame for plants traced through tetrahedral cages. Their levels of detail are read in order instead of looked up one by one, and a kind of plant that comes into range is added to the cage tables, which were written whole each time.
- Path tracing: the budgets of moving plants are worked out from the plants that can be captured this frame instead of from every plant in the scene, with the same result.
- Path tracing: in a field of swaying plants only the plants nearest to the camera are reshaped leaf by leaf; the rest of their group follows tetrahedral cages. Before, a whole group was reshaped when one of its plants was near, too much for a frame. A plant eases from one to the other over 0.3 s. New setting `rendering/pathtracing/vertex_capture_triangle_budget`.
- Path tracing: finding the plants whose cages are captured looks only at the instances that can have one, and on the worker threads
- `PhysXVehicle3D` gives its meshes the mud shader only where there is ground or thrown mud to dirty them: on streets it no longer stalls to compile one as it starts (#1035)
- `RockField3D` keeps at most 16 MB of the cliff kit's blocks where the world cache can give back the others. `get_kit_stats()` tells what is held (`kept_mb`).
- Cloth that a script shreds with `PhysXCloth3D.tear()` costs about a tenth as much for its cuts: the folds are worked out once a step and the cloth is drawn once a tick, however many rips run (#1034)
- `PhysXCloth3D` writes its drawn mesh once a frame, after the last physics step, instead of after every step. Motion and picture are the same (#926).
- `PhysXCloth3D` that touches the scene with an edge or a corner costs about half as much on the CPU: runs of 16 vertices with no collider near their path are skipped, as the whole cloth already was. The motion is the same, vertex for vertex (#902).
- `PhysXCloth3D` on the processor: phones take a cloth's step in when the next begins instead of waiting for it, so the main thread spends about a third less on a tick with cloths (`physics/physx_3d/cloth/one_step_late`, off on desktop). The cloth is drawn where its anchor has gone since. The wind's eddies are worked out on the worker too, with the same motion. (#1165)
- WeatherMap3D: the clouds' shadow maps and light grid take about 45% less processor time, with the same values: each cloud is worked out once a round instead of at every sample.
- Path tracing: cached cluster LOD levels built from streamed pages coarsen when the page pool is full.
- Path tracing: static copies of compressed meshes trace levels built from streamed pages too.
- Path tracing: cached cluster LOD levels take the cluster acceleration structure path only while `rendering/pathtracing/cluster_acceleration_structures` is on, and dropping a plain level keeps its cluster state.
- Mobile renderer: meshes waiting for their clusters or their detail files no longer hold hundreds of megabytes of copies while a scene loads or grows; they are read back from graphics memory when their turn comes.
- Plants drawn by MultiMesh write their motion vectors in the color pass, for the ones that show, so the depth prepass works out their wind once instead of twice (`rendering/gpu_driven/color_pass_motion_vectors`).
- Render thread: runs everything queued for it in one go instead of taking a lock around each call, and is no longer woken for every moved object, bone, light parameter or material parameter.
- Render thread: calls that only set state (draw commands, instances, lights, cameras, particles, shader globals) no longer wake it one by one.
- Skeleton3D: sends all its bones to the renderer in one call, and no longer keeps a second set of global poses unless `set_bone_global_pose_override()` is used.
- The compute rasterizer also draws trees whose finest level has over 65,536 triangles: 95% of a meadow's shadow triangles instead of 85%. (#1004)
- Animated crowds write a figure's bones only when it shows: once it has moved more than a quarter of a pixel in some view since its last pose, and at most every fourth frame while neither it nor its shadow can be seen. Set `rendering/mesh_lod/lod_change/crowd_pose_threshold_pixels` (0 poses every figure every frame); `RenderingServer.multimesh_get_animation_posed_count()` tells how many were written.
- Forward+: water and refracting glass that the opaque scene hides whole are no longer drawn. The two refraction layers draw such a surface up to five times a view, and water behind a hill paid its waves per vertex each time. Tested on the GPU against the same frame's depth (`rendering/transparency/cull_hidden_refraction`, on). `BERLENGA_HIDDEN_DRAWS_STATS=60` logs how many draws and triangles were left out.
- The curling lips of `PhysXWaterSurface3D`'s shore waves hold up close: torn foam that streams with the thrown water, ridges and a ragged edge (#1040)
- `rendering/streaming/raster_pixel_error` defaults to 0.25, the error the cluster LOD allows without streaming, and is divided by the instance's `lod_bias`.
- Path tracing: swaying plants and other refitted geometry can get acceleration structures built for tracing speed (`rendering/pathtracing/dynamic_blas_fast_trace`, off: no faster in the traced meadow on a 4090).
- Path tracing: the points on glowing surfaces that light rays go to are drawn once a frame before the trace, not again at every hit. Same light, less work for each hit; `rendering/pathtracing/emissive_light_pool`, on (#749).
- Path tracing: a glowing surface's triangles are picked by the light they send. Meshes with uneven triangles, such as light strips joined into one, were noisy and could come out too dark (#749).
- Materials no longer read weather, snow and mud maps with nothing on them: a dry summer scene stops paying for rain, frost, salt and snow at every pixel and path traced hit (`rendering/shading/skip_empty_effect_maps`).
- Levels of detail without a triangle that shows (a tree's far twigs) are left out before they are culled and drawn, on Forward+ and Mobile: 38% of the meshlet copies in a meadow's sun shadow maps (#1044).
- Export: the shader baker (`shader_baker/enabled`) is on by default, so a device's first launch doesn't compile the shaders. The export warns when nothing could be baked (a `--headless` editor, or a rendering driver this machine can't make shaders for) and when the editor runs another renderer than the target's.
- `LeafFall3D` steps its leaves on every core and uploads them once a drawn frame, only as many as there are, instead of one by one on the main thread and once per physics step. The leaves fall exactly as before.
- Sun shadows: `rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame` is on by default; the far cascades redraw every other frame while the sun and camera hold still (shadow pass 4.91 -> 4.53 ms on an RTX 4090 meadow, no visible change).
- Sun shadows: with `rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame`, the far cascades take turns, one on even frames and the next on odd ones, instead of all being drawn on even frames. The work is the same and the frame time no longer swings from one frame to the next.
- PhysXFlow3D no longer writes a NanoVDB copy of its fields unless something reads the gas on the CPU: 25 to 38 MB less GPU memory for a small grid and a seventh less memory traffic a step.
- The sun's and the sky's shadow maps through gas are kept until the gas steps again, not made every frame.
- Gas that neither glows nor takes the sun through Flow's own colours no longer computes Flow's self-shadow, which nothing read. Path traced gas never does.
- Gas over terrain costs less: the emitter pass tests only the boxes near each group of voxels, with the same result.
- `PhysXParticleFluid3D` and `PhysXGranular3D` bind 12 storage buffers instead of 15 in their compute solver, so they run on more phones. The motion is the same (#938).
- Android exports with a 32-bit architecture ticked warn when the project uses PhysX, which has no 32-bit build (#938).
- Foam on the sea and on rivers costs about a third as much to draw, with the same look. (#1100)
- `PhysXSkinnedCloth3D` binds 3 storage buffers instead of 18, below the 4 Vulkan promises, so worn cloth is simulated on every Vulkan phone. The motion is the same (#904).
- Precheck: the material switches smoke builds the shader of every switch, not only of the drawn materials, and compiles each one's Compatibility motion vector stages.
- Gorse, broom and calligonum draw their spines, pods and petals with fewer faces from a few metres away, with the same cover: a full-grown gorse in pod 7.5 m away has 0.38 million triangles, not 1.46.
- Vulkan: resources over 2 MB have memory of their own and smaller ones share blocks by size, so video memory no longer climbs from view to view in a large streamed world.
- The default of `debug/settings/profiler/max_timestamp_query_elements` is now 1024 (was 256), room for the extra names in scenes with many water bodies.
- Grass blades: what a blade's colour needs (the colour field, grazing, mowing, flood, snow, wetness, frost and salt) is worked out once per blade each frame instead of in every vertex, on Forward+ and Mobile (`GrassField3D.blade_pose_state`, on by default). The state takes 128 bytes a blade instead of 96.
- GrassField3D and VegetationField3D: grass bent by a current reads the water up to eight times less often where the ground is dry.
- Path tracing: a hit on a grass blade reads what the blade's capture worked out once, instead of every ground map again. Its hit shaders are 37% (camera) and 42% (bounces) smaller.
- Shaders: `RT_KEEP_0` to `RT_KEEP_2` keep 48 bytes of `vertex()`'s results per MultiMesh copy for its path traced hits.
- Path traced grass: while the camera moves, a resting tile keeps its triangles until its view error reaches the limit. The band the blades thin over used to change every tile every few steps; about a quarter of the tiles are now rebuilt.
- GrassField3D builds its near and far tiles of blades on workers and puts each in place four updates later (later still when the workers are behind), its old tile drawn until then, so walking through grass no longer holds the frame up.
- GrassField3D's far tiles look their stones up as the near tiles do, without a hashed search per blade.
- Grass and plants bent by a steady river current cost less processor time: the bend map goes to the graphics card only when it changes, and blades that spring back come to rest instead of moving by ever less.
- `BERLENGA_FRAME_CPU_STATS` prints a `FRAME_CPU_NODES` line: the 24 costliest nodes in process and physics steps, by name.
- `Landscape3D`: what the picture asked of the ground's pages (their counts, ranking and coarser pages) is worked out on the worker thread that already searches for them, not in the landscape's step on the main thread. The same pages come out.
- Ground whose page is not in the cache reads the next coarser page before it falls back to the full material, and that page is asked for first (`rendering/terrain/virtual_texture/next_coarser`, on).
- `Landscape3D` with PhysX: the ground's collision no longer keeps a second copy of its heights beside PhysX's own.
- GroundSurface3D: the field of prints read back from the GPU is no longer copied whole on each arrival.
- Raster ground on cliffs runs the full material on fewer pixels: a face hidden from its side's page by a ledge reads the page from above, and height contours no longer miss their page.
- Path tracing: a hit on the ground around the camera (GroundSurface3D with TerrainMaterial3D) no longer works out the cliff relief's displacement and normal that the traced surface already has.
- TerrainMaterial3D: the ledge shadow on cliffs (`cliff_self_shadow`) is baked into the ground's pages and follows the sun, instead of being marched for every pixel.
- `GroundSurface3D`: less processor time a frame for the ground round the player. Which square metres are steep enough for ledges is found again only when the ground, the patch's place or the relief changes, and nothing is worked out while the patch is hidden far from the camera.
- The ground follows the geometry quality level like every mesh: `rendering/mesh_lod/lod_change/quality_scale` now scales `Landscape3D.lod_error` too, so Low and Medium draw a lighter ground. High and Ultra keep theirs.
- Forward+: with ambient occlusion, screen-space reflections or GI on, the depth pass that writes normals draws the ground from its baked pages too, not with the full blend for every pixel. Any material set with `RenderingServer.instance_geometry_set_color_material()` and no pick material does the same.
- Mobile: ground pages take five compressed atlases instead of eight, in ASTC and EAC on phones without BC formats, and the cache is sized for phones (12, 14, 16 and 20 pages a side by quality level).
- Landscape3D: the ground's page cache holds 900 pages instead of 576 by default (`rendering/terrain/virtual_texture/cache_pages` 30, about 240 MB more video memory; 16, 22, 30 and 36 by quality level), sized from what a 1080p mountain view asks for.
- Ground seen at grazing angles, at the edge of a steep face and across folds reads the baked pages instead of running the full layer blend.
- Path tracing: ground seen in a mirror or through water asks for its own pages, so it is as sharp as ground seen directly.
- Landscape3D's virtual texture keeps the height range under each page until the ground changes, instead of reading the heights again every frame.
- Landscape3D: ground whose pages are all held is drawn with a smaller shader, without the per-pixel layer blend (`rendering/terrain/virtual_texture/page_shader`).
- `Landscape3D`: the search for the ground pages a view needs and the count of the page requests read back from the picture run on a worker thread, and a still camera's search is kept. The landscape's step on the main thread takes about a third of the time at 2560x1440.
- TerrainMaterial3D compiles `ground_deform_patch` in: ruts, prints and mud leave every ground shader but the patch's own, a fifth to a quarter of the path tracer's ground hit shader. No picture change.
- Path tracing: rays past a diffuse bounce use a hit shader of their own where a material reads `RAY_IS_DIFFUSE` (`rendering/pathtracing/diffuse_hit_groups`, on). TerrainMaterial3D leaves its overlays' fine noise, normals and glints out there and keeps their means; mirrors keep everything.
- Terrain: the ground `GroundSurface3D` draws round a character uses its fine triangles only on the square metres with prints, water, wind ripples, open drying cracks or rock ledges, and large ones where the ground is even and bare: 168,000 triangles instead of 1,083,000 on rolling ground. Settings `ground/patch/fine_triangles_where_marked` and `ground/patch/large_triangles_where_even` (on).
- Terrain: the ground `GroundSurface3D` draws round a character reads the virtual texture's pages wherever nothing has marked it, and the path tracer's camera rays shade it with the small ground shader. Setting `rendering/terrain/virtual_texture/patch_pages` (on).
- Terrain: in raster, that ground is drawn with two shaders, the small page shader where nothing has marked it and the full material on prints, ruts and water. Setting `rendering/terrain/virtual_texture/patch_page_shader` (off: slower on the RTX 4090 it was timed on).
- Ground tiles with some pixels no page serves draw only those pixels with the full ground shader, and the rest with the small one (`rendering/terrain/virtual_texture/page_shader_split`).
- Ground and snow prints take video memory for standing water, liquid mud and kept tiles only once there are any.
- Ground: the soil refresh every two seconds and the water it reads twice a second are spread over many physics steps instead of one long step each.
- Ground effects (snow, prints, weather, crops, stones and others) are compiled out of the draws none of them reaches (`rendering/shading/region_gates`).
- TerrainMaterial3D: the ledge shadow on cliffs (`cliff_self_shadow`) stops marching once the ray is in full shadow or clear of the relief, and works out only the relief a step needs, about 45% less noise per pixel for the same shadow. Salt bloom, snow, the soil round stones, wet sand, far stones and far ground cover cost no noise where there are none.
- Walking on ground that takes prints costs less where the ground's patch moves along (`GroundSurface3D`): heights ahead are read on a worker thread, what is known already is moved in place, and the water over the new strip is asked over half a second.
- Terrain: the loose stones TerrainMaterial3D draws on scree (`rock_detail_enabled`) take about half the time, with the same picture.
- `PhysXSkinnedCloth3D` and `PhysXHair3D`: all the cloth and hair in a scene is simulated side by side on the GPU, with far fewer waits, and hair is sorted in about a seventh of the passes. Hair resting on a cloth follows it without a frame's delay.
- `PhysXHair3D` sends one ribbon a strand to the rasterizer instead of two, one of which drew nothing: half the vertices and triangles in every pass, the same picture. The path tracer keeps both (#1051)
- `PhysXHair3D` binds 15 storage buffers instead of 24, so strand hair keeps running on phones that allow 16 to 24 a shader stage. The strands are the same (#906).
- Path tracing: light on thin haze traces its shadow ray only as often as its share of the picture asks, with the average image exact. `rendering/pathtracing/haze_ray_by_share` turns it off.
- A particle height field that updates every frame (rain that stops on roofs and cars) keeps what stands still and draws only what moves over it. Same collision; `rendering/particles/cache_heightfield_colliders`, on (#745).
- Path tracing: a hit works out where its point was last frame once and shares it (motion vector, light reuse, Ray Reconstruction guides), in place of up to four times, so hit shaders are up to a fifth shorter. `rendering/pathtracing/hit_motion_once` turns it off.
- Path tracing: a material that can't be hair no longer carries the fibre scattering in its hit shader.
- Path tracing with `rendering/pathtracing/mesh_lod`: trees placed one per `MeshInstance3D` (under `HLOD3D`, `WorldPartition3D` or anywhere) now trace their far micromap planes in place of their parts once both pass the 4 px screen test, as trees under MultiMesh records already did. `RenderGeometryInstance::set_assembly_owner_mesh()` is new.
- `HLOD3D` and `WorldPartition3D` give the plants they place a motion bound (`GeometryInstance3D.vertex_motion_bound`) at runtime, from the weather's wind, as `VegetationField3D` does for its cells. Meshes drawn only with built-in materials get a bound of 0.
- HLOD bench: `--weather-wind=U`, `--pt-wait-max=S`; with `--pt` each shot waits for the path tracer, and RESULT lines add `primitives`.
- Vegetation: the pictures that stand in for far plants (`PlantGenerator.add_impostors()`, far bamboo and the larger shrubs) are block compressed, BC7 or ASTC 4x4, a quarter of their memory.
- Path tracing: a field of swaying plants of which only the nearest are reshaped leaf by leaf no longer enters its plants into the ray tracing structure again every frame, only when others come near. Less work for the processor, the same picture.
- Path tracing: copies of plants bent through tet cages stay on the GPU between frames, and only the ones that change are sent again (`rendering/pathtracing/persistent_instances`)
- The casters of omni (cube) and spot light shadows are looked for on all cores, a light a job, instead of one light after another on the render thread.
- Lamps' shadows draw each mesh no finer than a texel of their own shadow map shows, as directional shadows already did. It also holds where the camera draws full meshes (mesh LOD threshold 0), for lamps and directional lights (`rendering/mesh_lod/lod_change/shadow_texel_lod`).
- Plants drop their distant leaves from the draw as soon as the wind shader has shrunk them away, on by default (`rendering/mesh_lod/lod_change/shader_dropped_triangles`).
- Falling leaves: choosing which leaf to give up when the budget is full no longer goes over every leaf, which was most of their cost in a strong wind.
- `LeafFall3D`: leaves in the air are stepped four at a time (SSE or NEON), about half the cost, and fall as before (#917).
- `WeatherMap3D`: a wind lookup (`get_wind_at()`) costs about half: gusts and eddies are summed four numbers at a time (#917).
- Path tracing: shadow rays test a custom leaf shader's cut-out by its albedo texture alone when the shader says that is all it does (`rt_opacity_albedo`), instead of running its whole material. `rendering/pathtracing/albedo_opacity_any_hit`, on by default.
- `LeafFall3D`: the ground and the water under each leaf are looked up on the worker threads, as is the list of leaves drawn. The leaves are the same to the bit (#917).
- `TerrainDataMap3D`: its water heights are read on the worker threads when many are asked for at once (#917).
- Vegetation: the baked leaf and moss textures of plants are block compressed (BC7, BC5 and BC1; ASTC, EAC and ETC2 on phones) and kept once each, a seventh of their video memory.
- Textures compressed at run time (scans, plant bakes) are encoded to BC7 by bc7f, 5 to 60 times faster than before at about the same quality, in exported games for computers too.
- Vegetation: the path tracer's stand-ins for far plants are no longer baked where nothing can path trace (Mobile, Compatibility, cards without ray tracing), which nearly halves the first launch's plant growing there.
- ASTC compression at run time uses every core, and plants' baked pictures its quickest search: a ninth of the time on a phone build's first launch.
- `LeafFall3D` and `SeedDown3D` move their leaves and seeds once a frame, over all its physics steps, instead of in each one. Falling, drifting and landing are the same; at 30 frames a second it costs about a third less (#941).
- Generated trees and shrubs: their far meshes, near leaves and buds carry shadow-only detail levels, so sun shadows draw them only as finely as the shadow map can hold. The plant cache is rebuilt once.
- Precheck: a failed SPIR-V validation prints each distinct validator message once, with how many modules it hits and which variants.
- Path tracing: MultiMeshes that move as a whole (a train, a street sliding past) are placed on the worker threads, as is the test for tiny far geometry, and long lists of changed records are no longer sorted by comparing.
- `PhysXHair3D` looks its skin's bones up once instead of each frame, and takes one pose where body and binding share a skin.
- Path tracing with Ray Reconstruction: the motion of what a mirror reflects is worked out after the pixel's paths, not in every hit shader. Hit shaders are 11% smaller and read memory 25% less. `rendering/pathtracing/reflection_motion_after_paths` (off, needs a restart) turns it on.
- Path tracing: waterfalls' mist takes less processor time. The path tracer's copy of the mists is made from the values the worker thread already packed.
- `VegetationMist3D` holds less video memory under cliffs, and gives it back when the camera jumps away.
- Mobile: adaptive variable rate shading is on by default where the device has a shading rate attachment (`rendering/vrs/mode.mobile`; a project's own `rendering/vrs/mode` still counts for Mobile), and water, glass and other materials that read the screen follow it (#1106).
- Dynamic resolution on Mobile says once in the log which feature keeps it at full size, and the thermal steps say when dynamic resolution is off, as steps 1 and 2 then do nothing.
- Mobile: terrain and other materials that check `IN_DEPTH_ONLY_PASS` skip their colour work in shadow maps and the depth prepass, as on Forward+.
- Depth of field (box and hexagon): a small blur takes one sample a texel instead of always the quality's most, and pixels in focus stop at once when only the far blur is on. Less than half the shader work at usual blur sizes, on every renderer.
- Dynamic resolution on Mobile now works with MSAA, FXAA, glow, SDFGI, and shaders that read the screen or depth texture (water, glass), so phone heat scaling lowers the resolution in those scenes too. Glow keeps its size on screen while the scale moves.
- Mobile in VR culls large MultiMeshes per instance, with per-instance detail levels and visibility ranges, as single views do.
- Dynamic resolution on Mobile now works with SMAA, depth of field and VR. In VR it goes through FSR 1 or GSR 1, or, with no upscaler, draws each view in a part of the headset's image and has the headset show that part (OpenXR and the native mobile interface). A headset's own shading rates (`Viewport.VRS_XR`) still hold the full size.
- Plants and grass on the Mobile renderer: wind, snow and burn are worked out once per plant or blade each frame instead of in every vertex, and grass blades too far or too thin to show are left out before they are drawn (`rendering/gpu_driven/instance_state`, on by default). Phones that allow fewer than 12 storage buffers per shader stage draw as before.
- Mobile: a sun's second shadow cascade is drawn on every other frame and the far ones on every fourth, as on Forward+, while what moves about is still drawn into them on every frame (`directional_shadow/kept_cascades_draw_movers`, `swaying_casters_kept_from`, `far_cascades_kept_frames`).
- Forward+ and Mobile: moving casters whose shadow nobody sees are no longer drawn into the kept cascades.
- Mobile: a `MultiMesh` of fewer than 64 instances is culled and given its level of detail per instance when it is heavy enough (`rendering/gpu_driven/multimesh_culling_min_triangles`), as on Forward+.
- Mobile: a world's surfaces build pipelines only for the color formats its own views draw with. The animated boot splash and small helper viewports made every surface build them again in their formats, about half of the pipeline work before a game's first frame.
- An export with baked shaders warns when the device has to compile some itself, for example because the list from `--record-shaders` is older than the engine.
- Mobile renderer: grass thins in the shadow maps and meshes use their shadow-only levels, as in Forward+; the sun's cascades share render passes.
- Mobile: a sun's shadow leaves out what only shades ground the camera does not see, down to single instances of a `MultiMesh`, as Forward+ does (`rendering/gpu_driven/shadow_receiver_mask`). The picture is the same.
- Mobile: the far parts of a sun's shadow stay for a second frame with a camera that moves faster than 0.25 m a frame too.
- Mobile renderer: in dense woods the shadow maps leave out unseen parts of plants too; before, the camera's own could take all the room (`rendering/gpu_driven/part_culling`).
- Mobile renderer: parts of plants whose shadow cannot fall on anything the camera sees are left out of shadow maps one by one (`rendering/gpu_driven/part_culling`).
- Mobile renderer: material bakes, collider height maps and SDFGI's voxels share one instance buffer a frame. A virtual textured ground held about 450 MB of video memory in copies of it from its first frame on.
- SSAO: about half the shader work for the same picture (visibility bitmask mode, the default), and on Mobile a quarter of the normals rebuilt from depth. It was the costliest pass on mid-range phones.
- Mobile renderer: parts of plants outside the picture, such as the twigs of a tall bamboo close by, are left out of every MultiMesh at the view's edge, also with MSAA and where occlusion culling rests (`rendering/gpu_driven/part_culling`).
- The motion vector pass draws an unchanged MultiMesh with a pipeline that holds one vertex call, not a per-vertex test and a second call behind it (`rendering/gpu_driven/motion_specialization`, on by default).
- Meshes and MultiMeshes that only moved are updated on all cores (bounds, transforms, lights to redraw); only their places in the culling tree change on one thread.
- MultiMeshes whose records move every frame (falling leaves): the box round them is worked out about four times as fast.
- Path tracing: `rendering/pathtracing/multimesh_cache_cpu_transforms` is on by default; MultiMesh transforms reach the path tracer from a CPU mirror instead of a first-use GPU readback (worst frame 201 -> 192 ms on an RTX 4090 meadow, peak RAM and video memory no higher, no visible change).
- Forward+ culls a MultiMesh of fewer than 64 instances per instance on the GPU too when it would draw many triangles (`rendering/gpu_driven/multimesh_culling_min_triangles`, 4096), with level of detail and occlusion per instance: groves and other heavy plants placed in small cells no longer draw every instance at the cell's nearest level of detail (#698).
- Forward+: the GPU culling of MultiMeshes keeps its per-frame tables between frames instead of allocating them entry by entry.
- MultiMeshes drawn at several levels of detail send all of them in one indirect call instead of one each, from one index buffer, which saves processor time in scenes with many plants (`rendering/gpu_driven/multimesh_joined_draws`, on; Vulkan).
- Needle trees take far less video memory for their detail levels and draw about half the triangles at middle distance: thin side shoots are left to the needles around them once they are under half a pixel (#895).
- Waters, rain, bubbles, pollen, grass and terrain find the scene's lights and waters in node groups instead of searching every node of the scene again and again: no long frames from it in large scenes.
- Hidden instances and mesh clusters are tested against a finer level of the depth pyramid, so fewer of them are drawn (`rendering/gpu_driven/occlusion_footprint_texels`, 8).
- Water: the wave transform of the sea and of boat wakes works eight points at a time in registers, a fifth of the arithmetic and of the memory trips; the same waves (#1147)
- Trees: every tree and shrub shares one lichen map, instead of one for each generator.
- Path tracing: the camera program holds the shadow rays of light scattered in gas, haze and water once instead of twelve times, with the same picture.
- Water: all rivers, lakes and seas under one sky share one baked picture of it, where each baked and read back its own in the same frame.
- Rendering: moving many objects at once takes less CPU time. A frame's moved objects are matched with lights, probes and decals in one pass over several threads, and only the matches that changed are written.
- Each part of an instanced plant is also tested on its own in the shadow maps: against the shadow view, and against where the camera sees anything its shadow can fall on (`rendering/gpu_driven/part_culling_shadows`, on).
- Each part of an instanced plant, such as a shrub's leafy shoot, is tested on its own against the view and what hides it, instead of being drawn with any plant that shows (`rendering/gpu_driven/part_culling`, on).
- Rain, drips, falling snow and blowing snow cost what falls: with none in the air they simulate, draw and rebuild for ray tracing one hidden particle each, not their full amount (370,000 at the defaults).
- Path tracing writes the ray tracing records of every `MultiMesh` in one GPU dispatch instead of one for each, and keeps the bindings of merged ones between frames: less CPU time a frame in plant fields. Pictures are the same.
- Path tracing plans vertex captures faster in scenes with many instances.
- Path tracing: pipelines built at start-up are linked with their materials right away, and recorded ones follow the settings and GPU in use now.
- Raster water and glass that refract what is behind them are shaded once instead of twice; only pixels that see a second sheet of water or glass are shaded again (forward renderer, without MSAA).
- Path tracing: on by default: `rendering/pathtracing/tiny_far_cull`, `ser_termination_hint` (5% less frame time in a dense meadow), and `opacity_micromap_2state_sky_visibility`.
- Water: breaking lips and live water run on the GPU by default (`physics/physx_3d/water/breakers_gpu`, `live_water_gpu`).
- Mobile renderer: cached sun and lamp shadows are on by default (`rendering/lights_and_shadows/mobile/cached_shadows`).
- Sky: a grazing cloud path takes at most twice `cloud_steps` steps (`cloud_steps_grazing_max` 2, was 3).
- Path tracing: mesh instances whose shape their shader makes (terrain and ground pieces) keep their acceleration structure instances from frame to frame while that shape does not change. They were written again every frame.
- Path tracing persistent instances (`rendering/pathtracing/persistent_instances`): a MultiMesh whose copies the GPU record pass writes (`rendering/pathtracing/gpu_tlas_records`) now keeps its slot, its record jobs and its geometry rows across frames, instead of being gathered, expanded and uploaded again every frame. Images are unchanged.
- `BERLENGA_TLAS_CPU_STATS` adds an `RT_TLAS_MM_REFUSE` line: why each listed MultiMesh didn't keep a slot.
- The Precheck's grass launch gates the per-frame TLAS fill work (`tools/tlas_cpu_gate.py`, budget in `tools/tlas_cpu_budget.json`). It fails when steady-state rows rebuilt, instances written or MultiMeshes not kept per frame grow.
- Path tracing: with `rendering/pathtracing/mesh_lod` on, mesh instances with levels of detail keep their acceleration structure instances from frame to frame until the camera has moved far enough for a level to change. They were written again every frame.
- Path tracing persistent instances: mesh parts under MultiMesh records (`Mesh.parts`) keep their slots while they rest, instead of being gathered and written every frame. Images are unchanged.
- Path tracing persistent instances: an edited mesh, a tet cage or micromap that lands and a shader that finishes compiling no longer make every slot be written again, only those tracing that mesh. Images are unchanged.
- Path tracing: MultiMeshes of one tet-caged mesh share its geometry rows.
- Path tracing persistent instances (`rendering/pathtracing/persistent_instances`): rested stand-ins and animated tet cage copies (`rendering/pathtracing/tet_cages`) now keep their slots too. A cage copy's level and off-view state are patched as it is queued each frame, so its rows are not rebuilt. Images are unchanged.
- `BERLENGA_PERSISTENT_VALIDATE=1` (development): every slot that would be kept is written again and compared with what it held. Each difference is printed as an `RT_PERSISTENT_MISMATCH` line.
- The Precheck's TLAS fill budget is lowered to match (`tools/tlas_cpu_budget.json`).
- Path tracing: a captured merged MultiMesh now rebakes with one buffer copy from its capture instead of a compute dispatch with its own descriptor set. `BERLENGA_TLAS_CPU_STATS` adds an `RT_TLAS_MERGE` line (merged BLAS calls, rebakes, dispatches and copies, and their cost).
- Path tracing persistent instances: merged and captured MultiMeshes keep their slots too. Their merged BLAS is still baked every frame, and the slot's entry is patched when it changes. Images are unchanged.
- The phone test on real phones builds the engine with PhysX, Blast and Flow, and can play several bench scenes in one test (`phone_physx+phone_cloth`).
- Compute shaders of liquids, sand, strand hair and skinned cloth compile on worker threads while their scene loads, are cached on disk and baked into exports; a scene with them wakes without a freeze (#1008)
- Flow keeps its pipelines after the last fire or smoke node is freed, so a scene that comes back does not build them again (#1008)
- Hair cards are baked on a worker thread and kept for a groom that is loaded again (#1008)
- `SoftBody3D` on the processor solves on worker threads during the rigid step and looks up nearby shapes once per body (#1008)
- Path tracing: the sun's photons that look for water no longer run the material of the dry ground and plants they meet.
- Ground, ripples and falling leaves cost less in each physics step: a ground readback unpacks only the tiles that changed, the ripple map is uploaded once a drawn frame, and vegetation fields are found without searching the scene.
- Wind ripple steps run on a worker thread by default (`ground/ripples/step_mode`).
- Android exports with a 32-bit architecture ticked name the scenes that hold PhysX nodes, which are missing there. They were only warned about when PhysX was the project's physics engine (#944).
- `PhysXCloth3D` solves on worker threads when on the CPU, and skips its collision queries when nothing is near. The motion is the same; several cloths cost about half.
- The pipeline cache keeps one file per shader instead of one per engine build. Builds share the files of unchanged shaders, less of it stays in memory, and once it reaches rendering/rendering_device/pipeline_cache/max_size_mb the shaders unused for the longest make room. On phones the limit is 128 MB (max_size_mb.mobile).
- World cache: cached pieces are packed and unpacked as streams, so storing or loading a scene's plants no longer holds one or two more whole copies of them in memory.
- The sun's shadow maps draw MultiMeshes split into clusters in the compute pass too (#932).
- Plants: ray cards and far ray planes bake 2048 textures compressed to BC7 where the build can encode them, at the memory of the old 1024 RGBA8 ones, so far crowns stay sharp to about twice the distance. `PlantGenerator.add_ray_cards` atlas_size 0 picks the size.
- Trees and shrubs without bones declare that only their leaves flutter, and a mesh that declares its motion no longer gives each of its clusters a third of its size as room, so more of what is hidden is left out.
- The sun's shadow maps draw swaying plants' small triangles in a compute pass, which fills the GPU where the vertex stage could not. On by default on desktop GPUs with Vulkan (`rendering/gpu_driven/shadow_compute_raster`); larger triangles and cut-out materials stay with the hardware.
- Path tracing: a hit on a plant that follows its cage reads how far the wind sets its leaves fluttering, stored once a plant beside its motion, instead of working out the whole wind. All its leaves now twist by the plant's own wind, as in raster.
- Path tracing: a hit on a wind-moved plant no longer works out its wind, trampling and snow again. Its hit shaders are 29% (camera) and 47% (bounces) smaller, and there is no second copy of each captured plant's vertices.
- Shaders: `IN_SHAPED_HIT` is true at a path traced hit on a surface that `vertex()` already moved, and `render_mode rt_vertex_hit_no_inputs` leaves `vertex()`'s inputs out of its captures.
- Plants: leaves lose the rows across a blade that its bend doesn't need from a few metres on, and long bent blades no longer grow wider than they are far away.
- Plants: distant leaves draw as one triangle each (same area and length) once the difference is under a pixel, and bamboo stems get distance levels. They drew at full detail at any distance before
- Each leaf, petal and seed of a generated plant gets simpler with distance by its own error, not when the plant's worst one allows it.
- A large MultiMesh the camera stands in uses the eight levels of detail that save the most triangles, not the first eight, so its far copies are no longer drawn too finely. Forward+, Mobile and the sun's shadow cascades.
- Generated plants no longer store the triangles without area at the pointed ends of their leaves and petals: a sixth of the triangles of the full meshes.
- `RenderingServer.mesh_set_lod_aabb()`: the box a MultiMesh copy's level of detail is measured to. Generated plants set it to their full form, so shapes that only far levels use no longer make a plant count as nearer, nor the far shell stand too high.
- Plants: `PlantGenerator` distance levels keep each piece's cover. Stems drop rings within the level's error and go from five sides to three once the error reaches half their radius, widened to the same mean width; flowers, heads and other pieces use NVIDIA's feature-preserving edge contraction (ommlod, from the RTX Mega Geometry forest demo) or the importer's simplification, whichever keeps their area with fewer triangles. Stems no longer thin out and vanish at distance.
- `PlantGenerator`'s plants use one shader for textured and plain leaves, with a `textured` switch in the material, so a path tracer has fewer different shaders to sort its hits into. A new `rt_moving_shaders` count in the performance counters shows how many shaders the moving plants use (#1082).
- Plants: petals, seeds, thin stems and other small pieces get distance levels, with their area and facing kept. Tufted hair-grass drew 39,984 flower triangles at any distance before
- Plants of a VegetationField3D are culled by boxes that hold their real poses (PlantGenerator.get_pose_aabb(), RenderingServer.mesh_set_motion_bounds()): up to ten times narrower, so hidden plants leave the depth prepass and the shadows.
- Plants read the trample map only in the area that holds any press (`grass_trample_live`), and skip the work for ruts and snow where there is none. The image is unchanged.
- `VegetationField3D.get_instances_near()` and `get_trunks_near()` no longer wait for the render thread. `SodLipFall3D` asks twice a second and `BarkDetail3D` four times a second, and each answer held the game until every queued frame was drawn.
- Wind values of plants and grass take video memory only while the plants are in view or cast a shadow into it, and on the Mobile renderer half as much each.
- The plant vertex shaders leave out their per-vertex wind code when the wind was already worked out per plant, on by default (`rendering/gpu_driven/instance_state_specialization`).
- Vegetation: how far a plant can bend is worked out when its mesh is made and saved with it. Plants streaming in no longer read their meshes back from the GPU, which stopped a frame for each one.
- Grass: checking a field for wind damage skips standing grass in light wind. Weather: wetting the ground along a shore walks only the wet band.
- VegetationField3D streaming: after a camera jump the plants are all there in a third to two thirds of the time, as distant tiles are placed in blocks. The ground at the camera still comes first.
- VegetationField3D: a field with many species takes a fraction of the processor time while the camera moves. Placed tiles look only at the species they hold, and finished tiles no longer hold up a frame.
- Plants and trees: a plant's bend and the strength of its sway are worked out once per frame, and leaf flutter smaller than a quarter of a pixel (or half a shadow texel) is left out, so vegetation in wind costs less to draw.
- Reflection probe faces up to 512 pixels are drawn without a depth prepass, so solid objects are recorded once instead of twice. Setting `rendering/reflections/reflection_probes/no_depth_prepass_max_size`; Forward+.
- A reflection probe updated a few faces a frame (`rendering/reflections/reflection_probes/update_always_faces_per_frame`) shares its faces out so that every frame draws about as many objects, instead of opposite faces together.
- Path tracing: a material whose parameters change every frame no longer searches its shader's text or makes a new buffer each time.
- Path tracing: the sun's caustic photons are sent only where they can find water, one in sixteen elsewhere, so dry ground no longer pays for them in a scene that has water somewhere (`rendering/pathtracing/caustics_by_need`, on).
- Path tracing: ground read from its virtual texture is shaded without the layer blend's code; hits a page cannot serve still get the whole blend.
- The path tracer's hit shaders compile to less code: loops marked `[[dont_unroll]]` keep the mark there, the ground's value noises take their corners in one loop, and a hit reads its triangle once instead of up to four times.
- Path tracing: rays cross thin and empty gas in long steps, each block of simulated gas (smoke, pollen, fog) and each waterfall's mist by its own densest point.
- Path tracing: hits on terrain no longer run the parts of its vertex shader that only move the mesh, most of all on the ground around the player.
- Path tracing: camera hits on terrain that the short hit shader leaves (footprints, stones, ledges, a missing page) are drawn from the terrain virtual texture's pages too, with those details on top, so no hit blends the material's layers. Setting `rendering/terrain/virtual_texture/always_pages` (on).
- Path tracing: snow on terrain sparkles as on other surfaces, each grain a facet, where it had the coarser raster sparkle.
- Path tracing: plant captures are drawn grouped by shader, material and mesh, for fewer changes of state between draws.
- Path tracing: planning a meadow's plant captures keeps its working memory from frame to frame, and the buffers that describe the captures grow by half at a time, so their bindings aren't made anew each time a few more plants are captured.
- Path tracing: the light grid of rasterised transparents (`rendering/pathtracing/transparent_lighting`) is refreshed in passes of its own after the trace, with its rays sorted and ending in the radiance cache, so transparents also get light that bounced more than once. Cells hidden behind the scene cost no rays, and scenes without transparents skip it. This light follows the rules of bounced light on opaque surfaces: the environment's ambient source instead of a background color, `light_indirect_energy`, and environment fog.
- Path tracing: the radiance cache (`rendering/pathtracing/radiance_cache`) follows changes of light faster. Its cells age and forget when the light around them changes, so bounced light no longer lingers after a lamp goes off or a door shuts.
- Path tracing: scenes lit by the sun and sky alone compile lamps and glowing surfaces out of the hit shaders, so they need fewer registers. The first lamp brings the code back in the frame it appears.
- Forward+: the per-instance vertex state's jobs are gathered on worker threads.
- Path tracer: the memory of acceleration structures is read again only when one moved or was rebuilt, not every frame.
- Path tracing: grass rest-pose records count as ray tracing geometry in the memory report, are written straight into their tiles (no share of the capture arena), and idle spare tile buffers are freed; tet cage entries are shared by every MultiMesh of one plant instead of repeated per MultiMesh (about 8x fewer geometry rows on dense grass).
- Path tracing: a MultiMesh that only moves, as one that slides or turns with its node, is moved in place in the traced scene instead of being gathered and written again every frame.
- Path tracing: a mesh instance that only moved is moved in place in the ray tracing scene instead of being planned and written again, about a third of the processor time for scenes with thousands of moving objects.
- Path tracing: with `rendering/pathtracing/gpu_tlas_records`, copies of a MultiMesh that move every frame are entered by the GPU as still ones are.
- Path tracing now tells the terrain's virtual texture which pages the camera sees, as raster does, so the page cache holds the ground in view instead of filling by distance (`rendering/terrain/virtual_texture/feedback`, on).
- Path tracing: weighing every plant against the capture memory budget and finding those with cages run on all cores.
- Path tracing: MultiMeshes whose copies move every frame are no longer kept between frames, which made the kept instances be rewritten every few frames.
- Path tracing: gas volumes, water with its caustics, and subsurface scattering compile out of the ray generation shader while the scene has none, so it needs fewer registers and spills less.
- Path tracing: the paths that train the radiance cache keep their records in a small buffer (8 MB) instead of registers that every path carried, so the ray generation shader needs fewer registers and half the scratch memory.
- Path tracing: reading a project setting each frame takes no lock, so planning a meadow's plant captures on many cores no longer queues for one. Finding a buffer takes one lookup.
- `BERLENGA_TLAS_CPU_STATS` also counts vertex captures and tet cage captures a frame.
- Path tracing: a grass shape captured at rest is no longer gathered and merged again every frame; it is kept until its capture, mesh or instance changes.
- Path tracing: the short camera hit shader for terrain reads a coarser page itself where its own is not ready, instead of tracing a second ray. Setting `rendering/terrain/virtual_texture/short_hit_coarser` (on).
- Path tracing: under an even sky, such as a clear noon, surfaces the camera sees no longer trace a second ray to the sky, as their bounce ray finds it about as well (`rendering/pathtracing/sky_light_sampling_by_need`, on).
- The path tracer's sky visibility ray is traced at the end of the closest hit with the lights' shadow rays, so a hit keeps about 30% less in memory across its rays (`rendering/pathtracing/sky_ray_at_end`, on, restart).
- Path tracing: the short camera hit shader for terrain lays snow and its sparkle itself, so snowy ground no longer needs a second ray per camera hit. Setting `rendering/terrain/virtual_texture/short_hit_snow` (on).
- Path tracing: the light visibility memory, the radiance cache and the caustics maps are read through the shader core's own cache. They were declared `coherent`, which skips it, though a trace only reads what earlier passes wrote (#753).
- Path tracing: after a bounce fewer shadow rays filter through grass blades and leaves, in proportion to the light the path still carries (`rendering/pathtracing/thin_shadow_share_by_throughput`, on). Average brightness and noise stay the same.
- Path tracing: bounces that hit the next surface after a very short way, as among grass and leaves, end in smaller cells of the radiance cache instead of being shaded in full (`rendering/pathtracing/radiance_cache_fine_levels`, 3).
- Rain: a splash's quad is only as large as what it has in the air. Splashes shade a ninth of the pixels, with the same picture.
- Landscape bench: `REALTIME_RAIN` prints the rain and the drops of every timed shot.
- `docs/bench/real_place` lights a surveyed place with the sun of its own latitude, longitude, date and hour, under a cloudy sky (#788).
- A release is published only when every platform's build is in it, and its macOS and iOS builds run on GitHub's Intel Macs ([docs/RELEASES.md](docs/RELEASES.md)).
- Rendering server on its own thread (`--render-thread separate`): `RenderingServer.material_get_param()` answers from a copy kept on the caller's side once a parameter has been read, instead of waiting for the render thread each time.
- WeatherMap3D: the cloud, sky and shaft passes no longer read the sky's parameters back from the render thread every frame.
- `RenderingServer.get_rendering_not_ready_reasons()` off the render thread: while rendering is not ready, the last answer is returned and asked again meanwhile, so a loading screen that asks every frame no longer waits for one. "Ready" is always a new answer.
- Asking a river for its flood mark (`PhysXRiver3D.get_high_water_at()`) refuses places off its floodplain at once instead of searching its curve; grass over a wide valley asks for tens of thousands (#1027)
- Terrain: rivers cut through the droplet-eroded ground wind as Kinoshita curves (wavelength about 11 bankfull widths, sinuosity from the valley's gradient), their beds tilt across each bend to a pool under a cut bank and a point bar inside, and the erosion tiles' relief no longer stands as mounds along a river's working belt.
- `PhysXRiver3D` answers at once for places away from its water, without searching its curve. Every water lookup (`WorldWater`) in a scene with rivers costs less: seeds, leaves, spray, snow and floating bodies. The answers are the same (#922).
- RoadRelief3D: builds faster; terms set to zero are skipped and the frame is looked up once per build.
- `RockField3D` takes far less memory: its stones' groups are drawn without a node each, all stones of a shape share one collision hull, and the cliff blocks are kept in half the space. Groups are no longer found as child nodes: use `get_drawn_groups()`, or `get_meshes()`. Baked `VoxelGI` and navigation meshes still see the stones.
- A body's collision shape made without a node (`create_shape_owner(null)`), as the rock field's stones now are, still blocks and bounces `PXTGI3D`'s light. `PXTGI3D.get_traced_shape_count()` tells how many shapes it traces.
- `KinematicCollision3D.get_collider_shape()` returns null for a stone, which has no shape node: use `get_collider_shape_index()`.
- `RockField3D` keeps at most 16 MB of the stone lists behind `get_obstacles()` and `get_wind_obstacles()`, where it kept every stone ever asked for until a rebuild. `get_obstacle_memory()` tells how much it holds.
- Path tracing: `rendering/pathtracing/shadow_transmittance_roulette` defaults to 0.25; shadow rays through stacks of back-lit casters end early by Russian roulette (unbiased).
- Weather: `WeatherMap3D.cloud_cell_table` and `WeatherMap3D.cloud_sky_vis` are on by default (path-traced half-res sky pass -6% and -5% on an RTX 4090 meadow, same image). The grass and weather benches take `--no-cell-table` and `--no-sky-vis`.
- Path tracing: surfaces whose vertices move are captured by one GPU call for every shader, material and mesh, instead of one for each MultiMesh
- Path tracing: recording the vertex captures of plants and other deformed surfaces takes less CPU time; shader, pipeline and descriptor sets are kept from one capture to the next.
- Grass and landscape benches: every still logs the `PERF_FEATURES` counts, and with ray-traced GI on the landscape bench waits for its shaders and its full history first, the wind and clouds held still.
- `RD_MEMORY_REPORT` category lines say how many pipelines are still compiling, and `tools/vram_gate.py` no longer counts memory that rises while they land as growth.
- Sea foam costs phones about a fifth less to draw where it covers the water: its noise is read from a table that repeats exactly, and worked out only up close. The raster sea's screen reflections step their projection instead of a matrix a sample, with the same picture. (#1166)
- Water: a pixel of clear sea costs less at the same picture: its shadows take 4 steps instead of 12, and the waves' own shadows are only worked out where the sun shows.
- Water: on phones the foam's whole pattern is worked out once into a table and read, and the shore waves' lookups and the ripples' slope take less code, so a pixel of sea runs a shorter program. (#1173)
- Drifting seeds: what each seed asks of the wind and the ground is read on worker threads, and they are sent to the renderer once a frame, not on every physics step.
- Path tracing: which vertex captures of mesh instances (terrain and ground pieces) are still current is decided on worker threads, and the render thread only binds those.
- Vulkan: the code of shaders with specialization constants is kept packed (SMOL-V and Zstandard, as in the shader cache) between pipelines, where its SPIR-V stayed in memory.
- Forward+: only the depth version that shadow cascades are drawn with writes their four clip distances and cascade index. The camera's motion and normal prepasses, the material and SDF passes and multiview no longer carry these vertex outputs, nor a second copy of the material's vertex function.
- Meshes drawn by clusters: plants and trees keep one copy of their triangles instead of two on desktop, with the same picture. Tools that make heavy meshes can do the same with `SurfaceTool::order_arrays_for_clusters()`. A surface whose indices are edited in place is drawn whole from then on.
- Meshes drawn by clusters: the desktop's cluster tables take 40 bytes a cluster instead of 112, in the format the Mobile renderer reads.
- Ocean: `physics/physx_3d/water/shared_memory_fft` is on by default; the ocean FFT runs each line in shared memory, two dispatches a step per cascade instead of one per butterfly stage, with the same wave field.
- `VegetationField3D` and `GrassField3D` that read the same `rock_field` share one compact list of its stones, where each field kept two copies of its own. `RockField3D.get_obstacles_version()` tells when the stones were placed again.
- Vulkan: buffers up to 64 KB, and small acceleration structures, share a few large ones, so video memory freed after a jump to another view can be used again or given back (#845).
- Timing no longer changes what it times. Water's own timestamps ran in every frame and ordered the GPU's work around each water pass: a pool went from 75 to 26 barrier levels a frame, with the same picture. Terrain pages and ray traced GI's passes are timed only when something reads the times, and baking many terrain pages in one frame no longer runs out of timestamps. (#746)
- Rain and snow: plants that just arrived near the camera are drawn into the map the drops stop on until its next redraw, a third as often as before.
- `RainFall3D` and `SnowFall3D` leave their shelter height field alone while nothing falls: walking redrew every plant round the camera from above twice a frame, in dry weather too. Other `GPUParticles3D` near the camera no longer collide with that field in dry weather.
- `RainFall3D`, `SnowFall3D`: walking in rain or snow no longer redraws everything round the camera from above in every frame. The field that stops the drops moves in steps of 4 m and is kept between them.
- `GPUParticlesCollisionHeightField3D` (Forward+): the copies of a MultiMesh outside the field are not drawn, and meshes take the level of detail that fits its texels.
- `GPUParticlesCollisionHeightField3D` that updates every frame: what sways in place by a declared `vertex_motion_bound` stays in the kept layer, and MultiMeshes that come and go have it drawn again every 30 frames at most.
- Ship harbour example: the fire beacon stands on a stone mole, and the iPhone workflow builds a release app (#1069).
- `BERLENGA_SKIP_GPU` makes the pipelines it leaves unused of empty shaders, so a software Vulkan driver no longer spends minutes compiling them.
- Clouds: the rags of low cloud in rain and humid air cost less to march; the air between them is settled by one noise read.
- Clouds drawn at half resolution with reprojection: three copies of the whole screen and, under a temporal upscaler, a filter pass over it are gone, with the same picture. One 16 MB texture less at 1920x1080. (#1016)
- `WeatherSkyMaterial`'s cloud shader is about a quarter smaller: point lights in clouds are read by the same loop as the rest of a sample's lighting, and the two wave cloud layers by one copy of their march (#701).
- `WeatherSkyMaterial`: clear air between the clouds costs as little with a passing shower in the sky as without one; the shape noise was read there (#701).
- Mobile renderer: a sky's lower resolution passes, such as `WeatherSkyMaterial`'s clouds, are drawn by small versions of the shader made for the material's settings and compiled in the background, with the same image. The app no longer stands still while they compile, and a phone runs a fraction of the code (`rendering/environment/sky/mobile/specialized_passes`).
- Core: a `HashMap` or `HashSet` with up to three elements takes a fifth of the memory it took. Most hold no more, and a scene has hundreds of thousands (each object's metadata and signal connections, each instance's dependencies).
- Path tracer: `rendering/pathtracing/shading_normal_adaptation` is on by default; normal-mapped detail at grazing views is kept, at no trace cost on an RTX 4090.
- SnowFall3D and SnowCover3D rest while there is no snow: the falling snow ends after reading the weather, and the cover leaves out the salt, fire and soot that only a pack or ice reads. The pack comes out the same. Rain a few degrees above freezing no longer redraws the snow's shelter map.
- Snow cover: how far a cliff's drawn face stands behind its rock pillars is read once per cell, and again only when the rocks report a change, not on every update.
- PhysXWaterSurface3D: far spray droplets (under two pixels) are 8 triangles, not 48.
- Path tracing: particle meshes use their levels of detail where `rendering/pathtracing/mesh_lod` is on, as other meshes do.
- SSAO gathers with visibility bitmasks by default (`rendering/environment/ssao/visibility_bitmask`): grass and leaves occlude only what lies just behind them, for +0.02 ms on an RTX 4090.
- Plants, grass, the wind shelter and the damp rings round stones wait for their stones to be placed on worker threads: a frame no longer stops for seconds when new ground comes into reach on foot.
- The damp rings round stones read the ground's slope on a worker thread.
- StreetWater3D measures the beds of its whole window on the worker threads when it starts over: about a fifth of the time on 4 cores (#756).
- Frame cost log: the time after a pass's closing mark reads `(after X)`, not `< X`, which passed for the pass itself (#756).
- Path tracing: ray tracing structures are built on the async compute queue only in frames that have something to draw beside them (`rendering/rendering_device/async_compute_builds_beside_draws`, on). Elsewhere the hand-over between queues cost time and saved none.
- The Help menu and the project manager now say Support Berlenga and open Berlenga's sponsor page.
- Water with surf costs phones about 40% less to draw: a pixel works each wave out once instead of eleven times. (#1143)
- Sun shadows (Forward+): swaying plants are drawn into the second cascade every other frame and into the far ones every fourth, about a quarter fewer shadow triangles in a bamboo meadow. People, cars and particles are now drawn into every cascade on every frame (`kept_cascades_draw_movers`, `swaying_casters_kept_from`, `far_cascades_kept_frames`).
- Terrain: all ground in raster is now drawn from the terrain virtual texture's pages, near the player too. A pixel whose page is missing reads a coarser one, and stones, prints, mud and water are drawn on top, so none runs the full layer material. Setting `rendering/terrain/virtual_texture/always_pages` (on).
- The name a large generated world's stones, cliffs and heights are kept under in the world cache is worked out once after each change of the terrain, not each time new ground comes into reach. The pieces already in the cache are made once more.
- Terrain: a walking camera bakes at most 3 ground pages a frame instead of 16. Pages for ground that moves slowly on the screen come first, and the full budget returns after a cut or a fast turn. Setting `rendering/terrain/virtual_texture/steady_bake_budget` (3; 0 turns it off).
- Path tracing: tetrahedral cages come sooner after a start and for new plants walked up to, the nearest plants' first, and take less video memory (triangles share their vertices).
- Path tracing: a tenth of the shadow rays filters through grass blades and leaves instead of a quarter, with the same average brightness and noise (`rendering/pathtracing/thin_shadow_ray_share`, now 0.1).
- Path tracing: the lists that gather MultiMesh and particle surfaces for the TLAS keep their memory between frames, so scenes with tens of thousands of surfaces spend less render thread time growing them (20,000 MultiMeshes: about half).
- Path tracing: the wind of plants and grass is worked out ahead only for those whose shape is captured in the frame, not for every one in the scene.
- Tree stands draw in far fewer calls: trees share large blocks and each one swaps form at its own distance (#714).
- Gorse holds its spines, flowers and pods as shared parts, so a bush takes a small fraction of the memory. Cached plant sets are rebuilt once.
- Path tracing: a hit on a tree leaf no longer works out its flutter, which traced leaves do not have. Hit shaders of tree leaves are 28% smaller and read memory half as often.
- Path tracing: snow on leaves and bark sparkles as on other surfaces, each grain a facet, where it had the coarser raster sparkle.
- Path tracing: the leaves of TreeGenerator trees that pass at most a quarter of the light count as thin casters, so most shadow rays stop at them without running their shader.
- Generated trees near the camera: their leaves, wood and buds carry detail levels from about half a centimetre on, with every leaf in place, instead of drawing every triangle until 5 cm. The plant cache is rebuilt once.
- Trees draw no more triangles than their pixels can show: leaves, leafy shoots, broken wood and fungi thin with distance by their own size. A beech at 200 m draws a fifth of what it did.
- A bamboo's twigs are tested one by one against the view and what hides them, posed by their culm's lean, instead of being drawn with any culm that shows (`rendering/gpu_driven/part_culling`; `RenderingServer.mesh_set_part_lean()`).
- Rendering: setting an instance's shadow casting, shadow renderers, material override or overlay, surface material, transparency, LOD bias, motion bound, baked light flag, extra cull margin or an instance uniform to the value it already has no longer redraws its kept shadows or marks it as moving.
- The clouds' detail noise (34 MB) and `TerrainDataMap3D`'s two map images (32 MB at 1,024 texels) no longer stay in main memory once their textures are made.
- `WeatherMap3D` keeps the season it works out for a height, a metre at a time, until the climate moves. Trees near the camera, falling seeds and leaves walked the same year again on every read.
- `GrassField3D` sweeps its storm lodging grid in two seconds of weather time instead of twelve frames.
- `Landscape3D` hands its chunks' height ranges to the ground's virtual texture only after heights changed, not every 30 frames.
- `PhysXWaterSurface3D` looks for spray on the shore and on crests every fourth frame in calm water too, and sends no breaker records while nothing breaks.
- `--gpu-profile` prints its table in one write, so the frame that prints it is no longer 18 ms longer on Windows.
- Grass and vegetation fields: less main thread time a frame. The undergrowth's ground map is baked about seven times faster and holds its frame budget, heavy trees are counted once a frame, and the flood map refreshes in smaller steps while the camera stays put. The maps are unchanged.
- Forward+ and Mobile: each viewport keeps the sun's shadows in an atlas of its own (up to eight), so a second view, such as a split screen, a `SubViewport` with its own world or a reflection probe, no longer makes the main view draw all its shadow cascades again. An atlas goes back after 60 frames without use.
- With `rendering/forward_clustered/visibility_resolve` or `visibility_resolve_multimesh` on, a view whose normals nothing reads (no ambient occlusion, reflections or GI) keeps a depth pre-pass that runs no materials: it writes the triangle IDs beside the depth, without normals. The performance report's `prepass_writes` tells which form ran.
- Plant materials take each leaf's and stem's wind phase from an exact integer hash of what the mesh and the instance store, so every pass and shader poses a leaf the same. Which leaf flutters when differs from before; how much and how fast does not.
- The Forward+ visibility resolve runs a material's `vertex()` once per pixel and triangle instead of three times: the four pixels of a block each work out one corner and share it.
- Terrain: `rendering/terrain/virtual_texture/feedback` is on by default; on Forward+ the ground pages the view reads load first (GPU frame and opaque pass no slower on an RTX 4090 landscape, same memory, no visible change).
- Vulkan: when video memory runs short, ray tracing acceleration structures, their build memory and render targets are moved out last (`rendering/rendering_device/vulkan/memory_priorities`, on by default).
- A boat's wake takes one GPU step a drawn frame, however many physics ticks the frame covers. `PhysXWaterWake3D.get_step_count()` counts them. (#1163)
- Landscape3D: a walking camera no longer redoes the whole relief and cliff maps every 16 m, only the strip it walks onto. That was a long frame each time.
- Grass: the current in rivers and floods is sampled a few rows a frame, and only where new ground comes in as the camera walks.
- WorldWater: a batch of height reads leaves out the waters with none in its box, so the ground, grass and rain round the camera cost less where it is dry.
- Forward+: the water's caustics map is drawn only in views that see water it lights, so a sea or lake behind the ground costs nothing for it (#725).
- A sea cut by sea caves tests its cut-outs only near them, not at every pixel.
- Water: the flying drops of a waterfall's splash are left out once all of them together cover less than one pixel of a 4K picture (64 drops: from 900 m). Rays reach particle systems wherever they stand, so far falls were simulated and rebuilt every frame in path traced scenes.
- Path tracing: the sea's hit shader is about 17% smaller: its foam pattern keeps its loops.
- Rivers, lakes and live water set their light values (sun, sky, lamps) on their materials only when one changes.
- Forward+: a sea or lake that no view sees, nothing reads and nothing has stirred lately takes one simulation step in eight; a view that comes to see it gets the waves of its own frame (`physics/physx_3d/water/rest_when_unseen`, on) (#782).
- Raster refraction no longer copies the whole depth buffer twice a frame for the water in view (#782).
- Water: the waves are read through one small loop in path traced hit shaders, and a sea and a lake share one shader, so a scene with water builds its shaders sooner.
- PhysXWaterSurface3D: the wave heights read back for boats and splashes are used where they arrive, not copied into arrays of their own each frame.
- The weather's cell update reads the mountain wind and the cold valley air once per cell, and works out rain or snow only where it falls. The rain searches for moving bodies only while drops fall, and the ground's half-second updates no longer all land on one physics step.
- The ground reads the water over it in one batch, and the flow and sediment only where there is water. The sky's near ground colour is read one point a step.
- `WeatherMap3D` writes what only the picture reads (cloud shadows, sky tables, gust waves) once a drawn frame, in the frame's last physics step. A frame longer than a physics tick runs several steps, and each wrote all of it: with three steps a frame the node takes less than half the processor time.
- Path tracing: a view is drawn raster until the hit shaders of its materials are ready, at its start and when its scene is swapped, instead of traced without its leaves, grass, glass and water.

### Added
- Adaptive variable rate shading (`Viewport.VRS_ADAPTIVE`) on the Mobile renderer, on Android devices with a shading rate attachment (Adreno 710 and later, Mali-G615 and later, Xclipse 530 and later, among others). Older Android devices and Apple's shade at full rate. Dynamic resolution on Mobile no longer holds the full size when adaptive or texture shading rates are on.
- Viewport: adaptive variable rate shading (VRS_ADAPTIVE; rendering/vrs/mode = Adaptive, off by default) shades flat, low-contrast tiles of the raster colour pass at a coarser rate from the last frame's image, and keeps detailed tiles and materials that can discard at full rate (rendering/vrs/adaptive_sensitivity). Under a temporal upscaler the rates stop at 2x2 (#452).
- Animated crowds on a MultiMesh: `BakedBoneAnimation` bakes an `AnimationPlayer`'s clips of a skinned mesh to skin matrices, and `MultiMesh.baked_animation` plays them per instance (clip, rate, offset and a blend to a second clip on a shared phase), written on the GPU each frame as instance bones, so hundreds of characters draw, cull, pick LODs and cast shadows as one MultiMesh on Mobile and Forward+ (#660).
- Spatial shaders: the `ASSEMBLY_PART_MATRIX` vertex built-in, a mesh part's own transform in its owner's space (identity elsewhere), so part shaders need no matrix inverse per vertex. PlantGenerator's instanced twigs and TreeGenerator's bark use it.
- The landscape bench's `--seeds-aloft=N` starts each timing with the same N drifting seeds, so builds can be compared. (#948)
- Path tracing: motion-aware bone merges for trees posed per part (`rendering/pathtracing/bone_part_merge`). Far plants ride fewer, merged parts once the motion they lose stays under the screen rule, easing into each level so nothing pops.
- Path tracing: `rendering/pathtracing/bounce_ray_rate` (1.0) sets the share of the samples a frame that light what their first bounce hits, for denoisers that gather light over frames.
- `RD_MEMORY_REPORT`: a buffer or texture made without a name shows the file and line that made it.
- Shaders: `IN_RT_CAGE`, true while the path tracer moves the corners of a tetrahedral cage, so `vertex()` can leave out motion that belongs to one leaf alone.
- `RenderingServer.RENDERING_NOT_READY_MESH_CLUSTER_BUILDS`: meshes still building their clusters. The landscape bench waits for it before its shots (`--cluster-wait=S`).
- Path tracing: `BERLENGA_CLUSTER_DRY_RUN=1` plans cluster acceleration structure work (streamed pages, CLAS records, level pool, hit streaming) on devices without the extension, for tests. The Precheck runs it.
- Animated crowds (`BakedBoneAnimation`, `MultiMesh.baked_animation`) on the Compatibility renderer: a transform feedback pass poses every instance's bones and the vertex shader skins from them; each figure is culled and gets its LOD on its own (#660).
- `RenderingServer.get_perf_feature_counters()`: how many of the sun shadows' and of the depth prepass's triangles the compute rasterizer draws, out of all of them. `--verbose` prints why the hardware drew the others (`COMPUTE_RASTER_REACH`). (#1004)
- Path tracing: `rendering/pathtracing/coverage_rest` counts each plant's primary-hit pixels on a quarter grid, and a swaying plant (a wind capture split by record) covering under 2 pixels traces rigid at rest until it covers 4, as NVIDIA's RTX Mega Geometry forest demo skips animating plants under 2 pixels. Acts with `rendering/pathtracing/mesh_lod`.
- Meshes made with `ARRAY_FLAG_USE_DYNAMIC_UPDATE` and moved with `surface_update_vertex_region()` now have motion vectors, in the rasterizer and the path tracer, and the path tracer refits them instead of building them anew.
- 3D scene import: `crowd_animation/bake` on a skinned mesh's node bakes its animations for `MultiMesh` crowds to a file (Advanced Import Settings, #660).
- Root motion for animated crowds: `BakedBoneAnimation.bake()` keeps the player's root motion track, `MultiMesh.apply_root_motion()` walks the instances by it (#660).
- Performance counters for the surfaces the camera's depth pass draws and those that run their whole material in it, the path tracer's material features, and the sky drawn after the trace (`prepass_draws`, `prepass_draws_material`, `rt_material_features`, `rt_sky_after_trace`, `rt_omm_two_state`).
- DLSS drawing at another size than the one asked for (a mode forced in the NVIDIA profile, for example) is also a warning now, not only a printed line.
- `examples/`: small projects that show how a scene is put together. The first, `ship_harbour`, sails a ship past nine PhysX, Blast and Flow stops on the Mobile renderer (#982).
- Path tracing: far trees on their crossed planes trace as one acceleration structure per 128 m cell (`rendering/pathtracing/mesh_lod_plane_aggregates`, with `mesh_lod`) instead of one entry per tree.
- PhysXFlow3D: project settings `physics/physx_3d/flow/max_blocks_limit` and `max_steps_per_second` cap every Flow grid; on phones they default to 64 blocks and 30 steps a second.
- PhysXFlow3D: `get_stats()` reports `traffic_bytes`, the least memory traffic Flow's passes caused.
- `PhysXFlow3D.slow_interval`: cold gas held in place by its emitters is simulated once per half cell its air crosses, not every frame. `VegetationMist3D` uses it: a quarter of the steps in light wind at 60 frames a second.
- GPU profile: "Gas drawing" names what drawing the gas costs, beside "Gas simulation".
- PhysXFlow3D: where the GPU can't run Flow (some phones, the Compatibility renderer), smoke, dust, steam and fire are drawn as puffs moved on the CPU instead of not at all. `physics/physx_3d/flow/simulation` picks (Auto, Flow, Puffs), `max_puffs` caps them.
- `PhysXFlow3D.max_step` and `unseen_interval`: a slow frame no longer takes one gas step per sixtieth of a second, and gas no view can see is not drawn and steps ten times a second.
- DLSS Frame Generation: `rendering/streamline/frame_generation_driver_profile` (on) gives the running executable its own NVIDIA driver profile, with the driver's Smooth Motion off, so that settings made for all programs do not keep generated frames from showing. It covers the editor's executable and exported games. The global settings, and any setting the user made for the program, are left alone (#696).
- A warning, with the reason when the driver settings show one, when frame generation runs in the window in front and its frames are not shown; a plain message when the window is behind another, where Streamline shows none. `Streamline.get_frame_generation_state()` reports the driver profile, Smooth Motion, missing frames and whether the window is in front (#696, #760).
- `ArrayMesh.part_thinning_error` and `RenderingServer.mesh_set_part_thinning_error()`: a shared part's finer levels of detail change its shape before any part is left out.
- `--gpu-profile` also prints the longest frame of each second with the passes that made it long, and the means of the even and the odd frames.
- `--gpu-profile` names the compute work of water wakes, live water, ground deformation, ground ripples, street water, grass tile fill, cloth and hair.
- `tools/run_slot.py`: runs a list of GPU launches one after another, and checks the list beforehand without a graphics card. How to plan such a run: [docs/GPU-SLOTS.md](docs/GPU-SLOTS.md).
- Path tracing: a resting grass tile is traced as one acceleration structure of all its blades, one top-level instance a tile instead of one a blade (`rendering/pathtracing/grass_patches`, on by default). Baked on the GPU, again only when a blade's place changes; a moving camera refreshes tiles a few at a time and never splits one. The image is the same but for rounding at blade edges.
- Spatial shaders: `GROUND_BOUNCE` and `GROUND_SUN`, the light the ground round a surface reflects onto it, and `SKY_VISIBILITY`, the share of the sky's ambient light that reaches it (raster, Forward+ and Mobile).
- Mobile: the ground's pages are chosen by what the camera sees (`rendering/terrain/virtual_texture/feedback`), as on Forward+, on devices whose fragment shaders can write storage buffers.
- Mobile: ground whose pages are all in is drawn with a shader that only reads them.
- TerrainVirtualTexture: `get_page_format()`, how the pages are stored.
- RenderingDevice: `SUPPORTS_FRAGMENT_PIPELINE_STORES`.
- TerrainVirtualTexture: `get_capacity()`, `get_feedback_count()` and `get_feedback_held_share()`, the cache's size, the pages asked for and its hit rate.
- `GroundSurface3D.get_patch_stats()` and `get_gpu_water_stats()`: the triangles round the player and why square metres keep the fine ones, and how often the puddles ran and why. The landscape bench prints both after its timed frames (`GROUND_PATCH`, `GROUND_WATER`).
- `RenderingServer.mesh_surface_set_index_count()` draws only the first part of a surface's index buffer, for meshes whose triangle count changes at run time.
- `RenderingServer.instance_geometry_set_color_material` takes a pick material: two materials share an instance's pixels in the opaque color pass.
- `RenderingServer.shader_set_region_gate` and the spatial shader constants `REGION_REACH0` to `REGION_REACH7`: an effect that lives in a region of the world costs nothing where it cannot reach.
- `PhysXHair3D.teleport_distance`: a head moved farther than this in one frame (3 m by default) starts its strands over in their groomed pose at the new place, instead of dragging them there.
- `PhysXHair3D.lod_strands_per_pixel`: hair that is small on screen places, shadows, sorts and draws only the strands the picture can show, and moves the same at any size.
- `RenderingServer.get_perf_feature_counters()` also counts, for the path tracer, the copies that `vertex()` moves by what a hit on them has to work out (`rt_moving_*`), and the copies whose light only a share of the shadow rays filters (`rt_thin_*`).
- Shaders: render mode `screen_space_shadows_disabled` keeps screen-space sun shadows off a surface whose depth only stands in for its shape. Shadow maps still apply.
- iPhone and iPad: a project that can't hold the screen's fastest rate moves to the fastest one it can hold evenly (120, 80, 60, 48, 40 or 30 on an iPhone with a 120 Hz screen) and back up when it can, instead of showing frames of uneven length (display/window/frame_pacing/ios/steady_frame_rate, on by default, Metal).
- `Landscape3D.edit_heights()` and `add_crater()`: run-time ground edits (add, set, lower, raise) with disturbed-soil and scorch marks. Only touched chunks re-mesh at every LOD with matching edges; collision, `get_height()`, the ground contract, plants, rocks, the terrain material and the virtual texture follow. Edits save in `height_edits` and apply on load. `TerrainDeformer3D` can target a `Landscape3D`. Off until used.
- Snow cover, the snow surface, weather terrain heights, the ground patch, lakes and rivers follow run-time ground edits: snow leaves a crater's bowl and lies buried under its ejecta, rain pools in the bowl, a river over it fills it to its lip. Dune water table depths count the edits.
- Path tracing: `rendering/pathtracing/opacity_micromap_2state_shadow_footprint` lets light shadow rays skip the alpha test of leaf cut-outs where a pixel is wider than the given size. Off by default.
- Sun shadows: the far cascades kept for a second frame also leave out the GPU-culled plants whose shadows the camera can't see (`rendering/lights_and_shadows/directional_shadow/cull_hidden_casters_kept_cascades`, on by default).
- `RenderingServer.get_perf_feature_counters()` counts the tiles adaptive shading rates rated, those shaded at a lower rate and the share of pixels shaded (`rate_tiles`, `rate_tiles_coarse`, `rate_shaded_percent`) (#1106).
- Mobile renderer: cached sun cascades and spot/omni lamp shadows, as Forward+ keeps them: still casters drawn into a cache only where they change, moving casters drawn over it each frame; the cache is written back inside the moving casters' render pass on tile-based GPUs. Off by default (`rendering/lights_and_shadows/mobile/cached_shadows`, `cached_shadow_restore`) (#611).
- Mobile renderer: heavy meshes are drawn by clusters, only those in view, and solid meshes only as fine as their distance needs (`rendering/gpu_driven/cluster_culling_mobile`). The clusters are kept packed, at about a third of the memory they take on desktop.
- `CompositorEffect.supports_dynamic_resolution` and `RenderSceneBuffersRD.get_render_size()`: a compositor effect that works on the part of the buffers a frame is drawn in can say so, and dynamic resolution stays on while it runs (Forward+ and Mobile). Lens dirt, lens flare, light shafts, fluid surfaces and gas do.
- Mobile renderer: 3D colors are kept in a float format of the same size (B10G11R11) where the GPU supports and compresses it, so glow and tonemapping see lights brighter than 2 as Forward+ does (`rendering/viewport/mobile_color_format`).
- Mobile renderer: natural vignetting (`CameraAttributes.natural_vignetting`, on for physical cameras) and night vision (`CameraAttributes.night_vision`), as on Forward+. They cost nothing while they are off.
- `RD_PASS_CENSUS` also prints the bytes each pass's attachments load and store, and its compute threads: the memory traffic a phone pays for, counted on any machine.
- Heavy meshes stream their detail levels on the Mobile renderer: a tree's near levels wait in a file and load inside a fixed memory budget (`rendering/streaming/mesh_levels`, on by default; `mesh_level_budget_mb`, `mesh_level_cache`, `mesh_level_cache_limit_mb`).
- Mobile: a `MultiMesh` draws the instanced parts of its mesh (`ArrayMesh.parts`), such as the leaves of planted trees, shrubs and bamboo, as Forward+ does. They were bare branches before.
- `RenderingServer.get_perf_feature_counters()`: `mesh_parts`, `mesh_parts_drawn`, `state_records`, `state_records_whole` and `state_records_left`, and the `cull_*` counters on Mobile.
- Mobile renderer: MultiMesh instances hidden behind others are left out of the camera's opaque pass, with the same picture, where enough is hidden to pay for it (`rendering/gpu_driven/occlusion_culling_mobile`).
- Mobile renderer: the leaves of plants made of parts are tested one by one against the view and what hides them, in the MultiMeshes that `rendering/gpu_driven/occlusion_culling_mobile` draws in two rounds (`rendering/gpu_driven/part_culling`).
- Mobile renderer: screen-space sun shadows where a depth prepass is drawn (`rendering/lights_and_shadows/mobile/screen_space_shadows`).
- Mobile: light spreads under skin, wax and other surfaces with `subsurf_scatter_enabled` (`rendering/environment/subsurface_scattering/subsurface_scattering_quality`), as on Forward+. It costs nothing while no such surface is in view. With MSAA it needs a device that resolves depth.
- Shaders can pass screen, depth and normal-roughness textures to their own functions with XR on. `textureSize()` of these gives their size there too.
- `BERLENGA_GPU_WAIT_MS` also prints `QUEUED CALL` lines (a long server call another thread queued, and the call that ended up running it) and `UPLOADS` lines (the server calls and nodes behind a frame's large uploads).
- `BERLENGA_FRAME_CPU_STATS` names the two steps after the draw, so a wait in a `frame_post_draw` listener is told apart from the frame's own bookkeeping.
- `GPU WAIT` lines also time the driver's own blocking calls: allocating and freeing blocks of memory, and submissions (Vulkan).
- Performance counter `normals_surfaces_offered`: the ground's surfaces in a depth pass that writes normals, beside `normals_surfaces_color`, those of them drawn from their pages.
- `GPUParticles3D.active_amount`: simulate, draw and trace only the first N particles, changed at any time without a restart.
- Path tracing: partitioned top-level acceleration structures (`rendering/pathtracing/partitioned_tlas`, Vulkan `VK_NV_partitioned_acceleration_structure`, off by default for now): each frame rebuilds only the partitions whose instances changed. Partitions follow how many instances stand on the ground (`partitioned_tlas_partition_instances`, `partitioned_tlas_zone_size`), and records written on the GPU (tetrahedral cages, instanced MultiMesh copies, grass at rest) get partitions of their own.
- On phones, a render pass's geometry work runs while the pass before it is still shading, unless it reads that pass's result: attachments and textures now hold back only the fragments. Frames are unchanged. Setting `rendering/rendering_device/pass_overlap` (on)
- Path tracing: `BERLENGA_PT_LEAF_COUNT=N` also prints `RT_PATH_COUNT` (path segments, hits, sky rays, points lit in gas, haze and water) and `RT_SKY_RAY_COUNT` (which rule left a sky ray out). (#1157)
- Path tracing: a project can ship a list of its pipelines, so a player's first launch builds them behind the loading screen instead of during play. Play through the project with `--record-pathtracing-pipelines`; exports include the list (`rendering/pathtracing/precompile/project_list`). It serves any GPU and stays valid across engine versions.
- `RenderingServer.get_perf_feature_counters()` returns what each speed-up did in the last frame (instances culled, path tracer slots kept, micromaps in use, shadow views masked, the sky's compute version, radiance cache cells ready, async compute groups, streamed texture memory), and the grass and landscape benches print it as a `PERF_FEATURES` line after their timed frames.
- `RenderingServer.get_perf_feature_counters()` also counts how often kept sun and lamp shadows are reused, sun cascades drawn of those planned, culling jobs shared by cascades, cut-out draws without a second test, plants the colour pass leaves out, the sky's turns, effects left out of a draw, plant updates run in batches, the path tracer's lighter hit shaders, the surfaces its shadow rays take as solid, plants drawn at a coarser level or cut at their own distance, plants whose motion comes from one `vertex()` call and the ground pages held.
- The Mobile test scene (`docs/bench/mobile_smoke`, `--measure`) reports what each speed-up did in every shot, on a phone too.
- The meadow bench waits for the grass's far colour bake before it times frames.
- Rendering: `RenderingServer.get_perf_feature_counters()` tells how much of its work more of the speed-ups reach: shader reordering, opacity micromaps, grass patches, plants joined for ray tracing, kept sun shadows, thinned grass shadows and the ground's baked pages.
- Tools: `tools/perf_reach.py` fails when a speed-up that is on reaches less than it should in a benchmark's log.
- `physics/physx_3d/hair/strands_per_pixel_scale` multiplies `PhysXHair3D.lod_strands_per_pixel` for every hair: 0.5 on phones, so hair that doesn't fill the screen draws about half its strands there (#1052)
- `OS.shell_share_file()` hands a file to the share sheet of an iPhone or an Android phone.
- `RenderingServer.set_frame_profiling_enabled()` turns on GPU times for each part of a frame from a script, in exported games too.
- A workflow that runs a bench scene on real phones in Firebase Test Lab's free plan, by hand only: times for each feature, ten minutes of heat, memory, and the pictures against the desktop's. It signs in without a stored key, refuses a project with billing and stops at the plan's five tests a day.
- `tools/phone_test.sh` runs a bench scene as an Android app, in the iPhone simulator or through Metal on a Mac, and brings back its stills, a report (times, draws, triangles, memory) and its log. Two workflows run it on free machines with the commit's own engine.
- `docs/bench/mobile_smoke --measure` and `--heat=SECONDS` write that report: every feature between two plain shots, then the costly one for as long as asked.
- `PhysX.get_compute_kit_counts()`, `PhysX.get_hair_card_counts()` and `PhysX.get_soft_body_counts()` (#1008)
- PhysX: the CPU PhysX SDK, Blast and Flow build for macOS (arm64 and x86_64) with `build_physx.py --platform macos`, and the macOS editor and templates ship the PhysX module.
- PhysX: the CPU PhysX SDK, Blast and Flow build for Android and iOS (arm64) with `build_physx.py --platform android|ios`, and the PhysX module builds into the Android and iOS templates (no GPU physics there; Flow runs where the GPU supports its shaders) (#624).
- RenderingDevice: `SUPPORTS_STORAGE_IMAGE_WITHOUT_FORMAT` feature (#624).
- PhysX, Blast and Flow in Android x86_64 (emulator) and iOS simulator templates.
- `physics/physx_3d/water/caustics_map_size` (2048, 512 on phones): the size of the water's caustics map.
- Self-checking phone scenes: `docs/bench/phone_physics`, `phone_cloth`, `phone_fluid`, `phone_water`, `phone_lens`, `phone_physx`.
- `rendering/gpu_driven/prepass_compute_raster` (off by default): the camera's depth pre-pass draws swaying plants' small triangles in a compute pass as well, both phases of its occlusion culling, trees drawn by clusters included. Needs `rendering/forward_clustered/visibility_resolve_multimesh` (#932).
- Path tracing: the parts of a plant drawn as mesh parts under a MultiMesh are traced as one acceleration structure, one top-level instance a plant instead of one a part whose boxes all overlap, resting or swaying, its leaves and wood together where their materials cull the same faces (`rendering/pathtracing/merge_plant_parts`, on by default).
- `VegetationField3D.get_stream_tiles()` (the tiles that stand) and `get_stream_ground_stats()` (how often tiles share the ground they are placed over).
- `PollenCloud3D.min_optical_depth`: pollen too thin to see is no longer simulated.
- Lost devices: where the driver reports the address a shader read, the error names the buffer that holds it, the buffer that held it before it was freed, or the nearest ones (all but release templates).
- `BERLENGA_PT_CHECK_ADDRESSES=1` checks every buffer address the path tracer's hits can read against the live buffers, each frame, and prints `RT_BAD_ADDRESS` for each one that is wrong (all but release templates).
- Path tracing: a limit on the memory of new acceleration structures per frame, nearest first (`rendering/pathtracing/blas_build_memory_budget_mb`, 0 picks it from the GPU's memory). After a camera jump far geometry appears over a few frames instead of all at once.
- Shader built-ins `RAY_CHEAP_HIT` and `NEEDS_FULL_HIT`: a material can give the path tracer's camera rays a cheaper build of itself and send the hits it cannot shade to the whole shader (`rendering/pathtracing/cheap_camera_hits`, on).
- Path tracing: custom shader (ShaderMaterial) `texture()` calls read the mip level of the hit's ray cone, as raster reads it from screen derivatives, instead of the full-resolution level at every distance. The coordinate is traced back to `UV`/`UV2` through uniform scales, `fract()` and `mod()`; other coordinates keep the full-resolution level. Setting `rendering/pathtracing/custom_shader_texture_lod` (off). Texture Mip debug view covers custom shaders. From NVIDIA's path tracer branch, driven by Berlenga's anisotropic cones.
- `BERLENGA_EMPTY_TRACE=1` makes ray tracing pipelines of empty shaders, to measure a path traced scene's processor time on a software Vulkan driver.
- `TERRAIN_VT_STATS=1` prints a `GROUND_HITS` line: how many of the path tracer's camera hits lie on the ground around a character or on the landscape, and what each drew from (its page, a page with stones or prints on it, a coarser one, none, or the material mixed at the hit).
- `rendering/pathtracing/transparent_lighting/bounce_block`: how many cells of the transparents' light grid share a ray for the sky and bounced light (one ray a cell by default).
- Path tracing, for timing only: `BERLENGA_PT_RAY_COST` times the frame's rays with almost no shader work, and `BERLENGA_PT_HIT_WORK` cuts the hit shader short, to tell what the acceleration structures cost from what shading costs.
- Path tracing: `rendering/pathtracing/sky_ray_by_share` (on) traces the sky's visibility ray at the surface the camera sees only as often as its share of the point's light calls for: always in the shade, seldom in the sun. The average image is unchanged.
- Path tracing: `rendering/pathtracing/specular_filtering` (on by default) widens specular lobes by the normals a sample's footprint covers on curved geometry (geometric specular antialiasing on ray cones), as raster's screen-space roughness limiter does.
- Path tracing: with shader execution reordering, shadow rays that filter through grass blades and leaves run in groups of their own, so the other rays do not wait for them (`rendering/pathtracing/ser_thin_shadow_hint`, on). It applies to inline shadow rays, and to traced ones with `rendering/pathtracing/thin_shadow_light_by_material` off. The image is the same.
- Path tracing: `BERLENGA_PT_THIN_SHARE_MIN` (environment, for measuring) lets `rendering/pathtracing/thin_shadow_ray_share` go below 0.05.
- Quality levels draw fewer plants: `RenderingQuality`'s vegetation group thins undergrowth and grass at Low and Medium (`rendering/vegetation/undergrowth_density`, `rendering/vegetation/grass_density`), further on Mobile. Trees keep their places; `PlantSpecies.density_scaling` opts a species in or out.
- Path tracing: on GPUs with shader execution reordering, a bounce that the radiance cache ends never starts the surface's hit shader (`rendering/pathtracing/radiance_cache_before_hit`, off until timed on hardware). The image is the same.
- The performance report counts where first bounces go: ended before the hit shader, ended in it, too near for the cache, training it, or left out by `rendering/pathtracing/bounce_ray_rate`.
- Path tracing: plant ray cards, a level between a plant's parts and its three far planes. `PlantGenerator.add_ray_cards` cuts the parts into a tree of oriented boxes (NVIDIA's ommlod, from the RTX Mega Geometry forest demo) and bakes each box's leaves onto three crossed cards; trees build them by default. `ArrayMesh.ray_cards`, `RenderingServer.mesh_set_parts_ray_cards`, `rendering/pathtracing/mesh_lod_ray_cards`. Acts with `rendering/pathtracing/mesh_lod`.
- Real places from open survey data: `tools/survey/swisstopo_import.py` and `swisstopo_backdrop.py` turn swisstopo and FOEN open data into heights, a lake bed, surface classes, surveyed trees by species, hay fields and road paint, and `docs/bench/real_place` draws them.
- `BERLENGA_SERVER_SYNC_STATS=N`: names the main thread's calls that waited for a server on its own thread, and their callers.
- Path tracing: `RenderingServer.mesh_set_rt_bone_parts()` groups a skinned mesh's triangles by bone into parts, each traced from one shared acceleration structure in the bind pose. Rigged plants that rest for the vertex capture budget are traced as their parts posed at their bones (MultiMesh instance bones), so they keep swaying in the path tracer without a capture. TreeWind3D sets it on its rigs.
- RoadRelief3D: background_build makes a road's surface on a worker thread, for streets built ahead while the game runs (is_building(), built).
- Path tracing: `rendering/pathtracing/rr_albedo_guide_flatten` fades DLSS Ray Reconstruction's diffuse albedo guide toward grey where one pixel covers more than a leaf (2 to 15 cm of world), as NVIDIA's RTX Mega Geometry forest demo does, to steady sub-pixel canopy. Off by default.
- Environment variable `BERLENGA_RT_LIBRARY_LOG`: one line per ray tracing pipeline library the driver builds, with its time, shaders, specialization constants and SPIR-V hash, to tell changed shaders from pipeline cache misses.
- `RenderingServer.get_perf_feature_counters()` reports ray-traced GI: frames gathered and fallen back, blocks lit, missed and converged.
- PhysXWaterSurface3D: on phones, shader settings that keep still become constants in a second shader compiled in the background, so a pixel no longer pays for features the scene doesn't use (`physics/physx_3d/water/settled_uniforms`). (#1173)
- `--record-shaders` adds the shaders a play-through uses to the project's list (`rendering/shader_compiler/shader_cache/project_list`), and the exporter's shader baker compiles that list too. It covers shaders written at run time, such as those of terrain, grass and skies, which players' devices compiled before. The option also records path tracing pipelines.
- `ShaderMaterial.set_shader_when_ready()` and `Shader.set_code_when_ready()` change a shader during play without a freeze: the old one stays on screen until the new one is compiled, raster and path traced.
- `RenderingServer.shader_prepare_for_mesh()` compiles what a mesh needs before it is first shown.
- `rendering/lights_and_shadows/directional_shadow/far_cascades_measured_turns` (on): the sun's shadow cascades kept between frames are drawn in the frames with the most room, by the GPU's times, so that frames take the same time. How often each is drawn is the same (#951).
- Path tracing: `rendering/pathtracing/shared_hit_lighting` (off): on devices with shader execution reordering, paths' hits evaluate their material in its own shader and are lit by one shader for all materials.
- 2D polygons, circles, antialiased lines and triangle arrays share a few large buffers, so canvas items redrawn every frame no longer make and free buffers for each shape. Setting `rendering/2d/batching/shared_polygon_buffers`, on by default; Forward+ and Mobile.
- `BERLENGA_FRAME_CPU_STATS` prints `queued_calls`, the server calls the render thread runs between frames.
- `BERLENGA_FRAME_CPU_STATS=N`: every N frames, prints where a frame's CPU time goes (physics, process, frame setup and its steps, viewports, the wait for the GPU) and which shaders, parameters and nodes made materials and instances update.
- Spot and omni lights draw what moves in their shadows in one pass over all of their faces, and a mesh that several faces see is one instanced draw. Scenes where many lamps light many moving objects record fewer than half the shadow draws. Setting `rendering/lights_and_shadows/positional_shadow/single_pass_lamps`, on by default; Forward+ only.
- `BERLENGA_SKIP_GPU=1` leaves out raster draws, 2 compute dispatches too, to measure a scene's processor time on a software Vulkan driver.
- Clouds: the screen's rays of two frames are marched together every second frame, the sky reflection's in the frames between (`rendering/environment/sky/alternate_frames`, on by default). Each pixel is drawn as often as before.
- Forward+: clouds hidden behind the ground are no longer marched every frame (`rendering/environment/sky/skip_hidden`, on by default), in raster and path traced views (#731).
- `rendering/environment/sky/specialized_compute` (on by default) and the shading language's `hint_specialize`: a sky shader's compute passes get a second, smaller version with the hinted uniforms fixed at their defaults, used by itself while a material keeps them there. The image is the same (#701).
- `WeatherSkyMaterial.cloud_merged_march` (on by default): the cloud march and its lighting share one loop and one copy of the cloud density. The image is the same (#701).
- Path tracing: `rendering/pathtracing/opacity_micromap_2state_sky_visibility` (off) traces the sky light's visibility ray with two-state opacity micromaps, as the bounce ray it stands in for, so alpha-tested foliage runs no any-hit shader for it.
- The smoke shadow pass shows its GPU time in the profiler, and docs/bench/smoke_shadows times each smoke shadow mode in one launch (#670).
- Soft shadows from particle smoke on the Forward+ and Mobile renderers: `GeometryInstance3D.transmittance_shadow_density` and `rendering/lights_and_shadows/smoke_shadows/*` (one layer or Fourier opacity map), off by default (#601).
- `SmokeMaterial3D`: six-way lit smoke and fire flipbooks (lit from every light's and the sky's direction), and the `SIX_WAY_RTB` and `SIX_WAY_LBF` spatial shader built-ins (#601).
- The Mobile renderer reads `PhysXFlow3D.cast_shadows`, so simulated gas shadows the scene there too (#601).
- `RenderingServer.global_shader_parameter_set_region()`: tells the path tracer which part of the world a global shader uniform's field reaches, so surfaces outside it keep their traced geometry when it changes.
- `RockField3D.request_obstacles()`: asks for the stones over a rectangle and has them placed on worker threads.
- `StreetWater3D.shift_frame()`: a street that slides past and wraps to its next stretch keeps its water, waves and all (#756).
- `rendering/lights_and_shadows/directional_shadow/receiver_plane_bias` (Forward+, off): the sun's soft-shadow taps compare at the receiving surface's own plane, removing the fine self-shadow speckle on faces turned from the sun.
- TerrainMaterial3D: a surface class map (an index image over a world rect) maps each class to a natural layer or to one of four sealed surfaces (asphalt, paving, gravel, concrete, at measured albedos), blended with the layers' height blend; an optional tint map colours them; plant fields grow on each surface by its own share (`surface_class_map`, `surface_classes`, `<surface>_plant_share`).
- VegetationField3D: a PlantSurvey resource of known plants (position, height, optional crown and kind) placed as the nearest variant scaled to the height, with the generated pattern keeping clear of them; a complete survey stands in for the field's generated trees in its area (`plant_survey`).
- Landscape3D: breaklines (TerrainBreakline: a polyline with a top and bottom height) cut the near chunk levels along the line and draw the wall between as its own face with its own material, in the collision and in `get_height` too (`breaklines`, `breakline_levels`).
- TerrainMaterial3D: drawn lines (TerrainMarking: road paint and joints as polylines with a width and dashes) baked into a two-distance field that keeps edges and dash ends sharp from a few centimetres a texel (`markings`, `marking_texel`).
- `Landscape3D.get_stats()` counts which shader drew the ground's pixels; the landscape bench prints it (`GROUND_PIXELS`).
- Terrain: the ground layers' scans displace the ground on tessellated draws, raster and path traced alike, by each scan's own relief range (`TerrainMaterialLayer.displacement` / `displacement_midlevel`, read from the scan set's `displacement` and `midlevel` keys), band-limited to the dice spacing (`TerrainMaterial3D.relief_displacement`, off).
- Tessellated displacement: a shader that declares its most relief with `uniform float displacement_max` has it eased out and no longer tessellated where it spans under a pixel, in raster and path tracing (`rendering/pathtracing/displacement_fade_start_pixels`, `displacement_fade_end_pixels`). `TerrainMaterial3D` declares its scans' own. Such a surface is also split more coarsely outside the view, where only its shadows and reflections show (`rendering/pathtracing/displacement_off_view_scale`).
- Shaders: `DISPLACEMENT_SPACING` on raster dice draws too (shadow views take the camera's), and `BAKE_OUTPUT4` (a float) in the bake pass.
- `RenderingServer.get_perf_feature_counters()` counts the ground pages baked and the frames with the full budget.
- Path tracing and raster: surfaces whose shader writes `DISPLACEMENT` are diced finely every frame (`rendering/pathtracing/tessellated_displacement`), with a rate controller that holds the dice rate while the needed triangles stay within the budget band.
- `render_mode thin_shadow_caster`, for surfaces a pixel or two wide such as grass blades. Contact shadows (`directional_shadow/screen_space_shadows`) take them to be one pixel deep, so a blade draws a line on the ground and no longer a black wedge; every other surface keeps `screen_space_shadows_thickness`. A directional light's shadow pass moves them towards the light by the shadow bias its receivers apply, so casters shorter than the bias keep their shadows. GrassField3D's blades and PlantGenerator's herbs use it: short turf shades its ground again.
- Path tracing: `rendering/pathtracing/thin_shadow_light_by_material` (on): shadow rays run no shader at grass blades, tree leaves, bamboo and herbs; the light those let through is read from their material, and a ray goes on past one by that chance.
- Path tracing: grass blades and herb leaves are opaque to the ray tracing hardware, and a quarter of the shadow rays still measures the light they let through (`render_mode rt_thin_caster`, `rendering/pathtracing/thin_shadow_ray_share`, 0.25; 0 at start-up is the old way).
- Grass bench: `--go` and `--leaf-pixels=N` shot keys, and the texture mipmap bias per shot, to compare falling leaves across render scales in one launch. `--go` also keeps wind, clouds and leaves moving through the timed frames, which stood still before.
- `ArrayMesh.cluster_lod`: turn off the cluster LOD hierarchy for a mesh whose own levels of detail keep their area, as foliage does; saved with the mesh.
- `BERLENGA_FRAME_CPU_LONG_MS=N` prints what each frame over N ms did: its parts, its costliest nodes and its costliest render passes. `BERLENGA_FRAME_CPU_STATS` also names the costliest nodes.
- The landscape bench can walk its camera through the timed frames (`--time-walk`).
- Landscape bench: `--go` lets the weather run through the timed frames; without it they are timed with the weather held for the still, as before.
- Releases have version numbers, starting at 0.1.0, and are published only for a version tag. The editor shows its version, a release only accepts its own export templates, and the update check compares versions ([docs/RELEASES.md](docs/RELEASES.md)).
- The performance report says how many MultiMesh surfaces the visibility resolve was offered and why any were drawn forward (`resolve_offered`, `resolve_left_surface`, `_instance`, `_material`, `_waiting`, `_buffers`). The grass bench prints the report after `--raster-time` too.
- `rendering/forward_clustered/visibility_resolve_multimesh` (off by default): the Forward+ colour pass shades MultiMeshes, plants moving in the wind included, from the depth pre-pass's triangle IDs, one draw per material over the screen tiles that show it, instead of drawing their triangles a second time.
- PhysXRiver3D: `may_hold_water_in()` tells whether a box may hold any of the river's water.
- Water: measured water types on water surfaces and rivers (`water_type`): Jerlov sea types, turbid coastal, clear spring, tannin river and blackwater swamp, with a sighting range for each (#625).
- Materials: wet skin from rain and wading (`BaseMaterial3D.wetness_body`, `PhysXSkinWetness3D`), drying by evaporation, in raster and the path tracer (#625).
- Water: light shafts through the waves in the raster underwater medium (`underwater_caustic_shafts`, off by default), and in the path tracer (`rendering/pathtracing/caustics_volume`, off by default) (#625).
- Water: `PhysXWaterBubbles3D`, air bubbles from moving bodies, entries, propellers and breath, sized and rising by measured bubble physics; in raster they reflect the water's light and the sun as a glint (#625).
- Ground: `GroundDecalScatter3D` and `GroundDecalSet`, street marks placed where they gather on a road: oil strips, wheel-path cracks, kerb grime, inlet grates, lane joints (#625).
- The landscape and grass benches print `WORLD_STEP` lines: how many leaves and seeds moved, how often and in what time, and how many river lookups were refused at once. (#972)

### Fixed
- Adaptive variable rate shading (off by default): a tile that was shaded coarsely can go back to full rate when its detail asks for it. It stayed coarse.
- Leaves and needles with alpha to coverage no longer show pinholes: the depth prepass and the colour pass draw them by the same clusters. Surfaces with a soft `depth_prepass_alpha` edge draw without clusters in both.
- Blended surfaces no longer vanish from the alpha pass when a surface that writes motion vectors (`alpha_motion_vectors`, such as strand hair) is on screen: a render pipeline may now leave some of its pass's colour attachments unwritten, and those attachments are write-masked.
- Android: the engine's threads have 8 MiB of stack, as on a desktop, instead of Android's 1 MiB. A very long shader could overflow it inside the graphics driver's compiler and end the app.
- `build_physx.py` can build the PhysX SDK for one platform in a folder that already holds another platform's libraries without the sources.
- Copies of one plant no longer swing their branches and flutter their leaves in step: each plant offsets their phase.
- `StreetWater3D`: after a new `resolution`, `cell` or frame, `get_depth_at()` no longer reads a map of the old window (#819).
- `GPUParticlesCollisionHeightField3D`: the cached still layer is not kept while a mesh in it has no buffers loaded yet, which left a hole in the collision (#819).
- Path tracing: the cache resolve takes a GPU timestamp only in timed frames (#819).
- Headless runs: a texture that is updated reads back as last written, not as first made.
- GroundSurface3D: a loose stone sinks into soft mud and ploughs it again; near a hidden stone, or on the next terrain tile, it stayed on top.
- Landscape bench: a later shot of `--shots` waits for the plants round its own camera
- The landscape bench's timed walks stream grass and plants as play does, no longer in the stills' mode; `REALTIME_WALK` prints the plant tiles at both ends.
- Android: an app no longer ends while several large shaders compile at the same time. The graphics driver's compiler could use up the memory maps an app may have, so on phones their pipelines are now made one after another.
- Path tracing: a texture freed while the bindless texture table was waiting for its rebuild after a streaming swap no longer fails the table every frame (the path tracer never got its textures and scenes never settled); its slot reads the default texture instead.
- LeafFall3D: small blown leaves no longer vanish at low render scales: each is drawn at least a pixel wide, and as many fewer of them as keeps their cover and shine (`min_pixels`).
- Terrain breaklines: walls that bend sharply have no gaps at their corners, and the ground beside a corner stands on its own side.
- Survey import: steep slopes and most cliffs are no longer taken for walls. Data imported before keeps its old walls until it is imported again.
- Meshes read back from the graphics card while a scene runs, such as by plant generators and the world cache on worker threads, no longer make the frame wait for every frame in flight: they are copied on the card's transfer queue, beside the frame.
- Path tracing: far swaying plants traced through tetrahedral cages were torn: the cages took the thinning of their leaves with distance for wind. They also need far fewer instances now.
- Path tracing: a MultiMesh with neither colours nor custom data, traced with a `ShaderMaterial`, could lose the GPU device while a tet cage was animated in the same frame (with `rendering/pathtracing/tet_cages`, or without it once plants pass `rendering/pathtracing/vertex_capture_memory_budget_mb`). Its hits read an address from a table word that nobody had written.
- Path tracing tetrahedral cages: a cage adds TLAS geometry rows only for the levels its copies trace, not every level of every caged surface, and copies that are neither in view nor shadowing it pick their cage level as if `rendering/pathtracing/tet_cage_lod_off_view_scale` (default 8) times farther. This removes most of the render-thread cost of `rendering/pathtracing/tet_cages`.
- Windows: two callables made with `callable_mp()` to the same method of an engine class with several base classes compare equal, so `is_connected()` finds such a connection and connecting it again no longer prints "already connected" errors (rivers that flow into another river did on every rebuild).
- Path tracing: the camera cut-out (`BaseMaterial3D.camera_cutout`) no longer leaves stripes where a surface lies close behind one that opens, and passes up to 32 surfaces along a camera ray instead of 4 (#750).
- 2D: changing a canvas shader's code while its pipelines were still compiling in the background hung the engine, on every RenderingDevice renderer.
- 2D: changing a canvas shader's code no longer leaks the old code's shaders, with an error about the render thread for each.
- 3D (Forward+): changing a shader's code waits for the old code's pipelines first, so none is built from settings that are half old and half new.
- Volumetric fog: changing a fog shader's code no longer frees one of its pipelines twice, with an error for each edit.
- `PhysXCloth3D` that stops between two physics steps of a frame (simulation switched off, tree paused, node disabled) is drawn where its last step left it, not one step behind (#937).
- Mesh cluster builds (cluster culling, cluster LOD, software raster vertex lists) now attach on every frame, including frames that draw no 3D. Before, a loading screen with 3D off held every build, and the scene's cluster buffers then arrived during the first measured frames. This read as video memory that kept growing.
- Path tracing: a mesh whose cluster hierarchy or pages are dropped (`mesh_set_cluster_lod()`, `mesh_set_cluster_foliage()`) is no longer traced from the freed levels by instances that stay still.
- Path tracing: static copies kept the first cluster LOD level they got (full detail while it loaded), whatever the camera did afterwards.
- Path tracing: cached cluster LOD levels no longer expire while static copies still trace them.
- Geometry streaming: quantized positions work with `gpu_page_clas_records` off.
- Path tracing: a mesh whose cluster hierarchy finishes building after its instances got persistent slots traces the hierarchy's levels (and its streamed pages) from then on. Before, still instances kept tracing full detail.
- Path tracing: cached cluster LOD levels built as plain BLASes (cluster acceleration structures off on a device that has them) no longer free each other's BLAS between instances, which skipped path tracing every frame.
- Skeleton3D: `get_bone_global_pose_no_override()` returned an old pose after `get_bone_global_pose()` had been read for the same bone in the same frame.
- Compatibility renderer: the far directional shadow cascades no longer vanish on every other frame with `rendering/lights_and_shadows/directional_shadow/far_cascades_every_other_frame` on.
- PhysXWaterSurface3D: the map of rocks for the foam, the lee and the wave impacts is worked out on a worker while the camera moves, and water far from the camera makes none.
- WeatherMap3D: with drifting clouds that change, one frame every three seconds was several milliseconds longer. The map of the cloud cover is now worked out ahead of time on one worker instead of on all of them at once. (#1017)
- WeatherMap3D: the clouds' cover map goes to the GPU from its worker; every three seconds it had cost one frame a few milliseconds of the main thread (#1126).
- `PhysXCloth3D` and `SoftBody3D` no longer smear under TAA, the temporal upscalers and the path tracing denoisers: their own movement was missing from the motion vectors.
- Headless: a mesh surface's updated vertices, attributes, skin and indices are read back as set. They kept their first values.
- Path tracing: hollow ground and other hollow meshes no longer show whole black triangles where the light grazes them.
- `Landscape3D`: a crater's lip shades as a rounded crest instead of a zigzag along the grid.
- `TerrainMaterial3D`: soil turned by a height edit covers the crater's bowl and walls (no grass patches left on them), and its scorch is soot without a wood fire's white ash. Grazing terracettes, rain gullies, slumps and rock ledges stay off it.
- `TerrainMaterial3D`: grazing terracettes are drawn where collision and grass have them. Away from the landscape's first chunk they were laid out from a position offset twice, so they missed the soil depth and the turned soil under them.
- `BakedBoneAnimation.bake()` follows clips that move the skeleton's node, and works outside the scene tree.
- Animated crowds: a bake with one bone no longer draws every figure in the same place on Forward+ and Mobile, and meshes with eight bone weights keep their shape.
- Animated crowds keep playing in low processor mode.
- `BakedBoneAnimation.bake()`: a clip without a track for a bone no longer takes that bone from the clip before it.
- Animated crowds: poses between baked frames follow a curve, and bakes default to 60 frames a second, so close-ups match a live skeleton.
- `PhysXWaterSurface3D` and `PhysXRiver3D`: water no longer vanishes at the edge of the view when a raised `water_level`, the tide, a high swell or live water lifts it out of its culling box.
- MultiMesh culling clears its counts with one command a view, not one per MultiMesh, each waiting for the one before.
- The foam behind a breaking shore wave starts at its crest, not in a hard line half a wave behind it (#1040)
- Direct3D 12: the graphics device is no longer lost when `rendering/rendering_device/pass_overlap` meets a texture written slice by slice, such as the glow's (#1151).
- Direct3D 12: lights cast shadows again. The kept shadow maps asked for unordered access beside depth, which Direct3D refuses, so no shadow map was made.
- Direct3D 12: variable rate shading takes effect. The rate image was never bound, was created as a render target (not allowed for a rate image), and was laid out in 8x8 tiles on devices with 16x16.
- Direct3D 12: MultiMeshes are culled with the shaders the device can run. The shared cull reads buffers by address, which Direct3D shaders can't, so its pipeline failed at every start.
- Direct3D 12: clearing a part of a buffer works from any 4 byte offset. The clear made a raw view, which must start at a multiple of 16 bytes.
- Direct3D 12: a pipeline's depth bias is no longer set and then zeroed.
- `Viewport.vrs_texture`: the documented colors give the documented rates. `#555500` shaded at 1x1 instead of 2x2 and `#aaaa00` at 2x2 instead of 4x4, on every driver.
- Path tracing and raster tessellated displacement: only surfaces whose triangles span more than the dice rate on screen are diced, and the dice meshes' copied base triangles count against `rendering/pathtracing/displacement_triangle_budget`. A large terrain no longer makes a dice mesh for every chunk in view (several GB of video memory).
- Path tracing: ground split for displacement no longer shows a dark facet on hollow slopes under a low sun.
- Path tracing: displaced relief keeps its full shadows under a low sun; part of them was lit before.
- Vulkan: pipelines that discard every primitive, such as path tracing's vertex capture, no longer carry a fragment stage, which the specification forbids.
- Large meshes with no LODs whose material builds their shape in `vertex()` (heightfield grids, water, snow, cloth) are no longer simplified by the cluster LOD, which collapsed them. `RenderingServer.mesh_set_cluster_lod(mesh, true)` keeps the LOD for a mesh the material only sways.
- Tessellated displacement: diced copies of a large MultiMesh drew at other copies' places in raster (the GPU cull list was read by record), and ignored `DISPLACEMENT_SPACING`; both match path tracing now.
- Tessellated displacement: dice meshes are freed once nothing displaces in view, a second view in a frame no longer resizes the first one's, each path traced view keeps its own set of diced copies, and ground out of view no longer coarsens the ground in view.
- Path tracing: motion vectors come from the surface seen, not from what its first bounce hits.
- `TerrainMaterial3D`: grounds using a class map's surface slots (asphalt, paving, gravel, concrete) compile again, and their scans add to the relief.
- Tessellated displacement: a MultiMesh with instance bones or a baked animation is no longer diced (its records are bones, so copies were taken from the wrong ones).
- RenderingDevice: a download whose callback asks for the next download no longer hangs or returns nothing useful.
- Dynamic resolution: when it is on and can't run, the log says why from the first frame (a held frame's reason, or "DYNRES off: ..."), not only after a scale change (#678).
- Mobile: dynamic resolution (`rendering/scaling_3d/dynamic_resolution`) switched on or off while the game runs takes effect at once with FSR 1 or GSR 1 at 3D scale 1. It used to wait for the next resize.
- Forward+: small dots of sky in the crowns of trees near the camera. The depth prepass drew a mesh's shadow mesh at a level counted on the mesh itself, also where the shadow mesh has levels of its own (#1044).
- The count of what the compute rasterizer left to the hardware in the shadow maps read the level of another mesh, with errors in the log (#1044).
- A cached far cascade kept from the last frame starts over at its turn when the light changed in between. The change was marked as handled by the cascades drawn that frame.
- Path tracing: mesh parts traced as one capture of every plant read each plant's own transform in the hit (`ASSEMBLY_MATRIX`, vertex() space).
- VegetationField3D: dark flat boxes no longer stand among the plants. A streaming field drew them over plants that were still there; a populated field now draws plants past their range as leaf-like triangles about four pixels wide
- VegetationField3D: the far shell is built on worker threads as the camera moves, no longer in the frame.
- TerrainDataMap3D: a new bake no longer replaces the data while plants still being placed on workers read it (`bake_applying`).
- WorldContracts: a ground that leaves while plants are being placed no longer changes the list their workers read.
- Far trees and plants drawn as pictures are lit from the side the sun is on, whichever way each one is turned; some stood nearly black beside lit ones of the same kind. Their depth also follows each plant's own turn and size.
- Crystal faces on scattered rocks tilt with the rock.
- Reading a mesh surface back (`RenderingServer.mesh_get_surface()`, `ArrayMesh.surface_get_arrays()`) waits for the GPU once instead of once per buffer and level of detail.
- Path tracing: a grass tile written on the GPU and traced from its rest variants is no longer read back to the CPU, which stopped the renderer once per new tile and kept a second copy of its records.
- Path tracing: the first traced frame of a view (path tracing switched on, a new SubViewport, a resized window) is no longer black.
- `--fixed-fps`: a scene now starts after the same number of drawn frames on every launch, however fast it loads, so wind and other `TIME`-driven motion match from launch to launch. The boot splash used to draw one frame more or less while the scene loaded.
- `PhysXFlow3D` runs on phones whose GPU allows compute workgroups of 512 threads, as Arm's Mali does; it asked for 1,024 and drew puffs there (#1025)
- PhysXFlow3D: with combustion off, hot gas rises (buoyancy) and cools (cooling_rate) as documented; both did nothing, so the smoke of smouldering ground and burnt-out buildings rises with its heat now (#780).
- Flow smoke runs again on Mesa's software Vulkan driver, which had it off since half floats were reported unsupported there.
- SmokeMaterial3D: distance fog and a faint mirrored sky were added over the clear part of every card.
- Thin things behind or in a clear screen-space liquid no longer break into dashes: the bend grows with distance behind the surface and ends on what is there (#1020)
- Compatibility renderer on Windows: its NVIDIA settings go to the driver profile that applies to the executable, instead of one found by the project's name (#696).
- DLSS Frame Generation and Reflex with a separate render thread: the render and present markers name the frame being drawn, not the next one (#760).
- Compatibility: the motion vector shader (XR frame synthesis) compiles again for `StandardMaterial3D` and for custom shaders whose functions read uniforms, `TIME` or the screen and depth textures.
- `--gpu-profile` left out the work recorded between a pass group's marker and the next pass, so its lines could add up to less than the total. That work now has its own "(unnamed, ...)" line.
- Indirect draws and dispatches now see the counts written earlier in the frame when they sit in a buffer the same pass also reads or writes.
- The editor and exports no longer stop with "Command can't have itself as a dependency" when the Mobile renderer runs on a PC, whose sky reflections have several layers.
- Exporting with the shader baker no longer reports a full disk while writing its list of cached shaders, and keeps that list for the next export.
- Grass: no more hard-edged light and dark patches in short turf. Blades of a clump no longer all face one way, and neighbouring clumps grow into each other.
- GrassField3D: a tile keeps what it knows of the ground under its undergrowth's shade (undergrowth_field) between its fills, and marks of the last flood are no longer looked for on ground far above any wave. New performance counters `grass_shade_grids`, `grass_shade_grids_kept`, `grass_flood_maps` and `grass_flood_maps_dry`.
- GrassField3D: blades stand on the ground's new heights after TerrainDataMap3D has baked it again.
- Grass: the far shell leaves keep-out areas and run-time ground edits bare, and follows them when they change.
- Grass: the far shell leaves openings in the terrain (cave mouths) bare too, follows an edit at its tiles' borders, and builds changed path tracing stand-ins over several frames instead of all in one.
- Grass: with several fields in a world, an edit no longer lets one field drop another's path tracing stand-ins, and a stand-in whose ground was bare is linked to all its tiles once grass stands there again.
- The ground's colour shader no longer loses early depth tests to its virtual texture page feedback, so ground hidden behind other ground is not shaded. Page requests now come from visible ground only.
- Single black pixels at the lips of cliff ledges on ground read from the page cache.
- Raster ground: faces that lean over their own foot, such as the undersides of fallen blocks, were pure black. They now take the sky and sun light the ground round them reflects.
- Raster ground: the hills' sky occlusion no longer darkens the light of ray-traced GI, SDFGI, lightmaps and probes, which hold the hills already.
- Ground page cache: a small `rendering/terrain/virtual_texture/cache_pages` (8, which the setting allows) could never come into use, because the coarsest level alone needed more pages than it holds.
- Under an upscaler the ground asked for other pages than those baked for it, so much of it ran the full layer blend.
- Terrain pages no longer trade places in a full page pool while the camera is still, which baked up to ten pages every frame: a page takes another's place only once the pixels it missed cost more than its bake.
- `GroundSurface3D`: the ground drawn round its target was culled in raster, showing the lowered terrain under it, when its heights changed while the target stood still (a height source set or ready later, an edit under it).
- `GroundSurface3D`: from high over a steep slope the patch drew all its fine triangles (over a million) although none was as wide as a pixel. It hides by the distance to its ground, not to a box round it, and its fine triangles stop where the coarser grid's are two pixels wide. Fine triangles for ledges come only at cliffs, no longer on grassy slopes with small steps or on soft banks.
- Terrain: the steep walls of footprints in soil no longer take the rock layer (dark strokes inside prints).
- `GroundSurface3D`: no "p_ptr is null" error every frame when its mesh has no finer middle.
- StandardMaterial3D with `ground_deform_enabled` (ground prints) compiles again: its shader code held an `#if` that only Shader resources can use.
- `GroundSurface3D`: the ground round a player who stands still follows a change of `Landscape3D.cliff_relief`, `bank_relief` or `terracette_relief`. Before, it kept the heights and the lack of fine triangles on ledges until the player walked off.
- Ground drawn at a coarse shading rate asks for its pages: with fragments two pixels wide it never did.
- Ground whose pages are held drew with the full shader for the first minutes of a launch: the page shader waited for pipelines it never uses. The log now says when it takes over ("Colour pass shader ready").
- Walking no longer freezes for a moment every few metres on ground that takes prints (`GroundSurface3D`): the next strip of heights and wind ripples is worked out on the way there, and the soil already known moves along.
- `GroundSurface3D`: walking onto new ground costs less in one step, and passing near a tile's corner no longer makes a long frame.
- `PhysXHair3D` hair comes to rest: the push of `volume_stiffness` was past what its time step can carry, so strands of a still head jumped a few millimetres every frame.
- Path traced strand hair is never shown in its unposed shape while it waits for its acceleration structure, and with several heads in view the one farthest behind on screen is rebuilt first. Hair at rest is no longer rebuilt.
- `PhysXHair3D` follows the skeleton as it is drawn: with a modifier on it (look at, IK, spring bones), bound hair and the body it collides with were left at the pose without it.
- `PhysXHair3D` with `binding_mesh`: hair far enough away to be drawn as thick strands now follows the skinned mesh, and the hair's bounds (culling, deep opacity shadows) move with it instead of staying at the rest pose. `docs/bench/hair_binding` checks both and fails when they don't hold.
- Path traced strand hair no longer gets several times slower to trace as it swings: strands over 2 cm have their acceleration structure rebuilt instead of refitted, every frame where the strands could be a pixel behind on screen.
- Strand hair is there when path tracing is switched on while the hair is paused (#1051)
- Headless: freeing a MultiMesh now lets go of the instances that draw it, as the real renderers do. Before, those instances asked for the freed MultiMesh on every update and filled the log with `Parameter "multimesh" is null`.
- PhysXHair3D no longer logs an error for each groom in headless runs (servers, tests), and warns once instead of erroring where the renderer has no compute.
- Headless: creating meshes, multimeshes, materials, shaders and textures from several loading threads at once can no longer hand the same RID to two of them (the dummy renderer's owners were not thread safe).
- Stopping running weather (WeatherMap3D `time_scale` 0) no longer fills the sky with false clouds for a moment, nor squares of them under the reprojection (#1103).
- The clouds' cell table is baked for the frame that reads it also when the weather updates; the sky worked every cell out itself in those frames (#1103).
- Forward+: clouds that show no longer count as hidden behind the ground under dynamic resolution (`rendering/environment/sky/skip_hidden`) (#731).
- An import that cannot write its files (a full disk) says so, keeps the previous imported file, is tried again on the next scan, and `--import` exits with an error. It used to leave cut-off textures behind and report success.
- Vegetation: an impostor of a plant with instanced parts no longer keeps a second copy of the plant with every leaf written out, in both graphics and system memory.
- Far tree impostors carry the crown's own shade again; since trees took instanced shoots they were baked without it and stood too light.
- Far tree impostors are lit by the sun as their leaves are: leaves shade each other for any sun direction, and no blocky shadow falls on the crown.
- Far tree impostors in a MultiMesh take light, depth and normals in each copy's own frame. Turned trees were lit from the wrong side.
- Impostors and the path tracer's far leaf cards cut needle sprays by their alpha instead of counting whole cards as needles.
- Far birches and other light crowns are no longer too dark: light that a leaf lets through reaches the leaves behind it, as in the path tracer.
- Far trees glint against the sun as their leaves do, and keep the right brightness with a low sun beside or behind them.
- Path traced far leaf cards and planes are no longer too bright: the shade their leaves cast on each other is baked four times finer or more.
- Far trees with thin crowns (spruce, larch) stay visible as impostors at every distance, in their own colour; under a pixel or two wide they vanished.
- Rendering: freeing an instance no longer updates every waiting material and instance, so plants streaming round a walking camera no longer rebuild their materials many times a frame.
- Building the iOS export templates with Vulkan now stops with a clear error when MoltenVK is not found, instead of shipping a template whose Xcode project can't link (#643).
- iOS export templates: the simulator libraries are packaged again when PhysX is built in.
- GDScript: a `for` loop over an object that can't be iterated and has no script (a `Resource`, say) reports an error instead of crashing the engine.
- Path tracing: a second launch no longer compiles the hit shaders of materials that got another place in the material list, and a scene feature that appears during play (wet leaves, mud, snow) only compiles the shaders that read it instead of every material's.
- A lake's flood and storm marks (`WorldWater.high_water_at`) lie on its own shore only, no longer on lower ground beyond its rim, and use the lake's own short waves instead of the open sea's swell.
- A lamp's cached shadow no longer keeps the mesh detail picked for the camera's distance on the frame it was drawn.
- Landscape3D: the GPU culls its clusters by how far the ground's material really moves them, a few metres, not by a third of the block (85 m on a block 256 m wide). Fewer triangles in the depth pass, the colour pass and the sun's shadows. `RenderingServer.mesh_set_motion_bounds()` now also holds under a material override if the instance states its own motion bound.
- `Landscape3D`: no long frame on the way back to ground left a while ago. Meshes kept from the earlier visit could be dropped between their choice and their showing, and were built again on the main thread. `get_stats()` counts such builds (`mesh_builds_late`).
- `Landscape3D` builds itself from any `source` with `sample_heights()`, and from `height_image`, when the scene starts; before, only a `TerrainGenerator3D` did that and other sources stayed empty until a script called `rebuild()`. A source with a `generated` signal is followed. The editor now warns about a missing source, one without heights, and a source script without `@tool`.
- RenderingDevice: asynchronous buffer and texture downloads larger than the free staging memory came back damaged.
- `StreetWater3D`: a new `resolution` while running no longer prints "Attempted to free invalid ID" (the old map was freed while materials still showed it).
- `GPUParticlesCollisionHeightField3D`: a field drawn while a mesh in it was still loading is drawn again until it is whole. With `UPDATE_MODE_WHEN_MOVED` rain fell through that mesh until the field moved.
- Path tracing on lavapipe (Mesa up to 26.2): live particles that follow dead ones are drawn. The driver loses active triangles that come after inactive ones, so there dead particles collapse to a point at the emitter. Other drivers keep them out of the tree as before.
- `PlantGenerator`: the light on a leaf's veins and creases comes from the right side. The normal maps were read in directions that did not follow the leaf (#1091).
- `PlantGenerator`: on the underside of a leaf the veins stand out, instead of looking sunk on both sides (#1101).
- The Linux x86_64 editor and export templates build again: they no longer pick up PhysX, Blast and Flow libraries saved by a newer Ubuntu.
- `ArrayMesh.set_parts()`, `parts_thinning` and `ray_planes` set before the mesh has a surface are no longer dropped with a "mesh is null" error.
- Trees placed on their own (`MeshInstance3D`) keep their needles and leaf shoots when small on screen: a mesh's parts draw by their own levels of detail, not by a cluster hierarchy, which took their area away.
- Mesh shading: the mesh and vertex paths compute clip positions without fused multiply-adds (`precise`), so shadow maps drawn by either path match depth for depth.
- Mesh shading: meshlet builds wait until a surface has lived a few frames, run a few at a time, and a dropped surface's build is never waited on by the render thread.
- RockField3D: `build_area` prints its progress every 10 seconds on long builds.
- Mesh shading: the mesh stage's clip position is declared so that glslang emits valid SPIR-V. It became a local variable of one function, which spirv-val refuses and a driver may misread.
- Mobile renderer on Metal: screen-space ambient occlusion and subsurface scattering show with 3D MSAA too. The Metal driver resolves the depth at the end of the pass. Where a GPU can't do that, a warning says what is left out.
- Metal: GPU times are measured. `viewport_get_measured_render_time_gpu()`, captured timestamps and the profiler read 0 before. Apple GPUs give a time per pass; where the GPU can't, the time of the whole frame.
- Metal: a viewport's GPU time no longer reads 0 ms on devices that can't time single passes, such as virtual Macs (#728).
- Dynamic resolution no longer drops to its lowest scale for a few seconds when the GPU leaves a frame's timestamp unwritten, as on a Mali-G68 while a scene loads. Such a frame counts as not measured.
- A scene that loads at dawn in calm, humid weather, or calls `WeatherMap3D.snap_to_settings()`, has its ground mist at once instead of growing it over the next hour of weather time.
- `rendering/vrs/mode` set for one platform only (such as `mode.mobile`) left Vulkan devices without their shading rate attachment (#1106).
- Mobile: with `rendering/vrs/mode` set, what loaded before the first picture compiled its pipelines twice (#1106).
- Mobile: ground pages asked for by a view that is drawn only in odd frames are loaded.
- Mobile with adaptive shading rates: a camera that moves far from the world's origin no longer takes coarse rates from the wrong place, and MSAA keeps its depth only where the rates need it.
- Mobile renderer: the shadow draw call and object counts in the viewport's render info summed every shadow pass instead of showing only the last one.
- Trees and other leafy meshes drawn by the cluster LOD hierarchy lost their leaves at the Medium and Low quality settings. They now draw by their own detail levels.
- Mobile in VR (stereo multiview): lit surfaces draw again. Their shader had not compiled for two views since Mobile gained volumetric fog, and the render pass set was made for one view.
- Mobile: with `mobile/cached_shadows` off (the default until lately), distant sun shadows no longer flicker off every second frame: the far cascades kept from the last frame were cleared.
- Mobile: a `FogVolume` with `pixel_distance`, such as `WeatherMap3D`'s ground mist, is no longer missing near the camera when volumetric fog is on: the froxels draw the whole volume. The same goes for Forward+ with MSAA.
- Smoke shadows: particles in world coordinates (the default) cast their shadow under the smoke, no longer moved by the emitter's position a second time (Forward+ and Mobile).
- Mobile SSAO: surfaces that cut themselves by `SCREEN_UV` no longer leave holes under dynamic resolution, a surface that writes and tests its own stencil no longer vanishes, transparent surfaces no longer take the occlusion of what is behind them, and the wireframe debug view works with it.
- Mobile SSAO: the depth prepass's pipelines are compiled ahead with the others instead of at first draw.
- Mobile cached sun shadows: a MultiMesh's visibility ranges are measured from the held position the cache counts, as in Forward+.
- Mobile: per-instance visibility ranges follow `rendering/gpu_driven/multimesh_culling_mobile` alone, no longer Forward+'s `multimesh_culling` too.
- `VegetationField3D` groups its tiles in draw blocks only where the renderer in use culls per instance, so Compatibility, and Mobile with that cull off, no longer swap or end whole blocks at once.
- Editor: SSAO, fog volumes and MultiMesh range fades no longer warn that they do not work on Mobile, and the Mobile inspector shows every SSAO property.
- Mobile: volumetric fog and SDFGI take the sky's full light. They took half, so fog and indirect light under an open sky were too dark.
- Mobile: `RenderingServer.sky_bake_panorama()` returns the sky's own brightness instead of twice it. Water mirrored a sky twice as bright, and lightmaps baked with Mobile took twice the sky's light.
- Animated MultiMeshes whose mesh has eight bone weights a vertex draw on Forward+ and Mobile; they were invisible.
- Compatibility: omni and spot lights draw their shadows again while an animated MultiMesh plays; the shadows stood still.
- Mobile with `rendering/lights_and_shadows/mobile/cached_shadows` off: a still lamp's shadow follows the plant form (near or far) in range as the camera moves.
- Mobile SSAO under dynamic resolution is read from the part of the buffer that was drawn, no longer shifted.
- Lamp shadows (Forward+ and Mobile): plants and other MultiMesh instances with a visibility range that were out of range when a lamp's shadow map was drawn now cast in it once the camera comes near, instead of staying without a shadow. Of a plant's near and far forms only the one in range casts, also after the camera has moved.
- Mobile: per-instance MultiMesh culling needs 7 storage buffers per shader stage instead of 18, and a GPU that allows fewer draws every instance instead of failing.
- Mobile: the first shadow layers kept for a lamp or the sun no longer compile their casters' pipelines while drawing, a hitch about 90 frames after a scene appears.
- Dynamic resolution (Forward+ and Mobile): a shader that reads the screen or depth texture in `vertex()` reads the right place.
- Forward+: a material that reads the screen texture in `vertex()` compiles again; it drew nothing.
- VR (Forward+ and Mobile): SMAA, FSR 1, GSR 1, and FXAA with a 3D scale other than 1 drew nothing (a black headset, with errors in the log). They draw both views now.
- Mobile in VR: FXAA and the glow map read the right view.
- Mobile: depth of field keeps what is in focus sharp. At Medium and High quality the whole picture was softened and moved by up to a pixel.
- Mobile: depth of field with physical camera attributes blurs by the camera's own aperture and focus, as on Forward+.
- Dynamic resolution, all renderers: leftover memory in a new buffer's undrawn area could reach the picture at the right and bottom edge (a black or colored strip, most with HDR 2D or light shafts). Scene buffers are cleared the first time they are used.
- Ground pages on Mobile: hidden ground no longer asks for its pages in place of the ground you see, so the ground in view gets its page sooner.
- Mobile: a phone skips hidden surfaces before shading them again. Every streamed material reported the texture detail it needed in every frame, a buffer write that costs tile GPUs their hidden surface removal; each draw now reports when it comes into view and then in one frame of 8, and the camera cut-out is compiled out of every draw it cannot reach.
- Mobile: no holes in the ground behind plants that fade by distance, where the ground was drawn after them.
- Mobile renderer: the alpha of `HALF_RES_COLOR` and `QUARTER_RES_COLOR` in a sky shader came out doubled.
- Mobile renderer with HDR 2D: colors that a sky shader draws at half or quarter resolution came out half as bright.
- Mobile renderer with HDR 2D: a camera with attributes (exposure, depth of field, night vision) took twice the sky's light.
- Night vision with FXAA: the edges FXAA smooths no longer keep their daylight colour.
- `RenderingServer.sky_bake_panorama()` and `environment_bake_panorama()` wrote half precision pixels into a full precision image, which some drivers turn into a wrong or black picture: water's far mirror and the sky in baked lightmaps took it.
- Mobile renderer: materials with subsurface transmittance, such as ears and leaves lit from behind, failed to compile and drew white. The sun, lamps and area lights shine through them now, as on Forward+.
- Mobile renderer: past the cloud shadow map (3 km from the camera) the ground lay in full sun under any overcast, and clouds did not dim the sky's light on the ground.
- Mobile renderer: metal with negative anisotropy reflected the sky the wrong way.
- Mobile renderer: a sun projector showed a wrong rim at its border.
- Clear coat reflected the open sky under thick cloud.
- Mobile renderer: less memory traffic on tile based GPUs, with the same picture. The tonemap, glow, depth of field, auto exposure, screen copy and MSAA resolve no longer load the targets they overwrite; the depth buffer is only stored in frames where a later pass reads it.
- Mobile renderer: with MSAA, the depth prepass of screen-space ambient occlusion draws one sample instead of storing and loading them all.
- Vulkan: resolving multisampled depth uses a mode the GPU supports. Many phones only promise the first sample, and the maximum was asked of all of them.
- Vulkan: the input attachment of the Mobile tonemap subpass is only visible to the fragment stage, as the spec asks.
- Render graph: a discardable attachment (Mobile's depth, the multisampled buffers) keeps its contents when the frame is flushed between two passes that use it: a full staging buffer, or something reading the GPU back.
- GPU markers: passes drawn after an inner label ended lost the label around them.
- Mobile: a single plant's instanced leaves sway with their plant instead of each about its own twig.
- Mobile: far depth of field no longer blurs what is in focus in front of it, such as leaves against the sky. Near blur spreads over what is behind it, as on Forward+.
- `RenderingServer.get_perf_feature_counters()`: the instance state counters add up every view of a frame, and the culling counters on Mobile stand for its largest view, as on Forward+.
- Mobile: changing a shader's code while its pipelines were still compiling in the background hung the engine.
- Mobile renderer: light from the sky and from reflection probes was cut off at 2, so a sky picture with a sun lit the scene far too weakly. Both are kept in the float format now (`rendering/viewport/mobile_color_format`).
- Mobile renderer: what a sky shader draws at half or quarter resolution, such as clouds, had only four steps of opacity.
- Mobile renderer: clear coat, the ambient light of reflection probes, and fog that takes its color from the sky got half the light.
- Mobile renderer: rough metal lost up to a third of its light, which Forward+ makes up for.
- Mobile: views with other MSAA than the project's, and a viewport whose MSAA changes while running, drew with pipelines that had not been prepared, a hitch for each.
- Forward+: see-through surfaces (falling snow, glass, alpha-blended cards) keep the sun in front of the sky and of shadowed ground. The screen-space sun shadows darkened them with the shadow of whatever was behind them.
- Mobile without volumetric fog, and Compatibility: rain, snow and air haze from `WeatherMap3D` keep their full thickness with distance. Most of it went to volumetric fog, which those renderers did not draw.
- Forward+ and Mobile on Intel and AMD Macs: compute effects (auto exposure, TAA, screen-space shadows, SSR filter, ground deformation and others) no longer fail to build with "AIR builtin function was called but no definition was found" on MoltenVK 1.4 (#626).
- Forward+: surfaces drawn in the alpha pass (blended, fading, or with `transparency` set) keep their triangle order from frame to frame: no cluster culling there, and MultiMesh culling keeps the instances in order (#698).
- MultiMesh copies culled on the GPU choose their level of detail by the mesh's own box, not by the custom AABB that holds its largest motion: field plants within some 25 m of the camera drew every triangle.
- XR: water draws for both eyes on Forward+ and Mobile (#898).
- Path tracing: materials that read the normal-roughness texture compile.
- Compatibility: a screen texture read inside a shader's own function gets the same brightness as one read in `fragment()`.
- Compatibility: materials that read the screen or depth texture show the scene in VR instead of black.
- Compatibility: glow, SSAO, colour adjustments and render scale work in VR. Each left both eyes black.
- `BERLENGA_GPU_WAIT_MS` set without `BERLENGA_SLOW_TICK_MS` was ignored in silence.
- `GPU WAIT` lines are limited per second instead of per run: loading a large scene used them all up.
- Path tracing: cached cluster LOD levels built as plain BLASes (cluster acceleration structures off, the default) now carry the surface's opacity micromap, as cluster-built levels already did.
- Paged leaves: a MultiMesh copy's cut always fills exactly the block it reserved (precise cut tests, bounded writes, an empty-entry tail the draw skips), so the draw never reads another record's words or an earlier frame's entries; page clusters' counts are clamped to the mesh stage's limits.
- Surfaces drawn from streamed geometry pages (`rendering/streaming/raster_pages`) no longer turn black or into holes in raster when the depth pass also writes triangle IDs or motion vectors: it now draws the same pages as the colour pass.
- Rendering: an object whose layers changed kept its old matches with lights that light only some layers, and could go on using a light after it was freed.
- Path tracing: particles emitted after a particle system's ray-traced structure was built no longer go missing. Particle systems now rebuild that structure every frame, outside the dynamic budgets, unless their update mode is set to refit, and dead particles are left out of it, so it no longer stretches to an emitter that follows the camera (#642).
- Mesh parts drawn under MultiMesh records (`ArrayMesh.parts`) now see their owner MultiMesh's instance state: the uniform sets their draws use are rebuilt when the owner's state buffer is created, instead of keeping the placeholder they were first made with. PlantGenerator's instanced bamboo twigs and TreeGenerator's instanced shoots read their plant's per-plant wind, ground, snow and fire values from it, once per plant, instead of working them out again for every vertex (#686).
- Path tracing: the copies of a MultiMesh without colours or custom data run `vertex()` in their own space, as in raster. A varying made from `VERTEX`, or from the copy's origin, held the place in the whole MultiMesh when the material moves its vertices or the MultiMesh is merged (#1148).
- Path tracing: `ASSEMBLY_MATRIX` is a merged MultiMesh copy's own, so trees in one MultiMesh keep their own crown tones, and `fragment()` reads the node's `MODEL_MATRIX`, as in raster (#1148).
- Texture streaming no longer remakes its feedback buffer, and every binding that uses it, each frame when the scene has no streamed textures.
- Path tracing: a surface with a hand-written shader was plain white while its shader compiled. It now shows the texture, colour, normal map and roughness the shader declares until its own is ready.
- Path tracing: when shadow rays change between inline and traced, frames keep being path traced while the new pipeline builds.
- Path tracing: a material that arrives while a new pipeline is being built no longer sends every custom surface back to its stand-in look.
- Path tracing recorded hit groups (`rendering/pathtracing/precompile/recorded_hit_groups`): the records file now carries the engine build, so another build's material code in a shared shader cache is no longer compiled at start-up (it failed on every pipeline variant and stalled frames). A recorded hit group that fails to compile is dropped, and a failed hit group is always reported as a warning.
- Path tracing: MultiMesh copies kept between frames no longer vanish, with an error a copy, once the driver compacts and moves their ray tracing geometry.
- Path tracing persistent instances with `rendering/pathtracing/mesh_lod`: mesh parts that had nothing to draw at their distance stayed missing when the camera moved closer.
- Path tracing persistent instances: tet-caged copies vanished after the first frame in scenes where no other MultiMesh copies were expanded.
- Path tracing persistent instances: a MultiMesh whose rested surface was still waiting for its tet cage could keep a slot that went on tracing the plain mesh after the cage landed.
- Android: a project now draws at the screen's fastest rate (90, 120 or more), or at the one that fits Engine.max_fps. Nothing asked the screen for it before, so phones stayed at the rate they start games with, 60 on Android 15 and later. Compatibility asks for it too.
- Android: display/window/frame_pacing/android/swappy_mode did the reverse of what it says: the default never moved to a lower steady rate when the project couldn't hold the screen's, and pipeline_forced_on did. A maximum frame rate is also kept when the app returns from the background.
- Android: with V-Sync off, Swappy no longer holds frames back.
- The Android export templates now hold Swappy, the library that spaces frames evenly; they were built without it.
- iPhone export: app icons are saved without an alpha channel, which the App Store refuses.
- Buoyancy, water pushers and debris flows no longer read a collision shape's debug mesh back from the graphics card to get its size (#1008)
- A soft body point touching two shapes is pushed out of the one it is deepest in (#1008)
- Freeing a material or shader no longer compiles its queued pipelines first (#1008)
- A mesh read in the frames after it was made no longer waits for the graphics card (#1008)
- Water writes its remembered shader features on a worker thread (#1008)
- Falling leaves keep their motion vectors when another leaf disappears: each keeps its place in the MultiMesh while it lives.
- Godot Physics 2D and 3D: a time scale of 0 no longer steps the solver, which divides by the step. Kinematic and jointed bodies got NaN velocities and logged `The axis Vector3 (nan, nan, nan) must be normalized`.
- PhysX: a force or impulse on a frozen or kinematic body is ignored, as with the other physics engines, instead of printing an error each time (#1059)
- `PhysXParticleFluid3D` set to the PBD solver stayed inert without CUDA; it now runs on the MPM solver.
- Garments, strand hair and fluids say what the GPU lacks instead of failing in the driver; screen-space fluid falls back to an isosurface.
- A project whose physics engine isn't in the build says so instead of silently using the default one.
- Release notes: the downloads table and the template note say that the Android (arm64), macOS and iOS (device) builds carry PhysX on the CPU.
- A pipeline cache that reached its size limit was no longer saved, so every later launch compiled the newest pipelines again.
- Windows: renaming a file over another replaces it in one step, so a program killed meanwhile no longer loses both.
- Forward+: a surface that moves no longer stalls the first frame that draws it: the prepass that writes its motion vectors has its pipelines made ahead of time. A large ground shader waited up to 117 ms.
- The first frame of a `GPUParticlesCollisionHeightField3D` no longer stalls on the pipelines that draw the scene into it, in Forward+ and Mobile.
- Meshes that turn off cluster LOD after their surfaces are added keep cluster culling. They drew every triangle of each copy in view before
- Trees drawn with instanced shoots kept their crown's own leaves out of their far outline and flattened stand-ins, and later parts took the wrong material.
- Stems and long leaves no longer turn straight a few metres away in a strong wind or where they are pressed down: a plant's levels of detail are measured in its bent poses too.
- A hay bale's loose strands no longer stretch in the wind.
- `VegetationField3D.get_trunks_near()` and `get_instances_near()` returned a rigged tree once a bone. In wind the bones' places were metres from the tree, and `BarkDetail3D` built close-up bark there.
- Plants drawn by a MultiMesh on raised or sloping ground show mud and scorch over their own root again: their height was measured from the node, so stems above it stayed clean.
- `VegetationField3D` streaming: after a respawn or a fast travel the ground stood bare for over ten seconds. Tiles now share the ground they are placed over, come nearest and in view first, and those of the place left behind are dropped. Every plant stands where it did.
- Trees with instanced leaf shoots work out their wind once per tree in raster, not for every leaf vertex of every pass.
- A plant whose material was not ready when its wind was due no longer draws with wind values that were never written: only a recorded wind pass counts, and the plant works its wind out per vertex until then.
- Plants bench: `--test` measures a plant by the triangles drawn close by, not by its distance levels' wider cards too.
- Plants in wind stay whole: every branch, twig, leaf and flower moves with its stem where it hangs. Bamboo branches came off the culm by up to half a metre and its leaves were drawn out into streaks.
- A bamboo's twigs sway with their culm, not each low leaf by a phase of its own.
- `VegetationMist3D` and `PhysXGroundDust3D` stop simulating once their mist or dust has gone.
- `PREMUL_ALPHA_FACTOR`: a shader that wrote it didn't compile on the Compatibility renderer, and the path tracer ignored it, adding the full colour over the clear part of premultiplied cards.
- Path tracing: texels that a premultiplied shader discards no longer add white.
- Path tracing with inline shadow rays: a texel a custom shader discards no longer cancels the shadow of another surface with the same shader behind it.
- Path tracing: bounced light passes blended surfaces that cast shadows (window glass, rain, smoke) instead of hitting them as solid ones, whatever their opacity; the sky's light sample is filtered by their opacity where bounces peel them (#751).
- Path tracing: running out of video memory while building acceleration structures no longer prints an error per surface or gives up on their opacity micromaps; what is missing is built once there is room.
- Path tracing: no crash ("Index p_index is out of bounds") when path tracing goes on after a pause of more than 120 frames with swaying plants that trace their tetrahedral cages. The cages were freed right after the view had chosen to keep the slots that use them.
- Path tracing: no lost device, crash or wrong shadows from swaying plants kept between frames when another plant's tetrahedral cage lands or goes. The kept ones read that cage's old place in the shared tables, and so other cages' BLAS addresses.
- Path tracing: plants no longer vanish for a frame, with the error `Parameter "capture" is null`, when path tracing resumes after a pause while the captured geometry is over its memory budget.
- Path tracing: surfaces no longer go missing for a while when a new material arrives just as the path tracer changes its pipeline variant.
- Path tracing: copies of a MultiMesh entered one by one (emissive ones, and all with `rendering/pathtracing/gpu_tlas_records` off) follow an edited material again; with `rendering/pathtracing/persistent_instances` on they kept its old parameters.
- Path tracing: textures (built-in and custom materials) no longer read about one mip level blurrier than raster. Each sample is jittered over its pixel, so a full-pixel ray cone footprint filtered twice; texture lookups now take half the cone's footprint (RTXPT's default -1 texture LOD bias). Procedural detail filtering and geometry levels keep the full footprint.
- Path tracing: the first frames after a change to many samples a pixel no longer trace as thousands of one-row dispatches, seconds a frame. Runs of samples now cover as many pixels as they can, the first dispatches are sized to the GPU, and the cost is measured from the first trace that returns (#684).
- Rendering: GPU timestamps are no longer lost on frames that read an image back, so a run that saves every frame gets its GPU times, and the path tracer its measured cost (#684).
- Path tracing: switching to another scene or cutting the camera no longer traces the first frames in dispatches sized for the old view, which could run past the system's 2 s GPU limit and lose the device.
- Path tracing: with `rendering/pathtracing/async_shader_compilation` off, a scene start no longer rebuilds the pipeline variant it has just replaced, which could hold the first picture for minutes.
- Path tracing on a software (CPU) Vulkan device: the first frame is traced once its materials are linked, so the driver compiles one large program instead of several.
- Path tracing: switching distance fog or volumetric fog off no longer draws the view raster until the pipeline without fog is built, also when a material brings in a new feature in the same frame; a pipeline with fog stands in and draws no fog (#733).
- Path tracing: heavy waterfall mist about a kilometre away and more is drawn, with several falls in the scene; rays ran out of steps in the clear air before it.
- Path tracing with shader execution reordering: large scenes with waterfall mist no longer lose the device on NVIDIA cards. The walk of shadow and sky rays through simulated gas is one plain loop now.
- Path tracing: small bright emissive surfaces no longer leave spots on glass, fences and particles lit by the transparents' light grid. The grid samples them as lights (with `rendering/pathtracing/emissive_light_pool`, on by default).
- Path tracing: blended glass lit by the transparents' light grid no longer shows the grid's cells as soft blotches, and is as bright as traced glass. Surfaces read the grid on the viewer's side, cells average more updates while their light is steady, and highlights are as wide as the light they stand for.
- Path tracing: a mesh that came from very far towards the camera could stay invisible to it while it moved.
- Path tracing: particles drawn at the output size (`rendering/pathtracing/transparency_at_output_size`) are no longer cut into stripes where they lie on a surface. The traced depth is brought up to that size on the surface it shows, without the frame's jitter, instead of in steps of a traced pixel.
- Path tracing leaves a particle system out until it has been simulated once. Systems out of the camera's view were built as structures holding dead particles alone on the first path traced frame.
- Path tracing uses the default texture a shader sets for a texture uniform, where the material sets none. It read plain white, so a custom shader with such a texture can look different path traced, as it already did rasterized. (#1100)
- Path tracing: mirror-like objects smaller than a pixel (air bubbles, drops) show their sun sparkle instead of losing it.
- Path tracing: `rendering/pathtracing/tiny_far_cull` also leaves out the copies of a MultiMesh that the GPU enters (`gpu_tlas_records`). They stayed in every shadow and bounce ray before.
- Partitioned TLAS: the instance staging buffer leaves room for one partition translation record per partition, so a build that moves the origin of many partitions no longer overruns it and fails.
- The performance report's share of radiance cache cells with enough samples read a packed count as a plain number.
- Rain: splashes started under the ground and rose into the air, some began in the sky, and their droplets were noise.
- The same seed grows the same plants, trees, rocks, snow and water whichever compiler built the editor or the export template; the order of random draws was left to the compiler. Worlds grown by GCC builds keep every plant where it was.
- Moss campion flowers sit on their cushion instead of 4 mm inside it on GCC builds; the lift was read before it was worked out.
- Kept sun shadows no longer stay as they were when a material or global shader parameter, a mesh's vertices or the camera's distance changes the caster's shape, or when a fire burns it.
- Grass drawn in patches of under 64 blades, or with shadow thinning or MultiMesh culling off, no longer casts up to four times too much shadow.
- GPU culling no longer cuts objects that their material moves out of their mesh's box when the node declares the room (extra cull margin, custom AABB or vertex motion bound).
- The visibility resolve pass no longer leaves holes where a material moves vertices past its mesh's box.
- Screen-space contact shadows no longer darken open ground under an orthographic camera.
- HLOD3D's far stand-ins keep a source's shadow off when it is off, and its MultiMesh instance colours.
- Impostors baked from custom shaders use the shader's default for parameters that are not set.
- Changing GrassField3D's wind response at run time also changes how far the other plants lean, and their shadows follow.
- Lamps, decals and reflection probes reach the last pixel rows and columns of windows whose size is just past a multiple of 32.
- Rigged trees with parts broken off keep them off past TreeWind3D's wind range, however small the part looks, and are posed as rarely as whole trees far away.
- Far grass (GrassField3D's far rings and shell) no longer grows on sealed ground (roads, roofs) where the near blades leave it bare.
- Screen-space contact shadows no longer darken leaves lit from behind: the leaf took itself for what stands in its light.
- RenderingDevice: large asynchronous downloads (`buffer_get_data_async`, `texture_get_data_async`) land in the arrays earlier ones left, once nobody else holds them. A callback that kept its array made the next download copy it whole first, and every one took and freed its memory anew. At most 64 MB of them lie idle. New performance counters `downloads_large` and `downloads_reused`.
- Raster refraction no longer draws water the ground hides, which made any view over a landscape with a sea, lakes and rivers pay for all of them (#725).
- Water or glass over hidden water (a lake above the sea's level) no longer refracts its own image (#725).
- Release notes: a list of changes too long for GitHub is attached as a file and linked, instead of stopping the release. An entry written over several lines keeps all of them. A version's notes can open with highlights from `docs/release-notes/<version>.md`.
- Path tracing: with `rendering/streaming/release_mesh_buffers`, a mesh falling back to full detail no longer uses an acceleration structure freed with its buffers, which skipped path tracing for a frame.
- Tessellated displacement: relief that a shader bounds with `displacement_max` gives way close to the camera, so an eye nearer to the ground than the relief is high no longer looks through it.
- `Landscape3D`: the relief map round a walking camera draws its next rows over many frames, instead of all in one at every 16 m.
- Kept shadow maps follow the camera for every material whose displacement fades near the eye.
- Path tracing: closing or resizing a path-traced viewport that draws the sky with its own shader no longer prints "Attempted to free invalid ID": a texture view of the render buffers was freed after the texture it shares, which had already freed it.
- Path tracing: a plant's mesh parts, such as a bamboo's leaf sprays, sway with their stems when the plant is traced by a tetrahedral cage; they stood still before (`rendering/pathtracing/sway_resting_parts`).
- Path tracing: plants traced by tetrahedral cages, and their mesh parts, have motion vectors.
- Changing `PhysXRiver3D.flood_peak_ratio` in a running scene takes effect without a rebuild (#1027)
- `PhysXRiver3D.get_high_water_at()` gave a flood mark to places far off the outside of a very sharp turn (#1027)
- PhysXRiver3D: water reads from worker threads (height, depth, flow, high water) no longer crash while the river rebuilds; they read the last finished build and live window as published snapshots.
- Path tracing: switching `rendering/pathtracing/path_core` or the sample count no longer rebuilds every bounce hit group; they share their pipeline libraries with the other variants, as the camera's hit groups already did.
- Path tracing: building a plant's tetrahedral cages no longer stops the renderer to read the plant's mesh back; it arrives over the next frames (`rendering/pathtracing/tet_cage_async_build`).
- Ray-traced GI: light no longer creeps round edges into dark places, such as the undersides of blocks. The history of a surface that faces another way or lies off its plane is rejected.
- Ray-traced GI: reflected light on dark surfaces is no longer dimmed twice.
- Ray-traced GI: light on grass and leaves flickers less, and rough surfaces reflect the sky at its full strength.
- Ray-traced GI: viewports with 3D MSAA or two views, which keep the raster ambient light, no longer gather a scene for its rays, and the boot splash no longer prints a warning about it.
- Ray-traced GI: a viewport with `use_pathtracing` off, such as an in-world screen, takes none, and GrassField3D's bake of its far colour no longer traces rays through its blades.
- Ray-traced GI: switched off and on again, it starts its history over instead of showing the light from before, and its counts read 0 while it is off.
- Ray-traced GI: light that goes out or comes on shows within a few frames instead of fading over the whole history.
- Ray-traced GI: no flash of the plain ambient light while a new shader variant builds. The last variant goes on gathering until the new one is ready.
- Ray-traced GI no longer warns that it needs one view without 3D MSAA and a ray tracing device while its shader is still compiling at start-up; it warns only when those conditions fail.
- Ray-traced GI: water, glass and other transparent surfaces no longer take the light and reflections of what stands behind them. They keep the raster ambient light and reflections.
- Ray-traced GI (`rendering/raytraced_gi/enabled`) no longer slows down until the driver resets the graphics card in scenes with many plants. Its rays met every plant's near and far form together, and the unused slots of the plants' draw blocks, parked far outside the world.
- Path tracing and ray-traced GI leave out MultiMesh instances scaled to zero, in place of building them into the ray tracing scene.
- Ray-traced GI splits its rays into dispatches no longer than `rendering/pathtracing/max_dispatch_time_ms`, as path tracing does.
- Path tracing: a ray tracing pipeline library is kept until the last pipeline linked from it is freed, as Vulkan requires, instead of going with its shader.
- `BERLENGA_TLAS_CPU_STATS`: the gather and multimesh times (and the total) are measured again, instead of printing about 3e14 ms.
- Vulkan: when an acceleration structure cannot get its memory (out of device memory), creating it fails cleanly instead of leaving a structure with no storage that crashed the driver when built.
- A raster-only view no longer reports ray tracing shader compilation as a not-ready reason for good when a path tracing variant built at start-up is left out of date by materials that arrive later.
- The stale geometry not-ready reason now means geometry still waiting for its first ray-traced build. Moving geometry held out of view, or held in turn under the dynamic budgets, no longer keeps a view not ready. When the budgets cannot keep moving geometry within `rendering/pathtracing/dynamic_max_stale_frames`, a warning says so instead.
- Terrain terracette relief no longer depends on which camera renders it, so sun shadows match the ground they fall on.
- Fields of small stones drew far more triangles than their size on screen calls for: a MultiMesh of copies smaller than its mesh ([member MultiMeshInstance3D.lod_record_scale] under 1) kept every copy at the nearest one's level of detail when the GPU picks levels per copy.
- Screen-space sun shadows no longer draw thin dark lines on far flat ground seen at a grazing angle, or dark dots along lit silhouettes.
- See-through materials no longer count as shadow casters: moving glass, water, smoke or blended hair near a lamp made it draw its shadow map again every frame, and filled the sun's caster lists. The shadows are the same (#1057)
- SeedDown3D: small flying seeds no longer flicker out at low render scales: each is drawn about a pixel and a half wide, and as many fewer of them as keeps their cover (`min_pixels`). A seed that is gone no longer gives other seeds its motion vectors.
- RainFall3D, SnowFall3D, GroundStreamers3D: particles keep their least width in pixels of the 3D render, not of the window, so they hold together under an upscaler.
- Path tracing: shader execution reordering goes through NVIDIA's own extension where the device has it. The EXT one could hang the GPU on dense strand hair.
- Path tracing: terrain and ground pieces that kept their acceleration structure instances were planned on worker threads and then again on the render thread, as their materials weren't marked as used.
- The shader baker compiles with the export preset's project settings, not the editor's. Shaders baked on a PC never fitted a phone, which has its own defaults for sky reflections and diffuse shading, so the phone compiled them all again.
- Two instances starting on a cold shader cache no longer switch it off for one of them ("Unable to create shader cache directory").
- Nor does one of them read a shader file that the other is still writing ("Condition \"header != ...\" is true").
- No crash at exit while a shader that changes during play is still compiling.
- Coming close to water, diving into it and the first breaking wave no longer freeze the game: their shaders compile ahead.
- The sea no longer freezes the game when shore foam, waves or flow first come near, nor do trees when a fire starts.
- Loading a shader on a thread no longer translates its path traced code on the render thread.
- Path tracing with inline shadow rays: water that scatters light came out too dark when `rendering/pathtracing/medium_max_scatter_events` limits the scattering.
- 2D polygons with bones and weights are drawn, in their rest pose; they were refused unless they had four indices per vertex.
- `canvas_item_add_triangle_array()` with a `count` below its number of indices no longer writes past the end of its index buffer, and draws nothing with a `count` of 0.
- Several grass fields in one scene no longer make every plant material rebuild each frame. A shader global texture set more than once a frame is applied once, and only if it changed.
- Setting a material parameter to the value it already has no longer rebuilds the material's uniforms.
- Materials follow a shader global texture that was removed and added again in the same frame.
- Path tracing follows a material's array parameter that was changed in place and set again.
- Shore waves of `PhysXWaterSurface3D` that wrap round both sides of a pier or an island meet in a smooth turn, not in a hard line (#1033)
- Shore waves have their right length and speed where a water's grid cells are not square: along a harbour of 120 x 44 m they were 47% too long (#1033)
- Terrain: rock close to a character no longer shows flat or smeared patches. The ground's stored pages of steep faces were cut to slices thinner than the relief the ground round a character adds, so parts of it found an empty page.
- Silt in water scatters and backscatters as measured (0.45 m2/g, particle phase g 0.924), so muddy rivers and floods are no longer about five times too dark against measured river colour.
- An object with double-sided shadows and one without, sharing a mesh and a material, no longer flicker between each other's shadow: they were joined into one draw that took the culling of whichever came first.
- Clouds: after a cut, a respawn or any jump of the camera, the sky no longer shows torn edges of the old place's clouds for a second, nor black squares where the ground had hidden the sky (#1089).
- Clear sky behind reprojected clouds is no longer drawn in flat blocks of 8x8 pixels (4x4 with `reprojection_block` 4x4). `SCREEN_UV`, fog and `QUARTER_RES_COLOR` in a sky shader's half resolution pass are read at the pixel it draws.
- Clouds drifting on the wind no longer smear or keep a dotted fringe under the sky's reprojection, in every block size: the sky beside a cloud moves with it, the drift is followed in the frame it happens, and the 4x4 blocks follow the clouds too (#807).
- A sky drawn with half or quarter resolution passes (`WeatherSkyMaterial` and any sky shader with them) lies behind the environment's fog once, no longer once per pass. With weather haze on Forward+, the sky toward the sun was up to 1.5 times too bright and the haze over it three times too thick; it now agrees with Mobile.
- Clouds: no black dots along sunlit cloud rims with the 8x8 sky reprojection.
- The sky's screen passes keep their place on the async compute queue in the frames that also draw a band of the reflection map; every second frame they had fallen back to the main queue. (#965)
- Forward+: strand hair no longer leaves small black squares under TAA and the temporal upscalers. Segments seen almost end on could write a motion vector many screens long, or an invalid one.
- LeafFall3D: small blown leaves no longer shine up to 30% too much with the sun in front of the camera.
- Smoke shadows from GPUParticles3D fall under the smoke: particles in world coordinates (the default) had the emitter's position added twice (#601).
- One Layer smoke shadows no longer break into speckles on surfaces level with the smoke; it now keeps the smoke's front depth (a Beer shadow map) (#601).
- Snow bared by a run-time ground edit (a crater, a trench) ends on a smooth curve between the snow cover's cells instead of along the cells' stairs, raster and path traced.
- `SnowSurface3D`'s collision no longer jumps ahead of its heights as it follows a target over a slope, which threw vehicles into the air (#1115).
- Sun shadows with `DirectionalLight3D.light_angular_distance` above 0 (Forward+): the blur is now as wide as a sun of that size makes it, the same as path tracing. It used to change with the camera's position in the world and speckled lit surfaces slanted to the light.
- Path tracing: a landscape with a `GroundSurface3D` no longer has its geometry captured and refitted again and again while nothing on it moves.
- `RockField3D`: a crash when the terrain was changed while the ground cover or frost map was being worked out on a worker.
- WeatherMap3D: the cloud base no longer jumps for kilometres round when a cumulus over a ridge or a fire cloud forms or dissolves (#1127).
- Geometry streaming: the page raster applies a pool's quality scale to the pixel error before the per-pixel factor, and the streaming stats print the scale exactly, so the streaming gate's comparison run cuts the same clusters as the short pool.
- Breaking waves' lips show the sea's own colour in raster instead of a flat blue tint. (#1143)
- Breaking waves curl less toward a pier or quay instead of ending there as if cut. (#1143)
- Surface class maps: the ground shader compiles on the Compatibility renderer (no `textureQueryLevels` in GLSL ES 3.0).
- Vegetation: crowns from a `PlantSurvey` close the canopy map by their surveyed area, so far ground under a surveyed forest takes its full colour (#716).
- Vegetation: trees from a `PlantSurvey` carry on as far trees past their species' visibility range, at their surveyed places and heights, instead of stopping there (#695).
- Vegetation: far trees are no longer drawn twice where two far tile sizes meet (#695).
- `VegetationField3D`: surveyed trees just past `stream_radius` are no longer drawn twice, streamed and as a far tree; a far tree takes a streamed tree's place in the frame its tile goes.
- Sun shadows: a cascade kept from an earlier frame is drawn again when another view has drawn over it.
- Sun shadows: under a turning sun, far cascades prepare their next still layer in time, and once per turn of the hold.
- TerrainMaterial3D links on the Compatibility renderer: systems past OpenGL ES 3.0's five material texture units compile out there (climate, geology and cliffs stay).
- TerrainMaterial3D with far_blend off failed to compile.
- Compatibility: meshes without custom arrays read CUSTOM0-3 as zero, as on the other renderers (was 0, 0, 0, 1).
- TerrainGenerator3D: lone soft-ground knobs one grid cell wide no longer stand as sharp cones; `knob_limit` (on) holds them to the height a hill two cells wide keeps at the critical slope, leaving knobs by a channel and hard rock as they are (#656).
- Tessellated displacement: before the first frames' needs were read back, every displacing surface allocated its first-guess dice mesh at once, far past `rendering/pathtracing/displacement_triangle_budget` on a terrain of many chunks; new capacity now stays within the budget.
- Path tracing: `rendering/pathtracing/tiny_far_cull` measures a merged MultiMesh, a mesh of several surfaces and an uncompressed mesh by all of their geometry, so grass fields and trees' merged leaves keep their shadows.
- Path tracing: an instance that `rendering/pathtracing/tiny_far_cull` had taken out of the shadow and bounce rays comes back when the camera nears it, also after a long flight or a change of its mesh.
- Path tracing: `rendering/pathtracing/tiny_far_cull` stands back in scenes whose lights need all six shadow-caster groups, instead of giving some objects the shadows of the wrong lights.
- Path tracing: walking through grass no longer makes every plant around rebuild its traced geometry each 25 cm. `GrassField3D`'s trample map is not sent again while nothing is pressed, and a trail only touches the plants beside it.
- Quitting, or freeing plants, with opacity micromaps in use no longer logs "Attempted to free invalid ID" for merged path traced MultiMeshes.
- Cached sun shadows of plants are drawn again when the prints of another grass field take over, or when the field that pressed them is removed or disabled.
- Trees seen close up no longer end in a thick, bare black stem above the crown: bark furrows are as deep as the stem is thick there, not as deep as at its foot. Long limbs' ends had the same fault, on every species with furrowed bark.
- Branches bow under snow and ice again: they bend as living branch wood, about a third as stiff as the stem, and spruce, fir and hemlock branches are as thick as measured ones. The snow, ice and avalanche checks run in the Precheck.
- Trees: closing or leaving a scene while a tree near the camera was still growing could hang.
- Procedural trees: stone and maritime pine, cork and holm oak, carob and holly grow to the height and crown width measured on real trees, open-grown or in a stand. Stand-grown ones are no longer a tuft on a 20 m pole, open-grown ones no longer a flat canopy over a fan of bare limbs. Cached plant sets are rebuilt once.
- Procedural trees: fixed a crash when a trunk forks (its parent was read after the node list had moved), and open-grown trees that stayed stumps because the fork on their leaning trunk never opened.
- Procedural trees: crowns are filled from the base to the tip. Open-grown spruce, fir and larch no longer have a bare stretch below the top, open-grown broadleaves no longer carry a flat canopy over bare limbs, and stand-grown beech no longer grows in tiers. Crown width, outline, crown base and leaf height follow measured trees for 31 species. Cached plant sets are rebuilt once.
- Cached sun shadows no longer draw trees past their range or in both their near and far form (#714).
- Large groups of plants and rocks draw the level of detail asked for: rock scale and plant scale were counted twice (#714).
- Far trees' crowns take the colour and leaf area of all the leaves the near tree draws. Oaks, beech, birch and other broadleaves were several times too dark past the swap distance, ash and carob too thin. Cached plant sets are rebuilt once. Against the sun they no longer glow, their foliage no longer stands in rows, and the stem reaches the crown.
- Far trees' crowns take the sky's light as the near tree's leaves do and let the sun through their leaves, so needle trees no longer glow against the sun. Trees baked by `HLOD3D` keep the inner shade of their instanced shoots too, and a material's ambient occlusion texture is baked with it. Cached plant sets are rebuilt once.
- A gorse bush's own spines shade its buds: no bush grows many times denser than its neighbours.
- Broadleaf tree and shrub leaves are wound for their upper face. In sunlight they reflected nothing and showed only the light passing through them, with the underside's colour on top.
- Shrub leaves that lean out from their clump keep that lean when seen from the outer side.
- Far impostors and the path tracer's far leaf cards keep the colour of the light leaves let through, the shade of instanced shoots, and weigh each texel's colour by the light its leaves get.
- Far impostors no longer show specks of the neighbouring picture in their atlas above a crown's tip.
- Trees: a leaf level drawn on the leaves' own vertices no longer reuses the triangles built for a level with vertices of its own, and the deadwood test holds one near tree at a time.
- Trees placed on their own (`MeshInstance3D`, `MultiMesh`, `HLOD3D`) keep their needles and leaves when small on screen; spruces past about 250 m stood bare.
- A tree stand loaded from the world cache no longer reads its largest meshes back from storage at every start: the numbers the plant field needs from them are stored with the stand, as the plant sets' are.
- `TerrainMaterial3D`: soil turned over by a height edit (a crater's bowl and ejecta) takes the turned soil scan in `mud_scan`, instead of procedural clods painted over the scans.
- `Landscape3D`: a crater's turned soil follows the depth of its ejecta and ends where the plants under it are cleared, with no bald green ring between the two. A faint mark, under 0.5, no longer clears plants.
- `GrassField3D`: far blades over a height edit, a hole or a keep-out area are built again when it changes, in a settled `still_shot` field too. They stayed standing over it before.
- `Landscape3D`: grass and plants end along the smooth edge of an edit's soil, not along whole grid cells.
- Shadows: a changed instance uniform that shapes its caster redraws the lamps' kept shadows, as a material's own parameter does.
- Shadows: an object freed and another placed in the same frame no longer keeps the first one's shadow.
- Particles: a moving object that casts no shadow no longer redraws everything that stands still in a height field collider every frame.
- `VegetationField3D` streaming its tiles sent its far colour and forest floor maps as new textures twice a second, which rebuilt the materials of the whole ground and marked every piece of it as changed (30 ms frames in a large valley). It also read its canopy map back from the GPU each time.
- Forward+ and Mobile: far sun shadows of the main view shifted slightly while a second view was drawn.
- The visibility resolve of MultiMeshes shades each of them right when a single mesh, or a MultiMesh with other colours or custom data, has the same material (`rendering/forward_clustered/visibility_resolve_multimesh`).
- Variable rate shading with a texture (`Viewport.VRS_TEXTURE`) under dynamic resolution: the texture now covers the part of the buffers a frame draws, instead of the whole buffers, and follows it when the size moves. A resized window no longer loses the rates in the Once update mode.
- Path tracing without transparency layers, and the view from under water, draw the water's caustics map again (#725).
- With more than 32 cut-outs in a sea, the ones nearest the camera are picked again as it moves.
- Water: a lamp value sent with random numbers in its unused places had river materials updated every frame.
- Water in raster mirrors the hills and trees behind it as far as the screen shows them. Rivers looked only 24 m along the mirrored ray and lakes 240 m, so water seen at a flat angle mirrored open sky where a hillside stands.
- Raster water behind reeds, grass or a railing no longer shows pale fans of bare sky: the mirror ray's march carries on behind what merely stands in front of it.
- PhysXWaterSurface3D: water that no view sees also rests with surf breaking far away, or while wet ground, bent grass and spray read its height. Breaking lips out of view are no longer drawn. New performance counters `water_steps` and `water_steps_rested`.
- Water: a crash when the last body stops churning white water (#625).
- Breaking waves' lips are drawn on phones whose GPU passes 28 vectors to a pixel, such as Adreno: the sea's shader needs 20 at most. (#1160)
- A shader's varyings handed from `fragment()` to `light()` no longer count against the device's limit. (#1160)
- A looped `AudioStreamWAV` whose loop ends at its last sample no longer reads one sample past its data, which could stop an app on Android (a waterfall's sound did). The loop now ends before `loop_end` in every loop mode, points outside the data are held inside it, and an empty loop plays the sound once.
- Weather held still (`WeatherMap3D.time_scale` 0) updated all its cells on every physics step instead of `update_rate` times a second.
- The sky's low resolution table and the distant rain shafts read the clouds one physics step behind the sky itself.
- Meshes created on loading threads could crash the engine at start-up on processors with many cores: their background cluster and meshlet builds now start on the render thread.
- Shaders, materials and rock materials made or freed while others load no longer change shared lists without a lock.
- Freeing a shader while another thread made one could delete the new shader's lock, and freeing a uniform set could call the new set's callback. Turning on a shader group while shaders are freed no longer reads a freed one, and the redraw request is safe to set from any thread.
- A world or viewport made on a loading thread while a frame started could crash the engine, as could a compositor or an on-screen notifier.
- An old handle no longer logs "Attempting to use an uninitialized RID" while its place is given to a new resource.
- A warning printed without a source line read its text from freed memory.
- `TerrainGenerator3D`: a waterfall's pool centred past the edge of the world no longer leaves a hole without a height inside it. Fallen blocks stood in it at no height, and each printed warnings ("Vector3 cannot be normalized").
- `RockField3D`: the points that seat a stone are made once for all worker threads; on a phone's processor a second thread could read them half made.
- `CaveNetwork3D`: the ground of an entrance by the edge of the world joins the landscape there (its slope was read past the edge, where there is none).
- `PhysXRiver3D`: a river that turns almost straight back no longer reports water far away from the turn, and refuses far places as fast as any other. (#972)

### Performance
- Terrain: with a still camera the ground page store no longer bakes about one page every frame. A page of a few pixels keeps its place while it is in view, and a page takes another's place only when it serves enough pixels more to pay for its bake.
- GroundSurface3D: on wet ground without prints the standing water no longer runs every frame. It starts when a print reaches the ground water. `get_gpu_water_steps()` counts its steps.
- PhysXWaterSurface3D: the water's shader compiles the normal and foam per vertex only with `normal_mode` Per Vertex, and works out the foam against rocks and bodies once per pixel instead of twice. PhysXWaterSurface3D and PhysXRiver3D hold one copy of the foam's pattern for both phases of the current. Smaller shaders in both renderers, the same picture.
- PhysXWaterSurface3D: in Forward+ a sea over generated ground and a lake beside it share one shader instead of building two almost equal ones.

### Removed
- The project settings rendering/rendering_device/pipeline_cache/kept_builds and seed_from_previous_build: every build now shares the cache.

## build-a7f97b69 (2026-12-22)

### Added
- Path tracing: surfaces with a cluster LOD hierarchy carry an opacity micromap baked over the hierarchy's own triangles, on captured copies, cached static levels and CLAS built from streamed geometry pages, so alpha-tested foliage keeps its micromap when cluster LOD is on.
- Mesh clusters: foliage hierarchies bound the area a group may lose where the cut draws it (`rendering/gpu_driven/cluster_foliage_coverage_error`, square pixels), so distant leaves keep their coverage instead of thinning out.
- Mesh clusters: foliage hierarchies (`mesh_set_cluster_foliage()`) are built only with geometry streaming on, as nothing else reads them.
- Path traced rays steer streamed geometry: closest hits report the groups they hit and their ray cone width, those groups stay resident, and copies only bounces reach load the detail those rays resolve, as NVIDIA's hit-based streaming does (`rendering/streaming/hit_streaming`, off until a 4090 A/B; devices with cluster acceleration structures).
- `rendering/streaming/quantized_positions` (off): streamed geometry pages store positions on one fixed grid per mesh (at most 0.015 mm error), bit-packed per cluster, so the geometry pool holds more.
- With `rendering/streaming/gpu_page_clas_records` on, quantized pages are decoded for their cluster builds on the GPU, in the record pass.
- Streamed geometry draws in the raster from its resident pages: a GPU cut per camera and shadow view, drawn by the mesh shading path, asking for the pages it misses (`rendering/streaming/raster_pages`, off until a 4090 A/B). Cached page files of compressed meshes rebuild once.
- Geometry streaming: omni lights' dual paraboloid shadows draw from streamed pages (identical to the vertex path at full detail), and multiview (XR) passes do too where the GPU runs mesh shaders in multiview (multiviewMeshShader).
- Path tracer: cached levels of detail of streamed static meshes can build their ray tracing clusters straight from resident geometry pages, and hits read those clusters from their pages (`rendering/streaming/path_traced_pages`, off until a 4090 A/B; devices with cluster acceleration structures).
- Streamed static meshes can free their GPU vertex and index buffers while every pass draws them from geometry pages, keeping a copy in system memory and bringing them back a frame after a pass needs them (`rendering/streaming/release_mesh_buffers`, off until a 4090 A/B).
- `BERLENGA_PAGE_CLAS_RECORDS_VERIFY=1` checks GPU-written page cluster build records and decoded positions against the host's on every streamed load.
- `rendering/streaming/gpu_page_clas_records` (off): cluster acceleration structure build records of streamed geometry pages are written on the GPU from the pages, one job per loaded group, instead of encoded and uploaded per cluster.
- Precheck step "smoke streaming self-tests": the geometry streaming, CLAS pool and page CLAS record self-tests on lavapipe.
- HDR output: HDR10 (PQ) swap chain on Vulkan, picked by `display/window/hdr/output_encoding` (Auto uses it when DLSS Frame Generation can run, which takes no scRGB back buffer), with frame generation UI recomposition kept on in HDR (#592).
- HDR output on Android, on the HDR10 path (#592).
- rendering/pathtracing/inline_shadow_call_batch (2): an inline shadow ray gathers the custom-shader surfaces it passes and runs each shader's shadow test once after the walk, none when an opaque caster blocks it. Same image.
- rendering/pathtracing/inline_shadow_rays_auto_batched (off): automatic inline shadow rays also cover scenes with back-lit or cut-out custom shaders (grass, bamboo) when the shadow callables run batched after the walk. Same image.
- rendering/pathtracing/inline_shadow_rays_auto (on): shadow rays go inline in the frames where no traced material needs its own shadow any-hit (and no procedural or swept-sphere geometry exists); render_mode rt_opacity_albedo leaves are decided in the query from their albedo alpha. Same image, traced otherwise.
- `rendering/streaming/level_blas_pool_mb` (0, off): the path tracer's cached cluster LOD level acceleration structures live in one fixed buffer, the levels unused longest giving way when it is full. New memory category `level_blas_pool`.
- Scanned textures loaded at run time: devices that cannot sample BC (phones) compress them to ASTC 4x4 and their normal maps to EAC RG11, at the same size as BC7 and BC5, kept in the world cache. The Android and iOS templates build with the encoders (`astcenc_export_templates`, `etcpak_export_templates`).
- `Haptics` singleton and `HapticPattern` resource: presets, crisp transients, continuous events and patterns with intensity and sharpness on iOS (Core Haptics) and Android (compositions, API 36 envelopes, waveforms), `.ahap` import, capability queries, an enable switch, master strength, rate limit and low power scaling (#590).
- `AudioSession` singleton: runtime audio category, interruption and route change signals, output route, other-audio hint, Android audio focus, and iOS media services reset handling (#591).
- Mobile renderer: MultiMeshes of 64 or more instances are culled per instance in compute for the camera and each shadow view, with level of detail and visibility-range crossfades per instance, as on Forward+ (`rendering/gpu_driven/multimesh_culling_mobile`, #604).
- `RenderingDevice` feature for indirect draws that start past the first instance (Vulkan `drawIndirectFirstInstance`).
- Screen-space ambient occlusion on the Mobile renderer (`Environment.ssao_enabled`): a depth prepass, normals rebuilt from depth and Forward+'s SSAO, read as ambient occlusion in the scene shader. Works with MSAA; off leaves Mobile unchanged (#595).
- Mobile renderer: bake pass pipelines are compiled ahead of the first bake, as on Forward+ (#604).
- Thermal state on `OS` (`get_thermal_state()`, `get_thermal_headroom()`, `thermal_state_changed`) from Android's thermal API and Apple's `thermalState` (#610).
- Thermal steps in the quality ladder (`rendering/quality/thermal/*`, off): a hot device caps dynamic resolution's scale first, then the frame rate (#610).
- Dynamic resolution on the Mobile renderer under FSR 1 or Snapdragon GSR 1 (#610).
- Snapdragon GSR 1 spatial upscaler (`Viewport.SCALING_3D_MODE_GSR`), one fragment pass; FSR 1 now runs on the Mobile renderer (#610).
- Phone rows in the quality ladder under the Mobile renderer: texture budget, sun shadow atlas, fog grid, SDFGI cascades (#610).
- `RenderingServer.mesh_set_cluster_foliage_cards()` and `PlantGenerator.set_cluster_foliage()`: streamed foliage pages keep leaf cards out of the cluster simplification and drop each group of cards only once the plant shader's card reduction has shrunk all of them, so whole vegetation fields draw the same leaves from pages as from the vertex path (no thinner horizon, no pop where plants swap to pages).
- Geometry streaming: MultiMesh copies draw from their geometry pages too (Forward+ mesh shading with `rendering/streaming/raster_pages`): each view's page traversal walks the copies the MultiMesh cull keeps, each copy only as far down the hierarchy as its distance allows, so plant fields of foliage meshes draw streamed, border-dilated leaves.
- Geometry streaming: page draws of materials that move vertices in `vertex()` (plant sway) cull clusters by spheres grown by the reach the mesh declares in its custom AABB, without normal cones; with no declared box they still draw every listed cluster.
- Path tracer: `rendering/pathtracing/path_core` 2 runs each bounce as a wavefront: the bounce rays are traced and their hits recorded, sorted by material, shaded by one compute kernel per material, then the shadow and sky rays the shading asked for are traced. Same image; off by default.
- Path tracer: `rendering/pathtracing/path_core` 1 and 2 run a pool of whole rows through every pass at a time, so the path state buffer holds a pool of up to 262144 paths instead of the whole frame (60 MB and 143 MB at most).
- Precheck: a Mobile renderer smoke on lavapipe (`docs/bench/mobile_smoke`), compared shot by shot with Forward+ and also drawn with Compatibility, failing on any shader, uniform or render graph error (#613).
- Path tracing: cached cluster LOD levels of static copies (`rendering/pathtracing/cluster_lod_static`) are built from CLAS in the fixed CLAS pool when cluster acceleration structures are on; levels share resident page groups and are freed after 120 unused frames.
- Path tracing: RTX Mega Geometry cluster BLASes (`rendering/pathtracing/cluster_acceleration_structures`, off by default; Vulkan with VK_NV_cluster_acceleration_structure). Animated and captured surfaces are instantiated every frame from per-LOD cluster templates, with opacity micromaps on animated foliage.
- Path tracing: cluster LOD for captured copies (`rendering/pathtracing/cluster_lod`, `cluster_lod_pixel_error`, `cluster_lod_budget_mb`): each copy traces a cut of the mesh's cluster hierarchy at its screen error, under a CLAS budget. `BERLENGA_CLUSTER_LOD_STATS=1` prints what the cuts trace.
- Path tracing: with geometry streaming on, the cut traces only resident page groups and requests the finer ones it needs (Nanite-style), so a copy never shows a hole while its pages load.
- Mesh clusters: hierarchy groups fit 128 KB geometry pages; `RenderingServer.mesh_set_cluster_foliage()` builds a border-dilated hierarchy for leaf-card meshes' pages only.
- Geometry streaming: page files on disk (`rendering/streaming/geometry_page_cache`), baked and packed at export; exported games read them from the package.
- Water bench `--dlss=S` (path traced through DLSS at scale S) and the timing switch `BERLENGA_RT_RADIANCE_OPAQUE=1` (camera and bounce rays run no any-hit).
- Path tracer: `rendering/pathtracing/shadow_transmittance_roulette` (off by default) plays Russian roulette on the light a shadow ray carries through back-lit and transmissive casters, so a ray through dense grass runs fewer caster materials.
- Software rasterizer for small triangles: with `rendering/gpu_driven/software_raster` (off by default) and the visibility resolve on, the camera's prepass rasterizes clusters of static opaque meshes whose triangles are small on screen in compute, as Nanite does.
- Stochastic texture filtering: spatial shaders get STOCHASTIC_FILTERING and STOCHASTIC_RANDOM, true wherever the frame is averaged afterwards (TAA, temporal upscalers, the path tracer). TerrainMaterial3D reads one projection and one hex tile for each layer's colour instead of their weighted blend. Setting rendering/textures/stochastic_filtering (on).
- Software rasterizer: `rendering/gpu_driven/software_raster_edge_bound` (off) splits clusters by their longest triangle edge measured at build, as Nanite does.
- Software rasterizer vertex reuse: `rendering/gpu_driven/software_raster_vertex_reuse` (off) transforms each cluster vertex once in shared memory instead of once per triangle corner.
- PhysXWaterSurface3D: the plunging lips can be shaped on the GPU from one small record per crest ring (`physics/physx_3d/water/breakers_gpu`, off until measured; `breakers_gpu_samples` sets the curl's sample count). Both lip settings apply on the next frame.
- GPU lips options, off until judged: `breakers_gpu_root` sets each lip's root on the surface as drawn this frame; `breakers_gpu_splash` adds the splash-up the landed jet throws ahead of it. `breakers_crest_spacing` sets the distance between the lips' cross-sections.
- Water bench: `--ab` also flips project settings in one launch and reports physics and lip time.

### Changed
- Dynamic resolution now also covers the ray-traced GI tier and full-resolution SDFGI and VoxelGI, which previously held the frame at full size.
- The render graph orders the independent commands of each level so a frame changes between copy, draw and compute work as few times as it can, chosen over the whole frame. On NVIDIA GPUs before Blackwell each change is a wait for idle. Frames are unchanged. Setting `rendering/rendering_device/engine_order` (on); `RD_GRAPH_STATS=1` prints the changes per frame.
- The boot splash's live mark stops rendering once its light sweep ends; its last frame stays for the crossfade.
- Vegetation: plant fields flag their leaf-card and ranged meshes for foliage cluster pages. `mesh_set_cluster_foliage()` on a mesh that already has surfaces now reads them back asynchronously instead of stalling every frame in flight.
- Geometry streaming page files (format 2) store each page zstd-compressed when that makes it smaller, decoded by the streaming worker that reads it; existing page files are rebuilt once under new names.
- Spatial shaders: `IN_CLUSTER_PAGES` is now true in Forward+ draws that take streamed page clusters (paged mesh shading variants), so the plant shader leaves its leaf cards unshrunk there; paged MultiMesh copies read the MultiMesh cull's visible list through one accessor.
- The water nodes (`PhysXWaterSurface3D`, `PhysXRiver3D` and the rest) moved into their own `water` module, which needs no PhysX SDK, so they build on Android, iOS, macOS and the web. Class and setting names are unchanged (#595).
- Plant shader: the card reduction also runs on streamed page draws.
- Path tracing: with `rendering/streaming/release_mesh_buffers`, streamed meshes' buffers stay only while traced geometry rows or queued cluster builds point into them, instead of for good once traced.
- Path-traced frames with traced transparency skip the cull's raster-only work (pairing, occlusion buffer, render list walk); `rendering/pathtracing/pt_only_culling`.
- Path tracing: with `rendering/streaming/release_mesh_buffers`, copies traced at cached cluster LOD levels built from geometry pages no longer keep their mesh's vertex and attribute buffers resident, so streamed surfaces that are only traced from pages can release them.
- Release workflow: jobs on a self-hosted Mac keep it awake (caffeinate) so a sleeping laptop no longer stalls a build.
- Release workflow: on a self-hosted Mac, iOS simulator template slices are skipped (device exports only), cutting the Apple builds from 12 to 8.
- Release workflow: after publishing, keeps the newest three published releases and deletes drafts and older releases with their tags; workflow artifacts expire after 3 days (14 for build-only runs).
- Release workflow: a mac_runner input sends the macOS and iOS jobs to a self-hosted macOS runner instead of GitHub hosted Macs (hosted stays the default).
- Rivers carry dissolved organic matter and fine silt from measured stream data (new PhysXRiver3D dissolved_organic_absorption and clarity), and light leaving water obeys the n-squared radiance law in both renderers, so water looks darker and browner, as real water does.
- Path tracing: past `rendering/pathtracing/medium_max_scatter_events`, a path in water goes on scattering in the similar medium (sigma_s (1 - g), isotropic) instead of only absorbing, so the cap keeps most of the water's multiple scattering.
- PhysXWaterSurface3D: the plunging lips are built and packed for the renderer on the surface's own thread and handed over later in the same frame, so the tick no longer waits for them; the same lips (`physics/physx_3d/water/breakers_thread`, on).

### Fixed
- Dynamic resolution: screen-space ambient occlusion and indirect light no longer read leftover texels along the rendered part's right and bottom edges.
- Dynamic resolution with the software rasterizer on: the small-triangle pass rasterized against the full buffer size while the frame drew a smaller part; it now covers the rendered part.
- Path traced hits on streamed geometry pages of compressed meshes read the page's float positions as 16-bit values; they now read float positions and take the tangent angle from the page's compressed position stream.
- Geometry streaming: pool slots are 128 KB aligned whatever offset the allocator gives the pool buffer; small pools no longer read pages at wrong addresses. New bench docs/bench/geometry_streaming (streaming gate: teleport settle, quarter pool vs its quality scaling).
- Vulkan: on Mesa lavapipe, half floats are reported unsupported, so the Mobile renderer builds its 32-bit scene shaders there; lavapipe's half-precision build lost the direct light of built-in materials (dark and flat). `BERLENGA_LAVAPIPE_FP16=1` keeps half floats on to recheck newer Mesa versions.
- macOS and iOS builds find MoltenVK again with Vulkan SDK 1.4.370 or newer, which made it an optional install component.
- Metal: frame fences wait for the GPU instead of giving up after a second, failed command buffers are logged, and push constants no longer carry over between shaders or overflow their buffer.
- Metal: fixed a crash on quit when a shader library was recreated while the old one was still being freed (the shader cache is now locked and each library frees only its own entry).
- GPU MultiMesh culling: MultiMeshes drawn in the blended pass keep their records' order (each record writes its own slot, then one workgroup compacts the list in order), so frames repeat from one launch to the next; before, survivors were appended by an atomic counter and blended in thread-scheduling order.
- Mobile renderer: large static meshes no longer queue cluster builds that nothing collects, which kept a copy of every such mesh's arrays in CPU memory (#608).
- Compatibility: the terrain material's ground prints compile (no textureGather there) (#607).
- iOS haptics logged an error on every successful vibration and never restarted the haptic engine after a reset or stop (#590).
- Mobile and Compatibility renderers: a MultiMesh of 64 or more instances fading itself out of its visibility range no longer has that range widened for a per-instance test these renderers do not run, so near and far versions no longer both draw (#609).
- Mobile and Compatibility renderers: spatial shaders that read `PREV_TIME` (swaying grass and generated plants) compile again; Mobile gives last frame's time as Forward+ does, Compatibility the current time (#604).
- Mobile renderer: a sky background no longer stops the render graph with "Command can't have itself as a dependency" when the opaque pass samples the sky radiance and its first layer together; the pass keeps its remaining barriers (#597).
- Mobile renderer: the terrain virtual texture's bake pass now writes its pages, so the ground reads them as on Forward+ instead of baking pages it never used (#604).
- Mobile volumetric fog stays off with a warning on devices without RGBA16F storage images (#610).
- Mesh clusters: hierarchy groups are split into page-sized runs by the page's real layout (32-byte cluster records, 16-byte alignment of each stream), so no group overflows a 128 KB geometry page any more ("Group N needs ... bytes, more than a 131072-byte page").
- Streamed MultiMesh copies: record room counts each copy's root rows and is kept per copy, so jobs of meshes with many root rows no longer overflow and draw only their roots.
- Geometry streaming: paged MultiMesh plants no longer lose leaves or whole copies while their pages load. Each copy takes its room in the draw record as one block, records are sized from the cut each copy draws once its pages are in, and room is kept for every copy's always-resident root cut; a streamed surface draws from pages only once its page requests have stopped (the vertex path draws it until then); and a paged MultiMesh handed back to the vertex path draws from a cull job of its own (it drew nothing before).
- Path tracing: emissive surfaces traced at a cached cluster LOD level (`rendering/pathtracing/cluster_lod_static`) are light-sampled on that level's own triangles, read from their geometry pages when the level streams, instead of on the full-detail triangles under it, so light samples land on the surface rays hit and streamed surfaces' emissive sampling no longer reads the mesh buffers.
- SDFGI: the voxelisation pass's uniform set provides the terrain virtual texture's page feedback binding again, so SDFGI scenes no longer fail to build it ("Binding (47), set (1) not provided") and voxelise nothing; depth-only passes bind an unused feedback buffer, which also keeps them from being ordered after the colour pass.
- The sea no longer shows a strip of dry sand where the generated ground ends (#630).
- Fixed materials drawing nothing when a shader group (such as the terrain page bake) was turned on right after their shader code changed: the other groups kept variants compiled from the old code, so the material's textures bound one or more slots off.
- The visibility resolve now takes meshes drawn by clusters, and compiles again for materials since mesh parts landed.
- macOS and iOS builds link again: mesh shading draw commands are loaded per device, since a static MoltenVK does not export them.

### Documentation
- Class reference: the water project settings under `physics/physx_3d/water/` (plunging lips, live water on the GPU, flow bakes, shader feature variants, shared-memory FFT).

## build-21375e38 (2026-12-21)

### Fixed
- Path tracing: empty hit groups (pending slots, the sentinel) are no longer built as shaderless pipeline libraries (VUID-VkRayTracingPipelineCreateInfoKHR-pLibraryInfo-07999); they are the linked pipeline's own groups, with group handles remapped to the same order.

## build-b69c41aa (2026-12-20)

### Fixed
- Anisotropic materials with a normal map light correctly in raster: the anisotropic lobe now uses a tangent frame squared to the normal-mapped normal, as the path tracer does.
- Plant impostors and ray planes take the tree leaf shader's per-tree crown tone (and other uniforms left at their shader default), which they read as zero before.
- Path tracing: a captured plant MultiMesh whose kept records changed dropped out of the traced scene for a frame or two.
- Far grass seen from behind no longer turns its blended normal towards the ground: raster and path traced far swards take the sun and slope light on both blade faces.
- Raster grass no longer takes almost the whole sky in the gaps between near blades: an undercoat counts the taller sward's leaves above it, and the ground under the sward sees the sky through every layer (`grass_ground_ao()`, also in TerrainMaterial3D). Far swards are unchanged.
- GPU MultiMesh culling: a MultiMesh with instance bones (rigged trees) is culled per drawn instance, not per bone record, so its draw no longer skins instances past the last one.
- Plant sets loaded from the world cache share the trees' bark and moss textures and the ray-plane shader with every other set in the process, as freshly grown sets do, instead of holding a copy each; sets grown on several workers at once share them too.
- Path tracing: captured MultiMesh copies (grass) run their shader with their own instance transform, as raster does. Every blade of a tile had read the tile's origin as its base and its height off the node, so captured grass shaded a tile at a time and too light.
- The path tracer's primitive count for MultiMesh records written on the GPU now counts the level of detail each record traces and leaves out culled records, instead of the full mesh for every record.
- The visibility resolve's shaders compile again since mesh parts landed, and mesh parts are drawn forward instead of resolved.
- Rigged trees: a branch now rides its parent's bend only as far as its fork (`TreeGenerator.RIG_ATTACH`), so stems that fork low no longer stack each other's whole bends and crowns sway by the measured amounts.
- Hazel stems follow measured hazel shrubs (thickest stem 6.9 cm at 6.8 m, was 23 cm), so the shrub sways in the wind instead of standing rigid.

### Added
- Android: the boot splash ring shows from the first frame of a launch. The app draws it natively while the engine starts and hands over to the engine's splash in the same place; the system launch screen takes the splash colour, without an icon.
- Dynamic resolution for path-traced views under DLSS: the render size moves frame to frame inside fixed buffers to hold a frame-rate target (`rendering/scaling_3d/dynamic_resolution`), keeping reuse history across size changes.
- `ArrayMesh.ray_planes` / `RenderingServer.mesh_set_parts_ray_planes`: a stand-in the path tracer traces in place of a mesh's parts for far instances of a MultiMesh of it (with `rendering/pathtracing/mesh_lod`), switched per instance at four times the mesh LOD threshold. `PlantGenerator.add_ray_planes` bakes three crossed opacity-micromap planes of a plant's parts; tree far meshes with instanced shoots carry them (`TreeGenerator.ray_planes`, on). The planes carry each side's leaves and the crown's own shade (the shoots' visibility over the planes', with leaf scattering), so far crowns keep the shoots' brightness.
- Path tracing: grass past the rest distance traces as instances of a few shared rest blades (`render_mode rt_vertex_rest_variants`, `RenderingServer.instance_set_rt_rest_variants()`), each copy through its own rest transform, instead of a captured BLAS per tile. Blades a tile drops at rest take no TLAS row. Hits still shade every blade from its own instance data.
- Landscape bench: a `--shots` line can set its own DLSS scale (`--realtime=S`), DLSS presets (`--sr-preset`, `--rr-preset`) and timed frames (`--time-frames`), so scale and model A/Bs share one launch.
- Grass and landscape benches: `--time-ci=TOL` stops a timed window once its median is settled to TOL (fixed `--time-frames` windows unchanged).
- Merged path-traced MultiMeshes carry their surface's opacity micromap, so cut-out leaves skip the any-hit there too: small MultiMeshes, tree shoots and bamboo twigs under MultiMesh records, and their wind captures.
- Mobile renderer: SDFGI bounced light (`rendering/global_illumination/sdfgi/mobile/enabled`, off by default). Mobile voxelises the scene into SDFGI's cascades with its own SDF pass, updates the probes as Forward+ does, and every surface reads the probe grid (the per-object lookup Forward+ uses for moving objects; Mobile has no screen-space gather). Cascades are 64 cells (`mobile/cascade_size`, 64 or 128) instead of 128.
- Mobile renderer: volumetric fog (`rendering/environment/volumetric_fog/mobile/enabled`, off by default). The same froxel fog as Forward+ (sun and its shadow, fog volumes, omni, spot and area lights) in a smaller grid (`mobile/volume_size` 48, `mobile/volume_depth` 32), composited by opaque, transparent and sky passes.
- Windows release builds can be made with link-time code generation and profile-guided optimisation (`pgo=generate|use`, release workflow `codegen` input) (#581).
- Path tracer: `rendering/pathtracing/shading_normal_adaptation` (off) keeps normal-mapped detail at grazing views, adapting the shading normal only where its reflection of the view would go below the surface (Iray).
- Shading language: `render_mode rt_vertex_far_rigid`, a far rest (`rt_vertex_far_rest`) for fields of many small copies such as grass: where the path tracer rests the surface it traces rigid instances of the rest mesh and never builds a tetrahedral cage for it.
- SSAO visibility-bitmask mode (`rendering/environment/ssao/visibility_bitmask`, off by default; thickness `visibility_bitmask_thickness`): a horizon scan where each depth sample is a slab of finite thickness, so thin geometry such as grass and foliage occludes only what it covers.
- Rigged trees (TreeWind3D) publish a motion bound from their solved bone poses: GPU MultiMesh culling grows their boxes by it, and cached sun shadow cascades with texels over four times it keep their shadows instead of redrawing them every frame.
- Weather: `WeatherMap3D.add_gust_front` sends a travelling gust front across the map (a squall's outflow, a train's slipstream): every wind reader, the world contract's `wind_at` and the shaders' `weather_wind` feel it, with a measured rise and decay, a Gaussian across its path and the Wood et al. outflow profile with height.

### Changed
- Path tracing with `rendering/pathtracing/mesh_lod`: a captured mesh part under MultiMesh records (plants in wind, such as bamboo twigs) is captured only for the records (plants) that keep their motion. Each record rests on its own once out of view past the rest distance with its shadow out of view too, past the capture budget's distance (now counted record by record, nearest first), or, with a declared `GeometryInstance3D.vertex_motion_bound`, once that motion is under four times the mesh LOD threshold on screen. Resting records trace the part's level of detail and far planes.
- Path tracing with `rendering/pathtracing/mesh_lod`: a MultiMesh of wind-rigged trees (MultiMesh instance bones, such as TreeWind3D's) is captured tree by tree. Each tree keeps its sway until it rests by the same tests as plant parts (out of view with its shadow out of view, past the capture budget's distance, or its `vertex_motion_bound` under the on-screen tolerance); resting trees trace rigid in their bind pose.
- The vertex capture budget counts a rigged tree as one copy instead of one per bone, and no longer flips captures on and off at its edge.
- Precheck: every lavapipe launch stops at its first failing log line and after a silence limit (hang), instead of running to its hard timeout.
- Precheck memory stage: a run that reaches the 1800 s limit after the scene settled is judged on the settled samples it took (at least 8), instead of failing; it still fails when surfaces were pending or too few samples came.
- With `rendering/pathtracing/mesh_lod`, the path tracer traces each tree in a MultiMesh at the level raster draws it, with raster's thinned and grown shoots (mesh parts under MultiMesh records), instead of every shoot at the nearest tree's level.
- Scanned normal maps loaded at run time (terrain layers, stones, cliffs, caves, snow, mud, sand) are now BC5 compressed, a quarter of their memory, with `rendering/textures/scans/compress`.
- Screen-space sun shadows are on by default in Forward+ (`directional_shadow/screen_space_shadows`); they bring near grass closer to the path-traced image.
- Trees: thin twigs in the shadow-only wood levels are simplified along their axis within the level's error, cutting shadow wood triangles by about a third on trees grown without instanced shoots.

## build-a82e46af (2026-12-16)

### Changed
- `PlantGenerator.bamboo_parts` is on by default: a bamboo culm's leafy twigs are instanced parts, also under MultiMesh records.
- Geometry streaming: every cluster in a geometry page carries its bounds (a sphere and a normal cone) for culling, page format 2. Cached page files rebuild once.
- GrassField3D: tiles build their candidate blades about three times faster on the main thread, with the same blades (#441).
- Path tracing: opacity micromaps are on by default (rendering/pathtracing/opacity_micromaps), so alpha-tested foliage skips most any-hit calls; indirect rays read them two-state.
- `PIPELINE_STALL_LOG` lines say whether the waited-for pipeline was precompiled or missed, which framebuffer format precompilation assumed, and name generated material shaders by their code.
- Generated far trees draw their shoots as instanced parts, using far less memory (#537).
- Path tracing: MultiMesh copies (plants, grass, rocks) trace as instances of their mesh's one shared BLAS by default (`rendering/pathtracing/multimesh_merged_blas_max_triangles` 65536 -> 256), with their top-level records, per-copy level of detail and off-screen cull written on the GPU (`rendering/pathtracing/gpu_tlas_records`, now on).
- Vulkan: acceleration structures built to be compacted keep their full-size storage in a memory pool of their own, so the space they free doesn't fragment the blocks other data lives in.
- `RD_MEMORY_REPORT` prints the free space inside allocator blocks as ranges (count, largest, mean).
- TerrainMaterial3D: the cliff relief's two normals and its ledge shadow each run from one call site, and the layers share their tone and clod terms, about a third less ground fragment shader code in all.
- Finished tetrahedral cages land under a per-frame upload budget, `rendering/pathtracing/tet_cage_upload_budget_mb` (8 MB), instead of one step a frame each, so a meadow's small grass cages arrive together rather than over hundreds of frames.

### Added
- Geometry streaming: the persistent CLAS pool on the GPU. Streamed groups' cluster acceleration structures are built into scratch, placed by a device allocator (one block per group, never moved while resident, so BLASes built from them stay valid) and moved into one fixed buffer (`rendering/streaming/clas_pool_mb`, 0 picks VRAM / 48 between 256 MB and 2 GB). The host only loads groups whose blocks are sure to fit. RenderingDevice gains cluster moves (`CLUSTER_OPERATION_MOVE_OBJECTS`) and per-structure built sizes. Memory report category `clas_pool`. Not used by the path tracer yet.
- Spatial shaders: `IN_CLUSTER_PAGES` built-in (true where the cluster page fetch draws the mesh; false until it lands), and a `card_reduction` switch on the plant shader, which turns its leaf card shrinking off under it.
- GPU-driven plant rendering: wind and plant state evaluated once per instance per frame in compute (`rendering/gpu_driven/instance_state`) (#441).
- GPU culling of MultiMesh instances into indirect draws: per-instance frustum, depth-pyramid occlusion, LOD bands and visibility ranges with a dithered crossfade (`rendering/gpu_driven/multimesh_culling`, `occlusion_culling`, `multimesh_lod`, `multimesh_visibility_range`) (#441).
- Cluster culling and a cluster LOD hierarchy for large meshes (`rendering/gpu_driven/cluster_culling`, `cluster_lod`) (#441).
- Two-phase occlusion for the depth prepass and colour-pass occlusion (`rendering/gpu_driven/prepass_occlusion`, `color_pass_occlusion`) (#441).
- Directional shadow casters culled on the GPU to what the camera can see receive their shadow (`rendering/gpu_driven/shadow_receiver_mask`) (#441).
- Grass and plants declare how far the wind can move them, so cached sun shadow cascades keep swaying vegetation whose motion they cannot resolve; trampling and other presses redraw only what they bend (#441).
- GrassField3D blades draw into the sun's shadow cascades with fewer rows where a cascade's texel cannot show the difference, about half the shadow triangles in a meadow (`shadow_lods`) (#441).
- PlantGenerator builds a static stand-in for each plant with leaf cards (a quarter of the leaves, grown to keep their area) for the path tracer's wide secondary rays (`ray_proxies`) (#441).
- Mesh shading raster path (Forward+, off by default until it is measured on a GPU): static meshes split into meshlets on worker threads (`rendering/mesh_shading/meshlets`), and shadow passes (`shadow_passes`) and the camera's depth prepass and opaque pass (`opaque_passes`) draw them with task and mesh shaders, skipping meshlets outside the view, facing away or, with `occlusion_culling`, behind the depth prepass (two-phase, sharing the GPU-driven culling's depth pyramid). Materials that move vertices and MultiMeshes that GPU culling already reduced keep the vertex path. RenderingDevice gains task and mesh shader stages and mesh task draws.
- Setting `rendering/lights_and_shadows/positional_shadow/moving_caster_min_screen_radius` (off): moving shadow casters smaller than this share of the screen are left out of positional lights' shadows, as Unreal's `r.Shadow.RadiusThreshold`. Cached still casters are kept.
- rendering/pathtracing/opacity_micromap_budget_mb (512) caps the scene's micromap memory; surfaces past it keep the exact any-hit test.
- Mesh parts drawn under MultiMesh records (plant shoots) now move with wind and other vertex animation in the path tracer: each part record is captured as the raster draws it, and hits read the part's and its owner record's data (`ASSEMBLY_CUSTOM`).
- Mesh parts draw under MultiMesh records, with `ASSEMBLY_MATRIX` and `ASSEMBLY_CUSTOM` in spatial shaders (#537).
- `ArrayMesh.parts_thinning` and `RenderingServer.mesh_set_parts_thinning()` thin a mesh's part records with distance (#537).
- `MultiMesh.rt_merged` keeps a part's merged path-traced structure when saved (#537).
- Path tracing: first-bounce paths the radiance cache can answer end before the hit material runs (setting `rendering/pathtracing/radiance_cache_before_material`, on by default) (#440).
- Path tracing: `RAY_PATH_FOOTPRINT` fragment built-in, the ray cone footprint widened after a diffuse bounce, for material level of detail on bounce rays (#440).
- TerrainMaterial3D: `bounce_lod` picks the ground's detail level from the bounce ray footprint in path tracing (on by default) (#440).
- Path tracing: rendering/pathtracing/path_core 1 traces one dispatch per bounce (camera pass, bounce passes in a raygen variant without the camera's code, finish pass) with each path parked in a buffer between them; same image as the single dispatch, off by default.
- Single-pass sun cascades (`directional_shadow/single_pass_cascades`) and the hidden-caster cull under volumetric fog (#495).
- TerrainMaterial3D: runtime virtual texturing (`rendering/terrain/virtual_texture/*`): the ground's layers are blended once into compressed pages around the camera, with side-projected pages for cliffs, GPU page feedback and per-frame `reads` for in-launch A/B.
- Path tracing: terrain bounces read the virtual texture pages only (`rendering/terrain/virtual_texture/bounce_pages_only`).
- RenderingServer: `scenario_bake_material_prepare()` compiles the material bake pass's pipelines with each material's others, and `scenario_bake_material_is_ready()` says whether a bake would wait for one; the terrain virtual texture bakes only once they are ready, so the first bakes never stall a frame on a compile.
- Shadow-only LOD levels (negative keys in `ArrayMesh` LODs) drawn only by shadow passes; trees cast their near-cascade shadows from them (#498).
- Optional visibility buffer resolve for Forward+: still opaque meshes shade once per pixel from the prepass's triangle IDs instead of in the colour pass (`rendering/forward_clustered/visibility_resolve`, off by default).

### Fixed
- Mesh shading depth passes compile again with single-pass shadow cascades (clip distances carried into the generated mesh stage).
- Mesh shading: the mesh stage's push constant carries the mesh part fields (`assembly`, band base and parts) that the shaders' `DrawCall` gained with mesh parts, so mesh-shaded draws read their meshlet buffer and flags at the right offsets again (they were 16 bytes short of what the pipelines require).
- GPU-culled MultiMesh shadows: a shadow pass that outgrew the instance buffer no longer fills the earlier cascades' draws again under its own view (crashed single-pass cascades, mis-culled the others on that frame); a multi-view MultiMesh job keeps its draw commands for every cascade.
- Instance uniforms on GPU-culled MultiMesh draws (tree parts) read the right instance while a record fades.
- Rendering: an instance counts as moved (motion pass, motion vectors) only when its transform changes, and a new instance (a mesh LOD swapped in) starts where it is instead of moving from the origin; setting a global shader texture to the texture it already holds no longer rebuilds every material that reads it. A terrain whose maps were republished each update drew every chunk in the motion pass.
- Web and Android export templates build again: the geometry page pool's PAGE_SIZE clashed with a macro those platforms define.
- A mesh whose parts have shadow-only LOD levels no longer grows its bounds as if the parts thinned one more step, which made far trees pick finer levels and draw more.
- Mesh parts under MultiMesh records no longer thin an extra step per shadow-only LOD level of the part mesh: camera views keep the parts their level of detail calls for.
- The path tracer's dynamic BLAS scheduler updates or holds a mesh and its parts together, so parts never lag the records they follow.
- WorkerThreadPool: quitting could hang forever in `exit_languages_threads()` when a pool thread woke for the exit while a task was still queued; it now gets woken again once the queues are empty.
- Pipelines could crash while being optimized when a shader's entry point had no local variables of its own and called a function that did.
- Vegetation: `VegetationSetup.make_bamboo_meadow()` no longer crashes with "double free or corruption" when the world cache is on (its plant generator was on the stack).
- Single-pass shadow cascades no longer read the cascade list out of bounds for draws that are not GPU-culled MultiMeshes (a crash on some Vulkan drivers).
- XR (multiview): no more uniform set and texture type errors every frame. The scene's render pass set is checked against a multiview shader, the tonemapper gets an array as its default glow, the final blit's set matches its blit mode, the cluster debug view reads one layer, and the two-layer refraction binding gets a plain texture. Precheck now runs an XR smoke frame.

## build-994bdbec (2026-12-15)

### Fixed
- Path traced frames could hang or lose the device on discrete GPUs after the acceleration structure scratch buffer shrank (a frame still in flight kept building with the freed buffer).
- Under the Compatibility renderer (Web included) the boot splash no longer freezes while material shaders compile: they compile in the background where the driver allows, a few per frame otherwise, and the splash waits for them.
- Path tracer: plants near the camera no longer bypass the vertex capture memory budget; captures are kept nearest-first and the rest trace their rest pose through cages, and the automatic budget is a sixteenth of VRAM, 256 MB to 1 GB (rendering/pathtracing/vertex_capture_memory_budget_mb) (#518).
- The editor froze silently while a plant field placed itself again after a terrain edit; that now shows a progress dialog, species by species.
- PhysX Flow's shader binary cache is kept per shader container format as well as per engine version, so builds with different container formats no longer reject and recompile each other's Flow shaders on every launch.
- A headless `--import` can no longer hang on a texture: a WorkerThreadPool pump thread takes no other task while it waits, and Betsy hands compression to the CPU when there is no rendering device (#519).
- Resources freed by an async readback callback at the start of a frame are kept until the frame submitted just before has finished, instead of being destroyed while it may still use them.
- A cached omni light shadow whose cube was remade (a new atlas size) drew only one of its six faces of still casters.
- Path tracing: a dynamic BLAS refitted under dynamic BLAS compaction is rebuilt once the bounds of its captured points grow past `rendering/pathtracing/dynamic_refit_area_ratio`, not only its instance AABB. Simulated hair (a fixed custom AABB) whose first build ran before the solver's first step kept a collapsed tree for good, and every ray tested nearly every strand.
- Path tracing: a bounds rebuild of an item larger than `dynamic_blas_build_triangle_budget` runs as the frame's first build instead of never.
- Skies with clouds no longer drop every cloud on every other frame after a second sky viewport (such as the boot splash) goes away.
- PhysXWaterSurface3D: no longer stalls the load waiting on pipelines it throws away. The surface takes its material only once its shader's features have settled, and the world cache remembers each surface's final features, so later runs compile that variant from the start.

### Changed
- The boot splash names the step under way (downloading, starting engine, loading scene, starting scene, compiling shaders, preparing path tracing) instead of a bare "Loading".
- WeatherMap3D: the cloud light grid's last stage (its filtered levels, the empty-space grid and the cloud sky map) runs on the worker pool, and the main thread only uploads the result: it held one physics step 80-90 ms about every 10 s.
- With `BERLENGA_SLOW_TICK_MS` set, WeatherMap3D prints `WEATHER SLOW STEP` with the time of each part of a slow physics step.
- DLSS: the Super Resolution preset is a player setting. `rendering/streamline/dlss_preset` offers only the models the DLSS runtime runs (`?` NVIDIA's pick per mode, `F`, `J`, `K`, `L`, `M`) and Ray Reconstruction's `?`, `D`, `E`, `F`; `Streamline.set_parameter` changes either at runtime (applies next frame) and refuses other letters with a warning; `Streamline.get_super_resolution_state()` reports `preset` and `ray_reconstruction_preset`.
- Export templates come as one .tpz per platform group: Windows and Linux in the main one, and Web, Android, macOS and iOS each in their own, so a download holds only the platforms it exports to.
- Positional lights redraw moving casters by their size on screen, not their distance, so a long lens keeps the light over its subject updating every frame (`positional_shadow/moving_caster_update`).
- Path tracing: merged MultiMesh copies read the source mesh's attributes and share replicated index buffers instead of copying them per copy (40% less ray-tracing geometry memory on a grass meadow, same image).
- `RD_MEMORY_REPORT` prints a parseable budget categories line, mesh and MultiMesh buffers carry names, and `RT_MEM_STATS` prints merged triangle counts.
- meshoptimizer updated to 1.3 (cluster LOD border dilation for foliage, faster meshlet and vertex codecs).
- A group added with a Callable keeps running on pool threads when a thread waits for it; only native and template groups have the waiting thread run their items.
- A thread waiting for a WorkerThreadPool task that no pool thread has started takes it off the queue and runs it itself (task retraction), so a wait for one pipeline no longer sits behind every queued compile; a pool thread that waits runs its awaited task before the rest of the queue. Resource loads stay on pool threads (`WorkerThreadPool::keep_task_on_pool`); `BERLENGA_WTP_WAIT_RETRACTS=0` turns it off.
- The path tracer records the materials each launch traced and builds their hit groups at start-up on the next launch (rendering/pathtracing/precompile/recorded_hit_groups), so each pipeline variant links once while a scene loads instead of relinking as each material arrives.
- Path tracing pipeline links go through the pipeline cache (rendering/pathtracing/precompile/cache_links), so a second launch of the same build can skip them, and the log splits library build time from link time (RT_LINK lines).
- The pipeline cache keeps the newest three builds' files (rendering/rendering_device/pipeline_cache/kept_builds) instead of only the current one, and a new build starts from the previous build's file (seed_from_previous_build), so two builds used in turn no longer wipe each other's cache and a new build's first launch reuses unchanged pipelines.
- Scanned textures that systems load from files at run time (ground layers and overlays, stones, cave walls, bark and wood detail) are compressed to BC7 as the importer would, a quarter of their video memory and of their bandwidth when sampled; the compressed copy is kept in the world cache, so only the first launch after a scan changes compresses it. Setting rendering/textures/scans/compress (on).
- Cached sun shadows keep their still layers in a pool per light, made as cascades first use them, and scroll each cascade within its own layer: a four-cascade sun holds 8 to 9 layers instead of 12, a two-cascade sun 2.
- Tetrahedral cages build about 5 times faster and on worker threads, landing over a few frames instead of stalling one; `rendering/pathtracing/tet_cage_async_build` turns that off for repeatable frames (#494).
- WorkerThreadPool: a thread waiting for a group task runs the group's items no worker has taken yet, so a main-thread wait no longer sits behind unrelated long tasks (`BERLENGA_WTP_WAIT_HELPS=0` restores the old wait).

### Added
- WeatherSkyMaterial cloud_light_budget (0 = off): past a ray's budget of cloud samples the cumulus march lights them the cheap way (light grid at the sample, no near detail or sky probes), bounding its longest rays.
- WeatherSkyMaterial cloud_sample_budget (0 = off) and cloud_sample_growth: past a ray's budget of cloud samples the cumulus march takes geometrically growing steps, bounding its longest rays.
- Editor freeze watch: with `BERLENGA_FREEZE_WATCH=1` the editor warns about every main-thread stall over half a second (drawing left out) that showed no progress; set to a file path it also samples the stalled stack every 50 ms there (Linux).
- Geometry streaming groundwork: self-contained cluster pages, a fixed video memory pool with coarse-to-fine loads and fine-to-coarse eviction, page files on disk read on worker threads, and the per-group allocator for cluster acceleration structures; not yet used by any mesh (rendering/streaming/geometry_pool_mb, max_page_uploads, min_page_age_frames) (#522).
- Vulkan: environment variable BERLENGA_PIPELINE_STATS prints the driver's statistics (registers, spills, as the driver names them) for every ray tracing and compute pipeline, and each ray tracing group's stack size, labelled with its shaders and specialization constants; nothing changes without it (#488).
- `BERLENGA_SLOW_POOL_MS` also prints every group or task wait longer than the threshold, with how long its first share queued and what each pool thread was running when the wait began.
- Path tracing: rendering/pathtracing/bounce_light_selection (off by default): a point a path reaches after a diffuse bounce traces one light ray instead of two, keeping either its sun/lamp sample or its sky sample in proportion to the light each would bring; the expectation is unchanged.
- Path tracing: rendering/pathtracing/ser_termination_hint (off by default): shader execution reordering also groups the bounce hits that will likely end in the radiance cache apart from those that shade on; the image is the same.
- DLSS Ray Reconstruction: specular motion vectors follow each reflector's curvature (thin mirror equation), so reflections in car bodies, chrome and curved panels stop smearing; primary surface replacement only runs on mirrors flat over the reflection distance. Setting `rendering/pathtracing/curved_mirror_motion` (on). Path tracing debug view Mirror Guides (`Environment.RT_DEBUG_MIRROR_GUIDES`) shows the decision per pixel. From NVIDIA's path tracer branch.
- Path tracing debug view Texture Mip (`Environment.RT_DEBUG_TEXTURE_MIP`): colours each primary hit by the mip its albedo texture is read at (red mip 0 to magenta 7+), mipmap bias included; metal mirrors show the mips of what they reflect. For checking that path tracing keeps raster's texture detail (from NVIDIA's path tracer branch).
- Path tracing: tiny far instances (opaque, smaller than a few pixels from the camera, sun shadow length included) leave shadow and bounce rays but stay visible to camera rays, like Unreal's ray tracing culling angle; off by default (rendering/pathtracing/tiny_far_cull, tiny_far_cull_pixels 4.0).
- RenderingDevice: cluster acceleration structures (VK_NV_cluster_acceleration_structure, RTX Mega Geometry): capability query, build sizes, template, instantiate and cluster BLAS records, cluster builds in the acceleration structure batch (count from a GPU buffer), and TLAS instances of a cluster BLAS (`blas_create_from_cluster`). Vulkan only; nothing uses it yet.
- RenderingDevice prints "RD lifetime:" when a GPU resource is queued for disposal on a frame after that frame came round and before its pending frees, so it would be freed while the frames in flight still use it; the precheck fails on the line.
- Positional lights keep their cached shadow when they and their casters moved together (a level slid under a still camera, a vehicle carrying its lamps, an origin shift): setting `rendering/lights_and_shadows/positional_shadow/rigid_motion_reuse`, on.
- Sky far-cloud panorama: far cumulus past `cloud_far_split` is drawn into a cylindrical horizon band a column strip per frame on async compute, shared by the screen and reflection passes, which march only the near part and merge the far clouds with parallax correction (rendering/environment/sky/far_panorama, off; far_panorama_size, far_panorama_elevation, far_panorama_frames).
- `BERLENGA_SLOW_PIPELINE_MS=N` (or `BERLENGA_SLOW_POOL_MS`) prints `SLOW PIPELINE` for each Forward+ material pipeline that took longer than N ms to create, with its pass and the material shader's path, size and first line.
- Slow tick trace (`BERLENGA_SLOW_TICK_MS`): slow steps now name the time their nodes spent inside RenderingServer and PhysicsServer calls, the slowest calls, and each RenderingDevice wait on the GPU outside frame pacing ("GPU WAIT" lines: synchronous readbacks, a full staging buffer, local device syncs; threshold `BERLENGA_GPU_WAIT_MS`).
- Precheck memory stage and tools/vram_gate.py: a path traced lavapipe run with RD_MEMORY_REPORT fails when any video memory category keeps growing after the scene settles, and the same script judges a log against a projected total and per-category budgets.

## build-c15a8d62 (2026-12-14)

### Added
- Boot splash on every exporter: the progress ring (default mark) or two-segment line now also runs with the Compatibility renderer (desktop, Android, iOS, Web), and the Web export's page draws the same splash while the game downloads, handing over to the engine's in the same place (`--boot-splash-from`).
- Boot splash: keeps drawing while the main scene loads on a thread, with a two-part progress line (loading, then shader and pipeline compiles with a percentage), a live light sweep over the default mark, and `SceneTree.release_boot_splash()` / `set_boot_splash_progress()` for a game's own loading screen; drawn in its own viewport so screenshots and stills never hold it (application/boot_splash/show_progress, on) (#456).
- `RenderingServer` rendering info `RENDERING_INFO_PIPELINE_COMPILES_IN_FLIGHT` and `RENDERING_INFO_PIPELINE_COMPILES_FINISHED` for warm-up progress (#456).
- Shadows: every directional shadow cascade keeps its still casters in a layer that scrolls with the camera by whole texels and redraws only the 128-texel pages whose casters changed; moving casters (including materials animated by TIME) are drawn over it each frame. New settings `rendering/lights_and_shadows/directional_shadow/near_cascades_cached` (on) and `cached_sun_turn_texels` (0.35) (#443).
- Shadows: `GeometryInstance3D.vertex_motion_bound` (and `RenderingServer.instance_geometry_set_motion_bound`) declares how far a material moves its vertices; a wind-swayed caster counts as still in a cached cascade whose texel exceeds four times it (setting `cached_motion_bound`, on). `bump_motion_version` redraws the pages a caster covers after a change its properties do not show; instance shader parameters now redraw them too.
- Export templates for Web (threads, no-threads and GDExtension variants), Android, macOS and iOS in the release's .tpz, next to Windows and Linux. PhysX is not available on these platforms; the Web runs the Compatibility renderer.
- DLSS frame generation project setting, `rendering/streamline/frame_generation` (Off by default, 2x, 3x, 4x, Max), with the UI handed over separately so it is not warped in generated frames (`rendering/streamline/frame_generation_ui`) (#450).
- `Streamline.get_latency_report()`: Reflex's latency report averaged over its last 64 frames (#450).
- HLOD3D bakes compact heavy meshes (trees) into octahedral impostors drawn as one MultiMesh per cell and kind; the path tracer keeps the real meshes (`HLOD3D.impostors`, on by default) (#447).
- Baked impostor atlases stream through texture streaming; originals fade out over their impostors instead of popping (`HLOD3D.impostor_fade`) (#447).
- Visibility-range fades of opaque surfaces are drawn dithered in the opaque passes in Forward+ (`rendering/visibility_range/dithered_fade`, on by default) (#447).
- RenderingDevice callable shaders: SHADER_STAGE_CALLABLE, #[callable] sections in RD shader files, and a callable shader binding table kept beside each hit shader binding table (RenderingDevice.HitGroup.callable_shader).
- PhysXLiveWater3D can solve its virtual pipes on the GPU (project setting `physics/physx_3d/water/live_water_gpu`, off until timed on a GPU): the water stays on the GPU and the surface, queries and wetness read a copy brought back a few ticks behind. Stepped in lockstep it gives the same depths as the CPU solver. Streaming areas stay on the CPU.
- Path tracing: rendering/pathtracing/radiance_cache_per_frame (off by default) adds a radiance cache rebuilt every frame (ORCA) to the history cache: one pixel in sixteen traces full paths and fills a hash map of voxels at six sizes keyed by position and the incoming direction, and the other pixels' first bounce after a diffuse scatter reads it and ends there, so the first bounce's light and moving objects are right in the frame they change.
- Path tracing: every material has a second hit group for rays past the camera's hit, built with `RAY_IS_PRIMARY` false and the camera-only work (guides, depth, light reuse) left out, so bounces and shadow rays run a smaller shader; a material can branch on `RAY_IS_PRIMARY` to give bounces a cheaper look-up (rendering/pathtracing/bounce_hit_groups).
- Ray-traced GI for raster frames: one diffuse ray per 2x2 block from the raster G-buffer, shaded by the path tracer's materials and radiance cache, denoised and upsampled into the GI ambient buffer (rendering/raytraced_gi/*, off by default).
- Ray-traced GI: ray-traced reflections for surfaces smoother than rendering/raytraced_gi/reflection_roughness_cutoff, and specular occlusion from the gather for the rest (rendering/raytraced_gi/reflections, specular_occlusion).
- Ray-traced GI: blocks whose history is full trace at a lower rate (rendering/raytraced_gi/converged_ray_rate, 0.5).
- Path tracing samples the sky's light directly, by an importance map of its radiance (rendering/pathtracing/sky_light_sampling) (#439).
- ReSTIR PT indirect light reuse in its own temporal and paired spatial passes, with one reservoir for direct and indirect light, hybrid shift, colour weights and dual motion vectors (rendering/pathtracing/indirect_reuse, off by default) (#439).
- Path guiding of the first bounce from the directions the reuse keeps (ReSTIR PG; rendering/pathtracing/indirect_reuse_guiding, off by default) (#439).
- Compatibility-guided neighbour selection for the reuse's spatial pass (rendering/pathtracing/indirect_reuse_neighbor_selection, off by default) (#439).
- Temporal fallback for indirect light reuse at disocclusions (rendering/pathtracing/indirect_reuse_temporal_fallback, off by default) (#439).
- Temporal visibility shortcut for indirect light reuse (rendering/pathtracing/indirect_reuse_temporal_visibility_shortcut, off by default) (#439).
- A switch for the Enhanced rules' duplication cap (rendering/pathtracing/indirect_reuse_duplication_cap, on) (#439).
- Fewer spatial reuse partners for pixels with a full history (rendering/pathtracing/indirect_reuse_adaptive_neighbors, off by default) (#439).
- Variable rate ray tracing for the path tracer: a fixed sample budget, fewer bounces traced where the reuse's history is settled (rendering/pathtracing/indirect_reuse_variable_rate, off by default, and indirect_reuse_variable_rate_budget) (#439).
- The shared acceleration structure build scratch buffer shrinks back to twice its recent peak (at least 32 MB) a minute after a build spike, instead of keeping its largest size for the session (from NVIDIA's path tracer branch).
- The 3D view's frame info shows video memory: total, textures (streamed in brackets), buffers and acceleration structures.
- Streamline logs which features (DLSS, frame generation, Ray Reconstruction, Reflex) it supports and why not, and warns once when Ray Reconstruction is asked for but cannot run.
- Screen-space sun shadows for the first shadowed directional light, opt-in (`directional_shadow/screen_space_shadows`, off) (#497).
- DLSS Frame Generation user interface recomposition when the HUD-less and UI buffers are tagged (Streamline 2.11+ libraries); `Streamline.get_frame_generation_state()` reports it, the loaded library versions, and Dynamic MFG / VSync support.

### Fixed
- Web export: the engine now carries on the page's boot splash (ring or line) instead of skipping its boot image on the Web, and reading `application/boot_splash/show_progress` no longer warns "Property not found" there.
- Compatibility renderer: no "Texture streaming is not supported" warning at every start; it is a verbose line now.
- HLOD3D.bake() builds one cell at a time and merges each mesh reduced to half the level's error, so dense meshes placed many times (forests merged without impostors) no longer exhaust memory (#447).
- `STREAMING_UV` compiles with texture streaming off, in the Compatibility renderer and in path-traced materials (#447).
- The path tracer traces TerrainMaterial3D and other shaders whose only discards are for baking or the camera cut-out as opaque: they ran their whole material as an any-hit on every ray (rendering/pathtracing/ignore_raster_only_discards).
- The volumetric fog's ray-query shadows now tint premultiplied-alpha casters as the path tracer does.
- Path tracing: the light visibility memory is only read during a trace; its outcomes are counted aside and merged in a pass before the next trace, so light selection, and with it a still frame, no longer changes with the GPU's thread order. The memory buffer grows from 4.25 to 8.25 MiB.
- The precheck skips lavapipe from Mesa 26.0 and 26.1, whose llvmpipe crashes the path tracer, and names the fix.
- Path tracing: a new pipeline (a variant swap, or custom hit groups compiled in the background coming in) drops the measured cost a sample like a jump in traced geometry does, so the next traces use small dispatches until the new pipeline is timed instead of dispatches sized for the cheaper one.
- Path tracing: the radiance cache resolves in its own dispatch before the trace, so a path never reads a cell while it is being resolved and a still frame repeats exactly from launch to launch.
- Indirect light reuse no longer lets reused light through translucent or backlit surfaces (foliage turned white with Ray Reconstruction), and drops last frame's samples whose point moved away (#439).
- Indirect light reuse leaves out reused light that is not finite instead of adding it to the frame (#439).
- The Enhanced duplication cap counts copies of a sample by its identity, as the paper does, instead of counting every
- Motion vectors of still geometry no longer depend on the driver's world-to-object matrix (#439).
- The path tracer's trace with indirect light reuse on uses about as many registers as with reuse off, and the reuse passes leave out the hybrid shift's replay unless Enhanced reuse is on (#439).
- With indirect light reuse on and Enhanced off, the path tracer's hit shaders leave out the Enhanced rules and the hybrid shift (#439).
- The grass bench takes --pt-scale=S for path traced stills through DLSS at a realtime scale (#439).
- Indirect light reuse stores its per-pixel reservoirs and records word by word across the screen, so neighbouring pixels write neighbouring memory (#439).
- Path tracing: merged MultiMesh geometry (streamed grass and plant cells) is a resident pool with a soft budget, `rendering/pathtracing/multimesh_capture_resident_budget_mb` (1024): over it, cells no ray has reached for 30 frames are freed, least recently traced first, instead of waiting out the one-minute cache TTL while they stay alive behind a moving camera.
- Rendering: the pipeline cache's size checks and saves no longer run under the rendering device's lock, so a long pipeline compile on another thread no longer holds the render thread while the cache is read.

### Changed
- Inline shadow rays (rendering/pathtracing/inline_shadow_rays) are off by default: traced shadow rays are faster with alpha-tested foliage.
- Path-traced shadow rays are inline ray queries by default (rendering/pathtracing/inline_shadow_rays), decided exactly as the traced any-hit; rays that meet a procedural primitive are still traced. use_simple_shadows is now its alias.
- Inline shadow rays that meet a custom shader with its own any-hit (grass, leaves, cut-outs) run that shader's any-hit code as a callable shader and stay inline (rendering/pathtracing/inline_shadow_callables).
- Path-traced shadow rays stop at opaque surfaces during traversal, with no any-hit code: only surfaces that let no light through are marked opaque, and opacity micromaps now also act on shadow rays (rendering/pathtracing/opaque_shadow_traversal).
- Path-traced light samples that would add nothing even unshadowed (a lamp behind the surface) trace no shadow ray (rendering/pathtracing/shadow_ray_skip_unlit).
- The path tracer's shadow rays for haze, water and gas in-scattering, the transparent light cache and subsurface exits can be inline too (rendering/pathtracing/raygen_inline_shadows, off by default).
- The path tracer's closest hit shader traces its light samples' shadow rays from one place, about halving its size (rendering/pathtracing/shadow_single_site).
- The path tracer's closest hit shader traces those shadow rays at its end, once the surface and its material are no longer needed, so far less is kept across them; the path state waits in the payload meanwhile (rendering/pathtracing/shadow_resolve_at_end).
- The shader that runs a custom material's shadow test for an inline shadow ray now inverts the object's transform itself, so less is kept across the call (rendering/pathtracing/shadow_call_compact).
- With no procedural or swept-sphere caster in the scene, the path tracer's hit shaders are built without the traced fallback for inline shadow rays (rendering/pathtracing/shadow_fallback_elision).
- The path tracer's light visibility memory (rendering/pathtracing/light_visibility_memory) turns itself off while the scene has only directional lights, where it cannot change a light choice; the image is unchanged.
- Path tracer: the closest hit evaluates hair, the specular lobe, the bounce densities and the vehicle mud's gradient through one call each, so its compiled code is up to a fifth smaller (more with vehicle mud) with fewer spilled registers and the same image.
- Path tracer: sun and lamp samples share one light and material evaluation in the closest hit, so it compiles smaller with fewer spilled registers and the same image.
- Path tracing: a rebuild for newly loaded materials compiles only those materials and links, instead of compiling the ray generation shader again each time (rendering/pathtracing/precompile/general_shader_library, on).
- Path tracing: while a scene loads, its pipeline keeps compiled in the material features the last launch's scene used, so it builds the pipeline the scene ends with once instead of one per loading step (rendering/pathtracing/precompile/predict_scene_features, on).
- Shaders: shaders that use buffer device addresses (GL_EXT_buffer_reference) are now specialized by re-spirv like the others, instead of failing to parse and printing "SPIR-V Parsing error" or "OpTypeForwardPointer is not supported yet" for each pipeline.
- Rendering: the pipeline cache file is kept per engine build, and other builds' files are deleted, so pipelines of earlier builds no longer fill it to its size limit, after which nothing new was saved.
- Shaders: mesh and task shader stages and ray queries, which re-spirv cannot specialize, are recognised before parsing and left to the driver with one notice per instruction instead of one per shader. Each pipeline no longer parses its shader's stages again.
- The path tracer's ray generation shader keeps less state across its rays (radiance cache records keep the cell key, the reuse keeps its candidate in memory), about a third less scratch with the reuse on (#439).
- The path tracing radiance cache also serves surfaces under environment fog (#439).
- Indirect light reuse (rendering/pathtracing/indirect_reuse) also runs under environment fog (#439).
- Indirect light reuse's passes run in a pipeline variant of their own, so the trace's shader carries none of their code (#439).
- With indirect light reuse at one sample a pixel the trace's shader keeps about as many registers as without it: the reuse's candidates are made in its temporal pass, and its per-sample state waits in memory (#439).
- Path tracing: changing the sample count keeps every hit group: only the ray generation shader compiles again, instead of every custom material's hit group (minutes on large scenes, on the render thread when async_shader_compilation is off).
- Sky: the pipelines of a sky shader's compute passes are made on worker threads as soon as the shader compiles, and the passes stay raster until they are ready, so an uncached pipeline no longer stalls the first frames for minutes (rendering/environment/sky/async_compute_pipelines, on; same image).
- Streamline headers 2.14.16 (from 2.10.0): Vulkan Reflex through `VK_NV_low_latency2` with 2.14 libraries, RR preset F, frame generation multipliers up to 6x on GPUs that allow it.
- PhysXWaterSurface3D's plunging lips cost about a fifth less main-thread time, with the same geometry: the ocean's two displacement reads and the shore grids read at one point share their cell lookup, the lips' working arrays are kept between ticks, and nodes that can never break are left out of the per-tick walk.

## build-6e91a9bb (2026-12-09)

### Added
- `RD_PROFILE_ASYNC=1` with `--gpu-profile` times async compute passes on their own queue (`[lane] pass` lines), so profiles keep the async overlap.
- `rendering/rendering_device/async_compute_frame_overlap` (on): async compute work that needs nothing from the rest of its frame, such as the sky's screen passes, starts beside the previous frame's upscaling, Ray Reconstruction and post-processing instead of after them. `RD_FRAME_OVERLAP=0/1` overrides it.
- RenderingDevice: the volumetric fog update and the screen-space effects (SSAO, SSIL, SSR) run on async compute queues of their own beside the shadow maps and depth pre-pass, and main queue work with slack moves beside async work (rendering/rendering_device/async_compute_lighting, async_compute_fill).
- Compute lists recorded outside any label are named after their shader in GPU markers and the pass census ("Unlabelled compute (shader)"). NVIDIA Flow names each pass ("Flow <pass>"). `RenderingDevice::compute_list_set_debug_name()` (C++) names a list explicitly.
- Compile gate `tools/precheck.sh`: compiles every shader variant offline, including variants this device would not build, runs spirv-val and clang in float and double, checks flag bits and records, and runs a lavapipe smoke. Also runs as CI and pre-commit hooks (#464).
- PhysXFlow3D `auto_cell_size` (on by default): when the gas needs more blocks than `max_blocks`, NVIDIA Flow coarsens the cells until it fits and refines them again once there is room, instead of cutting the gas off.
- RenderingDevice: `RD_GRAPH_STATS=3` prints the chain of commands the first ray trace and the frame's last pass wait for, to find false dependencies.
- PhysXHair3D `binding_mesh` and `binding_surface`: strand roots bound to their triangles on a deforming mesh (blend shapes and skinning, as Unreal's groom binding "Skinning"), each strand carried by its triangle's frame so facial hair keeps its angle to the skin.
- Forward+: debug setting rendering/forward_clustered/debug/motion_pass_diagnostic (Off, Vertex Only, Skip) and a "Render Motion Pass End" timestamp, to split the motion vector pass's vertex and fragment cost in GPU profiles.
- `RD_PASS_CENSUS=N` prints draws, indirect calls, dispatches, pipeline binds and barrier calls per pass, averaged over N frames.
- RenderingDevice: RD_PIPELINE_STATS=1 with --gpu-profile prints vertex and fragment shader invocations, primitives and compute invocations per profiled pass (Vulkan pipeline statistics queries).
- Path tracing: the pipelines a project traced are recorded and built during the next launch's first frames, so the first traced frame is traced instead of drawn raster while they compile (rendering/pathtracing/precompile/recorded_variants, on; RenderingServer.RENDERING_NOT_READY_PIPELINE_PRECOMPILE while they build) (#442).
- Path tracing: new materials' hit groups compile in parallel, so they are traced sooner after they appear (rendering/pathtracing/precompile/parallel_hit_groups, on) (#442).
- Raster: surfaces also precompile the pipelines of the OIT pass, the refraction second layer and the path-traced transparency layer, and blend_oit shaders compile when such a material loads, so these passes no longer stall the first frame that draws them (rendering/shader_compiler/precompile_extra_passes, on) (#442).
- 2D: canvas shaders compile their pipelines in the background before their first draw, for every target format and draw kind already in use, so a menu, HUD element or SubViewport bake no longer hitches when first shown (rendering/shader_compiler/precompile_canvas_pipelines, on) (#442).
- Spatial render mode `rt_position_raster_only`: a shader that writes POSITION only outside the path tracer (camera-facing strand ribbons) is traced as world geometry instead of drawn over the traced frame as a screen overlay. Strand hair uses it, so bound and simulated hair shows in path-traced frames again.
- `RD_FULL_BARRIERS=1` makes every render graph level wait for all earlier GPU work, to test whether a rendering difference comes from a missing dependency.
- Path tracing: plants traced through tetrahedral cages use the coarsest cage level whose sway stays within a pixel of the finest one, down to one rigid instance, so far copies put far fewer instances in the TLAS (rendering/pathtracing/tet_cage_lod, tet_cage_lod_pixel_error).
- Plants built on their own (`PlantGenerator.generate_variants`, `make_bamboo`, `make_bamboo_edge`) load from the world cache on later launches (#458).
- Shading language: `[[dont_unroll]]` before `for`, `while` or `do` keeps the loop a loop in the compiled shader (Forward+ and sky shaders), so a large body run a few times is not copied once per iteration.
- Rendering: a frame stall no longer passes in silence. When no frame is drawn for 20 s (BERLENGA_STALL_REPORT_S, 0 off; off in the editor) a warning says whether the render thread waits on the GPU or is stuck on the CPU, and the last pass it recorded. A wait for the GPU past 10 s (BERLENGA_GPU_WAIT_REPORT_S) prints the GPU's breadcrumbs while the device is still alive (a queue waiting on a signal that never comes is never reset by the system's watchdog).
- With GPU markers on, compute lists and buffer copies recorded outside any label are named after their shader or buffer, and `RD_GRAPH_STATS=1` also prints graph levels, full barriers and copy/compute ping-pongs per frame.

### Changed
- `rendering/rendering_device/async_compute_quiet_main_queue` is off by default. On the RTX 4090 meadow raster it removed the main queue's 24 ms wait at frame start, but the wait moved to the next main queue dispatch beside the long async sky passes (median 39.0 off vs 39.6 ms on). It waits for the sky passes to be split into short dispatches.
- Main queue copies and compute dispatches stay out of async compute windows: the async fill moves only draws beside async work, and async groups start after the copies and dispatches that open the frame. On NVIDIA, a main queue copy or dispatch beside async compute waits for the async dispatch in flight. Setting `rendering/rendering_device/async_compute_quiet_main_queue` (on), env `RD_ASYNC_QUIET`.
- The sky's async group gets its own compute queue, apart from acceleration structure builds, where the queue family has one to spare. `RD_ASYNC_COMPUTE_QUEUES=N` caps the async queue count for A/B runs.
- Path tracing: inside scattering water a path draws where it scatters before tracing, so surfaces beyond that point are no longer shaded and dropped (rendering/pathtracing/medium_free_flight_first), and light reaching points in the water finds the surface above with the water material's light any-hit path, its way out to the sky a visibility ray (rendering/pathtracing/medium_probe_light_path).
- Cached shadow cascades draw first, then copy all cached cascades together, then draw the dynamic part, so the copies share one barrier instead of one each. Setting `rendering/lights_and_shadows/group_shadow_cache_copies` (on).
- PhysX: concave and convex collision meshes are cooked on the thread that loads them (a streamed cell, a threaded scene load) instead of on the main thread, shared by content, and kept cooked on disk (`physics/physx_3d/cooking/cook_on_loading_threads`, `physics/physx_3d/cooking/disk_cache`). `PhysX.get_cooking_stats()` reports cooks, disk loads and main-thread cooks.
- Shaders: cold shader compiles are faster, with SPIR-V reflection about 6x faster on large scene shaders and glslang about 10% faster (from upstream Godot) (#442).
- Terrain: TerrainMaterial3D's repeated height evaluations for its rock detail and cliff relief normals compile as loops, so its pipelines build in about half the time on software drivers, with an identical image (rendering/terrain/material/compact_shader_loops, on) (#442).
- Path tracing: the sky the camera sees is drawn after the trace, which no longer waits for the sky's passes; they run beside it on a compute queue of their own (rendering/pathtracing/sky_after_trace, on; same image).
- Rendering: the sky's half and quarter resolution passes run on an async queue of their own beside the depth pre-pass and the opaque pass, and only the sky's draw waits for them (rendering/rendering_device/async_compute_sky_screen, on; same image).
- Path tracer: the sky drawn after the trace shades only where camera rays reached it (depth mask from the sky weight), `rendering/pathtracing/sky_after_trace_mask`.
- The world cache keeps its pieces across rebuilds that leave the generators alone (its key is the generator source code, not the executable), evicts least recently used pieces first, and reports per-stage hits, misses and compute time in `TerrainGenerator3D.get_world_cache_stats()` (#458).
- Sky: a real-time sky's radiance filtering runs on the lighting async compute queue beside the depth pre-pass and shadows (or the path tracer's acceleration structure builds) (rendering/environment/sky/async_radiance_filter, on; same image).
- Path tracing: the time-sliced band of the sky's radiance map runs beside the trace on its async queue instead of ahead of it (rendering/pathtracing/sky_band_beside_trace, on; same image).
- Weather sea spray: sources are swept once per 4 s of weather time instead of a band every physics tick, the steady transport is solved again only when its sources, ground or wind change, and a moving view reads only the cells new to the spray square. The spray step falls from about 2.8 ms to a few microseconds a tick when nothing changes.
- PhysXWaterSurface3D's per-stage ocean FFT takes its pass on a push constant and runs with the spectrum's evolution in one compute list, so no buffer copy sits between its passes. The water solver's shaders and pipelines carry names for GPU captures.
- PhysXWaterMist3D steps on a worker between physics ticks and updates its density texture in place from the render thread: the main thread no longer repacks the grid or waits on the solver (one tick of latency at the 15 Hz update rate).
- Water ripples: each tick's dt, body counts and pass go in push constants and all of a step's passes record in one compute list, so the params buffer is no longer rewritten between dispatches.

### Fixed
- Multiview depth shader variants failed to compile (#464).
- Forward+: `blend_oit` surfaces sum their optical depth into a float revealage target with additive blending, so they show on devices that applied the first target's blend to both, and keep precision under many layers (rendering/oit/extinction_revealage).
- Path tracing: the trace's first dispatches, before their cost is measured, hold 16,384 samples (was 262,144), and a sharp rise in traced geometry (a surface leaving its pending state, dense hair coming into view) counts as unmeasured again, so a dispatch sized at an old, cheaper cost no longer runs past the GPU watchdog.
- Path tracing: the transparent pass's light cache no longer reads the camera's screen sky for its sky probe.
- A path tracing variant freed before its first trace (dropped after a worker build, or still building at exit) no longer releases its shader binding table while the transfer copy into it is pending; this crashed the device at exit.
- Sky: a time-sliced real-time radiance map no longer overwrites a roughness level with the raw quarter resolution sky between compositions.
- Water breakers: the plunging lips are built on the physics thread instead of a worker group it waited on, which stalled the tick 95-160 ms every few seconds behind other worker jobs.

## build-9efdd6eb (2026-12-07)

### Added
- Path tracing: first-bounce paths the radiance cache can answer end before the hit material runs (setting `rendering/pathtracing/radiance_cache_before_material`, on by default) (#440).
- Path tracing: `RAY_PATH_FOOTPRINT` fragment built-in, the ray cone footprint widened after a diffuse bounce, for material level of detail on bounce rays (#440).
- TerrainMaterial3D: `bounce_lod` picks the ground's detail level from the bounce ray footprint in path tracing (on by default) (#440).
- Path tracing: `rendering/pathtracing/radiance_cache_every_bounce` (on by default) runs the radiance cache at every bounce, as NVIDIA's SHaRC: paths read it at any rough surface past the first hit, and training paths record several surfaces and end in the cache, so cells hold light past the bounce limit.

### Fixed
- Path tracing: materials no longer drop out of the traced frame for long after they load. The traced pipeline variant's hit-group rebuild runs before a standby variant's, a freshly built variant without its hit groups is not traced while a complete one fits, and a rebuild that takes two seconds or more is logged (#438).
- Path tracing: the templates' shots wait until no hit group is compiling and no surface is pending, after at least two traced frames, instead of passing on the first frame before anything was counted (#438).

### Changed
- PhysXWaterSurface3D compiles only the shader features it uses (shore waves, detail waves, contact foam, flow, shore ground), so its shader compiles faster; the picture is the same. physics/physx_3d/water/shader_feature_variants off restores the full shader.

## build-f0b43b1e (2026-12-04)

### Added
- PhysXVehicle3D: a locked differential (DIFFERENTIAL_LOCKED) for the engine drive, so a driven axle turns as one and a wheel that loses grip can't spin up alone.

## build-a660c80c (2026-12-04)

### Added
- PhysXVehicle3D: a locked differential (DIFFERENTIAL_LOCKED) for the engine drive, so a driven axle turns as one and a wheel that loses grip can't spin up alone.

## build-6e71166f (2026-12-04)

### Fixed
- Path tracing on Vulkan: ray tracing pipelines get real shader modules again. Since the deferred raster modules, a raygen, hit or miss stage with specialization constants had none, so the GPU could hang (device lost) or trace scenes without their geometry (#432, #438).

## build-14e449ba (2026-12-04)

### Added
- Releases also ship double-precision (`precision=double`, Large World Coordinates) downloads: Windows and Linux editors, export templates and the GDExtension API, each named `-double`. Single precision stays the default.

## build-fc3e99e8 (2026-12-04)

### Fixed
- `precision=double` builds compile again: explicit float conversions where real_t met float-only math and float buffers (ground, PhysX water, cloth, hair, Blast authoring, hair grooms).

## build-f60496e0 (2026-12-04)

### Added
- Releases also ship double-precision (`precision=double`, Large World Coordinates) downloads: Windows and Linux editors, export templates and the GDExtension API, each named `-double`. Single precision stays the default.

## build-008fba76 (2026-12-03)

### Changed
- PhysX: streamed static bodies enter nearest a StreamingSource3D (PhysX) or the view camera first; PhysX.space_count_pending_statics() reports those still waiting.

## build-f6d9fb8a (2026-12-02)

### Fixed
- PhysXFlowEmitter3D: an emitter without a `flow` path no longer feeds a system's own grid (waterfall mist filled the rockfall dust's grid at load).
- PhysXFlow3D: the downwind corridor leads by 1 s and the ambient wind follows the gas's own blocks, so strong wind no longer reserves empty air until the grid is full.
- `PhysX.joint_set_slerp_drive`: `torque_limit` defaults to -1.0 (no limit) instead of infinity, which godot-rust could not generate.
- `Streamline` enums are bound to their class, so godot-rust can generate `Streamline.set_parameter` and `get_capability`.
- `SnowCover3D.add_mound`: `ceiling` defaults to 1e30 instead of infinity, for godot-rust.
- `GroundSurface3D.track_mud`: `wet` and `print` have no default any more (godot-rust cannot generate a `Vector4` default); pass `1.0, Vector4()` for the old behaviour.

### Added
- Each release carries the GDExtension API files (`extension_api.json`, `gdextension_interface.h` and `.json`), so C++ (godot-cpp) and Rust (godot-rust) extensions can use Berlenga's classes.

## build-af8fd885 (2026-12-02)

### Added
- PhysXDestructible3D.anchored_chunks: chunks held by the world (a ledge's chunks set into a hillside); a piece carrying one stays where it lay when the object breaks.
- PhysXFlow3D.idle_release: an idle grid gives its memory back after a few seconds and is made again by its next emitter; get_stats() reports gpu_bytes and released.
- PhysXFlowEmitter3D.reserve_blocks: a wind-only emitter can act on the gas without reserving blocks.

### Fixed
- Godot Physics honours PhysXDestructible3D.max_depenetration_velocity: pieces split inside their surroundings are eased out instead of thrown.
- Rockfall and ground dust scatter with the weather's measured dust albedo: dense clouds no longer draw near black, and raster matches the path tracer.
- Dust devils and haboobs: their dust colour is no longer darkened twice (the per-scatter ratios were read as sRGB).
- Materials with the camera cut-out compile one shadow pipeline instead of two, so a scene's first frames compile fewer pipelines.

### Changed
- PhysXFlow3D: the downwind corridor is sized from each source's own extent, so rockfall dust no longer runs out of blocks.
- Flow grids share their compute pipelines, so a second or remade grid starts without a stall.
- PhysXFlow3D: a grid with no enabled emitter and no gas neither steps nor draws; clear_gas() drops all its gas.
- PhysXRockDust3D: a plume nothing feeds is dropped once the view is beyond near_range of it.

## build-28751fe6 (2026-12-01)

### Changed
- Vehicles: the default moment of inertia is a measured car's (NHTSA), scaled by mass.
- Granular volumes default to dry loose sand's bulk density; winch cables to a steel wire rope's measured axial stiffness.
- SnowFall3D's eddies use the weather map's gust spread (WeatherMap3D.get_sigma_u), the same turbulence the rain and the plants feel.
- SnowSurface3D packs pressed snow to its own density plus the measured increase for a boot's load (Abele and Gow 1975) by default; compacted_density can still set a fixed density, or a negative increase.

### Fixed
- Path tracer: light through rain drops on glass refracts with water's index 1.333 (was 1.33), as everywhere else.
- Snow on objects ages, settles and freshens with the snow cover's measured relations (CLASS), so a roof's snow keeps the ground's brightness and settles without losing mass.
- Snow clumps thaw at the density of the snow they broke from, so loose lumps go faster than packed ones.
- Rime melts in a thaw at the measured snow rate over its own density, so soft rime goes faster than hard and neither vanishes within hours.
- Ice falling into snow leaves pits as wide as measured low-speed impact craters.
- PhysXWaterSurface3D: before its first height field (or headless) a body answers the water contract at its rest level instead of NaN, so its depth, flow and load are no longer read as no water.

### Added
- SnowSurface3D packs each press by its own contact pressure, so a loaded wheel packs its rut harder than a boot (press_pack overrides it).

## build-fc73ad8a (2026-11-30)

### Fixed
- Destructibles: under Godot Physics each Blast piece takes its centre of mass at its own chunks' centroid, so pieces no longer rock about the asset's origin and come to rest standing on end.
- Flow: smoke sources far apart in the wind reserve a downwind corridor each instead of one spanning the gap between them, so spread-out emitters no longer run a grid out of blocks.
- WeatherMap3D: the map-wide haze and precipitation fog volumes no longer thin out with distance from the camera (FogMaterial's edge fade ramped across the whole box); raster haze now scatters as much sunlight as the traced haze.
- Ground: a 4x4 drives on over wet soil and claws through a shallow mud layer to the soil under it, instead of crawling or spinning in place; compaction resistance no longer counts the depth a slipping tyre digs out.
- Falling rain no longer draws as dark streaks under the path tracer.
- Snow: path tracing traces a cut's wall with the same edge-aligned lip and foot as raster (no row of light ticks along an off-grid wall's top).
- Snow: a cut's wall off the deformation grid no longer shades in vertical panels under the sun (its normal is read at the wall's mid line).
- Snow: an off-grid cut's lip casts a straight shadow (every vertex of the cells the wall crosses is aligned to the edge).
- WeatherMap3D: weather contracts read from worker threads no longer touch the scene tree (follow position, own position, SkyClock and terrain lookups are cached on the main thread).

### Added
- Environment: `volumetric_fog_ground_ambient` lights volumetric fog with the sky's lower hemisphere (the ground) as well as its zenith, so fog over sunlit snow or dark ground matches a path traced medium. WeatherMap3D turns it on while it drives the fog.
- `rendering/pathtracing/max_dispatch_time_ms`: path tracing dispatches are sized from the GPU time the last frames took, so an expensive frame (a dense volume, many samples a pixel) is split into shorter dispatches instead of tripping the system's GPU watchdog.
- Rain on glass: drops that land, grow and run down the pane in jerks, leaving beaded trails and leaning with the wind, with a fine mist the runners and wipers clear; in the path tracer each drop refracts the view through it (BaseMaterial3D Wetness from the weather on transparent or Transmission materials).
- Standing water in a surface's hollows from the weather's pooled water, with raindrop rings on it (BaseMaterial3D `wetness_standing_water`, `wetness_standing_relief`).
- Footsteps, wheels and splashes send wave trains across puddles on the ground (GroundSurface3D, `WorldWater.impulse` and `disturb`).
- Raindrop rings on water and puddles under a RainFall3D with no WeatherMap3D (`rainfall_rate_override`).
- Snow: falling icicle pieces press pits into the snow where they land, as deep as low-speed impact craters in a granular bed (Uehara et al. 2003).
- Snow: icicles fused into a curtain stand and fall as one sheet (their sections add up against a blow, their weight against the thaw), and a snapped icicle keeps a blunt broken end until a new tip grows below it.
- `IN_ANY_HIT` in spatial shaders: true in the path tracer's any-hit pass, so a material can keep that pass to its coverage and the light it lets through.

### Changed
- Path tracing traces a pixel's samples in runs over several dispatches when one row's samples alone are too many for a dispatch.
- Snow: broken icicles' Blast pieces are built on a worker thread (no hitch at a break), and hit checks test only the icicles near each body.
- Path-traced sea, rivers and sea-cave water: their any-hit pass reads only the shoreline cut-out and the light it lets through to shadows, not the whole surface, so every ray crossing the water costs far less.

## build-b75e4f6c (2026-11-24)

### Fixed
- Windows: the editor uses its own taskbar ID (`Berlenga.BerlengaEditor.<version>`), so the taskbar shows it as Berlenga and never groups it with a stock Godot editor.

## build-3be3e65d (2026-11-24)

### Added
- PhysXSkinnedCloth3D.followers and auto_followers: trims, flaps and buttons carried by the simulated cloth (mesh-to-mesh skinning), so separate meshes stay on the moving fabric.

## build-2d0a3bbe (2026-11-24)

### Fixed
- Path tracing: a material using dFdx or dFdy (its own texture derivatives) no longer falls back to the default grey material.

### Added
- RoadRelief3D.height_map and roughness class None: a street's own relief (its potholes, manholes, gutter grades) under the mesh, the ponding and the water. StreetWater3D.height_group: streets streamed in and out are found by group.

## build-56f7ff98 (2026-11-24)

### Added
- StreetWater3D.frame_path, prefill and get_depth_at; RoadRelief3D.relief_frame, storm-drain inlets (inlet_spacing, inlets) and get_pond_depth_at: water that rides a sliding street, puddles already filled as it comes into view, gutters that drain.
- RoadRelief3D.height_map and roughness class None: a street's own relief (its potholes, manholes, gutter grades) under the mesh, the ponding and the water. StreetWater3D.height_group: streets streamed in and out are found by group.

## build-63852a4d (2026-11-24)

### Added
- StreetWater3D.frame_path, prefill and get_depth_at; RoadRelief3D.relief_frame, storm-drain inlets (inlet_spacing, inlets) and get_pond_depth_at: water that rides a sliding street, puddles already filled as it comes into view, gutters that drain.

## build-1dd038a4 (2026-11-24)

### Added
- StreetWater3D: GPU shallow water over a street's relief in a camera-following window (2.5 cm cells). Rain runs off as a film into ruts, hollows and gutters; tyres and feet (submit_sphere) push the water aside into bow waves and V wakes and it runs onto dry road; soaking, evaporation and damp that dries. The road material draws it from one map (get_shader_include), so raster and path tracing match.
- RoadRelief3D.get_surface_height_at: the built mesh's height, cheap enough for many samples.

## build-8c7d4c79 (2026-11-23)

### Fixed
- Path tracing: a blended (alpha) layer's own bounce light is no longer lost at some alpha values, which left blended surfaces near black where only sky and bounce light reach them (#321).
- Path tracing: the medium scratch image starts cleared, so a stray read can't pick up another surface's leftover colours (#400).

## build-57e5524c (2026-11-23)

### Changed
- Old-growth beech stands: veteran giants grow visibly thicker than the canopy, canopy crowns are fuller and domed, and most fallen giants lie with their root plate up.

### Fixed
- Stand variants no longer compound each other's band settings (crown room, shade, shedding), so every variant of an old-growth, succession or taiga species is grown as its band intends.

## build-c2def7d8 (2026-11-23)

### Added
- RainFall3D body_collision: rain and eave drips land and splash on moving physics bodies near the camera (characters, vehicles, rigid props).
- RoadRelief3D: street surface whose crown, gutters, wheel ruts, ISO 8608 roughness, sags, birdbaths, patches and potholes are real geometry (raster, path tracer, collider and water read one height via get_height_at). Built from world position, so it never repeats and joins without seams.

## build-4121c48d (2026-11-23)

### Changed
- PhysXFlow3D surface_glow (and lights dimmed through the gas) works without a DirectionalLight3D, e.g. a fire at night.

## build-bf7f03d5 (2026-11-23)

### Fixed
- A point or spot light inside or behind PhysXFlow3D gas (a fire's own light) no longer lights surfaces straight through the gas in Forward+ (with surface_glow on).

## build-40d110e1 (2026-11-23)

### Changed
- Camera cut-out: draws the cut cannot reach compile its discard out (`CAMERA_CUTOUT_REACH` in spatial shaders), keeping early depth tests (no setting).

## build-a0f91e0f (2026-11-23)

### Changed
- Camera cut-out: draws the cut cannot reach compile its discard out (`CAMERA_CUTOUT_REACH` in spatial shaders), keeping early depth tests (no setting).

## build-1ab80137 (2026-11-23)

### Added
- Raster gas lights the surfaces around it and hides the sky from them, as under path tracing: snow beside a sunlit cloud picks up its light, and the ground around dark smoke sees less sky (PhysXFlow3D `surface_glow`, on).

## build-56347589 (2026-11-23)

### Added
- Raster gas lights the surfaces around it and hides the sky from them, as under path tracing: snow beside a sunlit cloud picks up its light, and the ground around dark smoke sees less sky (PhysXFlow3D `surface_glow`, on).

## build-12b84872 (2026-11-23)

### Changed
- Trees of one species in a stand now differ in leaf colour and lightness (setting crown_tint_variation).
- Root plates of thrown trees show lobed, torn rims, surface roots and leaf litter.
- Old-growth beech crowns are leafy through the crown, and shade-layer beech grow broad, level crowns.
- Boreal spruce branches sag, and dead branches stay only as short stubs.

### Fixed
- Fire char height and fire kill on trees placed by a vegetation field now follow each tree, not the field's origin.

## build-5ff4cdf8 (2026-11-22)

### Changed
- Camera cut-out: shadow maps of cut-out materials draw with the shared shadow material again, as before the cut-out (no setting).
- In raster, each tree crown shades its own inner and lower leaves from the sky (setting crown_occlusion).

### Fixed
- Tree leaves take sky light again under path tracing: crowns in shade no longer go near-black, and raster and path-traced crowns now match in brightness.

## build-961f7961 (2026-11-22)

### Added
- Camera cut-out: a soft dithered hole through walls, roofs and trees between the camera and the player, the same in the path tracer (global shader parameters `camera_cutout` and `camera_cutout_floor`, `BaseMaterial3D.get_camera_cutout_shader_code()`); characters and anything else can stay in view (`BaseMaterial3D.camera_cutout`).
- Lights can flicker, by a light-style pattern or as a failing lamp with seeded faults, with an emissive material following them (`Light3D.flicker_mode`).
- Positional shadows go to the most important lights first (energy times size on screen, a light keeping its shadow until another is clearly more important), so a full shadow atlas drops the least important; a budget caps how many keep shadows (project setting `rendering/lights_and_shadows/positional_shadow/max_shadowed_lights`, 0 = as many as fit).
- Rain and snow haze near the camera falls in curtains carried by the wind and following the storm cells, lit by lamps and the sun, with the same mean haze (WeatherMap3D `rain_curtains`).
- The water standing on a built surface, from the weather's pooled water on faces level enough to hold it, for materials and the path tracer alike (`weather_surface_puddle()`).

### Fixed
- Flow gas drawn without path tracing matches the path tracer more closely: the shaded side of thick gas is no longer lit from inside (snow powder lit from behind was up to 30 levels too bright), and the foot of a cloud takes the ground toward the camera as sunlit or shaded as it really is. Smoke, dust and fire move toward their path-traced look as well.

### Changed
- Floodplain trees show the last flood's silt line where the water system recorded one, at its height and facing its flow; trees the flood did not reach stay clean.
- Broadleaf leaves let through about as much light as they reflect, as measured leaves do: crowns seen from below glow green against the sky under path tracing instead of drawing near-black. Dead, frost-killed and turned leaves glow brown or yellow against the light.
- The methods that raise `WorldGround.relief_changed` and `WorldStand.stand_changed` are now `notify_relief_changed()` and `notify_stand_changed()`, so the signals and methods no longer share names.

## build-9534e321 (2026-11-22)

### Added
- Camera cut-out: a soft dithered hole through walls, roofs and trees between the camera and the player, the same in the path tracer (global shader parameters `camera_cutout` and `camera_cutout_floor`, `BaseMaterial3D.get_camera_cutout_shader_code()`).
- Positional shadows go to the most important lights first (energy times size on screen), so a full shadow atlas drops the least important; a budget caps how many keep shadows (project setting `rendering/lights_and_shadows/positional_shadow/max_shadowed_lights`, 0 = as many as fit).
- Rain and snow haze near the camera falls in curtains carried by the wind and following the storm cells, lit by lamps and the sun, with the same mean haze (WeatherMap3D `rain_curtains`).
- The water standing on a built surface, from the weather's pooled water on faces level enough to hold it, for materials and the path tracer alike (`weather_surface_puddle()`).
- The rain a face catches, for materials and the path tracer alike: the vertical rain on faces that look up and the wind-driven rain on faces turned into the wind, with the wind's push on drops along the face (`BaseMaterial3D.get_surface_rain_shader_code()`, `weather_surface_rain()`).
- Walls run with the rain the wind drives onto them, in streaks that lean with the wind, while lee walls stay drier; moving bodies blow their running water back (BaseMaterial3D `wetness_moving`, instance parameters `rain_slipstream` and `rain_wipe`; vehicles set it themselves).

### Changed
- Broadleaf leaves let through about as much light as they reflect, as measured leaves do: crowns seen from below glow green against the sky under path tracing instead of drawing near-black. Dead, frost-killed and turned leaves glow brown or yellow against the light.

## build-ab7c0a22 (2026-11-22)

### Added
- Flow emitters' smoke joins the weather's regional smoke: a campfire's or chimney's smoke drifts past the Flow box and pools in valleys on calm nights (PhysXFlowEmitter3D `regional_smoke`).
- Green alder (`TreeGenerator.PRESET_GREEN_ALDER`), the many-stemmed scrub of avalanche tracks, and snow-bent stems on steep slopes whose feet lie downslope before they rise (`cliff_sweep`); both take young avalanche tracks.
- Avalanche survivors carry impact scars on the upslope face of the stem (`avalanche_scars`).
- Foehn: a wind across a range comes down its lee warmer and drier, several K warmer after the windward side rains out, with a gap in the cloud over the lee (WeatherMap3D `foehn_winds`).
- The rain a face catches, for materials and the path tracer alike: the vertical rain on faces that look up and the wind-driven rain on faces turned into the wind, with the wind's push on drops along the face (`BaseMaterial3D.get_surface_rain_shader_code()`, `weather_surface_rain()`).
- Along-valley winds: valleys blow up-valley on sunny calm afternoons and down-valley on clear calm nights, a few m/s, carrying smoke and fog along them (WeatherMap3D `valley_winds`).
- Walls run with the rain the wind drives onto them, in streaks that lean with the wind, while lee walls stay drier; moving bodies blow their running water back (BaseMaterial3D `wetness_moving`, instance parameters `rain_slipstream` and `rain_wipe`; vehicles set it themselves).

### Fixed
- A weather map or terrain generator that leaves the scene takes its shader maps with it, so ground drawn later no longer reads a freed map's wetness, spray, geology or sky.

## build-47595e0b (2026-11-22)

### Changed
- Wind shear over dunes and snow drifts is computed about 3.5 times faster, with identical results.
- Raindrop rings on water keep falling under freezing rain, raster and path traced (the GPU's rain share reads the warm layer aloft, `weather_warm_nose`).

### Added
- Flow emitters' smoke joins the weather's regional smoke: a campfire's or chimney's smoke drifts past the Flow box and pools in valleys on calm nights (PhysXFlowEmitter3D `regional_smoke`).
- After an avalanche: in mountain stands, trees thrown down the fall line, snapped stumps, and survivors leaning downslope with their uphill limbs stripped, placed where the world records an avalanche (`TreeGenerator.SUCCESSION_AVALANCHE`, species meta `fall_downhill`).
- Trees on cliffs: rooted in a crevice, the stem leaves the rock face and curves up to lean out, roots run over the face along its cracks, and one side of the crown dies back over a strip of dead bark (`TreeGenerator.cliff_angle`, `cliff_lean`, `cliff_dieback`).
- Cliff yew over beech woods, Scots pine in montane conifers and hemlock in white pine-hemlock, on rock faces past 52 degrees.
- Trees near the camera take the season where they stand: a late frost browns the new leaves in cold hollows, and high slopes leaf out later than the valley (`WorldWeather.season_at`, `TreeGenerator.near_season_band`).
- Foehn: a wind across a range comes down its lee warmer and drier, several K warmer after the windward side rains out, with a gap in the cloud over the lee (WeatherMap3D `foehn_winds`).
- Late frost: a spring air frost below about -2 C browns the young leaves of the species already out, first in the cold hollows, until a second flush replaces them weeks later (WeatherMap3D `late_frost`).
- Sea and lake breezes: warm afternoons blow onshore a few m/s, reaching some 20 km inland, and cool nights blow a weaker land breeze off the shore (WeatherMap3D `sea_breezes`).
- Smoke in cold pools: smoke let out on a clear calm night stays near the ground in the valleys, drains down the slopes, and mixes up after sunrise (WeatherMap3D `smoke_in_pools`, `WorldWeather.smoke_concentration_at`).
- Day upslope winds: sunny calm afternoons run the air up slopes at 1 to 2 m/s, and fair-weather cumulus gathers over crests where they meet when the air is moist (WeatherMap3D `upslope_winds`).
- Along-valley winds: valleys blow up-valley on sunny calm afternoons and down-valley on clear calm nights, a few m/s, carrying smoke and fog along them (WeatherMap3D `valley_winds`).

### Fixed
- The terrain material compiles again in projects without the far sun shadow globals defined (`terrain_sun_horizon_*` now registered with the others).
- A weather map or terrain generator that leaves the scene takes its shader maps with it, so ground drawn later no longer reads a freed map's wetness, spray, geology or sky.

## build-ca985258 (2026-11-22)

### Changed
- Wind shear over dunes and snow drifts is computed about 3.5 times faster, with identical results.
- Raindrop rings on water keep falling under freezing rain, raster and path traced (the GPU's rain share reads the warm layer aloft, `weather_warm_nose`).

### Fixed
- The terrain material compiles again in projects without the far sun shadow globals defined (`terrain_sun_horizon_*` now registered with the others).

### Added
- After an avalanche: in mountain stands, trees thrown down the fall line, snapped stumps, and survivors leaning downslope with their uphill limbs stripped, placed where the world records an avalanche (`TreeGenerator.SUCCESSION_AVALANCHE`, species meta `fall_downhill`).
- Trees on cliffs: rooted in a crevice, the stem leaves the rock face and curves up to lean out, roots run over the face along its cracks, and one side of the crown dies back over a strip of dead bark (`TreeGenerator.cliff_angle`, `cliff_lean`, `cliff_dieback`).
- Cliff yew over beech woods, Scots pine in montane conifers and hemlock in white pine-hemlock, on rock faces past 52 degrees.
- Trees near the camera take the season where they stand: a late frost browns the new leaves in cold hollows, and high slopes leaf out later than the valley (`WorldWeather.season_at`, `TreeGenerator.near_season_band`).
- Late frost: a spring air frost below about -2 C browns the young leaves of the species already out, first in the cold hollows, until a second flush replaces them weeks later (WeatherMap3D `late_frost`).
- Sea and lake breezes: warm afternoons blow onshore a few m/s, reaching some 20 km inland, and cool nights blow a weaker land breeze off the shore (WeatherMap3D `sea_breezes`).
- Smoke in cold pools: smoke let out on a clear calm night stays near the ground in the valleys, drains down the slopes, and mixes up after sunrise (WeatherMap3D `smoke_in_pools`, `WorldWeather.smoke_concentration_at`).
- Day upslope winds: sunny calm afternoons run the air up slopes at 1 to 2 m/s, and fair-weather cumulus gathers over crests where they meet when the air is moist (WeatherMap3D `upslope_winds`).

## build-2462187b (2026-11-22)

### Added
- Ash blown off burnt ground settles downwind and darkens snow (WorldSnow impurity, as black carbon equivalent).
- Static bottom-level acceleration structures are compacted after their build, saving ray tracing memory with identical frames (`rendering/rendering_device/acceleration_structure/compaction`, on by default).
- `PhysXDestructible3D.initial_linear_velocity` and `initial_angular_velocity`: a dynamic destructible can start moving, so swapping a falling object for one keeps its motion.
- `PhysXBlastAsset.prepare_render()`: converts the chunks' render meshes ahead of time, from any thread.
- `PhysXBlastAuthoring.build_prefractured` takes pieces with several materials (a Mesh or an Array of surfaces; `PhysXBlastAsset.materials` by slot) and an optional `health` per bond (`PhysXBlastAsset.bond_healths`, a multiple of the destructible's health), so a tree's limbs draw bark, wood and leaves and a twig joint breaks before a trunk joint. `PhysXDestructible3D.get_piece_chunks()` lists the chunks a piece carries.
- Burning buildings drop their window glass as shards and their ceilings and roofs sag and fall in room by room. `PhysXBuildingFire3D.glass_panes`.
- PhysXBuildingFire3D records its first catch: `get_ignition_time()`, `get_ignition_cause()` ("direct", "firebrand" or "heat") and the `ignited` signal.
- `docs/bench/village_fire`: a wind-driven grass fire runs into a street of timber houses; prints which houses catch, when and by what; dry beds against the walls, lawns, buffer, gap and wind are options.
- Burnt-out rooms smoulder: their debris glows for hours, smokes, sheds embers in wind and can rekindle. `PhysXBuildingFire3D.get_room_ember()`, signal `rekindled`.
- Smoke runs ahead of building fires: rooms fill with a smoke layer from the ceiling that spills through doors into the next rooms and pours from windows and eaves minutes before flames; visibility inside is reported. `PhysXBuildingFire3D.get_visibility_at()`.
- Water puts burning buildings out: a hose or fluid water in a room knocks its fire down below flashover and puts it out with steam pouring from the windows, and a weak stream only holds it back. `PhysXBuildingFire3D.apply_water()`.
- Window flames of burning buildings run up the wall above as sheets instead of balls.
- Wind drives building fires: it blows in through windward openings, flames leave by the leeward ones and hot gas is pushed through doors.
- Burning wooden buildings: rooms grow to flashover, break their windows, throw flames out of them, burn through walls, floors and roofs into the next rooms and collapse; they catch from ground fires, radiation and firebrands, and throw firebrands and smoke. `PhysXBuildingFire3D`.
- WorldBurnScar3D: author an old burn (a rectangle or polygon and its age in years); the fire contract reports how long ago the ground burnt (`WorldFire.burn_age_at`).
- `PhysXBurnable3D`: wooden objects (crates, logs, debris) catch fire from a `PhysXFireSpread3D` once the heat they take in reaches the ignition dose, burn with a Flow flame, char from the ignition point with glowing alligator cracks, smoulder when rain puts them out, and throw embers that can start new fires where they land.
- `PhysXCloth3D` `burnable` (on): cloth catches fire from ground fire, hot Flow gas and burning objects, chars with a glowing edge and burns into holes until it falls apart. `flame_spread`, `burn_through_time`, `ignite()`.
- River current drags clothing: worn cloth under water loses most of its weight and is dragged by the current (any water with a flow: rivers, waves), pressing against the legs on the upstream side.
- River current drags flags and sheets: `PhysXCloth3D` under water keeps about 30% of its weight and streams with the current from the world water contract (CPU solver).
- Wading wets clothing: worn and free cloth that dips into any water (sea, lakes, rivers, pools) soaks up to a ragged tide line just above the surface, then dries; the wet band adds its weight and cling.
- `PhysXCloth3D` `weather_wetting` (on): rain soaks cloth by how it faces the rain, and it dries in the air; wet cloth is heavier, limper and darker, clings to what it touches and needs its water boiled off before it burns. `wetness`, `water_capacity`.
- `PhysXSkinnedCloth3D` `weather_wetting` (on): worn clothing soaks in rain and dries the same way; wet garments draw darker, swing less and cling to the body. `wetness`, `fabric_density`, `water_capacity`.
- The ground contract reports how much of the ground pebbles and gravel cover, from the stone fields (`WorldGround.coarse_cover_at`, `RockField3D.get_coarse_cover_at`).
- Post-fire debris flows carry boulders at their front and throw mud, in a train of surges that stop on their fan. `PhysXDebrisSurge3D`.
- Smoke haze, burnt forest and settling dust darken snow and make it melt sooner; fresh snow buries the dirt and the thaw brings it back (`SnowCover3D.impurities_enabled`).
- Waterfalls count as water for everything that touches them: bodies and clothes in a fall get wet and are pushed down by it.
- Wind lifts ash after a fire: a strong wind over the cold burnt ground of a `PhysXFireSpread3D` lifts its ash as a low grey dust that drifts downwind in gusts until the ash is gone; wet ground holds it. `blowing_ash` (on by default), `get_ash_blown()`.
- Rain washes the burn scar: a fire leaves burnt soil water-repellent for a year or two, so even light rain runs off it, and the runoff carries the ash away. `WorldFire.water_repellency_at()`, `PhysXFireSpread3D.get_water_repellency_at()`, `PhysXFireSpread3D.get_ash_washed()`; GroundSurface3D reads it (burnt litter gone, infiltration cut).
- `PhysXFireSpread3D` burns the logs and fallen branches of its `vegetation_field` as large wood: they catch from the fire under them, flame for about three minutes per centimetre of diameter, then smoulder; bark chars and glows in its cracks. `get_heavy_fuel_at()` reads what is left.
- `PhysXFireSpread3D` burns the plants over it: grass burns down to charred stubble with glowing tips in the burning band, small plants char under the flame and scorch brown above it, tree bark chars to the flame length and leaves brown up to the crown scorch height (Van Wagner 1973), in raster and path tracing, through a new `fire_state_map` global.
- `PhysXFireSpread3D.fuel_patchiness` (on) makes fuel and moisture patchy, so a burn scar has ragged edges and unburnt islands; `fuel_map` takes moisture in its green channel, and `vegetation_field` makes worn paths bare and leaf litter burn.
- Burnt trees fall later: a fire chars each stem's foot (`PhysXFireSpread3D.get_stem_char_at()`, `WorldFire.stem_char_at()`), and in a later storm `TreeWind3D` lets a charred tree snap at its foot and fall without its root plate. `get_storm_snap_count()`.
- Fire clouds: a fire's plume that rises past the condensation level caps itself with a pyrocumulus, held over the bent-over plume while it burns and drifting off after; the largest fires tower into a pyrocumulonimbus with lightning and a gusty outflow. `WorldFire.plumes()`, `WeatherMap3D.fire_clouds`, `WeatherMap3D.get_fire_cloud_for()`, `PhysXFireSpread3D.get_plume_heat()`.
- `fire_age_map` shader global: game years since each patch burnt, for plants that change in the years after a fire.
- Burning buildings and props break apart: a `PhysXBurnable3D` on a `PhysXDestructible3D` loses strength as its timber chars, so a burning wall or shed breaks into pieces that fall and keep their char. `collapse_share`; `PhysXDestructible3D.set_material_remap()`, `set_instance_shader_parameter()`, `get_render_materials()`.
- Burnt crowns lose their needles and leaves: a torched tree stands as bare black branches over a patch of grey ash, and burning twigs drop out of the crown while it burns.
- `PhysXFireSpread3D` `crown_fire` (on): trees and shrubs catch fire from the ground fire under them by Van Wagner's crown fire initiation, flare up, light crowns their flames reach and throw far more embers. Crowns come from `vegetation_field` or `add_tree()`; `foliar_moisture`.
- `VegetationField3D.get_crowns_in()`: the placed crowns over a rect, with their crown base heights.
- Burning pieces keep their flames: once a burning `PhysXDestructible3D` breaks, its `PhysXBurnable3D` moves the flames, sparks and firebrands onto the burning pieces, which smoulder where they land. `PhysXDestructible3D.get_piece_rest_center()`, `get_piece_volume()`.
- Firebrands that land on a `PhysXBurnable3D` pile up (on top faces, at the foot of walls) and heat it until it catches: a burning stand of trees upwind can set a wooden shed alight. `add_brand()`, `get_brand_pile_count()`.
- Burnt grass shows its ash: dry grass and litter burn out to white-grey ash, damp fuel leaves black char, in patches; wind thins the ash and rain darkens it, and grass stubble carries the same flecks. `PhysXFireSpread3D.grass_ash` (on by default).
- Ridge fire whirls follow the weather's terrain wind: lee-slope whirls form where the terrain wind has separated behind a crest, driven by the ridge's wind. `WorldWeather.terrain_lee_at()`.
- Fire whirls behind ridges: on a steep lee slope in a strong wind, `PhysXFireSpread3D` whirls form in the ridge's eddy and run across the slope, lighting the fuel they pass, so the fire spreads sideways along the ridge. `get_lee_whirls_spawned()`.
- Fire makes its own wind: a `PhysXFireSpread3D` draws air in toward its burning front, so grass and `PhysXCloth3D` nearby lean into it and fronts heading toward each other pull together. `fire_wind` (on by default), `get_fire_wind_at()`, `WorldFire.wind_at()`, shader globals `fire_wind_map` and `fire_wind_rect`.
- `PhysXBurnable3D` throws firebrands while it burns (`embers`): lofted by its own plume, carried by the wind and able to start spot fires on the dry ground fuel of a `PhysXFireSpread3D`. `get_firebrand_count()`, `get_spot_fire_count()`.
- Smoke haze: fires' smoke drifts and spreads on the wind as a smoke layer over the weather map; under it the air hazes, the day stays cooler, and the sun dims and turns orange, then red. `WeatherMap3D.smoke_haze`, `WeatherMap3D.get_smoke_optical_depth_at()`, `WorldFire.smoke_sources()`, `PhysXFireSpread3D.get_smoke_rate()`.
- Smouldering ground fire: a passing fire lights the duff under it where it is dry enough, and it burns on for hours of game time with no flame, creeping a few centimetres an hour, glowing dull red in spots under a pale, low-lying smoke. Heavy rain or water puts it out; light rain does not; under unburnt grass it can flame again when the wind picks up. `PhysXFireSpread3D.smouldering`, `duff_depth`, `duff_moisture`, `duff_mineral`.
- Fire-killed trees stand as snags: a fire kills a tree by how much of its crown it scorched against its bark, and over the game years the dead tree's limbs and roots rot, so storms strip it and it falls at its butt, leaving a stump. `WorldFire.crown_scorch_at()`, `TreeWind3D.get_snag_count()`.
- `PhysXFireSpread3D.get_burn_age_at()`: how long ago each patch burnt, in the weather's game years (`WorldFire.burn_age_at()`).
- `PhysXFireSpread3D` `spotting` (on): burning grass, litter and logs throw glowing firebrands that the plume lofts and the wind carries; where one lands on dry unburnt fuel it starts a spot fire ahead of the front. `spotting_scale`, `get_firebrand_count()`, `get_spot_fire_count()`.
- `PhysXFireSpread3D`: fire that spreads over grass and leaf litter at Rothermel's rate (faster downwind and uphill, stopped by wet fuel), chars the ground, glows along the front and drives NVIDIA Flow flames and smoke; hot gas from another Flow (a campfire) can set it alight.
- Water on fire makes steam: a white cloud billows up where water lands on burning or glowing ground or on a burning prop, and along a shore where a fire burns at the water's edge. `PhysXFireSpread3D.get_steam_mass()`.
- A tree that snaps at a fire-charred foot leaves its stump: bark cut 0.3 to 0.9 m up with a short charred break on top, solid to bump into, and the trunk folds over the stump's edge.
- Water puts fires out: `PhysXParticleFluid3D` water lying on a `PhysXFireSpread3D` grid soaks the grass and litter under it, putting out burning cells and stopping the front at wet ground; water on a `PhysXBurnable3D` damps and puts out its flames and drowns the embers on it. `PhysXFireSpread3D.get_doused_cells()`.
- `PhysXFireSpread3D.use_weather_moisture` (on): fuel moisture follows the active `WeatherMap3D`, drying or damping towards the air's equilibrium moisture over `moisture_timelag`, and rain wets the fuel at once, slows the front and puts burning ground out; `get_moisture_at()` reads it.
- Fire whirls: a strong flank of a `PhysXFireSpread3D` running along the wind can spin up a whirl of flame some three flame lengths tall that wanders downwind and lofts firebrands higher, most often when the wind is near the fire's own updraft speed. `fire_whirls` (on by default), `get_whirl_count()`, `get_whirls_spawned()`.
- Rivers over their banks, lakes and any other water soak the ground they cover, and still floodwater leaves its silt and ash behind as fresh mud (`GroundSurface3D.flood_silt`).
- Snow contract: `WorldSnow.avalanche_pressure_at` and `avalanche_peak_pressure_at`.
- PhysXFlow3D `diffuse_transmission` (on by default): in raster, bright gas lets the scene behind it through, blurred, by multiple scattering (two-stream transmittance beyond the direct beam), as under the path tracer.
- `PhysXFlow3D.fire_light`: a burning Flow emitter lights its surroundings with a soft-shadowed light that flickers at the flame's puffing frequency (raster and path traced; under the path tracer it stands in for the flame's glow as a light source, so the ground is lit without noise). `fire_light_energy` scales it.
- `PhysXFlow3D.embers`: glowing blackbody embers rise from a fire as streaks along their flight, `ember_rate` per second.
- PhysXFlow3D `ground_color` (white by default): the colour of the ground under the gas for the raster light scattering pass, scaled by `ground_albedo`. The light the ground sends up into a cloud's base takes it, as path-traced bounces take the ground's own colour.
- PhysXGroundDust3D: tyre dust near the camera simulated in Flow. Every sliding or spinning wheel feeds it; the dust trails, rolls in the car's wake, is pushed by the ground wind, flows round the car body, rests on the ruts and shades the ground by its density. Farther dust stays with GroundDust3D.
- GroundSurface3D `get_height`, so a PhysXFlow3D terrain floor can follow the deformed sand.
- `PhysXFlow3D.ground_albedo`: the sunlit ground under Flow gas lights its underside in raster, as path tracing's ground bounces do; snow powder clouds use 0.8.
- NVIDIA Flow gas now pushes what is in it: `PhysXFlow3D.push_bodies` (on) blows dynamic bodies such as debris and Blast pieces with drag from the gas velocity, `PhysXCloth3D.flow` lets a flag or tarp be blown by a Flow gas and stir it back, and `PhysXFlow3D.sample_velocity()` reads the gas velocity.
- PhysXFlow3D `scattering_albedo` (default 0.9): how much light the gas keeps at each scatter, in both the path tracer and the raster renderer, so very white media such as snow powder (about 0.99) stay bright inside instead of turning grey.
- The raster renderer adds the light of scattering orders past its three multiple-scattering octaves for gas whiter than the 0.9 default, so it brightens with `scattering_albedo` as the path tracer does.
- PhysXFlow3D `terrain_floor` (on by default): the ground under the gas is a solid, laid as overlapping tiles tilted to the slope, so smoke and dust lie on and run down terrain instead of sinking into it. Heights come from `terrain_path` or a downward ray onto static bodies.
- PhysXFlow3D `smoke_buoyancy` (Flow's buoyancy per smoke): below 0 the smoke is heavier than air, for dust and cold fog.
- MPM fluid makes spray, foam and air bubbles (Ihmsen et al. 2012 diffuse particles; bubble drag and foam surface hold from Wretborn et al. 2022). On by default through `foam_enabled`.
- Cloud sitting on wooded ground drips from the trees: leaves catch fog droplets into the canopy, which drips onto the ground and wets it (`WeatherMap3D.fog_drip`, `WorldWeather.fog_water_at`, `fog_drip_at`).
- Hot air above fires bends light: the background shimmers through the plume, from the simulated temperature, in raster and path tracing (`PhysXFlow3D.heat_shimmer`).
- Heavy bodies and vehicles break through lake ice too thin for their weight (white and thawing ice give first); the hole freezes over again.
- Feet, wheels and other moving bodies kick up the fallen leaves they pass through.
- Fallen leaves float and drift on ponds and rivers, lie on snow, get buried by fresh snow and reappear when it melts (`LeafFall3D.leeway`).
- Snow drifts into the lee of rocks, walls, buildings and vehicles and blows off their tops (`SnowCover3D.drift_obstacles`); blown sand drops behind them (`GroundSurface3D.obstacle_lee`).
- Boulders and vehicles block the wind (`RockField3D.wind_obstacles`, `PhysXVehicle3D.wind_obstacle`); any node in the `weather_shelter` group can list its own boxes with `get_wind_obstacles(rect)`.
- Weather contract: `WorldWeather.obstacle_height_at` and `obstacle_lee_at`.
- Feet and tyres leaving mud print it on the firm ground beyond, thinner with each step, and water washes it off (`WorldGround.track_mud`, `WeatherMap3D.get_body_mud`).
- Shader built-in `RAY_FOOTPRINT` (fragment): the width of the path tracer's ray cone where it meets the surface, in world units; 0 in raster. Rivers use it to filter ripples finer than a pixel into roughness, as raster does.
- Rain and snow wash smoke haze and dust out of the air (`WeatherMap3D.smoke_washout`, `PhysXFlow3D.rain_washout`).
- `RainFall3D`: falling rain round the camera from the weather map, streaks slanting in the wind, splashes, rain haze, and drips from leaves and eaves that keep falling after the rain. `max_drops`, `splashes_enabled`, `drips_enabled`, `haze_enabled`, `shelter_enabled`.
- Raindrop rings on the sea, lakes, pools, rivers, live water and the ground's puddles, raster and path traced; heavy rain dulls reflections (water shader uniform `rain_rings`).
- `WeatherMap3D` rain on leaves: the canopy holds rain and drips after it stops (`canopy_water_enabled`, `canopy_storage`); rain and snow split by the air's temperature at each height (`get_rain_share_at`, `get_rainfall_at`, `get_snowfall_at`).
- `BaseMaterial3D` `wetness_canopy`: leaves stay wet while the canopy holds water, with beads on their upper faces; on for trees and falling leaves, and ground plants.
- `WeatherRunoff3D`: rain runs off the land over kilometres; ground with runoff over it stays wet.
- `PhysXRiver3D` `rain_response` (on): rivers rise and run faster with the runoff; lakes with `level_from_flows` rise with it.
- Two-layer refraction in Forward+ (`rendering/transparency/refraction_second_layer`, on): water and glass that read the screen texture (Transmission, refraction) now show the refracting surface behind them, such as the pool under a falling stream or a second pane of glass, instead of only the opaque scene. Depth peeling, one extra layer; only frames with such a surface in view pay.
- Shrub and tree leaves near the sea brown one by one with the salt the spray leaves on them, as grass does (`weather_spray_map`).
- Sea salt melts shore snow and lake ice below freezing, as much as its brine can hold, and meltwater carries it away (`SnowCover3D.salt_melt`).
- `PhysXSeaCaveWater3D`: the sea inside sea caves, from `CaveNetwork3D`'s surge (level, width and current along the passage) with the river's surface, from the arch in. Short waves come in at the mouth and reflect off the walls and the back of the cave (Water Surface Wavelets, Jeschke et al. 2018), as real geometry; steep faces break white. `CaveNetwork3D.sea_water` (on) makes one.
- `PhysXWaterSurface3D` water clipping: nodes in the `water_clippers` group give capsules where the sea cuts itself out and cross-fades to another surface, in raster and the path tracer. `CaveNetwork3D.get_water_clip_capsules()` cuts the sea along sea-cave passages; `get_sea_cave_water()` gains `along`, `covered_from` and `wave_rms`.
- The sea surges into sea caves: waves run up the passage, growing as it narrows, with currents in and out, and storm swells drive air up blowholes (`CaveNetwork3D.sea_surge`, `get_sea_cave_water`, `get_blowhole_spout`, signal `blowhole_spout`).
- Sea spray from breaking waves wets the shore downwind and leaves salt that rain washes off; cliff faces catch the spray, and salted grass browns at the tips (`WeatherMap3D.sea_spray`, `WorldWeather.sea_spray_at`, `salt_at`, `WorldWater.breaking_at`).
- Lying snow lays grass, crops and plants down under its weight and buries short grass; soft stems give first.
- The weather contract also answers day of year, season, cloud cover, water and surface temperature, ground height and time scale; ground, snow, vegetation and water now read the weather only through it.
- Terrain generator: coastal dunes. The beaches feed wind-blown sand inland on a fine grid; marram builds foredunes along the plant line, and blowouts and parabolic dunes open where the cover fails (`dunes_enabled`; `get_dune_height()`, `get_dune_stability()`).
- Terrain material: scree shows a gravel and fines matrix between its stones up close (`rock_detail_enabled`).
- Sea cliffs grow a patchy white salt crust where the spray's salt dries on rock and scree, gone while the stone is wet (TerrainMaterial3D `salt_bloom`).
- Terrain generator: desert sand seas. Transverse ridges, barchans, linear and star dunes grow over `sand_sea_rect` from the wind regime and the sand cover (`sand_seas_enabled`, `sand_sea_kind`, `sand_sea_depth`, `sand_sea_wind_angle`, `sand_sea_scale`; `get_sand_sea_height()`).
- Avalanches break trees: `TreeWind3D.avalanche_enabled` reads `WorldSnow.avalanche_peak_pressure_at`; crowns snap from about 3 kPa, stems by diameter (10-20 kPa at 30-50 cm), falling downslope. Felled trees cut their leaf area out of the weather map's canopy.
- Bark beetle kill: `TreeGenerator.beetle_years` grows a conifer from green attack (resin beads, boring dust) through red needles to a grey snag shedding its bark, then a broken top; mesh meta `tree_beetle_years`. Stand `STAND_BEETLE_SPRUCE` with grey snag spots, a red front at their edges and living spruce between, sized by `beetle_outbreak`.
- `TreeGenerator.get_living_meshes()`: a species' meshes without its fire band variants.
- Trees: beech and birch boles carry dark branch-scar chevrons below their shed limbs, a callus knob over the scar and two arms fading down round the stem, longer and flatter the older the scar (`bark_chevrons`).
- Five broadleaves: aspen, black poplar, wild cherry, hornbeam and sweet chestnut, each with its own form, leaves, bark, seasons and habitat (`TreeGenerator.PRESET_ASPEN` to `PRESET_SWEET_CHESTNUT`).
- Poplar leaves tremble in the lightest air.
- Hornbeam stems and limbs are fluted.
- Wild cherry flowers white in April.
- Cork oak: `TreeGenerator.PRESET_CORK_OAK`, an evergreen oak whose short bole divides into a few thick spreading limbs under a broad crown, with small toothed leaves grey below and deep, spongy grey-buff cork bark.
- Leader split for decurrent crowns: the stone pine and cork oak leaders stop at a set height and a few limbs take over, clear of side limbs until near the crown.
- Cork harvest: `TreeGenerator.cork_stripped_years` strips the cork oak's bole and limb bases, bright orange when fresh, red-brown within weeks, near black within the year, then new cork growing back, with a step up to the virgin cork above. By default each tree picks a stage of the nine-year cycle.
- Date palm: `TreeGenerator` preset `PRESET_DATE_PALM` with a trunk of cut leaf bases in their diamond lattice, arching feather fronds with V-set pinnae and basal spines, a dead-frond skirt and offshoots on wild palms, flowers and hanging date bunches by season; stand `STAND_DATE_OASIS` (tended rows, wild clumps, olives beneath).
- Fire band variants: placed tree species carry one variant per fire band with mesh meta `tree_fire_years` and `tree_fire_band`, which `VegetationField3D` picks by burn age. `TreeGenerator.fire_variants`.
- Desert shrubs: `TreeGenerator.PRESET_CALLIGONUM`, `PRESET_WHITE_BROOM` and `PRESET_SALTBUSH`, taken by `make_shrub_species` in every shrub form, for sand seas and their interdune flats.
- Calligonum grows leafless jointed green twiglets and red bristly fruit in spring that dry to buff; white broom hangs silvery switches and flowers white from January to March; saltbush is a dense, matte silver-grey bush.
- Shrubs carry an extra first level of detail a few metres out, so the full meshes cost a third to a half less in the middle distance.
- Calligonum flowers white from February to April; saltbush carries pale fruiting panicles above its leaves from late summer into winter.
- Dwarf fan palm: `TreeGenerator.PRESET_DWARF_FAN_PALM`, a clump of short shaggy, fibrous trunks or stemless crowns with plicate fan leaves on spiny green petioles and a skirt of dead leaves; spring flowers among the leaf bases and dates on female plants. In the five `make_shrub_species` forms.
- Trees a fire killed outright redden over the first months and drop their whole crown over a year or two; the same mortality rule (`VegetationFire::tree_killed`) drives the leaf shader and `TreeWind3D`'s standing snags.
- Trees regrow after fire: `TreeGenerator.fire_years` gives a charred snag with its species' response, epicormic shoots (cork oak), a basal clump (holm oak and most broadleaves) or seedlings on the ash bed (maritime pine, rockrose). `get_fire_response()`.
- Trees: wind-flagged trees with limbs only on the lee side and krummholz mats at the tree line (`wind_exposure`, `krummholz`; flagged and krummholz forms in the subalpine stand).
- Trees: trees on banks with roots running down the slope and exposed by erosion (`ground_slope`, `bank_erosion`).
- Gorse and broom: `TreeGenerator.PRESET_GORSE` and `PRESET_BROOM`, with gorse spines and pea flowers and pods as geometry, green twigs, and flowering seasons (`TreeGenerator.get_bloom`, `get_leaf_season` "flowering"). `TreeGenerator.make_shrub_species` returns a placeable species in young, mature, old, thicket or wind-pruned cushion form.
- Hedge shrubs: `TreeGenerator.PRESET_BLACKTHORN`, `PRESET_FIELD_MAPLE` and `PRESET_DOG_ROSE`, and `make_shrub_species` takes them with hawthorn and hazel.
- Cut hedges: `TreeGenerator.SHRUB_HEDGE` grows a two-metre segment of flailed field hedge, A-shaped or boxed, leafy to the ground, for laying end to end along field edges.
- Hedge seasons: hawthorn white in May with haws in autumn, blackthorn white on bare twigs in March and April with sloes, dog rose pink in June with scarlet hips.
- Holm oak: `TreeGenerator.PRESET_HOLM_OAK`, an evergreen oak with a short bole under a dense, dark, rounded dome, small leaves grey below and dark grey cracked bark.
- Ice storms load trees: a new weather contract reports glaze (clear ice from freezing rain), and wind-rigged trees carry its weight, bow and break under it, and stand up again after the thaw (`TreeWind3D.glaze_load_enabled`).
- Freezing rain: a warm layer aloft (`WeatherMap3D.warm_nose_temperature`) turns rain over sub-zero ground into glaze, accreted by Jones' ice model and melted in a thaw (`get_glaze_at`).
- Clear ice on surfaces glazed by freezing rain, raster and path traced (`BaseMaterial3D.glaze`, on for trees).
- Glazed trees as geometry: a clear ice coat round twigs and limbs and icicles under them, seen alike by raster and the path tracer (`TreeGenerator.glaze_mm`).
- Near trees in a vegetation field grow the weather's glaze as ice geometry, in bands, and swap as it builds or melts.
- After an ice storm: broken tops, stripped crowns and birch bent over in arches, by species, and a northern hardwood stand after one (`TreeGenerator.ice_storm_years`, `STAND_ICE_STORM`).
- Trees: deadwood meshes expose `tree_deadwood_features` (peel edges and drying checks, 8 floats each) for placing growth along them.
- Wild olive: `TreeGenerator.PRESET_WILD_OLIVE`, a gnarled small tree of crooked stems under a dense, pale silver grey-green crown, narrow leaves silvery below.
- Maritime pine: `TreeGenerator.PRESET_MARITIME_PINE`, a tall pine with a long clear bole, a dense irregular rounded crown, long stout needles and thick purplish plated bark.
- Carob: `TreeGenerator.PRESET_CAROB`, an evergreen with a short trunk under a broad dense dome of glossy paired leaflets.
- Needle cast after fire: needles and leaves a fire killed brown fall over the following year, most in the first months, read from the new `fire_age_map`.
- Trees: roots draped over a generated boulder beside the stem (`root_stone`).
- Trees: bank forms with slope variants for stream banks and gorge sides, in the riparian and beech stands.
- Mediterranean scrub shrubs: `TreeGenerator.PRESET_GUM_ROCKROSE` (white blotched flowers, capsules, summer leaf fold), `PRESET_KERMES_OAK` (spiny-toothed leaves, acorns in spiny cups) and `PRESET_LENTISK` (paripinnate leaves, red to black drupes on female plants), in the five `make_shrub_species` forms.
- Stone pine parkland: `TreeGenerator.STAND_STONE_PINE`, open-grown umbrella pines about 11 m apart with saplings, snags and logs.
- Stone pine: `TreeGenerator.PRESET_STONE_PINE`, the umbrella pine. A dome when young, then a flat crown as wide as the tree is tall on a clear bole, with long needles in tufts, plated red-brown bark and cones of three ages on top of the crown.
- Storms break and throw rigged trees: `TreeWind3D` checks each limb's wind moment against its wood (species MOR, knots) and each tree's against its root anchorage; broken limbs and thrown trees (with their root plate) fall as hinged PhysX bodies under the wind, and on landing become Blast destructibles that snap where they hit and settle under their own weight, a thrown tree lying propped on its plate standing on edge. `TreeWind3D.storm_*`, `TreeGenerator.storm_kit`, signal `storm_damage` with the root pit.
- Vegetation: alpine and scree plants above the treeline: moss campion cushions, purple saxifrage, mountain avens, curved sedge, dwarf willow and alpine toadflax, in fellfield, grassland, snowbed and scree sets above the map's own treeline (growing-season temperature, `PlantSpecies.RULE_SEASON_TEMPERATURE`) and sorted by curvature, sun and talus (`PlantGenerator.make_alpine`).
- Vegetation: bog and moor plants as real geometry: sphagnum hummocks, cotton grass with soft cotton heads, bog asphodel and sundew, sorted into hummocks and hollows on wet, level ground (`PlantGenerator.make_bog()` for blanket bog and valley mire).
- Vegetation: cereal crops on `GrassField3D` (`crop`: wheat, barley, oats, rye). Each tiller is real geometry (stem, four leaves, the ear with awns, or the open oat panicle) in drill rows (`row_spacing`, `drill_angle`), one to three tillers to a plant, swaying in the same wind as the grass. `crop_stage` (BBCH) sets the look: leafy rows, stem elongation, heading, ears and straw ripening from green to gold with the leaves dying from the bottom, nodding barley, and stubble after harvest.
- Vegetation: crop fields (`GrassField3D.fields`): polygons each with its own drill angle, fixed stage or sowing calendar (`sown_day`, `harvest_day` with a season source; `crop_calendar_stage`), tramlines (paired unsown wheel tracks) and a headland drilled round the edge. The ground under them shows the drilled soil and darker wheelings, and past the tillers the crop's colour and cover at its stage (`crop_canopy_look`), so fields read as a patchwork to the horizon.
- Vegetation: dune plants follow the terrain generator's coastal dunes, embryo and mobile dune sets on moving sand and fixed dune sets where marram holds it (`PlantSpecies.dune_range`, `RULE_DUNE`).
- Vegetation: dune plants as real geometry: marram, lyme grass and sea holly in embryo, mobile and fixed dune sets by distance to the water (`PlantGenerator.make_dunes()`). Placed plants now shelter blowing sand and trap it when their field is in a ground surface's `wind_shelters` (`VegetationField3D.sample_lateral_cover()`, `PlantSpecies.wind_frontal_area`).
- Vegetation: plants past their range can be drawn as real volume instead of ground colour, a porous voxel shell of their leaf cover out to 150 m (`VegetationField3D.far_volume`, on by default; `far_volume_range`, `far_volume_cell`).
- Vegetation: Atlantic heath: bell heather, cross-leaved heath and crowberry as real-needle dwarf shrubs, in dry, wet and maritime heath sets placed by rainfall, winter cold, wetness, shade and coast exposure (`PlantGenerator.make_heath`).
- Vegetation: ground mist as a real gas in the near field, pooling in hollows, parting round walkers and burning off as the sun climbs (`VegetationMist3D`, needs Flow).
- Vegetation: pollen puffs when bodies brush grasses and other wind-pollinated plants in flower (`VegetationPollen3D`, needs Flow; `PlantGenerator.get_pollen_release`).
- Vegetation: salt marsh and shingle plants: glasswort, cord-grass, sea purslane, sea aster, sea lavender, sea kale, sea campion and yellow horned-poppy, zoned up the tidal frame in pioneer, mid and high marsh sets on sheltered, level coasts and a shingle set on the backshore (`PlantGenerator.make_saltmarsh`; `PlantSpecies.RULE_TIDE_HEIGHT`, `RULE_COAST_EXPOSURE`, `RULE_BEACH` from the terrain generator's sea).
- Vegetation: Mediterranean scrub: rosemary, French lavender, thyme and sage-leaved rockrose as real-leaf dwarf shrubs, in garrigue and maquis sets placed by winter cold, rainfall, aridity and soil depth, with the rockrose's summer drought; `PlantGenerator.apply_scrub_rules` places other scrub shrubs in the same sets (`PlantGenerator.make_scrub`).
- Vegetation: waterside and wet-stone plants as real geometry: marsh marigold, meadowsweet and butterbur placed by distance to water (`PlantGenerator.make_banks()` for streams, lakes and waterfall spray), aquatic moss trailing downstream on river stones and liverworts on wet tops (`PlantSpecies.stone_top_water`, `follow_flow`).
- Vegetation: heath and scrub sets now include the woody shrubs: gorse and broom on dry heath, wind-clipped gorse cushions on cliff-top heath, lentisk, kermes oak, gum rockrose and dwarf fan palm in the maquis, kermes oak cushions, young fan palms and young gum rockrose in the garrigue, each in clumps under the set's rules (`PlantGenerator.make_heath`, `make_scrub`, `shrubs`).
- Vegetation: worn paths: give `VegetationField3D` and `GrassField3D` a list of `paths` (centre line, width, walkers a year) and plants thin out and grow shorter by how well their growth form resists trampling, leaving bare trodden soil in the middle and tough rosettes and grasses at the edges (`PlantSpecies.trample_resistance`, `GrassField3D.trample_resistance`).
- Characters print the ground, snow, sand and mud with their feet, step by step, not with their whole capsule; grass, plants and water still feel the body (`WorldContracts.describe_body` walker, meta `world_contact_feet`).
- A river's current lays the grass and plants under it downstream, flat in a fast stream, from the water contract's surface and flow.
- Fire melts the snow under it, whatever the air temperature (`WorldFire`).
- Plants, hair, falling leaves, ash and embers, smoke and rock dust lean into or drift toward a nearby fire's indraft.
- Tyres lose grip on lying snow (more on powder and slush, near ice on a hard crust) and on bare lake ice; chains and lugs win it back.
- `PhysXWaterSurface3D.foam_shade` (0.8): whitecaps and shore foam shade the bed under them in raster through the caustics map (bubbles send most of the sun back up), as the path tracer already did from the foam itself.
- `WorldWater.wave(position, direction, height, period, width)`: an impulse wave in metres and seconds from a landslide, avalanche, calving or rockfall entering the water. `PhysXWaterSurface3D.submit_wave` seeds it in the ripple solver as one crest and trough with its long-wave velocity, so it runs one way at sqrt(g h), runs up the shores and reflects; water without a solver takes a splash of the crest's height.
- `OasisSprings3D`: a still pool at each desert spring (`springs`, x, level, z and discharge in L/s, or `spring_source` with `get_springs()`), sized by its water balance (area = discharge / (evaporation + seepage), evaporation from the climate by Hargreaves or set) with a noise outline unique to each spring, and sand boils at its vents whose floors heave with the flow while the surface above lifts and sheds rings.
- Rivers carry a load entering by one bank as a plume along that bank, spreading across by turbulent mixing over tens of channel widths, instead of mixing it at once through the whole channel.
- Rivers drop silt and ash where the water slackens (by the banks, in pools); `PhysXRiver3D.get_sediment_deposit_at()` and `WorldWater.sediment_deposit_at()` give what has settled, in kg/m².
- `WorldWater.add_sediment_mass(position, mineral_kg, ash_kg)`: a load dropped into water at once (a debris flow's or landslide's fines), mixed through the river section or lake it lands in and capped at hyperconcentrated flow (1000 kg/m³). Debris-flow dumps through `add_sediment` were held as a rate for two seconds, doubling their mass, and a second dump into the same river section on a later frame replaced the first.
- Rivers and lakes carry suspended sediment from `WorldWater.add_sediment` (silt and clay, ash and char): rivers move it downstream at their speed, lakes mix it through their volume and let it settle (silt in about half a day, ash in about two). Silt browns and ash greys the water alike in raster and path tracing; raster turbid water now adds multiple scattering so it reads opaque and tan like the path-traced water.
- Cold air pools: on clear calm nights valleys and hollows fill with colder air, so frost and fog form there first while slopes above stay milder (WeatherMap3D `cold_pools`).
- WeatherRunoff3D starts post-fire debris flows: burnt steep basins in intense rain (USGS M1 likelihood, Gartner volume) emit `debris_flow(event)` on the runoff and on `WorldGround`, with the outlet, volume, channel path, bankfull widths and burn severity. `debris_flows` (on by default), `debris_flow_threshold`.
- Drainage winds: on clear calm nights cold air runs down slopes at 1 to 3 m/s a few metres above the ground, in every wind reader and the plants' wind (WeatherMap3D `drainage_winds`).
- Rime: ground standing in freezing cloud grows white rime on the windward side of plants, rocks and cliffs, thicker the longer it lasts, and sheds it in a thaw (WeatherMap3D `rime`).
- WeatherRunoff3D answers the runoff contract (`WorldGround.add_runoff_load`): loose silt and ash put on the land move down the drainage with the water and enter rivers and lakes through `WorldWater.add_sediment`.
- Valley fog wets the trees standing in it (fog drip) and rimes them below freezing, through `WorldWeather.fog_water_at`.
- Valley fog: saturated cold air pools fill with a flat white fog sea on clear calm nights that lifts after sunrise or in a wind; the top is readable through `WorldWeather.valley_fog_top_at` (WeatherMap3D `valley_fog`).
- Bodies coming out of water, wet mud or puddles leave wet footprints and tyre tracks that fade along the way, drip where they stand, and dry with the weather (`WeatherMap3D.wet_tracks`, `get_body_water`).
- Avalanche paths keep the forest young: where a dense avalanche breaks trunks the stand starts again, so tracks fill with pioneers (SnowAvalanche3D `stand_damage`).
- A beaver dam node: when it fails, its drained pond becomes a beaver meadow that plants and trees grow into (`WorldBeaverDam3D`).
- Ground standing at the low cloud's base fills with hill fog that wind and sun do not clear, and lightning starts at the local cloud base (`WorldWeather.cloud_base_at`).
- Smoke and dust take the colour of the ground under them in the light it bounces up: terrain layers, wet ground and snow (`WorldGround.albedo_at`, `WorldSnow.albedo_at`, PhysXFlow3D `ground_from_world`, on by default).
- The air follows the season and the time of day: coldest near dawn, warmest in the afternoon, humid at night (`air_follows_climate`, `air_daily_cycle`, `daily_temperature_range`), and cools with height.
- The sun dries wet ground faster than shade or night (`sun_drying`).
- Clear calm nights bring dew, and hoarfrost on terrain, grass, plants and rocks below freezing; the morning sun melts it (`dew_and_frost`).
- Radiation mist comes sooner and thicker over wet ground, and steam fog rises off lakes and the sea when the air is much colder than the water (`WeatherMap3D.get_water_temperature`).
- Fire dries the ground under it, and fuel lying on wet or dewy ground burns slower (`WorldFire`).
- Lightning strikes tall things first and can start fires in dry fuel (`lightning_ignition`).
- Tyres lose grip on wet, flooded and icy ground, and aquaplane at speed.
- Every moving body bends grass, plants and branches, presses ground and snow and ripples water (`physics/3d/world_contact/auto_join`).
- World contracts: weather, water and body contacts each behind one interface (`WorldContracts`), with script stand-ins for tests.
- Weather rain follows the terrain climate: more on windward slopes, a rain shadow behind ridges, and rain or snow by each spot's own height, so summits snow while valleys rain (WeatherMap3D `orographic_rain`).
- `WorldGround.relief_at` and the `terrain_relief_map` global: the drawn ground's relief over the heightfield, for anything placed on the terrain.
- Tyres take their grip on snow from the snow itself where it keeps one: packed roads and snow polished to ice by traffic (`WorldSnow.grip_at`).
- Drained beaver ponds are a stand disturbance, so meadows can grow where a dam failed (`WorldStand.DISTURBANCE_BEAVER`).
- Deer browsing pressure over the stand, with how high the animals reach, so plants and young trees can show browsing (`WorldStand.browse_at`, `browse_reach_at`).
- A stand-age contract gives the years since the last stand-replacing fire, windthrow or beetle kill at any point, for forests that age (`WorldContracts.get_stand`, `WorldStand.stand_age_at`).
- Game trails are published once for every system to read along their tread, and boar rooting is a field-layer disturbance (`WorldStand.set_trails`, `trail_at`, `rooting_age_at`).
- Lightning that strikes a tree crown is remembered by the stand, so forests can show the struck tree's scar for years after (`WorldStand.strike_age_at`, `WeatherLightning3D.record_tree_strikes`).

### Changed
- Destructible pieces are drawn as instances of per-chunk meshes built once per asset and shared, instead of a merged mesh rebuilt on every spawn and split: no more frame stall when a large asset such as a tree spawns or breaks.
- `PhysXCloth3D`: wind gusts vary across the cloth so it ripples and billows instead of tilting as a plane; cloth no longer falls through thin colliders such as ropes and rails; new `move_pins()` hangs cloth from pegs set closer than it is wide, so it falls in swags.
- Wet prints and drips read their contact wetness with a Catmull-Rom filter in raster and path tracing, so small prints keep a rounded shape instead of square texels.
- PhysXDebrisSurge3D finds the scene's GroundDebrisFlow3D by itself and its lead surge rides the mud body's front; later surges run behind it.
- Flow's default `heat_ramp` is a blackbody: flames have a bright core and sharp tongues, and cooler gas reads as smoke instead of an orange glow.
- The path tracer honours a light's `light_volumetric_fog_energy` when it lights participating media.
- PhysXFlow3D raster smoke lighting is on by default: `light_scattering`, `ambient_scattering`, `sun_scattering`, `cast_shadows` and `scattering_temporal` now default to true.
- PhysXParticleFluid3D (MPM): `mpm_auto_colliders` is on by default and takes static bodies and every shape of a body, so a basin built from boxes holds the fluid without listing it. Scenes that relied on only the bodies in `mpm_colliders` (for example particles meant to fall through a ground body and be handed to a height field) should turn `mpm_auto_colliders` off.
- MPM fluid spray is drawn as clear water drops; foam and bubbles stay white.
- PhysXParticleFluid3D's default liquid is clear water: transmission with refraction (n 1.33), Fresnel reflection and depth tint, instead of a translucent blue tint.
- MPM fluid surface is smooth: a wider surface kernel (three particle spacings) and normals continuous across grid cells, so it no longer shades as facets.
- PhysXParticleFluid3D defaults to `render_mode` Isosurface (a real mesh that casts shadows and shows in reflections and path tracing) with `foam_enabled` on.
- `GroundDust3D` and `CaveNetwork3D` follow the current camera when `follow_target` is empty, as the weather, the ground and the other world systems do. A cave network whose meshes were built with `build_meshes()` keeps them and does not stream.
- PhysXGroundGrains3D: each thrown speck keeps at least about 1.3 pixels across, so the spray arc reads from several metres away.
- Needle ice, frozen ground and puddle ice follow the ground's surface temperature instead of the air's, so clear calm nights with the air just above freezing grow needle ice and skim puddles over.
- PhysXHair3D.cards_enabled is on by default: far hair draws as thick strands per clump in raster.
- Path tracing: transmissive surfaces pick reflection or transmission by the Fresnel at the view angle instead of the head-on reflectance, so water and glass seen at grazing angles show their sky reflection without the bright speckle (about a third of the noise at the same sample count).
- PhysX: static bodies entering a space go into the scene together before the next step or query, through a pruning structure for large batches, so streaming in a region of static bodies costs less in its first frame. Adds `docs/bench/physx_openworld`.
- PhysX: bodies with the same friction and bounce share one material instead of each making its own, so streaming a region no longer costs a step that grows with the world (5,000 statics: 3.5 to 8 ms less), and large worlds stay under PhysX's 65,535-material limit.
- PhysX: a streamed region's static bodies enter the scene over a few steps (`physics/physx_3d/streaming/statics_per_step`, 1024), those near moving bodies and those a query reaches first, so nothing falls through or is missed; static removals go out in one batch. The first-step hitch of a region drops by up to a third with up to 10,000 statics loaded.
- Terrain features are on by default: `dunes_enabled`, `glacial_enabled`, `glacial_converged`, `tile_erosion_enabled`, `strata_enabled`, `guide_preview`, `ice_worn_detail`, `deposition` 0.5, `moraine_age` 2000, `scree_age` 10000, `meander_age` 3000, `outwash_age` 10000 (TerrainGenerator3D); `cliff_relief` 0.6 m (Landscape3D); `rock_detail_enabled`, `cliff_self_shadow`, `far_blend_enabled`, `far_start_from_vegetation` (TerrainMaterial3D). Turn them off where a project needs a faster generate.
- Terrain material: sand the generator laid (beaches, dunes) holds on slopes up to the cliff slope instead of turning to soil past 40 degrees.
- Terrain material: scree stones stand out of the gravel bed in parallax, with their own sun shadows under the raster and the path tracer (`rock_detail_enabled`).
- Terrain material: cliff faces break into irregular blocks with long bedding cracks and broken cross joints instead of a regular panel grid (`rock_detail_enabled`).
- Terrain material: thin soil on talus shows as grey debris, and the layer blend widens with distance so far slopes do not shimmer.
- Terrain generator: talus cones stay smooth, with no erosion gullies or ledges cut into them.
- Trees build faster: bark and moss textures are made once and shared by every tree generator, so forest-grown trees build about a third faster with identical results.
- Trees: smooth bark (beech) shows cross-stem creases, lenticel striations and a fine grain instead of soft blotches.
- Far tree meshes leave out the displaced bark relief (drawn by the near mesh) and the centimetre fruit; far date palm pinnae are two triangles. A wild date palm clump far mesh is about half the triangles.
- Trees: birch lenticels vary in length, thickness and spacing and gather in bands, instead of one dash per grid cell.
- Trees: far meshes of every broadleaf start at the lighter leaf level, with full leaves only near (`far_lod1`, on).
- Trees and shrubs: far meshes leave out leaf twigs under a millimetre, which only the near mesh draws (a mature lentisk's far bark 929k to 233k triangles).
- Gorse gets a near mesh like the other shrubs; its far mesh starts at the lighter spine, flower and pod levels (2.5M to 1.2M triangles mature).
- Trees grow about 15 % faster with identical meshes: leaf LODs, skin padding and needles fill their arrays in one pass, and the crown fire heights use selection instead of sorting every leaf vertex.
- Trees: krummholz mats grow as low domed cushions on many layered stems, their limbs under a skin of short needled shoots, instead of a flat table on one stem.
- Trees: the tree line follows the growing season's mean temperature (6.4 C), matching the alpine plants; flagged spruce sit just below it and krummholz mats just above.
- Trees: drying checks on logs are real splits, the bark's edge where it peels is a step of its real thickness, and moss margins are ragged and thin.
- Trees: full-leaf near meshes (`near_leaf_range` 60 m) and full-needle near meshes (`near_needle_range` 30 m) are on by default.
- Cork oak: a denser, darker crown on four thick limbs clad in cork, and virgin cork as thick ridges broken into blocks by wide, deep, dark fissures; the bole sweeps into its four limbs as one surface, its bark running on unbroken.
- Gorse and broom flowers and pods thin out with distance, as leaves do, with their colour kept: a mature gorse in summer draws about 70k crown-part triangles far off instead of 1.7M.
- Stone pine: the leader splits at about 5 m into three limbs that divide again, under a darker, denser cushion crown; stouter bole, long offset grey-brown bark plates with red-brown fissures (`BARK_PINEA`), and full-size cones set behind the needle tufts.
- Vegetation: the far colour that replaces plants past their range is matched live to the plants on screen, so the ground no longer lightens into a ring where the cover plants end (`VegetationField3D.far_match_view`, on by default).
- Vegetation: floor plants keep clear of a stone a tree's roots grow over (mesh meta `tree_root_stone`).
- Vegetation: fallen leaves and twigs no longer land on open ground far from any crowns (the litter rule's fade ran below zero litter).
- Ground mist sets its emitters only when a cell's place, density or wind changes, instead of seven property writes per cell every frame; the mist is unchanged.
- Ground mist reads wet ground, water and steam at each cell twice a second instead of every frame, and takes the ground height from the world's ground before casting physics rays.
- Oasis pools hold clear spring water (near pure water's absorption, little scattering), in raster and path tracing alike.
- An oasis spring whose ground is not hollowed below its level gets no pool or boils, with a warning; `TerrainGenerator3D.carve_oases()` carves it.
- Sand boils vary in size from vent to vent, with darker throats.
- Raster rivers mirror their banks where the screen shows them (screen-space reflections over the sky), instead of open sky everywhere; muddy water at grazing views keeps its brown instead of a blue-grey veil. Shallow turbid water shows its bed through the diffuse attenuation (Maritorena 1994).
- Flood water reads brown like milky coffee rather than pale milk: silt scatters forward as measured (backscatter about 2%) and carries the humic matter washed off with it; raster calibrated against the path tracer at flood loads.
- The contact wetness map dries and re-encodes only the area that is wet, and skips the GPU upload when nothing visible changed; the picture is unchanged.
- Wet tracks check each walking body's own-mud parts only when its children change, not every frame.
- Freezing rain reaches every reader of the rain share (cloth, hair, the snowpack, falling sleet), and a deep cold layer under the warm nose refreezes it to ice pellets instead (`WeatherMap3D.warm_nose_base`, Bourgouin 2000); `ice_storm_glaze` holds a glaze for tests.
- The weather map's cloud cover noise takes its per-update constants once instead of per cell (16 % fewer instructions, identical cover), and its texture packing runs on worker threads instead of the main thread.
- Ground cover reads for sand armour take the whole grid in one call under one lock, and stand-age lookups check one 64 m grid cell instead of every event; results are unchanged.

### Fixed
- `apply_radial_damage` on a scaled destructible: the point and radii are now in the asset's units.
- Blast pieces no longer fly apart and through the ground when they break: `PhysXDestructible3D.max_depenetration_velocity` (3 m/s by default) caps how fast PhysX pushes touching pieces apart, so projects need not cap it globally.
- Wet prints, drips and splashes stay drawn round the camera when the weather window follows a far-off anchor or vehicle.
- Raster Flow gas tinted by its colour once where the path tracer tints every scatter: near-white gas such as snow powder drew grey and coloured gas too light and neutral. Each multiple-scattering order now takes the colour to its own power, and the octaves are refit to the path tracer.
- The far side of a dense, bright Flow cloud lit from behind it no longer draws bright white in raster: its deep scattering orders fade by diffusion theory's transport coefficient.
- Screen-space refraction in MPM fluid no longer shows objects in front of the liquid.
- The foot of raster Flow gas lying on the ground drew dark: its sky and ground light now count the open side toward the camera, not only the gas straight above and below.
- Raster shadows of bright, forward-scattering gas (snow powder, steam) on the scene were too dark: they now pass the forward-scattered light on (delta-Eddington scaling); dark smoke keeps its full shadow.
- Flow gas lit from behind the camera drew mid grey with dark blotches in raster where path tracing shows it near white: multiply-scattered light now spreads evenly instead of leaning forward like single scattering.
- PhysXFlow3D: vehicles (bodies whose shapes live on their own PhysX actor) are solids for the gas again, from their CollisionShape3D children; before, they were skipped with an error each step.
- Path-traced smoke, dust and powder came out grey and see-through when the scene's bounce count was low: scattering inside gas now has its own budget instead of using up the surface bounces.
- Thin edges of Flow gas in raster were as bright as thick gas; light scattered more than once now needs gas around it, so wisps stay see-through as under path tracing.
- Raster Flow gas: a ground sample off the sun's shadow map no longer counts as fully sunlit and outvotes a shadowed one.
- A dark seam along the base of raster Flow gas lying on sloped ground: the snow under the gas was lit as if it lay at the gas box's floor, under the slope, and gas cut by the ground showed unlit where the scattering march ended a step early.
- Raster Flow gas: the scattering march's step budget counts only samples in gas, and the upsample no longer blends texels with no gas in as black.
- A build with Flow support no longer crashes when libnvflow.so / libnvflowext.so (or nvflow.dll / nvflowext.dll) are missing or incomplete: it reports one error and the Flow nodes stay inert.
- The lit face of large, thin-per-metre Flow gas (snow powder) drew grey in raster lit from the camera's side: multiple scattering now looks at the gas along the sun's whole line through the point, not only toward the sun.
- Flow smoke and dust in the raster renderer were lit up to 1.75 times brighter than under path tracing, which flattened their self-shadowing; they now match.
- Flow smoke and dust in the raster renderer now match the path tracer under a real sky: sunlit gas was too dark and sky-lit gas too bright (the earlier parity fix was measured against a background the path tracer does not light with).
- Horizontal banding in tall, dense Flow clouds in raster: the sun and sky volumetric shadow maps now step once per gas cell.
- Dense Flow gas (smoke above 1) drew no denser in raster than smoke 1; Flow's ray march now uses Beer-Lambert opacity, clamped at 2 as the path tracer does.
- A dark, dotted rim around Flow gas in raster: the light pass now uses the opacity of Flow's own ray march (Flow patch 0011).
- Raster Flow gas lacked the sky's blue: sky light is no longer halved or greyed by a whole-sphere average, and the ground under the gas is lit by the sky above it.
- PhysXFlow3D light scattering at reduced resolution no longer steps along the smoke's edges over sloped floors, and smoke in front of the sky now blends over time and upsamples smoothly.
- The ground under bright gas (snow powder, steam, white smoke) is no longer shadowed as darkly as under black smoke in raster: the gas's volume shadow passes the light it scatters many times (two-stream total transmittance), as under the path tracer.
- Raster Flow gas's shadow on the ground no longer stair-steps into a hard dark outline at the gas's edge: the shadow map averages four columns per texel and has a texel per two gas cells.
- The top of a deep, bright Flow cloud no longer draws dark under the sky: its sky light's scattering orders count the gas below the point as well as above, and in bright gas reach deeper by diffusion theory (bluer inside under a blue sky).
- Flow gas in a strong weather wind no longer boils at higher `vorticity`: vorticity confinement takes the gas's speed relative to the wind it is carried on, not to the ground (needs Flow rebuilt with physx_patches 0012).
- Flow gas in strong wind no longer fills `max_blocks` within seconds: blocks the wind moves fast stay allocated only while they hold some smoke, so empty air the wind blows through is freed.
- Flow gas drifts on the weather wind again: the wind reserves the blocks along the plume's path, swept downwind from the sources for as long as the smoke lasts (gas lives only in allocated blocks, and Flow does not allocate ahead of it).
- Flow gas keeps time below 60 frames a second: it catches up with up to eight steps a frame, as Godot's physics does (it took one, so at 30 frames a second it ran at half speed).
- PhysXParticleFluid3D's isosurface casts shadows in the raster renderer (a shadow-only copy of the surface casts it).
- A smooth MPM pour no longer fills with white specks: trapped air is measured against each particle's own velocity field, so only liquid striking liquid makes foam and bubbles.
- `foam_size` set on an MPM fluid no longer rescales its foam spheres twice.
- MPM fluid takes as many substeps as `mpm_stiffness` needs (up to 128) instead of quietly softening the water, which made it sag like a gel in layers at fine particle sizes.
- Emitted fluid leaves at its rest spacing from a round emission sphere, so a high `emission_rate` pours a stream instead of a sheet or a burst.
- PhysXParticleFluid3D's raster shadow copy is left out of the path tracer, where it turned the water black.
- MPM fluid surface no longer shows bright cell outlines: closed air pockets inside the marched surface are smoothed out before meshing.
- MPM fluid streams fall at full speed again: velocity damping is per second instead of per substep, so many substeps no longer hold a falling stream under 1 m/s. Pours now thin and break up as they accelerate.
- PhysXGranular3D (and the sand grains a tyre throws) draws as particles again: the fluid's Isosurface default had turned the grains into a clear-water surface, so thrown sand was invisible.
- Wind obstacles on raised terrain counted their height from the weather's flat ground height, so they cast a lee far too long.
- A `PhysXDestructible3D` (dynamic, intact) moved by a script now goes there at rest instead of snapping back to its body; a `PhysXCloth3D` placed by a script before its first step is rebuilt there.
- Path tracing honours `Environment.ambient_light_source = AMBIENT_SOURCE_DISABLED`: diffuse bounces that leave the scene no longer gather the sky (and a procedural sky's sun glow), so a scene lit only by its sun matches the rasterizer (a white Lambert plane under a 30 degree sun: 0.498 traced, 0.497 raster, 0.500 analytic; before, the sky added 7 to 17%).
- Path tracing: a surface whose custom shader is still compiling (`rendering/pathtracing/async_shader_compilation`) is traced with the default material until its shader is ready, if it is opaque and never discards; it was left out, so a character drawn by `PhysXSkinnedCloth3D` vanished for the first minute on a cold shader cache. Stills still wait for the real shader.
- Path traced fire and other glowing gas no longer breaks up into scattered bright specks at a few samples a pixel: the glow is gathered along the whole ray.
- Path tracing: a bounce ray that leaves for the sky no longer adds the weather's traced aerosol haze on top of the sky. The radiance map already holds that aerosol along the whole ray, and with the ambient light off the sky lights nothing, as in raster. A sun-only scene under a hazy WeatherMap3D was 17% too bright at a 30 degree sun and 35% at 12 degrees; it now matches the analytic value (0.502 vs 0.500).
- The path tracer skips caustic photons and the camera medium probe while no material can bound a medium, and dry ground, beside water or without it, no longer loses the radiance cache to the caustics map (`rendering/pathtracing/caustics`).
- Path tracing: a mesh whose vertex() samples a texture now follows that texture when it is rewritten in place (`ImageTexture.update`, `texture_2d_update`, a 3D texture update, `texture_replace`), material or global; it kept the shape from before the change until something else moved it.
- The weather contract now answers rainfall, snowfall, canopy water and ground water input from the weather map; snow and rain on bodies read none before.
- Windows and macOS downloads build again after the caves, rocks, avalanche, ground, burnable and waterside changes (ambiguous math overloads and narrowing errors on MSVC and Apple clang).
- Under a thick smoke plume the sky keeps a wide ruddy glow round the sun (the light the smoke scatters forward lights its own forward lobe), and `SkyClock`'s adapting exposure counts the smoke, so the land stays visible in brown light instead of near black.
- Fires' smoke now dims and reddens the sky's sun disc and the sunlight its air scatters (the aureole round the sun, the sky under the smoke), by colour as it already did the sun light. Before, the disc stayed white under a thick plume. New `WeatherSkyMaterial.set_sun_smoke`; `set_aerosol` takes the smoke's share.
- Forest edges no longer repeat one tree: edge trees get more variants and turn more freely. A deer wood's edge is browsed, with its mantle eaten down to hedged thorns. Forest-grown sycamore and horse chestnut now grow leafy crowns instead of dense balls of bare twigs.
- Forest edge trees keep green limbs low on their open side.
- Trees and shrubs: no more "index_count >= index_array_len" errors from LOD levels no smaller than their base.
- Gorse and broom flowers read as flat ochre cards in raster: petals now fold along the midline, each flower turns its own way, golden yellow with a shaded throat, glowing against the light.
- `TreeGenerator.make_woodland` and `make_stand` with one variant built four slope variants of each stream-bank tree (about 47M extra triangles in a European woodland); they now build one.
- Tree crown parts (cones, berries, keys, catkins, flowers) were lit from behind in raster.
- Smooth bark (beech, hornbeam) drew about 1.5 times too bright.
- PhysX vehicles (car, motorcycle, tank) hold still at `Engine.time_scale` 0 instead of printing "timestep must be positive" every frame.
- Path tracing: bands along the depth contours under flat water, where the outer caustics cascades took their photons from every other pixel row and column.
- Path tracing: water surfaces (sea, lakes, pools, rivers) cast their shadows through the water, so sunlight reaching the bed is tinted by the depth it crossed on the way down as well as on the way back up; shallow beds no longer read pale and warm against raster.
- `add_sediment` docs: it is a rate held for 2 seconds after each call; a one-off mass goes to `add_sediment_mass`.
- SkyClock: with its clock held (a still), the sun now dims and reddens as fires' smoke is added or drifts over; it only followed the smoke while time moved. `get_smoke_transmittance()` is 1 with `smoke_haze` off.
- Raster water: the light reaching the bed is cut by the surface's Fresnel transmission on the way in (direct sun at its angle, sky light by its hemispherical average), as path tracing does; clear shallow water no longer reads brighter and bluer in raster than in path tracing.
- Silty and ashy water no longer path traces as glitter: the load enters the medium by the similarity relation (same reduced scattering, broader phase), so it converges. Silt now reads khaki-tan, the same hue in raster (multiple scattering calibrated against the path tracer) and path tracing. White water and falls in loaded rivers take the water's colour (beige in silt, grey in ash).
- Silty water reads khaki to brown instead of pink-orange: the silt's absorption follows measured mineral particles (Babin et al. 2003), and white water on it takes a lighter beige.
- Silty falls and white water: a fall's sheet on a loaded river scatters like the river (a tan curtain in raster and path tracing; path tracing drew dark brown glass), and white water on heavy loads is cream to beige.
- Torn spray sheets on storm crests take the sun's shadow in raster (they ignored it), so a sheet under a cloud or in a cliff's shadow is dark. River and water-surface benches gain `--shadow-bar=Y`, a board whose shadow falls across the water mid-frame.
- Surf foam no longer shows the shore wave grid as rows of short straight bars: PhysXWaterSurface3D reads its shore wave fields smoothly (cubic) and tears the roller's white water with wandering streaks; foam noise uses turned lattices, its holes cluster and its grain is patchy.
- Path-traced open sea no longer turns black toward the horizon: wave detail is filtered by the pixel's footprint under the path tracer too.
- `PhysXWaterSurface3D`: the sea no longer lifts its surface onto land more than a few metres above the still water (swash runs no higher). Land along the edge of its grid carried on outward through the clamped depth texture and stood in the sky over the horizon as thin dark posts.
- Raster silty water matches path tracing (within about 2% at light and heavy loads); it read warm tan where path tracing showed grey-brown.
- Wet prints and splashes ahead of a high or distant camera now show: the contact wetness square centres on the ground the camera looks at, not on the camera.
- Windows export with "Modify Resources" (and PCK embedding) no longer produces an executable Windows refuses to start.
- A cloud base authored below high ground stays there, so ridges in the cloud still get fog drip.
- WeatherMap3D.advance() now sees canopies and walls added since the last frame.

### Improved
- Trees: beech and other smooth bark read mottled silver-grey up close, with smaller pale lichen crusts; smooth bark on dead wood stays grey; lying logs carry fewer crusts and their moss film lies in drifts; bare wood grain meanders and knots are larger.
- Trees: lying logs show deep drying checks, grain that bends round knots and patchy staining on bare wood; moss shoots fade into the carpet edge; bark stories (`bark_wounds`) are on by default.
- Trees: moss on logs and fallen limbs carries modelled shoots over its cushions; weathered bare wood shows ridges along the grain and a ragged torn bark edge; beech bark has softer folds and lenticels at 40 cm.

## build-f83759ed (2026-11-22)

### Added
- Ash blown off burnt ground settles downwind and darkens snow (WorldSnow impurity, as black carbon equivalent).
- `PhysXDestructible3D.initial_linear_velocity` and `initial_angular_velocity`: a dynamic destructible can start moving, so swapping a falling object for one keeps its motion.
- `PhysXBlastAsset.prepare_render()`: converts the chunks' render meshes ahead of time, from any thread.
- `PhysXBlastAuthoring.build_prefractured` takes pieces with several materials (a Mesh or an Array of surfaces; `PhysXBlastAsset.materials` by slot) and an optional `health` per bond (`PhysXBlastAsset.bond_healths`, a multiple of the destructible's health), so a tree's limbs draw bark, wood and leaves and a twig joint breaks before a trunk joint. `PhysXDestructible3D.get_piece_chunks()` lists the chunks a piece carries.
- Burning buildings drop their window glass as shards and their ceilings and roofs sag and fall in room by room. `PhysXBuildingFire3D.glass_panes`.
- PhysXBuildingFire3D records its first catch: `get_ignition_time()`, `get_ignition_cause()` ("direct", "firebrand" or "heat") and the `ignited` signal.
- `docs/bench/village_fire`: a wind-driven grass fire runs into a street of timber houses; prints which houses catch, when and by what; dry beds against the walls, lawns, buffer, gap and wind are options.
- Burnt-out rooms smoulder: their debris glows for hours, smokes, sheds embers in wind and can rekindle. `PhysXBuildingFire3D.get_room_ember()`, signal `rekindled`.
- Smoke runs ahead of building fires: rooms fill with a smoke layer from the ceiling that spills through doors into the next rooms and pours from windows and eaves minutes before flames; visibility inside is reported. `PhysXBuildingFire3D.get_visibility_at()`.
- Water puts burning buildings out: a hose or fluid water in a room knocks its fire down below flashover and puts it out with steam pouring from the windows, and a weak stream only holds it back. `PhysXBuildingFire3D.apply_water()`.
- Window flames of burning buildings run up the wall above as sheets instead of balls.
- Wind drives building fires: it blows in through windward openings, flames leave by the leeward ones and hot gas is pushed through doors.
- Burning wooden buildings: rooms grow to flashover, break their windows, throw flames out of them, burn through walls, floors and roofs into the next rooms and collapse; they catch from ground fires, radiation and firebrands, and throw firebrands and smoke. `PhysXBuildingFire3D`.
- WorldBurnScar3D: author an old burn (a rectangle or polygon and its age in years); the fire contract reports how long ago the ground burnt (`WorldFire.burn_age_at`).
- `PhysXBurnable3D`: wooden objects (crates, logs, debris) catch fire from a `PhysXFireSpread3D` once the heat they take in reaches the ignition dose, burn with a Flow flame, char from the ignition point with glowing alligator cracks, smoulder when rain puts them out, and throw embers that can start new fires where they land.
- `PhysXCloth3D` `burnable` (on): cloth catches fire from ground fire, hot Flow gas and burning objects, chars with a glowing edge and burns into holes until it falls apart. `flame_spread`, `burn_through_time`, `ignite()`.
- River current drags clothing: worn cloth under water loses most of its weight and is dragged by the current (any water with a flow: rivers, waves), pressing against the legs on the upstream side.
- River current drags flags and sheets: `PhysXCloth3D` under water keeps about 30% of its weight and streams with the current from the world water contract (CPU solver).
- Wading wets clothing: worn and free cloth that dips into any water (sea, lakes, rivers, pools) soaks up to a ragged tide line just above the surface, then dries; the wet band adds its weight and cling.
- `PhysXCloth3D` `weather_wetting` (on): rain soaks cloth by how it faces the rain, and it dries in the air; wet cloth is heavier, limper and darker, clings to what it touches and needs its water boiled off before it burns. `wetness`, `water_capacity`.
- `PhysXSkinnedCloth3D` `weather_wetting` (on): worn clothing soaks in rain and dries the same way; wet garments draw darker, swing less and cling to the body. `wetness`, `fabric_density`, `water_capacity`.
- The ground contract reports how much of the ground pebbles and gravel cover, from the stone fields (`WorldGround.coarse_cover_at`, `RockField3D.get_coarse_cover_at`).
- Post-fire debris flows carry boulders at their front and throw mud, in a train of surges that stop on their fan. `PhysXDebrisSurge3D`.
- Smoke haze, burnt forest and settling dust darken snow and make it melt sooner; fresh snow buries the dirt and the thaw brings it back (`SnowCover3D.impurities_enabled`).
- Waterfalls count as water for everything that touches them: bodies and clothes in a fall get wet and are pushed down by it.
- Wind lifts ash after a fire: a strong wind over the cold burnt ground of a `PhysXFireSpread3D` lifts its ash as a low grey dust that drifts downwind in gusts until the ash is gone; wet ground holds it. `blowing_ash` (on by default), `get_ash_blown()`.
- Rain washes the burn scar: a fire leaves burnt soil water-repellent for a year or two, so even light rain runs off it, and the runoff carries the ash away. `WorldFire.water_repellency_at()`, `PhysXFireSpread3D.get_water_repellency_at()`, `PhysXFireSpread3D.get_ash_washed()`; GroundSurface3D reads it (burnt litter gone, infiltration cut).
- `PhysXFireSpread3D` burns the logs and fallen branches of its `vegetation_field` as large wood: they catch from the fire under them, flame for about three minutes per centimetre of diameter, then smoulder; bark chars and glows in its cracks. `get_heavy_fuel_at()` reads what is left.
- `PhysXFireSpread3D` burns the plants over it: grass burns down to charred stubble with glowing tips in the burning band, small plants char under the flame and scorch brown above it, tree bark chars to the flame length and leaves brown up to the crown scorch height (Van Wagner 1973), in raster and path tracing, through a new `fire_state_map` global.
- `PhysXFireSpread3D.fuel_patchiness` (on) makes fuel and moisture patchy, so a burn scar has ragged edges and unburnt islands; `fuel_map` takes moisture in its green channel, and `vegetation_field` makes worn paths bare and leaf litter burn.
- Burnt trees fall later: a fire chars each stem's foot (`PhysXFireSpread3D.get_stem_char_at()`, `WorldFire.stem_char_at()`), and in a later storm `TreeWind3D` lets a charred tree snap at its foot and fall without its root plate. `get_storm_snap_count()`.
- Fire clouds: a fire's plume that rises past the condensation level caps itself with a pyrocumulus, held over the bent-over plume while it burns and drifting off after; the largest fires tower into a pyrocumulonimbus with lightning and a gusty outflow. `WorldFire.plumes()`, `WeatherMap3D.fire_clouds`, `WeatherMap3D.get_fire_cloud_for()`, `PhysXFireSpread3D.get_plume_heat()`.
- `fire_age_map` shader global: game years since each patch burnt, for plants that change in the years after a fire.
- Burning buildings and props break apart: a `PhysXBurnable3D` on a `PhysXDestructible3D` loses strength as its timber chars, so a burning wall or shed breaks into pieces that fall and keep their char. `collapse_share`; `PhysXDestructible3D.set_material_remap()`, `set_instance_shader_parameter()`, `get_render_materials()`.
- Burnt crowns lose their needles and leaves: a torched tree stands as bare black branches over a patch of grey ash, and burning twigs drop out of the crown while it burns.
- `PhysXFireSpread3D` `crown_fire` (on): trees and shrubs catch fire from the ground fire under them by Van Wagner's crown fire initiation, flare up, light crowns their flames reach and throw far more embers. Crowns come from `vegetation_field` or `add_tree()`; `foliar_moisture`.
- `VegetationField3D.get_crowns_in()`: the placed crowns over a rect, with their crown base heights.
- Burning pieces keep their flames: once a burning `PhysXDestructible3D` breaks, its `PhysXBurnable3D` moves the flames, sparks and firebrands onto the burning pieces, which smoulder where they land. `PhysXDestructible3D.get_piece_rest_center()`, `get_piece_volume()`.
- Firebrands that land on a `PhysXBurnable3D` pile up (on top faces, at the foot of walls) and heat it until it catches: a burning stand of trees upwind can set a wooden shed alight. `add_brand()`, `get_brand_pile_count()`.
- Burnt grass shows its ash: dry grass and litter burn out to white-grey ash, damp fuel leaves black char, in patches; wind thins the ash and rain darkens it, and grass stubble carries the same flecks. `PhysXFireSpread3D.grass_ash` (on by default).
- Ridge fire whirls follow the weather's terrain wind: lee-slope whirls form where the terrain wind has separated behind a crest, driven by the ridge's wind. `WorldWeather.terrain_lee_at()`.
- Fire whirls behind ridges: on a steep lee slope in a strong wind, `PhysXFireSpread3D` whirls form in the ridge's eddy and run across the slope, lighting the fuel they pass, so the fire spreads sideways along the ridge. `get_lee_whirls_spawned()`.
- Fire makes its own wind: a `PhysXFireSpread3D` draws air in toward its burning front, so grass and `PhysXCloth3D` nearby lean into it and fronts heading toward each other pull together. `fire_wind` (on by default), `get_fire_wind_at()`, `WorldFire.wind_at()`, shader globals `fire_wind_map` and `fire_wind_rect`.
- `PhysXBurnable3D` throws firebrands while it burns (`embers`): lofted by its own plume, carried by the wind and able to start spot fires on the dry ground fuel of a `PhysXFireSpread3D`. `get_firebrand_count()`, `get_spot_fire_count()`.
- Smoke haze: fires' smoke drifts and spreads on the wind as a smoke layer over the weather map; under it the air hazes, the day stays cooler, and the sun dims and turns orange, then red. `WeatherMap3D.smoke_haze`, `WeatherMap3D.get_smoke_optical_depth_at()`, `WorldFire.smoke_sources()`, `PhysXFireSpread3D.get_smoke_rate()`.
- Smouldering ground fire: a passing fire lights the duff under it where it is dry enough, and it burns on for hours of game time with no flame, creeping a few centimetres an hour, glowing dull red in spots under a pale, low-lying smoke. Heavy rain or water puts it out; light rain does not; under unburnt grass it can flame again when the wind picks up. `PhysXFireSpread3D.smouldering`, `duff_depth`, `duff_moisture`, `duff_mineral`.
- Fire-killed trees stand as snags: a fire kills a tree by how much of its crown it scorched against its bark, and over the game years the dead tree's limbs and roots rot, so storms strip it and it falls at its butt, leaving a stump. `WorldFire.crown_scorch_at()`, `TreeWind3D.get_snag_count()`.
- `PhysXFireSpread3D.get_burn_age_at()`: how long ago each patch burnt, in the weather's game years (`WorldFire.burn_age_at()`).
- `PhysXFireSpread3D` `spotting` (on): burning grass, litter and logs throw glowing firebrands that the plume lofts and the wind carries; where one lands on dry unburnt fuel it starts a spot fire ahead of the front. `spotting_scale`, `get_firebrand_count()`, `get_spot_fire_count()`.
- `PhysXFireSpread3D`: fire that spreads over grass and leaf litter at Rothermel's rate (faster downwind and uphill, stopped by wet fuel), chars the ground, glows along the front and drives NVIDIA Flow flames and smoke; hot gas from another Flow (a campfire) can set it alight.
- Water on fire makes steam: a white cloud billows up where water lands on burning or glowing ground or on a burning prop, and along a shore where a fire burns at the water's edge. `PhysXFireSpread3D.get_steam_mass()`.
- A tree that snaps at a fire-charred foot leaves its stump: bark cut 0.3 to 0.9 m up with a short charred break on top, solid to bump into, and the trunk folds over the stump's edge.
- Water puts fires out: `PhysXParticleFluid3D` water lying on a `PhysXFireSpread3D` grid soaks the grass and litter under it, putting out burning cells and stopping the front at wet ground; water on a `PhysXBurnable3D` damps and puts out its flames and drowns the embers on it. `PhysXFireSpread3D.get_doused_cells()`.
- `PhysXFireSpread3D.use_weather_moisture` (on): fuel moisture follows the active `WeatherMap3D`, drying or damping towards the air's equilibrium moisture over `moisture_timelag`, and rain wets the fuel at once, slows the front and puts burning ground out; `get_moisture_at()` reads it.
- Fire whirls: a strong flank of a `PhysXFireSpread3D` running along the wind can spin up a whirl of flame some three flame lengths tall that wanders downwind and lofts firebrands higher, most often when the wind is near the fire's own updraft speed. `fire_whirls` (on by default), `get_whirl_count()`, `get_whirls_spawned()`.
- Rivers over their banks, lakes and any other water soak the ground they cover, and still floodwater leaves its silt and ash behind as fresh mud (`GroundSurface3D.flood_silt`).
- Snow contract: `WorldSnow.avalanche_pressure_at` and `avalanche_peak_pressure_at`.
- PhysXFlow3D `diffuse_transmission` (on by default): in raster, bright gas lets the scene behind it through, blurred, by multiple scattering (two-stream transmittance beyond the direct beam), as under the path tracer.
- `PhysXFlow3D.fire_light`: a burning Flow emitter lights its surroundings with a soft-shadowed light that flickers at the flame's puffing frequency (raster and path traced; under the path tracer it stands in for the flame's glow as a light source, so the ground is lit without noise). `fire_light_energy` scales it.
- `PhysXFlow3D.embers`: glowing blackbody embers rise from a fire as streaks along their flight, `ember_rate` per second.
- PhysXFlow3D `ground_color` (white by default): the colour of the ground under the gas for the raster light scattering pass, scaled by `ground_albedo`. The light the ground sends up into a cloud's base takes it, as path-traced bounces take the ground's own colour.
- PhysXGroundDust3D: tyre dust near the camera simulated in Flow. Every sliding or spinning wheel feeds it; the dust trails, rolls in the car's wake, is pushed by the ground wind, flows round the car body, rests on the ruts and shades the ground by its density. Farther dust stays with GroundDust3D.
- GroundSurface3D `get_height`, so a PhysXFlow3D terrain floor can follow the deformed sand.
- `PhysXFlow3D.ground_albedo`: the sunlit ground under Flow gas lights its underside in raster, as path tracing's ground bounces do; snow powder clouds use 0.8.
- NVIDIA Flow gas now pushes what is in it: `PhysXFlow3D.push_bodies` (on) blows dynamic bodies such as debris and Blast pieces with drag from the gas velocity, `PhysXCloth3D.flow` lets a flag or tarp be blown by a Flow gas and stir it back, and `PhysXFlow3D.sample_velocity()` reads the gas velocity.
- PhysXFlow3D `scattering_albedo` (default 0.9): how much light the gas keeps at each scatter, in both the path tracer and the raster renderer, so very white media such as snow powder (about 0.99) stay bright inside instead of turning grey.
- The raster renderer adds the light of scattering orders past its three multiple-scattering octaves for gas whiter than the 0.9 default, so it brightens with `scattering_albedo` as the path tracer does.
- PhysXFlow3D `terrain_floor` (on by default): the ground under the gas is a solid, laid as overlapping tiles tilted to the slope, so smoke and dust lie on and run down terrain instead of sinking into it. Heights come from `terrain_path` or a downward ray onto static bodies.
- PhysXFlow3D `smoke_buoyancy` (Flow's buoyancy per smoke): below 0 the smoke is heavier than air, for dust and cold fog.
- MPM fluid makes spray, foam and air bubbles (Ihmsen et al. 2012 diffuse particles; bubble drag and foam surface hold from Wretborn et al. 2022). On by default through `foam_enabled`.
- Cloud sitting on wooded ground drips from the trees: leaves catch fog droplets into the canopy, which drips onto the ground and wets it (`WeatherMap3D.fog_drip`, `WorldWeather.fog_water_at`, `fog_drip_at`).
- Hot air above fires bends light: the background shimmers through the plume, from the simulated temperature, in raster and path tracing (`PhysXFlow3D.heat_shimmer`).
- Heavy bodies and vehicles break through lake ice too thin for their weight (white and thawing ice give first); the hole freezes over again.
- Feet, wheels and other moving bodies kick up the fallen leaves they pass through.
- Fallen leaves float and drift on ponds and rivers, lie on snow, get buried by fresh snow and reappear when it melts (`LeafFall3D.leeway`).
- Snow drifts into the lee of rocks, walls, buildings and vehicles and blows off their tops (`SnowCover3D.drift_obstacles`); blown sand drops behind them (`GroundSurface3D.obstacle_lee`).
- Boulders and vehicles block the wind (`RockField3D.wind_obstacles`, `PhysXVehicle3D.wind_obstacle`); any node in the `weather_shelter` group can list its own boxes with `get_wind_obstacles(rect)`.
- Weather contract: `WorldWeather.obstacle_height_at` and `obstacle_lee_at`.
- Feet and tyres leaving mud print it on the firm ground beyond, thinner with each step, and water washes it off (`WorldGround.track_mud`, `WeatherMap3D.get_body_mud`).
- Shader built-in `RAY_FOOTPRINT` (fragment): the width of the path tracer's ray cone where it meets the surface, in world units; 0 in raster. Rivers use it to filter ripples finer than a pixel into roughness, as raster does.
- Rain and snow wash smoke haze and dust out of the air (`WeatherMap3D.smoke_washout`, `PhysXFlow3D.rain_washout`).
- `RainFall3D`: falling rain round the camera from the weather map, streaks slanting in the wind, splashes, rain haze, and drips from leaves and eaves that keep falling after the rain. `max_drops`, `splashes_enabled`, `drips_enabled`, `haze_enabled`, `shelter_enabled`.
- Raindrop rings on the sea, lakes, pools, rivers, live water and the ground's puddles, raster and path traced; heavy rain dulls reflections (water shader uniform `rain_rings`).
- `WeatherMap3D` rain on leaves: the canopy holds rain and drips after it stops (`canopy_water_enabled`, `canopy_storage`); rain and snow split by the air's temperature at each height (`get_rain_share_at`, `get_rainfall_at`, `get_snowfall_at`).
- `BaseMaterial3D` `wetness_canopy`: leaves stay wet while the canopy holds water, with beads on their upper faces; on for trees and falling leaves, and ground plants.
- `WeatherRunoff3D`: rain runs off the land over kilometres; ground with runoff over it stays wet.
- `PhysXRiver3D` `rain_response` (on): rivers rise and run faster with the runoff; lakes with `level_from_flows` rise with it.
- Two-layer refraction in Forward+ (`rendering/transparency/refraction_second_layer`, on): water and glass that read the screen texture (Transmission, refraction) now show the refracting surface behind them, such as the pool under a falling stream or a second pane of glass, instead of only the opaque scene. Depth peeling, one extra layer; only frames with such a surface in view pay.
- Shrub and tree leaves near the sea brown one by one with the salt the spray leaves on them, as grass does (`weather_spray_map`).
- Sea salt melts shore snow and lake ice below freezing, as much as its brine can hold, and meltwater carries it away (`SnowCover3D.salt_melt`).
- `PhysXSeaCaveWater3D`: the sea inside sea caves, from `CaveNetwork3D`'s surge (level, width and current along the passage) with the river's surface, from the arch in. Short waves come in at the mouth and reflect off the walls and the back of the cave (Water Surface Wavelets, Jeschke et al. 2018), as real geometry; steep faces break white. `CaveNetwork3D.sea_water` (on) makes one.
- `PhysXWaterSurface3D` water clipping: nodes in the `water_clippers` group give capsules where the sea cuts itself out and cross-fades to another surface, in raster and the path tracer. `CaveNetwork3D.get_water_clip_capsules()` cuts the sea along sea-cave passages; `get_sea_cave_water()` gains `along`, `covered_from` and `wave_rms`.
- The sea surges into sea caves: waves run up the passage, growing as it narrows, with currents in and out, and storm swells drive air up blowholes (`CaveNetwork3D.sea_surge`, `get_sea_cave_water`, `get_blowhole_spout`, signal `blowhole_spout`).
- Sea spray from breaking waves wets the shore downwind and leaves salt that rain washes off; cliff faces catch the spray, and salted grass browns at the tips (`WeatherMap3D.sea_spray`, `WorldWeather.sea_spray_at`, `salt_at`, `WorldWater.breaking_at`).
- Lying snow lays grass, crops and plants down under its weight and buries short grass; soft stems give first.
- The weather contract also answers day of year, season, cloud cover, water and surface temperature, ground height and time scale; ground, snow, vegetation and water now read the weather only through it.
- Terrain generator: coastal dunes. The beaches feed wind-blown sand inland on a fine grid; marram builds foredunes along the plant line, and blowouts and parabolic dunes open where the cover fails (`dunes_enabled`; `get_dune_height()`, `get_dune_stability()`).
- Terrain material: scree shows a gravel and fines matrix between its stones up close (`rock_detail_enabled`).
- Sea cliffs grow a patchy white salt crust where the spray's salt dries on rock and scree, gone while the stone is wet (TerrainMaterial3D `salt_bloom`).
- Terrain generator: desert sand seas. Transverse ridges, barchans, linear and star dunes grow over `sand_sea_rect` from the wind regime and the sand cover (`sand_seas_enabled`, `sand_sea_kind`, `sand_sea_depth`, `sand_sea_wind_angle`, `sand_sea_scale`; `get_sand_sea_height()`).
- Avalanches break trees: `TreeWind3D.avalanche_enabled` reads `WorldSnow.avalanche_peak_pressure_at`; crowns snap from about 3 kPa, stems by diameter (10-20 kPa at 30-50 cm), falling downslope. Felled trees cut their leaf area out of the weather map's canopy.
- Bark beetle kill: `TreeGenerator.beetle_years` grows a conifer from green attack (resin beads, boring dust) through red needles to a grey snag shedding its bark, then a broken top; mesh meta `tree_beetle_years`. Stand `STAND_BEETLE_SPRUCE` with grey snag spots, a red front at their edges and living spruce between, sized by `beetle_outbreak`.
- `TreeGenerator.get_living_meshes()`: a species' meshes without its fire band variants.
- Trees: beech and birch boles carry dark branch-scar chevrons below their shed limbs, a callus knob over the scar and two arms fading down round the stem, longer and flatter the older the scar (`bark_chevrons`).
- Cork oak: `TreeGenerator.PRESET_CORK_OAK`, an evergreen oak whose short bole divides into a few thick spreading limbs under a broad crown, with small toothed leaves grey below and deep, spongy grey-buff cork bark.
- Leader split for decurrent crowns: the stone pine and cork oak leaders stop at a set height and a few limbs take over, clear of side limbs until near the crown.
- Cork harvest: `TreeGenerator.cork_stripped_years` strips the cork oak's bole and limb bases, bright orange when fresh, red-brown within weeks, near black within the year, then new cork growing back, with a step up to the virgin cork above. By default each tree picks a stage of the nine-year cycle.
- Date palm: `TreeGenerator` preset `PRESET_DATE_PALM` with a trunk of cut leaf bases in their diamond lattice, arching feather fronds with V-set pinnae and basal spines, a dead-frond skirt and offshoots on wild palms, flowers and hanging date bunches by season; stand `STAND_DATE_OASIS` (tended rows, wild clumps, olives beneath).
- Fire band variants: placed tree species carry one variant per fire band with mesh meta `tree_fire_years` and `tree_fire_band`, which `VegetationField3D` picks by burn age. `TreeGenerator.fire_variants`.
- Desert shrubs: `TreeGenerator.PRESET_CALLIGONUM`, `PRESET_WHITE_BROOM` and `PRESET_SALTBUSH`, taken by `make_shrub_species` in every shrub form, for sand seas and their interdune flats.
- Calligonum grows leafless jointed green twiglets and red bristly fruit in spring that dry to buff; white broom hangs silvery switches and flowers white from January to March; saltbush is a dense, matte silver-grey bush.
- Shrubs carry an extra first level of detail a few metres out, so the full meshes cost a third to a half less in the middle distance.
- Calligonum flowers white from February to April; saltbush carries pale fruiting panicles above its leaves from late summer into winter.
- Dwarf fan palm: `TreeGenerator.PRESET_DWARF_FAN_PALM`, a clump of short shaggy, fibrous trunks or stemless crowns with plicate fan leaves on spiny green petioles and a skirt of dead leaves; spring flowers among the leaf bases and dates on female plants. In the five `make_shrub_species` forms.
- Trees a fire killed outright redden over the first months and drop their whole crown over a year or two; the same mortality rule (`VegetationFire::tree_killed`) drives the leaf shader and `TreeWind3D`'s standing snags.
- Trees regrow after fire: `TreeGenerator.fire_years` gives a charred snag with its species' response, epicormic shoots (cork oak), a basal clump (holm oak and most broadleaves) or seedlings on the ash bed (maritime pine, rockrose). `get_fire_response()`.
- Trees: wind-flagged trees with limbs only on the lee side and krummholz mats at the tree line (`wind_exposure`, `krummholz`; flagged and krummholz forms in the subalpine stand).
- Trees: trees on banks with roots running down the slope and exposed by erosion (`ground_slope`, `bank_erosion`).
- Gorse and broom: `TreeGenerator.PRESET_GORSE` and `PRESET_BROOM`, with gorse spines and pea flowers and pods as geometry, green twigs, and flowering seasons (`TreeGenerator.get_bloom`, `get_leaf_season` "flowering"). `TreeGenerator.make_shrub_species` returns a placeable species in young, mature, old, thicket or wind-pruned cushion form.
- Hedge shrubs: `TreeGenerator.PRESET_BLACKTHORN`, `PRESET_FIELD_MAPLE` and `PRESET_DOG_ROSE`, and `make_shrub_species` takes them with hawthorn and hazel.
- Cut hedges: `TreeGenerator.SHRUB_HEDGE` grows a two-metre segment of flailed field hedge, A-shaped or boxed, leafy to the ground, for laying end to end along field edges.
- Hedge seasons: hawthorn white in May with haws in autumn, blackthorn white on bare twigs in March and April with sloes, dog rose pink in June with scarlet hips.
- Holm oak: `TreeGenerator.PRESET_HOLM_OAK`, an evergreen oak with a short bole under a dense, dark, rounded dome, small leaves grey below and dark grey cracked bark.
- Ice storms load trees: a new weather contract reports glaze (clear ice from freezing rain), and wind-rigged trees carry its weight, bow and break under it, and stand up again after the thaw (`TreeWind3D.glaze_load_enabled`).
- Freezing rain: a warm layer aloft (`WeatherMap3D.warm_nose_temperature`) turns rain over sub-zero ground into glaze, accreted by Jones' ice model and melted in a thaw (`get_glaze_at`).
- Clear ice on surfaces glazed by freezing rain, raster and path traced (`BaseMaterial3D.glaze`, on for trees).
- Glazed trees as geometry: a clear ice coat round twigs and limbs and icicles under them, seen alike by raster and the path tracer (`TreeGenerator.glaze_mm`).
- Near trees in a vegetation field grow the weather's glaze as ice geometry, in bands, and swap as it builds or melts.
- After an ice storm: broken tops, stripped crowns and birch bent over in arches, by species, and a northern hardwood stand after one (`TreeGenerator.ice_storm_years`, `STAND_ICE_STORM`).
- Trees: deadwood meshes expose `tree_deadwood_features` (peel edges and drying checks, 8 floats each) for placing growth along them.
- Wild olive: `TreeGenerator.PRESET_WILD_OLIVE`, a gnarled small tree of crooked stems under a dense, pale silver grey-green crown, narrow leaves silvery below.
- Maritime pine: `TreeGenerator.PRESET_MARITIME_PINE`, a tall pine with a long clear bole, a dense irregular rounded crown, long stout needles and thick purplish plated bark.
- Carob: `TreeGenerator.PRESET_CAROB`, an evergreen with a short trunk under a broad dense dome of glossy paired leaflets.
- Needle cast after fire: needles and leaves a fire killed brown fall over the following year, most in the first months, read from the new `fire_age_map`.
- Trees: roots draped over a generated boulder beside the stem (`root_stone`).
- Trees: bank forms with slope variants for stream banks and gorge sides, in the riparian and beech stands.
- Mediterranean scrub shrubs: `TreeGenerator.PRESET_GUM_ROCKROSE` (white blotched flowers, capsules, summer leaf fold), `PRESET_KERMES_OAK` (spiny-toothed leaves, acorns in spiny cups) and `PRESET_LENTISK` (paripinnate leaves, red to black drupes on female plants), in the five `make_shrub_species` forms.
- Stone pine parkland: `TreeGenerator.STAND_STONE_PINE`, open-grown umbrella pines about 11 m apart with saplings, snags and logs.
- Stone pine: `TreeGenerator.PRESET_STONE_PINE`, the umbrella pine. A dome when young, then a flat crown as wide as the tree is tall on a clear bole, with long needles in tufts, plated red-brown bark and cones of three ages on top of the crown.
- Storms break and throw rigged trees: `TreeWind3D` checks each limb's wind moment against its wood (species MOR, knots) and each tree's against its root anchorage; broken limbs and thrown trees (with their root plate) fall as hinged PhysX bodies under the wind, and on landing become Blast destructibles that snap where they hit and settle under their own weight, a thrown tree lying propped on its plate standing on edge. `TreeWind3D.storm_*`, `TreeGenerator.storm_kit`, signal `storm_damage` with the root pit.
- Vegetation: alpine and scree plants above the treeline: moss campion cushions, purple saxifrage, mountain avens, curved sedge, dwarf willow and alpine toadflax, in fellfield, grassland, snowbed and scree sets above the map's own treeline (growing-season temperature, `PlantSpecies.RULE_SEASON_TEMPERATURE`) and sorted by curvature, sun and talus (`PlantGenerator.make_alpine`).
- Vegetation: bog and moor plants as real geometry: sphagnum hummocks, cotton grass with soft cotton heads, bog asphodel and sundew, sorted into hummocks and hollows on wet, level ground (`PlantGenerator.make_bog()` for blanket bog and valley mire).
- Vegetation: cereal crops on `GrassField3D` (`crop`: wheat, barley, oats, rye). Each tiller is real geometry (stem, four leaves, the ear with awns, or the open oat panicle) in drill rows (`row_spacing`, `drill_angle`), one to three tillers to a plant, swaying in the same wind as the grass. `crop_stage` (BBCH) sets the look: leafy rows, stem elongation, heading, ears and straw ripening from green to gold with the leaves dying from the bottom, nodding barley, and stubble after harvest.
- Vegetation: crop fields (`GrassField3D.fields`): polygons each with its own drill angle, fixed stage or sowing calendar (`sown_day`, `harvest_day` with a season source; `crop_calendar_stage`), tramlines (paired unsown wheel tracks) and a headland drilled round the edge. The ground under them shows the drilled soil and darker wheelings, and past the tillers the crop's colour and cover at its stage (`crop_canopy_look`), so fields read as a patchwork to the horizon.
- Vegetation: dune plants follow the terrain generator's coastal dunes, embryo and mobile dune sets on moving sand and fixed dune sets where marram holds it (`PlantSpecies.dune_range`, `RULE_DUNE`).
- Vegetation: dune plants as real geometry: marram, lyme grass and sea holly in embryo, mobile and fixed dune sets by distance to the water (`PlantGenerator.make_dunes()`). Placed plants now shelter blowing sand and trap it when their field is in a ground surface's `wind_shelters` (`VegetationField3D.sample_lateral_cover()`, `PlantSpecies.wind_frontal_area`).
- Vegetation: plants past their range can be drawn as real volume instead of ground colour, a porous voxel shell of their leaf cover out to 150 m (`VegetationField3D.far_volume`, on by default; `far_volume_range`, `far_volume_cell`).
- Vegetation: Atlantic heath: bell heather, cross-leaved heath and crowberry as real-needle dwarf shrubs, in dry, wet and maritime heath sets placed by rainfall, winter cold, wetness, shade and coast exposure (`PlantGenerator.make_heath`).
- Vegetation: ground mist as a real gas in the near field, pooling in hollows, parting round walkers and burning off as the sun climbs (`VegetationMist3D`, needs Flow).
- Vegetation: pollen puffs when bodies brush grasses and other wind-pollinated plants in flower (`VegetationPollen3D`, needs Flow; `PlantGenerator.get_pollen_release`).
- Vegetation: salt marsh and shingle plants: glasswort, cord-grass, sea purslane, sea aster, sea lavender, sea kale, sea campion and yellow horned-poppy, zoned up the tidal frame in pioneer, mid and high marsh sets on sheltered, level coasts and a shingle set on the backshore (`PlantGenerator.make_saltmarsh`; `PlantSpecies.RULE_TIDE_HEIGHT`, `RULE_COAST_EXPOSURE`, `RULE_BEACH` from the terrain generator's sea).
- Vegetation: Mediterranean scrub: rosemary, French lavender, thyme and sage-leaved rockrose as real-leaf dwarf shrubs, in garrigue and maquis sets placed by winter cold, rainfall, aridity and soil depth, with the rockrose's summer drought; `PlantGenerator.apply_scrub_rules` places other scrub shrubs in the same sets (`PlantGenerator.make_scrub`).
- Vegetation: waterside and wet-stone plants as real geometry: marsh marigold, meadowsweet and butterbur placed by distance to water (`PlantGenerator.make_banks()` for streams, lakes and waterfall spray), aquatic moss trailing downstream on river stones and liverworts on wet tops (`PlantSpecies.stone_top_water`, `follow_flow`).
- Vegetation: heath and scrub sets now include the woody shrubs: gorse and broom on dry heath, wind-clipped gorse cushions on cliff-top heath, lentisk, kermes oak, gum rockrose and dwarf fan palm in the maquis, kermes oak cushions, young fan palms and young gum rockrose in the garrigue, each in clumps under the set's rules (`PlantGenerator.make_heath`, `make_scrub`, `shrubs`).
- Vegetation: worn paths: give `VegetationField3D` and `GrassField3D` a list of `paths` (centre line, width, walkers a year) and plants thin out and grow shorter by how well their growth form resists trampling, leaving bare trodden soil in the middle and tough rosettes and grasses at the edges (`PlantSpecies.trample_resistance`, `GrassField3D.trample_resistance`).
- Characters print the ground, snow, sand and mud with their feet, step by step, not with their whole capsule; grass, plants and water still feel the body (`WorldContracts.describe_body` walker, meta `world_contact_feet`).
- A river's current lays the grass and plants under it downstream, flat in a fast stream, from the water contract's surface and flow.
- Fire melts the snow under it, whatever the air temperature (`WorldFire`).
- Plants, hair, falling leaves, ash and embers, smoke and rock dust lean into or drift toward a nearby fire's indraft.
- Tyres lose grip on lying snow (more on powder and slush, near ice on a hard crust) and on bare lake ice; chains and lugs win it back.
- `PhysXWaterSurface3D.foam_shade` (0.8): whitecaps and shore foam shade the bed under them in raster through the caustics map (bubbles send most of the sun back up), as the path tracer already did from the foam itself.
- `WorldWater.wave(position, direction, height, period, width)`: an impulse wave in metres and seconds from a landslide, avalanche, calving or rockfall entering the water. `PhysXWaterSurface3D.submit_wave` seeds it in the ripple solver as one crest and trough with its long-wave velocity, so it runs one way at sqrt(g h), runs up the shores and reflects; water without a solver takes a splash of the crest's height.
- `OasisSprings3D`: a still pool at each desert spring (`springs`, x, level, z and discharge in L/s, or `spring_source` with `get_springs()`), sized by its water balance (area = discharge / (evaporation + seepage), evaporation from the climate by Hargreaves or set) with a noise outline unique to each spring, and sand boils at its vents whose floors heave with the flow while the surface above lifts and sheds rings.
- Rivers carry a load entering by one bank as a plume along that bank, spreading across by turbulent mixing over tens of channel widths, instead of mixing it at once through the whole channel.
- Rivers drop silt and ash where the water slackens (by the banks, in pools); `PhysXRiver3D.get_sediment_deposit_at()` and `WorldWater.sediment_deposit_at()` give what has settled, in kg/m².
- `WorldWater.add_sediment_mass(position, mineral_kg, ash_kg)`: a load dropped into water at once (a debris flow's or landslide's fines), mixed through the river section or lake it lands in and capped at hyperconcentrated flow (1000 kg/m³). Debris-flow dumps through `add_sediment` were held as a rate for two seconds, doubling their mass, and a second dump into the same river section on a later frame replaced the first.
- Rivers and lakes carry suspended sediment from `WorldWater.add_sediment` (silt and clay, ash and char): rivers move it downstream at their speed, lakes mix it through their volume and let it settle (silt in about half a day, ash in about two). Silt browns and ash greys the water alike in raster and path tracing; raster turbid water now adds multiple scattering so it reads opaque and tan like the path-traced water.
- Cold air pools: on clear calm nights valleys and hollows fill with colder air, so frost and fog form there first while slopes above stay milder (WeatherMap3D `cold_pools`).
- WeatherRunoff3D starts post-fire debris flows: burnt steep basins in intense rain (USGS M1 likelihood, Gartner volume) emit `debris_flow(event)` on the runoff and on `WorldGround`, with the outlet, volume, channel path, bankfull widths and burn severity. `debris_flows` (on by default), `debris_flow_threshold`.
- Rime: ground standing in freezing cloud grows white rime on the windward side of plants, rocks and cliffs, thicker the longer it lasts, and sheds it in a thaw (WeatherMap3D `rime`).
- WeatherRunoff3D answers the runoff contract (`WorldGround.add_runoff_load`): loose silt and ash put on the land move down the drainage with the water and enter rivers and lakes through `WorldWater.add_sediment`.
- Bodies coming out of water, wet mud or puddles leave wet footprints and tyre tracks that fade along the way, drip where they stand, and dry with the weather (`WeatherMap3D.wet_tracks`, `get_body_water`).
- Avalanche paths keep the forest young: where a dense avalanche breaks trunks the stand starts again, so tracks fill with pioneers (SnowAvalanche3D `stand_damage`).
- A beaver dam node: when it fails, its drained pond becomes a beaver meadow that plants and trees grow into (`WorldBeaverDam3D`).
- Ground standing at the low cloud's base fills with hill fog that wind and sun do not clear, and lightning starts at the local cloud base (`WorldWeather.cloud_base_at`).
- Smoke and dust take the colour of the ground under them in the light it bounces up: terrain layers, wet ground and snow (`WorldGround.albedo_at`, `WorldSnow.albedo_at`, PhysXFlow3D `ground_from_world`, on by default).
- The air follows the season and the time of day: coldest near dawn, warmest in the afternoon, humid at night (`air_follows_climate`, `air_daily_cycle`, `daily_temperature_range`), and cools with height.
- The sun dries wet ground faster than shade or night (`sun_drying`).
- Clear calm nights bring dew, and hoarfrost on terrain, grass, plants and rocks below freezing; the morning sun melts it (`dew_and_frost`).
- Radiation mist comes sooner and thicker over wet ground, and steam fog rises off lakes and the sea when the air is much colder than the water (`WeatherMap3D.get_water_temperature`).
- Fire dries the ground under it, and fuel lying on wet or dewy ground burns slower (`WorldFire`).
- Lightning strikes tall things first and can start fires in dry fuel (`lightning_ignition`).
- Tyres lose grip on wet, flooded and icy ground, and aquaplane at speed.
- Every moving body bends grass, plants and branches, presses ground and snow and ripples water (`physics/3d/world_contact/auto_join`).
- World contracts: weather, water and body contacts each behind one interface (`WorldContracts`), with script stand-ins for tests.
- Weather rain follows the terrain climate: more on windward slopes, a rain shadow behind ridges, and rain or snow by each spot's own height, so summits snow while valleys rain (WeatherMap3D `orographic_rain`).
- Tyres take their grip on snow from the snow itself where it keeps one: packed roads and snow polished to ice by traffic (`WorldSnow.grip_at`).
- Drained beaver ponds are a stand disturbance, so meadows can grow where a dam failed (`WorldStand.DISTURBANCE_BEAVER`).
- Deer browsing pressure over the stand, with how high the animals reach, so plants and young trees can show browsing (`WorldStand.browse_at`, `browse_reach_at`).
- A stand-age contract gives the years since the last stand-replacing fire, windthrow or beetle kill at any point, for forests that age (`WorldContracts.get_stand`, `WorldStand.stand_age_at`).
- Game trails are published once for every system to read along their tread, and boar rooting is a field-layer disturbance (`WorldStand.set_trails`, `trail_at`, `rooting_age_at`).
- Lightning that strikes a tree crown is remembered by the stand, so forests can show the struck tree's scar for years after (`WorldStand.strike_age_at`, `WeatherLightning3D.record_tree_strikes`).

### Changed
- Destructible pieces are drawn as instances of per-chunk meshes built once per asset and shared, instead of a merged mesh rebuilt on every spawn and split: no more frame stall when a large asset such as a tree spawns or breaks.
- `PhysXCloth3D`: wind gusts vary across the cloth so it ripples and billows instead of tilting as a plane; cloth no longer falls through thin colliders such as ropes and rails; new `move_pins()` hangs cloth from pegs set closer than it is wide, so it falls in swags.
- Wet prints and drips read their contact wetness with a Catmull-Rom filter in raster and path tracing, so small prints keep a rounded shape instead of square texels.
- PhysXDebrisSurge3D finds the scene's GroundDebrisFlow3D by itself and its lead surge rides the mud body's front; later surges run behind it.
- Flow's default `heat_ramp` is a blackbody: flames have a bright core and sharp tongues, and cooler gas reads as smoke instead of an orange glow.
- The path tracer honours a light's `light_volumetric_fog_energy` when it lights participating media.
- PhysXFlow3D raster smoke lighting is on by default: `light_scattering`, `ambient_scattering`, `sun_scattering`, `cast_shadows` and `scattering_temporal` now default to true.
- PhysXParticleFluid3D (MPM): `mpm_auto_colliders` is on by default and takes static bodies and every shape of a body, so a basin built from boxes holds the fluid without listing it. Scenes that relied on only the bodies in `mpm_colliders` (for example particles meant to fall through a ground body and be handed to a height field) should turn `mpm_auto_colliders` off.
- MPM fluid spray is drawn as clear water drops; foam and bubbles stay white.
- PhysXParticleFluid3D's default liquid is clear water: transmission with refraction (n 1.33), Fresnel reflection and depth tint, instead of a translucent blue tint.
- MPM fluid surface is smooth: a wider surface kernel (three particle spacings) and normals continuous across grid cells, so it no longer shades as facets.
- PhysXParticleFluid3D defaults to `render_mode` Isosurface (a real mesh that casts shadows and shows in reflections and path tracing) with `foam_enabled` on.
- `GroundDust3D` and `CaveNetwork3D` follow the current camera when `follow_target` is empty, as the weather, the ground and the other world systems do. A cave network whose meshes were built with `build_meshes()` keeps them and does not stream.
- PhysXGroundGrains3D: each thrown speck keeps at least about 1.3 pixels across, so the spray arc reads from several metres away.
- PhysXHair3D.cards_enabled is on by default: far hair draws as thick strands per clump in raster.
- Path tracing: transmissive surfaces pick reflection or transmission by the Fresnel at the view angle instead of the head-on reflectance, so water and glass seen at grazing angles show their sky reflection without the bright speckle (about a third of the noise at the same sample count).
- PhysX: static bodies entering a space go into the scene together before the next step or query, through a pruning structure for large batches, so streaming in a region of static bodies costs less in its first frame. Adds `docs/bench/physx_openworld`.
- PhysX: bodies with the same friction and bounce share one material instead of each making its own, so streaming a region no longer costs a step that grows with the world (5,000 statics: 3.5 to 8 ms less), and large worlds stay under PhysX's 65,535-material limit.
- PhysX: a streamed region's static bodies enter the scene over a few steps (`physics/physx_3d/streaming/statics_per_step`, 1024), those near moving bodies and those a query reaches first, so nothing falls through or is missed; static removals go out in one batch. The first-step hitch of a region drops by up to a third with up to 10,000 statics loaded.
- Terrain features are on by default: `dunes_enabled`, `glacial_enabled`, `glacial_converged`, `tile_erosion_enabled`, `strata_enabled`, `guide_preview`, `ice_worn_detail`, `deposition` 0.5, `moraine_age` 2000, `scree_age` 10000, `meander_age` 3000, `outwash_age` 10000 (TerrainGenerator3D); `cliff_relief` 0.6 m (Landscape3D); `rock_detail_enabled`, `cliff_self_shadow`, `far_blend_enabled`, `far_start_from_vegetation` (TerrainMaterial3D). Turn them off where a project needs a faster generate.
- Terrain material: sand the generator laid (beaches, dunes) holds on slopes up to the cliff slope instead of turning to soil past 40 degrees.
- Terrain material: scree stones stand out of the gravel bed in parallax, with their own sun shadows under the raster and the path tracer (`rock_detail_enabled`).
- Terrain material: cliff faces break into irregular blocks with long bedding cracks and broken cross joints instead of a regular panel grid (`rock_detail_enabled`).
- Terrain material: thin soil on talus shows as grey debris, and the layer blend widens with distance so far slopes do not shimmer.
- Terrain generator: talus cones stay smooth, with no erosion gullies or ledges cut into them.
- Trees build faster: bark and moss textures are made once and shared by every tree generator, so forest-grown trees build about a third faster with identical results.
- Trees: smooth bark (beech) shows cross-stem creases, lenticel striations and a fine grain instead of soft blotches.
- Far tree meshes leave out the displaced bark relief (drawn by the near mesh) and the centimetre fruit; far date palm pinnae are two triangles. A wild date palm clump far mesh is about half the triangles.
- Trees: birch lenticels vary in length, thickness and spacing and gather in bands, instead of one dash per grid cell.
- Trees: far meshes of every broadleaf start at the lighter leaf level, with full leaves only near (`far_lod1`, on).
- Trees and shrubs: far meshes leave out leaf twigs under a millimetre, which only the near mesh draws (a mature lentisk's far bark 929k to 233k triangles).
- Gorse gets a near mesh like the other shrubs; its far mesh starts at the lighter spine, flower and pod levels (2.5M to 1.2M triangles mature).
- Trees grow about 15 % faster with identical meshes: leaf LODs, skin padding and needles fill their arrays in one pass, and the crown fire heights use selection instead of sorting every leaf vertex.
- Trees: krummholz mats grow as low domed cushions on many layered stems, their limbs under a skin of short needled shoots, instead of a flat table on one stem.
- Trees: the tree line follows the growing season's mean temperature (6.4 C), matching the alpine plants; flagged spruce sit just below it and krummholz mats just above.
- Trees: drying checks on logs are real splits, the bark's edge where it peels is a step of its real thickness, and moss margins are ragged and thin.
- Trees: full-leaf near meshes (`near_leaf_range` 60 m) and full-needle near meshes (`near_needle_range` 30 m) are on by default.
- Cork oak: a denser, darker crown on four thick limbs clad in cork, and virgin cork as thick ridges broken into blocks by wide, deep, dark fissures; the bole sweeps into its four limbs as one surface, its bark running on unbroken.
- Gorse and broom flowers and pods thin out with distance, as leaves do, with their colour kept: a mature gorse in summer draws about 70k crown-part triangles far off instead of 1.7M.
- Stone pine: the leader splits at about 5 m into three limbs that divide again, under a darker, denser cushion crown; stouter bole, long offset grey-brown bark plates with red-brown fissures (`BARK_PINEA`), and full-size cones set behind the needle tufts.
- Vegetation: the far colour that replaces plants past their range is matched live to the plants on screen, so the ground no longer lightens into a ring where the cover plants end (`VegetationField3D.far_match_view`, on by default).
- Vegetation: floor plants keep clear of a stone a tree's roots grow over (mesh meta `tree_root_stone`).
- Vegetation: fallen leaves and twigs no longer land on open ground far from any crowns (the litter rule's fade ran below zero litter).
- Ground mist sets its emitters only when a cell's place, density or wind changes, instead of seven property writes per cell every frame; the mist is unchanged.
- Ground mist reads wet ground, water and steam at each cell twice a second instead of every frame, and takes the ground height from the world's ground before casting physics rays.
- Oasis pools hold clear spring water (near pure water's absorption, little scattering), in raster and path tracing alike.
- An oasis spring whose ground is not hollowed below its level gets no pool or boils, with a warning; `TerrainGenerator3D.carve_oases()` carves it.
- Sand boils vary in size from vent to vent, with darker throats.
- Raster rivers mirror their banks where the screen shows them (screen-space reflections over the sky), instead of open sky everywhere; muddy water at grazing views keeps its brown instead of a blue-grey veil. Shallow turbid water shows its bed through the diffuse attenuation (Maritorena 1994).
- Flood water reads brown like milky coffee rather than pale milk: silt scatters forward as measured (backscatter about 2%) and carries the humic matter washed off with it; raster calibrated against the path tracer at flood loads.
- The contact wetness map dries and re-encodes only the area that is wet, and skips the GPU upload when nothing visible changed; the picture is unchanged.
- Wet tracks check each walking body's own-mud parts only when its children change, not every frame.
- Freezing rain reaches every reader of the rain share (cloth, hair, the snowpack, falling sleet), and a deep cold layer under the warm nose refreezes it to ice pellets instead (`WeatherMap3D.warm_nose_base`, Bourgouin 2000); `ice_storm_glaze` holds a glaze for tests.
- The weather map's cloud cover noise takes its per-update constants once instead of per cell (16 % fewer instructions, identical cover), and its texture packing runs on worker threads instead of the main thread.
- Ground cover reads for sand armour take the whole grid in one call under one lock, and stand-age lookups check one 64 m grid cell instead of every event; results are unchanged.

### Fixed
- `apply_radial_damage` on a scaled destructible: the point and radii are now in the asset's units.
- Blast pieces no longer fly apart and through the ground when they break: `PhysXDestructible3D.max_depenetration_velocity` (3 m/s by default) caps how fast PhysX pushes touching pieces apart, so projects need not cap it globally.
- Wet prints, drips and splashes stay drawn round the camera when the weather window follows a far-off anchor or vehicle.
- Raster Flow gas tinted by its colour once where the path tracer tints every scatter: near-white gas such as snow powder drew grey and coloured gas too light and neutral. Each multiple-scattering order now takes the colour to its own power, and the octaves are refit to the path tracer.
- The far side of a dense, bright Flow cloud lit from behind it no longer draws bright white in raster: its deep scattering orders fade by diffusion theory's transport coefficient.
- Screen-space refraction in MPM fluid no longer shows objects in front of the liquid.
- The foot of raster Flow gas lying on the ground drew dark: its sky and ground light now count the open side toward the camera, not only the gas straight above and below.
- Raster shadows of bright, forward-scattering gas (snow powder, steam) on the scene were too dark: they now pass the forward-scattered light on (delta-Eddington scaling); dark smoke keeps its full shadow.
- Flow gas lit from behind the camera drew mid grey with dark blotches in raster where path tracing shows it near white: multiply-scattered light now spreads evenly instead of leaning forward like single scattering.
- PhysXFlow3D: vehicles (bodies whose shapes live on their own PhysX actor) are solids for the gas again, from their CollisionShape3D children; before, they were skipped with an error each step.
- Path-traced smoke, dust and powder came out grey and see-through when the scene's bounce count was low: scattering inside gas now has its own budget instead of using up the surface bounces.
- Thin edges of Flow gas in raster were as bright as thick gas; light scattered more than once now needs gas around it, so wisps stay see-through as under path tracing.
- Raster Flow gas: a ground sample off the sun's shadow map no longer counts as fully sunlit and outvotes a shadowed one.
- A dark seam along the base of raster Flow gas lying on sloped ground: the snow under the gas was lit as if it lay at the gas box's floor, under the slope, and gas cut by the ground showed unlit where the scattering march ended a step early.
- Raster Flow gas: the scattering march's step budget counts only samples in gas, and the upsample no longer blends texels with no gas in as black.
- A build with Flow support no longer crashes when libnvflow.so / libnvflowext.so (or nvflow.dll / nvflowext.dll) are missing or incomplete: it reports one error and the Flow nodes stay inert.
- The lit face of large, thin-per-metre Flow gas (snow powder) drew grey in raster lit from the camera's side: multiple scattering now looks at the gas along the sun's whole line through the point, not only toward the sun.
- Flow smoke and dust in the raster renderer were lit up to 1.75 times brighter than under path tracing, which flattened their self-shadowing; they now match.
- Flow smoke and dust in the raster renderer now match the path tracer under a real sky: sunlit gas was too dark and sky-lit gas too bright (the earlier parity fix was measured against a background the path tracer does not light with).
- Horizontal banding in tall, dense Flow clouds in raster: the sun and sky volumetric shadow maps now step once per gas cell.
- Dense Flow gas (smoke above 1) drew no denser in raster than smoke 1; Flow's ray march now uses Beer-Lambert opacity, clamped at 2 as the path tracer does.
- A dark, dotted rim around Flow gas in raster: the light pass now uses the opacity of Flow's own ray march (Flow patch 0011).
- Raster Flow gas lacked the sky's blue: sky light is no longer halved or greyed by a whole-sphere average, and the ground under the gas is lit by the sky above it.
- PhysXFlow3D light scattering at reduced resolution no longer steps along the smoke's edges over sloped floors, and smoke in front of the sky now blends over time and upsamples smoothly.
- The ground under bright gas (snow powder, steam, white smoke) is no longer shadowed as darkly as under black smoke in raster: the gas's volume shadow passes the light it scatters many times (two-stream total transmittance), as under the path tracer.
- Raster Flow gas's shadow on the ground no longer stair-steps into a hard dark outline at the gas's edge: the shadow map averages four columns per texel and has a texel per two gas cells.
- The top of a deep, bright Flow cloud no longer draws dark under the sky: its sky light's scattering orders count the gas below the point as well as above, and in bright gas reach deeper by diffusion theory (bluer inside under a blue sky).
- Flow gas in strong wind no longer fills `max_blocks` within seconds: blocks the wind moves fast stay allocated only while they hold some smoke, so empty air the wind blows through is freed.
- Flow gas drifts on the weather wind again: the wind reserves the blocks along the plume's path, swept downwind from the sources for as long as the smoke lasts (gas lives only in allocated blocks, and Flow does not allocate ahead of it).
- Flow gas keeps time below 60 frames a second: it catches up with up to eight steps a frame, as Godot's physics does (it took one, so at 30 frames a second it ran at half speed).
- PhysXParticleFluid3D's isosurface casts shadows in the raster renderer (a shadow-only copy of the surface casts it).
- A smooth MPM pour no longer fills with white specks: trapped air is measured against each particle's own velocity field, so only liquid striking liquid makes foam and bubbles.
- `foam_size` set on an MPM fluid no longer rescales its foam spheres twice.
- MPM fluid takes as many substeps as `mpm_stiffness` needs (up to 128) instead of quietly softening the water, which made it sag like a gel in layers at fine particle sizes.
- Emitted fluid leaves at its rest spacing from a round emission sphere, so a high `emission_rate` pours a stream instead of a sheet or a burst.
- PhysXParticleFluid3D's raster shadow copy is left out of the path tracer, where it turned the water black.
- MPM fluid surface no longer shows bright cell outlines: closed air pockets inside the marched surface are smoothed out before meshing.
- MPM fluid streams fall at full speed again: velocity damping is per second instead of per substep, so many substeps no longer hold a falling stream under 1 m/s. Pours now thin and break up as they accelerate.
- PhysXGranular3D (and the sand grains a tyre throws) draws as particles again: the fluid's Isosurface default had turned the grains into a clear-water surface, so thrown sand was invisible.
- Wind obstacles on raised terrain counted their height from the weather's flat ground height, so they cast a lee far too long.
- A `PhysXDestructible3D` (dynamic, intact) moved by a script now goes there at rest instead of snapping back to its body; a `PhysXCloth3D` placed by a script before its first step is rebuilt there.
- Path tracing honours `Environment.ambient_light_source = AMBIENT_SOURCE_DISABLED`: diffuse bounces that leave the scene no longer gather the sky (and a procedural sky's sun glow), so a scene lit only by its sun matches the rasterizer (a white Lambert plane under a 30 degree sun: 0.498 traced, 0.497 raster, 0.500 analytic; before, the sky added 7 to 17%).
- Path traced fire and other glowing gas no longer breaks up into scattered bright specks at a few samples a pixel: the glow is gathered along the whole ray.
- Path tracing: a bounce ray that leaves for the sky no longer adds the weather's traced aerosol haze on top of the sky. The radiance map already holds that aerosol along the whole ray, and with the ambient light off the sky lights nothing, as in raster. A sun-only scene under a hazy WeatherMap3D was 17% too bright at a 30 degree sun and 35% at 12 degrees; it now matches the analytic value (0.502 vs 0.500).
- Path tracing: a mesh whose vertex() samples a texture now follows that texture when it is rewritten in place (`ImageTexture.update`, `texture_2d_update`, a 3D texture update, `texture_replace`), material or global; it kept the shape from before the change until something else moved it.
- The weather contract now answers rainfall, snowfall, canopy water and ground water input from the weather map; snow and rain on bodies read none before.
- Windows and macOS downloads build again after the caves, rocks, avalanche, ground, burnable and waterside changes (ambiguous math overloads and narrowing errors on MSVC and Apple clang).
- Under a thick smoke plume the sky keeps a wide ruddy glow round the sun (the light the smoke scatters forward lights its own forward lobe), and `SkyClock`'s adapting exposure counts the smoke, so the land stays visible in brown light instead of near black.
- Fires' smoke now dims and reddens the sky's sun disc and the sunlight its air scatters (the aureole round the sun, the sky under the smoke), by colour as it already did the sun light. Before, the disc stayed white under a thick plume. New `WeatherSkyMaterial.set_sun_smoke`; `set_aerosol` takes the smoke's share.
- Forest edges no longer repeat one tree: edge trees get more variants and turn more freely. A deer wood's edge is browsed, with its mantle eaten down to hedged thorns. Forest-grown sycamore and horse chestnut now grow leafy crowns instead of dense balls of bare twigs.
- Forest edge trees keep green limbs low on their open side.
- Trees and shrubs: no more "index_count >= index_array_len" errors from LOD levels no smaller than their base.
- Gorse and broom flowers read as flat ochre cards in raster: petals now fold along the midline, each flower turns its own way, golden yellow with a shaded throat, glowing against the light.
- `TreeGenerator.make_woodland` and `make_stand` with one variant built four slope variants of each stream-bank tree (about 47M extra triangles in a European woodland); they now build one.
- Tree crown parts (cones, berries, keys, catkins, flowers) were lit from behind in raster.
- Smooth bark (beech, hornbeam) drew about 1.5 times too bright.
- PhysX vehicles (car, motorcycle, tank) hold still at `Engine.time_scale` 0 instead of printing "timestep must be positive" every frame.
- Path tracing: bands along the depth contours under flat water, where the outer caustics cascades took their photons from every other pixel row and column.
- Path tracing: water surfaces (sea, lakes, pools, rivers) cast their shadows through the water, so sunlight reaching the bed is tinted by the depth it crossed on the way down as well as on the way back up; shallow beds no longer read pale and warm against raster.
- `add_sediment` docs: it is a rate held for 2 seconds after each call; a one-off mass goes to `add_sediment_mass`.
- SkyClock: with its clock held (a still), the sun now dims and reddens as fires' smoke is added or drifts over; it only followed the smoke while time moved. `get_smoke_transmittance()` is 1 with `smoke_haze` off.
- Raster water: the light reaching the bed is cut by the surface's Fresnel transmission on the way in (direct sun at its angle, sky light by its hemispherical average), as path tracing does; clear shallow water no longer reads brighter and bluer in raster than in path tracing.
- Silty and ashy water no longer path traces as glitter: the load enters the medium by the similarity relation (same reduced scattering, broader phase), so it converges. Silt now reads khaki-tan, the same hue in raster (multiple scattering calibrated against the path tracer) and path tracing. White water and falls in loaded rivers take the water's colour (beige in silt, grey in ash).
- Silty water reads khaki to brown instead of pink-orange: the silt's absorption follows measured mineral particles (Babin et al. 2003), and white water on it takes a lighter beige.
- Silty falls and white water: a fall's sheet on a loaded river scatters like the river (a tan curtain in raster and path tracing; path tracing drew dark brown glass), and white water on heavy loads is cream to beige.
- Torn spray sheets on storm crests take the sun's shadow in raster (they ignored it), so a sheet under a cloud or in a cliff's shadow is dark. River and water-surface benches gain `--shadow-bar=Y`, a board whose shadow falls across the water mid-frame.
- Surf foam no longer shows the shore wave grid as rows of short straight bars: PhysXWaterSurface3D reads its shore wave fields smoothly (cubic) and tears the roller's white water with wandering streaks; foam noise uses turned lattices, its holes cluster and its grain is patchy.
- Path-traced open sea no longer turns black toward the horizon: wave detail is filtered by the pixel's footprint under the path tracer too.
- `PhysXWaterSurface3D`: the sea no longer lifts its surface onto land more than a few metres above the still water (swash runs no higher). Land along the edge of its grid carried on outward through the clamped depth texture and stood in the sky over the horizon as thin dark posts.
- Raster silty water matches path tracing (within about 2% at light and heavy loads); it read warm tan where path tracing showed grey-brown.
- Wet prints and splashes ahead of a high or distant camera now show: the contact wetness square centres on the ground the camera looks at, not on the camera.
- A cloud base authored below high ground stays there, so ridges in the cloud still get fog drip.
- WeatherMap3D.advance() now sees canopies and walls added since the last frame.

### Improved
- Trees: beech and other smooth bark read mottled silver-grey up close, with smaller pale lichen crusts; smooth bark on dead wood stays grey; lying logs carry fewer crusts and their moss film lies in drifts; bare wood grain meanders and knots are larger.
- Trees: lying logs show deep drying checks, grain that bends round knots and patchy staining on bare wood; moss shoots fade into the carpet edge; bark stories (`bark_wounds`) are on by default.
- Trees: moss on logs and fallen limbs carries modelled shoots over its cushions; weathered bare wood shows ridges along the grain and a ragged torn bark edge; beech bark has softer folds and lenticels at 40 cm.

## build-f2ad55f2 (2026-11-16)

### Added
- PhysXFlow3D.scattering_temporal (off by default): the raster scattering pass jitters its march every frame and blends over a reprojected, neighbourhood-clamped history, so its step pattern no longer shows as bands at the smoke's edges.
- Trees: `bark_wounds` for lightning scars, frost cracks with ribs, deer and squirrel stripping, callus rolls and resin runs on living stems (off by default while tuned).
- Trees: coppice-with-standards, wood pasture and pollard row stands (`TreeGenerator.STAND_COPPICE_STANDARDS`, `STAND_WOOD_PASTURE`, `STAND_POLLARD_ROW`).
- Trees: winter buds on shoot tips, shaped and coloured by species.

### Changed
- PhysXFlow3D.ambient_scattering: sky light inside the smoke is dimmed by all the gas above each point, read with one fetch from a volumetric shadow map built looking straight down, instead of a 4-step march over 4 m. Tall plumes darken at the base and core as in path tracing.
- PhysXFlow3D raster smoke: the sun's smoke shadow is a volumetric shadow map (optical depth over 32 depth slices). `cast_shadows` reads it at each surface's depth, and `sun_scattering` lights the smoke from it with one fetch per sample instead of a 4-step march, so the whole plume self-shadows, not only the 4 m nearest. The quarter-resolution scattering upsamples with a wider joint bilateral filter, so the texel grid no longer shows at thin edges.
- Trees: catkins are modelled as spiral bract scales, open ones with anther tufts; birch witches' brooms are dense nests of kinked, branching twigs on a lumpy gall.
- Trees: ash keys hang in branched bunches with their seeds; berries hang on stalks with the dark calyx at their tips.
- Trees: rowan, ash and elder leaflets are cut from a texture with a smooth pointed outline, toothed margins, midrib and veins; leaf undersides are paler; rowan bark carries pale lenticels.
- Trees: pollard heads and coppice stools carry modelled burrs (clusters of hard-edged knobs) and deep fissures; poles swell out of their knuckles with folds of bark, carry girdle scars and, once thick, shallow flutes; pollard boles keep thickening every year.
- Trees: willow pollards bear a dense fan of long unbranched withies.
- Trees: hazel has its own glossy grey-brown bark with pale lenticels and peeling skin.
- Trees: coppice stools end their lobes in old rotted cuts under a rolled callus lip; rods swell at their nodes and show hazel's pale lenticels.
- Trees: pollard poles carry branch scars, and the folds where they leave the head are irregular and partial.
- Trees: rowan and elder berries hang in dense domed corymbs on branching red stalks; rowan leaflets are narrow and lanceolate.

### Improved
- Trees: smooth bark (beech) carries lobed crust lichen films, green algae drifts and damp patches instead of a stamped pattern; bare wood shows drawn fibres, growth bands and rays, sharp at 30 cm.
- Trees: sticks are short snapped pieces with kinks at their nodes, litter-brown and resting on the ground; fallen limbs rest on two points.
- Trees: logs settle onto the ground along their length; uprooted logs slope off the root plate and touch down partway out.
- Trees: root plates carry soil clods, stones and torn root stubs, with roots standing out of the soil.
- Trees: smooth bark (beech and the like) carries stemflow tracks, algae and crust lichen films.
- Trees: root plates show crumbly torn soil, a mat of fine roots and uneven, soil-crusted roots; smooth bark carries crust lichen colonies; compound leaves have a stalk.
- Trees: bare wood on logs and snags shows finer grain, rot staining, spalting zone lines and bark beetle galleries.
- Trees: pollard heads carry many small hard burrs over the bark instead of large smooth swellings; coppice stools are less dark.

### Fixed
- Trees: shed sticks and limbs no longer collapse onto their old parent's axis (some were invisible or floated); a lapsed pollard's dead poles end in snapped stubs instead of round balls.
- Trees: lapsed pollards regrow broad crowns from a few leading limbs instead of a fan of whips, and pollards in stands grow open-grown.
- Path tracing: alpha-cut materials with alpha to coverage are traced as alpha-tested opaque surfaces instead of transparent layers, so they no longer lose their indirect light.
- Trees: fallen wood's `tree_deadwood_axis` meta appends points along the stem's centreline with the girth round each, so a bent stick no longer reads as a thick log.

## build-9ed2033b (2026-11-16)

### Added
- Trees: cones, catkins, seed keys and berries in season, mistletoe on its hosts and witches' brooms on birches, as geometry: `TreeGenerator.fruit_cover`, `mistletoe`, `witches_brooms`.

### Changed
- Trees: pollard heads swell with every cut into knobbly, fissured, algae-filmed boles with clustered burrs and water shoots, poles are sawn back to their knuckle with a ringed cut face, and coppice stools spread into a low lobed mound.
- Trees: smooth bark (beech, hazel, hornbeam) carries fine crossways creases and stronger mottling.
- Trees: birch twigs and thin shoots are dark red-brown, turning white with girth.

## build-f0d8c981 (2026-11-15)

### Added
- PhysXFlow3D.ambient_scattering (off by default): in raster, the environment's ambient color and sky light the smoke as they light Godot's volumetric fog, dimmed by the gas above each point, with a multiple-scattering approximation so dense smoke is not black inside.
- PhysXFlow3D.cast_shadows (off by default): in raster, smoke shadows the scene from the sun through a Beer shadow map over the grid (Forward+).
- PhysXFlow3D.sun_scattering (off by default): in raster, directional lights light the smoke through the scattering pass with their shadow cascades, so walls shade it as they shade Godot's volumetric fog.
- Grass thins out under bracken and bramble stands: `PlantSpecies.sward_shade`, read by `GrassField3D.undergrowth_field` through `VegetationField3D.get_sward_shade_at()`.
- Bracken and bramble lay their own litter on the ground under their stands: `PlantSpecies.litter_color`, `VegetationField3D.get_sward_litter_at()`.
- Spatial shaders can set `OPAQUE_PREPASS_THRESHOLD` in fragment(): the alpha from which a `depth_prepass_alpha` fragment writes depth (0.99 by default)
- Hair colour variation: `grey_ratio` for single grey strands, `sun_bleaching` for lengths lightened and warmed toward the tips
- Far hair draws each clump as one thick strand, shaded as the clump, so its colour matches the strands, and hands over per segment once a clump is 2 pixels across or less, so there is no whole-head switch
- PlantGenerator `CLIMBER_IVY_ADULT`: the unlobed ovate leaves of old flowering ivy, for leaves high on mature climbing stems.
- Woodland-floor mushrooms as real geometry (stalk, cap, gills or tubes, ring, warts): fly agaric, cep, chanterelle, brittlegill, clouded agaric and honey fungus presets in `PlantGenerator`, placed by `make_floor` under their host trees, honey fungus beside deadwood, and fruiting from late summer to the first frost after rain.
- `PlantSpecies.patch_ring`: a species fruits along the edge of its patches, as fairy rings and arcs.
- Ferns, mosses, wood sorrel and seedlings gather at the foot of rocks, also in the gaps between their patches: `PlantSpecies.rock_foot`.
- Bracken and bramble stands have a graded margin: shorter plants over their outer metres, leaning out to the open. `PlantSpecies.margin_width`, `margin_scale`, `margin_lean`, `get_patch_depth()`.
- Plants between stones: PlantGenerator presets `PRESET_PARSLEY_FERN`, `PRESET_SPLEENWORT`, `PRESET_STONECROP`, `PRESET_SAXIFRAGE` and `PRESET_THRIFT`, `PlantSpecies.stone_gap` (grow only in the gaps between obstacles), and `PlantGenerator.make_stones()` for scree, river gravel and shingle.
- Moss on stone tops: `PlantSpecies.stone_top`, `VegetationField3D.stone_tops` and `stone_top_normals`; the scree and river sets carry top moss.
- Rocks: `RockGenerator` makes rocks and stones as real geometry, broken along the joints of five rock types (granite, limestone, sandstone, basalt, slate), rounded by transport (Bloore abrasion) and weathered by rock type, with LODs and collision hulls. `RockField3D` places them over a `TerrainGenerator3D` in six layers (rockfall, scree, glacial till, river beds, shores, cliff blocks) by the processes that put them there, streamed round the camera.
- Landscape3D `get_cliff_point()`: where the drawn surface lies over a point once `cliff_relief` has moved it (for water laid on faces); joint blocks stand out more and ledge steps are rounded over 1.5 m.
- TerrainGenerator3D: with `outwash_age` above 0, the basins the last glaciation wore are filled from the bottom up by the sediment their catchments yielded since the ice left, so a main trough gets a flat floor while small cirques keep their lakes.
- TerrainGuide3D: hand-drawn guides the terrain generator reads before erosion: raise (a ridge or peak), lower (a valley or bowl) and bar (hard rock at the curve's heights with a lip and an optional rock-slope apron), so drawn features still drain and look eroded; coast (sea inside or beside a drawn shore, which wanders naturally) and beach (beach width, or none, along a stretch of coast).
- TerrainGenerator3D `guide_preview`: a coarse run (`guide_preview_scale` times the cell size) a moment after a guide is moved or changed, so drawing guides in the editor shows their effect without a full run.
- TerrainGenerator3D touch-ups: a TerrainBrush3D under the generator is applied to the generated ground and the water solved again (`apply_touch_ups()`), so a raised dam backs up a lake and a dug hollow holds a pond; moving a brush re-applies it a moment later.
- TerrainMaterial3D `far_start_from_vegetation`: the far blend ends where a streaming VegetationField3D's placed plants end.
- TerrainMaterial3D `cliff_self_shadow`: ledges of Landscape3D `cliff_relief` shadow each other per pixel in raster (a short march toward the sun through the same relief); spatial shaders gain `sun_direction()` and the fragment output `SUN_SHADOW`.
- TerrainGenerator3D `glacial_converged`: the last glaciation solves its steady ice to near balance (multigrid, mass-conserving face thickness over steep beds) instead of fixed pseudo steps; off by default.
- TerrainGenerator3D glacial erosion: the supercooling stop measures the ice surface slope along the flow, so glaciers no longer cut one-cell slots hundreds of metres deep at the foot of cliffs.
- Trees: snapped ends get a splintered fracture face and torn bark; `TreeGenerator.limb_breakage` breaks limbs on living trees in storms, some left hanging.
- Trees: `TreeGenerator.uprooted` lays a fallen tree with its root plate (soil, stones, torn roots) and gives the mesh meta `tree_root_pit`; stands lay their freshest log uprooted.
- Trees: old ivy carries the unlobed adult leaves high on its stems.
- Streaming vegetation publishes where its placed plants end as the global shader parameter `vegetation_near_radius`; with several streaming fields the nearest end counts.
- Plants and grass keep out of rocks: `VegetationField3D.obstacles` and `GrassField3D.obstacles` (x, ground y, z, radius), e.g. from `TerrainGenerator3D.get_boulders()`.

### Changed
- PhysXFlow3D path tracing: heat glows in proportion to the smoke (the gas emits as much as it absorbs), as it does in raster, instead of by temperature alone; warm smoke no longer glows far brighter in path tracing than in raster.
- GrassField3D: a settings change no longer empties the field or stalls a frame: the old tiles stay drawn until their successors are built (nearest first), the compiled blade shader is kept when its code is unchanged, and the ground tint map is re-baked over several frames (1.5 ms each).
- Grass keeps growing at the thin margin of a bracken or bramble stand; it goes only where the fronds close.
- Hair cards default to 1024 per head (was 256), which hides the strips at mid distance; the bake runs on the worker threads
- Release downloads are named `berlenga-<os>-<arch>-<build>` (export templates `berlenga-export-templates-<build>.tpz`), and the macOS app is `Berlenga.app`.
- Trees: mesh meta `tree_deadwood_axis` carries the lying stem's measured reach along its axis (12 samples after the widest reach and the count).

### Fixed
- PhysXFlow3D light scattering: lights now scatter with a normalized phase and Godot's light energy units, as the path tracer and volumetric fog do, and light reaching through dense smoke includes a multiple-scattering approximation, so raster smoke brightness follows the path-traced one.
- The ground past the grass no longer reads brighter than the blades under a high sun: the far colour is baked at four sun elevations and follows the sun (`grass_ground_far_scale` carries the same change to a terrain's far cover).
- A patchy tall sward over an undercoat no longer leaves a lighter band past its blades: the ground between the tall patches takes the undercoat's far colour past the undercoat's own radius, and the far ground mixes the two by the tall sward's patch cover.
- Hair cards no longer show bright specks, stepped edges or over-lit crowns seen up close
- Hair cards seen up close no longer show a faint outline of the head through the hair
- Hair cards no longer show the head's outline through the hair: their dense cores draw depth first
- Hair cards hold snow as the strands do (far hair showed none)
- Strand hair casts shadows in raster again: on the face, neck, shoulders and ground (`cast_hair_shadows`, on by default)
- Dead bracken stands russet for some weeks before it lodges, instead of collapsing as soon as it browns.
- Moss cushions faced down (their outer surface was the back face) and their texture was about three times darker than measured moss; plants on fallen logs stand on the logs' moss instead of sinking into it.
- Ground plants beside a rock no longer push their leaves through it: they grow smaller and lean away.
- Ground plants of a field under another field's forest (`canopy_field`) no longer grow through its trunks: they keep out of each stem's foot (flare and root ridges), measured from the tree mesh at the soil line.
- Plants on and beside fallen logs follow the log's reach profile from the trees module instead of its widest reach.
- Reprojected sky clouds no longer show a checker or a 4x4 lattice: the march start is interleaved gradient noise shifted every frame, each pixel keeps a running mean clamped to this frame's samples, and the history follows exposure changes.
- Landscape3D cliff relief: vertices gather along the ledge lips and joints (split where the relief strays from the triangle edge), so path-traced ledge shadows are clean lines instead of beads; about 18% more triangles on cliff views.
- Landscape3D cliff relief: ledges are now lit per pixel by TerrainMaterial3D from the same relief the vertices follow, so their shadow edges are clean lines instead of a saw-tooth under a low sun.
- Tall falls: the notch now opens just below the brink instead of cutting through it, so the lake and river stay graded to the lip and no water is left hanging above the rock.
- A streaming vegetation field keeps its near radius published while its data map re-bakes, so the terrain's far blend no longer jumps back for the frames the tiles take.

### Removed
- Textured hair cards and their atlas bake: far hair is always thick strands now. `card_distance` is gone; `cards_enabled` and `card_count` turn on and size the thick strands

## build-6b31f67b (2026-11-12)

### Changed
- GrassField3D with a `season_source`: a summer drought or hard winter now kills whole blades to the crown, not only their tips.

### Added
- GrassField3D follows the year: `season_source` (a WeatherMap3D) browns the sward in drought and hard cold from the season's soil moisture and temperature (`season_greenness()`, `season_response`, `get_effective_dryness()`), blades, ground and far colour together.
- Snow settles on strand hair: PhysXHair3D's `snow` lies on the top layer, where no hair above shields it and on the side the wind drives it at, read from an extra deep opacity map; it is caught from the weather's snowfall, melts above freezing and from the head's warmth, and the melt wets the hair (`snow`, `snow_capacity`)
- Bracken and ferns follow the season (`PlantGenerator.season`): croziers unroll in spring, fronds die back russet in autumn and lie lodged through winter. Wood anemone dies down after flowering: `get_presence()`, applied by `make_floor()`.
- PlantGenerator flowers by the season: `season` (WeatherMap3D.get_season()) opens each flowering preset's stems through a window in degree days and takes them to seed (dandelion clocks, thistledown, foxglove capsules, wild carrot nests); tall flowers die back to brown stalks that stand through winter. `get_bloom_shares()`; `make_floor()` passes its season on.
- `outwash_age`: gravel reaches below the last ice stand or on fans become braided outwash plains (Murray-Paola cellular braiding on a flat graded plain, bare gravel); `get_braidplains()` gives each plain's centre line, half widths, water stage per point, head discharge and source (`get_last_braid_count()`).
- Ground plants meet fallen wood: `PlantSpecies.deadwood_rule` keeps plants off logs (default), grows them on a log's upper surface (`DEADWOOD_ON`, `deadwood_min_radius`) or along its side (`DEADWOOD_BESIDE`, `deadwood_band`, `deadwood_uphill`), reading the axes of the trees module's logs, fallen branches and sticks; `VegetationField3D.get_deadwood_at()`. `PlantGenerator.make_floor()` adds moss, wood sorrel and seedlings on logs, ferns along them and leaves banked on their uphill side.

### Fixed
- Hair cards no longer read much lighter than the strands they replace: they light with the strands' own shading frame (no sky sheen), sit clear of the scalp and body by their clump's thickness, and read the deep shadows on their centre line
- Hair cards no longer let the head and shoulders show through them: they draw far to near like the strands, keep their opacity at a distance and when seen at an angle, and widen to a pixel when thinner
- Snowfall no longer soaks strand hair as if it were rain: the weather's precipitation is split into rain and snow by the air's temperature and humidity
- Strand hair with deep shadows no longer shows rare black pixel specks
- Rock detail no longer draws moire hairlines at a distance or at grazing angles, and no longer darkens the ground: cracks are box filtered over each pixel's footprint, every other feature fades to its mean, it filters the same under path tracing, and it stays off rock gentler than 45 degrees.
- Falls over 25 m keep the face they fall over, with a notch at the lip, instead of a straight-sided slot and a flat pad at the foot.

## build-d76a902c (2026-11-12)

### Added
- The Linux arm64 editor and export templates include Blast (fracture), built with the system compiler since NVIDIA's Blast tooling has no arm64 packages.
- `PhysXWaterfalls3D`: water that stays on steep rock (cascades, horsetails) from a terrain's waterfall records, clear at the lip and white below the inception point, with spray off ledges and mist along the face. `PhysXRiver3D.fall_exclusions` keeps rivers from drawing those falls again as free jets.
- Forest floor: the ground under closed canopy turns to litter by the stand above (leaves, needles, feather moss), `VegetationField3D.forest_floor_enabled`, `get_floor_shader_code()`; included in `GrassField3D.get_ground_shader_code()`.
- PlantGenerator forest floor presets: needle litter, twigs, wood sorrel, seedling, feather moss, woodruff, wood anemone, ivy, heather.
- `PlantGenerator.make_floor(stand, variants)`: forest floor species for ten stand types (beech, oak mixed, montane conifer, subalpine, pine heath, riparian, hedgerow, northern hardwood, eastern oak, pine-hemlock).
- Volumetric fog takes the cloud shadow projected on the sun, so cloud shafts show in the fog.
- WeatherMap3D `aerosol_haze`, `haze_visibility`, `haze_height`: background haze from visibility and humidity, lit by the volumetric fog.
- `GrassField3D.gpu_fill` (on by default): grass tiles are filled by a compute shader that writes the blades straight into each tile's MultiMesh, seen by the path tracer as before; about 40% less main-thread time per tile, more at higher densities.
- Hair cards for distant strand hair: PhysXHair3D bakes textured cards from its groom (clustered clumps of strands, shared by every node with the same groom) and draws them in raster past `card_distance`, simulating only the guides and the cards (the path tracer keeps the strands) (`cards_enabled`, off by default; `card_count`, `card_distance`)
- Strand hair rests on simulated cloth: PhysXHair3D's `collision_cloth` names a PhysXSkinnedCloth3D whose moving triangles join the hair's collision field each frame, read on the GPU, so hair lies on a collar or hood instead of sinking through it (`cloth_thickness`)
- PhysXHair3D `deep_shadow_local_lights` (default 3): the omni and spot lights that light the hair most get their own deep opacity map (a perspective view from the light), so hair shadows itself smoothly under lamps as under the sun
- Spatial shader fragment output `POSITIONAL_SHADOW_OFFSET`: moves the fragment's omni and spot shadow lookups toward each light by that many metres
- PhysXHair3D `simplify_tolerance` (default 0.5 of the root width): straight runs of a strand are drawn through fewer of its points (Douglas-Peucker on the groom), fewer triangles for the path tracer to refit with no visible change; every point still simulates
- PhysXHair3D strand-strand collision (`strand_collision`, `strand_collision_radius`, `strand_collision_friction`): guide strands no longer pass through each other; a spatial hash finds close guide points once a frame and pushes them apart with friction, the followers come along
- Path tracer: strand hair is traced as linear swept spheres (round tubes, one primitive per segment) on GPUs with `VK_NV_ray_tracing_linear_swept_spheres`, and shaded from where the ray meets the round fibre; other GPUs keep the crossed strips (`rendering/pathtracing/linear_swept_spheres`)
- RenderingDevice: `SUPPORTS_RAYTRACING_LINEAR_SWEPT_SPHERES` and a linear swept spheres BLAS geometry type
- Wet strand hair: rain from the weather map soaks PhysXHair3D hair (less under a canopy, none under a roof) and it dries over time; wet hair is darker, glossier, heavier, hangs flatter and gathers into clumps (`wetness`, `weather_wetting`, `water_capacity`, `drying_time`, `wet_clumping`)
- Landscape3D: ground collision near a target (`collision_enabled`, `collision_radius`, `collision_target`, layer, mask, `physics_material`): one static heightfield per chunk at full detail, built and freed as the target moves (49 chunks in under 2 ms at 1 m, 0.3 ms per 64 m step). PhysX heightfields take a `fan_blocks` key so their cells split like the drawn mesh and bodies rest on the drawn triangles.
- Landscape3D: a heightfield ground drawn as static chunk meshes with an LOD chain picked by projected error (`lod_error`, pixels), neighbours one level apart with stitched edges (no cracks, no skirts). A level change swaps the chunk's mesh, so under path tracing each mesh keeps one BLAS and a moving camera costs no rebuilds or refits. Reads a TerrainGenerator3D (`source`) or a height image.
- TerrainGenerator3D: `changing` signal before a generate replaces its result.
- `BaseMaterial3D.transmission_thickness` (glTF `KHR_materials_volume` `thicknessFactor`, imported and exported): raster refraction through a solid bends the view ray again where it leaves the far side (Filament's solid sphere model) and absorbs over the path inside. `SnowIcicles3D` ice uses 4 cm.
- Generated plants bend away from bodies and spring back through `GrassField3D`'s trample field (no colliders), lean in the wind, and keep their leaf textures, wetness and snow: one shared plant shader. `GrassField3D` publishes `grass_trample_map`, `grass_trample_rect` and `grass_wind` as global uniforms.
- `PlantGenerator.make_climber_leaves(climber, variants)`: single ivy, clematis and honeysuckle leaves (base at the origin, +Z, 1 m) with the plant material, for vines.
- Ground plants thin out by distance one by one, shrinking away in blue-noise rank order (no tile pops), and leave their colour on the ground beyond (`PlantSpecies.far_color`, `vegetation_far()` in the ground shader code).
- `PlantGenerator.PRESET_VIOLET` (common dog-violet) and `PRESET_HERB_ROBERT`: broad-leaved herbs of the lighter forest floor; `make_floor()` places them in beech, oak, hedgerow and (violet) northern hardwood stands, in half shade and gaps.
- `PlantGenerator`: procedural meadow plants (dandelion, plantain, clover, fern, sedge, daisy, buttercup) with seed variations, phyllotaxis and positional functions, double-sided back-lit leaves with generated vein textures (albedo, normal and translucency maps), and distance LODs, for `PlantSpecies.meshes`.
- `PlantGenerator.make_impostor()` and `add_impostors()`: octahedral impostors for large plants past a range, raster only (path tracing keeps the meshes). `make_floor()` gives brambles and bracken impostors past 15 m (`impostor_range`).
- `PlantSpecies.litter_range` (`RULE_LITTER`) and `VegetationField3D.get_litter_at()`: fallen leaves drift past the crowns of broad-leaved trees into forest edges and clearings, thinning over about 6 m; `PlantGenerator.make_floor()` places leaf litter and twigs by it.
- `VegetationField3D.litter_wind`: the leaf drift reaches farther downwind and less upwind, from the weather map's wind by default.
- `PlantGenerator.leaf_wear`: insect bites out of leaf margins, uneven halves, dead tips on grass-like blades, and older, lower leaves yellowing and browning; drawn per leaf, so the plant's shape does not change.
- `PlantSpecies.near_meshes` and `near_range`: heavier meshes drawn near the camera with a dithered crossfade to `meshes` beyond, swapped a few plants at a time.
- `PlantSpecies.spray_range` (`RULE_SPRAY`) and `TerrainDataMap3D.get_spray_at()`: plants keep out of a waterfall's spray zone (the terrain generator's spray map) unless they take it; mosses do.
- `PlantGenerator.litter_leaves` and `stand_litter_leaves(stand, season)`: forest floor leaf litter made of the stand's own fallen leaves (beech, oak lobes, maple palms, ash leaflets, chestnut hands), fresh leaves in their autumn colour among older grey-brown ones. `make_floor()` takes a `season`.
- Forest floor leaf litter amount follows each stand's leaf fall and decay rate and the season; twigs are the class under 1 cm in the stand's bark colour.
- `PlantGenerator.PRESET_KNAPWEED`, `PRESET_SCABIOUS`, `PRESET_WILD_CARROT` and `PRESET_SORREL`: the tall flowers of a hay meadow, standing clear of the grass, about a quarter of each in seed (dark knobs, bristly balls, curled umbels, rust-brown spires).
- `PlantGenerator` wetland presets: common reed, bulrush, soft rush and white water lily. `PlantSpecies.floating` sets plants on the water surface, for floating-leaved plants zoned by `water_depth_range`.
- Generated plants sway in the wind: each frond, cane and stem rocks about its own base at a natural frequency set by its height and stiffness, with its own phase.
- `PhysXWaterfalls3D`: tall free falls (`plunge_falls`). The jet sheet whitens and comes apart after its break-up length (`6 q^0.32` m), then falls as clumps drawn as soft streaks, each slowed by air drag to its own terminal speed, widened by the air's eddies (`column_turbulence`) and carried by the weather's wind (`column_density` sets how many). Spray lands at the speed the drag leaves, and a tall mist veil hangs along the column. `get_plunge_falls()` reports break-up length, landing speed, fall time, column width and wind drift.
- `PhysXWaterMist3D`: `column_height` and `column_share` feed mist up a falling column as well as at the source.
- Path tracing: `rendering/pathtracing/transmission_bounces` (default 4). After a path's first bounce, crossing glass, ice or water does not spend `pathtracing_max_bounces`; up to this many extra segments are traced instead. Clear ice under shaded eaves and back faces of panes no longer go black at 3 bounces.
- Releases ship export templates (`godot-fork-export-templates-<build>.tpz`: Windows x86_64, Linux x86_64 and arm64, debug and release) with PhysX and its libraries, installed from Editor > Manage Export Templates > Install from File.
- The Linux arm64 editor and templates include PhysX and Flow (Blast too when its arm64 build succeeds).
- `WeatherSkyMaterial.atmosphere_model` SCATTERING (default): the Hillaire 2020 atmosphere (transmittance and multiple-scattering tables, Rayleigh, Mie and ozone) lit by both the sun and the moon, with twilight and the Earth's shadow. The clouds reach the horizon through aerial perspective. `atmo_far_water` shows open sea past the scene. `PHYSICAL_SKY` keeps the older model.
- `SkyClock.drive_light_energy` and `energy_per_lux`: the sun and moon lights take their colour and strength from the same transmittance and their brightness above the air, and drive the sky.
- `SkyClock`: date, time and place on Earth point the sun and moon lights (Meeus ephemeris, moon parallax, refraction) and give the moon's phase, bright limb and brightness, sidereal time and a celestial basis for stars. `docs/bench/sky --test` checks it against Meeus' worked examples.
- Snow and ground prints: a bow wave. Bodies in the deform groups lean their rim forward with their speed (full at 4 m/s), and rim they meet again is shoved on, so a fast body pushes a wave ahead that spills into side berms and is left as a mound where it stops. `SnowSurface3D.press()` and `press_box()` take a `velocity`.
- Snow: `SnowClimate.recipe` takes the terrain's `ClimateRecipe` (temperatures, lapse rates, wet-day wind, the year's precipitation and its seasonality), and `SnowCover3D.climate_map` takes a `TerrainDataMap3D` whose orographic precipitation field sets where more snow falls, in place of `precipitation_gradient`. One climate for snow, rivers and plants.
- TerrainGenerator3D `deposition` (G of Yuan et al. 2019): rivers drop sediment where they slow, so ranges rising out of still ground get flat alluvial valley floors with winding rivers. Off (0) by default, with output unchanged byte for byte.
- TerrainMaterial3D: `far_blend_enabled`, `far_start`, `far_fade`. Past `far_start` the ground takes the plant cover's colour from the `terrain_cover_map` / `terrain_cover_rect` globals, replacing the near grass tint and plants' far colour, before wetness and snow. Off by default.
- TerrainGenerator3D: glacial stage (`glacial_enabled`, `glacial_ela`, `glacial_share`, `glacial_final`, `glacial_erosion`, `glacial_sliding`). Shallow-ice glaciers alternate with the rivers and wear troughs and basins; the last glaciation's basins become lakes by themselves (`get_glacier_depth()`, `get_last_glacial_*`). Walls the ice leaves past `strata_cliff_angle` shed rockfall to their foot.
- Sills with a `level` are a hard band at that height (a riegel): rock above it wears down normally. Range paths with `basin` metadata scale the uplift down (a high bowl).
- `cliff_ledge_spacing`, `cliff_ledge_strength`: rock beds of uneven thickness stepped into faces steeper than 40 degrees.
- `get_waterfalls()` fall record for the water code: `id`, `direction`, `type` (plunge, horsetail, cascade, tiered), `lip_points` with `lip_share` (Manning share of the flow), `lip_width`, `caprock`, `overhang`, three `face_profiles`, `tiers`, `ledges`, `power`, `breakup_length`, drag-limited `impact_speed` and `impact_speed_free`, `discharge_months`, and the plunge pool: `pool_center`, `pool_radius`, `pool_depth`, `pool_level`, `lands_in` (pool, lake, sea, ground).
- `plunge_pools` (on): a scour hole below each fall of 4 m or more (Mason and Arumugam depth), with its tail bar downstream so it holds water.
- `terrain_spray_potential` global map (with `terrain_spray_rect`, `spray_cell` 4 m, `get_spray_potential()`, `get_spray_image()`): the static share of fall spray each place can get, from each fall's power and the distance to its water.
- `gorge_age`, `gorge_rate`: lips over hard rock wear back upstream (knickpoint retreat, rate times sqrt(Q), a twentieth in massive rock) and leave a slot gorge below the fall; never into a lake. `get_waterfalls()` reports the fall at the gorge's head.
- `get_boulders(rect, density)`: blocks shed by cliffs, resting where their travel angle drops below the shadow angle, larger blocks further out; (x, y, z, radius) for placement.
- `glacial_rock_variation`, `glacial_rock_scale`: rock quality under the ice (joint density) varies the glacial erosion rate, so the ice digs its own basins and leaves its own bars: tarns and paternoster lakes form with no markers.
- `glacial_inflow_balance`: glaciers whose catchment lies beyond the map come in with their rivers (net balance times each inflow's off-map area), so the main valley gets its trough and chain of lakes with no markers.
- `moraine_age`: the last glaciation's margins build moraines (wall rockfall and basal debris carried down the ice, laid at its edge), terminal loops and lateral ridges that dam lakes behind them.
- `scree_age`: rock walls shed scree for that many years into aprons and cones at their feet, kept out of lakes and river floors.
- `glacial_coarse_cell`: the ice ages between river steps can run on a coarser ice grid, about three times faster (the terrain is similar, not the same).
- `ice_worn_detail`: rock the last glaciers wore keeps smooth faces toward the ice flow, stepped faces away from it, and fine striations (`terrain_ice_flow` global).
- Scree from `scree_age` and moraine till from `moraine_age` show in the ground: scree as bare blocks, till as soil with stones through it (geology talus channel, negative for till).
- TerrainMaterial3D `rock_detail_enabled`, `rock_detail_scale`: steep rock gets bedding planes and staggered joints, scree and till get loose stones, from world-space noise (no textures, no stretching on any face), faded out with distance.
- `meander_age`: rivers on flat alluvial floors meander for that many years (Howard-Knutson bank migration, neck and chute cutoffs, oxbows that silt up), cut into the full-resolution ground with the river water following the bends (`get_last_meander_count()`, `get_last_oxbow_count()`).
- TerrainGenerator3D: `inflows` markers bring land from beyond the map (`area` km2, `inflow_area`) into erosion, deposition, the rivers and their monthly discharge; `get_inflow_cells()`. `fall_lips` keeps falls over hard rock vertical in the ground so the jet falls free; `get_waterfalls()` reports `face_run`, `jet_throw` and `free_fall`.
- TerrainGenerator3D: `get_river_sites(min_area, min_discharge, run)` lists river points with their discharge, drainage area and the drop over the next `run` metres, for placing lakes and falls.
- TerrainGenerator3D lake markers take `rock_lip` (or `face_slope`) metadata: a bedrock sill instead of a landslide dam, so a lake can sit right above a waterfall and spill over it instead of burying the fall under the dam's apron.
- Terrain sky occlusion: the generator keeps each point's horizons and, from the live sky, the sky it sees; raster ground takes ambient light only from that sky (`TerrainGenerator3D.sky_occlusion`, `sky_light_source`; `TerrainMaterial3D.sky_occlusion_enabled`). Slopes under a ridge no longer glow with a sunset the ridge hides, matching the path tracer.
- `PlantSpecies.canopy_conifer` and the `conifer_range` rule: floor plants follow the stand type overhead (broadleaf or needle-leaved crowns); `VegetationField3D.get_conifer_at()`.
- VegetationField3D `cover_grass_layers`: more GrassField3D under `cover_grass` for the cover map, top down, so an undercoat filling the gaps between patches of tall grass no longer reads as bare ground from afar.
- `VegetationField3D.cover_map_enabled`: the plant cover seen from far above over the whole map (crowns, plants under them, grass), from the rules, published as `terrain_cover_map` / `terrain_cover_rect` for distant terrain. `GrassField3D.get_far_color()`.
- `VegetationField3D.density_mask` and `density_mask_rect`, `PlantSpecies.mask_channel` and `mask_invert`: painted or generated density masks open clearings and confine species to areas.
- PlantSpecies `near_mesh_source` and `near_mesh_key`: near meshes on demand. VegetationField3D asks the source for a cell's near mesh once the camera is within 1.2 x `near_range` and frees the cell beyond 1.5 x, so heavy near meshes exist only for plants that come close.
- `VegetationField3D.streaming`: places plants in tiles on worker threads around the camera (or `stream_target`) out to `stream_radius`, each species only out to its visibility range, identical to a full `populate()`; the canopy, forest floor and far colour maps follow the camera. About 2 to 3 ms of main-thread time a frame at a run through dense woodland (`stream_budget_msec`).
- PhysXWaterMist3D: mist from falling water as a small simulated grid (settling, evaporation with the humidity, carried by the spray wind and the weather's wind), drawn in raster as a FogVolume and under path tracing as a traced medium. PhysXRiver3D's waterfalls now make mist on every build (before: only with NVIDIA Flow and a PhysXFlow3D in the scene); `fall_mist_amount` scales it.
- `WeatherMap3D.get_season()`: one season state for every system (day length, warmth and chill sums for budburst, leaf colouring sum, snow depth, cover and line, soil frost, soil moisture) from a `SkyClock` date and a `ClimateRecipe`, shifted by the live weather.
- WeatherMap3D snapshot: a read-only copy of rain, cloud cover and cloud shadow that worker threads can sample (C++).

### Changed
- `PhysXWaterfalls3D`: contact falls are as wide as their flow (`4 sqrt(Q)` m), thick and white in the middle and thin at the sides, with soft edges that wander down the face and wet rock beside them (`wet_margin`). The sheet no longer shows saw-tooth edges or holes below ledges, stays white across a ledge, and its spray shows soft puffs as well as drops.
- Thin contact falls over stepped rock fall ledge to ledge as threads with wet rock between them (nappe flow), and cover the face only as their flow nears the step height (`rock_step`).
- Docs site (Hugo, GitHub Pages) with a page per feature area; README shortened to a landing page.
- `GrassField3D`: blade colour varies over the field and per blade (`color_variation`), a share of dry blades are dead from the root, blades carry a midrib and veins and taper near the tip.
- `GrassField3D.get_ground_shader_code()`: the ground under grass becomes turf matched to the blades (same colour patches, streaks, thatch), so gaps between blades show grass, not soil.
- `GrassField3D.canopy_field`: the sward follows the canopy shade of a `VegetationField3D`.
- GrassField3D measures its far colour from a small render of its own blades (`get_far_color()`, `is_far_color_baked()`, signal `far_color_changed`), so the far meadow matches the blades for any grass look, lean included; VegetationField3D's cover map follows it.
- The far meadow's colour turns with the sun's heading from the view, brighter looking down-sun (the canopy hot spot), darker into the sun: GrassField3D's far colour bake renders the blades with the sun at four headings and fits the change (`get_far_color_lobes()`), and `grass_ground()` applies it with the sun from `sun_light` (or the scene's first DirectionalLight3D).
- MultiMesh buffers are cleared on the GPU when allocated instead of uploading a zeroed copy.
- GrassField3D's blue-noise rank no longer takes a lock per blade.
- GrassField3D: with a WeatherMap3D, each blade answers the gusts as a damped oscillator (about 2 Hz, slower when taller): slow gusts pass, gusts near its own frequency are amplified and lag, and the sward's resonant sway travels downwind as honami (Py, de Langre and Moulia 2006). Same model as TreeWind3D.
- GrassField3D: near density defaults to 120 blades/m2 (was 60), affordable with the GPU fill.
- GrassField3D: the darkening towards the root moved from the blades' albedo to AO, from the leaf area above (Monsi-Saeki, Goudriaan); the path tracer no longer darkens the roots twice, and raster ambient follows the sward's density.
- PhysXHair3D deep shadows: strands are drawn into the deep opacity maps once per cell into the nearest cell (as a rasterized line) instead of twice per cell into four, about a third of the maps' cost for the same picture
- `rendering/pathtracing/linear_swept_spheres` is off by default until swept sphere hair has been checked on a GPU that has it
- Landscape3D: meshes for new levels are built on worker threads and shown together once all are ready, so moving no longer stalls the main thread (42 ms to under 1 ms when 200 m of chunks change). With a TerrainGenerator3D source (`stream_heights`), the ground is read as a 4 m grid first and in full per chunk where the view needs it, nearest first; `load_all_heights()` reads the rest. Heights baked to an image load the 4 km, 1 m ground in under a second.
- `PlantGenerator.make_floor()` seedlings are now young plants of the stand's own trees (beech, oak, sycamore, ash, maple), with their leaf forms; `litter_leaves` also applies to `PRESET_SEEDLING`.
- `PhysXWaterMist3D`: mist fades out over the last cells at the box's sides and top, so the box never shows as a hard-edged block.
- README: transmission bounces, vegetation density masks, rock-lip lakes.
- README: river deposition line; Yuan et al. 2019 in references.
- README: raster waterfalls lit by the scene, with image.
- README: wide ground shot with raster reflections on the sea.
- README: lake ripples image.
- README: lake ripples line.
- README: Landscape3D line and image.
- README: sea foam lit by the scene; re-rendered waterfall pair.
- README: Sky and clouds section with the sun and moon clock.
- README: waterfall mist line and image.
- Path tracing: snow sparkle (the footprint grid) now also shows on reflected and bounced rays, sized by each ray's cone, so snow seen in a mirror, water or a window glints, and the light snow bounces carries its glints. Exact glints already applied to every bounce.
- Snow: the near square feeds its state back to the world tier under it (area averages of water, liquid, density and albedo) before each world update and before it moves, so drifts, slides and melt worked out on the fine cells are kept when the square moves away and back.
- TerrainGenerator3D: `deposition` solves each step exactly in two sweeps along the receiver tree before its Gauss-Seidel passes, so a step needs one or two passes instead of about seven (the deposition part of a generate 0.73 to 0.40 s). `get_last_deposition_passes()` reports them.
- Grass and ground plants take the light they grow in: under crowns their leaves are darker and bluer green and grass grows longer and laxer; on sunny slopes leaves are paler and yellower, grass shorter and drier. Open flat ground is unchanged. Petals and litter keep their colour.

### Fixed
- Contact falls no longer draw a pale saw-tooth fringe beside the water: damp rock is darkened and nearly matte with a soft edge, the clear film is drawn at the wet rock's darkness, and gully walls dim the film's raster sky reflection.
- Raster waterfall sheets and river white water were unshaded with a fixed light, so a cascade in a shaded valley glowed flat white; both are now lit by the scene's lights, shadows and sky (open water keeps its look).
- Volumetric fog no longer drops fog volumes thinner than 0.001 /m: density is stored at 1/65536 /m with stochastic rounding.
- GrassField3D no longer ends in a hard line at its radius: blades thin out one at a time and shrink over the outer band, and the ground under the grass turns to the blades' colour (`grass_ground_fade`, `grass_ground_far`).
- GrassField3D: in shadow passes blades widened towards the light's camera, so the sward cast more shadow than it has; they now widen towards the main camera.
- GrassField3D: the GPU fill's compute shader is freed at exit.
- Hair cards no longer read see-through and bluish beside strands: cards are lit like the strands, widen as their clump fans out with its guides, and follow every groomed point of a straight strand
- Lakes and other fetch-limited water lay flat: their short wind waves were finer than the FFT grid. The grid is now raised until the waves' peak is resolved (up to 256), so a lake at 4 m/s shows its ripples.
- TerrainGenerator3D: a lake marker that made no lake failed silently; it now warns with the reason.
- Raster waterfall mist was invisible unless the scene turned on volumetric fog by hand: PhysXWaterMist3D now turns the Environment's volumetric fog on (density 0, sky-lit) while a mist is live and puts it back after (#239).
- `PlantGenerator.litter_leaves` was not registered as a property, so scripts could not set it.
- Light projectors and decals now follow updates to their texture in raster. The raster kept the first image of an updated texture (such as the weather's cloud shadow), so raster cloud shadows sat in the wrong place.
- Path tracing: a dynamic mesh larger than `rendering/pathtracing/dynamic_blas_update_triangle_budget` (such as a simulated hair groom) was never refit after its first build, so it stood still while the raster moved; the first refit of a frame now ignores the budget, as the first build already did
- Path tracing: a material writing `BENT_NORMAL_MAP` failed to compile its hit shader and the object vanished
- Path tracing on devices without shader execution reordering (VK_EXT_ray_tracing_invocation_reorder), such as Mesa's CPU Vulkan driver: the reordering pipeline failed to build and the frame fell back to an untraced, unshadowed image. Reordering is now used only where the device supports it (`RenderingDevice.SUPPORTS_RAYTRACING_INVOCATION_REORDER`).
- Path tracing: a MultiMesh surface whose vertex shader is captured is left out until its first capture is built, instead of being traced as its bare mesh (grass blades showed as flat 1 m strips until the dynamic build budget reached them).
- Windows and macOS editor downloads build again after the vegetation far-colour and gorge changes (narrowing and ambiguous lerp errors on MSVC and Apple clang).
- Windows, macOS and Linux x86_64 editor downloads build again: vegetation, raster water reflections and river code now compile with MSVC, Apple clang and GCC 11.
- River white water no longer saturates into solid white bands at short rapids: its foam keeps an open lace.
- River water spread wider than its ribbon (onto beaches and flats) fades out along the bank's relief instead of ending in a straight edge.
- The weather sky no longer shows a magenta and green checker along the horizon at dusk.
- Raster water hides the seabed with depth, by the path tracer's own absorption, so a shallow shelf no longer shows as a pale band ending in a straight line at the edge of the measured seabed.
- Raster sea foam (whitecaps, shore foam) and wet sand were unshaded, so they glowed in shade, at dusk and under cloud shadows; they now take the scene's lights, shadows and sky, as under path tracing (open water keeps its look).
- The flat grey band between a cloud deck and a sea horizon.
- Snow: with no world tier, ground outside the snowpack's square shows no snow (raster and path traced) and `SnowCover3D.get_depth_at()` returns 0 there, instead of stretching the square's edge outward.
- Snow and ground prints: footprints are stamped with antialiased edges, loose pushed-aside snow slides off at its repose angle (no more spikes between overlapping steps at fine deform settings), and `SnowSurface3D` prefilters the deformation to its vertex spacing when its triangles are coarser than the deform texels.
- TerrainGenerator3D: the erosion detail no longer cuts trenches along river channels on an alluvial floor or a comb of gullies into a fan toe: it fades over the first half metre of alluvium (was 2 m), and the fade reaches 32 m past the deposit and then thins out over 3/8 of `detail_wavelength`.
- TerrainMaterial3D: the detail normal fades where the geometric detail does (alluvium, water, coastal strip), from a new `terrain_detail_keep_map` shader global, so alluvial plains no longer shade with a ripple pattern.
- TerrainMaterial3D with a generator painted sand on all ground under `beach_height`, turning low coastal plains into sand flats. Sand now follows the generator's beaches (passed in the geology map's soil channel as -1..0), plus the ground under the sea.
- TerrainGenerator3D with `deposition`: the bedrock detail filter (gullies, crest noise) fades out over the first 2 m of alluvium, so fan fronts and terrace banks no longer grow rocky knobs.
- Below a meandered reach the river's routed course is cut to the channel's bed all the way to its mouth (through the beach berm), so the water no longer thins over a bank at the reach's foot or stops short of the sea.
- `get_waterfalls()`: the brink moves to the channel when the river's cell sits on a slot's edge, the lip spans the wetted width only, and falls under a lake or the sea, or under the minimum height once on the channel, are left out.
- Abandoned one-cell river slots on fans are backfilled (`fan_backfill`, on).
- Detail no longer fades on faces steeper than loose fill can stand, however much sediment the cells around them hold.
- Loose fill no longer reads as soil on ground steeper than `critical_slope` (a 74 degree bar face showed 390 m of soil and grew plants).
- VegetationField3D: under path tracing the near-swap cells drop their crossfade margins, so plants in the band are no longer traced twice (near and far mesh); the margins come back when path tracing is off.
- Raster open water (sea, lakes, rivers) no longer glows at dusk and night: its body colour is lit by the sun and the baked sky's irradiance.

## build-a86e608b (2026-11-11)

### Changed
- The sea, lake and river flow bakes solve their stream function with multigrid-preconditioned conjugate gradients instead of SOR: about 6x faster at 160 x 160 cells, 10x at 320 x 320, the same flow. `physics/physx_3d/water/multigrid_flow` (on) is the opt-out.
- README: faster flow bakes line.
- README: raster reflections cover rivers; river image and shore waves clip re-rendered.

### Fixed
- Raster rivers seen from above now reflect the sky and the sun's glitter by the exact Fresnel term, like the sea since `raster_reflections` on PhysXWaterSurface3D; PhysXRiver3D `raster_reflections` (on) is the opt-out. The sea and rivers share the code (water_raster_reflections.h).

## build-163faf95 (2026-11-11)

### Fixed
- Raster water seen from above now reflects the sky and the sun's glitter by the exact Fresnel term, as the path tracer does; before, it was an unlit tint with no reflection at all (no glitter path, no sky at grazing angles). PhysXWaterSurface3D `raster_reflections` (on) is the opt-out.

### Changed
- README: boat wakes line and image; wide ground shot with the cloud layer.
- README: raster water reflections line and image.

## build-0fe6589a (2026-11-11)

### Added
- PhysXWaterWake3D `dispersive` (on by default): the wake's waves are stepped in Fourier space with deep-water dispersion (eWave, Tessendorf 2014), so each wavelength travels at its own speed and a moving hull leaves the Kelvin pattern: a 19.5 degree wedge with transverse waves behind the stern and diverging waves on its arms. The hull acts as a pressure patch. Off keeps the wave equation at `wave_speed`. The grid rounds up to a power of two (192 cells over 48 m become 256 over 64 m).
- PhysXWaterWake3D `breaking_slope` (0.3): with `dispersive`, the wave slope past which wake waves break into foam.

### Changed
- README: whitecaps by wind speed line and image.

## build-c29dac43 (2026-11-11)

### Changed
- Snow: icicles read as clear ice with a hazy core (`SnowIcicles3D.hazy_core`, `core_material`), and their ripples grow with length instead of striping every cone under path tracing.

### Added
- PhysXWaterSurface3D `whitecap_auto` (on by default) and `whitecap_cover_scale`: the foam threshold is steered so the share of sea under whitecaps follows the wind as measured at sea (Monahan and O'Muircheartaigh 1980: about 1% at 10 m/s, 3% at 14 m/s, 10% at 20 m/s), whatever the cascades, choppiness or fetch; `get_whitecap_cover()`, `get_whitecap_target_cover()`, `get_effective_foam_threshold()`.

## build-091c98e1 (2026-11-11)

### Fixed
- WeatherSkyMaterial: clouds no longer look like flat-topped slabs with vertical walls (the shape noise was stretched so far in height that each cloud was one column through the layer), and distant clouds near the horizon are no longer boxes (the noise is read at the pixel's footprint, not the march step).

### Changed
- README: cornice fall and icicles lines; cornice fall image.
- README: exact path traced snow sparkle; SPECULAR_NORMAL shader output.
- README: pixel antialiasing line and image; hair deep shadows raster and path traced pair.

### Added
- Snow: cornices open a tension crack by creep and fall once their root cannot hold them, as tumbling blocks with debris at the foot of the face (`SnowCover3D.cornice_failure_enabled`, signal `cornice_failed`, `SnowCornice3D.debris_enabled`).
- Snow: `SnowIcicles3D`, icicles grown along an edge from melt water running off the snow above into air below freezing, drawn as clear ice under raster and path tracing.
- Spatial shaders: `SPECULAR_NORMAL`, a normal for the base specular lobe alone under the path tracer (the diffuse keeps `NORMAL`); raster ignores it.
- Snow: exact path-traced sparkle, every 2 mm ice grain of dry snow a facet hit per ray, with the global shader parameter `snow_exact_glints` (off by default); `snow_glint_apply_specular()` in `get_snow_shader_code()` for custom shaders.

## build-d916f05e (2026-11-11)

### Changed
- Path tracing without Ray Reconstruction spreads each pixel's samples after the first across the pixel (box filter), so detail finer than a pixel, such as hair strands, is antialiased instead of sparkling
- README: rivers fed by rain and snowmelt line and chart.
- README: terrain rock layers and waterfalls line and image.
- README: measured ocean wave spreading line.

## build-250256ab (2026-11-10)

### Added
- PhysXWaterSurface3D `wave_spreading` (Donelan-Banner by default, Hasselmann, or the old Cos2) and `swell`, after Horvath 2015: the dominant waves run with the wind and short waves cross, matching Cox and Munk's measured slopes (1.41 against 1.48 along/across at 14 m/s; Cos2 gave 2.72).
- `physics/physx_3d/water/shared_memory_fft` (off until timed on a GPU): the ocean FFT runs each line's whole transform in shared memory, all four transforms of a step in two dispatches per cascade instead of 8 log2(N); the same field.
- `TerrainMaterial3D.ground_deform_enabled`: the terrain takes `GroundSurface3D` prints (sand, mud, leaf litter) with its own material.

### Changed
- README: wind moves lying snow line and image.

## build-939acbda (2026-11-10)

### Added
- PhysXHair3D `deep_shadows` (on, with `hair_shading`) and `deep_shadow_light`: the raster strands shade themselves from a directional light with a deep opacity map (Yuksel and Keyser 2008), smooth instead of grainy
- Spatial shader fragment output `DIRECTIONAL_SHADOW_OFFSET`: moves the fragment's directional shadow lookups toward each light by that many metres

### Changed
- PhysXHair3D strands cast into shadow maps with their own noise threshold each (stochastic transparency), so the shadow behind several strands builds up as their product
- README: clouds that never repeat line.
- README: hair deep opacity shadows line and image.

## build-7c77cee2 (2026-11-10)

### Fixed
- Clouds no longer repeat in a grid: the shape noise is read twice at an irrational ratio of scales and turned against the world's axes, at 128³ instead of 64³. Cover still means share of sky.

### Changed
- README: coarse-to-fine erosion line and image.
- README: footprints in ground line and image.
- README: melt-freeze crusts line and image.
- README: terrain ground material line; snow and wetness shader code for ShaderMaterials.

### Added
- `TerrainMaterial3D`: a ground material that writes its own shader: rock, scree, soil, alluvium and sand layers chosen by the terrain generator's geology (or by slope without it), height-blended, biplanar on cliffs, with the erosion detail normal, grass ground tint, wetness and snow.
- `BaseMaterial3D.get_snow_shader_code()` and `get_wetness_shader_code()`: the engine's snow and wetness lines for any `ShaderMaterial`, the same text `BaseMaterial3D` uses.

## build-dabf251a (2026-11-10)

### Changed
- Weather: precipitation haze layers are lit by the sky as well as the sun, so blowing snow reads white. A source given a radius now sets the layer's ground at its centre's height, so the layer follows the terrain instead of sitting at `ground_height`.
- README: terrain climate maps line and image.
- README: vegetation climate placement and canopy shade lines.

### Added
- `PlantSpecies` climate rules: `temperature_range`, `january_temperature_range`, `precipitation_range`, `aridity_range` and `sunlight_range`, read from `TerrainDataMap3D.bake_climate()`.

## build-bc9b8f27 (2026-11-10)

### Changed
- Weather: precipitation haze layers are lit by the sky as well as the sun, so blowing snow reads white. A source given a radius now sets the layer's ground at its centre's height, so the layer follows the terrain instead of sitting at `ground_height`.
- README: terrain climate maps line and image.
- README: indirect light reuse (ReSTIR GI) line.
- README: snowstorms line and blizzard image.
- README: vegetation climate placement and canopy shade lines.

### Added
- Path tracing: indirect light reuse (ReSTIR GI), `rendering/pathtracing/indirect_reuse`, off by default. The first bounce of each pixel's diffuse samples is resampled across frames and neighbouring pixels. A room lit through one window goes from 22.8 to 30.0 dB at 4 spp, better than 64 spp without it. Uses 104 bytes per internal pixel.
- `PlantSpecies` climate rules: `temperature_range`, `january_temperature_range`, `precipitation_range`, `aridity_range` and `sunlight_range`, read from `TerrainDataMap3D.bake_climate()`.

## build-943d6ac9 (2026-11-10)

### Fixed
- Weather: `WeatherLightning3D.get_last_channel()` keeps the newest ground flash's channel after its light fades.
- Weather: lightning casts shadows in raster. A far ground flash now lights the raster as a directional light from the channel's direction, with sharp cascaded shadows, instead of an omni light whose shadows were lost over kilometres. `raster_shadow_distance` sets how far its shadows reach.
- Weather: `snap_to_settings()` refreshes the map's cells at once (so followers read the snapped state, not the old one), and the first update after it eases from there instead of snapping again.
- Water: `follow_weather` no longer starts from the weather map's stale wind (it snaps on the first cells after a snap), and `WeatherMap3D.advance()` grows the sea along with the rest of the weather.
- `SnowCover3D` could crash in its parallel update when another node held a copy of its runoff map.
- `TerrainDataMap3D`: a water surface with a `surface_mesh` outline (a lake) is water only inside its outline again; the open sea still covers the whole map.

### Added
- Weather: `WeatherMap3D.get_cloud_top_at()`, the top of the cloud the sky draws over a point. Storm flash rates use it: a storm's core reaches the base plus three times `cloud_thickness`.
- Weather: `WeatherLightning3D` makes lightning from the weather map's storms. The rate follows the cloud top (Price and Rind 1992), and the share that reaches the ground follows the cold cloud depth (Price and Rind 1993). A ground flash is a tortuous, branching channel with return strokes, lit under path tracing as an emissive light and in raster by a light at the channel. Flashes glow inside `WeatherSkyMaterial` clouds. Thunder is synthesized from the channel itself and arrives late by its distance. Scripts can call `strike()` and listen for `struck`.
- Weather: `WeatherMap3D.set_precipitation_extinction()` lets snow and rain nodes thin the air. Uniform haze drives the environment's fog, coloured by the sky. A layer near the ground becomes lit volumetric fog. Both renderers read it, and the environment is put back as it was when the last source clears.
- `SnowClimate`: a place's winter (a WGEN-style weather generator) baked over the whole terrain by `SnowCover3D.bake_climate()` through the snowpack model: snow lines where the lapse rate puts them, shaded faces keeping their snow, loaded lee slopes. `SnowCover3D.climate` keeps it as a world tier carried on by the weather; it seeds the near square and is drawn beyond it by materials and the path tracer (`snow_world_map`, `snow_world_rect`).
- `SnowCornice3D`: the cornices the world tier grows on lee crests in the right wind, drawn near the camera with collision.
- `SnowCover3D.precipitation_gradient`: more precipitation higher up.
- `SnowFall3D`: falling and blowing snow around the camera from the `SnowCover3D` and the weather, in raster and under path tracing. Flake sizes and fall speeds follow measurements of snowfall, carried by the weather map's wind with its gusts and shelter; flakes stop under roofs; each is drawn as a streak of its motion during `streak_time`. Above the threshold wind of dry snow, snow blows off the pack in a saltation layer and a drifting layer above it. `get_extinction()` and `get_visibility()` give the fog of the snowfall beyond the particles.
- `SnowCover3D.get_air_temperature_at()` and `get_snowfall_rate_at()`.
- `SnowSurface3D`: deep snow as real geometry on top of the `SnowCover3D` pack, in raster and under path tracing. Bodies in the `snow_deform` (or `grass_trample`) group press prints and tracks into it: snow compacts under them and is pushed into a rim, loaded bodies sink by Bekker's pressure-sinkage law, and a collision patch keeps them in their own tracks. New snow and wind fill tracks, settling and melt shrink them, and tracks are kept when the camera leaves and returns. `press()`, `press_box()`, `get_surface_height_at()`.
- `SnowCover3D.get_new_snow_at()`, `sample_ground_height()`, `get_update_count()`, `get_drift_factor()`.
- `TerrainGenerator3D` coast and lakes: `ocean_edges` or `sea_map` make sea that the land drains to, with a Dean-profile seabed and beaches; lakes form behind natural dams across valleys (`lake_count`, or `lakes` markers), at their spill level or lower when evaporation wins; `build_water()` creates the sea and lake surfaces (PhysXWaterSurface3D when present) and `build_river_paths()` ends rivers in them.
- `TerrainGenerator3D.get_detail_shader_code()`: the erosion detail filter's next octaves as a shader function (`terrain_detail_normal()`), its slope differentiated analytically, for gullies below the vertex spacing in the terrain material; octaves fade out by pixel footprint.
- `TerrainGenerator3D` tile erosion (`tile_erosion_enabled`): droplet hydraulic erosion with loose and bedrock layers plus thermal slides on a fine grid, in overlapping tiles cross-faded so there are no seams; deterministic, threaded. Rills and alluvial valley floors; flow and deposit maps (`get_tile_flow()`, `get_tile_deposit()`).
- `PlantSpecies.canopy_radius`, `canopy_opacity` and the `shade_range` rule: canopy species shade the ground and understorey species are placed by that shade. `VegetationField3D.get_shade_at()` returns it.
- `VegetationField3D.weather_map`: the placed canopy is written to `WeatherMap3D.canopy_map`, so snow, wind and light under trees follow the same forest as the shade rule.
- `TerrainDataMap3D.geology_source`: bakes soil depth, bare rock and scree from a `TerrainGenerator3D`; `PlantSpecies` rules `soil_depth`, `rock` and `talus` keep trees off bare rock and scree.

### Changed
- README: lightning raster shadows.
- README: lightning and thunder line.
- README: vegetation placement by geology line.
- README: precipitation haze line.
- README: snow climate and cornices lines and images.
- README: snow shelter line and image.
- README: snow sparkle line and image; cornices on milder ranges.
- README: deep snow with tracks.
- README: falling snow line, image and clip.
- README: terrain coast and lakes line and images.
- README: terrain material detail line and image.
- README: terrain tile erosion line and image.
- Blowing snow (`SnowFall3D`) also lifts a fresh surface on a settled pack.
- `TerrainDataMap3D`: rivers that list their cross-sections are only queried near their channel, so world-size maps with rivers bake about 18 times faster (same result); water surfaces always bake as a level plane, without their waves.

## build-defbd730 (2026-11-10)

### Added
- Path tracing: water caustics in three cascades (16, 64 and 256 m by default), so the swell's light bands reach far out while near lines stay as sharp. `rendering/pathtracing/caustics_cascades` (default 3; 1 is the single map).

### Changed
- README: caustic cascades line.
- README: terrain geology maps and river network; irregular crests; refreshed terrain images.

## build-f4df6168 (2026-11-10)

### Added
- Grass carpet: `GrassField3D.view_facing` (edge-on blades widen), `blade_segments` (short undercoat fields), ground tint for terrain shaders (`GrassField3D.get_ground_shader_code()`), `PlantSpecies` patches (`patch_scale`, `patch_cover`, `patch_invert`) and `visibility_range` for clover, flowers and other ground cover.
- `GrassField3D` trample field: any node in the `grass_trample` group (radius from its collision shape) lays the grass down, and it springs back over `trample_recovery` seconds; `add_trample()` for scripts.
- Spatial shader built-in `PREVIOUS_FRAME` (true while the vertex function runs for last frame's position) and render mode `alpha_motion_vectors` (a blended surface writes motion vectors in the alpha pass, blended by its alpha)
- PhysXHair3D strands write motion vectors, so TAA, FSR 2 and DLSS follow moving hair instead of smearing it
- Water: shore waves get their own heights (Rayleigh, in sets of about five bigger waves every twelve or so), so each breaks at its own place: big sets on the outer bars, small waves further in. `PhysXWaterSurface3D.shore_wave_groups` (default 1; 0 gives the old regular waves).
- `SnowCover3D`: a snowpack that follows the camera and takes its weather from `WeatherMap3D`: rain or snow by temperature and humidity, colder with altitude, new snow density by temperature, settling, albedo ageing, melt by temperature and sunlight on each slope, meltwater held and refrozen, snow sliding off steep slopes and drifting into the lee of ridges. Queries `get_depth_at()`, `get_swe_at()`, `get_runoff_at()` and more; shader globals `snow_map`, `snow_map_rect`.
- BaseMaterial3D Snow (`snow_enabled`, `snow_amount`, `snow_max_slope`, `snow_from_weather`): snow cover from the snowpack on any material, in raster and under path tracing.
- `TerrainGenerator3D`: generates mountain ranges for a whole world from tectonic uplift (painted map, Path3D ranges, noise) against stream power erosion (Cordonnier et al. 2016, Braun and Willett 2013 implicit solver), with sediment-filled basins, a critical slope, hillslope diffusion and multiple-flow-direction drainage. Deterministic per seed. Writes into Terrain3D (by name) or a `HeightMapShape3D`, re-applying a `TerrainDeformer3D`'s brushes on the new ground; exposes height, drainage area and sediment maps.
- `TerrainGenerator3D` detail: an erosion filter (Clay John 2018, Fewes 2023, Johansen 2026) carves branching gullies and spurs into the simulated ranges, computed per point so tiles join exactly; written in parallel (`detail_wavelength`, `detail_octaves`, `detail_depth`).
- Weather: falling snow no longer wets surfaces (only the rain share, `WeatherMap3D.rain_fraction()`, reaches the water film), and a snowpack's runoff does instead (`set_surface_water_source()`, fed by `SnowCover3D`). New getters `get_air_temperature()`, `get_air_humidity()`, `get_canopy_height_at()`, `get_canopy_closure_at()`.

### Changed
- Water: plunging-breaker lips build on worker threads, about a third less CPU per tick, with the same mesh and spray.
- README: grass trampling and ground cover lines; new grass images and clip.
- README: hair motion vectors line and image.
- README: Snow section.
- README: terrain erosion detail images; detail fades on crests.
- README: mountain generation erosion filter detail.
- README: Terrain section with mountain generation; deformation and data map lines moved there.
- README: shore wave groups line.

### Fixed
- `TerrainGenerator3D` detail no longer notches crests into a comb of teeth: the filter fades with the slope's coherence where opposite slopes meet. New `sample_heights()` returns the final ground on a grid, filled in parallel.

## build-13a222ec (2026-11-10)

### Added
- PhysXHair3D `volume_enabled` (on), `volume_friction`, `volume_stiffness`: strands push and drag on each other through a density and velocity grid (Petrovic et al. 2005), so hair keeps its volume and moves as a mass instead of packing flat

### Changed
- README: cloud reprojection line.
- README: Clouds section split out of Weather.
- README: hair volume line and image.

## build-7eb6a91b (2026-11-10)

### Added
- Sky shaders: `half_res_reprojection` render mode. The half resolution pass is drawn a sixteenth at a time and resolved at full resolution, as Nubis does. `WeatherSkyMaterial.cloud_reprojection` is on by default: full-resolution clouds for a quarter of the marching.
- `GrassField3D`: procedural grass around the camera, blades seeded by world position and grouped in clumps, rules over a `TerrainDataMap3D`, LOD by rank, wind from `WeatherMap3D` and wetness from the weather map; visible to the path tracer.
- Path tracer: light reuse across pixels and frames (`rendering/pathtracing/light_reuse`, ReSTIR DI, off by default): +1.2 dB at 1 spp with hundreds of overlapping lights.
- BaseMaterial3D Wetness (`wetness_enabled`, `wetness_porosity`, `wetness_amount`, `wetness_from_weather`): surfaces darken and turn glossier when the weather map is wet (Lagarde 2013), in raster and under path tracing.
- `TerrainDataMap3D`: baked terrain analysis maps for placement and materials: slope, aspect, curvature, flow accumulation, wetness index, water depth and signed distance to water, as CPU queries and shader globals.
- Vegetation placement: `PlantSpecies` (meshes, spacing, footprint, rules on slope, height, curvature, wetness, water depth and distance), `Biome` (species in priority order) and `VegetationField3D` (tiled Poisson-disk placement over a `TerrainDataMap3D`, one MultiMesh per mesh per tile).

### Changed
- README: Vegetation grass line, image and clip.
- README: light reuse (ReSTIR DI) line.
- README: Vegetation plant placement line and image.
- README: Vegetation terrain data maps line and image; terrain analysis papers in docs/REFERENCES.md.
- README: wet surfaces material line and image.

### Fixed
- Shaders using `WeatherMap3D.get_wind_shader_code()` compile without a WeatherMap3D in the scene (the wind globals are declared as project settings), and `weather_wind()` returns no wind there.

## build-950721c5 (2026-11-10)

### Added
- Weather: wind near the ground. WeatherMap3D shelters the wind inside plant canopies (Cionco's profile; `add_canopy()`, `canopy_map`) and in the lee of obstacles (`add_shelter_box()`, the `weather_shelter` group), and carries gust patches of a few metres across fields (`gust_patch_size`, `gust_patch_strength`); `get_wind_shader_code()` gives shaders the same wind as `get_wind_at()` (#212)
- `MultiMesh.bones_per_instance`: consecutive records skin one instance (instanced skinning with a `use_particle_trails` material), in Forward+, Mobile and the path tracer, for wind on many plants without a Skeleton3D each.

### Fixed
- Particle trails under path tracing: only the first trail was captured.

### Changed
- README: wind near the ground line; canopy and shelter wind papers in docs/REFERENCES.md.
- README: Vegetation instance bones line and image.

## build-309945bb (2026-11-10)

### Added
- Water: plunging breakers throw a lip of water along a ballistic path off the crest (Thurey et al. 2007) and spray where it is thin and where it lands (Ihmsen et al. 2012); `shore_spray`, `shore_spray_amount`, `get_breaker_stats()`
- `RenderingServer.multimesh_mark_buffer_rd_changed()`: MultiMesh records written by a compute shader now reach the AABB, motion vectors and the path tracer (merged at once, per-instance records after an asynchronous readback).

### Fixed
- Path tracing: a malformed format string in the material buffer warning
- Path tracing: a MultiMesh under the merge cap kept its first records after `multimesh_set_buffer()` or `multimesh_instance_set_*()` when motion vectors were off.

### Changed
- README: hair body collision line and image.
- README: fresh hair wind clip with sharp raster strands.
- README: plunging breakers line and image; breaking-wave papers in docs/REFERENCES.md.
- README: Vegetation section, GPU-placed instances.

## build-16937fed (2026-11-10)

### Added
- PhysXHair3D `collision_body`: strands collide with a body mesh (skinned or not) through a signed distance field built on the GPU every frame, as AMD TressFX; `collision_cell_size` sets its resolution

### Changed
- README: hair distance LOD line; raster hair images replaced with sharp strands.

## build-b95bf5f6 (2026-11-10)

### Added
- PhysXHair3D distance LOD (`lod_enabled`, `lod_start_distance`, `lod_end_distance`, `lod_strand_ratio`): far away the rasterizer draws a random share of the strands, widened to keep the hair's opacity, as TressFX; simulation and path tracing keep every strand

### Fixed
- Raster strand hair measured its pixel size with the wrong sign and drew every strand as a 2 cm ribbon: strands are now sharp and much cheaper to draw

## build-eb40e5d1 (2026-11-10)

### Fixed
- Path tracing works again: the light buffer declarations lost their semicolons in the cloud shadow change, so the path tracer's shaders failed to compile and every view fell back to raster.

### Changed
- README: raster hair shading

## build-62ff210c (2026-11-10)

### Added
- PhysXHair3D `hair_shading` (on by default): raster strands are lit with the Marschner hair model as Unreal Engine evaluates it, with multiple scattering, and let part of the light through in shadow maps, so the side away from the light is lit through the hair instead of falling black

### Changed
- README: weather clouds, cloud shadows, sun projector; weather sources in docs/REFERENCES.md

## build-b08716a5 (2026-11-10)

### Added
- DirectionalLight3D projector: `light_projector` now works on directional lights, projected along the light over `projector_size` and `projector_offset` metres, in raster (Forward+, Mobile) and in path traced sun light alike (#207).
- Weather clouds: `WeatherMap3D` cloud layer (`cloud_base_height`, `cloud_thickness`, `cloud_density`, `cloud_shape_scale`) shaped by Nubis-style 3D noise from the map's cover, type and storms, with cloud shadows baked onto `sun_light` in the background, and `get_cloud_density_at()` and `get_sun_visibility_at()` (#207).
- `WeatherSkyMaterial`: the physical sky with raymarched clouds (energy-conserving steps, two-lobe phase, Wrenninge octaves, two-stream diffuse light) drawn at half resolution, seen by path traced camera and bounce rays (#207).

## build-b28cdd3d (2026-11-10)

### Changed
- README: Weather section

### Added
- WeatherMap3D (new weather module): one weather state across the world, following the camera. Per cell: mean wind on the log law with Kaimal gusts (IEC 61400-1, frozen turbulence), cloud cover and type, rain rate, and the water rain leaves on surfaces (a film, then puddles that drain and dry by Penman evaporation). Storms drift with the wind aloft and bring a rain core and a downburst outflow. Published to every shader as global uniforms (weather_wind_map, weather_state_map, weather_map_rect, weather_gusts), raster and path traced (#206)
- PhysXWaterSurface3D follow_weather: the sea takes its wind from the weather map, building up over the Shore Protection Manual's growth time for its fetch (#206)
- PhysXCloth3D and PhysXHair3D weather_wind: cloth and hair move in the weather map's wind and gusts (#206)

## build-e70d586b (2026-11-10)

### Changed
- README: sorted raster strands
- README: shore run-up, curling breakers, whitecaps, mesh detail
- PhysXWaterSurface3D: the swash runs each breaking shore wave up the sand, as far as the Stockdon run-up for the slope; shore wave crests are sharper and troughs flatter as they break (#205)
- PhysXWaterSurface3D: whitecaps also where the wave cascades add up (Jacobian of the summed waves); the water material reads the cascades once per pixel for normals and foam (about 25% less fragment work), and the GPU profiler labels the water passes (#205)

### Added
- PhysXWaterSurface3D shore_wave_curl: plunging breakers curl over on beaches whose slope makes them plunge (surf similarity number), and mesh_detail for a finer water mesh (#205)

### Fixed
- PhysXWaterSurface3D: with step_mode per frame the swash now follows the shore waves (#205)

## build-573849e9 (2026-11-10)

### Changed
- Raster strand hair is alpha blended (TressFX coverage) and sorted far to near on the GPU every frame, so it is smooth without TAA or MSAA; shadow maps keep the coverage as a share of texels
- README: raster strands, IN_PATH_TRACER

## build-56f1940b (2026-11-10)

### Added
- Strand hair in raster drawn as AMD TressFX does: camera-facing ribbons widened to at least about 0.7 px with coverage opacity (hashed; smooth with TAA or MSAA), and the same coverage in shadow maps so hair shadows itself; path tracing keeps real-width strands
- IN_PATH_TRACER spatial shader built-in: true while the path tracer captures or shades the geometry, false in raster

### Changed
- README: Hair section (shading, grooms, TressFX simulation, shader outputs); TressFX in References

## build-4975e792 (2026-11-09)

### Changed
- PhysXHair3D's solver is now a port of AMD TressFX 4.1's (MIT): two pinned root points, damped Verlet toward the air's velocity, global shape over a range, velocity shock propagation, iterated local shape and length constraints, collisions that stop the point, speed clamp. New properties global_stiffness, global_range, local_stiffness, local_iterations, length_iterations, vsp_coeff, vsp_accel_threshold, max_speed (TressFX defaults); root_follow, tip_follow, follow_range, shape_stiffness, length_damping, air_drag, shape_damping, inertia_scale and inertia_limit removed

## build-fa54fb14 (2026-11-09)

### Changed
- PhysXHair3D moves like hair: air drag from fibre physics with wind in m/s and carried turbulence, guide strands with follow strands (moves in clumps, simulates a tenth), inertia scale and limit, damped shape spring

## build-cd4f28ce (2026-11-09)

### Changed
- PhysXHair3D: the pull toward the groomed pose holds only the strand's first follow_range (0.3) from the root, so hair swings and blows freely below the scalp

## build-bdcf0b67 (2026-11-09)

### Fixed
- Path tracing: custom shaders' render modes hair_strands, hair_cards and sss_mode_skin now reach the path tracer (strands shaded as a dense shell, near black)

## build-eded33cb (2026-11-09)

### Added
- Moving strand hair: PhysXHair3D simulates a HairGroom's strands on the GPU (follow-the-leader with shape constraints, wind, collision spheres) and draws them as path traced hair fibres; shaders can shade as hair with HAIR, HAIR_ABSORPTION and HAIR_ROUGHNESS
- PhysXWaterSurface3D shore_waves: swell that turns with the seabed, grows in the shallows and breaks on the beach as white bores (shore_wave_height, shore_wave_period, shore_wave_direction) (#197)
- PhysXRiver3D living waterline: the river edge laps, is ragged and carries a thin foam band (edge_lap_height, edge_relief, edge_foam) (#197)

### Changed
- README: moving strand hair
- README: shore waves, living waterline

## build-09874cea (2026-11-09)

### Added
- Strand hair: HairGroom (strands grown on a scalp mesh, or read from a HAIR file) drawn by HairMesh as crossed strips; BaseMaterial3D Hair direction Strands, where the path tracer shades each strand from where on the fibre the ray lands (#196)

### Changed
- README: ocean swell
- README: strand hair

## build-56219800 (2026-11-09)

### Added
- PhysXWaterSurface3D wave_cascades and wave_cascade_ratio: up to four FFT tiles of growing size, each with its own band of the spectrum, so open water gets tall swell under the chop without visible tiling (#195)

### Changed
- PhysXWaterSurface3D's wave spectrum is now TMA (JONSWAP in finite depth): shallow `depth` takes energy out of the long waves (#195)

## build-995d5696 (2026-11-09)

### Changed
- README: waterfalls; rivers as a sub-list

### Added
- PhysXRiver3D waterfalls: a drop of at least fall_min_height that the water can clear becomes a free fall from the lip, as a falling sheet that thins, whitens and breaks up as it falls, with a boiling plunge pool, spray (fall_spray) and mist on the scene's Flow (fall_mist); get_waterfalls() (#194)

## build-60c96101 (2026-11-09)

### Changed
- README: river joins

### Added
- PhysXRiver3D mouth_target: rivers join lakes, the sea and other rivers. The river ponds back to the water's level and fades into it, its outflow spreads into a lake or the sea as a plume (PhysXWaterSurface3D.set_inflow), and a tributary's discharge adds to the main river below the join (#193)

## build-b69095d3 (2026-11-09)

### Added
- BaseMaterial3D Hair: hair fibre scattering in the path tracer (Chiang et al. 2016: white highlight, light through the fibres, coloured second highlight), colour from the albedo or from melanin, a mask for characters whose hair shares one material, strands running from a crown point or along the UVs, shells or cards; an anisotropic highlight across the strands in raster; setting rendering/pathtracing/hair (#191)
- PhysXRiver3D live window: the sea's shallow-water solver runs on a square round the camera, fed the river's depth and flow, so rocks shed eddies and a meandering wake with live foam and floaters swirl in them (live_flow) (#192)

### Changed
- README: hair line and image
- README: river live flow

## build-8c6c8958 (2026-11-09)

### Changed
- README: rivers round rocks
- README: subsurface scattering line and image
- README: terrain deformation line

### Added
- PhysXRiver3D: the current parts round rocks (a diffusive-wave stream function solved over the river), with white water on each rock and trailing behind it; obstacle_collision_mask finds rocks for carving rivers (#190)
- Path tracing: subsurface scattering as a random walk inside the mesh (Cycles' method), for BaseMaterial3D subsurface scattering and `SSS_STRENGTH`; radius set by `rendering/pathtracing/subsurface_scattering_scale`, toggle `rendering/pathtracing/subsurface_scattering` (#189).
- `TerrainDeformer3D`: non-destructive height brushes over a heightfield ground (Unreal-style edit layers). Keeps and saves the base heights under every brush, composites the stack in order (lower, raise, flatten, add, blended by each brush's mask) and writes only changed vertices, so moving or removing a brush restores the ground. Grounds: a Terrain3D node, called by name and never bundled (edited regions re-uploaded and saved, collision rebuilt), or a `HeightMapShape3D` with an optional mesh rebuilt from the same heights. `base_height_at()` gives brushes such as `PhysXRiver3D` the uncarved ground.
- `TerrainBrush3D`: circle or rectangle brush, flat or bowl, with a soft edge, for craters, plots and road beds.

### Fixed
- `test_render_raytracing_capture.cpp` compiles with GCC (a doctest `CHECK` on a bitwise and).

## build-bae7c3f5 (2026-11-09)

### Changed
- README: river carve option
- README: trimmed; water and material media in one collapsed block each (#188)
- README: camera under water line, image and clip (#186)

### Added
- PhysXRiver3D carve: the river designs its own channel (cut through rises, deeper on the outside of bends) and offers it as height brushes for a terrain deformer, reading the uncarved ground from base_height_source (#187)

## build-65a22988 (2026-11-09)

### Changed
- README: rivers line and image (#184)
- Path tracing: camera rays start at the near plane, as raster clips, and a ray that misses everything inside clear water is absorbed (#185).

### Added
- PhysXRiver3D: a river drawn as a path, sitting on the measured ground at Manning's depth for its discharge, never running uphill, falling as cascades, fastest over its deep middle, with white water below falls and rapids; PhysXBuoyancy3D floats bodies on it (#183)
- Camera under water: the path tracer starts each pixel's camera ray in the medium found above its near plane point, so the water fogs, scatters and bends the view up through the surface; `PhysXWaterSurface3D.underwater_enabled` does the same in raster (depth fog with the path traced medium, the image split at the water line, Snell's window and total internal reflection from below) (#185).

## build-79507dea (2026-11-09)

### Fixed
- Path tracing: shaders that move vertices in vertex() get their varyings, UV and COLOR from the rest pose at a hit, as in raster, instead of from the already moved hit point (#169, #182).

### Removed
- PhysXWaterSurface3D: the path-traced shader no longer inverts its own wave displacement; the engine now gives it the rest pose (#182).

### Changed
- README: white water line and clip (#180)

## build-60ea3312 (2026-11-09)

### Added
- PhysXWaterSurface3D flow_foam: the live flow makes white water where it shears (lines trailing rocks, eddies) and runs supercritical (chutes, rapids), carried downstream and fading over flow_foam_persistence (#179)

### Changed
- README: live flow line and clip (#178)

## build-80024163 (2026-11-09)

### Added
- PhysXWaterSurface3D live_flow: the simulated square solves the shallow-water equations on top of the baked current, so rocks and banks shed wakes and eddies that the surface, sample_flow() and floaters follow; wall_friction sets how readily they form (#177)

## build-22be36b8 (2026-11-09)

### Added
- Shader outputs SCATTERING and SCATTERING_ANISOTROPY: a shader-defined medium (IOR + ABSORPTION) can scatter light under path tracing; PhysXWaterSurface3D uses them so deep water reads blue (#172)
- PhysXWaterSurface3D current: water flows round rocks and along the shore (solved from the seabed), waves and foam are carried with it, sample_flow() returns it, and PhysXBuoyancy3D drags floaters downstream (#175)

### Fixed
- Path-traced caustics fade out at the edge of their area instead of drawing a dark line on the seabed (#172)

### Changed
- README: currents line and clip (#176)
- README: shader SCATTERING and deep-water scattering in the Water lines (#173)
- README: path-traced ocean line and image (#171)

## build-3620d951 (2026-11-09)

### Added
- Shader outputs SCATTERING and SCATTERING_ANISOTROPY: a shader-defined medium (IOR + ABSORPTION) can scatter light under path tracing; PhysXWaterSurface3D uses them so deep water reads blue (#172)
- PhysXWaterSurface3D current: water flows round rocks and along the shore (solved from the seabed), waves and foam are carried with it, sample_flow() returns it, and PhysXBuoyancy3D drags floaters downstream (#175)

### Fixed
- Path-traced caustics fade out at the edge of their area instead of drawing a dark line on the seabed (#172)

### Changed
- README: shader SCATTERING and deep-water scattering in the Water lines (#173)
- README: path-traced ocean line and image (#171)

## build-458afd8b (2026-11-09)

### Added
- PhysXWaterSurface3D is real water under path tracing: light bends through the waves, the water tints with depth and sun caustics land on the seabed; raster look unchanged (#170)

### Fixed
- Path tracing takes a shader's unshaded and fog_disabled render modes from its path-traced variant (#170)

### Changed
- README: caustics line and image (#167)

## build-7eae6464 (2026-11-09)

### Added
- Water caustics: the path tracer gathers sunlight through rippled water into bright moving lines on the floor below, from normal maps and shader normals alike, with a photon map from the first directional light around the point the camera looks at. Settings `rendering/pathtracing/caustics` and `rendering/pathtracing/caustics_area` (#166)

### Changed
- README: call the fork Berlenga throughout, links to the renamed repo, title icon, independence note (#165)
- README: murky water line and image (#164)

## build-9d094a32 (2026-11-09)

### Changed
- The fork is named Berlenga in the window title, About box and startup header; the executables, data folders and Vulkan engine name stay Godot's.
- The editor and Project Manager use the Berlenga icon (window, Windows executable, macOS bundle, Linux desktop entry); exported projects keep the neutral default icon.
- README: the fork is named Berlenga (#162)
- README: water gets its own section (#161)
- README: refraction line and water image (#160)

### Added
- Murky water: Transmission media scatter light with `transmission_scatter_strength`, `transmission_scatter_color` and `transmission_scatter_anisotropy` (glTF draft `KHR_materials_scatter`, volumetric mode, imported and exported). The path tracer draws collisions inside the medium and lights each from every light; the rasterizer shows the scattered colour in the share the depth hides. Shaders bound a medium with the new path-traced outputs `IOR` and `ABSORPTION` (#163)

## build-50273c52 (2026-11-09)

### Added
- Transmission bounds a medium when `transmission_thin_walled` is off: `transmission_ior`, `transmission_attenuation_color` and `transmission_attenuation_distance` (glTF `KHR_materials_volume` and `KHR_materials_ior`, imported and exported). The path tracer refracts rays into and out of it with total internal reflection and absorbs every ray inside it (Beer-Lambert), shadow rays included, so water darkens and tints with depth; the rasterizer refracts the screen read by the IOR and tints it by the depth behind. Setting `rendering/pathtracing/refraction` (#159)
- Design note on refraction and a water medium in the path tracer (#158).

## build-40b63b1b (2026-11-09)

### Added
- Path tracing reads the clearcoat, back light and transmission textures, and shaders can write `TRANSMISSION`; shaders writing `TRANSMISSION` or `BACKLIGHT` pass light into their shadows (#155).

### Fixed
- Path-traced shadows of Transmission and Refraction materials let the tinted light through instead of blocking it (#155).

### Changed
- README: layer textures and shader TRANSMISSION in the material lines, with an image (#156)
- README: summary section and transmission, back lighting and clearcoat images (#154)
- README: transmission image retaken with glass shadows that pass light (#157)

## build-effa664d (2026-11-09)

### Added
- `PhysXCloth3D.tear_factor`: cloth tears by itself where it is stretched past this multiple of its rest length, splitting vertices so the rip runs across it; `torn` signal, texture coordinates on generated grids and source meshes, project setting `physics/physx_3d/cloth/tearing`.
- Design note on clearcoat and thin transmission in the path tracer (#150).
- Path-traced back lighting: BaseMaterial3D back light, bounce light through the surface, `rendering/pathtracing/back_lighting` (#152).
- Path-traced clearcoat matching the rasterizer, `rendering/pathtracing/clearcoat` (#151).
- Materials test scene, `docs/bench/materials` (#151).
- BaseMaterial3D Transmission section: thin glass in raster (screen read) and the path tracer, tinted shadows, glTF `KHR_materials_transmission`, `rendering/pathtracing/transmission` (#153).
- Path tracer: Refraction-enabled materials pass `1 - alpha` of the light through (#153).
- Path tracer: back-lit surfaces let coloured light into their shadows (#153).

### Fixed
- Path tracer: lights behind a back-lit surface no longer shadowed by the surface itself (#152).

### Changed
- README: the cloth tearing clip is collapsed, so one GIF plays by default (#149).
- README: cloth tearing line and clip in the Physics section (#148).

## build-73a3e160 (2026-11-08)

### Added
- Persistent instances also keep the per-record instances of large MultiMeshes until a record changes (#147).
- The open-world test scene can place its objects as MultiMesh tiles (`--multimesh=M`) and change records each frame (`--mmmove=N`) (#147).

## build-bd7ad4eb (2026-11-08)

### Changed
- The open-world test scene also prints the CPU render and frame setup times (#143).

### Added
- Design note on path tracing instanced forests: MultiMesh records in persistent slots, chunked forests, partitioned TLAS (#145).

### Fixed
- PhysXCloth3D: a generated grid now faces +Z as documented, and cloth normals follow the front face, so two-sided cloth is lit on the side the light falls on in raster and path tracing.

## build-35438dbd (2026-11-08)

### Changed
- Path tracer: motion vectors age out only on objects that moved, instead of visiting every listed object each frame (#139).
- Path tracer: the per-object check of persistent instances runs on the worker threads (#140).
- README: an Open worlds section with the large-world settings, a ready-to-paste project.godot block and the open-world test scene (#141).

## build-28640b78 (2026-11-08)

### Fixed
- Path tracer: `rt_vertex_dynamic` surfaces are recaptured every frame. PhysX skinned cloth no longer traces as a stale first capture (a coat left crumpled, or missing, while the raster image is right) (#138).

### Changed
- README: opacity micromaps listed under Large worlds (#137).

## build-61af2b42 (2026-11-08)

### Added
- Path tracer: opacity micromaps for alpha-scissor StandardMaterial3D surfaces (Vulkan `VK_EXT_opacity_micromap`), baked on the GPU on first trace so rays skip cut-out texels and accept solid ones without the any-hit shader; same image, opt-in with `rendering/pathtracing/opacity_micromaps` (off by default).

## build-e7f15277 (2026-11-08)

### Changed
- Path tracer: with persistent instances, the TLASes keep their instances on the GPU and each build writes only the changed ones (#135).
- Path tracer: persistent instances prefetch the instances and their slots ahead of the per-frame check, about a third less time in it (#136).
- Path tracer: the raster sun shadow casters are no longer culled while path tracing, which never draws those shadow maps (#134).

## build-8cfe788f (2026-11-08)

### Added
- Open-world bench project in `docs/bench/open_world`: rocks, trees and blocks over 2 km for path tracer timing and memory (#130).
- Research note `docs/ideas/persistent-instances.md`: persistent ray tracing instances and partitioned TLAS, from the 4090 measurements (#132).
- Path tracer: persistent instance slots (`rendering/pathtracing/persistent_instances`, off by default): unchanged objects skip the per-frame TLAS work (#133).
- README: PhysX clip (cloth, Blast destruction, rigid bodies, Flow smoke) and its test scene, `--shot=physx` in `docs/media/showcase` (#PR).
- Path tracer: simulated gas. The PhysX Flow volume nearest the camera is traced as a participating medium (delta tracking, ratio-tracked shadows, Henyey-Greenstein phase, temperature emission). Setting `rendering/pathtracing/simulated_gas` (#128).
- PhysXCloth3D.release_pins(): lets pinned vertices go without resetting the cloth, so an edge can tear free (#128).
- PhysXCloth3D.tear(): cuts the cloth along a line so it rips apart (CPU solver) (#128).
- PhysXFlowEmitter3D: an emitter with no smoke, fuel, burn or heat only pushes air, for wind on the gas; it no longer cools the gas it passes (#128).

### Changed
- README: about a third shorter; open-world summary folded into the feature list, one line per feature, shorter comparison captions (#129).
- README: trimmed to one short line per feature with its setting; papers moved to `docs/REFERENCES.md` (#131).

## build-384f62e7 (2026-11-08)

### Added
- Local exposure from a bilateral grid (`rendering/camera/auto_exposure/local_highlight_contrast`, `local_shadow_contrast`), off by default (#127).

## build-e071b5eb (2026-11-08)

### Added
- Histogram auto exposure metering (`rendering/camera/auto_exposure/metering`) and a dark-scene key (`rendering/camera/auto_exposure/dark_scene_luminance`), both off by default (#126).

### Fixed
- Auto exposure overshooting when a frame is longer than the adaptation time (#126).

## build-f7c2227f (2026-11-08)

### Added
- `rendering/pathtracing/cull_max_distance` and `rendering/pathtracing/cull_min_size`: optional distance and size limits for geometry outside the camera view in the path tracer (#125).

## build-ccfb311a (2026-11-08)

### Added
- Research note `docs/ideas/exposure.md`: auto exposure for dark scenes under path tracing (histogram metering, luminance-dependent key, exposure compensation curve, local exposure) and what the fork should take (#116).
- Project setting `rendering/pathtracing/emissive_lights` (default on) to turn off sampling emissive surfaces as lights (#115).
- Research note docs/ideas/open-world-geometry.md: RT LOD, Mega Geometry, partitioned TLAS and streaming, and the order to build them (#123).
- PhysX 5 physics engine (Windows x64, Linux x86_64), selectable per project next to Jolt, with cloth, skinned cloth, Blast destruction, Flow smoke and fire, ocean water and particle fluids; cloth, destruction, smoke and water also work with Jolt (#113).
- README: on and off comparisons for emissive lights, light visibility memory and the radiance cache, with their test scenes in `docs/media/light-selection` (#118).
- `rendering/pathtracing/mesh_lod`: static meshes trace at the LOD the rasterizer draws them at, cutting acceleration-structure memory for far geometry (#124).

### Changed
- Changelog entries are files in `changelog.d/`, one per pull request, gathered by the release, so a release made while a pull request is open no longer misplaces its entry; lines under Unreleased in CHANGELOG.md still work. The release's changelog commit retries when main moves meanwhile.
- COPYRIGHT.txt: notices for V-HACD and Boost, which ship inside the Blast authoring library in Windows and Linux x86_64 builds (#117).
- README: a note on the images: raw path tracer output, almost all CPU-rendered, without a denoiser or Ray Reconstruction (#122).
- README: what the fork does for open-world games and what comes next for them (#121).
- README: comparison captions explain what to look at, the emissive lights pair is a brightened close-up, and the many lights section shows its image (#120).

### Fixed
- Path tracing stays exact far from the world origin: it traces relative to the camera's cell on a 1024 m grid (`rendering/pathtracing/relative_origin_grid`, 0 = absolute), and ray origins clear surfaces by a few float steps of the largest coordinate, so shadows, reflections and contact points no longer break up kilometres out (#119).

## build-350c2073 (2026-11-08)

### Added
- Research note `docs/ideas/exposure.md`: auto exposure for dark scenes under path tracing (histogram metering, luminance-dependent key, exposure compensation curve, local exposure) and what the fork should take (#116).
- Project setting `rendering/pathtracing/emissive_lights` (default on) to turn off sampling emissive surfaces as lights (#115).
- PhysX 5 physics engine (Windows x64, Linux x86_64), selectable per project next to Jolt, with cloth, skinned cloth, Blast destruction, Flow smoke and fire, ocean water and particle fluids; cloth, destruction, smoke and water also work with Jolt (#113).
- README: on and off comparisons for emissive lights, light visibility memory and the radiance cache, with their test scenes in `docs/media/light-selection` (#118).

### Changed
- Changelog entries are files in `changelog.d/`, one per pull request, gathered by the release, so a release made while a pull request is open no longer misplaces its entry; lines under Unreleased in CHANGELOG.md still work. The release's changelog commit retries when main moves meanwhile.
- COPYRIGHT.txt: notices for V-HACD and Boost, which ship inside the Blast authoring library in Windows and Linux x86_64 builds (#117).

### Fixed
- Path tracing stays exact far from the world origin: it traces relative to the camera's cell on a 1024 m grid (`rendering/pathtracing/relative_origin_grid`, 0 = absolute), and ray origins clear surfaces by a few float steps of the largest coordinate, so shadows, reflections and contact points no longer break up kilometres out (#119).

## build-30bb7182 (2026-11-08)

### Added
- README: texture filtering comparison re-rendered on an RTX 4090 with the anisotropic filtering fix (#108).

### Changed
- Path tracer: the light visibility memory learns from about 65536 pixels a frame (at most one in four) instead of all of them. On an RTX 4090 at 1080p it cost 8 to 12 ms of a 17 ms frame, mostly contended compare-and-swap updates; quality at 480x270 is unchanged (26.05 vs 26.01 dB) (#114).

## build-5e22cf31 (2026-11-08)

### Changed
- README: DLSS Ray Reconstruction checked with the DLSS 4.5 DLLs (310.5) on an RTX 4090 (#112).

### Fixed
- Path tracer: color backgrounds (Background mode Custom Color or Clear Color) show behind the scene as in raster; camera rays that missed read the empty radiance map and came out black (#111).
- Release workflow: only commits on main are published as releases; a run on any other branch builds the zips as workflow artifacts only. build-3c75a9b9 was a test build of an unmerged branch published by mistake.

## build-3c75a9b9 (2026-11-08)

Test build of an unmerged branch, published by mistake and deleted. It was not a build of main.

## build-5437261e (2026-11-08)

### Added
- Path tracer: radiance cache. Rough surfaces learn, in hashed world-space cells sized by distance from the camera, the light they send back (own lighting and further bounces); a path that bounces onto one reads the cell and ends. One pixel in eight trains it each frame. Test streets at 4 bounces, equal render time: 25.4 to 27.1 dB and 20.1 to 21.1 dB. Off under environment fog. Setting `rendering/pathtracing/radiance_cache` (#110).
- README: side-by-side comparisons with NVIDIA-RTX/godot (many lights, glass shadows, texture filtering) and the test scenes that render them, in `docs/media` (#106).
- Path tracer: emissive surfaces as lights. Opaque StandardMaterial3D surfaces that emit (up to 1024 a frame, the strongest at the camera) get a light sample per shaded point: one picked by estimated power, then a triangle and a point on it, with the emission texture read there; bounce rays that hit them are weighed by multiple importance sampling (power heuristic). Sides follow the material's culling. Test street lit by signs at 4 spp: 21.2 to 24.0 dB, brightness within 0.1% of before at 1024 spp (#105).
- Path tracer: light visibility memory. Each part of the scene remembers which lights lit it lately; light selection draws half its candidates from those and weights the rest by how often they were blocked, so hidden lamps and a roofed-over sun stop taking samples. Test city street at 4 spp: 19.0 to 25.3 dB (direct light alone 21.8 to 33.0 dB); open street 17.8 to 20.1 dB. Off: `rendering/pathtracing/light_visibility_memory` (#104).
- Research note `docs/ideas/physx.md`: research pass (Arkham PhysX/APEX, Unreal Chaos destruction and cloth, heterogeneous volumes, volume path tracing papers, DLSS RR and volumes), which module features work with Jolt, and the design for path-traced smoke, cloth and props (#103).
- Research note `docs/ideas/witcher3-remaster.md`: what The Witcher 3 Remastered's path tracer suggests for the fork (ReSTIR reuse for many lights, DLSS 4.5 RR, hair fallback, exposure in dark scenes, streaming ahead of the camera) (#99).
- Research note `docs/ideas/other-engines.md`: what Unreal's MegaLights, Assassin's Creed Shadows, Doom: The Dark Ages, Alan Wake 2 and Star Wars Outlaws suggest for the fork (visibility-aware light selection, camera-following radiance cache, open-world BLAS streaming, foliage opacity test) (#100).
- Research note `docs/ideas/water.md`: rivers, waterfalls, lakes and ocean in Crimson Desert, Unreal's Water plugin, Fluid Flux and Horizon Forbidden West, and what the fork could take (flow-mapped spline rivers, FFT ocean, water medium in the path tracer, caustics) (#101).
- Research note `docs/ideas/weather.md`: clouds (Nubis), sky (Hillaire), wind, wetness, snow, fog and lightning for an open world, and how each fits the path tracer (#102).

### Changed
- Path tracer: the light grid follows the camera (256 m each way), so lights spread over a large world no longer coarsen its cells; lights reaching past it still light points outside it. A street of 460 lamps with 2000 more over 10 km: 11.7 dB to 17.8 dB at 4 spp, same as the street alone (#98).

### Fixed
- Path tracer: materials set to an anisotropic texture filter are now filtered anisotropically, and nearest-filter materials point sampled, as in raster. The filter never reached the path tracer, so grazing floors blurred in the middle distance (#108).
- Fog, sky, particle and texture blit shaders no longer fail to compile when two of them compile at once on the main and rendering threads (separate rendering thread) (#96).

## build-a3c71eda (2026-11-06)

### Added
- Research notes: one short attribution rule; outside projects are credited in the README References (#92).
- Research note `docs/ideas/physx.md`: PhysX 5 physics server module (uno1982/godot) assessed for later: features, licences, GPU sync cost under path tracing, Flow gas not traced, platforms, CI cost (#91).
- Research note `docs/ideas/valence-engine-rtx-takeaways.md`: RTX 4090 extension check (no linear swept spheres; cluster AS, partitioned TLAS and opacity micromaps present) (#90).
- Research note `docs/ideas/godot-rtx-forks-survey.md`: what other Godot RTX forks add and what is worth taking, with attribution (#89).
- Research note `docs/ideas/valence-engine-rtx-takeaways.md`: general engine fixes worth taking (index variants, pipeline precompile, blend shapes, Jolt cast_motion, render graph barriers) and how anything taken from it is attributed (#88).
- Research note `docs/ideas/valence-engine-rtx-takeaways.md`: open-world additions (strand hair, subdivision, sky sampling, water medium, subsurface) (#87).
- Research note `docs/ideas/valence-engine-rtx-takeaways.md`: how valence-engine-rtx implements light trees, emissive lights, material lobes, opacity micromaps, cluster LOD and partitioned TLAS, with the measured traps, for later reimplementation (#86).
- Research note `docs/ideas/valence-engine-rtx.md`: ranking of its features for a large open world (cluster LOD, partitioned TLAS, streaming, light tree) (#85).
- Research note `docs/ideas/valence-engine-rtx.md`: assessment of another NVIDIA path tracer fork and which of its features to reimplement here (#84).
- Research note `docs/ideas/metal-path-tracing.md`: assessment of a Metal (macOS) path tracing port and how it would fit this fork (#83).
- Path tracer: a new pipeline variant (path tracing turned on, a samples, bounces or denoiser change) builds on a worker thread; meanwhile the view keeps tracing with the previous variant, or draws raster for those frames, instead of stalling.
- README: NVIDIA-RTX/godot credited in the References.
- Path tracer: compiled shader stages are cached on disk and shared between settings that differ only in samples or bounces, so a second launch or a samples change skips the shader compile.
- Release workflow: a `build_only` run builds any branch and keeps the zips as workflow artifacts, without publishing a release.

### Changed
- Rebased on NVIDIA-RTX/godot of 2 November 2026: path traced transparency (on by default, `rendering/pathtracing/max_transparency_layers`), traced particles, decals and volumetric fog shadows, shadow groups, dynamic BLAS budgets, asynchronous pipeline compilation (`get_rendering_not_ready_reasons()`). Where NVIDIA now covers a fork change (orthographic rays, triplanar, UV2 for custom shaders, MultiMesh motion, BLAS lifetime, traced fog) the fork uses NVIDIA's.
- Kept on top: the 4096-light grid with resampled light selection, ray-cone texture filtering, emission in the Ray Reconstruction guide, frame generation fixes, device fault reports, storage image formats. With `max_transparency_layers` 0 transparents use the fork's raster layer over Ray Reconstruction with the traced light cache, while reflections and refractions still trace them.

### Fixed
- Path tracer: transparent surfaces filter shadow rays by their coverage instead of a random coin flip, so clear glass casts an even, light shadow without blotches (#94).
- DLSS: resources are tagged for the frame being rendered, so Ray Reconstruction, Super Resolution and NIS work with the separate rendering thread.
- DLSS: the render size clamp leaves a size that a Ray Reconstruction mode accepts, so a driver override that pins Super Resolution no longer shrinks a path-traced view; a failed Ray Reconstruction evaluate names the inputs it was given.
- Release retry with immutable releases: while a build waits for a runner the release stays a draft, and is published once the retry has added its zip (or after the third attempt) (#82).
- Release retry: its job had five minutes, all spent waiting before the re-run (#81).

## build-3b0494b5 (2026-11-05)

### Fixed
- A release build that GitHub found no runner for (macOS when hosted capacity is short) is retried automatically, and the re-run adds its zip to the existing release instead of failing (#80).

### Changed
- Release notes list the downloads in a table: one row per build with its link and the zip's SHA-256; the executables' hashes are in a collapsed section (#80).

## build-ad774282 (2026-11-05)

### Added
- Path tracer: particles show in reflections and refractions (rain in puddles and glass), lit from the light cache; `rendering/pathtracing/transparent_lighting/particles_in_reflections` and `particle_reflection_distance` (#79).

### Fixed
- CodeQL scans run to completion: a push to `main` waits behind a running scan instead of cancelling it (#77).

## build-2d41bc16 (2026-11-05)

### Added
- Path tracer: particles lit by a forward-scattering phase function from the light cache, so rain glints in front of lamps and headlights; `rendering/pathtracing/transparent_lighting/particle_anisotropy` (#76).
- Path tracer lights particles and transparents: a traced light cache with shadowed lights, sky and bounce replaces the raster lights and ambient for them; `rendering/pathtracing/transparent_lighting/*` settings (#74).
- CHANGELOG.md: release notes come from its Unreleased entries, and pull requests are checked for one (#73).

## build-57db5e08 (2026-11-05)

### Fixed
- Linux arm64 release build used an x86_64 Python (#71).

## build-c28b7788 (2026-11-05)

### Added
- Linux (x86_64, arm64) and macOS (universal, raster only) editor builds in each release (#66, #67).
- CodeQL scan of the C++ sources (#67).

### Changed
- Releases are built on GitHub Actions: on demand, and every Monday when `main` has moved (#65).
- CI actions pinned by commit to their latest releases, least-privilege tokens, Dependabot for action updates (#68).

### Fixed
- Path tracer: storage images declared with their textures' formats (#70).

### Removed
- Upstream's CI workflows and unused composite actions (#67).

## build-c7e111a0 (2026-11-05)

### Fixed
- Crash when resizing the window: the screen pass drew past the swap chain image (#64).

## fixes-85b5084a (2026-11-05)

First release.

### Added
- `RenderingDevice.get_video_memory_budget()` and `get_video_memory_usage()` (#62).
- `RenderingServer.is_pathtracing_ready()`; path tracer pipeline variants compile on a worker with a SPIR-V disk cache (#59).

### Changed
- Path tracer samples textures with raster's mipmap bias and ray-cone gradients (#55).
- Path tracing with Ray Reconstruction draws `blend_mul` transparents over the output (#56).

### Fixed
- Editor help no longer runs doc work after the editor is freed (#60).
- Vulkan device fault reports kept when the driver returns VK_INCOMPLETE (#52); deviceFault feature enabled before use (#40).
- WorkerThreadPool releases task Callables before scripting languages finish (#48, #50).
- ClassDB default property value cache guarded for worker threads (#46).
- PrimitiveMesh builds surface arrays on the CPU instead of reading them back (#44).
- Path tracer gives custom shaders the mesh's UV2 (#42).
