/**************************************************************************/
/*  mesh_storage_levels.cpp                                               */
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

// Heavy meshes in a fixed budget on the Mobile renderer (docs/ideas/mobile-mesh-streaming.md): a surface keeps its far
// detail levels in graphics memory, and its near ones wait in a file until a view draws them.

#include "cluster_pack.h"
#include "mesh_storage.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/os/os.h"
#include "servers/rendering/rendering_server.h"

using namespace RendererRD;

// Surfaces that take less in all are drawn whole: their levels would save less than they cost to look after.
static constexpr uint64_t LEVELS_MIN_BYTES = 1024 * 1024;
// What stays for good: the finest camera level within this share of the surface, or within the least size.
static constexpr uint64_t LEVELS_BASE_SHARE = 64;
static constexpr uint64_t LEVELS_BASE_MIN_BYTES = 256 * 1024;
// Two reads at a time keep the disk busy; each holds its levels in system memory until they are uploaded.
static constexpr uint32_t LEVELS_MAX_LOADS = 2;
// A frame's upload: past it, the copy into the staging buffer is what the frame waits for.
static constexpr uint64_t LEVELS_UPLOAD_BYTES = 8 * 1024 * 1024;

static uint32_t _vertex_padding(uint64_t p_format) {
	// mesh_add_surface()'s: normals without tangents are read four components wide.
	return !(p_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && (p_format & RSE::ARRAY_FORMAT_NORMAL) && !(p_format & RSE::ARRAY_FORMAT_TANGENT) ? sizeof(uint16_t) * 2 : 0;
}

static RD::IndexBufferFormat _index_format(uint32_t p_vertex_count) {
	return p_vertex_count <= 65536 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32;
}

static RID _padded_vertex_buffer(const Vector<uint8_t> &p_vertex_data, uint32_t p_padding) {
	if (p_padding == 0) {
		return RD::get_singleton()->vertex_buffer_create(p_vertex_data.size(), p_vertex_data);
	}
	Vector<uint8_t> padded = p_vertex_data;
	padded.resize_initialized(p_vertex_data.size() + p_padding);
	return RD::get_singleton()->vertex_buffer_create(padded.size(), padded);
}

void MeshStorage::set_mesh_levels_enabled(bool p_enabled) {
	mesh_levels_enabled = p_enabled;
	if (!mesh_levels_enabled) {
		return;
	}
	mesh_level_dir = GLOBAL_GET("rendering/streaming/mesh_level_cache");
	if (mesh_level_dir.is_empty()) {
#ifdef APPLE_EMBEDDED_ENABLED
		// user:// is Documents there, which goes into the phone's backups. This can be made again.
		mesh_level_dir = OS::get_singleton()->get_cache_path().path_join("mesh_levels");
#else
		mesh_level_dir = "user://mesh_levels";
#endif
	}
	// Files of meshes the project no longer has stay behind: those not used for longest go once the folder is over its
	// limit. One that is still wanted is written again.
	Ref<DirAccess> dir = DirAccess::open(mesh_level_dir);
	if (dir.is_null()) {
		return;
	}
	struct Aged {
		uint64_t time = 0;
		uint64_t size = 0;
		String name;
		bool operator<(const Aged &p_other) const { return time == p_other.time ? name < p_other.name : time < p_other.time; }
	};
	LocalVector<Aged> files;
	uint64_t total = 0;
	for (const String &name : dir->get_files()) {
		const String extension = name.get_extension();
		if (extension == "tmp") {
			dir->remove(name); // A launch that ended while it wrote.
			continue;
		}
		if (extension != "beml" && extension != "bemp") {
			continue;
		}
		Aged file;
		file.name = name;
		const String path = mesh_level_dir.path_join(name);
		file.time = FileAccess::get_modified_time(path);
		file.size = MAX(FileAccess::get_size(path), int64_t(0));
		total += file.size;
		files.push_back(file);
	}
	const uint64_t limit = uint64_t(MAX(int64_t(GLOBAL_GET("rendering/streaming/mesh_level_cache_limit_mb")), int64_t(0))) * 1024 * 1024;
	if (total <= limit) {
		return;
	}
	files.sort();
	for (const Aged &file : files) {
		if (total <= limit) {
			break;
		}
		if (dir->remove(file.name) == OK) {
			total -= file.size;
		}
	}
}

/* A SURFACE'S FIRST LEVELS */

MeshStorage::SurfaceLevels *MeshStorage::_levels_start(const Mesh *p_mesh, RID p_mesh_rid, Mesh::Surface *p_surface, const RenderingServerTypes::SurfaceData &p_data) {
	if (!mesh_levels_enabled || p_mesh->blend_shape_count > 0 || p_mesh->rt_bone_parts || !p_mesh->instances.is_empty() || !MeshLevels::can_cut(p_data)) {
		return nullptr;
	}
	uint64_t bytes = uint64_t(p_data.vertex_data.size()) + p_data.attribute_data.size() + p_data.index_data.size();
	for (const RenderingServerTypes::SurfaceData::LOD &lod : p_data.lods) {
		bytes += lod.index_data.size();
	}
	if (bytes < LEVELS_MIN_BYTES) {
		return nullptr;
	}
	MeshLevels cut;
	if (!cut.cut(p_data, MAX(bytes / LEVELS_BASE_SHARE, LEVELS_BASE_MIN_BYTES)) || cut.base == 0 || cut.level_bytes(cut.base) > bytes / 2) {
		return nullptr;
	}

	SurfaceLevels *levels = memnew(SurfaceLevels);
	levels->mesh = p_mesh_rid;
	levels->resident = cut.base;
	levels->vertices = cut.level_vertices[cut.base];
	levels->vertex_padding = _vertex_padding(p_data.format);

	RD *rd = RD::get_singleton();
	Mesh::Surface *s = p_surface;
	s->vertex_buffer = _padded_vertex_buffer(cut.vertex_data, levels->vertex_padding);
	s->vertex_buffer_size = cut.vertex_data.size() + levels->vertex_padding;
	if (!cut.attribute_data.is_empty()) {
		s->attribute_buffer = rd->vertex_buffer_create(cut.attribute_data.size(), cut.attribute_data);
		s->attribute_buffer_size = cut.attribute_data.size();
	}
	s->index_count = p_data.index_count;
	s->lod_count = p_data.lods.size();
	s->lods = memnew_arr(Mesh::Surface::LOD, s->lod_count);
	const RD::IndexBufferFormat format = _index_format(p_data.vertex_count);
	for (uint32_t i = 0; i < s->lod_count; i++) {
		Mesh::Surface::LOD &lod = s->lods[i];
		lod.edge_length = p_data.lods[i].edge_length;
		lod.index_count = cut.level_indices[i + 1];
		lod.matches_base = p_data.lods[i].index_data == p_data.index_data;
		lod.draws_nothing = p_data.primitive == RSE::PRIMITIVE_TRIANGLES && _lod_draws_nothing(p_data.lods[i].index_data, format == RD::INDEX_BUFFER_FORMAT_UINT16);
		if (i + 1 >= cut.base) {
			lod.index_buffer = rd->index_buffer_create(lod.index_count, format, cut.index_data[i + 1]);
			lod.index_buffer_size = cut.index_data[i + 1].size();
			lod.index_array = rd->index_array_create(lod.index_buffer, 0, lod.index_count);
		}
	}

	levels->source = p_data;
	if (!RS::get_singleton()->is_on_render_thread()) {
		// On a loading thread, here and now: the arrays leave system memory with this surface, not once a worker comes to
		// them behind every other mesh of the scene.
		LevelPrepare prepare;
		prepare.source = p_data;
		prepare.dir = mesh_level_dir;
		_levels_prepare(&prepare);
		if (prepare.error == OK) {
			levels->file = prepare.file;
			levels->source = RenderingServerTypes::SurfaceData();
		} else {
			levels->failed = true;
		}
	}
	return levels;
}

void MeshStorage::_levels_prepare(void *p_prepare) {
	LevelPrepare *prepare = static_cast<LevelPrepare *>(p_prepare);
	const String path = MeshLevelFile::get_name(prepare->source, prepare->dir);
	prepare->error = prepare->file.open(path); // Written by an earlier launch, or for another mesh with the same arrays.
	if (prepare->error == OK) {
		MeshLevelFile::mark_used(path);
	} else {
		MeshLevels levels;
		prepare->error = levels.cut(prepare->source, UINT64_MAX) ? MeshLevelFile::save(path, levels) : ERR_INVALID_DATA;
		if (prepare->error == OK) {
			prepare->error = prepare->file.open(path);
		}
	}
	prepare->source = RenderingServerTypes::SurfaceData();
}

void MeshStorage::_levels_register(Mesh::Surface *p_surface) {
	SurfaceLevels *levels = p_surface->levels;
	levels->id = mesh_level_next++;
	level_surfaces.insert(levels->id, p_surface);
	Mesh *mesh = mesh_owner.get_or_null(levels->mesh);
	ERR_FAIL_NULL(mesh);
	if (levels->failed || !levels->file.get_path().is_empty()) {
		_levels_ready(mesh, p_surface, levels->file);
		return;
	}
	LevelPrepare *prepare = memnew(LevelPrepare);
	prepare->id = levels->id;
	prepare->source = levels->source;
	prepare->dir = mesh_level_dir;
	prepare->bytes = prepare->source.vertex_data.size() + prepare->source.attribute_data.size() + prepare->source.index_data.size();
	for (const RenderingServerTypes::SurfaceData::LOD &lod : prepare->source.lods) {
		prepare->bytes += lod.index_data.size();
	}
	level_prepares.push_back(prepare);
	_levels_collect_prepares(false);
}

void MeshStorage::_levels_submit_prepares() {
	// A few at a time, but not behind the cluster builds: until a surface's file is there, its arrays stay in memory.
	// More of them while much waits, as Unreal's memory-bound queues do the other way round: here each task that ends
	// gives memory back.
	uint64_t waiting = 0;
	for (const LevelPrepare *prepare : level_prepares) {
		waiting += prepare->bytes;
	}
	const uint32_t threads = WorkerThreadPool::get_singleton()->get_thread_count();
	const uint32_t running_max = CLAMP(uint32_t(waiting / LEVELS_WAITING_BYTES) + 1, MAX(1u, threads / 4), MAX(1u, threads / 2));
	uint32_t running = 0;
	for (LevelPrepare *prepare : level_prepares) { // Oldest first.
		if (running == running_max) {
			return;
		}
		if (prepare->task == WorkerThreadPool::INVALID_TASK_ID) {
			if (!level_surfaces.has(prepare->id)) {
				continue; // It went: update_mesh_levels() lets go of its arrays.
			}
			prepare->task = WorkerThreadPool::get_singleton()->add_native_task(&MeshStorage::_levels_prepare, prepare, true, "Mesh levels");
		}
		running++;
	}
}

template <typename S>
static uint32_t _surface_index(S *const *p_surfaces, uint32_t p_count, const S *p_surface) {
	for (uint32_t i = 0; i < p_count; i++) {
		if (p_surfaces[i] == p_surface) {
			return i;
		}
	}
	return p_count;
}

void MeshStorage::_levels_ready(Mesh *p_mesh, Mesh::Surface *p_surface, const MeshLevelFile &p_file) {
	SurfaceLevels *levels = p_surface->levels;
	const MeshLevels &cut = p_file.get_levels();
	if (levels->failed || cut.level_vertices.size() != p_surface->lod_count + 1 || cut.level_vertices[levels->resident] != levels->vertices) {
		WARN_PRINT_ONCE(vformat("Can't write mesh levels to '%s': meshes stay in graphics memory whole.", mesh_level_dir));
		levels->failed = true;
		if (_levels_keep_whole(p_mesh, _surface_index(p_mesh->surfaces, p_mesh->surface_count, p_surface))) {
			p_mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH_VERTICES); // Kept shadows were drawn from a coarser level.
		}
		return;
	}
	levels->file = p_file;
	levels->ready = true;
	levels->source = RenderingServerTypes::SurfaceData();
	LocalVector<MeshLevelResidency::Level> sizes;
	for (uint32_t l = 0; l <= p_surface->lod_count; l++) {
		MeshLevelResidency::Level size;
		const float edge = l == 0 ? 0.0f : p_surface->lods[l - 1].edge_length;
		size.bytes = cut.level_bytes(l);
		size.error = Math::abs(edge);
		size.stop = edge >= 0.0f;
		sizes.push_back(size);
	}
	levels->residency = level_residency.add(sizes, levels->resident);
	level_residency_ids.insert(levels->residency, levels->id);
	_levels_start_clusters(p_mesh, p_surface);
}

