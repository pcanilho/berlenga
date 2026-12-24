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

| Counter | Healthy | Broken when |
|---|---|---|
| `rt_slots_kept` / `rt_slots_written` | most entries kept | kept is 0 |
| `rt_slot_resets` (over the timed frames) | 0 or a few | near `frames` |
| `rt_plans_on_workers` against `rt_plans` (over the timed frames) | nearly all | far below: materials aren't checked before the workers start, and each instance of them is planned again on the render thread |
| `rt_captures_settled` against `rt_captures` | nearly all of a still valley's ground; captures of MultiMeshes never count, so a few in a meadow | far below in a valley: the render thread decides them one by one (RT_CAPTURE_PLAN says why) |
| `rt_gpu_records` against `rt_tiny_tested` | tested covers both | records far above tested: the cull does not see them |
| `rt_tiny_culled` | above 0 in open views | 0 |
| `rt_inline_shadows` | 1 where no material needs a hit shader | |
| `rt_omm_surfaces`, `rt_omm_known_percent` | above 0 with cut-out foliage | 0 |
| `rt_light_memory` | 1 with lamps | 0 in a lamp-lit scene |
| `cull_records` against `cull_records_drawn` | drawn well below | equal, or 0 records with MultiMeshes on screen |
| `cull_dispatches` against `cull_jobs_run` | a few for all of them | about equal: a dispatch for every MultiMesh |
| `cull_uncut` | few | most MultiMesh draws |
| `mesh_parts` against `mesh_parts_drawn` | drawn well below | 0 with planted trees, shrubs or bamboo in view: bare plants (Mobile, until 24 Dec) |
| `state_records` against `state_records_left` | left is 0 after the first frames | most are left, or 0 records with grass or plants in view |
| `state_records_whole` | the grass blades in view: each keeps its pose and its colour's inputs | 0 with a grass field in view: every vertex works them out |
| `cluster_jobs`, `prepass_two_phase`, `visible_record_filter` | above 0 when their settings are on. `cluster_jobs` grows with the picture: the valley has 12 at 320x180 and 294 to 713 at 1920x1080 | 0 |
| `shadow_views_masked` against `shadow_views` | equal | below |
| `shadow_views` against `shadow_cascades` | below: the rest of the sun's cascades are kept from earlier frames | equal in every frame with a still camera |
| `shadow_views_total` of `shadow_cascades_total` (over the timed frames) | half to three quarters: the far cascades take turns | equal: another view with a sun of its own draws into the shared shadow atlas every frame, and the kept cascades go (grass does while it bakes its far colour) |
| `shadow_near_layers_kept_total` of `shadow_near_layers_total`, `shadow_far_layers_kept_total` of `shadow_far_layers_total`, `lamp_layers_kept_total` of `lamp_layers_total` (over the timed frames) | nearly all: only what moves is drawn | far below: the still casters are drawn again |
| `shadow_shared_jobs` | above 0 with plants in several cascades | 0 |
| `cutout_surfaces_skipped` of `cutout_surfaces` | equal, but for materials with soft cut-out edges (alpha antialiasing), which test again | 0: the colour pass tests every leaf's holes a second time |
| `cull_records_drawn` against `cull_records_prepass` | below: the colour pass leaves out what the depth prepass hid | equal in a scene with plants behind plants, or `cull_records_prepass` 0: not culled again |
| `cull_records_occluded`, `cull_records_unmarked` of `cull_records_prepass` | what the colour pass leaves out, by the depth over a plant's box and by the prepass's pixels (the visible-record filter). A run that skips drawing has no depth: 0, and marks that mean nothing | 0 |
| `gated_surfaces_off` of `gated_surfaces` | most, where wet, snowy or shored ground is in part of the view only | 0 |
| `sky_frames_rested` of `sky_frames_total` (over the timed frames) | half | 0 |
| `sky_frames_hidden_skipped` of `sky_frames_hidden_due` (over the timed frames) | all. Both can be 0 in a short run: 64 of every 320 frames draw the hidden sky too | 0 of some |
| `rt_materials_cheap`, `rt_materials_diffuse` of `rt_materials` | above 0 with `TerrainMaterial3D` ground (only materials that read `RAY_CHEAP_HIT` or `RAY_IS_DIFFUSE` have them) | 0 there |
| `rt_features_left_out` | above 0: the scene has no hair, water or glass, for instance | 0 |
| `ground_pages_held_percent`, `ground_pages_coarser_percent` | together above 90 | low: the ground runs its full shader |
| `rt_reordering` | 2 (NVIDIA's extension) or 1 | 0 on a card that has shader execution reordering |
| `rt_omm_built` against `rt_omm_surfaces` | equal once settled | 0, or stuck below |
| `rt_grass_patches` against `rt_grass_tiles` | most | few with a still camera: blades traced one by one |
| `rt_plant_parts_merged` against `rt_plant_parts` | most | 0 with plants whose leaves are instanced |
| `rt_parts_swayed` | above 0 with such plants in wind | 0 |
| `shadow_thinned_records` | above 0 with grass in the shadows | 0 |
| `ground_draws_page`, `ground_draws_split` of `ground_draws` | together nearly all | both 0: the full ground shader draws everything |
| `ground_served_percent` | above 90 | low: ground pixels find no baked page |
| `sky_specialized` | 1 | 0: the large general sky shader is running |
| `sky_compute` | 1 (async queue) or 2 | 0 |
| `rt_grass_copies` | the resting blades, most of `rt_gpu_records` in a meadow | 0 with `GrassField3D` in still air |
| `rt_radiance_cells_percent`, `rt_radiance_ready_percent` | cells in use, most of them ready | 0 |
| `rt_moving_shaped`, `rt_moving_kept` of `rt_moving_copies` | nearly all: a hit does not pose the plant or the blade again | low |
| `rt_moving_posed_again` | 0 with plants and grass from the engine's generators | above 0: a shader without `rt_vertex_hit_no_inputs` |
| `rt_moving_caged` | plants past `vertex_capture_memory_budget_mb` whose shader keeps nothing | plants of the engine's generators |
| `rt_moving_still` | few: far plants whose sway is under a pixel | stays high once the cages are built |
| `rt_moving_off_view` | plants out of view: they stand still by design (`vertex_capture_rest_distance`) | |
| `rt_moving_waiting` | 0 once the scene has settled | stays above 0: missing from the picture |
| `rt_thin_caster_copies`, `rt_thin_share_percent` | the blades and leaves; 10 | 0 copies, or 100 |
| `ground_searches_worker`, `ground_searches_kept`, `ground_searches_update` (over the timed frames) | the first two add up to `frames` (kept when the camera stands still), the last 0 | `ground_searches_update` near `frames`: the search is back on the main thread |
| `ground_pages_wanted`, `ground_requests` | thousands with a `Landscape3D` close by | `ground_requests` 0: the picture's own requests aren't read back |
| `async_groups`, `async_beside` (over the timed frames) | both above 0 | groups with nothing beside them: no overlap |
| `textures_mb` against `textures_full_mb` | below, in a scene with streamed textures | equal, or `textures_streamed` 0 |

Processor work has its own lines after the timed frames, `WORLD_STEP …`, with what the leaves', seeds' and river lookups'
speed-ups did over those frames:

| Count | Healthy | Broken when |
|---|---|---|
| `moves` against `physics_steps` | moves at most the frames, steps above it on slow frames | equal on frames of several steps |
| `together` against `groups` (leaves) | near 4 leaves a group, `lanes` SSE or NEON | near 1, `lanes=none`, or many `alone` with no fire |
| `rivers` against `with_outline` | equal | below: such a river searches its curve for every place |
| `refused` of `lookups_per_frame` | most, and `searched` little above `found` | searched far above found, away from water |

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
