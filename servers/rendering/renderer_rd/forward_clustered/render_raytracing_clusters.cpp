/**************************************************************************/
/*  render_raytracing_clusters.cpp                                        */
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

#include "render_raytracing_clusters.h"

#include "rt_cluster_cut.h"

#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_globals.h"

// Index readbacks requested a frame: each is one copy and a later partition on the CPU.
static constexpr uint32_t RT_CLUSTER_READS_PER_FRAME = 32;
// Frames an unused surface keeps its templates.
static constexpr uint64_t RT_CLUSTER_TEMPLATE_TTL = 600;
// Largest implicit block one instantiation writes; past it the copies are split over more commands (and blocks).
static constexpr uint64_t RT_CLUSTER_CHUNK_BYTES = 1024ull * 1024ull * 1024ull;
// Clusters of up to 128 triangles, as NVIDIA's samples and the DXR preview use; 256 vertices keeps quad cards
// (4 vertices, 2 triangles) at 128 triangles.
static constexpr uint32_t RT_CLUSTER_TRIANGLES = 128;
static constexpr uint32_t RT_CLUSTER_VERTICES = 256;

struct RTClusterTemplate {
	enum State : uint8_t {
		STATE_READING,
		STATE_READY, // Indices partitioned and uploaded; built by the next flush.
		STATE_BUILT,
		STATE_FAILED,
	};
	State state = STATE_READING;
	uint64_t key = 0;
	uint64_t omm_serial = 0; // 0: no opacity micromap.
	RID omm_micromap;
	RID omm_index_buffer;
	uint32_t vertex_count = 0;
	uint32_t triangle_count = 0;
	bool index_32_bit = false;
	RTClusterPartition partition;
	RID index_copy; // Build input; freed once built.
	RID storage;
	uint64_t base_address = 0; // Aligned.
	uint64_t stride = 0;
	uint32_t refs = 0;
	uint64_t last_used_frame = 0;

	// A cluster LOD hierarchy's templates (RTClusterLod): its clusters come from the mesh's table, in table order.
	bool dag = false;
	RID dag_index_buffer;
	uint32_t dag_full_triangles = 0; // The full-detail clusters' triangles, at the start of the index buffer.
	struct LodRow {
		float self[4]; // The cluster's own group's bounds, simplified.
		float refined[4]; // The group it was simplified from.
		float self_error = 0.0f;
		float refined_error = -1.0f; // -1: a full-detail cluster.
	};
	LocalVector<LodRow> lod_rows;
	// Geometry streaming (MeshStorage::ClusterPages, rt_cluster_cut.h): per row, its page groups; set when the
	// hierarchy has a page source.
	LocalVector<RTCutRow> cut_rows;
	LocalVector<uint32_t> cut_groups;
	bool has_groups = false;
	// Hit-based streaming's demand per hierarchy group h (see RTClusters::_cut()): its own page groups and those of the
	// clusters simplified from it, in demand_groups[demand_offsets[h] .. demand_offsets[h + 1]]; per row, its own
	// hierarchy group and the one it was simplified from (-1: none).
	LocalVector<uint32_t> demand_offsets;
	LocalVector<uint32_t> demand_groups;
	LocalVector<int32_t> row_group;
	LocalVector<int32_t> row_refined_group;
	// Per hierarchy group h: the groups holding the clusters simplified from it, with their simplification errors, in
	// made_from[made_from_offsets[h] .. made_from_offsets[h + 1]].
	LocalVector<uint32_t> made_from_offsets;
	struct MadeFrom {
		uint32_t group;
		float error;
	};
	LocalVector<MadeFrom> made_from;
	// The hierarchy's bounds (every group's sphere), for the hit streaming floor test.
	Vector3 bounds_center;
	float bounds_radius = -1.0f;
	// Hit-based streaming: the clusters' first triangles, ascending, then their page groups (see RTClusters::HitHeader).
	RID hit_table;
	uint64_t hit_table_address = 0;
	uint32_t hit_table_count = 0;
	bool hit_table_failed = false;
};

struct RTClusterInstance {
	RTClusterTemplate *source = nullptr;
	uint32_t replicas = 0;
	uint32_t vertex_count = 0;
	uint64_t vertex_address = 0;
	RID vertex_source; // The buffer at vertex_address, held while builds may read it (MeshStorage::mesh_buffer_hold()).
	uint64_t serial = 0; // Renewed when the records change.
	RID blas_storage;
	uint64_t blas_address = 0;
	uint64_t blas_bytes = 0;
	RID blas; // View of the cluster BLAS, for TLAS instances.
	uint64_t used_frame = UINT64_MAX;
	uint32_t index = 0; // In RTClusters::instances.

	// The cut of a hierarchy's clusters (source->dag), in template order, and what the instantiation needs of it.
	LocalVector<uint32_t> selection;
	bool cut_once = false;
	uint32_t selection_triangles = 0;
	uint64_t selection_vertices = 0;
	uint32_t selection_max_triangles = 0;
	uint32_t selection_max_vertices = 0;
	uint32_t hit_streaming = 0xFFFFFFFFu; // The streamed surface the last cut kept to, with hit-based streaming.
};

RTClusters *RTClusters::singleton = nullptr;

static _FORCE_INLINE_ uint64_t _rt_align_up(uint64_t p_value, uint64_t p_alignment) {
	p_alignment = MAX(p_alignment, uint64_t(1));
	return (p_value + p_alignment - 1) / p_alignment * p_alignment;
}

RTClusterPartition rt_partition_clusters(const uint8_t *p_indices, bool p_32_bit, uint32_t p_triangle_count, uint32_t p_vertex_count, uint32_t p_max_triangles, uint32_t p_max_vertices) {
	RTClusterPartition partition;
	if (p_indices == nullptr || p_triangle_count == 0 || p_max_triangles == 0 || p_max_vertices < 3) {
		return partition;
	}
	const uint16_t *i16 = reinterpret_cast<const uint16_t *>(p_indices);
	const uint32_t *i32 = reinterpret_cast<const uint32_t *>(p_indices);
	// The cluster that last took each vertex: unique counts without clearing between clusters.
	LocalVector<uint32_t> owner;
	owner.resize(p_vertex_count);
	for (uint32_t &o : owner) {
		o = UINT32_MAX;
	}

	RTClusterPartition::Cluster current;
	uint32_t current_index = 0;
	for (uint32_t t = 0; t < p_triangle_count; t++) {
		uint32_t v[3];
		for (uint32_t c = 0; c < 3; c++) {
			v[c] = p_32_bit ? i32[t * 3 + c] : uint32_t(i16[t * 3 + c]);
			if (v[c] >= p_vertex_count) {
				return RTClusterPartition();
			}
		}
		// Vertices the triangle adds to the current cluster.
		uint32_t fresh = 0;
		for (uint32_t c = 0; c < 3; c++) {
			const bool repeated = (c > 0 && v[c] == v[0]) || (c > 1 && v[c] == v[1]);
			fresh += (!repeated && owner[v[c]] != current_index) ? 1u : 0u;
		}
		if (current.triangle_count > 0 && (current.triangle_count == p_max_triangles || current.vertex_count + fresh > p_max_vertices)) {
			partition.clusters.push_back(current);
			partition.max_triangles = MAX(partition.max_triangles, current.triangle_count);
			partition.max_vertices = MAX(partition.max_vertices, current.vertex_count);
			partition.total_vertices += current.vertex_count;
			current_index++;
			current = RTClusterPartition::Cluster();
			current.first_triangle = t;
		}
		for (uint32_t c = 0; c < 3; c++) {
			if (owner[v[c]] != current_index) {
				owner[v[c]] = current_index;
				current.vertex_count++;
			}
		}
		current.triangle_count++;
	}
	partition.clusters.push_back(current);
	partition.max_triangles = MAX(partition.max_triangles, current.triangle_count);
	partition.max_vertices = MAX(partition.max_vertices, current.vertex_count);
	partition.total_vertices += current.vertex_count;
	return partition;
}

bool (*RTClusters::persistent_blas_referenced)(RID p_blas) = nullptr;
void (*RTClusters::persistent_blas_freed)(RID p_blas) = nullptr;

bool RTClusters::is_supported() {
	// The driver enables the extension wherever the device has it; the setting only switches its use.
	return RD::get_singleton()->get_cluster_acceleration_structure_capabilities().supported;
}

bool RTClusters::_active() {
	if (!enabled) {
		return false;
	}
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (setting_frame != frame) {
		setting_frame = frame;
		setting_on = GLOBAL_GET("rendering/pathtracing/cluster_acceleration_structures");
	}
	return setting_on;
}

String RTClusters::shader_defines() {
	if (!is_supported() || RD::get_singleton()->get_cluster_acceleration_structure_capabilities().dry_run) {
		return String(); // A dry run traces no cluster, on a device that can't compile the hit shaders' cluster ID.
	}
	String defines = "\n#define RT_CLUSTERS\n";
	if (hit_streaming_supported()) {
		defines += "#define RT_GEOMETRY_HIT_STREAMING\n";
	}
	if (path_traced_pages_supported()) {
		defines += "#define RT_STREAMED_CLUSTERS\n";
	}
	return defines;
}

bool RTClusters::path_traced_pages_supported() {
	// Restart settings: hits resolve streamed clusters from their pages only in shaders compiled for it.
	return is_supported() && bool(GLOBAL_GET("rendering/streaming/geometry_streaming")) && bool(GLOBAL_GET("rendering/streaming/path_traced_pages"));
}

bool RTClusters::hit_streaming_supported() {
	// Restart settings: the hit shaders are compiled with or without the reports.
	return is_supported() && bool(GLOBAL_GET("rendering/streaming/geometry_streaming")) && bool(GLOBAL_GET("rendering/streaming/hit_streaming"));
}

void RTClusters::initialize() {
	singleton = this;
	RD *rd = RD::get_singleton();
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();
	enabled = is_supported();
	if (!enabled) {
		return;
	}
	max_cluster_triangles = MIN(RT_CLUSTER_TRIANGLES, caps.max_triangles_per_cluster);
	max_cluster_vertices = MIN(RT_CLUSTER_VERTICES, caps.max_vertices_per_cluster);
	if (max_cluster_triangles == 0 || max_cluster_vertices < 3) {
		enabled = false;
		return;
	}
	allow_omm = rd->get_opacity_micromap_capabilities().supported && bool(GLOBAL_GET("rendering/pathtracing/opacity_micromaps"));
	hit_streaming = hit_streaming_supported();
	print_verbose(vformat("Path tracing: animated geometry traces cluster acceleration structures (clusters of up to %d triangles, %d vertices).", max_cluster_triangles, max_cluster_vertices));
}

void RTClusters::finalize() {
	while (!instances.is_empty()) {
		RTClusterInstance *instance = instances[instances.size() - 1];
		release(instance);
	}
	LocalVector<RTClusterTemplate *> all;
	for (const KeyValue<uint64_t, RTClusterTemplate *> &kv : templates) {
		all.push_back(kv.value);
	}
	for (RTClusterTemplate *t : all) {
		_release_template(t);
	}
	templates.clear();
	for (RTClusterTemplate *t : dead_templates) {
		_release_template(t);
	}
	dead_templates.clear();
	for (const KeyValue<uint64_t, StaticSurface *> &kv : static_surfaces) {
		_static_free_surface(kv.value);
	}
	static_surfaces.clear();
	static_unloads.clear();
	static_free_slots.clear();
	static_pool.finalize();
	page_records.finalize();
	page_records_tried = false;
	if (level_pool.is_valid()) {
		RD::get_singleton()->free_rid(level_pool); // The levels' views went with their surfaces above.
	}
	level_pool = RID();
	level_pool_size = 0;
	level_pool_tried = false;
	level_ranges.reset(0, 0);
	for (RID *buffer : { &static_records, &static_built_addresses, &static_built_sizes, &static_staging, &static_level_addresses, &static_level_records, &static_level_blas_addresses, &static_positions }) {
		if (buffer->is_valid()) {
			RD::get_singleton()->free_rid(*buffer);
			*buffer = RID();
		}
	}
	pending_reads.clear();
	readbacks.clear();
	for (Chunk &chunk : chunks) {
		if (chunk.storage.is_valid()) {
			RD::get_singleton()->free_rid(chunk.storage);
		}
	}
	chunks.clear();
	for (RID *buffer : { &instantiate_records, &clas_addresses, &blas_records, &blas_addresses, &scratch }) {
		if (buffer->is_valid()) {
			RD::get_singleton()->free_rid(*buffer);
			*buffer = RID();
		}
	}
	built.clear();
	built_serials.clear();
	if (hit_buffer.is_valid()) {
		RD::get_singleton()->free_rid(hit_buffer);
		hit_buffer = RID();
	}
	hit_buffer_words = 0;
	hit_words_capacity = 0;
	hit_registrations.clear();
	hit_readbacks.clear();
	hit_streaming = false;
	enabled = false;
	if (singleton == this) {
		singleton = nullptr;
	}
}

bool RTClusters::is_ready(void *p_mesh_surface, uint32_t p_lod) {
	if (!_active() || p_mesh_surface == nullptr) {
		return false;
	}
	const RID index_buffer = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_index_buffer(p_mesh_surface, p_lod);
	if (!index_buffer.is_valid()) {
		return false;
	}
	RTClusterTemplate *const *t = templates.getptr(index_buffer.get_id());
	if (t && (*t)->state == RTClusterTemplate::STATE_BUILT) {
		return true;
	}
	RTClusterTemplate *dag = _dag_template(p_mesh_surface, RendererRD::MeshStorage::get_singleton()->mesh_surface_get_vertex_count(p_mesh_surface), 0, false);
	return dag && dag->state == RTClusterTemplate::STATE_BUILT;
}

// Keys of hierarchy templates: the hierarchy's index buffer, tagged apart from plain and micromap sets.
static _FORCE_INLINE_ uint64_t _rt_dag_key(RID p_index_buffer) {
	return p_index_buffer.get_id() ^ (0x5A17ull << 48) ^ (1ull << 62);
}

