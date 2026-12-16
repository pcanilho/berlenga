/**************************************************************************/
/*  render_raytracing_clusters.h                                          */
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

#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/variant/variant.h"
#include "servers/rendering/renderer_rd/storage_rd/clas_pool.h"

// Cluster acceleration structures (RTX Mega Geometry; docs/ideas/mega-geometry.md), with
// rendering/pathtracing/cluster_acceleration_structures on a device that has VK_NV_cluster_acceleration_structure.
//
// The setting is read every frame; switched off, animated surfaces go back to classic BLASes.
//
// An animated surface (a capture, a skinned mesh, a captured MultiMesh merge) is traced from a cluster BLAS rebuilt
// every frame instead of a BLAS refitted when the update budget allows. Each mesh surface gets one cluster template
// per run of up to 128 triangles, in mesh order, built once from its indices; every frame each animated copy
// instantiates its templates on its current positions (CLAS) and one command builds every copy's cluster BLAS from
// them. Both are cheap enough to do for all animated geometry each frame (the DXR preview's 788 ms rebuild became
// 3.11 ms), so nothing is held stale.
//
// A cluster's ID is its first triangle's index in the surface, and copy r of a merge adds r times the surface's
// triangle count: gl_PrimitiveID + gl_ClusterIDNV is the triangle's index in the geometry, as for a plain BLAS, so
// hit shading reads RT_GeometryData unchanged (RT_CLUSTERS in raytracing_inc.glsl).

// Runs of consecutive triangles of an indexed mesh, each within the vertex and triangle limits.
struct RTClusterPartition {
	struct Cluster {
		uint32_t first_triangle = 0;
		uint32_t triangle_count = 0;
		uint32_t vertex_count = 0; // Unique vertices.
	};
	LocalVector<Cluster> clusters;
	uint32_t max_triangles = 0; // Largest cluster's.
	uint32_t max_vertices = 0;
	uint64_t total_vertices = 0; // Sum of the clusters' unique vertices.
};

// Empty when an index is out of range or the limits can't hold a triangle.
RTClusterPartition rt_partition_clusters(const uint8_t *p_indices, bool p_32_bit, uint32_t p_triangle_count, uint32_t p_vertex_count, uint32_t p_max_triangles, uint32_t p_max_vertices);

struct RTClusterTemplate;
struct RTClusterInstance;

// An opacity micromap of a surface's LOD 0 triangles (render_raytracing_omm.cpp) for its cluster templates: one int32
// index per triangle in mesh order, so cluster c reads the index buffer at its first triangle.
struct RTClusterOmm {
	uint64_t serial = 0; // RTOmmEntry::serial; a micromap is never rebuilt under one.
	RID micromap;
	RID index_buffer;
};

// Cluster LOD (docs/ideas/cluster-lod-streaming.md): a captured copy of a surface with a cluster LOD hierarchy
// (MeshStorage::mesh_surface_get_cluster_dag) instantiates only the clusters of its cut, chosen on the CPU every frame
// as Nanite and RTX Mega Geometry choose them: a cluster is traced when its own group's simplification error is too
// large to see past and the group it was simplified from (if any) is not. A group's error e (mesh units, times the
// instance's largest scale) at distance d from the camera (to the group's bounding sphere) is acceptable while
// e / d <= threshold (orthographic: e <= threshold); threshold = 2 * pixel_error / (height * projection[1][1]).
struct RTClusterLodView {
	Vector3 camera;
	float threshold = 0.0f; // 0: no cut.
	float z_near = 0.05f;
	bool orthogonal = false;
};

struct RTClusterLod {
	const RTClusterLodView *view = nullptr;
	Transform3D transform; // Object to world.
	// Out, when the copy traces the hierarchy: its index buffer (cluster IDs and primitive IDs index its triangles, so
	// hit shading must read this buffer's triangles), its index count, and its full-detail triangles (at its start).
	RID dag_index_buffer;
	uint32_t dag_index_count = 0;
	uint32_t dag_full_triangles = 0;
};

class RTClusters {
	static RTClusters *singleton;

	bool enabled = false; // The device has clusters and nothing failed.
	bool setting_on = false; // rendering/pathtracing/cluster_acceleration_structures, read once a frame.
	uint64_t setting_frame = UINT64_MAX;
	bool _active();
	bool allow_omm = false; // Templates may carry opacity micromaps (rendering/pathtracing/opacity_micromaps).
	uint32_t max_cluster_triangles = 128;
	uint32_t max_cluster_vertices = 256;

	// By the index buffer RID of the surface's LOD level, mixed with the micromap's serial for a template set that carries one.
	HashMap<uint64_t, RTClusterTemplate *> templates;
	LocalVector<RTClusterTemplate *> dead_templates; // Their micromap went: freed once no copy uses them.
	HashMap<uint64_t, RTClusterTemplate *> pending_reads; // By readback ticket.
	struct Readback {
		uint64_t ticket = 0;
		PackedByteArray data;
	};
	LocalVector<Readback> readbacks;
	uint64_t next_ticket = 1;
	uint32_t reads_this_frame = 0;
	uint64_t reads_frame = UINT64_MAX;