/* THE WHOLE SURFACE */

bool MeshStorage::_levels_source(const Mesh::Surface *p_surface, RenderingServerTypes::SurfaceData &r_data) const {
	const Mesh::Surface *s = p_surface;
	SurfaceLevels *levels = s->levels;
	if (!levels->source.vertex_data.is_empty()) {
		r_data = levels->source;
		r_data.material = RID();
	} else {
		// A stall that is hard to find from outside: once a mesh is loaded its arrays are read for a collision shape or two.
		if (++levels->reads == 3) {
			WARN_PRINT(vformat("The arrays of a mesh with %d vertices are read again and again, from a file each time. Keep them, or make the mesh with Mesh.ARRAY_FLAG_USE_DYNAMIC_UPDATE.", s->vertex_count));
		}
		MeshLevels cut;
		const Error err = levels->file.read_all(cut);
		ERR_FAIL_COND_V_MSG(err != OK, false, vformat("Can't read the mesh levels in '%s' (%s).", levels->file.get_path(), error_names[err]));
		cut.restore(r_data);
	}
	r_data.format = s->format;
	r_data.primitive = s->primitive;
	r_data.vertex_count = s->vertex_count;
	r_data.index_count = s->index_count;
	r_data.aabb = s->aabb;
	r_data.uv_scale = s->uv_scale;
	r_data.bone_aabbs = s->bone_aabbs;
	r_data.mesh_to_skeleton_xform = s->mesh_to_skeleton_xform;
	for (uint32_t i = 0; i < s->lod_count; i++) {
		r_data.lods.write[i].edge_length = s->lods[i].edge_length;
	}
	return true;
}