RTClusterTemplate *RTClusters::_dag_template(void *p_mesh_surface, uint32_t p_vertex_count, uint64_t p_frame, bool p_create, const RTClusterOmm *p_omm) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RID index_buffer;
	uint32_t index_count = 0;
	bool index_16 = false;
	Vector<uint8_t> table;
	const uint32_t count = mesh_storage->mesh_surface_get_cluster_dag(p_mesh_surface, index_buffer, index_count, index_16, table);
	if (count == 0 || !index_buffer.is_valid() || index_count < 3 || uint32_t(table.size()) < count * RendererRD::MeshStorage::CLUSTER_ROW_SIZE) {
		return nullptr;
	}
	const uint64_t key = p_omm ? _rt_dag_key(index_buffer) ^ (hash_murmur3_one_64(p_omm->serial) * 0x9E3779B97F4A7C15ull) : _rt_dag_key(index_buffer);
	if (RTClusterTemplate **found = templates.getptr(key)) {
		return *found;
	}
	if (!p_create) {
		return nullptr;
	}
	if (reads_frame != p_frame) {
		reads_frame = p_frame;
		reads_this_frame = 0;
	}
	if (reads_this_frame >= RT_CLUSTER_READS_PER_FRAME) {
		return nullptr;
	}
	reads_this_frame++;
	RTClusterTemplate *t = memnew(RTClusterTemplate);
	t->key = key;
	t->dag = true;
	t->dag_index_buffer = index_buffer;
	if (p_omm) {
		// Hierarchy cluster c's micromap indices start at its first triangle, as LOD 0 templates' do.
		t->omm_serial = p_omm->serial;
		t->omm_micromap = p_omm->micromap;
		t->omm_index_buffer = p_omm->index_buffer;
	}
	t->vertex_count = p_vertex_count;
	t->triangle_count = index_count / 3;
	t->index_32_bit = !index_16;
	templates.insert(key, t);
	// The table's rows: the clusters' index ranges and their groups' bounds and errors (MeshStorage::_mesh_cluster_row).
	t->lod_rows.resize(count);
	t->partition.clusters.resize(count);
	bool valid = (p_vertex_count > 65536) == t->index_32_bit;
	bool full_detail = true;
	for (uint32_t i = 0; i < count && valid; i++) {
		const uint8_t *row = table.ptr() + uint64_t(i) * RendererRD::MeshStorage::CLUSTER_ROW_SIZE;
		float f[28];
		memcpy(f, row, sizeof(f));
		uint32_t range[2];
		memcpy(range, row + 48, sizeof(range));
		RTClusterTemplate::LodRow &lod = t->lod_rows[i];
		memcpy(lod.self, &f[16], sizeof(lod.self));
		memcpy(lod.refined, &f[20], sizeof(lod.refined));
		lod.self_error = f[24];
		lod.refined_error = f[25];
		RTClusterPartition::Cluster &cluster = t->partition.clusters[i];
		cluster.first_triangle = range[0] / 3;
		cluster.triangle_count = range[1] / 3;
		valid = range[0] % 3 == 0 && range[1] % 3 == 0 && cluster.triangle_count > 0 && cluster.triangle_count <= max_cluster_triangles &&
				uint64_t(range[0]) + range[1] <= index_count;
		// The full-detail clusters come first (clodBuild hands the first level's groups out before any simplified one),
		// so the light sampler can take them as the surface's triangles.
		if (lod.refined_error < 0.0f) {
			valid = valid && full_detail && cluster.first_triangle == t->dag_full_triangles;
			t->dag_full_triangles += cluster.triangle_count;
		} else {
			full_detail = false;
		}
	}
	if (!valid || t->dag_full_triangles == 0) {
		t->state = RTClusterTemplate::STATE_FAILED;
		return t;
	}
	// The groups, for a cut that keeps to the streamed groups that are resident.
	const RendererRD::MeshStorage::ClusterPages *pages = mesh_storage->mesh_surface_get_cluster_pages(p_mesh_surface);
	if (pages && !pages->foliage && pages->cluster_count == count && pages->cluster_group.size() == count && pages->cluster_refined.size() == count &&
			pages->cluster_source_group.size() == count) {
		// The groups array is the page source's hierarchy-group table as is; rows point into it.
		const uint32_t hierarchy_groups = pages->refined_group_offsets.size();
		t->cut_groups = pages->refined_groups;
		t->cut_rows.resize(count);
		t->has_groups = hierarchy_groups > 1;
		for (uint32_t i = 0; i < count && t->has_groups; i++) {
			RTCutRow &row = t->cut_rows[i];
			row.page_group = pages->cluster_group[i];
			const uint32_t own = pages->cluster_source_group[i];
			const int32_t refined = pages->cluster_refined[i];
			if (own + 1 >= hierarchy_groups || (refined >= 0 && uint32_t(refined) + 1 >= hierarchy_groups)) {
				t->has_groups = false;
				break;
			}
			row.self_first = pages->refined_group_offsets[own];
			row.self_count = pages->refined_group_offsets[own + 1] - row.self_first;
			if (refined >= 0) {
				row.refined_first = pages->refined_group_offsets[refined];
				row.refined_count = pages->refined_group_offsets[refined + 1] - row.refined_first;
			}
		}
		if (!t->has_groups) {
			t->cut_rows.clear();
			t->cut_groups.clear();
		}
	}
	if (t->has_groups) {
		const uint32_t hierarchy_groups = pages->refined_group_offsets.size() - 1;
		t->row_group.resize(count);
		t->row_refined_group.resize(count);
		LocalVector<LocalVector<uint32_t>> lists;
		lists.resize(hierarchy_groups);
		for (uint32_t h = 0; h < hierarchy_groups; h++) {
			for (uint32_t i = pages->refined_group_offsets[h]; i < pages->refined_group_offsets[h + 1]; i++) {
				lists[h].push_back(pages->refined_groups[i]);
			}
		}
		for (uint32_t i = 0; i < count; i++) {
			t->row_group[i] = int32_t(pages->cluster_source_group[i]);
			t->row_refined_group[i] = pages->cluster_refined[i];
			if (pages->cluster_refined[i] >= 0) {
				LocalVector<uint32_t> &list = lists[pages->cluster_refined[i]];
				if (list.find(t->cut_rows[i].page_group) < 0) {
					list.push_back(t->cut_rows[i].page_group);
				}
			}
		}
		t->demand_offsets.resize(hierarchy_groups + 1);
		for (uint32_t h = 0; h < hierarchy_groups; h++) {
			t->demand_offsets[h] = t->demand_groups.size();
			for (uint32_t g : lists[h]) {
				t->demand_groups.push_back(g);
			}
		}
		t->demand_offsets[hierarchy_groups] = t->demand_groups.size();
		LocalVector<LocalVector<RTClusterTemplate::MadeFrom>> made;
		made.resize(hierarchy_groups);
		for (uint32_t i = 0; i < count; i++) {
			if (pages->cluster_refined[i] < 0) {
				continue;
			}
			LocalVector<RTClusterTemplate::MadeFrom> &list = made[pages->cluster_refined[i]];
			bool known = false;
			for (const RTClusterTemplate::MadeFrom &m : list) {
				known = known || m.group == pages->cluster_source_group[i];
			}
			if (!known) {
				list.push_back({ pages->cluster_source_group[i], t->lod_rows[i].self_error });
			}
		}
		t->made_from_offsets.resize(hierarchy_groups + 1);
		for (uint32_t h = 0; h < hierarchy_groups; h++) {
			t->made_from_offsets[h] = t->made_from.size();
			for (const RTClusterTemplate::MadeFrom &m : made[h]) {
				t->made_from.push_back(m);
			}
		}
		t->made_from_offsets[hierarchy_groups] = t->made_from.size();
		AABB box;
		for (uint32_t i = 0; i < count; i++) {
			const float *sphere = t->lod_rows[i].self;
			const AABB b(Vector3(sphere[0], sphere[1], sphere[2]) - Vector3(1, 1, 1) * sphere[3], Vector3(2, 2, 2) * sphere[3]);
			box = i == 0 ? b : box.merge(b);
		}
		t->bounds_center = box.get_center();
		t->bounds_radius = box.size.length() * 0.5f;
	}
	_request_template(t, index_buffer, index_count * (index_16 ? 2u : 4u));
	return t;
}

// The vertex counts of a hierarchy's clusters, from its indices.
bool RTClusters::_partition_dag(RTClusterTemplate *p_template, const uint8_t *p_indices) {
	RTClusterPartition &partition = p_template->partition;
	partition.max_triangles = 0;
	partition.max_vertices = 0;
	partition.total_vertices = 0;
	LocalVector<uint32_t> seen;
	seen.resize(p_template->vertex_count);
	memset(seen.ptr(), 0xFF, seen.size() * sizeof(uint32_t));
	for (uint32_t c = 0; c < partition.clusters.size(); c++) {
		RTClusterPartition::Cluster &cluster = partition.clusters[c];
		uint32_t unique = 0;
		for (uint32_t i = cluster.first_triangle * 3; i < (cluster.first_triangle + cluster.triangle_count) * 3; i++) {
			uint32_t v;
			if (p_template->index_32_bit) {
				memcpy(&v, p_indices + uint64_t(i) * 4, 4);
			} else {
				uint16_t v16;
				memcpy(&v16, p_indices + uint64_t(i) * 2, 2);
				v = v16;
			}
			if (v >= p_template->vertex_count) {
				return false;
			}
			if (seen[v] != c) {
				seen[v] = c;
				unique++;
			}
		}
		if (unique > max_cluster_vertices) {
			return false;
		}
		cluster.vertex_count = unique;
		partition.max_triangles = MAX(partition.max_triangles, cluster.triangle_count);
		partition.max_vertices = MAX(partition.max_vertices, unique);
		partition.total_vertices += unique;
	}
	return true;
}

// Hit-based streaming's demand test of hierarchy group p_group (see RTClusters::_cut()): whether rays recently hit it,
// or the clusters made from its simplification, with a cone narrower than that simplification's error p_error, and
// every group made from it is open too. Memoized per cut in r_cache (-1 unknown).
static bool _rt_demand_open(const RTClusterTemplate *p_template, const GeometryStreaming *p_streaming, uint32_t p_surface, LocalVector<int8_t> &r_cache, int32_t p_group, float p_error) {
	if (p_group < 0 || uint32_t(p_group) + 1 >= p_template->demand_offsets.size() || !(p_error < 1e30f)) {
		return true; // A terminal group: never coarser.
	}
	if (r_cache[p_group] < 0) {
		float demand = float(Math::INF);
		for (uint32_t i = p_template->demand_offsets[p_group]; i < p_template->demand_offsets[p_group + 1]; i++) {
			demand = MIN(demand, p_streaming->get_group_demand(p_surface, p_template->demand_groups[i]));
		}
		bool open = demand < p_error;
		for (uint32_t i = p_template->made_from_offsets[p_group]; i < p_template->made_from_offsets[p_group + 1] && open; i++) {
			open = _rt_demand_open(p_template, p_streaming, p_surface, r_cache, int32_t(p_template->made_from[i].group), p_template->made_from[i].error);
		}
		r_cache[p_group] = open ? 1 : 0;
	}
	return r_cache[p_group] != 0;
}

// The clusters of the hierarchy to trace for the copy's view: see RTClusterLod. With geometry streaming
// (p_streaming: the surface's GeometryStreaming id), the cut keeps to resident groups, as Nanite's: a cluster is
// traced only from a resident group, and stands in for its finer groups while they are fine enough or not all
// resident (they come in together, so the swap stays crack-free). The finer groups it wants are requested, by how far
// their error is past the threshold, and the groups it traces are touched; the pool's quality scale coarsens the cut
// while what the view needs does not fit.
void RTClusters::_cut(RTClusterInstance *p_instance, const RTClusterLod &p_lod, uint32_t p_streaming) {
	const RTClusterTemplate *t = p_instance->source;
	const RTClusterLodView *view = p_lod.view;
	GeometryStreaming *streaming = (p_streaming != GeometryStreaming::INVALID && t->has_groups) ? RendererRD::MeshStorage::get_singleton()->get_geometry_streaming() : nullptr;
	const float threshold = view ? view->threshold * lod_error_scale * (streaming ? streaming->quality_scale() : 1.0f) : 0.0f;
	const Basis &basis = p_lod.transform.basis;
	const float scale = MAX(basis.get_column(0).length(), MAX(basis.get_column(1).length(), basis.get_column(2).length()));
	// The error a group's simplification shows from this view, as a fraction of the distance (or in world units).
	const auto seen_error = [&](const float *p_sphere, float p_error) -> float {
		if (!(p_error < 1e30f)) {
			return float(Math::INF); // A terminal group: never coarser.
		}
		if (view->orthogonal) {
			return p_error * scale;
		}
		const Vector3 center = p_lod.transform.xform(Vector3(p_sphere[0], p_sphere[1], p_sphere[2]));
		const float distance = MAX(center.distance_to(view->camera) - p_sphere[3] * scale, view->z_near);
		return p_error * scale / distance;
	};
	// Leaf-card rows (own error below 0, MeshStorage::ClusterCards): traced while a card of the group is still drawn,
	// that is while the group's nearest point is nearer the camera than minus that error (the plant shader shrinks cards
	// to nothing past it). No view: every card row.
	const auto card_wanted = [&](const float *p_sphere, float p_error) -> bool {
		if (!view) {
			return true;
		}
		const Vector3 center = p_lod.transform.xform(Vector3(p_sphere[0], p_sphere[1], p_sphere[2]));
		return center.distance_to(view->camera) - p_sphere[3] * scale < -p_error * scale;
	};
	LocalVector<uint32_t> previous = std::move(p_instance->selection);
	p_instance->selection.clear();
	p_instance->selection_triangles = 0;
	p_instance->selection_vertices = 0;
	p_instance->selection_max_triangles = 0;
	p_instance->selection_max_vertices = 0;
	const bool full_detail = threshold <= 0.0f || scale <= 0.0f;
	const auto take = [&](uint32_t k) {
		const RTClusterPartition::Cluster &cluster = t->partition.clusters[k];
		p_instance->selection.push_back(k);
		p_instance->selection_triangles += cluster.triangle_count;
		p_instance->selection_vertices += cluster.vertex_count;
		p_instance->selection_max_triangles = MAX(p_instance->selection_max_triangles, cluster.triangle_count);
		p_instance->selection_max_vertices = MAX(p_instance->selection_max_vertices, cluster.vertex_count);
	};
	// Hit-based streaming (docs/ideas/geometry-streaming-pool.md "Step 5a"): a copy out of the camera's frustum, swept
	// towards the shadow-casting suns, is only reached by bounces. It opens a finer group only while the rays that hit
	// the cluster's own group or its finer one were narrower than the cluster's error (nvpro's LoD adjustment), and its
	// groups stay resident by those hits alone. A copy in reach of the camera or a sun keeps the camera metric's cut.
	bool by_hits = false;
	if (streaming && hit_streaming && view && view->hit_streaming && t->bounds_radius >= 0.0f) {
		const Vector3 center = p_lod.transform.xform(t->bounds_center);
		const float radius = t->bounds_radius * scale;
		bool inside = true;
		for (uint32_t i = 0; i < view->floor_plane_count && inside; i++) {
			inside = view->floor_planes[i].distance_to(center) <= radius;
		}
		by_hits = !inside;
	}
	// The demand test is a function of the hierarchy group whose simplification it weighs, h: the rows of h's clusters
	// (whether h is fine enough to trace instead of its simplification) and the rows simplified from h (whether to open
	// it) ask the same question, so the cut stays crack-free. Rays hit h's clusters while it is traced, and the
	// clusters simplified from it while they stand in for it (nvpro floods that demand down to the finer group).
	LocalVector<int8_t> &demand_cache = demand_scratch;
	if (by_hits) {
		demand_cache.resize(t->demand_offsets.size());
		memset(demand_cache.ptr(), -1, demand_cache.size());
	}
	// A group opens only while it is demanded and every group made from its simplification is open too: an unopened
	// group then stands in for everything finer, so the gated acceptability stays monotone down the hierarchy and
	// the cut whole (tools/cluster_cut_check.cpp replays this with random demand on dumped hierarchies).
	const auto demanded = [&](int32_t p_group, float p_error) -> bool { return _rt_demand_open(t, streaming, p_streaming, demand_cache, p_group, p_error); };
	if (streaming) {
		// Card rows have no finer group to be requested through: their own groups are asked for while wanted.
		for (uint32_t k = 0; k < t->lod_rows.size(); k++) {
			const RTClusterTemplate::LodRow &row = t->lod_rows[k];
			if (row.self_error < 0.0f && card_wanted(row.self, row.self_error)) {
				const RTCutRow &cut = t->cut_rows[k];
				for (uint32_t i = 0; i < cut.self_count; i++) {
					const uint32_t g = t->cut_groups[cut.self_first + i];
					if (!streaming->is_group_resident(p_streaming, g)) {
						streaming->request_group(p_streaming, g, 1.0f);
					}
				}
			}
		}
		rt_cluster_cut_resident(
				t->lod_rows.size(), t->cut_rows.ptr(), t->cut_groups.ptr(),
				[&](uint32_t k) {
					if (t->lod_rows[k].self_error < 0.0f) {
						return card_wanted(t->lod_rows[k].self, t->lod_rows[k].self_error);
					}
					const bool coarse = full_detail || seen_error(t->lod_rows[k].self, t->lod_rows[k].self_error) > threshold;
					return coarse && (!by_hits || full_detail || demanded(t->row_group[k], t->lod_rows[k].self_error));
				},
				[&](uint32_t k) {
					const float want = full_detail ? 1e6f : seen_error(t->lod_rows[k].refined, t->lod_rows[k].refined_error) / threshold;
					return (by_hits && !full_detail && want > 1.0f && !demanded(t->row_refined_group[k], t->lod_rows[k].refined_error)) ? 0.0f : want;
				},
				[&](uint32_t g) { return streaming->is_group_resident(p_streaming, g); },
				[&](uint32_t g, float p_priority) { streaming->request_group(p_streaming, g, p_priority); },
				[&](uint32_t g) {
					if (!by_hits) {
						streaming->touch_group(p_streaming, g);
					}
				},
				take);
		if (hit_streaming) {
			p_instance->hit_streaming = p_streaming;
		}
	}
	for (uint32_t k = 0; k < t->lod_rows.size() && !streaming; k++) {
		const RTClusterTemplate::LodRow &row = t->lod_rows[k];
		bool draw;
		if (row.self_error < 0.0f) {
			draw = card_wanted(row.self, row.self_error); // A leaf-card row.
		} else if (full_detail) {
			draw = row.refined_error < 0.0f; // Full detail.
		} else {
			draw = seen_error(row.self, row.self_error) > threshold && (row.refined_error < 0.0f || seen_error(row.refined, row.refined_error) <= threshold);
		}
		if (draw) {
			take(k);
		}
	}
	bool same = previous.size() == p_instance->selection.size() && p_instance->cut_once;
	for (uint32_t i = 0; same && i < previous.size(); i++) {
		same = previous[i] == p_instance->selection[i];
	}
	if (!same) {
		p_instance->cut_once = true;
		p_instance->serial = next_serial++;
	}
}

void RTClusters::_on_indices_read(const PackedByteArray &p_data, uint64_t p_ticket) {
	// Called by RenderingDevice as it begins a later frame: queued, partitioned by the next flush.
	if (singleton == nullptr) {
		return;
	}
	Readback readback;
	readback.ticket = p_ticket;
	readback.data = p_data;
	singleton->readbacks.push_back(readback);
}