	LocalVector<RTClusterInstance *> instances;
	uint64_t next_serial = 1;

	// The last flush's layout: the instances it built, with their serials.
	LocalVector<RTClusterInstance *> built;
	LocalVector<uint64_t> built_serials;
	uint64_t built_frame = UINT64_MAX;
	uint32_t built_clusters = 0;

	struct Chunk {
		uint32_t first_record = 0;
		uint32_t record_count = 0;
		uint32_t max_cluster_triangles = 0;
		uint32_t max_cluster_vertices = 0;
		uint64_t total_triangles = 0;
		uint64_t total_vertices = 0;
		RID storage; // Implicit block, grow-only.
		uint64_t capacity = 0;
	};
	LocalVector<Chunk> chunks;
	uint32_t blas_max_clusters = 0;
	// Cluster LOD budget (rendering/pathtracing/cluster_lod_budget_mb), as RTX Mega Geometry's ClusterLOD sample adapts
	// it: above 85% of the budget the cut's error threshold grows 2% a flush, below 70% it shrinks back to 1.
	float lod_error_scale = 1.0f;
	void _adapt_lod_budget();

	// Grow-only build inputs.
	RID instantiate_records;
	uint64_t instantiate_records_capacity = 0;
	RID clas_addresses; // Written by the instantiations, read by the BLAS builds.
	uint64_t clas_addresses_capacity = 0;
	RID blas_records;
	uint64_t blas_records_capacity = 0;
	RID blas_addresses;
	uint64_t blas_addresses_capacity = 0;
	RID scratch;
	uint64_t scratch_capacity = 0;

	struct Stats {
		uint32_t templates = 0;
		uint32_t instances = 0;
		uint32_t clusters = 0;
		uint32_t lod_clusters = 0;
		uint64_t clas_needed = 0; // The last layout's CLAS bytes (clas_bytes is the grow-only capacity).
		uint64_t clas_bytes = 0;
		uint64_t blas_bytes = 0;
		uint64_t template_bytes = 0;
	} stats;

	// Cached cluster LOD levels of static copies (rendering/pathtracing/cluster_lod_static; vk_lod_clusters'
	// blas_caching): a level is a fixed cut of a surface's hierarchy; its clusters' CLAS live in a persistent pool
	// (ClasPool: built into scratch, moved in by the pool), one page group (MeshStorage::ClusterPages) a pool group, so
	// levels that share clusters share their CLAS; each level is one cluster BLAS over its clusters' pool addresses,
	// built once and kept while copies use it.
	static constexpr uint32_t STATIC_GROUP_CLUSTERS = 32; // Cluster slots a pool group gets; bigger groups can't use the pool.
	static constexpr uint32_t STATIC_MAX_LEVELS = 8;
	struct StaticLevel {
		float threshold = -1.0f;
		LocalVector<uint32_t> clusters; // Hierarchy clusters of the cut, in table order.
		LocalVector<uint32_t> groups; // Page groups they are in.
		RID storage;
		uint64_t bytes = 0;
		RID blas;
		uint64_t used_frame = 0;
		bool built = false;
	};
	struct StaticSurface {
		RTClusterTemplate *source = nullptr; // A ref held.
		uint64_t vertex_address = 0;
		uint32_t vertex_stride = 0;
		LocalVector<uint32_t> group_first_cluster;
		LocalVector<uint32_t> group_cluster_count;
		LocalVector<uint32_t> cluster_group;
		LocalVector<int32_t> group_slot; // Pool group slot, -1: not in the pool.
		LocalVector<uint32_t> group_refs; // Built levels using the group.
		LocalVector<uint8_t> group_resident;
		StaticLevel levels[STATIC_MAX_LEVELS];
		uint64_t used_frame = 0;
	};
	HashMap<uint64_t, StaticSurface *> static_surfaces; // By the hierarchy template's key.
	ClasPool static_pool;
	bool static_pool_failed = false;
	LocalVector<uint32_t> static_free_slots;
	LocalVector<uint32_t> static_unloads; // Slots freed since the last flush, for its pool update.
	uint32_t static_slot_count = 0;
	RID static_records; // Instantiate records of this update's loads.
	uint64_t static_records_capacity = 0;
	RID static_built_addresses; // Where the loads' CLAS were built (scratch), and their sizes.
	uint64_t static_built_addresses_capacity = 0;
	RID static_built_sizes;
	uint64_t static_built_sizes_capacity = 0;
	RID static_staging; // Implicit destinations of the loads' CLAS, until the pool moves them.
	uint64_t static_staging_capacity = 0;
	RID static_level_addresses; // Per level being built: its clusters' pool addresses, gathered.
	uint64_t static_level_addresses_capacity = 0;
	RID static_level_records;
	uint64_t static_level_records_capacity = 0;
	RID static_level_blas_addresses;
	uint64_t static_level_blas_addresses_capacity = 0;
	uint64_t static_bytes = 0;
	bool _static_pool_ready();
	void _static_free_level(StaticSurface &r_surface, StaticLevel &r_level);
	void _static_free_surface(StaticSurface *p_surface);
	Error _flush_static(uint64_t p_frame);

