---
title: "Open worlds"
weight: 100
group: "Large worlds"
summary: "Streamed ground, plants and rocks, far forms, culling and path tracing at scale."
share: "home-coast.jpg"
---

Kilometres of world with tens of thousands of objects: streamed, drawn coarser with distance, and traced only where it shows.

## Ground

- **Ground LOD tree** (`Landscape3D.lod_tree`, `lod_error`): far ground draws as a few large tiles, within a pixel of full detail.
- **Streamed heights** (`Landscape3D.stream_heights`): heights load per piece as the camera needs them, on worker threads.
- **Batched ground** (`Landscape3D.batch_quads`): ground pieces at the same resolution share one draw.
- **Ground as occluder** (`Landscape3D.terrain_occluder`): ridges and hills hide what lies behind them.
- **Erosion on demand** (`TerrainGenerator3D.tile_erosion_on_demand_side`): on large worlds the ground erodes tile by tile where it is read, with the same result.
- **World cache** (`world/cache/enabled`): generated ground is stored and reloaded on the next launch.
- **Streaming sources** (`StreamingSource3D`: `priority`, `lead_time`, `systems`): terrain detail and collision, plants, grass, rocks and PhysX static bodies stay loaded round extra viewers, such as a second camera, a fast-travel destination or a vehicle out of view, by priority and with lead time.

## Plants, rocks and props

- **Streamed placement** (`VegetationField3D.streaming`, `stream_radius`): plants, grass and rocks are placed in cells round the camera on worker threads.
- **Far forms** (`VegetationField3D.far_shell`, `far_volume`; `GrassField3D.far_bake`; `RockField3D.far_thinning`): past their range, plants keep a porous volume, grass a baked colour and rocks only the larger stones.
- **Canopy map** (`VegetationField3D.canopy_map_enabled`): canopy closure, top height and seasonal crown colour per cell for the far ground.
- **Stone clusters** (`RockField3D.lod_clusters`): stones pick their level of detail in small clusters.
- **Far stand-ins** (`HLOD3D`: `cell_size`, `error_pixels`, `hull_shadows`, `occluders`, `bake_path`): static meshes merge per cell and reduce while the change stays under a pixel, casting hull shadows far out; cells hide what stands behind them, and saved bakes reload unchanged cells.
- **World partition** (`WorldPartition3D.streaming`): placed objects load and unload by cell on worker threads around the camera and streaming sources, with far stand-ins held until each cell is in.

## Rendering

