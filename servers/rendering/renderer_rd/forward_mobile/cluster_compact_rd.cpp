/**************************************************************************/
/*  cluster_compact_rd.cpp                                                */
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

#include "cluster_compact_rd.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_perf_features.h"

ClusterCompactRD *ClusterCompactRD::singleton = nullptr;

ClusterCompactRD::ClusterCompactRD() {
	singleton = this;
	Vector<String> modes;
	modes.push_back("\n#define MODE_CULL\n");
	modes.push_back("\n#define MODE_ALLOCATE\n");
	modes.push_back("\n#define MODE_COPY\n");
	shader.initialize(modes);
	shader_version = shader.version_create();
	for (int i = 0; i < MODE_MAX; i++) {
		pipelines[i] = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, i));
	}
}

ClusterCompactRD::~ClusterCompactRD() {
	singleton = nullptr;
	_free_buffers();
	shader.version_free(shader_version); // Frees its pipelines and the sets made from it.
}

void ClusterCompactRD::_free_buffers() {
	for (RID *r : { &job_buffer, &state_buffer, &visible_buffer, &command_buffer, &gathered_buffer }) {
		if (r->is_valid()) {
			RD::get_singleton()->free_rid(*r); // The gathered buffer's index array goes with it.
			*r = RID();
		}
	}
}

void ClusterCompactRD::_state_read(const Vector<uint8_t> &p_data) {
	if (!singleton) {
		return;
	}
	if (p_data.size() >= int64_t(2 * sizeof(uint32_t))) {
		singleton->index_needed = MAX(singleton->index_needed, reinterpret_cast<const uint32_t *>(p_data.ptr())[1]);
	}
}

// BERLENGA_MM_CULL_STATS=1: what the last frame's jobs drew (reads the state back, so it stalls: benches only).
void ClusterCompactRD::_print_stats() {
	const Vector<uint8_t> data = RD::get_singleton()->buffer_get_data(state_buffer, 0, (STATE_HEADER_UINTS + jobs_dispatched * STATE_JOB_UINTS) * sizeof(uint32_t));
	const uint32_t *state = reinterpret_cast<const uint32_t *>(data.ptr());
	const Vector<uint8_t> command_data = RD::get_singleton()->buffer_get_data(command_buffer, 0, jobs_dispatched * COMMAND_UINTS * sizeof(uint32_t));
	const uint32_t *commands = reinterpret_cast<const uint32_t *>(command_data.ptr());
	uint64_t clusters = 0;
	uint64_t drawn = 0;
	uint32_t whole = 0;
	uint64_t triangles[2] = {}; // the camera's, the shadow views'
	uint64_t before[2] = {}; // had every mesh been drawn whole
	for (uint32_t i = 0; i < jobs_dispatched; i++) {
		const uint32_t *c = commands + i * COMMAND_UINTS;
		clusters += jobs[i].cluster_count;
		drawn += state[STATE_HEADER_UINTS + i * STATE_JOB_UINTS];
		whole += c[6];
		triangles[sources[i].shadow] += (uint64_t(c[0]) * c[1] + uint64_t(c[5]) * c[6]) / 3;
		before[sources[i].shadow] += whole_indices[i] / 3;
	}
	print_line(vformat("CLUSTERS mobile jobs=%d clusters=%d drawn=%d whole=%d camera_triangles=%d of %d shadow_triangles=%d of %d indices=%d capacity=%d", jobs_dispatched, clusters, drawn, whole, triangles[0], before[0], triangles[1], before[1], state[1], index_capacity));
}

