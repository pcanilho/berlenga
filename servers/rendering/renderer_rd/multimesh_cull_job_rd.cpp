/**************************************************************************/
/*  multimesh_cull_job_rd.cpp                                             */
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

#include "multimesh_cull_job_rd.h"

#include "core/object/callable_mp.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_globals.h"

// A cull job's boxes, in the mesh's units. Culling: every pose, a mesh that declares its motion by its own boxes
// (mesh_set_motion_bounds()), any other by its box grown by a third of its longest side, as wind and other vertex
// motion move a plant past its rest box and a cut that is too tight shows as a plant or shadow popping at the view's
// edge; a material's vertex_motion_bound is the most it moves a vertex, so never less than it. Level of detail: the
// mesh without its motion.
void multimesh_cull_job_boxes(MultiMeshCullJobRD &r_job, RID p_mesh, const AABB *p_parts, float p_motion_bound, float p_room, float p_motion_margin, bool p_camera_free) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RendererRD::MeshStorage::MotionBounds *declared = p_parts ? nullptr : mesh_storage->mesh_get_motion_bounds(p_mesh);
	AABB aabb = p_parts ? *p_parts : mesh_storage->mesh_get_aabb(p_mesh, RID());
	AABB lod_box = p_parts ? aabb : mesh_storage->mesh_get_lod_aabb(p_mesh);
	const float margin = declared ? p_room : MAX(0.33f * float(aabb.get_longest_axis_size()), p_motion_bound);
	aabb.grow_by(p_motion_margin); // A baked pose's reach, in the record's space: scaled with it.
	lod_box.grow_by(p_motion_margin); // Where the pose is, not a worst case.
	const AABB near_box = declared ? declared->near_aabb.grow(p_motion_margin) : AABB();
	for (int i = 0; i < 3; i++) {
		r_job.aabb_position[i] = aabb.position[i];
		r_job.aabb_size[i] = aabb.size[i];
		r_job.lod_position[i] = lod_box.position[i];
		r_job.lod_size[i] = lod_box.size[i];
		r_job.near_position[i] = near_box.position[i];
		r_job.near_size[i] = near_box.size[i];
	}
	r_job.aabb_position[3] = margin;
	r_job.aabb_size[3] = declared ? declared->lift.x : 0.0f;
	r_job.near_size[3] = declared ? declared->lift.y : 0.0f;
	// A view that keeps its records whatever the camera does (a lamp's kept shadow layer) can't go by a distance to it.
	r_job.near_position[3] = declared && !p_camera_free ? declared->near_distance : 0.0f;
}

uint32_t MultiMeshBandLevels::pick(uint32_t p_bands) {
	uint32_t levels = 0;
	uint32_t bands = 1;
	for (uint32_t l = first + 1; l <= last; l++) {
		if (usable[l]) {
			levels |= 1u << l;
			bands++;
		}
	}
	while (bands > p_bands) {
		uint32_t least = 0;
		uint32_t least_before = 0;
		double least_cost = 0.0;
		uint32_t before = first;
		for (uint32_t l = first + 1; l <= last; l++) {
			if (!(levels & (1u << l))) {
				continue;
			}
			const double cost = (triangles[before] - triangles[l]) * ground[l];
			const bool first_empty = triangles[l] <= 0.0 && triangles[before] > 0.0;
			if (!first_empty && (least == 0 || cost < least_cost)) {
				least = l;
				least_before = before;
				least_cost = cost;
			}
			before = l;
		}
		levels &= ~(1u << least);
		ground[least_before] += ground[least];
		bands--;
	}
	return levels;
}

bool multimesh_cull_parts_testable(const MultiMeshCullJobRD &p_job, RID p_base, RID p_part, uint32_t p_max_bands) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RendererRD::MeshStorage::MotionBounds *declared = mesh_storage->mesh_get_part_motion_bounds(mesh_storage->multimesh_get_mesh(p_part));
	if (!declared) {
		return false; // How far its shader moves it is not known: its record's box, with the margin of a whole plant, stands.
	}
	RendererRD::MeshStorage::MultiMeshStateLayout state;
	if (declared->lean_max > 0.0f && (!mesh_storage->multimesh_has_instance_state(p_base, RSG::rasterizer->get_frame_number()) || !mesh_storage->multimesh_get_instance_state_layout(p_base, state) || state.per < 3)) {
		return false; // It leans with its plant, whose state no pass wrote this frame.
	}
	// The top bit of a first instance says which list it is in.
	const uint64_t parts = p_job.assembly[0] & RendererRD::MeshStorage::ASSEMBLY_PART_COUNT_MASK;
	return uint64_t(p_job.count) * p_max_bands * parts < (uint64_t(1) << 31);
}