- **Cached far sun shadows** (`rendering/lights_and_shadows/directional_shadow/far_cascades_cached`): still casters redraw only when they change.
- **Shadow caster culling** (`rendering/lights_and_shadows/directional_shadow/cull_hidden_casters`, `cull_hidden_casters_kept_cascades`): casters whose shadows fall only where nothing is seen are skipped.
- **Plant culling on Mobile** (`rendering/gpu_driven/multimesh_culling_mobile`): the Mobile renderer culls large MultiMeshes per instance for the camera and each shadow, picks each instance's level of detail by its own distance and crossfades visibility ranges per instance, in VR too, as Forward+ does.
- **Hidden plants on Mobile** (`rendering/gpu_driven/occlusion_culling_mobile`): the Mobile renderer leaves out plants hidden behind others, where enough is hidden to pay for the test.
- **Mesh clusters on Mobile** (`rendering/gpu_driven/cluster_culling_mobile`): the Mobile renderer draws heavy meshes by clusters, only those in view, and solid meshes only as fine as their distance needs.
- **Shared cluster geometry** (`SurfaceTool.order_arrays_for_clusters()`): plants and trees drawn by clusters keep one copy of their triangles, and Forward+ and Mobile share one compact cluster table.
- **Heavy groups culled per instance** (`rendering/gpu_driven/multimesh_culling_min_triangles`): on Forward+ and Mobile, small MultiMeshes of heavy plants are culled, hidden and given their level of detail one instance at a time, as large ones are.
- **Finer occlusion tests** (`rendering/gpu_driven/occlusion_footprint_texels`): on Forward+, hidden plants and mesh clusters are tested against a finer level of the depth pyramid, so fewer slip through.
- **Plants culled by their poses** (`PlantGenerator.get_pose_aabb()`, `RenderingServer.mesh_set_motion_bounds()`): plants are culled by boxes that hold the poses the wind gives them, far narrower than a box for any bend.
- **Plant parts culled one by one** (`rendering/gpu_driven/part_culling`, `part_culling_shadows`; `RenderingServer.mesh_set_part_lean()`): on Forward+ and Mobile, a shrub's leafy shoots and a bamboo's twigs are each tested against the view and what hides them, and in shadow maps against where the camera could see their shadow.
- **Leaves dropped with distance** (`rendering/mesh_lod/lod_change/shader_dropped_triangles`): on Forward+, leaves the plant shader has shrunk to nothing leave the draw.
- **Joined plant draws** (`rendering/gpu_driven/multimesh_joined_draws`): on Vulkan, a MultiMesh seen at several levels of detail draws them all in one call.
- **Effects only where they reach** (`rendering/shading/region_gates`; `RenderingServer.shader_set_region_gate()`, `REGION_REACH0` to `REGION_REACH7` in shaders): on Forward+, effects such as snow, prints and crops are compiled out of the ground draws none of them reaches.
- **Texture streaming** (`rendering/textures/streaming/enabled`): mip levels stream in by what is on screen, within a memory budget.
- **Physics streaming** (`physics/physx_3d/streaming/statics_per_step`): static bodies enter over a few frames, nearest first.
- **Geometry streaming** (`rendering/streaming/geometry_streaming`, off by default; `raster_pages`, `path_traced_pages`, `hit_streaming`, `geometry_page_cache`, `release_mesh_buffers`): mesh detail loads in fixed pages into one memory pool as the view needs it, and the raster and path tracer draw from those pages. Meshes can give back their own GPU buffers while nothing else reads them.
- **Mesh level streaming on Mobile** (`rendering/streaming/mesh_levels`, `mesh_level_budget_mb`, `mesh_level_cache`): the near levels of detail of heavy meshes, such as trees, wait in a file and load inside a memory budget when a view needs them.
- **Paged leaves** (`rendering/gpu_driven/cluster_foliage_coverage_error`; with `rendering/streaming/raster_pages`): plant fields draw their leaves from streamed geometry pages, leaf cards included, and distant leaves keep their coverage.
- **Software rasterizer** (`rendering/gpu_driven/software_raster`, off by default; `software_raster_edge_bound`, `software_raster_vertex_reuse`): clusters of tiny triangles are rasterized in compute.
- **Visibility buffer shading** (`rendering/forward_clustered/visibility_resolve`, `visibility_resolve_multimesh`, off by default; `rendering/gpu_driven/prepass_compute_raster`): on Forward+, the depth prepass records which triangle each pixel shows, and the colour pass shades from that record once a pixel instead of drawing the triangles again; meshes and swaying plants each have their setting.

## Path tracing

