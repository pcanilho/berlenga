/**************************************************************************/
/*  render_raytracing.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "render_raytracing_dice.h"
#include "render_raytracing_persistent.h"
#include "render_raytracing_tet_cage.h"
#include "render_raytracing_volumes.h"

#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"
#include "core/math/math_funcs_binary.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/templates/radix_sort.h"
#include "core/templates/sort_array.h"
#include "servers/rendering/renderer_rd/environment/sky.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.h"
#include "servers/rendering/renderer_rd/forward_clustered/scene_shader_raytracing.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/page_feedback_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/particles_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_billboard.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_rt_material_state.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/storage/environment_storage.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
#include "modules/texture_streaming/texture_streaming.h"
#endif

#include <atomic>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <xmmintrin.h>
#endif

using namespace RendererSceneRenderImplementation;

// Device addresses written into the geometry and material tables must follow the RT validation rules in
// render_raytracing_validation.h. Strict validation reports what was missed.

// Grouping variants kept per mesh. Variants appear when material state changes which surfaces merge.
static constexpr uint32_t RT_MESH_GROUP_MAX_VARIANTS = 4;

// Off-screen cull band (see _update_cull_band).
static constexpr float RT_CULL_BAND_GUARD = 15.0f; // Degrees a side.
static constexpr float RT_CULL_BAND_TURN = 7.5f; // Degrees.
static constexpr float RT_CULL_BAND_MOVE = 1.0f; // Metres.

RTBlasTransformPool::Slot RTBlasTransformPool::allocate(const float *p_matrix) {
	RD *rd = RD::get_singleton();
	if (free_slots.is_empty()) {
		RID page = rd->storage_buffer_create(SLOTS_PER_PAGE * MATRIX_SIZE, Vector<uint8_t>(), 0,
				RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		ERR_FAIL_COND_V(!page.is_valid(), Slot());
		rd->set_resource_name(page, "RT BLAS transform page " + itos(pages.size()));
		pages.push_back(page);
		for (uint32_t i = SLOTS_PER_PAGE; i > 0; i--) {
			free_slots.push_back({ page, (i - 1) * MATRIX_SIZE });
		}
	}
	Slot slot = free_slots[free_slots.size() - 1];
	free_slots.resize(free_slots.size() - 1);
	rd->buffer_update(slot.buffer, slot.offset, MATRIX_SIZE, p_matrix);
	return slot;
}

void RTBlasTransformPool::release(Slot &r_slot) {
	if (r_slot.is_valid()) {
		free_slots.push_back(r_slot);
		r_slot = Slot();
	}
}

void RTBlasTransformPool::clear() {
	RD *rd = RD::get_singleton();
	for (const RID &page : pages) {
		rd->free_rid(page);
	}
	pages.clear();
	free_slots.clear();
}

// RD frees a BLAS together with any mesh buffer it was built from, so the BLAS may already be gone.
// Set while persistent instance slots exist: told of every BLAS the caches free (RenderRaytracing::_persistent_blas_freed).
static void (*_rt_persistent_blas_freed)(RID p_blas) = nullptr;

static void _free_blas_resources(RTBlasTransformPool &r_pool, RID &r_blas, RTBlasTransformPool::Slot *r_transforms, uint32_t p_count) {
	RD *rd = RD::get_singleton();
	if (_rt_persistent_blas_freed && r_blas.is_valid()) {
		_rt_persistent_blas_freed(r_blas);
	}
	if (rd->acceleration_structure_is_valid(r_blas)) {
		rd->free_rid(r_blas);
	}
	r_blas = RID();
	for (uint32_t i = 0; i < p_count; i++) {
		r_pool.release(r_transforms[i]);
	}
}

static void _free_rid_if_valid(RID &r_rid) {
	if (r_rid.is_valid()) {
		RD::get_singleton()->free_rid(r_rid);
		r_rid = RID();
	}
}

// Device address of p_buffer for an RT_GeometryData field. r_source records the buffer for strict validation.
static uint64_t _rt_buffer_address(RID p_buffer, RID &r_source) {
	r_source = p_buffer;
	return RD::get_singleton()->buffer_get_device_address(p_buffer);
}

// As above, for an address of p_buffer cached when it was allocated; the cache must be refreshed with the buffer.
static uint64_t _rt_buffer_address(RID p_buffer, uint64_t p_cached_address, RID &r_source) {
	r_source = p_buffer;
	return p_cached_address;
}

// The results must be handled: a BLAS that failed to build stays invalidated, and so does a TLAS built from it.
[[nodiscard]] static Error _rt_blas_build(RID p_blas) {
	return RD::get_singleton()->blas_build(p_blas);
}

[[nodiscard]] static Error _rt_tlas_build(RID p_tlas, Span<RD::AccelerationStructureInstance> p_instances) {
	return RD::get_singleton()->tlas_build(p_tlas, p_instances);
}

// The entry owns every buffer its BLAS reads, so the BLAS is freed here exactly once, before its inputs.
static void _release_deformed_entry(RTDeformedCacheEntry &r_entry) {
	if (r_entry.dice_cluster && r_entry.ptr) {
		r_entry.ptr->blas = RID(); // The dicer's.
	}
	r_entry.dice_cluster = false;
	if (r_entry.cluster_instance) {
		// ptr->blas is the cluster BLAS's view, freed with it.
		if (r_entry.ptr) {
			r_entry.ptr->blas = RID();
		}
		RTClusters::release_static(r_entry.cluster_instance);
	}
	if (r_entry.ptr) {
		if (r_entry.ptr->blas.is_valid() && !RD::get_singleton()->acceleration_structure_is_valid(r_entry.ptr->blas)) {
			r_entry.ptr->blas = RID(); // Freed with the opacity micromap it carried.
		}
		_free_rid_if_valid(r_entry.ptr->blas);
		memdelete(r_entry.ptr);
		r_entry.ptr = nullptr;
	}
	_free_rid_if_valid(r_entry.owned_ib);
	_free_rid_if_valid(r_entry.owned_vb_full);
	_free_rid_if_valid(r_entry.prev_pos_vb);
	_free_rid_if_valid(r_entry.lss_points);
	_free_rid_if_valid(r_entry.lss_segments);
}

static void _reset_deformed_entry(RTDeformedCacheEntry &r_entry) {
	_release_deformed_entry(r_entry);
	r_entry = RTDeformedCacheEntry();
}

// prepare_frame evicts expired entries; entries never used (last_used_frame 0) don't expire.
static bool _rt_deformed_entry_expired(const RTDeformedCacheEntry &p_entry, uint32_t p_frame) {
	static const uint32_t DEFORMED_CACHE_TTL = (uint32_t)GLOBAL_GET("rendering/pathtracing/deformed_mesh_cache_ttl_frames");
	return p_entry.last_used_frame != 0 && p_frame - p_entry.last_used_frame > DEFORMED_CACHE_TTL;
}

// Replicated index buffers shared by the merged MultiMesh entries of one source surface and LOD (copy r's indices
// are the source's plus r * V whatever the MultiMesh), keyed by everything the indices depend on.
struct RTSharedIndicesKey {
	uint64_t surface = 0; // The mesh surface's address; surface_counter, vertex_count and index_count catch reuse.
	uint32_t surface_counter = 0;
	uint32_t lod = 0;
	uint32_t vertex_count = 0;
	uint32_t index_count = 0;

	bool operator==(const RTSharedIndicesKey &p_other) const {
		return surface == p_other.surface && surface_counter == p_other.surface_counter && lod == p_other.lod &&
				vertex_count == p_other.vertex_count && index_count == p_other.index_count;
	}
	uint32_t hash() const {
		uint32_t h = hash_murmur3_one_64(surface);
		h = hash_murmur3_one_32(surface_counter, h);
		h = hash_murmur3_one_32(lod, h);
		h = hash_murmur3_one_32(vertex_count, h);
		return hash_fmix32(hash_murmur3_one_32(index_count, h));
	}
};

// The current (biggest) buffer per key; retired buffers live on in the entries still holding them.
static HashMap<RTSharedIndicesKey, RTSharedReplicatedIndices *> rt_shared_indices;

// The key's buffer holding at least p_copies copies, with one more ref; null if it can't be allocated.
// RTSharedIndicesKey::lod of an opacity micromap's per-triangle index replicated per copy (surface: the micromap's
// serial, index_count: its triangles): a storage buffer, as micromap index buffers must be.
static constexpr uint32_t RT_SHARED_INDICES_OMM = UINT32_MAX;
// RTSharedIndicesKey::lod of the grass patches' indices of a blade mesh (RenderRaytracing::_rest_tile_patch()).
static constexpr uint32_t RT_SHARED_INDICES_PATCH = UINT32_MAX - 1;

static RTSharedReplicatedIndices *_rt_acquire_shared_indices(const RTSharedIndicesKey &p_key, uint32_t p_copies) {
	RTSharedReplicatedIndices **found = rt_shared_indices.getptr(p_key);
	RTSharedReplicatedIndices *shared = found ? *found : nullptr;
	if (!shared || shared->copies < p_copies) {
		// Grow by half again so merges of slowly rising copy counts don't each start a buffer.
		const uint64_t wanted = shared ? MAX(uint64_t(p_copies), uint64_t(shared->copies) * 3 / 2) : uint64_t(p_copies);
		const uint64_t max_copies = MAX(uint64_t(UINT32_MAX / 4) / MAX(uint64_t(p_key.index_count), uint64_t(1)), uint64_t(1));
		const uint32_t copies = uint32_t(MIN(wanted, max_copies));
		ERR_FAIL_COND_V(copies < p_copies, nullptr);
		RD *rd = RD::get_singleton();
		const RID buffer = p_key.lod == RT_SHARED_INDICES_OMM
				? rd->storage_buffer_create(copies * p_key.index_count * sizeof(int32_t), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT)
				: rd->index_buffer_create(copies * p_key.index_count, RD::INDEX_BUFFER_FORMAT_UINT32, {}, false,
						  RD::BUFFER_CREATION_AS_STORAGE_BIT | RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		ERR_FAIL_COND_V(!buffer.is_valid(), nullptr);
		rd->set_resource_name(buffer, String(p_key.lod == RT_SHARED_INDICES_OMM ? "RT MM shared replicated micromap idx [" : "RT MM shared replicated idx [") + itos(p_key.vertex_count) + " v, " + itos(copies) + " copies]");
		if (shared) {
			shared->retired = true;
			if (shared->refs == 0) {
				rd->free_rid(shared->buffer);
				memdelete(shared);
			}
		}
		shared = memnew(RTSharedReplicatedIndices);
		shared->buffer = buffer;
		shared->copies = copies;
		rt_shared_indices[p_key] = shared;
	}
	shared->refs++;
	return shared;
}

static void _rt_release_shared_indices(RTSharedReplicatedIndices *&r_shared) {
	if (!r_shared) {
		return;
	}
	RTSharedReplicatedIndices *shared = r_shared;
	r_shared = nullptr;
	ERR_FAIL_COND(shared->refs == 0);
	if (--shared->refs > 0) {
		return;
	}
	if (!shared->retired) {
		for (KeyValue<RTSharedIndicesKey, RTSharedReplicatedIndices *> &kv : rt_shared_indices) {
			if (kv.value == shared) {
				rt_shared_indices.erase(kv.key);
				break;
			}
		}
	}
	RD::get_singleton()->free_rid(shared->buffer);
	memdelete(shared);
}

static void _release_merged_mm_entry(RTMergedMMEntry &r_entry) {
	if (r_entry.cluster_instance) {
		// blas is the cluster BLAS's view, freed with it.
		r_entry.blas = RID();
		RTClusters::release_static(r_entry.cluster_instance);
	}
	if (r_entry.blas.is_valid() && !RD::get_singleton()->acceleration_structure_is_valid(r_entry.blas)) {
		r_entry.blas = RID(); // Freed with the opacity micromap it carried.
	}
	// The BLAS first: freeing a build input frees the BLASes built from it, and the shared indices outlive this entry.
	for (RID *resource : { &r_entry.blas, &r_entry.merged_vtx_buffer, &r_entry.prev_pos_buffer }) {
		_free_rid_if_valid(*resource);
	}
	_rt_release_shared_indices(r_entry.shared_indices);
	_rt_release_shared_indices(r_entry.omm_indices);
}

static void _reset_merged_mm_entry(RTMergedMMEntry &r_entry) {
	_release_merged_mm_entry(r_entry);
	r_entry = RTMergedMMEntry();
}

// Grows the entry's previous-position buffer to hold p_bytes; false when it can't be allocated.
static bool _rt_ensure_prev_pos_buffer(RTMergedMMEntry &r_entry, uint32_t p_bytes) {
	if (r_entry.prev_pos_buffer.is_valid() && r_entry.prev_pos_capacity_bytes >= p_bytes) {
		return true;
	}
	_free_rid_if_valid(r_entry.prev_pos_buffer);
	r_entry.prev_pos_capacity_bytes = p_bytes;
	r_entry.prev_pos_buffer = RD::get_singleton()->storage_buffer_create(p_bytes, {}, 0, RD::BUFFER_CREATION_AS_STORAGE_BIT | RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	ERR_FAIL_COND_V(!r_entry.prev_pos_buffer.is_valid(), false);
	r_entry.prev_pos_address = RD::get_singleton()->buffer_get_device_address(r_entry.prev_pos_buffer);
	RD::get_singleton()->set_resource_name(r_entry.prev_pos_buffer, "RT MM merged prev pos");
	return true;
}

// Whether the MultiMesh, mesh or particles an entry was built from (its full RID id) still exists.
static bool _rt_source_alive(uint64_t p_id) {
	const RID source = RID::from_uint64(p_id);
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	return mesh_storage->owns_multimesh(source) || mesh_storage->owns_mesh(source) || RendererRD::ParticlesStorage::get_singleton()->owns_particles(source);
}

// Frames a merged entry may sit unused before it is freed while the capture budget is exceeded.
static constexpr uint32_t RT_BUDGET_EVICT_FRAMES = 30;
// Most mesh LOD levels a MultiMesh record picks from (mesh_lod_per_record); coarser ones trace the last.
static constexpr uint32_t RT_RECORD_LOD_MAX = 16;

// Frames the entry went untraced, for the memory budgets; 0 for one never traced. One that a view binds again after a
// break (path tracing paused, a hidden plant shown) starts over: it is about to be traced, and its views bind their
// captures before prepare_frame() evicts.
static uint32_t _rt_merged_mm_idle_frames(const RTMergedMMEntry &p_entry, uint32_t p_frame) {
	if (p_entry.last_used_frame == 0) {
		return 0;
	}
	const uint32_t idle = p_frame - p_entry.last_used_frame;
	return p_entry.bound_frame == p_frame ? MIN(idle, p_frame - p_entry.bound_since) : idle;
}

// prepare_frame evicts expired entries; entries never used (last_used_frame 0) don't expire.
static bool _rt_merged_mm_entry_expired(const RTMergedMMEntry &p_entry, uint32_t p_frame) {
	static const uint32_t MM_BLAS_CACHE_TTL = (uint32_t)GLOBAL_GET("rendering/pathtracing/multimesh_blas_cache_ttl_frames");
	return p_entry.last_used_frame != 0 && p_frame - p_entry.last_used_frame > MM_BLAS_CACHE_TTL;
}

static bool _fill_surface_blas_geometry(void *p_mesh_surface, RID p_vertex_buffer_override, RID p_index_buffer_override, bool p_force_uncompressed,
		RTSurfaceData *r_surf_data, RD::AccelerationStructureGeometry &r_as_geom, uint32_t p_lod = 0, uint32_t p_primitive_count = 0);

// Refreshes the entry's private index copy; call only after its BLAS was freed.
// p_source / p_index_count: another index buffer over the mesh's vertices to copy (a cluster LOD hierarchy's).
static void _copy_deformed_indices(void *p_mesh_surface, uint32_t p_vertex_count, uint64_t p_cache_key, RTDeformedCacheEntry &r_entry, uint32_t p_lod, RID p_source = RID(), uint32_t p_index_count = 0) {
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID source = p_source.is_valid() ? p_source : mesh_storage->mesh_surface_get_index_buffer(p_mesh_surface, p_lod);
	const uint32_t index_count = p_source.is_valid() ? p_index_count : (source.is_valid() ? mesh_storage->mesh_surface_get_index_count(p_mesh_surface, p_lod) : 0);
	const bool is_16bit = p_vertex_count <= 65536;
	const RD::IndexBufferFormat format = is_16bit ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32;

	if (index_count != r_entry.owned_ib_index_count || format != r_entry.owned_ib_format) {
		_free_rid_if_valid(r_entry.owned_ib);
		r_entry.owned_ib_index_count = 0;
		if (index_count == 0) {
			return;
		}
		r_entry.owned_ib = rd->index_buffer_create(index_count, format, {}, false,
				RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		ERR_FAIL_COND(!r_entry.owned_ib.is_valid());
		rd->set_resource_name(r_entry.owned_ib, "RT deformed owned IB [" + itos(p_cache_key) + "]");
		r_entry.owned_ib_index_count = index_count;
		r_entry.owned_ib_format = format;
	}
	if (r_entry.owned_ib.is_valid()) {
		rd->buffer_copy(source, r_entry.owned_ib, 0, 0, index_count * (is_16bit ? 2u : 4u));
	}
}

// Points each compressed geometry at a row-major 3x4 matrix mapping its positions from unit-AABB space to mesh space.
static void _assign_compression_transforms(RTBlasTransformPool &r_pool, const RT_GeometryData *p_geometries,
		RD::AccelerationStructureGeometry *r_as_geometries, RTBlasTransformPool::Slot *r_transforms, uint32_t p_count) {
	for (uint32_t i = 0; i < p_count; i++) {
		const RT_GeometryData &g = p_geometries[i];
		if ((g.flags & RT_GEOM_FLAG_COMPRESSED) == 0) {
			continue;
		}
		const float matrix[12] = {
			g.aabb_size_x, 0.0f, 0.0f, g.aabb_pos_x,
			0.0f, g.aabb_size_y, 0.0f, g.aabb_pos_y,
			0.0f, 0.0f, g.aabb_size_z, g.aabb_pos_z
		};
		r_transforms[i] = r_pool.allocate(matrix);
		r_as_geometries[i].geometry.triangles.transform_buffer = r_transforms[i].buffer;
		r_as_geometries[i].geometry.triangles.transform_offset = r_transforms[i].offset;
	}
}

static RenderingBillboard::Camera _rt_billboard_camera(const Transform3D &p_transform, const Projection &p_projection) {
	RenderingBillboard::Camera camera;
	camera.transform = p_transform;
	camera.orthogonal = p_projection.is_orthogonal();
	camera.projection_y_scale = p_projection.columns[1][1];
	return camera;
}

static void _rt_store_basis_columns(const Basis &p_basis, float (&r_columns)[3][4]) {
	for (int i = 0; i < 3; i++) {
		const Vector3 column = p_basis.get_column(i);
		r_columns[i][0] = column.x;
		r_columns[i][1] = column.y;
		r_columns[i][2] = column.z;
		r_columns[i][3] = 0.0f;
	}
}

// Billboard inputs of multimesh_merge.glsl for a MultiMesh node at p_node seen from p_camera.
// Mirrors RenderingBillboard::compute_world_transform, mapped into node space.
static RTMergeBillboardParams _rt_merge_billboard_params(const RenderingBillboard::Settings &p_settings, uint32_t p_custom_offset, const Transform3D &p_node, const RenderingBillboard::Camera &p_camera) {
	RTMergeBillboardParams params;
	params.mode = p_settings.mode;
	params.keep_scale = p_settings.keep_scale;
	params.fixed_size_enabled = p_settings.fixed_size;
	params.custom_offset = p_settings.mode == RenderingBillboard::MODE_PARTICLES ? p_custom_offset : UINT32_MAX;
	_rt_store_basis_columns(p_node.basis.inverse() * RenderingBillboard::facing_basis(p_settings.mode, p_camera.transform.basis), params.facing);
	_rt_store_basis_columns(p_node.basis, params.node_basis);
	if (p_settings.fixed_size) {
		const RenderingBillboard::FixedSizeScale scale = RenderingBillboard::fixed_size_scale(p_camera);
		const Vector3 gradient = p_node.basis.xform_inv(scale.gradient);
		params.fixed_size[0] = gradient.x;
		params.fixed_size[1] = gradient.y;
		params.fixed_size[2] = gradient.z;
		params.fixed_size[3] = scale.at(p_node.origin);
	}
	return params;
}

// Transform of the MultiMesh instance record at p_record (row-major 3x4).
static Transform3D _rt_mm_record_transform(const float *p_record) {
	Transform3D xform;
	for (int row = 0; row < 3; row++) {
		xform.basis.rows[row][0] = p_record[row * 4 + 0];
		xform.basis.rows[row][1] = p_record[row * 4 + 1];
		xform.basis.rows[row][2] = p_record[row * 4 + 2];
		xform.origin[row] = p_record[row * 4 + 3];
	}
	return xform;
}

static bool _rt_multimesh_source(RID p_multimesh, RTInstanceSource &r_source) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (mesh_storage->multimesh_get_transform_format(p_multimesh) != RSE::MULTIMESH_TRANSFORM_3D) {
		return false;
	}
	r_source.base = p_multimesh;
	r_source.count = mesh_storage->multimesh_get_instances_to_draw(p_multimesh);
	r_source.gpu_buffer = mesh_storage->multimesh_get_gpu_buffer(p_multimesh);
	r_source.stride = mesh_storage->multimesh_get_stride(p_multimesh);
	mesh_storage->_multimesh_get_motion_vectors_offsets(p_multimesh, r_source.current_offset, r_source.prev_offset);
	r_source.color_offset = mesh_storage->multimesh_uses_colors(p_multimesh) ? mesh_storage->multimesh_get_color_offset(p_multimesh) : UINT32_MAX;
	r_source.custom_offset = mesh_storage->multimesh_uses_custom_data(p_multimesh) ? mesh_storage->multimesh_get_custom_data_offset(p_multimesh) : UINT32_MAX;
	r_source.last_change = mesh_storage->multimesh_get_last_change(p_multimesh);
	r_source.trail_steps = mesh_storage->multimesh_bones_per_instance(p_multimesh); // Instance bones read like trail records.
	r_source.instanced = mesh_storage->multimesh_rt_instanced(p_multimesh);
	r_source.merged = mesh_storage->multimesh_rt_merged(p_multimesh);
	r_source.offscreen_cull = mesh_storage->multimesh_rt_offscreen_cull(p_multimesh);
	return r_source.count > 0;
}

static bool _rt_particles_source(RID p_particles, RTInstanceSource &r_source) {
	RendererRD::ParticlesStorage *particles_storage = RendererRD::ParticlesStorage::get_singleton();
	if (particles_storage->particles_get_mode(p_particles) != RSE::PARTICLES_MODE_3D) {
		return false;
	}
	r_source.count = particles_storage->particles_get_amount(p_particles, r_source.trail_steps);
	r_source.base = p_particles;
	r_source.gpu_buffer = particles_storage->particles_get_instance_buffer(p_particles);
	r_source.stride = 20; // 3x4 transform, color, custom.
	r_source.color_offset = 12;
	r_source.custom_offset = 16;
	particles_storage->particles_get_instance_buffer_motion_vectors_offsets(p_particles, r_source.current_offset, r_source.prev_offset);
	r_source.last_change = RSG::rasterizer->get_frame_number(); // Simulated every frame the system is visible to rays.
	r_source.particles = true;
	r_source.world_space = !particles_storage->particles_is_using_local_coords(p_particles);
	if (r_source.world_space) {
		r_source.dead_position = particles_storage->particles_get_emission_transform(p_particles).origin;
	}
	return r_source.count > 0 && r_source.gpu_buffer.is_valid();
}

// Instance records of a traced MultiMesh or particle system; false when the path tracer can't trace it.
static bool _rt_instance_source(RSE::InstanceType p_type, RID p_base, RTInstanceSource &r_source) {
	switch (p_type) {
		case RSE::INSTANCE_MULTIMESH:
			return _rt_multimesh_source(p_base, r_source);
		case RSE::INSTANCE_PARTICLES:
			return _rt_particles_source(p_base, r_source);
		default:
			return false;
	}
}

// p_source as drawn by a shader that does (p_uses_trails) or doesn't use particle_trails: see RTVertexCapture::drawn_instances.
static RTLodView _rt_lod_view(const RenderDataRD *p_render_data) {
	RTLodView lod;
	if (p_render_data && p_render_data->scene_data && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod")) {
		lod.threshold = p_render_data->scene_data->screen_mesh_lod_threshold;
		lod.distance_multiplier = p_render_data->scene_data->lod_distance_multiplier;
		lod.orthogonal = p_render_data->scene_data->cam_orthogonal;
		lod.camera = p_render_data->scene_data->main_cam_transform.origin;
	}
	return lod;
}

// The level of detail the path tracer draws p_surface of p_inst at, as the rasterizer picks a mesh's LOD from the
// instance's nearest point (RTTlasBuilder::_mm_surface_lod()).
uint32_t RenderRaytracing::surface_lod(const void *p_inst, const void *p_surf, const RTLodView &p_lod) {
	const RenderForwardClustered::GeometryInstanceForwardClustered &inst = *static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surface = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (p_lod.threshold <= 0.0f || !surface || !mesh_storage->mesh_surface_has_lod(surface->surface)) {
		return 0;
	}
	float distance = 1.0f;
	if (!p_lod.orthogonal) {
		const Vector3 aabb_min = inst.transformed_aabb.position;
		const Vector3 aabb_max = aabb_min + inst.transformed_aabb.size;
		distance = Vector3().max(aabb_min - p_lod.camera).max(p_lod.camera - aabb_max).length();
	}
	uint32_t indices = 0;
	return mesh_storage->mesh_surface_get_lod(surface->surface, inst.lod_instance_scale(), distance * p_lod.distance_multiplier, p_lod.threshold, indices);
}

// A mesh part under MultiMesh records (RenderingServer.mesh_set_parts): the part records each record draws in the
// path tracer, thinned at the part's level of detail by raster's own rule (MeshStorage::parts_thinned(), Cook et al.
// 2007); 0 for any other surface. The capture, its merged BLAS and its hits all count copies by it.
uint32_t RenderRaytracing::assembly_parts(const void *p_inst, const void *p_surf, const RTLodView &p_lod) {
	const RenderForwardClustered::GeometryInstanceForwardClustered &inst = *static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	const uint32_t parts = inst.assembly & RenderForwardClustered::ASSEMBLY_PART_COUNT_MASK;
	if (parts == 0) {
		return 0;
	}
	// The level counts camera levels only: a part mesh's shadow-only levels thin nothing (MeshStorage::parts_thin_level()).
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache &surf = *static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	const uint32_t level = RendererRD::MeshStorage::parts_thin_level(surface_lod(p_inst, p_surf, p_lod), RendererRD::MeshStorage::get_singleton()->mesh_surface_get_shadow_only_lod_count(surf.surface));
	return RendererRD::MeshStorage::parts_thinned(parts, inst.assembly >> RenderForwardClustered::ASSEMBLY_THIN_SHIFT, level);
}

static RTInstanceSource _rt_drawn_instances(const RTInstanceSource &p_source, bool p_uses_trails) {
	const RTVertexCapture::Instances drawn = RTVertexCapture::drawn_instances(p_source.count, p_source.stride, p_source.trail_steps, p_uses_trails);
	RTInstanceSource source = p_source;
	source.count = drawn.count;
	source.stride = drawn.stride;
	source.current_offset /= drawn.records_per_instance;
	source.prev_offset /= drawn.records_per_instance;
	source.trail_steps = 1;
	if (source.stride > 0xffu && (source.color_offset != UINT32_MAX || source.custom_offset != UINT32_MAX)) {
		WARN_PRINT_ONCE("Path tracing ignores the instance COLOR and INSTANCE_CUSTOM of particle trails with more than 12 trail bind poses.");
		source.color_offset = UINT32_MAX;
		source.custom_offset = UINT32_MAX;
	}
	return source;
}

// A MultiMesh of rigged plants (MultiMesh instance bones, TreeWind3D's trees): one drawn instance per plant, reading its
// bones' records in a row, that the path tracer can split by plant (RenderRaytracing::RecordSplit). Not when its plants
// carry COLOR or INSTANCE_CUSTOM the hit reads by copy (12 bones or fewer, _rt_drawn_instances()): a partial capture
// would shift them.
static bool _rt_bone_records(RID p_multimesh) {
	RTInstanceSource source;
	if (!_rt_multimesh_source(p_multimesh, source) || source.trail_steps <= 1) {
		return false;
	}
	const RTInstanceSource drawn = _rt_drawn_instances(source, true);
	return drawn.count > 0 && drawn.color_offset == UINT32_MAX && drawn.custom_offset == UINT32_MAX;
}

// Triangles of a merged (source, surface) BLAS, or 0 when the merge bake can't handle it. Captured surfaces don't read
// mesh positions nor instance records, and have no other way to be traced, so neither limits them.
static uint64_t _rt_merged_triangle_count(const RTInstanceSource &p_source, void *p_mesh_surface, bool p_captured) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (!p_captured && p_source.stride > 0xffu) {
		return 0;
	}
	// Compressed positions are UNORM16x4, not float3.
	if (!p_captured && (mesh_storage->mesh_surface_get_format(p_mesh_surface) & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
		return 0;
	}
	const uint32_t vertex_count = mesh_storage->mesh_surface_get_vertex_count(p_mesh_surface);
	const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(p_mesh_surface, 0);
	const bool indexed = mesh_storage->mesh_surface_get_index_buffer(p_mesh_surface, 0).is_valid() && index_count > 0;
	if (vertex_count == 0) {
		return 0;
	}
	const uint64_t triangles = uint64_t(p_source.count) * (indexed ? index_count / 3 : vertex_count / 3);
	// MultiMeshes above the cap, or asked to (multimesh_set_rt_instanced), use the expanded TLAS entries; particles and
	// captured surfaces have none.
	// On a CPU device every MultiMesh is traced as instances over its shared mesh: a merged BLAS stores a copy of every
	// instance's triangles (and its baked vertex buffer), which there is system memory, and its faster traversal is a
	// graphics card's gain. The same triangles either way.
	// RT_MERGE_ON_CPU=1 merges as a graphics card does, so a CPU device can measure the merged path's memory.
	static const uint32_t MM_MERGED_BLAS_MAX_TRIANGLES = RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU && OS::get_singleton()->get_environment("RT_MERGE_ON_CPU").to_int() == 0
			? MIN((uint32_t)GLOBAL_GET("rendering/pathtracing/multimesh_merged_blas_max_triangles"), 256u)
			: (uint32_t)GLOBAL_GET("rendering/pathtracing/multimesh_merged_blas_max_triangles");
	// multimesh_set_rt_merged: a MultiMesh of many parts drawn as one object (a tree's instanced shoots), whose records
	// would otherwise each be a TLAS entry for every copy of the object.
	if (!p_source.particles && !p_captured && (p_source.instanced || (triangles > MM_MERGED_BLAS_MAX_TRIANGLES && !p_source.merged))) {
		return 0;
	}
	return triangles;
}

// Scheduler generation of a pool entry: the RID validator's low byte, never 0.
static uint8_t _rt_entry_generation(RID p_handle) {
	const uint8_t gen = uint8_t(p_handle.get_id() >> 32);
	return gen != 0 ? gen : 1;
}

// Pools whose entries are scheduled; each gets its own scheduler slot range.
enum RTSchedulerPool : uint32_t {
	RT_SCHEDULER_POOL_MERGED_MM,
	RT_SCHEDULER_POOL_CAPTURE,
	RT_SCHEDULER_POOL_CAPTURED_MM,
	RT_SCHEDULER_POOL_COUNT,
};

static uint32_t _rt_scheduler_slot(RID p_handle, RTSchedulerPool p_pool) {
	return p_handle.get_local_index() * RT_SCHEDULER_POOL_COUNT + p_pool;
}

// View frustum for scheduler visibility; contains everything when the view has no scene data.
struct RTViewFrustum {
	Vector<Plane> planes;
	Vector3 points[8];

	explicit RTViewFrustum(const RenderDataRD *p_render_data) {
		if (p_render_data->scene_data) {
			const RenderSceneDataRD *scene_data = p_render_data->scene_data;
			planes = scene_data->cam_projection.get_projection_planes(scene_data->cam_transform);
			scene_data->cam_projection.get_endpoints(scene_data->cam_transform, points);
		}
	}

	bool intersects(const AABB &p_aabb) const {
		return planes.is_empty() || p_aabb.intersects_convex_shape(planes.ptr(), planes.size(), points, 8);
	}
};

_FORCE_INLINE_ static uint32_t _rt_indices_to_primitives(RSE::PrimitiveType p_primitive, uint32_t p_indices) {
	static const uint32_t divisor[RSE::PRIMITIVE_MAX] = { 1, 2, 1, 3, 1 };
	static const uint32_t subtractor[RSE::PRIMITIVE_MAX] = { 0, 0, 1, 0, 2 };
	return (p_indices - subtractor[p_primitive]) / divisor[p_primitive];
}

static void _rt_update_or_grow_storage(RID &r_buffer, uint32_t &r_capacity, const void *p_data, uint32_t p_size, const char *p_name) {
	if (p_size == 0) {
		return;
	}
	if (p_size > r_capacity) {
		if (r_buffer.is_valid()) {
			RD::get_singleton()->free_rid(r_buffer);
		}
		// Half as much again: a size that creeps up a little each frame would make a new buffer, and every uniform set
		// that holds it, each time.
		r_capacity = MAX(p_size, uint32_t(MIN(uint64_t(r_capacity) * 3 / 2, uint64_t(1) << 31)) & ~15u);
		r_buffer = RD::get_singleton()->storage_buffer_create(r_capacity);
		RD::get_singleton()->set_resource_name(r_buffer, p_name);
	}
	RD::get_singleton()->buffer_update(r_buffer, 0, p_size, p_data);
}

// Whether _push_tlas_entry makes the entry a light for next event estimation (an opaque StandardMaterial3D that emits).
static bool _rt_entry_emits(const RTMaterialData *p_mat_data, uint32_t p_material_flags) {
	if (!p_mat_data || p_mat_data->is_custom_shader || ((p_material_flags | p_mat_data->data.flags) & (RT_MAT_FLAG_TRANSPARENT | RT_MAT_FLAG_UNSHADED)) != 0) {
		return false;
	}
	const RT_MaterialData &m = p_mat_data->data;
	const bool textured = (m.flags & RT_MAT_FLAG_HAS_EMISSION_TEX) != 0;
	const bool colored = m.emission_color[0] != 0.0f || m.emission_color[1] != 0.0f || m.emission_color[2] != 0.0f;
	return m.emission_strength != 0.0f && (textured || colored);
}

static void _rt_set_entry_material(RT_GeometryData &r_geometry, const RTMaterialData *p_mat_data, uint32_t p_material_flags, float p_instance_alpha) {
	r_geometry.material_index = rt_pack_material_index(p_mat_data->table_index, rt_instance_transparency(p_instance_alpha));
	r_geometry.material_flags = p_material_flags;
}

// One TLAS instance for RenderingDevice, relative to the trace origin; hit group slot p_sbt_offset of the pipeline
// (SceneShaderRaytracing::rt_sbt_record()).
static RD::AccelerationStructureInstance _rt_rd_instance(const Transform3D &p_transform, const Vector3 &p_origin, RID p_blas, uint32_t p_custom_index, uint32_t p_flags, uint8_t p_mask, uint32_t p_sbt_offset) {
	RD::AccelerationStructureInstance inst;
	inst.id = p_custom_index;
	inst.transform = p_transform;
	inst.transform.origin -= p_origin;
	inst.blas = p_blas;
	inst.flags = BitField<RD::AccelerationStructureInstanceFlagBits>(p_flags);
	inst.mask = p_mask;
	inst.hit_sbt_range = RD::HitShaderBindingTableRange((1ULL << 32) | uint64_t(SceneShaderRaytracing::rt_sbt_record(p_sbt_offset)));
	return inst;
}

// The most light a BaseMaterial3D may pass to count as a thin caster: at a share of a quarter, one filtered ray then
// never weighs more than the light itself.
constexpr float RT_THIN_CASTER_MAX = 0.25f;

// Whether a surface gets the opaque geometry flag. Every ray accepts such a candidate without its any-hit, so with
// opaque shadow traversal (SceneShaderRaytracing::opaque_shadow_traversal()) shadow rays drop gl_RayFlagsNoOpaqueEXT
// and only a surface that lets no light through is flagged: not one cut by alpha scissor, blended or faded, nor glass,
// back-lit or a custom shader's transmitted shadow. Without it, shadow rays force every candidate through the
// any-hit, and only alpha scissor clears the flag, as before.
// A thin caster (RT_MAT_BLEND_CLASS_THIN on an opaque surface) is flagged too: the few shadow rays that filter through
// it force its any-hit (rt_thin_shadow_filters(), raytracing_common_inc.glsl).
static bool _rt_geometry_opaque(bool p_alpha_scissor, uint32_t p_entry_flags) {
	if (p_alpha_scissor) {
		return false;
	}
	if (!SceneShaderRaytracing::opaque_shadow_traversal()) {
		return true;
	}
	if ((p_entry_flags & (RT_MAT_FLAG_TRANSPARENT | RT_MAT_FLAG_INSTANCE_FADE | RT_MAT_FLAG_TRANSMISSIVE)) == 0 &&
			((p_entry_flags >> RT_MAT_BLEND_CLASS_SHIFT) & 7u) == RT_MAT_BLEND_CLASS_THIN) {
		return true;
	}
	return (p_entry_flags & (RT_MAT_FLAG_TRANSPARENT | RT_MAT_FLAG_INSTANCE_FADE | RT_MAT_FLAG_TRANSMISSIVE | RT_MAT_FLAG_BACKLIT | RT_MAT_FLAG_CUSTOM_TRANSMITTANCE)) == 0;
}

static uint32_t _rt_tlas_flags(const RTSurfaceGroupKey &p_key, const RTTriangleFacing &p_facing) {
	return p_facing.instance_flags | (p_key.opaque ? uint32_t(RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT) : 0u);
}

// Whether a deformed BLAS is built for fast builds instead of fast traces. With dynamic compaction on, captures are
// built once and then refitted for as long as they sway (dynamic_refit_area_ratio), and a refit keeps the tree: every
// ray pays for that one build's quality. Fast builds are for what is rebuilt again and again
// (docs/ideas/dynamic-blas-compaction.md, "Build flags").
static bool _rt_deformed_prefers_fast_build(bool p_rebuilds_only) {
	return p_rebuilds_only || !RD::get_singleton()->acceleration_structure_is_dynamic_compaction_enabled() ||
			!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/dynamic_blas_fast_trace");
}

// Triangles of a surface at one of its mesh LOD levels.
static uint64_t _rt_surface_triangles(const void *p_mesh_surface, uint32_t p_lod = 0) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	void *mesh_surface = const_cast<void *>(p_mesh_surface);
	const uint32_t indices = mesh_storage->mesh_surface_get_index_count(mesh_surface, p_lod);
	return (indices > 0 ? indices : mesh_storage->mesh_surface_get_vertex_count(mesh_surface)) / 3;
}

// After geometry could not be made: whether that was for want of memory, which everything else this frame would meet too.
bool RenderRaytracing::_note_memory_short() {
	const uint64_t device_budget = RD::get_singleton()->get_video_memory_budget();
	if (device_budget == 0 || RD::get_singleton()->get_video_memory_usage() <= device_budget - device_budget / 8) {
		return false;
	}
	build_budget.set_exhausted();
	return true;
}

// Counts a BLAS just made in the frame's memory for new geometry, or that there was no memory left for it.
void RenderRaytracing::_count_new_blas(RID p_blas, Span<RD::AccelerationStructureGeometry> p_geometries) {
	if (!p_blas.is_valid()) {
		_note_memory_short(); // Else refused for its geometry.
		return;
	}
	uint64_t triangles = 0;
	for (const RD::AccelerationStructureGeometry &geometry : p_geometries) {
		if (geometry.type == RD::AccelerationStructureGeometry::TYPE_TRIANGLES) {
			const RD::AccelerationStructureGeometry::Triangles &t = geometry.geometry.triangles;
			triangles += (t.index_buffer.is_valid() ? t.index_count : t.vertex_count) / 3;
		}
	}
	build_budget.add_created(RD::get_singleton()->acceleration_structure_get_memory_size(p_blas), triangles);
}

RID RenderRaytracing::_create_blas(Span<RD::AccelerationStructureGeometry> p_geometries, bool p_prefer_fast_build, bool p_allow_update, const String &p_name, LocalVector<RID> &r_dirty_blas_list) {
	if (build_budget.is_exhausted()) {
		build_budget.add_waiting();
		return RID();
	}
	BitField<RD::AccelerationStructureFlagBits> as_flags = p_prefer_fast_build
			? RD::ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT
			: RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT;
	if (p_allow_update) {
		as_flags.set_flag(RD::ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT);
	}
	RID blas = RD::get_singleton()->blas_create(p_geometries, as_flags);
	_count_new_blas(blas, p_geometries);
	if (!blas.is_valid()) {
		return RID();
	}
	RD::get_singleton()->set_resource_name(blas, p_name);
	r_dirty_blas_list.push_back(blas);
	return blas;
}

void RendererSceneRenderImplementation::rt_assign_surface_groups(Span<RTSurfaceGroupKey> p_keys, LocalVector<uint32_t> &r_leaders) {
	r_leaders.resize(p_keys.size());
	for (uint32_t i = 0; i < p_keys.size(); i++) {
		r_leaders[i] = i;
		for (uint32_t j = 0; j < i; j++) {
			if (p_keys[j] == p_keys[i]) {
				r_leaders[i] = j;
				break;
			}
		}
	}
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

static RenderRaytracing *_rt_persistent_owner = nullptr;

void RenderRaytracing::initialize(RenderForwardClustered *p_owner) {
	owner = p_owner;
	_rt_persistent_owner = this;
	_rt_persistent_blas_freed = [](RID p_blas) {
		if (_rt_persistent_owner) {
			_rt_persistent_owner->_persistent_blas_freed(p_blas);
		}
	};
	RTClusters::persistent_blas_freed = _rt_persistent_blas_freed;
	RTClusters::persistent_blas_referenced = [](RID p_blas) {
		return _rt_persistent_owner && _rt_persistent_owner->_persistent_blas_referenced(p_blas);
	};
	// Initialized eagerly: vertex captures resolve materials before build_tlas() runs prepare_frame().
	bindless_block = memnew(BindlessBlock);
	bindless_block->initialize(RD::get_singleton());
	BindlessBlock::add_replace_listener(&RenderRaytracing::_texture_replaced_listener, this);
#ifdef RT_VALIDATION_ENABLED
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "rendering/pathtracing/debug/strict_validation"), false);
#endif

	// Initialize merged MultiMesh BLAS compute shader.
	Vector<String> merge_modes;
	merge_modes.push_back("\n");
	merge_modes.push_back("\n#define MODE_INDEXED\n");
	mm_merge_shader.shader.initialize(merge_modes);
	mm_merge_shader.version = mm_merge_shader.shader.version_create();
	for (int i = 0; i < MergeShader::MODE_MAX; i++) {
		mm_merge_shader.version_shader[i] = mm_merge_shader.shader.version_get_shader(mm_merge_shader.version, i);
		mm_merge_shader.pipeline[i] = RD::get_singleton()->compute_pipeline_create(mm_merge_shader.version_shader[i]);
		RD::get_singleton()->set_resource_name(mm_merge_shader.pipeline[i], "RT MM merge pipeline [mode=" + itos(i) + "]");
	}

	// Strand hair as linear swept spheres, where the device has them (the shaders get RT_LSS alike).
	lss_enabled = GLOBAL_GET("rendering/pathtracing/linear_swept_spheres") && RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_LINEAR_SWEPT_SPHERES);
	if (lss_enabled) {
		Vector<String> lss_modes;
		lss_modes.push_back("\n");
		lss_shader.shader.initialize(lss_modes);
		lss_shader.version = lss_shader.shader.version_create();
		lss_shader.version_shader = lss_shader.shader.version_get_shader(lss_shader.version, 0);
		lss_shader.pipeline = RD::get_singleton()->compute_pipeline_create(lss_shader.version_shader);
		lss_enabled = lss_shader.pipeline.is_valid();
	}

	// Bounds of captured points, for the scheduler's refit-by-bounds rule.
	{
		Vector<String> bounds_modes;
		bounds_modes.push_back("\n");
		capture_bounds_shader.shader.initialize(bounds_modes);
		capture_bounds_shader.version = capture_bounds_shader.shader.version_create();
		capture_bounds_shader.version_shader = capture_bounds_shader.shader.version_get_shader(capture_bounds_shader.version, 0);
		capture_bounds_shader.pipeline = RD::get_singleton()->compute_pipeline_create(capture_bounds_shader.version_shader);
	}

	// Transforms of animated tetrahedral cages.
	{
		Vector<String> cage_modes;
		cage_modes.push_back("\n");
		cage_shader.shader.initialize(cage_modes);
		cage_shader.version = cage_shader.shader.version_create();
		cage_shader.version_shader = cage_shader.shader.version_get_shader(cage_shader.version, 0);
		cage_shader.pipeline = RD::get_singleton()->compute_pipeline_create(cage_shader.version_shader);
	}

	// The sky's importance map for its light sample.
	{
		Vector<String> sky_modes;
		sky_modes.push_back("\n");
		sky_modes.push_back("\n#define USE_RADIANCE_OCTMAP_ARRAY\n");
		sky_importance_shader.shader.initialize(sky_modes);
		sky_importance_shader.version = sky_importance_shader.shader.version_create();
		for (int i = 0; i < 2; i++) {
			sky_importance_shader.version_shader[i] = sky_importance_shader.shader.version_get_shader(sky_importance_shader.version, i);
			sky_importance_shader.pipeline[i] = RD::get_singleton()->compute_pipeline_create(sky_importance_shader.version_shader[i]);
		}
	}

	// The emissive surfaces' triangles and the frame's points on them (docs/ideas/emissive-light-pool.md).
	{
		Vector<String> pool_modes;
		pool_modes.push_back("\n#define MODE_WEIGH\n" + RTClusters::shader_defines());
		pool_modes.push_back("\n#define MODE_SUM\n" + RTClusters::shader_defines());
		pool_modes.push_back("\n#define MODE_DRAW\n" + RTClusters::shader_defines());
		emissive_pool_shader.shader.initialize(pool_modes);
		emissive_pool_shader.version = emissive_pool_shader.shader.version_create();
		for (int i = 0; i < EMISSIVE_POOL_MODES; i++) {
			emissive_pool_shader.version_shader[i] = emissive_pool_shader.shader.version_get_shader(emissive_pool_shader.version, i);
			emissive_pool_shader.pipeline[i] = RD::get_singleton()->compute_pipeline_create(emissive_pool_shader.version_shader[i]);
		}
	}

	// The screen sky after the trace (docs/ideas/pt-sky-after-trace.md).
	{
		Vector<String> sky_modes;
		sky_modes.push_back("\n");
		sky_composite_shader.shader.initialize(sky_modes);
		sky_composite_shader.version = sky_composite_shader.shader.version_create();
		sky_composite_shader.version_shader = sky_composite_shader.shader.version_get_shader(sky_composite_shader.version, 0);
		sky_composite_shader.pipeline = RD::get_singleton()->compute_pipeline_create(sky_composite_shader.version_shader);
	}

	// RR diffuse albedo guide fade (forest demo item 17).
	{
		Vector<String> flatten_modes;
		flatten_modes.push_back("\n");
		guide_flatten_shader.shader.initialize(flatten_modes);
		guide_flatten_shader.version = guide_flatten_shader.shader.version_create();
		guide_flatten_shader.version_shader = guide_flatten_shader.shader.version_get_shader(guide_flatten_shader.version, 0);
		guide_flatten_shader.pipeline = RD::get_singleton()->compute_pipeline_create(guide_flatten_shader.version_shader);
	}

	// TLAS records of instanced MultiMesh copies.
	{
		Vector<String> modes;
		modes.push_back("\n");
		mm_records_shader.shader.initialize(modes);
		mm_records_shader.version = mm_records_shader.shader.version_create();
		mm_records_shader.version_shader = mm_records_shader.shader.version_get_shader(mm_records_shader.version, 0);
		mm_records_shader.pipeline = RD::get_singleton()->compute_pipeline_create(mm_records_shader.version_shader);
	}

	// Live lists of rested grass tiles.
	{
		Vector<String> modes;
		modes.push_back("\n");
		rest_compact_shader.shader.initialize(modes);
		rest_compact_shader.version = rest_compact_shader.shader.version_create();
		rest_compact_shader.version_shader = rest_compact_shader.shader.version_get_shader(rest_compact_shader.version, 0);
		rest_compact_shader.pipeline = RD::get_singleton()->compute_pipeline_create(rest_compact_shader.version_shader);
	}

	// Grass patches: a rested tile's blades baked into one BLAS.
	{
		Vector<String> modes;
		modes.push_back("\n#define MODE_VERTICES\n");
		modes.push_back("\n#define MODE_INDICES\n");
		rest_patch_shader.shader.initialize(modes);
		rest_patch_shader.version = rest_patch_shader.shader.version_create();
		for (int m = 0; m < RestPatchShader::MODE_MAX; m++) {
			rest_patch_shader.version_shader[m] = rest_patch_shader.shader.version_get_shader(rest_patch_shader.version, m);
			rest_patch_shader.pipeline[m] = RD::get_singleton()->compute_pipeline_create(rest_patch_shader.version_shader[m]);
		}
	}

	// rendering/pathtracing/path_core 2's sort of a band's recorded hits.
	{
		Vector<String> modes;
		modes.push_back("\n");
		path_sort_shader.shader.initialize(modes);
		path_sort_shader.version = path_sort_shader.shader.version_create();
		path_sort_shader.version_shader = path_sort_shader.shader.version_get_shader(path_sort_shader.version, 0);
		path_sort_shader.pipeline = RD::get_singleton()->compute_pipeline_create(path_sort_shader.version_shader);
	}

	_omm_initialize();
	clusters.initialize();
}

// The renderer that queued the rest live count read-backs (_on_rest_live_counts_read).
static RenderRaytracing *_rt_rest_owner = nullptr;
// Cage builds whose source mesh is being read back (_on_cage_source_read), as RenderRaytracing::CageBuild. Render thread.
static HashMap<uint64_t, void *> _rt_cage_reads;
static uint64_t _rt_cage_next_read = 0;
// The renderer that queued the coverage read-backs (_on_coverage_read).
static RenderRaytracing *_rt_coverage_owner = nullptr;

RenderRaytracing::~RenderRaytracing() {
	if (_rt_coverage_owner == this) {
		_rt_coverage_owner = nullptr;
	}
	for (KeyValue<RTViewportStateKey, RTViewportState *> &kv : viewport_states) {
		_free_viewport_state_internal(kv.value);
	}
	viewport_states.clear();
	if (_rt_persistent_owner == this) {
		_rt_persistent_owner = nullptr;
		_rt_persistent_blas_freed = nullptr;
		RTClusters::persistent_blas_freed = nullptr;
		RTClusters::persistent_blas_referenced = nullptr;
	}

	_free_tlas_scratch();

	// Before the caches: a micromap's BLASes are its surface's and its mesh groups'.
	_omm_finalize();
	cleanup_caches();
	// After the caches, whose entries release their cluster BLASes.
	clusters.finalize();

	if (mat_ubo_pool_buffer.is_valid()) {
		_free_rid_if_valid(mat_ubo_pool_buffer);
	}

	if (bindless_block) {
		BindlessBlock::remove_replace_listener(&RenderRaytracing::_texture_replaced_listener, this);
		memdelete(bindless_block);
		bindless_block = nullptr;
	}
	if (shader) {
		memdelete(shader);
		shader = nullptr;
	}

	mm_merge_shader.shader.version_free(mm_merge_shader.version);
	if (lss_shader.version.is_valid()) {
		lss_shader.shader.version_free(lss_shader.version);
	}
	_free_cage_buffers();
	_free_rest_tiles();
	if (_rt_rest_owner == this) {
		_rt_rest_owner = nullptr;
	}
	if (path_sort_shader.version.is_valid()) {
		path_sort_shader.shader.version_free(path_sort_shader.version);
	}
	if (rest_patch_shader.version.is_valid()) {
		rest_patch_shader.shader.version_free(rest_patch_shader.version);
	}
	if (rest_compact_shader.version.is_valid()) {
		rest_compact_shader.shader.version_free(rest_compact_shader.version);
	}
	if (mm_records_shader.version.is_valid()) {
		mm_records_shader.shader.version_free(mm_records_shader.version);
	}
	_free_rid_if_valid(mm_record_job_buffer);
	_free_rid_if_valid(mm_record_view_buffer);
	mm_record_job_capacity = 0;
	if (cage_shader.version.is_valid()) {
		cage_shader.shader.version_free(cage_shader.version);
	}
	_free_capture_bounds_buffers();
	if (capture_bounds_shader.version.is_valid()) {
		capture_bounds_shader.shader.version_free(capture_bounds_shader.version);
	}
	if (sky_composite_shader.version.is_valid()) {
		sky_composite_shader.shader.version_free(sky_composite_shader.version);
	}
	if (guide_flatten_shader.version.is_valid()) {
		guide_flatten_shader.shader.version_free(guide_flatten_shader.version);
	}
	if (omm_shader.version.is_valid()) {
		omm_shader.shader.version_free(omm_shader.version);
	}
	if (sky_importance_shader.version.is_valid()) {
		sky_importance_shader.shader.version_free(sky_importance_shader.version);
	}
	if (emissive_pool_shader.version.is_valid()) {
		emissive_pool_shader.shader.version_free(emissive_pool_shader.version);
	}
}

// ---------------------------------------------------------------------------
// Per-viewport state lifecycle
// ---------------------------------------------------------------------------

static RTViewportStateKey _viewport_state_key(const RenderDataRD *p_render_data) {
	return RTViewportStateKey(
			p_render_data->render_buffers.ptr(), p_render_data->viewport, p_render_data->environment);
}

static Ref<RendererRD::Fog::VolumetricFog> _rt_get_volumetric_fog(const RenderDataRD *p_render_data) {
	Ref<RendererRD::Fog::VolumetricFog> fog = RendererRD::Fog::get_active(p_render_data->render_buffers.ptr(), p_render_data->environment);
	return fog.is_valid() && fog->fog_map.is_valid() ? fog : Ref<RendererRD::Fog::VolumetricFog>();
}

RTViewportState *RenderRaytracing::_get_or_create_viewport_state(const RenderDataRD *p_render_data) {
	if (!p_render_data || p_render_data->render_buffers.is_null()) {
		return nullptr;
	}
	RTViewportStateKey key = _viewport_state_key(p_render_data);
	HashMap<RTViewportStateKey, RTViewportState *>::Iterator it = viewport_states.find(key);
	if (it != viewport_states.end()) {
		return it->value;
	}
	RTViewportState *state = memnew(RTViewportState);
	state->render_buffers = p_render_data->render_buffers.ptr();
	viewport_states.insert(key, state);
	return state;
}

RTViewportState *RenderRaytracing::_get_viewport_state(const RenderDataRD *p_render_data) const {
	if (!p_render_data || p_render_data->render_buffers.is_null()) {
		return nullptr;
	}
	RTViewportStateKey key = _viewport_state_key(p_render_data);
	HashMap<RTViewportStateKey, RTViewportState *>::ConstIterator it = viewport_states.find(key);
	return (it != viewport_states.end()) ? it->value : nullptr;
}

void RenderRaytracing::_free_viewport_state_internal(RTViewportState *p_state) {
	if (!p_state) {
		return;
	}
	if (p_state->tlas.is_valid()) {
		RD::get_singleton()->free_rid(p_state->tlas);
	}
	if (p_state->tlas_transparent.is_valid()) {
		RD::get_singleton()->free_rid(p_state->tlas_transparent);
	}
	if (p_state->geometry_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->geometry_buffer);
	}
	if (p_state->motion_index_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->motion_index_buffer);
	}
	if (p_state->motion_transform_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->motion_transform_buffer);
	}
	for (const KeyValue<RTMMSurfaceKey, RID> &kv : p_state->billboard_mm_entries) {
		_free_merged_mm_entry(kv.value);
	}
	_free_capture_entry_map(p_state->capture_entries, false);
	_free_capture_entry_map(p_state->captured_mm_entries, true);
	if (p_state->merge_billboard_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->merge_billboard_buffer);
	}
	if (p_state->assembly_records_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->assembly_records_buffer);
	}
	if (p_state->light_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->light_buffer);
	}
	if (p_state->volume_params_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->volume_params_buffer);
		p_state->volume_params_buffer = RID();
	}
	if (p_state->light_grid_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->light_grid_buffer);
	}
	if (p_state->light_visibility_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->light_visibility_buffer);
	}
	if (p_state->radiance_cache_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->radiance_cache_buffer);
	}
	if (p_state->path_queue_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->path_queue_buffer);
	}
	if (p_state->path_wf_args_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->path_wf_args_buffer);
	}
	if (p_state->cheap_refused_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->cheap_refused_buffer);
	}
	if (p_state->coverage_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->coverage_buffer);
	}
	if (p_state->caustics_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->caustics_buffer);
	}
	if (p_state->light_reuse_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->light_reuse_buffer);
	}
	if (p_state->indirect_reuse_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->indirect_reuse_buffer);
	}
	if (p_state->sky_importance_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->sky_importance_buffer);
	}
	if (p_state->params_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->params_buffer);
	}
	if (p_state->scene_ubo.is_valid()) {
		RD::get_singleton()->free_rid(p_state->scene_ubo);
	}
	for (RID &tex : p_state->light_cache) {
		if (tex.is_valid()) {
			RD::get_singleton()->free_rid(tex);
			tex = RID();
		}
	}
	if (p_state->scene_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(p_state->scene_uniform_set)) {
		RD::get_singleton()->free_rid(p_state->scene_uniform_set);
	}
	if (p_state->fog_shadows_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(p_state->fog_shadows_uniform_set)) {
		RD::get_singleton()->free_rid(p_state->fog_shadows_uniform_set);
	}
	if (p_state->fog_shadows_ubo.is_valid()) {
		RD::get_singleton()->free_rid(p_state->fog_shadows_ubo);
	}
	if (p_state->decal_tlas.is_valid()) {
		RD::get_singleton()->free_rid(p_state->decal_tlas);
	}
	if (p_state->decal_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_state->decal_buffer);
	}
	_persistent_free(p_state);
	memdelete(p_state);
}

void RenderRaytracing::free_viewport_state(RenderSceneBuffersRD *p_render_buffers) {
	LocalVector<RTViewportStateKey> to_remove;
	for (KeyValue<RTViewportStateKey, RTViewportState *> &kv : viewport_states) {
		if (kv.value->render_buffers == p_render_buffers) {
			_free_viewport_state_internal(kv.value);
			to_remove.push_back(kv.key);
		}
	}
	for (const RTViewportStateKey &key : to_remove) {
		viewport_states.erase(key);
	}
}

// ---------------------------------------------------------------------------
// Raytracing / DLSS-RR output textures (stored on the render buffers via named
// scopes) and the per-viewport DLSS upscaler context (in RTViewportState).
// ---------------------------------------------------------------------------

void RenderRaytracing::rt_ensure_textures(RenderSceneBuffersRD *p_render_buffers) {
	ERR_FAIL_NULL(p_render_buffers);

	uint32_t usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT |
			RD::TEXTURE_USAGE_SAMPLING_BIT |
			RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;

	if (!p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RAYTRACING)) {
		p_render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RAYTRACING, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1);
	}
	if (!p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_DEPTH)) {
		p_render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_DEPTH, RD::DATA_FORMAT_R32_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1);
	}
	// A shader medium's scattering, handed from the hit that entered it to raygen (one uint a pixel). Cleared once:
	// raygen reads it only after a hit wrote it, but a read before any write must find nothing, not recycled memory.
	if (!p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_MEDIUM)) {
		const RID medium = p_render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_MEDIUM, RD::DATA_FORMAT_R32_UINT,
				RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT, RD::TEXTURE_SAMPLES_1);
		if (medium.is_valid()) {
			RD::get_singleton()->texture_clear(medium, Color(0, 0, 0, 0), 0, 1, 0, 1);
		}
	}
}

bool RenderRaytracing::rt_get_light_cache(const RenderDataRD *p_render_data, RID &r_irradiance, RID &r_direction, float &r_near, float &r_far) const {
	const RTViewportState *state = _get_viewport_state(p_render_data);
	if (!state || !state->light_cache_active) {
		return false;
	}
	r_irradiance = state->light_cache[state->light_cache_write * 2];
	r_direction = state->light_cache[state->light_cache_write * 2 + 1];
	r_near = state->light_cache_near;
	r_far = state->light_cache_far;
	return r_irradiance.is_valid() && r_direction.is_valid();
}

// The light cache's grid: the internal size over the tile (8 pixels, more past 240 cells
// across, which a pixel's thread a cell can't fill: 64 slices need 8x8 pixels a tile).
static uint32_t _light_cache_tile(const Size2i &p_internal) {
	return MAX(8u, (uint32_t)Math::division_round_up(p_internal.width, 240));
}

static void _light_cache_ensure(RTViewportState *p_state, const Size2i &p_internal, bool p_active, int p_block) {
	uint32_t tile = _light_cache_tile(p_internal);
	// Off: a 1x1x1 stand-in, so the trace's bindings stay valid.
	Vector3i size = p_active ? Vector3i(MAX(1, p_internal.width / int(tile)), MAX(1, p_internal.height / int(tile)), 64) : Vector3i(1, 1, 1);
	if (size == p_state->light_cache_size && p_block == p_state->light_cache_block && p_state->light_cache[0].is_valid()) {
		return;
	}
	for (RID &tex : p_state->light_cache) {
		if (tex.is_valid()) {
			RD::get_singleton()->free_rid(tex);
		}
	}
	RD::TextureFormat tf;
	tf.texture_type = RD::TEXTURE_TYPE_3D;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.width = size.x;
	tf.height = size.y;
	tf.depth = size.z;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
	for (int i = 0; i < 4; i++) {
		p_state->light_cache[i] = RD::get_singleton()->texture_create(tf, RD::TextureView());
		RD::get_singleton()->set_resource_name(p_state->light_cache[i], i % 2 ? "RT Light Cache Direction" : "RT Light Cache Irradiance");
		RD::get_singleton()->texture_clear(p_state->light_cache[i], Color(0, 0, 0, 0), 0, 1, 0, 1);
	}
	// The blocks' rays: irradiance in the first half of the slices, its weighted direction in the second.
	if (p_active) {
		tf.width = Math::division_round_up(size.x, p_block);
		tf.height = Math::division_round_up(size.y, p_block);
		tf.depth = size.z / p_block * 2;
	}
	p_state->light_cache[4] = RD::get_singleton()->texture_create(tf, RD::TextureView());
	RD::get_singleton()->set_resource_name(p_state->light_cache[4], "RT Light Cache Bounce");
	RD::get_singleton()->texture_clear(p_state->light_cache[4], Color(0, 0, 0, 0), 0, 1, 0, 1);
	p_state->light_cache_size = size;
	p_state->light_cache_block = p_block;
	p_state->light_cache_history = false;
}

bool RenderRaytracing::rt_has_texture(RenderSceneBuffersRD *p_render_buffers) const {
	return p_render_buffers && p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RAYTRACING);
}

RID RenderRaytracing::rt_get_texture(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	return p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RAYTRACING);
}

bool RenderRaytracing::rt_has_depth_texture(RenderSceneBuffersRD *p_render_buffers) const {
	return p_render_buffers && p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_DEPTH);
}

RID RenderRaytracing::rt_get_depth_texture(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	return p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_DEPTH);
}

void RenderRaytracing::rt_ensure_sky_texture(RenderSceneBuffersRD *p_render_buffers) {
	ERR_FAIL_NULL(p_render_buffers);

	if (!p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY)) {
		uint32_t usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
		p_render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1);
	}
}

bool RenderRaytracing::rt_has_sky_texture(RenderSceneBuffersRD *p_render_buffers) const {
	return p_render_buffers && p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY);
}

RID RenderRaytracing::rt_get_sky_texture(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	return p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY);
}

bool RenderRaytracing::sky_after_trace_wanted() {
	static const int env_override = []() {
		const String value = OS::get_singleton()->get_environment("RT_SKY_AFTER_TRACE");
		return value.is_empty() ? -1 : (value.to_int() != 0 ? 1 : 0);
	}();
	if (env_override >= 0) {
		return env_override == 1;
	}
	return GLOBAL_GET_CACHED(bool, "rendering/pathtracing/sky_after_trace");
}

void RenderRaytracing::rt_ensure_sky_weight_texture(RenderSceneBuffersRD *p_render_buffers, bool p_used) {
	ERR_FAIL_NULL(p_render_buffers);
	// Made on first use; it goes with the render buffers (a resize or the viewport's end).
	if (p_used && !p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_WEIGHT)) {
		p_render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_WEIGHT, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT, RD::TEXTURE_SAMPLES_1);
		RD::TextureView view;
		view.swizzle_r = RD::TEXTURE_SWIZZLE_A;
		p_render_buffers->create_texture_view(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_WEIGHT, RB_TEX_RT_SKY_MASK_SOURCE, view);
		p_render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_MASK, RD::DATA_FORMAT_D16_UNORM, RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, RD::TEXTURE_SAMPLES_1);
	}
}

bool RenderRaytracing::orca_wanted(uint32_t p_rt_flags) {
	const uint32_t excluded = SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED | SceneShaderRaytracing::RT_FLAG_DEPTH_COMPOSITE_ENABLED;
	return (p_rt_flags & excluded) == 0 && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/radiance_cache_per_frame");
}

bool RenderRaytracing::path_core_wanted(uint32_t p_rt_flags) {
	const uint32_t excluded = SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED | SceneShaderRaytracing::RT_FLAG_HYBRID_GI | SceneShaderRaytracing::RT_FLAG_IR_PASSES;
	const int path_core = GLOBAL_GET_CACHED(int, "rendering/pathtracing/path_core");
	return (p_rt_flags & excluded) == 0 && !orca_wanted(p_rt_flags) && (path_core == 1 || path_core == 2);
}

uint32_t RenderRaytracing::path_pool_paths() {
	static const uint32_t paths = [] {
		const int64_t value = OS::get_singleton()->get_environment("BERLENGA_PT_PATH_POOL").strip_edges().to_int();
		return value > 0 ? uint32_t(MIN(value, int64_t(1) << 26)) : RT_PATH_POOL_PATHS;
	}();
	return paths;
}

bool RenderRaytracing::path_wavefront_wanted(uint32_t p_rt_flags) {
	const uint32_t excluded = SceneShaderRaytracing::RT_FLAG_RAY_QUERY_SHADOWS_ENABLED | SceneShaderRaytracing::RT_FLAG_DEBUG_VIS_ENABLED | SceneShaderRaytracing::RT_FLAG_TIMING_ENABLED;
	return path_core_wanted(p_rt_flags) && (p_rt_flags & excluded) == 0 && GLOBAL_GET_CACHED(int, "rendering/pathtracing/path_core") == 2 &&
			GLOBAL_GET_CACHED(bool, "rendering/pathtracing/shadow_single_site") && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/shadow_resolve_at_end");
}

void RenderRaytracing::path_wavefront_sort_and_shade(RTViewportState *p_state, uint32_t p_wf_flags, const uint32_t *p_band, uint32_t p_band_size, uint32_t p_paths) {
	ERR_FAIL_NULL(p_state);
	ERR_FAIL_COND(!path_sort_shader.pipeline.is_valid() || !p_state->path_wf_args_buffer.is_valid() || shader == nullptr);
	RD *rd = RD::get_singleton();
	const uint32_t slots = shader->get_wavefront_kernel_slots(p_wf_flags);
	const uint32_t keys = MIN(slots * 2, RT_PATH_WAVEFRONT_KEYS);
	const uint32_t width = p_band[6] & 0xffffu;
	// rt_wf_base(): after the planes of the pool's paths (p_band's word 7).
	const uint32_t hdr = p_band[7] * RT_PATH_WAVEFRONT_PLANE_WORDS;
	// The counts start at zero; the scan writes the rest of the header.
	rd->buffer_clear(p_state->path_queue_buffer, hdr * sizeof(uint32_t), keys * sizeof(uint32_t));

	// The sort: count, scan, scatter, each a list of its own so each waits for the last.
	{
		Vector<RD::Uniform> uniforms;
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, p_state->path_queue_buffer));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, p_state->path_wf_args_buffer));
		RID sort_set = rd->uniform_set_create(uniforms, path_sort_shader.version_shader, 0, /*p_linear_pool=*/true);
		ERR_FAIL_COND(!sort_set.is_valid());
		for (uint32_t mode = 0; mode < 3; mode++) {
			const uint32_t push[8] = { hdr, p_band[7], width, p_band[0], p_paths, 0u, keys, mode };
			RD::ComputeListID list = rd->compute_list_begin();
			rd->compute_list_bind_compute_pipeline(list, path_sort_shader.pipeline);
			rd->compute_list_bind_uniform_set(list, sort_set, 0);
			rd->compute_list_set_push_constant(list, push, sizeof(push));
			rd->compute_list_dispatch(list, mode == 1 ? 1u : (p_paths + 255) / 256, 1, 1);
			rd->compute_list_end();
		}
		rd->free_rid(sort_set);
	}

	// The shade kernels, one indirect dispatch a key (as many threads as hits it sorted). Their sets: this frame's set-0
	// uniforms, as the trace's, made for each kernel's shader; the bindless textures' set kept for each shader.
	HashMap<RID, RID> bindless_sets;
	LocalVector<RID> scene_sets;
	RD::ComputeListID list = rd->compute_list_begin();
	for (uint32_t slot = 0; slot < slots; slot++) {
		const RID kernel_shader = shader->get_wavefront_kernel_shader(p_wf_flags, slot);
		if (!kernel_shader.is_valid()) {
			continue;
		}
		RID scene_set = rd->uniform_set_create(p_state->scene_uniforms, kernel_shader, 0, /*p_linear_pool=*/true);
		if (!scene_set.is_valid()) {
			continue;
		}
		scene_sets.push_back(scene_set);
		RID bindless_set;
		if (const RID *kept = path_wf_bindless_sets.getptr(kernel_shader); kept && rd->uniform_set_is_valid(*kept)) {
			bindless_set = *kept;
		} else if (bindless_block && bindless_block->is_initialized()) {
			bindless_set = bindless_block->create_uniform_set(kernel_shader, 1);
		}
		bindless_sets.insert(kernel_shader, bindless_set);
		for (uint32_t bounce_group = 0; bounce_group < 2; bounce_group++) {
			const uint32_t key = slot * 2 + bounce_group;
			const RID pipeline = shader->get_wavefront_kernel(p_wf_flags, key);
			if (!pipeline.is_valid() || key >= keys) {
				continue;
			}
			rd->compute_list_bind_compute_pipeline(list, pipeline);
			rd->compute_list_bind_uniform_set(list, scene_set, 0);
			if (bindless_set.is_valid()) {
				rd->compute_list_bind_uniform_set(list, bindless_set, 1);
			}
			rd->compute_list_set_push_constant(list, p_band, p_band_size);
			rd->compute_list_dispatch_indirect(list, p_state->path_wf_args_buffer, key * 3 * sizeof(uint32_t));
		}
	}
	rd->compute_list_end();
	for (const RID &rid : scene_sets) {
		rd->free_rid(rid);
	}
	// The sets of shaders no longer in use (kernels rebuilt for a new pipeline) go.
	for (const KeyValue<RID, RID> &kv : path_wf_bindless_sets) {
		if (!bindless_sets.has(kv.key) && rd->uniform_set_is_valid(kv.value)) {
			rd->free_rid(kv.value);
		}
	}
	path_wf_bindless_sets = bindless_sets;
}

bool RenderRaytracing::sky_after_trace_mask_wanted() {
	static const int env_override = []() {
		const String value = OS::get_singleton()->get_environment("RT_SKY_MASK");
		return value.is_empty() ? -1 : (value.to_int() != 0 ? 1 : 0);
	}();
	if (env_override >= 0) {
		return env_override == 1;
	}
	return GLOBAL_GET_CACHED(bool, "rendering/pathtracing/sky_after_trace_mask");
}

bool RenderRaytracing::sky_band_beside_trace_wanted() {
	static const int env_override = []() {
		const String value = OS::get_singleton()->get_environment("RT_SKY_BAND_BESIDE_TRACE");
		return value.is_empty() ? -1 : (value.to_int() != 0 ? 1 : 0);
	}();
	if (env_override >= 0) {
		return env_override == 1;
	}
	return GLOBAL_GET_CACHED(bool, "rendering/pathtracing/sky_band_beside_trace");
}

RID RenderRaytracing::rt_get_sky_mask_source(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	return p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_MASK_SOURCE) ? p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_MASK_SOURCE) : RID();
}

RID RenderRaytracing::rt_get_sky_mask_framebuffer(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	if (!p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_MASK)) {
		return RID();
	}
	return FramebufferCacheRD::get_singleton()->get_cache_multiview(1, p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_MASK));
}

RID RenderRaytracing::rt_get_sky_masked_framebuffer(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	if (!rt_has_sky_texture(p_render_buffers) || !p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_MASK)) {
		return RID();
	}
	return FramebufferCacheRD::get_singleton()->get_cache_multiview(1, rt_get_sky_texture(p_render_buffers), p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_MASK));
}

void RenderRaytracing::sky_after_trace_composite(RenderSceneBuffersRD *p_render_buffers) {
	ERR_FAIL_NULL(p_render_buffers);
	if (!sky_composite_shader.pipeline.is_valid() || !rt_has_texture(p_render_buffers) || !rt_has_sky_texture(p_render_buffers) ||
			!p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_WEIGHT)) {
		return;
	}
	RD *rd = RD::get_singleton();
	const Size2i size = p_render_buffers->get_render_size(); // dynamic resolution: the part traced this frame

	thread_local LocalVector<RD::Uniform> uniforms;
	uniforms.clear();
	RD::Uniform u;
	u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
	u.binding = 0;
	u.append_id(rt_get_texture(p_render_buffers));
	uniforms.push_back(u);
	u = RD::Uniform();
	u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
	u.binding = 1;
	u.append_id(p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_WEIGHT));
	uniforms.push_back(u);
	u = RD::Uniform();
	u.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
	u.binding = 2;
	u.append_id(RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
	u.append_id(rt_get_sky_texture(p_render_buffers));
	uniforms.push_back(u);
	RID set = UniformSetCacheRD::get_singleton()->get_cache_vec(sky_composite_shader.version_shader, 0, uniforms);

	struct {
		int32_t size[2];
		uint32_t pad[2];
	} push = { { size.x, size.y }, { 0, 0 } };

	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, sky_composite_shader.pipeline);
	rd->compute_list_bind_uniform_set(list, set, 0);
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch_threads(list, size.x, size.y, 1);
	rd->compute_list_end();
}

void RenderRaytracing::dlss_rr_flatten_albedo_guide(RenderSceneBuffersRD *p_render_buffers, const Projection &p_projection) {
	ERR_FAIL_NULL(p_render_buffers);
	const float strength = CLAMP(GLOBAL_GET_CACHED(float, "rendering/pathtracing/rr_albedo_guide_flatten"), 0.0f, 1.0f);
	if (strength <= 0.0f || !guide_flatten_shader.pipeline.is_valid() || !dlss_rr_has_buffers(p_render_buffers) ||
			!rt_has_depth_texture(p_render_buffers) || p_render_buffers->get_view_count() != 1) {
		return;
	}
	RD *rd = RD::get_singleton();
	const Size2i size = p_render_buffers->get_internal_size();

	thread_local LocalVector<RD::Uniform> uniforms;
	uniforms.clear();
	RD::Uniform u;
	u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
	u.binding = 0;
	u.append_id(dlss_rr_get_diffuse_albedo(p_render_buffers));
	uniforms.push_back(u);
	u = RD::Uniform();
	u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
	u.binding = 1;
	u.append_id(rt_get_depth_texture(p_render_buffers));
	uniforms.push_back(u);
	RID set = UniformSetCacheRD::get_singleton()->get_cache_vec(guide_flatten_shader.version_shader, 0, uniforms);

	// A pixel's world footprint at view distance d: d x 2 tan(fovy / 2) / height for a perspective camera
	// (columns[1][1] = 1 / tan(fovy / 2)), a constant 2 / (columns[1][1] x height) for an orthogonal one.
	const bool orthogonal = p_projection.columns[3][3] != 0.0;
	const float footprint = 2.0f / (float(Math::abs(p_projection.columns[1][1])) * float(MAX(size.y, 1)));
	struct {
		float inv_projection[16];
		int32_t size[2];
		float strength;
		float pixel_angle;
		float pixel_width;
		float pad[3];
	} push;
	static_assert(sizeof(push) == 96);
	RendererRD::MaterialStorage::store_camera(p_projection.inverse(), push.inv_projection);
	push.size[0] = size.x;
	push.size[1] = size.y;
	push.strength = strength;
	push.pixel_angle = orthogonal ? 0.0f : footprint;
	push.pixel_width = orthogonal ? footprint : 0.0f;
	push.pad[0] = push.pad[1] = push.pad[2] = 0.0f;

	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, guide_flatten_shader.pipeline);
	rd->compute_list_bind_uniform_set(list, set, 0);
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch_threads(list, size.x, size.y, 1);
	rd->compute_list_end();
}

RID RenderRaytracing::rt_get_sky_framebuffer(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	if (!p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY)) {
		return RID();
	}
	RID texture = p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY);
	return FramebufferCacheRD::get_singleton()->get_cache_multiview(p_render_buffers->get_view_count(), texture);
}

void RenderRaytracing::dlss_rr_ensure_buffers(RenderSceneBuffersRD *p_render_buffers) {
	ERR_FAIL_NULL(p_render_buffers);

	if (p_render_buffers->has_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_DIFFUSE_ALBEDO)) {
		return;
	}

	uint32_t usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT |
			RD::TEXTURE_USAGE_SAMPLING_BIT |
			RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;

	// Diffuse Albedo: linear RGB surface color for non-metals (RGBA16F; DLSS-RR expects
	// linear albedo, and float precision avoids 8-bit dark-value banding without gamma packing).
	p_render_buffers->create_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_DIFFUSE_ALBEDO, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1);
	// Specular Albedo: RGB specular reflection color (RGBA16F; needs the accuracy, fixes banding artifacts).
	p_render_buffers->create_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_SPECULAR_ALBEDO, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1);
	// Normal + Roughness: World space normals (RGB) + roughness (A).
	p_render_buffers->create_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_NORMAL_ROUGHNESS, RD::DATA_FORMAT_R8G8B8A8_SNORM, usage_bits, RD::TEXTURE_SAMPLES_1);
	// Specular Motion Vectors: same RG16F UV-delta convention as the main velocity buffer.
	p_render_buffers->create_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_SPECULAR_MOTION_VECTORS, RD::DATA_FORMAT_R16G16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1);
}

void RenderRaytracing::dlss_rr_free_buffers(RenderSceneBuffersRD *p_render_buffers) {
	ERR_FAIL_NULL(p_render_buffers);
	p_render_buffers->clear_context(RB_SCOPE_DLSS_RR);
}

bool RenderRaytracing::dlss_rr_has_buffers(RenderSceneBuffersRD *p_render_buffers) const {
	return p_render_buffers && p_render_buffers->has_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_DIFFUSE_ALBEDO);
}

RID RenderRaytracing::dlss_rr_get_diffuse_albedo(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	return p_render_buffers->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_DIFFUSE_ALBEDO);
}

RID RenderRaytracing::dlss_rr_get_specular_albedo(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	return p_render_buffers->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_SPECULAR_ALBEDO);
}

RID RenderRaytracing::dlss_rr_get_normal_roughness(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	return p_render_buffers->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_NORMAL_ROUGHNESS);
}

RID RenderRaytracing::dlss_rr_get_specular_motion_vectors(RenderSceneBuffersRD *p_render_buffers) const {
	ERR_FAIL_NULL_V(p_render_buffers, RID());
	return p_render_buffers->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_DLSS_RR_SPECULAR_MOTION_VECTORS);
}

// ---------------------------------------------------------------------------
// Material UBO sub-allocation pool
//
// Single device-address storage buffer of MAT_UBO_POOL_TOTAL_BYTES, divided
// into MAT_UBO_POOL_CAPACITY fixed-size slots. Allocate/release just bump a
// next-slot counter and a free-list. Per-material UBO writes are
// buffer_update at slot offset, no allocation. mat.uniform_address is
// pool_bda + slot * slot_size, so the closest-hit shader's
// CustomMaterialUniforms(addr) cast lands on the correct slot.
// ---------------------------------------------------------------------------

namespace {
constexpr uint32_t MAT_UBO_POOL_SLOT_SIZE = 512;
constexpr uint32_t MAT_UBO_POOL_CAPACITY = 100000;
constexpr uint64_t MAT_UBO_POOL_TOTAL_BYTES = uint64_t(MAT_UBO_POOL_SLOT_SIZE) * MAT_UBO_POOL_CAPACITY;
} // namespace

// BERLENGA_RT_SKIP_HIT_GROUPS (environment), for hunting a device loss down to one custom material's hit group:
// "all" draws every custom material with the standard hit group; a comma list of shader ids (the 16 hex digits
// the "RT hit group" lines print, stable from launch to launch; a prefix will do) skips only those. Read once. Each custom material's slot, uniform size
// and first shader line are printed the first time it is seen, with or without the variable.
bool RenderRaytracing::_debug_skip_custom_hit_group(RID p_material) {
	static Mutex mutex;
	MutexLock lock(mutex);
	static int mode = -1; // 0 off, 1 all, 2 list
	static Vector<String> skip_ids;
	if (mode < 0) {
		const String v = OS::get_singleton()->get_environment("BERLENGA_RT_SKIP_HIT_GROUPS").strip_edges();
		mode = v.is_empty() ? 0 : (v == "all" ? 1 : 2);
		if (mode == 2) {
			for (const String &n : v.split(",", false)) {
				if (!n.strip_edges().is_empty()) {
					skip_ids.push_back(n.strip_edges().to_lower());
				}
			}
		}
		if (mode != 0) {
			WARN_PRINT(vformat("BERLENGA_RT_SKIP_HIT_GROUPS=%s: those custom materials use the standard hit group.", v));
		}
	}
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	const uint32_t slot = SceneShaderRaytracing::get_singleton()->register_custom_shader(material_storage->material_get_shader_id(p_material), p_material);
	const String id = String::num_uint64(material_storage->material_get_shader_code_rt_hash(p_material), 16).lpad(16, "0");
	static HashSet<String> printed;
	if (!printed.has(id)) {
		printed.insert(id);
		const SceneShaderRaytracing::CustomShaderEntry *cse = SceneShaderRaytracing::get_singleton()->get_custom_shader_entry(slot);
		String first;
		for (const String &line : material_storage->material_get_shader_code_rt(p_material).split("\n", false)) {
			const String l = line.strip_edges();
			if (!l.is_empty() && !l.begins_with("shader_type") && !l.begins_with("render_mode")) {
				first = l.substr(0, 100);
				break;
			}
		}
		print_line(vformat("RT hit group %s (slot %d): uniforms %d B, %s", id, slot, cse ? cse->uniform_total_size : 0, first));
	}
	if (mode == 2) {
		for (const String &s : skip_ids) {
			if (id.begins_with(s)) {
				return true;
			}
		}
	}
	return mode == 1;
}

void RenderRaytracing::mat_ubo_pool_ensure_initialized() {
	if (mat_ubo_pool_buffer.is_valid()) {
		return;
	}
	Vector<uint8_t> init;
	init.resize(MAT_UBO_POOL_TOTAL_BYTES);
	memset(init.ptrw(), 0, MAT_UBO_POOL_TOTAL_BYTES);
	mat_ubo_pool_buffer = RD::get_singleton()->storage_buffer_create(
			MAT_UBO_POOL_TOTAL_BYTES, init, 0,
			RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	if (mat_ubo_pool_buffer.is_valid()) {
		RD::get_singleton()->set_resource_name(mat_ubo_pool_buffer, "RT Material UBO Pool");
		mat_ubo_pool_bda = RD::get_singleton()->buffer_get_device_address(mat_ubo_pool_buffer);
	}
}

uint32_t RenderRaytracing::mat_ubo_pool_allocate() {
	mat_ubo_pool_ensure_initialized();
	if (!mat_ubo_pool_buffer.is_valid()) {
		return UINT32_MAX;
	}
	if (mat_ubo_pool_free_count > 0) {
		--mat_ubo_pool_free_count;
		return mat_ubo_pool_free_slots[mat_ubo_pool_free_count];
	}
	if (mat_ubo_pool_next_slot >= MAT_UBO_POOL_CAPACITY) {
		ERR_PRINT_ONCE("RT Material UBO Pool exhausted; falling back to dedicated buffer.");
		return UINT32_MAX;
	}
	return mat_ubo_pool_next_slot++;
}

void RenderRaytracing::mat_ubo_pool_release(uint32_t p_slot) {
	if (p_slot >= MAT_UBO_POOL_CAPACITY) {
		return;
	}
	if (mat_ubo_pool_free_count < mat_ubo_pool_free_slots.size()) {
		mat_ubo_pool_free_slots[mat_ubo_pool_free_count] = p_slot;
	} else {
		mat_ubo_pool_free_slots.push_back(p_slot);
	}
	++mat_ubo_pool_free_count;
}

void RenderRaytracing::_mat_free_dedicated_buffer(RTMaterialData *p_mat_data) {
	_free_rid_if_valid(p_mat_data->uniform_buffer);
	for (RTMaterialData::SpareUniformBuffer &spare : p_mat_data->spare_uniform_buffers) {
		_free_rid_if_valid(spare.buffer);
	}
	p_mat_data->spare_uniform_buffers.clear();
	p_mat_data->uniform_buffer_size = 0;
}

void RenderRaytracing::mat_ubo_pool_update(uint32_t p_slot, const void *p_data, uint32_t p_size) {
	if (!mat_ubo_pool_buffer.is_valid() || p_slot >= MAT_UBO_POOL_CAPACITY) {
		return;
	}
	uint32_t size = MIN(p_size, MAT_UBO_POOL_SLOT_SIZE);
	RD::get_singleton()->buffer_update(mat_ubo_pool_buffer, uint64_t(p_slot) * MAT_UBO_POOL_SLOT_SIZE, size, p_data);
}

uint64_t RenderRaytracing::mat_ubo_pool_get_address(uint32_t p_slot) const {
	return mat_ubo_pool_bda + uint64_t(p_slot) * MAT_UBO_POOL_SLOT_SIZE;
}

// ---------------------------------------------------------------------------
// Cache management
// ---------------------------------------------------------------------------

void RenderRaytracing::cleanup_caches() {
	// Every BLAS goes below, so persistent slots start over.
	for (KeyValue<RTViewportStateKey, RTViewportState *> &kv : viewport_states) {
		if (kv.value->persistent) {
			kv.value->persistent->reset();
		}
	}
	for (uint32_t i = 0; i < surface_chunks.size(); i++) {
		if (surface_chunks[i]) {
			for (uint32_t j = 0; j < RT_CACHE_CHUNK_SIZE; j++) {
				RTCacheEntry *entry = &surface_chunks[i][j];
				if (entry->ptr) {
					_free_blas_resources(blas_transform_pool, entry->ptr->blas, &entry->ptr->blas_transform, 1);
					memdelete(entry->ptr);
					entry->ptr = nullptr;
				}
			}
			memdelete_arr(surface_chunks[i]);
		}
	}
	surface_chunks.clear();
	captured_surface_keys.clear();

	for (KeyValue<uint64_t, RTCacheEntry> &kv : surface_lod_cache) {
		if (kv.value.ptr) {
			_free_blas_resources(blas_transform_pool, kv.value.ptr->blas, &kv.value.ptr->blas_transform, 1);
			memdelete(kv.value.ptr);
		}
	}
	surface_lod_cache.clear();
	for (KeyValue<uint64_t, RTBoneGroupSet> &kv : bone_group_sets) {
		_free_bone_group_set(kv.value);
	}
	bone_group_sets.clear();
	for (KeyValue<uint64_t, RTDagLevelEntry> &kv : dag_level_cache) {
		_free_dag_level(kv.value);
	}
	dag_level_cache.clear();
	dag_levels.clear();

	_wait_cage_builds();
	for (KeyValue<uint32_t, RTCageSurface *> &kv : cage_surfaces) {
		_free_cage_surface(*kv.value);
		memdelete(kv.value);
	}
	cage_surfaces.clear();
	cage_requests.clear();
	cage_version++;
	mesh_change_epoch++;

	for (KeyValue<RTMeshGroupKey, RTMeshGroupEntry> &kv : mesh_groups) {
		_free_blas_resources(blas_transform_pool, kv.value.blas, kv.value.transforms.ptr(), kv.value.transforms.size());
	}
	mesh_groups.clear();

	// Free all cached deformed surface data, including every vertex capture.
	for (const RID &handle : deformed_pool.get_owned_list()) {
		_free_deformed_entry(handle);
	}
	shared_capture_entries.clear();
	shared_captured_mm_entries.clear();
	for (KeyValue<RTViewportStateKey, RTViewportState *> &kv : viewport_states) {
		kv.value->capture_entries.clear();
		kv.value->captured_mm_entries.clear();
		// Plans name material cache slots, which are freed below.
		kv.value->plan_lookup.clear();
	}
	_free_rid_if_valid(capture_arena);
	_free_rid_if_valid(capture_params_buffer);
	_free_rid_if_valid(capture_records_buffer);
	capture_records_capacity = 0;
	capture_arena_capacity = 0;
	capture_arena_used = 0;
	capture_arena_window_peak = 0;
	capture_params_capacity = 0;
	capture_params.reset();
	_clear_capture_bindings();
	capture_candidates.reset();

	for (KeyValue<uint64_t, PlaneAggregates> &kv : plane_aggregate_cache) {
		_free_plane_aggregates(kv.value);
	}
	plane_aggregate_cache.clear();

	_drop_plant_blas(false);
	// Free all merged MultiMesh BLAS data.
	{
		LocalVector<RID> live = merged_mm_pool.get_owned_list();
		for (const RID &handle : live) {
			_free_merged_mm_entry(handle);
		}
	}
	mm_handles.clear();
	particle_mm_entries.clear();

	// Free all cached material data
	for (uint32_t i = 0; i < material_chunks.size(); i++) {
		if (material_chunks[i]) {
			for (uint32_t j = 0; j < RT_CACHE_CHUNK_SIZE; j++) {
				RTMaterialCacheEntry *entry = &material_chunks[i][j];
				if (entry->ptr) {
					_mat_free_dedicated_buffer(entry->ptr);
					if (entry->ptr->uniform_pool_slot != UINT32_MAX) {
						mat_ubo_pool_release(entry->ptr->uniform_pool_slot);
					}
					memdelete(entry->ptr);
					entry->ptr = nullptr;
				}
			}
			memdelete_arr(material_chunks[i]);
		}
	}
	material_chunks.clear();
	material_table.reset();
	custom_material_slots.reset();
	custom_material_slots_prev.reset();
	shadow_callable_slots.clear();
	shadow_callable_clear_frames = 0;

	_free_decal_box_blas();
	decal_cache.reset();
	dynamic_geometry_debug.clear();
	decal_infos.reset();
	decal_candidates.reset();
	decal_sort_scratch.reset();
	decal_data.reset();
	decal_instances.reset();
	tlas_instance_scratch.reset();
	tlas_transparent_instance_scratch.reset();
	blas_transform_pool.clear();

	// Reset counters
	material_free_slots.clear();
	next_material_slot = 0;
	vram_used = 0;
	cache_hits = 0;
	cache_misses = 0;
}

// ---------------------------------------------------------------------------
// RID helpers
// ---------------------------------------------------------------------------

uint32_t RenderRaytracing::get_rid_index(RID p_rid) {
	return static_cast<uint32_t>(p_rid.get_id() & 0xFFFFFFFFULL);
}

uint32_t RenderRaytracing::get_rid_version(RID p_rid) {
	return static_cast<uint32_t>(p_rid.get_id() >> 32);
}

RTCacheEntry *RenderRaytracing::get_surface_cache_entry(uint32_t p_index) {
	uint32_t chunk_idx = p_index >> RT_CACHE_CHUNK_SHIFT;
	uint32_t entry_idx = p_index & RT_CACHE_CHUNK_MASK;

	// Grow vector if needed, initializing new slots to nullptr
	while (chunk_idx >= surface_chunks.size()) {
		surface_chunks.push_back(nullptr);
	}

	if (!surface_chunks[chunk_idx]) {
		surface_chunks.set(chunk_idx, memnew_arr(RTCacheEntry, RT_CACHE_CHUNK_SIZE));
		for (uint32_t i = 0; i < RT_CACHE_CHUNK_SIZE; i++) {
			surface_chunks[chunk_idx][i] = RTCacheEntry();
		}
	}

	return &surface_chunks[chunk_idx][entry_idx];
}

// The entry at p_index, or nullptr when its chunk was never made.
RTCacheEntry *RenderRaytracing::_find_surface_cache_entry(uint32_t p_index) const {
	const uint32_t chunk_idx = p_index >> RT_CACHE_CHUNK_SHIFT;
	return chunk_idx < surface_chunks.size() && surface_chunks[chunk_idx] ? &surface_chunks[chunk_idx][p_index & RT_CACHE_CHUNK_MASK] : nullptr;
}

RTMaterialCacheEntry *RenderRaytracing::get_material_cache_entry(uint32_t p_index) {
	uint32_t chunk_idx = p_index >> RT_CACHE_CHUNK_SHIFT;
	uint32_t entry_idx = p_index & RT_CACHE_CHUNK_MASK;

	// Grow vector if needed, initializing new slots to nullptr
	while (chunk_idx >= material_chunks.size()) {
		material_chunks.push_back(nullptr);
	}

	if (!material_chunks[chunk_idx]) {
		material_chunks.set(chunk_idx, memnew_arr(RTMaterialCacheEntry, RT_CACHE_CHUNK_SIZE));
		for (uint32_t i = 0; i < RT_CACHE_CHUNK_SIZE; i++) {
			material_chunks[chunk_idx][i] = RTMaterialCacheEntry();
		}
	}

	return &material_chunks[chunk_idx][entry_idx];
}

uint32_t RenderRaytracing::allocate_material_slot() {
	if (!material_free_slots.is_empty()) {
		uint32_t slot = material_free_slots[material_free_slots.size() - 1];
		material_free_slots.resize(material_free_slots.size() - 1);
		return slot;
	}
	return next_material_slot++;
}

// ---------------------------------------------------------------------------
// Slot-pool access helpers
// ---------------------------------------------------------------------------

RTDeformedCacheEntry *RenderRaytracing::_access_deformed_slot(RID &r_handle) {
	RTDeformedCacheEntry *entry = deformed_pool.get_or_null(r_handle);
	if (!entry) {
		// Stale or never-allocated handle -> fresh slot. RID_Owner default-
		// constructs the entry, so all members start at their cleared values.
		r_handle = deformed_pool.make_rid();
		entry = deformed_pool.get_or_null(r_handle);
	}
	return entry;
}

// Like _access_deformed_slot, but leaves the entry unmarked for this frame (process_deformed_surface marks it once
// it's traced). An expired entry is reset in place so prepare_frame can't evict it before it's traced.
RTDeformedCacheEntry *RenderRaytracing::_access_capture_entry(RID &r_handle) {
	RTDeformedCacheEntry *entry = deformed_pool.get_or_null(r_handle);
	if (!entry) {
		r_handle = deformed_pool.make_rid();
		return deformed_pool.get_or_null(r_handle);
	}
	if (_rt_deformed_entry_expired(*entry, RSG::rasterizer->get_frame_number())) {
		_reset_deformed_entry(*entry);
	}
	return entry;
}

void RenderRaytracing::_free_deformed_entry(RID p_handle) {
	RTDeformedCacheEntry *entry = deformed_pool.get_or_null(p_handle);
	if (!entry) {
		return;
	}
	_release_deformed_entry(*entry);
	deformed_pool.free(p_handle);
}

RTMergedMMEntry *RenderRaytracing::_access_merged_mm_slot(RID &r_handle) {
	RTMergedMMEntry *entry = merged_mm_pool.get_or_null(r_handle);
	if (!entry) {
		r_handle = merged_mm_pool.make_rid();
		entry = merged_mm_pool.get_or_null(r_handle);
	}
	return entry;
}

// _access_capture_entry for MultiMesh and particle captures; build_tlas marks the entry once it's traced.
RTMergedMMEntry *RenderRaytracing::_access_captured_mm_entry(RID &r_handle) {
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	RTMergedMMEntry *entry = merged_mm_pool.get_or_null(r_handle);
	if (!entry) {
		r_handle = merged_mm_pool.make_rid();
		entry = merged_mm_pool.get_or_null(r_handle);
		ERR_FAIL_NULL_V(entry, nullptr);
	} else if (_rt_merged_mm_entry_expired(*entry, frame)) {
		_reset_merged_mm_entry(*entry);
	}
	if (entry->bound_frame != frame) {
		if (entry->bound_frame == UINT32_MAX || entry->bound_frame + 1 != frame) {
			entry->bound_since = frame;
		}
		entry->bound_frame = frame;
	}
	return entry;
}

// Frees an idle merged entry for a memory budget. One a view bound this frame keeps its slot, emptied, since the
// trace still looks its capture up by the handle.
void RenderRaytracing::_evict_merged_mm_entry(RID p_handle, uint32_t p_frame) {
	RTMergedMMEntry *entry = merged_mm_pool.get_or_null(p_handle);
	if (!entry || entry->bound_frame != p_frame) {
		_free_merged_mm_entry(p_handle);
		return;
	}
	const uint64_t source_id = entry->source_id;
	const uint32_t bound_since = entry->bound_since;
	_reset_merged_mm_entry(*entry);
	entry->source_id = source_id;
	entry->bound_frame = p_frame;
	entry->bound_since = bound_since;
}

void RenderRaytracing::_free_merged_mm_entry(RID p_handle) {
	RTMergedMMEntry *entry = merged_mm_pool.get_or_null(p_handle);
	if (!entry) {
		return;
	}
	_release_merged_mm_entry(*entry);
	merged_mm_pool.free(p_handle);
}

void RenderRaytracing::_free_capture_entry_map(HashMap<RTMMSurfaceKey, RID> &r_map, bool p_merged) {
	for (const KeyValue<RTMMSurfaceKey, RID> &kv : r_map) {
		if (p_merged) {
			_free_merged_mm_entry(kv.value);
		} else {
			_free_deformed_entry(kv.value);
		}
	}
	r_map.clear();
}

RID &RenderRaytracing::_shared_merged_mm_handle(const RTInstanceSource &p_source, uint32_t p_surface_key) {
	if (p_source.particles) {
		return particle_mm_entries[RTMMSurfaceKey{ p_source.base.get_id(), 0, p_surface_key }];
	}
	// Dense side table keyed by RID local index; the validator detects a local index recycled for another MultiMesh.
	const uint32_t li = p_source.base.get_local_index();
	const uint32_t mm_validator = static_cast<uint32_t>(p_source.base.get_id() >> 32);
	if (li >= mm_handles.size()) {
		mm_handles.resize(li + 1);
	}
	MMSurfaceHandles &mm_entry = mm_handles[li];
	if (mm_entry.mm_validator != mm_validator) {
		for (const RID &handle : mm_entry.per_surface) {
			_free_merged_mm_entry(handle);
		}
		mm_entry.per_surface.clear();
		mm_entry.mm_validator = mm_validator;
	}
	return mm_entry.surface_handle(p_surface_key);
}

void RenderRaytracing::_begin_dynamic_scheduler_frame() {
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (frame == dynamic_scheduler_frame) {
		return;
	}
	dynamic_scheduler_frame = frame;
	_apply_capture_bounds_readbacks();
	RTSchedulerBudgets budgets;
	budgets.max_operations = GLOBAL_GET_CACHED(uint32_t, "rendering/pathtracing/dynamic_blas_max_operations");
	budgets.build_triangles = GLOBAL_GET_CACHED(uint64_t, "rendering/pathtracing/dynamic_blas_build_triangle_budget");
	budgets.update_triangles = GLOBAL_GET_CACHED(uint64_t, "rendering/pathtracing/dynamic_blas_update_triangle_budget");
	budgets.rebuild_interval_frames = GLOBAL_GET_CACHED(uint32_t, "rendering/pathtracing/dynamic_rebuild_interval_frames");
	budgets.max_stale_frames = GLOBAL_GET_CACHED(uint32_t, "rendering/pathtracing/dynamic_max_stale_frames");
	if (RD::get_singleton()->acceleration_structure_is_dynamic_compaction_enabled()) {
		budgets.refit_area_ratio = MAX(GLOBAL_GET_CACHED(float, "rendering/pathtracing/dynamic_refit_area_ratio"), 1.0f);
	}
	// For timing: 0 rebuilds large rebuild-only items every frame, a large value only as often as the budget pays for.
	static const String lag_pixels = OS::get_singleton()->get_environment("BERLENGA_PT_REBUILD_LAG_PIXELS");
	if (!lag_pixels.is_empty()) {
		budgets.max_lag_pixels = lag_pixels.to_float();
	}
	dynamic_scheduler.set_budgets(budgets);
	cpu_visibility_estimator.set_offscreen_weight(GLOBAL_GET_CACHED(float, "rendering/pathtracing/dynamic_offscreen_size_weight"));
	dynamic_scheduler.begin_frame(frame);
}

// Fills dynamic_actions for dynamic_items and accounts for them in the RT_DYNAMIC_* counters.
void RenderRaytracing::_schedule_dynamic_items(const RenderDataRD *p_render_data, const RTViewportState *p_state) {
	dynamic_actions.clear();
	if (dynamic_items.is_empty()) {
		return;
	}
	_begin_dynamic_scheduler_frame();
	const RTSchedulerStats stats_before = dynamic_scheduler.get_stats();
	RTSchedulerFrameContext frame_context;
	frame_context.frame = dynamic_scheduler_frame;
	frame_context.viewport_id = uint32_t(uintptr_t(p_state));
	if (p_render_data->scene_data) {
		frame_context.camera = p_render_data->scene_data->cam_transform;
		frame_context.prev_camera = p_render_data->scene_data->prev_cam_transform;
		if (p_render_data->render_buffers.is_valid()) {
			frame_context.pixels_per_metre = 0.5f * p_render_data->render_buffers->get_target_size().y * Math::abs(p_render_data->scene_data->cam_projection.columns[1][1]);
		}
		frame_context.orthogonal = p_render_data->scene_data->cam_orthogonal;
		frame_context.delta = p_render_data->scene_data->time_step;
	}
	dynamic_scheduler.schedule(cpu_visibility_estimator, frame_context, dynamic_items, dynamic_actions);
	const RTSchedulerStats &stats = dynamic_scheduler.get_stats();
	// Not ready while geometry that needs a build is held: it traces old geometry or none. Items held only because they
	// are out of view, or because the budgets are spread over more moving geometry than one frame updates, are the
	// steady state the budgets are for (staleness bounded by dynamic_max_stale_frames), not a wait: flagging them kept
	// views with more motion than the budgets "not ready" for good. Unreal likewise updates dynamic ray tracing
	// geometry by recency of use and has no readiness wait on it (r.RayTracing.DynamicGeometryLastRenderTimeUpdateDistance).
	if (stats.unbuilt > stats_before.unbuilt) {
		_flag_not_ready(RSE::RENDERING_NOT_READY_RT_STALE_GEOMETRY);
	}
	if (stats.overdue > stats_before.overdue) {
		// The bound itself is missed: say so, at most every ten seconds.
		static uint64_t last_overdue_warning_usec = 0;
		const uint64_t now_usec = OS::get_singleton()->get_ticks_usec();
		if (last_overdue_warning_usec == 0 || now_usec - last_overdue_warning_usec > 10000000) {
			last_overdue_warning_usec = now_usec;
			WARN_PRINT(vformat("Path tracing: %d moving objects were held past rendering/pathtracing/dynamic_max_stale_frames (%d frames) this frame: the dynamic BLAS budgets (dynamic_blas_build_triangle_budget, dynamic_blas_update_triangle_budget, dynamic_blas_max_operations) cannot keep every moving object that fresh.", stats.overdue - stats_before.overdue, int(GLOBAL_GET_CACHED(uint32_t, "rendering/pathtracing/dynamic_max_stale_frames"))));
		}
	}
	if (p_render_data->render_info) {
		int *info = p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE];
		// Cluster-traced items count as updated: they are, every frame.
		info[RSE::VIEWPORT_RENDER_INFO_RT_DYNAMIC_UPDATED] += stats.get_updated() + stats.every_frame - stats_before.get_updated() - stats_before.every_frame;
		info[RSE::VIEWPORT_RENDER_INFO_RT_DYNAMIC_HELD] += stats.held - stats_before.held;
		info[RSE::VIEWPORT_RENDER_INFO_RT_DYNAMIC_BUDGET_LIMITED] += stats.budget_limited - stats_before.budget_limited;
	}
	static const bool refit_log = OS::get_singleton()->get_environment("BERLENGA_PT_REFIT_LOG").to_int() != 0;
	if (refit_log) {
		// Strand hair and the like: which were updated, to see that a still one is left alone.
		String updated;
		uint32_t known = 0;
		for (uint32_t i = 0; i < dynamic_items.size(); i++) {
			known += dynamic_items[i].travel >= 0.0 ? 1 : 0;
			if (dynamic_items[i].travel >= 0.0 && dynamic_actions[i] != RT_SCHEDULER_HOLD) {
				updated += vformat(" %s slot %d%s (%d triangles, travel %.4f m)", dynamic_actions[i] == RT_SCHEDULER_REBUILD ? "rebuilt" : "refit", dynamic_items[i].slot, dynamic_items[i].needs_build ? " anew" : "", dynamic_items[i].triangle_count, dynamic_items[i].travel);
			}
		}
		if (known > 0) {
			print_line(vformat("PT_REFIT frame %d: of %d with a known travel:%s", frame_context.frame, known, updated.is_empty() ? String(" none updated") : updated));
		}
	}
	if (refit_log && stats.measured_rebuilds > stats_before.measured_rebuilds) {
		print_line(vformat("PT_REFIT frame %d: %d BLASes rebuilt as their measured bounds grew past dynamic_refit_area_ratio", frame_context.frame, stats.measured_rebuilds - stats_before.measured_rebuilds));
	}
}

// Pool eviction and handle map pruning only bound memory (expired entries are reset or reused on access, freed
// handles reallocated), so each call checks a bounded slice and resumes there next frame: no frame scans everything.
static constexpr uint32_t RT_SWEEP_BUDGET = 64;

// Calls p_visit(handle, entry) for up to RT_SWEEP_BUDGET live entries of p_pool. p_visit may free the entry it gets.
template <typename T, typename F>
static void _rt_sweep_pool(RTPoolSweep &r_sweep, RID_Owner<T> &p_pool, const F &p_visit) {
	if (r_sweep.cursor >= r_sweep.pending.size()) {
		r_sweep.pending = p_pool.get_owned_list();
		r_sweep.cursor = 0;
	}
	const uint32_t end = MIN(r_sweep.cursor + RT_SWEEP_BUDGET, r_sweep.pending.size());
	for (; r_sweep.cursor < end; r_sweep.cursor++) {
		const RID handle = r_sweep.pending[r_sweep.cursor];
		T *entry = p_pool.get_or_null(handle);
		if (entry) {
			p_visit(handle, *entry);
		}
	}
}

// Drops up to RT_SWEEP_BUDGET checked map entries whose pooled entry was evicted or freed.
template <typename T>
static void _rt_prune_handle_map(HashMap<RTMMSurfaceKey, RID> &r_map, RTHandleMapCursor &r_cursor, const RID_Owner<T> &p_pool) {
	HashMap<RTMMSurfaceKey, RID>::Iterator it = r_cursor.valid ? r_map.find(r_cursor.key) : r_map.begin();
	if (!it) {
		it = r_map.begin();
	}
	for (uint32_t i = 0; i < RT_SWEEP_BUDGET && it; i++) {
		// Map nodes don't move on erase, so the next iterator stays valid.
		HashMap<RTMMSurfaceKey, RID>::Iterator next = it;
		++next;
		if (!p_pool.owns(it->value)) {
			r_map.remove(it);
		}
		it = next;
	}
	r_cursor.valid = bool(it);
	if (it) {
		r_cursor.key = it->key;
	}
}

// ---------------------------------------------------------------------------
// Per-frame preparation
// ---------------------------------------------------------------------------

// RT_MEM_STATS=N: every N frames, the merged MultiMesh entries (count, built, used in the last two frames, their
// buffers' bytes) and the surfaces left out waiting for a capture, so a memory curve tells first builds from a leak:
// first builds come with pending surfaces falling as entries grow; a leak grows entries without used ones growing.
void RenderRaytracing::_print_mem_stats(uint32_t p_frame) {
	static const int interval = OS::get_singleton()->get_environment("RT_MEM_STATS").to_int();
	if (interval <= 0) {
		return;
	}
	if (p_frame % uint32_t(interval) != 0) {
		mem_stats_pending_surfaces = 0;
		return;
	}
	RD *rd = RD::get_singleton();
	uint32_t count = 0, built = 0, used = 0, captured = 0;
	uint64_t bytes = 0, used_bytes = 0, tris = 0, used_tris = 0, captured_tris = 0, merged_blas_bytes = 0;
	// Single copies (captured, skinned, diced): their own buffers and BLASes.
	uint32_t singles = 0, singles_used = 0;
	uint64_t singles_bytes = 0, singles_blas_bytes = 0;
	for (const RID &rid : deformed_pool.get_owned_list()) {
		const RTDeformedCacheEntry *e = deformed_pool.get_or_null(rid);
		if (!e) {
			continue;
		}
		singles++;
		singles_used += e->last_used_frame + 2 >= p_frame ? 1 : 0;
		singles_bytes += uint64_t(e->owned_vb_full_capacity) + e->prev_pos_vb_capacity + uint64_t(e->owned_ib_index_count) * (e->owned_ib_format == RD::INDEX_BUFFER_FORMAT_UINT16 ? 2u : 4u);
		if (e->ptr) {
			singles_blas_bytes += rd->acceleration_structure_get_memory_size(e->ptr->blas);
		}
	}
	for (const RID &rid : merged_mm_pool.get_owned_list()) {
		const RTMergedMMEntry *e = merged_mm_pool.get_or_null(rid);
		if (!e) {
			continue;
		}
		count++;
		built += e->blas_built_once ? 1 : 0;
		captured += e->capture.stamp != 0 ? 1 : 0;
		// Own buffers only: the shared replicated indices are counted once below.
		const uint64_t b = uint64_t(e->vtx_capacity_bytes) + e->prev_pos_capacity_bytes;
		bytes += b;
		merged_blas_bytes += rd->acceleration_structure_get_memory_size(e->blas);
		// Triangles in the entry's BLAS: its copies of the source indices; unindexed entries count as if their whole
		// vertex block were float3 positions (an upper bound).
		const uint64_t t = e->index_count > 0 ? uint64_t(e->last_mm_count) * e->index_count / 3 : uint64_t(e->vtx_capacity_bytes) / 36;
		tris += t;
		captured_tris += e->capture.stamp != 0 ? t : 0;
		if (e->last_used_frame + 2 >= p_frame) {
			used++;
			used_bytes += b;
			used_tris += t;
		}
	}
	// Tetrahedral cages: what rested plants trace instead of captures (rested by tet_cages or by this budget when it is
	// exceeded), so the memory a cap moves out of captures shows up here.
	uint32_t cages = 0;
	uint64_t cage_blas_bytes = 0;
	for (const KeyValue<uint32_t, RTCageSurface *> &kv : cage_surfaces) {
		cages++;
		for (const RID &blas : kv.value->tet_blas) {
			cage_blas_bytes += blas.is_valid() ? rd->acceleration_structure_get_memory_size(blas) : 0;
		}
		cage_blas_bytes += kv.value->rigid_blas.is_valid() ? rd->acceleration_structure_get_memory_size(kv.value->rigid_blas) : 0;
	}
	for (const KeyValue<RTSharedIndicesKey, RTSharedReplicatedIndices *> &kv : rt_shared_indices) {
		bytes += uint64_t(kv.value->copies) * kv.key.index_count * 4;
	}
	const double mb = 1.0 / (1024.0 * 1024.0);
	print_line(vformat("RT_MEM_STATS frame=%d cages=%d cage_blas_mb=%.1f", p_frame, cages, cage_blas_bytes * mb));
	{
		// Grass rest variants: tiles with records, those tracing on their variants, their copies and live copies.
		uint32_t rest_ready = 0;
		uint64_t rest_copies = 0;
		uint64_t rest_live = 0;
		uint64_t rest_bytes = 0;
		uint32_t patches = 0;
		uint64_t patch_vertex_bytes = 0;
		uint64_t patch_blas_bytes = 0;
		for (const KeyValue<const void *, RestTile> &E : rest_tiles) {
			rest_bytes += uint64_t(E.value.capacity + E.value.next_capacity) * 68u;
			patch_vertex_bytes += uint64_t(E.value.patch_vertex_capacity) * 12u;
			if (E.value.patch_blas.is_valid()) {
				patches++;
				patch_blas_bytes += rd->acceleration_structure_get_memory_size(E.value.patch_blas);
			}
			if (E.value.ready) {
				rest_ready++;
				rest_copies += E.value.copies;
				rest_live += E.value.live;
			}
		}
		print_line(vformat("RT_MEM_STATS frame=%d rest_tiles=%d rest_ready=%d rest_copies=%d rest_live=%d rest_records_mb=%.1f grass_patches=%d patch_vertices_mb=%.1f patch_blas_mb=%.1f", p_frame, rest_tiles.size(), rest_ready, rest_copies, rest_live, rest_bytes * mb, patches, patch_vertex_bytes * mb, patch_blas_bytes * mb));
	}
	print_line(vformat("RT_MEM_STATS frame=%d merged=%d built=%d used=%d with_capture=%d merged_mb=%.1f used_mb=%.1f merged_blas_mb=%.1f merged_mtris=%.2f used_mtris=%.2f captured_mtris=%.2f singles=%d singles_used=%d singles_mb=%.1f singles_blas_mb=%.1f pending_surfaces=%d budget_evicted=%d budget_over=%s budget_mb=%.0f estimate_mb=%.1f reserved_mb=%.1f (near candidates %.1f, never rest %.1f) ratio=%.2f measured_mb=%.1f budget_distance=%.1f",
			p_frame, count, built, used, captured, bytes * mb, used_bytes * mb, merged_blas_bytes * mb, tris * 1e-6, used_tris * 1e-6, captured_tris * 1e-6, singles, singles_used, singles_bytes * mb, singles_blas_bytes * mb, mem_stats_pending_surfaces, merged_mm_budget_evicted, capture_budget.over ? "yes" : "no", capture_budget.budget * mb, capture_budget.estimate * mb, capture_budget.reserved * mb, capture_budget.reserved_near * mb, capture_budget.reserved_never * mb, capture_budget.ratio, capture_budget.measured * mb,
			capture_budget.distance_squared < Math::INF ? Math::sqrt(capture_budget.distance_squared) : -1.0f));
	mem_stats_pending_surfaces = 0;
	merged_mm_budget_evicted = 0;
}

// rendering/pathtracing/multimesh_capture_resident_budget_mb (docs/ideas/multimesh-capture-residency.md): the merged
// and captured MultiMesh entries are a resident pool with a soft budget, as Unreal keeps ray tracing geometry
// (r.RayTracing.UseReferenceBasedResidency with r.RayTracing.ResidentGeometryMemoryPoolSizeInMB): over the budget,
// entries no TLAS has referenced for RESIDENT_MIN_IDLE frames go, least recently traced first, until the pool fits.
// Streamed plant cells that stay alive but out of every ray's reach (a camera that moved on) no longer wait out the
// TTL (multimesh_blas_cache_ttl_frames, an hour at 60 fps) holding their buffers and BLASes. Entries traced in the
// last RESIDENT_MIN_IDLE frames are never evicted, so a pool whose traced set alone passes the budget only stops
// growing (soft limit, as Unreal's). Measured every RESIDENT_MEASURE_FRAMES frames: one walk of the pool.
void RenderRaytracing::_evict_merged_mm_over_budget(uint32_t p_frame) {
	// RT_MM_RESIDENT_IDLE_FRAMES: test override of the idle age (lavapipe draws a frame in tens of seconds).
	static const int idle_env = OS::get_singleton()->get_environment("RT_MM_RESIDENT_IDLE_FRAMES").to_int();
	const uint32_t RESIDENT_MIN_IDLE = _idle_frames_kept(idle_env > 0 ? uint32_t(idle_env) : 30u);
	const uint32_t RESIDENT_MEASURE_FRAMES = MIN(16u, RESIDENT_MIN_IDLE);
	if (p_frame % RESIDENT_MEASURE_FRAMES != 0) {
		return;
	}
	int64_t budget_mb = GLOBAL_GET_CACHED(int64_t, "rendering/pathtracing/multimesh_capture_resident_budget_mb");
	static const String budget_env = OS::get_singleton()->get_environment("RT_MM_RESIDENT_BUDGET_MB"); // A/B override.
	if (!budget_env.is_empty()) {
		budget_mb = budget_env.to_int();
	}
	struct Idle {
		uint32_t last_used_frame = 0;
		uint64_t bytes = 0;
		RID handle;
		bool operator<(const Idle &p_other) const { return last_used_frame < p_other.last_used_frame; }
	};
	LocalVector<Idle> idle;
	uint64_t total = 0;
	for (const RID &rid : merged_mm_pool.get_owned_list()) {
		const RTMergedMMEntry *e = merged_mm_pool.get_or_null(rid);
		if (!e) {
			continue;
		}
		// Own buffers, and the BLAS as the device allocated it (its compacted size once compacted), as RT_MEM_STATS
		// counts them. The shared replicated indices are not the entry's own: freeing it frees none of them.
		const uint64_t bytes = uint64_t(e->vtx_capacity_bytes) + e->prev_pos_capacity_bytes +
				(e->blas.is_valid() ? RD::get_singleton()->acceleration_structure_get_memory_size(e->blas) : 0);
		total += bytes;
		if (_rt_merged_mm_idle_frames(*e, p_frame) > RESIDENT_MIN_IDLE) {
			idle.push_back({ e->last_used_frame, bytes, rid });
		}
	}
	merged_mm_resident_bytes = total;
	if (budget_mb < 0) {
		return; // -1: TTL only.
	}
	// New geometry waits for memory that idle entries hold: they go whatever the pool's budget.
	const uint64_t budget = build_memory_short ? 0 : uint64_t(budget_mb) * 1024 * 1024;
	if (total <= budget || idle.is_empty()) {
		return;
	}
	idle.sort();
	for (const Idle &i : idle) {
		if (total <= budget) {
			break;
		}
		_evict_merged_mm_entry(i.handle, p_frame);
		total -= MIN(total, i.bytes);
		merged_mm_budget_evicted++;
	}
	merged_mm_resident_bytes = total;
}

// rendering/pathtracing/blas_build_memory_budget_mb (docs/ideas/pt-build-memory-budget.md).
void RenderRaytracing::_begin_build_budget(uint32_t p_frame) {
	if (build_budget_frame == p_frame) {
		return;
	}
	// RT_BUILD_BUDGET_LOG=1: each frame that made or held back new geometry.
	static const bool log = OS::get_singleton()->get_environment("RT_BUILD_BUDGET_LOG").to_int() != 0;
	if (log && (build_budget.get_created() > 0 || build_budget.get_waiting() > 0)) {
		constexpr double mb = 1.0 / (1024.0 * 1024.0);
		print_line(vformat("RT_BUILD_BUDGET frame=%d made_mb=%.1f limit_mb=%.1f waiting=%d waiting_mb=%.1f reach=%.0f bytes_per_triangle=%.0f memory_short=%s", build_budget_frame, build_budget.get_created() * mb, build_budget.get_limit() * mb,
				build_budget.get_waiting(), build_budget.get_waiting_bytes() * mb, MIN(build_budget.get_reach(), 1e6f), build_budget.get_bytes_per_triangle(), build_memory_short || build_budget.is_exhausted() ? "yes" : "no"));
	}
	build_budget_frame = p_frame;

	int64_t limit_mb = GLOBAL_GET_CACHED(int64_t, "rendering/pathtracing/blas_build_memory_budget_mb");
	static const String limit_env = OS::get_singleton()->get_environment("RT_BUILD_BUDGET_MB"); // A/B override.
	if (!limit_env.is_empty()) {
		limit_mb = limit_env.to_int();
	}
	uint64_t limit = 0;
	const uint64_t device_budget = limit_mb >= 0 ? RD::get_singleton()->get_video_memory_budget() : 0;
	if (limit_mb > 0) {
		limit = uint64_t(limit_mb) * 1024 * 1024;
	} else if (limit_mb == 0) {
		// Automatic: 1/64 of the video memory budget (375 MB on a 24 GB card), so the few frames made before the first
		// is compacted stay under a tenth of it.
		limit = CLAMP(device_budget / 64, uint64_t(64) * 1024 * 1024, uint64_t(512) * 1024 * 1024);
	}
	uint64_t available = UINT64_MAX;
	if (limit > 0 && device_budget > 0) {
		const uint64_t usage = RD::get_singleton()->get_video_memory_usage();
		available = device_budget > usage ? device_budget - usage : 0;
		// A new BLAS keeps its full size for the few frames until it is compacted: what is left is shared among them.
		limit = MIN(limit, MAX(available / 4, uint64_t(16) * 1024 * 1024));
	}
	build_budget.begin_frame(p_frame, limit);
	build_memory_short = build_budget.last_frame_exhausted() || (build_budget.last_frame_waited() && available < device_budget / 8);
}

void RenderRaytracing::prepare_frame() {
	tlas_instances.clear();
	plant_parts.clear();
	tlas_transparent_instances.clear();
	geometry_data.clear();
	coverage_entry_words.clear();
	coverage_first_entry = UINT32_MAX;
	coverage_slots.clear();
	emissive_candidates.clear();
	motion_indices.clear();
	geometry_material_slots.clear();
	row_buffer_rids.clear();
	motion_transforms.clear();

	const uint32_t current_frame = RSG::rasterizer->get_frame_number();
	_begin_build_budget(current_frame);

	_rt_sweep_pool(deformed_sweep, deformed_pool, [&](RID p_handle, RTDeformedCacheEntry &p_entry) {
		if (_rt_deformed_entry_expired(p_entry, current_frame)) {
			_free_deformed_entry(p_handle);
		}
	});
	_rt_prune_handle_map(shared_capture_entries, shared_capture_prune, deformed_pool);

	_measure_capture_memory(current_frame);
	_print_mem_stats(current_frame);

	// An entry whose source was freed goes at once, not after the cache's TTL (multimesh_blas_cache_ttl_frames, 3600):
	// streamed MultiMeshes (grass tiles behind a moving camera, a dozen a frame) left their merged buffers and BLASes
	// alive by the gigabyte. The handle maps drop the freed handles below (_rt_prune_handle_map).
	// Over the capture budget, merged entries of rested surfaces go after a short while instead of the cache's TTL, so
	// the memory they held comes back.
	const bool budget_over = capture_budget.over;
	_rt_sweep_pool(merged_mm_sweep, merged_mm_pool, [&](RID p_handle, RTMergedMMEntry &p_entry) {
		if (_rt_merged_mm_entry_expired(p_entry, current_frame) || (p_entry.source_id != 0 && !_rt_source_alive(p_entry.source_id))) {
			_free_merged_mm_entry(p_handle);
		} else if (budget_over && _rt_merged_mm_idle_frames(p_entry, current_frame) > RT_BUDGET_EVICT_FRAMES) {
			_evict_merged_mm_entry(p_handle, current_frame);
		}
	});
	_evict_merged_mm_over_budget(current_frame);
	if ((current_frame & 63) == 0) {
		_sweep_plane_aggregates(current_frame);
	}
	static const int aggregate_stats = OS::get_singleton()->get_environment("BERLENGA_PLANE_AGGREGATE_STATS").to_int();
	if (aggregate_stats > 0 && current_frame % uint32_t(aggregate_stats) == 0) {
		uint32_t groups = 0;
		uint32_t made = 0;
		for (const KeyValue<uint64_t, PlaneAggregates> &kv : plane_aggregate_cache) {
			groups += kv.value.groups.size();
			for (const PlaneAggregateGroup &group : kv.value.groups) {
				made += group.multimesh.is_valid();
			}
		}
		print_line(vformat("RT plane aggregates frame %d: %d taken, %d plants in them, %d groups (%d made) over %d MultiMesh parts", current_frame, plane_aggregates_taken, plane_aggregate_plants, groups, made, plane_aggregate_cache.size()));
	}
	plane_aggregates_taken = 0;
	plane_aggregate_plants = 0;
	_rt_prune_handle_map(particle_mm_entries, particle_mm_prune, merged_mm_pool);
	_rt_prune_handle_map(shared_captured_mm_entries, shared_captured_mm_prune, merged_mm_pool);

	_evict_dead_mesh_groups();
	_evict_surfaces(current_frame);
	_evict_surface_lods(current_frame);
	_evict_cage_surfaces(current_frame);
	_omm_process();

	// Finish async HG compiles so live_ready_mask matches this frame (sync path fills at build_tlas end).
	SceneShaderRaytracing::get_singleton()->drain_completed_compiles();

	// Reset per-frame metrics
	cache_hits = 0;
	cache_misses = 0;

	bindless_block->begin_frame();
}

// ---------------------------------------------------------------------------
// Surface processing
// ---------------------------------------------------------------------------

void RenderRaytracing::_surface_cache_key(const void *p_surf, uint32_t &r_cache_key, uint32_t &r_mesh_rid_version) {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	RID mesh_rid = surf->owner->data->base;
	if (surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH) {
		RID underlying = RendererRD::MeshStorage::get_singleton()->multimesh_get_mesh(mesh_rid);
		if (underlying.is_valid()) {
			mesh_rid = underlying;
		}
	}
	r_cache_key = (mesh_rid.get_local_index() << 8) | (surf->surface_index & 0xFF);
	r_mesh_rid_version = get_rid_version(mesh_rid);
}

RTSurfaceData *RenderRaytracing::process_surface(
		const void *p_surf,
		uint32_t p_surface_invalidation_counter,
		const Transform3D &p_transform,
		LocalVector<RID> &r_dirty_blas_list) {
	uint32_t cache_key = 0;
	uint32_t mesh_rid_version = 0;
	_surface_cache_key(p_surf, cache_key, mesh_rid_version);
	return process_surface_cached(p_surf, cache_key, mesh_rid_version, p_surface_invalidation_counter, p_transform, r_dirty_blas_list);
}

RTSurfaceData *RenderRaytracing::process_surface_cached(
		const void *p_surf,
		uint32_t p_cache_key,
		uint32_t p_mesh_rid_version,
		uint32_t p_surface_invalidation_counter,
		const Transform3D &p_transform,
		LocalVector<RID> &r_dirty_blas_list) {
	const uint32_t cache_key = p_cache_key;
	const uint32_t mesh_version = p_mesh_rid_version;
	RTCacheEntry *entry = get_surface_cache_entry(cache_key);

	uint32_t current_frame = RSG::rasterizer->get_frame_number();
	bool needs_refresh = !entry->ptr ||
			entry->cached_rid_version != mesh_version ||
			entry->cached_counter != p_surface_invalidation_counter;

	// RD frees a BLAS with the buffers it was built from: gone after rendering/streaming/release_mesh_buffers released them.
	if (!needs_refresh && entry->ptr->blas.is_valid() && RD::get_singleton()->acceleration_structure_is_valid(entry->ptr->blas)) {
		cache_hits++;
		entry->last_used_frame = current_frame;
		return entry->ptr;
	}

	cache_misses++;

	// Made anew in place of one that went out of date: no more memory than before. Anything else waits its turn.
	const bool replaces = entry->ptr && entry->ptr->blas.is_valid() && RD::get_singleton()->acceleration_structure_is_valid(entry->ptr->blas);
	if (!replaces && !_admit_cached(*entry, _rt_surface_triangles(static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->surface))) {
		return _built_surface_level(p_cache_key, p_mesh_rid_version, p_surface_invalidation_counter, 0);
	}

	// Allocate or reuse entry
	if (!entry->ptr) {
		entry->ptr = memnew(RTSurfaceData);
	} else {
		_free_blas_resources(blas_transform_pool, entry->ptr->blas, &entry->ptr->blas_transform, 1);
	}

	RTSurfaceData *surf_data = entry->ptr;

	void *mesh_surface = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->surface;
	_populate_surface_blas(mesh_surface, RID(), RID(), false, false, false, cache_key, surf_data, r_dirty_blas_list);

	if (!surf_data->blas.is_valid()) {
		return surf_data;
	}

	entry->cached_counter = p_surface_invalidation_counter;
	entry->cached_rid_version = mesh_version;
	entry->last_used_frame = current_frame;

	return surf_data;
}

bool RenderRaytracing::_admit_surface(const void *p_surf, uint32_t p_lod) {
	const void *mesh_surface = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->surface;
	return build_budget.admit(build_distance, _rt_surface_triangles(mesh_surface, p_lod));
}

// As RTBuildMemoryBudget::admit(), for geometry its instances share: its bytes count once a frame, and again only for an
// instance nearer than the ones before it.
bool RenderRaytracing::_admit_cached(RTCacheEntry &r_entry, uint64_t p_triangles) {
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	if (r_entry.waited_frame == frame && build_distance >= r_entry.waited_distance) {
		build_budget.add_waiting();
		return false;
	}
	const uint32_t waiting = build_budget.get_waiting();
	if (build_budget.admit(build_distance, p_triangles)) {
		return true;
	}
	if (build_budget.get_waiting() != waiting) {
		r_entry.waited_frame = frame;
		r_entry.waited_distance = build_distance;
	}
	return false;
}

// The built level of a static surface nearest to p_lod, traced while that one waits for build_budget; null when none is.
RTSurfaceData *RenderRaytracing::_built_surface_level(uint32_t p_cache_key, uint32_t p_mesh_rid_version, uint32_t p_surface_invalidation_counter, uint32_t p_lod) {
	static constexpr int32_t MAX_LEVELS = 16;
	const auto built = [&](RTCacheEntry *p_entry) -> RTSurfaceData * {
		if (!p_entry || !p_entry->ptr || !p_entry->ptr->blas.is_valid() || p_entry->cached_rid_version != p_mesh_rid_version || p_entry->cached_counter != p_surface_invalidation_counter ||
				!RD::get_singleton()->acceleration_structure_is_valid(p_entry->ptr->blas)) {
			return nullptr;
		}
		p_entry->last_used_frame = RSG::rasterizer->get_frame_number();
		return p_entry->ptr;
	};
	for (int32_t away = 1; away < MAX_LEVELS; away++) {
		for (const int32_t level : { int32_t(p_lod) + away, int32_t(p_lod) - away }) {
			if (level < 0) {
				continue;
			}
			RTSurfaceData *surf_data = built(level == 0 ? _find_surface_cache_entry(p_cache_key) : surface_lod_cache.getptr((uint64_t(p_cache_key) << 8) | uint32_t(level)));
			if (surf_data) {
				return surf_data;
			}
		}
	}
	return nullptr;
}

// A coarser level of a static surface (Godot's mesh LODs), cached per (surface, level) and shared by
// every instance that traces that level.
RTSurfaceData *RenderRaytracing::process_surface_lod(
		const void *p_surf,
		uint32_t p_cache_key,
		uint32_t p_mesh_rid_version,
		uint32_t p_surface_invalidation_counter,
		uint32_t p_lod,
		LocalVector<RID> &r_dirty_blas_list) {
	const uint64_t key = (uint64_t(p_cache_key) << 8) | (p_lod & 0xFF);
	RTCacheEntry *entry = surface_lod_cache.getptr(key);
	if (!entry) {
		entry = &surface_lod_cache.insert(key, RTCacheEntry())->value;
	}
	const uint32_t current_frame = RSG::rasterizer->get_frame_number();
	if (entry->ptr && entry->ptr->blas.is_valid() && entry->cached_rid_version == p_mesh_rid_version && entry->cached_counter == p_surface_invalidation_counter &&
			RD::get_singleton()->acceleration_structure_is_valid(entry->ptr->blas)) { // As above.
		entry->last_used_frame = current_frame;
		return entry->ptr;
	}
	const bool replaces = entry->ptr && entry->ptr->blas.is_valid() && RD::get_singleton()->acceleration_structure_is_valid(entry->ptr->blas); // As above.
	if (!replaces && !_admit_cached(*entry, _rt_surface_triangles(static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->surface, p_lod))) {
		entry->last_used_frame = current_frame;
		return _built_surface_level(p_cache_key, p_mesh_rid_version, p_surface_invalidation_counter, p_lod);
	}
	if (!entry->ptr) {
		entry->ptr = memnew(RTSurfaceData);
	} else {
		_free_blas_resources(blas_transform_pool, entry->ptr->blas, &entry->ptr->blas_transform, 1);
	}
	void *mesh_surface = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->surface;
	_populate_surface_blas(mesh_surface, RID(), RID(), false, false, false, p_cache_key, entry->ptr, r_dirty_blas_list, p_lod);
	entry->cached_counter = p_surface_invalidation_counter;
	entry->cached_rid_version = p_mesh_rid_version;
	entry->last_used_frame = current_frame;
	return entry->ptr;
}

RTSurfaceData *RenderRaytracing::process_surface_bone_part(
		const void *p_surf,
		uint32_t p_cache_key,
		uint32_t p_mesh_rid_version,
		uint32_t p_surface_invalidation_counter,
		uint32_t p_part,
		LocalVector<RID> &r_dirty_blas_list) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	void *mesh_surface = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->surface;
	const Vector3i *parts = nullptr;
	uint32_t part_count = 0;
	const RID indices = mesh_storage->mesh_surface_get_rt_bone_parts(mesh_surface, parts, part_count);
	ERR_FAIL_COND_V(!indices.is_valid() || p_part >= part_count, nullptr);
	// Level keys are (cache key << 8) | level: bit 63 sets the parts apart.
	const uint64_t key = (uint64_t(1) << 63) | (uint64_t(p_cache_key) << 16) | (p_part & 0xFFFFu);
	RTCacheEntry *entry = surface_lod_cache.getptr(key);
	if (!entry) {
		entry = &surface_lod_cache.insert(key, RTCacheEntry())->value;
	}
	const uint32_t current_frame = RSG::rasterizer->get_frame_number();
	if (entry->ptr && entry->ptr->blas.is_valid() && entry->cached_rid_version == p_mesh_rid_version && entry->cached_counter == p_surface_invalidation_counter &&
			RD::get_singleton()->acceleration_structure_is_valid(entry->ptr->blas)) { // As process_surface_cached().
		entry->last_used_frame = current_frame;
		return entry->ptr;
	}
	if (!entry->ptr) {
		entry->ptr = memnew(RTSurfaceData);
	} else {
		_free_blas_resources(blas_transform_pool, entry->ptr->blas, &entry->ptr->blas_transform, 1);
	}
	entry->cached_counter = p_surface_invalidation_counter;
	entry->cached_rid_version = p_mesh_rid_version;
	entry->last_used_frame = current_frame;
	RTSurfaceData *surf_data = entry->ptr;
	blas_transform_pool.release(surf_data->blas_transform);
	RD::AccelerationStructureGeometry as_geom;
	if (!_fill_surface_blas_geometry(mesh_surface, RID(), indices, false, surf_data, as_geom, 0) || surf_data->geometry.index_format == RT_INDEX_FORMAT_NONE) {
		return surf_data; // No BLAS: the caller traces the whole surface instead.
	}
	// The part's range of the reordered indices, as the tet cage pieces take theirs (_build_cage_level_pieces).
	const uint32_t index_size = surf_data->geometry.index_format == RT_INDEX_FORMAT_UINT16 ? 2u : 4u;
	const uint32_t first = uint32_t(parts[p_part].y);
	const uint32_t count = uint32_t(parts[p_part].z);
	as_geom.geometry.triangles.index_offset += first * index_size;
	as_geom.geometry.triangles.index_count = count;
	surf_data->geometry.index_buffer_address += uint64_t(first) * index_size;
	surf_data->geometry.primitive_count = count / 3;
	_assign_compression_transforms(blas_transform_pool, &surf_data->geometry, &as_geom, &surf_data->blas_transform, 1);
	surf_data->blas = _create_blas({ &as_geom, 1 }, false, false, "RT BLAS [" + itos(p_cache_key) + " bone part " + itos(parts[p_part].x) + "]", r_dirty_blas_list);
	if (!surf_data->blas.is_valid()) {
		_free_blas_resources(blas_transform_pool, surf_data->blas, &surf_data->blas_transform, 1);
	}
	return surf_data;
}

void RenderRaytracing::_free_bone_group_set(RTBoneGroupSet &r_set) {
	for (RTMeshGroupEntry &e : r_set.entries) {
		_free_blas_resources(blas_transform_pool, e.blas, e.transforms.ptr(), e.transforms.size());
		e = RTMeshGroupEntry();
	}
	r_set.entries.clear();
	r_set.parts.clear();
	r_set.rep.clear();
}

const RenderRaytracing::RTBoneGroupSet *RenderRaytracing::process_bone_groups(
		const void *p_surf,
		uint32_t p_cache_key,
		uint32_t p_mesh_rid_version,
		uint32_t p_surface_invalidation_counter,
		uint32_t p_level,
		const int32_t *p_reps,
		uint32_t p_bones,
		LocalVector<RID> &r_dirty_blas_list) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	void *mesh_surface = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->surface;
	const Vector3i *parts = nullptr;
	uint32_t part_count = 0;
	const RID indices = mesh_storage->mesh_surface_get_rt_bone_parts(mesh_surface, parts, part_count);
	if (!indices.is_valid() || part_count == 0) {
		return nullptr;
	}
	uint64_t reps_hash = hash_murmur3_one_32(p_bones);
	for (uint32_t b = 0; b < p_bones; b++) {
		reps_hash = hash_murmur3_one_64(uint64_t(p_reps[b]), reps_hash);
	}
	const uint64_t key = (uint64_t(p_cache_key) << 8) | (p_level & 0xFFu);
	RTBoneGroupSet *set = bone_group_sets.getptr(key);
	if (!set) {
		set = &bone_group_sets.insert(key, RTBoneGroupSet())->value;
	}
	const uint32_t current_frame = RSG::rasterizer->get_frame_number();
	set->last_used_frame = current_frame;
	bool blas_alive = true; // RD frees them with released mesh buffers, as in process_surface_cached().
	for (const RTMeshGroupEntry &e : set->entries) {
		blas_alive = blas_alive && (!e.blas.is_valid() || RD::get_singleton()->acceleration_structure_is_valid(e.blas));
	}
	if (blas_alive && !set->rep.is_empty() && set->reps_hash == reps_hash && set->cached_rid_version == p_mesh_rid_version && set->cached_counter == p_surface_invalidation_counter) {
		return set;
	}
	_free_bone_group_set(*set);
	set->reps_hash = reps_hash;
	set->cached_rid_version = p_mesh_rid_version;
	set->cached_counter = p_surface_invalidation_counter;
	// Groups in the order their first part comes.
	HashMap<uint32_t, uint32_t> group_of_rep;
	for (uint32_t p = 0; p < part_count; p++) {
		const uint32_t bone = uint32_t(parts[p].x) < p_bones ? uint32_t(parts[p].x) : 0u;
		const uint32_t rep = uint32_t(p_reps[bone]) < p_bones ? uint32_t(p_reps[bone]) : bone;
		uint32_t *g = group_of_rep.getptr(rep);
		if (!g) {
			g = &group_of_rep.insert(rep, set->rep.size())->value;
			set->rep.push_back(rep);
			set->parts.push_back(LocalVector<uint32_t>());
		}
		set->parts[*g].push_back(p);
	}
	set->entries.resize(set->rep.size());
	for (uint32_t g = 0; g < set->rep.size(); g++) {
		const LocalVector<uint32_t> &members = set->parts[g];
		if (members.size() < 2) {
			continue;
		}
		RTMeshGroupEntry &entry = set->entries[g];
		const uint32_t count = members.size();
		entry.geometries.resize(count);
		entry.sources.resize(count);
		entry.transforms.resize(count);
		LocalVector<RD::AccelerationStructureGeometry> as_geoms;
		as_geoms.resize(count);
		bool ok = true;
		for (uint32_t m = 0; m < count && ok; m++) {
			RTSurfaceData part;
			ok = _fill_surface_blas_geometry(mesh_surface, RID(), indices, false, &part, as_geoms[m], 0) && part.geometry.index_format != RT_INDEX_FORMAT_NONE;
			if (!ok) {
				break;
			}
			// The part's range of the reordered indices, as process_surface_bone_part() takes it.
			const uint32_t index_size = part.geometry.index_format == RT_INDEX_FORMAT_UINT16 ? 2u : 4u;
			const uint32_t first = uint32_t(parts[members[m]].y);
			const uint32_t index_count = uint32_t(parts[members[m]].z);
			as_geoms[m].geometry.triangles.index_offset += first * index_size;
			as_geoms[m].geometry.triangles.index_count = index_count;
			part.geometry.index_buffer_address += uint64_t(first) * index_size;
			part.geometry.primitive_count = index_count / 3;
			entry.geometries[m] = part.geometry;
			entry.sources[m] = part.sources;
		}
		if (ok) {
			_assign_compression_transforms(blas_transform_pool, entry.geometries.ptr(), as_geoms.ptr(), entry.transforms.ptr(), count);
			entry.blas = _create_blas(as_geoms, false, false, "RT BLAS [" + itos(p_cache_key) + " bone group L" + itos(p_level) + " " + itos(set->rep[g]) + "]", r_dirty_blas_list);
		}
		if (!entry.blas.is_valid()) {
			_free_bone_group_set(*set);
			return nullptr; // The caller poses the plant's parts one by one.
		}
	}
	return set;
}

// Page-built levels coarsen with the page pool's pressure, as the raster's and the captured copies' cuts do
// (GeometryStreaming::quality_scale()): a level whose pages never fit would leave its copies on a stand-in for good.
// In steps of a quarter octave, rounded up, since every change writes the persistent slots again.
float RenderRaytracing::_streamed_level_error_scale() const {
	const GeometryStreaming *streaming = RendererRD::MeshStorage::get_singleton()->get_geometry_streaming();
	const float scale = streaming ? streaming->quality_scale() : 1.0f;
	return scale > 1.0f ? Math::pow(2.0f, Math::ceil(Math::log2(scale) * 4.0f - 0.01f) * 0.25f) : 1.0f;
}

// Cached cuts of a static surface's cluster LOD hierarchy (docs/ideas/cluster-blas-main.md step 5; RTX Mega Geometry's
// vk_lod_clusters blas_caching.md): level k traces the clusters a uniform object-space error t_k picks, the hierarchy's
// own rule with no distance in it (a cluster whose group was simplified at more than t_k, from clusters simplified at
// t_k or less), so each level is crack-free and built once per mesh, not per instance or frame. Levels start at the
// finest simplification error and grow 4x each, and a level is kept only when it drops at least 15% of the triangles
// of the last kept one. An instance takes the coarsest level whose t_k, seen from the camera at the nearest point of its
// box, stays within cluster_lod_pixel_error (RTTlasBuilder::_surface_lod), so the pick is conservative for every part of
// the instance; off-screen instances keep it too, for the shadows and reflections they cast.
const RenderRaytracing::RTDagLevels *RenderRaytracing::get_dag_levels(void *p_mesh_surface, uint32_t p_cache_key) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RID dag_ib;
	uint32_t dag_index_count = 0;
	bool dag_16 = false;
	Vector<uint8_t> table;
	const uint32_t count = mesh_storage->mesh_surface_get_cluster_dag(p_mesh_surface, dag_ib, dag_index_count, dag_16, table);
	if (count == 0 || uint32_t(table.size()) < count * RendererRD::MeshStorage::CLUSTER_ROW_SIZE) {
		return nullptr;
	}
	RTDagLevels *levels = dag_levels.getptr(p_cache_key);
	if (levels && levels->dag_index_buffer == dag_ib) {
		return levels->level_count > 0 ? levels : nullptr;
	}
	if (!levels) {
		levels = &dag_levels.insert(p_cache_key, RTDagLevels())->value;
	}
	*levels = RTDagLevels();
	levels->dag_index_buffer = dag_ib;
	// Path traced pages (docs/ideas/geometry-streaming-pool.md "Step 5c"): a streamed surface's copies trace its
	// hierarchy's leaves from pages too, instead of the mesh's own BLAS, and a level still loading falls back to the
	// nearest coarser one that is built, as streamed LOD does.
	levels->streamed = RTClusters::path_traced_pages_supported() && mesh_storage->mesh_surface_get_streaming(p_mesh_surface) != GeometryStreaming::INVALID;
	struct Row {
		float self_error;
		float refined_error;
		uint32_t triangles;
	};
	LocalVector<Row> rows;
	rows.resize(count);
	float finest = float(Math::INF);
	uint32_t full = 0;
	for (uint32_t i = 0; i < count; i++) {
		const uint8_t *row = table.ptr() + uint64_t(i) * RendererRD::MeshStorage::CLUSTER_ROW_SIZE;
		float errors[2];
		uint32_t range[2];
		memcpy(errors, row + 24 * sizeof(float), sizeof(errors));
		memcpy(range, row + 48, sizeof(range));
		rows[i] = { errors[0], errors[1], range[1] / 3 };
		if (errors[1] > 0.0f && errors[1] < finest) {
			finest = errors[1];
		}
		full += errors[1] < 0.0f ? range[1] / 3 : 0;
	}
	if (!(finest < 1e30f) || full == 0) {
		return nullptr;
	}
	uint32_t last = full;
	float t = finest;
	for (uint32_t step = 0; step < 24 && levels->level_count < DAG_MAX_LEVELS; step++, t *= 4.0f) {
		uint32_t triangles = 0;
		for (const Row &r : rows) {
			triangles += (r.self_error > t && (r.refined_error < 0.0f || r.refined_error <= t)) ? r.triangles : 0;
		}
		if (triangles == 0) {
			break;
		}
		if (float(triangles) <= float(last) * 0.85f) {
			levels->threshold[levels->level_count] = t;
			levels->triangles[levels->level_count] = triangles;
			levels->level_count++;
			last = triangles;
		}
	}
	// BERLENGA_CLUSTER_LOD_STATS=1: the levels a surface's hierarchy gives static copies, once per hierarchy.
	static const bool print_lod_stats = OS::get_singleton()->has_environment("BERLENGA_CLUSTER_LOD_STATS");
	if (print_lod_stats) {
		String line = vformat("CLUSTER_LOD_STATIC_LEVELS key=%d full=%d", p_cache_key, full);
		for (uint32_t l = 0; l < levels->level_count; l++) {
			line += vformat(" L%d=%d@%.5f", l + 1, levels->triangles[l], levels->threshold[l]);
		}
		print_line(line);
	}
	return levels->level_count > 0 ? levels : nullptr;
}

void RenderRaytracing::_free_dag_level(RTDagLevelEntry &r_entry) {
	_free_dag_level_cluster(r_entry);
	r_entry.cluster_unsupported = false;
	_free_dag_level_plain(r_entry);
}

// The level as a cluster BLAS (RTClusters' own: only the view goes).
void RenderRaytracing::_free_dag_level_cluster(RTDagLevelEntry &r_entry) {
	if (r_entry.cluster_ptr) {
		r_entry.cluster_ptr->blas = RID();
		memdelete(r_entry.cluster_ptr);
		r_entry.cluster_ptr = nullptr;
	}
	r_entry.cluster_dag_index_buffer = RID();
}

// The level as a plain BLAS over its cut's indices. Whether the level can be a cluster BLAS is kept: a surface that
// can't falls back to this one for good, not again on each rebuild.
void RenderRaytracing::_free_dag_level_plain(RTDagLevelEntry &r_entry) {
	if (r_entry.cache.ptr) {
		_free_blas_resources(blas_transform_pool, r_entry.cache.ptr->blas, &r_entry.cache.ptr->blas_transform, 1);
		memdelete(r_entry.cache.ptr);
		r_entry.cache.ptr = nullptr;
	}
	// After the BLAS: freeing a build input frees the BLASes built from it.
	_free_rid_if_valid(r_entry.index_buffer);
	_free_rid_if_valid(r_entry.omm_index_buffer);
	r_entry.omm_serial = 0;
}

// Whether hit shading of a page-built level reads all it needs from the pages: the same layout check as
// rt_resolve_streamed(), which leaves the mesh's own buffers answering when a page's streams differ from the row's.
static bool _rt_level_reads_pages_only(const RT_GeometryData &p_geometry, const RTClusterLod &p_lod) {
	// Stream 0: float3 positions, or quantized ones (stride 0; rt_resolve_streamed() and fetch_object_position() decode them).
	if (p_lod.page_clusters_address == 0 || p_lod.page_stream_count == 0 || (p_lod.page_stream_strides[0] != 12 && !(p_lod.page_positions_quantized && p_lod.page_stream_strides[0] == 0))) {
		return false;
	}
	if ((p_geometry.flags & (RT_GEOM_FLAG_COMPRESSED | RT_GEOM_FLAG_REST | RT_GEOM_FLAG_DEFORMED)) != 0) {
		return false;
	}
	uint32_t next = 1;
	const uint32_t nt = p_geometry.normal_byte_offset != RT_OFFSET_NONE ? next++ : 0;
	const uint32_t attr = (p_geometry.attribute_buffer_address != 0 && p_geometry.attribute_stride > 0) ? next++ : 0;
	return next <= p_lod.page_stream_count && next <= GeometryPageBuilder::MAX_STREAMS &&
			(nt == 0 || p_lod.page_stream_strides[nt] == p_geometry.normal_stride) &&
			(attr == 0 || p_lod.page_stream_strides[attr] == p_geometry.attribute_stride);
}

RTSurfaceData *RenderRaytracing::process_surface_dag_level(
		const void *p_surf,
		uint32_t p_cache_key,
		uint32_t p_mesh_rid_version,
		uint32_t p_surface_invalidation_counter,
		uint32_t p_level,
		LocalVector<RID> &r_dirty_blas_list,
		bool p_fallback,
		const RTClusterOmm *p_omm) {
	void *mesh_surface = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->surface;
	const RTDagLevels *levels = get_dag_levels(mesh_surface, p_cache_key);
	if (!levels || (p_level == 0 && !levels->streamed) || p_level > levels->level_count) {
		return nullptr;
	}
	const uint64_t key = (uint64_t(p_cache_key) << 8) | (p_level & 0xFF);
	RTDagLevelEntry *entry = dag_level_cache.getptr(key);
	if (!entry) {
		entry = &dag_level_cache.insert(key, RTDagLevelEntry())->value;
	}
	const uint32_t current_frame = RSG::rasterizer->get_frame_number();
	// With cluster acceleration structures, the level is a cluster BLAS over CLAS in RTClusters' pool, shared with
	// the other levels; the plain BLAS below only where the mesh can't (or the pool failed).
	// Only while the setting has them on (is_enabled() says the device could): with it off, use_static_level() builds
	// nothing, and taking that for a surface that can't would drop the plain level each call.
	if (clusters.is_active() && !entry->cluster_unsupported) {
		// A changed mesh: the cluster view and any plain level built while the setting was off are both stale.
		if ((entry->cluster_ptr || entry->cache.ptr) && (entry->cache.cached_rid_version != p_mesh_rid_version || entry->cache.cached_counter != p_surface_invalidation_counter)) {
			_free_dag_level(*entry);
		}
		entry->cache.cached_counter = p_surface_invalidation_counter;
		entry->cache.cached_rid_version = p_mesh_rid_version;
		entry->cache.last_used_frame = current_frame;
		RD::AccelerationStructureGeometry as_geom;
		if (!entry->cluster_ptr) {
			RID dag_ib;
			uint32_t dag_index_count = 0;
			bool dag_16 = false;
			Vector<uint8_t> unused_table;
			RendererRD::MeshStorage::get_singleton()->mesh_surface_get_cluster_dag(mesh_surface, dag_ib, dag_index_count, dag_16, unused_table);
			entry->cluster_ptr = memnew(RTSurfaceData);
			// Compressed positions (unorm16) can't be instantiated from; pages hold them as float3 for the CLAS and hits.
			if (!dag_ib.is_valid() || !_fill_surface_blas_geometry(mesh_surface, RID(), dag_ib, false, entry->cluster_ptr, as_geom, 0, dag_index_count / 3) ||
					(!levels->streamed && ((entry->cluster_ptr->geometry.flags & RT_GEOM_FLAG_COMPRESSED) || as_geom.geometry.triangles.vertex_format != RD::DATA_FORMAT_R32G32B32_SFLOAT)) ||
					entry->cluster_ptr->geometry.index_format != (dag_16 ? RT_INDEX_FORMAT_UINT16 : RT_INDEX_FORMAT_UINT32)) {
				_free_dag_level_cluster(*entry);
				entry->cluster_unsupported = true;
			} else {
				entry->cluster_dag_index_buffer = dag_ib;
				entry->mesh_sources = entry->cluster_ptr->sources;
				entry->vertex_buffer = as_geom.geometry.triangles.vertex_buffer;
				entry->vertex_offset = as_geom.geometry.triangles.vertex_offset;
				entry->vertex_stride = as_geom.geometry.triangles.vertex_stride;
			}
		} else if (levels->streamed) {
			// Its levels build from pages: the vertex buffer is only the surface's identity to RTClusters, and the
			// mesh's accessors are not asked (they would make released buffers resident again).
			as_geom.geometry.triangles.vertex_buffer = entry->vertex_buffer;
			as_geom.geometry.triangles.vertex_offset = entry->vertex_offset;
			as_geom.geometry.triangles.vertex_stride = entry->vertex_stride;
		} else {
			// The vertex buffer again (as_geom is not kept).
			RTSurfaceData probe;
			_fill_surface_blas_geometry(mesh_surface, RID(), entry->cluster_dag_index_buffer, false, &probe, as_geom, 0, entry->cluster_ptr->geometry.primitive_count);
		}
		if (entry->cluster_ptr) {
			RTClusterLod lod;
			bool pending = false;
			// Level 0 of a streamed surface: its leaves (threshold 0), in the slot after the coarser levels'.
			const uint32_t slot = p_level == 0 ? RTClusters::STATIC_LEAF_LEVEL : p_level - 1;
			const float threshold = p_level == 0 ? 0.0f : levels->threshold[p_level - 1];
			const RID blas = clusters.use_static_level(mesh_surface, as_geom.geometry.triangles.vertex_buffer, as_geom.geometry.triangles.vertex_offset, as_geom.geometry.triangles.vertex_stride,
					slot, threshold, lod, pending, !p_fallback, p_omm);
			if (blas.is_valid() && lod.dag_index_buffer == entry->cluster_dag_index_buffer) {
				entry->cluster_ptr->blas = blas;
				// Emissive light sampling picks among the level's own triangles (the ones rays hit), through its table;
				// without one, among the full-detail triangles at the hierarchy's start.
				entry->cluster_ptr->geometry.primitive_count = lod.level_triangles_address != 0 ? lod.level_triangles : lod.dag_full_triangles;
				entry->cluster_ptr->geometry.emissive_triangles_address = lod.level_triangles_address;
				entry->cluster_ptr->geometry.streamed_clusters_address = lod.page_clusters_address;
				// A level whose hits read every triangle and attribute from its pages holds none of the mesh's
				// buffers (the hierarchy's index buffer stays: hit streaming keys on it and it is never released).
				entry->cluster_ptr->sources = entry->mesh_sources;
				if (_rt_level_reads_pages_only(entry->cluster_ptr->geometry, lod)) {
					entry->cluster_ptr->sources.vertex = RID();
					entry->cluster_ptr->sources.attribute = RID();
				}
				return entry->cluster_ptr;
			}
			entry->cluster_ptr->blas = RID();
			if (p_fallback) {
				return nullptr; // Only built levels stand in.
			}
			if (pending) {
				dag_level_pending = true;
				if (lod.streamed) {
					// A streamed level still loading: the nearest coarser level that is built stands in (its pages
					// are in), as Nanite and vk_lod_clusters draw what is resident.
					for (uint32_t coarser = p_level + 1; coarser <= levels->level_count; coarser++) {
						RTSurfaceData *built = process_surface_dag_level(p_surf, p_cache_key, p_mesh_rid_version, p_surface_invalidation_counter, coarser, r_dirty_blas_list, true, p_omm);
						if (built) {
							return built;
						}
					}
				}
				return nullptr; // Full detail for the few frames until the pool has it.
			}
			_free_dag_level_cluster(*entry);
			entry->cluster_unsupported = true;
		}
	}
	if (p_fallback || p_level == 0) {
		return nullptr; // A plain BLAS of the leaves is the mesh's own (process_surface_cached()).
	}
	// A plain level carries the hierarchy's micromap once it is built (RTClusters' levels do the same for CLAS): a level
	// built before it is rebuilt with it. RD frees a BLAS with its micromap, so a freed one is rebuilt too.
	const RTOmmEntry *level_omm = (p_omm && p_omm->entry && p_omm->micromap.is_valid() && p_omm->index_buffer.is_valid()) ? p_omm->entry : nullptr;
	const uint64_t level_omm_serial = level_omm ? p_omm->serial : 0;
	if (entry->cache.ptr && entry->cache.ptr->blas.is_valid() && entry->cache.cached_rid_version == p_mesh_rid_version && entry->cache.cached_counter == p_surface_invalidation_counter &&
			entry->omm_serial == level_omm_serial && RD::get_singleton()->acceleration_structure_is_valid(entry->cache.ptr->blas)) {
		entry->cache.last_used_frame = current_frame;
		return entry->cache.ptr;
	}
	const bool replaces = entry->cache.ptr && entry->cache.ptr->blas.is_valid() && RD::get_singleton()->acceleration_structure_is_valid(entry->cache.ptr->blas);
	// The hierarchy's own count for level 0, halved a level: close enough to rank what waits.
	if (!replaces && !_admit_cached(entry->cache, _rt_surface_triangles(mesh_surface) >> MIN(p_level, 31u))) {
		// The nearest built level of the hierarchy stands in, else the mesh's own levels (the caller asks for those).
		for (uint32_t away = 1; away <= levels->level_count; away++) {
			for (const int64_t level : { int64_t(p_level) + away, int64_t(p_level) - away }) {
				RTDagLevelEntry *other = level > 0 && level <= int64_t(levels->level_count) ? dag_level_cache.getptr((uint64_t(p_cache_key) << 8) | uint64_t(level)) : nullptr;
				if (other && other->cache.ptr && other->cache.ptr->blas.is_valid() && other->cache.cached_rid_version == p_mesh_rid_version && other->cache.cached_counter == p_surface_invalidation_counter &&
						RD::get_singleton()->acceleration_structure_is_valid(other->cache.ptr->blas)) {
					other->cache.last_used_frame = current_frame;
					return other->cache.ptr;
				}
			}
		}
		return nullptr;
	}
	// Keeps the verdict that this level can't be a cluster BLAS (_free_dag_level() clears it): without it the next
	// instance at this level would try the cluster path again, fail, and free the plain BLAS this one just queued.
	_free_dag_level_plain(*entry);
	entry->cache.cached_counter = p_surface_invalidation_counter;
	entry->cache.cached_rid_version = p_mesh_rid_version;
	entry->cache.last_used_frame = current_frame;

	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RID dag_ib;
	uint32_t dag_index_count = 0;
	bool dag_16 = false;
	Vector<uint8_t> table;
	const uint32_t count = mesh_storage->mesh_surface_get_cluster_dag(mesh_surface, dag_ib, dag_index_count, dag_16, table);
	if (count == 0) {
		return nullptr;
	}
	// The cut's index ranges, merged where clusters are adjacent, copied on the GPU from the hierarchy's buffer.
	const float t = levels->threshold[p_level - 1];
	const uint32_t index_size = dag_16 ? 2 : 4;
	LocalVector<uint32_t> run_first;
	LocalVector<uint32_t> run_count;
	uint32_t index_count = 0;
	for (uint32_t i = 0; i < count; i++) {
		const uint8_t *row = table.ptr() + uint64_t(i) * RendererRD::MeshStorage::CLUSTER_ROW_SIZE;
		float errors[2];
		uint32_t range[2];
		memcpy(errors, row + 24 * sizeof(float), sizeof(errors));
		memcpy(range, row + 48, sizeof(range));
		if (!(errors[0] > t && (errors[1] < 0.0f || errors[1] <= t)) || range[1] == 0) {
			continue;
		}
		if (!run_first.is_empty() && run_first[run_first.size() - 1] + run_count[run_count.size() - 1] == range[0]) {
			run_count[run_count.size() - 1] += range[1];
		} else {
			run_first.push_back(range[0]);
			run_count.push_back(range[1]);
		}
		index_count += range[1];
	}
	if (index_count < 3) {
		return nullptr;
	}
	RD *rd = RD::get_singleton();
	entry->index_buffer = rd->index_buffer_create(index_count, dag_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, {}, false,
			RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	ERR_FAIL_COND_V(!entry->index_buffer.is_valid(), nullptr);
	rd->set_resource_name(entry->index_buffer, "RT cluster LOD level IB [" + itos(p_cache_key) + " L" + itos(p_level) + "]");
	uint32_t at = 0;
	for (uint32_t r = 0; r < run_first.size(); r++) {
		rd->buffer_copy(dag_ib, entry->index_buffer, uint64_t(run_first[r]) * index_size, uint64_t(at) * index_size, uint64_t(run_count[r]) * index_size);
		at += run_count[r];
	}
	entry->cache.ptr = memnew(RTSurfaceData);
	RTSurfaceData *surf_data = entry->cache.ptr;
	RD::AccelerationStructureGeometry as_geom;
	// The BLAS and hit shading read the cut in the mesh's own index format, which the hierarchy keeps.
	if (!_fill_surface_blas_geometry(mesh_surface, RID(), entry->index_buffer, false, surf_data, as_geom, 0, index_count / 3) ||
			surf_data->geometry.index_format != (dag_16 ? RT_INDEX_FORMAT_UINT16 : RT_INDEX_FORMAT_UINT32)) {
		_free_dag_level_plain(*entry);
		return nullptr;
	}
	// The hierarchy's micromap over this level's triangles: their int32 references copied run by run (a run covers
	// whole triangles), and the exact usage counts per subdivision level that the BLAS build requires.
	if (level_omm && level_omm->primitive_levels.size() == dag_index_count / 3) {
		entry->omm_index_buffer = rd->storage_buffer_create((index_count / 3) * sizeof(int32_t), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		if (entry->omm_index_buffer.is_valid()) {
			rd->set_resource_name(entry->omm_index_buffer, "RT OMM level index [" + itos(p_cache_key) + " L" + itos(p_level) + "]");
			uint32_t level_counts[13] = {};
			uint32_t tri_at = 0;
			for (uint32_t r = 0; r < run_first.size(); r++) {
				const uint32_t first_tri = run_first[r] / 3;
				const uint32_t tris = run_count[r] / 3;
				rd->buffer_copy(p_omm->index_buffer, entry->omm_index_buffer, uint64_t(first_tri) * sizeof(int32_t), uint64_t(tri_at) * sizeof(int32_t), uint64_t(tris) * sizeof(int32_t));
				for (uint32_t t = first_tri; t < first_tri + tris; t++) {
					const uint8_t level = level_omm->primitive_levels[t];
					if (level > 0 && level <= 12) {
						level_counts[level]++;
					}
				}
				tri_at += tris;
			}
			as_geom.geometry.triangles.micromap = p_omm->micromap;
			as_geom.geometry.triangles.micromap_index_buffer = entry->omm_index_buffer;
			as_geom.geometry.triangles.micromap_index_offset = 0;
			for (uint32_t level = 1; level <= 12; level++) {
				if (level_counts[level] > 0) {
					RD::MicromapUsage usage;
					usage.count = level_counts[level];
					usage.subdivision_level = level;
					as_geom.geometry.triangles.micromap_usages.push_back(usage);
				}
			}
			entry->omm_serial = level_omm_serial;
		}
	}
	static const bool print_lod_stats = OS::get_singleton()->has_environment("BERLENGA_CLUSTER_LOD_STATS");
	if (print_lod_stats) {
		print_line(vformat("CLUSTER_LOD_STATIC_BUILD key=%d level=%d triangles=%d runs=%d omm=%d", p_cache_key, p_level, index_count / 3, run_first.size(), entry->omm_serial != 0 ? 1 : 0));
	}
	const String name = "RT BLAS [" + itos(p_cache_key) + " cluster LOD " + itos(p_level) + "]";
	_assign_compression_transforms(blas_transform_pool, &surf_data->geometry, &as_geom, &surf_data->blas_transform, 1);
	surf_data->blas = _create_blas({ &as_geom, 1 }, false, false, name, r_dirty_blas_list);
	if (!surf_data->blas.is_valid()) {
		_free_dag_level_plain(*entry);
		return nullptr;
	}
	return surf_data;
}

// Frees the static surfaces no instance traced for a while (a captured surface's bare mesh once its capture lands,
// a mesh that left the view, a freed mesh), a few chunks a frame. A surface traced again is rebuilt from the same
// mesh, so it traces the same. Persistent slots keep tracing a BLAS without touching its entry, so those stay.
void RenderRaytracing::_evict_surfaces(uint32_t p_frame) {
	const uint32_t SURFACE_TTL = _idle_frames_kept(120); // Frames a surface stays after its last use.
	static const uint32_t CHUNKS_PER_FRAME = 64;
	// A captured surface traced its bare mesh until the capture landed: free that BLAS as soon as no instance traced
	// it in the last frame, instead of after the TTL.
	LocalVector<uint32_t> settled;
	for (const uint32_t key : captured_surface_keys) {
		RTCacheEntry *entry = _find_surface_cache_entry(key);
		if (!entry || !entry->ptr) {
			settled.push_back(key);
			continue;
		}
		if (p_frame - entry->last_used_frame < 2 || (entry->ptr->blas.is_valid() && _persistent_blas_referenced(entry->ptr->blas))) {
			continue; // Traced bare by another instance, or held by a persistent slot.
		}
		_free_blas_resources(blas_transform_pool, entry->ptr->blas, &entry->ptr->blas_transform, 1);
		memdelete(entry->ptr);
		*entry = RTCacheEntry();
		settled.push_back(key);
	}
	for (const uint32_t key : settled) {
		captured_surface_keys.erase(key);
	}
	const uint32_t chunk_count = surface_chunks.size();
	if (chunk_count == 0) {
		return;
	}
	for (uint32_t n = 0; n < MIN(CHUNKS_PER_FRAME, chunk_count); n++) {
		if (surface_evict_cursor >= chunk_count) {
			surface_evict_cursor = 0;
		}
		RTCacheEntry *chunk = surface_chunks[surface_evict_cursor++];
		if (!chunk) {
			continue;
		}
		for (uint32_t i = 0; i < RT_CACHE_CHUNK_SIZE; i++) {
			RTCacheEntry &entry = chunk[i];
			if (!entry.ptr || entry.last_used_frame == 0 || p_frame - entry.last_used_frame <= SURFACE_TTL) {
				continue;
			}
			if (entry.ptr->blas.is_valid() && _persistent_blas_referenced(entry.ptr->blas)) {
				continue;
			}
			_free_blas_resources(blas_transform_pool, entry.ptr->blas, &entry.ptr->blas_transform, 1);
			memdelete(entry.ptr);
			entry = RTCacheEntry();
		}
	}
}

// Frees the LOD levels no instance traced for a while.
void RenderRaytracing::_evict_surface_lods(uint32_t p_frame) {
	const uint32_t LOD_TTL = _idle_frames_kept(120); // Frames a level stays after its last use.
	LocalVector<uint64_t> expired;
	for (KeyValue<uint64_t, RTCacheEntry> &kv : surface_lod_cache) {
		// Persistent slots (expanded MultiMesh records at their own level) trace a level without touching its entry.
		if (p_frame - kv.value.last_used_frame > LOD_TTL && !(kv.value.ptr && kv.value.ptr->blas.is_valid() && _persistent_blas_referenced(kv.value.ptr->blas))) {
			expired.push_back(kv.key);
		}
	}
	for (uint64_t key : expired) {
		RTCacheEntry &entry = surface_lod_cache[key];
		if (entry.ptr) {
			_free_blas_resources(blas_transform_pool, entry.ptr->blas, &entry.ptr->blas_transform, 1);
			memdelete(entry.ptr);
		}
		surface_lod_cache.erase(key);
	}
	expired.clear();
	for (KeyValue<uint64_t, RTBoneGroupSet> &kv : bone_group_sets) {
		if (p_frame - kv.value.last_used_frame > LOD_TTL) {
			expired.push_back(kv.key);
		}
	}
	for (uint64_t key : expired) {
		_free_bone_group_set(bone_group_sets[key]);
		bone_group_sets.erase(key);
	}
	expired.clear();
	for (KeyValue<uint64_t, RTDagLevelEntry> &kv : dag_level_cache) {
		// Persistent slots trace cached levels the same way, plain or cluster BLASes.
		const RTDagLevelEntry &e = kv.value;
		const bool held = (e.cache.ptr && e.cache.ptr->blas.is_valid() && _persistent_blas_referenced(e.cache.ptr->blas)) ||
				(e.cluster_ptr && e.cluster_ptr->blas.is_valid() && _persistent_blas_referenced(e.cluster_ptr->blas));
		if (p_frame - e.cache.last_used_frame > LOD_TTL && !held) {
			expired.push_back(kv.key);
		}
	}
	for (uint64_t key : expired) {
		_free_dag_level(dag_level_cache[key]);
		dag_level_cache.erase(key);
	}
}

// ---------------------------------------------------------------------------
// Deformed surface processing
// ---------------------------------------------------------------------------

RTSurfaceData *RenderRaytracing::process_deformed_surface(
		void *p_mesh_surface,
		const RTDeformedGeometrySource &p_source,
		LocalVector<RID> &r_dirty_blas_list,
		LocalVector<RID> &r_dirty_blas_update_list) {
	ERR_FAIL_NULL_V(p_source.cache_handle, nullptr);
	if (!p_source.is_deformed()) {
		return nullptr;
	}

	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();

	// Compute the deformed VB layout.
	uint64_t fmt = mesh_storage->mesh_surface_get_format(p_mesh_surface);
	uint32_t vertex_count = mesh_storage->mesh_surface_get_vertex_count(p_mesh_surface);
	bool is_2d = fmt & RSE::ARRAY_FLAG_USE_2D_VERTICES;
	bool has_n = fmt & RSE::ARRAY_FORMAT_NORMAL;
	bool has_t = fmt & RSE::ARRAY_FORMAT_TANGENT;
	uint32_t position_stride = is_2d ? (uint32_t)sizeof(float) * 2u : (uint32_t)sizeof(float) * 3u;
	uint32_t tbn_section_per_vertex = has_n ? (has_t ? 8u : 4u) : 0u;
	uint32_t per_vertex_bytes = position_stride + tbn_section_per_vertex;
	// A capture with vertex() inputs carries a second block of the same layout (RTVertexCapture::Layout::has_rest).
	const bool has_rest = p_source.captured && p_source.has_rest && !is_2d;
	uint32_t block_size = per_vertex_bytes * vertex_count;
	uint32_t full_size = block_size * (has_rest ? 2u : 1u);
	// A dice mesh's points have no previous positions: the buffer for them holds its triangles' base triangles.
	const RID triangle_bases = p_source.dice_surface && dicer ? dicer->get_triangle_bases(p_mesh_surface) : RID();
	const uint32_t pos_size = triangle_bases.is_valid() ? mesh_storage->mesh_surface_get_index_count(p_mesh_surface) / 3u * 4u : position_stride * vertex_count;

	if (vertex_count == 0 || full_size == 0) {
		return nullptr;
	}

	uint32_t current_frame = RSG::rasterizer->get_frame_number();
	const uint64_t buffer_id = p_source.captured ? 0 : p_source.current_vb.get_id();

	RTDeformedCacheEntry *entry_ptr = _access_deformed_slot(*p_source.cache_handle);
	ERR_FAIL_NULL_V(entry_ptr, nullptr);
	RTDeformedCacheEntry &entry = *entry_ptr;

	bool layout_changed = entry.cached_vertex_count != vertex_count || entry.cached_full_size != full_size;
	bool data_changed = layout_changed ||
			entry.cached_change_stamp != p_source.change_stamp ||
			entry.cached_buffer_id != buffer_id;
	// Swept spheres read their strips' own index layout, so they keep the full mesh.
	const uint32_t lod = p_source.swept_spheres ? 0u : p_source.lod;
	// A micromap is LOD 0's and the classic BLAS's alone (cluster templates take theirs in RTClusters).
	RTOmmEntry *omm = (lod == 0 && !p_source.swept_spheres) ? p_source.omm : nullptr;
	const uint64_t omm_serial = omm ? omm->serial : 0;
	bool needs_new_blas = !entry.ptr || !entry.blas_built_once || layout_changed ||
			entry.cached_key_version != p_source.cache_version ||
			entry.cached_surface_counter != p_source.surface_counter || entry.cached_lod != lod ||
			entry.cached_omm_serial != omm_serial || entry.cached_rebuild_only != p_source.rebuild_only ||
			// RD frees a BLAS with the micromap it carries, when the micromap goes unused.
			(entry.cached_omm_serial != 0 && entry.ptr->blas.is_valid() && !rd->acceleration_structure_is_valid(entry.ptr->blas));

	BitField<RD::BufferCreationBits> owned_full_flags = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT |
			RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT;
	BitField<RD::BufferCreationBits> prev_flags = RD::BUFFER_CREATION_AS_STORAGE_BIT |
			RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT;

	// Swept spheres read the positions in a compute pass: the owned copy is then a storage buffer too.
	if (p_source.swept_spheres) {
		owned_full_flags.set_flag(RD::BUFFER_CREATION_AS_STORAGE_BIT);
		if (!entry.owned_vb_storage) {
			entry.owned_vb_full_capacity = 0;
		}
	}
	// Reallocate owned storage if the surface grew.
	if (entry.owned_vb_full_capacity < full_size) {
		if (entry.ptr && (entry.cluster_instance || entry.dice_cluster)) {
			entry.ptr->blas = RID(); // The cluster BLAS's view (RTClusters) or the dicer's; its next use reads the new copy.
			entry.blas_built_once = false;
		} else if (entry.ptr && entry.ptr->blas.is_valid()) {
			_free_rid_if_valid(entry.ptr->blas);
			entry.blas_built_once = false;
		}
		_free_rid_if_valid(entry.owned_vb_full);
		entry.owned_vb_full = rd->vertex_buffer_create(full_size, Span<uint8_t>(), owned_full_flags);
		ERR_FAIL_COND_V(!entry.owned_vb_full.is_valid(), nullptr);
		entry.owned_vb_full_capacity = full_size;
		entry.owned_vb_storage = p_source.swept_spheres;
		rd->set_resource_name(entry.owned_vb_full, "RT deformed owned VB [" + itos(p_source.cache_key) + "]");
		entry.prev_pos_seeded = false;
		needs_new_blas = true;
	}
	if (entry.diced != triangle_bases.is_valid()) {
		entry.diced = triangle_bases.is_valid();
		entry.prev_pos_seeded = false;
	}
	if (entry.prev_pos_vb_capacity < pos_size) {
		_free_rid_if_valid(entry.prev_pos_vb);
		entry.prev_pos_vb = rd->storage_buffer_create(pos_size, Vector<uint8_t>(), 0, prev_flags);
		ERR_FAIL_COND_V(!entry.prev_pos_vb.is_valid(), nullptr);
		entry.prev_pos_vb_address = rd->buffer_get_device_address(entry.prev_pos_vb);
		entry.prev_pos_vb_capacity = pos_size;
		rd->set_resource_name(entry.prev_pos_vb, "RT deformed prev pos VB [" + itos(p_source.cache_key) + "]");
		entry.prev_pos_seeded = false;
	}

	if (layout_changed) {
		// A mesh of another size in buffers that are large enough: the old copy's positions belong to other vertices.
		entry.prev_pos_seeded = false;
	}

	// The previous-position snapshot runs once per frame, even when the same surface is visible from multiple viewports.
	RTFrameTouch touch(entry.last_used_frame, current_frame);
	if (touch.is_first() && entry.prev_pos_seeded && !entry.prev_pos_current) {
		rd->buffer_copy(entry.owned_vb_full, entry.prev_pos_vb, 0, 0, pos_size);
		entry.prev_pos_current = true;
	}
	// Any touch with new data copies it: the BLAS refit queued below reads owned_vb_full.
	if (data_changed || !entry.prev_pos_seeded) {
		ERR_FAIL_COND_V_MSG(!p_source.current_vb.is_valid(), nullptr, "Captured surface has new data but no capture recorded this view.");
		rd->buffer_copy(p_source.current_vb, entry.owned_vb_full, p_source.current_vb_offset, 0, full_size);
		entry.prev_pos_current = false;
	}
	if (p_source.dice_surface && data_changed) {
		// A dice mesh's points are new every capture: no point has a previous position of its own, so the surface
		// moves with its instance only. Its indices are new too.
		entry.prev_pos_seeded = false;
		if (!needs_new_blas && entry.owned_ib.is_valid()) {
			_copy_deformed_indices(p_mesh_surface, vertex_count, p_source.cache_key, entry, lod);
		}
	}
	if (!entry.prev_pos_seeded) {
		// Seed prev = current so motion vectors are zero on the first frame.
		rd->buffer_copy(entry.diced ? triangle_bases : entry.owned_vb_full, entry.prev_pos_vb, 0, 0, pos_size);
		entry.prev_pos_seeded = true;
		entry.prev_pos_current = true;
	}

	// A cluster BLAS, so no BLAS build or refit is queued and nothing waits for the update budget. A dice mesh's
	// (RTDisplacementDicer::get_cluster_blas()) is instantiated from the tessellation patterns' templates over
	// owned_vb_full every frame by the dicer; any other surface's (RTClusters) is rebuilt from owned_vb_full every frame
	// by the flush before the TLAS build. A dice mesh's topology changes every capture, so RTClusters never takes it.
	const bool was_cluster = entry.cluster_instance != nullptr || entry.dice_cluster;
	RID cluster_blas;
	RTClusterLod cluster_lod;
	bool dice_cluster = false;
	if (p_source.dice_surface && dicer && !is_2d) {
		cluster_blas = dicer->get_cluster_blas(p_mesh_surface, entry.owned_vb_full);
		dice_cluster = cluster_blas.is_valid();
	} else if (clusters.is_enabled() && !is_2d && !(p_source.swept_spheres && lss_enabled)) {
		RTClusterOmm cluster_omm;
		if (omm && omm->built_frame < rd->get_frames_drawn()) {
			cluster_omm.serial = omm->serial;
			cluster_omm.micromap = omm->micromap;
			cluster_omm.index_buffer = omm->index_buffer;
		}
		cluster_lod.view = p_source.cluster_lod_view;
		cluster_lod.transform = p_source.cluster_lod_transform;
		// Template builds read micromaps by address, untracked: only one built in an earlier frame.
		RTClusterOmm hierarchy_omm;
		if (p_source.omm_hierarchy && p_source.omm_hierarchy->built_frame < rd->get_frames_drawn()) {
			hierarchy_omm.serial = p_source.omm_hierarchy->serial;
			hierarchy_omm.micromap = p_source.omm_hierarchy->micromap;
			hierarchy_omm.index_buffer = p_source.omm_hierarchy->index_buffer;
		}
		cluster_blas = clusters.use(entry.cluster_instance, p_mesh_surface, lod, entry.owned_vb_full, vertex_count, 1, cluster_omm.serial ? &cluster_omm : nullptr, p_source.swept_spheres ? nullptr : &cluster_lod, hierarchy_omm.serial ? &hierarchy_omm : nullptr);
	}
	if (dice_cluster && entry.cluster_instance) {
		if (entry.ptr) {
			entry.ptr->blas = RID(); // The RTClusters view it traced before.
		}
		clusters.release(entry.cluster_instance);
		needs_new_blas = true;
	}
	if (dice_cluster != entry.dice_cluster) {
		needs_new_blas = true; // The other kind of cluster BLAS.
	}
	// Hit shading reads the triangles the cluster IDs index: the hierarchy's while the copy traces it.
	if (cluster_blas.is_valid() && entry.cached_cluster_dag != cluster_lod.dag_index_buffer) {
		needs_new_blas = true;
	}
	if (was_cluster && !cluster_blas.is_valid()) {
		// Back to a plain BLAS.
		if (entry.cluster_instance) {
			clusters.release(entry.cluster_instance);
		}
		if (entry.ptr) {
			entry.ptr->blas = RID();
		}
		entry.blas_built_once = false;
		needs_new_blas = true;
	}
	entry.dice_cluster = dice_cluster;

	if (cluster_blas.is_valid()) {
		if (!entry.ptr) {
			entry.ptr = memnew(RTSurfaceData);
		}
		if (!was_cluster) {
			if (entry.ptr->blas.is_valid() && !rd->acceleration_structure_is_valid(entry.ptr->blas)) {
				entry.ptr->blas = RID(); // Freed with the opacity micromap it carried.
			}
			_free_rid_if_valid(entry.ptr->blas); // A plain BLAS.
			_free_rid_if_valid(entry.lss_points);
			_free_rid_if_valid(entry.lss_segments);
			needs_new_blas = true;
		}
		if (needs_new_blas) {
			cache_misses++;
			// The geometry entry and its buffer addresses as for a plain BLAS: hit shading reads the same rows. A cluster
			// LOD hierarchy's indices aren't a mesh buffer: the copy takes them.
			_copy_deformed_indices(p_mesh_surface, vertex_count, p_source.cache_key, entry, lod, cluster_lod.dag_index_buffer, cluster_lod.dag_index_count);
			entry.cached_lod = lod;
			entry.cached_omm_serial = omm_serial; // The templates carry it, not this entry.
			entry.cached_rebuild_only = p_source.rebuild_only;
			entry.cached_cluster_dag = cluster_lod.dag_index_buffer;
			blas_transform_pool.release(entry.ptr->blas_transform);
			RD::AccelerationStructureGeometry unused;
			_fill_surface_blas_geometry(p_mesh_surface, entry.owned_vb_full, entry.owned_ib, true, entry.ptr, unused, lod);
			if (cluster_lod.dag_index_buffer.is_valid()) {
				// Emissive light sampling picks among the full-detail triangles at the hierarchy's start.
				entry.ptr->geometry.primitive_count = cluster_lod.dag_full_triangles;
				entry.ptr->geometry.emissive_triangles_address = 0;
			}
		} else if (data_changed) {
			cache_misses++;
		} else {
			cache_hits++;
		}
		entry.ptr->blas = cluster_blas;
		entry.blas_built_once = true;
		// Hit-based streaming: hits on this copy report their groups (by the index buffer the hit shader reads).
		if (cluster_lod.hit_template != nullptr && cluster_lod.dag_index_buffer.is_valid()) {
			entry.ptr->geometry.flags |= RT_GEOM_FLAG_STREAMED_HIERARCHY;
			clusters.register_streamed_geometry(entry.ptr->geometry.index_buffer_address, cluster_lod);
		} else {
			entry.ptr->geometry.flags &= ~uint32_t(RT_GEOM_FLAG_STREAMED_HIERARCHY);
		}
	} else if (needs_new_blas) {
		cache_misses++;
		if (!entry.ptr) {
			entry.ptr = memnew(RTSurfaceData);
		}
		if (entry.ptr->blas.is_valid() && !rd->acceleration_structure_is_valid(entry.ptr->blas)) {
			entry.ptr->blas = RID(); // Freed with the opacity micromap it carried.
		}
		_free_rid_if_valid(entry.ptr->blas);
		_copy_deformed_indices(p_mesh_surface, vertex_count, p_source.cache_key, entry, lod);
		entry.cached_lod = lod;
		entry.cached_cluster_dag = RID();
		entry.lss_checked = false;
		if (!(p_source.swept_spheres && lss_enabled && _populate_swept_spheres_blas(p_mesh_surface, vertex_count, p_source.cache_key, p_source.rebuild_only, entry, r_dirty_blas_list))) {
			_free_rid_if_valid(entry.lss_points);
			_free_rid_if_valid(entry.lss_segments);
			_populate_surface_blas(p_mesh_surface, entry.owned_vb_full, entry.owned_ib, true, _rt_deformed_prefers_fast_build(p_source.rebuilds_only), !p_source.rebuild_only,
					static_cast<uint32_t>(p_source.cache_key), entry.ptr, r_dirty_blas_list, lod, omm);
		}
		entry.cached_omm_serial = omm_serial;
		entry.cached_rebuild_only = p_source.rebuild_only;
		entry.blas_built_once = entry.ptr->blas.is_valid();
	} else if (data_changed) {
		cache_misses++;
		if (entry.lss_points.is_valid()) {
			_update_swept_sphere_points(entry);
		}
		// Rewriting the BLAS in place is only ordered after earlier traces of the frame by the owned_vb_full copy above.
		LocalVector<RID> &queue = (p_source.force_rebuild || p_source.rebuild_only) ? r_dirty_blas_list : r_dirty_blas_update_list;
		queue.push_back(entry.ptr->blas);
	} else {
		cache_hits++;
	}

	if (entry.ptr && entry.ptr->blas.is_valid()) {
		const uint32_t kept_flags = entry.ptr->geometry.flags & ~uint32_t(RT_GEOM_FLAG_CAPTURED | RT_GEOM_FLAG_REST | RT_GEOM_FLAG_DICED);
		entry.ptr->geometry.flags = kept_flags | RT_GEOM_FLAG_DEFORMED | (p_source.captured ? uint32_t(RT_GEOM_FLAG_CAPTURED) : 0u) |
				(has_rest ? uint32_t(RT_GEOM_FLAG_REST) : 0u) | (entry.diced ? uint32_t(RT_GEOM_FLAG_DICED) : 0u);
		entry.ptr->geometry.rest_byte_offset = has_rest ? block_size : RT_OFFSET_NONE;
		const uint64_t prev_addr = _rt_buffer_address(entry.prev_pos_vb, entry.prev_pos_vb_address, entry.ptr->sources.prev_vertex);
		entry.ptr->geometry.prev_vertex_buffer_address_lo = static_cast<uint32_t>(prev_addr & 0xFFFFFFFFULL);
		entry.ptr->geometry.prev_vertex_buffer_address_hi = static_cast<uint32_t>(prev_addr >> 32);
	}

	entry.cached_change_stamp = p_source.change_stamp;
	entry.cached_key_version = p_source.cache_version;
	entry.cached_surface_counter = p_source.surface_counter;
	entry.cached_buffer_id = buffer_id;
	entry.cached_vertex_count = vertex_count;
	entry.cached_full_size = full_size;
	touch.commit();

	return entry.ptr;
}

// Linear swept spheres of a strand surface: when its triangles are two crossed strips per strand point, as
// PhysXHair3D draws them (four vertices a point, the first strip's two sides first; per segment the first
// strip's two triangles, then the second's), segment j becomes one tube from point a/4 to the next, a its
// first index. The shaders read a hit's attributes on the first strip (rt_lss_triangle). False, leaving
// the entry without points, when the layout differs: the caller then builds triangles.
bool RenderRaytracing::_populate_swept_spheres_blas(void *p_mesh_surface, uint32_t p_vertex_count, uint64_t p_cache_key, bool p_rebuild_only, RTDeformedCacheEntry &r_entry, LocalVector<RID> &r_dirty_blas_list) {
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID index_source = mesh_storage->mesh_surface_get_index_buffer(p_mesh_surface);
	const uint32_t index_count = index_source.is_valid() ? mesh_storage->mesh_surface_get_index_count(p_mesh_surface) : 0;
	if (!r_entry.owned_vb_storage || index_count == 0 || index_count % 12u != 0 || p_vertex_count % 4u != 0 || p_vertex_count < 8) {
		return false;
	}
	const uint32_t point_count = p_vertex_count / 4u;
	const uint32_t segment_count = index_count / 12u;

	if (!r_entry.lss_checked || r_entry.lss_point_count != point_count || r_entry.lss_segment_count != segment_count || !r_entry.lss_segments.is_valid()) {
		// Read once per rebuild of the surface (a stall), never per frame.
		r_entry.lss_checked = true;
		_free_rid_if_valid(r_entry.lss_points);
		_free_rid_if_valid(r_entry.lss_segments);
		r_entry.lss_point_count = 0;
		r_entry.lss_segment_count = 0;
		const bool is_16bit = p_vertex_count <= 65536;
		const Vector<uint8_t> bytes = rd->buffer_get_data(index_source, 0, index_count * (is_16bit ? 2u : 4u));
		if (bytes.size() < int64_t(index_count * (is_16bit ? 2u : 4u))) {
			return false;
		}
		const uint16_t *i16 = (const uint16_t *)bytes.ptr();
		const uint32_t *i32 = (const uint32_t *)bytes.ptr();
		static const uint32_t pattern[12] = { 0, 1, 4, 1, 5, 4, 2, 3, 6, 3, 7, 6 };
		Vector<uint32_t> segments;
		segments.resize(segment_count);
		uint32_t *seg = segments.ptrw();
		for (uint32_t j = 0; j < segment_count; j++) {
			const uint32_t base = j * 12u;
			const uint32_t a = is_16bit ? i16[base] : i32[base];
			if (a % 4u != 0 || a + 7u >= p_vertex_count) {
				return false;
			}
			for (uint32_t k = 1; k < 12; k++) {
				const uint32_t v = is_16bit ? i16[base + k] : i32[base + k];
				if (v != a + pattern[k]) {
					return false;
				}
			}
			seg[j] = a / 4u;
		}
		const BitField<RD::BufferCreationBits> input_flags = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT;
		r_entry.lss_segments = rd->storage_buffer_create(segment_count * 4u, segments.to_byte_array(), 0, input_flags);
		r_entry.lss_points = rd->storage_buffer_create(point_count * 16u, Vector<uint8_t>(), 0, input_flags);
		if (!r_entry.lss_segments.is_valid() || !r_entry.lss_points.is_valid()) {
			_free_rid_if_valid(r_entry.lss_points);
			_free_rid_if_valid(r_entry.lss_segments);
			return false;
		}
		rd->set_resource_name(r_entry.lss_segments, "RT swept sphere segments [" + itos(p_cache_key) + "]");
		rd->set_resource_name(r_entry.lss_points, "RT swept sphere points [" + itos(p_cache_key) + "]");
		r_entry.lss_point_count = point_count;
		r_entry.lss_segment_count = segment_count;
	}

	// The geometry entry and its buffer addresses as for triangles: the shaders fetch every attribute from them.
	RTSurfaceData *surf_data = r_entry.ptr;
	blas_transform_pool.release(surf_data->blas_transform);
	RD::AccelerationStructureGeometry triangles;
	if (!_fill_surface_blas_geometry(p_mesh_surface, r_entry.owned_vb_full, r_entry.owned_ib, true, surf_data, triangles, 0)) {
		return false;
	}
	_update_swept_sphere_points(r_entry);

	RD::AccelerationStructureGeometry geometry;
	geometry.type = RD::AccelerationStructureGeometry::TYPE_LINEAR_SWEPT_SPHERES;
	geometry.flags = triangles.flags;
	geometry.geometry.swept_spheres.buffer = r_entry.lss_points;
	geometry.geometry.swept_spheres.stride = 16;
	geometry.geometry.swept_spheres.point_count = r_entry.lss_point_count;
	geometry.geometry.swept_spheres.index_buffer = r_entry.lss_segments;
	geometry.geometry.swept_spheres.segment_count = r_entry.lss_segment_count;
	surf_data->blas = _create_blas({ &geometry, 1 }, true, !p_rebuild_only, "RT BLAS swept spheres [" + itos(p_cache_key) + "]", r_dirty_blas_list);
	return surf_data->blas.is_valid();
}

// Writes each point's tube (centre, radius) from the entry's copy of the capture.
void RenderRaytracing::_update_swept_sphere_points(RTDeformedCacheEntry &r_entry) {
	RD *rd = RD::get_singleton();
	Vector<RD::Uniform> uniforms;
	{
		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, r_entry.owned_vb_full);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, r_entry.lss_points);
		uniforms.push_back(u);
	}
	RID uniform_set = rd->uniform_set_create(uniforms, lss_shader.version_shader, 0, /*p_linear_pool=*/true);
	ERR_FAIL_COND(!uniform_set.is_valid());
	const uint32_t push[4] = { r_entry.lss_point_count, 0, 0, 0 };
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, lss_shader.pipeline);
	rd->compute_list_bind_uniform_set(list, uniform_set, 0);
	rd->compute_list_set_push_constant(list, push, sizeof(push));
	rd->compute_list_dispatch_threads(list, r_entry.lss_point_count, 1, 1);
	rd->compute_list_end();
	rd->free_rid(uniform_set);
}

// The invalidation counter of a mesh surface as an instance draws it: moved vertices are no change of the surface where
// the mesh instance has them in buffers of its own (its last change tells of those).
static uint32_t _rt_surface_counter(RID p_mesh_instance, void *p_mesh_surface, uint32_t p_surface_index) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const bool own_vertices = p_mesh_instance.is_valid() && mesh_storage->mesh_instance_get_vertex_buffer(p_mesh_instance, p_surface_index).is_valid();
	return own_vertices ? mesh_storage->mesh_surface_get_rt_content_counter(p_mesh_surface) : mesh_storage->mesh_surface_get_rt_invalidation_counter(p_mesh_surface);
}

// Vertex buffer of a mesh instance surface (skinned, blend shapes, vertices the CPU moves); `current_vb` is invalid when the surface isn't deformed.
static RTDeformedGeometrySource _rt_mesh_instance_source(RID p_mesh_instance, uint32_t p_surface_index) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RTDeformedGeometrySource src;
	src.current_vb = mesh_storage->mesh_instance_get_vertex_buffer(p_mesh_instance, p_surface_index);
	src.prev_vb = mesh_storage->mesh_instance_get_prev_vertex_buffer(p_mesh_instance, p_surface_index);
	src.change_stamp = mesh_storage->mesh_instance_get_last_change(p_mesh_instance, p_surface_index);
	const uint64_t mi_id = p_mesh_instance.get_id();
	const uint32_t mi_index = static_cast<uint32_t>(mi_id & 0xFFFFFFFFULL);
	src.cache_version = static_cast<uint32_t>(mi_id >> 32);
	src.cache_key = (static_cast<uint64_t>(mi_index) << 16) | (p_surface_index & 0xFFFFu);
	return src;
}

// ---------------------------------------------------------------------------
// Vertex capture
// ---------------------------------------------------------------------------

// Capture layout of one instance of a mesh surface; empty (zero vertices) when the surface can't be captured.
static RTVertexCapture::Layout _rt_capture_layout(void *p_mesh_surface) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const uint64_t format = mesh_storage->mesh_surface_get_format(p_mesh_surface);
	RTVertexCapture::Layout layout;
	if (format & RSE::ARRAY_FLAG_USE_2D_VERTICES) {
		return layout;
	}
	layout.vertex_count = mesh_storage->mesh_surface_get_vertex_count(p_mesh_surface);
	layout.has_normal = format & RSE::ARRAY_FORMAT_NORMAL;
	layout.has_tangent = format & RSE::ARRAY_FORMAT_TANGENT;
	return layout;
}

static _FORCE_INLINE_ uint64_t _rt_fmix64(uint64_t p_h) {
	p_h ^= p_h >> 33;
	p_h *= 0xFF51AFD7ED558CCDull;
	p_h ^= p_h >> 33;
	p_h *= 0xC4CEB9FE1A85EC53ull;
	return p_h ^ (p_h >> 33);
}

// 64-bit change stamp in one pass over 8-byte words; stamps only compare within a run, never persist.
static uint64_t _rt_hash_bytes(const void *p_data, size_t p_size) {
	constexpr uint64_t K = 0x9E3779B97F4A7C15ull;
	const uint8_t *bytes = static_cast<const uint8_t *>(p_data);
	uint64_t h = K ^ p_size;
	size_t i = 0;
	for (; i + sizeof(uint64_t) <= p_size; i += sizeof(uint64_t)) {
		uint64_t word;
		memcpy(&word, bytes + i, sizeof(word));
		h = (h ^ _rt_fmix64(word)) * K;
	}
	if (i < p_size) {
		uint64_t word = 0;
		memcpy(&word, bytes + i, p_size - i);
		h = (h ^ _rt_fmix64(word)) * K;
	}
	return _rt_fmix64(h);
}

static RTVertexCapture::GlobalUniformValue _rt_global_uniform_value(const StringName &p_name) {
	const RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	// The texture and its content version: a global sampler rewritten in place recaptures as one swapped.
	const RID texture = material_storage->global_shader_uniform_get_texture(p_name);
	const uint64_t version = RendererRD::TextureStorage::get_singleton()->texture_get_content_version(texture);
	return RTVertexCapture::GlobalUniformValue{ material_storage->global_shader_uniform_get_values(p_name), texture.get_id() ^ (version * 0x9E3779B97F4A7C15ull) };
}

// global_uniforms_stamp of p_traits this frame for a surface within p_bounds (world space). The stamps are computed
// once per shader and scratch.
static uint64_t _rt_capture_global_uniforms(RTPlanScratch &r_scratch, const RTVertexCapture::ShaderTraits &p_traits, uint64_t p_frame, const AABB &p_bounds) {
	if (r_scratch.global_uniform_stamps_frame != p_frame) {
		r_scratch.global_uniform_stamps_frame = p_frame;
		r_scratch.global_uniform_stamps.clear();
	}
	for (const RTPlanScratch::GlobalUniformStamps &stamps : r_scratch.global_uniform_stamps) {
		if (stamps.traits == &p_traits) {
			return RTVertexCapture::global_region_stamp(stamps.stamp, stamps.regions, p_bounds);
		}
	}
	const RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RTPlanScratch::GlobalUniformStamps stamps;
	stamps.traits = &p_traits;
	Vector<StringName> everywhere;
	LocalVector<Vector<StringName>> regional; // As stamps.regions.
	for (const StringName &name : p_traits.dependencies.global_uniforms) {
		const Rect2 *region = material_storage->global_shader_uniform_get_region(name);
		if (!region) {
			everywhere.push_back(name);
			continue;
		}
		uint32_t at = 0;
		while (at < stamps.regions.size() && stamps.regions[at].region != *region) {
			at++;
		}
		if (at == stamps.regions.size()) {
			stamps.regions.push_back({ *region, 0 });
			regional.push_back(Vector<StringName>());
		}
		regional[at].push_back(name);
	}
	stamps.stamp = RTVertexCapture::global_uniforms_stamp(everywhere, _rt_global_uniform_value);
	for (uint32_t i = 0; i < regional.size(); i++) {
		stamps.regions[i].stamp = RTVertexCapture::global_uniforms_stamp(regional[i], _rt_global_uniform_value);
	}
	r_scratch.global_uniform_stamps.push_back(stamps);
	return RTVertexCapture::global_region_stamp(stamps.stamp, stamps.regions, p_bounds);
}

// Stamps of the inputs p_dependencies name; the others stay 0. p_view holds the per-view fields, p_kept the inputs of the
// entry's kept capture, p_instances the change stamp of the instance records vertex() reads (0 for meshes).
RTVertexCapture::Stamps RenderRaytracing::_capture_inputs(RTPlanScratch &r_scratch, const void *p_surface_cache, uint32_t p_dependencies, const RTVertexCapture::Stamps &p_view, const RTVertexCapture::Stamps &p_kept, const RTVertexCapture::Layout &p_layout, uint64_t p_instances) {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surface_cache);
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst = surf->owner;
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RTVertexCapture::Stamps stamps;
	stamps.mode_version = p_view.mode_version;
	stamps.frame = p_view.frame;
	stamps.instances = p_instances;
	stamps.instance_uniforms_version = p_view.instance_uniforms_version;
	if (p_dependencies & RTVertexCapture::DEP_GLOBAL_UNIFORMS) {
		stamps.global_uniforms = _rt_capture_global_uniforms(r_scratch, surf->shader->rt_capture, p_view.frame, inst->transformed_aabb);
	}
	if (p_dependencies & RTVertexCapture::DEP_CAMERA) {
		stamps.camera = p_view.camera;
	}
	if (p_dependencies & RTVertexCapture::DEP_MODEL_TRANSFORM) {
		stamps.model_transform = _rt_hash_bytes(&inst->transform, sizeof(Transform3D));
	}
	if ((p_dependencies & RTVertexCapture::DEP_INSTANCE_UNIFORMS) && inst->shader_uniforms_offset >= 0) {
		const Span<const float> values = material_storage->global_shader_uniforms_get_values();
		const uint64_t first = uint64_t(inst->shader_uniforms_offset) * 4;
		const uint64_t count = ShaderLanguage::MAX_INSTANCE_UNIFORM_INDICES * 4;
		// A kept stamp of 0 was never hashed (the dependency is new), so it can't be reused.
		const bool reuse = p_kept.instance_uniforms != 0 && p_kept.instance_uniforms_version == p_view.instance_uniforms_version;
		if (first + count <= values.size()) {
			stamps.instance_uniforms = reuse ? p_kept.instance_uniforms : _rt_hash_bytes(values.ptr() + first, count * sizeof(float));
		}
	}
	if (p_dependencies & RTVertexCapture::DEP_MATERIAL_UNIFORMS) {
		const uint64_t material[2] = { surf->rt_material.get_id(), material_storage->material_get_rt_invalidation_counter(surf->rt_material) };
		stamps.material = _rt_hash_bytes(material, sizeof(material));
		// The textures vertex() samples, rewritten in place: no parameter changes, only their content versions.
		const Vector<StringName> &textures = surf->shader->rt_capture.dependencies.material_textures;
		if (!textures.is_empty()) {
			RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
			uint64_t versions[2] = { stamps.material, 0 };
			for (const StringName &name : textures) {
				const Variant param = material_storage->material_get_param(surf->rt_material, name);
				if (param.get_type() == Variant::RID || param.get_type() == Variant::OBJECT) {
					versions[1] = texture_storage->texture_get_content_version(RID(param));
					versions[0] = _rt_hash_bytes(versions, sizeof(versions));
				}
			}
			stamps.material = versions[0];
		}
	}
	if (inst->mesh_instance.is_valid()) {
		stamps.deformation = mesh_storage->mesh_instance_get_last_change(inst->mesh_instance, surf->surface_index);
	}
	// A capture of some owner records only (RecordSplit) counts all of them here; which it holds is `records`, whose
	// change keeps the last capture traced until the new one is recorded.
	const uint64_t source[7] = {
		uint64_t(uintptr_t(surf->surface)),
		_rt_surface_counter(inst->mesh_instance, surf->surface, surf->surface_index),
		uint64_t(uintptr_t(surf->shader)),
		surf->shader->rt_capture.code_version,
		p_layout.vertex_count,
		p_layout.records_hash != 0 ? p_layout.records_total : p_layout.instance_count,
		inst->mesh_instance.get_id(),
	};
	stamps.source = _rt_hash_bytes(source, sizeof(source));
	stamps.records = p_layout.records_hash;
	return stamps;
}

// BERLENGA_PT_RECAPTURE_STATS=N: every N frames, what made the captured surfaces ask for a new capture.
void RenderRaytracing::_count_recapture(const void *p_surface_cache, const RTVertexCapture::Stamps &p_kept, const RTVertexCapture::Stamps &p_inputs, uint32_t p_dependencies, bool p_rebuild) {
	recapture_stats.asked++;
	if (p_rebuild) {
		recapture_stats.rebuilds++;
		return;
	}
	const uint32_t changed = RTVertexCapture::changed_dependencies(p_kept, p_inputs) & p_dependencies;
	for (uint32_t i = 0; i < RecaptureStats::CAUSES; i++) {
		recapture_stats.causes[i] += (changed >> i) & 1u;
	}
	recapture_stats.other += changed == 0;
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surface_cache);
	recapture_stats.shaders[surf->shader]++;
}

void RenderRaytracing::_print_recapture_stats() {
	if (++recapture_stats.frames < recapture_stats.interval) {
		return;
	}
	const double frames = recapture_stats.frames;
	print_line(vformat("RT recaptures asked per frame: %.1f (rebuilds %.1f; changed: time %.1f, camera %.1f, transform %.1f, instance uniforms %.1f, material %.1f, globals %.1f, other %.1f)",
			recapture_stats.asked / frames, recapture_stats.rebuilds / frames, recapture_stats.causes[0] / frames, recapture_stats.causes[1] / frames, recapture_stats.causes[2] / frames,
			recapture_stats.causes[3] / frames, recapture_stats.causes[4] / frames, recapture_stats.causes[5] / frames, recapture_stats.other / frames));
	for (const KeyValue<const void *, uint32_t> &kv : recapture_stats.shaders) {
		const SceneShaderForwardClustered::ShaderData *shader = static_cast<const SceneShaderForwardClustered::ShaderData *>(kv.key);
		String names;
		for (const StringName &name : shader->rt_capture.dependencies.global_uniforms) {
			const uint64_t value = RTVertexCapture::global_uniforms_stamp({ name }, _rt_global_uniform_value);
			uint64_t &last = recapture_stats.globals[name];
			names += (last != value ? " *" : " ") + String(name);
			last = value;
		}
		print_line(vformat("RT recaptures: shader %s, %.1f a frame, vertex() reads%s", shader->path, kv.value / frames, names));
	}
	recapture_stats.frames = 0;
	recapture_stats.asked = recapture_stats.rebuilds = recapture_stats.other = 0;
	memset(recapture_stats.causes, 0, sizeof(recapture_stats.causes));
	recapture_stats.shaders.clear();
}

RTVertexCapture::Mode RenderRaytracing::read_capture_mode() {
	return RTVertexCapture::Mode(GLOBAL_GET_CACHED(int32_t, "rendering/pathtracing/vertex_capture_mode"));
}

bool RenderRaytracing::is_capture_surface(const void *p_surf, RTVertexCapture::Mode p_mode) {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst = surf->owner;
	if (!surf->rt_base_pass || !surf->shader || !inst || !inst->data || inst->rt_procedural ||
			!RTVertexCapture::needs_capture(surf->shader->rt_capture, p_mode)) {
		return false;
	}
	switch (inst->data->base_type) {
		case RSE::INSTANCE_MESH:
			return true;
		case RSE::INSTANCE_MULTIMESH:
			return RendererRD::MeshStorage::get_singleton()->multimesh_get_transform_format(inst->data->base) == RSE::MULTIMESH_TRANSFORM_3D;
		case RSE::INSTANCE_PARTICLES:
			return RendererRD::ParticlesStorage::get_singleton()->particles_get_mode(inst->data->base) == RSE::PARTICLES_MODE_3D;
		default:
			return false;
	}
}

// Unreal Engine's ray tracing stops evaluating world position offset past a culling radius
// (r.RayTracing.Geometry.StaticMeshes.WPO.CullingRadius, 120 m): each displaced instance needs a BLAS of its own,
// rebuilt every frame. Here only surfaces out of the view rest, so all the sway the camera sees stays; the rested
// ones share their mesh's BLAS, and only their shadows and bounced light stop moving.
void RenderRaytracing::set_rest_view(const RenderDataRD *p_render_data) {
	rest_view.distance = MAX(float(GLOBAL_GET_CACHED(float, "rendering/pathtracing/vertex_capture_rest_distance")), 0.0f);
	rest_view.planes.clear();
	if (!p_render_data || !p_render_data->scene_data) {
		rest_view.distance = 0.0f;
		return;
	}
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	rest_view.camera = scene_data->cam_transform.origin;
	rest_view.planes = scene_data->cam_projection.get_projection_planes(scene_data->cam_transform);
	scene_data->cam_projection.get_endpoints(scene_data->cam_transform, rest_view.points);
	rest_view.sun_count = 0;
	if (p_render_data->lights && _rt_lod_view(p_render_data).threshold > 0.0f) {
		RendererRD::LightStorage *ls = RendererRD::LightStorage::get_singleton();
		const PagedArray<RID> &lights = *p_render_data->lights;
		for (uint32_t i = 0; i < (uint32_t)lights.size() && rest_view.sun_count < 2; i++) {
			const RID base = ls->light_instance_get_base_light(lights[i]);
			if (ls->light_get_type(base) == RSE::LIGHT_DIRECTIONAL && ls->light_has_shadow(base)) {
				rest_view.suns[rest_view.sun_count++] = -ls->light_instance_get_base_transform(lights[i]).basis.get_column(2).normalized();
			}
		}
	}
	_update_capture_budget(p_render_data);
}

// The capture budget's calibration: the resident captured merged entries' real bytes (their vertex and previous
// position buffers and their BLAS, as the driver allocated or compacted it) over the budget's estimate of the same
// entries. Unreal's ray tracing geometry pool counts the same way: what the BLASes actually take.
void RenderRaytracing::_measure_capture_memory(uint32_t p_frame) {
	if (capture_budget.budget == 0) {
		return;
	}
	RD *rd = RD::get_singleton();
	uint64_t measured = 0;
	uint64_t estimated = 0;
	measured_mm_entries.resize(merged_mm_pool.get_rid_count());
	measured_mm_entries.resize(merged_mm_pool.fill_owned_buffer(measured_mm_entries.ptr(), measured_mm_entries.size()));
	for (const RID &rid : measured_mm_entries) {
		const RTMergedMMEntry *e = merged_mm_pool.get_or_null(rid);
		if (!e || e->capture.stamp == 0 || !e->blas_built_once || e->estimate_bytes == 0 || e->last_used_frame + 2 < p_frame) {
			continue;
		}
		measured += uint64_t(e->vtx_capacity_bytes) + e->prev_pos_capacity_bytes +
				rd->acceleration_structure_get_memory_size(e->blas);
		estimated += e->estimate_bytes;
	}
	capture_budget.measured = measured;
	// Too few bytes to judge (the first captures): keep the last ratio. Then a short running mean (about 8 frames), so
	// one frame's builds or compactions don't move the budget distance back and forth.
	if (estimated >= 16ull * 1024 * 1024) {
		const float ratio = CLAMP(float(double(measured) / double(estimated)), 0.25f, 16.0f);
		capture_budget.ratio = capture_budget.ratio_seeded ? Math::lerp(capture_budget.ratio, ratio, 0.125f) : ratio;
		capture_budget.ratio_seeded = true;
	}
	// Tetrahedral cages of rested plants: one set of shared rest-pose BLASes per surface (not per copy), counted as a
	// fixed cost the captures' room shrinks by.
	uint64_t cage_bytes = 0;
	for (const KeyValue<uint32_t, RTCageSurface *> &kv : cage_surfaces) {
		for (const RID &blas : kv.value->tet_blas) {
			cage_bytes += blas.is_valid() ? rd->acceleration_structure_get_memory_size(blas) : 0;
		}
		cage_bytes += kv.value->rigid_blas.is_valid() ? rd->acceleration_structure_get_memory_size(kv.value->rigid_blas) : 0;
	}
	capture_budget.cage_bytes = cage_bytes;
}

// rendering/pathtracing/vertex_capture_memory_budget_mb (docs/ideas/capture-memory-budget.md): the per-copy geometry of
// captured plants in view (each copy's positions and normals, and its BLAS) is capped as Unreal caps resident ray
// tracing geometry (r.RayTracing.ResidentGeometryMemoryPoolSizeInMB). The nearest far-rest surfaces keep their captures
// until their estimate fills the budget; past that distance they rest on their tetrahedral cages, which keep the sway
// (Gruen et al., HPG 2026), the shared rest mesh standing in until a cage is built. Surfaces within the rest distance
// are candidates too, nearest first (14 Dec): reserved, a plant cell whose box came within 10 m kept every copy's
// capture whatever the budget (the 4090 bamboo meadow held 1,922 captured chunks, 18 GB, against a 6 GB budget).
// NVIDIA's massive dynamic foliage (HPG 2026) likewise turns plants past an animation cutoff into rigid instances.
// Only shaders without rt_vertex_far_rest (no stand-in rest mesh: a grass blade's unit strip) stay reserved.
void RenderRaytracing::_update_capture_budget(const RenderDataRD *p_render_data) {
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	if (capture_budget.frame == frame) {
		return; // Once a frame: every view and pass of it rests the same surfaces.
	}
	record_splits.clear();
	_update_capture_budget_records(p_render_data);
	// Hysteresis: the distance shrinks at once to where the captures fit, and grows back only as far as they fit with
	// the margin to spare. Without it a capture at the edge flips every few frames: resting it lowers the measured
	// bytes per estimated byte (each entry's fixed overheads), which lets it back in (a 6 m hazel stand flipped its
	// sixth plant every 11 frames, each flip a rebuild). LOD selection keeps a band for the same reason (Godot's
	// visibility range margins, Unreal's LOD screen size hysteresis).
	if (capture_budget.budget == 0) {
		capture_budget.held_distance_squared = Math::INF;
	} else {
		const float fit = capture_budget.distance_squared;
		const float held = capture_budget.held_distance_squared;
		capture_budget.held_distance_squared = fit <= held ? fit : MAX(held, capture_budget.grow_distance_squared);
		capture_budget.distance_squared = capture_budget.held_distance_squared;
	}
	capture_budget.over = capture_budget.distance_squared < Math::INF;
	capture_budget.frame = frame;
	// Each split's records that keep the capture: those the budget's distance and their own tests leave captured.
	for (KeyValue<uint64_t, RecordSplit> &kv : record_splits) {
		RecordSplit &split = kv.value;
		split.captured.clear();
		split.needs_coverage = false;
		// RT_BONE_PARTS=0: budget-rested plants rest whole in their bind pose, as before (the A/B); =all: every plant
		// that would be captured is posed as bone parts instead (the other A/B: parts against the capture).
		static const String bone_parts_env = OS::get_singleton()->get_environment("RT_BONE_PARTS");
		static const bool bone_parts_on = bone_parts_env != "0";
		static const bool bone_parts_all = bone_parts_env == "all";
		split.bone_parts.resize(split.rests.size());
		uint64_t hash = HASH_MURMUR3_SEED;
		for (uint32_t r = 0; r < split.rests.size(); r++) {
			const bool rests = split.rests_anyway[r] || bone_parts_all || split.distance_squared[r] >= capture_budget.distance_squared;
			split.rests[r] = rests ? 1 : 0;
			split.needs_coverage = split.needs_coverage || (split.rests_hidden[r] && split.distance_squared[r] < capture_budget.distance_squared);
			const bool posed_anyway = r < split.posed_anyway.size() && split.posed_anyway[r];
			split.bone_parts[r] = bone_parts_on && rests && (!split.rests_anyway[r] || posed_anyway) ? 1 : 0;
			if (!rests) {
				split.captured.push_back(r);
				hash = hash_murmur3_one_64(r, hash);
			}
		}
		split.hash = hash_murmur3_one_64(split.captured.size(), hash) | 1u; // Never 0 (0: no split).
	}
	record_splits_frame = frame;
	// BERLENGA_COVERAGE_STATS=N: every N frames, the plants resting for their primary-hit coverage and the slots counted.
	static const int coverage_stats_interval = OS::get_singleton()->get_environment("BERLENGA_COVERAGE_STATS").to_int();
	if (coverage_stats_interval > 0 && frame % uint32_t(coverage_stats_interval) == 0) {
		uint32_t measured = 0;
		uint32_t hidden = 0;
		for (const KeyValue<uint64_t, PlantCoverage> &kv : plant_coverage) {
			for (uint16_t px : kv.value.pixels) {
				measured += px != UINT16_MAX ? 1 : 0;
				hidden += px < COVERAGE_REST_PIXELS ? 1 : 0;
			}
		}
		print_line(vformat("RT coverage: %d plants rest hidden, %d measured (%d under %d px), %d owners, %d slots last frame", coverage_stats_rested, measured, hidden, COVERAGE_REST_PIXELS, plant_coverage.size(), coverage_slots.size()));
	}
	static const int mem_stats_interval = OS::get_singleton()->get_environment("RT_MEM_STATS").to_int();
	if (mem_stats_interval > 0 && frame % uint32_t(mem_stats_interval) == 0) {
		uint32_t records = 0;
		uint32_t captured = 0;
		for (const KeyValue<uint64_t, RecordSplit> &kv : record_splits) {
			records += kv.value.rests.size();
			captured += kv.value.captured.size();
		}
		if (records > 0) {
			print_line(vformat("RT_RECORD_SPLIT owners %d records %d captured %d (budget distance %.1f m)", record_splits.size(), records, captured, Math::sqrt(capture_budget.distance_squared)));
		}
	}
}

// The box in view, or its shadow: the box swept along each shadowing directional light until it is a box height below
// its own base (the ground it stands on, give or take a slope), at most 16 heights away for a low sun.
bool RenderRaytracing::_rest_view_sees(const AABB &p_box) const {
	if (rest_view.planes.is_empty() || p_box.intersects_convex_shape(rest_view.planes.ptr(), rest_view.planes.size(), rest_view.points, 8)) {
		return true;
	}
	const real_t height = MAX(p_box.size.y, real_t(0.01));
	for (uint32_t i = 0; i < rest_view.sun_count; i++) {
		const Vector3 &dir = rest_view.suns[i];
		const real_t length = dir.y < real_t(-0.125) ? (2 * height) / -dir.y : 16 * height;
		AABB shadow = p_box;
		shadow.expand_to(p_box.position + dir * length);
		shadow.expand_to(p_box.position + p_box.size + dir * length);
		if (shadow.intersects_convex_shape(rest_view.planes.ptr(), rest_view.planes.size(), rest_view.points, 8)) {
			return true;
		}
	}
	return false;
}

bool RenderRaytracing::coverage_wanted() {
	static const bool env_on = OS::get_singleton()->get_environment("RT_COVERAGE_REST") != "0"; // The A/B.
	return env_on && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/coverage_rest");
}

void RenderRaytracing::coverage_register(uint32_t p_entry, uint64_t p_owner, const uint32_t *p_records, uint32_t p_count, uint32_t p_copy_divisor) {
	if (p_count == 0) {
		return;
	}
	if (coverage_first_entry == UINT32_MAX) {
		coverage_first_entry = p_entry;
	}
	ERR_FAIL_COND(p_entry < coverage_first_entry); // Entries are registered as they are pushed, in order.
	const uint32_t local = p_entry - coverage_first_entry;
	if (coverage_entry_words.size() < (local + 1) * 2) {
		const uint32_t old = coverage_entry_words.size();
		coverage_entry_words.resize((local + 1) * 2);
		for (uint32_t i = old; i < coverage_entry_words.size(); i++) {
			coverage_entry_words[i] = UINT32_MAX;
		}
	}
	coverage_entry_words[local * 2] = coverage_slots.size();
	coverage_entry_words[local * 2 + 1] = p_copy_divisor;
	for (uint32_t i = 0; i < p_count; i++) {
		coverage_slots.push_back(CoverageSlot{ p_owner, p_records[i] });
	}
}

// Header (raytracing_closest_hit_common_inc.glsl, rt_count_primary_coverage()): the first counted entry's geometry row,
// the entry count, the slot count, a pad word, then per entry its first slot and copy divisor, then the counters.
void RenderRaytracing::_upload_coverage(RTViewportState *p_state) {
	p_state->coverage_live = false;
	p_state->coverage_slot_count = 0;
	if (coverage_slots.is_empty() || !coverage_wanted()) {
		return;
	}
	// Per-frame geometry rows follow the persistent ones (finalize_buffers()).
	const uint32_t row_offset = p_state->persistent && p_state->persistent->active ? p_state->persistent->rows_end : 0;
	const uint32_t entries = coverage_entry_words.size() / 2;
	thread_local LocalVector<uint32_t> words;
	words.resize(4 + entries * 2 + coverage_slots.size());
	words[0] = row_offset + coverage_first_entry;
	words[1] = entries;
	words[2] = coverage_slots.size();
	words[3] = 0;
	memcpy(words.ptr() + 4, coverage_entry_words.ptr(), entries * 2 * sizeof(uint32_t));
	memset(words.ptr() + 4 + entries * 2, 0, coverage_slots.size() * sizeof(uint32_t));
	_rt_update_or_grow_storage(p_state->coverage_buffer, p_state->coverage_buffer_capacity, words.ptr(), words.size() * sizeof(uint32_t), "RT Coverage");
	p_state->coverage_live = true;
	p_state->coverage_counter_offset = (4 + entries * 2) * sizeof(uint32_t);
	p_state->coverage_slot_count = coverage_slots.size();
}

void RenderRaytracing::coverage_after_trace(const RenderDataRD *p_render_data) {
	RTViewportState *state = _get_viewport_state(p_render_data);
	if (!state || !state->coverage_live || state->coverage_slot_count != coverage_slots.size()) {
		return;
	}
	const uint64_t ticket = coverage_next_ticket++;
	if (RD::get_singleton()->buffer_get_data_async(state->coverage_buffer, callable_mp_static(&RenderRaytracing::_on_coverage_read).bind(ticket),
				state->coverage_counter_offset, state->coverage_slot_count * sizeof(uint32_t)) == OK) {
		_rt_coverage_owner = this;
		coverage_pending.insert(ticket, coverage_slots);
	}
}

// Called by RenderingDevice as it begins a later frame: applied before the next TLAS build.
void RenderRaytracing::_on_coverage_read(const PackedByteArray &p_data, uint64_t p_ticket) {
	if (_rt_coverage_owner == nullptr) {
		return;
	}
	CoverageReadback readback;
	readback.ticket = p_ticket;
	readback.data = p_data;
	_rt_coverage_owner->coverage_readbacks.push_back(readback);
}

// Each counted owner's records: the pixels their entries took (four a hit on the quarter grid), summed over the entries
// of a record (parts, levels); records with no entry that frame are unmeasured.
void RenderRaytracing::_apply_coverage_readbacks() {
	if (coverage_readbacks.is_empty()) {
		return;
	}
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	for (const CoverageReadback &readback : coverage_readbacks) {
		LocalVector<CoverageSlot> *slots = coverage_pending.getptr(readback.ticket);
		if (!slots) {
			continue;
		}
		const uint32_t count = MIN(slots->size(), uint32_t(readback.data.size() / 4));
		const uint32_t *counts = reinterpret_cast<const uint32_t *>(readback.data.ptr());
		HashSet<uint64_t> reset;
		for (uint32_t i = 0; i < count; i++) {
			const CoverageSlot &slot = (*slots)[i];
			PlantCoverage *coverage = plant_coverage.getptr(slot.owner);
			if (!coverage) {
				coverage = &plant_coverage.insert(slot.owner, PlantCoverage())->value;
			}
			if (!reset.has(slot.owner)) {
				reset.insert(slot.owner);
				RTInstanceSource owner;
				RID owner_rid = RID::from_uint64(slot.owner);
				uint32_t records = 0;
				if (RendererRD::MeshStorage::get_singleton()->owns_multimesh(owner_rid) && _rt_multimesh_source(owner_rid, owner)) {
					records = _rt_bone_records(owner_rid) ? _rt_drawn_instances(owner, true).count : owner.count;
				}
				coverage->pixels.resize(records);
				coverage->resting.resize(records);
				for (uint32_t r = 0; r < records; r++) {
					coverage->pixels[r] = UINT16_MAX;
				}
				if (coverage->frame == 0) {
					for (uint32_t r = 0; r < records; r++) {
						coverage->resting[r] = 0;
					}
				}
				coverage->frame = frame;
			}
			if (slot.record < coverage->pixels.size()) {
				uint16_t &px = coverage->pixels[slot.record];
				const uint32_t sum = (px == UINT16_MAX ? 0u : uint32_t(px)) + counts[i];
				px = uint16_t(MIN(sum, uint32_t(UINT16_MAX - 1)));
			}
		}
		coverage_pending.erase(readback.ticket);
	}
	coverage_readbacks.clear();
	// Owners not counted for a while (freed, or no longer split): dropped.
	LocalVector<uint64_t> stale;
	for (const KeyValue<uint64_t, PlantCoverage> &kv : plant_coverage) {
		if (frame - kv.value.frame > 120) {
			stale.push_back(kv.key);
		}
	}
	for (uint64_t owner : stale) {
		plant_coverage.erase(owner);
	}
}

// One split per owner MultiMesh: each owner record's squared distance to the camera (its whole plant's box, parts
// included) and whether it rests whatever the budget: out of view past the rest distance (as a whole instance rests,
// set_rest_view()), or, where the instance declares how far its material moves a vertex (vertex_motion_bound), once
// that motion is under the paper's tolerance on screen (MeshStorage::motion_rests(): NVIDIA's massive dynamic foliage
// turns plants past an animation cutoff into rigid instances, as it merges instances at 4 px of error).
RenderRaytracing::RecordSplit *RenderRaytracing::_record_split_of(const void *p_inst, const RTLodView &p_lod) {
	// RT_RECORD_SPLIT=0: captured as one block per MultiMesh, as before step 7c (the A/B).
	static const bool split_on = OS::get_singleton()->get_environment("RT_RECORD_SPLIT") != "0";
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	if (!split_on || p_lod.threshold <= 0.0f || p_lod.orthogonal || inst->data->base_type != RSE::INSTANCE_MULTIMESH) {
		return nullptr;
	}
	const bool parts = inst->assembly_part.is_valid() && (inst->assembly & RenderForwardClustered::ASSEMBLY_PART_COUNT_MASK) != 0;
	if (!parts && !_rt_bone_records(inst->data->base)) {
		return nullptr;
	}
	const RID owner_records = inst->data->base;
	RecordSplit *split = record_splits.getptr(owner_records.get_id());
	if (split) {
		return split;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RTInstanceSource owner;
	const float *owner_data = _rt_multimesh_source(owner_records, owner) ? mesh_storage->multimesh_get_local_data_ptr(owner.base) : nullptr;
	const RID owner_mesh = owner_data ? mesh_storage->multimesh_get_mesh(owner_records) : RID();
	if (!owner_mesh.is_valid() || owner.count == 0) {
		return nullptr;
	}
	if (!parts) {
		// A MultiMesh of rigged plants (instance bones): its records are the plants, each its bones' records in a row,
		// and its first bone (the root, near the plant's placement however it sways) places its box.
		owner = _rt_drawn_instances(owner, true);
	}
	split = &record_splits.insert(owner_records.get_id(), RecordSplit())->value;
	split->owner = owner_records.get_id();
	split->rests.resize(owner.count);
	split->rests_anyway.resize(owner.count);
	split->distance_squared.resize(owner.count);
	split->posed_anyway.resize(owner.count);
	split->rests_hidden.resize(owner.count);
	// Merge levels of its bone parts: the coarsest whose error looks under the motion rest's bound (rigid-part-trees.md
	// step 5). bone_part_merge is read every frame.
	const int32_t *merge_reps = nullptr;
	const float *merge_errors = nullptr;
	uint32_t merge_bones = 0;
	const uint32_t merge_levels = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/bone_part_merge") ? mesh_storage->multimesh_rt_bone_merges(owner_records, merge_reps, merge_errors, merge_bones) : 0;
	split->merge_level.resize(owner.count);
	split->merge_blend.resize(owner.count);
	(void)merge_reps;
	(void)merge_bones;
	// Rigged plants whose joints open under half a pixel as bone parts are posed so rather than captured.
	float part_error = -1.0f;
	if (!parts && mesh_storage->mesh_get_surface_count(owner_mesh) > 0) {
		const Vector3i *bone_parts = nullptr;
		uint32_t bone_part_count = 0;
		if (mesh_storage->mesh_surface_get_rt_bone_parts(mesh_storage->mesh_get_surface(owner_mesh, 0u), bone_parts, bone_part_count).is_valid()) {
			part_error = mesh_storage->multimesh_rt_bone_part_error(owner_records);
		}
	}
	const AABB plant_box = mesh_storage->mesh_get_aabb(owner_mesh);
	const float rest_distance_squared = rest_view.distance * rest_view.distance;
	// Its records' primary-hit coverage, when read back for this many records (coverage_register()).
	PlantCoverage *coverage = coverage_wanted() ? plant_coverage.getptr(split->owner) : nullptr;
	if (coverage && coverage->pixels.size() != owner.count) {
		coverage = nullptr;
	}
	for (uint32_t r = 0; r < owner.count; r++) {
		const Transform3D record = inst->transform * _rt_mm_record_transform(owner_data + (owner.current_offset + r) * owner.stride);
		const AABB box = record.xform(plant_box);
		const Vector3 nearest = rest_view.camera.clamp(box.position, box.position + box.size);
		const float distance_squared = nearest.distance_squared_to(rest_view.camera);
		// Out of view past the rest distance, unless its shadow can fall in view (a plant just off frame still casts a
		// moving shadow into it).
		bool rests = distance_squared > rest_distance_squared && !_rest_view_sees(box);
		bool hidden = false;
		if (!rests && inst->motion_bound >= 0.0f) {
			const Vector3 lod_nearest = p_lod.camera.clamp(box.position, box.position + box.size);
			rests = RendererRD::MeshStorage::motion_rests(inst->motion_bound, inst->lod_bias, lod_nearest.distance_to(p_lod.camera) * p_lod.distance_multiplier, p_lod.threshold);
		}
		if (!rests && coverage && coverage->pixels[r] != UINT16_MAX && !rest_view.planes.is_empty() &&
				box.intersects_convex_shape(rest_view.planes.ptr(), rest_view.planes.size(), rest_view.points, 8)) {
			// In view, yet it took under two pixels of last traced frame's primary hits: hidden behind other plants or the
			// ground, its sway can't show (NVIDIA's forest demo stops such a plant's animation the same way). Out of view,
			// its shadow may still sway in view, which the rule above keeps.
			const bool was = coverage->resting[r] != 0;
			rests = coverage->pixels[r] < (was ? COVERAGE_WAKE_PIXELS : COVERAGE_REST_PIXELS);
			coverage->resting[r] = rests ? 1 : 0;
			coverage_stats_rested += rests ? 1 : 0;
			hidden = rests;
		}
		split->rests_hidden[r] = hidden ? 1 : 0;
		bool posed = false;
		static const bool posed_on = OS::get_singleton()->get_environment("RT_BONE_PARTS") != "0"; // The A/B, as below.
		if (!rests && posed_on && part_error >= 0.0f) {
			const Vector3 part_nearest = p_lod.camera.clamp(box.position, box.position + box.size);
			posed = RendererRD::MeshStorage::bone_parts_take(part_error, inst->lod_bias, part_nearest.distance_to(p_lod.camera) * p_lod.distance_multiplier, p_lod.threshold);
		}
		split->posed_anyway[r] = posed ? 1 : 0;
		split->merge_level[r] = 0;
		split->merge_blend[r] = 0;
		if (merge_levels > 0) {
			const Vector3 merge_nearest = p_lod.camera.clamp(box.position, box.position + box.size);
			const float allowed = merge_nearest.distance_to(p_lod.camera) * p_lod.distance_multiplier * p_lod.threshold * RendererRD::MeshStorage::RAY_PLANES_PIXELS;
			uint32_t level = 0;
			while (level < merge_levels && p_lod.threshold > 0.0f && merge_errors[level] * inst->lod_bias <= allowed) {
				level++;
			}
			// BERLENGA_BONE_MERGE_FORCE=L[,B] (dev check): every posed plant at level L, blending B (0-1) toward the next,
			// whatever its error, so the grouped path can be compared with the parts on any machine.
			static const String force_env = OS::get_singleton()->get_environment("BERLENGA_BONE_MERGE_FORCE");
			split->merge_level[r] = uint8_t(level);
			if (!force_env.is_empty()) {
				level = MIN(uint32_t(force_env.get_slicec(',', 0).to_int()), merge_levels);
				split->merge_level[r] = uint8_t(level);
				split->merge_blend[r] = level < merge_levels && force_env.get_slice_count(",") > 1 ? uint8_t(CLAMP(force_env.get_slicec(',', 1).to_float(), 0.0f, 1.0f) * 255.0f) : 0;
			} else if (level < merge_levels && allowed > 0.0f) {
				// Over the last doubling of the distance before the next level, the parts ease toward its poses, so the
				// switch moves nothing (the demo blends its bones' sway toward the merge target's the same way).
				const float ratio = merge_errors[level] * inst->lod_bias / allowed;
				split->merge_blend[r] = ratio < 2.0f ? uint8_t(CLAMP(Math::round((2.0f - ratio) * 255.0f), 0.0f, 255.0f)) : 0;
			}
		}
		split->distance_squared[r] = distance_squared;
		split->rests_anyway[r] = rests || posed ? 1 : 0;
		split->rests[r] = 0;
	}
	return split;
}

// The owner records of a mesh part (all of one node, one box for every part of the plant) all under motion_rests() at the
// nearest point of their box, which is no farther than any record's own.
bool RenderRaytracing::_owner_rests_by_motion(const void *p_inst, const RTLodView &p_lod) const {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	if (inst->motion_bound < 0.0f || p_lod.threshold <= 0.0f || p_lod.orthogonal || inst->data->base_type != RSE::INSTANCE_MULTIMESH) {
		return false;
	}
	const AABB box = inst->transform.xform(RendererRD::MeshStorage::get_singleton()->multimesh_get_aabb(inst->data->base));
	const Vector3 nearest = p_lod.camera.clamp(box.position, box.position + box.size);
	return RendererRD::MeshStorage::motion_rests(inst->motion_bound, inst->lod_bias, nearest.distance_to(p_lod.camera) * p_lod.distance_multiplier, p_lod.threshold);
}

static bool _rt_plan_parallel(uint32_t p_count);

// Runs p_run(chunk) for every chunk on the worker pool, this thread helping, and returns when all are done.
template <typename F>
static void _rt_for_chunks(uint32_t p_chunks, const F &p_run) {
	const auto call = [](void *p_run_ptr, uint32_t p_chunk) { (*static_cast<const F *>(p_run_ptr))(p_chunk); };
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	pool->wait_for_group_task_completion(pool->add_native_group_task(call, const_cast<F *>(&p_run), int(p_chunks), -1, true));
}

void RenderRaytracing::_update_capture_budget_records(const RenderDataRD *p_render_data) {
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	capture_budget.distance_squared = Math::INF;
	capture_budget.grow_distance_squared = Math::INF;
	capture_budget.over = false;
	capture_budget.budget = 0;
	capture_budget.reserved_near = 0;
	capture_budget.reserved_never = 0;
	int64_t budget_mb = GLOBAL_GET_CACHED(int64_t, "rendering/pathtracing/vertex_capture_memory_budget_mb");
	static const String budget_env = OS::get_singleton()->get_environment("RT_CAPTURE_BUDGET_MB"); // A/B override.
	if (!budget_env.is_empty()) {
		budget_mb = budget_env.to_int();
	}
	if (budget_mb < 0 || rest_view.distance <= 0.0f || !p_render_data->rt_instances) {
		return; // -1: no cap.
	}
	if (budget_mb == 0) {
		// Automatic: a sixteenth of the device's video memory budget, 256 MB to 1 GB (1 GB on a 24 GB card). Shipped
		// path tracers keep animated plant geometry near that: Indiana Jones' dynamic BLASes take 0.6 GB in all
		// after compaction (NVIDIA, 2025).
		const uint64_t device_budget = RD::get_singleton()->get_video_memory_budget();
		budget_mb = CLAMP(int64_t(device_budget / 16 / (1024 * 1024)), int64_t(256), int64_t(1024));
	}
	const uint64_t budget = uint64_t(budget_mb) * 1024 * 1024;
	capture_budget.budget = budget;

	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RTVertexCapture::Mode mode = read_capture_mode();
	const RTLodView lod = _rt_lod_view(p_render_data);
	using Candidate = CaptureBudgetCandidate;
	LocalVector<Candidate> &candidates = capture_budget_candidates;
	candidates.clear();
	uint64_t total = 0;
	uint64_t reserved = 0;
	struct ReservedItem {
		uint64_t bytes = 0;
		String what;
		bool operator()(const ReservedItem &p_a, const ReservedItem &p_b) const { return p_a.bytes > p_b.bytes; }
	};
	static const int mem_stats_interval = OS::get_singleton()->get_environment("RT_MEM_STATS").to_int();
	const bool list_reserved = mem_stats_interval > 0 && frame % uint32_t(mem_stats_interval * 4) == 0;
	LocalVector<ReservedItem> reserved_list;
	const PagedArray<RenderGeometryInstance *> &instances = *p_render_data->rt_instances;
	const float rest_distance_squared = rest_view.distance * rest_view.distance;
	const uint32_t instance_count = instances.size();
	// Every plant of the scene is weighed each frame, bound by cache misses on the scattered instances: by chunks on the
	// worker pool. Those split by record make or refresh their split, so they wait for the serial pass (p_serial).
	const auto weigh = [&](uint32_t i, bool p_serial, CaptureBudgetChunk &r_chunk) {
		LocalVector<Candidate> &candidates = r_chunk.candidates;
		uint64_t &total = r_chunk.sums.total;
		uint64_t &reserved = r_chunk.sums.reserved;
		const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
				static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(instances[i]);
		if (!inst || !inst->data || inst->data->base_type == RSE::INSTANCE_PARTICLES) {
			return;
		}
		const uint32_t first_candidate = candidates.size();
		const CaptureBudgetChunk::Sums before = r_chunk.sums;
		const AABB &aabb = inst->transformed_aabb;
		const Vector3 nearest = rest_view.camera.clamp(aabb.position, aabb.position + aabb.size);
		const float distance_squared = nearest.distance_squared_to(rest_view.camera);
		// Off view, far-rest surfaces past the rest distance rest already; those within it are candidates in view or
		// not (they cast the near shadows). Surfaces that never rest are reserved out of the budget first.
		const bool near = distance_squared <= rest_distance_squared;
		RTInstanceSource source;
		const bool multimesh = inst->data->base_type == RSE::INSTANCE_MULTIMESH;
		// Most instances have no capture surface: what only those need is worked out at the first one.
		bool resolved = false;
		bool in_view = false;
		for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
			if (!surf->shader || !is_capture_surface(surf, mode)) {
				continue;
			}
			if (!resolved) {
				resolved = true;
				in_view = near || _rest_view_sees(aabb); // Only asked past the rest distance.
				if (multimesh && !_rt_instance_source(inst->data->base_type, inst->data->base, source)) {
					break;
				}
			}
			// The copies a capture holds: one a drawn instance (a rigged plant's bones' records are one instance, as
			// _plan_capture_instance() counts them; counted a record each, a 47-bone tree weighed 47 trees and its
			// stand alone filled the budget, resting every other plant). A mesh part under the records captures each
			// record's kept part records.
			const bool uses_trails = (surf->flags & RenderForwardClustered::GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) != 0;
			const uint32_t copies = multimesh ? _rt_drawn_instances(source, uses_trails).count : 1u;
			const uint32_t kept_parts = assembly_parts(inst, surf, lod);
			const uint32_t surface_copies = copies * MAX(kept_parts, 1u);
			const bool far_rest = _rests_far(surf);
			if (far_rest && !near && !in_view) {
				continue; // Rests already.
			}
			// Split by owner record (plant-assemblies.md step 7c): each record a candidate of its own, nearest first. A
			// rigged plant's records (step 7e) split by plant: the plants that rest are traced rigid, in their bind pose.
			if (far_rest && kept_parts != 0 && (inst->rt_motion_rest_frame == frame || _owner_rests_by_motion(inst, lod))) {
				// Every owner record rests by its motion alone, as the split would find one by one.
				const_cast<RenderForwardClustered::GeometryInstanceForwardClustered *>(inst)->rt_motion_rest_frame = frame;
				continue;
			}
			const bool bone_split = multimesh && uses_trails && kept_parts == 0 && _rt_bone_records(inst->data->base);
			const bool splits = (far_rest && kept_parts != 0) || bone_split;
			if (splits && !p_serial) {
				candidates.resize(first_candidate); // The instance as a whole, later.
				r_chunk.sums = before;
				r_chunk.serial.push_back(i);
				return;
			}
			RecordSplit *split = splits ? _record_split_of(inst, lod) : nullptr;
			if (split) {
				const uint64_t vertices = mesh_storage->mesh_surface_get_vertex_count(surf->surface);
				const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(surf->surface, 0);
				const uint64_t triangles = index_count > 0 ? index_count / 3 : vertices / 3;
				const uint64_t record_bytes = uint64_t(MAX(kept_parts, 1u)) * (vertices * 20 + triangles * 64);
				for (uint32_t r = 0; r < split->rests_anyway.size(); r++) {
					if (split->rests_anyway[r]) {
						continue;
					}
					if (split->distance_squared[r] <= rest_distance_squared) {
						r_chunk.sums.reserved_near += record_bytes;
					}
					candidates.push_back(Candidate{ split->distance_squared[r], record_bytes });
					total += record_bytes;
				}
				continue;
			}
			// Per copy: float3 position and two packed directions a vertex, and a BLAS of about 64 bytes a triangle
			// (the size a compacted triangle BLAS takes; NVIDIA's best practices put builds at 50-100 B a triangle).
			// The measured ratio below corrects both to what the device really allocates.
			const uint64_t vertices = mesh_storage->mesh_surface_get_vertex_count(surf->surface);
			const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(surf->surface, 0);
			const uint64_t triangles = index_count > 0 ? index_count / 3 : vertices / 3;
			const uint64_t bytes = uint64_t(surface_copies) * (vertices * 20 + triangles * 64);
			if (far_rest && near) {
				r_chunk.sums.reserved_near += bytes; // Not reserved: printed apart (RT_MEM_STATS "near").
				if (list_reserved) {
					reserved_list.push_back({ bytes, vformat("near v=%d t=%d copies=%d d=%.1f", vertices, triangles, surface_copies, Math::sqrt(distance_squared)) });
				}
			}
			if (!far_rest) {
				reserved += bytes;
				r_chunk.sums.reserved_never += bytes;
				if (list_reserved) {
					reserved_list.push_back({ bytes, vformat("never v=%d t=%d copies=%d d=%.1f", vertices, triangles, surface_copies, Math::sqrt(distance_squared)) });
				}
				continue;
			}
			Candidate c;
			c.distance_squared = distance_squared;
			c.bytes = bytes;
			total += c.bytes;
			candidates.push_back(c);
		}
	};
	const bool parallel = _rt_plan_parallel(instance_count) && !list_reserved;
	const uint32_t chunk_count = parallel ? (instance_count + CAPTURE_BUDGET_CHUNK_SIZE - 1) / CAPTURE_BUDGET_CHUNK_SIZE : 1;
	LocalVector<CaptureBudgetChunk> &chunks = capture_budget_chunks;
	if (chunks.size() < chunk_count) {
		chunks.resize(chunk_count);
	}
	for (uint32_t c = 0; c < chunk_count; c++) {
		chunks[c].clear();
	}
	if (parallel) {
		mesh_storage->_update_dirty_multimeshes(); // Nothing is left for _owner_rests_by_motion()'s box to update.
		_rt_for_chunks(chunk_count, [&](uint32_t c) {
			const uint32_t end = MIN((c + 1) * CAPTURE_BUDGET_CHUNK_SIZE, instance_count);
			for (uint32_t i = c * CAPTURE_BUDGET_CHUNK_SIZE; i < end; i++) {
				weigh(i, false, chunks[c]);
			}
		});
		for (uint32_t c = 0; c < chunk_count; c++) {
			for (uint32_t s = 0; s < chunks[c].serial.size(); s++) {
				weigh(chunks[c].serial[s], true, chunks[0]);
			}
		}
	} else {
		for (uint32_t i = 0; i < instance_count; i++) {
			weigh(i, true, chunks[0]);
		}
	}
	for (uint32_t c = 0; c < chunk_count; c++) {
		const CaptureBudgetChunk &chunk = chunks[c];
		total += chunk.sums.total;
		reserved += chunk.sums.reserved;
		capture_budget.reserved_near += chunk.sums.reserved_near;
		capture_budget.reserved_never += chunk.sums.reserved_never;
		for (const Candidate &candidate : chunk.candidates) {
			candidates.push_back(candidate);
		}
	}
	capture_budget.estimate = total;
	capture_budget.reserved = reserved;
	if (list_reserved) {
		// RT_MEM_STATS: the biggest captures the budget cannot rest (never), and the biggest within the rest distance.
		reserved_list.sort_custom<ReservedItem>();
		for (uint32_t i = 0; i < MIN(reserved_list.size(), 8u); i++) {
			print_line(vformat("RT_MEM_RESERVED %.1f MB %s", double(reserved_list[i].bytes) / (1024.0 * 1024.0), reserved_list[i].what));
		}
	}
	// On measured bytes: the estimates times what the resident entries really take per estimated byte.
	const double ratio = capture_budget.ratio;
	const double room = double(budget) - double(reserved) * ratio - double(capture_budget.cage_bytes);
	// The distance the captures may grow back to: where they fit with the hysteresis margin to spare
	// (_update_capture_budget()).
	const double grow_room = room * (1.0 - CAPTURE_BUDGET_HYSTERESIS);
	if (double(total) * ratio <= grow_room) {
		return;
	}
	candidates.sort();
	if (double(total) * ratio > room && OS::get_singleton()->is_stdout_verbose() && frame % 120 == 0) {
		print_line(vformat("Path tracing: captured plants in view need ~%d MB (estimate x %.2f measured), over the %d MB budget: the farthest rest.", int64_t(double(total) * ratio / (1024 * 1024)), ratio, budget_mb));
	}
	if (grow_room <= 0.0) {
		capture_budget.grow_distance_squared = 0.0f;
	}
	if (room <= 0.0) {
		// The captures that cannot rest fill the budget alone: every far-rest surface rests.
		capture_budget.distance_squared = 0.0f;
		return;
	}
	double sum = 0.0;
	for (const Candidate &c : candidates) {
		sum += double(c.bytes) * ratio;
		if (sum > grow_room && capture_budget.grow_distance_squared == Math::INF) {
			capture_budget.grow_distance_squared = c.distance_squared;
		}
		if (sum > room) {
			capture_budget.distance_squared = c.distance_squared;
			break;
		}
	}
}

// Cages for every rested surface with rendering/pathtracing/tet_cages; without it, only for those in view that the
// capture budget rests (Paulo's pick, 7 Dec: past the budget, plants keep their sway through cages).
bool RenderRaytracing::cage_allowed(const void *p_surf) const {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *rigid_surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (rigid_surf->shader && (rigid_surf->shader->rt_capture.far_rigid || rigid_surf->shader->rt_capture.rest_variants)) {
		return false; // rt_vertex_far_rigid: rests as rigid instances of its rest mesh; rest variants as theirs.
	}
	if (tet_cages) {
		return true;
	}
	if (!capture_budget.over) {
		return false;
	}
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (!surf->owner) {
		return false;
	}
	const AABB &aabb = surf->owner->transformed_aabb;
	const Vector3 nearest = rest_view.camera.clamp(aabb.position, aabb.position + aabb.size);
	const float distance_squared = nearest.distance_squared_to(rest_view.camera);
	if (distance_squared < capture_budget.distance_squared) {
		return false;
	}
	// Within the rest distance the budget rests surfaces in view or not (their shadows fall in view): cages either way.
	return distance_squared <= rest_view.distance * rest_view.distance || rest_view.planes.is_empty() ||
			aabb.intersects_convex_shape(rest_view.planes.ptr(), rest_view.planes.size(), rest_view.points, 8);
}

// Whether p_surf may rest past the rest distance: rt_vertex_far_rest, or rt_vertex_rest_variants linked to a set.
bool RenderRaytracing::_rests_far(const void *p_surf) const {
	// RT_REST_VARIANTS=0: rest variants tiles never rest, as before them (the A/B against their captures).
	static const bool rest_variants = OS::get_singleton()->get_environment("RT_REST_VARIANTS") != "0";
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	return surf->shader && surf->owner &&
			(surf->shader->rt_capture.far_rest || (rest_variants && surf->shader->rt_capture.rest_variants && surf->owner->rt_rest_variant_set != 0));
}

// A rest variants surface rests only once its variants were captured and its own records written: its rest mesh is a
// unit strip that vertex() makes a blade of, far from what raster draws.
bool RenderRaytracing::_rest_variants_ready(const void *p_surf) const {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	const bool *set_ready = rest_sets_ready.getptr(surf->owner->rt_rest_variant_set);
	const RestTile *tile = rest_tiles.getptr(p_surf);
	return set_ready && *set_ready && tile && tile->ready;
}

// A rest variants surface whose records are on their way: the record pass lists it (past the rest distance) and its
// set's variants are built. It waits the frame or two they take, counted as pending, instead of taking a capture of its
// own that it would drop once they come.
bool RenderRaytracing::_rest_variants_waiting(const void *p_surf) const {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (rest_view.distance <= 0.0f || !_rests_far(p_surf) || surf->shader->rt_capture.far_rest) {
		return false;
	}
	const RestTile *tile = rest_tiles.getptr(p_surf);
	const bool *set_ready = rest_sets_ready.getptr(surf->owner->rt_rest_variant_set);
	return tile && !tile->ready && set_ready && *set_ready && RSG::rasterizer->get_frame_number() - tile->frame <= 2 && _rest_distance_test(p_surf, false);
}

// The distance and view test of is_rest_surface(), whatever the surface's readiness.
bool RenderRaytracing::_rest_distance_test(const void *p_surf, bool p_off_view) const {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	const AABB &aabb = surf->owner->transformed_aabb;
	const Vector3 nearest = rest_view.camera.clamp(aabb.position, aabb.position + aabb.size);
	const float distance_squared = nearest.distance_squared_to(rest_view.camera);
	if (distance_squared <= rest_view.distance * rest_view.distance) {
		// Within the rest distance only the capture budget rests it, in view or not (_update_capture_budget).
		return distance_squared >= capture_budget.distance_squared;
	}
	// Past the capture budget's distance a surface in view rests too (_update_capture_budget). In view counts its shadow
	// under rendering/pathtracing/mesh_lod (_rest_view_sees()).
	return !p_off_view || distance_squared >= capture_budget.distance_squared || rest_view.planes.is_empty() || !_rest_view_sees(aabb);
}

// Whether a persistent slot's rested stand-ins (by position in the MultiMesh's surface list, p_rest_mask) all still
// rest, uncaptured: the gather traced each from its rest mesh (RTTlasBuilder::_gather_mm_surfaces()), and would trace it
// so again. Read only, for the parallel keep check (RenderRaytracing::_open_plan_arena()).
// Of those, p_cage_mask holds the ones whose cage corners were captured (animated cages, stage C4): each must be
// captured again this frame (_collect_cage_captures() runs after the check, with the same rest view), and no other
// rested surface may start (its copies would turn from rigid cages into animated ones). p_rest_merged_mask holds the ones
// merged into one BLAS, which never take a cage.
bool RenderRaytracing::slot_rests_hold(const void *p_inst, uint32_t p_rest_mask, uint32_t p_cage_mask, uint32_t p_rest_merged_mask) const {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	uint32_t ordinal = 0;
	uint32_t seen = 0;
	for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf && ordinal < 32; surf = surf->next, ordinal++) {
		const uint32_t bit = 1u << ordinal;
		if (!(p_rest_mask & bit)) {
			continue;
		}
		seen |= bit;
		if (!surf->shader || surf->rt_capture_view == capture_view || !is_rest_surface(surf, true)) {
			return false;
		}
		if (!(p_rest_merged_mask & bit) && _cage_corners_captured(inst, surf) != ((p_cage_mask & bit) != 0)) {
			return false;
		}
	}
	return seen == p_rest_mask;
}

void RenderRaytracing::_note_mesh_change(uint64_t p_mesh_id) {
	static constexpr uint32_t MAX_MESHES = 1 << 16; // A long session's freed meshes stay listed: past it, start over.
	if (mesh_changes.size() >= MAX_MESHES) {
		mesh_changes.clear();
		mesh_change_epoch++;
	}
	mesh_changes[p_mesh_id] = ++mesh_change;
}

bool RenderRaytracing::slot_mesh_holds(const void *p_inst, uint32_t p_mesh_version, uint64_t p_change) const {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	const RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (p_change != mesh_change) {
		RID mesh = inst->data->base;
		if (inst->data->base_type == RSE::INSTANCE_MULTIMESH) {
			mesh = mesh_storage->multimesh_get_mesh(inst->assembly_part.is_valid() ? inst->assembly_part : mesh);
		}
		const uint64_t *change = mesh_changes.getptr(mesh.get_id());
		if (change && *change > p_change) {
			return false;
		}
	}
	for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
		// The counters are values of the mesh version, which only grows (modulo 2^32).
		if (int32_t(mesh_storage->mesh_surface_get_rt_invalidation_counter(surf->surface) - p_mesh_version) > 0) {
			return false;
		}
	}
	return true;
}

bool RenderRaytracing::slot_parts_hold(const void *p_inst) const {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	const RecordSplit *split = record_split(inst->data->base);
	if (split && split->needs_coverage) {
		return false;
	}
	const RTVertexCapture::Mode mode = read_capture_mode();
	for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
		if (!is_capture_surface(surf, mode) || is_rest_surface(surf, true)) {
			continue;
		}
		if (!_rests_far(surf)) {
			return false;
		}
		const bool rests = split ? split->captured.is_empty() : (capture_budget.frame != UINT32_MAX && inst->rt_motion_rest_frame == capture_budget.frame);
		if (!rests) {
			return false;
		}
	}
	return true;
}

bool RenderRaytracing::mesh_captures_rest(const void *p_inst, uint64_t &r_stamps, bool p_keep) {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	const RTVertexCapture::Mode mode = read_capture_mode();
	r_stamps = 0;
	for (uint32_t pass = 0; pass < (p_keep ? 2u : 1u); pass++) {
		for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
			const CaptureBinding *binding = _capture_binding(surf);
			if (!binding) {
				if (is_capture_surface(surf, mode)) {
					return false; // Its bare mesh stands in until its first capture.
				}
				continue;
			}
			if (binding->merged || binding->request != UINT32_MAX || binding->dice_surface || has_dice_records(surf)) {
				return false;
			}
			RTDeformedCacheEntry *entry = deformed_pool.get_or_null(binding->entry);
			// Its last positions caught up with the capture (process_deformed_surface()), so there is nothing left to copy. A
			// cluster BLAS is built again every frame.
			if (!entry || !entry->ptr || !entry->ptr->blas.is_valid() || entry->capture.stamp == 0 || entry->cached_change_stamp != entry->capture.stamp ||
					!entry->prev_pos_seeded || !entry->prev_pos_current || entry->cluster_instance || entry->dice_cluster) {
				return false;
			}
			if (pass == 0) {
				r_stamps += entry->capture.stamp; // Stamps only rise: the sum is the same for the same captures alone.
			} else {
				entry->last_used_frame = RSG::rasterizer->get_frame_number();
			}
		}
	}
	return true;
}

bool RenderRaytracing::slot_captures_hold(const RTPersistentInstances &p_persistent, const void *p_inst, const LocalVector<RTCaptureRequest> &p_captures) {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	const RTPersistentInstances::Slot &slot = p_persistent.slots[inst->rt_index];
	if (inst->data->base_type == RSE::INSTANCE_MESH) {
		uint64_t stamps = 0;
		return mesh_captures_rest(inst, stamps, true) && stamps == slot.capture_stamps;
	}
	uint32_t captured = 0;
	for (uint32_t i = slot.merged.begin; i < slot.merged.begin + slot.merged.count; i++) {
		const RTPersistentInstances::MergedInfo &info = p_persistent.merged[i];
		if (!info.captured) {
			continue;
		}
		captured++;
		// As _commit_capture() finds one: recorded this frame, or held from before.
		const CaptureBinding *binding = _capture_binding(info.surf);
		if (!binding || has_dice_records(info.surf)) {
			return false;
		}
		const RTCaptureState *capture = _peek_capture_state(*binding);
		if (!capture || (capture->stamp == 0 && (binding->request == UINT32_MAX || !p_captures[binding->request].recorded))) {
			return false;
		}
	}
	// No other surface may have a capture now: it was gathered without one.
	uint32_t bound = 0;
	for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
		bound += surf->rt_capture_view == capture_view ? 1 : 0;
	}
	return bound == captured;
}

// Whether gathering the rest variant again would find the geometry p_variant holds: the same capture, not taken again
// this frame, in the same BLAS.
bool RenderRaytracing::_rest_variant_holds(const void *p_inst, const RestVariantGeometry &p_variant) {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches;
	if (!surf || surf->next || p_variant.surf != surf || p_variant.generation != inst->rt_generation || p_variant.mesh_surface != surf->surface) {
		return false;
	}
	const CaptureBinding *binding = _capture_binding(surf);
	if (!binding || !binding->merged || binding->entry != p_variant.entry || binding->request != UINT32_MAX || has_dice_records(surf)) {
		return false;
	}
	const RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RTMergedMMEntry *entry = merged_mm_pool.get_or_null(p_variant.entry);
	return entry && entry->bake_serial == p_variant.bake_serial && entry->blas == p_variant.blas && entry->blas_built_once && entry->surface_valid &&
			entry->last_mm_count == uint32_t(mesh_storage->multimesh_get_instances_to_draw(inst->data->base)) &&
			mesh_storage->mesh_surface_get_rt_invalidation_counter(surf->surface) == p_variant.surface_counter &&
			RD::get_singleton()->acceleration_structure_is_valid(entry->blas);
}

// A settled rest variant keeps what the last build found: a meadow lists thousands, each captured once. False when it
// must be gathered.
bool RenderRaytracing::_keep_rest_variant(const void *p_inst) {
	RestVariantGeometry *variant = rest_variant_geometry.getptr(p_inst);
	if (!variant || !_rest_variant_holds(p_inst, *variant)) {
		return false;
	}
	merged_mm_pool.get_or_null(variant->entry)->last_used_frame = RSG::rasterizer->get_frame_number();
	if (variant->build != rest_variant_build) {
		variant->build = rest_variant_build;
		rest_variants_listed++;
	}
	return true;
}

// Whether _collect_cage_captures() captures the surface's cage corners this frame, its rest test aside.
bool RenderRaytracing::_cage_corners_captured(const void *p_inst, const void *p_surf) const {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	if (!(tet_cages || capture_budget.over) || rest_view.distance <= 0.0f || !inst->data || inst->data->base_type == RSE::INSTANCE_PARTICLES ||
			Math::is_zero_approx(inst->transform.basis.determinant()) ||
			(inst->assembly & RenderForwardClustered::ASSEMBLY_PART_COUNT_MASK) || !is_cage_animated_surface(p_surf, read_capture_mode())) {
		return false;
	}
	uint32_t key = 0;
	uint32_t version = 0;
	_surface_cache_key(p_surf, key, version);
	RTCageSurface *const *cage = cage_surfaces.getptr(key);
	return cage && (*cage)->built && (*cage)->rid_version == version && (*cage)->point_mesh.is_valid();
}

bool RenderRaytracing::is_rest_surface(const void *p_surf, bool p_off_view) const {
	if (rest_view.distance <= 0.0f || !_rests_far(p_surf) || !_rest_distance_test(p_surf, p_off_view)) {
		return false;
	}
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	return surf->shader->rt_capture.far_rest || _rest_variants_ready(p_surf);
}

// ---------------------------------------------------------------------------
// Tetrahedral cages
// ---------------------------------------------------------------------------

// The view that reads back cage level errors (one RenderRaytracing at a time, as with opacity micromaps).
static RenderRaytracing *_rt_cage_owner = nullptr;

// Each tet is grown about its centre by this, so rays can't slip between neighbours where their shared faces meet (as
// Gruen et al. do; their crack-free variant is 19 to 80 times slower).
static constexpr real_t RT_CAGE_GROWTH = 2.5e-6;
// CageEntryKey level of a block with every level's rows (RTPersistentInstances::RowBlock).
static constexpr uint32_t RT_CAGE_ALL_LEVELS = UINT32_MAX >> 1;

RenderRaytracing::RTCageSurface *RenderRaytracing::get_cage_surface(const void *p_surf, uint32_t p_surface_counter, bool &r_pending) {
	r_pending = false;
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (!cage_allowed(p_surf) || !surf->shader || !surf->shader->rt_capture.far_rest || !surf->owner || !surf->owner->data) {
		return nullptr;
	}
	uint32_t cache_key = 0;
	uint32_t mesh_rid_version = 0;
	_surface_cache_key(p_surf, cache_key, mesh_rid_version);
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	RTCageSurface **found = cage_surfaces.getptr(cache_key);
	RTCageSurface *cage = found ? *found : nullptr;
	if (cage && cage->rid_version == mesh_rid_version && cage->surface_counter == p_surface_counter) {
		cage->last_used_frame = frame;
		r_pending = !cage->tried || cage->building;
		return cage->built ? cage : nullptr;
	}
	if (cage) {
		_free_cage_surface(*cage);
		cage->tried = false;
		cage->building = false; // A build still running for the old mesh is dropped when it ends.
	} else {
		cage = memnew(RTCageSurface);
		cage_surfaces.insert(cache_key, cage);
	}
	cage->rid_version = mesh_rid_version;
	cage->surface_counter = p_surface_counter;
	cage->last_used_frame = frame;
	// Built at the start of the next view: reading the mesh back stalls the GPU, which can't happen inside a pass.
	CageRequest request;
	request.cache_key = cache_key;
	request.mesh = surf->owner->data->base;
	if (surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH) {
		request.mesh = RendererRD::MeshStorage::get_singleton()->multimesh_get_mesh(request.mesh);
	}
	request.surface_index = surf->surface_index;
	cage_requests.push_back(request);
	r_pending = true;
	return nullptr;
}

// Cage builds run in two halves. The render thread reads the mesh and starts a worker task for the CPU half (the cages
// of every level, clipped and encoded: about a second for a 650k-triangle grove before 13 Dec, all inside one frame),
// then, once it is done, uploads one level's piece mesh a view and makes the BLASes and tables in the view after.
// Instances trace their plain mesh meanwhile and count as pending, as they did while the build was queued.
void RenderRaytracing::_build_requested_cages(LocalVector<RID> &r_dirty_blas_list) {
	const bool enabled = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/tet_cages");
	if (enabled != tet_cages) {
		tet_cages = enabled;
		cage_version++;
		mesh_change_epoch++;
	}
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();

	// rendering/pathtracing/tet_cage_async_build off: each build is waited for in the view that starts it and lands
	// whole there, one a view, as before 13 Dec, so launches repeat frame for frame (pixel gates).
	const bool async = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/tet_cage_async_build");

	// Steps of done builds, oldest first, under a per-view upload budget: upload one level's piece mesh, or, once all
	// are up, make the BLASes and tables (counted at the bytes of all its levels, which those builds read). A grove's
	// level is tens of MB of vertices, so the view's first step always runs; a grass blade's cage is a few hundred KB,
	// so a meadow's 144 cages land together instead of one step a view each (580 views, 15 Dec). Budget 0: one step a
	// view, as before. The geometry pool is paced the same way (streaming/max_page_uploads: 64 pages of 128 KB, 8 MB). A build
	// whose surface went, or changed, is dropped.
	const uint64_t step_budget = uint64_t(MAX(GLOBAL_GET_CACHED(int, "rendering/pathtracing/tet_cage_upload_budget_mb"), 0)) * 1024 * 1024;
	uint64_t step_spent = 0;
	uint32_t steps = 0;
	for (uint32_t i = 0; i < cage_builds.size();) {
		CageBuild *build = cage_builds[i];
		if (build->task < 0) {
			i++;
			continue; // Its source is still being read back, or it waits for its turn on a worker.
		}
		if (!build->waited) {
			if (!pool->is_task_completed(build->task)) {
				i++;
				continue;
			}
			pool->wait_for_task_completion(build->task);
			build->waited = true;
		}
		const uint64_t bytes = _cage_step_bytes(*build);
		if (steps > 0 && step_spent + bytes > step_budget) {
			break;
		}
		steps++;
		step_spent += bytes;
		if (_step_cage_build(build, r_dirty_blas_list, false)) {
			cage_builds.remove_at(i);
			_free_cage_build(build);
		}
	}

	// Start queued builds while fewer than two run: each holds its source mesh and its cages until finished. A few
	// more read their source mesh meanwhile, which takes a few frames.
	static constexpr uint32_t MAX_RUNNING = 2;
	static constexpr uint32_t MAX_READING = 6;
	uint32_t running = 0;
	for (const CageBuild *build : cage_builds) {
		running += build->task >= 0 ? 1 : 0;
	}
	for (CageBuild *build : cage_builds) {
		if (running >= MAX_RUNNING) {
			break;
		}
		if (build->task < 0 && build->reading == 0) {
			_run_cage_build(build);
			running++;
		}
	}
	while (!cage_requests.is_empty() && cage_builds.size() < (async ? MAX_RUNNING + MAX_READING : 1u)) {
		const CageRequest request = cage_requests[0];
		cage_requests.remove_at(0);
		RTCageSurface **cage = cage_surfaces.getptr(request.cache_key);
		if (!cage || (*cage)->tried) {
			continue;
		}
		(*cage)->tried = true;
		(*cage)->building = _start_cage_build(request, **cage, async);
		if ((*cage)->building && !async) {
			CageBuild *build = cage_builds[cage_builds.size() - 1];
			_run_cage_build(build);
			pool->wait_for_task_completion(build->task);
			build->waited = true;
			_step_cage_build(build, r_dirty_blas_list, true);
			cage_builds.remove_at(cage_builds.size() - 1);
			_free_cage_build(build);
			break;
		}
	}
}

// The bytes a level's piece mesh uploads: its vertex, attribute, skin and index arrays.
uint64_t RenderRaytracing::_cage_level_bytes(const CageBuildLevel &p_level) {
	if (!p_level.ok) {
		return 0;
	}
	const RenderingServerTypes::SurfaceData &pieces = p_level.pieces;
	return uint64_t(pieces.vertex_data.size()) + pieces.attribute_data.size() + pieces.skin_data.size() + pieces.index_data.size();
}

// What the next step of a done build costs against the per-view budget: the next level's upload, or for the last step
// (BLASes and tables of every level) the bytes all its levels uploaded.
uint64_t RenderRaytracing::_cage_step_bytes(const CageBuild &p_build) {
	if (p_build.meshes.size() < p_build.levels.size()) {
		return _cage_level_bytes(p_build.levels[p_build.meshes.size()]);
	}
	return p_build.uploaded_bytes;
}

// One render-thread step of a done build (every step with p_all). True once the build is finished or dropped.
bool RenderRaytracing::_step_cage_build(CageBuild *p_build, LocalVector<RID> &r_dirty_blas_list, bool p_all) {
	static const bool stats = !OS::get_singleton()->get_environment("RT_CAGE_BUILD_STATS").is_empty();
	RTCageSurface **cage = cage_surfaces.getptr(p_build->request.cache_key);
	if (!cage || !(*cage)->building || (*cage)->rid_version != p_build->rid_version || (*cage)->surface_counter != p_build->surface_counter) {
		return true;
	}
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	while (p_build->meshes.size() < p_build->levels.size()) {
		CageBuildLevel &level = p_build->levels[p_build->meshes.size()];
		RID mesh;
		if (level.ok) {
			RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
			mesh = mesh_storage->mesh_allocate();
			mesh_storage->mesh_initialize(mesh);
			mesh_storage->mesh_add_surface(mesh, level.pieces);
		}
		p_build->uploaded_bytes += _cage_level_bytes(level);
		level.pieces = RenderingServerTypes::SurfaceData(); // Uploaded: the CPU copy goes.
		p_build->meshes.push_back(mesh);
		if (!p_all) {
			p_build->render_usec += OS::get_singleton()->get_ticks_usec() - start;
			return false;
		}
	}
	(*cage)->building = false;
	_finish_cage_surface(*p_build, **cage, r_dirty_blas_list);
	(*cage)->serial = ++cage_version;
	_note_mesh_change(p_build->request.mesh.get_id());
	p_build->render_usec += OS::get_singleton()->get_ticks_usec() - start;
	if (stats) {
		print_line(vformat("RT_CAGE_BUILD surface %d: worker %.1f ms, render thread %.1f ms in %d steps, %.2f MB, built %s", p_build->request.cache_key, p_build->usec / 1000.0, p_build->render_usec / 1000.0, p_all ? 1u : p_build->levels.size() + 1, p_build->uploaded_bytes / (1024.0 * 1024.0), (*cage)->built ? "yes" : "no"));
	}
	return true;
}

// Waits for every running cage build and drops its result (the caches are being cleared, or the renderer is going).
void RenderRaytracing::_wait_cage_builds() {
	for (CageBuild *build : cage_builds) {
		if (build->task >= 0 && !build->waited) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(build->task);
		}
		_free_cage_build(build);
	}
	cage_builds.clear();
}

// Frees a build's piece meshes that no surface took.
void RenderRaytracing::_free_cage_build(CageBuild *p_build) {
	_rt_cage_reads.erase(p_build->read_ticket);
	for (const RID &mesh : p_build->meshes) {
		if (mesh.is_valid()) {
			RendererRD::MeshStorage::get_singleton()->mesh_free(mesh);
		}
	}
	memdelete(p_build);
}

// The source's attributes at each piece vertex: linear ones interpolated on the source triangle as the rasterizer
// would, packed ones (bones, byte and half custom data) from the triangle corner nearest the vertex.
// The cage's corners as a mesh for the capture draw: each takes the vertex() inputs of its nearest mesh vertex (as the
// paper gives a corner its nearest vertex's bone weights). Triangles without indices, padded with the last corner.
static Array _rt_cage_corner_arrays(const Array &p_source, const RTTetCage &p_cage, uint32_t p_source_vertex_count) {
	Array out;
	out.resize(RSE::ARRAY_MAX);
	const uint32_t corners = p_cage.cage_vertices.size();
	const uint32_t count = (corners + 2) / 3 * 3;
	auto source_of = [&](uint32_t p_i) { return p_cage.cage_nearest_vertex[MIN(p_i, corners - 1)]; };
	PackedVector3Array positions;
	positions.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		positions.write[i] = p_cage.cage_vertices[MIN(i, corners - 1)];
	}
	out[RSE::ARRAY_VERTEX] = positions;
	for (int a = RSE::ARRAY_NORMAL; a < RSE::ARRAY_INDEX; a++) {
		if (a == RSE::ARRAY_VERTEX) {
			continue;
		}
		const Variant &v = p_source[a];
		switch (v.get_type()) {
			case Variant::PACKED_VECTOR3_ARRAY: {
				const PackedVector3Array src = v;
				PackedVector3Array dst;
				dst.resize(count);
				for (uint32_t i = 0; i < count; i++) {
					dst.write[i] = src[source_of(i)];
				}
				out[a] = dst;
			} break;
			case Variant::PACKED_VECTOR2_ARRAY: {
				const PackedVector2Array src = v;
				PackedVector2Array dst;
				dst.resize(count);
				for (uint32_t i = 0; i < count; i++) {
					dst.write[i] = src[source_of(i)];
				}
				out[a] = dst;
			} break;
			case Variant::PACKED_COLOR_ARRAY: {
				const PackedColorArray src = v;
				PackedColorArray dst;
				dst.resize(count);
				for (uint32_t i = 0; i < count; i++) {
					dst.write[i] = src[source_of(i)];
				}
				out[a] = dst;
			} break;
			case Variant::PACKED_FLOAT32_ARRAY: {
				const PackedFloat32Array src = v;
				const uint32_t per = p_source_vertex_count ? uint32_t(src.size()) / p_source_vertex_count : 0;
				PackedFloat32Array dst;
				dst.resize(count * per);
				for (uint32_t i = 0; i < count; i++) {
					for (uint32_t k = 0; k < per; k++) {
						dst.write[i * per + k] = src[source_of(i) * per + k];
					}
				}
				out[a] = dst;
			} break;
			case Variant::PACKED_INT32_ARRAY: {
				const PackedInt32Array src = v;
				const uint32_t per = p_source_vertex_count ? uint32_t(src.size()) / p_source_vertex_count : 0;
				PackedInt32Array dst;
				dst.resize(count * per);
				for (uint32_t i = 0; i < count; i++) {
					for (uint32_t k = 0; k < per; k++) {
						dst.write[i * per + k] = src[source_of(i) * per + k];
					}
				}
				out[a] = dst;
			} break;
			case Variant::PACKED_BYTE_ARRAY: {
				const PackedByteArray src = v;
				const uint32_t per = p_source_vertex_count ? uint32_t(src.size()) / p_source_vertex_count : 0;
				PackedByteArray dst;
				dst.resize(count * per);
				for (uint32_t i = 0; i < count; i++) {
					memcpy(dst.ptrw() + i * per, src.ptr() + source_of(i) * per, per);
				}
				out[a] = dst;
			} break;
			default:
				break;
		}
	}
	return out;
}

static Array _rt_cage_arrays(const Array &p_source, uint64_t p_format, const RTTetCage &p_cage, const PackedInt32Array &p_indices, uint32_t p_source_vertex_count) {
	Array out;
	out.resize(RSE::ARRAY_MAX);
	const uint32_t count = p_cage.positions.size();
	auto corner = [&](uint32_t p_vertex, int p_k) -> uint32_t {
		const uint32_t t = p_cage.vertex_source_triangle[p_vertex];
		return p_indices.is_empty() ? t * 3 + p_k : uint32_t(p_indices[t * 3 + p_k]);
	};
	auto nearest = [&](uint32_t p_vertex) -> uint32_t {
		const Vector3 &w = p_cage.vertex_barycentric[p_vertex];
		return corner(p_vertex, w.x >= w.y && w.x >= w.z ? 0 : (w.y >= w.z ? 1 : 2));
	};

	PackedVector3Array positions;
	positions.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		positions.write[i] = p_cage.positions[i];
	}
	out[RSE::ARRAY_VERTEX] = positions;

	if (p_source[RSE::ARRAY_NORMAL].get_type() == Variant::PACKED_VECTOR3_ARRAY) {
		const PackedVector3Array src = p_source[RSE::ARRAY_NORMAL];
		PackedVector3Array dst;
		dst.resize(count);
		for (uint32_t i = 0; i < count; i++) {
			const Vector3 &w = p_cage.vertex_barycentric[i];
			const Vector3 n = src[corner(i, 0)] * w.x + src[corner(i, 1)] * w.y + src[corner(i, 2)] * w.z;
			dst.write[i] = n.length_squared() > 0.0f ? n.normalized() : src[nearest(i)];
		}
		out[RSE::ARRAY_NORMAL] = dst;
	}
	if (p_source[RSE::ARRAY_TANGENT].get_type() == Variant::PACKED_FLOAT32_ARRAY) {
		const PackedFloat32Array src = p_source[RSE::ARRAY_TANGENT];
		if (uint32_t(src.size()) == p_source_vertex_count * 4) {
			PackedFloat32Array dst;
			dst.resize(count * 4);
			for (uint32_t i = 0; i < count; i++) {
				const Vector3 &w = p_cage.vertex_barycentric[i];
				Vector3 t;
				for (int k = 0; k < 3; k++) {
					const uint32_t c = corner(i, k);
					t += Vector3(src[c * 4], src[c * 4 + 1], src[c * 4 + 2]) * w[k];
				}
				const uint32_t n = nearest(i);
				if (t.length_squared() <= 0.0f) {
					t = Vector3(src[n * 4], src[n * 4 + 1], src[n * 4 + 2]);
				}
				t = t.normalized();
				dst.write[i * 4] = t.x;
				dst.write[i * 4 + 1] = t.y;
				dst.write[i * 4 + 2] = t.z;
				dst.write[i * 4 + 3] = src[n * 4 + 3];
			}
			out[RSE::ARRAY_TANGENT] = dst;
		}
	}
	if (p_source[RSE::ARRAY_COLOR].get_type() == Variant::PACKED_COLOR_ARRAY) {
		const PackedColorArray src = p_source[RSE::ARRAY_COLOR];
		PackedColorArray dst;
		dst.resize(count);
		for (uint32_t i = 0; i < count; i++) {
			const Vector3 &w = p_cage.vertex_barycentric[i];
			dst.write[i] = src[corner(i, 0)] * w.x + src[corner(i, 1)] * w.y + src[corner(i, 2)] * w.z;
		}
		out[RSE::ARRAY_COLOR] = dst;
	}
	for (int a : { int(RSE::ARRAY_TEX_UV), int(RSE::ARRAY_TEX_UV2) }) {
		if (p_source[a].get_type() != Variant::PACKED_VECTOR2_ARRAY) {
			continue;
		}
		const PackedVector2Array src = p_source[a];
		PackedVector2Array dst;
		dst.resize(count);
		for (uint32_t i = 0; i < count; i++) {
			const Vector3 &w = p_cage.vertex_barycentric[i];
			dst.write[i] = src[corner(i, 0)] * w.x + src[corner(i, 1)] * w.y + src[corner(i, 2)] * w.z;
		}
		out[a] = dst;
	}
	for (int c = 0; c < RSE::ARRAY_CUSTOM_COUNT; c++) {
		const int a = RSE::ARRAY_CUSTOM0 + c;
		if (p_source[a].get_type() == Variant::PACKED_FLOAT32_ARRAY) {
			const PackedFloat32Array src = p_source[a];
			const uint32_t comps = p_source_vertex_count ? uint32_t(src.size()) / p_source_vertex_count : 0;
			PackedFloat32Array dst;
			dst.resize(count * comps);
			for (uint32_t i = 0; i < count; i++) {
				const Vector3 &w = p_cage.vertex_barycentric[i];
				for (uint32_t k = 0; k < comps; k++) {
					dst.write[i * comps + k] = src[corner(i, 0) * comps + k] * w.x + src[corner(i, 1) * comps + k] * w.y + src[corner(i, 2) * comps + k] * w.z;
				}
			}
			out[a] = dst;
		} else if (p_source[a].get_type() == Variant::PACKED_BYTE_ARRAY) {
			const PackedByteArray src = p_source[a];
			const uint32_t bytes = p_source_vertex_count ? uint32_t(src.size()) / p_source_vertex_count : 0;
			PackedByteArray dst;
			dst.resize(count * bytes);
			for (uint32_t i = 0; i < count; i++) {
				memcpy(dst.ptrw() + i * bytes, src.ptr() + nearest(i) * bytes, bytes);
			}
			out[a] = dst;
		}
	}
	for (int a : { int(RSE::ARRAY_BONES), int(RSE::ARRAY_WEIGHTS) }) {
		if (p_source[a].get_type() == Variant::NIL || !(p_format & (1ULL << a))) {
			continue;
		}
		const int per = (p_format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS) ? 8 : 4;
		if (a == RSE::ARRAY_BONES) {
			const PackedInt32Array src = p_source[a];
			PackedInt32Array dst;
			dst.resize(count * per);
			for (uint32_t i = 0; i < count; i++) {
				for (int k = 0; k < per; k++) {
					dst.write[i * per + k] = src[nearest(i) * per + k];
				}
			}
			out[a] = dst;
		} else {
			const PackedFloat32Array src = p_source[a];
			PackedFloat32Array dst;
			dst.resize(count * per);
			for (uint32_t i = 0; i < count; i++) {
				for (int k = 0; k < per; k++) {
					dst.write[i * per + k] = src[nearest(i) * per + k];
				}
			}
			out[a] = dst;
		}
	}
	return out;
}

// Called by RenderingDevice as it begins a later frame.
void RenderRaytracing::_on_cage_source_read(const PackedByteArray &p_data, uint32_t p_part, uint64_t p_ticket) {
	void **found = _rt_cage_reads.getptr(p_ticket);
	if (!found) {
		return; // The build is gone.
	}
	CageBuild *build = static_cast<CageBuild *>(*found);
	RendererRD::MeshStorage::mesh_surface_read_part(build->source, RendererRD::MeshStorage::SurfaceReadPart(p_part), p_data);
	build->reading &= ~(1u << p_part);
}

void RenderRaytracing::_run_cage_build(CageBuild *p_build) {
	p_build->task = WorkerThreadPool::get_singleton()->add_native_task(&RenderRaytracing::_cage_build_task, p_build, false, "RT cage build");
}

bool RenderRaytracing::_start_cage_build(const CageRequest &p_request, const RTCageSurface &p_cage, bool p_async) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (!p_request.mesh.is_valid() || !mesh_storage->owns_mesh(p_request.mesh) || int(p_request.surface_index) >= mesh_storage->mesh_get_surface_count(p_request.mesh) || mesh_storage->mesh_get_blend_shape_count(p_request.mesh) > 0) {
		return false;
	}
	CageBuild *build = memnew(CageBuild);
	build->request = p_request;
	build->rid_version = p_cage.rid_version;
	build->surface_counter = p_cage.surface_counter;
	if (p_async) {
		build->read_ticket = ++_rt_cage_next_read;
		build->reading = mesh_storage->mesh_surface_read_async(p_request.mesh, int(p_request.surface_index), build->source, callable_mp_static(&RenderRaytracing::_on_cage_source_read).bind(build->read_ticket));
		if (build->reading != 0) {
			_rt_cage_reads.insert(build->read_ticket, build);
		}
	}
	if (build->reading == 0) {
		build->source = static_cast<const RendererRD::MeshStorage *>(mesh_storage)->mesh_get_surface(p_request.mesh, int(p_request.surface_index));
	}
	const RenderingServerTypes::SurfaceData &source = build->source;
	if (source.primitive != RSE::PRIMITIVE_TRIANGLES || (source.format & RSE::ARRAY_FLAG_USE_2D_VERTICES) || source.vertex_count == 0) {
		_free_cage_build(build);
		return false;
	}
	build->format = source.format;
	// Uncompressed: every tet's BLAS reads the same positions with no decode transform.
	build->flags = source.format & ~((1ULL << RSE::ARRAY_MAX) - 1ULL) & ~uint64_t(RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES);
	build->max_levels = uint32_t(CLAMP(OS::get_singleton()->get_environment("RT_CAGE_LOD_LEVELS").is_empty() ? 2 : OS::get_singleton()->get_environment("RT_CAGE_LOD_LEVELS").to_int(), 0, 2));
	cage_builds.push_back(build);
	return true;
}

// The CPU half of a cage build, on a worker thread: touches only its CageBuild.
void RenderRaytracing::_cage_build_task(void *p_build) {
	CageBuild &build = *static_cast<CageBuild *>(p_build);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	build.arrays = RenderingServer::get_singleton()->mesh_create_arrays_from_surface_data(build.source);
	build.source = RenderingServerTypes::SurfaceData();
	build.indices = build.arrays[RSE::ARRAY_INDEX];
	const PackedVector3Array positions = build.arrays[RSE::ARRAY_VERTEX];
	build.positions.resize(positions.size());
	for (int i = 0; i < positions.size(); i++) {
		build.positions[i] = positions[i];
	}
	build.cage_indices.resize(build.indices.size());
	for (int i = 0; i < build.indices.size(); i++) {
		build.cage_indices[i] = uint32_t(build.indices[i]);
	}
	const uint32_t *indices = build.cage_indices.is_empty() ? nullptr : build.cage_indices.ptr();
	// The pieces of one level as one mesh surface, tet by tet (a 16-bit index range then starts on a 4-byte boundary,
	// as the hit shaders read them: a tet with an odd triangle count gets a degenerate one, outside its BLAS).
	const auto encode = [&](CageBuildLevel &r_level) {
		const RTTetCage &level = r_level.cage;
		Array out = _rt_cage_arrays(build.arrays, build.format, level, build.indices, build.positions.size());
		PackedInt32Array out_indices;
		for (uint32_t t = 0; t < level.tet_count(); t++) {
			r_level.first.push_back(out_indices.size() / 3);
			r_level.count.push_back(level.tet_first_triangle[t + 1] - level.tet_first_triangle[t]);
			for (uint32_t p = level.tet_first_triangle[t] * 3; p < level.tet_first_triangle[t + 1] * 3; p++) {
				out_indices.push_back(int32_t(level.indices[p]));
			}
			if (r_level.count[t] & 1) {
				const int32_t v = int32_t(level.indices[level.tet_first_triangle[t] * 3]);
				out_indices.push_back(v);
				out_indices.push_back(v);
				out_indices.push_back(v);
			}
		}
		out[RSE::ARRAY_INDEX] = out_indices;
		r_level.ok = RenderingServer::get_singleton()->mesh_create_surface_data_from_arrays(&r_level.pieces, RSE::PRIMITIVE_TRIANGLES, out, Array(), Dictionary(), build.flags) == OK;
	};

	build.levels.resize(1);
	build.levels[0].cage = rt_build_tet_cage(build.positions.ptr(), build.positions.size(), indices, build.cage_indices.size());
	if (build.levels[0].cage.is_empty()) {
		build.levels.clear();
		build.usec = OS::get_singleton()->get_ticks_usec() - start;
		return;
	}
	encode(build.levels[0]);
	// Coarser levels: the same grid origin, cells 2 and 4 times larger, while they have fewer tets.
	const RTTetCage &fine = build.levels[0].cage;
	for (uint32_t k = 1; k <= build.max_levels && build.levels[k - 1].ok; k++) {
		if (fine.cells[0] <= (1u << (k - 1)) && fine.cells[1] <= (1u << (k - 1)) && fine.cells[2] <= (1u << (k - 1))) {
			break; // The previous level was one cell already.
		}
		RTTetCage::Settings settings;
		settings.forced_cell_size = fine.cell_size * float(1u << k);
		settings.forced_origin = fine.origin;
		RTTetCage coarse = rt_build_tet_cage(build.positions.ptr(), build.positions.size(), indices, build.cage_indices.size(), settings);
		if (coarse.is_empty() || coarse.tet_count() >= build.levels[k - 1].cage.tet_count()) {
			break;
		}
		build.levels.push_back(CageBuildLevel());
		build.levels[k].cage = std::move(coarse);
		encode(build.levels[k]);
	}
	build.usec = OS::get_singleton()->get_ticks_usec() - start;
}

void RenderRaytracing::_finish_cage_surface(CageBuild &p_build, RTCageSurface &r_cage, LocalVector<RID> &r_dirty_blas_list) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (p_build.levels.is_empty() || p_build.meshes.size() != p_build.levels.size()) {
		return;
	}
	const RTTetCage &cage = p_build.levels[0].cage;
	const Array &arrays = p_build.arrays;
	const uint32_t source_vertex_count = p_build.positions.size();
	const uint64_t flags = p_build.flags;
	const String name = "RT BLAS cage [" + itos(p_build.request.cache_key) + "]";

	// The captured corners: L0's, then those only coarser levels use, keyed by their point on L0's grid (only the
	// corners and their nearest vertices: the pieces stay with the levels).
	RTTetCage corners;
	corners.cage_vertices = cage.cage_vertices;
	corners.cage_nearest_vertex = cage.cage_nearest_vertex;
	HashMap<uint64_t, uint32_t> corner_of;
	const auto grid_key = [&](const Vector3 &p_point) -> uint64_t {
		const Vector3 g = ((p_point - cage.origin) / cage.cell_size).round();
		return uint64_t(int64_t(g.x) & 0x1FFFFF) | (uint64_t(int64_t(g.y) & 0x1FFFFF) << 21) | (uint64_t(int64_t(g.z) & 0x1FFFFF) << 42);
	};
	for (uint32_t c = 0; c < cage.cage_vertices.size(); c++) {
		corner_of.insert(grid_key(cage.cage_vertices[c]), c);
	}

	r_cage.level_first.clear();
	r_cage.level_first.push_back(0);

	// One level: its pieces as one internal mesh (encoded by the worker), one BLAS per tet over its range, and its tets'
	// corners (in the captured corners) and rest inverses.
	const auto add_level = [&](const CageBuildLevel &p_built, RID &p_mesh, RTSurfaceData &r_surface, RID &r_mesh, RD::AccelerationStructureGeometry *r_whole) -> bool {
		const RTTetCage &p_level = p_built.cage;
		const LocalVector<uint32_t> &first = p_built.first;
		const LocalVector<uint32_t> &count = p_built.count;
		ERR_FAIL_COND_V(!p_built.ok || !p_mesh.is_valid(), false);
		// The level's piece mesh, uploaded in an earlier view: this surface owns it from here.
		r_mesh = p_mesh;
		p_mesh = RID();

		void *piece_surface = mesh_storage->mesh_get_surface(r_mesh, 0u);
		ERR_FAIL_NULL_V(piece_surface, false);
		RD::AccelerationStructureGeometry as_geom;
		if (!_fill_surface_blas_geometry(piece_surface, RID(), RID(), false, &r_surface, as_geom, 0) || (r_surface.geometry.flags & RT_GEOM_FLAG_COMPRESSED)) {
			return false;
		}
		ERR_FAIL_COND_V(r_surface.geometry.index_format == RT_INDEX_FORMAT_NONE, false);
		if (r_whole) {
			*r_whole = as_geom;
		}
		const uint32_t index_size = r_surface.geometry.index_format == RT_INDEX_FORMAT_UINT16 ? 2u : 4u;
		for (uint32_t t = 0; t < p_level.tet_count(); t++) {
			RD::AccelerationStructureGeometry tet_geom = as_geom;
			tet_geom.geometry.triangles.index_offset += first[t] * 3 * index_size;
			tet_geom.geometry.triangles.index_count = count[t] * 3;
			const RID blas = _create_blas({ &tet_geom, 1 }, false, false, name, r_dirty_blas_list);
			if (!blas.is_valid()) {
				return false;
			}
			r_cage.tet_blas.push_back(blas);
			RT_GeometryData geometry = r_surface.geometry;
			geometry.index_buffer_address += uint64_t(first[t]) * 3 * index_size;
			geometry.primitive_count = count[t];
			r_cage.tet_geometry.push_back(geometry);
			Vector3 p[4];
			for (int c = 0; c < 4; c++) {
				p[c] = p_level.cage_vertices[p_level.tets[t * 4 + c]];
				const uint64_t key = grid_key(p[c]);
				uint32_t *at = corner_of.getptr(key);
				if (!at) {
					corner_of.insert(key, corners.cage_vertices.size());
					corners.cage_vertices.push_back(p[c]);
					corners.cage_nearest_vertex.push_back(p_level.cage_nearest_vertex[p_level.tets[t * 4 + c]]);
					at = corner_of.getptr(key);
				}
				r_cage.tet_corners.push_back(*at);
			}
			r_cage.tet_center.push_back((p[0] + p[1] + p[2] + p[3]) * 0.25f);
			if (r_cage.tet_center.size() == 1) {
				r_cage.rest_aabb = AABB(p[0], Vector3());
			}
			for (int k = 0; k < 4; k++) {
				r_cage.rest_aabb.expand_to(p[k]);
			}
			// M = [v1 - v0, v2 - v0, v3 - v0 | v0]: the tet's unit frame to mesh space.
			const Transform3D inverse = Transform3D(Basis(p[1] - p[0], p[2] - p[0], p[3] - p[0]), p[0]).affine_inverse();
			for (int row = 0; row < 3; row++) {
				for (int c = 0; c < 3; c++) {
					r_cage.tet_rest_inverse.push_back(float(inverse.basis.rows[row][c]));
				}
				r_cage.tet_rest_inverse.push_back(float(inverse.origin[row]));
			}
		}
		r_cage.level_first.push_back(r_cage.tet_blas.size());
		r_cage.level_sources.push_back(r_surface.sources);
		r_cage.piece_triangles += p_level.piece_triangle_count();
		return true;
	};

	RD::AccelerationStructureGeometry whole;
	if (!add_level(p_build.levels[0], p_build.meshes[0], r_cage.surface, r_cage.mesh, &whole)) {
		_free_cage_surface(r_cage);
		return;
	}
	r_cage.fine_corners = cage.cage_vertices.size();

	// Interpolation of every L0 corner in a level's tets (the first that holds it), for the error of that level.
	const auto add_interpolation = [&](uint32_t p_level, bool p_extrapolate) {
		const uint32_t first = r_cage.level_first[p_level], end = r_cage.level_first[p_level + 1];
		for (uint32_t c = 0; c < r_cage.fine_corners; c++) {
			const Vector3 &point = cage.cage_vertices[c];
			bool found = false;
			for (uint32_t t = first; t < end && !found; t++) {
				const float *m = &r_cage.tet_rest_inverse[t * 12];
				// The point in the tet's unit frame: lambda 1-3, and lambda 0 = 1 - their sum.
				float l[4];
				for (int row = 0; row < 3; row++) {
					l[row + 1] = m[row * 4] * point.x + m[row * 4 + 1] * point.y + m[row * 4 + 2] * point.z + m[row * 4 + 3];
				}
				l[0] = 1.0f - l[1] - l[2] - l[3];
				const float tolerance = -1e-4f;
				if (!p_extrapolate && (l[0] < tolerance || l[1] < tolerance || l[2] < tolerance || l[3] < tolerance)) {
					continue;
				}
				for (int k = 0; k < 4; k++) {
					r_cage.interp_corners.push_back(r_cage.tet_corners[t * 4 + k]);
					r_cage.interp_weights.push_back(l[k]);
				}
				found = true;
			}
			if (!found) {
				for (int k = 0; k < 4; k++) {
					r_cage.interp_corners.push_back(UINT32_MAX);
					r_cage.interp_weights.push_back(0.0f);
				}
			}
		}
	};

	// Coarser levels (the worker kept those with fewer tets than the level before).
	for (uint32_t k = 1; k < p_build.levels.size(); k++) {
		RTSurfaceData level_surface;
		RID level_mesh;
		const bool ok = add_level(p_build.levels[k], p_build.meshes[k], level_surface, level_mesh, nullptr);
		if (level_mesh.is_valid()) {
			r_cage.level_meshes.push_back(level_mesh);
		}
		if (!ok) {
			_free_cage_surface(r_cage);
			return;
		}
		add_interpolation(r_cage.level_count() - 1, false);
	}

	// The rigid level: every L0 piece in one BLAS, moved by the affine of the L0 tet whose centre is lowest.
	{
		uint32_t reference = 0;
		for (uint32_t t = 1; t < r_cage.level_first[1]; t++) {
			if (r_cage.tet_center[t].y < r_cage.tet_center[reference].y) {
				reference = t;
			}
		}
		r_cage.rigid_blas = _create_blas({ &whole, 1 }, false, false, name, r_dirty_blas_list);
		if (!r_cage.rigid_blas.is_valid()) {
			_free_cage_surface(r_cage);
			return;
		}
		r_cage.tet_blas.push_back(r_cage.rigid_blas);
		r_cage.tet_geometry.push_back(r_cage.surface.geometry);
		for (int c = 0; c < 4; c++) {
			r_cage.tet_corners.push_back(r_cage.tet_corners[reference * 4 + c]);
		}
		r_cage.tet_center.push_back(r_cage.tet_center[reference]);
		for (int i = 0; i < 12; i++) {
			r_cage.tet_rest_inverse.push_back(r_cage.tet_rest_inverse[reference * 12 + i]);
		}
		r_cage.level_first.push_back(r_cage.tet_blas.size());
		r_cage.level_sources.push_back(r_cage.surface.sources);
		add_interpolation(r_cage.level_count() - 1, true);
	}

	// The corners for animation.
	RenderingServerTypes::SurfaceData corner_points;
	ERR_FAIL_COND(RenderingServer::get_singleton()->mesh_create_surface_data_from_arrays(&corner_points, RSE::PRIMITIVE_TRIANGLES, _rt_cage_corner_arrays(arrays, corners, source_vertex_count), Array(), Dictionary(), flags) != OK);
	r_cage.point_mesh = mesh_storage->mesh_allocate();
	mesh_storage->mesh_initialize(r_cage.point_mesh);
	mesh_storage->mesh_add_surface(r_cage.point_mesh, corner_points);
	r_cage.corner_count = corners.cage_vertices.size();
	r_cage.built = true;
	String levels;
	for (uint32_t l = 0; l < r_cage.level_count(); l++) {
		levels += (l ? ", " : "") + itos(r_cage.level_tet_count(l));
	}
	print_verbose(vformat("Raytracing: caged mesh surface %d: %d triangles into %d tets, %d pieces; tets per level %s; %d corners.", p_build.request.cache_key, p_build.indices.is_empty() ? source_vertex_count / 3 : uint32_t(p_build.indices.size()) / 3, cage.tet_count(), r_cage.piece_triangles, levels, r_cage.corner_count));
}

void RenderRaytracing::_free_cage_surface(RTCageSurface &r_cage) {
	for (RID &blas : r_cage.tet_blas) {
		_free_blas_resources(blas_transform_pool, blas, nullptr, 0);
	}
	// The rigid level's BLAS is the last of tet_blas.
	r_cage.rigid_blas = RID();
	r_cage.tet_blas.clear();
	r_cage.tet_geometry.clear();
	r_cage.tet_center.clear();
	for (RID &level_mesh : r_cage.level_meshes) {
		RendererRD::MeshStorage::get_singleton()->mesh_free(level_mesh);
	}
	r_cage.level_meshes.clear();
	r_cage.level_sources.clear();
	r_cage.level_first.clear();
	r_cage.interp_corners.clear();
	r_cage.interp_weights.clear();
	r_cage.fine_corners = 0;
	_free_blas_resources(blas_transform_pool, r_cage.surface.blas, &r_cage.surface.blas_transform, 1);
	r_cage.surface = RTSurfaceData();
	if (r_cage.mesh.is_valid()) {
		RendererRD::MeshStorage::get_singleton()->mesh_free(r_cage.mesh);
		r_cage.mesh = RID();
	}
	if (r_cage.point_mesh.is_valid()) {
		RendererRD::MeshStorage::get_singleton()->mesh_free(r_cage.point_mesh);
		r_cage.point_mesh = RID();
	}
	r_cage.corner_count = 0;
	r_cage.tet_corners.clear();
	r_cage.tet_rest_inverse.clear();
	r_cage.piece_triangles = 0;
	r_cage.built = false;
}

// Whether a kept slot of any view queues a job of the cage. The slots know the BLASes in their TLAS entries, but a cage
// job's tets are written on the GPU.
bool RenderRaytracing::_persistent_cage_referenced(const RTCageSurface *p_cage) const {
	for (const KeyValue<RTViewportStateKey, RTViewportState *> &kv : viewport_states) {
		const RTPersistentInstances *p = kv.value->persistent;
		if (!p) {
			continue;
		}
		for (uint32_t i = 0; i < p->cage_jobs_end; i++) {
			if (p->cage_infos[i].live && p->cage_infos[i].cage == p_cage) {
				return true;
			}
		}
	}
	return false;
}

// Frees the cages no instance traced for a while. After a pause in path tracing that is every cage, while the view has
// already chosen the slots it keeps (_open_plan_arena() runs before prepare_frame()): those hold theirs.
void RenderRaytracing::_evict_cage_surfaces(uint32_t p_frame) {
	static const uint32_t CAGE_TTL = 120; // Frames a cage stays after its last use.
	LocalVector<uint32_t> expired;
	for (const KeyValue<uint32_t, RTCageSurface *> &kv : cage_surfaces) {
		if (p_frame - kv.value->last_used_frame <= CAGE_TTL) {
			continue;
		}
		bool held = _persistent_cage_referenced(kv.value);
		for (const RID &blas : kv.value->tet_blas) {
			if (held) {
				break;
			}
			held = _persistent_blas_referenced(blas);
		}
		if (!held) {
			expired.push_back(kv.key);
		}
	}
	for (uint32_t key : expired) {
		RTCageSurface *cage = cage_surfaces[key];
		if (cage->built) {
			cage_version++;
			_note_mesh_change((uint64_t(cage->rid_version) << 32) | (key >> 8));
		}
		_free_cage_surface(*cage);
		memdelete(cage);
		cage_surfaces.erase(key);
	}
}

bool RenderRaytracing::is_cage_animated_surface(const void *p_surf, RTVertexCapture::Mode p_mode) const {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	// Skinned and blend-shape surfaces deform before vertex() runs, so their corners would miss it: they keep far-rest.
	return cage_allowed(p_surf) && surf->shader && surf->shader->rt_capture.far_rest && !surf->owner->mesh_instance.is_valid() && is_capture_surface(p_surf, p_mode);
}

const RenderRaytracing::CageCapture *RenderRaytracing::get_cage_capture(const void *p_surf, const LocalVector<RTCaptureRequest> &p_requests) const {
	const CageCapture *capture = cage_captures.getptr(p_surf);
	if (!capture || capture->request >= p_requests.size() || !p_requests[capture->request].recorded) {
		return nullptr;
	}
	return capture;
}

// Points the rest record passes may draw a frame, nearest tiles first (a meadow tile draws about 100k). Their only
// output is 64 bytes a copy; the dynamic BLAS budget doesn't apply, as they build no BLAS.
static constexpr uint64_t RT_REST_RECORD_COPIES_PER_FRAME = 2u * 1024u * 1024u;
// Frames a tile's rest records outlive its last listing (out of range, freed, relinked): then their memory goes.
static constexpr uint32_t RT_REST_TILE_KEEP_FRAMES = 120;
// Grass patches: triangles baked and built a frame (one patch always is). A tile's first patch hardly waits: the whole
// field's blades as instances, for the few frames a small budget takes at start, would size the TLAS and its record
// buffers for good.
static constexpr uint64_t RT_REST_PATCH_TRIANGLES_PER_FRAME = 512u * 1024u;
static constexpr uint64_t RT_REST_FIRST_PATCH_TRIANGLES_PER_FRAME = 8u * 1024u * 1024u;
// Rest records vertex() makes from the main camera (a grass blade widens towards it) keep the camera they were made with
// until its direction from the tile's nearest point may have turned by this much (rad), and a tile whose materials or
// maps change all the time refreshes at most every so many frames. Meanwhile the patch stays: a rested blade is under
// a pixel wide, so either error stays a small part of a pixel (Schaufler 1996's bound for reusing an impostor; NVIDIA's
// ray tracing guide on skipping BLAS updates by distance and size). docs/ideas/grass-patches.md, "While the view moves".
static constexpr float RT_REST_VIEW_ERROR = 0.1f;
static constexpr uint32_t RT_REST_REFRESH_FRAMES = 8;
// Patches baked while the view moves are replaced soon, so they aren't compacted: every compaction moves a BLAS, and
// every move writes the whole TLAS input again. Once the view stood within RT_REST_STILL_DISTANCE (m) for this many
// frames they are baked once more, to be compacted.
static constexpr uint32_t RT_REST_PATCH_STILL_FRAMES = 120;
static constexpr float RT_REST_STILL_DISTANCE = 0.25f;
// A camera that moves this far (m) in a frame was cut, not moved: for this many frames (a record pass, its count's way
// back and the bakes) the tiles whose records are of the old camera are redone on the first patches' budget.
static constexpr float RT_REST_CUT_DISTANCE = 5.0f;
static constexpr uint32_t RT_REST_CUT_FRAMES = 16;
// Another view takes over a tile's records only from this much nearer (squared), so two views don't trade it.
static constexpr float RT_REST_VIEW_TAKEOVER = 0.7f;
// Copies the shared index buffer of a blade mesh starts with: a tile's cap, so it never grows under its BLASes.
static constexpr uint32_t RT_REST_PATCH_INDEX_COPIES = 65536;
// Diced record sets of surfaces not planned for this long are dropped (well past their captures' own lifetime).
static constexpr uint64_t RT_DICE_RECORDS_KEEP_FRAMES = 600;

// Queues the rest record pass of every rest variants tile that rests or may rest soon and whose records are missing or
// out of date: vertex 0 of each copy writes its RT_REST_VARIANT and RT_REST_TRANSFORM (IN_RT_REST) to the arena, which
// copy_rest_records() moves into the tile's own buffer. Records of tiles left unlisted are freed a few seconds on.
void RenderRaytracing::_collect_rest_records(const RenderDataRD *p_render_data, const RTPlanContext &p_ctx, LocalVector<RTCaptureRequest> &r_requests, uint64_t &r_arena_size) {
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	if (!rest_tiles.is_empty() && frame % 30 == 0) {
		LocalVector<const void *> stale;
		for (const KeyValue<const void *, RestTile> &E : rest_tiles) {
			if (frame - E.value.frame > RT_REST_TILE_KEEP_FRAMES) {
				stale.push_back(E.key);
			}
		}
		for (const void *key : stale) {
			RestTile &tile = rest_tiles[key];
			_free_rest_patch(tile);
			_free_rid_if_valid(tile.records);
			_free_rid_if_valid(tile.next_records);
			rest_tiles.erase(key);
		}
		// A tile at rest keeps one buffer: the spare its last record pass swapped out goes once no pass has used it for
		// as long as an unlisted tile is kept (frames that traced it are long done), and the next pass makes it anew.
		for (KeyValue<const void *, RestTile> &E : rest_tiles) {
			RestTile &tile = E.value;
			if (tile.next_records.is_valid() && !tile.counting && frame - tile.recorded_frame > RT_REST_TILE_KEEP_FRAMES) {
				_free_rid_if_valid(tile.next_records);
				tile.next_capacity = 0;
			}
		}
	}
	if (rest_view.distance <= 0.0f || !p_render_data->rt_rest_variant_sets) {
		return;
	}
	const PagedArray<RenderGeometryInstance *> &instances = *p_render_data->rt_instances;
	const Transform3D &camera = p_render_data->scene_data->cam_transform;
	const Vector3 main_camera = p_render_data->scene_data->main_cam_transform.origin;
	const void *view_key = p_render_data->render_buffers.ptr();
	RestViewState *view = nullptr;
	for (uint32_t i = 0; i < rest_views.size();) {
		if (rest_views[i].key != view_key && frame - rest_views[i].frame > RT_REST_TILE_KEEP_FRAMES) {
			rest_views.remove_at_unordered(i);
			continue;
		}
		if (rest_views[i].key == view_key) {
			view = &rest_views[i];
		}
		i++;
	}
	if (!view) {
		rest_views.push_back({ view_key, frame, main_camera, main_camera });
		rest_cut_frame = frame;
	} else {
		const bool jumped = main_camera.distance_squared_to(view->camera) > RT_REST_CUT_DISTANCE * RT_REST_CUT_DISTANCE;
		if (jumped && !view->jumped) {
			rest_cut_frame = frame;
		}
		view->jumped = jumped;
		if (main_camera.distance_squared_to(view->still_camera) > RT_REST_STILL_DISTANCE * RT_REST_STILL_DISTANCE) {
			view->still_camera = main_camera;
			rest_moved_frame = frame;
		}
		view->camera = main_camera;
		view->frame = frame;
	}
	const bool cut = frame - rest_cut_frame < RT_REST_CUT_FRAMES;
	LocalVector<RestRecordCandidate> &candidates = rest_record_candidates;
	candidates.clear();
	for (uint32_t i = 0; i < (uint32_t)instances.size(); i++) {
		const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
				static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(instances[i]);
		if (!inst || inst->rt_rest_variant_set == 0 || !inst->data || inst->data->base_type != RSE::INSTANCE_MULTIMESH) {
			continue;
		}
		RTInstanceSource source;
		if (!_rt_instance_source(inst->data->base_type, inst->data->base, source) || source.count == 0 || source.count > 65536 || source.world_space) {
			continue; // The record table holds a copy in 16 bits.
		}
		if (!source.gpu_buffer.is_valid() || source.stride < 12) {
			continue; // The live list's pass reads the copies' 3D transforms (_add_rest_variant_records() asks the same).
		}
		for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
			if (!surf->shader || !surf->shader->rt_capture.rest_variants || !_rests_far(surf) || !is_capture_surface(surf, p_ctx.capture_mode) ||
					surf->shader->rt_capture.dependencies.mask == RTVertexCapture::DEP_UNKNOWN || !_rest_distance_test(surf, false)) {
				continue;
			}
			RestTile &tile = rest_tiles[surf];
			tile.frame = frame;
			const LocalVector<RenderGeometryInstance *> *variants = p_render_data->rt_rest_variant_sets->getptr(inst->rt_rest_variant_set);
			const uint32_t variant_count = variants ? variants->size() : 0;
			if (tile.multimesh != inst->data->base.get_id() || tile.set != inst->rt_rest_variant_set || tile.variant_count != variant_count) {
				// Another MultiMesh, or relinked: its records and live list start over.
				tile.multimesh = inst->data->base.get_id();
				tile.set = inst->rt_rest_variant_set;
				tile.variant_count = variant_count;
				tile.ready = false;
				tile.counting = false;
				tile.next_ready = false;
				tile.patch_current = false;
				tile.generation++; // A count on its way is for the old one.
				tile.inputs = RTVertexCapture::Stamps();
			}
			if (variant_count == 0) {
				continue;
			}
			RTVertexCapture::Layout layout = _rt_capture_layout(surf->surface);
			layout.instance_count = source.count;
			// At rest nothing moves: the records follow the node, its records and what vertex() reads, not time or view.
			const uint32_t all_dependencies = RTVertexCapture::surface_dependencies(surf->shader->rt_capture, false);
			const uint32_t dependencies = all_dependencies & ~uint32_t(RTVertexCapture::DEP_TIME | RTVertexCapture::DEP_CAMERA);
			const RTVertexCapture::Stamps inputs = _capture_inputs(plan_workspace.serial, surf, dependencies, p_ctx.view_stamps, tile.inputs, layout, source.last_change);
			if (tile.ready && tile.copies != source.count) {
				tile.ready = false; // Its records no longer match the copies.
				if (tile.next_ready) {
					tile.next_ready = false; // Nor do the next ones.
					tile.counting = false;
				}
			}
			const AABB &aabb = inst->transformed_aabb;
			const Vector3 nearest = rest_view.camera.clamp(aabb.position, aabb.position + aabb.size);
			const float distance_squared = nearest.distance_squared_to(rest_view.camera);
			// The records follow one view: the nearest of those that list the tile.
			if (tile.view == view_key || frame - tile.view_frame > 1 || distance_squared < tile.view_distance_squared * RT_REST_VIEW_TAKEOVER) {
				tile.view = view_key;
				tile.view_frame = frame;
				tile.view_distance_squared = distance_squared;
			}
			// That view moved far enough to make the records anew from it; until then they keep the camera they have.
			const bool view_moved = !tile.ready || (tile.view == view_key && (all_dependencies & RTVertexCapture::DEP_CAMERA) && tile.record_camera.distance_squared_to(main_camera) > RT_REST_VIEW_ERROR * RT_REST_VIEW_ERROR * distance_squared);
			// One record pass at a time: the next waits for this one's count. Its vertex() reads the world's maps through
			// global uniforms, which can change every frame; the tile traces its current records meanwhile.
			if (tile.counting || (tile.ready && !view_moved && RTVertexCapture::needs_recapture(true, tile.inputs, inputs, dependencies) == RTVertexCapture::RECAPTURE_NONE)) {
				continue;
			}
			if (tile.ready && tile.patch_current && tile.mm_change == source.last_change && !(cut && view_moved) && (rest_patches_waited > 0 || frame - tile.recorded_frame < RT_REST_REFRESH_FRAMES)) {
				continue; // Its patch holds the same copies: its turn comes.
			}
			candidates.push_back({ surf, layout, inputs, inst->transform, distance_squared, tile.set, variant_count, tile.ready, tile.recorded_frame, view_moved ? main_camera : tile.record_camera,
					source.gpu_buffer, uint32_t(source.current_offset * source.stride), uint32_t(source.stride), source.last_change });
		}
	}
	candidates.sort();
	RD *rd = RD::get_singleton();
	uint64_t points = 0;
	for (const RestRecordCandidate &c : candidates) {
		if (points > 0 && points + c.layout.instance_count > RT_REST_RECORD_COPIES_PER_FRAME) {
			break;
		}
		points += c.layout.instance_count; // One point a copy: its vertex 0.
		// The pass writes its records straight into the tile's next records (the records the tile traces stay as they
		// are until the live count is back), so they take no arena space and need no copy.
		RestTile &tile = rest_tiles[c.surf];
		if (c.layout.instance_count > tile.next_capacity || !tile.next_records.is_valid()) {
			_free_rid_if_valid(tile.next_records);
			tile.next_capacity = c.layout.instance_count;
			// 64 bytes a copy, then the live list (rest_records_compact.glsl), 4 bytes a copy.
			tile.next_records = rd->storage_buffer_create(uint64_t(tile.next_capacity) * 68u, {}, 0, RD::BUFFER_CREATION_AS_STORAGE_BIT | RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
			rd->set_resource_name(tile.next_records, "RT grass rest records");
		}
		RTCaptureRequest request;
		request.surf = c.surf;
		request.layout = c.layout;
		request.layout.has_normal = false;
		request.layout.has_tangent = false;
		request.layout.has_rest = false;
		request.arena_offset = 0;
		request.rest_records = true;
		request.output = tile.next_records;
		RTVertexCapture::DrawParams params = RTVertexCapture::make_draw_params(request.layout, 0, c.transform, camera, Vector3());
		params.flags = RTVertexCapture::DRAW_FLAG_IN_REST | RTVertexCapture::DRAW_FLAG_RECORDS;
		for (int i = 0; i < 3; i++) {
			params.view_sides[i] = float(c.camera[i]); // MAIN_CAM_INV_VIEW_MATRIX's position in this pass.
		}
		RestRecordCopy copy;
		copy.surf = c.surf;
		copy.request = r_requests.size();
		copy.copies = c.layout.instance_count;
		copy.set = c.set;
		copy.variant_count = c.variant_count;
		copy.inputs = c.inputs;
		copy.camera = c.camera;
		copy.mm_buffer = c.mm_buffer;
		copy.mm_first = c.mm_first;
		copy.mm_stride = c.mm_stride;
		copy.mm_change = c.mm_change;
		rest_record_copies.push_back(copy);
		r_requests.push_back(request);
		capture_params.push_back(params);
	}
}

// Hands this frame's recorded rest records (written into their tiles' next records) to the live list compaction; the
// tiles trace them once their live counts are back.
void RenderRaytracing::copy_rest_records(const LocalVector<RTCaptureRequest> &p_requests) {
	RD *rd = RD::get_singleton();
	RestLivePending pending;
	LocalVector<RestRecordCopy> compacted;
	for (const RestRecordCopy &copy : rest_record_copies) {
		if (copy.request >= p_requests.size() || !p_requests[copy.request].recorded) {
			continue;
		}
		RestTile *tile = rest_tiles.getptr(copy.surf);
		if (!tile || !tile->next_records.is_valid() || copy.copies > tile->next_capacity) {
			continue;
		}
		tile->next_copies = copy.copies;
		tile->set = copy.set;
		tile->variant_count = copy.variant_count;
		tile->inputs = copy.inputs;
		tile->record_camera = copy.camera;
		tile->next_mm_change = copy.mm_change;
		tile->recorded_frame = RSG::rasterizer->get_frame_number();
		// They replace the current ones once their live count is back (_apply_rest_live_counts()).
		tile->counting = true;
		tile->generation++;
		pending.tiles.push_back(copy.surf);
		pending.generations.push_back(tile->generation);
		compacted.push_back(copy);
	}
	rest_record_copies.clear();
	if (pending.tiles.is_empty() || !rest_compact_shader.pipeline.is_valid()) {
		return;
	}

	// Each tile's live list, then their counts, read back.
	const uint32_t count = pending.tiles.size();
	if (count > rest_live_count_capacity || !rest_live_count_buffer.is_valid()) {
		_free_rid_if_valid(rest_live_count_buffer);
		rest_live_count_capacity = MAX(count, 64u);
		rest_live_count_buffer = rd->storage_buffer_create(uint64_t(rest_live_count_capacity) * 16u);
		rd->set_resource_name(rest_live_count_buffer, "RT grass rest live counts");
	}
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, rest_compact_shader.pipeline);
	for (uint32_t i = 0; i < count; i++) {
		const RestTile &tile = rest_tiles[pending.tiles[i]];
		// A tile's two record buffers take turns: both sets are made once.
		const RID uniform_set = UniformSetCacheRD::get_singleton()->get_cache(rest_compact_shader.version_shader, 0,
				RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, tile.next_records),
				RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, rest_live_count_buffer),
				RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, compacted[i].mm_buffer));
		const uint32_t push[8] = { tile.next_copies, tile.variant_count, i, compacted[i].mm_first, compacted[i].mm_stride, 0, 0, 0 };
		rd->compute_list_bind_uniform_set(list, uniform_set, 0);
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch(list, 1, 1, 1);
	}
	rd->compute_list_end();
	const uint64_t ticket = rest_live_next_ticket++;
	if (rd->buffer_get_data_async(rest_live_count_buffer, callable_mp_static(&RenderRaytracing::_on_rest_live_counts_read).bind(ticket), 0, count * 16u) == OK) {
		_rt_rest_owner = this;
		rest_live_pending.insert(ticket, pending);
	} else {
		for (const void *surf : pending.tiles) {
			rest_tiles[surf].counting = false; // Recorded again next frame.
		}
	}
}

// Called by RenderingDevice as it begins a later frame: applied before the next TLAS build.
void RenderRaytracing::_on_rest_live_counts_read(const PackedByteArray &p_data, uint64_t p_ticket) {
	if (_rt_rest_owner == nullptr) {
		return;
	}
	RestLiveReadback readback;
	readback.ticket = p_ticket;
	readback.data = p_data;
	_rt_rest_owner->rest_live_readbacks.push_back(readback);
}

// The new records become the traced ones; the old buffer takes the next record pass. Frames still tracing it are ordered
// before that pass's copy by the frames' full barriers.
void RenderRaytracing::_take_next_rest_records(RestTile &r_tile) {
	SWAP(r_tile.records, r_tile.next_records);
	SWAP(r_tile.capacity, r_tile.next_capacity);
	r_tile.copies = r_tile.next_copies;
	r_tile.address = RD::get_singleton()->buffer_get_device_address(r_tile.records);
	r_tile.live = r_tile.next_live;
	r_tile.hash = r_tile.next_hash;
	r_tile.mm_change = r_tile.next_mm_change;
	r_tile.changed_frame = RSG::rasterizer->get_frame_number();
	r_tile.next_ready = false;
	r_tile.counting = false;
	r_tile.patch_current = false;
	r_tile.ready = true;
}

// Tiles whose live count came back trace on their variants, unless a later record pass replaced their records.
void RenderRaytracing::_apply_rest_live_counts() {
	for (const RestLiveReadback &readback : rest_live_readbacks) {
		const RestLivePending *pending = rest_live_pending.getptr(readback.ticket);
		if (!pending) {
			continue;
		}
		const uint32_t *counts = reinterpret_cast<const uint32_t *>(readback.data.ptr());
		const uint32_t count = MIN(pending->tiles.size(), uint32_t(readback.data.size() / 16));
		for (uint32_t i = 0; i < count; i++) {
			RestTile *tile = rest_tiles.getptr(pending->tiles[i]);
			if (tile && tile->generation == pending->generations[i]) {
				const uint32_t *words = counts + size_t(i) * 4;
				const uint64_t hash = uint64_t(words[2]) << 32 | words[1];
				const uint32_t live = MIN(words[0], tile->next_copies);
				if (tile->ready && tile->copies == tile->next_copies && tile->live == live && tile->hash == hash) {
					// Nothing that places a live copy changed: the traced records stay, and the patch baked from them.
					tile->mm_change = tile->next_mm_change;
					tile->counting = false;
					continue;
				}
				tile->next_live = live;
				tile->next_hash = hash;
				if (tile->patch_current && live > 0 && tile->ready && tile->copies == tile->next_copies && tile->mm_change == tile->next_mm_change) {
					tile->next_ready = true; // The patch stays until these are baked.
				} else {
					_take_next_rest_records(*tile);
				}
			}
		}
		rest_live_pending.erase(readback.ticket);
	}
	rest_live_readbacks.clear();
}

// RenderingServer.get_perf_feature_counters(): the cells of the sample in use, and those a path may end on
// (raytracing_radiance_cache_inc.glsl: word 0 is the key, 1 the frame last written, 15 the mean's sample count).
void RenderRaytracing::_radiance_cache_sample_read(const PackedByteArray &p_data) {
	const uint32_t *words = reinterpret_cast<const uint32_t *>(p_data.ptr());
	const uint32_t cells = p_data.size() / (16 * sizeof(uint32_t));
	uint32_t newest = 0;
	for (uint32_t i = 0; i < cells; i++) {
		newest = MAX(newest, words[i * 16] != 0 ? words[i * 16 + 1] : 0u);
	}
	uint32_t used = 0;
	uint32_t ready = 0;
	for (uint32_t i = 0; i < cells; i++) {
		const uint32_t *cell = words + i * 16;
		if (cell[0] == 0 || newest - cell[1] >= 32) { // RT_RC_STALE
			continue;
		}
		float samples;
		memcpy(&samples, &cell[15], sizeof(float));
		used++;
		ready += samples >= 4.0f; // RT_RC_MIN_SAMPLES
	}
	perf_feature_set(PERF_RT_RADIANCE_CELLS_PERCENT, cells > 0 ? 100 * used / cells : 0);
	perf_feature_set(PERF_RT_RADIANCE_READY_PERCENT, used > 0 ? 100 * ready / used : 0);
}

#ifdef DEBUG_ENABLED
// BERLENGA_PT_CHECK_ADDRESSES=1 (all builds but release templates): every device address this frame's trace can read, in the
// kept rows as in the frame's own, must lie in a live buffer with room for what the row says is there. Strict validation
// (RTValidation) checks the per-frame rows alone, with slots off. Each problem prints once: RT_BAD_ADDRESS.
static bool rt_check_addresses() {
	static const bool check = OS::get_singleton()->get_environment("BERLENGA_PT_CHECK_ADDRESSES").to_int() != 0;
	return check;
}

struct RTAddressChecker {
	LocalVector<RD::BufferAddressRange> ranges;
	const RD::BufferAddressRange *last = nullptr;
	uint32_t bad = 0;

	RTAddressChecker() {
		RD::get_singleton()->buffer_get_device_address_ranges(ranges);
	}

	void check(uint64_t p_address, uint64_t p_extent, const char *p_what, uint32_t p_index, const char *p_field) {
		if (p_address == 0) {
			return;
		}
		if (!last || p_address < last->address || p_address >= last->address + last->size) {
			last = nullptr;
			uint32_t lo = 0;
			uint32_t hi = ranges.size();
			while (lo < hi) {
				const uint32_t mid = (lo + hi) / 2;
				if (ranges[mid].address <= p_address) {
					lo = mid + 1;
				} else {
					hi = mid;
				}
			}
			if (lo > 0 && p_address < ranges[lo - 1].address + ranges[lo - 1].size) {
				last = &ranges[lo - 1];
			}
		}
		if (last && p_address + MAX(p_extent, uint64_t(1)) <= last->address + last->size) {
			return;
		}
		if (++bad <= 8) {
			print_line(vformat("RT_BAD_ADDRESS %s[%d].%s = 0x%s, %d bytes: %s", p_what, p_index, p_field, String::num_uint64(p_address, 16), p_extent,
					RD::get_singleton()->buffer_describe_device_address(p_address)));
		}
	}

	void check_row(const RT_GeometryData &p_row, const char *p_what, uint32_t p_index) {
		const uint64_t vertices = p_row.vertex_count;
		uint64_t extent = (p_row.flags & RT_GEOM_FLAG_PROCEDURAL) ? MAX(p_row.primitive_count, 1u) * 24ull : vertices * p_row.position_stride;
		if (p_row.normal_byte_offset != RT_OFFSET_NONE) {
			extent = MAX(extent, p_row.normal_byte_offset + vertices * p_row.normal_stride);
		}
		if (p_row.tangent_byte_offset != RT_OFFSET_NONE) {
			extent = MAX(extent, p_row.tangent_byte_offset + vertices * p_row.tangent_stride);
		}
		check(p_row.vertex_buffer_address, extent, p_what, p_index, "vertices");
		uint64_t attribute_rows = vertices;
		if (p_row.flags & RT_GEOM_FLAG_SHARED_ATTRIBUTES) {
			attribute_rows /= MAX(uint64_t(p_row.primitive_count / MAX(p_row.instance_data_primitive_divisor, 1u)), uint64_t(1));
		}
		// A grass patch's hit reads its variant's row for these.
		if (!(p_row.flags & RT_GEOM_FLAG_REST_PATCH)) {
			check(p_row.attribute_buffer_address, attribute_rows * p_row.attribute_stride, p_what, p_index, "attributes");
		}
		if (p_row.index_format != RT_INDEX_FORMAT_NONE) {
			check(p_row.index_buffer_address, uint64_t(p_row.primitive_count) * 3 * (p_row.index_format == RT_INDEX_FORMAT_UINT16 ? 2 : 4), p_what, p_index, "indices");
		}
		check((uint64_t(p_row.prev_vertex_buffer_address_hi) << 32) | p_row.prev_vertex_buffer_address_lo, (p_row.flags & RT_GEOM_FLAG_DICED) ? uint64_t(p_row.primitive_count) * 4 : vertices * 12, p_what, p_index, "previous vertices");
		const uint64_t record_bytes = (p_row.flags & RT_GEOM_FLAG_ASSEMBLY) ? sizeof(RTAssemblyRecords) : uint64_t(p_row.instance_data_layout & 0xFF) * sizeof(float);
		check(p_row.instance_data_address, record_bytes, p_what, p_index, "instance data");
		check(p_row.streamed_clusters_address, 4, p_what, p_index, "streamed clusters");
		check(p_row.emissive_triangles_address, 4, p_what, p_index, "emissive triangles");
	}

	void check_part_records(const RTAssemblyRecords &p_records, const char *p_what, uint32_t p_index) {
		check(p_records.part_address, uint64_t(p_records.part_layout & 0xFF) * sizeof(float) * MAX(p_records.parts, 1u), p_what, p_index, "part records");
		check(p_records.owner_address, uint64_t(p_records.owner_layout & 0xFF) * sizeof(float), p_what, p_index, "owner records");
		check(p_records.owner_list_address, 4, p_what, p_index, "owner list");
	}
};
#endif

// Uploads this frame's rest variant and rest tile tables (_add_rest_variant_records) for the record pass and hits.
void RenderRaytracing::_upload_rest_tables(RTViewportState *p_state) {
	p_state->rest_tile_table_address = 0;
	if (rest_tile_table.is_empty()) {
		rest_variant_table.clear();
		return;
	}
	RD *rd = RD::get_singleton();
#ifdef DEBUG_ENABLED
	if (rt_check_addresses()) {
		RTAddressChecker checker;
		for (uint32_t t = 0; t + 8 <= rest_tile_table.size(); t += 8) {
			const uint32_t *tile = rest_tile_table.ptr() + t;
			const uint32_t copies = tile[6] / 16;
			checker.check(uint64_t(tile[1]) << 32 | tile[0], uint64_t(copies) * (tile[2] & 0xFF) * 4, "rest tile", t / 8, "instance data");
			checker.check(uint64_t(tile[4]) << 32 | tile[3], uint64_t(copies) * 68, "rest tile", t / 8, "records");
		}
	}
#endif
	if (rest_tile_table.size() > rest_tile_table_capacity) {
		_free_rid_if_valid(rest_tile_table_buffer);
		rest_tile_table_capacity = rest_tile_table.size() + rest_tile_table.size() / 2;
		rest_tile_table_buffer = rd->storage_buffer_create(uint64_t(rest_tile_table_capacity) * 4u, {}, 0, RD::BUFFER_CREATION_AS_STORAGE_BIT | RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		rd->set_resource_name(rest_tile_table_buffer, "RT grass rest tile table");
		rest_tile_table_address = rd->buffer_get_device_address(rest_tile_table_buffer);
	}
	rd->buffer_update(rest_tile_table_buffer, 0, rest_tile_table.size() * 4u, rest_tile_table.ptr());
	p_state->rest_tile_table_address = rest_tile_table_address;
	rest_tile_table.clear();
}

void RenderRaytracing::_free_rest_patch(RestTile &r_tile) {
	// The BLAS first: freeing a build input frees the BLASes built from it.
	_free_rid_if_valid(r_tile.patch_blas);
	_free_rid_if_valid(r_tile.patch_vertices);
	r_tile.patch_vertex_capacity = 0;
	_rt_release_shared_indices(r_tile.patch_indices);
	r_tile.patch_current = false;
}

// The whole metre nearest the middle of a tile's copies, in the node's space. A field's tiles share one node, so a tile can
// lie kilometres from its origin, where a float rounds to a share of a blade's width: its patch's vertices are relative to
// this point. Each component fits the 16 bits the rest tile table has for it.
static Vector3i _rest_patch_origin(RID p_multimesh) {
	const Vector3 center = RendererRD::MeshStorage::get_singleton()->multimesh_get_aabb(p_multimesh).get_center();
	return Vector3i(center.round().clampf(-32767.0, 32767.0));
}

// Whether a rested tile is traced as its grass patch this frame: every live copy baked into one BLAS, so the tile is one
// TLAS instance. A blade a TLAS instance is the case NVIDIA's guide warns of (instances whose bounds overlap: a ray
// enters every one of them); its forest demo aggregates far instances the same way (docs/ideas/grass-patches.md).
// Queues the bake when the patch is missing or out of date. New records of the same copies wait for their bake while the
// old patch is traced; otherwise the tile traces its copies one by one until then.
bool RenderRaytracing::_rest_tile_patch(RestTile &r_tile, const RTInstanceSource &p_source, const LocalVector<RenderGeometryInstance *> &p_variants, LocalVector<RID> &r_dirty_blas_list) {
	RestPatchSet *set = rest_patch_sets.getptr(r_tile.set);
	if (!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/grass_patches") || !set || set->version == 0) {
		if (r_tile.next_ready) {
			_take_next_rest_records(r_tile);
		}
		if (r_tile.patch_blas.is_valid()) {
			_free_rest_patch(r_tile);
		}
		return false;
	}
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	const bool views_still = frame - rest_moved_frame >= RT_REST_PATCH_STILL_FRAMES;
	const uint64_t replace_budget = frame - rest_cut_frame < RT_REST_CUT_FRAMES ? RT_REST_FIRST_PATCH_TRIANGLES_PER_FRAME : RT_REST_PATCH_TRIANGLES_PER_FRAME;
	const bool patch_traceable = r_tile.patch_current && r_tile.mm_change == p_source.last_change && r_tile.patch_variants == set->version && RD::get_singleton()->acceleration_structure_is_valid(r_tile.patch_blas);
	bool replaces = false; // A patch still traced until this one is baked.
	if (patch_traceable) {
		const bool still = views_still && frame - r_tile.changed_frame >= RT_REST_PATCH_STILL_FRAMES;
		if (!r_tile.next_ready && !(r_tile.patch_transient && still)) {
			return true;
		}
		const uint64_t next_triangles = uint64_t(r_tile.next_ready ? r_tile.next_live : r_tile.live) * set->primitive_count;
		if (!set->settled || (rest_patch_triangles > 0 && rest_patch_triangles + next_triangles > replace_budget)) {
			rest_patches_waiting++;
			return true;
		}
		replaces = true;
	}
	// New tiles come into view as it moves, so their first patches count too.
	const bool transient = !views_still || (replaces && r_tile.next_ready);
	if (r_tile.next_ready) {
		_take_next_rest_records(r_tile);
	}
	if (r_tile.mm_change != p_source.last_change) {
		return false; // The records are of other copies than the MultiMesh now holds: until the next live count.
	}
	const uint64_t triangles = uint64_t(r_tile.live) * set->primitive_count;
	if (!replaces && (!set->settled || (rest_patch_triangles > 0 && rest_patch_triangles + triangles > (r_tile.patch_blas.is_valid() ? replace_budget : RT_REST_FIRST_PATCH_TRIANGLES_PER_FRAME)))) {
		return false;
	}

	RD *rd = RD::get_singleton();
	_free_rid_if_valid(r_tile.patch_blas);
	r_tile.patch_current = false;
	const RT_GeometryData &source = set->first->geometry;
	const uint32_t index_count = set->primitive_count * 3;
	// A key of its own: no mesh LOD has this level.
	const RTSharedIndicesKey key = { uint64_t(uintptr_t(set->first->mesh_surface)), set->first->surface_counter, RT_SHARED_INDICES_PATCH, set->vertex_count, index_count };
	RTSharedReplicatedIndices *indices = _rt_acquire_shared_indices(key, MAX(r_tile.live, RT_REST_PATCH_INDEX_COPIES));
	ERR_FAIL_NULL_V(indices, false);
	_rt_release_shared_indices(r_tile.patch_indices);
	r_tile.patch_indices = indices;
	const uint32_t vertices = r_tile.live * set->vertex_count;
	// Kept for the next bake unless it is far too big: a tile can lose its blades to snow or mowing.
	if (vertices > r_tile.patch_vertex_capacity || vertices < r_tile.patch_vertex_capacity / 4) {
		_free_rid_if_valid(r_tile.patch_vertices);
		r_tile.patch_vertex_capacity = 0;
		r_tile.patch_vertices = rd->vertex_buffer_create(vertices * 12, {}, RD::BUFFER_CREATION_AS_STORAGE_BIT | RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		ERR_FAIL_COND_V(!r_tile.patch_vertices.is_valid(), false);
		rd->set_resource_name(r_tile.patch_vertices, "RT grass patch vertices");
		r_tile.patch_vertex_capacity = vertices;
	}

	RD::AccelerationStructureGeometry geometry;
	geometry.type = RD::AccelerationStructureGeometry::TYPE_TRIANGLES;
	geometry.flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
	geometry.geometry.triangles.vertex_buffer = r_tile.patch_vertices;
	geometry.geometry.triangles.vertex_stride = 12;
	geometry.geometry.triangles.vertex_count = vertices;
	geometry.geometry.triangles.vertex_format = RD::DATA_FORMAT_R32G32B32_SFLOAT;
	geometry.geometry.triangles.index_buffer = indices->buffer;
	geometry.geometry.triangles.index_count = r_tile.live * index_count;
	r_tile.patch_transient = transient;
	r_tile.patch_blas = rd->blas_create({ &geometry, 1 }, RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT, /*p_compact=*/!transient);
	ERR_FAIL_COND_V(!r_tile.patch_blas.is_valid(), false);
	rd->set_resource_name(r_tile.patch_blas, "RT grass patch BLAS");
	r_dirty_blas_list.push_back(r_tile.patch_blas);

	if (!indices->filled) {
		RestPatchBake fill;
		fill.output = indices->buffer;
		fill.push[0] = indices->copies;
		fill.push[1] = set->vertex_count;
		fill.push[2] = index_count;
		fill.push[3] = source.index_format;
		fill.push[4] = uint32_t(source.index_buffer_address);
		fill.push[5] = uint32_t(source.index_buffer_address >> 32);
		rest_patch_bakes.push_back(fill);
		indices->filled = true;
	}
	if (set->variant_first == UINT32_MAX) {
		set->variant_first = rest_patch_variants.size() / 2;
		for (const RenderGeometryInstance *variant : p_variants) {
			const uint64_t address = rest_variant_geometry[variant].geometry.vertex_buffer_address;
			rest_patch_variants.push_back(uint32_t(address));
			rest_patch_variants.push_back(uint32_t(address >> 32));
		}
	}
	RestPatchBake bake;
	bake.output = r_tile.patch_vertices;
	bake.records = r_tile.records;
	bake.mm_buffer = p_source.gpu_buffer;
	bake.push[0] = r_tile.live;
	bake.push[1] = set->vertex_count;
	bake.push[6] = p_source.current_offset * p_source.stride;
	bake.push[7] = p_source.stride;
	bake.push[8] = r_tile.copies * 16; // The live list's first word.
	bake.push[9] = set->variant_first;
	r_tile.patch_origin = _rest_patch_origin(p_source.base);
	for (int i = 0; i < 3; i++) {
		const float origin = float(r_tile.patch_origin[i]);
		memcpy(&bake.push[12 + i], &origin, sizeof(origin));
	}
	rest_patch_bakes.push_back(bake);
	rest_patch_triangles += triangles;
	rest_patch_stats[4]++;
	rest_patch_stats[5] += triangles;
	r_tile.patch_blades = r_tile.live;
	r_tile.patch_variants = set->version;
	r_tile.patch_frame = frame;
	r_tile.patch_current = true;
	return true;
}

// Bakes this frame's grass patches (_rest_tile_patch()), before the BLAS builds that read them.
void RenderRaytracing::_bake_rest_patches() {
	rest_patch_triangles = 0;
	rest_patches_waited = rest_patches_waiting;
	rest_patches_waiting = 0;
	if (rest_patch_bakes.is_empty()) {
		return;
	}
	RENDER_TIMESTAMP("RT Grass Patches");
	RD *rd = RD::get_singleton();
	_rt_update_or_grow_storage(rest_patch_variant_buffer, rest_patch_variant_capacity, rest_patch_variants.ptr(), rest_patch_variants.size() * 4, "RT grass patch variants");
	const uint32_t max_x = MAX(uint32_t(rd->limit_get(RD::LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_X)), 1u);
	RD::ComputeListID list = rd->compute_list_begin();
	for (const RestPatchBake &bake : rest_patch_bakes) {
		const int mode = bake.records.is_valid() ? RestPatchShader::MODE_VERTICES : RestPatchShader::MODE_INDICES;
		Vector<RD::Uniform> uniforms;
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, bake.output));
		if (mode == RestPatchShader::MODE_VERTICES) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, bake.mm_buffer));
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, bake.records));
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, rest_patch_variant_buffer));
		}
		const RID uniform_set = rd->uniform_set_create(uniforms, rest_patch_shader.version_shader[mode], 0, /*p_linear_pool=*/true);
		ERR_CONTINUE(!uniform_set.is_valid());
		const uint32_t groups = Math::division_round_up(bake.push[0] * bake.push[mode == RestPatchShader::MODE_VERTICES ? 1 : 2], 64u);
		const uint32_t groups_x = MIN(groups, max_x);
		rd->compute_list_bind_compute_pipeline(list, rest_patch_shader.pipeline[mode]);
		rd->compute_list_bind_uniform_set(list, uniform_set, 0);
		rd->compute_list_set_push_constant(list, bake.push, sizeof(bake.push));
		rd->compute_list_dispatch(list, groups_x, Math::division_round_up(groups, groups_x), 1);
		rd->free_rid(uniform_set);
	}
	rd->compute_list_end();
	rest_patch_bakes.clear();
	rest_patch_variants.clear();
}

void RenderRaytracing::_free_rest_tiles() {
	for (KeyValue<const void *, RestTile> &E : rest_tiles) {
		_free_rest_patch(E.value);
		_free_rid_if_valid(E.value.records);
		_free_rid_if_valid(E.value.next_records);
	}
	rest_tiles.clear();
	rest_sets_ready.clear();
	rest_record_copies.clear();
	rest_live_pending.clear();
	rest_live_readbacks.clear();
	_free_rid_if_valid(rest_live_count_buffer);
	rest_live_count_capacity = 0;
	rest_variant_geometry.clear();
	rest_variant_table.clear();
	rest_tile_table.clear();
	rest_patch_sets.clear();
	rest_patch_bakes.clear();
	rest_patch_variants.clear();
	rest_variant_captures.clear();
	_free_rid_if_valid(rest_patch_variant_buffer);
	rest_patch_variant_capacity = 0;
	_free_rid_if_valid(rest_variant_table_buffer);
	_free_rid_if_valid(rest_tile_table_buffer);
	rest_variant_table_capacity = 0;
	rest_tile_table_capacity = 0;
	rest_tile_table_address = 0;
}

// Queues a capture of the cage corners of every rested surface whose cage is built: the material's own vertex() moves
// them, every frame (a few thousand points a cage).
void RenderRaytracing::_collect_cage_captures(const RenderDataRD *p_render_data, RTVertexCapture::Mode p_mode, LocalVector<RTCaptureRequest> &r_requests, uint64_t &r_arena_size) {
	if (!(tet_cages || capture_budget.over) || rest_view.distance <= 0.0f) {
		return;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const PagedArray<RenderGeometryInstance *> &instances = *p_render_data->rt_instances;
	const Transform3D &camera = p_render_data->scene_data->cam_transform;
	// Which instances have a caged surface at rest: every plant is asked, by chunks on the worker pool.
	const uint32_t instance_count = instances.size();
	const bool parallel = _rt_plan_parallel(instance_count);
	const uint32_t chunk_count = parallel ? (instance_count + CAPTURE_BUDGET_CHUNK_SIZE - 1) / CAPTURE_BUDGET_CHUNK_SIZE : 1;
	if (cage_capture_lists.size() < chunk_count) {
		cage_capture_lists.resize(chunk_count);
	}
	const auto list_chunk = [&](uint32_t c) {
		LocalVector<uint32_t> &list = cage_capture_lists[c];
		list.clear();
		const uint32_t end = parallel ? MIN((c + 1) * CAPTURE_BUDGET_CHUNK_SIZE, instance_count) : instance_count;
		for (uint32_t i = c * CAPTURE_BUDGET_CHUNK_SIZE; i < end; i++) {
			const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
					static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(instances[i]);
			if (!inst || !inst->data || inst->data->base_type == RSE::INSTANCE_PARTICLES || (inst->assembly & RenderForwardClustered::ASSEMBLY_PART_COUNT_MASK)) {
				continue; // Parts are traced from their rest mesh (RTTlasBuilder::_gather_mm_surfaces()).
			}
			for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
				if (is_cage_animated_surface(surf, p_mode) && is_rest_surface(surf, true)) {
					list.push_back(i);
					break;
				}
			}
		}
	};
	if (parallel) {
		_rt_for_chunks(chunk_count, list_chunk);
	} else {
		list_chunk(0);
	}
	LocalVector<uint32_t> &caged = cage_capture_lists[0];
	for (uint32_t c = 1; c < chunk_count; c++) {
		for (uint32_t i : cage_capture_lists[c]) {
			caged.push_back(i);
		}
	}
	for (uint32_t i : caged) {
		const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
				static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(instances[i]);
		const bool merged = inst->data->base_type != RSE::INSTANCE_MESH;
		// Most instances have no caged surface: the source is worked out at the first one.
		bool resolved = false;
		RTInstanceSource source;
		Transform3D capture_to_world;
		for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
			if (!is_cage_animated_surface(surf, p_mode) || !is_rest_surface(surf, true) || cage_captures.has(surf)) {
				continue;
			}
			if (!resolved) {
				resolved = true;
				if (Math::is_zero_approx(inst->transform.basis.determinant()) || (merged && !_rt_instance_source(inst->data->base_type, inst->data->base, source))) {
					break;
				}
				capture_to_world = merged && source.world_space ? Transform3D() : inst->transform;
			}
			uint32_t key = 0;
			uint32_t version = 0;
			_surface_cache_key(surf, key, version);
			RTCageSurface *const *cage = cage_surfaces.getptr(key);
			if (!cage || !(*cage)->built || (*cage)->rid_version != version || !(*cage)->point_mesh.is_valid()) {
				continue;
			}
			void *corners = mesh_storage->mesh_get_surface((*cage)->point_mesh, 0u);
			if (!corners) {
				continue;
			}
			RTVertexCapture::Layout layout;
			layout.vertex_count = mesh_storage->mesh_surface_get_vertex_count(corners);
			layout.instance_count = merged ? _rt_drawn_instances(source, false).count : 1;
			if (layout.point_count() == 0 || r_arena_size + layout.total_bytes() > UINT32_MAX) {
				continue;
			}
			RTCaptureRequest request;
			request.surf = surf;
			request.cage_corners = corners;
			request.layout = layout;
			request.arena_offset = uint32_t(r_arena_size);
			CageCapture capture;
			capture.request = r_requests.size();
			capture.arena_word = uint32_t(r_arena_size / 4);
			capture.corner_stride = layout.vertex_count;
			cage_captures.insert(surf, capture);
			r_requests.push_back(request);
			capture_params.push_back(RTVertexCapture::make_draw_params(layout, request.arena_offset, capture_to_world, camera, Vector3()));
			r_arena_size += layout.total_bytes();
		}
	}
}

RenderRaytracing::CageLevelPick RenderRaytracing::pick_cage_level(const void *p_surf, const RTCageSurface &p_cage, uint32_t p_drawn_instance, const AABB &p_world_box) {
	// A copy neither in view nor shadowing it is seen only by bounce rays, whose footprints are far wider than a
	// pixel: it picks its level as if this much farther (NVIDIA's forest demo, outOfFrustumDistanceMultiplier).
	CageLevelPick pick;
	pick.off_view = cage_lod_mode == -2 && cage_lod_off_view_scale > 1.0f && !_rest_view_sees(p_world_box);
	// The copy's level (docs/ideas/cage-lod.md): forced, or the one its read-back errors picked. Until they come, a copy
	// in view starts at L0 (it can only get coarser, so it never pops finer), one off view at the rigid level (only
	// bounces see it while its errors are a few frames away).
	uint32_t level = 0;
	if (cage_lod_mode >= 0) {
		level = uint32_t(cage_lod_mode);
	} else if (cage_lod_mode == -2) {
		const uint64_t key = hash_murmur3_one_64(uint64_t(p_surf), p_drawn_instance);
		CageLod *lod = cage_lod_levels.getptr(key);
		if (!lod) {
			lod = &cage_lod_levels.insert(key, CageLod())->value;
			lod->level = pick.off_view ? uint8_t(MIN(p_cage.level_count() - 1, 3u)) : 0;
		}
		lod->frame = RSG::rasterizer->get_frame_number();
		level = lod->level;
	}
	pick.level = MIN(level, p_cage.level_count() - 1);
	return pick;
}

// This frame's slot of a MultiMesh's records in the cage record sources.
uint32_t RenderRaytracing::_cage_record_source(uint64_t p_mm_address) {
	if (const uint32_t *slot = cage_record_source_slots.getptr(p_mm_address)) {
		return *slot;
	}
	const uint32_t slot = cage_record_sources.size();
	cage_record_source_slots.insert(p_mm_address, slot);
	cage_record_sources.push_back(p_mm_address);
	return slot;
}

uint32_t RenderRaytracing::add_cage_job(const void *p_surf, const RTCageSurface &p_cage, const CageCapture &p_capture, uint32_t p_drawn_instance, const Transform3D &p_capture_to_world, const CageLevelPick &p_pick, uint32_t p_entry_base,
		uint8_t p_mask, uint32_t p_sbt_offset, uint32_t p_flags, uint32_t p_mm_record, uint64_t p_mm_address) {
	const uint32_t level = p_pick.level;
	const uint64_t key = hash_murmur3_one_64(uint64_t(p_surf), p_drawn_instance);
	cage_job_scales.push_back(p_pick.off_view ? cage_lod_off_view_scale : 1.0f);
	const uint32_t count = p_cage.level_tet_count(level);
	cage_jobs_by_level[MIN(level, 3u)]++;
	cage_records_by_level[MIN(level, 3u)] += count;
	cage_off_view_jobs_by_level[MIN(level, 3u)] += p_pick.off_view ? 1 : 0;
	CageJob job;
	job.level = level;
	Transform3D o = p_capture_to_world;
	o.origin -= trace_origin;
	for (int row = 0; row < 3; row++) {
		for (int c = 0; c < 3; c++) {
			job.o[row * 4 + c] = float(o.basis.rows[row][c]);
		}
		job.o[row * 4 + 3] = float(o.origin[row]);
	}
	job.corner_word = p_capture.arena_word + p_drawn_instance * p_capture.corner_stride * 3;
	job.level_first = p_cage.level_table_first;
	job.level_count = p_cage.level_count();
	job.record_count = count;
	job.fine_corners = p_cage.fine_corners;
	job.record_first = cage_record_count;
	job.entry_base = p_entry_base;
	// The id/mask and hit group/flags words of the driver's record, from one written on the CPU.
	RD::AccelerationStructureInstance instance;
	instance.blas = p_cage.tet_blas[0];
	instance.mask = p_mask;
	instance.hit_sbt_range = RD::HitShaderBindingTableRange((1ULL << 32) | uint64_t(SceneShaderRaytracing::rt_sbt_record(p_sbt_offset)));
	instance.flags = BitField<RD::AccelerationStructureInstanceFlagBits>(p_flags);
	uint32_t words[32] = {};
	RD *rd = RD::get_singleton();
	rd->acceleration_structure_instance_encode(instance, reinterpret_cast<uint8_t *>(words));
	if (rd->acceleration_structure_is_partitioned()) {
		// Vulkan's partitioned write record: id, mask, hit group offset and flags in words 18 to 21. Packed as the
		// regular record packs them; tet_cage_transforms.glsl unpacks them.
		job.mask_word = words[19] << 24;
		job.sbt_flags_word = (words[20] & 0x00FFFFFFu) | (words[21] << 24);
	} else {
		job.mask_word = words[12] & 0xFF000000u;
		job.sbt_flags_word = words[13];
	}
	job.mm_record = p_mm_record;
	// Entries shared across MultiMeshes hold no record address: the copy's comes from its MultiMesh's source slot.
	job.mm_source = p_mm_address != 0 ? _cage_record_source(p_mm_address) : 0;
	cage_jobs.push_back(job);
	cage_job_keys.push_back(key);
	cage_record_count += count;
	return job.record_first;
}

// Every built cage's tets, rest inverses and BLAS addresses in one table, rebuilt whenever a cage lands or goes, or a
// BLAS moves.
void RenderRaytracing::_update_cage_table() {
	RD *rd = RD::get_singleton();
	// 64-byte instance records (Vulkan, D3D12), or Vulkan's 104-byte partitioned write records.
	const uint32_t record_size = rd->acceleration_structure_get_instance_size();
	const bool record_layout = (record_size == 64 && (rd->get_device_api_name() == "Vulkan" || rd->get_device_api_name() == "D3D12")) ||
			(record_size == 104 && rd->acceleration_structure_is_partitioned() && rd->get_device_api_name() == "Vulkan");
	cage_gpu_records = cage_shader.pipeline.is_valid() && record_layout;
	mm_gpu_records = mm_records_shader.pipeline.is_valid() && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/gpu_tlas_records") && record_layout;
	const uint64_t relocation = rd->acceleration_structure_get_relocation_serial();
	if (cage_table_version == cage_version && cage_table_relocation == relocation) {
		return;
	}
	cage_table_version = cage_version;
	cage_table_relocation = relocation;
	cage_table_corners.clear();
	cage_table_rest.clear();
	cage_table_blas.clear();
	cage_table_levels.clear();
	cage_table_interp.clear();
	RD::AccelerationStructureInstance instance;
	instance.hit_sbt_range = RD::HitShaderBindingTableRange(1ULL << 32);
	// Both layouts end with the BLAS reference.
	uint32_t words[32] = {};
	const uint32_t address_word = MIN(record_size, uint32_t(sizeof(words))) / 4 - 2;
	for (KeyValue<uint32_t, RTCageSurface *> &kv : cage_surfaces) {
		RTCageSurface &cage = *kv.value;
		if (!cage.built) {
			continue;
		}
		cage.table_first = cage_table_corners.size() / 4;
		cage.level_table_first = cage_table_levels.size() / 4;
		cage.interp_table_first = cage_table_interp.size() / 8;
		for (uint32_t l = 0; l < cage.level_count(); l++) {
			cage_table_levels.push_back(cage.table_first + cage.level_first[l]);
			cage_table_levels.push_back(cage.level_tet_count(l));
			cage_table_levels.push_back(cage.level_first[l]);
			cage_table_levels.push_back(l == 0 ? UINT32_MAX : cage.interp_table_first + (l - 1) * cage.fine_corners);
		}
		for (uint32_t i = 0; i < cage.interp_corners.size(); i += 4) {
			for (int k = 0; k < 4; k++) {
				cage_table_interp.push_back(cage.interp_corners[i + k]);
			}
			for (int k = 0; k < 4; k++) {
				uint32_t bits;
				memcpy(&bits, &cage.interp_weights[i + k], sizeof(bits));
				cage_table_interp.push_back(bits);
			}
		}
		for (uint32_t c : cage.tet_corners) {
			cage_table_corners.push_back(c);
		}
		for (float f : cage.tet_rest_inverse) {
			cage_table_rest.push_back(f);
		}
		for (const RID &tet_blas : cage.tet_blas) {
			instance.blas = tet_blas;
			words[address_word] = words[address_word + 1] = 0;
			if (cage_gpu_records) {
				rd->acceleration_structure_instance_encode(instance, reinterpret_cast<uint8_t *>(words));
			}
			cage_table_blas.push_back(words[address_word]);
			cage_table_blas.push_back(words[address_word + 1]);
		}
	}
	_rt_update_or_grow_storage(cage_tet_buffer, cage_tet_capacity, cage_table_corners.ptr(), cage_table_corners.size() * sizeof(uint32_t), "RT cage tets");
	_rt_update_or_grow_storage(cage_rest_buffer, cage_rest_capacity, cage_table_rest.ptr(), cage_table_rest.size() * sizeof(float), "RT cage rest inverses");
	_rt_update_or_grow_storage(cage_blas_buffer, cage_blas_capacity, cage_table_blas.ptr(), cage_table_blas.size() * sizeof(uint32_t), "RT cage BLAS addresses");
	if (cage_table_interp.is_empty()) {
		cage_table_interp.resize_initialized(8); // Bound even when no cage has a coarser level.
	}
	_rt_update_or_grow_storage(cage_level_buffer, cage_level_capacity, cage_table_levels.ptr(), cage_table_levels.size() * sizeof(uint32_t), "RT cage levels");
	_rt_update_or_grow_storage(cage_interp_buffer, cage_interp_capacity, cage_table_interp.ptr(), cage_table_interp.size() * sizeof(uint32_t), "RT cage level interpolation");
}

// Pairing tables for paired spatial reuse (ReSTIR PT Enhanced, Lin, Kettunen and Wyman, I3D 2026, section 3.1): each
// texel holds the offset to its partner, and the partner's offset points back, so a pixel and its partner share the
// two shifts the pair's spatial reuse needs. Built as the paper does: consecutive pixels share a link index, tiled
// 2 x 2 shuffles (every other one offset by a texel diagonally, wrapping) random-walk the links, and the pixels left
// holding the same link pair up, their offsets close to normal with standard deviation sigma. Long links across the
// edge wrap, so the table tiles. Independent tables; sigma = sqrt(8 / (9 pi)) R matches the mean distance of the
// uniform disk of radius R the reuse used before (R = 16 px). Tables 3 to 7 serve neighbour selection only
// (rendering/pathtracing/indirect_reuse_neighbor_selection) and reach R = 30 px, the radius Junkins et al. (HPG 2026)
// recommend once neighbours are chosen by compatibility (wider reuse keeps the extra correlation down). Each texel:
// table t's (dx, dy) as int8 in uint t / 2, low half for even t.
void RenderRaytracing::_rt_ir_pairing_tables(uint32_t *r_dst) {
	const int n = RT_INDIRECT_REUSE_PAIR_SIZE;
	LocalVector<int32_t> link;
	link.resize(n * n);
	LocalVector<int32_t> first;
	first.resize(n * n / 2);
	for (int table = 0; table < RT_INDIRECT_REUSE_PAIR_TABLES; table++) {
		const double radius = table < 3 ? 16.0 : 30.0;
		const double sigma = Math::sqrt(8.0 / (9.0 * Math::PI)) * radius;
		const int shuffles = int(sigma * sigma / 2.0 + 1.46 / sigma + 1.76 / (sigma * sigma) + 0.656 / (sigma * sigma * sigma) + 0.5);
		RandomPCG rng(0x9e3779b97f4a7c15ull + uint64_t(table) * 0x632be59bd9b4e019ull);
		for (int i = 0; i < n * n; i++) {
			link[i] = i / 2;
		}
		for (int it = 0; it < shuffles; it++) {
			const int o = it & 1;
			for (int by = 0; by < n; by += 2) {
				for (int bx = 0; bx < n; bx += 2) {
					int idx[4];
					for (int k = 0; k < 4; k++) {
						idx[k] = ((by + o + (k >> 1)) % n) * n + (bx + o + (k & 1)) % n;
					}
					// Fisher-Yates over the block's four links.
					for (int k = 3; k > 0; k--) {
						const int j = int(rng.rand() % uint32_t(k + 1));
						SWAP(link[idx[k]], link[idx[j]]);
					}
				}
			}
		}
		for (int i = 0; i < n * n / 2; i++) {
			first[i] = -1;
		}
		for (int i = 0; i < n * n; i++) {
			const int l = link[i];
			if (first[l] < 0) {
				first[l] = i;
				continue;
			}
			const int a = first[l];
			int dx = (i % n) - (a % n);
			int dy = (i / n) - (a / n);
			dx = dx > n / 2 ? dx - n : (dx < -n / 2 ? dx + n : dx);
			dy = dy > n / 2 ? dy - n : (dy < -n / 2 ? dy + n : dy);
			const uint32_t to_i = (uint32_t(uint8_t(int8_t(dx)))) | (uint32_t(uint8_t(int8_t(dy))) << 8);
			const uint32_t to_a = (uint32_t(uint8_t(int8_t(-dx)))) | (uint32_t(uint8_t(int8_t(-dy))) << 8);
			const int word = table / 2;
			const int shift = (table & 1) * 16;
			r_dst[a * RT_INDIRECT_REUSE_PAIR_UINTS + word] |= to_i << shift;
			r_dst[i * RT_INDIRECT_REUSE_PAIR_UINTS + word] |= to_a << shift;
		}
	}
}

// The sky's importance map for its light sample (sky_importance.glsl; raytracing_sky_nee_inc.glsl): one workgroup
// reads the radiance map the trace's miss shader reads and writes the map's levels, before the trace.
void RenderRaytracing::_update_sky_importance(RTViewportState *p_state, RID p_radiance_texture, float p_border_size, bool p_array, bool p_by_need) {
	RD *rd = RD::get_singleton();
	const int variant = p_array ? 1 : 0;
	if (!sky_importance_shader.pipeline[variant].is_valid()) {
		return;
	}
	const bool has_last = p_state->sky_importance_buffer.is_valid();
	if (!has_last) {
		p_state->sky_importance_buffer = rd->storage_buffer_create(RT_SKY_IMPORTANCE_FLOATS * sizeof(float));
		rd->set_resource_name(p_state->sky_importance_buffer, "RT Sky Importance");
	}
	Vector<RD::Uniform> uniforms;
	{
		RD::Uniform u(RD::UNIFORM_TYPE_TEXTURE, 0, p_radiance_texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u(RD::UNIFORM_TYPE_SAMPLER, 1, RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
		uniforms.push_back(u);
	}
	{
		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, p_state->sky_importance_buffer);
		uniforms.push_back(u);
	}
	RID uniform_set = rd->uniform_set_create(uniforms, sky_importance_shader.version_shader[variant], 0, /*p_linear_pool=*/true);
	ERR_FAIL_COND_MSG(!uniform_set.is_valid(), "Couldn't bind the sky importance pass.");
	const struct {
		float border_size;
		uint32_t size;
		uint32_t levels;
		uint32_t flags;
	} push = { p_border_size, uint32_t(RT_SKY_IMPORTANCE_SIZE), uint32_t(RT_SKY_IMPORTANCE_LEVELS), (p_by_need ? 1u : 0u) | (has_last ? 2u : 0u) };
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, sky_importance_shader.pipeline[variant]);
	rd->compute_list_bind_uniform_set(list, uniform_set, 0);
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch(list, 1, 1, 1);
	rd->compute_list_end();
	rd->free_rid(uniform_set);
}

// Sums the emissive surfaces' triangles by the light they send and draws the frame's points on them, into the end of the
// light grid buffer (emissive_pool.glsl). After the
// geometry, material and light grid buffers are written and the vertex captures are done: it reads the triangles as they
// are traced. The trace's own use of the light grid buffer makes it wait for this pass.
void RenderRaytracing::_update_emissive_pool(RTViewportState *p_state) {
	if (p_state->emissive_bins == 0 || !bindless_block || !bindless_block->is_initialized()) {
		return;
	}
	RenderingDevice *rd = RD::get_singleton();
	const bool kept = emissive_pool_shader.bindless_set.is_valid() && rd->uniform_set_is_valid(emissive_pool_shader.bindless_set);
	if (!kept || emissive_pool_shader.bindless_version != bindless_block->get_version()) {
		if (kept) {
			rd->free_rid(emissive_pool_shader.bindless_set);
		}
		emissive_pool_shader.bindless_set = bindless_block->create_uniform_set(emissive_pool_shader.version_shader[EMISSIVE_POOL_DRAW], 1);
		emissive_pool_shader.bindless_version = bindless_block->get_version();
	}
	ERR_FAIL_COND_MSG(!emissive_pool_shader.bindless_set.is_valid(), "Couldn't bind the emissive surfaces' textures.");
	const RID default_buffer = RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer();
	const RID material_buffer = get_material_buffer();
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	Vector<RD::Uniform> uniforms;
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, p_state->geometry_buffer.is_valid() ? p_state->geometry_buffer : default_buffer));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, material_buffer.is_valid() ? material_buffer : default_buffer));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, p_state->light_grid_buffer));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER, 3, material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED)));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER, 4, material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED)));
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER, 5, material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC, RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED)));
	const RID uniform_set = rd->uniform_set_create(uniforms, emissive_pool_shader.version_shader[EMISSIVE_POOL_DRAW], 0, /*p_linear_pool=*/true);
	ERR_FAIL_COND_MSG(!uniform_set.is_valid(), "Couldn't bind the emissive light pool.");
	struct {
		float origin[4];
		uint32_t frame;
		uint32_t level;
		uint32_t pad[2];
	} push = { { float(p_state->rt_origin.x), float(p_state->rt_origin.y), float(p_state->rt_origin.z), 0.0f }, uint32_t(p_state->frame_counter), 0, {} };
	RENDER_TIMESTAMP("PT Emissive Pool");
	RD::ComputeListID list = rd->compute_list_begin();
	const auto dispatch = [&](EmissivePoolMode p_mode, uint32_t p_level, uint32_t p_groups) {
		push.level = p_level;
		rd->compute_list_bind_compute_pipeline(list, emissive_pool_shader.pipeline[p_mode]);
		rd->compute_list_bind_uniform_set(list, uniform_set, 0);
		rd->compute_list_bind_uniform_set(list, emissive_pool_shader.bindless_set, 1);
		rd->compute_list_set_push_constant(list, &push, sizeof(push));
		rd->compute_list_dispatch(list, p_groups, 1, 1);
	};
	const uint32_t groups = Math::division_round_up(p_state->emissive_bins, uint32_t(RT_EMISSIVE_GROUP));
	dispatch(EMISSIVE_POOL_WEIGH, 0, groups);
	rd->compute_list_add_barrier(list);
	dispatch(EMISSIVE_POOL_SUM, 1, Math::division_round_up(groups, uint32_t(RT_EMISSIVE_GROUP)));
	rd->compute_list_add_barrier(list);
	dispatch(EMISSIVE_POOL_SUM, 2, 1);
	if (p_state->emissive_pool_wanted) {
		rd->compute_list_add_barrier(list);
		dispatch(EMISSIVE_POOL_DRAW, 0, RT_EMISSIVE_POOL_RECORDS / RT_EMISSIVE_POOL_GROUP);
	}
	rd->compute_list_end();
	rd->free_rid(uniform_set);
}

// Writes this view's cage block (tet_cage_transforms.glsl): the TLAS records of its animated tets and the cage record
// table, for the TLAS build to append. False, with the block emptied, when it can't.
void RenderRaytracing::_place_gpu_record_jobs(RID p_tlas) {
	thread_local LocalVector<Vector3> centers;
	thread_local LocalVector<uint32_t> counts;
	thread_local LocalVector<uint32_t> partitions;
	centers.clear();
	counts.clear();
	// Trace space, as the records' transforms are.
	for (const CageJob &job : cage_jobs) {
		centers.push_back(Vector3(job.o[3], job.o[7], job.o[11]));
		counts.push_back(job.record_count);
	}
	for (const MMRecordJob &job : mm_record_jobs) {
		const Vector3 c(job.sphere[0], job.sphere[1], job.sphere[2]);
		centers.push_back(Vector3(job.node[0] * c.x + job.node[1] * c.y + job.node[2] * c.z + job.node[3],
				job.node[4] * c.x + job.node[5] * c.y + job.node[6] * c.z + job.node[7],
				job.node[8] * c.x + job.node[9] * c.y + job.node[10] * c.z + job.node[11]));
		counts.push_back(job.count);
	}
	partitions.resize(centers.size());
	RD::get_singleton()->acceleration_structure_tlas_place_gpu_records(p_tlas, trace_origin, Span<Vector3>(centers.ptr(), centers.size()), Span<uint32_t>(counts.ptr(), counts.size()), partitions.ptr());
	uint32_t i = 0;
	for (CageJob &job : cage_jobs) {
		job.partition = partitions[i++];
	}
	for (MMRecordJob &job : mm_record_jobs) {
		job.partition = partitions[i++];
	}
}

bool RenderRaytracing::_write_cage_transforms(RTViewportState *p_state, uint32_t p_key_base, RID p_tlas) {
	p_state->cage_record_first = 0;
	p_state->cage_record_table_address = 0;
	p_state->cage_record_sources_word = 0;
	p_state->rest_tile_table_address = 0;
	// The block also holds the GPU-written records of instanced MultiMesh copies (_write_mm_records).
	const bool cages_ready = cage_gpu_records && capture_arena.is_valid() && cage_tet_buffer.is_valid() && cage_rest_buffer.is_valid() && cage_blas_buffer.is_valid() && cage_level_buffer.is_valid() && cage_interp_buffer.is_valid();
	if (cage_record_count == 0 || (!cage_jobs.is_empty() && !cages_ready) || (!mm_record_jobs.is_empty() && !mm_gpu_records)) {
		const bool lost = cage_record_count > 0;
		cage_jobs.clear();
		cage_job_keys.clear();
		cage_job_scales.clear();
		mm_record_jobs.clear();
		mm_record_job_buffers.clear();
		cage_record_count = 0;
		_upload_rest_tables(p_state); // Grass patches read their tiles' slots without a record of their own.
		return !lost;
	}
	RD *rd = RD::get_singleton();
	if (rd->acceleration_structure_is_partitioned() && p_tlas.is_valid()) {
		_place_gpu_record_jobs(p_tlas);
	}
	const uint32_t record_size = rd->acceleration_structure_get_instance_size();
	if (cage_record_count > cage_records_capacity || record_size != cage_records_size || cage_record_sources.size() > cage_record_sources_capacity) {
		_free_rid_if_valid(cage_records_buffer);
		_free_rid_if_valid(cage_record_table_buffer);
		if (cage_record_count > cage_records_capacity) {
			cage_records_capacity = cage_record_count + cage_record_count / 2;
		}
		cage_record_sources_capacity = MAX(cage_record_sources_capacity, cage_record_sources.size() + cage_record_sources.size() / 2 + 16);
		cage_records_size = record_size;
		cage_records_buffer = rd->storage_buffer_create(uint64_t(cage_records_capacity) * record_size);
		rd->set_resource_name(cage_records_buffer, "RT cage records");
		// Per record its MultiMesh record, then per record its MultiMesh source slot, then the sources' addresses.
		cage_record_table_buffer = rd->storage_buffer_create(uint64_t(cage_records_capacity) * 8 + uint64_t(cage_record_sources_capacity) * 8, {}, 0,
				RD::BUFFER_CREATION_AS_STORAGE_BIT | RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		rd->set_resource_name(cage_record_table_buffer, "RT cage record table");
		// BERLENGA_RT_FILL_RECORD_TABLE=1: every word a pass must write first reads as garbage, so a hit that reads one
		// nobody wrote faults on any device (docs/bench/persistent_mm --scene=bare).
		if (OS::get_singleton()->get_environment("BERLENGA_RT_FILL_RECORD_TABLE").to_int() != 0) {
			Vector<uint8_t> fill;
			fill.resize(uint64_t(cage_records_capacity) * 8 + uint64_t(cage_record_sources_capacity) * 8);
			memset(fill.ptrw(), 0x7E, fill.size());
			rd->buffer_update(cage_record_table_buffer, 0, fill.size(), fill.ptr());
		}
		cage_record_table_address = rd->buffer_get_device_address(cage_record_table_buffer);
	}
	if (!cage_record_sources.is_empty()) {
		rd->buffer_update(cage_record_table_buffer, uint64_t(cage_records_capacity) * 8, cage_record_sources.size() * 8, cage_record_sources.ptr());
	}
	// Their entries are per-frame rows, which follow the persistent ones.
	const uint32_t row_offset = p_state->persistent && p_state->persistent->active ? p_state->persistent->rows_end : 0;
	_upload_rest_tables(p_state);
	if (!mm_record_jobs.is_empty() && !_write_mm_records(p_key_base, row_offset)) {
		cage_jobs.clear();
		cage_job_keys.clear();
		cage_job_scales.clear();
		cage_record_count = 0;
		return false;
	}
	if (cage_jobs.is_empty()) {
		p_state->cage_record_table_address = cage_record_table_address;
		return true;
	}
	_rt_update_or_grow_storage(cage_job_buffer, cage_job_capacity, cage_jobs.ptr(), cage_jobs.size() * sizeof(CageJob), "RT cage jobs");
	Vector<RD::Uniform> uniforms;
	const uint32_t error_bytes = cage_jobs.size() * 16;
	if (error_bytes > cage_error_capacity) {
		_free_rid_if_valid(cage_error_buffer);
		cage_error_capacity = error_bytes + error_bytes / 2;
		cage_error_buffer = rd->storage_buffer_create(cage_error_capacity);
		rd->set_resource_name(cage_error_buffer, "RT cage level errors");
	}
	const RID buffers[] = { capture_arena, cage_tet_buffer, cage_rest_buffer, cage_job_buffer, cage_records_buffer, cage_blas_buffer, cage_record_table_buffer, cage_level_buffer, cage_interp_buffer, cage_error_buffer };
	for (int b = 0; b < 10; b++) {
		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, b, buffers[b]);
		uniforms.push_back(u);
	}
	RID uniform_set = rd->uniform_set_create(uniforms, cage_shader.version_shader, 0, /*p_linear_pool=*/true);
	if (!uniform_set.is_valid()) {
		cage_jobs.clear();
		cage_record_count = 0;
		ERR_FAIL_V_MSG(false, "Couldn't bind the cage transform pass.");
	}
	const uint32_t jobs = cage_jobs.size();
	// Partitioned write records carry their instance index: they follow the CPU's keys.
	const struct {
		uint32_t job_count;
		float growth;
		int32_t lod_mode;
		float lod_tolerance;
		float camera[3];
		uint32_t row_offset;
		uint32_t key_base;
		uint32_t record_words;
		uint32_t sources_word; // Where the per-record sources start in the record table.
		uint32_t pad;
	} push = { jobs, float(RT_CAGE_GROWTH), cage_lod_mode, cage_lod_tolerance, { float(cage_lod_camera.x), float(cage_lod_camera.y), float(cage_lod_camera.z) }, row_offset, p_key_base, record_size / 4, cage_records_capacity, 0 };
	const uint32_t groups_x = MIN(jobs, 65535u);
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, cage_shader.pipeline);
	rd->compute_list_bind_uniform_set(list, uniform_set, 0);
	rd->compute_list_set_push_constant(list, &push, sizeof(push));
	rd->compute_list_dispatch(list, groups_x, (jobs + groups_x - 1) / groups_x, 1);
	rd->compute_list_end();
	rd->free_rid(uniform_set);
	if (cage_lod_mode == -2) {
		const uint64_t ticket = cage_lod_next_ticket++;
		if (rd->buffer_get_data_async(cage_error_buffer, callable_mp_static(&RenderRaytracing::_on_cage_errors_read).bind(ticket), 0, error_bytes) == OK) {
			_rt_cage_owner = this;
			CageLodPending &pending = cage_lod_pending[ticket];
			pending.keys = cage_job_keys;
			pending.scales = cage_job_scales;
			pending.tolerance = cage_lod_tolerance;
		}
	}
	cage_jobs.clear();
	cage_job_keys.clear();
	cage_job_scales.clear();
	cage_job_scales.clear();
	p_state->cage_record_table_address = cage_record_table_address;
	p_state->cage_record_sources_word = cage_record_sources.is_empty() ? 0 : cage_records_capacity;
	return true;
}

uint32_t RenderRaytracing::add_mm_record_job(const MMRecordJob &p_job, RID p_mm_buffer) {
	mm_record_jobs.push_back(p_job);
	MMRecordJob &job = mm_record_jobs[mm_record_jobs.size() - 1];
	job.record_first = cage_record_count;
	cage_record_count += job.count;
	mm_record_job_buffers.push_back(p_mm_buffer);
	return job.record_first;
}

// Writes the records of this view's instanced MultiMesh copies (multimesh_tlas_records.glsl) into the cage block:
// one dispatch for all of them, their workgroups one after the other.
bool RenderRaytracing::_write_mm_records(uint32_t p_key_base, uint32_t p_row_offset) {
	RD *rd = RD::get_singleton();
	// One dispatch for every job (Vulkanised 2026, "GPU driven rendering"; as the batched Instance State): each reaches
	// its MultiMesh's records by device address. A uniform set and a dispatch per MultiMesh was a fifth of the render
	// thread's work on a grass field (docs/ideas/path-tracing-cpu-passes.md).
	uint32_t groups = 0;
	for (uint32_t i = 0; i < mm_record_jobs.size(); i++) {
		MMRecordJob &job = mm_record_jobs[i];
		const uint64_t address = rd->buffer_get_device_address(mm_record_job_buffers[i]);
		if (address == 0) {
			mm_record_jobs.clear();
			mm_record_job_buffers.clear();
			ERR_FAIL_V_MSG(false, "A MultiMesh's records have no device address for the TLAS record pass.");
		}
		job.mm_address[0] = uint32_t(address);
		job.mm_address[1] = uint32_t(address >> 32);
		job.first_group = groups;
		groups += (job.count + 63) / 64;
	}
	_rt_update_or_grow_storage(mm_record_job_buffer, mm_record_job_capacity, mm_record_jobs.ptr(), mm_record_jobs.size() * sizeof(MMRecordJob), "RT MultiMesh record jobs");
	if (!mm_record_view_buffer.is_valid()) {
		mm_record_view_buffer = rd->storage_buffer_create(sizeof(MMRecordView));
		rd->set_resource_name(mm_record_view_buffer, "RT MultiMesh record view");
	}
	rd->buffer_update(mm_record_view_buffer, 0, sizeof(MMRecordView), &mm_record_view);
	// Rest variant jobs' tables (_add_rest_variant_records); a stand-in buffer when there are none.
	if (!rest_variant_table.is_empty()) {
		_rt_update_or_grow_storage(rest_variant_table_buffer, rest_variant_table_capacity, rest_variant_table.ptr(), rest_variant_table.size() * 4, "RT grass rest variant table");
	}
	const RID variant_table = rest_variant_table_buffer.is_valid() ? rest_variant_table_buffer : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer();
	rest_variant_table.clear();
	const uint32_t record_words = rd->acceleration_structure_get_instance_size() / 4;
	const RID buffers[] = { mm_record_job_buffer, cage_records_buffer, cage_record_table_buffer, mm_record_view_buffer, variant_table };
	Vector<RD::Uniform> uniforms;
	for (int b = 0; b < 5; b++) {
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, b + 1, buffers[b]));
	}
	const RID uniform_set = rd->uniform_set_create(uniforms, mm_records_shader.version_shader, 0, /*p_linear_pool=*/true);
	if (uniform_set.is_valid()) {
		RD::ComputeListID list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(list, mm_records_shader.pipeline);
		rd->compute_list_bind_uniform_set(list, uniform_set, 0);
		for (uint32_t i = 0; i < mm_record_job_buffers.size(); i++) {
			// Read by address: declared so the frame graph orders the records' upload before.
			if (i == 0 || mm_record_job_buffers[i] != mm_record_job_buffers[i - 1]) {
				rd->compute_list_add_buffer_usage(list, mm_record_job_buffers[i], false);
			}
		}
		static constexpr uint32_t MAX_GROUPS = 65535; // The guaranteed maxComputeWorkGroupCount.
		for (uint32_t base = 0; base < groups; base += MAX_GROUPS) {
			const uint32_t push[8] = { mm_record_jobs.size(), p_key_base, record_words, p_row_offset, base, 0, 0, 0 };
			rd->compute_list_set_push_constant(list, push, sizeof(push));
			rd->compute_list_dispatch(list, MIN(MAX_GROUPS, groups - base), 1, 1);
		}
		rd->compute_list_end();
		rd->free_rid(uniform_set);
	}
	mm_record_jobs.clear();
	mm_record_job_buffers.clear();
	ERR_FAIL_COND_V_MSG(!uniform_set.is_valid(), false, "Couldn't bind the MultiMesh TLAS record pass.");
	return true;
}

// Called by RenderingDevice as it begins a later frame: kept for the next view's level picks.
void RenderRaytracing::_on_cage_errors_read(const PackedByteArray &p_data, uint64_t p_ticket) {
	if (_rt_cage_owner == nullptr) {
		return;
	}
	CageLodReadback readback;
	readback.ticket = p_ticket;
	readback.data = p_data;
	_rt_cage_owner->cage_lod_readbacks.push_back(readback);
}

// Each copy's next level: the coarsest whose error is under the tolerance at its distance. Going coarser takes a
// quarter of margin, as the errors are a few frames old and the sway may be growing.
void RenderRaytracing::_apply_cage_lod_readbacks() {
	static constexpr float COARSER_MARGIN = 0.75f;
	cage_lod_changed_base += cage_lod_changed.size();
	cage_lod_changed.clear();
	for (const CageLodReadback &readback : cage_lod_readbacks) {
		const CageLodPending *pending = cage_lod_pending.getptr(readback.ticket);
		if (!pending) {
			continue;
		}
		const float *errors = reinterpret_cast<const float *>(readback.data.ptr());
		const uint32_t jobs = MIN(pending->keys.size(), uint32_t(readback.data.size() / 16));
		for (uint32_t j = 0; j < jobs; j++) {
			CageLod *lod = cage_lod_levels.getptr(pending->keys[j]);
			if (!lod) {
				continue;
			}
			const float *e = errors + j * 4;
			const float tolerance = pending->tolerance * e[3] * (j < pending->scales.size() ? pending->scales[j] : 1.0f);
			uint8_t level = 0;
			for (uint8_t k = 0; k < 3; k++) {
				// A negative error: the cage has no such level.
				if (e[k] >= 0.0f && e[k] <= tolerance * (k + 1 > lod->level ? COARSER_MARGIN : 1.0f)) {
					level = k + 1;
				}
			}
			if (lod->level != level) {
				cage_lod_changed.push_back(pending->keys[j]); // For the jobs kept in persistent slots (stage C4).
			}
			lod->level = level;
		}
		cage_lod_pending.erase(readback.ticket);
	}
	cage_lod_readbacks.clear();
	// Tickets whose read-back never came (the buffer was freed), and copies not traced for a while.
	const uint64_t oldest = cage_lod_next_ticket > 64 ? cage_lod_next_ticket - 64 : 0;
	LocalVector<uint64_t> stale;
	for (const KeyValue<uint64_t, CageLodPending> &kv : cage_lod_pending) {
		if (kv.key < oldest) {
			stale.push_back(kv.key);
		}
	}
	for (uint64_t ticket : stale) {
		cage_lod_pending.erase(ticket);
	}
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	static const int stats_every = OS::get_singleton()->get_environment("RT_CAGE_LOD_STATS").to_int();
	if (stats_every > 0 && frame % uint32_t(stats_every) == 0) {
		uint32_t count[4] = {};
		for (const KeyValue<uint64_t, CageLod> &kv : cage_lod_levels) {
			if (frame - kv.value.frame <= 2) {
				count[MIN(kv.value.level, uint8_t(3))]++;
			}
		}
		// The tet records the cage pass wrote last: TLAS instances the cages add.
		print_line(vformat("RT_CAGE_LOD frame %d copies per level: %d %d %d %d, tet records %d; jobs since last line by level %d %d %d %d, their records %d %d %d %d, off view %d %d %d %d", frame, count[0], count[1], count[2], count[3], cage_record_count_last,
				cage_jobs_by_level[0], cage_jobs_by_level[1], cage_jobs_by_level[2], cage_jobs_by_level[3], cage_records_by_level[0], cage_records_by_level[1], cage_records_by_level[2], cage_records_by_level[3],
				cage_off_view_jobs_by_level[0], cage_off_view_jobs_by_level[1], cage_off_view_jobs_by_level[2], cage_off_view_jobs_by_level[3]));
		for (int l = 0; l < 4; l++) {
			cage_jobs_by_level[l] = 0;
			cage_records_by_level[l] = 0;
			cage_off_view_jobs_by_level[l] = 0;
		}
	}
	if (frame % 64 == 0) {
		stale.clear();
		for (const KeyValue<uint64_t, CageLod> &kv : cage_lod_levels) {
			if (frame - kv.value.frame > 120) {
				stale.push_back(kv.key);
			}
		}
		for (uint64_t key : stale) {
			cage_lod_levels.erase(key);
		}
	}
}

void RenderRaytracing::_free_cage_buffers() {
	_free_rid_if_valid(cage_tet_buffer);
	_free_rid_if_valid(cage_rest_buffer);
	_free_rid_if_valid(cage_blas_buffer);
	_free_rid_if_valid(cage_job_buffer);
	_free_rid_if_valid(cage_records_buffer);
	_free_rid_if_valid(cage_record_table_buffer);
	_free_rid_if_valid(cage_level_buffer);
	_free_rid_if_valid(cage_interp_buffer);
	_free_rid_if_valid(cage_error_buffer);
	cage_error_capacity = 0;
	if (_rt_cage_owner == this) {
		_rt_cage_owner = nullptr;
	}
	cage_tet_capacity = cage_rest_capacity = cage_blas_capacity = cage_job_capacity = cage_records_capacity = 0;
	cage_level_capacity = cage_interp_capacity = 0;
	cage_record_table_address = 0;
	cage_table_version = UINT64_MAX;
	cage_table_relocation = UINT64_MAX;
}

// Captures taken under another mode may belong to surfaces that aren't captured anymore, so all are dropped.
void RenderRaytracing::_update_capture_mode(RTVertexCapture::Mode p_mode) {
	if (int32_t(p_mode) == capture_mode) {
		return;
	}
	capture_mode = int32_t(p_mode);
	capture_mode_version++;
	_free_capture_entry_map(shared_capture_entries, false);
	_free_capture_entry_map(shared_captured_mm_entries, true);
	for (KeyValue<RTViewportStateKey, RTViewportState *> &state : viewport_states) {
		_free_capture_entry_map(state.value->capture_entries, false);
		_free_capture_entry_map(state.value->captured_mm_entries, true);
	}
}

RTCaptureState *RenderRaytracing::_capture_state(const CaptureBinding &p_binding) {
	if (p_binding.merged) {
		RTMergedMMEntry *entry = merged_mm_pool.get_or_null(p_binding.entry);
		return entry ? &entry->capture : nullptr;
	}
	RTDeformedCacheEntry *entry = deformed_pool.get_or_null(p_binding.entry);
	return entry ? &entry->capture : nullptr;
}

void RenderRaytracing::_reset_capture_entry(const CaptureBinding &p_binding) {
	if (p_binding.merged) {
		RTMergedMMEntry *entry = merged_mm_pool.get_or_null(p_binding.entry);
		ERR_FAIL_NULL(entry);
		_reset_merged_mm_entry(*entry);
	} else {
		RTDeformedCacheEntry *entry = deformed_pool.get_or_null(p_binding.entry);
		ERR_FAIL_NULL(entry);
		_reset_deformed_entry(*entry);
	}
}

// Bumping the view number orphans every surface's binding index, so stale indices are never followed.
void RenderRaytracing::_clear_capture_bindings() {
	capture_bindings.clear();
	dice_record_bindings.clear();
	dice_record_first.clear();
	dice_skips.clear();
	capture_view++;
}

void RenderRaytracing::_bind_capture(const void *p_surf, const CaptureBinding &p_binding) {
	if (p_binding.dice_record != UINT32_MAX) {
		// A record diced on its own: chained under its surface, apart from the surface's own (merged) binding.
		const uint32_t *first = dice_record_first.getptr(p_surf);
		CaptureBinding binding = p_binding;
		binding.next_record = first ? *first : UINT32_MAX;
		dice_record_first[p_surf] = dice_record_bindings.size();
		dice_record_bindings.push_back(binding);
		return;
	}
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	surf->rt_capture_view = capture_view;
	surf->rt_capture_binding = capture_bindings.size();
	capture_bindings.push_back(p_binding);
}

RenderRaytracing::CaptureBinding *RenderRaytracing::_capture_binding(const void *p_surf) {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	return surf->rt_capture_view == capture_view ? &capture_bindings[surf->rt_capture_binding] : nullptr;
}

// The material the rasterizer draws the surface with. Its fallback default material is traced as the RT default.
RID RenderRaytracing::_surface_material_rid(const void *p_surf) const {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	return surf->rt_material == owner->scene_shader.default_material ? RID() : surf->rt_material;
}

RTMaterialData *RenderRaytracing::_surface_material(const void *p_surf) {
	const RID material = _surface_material_rid(p_surf);
	return process_material(material, RendererRD::MaterialStorage::get_singleton()->material_get_rt_invalidation_counter(material));
}

// The only point where planning may update the material cache: when p_ctx allows mutation. Null when deferred.
const RTMaterialData *RenderRaytracing::_plan_surface_material(const RTPlanContext &p_ctx, const void *p_surf, uint32_t &r_slot, uint16_t &r_counter) {
	const RID material = _surface_material_rid(p_surf);
	r_counter = p_ctx.material_storage->material_get_rt_invalidation_counter(material);
	const RTMaterialData *mat_data = lookup_material(material, r_counter, r_slot);
	if (mat_data || !p_ctx.allow_mutation) {
		return mat_data;
	}
	r_slot = material.is_valid() ? get_rid_index(material) : UINT32_MAX;
	return process_material(material, r_counter);
}

const RTCaptureState *RenderRaytracing::_peek_capture_state(const CaptureBinding &p_binding) const {
	// get_or_null() doesn't modify the pools; RID_Owner only lacks a const overload.
	return const_cast<RenderRaytracing *>(this)->_capture_state(p_binding);
}

bool RenderRaytracing::_peek_captured(const void *p_surf, const LocalVector<RTCaptureRequest> &p_captures) const {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	if (surf->rt_capture_view != capture_view) {
		return false;
	}
	const CaptureBinding &binding = capture_bindings[surf->rt_capture_binding];
	const RTCaptureState *capture = _peek_capture_state(binding);
	return capture && ((binding.request != UINT32_MAX && p_captures[binding.request].recorded) || capture->stamp != 0);
}

RTPlanContext RenderRaytracing::_make_plan_context(const RenderDataRD *p_render_data, uint32_t p_rt_flags, const LocalVector<RTCaptureRequest> *p_captures) const {
	RTPlanContext ctx;
	ctx.mesh_storage = RendererRD::MeshStorage::get_singleton();
	ctx.material_storage = RendererRD::MaterialStorage::get_singleton();
	ctx.rt_shader = SceneShaderRaytracing::get_singleton();
	ctx.captures = p_captures;
	ctx.versions.material_version = ctx.material_storage->material_get_rt_version();
	ctx.versions.mesh_version = ctx.mesh_storage->mesh_get_rt_invalidation_version();
	// A changed hit group slot rebuilds its material with an unchanged counter, so it invalidates plans like readiness does.
	ctx.versions.ready_version = ctx.rt_shader->get_ready_version() + uint32_t(material_slot_version);
	ctx.versions.capture_mode_version = capture_mode_version;
	ctx.view_stamps.frame = RSG::rasterizer->get_frame_number();
	ctx.view_stamps.mode_version = capture_mode_version;
	ctx.view_stamps.instance_uniforms_version = ctx.material_storage->global_shader_parameters_instance_get_version();
	if (const RenderSceneDataRD *scene_data = p_render_data->scene_data) {
		const uint64_t camera[2] = {
			_rt_hash_bytes(&scene_data->cam_transform, sizeof(Transform3D)),
			_rt_hash_bytes(&scene_data->cam_projection, sizeof(Projection)),
		};
		ctx.view_stamps.camera = _rt_hash_bytes(camera, sizeof(camera));
		ctx.camera_visible_layers = scene_data->camera_visible_layers;
	}
	ctx.rt_flags = p_rt_flags;
	ctx.capture_mode = read_capture_mode();
	ctx.lod = _rt_lod_view(p_render_data);
	ctx.allow_mutation = true;
	return ctx;
}

static _FORCE_INLINE_ void _rt_prefetch(const void *p_address) {
#if defined(__GNUC__) || defined(__clang__)
	__builtin_prefetch(p_address);
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
	_mm_prefetch(static_cast<const char *>(p_address), _MM_HINT_T0);
#else
	(void)p_address;
#endif
}

// Instances per planning task.
static constexpr uint32_t RT_PLAN_CHUNK_SIZE = 64;
static constexpr uint32_t RT_PLAN_PARALLEL_MIN_INSTANCES = 256;

// Strict validation re-plans reused records into one shared arena, so it keeps planning serial.
static bool _rt_plan_parallel(uint32_t p_count) {
#ifdef RT_VALIDATION_ENABLED
	if (rt_validation().strict) {
		return false;
	}
#endif
	return p_count >= RT_PLAN_PARALLEL_MIN_INSTANCES && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/parallel_planning");
}

// BERLENGA_TLAS_CPU_STATS: geometry rows (TLAS entries) pushed per caller since the last RT_TLAS_CPU line, to see which
// instances fill the per-frame geometry upload.
static constexpr uint32_t RT_ROW_SITES = 16;
static std::atomic<uint64_t> rt_rows_by_site[RT_ROW_SITES] = {};
static bool rt_row_stats() {
	static const bool on = OS::get_singleton()->get_environment("BERLENGA_TLAS_CPU_STATS").to_int() > 0;
	return on;
}
#define RT_ROW_SITE(m_site) (row_site = (m_site))
// BERLENGA_TLAS_CPU_STATS: microseconds of add_multimesh_surfaces() by phase (RT_TLAS_MM line): far-plane filter and
// job resolve, merged surfaces, dice records, rest sets and assembly upload, then expanded surfaces by kind (rest
// variants, GPU records, CPU copies) and their persistent slots.
static constexpr uint32_t RT_MM_PHASES = 8;
static uint64_t rt_mm_us[RT_MM_PHASES] = {};
static uint64_t rt_mm_calls[RT_MM_PHASES] = {};
static uint64_t rt_mm_copies[RT_MM_PHASES] = {};
// BERLENGA_PERSISTENT_VALIDATE=1 (dev): slots are never kept; each one that would have been is written again, and
// RTTlasBuilder::_persistent_validate() compares what the gather writes with what the slot held (RT_PERSISTENT_MISMATCH
// lines). A mismatch is a dependency the keep test misses.
static bool rt_persistent_validate() {
	static const bool validate = OS::get_singleton()->get_environment("BERLENGA_PERSISTENT_VALIDATE").to_int() != 0;
	return validate;
}

// Why a listed MultiMesh wasn't stored in a slot this frame (RT_TLAS_MM_REFUSE line): the first reason met, by
// RTTlasBuilder::MMRefusal. Kinds still on the per-frame path are named, so the gate's mm_not_kept can be read.
static constexpr uint32_t RT_MM_REFUSALS = 17;
static uint64_t rt_mm_refusals[RT_MM_REFUSALS] = {};
// The same for the mesh instances written this frame (RT_TLAS_MESH_REFUSE line), by RTTlasBuilder::MeshRefusal.
static constexpr uint32_t RT_MESH_REFUSALS = 9;
static uint64_t rt_mesh_refusals[RT_MESH_REFUSALS] = {};
// Persistent slots: why each listed instance kept its slot or not (keep_refusal(); 6 null, 7 no rt_index, 8 a rested stand-in woke, 9 a capture was
// lost), and of
// those, how many are MultiMeshes (RT_TLAS_KEEP line).
static constexpr uint32_t RT_KEEP_KINDS = 10;
static uint64_t rt_keep_counts[RT_KEEP_KINDS] = {};
static uint64_t rt_keep_counts_by_type[RT_KEEP_KINDS][2] = {};
// gather_instances() by phase: kinds and masks, planning (worker threads), plan lookup, then applying procedural,
// MultiMesh (surface gathering) and mesh instances.
static constexpr uint32_t RT_GATHER_PHASES = 6;
static uint64_t rt_gather_us[RT_GATHER_PHASES] = {};
static uint64_t rt_gather_count[RT_GATHER_PHASES] = {};
static inline uint64_t rt_mm_now() {
	return rt_row_stats() ? OS::get_singleton()->get_ticks_usec() : 0;
}
// _build_merged_mm_blas() a frame (RT_TLAS_MERGE line): calls, rebakes, merge dispatches and capture copies,
// microseconds recording them and microseconds in the calls.
static uint64_t rt_merge_stats[5] = {};
// Surfaces of listed MultiMeshes on the merged path a frame, by kind (RT_TLAS_MERGE_KINDS line): plain static, captured,
// captured under a record split, captured mesh parts, mesh parts per owner record, particles, camera-facing billboards.
static constexpr uint32_t RT_MERGE_KINDS = 7;
static uint64_t rt_merge_kinds[RT_MERGE_KINDS] = {};

// Instances per task of the clean check in _open_plan_arena.
static constexpr uint32_t RT_CLEAN_CHUNK_SIZE = 2048;

// prepare_vertex_captures and build_tlas plan into the same records, so whichever runs first in a frame opens the arena.
RTPlanArena &RenderRaytracing::_open_plan_arena(RTViewportState *p_state, const RenderDataRD *p_render_data, const RTPlanContext &p_ctx) {
	// Plans don't record the pipeline their hit groups were checked against, so a flags change drops them.
	if (p_state->plan_rt_flags != p_ctx.rt_flags) {
		p_state->plan_rt_flags = p_ctx.rt_flags;
		p_state->plan_lookup.clear();
	}
	const PagedArray<RenderGeometryInstance *> &instances = *p_render_data->rt_instances;
	const uint32_t count = uint32_t(instances.size());
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const bool opened = p_state->plan_frame == frame && p_state->plan_arenas[p_state->plan_current].instances.size() == count;
	if (!opened && p_state->plan_frame != frame) {
		p_state->plan_current ^= 1;
		p_state->plan_frame = frame;
	}
	RTPlanArena &arena = p_state->plan_arenas[p_state->plan_current];
	if (!opened) {
		_update_cull_band(p_state, p_render_data); // Before the slots are checked: a new band drops the culling instances' slots.
		perf_feature_set(PERF_RT_GRASS_COPIES, 0);
		_update_tiny_cull(p_state, p_render_data); // Before the shadow-caster groups are rebuilt: it reserves the tiny lane.
		_persistent_open(p_state, p_render_data, p_ctx);
		RTPersistentInstances *persistent = p_state->persistent && p_state->persistent->active ? p_state->persistent : nullptr;
		if (persistent) {
			persistent->clean.resize(count);
		}
		plan_capacities.resize(count);
		plan_rt_indices.resize(count);
		using GeometryInstance = RenderForwardClustered::GeometryInstanceForwardClustered;
		struct Job {
			const PagedArray<RenderGeometryInstance *> *instances;
			const RTPersistentInstances *persistent;
			const RenderRaytracing *rt;
			uint8_t *clean;
			uint32_t *capacities;
			uint32_t *rt_indices;
			uint32_t count;
			bool validate;
		};
		Job job = { &instances, persistent, this, persistent ? persistent->clean.ptr() : nullptr, plan_capacities.ptr(), plan_rt_indices.ptr(), count, rt_persistent_validate() };
		// Reads each instance and its slot: whether it can keep its entries, and its plan capacity if it can't. The
		// instances are scattered in memory, so this is bound by cache misses: chunks run on the worker pool, and each
		// fetches the instances RT_PREFETCH_AHEAD ahead and their slot state half as far ahead (as Valence does).
		const auto run_chunk = [](void *p_job, uint32_t p_chunk) {
			constexpr uint32_t RT_PREFETCH_AHEAD = 16;
			const Job &j = *static_cast<const Job *>(p_job);
			const uint32_t begin = p_chunk * RT_CLEAN_CHUNK_SIZE;
			const uint32_t end = MIN(begin + RT_CLEAN_CHUNK_SIZE, j.count);
			const PagedArray<RenderGeometryInstance *> &list = *j.instances;
			const RTPersistentInstances *p = j.persistent;
			for (uint32_t i = begin; i < MIN(end, begin + RT_PREFETCH_AHEAD); i++) {
				if (const GeometryInstance *inst = static_cast<const GeometryInstance *>(list[i])) {
					_rt_prefetch(&inst->rt_index);
					_rt_prefetch(&inst->rt_generation);
				}
			}
			for (uint32_t i = begin; i < end; i++) {
				if (i + RT_PREFETCH_AHEAD < end) {
					if (const GeometryInstance *inst = static_cast<const GeometryInstance *>(list[i + RT_PREFETCH_AHEAD])) {
						_rt_prefetch(&inst->rt_index);
						_rt_prefetch(&inst->rt_generation);
					}
				}
				if (p && i + RT_PREFETCH_AHEAD / 2 < end) {
					const GeometryInstance *inst = static_cast<const GeometryInstance *>(list[i + RT_PREFETCH_AHEAD / 2]);
					if (inst && inst->rt_index < p->slots.size()) {
						_rt_prefetch(&p->generations[inst->rt_index]);
						_rt_prefetch(&p->stamps[inst->rt_index]);
						_rt_prefetch(&p->flags[inst->rt_index]);
					}
				}
				const GeometryInstance *inst = static_cast<const GeometryInstance *>(list[i]);
				bool keep = p && inst && p->can_keep(inst->rt_index, inst->rt_generation);
				const bool move = p && inst && !keep && p->can_move(inst->rt_index, inst->rt_state_generation, inst->transform, inst->transform_status == GeometryInstance::TransformStatus::MOVED && inst->prev_transform != inst->transform, inst->mirror, inst->transformed_aabb.get_center());
				keep = keep || move;
				if (keep && !p->mesh_checked(inst->rt_index)) {
					keep = j.rt->slot_mesh_holds(inst, p->mesh_checks[inst->rt_index].version, p->mesh_checks[inst->rt_index].change);
				}
				if (keep && (p->flags[inst->rt_index] & RTPersistentInstances::SLOT_RESTS)) {
					const RTPersistentInstances::Slot &slot = p->slots[inst->rt_index];
					keep = j.rt->slot_rests_hold(inst, slot.rest_mask, slot.cage_mask, slot.rest_merged_mask);
				}
				if (keep && (p->flags[inst->rt_index] & RTPersistentInstances::SLOT_PARTS)) {
					keep = j.rt->slot_parts_hold(inst);
				}
				if (p) {
					// BERLENGA_PERSISTENT_VALIDATE: nothing is kept; a slot that would be is written again and compared.
					j.clean[i] = !keep ? RTPersistentInstances::CLEAN_NO : j.validate			? RTPersistentInstances::CLEAN_VALIDATE
							: move																? RTPersistentInstances::CLEAN_MOVED
							: (p->flags[inst->rt_index] & RTPersistentInstances::SLOT_CAPTURED) ? RTPersistentInstances::CLEAN_KEPT_PLANNED
																								: RTPersistentInstances::CLEAN_KEPT;
				}
				j.rt_indices[i] = inst ? inst->rt_index : UINT32_MAX;
				j.capacities[i] = inst ? inst->rt_surface_count : 0;
			}
		};
		const uint32_t chunks = (count + RT_CLEAN_CHUNK_SIZE - 1) / RT_CLEAN_CHUNK_SIZE;
		if (chunks > 1 && _rt_plan_parallel(count)) {
			WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
			pool->wait_for_group_task_completion(pool->add_native_group_task(run_chunk, &job, int(chunks), -1, true));
		} else {
			for (uint32_t c = 0; c < chunks; c++) {
				run_chunk(&job, c);
			}
		}
		if (persistent) {
			// Serially and in list order, so an instance listed twice keeps its slot through its first copy only.
			for (uint32_t i = 0; i < count; i++) {
				if (persistent->clean[i] == RTPersistentInstances::CLEAN_VALIDATE) {
					persistent->clean[i] = RTPersistentInstances::CLEAN_NO;
					persistent->flags[plan_rt_indices[i]] |= RTPersistentInstances::SLOT_VALIDATE;
					continue;
				}
				if (!persistent->clean[i]) {
					continue;
				}
				uint32_t &stamp = persistent->stamps[plan_rt_indices[i]];
				if (stamp == persistent->build) {
					persistent->clean[i] = RTPersistentInstances::CLEAN_NO;
					continue;
				}
				stamp = persistent->build;
				persistent->stamped++;
				persistent->mesh_checks[plan_rt_indices[i]] = persistent->mesh_now;
				// An instance whose slot holds its entries unchanged is neither planned nor written: no plan range. One with
				// captured surfaces still plans their captures.
				if (RTPersistentInstances::is_unplanned(persistent->clean[i])) {
					plan_capacities[i] = 0;
				}
			}
		}
		if (persistent && rt_row_stats()) {
			for (uint32_t i = 0; i < count; i++) {
				const RenderForwardClustered::GeometryInstanceForwardClustered *inst = static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(instances[i]);
				uint32_t kind = !inst ? 6 : (persistent->clean[i] ? 0 : (plan_rt_indices[i] == UINT32_MAX ? 7 : persistent->keep_refusal(inst->rt_index, inst->rt_generation)));
				if (kind == 0 && !persistent->clean[i]) {
					kind = 8; // A rested stand-in woke, or the instance is listed twice.
				}
				rt_keep_counts[MIN(kind, RT_KEEP_KINDS - 1)]++;
				rt_keep_counts_by_type[MIN(kind, RT_KEEP_KINDS - 1)][inst && inst->data && inst->data->base_type == RSE::INSTANCE_MULTIMESH ? 1 : 0]++;
			}
		}
		rt_plan_reserve(arena, plan_capacities);
	}
	// The pass planning now validates against its own context; the TLAS pass runs last, so its versions are kept.
	arena.versions = p_ctx.versions;
	return arena;
}

// Calls p_plan(ctx, scratch, index) for instances [0, p_count): first on the worker pool with mutation off, then serially,
// in index order, for those it deferred. p_plan returns false when deferred, and must only write its own record.
template <typename F>
static void _rt_plan_instances(const RTPlanContext &p_ctx, uint32_t p_count, RTPlanWorkspace &r_workspace, const F &p_plan) {
	const bool parallel = _rt_plan_parallel(p_count);
	if (parallel) {
		struct Job {
			const F *plan;
			RTPlanContext ctx;
			RTPlanWorkspace *workspace;
			uint32_t count;
		};
		Job job = { &p_plan, p_ctx, &r_workspace, p_count };
		job.ctx.allow_mutation = false;
		const uint32_t chunks = (p_count + RT_PLAN_CHUNK_SIZE - 1) / RT_PLAN_CHUNK_SIZE;
		r_workspace.chunks.resize(chunks);
		r_workspace.deferred.resize(p_count);
		const auto run_chunk = [](void *p_job, uint32_t p_chunk) {
			const Job &j = *static_cast<const Job *>(p_job);
			const uint32_t end = MIN((p_chunk + 1) * RT_PLAN_CHUNK_SIZE, j.count);
			for (uint32_t i = p_chunk * RT_PLAN_CHUNK_SIZE; i < end; i++) {
				j.workspace->deferred[i] = !(*j.plan)(j.ctx, j.workspace->chunks[p_chunk], i);
			}
		};
		WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
		pool->wait_for_group_task_completion(pool->add_native_group_task(run_chunk, &job, int(chunks), -1, true));
	}
	for (uint32_t i = 0; i < p_count; i++) {
		if (!parallel || r_workspace.deferred[i]) {
			ERR_CONTINUE_MSG(!p_plan(p_ctx, r_workspace.serial, i), "Serial planning can't be deferred.");
		}
	}
}

static const RTPlanArena &_rt_prev_plan_arena(const RTViewportState &p_state) {
	return p_state.plan_arenas[p_state.plan_current ^ 1];
}

// Last frame's record of p_inst in _rt_prev_plan_arena(p_state), or UINT32_MAX.
static uint32_t _rt_plan_prev_index(const RTViewportState &p_state, uint32_t p_rt_index, uint64_t p_surfaces_version) {
	uint32_t index = UINT32_MAX;
	if (p_rt_index != UINT32_MAX) {
		const LocalVector<uint32_t> &lookup = p_state.plan_lookup;
		rt_plan_lookup(Span<uint32_t>(lookup.ptr(), lookup.size()), _rt_prev_plan_arena(p_state), p_rt_index, p_surfaces_version, index);
	}
	return index;
}

// Flags the capture plan owns; the TLAS plan and its copies keep them.
static constexpr uint8_t RT_PLAN_CAPTURE_PART_FLAGS = RT_PLAN_INSTANCE_NO_CAPTURE_SURFACES;

template <typename T>
static void _rt_copy_plan_range(const LocalVector<T> &p_src, uint32_t p_src_begin, LocalVector<T> &r_dst, uint32_t p_dst_begin, uint32_t p_count) {
	static_assert(std::is_trivially_copyable_v<T>, "Plan ranges are copied with memcpy.");
	if (p_count > 0) {
		memcpy(r_dst.ptr() + p_dst_begin, p_src.ptr() + p_src_begin, size_t(p_count) * sizeof(T));
	}
}

// rt_plan_copy_forward of the TLAS part only: the destination keeps its key and this frame's capture plan.
static bool _rt_copy_tlas_plan(const RTPlanArena &p_src, uint32_t p_src_index, RTPlanArena &r_dst, uint32_t p_dst_index) {
	const RTPlanInstance &src = p_src.instances[p_src_index];
	RTPlanInstance &dst = r_dst.instances[p_dst_index];
	if (src.surface_count > dst.range_capacity) {
		return false;
	}
	dst.group_count = src.group_count;
	dst.surface_count = src.surface_count;
	dst.pending_surfaces = src.pending_surfaces;
	dst.flags = uint8_t((src.flags & ~RT_PLAN_CAPTURE_PART_FLAGS) | (dst.flags & RT_PLAN_CAPTURE_PART_FLAGS));
	_rt_copy_plan_range(p_src.groups, src.range_begin, r_dst.groups, dst.range_begin, src.group_count);
	_rt_copy_plan_range(p_src.surfaces, src.range_begin, r_dst.surfaces, dst.range_begin, src.surface_count);
	return true;
}

// Keeps the entry memo of captures planned again for the same surfaces.
static void _rt_carry_capture_entries(const RTPlanArena &p_prev, uint32_t p_prev_index, RTPlanArena &r_arena, uint32_t p_index) {
	const RTPlanInstance &prev = p_prev.instances[p_prev_index];
	const RTPlanInstance &record = r_arena.instances[p_index];
	const uint32_t count = MIN(prev.capture_count, record.capture_count);
	for (uint32_t k = 0; k < count; k++) {
		const RTPlanCapture &old = p_prev.captures[prev.range_begin + k];
		RTPlanCapture &capture = r_arena.captures[record.range_begin + k];
		if (old.surf == capture.surf && old.surface_key == capture.surface_key &&
				(old.flags & RT_PLAN_CAPTURE_IDENTITY_FLAGS) == (capture.flags & RT_PLAN_CAPTURE_IDENTITY_FLAGS)) {
			capture.entry = old.entry;
		}
	}
}

#ifdef RT_VALIDATION_ENABLED
static bool _rt_plan_element_equal(const RTPlanGroup &p_a, const RTPlanGroup &p_b) {
	const RTSurfaceGroupKey &a = p_a.key;
	const RTSurfaceGroupKey &b = p_b.key;
	return a.cull_mode == b.cull_mode && a.sbt_offset == b.sbt_offset && a.tlas_mask == b.tlas_mask && a.billboard == b.billboard &&
			a.opaque == b.opaque && a.groupable == b.groupable && p_a.surface_mask == p_b.surface_mask && p_a.opaque_mask == p_b.opaque_mask &&
			p_a.surface_begin == p_b.surface_begin && p_a.surface_count == p_b.surface_count && p_a.transparent == p_b.transparent;
}

static bool _rt_plan_element_equal(const RTPlanSurface &p_a, const RTPlanSurface &p_b) {
	return p_a.surf == p_b.surf && p_a.material_slot == p_b.material_slot && p_a.cache_key == p_b.cache_key && p_a.mesh_rid_version == p_b.mesh_rid_version &&
			p_a.surface_counter == p_b.surface_counter && p_a.material_flags == p_b.material_flags && p_a.material_counter == p_b.material_counter &&
			p_a.surface_index == p_b.surface_index && p_a.deformed_kind == p_b.deformed_kind && p_a.flags == p_b.flags;
}

// The entry memo is resolved by apply, so it isn't part of the plan.
static bool _rt_plan_element_equal(const RTPlanCapture &p_a, const RTPlanCapture &p_b) {
	return p_a.surf == p_b.surf && p_a.layout.vertex_count == p_b.layout.vertex_count && p_a.layout.instance_count == p_b.layout.instance_count && p_a.layout.assembly_parts == p_b.layout.assembly_parts &&
			p_a.layout.records_hash == p_b.layout.records_hash &&
			p_a.layout.has_normal == p_b.layout.has_normal && p_a.layout.has_tangent == p_b.layout.has_tangent && p_a.layout.has_rest == p_b.layout.has_rest &&
			p_a.dependencies == p_b.dependencies &&
			p_a.triangle_count == p_b.triangle_count && p_a.surface_key == p_b.surface_key &&
			(p_a.flags & RT_PLAN_CAPTURE_IDENTITY_FLAGS) == (p_b.flags & RT_PLAN_CAPTURE_IDENTITY_FLAGS);
}

static bool _rt_plan_element_equal(const AABB &p_a, const AABB &p_b) {
	return p_a == p_b;
}

template <typename T>
static bool _rt_plan_ranges_equal(const LocalVector<T> &p_a, uint32_t p_a_begin, const LocalVector<T> &p_b, uint32_t p_b_begin, uint32_t p_count) {
	for (uint32_t i = 0; i < p_count; i++) {
		if (!_rt_plan_element_equal(p_a[p_a_begin + i], p_b[p_b_begin + i])) {
			return false;
		}
	}
	return true;
}

// True when the TLAS part (p_tlas_part) or the capture part of two records holds the same plan.
static bool _rt_plan_records_equal(const RTPlanArena &p_a, uint32_t p_a_index, const RTPlanArena &p_b, uint32_t p_b_index, bool p_tlas_part) {
	const RTPlanInstance &a = p_a.instances[p_a_index];
	const RTPlanInstance &b = p_b.instances[p_b_index];
	const uint8_t part_flags = p_tlas_part ? uint8_t(~RT_PLAN_CAPTURE_PART_FLAGS) : RT_PLAN_CAPTURE_PART_FLAGS;
	if ((a.flags & part_flags) != (b.flags & part_flags)) {
		return false;
	}
	if (!p_tlas_part) {
		return a.capture_count == b.capture_count && _rt_plan_ranges_equal(p_a.captures, a.range_begin, p_b.captures, b.range_begin, a.capture_count) &&
				_rt_plan_ranges_equal(p_a.capture_aabbs, a.range_begin, p_b.capture_aabbs, b.range_begin, a.capture_count);
	}
	return a.group_count == b.group_count && a.surface_count == b.surface_count && a.pending_surfaces == b.pending_surfaces &&
			_rt_plan_ranges_equal(p_a.groups, a.range_begin, p_b.groups, b.range_begin, a.group_count) &&
			_rt_plan_ranges_equal(p_a.surfaces, a.range_begin, p_b.surfaces, b.range_begin, a.surface_count);
}

RTPlanArena &RenderRaytracing::_rtv_replan_arena(const RTPlanArena &p_arena, uint32_t p_index) {
	uint32_t capacity = p_arena.instances[p_index].range_capacity;
	rt_plan_reserve(rtv_plan_arena, Span<uint32_t>(&capacity, 1));
	rtv_plan_arena.versions = p_arena.versions;
	rtv_plan_arena.instances[0].key = p_arena.instances[p_index].key;
	return rtv_plan_arena;
}

void RenderRaytracing::_rtv_check_reused_plan(const RTPlanArena &p_arena, uint32_t p_index, bool p_tlas_part, bool p_planned) const {
	if (p_planned && _rt_plan_records_equal(p_arena, p_index, rtv_plan_arena, 0, p_tlas_part)) {
		return;
	}
	if (p_tlas_part) {
		ERR_PRINT_ONCE("Raytracing: a reused TLAS plan differs from a fresh one.");
	} else {
		ERR_PRINT_ONCE("Raytracing: a reused capture plan differs from a fresh one.");
	}
}

void RenderRaytracing::_rtv_check_reused_captures(const RTPlanContext &p_ctx, const void *p_inst, const RTPlanArena &p_arena, uint32_t p_index) {
	const bool planned = _plan_capture_instance(p_ctx, p_inst, _rtv_replan_arena(p_arena, p_index), 0);
	_rtv_check_reused_plan(p_arena, p_index, false, planned);
}

static void _rtv_check_capture_memo(const RID *p_mapped, RID p_memo) {
	if (!p_mapped || *p_mapped != p_memo) {
		ERR_PRINT_ONCE("Raytracing: a capture entry memo differs from its handle map entry.");
	}
}
#endif

// Last frame's capture part can be kept only when it had no capture surface: anything else follows per-frame state.
// A degenerate transform skips the surface check in _plan_capture_instance, so it isn't reused either.
static bool _rt_capture_part_reusable(const RTPlanArena &p_prev, uint32_t p_prev_index, const Transform3D &p_transform, const RTPlanContext &p_ctx) {
	return (p_prev.instances[p_prev_index].flags & RT_PLAN_INSTANCE_NO_CAPTURE_SURFACES) && p_prev.versions.capture_mode_version == p_ctx.versions.capture_mode_version &&
			!Math::is_zero_approx(p_transform.basis.determinant());
}

bool RenderRaytracing::_plan_captures(const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, const RTViewportState &p_state, const void *p_inst, RTPlanArena &r_arena, uint32_t p_index) {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	const RTPlanArena &prev = _rt_prev_plan_arena(p_state);
	const uint32_t prev_index = inst ? _rt_plan_prev_index(p_state, inst->rt_index, inst->rt_surfaces_version) : UINT32_MAX;
	if (prev_index != UINT32_MAX && _rt_capture_part_reusable(prev, prev_index, inst->transform, p_ctx)) {
		RTPlanInstance &record = r_arena.instances[p_index];
		record.capture_count = 0;
		record.flags |= RT_PLAN_INSTANCE_NO_CAPTURE_SURFACES;
		RT_VALIDATE(_rtv_check_reused_captures(p_ctx, p_inst, r_arena, p_index));
		return true;
	}
	if (!_plan_capture_instance(p_ctx, p_inst, r_arena, p_index)) {
		return false;
	}
	if (prev_index != UINT32_MAX) {
		_rt_carry_capture_entries(prev, prev_index, r_arena, p_index);
	}
	_evaluate_captures(p_ctx, r_scratch, p_inst, r_arena, p_index);
	return true;
}

const RTCaptureState *RenderRaytracing::_peek_live_capture_state(RID p_entry, bool p_merged, uint32_t p_frame) const {
	RenderRaytracing *self = const_cast<RenderRaytracing *>(this); // RID_Owner only lacks a const get_or_null.
	if (p_merged) {
		const RTMergedMMEntry *entry = self->merged_mm_pool.get_or_null(p_entry);
		return entry && !_rt_merged_mm_entry_expired(*entry, p_frame) ? &entry->capture : nullptr;
	}
	const RTDeformedCacheEntry *entry = self->deformed_pool.get_or_null(p_entry);
	return entry && !_rt_deformed_entry_expired(*entry, p_frame) ? &entry->capture : nullptr;
}

void RenderRaytracing::_evaluate_captures(const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, const void *p_inst, RTPlanArena &r_arena, uint32_t p_index) const {
	const RTPlanInstance &record = r_arena.instances[p_index];
	if (record.capture_count == 0 || !p_ctx.frustum) {
		return;
	}
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	RTInstanceSource source;
	if (inst->data->base_type != RSE::INSTANCE_MESH && !_rt_instance_source(inst->data->base_type, inst->data->base, source)) {
		return;
	}
	const uint32_t frame = uint32_t(p_ctx.view_stamps.frame);
	for (uint32_t index = record.range_begin; index < record.range_begin + record.capture_count; index++) {
		RTPlanCapture &capture = r_arena.captures[index];
		capture.flags &= RT_PLAN_CAPTURE_IDENTITY_FLAGS;
		if (p_ctx.frustum->intersects(r_arena.capture_aabbs[index])) {
			capture.flags |= RT_PLAN_CAPTURE_IN_FRUSTUM;
		}
		const RTCaptureState *kept = _peek_live_capture_state(capture.entry, capture.flags & RT_PLAN_CAPTURE_MERGED, frame);
		if (!kept) {
			continue;
		}
		RTPlanCaptureEval &eval = r_arena.capture_evals[index];
		eval.inputs = _capture_inputs(r_scratch, capture.surf, capture.dependencies, p_ctx.view_stamps, kept->inputs, capture.layout, source.last_change);
		eval.recapture = kept->frame == p_ctx.view_stamps.frame
				? RTVertexCapture::RECAPTURE_NONE
				: RTVertexCapture::needs_recapture(kept->stamp != 0, kept->inputs, eval.inputs, capture.dependencies);
		capture.flags |= RT_PLAN_CAPTURE_EVALUATED;
	}
}

HashMap<RTMMSurfaceKey, RID> &RenderRaytracing::_capture_entry_map(RTViewportState *p_state, uint8_t p_capture_flags) {
	const bool merged = p_capture_flags & RT_PLAN_CAPTURE_MERGED;
	if (p_capture_flags & RT_PLAN_CAPTURE_CAMERA_DEPENDENT) {
		return merged ? p_state->captured_mm_entries : p_state->capture_entries;
	}
	return merged ? shared_captured_mm_entries : shared_capture_entries;
}

// The pool entry of r_capture: its memo while the pool owns it, which then equals the handle map's entry, else the
// handle map's. Null when it can't be allocated.
RID RenderRaytracing::_resolve_capture_entry(RTViewportState *p_state, const RTMMSurfaceKey &p_key, RTPlanCapture &r_capture) {
	const bool merged = r_capture.flags & RT_PLAN_CAPTURE_MERGED;
	HashMap<RTMMSurfaceKey, RID> &entries = _capture_entry_map(p_state, r_capture.flags);
	const bool memo_alive = merged ? merged_mm_pool.owns(r_capture.entry) : deformed_pool.owns(r_capture.entry);
	RID &handle = memo_alive ? r_capture.entry : entries[p_key];
	// Resets an expired entry in place, like a handle map access.
	RTMergedMMEntry *merged_entry = merged ? _access_captured_mm_entry(handle) : nullptr;
	const bool accessed = merged ? merged_entry != nullptr : _access_capture_entry(handle) != nullptr;
	if (!accessed) {
		return RID();
	}
	if (merged_entry) {
		merged_entry->source_id = p_key.multimesh_id;
	}
	if (memo_alive) {
		RT_VALIDATE(_rtv_check_capture_memo(entries.getptr(p_key), handle));
	}
	r_capture.entry = handle;
	return handle;
}

// The only shader state planning writes: the vertex() analysis on a shader's first capture. False when deferred.
bool RenderRaytracing::_plan_capture_dependencies(const RTPlanContext &p_ctx, const void *p_surf) {
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
			static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	RTVertexCapture::ShaderTraits &traits = surf->shader->rt_capture;
	if (traits.dependencies.mask != RTVertexCapture::DEP_UNKNOWN) {
		return true;
	}
	if (!p_ctx.allow_mutation) {
		return false;
	}
	traits.dependencies = SceneShaderRaytracing::compute_vertex_capture_dependencies(surf->shader->code);
	traits.code_version = ++capture_code_version_counter;
	return true;
}

bool RenderRaytracing::_plan_capture_instance(const RTPlanContext &p_ctx, const void *p_inst, RTPlanArena &r_arena, uint32_t p_index) {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	RTPlanInstance &record = r_arena.instances[p_index];
	record.capture_count = 0;
	record.flags &= ~RT_PLAN_INSTANCE_NO_CAPTURE_SURFACES;
	if (!inst || !inst->data || Math::is_zero_approx(inst->transform.basis.determinant())) {
		return true;
	}
	// MultiMesh and particle captures are merged into one BLAS per surface, in TLAS instance space.
	const bool merged = inst->data->base_type != RSE::INSTANCE_MESH;
	RTInstanceSource source;
	if (merged && !_rt_instance_source(inst->data->base_type, inst->data->base, source)) {
		return true;
	}
	// A mesh part under MultiMesh records (RenderingServer.mesh_set_parts) captures records x kept part records
	// (RenderRaytracing::assembly_parts()): the capture draw decodes them as the raster draw does.

	// Particle surface indices restart for every draw pass mesh, so they are keyed by list position.
	uint32_t surface_ordinal = 0;
	bool has_capture_surface = false;
	for (const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next, surface_ordinal++) {
		if (!is_capture_surface(surf, p_ctx.capture_mode)) {
			continue;
		}
		has_capture_surface = true; // Kept for rested surfaces too: they can need a capture again next frame.
		if (is_rest_surface(surf, true) || _rest_variants_waiting(surf)) {
			continue; // Traced from its rest mesh, or soon from its rest variants.
		}
		if (merged && (inst->assembly & RenderForwardClustered::ASSEMBLY_PART_COUNT_MASK) != 0 && capture_budget.frame != UINT32_MAX && inst->rt_motion_rest_frame == capture_budget.frame && _rests_far(surf)) {
			continue; // Every owner record of the part rests by its motion (_owner_rests_by_motion()).
		}
		// Captures can only be committed once the surface's hit group is traced, so they aren't recorded before.
		uint32_t material_slot = UINT32_MAX;
		uint16_t material_counter = 0;
		const RTMaterialData *mat_data = _plan_surface_material(p_ctx, surf, material_slot, material_counter);
		if (!mat_data) {
			return false;
		}
		if (!p_ctx.rt_shader->is_hg_ready_in_bundle(mat_data->rt_sbt_offset, p_ctx.rt_flags)) {
			continue;
		}
		RTVertexCapture::Layout layout = _rt_capture_layout(surf->surface);
		layout.has_rest = RTVertexCapture::needs_rest(surf->shader->rt_capture);
		if (merged) {
			layout.assembly_parts = assembly_parts(inst, surf, p_ctx.lod);
			layout.instance_count = _rt_drawn_instances(source, surf->flags & RenderForwardClustered::GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS).count * MAX(layout.assembly_parts, 1u);
			// Only the owner records that keep their capture (plant-assemblies.md step 7c); none: the part rests.
			// Or only the rigged plants that keep it (step 7e).
			const bool bone_split = layout.assembly_parts == 0 && (surf->flags & RenderForwardClustered::GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS);
			const RecordSplit *split = (layout.assembly_parts != 0 && _rests_far(surf)) || bone_split ? record_split(inst->data->base) : nullptr;
			if (split) {
				layout.instance_count = split->captured.size() * MAX(layout.assembly_parts, 1u);
				layout.records_hash = split->hash;
				layout.records_total = split->rests.size() * MAX(layout.assembly_parts, 1u);
			}
		}
		if (layout.point_count() == 0) {
			continue;
		}
		if (!_plan_capture_dependencies(p_ctx, surf)) {
			return false;
		}
		ERR_BREAK_MSG(record.capture_count >= record.range_capacity, "Instance has more surfaces than its rt_surface_count.");

		const uint32_t index = record.range_begin + record.capture_count++;
		RTPlanCapture &capture = r_arena.captures[index];
		capture = RTPlanCapture();
		capture.surf = surf;
		capture.layout = layout;
		capture.dependencies = RTVertexCapture::surface_dependencies(surf->shader->rt_capture, surf->shader->billboard.is_camera_dependent());
		if (inst->rt_rest_variant_source) {
			capture.dependencies = 0; // A rest variant at rest: captured once, again only when its source changes.
		}
		const uint64_t triangles = uint64_t(_rt_indices_to_primitives(surf->primitive, p_ctx.mesh_storage->mesh_surface_get_vertices_drawn_count(surf->surface))) * layout.instance_count;
		capture.triangle_count = uint32_t(MIN(triangles, uint64_t(UINT32_MAX)));
		capture.surface_key = source.particles ? surface_ordinal : surf->surface_index;
		// A displacing MultiMesh leaves out the records each view dices by its own camera: a capture per view.
		const bool per_view = (capture.dependencies & RTVertexCapture::DEP_CAMERA) || (merged && dicer && surf->shader->rt_capture.displaces);
		capture.flags = uint8_t((merged ? RT_PLAN_CAPTURE_MERGED : 0) | (per_view ? RT_PLAN_CAPTURE_CAMERA_DEPENDENT : 0));
		r_arena.capture_aabbs[index] = inst->transformed_aabb;
	}
	if (!has_capture_surface) {
		record.flags |= RT_PLAN_INSTANCE_NO_CAPTURE_SURFACES;
	}
	return true;
}

void RenderRaytracing::_apply_capture_instance(const RTPlanContext &p_ctx, RTViewportState *p_state, const void *p_inst, RTPlanArena &r_arena, uint32_t p_index) {
	const RTPlanInstance &record = r_arena.instances[p_index];
	if (record.capture_count == 0) {
		return;
	}
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	RTInstanceSource source;
	if (inst->data->base_type != RSE::INSTANCE_MESH) {
		ERR_FAIL_COND(!_rt_instance_source(inst->data->base_type, inst->data->base, source));
	}
	const Transform3D capture_transform = source.world_space ? Transform3D() : inst->transform;

	for (uint32_t index = record.range_begin; index < record.range_begin + record.capture_count; index++) {
		RTPlanCapture &capture = r_arena.captures[index];
		const bool merged = capture.flags & RT_PLAN_CAPTURE_MERGED;
		const RTMMSurfaceKey key{ inst->data->base.get_id(), uint64_t(uintptr_t(inst)), capture.surface_key };
		const RID evaluated_entry = capture.entry;
		const RID handle = _resolve_capture_entry(p_state, key, capture);
		ERR_CONTINUE(handle.is_null());

		CaptureBinding binding;
		binding.entry = handle;
		binding.merged = merged;
		// A displacing MultiMesh surface's records near the camera are diced on their own; its merged capture is taken
		// again whenever that set changes, to collapse them.
		bool records_changed = false;
		if (merged) {
			records_changed = _apply_dice_records(p_ctx, p_state, inst, source, capture, key, capture_transform, r_arena.capture_aabbs[index]);
		}
		// A displacing mesh surface is captured from its dice mesh, whose points and topology follow the camera:
		// recaptured and rebuilt every frame.
		void *dice_surface = merged || !dicer ? nullptr : dicer->_dice_prepare(capture.surf, capture_transform);
		binding.dice_surface = dice_surface;
		if (dice_surface) {
			const bool has_rest = capture.layout.has_rest;
			capture.layout = _rt_capture_layout(dice_surface);
			capture.layout.has_rest = has_rest;
			capture.triangle_count = uint32_t(MIN(uint64_t(p_ctx.mesh_storage->mesh_surface_get_index_count(dice_surface) / 3), uint64_t(UINT32_MAX)));
		}
		RTVertexCapture::Recapture recapture;
		if ((capture.flags & RT_PLAN_CAPTURE_EVALUATED) && handle == evaluated_entry) {
			const RTPlanCaptureEval &eval = r_arena.capture_evals[index];
			binding.inputs = eval.inputs;
			recapture = eval.recapture;
		} else {
			const RTCaptureState &kept = *_capture_state(binding);
			binding.inputs = _capture_inputs(plan_workspace.serial, capture.surf, capture.dependencies, p_ctx.view_stamps, kept.inputs, capture.layout, source.last_change);
			recapture = kept.frame == p_ctx.view_stamps.frame
					? RTVertexCapture::RECAPTURE_NONE
					: RTVertexCapture::needs_recapture(kept.stamp != 0, kept.inputs, binding.inputs, capture.dependencies);
		}
		if ((dice_surface || records_changed) && recapture == RTVertexCapture::RECAPTURE_NONE) {
			recapture = RTVertexCapture::RECAPTURE_UPDATE;
		}
		if (dicer) {
			const RTCaptureState &kept = *_capture_state(binding);
			binding.inputs.diced = dice_surface != nullptr;
			binding.inputs.displacement_fade = dice_surface ? 0 : dicer->get_fade_stamp(capture.surf, capture_transform.basis, r_arena.capture_aabbs[index]);
			if (kept.stamp != 0 && kept.frame != p_ctx.view_stamps.frame) {
				if (kept.inputs.diced && !dice_surface) {
					recapture = RTVertexCapture::RECAPTURE_REBUILD; // The mesh's own points again: the dice mesh's capture has others.
				} else if (recapture == RTVertexCapture::RECAPTURE_NONE && kept.inputs.displacement_fade != binding.inputs.displacement_fade) {
					recapture = RTVertexCapture::RECAPTURE_UPDATE;
				}
			}
		}
		const RSE::RTBlasUpdate blas_update = rt_resolve_blas_update(inst->rt_blas_update,
				static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(capture.surf)->shader->rt_blas_update);
		binding.rebuilds_only = dice_surface != nullptr || source.particles || blas_update == RSE::RT_BLAS_UPDATE_REBUILD;
		if (recapture == RTVertexCapture::RECAPTURE_NONE) {
			_bind_capture(capture.surf, binding);
			continue;
		}
		if (recapture == RTVertexCapture::RECAPTURE_REBUILD) {
			// Only another set of owner records (the budget moved, plant-assemblies.md 7c, 7e): the last capture and
			// the records it holds stay traced until the new one is recorded (RTCaptureState::records).
			const RTCaptureState &kept = *_capture_state(binding);
			const bool records_only = kept.stamp != 0 && kept.inputs.mode_version == binding.inputs.mode_version && kept.inputs.source == binding.inputs.source &&
					kept.inputs.diced == binding.inputs.diced;
			if (!records_only) {
				_reset_capture_entry(binding);
			}
			binding.rebuild = true;
			binding.keeps_capture = records_only;
		}
		// New topology: the BLAS is rebuilt in place over the entry's kept buffers, never refitted.
		binding.rebuild = binding.rebuild || dice_surface;
		if (recapture_stats.interval > 0) {
			_count_recapture(capture.surf, _capture_state(binding)->inputs, binding.inputs, capture.dependencies, binding.rebuild);
		}

		RTSchedulerItem item;
		item.slot = _rt_scheduler_slot(handle, merged ? RT_SCHEDULER_POOL_CAPTURED_MM : RT_SCHEDULER_POOL_CAPTURE);
		item.gen = _rt_entry_generation(handle);
		item.needs_build = binding.rebuild;
		item.in_frustum = capture.flags & RT_PLAN_CAPTURE_IN_FRUSTUM;
		item.blas_update = blas_update;
		item.particles = source.particles;
		// The points' own space to world: held, the BLAS still follows its instance's transform.
		item.travel = inst->rt_travel < 0.0 ? -1.0 : inst->rt_travel * inst->transform.basis.get_scale_abs()[inst->transform.basis.get_scale_abs().max_axis_index()];
		item.aabb = r_arena.capture_aabbs[index];
		item.triangle_count = capture.triangle_count;
		// A cluster BLAS is rebuilt every frame: capture every frame too, so nothing sways stale. Not captured merges unless
		// they trace clusters (cluster_merged_multimesh): a meadow's merges every frame are tens of millions of points
		// (4090, 7 Dec: 107 M captured vertices, 41 GB, frames of 30 s), so they keep the update budget.
		const bool cluster_capture = !merged || GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cluster_merged_multimesh");
		item.every_frame = (cluster_capture && clusters.is_ready(static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(capture.surf)->surface));
		item.group = inst->assembly_group; // A plant's parts update in the same frame as the records they follow.
		// A dice mesh is made anew every frame: capture it every frame too.
		// And a merged capture whose diced records changed: held, it would trace them twice or not at all.
		item.every_frame = item.every_frame || dice_surface != nullptr || records_changed;
		dynamic_items.push_back(item);
		capture_candidates.push_back(CaptureCandidate{ capture.surf, binding, capture.layout, capture_transform, source.dead_position });
	}
}

// Queues the dice captures of p_capture's MultiMesh records near enough to dice on their own: each its own capture
// entry, rebuilt every frame like a mesh surface's dice mesh. True when the set differs from the one the merged capture
// last collapsed in this view.
bool RenderRaytracing::_apply_dice_records(const RTPlanContext &p_ctx, RTViewportState *p_state, const void *p_inst, const RTInstanceSource &p_source, const RTPlanCapture &p_capture,
		const RTMMSurfaceKey &p_key, const Transform3D &p_capture_transform, const AABB &p_aabb) {
	const RenderForwardClustered::GeometryInstanceForwardClustered *inst =
			static_cast<const RenderForwardClustered::GeometryInstanceForwardClustered *>(p_inst);
	LocalVector<uint32_t> records;
	if (dicer && !p_source.particles && !p_source.world_space && p_capture.layout.assembly_parts == 0) {
		dicer->_dice_select_records(p_capture.surf, p_source, inst->transform, records);
	}
	// Of the records queued below: one the budget has no dice mesh for yet stays in the merged capture. 0: none.
	uint64_t hash = 0;

	const float *mm_data = records.is_empty() ? nullptr : RendererRD::MeshStorage::get_singleton()->multimesh_get_local_data_ptr(p_source.base);
	for (uint32_t i = 0; mm_data && i < records.size(); i++) {
		const uint32_t record = records[i];
		const Transform3D record_transform = inst->transform * _rt_mm_record_transform(mm_data + (p_source.current_offset + record) * p_source.stride);
		void *dice_surface = dicer->_dice_prepare(p_capture.surf, record_transform, record);
		if (!dice_surface) {
			continue;
		}
		RTPlanCapture capture = p_capture;
		capture.flags &= ~RT_PLAN_CAPTURE_MERGED;
		capture.entry = RID();
		RTMMSurfaceKey key = p_key;
		key.instance_id ^= uint64_t(record + 1) << 48;
		const RID handle = _resolve_capture_entry(p_state, key, capture);
		if (handle.is_null()) {
			continue;
		}
		CaptureBinding binding;
		binding.entry = handle;
		binding.dice_surface = dice_surface;
		binding.dice_record = record;
		binding.rebuild = true; // New topology every frame: rebuilt in place, never refitted.
		binding.rebuilds_only = true;
		const bool has_rest = capture.layout.has_rest;
		capture.layout = _rt_capture_layout(dice_surface);
		capture.layout.has_rest = has_rest;
		capture.triangle_count = uint32_t(MIN(uint64_t(p_ctx.mesh_storage->mesh_surface_get_index_count(dice_surface) / 3), uint64_t(UINT32_MAX)));
		const RTCaptureState &kept = *_capture_state(binding);
		binding.inputs = _capture_inputs(plan_workspace.serial, capture.surf, capture.dependencies, p_ctx.view_stamps, kept.inputs, capture.layout, p_source.last_change);

		RTSchedulerItem item;
		item.slot = _rt_scheduler_slot(handle, RT_SCHEDULER_POOL_CAPTURE);
		item.gen = _rt_entry_generation(handle);
		item.needs_build = true;
		item.in_frustum = capture.flags & RT_PLAN_CAPTURE_IN_FRUSTUM;
		item.blas_update = rt_resolve_blas_update(inst->rt_blas_update,
				static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(capture.surf)->shader->rt_blas_update);
		item.aabb = p_aabb;
		item.triangle_count = capture.triangle_count;
		item.every_frame = true;
		dynamic_items.push_back(item);
		capture_candidates.push_back(CaptureCandidate{ capture.surf, binding, capture.layout, p_capture_transform, p_source.dead_position });
		hash = hash_murmur3_one_64(uint64_t(record) + 1, hash);
	}

	RTDiceRecordSet *set = p_state->dice_record_sets.getptr(p_capture.surf);
	if (!set) {
		if (hash == 0) {
			return false;
		}
		set = &p_state->dice_record_sets.insert(p_capture.surf, RTDiceRecordSet())->value;
	}
	set->last_frame = p_ctx.view_stamps.frame;
	set->wanted = hash;
	return set->collapsed != hash;
}

void RenderRaytracing::prepare_vertex_captures(const RenderDataRD *p_render_data, uint32_t p_rt_flags, LocalVector<RTCaptureRequest> &r_requests) {
	r_requests.clear();
	capture_params.clear();
	capture_measure_tags.clear();
	cage_captures.clear();
	rest_record_copies.clear();
	capture_record_words.clear();
	_clear_capture_bindings();
	capture_candidates.clear();
	capture_arena_used = 0;
	dice_view_state = nullptr;
	if (dicer) {
		dicer->_dice_prune();
	}
	_refresh_custom_shader_slots();
	const RTVertexCapture::Mode mode = read_capture_mode();
	_update_capture_mode(mode);
	if (mode == RTVertexCapture::MODE_DISABLED || !p_render_data->rt_instances || !p_render_data->scene_data ||
			!RD::get_singleton()->has_feature(RD::SUPPORTS_VERTEX_PIPELINE_STORES)) {
		return;
	}
	RTViewportState *state = _get_or_create_viewport_state(p_render_data);
	if (!state) {
		return;
	}
	_rt_prune_handle_map(state->capture_entries, state->capture_prune, deformed_pool);
	_rt_prune_handle_map(state->captured_mm_entries, state->captured_mm_prune, merged_mm_pool);

	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	const RTViewFrustum frustum(p_render_data);
	set_rest_view(p_render_data);
	if (dicer) {
		dicer->set_view(p_render_data);
	}
	dice_view_state = state;
	RTPlanContext ctx = _make_plan_context(p_render_data, p_rt_flags, nullptr);
	ctx.frustum = &frustum;
	if (!state->dice_record_sets.is_empty()) {
		LocalVector<const void *> stale;
		for (const KeyValue<const void *, RTDiceRecordSet> &kv : state->dice_record_sets) {
			if (ctx.view_stamps.frame - kv.value.last_frame > RT_DICE_RECORDS_KEEP_FRAMES) {
				stale.push_back(kv.key);
			}
		}
		for (const void *surf : stale) {
			state->dice_record_sets.erase(surf);
		}
	}
	RTPlanArena &arena = _open_plan_arena(state, p_render_data, ctx);
	const PagedArray<RenderGeometryInstance *> &rt_instances = *p_render_data->rt_instances;
	// Instances that kept their persistent slot have no plan range, unless it holds captured surfaces (CLEAN_KEPT_PLANNED).
	const RTPersistentInstances *persistent = state->persistent && state->persistent->active ? state->persistent : nullptr;
	_rt_plan_instances(ctx, arena.instances.size(), plan_workspace, [&](const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, uint32_t p_index) {
		if (persistent && RTPersistentInstances::is_unplanned(persistent->clean[p_index])) {
			return true;
		}
		return _plan_captures(p_ctx, r_scratch, *state, rt_instances[p_index], arena, p_index);
	});

	static const int recapture_interval = OS::get_singleton()->get_environment("BERLENGA_PT_RECAPTURE_STATS").to_int();
	recapture_stats.interval = recapture_interval;
	// Bind surfaces whose capture is current; queue the others for the scheduler.
	dynamic_items.clear();
	for (uint32_t i = 0; i < arena.instances.size(); i++) {
		if (persistent && RTPersistentInstances::is_unplanned(persistent->clean[i])) {
			continue;
		}
		_apply_capture_instance(ctx, state, rt_instances[i], arena, i);
	}

	if (recapture_interval > 0) {
		_print_recapture_stats();
	}

	// Held captures keep their last capture; a held first capture leaves the surface unbound (static fallback; never for
	// geometry with a known travel, RTSchedulerItem::travel), and so
	// does a held rebuild, unless only its set of owner records changed (traced on its last capture until then).
	_schedule_dynamic_items(p_render_data, state);
	const bool avoid_inactive_primitives = RD::get_singleton()->get_driver_workarounds().avoid_inactive_primitives;
	uint64_t arena_size = 0;
	for (uint32_t i = 0; i < capture_candidates.size(); i++) {
		CaptureCandidate &candidate = capture_candidates[i];
		const bool fits = arena_size + candidate.layout.total_bytes() <= UINT32_MAX;
		if (dynamic_actions[i] == RT_SCHEDULER_HOLD || !fits) {
			if (!candidate.binding.rebuild || candidate.binding.keeps_capture) {
				_bind_capture(candidate.surf, candidate.binding);
			}
			continue;
		}
		RTCaptureRequest request;
		request.surf = candidate.surf;
		request.layout = candidate.layout;
		request.arena_offset = uint32_t(arena_size);
		request.dice_surface = candidate.binding.dice_surface;
		request.dice_record = candidate.binding.dice_record;
		candidate.binding.request = r_requests.size();
		candidate.binding.rebuild = candidate.binding.rebuild || dynamic_actions[i] == RT_SCHEDULER_REBUILD;
		_bind_capture(candidate.surf, candidate.binding);
		r_requests.push_back(request);
		const bool rebuilt_particles = dynamic_actions[i] == RT_SCHEDULER_REBUILD && rt_particles_rebuild_every_frame(dynamic_items[i].particles, dynamic_items[i].blas_update);
		RTVertexCapture::DrawParams params = RTVertexCapture::make_draw_params(candidate.layout, request.arena_offset, candidate.transform, scene_data->cam_transform, rt_particles_dead_position(rebuilt_particles, avoid_inactive_primitives, candidate.dead_position));
		if (request.dice_surface) {
			// DISPLACEMENT_SPACING: the dice rate's footprint, what the dicing aims each segment at.
			bool orthogonal = false;
			const float spacing = dicer->_dice_rate() / MAX(RTDisplacementDicer::_dice_pixels_per_unit(p_render_data, orthogonal), 1e-6f);
			(orthogonal ? params.dice_spacing : params.dice_spacing_per_metre) = spacing;
		}
		const RenderForwardClustered::GeometryInstanceSurfaceDataCache *fade_surf = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(candidate.surf);
		if (dicer && fade_surf->shader && fade_surf->shader->rt_capture.displaces) {
			float fade[4];
			dicer->get_view_fade(fade); // Diced or not, as raster.
			params.fade_scale = fade[0];
			params.fade_bias = fade[1];
			params.pixel_per_metre = fade[2];
			params.pixel = fade[3];
			float off_view[5];
			dicer->get_view_off_view(off_view);
			memcpy(params.view_sides, off_view, sizeof(params.view_sides));
			params.off_view_scale = off_view[4];
		}
		capture_measure_tags.push_back(dynamic_scheduler.get_measure_tag(dynamic_items[i], dynamic_actions[i]));
		if (request.dice_record != UINT32_MAX) {
			// One record, drawn as its own instance: its points start at the block's start.
			params.vertex_count = 0;
			dice_skips[candidate.surf].count++;
		} else if (candidate.binding.merged) {
			// Recorded: from here on the merged capture leaves out the records this view dices, and only those.
			if (RTDiceRecordSet *set = state->dice_record_sets.getptr(candidate.surf)) {
				dice_skips[candidate.surf].request = capture_params.size();
				set->collapsed = set->wanted;
				if (set->wanted == 0) {
					state->dice_record_sets.erase(candidate.surf);
				}
			}
		}
		capture_params.push_back(params);
		const RenderForwardClustered::GeometryInstanceSurfaceDataCache *candidate_surf = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(candidate.surf);
		if (candidate_surf->owner->rt_rest_variant_source) {
			capture_params[capture_params.size() - 1].flags |= RTVertexCapture::DRAW_FLAG_IN_REST;
		}
		if (candidate.layout.records_hash != 0) {
			// Some owner records only (plant-assemblies.md step 7c): the draw reads their list (rt_capture_record_lists).
			const RecordSplit *split = record_split(candidate_surf->owner->data->base);
			if (split && split->hash == candidate.layout.records_hash) {
				capture_params[capture_params.size() - 1].record_list = capture_record_words.size() + 1;
				for (uint32_t r : split->captured) {
					capture_record_words.push_back(r);
				}
			}
		}
		arena_size += candidate.layout.total_bytes();
	}
	// Merged captures collapse the records recorded on their own this view (_apply_dice_records), listed in the
	// capture record words as the owner record lists are.
	for (KeyValue<const void *, DiceSkip> &kv : dice_skips) {
		DiceSkip &skip = kv.value;
		skip.first = capture_record_words.size();
		skip.count = 0;
		const uint32_t *first = dice_record_first.getptr(kv.key);
		for (uint32_t b = first ? *first : UINT32_MAX; b != UINT32_MAX; b = dice_record_bindings[b].next_record) {
			if (dice_record_bindings[b].request != UINT32_MAX) {
				capture_record_words.push_back(dice_record_bindings[b].dice_record);
				skip.count++;
			}
		}
		if (skip.request != UINT32_MAX) {
			capture_params[skip.request].skip_first = skip.first;
			capture_params[skip.request].skip_count = skip.count;
		}
	}
	_collect_cage_captures(p_render_data, mode, r_requests, arena_size);
	_collect_rest_records(p_render_data, ctx, r_requests, arena_size);
	_reserve_capture_arena(arena_size);
	if (r_requests.is_empty()) {
		return;
	}

	_rt_update_or_grow_storage(capture_params_buffer, capture_params_capacity, capture_params.ptr(), capture_params.size() * sizeof(RTVertexCapture::DrawParams), "RT vertex capture params");
	// Bound with every capture draw, so kept with one word when no draw lists records.
	if (capture_record_words.is_empty()) {
		capture_record_words.push_back(0);
	}
	_rt_update_or_grow_storage(capture_records_buffer, capture_records_capacity, capture_record_words.ptr(), capture_record_words.size() * sizeof(uint32_t), "RT vertex capture record lists");
}

// ---------------------------------------------------------------------------
// Measured capture bounds (docs/ideas/dynamic-blas-compaction.md, "Measured bounds")
// ---------------------------------------------------------------------------

// The view that reads back capture bounds (one RenderRaytracing at a time, as with cage levels).
static RenderRaytracing *_rt_bounds_owner = nullptr;

// Points per workgroup of capture_bounds.glsl: 16 per invocation.
static constexpr uint32_t RT_BOUNDS_CHUNK_POINTS = 256 * 16;

// Inverse of order_float in capture_bounds.glsl, which maps floats to uints of the same order for its atomics.
static float _rt_unorder_float(uint32_t p_ordered) {
	const uint32_t bits = (p_ordered & 0x80000000u) ? p_ordered & 0x7FFFFFFFu : ~p_ordered;
	float value;
	memcpy(&value, &bits, sizeof(value));
	return value;
}

void RenderRaytracing::measure_capture_bounds(const LocalVector<RTCaptureRequest> &p_requests) {
	// BERLENGA_PT_MEASURED_BOUNDS=0: the AABB test alone, as before (the A/B for trace time and rebuild counts).
	static const bool enabled = OS::get_singleton()->get_environment("BERLENGA_PT_MEASURED_BOUNDS") != "0";
	if (!enabled || !capture_bounds_shader.pipeline.is_valid() || capture_arena.is_null()) {
		return;
	}
	capture_bounds_jobs.clear();
	capture_bounds_chunks.clear();
	LocalVector<RTSchedulerMeasureTag> tags;
	const uint32_t count = MIN(p_requests.size(), capture_measure_tags.size());
	for (uint32_t i = 0; i < count; i++) {
		const RTCaptureRequest &request = p_requests[i];
		const RTSchedulerMeasureTag &tag = capture_measure_tags[i];
		const uint64_t points = request.layout.point_count();
		if (tag.slot == UINT32_MAX || !request.recorded || points == 0 || points > UINT32_MAX) {
			continue;
		}
		CaptureBoundsJob job;
		job.position_word = request.arena_offset / 4;
		job.point_count = uint32_t(points);
		for (int k = 0; k < 3; k++) {
			job.bounds_min[k] = UINT32_MAX;
			job.bounds_max[k] = 0;
		}
		const uint32_t job_index = capture_bounds_jobs.size();
		for (uint32_t first = 0; first < job.point_count; first += RT_BOUNDS_CHUNK_POINTS) {
			CaptureBoundsChunk chunk;
			chunk.job = job_index;
			chunk.first_point = first;
			chunk.point_count = MIN(RT_BOUNDS_CHUNK_POINTS, job.point_count - first);
			capture_bounds_chunks.push_back(chunk);
		}
		capture_bounds_jobs.push_back(job);
		tags.push_back(tag);
	}
	if (capture_bounds_jobs.is_empty()) {
		return;
	}

	RD *rd = RD::get_singleton();
	const uint32_t job_bytes = capture_bounds_jobs.size() * sizeof(CaptureBoundsJob);
	const uint32_t chunk_bytes = capture_bounds_chunks.size() * sizeof(CaptureBoundsChunk);
	if (job_bytes > capture_bounds_job_capacity) {
		_free_rid_if_valid(capture_bounds_job_buffer);
		capture_bounds_job_capacity = job_bytes + job_bytes / 2;
		capture_bounds_job_buffer = rd->storage_buffer_create(capture_bounds_job_capacity);
		rd->set_resource_name(capture_bounds_job_buffer, "RT capture bounds");
	}
	if (chunk_bytes > capture_bounds_chunk_capacity) {
		_free_rid_if_valid(capture_bounds_chunk_buffer);
		capture_bounds_chunk_capacity = chunk_bytes + chunk_bytes / 2;
		capture_bounds_chunk_buffer = rd->storage_buffer_create(capture_bounds_chunk_capacity);
		rd->set_resource_name(capture_bounds_chunk_buffer, "RT capture bounds chunks");
	}
	rd->buffer_update(capture_bounds_job_buffer, 0, job_bytes, capture_bounds_jobs.ptr());
	rd->buffer_update(capture_bounds_chunk_buffer, 0, chunk_bytes, capture_bounds_chunks.ptr());

	Vector<RD::Uniform> uniforms;
	const RID buffers[] = { capture_arena, capture_bounds_job_buffer, capture_bounds_chunk_buffer };
	for (int b = 0; b < 3; b++) {
		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, b, buffers[b]);
		uniforms.push_back(u);
	}
	RID uniform_set = rd->uniform_set_create(uniforms, capture_bounds_shader.version_shader, 0, /*p_linear_pool=*/true);
	ERR_FAIL_COND_MSG(!uniform_set.is_valid(), "Couldn't bind the capture bounds pass.");
	const uint32_t chunks = capture_bounds_chunks.size();
	const uint32_t push[4] = { chunks, 0, 0, 0 };
	const uint32_t groups_x = MIN(chunks, 65535u);
	RD::get_singleton()->draw_command_begin_label("RT Capture Bounds");
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, capture_bounds_shader.pipeline);
	rd->compute_list_bind_uniform_set(list, uniform_set, 0);
	rd->compute_list_set_push_constant(list, push, sizeof(push));
	rd->compute_list_dispatch(list, groups_x, (chunks + groups_x - 1) / groups_x, 1);
	rd->compute_list_end();
	rd->free_rid(uniform_set);
	RD::get_singleton()->draw_command_end_label();

	const uint64_t ticket = capture_bounds_next_ticket++;
	if (rd->buffer_get_data_async(capture_bounds_job_buffer, callable_mp_static(&RenderRaytracing::_on_capture_bounds_read).bind(ticket), 0, job_bytes) == OK) {
		_rt_bounds_owner = this;
		capture_bounds_pending[ticket] = tags;
	}
}

// Called by RenderingDevice as it begins a later frame: applied before that frame's scheduling.
void RenderRaytracing::_on_capture_bounds_read(const PackedByteArray &p_data, uint64_t p_ticket) {
	if (_rt_bounds_owner == nullptr) {
		return;
	}
	CaptureBoundsReadback readback;
	readback.ticket = p_ticket;
	readback.data = p_data;
	_rt_bounds_owner->capture_bounds_readbacks.push_back(readback);
}

void RenderRaytracing::_apply_capture_bounds_readbacks() {
	// 1: the bounds of each rebuild; 2: of every measured update too.
	static const int refit_log = OS::get_singleton()->get_environment("BERLENGA_PT_REFIT_LOG").to_int();
	for (const CaptureBoundsReadback &readback : capture_bounds_readbacks) {
		const LocalVector<RTSchedulerMeasureTag> *tags = capture_bounds_pending.getptr(readback.ticket);
		if (!tags) {
			continue;
		}
		const CaptureBoundsJob *jobs = reinterpret_cast<const CaptureBoundsJob *>(readback.data.ptr());
		const uint32_t count = MIN(tags->size(), uint32_t(readback.data.size() / sizeof(CaptureBoundsJob)));
		for (uint32_t j = 0; j < count; j++) {
			Vector3 size;
			for (int k = 0; k < 3; k++) {
				size[k] = MAX(_rt_unorder_float(jobs[j].bounds_max[k]) - _rt_unorder_float(jobs[j].bounds_min[k]), 0.0f);
			}
			const float area = float(2.0 * (size.x * size.y + size.y * size.z + size.z * size.x));
			if (!Math::is_finite(area)) {
				continue;
			}
			const RTSchedulerMeasureTag &tag = (*tags)[j];
			dynamic_scheduler.apply_measured_area(tag, area);
			if (refit_log >= (tag.rebuilt ? 1 : 2)) {
				print_line(vformat("PT_REFIT slot %d %s on bounds of %s m (area %.6f m2, %d points, build %d)", tag.slot, tag.rebuilt ? "built" : "refit", size, area, jobs[j].point_count, tag.build_serial));
			}
		}
		capture_bounds_pending.erase(readback.ticket);
	}
	capture_bounds_readbacks.clear();
	// Tickets whose read-back never came (the buffer was freed).
	const uint64_t oldest = capture_bounds_next_ticket > 64 ? capture_bounds_next_ticket - 64 : 0;
	LocalVector<uint64_t> stale;
	for (const KeyValue<uint64_t, LocalVector<RTSchedulerMeasureTag>> &kv : capture_bounds_pending) {
		if (kv.key < oldest) {
			stale.push_back(kv.key);
		}
	}
	for (uint64_t ticket : stale) {
		capture_bounds_pending.erase(ticket);
	}
}

void RenderRaytracing::_free_capture_bounds_buffers() {
	_free_rid_if_valid(capture_bounds_job_buffer);
	_free_rid_if_valid(capture_bounds_chunk_buffer);
	capture_bounds_job_capacity = capture_bounds_chunk_capacity = 0;
	if (_rt_bounds_owner == this) {
		_rt_bounds_owner = nullptr;
	}
}

// Adds 50% headroom past p_size, at most MAX_HEADROOM, so ramping capture sizes don't reallocate every frame. Never
// below the minimum: kept captures reference the arena (without reading it), so it must stay valid once created.
static uint32_t _rt_capture_arena_target(uint64_t p_size) {
	constexpr uint64_t MIN_SIZE = 64 * 1024;
	constexpr uint64_t MAX_HEADROOM = 256 * 1024 * 1024;
	// A CPU device keeps no headroom: its buffers are system memory, and a reallocation there costs little.
	static const bool cpu_device = RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU;
	const uint64_t headroom = cpu_device ? 0 : MIN(p_size / 2, MAX_HEADROOM);
	return uint32_t(CLAMP(p_size + headroom, MIN_SIZE, uint64_t(UINT32_MAX)));
}

// Makes the capture arena hold at least p_size bytes for the current view. Shrinks when the largest view of a full
// time window used under a quarter of it, so a spike doesn't hold its memory until cleanup_caches.
void RenderRaytracing::_reserve_capture_arena(uint64_t p_size) {
	constexpr uint64_t SHRINK_WINDOW_MSEC = 5000;
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	capture_arena_used = p_size;
	capture_arena_window_peak = MAX(capture_arena_window_peak, p_size);

	uint32_t capacity = capture_arena_capacity;
	if (p_size > capacity) {
		capacity = _rt_capture_arena_target(p_size);
	} else if (now - capture_arena_window_start >= SHRINK_WINDOW_MSEC) {
		if (capture_arena_window_peak * 4 < capacity) {
			capacity = _rt_capture_arena_target(capture_arena_window_peak);
		}
		capture_arena_window_start = now;
		capture_arena_window_peak = p_size;
	}
	if (capacity == capture_arena_capacity) {
		return;
	}
	_free_rid_if_valid(capture_arena);
	capture_arena_capacity = capacity;
	capture_arena = RD::get_singleton()->storage_buffer_create(capacity);
	RD::get_singleton()->set_resource_name(capture_arena, "RT vertex capture arena");
}

// Commits the capture recorded for p_surf this view to its entry. Returns the surface's binding, or null when the
// surface has no capture to trace. r_recorded is the request recorded this view; null when the entry keeps its last capture.
RenderRaytracing::CaptureBinding *RenderRaytracing::_commit_capture(const void *p_surf, LocalVector<RTCaptureRequest> &r_captures, RTCaptureRequest *&r_recorded) {
	r_recorded = nullptr;
	return _commit_binding(p_surf, _capture_binding(p_surf), r_captures, r_recorded);
}

RenderRaytracing::CaptureBinding *RenderRaytracing::_commit_binding(const void *p_surf, CaptureBinding *p_binding, LocalVector<RTCaptureRequest> &r_captures, RTCaptureRequest *&r_recorded) {
	r_recorded = nullptr;
	CaptureBinding *binding = p_binding;
	if (!binding) {
		return nullptr;
	}
	RTCaptureState *capture = _capture_state(*binding);
	ERR_FAIL_NULL_V(capture, nullptr);
	if (binding->request != UINT32_MAX && r_captures[binding->request].recorded) {
		r_recorded = &r_captures[binding->request];
		r_recorded->committed = true;
		capture->frame = RSG::rasterizer->get_frame_number();
		capture->stamp = ++capture_stamp_counter;
		capture->inputs = binding->inputs;
		// The owner records it holds, when some only (recorded this frame: the budget's split of this frame).
		capture->records = RTRecordSplit();
		if (binding->inputs.records != 0) {
			const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf =
					static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
			const RecordSplit *split = record_split(surf->owner->data->base);
			if (split && split->hash == binding->inputs.records) {
				capture->records.captured = split->captured;
				capture->records.rests = split->rests;
				capture->records.hash = split->hash;
				capture->records.owner = split->owner;
			}
		}
	}
	return capture->stamp != 0 ? binding : nullptr;
}

void RenderRaytracing::_fill_captured_source(const void *p_surf, CaptureBinding &p_binding, const RTCaptureRequest *p_recorded, RTDeformedGeometrySource &r_source) {
	r_source = RTDeformedGeometrySource();
	r_source.cache_handle = &p_binding.entry;
	if (p_recorded) {
		r_source.current_vb = capture_arena;
		r_source.current_vb_offset = p_recorded->arena_offset;
	}
	r_source.captured = true;
	const RenderForwardClustered::GeometryInstanceSurfaceDataCache *surf = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf);
	r_source.has_rest = RTVertexCapture::needs_rest(surf->shader->rt_capture);
	r_source.force_rebuild = p_recorded && p_binding.rebuild;
	r_source.rebuild_only = surf->owner && rt_resolve_blas_update(surf->owner->rt_blas_update, surf->shader->rt_blas_update) == RSE::RT_BLAS_UPDATE_REBUILD;
	r_source.rebuilds_only = p_binding.rebuilds_only;
	r_source.change_stamp = _capture_state(p_binding)->stamp;
	// A record's entry is its own: the record in the key's top bits, above any pointer.
	r_source.cache_key = uint64_t(uintptr_t(p_surf)) ^ (p_binding.dice_record != UINT32_MAX ? uint64_t(p_binding.dice_record + 1) << 48 : 0);
	r_source.dice_surface = p_binding.dice_surface;
}

// Fills r_source with the mesh surface's captured geometry: the capture recorded for this view, or the one its entry
// keeps. False when the surface has no capture to trace.
bool RenderRaytracing::_resolve_captured_source(const void *p_surf, LocalVector<RTCaptureRequest> &r_captures, RTDeformedGeometrySource &r_source) {
	RTCaptureRequest *recorded = nullptr;
	CaptureBinding *binding = _commit_capture(p_surf, r_captures, recorded);
	if (!binding) {
		return false;
	}
	_fill_captured_source(p_surf, *binding, recorded, r_source);
	return true;
}

// Each record diced on its own is traced only with a capture recorded this view: the merged capture collapsed exactly
// the records recorded this view, so an older dice mesh would double or miss a record.
void RenderRaytracing::get_dice_record_sources(const void *p_surf, LocalVector<RTCaptureRequest> &r_captures, LocalVector<RTDeformedGeometrySource> &r_sources, LocalVector<uint32_t> &r_records) {
	r_sources.clear();
	r_records.clear();
	const uint32_t *first = dice_record_first.getptr(p_surf);
	for (uint32_t b = first ? *first : UINT32_MAX; b != UINT32_MAX; b = dice_record_bindings[b].next_record) {
		CaptureBinding &binding = dice_record_bindings[b];
		RTCaptureRequest *recorded = nullptr;
		if (!_commit_binding(p_surf, &binding, r_captures, recorded) || !recorded) {
			continue;
		}
		RTDeformedGeometrySource source;
		_fill_captured_source(p_surf, binding, recorded, source);
		r_sources.push_back(source);
		r_records.push_back(binding.dice_record);
	}
}

// Resolves a captured MultiMesh or particle surface to its merged entry: a capture recorded this view rebakes it,
// otherwise the entry keeps its last bake. False when the surface has no capture to trace.
bool RenderRaytracing::_resolve_captured_mm(const void *p_surf, LocalVector<RTCaptureRequest> &r_captures, RID &r_entry, RTSchedulerAction &r_action, RTMergeBakeInputs &r_bake) {
	RTCaptureRequest *recorded = nullptr;
	const CaptureBinding *binding = _commit_capture(p_surf, r_captures, recorded);
	if (!binding) {
		return false;
	}
	r_entry = binding->entry;
	r_action = RT_SCHEDULER_HOLD;
	if (recorded) {
		r_action = binding->rebuild ? RT_SCHEDULER_REBUILD : RT_SCHEDULER_REFIT;
	}
	r_bake.captured = true;
	r_bake.rebuilds_only = binding->rebuilds_only;
	r_bake.capture_offset = recorded ? recorded->arena_offset : RT_OFFSET_NONE;
	r_bake.has_rest = RTVertexCapture::needs_rest(static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(p_surf)->shader->rt_capture);
	return true;
}

// Records this view's captured rebakes (merged_capture_copies), after the merge compute list.
void RenderRaytracing::flush_merged_capture_copies() {
	const uint64_t start = rt_mm_now();
	RD *rd = RD::get_singleton();
	for (const MergedCaptureCopy &copy : merged_capture_copies) {
		rd->buffer_copy(capture_arena, copy.dst, copy.src_offset, 0, copy.bytes);
	}
	rt_merge_stats[2] += merged_capture_copies.size();
	rt_merge_stats[3] += rt_mm_now() - start;
	merged_capture_copies.clear();
}

// Keeps the merged positions of r_entry's previous capture as its motion vector source before a new capture is baked.
void RenderRaytracing::_snapshot_captured_positions(RTMergedMMEntry &r_entry, uint32_t p_point_count) {
	const uint32_t bytes = p_point_count * 12;
	if (!r_entry.blas_built_once || !_rt_ensure_prev_pos_buffer(r_entry, bytes)) {
		return;
	}
	RD::get_singleton()->buffer_copy(r_entry.merged_vtx_buffer, r_entry.prev_pos_buffer, 0, 0, bytes);
	r_entry.motion_frame = RSG::rasterizer->get_frame_number();
}

// ---------------------------------------------------------------------------
// Surface BLAS helper (shared between static and deformed paths)
// ---------------------------------------------------------------------------

// Fills RTSurfaceData geometry metadata from the surface format.
// Returns the RIDs needed for BLAS creation so _populate_surface_blas can use them.
static void _fill_surface_geometry_data(
		void *p_mesh_surface,
		bool p_force_uncompressed,
		RTSurfaceData *r_surf_data,
		RID *r_vertex_buffer = nullptr,
		RID *r_attribute_buffer = nullptr,
		RID *r_index_buffer = nullptr,
		uint32_t p_lod = 0) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();

	uint64_t surface_format = mesh_storage->mesh_surface_get_format(p_mesh_surface);
	// Forcing uncompressed only affects the vertex buffer (positions and TBN); the attribute buffer keeps its format.
	bool attributes_compressed = surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
	bool compressed = attributes_compressed && !p_force_uncompressed;
	bool is_2d = surface_format & RSE::ARRAY_FLAG_USE_2D_VERTICES;

	r_surf_data->is_compressed = compressed;

	RT_GeometryData &geom = r_surf_data->geometry;
	memset(&geom, 0, sizeof(geom));
	geom.rest_byte_offset = RT_OFFSET_NONE;
	r_surf_data->sources = RTGeometrySources();

	RID vertex_buffer = mesh_storage->mesh_surface_get_vertex_buffer(p_mesh_surface);
	RID attribute_buffer = mesh_storage->mesh_surface_get_attribute_buffer(p_mesh_surface);
	RID index_buffer = mesh_storage->mesh_surface_get_index_buffer(p_mesh_surface, p_lod);

	if (r_vertex_buffer) {
		*r_vertex_buffer = vertex_buffer;
	}
	if (r_attribute_buffer) {
		*r_attribute_buffer = attribute_buffer;
	}
	if (r_index_buffer) {
		*r_index_buffer = index_buffer;
	}

	uint32_t vertex_count = mesh_storage->mesh_surface_get_vertex_count(p_mesh_surface);
	uint32_t index_count = mesh_storage->mesh_surface_get_index_count(p_mesh_surface, p_lod);

	geom.vertex_count = vertex_count;

	// Position stride
	uint32_t position_stride;
	if (is_2d) {
		position_stride = sizeof(float) * 2;
	} else if (compressed) {
		position_stride = sizeof(uint16_t) * 4;
	} else {
		position_stride = sizeof(float) * 3;
	}
	geom.position_stride = position_stride;

	// Normal/tangent layout
	uint32_t normal_stride;
	uint32_t tangent_stride = 0;
	geom.normal_byte_offset = RT_OFFSET_NONE;
	geom.tangent_byte_offset = RT_OFFSET_NONE;
	uint32_t current_offset = position_stride * vertex_count;

	bool has_normal = surface_format & RSE::ARRAY_FORMAT_NORMAL;
	bool has_tangent = surface_format & RSE::ARRAY_FORMAT_TANGENT;

	if (compressed) {
		normal_stride = sizeof(uint16_t) * 2;
		if (has_normal) {
			geom.normal_byte_offset = current_offset;
			current_offset += normal_stride * vertex_count;
		}
	} else {
		if (has_normal && has_tangent) {
			normal_stride = sizeof(uint16_t) * 4;
			tangent_stride = sizeof(uint16_t) * 4;
			geom.normal_byte_offset = current_offset;
			geom.tangent_byte_offset = current_offset;
			current_offset += normal_stride * vertex_count;
		} else if (has_normal) {
			normal_stride = sizeof(uint16_t) * 2;
			geom.normal_byte_offset = current_offset;
			current_offset += normal_stride * vertex_count;
		} else {
			normal_stride = 0;
		}
	}
	geom.normal_stride = normal_stride;
	geom.tangent_stride = tangent_stride;
	geom.flags = (compressed ? RT_GEOM_FLAG_COMPRESSED : 0) | (attributes_compressed ? RT_GEOM_FLAG_COMPRESSED_UV : 0);

	if (compressed) {
		AABB surface_aabb = mesh_storage->mesh_surface_get_aabb(p_mesh_surface);
		geom.aabb_size_x = surface_aabb.size.x;
		geom.aabb_size_y = surface_aabb.size.y;
		geom.aabb_size_z = surface_aabb.size.z;
		geom.aabb_pos_x = surface_aabb.position.x;
		geom.aabb_pos_y = surface_aabb.position.y;
		geom.aabb_pos_z = surface_aabb.position.z;
	} else {
		geom.aabb_size_x = 1.0f;
		geom.aabb_size_y = 1.0f;
		geom.aabb_size_z = 1.0f;
		geom.aabb_pos_x = 0.0f;
		geom.aabb_pos_y = 0.0f;
		geom.aabb_pos_z = 0.0f;
	}

	// Attribute buffer layout
	uint32_t attrib_offset = 0;
	geom.uv_byte_offset = RT_OFFSET_NONE;
	geom.uv2_byte_offset = RT_OFFSET_NONE;
	geom.color_byte_offset = RT_OFFSET_NONE;

	if (surface_format & RSE::ARRAY_FORMAT_COLOR) {
		geom.color_byte_offset = attrib_offset;
		attrib_offset += sizeof(uint32_t);
	}
	if (surface_format & RSE::ARRAY_FORMAT_TEX_UV) {
		geom.uv_byte_offset = attrib_offset;
		attrib_offset += attributes_compressed ? sizeof(uint16_t) * 2 : sizeof(float) * 2;
	}
	if (surface_format & RSE::ARRAY_FORMAT_TEX_UV2) {
		geom.uv2_byte_offset = attrib_offset;
		attrib_offset += attributes_compressed ? sizeof(uint16_t) * 2 : sizeof(float) * 2;
	}
	// CUSTOM0-3 follow in order; the hit shaders read them for vertex() (CUSTOM0..CUSTOM3), as raster's vertex stage does.
	geom.custom_layout = MIN(attrib_offset, 0xFFu);
	for (int ci = 0; ci < RSE::ARRAY_CUSTOM_COUNT; ci++) {
		const uint32_t fmt_shift[RSE::ARRAY_CUSTOM_COUNT] = { RSE::ARRAY_FORMAT_CUSTOM0_SHIFT, RSE::ARRAY_FORMAT_CUSTOM1_SHIFT, RSE::ARRAY_FORMAT_CUSTOM2_SHIFT, RSE::ARRAY_FORMAT_CUSTOM3_SHIFT };
		if (surface_format & (1ULL << (RSE::ARRAY_CUSTOM0 + ci))) {
			uint32_t fmt = (surface_format >> fmt_shift[ci]) & RSE::ARRAY_FORMAT_CUSTOM_MASK;
			const uint32_t fmtsize[RSE::ARRAY_CUSTOM_MAX] = { 4, 4, 4, 8, 4, 8, 12, 16 };
			attrib_offset += fmtsize[fmt];
			geom.custom_layout |= (8u | (fmt & 7u)) << (8 + 4 * ci);
		}
	}
	geom.attribute_stride = attrib_offset;

	// UV scale (fp16 packed, matches GLSL unpackHalf2x16)
	Vector4 uv_scale = mesh_storage->mesh_surface_get_uv_scale(p_mesh_surface);
	geom.uv_scale_packed = (uint32_t(Math::make_half_float(uv_scale.y)) << 16) | Math::make_half_float(uv_scale.x);
	geom.uv2_scale_packed = (uint32_t(Math::make_half_float(uv_scale.w)) << 16) | Math::make_half_float(uv_scale.z);

	// Index format (no device address — caller fills those in)
	if (index_buffer.is_valid() && index_count > 0) {
		bool is_16bit = vertex_count <= 65536 && vertex_count > 0;
		geom.index_format = is_16bit ? RT_INDEX_FORMAT_UINT16 : RT_INDEX_FORMAT_UINT32;
		geom.primitive_count = index_count / 3;
	} else {
		geom.index_format = RT_INDEX_FORMAT_NONE;
		geom.primitive_count = vertex_count / 3;
	}
}

// Fills the geometry metadata, device addresses and BLAS triangle geometry of one mesh surface.
// Returns false when the surface has no vertex buffer to build from.
static bool _fill_surface_blas_geometry(
		void *p_mesh_surface,
		RID p_vertex_buffer_override,
		RID p_index_buffer_override,
		bool p_force_uncompressed,
		RTSurfaceData *r_surf_data,
		RD::AccelerationStructureGeometry &r_as_geom,
		uint32_t p_lod,
		uint32_t p_primitive_count) {
	RID vertex_buffer, attribute_buffer, index_buffer;
	_fill_surface_geometry_data(p_mesh_surface, p_force_uncompressed, r_surf_data,
			&vertex_buffer, &attribute_buffer, &index_buffer, p_lod);
	if (p_primitive_count > 0) {
		r_surf_data->geometry.primitive_count = p_primitive_count; // An override index buffer of that many triangles.
	}

	if (p_vertex_buffer_override.is_valid()) {
		vertex_buffer = p_vertex_buffer_override;
	}
	if (p_index_buffer_override.is_valid()) {
		index_buffer = p_index_buffer_override;
	}
	if (!vertex_buffer.is_valid()) {
		return false;
	}

	RT_GeometryData &geom = r_surf_data->geometry;
	RTGeometrySources &sources = r_surf_data->sources;

	geom.vertex_buffer_address = _rt_buffer_address(vertex_buffer, sources.vertex);
	if (attribute_buffer.is_valid()) {
		geom.attribute_buffer_address = _rt_buffer_address(attribute_buffer, sources.attribute);
	}
	if (index_buffer.is_valid() && geom.index_format != RT_INDEX_FORMAT_NONE) {
		geom.index_buffer_address = _rt_buffer_address(index_buffer, sources.index);
	}

	const bool is_2d = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_format(p_mesh_surface) & RSE::ARRAY_FLAG_USE_2D_VERTICES;
	RD::DataFormat pos_format;
	if (is_2d) {
		pos_format = RD::DATA_FORMAT_R32G32_SFLOAT;
	} else if (r_surf_data->is_compressed) {
		pos_format = RD::DATA_FORMAT_R16G16B16A16_UNORM;
	} else {
		pos_format = RD::DATA_FORMAT_R32G32B32_SFLOAT;
	}

	r_as_geom = RD::AccelerationStructureGeometry();
	r_as_geom.type = RD::AccelerationStructureGeometry::TYPE_TRIANGLES;
	// Shadow rays multiply each transparent surface's coverage in its any-hit: one call per surface.
	r_as_geom.flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
	r_as_geom.geometry.triangles.vertex_buffer = vertex_buffer;
	r_as_geom.geometry.triangles.vertex_stride = geom.position_stride;
	r_as_geom.geometry.triangles.vertex_count = geom.vertex_count;
	r_as_geom.geometry.triangles.vertex_format = pos_format;

	const uint32_t index_count = (geom.index_format != RT_INDEX_FORMAT_NONE) ? geom.primitive_count * 3 : 0;
	if (index_buffer.is_valid() && index_count > 0) {
		r_as_geom.geometry.triangles.index_buffer = index_buffer;
		r_as_geom.geometry.triangles.index_count = index_count;
	}
	return true;
}

void RenderRaytracing::_populate_surface_blas(
		void *p_mesh_surface,
		RID p_vertex_buffer_override,
		RID p_index_buffer_override,
		bool p_force_uncompressed,
		bool p_prefer_fast_build,
		bool p_allow_update,
		uint32_t p_cache_key,
		RTSurfaceData *r_surf_data,
		LocalVector<RID> &r_dirty_blas_list,
		uint32_t p_lod,
		RTOmmEntry *p_omm) {
	blas_transform_pool.release(r_surf_data->blas_transform);
	RD::AccelerationStructureGeometry as_geom;
	if (!_fill_surface_blas_geometry(p_mesh_surface, p_vertex_buffer_override, p_index_buffer_override, p_force_uncompressed, r_surf_data, as_geom, p_lod)) {
		return;
	}
	if (p_omm && p_omm->primitive_count == r_surf_data->geometry.primitive_count) {
		_omm_attach(p_omm, as_geom);
	}

	const String name = String(p_vertex_buffer_override.is_valid() ? "RT BLAS deformed [" : "RT BLAS [") + itos(p_cache_key) + (p_lod ? " LOD " + itos(p_lod) : String()) + "]";
	_assign_compression_transforms(blas_transform_pool, &r_surf_data->geometry, &as_geom, &r_surf_data->blas_transform, 1);
	r_surf_data->blas = _create_blas({ &as_geom, 1 }, p_prefer_fast_build, p_allow_update, name, r_dirty_blas_list);
	if (!r_surf_data->blas.is_valid()) {
		_free_blas_resources(blas_transform_pool, r_surf_data->blas, &r_surf_data->blas_transform, 1);
	} else if (as_geom.geometry.triangles.micromap.is_valid()) {
		p_omm->deformed_blases.push_back(r_surf_data->blas); // Kept while a persistent TLAS slot traces it.
	}
}

// ---------------------------------------------------------------------------
// Uniform packing (file-local helpers)
// ---------------------------------------------------------------------------

static float _def_real(const ShaderLanguage::ShaderNode::Uniform &u, int idx) {
	return (int)u.default_value.size() > idx ? u.default_value[idx].real : 0.0f;
}

static int32_t _def_sint(const ShaderLanguage::ShaderNode::Uniform &u, int idx) {
	return (int)u.default_value.size() > idx ? u.default_value[idx].sint : 0;
}

static uint32_t _def_uint(const ShaderLanguage::ShaderNode::Uniform &u, int idx) {
	return (int)u.default_value.size() > idx ? u.default_value[idx].uint : 0u;
}

static uint32_t _def_bool(const ShaderLanguage::ShaderNode::Uniform &u, int idx) {
	return (int)u.default_value.size() > idx ? (uint32_t)u.default_value[idx].boolean : 0u;
}

// Match raster UBO fill
static bool _val_is_scalar(const Variant &val) {
	return val.get_type() == Variant::FLOAT || val.get_type() == Variant::INT || val.get_type() == Variant::BOOL;
}

static void pack_uniform(const ShaderLanguage::ShaderNode::Uniform &u, const Variant &val, uint8_t *dst) {
	using SL = ShaderLanguage;

	switch (u.type) {
		case SL::TYPE_FLOAT: {
			float v = _val_is_scalar(val) ? (float)(double)val : _def_real(u, 0);
			memcpy(dst, &v, 4);
		} break;
		case SL::TYPE_INT: {
			int32_t v = _val_is_scalar(val) ? (int32_t)(int64_t)val : _def_sint(u, 0);
			memcpy(dst, &v, 4);
		} break;
		case SL::TYPE_UINT: {
			uint32_t v = _val_is_scalar(val) ? (uint32_t)(int64_t)val : _def_uint(u, 0);
			memcpy(dst, &v, 4);
		} break;
		case SL::TYPE_BOOL: {
			uint32_t v = _val_is_scalar(val) ? (uint32_t)(bool)val : _def_bool(u, 0);
			memcpy(dst, &v, 4);
		} break;
		case SL::TYPE_VEC2: {
			float fv[2];
			if (val.get_type() == Variant::VECTOR2 || val.get_type() == Variant::VECTOR2I) {
				Vector2 v = val;
				fv[0] = (float)v.x;
				fv[1] = (float)v.y;
			} else {
				fv[0] = _def_real(u, 0);
				fv[1] = _def_real(u, 1);
			}
			memcpy(dst, fv, 8);
		} break;
		case SL::TYPE_VEC3: {
			float fv[3] = {};
			if (val.get_type() == Variant::VECTOR3) {
				Vector3 v = val;
				fv[0] = (float)v.x;
				fv[1] = (float)v.y;
				fv[2] = (float)v.z;
			} else if (val.get_type() == Variant::COLOR) {
				Color c = val;
				if (u.hint == SL::ShaderNode::Uniform::HINT_SOURCE_COLOR) {
					c = c.srgb_to_linear();
				}
				fv[0] = c.r;
				fv[1] = c.g;
				fv[2] = c.b;
			} else {
				fv[0] = _def_real(u, 0);
				fv[1] = _def_real(u, 1);
				fv[2] = _def_real(u, 2);
				if (u.hint == SL::ShaderNode::Uniform::HINT_SOURCE_COLOR) {
					// A source_color default is sRGB, as raster converts it (material_storage.cpp).
					const Color c = Color(fv[0], fv[1], fv[2]).srgb_to_linear();
					fv[0] = c.r;
					fv[1] = c.g;
					fv[2] = c.b;
				}
			}
			memcpy(dst, fv, 12);
		} break;
		case SL::TYPE_VEC4: {
			float fv[4] = {};
			if (val.get_type() == Variant::COLOR) {
				Color c = val;
				if (u.hint == SL::ShaderNode::Uniform::HINT_SOURCE_COLOR) {
					c = c.srgb_to_linear();
				}
				fv[0] = c.r;
				fv[1] = c.g;
				fv[2] = c.b;
				fv[3] = c.a;
			} else if (val.get_type() == Variant::VECTOR4) {
				Vector4 v = val;
				fv[0] = (float)v.x;
				fv[1] = (float)v.y;
				fv[2] = (float)v.z;
				fv[3] = (float)v.w;
			} else {
				for (int i = 0; i < 4; i++) {
					fv[i] = _def_real(u, i);
				}
				if (u.hint == SL::ShaderNode::Uniform::HINT_SOURCE_COLOR) {
					const Color c = Color(fv[0], fv[1], fv[2], fv[3]).srgb_to_linear();
					fv[0] = c.r;
					fv[1] = c.g;
					fv[2] = c.b;
				}
			}
			memcpy(dst, fv, 16);
		} break;
		case SL::TYPE_IVEC2: {
			int32_t iv[2];
			if (val.get_type() == Variant::VECTOR2I) {
				Vector2i v = val;
				iv[0] = v.x;
				iv[1] = v.y;
			} else {
				iv[0] = _def_sint(u, 0);
				iv[1] = _def_sint(u, 1);
			}
			memcpy(dst, iv, 8);
		} break;
		case SL::TYPE_IVEC3: {
			int32_t iv[3] = {};
			if (val.get_type() == Variant::VECTOR3I) {
				Vector3i v = val;
				iv[0] = v.x;
				iv[1] = v.y;
				iv[2] = v.z;
			} else {
				for (int i = 0; i < 3; i++) {
					iv[i] = _def_sint(u, i);
				}
			}
			memcpy(dst, iv, 12);
		} break;
		case SL::TYPE_IVEC4: {
			int32_t iv[4] = {};
			if (val.get_type() == Variant::VECTOR4I) {
				Vector4i v = val;
				iv[0] = v.x;
				iv[1] = v.y;
				iv[2] = v.z;
				iv[3] = v.w;
			} else {
				for (int i = 0; i < 4; i++) {
					iv[i] = _def_sint(u, i);
				}
			}
			memcpy(dst, iv, 16);
		} break;
		case SL::TYPE_UVEC2: {
			uint32_t uv[2];
			if (val.get_type() == Variant::VECTOR2I) {
				Vector2i v = val;
				uv[0] = (uint32_t)v.x;
				uv[1] = (uint32_t)v.y;
			} else {
				uv[0] = _def_uint(u, 0);
				uv[1] = _def_uint(u, 1);
			}
			memcpy(dst, uv, 8);
		} break;
		case SL::TYPE_UVEC3: {
			uint32_t uv[3] = {};
			if (val.get_type() == Variant::VECTOR3I) {
				Vector3i v = val;
				uv[0] = (uint32_t)v.x;
				uv[1] = (uint32_t)v.y;
				uv[2] = (uint32_t)v.z;
			} else {
				for (int i = 0; i < 3; i++) {
					uv[i] = _def_uint(u, i);
				}
			}
			memcpy(dst, uv, 12);
		} break;
		case SL::TYPE_UVEC4: {
			uint32_t uv[4] = {};
			if (val.get_type() == Variant::VECTOR4I) {
				Vector4i v = val;
				uv[0] = (uint32_t)v.x;
				uv[1] = (uint32_t)v.y;
				uv[2] = (uint32_t)v.z;
				uv[3] = (uint32_t)v.w;
			} else {
				for (int i = 0; i < 4; i++) {
					uv[i] = _def_uint(u, i);
				}
			}
			memcpy(dst, uv, 16);
		} break;
		case SL::TYPE_BVEC2: {
			uint32_t bv[2] = { _def_bool(u, 0), _def_bool(u, 1) };
			memcpy(dst, bv, 8);
		} break;
		case SL::TYPE_BVEC3: {
			uint32_t bv[3] = { _def_bool(u, 0), _def_bool(u, 1), _def_bool(u, 2) };
			memcpy(dst, bv, 12);
		} break;
		case SL::TYPE_BVEC4: {
			uint32_t bv[4] = { _def_bool(u, 0), _def_bool(u, 1), _def_bool(u, 2), _def_bool(u, 3) };
			memcpy(dst, bv, 16);
		} break;
		case SL::TYPE_MAT2: {
			// std140: mat2 = 2 column vec2s, each padded to vec4 (2x16 = 32 bytes).
			float m[8] = {};
			if (val.get_type() == Variant::TRANSFORM2D) {
				Transform2D t = val;
				m[0] = (float)t[0].x;
				m[1] = (float)t[0].y;
				m[4] = (float)t[1].x;
				m[5] = (float)t[1].y;
			} else {
				for (int i = 0; i < 4; i++) {
					m[(i / 2) * 4 + (i % 2)] = _def_real(u, i);
				}
			}
			memcpy(dst, m, 32);
		} break;
		case SL::TYPE_MAT3: {
			// std140: mat3 = 3 column vec3s, each padded to vec4 (3x16 = 48 bytes).
			float m[12] = {};
			if (val.get_type() == Variant::BASIS) {
				Basis b = val;
				for (int col = 0; col < 3; col++) {
					Vector3 c = b.get_column(col);
					m[col * 4 + 0] = (float)c.x;
					m[col * 4 + 1] = (float)c.y;
					m[col * 4 + 2] = (float)c.z;
				}
			} else {
				for (int i = 0; i < 9; i++) {
					m[(i / 3) * 4 + (i % 3)] = _def_real(u, i);
				}
			}
			memcpy(dst, m, 48);
		} break;
		case SL::TYPE_MAT4: {
			// std140: mat4 = 4 column vec4s (4x16 = 64 bytes).
			float m[16] = {};
			if (val.get_type() == Variant::PROJECTION) {
				Projection p = val;
				for (int col = 0; col < 4; col++) {
					m[col * 4 + 0] = (float)p.columns[col].x;
					m[col * 4 + 1] = (float)p.columns[col].y;
					m[col * 4 + 2] = (float)p.columns[col].z;
					m[col * 4 + 3] = (float)p.columns[col].w;
				}
			} else if (val.get_type() == Variant::TRANSFORM3D) {
				Transform3D t = val;
				Projection p(t);
				for (int col = 0; col < 4; col++) {
					m[col * 4 + 0] = (float)p.columns[col].x;
					m[col * 4 + 1] = (float)p.columns[col].y;
					m[col * 4 + 2] = (float)p.columns[col].z;
					m[col * 4 + 3] = (float)p.columns[col].w;
				}
			} else {
				for (int i = 0; i < 16; i++) {
					m[i] = _def_real(u, i);
				}
			}
			memcpy(dst, m, 64);
		} break;
		default:
			break;
	}
}

// ---------------------------------------------------------------------------
// Procedural geometry processing
// ---------------------------------------------------------------------------

void RenderRaytracing::update_procedural_blas(RTProceduralState *p_state, LocalVector<RID> &r_dirty_blas_list) {
	// Pack AABB data into a byte buffer.
	Vector<uint8_t> aabb_bytes;
	uint32_t aabb_count = 1;

	if (p_state->aabb_data.size() >= 6 && (p_state->aabb_data.size() % 6) == 0) {
		aabb_count = p_state->aabb_data.size() / 6;
		aabb_bytes.resize(p_state->aabb_data.size() * sizeof(float));
		memcpy(aabb_bytes.ptrw(), p_state->aabb_data.ptr(), aabb_bytes.size());
	} else {
		const AABB &a = p_state->culling_aabb;
		float single[6] = {
			(float)a.position.x, (float)a.position.y, (float)a.position.z,
			(float)(a.position.x + a.size.x), (float)(a.position.y + a.size.y), (float)(a.position.z + a.size.z)
		};
		aabb_bytes.resize(sizeof(single));
		memcpy(aabb_bytes.ptrw(), single, sizeof(single));
	}

	uint32_t required_bytes = aabb_bytes.size();
	bool needs_new_blas = false;

	// Grow-only: only recreate the buffer when capacity is exceeded or count changed.
	if (required_bytes > p_state->gpu_buffer_capacity || aabb_count != p_state->aabb_count) {
		_free_rid_if_valid(p_state->blas);
		_free_rid_if_valid(p_state->gpu_buffer);
		p_state->gpu_buffer = RD::get_singleton()->storage_buffer_create(required_bytes, aabb_bytes,
				0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		RD::get_singleton()->set_resource_name(p_state->gpu_buffer, "RT procedural AABB buffer");
		p_state->gpu_buffer_capacity = required_bytes;
		p_state->aabb_count = aabb_count;
		needs_new_blas = true;
	} else {
		// Buffer is large enough -- just update contents.
		RD::get_singleton()->buffer_update(p_state->gpu_buffer, 0, required_bytes, aabb_bytes.ptr());
		needs_new_blas = !p_state->blas.is_valid();
	}

	if (needs_new_blas) {
		ERR_FAIL_COND(!p_state->gpu_buffer.is_valid());

		RD::AccelerationStructureGeometry geom;
		geom.type = RD::AccelerationStructureGeometry::TYPE_AABBS;
		geom.geometry.aabbs.buffer = p_state->gpu_buffer;
		geom.geometry.aabbs.count = aabb_count;
		geom.geometry.aabbs.stride = 24; // VkAabbPositionsKHR: two float3 (min, max).
		p_state->blas = RD::get_singleton()->blas_create({ &geom, 1 }, RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT);
		RD::get_singleton()->set_resource_name(p_state->blas, "RT procedural BLAS");
	}

	// BDA for shader access.
	if (p_state->expose_bounds && p_state->gpu_buffer.is_valid()) {
		p_state->gpu_buffer_address = RD::get_singleton()->buffer_get_device_address(p_state->gpu_buffer);
	} else {
		p_state->gpu_buffer_address = 0;
	}

	if (p_state->blas.is_valid()) {
		r_dirty_blas_list.push_back(p_state->blas);
	}
}

// ---------------------------------------------------------------------------
// Material processing
// ---------------------------------------------------------------------------

// Traced for surfaces without a material.
static RTMaterialData &_rt_default_material() {
	static RTMaterialData s_default_mat = [] {
		RTMaterialData mat;
		mat.data = rt_material_data_default();
		return mat;
	}();
	return s_default_mat;
}

const RTMaterialCacheEntry *RenderRaytracing::_find_material_cache_entry(uint32_t p_slot) const {
	const uint32_t chunk_idx = p_slot >> RT_CACHE_CHUNK_SHIFT;
	if (chunk_idx >= uint32_t(material_chunks.size()) || !material_chunks[chunk_idx]) {
		return nullptr;
	}
	return &material_chunks[chunk_idx][p_slot & RT_CACHE_CHUNK_MASK];
}

void RenderRaytracing::_touch_material_entry(RTMaterialCacheEntry &r_entry, uint32_t p_slot, uint32_t p_frame) {
	if (r_entry.last_used_frame != p_frame && r_entry.ptr->is_custom_shader) {
		custom_material_slots.push_back(p_slot);
	}
	r_entry.last_used_frame = p_frame;
}

// A hit group slot only changes when the shader source is first registered, so checking once per frame catches it.
// False when the slot changed, which invalidates the cached UBO layout and BDA.
bool RenderRaytracing::_custom_shader_slot_current(RTMaterialCacheEntry &r_entry, RID p_material_rid, uint32_t p_frame) {
	const uint32_t shader_id = RendererRD::MaterialStorage::get_singleton()->material_get_shader_id(p_material_rid);
	if (SceneShaderRaytracing::get_singleton()->register_custom_shader(shader_id, p_material_rid) != r_entry.ptr->rt_sbt_offset) {
		material_slot_version++;
		return false;
	}
	r_entry.slot_checked_frame = p_frame;
	return true;
}

void RenderRaytracing::_refresh_custom_shader_slots() {
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	if (frame == material_frame) {
		return;
	}
	material_frame = frame;
	SWAP(custom_material_slots, custom_material_slots_prev);
	custom_material_slots.clear();
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	// Custom materials traced last frame whose shadow needs their own any-hit (a cut-out, blend or transmitted shadow
	// that is not BaseMaterial3D's albedo alpha): an inline shadow query hands each of their candidates to a callable.
	// None: inline shadow rays decide every candidate in the query itself (rendering/pathtracing/inline_shadow_rays_auto).
	// A material counts for 30 frames after it was last traced, so the choice does not flip with the frames a material
	// happens to be looked up in (each flip is a pipeline variant switch).
	for (uint32_t slot : custom_material_slots_prev) {
		const RTMaterialCacheEntry *entry = _find_material_cache_entry(slot);
		const RTMaterialData *mat = entry ? entry->ptr : nullptr;
		if (!mat || !mat->is_custom_shader || mat->rt_sbt_offset == 0 || mat->data.shadow_opacity.albedo) {
			continue;
		}
		const SceneShaderRaytracing::CustomShaderEntry *cse = shader->get_custom_shader_entry(mat->rt_sbt_offset);
		if (!cse || cse->uses_alpha_clip || cse->needs_full_any_hit || cse->casts_transmitted_shadow) {
			shadow_callable_slots[slot] = frame;
		}
	}
	for (HashMap<uint32_t, uint32_t>::Iterator it = shadow_callable_slots.begin(); it;) {
		HashMap<uint32_t, uint32_t>::Iterator next = it;
		++next;
		if (frame - it->value > 30u) {
			shadow_callable_slots.remove(it);
		}
		it = next;
	}
	const uint32_t callable_materials = shadow_callable_slots.size();
	// Inline only after 30 refreshes in a row with none: at start-up the first materials traced are often plain ones
	// (ground, sky) and the grass arrives frames later, and each switch builds another pipeline variant (minutes on a
	// software device, a hitch on any). Back to traced at once when one appears.
	shadow_callable_clear_frames = callable_materials == 0 ? shadow_callable_clear_frames + 1 : 0;
	SceneShaderRaytracing::shadow_callable_materials.set(material_frame_count++ < 2 || (callable_materials == 0 && shadow_callable_clear_frames < 30u) ? UINT32_MAX : callable_materials);
	{
		// Logged when the choice changes, so a run shows which shadow rays it timed.
		static int last_inline = -1;
		const bool inline_now = SceneShaderRaytracing::use_inline_shadow_rays();
		perf_feature_set(PERF_RT_INLINE_SHADOWS, inline_now);
		if (int(inline_now) != last_inline) {
			last_inline = int(inline_now);
			print_line(vformat("Path tracing: shadow rays %s (%d traced custom materials need their own shadow any-hit).", inline_now ? "inline" : "traced", callable_materials));
		}
	}
	for (uint32_t slot : custom_material_slots_prev) {
		RTMaterialCacheEntry *entry = get_material_cache_entry(slot);
		if (!entry->ptr || !entry->ptr->is_custom_shader || entry->slot_checked_frame == frame) {
			continue;
		}
		// Stale entries are rebuilt on use, which registers the shader again.
		const RID material = RID::from_uint64((uint64_t(entry->cached_rid_version) << 32) | slot);
		if (!material_storage->owns_material(material) || material_storage->material_get_rt_invalidation_counter(material) != entry->cached_counter) {
			continue;
		}
		// A changed slot stays unchecked, so the next use rebuilds the entry like process_material always did.
		_custom_shader_slot_current(*entry, material, frame);
	}
}

const RTMaterialData *RenderRaytracing::lookup_material(RID p_material_rid, uint16_t p_material_invalidation_counter, uint32_t &r_slot) const {
	if (!p_material_rid.is_valid()) {
		r_slot = UINT32_MAX;
		return &_rt_default_material();
	}
	r_slot = get_rid_index(p_material_rid);
	const RTMaterialCacheEntry *entry = _find_material_cache_entry(r_slot);
	if (!entry || !entry->ptr || entry->cached_rid_version != get_rid_version(p_material_rid) || entry->cached_counter != p_material_invalidation_counter) {
		return nullptr;
	}
	const bool slot_checked = !entry->ptr->is_custom_shader || entry->slot_checked_frame == RSG::rasterizer->get_frame_number();
	return slot_checked ? entry->ptr : nullptr;
}

RTMaterialData *RenderRaytracing::touch_material(uint32_t p_slot) {
	if (p_slot == UINT32_MAX) {
		return &_rt_default_material();
	}
	RTMaterialCacheEntry *entry = get_material_cache_entry(p_slot);
	_touch_material_entry(*entry, p_slot, RSG::rasterizer->get_frame_number());
	return entry->ptr;
}

// Whether anything but directional lights and the sky is sampled as a light in this view: the omni, spot and area lights
// gather_lights() would take, and the emissive surfaces of the last built frame. A material that turns Emission on
// counts at once, so a lamp loaded into the scene is sampled from its first frame. One that was loaded long before it is
// first drawn is found by bounce rays alone in that one frame, which has the same mean.
bool RenderRaytracing::_has_local_lights(const RenderDataRD *p_render_data) {
	const RTBaseMaterialState used = RTBaseMaterialState::decode(RendererRD::MaterialStorage::get_singleton()->material_get_rt_state_bits_in_use());
	const bool emission_arrived = used.emission && !emission_in_use;
	emission_in_use = used.emission;
	if ((emission_arrived || !emissive_candidates.is_empty()) && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/emissive_lights")) {
		return true;
	}
	if (!p_render_data || !p_render_data->lights || !p_render_data->rt_lights) {
		return false;
	}
	RendererRD::LightStorage *ls = RendererRD::LightStorage::get_singleton();
	const Vector3 camera = p_render_data->scene_data->cam_transform.origin;
	const PagedArray<RID> &lights = *p_render_data->rt_lights;
	for (uint32_t i = 0; i < (uint32_t)lights.size(); i++) {
		const float distance = ls->light_instance_get_base_transform(lights[i]).origin.distance_to(camera);
		if (ls->light_get_distance_fade(ls->light_instance_get_base_light(lights[i]), distance) > 0.0f) {
			return true;
		}
	}
	return false;
}

uint32_t RenderRaytracing::scene_elision_flags(const RenderDataRD *p_render_data) {
	uint32_t flags = SceneShaderRaytracing::compute_scene_elision_flags();
	if (!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/scene_feature_elision")) {
		return flags;
	}
	// The same tests as the features' own (RT_PARAM_CAUSTICS_STATE, RT_MATERIAL_FEATURE_MEDIA, m.subsurface): what folds
	// out would have been skipped at run time.
	// A water material counts from the frame it is loaded, before its first trace puts it in the cache that is scanned.
	const RTBaseMaterialState used = RTBaseMaterialState::decode(RendererRD::MaterialStorage::get_singleton()->material_get_rt_state_bits_in_use());
	// Once seen it stays compiled in for a while (RTVolumes::ELISION_WINDOW_USEC, as gas does): water that leaves and
	// comes back would otherwise build its variant each time.
	const bool media_named = used.transmission_volume || (RendererRD::MaterialStorage::get_singleton()->material_get_rt_named_features_in_use() & RendererRD::MaterialStorage::RT_NAMED_MEDIUM) != 0;
	const bool bounds_media = media_named || _materials_bound_media();
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (media_named || (bounds_media && !media_scan_unknown)) {
		media_seen_usec = MAX(now, uint64_t(1));
	}
	const bool media_lately = media_seen_usec != 0 && now - MIN(media_seen_usec, now) <= RTVolumes::ELISION_WINDOW_USEC;
	if (!(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/refraction") && (bounds_media || media_lately))) {
		flags |= SceneShaderRaytracing::RT_FLAG_SCENE_NO_MEDIA;
	}
	// Lamps, fires and glowing surfaces: kept for a while once seen, as water is.
	if (_has_local_lights(p_render_data)) {
		local_lights_seen_usec = MAX(now, uint64_t(1));
	}
	if (local_lights_seen_usec == 0 || now - MIN(local_lights_seen_usec, now) > RTVolumes::ELISION_WINDOW_USEC) {
		flags |= SceneShaderRaytracing::RT_FLAG_SCENE_NO_LOCAL_LIGHTS;
	}
	// Skin comes with hair, so the two share a bit.
	if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/subsurface_scattering") && _materials_scatter_below_surface()) {
		flags &= ~uint32_t(SceneShaderRaytracing::RT_FLAG_SCENE_NO_HAIR);
	}
	return flags;
}

// Whether any live material in the cache can bound a medium: a BaseMaterial3D with Transmission that is not
// thin-walled, or a shader writing TRANSMISSION and IOR. Only those turn a path or a caustic photon into a medium
// (MEDIUM_CHANGE_FLAG), so without one the camera medium probe and the caustics find nothing and are skipped.
// Errs towards true: a custom shader whose entry is not known yet counts, and freed materials drop out on the next
// scan, which any material change or rebuild triggers.
bool RenderRaytracing::_materials_bound_media() {
	_scan_material_media();
	return media_scan_found;
}

// Whether any live material scatters light below its surface: BaseMaterial3D's Subsurf Scatter, or a shader writing
// SSS_STRENGTH. Errs towards true the same way.
bool RenderRaytracing::_materials_scatter_below_surface() {
	const RTBaseMaterialState used = RTBaseMaterialState::decode(RendererRD::MaterialStorage::get_singleton()->material_get_rt_state_bits_in_use());
	if (used.subsurface_scattering || (RendererRD::MaterialStorage::get_singleton()->material_get_rt_named_features_in_use() & RendererRD::MaterialStorage::RT_NAMED_SUBSURFACE) != 0) {
		return true;
	}
	_scan_material_media();
	return subsurface_scan_found;
}

// Whether any live material can be a thin caster (RT_MAT_BLEND_CLASS_THIN). Errs towards true the same way.
bool RenderRaytracing::_materials_cast_thin_shadows() {
	if ((RendererRD::MaterialStorage::get_singleton()->material_get_rt_named_features_in_use() & RendererRD::MaterialStorage::RT_NAMED_THIN_CASTER) != 0) {
		return true;
	}
	_scan_material_media();
	return thin_caster_scan_found;
}

void RenderRaytracing::_scan_material_media() {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	const uint64_t version = material_storage->material_get_rt_version();
	if (version == media_scan_material_version && material_rebuild_serial == media_scan_rebuild_serial) {
		return;
	}
	media_scan_material_version = version;
	media_scan_rebuild_serial = material_rebuild_serial;
	media_scan_found = false;
	media_scan_unknown = false;
	subsurface_scan_found = false;
	thin_caster_scan_found = false;
	bool media_known = false;
	const uint32_t slot_count = uint32_t(material_chunks.size()) * RT_CACHE_CHUNK_SIZE;
	for (uint32_t slot = 0; slot < slot_count && !(media_known && subsurface_scan_found && thin_caster_scan_found); slot++) {
		const RTMaterialCacheEntry *entry = _find_material_cache_entry(slot);
		if (!entry || !entry->ptr) {
			continue;
		}
		const RID material = RID::from_uint64((uint64_t(entry->cached_rid_version) << 32) | slot);
		if (!material_storage->owns_material(material)) {
			continue;
		}
		const RTMaterialData *mat = entry->ptr;
		thin_caster_scan_found = thin_caster_scan_found || mat->thin_caster;
		if (mat->data.flags & RT_MAT_FLAG_VOLUME) {
			media_known = true;
		} else if (mat->is_custom_shader && mat->rt_sbt_offset > 0) { // Slot 0 (no code of its own): traced as a plain material.
			const SceneShaderRaytracing::CustomShaderEntry *custom = shader->get_custom_shader_entry(mat->rt_sbt_offset);
			media_known = media_known || (custom && custom->may_refract);
			media_scan_unknown = media_scan_unknown || !custom;
			subsurface_scan_found = subsurface_scan_found || !custom || custom->uses_subsurface;
		}
	}
	media_scan_found = media_known || media_scan_unknown;
	media_scan_unknown = media_scan_unknown && !media_known;
}

// A material texture swapped in place (texture streaming changes its mips): the cached RenderingDevice RIDs
// follow it, so the opacity micromap of an alpha-tested surface rebakes from the new texture (its key holds
// the texture) instead of reading a freed one. The bindless slots already follow (BindlessBlock).
void RenderRaytracing::_texture_replaced_listener(void *p_self, RID p_old, RID p_new) {
	RenderRaytracing *self = static_cast<RenderRaytracing *>(p_self);
	const uint32_t slot_count = uint32_t(self->material_chunks.size()) * RT_CACHE_CHUNK_SIZE;
	for (uint32_t slot = 0; slot < slot_count; slot++) {
		const RTMaterialCacheEntry *entry = self->_find_material_cache_entry(slot);
		if (!entry || !entry->ptr) {
			continue;
		}
		RTMaterialData *mat = entry->ptr;
		RID *rids[4] = { &mat->albedo_texture_rd, &mat->normal_texture_rd, &mat->orm_texture_rd, &mat->emission_texture_rd };
		for (RID *rid : rids) {
			if (*rid == p_old) {
				*rid = p_new;
			}
		}
	}
}

// Texture streaming under path tracing (docs/ideas/quality-and-budgets.md). Raster fragments report the mip
// each material samples; a path tracer also samples in reflections, refractions and bounces, often off screen.
// Each frame: give every traced material that streams textures its feedback index (rt_streaming_report() writes
// the ray cone's footprint there), and ask full resolution for alpha-tested ones, whose any-hit shaders and
// opacity micromaps read the base level.
void RenderRaytracing::_update_streaming_feedback() {
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	if (streaming_index_frame == frame) {
		return;
	}
	streaming_index_frame = frame;
	TextureStreaming *streaming = TextureStreaming::get_singleton();
	if (!streaming || !GLOBAL_GET_CACHED(bool, "rendering/textures/streaming/enabled")) {
		return;
	}
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	const uint32_t slot_count = uint32_t(material_chunks.size()) * RT_CACHE_CHUNK_SIZE;
	streaming_index.resize(slot_count + 1);
	for (uint32_t &index : streaming_index) {
		index = UINT32_MAX;
	}
	bool any = false;
	for (uint32_t slot = 0; slot < slot_count; slot++) {
		const RTMaterialCacheEntry *entry = _find_material_cache_entry(slot);
		if (!entry || !entry->ptr || entry->ptr->table_index >= streaming_index.size()) {
			continue;
		}

		const RID material = RID::from_uint64((uint64_t(entry->cached_rid_version) << 32) | slot);
		if (!material_storage->owns_material(material)) {
			continue;
		}
		const RendererRD::MaterialStorage::MaterialData *data = material_storage->material_get_data(material, RendererRD::MaterialStorage::SHADER_TYPE_3D);
		if (!data || data->material_feedback_rid.is_null()) {
			continue;
		}
		streaming_index[entry->ptr->table_index] = streaming->feedback_buffer_material_index(data->material_feedback_rid);
		any = true;
		// Alpha-tested and blended surfaces are read by any-hit (shadow and visibility rays) at the base level,
		// with no ray cone; keep them whole while they are traced.
		// (Alpha scissor is a surface flag in the TLAS, so ask the shader the way _rt_uses_alpha_scissor() does. A
		// bare discard does not make a surface any-hit: every BaseMaterial3D has one for the camera cut-out.)
		const SceneShaderForwardClustered::ShaderData *shader_data = static_cast<const SceneShaderForwardClustered::MaterialData *>(data)->shader_data;
		const bool any_hit = entry->ptr->is_custom_shader || (entry->ptr->data.flags & RT_MAT_FLAG_TRANSPARENT) ||
				(shader_data && (shader_data->uses_alpha_clip || shader_data->uses_alpha_antialiasing));
		if (entry->last_used_frame + 2 >= frame && any_hit) {
			streaming->feedback_report_material(data->material_feedback_rid, 0.0f);
		}
	}
	if (!any) {
		return;
	}
	RD *rd = RD::get_singleton();
	const uint32_t count = streaming_index.size();
	if (streaming_index_buffer.is_null() || streaming_index_capacity < count) {
		if (streaming_index_buffer.is_valid()) {
			rd->free_rid(streaming_index_buffer);
		}
		streaming_index_capacity = MAX(count, 256u);
		streaming_index_buffer = rd->storage_buffer_create(streaming_index_capacity * sizeof(uint32_t));
		Vector<uint8_t> fill;
		fill.resize(streaming_index_capacity * sizeof(uint32_t));
		memset(fill.ptrw(), 0xFF, fill.size());
		rd->buffer_update(streaming_index_buffer, 0, fill.size(), fill.ptr());
	}
	rd->buffer_update(streaming_index_buffer, 0, count * sizeof(uint32_t), streaming_index.ptr());
#endif
}

// Whether a shader draws every point of its surfaces opaque: it neither blends, discards nor writes alpha.
static bool _rt_shader_opaque_everywhere(const SceneShaderForwardClustered::ShaderData *p_shader) {
	return p_shader && p_shader->rt_blend_class() == SceneShaderForwardClustered::ShaderData::RT_BLEND_OPAQUE &&
			!p_shader->uses_discard && !p_shader->uses_alpha && !p_shader->uses_alpha_clip && !p_shader->uses_alpha_antialiasing && !p_shader->uses_depth_prepass_alpha;
}

// How well a uniform's name fits the surface itself: 2 names its albedo outright, 1 may, 0 says nothing, -1 names
// another thing's. By whole words: "primary_color" is no "rim" light's.
static int _rt_stand_in_name_score(const StringName &p_name) {
	const PackedStringArray words = String(p_name).to_snake_case().split("_", false);
	for (const char *other : { "emission", "emissive", "emit", "glow", "subsurface", "sss", "backlight", "transmission", "specular", "rim", "detail", "mask", "wet", "wetness", "dirt", "mud", "snow" }) {
		if (words.has(other)) {
			return -1;
		}
	}
	const bool color = words.has("color") || words.has("colour") || words.has("col");
	const bool base = words.has("base") || words.has("main");
	if (words.has("albedo") || words.has("diffuse") || words.has("basecolor") || (base && (color || words.has("tex") || words.has("texture"))) ||
			(words.size() == 1 && (color || words[0] == "tint"))) {
		return 2;
	}
	return color || base ? 1 : 0;
}

// The look of a custom shader's surface while the default hit group stands in for its own (RTTlasBuilder::_hit_group_fallback_ok()).
// The default one reads BaseMaterial3D's uniforms, which a hand-written shader need not have: without this such a
// surface is plain white until its hit group is linked. Taken from the shader's declarations: its source_color texture
// and tint, its hint_normal texture and its hint_roughness_* one, the best named of each and then the first declared.
// A hit group of its own reads none of these fields.
static void _rt_infer_stand_in(RID p_material, const SceneShaderRaytracing::CustomShaderEntry &p_entry, BindlessBlock *p_bindless, RT_MaterialData &r_mat) {
	using Uniform = ShaderLanguage::ShaderNode::Uniform;
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();

	uint32_t albedo_index = 0;
	int albedo_score = -1;
	int normal_score = -2;
	int roughness_score = -2;
	for (const SceneShaderRaytracing::TextureUniformInfo &t : p_entry.texture_uniforms) {
		const bool roughness = t.hint >= Uniform::HINT_ROUGHNESS_R && t.hint <= Uniform::HINT_ROUGHNESS_GRAY;
		const bool normal = t.hint == Uniform::HINT_NORMAL || t.hint == Uniform::HINT_ROUGHNESS_NORMAL;
		if (t.is_global || !(t.use_color || normal || roughness)) {
			continue;
		}
		const int score = _rt_stand_in_name_score(t.name);
		int &best = normal ? normal_score : (roughness ? roughness_score : albedo_score);
		if (score <= best) {
			continue;
		}
		const Variant value = material_storage->material_get_param(p_material, t.name);
		if (value.get_type() != Variant::OBJECT && value.get_type() != Variant::RID) {
			continue; // Unset, or an array of textures.
		}
		const RID texture = value;
		// The default hit group samples 2D textures only.
		if (!texture.is_valid() || texture_storage->texture_get_type(texture) != RendererRD::TextureStorage::TYPE_2D) {
			continue;
		}
		const RID rd_texture = texture_storage->texture_get_rd_texture(texture, t.use_color);
		if (!rd_texture.is_valid()) {
			continue;
		}
		best = score;
		const uint32_t index = p_bindless->add_texture(rd_texture);
		if (normal) {
			r_mat.normal_texture.index = index;
			r_mat.flags |= RT_MAT_FLAG_HAS_NORMAL_MAP;
		} else if (roughness) {
			r_mat.roughness_texture.index = index;
			r_mat.roughness_texture.channel = uint32_t(RT_TEXTURE_CHANNEL_RED) + uint32_t(t.hint - Uniform::HINT_ROUGHNESS_R);
		} else {
			albedo_index = index;
		}
	}
	r_mat.albedo_texture.index = albedo_index;

	// Beside a texture only a colour that is named as the surface's own: another could tint anything.
	const Uniform *tint = nullptr;
	StringName tint_name;
	int tint_score = albedo_index != 0 ? 1 : -1;
	for (const KeyValue<StringName, Uniform> &kv : p_entry.uniforms) {
		const Uniform &u = kv.value;
		if (u.is_texture() || u.scope != Uniform::SCOPE_LOCAL || u.array_size > 0 || u.hint != Uniform::HINT_SOURCE_COLOR ||
				(u.type != ShaderLanguage::TYPE_VEC3 && u.type != ShaderLanguage::TYPE_VEC4)) {
			continue;
		}
		const int score = _rt_stand_in_name_score(kv.key);
		if (score > tint_score || (tint && score == tint_score && u.order < tint->order)) {
			tint = &u;
			tint_name = kv.key;
			tint_score = score;
		}
	}
	if (tint) {
		float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		pack_uniform(*tint, material_storage->material_get_param(p_material, tint_name), reinterpret_cast<uint8_t *>(color));
		for (int i = 0; i < 3; i++) {
			r_mat.albedo_color[i] = color[i];
		}
	}
}

RTMaterialData *RenderRaytracing::process_material(RID p_material_rid, uint16_t p_material_invalidation_counter) {
	if (!p_material_rid.is_valid()) {
		return &_rt_default_material();
	}

	// Cache lookup
	uint32_t mat_idx = get_rid_index(p_material_rid);
	uint32_t mat_version = get_rid_version(p_material_rid);
	RTMaterialCacheEntry *entry = get_material_cache_entry(mat_idx);

	uint32_t current_frame = RSG::rasterizer->get_frame_number();
	bool needs_refresh = !entry->ptr ||
			entry->cached_rid_version != mat_version ||
			entry->cached_counter != p_material_invalidation_counter;

	if (!needs_refresh) {
		_touch_material_entry(*entry, mat_idx, current_frame);
		if (entry->ptr->is_custom_shader && entry->slot_checked_frame != current_frame && !_custom_shader_slot_current(*entry, p_material_rid, current_frame)) {
			needs_refresh = true;
		}
		if (!needs_refresh) {
			return entry->ptr;
		}
	}

	// Cache miss - need to rebuild material
	material_rebuild_serial++;
	if (!entry->ptr) {
		entry->ptr = memnew(RTMaterialData);
		entry->ptr->table_index = mat_idx + 1;
	}

	RTMaterialData *mat_data = entry->ptr;
	RT_MaterialData &mat = mat_data->data;

	mat = rt_material_data_default();

	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();

	// Helper lambda to get texture from material parameter
	// p_srgb should be true for color textures (albedo, emission) that need sRGB->linear conversion
	auto get_material_texture = [&](const StringName &p_param, bool p_srgb = false) -> RID {
		Variant tex_var = material_storage->material_get_param(p_material_rid, p_param);
		if (tex_var.get_type() == Variant::OBJECT || tex_var.get_type() == Variant::RID) {
			RID tex_rid = tex_var;
			if (tex_rid.is_valid()) {
				return texture_storage->texture_get_rd_texture(tex_rid, p_srgb);
			}
		}
		return RID();
	};

	// Textures
	// Albedo is a color texture - needs sRGB->linear conversion
	RID albedo_rd = get_material_texture("texture_albedo", true);
	mat_data->albedo_texture_rd = albedo_rd; // The opacity micromap bake reads its alpha.
	// A custom shader's any-hit tests ALPHA against what it writes to ALPHA_SCISSOR_THRESHOLD; for BaseMaterial3D code
	// (render_mode rt_opacity_albedo) that is this uniform. Hit group 0 tests against 0.5.
	mat_data->alpha_scissor_threshold = 0.5f;
	{
		const Variant threshold_var = material_storage->material_get_param(p_material_rid, "alpha_scissor_threshold");
		if (threshold_var.get_type() == Variant::FLOAT) {
			mat_data->alpha_scissor_threshold = threshold_var;
		}
	}
	if (albedo_rd.is_valid()) {
		mat.albedo_texture.index = bindless_block->add_texture(albedo_rd);
	}

	// Feature switches packed by BaseMaterial3D::_update_shader. Absent = not a BaseMaterial3D.
	const Variant rt_state_var = material_storage->material_get_param(p_material_rid, RTBaseMaterialState::PARAM_NAME);
	const bool is_base_material = rt_state_var.get_type() == Variant::INT;
	const RTBaseMaterialState rt_state = is_base_material ? RTBaseMaterialState::decode(rt_state_var) : RTBaseMaterialState();

	// A BaseMaterial3D keeps its normal texture when normal_enabled is off: raster ignores it, and so must this.
	RID normal_rd = (!is_base_material || rt_state.normal_map) ? get_material_texture("texture_normal") : RID();
	if (normal_rd.is_valid()) {
		mat.normal_texture.index = bindless_block->add_texture(normal_rd);
		mat.flags |= RT_MAT_FLAG_HAS_NORMAL_MAP;

		Variant normal_scale_var = material_storage->material_get_param(p_material_rid, "normal_scale");
		if (normal_scale_var.get_type() == Variant::FLOAT) {
			mat.normal_map_depth = normal_scale_var;
		}
	}

	auto get_texture_idx = [&](const StringName &p_param) -> uint32_t {
		RID tex_rd = get_material_texture(p_param);
		return tex_rd.is_valid() ? bindless_block->add_texture(tex_rd) : 0u; // 0 is the white default.
	};
	auto get_mask_channel = [&](const StringName &p_param) -> RTTextureChannel {
		Variant v = material_storage->material_get_param(p_material_rid, p_param);
		if (v.get_type() != Variant::VECTOR4) {
			return RT_TEXTURE_CHANNEL_RED;
		}
		Vector4 mask = v;
		return rt_texture_channel_from_mask(mask.x, mask.y, mask.z, mask.w);
	};
	auto set_texture = [](auto &r_texture, uint32_t p_index, RTTextureChannel p_channel) {
		r_texture.index = p_index;
		r_texture.channel = p_channel;
	};

	// Roughness, metallic and AO, sampled like BaseMaterial3D's generated fragment code.
	const bool ao_enabled = rt_state.ambient_occlusion;
	if (rt_state.orm) {
		const uint32_t orm_idx = get_texture_idx("texture_orm");
		set_texture(mat.roughness_texture, orm_idx, RT_TEXTURE_CHANNEL_GREEN);
		set_texture(mat.metallic_texture, orm_idx, RT_TEXTURE_CHANNEL_BLUE);
		if (ao_enabled) {
			set_texture(mat.ao_texture, orm_idx, RT_TEXTURE_CHANNEL_RED);
		}
	} else {
		const RTTextureChannel roughness_channel = RTTextureChannel(MIN(uint32_t(rt_state.roughness_texture_channel), uint32_t(RT_TEXTURE_CHANNEL_GRAYSCALE)));
		set_texture(mat.roughness_texture, get_texture_idx("texture_roughness"), roughness_channel);
		set_texture(mat.metallic_texture, get_texture_idx("texture_metallic"), get_mask_channel("metallic_texture_channel"));
		if (ao_enabled) {
			set_texture(mat.ao_texture, get_texture_idx("texture_ambient_occlusion"), get_mask_channel("ao_texture_channel"));
		}
	}

	// BaseMaterial3D keeps emission params populated with the feature disabled.
	const bool emission_enabled = !is_base_material || rt_state.emission;

	// Emission is a color texture - needs sRGB->linear conversion
	RID emission_rd = emission_enabled ? get_material_texture("texture_emission", true) : RID();
	if (emission_rd.is_valid()) {
		mat.emission_texture.index = bindless_block->add_texture(emission_rd);
		mat.flags |= RT_MAT_FLAG_HAS_EMISSION_TEX;
		// Set sensible defaults for emission when texture is present
		mat.emission_color[0] = 1.0f;
		mat.emission_color[1] = 1.0f;
		mat.emission_color[2] = 1.0f;
		mat.emission_strength = 1.0f;
	}

	// Material properties
	// Colors declared with source_color in Godot shaders are stored in sRGB;
	// material_get_param returns the raw sRGB value, so we convert to linear here.
	Variant albedo_var = material_storage->material_get_param(p_material_rid, "albedo");
	if (albedo_var.get_type() == Variant::COLOR) {
		Color c = ((Color)albedo_var).srgb_to_linear();
		mat.albedo_color[0] = c.r;
		mat.albedo_color[1] = c.g;
		mat.albedo_color[2] = c.b;
		mat.albedo_color[3] = c.a;
	}

	const bool is_builtin_standard = material_storage->material_is_builtin_standard_3d(p_material_rid);
	mat_data->is_custom_shader = !is_builtin_standard || material_storage->material_requires_custom_rt_hit_group(p_material_rid);
	if (mat_data->is_custom_shader && _debug_skip_custom_hit_group(p_material_rid)) {
		mat_data->is_custom_shader = false; // BERLENGA_RT_SKIP_HIT_GROUPS: drawn with the standard hit group instead
	}

	if (!mat_data->is_custom_shader) {
		mat_data->rt_sbt_offset = 0;
		// Switched away from a custom shader: uniform storage is dead.
		if (mat_data->uniform_pool_slot != UINT32_MAX) {
			mat_ubo_pool_release(mat_data->uniform_pool_slot);
			mat_data->uniform_pool_slot = UINT32_MAX;
		}
		_mat_free_dedicated_buffer(mat_data);
	} else {
		uint32_t shader_id = material_storage->material_get_shader_id(p_material_rid);
		mat_data->rt_sbt_offset = SceneShaderRaytracing::get_singleton()->register_custom_shader(shader_id, p_material_rid);

		const SceneShaderRaytracing::CustomShaderEntry *cse =
				SceneShaderRaytracing::get_singleton()->get_custom_shader_entry(mat_data->rt_sbt_offset);
		if (!is_builtin_standard && (!cse || cse->alpha_texture_buffer_offset == UINT32_MAX)) {
			mat.flags |= RT_MAT_FLAG_NO_RAY_QUERY_ALPHA;
		}
		// render_mode rt_opacity_albedo: shadow rays (inline, raytracing_shadow_inline_inc.glsl) test hit group 0's
		// albedo alpha against the shader's threshold instead of running its any-hit as a callable, and its own any-hit
		// does the same (RT_ALBEDO_OPACITY). Only for a cut-out that nothing else changes: no other discard (the camera
		// cut-out never runs in the tracer), no medium (its cut surface filters light), no swept spheres, no
		// intersection shader (CustomShaderEntry::albedo_opacity).
		mat.shadow_opacity.threshold = 0;
		mat.shadow_opacity.albedo = 0;
		{
			// As the 8 Dec opaque-traversal branch had it (lavapipe parity at the noise floor): a cut-out surface is cut or
			// opaque for shadows, its BACKLIGHT and TRANSMISSION only reach the shadow where it is not cut.
			if (cse && cse->albedo_opacity) {
				mat.shadow_opacity.threshold = rt_half(mat_data->alpha_scissor_threshold);
				mat.shadow_opacity.albedo = 1;
			}
		}
		if (cse && cse->uniform_total_size > 0) {
			Vector<uint8_t> ubo_data;
			ubo_data.resize(cse->uniform_total_size);
			memset(ubo_data.ptrw(), 0, cse->uniform_total_size);

			for (const KeyValue<StringName, ShaderLanguage::ShaderNode::Uniform> &kv : cse->uniforms) {
				const ShaderLanguage::ShaderNode::Uniform &u = kv.value;
				if (!SceneShaderRaytracing::is_material_buffer_uniform(u, cse->uniform_offsets)) {
					continue;
				}

				uint32_t offset = cse->uniform_offsets[u.order];
				uint32_t size = SceneShaderRaytracing::material_buffer_uniform_size(u);
				if (offset + size > cse->uniform_total_size) {
					continue;
				}

				uint8_t *dst = ubo_data.ptrw() + offset;

				if (u.scope == ShaderLanguage::ShaderNode::Uniform::SCOPE_GLOBAL) {
					int32_t idx = material_storage->global_shader_uniform_get_buffer_index(kv.key);
					uint32_t uidx = (idx >= 0) ? (uint32_t)idx : 0;
					memcpy(dst, &uidx, sizeof(uint32_t));
				} else if (u.array_size > 0) {
					// Arrays: the raster UBO's own std140 fill (16-byte element stride, linear colours as the forward
					// renderers ask), so a uniform array reads the same values in both renderers. Unset: zeros, as raster.
					Variant val = material_storage->material_get_param(p_material_rid, kv.key);
					if (val.get_type() != Variant::NIL) {
						RendererRD::MaterialStorage::fill_std140_uniform(u.type, u.array_size, val, dst, u.hint != ShaderLanguage::ShaderNode::Uniform::HINT_COLOR_CONVERSION_DISABLED);
					}
				} else {
					Variant val = material_storage->material_get_param(p_material_rid, kv.key);
					pack_uniform(u, val, dst);
				}
			}

			RendererRD::TextureStorage *ts = RendererRD::TextureStorage::get_singleton();
			for (int ti = 0; ti < cse->texture_uniforms.size(); ti++) {
				const SceneShaderRaytracing::TextureUniformInfo &tui = cse->texture_uniforms[ti];
				uint32_t bindless_idx = 0;

				if (tui.is_global) {
					RID tex_rid = material_storage->global_shader_uniform_get_texture(tui.name);
					if (tex_rid.is_valid()) {
						RID rd_tex = ts->texture_get_rd_texture(tex_rid, tui.use_color);
						if (rd_tex.is_valid()) {
							bindless_idx = bindless_block->add_texture(rd_tex);
						}
					}
				} else {
					Variant tex_var = material_storage->material_get_param(p_material_rid, tui.name);
					if (tex_var.get_type() == Variant::OBJECT || tex_var.get_type() == Variant::RID) {
						RID tex_rid = tex_var;
						if (tex_rid.is_valid()) {
							RID rd_tex = ts->texture_get_rd_texture(tex_rid, tui.use_color);
							if (rd_tex.is_valid()) {
								bindless_idx = bindless_block->add_texture(rd_tex);
							}
						}
					}
				}

				if (bindless_idx == 0 && tui.hint != ShaderLanguage::ShaderNode::Uniform::HINT_NONE) {
					using Hint = ShaderLanguage::ShaderNode::Uniform::Hint;
					RID default_tex;
					switch (tui.hint) {
						case Hint::HINT_DEFAULT_BLACK:
							default_tex = ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
							break;
						case Hint::HINT_DEFAULT_TRANSPARENT:
							default_tex = ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_TRANSPARENT);
							break;
						case Hint::HINT_NORMAL:
							default_tex = ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_NORMAL);
							break;
						case Hint::HINT_ANISOTROPY:
							default_tex = ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_ANISO);
							break;
						default:
							default_tex = ts->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE);
							break;
					}
					if (default_tex.is_valid()) {
						bindless_idx = bindless_block->add_texture(default_tex);
					}
				}

				RT_VALIDATE(rt_validation().check_texture_slot(tui.name, tui.buffer_offset, cse->uniform_total_size, bindless_idx,
						bindless_block ? bindless_block->get_texture_count() : 0));
				if (tui.buffer_offset + 4 <= cse->uniform_total_size) {
					memcpy(ubo_data.ptrw() + tui.buffer_offset, &bindless_idx, 4);
				}
			}

			// If the shader declared hint_alpha, mirror that bindless index into
			// mat.albedo_texture so ray_query_alpha_test() can sample it cheaply.
			if (cse->alpha_texture_buffer_offset != UINT32_MAX &&
					cse->alpha_texture_buffer_offset + 4 <= cse->uniform_total_size) {
				uint32_t alpha_idx = 0;
				memcpy(&alpha_idx, ubo_data.ptr() + cse->alpha_texture_buffer_offset, 4);
				mat.albedo_texture.index = alpha_idx;
			}

			// Try the suballoc pool first. Common materials (UBO <= slot size)
			// just buffer_update an existing slot - O(1), no driver allocation,
			// no per-frame storage_buffer_create cost.
			bool used_pool = false;
			if (cse->uniform_total_size <= MAT_UBO_POOL_SLOT_SIZE) {
				if (mat_data->uniform_pool_slot == UINT32_MAX) {
					mat_data->uniform_pool_slot = mat_ubo_pool_allocate();
				}
				if (mat_data->uniform_pool_slot != UINT32_MAX) {
					// Transitioning from a dedicated buffer back into the pool.
					_mat_free_dedicated_buffer(mat_data);
					mat_ubo_pool_update(mat_data->uniform_pool_slot, ubo_data.ptr(), cse->uniform_total_size);
					mat.uniform_address = mat_ubo_pool_get_address(mat_data->uniform_pool_slot);
					used_pool = true;
				}
			}

			if (!used_pool) {
				// Oversized or pool exhausted: dedicated per-material buffer.
				// This is the slow path: a buffer per material, and one for each
				// frame in flight when it changes every frame. Warn once so it's visible in the log; the fix is
				// either to shrink the material's uniform footprint below
				// MAT_UBO_POOL_SLOT_SIZE or to grow the pool slot/capacity.
				const char *reason = (cse->uniform_total_size > MAT_UBO_POOL_SLOT_SIZE)
						? "uniform size exceeds slot"
						: "pool exhausted";
				WARN_PRINT_ONCE(vformat(
						"RT Material UBO falling back to dedicated buffer (%s): "
						"sbt_offset=%d, uniform_total_size=%d, slot_size=%d.",
						String(reason), mat_data->rt_sbt_offset,
						cse->uniform_total_size, MAT_UBO_POOL_SLOT_SIZE));

				if (mat_data->uniform_pool_slot != UINT32_MAX) {
					mat_ubo_pool_release(mat_data->uniform_pool_slot);
					mat_data->uniform_pool_slot = UINT32_MAX;
				}
				if (mat_data->uniform_buffer_size != cse->uniform_total_size) {
					_mat_free_dedicated_buffer(mat_data);
				}
				RD *rd = RD::get_singleton();
				const uint64_t frame = rd->get_frames_drawn();
				LocalVector<RTMaterialData::SpareUniformBuffer> &spares = mat_data->spare_uniform_buffers;
				if (mat_data->uniform_buffer.is_valid()) {
					spares.push_back({ mat_data->uniform_buffer, frame });
					mat_data->uniform_buffer = RID();
				}
				if (!spares.is_empty() && spares[0].frame + rd->get_frame_delay() < frame) {
					mat_data->uniform_buffer = spares[0].buffer;
					spares.remove_at(0);
					rd->buffer_update(mat_data->uniform_buffer, 0, cse->uniform_total_size, ubo_data.ptr());
				} else {
					mat_data->uniform_buffer = rd->storage_buffer_create(cse->uniform_total_size, ubo_data, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
					rd->set_resource_name(mat_data->uniform_buffer, String("RT Material UBO [sbt=") + itos(mat_data->rt_sbt_offset) + "]");
				}
				mat_data->uniform_buffer_size = cse->uniform_total_size;
				mat.uniform_address = RD::get_singleton()->buffer_get_device_address(mat_data->uniform_buffer);
			}
		}
	}

	// A shader that names its colour as BaseMaterial3D does is read above already.
	if (!is_builtin_standard && !is_base_material && albedo_rd.is_null() && albedo_var.get_type() != Variant::COLOR) {
		const SceneShaderForwardClustered::ShaderData *sd = static_cast<const SceneShaderForwardClustered::ShaderData *>(material_storage->material_get_shader_data(p_material_rid));
		if (_rt_shader_opaque_everywhere(sd)) {
			SceneShaderRaytracing *rt_shader = SceneShaderRaytracing::get_singleton();
			const SceneShaderRaytracing::CustomShaderEntry *entry_code =
					rt_shader->get_custom_shader_entry(rt_shader->register_custom_shader(material_storage->material_get_shader_id(p_material_rid), p_material_rid));
			if (entry_code) {
				_rt_infer_stand_in(p_material_rid, *entry_code, bindless_block, mat);
			}
		}
	}

	auto get_float = [&](const StringName &p_param, float p_default) -> float {
		const Variant v = material_storage->material_get_param(p_material_rid, p_param);
		return v.get_type() == Variant::FLOAT ? float(v) : p_default;
	};
	// ORMMaterial3D uses the texture values directly, without the scalar multipliers.
	rt_material_set_surface_params(mat, rt_state.orm ? 1.0f : get_float("roughness", 1.0f),
			rt_state.orm ? 1.0f : get_float("metallic", 0.0f), get_float("specular", 0.5f));
	mat_data->thin_caster = false;
	if (rt_state.backlight) {
		// Raster adds texture_backlight (default black) to the colour.
		mat.backlight_texture.index = get_texture_idx("texture_backlight");
		const Variant backlight = material_storage->material_get_param(p_material_rid, "backlight");
		if (backlight.get_type() == Variant::COLOR) {
			const Color c = backlight;
			rt_material_set_backlight(mat, c.r, c.g, c.b);
			if (c.r > 0.0f || c.g > 0.0f || c.b > 0.0f) {
				mat.flags |= RT_MAT_FLAG_BACKLIT;
				// What rt_shadow_transmittance() passes at most: the textures only dim it, but texture_backlight adds.
				mat_data->thin_caster = mat.backlight_texture.index == 0u &&
						MAX(mat.albedo_color[0] * c.r, MAX(mat.albedo_color[1] * c.g, mat.albedo_color[2] * c.b)) <= RT_THIN_CASTER_MAX;
			}
		}
		if (mat.backlight_texture.index != 0u) {
			mat.flags |= RT_MAT_FLAG_BACKLIT;
		}
	}
	if (rt_state.clearcoat) {
		rt_material_set_clearcoat(mat, get_float("clearcoat", 1.0f), get_float("clearcoat_roughness", 0.5f));
		mat.clearcoat_texture.index = get_texture_idx("texture_clearcoat");
	}
	if (rt_state.subsurface_scattering) {
		mat.subsurface.strength = rt_unorm8(get_float("subsurface_scattering_strength", 0.0f));
		mat.subsurface.skin = rt_state.subsurface_skin;
		mat.subsurface_texture.index = get_texture_idx("texture_subsurface_scattering");
	}
	if (rt_state.wetness) {
		mat.subsurface.wetness = 1;
		mat.subsurface.wetness_porosity = rt_unorm8(get_float("wetness_porosity", 0.5f));
		mat.subsurface.wetness_amount = rt_unorm8(get_float("wetness_amount", 1.0f));
		mat.subsurface.wetness_from_weather = rt_state.wetness_from_weather;
		mat.subsurface_texture.wetness_canopy = rt_state.wetness_canopy;
		mat.subsurface_texture.wetness_moving = rt_state.wetness_moving;
		mat.subsurface_texture.wetness_body = rt_state.wetness_body;
		mat.hair.standing_water = rt_state.wetness_standing_water;
		mat.hair.standing_relief = uint32_t(CLAMP(int(Math::round(get_float("wetness_standing_relief", 8.0f) / 4.0f)) - 1, 0, 7));
	}
	if (rt_state.snow) {
		mat.subsurface.snow = 1;
		mat.subsurface.snow_from_weather = rt_state.snow_from_weather;
		mat.subsurface_texture.snow_on_body = rt_state.snow_on_body;
		mat.hair_crown_z.snow_amount = rt_unorm8(get_float("snow_amount", 1.0f));
		mat.hair_crown_z.snow_max_slope = rt_unorm8(get_float("snow_max_slope", 60.0f) / 90.0f);
	}
	// Cut round the player as its raster shader is (BaseMaterial3D camera_cutout, or a custom camera_cutout_discard()).
	mat.subsurface_texture.camera_cutout = material_storage->material_uses_camera_cutout(p_material_rid);
	if (rt_state.ground_deform_patch) {
		mat.subsurface.ground_deform = 1;
	}
	if (rt_state.ground_deform_terrain) {
		mat.subsurface.ground_terrain = 1;
	}
	if (rt_state.mud) {
		mat.subsurface.mud = 1;
	}
	mat.subsurface_texture.ground_clod = rt_state.ground_mud_clod;
	mat.subsurface_texture.glaze = rt_state.glaze;
	// Also weights unshaded albedo, so it is read with the emission feature disabled.
	mat.emission_indirect_transmission.emission_indirect = Math::make_half_float(get_float("emission_indirect_energy", 1.0f));
	if (rt_state.transmission) {
		mat.emission_indirect_transmission.transmission = rt_unorm8(get_float("transmission", 1.0f));
		if (mat.emission_indirect_transmission.transmission != 0u) {
			mat.flags |= RT_MAT_FLAG_TRANSMISSIVE;
			mat.transmission_texture.index = get_texture_idx("texture_transmission");
			if (rt_state.transmission_volume) {
				// The surface bounds a medium (glTF KHR_materials_volume and KHR_materials_ior).
				const Variant attenuation = material_storage->material_get_param(p_material_rid, "transmission_attenuation_color");
				const Color c = attenuation.get_type() == Variant::COLOR ? Color(attenuation).srgb_to_linear() : Color(1, 1, 1);
				const float color[3] = { c.r, c.g, c.b };
				mat.flags |= RT_MAT_FLAG_VOLUME;
				rt_material_set_medium(mat, get_float("transmission_ior", 1.5f), color, get_float("transmission_attenuation_distance", 0.0f));
				const Variant scatter = material_storage->material_get_param(p_material_rid, "transmission_scatter_color");
				const Color sc = scatter.get_type() == Variant::COLOR ? Color(scatter).srgb_to_linear() : Color(1, 1, 1);
				const float scatter_color[3] = { sc.r, sc.g, sc.b };
				rt_material_set_scatter(mat, scatter_color, get_float("transmission_scatter_strength", 0.0f), get_float("transmission_scatter_anisotropy", 0.0f));
			}
		}
	} else if (rt_state.refraction) {
		// Refraction lets through 1 - alpha, as raster's ref_amount; the shader reads the alpha.
		mat.emission_indirect_transmission.transmission = 255u;
		mat.flags |= RT_MAT_FLAG_TRANSMISSION_FROM_ALPHA | RT_MAT_FLAG_TRANSMISSIVE;
	}
	if (rt_state.hair) {
		// Fibre scattering where the hair mask is set (Chiang et al. 2016, raytracing_hair_inc.glsl).
		mat.flags |= RT_MAT_FLAG_HAIR;
		const Variant crown = material_storage->material_get_param(p_material_rid, "hair_crown");
		rt_material_set_hair(mat, get_float("hair_roughness", 0.3f), get_float("hair_radial_roughness", 0.3f), get_float("hair_cuticle_tilt", 2.0f),
				rt_state.hair_direction, rt_state.hair_melanin, get_float("hair_melanin", 0.5f), get_float("hair_melanin_redness", 0.0f),
				rt_state.hair_cards || rt_state.hair_direction == 3u, // BaseMaterial3D::HAIR_DIRECTION_STRANDS.
				crown.get_type() == Variant::VECTOR3 ? Vector3(crown) : Vector3(0, 1.7, 0));
		set_texture(mat.hair_mask_texture, get_texture_idx("texture_hair_mask"), get_mask_channel("hair_mask_texture_channel"));
	}

	// Addressing stored in fp16 slots, packed once below.
	float uv1_blend_sharpness = 1.0f;
	float uv2_blend_sharpness = 1.0f;
	Vector3 uv2_scale(1, 1, 1);
	Vector3 uv2_offset;

	if (emission_enabled) {
		Variant emission_var = material_storage->material_get_param(p_material_rid, "emission");
		if (emission_var.get_type() == Variant::COLOR) {
			Color c = ((Color)emission_var).srgb_to_linear();
			mat.emission_color[0] = c.r;
			mat.emission_color[1] = c.g;
			mat.emission_color[2] = c.b;
		}

		Variant emission_energy_var = material_storage->material_get_param(p_material_rid, "emission_energy");
		if (emission_energy_var.get_type() == Variant::FLOAT) {
			mat.emission_strength = emission_energy_var;
		}

		mat.flags |= rt_material_emission_flags(rt_state.emission_add, rt_state.emission_on_uv2, rt_state.uv2_triplanar, rt_state.uv2_world_triplanar);

		if ((mat.flags & RT_MAT_FLAG_EMISSION_UV2) && (rt_state.uv2_triplanar || rt_state.uv2_vertex_transform)) {
			Variant uv2_scale_var = material_storage->material_get_param(p_material_rid, "uv2_scale");
			Variant uv2_offset_var = material_storage->material_get_param(p_material_rid, "uv2_offset");
			if (uv2_scale_var.get_type() == Variant::VECTOR3 && uv2_offset_var.get_type() == Variant::VECTOR3) {
				uv2_scale = uv2_scale_var;
				uv2_offset = uv2_offset_var;
			}
			Variant uv2_sharpness_var = material_storage->material_get_param(p_material_rid, "uv2_blend_sharpness");
			if (uv2_sharpness_var.get_type() == Variant::FLOAT) {
				uv2_blend_sharpness = uv2_sharpness_var;
			}
		}
	}

	// UV1 scale and offset (vec3 in Godot; Z is only used by triplanar mapping).
	Variant uv1_scale_var = material_storage->material_get_param(p_material_rid, "uv1_scale");
	if (uv1_scale_var.get_type() == Variant::VECTOR3) {
		Vector3 s = uv1_scale_var;
		mat.uv1_scale[0] = s.x;
		mat.uv1_scale[1] = s.y;
		mat.uv1_scale[2] = s.z;
	}

	Variant uv1_offset_var = material_storage->material_get_param(p_material_rid, "uv1_offset");
	if (uv1_offset_var.get_type() == Variant::VECTOR3) {
		Vector3 o = uv1_offset_var;
		mat.uv1_offset[0] = o.x;
		mat.uv1_offset[1] = o.y;
		mat.uv1_offset[2] = o.z;
	}

	if (rt_state.uv1_triplanar) {
		mat.flags |= RT_MAT_FLAG_TRIPLANAR;
		if (rt_state.uv1_world_triplanar) {
			mat.flags |= RT_MAT_FLAG_TRIPLANAR_WORLD;
		}

		Variant sharpness_var = material_storage->material_get_param(p_material_rid, "uv1_blend_sharpness");
		if (sharpness_var.get_type() == Variant::FLOAT) {
			uv1_blend_sharpness = sharpness_var;
		}
	}
	rt_material_set_packed_uv(mat, uv1_blend_sharpness, uv2_scale, uv2_offset, uv2_blend_sharpness);

	if (rt_state.proximity_fade) {
		Variant prox_dist_var = material_storage->material_get_param(p_material_rid, "proximity_fade_distance");
		if (prox_dist_var.get_type() == Variant::FLOAT) {
			mat.flags |= RT_MAT_FLAG_PROXIMITY_FADE;
			mat.proximity_fade_clearcoat.proximity_fade_distance = Math::make_half_float(float(prox_dist_var));
		}
	}
	if (rt_state.distance_fade_mode != 0) {
		Variant dist_min_var = material_storage->material_get_param(p_material_rid, "distance_fade_min");
		Variant dist_max_var = material_storage->material_get_param(p_material_rid, "distance_fade_max");
		if (dist_min_var.get_type() == Variant::FLOAT && dist_max_var.get_type() == Variant::FLOAT) {
			// Dither modes are approximated as smooth alpha fade in RT.
			mat.flags |= RT_MAT_FLAG_DISTANCE_FADE;
			mat.distance_fade.min_distance = Math::make_half_float(float(dist_min_var));
			mat.distance_fade.max_distance = Math::make_half_float(float(dist_max_var));
		}
	}

	// Texture filter: compiled into BaseMaterial3D's generated code as sampler hints, so it
	// reaches the path tracer through the packed state (BaseMaterial3D::TextureFilter).
	if (is_base_material) {
		const uint32_t filter_mode = rt_state.texture_filter;
		// 0 = NEAREST, 2 = NEAREST_WITH_MIPMAPS, 4 = NEAREST_WITH_MIPMAPS_ANISOTROPIC.
		if (filter_mode == 0 || filter_mode == 2 || filter_mode == 4) {
			mat.flags |= RT_MAT_FLAG_POINT_FILTER;
		}
		// 4 and 5 (LINEAR_WITH_MIPMAPS_ANISOTROPIC): raster only filters anisotropically when
		// the material asks for it, so PT must not either.
		if (filter_mode == 4 || filter_mode == 5) {
			mat.flags |= RT_MAT_FLAG_ANISOTROPIC;
		}
	}

	// Update cache entry
	entry->cached_counter = p_material_invalidation_counter;
	entry->cached_rid_version = mat_version;
	entry->slot_checked_frame = current_frame;
	_touch_material_entry(*entry, mat_idx, current_frame);
	material_table.set(mat_data->table_index, mat);

	return mat_data;
}

// ---------------------------------------------------------------------------
// Acceleration structure building
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Persistent instance slots (render_raytracing_persistent.h)
// ---------------------------------------------------------------------------

bool RenderRaytracing::_persistent_wanted(const RenderDataRD *p_render_data) const {
	if (!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/persistent_instances")) {
		return false;
	}
#ifdef RT_VALIDATION_ENABLED
	// Strict validation checks the per-frame arrays as one view.
	if (rt_validation().strict) {
		return false;
	}
#endif
	// The dynamic geometry view annotates instances by their order in the per-frame arrays.
	return !(p_render_data->environment.is_valid() &&
			RendererEnvironmentStorage::get_singleton()->environment_get_pathtracing_debug_mode(p_render_data->environment) == SceneShaderRaytracing::RT_DEBUG_DYNAMIC_GEOMETRY);
}

void RenderRaytracing::_persistent_free(RTViewportState *p_state) {
	if (p_state->persistent) {
		memdelete(p_state->persistent);
		p_state->persistent = nullptr;
	}
}

void RenderRaytracing::_persistent_blas_freed(RID p_blas) {
	for (KeyValue<RTViewportStateKey, RTViewportState *> &kv : viewport_states) {
		RTPersistentInstances *persistent = kv.value->persistent;
		if (persistent && persistent->blas_refs.has(p_blas)) {
			persistent->lost_blas.push_back(p_blas);
		}
	}
}

bool RenderRaytracing::_persistent_blas_referenced(RID p_blas) const {
	for (const KeyValue<RTViewportStateKey, RTViewportState *> &kv : viewport_states) {
		if (kv.value->persistent && kv.value->persistent->blas_refs.has(p_blas)) {
			return true;
		}
	}
	return false;
}

// Disables the persistent entries whose BLAS was freed under them (a safety net: the caches keep referenced BLASes),
// and has their slots written again.
static void _rt_persistent_drop_lost(RTPersistentInstances &r_persistent) {
	if (r_persistent.lost_blas.is_empty()) {
		return;
	}
	HashSet<RID> lost;
	for (const RID &blas : r_persistent.lost_blas) {
		lost.insert(blas);
	}
	r_persistent.lost_blas.clear();
	// A plant traced as one goes back to its parts' entries first: theirs may be the lost one.
	for (uint32_t i = 0; i < r_persistent.plants.size(); i++) {
		const RTPersistentInstances::MergedPlant &plant = r_persistent.plants[i];
		bool holds = plant.parts.is_empty() || !lost.has(r_persistent.tlas[plant.tlas].blas);
		for (uint32_t k = 0; holds && k < plant.parts.size(); k++) {
			holds = !lost.has(r_persistent.tlas[r_persistent.parts[plant.parts[k]].tlas].blas);
		}
		if (!holds) {
			r_persistent.undo_plant(i);
		}
	}
	const auto drop = [&](LocalVector<RD::AccelerationStructureInstance> &r_entries, const LocalVector<uint32_t> &p_owners, uint32_t p_end, bool p_transparent) {
		for (uint32_t i = 0; i < p_end; i++) {
			RD::AccelerationStructureInstance &entry = r_entries[i];
			if (entry.mask != 0 && lost.has(entry.blas)) {
				r_persistent.disable_entry(entry, p_transparent);
				r_persistent.flags[p_owners[i]] |= RTPersistentInstances::SLOT_REWRITE;
			}
		}
	};
	drop(r_persistent.tlas, r_persistent.tlas_owner, r_persistent.tlas_end, false);
	drop(r_persistent.transparent, r_persistent.transparent_owner, r_persistent.transparent_end, true);
	// A kept GPU record job holding a freed BLAS: its slot is written again (its jobs go with disable_slot()).
	for (uint32_t j = 0; j < r_persistent.jobs_end; j++) {
		if (!r_persistent.job_live[j]) {
			continue;
		}
		for (uint32_t l = 0; l < RTPersistentInstances::JOB_LEVELS; l++) {
			const RID blas = r_persistent.job_blas[uint64_t(j) * RTPersistentInstances::JOB_LEVELS + l];
			if (blas.is_valid() && lost.has(blas)) {
				const uint32_t owner = r_persistent.job_owner[j];
				r_persistent.disable_slot(owner);
				r_persistent.flags[owner] |= RTPersistentInstances::SLOT_REWRITE;
				break;
			}
		}
	}
}

// Starts the frame's use of the slots: what every slot depends on, the shadow-caster groups, and the materials that
// changed since the last frame. RenderRaytracing::_open_plan_arena then checks each instance.
void RenderRaytracing::_persistent_open(RTViewportState *p_state, const RenderDataRD *p_render_data, const RTPlanContext &p_ctx) {
	if (!_persistent_wanted(p_render_data)) {
		_persistent_free(p_state);
		return;
	}
	if (!p_state->persistent) {
		p_state->persistent = memnew(RTPersistentInstances);
	}
	RTPersistentInstances &p = *p_state->persistent;
	p.active = true;
	p.build++;
	p.stamped = 0;
	p.moved = 0;
	p.written_instances = 0;
	p.written_primitives = 0;
	_update_trace_origin(p_state, p_render_data);

	p.mesh_now = { uint32_t(p_ctx.versions.mesh_version), mesh_change };
	if (p.ready_version != p_ctx.versions.ready_version || p.ready_flags != p_ctx.rt_flags) {
		LocalVector<uint8_t> ready;
		p_ctx.rt_shader->get_ready_hit_groups(p_ctx.rt_flags, ready);
		for (uint32_t i = 0; i < p.ready_groups.size(); i++) {
			if (p.ready_groups[i] && (i >= ready.size() || !ready[i])) {
				p.ready_losses++;
				break;
			}
		}
		p.ready_groups = ready;
		p.ready_version = p_ctx.versions.ready_version;
		p.ready_flags = p_ctx.rt_flags;
	}

	// Inputs of every slot's entries; any change writes every slot again.
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	const bool lod = scene_data && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod") && scene_data->screen_mesh_lod_threshold > 0.0f;
	const uint64_t inputs[RTPersistentInstances::RESET_KEY_INPUTS] = {
		p_ctx.rt_flags,
		// A slot holds only surfaces whose hit group is ready, and hit groups keep their place as more land: every slot is
		// written again only when a material changed hit group, or one that was ready no longer is.
		(p.ready_losses << 32) + material_slot_version,
		p_ctx.versions.capture_mode_version,
		p_ctx.camera_visible_layers,
		uint64_t(lod) | (uint64_t(RenderForwardClustered::get_singleton()->is_front_facing_preserved_when_mirrored()) << 1),
		// All cages went, or were switched. One cage or micromap, as an edited mesh: slot_mesh_holds().
		mesh_change_epoch,
		// The tiny lane takes a shadow-caster group bit: switching it regroups every slot's mask.
		uint64_t(p_state->shadow_groups.tiny_enabled),
		// The merge cap (read every frame) decides which MultiMeshes expand into per-record entries kept in slots.
		uint64_t(GLOBAL_GET_CACHED(int64_t, "rendering/pathtracing/multimesh_merged_blas_max_triangles")),
		// So does the GPU record pass (rendering/pathtracing/gpu_tlas_records), which takes the still copies out of the
		// slots: a flip starts every slot clean instead of leaving theirs behind.
		uint64_t(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/gpu_tlas_records")),
	};
	uint64_t key = 0;
	for (uint32_t i = 0; i < RTPersistentInstances::RESET_KEY_INPUTS; i++) {
		key = hash_murmur3_one_64(inputs[i], key);
		if (p.reset_inputs[i] != inputs[i]) {
			p.reset_inputs[i] = inputs[i];
			p.reset_causes[i]++;
		}
	}
	// Expanded records' own levels: kept while the camera stays inside each slot's lod_keep sphere, made with these.
	if (lod) {
		key = hash_murmur3_one_64(uint64_t(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_per_record")), key);
		key = hash_murmur3_one_64(hash_murmur3_one_float(scene_data->screen_mesh_lod_threshold), key);
		key = hash_murmur3_one_64(hash_murmur3_one_float(scene_data->lod_distance_multiplier), key);
		key = hash_murmur3_one_64(uint64_t(scene_data->cam_orthogonal), key);
		// The stand-ins mesh parts under MultiMesh records switch to (RTTlasBuilder::_push_part_levels()).
		key = hash_murmur3_one_64(uint64_t(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_ray_planes")) |
						(uint64_t(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_ray_cards")) << 1) |
						(uint64_t(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_plane_aggregates")) << 2),
				key);
	}
	// So are the cached cluster LOD levels of mesh instances (RTTlasBuilder::_surface_lod).
	if (scene_data && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cluster_lod") && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cluster_lod_static")) {
		key = hash_murmur3_one_64(hash_murmur3_one_float(GLOBAL_GET_CACHED(float, "rendering/pathtracing/cluster_lod_pixel_error")), key);
		key = hash_murmur3_one_64(hash_murmur3_one_float(_streamed_level_error_scale()), key);
		key = hash_murmur3_one_64(hash_murmur3_one_float(scene_data->cam_projection.columns[1][1]), key);
		key = hash_murmur3_one_64(p_render_data->render_buffers.is_valid() ? uint64_t(p_render_data->render_buffers->get_target_size().y) : 0, key);
		key = hash_murmur3_one_64((uint64_t(scene_data->cam_orthogonal) << 1) | uint64_t(clusters.is_active()), key);
	} else {
		key = hash_murmur3_one_64(0, key);
	}
	p.camera = scene_data ? Vector3(scene_data->main_cam_transform.origin) : Vector3();
	bool reset = key != p.global_key;
	p.reset_causes[RTPersistentInstances::RESET_ANY_KEY] += reset;
	p.global_key = key;

	// Shadow-caster groups: kept while the lights' caster masks stay the same set, so kept slots keep their masks.
	LocalVector<uint32_t> caster_masks;
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	const PagedArray<RID> *light_lists[] = { p_render_data->lights, p_render_data->rt_lights };
	for (const PagedArray<RID> *lights : light_lists) {
		if (!lights) {
			continue;
		}
		for (uint32_t li = 0; li < (uint32_t)lights->size(); li++) {
			const uint32_t mask = light_storage->light_get_shadow_caster_mask(light_storage->light_instance_get_base_light((*lights)[li]));
			if (caster_masks.find(mask) == -1) {
				caster_masks.push_back(mask);
			}
		}
	}
	caster_masks.sort();
	bool same_masks = caster_masks.size() == p.caster_masks.size();
	for (uint32_t i = 0; same_masks && i < caster_masks.size(); i++) {
		same_masks = caster_masks[i] == p.caster_masks[i];
	}
	if (!same_masks) {
		p.caster_masks = caster_masks;
		reset = true;
		p.reset_causes[RTPersistentInstances::RESET_CASTER_MASKS]++;
	}

	// Ranges given up add up; past a quarter of the persistent entries, everything is written again, compactly.
	const uint32_t live = p.tlas_end + p.transparent_end + p.rows_end + p.jobs_end + p.cage_jobs_end + p.merged_end + p.parts_end;
	if (p.garbage > 4096 && p.garbage * 4 > live) {
		reset = true;
		p.reset_causes[RTPersistentInstances::RESET_COMPACT]++;
	}

	// A new trace origin moves every kept entry by the difference; the TLASes get them all again (a partitioned one
	// moves only its partitions' translations, its records being relative to each partition).
	if (!reset && p.origin != trace_origin) {
		const Vector3 delta = p.origin - trace_origin;
		for (uint32_t i = 0; i < MIN(p.tlas_end, uint32_t(p.tlas.size())); i++) {
			p.tlas[i].transform.origin += delta;
		}
		for (uint32_t i = 0; i < MIN(p.transparent_end, uint32_t(p.transparent.size())); i++) {
			p.transparent[i].transform.origin += delta;
		}
		// Kept GPU record jobs hold their node transform in trace space, as floats: their slots are written again from
		// the instance, so the jobs match what a fresh frame writes exactly.
		for (uint32_t j = 0; j < p.jobs_end; j++) {
			if (p.job_live[j]) {
				p.free_slot(p.job_owner[j]);
			}
		}
		for (uint32_t j = 0; j < p.cage_jobs_end; j++) {
			if (p.cage_infos[j].live) {
				p.free_slot(p.cage_infos[j].owner);
			}
		}
		p.changed_all = true;
	}
	p.origin = trace_origin;

	_rt_persistent_drop_lost(p);
	if (reset || p_state->shadow_groups.self_shadow_bit == 0) {
		p.reset();
		perf_feature_add(PERF_RT_SLOT_RESETS, 1);
		RTShadowGroupTable &groups = p_state->shadow_groups;
		groups.reset();
		for (uint32_t mask : p.caster_masks) {
			groups.register_caster_mask(mask);
		}
		// Always reserved, so a self-shadowing instance never needs the groups rebuilt.
		groups.reserve_self_shadow_group();
	}

	// Materials changed since the last frame: slots whose rows use one are written again.
	p.any_material_changed = false;
	if (p_ctx.versions.material_version != p.material_version) {
		p.material_version = p_ctx.versions.material_version;
		const uint32_t slot_count = uint32_t(material_chunks.size()) * RT_CACHE_CHUNK_SIZE;
		const uint32_t old_count = p.material_counters.size();
		p.material_counters.resize(slot_count);
		p.material_changed.resize(slot_count);
		for (uint32_t i = old_count; i < slot_count; i++) {
			p.material_counters[i] = 0;
		}
		RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
		for (uint32_t slot = 0; slot < slot_count; slot++) {
			p.material_changed[slot] = 0;
			const RTMaterialCacheEntry *entry = _find_material_cache_entry(slot);
			if (!entry || !entry->ptr) {
				continue;
			}
			const RID material = RID::from_uint64((uint64_t(entry->cached_rid_version) << 32) | slot);
			const uint16_t counter = material_storage->owns_material(material) ? material_storage->material_get_rt_invalidation_counter(material) : uint16_t(~entry->cached_counter);
			if (counter != p.material_counters[slot]) {
				p.material_counters[slot] = counter;
				p.material_changed[slot] = 1;
				p.any_material_changed = true;
			}
		}
		for (uint32_t i = 0; p.any_material_changed && i < p.row_blocks.size(); i++) {
			const uint32_t slot = p.row_blocks[i].key.material_slot;
			if (p.row_blocks[i].live && slot < slot_count && p.material_changed[slot]) {
				p.retire_row_block(i);
			}
		}
	}
}

// ---------------------------------------------------------------------------
// One BLAS a plant (PlantBlas; docs/ideas/plant-one-blas.md)
// ---------------------------------------------------------------------------

// A part's entry as _merge_plant_parts() groups them: a run of one plant, and of one kind of TLAS instance, becomes one.
struct RenderRaytracing::PlantRun {
	uint64_t plant = 0; // Group and owner record.
	uint64_t kind = 0; // The instance's mask and flags.
	uint32_t slot = 0; // Its hit group: one a geometry of the plant's BLAS (SceneShaderRaytracing::get_sbt_run()).
	bool opaque = false; // Its opacity too.
	RID merged;
	uint32_t index = 0; // In plant_parts, or the slots' parts.

	bool operator<(const PlantRun &p_other) const {
		if (plant != p_other.plant) {
			return plant < p_other.plant;
		}
		if (kind != p_other.kind) {
			return kind < p_other.kind;
		}
		if (slot != p_other.slot) {
			return slot < p_other.slot; // The same hit groups in the same order in every plant, for few runs of them.
		}
		return merged != p_other.merged ? merged < p_other.merged : index < p_other.index;
	}
};

// What a geometry can't have of its own: the ray mask and which sides a ray meets. Its opacity it can.
static uint64_t _rt_plant_run_kind(uint32_t p_flags, uint8_t p_mask) {
	return (uint64_t(p_flags & ~uint32_t(RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT)) << 8) | p_mask;
}

// Lets go of the plants' BLASes that no longer stand for their parts: one baked again or gone, or not used for a while.
void RenderRaytracing::_sweep_plant_blas() {
	static constexpr uint32_t KEEP_FRAMES = 120;
	RD *rd = RD::get_singleton();
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	const bool baked = plant_blas_serial != static_bake_serial;
	plant_blas_serial = static_bake_serial;
	LocalVector<uint64_t> gone;
	for (KeyValue<uint64_t, PlantBlas> &kv : plant_blas) {
		PlantBlas &plant = kv.value;
		// RD frees a BLAS with any buffer or micromap it was built from.
		bool holds = rd->acceleration_structure_is_valid(plant.blas);
		for (uint32_t i = 0; holds && (baked || plant.captured) && i < plant.parts.size(); i++) {
			const RTMergedMMEntry *entry = merged_mm_pool.get_or_null(plant.parts[i]);
			holds = entry && (plant.captured ? entry->blas == plant.part_blas[i] : entry->bake_serial == plant.serials[i]);
		}
		if (holds && frame - plant.last_used_frame > KEEP_FRAMES) {
			holds = _persistent_blas_referenced(plant.blas);
			plant.last_used_frame = frame;
		}
		if (!holds) {
			_persistent_blas_freed(plant.blas);
			if (rd->acceleration_structure_is_valid(plant.blas)) {
				rd->free_rid(plant.blas);
			}
			gone.push_back(kv.key);
		}
	}
	for (const uint64_t key : gone) {
		plant_blas.erase(key);
	}
}

// Frees the plants' BLASes, all or those queued this frame (their build failed).
void RenderRaytracing::_drop_plant_blas(bool p_this_frame_only) {
	RD *rd = RD::get_singleton();
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	LocalVector<uint64_t> gone;
	for (const KeyValue<uint64_t, PlantBlas> &kv : plant_blas) {
		if (p_this_frame_only && kv.value.built_frame != frame) {
			continue;
		}
		_persistent_blas_freed(kv.value.blas);
		if (rd->acceleration_structure_is_valid(kv.value.blas)) {
			rd->free_rid(kv.value.blas);
		}
		gone.push_back(kv.key);
	}
	for (const uint64_t key : gone) {
		plant_blas.erase(key);
	}
}

// The BLAS of the run's parts, queued to build when it is new; null when they can't share one, or not yet (r_waits).
RenderRaytracing::PlantBlas *RenderRaytracing::_plant_blas_for(const PlantRun *p_run, uint32_t p_count, LocalVector<RID> &r_dirty_blas_list, LocalVector<RID> &r_dirty_blas_update_list, bool &r_waits) {
	// Triangles of new plants a frame, one plant at least. A meadow's settle in a few frames; the others trace by part.
	static constexpr uint64_t MAX_TRIANGLES_PER_FRAME = 2000000;
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	const bool captured = uint32_t(p_run[0].plant) == UINT32_MAX;
	LocalVector<RTMergedMMEntry *> entries;
	entries.resize(p_count);
	uint64_t key = 0;
	uint64_t check = 0x9E3779B97F4A7C15ull;
	for (uint32_t i = 0; i < p_count; i++) {
		RTMergedMMEntry *entry = merged_mm_pool.get_or_null(p_run[i].merged);
		if (!entry || !entry->blas_built_once || entry->cluster_instance || !entry->blas.is_valid() || !entry->blas_geometry.geometry.triangles.vertex_buffer.is_valid()) {
			return nullptr;
		}
		entries[i] = entry;
		key = hash_murmur3_one_64(p_run[i].merged.get_id(), uint32_t(key));
		const uint64_t content = captured ? entry->blas.get_id() : entry->bake_serial;
		key = hash_murmur3_one_64(content, uint32_t(key));
		check = hash_djb2_one_64(content, hash_djb2_one_64(p_run[i].merged.get_id(), check));
		key = hash_murmur3_one_32(p_run[i].opaque, uint32_t(key));
		check = hash_djb2_one_64(p_run[i].opaque, check);
	}
	key = (key << 32) | uint32_t(check);
	const auto part_triangles = [&](uint32_t p_part) {
		const RD::AccelerationStructureGeometry::Triangles &t = entries[p_part]->blas_geometry.geometry.triangles;
		return uint64_t(t.index_buffer.is_valid() ? t.index_count : t.vertex_count) / 3;
	};
	// The captured parts' bakes of this frame go to the plant's BLAS instead of their own.
	const auto take_update = [&](uint32_t p_part, bool &r_rebuilds) {
		RTMergedMMEntry *entry = entries[p_part];
		const int64_t refit = r_dirty_blas_update_list.find(entry->blas);
		const int64_t build = r_dirty_blas_list.find(entry->blas);
		if (refit >= 0) {
			r_dirty_blas_update_list.remove_at_unordered(refit);
		}
		if (build >= 0) {
			r_dirty_blas_list.remove_at_unordered(build);
		}
		r_rebuilds = build >= 0;
		entry->blas_behind = entry->blas_behind || refit >= 0 || build >= 0;
	};
	if (PlantBlas *found = plant_blas.getptr(key)) {
		bool same = found->parts.size() == p_count && found->captured == captured;
		for (uint32_t i = 0; same && i < p_count; i++) {
			same = found->parts[i] == p_run[i].merged && found->opaque[i] == p_run[i].opaque && (captured ? found->part_blas[i] == entries[i]->blas : found->serials[i] == entries[i]->bake_serial);
		}
		if (!same) {
			return nullptr; // Two plants under one key.
		}
		found->last_used_frame = frame;
		bool changed = false;
		for (uint32_t i = 0; captured && i < p_count; i++) {
			if (found->serials[i] == entries[i]->bake_serial) {
				continue;
			}
			bool rebuilds = false;
			take_update(i, rebuilds);
			found->serials[i] = entries[i]->bake_serial;
			found->rebuild_triangles += rebuilds ? part_triangles(i) : 0;
			changed = true;
		}
		if (changed) {
			// The scheduler asks for a rebuild part by part, as each one's refits loosened its boxes.
			if (found->rebuild_triangles * 3 > found->triangles) {
				r_dirty_blas_list.push_back(found->blas);
				found->rebuild_triangles = 0;
				plant_blas_stats[3] += found->triangles;
			} else {
				r_dirty_blas_update_list.push_back(found->blas);
				plant_blas_stats[5] += found->triangles;
			}
		}
		return found;
	}

	uint64_t triangles = 0;
	bool parts_build = true;
	LocalVector<RD::AccelerationStructureGeometry> geometries;
	geometries.resize(p_count);
	for (uint32_t i = 0; i < p_count; i++) {
		geometries[i] = entries[i]->blas_geometry;
		if (p_run[i].opaque) {
			geometries[i].flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT);
			geometries[i].geometry.triangles.micromap = RID(); // It would decide over the flag, as it can't over the instance's.
		}
		triangles += part_triangles(i);
		// New parts are built this frame either way, in the plant's BLAS instead of theirs.
		parts_build = parts_build && captured && r_dirty_blas_list.find(entries[i]->blas) >= 0;
	}
	if (plant_blas_frame != frame) {
		plant_blas_frame = frame;
		plant_blas_triangles = 0;
	}
	if (!parts_build && plant_blas_triangles > 0 && plant_blas_triangles + triangles > MAX_TRIANGLES_PER_FRAME) {
		r_waits = true;
		return nullptr;
	}
	// Its parts trace without it, so everything that waits to be seen at all goes first.
	if (captured ? build_budget.is_exhausted() : !build_budget.admit(Math::INF, triangles)) {
		r_waits = true;
		return nullptr;
	}
	RD *rd = RD::get_singleton();
	const RID blas = rd->blas_create(geometries, captured ? entries[0]->blas_flags : BitField<RD::AccelerationStructureFlagBits>(RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT));
	_count_new_blas(blas, geometries);
	ERR_FAIL_COND_V(!blas.is_valid(), nullptr);
	rd->set_resource_name(blas, "RT plant BLAS");
	r_dirty_blas_list.push_back(blas);
	plant_blas_triangles += parts_build ? 0 : triangles;
	plant_blas_stats[3] += triangles;
	PlantBlas &plant = plant_blas.insert(key, PlantBlas())->value;
	plant.blas = blas;
	plant.last_used_frame = plant.built_frame = frame;
	plant.captured = captured;
	plant.triangles = triangles;
	plant.parts.resize(p_count);
	plant.opaque.resize(p_count);
	plant.serials.resize(p_count);
	plant.part_blas.resize(p_count);
	for (uint32_t i = 0; i < p_count; i++) {
		plant.parts[i] = p_run[i].merged;
		plant.opaque[i] = p_run[i].opaque;
		plant.serials[i] = entries[i]->bake_serial;
		plant.part_blas[i] = entries[i]->blas;
		bool rebuilds = false;
		if (captured) {
			take_update(i, rebuilds);
		}
	}
	return &plant;
}

// Enters each plant's parts as one BLAS: the parts written this frame, then those the slots keep, of the plants that
// changed. A part's own entry leaves the build (mask 0) and its row is copied after the plant's others.
void RenderRaytracing::_merge_plant_parts(RTViewportState *p_state, LocalVector<RID> &r_dirty_blas_list, LocalVector<RID> &r_dirty_blas_update_list) {
	plant_instances_saved = 0;
	RTPersistentInstances *persistent = p_state->persistent && p_state->persistent->active ? p_state->persistent : nullptr;
	// A captured part traced by its own BLAS again, whose last bakes went to its plant's: built from the last one. Not a
	// refit: it may never have been built.
	const auto catch_up = [&]() {
		for (const PlantPart &part : plant_parts) {
			RTMergedMMEntry *entry = part.record == UINT32_MAX && tlas_instances.masks[part.tlas] != 0 ? merged_mm_pool.get_or_null(part.merged) : nullptr;
			if (!entry || !entry->blas_behind) {
				continue;
			}
			const int64_t refit = r_dirty_blas_update_list.find(entry->blas);
			if (refit >= 0) {
				r_dirty_blas_update_list.remove_at_unordered(refit);
			}
			if (r_dirty_blas_list.find(entry->blas) < 0) {
				r_dirty_blas_list.push_back(entry->blas);
			}
			entry->blas_behind = false;
		}
	};
	if (!GLOBAL_GET_CACHED(bool, "rendering/pathtracing/merge_plant_parts")) {
		catch_up();
		if (persistent) {
			for (uint32_t i = 0; i < persistent->plants.size(); i++) {
				persistent->undo_plant(i);
			}
		}
		if (!plant_blas.is_empty()) {
			_drop_plant_blas(false);
		}
		return;
	}

	SceneShaderRaytracing *shader = SceneShaderRaytracing::get_singleton();
	LocalVector<uint32_t> run_slots;
	// The plant's slot, and whether all its parts are opaque; UINT32_MAX when the hit group table is full.
	const auto run_slot = [&](const PlantRun *p_run, uint32_t p_count, bool &r_opaque) {
		run_slots.resize(p_count);
		r_opaque = true;
		for (uint32_t i = 0; i < p_count; i++) {
			run_slots[i] = p_run[i].slot;
			r_opaque = r_opaque && p_run[i].opaque;
		}
		return shader->get_sbt_run(run_slots);
	};
	LocalVector<PlantRun> runs;
	const auto each_run = [&](auto &&p_merge) {
		runs.sort();
		for (uint32_t begin = 0, end = 0; begin < runs.size(); begin = end) {
			end = begin + 1;
			while (end < runs.size() && runs[end].plant == runs[begin].plant && runs[end].kind == runs[begin].kind) {
				end++;
			}
			if (end - begin > 1) {
				p_merge(&runs[begin], end - begin);
			}
		}
	};
	const auto grow = [](RTInstanceBounds &r_bounds, const RTInstanceBounds &p_other) {
		if (!(r_bounds.radius > 0.0f) || !(p_other.radius > 0.0f)) {
			r_bounds.radius = 0.0f; // Not known: never tiny.
			return;
		}
		r_bounds.radius = MAX(r_bounds.radius, float(r_bounds.center.distance_to(p_other.center)) + p_other.radius);
	};

	for (uint32_t i = 0; i < plant_parts.size(); i++) {
		const PlantPart &part = plant_parts[i];
		if (part.alone) {
			continue;
		}
		PlantRun run;
		run.plant = (uint64_t(part.group) << 32) | part.record;
		run.kind = _rt_plant_run_kind(tlas_instances.flags[part.tlas], tlas_instances.masks[part.tlas]);
		run.slot = tlas_instances.sbt_offsets[part.tlas];
		run.opaque = (tlas_instances.flags[part.tlas] & RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT) != 0;
		run.merged = part.merged;
		run.index = i;
		runs.push_back(run);
	}
	each_run([&](const PlantRun *p_run, uint32_t p_count) {
		const uint32_t first = plant_parts[p_run[0].index].tlas;
		const Transform3D transform = tlas_instances.transforms[first];
		RTInstanceBounds bounds = tlas_instances.bounds[first];
		for (uint32_t i = 1; i < p_count; i++) {
			const uint32_t entry = plant_parts[p_run[i].index].tlas;
			if (tlas_instances.transforms[entry] != transform) {
				return;
			}
			grow(bounds, tlas_instances.bounds[entry]);
		}
		bool waits = false;
		bool opaque = false;
		const uint32_t slot = run_slot(p_run, p_count, opaque);
		const PlantBlas *plant = slot == UINT32_MAX ? nullptr : _plant_blas_for(p_run, p_count, r_dirty_blas_list, r_dirty_blas_update_list, waits);
		if (!plant) {
			plant_blas_stats[2] += p_count;
			return;
		}
		tlas_instances.push_copy(tlas_instances, first, tlas_instances.masks[first]);
		const uint32_t entry = tlas_instances.blass.size() - 1;
		tlas_instances.blass[entry] = plant->blas;
		tlas_instances.sbt_offsets[entry] = slot;
		if (!opaque) {
			tlas_instances.flags[entry] &= ~uint32_t(RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT);
		}
		tlas_instances.custom_indices[entry] = geometry_data.size();
		tlas_instances.bounds[entry] = bounds;
		for (uint32_t i = 0; i < p_count; i++) {
			const PlantPart &part = plant_parts[p_run[i].index];
			tlas_instances.masks[part.tlas] = 0; // RenderingDevice leaves it out of the build.
			const RT_GeometryData row = geometry_data[part.row];
			const int32_t motion = motion_indices[part.row];
			geometry_data.push_back(row);
			motion_indices.push_back(motion);
			if (part.row < geometry_material_slots.size()) {
				const uint32_t material_slot = geometry_material_slots[part.row];
				geometry_material_slots.push_back(material_slot);
			}
			RT_VALIDATE(const RTGeometrySources sources = geometry_sources[part.row]; geometry_sources.push_back(sources));
			if (part.coverage_records) {
				coverage_register(geometry_data.size() - 1, part.coverage_owner, part.coverage_records->captured.ptr(), part.coverage_records->captured.size(), part.coverage_divisor);
			} else if (part.coverage_owner != 0) {
				coverage_register(geometry_data.size() - 1, part.coverage_owner, &part.record, 1, UINT32_MAX);
			}
		}
		plant_blas_stats[0]++;
		plant_blas_stats[1] += p_count;
		plant_blas_stats[4] += plant->captured ? 1 : 0;
		plant_instances_saved += p_count - 1;
	});

	catch_up();

	if (!persistent) {
		return;
	}
	RTPersistentInstances &p = *persistent;
	if (!p.plant_groups.is_empty()) {
		runs.clear();
		for (uint32_t i = 0; i < p.parts_end; i++) {
			const RTPersistentInstances::PartEntry &part = p.parts[i];
			if (part.merge == UINT32_MAX || part.group == 0 || part.plant != UINT32_MAX || !p.plant_groups.has(part.group)) {
				continue;
			}
			const RD::AccelerationStructureInstance &entry = p.tlas[part.tlas];
			const uint32_t owner = p.tlas_owner[part.tlas];
			// A moving part is written again next frame, and a light keeps the row its candidate names.
			if (entry.mask == 0 || p.motion[part.row] >= 0 || p.slots[owner].emissive) {
				continue;
			}
			PlantRun run;
			run.plant = (uint64_t(part.group) << 32) | part.record;
			run.kind = _rt_plant_run_kind(uint32_t(entry.flags), entry.mask);
			run.slot = SceneShaderRaytracing::rt_sbt_slot(uint32_t(uint64_t(entry.hit_sbt_range) & 0xFFFFFFFFu));
			run.opaque = uint32_t(entry.flags) & RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT;
			run.merged = p.part_merges[part.merge].merged;
			run.index = i;
			runs.push_back(run);
		}
		p.plant_groups.clear();
		LocalVector<uint32_t> members;
		each_run([&](const PlantRun *p_run, uint32_t p_count) {
			const uint32_t first = p.parts[p_run[0].index].tlas;
			RTInstanceBounds bounds = p.tlas_bounds[first];
			for (uint32_t i = 1; i < p_count; i++) {
				const uint32_t entry = p.parts[p_run[i].index].tlas;
				if (p.tlas[entry].transform != p.tlas[first].transform) {
					return;
				}
				grow(bounds, p.tlas_bounds[entry]);
			}
			bool waits = false;
			bool opaque = false;
			const uint32_t slot = run_slot(p_run, p_count, opaque);
			const PlantBlas *plant = slot == UINT32_MAX ? nullptr : _plant_blas_for(p_run, p_count, r_dirty_blas_list, r_dirty_blas_update_list, waits);
			if (!plant) {
				if (waits) {
					p.plant_groups.insert(p.parts[p_run[0].index].group);
				}
				return;
			}
			members.resize(p_count);
			for (uint32_t i = 0; i < p_count; i++) {
				members[i] = p_run[i].index;
			}
			const uint32_t index = p.add_plant(members);
			const RTPersistentInstances::MergedPlant &merged = p.plants[index];
			RD::AccelerationStructureInstance entry = p.tlas[first];
			entry.mask = p.tlas[first].mask;
			entry.blas = plant->blas;
			entry.hit_sbt_range = RD::HitShaderBindingTableRange((1ULL << 32) | uint64_t(SceneShaderRaytracing::rt_sbt_record(slot)));
			if (!opaque) {
				entry.flags.clear_flag(RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT);
			}
			entry.id = merged.row;
			p.tlas[merged.tlas] = entry;
			p.tlas_owner[merged.tlas] = p.tlas_owner[first];
			p.tlas_bounds[merged.tlas] = bounds;
			p.changed_tlas.push_back(merged.tlas);
			p.ref_blas(plant->blas);
			const uint32_t mirrors = p.row_mirrors.size();
			if (mirrors < p.rows_end) {
				p.row_mirrors.resize(p.rows_end);
				for (uint32_t i = mirrors; i < p.rows_end; i++) {
					p.row_mirrors[i] = UINT32_MAX;
				}
			}
			for (uint32_t i = 0; i < p_count; i++) {
				RTPersistentInstances::PartEntry &part = p.parts[members[i]];
				part.plant = index;
				part.mask = p.tlas[part.tlas].mask;
				p.row_mirrors[part.row] = merged.row + i;
				p.dirty_rows.push_back(part.row); // Copied by mirror_rows().
			}
			for (uint32_t i = 0; i < p_count; i++) {
				const uint32_t part_tlas = p.parts[members[i]].tlas;
				p.tlas[part_tlas].mask = 0;
				p.changed_tlas.push_back(part_tlas);
			}
		});
	}
	for (const RTPersistentInstances::MergedPlant &plant : p.plants) {
		if (!plant.parts.is_empty()) {
			plant_blas_stats[0]++;
			plant_blas_stats[1] += plant.parts.size();
			plant_instances_saved += plant.parts.size() - 1;
		}
	}
}

// Ends the frame's writes: disables the slots of instances that left the list, and adds the slots' emissive
// surfaces. Per-frame geometry entries follow the persistent rows, so their indices shift by rows_end.
void RenderRaytracing::_persistent_finish(RTViewportState *p_state, LocalVector<RID> &r_dirty_blas_list, LocalVector<RID> &r_dirty_blas_update_list) {
	RTPersistentInstances *persistent = p_state->persistent;
	_sweep_plant_blas();
	if (!persistent || !persistent->active) {
		_merge_plant_parts(p_state, r_dirty_blas_list, r_dirty_blas_update_list);
		geometry_row_count = geometry_data.size();
		return;
	}
	RTPersistentInstances &p = *persistent;
	_rt_persistent_drop_lost(p);
	if (p.stamped != p.enabled) {
		for (uint32_t i = 0; i < p.slots.size(); i++) {
			if ((p.flags[i] & RTPersistentInstances::SLOT_ENABLED) && p.stamps[i] != p.build) {
				p.disable_slot(i);
			}
		}
	}
	p.sweep_row_blocks();
	p.sweep_part_merges();
	_merge_plant_parts(p_state, r_dirty_blas_list, r_dirty_blas_update_list); // Before rows_end is read: it adds persistent rows.
	// Per-frame copies reading a persistent row block: the cage pass adds rows_end to every entry.
	for (CageJob &job : cage_jobs) {
		if (job.persistent_rows) {
			job.entry_base -= p.rows_end;
		}
	}
	_persistent_queue_jobs(p);
	for (RTEmissiveCandidate &candidate : emissive_candidates) {
		candidate.geometry_idx += p.rows_end;
	}
	for (const KeyValue<uint32_t, LocalVector<RTEmissiveCandidate>> &kv : p.emissive) {
		if (p.flags[kv.key] & RTPersistentInstances::SLOT_ENABLED) {
			for (const RTEmissiveCandidate &candidate : kv.value) {
				emissive_candidates.push_back(candidate);
			}
		}
	}
	geometry_row_count = p.rows_end + geometry_data.size();
}

// Queues the live slots' GPU record jobs (stage C) after this frame's. Their entries are persistent rows, and the record
// pass adds the per-frame row offset (rows_end) to every entry, so they are stored here less rows_end (modulo 2^32, the
// shader masks to 24 bits). A BLAS that moved since the jobs were encoded gets its address words encoded again.
void RenderRaytracing::_persistent_queue_jobs(RTPersistentInstances &p) {
	if (p.jobs_end == 0) {
		_persistent_queue_cage_jobs(p); // Only tet-caged copies in the slots.
		return;
	}
	RD *rd = RD::get_singleton();
	const uint64_t serial = rd->acceleration_structure_get_relocation_serial();
	const bool reencode = serial != p.job_relocation_serial;
	p.job_relocation_serial = serial;
	const uint32_t address_word = rd->acceleration_structure_get_instance_size() / 4 - 2;
	uint32_t words[32] = {};
	RD::AccelerationStructureInstance instance;
	// Any valid range: only the address words are read back, the job holds its copies' own hit groups. Without one the encode
	// fails, and the copies leave the TLAS.
	instance.hit_sbt_range = RD::HitShaderBindingTableRange(1ULL << 32);
	for (uint32_t j = 0; j < p.jobs_end; j++) {
		if (!p.job_live[j] || !(p.flags[p.job_owner[j]] & RTPersistentInstances::SLOT_ENABLED)) {
			continue;
		}
		MMRecordJob &stored = p.jobs[j];
		if (reencode) {
			bool encoded = true;
			for (uint32_t l = 0; l < stored.level_count; l++) {
				instance.blas = p.job_blas[uint64_t(j) * MM_RECORD_LEVELS + l];
				if (rd->acceleration_structure_instance_encode(instance, reinterpret_cast<uint8_t *>(words)) != OK) {
					encoded = false; // Its BLAS is gone: written again next frame, never traced at a stale address.
					break;
				}
				stored.blas[l * 2] = words[address_word];
				stored.blas[l * 2 + 1] = words[address_word + 1];
			}
			if (!encoded) {
				const uint32_t owner = p.job_owner[j];
				p.disable_slot(owner);
				p.flags[owner] |= RTPersistentInstances::SLOT_REWRITE;
				continue;
			}
		}
		MMRecordJob job = stored;
		for (uint32_t m = 0; m < 2; m++) {
			for (uint32_t l = 0; l < job.level_count; l++) {
				job.entries[m * MM_RECORD_LEVELS + l] -= p.rows_end;
			}
		}
		add_mm_record_job(job, p.job_buffers[j]);
	}
	_persistent_queue_cage_jobs(p);
}

// Queues the live slots' tet cage jobs (stage C4) as add_cage_job() would: this frame's corner words (the cage
// captures move in the arena every frame), the cage's place in the level table, the levels the read-backs picked since,
// off-view scales again once the rest view moved, and record offsets after this frame's records. A slot whose corners
// weren't captured is written again next frame (slot_rests_hold() keeps that from happening to a kept slot).
void RenderRaytracing::_persistent_queue_cage_jobs(RTPersistentInstances &p) {
	// A copy's level as pick_cage_level() gives it: forced, L0, or the read-backs' pick.
	const auto take_level = [&](uint32_t p_index) {
		if (p.cage_infos[p_index].fixed_level) {
			return;
		}
		uint32_t level = 0;
		if (cage_lod_mode >= 0) {
			level = uint32_t(cage_lod_mode);
		} else if (cage_lod_mode == -2) {
			const CageLod *lod = cage_lod_levels.getptr(p.cage_infos[p_index].key);
			if (!lod) {
				return;
			}
			level = lod->level;
		}
		CageJob &job = p.cage_jobs[p_index];
		job.level = MIN(level, job.level_count - 1);
		job.record_count = p.cage_infos[p_index].cage->level_tet_count(job.level);
	};
	const bool lod_settings_changed = p.cage_lod_mode != cage_lod_mode || p.cage_lod_off_view_scale != cage_lod_off_view_scale;
	p.cage_lod_mode = cage_lod_mode;
	p.cage_lod_off_view_scale = cage_lod_off_view_scale;
	if (p.cage_lod_cursor < cage_lod_changed_base || lod_settings_changed) {
		// Changes this view never saw (another view applied read-backs since): every kept job looks its level up.
		for (uint32_t j = 0; j < p.cage_jobs_end; j++) {
			if (p.cage_infos[j].live) {
				take_level(j);
			}
		}
	} else {
		for (uint32_t i = uint32_t(p.cage_lod_cursor - cage_lod_changed_base); i < cage_lod_changed.size(); i++) {
			if (const uint32_t *index = p.cage_job_by_key.getptr(cage_lod_changed[i])) {
				take_level(*index);
			}
		}
	}
	p.cage_lod_cursor = cage_lod_changed_base + cage_lod_changed.size();
	if (p.cage_jobs_end == 0) {
		return;
	}
	uint64_t view_hash = hash_murmur3_buffer(&rest_view.camera, sizeof(Vector3));
	for (const Plane &plane : rest_view.planes) {
		view_hash = hash_murmur3_buffer(&plane, sizeof(Plane), view_hash);
	}
	view_hash = hash_murmur3_buffer(rest_view.suns, sizeof(Vector3) * rest_view.sun_count, view_hash);
	const bool view_moved = view_hash != p.cage_view_hash || lod_settings_changed;
	p.cage_view_hash = view_hash;
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	// Kept copies' level entries are touched now and then, so the level map doesn't drop them as untraced; every frame
	// under RT_CAGE_LOD_STATS, which counts the copies traced in the last frames.
	static const bool lod_stats = OS::get_singleton()->get_environment("RT_CAGE_LOD_STATS").to_int() > 0;
	const bool touch = lod_stats || frame % 32 == 0;
	const void *last_surf = nullptr;
	const CageCapture *capture = nullptr;
	for (uint32_t j = 0; j < p.cage_jobs_end; j++) {
		RTPersistentInstances::CageJobInfo &info = p.cage_infos[j];
		if (!info.live || !(p.flags[info.owner] & RTPersistentInstances::SLOT_ENABLED)) {
			continue;
		}
		if (info.surf != last_surf) {
			last_surf = info.surf;
			capture = cage_captures.getptr(info.surf);
			info.cage->last_used_frame = frame; // Traced: kept from _evict_cage_surfaces(), as get_cage_surface() keeps it.
		}
		if (!capture) {
			p.flags[info.owner] |= RTPersistentInstances::SLOT_REWRITE;
			continue;
		}
		if (view_moved) {
			const bool off_view = cage_lod_mode == -2 && cage_lod_off_view_scale > 1.0f && !_rest_view_sees(info.box);
			info.scale = off_view ? cage_lod_off_view_scale : 1.0f;
		}
		if (touch && cage_lod_mode == -2) {
			CageLod *lod = cage_lod_levels.getptr(info.key);
			if (!lod) {
				lod = &cage_lod_levels.insert(info.key, CageLod())->value;
				lod->level = uint8_t(p.cage_jobs[j].level);
			}
			lod->frame = frame;
		}
		CageJob job = p.cage_jobs[j];
		job.corner_word = capture->arena_word + info.drawn * capture->corner_stride * 3;
		job.level_first = info.cage->level_table_first; // It moves when another cage lands or goes (_update_cage_table()).
		job.record_first = cage_record_count;
		job.entry_base -= p.rows_end;
		if (info.record_address != 0) {
			job.mm_source = _cage_record_source(info.record_address); // The sources last one frame.
		}
		const uint32_t level = MIN(job.level, 3u);
		cage_jobs_by_level[level]++;
		cage_records_by_level[level] += job.record_count;
		cage_off_view_jobs_by_level[level] += info.scale != 1.0f ? 1 : 0;
		cage_jobs.push_back(job);
		cage_job_keys.push_back(info.key);
		cage_job_scales.push_back(info.scale);
		cage_record_count += job.record_count;
	}
}

// Appends the per-frame entries after the persistent ones, their custom indices past the persistent rows.
template <typename Instances>
static void _rt_append_dynamic_instances(LocalVector<RD::AccelerationStructureInstance> &r_entries, uint32_t p_end, const Instances &p_instances, uint32_t p_row_offset, const Vector3 &p_origin) {
	r_entries.resize(p_end + p_instances.blass.size());
	for (uint32_t i = 0; i < p_instances.blass.size(); i++) {
		r_entries[p_end + i] = _rt_rd_instance(p_instances.transforms[i], p_origin, p_instances.blass[i], p_instances.custom_indices[i] + p_row_offset, p_instances.flags[i], p_instances.masks[i], p_instances.sbt_offsets[i]);
	}
}

// Uploads persistent rows [0, p_static_count) (only the dirty ones unless p_all) and the per-frame rows after them.
template <typename T>
static void _rt_upload_persistent_rows(RID &r_buffer, uint32_t &r_capacity, const LocalVector<T> &p_static, uint32_t p_static_count, const LocalVector<RTMaterialTable::Range> &p_ranges, bool p_all,
		const LocalVector<T> &p_dynamic, const char *p_name) {
	RD *rd = RD::get_singleton();
	const uint64_t size = uint64_t(p_static_count + p_dynamic.size()) * sizeof(T);
	if (size == 0) {
		return;
	}
	ERR_FAIL_COND(size > UINT32_MAX);
	if (size > r_capacity) {
		_free_rid_if_valid(r_buffer);
		r_capacity = uint32_t(MIN(MAX(size, uint64_t(r_capacity) + r_capacity / 2), uint64_t(UINT32_MAX) / sizeof(T) * sizeof(T)));
		Vector<uint8_t> init;
		init.resize(r_capacity);
		memset(init.ptrw(), 0, r_capacity);
		memcpy(init.ptrw(), p_static.ptr(), p_static_count * sizeof(T));
		memcpy(init.ptrw() + p_static_count * sizeof(T), p_dynamic.ptr(), p_dynamic.size() * sizeof(T));
		r_buffer = rd->storage_buffer_create(r_capacity, init);
		rd->set_resource_name(r_buffer, p_name);
		return;
	}
	if (p_all) {
		if (p_static_count > 0) {
			rd->buffer_update(r_buffer, 0, p_static_count * sizeof(T), p_static.ptr());
		}
	} else {
		for (const RTMaterialTable::Range &range : p_ranges) {
			rd->buffer_update(r_buffer, range.begin * sizeof(T), (range.end - range.begin) * sizeof(T), &p_static[range.begin]);
		}
	}
	if (!p_dynamic.is_empty()) {
		rd->buffer_update(r_buffer, p_static_count * sizeof(T), p_dynamic.size() * sizeof(T), p_dynamic.ptr());
	}
}

// Completes the keys a keyed TLAS build writes: the persistent entries written since the last build (all of them when
// p_all) and the per-frame entries [p_end, p_size).
static void _rt_keyed_changes(LocalVector<uint32_t> &r_changed, uint32_t p_end, uint32_t p_size, bool p_all) {
	if (p_all) {
		r_changed.resize(p_size);
		for (uint32_t i = 0; i < p_size; i++) {
			r_changed[i] = i;
		}
		return;
	}
	const uint32_t written = r_changed.size();
	r_changed.resize(written + (p_size - p_end));
	for (uint32_t i = p_end; i < p_size; i++) {
		r_changed[written + i - p_end] = i;
	}
}

Error RenderRaytracing::build_acceleration_structures(RTViewportState *p_state, const LocalVector<RID> &p_dirty_blas_list, const LocalVector<RID> &p_dirty_blas_update_list) {
	RENDER_TIMESTAMP("Acceleration Structure Build");

	// Diced surfaces' cluster BLASes (tessellation pattern templates), after the copies of their captured points.
	if (dicer) {
		const Error dice_err = dicer->flush_clusters();
		ERR_FAIL_COND_V_MSG(dice_err != OK, dice_err, "Tessellation cluster build failed; skipping path tracing for this frame.");
	}
	// Every cluster BLAS this frame's TLAS references, after the captures and merges that wrote their positions.
	if (clusters.is_enabled()) {
		RENDER_TIMESTAMP("Cluster Acceleration Structures");
		const Error cluster_err = clusters.flush();
		ERR_FAIL_COND_V_MSG(cluster_err != OK, cluster_err, "Cluster acceleration structure build failed; skipping path tracing for this frame.");
	}

	RTPersistentInstances *persistent = p_state->persistent && p_state->persistent->active ? p_state->persistent : nullptr;
	if (persistent) {
		// The persistent entries stay in place; this frame's follow them.
		_rt_append_dynamic_instances(persistent->tlas, persistent->tlas_end, tlas_instances, persistent->rows_end, trace_origin);
		_rt_append_dynamic_instances(persistent->transparent, persistent->transparent_end, tlas_transparent_instances, persistent->rows_end, trace_origin);
		_ensure_tlas(p_state->tlas, p_state->tlas_max_instances, persistent->tlas.size() + cage_record_count, "RT TLAS");
		_ensure_tlas(p_state->tlas_transparent, p_state->tlas_transparent_max_instances, persistent->transparent.size(), "RT TLAS Transparent");
	} else {
		_prepare_tlas(p_state->tlas, p_state->tlas_max_instances, tlas_instances, "RT TLAS", tlas_instance_scratch, cage_record_count);
		// Built even when empty so the raygen binding stays valid.
		_prepare_tlas(p_state->tlas_transparent, p_state->tlas_transparent_max_instances, tlas_transparent_instances, "RT TLAS Transparent", tlas_transparent_instance_scratch);
	}
	_apply_tiny_far_cull(p_state, persistent);
	RD::TLASBuild tlas_builds[] = {
		{ p_state->tlas, persistent ? Span<RD::AccelerationStructureInstance>(persistent->tlas.ptr(), persistent->tlas.size()) : Span<RD::AccelerationStructureInstance>(tlas_instance_scratch.ptr(), tlas_instance_scratch.size()) },
		{ p_state->tlas_transparent, persistent ? Span<RD::AccelerationStructureInstance>(persistent->transparent.ptr(), persistent->transparent.size()) : Span<RD::AccelerationStructureInstance>(tlas_transparent_instance_scratch.ptr(), tlas_transparent_instance_scratch.size()) },
	};
	tlas_builds[0].origin = trace_origin;
	tlas_builds[1].origin = trace_origin;
	if (persistent) {
		// The TLASes keep the persistent entries on the GPU: only the ones written since the last build and this
		// frame's entries are sent. After a reset every entry is.
		_rt_keyed_changes(persistent->changed_tlas, persistent->tlas_end, persistent->tlas.size(), persistent->changed_all);
		_rt_keyed_changes(persistent->changed_transparent, persistent->transparent_end, persistent->transparent.size(), persistent->changed_all);
		persistent->uploaded_entries += persistent->changed_tlas.size() + persistent->changed_transparent.size();
		tlas_builds[0].keyed = true;
		tlas_builds[0].changed = Span<uint32_t>(persistent->changed_tlas.ptr(), persistent->changed_tlas.size());
		tlas_builds[1].keyed = true;
		tlas_builds[1].changed = Span<uint32_t>(persistent->changed_transparent.ptr(), persistent->changed_transparent.size());
	}

	// The cage block follows every other record; hit shaders find its records by their instance index
	// (RaytracingParams::rt_cage_records). Partitioned records hold their instance index, so the block is written
	// once the CPU's keys are known.
	RENDER_TIMESTAMP("RT Cage Transforms");
	const bool partitioned = RD::get_singleton()->acceleration_structure_is_partitioned();
	if (!_write_cage_transforms(p_state, partitioned ? tlas_builds[0].instances.size() : 0, tlas_builds[0].tlas)) {
		// Their entries index records that won't be there.
		cage_record_count = 0;
		if (persistent) {
			p_state->tiny_lane.restore(persistent->tlas);
		}
		return ERR_CANT_CREATE;
	}
	perf_feature_set(PERF_RT_GPU_RECORDS, cage_record_count);
	if (cage_record_count > 0) {
		uint32_t first = 0;
		if (partitioned) {
			first = tlas_builds[0].instances.size();
		} else {
			for (const RD::AccelerationStructureInstance &instance : tlas_builds[0].instances) {
				first += instance.mask != 0 && instance.blas.is_valid();
			}
		}
		tlas_builds[0].appended_records = cage_records_buffer;
		tlas_builds[0].appended_count = cage_record_count;
		cage_record_count_last = cage_record_count;
		tlas_builds[0].appended_first = first;
		p_state->cage_record_first = first;
	}
	cage_record_count = 0;

	// The batch waits for the captures and merges writing its inputs; _render_scene() orders its readers after it.
	// Async compute: the builds run on the compute queue beside the work _render_scene() records between the full
	// barriers around them (sky setup, lights, clusters), which by the phase contract touches nothing they use.
	// NVIDIA pairs acceleration structure builds with graphics-pipe work for overlap.
	RENDER_TIMESTAMP("RT Acceleration Structures");
	const Error err = RD::get_singleton()->acceleration_structure_build_batch(p_dirty_blas_list, p_dirty_blas_update_list, tlas_builds, true);
	if (persistent) {
		p_state->tiny_lane.restore(persistent->tlas);
		persistent->changed_tlas.clear();
		persistent->changed_transparent.clear();
		persistent->changed_all = false;
	}
	ERR_FAIL_COND_V_MSG(err != OK, err, "Acceleration structure build failed; skipping path tracing for this frame.");
	return OK;
}

Error RenderRaytracing::_build_one_tlas(RID &r_tlas, uint32_t &r_max_instances, const RTInstanceArrays &p_instances, const String &p_name) {
	_prepare_tlas(r_tlas, r_max_instances, p_instances, p_name, tlas_instance_scratch);
	return _rt_tlas_build(r_tlas, tlas_instance_scratch);
}

void RenderRaytracing::_ensure_tlas(RID &r_tlas, uint32_t &r_max_instances, uint32_t p_count, const String &p_name) {
	uint32_t needed = MAX(p_count, (uint32_t)1);
	if (!r_tlas.is_valid() || needed > r_max_instances) {
		if (r_tlas.is_valid()) {
			RD::get_singleton()->free_rid(r_tlas);
		}
		r_max_instances = needed * 2;
		r_tlas = RD::get_singleton()->tlas_create(r_max_instances, RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT);
		RD::get_singleton()->set_resource_name(r_tlas, p_name);
	}
}

void RenderRaytracing::_prepare_tlas(RID &r_tlas, uint32_t &r_max_instances, const RTInstanceArrays &p_instances, const String &p_name, LocalVector<RD::AccelerationStructureInstance> &r_instances, uint32_t p_extra) {
	_ensure_tlas(r_tlas, r_max_instances, p_instances.blass.size() + p_extra, p_name);

	r_instances.resize(p_instances.blass.size());
	for (uint32_t i = 0; i < p_instances.blass.size(); i++) {
		RD::AccelerationStructureInstance &inst = r_instances[i];
		inst.id = p_instances.custom_indices[i];
		inst.transform = p_instances.transforms[i];
		inst.transform.origin -= trace_origin;
		inst.blas = p_instances.blass[i];
		inst.flags = BitField<RD::AccelerationStructureInstanceFlagBits>(p_instances.flags[i]);
		inst.mask = p_instances.masks[i];
		uint32_t sbt_off = p_instances.sbt_offsets[i];
		inst.hit_sbt_range = RD::HitShaderBindingTableRange((1ULL << 32) | uint64_t(SceneShaderRaytracing::rt_sbt_record(sbt_off)));
	}
}

#ifdef DEBUG_ENABLED
void RenderRaytracing::_check_trace_addresses(const RTViewportState *p_state) {
	RTAddressChecker checker;
	RD *rd = RD::get_singleton();
	uint32_t rows = geometry_data.size();
	uint32_t lost = 0;
	for (uint32_t i = 0; i < geometry_data.size(); i++) {
		const RT_GeometryData &row = geometry_data[i];
		checker.check_row(row, "frame row", i);
		// The frame's part records share their buffer with owner lists, so only what a row names is read as one.
		const uint64_t record = (row.instance_data_address - p_state->assembly_records_address) / sizeof(RTAssemblyRecords);
		if ((row.flags & RT_GEOM_FLAG_ASSEMBLY) && row.instance_data_address >= p_state->assembly_records_address && record < p_state->assembly_records.size()) {
			checker.check_part_records(p_state->assembly_records[record], "frame part records", uint32_t(record));
		}
	}
	const auto check_blas = [&](RID p_blas, const char *p_what, uint32_t p_index) {
		if (!rd->acceleration_structure_is_valid(p_blas) && ++lost <= 8) {
			print_line(vformat("RT_BAD_ADDRESS %s[%d]: its BLAS is freed", p_what, p_index));
		}
	};
	for (uint32_t i = 0; i < tlas_instances.blass.size(); i++) {
		check_blas(tlas_instances.blass[i], "frame entry", i);
	}
	const RTPersistentInstances *p = p_state->persistent && p_state->persistent->active ? p_state->persistent : nullptr;
	if (p) {
		for (uint32_t s = 0; s < p->slots.size(); s++) {
			if (!(p->flags[s] & RTPersistentInstances::SLOT_ENABLED)) {
				continue;
			}
			const RTPersistentInstances::Slot &slot = p->slots[s];
			for (uint32_t i = slot.rows.begin; i < slot.rows.begin + slot.rows.count; i++) {
				checker.check_row(p->rows[i], "kept row", i);
			}
			rows += slot.rows.count;
			for (uint32_t i = slot.parts.begin; i < slot.parts.begin + slot.parts.count; i++) {
				checker.check_part_records(p->part_records[i], "kept part records", i);
			}
			for (uint32_t i = slot.tlas.begin; i < slot.tlas.begin + slot.tlas.count; i++) {
				if (p->tlas[i].mask != 0) {
					check_blas(p->tlas[i].blas, "kept entry", i);
				}
			}
		}
		for (const RTPersistentInstances::RowBlock &block : p->row_blocks) {
			for (uint32_t i = block.begin; block.live && block.refs > 0 && i < block.begin + block.count; i++) {
				checker.check_row(p->rows[i], "shared row", i);
			}
		}
	}
	const Span<RT_MaterialData> materials = material_table.get_entries();
	LocalVector<uint8_t> used;
	used.resize_initialized(materials.size());
	const auto check_material = [&](const RT_GeometryData &p_row, const char *p_what, uint32_t p_index) {
		const uint32_t m = p_row.material_index & RT_MATERIAL_INDEX_MASK;
		if (m >= materials.size()) {
			if (++lost <= 8) {
				print_line(vformat("RT_BAD_ADDRESS %s[%d]: material %d of %d", p_what, p_index, m, materials.size()));
			}
		} else if (!used[m]) {
			used[m] = 1;
			checker.check(materials[m].uniform_address, 4, "material", m, "uniforms");
		}
	};
	for (uint32_t i = 0; i < geometry_data.size(); i++) {
		check_material(geometry_data[i], "frame row", i);
	}
	for (uint32_t s = 0; p && s < p->slots.size(); s++) {
		const RTPersistentInstances::Slot &slot = p->slots[s];
		for (uint32_t i = slot.rows.begin; (p->flags[s] & RTPersistentInstances::SLOT_ENABLED) && i < slot.rows.begin + slot.rows.count; i++) {
			check_material(p->rows[i], "kept row", i);
		}
	}
	checker.check(p_state->rest_tile_table_address, 32, "view", 0, "rest tile table");
	checker.check(p_state->cage_record_table_address, 4, "view", 0, "cage record table");
	static uint32_t frames = 0;
	static uint32_t bad_frames = 0;
	bad_frames += checker.bad + lost > 0;
	if (frames++ % 60 == 0 || checker.bad + lost > 0) {
		print_line(vformat("RT_ADDRESS_CHECK frame %d: %d rows, %d buffers, %d bad addresses, %d lost; %d of %d checked frames had some", RSG::rasterizer->get_frame_number(), rows, checker.ranges.size(), checker.bad, lost, bad_frames, frames));
	}
}
#endif

void RenderRaytracing::finalize_buffers(RTViewportState *p_state) {
	// Grow-only uploads. Callers must not free these in prepare_frame().
	RTPersistentInstances *persistent = p_state->persistent && p_state->persistent->active ? p_state->persistent : nullptr;
	if (persistent) {
		LocalVector<RTMaterialTable::Range> ranges;
		persistent->mirror_rows();
		LocalVector<RTMaterialTable::Range> motion_ranges;
		if (!persistent->upload_all) {
			RTMaterialTable::merge_ranges(persistent->dirty_rows, RTMaterialTable::MERGE_GAP, ranges);
			for (uint32_t row : persistent->dirty_rows) {
				persistent->dirty_motion.push_back(row);
			}
			// Four bytes each: a gap this wide costs less than another copy.
			RTMaterialTable::merge_ranges(persistent->dirty_motion, 256, motion_ranges);
		}
		uint64_t written_rows = persistent->upload_all ? persistent->rows_end : 0;
		for (const RTMaterialTable::Range &range : ranges) {
			written_rows += range.end - range.begin;
		}
		persistent->uploaded_static_bytes += written_rows * sizeof(RT_GeometryData);
		persistent->uploaded_frame_bytes += uint64_t(geometry_data.size()) * sizeof(RT_GeometryData);
		_rt_upload_persistent_rows(p_state->geometry_buffer, p_state->geometry_buffer_capacity, persistent->rows, persistent->rows_end, ranges, persistent->upload_all,
				geometry_data, "RT Geometry Buffer");
		_rt_upload_persistent_rows(p_state->motion_index_buffer, p_state->motion_index_buffer_capacity, persistent->motion, persistent->rows_end, motion_ranges, persistent->upload_all,
				motion_indices, "RT Motion Index Buffer");
		persistent->dirty_rows.clear();
		persistent->dirty_motion.clear();
		persistent->upload_all = false;
	} else {
		_rt_update_or_grow_storage(p_state->geometry_buffer, p_state->geometry_buffer_capacity,
				geometry_data.ptr(), geometry_data.size() * sizeof(RT_GeometryData), "RT Geometry Buffer");
		_rt_update_or_grow_storage(p_state->motion_index_buffer, p_state->motion_index_buffer_capacity,
				motion_indices.ptr(), motion_indices.size() * sizeof(int32_t), "RT Motion Index Buffer");
	}
	material_table.upload();
	_upload_coverage(p_state);
	_rt_update_or_grow_storage(p_state->motion_transform_buffer, p_state->motion_transform_buffer_capacity,
			motion_transforms.ptr(), motion_transforms.size() * sizeof(RT_InstanceMotionData), "RT Motion Transform Buffer");
#ifdef DEBUG_ENABLED
	if (rt_check_addresses()) {
		_check_trace_addresses(p_state);
	}
#endif
}

// ---------------------------------------------------------------------------
// Material table
// ---------------------------------------------------------------------------

void RTMaterialTable::merge_ranges(LocalVector<uint32_t> &r_dirty, uint32_t p_max_gap, LocalVector<Range> &r_ranges) {
	r_ranges.clear();
	r_dirty.sort();
	for (uint32_t index : r_dirty) {
		if (!r_ranges.is_empty() && index <= r_ranges[r_ranges.size() - 1].end + p_max_gap) {
			Range &last = r_ranges[r_ranges.size() - 1];
			last.end = MAX(last.end, index + 1);
		} else {
			r_ranges.push_back({ index, index + 1 });
		}
	}
}

void RTMaterialTable::_grow(uint32_t p_size) {
	if (entries.is_empty() && p_size > 0) {
		entries.push_back(rt_material_data_default());
		dirty.push_back(0);
	}
	const RT_MaterialData default_data = rt_material_data_default();
	while (entries.size() < p_size) {
		entries.push_back(default_data);
	}
}

void RTMaterialTable::set(uint32_t p_index, const RT_MaterialData &p_data) {
	ERR_FAIL_COND(p_index == 0 || p_index > RT_MATERIAL_INDEX_MASK);
	_grow(p_index + 1);
	entries[p_index] = p_data;
	dirty.push_back(p_index);
}

void RTMaterialTable::upload() {
	_grow(1);
	RenderingDevice *rd = RD::get_singleton();
	if (entries.size() > capacity) {
		_free_rid_if_valid(buffer);
		capacity = MAX(entries.size(), capacity + capacity / 2);
		Vector<uint8_t> init;
		init.resize(capacity * sizeof(RT_MaterialData));
		memset(init.ptrw(), 0, init.size());
		memcpy(init.ptrw(), entries.ptr(), entries.size() * sizeof(RT_MaterialData));
		buffer = rd->storage_buffer_create(init.size(), init);
		rd->set_resource_name(buffer, "RT Material Table");
		dirty.clear();
		return;
	}
	merge_ranges(dirty, MERGE_GAP, ranges);
	for (const Range &range : ranges) {
		rd->buffer_update(buffer, range.begin * sizeof(RT_MaterialData), (range.end - range.begin) * sizeof(RT_MaterialData), &entries[range.begin]);
	}
	dirty.clear();
}

void RTMaterialTable::reset() {
	_free_rid_if_valid(buffer);
	capacity = 0;
	entries.reset();
	dirty.reset();
	ranges.reset();
}

// ---------------------------------------------------------------------------
// Merged MultiMesh BLAS builder
// ---------------------------------------------------------------------------

bool RenderRaytracing::_build_merged_mm_blas(
		const RTInstanceSource &p_source,
		void *p_mesh_surface,
		uint32_t p_surface_counter,
		RTMergedMMEntry &r_entry,
		uint32_t p_cache_key,
		RTViewportState *p_state,
		const RTMergeBakeInputs &p_inputs,
		RTSchedulerAction p_action,
		RD::ComputeListID p_compute_list,
		LocalVector<RID> &r_dirty_blas_list,
		LocalVector<RID> &r_dirty_blas_update_list,
		RTSurfaceData *r_surf_data) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();

	const bool billboarded = p_inputs.billboard_index != UINT32_MAX;
	RTMergedMMEntry &entry = r_entry;
	const uint32_t cache_key = p_cache_key;

	const uint32_t current_frame = RSG::rasterizer->get_frame_number();
	const uint64_t call_start = rt_mm_now();
	rt_merge_stats[0]++;
	struct CallTime {
		uint64_t start;
		~CallTime() {
			rt_merge_stats[4] += rt_mm_now() - start;
		}
	} call_time = { call_start };

	// First viewport this frame does the merge dispatch + BLAS refit; later
	// viewports referencing the same MultiMesh-surface reuse the result.
	// `last_used_frame` doubles as the per-frame guard.
	RTFrameTouch touch(entry.last_used_frame, current_frame);
	const bool first_touch_this_frame = touch.is_first();

	// The LOD level changes only with the frame's first bake (later viewports reuse it), never while held, and for a
	// capture only with a new one (the rebuild re-merges its vertices from the arena).
	const bool can_change_lod = first_touch_this_frame && p_action != RT_SCHEDULER_HOLD && (!p_inputs.captured || p_inputs.capture_offset != RT_OFFSET_NONE);
	const uint32_t lod = can_change_lod ? p_inputs.lod : entry.last_lod;
	uint32_t vertex_count = mesh_storage->mesh_surface_get_vertex_count(p_mesh_surface);
	RID index_buffer = mesh_storage->mesh_surface_get_index_buffer(p_mesh_surface, lod);
	uint32_t index_count = mesh_storage->mesh_surface_get_index_count(p_mesh_surface, lod);
	bool indexed = index_buffer.is_valid() && index_count > 0;
	uint32_t prim_count = indexed ? (index_count / 3) : (vertex_count / 3);
	const uint32_t instance_count = p_source.count;
	uint64_t surface_format = mesh_storage->mesh_surface_get_format(p_mesh_surface);
	{
		const uint32_t index_count_lod0 = mesh_storage->mesh_surface_get_index_count(p_mesh_surface, 0);
		const uint64_t triangles = index_count_lod0 > 0 ? index_count_lod0 / 3 : vertex_count / 3;
		entry.estimate_bytes = uint64_t(instance_count) * (uint64_t(vertex_count) * 20 + triangles * 64);
	}

	// Detect whether the bake inputs changed since our last bake. Without this
	// we'd re-merge + refit every frame even for fully-static MultiMeshes, which
	// is significant wasted compute for high-instance-count crowds/foliage.
	// Captured entries only change with a new capture.
	const uint64_t mm_last_change = p_source.last_change;
	const bool new_capture = p_inputs.captured && p_inputs.capture_offset != RT_OFFSET_NONE;
	const bool inputs_changed = p_inputs.captured
			? new_capture
			: entry.cached_mm_last_change != mm_last_change || (billboarded && entry.baked_billboard != p_state->merge_billboards[p_inputs.billboard_index]);

	const bool has_rest = p_inputs.captured && p_inputs.has_rest;
	// The source's opacity micromap (RTMergeBakeInputs::omm), where it indexes this level's triangles.
	RTOmmEntry *omm = p_inputs.omm;
	if (omm && (!indexed || omm->primitive_count != prim_count || !omm->micromap.is_valid() || !mesh_storage->mesh_surface_lod_matches_base(p_mesh_surface, lod))) {
		omm = nullptr;
	}
	// RD frees a BLAS with its micromap: a BLAS built with one that went away is gone, and is built anew.
	if (entry.omm_serial != 0 && entry.blas.is_valid() && !RD::get_singleton()->acceleration_structure_is_valid(entry.blas)) {
		entry.blas = RID();
		entry.blas_built_once = false;
	}
	// A held entry keeps tracing the BLAS it has: a micromap that lands meanwhile waits for its next build.
	if (p_action == RT_SCHEDULER_HOLD && entry.blas_built_once) {
		omm = entry.omm_serial != 0 && omm && omm->serial == entry.omm_serial ? omm : nullptr;
	}
	const uint64_t omm_serial = (p_action == RT_SCHEDULER_HOLD && entry.blas_built_once) ? entry.omm_serial : (omm ? omm->serial : 0);
	bool structure_changed = (entry.last_mm_count != instance_count ||
			entry.last_surface_counter != p_surface_counter || entry.last_has_rest != has_rest || entry.last_lod != lod || entry.omm_serial != omm_serial);
	if (p_action == RT_SCHEDULER_HOLD && (structure_changed || !entry.blas_built_once)) {
		return false; // Held before its first build: nothing to trace yet.
	}
	if (structure_changed || !entry.blas_built_once) {
		// New geometry waits its turn, before its first buffer is made. What changes in place, moves or was captured has
		// its own budget (RTDynamicScheduler), and only waits once there is no memory left.
		const bool replaces = entry.blas_built_once && entry.blas.is_valid() && RD::get_singleton()->acceleration_structure_is_valid(entry.blas);
		const bool dynamic = p_inputs.captured || p_source.particles || billboarded;
		if (dynamic ? (!entry.blas.is_valid() && build_budget.is_exhausted()) : (!replaces && !build_budget.admit(build_distance, uint64_t(instance_count) * prim_count, uint64_t(instance_count) * vertex_count * 20))) {
			if (dynamic) {
				build_budget.add_waiting();
			}
			return false;
		}
	}
	touch.commit();

	entry.indexed = indexed;

	RD *rd = RD::get_singleton();
	// Freeing a BLAS input buffer also frees the BLAS inside RD; drop our handle with it so a new one is created.
	const auto release_blas = [&]() {
		if (entry.cluster_instance) {
			entry.blas = RID(); // The cluster BLAS's view; its next use() reads the new buffers.
		} else {
			_free_rid_if_valid(entry.blas);
		}
		entry.blas_built_once = false;
	};

	if (structure_changed) {
		release_blas();
		entry.last_mm_count = instance_count;
		entry.last_surface_counter = p_surface_counter;
		entry.last_has_rest = has_rest;
		entry.last_lod = lod;
		entry.surface_valid = false;
		// After the BLAS: freeing a build input frees the BLASes built from it.
		_rt_release_shared_indices(entry.omm_indices);
		entry.omm_serial = omm_serial;
	}

	bool has_normal = surface_format & RSE::ARRAY_FORMAT_NORMAL;
	bool has_tangent = surface_format & RSE::ARRAY_FORMAT_TANGENT;
	bool has_tbn = has_normal;

	// Layout of uncompressed vertex buffer: [float3 positions × V] + [packed TBN × V].
	// normal_stride = 8 when both normal+tangent present (two uint16x2 packed), 4 with normal only.
	uint32_t tbn_stride = 0;
	if (has_normal && has_tangent) {
		tbn_stride = 8; // 2 × uint32 (normal oct, tangent oct+sign)
	} else if (has_normal) {
		tbn_stride = 4; // 1 × uint32 (normal oct only)
	}
	// Byte offset of the TBN block in the source vertex buffer.
	uint32_t src_tbn_byte_offset = vertex_count * 12; // after all float3 positions

	// Merged vertex buffer: [float3 pos × N*V] + [packed TBN × N*V] (if TBN present).
	// A capture with vertex() inputs adds a second block of the same layout (RTVertexCapture::Layout::has_rest).
	const uint32_t merged_block_bytes = instance_count * vertex_count * 12 + (has_tbn ? instance_count * vertex_count * tbn_stride : 0);
	uint32_t merged_vtx_bytes = merged_block_bytes * (has_rest ? 2u : 1u);

	// Every merged buffer size below derives from the structure, so a valid surface never sees a resize.
	if (!entry.surface_valid) {
		_fill_surface_geometry_data(p_mesh_surface, p_inputs.captured, &entry.surface);
	}

	BitField<RD::BufferCreationBits> gpu_buf_flags =
			RD::BUFFER_CREATION_AS_STORAGE_BIT |
			RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT |
			RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT;

	// --- Grow / allocate merged vertex buffer ---
	if (!entry.merged_vtx_buffer.is_valid() || entry.vtx_capacity_bytes < merged_vtx_bytes) {
		release_blas();
		_free_rid_if_valid(entry.merged_vtx_buffer);
		entry.vtx_capacity_bytes = merged_vtx_bytes;
		entry.merged_vtx_buffer = rd->vertex_buffer_create(merged_vtx_bytes, {}, gpu_buf_flags);
		if (!entry.merged_vtx_buffer.is_valid()) {
			entry.vtx_capacity_bytes = 0;
			ERR_FAIL_COND_V(!_note_memory_short(), false);
			return false; // Left out, and asked for again next frame.
		}
		rd->set_resource_name(entry.merged_vtx_buffer, "RT MM merged vtx [" + itos(cache_key) + "]");
		build_budget.add_created(merged_vtx_bytes);
	}

	// --- Shared replicated index buffer (every merge of this surface and LOD) ---
	if (structure_changed) {
		// The BLAS was released above: no build input still reads the old buffer.
		_rt_release_shared_indices(entry.shared_indices);
	}
	entry.index_count = indexed ? index_count : 0u;
	if (indexed && !entry.shared_indices) {
		release_blas();
		const RTSharedIndicesKey key = { uint64_t(uintptr_t(p_mesh_surface)), p_surface_counter, lod, vertex_count, index_count };
		entry.shared_indices = _rt_acquire_shared_indices(key, instance_count);
		if (!entry.shared_indices) {
			ERR_FAIL_COND_V(!_note_memory_short(), false);
			return false;
		}
	}
	if (omm && !entry.omm_indices) {
		release_blas();
		const RTSharedIndicesKey key = { omm->serial, 0, RT_SHARED_INDICES_OMM, 0, prim_count };
		entry.omm_indices = _rt_acquire_shared_indices(key, instance_count);
		if (!entry.omm_indices) {
			ERR_FAIL_COND_V(!_note_memory_short(), false);
			return false;
		}
	}

	// Pre-validate source vertex buffer before opening the compute list.
	RID vtx_buf = mesh_storage->mesh_surface_get_vertex_buffer(p_mesh_surface);
	ERR_FAIL_COND_V(!vtx_buf.is_valid(), false);

	// Dynamic items follow the scheduler; static ones (always REFIT) rebake only when their inputs changed.
	const bool needs_rebake = first_touch_this_frame &&
			(p_action == RT_SCHEDULER_REBUILD || (p_action == RT_SCHEDULER_REFIT && (inputs_changed || !entry.blas_built_once)));
	// Captured previous positions are snapshot before the compute list (_snapshot_captured_positions).
	const bool bake_motion = needs_rebake && p_inputs.bake_motion && !p_inputs.captured;
	if (bake_motion) {
		if (!_rt_ensure_prev_pos_buffer(entry, instance_count * vertex_count * 12)) {
			ERR_FAIL_COND_V(!_note_memory_short(), false);
			return false;
		}
	}

	// Vertex bakes use MODE_NON_INDEXED (positions-only ones, for motion vectors, with TBN off); MODE_INDEXED with
	// p_indices_only fills the shared replicated index buffer for all its copies.
	// With p_omm_indices it fills the micromap's per-triangle index for every copy of entry.omm_indices instead: copied
	// unchanged (no vertex offset), from the micromap's int32 index buffer.
	auto dispatch_merge = [&](RID p_dst_vtx, bool p_full, uint32_t p_mm_offset, uint32_t p_billboard_index, bool p_indices_only = false, bool p_omm_indices = false) -> bool {
		const uint64_t dispatch_start = rt_mm_now();
		rt_merge_stats[2]++;
		const MergeShader::Mode mode = p_indices_only ? MergeShader::MODE_INDEXED : MergeShader::MODE_NON_INDEXED;
		RTSharedReplicatedIndices *dst_indices = p_omm_indices ? entry.omm_indices : entry.shared_indices;
		const uint32_t copies = p_indices_only ? dst_indices->copies : instance_count;
		const uint32_t src_index_count = p_omm_indices ? prim_count : index_count;
		LocalVector<RD::Uniform> uniforms;
		auto push_buf = [&](uint32_t binding, RID buf) {
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = binding;
			u.append_id(buf);
			uniforms.push_back(u);
		};
		push_buf(0, p_dst_vtx);
		push_buf(1, p_source.gpu_buffer);
		if (mode == MergeShader::MODE_INDEXED) {
			push_buf(4, dst_indices->buffer);
		}
		push_buf(5, p_state->merge_billboard_buffer);
		push_buf(6, p_inputs.captured ? capture_arena : p_source.gpu_buffer); // Unread without BAKE_CAPTURED.
		push_buf(7, vtx_buf);
		if (mode == MergeShader::MODE_INDEXED) {
			push_buf(8, p_omm_indices ? omm->index_buffer : index_buffer);
		}
		// Kept while its buffers live: a captured MultiMesh is baked again every few frames from the same ones.
		const RID merge_uniform_set = UniformSetCacheRD::get_singleton()->get_cache_vec(mm_merge_shader.version_shader[mode], 0, uniforms);
		ERR_FAIL_COND_V(!merge_uniform_set.is_valid(), false);
		uint32_t tbn_stride_words = tbn_stride / 4;
		// In the merged vertex buffer the TBN block starts after all N*V float3 positions.
		uint32_t dst_tbn_base_words = copies * vertex_count * 3;

		// Matches the push constants of multimesh_merge.glsl.
		struct MergePC {
			uint32_t index_count, src_is_16bit;
			uint32_t vertex_count, instance_count;
			uint32_t captured_base_words;
			uint32_t src_tbn_base_words;
			uint32_t src_tbn_stride_words;
			uint32_t dst_tbn_base_words;
			uint32_t mm_stride, mm_offset;
			uint32_t bake_flags;
			float record_scale;
			uint32_t billboard_index;
			float dead_position[3];
		};
		static_assert(sizeof(MergePC) % 16 == 0);

		MergePC pc = {};
		if (mode == MergeShader::MODE_INDEXED) {
			pc.index_count = src_index_count;
			pc.src_is_16bit = (!p_omm_indices && vertex_count <= 65536) ? 1u : 0u;
		}
		pc.vertex_count = p_omm_indices ? 0u : vertex_count;
		pc.instance_count = copies;
		pc.captured_base_words = p_inputs.captured ? p_inputs.capture_offset / 4 : 0u;
		pc.src_tbn_base_words = src_tbn_byte_offset / 4;
		pc.src_tbn_stride_words = tbn_stride_words;
		pc.dst_tbn_base_words = dst_tbn_base_words;
		pc.mm_stride = p_source.stride;
		pc.mm_offset = p_mm_offset;
		pc.bake_flags = (p_full && has_tbn ? uint32_t(MergeShader::BAKE_TBN) : 0u) | (p_inputs.captured ? uint32_t(MergeShader::BAKE_CAPTURED) : 0u) |
				(p_full && has_rest ? uint32_t(MergeShader::BAKE_REST) : 0u);
		if (p_indices_only) {
			pc.bake_flags = MergeShader::BAKE_INDICES_ONLY;
		}
		pc.record_scale = p_inputs.record_scale;
		pc.billboard_index = p_billboard_index;
		pc.dead_position[0] = p_source.dead_position.x;
		pc.dead_position[1] = p_source.dead_position.y;
		pc.dead_position[2] = p_source.dead_position.z;

		rd->compute_list_bind_compute_pipeline(p_compute_list, mm_merge_shader.pipeline[mode]);
		rd->compute_list_bind_uniform_set(p_compute_list, merge_uniform_set, 0);
		rd->compute_list_set_push_constant(p_compute_list, &pc, sizeof(pc));

		// Single thread count: every thread processes one vertex (idx < N*V)
		// and -- for MODE_INDEXED -- one output index (idx < N*I) using disjoint
		// destination buffers, so no in-shader barrier is required.
		const uint32_t thread_count = p_indices_only ? copies * src_index_count : instance_count * vertex_count;
		// One thread per vertex or index of every instance: a large skinned MultiMesh passes the device's X
		// group limit (65535 on some), so the groups wrap into rows (the shader flattens X and Y back).
		const uint32_t groups = Math::division_round_up(thread_count, 64u);
		const uint32_t max_x = MAX(uint32_t(rd->limit_get(RD::LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_X)), 1u);
		const uint32_t groups_x = MIN(groups, max_x);
		rd->compute_list_dispatch(p_compute_list, groups_x, Math::division_round_up(groups, groups_x), 1);
		rt_merge_stats[3] += rt_mm_now() - dispatch_start;
		return true;
	};

	rt_merge_stats[1] += needs_rebake ? 1 : 0;
	if (needs_rebake && p_inputs.captured && p_inputs.capture_offset != RT_OFFSET_NONE) {
		// A capture is already in the merged layout (positions, TBN, then the rest block): the merge shader's
		// copy_captured() writes every word of the merged buffer from the capture's word at the same place, so a
		// buffer copy does the same without a descriptor set and dispatch per entry.
		merged_capture_copies.push_back({ entry.merged_vtx_buffer, p_inputs.capture_offset, merged_vtx_bytes });
	} else if (needs_rebake) {
		ERR_FAIL_COND_V(!dispatch_merge(entry.merged_vtx_buffer, true, p_source.current_offset, p_inputs.billboard_index), false);
	}
	if (needs_rebake) {
		if (indexed && !entry.shared_indices->filled) {
			ERR_FAIL_COND_V(!dispatch_merge(entry.merged_vtx_buffer, false, p_source.current_offset, p_inputs.billboard_index, true), false);
			entry.shared_indices->filled = true;
		}
		if (omm && !entry.omm_indices->filled) {
			ERR_FAIL_COND_V(!dispatch_merge(entry.merged_vtx_buffer, false, p_source.current_offset, p_inputs.billboard_index, true, true), false);
			entry.omm_indices->filled = true;
		}
	}
	if (bake_motion) {
		ERR_FAIL_COND_V(!dispatch_merge(entry.prev_pos_buffer, false, p_source.prev_offset, p_inputs.prev_billboard_index), false);
		entry.motion_frame = current_frame;
	}

	// Captured merges trace clusters (RTClusters) when they can: rebuilt from merged_vtx_buffer every frame by the
	// flush before the TLAS build, copy r's clusters numbered after r * prim_count triangles as the replicated indices.
	const bool was_cluster = entry.cluster_instance != nullptr;
	RID cluster_blas;
	// Off by default: every copy's clusters are instantiated and built every frame, which a meadow's merges can't afford
	// in time or memory (see the scheduler's every_frame above).
	if (p_inputs.captured && indexed && clusters.is_enabled() && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cluster_merged_multimesh")) {
		cluster_blas = clusters.use(entry.cluster_instance, p_mesh_surface, lod, entry.merged_vtx_buffer, vertex_count, instance_count);
	}
	if (was_cluster && !cluster_blas.is_valid()) {
		// Back to a plain BLAS, built from the next bake.
		clusters.release(entry.cluster_instance);
		entry.blas = RID();
		entry.blas_built_once = false;
		if (!needs_rebake) {
			return false;
		}
	}
	if (cluster_blas.is_valid()) {
		if (!was_cluster) {
			_free_rid_if_valid(entry.blas); // A plain BLAS; the merged buffer keeps its last bake.
		}
		entry.blas = cluster_blas;
		if (needs_rebake) {
			entry.blas_built_once = true;
			entry.cached_mm_last_change = mm_last_change;
			if (billboarded) {
				entry.baked_billboard = p_state->merge_billboards[p_inputs.billboard_index];
			}
		}
	}

	// --- Build or refit the merged BLAS (uses merged_vtx_buffer for positions) ---
	if (!cluster_blas.is_valid() && !entry.blas.is_valid()) {
		RD::AccelerationStructureGeometry as_geom;
		as_geom.type = RD::AccelerationStructureGeometry::TYPE_TRIANGLES;
		as_geom.flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
		as_geom.geometry.triangles.vertex_buffer = entry.merged_vtx_buffer;
		as_geom.geometry.triangles.vertex_stride = 12; // float3, positions section only
		as_geom.geometry.triangles.vertex_count = instance_count * vertex_count;
		as_geom.geometry.triangles.vertex_format = RD::DATA_FORMAT_R32G32B32_SFLOAT;

		if (indexed) {
			as_geom.geometry.triangles.index_buffer = entry.shared_indices->buffer;
			as_geom.geometry.triangles.index_count = instance_count * index_count;
		}
		if (omm) {
			// The micromap's references, once per copy.
			as_geom.geometry.triangles.micromap = omm->micromap;
			as_geom.geometry.triangles.micromap_index_buffer = entry.omm_indices->buffer;
			as_geom.geometry.triangles.micromap_index_offset = 0;
			as_geom.geometry.triangles.micromap_usages.resize(omm->index_usages.size());
			for (uint32_t i = 0; i < omm->index_usages.size(); i++) {
				RD::MicromapUsage usage = omm->index_usages[i];
				usage.count *= instance_count;
				as_geom.geometry.triangles.micromap_usages.write[i] = usage;
			}
		}

		// Particles and camera-dependent billboards are rebuilt nearly every frame, so build speed wins over trace speed.
		// Captures are only refitted once built; static MultiMeshes are built once.
		const bool transient = p_source.particles || billboarded || (p_inputs.captured && _rt_deformed_prefers_fast_build(p_inputs.rebuilds_only));
		BitField<RD::AccelerationStructureFlagBits> as_flags =
				(transient ? RD::ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT : RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT) |
				RD::ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT;
		entry.blas = rd->blas_create({ &as_geom, 1 }, as_flags);
		_count_new_blas(entry.blas, { &as_geom, 1 });
		ERR_FAIL_COND_V(!entry.blas.is_valid(), false);
		entry.blas_geometry = as_geom;
		entry.blas_flags = as_flags;
		entry.blas_behind = false;
		rd->set_resource_name(entry.blas, "RT MM merged BLAS [" + itos(cache_key) + "]");
	}

	if (needs_rebake) {
		entry.bake_serial = ++merged_bake_serial;
		static_bake_serial += p_inputs.captured ? 0 : 1;
	}
	if (needs_rebake && !cluster_blas.is_valid()) {
		if (!entry.blas_built_once || p_action == RT_SCHEDULER_REBUILD) {
			r_dirty_blas_list.push_back(entry.blas);
			entry.blas_built_once = true;
		} else {
			r_dirty_blas_update_list.push_back(entry.blas);
		}
		entry.cached_mm_last_change = mm_last_change;
		if (billboarded) {
			entry.baked_billboard = p_state->merge_billboards[p_inputs.billboard_index];
		}
	}
	// A BLAS created without a bake this frame (a later viewport after a structure change) was never queued; it cannot be traced.
	if (!entry.blas_built_once) {
		return false;
	}

	// --- Override the surface metadata filled above with the merged buffer layout and addresses.
	if (!entry.surface_valid) {
		entry.surface.is_compressed = false;
		RT_GeometryData &geom = entry.surface.geometry;
		RTGeometrySources &sources = entry.surface.sources;

		// Point vertex address at merged buffer (positions + TBN all baked world-space).
		geom.vertex_buffer_address = _rt_buffer_address(entry.merged_vtx_buffer, sources.vertex);
		geom.vertex_count = instance_count * vertex_count;
		geom.position_stride = 12; // float3, uncompressed
		geom.flags &= ~RT_GEOM_FLAG_COMPRESSED;
		geom.flags |= RT_GEOM_FLAG_DEFORMED | (p_inputs.captured ? uint32_t(RT_GEOM_FLAG_CAPTURED) : 0u) | (has_rest ? uint32_t(RT_GEOM_FLAG_REST) : 0u);
		geom.rest_byte_offset = has_rest ? merged_block_bytes : RT_OFFSET_NONE;

		// TBN section starts after all positions in the merged vertex buffer.
		if (has_tbn) {
			uint32_t tbn_base = instance_count * vertex_count * 12;
			geom.normal_byte_offset = tbn_base;
			geom.normal_stride = tbn_stride;
			if (has_tangent) {
				geom.tangent_byte_offset = tbn_base; // tangent is at +4 from normal within the same stride pair
				geom.tangent_stride = tbn_stride;
			} else {
				geom.tangent_byte_offset = RT_OFFSET_NONE;
				geom.tangent_stride = 0;
			}
		}

		// The source mesh's attributes: the hit reads copy r's vertex r * V + v at row v (rt_attribute_vertex()).
		const RID src_attr_buf = geom.attribute_stride > 0 ? mesh_storage->mesh_surface_get_attribute_buffer(p_mesh_surface) : RID();
		if (src_attr_buf.is_valid()) {
			geom.attribute_buffer_address = _rt_buffer_address(src_attr_buf, sources.attribute);
			geom.flags |= RT_GEOM_FLAG_SHARED_ATTRIBUTES;
		}
		geom.instance_data_primitive_divisor = prim_count; // Gives the hit the copy count; _add_merged_mm_surface agrees.

		// Point index address at the shared replicated (uint32) index buffer: its first N * I indices are this merge's.
		if (indexed && entry.shared_indices) {
			geom.index_buffer_address = _rt_buffer_address(entry.shared_indices->buffer, sources.index);
			geom.index_format = RT_INDEX_FORMAT_UINT32; // always uint32 in replicated buffer
			geom.primitive_count = instance_count * prim_count;
		} else {
			geom.index_buffer_address = 0;
			sources.index = RID();
			geom.index_format = RT_INDEX_FORMAT_NONE;
			geom.primitive_count = instance_count * prim_count;
		}
		entry.surface_valid = true;
	}

	// Motion vectors stay out of the cached surface: they are only valid on the frame they were baked for.
	*r_surf_data = entry.surface;
	r_surf_data->blas = entry.blas;
	if (entry.motion_frame == current_frame) {
		const uint64_t prev_address = _rt_buffer_address(entry.prev_pos_buffer, entry.prev_pos_address, r_surf_data->sources.prev_vertex);
		r_surf_data->geometry.prev_vertex_buffer_address_lo = uint32_t(prev_address);
		r_surf_data->geometry.prev_vertex_buffer_address_hi = uint32_t(prev_address >> 32);
	}

	return true;
}

// ---------------------------------------------------------------------------
// Merged mesh surface groups
// ---------------------------------------------------------------------------

RTMeshGroupEntry *RenderRaytracing::_process_mesh_group(const RTMeshGroupKey &p_key, Span<const RTPlanSurface> p_members, LocalVector<RID> &r_dirty_blas_list, RTOmmEntry *const *p_omm) {
	const auto up_to_date = [&](const RTMeshGroupEntry *p_entry, RTOmmEntry *const *p_member_omm) {
		bool holds = p_entry && p_entry->blas.is_valid() && p_entry->surface_counters.size() == p_members.size();
		for (uint32_t i = 0; holds && i < p_members.size(); i++) {
			holds = p_entry->surface_counters[i] == p_members[i].surface_counter && p_entry->omm_serials[i] == (p_member_omm && p_member_omm[i] ? p_member_omm[i]->serial : 0);
		}
		return holds;
	};
	RTMeshGroupEntry *entry = mesh_groups.getptr(p_key);
	if (up_to_date(entry, p_omm)) {
		entry->last_used = ++mesh_group_use_counter;
		cache_hits++;
		return entry;
	}
	cache_misses++;
	if (!entry || !entry->blas.is_valid() || !RD::get_singleton()->acceleration_structure_is_valid(entry->blas)) {
		uint64_t triangles = 0;
		for (const RTPlanSurface &member : p_members) {
			triangles += _rt_surface_triangles(static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(member.surf)->surface);
		}
		if (!build_budget.admit(build_distance, triangles)) {
			// Its variant without micromaps stands in: the same picture, with more any-hit work.
			RTMeshGroupKey plain_key = p_key;
			plain_key.omm_key = 0;
			RTMeshGroupEntry *plain = p_key.omm_key ? mesh_groups.getptr(plain_key) : nullptr;
			if (up_to_date(plain, nullptr) && RD::get_singleton()->acceleration_structure_is_valid(plain->blas)) {
				plain->last_used = ++mesh_group_use_counter;
				return plain;
			}
			return nullptr;
		}
	}
	if (!entry) {
		_trim_mesh_group_variants(p_key.mesh_id);
		entry = &mesh_groups.insert(p_key, RTMeshGroupEntry())->value;
	}
	entry->last_used = ++mesh_group_use_counter;

	_free_blas_resources(blas_transform_pool, entry->blas, entry->transforms.ptr(), entry->transforms.size());

	const uint32_t count = p_members.size();
	entry->geometries.resize(count);
	entry->sources.resize(count);
	entry->surface_counters.resize(count);
	entry->omm_serials.resize(count);
	entry->transforms.resize(count);
	LocalVector<RD::AccelerationStructureGeometry> as_geoms;
	as_geoms.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		const RTPlanSurface &rec = p_members[i];
		void *mesh_surface = static_cast<const RenderForwardClustered::GeometryInstanceSurfaceDataCache *>(rec.surf)->surface;
		RTSurfaceData surf_data;
		if (!_fill_surface_blas_geometry(mesh_surface, RID(), RID(), false, &surf_data, as_geoms[i])) {
			mesh_groups.erase(p_key);
			return nullptr;
		}
		if (p_key.opaque_mask & (1ULL << rec.surface_index)) {
			as_geoms[i].flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT);
		}
		if (p_omm && p_omm[i]) {
			if (p_omm[i]->primitive_count != surf_data.geometry.primitive_count) {
				mesh_groups.erase(p_key);
				return nullptr;
			}
			_omm_attach(p_omm[i], as_geoms[i]);
		}
		entry->omm_serials[i] = p_omm && p_omm[i] ? p_omm[i]->serial : 0;
		entry->geometries[i] = surf_data.geometry;
		entry->sources[i] = surf_data.sources;
		entry->surface_counters[i] = rec.surface_counter;
	}

	_assign_compression_transforms(blas_transform_pool, entry->geometries.ptr(), as_geoms.ptr(), entry->transforms.ptr(), count);
	const String name = "RT BLAS group [" + itos(RID::from_uint64(p_key.mesh_id).get_local_index()) + ":" + String::num_uint64(p_key.surface_mask, 16) + (p_key.omm_key ? " OMM" : "") + "]";
	entry->blas = _create_blas(as_geoms, false, false, name, r_dirty_blas_list);
	if (!entry->blas.is_valid()) {
		_free_blas_resources(blas_transform_pool, entry->blas, entry->transforms.ptr(), count);
		mesh_groups.erase(p_key);
		return nullptr;
	}
	// A micromap's release frees the groups that carry it first.
	for (uint32_t i = 0; p_omm && i < count; i++) {
		if (p_omm[i] && p_omm[i]->groups.find(p_key) < 0) {
			p_omm[i]->groups.push_back(p_key);
			omm_stats.blases++;
		}
	}
	return entry;
}

void RenderRaytracing::_free_mesh_group(const RTMeshGroupKey &p_key) {
	RTMeshGroupEntry *entry = mesh_groups.getptr(p_key);
	if (entry) {
		_free_blas_resources(blas_transform_pool, entry->blas, entry->transforms.ptr(), entry->transforms.size());
		mesh_groups.erase(p_key);
	}
}

void RenderRaytracing::_omm_fill_geometry(void *p_mesh_surface, RTSurfaceData *r_surf_data, RID &r_vertex_buffer, RID &r_attribute_buffer, RID &r_index_buffer) {
	_fill_surface_geometry_data(p_mesh_surface, false, r_surf_data, &r_vertex_buffer, &r_attribute_buffer, &r_index_buffer);
}

// A second BLAS over the surface's own buffers, built as its plain one is, carrying the micromap.
bool RenderRaytracing::_omm_build_surface_blas(RTOmmEntry *p_entry, void *p_mesh_surface, LocalVector<RID> &r_dirty_blas_list) {
	if (!p_entry->surface) {
		p_entry->surface = memnew(RTSurfaceData);
	}
	RTSurfaceData *surf_data = p_entry->surface;
	_free_blas_resources(blas_transform_pool, surf_data->blas, &surf_data->blas_transform, 1);
	RD::AccelerationStructureGeometry as_geom;
	if (!_fill_surface_blas_geometry(p_mesh_surface, RID(), RID(), false, surf_data, as_geom) || surf_data->geometry.primitive_count != p_entry->primitive_count) {
		return false;
	}
	_omm_attach(p_entry, as_geom);
	_assign_compression_transforms(blas_transform_pool, &surf_data->geometry, &as_geom, &surf_data->blas_transform, 1);
	surf_data->blas = _create_blas({ &as_geom, 1 }, false, false, "RT BLAS OMM [" + itos(p_entry->serial) + "]", r_dirty_blas_list);
	if (!surf_data->blas.is_valid()) {
		_free_blas_resources(blas_transform_pool, surf_data->blas, &surf_data->blas_transform, 1);
		return false;
	}
	omm_stats.blases++;
	return true;
}

void RenderRaytracing::_omm_free_surface_blas(RTOmmEntry *p_entry) {
	if (p_entry->surface) {
		_free_blas_resources(blas_transform_pool, p_entry->surface->blas, &p_entry->surface->blas_transform, 1);
		memdelete(p_entry->surface);
		p_entry->surface = nullptr;
	}
}

void RenderRaytracing::_trim_mesh_group_variants(uint64_t p_mesh_id) {
	while (true) {
		uint32_t variants = 0;
		const RTMeshGroupKey *oldest = nullptr;
		uint64_t oldest_use = UINT64_MAX;
		for (const KeyValue<RTMeshGroupKey, RTMeshGroupEntry> &kv : mesh_groups) {
			if (kv.key.mesh_id != p_mesh_id) {
				continue;
			}
			variants++;
			// Variants used by the TLAS being built must outlive it; the limit is exceeded until the next build.
			// Persistent slots keep using their group's BLAS without touching it.
			if (kv.value.last_used <= mesh_group_build_first_use && kv.value.last_used < oldest_use && !_persistent_blas_referenced(kv.value.blas)) {
				oldest_use = kv.value.last_used;
				oldest = &kv.key;
			}
		}
		if (variants < RT_MESH_GROUP_MAX_VARIANTS || !oldest) {
			return;
		}
		const RTMeshGroupKey key = *oldest;
		RTMeshGroupEntry &entry = mesh_groups[key];
		_free_blas_resources(blas_transform_pool, entry.blas, entry.transforms.ptr(), entry.transforms.size());
		mesh_groups.erase(key);
	}
}

void RenderRaytracing::_evict_dead_mesh_groups() {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	LocalVector<RTMeshGroupKey> dead;
	for (const KeyValue<RTMeshGroupKey, RTMeshGroupEntry> &kv : mesh_groups) {
		if (!mesh_storage->owns_mesh(RID::from_uint64(kv.key.mesh_id))) {
			dead.push_back(kv.key);
		}
	}
	for (const RTMeshGroupKey &key : dead) {
		RTMeshGroupEntry &entry = mesh_groups[key];
		_free_blas_resources(blas_transform_pool, entry.blas, entry.transforms.ptr(), entry.transforms.size());
		mesh_groups.erase(key);
	}
}

// ---------------------------------------------------------------------------
// TLAS creation (main entry point per frame)
// ---------------------------------------------------------------------------

static_assert(int(RT_MAT_DIFFUSE_LAMBERT) == int(SceneShaderForwardClustered::ShaderData::DIFFUSE_LAMBERT) &&
				int(RT_MAT_DIFFUSE_BURLEY) == int(SceneShaderForwardClustered::ShaderData::DIFFUSE_BURLEY) &&
				int(RT_MAT_DIFFUSE_LAMBERT_WRAP) == int(SceneShaderForwardClustered::ShaderData::DIFFUSE_LAMBERT_WRAP) &&
				int(RT_MAT_DIFFUSE_TOON) == int(SceneShaderForwardClustered::ShaderData::DIFFUSE_TOON),
		"RT diffuse modes must match ShaderData::DiffuseMode.");
static_assert(int(RT_MAT_SPECULAR_SCHLICK_GGX) == int(SceneShaderForwardClustered::ShaderData::SPECULAR_SCHLICK_GGX) &&
				int(RT_MAT_SPECULAR_TOON) == int(SceneShaderForwardClustered::ShaderData::SPECULAR_TOON) &&
				int(RT_MAT_SPECULAR_DISABLED) == int(SceneShaderForwardClustered::ShaderData::SPECULAR_DISABLED),
		"RT specular modes must match ShaderData::SpecularMode.");

// Shader flags for the per-instance MaterialData copy. Unshaded and the light
// model apply to opaque HG0 surfaces too; blend-class bits are only used during peeling.
static uint32_t _rt_surface_mat_flags(const SceneShaderForwardClustered::ShaderData *sd,
		SceneShaderForwardClustered::ShaderData::RTBlendClass p_class) {
	uint32_t flags = 0u;
	if (sd) {
		flags |= rt_material_shading_mode_flags(sd->diffuse_mode, sd->specular_mode);
		// A shader's `#if defined(RT)` variant sets its own render modes.
		if (sd->rt ? sd->rt->unshaded : sd->unshaded) {
			flags |= RT_MAT_FLAG_UNSHADED;
		}
		if (sd->rt ? sd->rt->fog_disabled : sd->fog_disabled) {
			flags |= RT_MAT_FLAG_FOG_DISABLED;
		}
	}
	if (p_class == SceneShaderForwardClustered::ShaderData::RT_BLEND_OPAQUE) {
		return flags;
	}
	flags |= RT_MAT_FLAG_TRANSPARENT;
	const int bm = sd ? (sd->rt ? sd->rt->blend_mode : sd->blend_mode) : (int)SceneShaderForwardClustered::ShaderData::BLEND_MODE_MIX;
	uint32_t v = RT_MAT_BLEND_CLASS_MIX;
	if (p_class == SceneShaderForwardClustered::ShaderData::RT_BLEND_OIT) {
		v = RT_MAT_BLEND_CLASS_OIT;
	} else {
		switch (bm) {
			case SceneShaderForwardClustered::ShaderData::BLEND_MODE_ADD:
				v = RT_MAT_BLEND_CLASS_ADD;
				break;
			case SceneShaderForwardClustered::ShaderData::BLEND_MODE_SUB:
				v = RT_MAT_BLEND_CLASS_SUB;
				break;
			case SceneShaderForwardClustered::ShaderData::BLEND_MODE_MUL:
				v = RT_MAT_BLEND_CLASS_MUL;
				break;
			case SceneShaderForwardClustered::ShaderData::BLEND_MODE_OIT:
				v = RT_MAT_BLEND_CLASS_OIT;
				break;
			case SceneShaderForwardClustered::ShaderData::BLEND_MODE_PREMULTIPLIED_ALPHA:
				v = RT_MAT_BLEND_CLASS_PREMULT;
				break;
			default:
				break;
		}
	}
	flags |= v << RT_MAT_BLEND_CLASS_SHIFT;
	if (sd && sd->rt_depth_draw_always()) {
		flags |= RT_MAT_FLAG_DEPTH_DRAW_ALWAYS;
	}
	return flags;
}

static float _rt_dominant_layer_alpha() {
	return (float)GLOBAL_GET_CACHED(double, "rendering/pathtracing/transparency_dominant_layer_alpha");
}

static bool _rt_uses_alpha_scissor(const SceneShaderForwardClustered::ShaderData *p_shader,
		const RTMaterialData *p_material, const SceneShaderRaytracing *p_rt_shader) {
	if (p_material->rt_sbt_offset > 0) {
		const SceneShaderRaytracing::CustomShaderEntry *entry = p_rt_shader->get_custom_shader_entry(p_material->rt_sbt_offset);
		return !entry || entry->uses_alpha_clip;
	}
	return p_shader && (p_shader->uses_alpha_clip || p_shader->uses_alpha_antialiasing);
}

struct RTSurfaceRecordOrder {
	_FORCE_INLINE_ bool operator()(const RTSurfaceRecord &p_a, const RTSurfaceRecord &p_b) const {
		return p_a.surface.surface_index < p_b.surface.surface_index;
	}
};

// Key of a group member traced on its own: members share the group key except for their opacity.
static RTSurfaceGroupKey _rt_member_key(const RTPlanGroup &p_group, const RTPlanSurface &p_member) {
	RTSurfaceGroupKey key = p_group.key;
	if (p_group.surface_count > 1) {
		key.opaque = (p_group.opaque_mask >> p_member.surface_index) & 1;
	}
	return key;
}

static RSE::CullMode _rt_cull_mode(const SceneShaderForwardClustered::ShaderData *p_shader) {
	return p_shader ? p_shader->rt_cull_mode() : RSE::CULL_MODE_BACK;
}

namespace RendererSceneRenderImplementation {

// Gathers the TLAS instances of one view and their geometry and material entries, for RenderRaytracing::build_tlas.
// Mesh instances are planned into the view's arena first, then every instance is applied in order: mesh and procedural
// instances are added, MultiMesh and particle surfaces collected and added afterwards, so their merge dispatches share
// one compute list.

class RTTlasBuilder {
	friend struct RTTlasScratch;

public:
	RTTlasBuilder(RenderRaytracing &p_rt, const RenderDataRD *p_render_data, const RTPlanContext &p_ctx, LocalVector<RTCaptureRequest> &r_captures, RTViewportState *p_state);
	~RTTlasBuilder();

	// Plans the mesh instances into r_arena, adds them and the procedural instances and collects the MultiMesh and particle surfaces.
	void gather_instances(RTPlanArena &r_arena);
	// Adds the surfaces collected by gather_instances, merged into one BLAS per surface where the merge bake can.
	void add_multimesh_surfaces();
	// Adds this view's counters to its render info and flags surfaces still waiting to be traced.
	void finish();

	// BLASes this view queued for a build.
	LocalVector<RID> dirty_blas_list;
	// BLASes this view queued for a refit.
	LocalVector<RID> dirty_blas_update_list;

private:
	using Instance = RenderForwardClustered::GeometryInstanceForwardClustered;
	using SurfaceCache = RenderForwardClustered::GeometryInstanceSurfaceDataCache;
	using ShaderData = SceneShaderForwardClustered::ShaderData;

	// TLAS masks of one instance: the camera lane plus its shadow-caster groups.
	struct InstanceMasks {
		bool camera_visible = false;
		uint8_t opaque = 0;
		uint8_t shadow = 0;

		// Transparent surfaces use the transparent camera lane.
		uint8_t for_surface(bool p_transparent) const {
			return p_transparent ? uint8_t((camera_visible ? RT_MASK_TRANSPARENT : 0) | shadow) : opaque;
		}
	};

	// How gather_instances treats an instance of rt_instances.
	enum InstanceKind : uint8_t {
		INSTANCE_SKIPPED,
		INSTANCE_PROCEDURAL,
		INSTANCE_MERGED, // MultiMesh or particles.
		INSTANCE_MESH,
		INSTANCE_PERSISTENT, // Kept its persistent slot unchanged: nothing to do.
	};

	struct PendingMMSurface {
		RTInstanceSource source;
		const SurfaceCache *mm_surf;
		void *mesh_surface;
		uint32_t surface_key; // Surface index for MultiMesh, list position for particles.
		uint32_t surface_counter;
		Transform3D instance_transform;
		Transform3D prev_instance_transform;
		bool transform_moved;
		bool raster_mirror; // The rasterizer culls the node with the reversed cull mode.
		RTMaterialData *mat_data;
		uint32_t material_slot = UINT32_MAX; // Its material cache slot: an edited material writes the slots tracing it again.
		RTSurfaceGroupKey key;
		bool transparent;
		uint32_t layer_mask;
		// A mesh part under these MultiMesh records (RenderingServer.mesh_set_parts): the part's merged BLAS is entered
		// once per record, at the instance's transform times the record's. RID(): the source's own instance.
		RID owner_records;
		// A mesh part under MultiMesh records, rested or captured: its owner and part records, for the entries'
		// RTAssemblyRecords (assembly_parts 0: not a part under records).
		RTInstanceSource assembly_owner;
		RTInstanceSource assembly_part;
		uint32_t assembly_parts = 0;
		// A rested part under records split by level (_push_part_levels()): the owner records entered over this level's
		// BLAS are owner_record_lists[owner_first, owner_first + owner_count); owner_count UINT32_MAX: every one.
		uint32_t owner_first = 0;
		uint32_t owner_count = UINT32_MAX;
		// The parts' far planes or cards (mesh_set_parts_ray_planes(), mesh_set_parts_ray_cards()) of the assembly
		// assembly_group: left out when the group's other parts are captured (a capture holds every owner record, so they
		// trace each record already).
		bool ray_planes = false;
		uint32_t assembly_group = 0;
		// Far planes of a group of owner records traced as one aggregate (step 7f): source is the group's aggregate
		// MultiMesh, owner_record_lists[owner_first, + owner_count) its owner records in copy order, and these the
		// owner records and part records to trace them by instead, one entry per owner record, when the aggregate can't.
		bool aggregate = false;
		RID aggregate_owner_records;
		RTInstanceSource aggregate_part_source;
		uint32_t aggregate_assembly_parts = 0;
		// A capture of some owner records only (RenderRaytracing::RecordSplit, plant-assemblies.md step 7c); null: all.
		const RenderRaytracing::RecordSplit *record_split = nullptr;
		bool rested_records = false; // With record_split: the entry traces the split's resting records only (step 7e).
		uint32_t instance_uniforms_ofs = 0xFFFFFFFFu;
		float instance_alpha = 1.0f;
		uint32_t material_flags = 0;
		RenderingBillboard::Settings billboard;
		RTMMSurfaceKey billboard_key;
		RTMergeBakeInputs bake;
		RID capture_entry; // Merged entry holding the surface's capture when bake.captured.
		RTSchedulerAction capture_action = RT_SCHEDULER_HOLD; // Picked by prepare_vertex_captures when bake.captured.
		AABB aabb; // World-space instance bounds, for scheduling.
		RSE::RTBlasUpdate blas_update = RSE::RT_BLAS_UPDATE_AUTO; // Resolved against the shader, for scheduling.
		float lod_bias = 1.0f; // The instance's LOD bias, for its records' own levels (_add_expanded_mm_surface).
		bool rest_variants = false; // Rested on its rest variants (_add_rest_variant_records), never merged.
	};

	struct MergedJob {
		RTMergedMMEntry *entry = nullptr; // Null when the merge bake can't handle the surface.
		uint32_t cache_key = 0; // Resource naming only.
		RTSchedulerAction action = RT_SCHEDULER_REFIT; // Static entries rebake whenever their inputs change.
	};

	// Per-instance color/custom data of a MultiMesh, as read by the hit shaders.
	struct MMInstanceData {
		uint64_t address = 0; // Zero when the MultiMesh has no color/custom data.
		RID source;
		uint32_t stride_bytes = 0;
		uint32_t layout = 0;
	};

	// Surfaces the merge bake can't handle; expanded into one TLAS entry per instance.
	struct MMFallback {
		uint32_t pending_index = 0;
		MMInstanceData instance_data;
	};

	// Dirty list sizes before a surface was added; the growth is the BLAS work it queued.
	struct DirtyMark {
		uint32_t builds = 0;
		uint32_t refits = 0;
	};

	RenderRaytracing &rt;
	const RenderDataRD *render_data = nullptr;
	const RTPlanContext &ctx;
	LocalVector<RTCaptureRequest> &captures;
	RTViewportState *state = nullptr;
	RendererRD::MeshStorage *mesh_storage = nullptr;
	RendererRD::MaterialStorage *material_storage = nullptr;
	SceneShaderRaytracing *rt_shader = nullptr;
	// Path-traced billboards face the camera for every ray type, like raster Enabled/Y modes do for the main camera.
	RenderingBillboard::Camera billboard_camera;
	RenderingBillboard::Camera prev_billboard_camera;
	// Mesh LOD as the rasterizer picks it (rendering/pathtracing/mesh_lod); threshold 0 = full detail.
	float lod_threshold = 0.0f;
	float lod_distance_multiplier = 1.0f;
	bool lod_orthogonal = false;
	Vector3 lod_camera;
	// rendering/pathtracing/mesh_lod_per_record: expanded MultiMesh records pick their own level.
	bool record_lod = false;
	// How far the camera may move before any record of the MultiMesh being written, or the mesh instance's cached
	// cluster LOD level, changes (INF: never), kept with its persistent slot (RTPersistentInstances::lod_keep).
	// _add_expanded_mm_surface and _surface_lod lower it.
	float record_lod_margin = Math::INF;
	// rendering/pathtracing/gpu_tlas_records: set when the MultiMesh being added had copies written on the GPU, and once
	// this view's MMRecordView is filled. Its slot keeps the jobs (stage C) unless a job stood in for a level not built
	// yet (gpu_job_provisional). gpu_job_blas: per job of RenderRaytracing::mm_record_jobs, its levels' BLASes.
	bool expanded_on_gpu = false;
	bool gpu_job_provisional = false;
	LocalVector<RID> gpu_job_blas;
	bool mm_record_view_set = false;

public:
	// Fills this view's MMRecordView once: the slots' kept jobs read it too, when no job was written this frame.
	void ensure_mm_record_view();

private:
	bool _add_gpu_mm_records(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data, RTSurfaceData *p_surf_data, const float *p_lod_switch, uint32_t p_lod_levels,
			uint32_t p_lod_cache_key, uint32_t p_lod_mesh_version, float p_cull_tan, const Vector3 &p_surf_center, float p_surf_radius);
	// Cluster LOD of captured surfaces (rendering/pathtracing/cluster_lod), threshold 0 = off.
	RTClusterLodView cluster_lod_view;
	bool dag_static = false; // rendering/pathtracing/cluster_lod_static, with cluster_lod_view on.
	float streamed_level_error_scale = 1.0f; // RenderRaytracing::_streamed_level_error_scale().
	uint32_t _surface_lod(const Instance &p_inst, const RTPlanSurface &p_surface);
	uint32_t _mm_surface_lod(const Instance &p_inst, const SurfaceCache *p_surf) const;

	LocalVector<InstanceKind> instance_kinds; // Per rt_instances entry.
	LocalVector<PendingMMSurface> pending_mm_surfaces;
	// Owner records of the entries _push_part_levels() splits by level, and its per-record scratch.
	LocalVector<uint32_t> owner_record_lists;
	LocalVector<uint8_t> part_level_scratch;
	LocalVector<uint8_t> aggregated_scratch; // Per owner record: traced by its group's far aggregate (step 7f).
	// Assemblies whose parts under records are captured this frame (their far planes stay out).
	HashMap<uint32_t, const RenderRaytracing::RecordSplit *> captured_assemblies; // The owner records their capture holds (null: all).
	void _push_part_levels(const Instance &p_inst, const PendingMMSurface &p_pending, const RenderRaytracing::RecordSplit *p_resting);
	// A MultiMesh instance's surfaces in pending_mm_surfaces. With persistent slots, an instance whose surfaces all
	// expand to one TLAS entry per record keeps those entries in its slot while its rt_generation holds.
	struct MMInstanceSurfaces {
		const Instance *inst = nullptr;
		uint32_t begin = 0;
		uint32_t end = 0;
		bool persistable = false;
		uint8_t refusal = 0; // MMRefusal: the first reason it can't be stored.
		uint32_t rest_mask = 0; // Surfaces by list position traced from their rest stand-in (RTPersistentInstances::Slot::rest_mask).
		uint16_t slot_flags = 0; // SLOT_PARTS, SLOT_PLANES.
		float lod_margin = Math::INF; // What the gather picked by distance holds while the camera moves less (record_lod_margin).
	};
	enum MMRefusal : uint8_t {
		MM_STORED,
		MM_PARTICLES,
		MM_HIT_GROUP_PENDING,
		MM_CAPTURED,
		MM_TRAILS,
		MM_WAITS_CAPTURE, // A captured surface traced from its rest stand-in until its capture lands.
		MM_BILLBOARD,
		MM_NO_INSTANCE_DATA,
		MM_MERGED, // Merged into one BLAS, or a mesh part entered per owner record.
		MM_NO_SLOT, // Persistent slots off, no rt_index, or listed twice.
		MM_GPU_JOB_PROVISIONAL,
		MM_CAGE_JOBS,
		MM_EXPANSION_INCOMPLETE,
		MM_SOURCE,
		MM_REST_VARIANTS, // A rested tile on its rest variants.
		MM_CAGE_PENDING, // A surface's tet cage is still building: once built, its copies take the cage.
		MM_RECORDS_MOVED, // Its records changed this frame, as falling leaves' do every frame: a slot would be written again next frame.
	};
	uint8_t gather_refusal = MM_STORED;
	// Surfaces (by list position) of the MultiMesh being gathered that rest on their stand-in (MMInstanceSurfaces::rest_mask).
	uint32_t gather_rest_mask = 0;
	uint16_t gather_slot_flags = 0; // MMInstanceSurfaces::slot_flags and lod_margin of the MultiMesh being gathered.
	float gather_lod_margin = Math::INF;
	void _gather_mm_instance(const Instance &p_inst, const InstanceMasks &p_masks);
	void _gather_margin(float p_distance, float p_switch) {
		// The distance moves no faster than the camera. A little less than the gap, for the float arithmetic of the tests.
		gather_lod_margin = MIN(gather_lod_margin, MAX(Math::abs(p_distance - p_switch) * 0.999f - 1e-4f, 0.0f));
	}
	LocalVector<const Instance *> kept_planes; // Kept slots of SLOT_PLANES.
	void _regather_kept_planes();
	void _persistent_move(const Instance &p_inst);
	// Whether the MultiMesh being expanded goes into a persistent slot, and per cage job of this frame
	// (RenderRaytracing::cage_jobs) what a slot needs to queue it again.
	bool storing_slot = false;
	LocalVector<uint32_t> slot_blocks; // The row blocks the instance being stored reads.
	// Whether a surface of the MultiMesh being expanded waits for its tet cage (get_cage_surface()'s pending).
	bool cage_pending_seen = false;
	LocalVector<RTPersistentInstances::CageJobInfo> cage_job_infos;
	void _refuse_mm(uint8_t p_reason) {
		if (gather_refusal == MM_STORED) {
			gather_refusal = p_reason;
		}
	}
	LocalVector<MMInstanceSurfaces> mm_instances;
	LocalVector<MergedJob> merged_jobs; // Per pending_mm_surfaces entry.
	LocalVector<MMFallback> fallbacks;
	void _swap_scratch(RTTlasScratch &r_scratch);
	uint32_t pending_surface_count = 0; // Surfaces left out until their hit group or capture is ready.

	const bool collect_render_info = false;
	const bool preserve_front_facing = false; // Matches the rasterizer, see rt_triangle_facing().
	uint32_t tlas_instance_count = 0;
	uint32_t tlas_primitive_count = 0;
	uint32_t rt_blas_builds = 0;
	uint32_t rt_blas_refits = 0;
	uint32_t rt_triangles_built = 0;
	uint32_t rt_triangles_refit = 0;

	// GeometryInstance3D.transparency times the visibility-parent fade, as raster applies it.
	static float _instance_alpha(const Instance &p_inst) {
		return p_inst.force_alpha * p_inst.parent_fade_alpha;
	}
	// Fully faded instances, which raster draws with 8-bit alpha 0.
	static bool _fully_faded(const Instance &p_inst) {
		return rt_instance_transparency(_instance_alpha(p_inst)) == 255u;
	}
	static ShaderData::RTBlendClass _shader_blend_class(const ShaderData *p_shader) {
		return p_shader ? p_shader->rt_blend_class() : ShaderData::RT_BLEND_OPAQUE;
	}
	// Raster draws faded instances in the alpha pass, so their opaque materials blend as Mix.
	static ShaderData::RTBlendClass _blend_class(const ShaderData *p_shader, float p_instance_alpha) {
		const ShaderData::RTBlendClass blend_class = _shader_blend_class(p_shader);
		return blend_class == ShaderData::RT_BLEND_OPAQUE && rt_instance_transparency(p_instance_alpha) != 0u ? ShaderData::RT_BLEND_MIX : blend_class;
	}
	// Previous-frame transform for motion vectors; a teleport has no motion.
	static const Transform3D &_prev_transform(const Instance &p_inst) {
		return p_inst.transform_status == Instance::TransformStatus::TELEPORTED ? p_inst.transform : p_inst.prev_transform;
	}
	// The scene cull sets the transform again whenever it updates an instance (a MultiMesh's bounds after a buffer
	// upload, a material), and that alone marks it moved: only a changed transform is a move here, so a still
	// instance keeps its persistent slot and a still MultiMesh its GPU-written copies, with no motion entries.
	static bool _moved(const Instance &p_inst) {
		return p_inst.transform_status == Instance::TransformStatus::MOVED && p_inst.prev_transform != p_inst.transform;
	}

	static bool _casts_self_shadow(const Instance &p_inst) { return p_inst.rt_self_shadowing && p_inst.rt_shadow_caster; }
	uint32_t _self_shadowing_flag(uint8_t p_tlas_mask) const {
		return (p_tlas_mask & state->shadow_groups.self_shadow_bit) != 0 ? uint32_t(RT_GEOM_FLAG_SELF_SHADOWING) : 0u;
	}
	static InstanceKind _instance_kind(const Instance *p_inst);
	static InstanceMasks _plan_masks(const RTPlanKey &p_key) { return { p_key.camera_visible, p_key.mask_opaque, p_key.mask_shadow }; }

	void _register_shadow_groups();
	InstanceMasks _instance_masks(const Instance &p_inst) const;
	void _add_procedural_instance(const Instance &p_inst, const InstanceMasks &p_masks);
	// False when a surface's entries depend on more than the instance's own state (particles, captures, billboards,
	// trails, hit groups still compiling): the instance can't keep a persistent slot.
	bool _gather_mm_surfaces(const Instance &p_inst, const InstanceMasks &p_masks);
	bool _single_owner_traces(const Instance &p_inst, bool &r_varies) const;

	// Planning: reads p_ctx and the caches, writes only the record p_index of r_arena and r_scratch, so it runs on workers.
	// p_ctx is ctx, with allow_mutation off on workers (see RenderRaytracing::_plan_surface_material).
	bool _plan_mesh_record(const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, RTPlanArena &r_arena, uint32_t p_index);
	bool _reuse_mesh_plan(const Instance &p_inst, RTPlanArena &r_arena, uint32_t p_index);
	bool _plan_surfaces_current(const Instance &p_inst, const RTPlanArena &p_arena, const RTPlanInstance &p_record) const;
	bool _plan_mesh_instance(const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, const Instance &p_inst, RTPlanArena &r_arena, uint32_t p_index);
	uint8_t _plan_deformed_kind(const Instance &p_inst, const SurfaceCache *p_surf) const;
	static void _plan_groups(RTPlanScratch &r_scratch, RTPlanArena &r_arena, RTPlanInstance &r_record);
#ifdef RT_VALIDATION_ENABLED
	void _rtv_check_reused_tlas(const Instance &p_inst, const RTPlanArena &p_arena, uint32_t p_index);
#endif

	// Applying a plan: every side effect, in TLAS order.
	void _apply_mesh_instance(const Instance &p_inst, const RTPlanArena &p_arena, const RTPlanInstance &p_record);
	void _set_build_distance(const AABB &p_bounds);
	void _expect_after_cut(const RTPlanArena &p_arena);
	void _apply_surface_group(const Instance &p_inst, const RTPlanGroup &p_group, Span<const RTPlanSurface> p_members, int32_t p_motion_index);
	RTSurfaceData *_process_plan_surface(const Instance &p_inst, const RTPlanSurface &p_surface, uint32_t p_lod = 0);
	RTDeformedGeometrySource _deformed_source(const Instance &p_inst, const RTPlanSurface &p_surface, uint32_t p_lod = 0);

	void _upload_merge_billboards();
	void _reserve_assembly_records();
	uint64_t _push_assembly_records(const PendingMMSurface &p_pending, uint32_t p_owner_record, RID &r_source);
	RTAssemblyRecords _make_assembly_records(const PendingMMSurface &p_pending, uint32_t p_owner_record) const;
	// A rested part's entries of the MultiMesh being written, for its slot (RTPersistentInstances::PartEntry).
	struct PartInfo {
		uint32_t pending_index = 0;
		uint32_t tlas = 0; // From the instance's first ones.
		uint32_t row = 0;
		uint32_t record = 0; // Its owner record.
		RTAssemblyRecords records;
	};
	LocalVector<PartInfo> part_infos;
	LocalVector<RT_GeometryData> part_geometries; // By pending_mm_surfaces position, of the deferred rested parts.
	bool _keeps_parts(const PendingMMSurface &p_pending) const;
	void _parts_geometry(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data, const RTSurfaceData &p_surf_data, RT_GeometryData &r_geometry, RTGeometrySources &r_sources) const;
	void _enter_owner_records(const PendingMMSurface &p_pending, const RT_GeometryData &p_geometry, RTGeometrySources p_sources, RID p_blas, uint32_t p_pending_index, const RTPersistentInstances::Mark *p_mark);
	uint64_t _part_merge_key(const PendingMMSurface &p_pending) const;
	void _refresh_kept_parts(LocalVector<uint32_t> &r_merges);
	void _bake_kept_parts(const LocalVector<uint32_t> &p_merges, uint32_t p_first_pending, const LocalVector<MergedJob> &p_jobs, RD::ComputeListID p_compute_list);
	void _resolve_merged_jobs(LocalVector<MergedJob> &r_jobs);
	bool _resolve_instance_data(const RTInstanceSource &p_source, MMInstanceData &r_data);
	bool _add_merged_mm_surface(const PendingMMSurface &p_pending, const MergedJob &p_job, const MMInstanceData &p_instance_data, RD::ComputeListID p_compute_list);
	// Merged surfaces of persistent slots (stage C3). _keeps_merged(): one entry of one merged BLAS, nothing else.
	struct DeferredMerged {
		uint32_t pending_index = 0;
		RT_GeometryData geometry; // Of a part, before its records' address.
		RTGeometrySources sources;
		RID blas;
	};
	bool _keeps_merged(const PendingMMSurface &p_pending) const;
	bool _bake_merged(const PendingMMSurface &p_pending, const MergedJob &p_job, RD::ComputeListID p_compute_list, RTSurfaceData &r_surf_data);
	void _merged_geometry(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data, const RTSurfaceData &p_surf_data, RT_GeometryData &r_geometry, RTGeometrySources &r_sources) const;
	void _push_deferred_merged(const DeferredMerged &p_deferred, const RTPersistentInstances::Mark &p_mark);
	void _refresh_kept_merged(LocalVector<uint32_t> &r_infos);
	void _bake_kept_merged(const LocalVector<uint32_t> &p_infos, uint32_t p_first_pending, const LocalVector<MergedJob> &p_jobs, RD::ComputeListID p_compute_list);
	LocalVector<const Instance *> kept_merged; // Kept instances whose slots hold merged surfaces.
	LocalVector<RTPersistentInstances::MergedInfo> merged_infos; // Of the MultiMesh being written.
	// False when the surface has no records or BLAS yet, so nothing was added.
	bool _add_expanded_mm_surface(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data);
	bool _add_rest_variant_records(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data);
	void _update_rest_sets_ready();
	// This frame's variant tables (RenderRaytracing::rest_variant_table) by set and entry key: their first word.
	HashMap<uint64_t, uint32_t> rest_variant_tables;
	void _add_dice_records(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data);

	bool _hit_group_ready(const RTMaterialData *p_mat_data) const;
	static bool _hit_group_fallback_ok(const ShaderData *p_shader, ShaderData::RTBlendClass p_blend_class);
	void _fill_surface_key(const ShaderData *p_shader, const RTMaterialData *p_mat_data, ShaderData::RTBlendClass p_blend_class, uint8_t p_tlas_mask,
			RTSurfaceGroupKey &r_key, uint32_t &r_material_flags) const;
	uint32_t _push_tlas_instance(const Transform3D &p_transform, RID p_blas, const RenderRaytracing::RTInstanceBounds &p_bounds, const RTSurfaceGroupKey &p_key, bool p_transparent, bool p_raster_mirror);
	// One TLAS instance per tet of p_cage, each with its entry; p_instance_data is the MultiMesh record's, if any.
	// p_surf's cage, captured for drawn instance p_drawn_instance with p_capture_to_world, animates the tets when its corners
	// were captured this view.
	template <typename F>
	uint32_t _cage_row_block(const RenderRaytracing::CageEntryKey &p_key, uint32_t p_count, const F &p_push);
	void _push_cage_instances(const RenderRaytracing::RTCageSurface &p_cage, const Transform3D &p_transform, const RTSurfaceGroupKey &p_key, bool p_transparent, bool p_raster_mirror,
			const RTMaterialData *p_mat_data, uint32_t p_material_flags, uint32_t p_layers, uint32_t p_uniforms_ofs, float p_instance_alpha, int32_t p_motion_index,
			uint32_t p_material_slot, uint64_t p_instance_data_address, const MMInstanceData *p_instance_data, const void *p_surf, uint32_t p_drawn_instance,
			const Transform3D &p_capture_to_world);
	LocalVector<RenderRaytracing::RTCageSurface *> cage_scratch;
	uint32_t gpu_expands = 0; // Expanded surfaces written by GPU records (RT_TLAS_MM line).
	uint32_t row_site = 0; // RT_ROW_SITE(): which caller pushes the next entry (BERLENGA_TLAS_CPU_STATS rows_by_site).
	void _push_tlas_entry(const RT_GeometryData &p_geometry, const RTGeometrySources &p_sources, uint32_t p_facing_flags, const RTMaterialData *p_mat_data,
			uint32_t p_material_flags, uint32_t p_layers, uint32_t p_uniforms_ofs, float p_instance_alpha, int32_t p_motion_index, uint32_t p_material_slot);

	// Persistent instance slots: the instance's entries move from the per-frame arrays into its slot.
	RTPersistentInstances *persistent = nullptr;
	RTPersistentInstances::Mark _persistent_mark() const;
	enum MeshRefusal {
		MESH_STORED,
		MESH_NO_SLOT,
		MESH_SKINNED,
		MESH_HIT_GROUP_PENDING,
		MESH_CAPTURED,
		MESH_BILLBOARD,
		MESH_DEFORMED,
		MESH_CAGE_ANIMATED,
		MESH_LEVEL_LOADING,
	};
	// Planned with capture surfaces; a skinned instance, dynamic too, is refused before.
	static bool _mesh_captured(const RTPlanInstance &p_record) { return (p_record.flags & RT_PLAN_INSTANCE_DYNAMIC) || p_record.capture_count > 0; }
	MeshRefusal _mesh_refusal(const Instance &p_inst, const RTPlanArena &p_arena, const RTPlanInstance &p_record) const;
	void _persistent_commit(const Instance &p_inst, const RTPlanArena &p_arena, const RTPlanInstance &p_record, const RTPersistentInstances::Mark &p_mark);
	bool _persistent_listed_twice(const Instance &p_inst) const;
	void _persistent_store(const Instance &p_inst, const RTPersistentInstances::Mark &p_mark, uint32_t p_rest_mask = 0, uint32_t p_cage_mask = 0, uint16_t p_slot_flags = 0);
	void _persistent_validate(const Instance &p_inst, const RTPersistentInstances::Mark &p_mark, uint32_t p_rest_mask, uint32_t p_cage_mask) const;
	void _persistent_move_copies(const Instance &p_inst, const RenderRaytracing::RTInstanceBounds &p_bounds);
	uint16_t _copies_flags(const Instance &p_inst, const RTPersistentInstances::Mark &p_mark, uint32_t p_rest_mask) const;
	LocalVector<RTPersistentInstances::CopyPlace> copy_places; // Of the MultiMesh being written, one per entry.
	int32_t _push_motion_transform(const Transform3D &p_prev_transform);

	DirtyMark _dirty_mark() const { return { dirty_blas_list.size(), dirty_blas_update_list.size() }; }
	void _record_stats(const DirtyMark &p_mark, uint32_t p_instances, uint32_t p_primitives, uint32_t p_blas_primitives);
};

} // namespace RendererSceneRenderImplementation

// The builder's per-surface lists, kept between builds: grown from empty, tens of thousands of surfaces copy themselves
// through every reallocation and fault fresh pages in each frame. (A frame allocator's reuse, for lists that grow.)
struct RendererSceneRenderImplementation::RTTlasScratch {
	// Every so many builds, storage far over the most those builds used is given back.
	static constexpr uint32_t TRIM_BUILDS = 300;
	static constexpr uint32_t TRIM_FACTOR = 4;
	static constexpr uint32_t TRIM_MIN = 1024;

	LocalVector<RTTlasBuilder::InstanceKind> instance_kinds;
	LocalVector<RTTlasBuilder::PendingMMSurface> pending_mm_surfaces;
	LocalVector<uint32_t> owner_record_lists;
	LocalVector<RTTlasBuilder::MMInstanceSurfaces> mm_instances;
	LocalVector<RTTlasBuilder::MergedJob> merged_jobs;
	LocalVector<RTTlasBuilder::MMFallback> fallbacks;
	uint32_t peak_surfaces = 0;
	uint32_t builds = 0;
};

void RTTlasBuilder::_swap_scratch(RTTlasScratch &r_scratch) {
	SWAP(instance_kinds, r_scratch.instance_kinds);
	SWAP(pending_mm_surfaces, r_scratch.pending_mm_surfaces);
	SWAP(owner_record_lists, r_scratch.owner_record_lists);
	SWAP(mm_instances, r_scratch.mm_instances);
	SWAP(merged_jobs, r_scratch.merged_jobs);
	SWAP(fallbacks, r_scratch.fallbacks);
}

RTTlasBuilder::~RTTlasBuilder() {
	RTTlasScratch &scratch = *rt.tlas_scratch;
	scratch.peak_surfaces = MAX(scratch.peak_surfaces, pending_mm_surfaces.size());
	instance_kinds.clear();
	pending_mm_surfaces.clear();
	owner_record_lists.clear();
	mm_instances.clear();
	merged_jobs.clear();
	fallbacks.clear();
	if (++scratch.builds >= RTTlasScratch::TRIM_BUILDS) {
		if (pending_mm_surfaces.get_capacity() > MAX(scratch.peak_surfaces, RTTlasScratch::TRIM_MIN) * RTTlasScratch::TRIM_FACTOR) {
			instance_kinds.reset();
			pending_mm_surfaces.reset();
			owner_record_lists.reset();
			mm_instances.reset();
			merged_jobs.reset();
			fallbacks.reset();
		}
		scratch.peak_surfaces = 0;
		scratch.builds = 0;
	}
	_swap_scratch(scratch);
}

void RenderRaytracing::_free_tlas_scratch() {
	if (tlas_scratch) {
		memdelete(tlas_scratch);
		tlas_scratch = nullptr;
	}
}

RTTlasBuilder::RTTlasBuilder(RenderRaytracing &p_rt, const RenderDataRD *p_render_data, const RTPlanContext &p_ctx, LocalVector<RTCaptureRequest> &r_captures, RTViewportState *p_state) :
		rt(p_rt),
		render_data(p_render_data),
		ctx(p_ctx),
		captures(r_captures),
		state(p_state),
		mesh_storage(RendererRD::MeshStorage::get_singleton()),
		material_storage(RendererRD::MaterialStorage::get_singleton()),
		rt_shader(SceneShaderRaytracing::get_singleton()),
		collect_render_info(p_render_data->render_info != nullptr),
		preserve_front_facing(RenderForwardClustered::get_singleton()->is_front_facing_preserved_when_mirrored()) {
	if (!rt.tlas_scratch) {
		rt.tlas_scratch = memnew(RTTlasScratch);
	}
	_swap_scratch(*rt.tlas_scratch);
	if (p_render_data->scene_data) {
		billboard_camera = _rt_billboard_camera(p_render_data->scene_data->cam_transform, p_render_data->scene_data->cam_projection);
		prev_billboard_camera = _rt_billboard_camera(p_render_data->scene_data->prev_cam_transform, p_render_data->scene_data->prev_cam_projection);
		lod_camera = p_render_data->scene_data->main_cam_transform.origin;
		if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod")) {
			lod_threshold = p_render_data->scene_data->screen_mesh_lod_threshold;
			lod_distance_multiplier = p_render_data->scene_data->lod_distance_multiplier;
			lod_orthogonal = p_render_data->scene_data->cam_orthogonal;
			record_lod = lod_threshold > 0.0f && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_per_record");
		}
		// RTClusterLodView: a group's error is acceptable while it spans at most pixel_error pixels of the output
		// height (RTX Mega Geometry's ClusterLOD sample measures it the same way).
		const float pixel_error = GLOBAL_GET_CACHED(float, "rendering/pathtracing/cluster_lod_pixel_error");
		const Projection &projection = p_render_data->scene_data->cam_projection;
		const float height = p_render_data->render_buffers.is_valid() ? float(p_render_data->render_buffers->get_target_size().y) : 0.0f;
		if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cluster_lod") && pixel_error > 0.0f && height > 0.0f && Math::abs(projection.columns[1][1]) > 0.0f) {
			cluster_lod_view.camera = p_render_data->scene_data->main_cam_transform.origin;
			cluster_lod_view.orthogonal = p_render_data->scene_data->cam_orthogonal;
			cluster_lod_view.threshold = 2.0f * pixel_error / (height * Math::abs(projection.columns[1][1]));
			cluster_lod_view.z_near = MAX(p_render_data->scene_data->z_near, 0.001f);
			// Hit-based streaming's floor (RTClusterLodView::hit_streaming): the camera frustum swept towards each
			// shadow-casting sun keeps every plane that faces away from all of them (a superset of the casters' reach,
			// as the raster's directional shadow culling sweeps it).
			if (RTClusters::hit_streaming_supported()) {
				RendererRD::LightStorage *ls = RendererRD::LightStorage::get_singleton();
				LocalVector<Vector3> to_suns;
				if (p_render_data->lights) {
					const PagedArray<RID> &lights = *p_render_data->lights;
					for (uint32_t li = 0; li < uint32_t(lights.size()); li++) {
						const RID base = ls->light_instance_get_base_light(lights[li]);
						if (ls->light_get_type(base) == RSE::LIGHT_DIRECTIONAL && ls->light_has_shadow(base)) {
							to_suns.push_back(ls->light_instance_get_base_transform(lights[li]).basis.get_column(2).normalized());
						}
					}
				}
				const Vector<Plane> planes = projection.get_projection_planes(p_render_data->scene_data->cam_transform);
				cluster_lod_view.hit_streaming = true;
				cluster_lod_view.floor_plane_count = 0;
				for (const Plane &plane : planes) {
					bool faces_away = true;
					for (const Vector3 &to_sun : to_suns) {
						faces_away = faces_away && plane.normal.dot(to_sun) <= 0.0f;
					}
					if (faces_away && cluster_lod_view.floor_plane_count < 6) {
						cluster_lod_view.floor_planes[cluster_lod_view.floor_plane_count++] = plane;
					}
				}
			}
		}
		dag_static = cluster_lod_view.threshold > 0.0f && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cluster_lod_static");
		streamed_level_error_scale = rt._streamed_level_error_scale();
	}
	for (const RTCaptureRequest &capture : r_captures) {
		pending_surface_count += capture.recorded ? 0 : 1;
	}
}

RTTlasBuilder::InstanceKind RTTlasBuilder::_instance_kind(const Instance *p_inst) {
	if (!p_inst || !p_inst->data || _fully_faded(*p_inst)) {
		return INSTANCE_SKIPPED;
	}
	if (p_inst->rt_procedural) {
		return INSTANCE_PROCEDURAL;
	}
	const bool merged = p_inst->data->base_type == RSE::INSTANCE_MULTIMESH || p_inst->data->base_type == RSE::INSTANCE_PARTICLES;
	return merged ? INSTANCE_MERGED : INSTANCE_MESH;
}

void RTTlasBuilder::gather_instances(RTPlanArena &r_arena) {
	persistent = state->persistent && state->persistent->active ? state->persistent : nullptr;
	const PagedArray<RenderGeometryInstance *> &instances = *render_data->rt_instances;
	const uint32_t count = r_arena.instances.size();
	// Persistent slots keep their masks, so the shadow-caster groups persist too (RenderRaytracing::_persistent_open).
	if (!persistent) {
		_register_shadow_groups();
		for (uint32_t i = 0; i < count; i++) {
			const Instance *inst = static_cast<const Instance *>(instances[i]);
			if (inst && _casts_self_shadow(*inst)) {
				state->shadow_groups.reserve_self_shadow_group();
				break;
			}
		}
	}
	uint64_t gather_t = rt_mm_now();
	const auto gather_phase = [&](uint32_t p_phase) {
		const uint64_t now = rt_mm_now();
		rt_gather_us[p_phase] += now - gather_t;
		rt_gather_count[p_phase]++;
		gather_t = now;
	};
	// Shadow-caster groups are allocated on first use, so masks are assigned serially and in instance order.
	instance_kinds.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		const Instance *inst = static_cast<const Instance *>(instances[i]);
		if (persistent && persistent->clean[i] == RTPersistentInstances::CLEAN_KEPT_PLANNED && !rt.slot_captures_hold(*persistent, inst, captures)) {
			// A captured surface has no capture to trace this frame (or another has one): written again, with the plan
			// range it kept.
			persistent->clean[i] = RTPersistentInstances::CLEAN_NO;
			persistent->stamps[inst->rt_index] = persistent->build - 1;
			persistent->stamped--;
			if (rt_row_stats()) {
				for (uint32_t t = 0; t < 2; t++) {
					uint64_t *counts[] = { &rt_keep_counts[0], &rt_keep_counts[RT_KEEP_KINDS - 1], &rt_keep_counts_by_type[0][1], &rt_keep_counts_by_type[RT_KEEP_KINDS - 1][1] };
					*counts[t * 2] -= 1;
					*counts[t * 2 + 1] += 1;
				}
			}
		}
		if (persistent && persistent->clean[i]) {
			instance_kinds[i] = INSTANCE_PERSISTENT;
			if (persistent->clean[i] == RTPersistentInstances::CLEAN_MOVED) {
				_persistent_move(*inst);
				if (persistent->flags[inst->rt_index] & RTPersistentInstances::SLOT_MERGED) {
					kept_merged.push_back(inst);
				}
				continue;
			}
			if (persistent->flags[inst->rt_index] & RTPersistentInstances::SLOT_MERGED) {
				kept_merged.push_back(inst);
			}
			if (persistent->flags[inst->rt_index] & RTPersistentInstances::SLOT_PLANES) {
				kept_planes.push_back(inst);
			}
			continue;
		}
		if (persistent && inst && inst->rt_index < persistent->flags.size() && (persistent->flags[inst->rt_index] & RTPersistentInstances::SLOT_VALIDATE) &&
				(persistent->flags[inst->rt_index] & RTPersistentInstances::SLOT_CAPTURED) && !rt.slot_captures_hold(*persistent, inst, captures)) {
			persistent->flags[inst->rt_index] &= ~uint16_t(RTPersistentInstances::SLOT_VALIDATE); // Wouldn't have been kept.
		}
		instance_kinds[i] = _instance_kind(inst);
		if (instance_kinds[i] == INSTANCE_MERGED && persistent && inst->rt_rest_variant_source && !rt_persistent_validate() && rt._keep_rest_variant(inst)) {
			instance_kinds[i] = INSTANCE_SKIPPED; // Never traced itself, and the copies resting on it have its geometry.
		}
		if (instance_kinds[i] == INSTANCE_SKIPPED) {
			continue;
		}
		const InstanceMasks masks = _instance_masks(*inst);
		RTPlanKey &key = r_arena.instances[i].key;
		key.camera_visible = masks.camera_visible;
		key.mask_opaque = masks.opaque;
		key.mask_shadow = masks.shadow;
		key.transparency = uint8_t(rt_instance_transparency(_instance_alpha(*inst)));
	}
	gather_phase(0);

	_rt_plan_instances(ctx, count, rt.plan_workspace, [&](const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, uint32_t p_index) {
		return _plan_mesh_record(p_ctx, r_scratch, r_arena, p_index);
	});
	gather_phase(1);
	for (uint32_t i = 0; i < count; i++) {
		const Instance *inst = static_cast<const Instance *>(instances[i]);
		if (instance_kinds[i] == INSTANCE_MESH && inst->rt_index != UINT32_MAX) {
			rt_plan_set_lookup(state->plan_lookup, inst->rt_index, i);
		}
	}
	gather_phase(2);
	const bool timed = rt_row_stats();
	_expect_after_cut(r_arena);

	for (uint32_t i = 0; i < count; i++) {
		const Instance *inst = static_cast<const Instance *>(instances[i]);
		const RTPlanInstance &record = r_arena.instances[i];
		switch (instance_kinds[i]) {
			case INSTANCE_PROCEDURAL:
				_add_procedural_instance(*inst, _plan_masks(record.key));
				if (timed) {
					gather_phase(3);
				}
				break;
			case INSTANCE_MERGED: {
				_gather_mm_instance(*inst, _plan_masks(record.key));
				if (timed) {
					gather_phase(4);
				}
			} break;
			case INSTANCE_MESH:
				if (persistent) {
					const RTPersistentInstances::Mark mark = _persistent_mark();
					record_lod_margin = Math::INF;
					rt.dag_level_pending = false;
					const uint32_t waiting = rt.build_budget.get_waiting();
					_apply_mesh_instance(*inst, r_arena, record);
					rt.dag_level_pending = rt.dag_level_pending || rt.build_budget.get_waiting() != waiting;
					_persistent_commit(*inst, r_arena, record, mark);
				} else {
					_apply_mesh_instance(*inst, r_arena, record);
				}
				if (timed) {
					gather_phase(5);
				}
				break;
			case INSTANCE_PERSISTENT: // Counted in finish().
			case INSTANCE_SKIPPED:
				break;
		}
	}
}

// The first frame after a camera cut (and the first of all): counts the instances in reach by distance, so that the
// limit on new geometry starts with the nearest (RTBuildMemoryBudget::expect()). Built ones count too, which only makes
// that one frame's reach shorter.
void RTTlasBuilder::_expect_after_cut(const RTPlanArena &p_arena) {
	static constexpr real_t CUT_DISTANCE = 10.0; // Metres in one frame.
	const Vector3 eye = render_data->scene_data->cam_transform.origin;
	const bool cut = !state->build_eye_valid || eye.distance_squared_to(state->build_eye) > CUT_DISTANCE * CUT_DISTANCE;
	state->build_eye = eye;
	state->build_eye_valid = true;
	if (!cut || rt.build_budget.get_limit() == 0 || rt.build_budget.last_frame_waited() || rt.build_budget.get_waiting() > 0 || rt.build_budget.get_created() > 0) {
		return;
	}
	const PagedArray<RenderGeometryInstance *> &instances = *render_data->rt_instances;
	for (uint32_t i = 0; i < p_arena.instances.size(); i++) {
		if (instance_kinds[i] != INSTANCE_MESH && instance_kinds[i] != INSTANCE_MERGED) {
			continue;
		}
		const Instance *inst = static_cast<const Instance *>(instances[i]);
		uint64_t triangles = 0;
		for (const SurfaceCache *surf = inst->surface_caches; surf; surf = surf->next) {
			triangles += _rt_surface_triangles(surf->surface);
		}
		_set_build_distance(inst->transformed_aabb);
		rt.build_budget.expect(rt.build_distance, triangles);
	}
	rt.build_budget.expected();
}

void RTTlasBuilder::_gather_mm_instance(const Instance &p_inst, const InstanceMasks &p_masks) {
	MMInstanceSurfaces surfaces;
	surfaces.inst = &p_inst;
	surfaces.begin = pending_mm_surfaces.size();
	gather_refusal = MM_STORED;
	gather_rest_mask = 0;
	gather_slot_flags = 0;
	gather_lod_margin = Math::INF;
	surfaces.persistable = _gather_mm_surfaces(p_inst, p_masks) && persistent && p_inst.rt_index != UINT32_MAX;
	if (!surfaces.persistable) {
		_refuse_mm(MM_NO_SLOT);
	}
	surfaces.refusal = gather_refusal;
	surfaces.rest_mask = gather_rest_mask;
	surfaces.slot_flags = gather_slot_flags;
	surfaces.lod_margin = gather_lod_margin;
	surfaces.end = pending_mm_surfaces.size();
	mm_instances.push_back(surfaces);
}

// Far planes and cards kept in slots stand in for their whole assembly. Once its other parts are captured, which trace
// the plants themselves, the slot's entries go: the instance is gathered now, and left out as any (add_multimesh_surfaces()).
void RTTlasBuilder::_regather_kept_planes() {
	if (captured_assemblies.is_empty()) {
		return;
	}
	for (const Instance *inst : kept_planes) {
		if (captured_assemblies.has(inst->assembly_group)) {
			persistent->stamps[inst->rt_index] = persistent->build - 1;
			persistent->stamped--;
			_gather_mm_instance(*inst, _instance_masks(*inst));
		}
	}
}

RTPersistentInstances::Mark RTTlasBuilder::_persistent_mark() const {
	RTPersistentInstances::Mark mark;
	mark.tlas = rt.tlas_instances.blass.size();
	mark.transparent = rt.tlas_transparent_instances.blass.size();
	mark.rows = rt.geometry_data.size();
	mark.emissive = rt.emissive_candidates.size();
	mark.buffer_rids = rt.row_buffer_rids.size();
	mark.instances = tlas_instance_count;
	mark.primitives = tlas_primitive_count;
	mark.jobs = rt.mm_record_jobs.size();
	mark.cage_jobs = rt.cage_jobs.size();
	mark.assembly_records = state->assembly_records.size();
	return mark;
}

// Whether the instance's entries follow from its own state alone, so they stay valid while its rt_generation does:
// MESH_STORED, or why not.
RTTlasBuilder::MeshRefusal RTTlasBuilder::_mesh_refusal(const Instance &p_inst, const RTPlanArena &p_arena, const RTPlanInstance &p_record) const {
	if (p_inst.rt_index == UINT32_MAX) {
		return MESH_NO_SLOT;
	}
	if (p_inst.mesh_instance.is_valid()) {
		return MESH_SKINNED;
	}
	const uint8_t needed = RT_PLAN_INSTANCE_VALID | RT_PLAN_INSTANCE_HIT_GROUPS_READY;
	if ((p_record.flags & needed) != needed || p_record.pending_surfaces > 0) {
		return MESH_HIT_GROUP_PENDING;
	}
	// Captured, its entries stay valid while every surface keeps its capture (slot_captures_hold()).
	uint64_t capture_stamps = 0;
	if (_mesh_captured(p_record) && !rt.mesh_captures_rest(&p_inst, capture_stamps, false)) {
		return MESH_CAPTURED;
	}
	for (uint32_t g = 0; g < p_record.group_count; g++) {
		if (p_arena.groups[p_record.range_begin + g].key.billboard.is_camera_dependent()) {
			return MESH_BILLBOARD;
		}
	}
	for (uint32_t s = 0; s < p_record.surface_count; s++) {
		const RTPlanSurface &surface = p_arena.surfaces[p_record.range_begin + s];
		if (surface.deformed_kind == RT_PLAN_DEFORMED_MESH_INSTANCE) {
			return MESH_DEFORMED;
		}
		const SurfaceCache *surf = static_cast<const SurfaceCache *>(surface.surf);
		// An animated cage moves every frame.
		if (surf && rt.is_cage_animated_surface(surf, ctx.capture_mode)) {
			return MESH_CAGE_ANIMATED;
		}
	}
	// A cached cluster LOD level still loading: full detail or a coarser level stands in this frame only.
	return rt.dag_level_pending ? MESH_LEVEL_LOADING : MESH_STORED;
}

// Moves what _apply_mesh_instance just appended past p_mark into the instance's slot, or frees the slot when the
// instance can't keep one; its entries then stay in the per-frame arrays.
void RTTlasBuilder::_persistent_commit(const Instance &p_inst, const RTPlanArena &p_arena, const RTPlanInstance &p_record, const RTPersistentInstances::Mark &p_mark) {
	if (_persistent_listed_twice(p_inst)) {
		return; // The first copy holds the slot, this one stays per frame.
	}
	const MeshRefusal refusal = _mesh_refusal(p_inst, p_arena, p_record);
	if (rt_row_stats()) {
		rt_mesh_refusals[refusal]++;
	}
	if (refusal != MESH_STORED) {
		persistent->free_slot(p_inst.rt_index);
		return;
	}
	bool plain = merged_infos.is_empty() && part_infos.is_empty() && slot_blocks.is_empty() && rt.mm_record_jobs.size() == p_mark.jobs && rt.cage_jobs.size() == p_mark.cage_jobs;
	for (uint32_t i = p_mark.tlas; plain && i < rt.tlas_instances.transforms.size(); i++) {
		plain = rt.tlas_instances.transforms[i] == p_inst.transform;
	}
	if (_mesh_captured(p_record)) {
		// Not moved in place: a capture can follow the instance's place.
		_persistent_store(p_inst, p_mark, 0, 0, RTPersistentInstances::SLOT_CAPTURED);
		rt.mesh_captures_rest(&p_inst, persistent->slots[p_inst.rt_index].capture_stamps, false);
		return;
	}
	_persistent_store(p_inst, p_mark, 0, 0, !plain ? 0 : RTPersistentInstances::SLOT_PLAIN | (p_inst.mirror ? RTPersistentInstances::SLOT_MIRROR : 0));
}

// The instance only moved since its slot was written (RTPersistentInstances::can_move()): what _apply_mesh_instance()
// would write differs in the entries' transforms and bounds, the rows' motion index and its lights' places.
void RTTlasBuilder::_persistent_move(const Instance &p_inst) {
	RTPersistentInstances &p = *persistent;
	const uint32_t index = p_inst.rt_index;
	RTPersistentInstances::Slot &slot = p.slots[index];
	Transform3D transform = p_inst.transform;
	transform.origin -= rt.trace_origin;
	const RenderRaytracing::RTInstanceBounds bounds(p_inst.transformed_aabb);
	Vector4 &lod = p.lod_keep[index];
	if (lod.w != real_t(Math::INF) && slot.tlas.count > 0) {
		lod.w -= slot.center.distance_to(bounds.center);
	}
	slot.node = p_inst.transform;
	slot.center = bounds.center;
	if (p.flags[index] & RTPersistentInstances::SLOT_COPIES) {
		_persistent_move_copies(p_inst, bounds);
		return;
	}
	for (uint32_t i = slot.tlas.begin; i < slot.tlas.begin + slot.tlas.count; i++) {
		p.tlas[i].transform = transform;
		p.tlas_bounds[i] = bounds;
		p.changed_tlas.push_back(i);
	}
	for (uint32_t i = slot.transparent.begin; i < slot.transparent.begin + slot.transparent.count; i++) {
		p.transparent[i].transform = transform;
		p.changed_transparent.push_back(i);
	}
	const int32_t motion_index = slot.rows.count > 0 && _moved(p_inst) ? _push_motion_transform(_prev_transform(p_inst)) : -1;
	for (uint32_t i = slot.rows.begin; i < slot.rows.begin + slot.rows.count; i++) {
		if (p.motion[i] != motion_index) {
			p.motion[i] = motion_index;
			p.dirty_motion.push_back(i);
		}
	}
	if (slot.emissive) {
		for (RenderRaytracing::RTEmissiveCandidate &e : p.emissive[index]) {
			const RT_GeometryData &row = p.rows[e.geometry_idx];
			e.transform = p_inst.transform;
			e.world_box = e.transform.xform(AABB(Vector3(row.aabb_pos_x, row.aabb_pos_y, row.aabb_pos_z), Vector3(row.aabb_size_x, row.aabb_size_y, row.aabb_size_z)));
		}
	}
	p.flags[index] = (p.flags[index] & ~uint16_t(RTPersistentInstances::SLOT_MOVED)) | (motion_index >= 0 ? RTPersistentInstances::SLOT_MOVED : 0);
	p.generations[index] = p_inst.rt_generation;
	p.moved++;
}

// _persistent_move() of a MultiMesh: each entry at its own place under the node, with its own motion.
void RTTlasBuilder::_persistent_move_copies(const Instance &p_inst, const RenderRaytracing::RTInstanceBounds &p_bounds) {
	RTPersistentInstances &p = *persistent;
	const uint32_t index = p_inst.rt_index;
	const RTPersistentInstances::Slot &slot = p.slots[index];
	const RTPersistentInstances::CopyPlace *places = p.copy_places.ptr() + slot.places.begin;
	const bool node_moved = _moved(p_inst);
	const Transform3D prev_node = _prev_transform(p_inst);
	bool any_motion = false;
	for (uint32_t i = 0; i < slot.tlas.count; i++) {
		const RTPersistentInstances::CopyPlace &place = places[i];
		const uint32_t entry = slot.tlas.begin + i;
		const uint32_t row = slot.rows.begin + i;
		const Transform3D world = place.on_node ? p_inst.transform : p_inst.transform * place.record;
		p.tlas[entry].transform = world;
		p.tlas[entry].transform.origin -= rt.trace_origin;
		p.tlas_bounds[entry] = place.on_node ? p_bounds : RenderRaytracing::RTInstanceBounds(world, place.box);
		p.changed_tlas.push_back(entry);
		int32_t motion_index = -1;
		if (node_moved) {
			const Transform3D prev_world = place.on_node ? prev_node : prev_node * place.record;
			motion_index = place.on_node || prev_world != world ? _push_motion_transform(prev_world) : -1;
		}
		any_motion = any_motion || motion_index >= 0;
		if (p.motion[row] != motion_index) {
			p.motion[row] = motion_index;
			p.dirty_motion.push_back(row);
		}
	}
	if (slot.emissive) {
		for (RenderRaytracing::RTEmissiveCandidate &e : p.emissive[index]) {
			const RT_GeometryData &row = p.rows[e.geometry_idx];
			const RTPersistentInstances::CopyPlace &place = places[e.geometry_idx - slot.rows.begin];
			e.transform = place.on_node ? p_inst.transform : p_inst.transform * place.record;
			e.world_box = e.transform.xform(AABB(Vector3(row.aabb_pos_x, row.aabb_pos_y, row.aabb_pos_z), Vector3(row.aabb_size_x, row.aabb_size_y, row.aabb_size_z)));
		}
	}
	p.flags[index] = (p.flags[index] & ~uint16_t(RTPersistentInstances::SLOT_MOVED)) | (any_motion ? RTPersistentInstances::SLOT_MOVED : 0);
	p.generations[index] = p_inst.rt_generation;
	p.moved++;
}

// The slot flags of a MultiMesh just entered past p_mark: with SLOT_COPIES, it can be moved in place while its records
// and state hold. Not what a job, a cage, a capture or a chosen rest pose places.
uint16_t RTTlasBuilder::_copies_flags(const Instance &p_inst, const RTPersistentInstances::Mark &p_mark, uint32_t p_rest_mask) const {
	const uint32_t entries = rt.tlas_instances.blass.size() - p_mark.tlas;
	if (entries == 0 || copy_places.size() != entries || rt.geometry_data.size() - p_mark.rows != entries || rt.tlas_transparent_instances.blass.size() != p_mark.transparent ||
			rt.mm_record_jobs.size() != p_mark.jobs || rt.cage_jobs.size() != p_mark.cage_jobs || !slot_blocks.is_empty() || !part_infos.is_empty() || p_rest_mask != 0) {
		return 0;
	}
	for (const RTPersistentInstances::MergedInfo &info : merged_infos) {
		if (info.captured) {
			return 0;
		}
	}
	return RTPersistentInstances::SLOT_PLAIN | RTPersistentInstances::SLOT_COPIES | (merged_infos.size() == entries ? 0 : RTPersistentInstances::SLOT_APART) | (p_inst.mirror ? RTPersistentInstances::SLOT_MIRROR : 0);
}

bool RTTlasBuilder::_persistent_listed_twice(const Instance &p_inst) const {
	const uint32_t index = p_inst.rt_index;
	return index != UINT32_MAX && index < persistent->slots.size() && persistent->stamps[index] == persistent->build;
}

// BERLENGA_PERSISTENT_VALIDATE: the slot would have been kept this frame. What the gather just wrote past p_mark must
// be what the slot holds (row indices relative to each side's first row; cage jobs' per-frame words aside).
void RTTlasBuilder::_persistent_validate(const Instance &p_inst, const RTPersistentInstances::Mark &p_mark, uint32_t p_rest_mask, uint32_t p_cage_mask) const {
	const RTPersistentInstances &p = *persistent;
	const uint32_t index = p_inst.rt_index;
	const RTPersistentInstances::Slot &slot = p.slots[index];
	String why;
	const auto fail = [&](const String &p_why) {
		if (why.is_empty()) {
			why = p_why;
		}
	};
	const uint32_t row_base = slot.rows.begin;
	const RenderRaytracing::RTInstanceArrays &tlas = rt.tlas_instances;
	const uint32_t tlas_count = tlas.blass.size() - p_mark.tlas;
	const uint32_t row_count = rt.geometry_data.size() - p_mark.rows;
	const uint32_t job_count = rt.mm_record_jobs.size() - p_mark.jobs;
	const uint32_t cage_count = rt.cage_jobs.size() - p_mark.cage_jobs;
	if (slot.tlas.count != tlas_count || slot.rows.count != row_count || slot.jobs.count != job_count || slot.cage_jobs.count != cage_count ||
			slot.transparent.count != rt.tlas_transparent_instances.blass.size() - p_mark.transparent) {
		fail(vformat("counts tlas %d/%d rows %d/%d jobs %d/%d cage jobs %d/%d", slot.tlas.count, tlas_count, slot.rows.count, row_count, slot.jobs.count, job_count, slot.cage_jobs.count, cage_count));
	}
	if (slot.rest_mask != p_rest_mask || slot.cage_mask != p_cage_mask) {
		fail(vformat("rest mask %x/%x cage mask %x/%x", slot.rest_mask, p_rest_mask, slot.cage_mask, p_cage_mask));
	}
	for (uint32_t i = 0; why.is_empty() && i < MIN(slot.tlas.count, tlas_count); i++) {
		const uint32_t src = p_mark.tlas + i;
		const RD::AccelerationStructureInstance fresh = _rt_rd_instance(tlas.transforms[src], rt.trace_origin, tlas.blass[src], row_base + (tlas.custom_indices[src] - p_mark.rows), tlas.flags[src], tlas.masks[src], tlas.sbt_offsets[src]);
		const RD::AccelerationStructureInstance &kept = p.tlas[slot.tlas.begin + i];
		if (kept.transform != fresh.transform || kept.id != fresh.id || kept.mask != fresh.mask || kept.blas != fresh.blas || uint64_t(kept.hit_sbt_range) != uint64_t(fresh.hit_sbt_range) ||
				uint32_t(kept.flags) != uint32_t(fresh.flags)) {
			fail(vformat("tlas entry %d: id %d/%d mask %d/%d blas %d/%d flags %x/%x transform %s", i, kept.id, fresh.id, kept.mask, fresh.mask, int64_t(kept.blas.get_id()), int64_t(fresh.blas.get_id()),
					uint32_t(kept.flags), uint32_t(fresh.flags), kept.transform == fresh.transform ? "same" : "differs"));
		}
	}
	for (uint32_t i = 0; why.is_empty() && i < MIN(slot.rows.count, row_count); i++) {
		const RT_GeometryData &kept = p.rows[row_base + i];
		RT_GeometryData fresh = rt.geometry_data[p_mark.rows + i];
		if (slot.parts.count > 0 && (fresh.flags & RT_GEOM_FLAG_ASSEMBLY)) {
			fresh.instance_data_address = kept.instance_data_address; // Of this frame's records, compared below.
		}
		if (memcmp(&kept, &fresh, sizeof(RT_GeometryData)) != 0) {
			uint32_t word = 0;
			while (word < sizeof(RT_GeometryData) / 4 && reinterpret_cast<const uint32_t *>(&kept)[word] == reinterpret_cast<const uint32_t *>(&fresh)[word]) {
				word++;
			}
			fail(vformat("row %d of %d: word %d %x/%x", i, row_count, word, reinterpret_cast<const uint32_t *>(&kept)[word], reinterpret_cast<const uint32_t *>(&fresh)[word]));
		}
		const int32_t kept_motion = p.motion[row_base + i];
		const int32_t fresh_motion = rt.motion_indices[p_mark.rows + i];
		if (why.is_empty() && ((kept_motion >= 0) != (fresh_motion >= 0) || (kept_motion >= 0 && memcmp(&rt.motion_transforms[kept_motion], &rt.motion_transforms[fresh_motion], sizeof(RT_InstanceMotionData)) != 0))) {
			fail(vformat("row %d motion %d/%d", i, kept_motion, fresh_motion));
		}
		if (why.is_empty() && p.material_slots[row_base + i] != rt.geometry_material_slots[p_mark.rows + i]) {
			fail(vformat("row %d material slot %d/%d", i, p.material_slots[row_base + i], rt.geometry_material_slots[p_mark.rows + i]));
		}
	}
	if (slot.parts.count != part_infos.size()) {
		fail(vformat("parts %d/%d", slot.parts.count, part_infos.size()));
	}
	for (uint32_t i = 0; why.is_empty() && i < slot.parts.count; i++) {
		if (memcmp(&p.part_records[slot.parts.begin + i], &part_infos[i].records, sizeof(RTAssemblyRecords)) != 0) {
			fail(vformat("part %d of %d: records", i, slot.parts.count));
		}
	}
	for (uint32_t i = 0; why.is_empty() && i < MIN(slot.jobs.count, job_count); i++) {
		RenderRaytracing::MMRecordJob fresh = rt.mm_record_jobs[p_mark.jobs + i];
		for (uint32_t m = 0; m < 2; m++) {
			for (uint32_t l = 0; l < fresh.level_count; l++) {
				uint32_t &entry = fresh.entries[m * RenderRaytracing::MM_RECORD_LEVELS + l];
				entry = row_base + (entry - p_mark.rows);
			}
		}
		RenderRaytracing::MMRecordJob kept = p.jobs[slot.jobs.begin + i];
		// Patched at queue: the record offset; the partition is placed after.
		fresh.record_first = kept.record_first = 0;
		fresh.partition = kept.partition = 0;
		if (p.job_relocation_serial != RD::get_singleton()->acceleration_structure_get_relocation_serial()) {
			memcpy(kept.blas, fresh.blas, sizeof(kept.blas)); // A BLAS moved: encoded again when the jobs are queued.
		}
		if (memcmp(&kept, &fresh, sizeof(fresh)) != 0) {
			uint32_t word = 0;
			while (word < sizeof(fresh) / 4 && reinterpret_cast<const uint32_t *>(&kept)[word] == reinterpret_cast<const uint32_t *>(&fresh)[word]) {
				word++;
			}
			fail(vformat("GPU job %d: word %d %x/%x", i, word, reinterpret_cast<const uint32_t *>(&kept)[word], reinterpret_cast<const uint32_t *>(&fresh)[word]));
		}
		if (why.is_empty() && p.job_buffers[slot.jobs.begin + i] != rt.mm_record_job_buffers[p_mark.jobs + i]) {
			fail(vformat("GPU job %d: record buffer", i));
		}
	}
	for (uint32_t i = 0; why.is_empty() && i < MIN(slot.cage_jobs.count, cage_count); i++) {
		RenderRaytracing::CageJob fresh = rt.cage_jobs[p_mark.cage_jobs + i];
		RenderRaytracing::CageJob kept = p.cage_jobs[slot.cage_jobs.begin + i];
		if (fresh.persistent_rows) {
			fresh.mm_source = kept.mm_source = 0; // A slot of this frame's sources.
		} else {
			fresh.entry_base = row_base + (fresh.entry_base - p_mark.rows);
		}
		// Patched at queue: this frame's corners, place in the level table, record offset, partition, and the level the
		// read-backs pick.
		fresh.corner_word = kept.corner_word = 0;
		fresh.level_first = kept.level_first = 0;
		fresh.record_first = kept.record_first = 0;
		fresh.partition = kept.partition = 0;
		if (!p.cage_infos[slot.cage_jobs.begin + i].fixed_level) {
			fresh.level = kept.level = 0;
			fresh.record_count = kept.record_count = 0;
		}
		if (memcmp(&kept, &fresh, sizeof(fresh)) != 0) {
			uint32_t word = 0;
			while (word < sizeof(fresh) / 4 && reinterpret_cast<const uint32_t *>(&kept)[word] == reinterpret_cast<const uint32_t *>(&fresh)[word]) {
				word++;
			}
			fail(vformat("cage job %d: word %d %x/%x", i, word, reinterpret_cast<const uint32_t *>(&kept)[word], reinterpret_cast<const uint32_t *>(&fresh)[word]));
		}
	}
	if (!why.is_empty()) {
		static uint32_t printed = 0;
		if (printed++ < 200) {
			print_line(vformat("RT_PERSISTENT_MISMATCH frame %d instance %d (MultiMesh %s, rest mask %x): %s", int64_t(RSG::rasterizer->get_frame_number()), index,
					p_inst.data && p_inst.data->base_type == RSE::INSTANCE_MULTIMESH ? "yes" : "no", p_rest_mask, why));
		}
	}
}

// Moves the entries appended past p_mark into the instance's slot.
void RTTlasBuilder::_persistent_store(const Instance &p_inst, const RTPersistentInstances::Mark &p_mark, uint32_t p_rest_mask, uint32_t p_cage_mask, uint16_t p_slot_flags) {
	RTPersistentInstances &p = *persistent;
	const uint32_t index = p_inst.rt_index;
	p.ensure_slot(index);
	if (!(p.flags[index] & RTPersistentInstances::SLOT_STATIC)) {
		p.slots[index] = RTPersistentInstances::Slot();
	}
	if (p.flags[index] & RTPersistentInstances::SLOT_VALIDATE) {
		p.undo_plants_of(p.slots[index].parts);
		// A kept slot's merged entries are patched every frame (_bake_kept_merged()), so they are here first.
		const RTPersistentInstances::Range kept = p.slots[index].merged;
		for (uint32_t i = 0; i < kept.count && kept.count == merged_infos.size(); i++) {
			const RTPersistentInstances::MergedInfo &fresh = merged_infos[i];
			p.patch_merged(p.merged[kept.begin + i], fresh.geometry, rt.tlas_instances.blass[p_mark.tlas + fresh.tlas]);
		}
		// Nor are its parts' merges, which every other entry of theirs takes with it.
		const RTPersistentInstances::Range kept_parts = p.slots[index].parts;
		for (uint32_t i = 0; i < kept_parts.count && kept_parts.count == part_infos.size(); i++) {
			const PartInfo &fresh = part_infos[i];
			const uint32_t *merge = p.part_merge_by_key.getptr(_part_merge_key(pending_mm_surfaces[fresh.pending_index]));
			if (merge && *merge == p.parts[kept_parts.begin + i].merge) {
				p.update_part_merge(*merge, part_geometries[fresh.pending_index], rt.tlas_instances.blass[p_mark.tlas + fresh.tlas]);
			}
		}
		if (p.generations[index] != p_inst.rt_generation || (p.flags[index] & RTPersistentInstances::SLOT_MOVED)) {
			_persistent_move(p_inst); // Would have been moved in place.
		}
		_persistent_validate(p_inst, p_mark, p_rest_mask, p_cage_mask);
	}
	p.disable_slot(index);
	RTPersistentInstances::Slot &slot = p.slots[index];

	RenderRaytracing::RTInstanceArrays &tlas = rt.tlas_instances;
	RenderRaytracing::RTInstanceArrays &transparent = rt.tlas_transparent_instances;
	const uint32_t tlas_count = tlas.blass.size() - p_mark.tlas;
	const uint32_t transparent_count = transparent.blass.size() - p_mark.transparent;
	const uint32_t row_count = rt.geometry_data.size() - p_mark.rows;

	if (RTPersistentInstances::place(slot.tlas, tlas_count, p.tlas_end, p.garbage)) {
		p.tlas.resize(p.tlas_end);
		p.tlas_owner.resize(p.tlas_end);
		p.tlas_bounds.resize(p.tlas_end);
	}
	if (RTPersistentInstances::place(slot.transparent, transparent_count, p.transparent_end, p.garbage)) {
		p.transparent.resize(p.transparent_end);
		p.transparent_owner.resize(p.transparent_end);
	}
	if (RTPersistentInstances::place(slot.rows, row_count, p.rows_end, p.garbage)) {
		p.rows.resize(p.rows_end);
		p.motion.resize(p.rows_end);
		p.material_slots.resize(p.rows_end);
	}

	const uint32_t place_count = (p_slot_flags & RTPersistentInstances::SLOT_COPIES) ? copy_places.size() : 0;
	if (RTPersistentInstances::place(slot.places, place_count, p.copy_places_end, p.garbage)) {
		p.copy_places.resize(p.copy_places_end);
	}
	for (uint32_t i = 0; i < place_count; i++) {
		p.copy_places[slot.places.begin + i] = copy_places[i];
	}
	slot.node = p_inst.transform;
	slot.center = p_inst.transformed_aabb.get_center();

	const uint32_t row_base = slot.rows.begin;
	for (uint32_t i = 0; i < tlas_count; i++) {
		const uint32_t src = p_mark.tlas + i;
		const uint32_t custom_index = row_base + (tlas.custom_indices[src] - p_mark.rows);
		p.tlas[slot.tlas.begin + i] = _rt_rd_instance(tlas.transforms[src], rt.trace_origin, tlas.blass[src], custom_index, tlas.flags[src], tlas.masks[src], tlas.sbt_offsets[src]);
		p.tlas_owner[slot.tlas.begin + i] = index;
		p.tlas_bounds[slot.tlas.begin + i] = tlas.bounds[src];
		p.changed_tlas.push_back(slot.tlas.begin + i);
		p.ref_blas(tlas.blass[src]);
	}
	for (uint32_t i = 0; i < transparent_count; i++) {
		const uint32_t src = p_mark.transparent + i;
		const uint32_t custom_index = row_base + (transparent.custom_indices[src] - p_mark.rows);
		p.transparent[slot.transparent.begin + i] = _rt_rd_instance(transparent.transforms[src], rt.trace_origin, transparent.blass[src], custom_index, transparent.flags[src], transparent.masks[src], transparent.sbt_offsets[src]);
		p.transparent_owner[slot.transparent.begin + i] = index;
		p.changed_transparent.push_back(slot.transparent.begin + i);
		p.ref_blas(transparent.blass[src]);
		p.active_transparent++;
	}
	bool moved = false;
	for (uint32_t i = 0; i < row_count; i++) {
		const uint32_t src = p_mark.rows + i;
		const uint32_t dst = row_base + i;
		p.rows[dst] = rt.geometry_data[src];
		p.motion[dst] = rt.motion_indices[src];
		p.material_slots[dst] = rt.geometry_material_slots[src];
		p.dirty_rows.push_back(dst);
		moved = moved || rt.motion_indices[src] >= 0;
	}

	// GPU record jobs (stage C): moved out of this frame's list into the slot, entries made persistent row indices.
	// RenderRaytracing::_persistent_finish() queues every live slot's jobs again, this one's included.
	const uint32_t job_count = rt.mm_record_jobs.size() - p_mark.jobs;
	if (RTPersistentInstances::place(slot.jobs, job_count, p.jobs_end, p.garbage)) {
		p.jobs.resize(p.jobs_end);
		p.job_buffers.resize(p.jobs_end);
		p.job_owner.resize(p.jobs_end);
		p.job_live.resize(p.jobs_end);
		p.job_blas.resize(uint64_t(p.jobs_end) * RenderRaytracing::MM_RECORD_LEVELS);
	}
	uint32_t job_records = 0;
	for (uint32_t i = 0; i < job_count; i++) {
		const uint32_t src = p_mark.jobs + i;
		const uint32_t dst = slot.jobs.begin + i;
		RenderRaytracing::MMRecordJob job = rt.mm_record_jobs[src];
		job_records += job.count;
		for (uint32_t m = 0; m < 2; m++) {
			for (uint32_t l = 0; l < job.level_count; l++) {
				uint32_t &entry = job.entries[m * RenderRaytracing::MM_RECORD_LEVELS + l];
				entry = row_base + (entry - p_mark.rows);
			}
		}
		p.jobs[dst] = job;
		p.job_buffers[dst] = rt.mm_record_job_buffers[src];
		p.job_owner[dst] = index;
		p.job_live[dst] = 1;
		for (uint32_t l = 0; l < RenderRaytracing::MM_RECORD_LEVELS; l++) {
			const RID blas = gpu_job_blas[uint64_t(src) * RenderRaytracing::MM_RECORD_LEVELS + l];
			p.job_blas[uint64_t(dst) * RenderRaytracing::MM_RECORD_LEVELS + l] = blas;
			p.ref_blas(blas);
		}
	}
	if (job_count > 0) {
		// The moved jobs were the last ones queued: every record after p_mark is this instance's.
		rt.mm_record_jobs.resize(p_mark.jobs);
		rt.mm_record_job_buffers.resize(p_mark.jobs);
		gpu_job_blas.resize(uint64_t(p_mark.jobs) * RenderRaytracing::MM_RECORD_LEVELS);
		rt.cage_record_count -= job_records;
	}

	// Tet cage jobs (stage C4): moved into the slot the same way, entry_base made a persistent row (modulo 2^32, as
	// the cage pass masks to 24 bits). Queued again by RenderRaytracing::_persistent_queue_jobs(), so this frame's
	// level counts and level keys are taken back too.
	const uint32_t cage_count = rt.cage_jobs.size() - p_mark.cage_jobs;
	ERR_FAIL_COND(cage_job_infos.size() != rt.cage_jobs.size());
	if (RTPersistentInstances::place(slot.cage_jobs, cage_count, p.cage_jobs_end, p.garbage)) {
		p.cage_jobs.resize(p.cage_jobs_end);
		p.cage_infos.resize(p.cage_jobs_end);
	}
	uint32_t cage_records = 0;
	for (uint32_t i = 0; i < cage_count; i++) {
		const uint32_t src = p_mark.cage_jobs + i;
		const uint32_t dst = slot.cage_jobs.begin + i;
		RenderRaytracing::CageJob job = rt.cage_jobs[src];
		cage_records += job.record_count;
		const uint32_t level = MIN(job.level, 3u);
		rt.cage_jobs_by_level[level]--;
		rt.cage_records_by_level[level] -= job.record_count;
		rt.cage_off_view_jobs_by_level[level] -= cage_job_infos[src].scale != 1.0f ? 1 : 0;
		if (!job.persistent_rows) {
			job.entry_base = row_base + (job.entry_base - p_mark.rows);
		}
		job.partition = UINT32_MAX;
		p.cage_jobs[dst] = job;
		RTPersistentInstances::CageJobInfo &info = p.cage_infos[dst];
		info = cage_job_infos[src];
		info.owner = index;
		info.live = true;
		p.cage_job_by_key[info.key] = dst;
	}
	if (RTPersistentInstances::place(slot.blocks, slot_blocks.size(), p.block_refs_end, p.garbage)) {
		p.block_refs.resize(p.block_refs_end);
	}
	for (uint32_t i = 0; i < slot_blocks.size(); i++) {
		p.block_refs[slot.blocks.begin + i] = slot_blocks[i];
		p.row_blocks[slot_blocks[i]].refs++;
	}
	slot_blocks.clear();
	if (cage_count > 0) {
		rt.cage_jobs.resize(p_mark.cage_jobs);
		rt.cage_job_keys.resize(p_mark.cage_jobs);
		rt.cage_job_scales.resize(p_mark.cage_jobs);
		cage_job_infos.resize(p_mark.cage_jobs);
		rt.cage_record_count -= cage_records;
	}
	slot.cage_mask = p_cage_mask;
	slot.rest_merged_mask = 0;
	if (p_rest_mask != 0) {
		uint32_t ordinal = 0;
		for (const SurfaceCache *surf = p_inst.surface_caches; surf && ordinal < 32; surf = surf->next, ordinal++) {
			for (const RTPersistentInstances::MergedInfo &info : merged_infos) {
				if (info.surf == surf && (p_rest_mask & (1u << ordinal))) {
					slot.rest_merged_mask |= 1u << ordinal;
				}
			}
		}
	}

	if (RTPersistentInstances::place(slot.merged, merged_infos.size(), p.merged_end, p.garbage)) {
		p.merged.resize(p.merged_end);
	}
	uint16_t merged_flags = merged_infos.is_empty() ? 0 : RTPersistentInstances::SLOT_MERGED;
	for (uint32_t i = 0; i < merged_infos.size(); i++) {
		RTPersistentInstances::MergedInfo &info = p.merged[slot.merged.begin + i];
		info = merged_infos[i];
		info.tlas += slot.tlas.begin;
		info.row += row_base;
		merged_flags |= info.captured ? RTPersistentInstances::SLOT_CAPTURED : 0;
	}
	merged_infos.clear();

	if (RTPersistentInstances::place(slot.parts, part_infos.size(), p.parts_end, p.garbage)) {
		p.parts.resize(p.parts_end);
		p.part_records.resize(p.parts_end);
	}
	for (uint32_t i = 0; i < part_infos.size(); i++) {
		const PartInfo &info = part_infos[i];
		const PendingMMSurface &pending = pending_mm_surfaces[info.pending_index];
		const uint32_t dst = slot.parts.begin + i;
		RTPersistentInstances::PartEntry &entry = p.parts[dst];
		entry.surf = pending.mm_surf;
		entry.tlas = slot.tlas.begin + info.tlas;
		entry.row = row_base + info.row;
		const uint32_t merge_index = p.part_merge(_part_merge_key(pending));
		p.update_part_merge(merge_index, part_geometries[info.pending_index], p.tlas[entry.tlas].blas);
		RTPersistentInstances::PartMerge &merge = p.part_merges[merge_index];
		merge.source = pending.source;
		merge.mesh_surface = pending.mesh_surface;
		merge.surface_key = pending.surface_key;
		merge.surface_counter = pending.surface_counter;
		merge.material_flags = pending.material_flags;
		merge.instance_alpha = pending.instance_alpha;
		merge.lod = pending.bake.lod;
		merge.record_scale = pending.bake.record_scale;
		merge.merged = rt._shared_merged_mm_handle(pending.source, pending.surface_key);
		merge.leader = dst;
		merge.refs++;
		entry.merge = merge_index;
		entry.group = pending.ray_planes ? 0u : pending.assembly_group;
		entry.record = info.record;
		entry.plant = UINT32_MAX;
		p.plant_groups.insert(entry.group);
		// Its records move to the slot's own; a buffer that must grow gives every entry its new address (upload_part_records()).
		p.part_records[dst] = info.records;
		p.dirty_parts.push_back(dst);
		p.rows[entry.row].instance_data_address = p.part_records_address + uint64_t(dst) * sizeof(RTAssemblyRecords);
	}
	if (!part_infos.is_empty()) {
		state->assembly_records.resize(p_mark.assembly_records);
	}
	part_infos.clear();

	const uint32_t emissive_count = rt.emissive_candidates.size() - p_mark.emissive;
	if (emissive_count > 0) {
		LocalVector<RenderRaytracing::RTEmissiveCandidate> &candidates = p.emissive[index];
		candidates.resize(emissive_count);
		for (uint32_t i = 0; i < emissive_count; i++) {
			candidates[i] = rt.emissive_candidates[p_mark.emissive + i];
			candidates[i].geometry_idx = row_base + (candidates[i].geometry_idx - p_mark.rows);
		}
	} else if (slot.emissive) {
		p.emissive.erase(index);
	}
	slot.emissive = emissive_count > 0;
	slot.instances = tlas_instance_count - p_mark.instances;
	slot.primitives = tlas_primitive_count - p_mark.primitives;
	p.enabled_instances += slot.instances;
	p.enabled_primitives += slot.primitives;
	p.written_instances += slot.instances;
	p.written_primitives += slot.primitives;

	tlas.truncate(p_mark.tlas);
	transparent.truncate(p_mark.transparent);
	// The slot holds the mesh buffers its rows read while it keeps them (no per-frame row marks them any more).
	p.hold_slot_buffers(index, Span<const RID>(rt.row_buffer_rids.ptr() + p_mark.buffer_rids, rt.row_buffer_rids.size() - p_mark.buffer_rids));
	rt.geometry_data.resize(p_mark.rows);
	rt.motion_indices.resize(p_mark.rows);
	rt.geometry_material_slots.resize(p_mark.rows);
	rt.emissive_candidates.resize(p_mark.emissive);
	rt.row_buffer_rids.resize(p_mark.buffer_rids);

	// A slot written with motion is written again next frame, which has none once the instance stops.
	// A slot of rested stand-ins is kept only while they stay rested (RenderRaytracing::slot_rests_hold()).
	p.flags[index] = RTPersistentInstances::SLOT_STATIC | RTPersistentInstances::SLOT_ENABLED |
			(!moved ? 0 : (p_slot_flags & RTPersistentInstances::SLOT_PLAIN) ? RTPersistentInstances::SLOT_MOVED
																			 : RTPersistentInstances::SLOT_REWRITE) |
			(p_rest_mask ? RTPersistentInstances::SLOT_RESTS : 0) | merged_flags | p_slot_flags;
	slot.rest_mask = p_rest_mask;
	p.generations[index] = p_inst.rt_generation;
	p.state_generations[index] = p_inst.rt_state_generation;
	p.lod_keep[index] = Vector4(lod_camera.x, lod_camera.y, lod_camera.z, record_lod_margin);
	record_lod_margin = Math::INF;
	p.stamps[index] = p.build;
	p.mesh_checks[index] = p.mesh_now; // As the frame opened: what changed since is looked at next frame.
	p.enabled++;
	p.stamped++;
}

void RTTlasBuilder::add_multimesh_surfaces() {
	uint64_t mm_t = rt_mm_now();
	const auto mm_phase = [&](uint32_t p_phase) {
		const uint64_t now = rt_mm_now();
		rt_mm_us[p_phase] += now - mm_t;
		mm_t = now;
	};
	_regather_kept_planes();
	_upload_merge_billboards();
	// Far planes of assemblies whose parts are captured: those parts trace every owner record they capture already,
	// every one unless split by owner record (step 7c), where the planes keep the resting records.
	uint32_t planes_instance = 0;
	for (uint32_t p = 0; p < pending_mm_surfaces.size(); p++) {
		PendingMMSurface &pending = pending_mm_surfaces[p];
		const RenderRaytracing::RecordSplit *const *held = pending.ray_planes ? captured_assemblies.getptr(pending.assembly_group) : nullptr;
		if (!held) {
			continue;
		}
		while (planes_instance < mm_instances.size() && mm_instances[planes_instance].end <= p) {
			planes_instance++;
		}
		if (planes_instance < mm_instances.size()) {
			mm_instances[planes_instance].persistable = false; // Its records follow the capture's.
			mm_instances[planes_instance].refusal = uint8_t(MM_CAPTURED);
		}
		if (pending.aggregate) {
			// Its plants trace one entry each again, of which the filter below keeps the resting ones.
			pending.aggregate = false;
			pending.source = pending.aggregate_part_source;
			pending.owner_records = pending.aggregate_owner_records;
			pending.assembly_parts = pending.aggregate_assembly_parts;
		}
		// The records the parts' capture holds (a plant's parts are captured in the same frame).
		const RenderRaytracing::RecordSplit *split = *held;
		if (!split || pending.owner_count == UINT32_MAX) {
			pending.owner_count = 0;
			continue;
		}
		uint32_t kept = 0;
		for (uint32_t e = 0; e < pending.owner_count; e++) {
			const uint32_t r = owner_record_lists[pending.owner_first + e];
			if (r < split->rests.size() && split->rests[r]) {
				owner_record_lists[pending.owner_first + kept++] = r;
			}
		}
		pending.owner_count = kept;
	}
	LocalVector<uint32_t> kept_infos;
	const uint32_t first_kept = pending_mm_surfaces.size();
	_refresh_kept_merged(kept_infos);
	LocalVector<uint32_t> kept_merges;
	const uint32_t first_kept_merge = pending_mm_surfaces.size();
	_refresh_kept_parts(kept_merges);
	part_geometries.resize(first_kept);
	LocalVector<MergedJob> &jobs = merged_jobs;
	_resolve_merged_jobs(jobs);
	_reserve_assembly_records();

	mm_phase(0);
	LocalVector<MMFallback> diced; // Captured merged surfaces, whose records diced on their own are added after the list.
	// Per instance of mm_instances, its first fallback; the instance stays persistable only if every surface expands.
	LocalVector<uint32_t> first_fallback;
	first_fallback.resize(mm_instances.size());
	// Merged surfaces a slot can hold, by instance as the fallbacks: entered with those, so a slot's entries follow each other.
	LocalVector<DeferredMerged> deferred;
	LocalVector<uint32_t> first_deferred;
	first_deferred.resize(mm_instances.size());
	const RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	for (uint32_t m = 0; m < mm_instances.size(); m++) {
		MMInstanceSurfaces &surfaces = mm_instances[m];
		first_fallback[m] = fallbacks.size();
		first_deferred[m] = deferred.size();
		for (uint32_t i = surfaces.begin; i < surfaces.end; i++) {
			const PendingMMSurface &pending = pending_mm_surfaces[i];
			MMInstanceData instance_data;
			if (!_resolve_instance_data(pending.source, instance_data)) {
				surfaces.persistable = false;
				surfaces.refusal = surfaces.refusal ? surfaces.refusal : uint8_t(MM_NO_INSTANCE_DATA);
				continue;
			}
			const bool keeps_parts = _keeps_parts(pending);
			const uint32_t waiting = rt.build_budget.get_waiting();
			if (surfaces.persistable && jobs[i].entry && (keeps_parts || _keeps_merged(pending))) {
				const DirtyMark mark = _dirty_mark();
				RTSurfaceData baked;
				if (_bake_merged(pending, jobs[i], compute_list, baked)) {
					DeferredMerged entry;
					entry.pending_index = i;
					entry.blas = baked.blas;
					if (keeps_parts) {
						_parts_geometry(pending, instance_data, baked, entry.geometry, entry.sources);
						part_geometries[i] = entry.geometry;
					} else {
						_merged_geometry(pending, instance_data, baked, entry.geometry, entry.sources);
					}
					_record_stats(mark, 0, 0, entry.geometry.primitive_count);
					deferred.push_back(entry);
					continue;
				}
			}
			const bool merged = rt.build_budget.get_waiting() == waiting && _add_merged_mm_surface(pending, jobs[i], instance_data, compute_list);
			if (rt.build_budget.get_waiting() != waiting) {
				// Its merge waits for memory: left out until then, not entered copy by copy.
				surfaces.persistable = false;
				surfaces.refusal = surfaces.refusal ? surfaces.refusal : uint8_t(MM_EXPANSION_INCOMPLETE);
				continue;
			}
			if (merged && pending.bake.captured) {
				diced.push_back({ i, instance_data });
			}
			if (!merged && !pending.source.particles && !pending.bake.captured && !pending.owner_records.is_valid()) {
				fallbacks.push_back({ i, instance_data });
			} else {
				surfaces.persistable = false;
				surfaces.refusal = surfaces.refusal ? surfaces.refusal : uint8_t(MM_MERGED);
				if (rt_row_stats()) {
					uint32_t kind = 0;
					if (pending.source.particles) {
						kind = 5;
					} else if (pending.owner_records.is_valid()) {
						kind = 4;
					} else if (pending.bake.captured) {
						kind = pending.assembly_parts != 0 ? 3 : (pending.record_split ? 2 : 1);
					} else if (pending.bake.billboard_index != UINT32_MAX) {
						kind = 6;
					}
					rt_merge_kinds[kind]++;
				}
			}
		}
	}
	_bake_kept_merged(kept_infos, first_kept, jobs, compute_list);
	_bake_kept_parts(kept_merges, first_kept_merge, jobs, compute_list);
	// process_surface updates and copies buffers, which RD forbids inside a compute list.
	RD::get_singleton()->compute_list_end();
	rt.flush_merged_capture_copies();
	mm_phase(1);
	for (const MMFallback &d : diced) {
		_add_dice_records(pending_mm_surfaces[d.pending_index], d.instance_data);
	}
	mm_phase(2);
	_update_rest_sets_ready();
	mm_phase(3);

	for (uint32_t m = 0; m < mm_instances.size(); m++) {
		const MMInstanceSurfaces &surfaces = mm_instances[m];
		const uint32_t end = m + 1 < mm_instances.size() ? first_fallback[m + 1] : fallbacks.size();
		const bool keep = persistent && surfaces.persistable && !_persistent_listed_twice(*surfaces.inst);
		const RTPersistentInstances::Mark mark = keep ? _persistent_mark() : RTPersistentInstances::Mark();
		record_lod_margin = surfaces.lod_margin;
		expanded_on_gpu = false;
		gpu_job_provisional = false;
		storing_slot = keep;
		slot_blocks.clear();
		cage_pending_seen = false;
		uint32_t cage_mask = 0;
		bool cage_unheld = false;
		bool complete = true;
		const uint32_t waiting = rt.build_budget.get_waiting();
		merged_infos.clear();
		part_infos.clear();
		copy_places.clear();
		const uint32_t deferred_end = m + 1 < mm_instances.size() ? first_deferred[m + 1] : deferred.size();
		for (uint32_t d = first_deferred[m]; d < deferred_end; d++) {
			const PendingMMSurface &pending = pending_mm_surfaces[deferred[d].pending_index];
			if (pending.owner_records.is_valid()) {
				_enter_owner_records(pending, deferred[d].geometry, deferred[d].sources, deferred[d].blas, deferred[d].pending_index, &mark);
			} else {
				_push_deferred_merged(deferred[d], mark);
			}
		}
		for (uint32_t f = first_fallback[m]; f < end; f++) {
			const PendingMMSurface &fallback = pending_mm_surfaces[fallbacks[f].pending_index];
			const uint32_t gpu_before = gpu_expands;
			const uint32_t cage_jobs_before = rt.cage_jobs.size();
			_set_build_distance(fallback.aabb);
			complete = _add_expanded_mm_surface(fallback, fallbacks[f].instance_data) && complete;
			if (keep && rt.cage_jobs.size() != cage_jobs_before) {
				// An animated cage: the slot holds while its corners are captured (RenderRaytracing::slot_rests_hold()).
				uint32_t ordinal = 0;
				for (const SurfaceCache *surf = surfaces.inst->surface_caches; surf && surf != fallback.mm_surf; surf = surf->next) {
					ordinal++;
				}
				if (ordinal < 32 && (surfaces.rest_mask & (1u << ordinal))) {
					cage_mask |= 1u << ordinal;
				} else {
					cage_unheld = true; // Not a rested stand-in: nothing tells when its corners stop being captured.
				}
			}
			const uint32_t kind = fallback.rest_variants ? 4 : (gpu_expands != gpu_before ? 5 : 6);
			mm_phase(kind);
			rt_mm_calls[kind]++;
			rt_mm_copies[kind] += fallback.source.count;
		}
		storing_slot = false;
		complete = complete && rt.build_budget.get_waiting() == waiting; // Another level stands in for one that waits.
		// Copies written on the GPU keep their jobs in the slot (stage C), queued again each frame as stored; not while
		// a job stands in for a level not built yet. Tet cage jobs too (C4), their corners and levels patched at queue.
		uint8_t refusal = surfaces.refusal;
		if (!refusal && !keep) {
			refusal = MM_NO_SLOT;
		}
		if (!refusal && cage_unheld) {
			refusal = MM_CAGE_JOBS;
		}
		if (!refusal && cage_pending_seen) {
			// The copies trace the plain mesh until the cage lands, then the cage (as rigid copies, or animated ones):
			// the keep test can't see the cage land, so the slot waits for it.
			refusal = MM_CAGE_PENDING;
		}
		if (!refusal && !complete) {
			refusal = MM_EXPANSION_INCOMPLETE;
		}
		if (!refusal && expanded_on_gpu && gpu_job_provisional) {
			refusal = MM_GPU_JOB_PROVISIONAL;
		}
		complete = complete && !cage_unheld && !cage_pending_seen && !(expanded_on_gpu && gpu_job_provisional);
		if (keep && complete) {
			_persistent_store(*surfaces.inst, mark, surfaces.rest_mask, cage_mask, surfaces.slot_flags | _copies_flags(*surfaces.inst, mark, surfaces.rest_mask));
		} else if (persistent && !_persistent_listed_twice(*surfaces.inst)) {
			persistent->free_slot(surfaces.inst->rt_index);
		}
		if (rt_row_stats()) {
			rt_mm_refusals[MIN(keep && complete ? uint32_t(MM_STORED) : uint32_t(refusal), RT_MM_REFUSALS - 1)]++;
		}
		mm_phase(7);
	}
	if (!state->assembly_records.is_empty()) {
		RD::get_singleton()->buffer_update(state->assembly_records_buffer, 0, state->assembly_records.size() * sizeof(RTAssemblyRecords), state->assembly_records.ptr());
	}
	if (persistent) {
		persistent->upload_part_records();
	}
}

void RTTlasBuilder::finish() {
	tlas_instance_count -= MIN(rt.plant_instances_saved, tlas_instance_count); // Entered as parts, traced as plants.
	if (persistent) {
		// Slots kept this frame: enabled ones not written this frame, after RenderRaytracing::_persistent_finish's sweep.
		tlas_instance_count += uint32_t(persistent->enabled_instances - persistent->written_instances);
		tlas_primitive_count += uint32_t(persistent->enabled_primitives - persistent->written_primitives);
		// BERLENGA_PERSISTENT_STATS=1: what the slots kept and wrote this frame.
		static const bool persistent_stats = OS::get_singleton()->get_environment("BERLENGA_PERSISTENT_STATS").to_int() != 0;
		if (persistent_stats) {
			print_line(vformat("RT_PERSISTENT enabled_instances=%d written_instances=%d enabled_primitives=%d written_primitives=%d", persistent->enabled_instances, persistent->written_instances, persistent->enabled_primitives, persistent->written_primitives));
		}
	}
	if (collect_render_info) {
		int *visible_info = render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE];
		visible_info[RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += tlas_instance_count;
		visible_info[RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += tlas_primitive_count;
		visible_info[RSE::VIEWPORT_RENDER_INFO_RT_TLAS_INSTANCES] += tlas_instance_count;
		visible_info[RSE::VIEWPORT_RENDER_INFO_RT_BLAS_BUILDS] += rt_blas_builds;
		visible_info[RSE::VIEWPORT_RENDER_INFO_RT_BLAS_REFITS] += rt_blas_refits;
		visible_info[RSE::VIEWPORT_RENDER_INFO_RT_TRIANGLES_BUILT] += rt_triangles_built;
		visible_info[RSE::VIEWPORT_RENDER_INFO_RT_TRIANGLES_REFIT] += rt_triangles_refit;
		visible_info[RSE::VIEWPORT_RENDER_INFO_RT_PENDING_SURFACES] += pending_surface_count;
		for (const RTCaptureRequest &capture : captures) {
			if (capture.committed) {
				visible_info[RSE::VIEWPORT_RENDER_INFO_RT_CAPTURED_MESHES] += 1;
				visible_info[RSE::VIEWPORT_RENDER_INFO_RT_CAPTURED_VERTICES] += int(capture.layout.point_count());
			}
		}
	}
	pending_surface_count += rt.build_budget.get_waiting();
	if (pending_surface_count > 0) {
		rt._flag_not_ready(RSE::RENDERING_NOT_READY_RT_PENDING_SURFACES);
	}
	rt.mem_stats_pending_surfaces += pending_surface_count;
	rt.note_trace_content(tlas_primitive_count, tlas_instance_count);
}

// Collected from every light this frame so instance masks and light shadow_ray_masks agree (see RTShadowGroupTable).
void RTTlasBuilder::_register_shadow_groups() {
	state->shadow_groups.reset();
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	const PagedArray<RID> *light_lists[] = { render_data->lights, render_data->rt_lights };
	for (const PagedArray<RID> *lights : light_lists) {
		if (!lights) {
			continue;
		}
		for (uint32_t li = 0; li < (uint32_t)lights->size(); li++) {
			state->shadow_groups.register_caster_mask(light_storage->light_get_shadow_caster_mask(light_storage->light_instance_get_base_light((*lights)[li])));
		}
	}
}

RTTlasBuilder::InstanceMasks RTTlasBuilder::_instance_masks(const Instance &p_inst) const {
	InstanceMasks masks;
	masks.camera_visible = (p_inst.layer_mask & ctx.camera_visible_layers) != 0 && !p_inst.rt_shadows_only;
	masks.opaque = masks.camera_visible ? uint8_t(RT_VIS_BIT) : uint8_t(0);
	if (_casts_self_shadow(p_inst)) {
		masks.shadow = state->shadow_groups.self_shadow_bits_for_layers(p_inst.layer_mask);
	} else if (p_inst.rt_shadow_caster) {
		masks.shadow = state->shadow_groups.group_bits_for_layers(p_inst.layer_mask);
	}
	masks.opaque |= masks.shadow;
	if (p_inst.rt_rest_variant_source) {
		// A rest variant (hidden, layers 0): gathered for its capture and BLAS only, never traced itself.
		masks.camera_visible = true;
		masks.opaque = uint8_t(RT_VIS_BIT);
		masks.shadow = 0;
	}
	return masks;
}

// Procedural instances are traced through intersection shaders against their AABB BLAS.
void RTTlasBuilder::_add_procedural_instance(const Instance &p_inst, const InstanceMasks &p_masks) {
	// Intersection code comes from ShaderMaterial on material_override.
	const RID material_rid = p_inst.data->material_override;
	if (!material_rid.is_valid()) {
		return;
	}
	const uint32_t shader_id = material_storage->material_get_shader_id(material_rid);
	if (shader_id == 0) {
		return;
	}
	const uint32_t hg_index = rt_shader->register_procedural_shader(shader_id, material_rid);
	if (hg_index == 0) {
		return;
	}
	if (!rt_shader->is_hg_ready_in_bundle(hg_index, ctx.rt_flags)) {
		pending_surface_count++;
		return;
	}

	RTProceduralState *ps = p_inst.rt_procedural;
	if (ps->dirty) {
		const DirtyMark mark = _dirty_mark();
		rt.update_procedural_blas(ps, dirty_blas_list);
		ps->dirty = false;
		_record_stats(mark, 0, 0, 0);
	}
	if (!ps->blas.is_valid() || p_masks.opaque == 0) {
		return;
	}

	rt.tlas_instances.blass.push_back(ps->blas);
	rt.tlas_instances.transforms.push_back(p_inst.transform);
	rt.tlas_instances.bounds.push_back(p_inst.transformed_aabb);
	rt.tlas_instances.sbt_offsets.push_back(hg_index);

	RT_GeometryData geom = {};
	geom.flags = RT_GEOM_FLAG_PROCEDURAL | _self_shadowing_flag(p_masks.opaque);
	geom.vertex_buffer_address = ps->gpu_buffer_address;
	geom.normal_byte_offset = RT_OFFSET_NONE;
	geom.tangent_byte_offset = RT_OFFSET_NONE;
	geom.uv_byte_offset = RT_OFFSET_NONE;
	geom.uv2_byte_offset = RT_OFFSET_NONE;
	geom.color_byte_offset = RT_OFFSET_NONE;
	geom.aabb_size_x = (float)ps->culling_aabb.size.x;
	geom.aabb_size_y = (float)ps->culling_aabb.size.y;
	geom.aabb_size_z = (float)ps->culling_aabb.size.z;
	geom.layers = p_inst.layer_mask;
	geom.instance_uniforms_ofs = uint32_t(p_inst.shader_uniforms_offset);
	const RTMaterialData *mat_data = rt.process_material(material_rid, material_storage->material_get_rt_invalidation_counter(material_rid));
	_rt_set_entry_material(geom, mat_data, 0, 1.0f);
	rt.geometry_data.push_back(geom);
	if (persistent) {
		rt.geometry_material_slots.push_back(UINT32_MAX);
	}
	RT_VALIDATE(RTGeometrySources sources; sources.vertex = ps->gpu_buffer; rt.geometry_sources.push_back(sources));
	rt.tlas_instances.custom_indices.push_back(rt.geometry_data.size() - 1);
	rt.motion_indices.push_back(_moved(p_inst) ? _push_motion_transform(_prev_transform(p_inst)) : -1);

	// Procedural instances disable triangle culling and are opaque.
	const uint32_t inst_flags = RD::ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT |
			RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT;
	rt.tlas_instances.flags.push_back(inst_flags);
	rt.tlas_instances.masks.push_back(p_masks.opaque);
}

// Resolves materials and warms data caches; compute dispatches and TLAS assembly happen in add_multimesh_surfaces.
bool RTTlasBuilder::_gather_mm_surfaces(const Instance &p_inst, const InstanceMasks &p_masks) {
	const bool is_particles = p_inst.data->base_type == RSE::INSTANCE_PARTICLES;
	bool single_owner_planes = false;
	if (p_inst.assembly_single_owner && p_inst.assembly_owner_mesh.is_valid() && !_single_owner_traces(p_inst, single_owner_planes)) {
		return !single_owner_planes; // The planes or the other parts trace this assembly.
	}
	RTInstanceSource source;
	if (!_rt_instance_source(p_inst.data->base_type, p_inst.data->base, source)) {
		_refuse_mm(MM_SOURCE);
		return false;
	}
	// A mesh part under the base's records (RenderingServer.mesh_set_parts): its source is the part MultiMesh, merged
	// into one BLAS shared by every owner, entered once per owner record (_add_merged_mm_surface()). While its vertex()
	// is captured (wind), the capture holds every owner record's part records in the instance's space instead: one
	// merged BLAS over records x part records, entered once, like any captured MultiMesh.
	const uint32_t assembly_parts = p_inst.assembly & RenderForwardClustered::ASSEMBLY_PART_COUNT_MASK;
	const bool under_records = !is_particles && p_inst.assembly_part.is_valid() && assembly_parts != 0;
	const RTInstanceSource owner_source = source;
	if (under_records && !_rt_multimesh_source(p_inst.assembly_part, source)) {
		_refuse_mm(MM_SOURCE);
		return false;
	}
	bool persistable = !is_particles && !single_owner_planes; // Planes or parts: chosen per frame.
	if (is_particles) {
		_refuse_mm(MM_PARTICLES);
	} else if (source.prev_offset != source.current_offset || owner_source.prev_offset != owner_source.current_offset) {
		// Kept, their count changing by the frame would also leave ranges behind until every slot is written again.
		persistable = false;
		_refuse_mm(MM_RECORDS_MOVED);
	}
	// The CPU mirror of the records is only read for expanded surfaces (one TLAS entry per record, or a merge that
	// falls back to them); captured ones (vertex() captured: grass, plants in wind) read the GPU buffer only. It is
	// filled below, here in the gather (a first access reads the GPU buffer back, safe now), only when some surface
	// may expand: a GPU-written MultiMesh whose surfaces are all captured never gets a CPU copy.
	bool needs_cpu_records = false;

	// World-space particle records are drawn without the node transform.
	const Transform3D node_transform = source.world_space ? Transform3D() : p_inst.transform;
	const Transform3D prev_node_transform = source.world_space ? Transform3D() : _prev_transform(p_inst);
	const bool transform_moved = !source.world_space && _moved(p_inst);

	// Particle surface indices restart for every draw pass mesh, so they are keyed by list position.
	uint32_t surface_ordinal = 0;
	for (const SurfaceCache *mm_surf = p_inst.surface_caches; mm_surf; mm_surf = mm_surf->next, surface_ordinal++) {
		const ShaderData::RTBlendClass blend_class = _blend_class(mm_surf->shader, _instance_alpha(p_inst));
		const bool transparent = blend_class != ShaderData::RT_BLEND_OPAQUE;
		const uint8_t tlas_mask = p_masks.for_surface(transparent);
		if (tlas_mask == 0 || !mm_surf->rt_base_pass) {
			continue;
		}

		RTMaterialData *mat_data = rt._surface_material(mm_surf);
		if (!_hit_group_ready(mat_data)) {
			pending_surface_count++;
			persistable = false;
			_refuse_mm(MM_HIT_GROUP_PENDING);
			continue;
		}

		PendingMMSurface pending;
		const bool uses_trails = (mm_surf->flags & SurfaceCache::FLAG_USES_PARTICLE_TRAILS) && source.trail_steps > 1;
		const bool captured = rt._resolve_captured_mm(mm_surf, captures, pending.capture_entry, pending.capture_action, pending.bake);
		// Trail ribbons are only shaped by the vertex shader, so they can't be traced from mesh vertices. Rigged plants
		// can, in their bind pose: a MultiMesh of them split by plant (step 7e) whose plants all rest has no capture.
		// A plain captured MultiMesh keeps its slot, its merged BLAS refitted from there (stage C3).
		const bool keeps_capture = captured && !uses_trails && !is_particles && !under_records && !transparent;
		persistable = persistable && (!captured || keeps_capture) && !uses_trails;
		if ((captured && !keeps_capture) || uses_trails) {
			_refuse_mm(captured ? MM_CAPTURED : MM_TRAILS);
		}
		const RenderRaytracing::RecordSplit *all_rested = uses_trails && !captured && !is_particles && !under_records ? rt.record_split(p_inst.data->base) : nullptr;
		if (all_rested && !all_rested->captured.is_empty()) {
			all_rested = nullptr; // Its capture is on its way: pending, as any.
		}
		if (uses_trails && !captured && !all_rested) {
			if (RenderRaytracing::is_capture_surface(mm_surf, RenderRaytracing::read_capture_mode())) {
				pending_surface_count++;
			} else {
				WARN_PRINT_ONCE("Path tracing skips particle trails while their vertex capture is disabled (vertex_capture_mode or rt_vertex_static).");
			}
			continue;
		}
		// A surface whose vertex() is captured but has no capture yet (its first one waits for the dynamic budget) is
		// left out until it has one: its bare mesh can be far from what vertex() makes of it (a grass blade's mesh is a
		// unit strip that the shader bends into a blade), and a missing surface for a frame is better than a wrong one.
		if (!captured && !all_rested && !is_particles && !under_records && RenderRaytracing::is_capture_surface(mm_surf, RenderRaytracing::read_capture_mode())) {
			// rt_vertex_far_rest past the rest distance: its rest mesh is a true stand-in, out of view for good and in
			// view until its first capture comes (so a plant turning into view never drops out for a frame). In view it
			// still counts as pending, so stills wait for its capture.
			const bool rests = rt.is_rest_surface(mm_surf, true);
			if (!rests) {
				persistable = false;
				_refuse_mm(MM_WAITS_CAPTURE);
				pending_surface_count++;
				if (!rt.is_rest_surface(mm_surf, false)) {
					continue;
				}
			}
			// Rested on its rest variants (is_rest_surface() waits until they and its records are there).
			pending.rest_variants = mm_surf->shader->rt_capture.rest_variants && !mm_surf->shader->rt_capture.far_rest;
			if (pending.rest_variants) {
				// Its jobs read this frame's variant and tile tables (_add_rest_variant_records): not kept by a slot yet.
				persistable = false;
				_refuse_mm(MM_REST_VARIANTS);
			} else if (rests && surface_ordinal < 32) {
				// A rested stand-in: the slot keeps it while the surface stays rested and uncaptured
				// (RenderRaytracing::slot_rests_hold(), checked before the gather like the slot's LOD sphere).
				gather_rest_mask |= 1u << surface_ordinal;
			} else if (rests) {
				persistable = false;
				_refuse_mm(MM_WAITS_CAPTURE);
			}
		}
		pending.source = _rt_drawn_instances(source, uses_trails);
		// The parts each record draws in the path tracer: thinned at the part's level of detail (RenderRaytracing::assembly_parts()).
		const uint32_t kept_parts = under_records ? RenderRaytracing::assembly_parts(&p_inst, mm_surf, ctx.lod) : 0u;
		// Captured, split by owner record (plant-assemblies.md step 7c): the capture holds the records that keep it,
		// and the others rest on the rested levels below.
		// Or, of a MultiMesh of rigged plants (step 7e), the plants that keep it; the others are traced rigid below.
		const bool bone_split = !under_records && !is_particles && uses_trails && (captured || all_rested);
		const RenderRaytracing::RecordSplit *split = (under_records && captured && rt._rests_far(mm_surf)) || bone_split ? rt.record_split(p_inst.data->base) : nullptr;
		if (split && captured) {
			// The records its capture holds, which may be last set's until the new set's capture is recorded; null:
			// it holds them all.
			split = rt.held_record_split(pending.capture_entry);
		}
		if (bone_split && split) {
			pending.source.count = split->captured.size();
		}
		if (under_records && captured) {
			// The capture's instances: owner record r's kept part record p at r x kept + p. Their colour and custom
			// data come from the entry's RTAssemblyRecords, not per instance.
			pending.source = _rt_drawn_instances(owner_source, false);
			pending.source.count = (split ? split->captured.size() : pending.source.count) * kept_parts;
			pending.source.color_offset = UINT32_MAX;
			pending.source.custom_offset = UINT32_MAX;
		}
		pending.record_split = split;
		pending.mm_surf = mm_surf;
		pending.mesh_surface = mm_surf->surface;
		pending.surface_key = is_particles ? surface_ordinal : mm_surf->surface_index;
		pending.surface_counter = mesh_storage->mesh_surface_get_rt_invalidation_counter(mm_surf->surface);
		pending.instance_transform = node_transform;
		pending.prev_instance_transform = prev_node_transform;
		pending.transform_moved = transform_moved;
		pending.raster_mirror = p_inst.mirror;
		pending.aabb = p_inst.transformed_aabb;
		pending.bake.lod = _mm_surface_lod(p_inst, mm_surf);
		pending.lod_bias = p_inst.lod_bias;
		pending.blas_update = rt_resolve_blas_update(p_inst.rt_blas_update, mm_surf->shader->rt_blas_update);
		pending.mat_data = mat_data;
		const RID material = rt._surface_material_rid(mm_surf);
		pending.material_slot = material.is_valid() ? RenderRaytracing::get_rid_index(material) : UINT32_MAX;
		_fill_surface_key(mm_surf->shader, mat_data, blend_class, tlas_mask, pending.key, pending.material_flags);
		pending.transparent = transparent;
		pending.layer_mask = p_inst.layer_mask;
		pending.owner_records = under_records && !captured ? p_inst.data->base : RID();
		if (under_records) {
			pending.assembly_owner = owner_source;
			pending.assembly_part = source;
			pending.assembly_parts = captured ? kept_parts : assembly_parts;
			pending.assembly_group = p_inst.assembly_group;
			if (captured && p_inst.assembly_group != 0) {
				captured_assemblies.insert(p_inst.assembly_group, split);
			}
		}
		pending.instance_uniforms_ofs = uint32_t(p_inst.shader_uniforms_offset);
		pending.instance_alpha = _instance_alpha(p_inst);
		// A merged MultiMesh carries its source surface's opacity micromap (_build_merged_mm_blas()); one that expands
		// takes the surface's own micromap BLAS (_add_expanded_mm_surface()).
		if (rt.omm_enabled && !is_particles) {
			pending.bake.omm = rt._omm_built(mm_surf, pending.surface_counter, mat_data, pending.material_flags, pending.instance_alpha);
		}
		// Captured positions already include the billboard.
		if (!captured && mm_surf->shader && mm_surf->shader->billboard.is_camera_dependent()) {
			persistable = false;
			_refuse_mm(MM_BILLBOARD);
			pending.billboard = mm_surf->shader->billboard;
			pending.billboard_key = RTMMSurfaceKey{ source.base.get_id(), uint64_t(uintptr_t(&p_inst)), pending.surface_key };
			pending.bake.billboard_index = state->merge_billboards.size();
			state->merge_billboards.push_back(_rt_merge_billboard_params(pending.billboard, source.custom_offset, node_transform, billboard_camera));
			pending.bake.prev_billboard_index = state->merge_billboards.size();
			state->merge_billboards.push_back(_rt_merge_billboard_params(pending.billboard, source.custom_offset, prev_node_transform, prev_billboard_camera));
		}
		pending.bake.bake_motion = rt_material_can_own_velocity(pending.material_flags, _rt_dominant_layer_alpha()) &&
				(captured || source.prev_offset != source.current_offset ||
						(pending.bake.billboard_index != UINT32_MAX && state->merge_billboards[pending.bake.billboard_index] != state->merge_billboards[pending.bake.prev_billboard_index]));
		// Expanded surfaces, and merged ones that fall back to expanding (add_multimesh_surfaces), read the CPU
		// records; captured surfaces never do, nor a tile on its rest variants (_add_rest_variant_records()): its
		// records, written on the GPU, stay there. Reading them back here stopped the renderer once a new tile.
		if (!is_particles && !pending.bake.captured && !pending.rest_variants) {
			needs_cpu_records = true;
		}
		if (pending.owner_records.is_valid()) {
			_push_part_levels(p_inst, pending, nullptr);
		} else if (bone_split && split) {
			if (captured && !split->captured.is_empty()) {
				pending_mm_surfaces.push_back(pending);
			}
			if (split->captured.size() < split->rests.size()) {
				// The rigged plants that rest: rigid in their bind pose, one entry each over the surface's own BLAS (at
				// its level per record, as any expanded MultiMesh), placed by its root bone. NVIDIA's massive dynamic
				// foliage turns plants past its animation cutoff into rigid instances alike.
				PendingMMSurface rested = pending;
				rested.record_split = split;
				rested.rested_records = true;
				rested.capture_entry = RID();
				rested.capture_action = RTSchedulerAction();
				rested.source = _rt_drawn_instances(source, true);
				const uint32_t lod = rested.bake.lod;
				RTOmmEntry *omm = rested.bake.omm;
				rested.bake = RTMergeBakeInputs();
				rested.bake.lod = lod;
				rested.bake.omm = omm;
				rested.bake.bake_motion = rt_material_can_own_velocity(rested.material_flags, _rt_dominant_layer_alpha()) && source.prev_offset != source.current_offset;
				needs_cpu_records = true;
				pending_mm_surfaces.push_back(rested);
			}
		} else {
			if (!split || !split->captured.is_empty()) {
				pending_mm_surfaces.push_back(pending);
			}
			if (split && split->captured.size() < split->rests.size()) {
				// The owner records that rest: the part's rested levels, as without a capture, over those records only.
				PendingMMSurface rested = pending;
				rested.record_split = nullptr;
				rested.capture_entry = RID();
				rested.capture_action = RTSchedulerAction();
				rested.source = _rt_drawn_instances(source, false);
				rested.owner_records = p_inst.data->base;
				rested.assembly_parts = assembly_parts;
				const uint32_t lod = rested.bake.lod;
				RTOmmEntry *omm = rested.bake.omm;
				rested.bake = RTMergeBakeInputs();
				rested.bake.lod = lod;
				rested.bake.omm = omm;
				rested.bake.bake_motion = rt_material_can_own_velocity(rested.material_flags, _rt_dominant_layer_alpha()) && source.prev_offset != source.current_offset;
				needs_cpu_records = true;
				_push_part_levels(p_inst, rested, split);
			}
		}
	}
	if (needs_cpu_records) {
		mesh_storage->multimesh_get_local_data_ptr(source.base);
	}
	if (under_records) {
		mesh_storage->multimesh_get_local_data_ptr(p_inst.data->base); // The owner records, read per entry.
		gather_slot_flags |= RTPersistentInstances::SLOT_PARTS;
		if (persistable && !rt.slot_parts_hold(&p_inst)) {
			persistable = false; // Captured soon, or counted each frame until it shows again.
			_refuse_mm(MM_WAITS_CAPTURE);
		}
	}
	return persistable;
}

RenderRaytracing::PlaneAggregates *RenderRaytracing::plane_aggregates(RID p_owner, RID p_part, const AABB &p_plant_box) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RTInstanceSource owner_source;
	RTInstanceSource part_source;
	if (!_rt_multimesh_source(p_owner, owner_source) || !_rt_multimesh_source(p_part, part_source)) {
		return nullptr;
	}
	const float *owner_data = mesh_storage->multimesh_get_local_data_ptr(owner_source.base);
	if (!owner_data) {
		return nullptr;
	}
	const uint64_t key = p_owner.get_id() ^ (p_part.get_id() * 0x9E3779B97F4A7C15ull);
	PlaneAggregates &aggregates = plane_aggregate_cache[key];
	aggregates.last_used_frame = RSG::rasterizer->get_frame_number();
	if (aggregates.owner_count == owner_source.count && aggregates.owner_change == owner_source.last_change && aggregates.part_change == part_source.last_change && aggregates.plant_box == p_plant_box) {
		return &aggregates;
	}
	_free_plane_aggregates(aggregates);
	aggregates.owner_count = owner_source.count;
	aggregates.owner_change = owner_source.last_change;
	aggregates.part_change = part_source.last_change;
	aggregates.plant_box = p_plant_box;

	// Bin by the cell of each record's origin; a record with no basis (hidden) joins no group.
	HashMap<uint64_t, uint32_t> cells;
	thread_local LocalVector<uint32_t> group_of;
	group_of.resize(owner_source.count);
	for (uint32_t r = 0; r < owner_source.count; r++) {
		const Transform3D record = _rt_mm_record_transform(owner_data + (owner_source.current_offset + r) * owner_source.stride);
		group_of[r] = UINT32_MAX;
		if (record.basis.determinant() == 0.0f) {
			continue;
		}
		const int64_t cx = int64_t(Math::floor(record.origin.x / PLANE_AGGREGATE_CELL));
		const int64_t cz = int64_t(Math::floor(record.origin.z / PLANE_AGGREGATE_CELL));
		const uint64_t cell = (uint64_t(uint32_t(int32_t(cx))) << 32) | uint64_t(uint32_t(int32_t(cz)));
		const uint32_t *found = cells.getptr(cell);
		uint32_t group;
		if (found) {
			group = *found;
		} else {
			group = aggregates.groups.size();
			cells.insert(cell, group);
			aggregates.groups.push_back(PlaneAggregateGroup());
			aggregates.groups[group].box = record.xform(p_plant_box);
		}
		PlaneAggregateGroup &g = aggregates.groups[group];
		g.box.merge_with(record.xform(p_plant_box));
		g.max_scale = MAX(g.max_scale, MAX(record.basis.get_column(0).length(), MAX(record.basis.get_column(1).length(), record.basis.get_column(2).length())));
		g.list_count++;
		group_of[r] = group;
	}
	uint32_t first = 0;
	for (PlaneAggregateGroup &g : aggregates.groups) {
		g.list_first = first;
		first += g.list_count;
		g.list_count = 0;
	}
	aggregates.records.resize(first);
	for (uint32_t r = 0; r < owner_source.count; r++) {
		if (group_of[r] != UINT32_MAX) {
			PlaneAggregateGroup &g = aggregates.groups[group_of[r]];
			aggregates.records[g.list_first + g.list_count++] = r;
		}
	}
	return &aggregates;
}

RID RenderRaytracing::plane_aggregate_multimesh(PlaneAggregates &p_aggregates, uint32_t p_group, RID p_owner, RID p_part, uint32_t p_parts) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	PlaneAggregateGroup &group = p_aggregates.groups[p_group];
	if (group.multimesh.is_valid() && group.multimesh_parts == p_parts) {
		return group.multimesh;
	}
	if (group.multimesh.is_valid()) {
		mesh_storage->_multimesh_free(group.multimesh);
		group.multimesh = RID();
	}
	RTInstanceSource owner_source;
	RTInstanceSource part_source;
	if (!_rt_multimesh_source(p_owner, owner_source) || !_rt_multimesh_source(p_part, part_source) || p_parts == 0 || p_parts > part_source.count) {
		return RID();
	}
	const float *owner_data = mesh_storage->multimesh_get_local_data_ptr(owner_source.base);
	const float *part_data = mesh_storage->multimesh_get_local_data_ptr(part_source.base);
	if (!owner_data || !part_data) {
		return RID();
	}
	// Copy i x parts + p: the group's i-th owner_source record times part_source record p (the order the hit reads the owner_source list in).
	const uint32_t count = group.list_count * p_parts;
	Vector<float> buffer;
	buffer.resize(count * 12);
	float *w = buffer.ptrw();
	for (uint32_t i = 0; i < group.list_count; i++) {
		const uint32_t r = p_aggregates.records[group.list_first + i];
		const Transform3D record = _rt_mm_record_transform(owner_data + (owner_source.current_offset + r) * owner_source.stride);
		for (uint32_t p = 0; p < p_parts; p++) {
			const Transform3D copy = record * _rt_mm_record_transform(part_data + (part_source.current_offset + p) * part_source.stride);
			for (int row = 0; row < 3; row++) {
				w[row * 4 + 0] = float(copy.basis.rows[row][0]);
				w[row * 4 + 1] = float(copy.basis.rows[row][1]);
				w[row * 4 + 2] = float(copy.basis.rows[row][2]);
				w[row * 4 + 3] = float(copy.origin[row]);
			}
			w += 12;
		}
	}
	const RID multimesh = mesh_storage->_multimesh_allocate();
	mesh_storage->_multimesh_initialize(multimesh);
	mesh_storage->_multimesh_allocate_data(multimesh, int(count), RSE::MULTIMESH_TRANSFORM_3D);
	mesh_storage->_multimesh_set_mesh(multimesh, mesh_storage->multimesh_get_mesh(p_part));
	mesh_storage->_multimesh_set_rt_merged(multimesh, true);
	mesh_storage->_multimesh_set_buffer(multimesh, buffer);
	group.multimesh = multimesh;
	group.multimesh_parts = p_parts;
	return multimesh;
}

void RenderRaytracing::_free_plane_aggregates(PlaneAggregates &p_aggregates) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	for (PlaneAggregateGroup &group : p_aggregates.groups) {
		if (group.multimesh.is_valid()) {
			mesh_storage->_multimesh_free(group.multimesh); // Its merged entry goes with it (prepare_frame()).
		}
	}
	p_aggregates.groups.clear();
	p_aggregates.records.clear();
	p_aggregates.owner_count = 0;
}

// Groups no view took for a while (their owner gone or near) let go of their aggregates.
void RenderRaytracing::_sweep_plane_aggregates(uint32_t p_frame) {
	static constexpr uint32_t PLANE_AGGREGATE_KEEP_FRAMES = 600;
	LocalVector<uint64_t> gone;
	for (KeyValue<uint64_t, PlaneAggregates> &kv : plane_aggregate_cache) {
		if (p_frame - kv.value.last_used_frame > PLANE_AGGREGATE_KEEP_FRAMES) {
			_free_plane_aggregates(kv.value);
			gone.push_back(kv.key);
		}
	}
	for (const uint64_t key : gone) {
		plane_aggregate_cache.erase(key);
	}
}

// A part of a single instance's mesh (a tree placed as a MeshInstance3D): whether the path tracer traces it this frame.
// The mesh's far planes (mesh_set_parts_ray_planes(), plant-assemblies.md step 7d) stand in for all its other parts
// once they pass their screen-space test, as for an owner record under a MultiMesh (_push_part_levels()), and once
// its vertex motion is under the same tolerance (MeshStorage::motion_rests(): the instance's vertex_motion_bound;
// unknown never rests, a captured part would sway while its planes stood still). The planes part and the other parts
// test the same instance values, so exactly one of them traces. r_varies: the answer follows the camera.
bool RTTlasBuilder::_single_owner_traces(const Instance &p_inst, bool &r_varies) const {
	r_varies = false;
	float planes_error = 0.0f;
	const RID planes = mesh_storage->mesh_get_parts_ray_planes(p_inst.assembly_owner_mesh, planes_error);
	if (!planes.is_valid()) {
		return true;
	}
	const bool is_planes = p_inst.data->base == planes;
	const bool planes_on = lod_threshold > 0.0f && !lod_orthogonal && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_ray_planes");
	if (!planes_on) {
		return !is_planes; // The planes stand in for far parts only, which this view never has.
	}
	r_varies = true;
	const AABB plant = p_inst.transform.xform(mesh_storage->mesh_get_aabb(p_inst.assembly_owner_mesh));
	const float plant_gap = Vector3().max(plant.position - lod_camera).max(lod_camera - (plant.position + plant.size)).length();
	const float model_scale = p_inst.lod_model_scale * p_inst.lod_bias;
	const bool takes_planes = RendererRD::MeshStorage::ray_planes_take(planes_error, model_scale, plant_gap * lod_distance_multiplier, lod_threshold) &&
			RendererRD::MeshStorage::motion_rests(p_inst.motion_bound, p_inst.lod_bias, plant_gap * lod_distance_multiplier, lod_threshold);
	return takes_planes == is_planes;
}

// Levels a rested mesh part under MultiMesh records keys its merged BLASes by (surface index x this + level).
static constexpr uint32_t RT_PART_LEVEL_KEYS = 16;

// A rested mesh part under MultiMesh records (plant-assemblies.md step 7a): each owner record takes the level raster's
// cull gives it (multimesh_cull.glsl: the gap to the record's box times the LOD multiplier, against the part mesh's
// switch lengths scaled by the record), never finer than the instance's. Each level taken gets one entry over the
// first parts_thinned() part records at that mesh LOD, grown by sqrt(parts / kept) about their origins as the vertex
// shader grows them (assembly_part_rows()): the merged BLAS of that level, shared by every owner record and instance
// at it, entered once per owner record at it.
// p_resting: of a captured part split by owner record (step 7c), only the records it rests.
void RTTlasBuilder::_push_part_levels(const Instance &p_inst, const PendingMMSurface &p_pending, const RenderRaytracing::RecordSplit *p_resting) {
	RTInstanceSource owner;
	const float *owner_data = _rt_multimesh_source(p_pending.owner_records, owner) ? mesh_storage->multimesh_get_local_data_ptr(owner.base) : nullptr;
	// The parts' far planes (mesh_set_parts_ray_planes(), plant-assemblies.md step 7d): an owner record whose planes
	// pass their screen-space test traces the planes part and none of its other parts.
	const RID owner_mesh = owner_data ? mesh_storage->multimesh_get_mesh(p_pending.owner_records) : RID();
	float planes_error = 0.0f;
	const RID planes = owner_mesh.is_valid() ? mesh_storage->mesh_get_parts_ray_planes(owner_mesh, planes_error) : RID();
	const bool is_planes = planes.is_valid() && p_inst.assembly_part == planes;
	const bool planes_on = planes.is_valid() && lod_threshold > 0.0f && !lod_orthogonal && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_ray_planes");
	if (is_planes && !planes_on) {
		return; // The planes stand in for far parts only, which this view never has.
	}
	// The parts' cards (mesh_set_parts_ray_cards(), mega-geometry-forest.md step 5d), the level between the parts and
	// the planes: a record whose planes fail their test and whose cards pass theirs traces the cards part only.
	float cards_error = 0.0f;
	const RID cards = owner_mesh.is_valid() ? mesh_storage->mesh_get_parts_ray_cards(owner_mesh, cards_error) : RID();
	const bool is_cards = cards.is_valid() && p_inst.assembly_part == cards;
	const bool cards_on = cards.is_valid() && lod_threshold > 0.0f && !lod_orthogonal && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_ray_cards");
	if (is_cards && !cards_on) {
		return;
	}
	if ((is_planes || is_cards) && p_inst.assembly_group != 0) {
		gather_slot_flags |= RTPersistentInstances::SLOT_PLANES;
	}
	enum Band : uint8_t {
		BAND_PARTS,
		BAND_CARDS,
		BAND_PLANES,
	};
	const Band own_band = is_planes ? BAND_PLANES : (is_cards ? BAND_CARDS : BAND_PARTS);
	if (!owner_data || owner.count == 0) {
		pending_mm_surfaces.push_back(p_pending); // Nothing to enter.
		return;
	}
	const uint32_t parts = p_inst.assembly & RenderForwardClustered::ASSEMBLY_PART_COUNT_MASK;
	const uint32_t thin = p_inst.assembly >> RenderForwardClustered::ASSEMBLY_THIN_SHIFT;
	void *surface = p_pending.mesh_surface;
	const uint32_t shadow_only = mesh_storage->mesh_surface_get_shadow_only_lod_count(surface);
	const uint32_t max_level = MIN(mesh_storage->mesh_surface_get_lod_count(surface), RT_PART_LEVEL_KEYS - 1);
	const uint32_t first_level = MIN(p_pending.bake.lod, max_level);
	const bool per_record = lod_threshold > 0.0f && !lod_orthogonal && first_level < max_level && mesh_storage->mesh_surface_has_lod(surface);
	// The records' box as the cull job's: the part records' bounds grown by the deepest level's thinning.
	const AABB box = per_record ? mesh_storage->multimesh_get_thinned_aabb(p_inst.assembly_part, thin, -1) : AABB();
	// The planes' and cards' tests take the whole plant's box (the owner mesh's, parts included), the same for every part.
	const AABB plant_box = (planes_on || cards_on) ? mesh_storage->mesh_get_aabb(owner_mesh) : AABB();
	const float model_scale = p_inst.lod_model_scale * p_inst.lod_bias;
	static constexpr uint8_t NOT_TRACED = 0xFF;
	// How far the camera may move before a pick below changes (MMInstanceSurfaces::lod_margin): the gap to the distance at
	// which each test turns over (MeshStorage::ray_planes_take(), mesh_surface_get_lod()).
	const bool by_distance = lod_threshold > 0.0f && !lod_orthogonal;
	const float to_distance = by_distance ? 1.0f / (lod_threshold * lod_distance_multiplier) : 0.0f;
	const float stand_in_distance = to_distance / RendererRD::MeshStorage::RAY_PLANES_PIXELS;
	const uint32_t lod_count = by_distance ? mesh_storage->mesh_surface_get_lod_count(surface) : 0u;
	const auto level_margins = [&](float p_scale, float p_distance) {
		for (uint32_t l = 1; l <= lod_count; l++) {
			_gather_margin(p_distance, Math::abs(mesh_storage->mesh_surface_get_lod_edge_length(surface, l)) * p_scale * to_distance);
		}
	};
	if (by_distance && lod_count > 0) {
		const Vector3 aabb_min = p_inst.transformed_aabb.position;
		const Vector3 aabb_max = aabb_min + p_inst.transformed_aabb.size;
		level_margins(p_inst.lod_instance_scale(), Vector3().max(aabb_min - lod_camera).max(lod_camera - aabb_max).length()); // first_level
	}

	// Far aggregates (step 7f): a group whose box passes the planes' test with its largest record scale traces one
	// aggregate; its records leave the per-record entries. The box is nearer than each of its plants and the scale at
	// least each one's, so every plant in it passes too.
	thread_local LocalVector<uint32_t> taken_groups;
	thread_local LocalVector<RID> taken_multimeshes;
	taken_groups.clear();
	taken_multimeshes.clear();
	RenderRaytracing::PlaneAggregates *aggregates = nullptr;
	const uint32_t planes_kept = is_planes ? MIN(RendererRD::MeshStorage::parts_thinned(parts, thin, RendererRD::MeshStorage::parts_thin_level(first_level, shadow_only)), p_pending.source.count) : 0u;
	if (is_planes && planes_kept > 0 && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/mesh_lod_plane_aggregates")) {
		aggregates = rt.plane_aggregates(p_pending.owner_records, p_inst.assembly_part, plant_box);
	}
	aggregated_scratch.resize(owner.count);
	memset(aggregated_scratch.ptr(), 0, aggregated_scratch.size());
	if (aggregates && aggregates->owner_count == owner.count) {
		for (uint32_t g = 0; g < aggregates->groups.size(); g++) {
			const RenderRaytracing::PlaneAggregateGroup &group = aggregates->groups[g];
			if (group.list_count < 2) {
				continue; // One plant: its own row is as good.
			}
			const AABB world = p_pending.instance_transform.xform(group.box);
			const float gap = Vector3().max(world.position - lod_camera).max(lod_camera - (world.position + world.size)).length();
			_gather_margin(gap, planes_error * model_scale * group.max_scale * stand_in_distance);
			if (!RendererRD::MeshStorage::ray_planes_take(planes_error, model_scale * group.max_scale, gap * lod_distance_multiplier, lod_threshold)) {
				continue;
			}
			bool rests = true;
			for (uint32_t i = 0; i < group.list_count && p_resting; i++) {
				const uint32_t r = aggregates->records[group.list_first + i];
				rests = rests && r < p_resting->rests.size() && p_resting->rests[r];
			}
			if (!rests) {
				continue; // Some of its plants are captured.
			}
			const RID multimesh = rt.plane_aggregate_multimesh(*aggregates, g, p_pending.owner_records, p_inst.assembly_part, planes_kept);
			if (!multimesh.is_valid()) {
				continue;
			}
			taken_groups.push_back(g);
			taken_multimeshes.push_back(multimesh);
			rt.plane_aggregates_taken++;
			rt.plane_aggregate_plants += group.list_count;
			for (uint32_t i = 0; i < group.list_count; i++) {
				aggregated_scratch[aggregates->records[group.list_first + i]] = 1;
			}
		}
	}

	uint32_t counts[RT_PART_LEVEL_KEYS] = {};
	part_level_scratch.resize(owner.count);
	for (uint32_t r = 0; r < owner.count; r++) {
		if (p_resting && (r >= p_resting->rests.size() || !p_resting->rests[r])) {
			part_level_scratch[r] = NOT_TRACED; // Its capture traces it.
			continue;
		}
		if (aggregated_scratch[r]) {
			part_level_scratch[r] = NOT_TRACED; // Its group's aggregate traces it.
			continue;
		}
		uint32_t level = first_level;
		if (per_record || planes_on || cards_on) {
			const Transform3D record = _rt_mm_record_transform(owner_data + (owner.current_offset + r) * owner.stride);
			const Transform3D record_xform = p_pending.instance_transform * record;
			// The record's own scale on the mesh's error, as the instance's scale is (lod_model_scale).
			const float record_scale = MAX(record.basis.get_column(0).length(), MAX(record.basis.get_column(1).length(), record.basis.get_column(2).length()));
			if (planes_on || cards_on) {
				const AABB plant = record_xform.xform(plant_box);
				const float plant_gap = Vector3().max(plant.position - lod_camera).max(lod_camera - (plant.position + plant.size)).length();
				if (planes_on) {
					_gather_margin(plant_gap, planes_error * model_scale * record_scale * stand_in_distance);
				}
				if (cards_on) {
					_gather_margin(plant_gap, cards_error * model_scale * record_scale * stand_in_distance);
				}
				Band band = BAND_PARTS;
				if (planes_on && RendererRD::MeshStorage::ray_planes_take(planes_error, model_scale * record_scale, plant_gap * lod_distance_multiplier, lod_threshold)) {
					band = BAND_PLANES;
				} else if (cards_on && RendererRD::MeshStorage::ray_planes_take(cards_error, model_scale * record_scale, plant_gap * lod_distance_multiplier, lod_threshold)) {
					band = BAND_CARDS;
				}
				if (band != own_band) {
					part_level_scratch[r] = NOT_TRACED;
					continue;
				}
			}
			if (per_record) {
				const AABB world_box = record_xform.xform(box);
				const float gap = Vector3().max(world_box.position - lod_camera).max(lod_camera - (world_box.position + world_box.size)).length();
				level_margins(model_scale * record_scale, gap);
				uint32_t indices = 0;
				level = CLAMP(mesh_storage->mesh_surface_get_lod(surface, model_scale * record_scale, gap * lod_distance_multiplier, lod_threshold, indices), first_level, max_level);
			}
		}
		part_level_scratch[r] = uint8_t(level);
		counts[level]++;
	}
	for (uint32_t level = first_level; level <= max_level; level++) {
		if (counts[level] == 0) {
			continue;
		}
		const uint32_t kept = MIN(RendererRD::MeshStorage::parts_thinned(parts, thin, RendererRD::MeshStorage::parts_thin_level(level, shadow_only)), p_pending.source.count);
		if (kept == 0) {
			continue;
		}
		PendingMMSurface entry = p_pending;
		entry.source.count = kept;
		entry.bake.lod = level;
		entry.bake.record_scale = kept < parts ? Math::sqrt(float(parts) / float(kept)) : 1.0f;
		entry.surface_key = p_pending.surface_key * RT_PART_LEVEL_KEYS + level;
		entry.owner_first = owner_record_lists.size();
		entry.owner_count = counts[level];
		entry.ray_planes = is_planes || is_cards;
		for (uint32_t r = 0; r < owner.count; r++) {
			if (part_level_scratch[r] == level) {
				owner_record_lists.push_back(r);
			}
		}
		pending_mm_surfaces.push_back(entry);
	}
	for (uint32_t t = 0; t < taken_groups.size(); t++) {
		const RenderRaytracing::PlaneAggregateGroup &group = aggregates->groups[taken_groups[t]];
		PendingMMSurface entry = p_pending;
		if (!_rt_multimesh_source(taken_multimeshes[t], entry.source)) {
			continue;
		}
		entry.aggregate = true;
		entry.aggregate_owner_records = p_pending.owner_records;
		entry.aggregate_part_source = p_pending.source;
		entry.aggregate_part_source.count = planes_kept;
		entry.aggregate_assembly_parts = p_pending.assembly_parts;
		entry.owner_records = RID();
		// Copy i x planes_kept + p is the group's i-th owner record's part record p (RTAssemblyRecords::parts).
		entry.assembly_parts = planes_kept;
		entry.bake.lod = first_level;
		entry.bake.record_scale = planes_kept < parts ? Math::sqrt(float(parts) / float(planes_kept)) : 1.0f;
		entry.surface_key = p_pending.surface_key * RT_PART_LEVEL_KEYS + first_level;
		entry.owner_first = owner_record_lists.size();
		entry.owner_count = group.list_count;
		entry.ray_planes = true;
		entry.aabb = p_pending.instance_transform.xform(group.box);
		for (uint32_t i = 0; i < group.list_count; i++) {
			owner_record_lists.push_back(aggregates->records[group.list_first + i]);
		}
		pending_mm_surfaces.push_back(entry);
	}
}

// TLAS part of record p_index: reused from last frame or planned. True for instances that aren't meshes; false when deferred.
bool RTTlasBuilder::_plan_mesh_record(const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, RTPlanArena &r_arena, uint32_t p_index) {
	if (instance_kinds[p_index] != INSTANCE_MESH) {
		return true;
	}
	const Instance &inst = *static_cast<const Instance *>((*render_data->rt_instances)[p_index]);
	r_arena.instances[p_index].key.surfaces_version = inst.rt_surfaces_version;
	return _reuse_mesh_plan(inst, r_arena, p_index) || _plan_mesh_instance(p_ctx, r_scratch, inst, r_arena, p_index);
}

// Copies last frame's TLAS plan of p_inst into record p_index when its inputs still match. False to plan it anew.
bool RTTlasBuilder::_reuse_mesh_plan(const Instance &p_inst, RTPlanArena &r_arena, uint32_t p_index) {
	const uint32_t prev_index = _rt_plan_prev_index(*state, p_inst.rt_index, p_inst.rt_surfaces_version);
	if (prev_index == UINT32_MAX) {
		return false;
	}
	const RTPlanArena &prev = _rt_prev_plan_arena(*state);
	const RTPlanInstance &cached = prev.instances[prev_index];
	if (cached.flags & RT_PLAN_INSTANCE_DYNAMIC) {
		return false;
	}
	const RTPlanKeyMatch match = rt_plan_key_match(cached.key, prev.versions, r_arena.instances[p_index].key, r_arena.versions);
	const bool current = match == RT_PLAN_KEY_MATCH || (match == RT_PLAN_KEY_GLOBAL_ONLY && _plan_surfaces_current(p_inst, prev, cached));
	if (!current || !_rt_copy_tlas_plan(prev, prev_index, r_arena, p_index)) {
		return false;
	}
	RT_VALIDATE(_rtv_check_reused_tlas(p_inst, r_arena, p_index));
	return true;
}

// Slow path of a key that only moved in global versions: whether every planned surface's mesh and material are unchanged.
bool RTTlasBuilder::_plan_surfaces_current(const Instance &p_inst, const RTPlanArena &p_arena, const RTPlanInstance &p_record) const {
	// The inputs of surfaces left out until their hit group is ready aren't recorded.
	if (p_record.pending_surfaces > 0) {
		return false;
	}
	for (uint32_t s = p_record.range_begin; s < p_record.range_begin + p_record.surface_count; s++) {
		const RTPlanSurface &surface = p_arena.surfaces[s];
		const SurfaceCache *surf = static_cast<const SurfaceCache *>(surface.surf);
		if (_rt_surface_counter(p_inst.mesh_instance, surf->surface, surf->surface_index) != surface.surface_counter) {
			return false;
		}
		const RID material = rt._surface_material_rid(surf);
		const uint16_t material_counter = ctx.material_storage->material_get_rt_invalidation_counter(material);
		uint32_t material_slot = UINT32_MAX;
		if (material_counter != surface.material_counter || !rt.lookup_material(material, material_counter, material_slot) || material_slot != surface.material_slot) {
			return false;
		}
	}
	return true;
}

#ifdef RT_VALIDATION_ENABLED
void RTTlasBuilder::_rtv_check_reused_tlas(const Instance &p_inst, const RTPlanArena &p_arena, uint32_t p_index) {
	const bool planned = _plan_mesh_instance(ctx, rt.plan_workspace.serial, p_inst, rt._rtv_replan_arena(p_arena, p_index), 0);
	rt._rtv_check_reused_plan(p_arena, p_index, true, planned);
}
#endif

// Plans the traced surfaces of p_inst: material, readiness, BLAS cache key, deformation and grouping.
bool RTTlasBuilder::_plan_mesh_instance(const RTPlanContext &p_ctx, RTPlanScratch &r_scratch, const Instance &p_inst, RTPlanArena &r_arena, uint32_t p_index) {
	RTPlanInstance &record = r_arena.instances[p_index];
	record.group_count = 0;
	record.surface_count = 0;
	record.pending_surfaces = 0;
	// Deformation can start without a key change (first skinning, first capture), so such instances are never reused.
	const uint8_t dynamic = p_inst.mesh_instance.is_valid() ? RT_PLAN_INSTANCE_DYNAMIC : 0;
	record.flags = uint8_t(RT_PLAN_INSTANCE_VALID | dynamic | (record.flags & RT_PLAN_CAPTURE_PART_FLAGS));

	const InstanceMasks masks = _plan_masks(record.key);
	const float instance_alpha = _instance_alpha(p_inst);
	LocalVector<RTSurfaceRecord> &records = r_scratch.records;
	records.clear();
	bool all_hit_groups_ready = true;
	for (const SurfaceCache *surf = p_inst.surface_caches; surf; surf = surf->next) {
		if (!surf->rt_base_pass) {
			continue;
		}
		const ShaderData::RTBlendClass blend_class = _blend_class(surf->shader, instance_alpha);
		const bool transparent = blend_class != ShaderData::RT_BLEND_OPAQUE;
		const uint8_t tlas_mask = masks.for_surface(transparent);
		if (tlas_mask == 0) {
			continue;
		}

		uint32_t material_slot = UINT32_MAX;
		uint16_t material_counter = 0;
		const RTMaterialData *mat_data = rt._plan_surface_material(p_ctx, surf, material_slot, material_counter);
		if (!mat_data) {
			return false;
		}
		// A custom hit group still compiling (async_shader_compilation): an opaque surface is traced with the default
		// hit group meanwhile, from the material's standard parameters or its best guess at them (_rt_infer_stand_in()), so a body doesn't vanish for the seconds its
		// shader takes on a cold cache. One that discards or blends can't be stood in for (a hidden surface would
		// show), so it waits. Either way it stays pending, so a still waits for the real shader.
		bool hit_group_fallback = false;
		if (!_hit_group_ready(mat_data)) {
			all_hit_groups_ready = false;
			record.pending_surfaces++;
			if (!_hit_group_fallback_ok(surf->shader, blend_class)) {
				continue;
			}
			hit_group_fallback = true;
		}

		records.resize(records.size() + 1);
		RTSurfaceRecord &rec = records[records.size() - 1];
		rec = RTSurfaceRecord();
		RTPlanSurface &surface = rec.surface;
		surface.surf = surf;
		surface.material_slot = material_slot;
		surface.material_counter = material_counter;
		rt._surface_cache_key(surf, surface.cache_key, surface.mesh_rid_version);
		surface.surface_counter = _rt_surface_counter(p_inst.mesh_instance, surf->surface, surf->surface_index);
		surface.surface_index = uint8_t(surf->surface_index);
		surface.deformed_kind = _plan_deformed_kind(p_inst, surf);
		surface.flags = uint8_t(transparent ? RT_PLAN_SURFACE_TRANSPARENT : 0);
		_fill_surface_key(surf->shader, mat_data, blend_class, tlas_mask, rec.key, surface.material_flags);
		if (hit_group_fallback) {
			rec.key.sbt_offset = 0;
			surface.material_flags &= ~uint32_t(RT_MAT_FLAG_ALPHA_SCISSOR | RT_MAT_FLAG_CUSTOM_TRANSMITTANCE);
			rec.key.opaque = _rt_geometry_opaque(false, surface.material_flags | mat_data->data.flags);
		}
		// Captured positions already include the billboard.
		if (surf->shader && surface.deformed_kind != RT_PLAN_DEFORMED_CAPTURED) {
			rec.key.billboard = surf->shader->billboard;
		}
		rec.key.groupable = surf->surface_index < 64 && surface.deformed_kind == RT_PLAN_DEFORMED_NONE;
		if (RenderRaytracing::is_capture_surface(surf, p_ctx.capture_mode)) {
			record.flags |= RT_PLAN_INSTANCE_DYNAMIC;
		}
	}
	if (all_hit_groups_ready) {
		record.flags |= RT_PLAN_INSTANCE_HIT_GROUPS_READY;
	}
	ERR_FAIL_COND_V_MSG(records.size() > record.range_capacity, true, "Instance has more surfaces than its rt_surface_count.");

	// Grouping is deferred until every hit group is live, so the group does not rebuild as each one compiles.
	records.sort_custom<RTSurfaceRecordOrder>();
	r_scratch.group_keys.resize(records.size());
	for (uint32_t s = 0; s < records.size(); s++) {
		records[s].key.groupable = records[s].key.groupable && all_hit_groups_ready;
		r_scratch.group_keys[s] = records[s].key;
	}
	rt_assign_surface_groups(r_scratch.group_keys, r_scratch.group_leaders);
	_plan_groups(r_scratch, r_arena, record);
	return true;
}

// Where the surface's per-frame geometry comes from; resolved again by apply, which also commits captures.
uint8_t RTTlasBuilder::_plan_deformed_kind(const Instance &p_inst, const SurfaceCache *p_surf) const {
	if (rt._peek_captured(p_surf, *ctx.captures)) {
		return RT_PLAN_DEFORMED_CAPTURED;
	}
	const bool deformed = p_inst.mesh_instance.is_valid() && ctx.mesh_storage->mesh_instance_get_vertex_buffer(p_inst.mesh_instance, p_surf->surface_index).is_valid();
	return deformed ? RT_PLAN_DEFORMED_MESH_INSTANCE : RT_PLAN_DEFORMED_NONE;
}

// Writes r_scratch.records into r_record's range, grouped by r_scratch.group_leaders: groups in leader order, each
// group's members contiguous and in surface order, which is the order apply adds TLAS entries in.
void RTTlasBuilder::_plan_groups(RTPlanScratch &r_scratch, RTPlanArena &r_arena, RTPlanInstance &r_record) {
	const LocalVector<RTSurfaceRecord> &records = r_scratch.records;
	const LocalVector<uint32_t> &leaders = r_scratch.group_leaders;
	LocalVector<uint32_t> &first_member = r_scratch.group_cursors;
	LocalVector<uint32_t> &order = r_scratch.group_order;
	const uint32_t count = records.size();

	// Counting sort by leader; a leader precedes its members, so offsets assigned at leaders follow leader order.
	first_member.resize(count);
	for (uint32_t s = 0; s < count; s++) {
		first_member[s] = 0;
	}
	for (uint32_t s = 0; s < count; s++) {
		first_member[leaders[s]]++;
	}
	uint32_t offset = 0;
	for (uint32_t s = 0; s < count; s++) {
		if (leaders[s] == s) {
			const uint32_t members = first_member[s];
			first_member[s] = offset;
			offset += members;
		}
	}
	order.resize(count);
	for (uint32_t s = 0; s < count; s++) {
		order[first_member[leaders[s]]++] = s;
	}

	for (uint32_t m = 0; m < count;) {
		const uint32_t leader = leaders[order[m]];
		RTPlanGroup &group = r_arena.groups[r_record.range_begin + r_record.group_count++];
		group = RTPlanGroup();
		group.key = records[leader].key;
		group.transparent = records[leader].surface.flags & RT_PLAN_SURFACE_TRANSPARENT;
		group.surface_begin = uint16_t(m);
		for (; m < count && leaders[order[m]] == leader; m++) {
			const RTSurfaceRecord &rec = records[order[m]];
			r_arena.surfaces[r_record.range_begin + m] = rec.surface;
			const uint64_t bit = rec.surface.surface_index < 64 ? 1ULL << rec.surface.surface_index : 0;
			group.surface_mask |= bit;
			group.opaque_mask |= rec.key.opaque ? bit : 0;
		}
		group.surface_count = uint16_t(m - group.surface_begin);
	}
	r_record.surface_count = uint16_t(count);
}

void RTTlasBuilder::_apply_mesh_instance(const Instance &p_inst, const RTPlanArena &p_arena, const RTPlanInstance &p_record) {
	pending_surface_count += p_record.pending_surfaces;
	if (p_record.surface_count == 0) {
		return;
	}
	_set_build_distance(p_inst.transformed_aabb);
	const int32_t motion_index = _moved(p_inst) ? _push_motion_transform(_prev_transform(p_inst)) : -1;
	const RTPlanSurface *surfaces = p_arena.surfaces.ptr() + p_record.range_begin;
	for (uint32_t g = 0; g < p_record.group_count; g++) {
		const RTPlanGroup &group = p_arena.groups[p_record.range_begin + g];
		_apply_surface_group(p_inst, group, Span<const RTPlanSurface>(surfaces + group.surface_begin, group.surface_count), motion_index);
	}
}

// How far the geometry handled next is, for what of it is new (RTBuildMemoryBudget): to the nearest point of its box.
void RTTlasBuilder::_set_build_distance(const AABB &p_bounds) {
	const Vector3 eye = render_data->scene_data->cam_transform.origin;
	const Vector3 end = p_bounds.position + p_bounds.size;
	rt.build_distance = float(Vector3().max(p_bounds.position - eye).max(eye - end).length());
}

// Adds one TLAS instance on the group's shared multi-geometry BLAS, or one per member.
void RTTlasBuilder::_apply_surface_group(const Instance &p_inst, const RTPlanGroup &p_group, Span<const RTPlanSurface> p_members, int32_t p_motion_index) {
	// Group members share the key, so one billboard transform covers the whole group.
	const RenderingBillboard::Settings &billboard = p_group.key.billboard;
	Transform3D tlas_transform = p_inst.transform;
	int32_t motion_index = p_motion_index;
	if (billboard.is_camera_dependent()) {
		tlas_transform = RenderingBillboard::compute_world_transform(billboard, p_inst.transform, billboard_camera);
		const Transform3D prev_tlas_transform = RenderingBillboard::compute_world_transform(billboard, _prev_transform(p_inst), prev_billboard_camera);
		motion_index = prev_tlas_transform != tlas_transform ? _push_motion_transform(prev_tlas_transform) : -1;
	}

	const DirtyMark mark = _dirty_mark();
	const uint32_t uniforms_ofs = uint32_t(p_inst.shader_uniforms_offset);
	const float instance_alpha = _instance_alpha(p_inst);
	// Members the rasterizer would draw at a coarser LOD trace that level, one BLAS per surface.
	bool any_lod = false;
	if (lod_threshold > 0.0f || dag_static) {
		for (const RTPlanSurface &member : p_members) {
			if (_surface_lod(p_inst, member) != 0) {
				any_lod = true;
				break;
			}
		}
	}
	// Members traced through a tetrahedral cage take one TLAS instance per tet, so they never join a group.
	LocalVector<RenderRaytracing::RTCageSurface *> &cages = cage_scratch;
	cages.resize(p_members.size());
	bool any_cage = false;
	for (uint32_t m = 0; m < p_members.size(); m++) {
		cages[m] = nullptr;
		if (p_members[m].deformed_kind == RT_PLAN_DEFORMED_NONE && !billboard.is_camera_dependent()) {
			bool pending = false;
			cages[m] = rt.get_cage_surface(p_members[m].surf, p_members[m].surface_counter, pending);
			pending_surface_count += pending ? 1 : 0;
			any_cage = any_cage || cages[m];
		}
	}
	RTMeshGroupEntry *group = nullptr;
	const uint32_t group_slot = p_members.size() > 1 && !any_lod && !any_cage ? rt_shader->get_sbt_run(p_group.key.sbt_offset, p_members.size()) : UINT32_MAX;
	if (group_slot != UINT32_MAX) {
		RTMeshGroupKey group_key;
		group_key.mesh_id = p_inst.data->base.get_id();
		group_key.surface_mask = p_group.surface_mask;
		group_key.opaque_mask = p_group.opaque_mask;
		// Members with a built opacity micromap make the group a variant of its own that carries them.
		RTOmmEntry *omm[64] = {};
		bool any_omm = false;
		if (rt.omm_enabled && p_members.size() <= 64) {
			for (uint32_t m = 0; m < p_members.size(); m++) {
				const RTPlanSurface &member = p_members[m];
				if (member.deformed_kind == RT_PLAN_DEFORMED_NONE) {
					omm[m] = rt._omm_built(member.surf, member.surface_counter, rt.touch_material(member.material_slot), member.material_flags, instance_alpha);
					any_omm = any_omm || omm[m];
				}
			}
			group_key.omm_key = RenderRaytracing::_omm_group_key(omm, p_members.size());
		}
		const uint32_t waiting = rt.build_budget.get_waiting();
		group = rt._process_mesh_group(group_key, p_members, dirty_blas_list, any_omm ? omm : nullptr);
		// The group's BLAS waits: its members trace on their own where they are built, and none is built for this.
		rt.build_budget.set_built_only(!group && rt.build_budget.get_waiting() != waiting);
	}
	if (group) {
		// Any-hit runs only on members without the opaque geometry flag.
		RTSurfaceGroupKey instance_key = p_group.key;
		instance_key.sbt_offset = group_slot;
		instance_key.opaque = p_group.opaque_mask == p_group.surface_mask;
		const uint32_t facing_flags = _push_tlas_instance(tlas_transform, group->blas, p_inst.transformed_aabb, instance_key, p_group.transparent, p_inst.mirror);
		for (uint32_t m = 0; m < p_members.size(); m++) {
			const RTPlanSurface &member = p_members[m];
			RT_ROW_SITE(1);
			_push_tlas_entry(group->geometries[m], group->sources[m], facing_flags, rt.touch_material(member.material_slot), member.material_flags, p_inst.layer_mask, uniforms_ofs, instance_alpha, motion_index, member.material_slot);
		}
	} else {
		for (uint32_t m = 0; m < p_members.size(); m++) {
			const RTPlanSurface &member = p_members[m];
			const RTMaterialData *mat_data = rt.touch_material(member.material_slot);
			if (cages[m]) {
				_push_cage_instances(*cages[m], tlas_transform, _rt_member_key(p_group, member), member.flags & RT_PLAN_SURFACE_TRANSPARENT, p_inst.mirror, mat_data, member.material_flags,
						p_inst.layer_mask, uniforms_ofs, instance_alpha, motion_index, member.material_slot, 0, nullptr, member.surf, 0, p_inst.transform);
				continue;
			}
			const uint32_t lod = any_lod ? _surface_lod(p_inst, member) : 0;
			RTSurfaceData *surf_data = _process_plan_surface(p_inst, member, lod);
			if (!surf_data || !surf_data->blas.is_valid()) {
				continue;
			}
			if (rt.omm_enabled && lod == 0 && member.deformed_kind == RT_PLAN_DEFORMED_NONE) {
				surf_data = rt._omm_surface(member.surf, member.surface_counter, mat_data, member.material_flags, instance_alpha, surf_data, dirty_blas_list);
			}
			const bool transparent = member.flags & RT_PLAN_SURFACE_TRANSPARENT;
			const uint32_t facing_flags = _push_tlas_instance(tlas_transform, surf_data->blas, p_inst.transformed_aabb, _rt_member_key(p_group, member), transparent, p_inst.mirror);
			RT_ROW_SITE(2);
			_push_tlas_entry(surf_data->geometry, surf_data->sources, facing_flags, mat_data, member.material_flags, p_inst.layer_mask, uniforms_ofs, instance_alpha, motion_index, member.material_slot);
		}
	}
	rt.build_budget.set_built_only(false);

	if (collect_render_info) {
		uint32_t prim_count = 0;
		for (const RTPlanSurface &member : p_members) {
			const SurfaceCache *surf = static_cast<const SurfaceCache *>(member.surf);
			prim_count += _rt_indices_to_primitives(surf->primitive, mesh_storage->mesh_surface_get_vertices_drawn_count(surf->surface));
		}
		_record_stats(mark, group ? 1 : uint32_t(p_members.size()), prim_count, prim_count);
	}
}

// Deformed geometry of the surface when it has any, else its cached static BLAS.
// The LOD level the rasterizer draws this surface of the instance at (render_forward_clustered.cpp,
// _fill_render_list): the distance from the camera to the instance's box against each level's edge length.
uint32_t RTTlasBuilder::_surface_lod(const Instance &p_inst, const RTPlanSurface &p_surface) {
	// A static surface with a cluster LOD hierarchy: the coarsest cached cut whose error, at the nearest point of the
	// instance's box, stays within the pixel error (RenderRaytracing::get_dag_levels).
	if (dag_static && p_surface.deformed_kind == RT_PLAN_DEFORMED_NONE) {
		const SurfaceCache *dag_surf = static_cast<const SurfaceCache *>(p_surface.surf);
		const RenderRaytracing::RTDagLevels *levels = dag_surf ? rt.get_dag_levels(dag_surf->surface, p_surface.cache_key) : nullptr;
		if (levels) {
			const Basis &basis = p_inst.transform.basis;
			const float scale = MAX(basis.get_column(0).length(), MAX(basis.get_column(1).length(), basis.get_column(2).length()));
			const float threshold = cluster_lod_view.threshold * (levels->streamed ? streamed_level_error_scale : 1.0f);
			float allowed = threshold;
			if (!cluster_lod_view.orthogonal) {
				const Vector3 aabb_min = p_inst.transformed_aabb.position;
				const Vector3 aabb_max = aabb_min + p_inst.transformed_aabb.size;
				const float distance = Vector3().max(aabb_min - cluster_lod_view.camera).max(cluster_lod_view.camera - aabb_max).length();
				allowed *= MAX(distance, cluster_lod_view.z_near);
				// The distance moves no faster than the camera: a persistent slot keeps the level while it moves less than
				// this (RTPersistentInstances::lod_keep).
				for (uint32_t l = 0; l < levels->level_count; l++) {
					record_lod_margin = MIN(record_lod_margin, Math::abs(distance - levels->threshold[l] * scale / threshold));
				}
			}
			uint32_t level = 0;
			while (level < levels->level_count && levels->threshold[level] * scale <= allowed) {
				level++;
			}
			return (level > 0 || levels->streamed) ? (RenderRaytracing::DAG_LOD_FLAG | level) : 0;
		}
	}
	// Captures take the level too (its indices over the captured vertices); skinned and blend-shape output does not.
	if (lod_threshold <= 0.0f || (p_surface.deformed_kind != RT_PLAN_DEFORMED_NONE && p_surface.deformed_kind != RT_PLAN_DEFORMED_CAPTURED)) {
		return 0;
	}
	const SurfaceCache *surf = static_cast<const SurfaceCache *>(p_surface.surf);
	if (!surf || !mesh_storage->mesh_surface_has_lod(surf->surface)) {
		return 0;
	}
	float distance = 1.0f;
	if (!lod_orthogonal) {
		const Vector3 aabb_min = p_inst.transformed_aabb.position;
		const Vector3 aabb_max = aabb_min + p_inst.transformed_aabb.size;
		distance = Vector3().max(aabb_min - lod_camera).max(lod_camera - aabb_max).length();
		// As with the cached cluster levels above: a persistent slot keeps the level while the camera is nearer to where it
		// stood than the gap to the closest switch distance (_gather_margin() for the float slack).
		const float to_distance = p_inst.lod_instance_scale() / (lod_threshold * lod_distance_multiplier);
		const uint32_t lod_count = mesh_storage->mesh_surface_get_lod_count(surf->surface);
		for (uint32_t l = 1; l <= lod_count; l++) {
			const float edge_length = mesh_storage->mesh_surface_get_lod_edge_length(surf->surface, l);
			if (edge_length >= 0.0f) { // Negative: a level for shadow maps only.
				record_lod_margin = MIN(record_lod_margin, MAX(Math::abs(distance - edge_length * to_distance) * 0.999f - 1e-4f, 0.0f));
			}
		}
	}
	uint32_t indices = 0;
	return mesh_storage->mesh_surface_get_lod(surf->surface, p_inst.lod_instance_scale(), distance * lod_distance_multiplier, lod_threshold, indices);
}

// The LOD level the rasterizer draws a MultiMesh's surface at (the whole MultiMesh's bounds, as
// render_forward_clustered.cpp picks it), for its merged BLAS. Captured surfaces take it too: a level is an index buffer
// over the mesh's own vertices, which the capture holds whole.
uint32_t RTTlasBuilder::_mm_surface_lod(const Instance &p_inst, const SurfaceCache *p_surf) const {
	if (lod_threshold <= 0.0f || !p_surf || !mesh_storage->mesh_surface_has_lod(p_surf->surface)) {
		return 0;
	}
	float distance = 1.0f;
	if (!lod_orthogonal) {
		const Vector3 aabb_min = p_inst.transformed_aabb.position;
		const Vector3 aabb_max = aabb_min + p_inst.transformed_aabb.size;
		distance = Vector3().max(aabb_min - lod_camera).max(lod_camera - aabb_max).length();
	}
	uint32_t indices = 0;
	return mesh_storage->mesh_surface_get_lod(p_surf->surface, p_inst.lod_instance_scale(), distance * lod_distance_multiplier, lod_threshold, indices);
}

RTSurfaceData *RTTlasBuilder::_process_plan_surface(const Instance &p_inst, const RTPlanSurface &p_surface, uint32_t p_lod) {
	const SurfaceCache *surf = static_cast<const SurfaceCache *>(p_surface.surf);
	RTSurfaceData *surf_data = nullptr;
	// A captured surface whose first capture waits for the dynamic budget traces its bare mesh until then (a terrain
	// chunk not yet lowered under a ground patch, say): pending, so a still waits for the real one.
	if (p_surface.deformed_kind != RT_PLAN_DEFORMED_CAPTURED && RenderRaytracing::is_capture_surface(surf, ctx.capture_mode)) {
		pending_surface_count++;
	}
	if (p_surface.deformed_kind != RT_PLAN_DEFORMED_NONE) {
		const RTDeformedGeometrySource source = _deformed_source(p_inst, p_surface, p_lod);
		if (source.is_deformed()) {
			surf_data = rt.process_deformed_surface(source.dice_surface ? source.dice_surface : surf->surface, source, dirty_blas_list, dirty_blas_update_list);
		}
	}
	if (surf_data) {
		if (p_surface.deformed_kind == RT_PLAN_DEFORMED_CAPTURED) {
			const RTCacheEntry *bare = rt._find_surface_cache_entry(p_surface.cache_key);
			if (bare && bare->ptr) {
				rt.captured_surface_keys.insert(p_surface.cache_key);
			}
		}
		return surf_data;
	}
	if (p_lod & RenderRaytracing::DAG_LOD_FLAG) {
		// Alpha-tested surfaces keep a micromap on their cached levels too: one baked over the hierarchy's triangles,
		// once built in an earlier frame (template builds read it by address, untracked).
		RTClusterOmm level_omm;
		if (rt.omm_enabled) {
			const RTOmmEntry *omm = rt._omm_built(surf, p_surface.surface_counter, rt.touch_material(p_surface.material_slot), p_surface.material_flags, _instance_alpha(p_inst), true);
			if (omm && omm->built_frame < RD::get_singleton()->get_frames_drawn()) {
				level_omm.serial = omm->serial;
				level_omm.micromap = omm->micromap;
				level_omm.index_buffer = omm->index_buffer;
				level_omm.entry = omm;
			}
		}
		const uint32_t waiting = rt.build_budget.get_waiting();
		RTSurfaceData *level = rt.process_surface_dag_level(surf, p_surface.cache_key, p_surface.mesh_rid_version, p_surface.surface_counter, p_lod & ~RenderRaytracing::DAG_LOD_FLAG, dirty_blas_list, false, level_omm.serial ? &level_omm : nullptr);
		if (level) {
			return level;
		}
		if (rt.build_budget.get_waiting() != waiting) {
			// The level waits: the mesh's own ones stand in where they are built, and none is built for this.
			rt.build_budget.set_built_only(true);
			RTSurfaceData *built = rt.process_surface_cached(surf, p_surface.cache_key, p_surface.mesh_rid_version, p_surface.surface_counter, p_inst.transform, dirty_blas_list);
			rt.build_budget.set_built_only(false);
			return built;
		}
		p_lod = 0;
	}
	if (p_lod != 0) {
		return rt.process_surface_lod(surf, p_surface.cache_key, p_surface.mesh_rid_version, p_surface.surface_counter, p_lod, dirty_blas_list);
	}
	return rt.process_surface_cached(surf, p_surface.cache_key, p_surface.mesh_rid_version, p_surface.surface_counter, p_inst.transform, dirty_blas_list);
}

// Commits the surface's capture, or reads the skeleton or blend shape output of its mesh instance.
RTDeformedGeometrySource RTTlasBuilder::_deformed_source(const Instance &p_inst, const RTPlanSurface &p_surface, uint32_t p_lod) {
	const SurfaceCache *surf = static_cast<const SurfaceCache *>(p_surface.surf);
	RTDeformedGeometrySource source;
	const bool captured = p_surface.deformed_kind == RT_PLAN_DEFORMED_CAPTURED && rt._resolve_captured_source(surf, captures, source);
	if (!captured && p_inst.mesh_instance.is_valid()) {
		source = _rt_mesh_instance_source(p_inst.mesh_instance, surf->surface_index);
		source.cache_handle = &surf->rt_deformed_handle;
	}
	source.swept_spheres = captured && rt.lss_enabled && surf->shader && surf->shader->hair_strands;
	source.surface_counter = p_surface.surface_counter;
	source.lod = captured && !source.dice_surface ? p_lod : 0u;
	// A capture keeps the mesh's LOD 0 triangles in order: its classic BLAS carries the surface's micromap (wind moves
	// leaves, not their UVs). A dice mesh's triangles are not the mesh's.
	if (captured && rt.omm_enabled && source.lod == 0 && !source.swept_spheres && !source.dice_surface) {
		source.omm = rt._omm_built(surf, p_surface.surface_counter, rt.touch_material(p_surface.material_slot), p_surface.material_flags, _instance_alpha(p_inst));
	}
	// The hierarchy's errors are the rest shape's, so where the shader makes the shape the copy traces every triangle
	// (as the raster views draw it: mesh_surface_cluster_lod_holds()).
	const bool lod_holds = !(surf->shader && surf->shader->uses_vertex) || mesh_storage->mesh_surface_cluster_lod_holds(surf->surface);
	if (captured && lod_holds && cluster_lod_view.threshold > 0.0f) {
		// Its micromap over the hierarchy's triangles, once the surface has a hierarchy and a LOD 0 micromap would be
		// baked for it (the same material rules).
		if (rt.omm_enabled && !source.swept_spheres && mesh_storage->mesh_surface_has_cluster_dag(surf->surface) && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cluster_lod")) {
			source.omm_hierarchy = rt._omm_built(surf, p_surface.surface_counter, rt.touch_material(p_surface.material_slot), p_surface.material_flags, _instance_alpha(p_inst), true);
		}
		source.cluster_lod_view = &cluster_lod_view;
		source.cluster_lod_transform = p_inst.transform;
	}
	return source;
}

// Whole RTAssemblyRecords entries an owner record list of p_records words takes in the records buffer.
static uint32_t _rt_assembly_list_entries(uint32_t p_records) {
	constexpr uint32_t words = sizeof(RTAssemblyRecords) / sizeof(uint32_t);
	return (p_records + words - 1) / words;
}

// Sizes this frame's RTAssemblyRecords buffer for every entry a mesh part under MultiMesh records can push (one per
// owner record while rested, one while captured), before any entry takes its address.
void RTTlasBuilder::_reserve_assembly_records() {
	state->assembly_records.clear();
	uint64_t needed = 0;
	for (const PendingMMSurface &pending : pending_mm_surfaces) {
		if (pending.aggregate) {
			needed += 1 + _rt_assembly_list_entries(pending.owner_count); // Its entry and its owner record list.
		} else if (pending.assembly_parts != 0) {
			needed += pending.bake.captured ? 1u : (pending.owner_count != UINT32_MAX ? pending.owner_count : pending.assembly_owner.count);
			if (pending.bake.captured && pending.record_split) {
				needed += _rt_assembly_list_entries(pending.record_split->captured.size()); // Its owner record list.
			}
		}
	}
	if (needed == 0 || needed <= state->assembly_records_capacity) {
		return;
	}
	ERR_FAIL_COND_MSG(needed > UINT32_MAX / sizeof(RTAssemblyRecords), "Too many mesh part entries for the path tracer.");
	if (state->assembly_records_buffer.is_valid()) {
		RD::get_singleton()->free_rid(state->assembly_records_buffer);
	}
	state->assembly_records_capacity = uint32_t(MAX(needed + needed / 2, uint64_t(64)));
	state->assembly_records_buffer = RD::get_singleton()->storage_buffer_create(state->assembly_records_capacity * sizeof(RTAssemblyRecords), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	RD::get_singleton()->set_resource_name(state->assembly_records_buffer, "RT mesh part records");
	state->assembly_records_address = RD::get_singleton()->buffer_get_device_address(state->assembly_records_buffer);
}

RTAssemblyRecords RTTlasBuilder::_make_assembly_records(const PendingMMSurface &p_pending, uint32_t p_owner_record) const {
	RTAssemblyRecords records;
	// A copy of owner record x part record (a capture or a far aggregate) puts both records' transforms back in the
	// hit (assembly_owner_transform()), so both addresses are wanted even without colour or custom data.
	const bool copies_hold_owner = p_owner_record == UINT32_MAX && p_pending.assembly_parts != 0;
	const RTInstanceSource &part_source = p_pending.assembly_part;
	if (part_source.gpu_buffer.is_valid() && (copies_hold_owner || part_source.color_offset != UINT32_MAX || part_source.custom_offset != UINT32_MAX)) {
		RID part_buffer;
		const uint64_t base = _rt_buffer_address(part_source.gpu_buffer, part_buffer);
		if (base != 0) {
			records.part_address = base + uint64_t(part_source.current_offset) * part_source.stride * sizeof(float);
			records.part_layout = rt_pack_instance_data_layout(part_source.stride, part_source.color_offset, part_source.custom_offset);
		}
	}
	const RTInstanceSource &owner = p_pending.assembly_owner;
	if (owner.gpu_buffer.is_valid() && (copies_hold_owner || owner.color_offset != UINT32_MAX || owner.custom_offset != UINT32_MAX)) {
		RID owner_source;
		const uint64_t base = _rt_buffer_address(owner.gpu_buffer, owner_source);
		if (base != 0) {
			const uint32_t first = owner.current_offset + (p_owner_record == UINT32_MAX ? 0u : p_owner_record);
			records.owner_address = base + uint64_t(first) * owner.stride * sizeof(float);
			records.owner_layout = rt_pack_instance_data_layout(owner.stride, owner.color_offset, owner.custom_offset);
		}
	}
	records.parts = p_owner_record == UINT32_MAX ? p_pending.assembly_parts : 0u;
	records.part_scale = p_pending.bake.record_scale;
	return records;
}

// The address of a new RTAssemblyRecords for an entry of p_pending (a mesh part under records), 0 when out of room.
// p_owner_record: the entry's owner record while rested; UINT32_MAX for a capture of every owner record.
uint64_t RTTlasBuilder::_push_assembly_records(const PendingMMSurface &p_pending, uint32_t p_owner_record, RID &r_source) {
	if (state->assembly_records.size() >= state->assembly_records_capacity) {
		return 0;
	}
	RTAssemblyRecords records = _make_assembly_records(p_pending, p_owner_record);
	r_source = state->assembly_records_buffer;
	const RenderRaytracing::RecordSplit *split = p_owner_record == UINT32_MAX && !p_pending.aggregate ? p_pending.record_split : nullptr;
	// The owner records of a capture of some of them (step 7c), or of a far aggregate (7f), in copy order.
	const uint32_t *list = split ? split->captured.ptr() : (p_pending.aggregate ? owner_record_lists.ptr() + p_pending.owner_first : nullptr);
	const uint32_t list_size = split ? split->captured.size() : (p_pending.aggregate ? p_pending.owner_count : 0u);
	const uint32_t list_entries = list ? _rt_assembly_list_entries(list_size) : 0u;
	if (state->assembly_records.size() + 1 + list_entries > state->assembly_records_capacity) {
		return 0;
	}
	if (list) {
		// The capture's owner records, in whole entries after its own (a capture of some owner records only, step 7c).
		records.owner_list_address = state->assembly_records_address + uint64_t(state->assembly_records.size() + 1) * sizeof(RTAssemblyRecords);
	}
	const uint64_t address = state->assembly_records_address + uint64_t(state->assembly_records.size()) * sizeof(RTAssemblyRecords);
	state->assembly_records.push_back(records);
	if (list) {
		const uint32_t first = state->assembly_records.size();
		state->assembly_records.resize(first + list_entries);
		memset(static_cast<void *>(state->assembly_records.ptr() + first), 0, list_entries * sizeof(RTAssemblyRecords));
		memcpy(static_cast<void *>(state->assembly_records.ptr() + first), list, list_size * sizeof(uint32_t));
	}
	return address;
}

void RTTlasBuilder::_upload_merge_billboards() {
	_rt_prune_handle_map(state->billboard_mm_entries, state->billboard_mm_prune, rt.merged_mm_pool);
	// The merge shader always binds the billboard buffer, so keep one entry even when unused.
	if (state->merge_billboards.is_empty() && !state->merge_billboard_buffer.is_valid()) {
		state->merge_billboards.push_back(RTMergeBillboardParams());
	}
	_rt_update_or_grow_storage(state->merge_billboard_buffer, state->merge_billboard_buffer_capacity,
			state->merge_billboards.ptr(), state->merge_billboards.size() * sizeof(RTMergeBillboardParams), "RT MM merge billboard params");
}

// Resolves the merged entry of every collected surface, then lets the scheduler pick an action for every dynamic one.
void RTTlasBuilder::_resolve_merged_jobs(LocalVector<MergedJob> &r_jobs) {
	r_jobs.resize(pending_mm_surfaces.size());
	LocalVector<uint32_t> dynamic_job_indices;
	rt.dynamic_items.clear();
	const RTViewFrustum frustum(render_data);
	for (uint32_t i = 0; i < pending_mm_surfaces.size(); i++) {
		const PendingMMSurface &pending = pending_mm_surfaces[i];
		const uint64_t triangles = pending.source.gpu_buffer.is_valid() && pending.owner_count != 0 && !pending.rest_variants && !pending.rested_records ? _rt_merged_triangle_count(pending.source, pending.mesh_surface, pending.bake.captured) : 0;
		if (triangles == 0) {
			continue;
		}
		MergedJob &job = r_jobs[i];
		job.cache_key = (pending.source.base.get_local_index() << 8) | (pending.surface_key & 0xFF);
		if (pending.bake.captured) {
			// Scheduled with the capture; a new capture first keeps the previous one for motion vectors.
			job.entry = rt.merged_mm_pool.get_or_null(pending.capture_entry);
			ERR_CONTINUE(!job.entry);
			job.action = pending.capture_action;
			if (pending.bake.bake_motion && pending.bake.capture_offset != RT_OFFSET_NONE) {
				rt._snapshot_captured_positions(*job.entry, pending.source.count * mesh_storage->mesh_surface_get_vertex_count(pending.mesh_surface));
			}
			continue;
		}
		const bool camera_dependent = pending.bake.billboard_index != UINT32_MAX;
		RID &handle = camera_dependent ? state->billboard_mm_entries[pending.billboard_key] : rt._shared_merged_mm_handle(pending.source, pending.surface_key);
		job.entry = rt._access_merged_mm_slot(handle);
		if (job.entry) {
			job.entry->source_id = pending.source.base.get_id();
		}
		if (!pending.source.particles && !camera_dependent) {
			continue;
		}
		RTSchedulerItem item;
		item.slot = _rt_scheduler_slot(handle, RT_SCHEDULER_POOL_MERGED_MM);
		item.gen = _rt_entry_generation(handle);
		item.needs_build = !job.entry->blas_built_once || job.entry->last_mm_count != pending.source.count || job.entry->last_surface_counter != pending.surface_counter;
		item.aabb = pending.aabb;
		item.in_frustum = frustum.intersects(item.aabb);
		item.blas_update = pending.blas_update;
		item.particles = pending.source.particles;
		item.triangle_count = uint32_t(MIN(triangles, uint64_t(UINT32_MAX)));
		rt.dynamic_items.push_back(item);
		dynamic_job_indices.push_back(i);
	}
	rt._schedule_dynamic_items(render_data, state);
	for (uint32_t k = 0; k < dynamic_job_indices.size(); k++) {
		r_jobs[dynamic_job_indices[k]].action = rt.dynamic_actions[k];
	}
}

// Resolves the per-instance data of p_source. False when the data is unusable.
bool RTTlasBuilder::_resolve_instance_data(const RTInstanceSource &p_source, MMInstanceData &r_data) {
	r_data.stride_bytes = p_source.stride * sizeof(float);
	r_data.layout = rt_pack_instance_data_layout(p_source.stride, p_source.color_offset, p_source.custom_offset);
	if (p_source.color_offset == UINT32_MAX && p_source.custom_offset == UINT32_MAX) {
		return true;
	}
	ERR_FAIL_COND_V(!p_source.gpu_buffer.is_valid(), false);
	const uint64_t buffer_address = _rt_buffer_address(p_source.gpu_buffer, r_data.source);
	ERR_FAIL_COND_V(buffer_address == 0, false);
	ERR_FAIL_COND_V(p_source.color_offset != UINT32_MAX && p_source.color_offset + 4 > p_source.stride, false);
	ERR_FAIL_COND_V(p_source.custom_offset != UINT32_MAX && p_source.custom_offset + 4 > p_source.stride, false);
	// These addresses belong to the final viewport geometry, not the shared surface cache.
	r_data.address = buffer_address + uint64_t(p_source.current_offset) * r_data.stride_bytes;
	return true;
}

bool RTTlasBuilder::_bake_merged(const PendingMMSurface &p_pending, const MergedJob &p_job, RD::ComputeListID p_compute_list, RTSurfaceData &r_surf_data) {
	// A particle system rebuilt every frame leaves its dead particles out of the tree: NaN makes their triangles inactive
	// primitives (rt_particles_rebuild_every_frame()). Otherwise they collapse to the emitter, kept active for refits.
	const RTInstanceSource *merge_source = &p_pending.source;
	RTInstanceSource rebuilt_particles;
	if (p_job.action == RT_SCHEDULER_REBUILD && !p_pending.bake.captured && rt_particles_rebuild_every_frame(p_pending.source.particles, p_pending.blas_update)) {
		rebuilt_particles = p_pending.source;
		rebuilt_particles.dead_position = rt_particles_dead_position(true, RD::get_singleton()->get_driver_workarounds().avoid_inactive_primitives, p_pending.source.dead_position);
		merge_source = &rebuilt_particles;
	}
	_set_build_distance(p_pending.aabb);
	return p_job.entry && rt._build_merged_mm_blas(*merge_source, p_pending.mesh_surface, p_pending.surface_counter, *p_job.entry, p_job.cache_key, state, p_pending.bake, p_job.action, p_compute_list, dirty_blas_list, dirty_blas_update_list, &r_surf_data);
}

// The geometry row of a merged surface's entry: the bake's, and where the hit finds the copies' instance data.
void RTTlasBuilder::_merged_geometry(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data, const RTSurfaceData &p_surf_data, RT_GeometryData &r_geometry, RTGeometrySources &r_sources) const {
	r_geometry = p_surf_data.geometry;
	r_sources = p_surf_data.sources;
	if (p_instance_data.address != 0) {
		r_geometry.instance_data_address = p_instance_data.address;
		r_geometry.instance_data_primitive_divisor = p_surf_data.geometry.primitive_count / p_pending.source.count;
		r_geometry.instance_data_layout = p_instance_data.layout;
		r_sources.instance_data = p_instance_data.source;
		// 3D records (the first field after the transform at 12, not 8) of plain instances, not particles or
		// billboards: the hit shader can put each instance's own transform back. Captured copies too: their hit re-runs
		// vertex() for its varyings on the rest inputs, which are in the node's space with the instance applied, and
		// raster runs it with MODEL_MATRIX = node x instance (without, a captured grass blade read its tile's origin as
		// its base and its height off the node: per-tile tint, softening and wetness, and a lighter base).
		const RTInstanceSource &src = p_pending.source;
		const uint32_t first_field = MIN(src.color_offset, src.custom_offset);
		if (!src.particles && p_pending.bake.billboard_index == UINT32_MAX && first_field >= 12 && first_field != UINT32_MAX) {
			r_geometry.flags |= RT_GEOM_FLAG_INSTANCE_XFORM;
		}
	}
}

// Whether a persistent slot can hold the merged surface: a still MultiMesh's own merged BLAS, entered once.
bool RTTlasBuilder::_keeps_merged(const PendingMMSurface &p_pending) const {
	const RTInstanceSource &source = p_pending.source;
	return persistent && !source.particles && source.prev_offset == source.current_offset && !p_pending.transparent && !p_pending.owner_records.is_valid() &&
			p_pending.assembly_parts == 0 && !p_pending.record_split && !p_pending.aggregate && !p_pending.ray_planes && p_pending.bake.billboard_index == UINT32_MAX &&
			!p_pending.mm_surf->owner->rt_rest_variant_source && !(p_pending.bake.captured && rt.has_dice_records(p_pending.mm_surf));
}

// Whether a persistent slot can hold the rested part's entries: still, over a merged BLAS its records don't change.
bool RTTlasBuilder::_keeps_parts(const PendingMMSurface &p_pending) const {
	return persistent && p_pending.owner_records.is_valid() && !p_pending.source.particles && p_pending.source.prev_offset == p_pending.source.current_offset &&
			p_pending.assembly_owner.prev_offset == p_pending.assembly_owner.current_offset && !p_pending.transparent && !p_pending.aggregate &&
			!p_pending.record_split && !p_pending.bake.captured && p_pending.bake.billboard_index == UINT32_MAX;
}

// What the merge bake of a rested part reads (_refresh_kept_parts()) and how its hits shade: entries of one key share both.
uint64_t RTTlasBuilder::_part_merge_key(const PendingMMSurface &p_pending) const {
	uint64_t key = hash_murmur3_one_64(p_pending.source.base.get_id());
	key = hash_murmur3_one_64(uint64_t(uintptr_t(p_pending.mesh_surface)), key) | (uint64_t(hash_murmur3_one_64(p_pending.source.base.get_id(), 0x9E3779B9)) << 32);
	const uint64_t words[4] = {
		(uint64_t(p_pending.surface_key) << 32) | p_pending.source.count,
		(uint64_t(p_pending.surface_counter) << 32) | p_pending.material_slot,
		(uint64_t(p_pending.material_flags) << 32) | p_pending.bake.lod,
		(uint64_t(hash_murmur3_one_float(p_pending.instance_alpha)) << 32) | hash_murmur3_one_float(p_pending.bake.record_scale),
	};
	const uint32_t low = hash_murmur3_buffer(words, sizeof(words), uint32_t(key));
	const uint32_t high = hash_murmur3_buffer(words, sizeof(words), uint32_t(key >> 32));
	return (uint64_t(high) << 32) | low;
}

// The geometry row of a rested part's entries, but for their records' address (_push_assembly_records()).
void RTTlasBuilder::_parts_geometry(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data, const RTSurfaceData &p_surf_data, RT_GeometryData &r_geometry, RTGeometrySources &r_sources) const {
	_merged_geometry(p_pending, p_instance_data, p_surf_data, r_geometry, r_sources);
	r_geometry.instance_data_primitive_divisor = p_surf_data.geometry.primitive_count / MAX(p_pending.source.count, 1u);
	r_geometry.flags |= RT_GEOM_FLAG_ASSEMBLY;
	r_geometry.instance_data_address = 0;
}

// Enters a merged surface baked before, after the instance's p_mark, and lists it for the instance's slot.
void RTTlasBuilder::_push_deferred_merged(const DeferredMerged &p_deferred, const RTPersistentInstances::Mark &p_mark) {
	const PendingMMSurface &pending = pending_mm_surfaces[p_deferred.pending_index];
	RTPersistentInstances::MergedInfo info;
	info.surf = pending.mm_surf;
	info.source = pending.source;
	info.mesh_surface = pending.mesh_surface;
	info.surface_key = pending.surface_key;
	info.surface_counter = pending.surface_counter;
	info.material_flags = pending.material_flags;
	info.instance_alpha = pending.instance_alpha;
	info.captured = pending.bake.captured;
	info.owns_velocity = pending.bake.bake_motion;
	info.tlas = rt.tlas_instances.blass.size() - p_mark.tlas;
	info.row = rt.geometry_data.size() - p_mark.rows;
	info.geometry = p_deferred.geometry;
	merged_infos.push_back(info);

	const uint32_t facing_flags = _push_tlas_instance(pending.instance_transform, p_deferred.blas, pending.aabb, pending.key, pending.transparent, pending.raster_mirror);
	RT_ROW_SITE(4);
	_push_tlas_entry(p_deferred.geometry, p_deferred.sources, facing_flags, pending.mat_data, pending.material_flags, pending.layer_mask, pending.instance_uniforms_ofs, pending.instance_alpha,
			pending.transform_moved ? _push_motion_transform(pending.prev_instance_transform) : -1, pending.material_slot);
	RTPersistentInstances::CopyPlace place;
	place.on_node = true;
	copy_places.push_back(place);
	_record_stats(_dirty_mark(), 1, p_deferred.geometry.primitive_count, 0);
}

// One entry per owner record of a rested part over its merged BLAS. With p_mark, listed for the instance's slot.
void RTTlasBuilder::_enter_owner_records(const PendingMMSurface &p_pending, const RT_GeometryData &p_geometry, RTGeometrySources p_sources, RID p_blas, uint32_t p_pending_index, const RTPersistentInstances::Mark *p_mark) {
	RTInstanceSource owner;
	const float *owner_data = _rt_multimesh_source(p_pending.owner_records, owner) ? mesh_storage->multimesh_get_local_data_ptr(owner.base) : nullptr;
	if (!owner_data) {
		return; // Nothing to enter (and nothing to expand: the part is drawn under records only).
	}
	RT_GeometryData geom = p_geometry;
	// Split by level (_push_part_levels()): only the owner records at this entry's level.
	const bool listed = p_pending.owner_count != UINT32_MAX;
	const uint32_t entries = listed ? p_pending.owner_count : owner.count;
	// The merged part's box in its owner's space: every part record, not one part's mesh.
	const AABB part_box = mesh_storage->multimesh_get_aabb(p_pending.source.base);
	// Rested records of a split owner are counted too, so a hidden plant wakes once it shows again. A slot is kept only
	// where none is hidden (RenderRaytracing::slot_parts_hold()).
	const uint64_t owner_id = p_pending.owner_records.get_id();
	const bool counted = !p_mark && RenderRaytracing::coverage_wanted() && rt.record_split(p_pending.owner_records) != nullptr;
	// Its plants' other parts join it under one BLAS (RenderRaytracing::_merge_plant_parts()). A slot's do from there. The
	// far planes and cards stand in for a whole plant: they have no other parts.
	const bool joins = !p_mark && p_pending.assembly_group != 0 && !p_pending.transparent && !p_pending.aggregate && !p_pending.ray_planes;
	const RID merged = joins ? rt._shared_merged_mm_handle(p_pending.source, p_pending.surface_key) : RID();
	const uint32_t emissive = rt.emissive_candidates.size();
	for (uint32_t e = 0; e < entries; e++) {
		const uint32_t r = listed ? owner_record_lists[p_pending.owner_first + e] : e;
		geom.instance_data_address = _push_assembly_records(p_pending, r, p_sources.instance_data);
		const Transform3D world = p_pending.instance_transform * _rt_mm_record_transform(owner_data + (owner.current_offset + r) * owner.stride);
		const Transform3D prev_world = p_pending.prev_instance_transform * _rt_mm_record_transform(owner_data + (owner.prev_offset + r) * owner.stride);
		if (p_mark) {
			PartInfo info;
			info.pending_index = p_pending_index;
			info.tlas = rt.tlas_instances.blass.size() - p_mark->tlas;
			info.row = rt.geometry_data.size() - p_mark->rows;
			info.record = r;
			info.records = _make_assembly_records(p_pending, r);
			part_infos.push_back(info);
		}
		const uint32_t facing_flags = _push_tlas_instance(world, p_blas, RenderRaytracing::RTInstanceBounds(world, part_box), p_pending.key, p_pending.transparent, p_pending.raster_mirror);
		RT_ROW_SITE(3);
		_push_tlas_entry(geom, p_sources, facing_flags, p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask, p_pending.instance_uniforms_ofs, p_pending.instance_alpha,
				prev_world != world ? _push_motion_transform(prev_world) : -1, p_pending.material_slot);
		if (counted) {
			rt.coverage_register(rt.geometry_data.size() - 1, owner_id, &r, 1, UINT32_MAX);
		}
		if (merged.is_valid()) {
			RenderRaytracing::PlantPart part;
			part.group = p_pending.assembly_group;
			part.record = r;
			part.merged = merged;
			part.tlas = rt.tlas_instances.blass.size() - 1;
			part.row = rt.geometry_data.size() - 1;
			part.alone = rt.emissive_candidates.size() != emissive; // A light keeps its own row, which its candidate names.
			part.coverage_owner = counted ? owner_id : 0;
			rt.plant_parts.push_back(part);
		}
	}
	_record_stats(_dirty_mark(), entries, uint32_t(MIN(uint64_t(p_geometry.primitive_count) * entries, uint64_t(UINT32_MAX))), 0);
}

// Lists the merges the kept slots' rested parts share for this frame's bakes: each once, through the surface of an entry
// kept this frame.
void RTTlasBuilder::_refresh_kept_parts(LocalVector<uint32_t> &r_merges) {
	if (!persistent) {
		return;
	}
	const auto leads = [&](uint32_t p_entry, uint32_t p_merge) {
		if (p_entry >= persistent->parts_end || persistent->parts[p_entry].merge != p_merge) {
			return false;
		}
		const uint32_t owner = persistent->tlas_owner[persistent->parts[p_entry].tlas];
		return persistent->stamps[owner] == persistent->build && (persistent->flags[owner] & RTPersistentInstances::SLOT_ENABLED);
	};
	bool missing = false;
	for (uint32_t m = 0; m < persistent->part_merges.size(); m++) {
		RTPersistentInstances::PartMerge &merge = persistent->part_merges[m];
		if (merge.live && merge.refs > 0 && !leads(merge.leader, m)) {
			merge.leader = UINT32_MAX;
			missing = true;
		}
	}
	for (uint32_t i = 0; missing && i < persistent->parts_end; i++) {
		const uint32_t m = persistent->parts[i].merge;
		if (m != UINT32_MAX && persistent->part_merges[m].leader == UINT32_MAX && leads(i, m)) {
			persistent->part_merges[m].leader = i;
		}
	}
	for (uint32_t m = 0; m < persistent->part_merges.size(); m++) {
		const RTPersistentInstances::PartMerge &merge = persistent->part_merges[m];
		if (!merge.live || merge.refs == 0 || merge.leader == UINT32_MAX) {
			continue; // Every entry left is written again this frame, with its own bake.
		}
		const SurfaceCache *surf = static_cast<const SurfaceCache *>(persistent->parts[merge.leader].surf);
		PendingMMSurface pending;
		pending.source = merge.source;
		pending.mm_surf = surf;
		pending.mesh_surface = merge.mesh_surface;
		pending.surface_key = merge.surface_key;
		pending.surface_counter = merge.surface_counter;
		pending.material_flags = merge.material_flags;
		pending.instance_alpha = merge.instance_alpha;
		pending.bake.lod = merge.lod;
		pending.bake.record_scale = merge.record_scale;
		if (rt.omm_enabled) {
			pending.bake.omm = rt._omm_built(surf, merge.surface_counter, rt._surface_material(surf), merge.material_flags, merge.instance_alpha);
		}
		pending_mm_surfaces.push_back(pending);
		r_merges.push_back(m);
	}
}

void RTTlasBuilder::_bake_kept_parts(const LocalVector<uint32_t> &p_merges, uint32_t p_first_pending, const LocalVector<MergedJob> &p_jobs, RD::ComputeListID p_compute_list) {
	for (uint32_t k = 0; k < p_merges.size(); k++) {
		const PendingMMSurface &pending = pending_mm_surfaces[p_first_pending + k];
		const DirtyMark mark = _dirty_mark();
		MMInstanceData instance_data;
		RTSurfaceData baked;
		if (!_resolve_instance_data(pending.source, instance_data) || !_bake_merged(pending, p_jobs[p_first_pending + k], p_compute_list, baked)) {
			// No BLAS to trace: its slots are written again next frame.
			for (uint32_t i = 0; i < persistent->parts_end; i++) {
				if (persistent->parts[i].merge == p_merges[k]) {
					const uint32_t owner = persistent->tlas_owner[persistent->parts[i].tlas];
					persistent->disable_slot(owner);
					persistent->flags[owner] |= RTPersistentInstances::SLOT_REWRITE;
				}
			}
			continue;
		}
		RT_GeometryData geometry;
		RTGeometrySources sources;
		_parts_geometry(pending, instance_data, baked, geometry, sources);
		persistent->update_part_merge(p_merges[k], geometry, baked.blas);
		persistent->part_merges[p_merges[k]].merged = rt._shared_merged_mm_handle(pending.source, pending.surface_key);
		if (mesh_storage->mesh_buffer_residency_active()) { // As _bake_kept_merged().
			for (const RID &rid : { sources.vertex, sources.attribute, sources.index }) {
				if (rid.is_valid()) {
					mesh_storage->mesh_buffer_use(rid);
				}
			}
		}
		_record_stats(mark, 0, 0, geometry.primitive_count);
	}
}

// Lists the merged surfaces of the kept slots for this frame's bakes, as _gather_mm_surfaces() would: what the bake
// reads that can change under a kept slot is looked up again (capture, level, micromap).
void RTTlasBuilder::_refresh_kept_merged(LocalVector<uint32_t> &r_infos) {
	for (const Instance *inst : kept_merged) {
		const RTPersistentInstances::Range range = persistent->slots[inst->rt_index].merged;
		for (uint32_t i = range.begin; i < range.begin + range.count; i++) {
			const RTPersistentInstances::MergedInfo &info = persistent->merged[i];
			const SurfaceCache *surf = static_cast<const SurfaceCache *>(info.surf);
			PendingMMSurface pending;
			if (rt._resolve_captured_mm(surf, captures, pending.capture_entry, pending.capture_action, pending.bake) != info.captured) {
				ERR_PRINT_ONCE("A kept merged surface's capture changed under its slot."); // slot_captures_hold() checked it.
				persistent->disable_slot(inst->rt_index);
				persistent->flags[inst->rt_index] |= RTPersistentInstances::SLOT_REWRITE;
				break;
			}
			pending.source = info.source;
			pending.mm_surf = surf;
			pending.mesh_surface = info.mesh_surface;
			pending.surface_key = info.surface_key;
			pending.surface_counter = info.surface_counter;
			pending.material_flags = info.material_flags;
			pending.instance_alpha = info.instance_alpha;
			pending.bake.lod = _mm_surface_lod(*inst, surf);
			pending.bake.bake_motion = info.owns_velocity;
			if (rt.omm_enabled) {
				pending.bake.omm = rt._omm_built(surf, info.surface_counter, rt._surface_material(surf), info.material_flags, info.instance_alpha);
			}
			pending_mm_surfaces.push_back(pending);
			r_infos.push_back(i);
		}
	}
}

// Bakes the kept slots' merged surfaces and patches their entries.
void RTTlasBuilder::_bake_kept_merged(const LocalVector<uint32_t> &p_infos, uint32_t p_first_pending, const LocalVector<MergedJob> &p_jobs, RD::ComputeListID p_compute_list) {
	for (uint32_t k = 0; k < p_infos.size(); k++) {
		RTPersistentInstances::MergedInfo &info = persistent->merged[p_infos[k]];
		const uint32_t owner = persistent->tlas_owner[info.tlas];
		if (!(persistent->flags[owner] & RTPersistentInstances::SLOT_ENABLED)) {
			continue;
		}
		const PendingMMSurface &pending = pending_mm_surfaces[p_first_pending + k];
		const DirtyMark mark = _dirty_mark();
		MMInstanceData instance_data;
		RTSurfaceData baked;
		if (!_resolve_instance_data(pending.source, instance_data) || !_bake_merged(pending, p_jobs[p_first_pending + k], p_compute_list, baked)) {
			persistent->disable_slot(owner); // No BLAS to trace: written again next frame.
			persistent->flags[owner] |= RTPersistentInstances::SLOT_REWRITE;
			continue;
		}
		RT_GeometryData geometry;
		RTGeometrySources sources;
		_merged_geometry(pending, instance_data, baked, geometry, sources);
		persistent->patch_merged(info, geometry, baked.blas);
		// Mesh buffer residency: the slot holds the buffers it was stored with; a patched row may read others (another
		// level's indices), in use each frame it does, as a per-frame row's are.
		if (mesh_storage->mesh_buffer_residency_active()) {
			for (const RID &rid : { sources.vertex, sources.attribute, sources.index }) {
				if (rid.is_valid()) {
					mesh_storage->mesh_buffer_use(rid);
				}
			}
		}
		_record_stats(mark, 0, 0, geometry.primitive_count);
	}
}

// Adds the surface as one TLAS instance on the BLAS of all its instances merged. False when the merge bake can't.
bool RTTlasBuilder::_add_merged_mm_surface(const PendingMMSurface &p_pending, const MergedJob &p_job, const MMInstanceData &p_instance_data, RD::ComputeListID p_compute_list) {
	if (!p_job.entry) {
		return false;
	}
	const DirtyMark mark = _dirty_mark();
	RTSurfaceData merged_sd;
	if (!_bake_merged(p_pending, p_job, p_compute_list, merged_sd)) {
		return false;
	}

	if (p_pending.mm_surf->owner->rt_rest_variant_source) {
		// A rest variant: its BLAS and entry serve the copies that rest on it (_add_rest_variant_records).
		const Instance *owner = p_pending.mm_surf->owner;
		RenderRaytracing::RestVariantGeometry &variant = rt.rest_variant_geometry[owner];
		if (rt_persistent_validate() && variant.build != 0 && rt._rest_variant_holds(owner, variant) &&
				(memcmp(&variant.geometry, &merged_sd.geometry, sizeof(variant.geometry)) != 0 || variant.sources.vertex != merged_sd.sources.vertex ||
						variant.sources.index != merged_sd.sources.index || variant.sources.attribute != merged_sd.sources.attribute)) {
			print_line(vformat("RT_PERSISTENT_MISMATCH frame %d rest variant %d: geometry", int64_t(RSG::rasterizer->get_frame_number()), owner->rt_index));
		}
		if (variant.build != rt.rest_variant_build) {
			variant.build = rt.rest_variant_build;
			rt.rest_variants_listed++;
		}
		// Kept from the build after its capture: this one's geometry may hold last capture's positions. A micromap is
		// asked for every frame it is used (RenderRaytracing::_omm_request()), so a BLAS with one is gathered.
		const bool settled = p_pending.bake.captured && p_pending.bake.capture_offset == RT_OFFSET_NONE && p_job.entry->motion_frame != RSG::rasterizer->get_frame_number() && !p_pending.bake.omm && p_job.entry->omm_serial == 0 && !p_job.entry->cluster_instance;
		variant.surf = settled ? p_pending.mm_surf : nullptr;
		variant.generation = owner->rt_generation;
		variant.entry = p_pending.capture_entry;
		variant.bake_serial = p_job.entry->bake_serial;
		variant.geometry = merged_sd.geometry;
		variant.sources = merged_sd.sources;
		variant.blas = merged_sd.blas;
		variant.mesh_surface = p_pending.mesh_surface;
		variant.surface_counter = p_pending.surface_counter;
		variant.omm = p_pending.bake.omm != nullptr;
		RenderRaytracing::RestVariantCapture &capture = rt.rest_variant_captures[p_pending.mm_surf->owner];
		if (capture.serial == 0 || !p_pending.bake.captured || p_pending.bake.capture_offset != RT_OFFSET_NONE) {
			capture.serial = ++rt.rest_variant_serial;
			capture.frame = RSG::rasterizer->get_frame_number();
		}
		return true;
	}
	RT_GeometryData geom;
	RTGeometrySources sources;
	_merged_geometry(p_pending, p_instance_data, merged_sd, geom, sources);
	if (p_pending.owner_records.is_valid()) {
		// A mesh part under MultiMesh records: one entry per owner record over the part's merged BLAS.
		_parts_geometry(p_pending, p_instance_data, merged_sd, geom, sources);
		_enter_owner_records(p_pending, geom, sources, merged_sd.blas, 0, nullptr);
		_record_stats(mark, 0, 0, merged_sd.geometry.primitive_count);
		return true;
	}
	if (p_pending.assembly_parts != 0) {
		// A captured mesh part under records: copy r x parts + p is owner record r's part record p.
		geom.instance_data_primitive_divisor = merged_sd.geometry.primitive_count / MAX(p_pending.source.count, 1u);
		geom.instance_data_address = _push_assembly_records(p_pending, UINT32_MAX, sources.instance_data);
		geom.flags |= RT_GEOM_FLAG_ASSEMBLY;
		// Each copy's own transform is owner record x part record, read back from both (3D records only).
		const RTInstanceSource &part = p_pending.assembly_part;
		if (part.stride >= 12 && MIN(part.color_offset, part.custom_offset) >= 12) {
			geom.flags |= RT_GEOM_FLAG_INSTANCE_XFORM;
		}
	}
	const uint32_t emissive = rt.emissive_candidates.size();
	const uint32_t facing_flags = _push_tlas_instance(p_pending.instance_transform, merged_sd.blas, p_pending.aabb, p_pending.key, p_pending.transparent, p_pending.raster_mirror);
	RT_ROW_SITE(4);
	_push_tlas_entry(geom, sources, facing_flags, p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask, p_pending.instance_uniforms_ofs, p_pending.instance_alpha,
			p_pending.transform_moved ? _push_motion_transform(p_pending.prev_instance_transform) : -1, p_pending.material_slot);
	if (p_pending.record_split && !p_pending.rested_records && p_pending.bake.captured && p_pending.record_split->owner != 0 && !p_pending.record_split->captured.is_empty()) {
		// A capture of some owner records: copy k (k x kept parts + part, for parts) is the split's k-th captured record.
		const RenderRaytracing::RecordSplit &split = *p_pending.record_split;
		rt.coverage_register(rt.geometry_data.size() - 1, split.owner, split.captured.ptr(), split.captured.size(), MAX(p_pending.assembly_parts, 1u));
	}
	if (p_pending.bake.captured && p_pending.assembly_parts != 0 && p_pending.assembly_group != 0) {
		RenderRaytracing::PlantPart part;
		part.group = p_pending.assembly_group;
		part.record = UINT32_MAX;
		part.merged = p_pending.capture_entry;
		part.tlas = rt.tlas_instances.blass.size() - 1;
		part.row = rt.geometry_data.size() - 1;
		part.alone = p_pending.transparent || p_pending.ray_planes || rt.emissive_candidates.size() != emissive;
		if (p_pending.record_split && p_pending.record_split->owner != 0 && !p_pending.record_split->captured.is_empty()) {
			part.coverage_owner = p_pending.record_split->owner;
			part.coverage_records = p_pending.record_split;
			part.coverage_divisor = MAX(p_pending.assembly_parts, 1u);
		}
		rt.plant_parts.push_back(part);
	}
	_record_stats(mark, 1, merged_sd.geometry.primitive_count, merged_sd.geometry.primitive_count);
	return true;
}

// The surface's records diced on its own this view (RenderRaytracing::_apply_dice_records): each a TLAS instance on its
// dice mesh's BLAS, under the MultiMesh's transform (its capture is in that space), reading its own record's data.
void RTTlasBuilder::_add_dice_records(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data) {
	LocalVector<RTDeformedGeometrySource> sources;
	LocalVector<uint32_t> records;
	rt.get_dice_record_sources(p_pending.mm_surf, captures, sources, records);
	for (uint32_t i = 0; i < sources.size(); i++) {
		RTDeformedGeometrySource &source = sources[i];
		source.surface_counter = p_pending.surface_counter;
		RTSurfaceData *surf_data = rt.process_deformed_surface(source.dice_surface, source, dirty_blas_list, dirty_blas_update_list);
		if (!surf_data || !surf_data->blas.is_valid()) {
			continue;
		}
		RT_GeometryData geom = surf_data->geometry;
		RTGeometrySources geom_sources = surf_data->sources;
		if (p_instance_data.address != 0) {
			geom.instance_data_address = p_instance_data.address + uint64_t(records[i]) * p_instance_data.stride_bytes;
			geom.instance_data_layout = p_instance_data.layout;
			geom_sources.instance_data = p_instance_data.source;
		}
		const uint32_t facing_flags = _push_tlas_instance(p_pending.instance_transform, surf_data->blas, p_pending.aabb, p_pending.key, p_pending.transparent, p_pending.raster_mirror);
		RT_ROW_SITE(5);
		_push_tlas_entry(geom, geom_sources, facing_flags, p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask, p_pending.instance_uniforms_ofs, p_pending.instance_alpha,
				p_pending.transform_moved ? _push_motion_transform(p_pending.prev_instance_transform) : -1, p_pending.material_slot);
	}
}

// Adds one TLAS instance per MultiMesh instance, all sharing the surface's BLAS.
bool RTTlasBuilder::_add_expanded_mm_surface(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data) {
	if (p_pending.rest_variants) {
		return _add_rest_variant_records(p_pending, p_instance_data);
	}
	const RTInstanceSource &source = p_pending.source;
	const float *mm_data = mesh_storage->multimesh_get_local_data_ptr(source.base);
	if (!mm_data) {
		return false;
	}

	const DirtyMark mark = _dirty_mark();
	// The resting plants of a split (step 7e): those records only, rigid, entered here.
	const RenderRaytracing::RecordSplit *resting = p_pending.rested_records ? p_pending.record_split : nullptr;
	RenderRaytracing::RTCageSurface *cage = nullptr;
	if (p_pending.bake.billboard_index == UINT32_MAX && !resting) {
		bool cage_pending = false;
		cage = rt.get_cage_surface(p_pending.mm_surf, p_pending.surface_counter, cage_pending);
		pending_surface_count += cage_pending ? 1 : 0;
		cage_pending_seen = cage_pending_seen || cage_pending;
	}
	RTSurfaceData *surf_data = cage ? &cage->surface : rt.process_surface(p_pending.mm_surf, p_pending.surface_counter, p_pending.instance_transform, dirty_blas_list);
	if (!surf_data || (!cage && !surf_data->blas.is_valid())) {
		return false;
	}
	if (rt.omm_enabled && !cage) {
		surf_data = rt._omm_surface(p_pending.mm_surf, p_pending.surface_counter, p_pending.mat_data, p_pending.material_flags, p_pending.instance_alpha, surf_data, dirty_blas_list);
	}

	// rendering/pathtracing/mesh_lod_per_record: each record traces the level the rasterizer would draw it at on its
	// own (Godot's screen-space edge test on the record's bounding sphere, scaled by the record), not the whole
	// MultiMesh's. A level's BLAS is shared by every record and instance at it (process_surface_lod), as the static
	// meshes share theirs. Switch distances are fixed per surface and scale: level L is drawn from
	// lod_switch[L - 1] * scale on. Ray proxies, billboards and cages keep full detail.
	const uint32_t lod_count = record_lod && !cage && p_pending.bake.billboard_index == UINT32_MAX ? mesh_storage->mesh_surface_get_lod_count(p_pending.mesh_surface) : 0;
	float lod_switch[RT_RECORD_LOD_MAX];
	RTSurfaceData *lod_surfaces[RT_RECORD_LOD_MAX + 1] = {};
	uint32_t lod_prims[RT_RECORD_LOD_MAX + 1] = {};
	const uint32_t lod_levels = MIN(lod_count, RT_RECORD_LOD_MAX);
	uint32_t lod_cache_key = 0;
	uint32_t lod_mesh_version = 0;
	if (lod_levels > 0) {
		RenderRaytracing::_surface_cache_key(p_pending.mm_surf, lod_cache_key, lod_mesh_version);
		const float to_distance = p_pending.lod_bias / (lod_threshold * lod_distance_multiplier);
		for (uint32_t l = 0; l < lod_levels; l++) {
			lod_switch[l] = mesh_storage->mesh_surface_get_lod_edge_length(p_pending.mesh_surface, l + 1) * to_distance;
		}
		lod_surfaces[0] = surf_data;
	}
	const bool lod_by_camera = lod_levels > 0 && !lod_orthogonal;

	// multimesh_set_rt_offscreen_cull(): records outside the viewport's cull band (and 1 m or ten sizes past it, so the
	// band's own lag and their shadows stay covered) that look smaller than the set angle stay out of the TLAS.
	const bool cull = source.offscreen_cull > 0.0f && state && state->cull_band_valid && p_pending.bake.billboard_index == UINT32_MAX;
	const float cull_tan = cull ? Math::tan(Math::deg_to_rad(MIN(source.offscreen_cull, 45.0f))) : 0.0f;
	// The mesh's own box: RT_GeometryData's is the vertex decode range, 1 m for a mesh that isn't compressed.
	const AABB copy_box = mesh_storage->mesh_surface_get_aabb(p_pending.mesh_surface);
	const Vector3 surf_center = copy_box.get_center();
	const float surf_radius = float(copy_box.size.length()) * 0.5f;
	const Vector3 cull_eye = cull ? state->cull_band_camera.origin : Vector3();
	// The offscreen cull and the level of a record at p_world, as multimesh_tlas_records.glsl has them too.
	auto record_culled = [&](const Transform3D &p_world) {
		if (!cull) {
			return false;
		}
		const Vector3 c = p_world.xform(surf_center);
		const float scale = MAX(p_world.basis.get_column(0).length(), MAX(p_world.basis.get_column(1).length(), p_world.basis.get_column(2).length()));
		const float r = surf_radius * scale;
		float out = -Math::INF;
		for (int p = 0; p < 4; p++) {
			out = MAX(out, (float)state->cull_band_planes[p].distance_to(c));
		}
		return out > MAX(10.0f * r, r + RT_CULL_BAND_MOVE) && r < cull_tan * c.distance_to(cull_eye);
	};
	auto record_level = [&](const Transform3D &p_world, float &r_distance, float &r_scale) {
		uint32_t level = 0;
		// Distance to the record's bounding sphere and its largest axis scale, as Godot's lod_model_scale.
		r_scale = MAX(p_world.basis.get_column(0).length(), MAX(p_world.basis.get_column(1).length(), p_world.basis.get_column(2).length()));
		r_distance = 1.0f;
		if (lod_by_camera) {
			r_distance = MAX(0.0f, float(p_world.xform(surf_center).distance_to(lod_camera)) - surf_radius * r_scale);
		}
		// mesh_surface_get_lod(): the coarsest level before the first one whose edge looks too long.
		while (level < lod_levels && r_distance >= lod_switch[level] * r_scale) {
			level++;
		}
		return level;
	};
	auto level_prims = [&](uint32_t p_level) {
		const uint32_t indices = p_level == 0 ? mesh_storage->mesh_surface_get_vertices_drawn_count(p_pending.mesh_surface) : mesh_storage->mesh_surface_get_lod_index_count(p_pending.mesh_surface, p_level);
		return _rt_indices_to_primitives(p_pending.mm_surf->primitive, indices);
	};

	// RTXPT 1.9's GPU instance write: copies are written by multimesh_tlas_records.glsl from the record buffer, levels
	// and culling included; the CPU adds one job. Copies that moved share one motion entry, and the hit reads where its
	// copy was from the record buffer (rt_prev_world_pos()); a slot being stored would keep that entry, so not there.
	// Transparent copies need the transparent TLAS, emissive ones their NEE candidates: those stay here.
	const bool moved = p_pending.transform_moved || source.prev_offset != source.current_offset;
	if (!resting && rt.has_mm_gpu_records() && !cage && p_pending.bake.billboard_index == UINT32_MAX && !p_pending.transparent && !(moved && storing_slot) &&
			source.gpu_buffer.is_valid() && source.stride >= 12 && !_rt_entry_emits(p_pending.mat_data, p_pending.material_flags)) {
		if (_add_gpu_mm_records(p_pending, p_instance_data, surf_data, lod_switch, lod_levels, lod_cache_key, lod_mesh_version, cull ? cull_tan : 0.0f, surf_center, surf_radius)) {
			expanded_on_gpu = true;
			gpu_expands++;
			if (collect_render_info) {
				// The primitives the GPU's picks trace: its levels and cull, worked out again here from the CPU's copy of the
				// records (a culled copy is written with mask 0 and traces nothing). Not read back: a level that has no
				// BLAS yet, which the GPU traces at full detail, counts at its own level.
				uint32_t level_counts[RT_RECORD_LOD_MAX + 1] = {};
				for (uint32_t mi = 0; mi < source.count; mi++) {
					const Transform3D world = p_pending.instance_transform * _rt_mm_record_transform(mm_data + (source.current_offset + mi) * source.stride);
					if (record_culled(world)) {
						continue;
					}
					float distance = 0.0f;
					float scale = 1.0f;
					level_counts[lod_levels > 0 ? record_level(world, distance, scale) : 0]++;
				}
				uint64_t prims = 0;
				for (uint32_t l = 0; l <= lod_levels; l++) {
					prims += uint64_t(level_counts[l]) * level_prims(l);
				}
				_record_stats(mark, source.count, uint32_t(MIN(prims, uint64_t(UINT32_MAX))), level_prims(0));
			}
			return true;
		}
	}
	uint32_t pushed = 0;
	uint64_t record_prims = 0;
	// Copies that stand still under the node, all entered wherever it goes: the slot can move with it (_copies_flags()).
	const bool keeps_places = storing_slot && !resting && !cage && source.prev_offset == source.current_offset && source.offscreen_cull <= 0.0f && p_pending.bake.billboard_index == UINT32_MAX;

	// Resting plants the budget alone rests (RecordSplit::bone_parts), when the surface has bone parts: each part rigid
	// at its own bone's record (the plant's records are its bones' in a row), so they sway as raster skins them,
	// with no capture (rigid-part-trees.md; NVIDIA's forest demo poses its plants' parts so).
	const Vector3i *bone_parts = nullptr;
	uint32_t bone_part_count = 0;
	uint32_t bones_per_plant = 0;
	LocalVector<RTSurfaceData *> bone_part_surfaces;
	if (resting && !resting->bone_parts.is_empty() && !cage && p_pending.bake.billboard_index == UINT32_MAX) {
		bones_per_plant = mesh_storage->multimesh_bones_per_instance(source.base);
		if (bones_per_plant > 1 && source.stride % bones_per_plant == 0) {
			mesh_storage->mesh_surface_get_rt_bone_parts(p_pending.mesh_surface, bone_parts, bone_part_count);
			bone_part_surfaces.resize(bone_part_count);
			for (RTSurfaceData *&ps : bone_part_surfaces) {
				ps = nullptr;
			}
		}
	}
	uint32_t posed = 0;
	uint32_t posed_rows = 0;
	// Bone merge levels (multimesh_set_rt_bone_merges()), when bone_part_merge is on and they match the plant's bones.
	const int32_t *merge_reps = nullptr;
	const float *merge_errors = nullptr;
	uint32_t merge_bones = 0;
	uint32_t merge_levels = 0;
	const RenderRaytracing::RTBoneGroupSet *bone_group_cache[8] = {};
	if (bone_part_count > 0 && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/bone_part_merge")) {
		merge_levels = mesh_storage->multimesh_rt_bone_merges(source.base, merge_reps, merge_errors, merge_bones);
		if (merge_bones != bones_per_plant || merge_levels > 8) {
			merge_levels = 0;
		}
	}
	RTSurfaceGroupKey bone_group_key = p_pending.key;
	if (merge_levels > 0) {
		bone_group_key.sbt_offset = rt_shader->get_sbt_run(p_pending.key.sbt_offset, bone_part_count);
		merge_levels = bone_group_key.sbt_offset == UINT32_MAX ? 0 : merge_levels;
	}
	// A split owner's resting plants count their primary hits, so a hidden plant wakes once it shows again.
	const bool counted = resting && resting->owner != 0 && RenderRaytracing::coverage_wanted();
	uint32_t part_cache_key = 0;
	uint32_t part_mesh_version = 0;
	if (bone_part_count > 0) {
		RenderRaytracing::_surface_cache_key(p_pending.mm_surf, part_cache_key, part_mesh_version);
	}

	for (uint32_t mi = 0; mi < source.count; mi++) {
		if (resting && (mi >= resting->rests.size() || !resting->rests[mi])) {
			continue;
		}
		const float *d = mm_data + (source.current_offset + mi) * source.stride;
		const float *prev_d = mm_data + (source.prev_offset + mi) * source.stride;
		Transform3D world = p_pending.instance_transform * _rt_mm_record_transform(d);
		if (record_culled(world)) {
			continue;
		}
		pushed++;
		if (bone_part_count > 0 && mi < resting->bone_parts.size() && resting->bone_parts[mi]) {
			const uint32_t bone_stride = source.stride / bones_per_plant;
			bool whole = false;
			for (uint32_t p = 0; p < bone_part_count && !whole; p++) {
				if (!bone_part_surfaces[p]) {
					bone_part_surfaces[p] = rt.process_surface_bone_part(p_pending.mm_surf, part_cache_key, part_mesh_version, p_pending.surface_counter, p, dirty_blas_list);
				}
				whole = !bone_part_surfaces[p] || !bone_part_surfaces[p]->blas.is_valid();
			}
			if (!whole) {
				// Its merge level (rigid-part-trees.md step 5): the parts posed by one bone there trace as one BLAS, and
				// over the band before the next level every group eases toward the bone that will pose it there.
				const uint32_t level = mi < resting->merge_level.size() && merge_levels > 0 ? MIN(uint32_t(resting->merge_level[mi]), merge_levels) : 0u;
				const float blend = mi < resting->merge_blend.size() && level < merge_levels ? float(resting->merge_blend[mi]) / 255.0f : 0.0f;
				const RenderRaytracing::RTBoneGroupSet *groups = nullptr;
				if (level > 0) {
					groups = bone_group_cache[level - 1];
					if (!groups) {
						groups = rt.process_bone_groups(p_pending.mm_surf, part_cache_key, part_mesh_version, p_pending.surface_counter, level, merge_reps + size_t(level - 1) * merge_bones, merge_bones, dirty_blas_list);
						bone_group_cache[level - 1] = groups;
					}
				}
				const int32_t *next_reps = blend > 0.0f ? merge_reps + size_t(level) * merge_bones : nullptr;
				auto bone_pose = [&](const float *p_records, uint32_t p_bone) -> Transform3D {
					const Transform3D own = _rt_mm_record_transform(p_records + p_bone * bone_stride);
					if (!next_reps || uint32_t(next_reps[p_bone]) == p_bone) {
						return own;
					}
					return own.interpolate_with(_rt_mm_record_transform(p_records + uint32_t(next_reps[p_bone]) * bone_stride), blend);
				};
				const uint32_t group_count = groups ? groups->rep.size() : bone_part_count;
				for (uint32_t g = 0; g < group_count; g++) {
					uint32_t bone = groups ? groups->rep[g] : uint32_t(bone_parts[g].x);
					bone = bone < bones_per_plant ? bone : 0u;
					const Transform3D part_world = p_pending.instance_transform * bone_pose(d, bone);
					const Transform3D part_prev = p_pending.prev_instance_transform * bone_pose(prev_d, bone);
					const int32_t part_motion = part_prev != part_world ? _push_motion_transform(part_prev) : -1;
					const RTMeshGroupEntry *group = groups && groups->parts[g].size() > 1 ? &groups->entries[g] : nullptr;
					const uint32_t members = group ? group->geometries.size() : 1u;
					RTSurfaceData *single = group ? nullptr : bone_part_surfaces[groups ? groups->parts[g][0] : g];
					const uint32_t facing_flags = _push_tlas_instance(part_world, group ? group->blas : single->blas, RenderRaytracing::RTInstanceBounds(part_world, copy_box), group ? bone_group_key : p_pending.key, p_pending.transparent, p_pending.raster_mirror);
					for (uint32_t m = 0; m < members; m++) {
						RT_GeometryData geom = group ? group->geometries[m] : single->geometry;
						RTGeometrySources sources = group ? group->sources[m] : single->sources;
						if (p_instance_data.address != 0) {
							geom.instance_data_address = p_instance_data.address + uint64_t(mi) * p_instance_data.stride_bytes;
							geom.instance_data_layout = p_instance_data.layout;
							sources.instance_data = p_instance_data.source;
						}
						RT_ROW_SITE(6);
						_push_tlas_entry(geom, sources, facing_flags, p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask, p_pending.instance_uniforms_ofs, p_pending.instance_alpha, part_motion, p_pending.material_slot);
						if (counted) {
							rt.coverage_register(rt.geometry_data.size() - 1, resting->owner, &mi, 1, UINT32_MAX);
						}
						record_prims += geom.primitive_count;
					}
					posed_rows++;
				}
				posed++;
				continue;
			}
		}
		Transform3D prev_world = p_pending.prev_instance_transform * _rt_mm_record_transform(prev_d);
		if (p_pending.bake.billboard_index != UINT32_MAX) {
			const uint32_t custom_offset = state->merge_billboards[p_pending.bake.billboard_index].custom_offset;
			const bool has_rotation = custom_offset != UINT32_MAX;
			world = RenderingBillboard::compute_world_transform(p_pending.billboard, world, billboard_camera, has_rotation ? d[custom_offset] : 0.0f);
			prev_world = RenderingBillboard::compute_world_transform(p_pending.billboard, prev_world, prev_billboard_camera, has_rotation ? prev_d[custom_offset] : 0.0f);
		}
		const int32_t motion_index = prev_world != world ? _push_motion_transform(prev_world) : -1;
		if (cage) {
			const uint64_t data_address = p_instance_data.address != 0 ? p_instance_data.address + uint64_t(mi) * p_instance_data.stride_bytes : 0;
			_push_cage_instances(*cage, world, p_pending.key, p_pending.transparent, p_pending.raster_mirror, p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask,
					p_pending.instance_uniforms_ofs, p_pending.instance_alpha, motion_index, p_pending.material_slot, data_address, &p_instance_data, p_pending.mm_surf, mi,
					source.world_space ? Transform3D() : p_pending.instance_transform);
			continue;
		}

		RTSurfaceData *record_surf = surf_data;
		uint32_t level = 0;
		if (lod_levels > 0) {
			float distance = 1.0f;
			float scale = 1.0f;
			level = record_level(world, distance, scale);
			if (lod_by_camera) {
				// The distance moves no faster than the camera: the level holds while it moves less than this.
				for (uint32_t l = 0; l < lod_levels; l++) {
					record_lod_margin = MIN(record_lod_margin, Math::abs(distance - lod_switch[l] * scale));
				}
			}
			if (level > 0) {
				if (!lod_surfaces[level]) {
					RTSurfaceData *coarse = rt.process_surface_lod(p_pending.mm_surf, lod_cache_key, lod_mesh_version, p_pending.surface_counter, level, dirty_blas_list);
					// A level without a BLAS (empty) traces the full mesh, as before.
					lod_surfaces[level] = coarse && coarse->blas.is_valid() ? coarse : surf_data;
				}
				record_surf = lod_surfaces[level];
			}
		}
		if (collect_render_info) {
			if (lod_prims[level] == 0) {
				uint32_t indices = mesh_storage->mesh_surface_get_vertices_drawn_count(p_pending.mesh_surface);
				if (record_surf != surf_data) {
					indices = mesh_storage->mesh_surface_get_lod_index_count(p_pending.mesh_surface, level);
				}
				lod_prims[level] = _rt_indices_to_primitives(p_pending.mm_surf->primitive, indices);
			}
			record_prims += lod_prims[level];
		}

		RT_GeometryData geom = record_surf->geometry;
		RTGeometrySources sources = record_surf->sources;
		if (p_instance_data.address != 0) {
			geom.instance_data_address = p_instance_data.address + uint64_t(mi) * p_instance_data.stride_bytes;
			geom.instance_data_layout = p_instance_data.layout;
			sources.instance_data = p_instance_data.source;
		}
		const uint32_t facing_flags = _push_tlas_instance(world, record_surf->blas, RenderRaytracing::RTInstanceBounds(world, copy_box), p_pending.key, p_pending.transparent, p_pending.raster_mirror);
		RT_ROW_SITE(7);
		_push_tlas_entry(geom, sources, facing_flags, p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask, p_pending.instance_uniforms_ofs, p_pending.instance_alpha, motion_index, p_pending.material_slot);
		if (keeps_places) {
			RTPersistentInstances::CopyPlace place;
			place.record = _rt_mm_record_transform(d);
			place.box = copy_box;
			copy_places.push_back(place);
		}
		if (counted) {
			rt.coverage_register(rt.geometry_data.size() - 1, resting->owner, &mi, 1, UINT32_MAX);
		}
	}

	if (collect_render_info) {
		const uint32_t vertices = mesh_storage->mesh_surface_get_vertices_drawn_count(p_pending.mesh_surface);
		const uint32_t prim_count = _rt_indices_to_primitives(p_pending.mm_surf->primitive, vertices);
		_record_stats(mark, pushed, cage ? prim_count * pushed : uint32_t(MIN(record_prims, uint64_t(UINT32_MAX))), prim_count);
	}
	// BERLENGA_BONE_PARTS_STATS=N: every N frames, each resting rigged surface's plants posed as bone parts.
	static const int bone_parts_stats = OS::get_singleton()->get_environment("BERLENGA_BONE_PARTS_STATS").to_int();
	if (resting && bone_parts_stats > 0 && RSG::rasterizer->get_frame_number() % uint64_t(bone_parts_stats) == 0) {
		String errors;
		for (uint32_t l = 0; l < merge_levels; l++) {
			errors += vformat(" %.3f", merge_errors[l]);
		}
		print_line(vformat("RT bone parts: %d of %d resting plants posed, %d parts, %d bones a plant, %d rows posed (%d merge levels, errors m:%s)", posed, pushed, bone_part_count, bones_per_plant, posed_rows, merge_levels, errors));
	}
	// BERLENGA_TLAS_CPU_STATS: why these copies were written here, one row each, rather than by the GPU record pass
	// (RT_TLAS_ROWS cpu_copies_by_reason).
	{
		uint32_t reason = 0;
		if (resting) {
			reason = 1;
		} else if (cage) {
			reason = 2;
		} else if (p_pending.bake.billboard_index != UINT32_MAX) {
			reason = 3;
		} else if (p_pending.transparent) {
			reason = 4;
		} else if (moved && storing_slot) {
			reason = 5;
		} else if (_rt_entry_emits(p_pending.mat_data, p_pending.material_flags)) {
			reason = 6;
		} else if (!rt.has_mm_gpu_records() || !source.gpu_buffer.is_valid() || source.stride < 12) {
			reason = 7;
		}
		rt.cpu_copy_rows[reason] += pushed;
	}
	return true;
}

// The cull band and LOD camera every GPU record job reads (multimesh_tlas_records.glsl), in trace space.
void RTTlasBuilder::ensure_mm_record_view() {
	if (mm_record_view_set) {
		return;
	}
	mm_record_view_set = true;
	RenderRaytracing::MMRecordView &view = rt.mm_record_view;
	view = RenderRaytracing::MMRecordView();
	const Vector3 origin = rt.trace_origin;
	if (state && state->cull_band_valid) {
		for (int p = 0; p < 4; p++) {
			const Plane &plane = state->cull_band_planes[p];
			view.planes[p * 4 + 0] = plane.normal.x;
			view.planes[p * 4 + 1] = plane.normal.y;
			view.planes[p * 4 + 2] = plane.normal.z;
			view.planes[p * 4 + 3] = float(plane.d - plane.normal.dot(origin));
		}
		const Vector3 eye = state->cull_band_camera.origin - origin;
		view.cull_eye[0] = eye.x;
		view.cull_eye[1] = eye.y;
		view.cull_eye[2] = eye.z;
	}
	view.cull_eye[3] = RT_CULL_BAND_MOVE;
	const Vector3 camera = lod_camera - origin;
	view.lod_camera[0] = camera.x;
	view.lod_camera[1] = camera.y;
	view.lod_camera[2] = camera.z;
	view.lod_camera[3] = lod_orthogonal ? 0.0f : 1.0f;
	if (state && state->tiny_cull_valid && state->shadow_groups.tiny_bit != 0) { // Kept jobs may name a lane the casters' groups took.
		view.tiny_eye[0] = state->tiny_cull_eye.x;
		view.tiny_eye[1] = state->tiny_cull_eye.y;
		view.tiny_eye[2] = state->tiny_cull_eye.z;
		view.tiny_eye[3] = state->tiny_cull_tan / state->tiny_cull_stretch;
	}
}

// Queues the GPU job of an expanded MultiMesh surface (multimesh_tlas_records.glsl): one entry per level and mirroring,
// shared by the copies (each finds its record in the cage record table), and the words of its records that don't
// depend on the copy. False when it can't, and the CPU writes the copies.
bool RTTlasBuilder::_add_gpu_mm_records(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data, RTSurfaceData *p_surf_data, const float *p_lod_switch, uint32_t p_lod_levels,
		uint32_t p_lod_cache_key, uint32_t p_lod_mesh_version, float p_cull_tan, const Vector3 &p_surf_center, float p_surf_radius) {
	using MMRecordJob = RenderRaytracing::MMRecordJob;
	RD *rd = RD::get_singleton();
	const RTInstanceSource &source = p_pending.source;
	const uint32_t levels = MIN(p_lod_levels + 1, RenderRaytracing::MM_RECORD_LEVELS);
	RTSurfaceData *level_surfaces[RenderRaytracing::MM_RECORD_LEVELS] = {};
	level_surfaces[0] = p_surf_data;
	for (uint32_t l = 1; l < levels; l++) {
		RTSurfaceData *coarse = rt.process_surface_lod(p_pending.mm_surf, p_lod_cache_key, p_lod_mesh_version, p_pending.surface_counter, l, dirty_blas_list);
		const bool built = coarse && coarse->blas.is_valid();
		level_surfaces[l] = built ? coarse : p_surf_data;
		// Stands in for a level not built yet: the job is right, but a slot would keep the stand-in.
		gpu_job_provisional = gpu_job_provisional || !built;
	}
	ensure_mm_record_view();

	MMRecordJob job;
	Transform3D node = source.world_space ? Transform3D() : p_pending.instance_transform;
	node.origin -= rt.trace_origin;
	for (int row = 0; row < 3; row++) {
		for (int c = 0; c < 3; c++) {
			job.node[row * 4 + c] = float(node.basis.rows[row][c]);
		}
		job.node[row * 4 + 3] = float(node.origin[row]);
	}
	job.sphere[0] = p_surf_center.x;
	job.sphere[1] = p_surf_center.y;
	job.sphere[2] = p_surf_center.z;
	job.sphere[3] = p_surf_radius;
	job.count = source.count;
	job.mm_first = source.current_offset * source.stride;
	job.mm_stride = source.stride;
	job.level_count = levels;
	for (uint32_t l = 0; l + 1 < levels; l++) {
		job.switches[l] = p_lod_switch[l];
	}
	job.cull_tan = p_cull_tan;
	// tiny_far_cull measures each copy, of the entries _apply_tiny_far_cull() measures: opaque ones the camera sees.
	if (state && (p_pending.key.tlas_mask & RT_VIS_BIT) != 0 && (p_pending.key.tlas_mask & RT_MASK_TRANSPARENT) == 0) {
		job.tiny_mask_word = uint32_t(state->shadow_groups.tiny_bit) << 24;
	}

	// Copies that moved: the node's previous transform, then where last frame's records are.
	int32_t motion_index = -1;
	RID motion_records;
	if (p_pending.transform_moved || source.prev_offset != source.current_offset) {
		const uint64_t address = _rt_buffer_address(source.gpu_buffer, motion_records);
		if (address == 0) {
			return false;
		}
		motion_index = _push_motion_transform(source.world_space ? Transform3D() : p_pending.prev_instance_transform);
		const uint64_t previous = address + uint64_t(source.prev_offset) * source.stride * sizeof(float);
		// The address in three 24-bit parts, which floats hold exactly: its bits as they are could make a denormal or NaN.
		RT_InstanceMotionData records = {};
		for (int i = 0; i < 3; i++) {
			records.prev_object_to_world[i] = float((previous >> (24 * i)) & 0xFFFFFFu);
		}
		records.prev_object_to_world[3] = float(source.stride);
		rt.motion_transforms.push_back(records);
	}

	// The record words that don't depend on the copy, from records written on the CPU: mask, hit group and flags per
	// mirroring, the BLAS address per level.
	const uint32_t record_size = rd->acceleration_structure_get_instance_size();
	const uint32_t address_word = record_size / 4 - 2;
	uint32_t words[32] = {};
	// Encoded through _rt_rd_instance(), as the CPU's records are, so the hit group words always match theirs (the
	// slot to SBT record mapping lives there).
	RD::AccelerationStructureInstance instance = _rt_rd_instance(Transform3D(), Vector3(), RID(), 0, 0, p_pending.key.tlas_mask, p_pending.key.sbt_offset);
	for (uint32_t l = 0; l < levels; l++) {
		instance.blas = level_surfaces[l]->blas;
		words[address_word] = words[address_word + 1] = 0;
		rd->acceleration_structure_instance_encode(instance, reinterpret_cast<uint8_t *>(words));
		job.blas[l * 2] = words[address_word];
		job.blas[l * 2 + 1] = words[address_word + 1];
		if (job.blas[l * 2] == 0 && job.blas[l * 2 + 1] == 0) {
			return false; // Not built yet.
		}
	}
	for (int m = 0; m < 2; m++) {
		const RTTriangleFacing facing = rt_triangle_facing(p_pending.key.cull_mode, p_pending.raster_mirror, m == 1, preserve_front_facing);
		instance.blas = level_surfaces[0]->blas;
		instance.flags = BitField<RD::AccelerationStructureInstanceFlagBits>(_rt_tlas_flags(p_pending.key, facing));
		rd->acceleration_structure_instance_encode(instance, reinterpret_cast<uint8_t *>(words));
		// Vulkan's partitioned write record holds id, mask, hit group offset and flags in words 18 to 21: packed as
		// the regular record packs them; multimesh_tlas_records.glsl unpacks them.
		job.mask_word = record_size == 104 ? words[19] << 24 : words[12] & 0xFF000000u;
		job.sbt_flags_word[m] = record_size == 104 ? (words[20] & 0x00FFFFFFu) | (words[21] << 24) : words[13];
		const uint32_t geometry_flags = facing.geometry_flags | _self_shadowing_flag(p_pending.key.tlas_mask);
		for (uint32_t l = 0; l < levels; l++) {
			RT_GeometryData geom = level_surfaces[l]->geometry;
			RTGeometrySources sources = level_surfaces[l]->sources;
			geom.flags |= RT_GEOM_FLAG_CAGE_RECORD;
			geom.instance_data_address = p_instance_data.address;
			geom.instance_data_layout = p_instance_data.layout;
			if (p_instance_data.address != 0) {
				sources.instance_data = p_instance_data.source;
			} else if (motion_records.is_valid()) {
				sources.instance_data = motion_records;
			}
			job.entries[m * RenderRaytracing::MM_RECORD_LEVELS + l] = rt.geometry_data.size();
			RT_ROW_SITE(8);
			_push_tlas_entry(geom, sources, geometry_flags, p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask, p_pending.instance_uniforms_ofs, p_pending.instance_alpha, motion_index, p_pending.material_slot);
		}
	}
	rt.add_mm_record_job(job, source.gpu_buffer);
	for (uint32_t l = 0; l < RenderRaytracing::MM_RECORD_LEVELS; l++) {
		gpu_job_blas.push_back(l < levels ? level_surfaces[l]->blas : RID());
	}
	return true;
}

// A variant set is ready once every variant has its captured BLAS this frame; a freed variant keeps it unready (its
// tiles are captured instead) until the set is relinked.
void RTTlasBuilder::_update_rest_sets_ready() {
	rt.rest_sets_ready.clear();
	rt.rest_patch_sets.clear();
	// Variants no longer listed, or without a capture to trace.
	if (rt.rest_variant_geometry.size() > rt.rest_variants_listed) {
		LocalVector<const void *> gone;
		for (const KeyValue<const void *, RenderRaytracing::RestVariantGeometry> &E : rt.rest_variant_geometry) {
			if (E.value.build != rt.rest_variant_build) {
				gone.push_back(E.key);
			}
		}
		for (const void *variant : gone) {
			rt.rest_variant_geometry.erase(variant);
		}
	}
	if (!render_data->rt_rest_variant_sets) {
		return;
	}
	const uint32_t frame = RSG::rasterizer->get_frame_number();
	for (const KeyValue<uint64_t, LocalVector<RenderGeometryInstance *>> &E : *render_data->rt_rest_variant_sets) {
		bool ready = !E.value.is_empty();
		for (const RenderGeometryInstance *variant : E.value) {
			const RenderRaytracing::RestVariantGeometry *geometry = variant ? rt.rest_variant_geometry.getptr(variant) : nullptr;
			if (!geometry || !geometry->blas.is_valid()) {
				ready = false;
				break;
			}
		}
		rt.rest_sets_ready[E.key] = ready;
		if (!ready) {
			continue;
		}
		// Its tiles can be baked into patches when every variant is the same mesh, without a micromap.
		RenderRaytracing::RestPatchSet set;
		set.first = rt.rest_variant_geometry.getptr(E.value[0]);
		set.vertex_count = set.first->geometry.vertex_count;
		set.primitive_count = set.first->geometry.primitive_count;
		set.settled = true;
		bool same = set.primitive_count > 0 && set.first->geometry.position_stride == 12;
		uint64_t version = 0xcbf29ce484222325ull;
		for (const RenderGeometryInstance *variant : E.value) {
			const RenderRaytracing::RestVariantGeometry &geometry = rt.rest_variant_geometry[variant];
			same = same && !geometry.omm && geometry.mesh_surface == set.first->mesh_surface && geometry.surface_counter == set.first->surface_counter &&
					geometry.geometry.vertex_count == set.vertex_count && geometry.geometry.primitive_count == set.primitive_count &&
					geometry.geometry.index_format == set.first->geometry.index_format && geometry.geometry.position_stride == 12;
			const RenderRaytracing::RestVariantCapture &capture = rt.rest_variant_captures[variant];
			set.settled = set.settled && capture.frame != frame;
			version = (version ^ capture.serial) * 0x100000001b3ull;
		}
		set.version = same ? MAX(version, uint64_t(1)) : 0;
		rt.rest_patch_sets[E.key] = set;
	}
	// Variants no longer listed: another geometry instance could take their place in memory.
	if (rt.rest_variant_captures.size() > rt.rest_variant_geometry.size()) {
		LocalVector<const void *> gone;
		for (const KeyValue<const void *, RenderRaytracing::RestVariantCapture> &E : rt.rest_variant_captures) {
			if (!rt.rest_variant_geometry.has(E.key)) {
				gone.push_back(E.key);
			}
		}
		for (const void *variant : gone) {
			rt.rest_variant_captures.erase(variant);
		}
	}
}

// A rested tile of a rest variants surface: each copy an instance of its variant's BLAS through node x record x
// RT_REST_TRANSFORM, written on the GPU from its rest records (multimesh_tlas_records.glsl's rest variant jobs). Every
// tile of a set shares one entry per variant and mirroring; the record table gives the hit the tile's slot, and the slot its copy.
bool RTTlasBuilder::_add_rest_variant_records(const PendingMMSurface &p_pending, const MMInstanceData &p_instance_data) {
	using MMRecordJob = RenderRaytracing::MMRecordJob;
	const RTInstanceSource &source = p_pending.source;
	const Instance *inst = p_pending.mm_surf->owner;
	RenderRaytracing::RestTile *tile = rt.rest_tiles.getptr(p_pending.mm_surf);
	const LocalVector<RenderGeometryInstance *> *variants = render_data->rt_rest_variant_sets ? render_data->rt_rest_variant_sets->getptr(inst->rt_rest_variant_set) : nullptr;
	const bool *set_ready = rt.rest_sets_ready.getptr(inst->rt_rest_variant_set);
	if (!rt.has_mm_gpu_records() || !tile || !tile->ready || tile->copies != source.count || !variants || tile->set != inst->rt_rest_variant_set || tile->variant_count != variants->size() ||
			!set_ready || !*set_ready || !source.gpu_buffer.is_valid() || source.stride < 12) {
		pending_surface_count++; // Back to its capture next frame (is_rest_surface()); missing for this one.
		return false;
	}
	if (tile->live == 0) {
		return true; // Every blade of the tile is gone at rest.
	}
	perf_feature_add(PERF_RT_GRASS_COPIES, tile->live);
	const uint32_t tile_slot = rt.rest_tile_table.size() / 8;
	RD *rd = RD::get_singleton();
	const uint32_t record_size = rd->acceleration_structure_get_instance_size();
	const uint32_t address_word = record_size / 4 - 2;
	uint32_t words[32] = {};
	RD::AccelerationStructureInstance instance = _rt_rd_instance(Transform3D(), Vector3(), RID(), 0, 0, p_pending.key.tlas_mask, p_pending.key.sbt_offset);

	MMRecordJob job;
	Transform3D node = p_pending.instance_transform;
	node.origin -= rt.trace_origin;
	for (int row = 0; row < 3; row++) {
		for (int c = 0; c < 3; c++) {
			job.node[row * 4 + c] = float(node.basis.rows[row][c]);
		}
		job.node[row * 4 + 3] = float(node.origin[row]);
	}
	job.mm_first = source.current_offset * source.stride;
	job.mm_stride = source.stride;
	job.level_count = 0; // A rest variant job.
	for (int m = 0; m < 2; m++) {
		const RTTriangleFacing facing = rt_triangle_facing(p_pending.key.cull_mode, p_pending.raster_mirror, m == 1, preserve_front_facing);
		instance.blas = rt.rest_variant_geometry[(*variants)[0]].blas;
		instance.flags = BitField<RD::AccelerationStructureInstanceFlagBits>(_rt_tlas_flags(p_pending.key, facing));
		rd->acceleration_structure_instance_encode(instance, reinterpret_cast<uint8_t *>(words));
		// Vulkan's partitioned write record holds id, mask, hit group offset and flags in words 18 to 21: packed as
		// the regular record packs them; multimesh_tlas_records.glsl unpacks them.
		job.mask_word = record_size == 104 ? words[19] << 24 : words[12] & 0xFF000000u;
		job.sbt_flags_word[m] = record_size == 104 ? (words[20] & 0x00FFFFFFu) | (words[21] << 24) : words[13];
	}

	// One variant table per set and what its entries take from the tile: material, layers, instance uniforms, facing.
	const uint64_t key = hash_murmur3_one_64(inst->rt_rest_variant_set,
			hash_murmur3_one_64(uint64_t(uintptr_t(p_pending.mat_data)),
					hash_murmur3_one_32(p_pending.layer_mask, hash_murmur3_one_32(p_pending.instance_uniforms_ofs, hash_murmur3_one_32(p_pending.material_flags, hash_murmur3_one_32(uint32_t(p_pending.raster_mirror) | (uint32_t(p_pending.key.cull_mode) << 1) | (uint32_t(p_pending.key.tlas_mask) << 8)))))));
	uint32_t *first = rest_variant_tables.getptr(key);
	if (!first) {
		const uint32_t table_first = rt.rest_variant_table.size();
		rt.rest_variant_table.resize(table_first + variants->size() * 4);
		for (uint32_t v = 0; v < variants->size(); v++) {
			const RenderRaytracing::RestVariantGeometry &variant = rt.rest_variant_geometry[(*variants)[v]];
			instance.blas = variant.blas;
			words[address_word] = words[address_word + 1] = 0;
			rd->acceleration_structure_instance_encode(instance, reinterpret_cast<uint8_t *>(words));
			if (words[address_word] == 0 && words[address_word + 1] == 0) {
				rt.rest_variant_table.resize(table_first);
				pending_surface_count++;
				return false; // Not built yet.
			}
			rt.rest_variant_table[table_first + v * 4 + 2] = words[address_word];
			rt.rest_variant_table[table_first + v * 4 + 3] = words[address_word + 1];
			for (int m = 0; m < 2; m++) {
				const RTTriangleFacing facing = rt_triangle_facing(p_pending.key.cull_mode, p_pending.raster_mirror, m == 1, preserve_front_facing);
				RT_GeometryData geom = variant.geometry;
				geom.flags = (geom.flags & ~uint32_t(RT_GEOM_FLAG_INSTANCE_XFORM | RT_GEOM_FLAG_CAGE_RECORD)) | RT_GEOM_FLAG_REST_VARIANT;
				rt.rest_variant_table[table_first + v * 4 + m] = rt.geometry_data.size();
				RT_ROW_SITE(9);
				_push_tlas_entry(geom, variant.sources, facing.geometry_flags | _self_shadowing_flag(p_pending.key.tlas_mask), p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask,
						p_pending.instance_uniforms_ofs, p_pending.instance_alpha, -1, p_pending.material_slot);
			}
		}
		first = &rest_variant_tables.insert(key, table_first)->value;
	}
	// The whole tile in one BLAS, once it is baked: one instance and one entry. A hit is resolved to its blade's variant
	// entry (raytracing_rest_patch_inc.glsl), so the variants' entries above serve it too.
	const bool addressed = p_instance_data.address != 0; // The hit reads the copies' transforms from the instance data.
	if (addressed && rt._rest_tile_patch(*tile, source, *variants, dirty_blas_list)) {
		RT_GeometryData geom = rt.rest_variant_geometry[(*variants)[0]].geometry;
		RTGeometrySources sources = rt.rest_variant_geometry[(*variants)[0]].sources;
		const uint32_t blade_vertices = geom.vertex_count;
		const uint32_t blade_triangles = geom.primitive_count;
		geom.vertex_buffer_address = _rt_buffer_address(tile->patch_vertices, sources.vertex);
		geom.index_buffer_address = _rt_buffer_address(tile->patch_indices->buffer, sources.index);
		geom.index_format = RT_INDEX_FORMAT_UINT32;
		geom.vertex_count = tile->patch_blades * blade_vertices;
		geom.primitive_count = tile->patch_blades * blade_triangles;
		// No normals of its own: ray queries read the patch's positions and UVs, hits the variant's entry.
		geom.normal_byte_offset = geom.tangent_byte_offset = RT_OFFSET_NONE;
		geom.normal_stride = geom.tangent_stride = 0;
		geom.prev_vertex_buffer_address_lo = geom.prev_vertex_buffer_address_hi = 0;
		geom.flags = (geom.flags & ~uint32_t(RT_GEOM_FLAG_INSTANCE_XFORM | RT_GEOM_FLAG_CAGE_RECORD | RT_GEOM_FLAG_REST)) | RT_GEOM_FLAG_REST_VARIANT | RT_GEOM_FLAG_REST_PATCH;
		geom.instance_data_address = 0;
		geom.instance_data_layout = tile_slot;
		geom.instance_data_primitive_divisor = blade_triangles;
		const Vector3i origin = tile->patch_origin;
		const uint32_t facing_flags = _push_tlas_instance(p_pending.instance_transform.translated_local(Vector3(origin)), tile->patch_blas, p_pending.aabb, p_pending.key, p_pending.transparent, p_pending.raster_mirror);
		geom.rest_byte_offset = rt.geometry_data.size() - rt.rest_variant_table[*first];
		RT_ROW_SITE(13);
		_push_tlas_entry(geom, sources, facing_flags, p_pending.mat_data, p_pending.material_flags, p_pending.layer_mask, p_pending.instance_uniforms_ofs, p_pending.instance_alpha, -1, p_pending.material_slot);
		const uint32_t slot[8] = { uint32_t(p_instance_data.address), uint32_t(p_instance_data.address >> 32), p_instance_data.layout, uint32_t(tile->address), uint32_t(tile->address >> 32),
			(uint32_t(origin.x) & 0xFFFFu) | (uint32_t(origin.y) << 16), tile->copies * 16, uint32_t(origin.z) };
		for (uint32_t w : slot) {
			rt.rest_tile_table.push_back(w);
		}
		rt.rest_patch_stats[0]++;
		rt.rest_patch_stats[1] += tile->live;
		if (collect_render_info) {
			const DirtyMark mark = _dirty_mark();
			_record_stats(mark, 1, geom.primitive_count, 0);
		}
		return true;
	}
	rt.rest_patch_stats[2]++;
	rt.rest_patch_stats[3] += tile->live;
	job.count = tile->live; // One record per live copy (rest_records_compact.glsl).
	job.entries[0] = *first;
	job.entries[1] = variants->size();
	job.entries[2] = tile_slot;
	job.entries[3] = tile->copies * 16; // The live list's first word.
	job.blas[0] = uint32_t(tile->address);
	job.blas[1] = uint32_t(tile->address >> 32);

	// The tile's slot: where the hit finds the copy's instance data and RT_REST_TRANSFORM, and the copy itself: the
	// record table gives a rested row only its slot (a tile can hold more than 65536 copies, as a far ring's does), and
	// the row's place in the tile's live list, from the job's first record, gives the copy.
	const uint32_t record_first = rt.add_mm_record_job(job, source.gpu_buffer);
	gpu_job_blas.resize(gpu_job_blas.size() + RenderRaytracing::MM_RECORD_LEVELS); // Never kept in a slot.
	const uint32_t slot[8] = { uint32_t(p_instance_data.address), uint32_t(p_instance_data.address >> 32), p_instance_data.layout, uint32_t(tile->address), uint32_t(tile->address >> 32), record_first, job.entries[3], 0 };
	for (uint32_t w : slot) {
		rt.rest_tile_table.push_back(w);
	}
	expanded_on_gpu = true;
	if (collect_render_info) {
		const DirtyMark mark = _dirty_mark();
		_record_stats(mark, tile->live, 0, 0);
	}
	return true;
}

// Custom hit groups are traced once they are live in the pipeline bundle.
bool RTTlasBuilder::_hit_group_ready(const RTMaterialData *p_mat_data) const {
	return p_mat_data->rt_sbt_offset == 0 || ctx.rt_shader->is_hg_ready_in_bundle(p_mat_data->rt_sbt_offset, ctx.rt_flags);
}

// Whether a surface whose custom hit group is still compiling can be traced with the default one meantime: opaque,
// and a shader that never discards or writes alpha (it may hide the surface outright, as a cloth source's does).
bool RTTlasBuilder::_hit_group_fallback_ok(const ShaderData *p_shader, ShaderData::RTBlendClass p_blend_class) {
	return p_blend_class == ShaderData::RT_BLEND_OPAQUE && _rt_shader_opaque_everywhere(p_shader);
}

void RTTlasBuilder::_fill_surface_key(const ShaderData *p_shader, const RTMaterialData *p_mat_data, ShaderData::RTBlendClass p_blend_class, uint8_t p_tlas_mask,
		RTSurfaceGroupKey &r_key, uint32_t &r_material_flags) const {
	const bool alpha_scissor = _rt_uses_alpha_scissor(p_shader, p_mat_data, rt_shader);
	const SceneShaderRaytracing::CustomShaderEntry *entry = p_mat_data->rt_sbt_offset > 0 ? rt_shader->get_custom_shader_entry(p_mat_data->rt_sbt_offset) : nullptr;
	// A medium's surface is crossed from both sides: rays leaving the water hit its back faces.
	const bool medium = (p_mat_data->data.flags & RT_MAT_FLAG_VOLUME) || (entry && entry->bounds_medium);
	r_key.cull_mode = medium ? RSE::CULL_MODE_DISABLED : _rt_cull_mode(p_shader);
	r_key.sbt_offset = p_mat_data->rt_sbt_offset;
	r_key.tlas_mask = p_tlas_mask;
	r_material_flags = _rt_surface_mat_flags(p_shader, p_blend_class);
	if (alpha_scissor) {
		r_material_flags |= RT_MAT_FLAG_ALPHA_SCISSOR;
	}
	if (entry && entry->casts_transmitted_shadow) {
		r_material_flags |= RT_MAT_FLAG_CUSTOM_TRANSMITTANCE;
	}
	if (p_blend_class != ShaderData::RT_BLEND_OPAQUE && _shader_blend_class(p_shader) == ShaderData::RT_BLEND_OPAQUE) {
		r_material_flags |= RT_MAT_FLAG_INSTANCE_FADE;
	}
	if (p_blend_class == ShaderData::RT_BLEND_OPAQUE && !alpha_scissor && !medium && SceneShaderRaytracing::thin_casters_opaque() &&
			(entry ? entry->casts_transmitted_shadow && p_shader && p_shader->rt_thin_caster : p_mat_data->thin_caster)) {
		r_material_flags |= RT_MAT_BLEND_CLASS_THIN << RT_MAT_BLEND_CLASS_SHIFT;
	}
	// The flags the any-hit reads (rt_entry_material_flags()): the surface's and its material's.
	r_key.opaque = _rt_geometry_opaque(alpha_scissor, r_material_flags | p_mat_data->data.flags);
}

// The first row of the persistent block for p_key (RTPersistentInstances::RowBlock), whose p_count rows p_push(first, end)
// appends to this frame's when it is new.
template <typename F>
uint32_t RTTlasBuilder::_cage_row_block(const RenderRaytracing::CageEntryKey &p_key, uint32_t p_count, const F &p_push) {
	const uint32_t first_row = rt.geometry_data.size();
	const uint32_t first_rid = rt.row_buffer_rids.size();
	const auto take_back = [&]() {
		rt.geometry_data.resize(first_row);
		rt.motion_indices.resize(first_row);
		rt.geometry_material_slots.resize(first_row);
		rt.row_buffer_rids.resize(first_rid);
	};
	uint32_t index = persistent->find_row_block(p_key);
	if (index != UINT32_MAX && persistent->row_blocks[index].used != persistent->build) {
		// Once a frame: the key holds pointers, and one freed and allocated again could name another cage or material.
		// Those words are the same in every row, so the first one tells.
		p_push(0, 1);
		if (persistent->row_blocks[index].count != p_count || memcmp(&persistent->rows[persistent->row_blocks[index].begin], &rt.geometry_data[first_row], sizeof(RT_GeometryData)) != 0) {
			persistent->retire_row_block(index);
			index = UINT32_MAX;
		}
		take_back();
	}
	if (index == UINT32_MAX) {
		p_push(0, p_count);
		index = persistent->add_row_block(p_key, Span<const RT_GeometryData>(rt.geometry_data.ptr() + first_row, p_count),
				Span<const RID>(rt.row_buffer_rids.ptr() + first_rid, rt.row_buffer_rids.size() - first_rid));
		take_back();
	}
	persistent->row_blocks[index].used = persistent->build;
	if (storing_slot && slot_blocks.find(index) < 0) {
		slot_blocks.push_back(index);
	}
	return persistent->row_blocks[index].begin;
}

// A cage traced at rest: every tet keeps its rest shape, so each traces under the instance's own transform, grown by
// RT_CAGE_GROWTH. An animated one (its corners captured this view) gets the transforms of _write_cage_transforms() in
// the TLAS build.
void RTTlasBuilder::_push_cage_instances(const RenderRaytracing::RTCageSurface &p_cage, const Transform3D &p_transform, const RTSurfaceGroupKey &p_key, bool p_transparent, bool p_raster_mirror,
		const RTMaterialData *p_mat_data, uint32_t p_material_flags, uint32_t p_layers, uint32_t p_uniforms_ofs, float p_instance_alpha, int32_t p_motion_index,
		uint32_t p_material_slot, uint64_t p_instance_data_address, const MMInstanceData *p_instance_data, const void *p_surf, uint32_t p_drawn_instance,
		const Transform3D &p_capture_to_world) {
	const RenderRaytracing::CageCapture *capture = rt.get_cage_capture(p_surf, captures);
	if (capture && rt.has_cage_gpu_records() && !p_transparent && !p_cage.tet_blas.is_empty() && (p_mat_data == nullptr || p_mat_data->is_custom_shader)) {
		// Animated: the tets' records are written on the GPU into the cage block, so per copy the CPU adds one job, and
		// the copies of a MultiMesh share their tets' entries (each record finds its MultiMesh record in the cage
		// record table). A record that moves keeps entries of its own, for its motion.
		const bool mirrored = p_transform.basis.determinant() < 0;
		const RTTriangleFacing facing = rt_triangle_facing(p_key.cull_mode, p_raster_mirror, mirrored, preserve_front_facing);
		const uint32_t geometry_flags = facing.geometry_flags | _self_shadowing_flag(p_key.tlas_mask);
		const bool shared = p_instance_data != nullptr && p_motion_index < 0;
		const RenderRaytracing::CageLevelPick pick = rt.pick_cage_level(p_surf, p_cage, p_drawn_instance, p_transform.xform(p_cage.rest_aabb));
		// Entries shared across MultiMeshes (every grass tile of one plant) hold no record address; each copy's record
		// buffer comes from its job's source slot (raytracing_custom_fragment_inc.glsl).
		const bool shared_records = shared && p_instance_data->address != 0;
		RenderRaytracing::CageEntryKey key;
		if (shared) {
			key.cage = &p_cage;
			key.cage_serial = p_cage.serial;
			key.mat_data = p_mat_data;
			key.geometry_flags = geometry_flags | (mirrored ? 0x80000000u : 0u);
			key.material_flags = p_material_flags;
			key.layers = p_layers;
			key.uniforms_ofs = p_uniforms_ofs;
			key.material_slot = p_material_slot;
			memcpy(&key.alpha_bits, &p_instance_alpha, sizeof(uint32_t));
			key.record_layout = shared_records ? p_instance_data->layout : 0u;
		}
		const auto push_rows = [&](uint32_t p_first, uint32_t p_end) {
			uint32_t level = 0;
			for (uint32_t t = p_first; t < p_end; t++) {
				while (t >= p_cage.level_first[level + 1]) {
					level++;
				}
				RTGeometrySources sources = p_cage.level_sources[level];
				if (p_instance_data != nullptr && p_instance_data->address != 0) {
					sources.instance_data = p_instance_data->source;
				}
				RT_GeometryData geom = p_cage.tet_geometry[t];
				if (shared_records) {
					geom.instance_data_address = 0;
					geom.instance_data_layout = p_instance_data->layout;
					geom.flags |= RT_GEOM_FLAG_CAGE_RECORD;
				} else if (p_instance_data_address != 0) {
					geom.instance_data_address = p_instance_data_address;
					geom.instance_data_layout = p_instance_data->layout;
				}
				RT_ROW_SITE(shared ? 10 : 12); // 12: a copy's own entries.
				_push_tlas_entry(geom, sources, geometry_flags, p_mat_data, p_material_flags, p_layers, p_uniforms_ofs, p_instance_alpha, p_motion_index, p_material_slot);
			}
		};
		// Only the picked level's entries: a copy at the rigid level adds one row, not every level's tets. The copies of
		// the MultiMeshes of one plant share each level's, pushed when the first of them uses it. The cage pass adds the
		// level's offset in the cage to entry_base, so entry_base sits that much below the level's first row (modulo 2^32).
		// With persistent instances the shared rows are one block of every level's, kept between frames: the copies kept in
		// slots switch levels in the queued jobs alone (RenderRaytracing::_persistent_queue_cage_jobs()).
		const bool in_block = shared && persistent;
		uint32_t entry_base = 0;
		if (in_block) {
			key.level = RT_CAGE_ALL_LEVELS;
			entry_base = _cage_row_block(key, p_cage.level_first[p_cage.level_count()], push_rows);
		} else {
			key.level = pick.level;
			const uint32_t *base = shared ? rt.cage_shared_entries.getptr(key) : nullptr;
			if (base) {
				entry_base = *base;
			} else {
				const uint32_t first_tet = p_cage.level_first[pick.level];
				entry_base = rt.geometry_data.size() - first_tet;
				push_rows(first_tet, p_cage.level_first[pick.level + 1]);
				if (shared) {
					rt.cage_shared_entries.insert(key, entry_base);
				}
			}
		}
		rt.add_cage_job(p_surf, p_cage, *capture, p_drawn_instance, p_capture_to_world, pick, entry_base, p_key.tlas_mask, p_key.sbt_offset, _rt_tlas_flags(p_key, facing), shared ? p_drawn_instance : 0,
				shared_records ? p_instance_data->address : 0);
		rt.cage_jobs[rt.cage_jobs.size() - 1].persistent_rows = in_block;
		RTPersistentInstances::CageJobInfo info;
		info.record_address = in_block && shared_records ? p_instance_data->address : 0;
		info.surf = p_surf;
		info.cage = const_cast<RenderRaytracing::RTCageSurface *>(&p_cage);
		info.key = hash_murmur3_one_64(uint64_t(p_surf), p_drawn_instance);
		info.box = p_transform.xform(p_cage.rest_aabb);
		info.drawn = p_drawn_instance;
		info.scale = pick.off_view ? rt.cage_lod_off_view_scale : 1.0f;
		info.fixed_level = !in_block;
		cage_job_infos.push_back(info);
		return;
	}

	// At rest (its corners not captured this frame), or traced into the transparent TLAS: written on the CPU, as the
	// rigid level, one instance (docs/ideas/cage-lod.md).
	RTGeometrySources sources = p_cage.surface.sources;
	if (p_instance_data_address != 0) {
		sources.instance_data = p_instance_data->source;
	}
	RT_GeometryData geom = p_cage.surface.geometry;
	if (p_instance_data_address != 0) {
		geom.instance_data_address = p_instance_data_address;
		geom.instance_data_layout = p_instance_data->layout;
	}
	const uint32_t facing_flags = _push_tlas_instance(p_transform, p_cage.rigid_blas, RenderRaytracing::RTInstanceBounds(p_transform, p_cage.rest_aabb), p_key, p_transparent, p_raster_mirror);
	RT_ROW_SITE(11);
	_push_tlas_entry(geom, sources, facing_flags, p_mat_data, p_material_flags, p_layers, p_uniforms_ofs, p_instance_alpha, p_motion_index, p_material_slot);
}

// Custom index is the first per-geometry entry; push the instance before its entries.
// Returns the per-instance geometry flags of its entries; p_raster_mirror is the mirror flag the rasterizer culls the instance with.
uint32_t RTTlasBuilder::_push_tlas_instance(const Transform3D &p_transform, RID p_blas, const RenderRaytracing::RTInstanceBounds &p_bounds, const RTSurfaceGroupKey &p_key, bool p_transparent, bool p_raster_mirror) {
	const RTTriangleFacing facing = rt_triangle_facing(p_key.cull_mode, p_raster_mirror, p_transform.basis.determinant() < 0, preserve_front_facing);
	RenderRaytracing::RTInstanceArrays &instances = rt.tlas_instances;
	instances.transforms.push_back(p_transform);
	instances.blass.push_back(p_blas);
	instances.custom_indices.push_back(rt.geometry_data.size());
	instances.bounds.push_back(p_bounds);
	instances.sbt_offsets.push_back(p_key.sbt_offset);
	instances.flags.push_back(_rt_tlas_flags(p_key, facing));
	instances.masks.push_back(p_key.tlas_mask);
	if (p_transparent && (p_key.tlas_mask & RT_MASK_TRANSPARENT) != 0) {
		rt.tlas_transparent_instances.push_copy(instances, instances.blass.size() - 1, RT_MASK_TRANSPARENT);
	}
	return facing.geometry_flags | _self_shadowing_flag(p_key.tlas_mask);
}

void RTTlasBuilder::_push_tlas_entry(const RT_GeometryData &p_geometry, const RTGeometrySources &p_sources, uint32_t p_facing_flags, const RTMaterialData *p_mat_data,
		uint32_t p_material_flags, uint32_t p_layers, uint32_t p_uniforms_ofs, float p_instance_alpha, int32_t p_motion_index, uint32_t p_material_slot) {
	RT_VALIDATE(rt.geometry_sources.push_back(p_sources));
	// Mesh buffer residency: the row reads these this frame (a persistent slot then holds them, _persistent_store()).
	if (mesh_storage->mesh_buffer_residency_active()) {
		const RID read[3] = { p_sources.vertex, p_sources.attribute, p_sources.index };
		for (const RID &rid : read) {
			if (rid.is_valid()) {
				mesh_storage->mesh_buffer_use(rid);
				rt.row_buffer_rids.push_back(rid);
			}
		}
	}
	rt.geometry_data.push_back(p_geometry);
	if (rt_row_stats()) {
		rt_rows_by_site[MIN(row_site, RT_ROW_SITES - 1)].fetch_add(1, std::memory_order_relaxed);
	}
	if (persistent) {
		rt.geometry_material_slots.push_back(p_material_slot);
	}
	RT_GeometryData &geometry = rt.geometry_data[rt.geometry_data.size() - 1];
	geometry.flags |= p_facing_flags;
	geometry.layers = p_layers;
	geometry.instance_uniforms_ofs = p_uniforms_ofs;
	_rt_set_entry_material(geometry, p_mat_data, p_material_flags, p_instance_alpha);
	rt.motion_indices.push_back(p_motion_index);

	// An opaque StandardMaterial3D surface that emits: a light for next event estimation.
	// Custom shaders' EMISSION is only known on the GPU and stays found by bounce rays.
	if (p_mat_data && !p_mat_data->is_custom_shader && ((p_material_flags | p_mat_data->data.flags) & (RT_MAT_FLAG_TRANSPARENT | RT_MAT_FLAG_UNSHADED)) == 0) {
		const RT_MaterialData &m = p_mat_data->data;
		const float color_lum = Math::abs(m.emission_color[0]) * 0.2126f + Math::abs(m.emission_color[1]) * 0.7152f + Math::abs(m.emission_color[2]) * 0.0722f;
		const bool textured = (m.flags & RT_MAT_FLAG_HAS_EMISSION_TEX) != 0;
		// Half of a texture's texels are taken as lit: a guess, the shader evaluates the real ones.
		const float radiance = ((m.flags & RT_MAT_FLAG_EMISSION_ADD) != 0 ? color_lum + (textured ? 0.5f : 0.0f) : (textured ? 0.5f * color_lum : 0.0f)) * m.emission_strength;
		if (radiance > 0.0f && Math::is_finite(radiance) && !rt.tlas_instances.transforms.is_empty()) {
			RenderRaytracing::RTEmissiveCandidate e;
			e.transform = rt.tlas_instances.transforms[rt.tlas_instances.transforms.size() - 1];
			const AABB box(Vector3(p_geometry.aabb_pos_x, p_geometry.aabb_pos_y, p_geometry.aabb_pos_z), Vector3(p_geometry.aabb_size_x, p_geometry.aabb_size_y, p_geometry.aabb_size_z));
			e.world_box = e.transform.xform(box);
			e.radiance = radiance;
			e.geometry_idx = rt.geometry_data.size() - 1;
			e.triangles = p_geometry.primitive_count;
			// The sides bounce rays can hit: they cull back faces unless the instance disables culling.
			const bool two_sided = !rt.tlas_instances.flags.is_empty() && (rt.tlas_instances.flags[rt.tlas_instances.flags.size() - 1] & RD::ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT) != 0;
			e.facing = two_sided ? 1u : ((p_facing_flags & RT_GEOM_FLAG_SIDE_CHECK) != 0 ? 2u : 0u);
			rt.emissive_candidates.push_back(e);
		}
	}
}

int32_t RTTlasBuilder::_push_motion_transform(const Transform3D &p_prev_transform) {
	RT_InstanceMotionData motion = {};
	Transform3D prev = p_prev_transform;
	prev.origin -= rt.trace_origin; // Relative to this frame's anchor, as the current transform.
	RendererRD::MaterialStorage::store_transform_transposed_3x4(prev, motion.prev_object_to_world);
	rt.motion_transforms.push_back(motion);
	return int32_t(rt.motion_transforms.size() - 1);
}

void RTTlasBuilder::_record_stats(const DirtyMark &p_mark, uint32_t p_instances, uint32_t p_primitives, uint32_t p_blas_primitives) {
	if (!collect_render_info) {
		return;
	}
	const uint32_t builds = dirty_blas_list.size() - p_mark.builds;
	const uint32_t refits = dirty_blas_update_list.size() - p_mark.refits;
	tlas_instance_count += p_instances;
	tlas_primitive_count += p_primitives;
	rt_blas_builds += builds;
	rt_blas_refits += refits;
	rt_triangles_built += builds > 0 ? p_blas_primitives : 0;
	rt_triangles_refit += refits > 0 ? p_blas_primitives : 0;
}

void RenderRaytracing::_update_trace_origin(RTViewportState *p_state, const RenderDataRD *p_render_data) {
	const double grid = GLOBAL_GET_CACHED(double, "rendering/pathtracing/relative_origin_grid");
	const Vector3 cam = p_render_data->scene_data ? p_render_data->scene_data->cam_transform.origin : Vector3();
	// The grid point nearest the camera, kept until the camera is 3/4 of a cell from it (hysteresis): traced
	// positions near the camera stay within about a cell of zero. Anchored on the cell's corner instead, a camera
	// just below a grid line (z = -1.5 with a 1024 m grid) put the scene at z = +1024, where offset_ray_origin()'s
	// 256 ulps are 3 cm: a ray refracted into a thin icicle started past its core and never met it.
	if (grid <= 0.0) {
		p_state->rt_origin = Vector3();
	} else if (!p_state->rt_origin_valid || Math::abs(cam.x - p_state->rt_origin.x) > 0.75 * grid ||
			Math::abs(cam.z - p_state->rt_origin.z) > 0.75 * grid) {
		p_state->rt_origin = Vector3(Math::round(cam.x / grid) * grid, 0.0, Math::round(cam.z / grid) * grid);
	}
	p_state->rt_origin_valid = grid > 0.0;
	trace_origin = p_state->rt_origin;
}

// The band only moves when the camera turns past half the guard or moves RT_CULL_BAND_MOVE metres, so a record
// culled against it stays outside the real frustum until then; a new band bumps the rt_generation of every
// instance whose MultiMesh culls, so their persistent slots are rebuilt against it.

void RenderRaytracing::_update_cull_band(RTViewportState *p_state, const RenderDataRD *p_render_data) {
	// A new band (or none) changes which records the culling instances keep: their slots are rebuilt.
	const auto bump_culling = [p_render_data]() {
		using GeometryInstance = RenderForwardClustered::GeometryInstanceForwardClustered;
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		const PagedArray<RenderGeometryInstance *> &instances = *p_render_data->rt_instances;
		for (uint64_t i = 0; i < instances.size(); i++) {
			GeometryInstance *inst = static_cast<GeometryInstance *>(instances[i]);
			if (inst && inst->data && inst->data->base_type == RSE::INSTANCE_MULTIMESH && mesh_storage->multimesh_rt_offscreen_cull(inst->data->base) > 0.0f) {
				inst->bump_rt_generation();
			}
		}
	};
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	const bool enabled = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/offscreen_record_cull");
	if (!enabled || !scene_data || scene_data->cam_orthogonal || scene_data->view_count > 1) {
		if (p_state->cull_band_valid) {
			bump_culling();
		}
		p_state->cull_band_valid = false;
		return;
	}
	const Transform3D &cam = scene_data->cam_transform;
	if (p_state->cull_band_valid) {
		const Vector3 f0 = -p_state->cull_band_camera.basis.get_column(2).normalized();
		const Vector3 f1 = -cam.basis.get_column(2).normalized();
		const Vector3 u0 = p_state->cull_band_camera.basis.get_column(1).normalized();
		const Vector3 u1 = cam.basis.get_column(1).normalized();
		const float turn_cos = Math::cos(Math::deg_to_rad(RT_CULL_BAND_TURN));
		if (f0.dot(f1) >= turn_cos && u0.dot(u1) >= turn_cos && cam.origin.distance_to(p_state->cull_band_camera.origin) <= RT_CULL_BAND_MOVE) {
			return;
		}
	}
	const Projection &proj = scene_data->cam_projection;
	const real_t fov = proj.get_fov(); // Horizontal, degrees.
	const real_t aspect = proj.get_aspect();
	if (!(fov > 0.0) || !(aspect > 0.0)) {
		if (p_state->cull_band_valid) {
			bump_culling();
		}
		p_state->cull_band_valid = false;
		return;
	}
	// Widen the horizontal and the vertical field each by the guard on both sides.
	const real_t fovy = Projection::get_fovy(fov, 1.0 / aspect);
	const real_t wide_x = MIN(fov + 2.0 * RT_CULL_BAND_GUARD, 179.0);
	const real_t wide_y = MIN(fovy + 2.0 * RT_CULL_BAND_GUARD, 179.0);
	Projection wide;
	wide.set_perspective(wide_y, Math::tan(Math::deg_to_rad(wide_x * 0.5)) / Math::tan(Math::deg_to_rad(wide_y * 0.5)), proj.get_z_near(), proj.get_z_far(), false);
	const Vector<Plane> planes = wide.get_projection_planes(cam);
	ERR_FAIL_COND(planes.size() < 6);
	p_state->cull_band_planes[0] = planes[Projection::PLANE_LEFT];
	p_state->cull_band_planes[1] = planes[Projection::PLANE_TOP];
	p_state->cull_band_planes[2] = planes[Projection::PLANE_RIGHT];
	p_state->cull_band_planes[3] = planes[Projection::PLANE_BOTTOM];
	p_state->cull_band_camera = cam;
	p_state->cull_band_valid = true;
	bump_culling();
}

// rendering/pathtracing/tiny_far_cull (docs/ideas/pt-tiny-far-cull.md): instances whose bounding sphere spans less than
// tiny_far_cull_pixels on screen (counting how far the lowest shadowing sun stretches their shadow) move to a
// camera-only lane of the TLAS mask. Camera rays, refraction and peels still meet them, so every pixel keeps them;
// shadow and bounce rays skip them, as Unreal's ray tracing culling angle does for whole instances.
void RenderRaytracing::_update_tiny_cull(RTViewportState *p_state, const RenderDataRD *p_render_data) {
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	const bool enabled = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/tiny_far_cull") && scene_data && !scene_data->cam_orthogonal &&
			scene_data->view_count == 1 && p_render_data->render_buffers.is_valid();
	p_state->shadow_groups.tiny_enabled = enabled;
	p_state->tiny_cull_valid = false;
	if (!enabled) {
		return;
	}
	const Projection &proj = scene_data->cam_projection;
	const real_t fov = proj.get_fov();
	const real_t aspect = proj.get_aspect();
	const int32_t height = p_render_data->render_buffers->get_target_size().y;
	const float pixels = MAX(GLOBAL_GET_CACHED(float, "rendering/pathtracing/tiny_far_cull_pixels"), 0.0f);
	if (!(fov > 0.0) || !(aspect > 0.0) || height <= 0 || !(pixels > 0.0f)) {
		return;
	}
	// Output pixels, not traced ones: the upscaler rebuilds detail at the output size.
	const real_t fovy = Projection::get_fovy(fov, 1.0 / aspect);
	p_state->tiny_cull_tan = pixels * float(Math::tan(Math::deg_to_rad(fovy * 0.5)) / real_t(height)); // Radius over distance.
	// A low sun stretches a small caster's shadow along the ground by up to 1 / sin(elevation); the lowest shadowing
	// directional light sets the stretch, capped at 10 (5.7 degrees).
	float stretch = 1.0f;
	RendererRD::LightStorage *ls = RendererRD::LightStorage::get_singleton();
	if (p_render_data->lights) {
		const PagedArray<RID> &lights = *p_render_data->lights;
		for (uint32_t li = 0; li < (uint32_t)lights.size(); li++) {
			const RID base = ls->light_instance_get_base_light(lights[li]);
			if (ls->light_get_type(base) != RSE::LIGHT_DIRECTIONAL || !ls->light_has_shadow(base)) {
				continue;
			}
			const Vector3 to_light = ls->light_instance_get_base_transform(lights[li]).basis.get_column(2).normalized();
			stretch = MAX(stretch, 1.0f / MAX(float(to_light.y), 0.1f));
		}
	}
	p_state->tiny_cull_stretch = stretch;
	p_state->tiny_cull_eye = scene_data->cam_transform.origin - trace_origin;
	p_state->tiny_cull_valid = true;
}

void RenderRaytracing::_apply_tiny_far_cull(RTViewportState *p_state, RTPersistentInstances *p_persistent) {
	LocalVector<RD::AccelerationStructureInstance> &entries = p_persistent ? p_persistent->tlas : tlas_instance_scratch;
	RTTinyLane &lane = p_state->tiny_lane;
	const uint8_t tiny = p_state->shadow_groups.tiny_bit;
	const uint32_t count = entries.size();
	const uint32_t persistent_end = p_persistent ? MIN(p_persistent->tlas_end, count) : 0;
	p_state->tiny_culled = 0;
	// Every slot written afresh, in another order (RTPersistentInstances::reset()): an entry is another instance's now, and
	// would take over that one's lane.
	if (p_persistent && p_persistent->changed_all) {
		lane.own_masks.clear();
	}
	// Entries hold their own masks here (RTTinyLane). Per-frame ones follow the slots and are new each frame.
	if (lane.own_masks.size() > persistent_end) {
		lane.own_masks.resize(persistent_end);
	}
	if (tiny == 0 || !p_state->tiny_cull_valid) {
		// The casters' groups took the lane's bit, or there is no size to measure against (orthogonal or stereo view).
		for (uint32_t i = 0; i < lane.own_masks.size(); i++) {
			if (lane.has(i)) {
				p_persistent->changed_tlas.push_back(i);
			}
		}
		lane.own_masks.clear();
		perf_feature_set(PERF_RT_TINY_TESTED, 0);
		perf_feature_set(PERF_RT_TINY_CULLED, 0);
		return;
	}
	const Vector3 eye = p_state->tiny_cull_eye + trace_origin;
	const float tan_cull = p_state->tiny_cull_tan;
	const float stretch = p_state->tiny_cull_stretch;
	for (uint32_t i = 0; i < count; i++) {
		RD::AccelerationStructureInstance &e = entries[i];
		bool want = false;
		// Opaque camera-visible entries only: shadow-only casters and transparent lanes keep their masks.
		if (e.blas.is_valid() && (e.mask & RT_VIS_BIT) != 0 && (e.mask & RT_MASK_TRANSPARENT) == 0) {
			// Of the entry's whole BLAS: a merged MultiMesh is as large as all its copies, not one.
			const RTInstanceBounds &bounds = i < persistent_end ? p_persistent->tlas_bounds[i] : tlas_instances.bounds[i - persistent_end];
			if (bounds.radius > 0.0f && Math::is_finite(bounds.radius)) {
				// Hysteresis on slots that persist: an entry leaves the lane only past 1.25 times the threshold.
				want = bounds.radius * stretch < tan_cull * (lane.has(i) ? 1.25f : 1.0f) * float(bounds.center.distance_to(eye));
			}
		}
		if (lane.move(i, e.mask, want, tiny) && i < persistent_end) {
			p_persistent->changed_tlas.push_back(i);
		}
		p_state->tiny_culled += want ? 1 : 0;
	}
	perf_feature_set(PERF_RT_TINY_TESTED, count);
	perf_feature_set(PERF_RT_TINY_CULLED, p_state->tiny_culled);
	// RT_TINY_FAR_CULL_STATS=1: entries on the lane every 8 frames.
	static const bool stats = !OS::get_singleton()->get_environment("RT_TINY_FAR_CULL_STATS").is_empty();
	if (stats && (Engine::get_singleton()->get_frames_drawn() % 8) == 0) {
		print_line(vformat("RT_TINY_FAR_CULL entries=%d culled=%d stretch=%.2f", count, p_state->tiny_culled, stretch));
	}
}

// The cage pass's level pick (docs/ideas/cage-lod.md): a copy takes the coarsest level whose measured error is under
// tet_cage_lod_pixel_error pixels at its distance. RT_CAGE_LOD=-1 keeps L0 and 0 to 3 forces a level, for A/B.
void RenderRaytracing::_update_cage_lod(const RenderDataRD *p_render_data) {
	static const int32_t env_mode = []() {
		const String env = OS::get_singleton()->get_environment("RT_CAGE_LOD");
		return env.is_empty() ? INT32_MIN : int32_t(CLAMP(env.to_int(), -1, 3));
	}();
	const Projection &proj = p_render_data->scene_data->cam_projection;
	const real_t fov = proj.get_fov();
	const real_t aspect = proj.get_aspect();
	const int32_t height = p_render_data->render_buffers.is_valid() ? p_render_data->render_buffers->get_target_size().y : 0;
	cage_lod_mode = env_mode != INT32_MIN ? env_mode : (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/tet_cage_lod") ? -2 : -1);
	cage_lod_tolerance = 0.0f;
	if (cage_lod_mode == -2 && (proj.is_orthogonal() || !(fov > 0.0) || !(aspect > 0.0) || height <= 0)) {
		cage_lod_mode = -1; // No size per metre to measure against.
	}
	if (cage_lod_mode == -2) {
		const real_t fovy = Projection::get_fovy(fov, 1.0 / aspect);
		const float pixel_per_metre = float(2.0 * Math::tan(Math::deg_to_rad(fovy * 0.5)) / real_t(height));
		cage_lod_tolerance = MAX(GLOBAL_GET_CACHED(float, "rendering/pathtracing/tet_cage_lod_pixel_error"), 0.0f) * pixel_per_metre;
	}
	cage_lod_off_view_scale = MAX(GLOBAL_GET_CACHED(float, "rendering/pathtracing/tet_cage_lod_off_view_scale"), 1.0f);
	cage_lod_camera = p_render_data->scene_data->cam_transform.origin - trace_origin;
}

RTViewportState *RenderRaytracing::build_tlas(const RenderDataRD *p_render_data, uint32_t p_rt_flags, LocalVector<RTCaptureRequest> &r_captures) {
	if (!p_render_data || !p_render_data->rt_instances) {
		return nullptr;
	}

	RTViewportState *state = _get_or_create_viewport_state(p_render_data);
	if (!state) {
		return nullptr;
	}

	// BERLENGA_TLAS_CPU_STATS=N: every N frames, the mean CPU time of each step of this function and what the TLAS
	// held (RT_TLAS_CPU line), to see how much of a CPU-bound frame filling the TLAS takes.
	static const int cpu_stats_interval = OS::get_singleton()->get_environment("BERLENGA_TLAS_CPU_STATS").to_int();
	uint64_t cpu_t[8] = {};
	cpu_t[0] = cpu_stats_interval > 0 ? OS::get_singleton()->get_ticks_usec() : 0;
	prepare_frame();
	mesh_group_build_first_use = mesh_group_use_counter;

	// Camera-relative tracing: positions go to the GPU as world minus an anchor snapped to a
	// grid on x and z, so 32-bit floats stay precise kilometres from the world origin. y stays
	// absolute, so heights (fog, user shaders) are exact. The anchor moves only when the camera
	// leaves its cell; a grid of 0 traces in absolute world positions.
	_update_trace_origin(state, p_render_data);
	state->merge_billboards.clear();
#ifdef RT_VALIDATION_ENABLED
	_rtv_begin_view();
#endif

	// Builds bundle if needed; live_ready_mask drives TLAS inclusion below.
	SceneShaderRaytracing::get_singleton()->ensure_pipeline_bundle(p_rt_flags);

	_refresh_custom_shader_slots();
	set_rest_view(p_render_data);
	_update_cage_lod(p_render_data);
	LocalVector<RID> cage_blas;
	RENDER_TIMESTAMP("RT Cage Builds");
	_build_requested_cages(cage_blas);
	_update_cage_table();
	cage_jobs.clear();
	cage_job_keys.clear();
	cage_job_scales.clear();
	cage_record_count = 0;
	cage_shared_entries.clear();
	cage_record_sources.clear();
	cage_record_source_slots.clear();
	mm_record_jobs.clear();
	mm_record_job_buffers.clear();
	rest_variant_build++;
	rest_variants_listed = 0;
	rest_variant_table.clear();
	rest_tile_table.clear();
	_apply_cage_lod_readbacks();
	_apply_rest_live_counts();
	_apply_coverage_readbacks();
	coverage_stats_rested = 0;
	const RTPlanContext ctx = _make_plan_context(p_render_data, p_rt_flags, &r_captures);
	RTTlasBuilder builder(*this, p_render_data, ctx, r_captures, state);
	for (const RID &blas : cage_blas) {
		builder.dirty_blas_list.push_back(blas);
	}
	cpu_t[1] = cpu_stats_interval > 0 ? OS::get_singleton()->get_ticks_usec() : 0;
	// GPU timestamps split what follows the capture draws (the "RT Vertex Capture" bucket ran to the BLAS build):
	// deformed surfaces' copies and swept spheres, the multimesh merges, the cage transforms.
	RENDER_TIMESTAMP("RT Gather Instances");
	builder.gather_instances(_open_plan_arena(state, p_render_data, ctx));
	cpu_t[2] = cpu_stats_interval > 0 ? OS::get_singleton()->get_ticks_usec() : 0;
	RENDER_TIMESTAMP("RT Multimesh Merge");
	builder.add_multimesh_surfaces();
	cpu_t[3] = cpu_stats_interval > 0 ? OS::get_singleton()->get_ticks_usec() : 0;
	builder.ensure_mm_record_view();
	_persistent_finish(state, builder.dirty_blas_list, builder.dirty_blas_update_list);
	builder.finish();
	SceneShaderRaytracing::get_singleton()->finalize_custom_shaders();

	state->transparent_instance_count = tlas_transparent_instances.blass.size() + (state->persistent && state->persistent->active ? state->persistent->active_transparent : 0);

	if (p_render_data->environment.is_valid() &&
			RendererEnvironmentStorage::get_singleton()->environment_get_pathtracing_debug_mode(p_render_data->environment) == SceneShaderRaytracing::RT_DEBUG_DYNAMIC_GEOMETRY) {
		_annotate_dynamic_geometry(builder.dirty_blas_list, builder.dirty_blas_update_list);
	}

	_bake_rest_patches();
	cpu_t[4] = cpu_stats_interval > 0 ? OS::get_singleton()->get_ticks_usec() : 0;
	const uint32_t frame_instances = tlas_instances.blass.size() + tlas_transparent_instances.blass.size();
	// A TLAS that failed to build must not be traced: its instances would index this frame's geometry and material tables.
	const Error build_err = build_acceleration_structures(state, builder.dirty_blas_list, builder.dirty_blas_update_list);
	cpu_t[5] = cpu_stats_interval > 0 ? OS::get_singleton()->get_ticks_usec() : 0;
	_record_memory_info(p_render_data);
	if (build_err != OK) {
		// The plants' BLASes and the patches queued this frame were not built.
		_drop_plant_blas(true);
		for (KeyValue<const void *, RestTile> &E : rest_tiles) {
			if (E.value.patch_frame == RSG::rasterizer->get_frame_number()) {
				E.value.patch_current = false;
			}
		}
		return nullptr;
	}
#ifdef RT_VALIDATION_ENABLED
	// Checked after the builds, so a failing view still keeps the caches that queued them consistent.
	if (rt_validation().strict && !_rtv_validate_view(state)) {
		return nullptr;
	}
#endif
	finalize_buffers(state);
	{
		const RTPersistentInstances *p = state->persistent && state->persistent->active ? state->persistent : nullptr;
		perf_feature_set(PERF_RT_SLOTS_KEPT, p ? int64_t(p->enabled_instances) - int64_t(p->written_instances) : 0);
		perf_feature_set(PERF_RT_SLOTS_WRITTEN, p ? p->written_instances : 0);
		perf_feature_set(PERF_RT_ENTRIES_PER_FRAME, frame_instances);
	}
	if (cpu_stats_interval > 0) {
		cpu_t[6] = OS::get_singleton()->get_ticks_usec();
		// Sums over the interval: cages+plan context, gather (plan + apply), multimesh, finish, AS build (instance
		// conversion, keyed upload, BLAS/TLAS recording), finalize (geometry rows, materials).
		static uint64_t sums[6] = {};
		static uint64_t instances_sum = 0, frame_sum = 0, kept_sum = 0, moved_sum = 0, written_sum = 0, rows_sum = 0, captures_sum = 0, cage_captures_sum = 0;
		static int frames = 0;
		for (int i = 0; i < 6; i++) {
			sums[i] += cpu_t[i + 1] - cpu_t[i];
		}
		const RTPersistentInstances *p = state->persistent && state->persistent->active ? state->persistent : nullptr;
		frame_sum += frame_instances;
		kept_sum += p ? p->enabled_instances - p->written_instances : 0;
		moved_sum += p ? p->moved : 0;
		written_sum += p ? p->written_instances : 0;
		instances_sum += frame_instances + (p ? p->enabled_instances : 0);
		rows_sum += geometry_data.size();
		captures_sum += r_captures.size();
		for (const RTCaptureRequest &request : r_captures) {
			cage_captures_sum += request.cage_corners ? 1 : 0;
		}
		if (++frames >= cpu_stats_interval) {
			const double n = frames;
			const auto ms = [&](int i) { return double(sums[i]) / 1000.0 / n; };
			print_line(vformat("RT_TLAS_CPU frames=%d total_ms=%.3f cages_ms=%.3f gather_ms=%.3f multimesh_ms=%.3f finish_ms=%.3f as_build_ms=%.3f finalize_ms=%.3f instances=%d per_frame_instances=%d slot_kept=%d slot_moved=%d slot_written=%d frame_rows=%d captures=%d cage_captures=%d",
					frames, ms(0) + ms(1) + ms(2) + ms(3) + ms(4) + ms(5), ms(0), ms(1), ms(2), ms(3), ms(4), ms(5), int(instances_sum / frames), int(frame_sum / frames), int(kept_sum / frames), int(moved_sum / frames), int(written_sum / frames), int(rows_sum / frames), int(captures_sum / frames), int(cage_captures_sum / frames)));
			if (state->persistent) {
				RTPersistentInstances &q = *state->persistent;
				String causes;
				for (uint32_t &count : q.reset_causes) {
					causes += vformat("%s%d", causes.is_empty() ? "" : ",", count);
					count = 0;
				}
				print_line(vformat("RT_TLAS_RESET frames=%d kept_rows_sent_mb=%.3f frame_rows_sent_mb=%.3f tlas_entries_sent=%d; resets by cause (pipeline flags, hit groups, capture mode, camera layers, LOD on, all cages, tiny lane, merge cap, GPU records, any key input, caster masks, compaction): %s",
						frames, double(q.uploaded_static_bytes) / 1e6 / n, double(q.uploaded_frame_bytes) / 1e6 / n, int64_t(q.uploaded_entries / frames), causes));
				q.uploaded_static_bytes = q.uploaded_frame_bytes = q.uploaded_entries = 0;
			}
			String sites;
			for (uint32_t s = 0; s < RT_ROW_SITES; s++) {
				sites += (s ? "," : "") + itos(int64_t(rt_rows_by_site[s].exchange(0, std::memory_order_relaxed) / frames));
			}
			print_line("RT_TLAS_ROWS rows per frame by caller (site 0 = unlabelled): " + sites);
			String mm;
			for (uint32_t p = 0; p < RT_MM_PHASES; p++) {
				mm += vformat("%s%.3f", p ? "," : "", double(rt_mm_us[p]) / 1000.0 / n);
				rt_mm_us[p] = 0;
			}
			print_line(vformat("RT_TLAS_MM ms per frame (filter+jobs, merged, dice, rest sets, expand rest-variants, expand GPU records, expand CPU copies, slots): %s; expanded surfaces/copies a frame: rest variants %d/%d, GPU records %d/%d, CPU %d/%d", mm,
					int64_t(rt_mm_calls[4] / frames), int64_t(rt_mm_copies[4] / frames), int64_t(rt_mm_calls[5] / frames), int64_t(rt_mm_copies[5] / frames), int64_t(rt_mm_calls[6] / frames), int64_t(rt_mm_copies[6] / frames)));
			for (uint32_t p = 0; p < RT_MM_PHASES; p++) {
				rt_mm_calls[p] = 0;
				rt_mm_copies[p] = 0;
			}
			print_line(vformat("RT_GRASS_PATCHES a frame: tiles %d with %d blades as one instance each, tiles %d with %d blades as an instance a blade; patches baked %d of %d triangles",
					int64_t(rest_patch_stats[0] / frames), int64_t(rest_patch_stats[1] / frames), int64_t(rest_patch_stats[2] / frames), int64_t(rest_patch_stats[3] / frames), int64_t(rest_patch_stats[4]), int64_t(rest_patch_stats[5])));
			for (uint64_t &v : rest_patch_stats) {
				v = 0;
			}
			print_line(vformat("RT_PLANT_BLAS a frame: %d entries (%d of swaying plants) instead of %d for their parts, %d parts waiting; %d BLASes held; triangles built %d, refitted a frame %d",
					int64_t(plant_blas_stats[0] / frames), int64_t(plant_blas_stats[4] / frames), int64_t(plant_blas_stats[1] / frames), int64_t(plant_blas_stats[2] / frames), plant_blas.size(), int64_t(plant_blas_stats[3]), int64_t(plant_blas_stats[5] / frames)));
			for (uint64_t &v : plant_blas_stats) {
				v = 0;
			}
			print_line(vformat("RT_TLAS_MERGE merged BLAS calls, rebakes, merge dispatches and capture copies a frame, ms recording them, ms in the calls: %d, %d, %d, %.3f, %.3f",
					int64_t(rt_merge_stats[0] / frames), int64_t(rt_merge_stats[1] / frames), int64_t(rt_merge_stats[2] / frames), double(rt_merge_stats[3]) / 1000.0 / n, double(rt_merge_stats[4]) / 1000.0 / n));
			for (uint64_t &v : rt_merge_stats) {
				v = 0;
			}
			print_line(vformat("RT_TLAS_MERGE_KINDS merged surfaces a frame (static, captured, captured split, captured parts, parts per owner record, particles, billboards): %d, %d, %d, %d, %d, %d, %d",
					int64_t(rt_merge_kinds[0] / frames), int64_t(rt_merge_kinds[1] / frames), int64_t(rt_merge_kinds[2] / frames), int64_t(rt_merge_kinds[3] / frames),
					int64_t(rt_merge_kinds[4] / frames), int64_t(rt_merge_kinds[5] / frames), int64_t(rt_merge_kinds[6] / frames)));
			for (uint64_t &v : rt_merge_kinds) {
				v = 0;
			}
			print_line(vformat("RT_TLAS_GATHER ms per frame (kinds+masks, plan, lookup, procedural, MultiMesh surfaces, meshes): %.3f,%.3f,%.3f,%.3f,%.3f,%.3f; instances a frame: procedural %d, MultiMesh %d, mesh %d",
					double(rt_gather_us[0]) / 1000.0 / n, double(rt_gather_us[1]) / 1000.0 / n, double(rt_gather_us[2]) / 1000.0 / n, double(rt_gather_us[3]) / 1000.0 / n, double(rt_gather_us[4]) / 1000.0 / n, double(rt_gather_us[5]) / 1000.0 / n,
					int64_t(rt_gather_count[3] / frames), int64_t(rt_gather_count[4] / frames), int64_t(rt_gather_count[5] / frames)));
			for (uint32_t p = 0; p < RT_GATHER_PHASES; p++) {
				rt_gather_us[p] = 0;
				rt_gather_count[p] = 0;
			}
			String keep;
			for (uint32_t k = 0; k < RT_KEEP_KINDS; k++) {
				keep += vformat("%s%d (MultiMesh %d)", k ? ", " : "", int64_t(rt_keep_counts[k] / frames), int64_t(rt_keep_counts_by_type[k][1] / frames));
				rt_keep_counts[k] = 0;
				rt_keep_counts_by_type[k][0] = rt_keep_counts_by_type[k][1] = 0;
			}
			String refusals;
			for (uint32_t r = 0; r < RT_MM_REFUSALS; r++) {
				refusals += vformat("%s%d", r ? "," : "", int64_t(rt_mm_refusals[r] / frames));
				rt_mm_refusals[r] = 0;
			}
			String mesh_refusals;
			for (uint32_t r = 0; r < RT_MESH_REFUSALS; r++) {
				mesh_refusals += vformat("%s%d", r ? "," : "", int64_t(rt_mesh_refusals[r] / frames));
				rt_mesh_refusals[r] = 0;
			}
			print_line("RT_TLAS_MESH_REFUSE mesh instances written a frame by why their slot wasn't stored (stored, no slot, skinned, hit group pending, captured, billboard, deformed, animated cage, level loading): " + mesh_refusals);
			print_line("RT_TLAS_MM_REFUSE MultiMeshes a frame by why their slot wasn't stored (stored, particles, hit group pending, captured, trails, waits capture, billboard, no instance data, merged, no slot, GPU job provisional, cage jobs, expansion incomplete, source, rest variants, cage pending, records moved): " + refusals);
			print_line("RT_TLAS_KEEP instances a frame by slot outcome (kept, no slot, not live or motion, changed, LOD switch, material, null, no rt_index, rest woke, capture lost): " + keep);
			// What the geometry rows hold this frame (docs/ideas/pt-light-ray-cost.md, "The megakernel's pt_state"): rows
			// with a MultiMesh record address, and how many rows would stay if rows differing only in that address and
			// its record layout were one (the room a shared row per surface leaves).
			{
				const RT_GeometryData *persistent_rows = p ? p->rows.ptr() : nullptr;
				const uint32_t persistent_count = p ? p->rows_end : 0;
				HashSet<uint64_t> distinct;
				HashMap<uint32_t, uint32_t> record_kinds; // Rows with a record address by geometry flags (bit 31: merged copies).
				uint64_t with_records = 0;
				const auto visit = [&](const RT_GeometryData &p_row) {
					RT_GeometryData row = p_row;
					if (row.instance_data_address != 0) {
						with_records++;
						const uint32_t kind = (row.flags & ~uint32_t(RT_GEOM_FLAG_FACING_INVERTED | RT_GEOM_FLAG_SIDE_CHECK | RT_GEOM_FLAG_SELF_SHADOWING)) | (row.instance_data_primitive_divisor != 0 ? 0x80000000u : 0u);
						uint32_t *count = record_kinds.getptr(kind);
						if (count) {
							(*count)++;
						} else {
							record_kinds.insert(kind, 1);
						}
					}
					row.instance_data_address = 0;
					row.instance_data_layout = 0;
					distinct.insert(uint64_t(hash_murmur3_buffer(&row, sizeof(row))) << 32 | hash_murmur3_buffer(&row, sizeof(row), 0x9e3779b9u));
				};
				for (uint32_t r = 0; r < persistent_count; r++) {
					visit(persistent_rows[r]);
				}
				for (const RT_GeometryData &row : geometry_data) {
					visit(row);
				}
				const double n_frames = MAX(frames, 1);
				print_line(vformat("RT_TLAS_ROWS persistent=%d frame=%d with_records=%d distinct_without_records=%d row_bytes=%d cpu_copies_by_reason other=%d resting=%d cage=%d billboard=%d transparent=%d moving=%d emissive=%d no_gpu_pass=%d",
						persistent_count, geometry_data.size(), with_records, distinct.size(), int(sizeof(RT_GeometryData)),
						int(cpu_copy_rows[0] / n_frames), int(cpu_copy_rows[1] / n_frames), int(cpu_copy_rows[2] / n_frames), int(cpu_copy_rows[3] / n_frames),
						int(cpu_copy_rows[4] / n_frames), int(cpu_copy_rows[5] / n_frames), int(cpu_copy_rows[6] / n_frames), int(cpu_copy_rows[7] / n_frames)));
				for (uint64_t &c : cpu_copy_rows) {
					c = 0;
				}
				String kinds;
				for (const KeyValue<uint32_t, uint32_t> &kv : record_kinds) {
					kinds += vformat(" 0x%x=%d", kv.key, kv.value);
				}
				print_line("RT_TLAS_ROWS record_rows_by_flags" + kinds);
			}
			for (int i = 0; i < 6; i++) {
				sums[i] = 0;
			}
			instances_sum = frame_sum = kept_sum = moved_sum = written_sum = rows_sum = captures_sum = cage_captures_sum = 0;
			frames = 0;
		}
	}

	return state;
}

void RenderRaytracing::_record_memory_info(const RenderDataRD *p_render_data) const {
	if (!p_render_data->render_info) {
		return;
	}
	const auto kb = [](uint64_t p_bytes) {
		return int(MIN((p_bytes + 999) / 1000, uint64_t(INT32_MAX)));
	};
	const RD::AccelerationStructureScratchUsage scratch = RD::get_singleton()->acceleration_structure_get_scratch_usage();
	int *info = p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE];
	info[RSE::VIEWPORT_RENDER_INFO_RT_SCRATCH_USED_KB] = kb(scratch.used);
	info[RSE::VIEWPORT_RENDER_INFO_RT_SCRATCH_SIZE_KB] = kb(scratch.size);
	info[RSE::VIEWPORT_RENDER_INFO_RT_SCRATCH_ROLLOVERS] = int(scratch.rollovers);
	info[RSE::VIEWPORT_RENDER_INFO_RT_CAPTURE_ARENA_USED_KB] = kb(capture_arena_used);
	info[RSE::VIEWPORT_RENDER_INFO_RT_CAPTURE_ARENA_SIZE_KB] = kb(capture_arena_capacity);
}

void RenderRaytracing::_annotate_dynamic_geometry(const LocalVector<RID> &p_built, const LocalVector<RID> &p_refit) {
	dynamic_geometry_debug.begin_frame(RSG::rasterizer->get_frame_number());
	for (const RID &blas : p_built) {
		dynamic_geometry_debug.record_build(blas);
	}
	for (const RID &blas : p_refit) {
		dynamic_geometry_debug.record_refit(blas);
	}
	// Instances own consecutive geometry entries, starting at their custom index.
	const uint32_t instance_count = tlas_instances.blass.size();
	for (uint32_t i = 0; i < instance_count; i++) {
		const uint32_t end = i + 1 < instance_count ? tlas_instances.custom_indices[i + 1] : geometry_data.size();
		for (uint32_t g = tlas_instances.custom_indices[i]; g < end; g++) {
			RT_GeometryData &geometry = geometry_data[g];
			const bool captured = geometry.flags & RT_GEOM_FLAG_CAPTURED;
			const bool dynamic = geometry.flags & RT_GEOM_FLAG_DEFORMED;
			geometry.debug_state = RTDynamicGeometryDebug::pack(dynamic_geometry_debug.observe(tlas_instances.blass[i], captured, motion_indices[g] >= 0, dynamic));
		}
	}
}

// ---------------------------------------------------------------------------
// Decal volumes
// ---------------------------------------------------------------------------

void RenderRaytracing::_ensure_decal_box_blas() {
	if (decal_box_blas.is_valid()) {
		return;
	}
	RD *rd = RD::get_singleton();

	// uv_local box of a decal: x/z in [0, 1], y in [-1, 1].
	const float box[6] = { 0.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f };
	Vector<uint8_t> bytes;
	bytes.resize(sizeof(box));
	memcpy(bytes.ptrw(), box, sizeof(box));
	decal_box_aabb_buffer = rd->storage_buffer_create(sizeof(box), bytes, 0,
			RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	ERR_FAIL_COND(!decal_box_aabb_buffer.is_valid());
	rd->set_resource_name(decal_box_aabb_buffer, "RT Decal Box AABB");

	RD::AccelerationStructureGeometry geom;
	geom.type = RD::AccelerationStructureGeometry::TYPE_AABBS;
	geom.geometry.aabbs.buffer = decal_box_aabb_buffer;
	geom.geometry.aabbs.count = 1;
	geom.geometry.aabbs.stride = sizeof(box);
	decal_box_blas = rd->blas_create({ &geom, 1 }, RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT);
	ERR_FAIL_COND(!decal_box_blas.is_valid());
	rd->set_resource_name(decal_box_blas, "RT Decal Box BLAS");
	ERR_FAIL_COND_MSG(_rt_blas_build(decal_box_blas) != OK, "Couldn't build the decal box BLAS; decals won't be path traced.");
}

void RenderRaytracing::_free_decal_box_blas() {
	// The BLAS goes first: freeing its input buffer frees it implicitly.
	if (decal_box_blas.is_valid()) {
		RD::get_singleton()->free_rid(decal_box_blas);
		decal_box_blas = RID();
	}
	if (decal_box_aabb_buffer.is_valid()) {
		RD::get_singleton()->free_rid(decal_box_aabb_buffer);
		decal_box_aabb_buffer = RID();
	}
}

const RenderRaytracing::DecalCacheEntry &RenderRaytracing::_get_decal_cache_entry(const RendererRD::TextureStorage::DecalSortInfo &p_info) {
	const uint32_t index = p_info.instance.get_local_index();
	if (index >= decal_cache.size()) {
		decal_cache.resize(index + 1);
	}
	DecalCacheEntry &entry = decal_cache[index];
	const uint64_t bindless_version = bindless_block ? bindless_block->get_version() : 0;
	if (entry.instance == p_info.instance && entry.version == p_info.version && entry.bindless_version == bindless_version) {
		return entry;
	}

	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	RendererRD::TextureStorage::DecalWorldInfo info;
	texture_storage->decal_instance_get_world_info(p_info.instance, info);

	RT_DecalData &d = entry.data;
	RendererRD::MaterialStorage::store_transform_transposed_3x4(info.world_to_box, d.world_to_box);
	for (int i = 0; i < 3; i++) {
		const Vector3 column = info.normal_basis.get_column(i);
		d.normal_basis[i * 4 + 0] = column.x;
		d.normal_basis[i * 4 + 1] = column.y;
		d.normal_basis[i * 4 + 2] = column.z;
		d.normal_basis[i * 4 + 3] = 0.0f;
		d.normal[i] = info.normal[i];
	}
	d.normal_fade = info.normal_fade;
	d.modulate[0] = info.modulate.r;
	d.modulate[1] = info.modulate.g;
	d.modulate[2] = info.modulate.b;
	d.modulate[3] = info.modulate.a;
	d.emission_energy = info.emission_energy;
	d.albedo_mix = info.albedo_mix;
	d.upper_fade = info.upper_fade;
	d.lower_fade = info.lower_fade;
	d.mask = info.cull_mask;
	for (int i = 0; i < RSE::DECAL_TEXTURE_MAX; i++) {
		const bool srgb = i == RSE::DECAL_TEXTURE_ALBEDO || i == RSE::DECAL_TEXTURE_EMISSION;
		const RID rd_texture = info.textures[i].is_valid() ? texture_storage->texture_get_rd_texture(info.textures[i], srgb) : RID();
		d.textures[i] = (bindless_block && rd_texture.is_valid()) ? bindless_block->add_texture(rd_texture) : RT_DECAL_NO_TEXTURE;
	}

	entry.instance = p_info.instance;
	entry.version = p_info.version;
	// add_texture() may have bumped the version; the indices above stay valid.
	entry.bindless_version = bindless_block ? bindless_block->get_version() : 0;
	entry.box_transform = info.box_transform;
	return entry;
}

// Elements behind the camera fade from 1 to RT_BEHIND_CAMERA_PENALTY over RT_BEHIND_CAMERA_BUFFER meters.
static constexpr float RT_BEHIND_CAMERA_PENALTY = 0.05f;
static constexpr float RT_BEHIND_CAMERA_BUFFER = 20.0f;
// Bonus for decals selected last frame, so the set doesn't flicker at the budget edge.
static constexpr float RT_DECAL_HYSTERESIS = 1.25f;

// p_forward_depth is positive in front of the camera.
static float _rt_behind_camera_factor(float p_forward_depth) {
	const float t = CLAMP((p_forward_depth + RT_BEHIND_CAMERA_BUFFER) / RT_BEHIND_CAMERA_BUFFER, 0.0f, 1.0f);
	return Math::lerp(RT_BEHIND_CAMERA_PENALTY, 1.0f, t);
}

// Projected solid angle proxy of a bounding sphere, clamped when the camera is inside it.
static float _rt_solid_angle(float p_distance, float p_radius) {
	const float d = MAX(p_distance, p_radius);
	if (d <= 0.0f) {
		return 0.0f;
	}
	return float(Math::PI) * p_radius * p_radius / (d * d);
}

static float _rt_decal_score(float p_solid_angle, float p_fade, float p_forward_depth, bool p_was_selected) {
	return p_solid_angle * p_fade * _rt_behind_camera_factor(p_forward_depth) * (p_was_selected ? RT_DECAL_HYSTERESIS : 1.0f);
}

struct RTDecalByScore {
	bool operator()(const RTDecalCandidate &p_a, const RTDecalCandidate &p_b) const { return p_a.score > p_b.score; }
};

struct RTDecalSortKeyBits {
	uint32_t operator()(const RTDecalCandidate &p_candidate) const { return radix_sort_key_float(p_candidate.sort_key); }
};

// Keeps the p_budget highest scoring candidates, ordered by blend key.
static void _rt_select_decals(LocalVector<RTDecalCandidate> &r_candidates, uint32_t p_budget, LocalVector<RTDecalCandidate> &r_scratch) {
	if (r_candidates.size() > p_budget) {
		SortArray<RTDecalCandidate, RTDecalByScore> by_score;
		by_score.nth_element(0, r_candidates.size(), p_budget, r_candidates.ptr());
		r_candidates.resize(p_budget);
	}
	r_scratch.resize(r_candidates.size());
	RadixSort<RTDecalCandidate, RTDecalSortKeyBits> by_key;
	by_key.sort(r_candidates.ptr(), r_scratch.ptr(), r_candidates.size());
}

void RenderRaytracing::build_decal_volumes(RTViewportState *p_state, const RenderDataRD *p_render_data) {
	ERR_FAIL_NULL(p_state);
	ERR_FAIL_NULL(p_render_data);
	RENDER_TIMESTAMP("RT Decal Volumes");

	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	const uint32_t budget = (uint32_t)MAX(0, GLOBAL_GET_CACHED(int, "rendering/pathtracing/max_decals"));
	const Transform3D &cam_xform = p_render_data->scene_data->cam_transform;
	const Vector3 cam_forward = -cam_xform.basis.get_column(2).normalized();

	const uint32_t source_count = p_render_data->rt_decals ? p_render_data->rt_decals->size() : 0;
	decal_infos.resize(source_count);
	uint32_t valid_count = 0;
	for (uint32_t i = 0; i < source_count; i++) {
		if (texture_storage->decal_instance_get_sort_info((*p_render_data->rt_decals)[i], cam_xform.origin, decal_infos[valid_count])) {
			valid_count++;
		}
	}
	decal_infos.resize(valid_count);

	// Scores only matter when the budget drops decals.
	const bool over_budget = decal_infos.size() > budget;
	decal_candidates.resize(decal_infos.size());
	for (uint32_t i = 0; i < decal_infos.size(); i++) {
		const RendererRD::TextureStorage::DecalSortInfo &info = decal_infos[i];
		RTDecalCandidate &candidate = decal_candidates[i];
		candidate.source = i;
		candidate.sort_key = info.sort_key;
		candidate.score = over_budget
				? _rt_decal_score(_rt_solid_angle(info.distance, info.radius), info.fade, (info.position - cam_xform.origin).dot(cam_forward), p_state->selected_decals.has(info.instance))
				: 0.0f;
	}
	decal_sort_scratch.resize(MIN(decal_candidates.size(), budget));
	_rt_select_decals(decal_candidates, budget, decal_sort_scratch);

	p_state->selected_decals.clear();
	if (over_budget) {
		for (const RTDecalCandidate &candidate : decal_candidates) {
			p_state->selected_decals.insert(decal_infos[candidate.source].instance);
		}
	}

	_ensure_decal_box_blas();

	const uint32_t count = decal_candidates.size();
	decal_data.resize(MAX(count, 1u));
	decal_instances.blass.resize(count);
	decal_instances.transforms.resize(count);
	decal_instances.flags.resize(count);
	decal_instances.masks.resize(count);
	decal_instances.sbt_offsets.resize(count);
	decal_instances.custom_indices.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		const RendererRD::TextureStorage::DecalSortInfo &info = decal_infos[decal_candidates[i].source];
		const DecalCacheEntry &entry = _get_decal_cache_entry(info);
		RT_DecalData &d = decal_data[i];
		d = entry.data;
		d.modulate[3] *= info.fade;
		d.emission_energy *= info.fade;
		// world_to_box takes trace positions (world minus the anchor): its offset gains M * anchor.
		for (int r = 0; r < 3; r++) {
			d.world_to_box[r * 4 + 3] += d.world_to_box[r * 4 + 0] * trace_origin.x + d.world_to_box[r * 4 + 1] * trace_origin.y + d.world_to_box[r * 4 + 2] * trace_origin.z;
		}
		decal_instances.transforms[i] = entry.box_transform;
		decal_instances.blass[i] = decal_box_blas;
		decal_instances.flags[i] = 0;
		decal_instances.masks[i] = RT_VOLUME_MASK_DECAL;
		decal_instances.sbt_offsets[i] = 0;
		decal_instances.custom_indices[i] = i;
	}
	p_state->decal_count = count;

	const uint32_t buffer_size = decal_data.size() * sizeof(RT_DecalData);
	if (buffer_size > p_state->decal_buffer_capacity) {
		if (p_state->decal_buffer.is_valid()) {
			RD::get_singleton()->free_rid(p_state->decal_buffer);
		}
		p_state->decal_buffer_capacity = buffer_size;
		p_state->decal_buffer = RD::get_singleton()->storage_buffer_create(buffer_size);
		RD::get_singleton()->set_resource_name(p_state->decal_buffer, "RT Decal Buffer");
	}
	if (count > 0) {
		RD::get_singleton()->buffer_update(p_state->decal_buffer, 0, count * sizeof(RT_DecalData), decal_data.ptr());
	}

	// Built even when empty so the closest-hit binding stays valid.
	_build_one_tlas(p_state->decal_tlas, p_state->decal_tlas_max_instances, decal_instances, "RT Decal TLAS");
}

// ---------------------------------------------------------------------------
// Light gathering
// ---------------------------------------------------------------------------

// The lights the shaders pick from at a point: a grid over the lights' reach around the
// camera (at most RT_LIGHT_GRID_HALF_EXTENT on each axis, so cells stay small in a large
// world), each cell listing the lights whose range sphere meets it, after the world-space
// light grids of ReGIR (Boksansky, Jukarainen & Wyman, "Rendering Many Lights with
// Grid-Based Reservoirs", Ray Tracing Gems II, 2021) and of clustered shading (Olsson,
// Billeter & Assarsson 2012). Positional lights without a range are in every cell's
// list; directional lights are sampled on their own and left out. The shaders
// resample a few candidates from the point's list by their unshadowed contribution (Talbot et al., "Importance Resampling for Global
// Illumination", EGSR 2005), so a point near ten of a thousand lights picks among those
// ten. A point outside the grid picks from the far list: the lights whose reach leaves
// the grid. Layout, in uints:
//   [0..2] cells along x, y, z (0: no grid), [3] the global count G,
//   [4..6] the grid's origin, [7] 1 / cell size (floats' bits), [8] the far count F,
//   [9] the emissive section's start (append_emissive_lights; 0: none), [10] its pool of points' (0: none),
//   [11] the uints of all of it, with what the GPU fills in (0: this array's),
//   [H, H + G) the global lights' indices (H = RT_LIGHT_GRID_HEADER),
//   [H + G, H + G + F) the far lights' indices,
//   [H + G + F, + cells + 1) each cell's start in this array, then its end,
//   then the cells' lists.
void RenderRaytracing::build_light_grid(const RT_LightData *p_lights, uint32_t p_count, const Vector3 &p_camera, LocalVector<uint32_t> &r_grid) {
	r_grid.clear();
	LocalVector<uint32_t> global;
	LocalVector<uint32_t> bounded;
	LocalVector<float> ranges;
	AABB bounds;
	for (uint32_t i = 0; i < p_count; i++) {
		const RT_LightData &l = p_lights[i];
		if (l.masks.type == RT_LIGHT_TYPE_DIRECTIONAL) {
			continue; // Sampled in their own group.
		}
		if (l.range <= 0.0f) {
			global.push_back(i);
			continue;
		}
		float r = l.range;
		AABB a(Vector3(l.position[0], l.position[1], l.position[2]) - Vector3(r, r, r), Vector3(r, r, r) * 2.0f);
		bounds = bounded.is_empty() ? a : bounds.merge(a);
		bounded.push_back(i);
		ranges.push_back(r);
	}

	r_grid.resize(RT_LIGHT_GRID_HEADER);
	for (uint32_t i = 0; i < RT_LIGHT_GRID_HEADER; i++) {
		r_grid[i] = 0;
	}
	r_grid[3] = global.size();
	for (uint32_t i = 0; i < global.size(); i++) {
		r_grid.push_back(global[i]);
	}
	if (bounded.is_empty()) {
		return;
	}

	// The grid covers the lights' reach within RT_LIGHT_GRID_HALF_EXTENT of the camera.
	const float half = (float)RT_LIGHT_GRID_HALF_EXTENT;
	const AABB around(p_camera - Vector3(half, half, half), Vector3(half, half, half) * 2.0f);
	if (!bounds.intersects(around)) {
		bounds = AABB(p_camera, Vector3());
	} else {
		bounds = bounds.intersection(around);
	}
	bounds.size = bounds.size.max(Vector3(0.01f, 0.01f, 0.01f));
	// The lights reaching past the grid, for the points outside it.
	LocalVector<uint32_t> far;
	for (uint32_t bi = 0; bi < bounded.size(); bi++) {
		const RT_LightData &l = p_lights[bounded[bi]];
		const float r = l.range;
		const AABB a(Vector3(l.position[0], l.position[1], l.position[2]) - Vector3(r, r, r), Vector3(r, r, r) * 2.0f);
		if (!bounds.encloses(a)) {
			far.push_back(bounded[bi]);
		}
	}
	r_grid[8] = far.size();
	for (uint32_t i = 0; i < far.size(); i++) {
		r_grid.push_back(far[i]);
	}

	// Cells about the size of a light's reach: smaller ones list each light many times,
	// larger ones list lights that reach only a corner of them.
	ranges.sort();
	float cell = ranges[ranges.size() / 2] * 0.75f;
	Vector3 extent = bounds.size;
	cell = MAX(cell, Math::pow(MAX(float(extent.x * extent.y * extent.z), 1e-3f) / float(RT_LIGHT_GRID_MAX_CELLS), 1.0f / 3.0f));
	cell = MAX(cell, 0.25f);

	const uint32_t list_base = RT_LIGHT_GRID_HEADER + global.size() + far.size();
	LocalVector<uint32_t> counts;
	uint32_t dims[3] = {};
	for (int attempt = 0; attempt < 16; attempt++) {
		for (int a = 0; a < 3; a++) {
			dims[a] = CLAMP((uint32_t)Math::ceil(extent[a] / cell), 1u, 1024u);
		}
		uint64_t cells = uint64_t(dims[0]) * dims[1] * dims[2];
		if (cells > RT_LIGHT_GRID_MAX_CELLS) {
			cell *= 1.25f;
			continue;
		}
		counts.resize(cells);
		for (uint32_t c = 0; c < cells; c++) {
			counts[c] = 0;
		}
		uint64_t entries = 0;
		for (uint32_t bi = 0; bi < bounded.size(); bi++) {
			const RT_LightData &l = p_lights[bounded[bi]];
			Vector3 p(l.position[0], l.position[1], l.position[2]);
			float r = l.range;
			int lo[3], hi[3];
			for (int a = 0; a < 3; a++) {
				lo[a] = CLAMP((int)Math::floor((p[a] - r - bounds.position[a]) / cell), 0, (int)dims[a] - 1);
				hi[a] = CLAMP((int)Math::floor((p[a] + r - bounds.position[a]) / cell), 0, (int)dims[a] - 1);
			}
			for (int z = lo[2]; z <= hi[2]; z++) {
				for (int y = lo[1]; y <= hi[1]; y++) {
					for (int x = lo[0]; x <= hi[0]; x++) {
						// the sphere against the cell's box
						Vector3 cmin = bounds.position + Vector3(x, y, z) * cell;
						Vector3 q = p.clamp(cmin, cmin + Vector3(cell, cell, cell));
						if (q.distance_squared_to(p) > r * r) {
							continue;
						}
						counts[x + dims[0] * (y + dims[1] * z)]++;
						entries++;
					}
				}
			}
		}
		if (entries > RT_LIGHT_GRID_MAX_ENTRIES) {
			cell *= 1.5f;
			continue;
		}

		// the cells' starts, then the lists
		const uint32_t start = list_base + cells + 1;
		r_grid.resize(start + entries);
		uint32_t at = start;
		for (uint32_t c = 0; c < cells; c++) {
			r_grid[list_base + c] = at;
			at += counts[c];
			counts[c] = r_grid[list_base + c]; // now the cell's fill position
		}
		r_grid[list_base + cells] = at;
		for (uint32_t bi = 0; bi < bounded.size(); bi++) {
			const RT_LightData &l = p_lights[bounded[bi]];
			Vector3 p(l.position[0], l.position[1], l.position[2]);
			float r = l.range;
			int lo[3], hi[3];
			for (int a = 0; a < 3; a++) {
				lo[a] = CLAMP((int)Math::floor((p[a] - r - bounds.position[a]) / cell), 0, (int)dims[a] - 1);
				hi[a] = CLAMP((int)Math::floor((p[a] + r - bounds.position[a]) / cell), 0, (int)dims[a] - 1);
			}
			for (int z = lo[2]; z <= hi[2]; z++) {
				for (int y = lo[1]; y <= hi[1]; y++) {
					for (int x = lo[0]; x <= hi[0]; x++) {
						Vector3 cmin = bounds.position + Vector3(x, y, z) * cell;
						Vector3 q = p.clamp(cmin, cmin + Vector3(cell, cell, cell));
						if (q.distance_squared_to(p) > r * r) {
							continue;
						}
						r_grid[counts[x + dims[0] * (y + dims[1] * z)]++] = bounded[bi];
					}
				}
			}
		}
		r_grid[0] = dims[0];
		r_grid[1] = dims[1];
		r_grid[2] = dims[2];
		float origin[3] = { float(bounds.position.x), float(bounds.position.y), float(bounds.position.z) };
		float inv_cell = 1.0f / cell;
		memcpy(&r_grid[4], origin, sizeof(origin));
		memcpy(&r_grid[7], &inv_cell, sizeof(float));
		return;
	}
	// No grid fits: every bounded light goes in the global list.
	r_grid.resize(RT_LIGHT_GRID_HEADER);
	r_grid[3] = global.size() + bounded.size();
	r_grid[8] = 0;
	for (uint32_t i = 0; i < global.size(); i++) {
		r_grid.push_back(global[i]);
	}
	for (uint32_t i = 0; i < bounded.size(); i++) {
		r_grid.push_back(bounded[i]);
	}
}

// Emissive surfaces as lights: the opaque StandardMaterial3D surfaces that emit. Every triangle of theirs is a light,
// as RTXDI and RTXPT list them, picked by its flux (as they do) over its squared distance from the camera (ours), then a
// point on it uniformly
// (raytracing_lights_inc.glsl, lights_emissive_sample). Weighed by multiple importance sampling
// against bounce rays that hit them. Appended to the light grid array; its header [9] holds
// the section's start E (0: none). Layout, in uints, from E:
//   [0] entry count N, [1] geometry map size G, [2] the triangles' whole weight (float, written by emissive_pool.glsl),
//   [3] triangles a bin (log2), [4] the bins of all entries, [5] the start of their sums, [6..8] the camera in the
//   trace's space (floats), [9..11] 0,
//   then N entries of RT_EMISSIVE_ENTRY_UINTS: [0..11] object-to-world (3x4 rows, floats),
//   [12] geometry index, [13] facing (RTEmissiveCandidate::facing), [14] its first bin, [15] its radiance (float),
//   then G uints: per geometry index, its entry + 1 (0: not sampled as a light),
//   then, on the GPU, three levels of sums in groups of RT_EMISSIVE_GROUP: the bins, their groups, the groups of those.
void RenderRaytracing::append_emissive_lights(const Vector3 &p_camera, const Vector3 &p_origin, bool p_sampled, LocalVector<uint32_t> &r_grid) const {
	if (r_grid.size() < RT_LIGHT_GRID_HEADER) {
		return;
	}
	r_grid[9] = 0;
	r_grid[10] = 0;
	r_grid[11] = 0;
	// Off, or not compiled into the traced variant: no emissive section, so the shaders take the old path (emission found by
	// bounce rays only).
	if (!p_sampled || emissive_candidates.is_empty() || !GLOBAL_GET_CACHED(bool, "rendering/pathtracing/emissive_lights")) {
		return;
	}
	const bool pool = SceneShaderRaytracing::emissive_pool_enabled();
	for (const RID &pipeline : emissive_pool_shader.pipeline) {
		if (!pipeline.is_valid()) {
			return; // Nothing would sum the triangles.
		}
	}
	// Which surfaces to keep: radiance times area over the squared distance (no nearer than the surface's size).
	struct Scored {
		float score;
		uint32_t candidate;
	};
	LocalVector<Scored> scored;
	scored.reserve(emissive_candidates.size());
	for (uint32_t i = 0; i < emissive_candidates.size(); i++) {
		const RTEmissiveCandidate &c = emissive_candidates[i];
		if (c.triangles == 0 || c.triangles > RT_EMISSIVE_TRIANGLES_MAX) {
			continue;
		}
		const Vector3 s = c.world_box.size;
		const float area = MAX(s.x * s.y + s.y * s.z + s.z * s.x, 1e-6f); // half the box's surface
		const Vector3 nearest = p_camera.clamp(c.world_box.position, c.world_box.position + s);
		const float d2 = MAX(nearest.distance_squared_to(p_camera), area);
		const float score = c.radiance * area / d2;
		if (score > 0.0f && Math::is_finite(score)) {
			scored.push_back({ score, i });
		}
	}
	if (scored.is_empty()) {
		return;
	}
	struct ScoreGreater {
		_FORCE_INLINE_ bool operator()(const Scored &a, const Scored &b) const { return a.score > b.score; }
	};
	uint32_t triangles = 0;
	for (const Scored &e : scored) {
		triangles = MIN(triangles + emissive_candidates[e.candidate].triangles, uint32_t(RT_EMISSIVE_TRIANGLES_MAX) + 1);
	}
	if (scored.size() > RT_EMISSIVE_MAX || triangles > RT_EMISSIVE_TRIANGLES_MAX) {
		scored.sort_custom<ScoreGreater>();
		triangles = 0;
		uint32_t kept = 0;
		for (const Scored &e : scored) {
			const uint32_t count = emissive_candidates[e.candidate].triangles;
			if (kept < RT_EMISSIVE_MAX && triangles + count <= RT_EMISSIVE_TRIANGLES_MAX) {
				triangles += count;
				scored[kept++] = e;
			}
		}
		scored.resize(kept);
	}
	uint32_t shift = 0;
	uint32_t bins = triangles;
	while (bins > RT_EMISSIVE_BINS_MAX) {
		shift++;
		bins = 0;
		for (const Scored &e : scored) {
			bins += Math::division_round_up(emissive_candidates[e.candidate].triangles, 1u << shift);
		}
	}
	const uint32_t n = scored.size();
	const uint32_t g = geometry_row_count;
	const uint32_t start = r_grid.size();
	r_grid.resize(start + RT_EMISSIVE_HEADER + n * RT_EMISSIVE_ENTRY_UINTS + g);
	r_grid[9] = start;
	const uint32_t groups = Math::division_round_up(bins, uint32_t(RT_EMISSIVE_GROUP));
	const uint32_t end = r_grid.size() + (groups + Math::division_round_up(groups, uint32_t(RT_EMISSIVE_GROUP)) + 1) * RT_EMISSIVE_GROUP;
	r_grid[10] = pool ? end : 0;
	r_grid[11] = pool ? end + uint32_t(RT_EMISSIVE_POOL_RECORDS) * uint32_t(RT_EMISSIVE_POOL_UINTS) : end;
	const Vector3 camera = p_camera - p_origin;
	const float header[RT_EMISSIVE_HEADER] = { 0, 0, 0, 0, 0, 0, float(camera.x), float(camera.y), float(camera.z), 0, 0, 0 };
	memcpy(&r_grid[start], header, sizeof(header));
	r_grid[start + 0] = n;
	r_grid[start + 1] = g;
	r_grid[start + 3] = shift;
	r_grid[start + 4] = bins;
	r_grid[start + 5] = r_grid.size();
	const uint32_t map = start + RT_EMISSIVE_HEADER + n * RT_EMISSIVE_ENTRY_UINTS;
	for (uint32_t i = 0; i < g; i++) {
		r_grid[map + i] = 0;
	}
	uint32_t first_bin = 0;
	for (uint32_t k = 0; k < n; k++) {
		const RTEmissiveCandidate &c = emissive_candidates[scored[k].candidate];
		uint32_t *e = &r_grid[start + RT_EMISSIVE_HEADER + k * RT_EMISSIVE_ENTRY_UINTS];
		float f[16];
		const Basis &b = c.transform.basis;
		const Vector3 o = c.transform.origin - p_origin;
		for (int r = 0; r < 3; r++) {
			f[r * 4 + 0] = b.rows[r].x;
			f[r * 4 + 1] = b.rows[r].y;
			f[r * 4 + 2] = b.rows[r].z;
			f[r * 4 + 3] = o[r];
		}
		f[15] = c.radiance;
		memcpy(e, f, sizeof(f));
		e[12] = c.geometry_idx;
		e[13] = c.facing;
		e[14] = first_bin;
		first_bin += Math::division_round_up(c.triangles, 1u << shift);
		if (c.geometry_idx < g) {
			r_grid[map + c.geometry_idx] = k + 1;
		}
	}
}

uint32_t RenderRaytracing::gather_lights(const RenderDataRD *p_render_data, const RTViewportState *p_state, RT_LightData *r_light_data, uint32_t p_max_lights, LocalVector<RID> *r_instances, bool p_local_lights) {
	uint32_t rt_light_count = 0;
	if (r_instances) {
		r_instances->clear();
	}

	if (!p_render_data || !p_render_data->lights) {
		return rt_light_count;
	}

	RendererRD::LightStorage *ls = RendererRD::LightStorage::get_singleton();
	const Transform3D &cam_xform = p_render_data->scene_data->cam_transform;
	const Vector3 cam_pos = cam_xform.origin;
	const Vector3 cam_forward = -cam_xform.basis.get_column(2).normalized(); // -Z is forward in Godot.

	// Compute light energy matching rasterizer conventions
	auto compute_light_energy = [&](RID p_base, RSE::LightType p_type) -> float {
		float sign = ls->light_is_negative(p_base) ? -1.0f : 1.0f;
		float e = sign * ls->light_get_param(p_base, RSE::LIGHT_PARAM_ENERGY);
		if (owner->is_using_physical_light_units()) {
			e *= ls->light_get_param(p_base, RSE::LIGHT_PARAM_INTENSITY);
			if (p_type == RSE::LIGHT_OMNI) {
				e *= 1.0f / (Math::PI * 4.0f);
			} else if (p_type == RSE::LIGHT_SPOT) {
				e *= 1.0f / Math::PI;
			}
		} else {
			e *= Math::PI;
		}
		if (p_render_data->camera_attributes.is_valid()) {
			e *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
		}
		return e;
	};
	// Fields shared by every light type; p_energy includes any distance fade.
	auto store_common = [&](RT_LightData &r_ld, RID p_base, RTLightType p_type, const Vector3 &p_position, float p_energy, float p_radius, float p_specular, float p_attenuation, float p_shadow_opacity) {
		r_ld.position[0] = p_position.x;
		r_ld.position[1] = p_position.y;
		r_ld.position[2] = p_position.z;
		const Color emission = ls->light_get_color(p_base).srgb_to_linear() * p_energy;
		r_ld.emission_rg.r = rt_half(emission.r);
		r_ld.emission_rg.g = rt_half(emission.g);
		r_ld.emission_b_radius.b = rt_half(emission.b);
		r_ld.emission_b_radius.radius = rt_half(p_radius);
		r_ld.energy.specular = rt_half(p_specular);
		r_ld.energy.indirect = rt_half(ls->light_get_param(p_base, RSE::LIGHT_PARAM_INDIRECT_ENERGY));
		r_ld.masks.cull_mask = ls->light_get_cull_mask(p_base);
		r_ld.masks.type = p_type;
		r_ld.masks.shadow_ray_mask = p_state ? p_state->shadow_groups.ray_mask_for_caster_mask(ls->light_get_shadow_caster_mask(p_base)) : uint32_t(RT_SHADOW_GROUPS_MASK);
		r_ld.attenuation_shadow.attenuation = rt_half(p_attenuation);
		r_ld.attenuation_shadow.shadow_opacity = rt_half(p_shadow_opacity);
	};

	// Scoring helper: approximate power/solid-angle contribution.
	struct LightScore {
		RID light_instance;
		float score;
		float distance_fade;
		float camera_distance;
	};

	LocalVector<LightScore> positional_lights;

	// Helper: score a positional light and add to candidates.
	auto score_positional_light = [&](RID light_instance) {
		RID base = ls->light_instance_get_base_light(light_instance);
		Transform3D xform = ls->light_instance_get_base_transform(light_instance);
		Vector3 light_pos = xform.origin;
		Vector3 to_light = light_pos - cam_pos;
		// Same camera distance fade as the rasterizer, which also drops fully faded lights.
		const float camera_distance = to_light.length();
		const float distance_fade = ls->light_get_distance_fade(base, camera_distance);
		if (distance_fade <= 0.0f) {
			return;
		}
		float dist_sq = MAX(to_light.dot(to_light), 0.01f);
		Color color = ls->light_get_color(base);
		float energy = ls->light_get_param(base, RSE::LIGHT_PARAM_ENERGY);
		float lum = color.r * 0.2126f + color.g * 0.7152f + color.b * 0.0722f;

		// Range factor: strongly prefer lights with a large influence radius.
		// Lights with no range limit (range == 0) are treated as infinite.
		float range = ls->light_get_param(base, RSE::LIGHT_PARAM_RANGE);
		float range_factor = (range > 0.0f) ? (range * range) : 1.0e12f;

		// Lights behind the camera are deprioritized.
		float frustum_factor = _rt_behind_camera_factor(to_light.dot(cam_forward));

		float score = (energy * distance_fade * lum * range_factor * frustum_factor) / dist_sq;

		LightScore ls_entry = {};
		ls_entry.light_instance = light_instance;
		ls_entry.score = score;
		ls_entry.distance_fade = distance_fade;
		ls_entry.camera_distance = camera_distance;
		positional_lights.push_back(ls_entry);
	};

	// Directional lights from the frustum-culled list (they're global, always included).
	// They must precede all positional lights: lights_directional_count() relies on it.
	const PagedArray<RID> &lights = *p_render_data->lights;
	for (uint32_t li = 0; li < (uint32_t)lights.size(); li++) {
		RID light_instance = lights[li];
		RID base = ls->light_instance_get_base_light(light_instance);
		RSE::LightType type = ls->light_get_type(base);

		if (type != RSE::LIGHT_DIRECTIONAL) {
			continue;
		}
		if (rt_light_count >= p_max_lights) {
			break;
		}
		const Transform3D xform = ls->light_instance_get_base_transform(light_instance);
		store_common(r_light_data[rt_light_count], base, RT_LIGHT_TYPE_DIRECTIONAL, -xform.basis.get_column(2).normalized(),
				compute_light_energy(base, RSE::LIGHT_DIRECTIONAL),
				Math::deg_to_rad(ls->light_get_param(base, RSE::LIGHT_PARAM_SIZE) * 0.5f), // Half-angle in radians.
				ls->light_get_param(base, RSE::LIGHT_PARAM_SPECULAR), 0.0f,
				ls->light_get_path_traced_shadow_opacity(base, 0.0f));
		RT_LightData &dld = r_light_data[rt_light_count];
		dld.projector_texture.index = _light_projector_texture(base);
		if (dld.projector_texture.index != RT_LIGHT_NO_PROJECTOR) {
			// Projected along the light over a rect in its plane, as the rasterizer (light_storage.cpp):
			// the orientation gives the plane's axes, reserved[0..1] the rect's corner relative to
			// rt_origin, reserved[2] its size (fp16).
			const Quaternion rotation = xform.basis.get_rotation_quaternion();
			dld.orientation_xy.x = rt_snorm16(rotation.x);
			dld.orientation_xy.y = rt_snorm16(rotation.y);
			dld.orientation_zw.z = rt_snorm16(rotation.z);
			dld.orientation_zw.w = rt_snorm16(rotation.w);
			const Rect2 prect = RendererRD::LightStorage::get_singleton()->light_directional_get_projector_rect(base);
			const Vector3 origin = p_state ? p_state->rt_origin : Vector3();
			const float corner_u = prect.position.x - origin.dot(xform.basis.get_column(0).normalized());
			const float corner_v = prect.position.y + origin.dot(xform.basis.get_column(1).normalized());
			memcpy(&dld.reserved[0], &corner_u, sizeof(float));
			memcpy(&dld.reserved[1], &corner_v, sizeof(float));
			dld.reserved[2] = uint32_t(rt_half(MAX(prect.size.x, 0.01f))) | (uint32_t(rt_half(MAX(prect.size.y, 0.01f))) << 16);
		}
		if (r_instances) {
			r_instances->push_back(light_instance);
		}
		rt_light_count++;
	}

	// Positional lights from the AABB-culled RT list (superset of frustum).
	if (p_local_lights && p_render_data->rt_lights) {
		const PagedArray<RID> &rt_lights = *p_render_data->rt_lights;
		for (uint32_t li = 0; li < (uint32_t)rt_lights.size(); li++) {
			score_positional_light(rt_lights[li]);
		}
	}

	// Sort all positional lights by score descending.
	struct LightScoreComparator {
		bool operator()(const LightScore &a, const LightScore &b) const {
			return a.score > b.score;
		}
	};
	positional_lights.sort_custom<LightScoreComparator>();

	// Fill remaining slots with top positional lights.
	for (uint32_t i = 0; i < positional_lights.size() && rt_light_count < p_max_lights; i++) {
		RID light_instance = positional_lights[i].light_instance;
		RID base = ls->light_instance_get_base_light(light_instance);
		RSE::LightType type = ls->light_get_type(base);

		RT_LightData &ld = r_light_data[rt_light_count];
		const Transform3D xform = ls->light_instance_get_base_transform(light_instance);
		store_common(ld, base, type == RSE::LIGHT_SPOT ? RT_LIGHT_TYPE_SPOT : RT_LIGHT_TYPE_OMNI, xform.origin - (p_state ? p_state->rt_origin : Vector3()),
				compute_light_energy(base, type) * positional_lights[i].distance_fade,
				ls->light_get_param(base, RSE::LIGHT_PARAM_SIZE),
				ls->light_get_param(base, RSE::LIGHT_PARAM_SPECULAR) * 2.0f, // Matches rasterizer convention (light_storage.cpp), normalizes 0.5 default to 1.0.
				ls->light_get_param(base, RSE::LIGHT_PARAM_ATTENUATION),
				ls->light_get_path_traced_shadow_opacity(base, positional_lights[i].camera_distance));
		ld.range = MAX(ls->light_get_param(base, RSE::LIGHT_PARAM_RANGE), 0.0f);

		const Quaternion rotation = xform.basis.get_rotation_quaternion();
		ld.orientation_xy.x = rt_snorm16(rotation.x);
		ld.orientation_xy.y = rt_snorm16(rotation.y);
		ld.orientation_zw.z = rt_snorm16(rotation.z);
		ld.orientation_zw.w = rt_snorm16(rotation.w);
		if (type == RSE::LIGHT_SPOT) {
			// 2 sin^2(a/2) keeps 1 - cos(a) precise for narrow cones.
			const float half_angle = Math::deg_to_rad(ls->light_get_param(base, RSE::LIGHT_PARAM_SPOT_ANGLE)) * 0.5f;
			ld.spot.one_minus_cos = rt_half(2.0f * Math::sin(half_angle) * Math::sin(half_angle));
			ld.spot.inv_attenuation = rt_half(1.0f / MAX(0.001f, ls->light_get_param(base, RSE::LIGHT_PARAM_SPOT_ATTENUATION)));
		}
		ld.projector_texture.index = _light_projector_texture(base);
		// How strongly it lights participating media, as raster volumetric fog and Flow's scattering read it.
		const float volume_energy_m1 = ls->light_get_param(base, RSE::LIGHT_PARAM_VOLUMETRIC_FOG_ENERGY) - 1.0f;
		memcpy(&ld.reserved[0], &volume_energy_m1, sizeof(float));
		if (r_instances) {
			r_instances->push_back(light_instance);
		}
		rt_light_count++;
	}

	return rt_light_count;
}

uint32_t RenderRaytracing::_light_projector_texture(RID p_light) {
	const RID projector = RendererRD::LightStorage::get_singleton()->light_get_projector(p_light);
	if (projector.is_null() || !bindless_block || !bindless_block->is_initialized()) {
		return RT_LIGHT_NO_PROJECTOR;
	}
	// sRGB view, as the rasterizer samples projectors from decal_atlas_srgb.
	const RID rd_texture = RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(projector, true);
	return rd_texture.is_valid() ? bindless_block->add_texture(rd_texture) : RT_LIGHT_NO_PROJECTOR;
}

// ---------------------------------------------------------------------------
// Uniform set update
// ---------------------------------------------------------------------------

void RenderRaytracing::update_scene_ubo(RTViewportState *p_state, const RenderDataRD *p_render_data, const Size2i &p_screen_size, const Color &p_default_bg_color, uint32_t p_rt_flags) {
	ERR_FAIL_NULL(p_state);
	ERR_FAIL_NULL(p_render_data);
	ERR_FAIL_NULL(p_render_data->scene_data);

	if (p_state->scene_ubo.is_null()) {
		p_state->scene_ubo = p_render_data->scene_data->create_uniform_buffer();
		RD::get_singleton()->set_resource_name(p_state->scene_ubo, "RT Scene Data UBO");
	}

	p_state->default_bg_color = p_default_bg_color;
	RID env = owner->is_environment(p_render_data->environment) ? p_render_data->environment : RID();
	RID reflection_probe_instance = p_render_data->reflection_probe.is_valid() ? RendererRD::LightStorage::get_singleton()->reflection_probe_instance_get_probe(p_render_data->reflection_probe) : RID();

	// Keep the arguments in sync with the _setup_environment() call in the PT camera pass.
	p_render_data->scene_data->update_ubo(p_state->scene_ubo, owner->get_debug_draw_mode(), env, reflection_probe_instance, p_render_data->camera_attributes, false, p_screen_size, p_screen_size, p_default_bg_color, false, false, p_state->rt_origin);
}

RID RenderRaytracing::update_uniform_set(RTViewportState *p_state, const RenderDataRD *p_render_data, uint32_t p_rt_flags) {
	ERR_FAIL_NULL_V(p_state, RID());

	Ref<RenderForwardClustered::RenderBufferDataForwardClustered> rb_data;
	if (p_render_data && p_render_data->render_buffers.is_valid()) {
		if (p_render_data->render_buffers->has_custom_data(RB_SCOPE_FORWARD_CLUSTERED)) {
			rb_data = p_render_data->render_buffers->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
		}
	}

	if (rb_data.is_null()) {
		return RID();
	}

	RenderSceneBuffersRD *rb = p_render_data->render_buffers.ptr();

	// SET 0 indices must match raytracing_common_inc.glsl / scene_raytracing_raygen.glsl / samplers includes.
	Vector<RD::Uniform> uniforms;

	{
		RD::Uniform u;
		u.binding = 0;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		rt_ensure_textures(rb);
		u.append_id(rt_get_texture(rb));
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 1;
		u.uniform_type = RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE;
		ERR_FAIL_COND_V(p_state->tlas == RID(), RID());
		u.append_id(p_state->tlas);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 2;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		ERR_FAIL_COND_V(p_state->scene_ubo.is_null(), RID());
		u.append_id(p_state->scene_ubo);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 3;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		if (p_state->geometry_buffer.is_valid()) {
			u.append_id(p_state->geometry_buffer);
		} else {
			// Use a default buffer if no geometry
			u.append_id(RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		}
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 31;
		u.uniform_type = RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE;
		ERR_FAIL_COND_V(p_state->tlas_transparent == RID(), RID());
		u.append_id(p_state->tlas_transparent);
		uniforms.push_back(u);
	}

	// Binding 4: Per-instance motion index buffer (int32 per TLAS instance, -1 = no motion).
	{
		RD::Uniform u;
		u.binding = 4;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		if (p_state->motion_index_buffer.is_valid()) {
			u.append_id(p_state->motion_index_buffer);
		} else {
			u.append_id(RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		}
		uniforms.push_back(u);
	}

	// Motion transforms past sampler block growth reservation (bindings 28-31).
	{
		RD::Uniform u;
		u.binding = 32;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		if (p_state->motion_transform_buffer.is_valid()) {
			u.append_id(p_state->motion_transform_buffer);
		} else {
			u.append_id(RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		}
		uniforms.push_back(u);
	}

	// Binding 5: Material buffer.
	{
		RD::Uniform u;
		u.binding = 5;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		if (material_table.get_buffer().is_valid()) {
			u.append_id(material_table.get_buffer());
		} else {
			u.append_id(RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		}
		uniforms.push_back(u);
	}

	// Binding 6: Raytracing params + unjittered VP matrices.
	{
		struct {
			//TODO: I see no reason why we need to pass this as a float array
			float params[SceneShaderRaytracing::RT_PARAM_COUNT];
			float prev_vp_unjittered[16];
			float curr_vp_unjittered[16];
			float rt_origin[4]; // The anchor trace positions are relative to (xyz).
			uint32_t rt_cage_records[4]; // The cage record table's address (low, high words), the cage block's first record, where its per-record sources start (words, 0 without).
			uint32_t rt_rest_tiles[4]; // The rest tile table's address (low, high words).
		} rt_ubo = {};
		rt_ubo.rt_rest_tiles[0] = uint32_t(p_state->rest_tile_table_address);
		rt_ubo.rt_rest_tiles[1] = uint32_t(p_state->rest_tile_table_address >> 32);
		rt_ubo.rt_cage_records[0] = uint32_t(p_state->cage_record_table_address);
		rt_ubo.rt_cage_records[1] = uint32_t(p_state->cage_record_table_address >> 32);
		rt_ubo.rt_cage_records[2] = p_state->cage_record_first;
		rt_ubo.rt_cage_records[3] = p_state->cage_record_sources_word;
		rt_ubo.rt_origin[0] = (float)p_state->rt_origin.x;
		rt_ubo.rt_origin[1] = (float)p_state->rt_origin.y;
		rt_ubo.rt_origin[2] = (float)p_state->rt_origin.z;

		if (p_render_data && p_render_data->environment.is_valid()) {
			RendererEnvironmentStorage *env_storage = RendererEnvironmentStorage::get_singleton();
			RID env = p_render_data->environment;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_VIS_MODE] = (float)env_storage->environment_get_pathtracing_debug_mode(env);
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SAMPLE_COUNT] = (float)env_storage->environment_get_pathtracing_samples_per_pixel(env);
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_MAX_BOUNCES] = (float)env_storage->environment_get_pathtracing_max_bounces(env);
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_DENOISER] = (float)(int)SceneShaderRaytracing::get_effective_denoiser(env);
		}
		{
			// The bias the bound samplers (bindings 16-27, below) add to every texture read's level.
			const RendererRD::MaterialStorage::Samplers samplers = rb->get_samplers();
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_TEXTURE_MIPMAP_BIAS] = samplers.is_null() ? 0.0f : samplers.mipmap_bias;
		}
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_DLSS_RR_CURVED_MIRRORS] = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/curved_mirror_motion") ? 1.0f : 0.0f;
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SHADOW_ROULETTE] = CLAMP(GLOBAL_GET_CACHED(float, "rendering/pathtracing/shadow_transmittance_roulette"), 0.0f, 1.0f);
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_OMM_SHADOW_FOOTPRINT] = MAX(GLOBAL_GET_CACHED(float, "rendering/pathtracing/opacity_micromap_2state_shadow_footprint"), 0.0f);
		// Thin casters flagged opaque at start-up stay so: a share of 0 would then black out the light through them.
		// BERLENGA_PT_THIN_SHARE_MIN (environment, read at startup), a measuring aid: the least share, below the usual 0.05.
		static const float thin_share_min = [] {
			const String env = OS::get_singleton()->get_environment("BERLENGA_PT_THIN_SHARE_MIN");
			return env.is_empty() ? 0.05f : CLAMP(env.to_float(), 0.00001f, 1.0f);
		}();
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_THIN_SHADOW_SHARE] = SceneShaderRaytracing::thin_casters_opaque() ? CLAMP(GLOBAL_GET_CACHED(float, "rendering/pathtracing/thin_shadow_ray_share"), thin_share_min, 1.0f) : 0.0f;

		// rt_params layout (see RaytracingParamIndex enum):
		// [0] = VIS_MODE, [1] = SAMPLE_COUNT, [2] = MAX_BOUNCES,
		// [3] = DLSS_RR_ENABLED, [14] = LIGHT_COUNT, [15] = FRAME_INDEX
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_MAX_TRANSPARENCY_LAYERS] = (float)GLOBAL_GET_CACHED(int, "rendering/pathtracing/max_transparency_layers");
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_MAX_TRANSPARENCY_LAYERS_REFLECTION] = (float)GLOBAL_GET_CACHED(int, "rendering/pathtracing/max_transparency_layers_reflection");
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_MAX_TRANSPARENCY_LAYERS_INDIRECT] = (float)GLOBAL_GET_CACHED(int, "rendering/pathtracing/max_transparency_layers_indirect");
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_TRANSPARENCY_MAX_BOUNCE] = (float)GLOBAL_GET_CACHED(int, "rendering/pathtracing/transparency_max_bounce");
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_TRANSMISSION_BOUNCES] = (float)GLOBAL_GET_CACHED(int, "rendering/pathtracing/transmission_bounces");
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_TRANSPARENT_COUNT] = (float)p_state->transparent_instance_count;
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_TRANSPARENCY_INDIRECT_RANGE] = (float)GLOBAL_GET_CACHED(double, "rendering/pathtracing/transparency_indirect_range");
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_TRANSPARENCY_INDIRECT_FADE] = (float)GLOBAL_GET_CACHED(double, "rendering/pathtracing/transparency_indirect_fade");
		// 2: drawn after the trace, misses leave it out (docs/ideas/pt-sky-after-trace.md).
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SKY_SCREEN_ENABLED] = p_state->sky_screen_enabled ? (p_state->sky_after_trace ? 2.0f : 1.0f) : 0.0f;
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_FRAME_INDEX] = float(p_state->frame_counter++);
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_DECAL_COUNT] = float(p_state->decal_count);
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_DECAL_MODE] = float(GLOBAL_GET_CACHED(int, "rendering/pathtracing/decals"));
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_TRANSPARENCY_DOMINANT_LAYER_ALPHA] = _rt_dominant_layer_alpha();

		// The transparent pass's light cache (#72): refreshed by the trace, read by the
		// transparents drawn after it. The pair written flips every frame; the other one
		// holds last frame's, blended in where it is valid.
		{
			// Only for the raster transparent pass: with traced transparency (max_transparency_layers > 0) nothing reads it.
			// Kept allocated while the setting is on, refreshed only while something that reads it is drawn.
			const bool enabled = SceneShaderRaytracing::light_grid_wanted();
			const bool active = enabled && p_state->light_cache_wanted;
			Size2i internal = rb->get_internal_size();
			const int block_setting = GLOBAL_GET_CACHED(int, "rendering/pathtracing/transparent_lighting/bounce_block");
			const int block = block_setting >= 4 ? 4 : (block_setting >= 2 ? 2 : 1);
			_light_cache_ensure(p_state, internal, enabled, block);
			p_state->light_cache_active = active;
			if (active) {
				p_state->light_cache_write ^= 1;
				float z_near = MAX(0.01f, (float)GLOBAL_GET_CACHED(float, "rendering/pathtracing/transparent_lighting/near"));
				float z_far = MAX(z_near * 1.01f, (float)GLOBAL_GET_CACHED(float, "rendering/pathtracing/transparent_lighting/far"));
				p_state->light_cache_near = z_near;
				p_state->light_cache_far = z_far;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PLIGHT_NEAR] = z_near;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PLIGHT_FAR] = z_far;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PLIGHT_STATE] = float(p_state->light_cache_write | (p_state->light_cache_history ? 2u : 0u));
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PLIGHT_BOUNCE] = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/transparent_lighting/bounce") ? float(block) : 0.0f;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PLIGHT_TILE] = float(_light_cache_tile(internal));
				p_state->light_cache_history = true;
			} else {
				p_state->light_cache_history = false;
			}
		}

		// Unjittered VP for motion vectors (matches raster convention).
		{
			Projection correction;
			correction.set_depth_correction(true);

			// Both cameras relative to this frame's anchor, so last frame reprojects across an anchor move.
			Transform3D prev_cam = p_render_data->scene_data->prev_cam_transform;
			Transform3D curr_cam = p_render_data->scene_data->cam_transform;
			prev_cam.origin -= p_state->rt_origin;
			curr_cam.origin -= p_state->rt_origin;
			Projection prev_vp = (correction * p_render_data->scene_data->prev_cam_projection) * Projection(prev_cam.affine_inverse());
			RendererRD::MaterialStorage::store_camera(prev_vp, rt_ubo.prev_vp_unjittered);

			Projection curr_vp = (correction * p_render_data->scene_data->cam_projection) * Projection(curr_cam.affine_inverse());
			RendererRD::MaterialStorage::store_camera(curr_vp, rt_ubo.curr_vp_unjittered);
		}

		Ref<RendererRD::Fog::VolumetricFog> vfog = _rt_get_volumetric_fog(p_render_data);
		if (vfog.is_valid()) {
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_VOLUMETRIC_FOG_INV_LENGTH] = vfog->length > 0.0 ? 1.0 / vfog->length : 1.0;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_VOLUMETRIC_FOG_DETAIL_SPREAD] = vfog->spread > 0.0 ? 1.0 / vfog->spread : 1.0;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_VOLUMETRIC_FOG_SKY_AFFECT] = RendererEnvironmentStorage::get_singleton()->environment_get_volumetric_fog_sky_affect(p_render_data->environment);
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_VOLUMETRIC_FOG_SAMPLING] = float(owner->volumetric_fog_sampling_get());
		}
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_FOG_USE_LEGACY_BLENDING] = owner->fog_use_legacy_blending_get() ? 1.0 : 0.0;

		// --- Light gathering ---
		if (rt_light_scratch.size() != RT_LIGHTS_MAX) {
			rt_light_scratch.resize(RT_LIGHTS_MAX);
		}
		memset((void *)rt_light_scratch.ptr(), 0, RT_LIGHTS_MAX * sizeof(RT_LightData));
		RT_LightData *rt_light_data = rt_light_scratch.ptr();
		const bool light_reuse = p_state && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/light_reuse");
		const bool indirect_reuse = p_state && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse");
		// A variant without local lights reads the directional ones as the whole buffer (lights_directional_count()).
		const bool local_lights = (p_rt_flags & SceneShaderRaytracing::RT_FLAG_SCENE_NO_LOCAL_LIGHTS) == 0;
		const uint32_t rt_light_count = gather_lights(p_render_data, p_state, rt_light_data, RT_LIGHTS_MAX, (light_reuse || indirect_reuse) ? &rt_light_instances_scratch : nullptr, local_lights);
		// Light positions are relative to the anchor (gather_lights), so is the grid.
		build_light_grid(rt_light_data, rt_light_count, p_render_data->scene_data->cam_transform.origin - p_state->rt_origin, rt_light_grid_scratch);
		append_emissive_lights(p_render_data->scene_data->cam_transform.origin, p_state->rt_origin, local_lights, rt_light_grid_scratch);

		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_LIGHT_COUNT] = float(rt_light_count);
		// Low byte: the SELF_SHADOWING group bit; next byte: the tiny far lane's bit (rendering/pathtracing/tiny_far_cull),
		// which shadow and bounce rays leave out.
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SELF_SHADOW_MASK] = p_state ? float(uint32_t(p_state->shadow_groups.self_shadow_bit) | (uint32_t(p_state->shadow_groups.tiny_bit) << 8)) : 0.0f;
		// The light visibility memory only weighs positional lights against each other and against the directional group
		// (raytracing_lights_inc.glsl): with directional lights alone it can change no choice, so it is off and the hit
		// shaders skip its region lookup. Directional lights come first in the list (gather_lights()).
		uint32_t rt_directional_count = 0;
		while (rt_directional_count < rt_light_count && rt_light_data[rt_directional_count].masks.type == RT_LIGHT_TYPE_DIRECTIONAL) {
			rt_directional_count++;
		}
		const bool rt_positional_lights = rt_light_count > rt_directional_count;
		if (p_state) {
			const bool sun = rt_directional_count > 0;
			p_state->first_sun_direction = sun ? -Vector3(rt_light_data[0].position[0], rt_light_data[0].position[1], rt_light_data[0].position[2]) : Vector3();
			p_state->first_sun_radius = sun ? Math::half_to_float(rt_light_data[0].emission_b_radius.radius) : 0.0f;
			p_state->first_sun_mask = sun ? rt_light_data[0].masks.shadow_ray_mask : 0;
		}
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_LIGHT_VISIBILITY] = (p_state && p_state->light_visibility_buffer.is_valid() && rt_positional_lights && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/light_visibility_memory")) ? 1.0f : 0.0f;
		perf_feature_set(PERF_RT_LIGHT_MEMORY, rt_ubo.params[SceneShaderRaytracing::RT_PARAM_LIGHT_VISIBILITY] > 0.5f);
		static const bool light_stats = OS::get_singleton()->get_environment("BERLENGA_RT_LIGHT_STATS") == "1";
		if (light_stats && p_state && (p_state->frame_counter % 16) == 0) {
			print_line(vformat("RT_LIGHT_STATS lights=%d directional=%d positional=%d visibility_memory=%d", rt_light_count, rt_directional_count, rt_light_count - rt_directional_count, rt_ubo.params[SceneShaderRaytracing::RT_PARAM_LIGHT_VISIBILITY] > 0.5f ? 1 : 0));
		}
		const bool scene_media = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/refraction") && _materials_bound_media();
		const bool thin_shadow_hint = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/ser_thin_shadow_hint") && SceneShaderRaytracing::thin_casters_opaque() && _materials_cast_thin_shadows();
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_MATERIAL_FEATURES] = float(
				(thin_shadow_hint ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_SER_THIN_SHADOW_HINT : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/thin_shadow_share_by_throughput") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_THIN_SHARE_BY_THROUGHPUT : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/clearcoat") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_CLEARCOAT : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/back_lighting") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_BACK_LIGHTING : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/transmission") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_TRANSMISSION : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/refraction") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_REFRACTION : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/subsurface_scattering") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_SUBSURFACE : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/hair") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_HAIR : 0u) |
				(scene_media ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_MEDIA : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/ser_coherence_hints") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_SER_HINTS : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/bounce_hit_groups") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_BOUNCE_HIT_GROUPS : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/bounce_light_selection") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_BOUNCE_LIGHT_SELECTION : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/ser_termination_hint") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_SER_TERMINATION_HINT : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/specular_filtering") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_SPECULAR_FILTERING : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/opacity_micromap_2state_sky_visibility") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_SKY_VISIBILITY_2STATE : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cheap_camera_hits") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_CHEAP_CAMERA_HITS : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/sky_ray_by_share") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_SKY_RAY_BY_SHARE : 0u) |
				(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/diffuse_hit_groups") ? SceneShaderRaytracing::RT_MATERIAL_FEATURE_DIFFUSE_HIT_GROUPS : 0u));
		// Light reuse (ReSTIR DI, raytracing_lights_inc.glsl): two frames of per-pixel reservoirs,
		// the slot written turning every frame, and a table renumbering last frame's lights.
		if (light_reuse) {
			const Size2i size = rb->get_internal_size();
			const uint64_t uints = RT_LIGHT_REUSE_HEADER + 2ull * uint64_t(size.width) * uint64_t(size.height) * RT_LIGHT_REUSE_STRIDE;
			if (!p_state->light_reuse_buffer.is_valid() || p_state->light_reuse_size != size) {
				if (p_state->light_reuse_buffer.is_valid()) {
					RD::get_singleton()->free_rid(p_state->light_reuse_buffer);
				}
				Vector<uint8_t> zeros;
				zeros.resize(uints * sizeof(uint32_t));
				zeros.fill(0);
				p_state->light_reuse_buffer = RD::get_singleton()->storage_buffer_create(zeros.size(), zeros);
				RD::get_singleton()->set_resource_name(p_state->light_reuse_buffer, "RT Light Reuse");
				p_state->light_reuse_size = size;
				p_state->light_reuse_history = false;
				p_state->light_reuse_lights.clear();
			}
			if (p_state->light_reuse_origin != p_state->rt_origin) {
				// Stored positions are relative to the old anchor.
				p_state->light_reuse_history = false;
			}
			p_state->light_reuse_origin = p_state->rt_origin;
			p_state->light_reuse_slot ^= 1u;

			const uint32_t prev_count = MIN(p_state->light_reuse_lights.size(), (uint32_t)RT_LIGHTS_MAX);
			LocalVector<uint32_t> &header = rt_light_reuse_header_scratch;
			header.resize(4 + prev_count);
			header[0] = 0;
			header[1] = prev_count;
			header[2] = size.width;
			header[3] = size.height;
			if (prev_count > 0) {
				HashMap<RID, uint32_t> now;
				for (uint32_t i = 0; i < rt_light_instances_scratch.size(); i++) {
					now.insert(rt_light_instances_scratch[i], i + 1);
				}
				for (uint32_t i = 0; i < prev_count; i++) {
					HashMap<RID, uint32_t>::ConstIterator it = now.find(p_state->light_reuse_lights[i]);
					header[4 + i] = it ? it->value : 0u;
				}
			}
			RD::get_singleton()->buffer_update(p_state->light_reuse_buffer, 0, header.size() * sizeof(uint32_t), header.ptr());
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_LIGHT_REUSE] = float(1u + p_state->light_reuse_slot + (p_state->light_reuse_history ? 2u : 0u));
			p_state->light_reuse_history = true;
			p_state->light_reuse_lights = rt_light_instances_scratch;
		} else if (p_state) {
			p_state->light_reuse_history = false;
			p_state->light_reuse_lights.clear();
			if (p_state->light_reuse_buffer.is_valid()) {
				RD::get_singleton()->free_rid(p_state->light_reuse_buffer);
				p_state->light_reuse_buffer = RID();
			}
		}
		// Indirect light reuse (ReSTIR GI, raytracing_indirect_reuse_inc.glsl): two frames of
		// per-pixel reservoirs, the slot written turning every frame, the temporal pass's, and this
		// frame's surface records. The shader turns it off where the first bounce segment can scatter (gas
		// volumes, a camera in a medium); environment fog keeps it (scene_raytracing_raygen.glsl).
		if (indirect_reuse) {
			const Size2i size = rb->get_internal_size();
			const uint64_t pixels = uint64_t(size.width) * uint64_t(size.height);
			const bool select = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_neighbor_selection");
			const uint32_t pair_vis = select ? RT_INDIRECT_REUSE_PAIR_VIS_SELECT : RT_INDIRECT_REUSE_PAIR_VIS;
			const uint64_t pair_table_at = RT_INDIRECT_REUSE_HEADER + pixels * (RT_INDIRECT_REUSE_SLOTS * RT_INDIRECT_REUSE_STRIDE + RT_INDIRECT_REUSE_RECORD + pair_vis);
			const uint64_t remap_at = pair_table_at + uint64_t(RT_INDIRECT_REUSE_PAIR_SIZE) * RT_INDIRECT_REUSE_PAIR_SIZE * RT_INDIRECT_REUSE_PAIR_UINTS;
			const uint64_t uints = remap_at + RT_LIGHTS_MAX + uint64_t(RT_INDIRECT_REUSE_GUIDE_ENTRIES) * RT_INDIRECT_REUSE_GUIDE_UINTS;
			if (!p_state->indirect_reuse_buffer.is_valid() || p_state->indirect_reuse_size != size || p_state->indirect_reuse_pair_vis != pair_vis) {
				if (p_state->indirect_reuse_buffer.is_valid()) {
					RD::get_singleton()->free_rid(p_state->indirect_reuse_buffer);
				}
				Vector<uint8_t> zeros;
				zeros.resize(uints * sizeof(uint32_t));
				zeros.fill(0);
				_rt_ir_pairing_tables((uint32_t *)zeros.ptrw() + pair_table_at);
				p_state->indirect_reuse_buffer = RD::get_singleton()->storage_buffer_create(zeros.size(), zeros);
				RD::get_singleton()->set_resource_name(p_state->indirect_reuse_buffer, "RT Indirect Reuse");
				p_state->indirect_reuse_size = size;
				p_state->indirect_reuse_pair_vis = pair_vis;
				p_state->indirect_reuse_history = false;
				p_state->indirect_reuse_lights.clear();
			}
			if (p_state->indirect_reuse_origin != p_state->rt_origin) {
				// Stored positions are relative to the old anchor.
				p_state->indirect_reuse_history = false;
			}
			p_state->indirect_reuse_origin = p_state->rt_origin;
			p_state->indirect_reuse_slot ^= 1u;
			// Reservoirs keep light samples by index (step 2, slice 4b): last frame's index -> this frame's + 1 (0: gone),
			// as light reuse renumbers its lights.
			const uint32_t prev_lights = MIN(p_state->indirect_reuse_lights.size(), (uint32_t)RT_LIGHTS_MAX);
			const uint32_t header[4] = { 0u, prev_lights, uint32_t(size.width), uint32_t(size.height) };
			RD::get_singleton()->buffer_update(p_state->indirect_reuse_buffer, 0, sizeof(header), header);
			if (prev_lights > 0) {
				HashMap<RID, uint32_t> now;
				for (uint32_t i = 0; i < rt_light_instances_scratch.size(); i++) {
					now.insert(rt_light_instances_scratch[i], i + 1);
				}
				LocalVector<uint32_t> &remap = rt_light_reuse_header_scratch;
				remap.resize(prev_lights);
				for (uint32_t i = 0; i < prev_lights; i++) {
					HashMap<RID, uint32_t>::ConstIterator it = now.find(p_state->indirect_reuse_lights[i]);
					remap[i] = it ? it->value : 0u;
				}
				RD::get_singleton()->buffer_update(p_state->indirect_reuse_buffer, remap_at * sizeof(uint32_t), prev_lights * sizeof(uint32_t), remap.ptr());
			}
			p_state->indirect_reuse_lights = rt_light_instances_scratch;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_INDIRECT_REUSE] = float(1u + p_state->indirect_reuse_slot + (p_state->indirect_reuse_history ? 2u : 0u) + (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_enhanced") ? 4u : 0u) + (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_guiding") ? 8u : 0u) + (select ? 16u : 0u) + (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_duplication_cap") ? 0u : 32u) + (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_temporal_fallback") ? 64u : 0u) + (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_temporal_visibility_shortcut") ? 128u : 0u) +
					(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_variable_rate") ? 256u : 0u) +
					(GLOBAL_GET_CACHED(bool, "rendering/pathtracing/indirect_reuse_adaptive_neighbors") ? 32768u : 0u) +
					(uint32_t(CLAMP(Math::round(double(GLOBAL_GET_CACHED(float, "rendering/pathtracing/indirect_reuse_variable_rate_budget")) * 16.0), 1.0, 63.0)) << 9u));
			p_state->indirect_reuse_history = true;
		} else if (p_state) {
			p_state->indirect_reuse_history = false;
			p_state->indirect_reuse_lights.clear();
			if (p_state->indirect_reuse_buffer.is_valid()) {
				RD::get_singleton()->free_rid(p_state->indirect_reuse_buffer);
				p_state->indirect_reuse_buffer = RID();
			}
		}
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SSS_SCALE] = MAX(0.0f, (float)GLOBAL_GET_CACHED(double, "rendering/pathtracing/subsurface_scattering_scale"));
		// Weather wetness for BaseMaterial3D Wetness: WeatherMap3D's global state map (green =
		// wetness) and its rect, the same globals the raster shader reads. Width 0 = none.
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName weather_state_map_name = "weather_state_map";
			static const StringName weather_map_rect_name = "weather_map_rect";
			const Variant rect_var = ms->global_shader_parameter_get_internal(weather_map_rect_name);
			const Vector4 rect = rect_var.get_type() == Variant::VECTOR4 ? Vector4(rect_var) : Vector4();
			RID state_tex;
			const Variant tex_var = ms->global_shader_parameter_get_internal(weather_state_map_name);
			if (tex_var.get_type() == Variant::RID) {
				state_tex = tex_var;
			} else if (tex_var.get_type() == Variant::OBJECT) {
				// A Texture resource (servers do not see scene types).
				Object *t = tex_var;
				if (t) {
					state_tex = t->call(SNAME("get_rid"));
				}
			}
			RID state_rd = state_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(state_tex) : RID();
			const bool has_weather = state_rd.is_valid() && rect.z > 0.0f && rect.w > 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_WETNESS_MAP] = has_weather ? float(bindless_block->add_texture(state_rd)) : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_WETNESS_RECT_X] = rect.x;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_WETNESS_RECT_Y] = rect.y;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_WETNESS_RECT_W] = has_weather ? rect.z : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_WETNESS_RECT_H] = has_weather ? rect.w : 0.0f;
			// Its precipitation phase (weather_precip_phase): the rain share at a height, for the raindrop rings.
			{
				static const StringName precip_phase_name = "weather_precip_phase";
				const Variant phase_var = ms->global_shader_parameter_get_internal(precip_phase_name);
				const Vector4 phase = phase_var.get_type() == Variant::VECTOR4 ? Vector4(phase_var) : Vector4();
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PRECIP_TEMPERATURE] = phase.x;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PRECIP_LAPSE] = phase.y;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PRECIP_HUMIDITY] = phase.z;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PRECIP_GROUND] = phase.w;
				static const StringName warm_nose_name = "weather_warm_nose";
				const Variant nose_var = ms->global_shader_parameter_get_internal(warm_nose_name);
				const Vector4 nose = nose_var.get_type() == Variant::VECTOR4 ? Vector4(nose_var) : Vector4();
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PRECIP_NOSE] = nose.x;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_PRECIP_NOSE_BASE] = nose.y;
				static const StringName rain_fallback_name = "weather_rain_fallback";
				const Variant fallback_var = ms->global_shader_parameter_get_internal(rain_fallback_name);
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_RAIN_FALLBACK] = fallback_var.get_type() == Variant::VECTOR4 ? MAX(Vector4(fallback_var).x, 0.0f) : 0.0f;
				// Footsteps and splashes in the ground's standing water (GroundSurface3D's water_impacts row).
				static const StringName impact_info_name = "water_impact_info";
				static const StringName impacts_name = "water_impacts";
				const Variant info_var = ms->global_shader_parameter_get_internal(impact_info_name);
				const int impact_count = info_var.get_type() == Variant::VECTOR4 ? int(Vector4(info_var).x) : 0;
				RID impacts_rd;
				if (impact_count > 0) {
					const Variant imp_var = ms->global_shader_parameter_get_internal(impacts_name);
					RID imp_tex;
					if (imp_var.get_type() == Variant::RID) {
						imp_tex = imp_var;
					} else if (imp_var.get_type() == Variant::OBJECT) {
						Object *t = imp_var;
						if (t) {
							imp_tex = t->call(SNAME("get_rid"));
						}
					}
					impacts_rd = imp_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(imp_tex) : RID();
				}
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_WATER_IMPACTS] = impacts_rd.is_valid() ? float((bindless_block->add_texture(impacts_rd) + 1u) * 32u + uint32_t(MIN(impact_count, 31))) : 0.0f;
				// Its rain map (weather_rain_map, same rect as the state map): the canopy's held water in green.
				static const StringName rain_map_name = "weather_rain_map";
				const Variant rain_var = ms->global_shader_parameter_get_internal(rain_map_name);
				RID rain_tex;
				if (rain_var.get_type() == Variant::RID) {
					rain_tex = rain_var;
				} else if (rain_var.get_type() == Variant::OBJECT) {
					Object *t = rain_var;
					if (t) {
						rain_tex = t->call(SNAME("get_rid"));
					}
				}
				RID rain_rd = rain_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(rain_tex) : RID();
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_RAIN_MAP] = (has_weather && rain_rd.is_valid()) ? float(bindless_block->add_texture(rain_rd)) : 0.0f;
				// Its 10 m wind (weather_wind_map, same rect): the rain a face catches (pt_weather_surface_rain()).
				static const StringName wind_map_name = "weather_wind_map";
				const Variant wind_var = ms->global_shader_parameter_get_internal(wind_map_name);
				RID wind_tex;
				if (wind_var.get_type() == Variant::RID) {
					wind_tex = wind_var;
				} else if (wind_var.get_type() == Variant::OBJECT) {
					Object *t = wind_var;
					if (t) {
						wind_tex = t->call(SNAME("get_rid"));
					}
				}
				RID wind_rd = wind_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(wind_tex) : RID();
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_WIND_MAP] = (has_weather && wind_rd.is_valid()) ? float(bindless_block->add_texture(wind_rd)) : 0.0f;
			}
			// The clouds' sky map (weather_cloud_sky_map over weather_cloud_sky_rect): a bounce's sky through the clouds.
			{
				static const StringName sky_map_name = "weather_cloud_sky_map";
				static const StringName sky_rect_name = "weather_cloud_sky_rect";
				const Variant sky_rect_var = ms->global_shader_parameter_get_internal(sky_rect_name);
				const Vector4 sky_rect = sky_rect_var.get_type() == Variant::VECTOR4 ? Vector4(sky_rect_var) : Vector4();
				const Variant sky_var = ms->global_shader_parameter_get_internal(sky_map_name);
				RID sky_tex;
				if (sky_var.get_type() == Variant::RID) {
					sky_tex = sky_var;
				} else if (sky_var.get_type() == Variant::OBJECT) {
					Object *t = sky_var;
					if (t) {
						sky_tex = t->call(SNAME("get_rid"));
					}
				}
				RID sky_rd = sky_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(sky_tex) : RID();
				const bool has_sky = sky_rd.is_valid() && sky_rect.z > 0.0f;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CLOUD_SKY_MAP] = has_sky ? float(bindless_block->add_texture(sky_rd)) : 0.0f;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CLOUD_SKY_X] = sky_rect.x;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CLOUD_SKY_Z] = sky_rect.y;
			}
			// The camera cut-out round the player (BaseMaterial3D camera_cutout): camera rays start past it.
			{
				static const StringName cutout_name = "camera_cutout";
				static const StringName cutout_floor_name = "camera_cutout_floor";
				const Variant cut_var = ms->global_shader_parameter_get_internal(cutout_name);
				const Vector4 cut = cut_var.get_type() == Variant::VECTOR4 ? Vector4(cut_var) : Vector4();
				const Variant floor_var = ms->global_shader_parameter_get_internal(cutout_floor_name);
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CUTOUT_X] = cut.x;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CUTOUT_Y] = cut.y;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CUTOUT_Z] = cut.z;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CUTOUT_RADIUS] = MAX(cut.w, 0.0f);
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CUTOUT_FLOOR] = floor_var.get_type() == Variant::FLOAT ? float(floor_var) : 0.0f;
			}
			// Its contact wetness (wet where water has been): weather_contact_map and weather_contact_rect.
			static const StringName contact_map_name = "weather_contact_map";
			static const StringName contact_rect_name = "weather_contact_rect";
			const Variant crect_var = ms->global_shader_parameter_get_internal(contact_rect_name);
			const Vector4 crect = crect_var.get_type() == Variant::VECTOR4 ? Vector4(crect_var) : Vector4();
			RID contact_tex;
			const Variant ctex_var = ms->global_shader_parameter_get_internal(contact_map_name);
			if (ctex_var.get_type() == Variant::RID) {
				contact_tex = ctex_var;
			} else if (ctex_var.get_type() == Variant::OBJECT) {
				Object *t = ctex_var;
				if (t) {
					contact_tex = t->call(SNAME("get_rid"));
				}
			}
			RID contact_rd = contact_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(contact_tex) : RID();
			const bool has_contact = has_weather && contact_rd.is_valid() && crect.z > 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CONTACT_WET_MAP] = has_contact ? float(bindless_block->add_texture(contact_rd)) : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CONTACT_WET_X] = crect.x;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CONTACT_WET_Z] = crect.y;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CONTACT_WET_SIZE] = has_contact ? crect.z : 0.0f;
		}
		// PhysXVehicle3D's stuck clods for BaseMaterial3D Mud (mud stage 4b).
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName splats_name = "vehicle_mud_splats";
			RID splat_tex;
			const Variant tex_var = ms->global_shader_parameter_get_internal(splats_name);
			if (tex_var.get_type() == Variant::RID) {
				splat_tex = tex_var;
			} else if (tex_var.get_type() == Variant::OBJECT) {
				Object *t = tex_var;
				if (t) {
					splat_tex = t->call(SNAME("get_rid"));
				}
			}
			RID splat_rd = splat_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(splat_tex) : RID();
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_VEHICLE_MUD_SPLATS] = splat_rd.is_valid() ? float(bindless_block->add_texture(splat_rd)) : 0.0f;
		}
		// GroundSurface3D's deform map for its BaseMaterial3D patch (turned-ground tint).
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName ground_map_name = "ground_deform_map";
			static const StringName ground_rect_name = "ground_deform_rect";
			const Variant rect_var = ms->global_shader_parameter_get_internal(ground_rect_name);
			const Vector4 rect = rect_var.get_type() == Variant::VECTOR4 ? Vector4(rect_var) : Vector4();
			RID ground_tex;
			const Variant tex_var = ms->global_shader_parameter_get_internal(ground_map_name);
			if (tex_var.get_type() == Variant::RID) {
				ground_tex = tex_var;
			} else if (tex_var.get_type() == Variant::OBJECT) {
				Object *t = tex_var;
				if (t) {
					ground_tex = t->call(SNAME("get_rid"));
				}
			}
			RID ground_rd = ground_tex.is_valid() && rect.z > 0.0f ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(ground_tex) : RID();
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_DEFORM_MAP] = ground_rd.is_valid() ? float(bindless_block->add_texture(ground_rd)) : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_DEFORM_X] = rect.x;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_DEFORM_Z] = rect.y;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_DEFORM_SIZE] = rect.z;
		}
		// And its finer near field (rect width 0 = none).
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName near_map_name = "ground_deform_near_map";
			static const StringName near_rect_name = "ground_deform_near_rect";
			const Variant rect_var = ms->global_shader_parameter_get_internal(near_rect_name);
			const Vector4 rect = rect_var.get_type() == Variant::VECTOR4 ? Vector4(rect_var) : Vector4();
			RID near_tex;
			const Variant tex_var = ms->global_shader_parameter_get_internal(near_map_name);
			if (tex_var.get_type() == Variant::RID) {
				near_tex = tex_var;
			} else if (tex_var.get_type() == Variant::OBJECT) {
				Object *t = tex_var;
				if (t) {
					near_tex = t->call(SNAME("get_rid"));
				}
			}
			RID near_rd = near_tex.is_valid() && rect.z > 0.0f ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(near_tex) : RID();
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_NEAR_MAP] = near_rd.is_valid() ? float(bindless_block->add_texture(near_rd)) : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_NEAR_X] = rect.x;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_NEAR_Z] = rect.y;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_NEAR_SIZE] = near_rd.is_valid() ? rect.z : 0.0f;
		}
		// The mud scan for the plain-material ground patch (TerrainMaterial3D's mud_scan slot; material.cpp ground_mud_detail()).
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName mud_params_name = "ground_mud_params";
			static const StringName mud_names[4] = { "ground_mud_albedo", "ground_mud_normal", "ground_mud_roughness", "ground_mud_height" };
			static const int mud_slots[4] = { SceneShaderRaytracing::RT_PARAM_GROUND_MUD_ALBEDO, SceneShaderRaytracing::RT_PARAM_GROUND_MUD_NORMAL,
				SceneShaderRaytracing::RT_PARAM_GROUND_MUD_ROUGHNESS, SceneShaderRaytracing::RT_PARAM_GROUND_MUD_HEIGHT };
			const Variant params_var = ms->global_shader_parameter_get_internal(mud_params_name);
			const Vector4 mp = params_var.get_type() == Variant::VECTOR4 ? Vector4(params_var) : Vector4();
			bool any = false;
			for (int k = 0; k < 4; k++) {
				RID tex;
				const Variant tex_var = mp.w > 0.5f ? ms->global_shader_parameter_get_internal(mud_names[k]) : Variant();
				if (tex_var.get_type() == Variant::RID) {
					tex = tex_var;
				} else if (tex_var.get_type() == Variant::OBJECT) {
					Object *t = tex_var;
					if (t) {
						tex = t->call(SNAME("get_rid"));
					}
				}
				RID rd = tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(tex) : RID();
				rt_ubo.params[mud_slots[k]] = rd.is_valid() ? float(bindless_block->add_texture(rd)) : 0.0f;
				any = any || (k == 0 && rd.is_valid());
			}
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_MUD_SCALE] = any ? mp.x : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_MUD_NORMAL_STRENGTH] = mp.y;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_MUD_ROUGHNESS_MEAN] = mp.z;
		}
		// The sand scans for the plain-material ground patch's sand (TerrainMaterial3D's sand layer and beach overlay;
		// material.cpp ground_sand_detail()) and the beach band.
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName scan_names[2][4] = { { "ground_sand_scan_albedo", "ground_sand_scan_normal", "ground_sand_scan_roughness", "ground_sand_scan_params" },
				{ "ground_beach_scan_albedo", "ground_beach_scan_normal", "ground_beach_scan_roughness", "ground_beach_scan_params" } };
			static const int base[2] = { SceneShaderRaytracing::RT_PARAM_GROUND_SAND_SCAN_ALBEDO, SceneShaderRaytracing::RT_PARAM_GROUND_BEACH_SCAN_ALBEDO };
			for (int s = 0; s < 2; s++) {
				const Variant pv = ms->global_shader_parameter_get_internal(scan_names[s][3]);
				const Vector4 sp = pv.get_type() == Variant::VECTOR4 ? Vector4(pv) : Vector4();
				bool any = false;
				for (int k = 0; k < 3; k++) {
					RID tex;
					const Variant tv = sp.w > 0.5f ? ms->global_shader_parameter_get_internal(scan_names[s][k]) : Variant();
					if (tv.get_type() == Variant::RID) {
						tex = tv;
					} else if (tv.get_type() == Variant::OBJECT) {
						Object *t = tv;
						if (t) {
							tex = t->call(SNAME("get_rid"));
						}
					}
					RID rd = tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(tex) : RID();
					rt_ubo.params[base[s] + k] = rd.is_valid() ? float(bindless_block->add_texture(rd)) : 0.0f;
					any = any || (k == 0 && rd.is_valid());
				}
				// albedo, normal, roughness, then scale, normal strength, roughness mean (the slots run in that order)
				rt_ubo.params[base[s] + 3] = any ? sp.x : 0.0f;
				rt_ubo.params[base[s] + 4] = sp.y;
				rt_ubo.params[base[s] + 5] = sp.z;
				// Its height map (sand puddles and drying; material.cpp ground_mud_prepare()).
				static const StringName height_names[2] = { "ground_sand_scan_height", "ground_beach_scan_height" };
				static const int height_slots[2] = { SceneShaderRaytracing::RT_PARAM_GROUND_SAND_SCAN_HEIGHT, SceneShaderRaytracing::RT_PARAM_GROUND_BEACH_SCAN_HEIGHT };
				RID htex;
				const Variant hv = any ? ms->global_shader_parameter_get_internal(height_names[s]) : Variant();
				if (hv.get_type() == Variant::RID) {
					htex = hv;
				} else if (hv.get_type() == Variant::OBJECT) {
					Object *t = hv;
					if (t) {
						htex = t->call(SNAME("get_rid"));
					}
				}
				RID hrd = htex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(htex) : RID();
				rt_ubo.params[height_slots[s]] = hrd.is_valid() ? float(bindless_block->add_texture(hrd)) : 0.0f;
			}
			static const StringName band_name = "ground_beach_band";
			const Variant bv = ms->global_shader_parameter_get_internal(band_name);
			const Vector4 band = bv.get_type() == Variant::VECTOR4 ? Vector4(bv) : Vector4();
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_BEACH_SEA_LEVEL] = band.x;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_BEACH_HEIGHT] = band.w > 0.5f ? band.y : -1e9f;
		}
		// WeatherMap3D's aerosol haze as a traced medium (weather_haze_medium: extinction, albedo, scale height, base;
		// weather_haze_reach), published while the scene is path traced.
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName haze_medium_name = "weather_haze_medium";
			static const StringName haze_reach_name = "weather_haze_reach";
			const Variant medium_var = ms->global_shader_parameter_get_internal(haze_medium_name);
			const Vector4 medium = medium_var.get_type() == Variant::VECTOR4 ? Vector4(medium_var) : Vector4();
			const Variant reach_var = ms->global_shader_parameter_get_internal(haze_reach_name);
			const bool has_haze = medium.x > 0.0f && medium.z > 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_HAZE_SIGMA] = has_haze ? medium.x : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_HAZE_ALBEDO] = medium.y;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_HAZE_HEIGHT] = has_haze ? medium.z : 1.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_HAZE_BASE] = float(double(medium.w) - p_state->rt_origin.y);
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_HAZE_REACH] = reach_var.get_type() == Variant::FLOAT ? float(reach_var) : 0.0f;
		}
		// And its wind ripple map, for the far ripples past the window (rect width 0 = ripples off).
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName ripple_map_name = "ground_ripple_map";
			static const StringName ripple_rect_name = "ground_ripple_rect";
			const Variant rect_var = ms->global_shader_parameter_get_internal(ripple_rect_name);
			const Vector4 rect = rect_var.get_type() == Variant::VECTOR4 ? Vector4(rect_var) : Vector4();
			RID ripple_tex;
			const Variant tex_var = ms->global_shader_parameter_get_internal(ripple_map_name);
			if (tex_var.get_type() == Variant::RID) {
				ripple_tex = tex_var;
			} else if (tex_var.get_type() == Variant::OBJECT) {
				Object *t = tex_var;
				if (t) {
					ripple_tex = t->call(SNAME("get_rid"));
				}
			}
			RID ripple_rd = ripple_tex.is_valid() && rect.z > 0.0f ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(ripple_tex) : RID();
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_RIPPLE_MAP] = ripple_rd.is_valid() ? float(bindless_block->add_texture(ripple_rd)) : 0.0f;
		}
		// And its pore water map (sand stage 4): wet sand's look.
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName wet_map_name = "ground_wet_map";
			RID wet_tex;
			const Variant tex_var = ms->global_shader_parameter_get_internal(wet_map_name);
			if (tex_var.get_type() == Variant::RID) {
				wet_tex = tex_var;
			} else if (tex_var.get_type() == Variant::OBJECT) {
				Object *t = tex_var;
				if (t) {
					wet_tex = t->call(SNAME("get_rid"));
				}
			}
			RID wet_rd = wet_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(wet_tex) : RID();
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_GROUND_WET_MAP] = wet_rd.is_valid() ? float(bindless_block->add_texture(wet_rd)) : 0.0f;
		}
		// Snow for BaseMaterial3D Snow: SnowCover3D's global snow map (depth, albedo, wetness,
		// density) and its rect, as the raster shader reads them. Width 0 = no snowpack.
		{
			RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
			static const StringName snow_map_name = "snow_map";
			static const StringName snow_map_rect_name = "snow_map_rect";
			const Variant rect_var = ms->global_shader_parameter_get_internal(snow_map_rect_name);
			const Vector4 rect = rect_var.get_type() == Variant::VECTOR4 ? Vector4(rect_var) : Vector4();
			RID snow_tex;
			const Variant tex_var = ms->global_shader_parameter_get_internal(snow_map_name);
			if (tex_var.get_type() == Variant::RID) {
				snow_tex = tex_var;
			} else if (tex_var.get_type() == Variant::OBJECT) {
				Object *t = tex_var;
				if (t) {
					snow_tex = t->call(SNAME("get_rid"));
				}
			}
			RID snow_rd = snow_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(snow_tex) : RID();
			const bool has_snow = snow_rd.is_valid() && rect.z > 0.0f && rect.w > 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_MAP] = has_snow ? float(bindless_block->add_texture(snow_rd)) : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_RECT_X] = rect.x;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_RECT_Y] = rect.y;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_RECT_W] = has_snow ? rect.z : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_RECT_H] = has_snow ? rect.w : 0.0f;
			// Its catch map (shelter under overhangs, snow held in tree crowns).
			{
				static const StringName snow_catch_name = "snow_catch_map";
				RID catch_tex;
				const Variant cv = ms->global_shader_parameter_get_internal(snow_catch_name);
				if (cv.get_type() == Variant::RID) {
					catch_tex = cv;
				} else if (cv.get_type() == Variant::OBJECT) {
					Object *t = cv;
					if (t) {
						catch_tex = t->call(SNAME("get_rid"));
					}
				}
				RID catch_rd = has_snow && catch_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(catch_tex) : RID();
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_CATCH_MAP] = catch_rd.is_valid() ? float(bindless_block->add_texture(catch_rd)) : 0.0f;
				static const StringName snow_exact_name = "snow_exact_glints";
				const Variant exact_var = ms->global_shader_parameter_get_internal(snow_exact_name);
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_EXACT_GLINTS] = (exact_var.get_type() == Variant::BOOL && bool(exact_var)) ? 1.0f : 0.0f;
			}
			// The world tier, the same way.
			static const StringName snow_world_map_name = "snow_world_map";
			static const StringName snow_world_rect_name = "snow_world_rect";
			const Variant wrect_var = ms->global_shader_parameter_get_internal(snow_world_rect_name);
			const Vector4 wrect = wrect_var.get_type() == Variant::VECTOR4 ? Vector4(wrect_var) : Vector4();
			RID world_tex;
			const Variant wtex_var = ms->global_shader_parameter_get_internal(snow_world_map_name);
			if (wtex_var.get_type() == Variant::RID) {
				world_tex = wtex_var;
			} else if (wtex_var.get_type() == Variant::OBJECT) {
				Object *t = wtex_var;
				if (t) {
					world_tex = t->call(SNAME("get_rid"));
				}
			}
			RID world_rd = world_tex.is_valid() ? RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(world_tex) : RID();
			const bool has_world = world_rd.is_valid() && wrect.z > 0.0f && wrect.w > 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_WORLD_MAP] = has_world ? float(bindless_block->add_texture(world_rd)) : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_WORLD_RECT_X] = wrect.x;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_WORLD_RECT_Y] = wrect.y;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_WORLD_RECT_W] = has_world ? wrect.z : 0.0f;
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_SNOW_WORLD_RECT_H] = has_world ? wrect.w : 0.0f;
		}
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_RADIANCE_CACHE] = (p_state && p_state->radiance_cache_buffer.is_valid() && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/radiance_cache")) ? (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/radiance_cache_every_bounce") ? 2.0f : 1.0f) : 0.0f; // 2: every bounce (SHaRC rules)
		rt_ubo.params[SceneShaderRaytracing::RT_PARAM_RADIANCE_CACHE_BEFORE_MATERIAL] = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/radiance_cache_before_material") ? 1.0f : 0.0f;
		// Water caustics (raytracing_caustics_inc.glsl): the slot written turns every frame; the
		// shader centres the map's square on what the camera looked at.
		// Skipped while no material can bound a medium: the photons would only land on dry ground. The slot does not
		// turn then, so the one written next was cleared by the last frame that ran, and that frame's map is not read.
		// The same while the traced variant leaves the photons out (RT_FLAG_SCENE_NO_MEDIA): a material that brings water
		// may only be found after the frame picked its variant, and a slot turned without its photon pass is not cleared.
		if (p_state && (p_rt_flags & SceneShaderRaytracing::RT_FLAG_SCENE_NO_MEDIA) == 0 && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/caustics") && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/refraction") && _materials_bound_media()) {
			if (!p_state->caustics_buffer.is_valid()) {
				Vector<uint8_t> zeros;
				zeros.resize(RT_CAUSTICS_VOLUME_UINTS * sizeof(uint32_t));
				zeros.fill(0);
				p_state->caustics_buffer = RD::get_singleton()->storage_buffer_create(zeros.size(), zeros);
				RD::get_singleton()->set_resource_name(p_state->caustics_buffer, "RT Caustics");
				p_state->caustics_history = false;
			}
			p_state->caustics_slot = (p_state->caustics_slot + 1) % 3;
			const uint32_t cascades = (uint32_t)CLAMP((int)GLOBAL_GET_CACHED(int, "rendering/pathtracing/caustics_cascades"), 1, (int)RT_CAUSTICS_CASCADES);
			const bool caustics_volume = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/caustics_volume");
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CAUSTICS_STATE] = float(1u + p_state->caustics_slot + (p_state->caustics_history ? 4u : 0u) + 8u * (cascades - 1u) + (caustics_volume ? 32u : 0u));
			rt_ubo.params[SceneShaderRaytracing::RT_PARAM_CAUSTICS_SIZE] = MAX(1.0f, (float)GLOBAL_GET_CACHED(double, "rendering/pathtracing/caustics_area"));
			p_state->caustics_history = true;
		} else if (p_state) {
			p_state->caustics_history = false;
		}
		// Color backgrounds, as the raster clear (render_forward_clustered.cpp): camera rays that
		// miss show them instead of the radiance map, which holds no sky here.
		if (p_render_data && owner->is_environment(p_render_data->environment) && !p_render_data->transparent_bg) {
			RID env = p_render_data->environment;
			RSE::EnvironmentBG bg_mode = owner->environment_get_background(env);
			if (bg_mode == RSE::ENV_BG_COLOR || bg_mode == RSE::ENV_BG_CLEAR_COLOR) {
				float energy = owner->environment_get_bg_energy_multiplier(env) * owner->environment_get_bg_intensity(env);
				if (p_render_data->camera_attributes.is_valid()) {
					energy *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
				}
				Color bg = (bg_mode == RSE::ENV_BG_CLEAR_COLOR ? (p_state ? p_state->default_bg_color : Color(0, 0, 0)) : owner->environment_get_bg_color(env)).srgb_to_linear();
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_BG_COLOR_R] = bg.r * energy;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_BG_COLOR_G] = bg.g * energy;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_BG_COLOR_B] = bg.b * energy;
				rt_ubo.params[SceneShaderRaytracing::RT_PARAM_BG_COLOR_ENABLED] = 1.0f;
			}
		}

		// Upload the light buffer and the light grid, grown by doubling.
		{
			const uint32_t needed = MAX(rt_light_count, 1u);
			if (!p_state->light_buffer.is_valid() || p_state->light_buffer_capacity < needed) {
				if (p_state->light_buffer.is_valid()) {
					RD::get_singleton()->free_rid(p_state->light_buffer);
				}
				p_state->light_buffer_capacity = MAX(64u, Math::next_power_of_2(needed));
				p_state->light_buffer = RD::get_singleton()->storage_buffer_create(p_state->light_buffer_capacity * sizeof(RT_LightData));
				RD::get_singleton()->set_resource_name(p_state->light_buffer, "RT Light Buffer");
			}
			RD::get_singleton()->buffer_update(p_state->light_buffer, 0, needed * sizeof(RT_LightData), rt_light_data);

			const LocalVector<uint32_t> &rt_light_grid = rt_light_grid_scratch;
			// The emissive triangles' sums and the pool of points on them follow the data (_update_emissive_pool() fills them).
			const bool emissive = rt_light_grid.size() >= RT_LIGHT_GRID_HEADER && rt_light_grid[9] != 0;
			p_state->emissive_bins = emissive ? rt_light_grid[rt_light_grid[9] + 4] : 0;
			p_state->emissive_pool_wanted = emissive && rt_light_grid[10] != 0;
			const uint32_t grid_needed = emissive ? rt_light_grid[11] : rt_light_grid.size();
			if (!p_state->light_grid_buffer.is_valid() || p_state->light_grid_buffer_capacity < grid_needed) {
				if (p_state->light_grid_buffer.is_valid()) {
					RD::get_singleton()->free_rid(p_state->light_grid_buffer);
				}
				p_state->light_grid_buffer_capacity = MAX(1024u, Math::next_power_of_2(grid_needed));
				p_state->light_grid_buffer = RD::get_singleton()->storage_buffer_create(p_state->light_grid_buffer_capacity * sizeof(uint32_t));
				RD::get_singleton()->set_resource_name(p_state->light_grid_buffer, "RT Light Grid");
			}
			RD::get_singleton()->buffer_update(p_state->light_grid_buffer, 0, rt_light_grid.size() * sizeof(uint32_t), rt_light_grid.ptr());
		}

		if (!p_state->params_buffer.is_valid()) {
			p_state->params_buffer = RD::get_singleton()->uniform_buffer_create(sizeof(rt_ubo));
			RD::get_singleton()->set_resource_name(p_state->params_buffer, "RT Params Buffer");
		}
		RD::get_singleton()->buffer_update(p_state->params_buffer, 0, sizeof(rt_ubo), &rt_ubo);

		RD::Uniform u;
		u.binding = 6;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		u.append_id(p_state->params_buffer);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 35;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		Ref<RendererRD::Fog::VolumetricFog> vfog = _rt_get_volumetric_fog(p_render_data);
		u.append_id(vfog.is_valid() ? vfog->fog_map : RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE));
		uniforms.push_back(u);
	}

	// Binding 7: Sky radiance octahedral map (for pathtracing sky sampling).
	{
		RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
		const bool use_octmap_array = owner->is_using_radiance_octmap_array();
		RID radiance_texture;

		if (p_render_data && p_render_data->environment.is_valid()) {
			RID sky_rid = owner->environment_get_sky(p_render_data->environment);
			if (sky_rid.is_valid()) {
				radiance_texture = use_octmap_array
						? owner->sky.sky_get_radiance_texture_rd(sky_rid)
						: owner->sky.sky_get_radiance_2d_texture_rd(sky_rid);
			}
		}

		// Fall back to a default whose type matches the shader's declared binding.
		if (!radiance_texture.is_valid()) {
			radiance_texture = texture_storage->texture_rd_get_default(use_octmap_array
							? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK
							: RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		}

		RD::Uniform u;
		u.binding = 7;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(radiance_texture);
		uniforms.push_back(u);
	}

	// Binding 55: the sky's importance map for its light sample (raytracing_sky_nee_inc.glsl), rebuilt from the
	// radiance map above before the trace. A small stand-in while off, which the shader never reads (its length
	// fails rt_sky_nee_active()).
	{
		const bool sky_nee = (p_rt_flags & SceneShaderRaytracing::RT_FLAG_SKY_NEE_ENABLED) != 0;
		// ReSTIR's reservoirs weigh the camera hit's own sky sample against its bounce (raytracing_restir_pt_inc.glsl).
		const bool by_need = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/sky_light_sampling_by_need") && (p_rt_flags & SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED) == 0;
		RID sky_rid = (p_render_data && p_render_data->environment.is_valid()) ? owner->environment_get_sky(p_render_data->environment) : RID();
		if (sky_nee && sky_rid.is_valid()) {
			const bool use_octmap_array = owner->is_using_radiance_octmap_array();
			RID radiance_texture = use_octmap_array ? owner->sky.sky_get_radiance_texture_rd(sky_rid) : owner->sky.sky_get_radiance_2d_texture_rd(sky_rid);
			if (radiance_texture.is_valid()) {
				_update_sky_importance(p_state, radiance_texture, owner->sky.sky_get_uv_border_size(sky_rid), use_octmap_array, by_need);
			}
		} else if (p_state->sky_importance_buffer.is_valid()) {
			RD::get_singleton()->free_rid(p_state->sky_importance_buffer);
			p_state->sky_importance_buffer = RID();
		}
		RD::Uniform u;
		u.binding = 55;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->sky_importance_buffer.is_valid() ? p_state->sky_importance_buffer : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		uniforms.push_back(u);
	}

	// Binding 8: Sampler for radiance texture (linear filtering with mipmaps and clamp).
	{
		RD::Uniform u;
		u.binding = 8;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		u.append_id(RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(
				RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
		uniforms.push_back(u);
	}

	// Bindings 9-12: DLSS Ray Reconstruction output buffers (only in DLSS RR shader variant).
	bool dlss_rr_enabled = dlss_rr_has_buffers(rb);
	if (dlss_rr_enabled) {
		// Binding 9: DLSS RR Diffuse Albedo
		{
			RD::Uniform u;
			u.binding = 9;
			u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			u.append_id(dlss_rr_get_diffuse_albedo(rb));
			uniforms.push_back(u);
		}

		// Binding 10: DLSS RR Specular Albedo
		{
			RD::Uniform u;
			u.binding = 10;
			u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			u.append_id(dlss_rr_get_specular_albedo(rb));
			uniforms.push_back(u);
		}

		// Binding 11: DLSS RR Normal + Roughness
		{
			RD::Uniform u;
			u.binding = 11;
			u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			u.append_id(dlss_rr_get_normal_roughness(rb));
			uniforms.push_back(u);
		}

		// Binding 12: DLSS RR Specular Motion Vectors
		{
			RD::Uniform u;
			u.binding = 12;
			u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			u.append_id(dlss_rr_get_specular_motion_vectors(rb));
			uniforms.push_back(u);
		}
	}

	// Binding 13: Light buffer (SSBO).
	{
		RD::Uniform u;
		u.binding = 13;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		if (p_state->light_buffer.is_valid()) {
			u.append_id(p_state->light_buffer);
		} else {
			u.append_id(RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		}
		uniforms.push_back(u);
	}

	// Binding 44: the light visibility memory (SSBO; raytracing_lights_inc.glsl).
	// Made once, zeroed (an empty table), and kept: what it learns carries over frames.
	{
		if (!p_state->light_visibility_buffer.is_valid()) {
			Vector<uint8_t> zeros;
			zeros.resize(RT_LIGHT_VISIBILITY_UINTS * sizeof(uint32_t));
			zeros.fill(0);
			p_state->light_visibility_buffer = RD::get_singleton()->storage_buffer_create(zeros.size(), zeros);
			RD::get_singleton()->set_resource_name(p_state->light_visibility_buffer, "RT Light Visibility");
		}
		RD::Uniform u;
		u.binding = 44;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->light_visibility_buffer);
		uniforms.push_back(u);
	}

	// Binding 45: the radiance cache (SSBO; raytracing_radiance_cache_inc.glsl).
	// Made once, zeroed, and kept: cells carry their means over frames. ORCA's per-frame map lies after the cells, so
	// the buffer is made with it once ORCA is first wanted (orca_wanted()), the cells starting over then.
	{
		const bool orca = orca_wanted(p_rt_flags);
		if (p_state->radiance_cache_buffer.is_valid() && orca && !p_state->radiance_cache_has_orca) {
			RD::get_singleton()->free_rid(p_state->radiance_cache_buffer);
			p_state->radiance_cache_buffer = RID();
		}
		if (!p_state->radiance_cache_buffer.is_valid()) {
			p_state->radiance_cache_has_orca = orca;
			Vector<uint8_t> zeros;
			zeros.resize((RT_RADIANCE_CACHE_UINTS + (orca ? RT_ORCA_UINTS : 0)) * sizeof(uint32_t));
			zeros.fill(0);
			p_state->radiance_cache_buffer = RD::get_singleton()->storage_buffer_create(zeros.size(), zeros);
			RD::get_singleton()->set_resource_name(p_state->radiance_cache_buffer, "RT Radiance Cache");
		}
		if (perf_feature_take_readback(PERF_READBACK_RADIANCE)) {
			// A sample is enough: cells are hashed all over the table.
			RD::get_singleton()->buffer_get_data_async(p_state->radiance_cache_buffer, callable_mp_static(&RenderRaytracing::_radiance_cache_sample_read), 0, 4096 * 16 * sizeof(uint32_t));
		}
		RD::Uniform u;
		u.binding = 45;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->radiance_cache_buffer);
		uniforms.push_back(u);
	}

	// Binding 60: the path queue (rendering/pathtracing/path_core 1 and 2, scene_raytracing_raygen.glsl RT_PQ_*): the path
	// of every pixel of a pool of whole rows between the trace's dispatches, field-major (the path core runs a pool
	// through every pass, then the next: path_pool_paths()). Its fields are written before they are read each frame,
	// so it is made without data, sized for the internal size's rows and the radiance cache records a path may keep
	// (four with radiance_cache_every_bounce, else one; the raygen keeps no more). Without a path core the trace keeps those
	// records here itself, in a ring of slots (rt_rcr_store()).
	{
		// ORCA's sparse pass trains with every path it traces, so as many as the GPU keeps in flight.
		const uint64_t ring_slots = orca_wanted(p_rt_flags) ? RT_RC_RECORD_SLOTS * 4 : RT_RC_RECORD_SLOTS;
		const uint64_t ring_bytes = (4 + ring_slots * RT_RC_RECORD_SLOT_WORDS) * sizeof(uint32_t);
		uint32_t paths = 0;
		uint64_t bytes = ring_bytes;
		uint32_t wf_capacity = 0;
		if (path_core_wanted(p_rt_flags)) {
			const Size2i size = rb->get_internal_size();
			const uint32_t records = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/radiance_cache_every_bounce") ? 4u : 1u;
			const uint32_t width = uint32_t(MAX(size.width, 1));
			// Whole rows of the internal width; a render size below it (dynamic resolution) fits more of its rows.
			paths = MAX(MIN(uint32_t(MAX(size.height, 1)) * width, path_pool_paths()) / width, 1u) * width;
			bytes = uint64_t(paths) * (RT_PATH_QUEUE_BASE_WORDS + records * RT_PATH_QUEUE_RECORD_WORDS) * sizeof(uint32_t);
			// rendering/pathtracing/path_core 2: the wavefront's region after every plane a path may use
			// (raytracing_common_inc.glsl rt_wf_base()), for the same pool.
			if (path_wavefront_wanted(p_rt_flags)) {
				wf_capacity = paths;
				bytes = (uint64_t(paths) * RT_PATH_WAVEFRONT_PLANE_WORDS + RT_PATH_WAVEFRONT_HEADER_WORDS + uint64_t(wf_capacity) * (1 + RT_PATH_WAVEFRONT_FIELDS)) * sizeof(uint32_t);
			}
			if (bytes > uint64_t(UINT32_MAX)) {
				WARN_PRINT_ONCE("Path tracing: the path queue (rendering/pathtracing/path_core) would pass 4 GiB; tracing in one dispatch. Lower BERLENGA_PT_PATH_POOL.");
				paths = 0;
				bytes = ring_bytes;
				wf_capacity = 0;
			}
		}
		// The trace runs in one dispatch until the path core's variants are built, so its ring fits either way.
		bytes = MAX(bytes, ring_bytes);
		if (wf_capacity > 0 && !p_state->path_wf_args_buffer.is_valid()) {
			p_state->path_wf_args_buffer = RD::get_singleton()->storage_buffer_create(RT_PATH_WAVEFRONT_KEYS * 3 * sizeof(uint32_t), {}, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
			RD::get_singleton()->set_resource_name(p_state->path_wf_args_buffer, "RT Path Wavefront Shade Args");
		}
		p_state->path_wf_capacity = wf_capacity;
		if (p_state->path_queue_buffer.is_valid() && p_state->path_queue_bytes != bytes) {
			RD::get_singleton()->free_rid(p_state->path_queue_buffer);
			p_state->path_queue_buffer = RID();
		}
		if (!p_state->path_queue_buffer.is_valid()) {
			p_state->path_queue_buffer = RD::get_singleton()->storage_buffer_create(uint32_t(bytes));
			RD::get_singleton()->set_resource_name(p_state->path_queue_buffer, "RT Path Queue");
			p_state->path_queue_bytes = bytes;
		}
		p_state->path_queue_paths = paths;
		RD::Uniform u;
		u.binding = 60;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->path_queue_buffer);
		uniforms.push_back(u);
	}

	// Binding 61: geometry hit streaming feedback (RTClusters::HitHeader, rt_geometry_hit_report()), written by the
	// closest hits. A stand-in while off; the hit shaders only touch it with RT_GEOMETRY_HIT_STREAMING.
	{
		RD::Uniform u;
		u.binding = 61;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(clusters.get_hit_buffer().is_valid() ? clusters.get_hit_buffer() : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		uniforms.push_back(u);
	}

	// Binding 62: primary-hit coverage per plant record (coverage_register(), rt_count_primary_coverage()). The zeroed
	// stand-in holds no entries, so nothing is counted.
	{
		RD::Uniform u;
		u.binding = 62;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->coverage_live ? p_state->coverage_buffer : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		uniforms.push_back(u);
	}

	// Binding 63: page feedback for virtual textures (PageFeedbackRD), written by the camera's closest hits of the
	// materials that write PAGE_FEEDBACK (raytracing_custom_fragment_inc.glsl). begin_scene() has swapped it this frame.
	{
		PageFeedbackRD *page_feedback = PageFeedbackRD::get_singleton();
		RD::Uniform u;
		u.binding = 63;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(page_feedback ? page_feedback->get_uniform_rid() : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		uniforms.push_back(u);
	}

	// Binding 64: per 8 x 8 cell, whether the cheap hit group could not shade it (raytracing_common_inc.glsl); kept from
	// frame to frame.
	{
		if (!p_state->cheap_refused_buffer.is_valid()) {
			Vector<uint8_t> zeros;
			zeros.resize(480 * 270 * sizeof(uint32_t));
			zeros.fill(0);
			p_state->cheap_refused_buffer = RD::get_singleton()->storage_buffer_create(zeros.size(), zeros);
			RD::get_singleton()->set_resource_name(p_state->cheap_refused_buffer, "RT Cheap Hits Refused");
		}
		RD::Uniform u;
		u.binding = 64;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->cheap_refused_buffer);
		uniforms.push_back(u);
	}

	// Binding 51: light reuse reservoirs (SSBO; raytracing_lights_inc.glsl). A small stand-in
	// while off, which the shader never reads (RT_PARAM_LIGHT_REUSE is 0).
	{
		RD::Uniform u;
		u.binding = 51;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->light_reuse_buffer.is_valid() ? p_state->light_reuse_buffer : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		uniforms.push_back(u);
	}

	// Binding 52: indirect light reuse reservoirs (SSBO; raytracing_indirect_reuse_inc.glsl). A
	// small stand-in while off, which the shader never reads (RT_PARAM_INDIRECT_REUSE is 0).
	{
		RD::Uniform u;
		u.binding = 52;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->indirect_reuse_buffer.is_valid() ? p_state->indirect_reuse_buffer : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		uniforms.push_back(u);
	}

	// Bindings 53-54: texture streaming feedback (raytracing_entry_material_inc.glsl, rt_streaming_report()):
	// the streamer's feedback buffer, which raster fragments write too, and each material table entry's index
	// into it. Small stand-ins while streaming is off; the shaders only read them with RT_TEXTURE_STREAMING.
	{
		_update_streaming_feedback();
		RID feedback;
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
		if (TextureStreaming::get_singleton()) {
			feedback = TextureStreaming::get_singleton()->feedback_buffer_get_uniform_rid();
		}
#endif
		const RID stand_in = RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer();
		RD::Uniform u;
		u.binding = 53;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(feedback.is_valid() ? feedback : stand_in);
		uniforms.push_back(u);
		u = RD::Uniform();
		u.binding = 54;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(streaming_index_buffer.is_valid() ? streaming_index_buffer : stand_in);
		uniforms.push_back(u);
	}

	// Binding 46: the water caustics map (SSBO; raytracing_caustics_inc.glsl). A small stand-in
	// until caustics are first enabled.
	{
		RD::Uniform u;
		u.binding = 46;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->caustics_buffer.is_valid() ? p_state->caustics_buffer : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		uniforms.push_back(u);
	}

	// Binding 42: the light grid (SSBO, uints; build_light_grid).
	{
		RD::Uniform u;
		u.binding = 42;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		if (p_state->light_grid_buffer.is_valid()) {
			u.append_id(p_state->light_grid_buffer);
		} else {
			u.append_id(RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		}
		uniforms.push_back(u);
	}

	// Bindings 47-49: simulated gas for the path tracer (raytracing_volume_inc.glsl), published by
	// the simulation this frame (RTVolumes); defaults with world_max.w = 0 when there is none.
	{
		struct VolumeParams {
			uint32_t level[40];
			float world_min[4];
			float world_max[4];
			float block_size[4];
			float medium[4];
			float emission[4];
			float heat_ramp[8][4];
			float smoke_color[4];
			float shimmer[4];
		};
		static_assert(sizeof(VolumeParams) == 400, "RTVolumeParams layout changed");
		VolumeParams vp = {};
		RTSparseVolume vol;
		const bool has_volume = RTVolumes::get_volume(vol);
		// Published for this view only: the resources are the simulation's per-frame transients.
		RTVolumes::clear();
		if (has_volume) {
			memcpy(vp.level, vol.level, sizeof(vp.level));
			vp.world_min[0] = vol.world_min.x;
			vp.world_min[1] = vol.world_min.y;
			vp.world_min[2] = vol.world_min.z;
			vp.world_min[3] = vol.units_per_meter;
			vp.world_max[0] = vol.world_max.x;
			vp.world_max[1] = vol.world_max.y;
			vp.world_max[2] = vol.world_max.z;
			vp.world_max[3] = 1.0f;
			vp.block_size[0] = vol.block_size.x;
			vp.block_size[1] = vol.block_size.y;
			vp.block_size[2] = vol.block_size.z;
			vp.block_size[3] = float(vol.layer);
			vp.medium[0] = vol.extinction;
			vp.medium[1] = vol.albedo;
			vp.medium[2] = vol.anisotropy;
			vp.medium[3] = vol.density_majorant;
			vp.emission[0] = vol.emission_scale;
			vp.emission[1] = vol.temperature_range > 0.0f ? 1.0f / vol.temperature_range : 1.0f;
			vp.emission[2] = vol.emission_scale > 0.0f ? (vol.emission_proxy_light ? 2.0f : 1.0f) : 0.0f;
			for (int i = 0; i < 8; i++) {
				vp.heat_ramp[i][0] = vol.heat_ramp[i].r;
				vp.heat_ramp[i][1] = vol.heat_ramp[i].g;
				vp.heat_ramp[i][2] = vol.heat_ramp[i].b;
				vp.heat_ramp[i][3] = 1.0f;
			}
			vp.smoke_color[0] = vol.smoke_color.r;
			vp.smoke_color[1] = vol.smoke_color.g;
			vp.smoke_color[2] = vol.smoke_color.b;
			vp.shimmer[0] = vol.temperature_range > 0.0f ? vol.shimmer_kelvin / vol.temperature_range : 0.0f;
			vp.shimmer[1] = vol.shimmer_air_kelvin;
			vp.shimmer[2] = vol.shimmer_turbulence;
			vp.shimmer[3] = vol.shimmer_time;
		}
		// No simulated gas this frame: the dense boxes (waterfall mist), if any. emission.w holds their
		// count, which switches the shader to them; level[] holds the boxes, two uvec4 each.
		RTDenseVolumes dense;
		RID dense_texture;
		if (!has_volume && RTVolumes::get_dense(dense)) {
			dense_texture = RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(dense.texture);
		}
		if (dense_texture.is_valid()) {
			const int count = MIN((int)dense.boxes.size(), RTDenseVolumes::MAX_BOXES);
			Vector3 lo(1e30f, 1e30f, 1e30f);
			Vector3 hi(-1e30f, -1e30f, -1e30f);
			for (int i = 0; i < count; i++) {
				const RTDenseBox &b = dense.boxes[i];
				const float f[4] = { float(b.origin.x), float(b.origin.y), float(b.origin.z), b.cell };
				memcpy(&vp.level[i * 8], f, sizeof(f));
				vp.level[i * 8 + 4] = uint32_t(b.size.x);
				vp.level[i * 8 + 5] = uint32_t(b.size.y);
				vp.level[i * 8 + 6] = uint32_t(b.size.z);
				vp.level[i * 8 + 7] = uint32_t(b.atlas_z);
				lo = lo.min(b.origin);
				hi = hi.max(b.origin + Vector3(b.size) * b.cell);
			}
			vp.world_min[0] = lo.x;
			vp.world_min[1] = lo.y;
			vp.world_min[2] = lo.z;
			vp.world_min[3] = 1.0f;
			vp.world_max[0] = hi.x;
			vp.world_max[1] = hi.y;
			vp.world_max[2] = hi.z;
			vp.world_max[3] = 1.0f;
			vp.block_size[0] = 1.0f; // empty space is skipped a metre at a time
			vp.block_size[1] = 1.0f;
			vp.block_size[2] = 1.0f;
			vp.medium[0] = dense.extinction;
			vp.medium[1] = dense.albedo;
			vp.medium[2] = dense.anisotropy;
			vp.medium[3] = MAX(dense.max_density, 1e-6f);
			vp.emission[3] = float(count);
			vp.smoke_color[0] = dense.color.r;
			vp.smoke_color[1] = dense.color.g;
			vp.smoke_color[2] = dense.color.b;
		} else if (!has_volume) {
			vp.world_min[3] = 1.0f;
		}
		if (!p_state->volume_params_buffer.is_valid()) {
			p_state->volume_params_buffer = RD::get_singleton()->storage_buffer_create(sizeof(VolumeParams));
			RD::get_singleton()->set_resource_name(p_state->volume_params_buffer, "RT Volume Params");
		}
		RD::get_singleton()->buffer_update(p_state->volume_params_buffer, 0, sizeof(VolumeParams), &vp);
		p_state->volume_active = vp.world_max[3] > 0.5f; // rt_volume_enabled()

		RD::Uniform u;
		u.binding = 47;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(has_volume ? vol.density : (dense_texture.is_valid() ? dense_texture : RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_BLACK)));
		uniforms.push_back(u);

		u = RD::Uniform();
		u.binding = 48;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(has_volume ? vol.table : RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		uniforms.push_back(u);

		u = RD::Uniform();
		u.binding = 49;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->volume_params_buffer);
		uniforms.push_back(u);
	}

	// Binding 14: Global shader uniforms SSBO.
	{
		RD::Uniform u;
		u.binding = 14;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		RID buf = RendererRD::MaterialStorage::get_singleton()->global_shader_uniforms_get_storage_buffer();
		if (buf.is_valid()) {
			u.append_id(buf);
		} else {
			u.append_id(RendererRD::MeshStorage::get_singleton()->get_default_rd_storage_buffer());
		}
		uniforms.push_back(u);
	}

	// Binding 15: RT depth output (R32F storage image for writing depth from closest_hit/miss).
	{
		RD::Uniform u;
		u.binding = 15;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.append_id(rt_get_depth_texture(rb));
		uniforms.push_back(u);
	}

	// Binding 50: a shader medium's scattering (RT_MEDIUM_CODE_SCATTER), from the hit that entered it to raygen.
	{
		RD::Uniform u;
		u.binding = 50;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.append_id(rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_MEDIUM));
		uniforms.push_back(u);
	}

	// Binding 43: the transparent pass's light cache, both image pairs (#72).
	{
		RD::Uniform u;
		u.binding = 43;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		for (const RID &tex : p_state->light_cache) {
			u.append_id(tex);
		}
		uniforms.push_back(u);
	}

	// Bindings 16-27: Material samplers (12 filter/repeat combinations for custom shaders).
	// The render buffers' own, as raster's scene pass binds: they carry the mipmap bias (upscaler ratio, TAA,
	// project setting) and the viewport's anisotropic level, which the defaults lack.
	{
		RendererRD::MaterialStorage::Samplers samplers = rb->get_samplers();
		if (samplers.is_null()) {
			samplers = RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default();
		}
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
		if (TextureStreaming::get_singleton()) {
			TextureStreaming::get_singleton()->feedback_report_mipmap_bias(samplers.mipmap_bias);
		} // Feedback reads the mip the sampler reads.
#endif
		samplers.append_uniforms(uniforms, 16);
	}

	// Binding 28: Velocity output (RG16F). Past the 16-27 sampler range.
	{
		rb->ensure_velocity();
		RD::Uniform u;
		u.binding = 28;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.append_id(rb->get_velocity_buffer(false));
		uniforms.push_back(u);
	}

	// Bindings 29-30: Pre-pass depth/color for depth composite (shared viewports).
	{
		const bool composite = (p_rt_flags & SceneShaderRaytracing::RT_FLAG_DEPTH_COMPOSITE_ENABLED) != 0;
		RID fallback = RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		RD::Uniform u;
		u.binding = 29;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		// The ray-traced GI tier gathers from the raster depth (render_forward_clustered_pt.cpp, _render_rt_gi()).
		const bool hybrid_gi = (p_rt_flags & SceneShaderRaytracing::RT_FLAG_HYBRID_GI) != 0;
		u.append_id((composite || hybrid_gi) ? rb->get_depth_texture() : fallback);
		uniforms.push_back(u);

		u = RD::Uniform();
		u.binding = 30;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(composite ? rb->get_internal_texture() : fallback);
		uniforms.push_back(u);
	}

	// Binding 33: screen-space sky drawn before the trace. Primary-ray misses read
	// this instead of the octmap when RT_PARAM_SKY_SCREEN_ENABLED is set. Drawn after the trace, the trace
	// must not name it: the graph would order the sky's draw after the trace's read and hold the trace for it.
	{
		RD::Uniform u;
		u.binding = 33;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(rt_has_sky_texture(rb) && !p_state->sky_after_trace ? rt_get_sky_texture(rb) : RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		uniforms.push_back(u);
	}

	// Binding 56: the screen sky's weight per pixel, written by raygen when the sky is drawn after the trace. Otherwise
	// the shader never touches it and the output stands in.
	{
		RD::Uniform u;
		u.binding = 56;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		const bool weight = p_state->sky_after_trace && rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_WEIGHT);
		u.append_id(weight ? rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RT_SKY_WEIGHT) : rt_get_texture(rb));
		uniforms.push_back(u);
	}

	// Binding 39: the rasterizer's DFG LUT, for identical energy compensation and ambient specular.
	{
		RD::Uniform u;
		u.binding = 39;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(owner->dfg_lut.texture);
		uniforms.push_back(u);
	}

	// Binding 40: light projector sampler. Projector textures are bindless (set 1), not the decal atlas.
	{
		RD::Uniform u;
		u.binding = 40;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		u.append_id(owner->light_projectors_get_sampler(RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default()));
		uniforms.push_back(u);
	}

	// Binding 41: FAST noise for the froxel fog lookup, shared with the rasterizer.
	{
		RD::Uniform u;
		u.binding = 41;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(owner->volumetric_fog_noise_get_texture());
		uniforms.push_back(u);
	}

	if (p_rt_flags & SceneShaderRaytracing::RT_FLAG_TIMING_ENABLED) {
		if (!rb->has_texture(RB_SCOPE_RT_TIMING, RB_TEX_RT_TIMING)) {
			rb->create_texture(RB_SCOPE_RT_TIMING, RB_TEX_RT_TIMING, RD::DATA_FORMAT_R32_SFLOAT,
					RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT, RD::TEXTURE_SAMPLES_1);
		}
		RD::Uniform u;
		u.binding = 34;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.append_id(rb->get_texture(RB_SCOPE_RT_TIMING, RB_TEX_RT_TIMING));
		uniforms.push_back(u);
	} else if (rb->has_texture(RB_SCOPE_RT_TIMING, RB_TEX_RT_TIMING)) {
		rb->clear_context(RB_SCOPE_RT_TIMING);
	}

	// Bindings 57-59: the ray-traced GI tier's gather (RT_FLAG_HYBRID_GI): the raster normal-roughness buffer and the
	// raw sample images the renderer made for this frame (RB_SCOPE_RT_GI). Compiled in only with the flag.
	if (p_rt_flags & SceneShaderRaytracing::RT_FLAG_HYBRID_GI) {
		ERR_FAIL_COND_V(!rb_data->has_normal_roughness() || !rb->has_texture(RB_SCOPE_RT_GI, RB_TEX_RT_GI_RAW_RADIANCE), RID());
		RD::Uniform u;
		u.binding = 57;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(rb_data->get_normal_roughness());
		uniforms.push_back(u);

		u = RD::Uniform();
		u.binding = 58;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.append_id(rb->get_texture(RB_SCOPE_RT_GI, RB_TEX_RT_GI_RAW_RADIANCE));
		uniforms.push_back(u);

		u = RD::Uniform();
		u.binding = 59;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.append_id(rb->get_texture(RB_SCOPE_RT_GI, RB_TEX_RT_GI_RAW_DIRECTION));
		uniforms.push_back(u);
	}

	// Bindings 36-38: decal volumes, compiled in only with RT_FLAG_DECALS_ENABLED. Textures are bindless (set 1).
	if (p_rt_flags & SceneShaderRaytracing::RT_FLAG_DECALS_ENABLED) {
		ERR_FAIL_COND_V(p_state->decal_tlas.is_null() || p_state->decal_buffer.is_null(), RID());

		RD::Uniform u;
		u.binding = 36;
		u.uniform_type = RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE;
		u.append_id(p_state->decal_tlas);
		uniforms.push_back(u);

		u = RD::Uniform();
		u.binding = 37;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_state->decal_buffer);
		uniforms.push_back(u);

		u = RD::Uniform();
		u.binding = 38;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		u.append_id(owner->decals_get_sampler(RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default()));
		uniforms.push_back(u);
	}

	RID shader_rd = shader ? shader->get_pipeline_shader_rd(p_rt_flags) : RID();
	// rendering/pathtracing/path_core 2's shade kernels make their sets from the same uniforms.
	if (p_state->path_wf_capacity > 0) {
		p_state->scene_uniforms = uniforms;
	} else {
		p_state->scene_uniforms.clear();
	}

	RID result;
	if (shader_rd.is_valid()) {
		// Release the previous frame's scene uniform set now (before allocating
		// this frame's). Disposal is deferred by RenderingDevice until the frame
		// that used it has finished on the GPU, so this is safe and prevents the
		// uniform_set_owner pool from leaking one RID per accumulated frame.
		//
		// The set references render-buffer resources, so RenderingDevice may have
		// already auto-freed it via its dependency cascade (e.g. a texture/buffer
		// it referenced was recreated). RID::is_valid() only checks for non-null,
		// so we must query uniform_set_is_valid() to avoid a double free.
		if (p_state->scene_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(p_state->scene_uniform_set)) {
			RD::get_singleton()->free_rid(p_state->scene_uniform_set);
		}
		p_state->scene_uniform_set = RID();

		result = RD::get_singleton()->uniform_set_create(
				uniforms,
				shader_rd,
				RenderForwardClustered::SCENE_UNIFORM_SET,
				/*p_linear_pool=*/true);
		p_state->scene_uniform_set = result;
		if (result.is_valid()) {
			RD::get_singleton()->set_resource_name(result, "RT Scene Uniform Set");
		}

		// === SET 1: Bindless textures ===
		if (bindless_block && bindless_block->is_initialized()) {
			bindless_block->finalize(shader_rd, 1);
			bindless_uniform_set = bindless_block->get_uniform_set();
		}
	}

	_update_emissive_pool(p_state);
	return result;
}

// ---------------------------------------------------------------------------
// Trace-time buffer dependencies
// ---------------------------------------------------------------------------

void RenderRaytracing::_flag_not_ready(RSE::RenderingNotReadyReason p_reason) {
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (not_ready_frame != frame) {
		not_ready_frame = frame;
		frame_not_ready_reasons = 0;
	}
	frame_not_ready_reasons.set_flag(p_reason);
}

BitField<RSE::RenderingNotReadyReason> RenderRaytracing::get_not_ready_reasons() const {
	BitField<RSE::RenderingNotReadyReason> reasons = not_ready_frame == RSG::rasterizer->get_frame_number() ? frame_not_ready_reasons : BitField<RSE::RenderingNotReadyReason>(0);
	if (SceneShaderRaytracing::get_singleton()->is_compiling()) {
		reasons.set_flag(RSE::RENDERING_NOT_READY_RT_SHADER_COMPILATION);
	}
	if (SceneShaderRaytracing::get_singleton()->is_precompiling()) {
		reasons.set_flag(RSE::RENDERING_NOT_READY_PIPELINE_PRECOMPILE);
	}
	return reasons;
}

// ---------------------------------------------------------------------------
// Output copy
// ---------------------------------------------------------------------------

void RenderRaytracing::copy_output_texture(const RenderDataRD *p_render_data) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_COND(rb.is_null());

	if (!rt_has_texture(rb.ptr())) {
		return;
	}

	// Copy raytracing output to main color buffer
	for (uint32_t v = 0; v < rb->get_view_count(); v++) {
		RID src = rt_get_texture(rb.ptr());
		RID dst = rb->get_internal_texture(v);
		owner->copy_effects->copy_to_rect(src, dst, Rect2i(Point2i(), rb->get_render_size()), false, false, false, false, false, true);
	}
}