	static void _on_indices_read(const PackedByteArray &p_data, uint64_t p_ticket);
	void _request_template(RTClusterTemplate *p_template, RID p_index_buffer, uint32_t p_index_bytes);
	RTClusterTemplate *_dag_template(void *p_mesh_surface, uint32_t p_vertex_count, uint64_t p_frame, bool p_create);
	bool _partition_dag(RTClusterTemplate *p_template, const uint8_t *p_indices);
	void _cut(RTClusterInstance *p_instance, const RTClusterLod &p_lod, uint32_t p_streaming);
	void _process_readbacks();
	Error _build_templates();
	bool _ensure_buffer(RID &r_buffer, uint64_t &r_capacity, uint64_t p_size, bool p_cluster_storage, const char *p_name);
	Error _layout(uint64_t p_frame);
	Error _flush();
	void _release_template(RTClusterTemplate *p_template);
	void _evict_templates(uint64_t p_frame);

public:
	static RTClusters *get_singleton() { return singleton; }
	// The device has clusters: hit shaders and ray queries that may meet a cluster BLAS need shader_defines()
	// (RT_CLUSTERS), and ray tracing pipelines allow clusters, whatever the setting says now.
	static bool is_supported();
	static String shader_defines();

	void initialize(); // Reads the setting and the device's capabilities.
	void finalize();
	bool is_enabled() const { return enabled; }

	// True when the templates of the surface's LOD level are built, so its animated copies can trace clusters.
	// Lookup only.
	bool is_ready(void *p_mesh_surface, uint32_t p_lod = 0);

	// The BLAS to trace for this frame's copies of p_mesh_surface at LOD level p_lod (each level's index buffer gets
	// its own templates): p_replicas copies, copy r's float3 positions at
	// p_vertices + r * p_vertex_count * 12. Rebuilt by the next flush(), which must run before the TLAS build; valid
	// until the next frame's flush. RID() while the templates are not built or the surface can't use clusters:
	// trace a plain BLAS. r_instance is created on first use and keeps its storage for later frames.
	// p_omm: the surface's opacity micromap (LOD 0 only), built in an earlier frame; its own template set traces it.
	// p_cluster_lod: a single copy (p_replicas 1, no micromap) of a surface with a cluster LOD hierarchy traces the cut
	// of that hierarchy for its view (rendering/pathtracing/cluster_lod) once the hierarchy's templates are built,
	// and says so in its out fields; p_lod is then ignored.
	RID use(RTClusterInstance *&r_instance, void *p_mesh_surface, uint32_t p_lod, RID p_vertices, uint32_t p_vertex_count, uint32_t p_replicas, const RTClusterOmm *p_omm = nullptr, RTClusterLod *p_cluster_lod = nullptr);
	// A static copy's cached level (see StaticSurface): the cluster BLAS of the cut of p_mesh_surface's hierarchy at
	// p_threshold (mesh units: the clusters whose own group's error is past it and whose refined error is not), slot
	// p_level of at most STATIC_MAX_LEVELS. p_vertices: the mesh's float3 positions (device address, build input) at
	// p_vertex_offset with p_vertex_stride. RID() until the flush that loads its groups and builds it (trace the plain
	// path meanwhile); then valid until it goes unused for 120 frames. Ask every frame it is used.
	// r_lod gets the hierarchy's index buffer and full-detail triangles (hit shading reads the hierarchy's triangles).
	// r_pending: RID() for now, but it is on its way (else the surface can't use the pool: trace plain levels).
	RID use_static_level(void *p_mesh_surface, RID p_vertices, uint32_t p_vertex_offset, uint32_t p_vertex_stride, uint32_t p_level, float p_threshold, RTClusterLod &r_lod, bool &r_pending);
	// Whether templates still reference the micromap of p_serial (it must outlive them).
	bool is_micromap_used(uint64_t p_serial) const;
	// The micromap of p_serial is going: its templates stop being handed out, and are freed once unused.
	void forget_micromap(uint64_t p_serial);
	// Frees the copy's cluster BLAS (and the RID use() returned) and sets r_instance to null.
	void release(RTClusterInstance *&r_instance);
	static void release_static(RTClusterInstance *&r_instance);

	// Builds the templates whose indices arrived and every cluster BLAS used this frame. Call with no list active.
	Error flush();

	uint32_t get_instance_count() const { return stats.instances; }
	uint32_t get_cluster_count() const { return stats.clusters; }
	uint32_t get_lod_cut_clusters() const { return stats.lod_clusters; } // Clusters the cuts picked in the last flush.
	float get_lod_error_scale() const { return lod_error_scale; }
	uint64_t get_memory_bytes() const { return stats.clas_bytes + stats.blas_bytes + stats.template_bytes + static_bytes; }
};