// For a surface whose file is gone: what is there stays, and nothing more is asked for or let go.
void MeshStorage::_levels_freeze(Mesh::Surface *p_surface) {
	SurfaceLevels *levels = p_surface->levels;
	level_surfaces.erase(levels->id); // Jobs under way drop what they made.
	if (levels->residency != SurfaceLevels::NONE) {
		level_residency.remove(levels->residency);
		level_residency_ids.erase(levels->residency);
		levels->residency = SurfaceLevels::NONE;
	}
	levels->ready = false;
	levels->loading = false;
	levels->failed = true;
	levels->frozen = true;
}

bool MeshStorage::_levels_keep_whole(Mesh *p_mesh, uint32_t p_surface) {
	ERR_FAIL_UNSIGNED_INDEX_V(p_surface, p_mesh->surface_count, false);
	Mesh::Surface *s = p_mesh->surfaces[p_surface];
	if (s->levels->frozen) {
		return false;
	}
	RenderingServerTypes::SurfaceData data;
	if (!_levels_source(s, data)) {
		_levels_freeze(s);
		return false;
	}
	RD *rd = RD::get_singleton();
	_levels_detach_packs(s);
	const RID mesh_rid = s->levels->mesh;
	const uint32_t padding = s->levels->vertex_padding;
	RID attribute_buffer;
	if (!data.attribute_data.is_empty()) {
		attribute_buffer = rd->vertex_buffer_create(data.attribute_data.size(), data.attribute_data);
	}
	_levels_resize(s, 0, _padded_vertex_buffer(data.vertex_data, padding), attribute_buffer);
	_levels_free(s);
	const RD::IndexBufferFormat format = _index_format(s->vertex_count);
	for (uint32_t l = 0; l <= s->lod_count; l++) {
		RID &buffer = l == 0 ? s->index_buffer : s->lods[l - 1].index_buffer;
		if (buffer.is_valid()) {
			rd->free_rid(buffer);
		}
		const Vector<uint8_t> &indices = l == 0 ? data.index_data : data.lods[l - 1].index_data;
		const uint32_t count = l == 0 ? s->index_count : s->lods[l - 1].index_count;
		buffer = rd->index_buffer_create(count, format, indices);
		(l == 0 ? s->index_array : s->lods[l - 1].index_array) = rd->index_array_create(buffer, 0, count);
		(l == 0 ? s->index_buffer_size : s->lods[l - 1].index_buffer_size) = indices.size();
	}
	_mesh_name_buffers(p_mesh, p_surface);
	static const bool clusters = GLOBAL_GET("rendering/gpu_driven/cluster_culling");
	static const int cluster_min = GLOBAL_GET("rendering/gpu_driven/cluster_culling_min_triangles");
	if (clusters && !p_mesh->clusters_off && s->index_count / 3 >= uint32_t(MAX(cluster_min, 1))) {
		_surface_start_cluster_build(p_mesh, s, mesh_rid, p_surface, data, false);
	}
	return true;
}

