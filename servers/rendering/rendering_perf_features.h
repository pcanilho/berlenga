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
	PERF_RT_PLANS, // Instances planned, over the run, for their captures and for the acceleration structure.
	PERF_RT_PLANS_ON_WORKERS, // Of those, wholly on a worker: the others were handed back to the render thread.
	PERF_RT_CAPTURES, // Vertex captures listed, without those kept with their slot.
	PERF_RT_CAPTURES_SETTLED, // Of those, found current on a worker and only bound.
	PERF_RT_GPU_RECORDS, // Records the GPU writes, which the tiny far cull does not test.
	PERF_RT_TINY_TESTED,
	PERF_RT_TINY_CULLED,
	PERF_RT_GRASS_COPIES, // Copies resting on shared variants (GrassField3D's blades).
	PERF_RT_INLINE_SHADOWS,
	PERF_RT_OMM_SURFACES, // Surfaces with an opacity micromap, waiting ones and failed ones too (rt_omm_built).
	PERF_RT_OMM_KNOWN_PERCENT, // Micro-triangles that need no alpha test.
	PERF_RT_LIGHT_MEMORY,
	PERF_RT_RADIANCE_CELLS_PERCENT, // Radiance cache cells written lately, of a sample of the table.
	PERF_RT_RADIANCE_READY_PERCENT, // Of those, cells with samples enough for a path to end on.
	// Copies of what vertex() moves (plants, grass), by what a hit on them has to work out. Counted when the counters were
	// last asked for.
	PERF_RT_MOVING_COPIES,
	PERF_RT_MOVING_SHAPED, // Captured in their pose: the hit doesn't pose them again.
	PERF_RT_MOVING_KEPT, // The hit reads what vertex() kept once a copy (RT_KEEP_0 to 2).
	PERF_RT_MOVING_CAGED, // They follow a cage, or their plant's, and the hit works out the rest of their sway itself.
	PERF_RT_MOVING_POSED_AGAIN, // The hit runs all of vertex() again.
	PERF_RT_MOVING_STILL, // In view, traced as the mesh at rest.
	PERF_RT_MOVING_OFF_VIEW, // Out of view, traced as the mesh at rest.
	PERF_RT_MOVING_WAITING, // Not traced yet: their capture or hit shader is on its way.
	PERF_RT_THIN_CASTER_COPIES, // Copies whose light only a share of the shadow rays filters.
	PERF_RT_THIN_SHARE_PERCENT, // That share for light seen directly; after a bounce it is less.
	// Rasterizer.
	PERF_CULL_RECORDS, // MultiMesh records tested on the GPU, all views.
	PERF_CULL_RECORDS_DRAWN, // Read back when the counters were last asked for.
	PERF_CULL_JOBS,
	PERF_CULL_UNCUT, // MultiMesh draws too light for a job, or past its buffers.
	PERF_MESH_PARTS, // Instanced parts (a plant's leaves) of the MultiMesh records tested on the GPU, all views.
	PERF_MESH_PARTS_DRAWN, // Of those, drawn: their record shows, and its distance keeps them. Read back as above.
	PERF_STATE_RECORDS, // MultiMesh records (blades, plants) whose instance_state() ran, once for all their vertices.
	PERF_STATE_RECORDS_WHOLE, // Of them, those that keep all four vec4s: a grass blade's whole pose and colour.
	PERF_STATE_RECORDS_LEFT, // Those whose vertices worked it out: a buffer or a material not ready, parts of two shaders.
	PERF_CLUSTER_JOBS,
	PERF_PARTS_TESTED, // Mesh parts tested one by one in the camera's prepass (Mobile: its last counted frame), both phases.
	PERF_PARTS_DRAWN, // Of those, drawn.
	PERF_PARTS_UNCUT, // Drawn with their whole record, past the lists' room.
	PERF_PREPASS_TWO_PHASE,
	PERF_VISIBLE_RECORD_FILTER,
	PERF_MOTION_IN_PREPASS, // Moving surfaces whose motion vectors the depth prepass writes, for every record it draws.
	PERF_MOTION_IN_COLOR, // Those the colour pass writes them for, for the records that show.
	PERF_RESOLVED_MULTIMESHES, // MultiMesh surfaces the visibility resolve shades.
	PERF_SHADOW_VIEWS, // Sun cascades drawn.
	PERF_SHADOW_VIEWS_MASKED, // Of those, drawn without the casters nothing seen receives.
	PERF_GROUND_SEARCHES_WORKER, // Searches for the ground pages a view needs, over the run: on a worker,
	PERF_GROUND_SEARCHES_KEPT, // the last frame's kept, for a view that stands still,
	PERF_GROUND_SEARCHES_UPDATE, // and in the node's update (the first, and after a jump).
	PERF_GROUND_PAGES_WANTED, // What the last search found.
	PERF_GROUND_REQUESTS, // Page requests the picture sent back, counted on that worker.
	PERF_SKY_COMPUTE, // 1 on the async queue, 2 on the main queue, 0 raster.
	PERF_SKY_SPECIALIZED,
	PERF_STOCHASTIC_FILTERING,
	PERF_HEIGHT_FIELD_DRAWS, // Particle height fields (the rain's and the snow's shelter) drawn from the scene, over the run.
	PERF_HEIGHT_FIELD_KTRIS, // Thousands of triangles sent for them, over the run.
	PERF_SHELTER_IDLE, // Updates of RainFall3D and SnowFall3D that left theirs alone, nothing falling, over the run.
	// Both.
	PERF_ASYNC_GROUPS, // Pass groups run on an async compute queue, over the run.
	PERF_ASYNC_BESIDE, // Main queue commands recorded beside them, over the run: none means no overlap.
	PERF_ASYNC_EARLY, // Groups started beside the last frame's tail, over the run.
	PERF_TEXTURES_STREAMED,
	PERF_TEXTURES_MB, // What the streamed textures hold now.
	PERF_TEXTURES_FULL_MB, // What they would hold with every mip.
	// Work kept off the frame as the camera moves, all over the run (docs/ideas/perf-feature-audit.md, "On foot").
	PERF_GROUND_MOVES, // Times GroundSurface3D's patch stepped to its next place.
	PERF_GROUND_MOVES_AHEAD, // Of those, with every new height sampled in the frames before.
	PERF_RELIEF_MOVES, // Times Landscape3D's relief map stepped.
	PERF_RELIEF_MOVES_SPREAD, // Of those, drawn over the frames before.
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
	PERF_SHADOW_CASCADES, // Sun cascades there are: shadow_views of them are drawn, the rest kept.
	PERF_SHADOW_THINNED_RECORDS, // Records of the culling jobs that thin what a shadow texel can't tell apart.
	PERF_GROUND_DRAWS, // The landscape's draws.
	PERF_GROUND_DRAWS_PAGE, // Of those, drawn whole with the page shader.
	PERF_GROUND_DRAWS_SPLIT, // Of those, drawn with both, each on its own pixels.
	PERF_GROUND_SERVED_PERCENT, // Of the sampled ground pixels, those a baked page serves, on either renderer.
	PERF_SHADER_VARIANTS_COMPILED, // Since the start: shader variants compiled from source, neither baked nor cached.
	PERF_CLOUD_BAKES, // Rounds of the clouds' shadow maps and light grid worked out on the processor, over the run,
	PERF_CLOUD_BAKES_DRAWN, // those that drew each cloud once for the whole round (all but under a very low sun),
	PERF_CLOUD_BAKE_US, // and the time the workers spent on them, in microseconds.
	PERF_SHADING_BARRIERS, // Barriers that wait for fragments, since the start.
	PERF_SHADING_BARRIERS_VERTEX, // Of those, the ones that hold back vertex work too: no overlap between those passes.
	PERF_MOBILE_OCCLUSION, // The camera's plants were drawn in two phases (0: resting, or off).
	PERF_MOBILE_OCCLUSION_HIDDEN_KTRIS, // Thousands of triangles the last count found hidden behind others, and left out.
	PERF_FAR_SHELL_TILES, // Tiles of the far plants' shell built (VegetationField3D).
	PERF_FAR_SHELL_TILES_WORKER, // Of those, on a worker.
	PERF_FAR_SHELL_TILES_WAITED, // Of those, not ready when they were due: the frame waited.
	PERF_GRASS_TILES, // Tiles of blades built, near and far (GrassField3D).
	PERF_GRASS_TILES_WORKER, // Of those, filled on a worker.
	PERF_GRASS_TILES_WAITED, // Of those, not ready when they were due: the frame waited.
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
		"rt_plans",
		"rt_plans_on_workers",
		"rt_captures",
		"rt_captures_settled",
		"rt_gpu_records",
		"rt_tiny_tested",
		"rt_tiny_culled",
		"rt_grass_copies",
		"rt_inline_shadows",
		"rt_omm_surfaces",
		"rt_omm_known_percent",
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
		"rt_moving_waiting",
		"rt_thin_caster_copies",
		"rt_thin_share_percent",
		"cull_records",
		"cull_records_drawn",
		"cull_jobs",
		"cull_uncut",
		"mesh_parts",
		"mesh_parts_drawn",
		"state_records",
		"state_records_whole",
		"state_records_left",
		"cluster_jobs",
		"parts_tested",
		"parts_drawn",
		"parts_uncut",
		"prepass_two_phase",
		"visible_record_filter",
		"motion_in_prepass",
		"motion_in_color",
		"resolved_multimeshes",
		"shadow_views",
		"shadow_views_masked",
		"ground_searches_worker",
		"ground_searches_kept",
		"ground_searches_update",
		"ground_pages_wanted",
		"ground_requests",
		"sky_compute",
		"sky_specialized",
		"stochastic_filtering",
		"height_field_draws",
		"height_field_ktris",
		"shelter_idle",
		"async_groups",
		"async_beside",
		"async_early",
		"textures_streamed",
		"textures_mb",
		"textures_full_mb",
		"ground_moves",
		"ground_moves_ahead",
		"relief_moves",
		"relief_moves_spread",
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
		"shadow_cascades",
		"shadow_thinned_records",
		"ground_draws",
		"ground_draws_page",
		"ground_draws_split",
		"ground_served_percent",
		"shader_variants_compiled",
		"cloud_bakes",
		"cloud_bakes_drawn",
		"cloud_bake_us",
		"shading_barriers",
		"shading_barriers_vertex",
		"mobile_occlusion",
		"mobile_occlusion_hidden_ktris",
		"far_shell_tiles",
		"far_shell_tiles_worker",
		"far_shell_tiles_waited",
		"grass_tiles",
		"grass_tiles_worker",
		"grass_tiles_waited",
	};
	static_assert(std_size(names) == PERF_FEATURE_MAX);
	Dictionary counters;
	for (uint32_t i = 0; i < PERF_FEATURE_MAX; i++) {
		counters[names[i]] = rendering_perf_features[i].load(std::memory_order_relaxed);
	}
	rendering_perf_features_readback.store(PERF_READBACK_CULL | PERF_READBACK_RADIANCE | PERF_READBACK_PARTS | PERF_READBACK_PLANTS | PERF_READBACK_RT_MOVING, std::memory_order_relaxed);
	return counters;
}
