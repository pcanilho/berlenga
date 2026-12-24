/**************************************************************************/
/*  multimesh_cull_job_rd.h                                               */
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

#pragma once

#include "core/math/aabb.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/typedefs.h"

inline constexpr uint32_t MULTIMESH_CULL_EMPTY_BAND_SHIFT = 8; // In MultiMeshCullJobRD::flags.

// One MultiMesh's cull in one view, as multimesh_cull.glsl reads it (std430): shared by the Forward+ and Mobile
// renderers, which run the same shader (docs/ideas/gpu-driven-plants.md, docs/ideas/mobile-multimesh-culling.md).
struct MultiMeshCullJobRD {
	float node[12];
	float aabb_position[4];
	float aabb_size[4]; // w: how far above its place a copy may sit, in world units.
	float lod_position[4]; // The box the records' level of detail is measured to: the mesh's own, without its motion.
	float lod_size[4];
	float near_position[4]; // The box a record nearer to lod_eye than w is culled by, 0: always aabb_position's.
	float near_size[4]; // w: how far below it.
	float planes[6][4];
	uint32_t count;
	uint32_t stride;
	uint32_t base;
	uint32_t format_2d;
	uint32_t plane_count;
	uint32_t list_offset;
	uint32_t counter;
	uint32_t flags; // 1: also against the depth pyramid; 16: keeps record order (blended pass, MODE_ORDER); 32: a shadow view's;
	// bits 8-11: the first of the last bands whose levels draw nothing, 0 when there is none
	uint32_t cull_flags; // the state's CULL flags (instance_state()), 0xFFFFFFFF: none
	float state_time;
	uint32_t lod_bands; // LOD levels the records are sorted into (step 3b), 1: all at the element's own
	uint32_t lod_first; // the LOD of band 0 (stats only)
	float lod_eye[4]; // xyz: the main camera (as the CPU's LOD test), w: the view's LOD distance multiplier
	float lod_edge[8]; // 0-6: the effective distance where band 1 to 7 starts, 7: the shadow LOD floor
	// Step 4: the instance's visibility range fade, per record (flags 2: fades in over near_begin to near_end,
	// 4: fades out over far_begin to far_end), by the record's own distance from lod_eye.
	float range[4]; // near_begin, near_end, far_begin, far_end
	// Two-phase prepass occlusion (flag 8): the list of records phase 1 hid (a count, then the records).
	uint32_t reject_offset;
	uint32_t receiver_mask; // step 5f: the masked directional cascade it culls against, 0xFFFFFFFF: none
	// Step 5j: list offset of the camera's prepass job whose marks filter this job after the prepass,
	// 0xFFFFFFFF: none.
	uint32_t visible_base;
	// Several views in one job (single-pass shadow cascades, docs/ideas/shadow-caching.md): 0, the job's own
	// view; else bits 0-23 the first JobView (job_views, _mm_cull_job_views_add()), bits 24-27 how many (2-4).
	// Each band's list then has room for the records times the views that reach the band (assembly[1], 4 bits a band),
	// each entry's view in its bits 22-23; each band's counter is the total over views.
	uint32_t views;
	// Coverage-preserving shadow thinning (Cook et al. 2007, stochastic simplification; grass blades): x the
	// MultiMesh's blade width (multimesh_set_shadow_thinning(), 0: none), y its least keep fraction, z the shadow
	// view's texel in world metres (MultiMeshCull::view_shadow_texel, 0: not a shadow view), w 0. A record is kept
	// when its hash < p = clamp(x / z, y, 1); its material widens what is kept by 1 / p (SHADOW_TEXEL).
	float shadow_thin[4];
	// A mesh part's job (RenderingServer.mesh_set_parts): [0] the assembly word (part records, thinning step in
	// bits 30-31; 0: none), [1] band 0's level of detail, [2] the levels of the bands after it (MultiMeshBandLevels), [3] bits 0-7 the
	// surface's levels that thin nothing, bits 8-31 one more than its part job when each part is tested on its own
	// (MultiMeshCull::PartJob): band b's records each draw assembly_thin_parts([0], its level, [3] & 0xFF) part records.
	uint32_t assembly[4];
	// A lamp's shadow view: xyz the lamp, w its texel LOD multiplier (RenderSceneDataRD::shadow_lod_multiplier). A record's
	// LOD distance is at least its distance from here times w. w 0: none.
	float lod_light[4];
};
static_assert(sizeof(MultiMeshCullJobRD) == 416); // multimesh_cull.glsl Job, std430

