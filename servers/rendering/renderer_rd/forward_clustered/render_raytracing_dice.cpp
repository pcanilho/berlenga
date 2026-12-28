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
#include "core/os/os.h"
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
	uint32_t cluster_capacity;
	float fade_distance;
	float view_planes[20]; // Outward normals of the view's four sides and of its back, padded.
	float off_view_scale;
	float bound;
	float pad[2];
};
static_assert(sizeof(DiceParams) == 208);

void _dice_free_rid(RID &r_rid) {
	if (r_rid.is_valid()) {
		RD::get_singleton()->free_rid(r_rid);
		r_rid = RID();
	}
}

// Eight counters, the emit pass's indirect dispatch, the capture's point draw arguments, the raster's indexed ones,
// the cluster records pass's indirect dispatch.
constexpr uint32_t DICE_COUNTER_BYTES = 112;
constexpr uint32_t DICE_CLUSTER_DISPATCH_OFFSET = 96;
// A job's cluster records (raytracing_dice.glsl, MODE_CLUSTER_RECORDS): the count, the bottom-level record, then the
// instantiation records.
constexpr uint32_t DICE_CLUSTER_COUNT_OFFSET = 0;
constexpr uint32_t DICE_CLUSTER_BLAS_RECORD_OFFSET = 16;
constexpr uint32_t DICE_CLUSTER_RECORDS_OFFSET = 256;
constexpr uint32_t DICE_CLUSTER_RECORD_SIZE = 32; // VkClusterAccelerationStructureInstantiateClusterInfoNV.
constexpr uint32_t DICE_CLUSTER_BLAS_RECORD_SIZE = 16; // VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV.
constexpr uint32_t DICE_COMBINED_TRIANGLES = 64;

// Push constants of MODE_CLUSTER_RECORDS.
struct DiceClusterParams {
	uint32_t vertex_address[2];
	uint32_t template_address[2];
	uint32_t clas_addresses[2];
	uint32_t template_stride;
	uint32_t pad;
};
static_assert(sizeof(DiceClusterParams) == 32);

uint64_t _dice_align_up(uint64_t p_value, uint64_t p_alignment) {
	const uint64_t alignment = MAX(p_alignment, uint64_t(1));
	return (p_value + alignment - 1) / alignment * alignment;
}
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
	modes.push_back("\n#define MODE_CLUSTER_BASE\n");
	modes.push_back("\n#define MODE_ARGS\n");
	modes.push_back("\n#define MODE_CLUSTER_RECORDS\n");
	dice_shader.shader.initialize(modes, "\n#define CONFIG_COUNT " + itos(RTTessTable::get_config_count()) + "u\n");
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

	// The cluster records pass writes Vulkan's record layouts itself.
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();
	clusters_wanted = bool(GLOBAL_GET("rendering/pathtracing/displacement_clusters")) && caps.supported &&
			caps.instantiate_record_size == DICE_CLUSTER_RECORD_SIZE && caps.bottom_level_record_size == DICE_CLUSTER_BLAS_RECORD_SIZE;
	// A check that runs on devices without clusters (BERLENGA_DICE_CLUSTER_CHECK=1): the dice passes write their cluster
	// lists, read back and rebuilt from the templates' indices against the dice mesh (_dice_check_clusters()).
	cluster_check = OS::get_singleton()->has_environment("BERLENGA_DICE_CLUSTER_CHECK");
	output_hash = OS::get_singleton()->has_environment("BERLENGA_DICE_HASH");
	dice_rate_log = OS::get_singleton()->has_environment("BERLENGA_DICE_RATE_STATS");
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
	_dice_free_rid(r_job.triangle_bases);
	_dice_free_clusters(r_job);
	_dice_free_rid(r_job.cluster_list);
	r_job.cluster_capacity = 0;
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
	for (RID *buffer : { &template_storage, &cluster_scratch, &blas_records, &blas_addresses }) {
		_dice_free_rid(*buffer);
	}
	cluster_scratch_capacity = 0;
	blas_records_capacity = 0;
	blas_addresses_capacity = 0;
	template_address = 0;
	templates_failed = false;
	cluster_pending.clear();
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

// Whether the surface is diced in this view: what _dice_prepare() checks before it makes or resizes a dice mesh. Reads
// only, so captures are planned with it on worker threads.
bool RTDisplacementDicer::_dice_takes(const void *p_surf, const Transform3D &p_transform, uint32_t p_record) const {
	static const bool enabled = GLOBAL_GET("rendering/pathtracing/tessellated_displacement");
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (!enabled || !surf->shader || !surf->shader->rt_capture.displaces || surf->owner->mesh_instance.is_valid() ||
			surf->primitive != RSE::PRIMITIVE_TRIANGLES) {
		return false;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	void *source = surf->surface;
	const uint64_t format = mesh_storage->mesh_surface_get_format(source);
	if ((format & RSE::ARRAY_FLAG_USE_2D_VERTICES) || !(format & RSE::ARRAY_FORMAT_NORMAL)) {
		return false;
	}
	const uint32_t base = _dice_base_triangles(source);
	if (base == 0) {
		return false;
	}
	// A mesh instance is diced only while its triangles' edges span more than the dice rate at its nearest point, the
	// rule the MultiMesh records already follow (_dice_select_records(), which chose p_record): elsewhere dicing adds no
	// points, and the dice mesh would only copy the base (a valley's terrain chunks took 3.8 GB this way). A diced
	// surface keeps its dice mesh down to half the rate, so one at the edge does not swap every frame.
	// Nor is one whose relief has faded out at its nearest point (get_view_fade()).
	if (p_record == UINT32_MAX) {
		const AABB world_box = p_transform.xform(mesh_storage->mesh_surface_get_aabb(source));
		if (_dice_view_distance(world_box) >= _dice_fade_distance(p_surf, p_transform.basis)) {
			return false;
		}
		const DiceJob *existing = dice_jobs.getptr(DiceKey{ p_surf, p_record });
		if (!(_dice_edge_pixels(world_box, base) > _dice_rate() * (existing && existing->surface ? 0.5f : 1.0f))) {
			return false;
		}
	}
	return true;
}

uint32_t RTDisplacementDicer::_dice_base_triangles(void *p_mesh_surface) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(p_mesh_surface);
	return (index_count > 0 ? index_count : mesh_storage->mesh_surface_get_vertex_count(p_mesh_surface)) / 3;
}