void MeshStorage::mesh_surface_keep_whole(RID p_mesh, uint32_t p_surface) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX(p_surface, mesh->surface_count);
	_levels_leave(mesh, p_surface);
}

void MeshStorage::mesh_keep_whole(RID p_mesh) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	for (uint32_t i = 0; mesh && i < mesh->surface_count; i++) {
		_levels_leave(mesh, i);
	}
}

/* CLUSTERS */

String MeshStorage::_levels_pack_name(const Mesh *p_mesh, const Mesh::Surface *p_surface) const {
	static const bool clusters = GLOBAL_GET("rendering/gpu_driven/cluster_culling");
	static const bool cluster_lod = GLOBAL_GET("rendering/gpu_driven/cluster_lod");
	static const int cluster_min = GLOBAL_GET("rendering/gpu_driven/cluster_culling_min_triangles");
	if (!cluster_builds_enabled || !cluster_builds_draw_only || !clusters || p_mesh->clusters_off || p_surface->index_count / 3 < uint32_t(MAX(cluster_min, 1))) {
		return String();
	}
	const char *kind = cluster_lod && !p_mesh->cluster_lod_off ? "lod" : "levels";
	return p_surface->levels->file.get_path().get_basename() + vformat("-%s-%d-%d-%d.bemp", kind, CLUSTER_DAG_VERSION, ClusterPack::VERSION, cluster_min);
}

void MeshStorage::_levels_start_clusters(Mesh *p_mesh, Mesh::Surface *p_surface) {
	if (!p_surface->levels->ready) {
		return; // _levels_ready() starts them.
	}
	const String name = _levels_pack_name(p_mesh, p_surface);
	if (name.is_empty()) {
		return;
	}
	if (p_surface->levels->packs.open(name) == OK) {
		MeshLevelFile::mark_used(name);
		_levels_attach_packs(p_surface);
		return;
	}
	// The arrays come from the levels' file when a worker gets to the build: a queue of them holds none.
	RenderingServerTypes::SurfaceData data;
	data.format = p_surface->format;
	data.primitive = p_surface->primitive;
	data.vertex_count = p_surface->vertex_count;
	data.index_count = p_surface->index_count;
	data.aabb = p_surface->aabb;
	data.uv_scale = p_surface->uv_scale;
	data.lods.resize(p_surface->lod_count);
	for (uint32_t i = 0; i < p_surface->lod_count; i++) {
		data.lods.write[i].edge_length = p_surface->lods[i].edge_length;
	}
	_surface_start_cluster_build(p_mesh, p_surface, p_surface->levels->mesh, _surface_index(p_mesh->surfaces, p_mesh->surface_count, p_surface), data, false, false, name);
}

void MeshStorage::_levels_clusters_built(Mesh::Surface *p_surface, const ClusterBuild *p_build) {
	p_surface->cluster_build = 0;
	if (!p_surface->levels->ready) {
		return; // Its file went meanwhile (_levels_freeze()).
	}
	if (p_build->pack_error != OK) {
		WARN_PRINT_ONCE(vformat("Can't write mesh clusters to '%s' (%s): heavy meshes draw without them.", mesh_level_dir, error_names[p_build->pack_error]));
		return;
	}
	if (p_build->levels.is_empty() || p_surface->levels->packs.open(p_build->pack_file) != OK) {
		return;
	}
	_levels_attach_packs(p_surface);
}

void MeshStorage::_levels_attach_packs(Mesh::Surface *p_surface) {
	const LocalVector<MeshLevelPackFile::Pack> &packs = p_surface->levels->packs.get_packs();
	const uint32_t count = MIN(packs.size(), p_surface->levels->packs.is_hierarchy() ? 1u : p_surface->lod_count + 1);
	if (count == 0) {
		return;
	}
	p_surface->cluster_levels = memnew_arr(Mesh::Surface::ClusterLevel, count);
	p_surface->cluster_level_count = count;
	p_surface->cluster_dag = p_surface->levels->packs.is_hierarchy();
	p_surface->cluster_index_16 = p_surface->vertex_count <= 65536;
	for (uint32_t l = 0; l < count; l++) {
		p_surface->cluster_levels[l].count = packs[l].count; // Its pack comes with the level (update_mesh_levels()).
	}
	p_surface->levels->packs_generation++;
	_levels_update_bytes(p_surface);
}