void ClusterCompactRD::begin() {
	RD *rd = RD::get_singleton();
	static const bool stats = OS::get_singleton()->get_environment("BERLENGA_MM_CULL_STATS") == "1";
	if (jobs_dispatched > 0) {
		uint32_t guessed = 0;
		for (const Source &source : sources) {
			guessed += source.guessed ? 1 : 0;
		}
		perf_feature_set(PERF_CLUSTER_JOBS, jobs_dispatched);
		perf_feature_set(PERF_CLUSTER_JOBS_GUESSED, guessed);
		if (stats) {
			_print_stats();
		}
		// Asked for by every viewport: the heaviest may be any of a frame's.
		rd->buffer_get_data_async(state_buffer, callable_mp_static(&ClusterCompactRD::_state_read), 0, STATE_HEADER_UINTS * sizeof(uint32_t));
	}
	view_valid = false;
	const auto grow = [](uint32_t p_needed, uint32_t p_floor, uint32_t p_most, uint32_t &r_capacity) {
		if (p_needed <= r_capacity || r_capacity == p_most) {
			return false;
		}
		r_capacity = uint32_t(CLAMP(uint64_t(p_needed) * 5 / 4, uint64_t(p_floor), uint64_t(p_most)));
		return true;
	};
	const auto remake = [&](RID &r_buffer, uint32_t p_uints, BitField<RD::StorageBufferUsage> p_usage, const char *p_name) {
		if (r_buffer.is_valid()) {
			rd->free_rid(r_buffer);
		}
		r_buffer = rd->storage_buffer_create(p_uints * sizeof(uint32_t), Vector<uint8_t>(), p_usage);
		rd->set_resource_name(r_buffer, p_name);
	};
	bool remade = false;
	if (grow(job_needed, 32, 1u << 16, job_capacity)) {
		remake(job_buffer, job_capacity * sizeof(JobRD) / sizeof(uint32_t), 0, "Cluster compaction jobs");
		remake(state_buffer, STATE_HEADER_UINTS + job_capacity * STATE_JOB_UINTS, 0, "Cluster compaction state");
		remake(command_buffer, job_capacity * COMMAND_UINTS, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT, "Cluster compaction commands");
		remade = true;
	}
	if (grow(visible_needed, 4096, 1u << 23, visible_capacity)) {
		remake(visible_buffer, visible_capacity * VISIBLE_UINTS, 0, "Cluster compaction list");
		remade = true;
	}
	// One heavy moment (a mesh drawn at full detail, a camera cut) does not keep its memory for good.
	bool shrunk = false;
	if (++index_period == SHRINK_PERIOD) {
		const uint32_t enough = uint32_t(CLAMP(uint64_t(index_needed) * 5 / 4, uint64_t(INDICES_MIN), uint64_t(INDICES_MAX)));
		if (enough <= index_capacity / 2) {
			index_capacity = enough;
			shrunk = true;
		}
		index_period = 0;
		index_needed = 0;
	}
	if ((job_needed > 0 && grow(MAX(index_needed, 1u), INDICES_MIN, INDICES_MAX, index_capacity)) || shrunk) {
		if (gathered_buffer.is_valid()) {
			rd->free_rid(gathered_buffer);
		}
		gathered_buffer = rd->index_buffer_create(index_capacity, RD::INDEX_BUFFER_FORMAT_UINT32, Span<uint8_t>(), false, RD::BUFFER_CREATION_AS_STORAGE_BIT);
		rd->set_resource_name(gathered_buffer, "Cluster compaction indices");
		gathered_array = rd->index_array_create(gathered_buffer, 0, index_capacity);
		remade = true;
	}
	if (remade) {
		const RID buffers[5] = { job_buffer, state_buffer, visible_buffer, command_buffer, gathered_buffer };
		const uint32_t used[MODE_MAX] = { 0b00111, 0b01010, 0b10110 }; // by mode, the bindings it declares
		for (int m = 0; m < MODE_MAX; m++) {
			Vector<RD::Uniform> uniforms;
			for (int b = 0; b < 5; b++) {
				if (used[m] & (1u << b)) {
					uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, b, buffers[b]));
				}
			}
			if (frame_sets[m].is_valid() && rd->uniform_set_is_valid(frame_sets[m])) {
				rd->free_rid(frame_sets[m]); // One whose own buffers stayed outlives the others.
			}
			frame_sets[m] = rd->uniform_set_create(uniforms, shader.version_get_shader(shader_version, m), 0);
		}
	}
	job_needed = 0;
	visible_needed = 0;
	jobs.clear();
	sources.clear();
	whole_indices.clear();
	visible_used = 0;
	jobs_dispatched = 0;
}

void ClusterCompactRD::set_view(const Projection &p_projection, const Transform3D &p_transform, bool p_shadow, bool p_cones, const Vector3 &p_eye, float p_multiplier, float p_threshold, float p_floor) {
	view_valid = false;
	const Vector<Plane> planes = p_projection.get_projection_planes(p_transform);
	ERR_FAIL_COND(planes.size() != 6);
	view = {};
	for (int i = 0; i < 6; i++) {
		if (p_shadow && i == Projection::PLANE_NEAR) {
			continue; // What lies between the light and its near plane still shades the view.
		}
		float *plane = view.planes[view.plane_count++];
		plane[0] = planes[i].normal.x;
		plane[1] = planes[i].normal.y;
		plane[2] = planes[i].normal.z;
		plane[3] = planes[i].d;
	}
	view.eye[0] = p_transform.origin.x;
	view.eye[1] = p_transform.origin.y;
	view.eye[2] = p_transform.origin.z;
	view.lod_eye[0] = p_eye.x;
	view.lod_eye[1] = p_eye.y;
	view.lod_eye[2] = p_eye.z;
	view.lod_eye[3] = p_multiplier;
	view.lod_threshold = p_threshold;
	view.lod_floor = p_floor;
	view_shadow = p_shadow;
	view_cones = p_cones;
	view_valid = true;
}