void *RTDisplacementDicer::_dice_prepare(const void *p_surf, const Transform3D &p_transform, uint32_t p_record) {
	if (!_dice_takes(p_surf, p_transform, p_record)) {
		return nullptr;
	}
	_dice_initialize();
	if (!dice_available) {
		return nullptr;
	}

	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	void *source = surf->surface;
	const uint64_t format = mesh_storage->mesh_surface_get_format(source);
	const uint32_t base = _dice_base_triangles(source);
	const DiceKey dice_key{ p_surf, p_record };
	DiceJob *existing = dice_jobs.getptr(dice_key);
	const float fade_distance = _dice_fade_distance(p_surf, p_transform.basis);
	// Another view this frame: the dice mesh as the first left it. Its raster draws and captures hold the mesh and its
	// buffers until the frame ends, so it is only resized or made anew on a frame's first use.
	if (existing && existing->surface && existing->last_frame == RSG::rasterizer->get_frame_number()) {
		dice_capacity_current += uint64_t(existing->base_triangles) + existing->extra_vertices;
		existing->transform = p_transform;
		existing->fade_distance = fade_distance;
		existing->bound = _dice_bound(p_surf, p_transform.basis);
		return existing->surface;
	}
	// Capacity follows what the surface needed at the dice rate (read back a few frames late), with a quarter of
	// headroom, in power-of-two steps; the view's budget is shared out in proportion when the needs exceed it. Until
	// a need is known, a first guess; the dicing coarsens its rate meanwhile rather than drop triangles.
	const uint64_t budget = uint64_t(MAX(int(GLOBAL_GET("rendering/pathtracing/displacement_triangle_budget")), 0));
	const uint64_t most = MIN(budget, uint64_t(base) * DICE_MAX_EXTRA_PER_TRIANGLE);
	uint64_t desired = existing && existing->needed != UINT32_MAX ? uint64_t(existing->needed) * 5 / 4 + 1024 : MIN(uint64_t(base) * 16, budget / 8);
	desired = MIN(desired, most);
	if (dice_desired_previous > budget && dice_desired_previous > 0) {
		desired = desired * budget / dice_desired_previous;
	}
	dice_desired_current += desired;
	const uint64_t bucket = MIN(uint64_t(Math::next_power_of_2(uint32_t(MAX(desired, uint64_t(DICE_MIN_EXTRA))))), MAX(most, uint64_t(DICE_MIN_EXTRA)));
	// A new or growing capacity takes at most the budget's room left this frame: before any need is read back, every
	// surface's first guess would otherwise be allocated at once (a terrain's many chunks took several times the
	// budget on the first frames). A surface left short coarsens its rate until its need arrives.
	const uint64_t room = budget > dice_capacity_current ? budget - dice_capacity_current : 0;
	// The dice mesh copies its base triangles too, so they count against the budget: a new dice mesh past it waits
	// (the surface draws undiced meanwhile, as before its first frame), so the dice meshes' memory stays bounded.
	if (!(existing && existing->surface) && uint64_t(base) + DICE_MIN_EXTRA > room) {
		return nullptr;
	}
	uint32_t extra = uint32_t(MIN(bucket, MAX(room, uint64_t(DICE_MIN_EXTRA))));
	if (existing && existing->surface) {
		const uint64_t current = existing->extra_vertices;
		if (bucket > current) {
			existing->small_frames = 0;
			extra = uint32_t(MAX(uint64_t(extra), current)); // short of room: keep what it holds, never shrink here
		} else if (bucket * 4 <= current && ++existing->small_frames > DICE_SHRINK_FRAMES) {
			existing->small_frames = 0;
		} else {
			if (bucket * 4 > current) {
				existing->small_frames = 0;
			}
			extra = uint32_t(current);
		}
	}
	dice_capacity_current += uint64_t(base) + extra;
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
	job.fade_distance = fade_distance;
	job.bound = _dice_bound(p_surf, p_transform.basis);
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
	mesh_storage->mesh_set_no_clusters(job.mesh);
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
	job.triangle_bases = rd->storage_buffer_create(uint32_t(triangle_capacity * 4));
	rd->set_resource_name(job.triangle_bases, "RT dice triangle bases");
	// One cluster per whole base triangle at most, and one per sub-triangle record.
	const uint64_t cluster_capacity = uint64_t(base) + extra_triangles;
	if ((clusters_wanted || cluster_check) && !templates_failed && cluster_capacity * DICE_CLUSTER_RECORD_SIZE + DICE_CLUSTER_RECORDS_OFFSET <= UINT32_MAX) {
		job.cluster_list = rd->storage_buffer_create(uint32_t(cluster_capacity * 16));
		if (job.cluster_list.is_valid()) {
			rd->set_resource_name(job.cluster_list, "RT dice cluster list");
			job.cluster_capacity = uint32_t(cluster_capacity);
		}
	}
	for (int m = 0; m < DiceShader::MODE_MAX; m++) {
		if (m == DiceShader::MODE_CLUSTER_RECORDS) {
			continue; // Made with the records buffer (_dice_job_clusters()).
		}
		job.uniform_sets[m] = rd->uniform_set_create(_dice_uniforms(job), dice_shader.version_shader[m], 0);
	}
	return job.surface;
}

// Set 0 of every dice pass but MODE_CLUSTER_RECORDS, which adds binding 10.
Vector<RD::Uniform> RTDisplacementDicer::_dice_uniforms(const DiceJob &p_job) const {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID dst_vertices = mesh_storage->mesh_surface_get_vertex_buffer(p_job.surface);
	const RID dst_attributes = mesh_storage->mesh_surface_get_attribute_buffer(p_job.surface);
	const RID dst_indices = mesh_storage->mesh_surface_get_index_buffer(p_job.surface, 0);
	Vector<RD::Uniform> uniforms;
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, dst_vertices));
	// No attributes to write: any buffer, never written.
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, dst_attributes.is_valid() ? dst_attributes : p_job.counters));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 6, dst_indices));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 7, p_job.records));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 8, dice_stats));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, p_job.rows));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, dice_table));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, p_job.counters));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, p_job.params));
	// Without cluster templates the list is never written (cluster_capacity 0): any buffer.
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 9, p_job.cluster_list.is_valid() ? p_job.cluster_list : p_job.records));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 11, p_job.triangle_bases));
	return uniforms;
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

float RTDisplacementDicer::_dice_rate() const {
	return MAX(GLOBAL_GET_CACHED(float, "rendering/pathtracing/displacement_dice_rate"), 0.25f) * dice_rate_scale;
}

// The rate controller of NVIDIA's forest demo (vk_forest_ray_tracing, TerrainVk::applyTessellationRateAdaptation), on
// the dicing's triangle budget: every rate change re-dices every displacing surface, so the rate holds while the
// triangles needed stay within 60-90% of the budget; once they leave that band it settles back to 70-80% in steps of
// at most 1% a frame (needs scale as 1 / rate^2), and past 95% it coarsens x1.3 at once. The needs are read back
// every few frames: between read-backs the last one is carried to the current rate by that square law. The rate never
// goes finer than displacement_dice_rate (the quality asked for), nor coarser than 256 pixels a segment (the demo's
// bound). The per-surface coarsening of the dice shader (MODE_SCALE) still catches a surface over its own capacity.
void RTDisplacementDicer::_dice_update_rate() {
	if (dice_stats_needed == UINT64_MAX) {
		return;
	}
	const uint64_t budget = uint64_t(MAX(int(GLOBAL_GET("rendering/pathtracing/displacement_triangle_budget")), 0));
	if (budget == 0) {
		return;
	}
	const float base_rate = MAX(GLOBAL_GET_CACHED(float, "rendering/pathtracing/displacement_dice_rate"), 0.25f);
	const float coarsest = MAX(256.0f / base_rate, 1.0f);
	const float carried = dice_stats_scale / dice_rate_scale;
	const float usage = float(double(dice_stats_needed) / double(budget)) * carried * carried;
	const float previous = dice_rate_scale;
	if (usage > 0.95f) {
		dice_rate_scale = MIN(dice_rate_scale * 1.3f, coarsest);
	} else if (dice_rate_settling || usage > 0.9f || usage < 0.6f) {
		dice_rate_settling = usage > 0.8f || usage < 0.7f;
		if (dice_rate_settling) {
			dice_rate_scale = CLAMP(dice_rate_scale * CLAMP(Math::sqrt(usage / 0.75f), 0.99f, 1.01f), 1.0f, coarsest);
		}
		if (dice_rate_scale == 1.0f && usage < 0.7f) {
			dice_rate_settling = false; // At the rate asked for with room to spare: nothing to settle towards.
		}
	}
	if (dice_rate_log && dice_rate_scale != previous) {
		print_line(vformat("DICE_RATE frame %d usage %.3f scale %.4f -> %.4f (%.3f px a segment)", int64_t(RSG::rasterizer->get_frame_number()), usage, previous, dice_rate_scale, base_rate * dice_rate_scale));
	}
}