- **Camera-relative tracing** (`rendering/pathtracing/relative_origin_grid`): shadows, reflections and fine detail stay exact far from the world origin.
- **Persistent instances** (`rendering/pathtracing/persistent_instances`): unchanged objects cost no per-frame work, and objects that only moved are moved in place.
- **Off-screen culling** (`rendering/pathtracing/cull_max_distance`, `cull_min_size`): small or distant unseen objects leave the trace.
- **Tiny far objects** (`rendering/pathtracing/tiny_far_cull`, `tiny_far_cull_pixels`): objects of about a pixel leave shadow and bounce rays; camera rays still meet them.
- **Opacity micromaps** (`rendering/pathtracing/opacity_micromaps`): cut-out foliage traced without any-hit shaders, at full detail and at cached cluster LOD levels.
- **Two-state micromaps for sky rays** (`rendering/pathtracing/opacity_micromap_2state_sky_visibility`; `opacity_micromap_2state_shadow_footprint`, off by default): sky visibility rays, and with the second setting light shadow rays far away, skip the alpha test at leaf edges, so sky rays see the same leaves as bounce rays.
- **Mesh LOD in the path tracer** (`rendering/pathtracing/mesh_lod`).
- **Far planes for placed trees** (`rendering/pathtracing/mesh_lod`): trees placed one by one trace three crossed micromap planes once their detail and their sway in the wind are under a few pixels; `HLOD3D` and `WorldPartition3D` give placed plants their sway bound from the weather.
- **Plant ray cards** (`rendering/pathtracing/mesh_lod_ray_cards`; `PlantGenerator.add_ray_cards()`, `ArrayMesh.ray_cards`): between a plant's full parts and its far planes, rays meet a tree of small boxes, each with its leaves baked onto three crossed cards.
- **Far tree groups** (`rendering/pathtracing/mesh_lod_plane_aggregates`): far trees on their crossed planes trace as one structure per ground cell instead of one entry per tree.
- **Grass tiles as one** (`rendering/pathtracing/grass_patches`): a resting grass tile traces as one structure of all its blades, baked on the GPU and again only when a blade's place changes.
- **Rigged plants in parts** (`rendering/pathtracing/bone_part_merge`; `RenderingServer.mesh_set_rt_bone_parts()`): trees trace as rigid parts posed at their bones, so they keep swaying without rebuilding their geometry; farther out, parts whose sway no longer shows merge, easing into each level.
- **Plants as one structure** (`rendering/pathtracing/merge_plant_parts`): the parts of a plant trace as one structure, resting or swaying, instead of one a part whose boxes all overlap.
- **Swaying plants in cages** (`rendering/pathtracing/vertex_capture_memory_budget_mb`, `sway_resting_parts`; `IN_RT_CAGE` in shaders): past a memory budget, plants in the wind are traced through cages of tetrahedra that every copy shares, keep their shape and motion vectors, and take few instances far away; a shader can leave out motion that belongs to one leaf. In a field, only the plants nearest the camera are reshaped leaf by leaf.
- **Hidden plants rest** (`rendering/pathtracing/coverage_rest`): plants almost wholly hidden behind others stop swaying until they show again.
- **Compacted ray tracing structures** (`rendering/rendering_device/acceleration_structure/compaction`): static structures shrink in video memory.
- **Structure memory by frame** (`rendering/pathtracing/blas_build_memory_budget_mb`): after a camera jump, new ray tracing geometry is built nearest first within a memory limit, and what is far appears over the next frames.
- **Structure builds beside drawing** (`rendering/rendering_device/async_compute`, `async_compute_builds_beside_draws`): where the GPU has a second compute queue, ray tracing structures build on it while the main queue draws.
- **Cluster ray tracing** (`rendering/pathtracing/cluster_acceleration_structures`, off by default; `cluster_lod`, `cluster_lod_pixel_error`, `cluster_lod_budget_mb`): RTX Mega Geometry cluster structures; each copy traces a cut of its mesh's cluster hierarchy at its screen error.
- **Partitioned ray tracing structures** (`rendering/pathtracing/partitioned_tlas`, off by default; `partitioned_tlas_partition_instances`, `partitioned_tlas_zone_size`): the scene's top-level structure is split by ground area, and each frame rebuilds only the parts whose instances changed.
- **Path traced culling** (`rendering/pathtracing/pt_only_culling`): path traced frames skip the raster-only culling work.

Settings for a large world, in `project.godot`:

```ini
[rendering]
pathtracing/persistent_instances=true
pathtracing/cull_max_distance=500.0
pathtracing/cull_min_size=0.1
pathtracing/opacity_micromaps=true
```

Test scene (2 km, prints timing and memory):

```sh
godot --path docs/bench/open_world --gpu-profile -- --count=100000 --set=rendering/pathtracing/persistent_instances:1
```

Options: `--movers=N`, `--churn=N`, `--recolor`, `--fly=S`, `--multimesh=M` (MultiMesh tiles of M meters), `--mmmove=N`, `--raster`, `--out=frame.png`. Design and measurements: [open-world geometry](https://github.com/pcanilho/berlenga/blob/main/docs/ideas/open-world-geometry.md), [persistent instances](https://github.com/pcanilho/berlenga/blob/main/docs/ideas/persistent-instances.md), [instanced forests](https://github.com/pcanilho/berlenga/blob/main/docs/ideas/instanced-forests.md), [opacity micromaps](https://github.com/pcanilho/berlenga/blob/main/docs/ideas/opacity-micromaps.md).