void MeshStorage::_levels_detach_packs(Mesh::Surface *p_surface) {
	_surface_free_clusters(*p_surface, true);
	p_surface->levels->packs_generation++;
	if (p_surface->levels->ready) {
		_levels_update_bytes(p_surface);
	}
}

void MeshStorage::_levels_update_bytes(Mesh::Surface *p_surface) {
	const LocalVector<MeshLevelPackFile::Pack> &packs = p_surface->levels->packs.get_packs();
	uint64_t clusters = 0;
	for (uint32_t l = p_surface->lod_count + 1; l-- > 0;) {
		if (l < p_surface->cluster_level_count) {
			clusters += packs[l].bytes;
		}
		level_residency.set_bytes(p_surface->levels->residency, l, p_surface->levels->file.get_levels().level_bytes(l) + clusters);
	}
}

/* LOADS */

void MeshStorage::_levels_read(void *p_load) {
	LevelLoad *load = static_cast<LevelLoad *>(p_load);
	load->tails.resize(load->from - load->to);
	for (uint32_t i = 0; load->error == OK && i < load->tails.size(); i++) {
		load->error = load->file.read_tail(load->to + i, load->tails[i]);
	}
	load->pack_bytes.resize(load->pack_levels.size());
	for (uint32_t i = 0; load->error == OK && load->pack_error == OK && i < load->pack_levels.size(); i++) {
		load->pack_error = load->packs.read(load->pack_levels[i], load->pack_bytes[i]);
	}
	if (load->pack_error != OK) {
		load->pack_levels.clear();
		load->pack_bytes.clear();
	}
	// Not left for the next launch to trip over: it writes them again.
	if (load->error == ERR_FILE_CORRUPT) {
		DirAccess::remove_absolute(load->file.get_path());
	}
	if (load->pack_error == ERR_FILE_CORRUPT) {
		DirAccess::remove_absolute(load->packs.get_path());
	}
}

void MeshStorage::_levels_start_load(Mesh::Surface *p_surface, uint32_t p_level) {
	SurfaceLevels *levels = p_surface->levels;
	LevelLoad *load = memnew(LevelLoad);
	load->id = levels->id;
	load->file = levels->file;
	load->packs = levels->packs;
	load->packs_generation = levels->packs_generation;
	load->from = levels->resident;
	load->to = p_level;
	for (uint32_t l = p_level; l < p_surface->cluster_level_count; l++) {
		if (p_surface->cluster_levels[l].pack.is_null()) {
			load->pack_levels.push_back(l);
		}
	}
	if (load->from == load->to) {
		levels->loading = true;
	}
	if (Engine::get_singleton()->is_frame_rate_fixed()) {
		_levels_read(load);
	} else {
		// Not behind the cluster builds, which may hold every low priority thread for minutes.
		load->task = WorkerThreadPool::get_singleton()->add_native_task(&MeshStorage::_levels_read, load, true, "Mesh level load");
	}
	level_loads.push_back(load);
}

uint64_t MeshStorage::_levels_upload(LevelLoad *p_load, uint64_t p_max_bytes) {
	RD *rd = RD::get_singleton();
	uint64_t done = 0;
	while (done < p_max_bytes && !p_load->pieces.is_empty()) {
		LevelLoad::Piece &piece = p_load->pieces[p_load->pieces.size() - 1];
		const uint64_t bytes = MIN(uint64_t(piece.bytes.size()) - p_load->piece_done, p_max_bytes - done);
		rd->buffer_update(piece.buffer, piece.offset + p_load->piece_done, bytes, piece.bytes.ptr() + p_load->piece_done);
		done += bytes;
		p_load->piece_done += bytes;
		if (p_load->piece_done == uint64_t(piece.bytes.size())) {
			p_load->pieces.resize(p_load->pieces.size() - 1); // Its bytes leave system memory.
			p_load->piece_done = 0;
		}
	}
	return done;
}

// The buffers the read levels go to, and what goes where.
void MeshStorage::_levels_begin_upload(LevelLoad *p_load, uint32_t p_vertex_padding) {
	RD *rd = RD::get_singleton();
	const MeshLevels &cut = p_load->file.get_levels();
	p_load->reading = false;
	const auto add = [&](RID p_buffer, uint64_t p_offset, const Vector<uint8_t> &p_bytes) {
		if (p_bytes.is_empty()) {
			return;
		}
		LevelLoad::Piece piece;
		piece.buffer = p_buffer;
		piece.offset = p_offset;
		piece.bytes = p_bytes;
		p_load->pieces.push_back(piece);
	};
	if (p_load->to < p_load->from) {
		const uint64_t vertices = cut.level_vertices[p_load->to];
		const uint64_t normals = vertices * cut.position_stride;
		const uint64_t vertex_bytes = normals + vertices * cut.normal_stride;
		p_load->vertex_buffer = rd->vertex_buffer_create(vertex_bytes + p_vertex_padding);
		if (p_vertex_padding) {
			Vector<uint8_t> zeros;
			zeros.resize_initialized(p_vertex_padding);
			add(p_load->vertex_buffer, vertex_bytes, zeros);
		}
		if (cut.attribute_stride) {
			p_load->attribute_buffer = rd->vertex_buffer_create(vertices * cut.attribute_stride);
		}
		const RD::IndexBufferFormat format = _index_format(cut.vertex_count);
		for (uint32_t i = 0; i < p_load->tails.size(); i++) {
			const uint32_t l = p_load->to + i;
			const uint64_t first = cut.level_vertices[l + 1];
			add(p_load->vertex_buffer, first * cut.position_stride, p_load->tails[i].positions);
			add(p_load->vertex_buffer, normals + first * cut.normal_stride, p_load->tails[i].normals);
			add(p_load->attribute_buffer, first * cut.attribute_stride, p_load->tails[i].attributes);
			const RID index_buffer = rd->index_buffer_create(cut.level_indices[l], format);
			p_load->index_buffers.push_back(index_buffer);
			add(index_buffer, 0, p_load->tails[i].indices);
		}
	}
	for (const Vector<uint8_t> &pack : p_load->pack_bytes) {
		const RID buffer = rd->storage_buffer_create(pack.size());
		rd->set_resource_name(buffer, "Mesh cluster pack");
		p_load->pack_buffers.push_back(buffer);
		add(buffer, 0, pack);
	}
	p_load->tails.clear();
	p_load->pack_bytes.clear();
}

