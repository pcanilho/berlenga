/**************************************************************************/
/*  render_raytracing_dice.cpp                                            */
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

// Tessellated displacement, step 3 (docs/ideas/tessellated-displacement.md, "Step 3 revised"): a surface whose
// material writes DISPLACEMENT is captured from its dice mesh, which the dice compute pass rewrites every frame with the
// surface's triangles split to the dice rate (raytracing_dice.glsl). The capture runs the material's own vertex() on
// the generated points, so the trace sees the displaced detail, and hits read the dice mesh's attributes as any captured
// mesh's.

#include "render_raytracing_dice.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_tess_table.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererSceneRenderImplementation;

namespace {

// Params block of raytracing_dice.glsl (Job).
struct DiceParams {
	float model[12];
	float camera_px[4];
	float dice_rate;
	uint32_t base_triangles;
	uint32_t extra_vertices;
	uint32_t extra_triangles;
	uint32_t table_vertex_base;
	uint32_t table_triangle_base;
	uint32_t vertex_capacity;
	uint32_t orthogonal;
	uint32_t stats_slot;
	uint32_t first_instance;
	uint32_t pad[2];
};
static_assert(sizeof(DiceParams) == 112);

void _dice_free_rid(RID &r_rid) {
	if (r_rid.is_valid()) {
		RD::get_singleton()->free_rid(r_rid);
		r_rid = RID();
	}
}

// Eight counters, the emit pass's indirect dispatch, the capture's point draw arguments, the raster's indexed ones.
constexpr uint32_t DICE_COUNTER_BYTES = 96;
constexpr uint32_t DICE_DISPATCH_OFFSET = 32;
constexpr uint32_t DICE_ARGS_OFFSET = 48;
constexpr uint32_t DICE_INDEXED_ARGS_OFFSET = 64;
constexpr uint32_t DICE_PRUNE_FRAMES = 120;
constexpr uint32_t DICE_MIN_EXTRA = 4096;
constexpr uint32_t DICE_SHRINK_FRAMES = 60; // Frames a dice mesh needs under a quarter of its capacity before it shrinks.
constexpr uint32_t DICE_STATS_SLOTS = 4096;
constexpr uint32_t DICE_STATS_INTERVAL = 8; // Frames between reads of the needs.

RTDisplacementDicer *dice_owner = nullptr;

// A MultiMesh record's transform (row-major 3x4), as render_raytracing.cpp reads it.
Transform3D _dice_record_transform(const float *p_record) {
	Transform3D xform;
	for (int row = 0; row < 3; row++) {
		xform.basis.rows[row][0] = p_record[row * 4 + 0];
		xform.basis.rows[row][1] = p_record[row * 4 + 1];
		xform.basis.rows[row][2] = p_record[row * 4 + 2];
		xform.origin[row] = p_record[row * 4 + 3];
	}
	return xform;
}
// Triangles of the finest split: a 16 x 16 grid of sub-triangles, each with 11 segments on every edge.
constexpr uint32_t DICE_MAX_EXTRA_PER_TRIANGLE = 121 * 16 * 16;

} // namespace

