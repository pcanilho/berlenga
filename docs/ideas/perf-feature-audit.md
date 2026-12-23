# Do the speed-ups that are on really work? (23 Dec 2026)

Every performance feature that is on by default, checked two ways: its code path in the path tracer and in the rasterizer,
and today's 4090 sweep (tree `8ff0717f`, 2560x1440 output at 0.75, bamboo meadow and landscape valley, medians of settled
frames, each setting switched inside one launch). A shot counts only when it differs from every base shot by more than the
bases differ from each other: about 0.6 ms in the meadow, 1.2 ms GPU in the path-traced valley, 5.6 ms in the rastered one.

No game log with these figures exists yet, so **every game column is unconfirmed**.

## How to see it on the next run

The grass and landscape benches print one line after their timed frames, from `RenderingServer.get_perf_feature_counters()`:

`PERF_FEATURES frames=N rt_slots_kept=… rt_tiny_culled=… cull_records=… cull_records_drawn=… …`

| Counter | Healthy | Broken when |
|---|---|---|
| `rt_slots_kept` / `rt_slots_written` | most entries kept | kept is 0 |
| `rt_slot_resets` (over the timed frames) | 0 or a few | near `frames` |
| `rt_gpu_records` against `rt_tiny_tested` | tested covers both | records far above tested: the cull does not see them |
| `rt_tiny_culled` | above 0 in open views | 0 |
| `rt_inline_shadows` | 1 where no material needs a hit shader | |
| `rt_omm_surfaces`, `rt_omm_known_percent` | above 0 with cut-out foliage | 0 |
| `rt_light_memory` | 1 with lamps | 0 in a lamp-lit scene |
| `cull_records` against `cull_records_drawn` | drawn well below | equal, or 0 records with MultiMeshes on screen |
| `cull_uncut` | few | most MultiMesh draws |
| `cluster_jobs`, `prepass_two_phase`, `visible_record_filter` | above 0 when their settings are on | 0 |
| `shadow_views_masked` against `shadow_views` | equal | below |
| `sky_specialized` | 1 | 0: the large general sky shader is running |
| `sky_compute` | 1 (async queue) or 2 | 0 |
| `rt_grass_copies` | the resting blades, most of `rt_gpu_records` in a meadow | 0 with `GrassField3D` in still air |
| `rt_radiance_cells_percent`, `rt_radiance_ready_percent` | cells in use, most of them ready | 0 |
| `async_groups`, `async_beside` (over the timed frames) | both above 0 | groups with nothing beside them: no overlap |
| `textures_mb` against `textures_full_mb` | below, in a scene with streamed textures | equal, or `textures_streamed` 0 |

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