void MeshStorage::_levels_free_load(LevelLoad *p_load) {
	RD *rd = RD::get_singleton();
	if (p_load->vertex_buffer.is_valid()) {
		rd->free_rid(p_load->vertex_buffer);
	}
	if (p_load->attribute_buffer.is_valid()) {
		rd->free_rid(p_load->attribute_buffer);
	}
	for (const RID &buffer : p_load->index_buffers) {
		rd->free_rid(buffer);
	}
	for (const RID &buffer : p_load->pack_buffers) {
		if (buffer.is_valid()) {
			rd->free_rid(buffer);
		}
	}
	memdelete(p_load);
}

// Puts other vertex buffers in place, for a surface resident down to p_level. What was made with the old ones goes with
// them; RD frees them once no frame in flight reads them.
void MeshStorage::_levels_resize(Mesh::Surface *p_surface, uint32_t p_level, RID p_vertex_buffer, RID p_attribute_buffer) {
	RD *rd = RD::get_singleton();
	p_surface->version_lock.lock();
	if (p_surface->versions) {
		memfree(p_surface->versions);
		p_surface->versions = nullptr;
	}
	p_surface->version_count = 0;
	p_surface->version_lock.unlock();
	rd->free_rid(p_surface->vertex_buffer);
	if (p_surface->attribute_buffer.is_valid()) {
		rd->free_rid(p_surface->attribute_buffer);
	}
	p_surface->vertex_buffer = p_vertex_buffer;
	p_surface->attribute_buffer = p_attribute_buffer;
	SurfaceLevels *levels = p_surface->levels;
	// Every vertex, for one that leaves its levels before their file is there (_levels_keep_whole()).
	const uint32_t vertices = p_level == 0 ? p_surface->vertex_count : levels->file.get_levels().level_vertices[p_level];
	const uint32_t vertex_bytes = (p_surface->vertex_buffer_size - levels->vertex_padding) / levels->vertices;
	const uint32_t attribute_bytes = p_surface->attribute_buffer_size / levels->vertices;
	p_surface->vertex_buffer_size = vertices * vertex_bytes + levels->vertex_padding;
	p_surface->attribute_buffer_size = vertices * attribute_bytes;
	levels->vertices = vertices;
	levels->resident = p_level;
	p_surface->buffer_generation++;
}

// The front of the surface's vertices, from its buffers to others.
static void _copy_vertices(const MeshLevels &p_cut, RID p_vertex, RID p_attribute, uint32_t p_vertices, RID p_to_vertex, RID p_to_attribute, uint32_t p_to_vertices, uint32_t p_count) {
	RD *rd = RD::get_singleton();
	rd->buffer_copy(p_vertex, p_to_vertex, 0, 0, p_count * p_cut.position_stride);
	if (p_cut.normal_stride) {
		rd->buffer_copy(p_vertex, p_to_vertex, p_vertices * p_cut.position_stride, p_to_vertices * p_cut.position_stride, p_count * p_cut.normal_stride);
	}
	if (p_cut.attribute_stride) {
		rd->buffer_copy(p_attribute, p_to_attribute, 0, 0, p_count * p_cut.attribute_stride);
	}
}

void MeshStorage::_levels_finish_load(LevelLoad *p_load) {
	Mesh::Surface **found = level_surfaces.getptr(p_load->id);
	if (!found) {
		return; // It went, or was made whole, meanwhile.
	}
	RD *rd = RD::get_singleton();
	Mesh::Surface *s = *found;
	Mesh *mesh = mesh_owner.get_or_null(s->levels->mesh);
	ERR_FAIL_NULL(mesh);
	if (p_load->to < p_load->from) {
		DEV_ASSERT(s->levels->resident == p_load->from);
		const MeshLevels &cut = p_load->file.get_levels();
		_copy_vertices(cut, s->vertex_buffer, s->attribute_buffer, s->levels->vertices, p_load->vertex_buffer, p_load->attribute_buffer, cut.level_vertices[p_load->to], s->levels->vertices);
		_levels_resize(s, p_load->to, p_load->vertex_buffer, p_load->attribute_buffer);
		p_load->vertex_buffer = RID();
		p_load->attribute_buffer = RID();
		for (uint32_t i = 0; i < p_load->index_buffers.size(); i++) {
			const uint32_t l = p_load->to + i;
			const RID buffer = p_load->index_buffers[i];
			const RID array = rd->index_array_create(buffer, 0, cut.level_indices[l]);
			const uint32_t bytes = cut.level_indices[l] * cut.index_stride;
			if (l == 0) {
				s->index_buffer = buffer;
				s->index_array = array;
				s->index_buffer_size = bytes;
			} else {
				s->lods[l - 1].index_buffer = buffer;
				s->lods[l - 1].index_array = array;
				s->lods[l - 1].index_buffer_size = bytes;
			}
		}
		p_load->index_buffers.clear();
		level_residency.landed(s->levels->residency);
		level_stats.loads++;
		_mesh_name_buffers(mesh, _surface_index(mesh->surfaces, mesh->surface_count, s));
		mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH_VERTICES); // Kept shadows were drawn from a coarser level.
	} else {
		s->levels->loading = false;
	}
	if (p_load->packs_generation == s->levels->packs_generation) {
		for (uint32_t i = 0; i < p_load->pack_levels.size(); i++) {
			const uint32_t l = p_load->pack_levels[i];
			if (l >= s->levels->resident && s->cluster_levels[l].pack.is_null()) {
				s->cluster_levels[l].pack = p_load->pack_buffers[i];
				p_load->pack_buffers[i] = RID();
			}
		}
	}
}