// Which levels of detail a job's bands draw. A job has eight bands; a MultiMesh that reaches from the camera's feet to 100 m
// spans up to 16 levels, and the first eight in a row left every record past the eighth at that level, many times the
// triangles it needed. The bands take the levels that save the most instead: each level is worth the triangles it saves over
// the one before it, times the ground its records lie on, and the least worth goes first. A record whose own level is left
// out draws the next finer one, so the first level that draws nothing (no triangles) stays: its records would draw again.
struct MultiMeshBandLevels {
	static constexpr uint32_t MAX_LEVEL = 31; // A mask of levels: _mm_band_lod().

	uint32_t first = 0; // Band 0's level, always drawn.
	uint32_t last = 0; // The coarsest a record may need.
	double triangles[MAX_LEVEL + 1] = {}; // Per level, in any unit, times the parts the level keeps (MeshStorage::mesh_surface_get_drawn_index_count()).
	float ground[MAX_LEVEL + 1] = {}; // The area its records lie on.
	bool usable[MAX_LEVEL + 1] = {};

	// The ground one view's records take of each level: p_start(level) is where a level starts, in the same units as p_far.
	template <typename F>
	void add_view(uint32_t p_first, uint32_t p_last, float p_far, F p_start) {
		float from = 0.0f;
		uint32_t level = p_first;
		for (uint32_t l = p_first + 1; l <= p_last; l++) {
			if (!usable[l]) {
				continue;
			}
			const float start = CLAMP(p_start(l), from, p_far);
			ground[level] += start * start - from * from;
			from = start;
			level = l;
		}
		ground[level] += p_far * p_far - from * from;
	}

	// The levels after the first that p_bands bands draw, a bit each. Takes the ground of what it leaves out.
	uint32_t pick(uint32_t p_bands);
};

// The level band p_band draws: band 0 p_first, then those of p_levels (MultiMeshBandLevels::pick()) in order.
_FORCE_INLINE_ uint32_t multimesh_band_lod(uint32_t p_first, uint32_t p_levels, uint32_t p_band) {
	if (p_band == 0) {
		return p_first;
	}
	for (uint32_t b = 1; b < p_band; b++) {
		p_levels &= p_levels - 1;
	}
	uint32_t level = 0;
	while (level < 31 && !(p_levels & (1u << level))) {
		level++;
	}
	return level;
}

// How many bands draw p_levels, the first with them.
_FORCE_INLINE_ uint32_t multimesh_band_count(uint32_t p_levels) {
	uint32_t bands = 1;
	for (; p_levels; p_levels &= p_levels - 1) {
		bands++;
	}
	return bands;
}

// What the GPU reads to test a job's mesh parts one by one (multimesh_cull.glsl's MODE_PART_*, PartJob).
struct MultiMeshCullPartJobRD {
	uint32_t records_address[2];
	uint32_t parts_address[2];
	uint32_t records_size; // vec4s
	uint32_t parts_size;
	uint32_t custom_offset;
	uint32_t state_base;
	float box_centre[4]; // w: growth in the owner record's space (MultiMeshCullLayout::motion_margin)
	float box_half[4]; // w: growth in the world's (the owner node's room)
	uint32_t states_address[2]; // mesh_set_part_lean() only, with lean
	uint32_t states_size;
	uint32_t state_per;
	float lean[4]; // x: the most it turns, y: its longest card, z: 1 where it may be drawn for any distance (shadow views)
};
static_assert(sizeof(MultiMeshCullPartJobRD) == 96);

