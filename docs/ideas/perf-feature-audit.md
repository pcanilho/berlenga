# Do the speed-ups that are on really work? (23 Dec 2026)

Every performance feature that is on by default, checked two ways: its code path in the path tracer and in the rasterizer,
and today's 4090 sweep (tree `8ff0717f`, 2560x1440 output at 0.75, bamboo meadow and landscape valley, medians of settled
frames, each setting switched inside one launch). A shot counts only when it differs from every base shot by more than the
bases differ from each other: about 0.6 ms in the meadow, 1.2 ms GPU in the path-traced valley, 5.6 ms in the rastered one.

No game log with these figures exists yet, so **every game column is unconfirmed**.

## How to see it on the next run

The grass and landscape benches print one line after their timed frames, from `RenderingServer.get_perf_feature_counters()`:

`PERF_FEATURES frames=N rt_slots_kept=… rt_tiny_culled=… cull_records=… cull_records_drawn=… …`

A frame can draw more than one scene (the grass's far colour bake draws three small ones): the counts of one render are those of
the largest, by pixels times instances.

To count in the cloud, set `BERLENGA_SKIP_GPU=1` for raster (draws left out, culling still runs) or `=2` for path tracing
(traces and structure builds left out too: what the GPU counts then reads 0). A path traced meadow on Mesa's software
driver needs `sysctl -w vm.max_map_count=1048576`: each descriptor set there is a mapping of its own, and past the 65,530
Linux allows the driver crashes.

`tools/perf_reach.py check RUN_DIR` reads that line from the sentinel logs and fails when a speed-up reaches less than
`tools/perf_reach.json` asks of it in that scene. `log SCENE FILE --cloud` judges one log from a software driver, without the counts only
a graphics card gives. The static checks of `tools/precheck.sh` fail when a speed-up is on by
default and has no entry there: a counter with its least value, or the reason why nothing counts it.

`docs/bench/landscape/reach_shots.txt` adds what the sentinel launches never see: the valley at eye height, right after the
camera has jumped there and once the plants are in. `log valley_floor FILE --shot valley_floor` judges one shot of such a
launch. A setting can be right in the meadow and cost the frame twice over down there.

| Counter | Healthy | Broken when |
|---|---|---|
| `rt_slots_kept` / `rt_slots_written` | most entries kept | kept is 0 |
| `rt_slot_resets` (over the timed frames) | 0 or a few | near `frames` |
| `rt_plans_on_workers` against `rt_plans` (over the timed frames) | nearly all | far below: materials aren't checked before the workers start, and each instance of them is planned again on the render thread |
| `rt_budget_weighed` against `rt_budget_instances`, `rt_budget_whole` (over the timed frames) | read well below what is listed; whole 0 or a few | equal in a meadow: nothing is left out; whole near `frames`: the limit of the last frame does not hold |
| `rt_cages_asked` against `rt_budget_instances`, `rt_cages_captured` | asked well below what is listed, and near what is captured | equal: the budget's list is not used, and every instance is asked for cage corners |
| `rt_captures_settled` against `rt_captures` | nearly all of a still valley's ground; captures of MultiMeshes never count, so a few in a meadow | far below in a valley: the render thread decides them one by one (RT_CAPTURE_PLAN says why) |
| `rt_gpu_records` against `rt_tiny_tested` | tested covers both | records far above tested: the cull does not see them |
| `rt_tiny_culled` | above 0 in open views | 0 |
| `rt_inline_shadows` | 1 where no material needs a hit shader | |
| `rt_omm_surfaces`, `rt_omm_known_percent` | above 0 with cut-out foliage | 0 |
| `rt_light_memory` | 1 with lamps | 0 in a lamp-lit scene |
| `cull_records` against `cull_records_drawn` | drawn well below | equal, or 0 records with MultiMeshes on screen |
| `cull_dispatches` against `cull_jobs_run` | a few for all of them | about equal: a dispatch for every MultiMesh |
| `cull_uncut` | few | most MultiMesh draws |
| `cull_empty` | over 0 with trees in view | 0: levels without a triangle that shows are drawn |
| `mesh_parts` against `mesh_parts_drawn` | drawn well below | 0 with planted trees, shrubs or bamboo in view: bare plants (Mobile, until 24 Dec) |
| `state_records` against `state_records_left` | left is 0 after the first frames | most are left, or 0 records with grass or plants in view |
| `state_jobs_batched` of `state_jobs` | all | 0: a dispatch for every MultiMesh |
| `rt_captures_unposed` of `rt_captures` | 0 | above 0: captured plants work their wind out at every vertex. In a traced frame `state_records` is only what the captures read |
| `state_records_whole` | the grass blades in view: each keeps its pose and its colour's inputs | 0 with a grass field in view: every vertex works them out |
| `cluster_jobs`, `prepass_two_phase`, `visible_record_filter` | above 0 when their settings are on. `cluster_jobs` grows with the picture: the valley has 12 at 320x180 and 294 to 713 at 1920x1080 | 0 |
| `cluster_jobs_guessed` of `cluster_jobs` | near 0 | high: clusters off screen are drawn, because a material moves its vertices and nobody declared how far (`RenderingServer.mesh_set_motion_bounds()`) |
| `shadow_views_masked` against `shadow_views` | equal | below |
| `compute_shadow_ktris` against `compute_shadow_all_ktris` | most of them in a scene of plants | far below: `--verbose` prints why (`COMPUTE_RASTER_REACH`) |
| `compute_camera_ktris` against `compute_camera_all_ktris` | the same, with `prepass_compute_raster` on | 0 with it on |
| `shadow_views` against `shadow_cascades` | below: the rest of the sun's cascades are kept from earlier frames | equal in every frame with a still camera |
| `shadow_views_total` of `shadow_cascades_total` (over the timed frames) | half to three quarters: the far cascades take turns | equal: another view with a sun of its own draws into the shared shadow atlas every frame, and the kept cascades go (grass does while it bakes its far colour) |
| `shadow_near_layers_kept_total` of `shadow_near_layers_total`, `shadow_far_layers_kept_total` of `shadow_far_layers_total`, `lamp_layers_kept_total` of `lamp_layers_total` (over the timed frames) | nearly all: only what moves is drawn | far below: the still casters are drawn again |
| `shadow_turns_masked_total` of `shadow_turns_total` (over the timed frames) | all | 0: a cascade drawn for several frames draws all its casters |
| `shadow_kept_movers_total` (over the timed frames) | the turns a kept cascade sits out while something walks or drives in it | 0 with such a thing in the sun's shadows: its shadow stands still between turns |
| `shadow_shared_jobs` | above 0 with plants in several cascades | 0 |
| `cutout_surfaces_skipped` of `cutout_surfaces` | equal, but for materials with soft cut-out edges (alpha antialiasing), which test again | 0: the colour pass tests every leaf's holes a second time |
| `prepass_draws_material` of `prepass_draws` | 0 in a scene without SSAO, SSR or global illumination: the depth pass writes depth alone | all: it runs every surface's whole material for normals and roughness. Right when something reads them. `visibility_resolve_multimesh` asked for them only to get its triangle numbers, and the valley's floor went from 42.6 to 90.7 ms |
| `cull_records_drawn` against `cull_records_prepass` | below: the colour pass leaves out what the depth prepass hid | equal in a scene with plants behind plants, or `cull_records_prepass` 0: not culled again |
| `cull_records_occluded`, `cull_records_unmarked` of `cull_records_prepass` | what the colour pass leaves out, by the depth over a plant's box and by the prepass's pixels (the visible-record filter). A run that skips drawing has no depth: 0, and marks that mean nothing | 0 |
| `cull_records_drawn` against `cull_records_prepass` | below: the colour pass leaves out what the depth prepass hid | equal in a scene with plants behind plants, or `cull_records_prepass` 0: not culled again |
| `cull_records_ranged` of `cull_records` | the plants whose nodes have a visibility range | 0: a whole MultiMesh comes and goes at once |
| `cull_records_coarser` of `cull_records_drawn` | a fifth in a meadow | a few in a hundred: only a job shared by cascades still sorts its copies by level |
| `cull_records_occluded`, `cull_records_unmarked` of `cull_records_prepass` | what the colour pass leaves out, by the depth over a plant's box and by the prepass's pixels (the visible-record filter). A run that skips drawing has no depth: 0, and marks that mean nothing | 0 |
| `motion_copies_one_call` of `motion_copies` | the grass and the ground's plants, 9 in 10 copies of a meadow; not tree leaves, whose shader gives no `PREVIOUS_VERTEX` | 0: `vertex()` runs twice for every moving plant |
| `effect_maps_empty` of `effect_maps` | most on a dry day without snow; none in a wet winter | 0 on a dry summer day: every material reads rain, frost and snow that are not there |
| `gated_surfaces_off` of `gated_surfaces` | most, where wet, snowy or shored ground is in part of the view only | 0 |
| `sky_frames_rested` of `sky_frames_total` (over the timed frames) | half | 0 |
| `sky_frames_hidden_skipped` of `sky_frames_hidden_due` (over the timed frames) | all. Both can be 0 in a short run: 64 of every 320 frames draw the hidden sky too | 0 of some |
| `rt_materials_cheap`, `rt_materials_diffuse` of `rt_materials` | above 0 with `TerrainMaterial3D` ground (only materials that read `RAY_CHEAP_HIT` or `RAY_IS_DIFFUSE` have them) | 0 there |
| `rt_copies_opaque` of `rt_copies` | nearly all: shadow rays pass them without an any-hit | 0: every surface a shadow ray meets runs one |
| `rt_materials_cutout_albedo` of `rt_materials_cutout` | the leaves' materials (`render_mode rt_opacity_albedo`) | 0: each cut-out runs its whole `fragment()` |
| `rt_materials_discard_solid` of `rt_materials` | above 0 with `TerrainMaterial3D` ground: its `discard` only raster meets, so the path tracer takes it as solid | 0 there |
| `rt_features_left_out` | above 0: the scene has no hair, water or glass, for instance | 0 |
| `ground_pages_held_percent`, `ground_pages_coarser_percent` | together above 90 | low: the ground runs its full shader |
| `rt_reordering` | 2 (NVIDIA's extension) or 1 | 0 on a card that has shader execution reordering |
| `rt_material_features` | the `RT_MATERIAL_FEATURE_*` bits the trace ran with; `perf_reach.json` names them | a bit is missing: its setting is off, or another one took its place |
| `rt_sky_after_trace`, `rt_omm_two_state` | 1 | 0: the sky is drawn before the trace; indirect rays read micromaps with their unknown triangles |
| `rt_omm_built` against `rt_omm_surfaces` | equal once settled | 0, or stuck below |
| `rt_grass_patches` against `rt_grass_tiles` | most | few with a still camera: blades traced one by one |
| `rt_plant_parts_merged` against `rt_plant_parts` | most | 0 with plants whose leaves are instanced |
| `rt_parts_swayed` | above 0 with such plants in wind | 0 |
| `rt_plant_groups_caged` of `rt_plant_groups` | above 0.7 once the cages are built; the rest wait for theirs and are captured whole when near | cloud, bamboo meadow: 759 of 956 |
| `shadow_thinned_records` | above 0 with grass in the shadows | 0 |
| `ground_draws_page`, `ground_draws_split` of `ground_draws` | together nearly all, and no split with `always_pages` | both 0: the full ground shader draws everything |
| `ground_served_percent` | above 90 | low: ground pixels find no baked page |
| `ground_pages_percent` | 99 or 100 with `always_pages`, raster | lower: ground pixels run the full material |
| `ground_shaders_noise_table_total` of `ground_shaders_total` | equal, or one short a material without rock detail | 0: `noise_from_table` is off, every random value is hashed |
| `ground_shaders_scale_map_total` of `ground_shaders_total` | equal, but for materials without ground deformation | 0: `relief_scale_from_map` is off, or no material has the near ground: each of its vertices samples the cliffs' relief 11 times more in every pass |
| `normals_surfaces_color` of `normals_surfaces_offered` | with ambient occlusion, reflections or GI on, raster: equal (both 0 without them) | 0: the depth pass that writes normals runs the full ground shader |
| `normals_after_depth` | with reflections, indirect lighting or GI on, raster: 1 | 0: each hidden layer of leaves runs its whole material for the normals ([normals-after-depth.md](normals-after-depth.md)) |
| `ssao_normals_from_depth` | with ambient occlusion and none of those, raster: 1 | 0: every visible pixel runs its material once more, for normals only the occlusion reads ([normals-after-depth.md](normals-after-depth.md)) |
| `ground_pages_baked_total`, `ground_page_bursts_total` | walking: at most 3 bakes a frame, hardly any burst frames | bursts in most frames: the view asks for more than the cache holds, or `steady_bake_budget` is 0 |
| `ground_bake_groups_total` | about one a frame that bakes, while walking | as many as `ground_pages_baked_total`: each page waits for the one before |
| `cloud_bakes_drawn` of `cloud_bakes` | equal | below: the sun is very low, or the clouds are drawn again at every sample |
| `cloud_bake_us` | the workers' time on the clouds' shadow maps and light grid over the timed frames; falls with the frame rate, as rounds go by the clock | |
| `screen_readers_drawn` of `screen_readers` | those in view | `screen_readers` 0 with water in the frustum: the hidden ones are drawn too |
| `sky_specialized` | 1 | 0: the large general sky shader is running |
| `sky_table_texels` | Mobile: 2,304 (one band), all 73,728 on the first frame | 0 with a weather sky: the air is marched for every pixel |
| `sky_compute` | 1 (async queue) or 2 | 0 |
| `rt_grass_copies` | the resting blades, most of `rt_gpu_records` in a meadow | 0 with `GrassField3D` in still air |
| `rt_radiance_cells_percent`, `rt_radiance_ready_percent` | cells in use, most of them ready | 0 |
| `rt_moving_shaped`, `rt_moving_kept` of `rt_moving_copies` (all `rt_moving_*` and `rt_thin_caster_copies` are copies times surfaces, a share of what stands there and not of the hits or rays) | nearly all: a hit does not pose the plant or the blade again | low |
| `rt_moving_posed_again` | 0 with plants and grass from the engine's generators | above 0: a shader without `rt_vertex_hit_no_inputs` |
| `rt_moving_caged` | plants past `vertex_capture_memory_budget_mb` whose shader keeps nothing | plants of the engine's generators |
| `rt_moving_still` | few: far plants whose sway is under a pixel | stays high once the cages are built |
| `rt_moving_off_view` | plants out of view: they stand still by design (`vertex_capture_rest_distance`) | |
| `rt_moving_far` | copies past the capture distance in a MultiMesh split by it, in view or not | |
| `rt_moving_waiting` | 0 once the scene has settled | stays above 0: missing from the picture |
| `rt_moving_shaders` | 1 for all of `PlantGenerator`'s plants, 1 more for its plants of instanced parts, 1 for spider silk and 2 for `GrassField3D` (3 in the fern bench): rays that hit different shaders can't be shaded together. It counts shader objects: two whose compiled code is equal share a hit shader and still count as 2 (`BERLENGA_RT_LIBRARY_LOG=1` lists the hit shaders) | grows with the species |
| `rt_thin_caster_copies`, `rt_thin_share_percent` | the blades and leaves; 10 | 0 copies, or 100 |
| `obstacle_cells_worker`, `obstacle_cells_main` (over the run) | with a `RockField3D` the plants keep out of: the first grows as a walk reaches new ground, the second only while the scene loads | `obstacle_cells_main` grows on foot: frames wait for stones |
| `ground_searches_worker`, `ground_searches_kept`, `ground_searches_update` (over the timed frames) | the first two add up to `frames` (kept when the camera stands still), the last 0 | `ground_searches_update` near `frames`: the search is back on the main thread |
| `ground_heights_ahead`, `ground_heights_on_workers` (over the run) | both above 0 when walking; on workers most of them when the ground's heights come from a `TerrainDataMap3D` or a built-in generator that no `TerrainDeformer3D` edits | ahead is 0 when walking: each step of the patch reads its new strip at once. On workers is 0: the height source is a script or can be edited in play, or the workers are too busy to begin before the step ends |
| `ground_tiles_updates`, `ground_tiles_hidden`, `ground_ledge_searches` (over the timed frames) | `updates` and `hidden` add up to `frames` (hidden far from the camera); standing: no search; walking: one a step of the patch (20 in 330 frames at 4 m/s) | `ground_ledge_searches` near `frames` |
| `water_light_sent`, `water_light_kept` (over the timed frames) | `kept` near nine a water node and frame, `sent` a few when the sun or a lamp moves | `sent` near `kept` with the light standing still |
| `buffer_reads`, `buffer_reads_aside` (over the timed frames) | equal, or both 0 | `buffer_reads` above `buffer_reads_aside`: each read more is a wait for every frame in flight. `BERLENGA_GPU_WAIT_MS=2` names it |
| `ground_pages_wanted`, `ground_requests` | thousands with a `Landscape3D` close by | `ground_requests` 0: the picture's own requests aren't read back |
| `async_groups`, `async_beside` (over the timed frames) | both above 0 | groups with nothing beside them: no overlap (always so with `--gpu-profile`) |
| `async_kept` | near 0 | a pass meant for an async queue waits for another one: `RD_GRAPH_STATS=2` names both |
| `rt_gi_frames` against `rt_gi_fallbacks` (since the start) | fallbacks stop once the shaders are built | fallbacks go on: 3D MSAA, several views, or no ray tracing keep the raster ambient light |
| `rt_gi_blocks` against `rt_gi_missing` | missing near 0 | many surfaces without gathered light |
| `rt_gi_full_percent` | most blocks: those trace at `converged_ray_rate` | low in a still view: the history is lost every frame |
| `rt_gi_reflection_blocks` | above 0 with polished surfaces or water | |
| `textures_mb` against `textures_full_mb` | below, in a scene with streamed textures | equal, or `textures_streamed` 0 |

Processor work has its own lines after the timed frames, `WORLD_STEP …`, with what the leaves', seeds' and river lookups'
speed-ups did over those frames:

| Count | Healthy | Broken when |
|---|---|---|
| `moves` against `physics_steps` | moves at most the frames, steps above it on slow frames | equal on frames of several steps |
| `together` against `groups` (leaves) | near 4 leaves a group, `lanes` SSE or NEON | near 1, `lanes=none`, or many `alone` with no fire |
| `rivers` against `with_outline` | equal | below: such a river searches its curve for every place |
| `refused` of `lookups_per_frame` | most, and `searched` little above `found` | searched far above found, away from water |

The compute rasterizer's four count thousand triangles of the records the GPU's cull kept, in one frame after the counters
were read. A tree drawn by clusters counts whole. `COMPUTE_RASTER_REACH` splits them: `compute`, and for the rest why the
hardware drew them: `uncut` (no GPU cull), `pages` (streamed geometry), `forward` (not shaded by the visibility resolve),
`material`, `mesh` (meshlets not built yet), `heavy` (a level of over 262,144 triangles, without clusters), `large`
(triangles too large), `clusters`, `normals`, `waiting` (pipeline compiling), `limit` (memory), `few` (too few in the pass)
and `off`. With `BERLENGA_MM_CULL_STATS=1` every frame prints them.

The radiance cache's two shares come from a sample of its table; they show that it is learning, not how many paths end in it.

## Works, measured

| Feature | Evidence |
|---|---|
| GPU MultiMesh culling and LOD | meadow raster 393.6 ms without, 69.6 with. Valley: nothing to cull in that view (107.6 against 106.9 to 112.5) |
| Persistent path tracing slots | meadow 51.2 ms without, 44.6 with. Valley: see below |
| Shadow ray roulette 0.25 | meadow 49.7 without, 44.6 with. Valley: level |
| Specialized sky compute, merged cloud march | meadow raster 73.8 without, 69.6 with; valley path traced GPU 94.3 against 90. One of two meadow path-traced runs showed no gain |
| Shader reordering termination hint (on since this audit) | meadow 44.6 to 41.7 and 42.5 ms, valley 90 to 87.2 |

## Measured, but on a fault

**Tiny far cull** took the valley's path traced GPU time from 90 to 80.0 ms in that sweep, but it sized a merged MultiMesh as one
of its copies: whole grass tiles and trees' merged leaves counted as tiny and threw no shadow. Fixed the same day
([pt-tiny-far-cull.md](pt-tiny-far-cull.md)); its gain has to be measured again.

## On, but part of the content never reaches it

1. **Tiny far cull skips every record the GPU writes.** `_apply_tiny_far_cull()` walks the entries the CPU sends;
   `multimesh_tlas_records.glsl` has no size test. The valley has about 901,000 such records (planted copies), the meadow
   0.93 to 1.16 million. Nearly all of them are grass blades. Built and dropped the same day: at limits that keep the picture
   next to none of them qualify ([pt-grass-tile-cull.md](pt-grass-tile-cull.md)).
2. **The off-screen record cull is asked for by rocks, ground lumps and bark only.** Grass and plants never call
   `multimesh_set_rt_offscreen_cull()`, and planted copies (`rest_variant` in the record shader) skip both this test and
   the level pick even if they did. Dropped with 1, for the same reason.
3. **One mesh rebuilt per frame resets every persistent slot.** The slots' key holds a counter that any mesh rebuild
   raises. The sea's and lake's breaker meshes rebuild 8 meshes a frame, so the valley keeps 0 of about 3,250 entries.
   Any scene with a script-built moving mesh loses the feature.
4. **Far sun cascades drawn every other frame switch off the hidden-caster cull for those cascades.** Safe (the next frame's
   camera may see other receivers), but the two cancel: the meadow raster alternates 63.6 and 70.2 ms. A receiver mask that
   covers both frames would keep both.
5. **GPU cluster culling skips assembled plants and every multi-view shadow job**, so the bamboo meadow gets nothing from it.

## On, no effect until something else is on

| Feature | Waits for |
|---|---|
| `mesh_lod_per_record`, `mesh_lod_ray_planes`, `mesh_lod_ray_cards`, `mesh_lod_plane_aggregates` | `mesh_lod` |
| `cluster_lod` | `cluster_acceleration_structures` |
| `tet_cage_lod`, `tet_cage_async_build` | `tet_cages` |
| `inline_shadow_callables`, `inline_shadow_call_batch`, `shadow_call_compact` | inline shadow rays |
| `indirect_reuse_duplication_cap` | `indirect_reuse` |

`inline_shadow_rays_auto` picks traced rays in both scenes because their foliage needs hit shaders. The batched inline path
cost 38% there, so that choice is right.

## On, no difference measured

| Feature | Evidence |
|---|---|
| Terrain page feedback | valley path traced level; raster 119.8 without against 106.9 to 112.5 with, inside twice the base spread |
| Stochastic texture filtering | valley path traced level; raster 115.1 without, weak |
| Two-state micromaps for sky rays | level in both scenes |
| GPU cull jobs for few but heavy MultiMesh records (`multimesh_culling_min_triangles`) | level in both rasters |
| Light visibility memory | needs lamps: both scenes have only the sun, so it does nothing there by design |

## Could not be told before `PERF_FEATURES`: unconfirmed

Micromap coverage, specialized against general sky shader, two-phase occlusion, visible record filter, shadow masks and
lamp shadow reuse. Their code is reached in both scenes' settings, but no log shows their share yet. Lamp shadow reuse still
has no counter.

## In a game: a tram ride and a rooftop at night (23 Dec)

Logs of 6d44162a on the 4090 at 1920x1080: a tram carriage with a city sliding past, and a rooftop, each raster and path
traced, 300 frames; one Nsight capture of the tram in each renderer. The capture ran slower than the bench (39.9 against
26.9 ms), so its milliseconds are shares, not savings. The scenes are far from the benches': 60 shadowed lamps, seven simulated
garments, a strand groom, puddles, no grass, no terrain, no weather sky.

### Where the tram's raster frame goes (37.6 ms of the capture's 39.9 are in named or identified passes)

| Work | ms | Note |
|---|---|---|
| Lamp shadows, with their culling and copies | 10.2 | about 10,900 draws; seven passes of 1.0 to 1.2 ms are most of it. The city moves past fixed lamps, so few are at rest |
| `PhysXHair3D`, five grooms of one character | 8.1 | 515 dispatches: solve, body distance field, four deep opacity maps and the full sort, at full detail. The camera shows 23 m of height, so the head is about 12 pixels tall |
| The game's own puddle map | 6.7 | one 4096x4096 normal map redrawn whole 60 times a second (6.3), four wave steps (0.4) |
| `PhysXSkinnedCloth3D`, seven garments | 4.0 | 845 dispatches of about 5 us, one per constraint batch and substep, each behind a barrier |
| Opaque, transparent, depth, refraction | 4.8 | |
| Collider heightfield for particles | 0.7 | |

Hair, puddles and garments are 18.8 ms, half the capture, and no speed-up in this list touches them. All run before the first shadow pass on
the main queue; the async compute queue was busy for 1.5% of the frame.

`PhysXHair3D`'s distance LOD thins only the raster draw; the solve, the opacity maps and the sort keep every strand. It also goes
by camera distance, which says little under a telephoto lens: this camera stands 90 m away.

### What the speed-ups do there

| Feature | In the game |
|---|---|
| Persistent path tracing slots | nothing on the rooftop: 0 of about 1,313 slots kept in any of 863 logged frames, all written again each frame (1.44 ms with, 1.12 without). Same cause as 3 above. Slots are reset by mesh since a33eb04710, which this build did not have |
| Shader reordering, its hint | could not run on the rooftop: the device was lost with it on |
| GPU-written MultiMesh records, off-screen record cull | nothing on the rooftop: 8 MultiMeshes traced, none through the record pass |
| Tiny far cull | not in this build |
| GPU MultiMesh culling, two-phase occlusion, shadow receiver masks | run in the tram's raster (0.9 ms together); their gain has not been timed there |
| Mesh LOD in the view | off by the game's own choice at High and Ultra (`quality_scale` 0). Shadow maps picked levels by texel only for the sun, and not at High, where the camera's threshold of 0 turned that off too. Fixed for sun and lamps in claude/lamp-shadow-texel-lod-1798036800 (e9f3d6f7) |
| Sky, cloud, grass, terrain page, live water and breaker features | nothing there to act on |
| Lamp shadow reuse, micromap coverage | cannot be told from these logs |

The acceleration structure list costs the rooftop about 1.4 ms of processor time in a 112 ms frame, so features that shorten it have
little to give there. In the tram's path traced capture, volumetric fog takes 13.3 ms against 0.05 in raster.
