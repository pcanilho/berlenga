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
	PERF_RT_GPU_RECORDS, // Records the GPU writes, which the tiny far cull does not test.
	PERF_RT_TINY_TESTED,
	PERF_RT_TINY_CULLED,
	PERF_RT_GRASS_COPIES, // Copies resting on shared variants (GrassField3D's blades).
	PERF_RT_INLINE_SHADOWS,
	PERF_RT_OMM_SURFACES, // Surfaces with a live opacity micromap.
	PERF_RT_OMM_KNOWN_PERCENT, // Micro-triangles that need no alpha test.
	PERF_RT_LIGHT_MEMORY,
	PERF_RT_RADIANCE_CELLS_PERCENT, // Radiance cache cells written lately, of a sample of the table.
	PERF_RT_RADIANCE_READY_PERCENT, // Of those, cells with samples enough for a path to end on.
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
	PERF_PARTS_TESTED, // Mesh parts tested one by one in the camera's prepass, both phases.
	PERF_PARTS_DRAWN, // Of those, drawn.
	PERF_PARTS_UNCUT, // Drawn with their whole record, past the lists' room.
	PERF_PREPASS_TWO_PHASE,
	PERF_VISIBLE_RECORD_FILTER,
	PERF_MOTION_IN_PREPASS, // Moving surfaces whose motion vectors the depth prepass writes, for every record it draws.
	PERF_MOTION_IN_COLOR, // Those the colour pass writes them for, for the records that show.
	PERF_RESOLVED_MULTIMESHES, // MultiMesh surfaces the visibility resolve shades.
	PERF_SHADOW_VIEWS, // Sun cascades drawn.
	PERF_SHADOW_VIEWS_MASKED, // Of those, drawn without the casters nothing seen receives.
	PERF_SKY_COMPUTE, // 1 on the async queue, 2 on the main queue, 0 raster.
	PERF_SKY_SPECIALIZED,
	PERF_STOCHASTIC_FILTERING,
	// Both.
	PERF_ASYNC_GROUPS, // Pass groups run on an async compute queue, over the run.
	PERF_ASYNC_BESIDE, // Main queue commands recorded beside them, over the run: none means no overlap.
	PERF_ASYNC_EARLY, // Groups started beside the last frame's tail, over the run.
	PERF_TEXTURES_STREAMED,
	PERF_TEXTURES_MB, // What the streamed textures hold now.
	PERF_TEXTURES_FULL_MB, // What they would hold with every mip.
	PERF_FEATURE_MAX,
};

inline std::atomic<int64_t> rendering_perf_features[PERF_FEATURE_MAX];
// Set by a read of the counters: the next frame copies the GPU's own counts back (without a stall). A bit each.
enum RenderingPerfReadback : uint32_t {
	PERF_READBACK_CULL = 1,
	PERF_READBACK_RADIANCE = 2,
	PERF_READBACK_PARTS = 4,
};
inline std::atomic<uint32_t> rendering_perf_features_readback{ 0 };

// Whether p_readback was asked for since the last call.
inline bool perf_feature_take_readback(RenderingPerfReadback p_readback) {
	return (rendering_perf_features_readback.fetch_and(~uint32_t(p_readback), std::memory_order_relaxed) & p_readback) != 0;
}

inline void perf_feature_set(RenderingPerfFeature p_feature, int64_t p_value) {
	rendering_perf_features[p_feature].store(p_value, std::memory_order_relaxed);
}

inline void perf_feature_add(RenderingPerfFeature p_feature, int64_t p_value) {
	rendering_perf_features[p_feature].fetch_add(p_value, std::memory_order_relaxed);
}

// For what every render of a frame does (the main view, a viewport that bakes a texture): the frame's sum, which the next
// frame's first render publishes. The last render alone would hide the main view's behind a small one's. Render thread.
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
		"sky_compute",
		"sky_specialized",
		"stochastic_filtering",
		"async_groups",
		"async_beside",
		"async_early",
		"textures_streamed",
		"textures_mb",
		"textures_full_mb",
	};
	static_assert(std_size(names) == PERF_FEATURE_MAX);
	Dictionary counters;
	for (uint32_t i = 0; i < PERF_FEATURE_MAX; i++) {
		counters[names[i]] = rendering_perf_features[i].load(std::memory_order_relaxed);
	}
	rendering_perf_features_readback.store(PERF_READBACK_CULL | PERF_READBACK_RADIANCE | PERF_READBACK_PARTS, std::memory_order_relaxed);
	return counters;
}