// The parts' ranges (PartRanges): a header, then a range per command and per phase 2 copy. A workgroup tests 64 parts and
// has its range and its slots after the records' lists.
static constexpr uint32_t MULTIMESH_CULL_PART_HEADER_UINTS = 13;
static constexpr uint32_t MULTIMESH_CULL_PART_RANGE_UINTS = 8;
static constexpr uint32_t MULTIMESH_CULL_PART_GROUP_UINTS = 65;
static constexpr uint32_t MULTIMESH_CULL_PART_GROUPS_MAX = 32768; // 2 M parts, 8.5 MB, on Mobile; Forward+ takes more (MultiMeshCull::PART_GROUPS_MAX)
static constexpr uint32_t MULTIMESH_CULL_SHADOW_PART_GROUPS_MAX = 65536; // Mobile's shadow views, past those: 17 MB

// Whether the parts p_part repeats under p_job's records (p_base's) can be tested one by one: their mesh declares how far
// its shader moves it, and what they lean with is written this frame. No material override (they'd not be what it declares).
bool multimesh_cull_parts_testable(const MultiMeshCullJobRD &p_job, RID p_base, RID p_part, uint32_t p_max_bands);
// Fills r_part, and adds the buffers it reaches by address to r_buffers. False where one has no address.
bool multimesh_cull_part_job(MultiMeshCullPartJobRD &r_part, RID p_base, RID p_part, float p_motion_margin, float p_room, LocalVector<RID> &r_buffers);

// A job's boxes for culling and for the level of detail (multimesh_cull_job_rd.cpp). p_parts: a mesh part's records' box.
// p_room: what the node leaves past the MultiMesh's own box, part of p_motion_bound too.
void multimesh_cull_job_boxes(MultiMeshCullJobRD &r_job, RID p_mesh, const AABB *p_parts, float p_motion_bound, float p_room, float p_motion_margin, bool p_camera_free);

// The same for a mesh part's job (MeshStorage::multimesh_get_assembly_word()): the box of p_part's records in the
// owner's record, grown by the scale its thinning gives them at p_deepest_lod, the coarsest level the job draws. A
// part's materials that declare how far they move it (p_poses_declared: no override) need no margin that fits any shader.
void multimesh_cull_job_part_boxes(MultiMeshCullJobRD &r_job, RID p_mesh, RID p_part, uint32_t p_assembly, uint32_t p_deepest_lod, uint32_t p_whole_levels, bool p_poses_declared, float p_motion_bound, float p_room, float p_motion_margin, bool p_camera_free);

// The last render's jobs for RenderingServer.get_perf_feature_counters(), if perf_render_counted() said so of it. How many records and
// parts the GPU kept is copied back only for the frame after the counters were read, without a stall. p_counters: a
// count a job and band. p_uncut_draws: MultiMesh draws without a job; p_empty_draws: draws left out, their level empty.
void multimesh_cull_jobs_perf_features(const MultiMeshCullJobRD *p_jobs, uint32_t p_job_count, RID p_counters, uint32_t p_max_bands, uint32_t p_uncut_draws, uint32_t p_empty_draws);

// The job's last bands whose levels draw nothing (MeshStorage::mesh_surface_lod_draws_nothing()): their records are dropped.
// Returns how many. The job holds its bands' levels already (assembly[2]). p_first_lod: band 0's level, never such a one (_fill_render_list() leaves the surface out then).
uint32_t multimesh_cull_job_skip_empty_levels(MultiMeshCullJobRD &r_job, void *p_lod_surface, uint32_t p_first_lod);

// The bands a job's surface draws.
_FORCE_INLINE_ uint32_t multimesh_cull_job_drawn_bands(const MultiMeshCullJobRD &p_job) {
	const uint32_t empty = (p_job.flags >> MULTIMESH_CULL_EMPTY_BAND_SHIFT) & 0xF;
	return empty != 0 ? empty : p_job.lod_bands;
}