void RTDisplacementDicer::_dice_initialize() {
	if (dice_initialized) {
		return;
	}
	dice_initialized = true;
	RD *rd = RD::get_singleton();
	// Dice meshes are written through buffer device addresses, which mesh buffers only have on ray tracing devices.
	if (!rd->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE) && !rd->has_feature(RD::SUPPORTS_RAY_QUERY)) {
		return;
	}

	Vector<String> modes;
	modes.push_back("\n#define MODE_COUNT\n");
	modes.push_back("\n#define MODE_SCALE\n");
	modes.push_back("\n#define MODE_SPLIT\n");
	modes.push_back("\n#define MODE_SPLIT_ARGS\n");
	modes.push_back("\n#define MODE_EMIT\n");
	modes.push_back("\n#define MODE_ARGS\n");
	dice_shader.shader.initialize(modes);
	dice_shader.version = dice_shader.shader.version_create();
	for (int i = 0; i < DiceShader::MODE_MAX; i++) {
		dice_shader.version_shader[i] = dice_shader.shader.version_get_shader(dice_shader.version, i);
		dice_shader.pipeline[i] = rd->compute_pipeline_create(dice_shader.version_shader[i]);
		rd->set_resource_name(dice_shader.pipeline[i], "RT dice pipeline [mode=" + itos(i) + "]");
	}

	LocalVector<uint32_t> words;
	const uint32_t configs = RTTessTable::get_config_count();
	for (uint32_t c = 0; c < configs; c++) {
		const RTTessTable::Pattern pattern = RTTessTable::get_pattern(c);
		words.push_back(pattern.first_triangle);
		words.push_back(pattern.first_vertex);
		words.push_back(pattern.triangle_count);
		words.push_back(pattern.vertex_count);
	}
	dice_table_vertex_base = words.size();
	for (uint32_t v = 0; v < RTTessTable::get_vertex_count(); v++) {
		words.push_back(RTTessTable::get_vertex_packed(v));
	}
	dice_table_triangle_base = words.size();
	for (uint32_t t = 0; t < RTTessTable::get_triangle_count(); t++) {
		uint32_t indices[3];
		RTTessTable::get_triangle(t, indices);
		words.push_back(indices[0] | (indices[1] << 8) | (indices[2] << 16));
	}
	dice_table = rd->storage_buffer_create(words.size() * sizeof(uint32_t), Span<uint8_t>((const uint8_t *)words.ptr(), words.size() * sizeof(uint32_t)));
	rd->set_resource_name(dice_table, "RT dice tessellation table");
	dice_stats = rd->storage_buffer_create(DICE_STATS_SLOTS * sizeof(uint32_t));
	rd->set_resource_name(dice_stats, "RT dice needs");
	dice_free_slots.clear();
	for (uint32_t i = DICE_STATS_SLOTS; i > 0; i--) {
		dice_free_slots.push_back(i - 1);
	}
	dice_owner = this;
	dice_available = dice_table.is_valid() && dice_stats.is_valid();
}

void RTDisplacementDicer::_dice_free_job(DiceJob &r_job) {
	RD *rd = RD::get_singleton();
	for (RID &set : r_job.uniform_sets) {
		if (set.is_valid() && rd->uniform_set_is_valid(set)) {
			rd->free_rid(set);
		}
		set = RID();
	}
	_dice_free_rid(r_job.rows);
	_dice_free_rid(r_job.params);
	_dice_free_rid(r_job.counters);
	_dice_free_rid(r_job.records);
	if (r_job.mesh.is_valid()) {
		RendererRD::MeshStorage::get_singleton()->mesh_free(r_job.mesh);
		r_job.mesh = RID();
	}
	r_job.surface = nullptr;
}

void RTDisplacementDicer::_dice_finalize() {
	print_verbose(vformat("Dicer: freeing %d dice jobs.", dice_jobs.size()));
	for (KeyValue<DiceKey, DiceJob> &kv : dice_jobs) {
		_dice_free_job(kv.value);
	}
	dice_jobs.clear();
	print_verbose("Dicer: jobs freed.");
	if (!dice_initialized) {
		return;
	}
	_dice_free_rid(dice_table);
	_dice_free_rid(dice_stats);
	if (dice_owner == this) {
		dice_owner = nullptr;
	}
	if (dice_shader.version.is_valid()) {
		dice_shader.shader.version_free(dice_shader.version);
		dice_shader.version = RID();
	}
	dice_initialized = false;
	dice_available = false;
	print_verbose("Dicer: finalized.");
}

void RTDisplacementDicer::_dice_prune() {
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	LocalVector<DiceKey> stale;
	for (KeyValue<DiceKey, DiceJob> &kv : dice_jobs) {
		if (frame - kv.value.last_frame > DICE_PRUNE_FRAMES) {
			stale.push_back(kv.key);
		}
	}
	for (const DiceKey &key : stale) {
		DiceJob &job = dice_jobs[key];
		_dice_free_job(job);
		if (job.stats_slot != UINT32_MAX) {
			dice_free_slots.push_back(job.stats_slot);
		}
		dice_jobs.erase(key);
	}
}

