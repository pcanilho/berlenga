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
static constexpr uint32_t MODE_RECORDS = 3;
static constexpr uint32_t MODE_SEGMENTS = 4;
static constexpr uint32_t MODE_TRAVERSE_MM = 5;

struct PageTraversalPush {
	uint32_t mode = 0;
	uint32_t first_job = 0;
	uint32_t job_count = 0;
	uint32_t frame = 0;
	uint32_t pool_lo = 0;
	uint32_t pool_hi = 0;
	uint32_t reset_requests = 0;
	uint32_t request_capacity = 0;
	uint32_t segment_capacity = 0;
	uint32_t pad[3] = {};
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
	dummy_buffer = rd->storage_buffer_create(16);
	rd->set_resource_name(dummy_buffer, "Geometry page raster dummy");
	rd->buffer_clear(dummy_buffer, 0, 16);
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
	for (RID *rid : { &table_buffer, &job_buffer, &draw_buffer, &request_buffer, &stamp_buffer, &dummy_buffer, &segment_buffer }) {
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
	job_capacity = draw_capacity = stamp_capacity = segment_capacity = 0;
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
			if (e[3] == 2) {
				// A MultiMesh job that needed e[1] entries for e[2] copies (a float, MODE_FINISH): its surface's next
				// jobs get that room per copy.
				Table *t = tables.getptr(e[0]);
				if (t) {
					float copies;
					memcpy(&copies, &e[2], sizeof(copies));
					t->multimesh_per_copy = MAX(t->multimesh_per_copy, float(e[1]) / MAX(copies, 1.0f));
				}
				stats.overflows++;
				continue;
			}
			if (e[3] == 3) {
				// A MultiMesh copy whose second walk wrote e[1] entries into a block sized e[2] (a float) by its first:
				// the two walks disagreed, which the precise cut tests rule out. Its tail was drawn empty.
				float reserved;
				memcpy(&reserved, &e[2], sizeof(reserved));
				WARN_PRINT_ONCE(vformat("Geometry page raster: a MultiMesh copy's cut filled %d entries of the %d it reserved.", e[1], uint32_t(reserved)));
				stats.cut_mismatches++;
				continue;
			}
			// The surface may have gone (and its id been reused) since: the group must still be one of its own.
			if (!p_streaming->has_surface(e[0]) || e[1] >= p_streaming->get_group_count(e[0])) {
				continue;
			}
			if (e[3] == 0) {
				Table *t = tables.getptr(e[0]);
				if (t) {
					t->last_request_frame = frame;
				}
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
	if (segment_needed > segment_capacity) {
		if (segment_buffer.is_valid()) {
			rd->free_rid(segment_buffer);
		}
		segment_capacity = MAX(segment_needed + segment_needed / 2, 4096u);
		segment_buffer = rd->storage_buffer_create((4 + segment_capacity * 4) * sizeof(uint32_t), {}, RenderingDevice::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		rd->set_resource_name(segment_buffer, "Geometry page raster segments");
	}
	segment_needed = 0;
	max_slots = 0;
	segment_pending = 0;
	record_buffers.clear();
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

void GeometryPageRaster::set_view(const Vector3 &p_camera, bool p_orthogonal, float p_pixel_error, float p_per_pixel, float p_z_near, const Vector3 &p_main_eye) {
	view.main_eye[0] = p_main_eye.x;
	view.main_eye[1] = p_main_eye.y;
	view.main_eye[2] = p_main_eye.z;
	view.camera[0] = p_camera.x;
	view.camera[1] = p_camera.y;
	view.camera[2] = p_camera.z;
	view.orthogonal = p_orthogonal;
	view.pixel_error = p_pixel_error;
	view.per_pixel = p_per_pixel;
	view.z_near = MAX(p_z_near, 0.001f);
	view.valid = true;
}

GeometryPageRaster::Table *GeometryPageRaster::_get_table(void *p_mesh_surface, uint32_t &r_surface) {
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	GeometryStreaming *streaming = mesh_storage->get_geometry_streaming();
	r_surface = mesh_storage->mesh_surface_get_streaming(p_mesh_surface);
	if (!streaming || r_surface == 0xFFFFFFFFu) {
		return nullptr;
	}
	Table *t = tables.getptr(r_surface);
	if (!t) {
		Table table;
		if (mesh_storage->mesh_surface_get_page_raster_table(p_mesh_surface, table.words)) {
			table.row_count = table.words[MeshStorage::PAGE_RASTER_HEADER_WORDS - 1];
			// Rows are sorted by their own group's error, largest first: the root groups' rows lead.
			while (table.root_rows < table.row_count) {
				float error;
				memcpy(&error, table.words.ptr() + MeshStorage::PAGE_RASTER_HEADER_WORDS + table.root_rows * MeshStorage::PAGE_RASTER_ROW_WORDS + 4, sizeof(float));
				if (error < 1e30f) {
					break;
				}
				table.root_rows++;
			}
			table.card_first = MIN(table.words[table.words.size() - 5], table.row_count);
			table_layout_dirty = true; // Placed at the next frame's begin.
		} else {
			table.words.clear(); // Cached: this surface can't be drawn by pages.
		}
		tables.insert(r_surface, std::move(table));
		return nullptr;
	}
	return t->offset == 0xFFFFFFFFu ? nullptr : t;
}

bool GeometryPageRaster::prepare_table(void *p_mesh_surface) {
	if (!view.valid || !pipeline.is_valid()) {
		return false;
	}
	uint32_t surface;
	return _get_table(p_mesh_surface, surface) != nullptr;
}

void GeometryPageRaster::set_multimesh_buffers(RID p_lists, RID p_counters) {
	cull_lists_buffer = p_lists;
	cull_counters_buffer = p_counters;
}

uint32_t GeometryPageRaster::add_job(void *p_mesh_surface, const Transform3D &p_transform, float p_lod_bias, const MultiMeshSource *p_multimesh) {
	if (!view.valid || !pipeline.is_valid()) {
		return 0;
	}
	uint32_t surface;
	Table *t = _get_table(p_mesh_surface, surface);
	if (!t) {
		return 0;
	}
	GeometryStreaming *streaming = MeshStorage::get_singleton()->get_geometry_streaming();
	const uint32_t words_offset = streaming->get_words_offset(surface);
	if (words_offset == 0xFFFFFFFFu || !streaming->get_words_buffer().is_valid()) {
		return 0; // Its words are laid out at the next process().
	}
	// A single instance lists each row at most once; a MultiMesh's copies as many as they need, from what its last
	// job read back (a first job: a few clusters a copy), up to every row of every copy.
	uint32_t entries = t->row_count;
	uint32_t slots = 0;
	uint64_t records_address = 0;
	if (p_multimesh) {
		if (p_multimesh->records.is_null() || p_multimesh->stride < 3 || p_multimesh->count == 0) {
			return 0;
		}
		records_address = rd->buffer_get_device_address(p_multimesh->records);
		if (records_address == 0) {
			return 0;
		}
		slots = p_multimesh->count * MAX(p_multimesh->bands, 1u);
		// The most a dispatch can ask for (MODE_FINISH): every copy's cut and the root room kept for each. Leaf-card
		// meshes have many root rows (cards that never leave), so leaving the roots out kept such jobs short.
		const uint64_t most = MIN(uint64_t(t->row_count + t->root_rows) * slots, uint64_t(MULTIMESH_MAX_ENTRIES));
		const uint64_t guess = t->multimesh_per_copy > 0.0f ? uint64_t(Math::ceil(t->multimesh_per_copy * 1.25f * float(slots))) : uint64_t(slots) * 8;
		// At least every copy's root cut: a copy whose own cut does not fit draws its roots (MODE_TRAVERSE_MM).
		const uint64_t roots = MIN(uint64_t(t->root_rows) * slots, uint64_t(MULTIMESH_MAX_ENTRIES));
		entries = uint32_t(MAX(roots, MIN(most, MAX(guess, uint64_t(MIN(t->row_count, 4096u))))));
	}
	const uint32_t record_words = RECORD_HEADER_WORDS + entries * ENTRY_WORDS;
	job_needed++;
	draw_needed += record_words;
	if (p_multimesh) {
		segment_pending += slots; // Segments of this dispatch: one per visible copy at most.
		segment_needed = MAX(segment_needed, segment_pending);
	}
	const uint32_t index = jobs.size();
	if (index + 1 > job_capacity || draw_used + record_words > draw_capacity || (p_multimesh && segment_pending > segment_capacity)) {
		if (p_multimesh) {
			segment_pending -= slots;
		}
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
	// A bias over 1 asks for finer detail, as in the discrete LODs and the resident cluster LOD.
	job.camera_threshold[3] = view.per_pixel * (view.pixel_error * streaming->quality_scale()) / MAX(p_lod_bias, 1e-4f);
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
	job.capacity = entries;
	memcpy(job.bound, t->words.ptr() + t->words.size() - 4, sizeof(job.bound));
	memcpy(job.main_eye, view.main_eye, sizeof(job.main_eye));
	job.card_first = t->card_first;
	if (p_multimesh) {
		job.mm_list = p_multimesh->list_offset;
		job.mm_counter = p_multimesh->counter;
		job.mm_count = p_multimesh->count;
		job.mm_bands = MAX(p_multimesh->bands, 1u);
		job.mm_base = p_multimesh->base;
		job.mm_stride = p_multimesh->stride;
		job.records_lo = uint32_t(records_address);
		job.records_hi = uint32_t(records_address >> 32);
		job.records_size = p_multimesh->records_vec4s;
		job.root_rows = t->root_rows;
		max_slots = MAX(max_slots, slots);
		if (!record_buffers.has(p_multimesh->records)) {
			record_buffers.push_back(p_multimesh->records);
		}
		stats.multimesh_jobs++;
		stats.copies += slots;
	}
	draw_used += record_words;
	jobs.push_back(job);
	job_ready.push_back(0);
	if (t->first_job_frame == 0) {
		t->first_job_frame = frame;
	}
	if (!t->warm && frame - t->first_job_frame > WARM_FRAMES && frame - t->last_request_frame > WARM_FRAMES) {
		t->warm = true;
	}

	max_rows = MAX(max_rows, t->row_count);
	stats.jobs++;
	stats.rows += t->row_count;
	return t->warm ? index + 1 : 0; // Warming up: the job runs for its requests, the vertex path draws.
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
	if (segment_buffer.is_null()) {
		segment_capacity = 4096;
		segment_buffer = rd->storage_buffer_create((4 + segment_capacity * 4) * sizeof(uint32_t), {}, RenderingDevice::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		rd->set_resource_name(segment_buffer, "Geometry page raster segments");
	}
	const RID lists = cull_lists_buffer.is_valid() ? cull_lists_buffer : dummy_buffer;
	const RID counters = cull_counters_buffer.is_valid() ? cull_counters_buffer : dummy_buffer;
	if (uniform_set.is_null() || !rd->uniform_set_is_valid(uniform_set) || bound_words_buffer != words_buffer || bound_pool_buffer != pool_buffer || bound_cull_lists_buffer != lists || bound_cull_counters_buffer != counters || bound_segment_buffer != segment_buffer) {
		if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
			rd->free_rid(uniform_set);
		}
		const RID buffers[10] = { table_buffer, words_buffer, job_buffer, draw_buffer, request_buffer, stamp_buffer, pool_buffer, lists, counters, segment_buffer };
		bound_cull_lists_buffer = lists;
		bound_cull_counters_buffer = counters;
		bound_segment_buffer = segment_buffer;
		Vector<RD::Uniform> uniforms;
		for (uint32_t i = 0; i < 10; i++) {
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
	push.segment_capacity = segment_capacity;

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
	if (max_slots > 0) {
		// MultiMesh copies: their segments from the cull's lists, then a workgroup per segment.
		for (const RID &b : record_buffers) {
			rd->compute_list_add_buffer_usage(list, b, false);
		}
		push.mode = MODE_RECORDS;
		rd->compute_list_set_push_constant(list, &push, sizeof(push));
		rd->compute_list_dispatch_threads(list, max_slots, count, 1);
		rd->compute_list_add_barrier(list);
		push.mode = MODE_SEGMENTS;
		rd->compute_list_set_push_constant(list, &push, sizeof(push));
		rd->compute_list_dispatch_threads(list, 1, 1, 1);
		rd->compute_list_add_barrier(list);
		push.mode = MODE_TRAVERSE_MM;
		rd->compute_list_set_push_constant(list, &push, sizeof(push));
		rd->compute_list_dispatch_indirect(list, segment_buffer, 0);
	}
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
	max_slots = 0;
	segment_pending = 0;
	record_buffers.clear();
}

} // namespace RendererRD
