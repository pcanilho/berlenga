/**************************************************************************/
/*  geometry_page_builder.h                                               */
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

#include "core/templates/local_vector.h"
#include "core/templates/vector.h"
#include "core/typedefs.h"

// Self-contained geometry pages of a cluster LOD hierarchy (docs/ideas/geometry-streaming-pool.md, step 1): the
// groups of one surface packed into fixed-size pages, a group never across two, each cluster with its own vertices and
// 8-bit local indices, so a page in the pool needs nothing else of the mesh (no full vertex or index buffer).
//
// Page layout, every section 16-byte aligned, offsets from the page start:
//   PageHeader
//   PageGroup[group_count]
//   PageCluster[cluster_count]
//   per vertex stream s: page vertex count * stream_strides[s] bytes (vertex v of the page at v * stride)
//   indices: per cluster triangle_count * 3 bytes, local to the cluster's first vertex
// The streams are the surface's own vertex streams with their own formats (position, normal/tangent, attributes),
// copied byte for byte, so a page reads back exactly what the mesh held.
class GeometryPageBuilder {
public:
	static constexpr uint32_t MAGIC = 0x50474542; // "BEGP"
	static constexpr uint32_t VERSION = 2; // 2: clusters carry their bounds (sphere and normal cone) for culling.
	static constexpr uint32_t MAX_STREAMS = 4;
	static constexpr uint32_t MAX_CLUSTER_VERTICES = 256;
	static constexpr uint32_t MAX_CLUSTER_TRIANGLES = 256;

	struct PageHeader {
		uint32_t magic = MAGIC;
		uint32_t version = VERSION;
		uint32_t group_count = 0;
		uint32_t cluster_count = 0;
		uint32_t vertex_count = 0;
		uint32_t stream_count = 0;
		uint32_t groups_offset = 0;
		uint32_t clusters_offset = 0;
		uint32_t stream_offsets[MAX_STREAMS] = {};
		uint32_t stream_strides[MAX_STREAMS] = {};
		uint32_t indices_offset = 0;
		uint32_t size = 0; // Bytes used.
		uint32_t pad[2] = {};
	};
	static_assert(sizeof(PageHeader) == 80);

	struct PageGroup {
		uint32_t group = 0; // Index in the surface's hierarchy.
		uint32_t first_cluster = 0; // In the page.
		uint32_t cluster_count = 0;
		uint32_t pad = 0;
	};
	static_assert(sizeof(PageGroup) == 16);

	// The mesh stage's culling reads center/radius and the cone (meshopt_computeClusterBounds over the positions the
	// page holds, dilated ones included; vk_lod_clusters and Nanite cull streamed clusters by the same bounds).
	// cone_cutoff 127: no cone (never culled by facing); radius < 0: no bounds (never culled).
	struct PageCluster {
		uint32_t source_cluster = 0; // Index in the surface's hierarchy table.
		uint32_t index_offset = 0; // Bytes from the page start.
		uint16_t first_vertex = 0; // In the page.
		uint8_t vertex_count_minus_one = 0;
		uint8_t triangle_count_minus_one = 0;
		int8_t cone_axis[3] = {};
		int8_t cone_cutoff = 127;
		float center[3] = {};
		float radius = -1.0f;

		uint32_t vertex_count() const { return uint32_t(vertex_count_minus_one) + 1; }
		uint32_t triangle_count() const { return uint32_t(triangle_count_minus_one) + 1; }
	};
	static_assert(sizeof(PageCluster) == 32);

	struct Stream {
		const uint8_t *data = nullptr;
		uint32_t stride = 0;
	};

	struct Input {
		uint32_t page_size = 128 * 1024;
		uint32_t vertex_count = 0; // Of the streams.
		LocalVector<Stream> streams;
		// Clusters: triangle list indices into the streams, cluster i is triangles
		// [cluster_first_index[i], cluster_first_index[i] + cluster_index_count[i]) of indices.
		const uint32_t *indices = nullptr;
		LocalVector<uint32_t> cluster_first_index;
		LocalVector<uint32_t> cluster_index_count;
		// Groups in packing order (coarse to fine, then by position), each a run of clusters.
		LocalVector<uint32_t> group_first_cluster;
		LocalVector<uint32_t> group_cluster_count;
		// The groups each group depends on (coarser groups holding clusters simplified from it); a group with none
		// is a root group, packed into root pages. Group g's are group_parents[group_parent_offsets[g] ..
		// group_parent_offsets[g + 1]).
		LocalVector<uint32_t> group_parent_offsets;
		LocalVector<uint32_t> group_parents;
		// Per-cluster positions (optional, empty = none): foliage hierarchies dilate open borders per cluster
		// (meshoptimizer clodBuild simplify_dilate_borders), so a cluster's positions differ from the shared vertex
		// buffer while every other attribute stays shared, as Nanite stores per-cluster vertices. When
		// cluster_position_first[c] is not INVALID_POSITIONS, cluster c's positions are override_positions[3 *
		// (cluster_position_first[c] + i) ...] for its i-th local vertex, local vertices numbered in first use by its
		// indices; they replace stream position_stream, which must be float3 (stride 12).
		static constexpr uint32_t INVALID_POSITIONS = 0xFFFFFFFFu;
		uint32_t position_stream = 0;
		LocalVector<uint32_t> cluster_position_first;
		const float *override_positions = nullptr;
		uint32_t override_position_count = 0; // float3s in override_positions.
	};

	struct Output {
		LocalVector<Vector<uint8_t>> root_pages; // Always resident, outside the pool.
		LocalVector<Vector<uint8_t>> pages; // Streamed: page i, parents (streamed page indices) below.
		LocalVector<uint32_t> page_parent_offsets; // pages.size() + 1 entries.
		LocalVector<uint32_t> page_parents;
		// Per group: page index (streamed or root, by group_is_root), for mesh_surface_get_cluster_groups.
		LocalVector<uint32_t> group_page;
		LocalVector<uint8_t> group_is_root;
	};

	// The bytes a group takes in a page (its groups, clusters, vertices and indices), or 0 when a cluster breaks the
	// limits. Vertices are counted per cluster (a vertex shared by two clusters is stored twice).
	static uint32_t group_bytes(const Input &p_input, uint32_t p_group);
	static Error build(const Input &p_input, Output &r_output);

	// Rebuilds a page cluster's triangles as indices into the page's vertices (tests, debug views).
	static bool read_cluster(const uint8_t *p_page, uint32_t p_page_size, uint32_t p_cluster, LocalVector<uint32_t> &r_page_vertex_indices);
};