void *RTDisplacementDicer::_dice_prepare(const void *p_surf, const Transform3D &p_transform, uint32_t p_record) {
	static const bool enabled = GLOBAL_GET("rendering/pathtracing/tessellated_displacement");
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (!enabled || !surf->shader || !surf->shader->rt_capture.displaces || surf->owner->mesh_instance.is_valid() ||
			surf->primitive != RSE::PRIMITIVE_TRIANGLES) {
		return nullptr;
	}
	_dice_initialize();
	if (!dice_available) {
		return nullptr;
	}

	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	void *source = surf->surface;
	const uint64_t format = mesh_storage->mesh_surface_get_format(source);
	if ((format & RSE::ARRAY_FLAG_USE_2D_VERTICES) || !(format & RSE::ARRAY_FORMAT_NORMAL)) {
		return nullptr;
	}
	const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(source);
	const uint32_t vertex_count = mesh_storage->mesh_surface_get_vertex_count(source);
	const uint32_t base = (index_count > 0 ? index_count : vertex_count) / 3;
	if (base == 0) {
		return nullptr;
	}
	// Capacity follows what the surface needed at the dice rate (read back a few frames late), with a quarter of
	// headroom, in power-of-two steps; the view's budget is shared out in proportion when the needs exceed it. Until
	// a need is known, a first guess; the dicing coarsens its rate meanwhile rather than drop triangles.
	const DiceKey dice_key{ p_surf, p_record };
	DiceJob *existing = dice_jobs.getptr(dice_key);
	const uint64_t budget = uint64_t(MAX(int(GLOBAL_GET("rendering/pathtracing/displacement_triangle_budget")), 0));
	const uint64_t most = MIN(budget, uint64_t(base) * DICE_MAX_EXTRA_PER_TRIANGLE);
	uint64_t desired = existing && existing->needed != UINT32_MAX ? uint64_t(existing->needed) * 5 / 4 + 1024 : MIN(uint64_t(base) * 16, budget / 8);
	desired = MIN(desired, most);
	if (dice_desired_previous > budget && dice_desired_previous > 0) {
		desired = desired * budget / dice_desired_previous;
	}
	dice_desired_current += desired;
	const uint64_t bucket = MIN(uint64_t(Math::next_power_of_2(uint32_t(MAX(desired, uint64_t(DICE_MIN_EXTRA))))), MAX(most, uint64_t(DICE_MIN_EXTRA)));
	uint32_t extra = uint32_t(bucket);
	if (existing && existing->surface) {
		const uint64_t current = existing->extra_vertices;
		if (bucket > current) {
			existing->small_frames = 0;
		} else if (bucket * 4 <= current && ++existing->small_frames > DICE_SHRINK_FRAMES) {
			existing->small_frames = 0;
		} else {
			if (bucket * 4 > current) {
				existing->small_frames = 0;
			}
			extra = uint32_t(current);
		}
	}
	// An even triangle count keeps 16-bit index buffers a whole number of words, which buffer_clear needs.
	const uint32_t extra_triangles = extra + ((base + extra) & 1u);
	const uint64_t vertex_capacity = uint64_t(base) * 3 + extra;
	const uint64_t triangle_capacity = uint64_t(base) + extra_triangles;
	if (vertex_capacity * 64 > UINT32_MAX || triangle_capacity * 12 > UINT32_MAX) {
		return nullptr;
	}
	const uint64_t counter = mesh_storage->mesh_surface_get_rt_invalidation_counter(source);

	DiceJob &job = dice_jobs[dice_key];
	job.first_instance = p_record != UINT32_MAX ? p_record : 0u;
	job.last_frame = RSG::rasterizer->get_frame_number();
	job.transform = p_transform;
	if (job.surface && job.source_surface == source && job.source_counter == counter && job.base_triangles == base && job.extra_triangles == extra_triangles) {
		return job.surface;
	}
	_dice_free_job(job);
	if (job.stats_slot == UINT32_MAX && !dice_free_slots.is_empty()) {
		job.stats_slot = dice_free_slots[dice_free_slots.size() - 1];
		dice_free_slots.remove_at(dice_free_slots.size() - 1);
	}
	job.source_surface = source;
	job.source_counter = counter;
	job.base_triangles = base;
	job.extra_triangles = extra_triangles;
	job.extra_vertices = extra;
	job.vertex_capacity = uint32_t(vertex_capacity);

	// The dice mesh: the source's arrays, uncompressed and without skinning, zero-filled, then written by the GPU.
	RenderingServerTypes::SurfaceData data;
	data.primitive = RSE::PRIMITIVE_TRIANGLES;
	data.format = (format & ~uint64_t(RSE::ARRAY_FORMAT_BONES | RSE::ARRAY_FORMAT_WEIGHTS | RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS | RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE | RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) |
			RSE::ARRAY_FORMAT_INDEX;
	data.vertex_count = job.vertex_capacity;
	data.index_count = uint32_t(triangle_capacity * 3);
	const RenderingServer *rs = RenderingServer::get_singleton();
	const uint32_t position_stride = rs->mesh_surface_get_format_vertex_stride(data.format, data.vertex_count);
	const uint32_t normal_stride = rs->mesh_surface_get_format_normal_tangent_stride(data.format, data.vertex_count);
	const uint32_t attribute_stride = rs->mesh_surface_get_format_attribute_stride(data.format, data.vertex_count);
	const uint32_t index_stride = rs->mesh_surface_get_format_index_stride(data.format, data.vertex_count);
	data.vertex_data.resize_initialized(uint64_t(position_stride + normal_stride) * data.vertex_count);
	if (attribute_stride > 0) {
		data.attribute_data.resize_initialized(uint64_t(attribute_stride) * data.vertex_count);
	}
	job.index_bytes = data.index_count * index_stride;
	data.index_data.resize_initialized(job.index_bytes);
	data.aabb = mesh_storage->mesh_surface_get_aabb(source);
	job.mesh = mesh_storage->mesh_allocate();
	mesh_storage->mesh_initialize(job.mesh);
	mesh_storage->mesh_add_surface(job.mesh, data);
	job.surface = mesh_storage->mesh_get_surface(job.mesh, 0u);
	if (!job.surface) {
		_dice_free_job(job);
		return nullptr;
	}

	// Geometry rows as the trace fills them, with device addresses.
	RD *rd = RD::get_singleton();
	RT_GeometryData rows[2];
	void *surfaces[2] = { source, job.surface };
	for (int i = 0; i < 2; i++) {
		RTSurfaceData meta;
		RID vb, ab, ib;
		RenderRaytracing::_omm_fill_geometry(surfaces[i], &meta, vb, ab, ib);
		rows[i] = meta.geometry;
		rows[i].vertex_buffer_address = vb.is_valid() ? rd->buffer_get_device_address(vb) : 0;
		rows[i].attribute_buffer_address = ab.is_valid() ? rd->buffer_get_device_address(ab) : 0;
		rows[i].index_buffer_address = ib.is_valid() && rows[i].index_format != RT_INDEX_FORMAT_NONE ? rd->buffer_get_device_address(ib) : 0;
		if (rows[i].vertex_buffer_address == 0 || (i == 1 && rows[i].index_buffer_address == 0)) {
			_dice_free_job(job);
			return nullptr;
		}
	}
	job.rows = rd->storage_buffer_create(sizeof(rows), Span<uint8_t>((const uint8_t *)rows, sizeof(rows)));
	job.params = rd->storage_buffer_create(sizeof(DiceParams));
	job.counters = rd->storage_buffer_create(DICE_COUNTER_BYTES, Span<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
	rd->set_resource_name(job.counters, "RT dice counters");
	// One record a sub-triangle; every sub-triangle takes at least one of the budget's triangles.
	job.records = rd->storage_buffer_create(MAX(job.extra_triangles, 1u) * 16);
	rd->set_resource_name(job.records, "RT dice records");
	const RID dst_vertices = mesh_storage->mesh_surface_get_vertex_buffer(job.surface);
	const RID dst_attributes = mesh_storage->mesh_surface_get_attribute_buffer(job.surface);
	const RID dst_indices = mesh_storage->mesh_surface_get_index_buffer(job.surface, 0);
	for (int m = 0; m < DiceShader::MODE_MAX; m++) {
		Vector<RD::Uniform> uniforms;
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, dst_vertices));
		// No attributes to write: any buffer, never written.
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, dst_attributes.is_valid() ? dst_attributes : job.counters));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 6, dst_indices));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 7, job.records));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 8, dice_stats));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, job.rows));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, dice_table));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, job.counters));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, job.params));
		job.uniform_sets[m] = rd->uniform_set_create(uniforms, dice_shader.version_shader[m], 0);
	}
	return job.surface;
}