void RTDisplacementDicer::dispatch_dicing(const RenderDataRD *p_render_data, const LocalVector<RTCaptureRequest> &p_requests) {
	if (!dice_available || !p_render_data || !p_render_data->scene_data) {
		return;
	}
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (frame != dice_dispatch_frame) {
		_dice_request_stats(frame);
		dice_dispatch_frame = frame;
	}
	_dice_update_rate();
	const float dice_rate = _dice_rate();
	bool orthogonal = false;
	const float px = _dice_pixels_per_unit(p_render_data, orthogonal);
	const Vector3 camera = scene_data->cam_transform.origin;
	Vector3 side_normals[5];
	constexpr Projection::Planes SIDES[4] = { Projection::PLANE_LEFT, Projection::PLANE_TOP, Projection::PLANE_RIGHT, Projection::PLANE_BOTTOM };
	for (int side = 0; side < 4; side++) {
		side_normals[side] = scene_data->cam_transform.basis.xform(scene_data->cam_projection.get_projection_plane(SIDES[side]).normal).normalized();
	}
	// In a narrow view the ground behind the camera is barely past any side.
	side_normals[4] = scene_data->cam_transform.basis.get_column(Vector3::AXIS_Z).normalized();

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
		params.cluster_capacity = job->cluster_capacity;
		params.fade_distance = job->fade_distance;
		// Only a material that bounds its relief: another's could stand into view from any distance off it.
		const bool bounded = Math::is_finite(job->bound) && !orthogonal;
		params.off_view_scale = bounded ? MAX(float(GLOBAL_GET("rendering/pathtracing/displacement_off_view_scale")), 1.0f) : 1.0f;
		params.bound = bounded ? job->bound : 0.0f;
		for (int side = 0; side < 5; side++) {
			params.view_planes[side * 4 + 0] = float(side_normals[side].x);
			params.view_planes[side * 4 + 1] = float(side_normals[side].y);
			params.view_planes[side * 4 + 2] = float(side_normals[side].z);
		}
		job->dice_frame = frame;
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
	for (int pass = 0; pass < DiceShader::MODE_CLUSTER_RECORDS; pass++) {
		const DiceShader::Mode mode = DiceShader::Mode(pass);
		rd->compute_list_bind_compute_pipeline(list, dice_shader.pipeline[mode]);
		for (const RTCaptureRequest &request : p_requests) {
			const DiceJob *job = request.dice_surface ? dice_jobs.getptr(DiceKey{ request.surf, request.dice_record }) : nullptr;
			if (!job || job->surface != request.dice_surface || (mode == DiceShader::MODE_CLUSTER_BASE && job->cluster_capacity == 0)) {
				continue;
			}
			rd->compute_list_bind_uniform_set(list, job->uniform_sets[mode], 0);
			if (mode == DiceShader::MODE_EMIT) {
				rd->compute_list_dispatch_indirect(list, job->counters, DICE_DISPATCH_OFFSET);
			} else {
				const bool per_triangle = mode == DiceShader::MODE_COUNT || mode == DiceShader::MODE_SPLIT || mode == DiceShader::MODE_CLUSTER_BASE;
				rd->compute_list_dispatch_threads(list, per_triangle ? job->base_triangles : 1u, 1, 1);
			}
		}
		if (pass + 1 < DiceShader::MODE_CLUSTER_RECORDS) {
			rd->compute_list_add_barrier(list);
		}
	}
	rd->compute_list_end();
	RD::get_singleton()->draw_command_end_label();
	if (output_hash) {
		for (const RTCaptureRequest &request : p_requests) {
			const DiceJob *job = request.dice_surface ? dice_jobs.getptr(DiceKey{ request.surf, request.dice_record }) : nullptr;
			if (job && job->surface == request.dice_surface) {
				_dice_print_hash(*job);
			}
		}
	}
	if (cluster_check) {
		for (const RTCaptureRequest &request : p_requests) {
			const DiceJob *job = request.dice_surface ? dice_jobs.getptr(DiceKey{ request.surf, request.dice_record }) : nullptr;
			if (job && job->surface == request.dice_surface && job->cluster_capacity > 0) {
				_dice_check_clusters(*job);
			}
		}
	}
}

// Asks for the needs the last frame that diced wrote, before this frame's first dicing writes over them: those of the
// surfaces it diced only, so ground the camera has turned away from does not count against the budget.
void RTDisplacementDicer::_dice_request_stats(uint64_t p_frame) {
	if (dice_stats_pending || dice_dispatch_frame == UINT64_MAX || p_frame - dice_stats_frame < DICE_STATS_INTERVAL) {
		return;
	}
	if (RD::get_singleton()->buffer_get_data_async(dice_stats, callable_mp_static(&RTDisplacementDicer::_on_dice_stats_read)) != OK) {
		return;
	}
	for (KeyValue<DiceKey, DiceJob> &kv : dice_jobs) {
		kv.value.stats_requested = kv.value.dice_frame == dice_dispatch_frame;
	}
	dice_stats_pending = true;
	dice_request_scale = dice_rate_scale;
	dice_stats_frame = p_frame;
}

