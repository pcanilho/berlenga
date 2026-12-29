/**************************************************************************/
/*  rendering_perf_features.h                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

// What each speed-up did in the last drawn frame, for the benches' PERF_FEATURES line
// (RenderingServer.get_perf_feature_counters(), docs/ideas/perf-feature-audit.md): a feature that is on but reaches
// nothing shows as a zero here instead of only as a frame time nobody can explain. Written by the renderer each frame,
// read from any thread.

#pragma once

#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

#include <atomic>

enum RenderingPerfFeature : uint32_t {
	// Path tracer.
	PERF_RT_SLOTS_KEPT, // TLAS entries in persistent slots not written this frame.
	PERF_RT_SLOTS_WRITTEN,
	PERF_RT_ENTRIES_PER_FRAME, // Entries without a slot.
	PERF_RT_SLOT_RESETS, // Times every slot was dropped, over the run.
	PERF_RT_SLOT_ENTRIES_REUSED, // Entries the slots took from ranges others had given up, over the run,
	PERF_RT_SLOT_ENTRIES_ADDED, // and at their arrays' ends.
	PERF_RT_SLOT_ENTRIES_FREE_PERCENT, // Of the arrays, in no slot's range.
	PERF_RT_PLANS, // Instances planned, over the run, for their captures and for the acceleration structure.
	PERF_RT_PLANS_ON_WORKERS, // Of those, wholly on a worker: the others were handed back to the render thread.
	PERF_RT_CAPTURES, // Vertex captures listed, without those kept with their slot.
	PERF_RT_CAPTURES_SETTLED, // Of those, found current on a worker and only bound.
	PERF_RT_GPU_RECORDS, // Records the GPU writes, which the tiny far cull does not test.
	PERF_RT_TINY_TESTED,
	PERF_RT_TINY_CULLED,
	PERF_RT_SUN_CLEARANCE_PERCENT, // Of the air within the haze's reach, above everything that casts a shadow there (sun_clearance_map).
	PERF_RT_GRASS_COPIES, // Copies resting on shared variants (GrassField3D's blades).
	PERF_RT_INLINE_SHADOWS,
	PERF_RT_OMM_SURFACES, // Surfaces with an opacity micromap, waiting ones and failed ones too (rt_omm_built).
	PERF_RT_OMM_KNOWN_PERCENT, // Micro-triangles that need no alpha test.
	PERF_RT_LEAF_MATERIALS, // Traced materials that let light through without being cut out, blended or a medium.
	PERF_RT_THIN_CASTERS, // Of those, the ones rays meet without a shader (thin_shadow_ray_share).
	PERF_RT_THIN_LIGHT_KNOWN, // Of those, the ones whose light the material tells (thin_shadow_light_by_material).
	PERF_RT_SHARED_LIGHT_GROUPS, // Material hit groups whose surfaces the one lighting shader lights (shared_hit_lighting).
	PERF_RT_LIGHT_MEMORY,
	PERF_RT_RADIANCE_CELLS_PERCENT, // Radiance cache cells written lately, of a sample of the table.
	PERF_RT_RADIANCE_READY_PERCENT, // Of those, cells with samples enough for a path to end on.
	// Copies of what vertex() moves (plants, grass), by what a hit on them has to work out. Counted when the counters were
	// last asked for.
	// Copies times surfaces (a plant of a stem and a leaf surface counts twice), not hits.
	PERF_RT_MOVING_COPIES,
	PERF_RT_MOVING_SHAPED, // Captured in their pose: the hit doesn't pose them again.
	PERF_RT_MOVING_KEPT, // The hit reads what vertex() kept once a copy (RT_KEEP_0 to 2).
	PERF_RT_MOVING_CAGED, // They follow a cage, or their plant's, and the hit works out the rest of their sway itself.
	PERF_RT_MOVING_POSED_AGAIN, // The hit runs all of vertex() again.
	PERF_RT_MOVING_STILL, // In view, traced as the mesh at rest.
	PERF_RT_MOVING_OFF_VIEW, // Out of view, traced as the mesh at rest.
	PERF_RT_MOVING_FAR, // Past the capture distance in a MultiMesh split by it, in view or not: at rest.
	PERF_RT_MOVING_WAITING, // Not traced yet: their capture or hit shader is on its way.
	PERF_RT_MOVING_SHADERS, // Different shaders of the moving copies: rays that hit different ones can't be shaded together.
	PERF_RT_THIN_CASTER_COPIES, // Copies whose light only a share of the shadow rays filters.
	PERF_RT_THIN_SHARE_PERCENT, // That share for light seen directly; after a bounce it is less.
	PERF_RT_BOUNCE_HITS, // First bounces that hit a surface since the last read, counted in one pixel of 64.
	PERF_RT_BOUNCE_BEFORE_HIT_PERCENT, // Of those: ended in the radiance cache before a hit program ran.
	PERF_RT_BOUNCE_IN_HIT_PERCENT, // Ended in it by the hit program.
	PERF_RT_BOUNCE_UNLIT_PERCENT, // Left out by bounce_ray_rate.
	PERF_RT_BOUNCE_SHORT_PERCENT, // Shaded, for a hit too near for the cache's smallest cells.
	PERF_RT_BOUNCE_TRAINING_PERCENT, // Shaded, for the cache to learn from. The rest met cells with too little light yet.
	// Ray traced GI under the rasterizer.
	PERF_RT_GI_FRAMES, // Frames gathered, over the run.
	PERF_RT_GI_FALLBACKS, // Frames that asked for it and kept the raster ambient light, over the run.
	PERF_RT_GI_STAND_INS, // Of those gathered, with another shader variant while their own built.
	PERF_RT_GI_BLOCKS, // Blocks of the picture that hold a surface with gathered light.
	PERF_RT_GI_MISSING, // Blocks that hold a surface and no light.
	PERF_RT_GI_FULL_PERCENT, // Of the lit ones, with a full history: these trace at the converged rate.
	PERF_RT_GI_REFLECTION_BLOCKS, // Blocks smooth enough for a reflection ray.
	// Rasterizer.
	PERF_CULL_RECORDS, // MultiMesh records tested on the GPU, all views.
	PERF_CULL_RECORDS_DRAWN, // Read back when the counters were last asked for.
	PERF_CULL_JOBS,
	PERF_CULL_UNCUT, // MultiMesh draws too light for a job, or past its buffers.
	PERF_CULL_EMPTY, // Draws left out because their level of detail has no triangle that shows (a tree's far twigs).
	PERF_MESH_PARTS, // Instanced parts (a plant's leaves) of the MultiMesh records tested on the GPU, all views.
	PERF_MESH_PARTS_DRAWN, // Of those, drawn: their record shows, and its distance keeps them. Read back as above.
	PERF_STATE_RECORDS, // MultiMesh records (blades, plants) whose instance_state() ran, once for all their vertices.
	PERF_STATE_RECORDS_WHOLE, // Of them, those that keep all four vec4s: a grass blade's whole pose and colour.
	PERF_STATE_RECORDS_LEFT, // Those whose vertices worked it out: a buffer or a material not ready, parts of two shaders.
	PERF_CLUSTER_JOBS,
	PERF_CLUSTER_JOBS_GUESSED, // Of those, with a margin of a third of their mesh: vertex() moves it and no one declared how far (mesh_set_motion_bounds()).
	PERF_CLUSTER_JOBS_TESTED, // Cluster jobs over all the frame's runs, so one tested before and after the prepass counts twice.
	PERF_CLUSTER_JOBS_BATCHED, // Of those, in a run's one dispatch (cluster_culling_batched); the others take one each.
	PERF_CLUSTER_PAIRS, // Every copy times its mesh's clusters, over the frame's batched runs.
	PERF_CLUSTER_PAIRS_TESTED, // Of those, given a thread: the copies the instance cull kept. Read back, in 64s.
	PERF_PARTS_TESTED, // Mesh parts tested one by one in the camera's prepass, both phases, and in the shadow maps. Mobile: in its last counted frame.
	PERF_PARTS_DRAWN, // Of those, drawn.
	PERF_PARTS_UNCUT, // Drawn with their whole record, past the lists' room.
	PERF_SHADOW_PARTS, // Parts of the records offered to the shadow views' cull.
	PERF_SHADOW_PARTS_TESTED, // Of those, in draws whose parts are then tested one by one.
	PERF_PREPASS_TWO_PHASE,
	PERF_VISIBLE_RECORD_FILTER,
	PERF_MOTION_IN_PREPASS, // Moving surfaces whose motion vectors the depth prepass writes, for every record it draws.
	PERF_MOTION_IN_COLOR, // Those the colour pass writes them for, for the records that show.
	PERF_PREPASS_WRITES, // The camera's depth prepass: 0 depth alone, 1 triangle IDs too, 2 normals, 3 both. Normals run whole materials.
	PERF_NORMALS_AFTER_DEPTH, // 1: the normals were drawn over the finished depth, for the pixels that show; prepass_draws_material counts them.
	PERF_SSAO_NORMALS_FROM_DEPTH, // 1: ambient occlusion rebuilt its normals from the depth, so no material ran for them.
	PERF_RESOLVED_MULTIMESHES, // MultiMesh surfaces the visibility resolve shades.
	PERF_RESOLVE_OFFERED, // Of these: the camera's MultiMesh surfaces, while visibility_resolve_multimesh is on.
	PERF_RESOLVE_LEFT_SURFACE, // Those left to the forward draw, by reason (VisibilityResolve::LeftOut).
	PERF_RESOLVE_LEFT_INSTANCE,
	PERF_RESOLVE_LEFT_MATERIAL,
	PERF_RESOLVE_LEFT_WAITING,
	PERF_RESOLVE_LEFT_BUFFERS,
	PERF_SHADOW_VIEWS, // Sun cascades drawn.
	PERF_SHADOW_VIEWS_MASKED, // Of those, drawn without the casters nothing seen receives.
	PERF_COMPUTE_SHADOW_KTRIS, // Thousand triangles of the sun's cascades drawn in compute, of the records the GPU kept.
	PERF_COMPUTE_SHADOW_ALL_KTRIS, // All of the cascades': --verbose tells why the others were not (COMPUTE_RASTER_REACH).
	PERF_COMPUTE_CAMERA_KTRIS, // The same of the camera's depth prepass.
	PERF_COMPUTE_CAMERA_ALL_KTRIS,
	PERF_GROUND_SEARCHES_WORKER, // Searches for the ground pages a view needs, over the run: on a worker,
	PERF_GROUND_SEARCHES_KEPT, // the last frame's kept, for a view that stands still,
	PERF_GROUND_SEARCHES_UPDATE, // and in the node's update (the first, and after a jump).
	PERF_GROUND_PAGES_WANTED, // What the last search found.
	PERF_GROUND_REQUESTS, // Page requests the picture sent back, counted on that worker.
	PERF_GROUND_TILES_UPDATES, // Updates of the player's patch of ground (which tiles are fine), over the run,
	PERF_GROUND_TILES_HIDDEN, // those left out while the patch is hidden,
	PERF_GROUND_LEDGE_SEARCHES, // and those that searched the ground for ledges again.
	PERF_WATER_LIGHT_SENT, // Light values (sun, sky, lamps) the water nodes set on their materials, over the run,
	PERF_WATER_LIGHT_KEPT, // and those the materials held already.
	PERF_WATER_GRIDS_READ, // Wave grids read back from the GPU for heights on the CPU (two for each cascade of a water).
	PERF_WATER_BATCH_PRODUCERS, // Waters there were at each batch of height reads (WorldWater::heights_at).
	PERF_WATER_BATCH_ASKED, // Of those, asked: the rest have no water in the batch's box.
	PERF_SKY_COMPUTE, // 1 on the async queue, 2 on the main queue, 0 raster.
	PERF_SKY_SPECIALIZED,
	PERF_SKY_TABLE_TEXELS,
	PERF_STOCHASTIC_FILTERING,
	PERF_HEIGHT_FIELD_DRAWS, // Particle height fields (the rain's and the snow's shelter) drawn from the scene, over the run.
	PERF_HEIGHT_FIELD_WHOLE, // Of those, with all that stands still in it, not only what moves over a kept layer.
	PERF_HEIGHT_FIELD_KTRIS, // Thousands of triangles sent for them, over the run.
	PERF_SHELTER_IDLE, // Updates of RainFall3D and SnowFall3D that left theirs alone, nothing falling, over the run.
	PERF_SNOW_FALL_ASLEEP, // Updates of SnowFall3D that ended there, no snow in the air, over the run,
	PERF_SNOW_COVER_ASLEEP, // and of SnowCover3D that left out what only snow and ice read.
	// Both.
	PERF_ASYNC_GROUPS, // Pass groups run on an async compute queue, over the run.
	PERF_ASYNC_BESIDE, // Main queue commands recorded beside them, over the run: none means no overlap.
	PERF_ASYNC_EARLY, // Groups started beside the last frame's tail, over the run.
	PERF_ASYNC_KEPT, // Groups meant for an async queue that ran on the main one, over the run: something they wait for is on another queue.
	PERF_TEXTURES_STREAMED,
	PERF_TEXTURES_MB, // What the streamed textures hold now.
	PERF_TEXTURES_FULL_MB, // What they would hold with every mip.
	// Work kept off the frame as the camera moves, all over the run (docs/ideas/perf-feature-audit.md, "On foot").
	PERF_GROUND_MOVES, // Times GroundSurface3D's patch stepped to its next place.
	PERF_GROUND_MOVES_AHEAD, // Of those, with every new height sampled in the frames before.
	PERF_GROUND_HEIGHTS_AHEAD, // Heights it read for the place a walk comes to next.
	PERF_GROUND_HEIGHTS_ON_WORKERS, // Of those, on a worker.
	PERF_OBSTACLE_CELLS_WORKER, // RockField3D's cells of stones the plants keep out of, placed or read on workers.
	PERF_OBSTACLE_CELLS_MAIN, // The same in get_obstacles(), the frame waiting for them.
	PERF_RELIEF_MOVES, // Times Landscape3D's relief map stepped.
	PERF_RELIEF_MOVES_SPREAD, // Of those, drawn over the frames before.
	PERF_WATER_STEPS, // Frames in which a sea or lake had a step due, summed over the bodies of water (PhysXWaterSurface3D),
	PERF_WATER_STEPS_RESTED, // and those in which it rested, as no view saw it and nobody needed it.
	PERF_CONTACT_MAPS, // Contact maps the waters built.
	PERF_CONTACT_MAPS_WORKER, // Of those, on a worker.
	PERF_CONTACT_MAPS_WAITED, // Of those, not ready when they were due: the frame waited.
	PERF_CONTACT_MAPS_FAR, // Not built: moves of the camera with the water nowhere near.
	// How much of what it is for each of these reaches (tools/perf_reach.json).
	PERF_RT_REORDERING, // Shader execution reordering: 2 through NVIDIA's extension, 1 through the EXT one, 0 none.
	PERF_RT_OMM_BUILT, // Of rt_omm_surfaces, those whose micromap is built.
	PERF_RT_GRASS_TILES, // Resting grass tiles traced.
	PERF_RT_GRASS_PATCHES, // Of those, traced as one instance.
	PERF_RT_PLANT_PARTS, // TLAS entries of plants' parts that could join their plant's BLAS.
	PERF_RT_PLANT_PARTS_MERGED, // Of those, traced in it.
	PERF_RT_PLANTS_MERGED, // The entries that stand for them.
	PERF_RT_PARTS_SWAYED, // TLAS entries of resting parts the GPU moves by their plant's pose.
	PERF_RT_PLANT_GROUPS, // MultiMeshes of near plants that vertex_capture_triangle_budget shares out copy by copy.
	PERF_RT_PLANT_GROUPS_CAGED, // Of those, with their copies on cages, all or all but the nearest: the others wait for cages.
	PERF_RT_PLANTS_CAPTURED, // The nearest copies, captured one by one.
	PERF_SHADOW_CASCADES, // Sun cascades there are: shadow_views of them are drawn, the rest kept.
	PERF_SHADOW_THINNED_RECORDS, // Records of the culling jobs that thin what a shadow texel can't tell apart.
	PERF_GROUND_DRAWS, // The landscape's draws.
	PERF_GROUND_DRAWS_PAGE, // Of those, drawn whole with the page shader.
	PERF_GROUND_DRAWS_SPLIT, // Of those, drawn with both, each on its own pixels.
	PERF_GROUND_SERVED_PERCENT, // Of the sampled ground pixels, those a baked page serves, on either renderer.
	PERF_GROUND_PAGES_PERCENT, // Of the raster ground's sampled pixels, those drawn from a page and not by the full material.
	PERF_GROUND_SHADERS, // Ground shaders written, over the run,
	PERF_GROUND_SHADERS_TABLE, // and those whose noise reads the table (noise_from_table).
	PERF_GROUND_SHADERS_SCALE_MAP, // Of those too, the ones whose near ground reads its relief's limits from a map (relief_scale_from_map).
	PERF_WATER_SKY_BAKES, // Pictures of the sky baked and read back for the water's mirror (one for all the water under it).
	PERF_FAR_SHELL_TILES, // Tiles of the far plants' shell built (VegetationField3D).
	PERF_FAR_SHELL_TILES_WORKER, // Of those, on a worker.
	PERF_FAR_SHELL_TILES_WAITED, // Of those, not ready when they were due: the frame waited.
	PERF_PLANT_KINDS_LEFT_IN, // A tile's plants of one species that were to go and waited for a later step's time.
	PERF_PLANT_SWAY_READ_BACK, // Plant meshes read back from the GPU to learn how far they sway: a frame waited for each.
	PERF_PLANT_KINDS_LOOKED, // Species of streamed plant tiles looked at for a change, over the frames (VegetationField3D).
	PERF_PLANT_KINDS_BUILT, // Species of a tile put into the scene, or put in again with more of their plants.
	PERF_PLANTS_PRESSED_ANEW, // Plants drawn anew because the trample map changed where they stand.
	PERF_PLANT_CELLS_BOUNDED, // Plant cells whose wind bound was worked out: once each, and all of them when the wind's changes.
	PERF_MULTIMESH_BUFFERS_MADE_ONCE, // MultiMeshes whose first records buffer already had room for motion vectors.
	PERF_GRASS_TILES, // Tiles of blades built, near and far (GrassField3D).
	PERF_GRASS_TILES_WORKER, // Of those, filled on a worker.
	PERF_GRASS_TILES_WAITED, // Of those, not ready when they were due: the frame waited.
	PERF_GRASS_SHADE_GRIDS, // Tiles of blades that asked the undergrowth for its shade (GrassField3D.undergrowth_field),
	PERF_GRASS_SHADE_GRIDS_KEPT, // and those whose ground was known from an earlier fill of the tile.
	PERF_GRASS_SHADE_GRIDS_WORKER, // Of all of them, those worked out off the main thread.
	PERF_TRUNK_SEARCHES, // Searches for the trunks near the camera (VegetationField3D::get_trunks_near()),
	PERF_TRUNK_CELLS_ASKED, // the cells with trunks they asked,
	PERF_TRUNK_CELLS_PASSED, // and the field's other children, no longer looked at.
	PERF_GRASS_FLOOD_MAPS, // Maps of the last flood's mark read round the camera,
	PERF_GRASS_FLOOD_MAPS_DRY, // and those no water had reached: nothing is made or sampled.
	PERF_GRASS_CURRENT_READS, // Places the grass read the water at, to lie down in its current (WaterCurrentBend).
	PERF_DOWNLOADS_LARGE, // Asynchronous downloads from the GPU of 16 KB or more, over the run,
	PERF_DOWNLOADS_REUSED, // and those that landed in an array an earlier one had left.
	PERF_CLOUD_BAKES, // Rounds of the clouds' shadow maps and light grid worked out on the processor, over the run,
	PERF_CLOUD_BAKES_DRAWN, // those that drew each cloud once for the whole round (all but under a very low sun),
	PERF_CLOUD_BAKE_US, // and the time the workers spent on them, in microseconds.
	PERF_RT_CAPTURES_UNPOSED, // Captures of plants whose pose no compute pass wrote: vertex() works it out again.
	PERF_SHADOW_VIEWS_TOTAL, // Sun cascades drawn over the run: of shadow_cascades_total, what the turns of the far ones leave.
	PERF_SHADOW_CASCADES_TOTAL,
	PERF_SHADOW_NEAR_LAYERS_TOTAL, // Of shadow_views_total, those before far_cascades_from whose still casters have a kept layer.
	PERF_SHADOW_NEAR_LAYERS_KEPT_TOTAL, // Of those, the layer kept: only what moves is drawn.
	PERF_SHADOW_FAR_LAYERS_TOTAL, // As the two above, from far_cascades_from on.
	PERF_SHADOW_FAR_LAYERS_KEPT_TOTAL,
	PERF_SHADOW_SHARED_JOBS, // Culling jobs that serve several sun cascades with one draw.
	PERF_CUTOUT_SURFACES, // Opaque surfaces of the camera whose shader cuts pixels out.
	PERF_CUTOUT_SURFACES_SKIPPED, // Of those, drawn in the colour pass without testing the cut again.
	PERF_GATED_SURFACES, // Opaque surfaces whose shader has an effect with regions (shader_set_region_gate()).
	PERF_GATED_SURFACES_OFF, // Of those, drawn with at least one such effect left out.
	PERF_NORMALS_SURFACES_OFFERED, // Surfaces with a colour material (the ground) in the depth pass that writes normals.
	PERF_NORMALS_SURFACES_COLOR, // Surfaces that the depth pass writing normals draws with their colour material (the ground from its pages).
	PERF_CULL_RECORDS_PREPASS, // cull_records_drawn as the depth prepass had it: the colour pass draws fewer. 0: not culled again for it.
	PERF_CULL_JOBS_RUN, // Culling jobs run for the frame, one again for each of its culls (two-phase prepass, colour pass).
	PERF_CULL_DISPATCHES, // The dispatches that ran them: batched, a few for all.
	PERF_CULL_RECORDS_OCCLUDED, // Records left out of the colour pass as the prepass's depth hides their box.
	PERF_CULL_RECORDS_UNMARKED, // Records left out of it as no pixel of the prepass kept one of their triangles.
	PERF_LAMP_LAYERS_TOTAL, // Lamp shadow views drawn over the run that have a kept layer.
	PERF_LAMP_LAYERS_KEPT_TOTAL, // Of those, the layer kept: only what moves is drawn.
	PERF_SKY_FRAMES_TOTAL, // Frames of the sky's screen pass over the run.
	PERF_SKY_FRAMES_RESTED, // Of those, not drawn: the radiance had its turn.
	PERF_SKY_FRAMES_HIDDEN_DUE, // Of those, drawn outside the turns that take what the scene hides along.
	PERF_SKY_FRAMES_HIDDEN_SKIPPED, // Of sky_frames_hidden_due, drawn without it.
	PERF_RT_MATERIALS, // Materials of the path tracer's last built pipeline.
	PERF_RT_MATERIALS_CHEAP, // Of those, with a hit shader of their own for a far or rough camera hit.
	PERF_RT_MATERIALS_DIFFUSE, // Of those, with one for rays past a diffuse bounce.
	PERF_RT_FEATURES_LEFT_OUT, // Effects compiled out of the path tracer: the scene has none.
	PERF_GROUND_PAGES_HELD_PERCENT, // Of the ground pixels that asked for a page, those whose own page is held.
	PERF_GROUND_PAGES_COARSER_PERCENT, // Those the page one level coarser serves meanwhile.
	PERF_GROUND_PAGES_BAKED, // Ground pages baked, over the run,
	PERF_GROUND_PAGE_BURSTS, // and the frames that could bake bake_budget of them and not steady_bake_budget.
	PERF_GROUND_BAKE_GROUPS, // The groups those pages were baked in: up to four together, each group waiting for the one before.
	PERF_BUFFER_READS, // Buffers (meshes, most of them) read back from the card in the middle of a frame, over the run.
	PERF_BUFFER_READS_ASIDE, // Of those, copied on the transfer queue: the others waited for every frame in flight.
	PERF_SHADER_VARIANTS_COMPILED, // Since the start: shader variants compiled from source, neither baked nor cached.
	PERF_RT_BUDGET_INSTANCES, // Instances in the ray list, for the captures' memory budget,
	PERF_RT_BUDGET_WEIGHED, // and those it had to look into: the rest have nothing to capture, or rest anyway.
	PERF_RT_BUDGET_WHOLE, // Frames that had to look again, into every one, over the run.
	PERF_RT_CAGES_ASKED, // Instances asked for cage corners to capture, in the last view drawn: those the budget listed, or all of them.
	PERF_RT_CAGES_CAPTURED, // Surfaces whose corners were captured.
	PERF_SCREEN_READERS, // Surfaces that read the screen (water, glass) tested against the camera's depth.
	PERF_SCREEN_READERS_DRAWN, // Of those, some pixel sees and so drawn.
	PERF_SHADING_BARRIERS, // Barriers that wait for fragments, since the start.
	PERF_SHADING_BARRIERS_VERTEX, // Of those, the ones that hold back vertex work too: no overlap between those passes.
	PERF_MOBILE_OCCLUSION, // The camera's plants were drawn in two phases (0: resting, or off).
	PERF_MOBILE_OCCLUSION_HIDDEN_KTRIS, // Thousands of triangles the last count found hidden behind others, and left out.
	PERF_STATE_JOBS, // MultiMeshes whose state_records were worked out.
	PERF_STATE_JOBS_BATCHED, // Of those, in one dispatch with the others of their material.
	PERF_RT_MATERIALS_CUTOUT, // Of rt_materials, those that run an any-hit to cut the surface out.
	PERF_RT_MATERIALS_CUTOUT_ALBEDO, // Of those, by the albedo's alpha alone, not by the whole fragment().
	PERF_RT_MATERIALS_DISCARD_SOLID, // Of rt_materials, those solid by ignore_raster_only_discards: only raster meets their discard.
	PERF_RT_COPIES, // Copies of surfaces the path tracer traces, but procedural ones.
	PERF_RT_COPIES_OPAQUE, // Of those, passed by shadow rays without an any-hit.
	PERF_MOTION_COPIES, // Copies in the MultiMeshes of motion_in_prepass and motion_in_color that a vertex() moves.
	PERF_MOTION_COPIES_ONE_CALL, // Of those, whose vertex() gives its own PREVIOUS_VERTEX: run once a vertex, not once a frame's pose.
	PERF_CULL_RECORDS_RANGED, // Of cull_records, those cut or faded by their own distance, not by the whole MultiMesh's.
	PERF_CULL_RECORDS_COARSER, // Of cull_records_drawn, those at a coarser level than their MultiMesh's nearest.
	PERF_SHADOW_TURNS_TOTAL, // Of shadow_views_total, those of cascades drawn only every few frames.
	PERF_SHADOW_TURNS_MASKED_TOTAL, // Of those, drawn without the casters nothing seen receives, until the next turn.
	PERF_SHADOW_KEPT_MOVERS_TOTAL, // Kept sun cascades that drew only what moves over them, over the run.
	PERF_RT_CAGE_JOBS_KEPT, // Plant copies on animated cages whose jobs stay on the GPU between frames.
	PERF_RT_CAGE_JOBS_SENT, // Of those, sent again this frame: their level changed, or a neighbour's.
	PERF_PREPASS_DRAWS, // Surfaces the camera's depth pass draws.
	PERF_PREPASS_DRAWS_MATERIAL, // Of those, running their whole material for normals and roughness.
	PERF_RT_MATERIAL_FEATURES, // The RT_MATERIAL_FEATURE_* bits of the last trace.
	PERF_RT_OMM_TWO_STATE, // The hit shaders were built to read micromaps two-state on indirect rays.
	PERF_RT_SKY_AFTER_TRACE, // The sky was drawn after the trace and composited.
	PERF_EFFECT_MAPS, // Weather, snow and mud maps published to the materials,
	PERF_EFFECT_MAPS_EMPTY, // and those with nothing on them, which the materials skip.
	PERF_RT_CAPTURE_DRAWS, // Vertex captures drawn.
	PERF_RT_CAPTURE_CALLS, // The indirect calls that drew them.
	PERF_RT_MM_JOBS_KEPT, // Surfaces of resting MultiMesh copies whose record jobs stay on the GPU between frames,
	PERF_RT_MM_JOBS_SENT, // and those sent this frame: the ones written since.
	PERF_RT_MM_JOBS_SENT_TOTAL, // Over the run,
	PERF_RT_MM_JOB_FRAMES_SENT, // and the frames that sent any.
	PERF_RT_CAGES_SEARCHED, // Running total: captured cages that were not where the last frame had them.
	PERF_RT_CAGES_IN_PLACE, // Caged plants captured in last frame's order, found without a lookup (of rt_cages_captured).
	PERF_ADDRESS_READS, // Buffers that lists read by address, named one by one to the frame graph last frame,
	PERF_ADDRESS_READS_SETTLED, // and those of them it had nothing to order: no write for many frames.
	PERF_RT_BLENDED_INSTANCES, // Instances with a blended surface in the last acceleration structure: 0 lets the path tracer leave their code out.
	PERF_CULL_LEVEL_DRAWS, // Indirect draws of culled MultiMeshes that draw several levels of detail in a pass, one a level,
	PERF_CULL_LEVEL_DRAWS_JOINED, // and those of them sent in one call with their MultiMesh's others.
	PERF_HALF_RESOLUTION_ASKED, // Blended surfaces drawn whose shader asks for render_mode half_resolution (Mobile),
	PERF_HALF_RESOLUTION_DRAWN, // and those drawn at half the pixels each way.
	PERF_RATE_TILES, // Tiles of the picture that adaptive shading rates (rendering/vrs/mode) chose a rate for.
	PERF_RATE_TILES_COARSE, // Of those, shaded at less than one fragment a pixel, but for the surfaces that keep full rate.
	PERF_RATE_SHADED_PERCENT, // Fragments a hundred pixels ask for at those rates. The three are 0 where the device has none.
	PERF_SHADE_ONCE_ASKED, // Surfaces drawn whose shader asks for render_mode shade_once (Mobile),
	PERF_SHADE_ONCE_DRAWN, // and those that shaded each of their pixels once.
	PERF_OBJECT_MOTION_DRAWS, // Mobile, the last view upscaled so: draws of what moves by itself, for a temporal upscaler's motion vectors,
	PERF_OBJECT_MOTION_LISTED, // and the opaque draws they were picked from.
	PERF_TEMPORAL_UPSCALES, // Mobile: views a temporal upscaler (GSR 2, MetalFX) drew the output of, since the start.
	// Streamed geometry the raster draws from its pages (rendering/streaming/raster_pages).
	PERF_PAGED_SURFACES, // Of the camera's opaque list.
	PERF_PAGE_CLUSTERS_HELD_BACK, // Clusters of those the prepass left to its second phase: hidden in the last frame.
	PERF_PAGE_CLUSTERS_TESTED, // Clusters the colour pass tested against the depth pyramid,
	PERF_PAGE_CLUSTERS_HIDDEN, // those of them it did not draw.
	PERF_PAGE_CLUSTERS_SMALL, // Of the drawn ones, those under 16 pixels across,
	PERF_PAGE_KTRIS_DRAWN, // and the thousands of triangles they all hold.
	PERF_FEATURE_MAX,
};

inline std::atomic<int64_t> rendering_perf_features[PERF_FEATURE_MAX];
// Set by a read of the counters: the next frame copies the GPU's own counts back (without a stall). A bit each.
enum RenderingPerfReadback : uint32_t {
	PERF_READBACK_CULL = 1,
	PERF_READBACK_RADIANCE = 2,
	PERF_READBACK_PARTS = 4,
	PERF_READBACK_PLANTS = 8, // Counted on the processor, but over every part.
	PERF_READBACK_RT_MOVING = 16,
	PERF_READBACK_CLUSTERS = 32,
	PERF_READBACK_COMPUTE_RASTER = 64,
	PERF_READBACK_LEAVES = 128, // Counted on the CPU, but only when asked for.
	PERF_READBACK_PREPASS = 256,
	PERF_READBACK_SCREEN_READERS = 512,
	PERF_READBACK_RT_GI = 1024,
	PERF_READBACK_MOTION = 2048, // As PLANTS: over every moving surface.
	PERF_READBACK_RATES = 4096,
	PERF_READBACK_PAGE_CLUSTERS = 8192,
};
inline std::atomic<uint32_t> rendering_perf_features_readback{ 0 };

// Whether p_readback was asked for since the last call.
inline bool perf_feature_take_readback(RenderingPerfReadback p_readback) {
	return (rendering_perf_features_readback.fetch_and(~uint32_t(p_readback), std::memory_order_relaxed) & p_readback) != 0;
}

inline void perf_feature_set(RenderingPerfFeature p_feature, int64_t p_value) {
	rendering_perf_features[p_feature].store(p_value, std::memory_order_relaxed);
}

// A frame can draw several scenes (small bakes, inset views): the counts that stand for one render are those of the
// frame's largest by pixels times instances, at least half the largest of the frame before (dynamic resolution moves
// it). Render thread only.
struct RenderingPerfRender {
	uint64_t frame = UINT64_MAX;
	int64_t largest = 0; // Of this frame's renders so far.
	int64_t largest_before = 0;
	bool counted = false; // The render under way.
};
inline RenderingPerfRender rendering_perf_render;

inline void perf_render_begin(uint64_t p_frame, int64_t p_size) {
	RenderingPerfRender &r = rendering_perf_render;
	if (r.frame != p_frame) {
		r.frame = p_frame;
		r.largest_before = r.largest;
		r.largest = 0;
	}
	r.counted = p_size > 0 && p_size >= r.largest && p_size >= r.largest_before / 2;
	r.largest = p_size > r.largest ? p_size : r.largest;
}

inline void perf_render_skip() { // A reflection probe's faces.
	rendering_perf_render.counted = false;
}

inline bool perf_render_counted() {
	return rendering_perf_render.counted;
}

inline void perf_feature_add(RenderingPerfFeature p_feature, int64_t p_value) {
	rendering_perf_features[p_feature].fetch_add(p_value, std::memory_order_relaxed);
}

// For what a frame does once, in whichever of its renders comes first (a MultiMesh's instance state): the frame's sum,
// which the next frame's first render publishes. Render thread.
inline void perf_feature_add_render(RenderingPerfFeature p_feature, int64_t p_value, uint64_t p_frame) {
	static uint64_t frames[PERF_FEATURE_MAX] = {};
	static int64_t sums[PERF_FEATURE_MAX] = {};
	if (frames[p_feature] != p_frame) {
		perf_feature_set(p_feature, sums[p_feature]);
		frames[p_feature] = p_frame;
		sums[p_feature] = 0;
	}
	sums[p_feature] += p_value;
}

inline Dictionary perf_features_get() {
	static const char *names[] = {
		"rt_slots_kept",
		"rt_slots_written",
		"rt_entries_per_frame",
		"rt_slot_resets",
		"rt_slot_entries_reused",
		"rt_slot_entries_added",
		"rt_slot_entries_free_percent",
		"rt_plans",
		"rt_plans_on_workers",
		"rt_captures",
		"rt_captures_settled",
		"rt_gpu_records",
		"rt_tiny_tested",
		"rt_tiny_culled",
		"rt_sun_clearance_percent",
		"rt_grass_copies",
		"rt_inline_shadows",
		"rt_omm_surfaces",
		"rt_omm_known_percent",
		"rt_leaf_materials",
		"rt_thin_casters",
		"rt_thin_light_known",
		"rt_shared_light_groups",
		"rt_light_memory",
		"rt_radiance_cells_percent",
		"rt_radiance_ready_percent",
		"rt_moving_copies",
		"rt_moving_shaped",
		"rt_moving_kept",
		"rt_moving_caged",
		"rt_moving_posed_again",
		"rt_moving_still",
		"rt_moving_off_view",
		"rt_moving_far",
		"rt_moving_waiting",
		"rt_moving_shaders",
		"rt_thin_caster_copies",
		"rt_thin_share_percent",
		"rt_bounce_hits",
		"rt_bounce_before_hit_percent",
		"rt_bounce_in_hit_percent",
		"rt_bounce_unlit_percent",
		"rt_bounce_short_percent",
		"rt_bounce_training_percent",
		"rt_gi_frames",
		"rt_gi_fallbacks",
		"rt_gi_stand_ins",
		"rt_gi_blocks",
		"rt_gi_missing",
		"rt_gi_full_percent",
		"rt_gi_reflection_blocks",
		"cull_records",
		"cull_records_drawn",
		"cull_jobs",
		"cull_uncut",
		"cull_empty",
		"mesh_parts",
		"mesh_parts_drawn",
		"state_records",
		"state_records_whole",
		"state_records_left",
		"cluster_jobs",
		"cluster_jobs_guessed",
		"cluster_jobs_tested",
		"cluster_jobs_batched",
		"cluster_pairs",
		"cluster_pairs_tested",
		"parts_tested",
		"parts_drawn",
		"parts_uncut",
		"shadow_parts",
		"shadow_parts_tested",
		"prepass_two_phase",
		"visible_record_filter",
		"motion_in_prepass",
		"motion_in_color",
		"prepass_writes",
		"normals_after_depth",
		"ssao_normals_from_depth",
		"resolved_multimeshes",
		"resolve_offered",
		"resolve_left_surface",
		"resolve_left_instance",
		"resolve_left_material",
		"resolve_left_waiting",
		"resolve_left_buffers",
		"shadow_views",
		"shadow_views_masked",
		"compute_shadow_ktris",
		"compute_shadow_all_ktris",
		"compute_camera_ktris",
		"compute_camera_all_ktris",
		"ground_searches_worker",
		"ground_searches_kept",
		"ground_searches_update",
		"ground_pages_wanted",
		"ground_requests",
		"ground_tiles_updates",
		"ground_tiles_hidden",
		"ground_ledge_searches",
		"water_light_sent",
		"water_light_kept",
		"water_grids_read",
		"water_batch_producers",
		"water_batch_asked",
		"sky_compute",
		"sky_specialized",
		"sky_table_texels",
		"stochastic_filtering",
		"height_field_draws",
		"height_field_whole",
		"height_field_ktris",
		"shelter_idle",
		"snow_fall_asleep",
		"snow_cover_asleep",
		"async_groups",
		"async_beside",
		"async_early",
		"async_kept",
		"textures_streamed",
		"textures_mb",
		"textures_full_mb",
		"ground_moves",
		"ground_moves_ahead",
		"ground_heights_ahead",
		"ground_heights_on_workers",
		"obstacle_cells_worker",
		"obstacle_cells_main",
		"relief_moves",
		"relief_moves_spread",
		"water_steps",
		"water_steps_rested",
		"contact_maps",
		"contact_maps_worker",
		"contact_maps_waited",
		"contact_maps_far",
		"rt_reordering",
		"rt_omm_built",
		"rt_grass_tiles",
		"rt_grass_patches",
		"rt_plant_parts",
		"rt_plant_parts_merged",
		"rt_plants_merged",
		"rt_parts_swayed",
		"rt_plant_groups",
		"rt_plant_groups_caged",
		"rt_plants_captured",
		"shadow_cascades",
		"shadow_thinned_records",
		"ground_draws",
		"ground_draws_page",
		"ground_draws_split",
		"ground_served_percent",
		"ground_pages_percent",
		"ground_shaders_total",
		"ground_shaders_noise_table_total",
		"ground_shaders_scale_map_total",
		"water_sky_bakes",
		"far_shell_tiles",
		"far_shell_tiles_worker",
		"far_shell_tiles_waited",
		"plant_kinds_left_in",
		"plant_sway_read_back",
		"plant_kinds_looked",
		"plant_kinds_built",
		"plants_pressed_anew",
		"plant_cells_bounded",
		"multimesh_buffers_made_once",
		"grass_tiles",
		"grass_tiles_worker",
		"grass_tiles_waited",
		"grass_shade_grids",
		"grass_shade_grids_kept",
		"grass_shade_grids_worker",
		"trunk_searches",
		"trunk_cells_asked",
		"trunk_cells_passed",
		"grass_flood_maps",
		"grass_flood_maps_dry",
		"grass_current_reads",
		"downloads_large",
		"downloads_reused",
		"cloud_bakes",
		"cloud_bakes_drawn",
		"cloud_bake_us",
		"rt_captures_unposed",
		"shadow_views_total",
		"shadow_cascades_total",
		"shadow_near_layers_total",
		"shadow_near_layers_kept_total",
		"shadow_far_layers_total",
		"shadow_far_layers_kept_total",
		"shadow_shared_jobs",
		"cutout_surfaces",
		"cutout_surfaces_skipped",
		"gated_surfaces",
		"gated_surfaces_off",
		"normals_surfaces_offered",
		"normals_surfaces_color",
		"cull_records_prepass",
		"cull_jobs_run",
		"cull_dispatches",
		"cull_records_occluded",
		"cull_records_unmarked",
		"lamp_layers_total",
		"lamp_layers_kept_total",
		"sky_frames_total",
		"sky_frames_rested",
		"sky_frames_hidden_due",
		"sky_frames_hidden_skipped",
		"rt_materials",
		"rt_materials_cheap",
		"rt_materials_diffuse",
		"rt_features_left_out",
		"ground_pages_held_percent",
		"ground_pages_coarser_percent",
		"ground_pages_baked_total",
		"ground_page_bursts_total",
		"ground_bake_groups_total",
		"buffer_reads",
		"buffer_reads_aside",
		"shader_variants_compiled",
		"rt_budget_instances",
		"rt_budget_weighed",
		"rt_budget_whole",
		"rt_cages_asked",
		"rt_cages_captured",
		"screen_readers",
		"screen_readers_drawn",
		"shading_barriers",
		"shading_barriers_vertex",
		"mobile_occlusion",
		"mobile_occlusion_hidden_ktris",
		"state_jobs",
		"state_jobs_batched",
		"rt_materials_cutout",
		"rt_materials_cutout_albedo",
		"rt_materials_discard_solid",
		"rt_copies",
		"rt_copies_opaque",
		"motion_copies",
		"motion_copies_one_call",
		"cull_records_ranged",
		"cull_records_coarser",
		"shadow_turns_total",
		"shadow_turns_masked_total",
		"shadow_kept_movers_total",
		"rt_cage_jobs_kept",
		"rt_cage_jobs_sent",
		"prepass_draws",
		"prepass_draws_material",
		"rt_material_features",
		"rt_omm_two_state",
		"rt_sky_after_trace",
		"effect_maps",
		"effect_maps_empty",
		"rt_capture_draws",
		"rt_capture_calls",
		"rt_mm_jobs_kept",
		"rt_mm_jobs_sent",
		"rt_mm_jobs_sent_total",
		"rt_mm_job_frames_sent",
		"rt_cages_searched",
		"rt_cages_in_place",
		"address_reads",
		"address_reads_settled",
		"rt_blended_instances",
		"cull_level_draws",
		"cull_level_draws_joined",
		"half_resolution_asked",
		"half_resolution_drawn",
		"rate_tiles",
		"rate_tiles_coarse",
		"rate_shaded_percent",
		"shade_once_asked",
		"shade_once_drawn",
		"object_motion_draws",
		"object_motion_listed",
		"temporal_upscales",
		"paged_surfaces",
		"page_clusters_held_back",
		"page_clusters_tested",
		"page_clusters_hidden",
		"page_clusters_small",
		"page_ktris_drawn",
	};
	static_assert(std_size(names) == PERF_FEATURE_MAX);
	Dictionary counters;
	for (uint32_t i = 0; i < PERF_FEATURE_MAX; i++) {
		counters[names[i]] = rendering_perf_features[i].load(std::memory_order_relaxed);
	}
	rendering_perf_features_readback.store(PERF_READBACK_CULL | PERF_READBACK_RADIANCE | PERF_READBACK_PARTS | PERF_READBACK_PLANTS | PERF_READBACK_RT_MOVING | PERF_READBACK_CLUSTERS | PERF_READBACK_COMPUTE_RASTER | PERF_READBACK_LEAVES | PERF_READBACK_PREPASS | PERF_READBACK_SCREEN_READERS | PERF_READBACK_RT_GI | PERF_READBACK_MOTION | PERF_READBACK_RATES | PERF_READBACK_PAGE_CLUSTERS, std::memory_order_relaxed);
	return counters;
}
