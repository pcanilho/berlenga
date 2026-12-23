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
	PERF_RT_INLINE_SHADOWS,
	PERF_RT_OMM_SURFACES, // Surfaces with a live opacity micromap.
	PERF_RT_OMM_KNOWN_PERCENT, // Micro-triangles that need no alpha test.
	PERF_RT_LIGHT_MEMORY,
	// Rasterizer.
	PERF_CULL_RECORDS, // MultiMesh records tested on the GPU, all views.
	PERF_CULL_RECORDS_DRAWN, // Read back when the counters were last asked for.
	PERF_CULL_JOBS,
	PERF_CULL_UNCUT, // MultiMesh draws too light for a job, or past its buffers.
	PERF_CLUSTER_JOBS,
	PERF_PREPASS_TWO_PHASE,
	PERF_VISIBLE_RECORD_FILTER,
	PERF_SHADOW_VIEWS, // Sun cascades drawn.
	PERF_SHADOW_VIEWS_MASKED, // Of those, drawn without the casters nothing seen receives.
	PERF_SKY_COMPUTE, // 1 on the async queue, 2 on the main queue, 0 raster.
	PERF_SKY_SPECIALIZED,
	PERF_STOCHASTIC_FILTERING,
	PERF_FEATURE_MAX,
};

inline std::atomic<int64_t> rendering_perf_features[PERF_FEATURE_MAX];
// Set by a read of the counters: the next frame copies the GPU's own counts back (without a stall).
inline std::atomic<bool> rendering_perf_features_readback{ false };

inline void perf_feature_set(RenderingPerfFeature p_feature, int64_t p_value) {
	rendering_perf_features[p_feature].store(p_value, std::memory_order_relaxed);
}

inline void perf_feature_add(RenderingPerfFeature p_feature, int64_t p_value) {
	rendering_perf_features[p_feature].fetch_add(p_value, std::memory_order_relaxed);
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
		"rt_inline_shadows",
		"rt_omm_surfaces",
		"rt_omm_known_percent",
		"rt_light_memory",
		"cull_records",
		"cull_records_drawn",
		"cull_jobs",
		"cull_uncut",
		"cluster_jobs",
		"prepass_two_phase",
		"visible_record_filter",
		"shadow_views",
		"shadow_views_masked",
		"sky_compute",
		"sky_specialized",
		"stochastic_filtering",
	};
	static_assert(std_size(names) == PERF_FEATURE_MAX);
	Dictionary counters;
	for (uint32_t i = 0; i < PERF_FEATURE_MAX; i++) {
		counters[names[i]] = rendering_perf_features[i].load(std::memory_order_relaxed);
	}
	rendering_perf_features_readback.store(true, std::memory_order_relaxed);
	return counters;
}