void RTDisplacementDicer::_on_dice_stats_read(const PackedByteArray &p_data) {
	// Called by RenderingDevice as it begins a later frame, on the render thread.
	if (dice_owner == nullptr) {
		return;
	}
	dice_owner->dice_stats_pending = false;
	const uint32_t *needed = reinterpret_cast<const uint32_t *>(p_data.ptr());
	const uint32_t slots = uint32_t(p_data.size() / sizeof(uint32_t));
	uint64_t total = 0;
	uint32_t surfaces = 0;
	float bound = 0.0f;
	for (KeyValue<DiceKey, DiceJob> &kv : dice_owner->dice_jobs) {
		if (kv.value.stats_requested && kv.value.stats_slot < slots) {
			kv.value.stats_requested = false;
			kv.value.needed = needed[kv.value.stats_slot];
			total += kv.value.needed;
			surfaces++;
			bound = MAX(bound, kv.value.bound);
		}
	}
	if (dice_owner->dice_rate_log) {
		print_line(vformat("DICE_NEEDS frame %d surfaces %d triangles %d relief up to %.3f m", int64_t(RSG::rasterizer->get_frame_number()), surfaces, int64_t(total), bound));
	}
	dice_owner->dice_stats_needed = total;
	dice_owner->dice_stats_scale = dice_owner->dice_request_scale;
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
	if (mesh_storage->multimesh_bones_per_instance(p_source.base) > 1 || mesh_storage->multimesh_is_animated(p_source.base)) {
		return; // Its records are its copies' bones, not the copies: they draw and trace undiced, posed by their bones.
	}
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
		const AABB world_box = t.xform(aabb);
		if (_dice_view_distance(world_box) >= _dice_fade_distance(p_surf, t.basis)) {
			continue; // Its relief has faded out.
		}
		const float pixels = _dice_edge_pixels(world_box, triangles);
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

// Pixels a surface's mean triangle edge spans at its bounds' nearest point in the view (set_view()): its area (the
// world bounds' box area, a closed mesh's at most) over its triangle count, as equilateral triangles.
float RTDisplacementDicer::_dice_edge_pixels(const AABB &p_world_box, uint32_t p_triangles) const {
	if (p_triangles == 0 || dice_view_px <= 0.0f) {
		return 0.0f;
	}
	const Vector3 size = p_world_box.size;
	const float area = 2.0f * float(size.x * size.y + size.y * size.z + size.z * size.x);
	const float edge = Math::sqrt(4.0f * area / (Math::sqrt(3.0f) * float(p_triangles)));
	return edge * dice_view_px / _dice_view_distance(p_world_box);
}

// Distance from the view (set_view()) to a box's nearest point; 1 in an orthogonal view, where size does not follow it.
float RTDisplacementDicer::_dice_view_distance(const AABB &p_world_box) const {
	const Vector3 nearest = dice_view_camera.clamp(p_world_box.position, p_world_box.position + p_world_box.size);
	return dice_view_orthogonal ? 1.0f : MAX(float(nearest.distance_to(dice_view_camera)), 0.01f);
}

// Distance from which a surface's relief has faded out (displacement_fade() in scene_data_inc.glsl) and dicing it adds
// nothing: where its material's displacement_max, at the transform's largest scale, spans
// displacement_fade_end_pixels. Infinite when the material declares no bound or the fade is off.
float RTDisplacementDicer::_dice_fade_distance(const void *p_surf, const Basis &p_basis) const {
	const float bound = _dice_bound(p_surf, p_basis);
	if (!Math::is_finite(bound) || dice_fade_end <= 0.0f || dice_view_px <= 0.0f) {
		return Math::INF;
	}
	const float distance = bound * dice_view_px / dice_fade_end;
	return dice_view_orthogonal ? (distance > 1.0f ? float(Math::INF) : 0.0f) : distance;
}

// The most a surface's relief stands off it, in metres: its material's displacement_max at the transform's largest
// scale. Infinite when the material declares none.
float RTDisplacementDicer::_dice_bound(const void *p_surf, const Basis &p_basis) const {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (!surf->material || surf->material->displacement_max < 0.0f) {
		return Math::INF;
	}
	// The most a unit normal can grow by: the largest column of a basis without shear, else at most the square root of
	// the columns' summed squares.
	const Vector3 x = p_basis.get_column(0), y = p_basis.get_column(1), z = p_basis.get_column(2);
	const real_t squares[3] = { x.length_squared(), y.length_squared(), z.length_squared() };
	const real_t sum = squares[0] + squares[1] + squares[2];
	const bool sheared = MAX(Math::abs(x.dot(y)), MAX(Math::abs(y.dot(z)), Math::abs(z.dot(x)))) > sum * real_t(1e-4);
	// A hair over, so rounding here never stops the dicing before the shader's fade ends.
	const float scale = 1.001f * float(Math::sqrt(sheared ? sum : MAX(squares[0], MAX(squares[1], squares[2]))));
	return surf->material->displacement_max * scale;
}

uint64_t RTDisplacementDicer::get_fade_stamp(const void *p_surf, const Basis &p_basis, const AABB &p_world_box) const {
	if (dice_view_orthogonal) {
		return 0;
	}
	// The camera's cell of p_size metres.
	auto camera_cell = [&](float p_size) {
		const Vector3 cell = (dice_view_camera / real_t(MAX(p_size, 1e-3f))).floor();
		uint32_t h = hash_murmur3_one_64(uint64_t(int64_t(cell.x)));
		h = hash_murmur3_one_64(uint64_t(int64_t(cell.y)), h);
		h = hash_murmur3_one_64(uint64_t(int64_t(cell.z)), h);
		return uint64_t(hash_fmix32(h)) + 2;
	};
	const float bound = _dice_bound(p_surf, p_basis);
	if (Math::is_finite(bound) && bound > 0.0f && _dice_view_distance(p_world_box) < 2.0f * bound) {
		return camera_cell(bound / 12.0f); // The relief gives way to the eye there (displacement_fade()).
	}
	const float end = _dice_fade_distance(p_surf, p_basis);
	if (!Math::is_finite(end)) {
		return 0;
	}
	if (end <= 0.0f) {
		return 1;
	}
	const float start = end * dice_fade_end / MAX(dice_fade_start, dice_fade_end + 0.01f); // Full relief up to here.
	if (_dice_view_distance(p_world_box) >= end) {
		return 1;
	}
	if (float(p_world_box.get_support(p_world_box.get_center() - dice_view_camera).distance_to(dice_view_camera)) <= start) {
		return 0;
	}
	// A point's relief spans up to p = displacement_fade_start_pixels at `start`; moving the camera by d changes that by
	// at most p d / start pixels, and the faded height by a few times as much.
	return camera_cell(start / 24.0f);
}

void RTDisplacementDicer::get_view_fade(float r_fade[4]) const {
	const float range = MAX(dice_fade_start - dice_fade_end, 0.01f);
	const bool active = dice_fade_end > 0.0f && dice_view_px > 0.0f;
	r_fade[0] = active ? 1.0f / range : 0.0f;
	r_fade[1] = active ? -dice_fade_end / range : 0.0f;
	const float pixel = dice_view_px > 0.0f ? 1.0f / dice_view_px : 0.0f; // the fade off too: displacement_fade() eases at the eye
	r_fade[2] = dice_view_orthogonal ? 0.0f : pixel;
	r_fade[3] = dice_view_orthogonal ? pixel : 0.0f;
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
	dice_desired_previous = dice_desired_current > 0 ? dice_desired_current : dice_desired_previous;
	dice_desired_current = 0;
	dice_capacity_current = 0;
	dice_view_px = _dice_pixels_per_unit(p_render_data, dice_view_orthogonal);
	dice_view_camera = p_render_data->scene_data->cam_transform.origin;
	dice_fade_start = GLOBAL_GET_CACHED(float, "rendering/pathtracing/displacement_fade_start_pixels");
	dice_fade_end = GLOBAL_GET_CACHED(float, "rendering/pathtracing/displacement_fade_end_pixels");
	memset(dice_view_off_view, 0, sizeof(dice_view_off_view));
	if (!dice_view_orthogonal) {
		constexpr Projection::Planes SIDES[4] = { Projection::PLANE_LEFT, Projection::PLANE_TOP, Projection::PLANE_RIGHT, Projection::PLANE_BOTTOM };
		for (int side = 0; side < 4; side++) {
			const Vector3 normal = p_render_data->scene_data->cam_projection.get_projection_plane(SIDES[side]).normal;
			dice_view_off_view[side] = float(normal.z / MAX(Math::abs(side % 2 == 0 ? normal.x : normal.y), real_t(1e-6)));
		}
		dice_view_off_view[4] = MAX(float(GLOBAL_GET_CACHED(float, "rendering/pathtracing/displacement_off_view_scale")), 1.0f);
	}
}

void RTDisplacementDicer::get_view_off_view(float r_off_view[5]) const {
	memcpy(r_off_view, dice_view_off_view, sizeof(dice_view_off_view));
}

bool RTDisplacementDicer::get_view_spacing(float &r_spacing) const {
	r_spacing = _dice_rate() / MAX(dice_view_px, 1e-6f);
	return dice_view_orthogonal;
}

// ---------------------------------------------------------------------------------------------------------------
// Cluster templates ("Step 3b" in docs/ideas/tessellated-displacement.md, after NVIDIA's vk_tessellated_clusters):
// every pattern the dicing writes is one cluster, instantiated each frame from a template built once, so a diced
// surface's BLAS is a cluster BLAS built from its instantiated clusters instead of a full BLAS rebuild over the dice
// mesh's capacity.

namespace {

struct DiceTemplateRange {
	uint32_t first_index;
	uint32_t triangles;
	uint32_t vertices;
};

// The templates' 16-bit indices, in template order (raytracing_dice.glsl's template indices).
void _dice_template_indices(LocalVector<uint16_t> &r_indices, LocalVector<DiceTemplateRange> &r_ranges) {
	const uint32_t configs = RTTessTable::get_config_count();
	for (uint32_t c = 0; c < configs; c++) {
		const RTTessTable::Pattern pattern = RTTessTable::get_pattern(c);
		for (int mirrored = 0; mirrored < 2; mirrored++) {
			r_ranges.push_back({ r_indices.size(), pattern.triangle_count, pattern.vertex_count });
			for (uint32_t t = 0; t < pattern.triangle_count; t++) {
				uint32_t tri[3];
				RTTessTable::get_triangle(pattern.first_triangle + t, tri);
				r_indices.push_back(uint16_t(tri[0]));
				r_indices.push_back(uint16_t(mirrored ? tri[2] : tri[1]));
				r_indices.push_back(uint16_t(mirrored ? tri[1] : tri[2]));
			}
		}
	}
	r_ranges.push_back({ r_indices.size(), 1, 3 });
	for (uint16_t k = 0; k < 3; k++) {
		r_indices.push_back(k);
	}
	r_ranges.push_back({ r_indices.size(), DICE_COMBINED_TRIANGLES, DICE_COMBINED_TRIANGLES * 3 });
	for (uint32_t k = 0; k < DICE_COMBINED_TRIANGLES * 3; k++) {
		r_indices.push_back(uint16_t(k));
	}
}

} // namespace

void RTDisplacementDicer::_dice_free_clusters(DiceJob &r_job) {
	RD *rd = RD::get_singleton();
	RID &set = r_job.uniform_sets[DiceShader::MODE_CLUSTER_RECORDS];
	if (set.is_valid() && rd->uniform_set_is_valid(set)) {
		rd->free_rid(set);
	}
	set = RID();
	// The view first: it reads the storage.
	for (RID *buffer : { &r_job.blas, &r_job.blas_storage, &r_job.clas_storage, &r_job.clas_addresses, &r_job.cluster_records }) {
		_dice_free_rid(*buffer);
	}
	r_job.blas_address = 0;
	r_job.cluster_frame = UINT64_MAX;
}

// Templates 2c and 2c + 1: table config c's pattern and its mirror (raytracing_dice.glsl writes a mirrored pattern's
// triangles as xzy); then one whole triangle (a base triangle's corners) and 64 independent ones (a run of whole base
// triangles), as the sample's combined templates batch low tessellation.
Error RTDisplacementDicer::_dice_build_templates() {
	RD *rd = RD::get_singleton();
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();
	LocalVector<uint16_t> indices;
	LocalVector<DiceTemplateRange> ranges;
	_dice_template_indices(indices, ranges);
	const uint32_t count = ranges.size();

	RD::ClusterOperationLimits limits;
	limits.operation = RD::CLUSTER_OPERATION_BUILD_TEMPLATES;
	limits.max_count = count;
	uint64_t total_triangles = 0;
	uint64_t total_vertices = 0;
	for (const DiceTemplateRange &range : ranges) {
		limits.max_cluster_triangles = MAX(limits.max_cluster_triangles, range.triangles);
		limits.max_cluster_vertices = MAX(limits.max_cluster_vertices, range.vertices);
		total_triangles += range.triangles;
		total_vertices += range.vertices;
	}
	ERR_FAIL_COND_V_MSG(limits.max_cluster_triangles > caps.max_triangles_per_cluster || limits.max_cluster_vertices > caps.max_vertices_per_cluster, ERR_UNAVAILABLE, "Tessellation patterns exceed the device's cluster limits.");
	limits.max_total_triangles = uint32_t(total_triangles);
	limits.max_total_vertices = uint32_t(total_vertices);
	template_max_triangles = limits.max_cluster_triangles;
	template_max_vertices = limits.max_cluster_vertices;

	// Explicit destinations, every template the worst case of one.
	RD::ClusterOperationLimits one = limits;
	one.max_count = 1;
	one.max_total_triangles = limits.max_cluster_triangles;
	one.max_total_vertices = limits.max_cluster_vertices;
	uint64_t template_size = 0;
	uint64_t scratch_size = 0;
	uint64_t unused = 0;
	rd->cluster_get_build_sizes(one, template_size, unused);
	rd->cluster_get_build_sizes(limits, unused, scratch_size);
	ERR_FAIL_COND_V(template_size == 0, ERR_CANT_CREATE);
	const uint64_t stride = _dice_align_up(template_size, caps.template_alignment);
	const uint64_t bytes = stride * count + caps.template_alignment;
	ERR_FAIL_COND_V(bytes > UINT32_MAX || stride > UINT32_MAX, ERR_OUT_OF_MEMORY);
	template_storage = rd->storage_buffer_create(uint32_t(bytes), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_CLUSTER_STORAGE_BIT);
	ERR_FAIL_COND_V(!template_storage.is_valid(), ERR_CANT_CREATE);
	rd->set_resource_name(template_storage, "RT dice cluster templates");
	template_address = _dice_align_up(rd->buffer_get_device_address(template_storage), caps.template_alignment);
	template_stride = uint32_t(stride);

	const BitField<RD::BufferCreationBits> input_bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT;
	const uint32_t index_bytes = indices.size() * sizeof(uint16_t);
	RID index_buffer = rd->storage_buffer_create(_dice_align_up(index_bytes, 4), {}, 0, input_bits);
	const uint32_t record_size = caps.template_record_size;
	RID record_buffer = rd->storage_buffer_create(count * record_size, {}, 0, input_bits);
	RID address_buffer = rd->storage_buffer_create(count * uint32_t(sizeof(uint64_t)), {}, 0, input_bits);
	if (!cluster_scratch.is_valid() || cluster_scratch_capacity < scratch_size) {
		_dice_free_rid(cluster_scratch);
		cluster_scratch = rd->storage_buffer_create(uint32_t(MAX(scratch_size, uint64_t(256))), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		cluster_scratch_capacity = cluster_scratch.is_valid() ? MAX(scratch_size, uint64_t(256)) : 0;
	}
	Error err = ERR_CANT_CREATE;
	if (index_buffer.is_valid() && record_buffer.is_valid() && address_buffer.is_valid() && cluster_scratch.is_valid()) {
		rd->buffer_update(index_buffer, 0, index_bytes, indices.ptr());
		const uint64_t index_address = rd->buffer_get_device_address(index_buffer);
		LocalVector<uint8_t> records;
		records.resize(count * record_size);
		LocalVector<uint64_t> addresses;
		addresses.resize(count);
		for (uint32_t i = 0; i < count; i++) {
			RD::ClusterTemplateRecord record;
			record.cluster_id = 0; // Each instantiation's offset is its first triangle in the dice mesh.
			record.triangle_count = ranges[i].triangles;
			record.vertex_count = ranges[i].vertices;
			record.index_address = index_address + uint64_t(ranges[i].first_index) * sizeof(uint16_t);
			// As RTClusters' templates: one any-hit call per surface for shadow coverage.
			record.geometry_flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
			rd->cluster_encode_template(record, records.ptr() + uint64_t(i) * record_size);
			addresses[i] = template_address + uint64_t(i) * stride;
		}
		rd->buffer_update(record_buffer, 0, count * record_size, records.ptr());
		rd->buffer_update(address_buffer, 0, count * uint32_t(sizeof(uint64_t)), addresses.ptr());
		RD::ClusterBuildInfo build;
		build.limits = limits;
		build.count = count;
		build.records = record_buffer;
		build.dst_addresses = address_buffer;
		build.scratch = cluster_scratch;
		err = rd->cluster_build(build);
	}
	// Freed once the frame's commands ran; the templates keep no reference to their indices.
	for (RID buffer : { index_buffer, record_buffer, address_buffer }) {
		if (buffer.is_valid()) {
			rd->free_rid(buffer);
		}
	}
	if (err != OK) {
		_dice_free_rid(template_storage);
		template_address = 0;
	}
	return err;
}

// The job's records, CLAS block and cluster BLAS storage for its capacity; false when they can't be made.
bool RTDisplacementDicer::_dice_job_clusters(DiceJob &r_job) {
	if (r_job.blas.is_valid()) {
		return true;
	}
	RD *rd = RD::get_singleton();
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();
	const BitField<RD::BufferCreationBits> input_bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT;
	const BitField<RD::BufferCreationBits> storage_bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_CLUSTER_STORAGE_BIT;
	const uint32_t capacity = r_job.cluster_capacity;

	r_job.cluster_records = rd->storage_buffer_create(DICE_CLUSTER_RECORDS_OFFSET + capacity * DICE_CLUSTER_RECORD_SIZE, {}, 0, input_bits);
	r_job.clas_addresses = rd->storage_buffer_create(capacity * uint32_t(sizeof(uint64_t)), {}, 0, input_bits);

	RD::ClusterOperationLimits instantiate;
	instantiate.operation = RD::CLUSTER_OPERATION_INSTANTIATE;
	instantiate.implicit_destinations = true;
	instantiate.max_count = capacity;
	instantiate.max_cluster_triangles = template_max_triangles;
	instantiate.max_cluster_vertices = template_max_vertices;
	instantiate.max_total_triangles = r_job.base_triangles + r_job.extra_triangles;
	instantiate.max_total_vertices = r_job.vertex_capacity;
	uint64_t clas_size = 0;
	uint64_t unused = 0;
	rd->cluster_get_build_sizes(instantiate, clas_size, unused);
	RD::ClusterOperationLimits level;
	level.operation = RD::CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL;
	level.max_count = 1;
	level.max_total_clusters = capacity;
	level.max_clusters_per_blas = capacity;
	uint64_t blas_size = 0;
	rd->cluster_get_build_sizes(level, blas_size, unused);
	const uint64_t clas_bytes = clas_size + caps.cluster_alignment;
	const uint64_t blas_bytes = blas_size + caps.bottom_level_alignment;
	if (clas_size == 0 || blas_size == 0 || clas_bytes > UINT32_MAX || blas_bytes > UINT32_MAX || !r_job.cluster_records.is_valid() || !r_job.clas_addresses.is_valid()) {
		_dice_free_clusters(r_job);
		return false;
	}
	r_job.clas_storage = rd->storage_buffer_create(uint32_t(clas_bytes), {}, 0, storage_bits);
	r_job.blas_storage = rd->storage_buffer_create(uint32_t(blas_bytes), {}, 0, storage_bits);
	if (!r_job.clas_storage.is_valid() || !r_job.blas_storage.is_valid()) {
		_dice_free_clusters(r_job);
		return false;
	}
	rd->set_resource_name(r_job.cluster_records, "RT dice cluster records");
	rd->set_resource_name(r_job.clas_addresses, "RT dice CLAS addresses");
	rd->set_resource_name(r_job.clas_storage, "RT dice CLAS");
	rd->set_resource_name(r_job.blas_storage, "RT dice cluster BLAS");
	const uint64_t base = rd->buffer_get_device_address(r_job.blas_storage);
	const uint64_t offset = _dice_align_up(base, caps.bottom_level_alignment) - base;
	r_job.blas_address = base + offset;
	r_job.blas = rd->blas_create_from_cluster(r_job.blas_storage, offset);

	Vector<RD::Uniform> uniforms = _dice_uniforms(r_job);
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 10, r_job.cluster_records));
	r_job.uniform_sets[DiceShader::MODE_CLUSTER_RECORDS] = rd->uniform_set_create(uniforms, dice_shader.version_shader[DiceShader::MODE_CLUSTER_RECORDS], 0);
	if (!r_job.blas.is_valid() || !r_job.uniform_sets[DiceShader::MODE_CLUSTER_RECORDS].is_valid()) {
		_dice_free_clusters(r_job);
		return false;
	}
	return true;
}