uint32_t ClusterCompactRD::add(void *p_surface, uint32_t p_lod_index, const Transform3D &p_transform, float p_margin, bool p_margin_guessed, bool p_back_faces_culled, bool p_lod, float p_lod_bias) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	Source source;
	const uint32_t clusters = mesh_storage->mesh_surface_get_cluster_pack(p_surface, p_lod_index, source.pack);
	if (clusters == 0) {
		return 0;
	}
	job_needed++;
	visible_needed += clusters;
	if (jobs.size() >= job_capacity || visible_used + clusters > visible_capacity || index_capacity == 0) {
		return 0; // Drawn whole this frame; the buffers grow for the next.
	}
	source.shadow = view_shadow;
	source.guessed = p_margin_guessed;
	JobRD job = view;
	RendererRD::MaterialStorage::store_transform_transposed_3x4(p_transform, job.node);
	job.eye[3] = p_margin;
	job.cluster_count = clusters;
	job.visible_offset = visible_used;
	job.flags = view_cones && p_back_faces_culled && p_margin == 0.0f ? 1 : 0;
	job.lod_threshold = p_lod ? view.lod_threshold / MAX(p_lod_bias, 1e-4f) : 0.0f; // 0: the original triangles.
	visible_used += clusters;
	jobs.push_back(job);
	sources.push_back(source);
	whole_indices.push_back(mesh_storage->mesh_surface_get_index_count(p_surface, p_lod_index));
	return jobs.size();
}

void ClusterCompactRD::dispatch() {
	const uint32_t from = jobs_dispatched;
	const uint32_t count = jobs.size();
	if (count == from) {
		return;
	}
	RD *rd = RD::get_singleton();
	rd->draw_command_begin_label("Cluster Compaction");
	rd->buffer_update(job_buffer, from * sizeof(JobRD), (count - from) * sizeof(JobRD), jobs.ptr() + from);
	const uint32_t state_from = from == 0 ? 0 : STATE_HEADER_UINTS + from * STATE_JOB_UINTS;
	rd->buffer_clear(state_buffer, state_from * sizeof(uint32_t), (STATE_HEADER_UINTS + count * STATE_JOB_UINTS - state_from) * sizeof(uint32_t));
	LocalVector<uint32_t> commands;
	commands.resize_initialized((count - from) * COMMAND_UINTS);
	for (uint32_t i = from; i < count; i++) {
		uint32_t *c = commands.ptr() + (i - from) * COMMAND_UINTS;
		c[5] = whole_indices[i];
		c[11] = 1; // A copy of nothing still names its workgroups: 0 x 1 x 1.
		c[12] = 1;
	}
	rd->buffer_update(command_buffer, from * COMMAND_UINTS * sizeof(uint32_t), commands.size() * sizeof(uint32_t), commands.ptr());

	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	PushConstant push = {};
	push.capacity = index_capacity;
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, pipelines[MODE_CULL]);
	rd->compute_list_bind_uniform_set(list, frame_sets[MODE_CULL], 0);
	for (uint32_t i = from; i < count; i++) {
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader.version_get_shader(shader_version, MODE_CULL), 1, RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, sources[i].pack)), 1);
		push.job = i;
		rd->compute_list_set_push_constant(list, &push, sizeof(push));
		rd->compute_list_dispatch_threads(list, jobs[i].cluster_count, 1, 1);
	}
	rd->compute_list_add_barrier(list);
	rd->compute_list_bind_compute_pipeline(list, pipelines[MODE_ALLOCATE]);
	rd->compute_list_bind_uniform_set(list, frame_sets[MODE_ALLOCATE], 0);
	push.job = from;
	push.job_end = count;
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch(list, 1, 1, 1);
	rd->compute_list_end(); // The copies read their workgroup counts: a list of their own, behind the barrier the graph sets.

	list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, pipelines[MODE_COPY]);
	rd->compute_list_bind_uniform_set(list, frame_sets[MODE_COPY], 0);
	for (uint32_t i = from; i < count; i++) {
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader.version_get_shader(shader_version, MODE_COPY), 1, RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, sources[i].pack)), 1);
		push.job = i;
		push.visible_offset = jobs[i].visible_offset;
		rd->compute_list_set_push_constant(list, &push, sizeof(push));
		rd->compute_list_dispatch_indirect(list, command_buffer, (i * COMMAND_UINTS + 10) * sizeof(uint32_t));
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
	jobs_dispatched = count;
}

void ClusterCompactRD::draw(RD::DrawListID p_list, uint32_t p_job, RID p_whole_index_array) {
	RD *rd = RD::get_singleton();
	const uint32_t command = p_job * COMMAND_UINTS * sizeof(uint32_t);
	rd->draw_list_bind_index_array(p_list, gathered_array);
	rd->draw_list_draw_indirect(p_list, true, command_buffer, command, 1, 0);
	rd->draw_list_bind_index_array(p_list, p_whole_index_array);
	rd->draw_list_draw_indirect(p_list, true, command_buffer, command + 5 * sizeof(uint32_t), 1, 0);
}