bool multimesh_cull_part_job(MultiMeshCullPartJobRD &r_part, RID p_base, RID p_part, float p_motion_margin, float p_room, LocalVector<RID> &r_buffers) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RD *rd = RD::get_singleton();
	RID records, part_records, states;
	uint32_t records_size = 0, parts_size = 0, states_size = 0;
	RID part_states; // Parts have none of their own.
	uint32_t part_states_size = 0;
	if (!mesh_storage->multimesh_get_cull_buffers(p_base, records, states, records_size, states_size) || !mesh_storage->multimesh_get_cull_buffers(p_part, part_records, part_states, parts_size, part_states_size)) {
		return false;
	}
	const uint64_t records_address = rd->buffer_get_device_address(records);
	const uint64_t parts_address = rd->buffer_get_device_address(part_records);
	if (records_address == 0 || parts_address == 0) {
		return false;
	}
	const RID mesh = mesh_storage->multimesh_get_mesh(p_part);
	const RendererRD::MeshStorage::MotionBounds *declared = mesh_storage->mesh_get_part_motion_bounds(mesh);
	ERR_FAIL_NULL_V(declared, false); // multimesh_cull_parts_testable()
	const AABB box = mesh_storage->mesh_get_rest_aabb(mesh).grow(declared->displacement);
	const Vector3 centre = box.get_center();
	r_part = {};
	r_part.records_address[0] = uint32_t(records_address);
	r_part.records_address[1] = uint32_t(records_address >> 32);
	r_part.parts_address[0] = uint32_t(parts_address);
	r_part.parts_address[1] = uint32_t(parts_address >> 32);
	r_part.records_size = records_size;
	r_part.parts_size = parts_size;
	for (int i = 0; i < 3; i++) {
		r_part.box_centre[i] = centre[i];
		r_part.box_half[i] = box.size[i] * 0.5f;
	}
	r_part.box_centre[3] = p_motion_margin;
	r_part.box_half[3] = p_room;
	const auto reached = [&](RID p_buffer) {
		if (!r_buffers.has(p_buffer)) {
			r_buffers.push_back(p_buffer);
		}
	};
	if (declared->lean_max > 0.0f) {
		const uint64_t states_address = rd->buffer_get_device_address(states);
		RendererRD::MeshStorage::MultiMeshStateLayout state;
		if (states_address == 0 || !mesh_storage->multimesh_get_instance_state_layout(p_base, state)) {
			return false;
		}
		r_part.states_address[0] = uint32_t(states_address);
		r_part.states_address[1] = uint32_t(states_address >> 32);
		r_part.states_size = states_size;
		r_part.state_per = state.per;
		r_part.state_base = 1; // This frame's half, after the header (instance_state.glsl).
		r_part.custom_offset = mesh_storage->multimesh_get_custom_vec4(p_part);
		r_part.lean[0] = declared->lean_max;
		r_part.lean[1] = declared->lean_card;
		reached(states);
	}
	reached(records);
	reached(part_records);
	return true;
}

void multimesh_cull_job_part_boxes(MultiMeshCullJobRD &r_job, RID p_mesh, RID p_part, uint32_t p_assembly, uint32_t p_deepest_lod, uint32_t p_whole_levels, bool p_poses_declared, float p_motion_bound, float p_room, float p_motion_margin, bool p_camera_free) {
	typedef RendererRD::MeshStorage MeshStorage;
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	const AABB box = mesh_storage->multimesh_get_thinned_aabb(p_part, p_assembly >> MeshStorage::ASSEMBLY_THIN_SHIFT, MeshStorage::parts_thin_level(p_deepest_lod, p_whole_levels));
	multimesh_cull_job_boxes(r_job, p_mesh, &box, p_motion_bound, p_room, p_motion_margin, p_camera_free);
	const float displacement = p_poses_declared ? mesh_storage->multimesh_get_part_displacement(p_part) : -1.0f;
	if (displacement < 0.0f) {
		return;
	}
	const uint32_t parts = p_assembly & MeshStorage::ASSEMBLY_PART_COUNT_MASK;
	const float grown = displacement * Math::sqrt(float(parts) / float(MAX(MeshStorage::assembly_thin_parts(p_assembly, p_deepest_lod, p_whole_levels), 1u)));
	for (int i = 0; i < 3; i++) {
		r_job.aabb_position[i] -= grown;
		r_job.aabb_size[i] += 2.0f * grown;
	}
	r_job.aabb_position[3] = p_room;
}

uint32_t multimesh_cull_job_skip_empty_levels(MultiMeshCullJobRD &r_job, void *p_lod_surface, uint32_t p_first_lod) {
	const RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	uint32_t drawn = r_job.lod_bands;
	while (drawn > 1 && mesh_storage->mesh_surface_lod_draws_nothing(p_lod_surface, multimesh_band_lod(p_first_lod, r_job.assembly[2], drawn - 1))) {
		drawn--;
	}
	if (drawn < r_job.lod_bands) {
		r_job.flags |= drawn << MULTIMESH_CULL_EMPTY_BAND_SHIFT;
	}
	return r_job.lod_bands - drawn;
}