RID RTDisplacementDicer::get_triangle_bases(const void *p_dice_surface) const {
	for (const KeyValue<DiceKey, DiceJob> &kv : dice_jobs) {
		if (kv.value.surface == p_dice_surface) {
			return kv.value.triangle_bases;
		}
	}
	return RID();
}

RID RTDisplacementDicer::get_cluster_blas(const void *p_dice_surface, RID p_positions) {
	if (!clusters_wanted || templates_failed || p_dice_surface == nullptr || !p_positions.is_valid()) {
		return RID();
	}
	DiceJob *job = nullptr;
	DiceKey key;
	for (KeyValue<DiceKey, DiceJob> &kv : dice_jobs) {
		if (kv.value.surface == p_dice_surface) {
			job = &kv.value;
			key = kv.key;
			break;
		}
	}
	if (!job || job->cluster_capacity == 0 || !job->cluster_list.is_valid()) {
		return RID();
	}
	RD *rd = RD::get_singleton();
	if (!template_storage.is_valid()) {
		if (_dice_build_templates() != OK) {
			templates_failed = true;
			ERR_PRINT("Tessellation cluster templates failed to build; diced surfaces trace plain BLASes.");
			return RID();
		}
	}
	if (!_dice_job_clusters(*job)) {
		return RID();
	}

	// The list the last dicing wrote, as instantiation records over the trace's copy of the positions.
	DiceClusterParams params = {};
	const uint64_t vertex_address = rd->buffer_get_device_address(p_positions);
	const uint64_t clas_addresses = rd->buffer_get_device_address(job->clas_addresses);
	params.vertex_address[0] = uint32_t(vertex_address);
	params.vertex_address[1] = uint32_t(vertex_address >> 32);
	params.template_address[0] = uint32_t(template_address);
	params.template_address[1] = uint32_t(template_address >> 32);
	params.clas_addresses[0] = uint32_t(clas_addresses);
	params.clas_addresses[1] = uint32_t(clas_addresses >> 32);
	params.template_stride = template_stride;
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, dice_shader.pipeline[DiceShader::MODE_CLUSTER_RECORDS]);
	rd->compute_list_bind_uniform_set(list, job->uniform_sets[DiceShader::MODE_CLUSTER_RECORDS], 0);
	rd->compute_list_set_push_constant(list, &params, sizeof(params));
	rd->compute_list_dispatch_indirect(list, job->counters, DICE_CLUSTER_DISPATCH_OFFSET);
	rd->compute_list_end();

	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (job->cluster_frame != frame) {
		job->cluster_frame = frame;
		cluster_pending.push_back(key);
	}
	return job->blas;
}