void MeshStorage::_levels_drop(Mesh::Surface *p_surface, uint32_t p_level) {
	RD *rd = RD::get_singleton();
	Mesh *mesh = mesh_owner.get_or_null(p_surface->levels->mesh);
	ERR_FAIL_NULL(mesh);
	const MeshLevels &cut = p_surface->levels->file.get_levels();
	const uint32_t vertices = cut.level_vertices[p_level];
	const RID vertex_buffer = rd->vertex_buffer_create(uint64_t(vertices) * (cut.position_stride + cut.normal_stride) + p_surface->levels->vertex_padding);
	if (p_surface->levels->vertex_padding) {
		rd->buffer_clear(vertex_buffer, uint64_t(vertices) * (cut.position_stride + cut.normal_stride), p_surface->levels->vertex_padding);
	}
	RID attribute_buffer;
	if (cut.attribute_stride) {
		attribute_buffer = rd->vertex_buffer_create(uint64_t(vertices) * cut.attribute_stride);
	}
	_copy_vertices(cut, p_surface->vertex_buffer, p_surface->attribute_buffer, p_surface->levels->vertices, vertex_buffer, attribute_buffer, vertices, vertices);
	for (uint32_t l = p_surface->levels->resident; l < p_level; l++) {
		RID &buffer = l == 0 ? p_surface->index_buffer : p_surface->lods[l - 1].index_buffer;
		rd->free_rid(buffer); // Its index array goes with it.
		buffer = RID();
		(l == 0 ? p_surface->index_array : p_surface->lods[l - 1].index_array) = RID();
		(l == 0 ? p_surface->index_buffer_size : p_surface->lods[l - 1].index_buffer_size) = 0;
		if (l < p_surface->cluster_level_count && p_surface->cluster_levels[l].pack.is_valid()) {
			rd->free_rid(p_surface->cluster_levels[l].pack);
			p_surface->cluster_levels[l].pack = RID();
		}
	}
	_levels_resize(p_surface, p_level, vertex_buffer, attribute_buffer);
	level_stats.drops++;
	_mesh_name_buffers(mesh, _surface_index(mesh->surfaces, mesh->surface_count, p_surface));
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH_VERTICES);
}

void MeshStorage::_levels_free(Mesh::Surface *p_surface) {
	SurfaceLevels *levels = p_surface->levels;
	if (!levels) {
		return;
	}
	// Jobs under way find no surface by the id, and drop what they made.
	level_surfaces.erase(levels->id);
	if (levels->residency != SurfaceLevels::NONE) {
		level_residency.remove(levels->residency);
		level_residency_ids.erase(levels->residency);
	}
	memdelete(levels);
	p_surface->levels = nullptr;
}

void MeshStorage::_levels_free_all() {
	for (LevelPrepare *prepare : level_prepares) {
		if (prepare->task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(prepare->task);
		}
		memdelete(prepare);
	}
	level_prepares.clear();
	for (LevelLoad *load : level_loads) {
		if (load->task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(load->task);
		}
		_levels_free_load(load);
	}
	level_loads.clear();
}

// Takes in the files the workers finished and starts the next. Once a frame, and with each surface that joins the line:
// a scene that grows its meshes adds hundreds before a frame is drawn, and their arrays wait here.
void MeshStorage::_levels_collect_prepares(bool p_wait) {
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	for (uint32_t i = 0; i < level_prepares.size();) {
		LevelPrepare *prepare = level_prepares[i];
		const bool started = prepare->task != WorkerThreadPool::INVALID_TASK_ID;
		if (!started && level_surfaces.has(prepare->id)) {
			if (!p_wait) {
				i++;
				continue;
			}
			_levels_prepare(prepare);
		} else if (started) {
			if (!p_wait && !pool->is_task_completed(prepare->task)) {
				i++;
				continue;
			}
			pool->wait_for_task_completion(prepare->task);
		}
		level_prepares.remove_at(i);
		Mesh::Surface **s = level_surfaces.getptr(prepare->id);
		Mesh *mesh = s ? mesh_owner.get_or_null((*s)->levels->mesh) : nullptr;
		if (mesh) {
			(*s)->levels->failed = prepare->error != OK;
			_levels_ready(mesh, *s, prepare->file);
		}
		memdelete(prepare);
	}
	_levels_submit_prepares();
}