// p_parts: the parts each kept record of a counter draws, 0 for a MultiMesh's own mesh. p_max_bands: counters a job.
static void _multimesh_cull_counts_read(const Vector<uint8_t> &p_data, const PackedInt32Array &p_parts, uint32_t p_max_bands) {
	const uint32_t *counts = reinterpret_cast<const uint32_t *>(p_data.ptr());
	const int64_t size = MIN(p_data.size() / int64_t(sizeof(uint32_t)), p_parts.size());
	int64_t drawn = 0;
	int64_t coarser = 0;
	int64_t parts = 0;
	for (int64_t i = 0; i < size; i++) {
		drawn += counts[i];
		coarser += i % p_max_bands != 0 ? counts[i] : 0;
		parts += int64_t(counts[i]) * p_parts[i];
	}
	perf_feature_set(PERF_CULL_RECORDS_DRAWN, drawn);
	perf_feature_set(PERF_CULL_RECORDS_COARSER, coarser);
	perf_feature_set(PERF_MESH_PARTS_DRAWN, parts);
}

void multimesh_cull_jobs_perf_features(const MultiMeshCullJobRD *p_jobs, uint32_t p_job_count, RID p_counters, uint32_t p_max_bands, uint32_t p_uncut_draws, uint32_t p_empty_draws) {
	typedef RendererRD::MeshStorage MeshStorage;
	int64_t records = 0;
	int64_t thinned = 0;
	int64_t ranged = 0;
	int64_t parts = 0;
	int64_t shadow_parts = 0;
	int64_t shadow_parts_tested = 0;
	for (uint32_t i = 0; i < p_job_count; i++) {
		records += p_jobs[i].count;
		thinned += p_jobs[i].shadow_thin[0] > 0.0f ? p_jobs[i].count : 0;
		ranged += p_jobs[i].flags & 6 ? p_jobs[i].count : 0;
		const int64_t job_parts = int64_t(p_jobs[i].count) * (p_jobs[i].assembly[0] & MeshStorage::ASSEMBLY_PART_COUNT_MASK);
		parts += job_parts;
		if (p_jobs[i].flags & 32) {
			shadow_parts += job_parts;
			shadow_parts_tested += (p_jobs[i].assembly[3] >> 8) ? job_parts : 0;
		}
	}
	perf_feature_set(PERF_CULL_RECORDS, records);
	perf_feature_set(PERF_SHADOW_THINNED_RECORDS, thinned);
	perf_feature_set(PERF_CULL_RECORDS_RANGED, ranged);
	perf_feature_set(PERF_CULL_JOBS, p_job_count);
	perf_feature_set(PERF_CULL_UNCUT, p_uncut_draws);
	perf_feature_set(PERF_CULL_EMPTY, p_empty_draws);
	perf_feature_set(PERF_MESH_PARTS, parts);
	perf_feature_set(PERF_SHADOW_PARTS, shadow_parts);
	perf_feature_set(PERF_SHADOW_PARTS_TESTED, shadow_parts_tested);
	if (p_job_count == 0) { // Nothing to read back: not the last frame's counts.
		perf_feature_set(PERF_CULL_RECORDS_DRAWN, 0);
		perf_feature_set(PERF_CULL_RECORDS_COARSER, 0);
		perf_feature_set(PERF_MESH_PARTS_DRAWN, 0);
	}
	if (p_job_count == 0 || !perf_feature_take_readback(PERF_READBACK_CULL)) {
		return;
	}
	PackedInt32Array band_parts;
	band_parts.resize_initialized(p_job_count * p_max_bands);
	int32_t *w = band_parts.ptrw();
	for (uint32_t i = 0; i < p_job_count; i++) {
		const MultiMeshCullJobRD &job = p_jobs[i];
		if ((job.assembly[0] & MeshStorage::ASSEMBLY_PART_COUNT_MASK) == 0) {
			continue;
		}
		for (uint32_t b = 0; b < MIN(job.lod_bands, p_max_bands); b++) {
			const uint32_t lod = multimesh_band_lod(job.assembly[1], job.assembly[2], b);
			w[i * p_max_bands + b] = MeshStorage::assembly_thin_parts(job.assembly[0], lod, job.assembly[3] & 0xFF);
		}
	}
	RD::get_singleton()->buffer_get_data_async(p_counters, callable_mp_static(_multimesh_cull_counts_read).bind(band_parts, p_max_bands), 0, p_job_count * p_max_bands * sizeof(uint32_t));
}