Error RTDisplacementDicer::flush_clusters() {
	if (cluster_pending.is_empty()) {
		return OK;
	}
	RD *rd = RD::get_singleton();
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	LocalVector<DiceJob *> jobs;
	for (const DiceKey &key : cluster_pending) {
		DiceJob *job = dice_jobs.getptr(key);
		if (job && job->cluster_frame == frame && job->blas.is_valid()) {
			jobs.push_back(job);
		}
	}
	cluster_pending.clear();
	if (jobs.is_empty()) {
		return OK;
	}

	RD::ClusterOperationLimits level;
	level.operation = RD::CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL;
	level.max_count = jobs.size();
	uint64_t total_clusters = 0;
	LocalVector<RD::ClusterOperationLimits> limits;
	uint64_t scratch_size = 0;
	uint64_t unused = 0;
	for (DiceJob *job : jobs) {
		RD::ClusterOperationLimits instantiate;
		instantiate.operation = RD::CLUSTER_OPERATION_INSTANTIATE;
		instantiate.implicit_destinations = true;
		instantiate.max_count = job->cluster_capacity;
		instantiate.max_cluster_triangles = template_max_triangles;
		instantiate.max_cluster_vertices = template_max_vertices;
		instantiate.max_total_triangles = job->base_triangles + job->extra_triangles;
		instantiate.max_total_vertices = job->vertex_capacity;
		uint64_t size = 0;
		rd->cluster_get_build_sizes(instantiate, unused, size);
		scratch_size = MAX(scratch_size, size);
		limits.push_back(instantiate);
		total_clusters += job->cluster_capacity;
		level.max_clusters_per_blas = MAX(level.max_clusters_per_blas, job->cluster_capacity);
	}
	ERR_FAIL_COND_V(total_clusters > UINT32_MAX, ERR_OUT_OF_MEMORY);
	level.max_total_clusters = uint32_t(total_clusters);
	uint64_t level_scratch = 0;
	rd->cluster_get_build_sizes(level, unused, level_scratch);
	scratch_size = MAX(scratch_size, level_scratch);

	const BitField<RD::BufferCreationBits> input_bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT;
	const auto ensure = [&](RID &r_buffer, uint64_t &r_capacity, uint64_t p_size, BitField<RD::BufferCreationBits> p_bits, const char *p_name) {
		if (r_buffer.is_valid() && r_capacity >= p_size) {
			return true;
		}
		_dice_free_rid(r_buffer);
		const uint64_t size = MAX(p_size + p_size / 2, uint64_t(256));
		ERR_FAIL_COND_V(size > UINT32_MAX, false);
		r_buffer = rd->storage_buffer_create(uint32_t(size), {}, 0, p_bits);
		r_capacity = r_buffer.is_valid() ? size : 0;
		ERR_FAIL_COND_V(!r_buffer.is_valid(), false);
		rd->set_resource_name(r_buffer, p_name);
		return true;
	};
	ERR_FAIL_COND_V(!ensure(cluster_scratch, cluster_scratch_capacity, scratch_size, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT, "RT dice cluster scratch"), ERR_OUT_OF_MEMORY);
	ERR_FAIL_COND_V(!ensure(blas_records, blas_records_capacity, uint64_t(jobs.size()) * DICE_CLUSTER_BLAS_RECORD_SIZE, input_bits, "RT dice cluster BLAS records"), ERR_OUT_OF_MEMORY);
	ERR_FAIL_COND_V(!ensure(blas_addresses, blas_addresses_capacity, uint64_t(jobs.size()) * sizeof(uint64_t), input_bits, "RT dice cluster BLAS addresses"), ERR_OUT_OF_MEMORY);

	// Each job's clusters, as many as its dicing listed (the count its records pass wrote).
	LocalVector<uint64_t> addresses;
	for (uint32_t i = 0; i < jobs.size(); i++) {
		DiceJob *job = jobs[i];
		RD::ClusterBuildInfo build;
		build.limits = limits[i];
		build.count = job->cluster_capacity;
		build.records = job->cluster_records;
		build.records_offset = DICE_CLUSTER_RECORDS_OFFSET;
		build.dst_addresses = job->clas_addresses;
		build.scratch = cluster_scratch;
		build.implicit_storage = job->clas_storage;
		build.count_buffer = job->cluster_records;
		build.count_offset = DICE_CLUSTER_COUNT_OFFSET;
		const Error err = rd->cluster_build(build);
		ERR_FAIL_COND_V(err != OK, err);
		rd->buffer_copy(job->cluster_records, blas_records, DICE_CLUSTER_BLAS_RECORD_OFFSET, i * DICE_CLUSTER_BLAS_RECORD_SIZE, DICE_CLUSTER_BLAS_RECORD_SIZE);
		addresses.push_back(job->blas_address);
	}
	rd->buffer_update(blas_addresses, 0, addresses.size() * sizeof(uint64_t), addresses.ptr());
	// Every job's cluster BLAS in one build.
	RD::ClusterBuildInfo build;
	build.limits = level;
	build.count = jobs.size();
	build.records = blas_records;
	build.dst_addresses = blas_addresses;
	build.scratch = cluster_scratch;
	return rd->cluster_build(build);
}