void MeshStorage::update_mesh_levels(uint64_t p_frame) {
	if (level_surfaces.is_empty() && level_prepares.is_empty() && level_loads.is_empty()) {
		return;
	}
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	// Frames counted out rather than timed (a movie, a comparison) wait for what they draw.
	const bool wait = Engine::get_singleton()->is_frame_rate_fixed();

	_levels_collect_prepares(wait);

	const auto advance = [&]() {
		uint64_t room = wait ? UINT64_MAX : LEVELS_UPLOAD_BYTES;
		for (uint32_t i = 0; i < level_loads.size();) {
			LevelLoad *load = level_loads[i];
			if (load->reading) {
				if (load->task != WorkerThreadPool::INVALID_TASK_ID) {
					if (!wait && !pool->is_task_completed(load->task)) {
						i++;
						continue;
					}
					pool->wait_for_task_completion(load->task);
					load->task = WorkerThreadPool::INVALID_TASK_ID;
				}
				Mesh::Surface **s = level_surfaces.getptr(load->id);
				if (load->error != OK && s) {
					ERR_PRINT_ONCE(vformat("Can't read the mesh levels in '%s' (%s): the mesh stays at the detail it has.", load->file.get_path(), error_names[load->error]));
					(*s)->levels->failed = true;
					(*s)->levels->loading = false;
					if (load->to < load->from) {
						level_residency.landed((*s)->levels->residency, true);
					}
				}
				if (load->pack_error != OK && s && load->packs_generation == (*s)->levels->packs_generation) {
					WARN_PRINT_ONCE(vformat("Can't read the mesh clusters in '%s' (%s): the mesh draws without them.", load->packs.get_path(), error_names[load->pack_error]));
					_levels_detach_packs(*s);
				}
				if (load->error != OK || !s) {
					level_loads.remove_at(i);
					_levels_free_load(load);
					continue;
				}
				_levels_begin_upload(load, (*s)->levels->vertex_padding);
			}
			const uint64_t uploaded = _levels_upload(load, room);
			room -= uploaded;
			level_stats.uploaded += uploaded;
			if (!load->pieces.is_empty()) {
				i++;
				continue;
			}
			level_loads.remove_at(i);
			_levels_finish_load(load);
			_levels_free_load(load); // What it did not hand over.
		}
	};
	advance();

	for (KeyValue<uint64_t, Mesh::Surface *> &E : level_surfaces) {
		SurfaceLevels *levels = E.value->levels;
		const uint32_t asked = levels->asked.exchange(SurfaceLevels::NONE, std::memory_order_relaxed);
		const float zoom = levels->zoom.exchange(0.0f, std::memory_order_relaxed);
		if (asked != SurfaceLevels::NONE && levels->ready && !levels->failed) {
			// Drawn without a pick by distance (a canvas, a bake): as near as can be.
			level_residency.ask(levels->residency, asked, zoom > 0.0f ? zoom : 1e6f);
		}
	}

	const int64_t budget_mb = GLOBAL_GET_CACHED(int64_t, "rendering/streaming/mesh_level_budget_mb");
	static const uint64_t auto_budget = []() {
		const int64_t memory = OS::get_singleton()->get_memory_info()["physical"];
		return CLAMP(uint64_t(MAX(memory, int64_t(0))) / 16, uint64_t(128) << 20, uint64_t(1024) << 20);
	}();
	level_residency.set_budget(budget_mb > 0 ? uint64_t(budget_mb) << 20 : auto_budget);

	LocalVector<MeshLevelResidency::Change> changes;
	level_residency.update(wait ? UINT32_MAX : LEVELS_MAX_LOADS, changes);
	for (const MeshLevelResidency::Change &change : changes) {
		Mesh::Surface *s = level_surfaces[level_residency_ids[change.mesh]];
		if (level_residency.is_loading(change.mesh)) {
			_levels_start_load(s, change.level);
			if (wait) {
				advance();
			}
		} else {
			_levels_drop(s, change.level);
		}
	}

	// Clusters that came after their levels.
	for (KeyValue<uint64_t, Mesh::Surface *> &E : level_surfaces) {
		Mesh::Surface *s = E.value;
		if (s->cluster_level_count == 0 || s->levels->loading || s->levels->failed) {
			continue;
		}
		if (!wait && level_loads.size() >= LEVELS_MAX_LOADS) {
			break;
		}
		if (level_residency.is_loading(s->levels->residency)) {
			continue;
		}
		for (uint32_t l = s->levels->resident; l < s->cluster_level_count; l++) {
			if (s->cluster_levels[l].pack.is_null()) {
				_levels_start_load(s, s->levels->resident);
				break;
			}
		}
	}
	if (wait) {
		advance();
	}

	static const bool print_stats = OS::get_singleton()->has_environment("BERLENGA_MESH_LEVEL_STATS");
	if (print_stats && p_frame % 60 == 0) {
		const double mb = 1024.0 * 1024.0;
		print_line(vformat("MESH_LEVEL_STATS frame=%d surfaces=%d waiting=%d used_mb=%.1f asked_mb=%.1f budget_mb=%.0f loading=%d loads=%d drops=%d uploaded_mb=%.1f", p_frame, level_surfaces.size(), level_prepares.size(), double(level_residency.get_used_bytes()) / mb, double(level_residency.get_asked_bytes()) / mb, double(level_residency.get_budget()) / mb, level_loads.size(), level_stats.loads, level_stats.drops, double(level_stats.uploaded) / mb));
		level_stats = LevelStats();
	}
}