void RTClusters::_request_template(RTClusterTemplate *p_template, RID p_index_buffer, uint32_t p_index_bytes) {
	const uint64_t ticket = next_ticket++;
	if (RD::get_singleton()->buffer_get_data_async(p_index_buffer, callable_mp_static(&RTClusters::_on_indices_read).bind(ticket), 0, p_index_bytes) != OK) {
		p_template->state = RTClusterTemplate::STATE_FAILED;
		return;
	}
	pending_reads.insert(ticket, p_template);
}

void RTClusters::_process_readbacks() {
	RD *rd = RD::get_singleton();
	for (Readback &readback : readbacks) {
		RTClusterTemplate **found = pending_reads.getptr(readback.ticket);
		if (!found) {
			continue; // Released meanwhile.
		}
		RTClusterTemplate *t = *found;
		pending_reads.erase(readback.ticket);
		const uint32_t index_bytes = t->triangle_count * 3u * (t->index_32_bit ? 4u : 2u);
		if (uint64_t(readback.data.size()) < index_bytes) {
			t->state = RTClusterTemplate::STATE_FAILED;
			continue;
		}
		if (t->dag) {
			if (!_partition_dag(t, readback.data.ptr())) {
				t->state = RTClusterTemplate::STATE_FAILED;
				continue;
			}
		} else {
			t->partition = rt_partition_clusters(readback.data.ptr(), t->index_32_bit, t->triangle_count, t->vertex_count, max_cluster_triangles, max_cluster_vertices);
		}
		if (t->partition.clusters.is_empty()) {
			t->state = RTClusterTemplate::STATE_FAILED;
			continue;
		}
		// The template build reads the indices by address: a copy the build may read, filled by an update.
		t->index_copy = rd->storage_buffer_create(index_bytes, {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		if (!t->index_copy.is_valid() || rd->buffer_update(t->index_copy, 0, index_bytes, readback.data.ptr()) != OK) {
			t->state = RTClusterTemplate::STATE_FAILED;
			continue;
		}
		rd->set_resource_name(t->index_copy, "RT cluster template indices");
		t->state = RTClusterTemplate::STATE_READY;
	}
	readbacks.clear();
}

bool RTClusters::_ensure_buffer(RID &r_buffer, uint64_t &r_capacity, uint64_t p_size, bool p_cluster_storage, const char *p_name) {
	if (r_buffer.is_valid() && r_capacity >= p_size) {
		return true;
	}
	RD *rd = RD::get_singleton();
	if (r_buffer.is_valid()) {
		rd->free_rid(r_buffer);
		r_buffer = RID();
	}
	// Half again, so a growing scene reallocates rarely.
	const uint64_t size = MIN(MAX(p_size + p_size / 2, uint64_t(256)), uint64_t(UINT32_MAX) & ~uint64_t(255));
	ERR_FAIL_COND_V(size < p_size, false);
	BitField<RD::BufferCreationBits> bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT;
	bits.set_flag(p_cluster_storage ? RD::BUFFER_CREATION_CLUSTER_STORAGE_BIT : RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	r_buffer = rd->storage_buffer_create(uint32_t(size), {}, 0, bits);
	r_capacity = r_buffer.is_valid() ? size : 0;
	ERR_FAIL_COND_V(!r_buffer.is_valid(), false);
	rd->set_resource_name(r_buffer, p_name);
	return true;
}

Error RTClusters::_build_templates() {
	LocalVector<RTClusterTemplate *> ready;
	uint32_t count = 0;
	RD::ClusterOperationLimits limits;
	limits.operation = RD::CLUSTER_OPERATION_BUILD_TEMPLATES;
	limits.allow_opacity_micromaps = allow_omm;
	uint64_t total_triangles = 0;
	uint64_t total_vertices = 0;
	for (const KeyValue<uint64_t, RTClusterTemplate *> &kv : templates) {
		RTClusterTemplate *t = kv.value;
		if (t->state != RTClusterTemplate::STATE_READY) {
			continue;
		}
		ready.push_back(t);
		count += t->partition.clusters.size();
		limits.max_cluster_triangles = MAX(limits.max_cluster_triangles, t->partition.max_triangles);
		limits.max_cluster_vertices = MAX(limits.max_cluster_vertices, t->partition.max_vertices);
		total_triangles += t->triangle_count;
		total_vertices += t->partition.total_vertices;
	}
	if (ready.is_empty()) {
		return OK;
	}
	RD *rd = RD::get_singleton();
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();
	const auto fail_all = [&]() {
		for (RTClusterTemplate *t : ready) {
			t->state = RTClusterTemplate::STATE_FAILED;
			if (t->index_copy.is_valid()) {
				rd->free_rid(t->index_copy);
				t->index_copy = RID();
			}
		}
	};
	if (total_triangles > UINT32_MAX || total_vertices > UINT32_MAX) {
		fail_all();
		ERR_FAIL_V_MSG(ERR_OUT_OF_MEMORY, "Too many cluster template triangles in one frame.");
	}
	limits.max_count = count;
	limits.max_total_triangles = uint32_t(total_triangles);
	limits.max_total_vertices = uint32_t(total_vertices);

	// Explicit destinations: every template gets the worst case of one, at the template alignment.
	RD::ClusterOperationLimits one = limits;
	one.max_count = 1;
	one.max_total_triangles = limits.max_cluster_triangles;
	one.max_total_vertices = limits.max_cluster_vertices;
	uint64_t template_size = 0;
	uint64_t unused = 0;
	rd->cluster_get_build_sizes(one, template_size, unused);
	uint64_t scratch_size = 0;
	rd->cluster_get_build_sizes(limits, unused, scratch_size);
	if (template_size == 0) {
		fail_all();
		ERR_FAIL_V_MSG(ERR_CANT_CREATE, "The device gave no cluster template size.");
	}
	const uint64_t stride = _rt_align_up(template_size, caps.template_alignment);

	const uint32_t record_size = caps.template_record_size;
	LocalVector<uint8_t> records;
	records.resize(uint64_t(count) * record_size);
	LocalVector<uint64_t> addresses;
	addresses.resize(count);
	uint32_t written = 0;
	for (RTClusterTemplate *t : ready) {
		const uint32_t clusters = t->partition.clusters.size();
		const uint64_t bytes = uint64_t(clusters) * stride + caps.template_alignment;
		if (bytes > UINT32_MAX) {
			t->state = RTClusterTemplate::STATE_FAILED;
			continue;
		}
		t->storage = rd->storage_buffer_create(uint32_t(bytes), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_CLUSTER_STORAGE_BIT);
		if (!t->storage.is_valid()) {
			t->state = RTClusterTemplate::STATE_FAILED;
			continue;
		}
		rd->set_resource_name(t->storage, "RT cluster templates");
		t->base_address = _rt_align_up(rd->buffer_get_device_address(t->storage), caps.template_alignment);
		t->stride = stride;
		stats.template_bytes += bytes;
		const uint64_t index_address = rd->buffer_get_device_address(t->index_copy);
		const uint32_t index_size = t->index_32_bit ? 4u : 2u;
		// Read by address, untracked: the micromap was built in an earlier frame (use()).
		uint64_t omm_address = 0;
		uint64_t omm_index_address = 0;
		// forget_micromap() clears them before RD frees them.
		if (t->omm_serial != 0 && t->omm_micromap.is_valid() && t->omm_index_buffer.is_valid()) {
			omm_address = rd->micromap_get_device_address(t->omm_micromap);
			omm_index_address = omm_address ? rd->buffer_get_device_address(t->omm_index_buffer) : 0;
		}
		for (uint32_t k = 0; k < clusters; k++) {
			const RTClusterPartition::Cluster &cluster = t->partition.clusters[k];
			RD::ClusterTemplateRecord record;
			record.cluster_id = cluster.first_triangle;
			record.triangle_count = cluster.triangle_count;
			record.vertex_count = cluster.vertex_count;
			record.index_32_bit = t->index_32_bit;
			record.index_address = index_address + uint64_t(cluster.first_triangle) * 3u * index_size;
			if (omm_index_address != 0) {
				record.opacity_micromap_address = omm_address;
				record.opacity_micromap_index_address = omm_index_address + uint64_t(cluster.first_triangle) * sizeof(int32_t);
			}
			// Shadow rays multiply each transparent surface's coverage in its any-hit: one call per surface, as the
			// plain BLASes ask.
			record.geometry_flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
			rd->cluster_encode_template(record, records.ptr() + uint64_t(written) * record_size);
			addresses[written] = t->base_address + uint64_t(k) * stride;
			written++;
		}
	}
	if (written == 0) {
		fail_all();
		return ERR_CANT_CREATE;
	}
	limits.max_count = written;

	const BitField<RD::BufferCreationBits> input_bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT;
	RID record_buffer = rd->storage_buffer_create(written * record_size, {}, 0, input_bits);
	RID address_buffer = rd->storage_buffer_create(written * uint32_t(sizeof(uint64_t)), {}, 0, input_bits);
	Error err = ERR_CANT_CREATE;
	if (record_buffer.is_valid() && address_buffer.is_valid() && _ensure_buffer(scratch, scratch_capacity, scratch_size, false, "RT cluster scratch")) {
		rd->buffer_update(record_buffer, 0, written * record_size, records.ptr());
		rd->buffer_update(address_buffer, 0, written * uint32_t(sizeof(uint64_t)), addresses.ptr());
		RD::ClusterBuildInfo build;
		build.limits = limits;
		build.count = written;
		build.records = record_buffer;
		build.dst_addresses = address_buffer;
		build.scratch = scratch;
		err = rd->cluster_build(build);
	}
	// Freed after the frame's commands ran.
	for (RID buffer : { record_buffer, address_buffer }) {
		if (buffer.is_valid()) {
			rd->free_rid(buffer);
		}
	}
	for (RTClusterTemplate *t : ready) {
		if (t->index_copy.is_valid()) {
			rd->free_rid(t->index_copy);
			t->index_copy = RID();
		}
		if (t->state == RTClusterTemplate::STATE_READY) {
			t->state = err == OK ? RTClusterTemplate::STATE_BUILT : RTClusterTemplate::STATE_FAILED;
			stats.templates += err == OK ? 1 : 0;
		}
		if (t->state == RTClusterTemplate::STATE_FAILED && t->storage.is_valid()) {
			rd->free_rid(t->storage);
			t->storage = RID();
		}
	}
	return err;
}

RID RTClusters::use(RTClusterInstance *&r_instance, void *p_mesh_surface, uint32_t p_lod, RID p_vertices, uint32_t p_vertex_count, uint32_t p_replicas, const RTClusterOmm *p_omm, RTClusterLod *p_cluster_lod, const RTClusterOmm *p_omm_hierarchy) {
	if (p_cluster_lod) {
		p_cluster_lod->dag_index_buffer = RID();
		p_cluster_lod->dag_index_count = 0;
		p_cluster_lod->dag_full_triangles = 0;
	}
	if (!_active() || p_mesh_surface == nullptr || !p_vertices.is_valid() || p_replicas == 0 || p_vertex_count == 0) {
		return RID();
	}
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const RID index_buffer = mesh_storage->mesh_surface_get_index_buffer(p_mesh_surface, p_lod);
	const uint32_t index_count = index_buffer.is_valid() ? mesh_storage->mesh_surface_get_index_count(p_mesh_surface, p_lod) : 0;
	const uint32_t vertex_count = mesh_storage->mesh_surface_get_vertex_count(p_mesh_surface);
	if (index_count < 3 || vertex_count != p_vertex_count) {
		return RID();
	}
	const uint32_t triangle_count = index_count / 3;
	if (uint64_t(triangle_count) * p_replicas > UINT32_MAX) {
		return RID(); // Cluster IDs would wrap.
	}

	const RTClusterOmm *omm = (allow_omm && p_lod == 0 && p_omm && p_omm->serial != 0) ? p_omm : nullptr;
	const uint64_t key = omm ? (index_buffer.get_id() ^ (hash_murmur3_one_64(omm->serial) * 0x9E3779B97F4A7C15ull)) | (1ull << 63) : index_buffer.get_id();
	RTClusterTemplate *t = nullptr;
	// The hierarchy's templates, once built; the surface's plain ones until then. A LOD 0 micromap indexes the mesh's
	// own triangle order, so a copy with one keeps LOD 0 until the micromap over the hierarchy's triangles is built.
	const RTClusterOmm *omm_hierarchy = (allow_omm && p_omm_hierarchy && p_omm_hierarchy->serial != 0) ? p_omm_hierarchy : nullptr;
	if (p_cluster_lod && (!omm || omm_hierarchy) && p_replicas == 1 && p_cluster_lod->view && GLOBAL_GET_CACHED(bool, "rendering/pathtracing/cluster_lod")) {
		RTClusterTemplate *dag = _dag_template(p_mesh_surface, vertex_count, frame, true, omm_hierarchy);
		if (dag) {
			dag->last_used_frame = frame;
			if (dag->state == RTClusterTemplate::STATE_BUILT && dag->vertex_count == vertex_count) {
				t = dag;
			}
		}
	}
	if (t) {
		// Hierarchy templates.
	} else if (RTClusterTemplate **found = templates.getptr(key)) {
		t = *found;
	} else {
		if (reads_frame != frame) {
			reads_frame = frame;
			reads_this_frame = 0;
		}
		if (reads_this_frame >= RT_CLUSTER_READS_PER_FRAME) {
			return RID();
		}
		reads_this_frame++;
		t = memnew(RTClusterTemplate);
		t->key = key;
		if (omm) {
			t->omm_serial = omm->serial;
			t->omm_micromap = omm->micromap;
			t->omm_index_buffer = omm->index_buffer;
		}
		t->vertex_count = vertex_count;
		t->triangle_count = triangle_count;
		t->index_32_bit = vertex_count > 65536;
		templates.insert(t->key, t);
		_request_template(t, index_buffer, index_count * (t->index_32_bit ? 4u : 2u));
	}
	t->last_used_frame = frame;
	if (t->state != RTClusterTemplate::STATE_BUILT || t->vertex_count != vertex_count) {
		if (omm) {
			// The plain templates trace it until its micromap's are built.
			return use(r_instance, p_mesh_surface, p_lod, p_vertices, p_vertex_count, p_replicas, nullptr);
		}
		return RID();
	}

	RTClusterInstance *instance = r_instance;
	if (instance && instance->source != t) {
		// The new source's records: a fresh serial, and a cut of its own.
		release(r_instance);
		instance = nullptr;
	}
	if (!instance) {
		instance = memnew(RTClusterInstance);
		instance->source = t;
		t->refs++;
		instance->index = instances.size();
		instances.push_back(instance);
		r_instance = instance;
	}

	const uint64_t vertex_address = rd->buffer_get_device_address(p_vertices);
	if (instance->replicas != p_replicas || instance->vertex_address != vertex_address || instance->vertex_count != vertex_count) {
		instance->replicas = p_replicas;
		instance->vertex_address = vertex_address;
		if (instance->vertex_source != p_vertices) {
			// A mesh buffer that may be released (geometry-streaming-pool.md "Step 5c"): CLAS builds read it later.
			RendererRD::MeshStorage::get_singleton()->mesh_buffer_drop_hold(instance->vertex_source);
			instance->vertex_source = p_vertices;
			RendererRD::MeshStorage::get_singleton()->mesh_buffer_hold(p_vertices);
		}
		instance->vertex_count = vertex_count;
		instance->serial = next_serial++;
	}

	// The cluster BLAS: the worst case of one over all the copies' clusters.
	const uint32_t clusters = t->partition.clusters.size() * p_replicas;
	RD::ClusterOperationLimits limits;
	limits.operation = RD::CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL;
	limits.max_count = 1;
	limits.max_total_clusters = clusters;
	limits.max_clusters_per_blas = clusters;
	uint64_t blas_size = 0;
	uint64_t unused = 0;
	rd->cluster_get_build_sizes(limits, blas_size, unused);
	const uint64_t alignment = rd->get_cluster_acceleration_structure_capabilities().bottom_level_alignment;
	const uint64_t bytes = blas_size + alignment;
	if (blas_size == 0 || bytes > UINT32_MAX) {
		release(r_instance);
		return RID();
	}
	if (!instance->blas_storage.is_valid() || instance->blas_bytes < bytes) {
		if (instance->blas.is_valid()) {
			rd->free_rid(instance->blas);
			instance->blas = RID();
		}
		if (instance->blas_storage.is_valid()) {
			rd->free_rid(instance->blas_storage);
			stats.blas_bytes -= instance->blas_bytes;
		}
		instance->blas_storage = rd->storage_buffer_create(uint32_t(bytes), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_CLUSTER_STORAGE_BIT);
		if (!instance->blas_storage.is_valid()) {
			instance->blas_bytes = 0;
			release(r_instance);
			return RID();
		}
		rd->set_resource_name(instance->blas_storage, "RT cluster BLAS");
		instance->blas_bytes = bytes;
		stats.blas_bytes += bytes;
		const uint64_t base = rd->buffer_get_device_address(instance->blas_storage);
		const uint64_t offset = _rt_align_up(base, alignment) - base;
		instance->blas_address = base + offset;
		instance->blas = rd->blas_create_from_cluster(instance->blas_storage, offset);
		instance->serial = next_serial++;
		if (!instance->blas.is_valid()) {
			release(r_instance);
			return RID();
		}
	}
	if (t->dag) {
		instance->hit_streaming = 0xFFFFFFFFu;
		_cut(instance, *p_cluster_lod, mesh_storage->mesh_surface_get_streaming(p_mesh_surface));
		p_cluster_lod->hit_template = instance->hit_streaming != 0xFFFFFFFFu ? t : nullptr;
		p_cluster_lod->hit_streaming = instance->hit_streaming;
		p_cluster_lod->dag_index_buffer = t->dag_index_buffer;
		p_cluster_lod->dag_index_count = t->triangle_count * 3;
		p_cluster_lod->dag_full_triangles = t->dag_full_triangles;
	}
	instance->used_frame = frame;
	return instance->blas;
}

void RTClusters::release(RTClusterInstance *&r_instance) {
	RTClusterInstance *instance = r_instance;
	r_instance = nullptr;
	if (!instance) {
		return;
	}
	RD *rd = RD::get_singleton();
	// The view first: it reads the storage.
	if (instance->blas.is_valid()) {
		rd->free_rid(instance->blas);
	}
	if (instance->blas_storage.is_valid()) {
		rd->free_rid(instance->blas_storage);
		stats.blas_bytes -= instance->blas_bytes;
	}
	if (instance->source) {
		instance->source->refs--;
	}
	if (RendererRD::MeshStorage::get_singleton()) {
		RendererRD::MeshStorage::get_singleton()->mesh_buffer_drop_hold(instance->vertex_source);
	}
	const uint32_t index = instance->index;
	if (index < instances.size() && instances[index] == instance) {
		instances[index] = instances[instances.size() - 1];
		instances[index]->index = index;
		instances.resize(instances.size() - 1);
	}
	// Built this frame: the next flush lays the rest out again.
	for (uint32_t i = 0; i < built.size(); i++) {
		if (built[i] == instance) {
			built[i] = nullptr;
		}
	}
	memdelete(instance);
}

void RTClusters::release_static(RTClusterInstance *&r_instance) {
	if (singleton) {
		singleton->release(r_instance);
	} else {
		r_instance = nullptr;
	}
}

void RTClusters::_release_template(RTClusterTemplate *p_template) {
	RD *rd = RD::get_singleton();
	for (RID *buffer : { &p_template->index_copy, &p_template->storage, &p_template->hit_table }) {
		if (buffer->is_valid()) {
			rd->free_rid(*buffer);
			*buffer = RID();
		}
	}
	if (p_template->state == RTClusterTemplate::STATE_BUILT) {
		stats.templates--;
		stats.template_bytes -= uint64_t(p_template->partition.clusters.size()) * p_template->stride + rd->get_cluster_acceleration_structure_capabilities().template_alignment;
	}
	for (KeyValue<uint64_t, RTClusterTemplate *> &kv : pending_reads) {
		if (kv.value == p_template) {
			kv.value = nullptr;
		}
	}
	LocalVector<uint64_t> registered;
	for (const KeyValue<uint64_t, HitRegistration> &kv : hit_registrations) {
		if (kv.value.source == p_template) {
			registered.push_back(kv.key);
		}
	}
	for (uint64_t key : registered) {
		hit_registrations.erase(key);
		hit_registrations_dirty = true;
	}
	memdelete(p_template);
}

bool RTClusters::is_micromap_used(uint64_t p_serial) const {
	for (const KeyValue<uint64_t, RTClusterTemplate *> &kv : templates) {
		if (kv.value->omm_serial == p_serial) {
			return true;
		}
	}
	for (const RTClusterTemplate *t : dead_templates) {
		if (t->omm_serial == p_serial) {
			return true;
		}
	}
	return false;
}

void RTClusters::forget_micromap(uint64_t p_serial) {
	LocalVector<uint64_t> keys;
	for (const KeyValue<uint64_t, RTClusterTemplate *> &kv : templates) {
		if (kv.value->omm_serial == p_serial) {
			keys.push_back(kv.key);
		}
	}
	for (uint64_t key : keys) {
		RTClusterTemplate *t = templates[key];
		templates.erase(key);
		// Not built from the micromap any more; copies still on it go back to the plain templates at their next use().
		if (t->state != RTClusterTemplate::STATE_BUILT) {
			t->state = RTClusterTemplate::STATE_FAILED;
		}
		t->omm_micromap = RID();
		t->omm_index_buffer = RID();
		dead_templates.push_back(t);
	}
	// Cached levels built with the micromap (use_static_level()) reference it while traced: they go with it, and
	// their copies take the levels without it at their next use.
	LocalVector<uint64_t> surfaces;
	for (const KeyValue<uint64_t, StaticSurface *> &kv : static_surfaces) {
		if (kv.value->source && kv.value->source->omm_serial == p_serial) {
			surfaces.push_back(kv.key);
		}
	}
	for (uint64_t key : surfaces) {
		_static_free_surface(static_surfaces[key]);
		static_surfaces.erase(key);
	}
}

void RTClusters::_evict_templates(uint64_t p_frame) {
	for (int64_t i = int64_t(dead_templates.size()) - 1; i >= 0; i--) {
		if (dead_templates[i]->refs == 0) {
			_release_template(dead_templates[i]);
			dead_templates.remove_at_unordered(i);
		}
	}
	LocalVector<uint64_t> expired;
	for (const KeyValue<uint64_t, RTClusterTemplate *> &kv : templates) {
		const RTClusterTemplate *t = kv.value;
		if (t->refs == 0 && t->state != RTClusterTemplate::STATE_READING && p_frame - t->last_used_frame > RT_CLUSTER_TEMPLATE_TTL) {
			expired.push_back(kv.key);
		}
	}
	for (uint64_t key : expired) {
		_release_template(templates[key]);
		templates.erase(key);
	}
	// Reads whose template went.
	LocalVector<uint64_t> orphaned;
	for (const KeyValue<uint64_t, RTClusterTemplate *> &kv : pending_reads) {
		if (kv.value == nullptr) {
			orphaned.push_back(kv.key);
		}
	}
	for (uint64_t ticket : orphaned) {
		pending_reads.erase(ticket);
	}
}

// Lays out this frame's copies: their instantiation records, the CLAS address array they fill, the chunks
// (implicit blocks) they are packed into and the BLAS records. Uploads only when the copies or their inputs changed.
Error RTClusters::_layout(uint64_t p_frame) {
	LocalVector<RTClusterInstance *> used;
	for (RTClusterInstance *instance : instances) {
		if (instance->used_frame == p_frame && instance->blas.is_valid() && instance->source->state == RTClusterTemplate::STATE_BUILT) {
			used.push_back(instance);
		}
	}
	bool same = used.size() == built.size();
	for (uint32_t i = 0; same && i < used.size(); i++) {
		same = built[i] == used[i] && built_serials[i] == used[i]->serial;
	}
	if (same) {
		return OK;
	}

	RD *rd = RD::get_singleton();
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();
	built = used;
	built_serials.resize(used.size());
	for (uint32_t i = 0; i < used.size(); i++) {
		built_serials[i] = used[i]->serial;
	}

	// Chunks: consecutive copies whose implicit block stays under RT_CLUSTER_CHUNK_BYTES.
	LocalVector<Chunk> layout;
	uint64_t total_clusters = 0;
	uint32_t lod_clusters = 0;
	uint64_t lod_triangles = 0;
	uint64_t lod_full_triangles = 0;
	blas_max_clusters = 0;
	const auto chunk_size = [&](const Chunk &p_chunk) {
		RD::ClusterOperationLimits limits;
		limits.operation = RD::CLUSTER_OPERATION_INSTANTIATE;
		limits.allow_opacity_micromaps = allow_omm;
		limits.implicit_destinations = true;
		limits.max_count = p_chunk.record_count;
		limits.max_cluster_triangles = p_chunk.max_cluster_triangles;
		limits.max_cluster_vertices = p_chunk.max_cluster_vertices;
		limits.max_total_triangles = uint32_t(MIN(p_chunk.total_triangles, uint64_t(UINT32_MAX)));
		limits.max_total_vertices = uint32_t(MIN(p_chunk.total_vertices, uint64_t(UINT32_MAX)));
		uint64_t size = 0;
		uint64_t unused = 0;
		rd->cluster_get_build_sizes(limits, size, unused);
		return size;
	};
	for (RTClusterInstance *instance : used) {
		const RTClusterTemplate *t = instance->source;
		Chunk add;
		if (t->dag) {
			add.record_count = instance->selection.size();
			add.max_cluster_triangles = instance->selection_max_triangles;
			add.max_cluster_vertices = instance->selection_max_vertices;
			add.total_triangles = instance->selection_triangles;
			add.total_vertices = instance->selection_vertices;
			lod_clusters += add.record_count;
			lod_triangles += instance->selection_triangles;
			lod_full_triangles += t->dag_full_triangles;
		} else {
			add.record_count = t->partition.clusters.size() * instance->replicas;
			add.max_cluster_triangles = t->partition.max_triangles;
			add.max_cluster_vertices = t->partition.max_vertices;
			add.total_triangles = uint64_t(t->triangle_count) * instance->replicas;
			add.total_vertices = t->partition.total_vertices * instance->replicas;
		}
		blas_max_clusters = MAX(blas_max_clusters, add.record_count);
		bool fits = !layout.is_empty();
		if (fits) {
			Chunk merged = layout[layout.size() - 1];
			merged.record_count += add.record_count;
			merged.max_cluster_triangles = MAX(merged.max_cluster_triangles, add.max_cluster_triangles);
			merged.max_cluster_vertices = MAX(merged.max_cluster_vertices, add.max_cluster_vertices);
			merged.total_triangles += add.total_triangles;
			merged.total_vertices += add.total_vertices;
			fits = merged.total_triangles <= UINT32_MAX && merged.total_vertices <= UINT32_MAX && chunk_size(merged) <= RT_CLUSTER_CHUNK_BYTES;
			if (fits) {
				layout[layout.size() - 1] = merged;
			}
		}
		if (!fits) {
			ERR_FAIL_COND_V_MSG(add.total_triangles > UINT32_MAX || add.total_vertices > UINT32_MAX, ERR_OUT_OF_MEMORY, "An animated surface has too many triangles for one cluster instantiation.");
			add.first_record = uint32_t(total_clusters);
			layout.push_back(add);
		}
		total_clusters += add.record_count;
	}
	ERR_FAIL_COND_V(total_clusters > UINT32_MAX / 8, ERR_OUT_OF_MEMORY);
	built_clusters = uint32_t(total_clusters);
	stats.lod_clusters = lod_clusters;
	// BERLENGA_CLUSTER_LOD_STATS=1: what the cuts trace against full detail, once a second at 60 fps.
	static const bool print_lod_stats = OS::get_singleton()->has_environment("BERLENGA_CLUSTER_LOD_STATS");
	if (print_lod_stats && lod_full_triangles > 0 && RSG::rasterizer->get_frame_number() % 60 == 0) {
		print_line(vformat("CLUSTER_LOD cluster_copies=%d clusters=%d triangles=%d full_triangles=%d (%.1f%%)", int(used.size()), lod_clusters, int64_t(lod_triangles), int64_t(lod_full_triangles), 100.0 * double(lod_triangles) / double(lod_full_triangles)));
	}
	stats.clas_needed = 0;
	for (const Chunk &chunk : layout) {
		stats.clas_needed += chunk_size(chunk);
	}

	// Records of every copy's every cluster, in the order of the CLAS address array.
	const uint32_t record_size = caps.instantiate_record_size;
	LocalVector<uint8_t> records;
	records.resize(total_clusters * record_size);
	LocalVector<uint8_t> level_records;
	level_records.resize(uint64_t(used.size()) * caps.bottom_level_record_size);
	LocalVector<uint64_t> level_addresses;
	level_addresses.resize(used.size());
	ERR_FAIL_COND_V(!_ensure_buffer(instantiate_records, instantiate_records_capacity, total_clusters * record_size, false, "RT cluster instantiate records"), ERR_OUT_OF_MEMORY);
	ERR_FAIL_COND_V(!_ensure_buffer(clas_addresses, clas_addresses_capacity, total_clusters * sizeof(uint64_t), false, "RT cluster CLAS addresses"), ERR_OUT_OF_MEMORY);
	ERR_FAIL_COND_V(!_ensure_buffer(blas_records, blas_records_capacity, uint64_t(used.size()) * caps.bottom_level_record_size, false, "RT cluster BLAS records"), ERR_OUT_OF_MEMORY);
	ERR_FAIL_COND_V(!_ensure_buffer(blas_addresses, blas_addresses_capacity, uint64_t(used.size()) * sizeof(uint64_t), false, "RT cluster BLAS addresses"), ERR_OUT_OF_MEMORY);
	const uint64_t clas_addresses_base = rd->buffer_get_device_address(clas_addresses);

	uint32_t written = 0;
	for (uint32_t i = 0; i < used.size(); i++) {
		const RTClusterInstance *instance = used[i];
		const RTClusterTemplate *t = instance->source;
		const uint32_t first = written;
		const uint64_t replica_stride = uint64_t(instance->vertex_count) * 12u;
		for (uint32_t r = 0; r < instance->replicas; r++) {
			RD::ClusterInstantiateRecord record;
			record.cluster_id_offset = r * t->triangle_count;
			record.vertex_address = instance->vertex_address + r * replica_stride;
			record.vertex_stride = 12;
			if (t->dag) {
				for (uint32_t k : instance->selection) {
					record.template_address = t->base_address + uint64_t(k) * t->stride;
					rd->cluster_encode_instantiate(record, records.ptr() + uint64_t(written) * record_size);
					written++;
				}
				continue;
			}
			for (uint32_t k = 0; k < t->partition.clusters.size(); k++) {
				record.template_address = t->base_address + uint64_t(k) * t->stride;
				rd->cluster_encode_instantiate(record, records.ptr() + uint64_t(written) * record_size);
				written++;
			}
		}
		RD::ClusterBottomLevelRecord level;
		level.cluster_count = written - first;
		level.cluster_addresses = clas_addresses_base + uint64_t(first) * sizeof(uint64_t);
		rd->cluster_encode_bottom_level(level, level_records.ptr() + uint64_t(i) * caps.bottom_level_record_size);
		level_addresses[i] = instance->blas_address;
	}
	rd->buffer_update(instantiate_records, 0, uint32_t(records.size()), records.ptr());
	rd->buffer_update(blas_records, 0, uint32_t(level_records.size()), level_records.ptr());
	rd->buffer_update(blas_addresses, 0, uint32_t(level_addresses.size() * sizeof(uint64_t)), level_addresses.ptr());

	// Blocks: kept per chunk index, grown when a chunk outgrows its block.
	for (uint32_t i = 0; i < layout.size(); i++) {
		if (i < chunks.size()) {
			layout[i].storage = chunks[i].storage;
			layout[i].capacity = chunks[i].capacity;
		}
		const uint64_t needed = chunk_size(layout[i]) + caps.cluster_alignment;
		if (!_ensure_buffer(layout[i].storage, layout[i].capacity, needed, true, "RT cluster CLAS")) {
			layout[i].storage = RID();
			layout[i].capacity = 0;
		}
	}
	for (uint32_t i = layout.size(); i < chunks.size(); i++) {
		if (chunks[i].storage.is_valid()) {
			rd->free_rid(chunks[i].storage);
		}
	}
	chunks = layout;
	stats.clas_bytes = 0;
	for (const Chunk &chunk : chunks) {
		ERR_FAIL_COND_V(!chunk.storage.is_valid(), ERR_OUT_OF_MEMORY);
		stats.clas_bytes += chunk.capacity;
	}
	return OK;
}

void RTClusters::_adapt_lod_budget() {
	const float budget_mb = GLOBAL_GET_CACHED(float, "rendering/pathtracing/cluster_lod_budget_mb");
	if (budget_mb <= 0.0f) {
		lod_error_scale = 1.0f;
		return;
	}
	const double used = double(stats.clas_needed) / (double(budget_mb) * 1024.0 * 1024.0);
	if (used > 0.85) {
		lod_error_scale = MIN(lod_error_scale * 1.02f, 1024.0f);
	} else if (used < 0.70) {
		lod_error_scale = MAX(lod_error_scale / 1.02f, 1.0f);
	}
}

Error RTClusters::flush() {
	if (!enabled) {
		return OK;
	}
	const Error err = _flush();
	_adapt_lod_budget();
	_flush_hits(RSG::rasterizer->get_frame_number());
	if (err != OK) {
		// Animated geometry goes back to plain BLASes from the next frame.
		enabled = false;
		ERR_PRINT("Cluster acceleration structures failed to build; animated geometry traces plain BLASes from now on.");
	}
	return err;
}

Error RTClusters::_flush() {
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	_process_readbacks();
	_build_templates();
	const Error static_err = _flush_static(frame);
	if (static_err != OK) {
		ERR_PRINT("Cached cluster LOD levels failed to build; static copies trace plain level BLASes from now on.");
		LocalVector<uint64_t> keys;
		for (const KeyValue<uint64_t, StaticSurface *> &kv : static_surfaces) {
			keys.push_back(kv.key);
		}
		for (uint64_t key : keys) {
			_static_free_surface(static_surfaces[key]);
		}
		static_surfaces.clear();
		static_pool.finalize();
		page_records.finalize();
		page_records_tried = false;
		if (level_pool.is_valid()) {
			RD::get_singleton()->free_rid(level_pool);
		}
		level_pool = RID();
		level_pool_size = 0;
		level_ranges.reset(0, 0);
		static_pool_failed = true;
	}
	_evict_templates(frame);

	// Nothing used since the last flush of this frame.
	uint32_t used_count = 0;
	for (const RTClusterInstance *instance : instances) {
		used_count += instance->used_frame == frame ? 1 : 0;
	}
	stats.instances = used_count;
	if (used_count == 0) {
		stats.clusters = 0;
		return OK;
	}
	if (built_frame == frame) {
		bool covered = true;
		for (RTClusterInstance *instance : instances) {
			if (instance->used_frame == frame && built.find(instance) < 0) {
				covered = false;
				break;
			}
		}
		if (covered) {
			return OK;
		}
	}
	const Error layout_err = _layout(frame);
	if (layout_err != OK) {
		built.clear();
		built_serials.clear();
		ERR_FAIL_V(layout_err);
	}
	built_frame = frame;
	stats.clusters = built_clusters;

	RD *rd = RD::get_singleton();
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();

	RD::ClusterOperationLimits level;
	level.operation = RD::CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL;
	level.max_count = built.size();
	level.max_total_clusters = built_clusters;
	level.max_clusters_per_blas = blas_max_clusters;

	// One scratch for every command: each waits for the one before.
	uint64_t scratch_size = 0;
	uint64_t unused = 0;
	rd->cluster_get_build_sizes(level, unused, scratch_size);
	LocalVector<RD::ClusterOperationLimits> chunk_limits;
	for (const Chunk &chunk : chunks) {
		RD::ClusterOperationLimits limits;
		limits.operation = RD::CLUSTER_OPERATION_INSTANTIATE;
		limits.allow_opacity_micromaps = allow_omm;
		limits.implicit_destinations = true;
		limits.max_count = chunk.record_count;
		limits.max_cluster_triangles = chunk.max_cluster_triangles;
		limits.max_cluster_vertices = chunk.max_cluster_vertices;
		limits.max_total_triangles = uint32_t(chunk.total_triangles);
		limits.max_total_vertices = uint32_t(chunk.total_vertices);
		uint64_t chunk_scratch = 0;
		rd->cluster_get_build_sizes(limits, unused, chunk_scratch);
		scratch_size = MAX(scratch_size, chunk_scratch);
		chunk_limits.push_back(limits);
	}
	ERR_FAIL_COND_V(!_ensure_buffer(scratch, scratch_capacity, scratch_size, false, "RT cluster scratch"), ERR_OUT_OF_MEMORY);

	for (uint32_t i = 0; i < chunks.size(); i++) {
		RD::ClusterBuildInfo build;
		build.limits = chunk_limits[i];
		build.count = chunks[i].record_count;
		build.records = instantiate_records;
		build.records_offset = uint64_t(chunks[i].first_record) * caps.instantiate_record_size;
		build.dst_addresses = clas_addresses;
		build.dst_addresses_offset = uint64_t(chunks[i].first_record) * sizeof(uint64_t);
		build.scratch = scratch;
		build.implicit_storage = chunks[i].storage;
		const Error err = rd->cluster_build(build);
		ERR_FAIL_COND_V(err != OK, err);
	}
	RD::ClusterBuildInfo build;
	build.limits = level;
	build.count = built.size();
	build.records = blas_records;
	build.dst_addresses = blas_addresses;
	build.scratch = scratch;
	return rd->cluster_build(build);
}

/* Cached levels of static copies (StaticSurface) */

// Whether p_sorted (ascending, as StaticLevel::groups) holds p_value.
static bool _rt_sorted_has(const LocalVector<uint32_t> &p_sorted, uint32_t p_value) {
	uint32_t lo = 0;
	uint32_t hi = p_sorted.size();
	while (lo < hi) {
		const uint32_t mid = (lo + hi) / 2;
		if (p_sorted[mid] < p_value) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return lo < p_sorted.size() && p_sorted[lo] == p_value;
}

static constexpr uint64_t RT_STATIC_LEVEL_TTL = 120;
static constexpr uint32_t RT_STATIC_GROUP_SLOTS = 16384;
static constexpr uint32_t RT_STATIC_MAX_LOADS = 64;
static constexpr uint32_t RT_STATIC_MAX_UNLOADS = 256;

bool RTClusters::_static_pool_ready() {
	if (static_pool.is_initialized()) {
		return true;
	}
	if (static_pool_failed) {
		return false;
	}
	RD *rd = RD::get_singleton();
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();
	// Size classes from the largest group the pool takes: STATIC_GROUP_CLUSTERS clusters at the device's limits.
	RD::ClusterOperationLimits limits;
	limits.operation = RD::CLUSTER_OPERATION_INSTANTIATE;
	limits.implicit_destinations = true;
	limits.max_count = STATIC_GROUP_CLUSTERS;
	limits.max_cluster_triangles = max_cluster_triangles;
	limits.max_cluster_vertices = max_cluster_vertices;
	limits.max_total_triangles = STATIC_GROUP_CLUSTERS * max_cluster_triangles;
	limits.max_total_vertices = STATIC_GROUP_CLUSTERS * max_cluster_vertices;
	uint64_t group_bytes = 0;
	uint64_t unused = 0;
	rd->cluster_get_build_sizes(limits, group_bytes, unused);
	ClasPool::Settings settings;
	settings.max_group_bytes = uint32_t(MIN(group_bytes, uint64_t(UINT32_MAX)));
	settings.group_slots = RT_STATIC_GROUP_SLOTS;
	settings.cluster_slots = RT_STATIC_GROUP_SLOTS * STATIC_GROUP_CLUSTERS;
	settings.max_loads = RT_STATIC_MAX_LOADS;
	settings.max_unloads = RT_STATIC_MAX_UNLOADS;
	settings.max_built = RT_STATIC_MAX_LOADS * STATIC_GROUP_CLUSTERS;
	settings.clas_alignment = MAX(caps.cluster_alignment, 1u);
	if (group_bytes == 0 || !static_pool.initialize(rd, settings)) {
		static_pool_failed = true;
		ERR_FAIL_V_MSG(false, "Cached cluster LOD levels: the CLAS pool could not be created; static copies trace plain level BLASes.");
	}
	static_free_slots.clear();
	static_slot_count = 0;
	return true;
}

RID RTClusters::use_static_level(void *p_mesh_surface, RID p_vertices, uint32_t p_vertex_offset, uint32_t p_vertex_stride, uint32_t p_level, float p_threshold, RTClusterLod &r_lod, bool &r_pending, bool p_build, const RTClusterOmm *p_omm) {
	r_pending = false;
	r_lod.dag_index_buffer = RID();
	r_lod.dag_index_count = 0;
	r_lod.dag_full_triangles = 0;
	r_lod.page_clusters_address = 0;
	r_lod.level_triangles_address = 0;
	r_lod.level_triangles = 0;
	r_lod.streamed = false;
	const bool leaves = p_level == STATIC_LEAF_LEVEL;
	if (!_active() || p_mesh_surface == nullptr || !p_vertices.is_valid() || p_level > STATIC_LEAF_LEVEL || (leaves ? p_threshold != 0.0f : !(p_threshold > 0.0f)) || p_vertex_stride == 0) {
		return RID();
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const uint32_t vertex_count = mesh_storage->mesh_surface_get_vertex_count(p_mesh_surface);
	if (!_static_pool_ready()) {
		return RID();
	}
	RTClusterTemplate *t = _dag_template(p_mesh_surface, vertex_count, frame, true, allow_omm ? p_omm : nullptr);
	if (!t) {
		// No hierarchy, or this frame's template reads are spent.
		r_pending = mesh_storage->mesh_surface_has_cluster_dag(p_mesh_surface);
		return RID();
	}
	if (t->state == RTClusterTemplate::STATE_FAILED || t->vertex_count != vertex_count) {
		return RID();
	}
	t->last_used_frame = frame;
	if (t->state != RTClusterTemplate::STATE_BUILT) {
		r_pending = true; // Its templates are on their way.
		return RID();
	}
	StaticSurface **found = static_surfaces.getptr(t->key);
	StaticSurface *s = found ? *found : nullptr;
	// Page-built surfaces never read the mesh's vertices (with rendering/streaming/release_mesh_buffers the buffer may be
	// gone, its RID freed): only template surfaces, which instantiate from them, look at the address.
	if (s && s->streaming == 0xFFFFFFFFu && (s->vertex_address != RD::get_singleton()->buffer_get_device_address(p_vertices) + p_vertex_offset || s->vertex_stride != p_vertex_stride)) {
		// The mesh's vertex buffer moved: its CLAS are stale.
		_static_free_surface(s);
		static_surfaces.erase(t->key);
		s = nullptr;
	}
	if (!s) {
		const uint64_t vertex_address = RD::get_singleton()->buffer_get_device_address(p_vertices) + p_vertex_offset;
		const RendererRD::MeshStorage::ClusterPages *pages = mesh_storage->mesh_surface_get_cluster_pages(p_mesh_surface);
		const uint32_t count = t->lod_rows.size();
		if (!pages || pages->foliage || pages->cluster_count != count || pages->cluster_group.size() != count) {
			return RID();
		}
		s = memnew(StaticSurface);
		s->source = t;
		t->refs++;
		s->vertex_address = vertex_address;
		s->vertex_source = p_vertices;
		s->vertex_stride = p_vertex_stride;
		const uint32_t groups = pages->groups.size();
		s->group_first_cluster.resize(groups);
		s->group_cluster_count.resize(groups);
		s->group_slot.resize(groups);
		s->group_refs.resize(groups);
		s->group_resident.resize(groups);
		bool fits = true;
		for (uint32_t g = 0; g < groups; g++) {
			s->group_first_cluster[g] = pages->groups[g].first_cluster;
			s->group_cluster_count[g] = pages->groups[g].cluster_count;
			s->group_slot[g] = -1;
			s->group_refs[g] = 0;
			s->group_resident[g] = 0;
			fits = fits && pages->groups[g].cluster_count <= STATIC_GROUP_CLUSTERS && uint64_t(pages->groups[g].first_cluster) + pages->groups[g].cluster_count <= count;
		}
		s->cluster_group = pages->cluster_group;
		// Path traced pages (docs/ideas/geometry-streaming-pool.md "Step 5b"): the levels' CLAS are built from the
		// triangles of the surface's resident pages instead of instantiated from the mesh's vertices.
		const uint32_t streaming_surface = mesh_storage->mesh_surface_get_streaming(p_mesh_surface);
		if (streaming_surface != GeometryStreaming::INVALID && mesh_storage->get_geometry_streaming() && path_traced_pages_supported()) {
			// The hits' cluster table: rows in hierarchy order, which is first triangle order (the DAG's index buffer
			// holds its clusters one after the other), so a hit finds its cluster by binary search.
			LocalVector<uint32_t> rows;
			rows.resize(4 + uint64_t(count) * 4);
			memset(rows.ptr(), 0, rows.size() * sizeof(uint32_t));
			rows[0] = count;
			bool ascending = true;
			for (uint32_t k = 0; k < count; k++) {
				rows[4 + k * 4] = t->partition.clusters[k].first_triangle;
				ascending = ascending && (k == 0 || t->partition.clusters[k].first_triangle > t->partition.clusters[k - 1].first_triangle);
			}
			if (ascending) {
				s->page_clusters = RD::get_singleton()->storage_buffer_create(rows.size() * sizeof(uint32_t), Span<uint8_t>(reinterpret_cast<const uint8_t *>(rows.ptr()), rows.size() * sizeof(uint32_t)), 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
			}
			if (s->page_clusters.is_valid()) {
				RD::get_singleton()->set_resource_name(s->page_clusters, "RT cluster page table");
				s->streaming = streaming_surface;
				s->group_page_address.resize(groups);
				for (uint32_t g = 0; g < groups; g++) {
					s->group_page_address[g] = 0;
				}
			}
		}
		if (s->streaming == 0xFFFFFFFFu && p_vertex_stride < 12) {
			s->group_first_cluster.clear(); // Compressed positions: only pages hold the float3 a CLAS needs.
			fits = false;
		} else if (s->streaming == 0xFFFFFFFFu) {
			mesh_storage->mesh_buffer_hold(p_vertices); // Its levels' CLAS instantiations read it, frames later.
			s->vertex_held = true;
		}
		static_surfaces.insert(t->key, s);
		if (!fits) {
			s->group_first_cluster.clear(); // Marks the surface as unable to use the pool.
		}
	}
	if (p_build) {
		s->used_frame = frame;
	}
	if (s->group_first_cluster.is_empty() || (leaves && s->streaming == 0xFFFFFFFFu)) {
		return RID(); // The leaves as a level only where pages hold them; elsewhere they are the mesh's own BLAS.
	}
	r_lod.streamed = s->streaming != 0xFFFFFFFFu;
	StaticLevel &level = s->levels[p_level];
	if (!p_build && (!level.built || level.threshold != p_threshold)) {
		return RID();
	}
	s->used_frame = frame;
	if (level.threshold != p_threshold) {
		_static_free_level(*s, level);
		level.threshold = p_threshold;
		level.clusters.clear();
		level.groups.clear();
		for (uint32_t k = 0; k < t->lod_rows.size(); k++) {
			const RTClusterTemplate::LodRow &row = t->lod_rows[k];
			// Leaf-card rows (own error below 0) are in every level: a level has no camera to drop them by.
			if (leaves ? row.refined_error < 0.0f : (row.self_error < 0.0f || (row.self_error > p_threshold && (row.refined_error < 0.0f || row.refined_error <= p_threshold)))) {
				level.clusters.push_back(k);
				const uint32_t g = s->cluster_group[k];
				if (level.groups.is_empty() || level.groups[level.groups.size() - 1] != g) {
					level.groups.push_back(g);
				}
			}
		}
		// Clusters of a group are consecutive rows, but its groups may repeat across the list: dedupe.
		level.groups.sort();
		uint32_t kept = 0;
		for (uint32_t i = 0; i < level.groups.size(); i++) {
			if (i == 0 || level.groups[i] != level.groups[kept - 1]) {
				level.groups[kept++] = level.groups[i];
			}
		}
		level.groups.resize(kept);
	}
	const bool first_use = level.used_frame != frame;
	level.used_frame = frame;
	if (level.clusters.is_empty()) {
		return RID();
	}
	GeometryStreaming *streaming = s->streaming != 0xFFFFFFFFu ? mesh_storage->get_geometry_streaming() : nullptr;
	if (streaming && first_use) {
		// The level's pages stay while it is traced (hit-based ageing) and come in when it is asked for.
		for (uint32_t g : level.groups) {
			if (streaming->is_group_resident(s->streaming, g)) {
				streaming->touch_group(s->streaming, g);
			} else {
				streaming->request_group(s->streaming, g, 1.0f);
			}
		}
	}
	if (!level.built) {
		r_pending = true;
		return RID();
	}
	r_lod.dag_index_buffer = t->dag_index_buffer;
	r_lod.dag_index_count = t->triangle_count * 3;
	r_lod.dag_full_triangles = t->dag_full_triangles;
	r_lod.page_clusters_address = s->page_clusters.is_valid() ? RD::get_singleton()->buffer_get_device_address(s->page_clusters) : 0;
	if (s->streaming != 0xFFFFFFFFu && !s->page_streams_mixed) {
		r_lod.page_stream_count = s->page_stream_count;
		r_lod.page_positions_quantized = s->page_positions_quantized;
		for (uint32_t i = 0; i < GeometryPageBuilder::MAX_STREAMS; i++) {
			r_lod.page_stream_strides[i] = s->page_stream_strides[i];
		}
	}
	if (level.light_table.is_valid()) {
		r_lod.level_triangles_address = RD::get_singleton()->buffer_get_device_address(level.light_table);
		r_lod.level_triangles = level.light_triangles;
	}
	return level.blas;
}

void RTClusters::_static_free_level(StaticSurface &r_surface, StaticLevel &r_level) {
	RD *rd = RD::get_singleton();
	if (r_level.built) {
		for (uint32_t g : r_level.groups) {
			r_surface.group_refs[g]--;
		}
	}
	r_level.built = false;
	// The view first: it reads the storage.
	if (r_level.blas.is_valid()) {
		if (persistent_blas_freed) {
			persistent_blas_freed(r_level.blas); // Slots tracing it are written again next frame.
		}
		rd->free_rid(r_level.blas);
	}
	r_level.blas = RID();
	if (r_level.storage.is_valid()) {
		rd->free_rid(r_level.storage);
		static_bytes -= r_level.bytes;
	}
	r_level.storage = RID();
	if (r_level.pool_offset != UINT64_MAX) {
		level_ranges.free(r_level.pool_offset, r_level.bytes, RSG::rasterizer->get_frame_number()); // Back once no frame in flight can trace it.
		r_level.pool_offset = UINT64_MAX;
	}
	r_level.bytes = 0;
	if (r_level.light_table.is_valid()) {
		rd->free_rid(r_level.light_table);
	}
	r_level.light_table = RID();
	r_level.light_triangles = 0;
}

// Emissive light sampling picks among the triangles a level's BLAS holds (Veach 1997: the light strategy's density at a
// hit is only right for points that strategy can draw; full-detail triangles under a coarser level put light samples
// beside or inside the surface rays hit). A uniform triangle of the level: binary search of the per-cluster prefix.
void RTClusters::_static_level_light_table(const StaticSurface &p_surface, StaticLevel &r_level) {
	const RTClusterTemplate *t = p_surface.source;
	if (r_level.light_table.is_valid() || !t || r_level.clusters.is_empty()) {
		return;
	}
	LocalVector<uint32_t> rows;
	rows.resize(4 + uint64_t(r_level.clusters.size()) * 2);
	uint32_t triangles = 0;
	for (uint32_t i = 0; i < r_level.clusters.size(); i++) {
		const uint32_t k = r_level.clusters[i];
		ERR_FAIL_UNSIGNED_INDEX(k, t->partition.clusters.size());
		rows[4 + i * 2 + 0] = t->partition.clusters[k].first_triangle;
		rows[4 + i * 2 + 1] = triangles;
		triangles += t->partition.clusters[k].triangle_count;
	}
	rows[0] = r_level.clusters.size();
	rows[1] = triangles;
	rows[2] = 0;
	rows[3] = 0;
	if (triangles == 0) {
		return;
	}
	r_level.light_table = RD::get_singleton()->storage_buffer_create(rows.size() * sizeof(uint32_t), Span<uint8_t>(reinterpret_cast<const uint8_t *>(rows.ptr()), rows.size() * sizeof(uint32_t)), 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	if (r_level.light_table.is_valid()) {
		RD::get_singleton()->set_resource_name(r_level.light_table, "RT cluster level light triangles");
		r_level.light_triangles = triangles;
	}
}

bool RTClusters::_level_pool_init() {
	if (level_pool_tried) {
		return level_pool.is_valid();
	}
	level_pool_tried = true;
	const int64_t mb = int64_t(GLOBAL_GET("rendering/streaming/level_blas_pool_mb"));
	if (mb <= 0) {
		return false;
	}
	RD *rd = RD::get_singleton();
	const uint64_t size = MIN(uint64_t(mb) << 20, uint64_t(UINT32_MAX) & ~uint64_t(0xFFFF));
	// One alignment more, so ranges can start at the first aligned address whatever offset the allocator gives the
	// buffer (the geometry pool's lesson: suballocated buffers start at any 256 bytes).
	const uint64_t align = MAX(uint64_t(rd->get_cluster_acceleration_structure_capabilities().cluster_alignment), uint64_t(256));
	level_pool = rd->storage_buffer_create(uint32_t(size + align), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_CLUSTER_STORAGE_BIT);
	ERR_FAIL_COND_V_MSG(level_pool.is_null(), false, "Cached cluster LOD levels: the level BLAS pool could not be created; levels keep their own buffers.");
	rd->set_resource_name(level_pool, "Level BLAS pool");
	level_pool_size = size;
	const uint64_t base = rd->buffer_get_device_address(level_pool);
	level_ranges.reset(_rt_align_up(base, align) - base, size);
	return true;
}

void RTClusters::_static_free_surface(StaticSurface *p_surface) {
	for (StaticLevel &level : p_surface->levels) {
		_static_free_level(*p_surface, level);
	}
	for (uint32_t g = 0; g < p_surface->group_slot.size(); g++) {
		if (p_surface->group_slot[g] >= 0) {
			static_unloads.push_back(uint32_t(p_surface->group_slot[g]));
		}
	}
	if (p_surface->source) {
		p_surface->source->refs--;
	}
	if (p_surface->vertex_held && RendererRD::MeshStorage::get_singleton()) {
		RendererRD::MeshStorage::get_singleton()->mesh_buffer_drop_hold(p_surface->vertex_source);
	}
	if (p_surface->page_clusters.is_valid()) {
		RD::get_singleton()->free_rid(p_surface->page_clusters);
	}
	memdelete(p_surface);
}

// Per flush: drop what went unused (levels, then groups no built level holds, then surfaces), load the groups the
// requested levels miss within the pool's guaranteed budget (their CLAS instantiated into scratch, then moved in by
// ClasPool::update), and build every requested level whose groups are all in.
Error RTClusters::_flush_static(uint64_t p_frame) {
	if (static_surfaces.is_empty() || !static_pool.is_initialized()) {
		return OK;
	}
	RD *rd = RD::get_singleton();
	const RDD::ClusterAccelerationStructureCapabilities &caps = rd->get_cluster_acceleration_structure_capabilities();
	LocalVector<uint64_t> gone;
	stats.static_levels_held = 0;
	for (KeyValue<uint64_t, StaticSurface *> &kv : static_surfaces) {
		StaticSurface *s = kv.value;
		// Levels persistent slots trace: in use although no copy asked for them this frame, and so are their pages.
		for (StaticLevel &level : s->levels) {
			if (!level.built || !persistent_blas_referenced || !persistent_blas_referenced(level.blas)) {
				continue;
			}
			stats.static_levels_held++;
			if (level.used_frame == p_frame) {
				continue; // use_static_level() touched its pages.
			}
			level.used_frame = p_frame;
			s->used_frame = p_frame;
			GeometryStreaming *streaming = s->streaming != 0xFFFFFFFFu ? RendererRD::MeshStorage::get_singleton()->get_geometry_streaming() : nullptr;
			for (uint32_t i = 0; streaming && i < level.groups.size(); i++) {
				streaming->touch_group(s->streaming, level.groups[i]);
			}
		}
		if (p_frame - s->used_frame > RT_STATIC_LEVEL_TTL || s->source->state != RTClusterTemplate::STATE_BUILT) {
			gone.push_back(kv.key);
			_static_free_surface(s);
			continue;
		}
		for (StaticLevel &level : s->levels) {
			if (level.built && p_frame - level.used_frame > RT_STATIC_LEVEL_TTL) {
				_static_free_level(*s, level);
			}
		}
		if (s->streaming != 0xFFFFFFFFu) {
			// A page that left (or moved) takes its groups' CLAS and the levels built on them along: the cut never
			// traces a cluster whose page is not the one its hits would read.
			GeometryStreaming *streaming = RendererRD::MeshStorage::get_singleton()->get_geometry_streaming();
			for (uint32_t g = 0; g < s->group_slot.size(); g++) {
				if (s->group_slot[g] < 0) {
					continue;
				}
				GeometryStreaming::GroupClusters gc;
				const bool same = streaming && streaming->get_group_clusters(s->streaming, g, gc) && gc.page_address == s->group_page_address[g];
				if (same) {
					continue;
				}
				for (StaticLevel &level : s->levels) {
					if (level.built && _rt_sorted_has(level.groups, g)) {
						_static_free_level(*s, level);
					}
				}
			}
		}
		for (uint32_t g = 0; g < s->group_slot.size(); g++) {
			if (s->group_slot[g] < 0) {
				continue;
			}
			bool wanted = false;
			for (const StaticLevel &level : s->levels) {
				wanted = wanted || (!level.built && p_frame - level.used_frame <= 1 && _rt_sorted_has(level.groups, g));
			}
			bool moved = false;
			if (s->streaming != 0xFFFFFFFFu && s->group_slot[g] >= 0) {
				GeometryStreaming *streaming = RendererRD::MeshStorage::get_singleton()->get_geometry_streaming();
				GeometryStreaming::GroupClusters gc;
				moved = !(streaming && streaming->get_group_clusters(s->streaming, g, gc) && gc.page_address == s->group_page_address[g]);
			}
			if (s->group_slot[g] >= 0 && ((s->group_refs[g] == 0 && !wanted) || moved)) {
				static_unloads.push_back(uint32_t(s->group_slot[g]));
				s->group_slot[g] = -1;
				s->group_resident[g] = 0;
			}
		}
	}
	for (uint64_t key : gone) {
		static_surfaces.erase(key);
	}
	// Unloads past one update's limit go in updates of their own; their slots are free again after them.
	while (static_unloads.size() > RT_STATIC_MAX_UNLOADS) {
		LocalVector<uint32_t> part;
		for (uint32_t i = 0; i < RT_STATIC_MAX_UNLOADS; i++) {
			part.push_back(static_unloads[static_unloads.size() - 1]);
			static_unloads.resize(static_unloads.size() - 1);
		}
		static_pool.update(part, {}, RID(), RID());
		for (uint32_t slot : part) {
			static_free_slots.push_back(slot);
		}
	}
	LocalVector<uint32_t> unloads = std::move(static_unloads);
	static_unloads.clear();
	for (uint32_t slot : unloads) {
		static_free_slots.push_back(slot); // This update frees them before it places its loads.
	}

	// Loads: the missing groups of levels asked for this frame, within the budget.
	struct Pending {
		StaticSurface *surface;
		uint32_t group;
	};
	LocalVector<Pending> pending;
	LocalVector<ClasPool::Load> loads;
	uint32_t budget = MIN(static_pool.guaranteed_loads(), RT_STATIC_MAX_LOADS);
	uint32_t built_count = 0;
	for (KeyValue<uint64_t, StaticSurface *> &kv : static_surfaces) {
		StaticSurface *s = kv.value;
		for (const StaticLevel &level : s->levels) {
			if (level.built || level.used_frame != p_frame) {
				continue;
			}
			GeometryStreaming *streaming = s->streaming != 0xFFFFFFFFu ? RendererRD::MeshStorage::get_singleton()->get_geometry_streaming() : nullptr;
			for (uint32_t g : level.groups) {
				if (s->group_slot[g] >= 0 || loads.size() >= budget) {
					continue;
				}
				GeometryStreaming::GroupClusters gc;
				if (s->streaming != 0xFFFFFFFFu && !(streaming && streaming->get_group_clusters(s->streaming, g, gc) && gc.cluster_count == s->group_cluster_count[g])) {
					continue; // Its page is not in yet (use_static_level() asked for it).
				}
				uint32_t slot;
				if (!static_free_slots.is_empty()) {
					slot = static_free_slots[static_free_slots.size() - 1];
					static_free_slots.resize(static_free_slots.size() - 1);
				} else if (static_slot_count < RT_STATIC_GROUP_SLOTS) {
					slot = static_slot_count++;
				} else {
					break;
				}
				s->group_slot[g] = int32_t(slot);
				ClasPool::Load load;
				load.group_slot = slot;
				load.first_built = built_count;
				load.cluster_count = s->group_cluster_count[g];
				load.first_cluster_slot = slot * STATIC_GROUP_CLUSTERS;
				loads.push_back(load);
				pending.push_back({ s, g });
				built_count += load.cluster_count;
			}
		}
	}
	if (!loads.is_empty()) {
		// Template loads instantiate from the mesh's vertices; page loads (path traced pages) build their CLAS from the
		// triangles their resident pages hold. Both write into the same built arrays: templates first.
		GeometryStreaming *streaming = RendererRD::MeshStorage::get_singleton()->get_geometry_streaming();
		uint32_t template_count = 0;
		uint32_t page_count = 0;
		for (uint32_t i = 0; i < pending.size(); i++) {
			(pending[i].surface->streaming == 0xFFFFFFFFu ? template_count : page_count) += loads[i].cluster_count;
		}
		{
			uint32_t at_template = 0;
			uint32_t at_page = template_count;
			for (uint32_t i = 0; i < pending.size(); i++) {
				uint32_t &at = pending[i].surface->streaming == 0xFFFFFFFFu ? at_template : at_page;
				loads[i].first_built = at;
				at += loads[i].cluster_count;
			}
		}
		ERR_FAIL_COND_V(!_ensure_buffer(static_built_addresses, static_built_addresses_capacity, uint64_t(built_count) * 8, false, "RT cluster static built addresses"), ERR_OUT_OF_MEMORY);
		ERR_FAIL_COND_V(!_ensure_buffer(static_built_sizes, static_built_sizes_capacity, uint64_t(built_count) * 4, false, "RT cluster static built sizes"), ERR_OUT_OF_MEMORY);
		struct Op {
			RD::ClusterOperationLimits limits;
			LocalVector<uint8_t> records;
			uint64_t record_bytes = 0;
			uint32_t count = 0;
			uint64_t staging = 0;
			uint64_t scratch = 0;
		};
		Op ops[2]; // Instantiations, page triangles.
		ops[0].limits.operation = RD::CLUSTER_OPERATION_INSTANTIATE;
		ops[1].limits.operation = RD::CLUSTER_OPERATION_BUILD_TRIANGLES;
		// Templates may carry micromaps (their builds allow them): instantiations must say the same. Page loads of
		// surfaces with a micromap over their hierarchy carry it too (docs/ideas/cluster-opacity-micromaps.md).
		ops[0].limits.allow_opacity_micromaps = allow_omm;
		ops[1].limits.allow_opacity_micromaps = allow_omm;
		// Step 5d: the page loads' records written on the GPU from the pages themselves (vk_lod_clusters'
		// stream_update_scene), one 32-byte job per group; the host still checks each page cluster against its template.
		if (page_count > 0 && !page_records_tried) {
			page_records_tried = true;
			if (bool(GLOBAL_GET("rendering/streaming/gpu_page_clas_records")) && page_records.initialize(rd) && page_records.get_record_size() != caps.triangle_record_size) {
				page_records.finalize();
			}
		}
		// Quantized pages (docs/ideas/geometry-page-quantization.md): CLAS build from float3, so their clusters are
		// decoded into one positions buffer first, as vk_lod_clusters decodes groups before upload: by the record
		// pass when records are written on the GPU, else on the CPU (GeometryPageBuilder::read_quantized_positions(),
		// the same read).
		uint64_t quantized_vertices = 0;
		for (uint32_t i = 0; i < pending.size(); i++) {
			GeometryStreaming::GroupClusters gc;
			if (pending[i].surface->streaming != 0xFFFFFFFFu && streaming && streaming->get_group_clusters(pending[i].surface->streaming, pending[i].group, gc) && gc.header->quantized == 1) {
				for (uint32_t c = 0; c < gc.cluster_count; c++) {
					quantized_vertices += gc.clusters[c].vertex_count();
				}
			}
		}
		uint64_t positions_address = 0;
		LocalVector<float> page_positions;
		if (quantized_vertices > 0) {
			ERR_FAIL_COND_V(!_ensure_buffer(static_positions, static_positions_capacity, quantized_vertices * 12, false, "RT cluster static page positions"), ERR_OUT_OF_MEMORY);
			positions_address = rd->buffer_get_device_address(static_positions);
		}
		const bool gpu_records = page_count > 0 && page_records.is_initialized();
		// BERLENGA_PAGE_CLAS_RECORDS_VERIFY=1 (needs cluster acceleration structures, so the 4090): the host also encodes
		// every GPU-written record and decodes every quantized position, then reads the GPU's back (a stall) and counts
		// differences, the real loads' end-to-end check of step 5d before it becomes the default.
		const bool verify_records = gpu_records && OS::get_singleton()->has_environment("BERLENGA_PAGE_CLAS_RECORDS_VERIFY");
		if (quantized_vertices > 0 && (!gpu_records || verify_records)) {
			page_positions.reserve(quantized_vertices * 3);
		}
		uint64_t gpu_position_vertices = 0;
		LocalVector<PageClasRecords::Job> page_jobs;
		LocalVector<float> decoded;
		for (uint32_t i = 0; i < pending.size(); i++) {
			const Pending &p = pending[i];
			const RTClusterTemplate *t = p.surface->source;
			const bool from_page = p.surface->streaming != 0xFFFFFFFFu;
			Op &op = ops[from_page ? 1 : 0];
			const uint32_t first = p.surface->group_first_cluster[p.group];
			const uint32_t n = p.surface->group_cluster_count[p.group];
			if (!from_page) {
				const uint32_t record_size = caps.instantiate_record_size;
				op.records.resize(op.records.size() + uint64_t(n) * record_size);
				RD::ClusterInstantiateRecord record;
				record.vertex_address = p.surface->vertex_address;
				record.vertex_stride = p.surface->vertex_stride;
				for (uint32_t k = first; k < first + n; k++) {
					const RTClusterPartition::Cluster &cluster = t->partition.clusters[k];
					record.template_address = t->base_address + uint64_t(k) * t->stride;
					rd->cluster_encode_instantiate(record, op.records.ptr() + uint64_t(op.count) * record_size);
					op.record_bytes += record_size;
					op.count++;
					op.limits.max_cluster_triangles = MAX(op.limits.max_cluster_triangles, cluster.triangle_count);
					op.limits.max_cluster_vertices = MAX(op.limits.max_cluster_vertices, cluster.vertex_count);
					op.limits.max_total_triangles += cluster.triangle_count;
					op.limits.max_total_vertices += cluster.vertex_count;
				}
				continue;
			}
			// The surface's micromap over its hierarchy, read by address as its templates read it (built an earlier frame).
			uint64_t omm_address = 0;
			uint64_t omm_index_address = 0;
			if (allow_omm && t->omm_serial != 0 && t->omm_micromap.is_valid() && t->omm_index_buffer.is_valid()) {
				omm_address = rd->micromap_get_device_address(t->omm_micromap);
				omm_index_address = omm_address ? rd->buffer_get_device_address(t->omm_index_buffer) : 0;
				omm_address = omm_index_address ? omm_address : 0;
			}
			GeometryStreaming::GroupClusters gc;
			const bool ok = streaming && streaming->get_group_clusters(p.surface->streaming, p.group, gc) && gc.cluster_count == n;
			ERR_FAIL_COND_V(!ok, ERR_BUG); // Checked when the load was planned, this flush.
			p.surface->group_page_address[p.group] = gc.page_address;
			if (p.surface->page_stream_count == 0 && !p.surface->page_streams_mixed) {
				p.surface->page_stream_count = MIN(gc.header->stream_count, uint32_t(GeometryPageBuilder::MAX_STREAMS));
				for (uint32_t si = 0; si < GeometryPageBuilder::MAX_STREAMS; si++) {
					p.surface->page_stream_strides[si] = gc.header->stream_strides[si];
				}
				p.surface->page_positions_quantized = gc.header->quantized == 1;
			} else if (p.surface->page_stream_count != gc.header->stream_count || p.surface->page_positions_quantized != (gc.header->quantized == 1) || memcmp(p.surface->page_stream_strides, gc.header->stream_strides, sizeof(p.surface->page_stream_strides)) != 0) {
				p.surface->page_streams_mixed = true;
			}
			uint32_t table[4 * STATIC_GROUP_CLUSTERS];
			const uint32_t record_size = caps.triangle_record_size;
			if (gpu_records) {
				PageClasRecords::Job job;
				job.page_address = gc.page_address;
				job.cluster_count = n;
				job.first_record = op.count;
				job.table_address = rd->buffer_get_device_address(p.surface->page_clusters);
				job.first_cluster_offset = uint32_t(reinterpret_cast<const uint8_t *>(gc.clusters) - reinterpret_cast<const uint8_t *>(gc.header)); // The directory mirrors the page.
				job.positions_offset = gc.header->stream_offsets[0];
				if (gc.header->quantized == 1) {
					ERR_FAIL_COND_V(gc.header->stream_strides[0] != 0, ERR_BUG); // Stream 0: the block table.
					job.positions_address = positions_address;
					job.first_position_vertex = uint32_t(gpu_position_vertices);
					job.quantized = 1;
					for (uint32_t c = 0; c < n; c++) {
						gpu_position_vertices += gc.clusters[c].vertex_count();
					}
				}
				job.opacity_micromap_address = omm_address;
				job.opacity_micromap_index_address = omm_index_address;
				page_jobs.push_back(job);
			}
			if (!gpu_records || verify_records) {
				op.records.resize(op.records.size() + uint64_t(n) * record_size);
			}
			// The group's table rows: one update when its clusters are consecutive hierarchy clusters (the builder
			// keeps them so), else one a row.
			bool consecutive = true;
			for (uint32_t c = 1; c < n; c++) {
				consecutive = consecutive && gc.clusters[c].source_cluster == gc.clusters[0].source_cluster + c;
			}
			for (uint32_t c = 0; c < n; c++) {
				const GeometryPageBuilder::PageCluster &pc = gc.clusters[c];
				// The page's cluster and the template's must be the same triangles in the same order (pages keep the
				// hierarchy's order, GeometryPageBuilder::localize_cluster()), or hits would read other triangles.
				ERR_FAIL_COND_V(pc.source_cluster >= t->partition.clusters.size(), ERR_BUG);
				const RTClusterPartition::Cluster &cluster = t->partition.clusters[pc.source_cluster];
				ERR_FAIL_COND_V(cluster.triangle_count != pc.triangle_count(), ERR_BUG);
				RD::ClusterTriangleRecord record;
				// The template cluster's ID: hits index the hierarchy's triangles as with instantiated CLAS.
				record.cluster_id = cluster.first_triangle;
				record.triangle_count = pc.triangle_count();
				record.vertex_count = pc.vertex_count();
				record.index_size = 1;
				record.index_address = gc.page_address + pc.index_offset;
				if (gc.header->quantized == 1 && (!gpu_records || verify_records)) {
					const uint32_t cluster_in_page = uint32_t((reinterpret_cast<const uint8_t *>(&pc) - reinterpret_cast<const uint8_t *>(gc.header) - gc.header->clusters_offset) / sizeof(GeometryPageBuilder::PageCluster));
					ERR_FAIL_COND_V(!GeometryPageBuilder::read_quantized_positions(reinterpret_cast<const uint8_t *>(gc.header), gc.header->size, cluster_in_page, decoded), ERR_BUG);
					record.vertex_address = positions_address + uint64_t(page_positions.size()) * 4;
					for (float f : decoded) {
						page_positions.push_back(f);
					}
				} else if (gc.header->quantized != 1) {
					ERR_FAIL_COND_V(gc.header->stream_strides[0] != 12, ERR_BUG); // Stream 0: float3 positions, compressed meshes too.
					record.vertex_address = gc.page_address + gc.header->stream_offsets[0] + uint64_t(pc.first_vertex) * 12;
				}
				record.vertex_stride = 12;
				record.geometry_flags.set_flag(RD::ACCELERATION_STRUCTURE_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT);
				if (omm_address != 0) {
					record.opacity_micromap_address = omm_address;
					record.opacity_micromap_index_address = omm_index_address + uint64_t(cluster.first_triangle) * sizeof(int32_t);
				}
				if (!gpu_records || verify_records) {
					rd->cluster_encode_triangles(record, op.records.ptr() + uint64_t(op.count) * record_size);
				}
				op.record_bytes += record_size;
				table[c * 4 + 0] = cluster.first_triangle;
				table[c * 4 + 1] = uint32_t(reinterpret_cast<const uint8_t *>(&pc) - reinterpret_cast<const uint8_t *>(gc.header)); // The directory mirrors the page.
				table[c * 4 + 2] = uint32_t(gc.page_address);
				table[c * 4 + 3] = uint32_t(gc.page_address >> 32);
				// Hits only read rows of built levels, built after this (the table update orders before the trace).
				if (!consecutive) {
					rd->buffer_update(p.surface->page_clusters, 16 + uint64_t(pc.source_cluster) * 16, 16, table + c * 4);
				}
				op.count++;
				op.limits.max_cluster_triangles = MAX(op.limits.max_cluster_triangles, record.triangle_count);
				op.limits.max_cluster_vertices = MAX(op.limits.max_cluster_vertices, record.vertex_count);
				op.limits.max_total_triangles += record.triangle_count;
				op.limits.max_total_vertices += record.vertex_count;
			}
			if (consecutive && n > 0) {
				rd->buffer_update(p.surface->page_clusters, 16 + uint64_t(gc.clusters[0].source_cluster) * 16, n * 16, table);
			}
		}
		if (!page_positions.is_empty() && !gpu_records) {
			// Read by the builds below through their records' addresses: uploaded first, in the same frame.
			rd->buffer_update(static_positions, 0, uint32_t(page_positions.size() * 4), page_positions.ptr());
		}
		uint64_t staging_total = 0;
		uint64_t scratch_max = 0;
		uint64_t records_total = 0;
		for (Op &op : ops) {
			if (op.count == 0) {
				continue;
			}
			op.limits.implicit_destinations = true;
			op.limits.max_count = op.count;
			rd->cluster_get_build_sizes(op.limits, op.staging, op.scratch);
			staging_total += _rt_align_up(op.staging + caps.cluster_alignment, 256);
			scratch_max = MAX(scratch_max, op.scratch);
			records_total += _rt_align_up(op.record_bytes, 256);
		}
		ERR_FAIL_COND_V(!_ensure_buffer(static_records, static_records_capacity, records_total, false, "RT cluster static records"), ERR_OUT_OF_MEMORY);
		ERR_FAIL_COND_V(!_ensure_buffer(static_staging, static_staging_capacity, staging_total, true, "RT cluster static staging"), ERR_OUT_OF_MEMORY);
		ERR_FAIL_COND_V(!_ensure_buffer(scratch, scratch_capacity, scratch_max, false, "RT cluster scratch"), ERR_OUT_OF_MEMORY);
		uint64_t records_at = 0;
		uint64_t staging_at = 0;
		uint32_t built_at = 0;
		for (Op &op : ops) {
			if (op.count == 0) {
				continue;
			}
			if (&op == &ops[1] && gpu_records) {
				page_records.write(page_jobs, static_records, records_at, quantized_vertices > 0 ? static_positions : RID());
				if (verify_records) {
					const Vector<uint8_t> got = rd->buffer_get_data(static_records, uint32_t(records_at), uint32_t(op.records.size()));
					uint32_t record_mismatches = 0;
					for (uint32_t r = 0; r < op.count; r++) {
						const uint64_t at = uint64_t(r) * caps.triangle_record_size;
						record_mismatches += (got.size() < int64_t(at + caps.triangle_record_size) || memcmp(got.ptr() + at, op.records.ptr() + at, caps.triangle_record_size) != 0) ? 1 : 0;
					}
					uint32_t position_mismatches = 0;
					if (!page_positions.is_empty()) {
						const Vector<uint8_t> positions = rd->buffer_get_data(static_positions, 0, uint32_t(page_positions.size() * 4));
						for (uint32_t k = 0; k < page_positions.size(); k++) {
							position_mismatches += (positions.size() < int64_t(k * 4 + 4) || memcmp(positions.ptr() + k * 4, &page_positions[k], 4) != 0) ? 1 : 0;
						}
					}
					print_line(vformat("PAGE_CLAS_RECORDS_VERIFY frame=%d jobs=%d records=%d record_mismatches=%d positions=%d position_mismatches=%d", p_frame, page_jobs.size(), op.count, record_mismatches, page_positions.size() / 3, position_mismatches));
				}
			} else {
				rd->buffer_update(static_records, records_at, uint32_t(op.records.size()), op.records.ptr());
			}
			RD::ClusterBuildInfo build;
			build.limits = op.limits;
			build.count = op.count;
			build.records = static_records;
			build.records_offset = records_at;
			build.dst_addresses = static_built_addresses;
			build.dst_addresses_offset = uint64_t(built_at) * 8;
			build.dst_sizes = static_built_sizes;
			build.dst_sizes_offset = uint64_t(built_at) * 4;
			build.scratch = scratch; // The builds run one after the other (each waits for what came before).
			build.implicit_storage = static_staging;
			build.implicit_offset = staging_at;
			const Error err = rd->cluster_build(build);
			ERR_FAIL_COND_V(err != OK, err);
			records_at += _rt_align_up(op.record_bytes, 256);
			staging_at += _rt_align_up(op.staging + caps.cluster_alignment, 256);
			built_at += op.count;
		}
		stats.static_page_loads += page_count;
	}
	if (OS::get_singleton()->has_environment("BERLENGA_GEOMETRY_STREAMING_STATS") && p_frame % 60 == 0) {
		uint32_t streamed = 0;
		uint32_t built = 0;
		for (const KeyValue<uint64_t, StaticSurface *> &kv : static_surfaces) {
			streamed += kv.value->streaming != 0xFFFFFFFFu ? 1 : 0;
			for (const StaticLevel &level : kv.value->levels) {
				built += (kv.value->streaming != 0xFFFFFFFFu && level.built) ? 1 : 0;
			}
		}
		print_line(vformat("RT_STATIC_PAGES frame=%d surfaces=%d streamed=%d built_levels=%d held_levels=%d page_clusters=%d level_pool_mb=%.1f level_pool_used_mb=%.1f level_pool_fallbacks=%d level_pool_evictions=%d", p_frame, static_surfaces.size(), streamed, built, stats.static_levels_held, stats.static_page_loads, level_pool_size / 1048576.0, level_ranges.get_used() / 1048576.0, int64_t(level_pool_fallbacks), int64_t(level_pool_evictions)));
	}
	if (!loads.is_empty() || !unloads.is_empty()) {
		static_pool.update(unloads, loads, loads.is_empty() ? RID() : static_built_sizes, loads.is_empty() ? RID() : static_built_addresses);
	}
	for (const Pending &p : pending) {
		p.surface->group_resident[p.group] = 1; // In GPU order: the moves above run before the level builds below.
	}

	// Levels whose groups are all in: their clusters' pool addresses gathered, one cluster BLAS each.
	struct Building {
		StaticSurface *surface;
		StaticLevel *level;
		uint32_t first_address;
	};
	LocalVector<Building> building;
	// _level_pool_init() tries once a run: a failed pool (no memory) stays off, levels keep buffers of their own.
	const bool use_pool = _level_pool_init();
	struct Victim {
		StaticSurface *surface;
		StaticLevel *level;
	};
	struct VictimOrder {
		bool operator()(const Victim &a, const Victim &b) const { return a.level->used_frame > b.level->used_frame; }
	};
	LocalVector<Victim> victims;
	bool victims_listed = false;
	if (use_pool) {
		level_ranges.release(p_frame, uint64_t(rd->get_frame_delay()) + 1); // Lesson 28: past the frame ring.
	}
	uint32_t total_clusters = 0;
	uint32_t max_clusters = 0;
	for (KeyValue<uint64_t, StaticSurface *> &kv : static_surfaces) {
		StaticSurface *s = kv.value;
		for (StaticLevel &level : s->levels) {
			if (level.built || level.used_frame != p_frame || level.clusters.is_empty()) {
				continue;
			}
			bool ready = true;
			for (uint32_t g : level.groups) {
				ready = ready && s->group_resident[g];
			}
			RD::ClusterOperationLimits one;
			one.operation = RD::CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL;
			one.max_count = 1;
			one.max_total_clusters = level.clusters.size();
			one.max_clusters_per_blas = level.clusters.size();
			uint64_t blas_size = 0;
			uint64_t unused = 0;
			rd->cluster_get_build_sizes(one, blas_size, unused);
			level.bytes = blas_size + caps.cluster_alignment;
			if (ready && blas_size > 0 && level.bytes <= UINT32_MAX && use_pool) {
				// The pool: the same size as a buffer of its own, rounded to the alignment so every range stays aligned.
				const uint64_t align = MAX(uint64_t(caps.cluster_alignment), uint64_t(256));
				level.bytes = _rt_align_up(blas_size, align);
				uint64_t offset = 0;
				const bool placed = level_ranges.alloc(level.bytes, offset);
				if (!placed) {
					// Evict the levels unused longest (never one traced this frame, only through _static_free_level())
					// until what is free plus what is waiting for its frames to finish would hold this one. Evicted
					// ranges come back frames later, so this level builds then; meanwhile it falls back.
					if (!victims_listed) {
						// Once a flush: the pool's built levels not traced this frame, unused longest last.
						victims_listed = true;
						for (KeyValue<uint64_t, StaticSurface *> &other : static_surfaces) {
							for (StaticLevel &l : other.value->levels) {
								if (l.built && l.pool_offset != UINT64_MAX && l.used_frame != p_frame) {
									victims.push_back({ other.value, &l });
								}
							}
						}
						victims.sort_custom<VictimOrder>();
					}
					// Contiguous room, waiting ranges included: a sum of scattered ranges would evict forever.
					while (level_ranges.get_largest_run_with_waiting() < level.bytes && !victims.is_empty()) {
						const Victim v = victims[victims.size() - 1];
						victims.resize(victims.size() - 1);
						if (v.level->built && v.level->pool_offset != UINT64_MAX) {
							_static_free_level(*v.surface, *v.level);
							level_pool_evictions++;
						}
					}
				}
				if (!placed) {
					level_pool_fallbacks++; // Its copies keep the nearest coarser built level (use_static_level()).
					continue;
				}
				level.pool_offset = offset;
			}
			if (ready && blas_size > 0 && level.bytes <= UINT32_MAX) {
				building.push_back({ s, &level, total_clusters });
				total_clusters += level.clusters.size();
				max_clusters = MAX(max_clusters, uint32_t(level.clusters.size()));
			}
		}
	}
	if (building.is_empty()) {
		return OK;
	}
	ERR_FAIL_COND_V(!_ensure_buffer(static_level_addresses, static_level_addresses_capacity, uint64_t(total_clusters) * 8, false, "RT cluster static level addresses"), ERR_OUT_OF_MEMORY);
	ERR_FAIL_COND_V(!_ensure_buffer(static_level_records, static_level_records_capacity, uint64_t(building.size()) * caps.bottom_level_record_size, false, "RT cluster static level records"), ERR_OUT_OF_MEMORY);
	ERR_FAIL_COND_V(!_ensure_buffer(static_level_blas_addresses, static_level_blas_addresses_capacity, uint64_t(building.size()) * 8, false, "RT cluster static level BLAS addresses"), ERR_OUT_OF_MEMORY);
	const RID pool_addresses = static_pool.get_clas_address_buffer();
	const uint64_t level_addresses_base = rd->buffer_get_device_address(static_level_addresses);
	LocalVector<uint8_t> level_records;
	level_records.resize(uint64_t(building.size()) * caps.bottom_level_record_size);
	LocalVector<uint64_t> blas_destinations;
	blas_destinations.resize(building.size());
	for (uint32_t b = 0; b < building.size(); b++) {
		StaticSurface *s = building[b].surface;
		StaticLevel &level = *building[b].level;
		// Copy runs of consecutive cluster slots.
		uint32_t at = building[b].first_address;
		uint32_t i = 0;
		while (i < level.clusters.size()) {
			const uint32_t k0 = level.clusters[i];
			const uint32_t g = s->cluster_group[k0];
			const uint32_t slot0 = uint32_t(s->group_slot[g]) * STATIC_GROUP_CLUSTERS + (k0 - s->group_first_cluster[g]);
			uint32_t n = 1;
			while (i + n < level.clusters.size() && level.clusters[i + n] == k0 + n && s->cluster_group[k0 + n] == g) {
				n++;
			}
			rd->buffer_copy(pool_addresses, static_level_addresses, uint64_t(slot0) * 8, uint64_t(at) * 8, uint64_t(n) * 8);
			at += n;
			i += n;
		}
		if (level.pool_offset != UINT64_MAX) {
			// A new view RID each build, so persistent TLAS slots see the change and re-push their rows.
			const uint64_t base = rd->buffer_get_device_address(level_pool);
			ERR_FAIL_COND_V((base + level.pool_offset) % MAX(caps.cluster_alignment, 1u) != 0, ERR_BUG);
			blas_destinations[b] = base + level.pool_offset;
			level.blas = rd->blas_create_from_cluster(level_pool, level.pool_offset);
		} else {
			const uint64_t bytes = level.bytes;
			level.storage = rd->storage_buffer_create(uint32_t(bytes), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_CLUSTER_STORAGE_BIT);
			ERR_FAIL_COND_V(!level.storage.is_valid(), ERR_OUT_OF_MEMORY);
			rd->set_resource_name(level.storage, "RT cluster LOD level BLAS");
			level.bytes = bytes;
			static_bytes += bytes;
			const uint64_t base = rd->buffer_get_device_address(level.storage);
			const uint64_t offset = _rt_align_up(base, caps.cluster_alignment) - base;
			blas_destinations[b] = base + offset;
			level.blas = rd->blas_create_from_cluster(level.storage, offset);
		}
		_static_level_light_table(*s, level);
		RD::ClusterBottomLevelRecord record;
		record.cluster_count = level.clusters.size();
		record.cluster_addresses = level_addresses_base + uint64_t(building[b].first_address) * 8;
		rd->cluster_encode_bottom_level(record, level_records.ptr() + uint64_t(b) * caps.bottom_level_record_size);
	}
	rd->buffer_update(static_level_records, 0, uint32_t(level_records.size()), level_records.ptr());
	rd->buffer_update(static_level_blas_addresses, 0, uint32_t(blas_destinations.size() * 8), blas_destinations.ptr());
	RD::ClusterOperationLimits limits;
	limits.operation = RD::CLUSTER_OPERATION_BUILD_BOTTOM_LEVEL;
	limits.max_count = building.size();
	limits.max_total_clusters = total_clusters;
	limits.max_clusters_per_blas = max_clusters;
	uint64_t scratch_size = 0;
	uint64_t unused = 0;
	rd->cluster_get_build_sizes(limits, unused, scratch_size);
	ERR_FAIL_COND_V(!_ensure_buffer(scratch, scratch_capacity, scratch_size, false, "RT cluster scratch"), ERR_OUT_OF_MEMORY);
	RD::ClusterBuildInfo build;
	build.limits = limits;
	build.count = building.size();
	build.records = static_level_records;
	build.dst_addresses = static_level_blas_addresses;
	build.scratch = scratch;
	const Error err = rd->cluster_build(build);
	ERR_FAIL_COND_V(err != OK, err);
	for (const Building &b : building) {
		if (b.level->blas.is_valid()) {
			b.level->built = true;
			for (uint32_t g : b.level->groups) {
				b.surface->group_refs[g]++;
			}
		}
	}
	return OK;
}

// Hit-based streaming (docs/ideas/geometry-streaming-pool.md "Step 5a"; nvpro vk_lod_clusters, hitbased_streaming.md).

static _FORCE_INLINE_ uint32_t _rt_hit_hash(uint64_t p_key) {
	// raytracing_closest_hit_common_inc.glsl rt_geometry_hit_hash() computes the same.
	const uint32_t lo = uint32_t(p_key);
	const uint32_t hi = uint32_t(p_key >> 32);
	return ((lo >> 4) * 0x9E3779B1u) ^ (hi * 0x85EBCA77u);
}

static _FORCE_INLINE_ float _rt_hit_width(uint32_t p_inverted) {
	// rt_geometry_hit_report(): 65535 - (log2(width) + 32) * 512, clamped.
	const float q = float(65535u - (p_inverted & 0xFFFFu));
	return Math::pow(2.0f, q / 512.0f - 32.0f);
}

void RTClusters::register_streamed_geometry(uint64_t p_index_address, const RTClusterLod &p_lod) {
	if (!hit_streaming || p_index_address == 0 || p_lod.hit_template == nullptr || p_lod.hit_streaming == 0xFFFFFFFFu) {
		return;
	}
	HitRegistration *found = hit_registrations.getptr(p_index_address);
	if (found && found->source == p_lod.hit_template && found->streaming == p_lod.hit_streaming) {
		return;
	}
	HitRegistration r;
	r.index_address = p_index_address;
	r.source = p_lod.hit_template;
	r.streaming = p_lod.hit_streaming;
	hit_registrations[p_index_address] = r;
	hit_registrations_dirty = true;
}

bool RTClusters::_ensure_hit_table(RTClusterTemplate *p_template) {
	if (p_template->hit_table.is_valid()) {
		return true;
	}
	if (p_template->hit_table_failed || !p_template->has_groups || p_template->cut_rows.size() != p_template->partition.clusters.size()) {
		return false;
	}
	const uint32_t count = p_template->cut_rows.size();
	const RTClusterPartition &partition = p_template->partition;
	LocalVector<uint64_t> order; // First triangle << 32 | cluster.
	order.resize(count);
	for (uint32_t k = 0; k < count; k++) {
		order[k] = (uint64_t(partition.clusters[k].first_triangle) << 32) | k;
	}
	order.sort();
	LocalVector<uint32_t> words;
	words.resize(uint64_t(count) * 2);
	for (uint32_t i = 0; i < count; i++) {
		words[i] = uint32_t(order[i] >> 32);
		words[count + i] = p_template->cut_rows[uint32_t(order[i])].page_group;
	}
	RD *rd = RD::get_singleton();
	p_template->hit_table = rd->storage_buffer_create(words.size() * sizeof(uint32_t), Span<uint8_t>(reinterpret_cast<const uint8_t *>(words.ptr()), words.size() * sizeof(uint32_t)), 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	if (!p_template->hit_table.is_valid()) {
		p_template->hit_table_failed = true;
		return false;
	}
	rd->set_resource_name(p_template->hit_table, "RT cluster hit table");
	p_template->hit_table_address = rd->buffer_get_device_address(p_template->hit_table);
	p_template->hit_table_count = count;
	return true;
}

void RTClusters::_on_hits_read(const PackedByteArray &p_data) {
	if (singleton) {
		singleton->hit_readbacks.push_back(p_data);
	}
}

void RTClusters::_flush_hits(uint64_t p_frame) {
	if (!hit_streaming) {
		return;
	}
	RD *rd = RD::get_singleton();
	GeometryStreaming *streaming = RendererRD::MeshStorage::get_singleton()->get_geometry_streaming();
	const uint32_t frame16 = uint32_t(p_frame) & 0xFFFFu;

	// The hits of frames read back since: each entry's word, found in the ranges of the frame that wrote it.
	for (const PackedByteArray &data : hit_readbacks) {
		if (streaming == nullptr || data.size() < int64_t(HIT_HEADER_WORDS * sizeof(uint32_t))) {
			continue;
		}
		const uint32_t *w = reinterpret_cast<const uint32_t *>(data.ptr());
		const HitFrame *hf = nullptr;
		for (const HitFrame &candidate : hit_frames) {
			if (candidate.frame16 == w[HIT_FRAME] && candidate.serial == w[HIT_WORDS_SERIAL]) {
				hf = &candidate;
			}
		}
		if (hf == nullptr || hf->serial != streaming->get_words_serial()) {
			continue; // The words were laid out again since: the indices name other groups now.
		}
		const uint32_t available = uint32_t(data.size() / sizeof(uint32_t)) - HIT_HEADER_WORDS;
		const uint32_t count = MIN(w[HIT_COUNT], MIN(w[HIT_CAPACITY], available / 2));
		hit_stats.dropped += w[HIT_COUNT] > count ? w[HIT_COUNT] - count : 0;
		for (uint32_t i = 0; i < count; i++) {
			const uint32_t word = w[HIT_HEADER_WORDS + i * 2];
			const uint32_t packed = w[HIT_HEADER_WORDS + i * 2 + 1];
			// The range holding the word: the last one starting at or before it.
			uint32_t lo = 0;
			uint32_t hi = hf->ranges.size();
			while (lo < hi) {
				const uint32_t mid = (lo + hi) / 2;
				if (hf->ranges[mid].offset <= word) {
					lo = mid + 1;
				} else {
					hi = mid;
				}
			}
			if (lo == 0) {
				continue;
			}
			const HitFrame::Range &range = hf->ranges[lo - 1];
			const uint32_t group = word - range.offset;
			if (group >= range.count || !streaming->has_surface(range.streaming) || group >= streaming->get_group_count(range.streaming) ||
					streaming->get_words_offset(range.streaming) != range.offset) {
				continue;
			}
			// A width from another frame (an earlier frame's entry the slot still held): a touch only.
			const float width = (packed >> 16) == w[HIT_FRAME] ? _rt_hit_width(packed) : float(Math::INF);
			streaming->hit_group(range.streaming, group, width);
			hit_stats.entries++;
		}
	}
	hit_readbacks.clear();

	if (streaming == nullptr || !streaming->is_initialized()) {
		hit_registrations.clear();
		return;
	}

	// This frame's streamed entries, hashed by index buffer address (open addressing, half full at most).
	LocalVector<uint32_t> hash;
	uint32_t slots = 16;
	while (slots < hit_registrations.size() * 2) {
		slots *= 2;
	}
	hash.resize_initialized(slots * HIT_HASH_WORDS);
	HitFrame *hf = nullptr;
	for (HitFrame &candidate : hit_frames) {
		if (candidate.frame16 == frame16) {
			hf = &candidate;
		}
	}
	const bool first_flush = hit_frame != p_frame;
	if (first_flush || hf == nullptr || hf->serial != streaming->get_words_serial()) {
		hf = &hit_frames[p_frame % 4];
		hf->frame16 = frame16;
		hf->serial = streaming->get_words_serial();
		hf->ranges.clear();
	}
	uint32_t registered = 0;
	for (KeyValue<uint64_t, HitRegistration> &kv : hit_registrations) {
		const HitRegistration &r = kv.value;
		const uint32_t offset = streaming->get_words_offset(r.streaming);
		if (offset == GeometryStreaming::INVALID || !_ensure_hit_table(r.source)) {
			continue;
		}
		uint32_t slot = _rt_hit_hash(r.index_address) & (slots - 1);
		while (hash[slot * HIT_HASH_WORDS] != 0 || hash[slot * HIT_HASH_WORDS + 1] != 0) {
			slot = (slot + 1) & (slots - 1);
		}
		uint32_t *e = hash.ptr() + slot * HIT_HASH_WORDS;
		e[0] = uint32_t(r.index_address);
		e[1] = uint32_t(r.index_address >> 32);
		e[2] = uint32_t(r.source->hit_table_address);
		e[3] = uint32_t(r.source->hit_table_address >> 32);
		e[4] = r.source->hit_table_count;
		e[5] = offset;
		bool known = false;
		for (const HitFrame::Range &range : hf->ranges) {
			known = known || range.offset == offset;
		}
		if (!known) {
			hf->ranges.push_back({ offset, streaming->get_group_count(r.streaming), r.streaming });
		}
		registered++;
	}
	struct ByOffset {
		bool operator()(const HitFrame::Range &a, const HitFrame::Range &b) const { return a.offset < b.offset; }
	};
	hf->ranges.sort_custom<ByOffset>();
	hit_stats.registrations = registered;
	hit_registrations.clear(); // Each view's TLAS build registers its own again before its flush.
	hit_registrations_dirty = false;

	// The buffer: grown (zeroed, so stamps start over) when the words or the hash outgrow it.
	const uint32_t words_capacity = streaming->get_words_capacity();
	const uint32_t entries_offset = HIT_HEADER_WORDS;
	const uint32_t stamps_offset = entries_offset + HIT_ENTRY_CAPACITY * 2;
	const uint32_t slots_offset = stamps_offset + words_capacity;
	const uint32_t hash_offset = slots_offset + words_capacity;
	const uint32_t needed = hash_offset + slots * HIT_HASH_WORDS;
	bool fresh = false;
	if (!hit_buffer.is_valid() || words_capacity != hit_words_capacity || needed > hit_buffer_words) {
		if (hit_buffer.is_valid()) {
			rd->free_rid(hit_buffer);
		}
		hit_buffer_words = MAX(needed, hash_offset + 64 * HIT_HASH_WORDS);
		hit_words_capacity = words_capacity;
		hit_buffer = rd->storage_buffer_create(hit_buffer_words * sizeof(uint32_t));
		rd->set_resource_name(hit_buffer, "RT geometry hit feedback");
		fresh = true;
	}
	if (first_flush && !fresh && hit_frame != UINT64_MAX) {
		// Last frame's entries (recorded before this frame's reset below, so the graph orders the copy first).
		rd->buffer_get_data_async(hit_buffer, callable_mp_static(&RTClusters::_on_hits_read), 0, (HIT_HEADER_WORDS + HIT_ENTRY_CAPACITY * 2) * sizeof(uint32_t));
	}
	hit_frame = p_frame;
	uint32_t header[HIT_HEADER_WORDS] = {};
	header[HIT_COUNT] = 0;
	header[HIT_CAPACITY] = HIT_ENTRY_CAPACITY;
	header[HIT_FRAME] = frame16;
	header[HIT_HASH_MASK] = registered > 0 ? slots - 1 : 0xFFFFFFFFu;
	header[HIT_ENTRIES_OFFSET] = entries_offset;
	header[HIT_STAMPS_OFFSET] = stamps_offset;
	header[HIT_SLOTS_OFFSET] = slots_offset;
	header[HIT_HASH_OFFSET] = hash_offset;
	header[HIT_WORDS_CAPACITY] = words_capacity;
	header[HIT_WORDS_SERIAL] = hf->serial;
	if (first_flush || fresh) {
		rd->buffer_update(hit_buffer, 0, sizeof(header), header);
	} else {
		// A later view of the same frame: the entries so far stay.
		rd->buffer_update(hit_buffer, sizeof(uint32_t), sizeof(header) - sizeof(uint32_t), header + 1);
	}
	rd->buffer_update(hit_buffer, hash_offset * sizeof(uint32_t), hash.size() * sizeof(uint32_t), hash.ptr());

	if (OS::get_singleton()->has_environment("BERLENGA_GEOMETRY_STREAMING_STATS") && p_frame % 60 == 0 && first_flush) {
		print_line(vformat("GEOMETRY_HIT_STATS frame=%d registered=%d hits=%d dropped=%d", p_frame, registered, hit_stats.entries, hit_stats.dropped));
		hit_stats.entries = 0;
		hit_stats.dropped = 0;
	}
}