// Reads back a job's dice mesh (a stall: parity checks only) and prints a hash of what it holds that does not depend on
// where records landed (split records reserve their slots with atomics, so slots differ run to run): every written
// triangle as its three points' bytes (position, normal and tangent, attributes), rotated to start at its smallest
// point, the triangles sorted.
void RTDisplacementDicer::_dice_print_hash(const DiceJob &p_job) {
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID attribute_buffer = mesh_storage->mesh_surface_get_attribute_buffer(p_job.surface);
	const Vector<uint8_t> vertex_data = rd->buffer_get_data(mesh_storage->mesh_surface_get_vertex_buffer(p_job.surface));
	const Vector<uint8_t> attribute_data = attribute_buffer.is_valid() ? rd->buffer_get_data(attribute_buffer) : Vector<uint8_t>();
	const Vector<uint8_t> index_data = rd->buffer_get_data(mesh_storage->mesh_surface_get_index_buffer(p_job.surface, 0), 0, p_job.index_bytes);
	const uint32_t vertices = p_job.vertex_capacity;
	const uint32_t triangle_capacity = p_job.base_triangles + p_job.extra_triangles;
	ERR_FAIL_COND(vertices == 0 || uint64_t(vertex_data.size()) < uint64_t(vertices) * 12);
	const uint32_t normal_stride = uint32_t(vertex_data.size() / vertices) - 12;
	const uint32_t attribute_stride = uint32_t(attribute_data.size() / vertices);
	const bool wide = uint64_t(index_data.size()) >= uint64_t(triangle_capacity) * 12;
	const auto index_at = [&](uint64_t p_slot) -> uint32_t {
		return wide ? reinterpret_cast<const uint32_t *>(index_data.ptr())[p_slot] : uint32_t(reinterpret_cast<const uint16_t *>(index_data.ptr())[p_slot]);
	};
	const uint32_t point_bytes = 12 + normal_stride + attribute_stride;
	const auto point_of = [&](uint32_t p_vertex, uint8_t *r_bytes) {
		memcpy(r_bytes, vertex_data.ptr() + uint64_t(p_vertex) * 12, 12);
		memcpy(r_bytes + 12, vertex_data.ptr() + uint64_t(vertices) * 12 + uint64_t(p_vertex) * normal_stride, normal_stride);
		if (attribute_stride > 0) {
			memcpy(r_bytes + 12 + normal_stride, attribute_data.ptr() + uint64_t(p_vertex) * attribute_stride, attribute_stride);
		}
	};
	LocalVector<String> triangles;
	LocalVector<uint8_t> tri;
	tri.resize(point_bytes * 3);
	LocalVector<uint8_t> rotated;
	rotated.resize(point_bytes * 3);
	for (uint32_t t = 0; t < triangle_capacity; t++) {
		const uint32_t v[3] = { index_at(uint64_t(t) * 3), index_at(uint64_t(t) * 3 + 1), index_at(uint64_t(t) * 3 + 2) };
		if ((v[0] == v[1] && v[1] == v[2]) || v[0] >= vertices || v[1] >= vertices || v[2] >= vertices) {
			continue;
		}
		for (uint32_t k = 0; k < 3; k++) {
			point_of(v[k], tri.ptr() + k * point_bytes);
		}
		uint32_t first = 0;
		for (uint32_t k = 1; k < 3; k++) {
			if (memcmp(tri.ptr() + k * point_bytes, tri.ptr() + first * point_bytes, point_bytes) < 0) {
				first = k;
			}
		}
		for (uint32_t k = 0; k < 3; k++) {
			memcpy(rotated.ptr() + k * point_bytes, tri.ptr() + ((first + k) % 3) * point_bytes, point_bytes);
		}
		triangles.push_back(String::hex_encode_buffer(rotated.ptr(), rotated.size()));
	}
	triangles.sort();
	uint32_t hash = HASH_MURMUR3_SEED;
	for (const String &triangle : triangles) {
		hash = hash_murmur3_one_32(triangle.hash(), hash);
	}
	print_line(vformat("DICE_HASH base_triangles=%d triangles=%d point_bytes=%d hash=%08x", p_job.base_triangles, triangles.size(), point_bytes, hash_fmix32(hash)));
}