// Pixels a unit spans at unit distance (or at any distance, orthographic) in p_render_data's view: the output height,
// where the detail is reconstructed, over the view's vertical extent at unit distance.
float RTDisplacementDicer::_dice_pixels_per_unit(const RenderDataRD *p_render_data, bool &r_orthogonal) {
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	float height = 1080.0f;
	if (p_render_data->render_buffers.is_valid()) {
		height = float(p_render_data->render_buffers->get_target_size().y);
	}
	r_orthogonal = scene_data->cam_projection.is_orthogonal();
	return 0.5f * height * float(scene_data->cam_projection.columns[1][1]);
}

float RTDisplacementDicer::_dice_rate() {
	return MAX(float(GLOBAL_GET("rendering/pathtracing/displacement_dice_rate")), 0.25f);
}

void RTDisplacementDicer::dispatch_dicing(const RenderDataRD *p_render_data, const LocalVector<RTCaptureRequest> &p_requests) {
	if (!dice_available || !p_render_data || !p_render_data->scene_data) {
		return;
	}
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	const float dice_rate = _dice_rate();
	bool orthogonal = false;
	const float px = _dice_pixels_per_unit(p_render_data, orthogonal);
	const Vector3 camera = scene_data->cam_transform.origin;

	bool any = false;
	for (const RTCaptureRequest &request : p_requests) {
		DiceJob *job = request.dice_surface ? dice_jobs.getptr(DiceKey{ request.surf, request.dice_record }) : nullptr;
		if (!job || job->surface != request.dice_surface) {
			continue;
		}
		DiceParams params = {};
		for (int row = 0; row < 3; row++) {
			params.model[row * 4 + 0] = float(job->transform.basis.rows[row][0]);
			params.model[row * 4 + 1] = float(job->transform.basis.rows[row][1]);
			params.model[row * 4 + 2] = float(job->transform.basis.rows[row][2]);
			params.model[row * 4 + 3] = float(job->transform.origin[row]);
		}
		params.camera_px[0] = float(camera.x);
		params.camera_px[1] = float(camera.y);
		params.camera_px[2] = float(camera.z);
		params.camera_px[3] = px;
		params.dice_rate = dice_rate;
		params.base_triangles = job->base_triangles;
		params.extra_vertices = job->extra_vertices;
		params.extra_triangles = job->extra_triangles;
		params.table_vertex_base = dice_table_vertex_base;
		params.table_triangle_base = dice_table_triangle_base;
		params.vertex_capacity = job->vertex_capacity;
		params.orthogonal = orthogonal ? 1u : 0u;
		params.stats_slot = job->stats_slot;
		params.first_instance = job->first_instance;
		rd->buffer_update(job->params, 0, sizeof(params), &params);
		rd->buffer_clear(job->counters, 0, DICE_COUNTER_BYTES);
		rd->buffer_clear(mesh_storage->mesh_surface_get_index_buffer(job->surface, 0), 0, job->index_bytes);
		any = true;
	}
	if (!any) {
		return;
	}

	RD::get_singleton()->draw_command_begin_label("RT Dice");
	RD::ComputeListID list = rd->compute_list_begin();
	for (int pass = 0; pass < DiceShader::MODE_MAX; pass++) {
		const DiceShader::Mode mode = DiceShader::Mode(pass);
		rd->compute_list_bind_compute_pipeline(list, dice_shader.pipeline[mode]);
		for (const RTCaptureRequest &request : p_requests) {
			const DiceJob *job = request.dice_surface ? dice_jobs.getptr(DiceKey{ request.surf, request.dice_record }) : nullptr;
			if (!job || job->surface != request.dice_surface) {
				continue;
			}
			rd->compute_list_bind_uniform_set(list, job->uniform_sets[mode], 0);
			if (mode == DiceShader::MODE_EMIT) {
				rd->compute_list_dispatch_indirect(list, job->counters, DICE_DISPATCH_OFFSET);
			} else {
				const bool per_triangle = mode == DiceShader::MODE_COUNT || mode == DiceShader::MODE_SPLIT;
				rd->compute_list_dispatch_threads(list, per_triangle ? job->base_triangles : 1u, 1, 1);
			}
		}
		if (pass + 1 < DiceShader::MODE_MAX) {
			rd->compute_list_add_barrier(list);
		}
	}
	rd->compute_list_end();
	RD::get_singleton()->draw_command_end_label();
	dice_desired_previous = dice_desired_current;
	dice_desired_current = 0;
	if (!dice_stats_pending && RSG::rasterizer->get_frame_number() - dice_stats_frame >= DICE_STATS_INTERVAL) {
		if (rd->buffer_get_data_async(dice_stats, callable_mp_static(&RTDisplacementDicer::_on_dice_stats_read)) == OK) {
			dice_stats_pending = true;
			dice_stats_frame = RSG::rasterizer->get_frame_number();
		}
	}
	_dice_prune();
}

