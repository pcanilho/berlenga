/**************************************************************************/
/*  geometry_page_raster.cpp                                                      */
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

#include "geometry_page_raster.h"

#include "core/object/callable_mp.h"

#include "geometry_streaming.h"
#include "mesh_storage.h"

namespace RendererRD {

GeometryPageRaster *GeometryPageRaster::singleton = nullptr;

static constexpr uint32_t MODE_CLEAR = 0;
static constexpr uint32_t MODE_TRAVERSE = 1;
static constexpr uint32_t MODE_FINISH = 2;

struct PageTraversalPush {
	uint32_t mode = 0;
	uint32_t first_job = 0;
	uint32_t job_count = 0;
	uint32_t frame = 0;
	uint32_t pool_lo = 0;
	uint32_t pool_hi = 0;
	uint32_t reset_requests = 0;
	uint32_t request_capacity = 0;
};

bool GeometryPageRaster::initialize(RenderingDevice *p_rd) {
	if (pipeline.is_valid()) {
		return true;
	}
	if (!p_rd->has_feature(RenderingDevice::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		return false; // The mesh stage reads pages by address.
	}
	rd = p_rd;
	Vector<String> modes;
	modes.push_back("");
	shader.initialize(modes);
	shader_version = shader.version_create();
	shader_rid = shader.version_get_shader(shader_version, 0);
	if (shader_rid.is_null()) {
		shader.version_free(shader_version);
		shader_version = RID();
		return false;
	}
	pipeline = rd->compute_pipeline_create(shader_rid);
	request_buffer = rd->storage_buffer_create((4 + REQUEST_CAPACITY * 4) * sizeof(uint32_t));
	rd->set_resource_name(request_buffer, "Geometry page raster requests");
	rd->buffer_clear(request_buffer, 0, (4 + REQUEST_CAPACITY * 4) * sizeof(uint32_t));
	singleton = this;
	return true;
}

void GeometryPageRaster::finalize() {
	if (rd == nullptr) {
		return;
	}
	if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
		rd->free_rid(uniform_set);
	}
	uniform_set = RID();
	for (RID *rid : { &table_buffer, &job_buffer, &draw_buffer, &request_buffer, &stamp_buffer }) {
		if (rid->is_valid()) {
			rd->free_rid(*rid);
		}
		*rid = RID();
	}
	if (shader_version.is_valid()) {
		shader.version_free(shader_version); // Frees the pipeline with the shader.
	}
	shader_version = RID();
	shader_rid = RID();
	pipeline = RID();
	tables.clear();
	jobs.clear();
	table_capacity = table_end = table_holes = 0;
	job_capacity = draw_capacity = stamp_capacity = 0;
	if (singleton == this) {
		singleton = nullptr;
	}
	rd = nullptr;
}

void GeometryPageRaster::_on_requests_read(const PackedByteArray &p_data) {
	if (singleton) {
		singleton->readbacks.push_back(p_data);
	}
}

void GeometryPageRaster::remove_surface(uint32_t p_streaming_surface) {
	Table *t = tables.getptr(p_streaming_surface);
	if (!t) {
		return;
	}
	if (t->offset != 0xFFFFFFFFu) {
		table_holes += t->words.size();
		if (table_holes > table_end / 2) {
			table_layout_dirty = true;
		}
	}
	tables.erase(p_streaming_surface);
}

void GeometryPageRaster::_layout_tables() {
	// Repacks every table at the start of the buffer, with room to grow by half again (as the residency words).
	table_layout_dirty = false;
	uint32_t needed = 0;
	for (const KeyValue<uint32_t, Table> &kv : tables) {
		needed += kv.value.words.size();
	}
	const uint32_t capacity = MAX(needed + needed / 2, 4096u);
	LocalVector<uint32_t> all;
	all.resize_initialized(capacity);
	uint32_t end = 0;
	for (KeyValue<uint32_t, Table> &kv : tables) {
		if (kv.value.words.is_empty()) {
			continue;
		}
		kv.value.offset = end;
		memcpy(all.ptr() + end, kv.value.words.ptr(), kv.value.words.size() * sizeof(uint32_t));
		end += kv.value.words.size();
	}
	if (table_buffer.is_valid()) {
		rd->free_rid(table_buffer);
	}
	BitField<RenderingDevice::BufferCreationBits> bits = 0;
	bits.set_flag(RenderingDevice::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	table_buffer = rd->storage_buffer_create(capacity * sizeof(uint32_t), Span<uint8_t>(reinterpret_cast<const uint8_t *>(all.ptr()), capacity * sizeof(uint32_t)), 0, bits);
	rd->set_resource_name(table_buffer, "Geometry page raster tables");
	table_address = rd->buffer_get_device_address(table_buffer);
	table_capacity = capacity;
	table_end = end;
	table_holes = 0;
}

void GeometryPageRaster::begin_frame(GeometryStreaming *p_streaming) {
	frame++;
	if (frame == 0) {
		frame = 1;
	}
	last_stats = stats;
	stats = Stats();

	// Requests and touches the traversal wrote a frame or two ago.
	for (const PackedByteArray &data : readbacks) {
		if (!p_streaming || data.size() < 16) {
			continue;
		}
		const uint32_t *w = reinterpret_cast<const uint32_t *>(data.ptr());
		const uint32_t count = MIN(w[0], MIN(REQUEST_CAPACITY, uint32_t(data.size() / 16) - 1));
		for (uint32_t i = 0; i < count; i++) {
			const uint32_t *e = w + 4 + i * 4;
			// The surface may have gone (and its id been reused) since: the group must still be one of its own.
			if (!p_streaming->has_surface(e[0]) || e[1] >= p_streaming->get_group_count(e[0])) {
				continue;
			}
			if (e[3] == 0) {
				float priority;
				memcpy(&priority, &e[2], sizeof(float));
				p_streaming->request_group(e[0], e[1], priority);
				stats.requests++;
			} else {
				p_streaming->touch_group(e[0], e[1]);
				stats.touches++;
			}
		}
	}
	readbacks.clear();

	// Grow what was short last frame (before any address of this frame is handed out).
	if (job_needed > job_capacity) {
		if (job_buffer.is_valid()) {
			rd->free_rid(job_buffer);
		}
		job_capacity = MAX(job_needed + job_needed / 2, 64u);
		job_buffer = rd->storage_buffer_create(job_capacity * sizeof(Job));
		rd->set_resource_name(job_buffer, "Geometry page raster jobs");
	}
	if (draw_needed > draw_capacity) {
		if (draw_buffer.is_valid()) {
			rd->free_rid(draw_buffer);
		}
		draw_capacity = MAX(draw_needed + draw_needed / 2, 65536u);
		BitField<RenderingDevice::BufferCreationBits> bits = 0;
		bits.set_flag(RenderingDevice::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		draw_buffer = rd->storage_buffer_create(draw_capacity * sizeof(uint32_t), {}, RenderingDevice::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT, bits);
		rd->set_resource_name(draw_buffer, "Geometry page raster draws");
		draw_address = rd->buffer_get_device_address(draw_buffer);
	}
	if (table_layout_dirty) {
		_layout_tables();
	}
	job_needed = 0;
	draw_needed = 0;
	draw_used = 0;
	jobs.clear();
	job_ready.clear();
	first_undispatched = 0;
	max_rows = 0;
	requests_reset = false;
	view.valid = false;
}

void GeometryPageRaster::set_view(const Vector3 &p_camera, bool p_orthogonal, float p_threshold, float p_z_near) {
	view.camera[0] = p_camera.x;
	view.camera[1] = p_camera.y;
	view.camera[2] = p_camera.z;
	view.orthogonal = p_orthogonal;
	view.threshold = p_threshold;
	view.z_near = MAX(p_z_near, 0.001f);
	view.valid = true;
}

uint32_t GeometryPageRaster::add_job(void *p_mesh_surface, const Transform3D &p_transform) {
	if (!view.valid || !pipeline.is_valid()) {
		return 0;
	}
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	GeometryStreaming *streaming = mesh_storage->get_geometry_streaming();
	const uint32_t surface = mesh_storage->mesh_surface_get_streaming(p_mesh_surface);
	if (!streaming || surface == 0xFFFFFFFFu) {
		return 0;
	}
	const uint32_t words_offset = streaming->get_words_offset(surface);
	if (words_offset == 0xFFFFFFFFu || !streaming->get_words_buffer().is_valid()) {
		return 0; // Its words are laid out at the next process().
	}
	Table *t = tables.getptr(surface);
	if (!t) {
		Table table;
		if (mesh_storage->mesh_surface_get_page_raster_table(p_mesh_surface, table.words)) {
			table.row_count = table.words[MeshStorage::PAGE_RASTER_HEADER_WORDS - 1];
			table_layout_dirty = true; // Placed at the next frame's begin.
		} else {
			table.words.clear(); // Cached: this surface can't be drawn by pages.
		}
		t = &tables.insert(surface, std::move(table))->value;
		return 0;
	}
	if (t->offset == 0xFFFFFFFFu) {
		return 0;
	}
	const uint32_t record_words = RECORD_HEADER_WORDS + t->row_count * ENTRY_WORDS;
	job_needed++;
	draw_needed += record_words;
	const uint32_t index = jobs.size();
	if (index + 1 > job_capacity || draw_used + record_words > draw_capacity) {
		// Counted above: the buffers grow at the next frame's begin; the vertex path draws it meanwhile.
		stats.spilled++;
		return 0;
	}
	Job job;
	const Basis &b = p_transform.basis;
	for (int r = 0; r < 3; r++) {
		job.transform[r * 4 + 0] = b.rows[r][0];
		job.transform[r * 4 + 1] = b.rows[r][1];
		job.transform[r * 4 + 2] = b.rows[r][2];
		job.transform[r * 4 + 3] = p_transform.origin[r];
	}
	job.camera_threshold[0] = view.camera[0];
	job.camera_threshold[1] = view.camera[1];
	job.camera_threshold[2] = view.camera[2];
	job.camera_threshold[3] = view.threshold * streaming->quality_scale();
	job.table = t->offset;
	job.row_count = t->row_count;
	job.words_offset = words_offset;
	job.record = draw_used;
	job.surface = surface;
	job.flags = view.orthogonal ? 1 : 0;
	job.z_near = view.z_near;
	job.scale = MAX(b.get_column(0).length(), MAX(b.get_column(1).length(), b.get_column(2).length()));
	const uint64_t header = table_address + uint64_t(t->offset) * sizeof(uint32_t);
	job.header_lo = uint32_t(header);
	job.header_hi = uint32_t(header >> 32);
	job.capacity = t->row_count;
	draw_used += record_words;
	jobs.push_back(job);
	job_ready.push_back(0);
	max_rows = MAX(max_rows, t->row_count);
	stats.jobs++;
	stats.rows += t->row_count;
	return index + 1;
}

bool GeometryPageRaster::_ensure_buffers(GeometryStreaming *p_streaming) {
	const RID words_buffer = p_streaming->get_words_buffer();
	const RID pool_buffer = p_streaming->get_pool().get_buffer();
	if (words_buffer.is_null() || pool_buffer.is_null() || table_buffer.is_null() || job_buffer.is_null() || draw_buffer.is_null()) {
		return false;
	}
	// Two stamps per residency word: sized by the words buffer, which only grows by replacement.
	const uint32_t word_count = p_streaming->get_words_capacity();
	if (stamp_capacity < word_count) {
		if (stamp_buffer.is_valid()) {
			rd->free_rid(stamp_buffer);
		}
		stamp_capacity = word_count;
		stamp_buffer = rd->storage_buffer_create(stamp_capacity * 2 * sizeof(uint32_t));
		rd->set_resource_name(stamp_buffer, "Geometry page raster stamps");
		rd->buffer_clear(stamp_buffer, 0, stamp_capacity * 2 * sizeof(uint32_t));
	}
	if (uniform_set.is_null() || !rd->uniform_set_is_valid(uniform_set) || bound_words_buffer != words_buffer || bound_pool_buffer != pool_buffer) {
		if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
			rd->free_rid(uniform_set);
		}
		const RID buffers[7] = { table_buffer, words_buffer, job_buffer, draw_buffer, request_buffer, stamp_buffer, pool_buffer };
		Vector<RD::Uniform> uniforms;
		for (uint32_t i = 0; i < 7; i++) {
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = i;
			u.append_id(buffers[i]);
			uniforms.push_back(u);
		}
		uniform_set = rd->uniform_set_create(uniforms, shader_rid, 0);
		bound_words_buffer = words_buffer;
		bound_pool_buffer = pool_buffer;
	}
	return uniform_set.is_valid();
}

void GeometryPageRaster::dispatch(GeometryStreaming *p_streaming) {
	const uint32_t count = jobs.size() - first_undispatched;
	if (count == 0 || !p_streaming || !pipeline.is_valid()) {
		return;
	}
	if (!_ensure_buffers(p_streaming)) {
		// Nothing can draw them: the elements fall back to the vertex path (their job index is checked there).
		first_undispatched = jobs.size();
		return;
	}
	if (!requests_reset && requests_written) {
		// Last frame's requests, before this frame's first dispatch empties the list.
		rd->buffer_get_data_async(request_buffer, callable_mp_static(&GeometryPageRaster::_on_requests_read), 0, (4 + REQUEST_CAPACITY * 4) * sizeof(uint32_t));
		requests_written = false;
	}
	rd->buffer_update(job_buffer, first_undispatched * sizeof(Job), count * sizeof(Job), jobs.ptr() + first_undispatched);

	PageTraversalPush push;
	const uint64_t pool_address = p_streaming->get_pool().get_address();
	push.first_job = first_undispatched;
	push.job_count = count;
	push.frame = frame;
	push.pool_lo = uint32_t(pool_address);
	push.pool_hi = uint32_t(pool_address >> 32);
	push.request_capacity = REQUEST_CAPACITY;

	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, pipeline);
	rd->compute_list_bind_uniform_set(list, uniform_set, 0);
	push.mode = MODE_CLEAR;
	push.reset_requests = requests_reset ? 0 : 1;
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch_threads(list, count, 1, 1);
	rd->compute_list_add_barrier(list);
	push.mode = MODE_TRAVERSE;
	push.reset_requests = 0;
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch_threads(list, MAX(max_rows, 1u), count, 1);
	rd->compute_list_add_barrier(list);
	push.mode = MODE_FINISH;
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch_threads(list, count, 1, 1);
	rd->compute_list_end();

	requests_reset = true;
	requests_written = true;
	for (uint32_t i = first_undispatched; i < jobs.size(); i++) {
		job_ready[i] = 1;
	}
	first_undispatched = jobs.size();
	max_rows = 0;
}

} // namespace RendererRD