// Reads back a job's dicing (a stall: checks only) and rebuilds every listed cluster's triangles from its template's
// indices plus its first vertex, as the instantiation does: they must be exactly the dice mesh's written triangles, each
// once, at its own index (first triangle + the template's triangle), so cluster hits shade the right triangle.
void RTDisplacementDicer::_dice_check_clusters(const DiceJob &p_job) {
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const Vector<uint8_t> counters = rd->buffer_get_data(p_job.counters, 0, DICE_COUNTER_BYTES);
	const Vector<uint8_t> list = rd->buffer_get_data(p_job.cluster_list, 0, p_job.cluster_capacity * 16);
	const Vector<uint8_t> index_data = rd->buffer_get_data(mesh_storage->mesh_surface_get_index_buffer(p_job.surface, 0), 0, p_job.index_bytes);
	ERR_FAIL_COND(counters.size() < int(DICE_COUNTER_BYTES) || list.size() < int(p_job.cluster_capacity * 16));
	const uint32_t *c = reinterpret_cast<const uint32_t *>(counters.ptr());
	const uint32_t listed = c[5]; // cluster_count
	const uint32_t clusters = MIN(listed, p_job.cluster_capacity);
	const uint32_t triangle_capacity = p_job.base_triangles + p_job.extra_triangles;
	const bool wide = uint64_t(index_data.size()) >= uint64_t(triangle_capacity) * 12;
	const auto index_at = [&](uint64_t p_slot) -> uint32_t {
		return wide ? reinterpret_cast<const uint32_t *>(index_data.ptr())[p_slot] : uint32_t(reinterpret_cast<const uint16_t *>(index_data.ptr())[p_slot]);
	};

	LocalVector<uint16_t> indices;
	LocalVector<DiceTemplateRange> ranges;
	_dice_template_indices(indices, ranges);
	LocalVector<uint8_t> covered;
	covered.resize(triangle_capacity);
	memset(covered.ptr(), 0, triangle_capacity);
	uint32_t mismatches = 0;
	uint32_t doubled = 0;
	uint32_t bad = 0;
	uint64_t cluster_triangles = 0;
	const uint32_t *entries = reinterpret_cast<const uint32_t *>(list.ptr());
	for (uint32_t i = 0; i < clusters; i++) {
		const uint32_t tmpl = entries[i * 4];
		const uint32_t first_vertex = entries[i * 4 + 1];
		const uint32_t first_triangle = entries[i * 4 + 2];
		if (tmpl >= ranges.size() || uint64_t(first_triangle) + ranges[tmpl].triangles > triangle_capacity) {
			bad++;
			continue;
		}
		const DiceTemplateRange &range = ranges[tmpl];
		cluster_triangles += range.triangles;
		for (uint32_t t = 0; t < range.triangles; t++) {
			const uint32_t triangle = first_triangle + t;
			doubled += covered[triangle] ? 1 : 0;
			covered[triangle] = 1;
			for (uint32_t k = 0; k < 3; k++) {
				const uint32_t expected = index_at(uint64_t(triangle) * 3 + k);
				const uint32_t built = first_vertex + indices[range.first_index + t * 3 + k];
				mismatches += expected != built ? 1 : 0;
			}
		}
	}
	// Every written (non-degenerate) triangle must be some cluster's.
	uint32_t written = 0;
	uint32_t uncovered = 0;
	for (uint32_t t = 0; t < triangle_capacity; t++) {
		const uint32_t a = index_at(uint64_t(t) * 3);
		const uint32_t b = index_at(uint64_t(t) * 3 + 1);
		const uint32_t d = index_at(uint64_t(t) * 3 + 2);
		if (a == b && b == d) {
			continue;
		}
		written++;
		uncovered += covered[t] ? 0 : 1;
	}
	print_line(vformat("DICE_CLUSTER_CHECK clusters=%d listed=%d cluster_triangles=%d written_triangles=%d mismatched_indices=%d uncovered=%d doubled=%d bad=%d",
			clusters, listed, cluster_triangles, written, mismatches, uncovered, doubled, bad));
}