void RTDisplacementDicer::_on_dice_stats_read(const PackedByteArray &p_data) {
	// Called by RenderingDevice as it begins a later frame, on the render thread.
	if (dice_owner == nullptr) {
		return;
	}
	dice_owner->dice_stats_pending = false;
	const uint32_t *needed = reinterpret_cast<const uint32_t *>(p_data.ptr());
	const uint32_t slots = uint32_t(p_data.size() / sizeof(uint32_t));
	for (KeyValue<DiceKey, DiceJob> &kv : dice_owner->dice_jobs) {
		if (kv.value.stats_slot < slots && kv.value.surface) {
			kv.value.needed = needed[kv.value.stats_slot];
		}
	}
}

bool RTDisplacementDicer::get_dice_draw_args(const void *p_surf, uint32_t p_record, RID &r_buffer, uint32_t &r_offset) const {
	const DiceJob *job = dice_jobs.getptr(DiceKey{ p_surf, p_record });
	if (!job || !job->counters.is_valid()) {
		return false;
	}
	r_buffer = job->counters;
	r_offset = DICE_ARGS_OFFSET;
	return true;
}

// A MultiMesh record is diced on its own once its triangles' edges would span more than the dice rate: then the dicing
// adds points. Its mean edge comes from its surface area (the scaled bounds' box area, a closed mesh's at most) over its
// triangle count, at its bounds' nearest distance. The largest needs first, at most displacement_multimesh_copies of them: each
// is a dice mesh, a capture and a BLAS built every frame, as NVIDIA's tessellated clusters build per instance.
void RTDisplacementDicer::_dice_select_records(const void *p_surf, const RTInstanceSource &p_source, const Transform3D &p_node, LocalVector<uint32_t> &r_records) const {
	r_records.clear();
	const uint32_t max_records = uint32_t(MAX(int(GLOBAL_GET("rendering/pathtracing/displacement_multimesh_copies")), 0));
	static const bool enabled = GLOBAL_GET("rendering/pathtracing/tessellated_displacement");
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (!enabled || max_records == 0 || !surf->shader || !surf->shader->rt_capture.displaces || surf->primitive != RSE::PRIMITIVE_TRIANGLES || dice_view_px <= 0.0f) {
		return;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const float *mm_data = mesh_storage->multimesh_get_local_data_ptr(p_source.base);
	if (!mm_data || p_source.count == 0) {
		return;
	}
	const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(surf->surface);
	const uint32_t triangles = (index_count > 0 ? index_count : mesh_storage->mesh_surface_get_vertex_count(surf->surface)) / 3;
	if (triangles == 0) {
		return;
	}
	const AABB aabb = mesh_storage->mesh_surface_get_aabb(surf->surface);
	const float rate = _dice_rate();
	struct Need {
		float pixels;
		uint32_t record;
		bool operator<(const Need &p_other) const { return pixels > p_other.pixels; }
	};
	LocalVector<Need> needs;
	for (uint32_t r = 0; r < p_source.count; r++) {
		const Transform3D t = p_node * _dice_record_transform(mm_data + (p_source.current_offset + r) * p_source.stride);
		if (Math::is_zero_approx(t.basis.determinant())) {
			continue;
		}
		const AABB box = t.xform(aabb);
		const Vector3 size = box.size;
		const float area = 2.0f * float(size.x * size.y + size.y * size.z + size.z * size.x);
		const float edge = Math::sqrt(4.0f * area / (Math::sqrt(3.0f) * float(triangles)));
		const Vector3 nearest = dice_view_camera.clamp(box.position, box.position + box.size);
		const float distance = dice_view_orthogonal ? 1.0f : MAX(float(nearest.distance_to(dice_view_camera)), 0.01f);
		const float pixels = edge * dice_view_px / distance;
		if (pixels > rate && Math::is_finite(pixels)) {
			needs.push_back({ pixels, r });
		}
	}
	needs.sort();
	for (uint32_t i = 0; i < MIN(needs.size(), max_records); i++) {
		r_records.push_back(needs[i].record);
	}
	r_records.sort(); // A stable order, so the set's hash only changes with the set.
}

bool RTDisplacementDicer::get_dice_indexed_args(const void *p_surf, uint32_t p_record, RID &r_buffer, uint32_t &r_offset) const {
	const DiceJob *job = dice_jobs.getptr(DiceKey{ p_surf, p_record });
	if (!job || !job->counters.is_valid()) {
		return false;
	}
	r_buffer = job->counters;
	r_offset = DICE_INDEXED_ARGS_OFFSET;
	return true;
}

void RTDisplacementDicer::set_view(const RenderDataRD *p_render_data) {
	dice_view_px = _dice_pixels_per_unit(p_render_data, dice_view_orthogonal);
	dice_view_camera = p_render_data->scene_data->cam_transform.origin;
}
