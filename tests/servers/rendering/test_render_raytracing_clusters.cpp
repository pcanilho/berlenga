/**************************************************************************/
/*  test_render_raytracing_clusters.cpp                                   */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_render_raytracing_clusters)

#ifdef RD_ENABLED

#include "core/templates/hash_set.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_clusters.h"

namespace TestRenderRaytracingClusters {

// A grid of quads (two triangles, shared edges), then quad cards with four vertices each, as foliage draws them.
static void make_mesh(LocalVector<uint32_t> &r_indices, uint32_t &r_vertex_count) {
	const uint32_t side = 40;
	for (uint32_t y = 0; y < side; y++) {
		for (uint32_t x = 0; x < side; x++) {
			const uint32_t a = y * (side + 1) + x, b = a + 1, c = a + side + 1, d = c + 1;
			for (uint32_t v : { a, c, b, b, c, d }) {
				r_indices.push_back(v);
			}
		}
	}
	uint32_t base = (side + 1) * (side + 1);
	for (uint32_t card = 0; card < 300; card++, base += 4) {
		for (uint32_t v : { 0u, 1u, 2u, 2u, 1u, 3u }) {
			r_indices.push_back(base + v);
		}
	}
	r_vertex_count = base;
}

static void check_partition(const LocalVector<uint32_t> &p_indices, uint32_t p_vertex_count, bool p_32_bit, uint32_t p_max_triangles, uint32_t p_max_vertices) {
	const uint32_t triangles = p_indices.size() / 3;
	LocalVector<uint16_t> indices16;
	for (uint32_t i : p_indices) {
		indices16.push_back(uint16_t(i));
	}
	const uint8_t *data = p_32_bit ? reinterpret_cast<const uint8_t *>(p_indices.ptr()) : reinterpret_cast<const uint8_t *>(indices16.ptr());
	const RTClusterPartition partition = rt_partition_clusters(data, p_32_bit, triangles, p_vertex_count, p_max_triangles, p_max_vertices);
	REQUIRE(!partition.clusters.is_empty());

	// Consecutive runs covering every triangle once, in mesh order, within the limits, with exact unique counts.
	uint32_t next = 0;
	uint64_t total_vertices = 0;
	for (const RTClusterPartition::Cluster &cluster : partition.clusters) {
		CHECK(cluster.first_triangle == next);
		CHECK(cluster.triangle_count > 0);
		CHECK(cluster.triangle_count <= p_max_triangles);
		CHECK(cluster.vertex_count <= p_max_vertices);
		HashSet<uint32_t> unique;
		for (uint32_t t = cluster.first_triangle; t < cluster.first_triangle + cluster.triangle_count; t++) {
			for (uint32_t c = 0; c < 3; c++) {
				unique.insert(p_indices[t * 3 + c]);
			}
		}
		CHECK(cluster.vertex_count == unique.size());
		CHECK(cluster.triangle_count <= partition.max_triangles);
		CHECK(cluster.vertex_count <= partition.max_vertices);
		total_vertices += cluster.vertex_count;
		next += cluster.triangle_count;
	}
	CHECK(next == triangles);
	CHECK(partition.total_vertices == total_vertices);
	// Greedy: every cluster but the last was closed by a limit.
	for (uint32_t k = 0; k + 1 < partition.clusters.size(); k++) {
		const RTClusterPartition::Cluster &cluster = partition.clusters[k];
		if (cluster.triangle_count == p_max_triangles) {
			continue;
		}
		const uint32_t t = cluster.first_triangle + cluster.triangle_count;
		HashSet<uint32_t> unique;
		for (uint32_t u = cluster.first_triangle; u <= t; u++) {
			for (uint32_t c = 0; c < 3; c++) {
				unique.insert(p_indices[u * 3 + c]);
			}
		}
		CHECK(unique.size() > p_max_vertices);
	}
}

TEST_CASE("[RenderRaytracing][Clusters] Partitions cover the mesh in order within the limits") {
	LocalVector<uint32_t> indices;
	uint32_t vertex_count = 0;
	make_mesh(indices, vertex_count);
	check_partition(indices, vertex_count, true, 128, 256);
	check_partition(indices, vertex_count, false, 128, 256);
	check_partition(indices, vertex_count, true, 64, 64);
	check_partition(indices, vertex_count, true, 256, 3);
}

TEST_CASE("[RenderRaytracing][Clusters] Out-of-range indices and degenerate limits give no clusters") {
	LocalVector<uint32_t> indices = { 0, 1, 2, 2, 1, 7 };
	CHECK(rt_partition_clusters(reinterpret_cast<const uint8_t *>(indices.ptr()), true, 2, 4, 128, 256).clusters.is_empty());
	CHECK(rt_partition_clusters(reinterpret_cast<const uint8_t *>(indices.ptr()), true, 2, 8, 0, 256).clusters.is_empty());
	CHECK(rt_partition_clusters(reinterpret_cast<const uint8_t *>(indices.ptr()), true, 2, 8, 128, 2).clusters.is_empty());
	// A triangle repeating a vertex counts it once.
	LocalVector<uint32_t> degenerate = { 0, 0, 1 };
	const RTClusterPartition partition = rt_partition_clusters(reinterpret_cast<const uint8_t *>(degenerate.ptr()), true, 1, 2, 128, 256);
	REQUIRE(partition.clusters.size() == 1);
	CHECK(partition.clusters[0].vertex_count == 2);
}

} // namespace TestRenderRaytracingClusters

#endif // RD_ENABLED
