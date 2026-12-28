# The next GPU slot

Written on 24 December 2026, after the slot of that evening. This page changes with every slot; the rules are in [GPU-SLOTS.md](GPU-SLOTS.md).

## What the last slot showed

Build `6c0fad95cd`, now on main, drawn at 1920x1080 for 2560x1440, clocks running. The valley without its trees. Target: 16.7 ms.

| View | Mean frame | The build before |
| --- | --- | --- |
| Meadow, raster | 18.4 ms | 18.0 to 18.5 |
| Meadow, raster, plants' depth in compute (two settings, off by default) | 17.1 ms | |
| Meadow, path traced | 23.3 ms | 31.8 |
| Valley from above, raster | 19.1 ms | 20.2 |
| Valley floor, raster, standing | 21.2 ms | 31.6 |
| Valley floor, raster, walking | 49.3 ms | 200 |
| Valley floor, raster, walking in rain | 130 ms | not measured |
| Valley slope, raster, standing | 24.2 ms | 99 to 122 |
| Valley from above, path traced | 43.7 ms | lost the device |
| Valley floor and slope, path traced, profiler on | 73 and 66 ms | lost the device |

- **The lost device is cured.** The path traced valley lived twice at default settings, and the control, the old build, lost the device between them.
- **Walking** takes 2.3 times as long as standing. With the profiler, the colour pass goes from 9.7 to 33 ms and the bakes of ground pages from 0.1 to 10.9 ms: ground that has no page yet runs its whole material. The next build draws every ground pixel from a page.
- **Rain** draws one shelter map again in every frame, with 775 million triangles. The next build draws it every few metres.
- **Plants are more than half of the path traced slope:** 67.6 ms with them, 30.4 without.
- **A first launch after a build is no measurement.** The raster valley read 34.9 ms while its shaders compiled and 19.1 ms warm. The benches now wait for the shaders before a timed shot and print `TIMING_SHADERS`; rows should ask for that line.
- **Plants coloured from the depth pass** (`visibility_resolve_multimesh`) cost 48 ms on the valley's floor, all of it in the depth pass, though they gain in the meadow together with the depth in compute. Likely cause: a scene without SSAO draws its depth pass without materials, and the setting makes it run them for the ground as well. The next build has a depth pass for this case that runs no materials (`prepass_writes` must say 1). Both stay off by default until it is timed.
- **The valley with its trees** takes 31.9 ms, 19.7 without. About 7 ms of that are the card's.
- **The valley's floor towards the river** takes 42.6 ms with the profiler: colour pass 24.7, depth pass 4.8, water 3.4. A fifth of its ground pixels have no page and run the whole material.
- **Clouds** that come into view of a resting camera are drawn in blocks for hundreds of frames. Open.

## The next build

It holds two batches no graphics card has run, so the path traced scenes come first. If the valley loses the device, two spare rows run: the same build with the path tracing changes off, and the last build as the control.

| Launches | Question | Minutes |
| --- | --- | --- |
| Valley and meadow path traced, at default settings | Does the build live, and how far is it from 60 frames a second? | 16 |
| Path traced slope, one lighting shader for all materials | Plants cost 33 ms of tracing there. Does this take 5 or more off? | 9 (guess) |
| Meadow and valley, raster, as played | The same | 9 |
| Valley floor on foot, dry; again with the profiler, ground from pages on and off and 3 or 16 page bakes a frame by turns; in rain | What do the page changes and the shelter change save? | 29 |
| Valley floor standing, water no pixel sees left out, on and off; plants' colour from the depth pass, alone and with their depth in compute | What does each save here? | 9 (guess) |
| Path traced slope and usual view: gas and water code left out; the sun's rays that look for water sent everywhere, only near water, and off; the light cache read before the hit | What does each take off the 53 ms of tracing? | 11 (guess) |
| Meadow path traced, light cache read before the hit | Do 3 to 5 ms go? | 12 (guess) |
| Meadow path traced, its tracing split by leaving out bounces, sun and sky; then one lighting shader for all materials, twice | Where do 13.5 ms go, and does the shared shader win 3 or more? | 11 (guess) |
| The valley with its trees, raster: as played, far trees off, big meshes drawn whole | Where do its 12 ms go, and which of the two draws the thin dark lines in the air? | 10 (guess) |
| Valley raster with the profiler | Which passes changed? | 3 |

Just under 2 hours. If time is left: the ray traced light and the async compute check in the meadow, the path traced slope without the plants' material code, the ray traced light in the valley, fewer rays for mirrors' motion, cluster tests by batch, levels of detail of plants, shadows of plant parts.

## Finding a loss without another build

| Change | Switch |
| --- | --- |
| Ground from pages alone | `rendering/terrain/virtual_texture/always_pages` |
| At most 3 page bakes a frame on a walk | `rendering/terrain/virtual_texture/steady_bake_budget` (0 is off) |
| The sun's rays that look for water only near water | `rendering/pathtracing/caustics_by_need` |
| Those rays in a pass of their own (restart) | `rendering/pathtracing/caustics_own_pass` |
| Caustics looked up only where a photon landed | `rendering/pathtracing/caustics_lookup_by_tile` |
||||||| 670d22f3d05
| At most one scattering event in water before the cheaper medium | `rendering/pathtracing/medium_max_scatter_events` (-1 is off, restart) |
| Water no pixel sees | `rendering/transparency/cull_hidden_refraction` |
| Cluster tests by batch | `rendering/gpu_driven/cluster_culling_batched` |
| Shadows of hidden plant parts | `rendering/gpu_driven/part_culling_shadows` |
| Light through leaves from their material | `rendering/pathtracing/thin_shadow_light_by_material` |
| Smaller cells of the light cache | `rendering/pathtracing/radiance_cache_fine_levels` (0 is off) |
| Only the nearest plants reshaped | `rendering/pathtracing/vertex_capture_triangle_budget` (0 is off) |
| One lighting shader for all materials (off by default) | `rendering/pathtracing/shared_hit_lighting` |
| Vertex work beside the last pass's pixels | environment `RD_PASS_OVERLAP=0` |

## Open

- Why one valley launch needs more than 1 GB of compiled shaders. Players would compile again too: about 2 minutes for each new shader version, 4.5 minutes in the longest launch.
- The path traced slope prepares its frame for 31 ms on the processor, hidden behind the graphics card for now.
- Physics takes 16 ms of the slope's 24 ms frame on the main thread; the nodes' own steps are 4.7 of them.
