/**************************************************************************/
/*  test_cluster_order.cpp                                                */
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

TEST_FORCE_LINK(test_cluster_order)

#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "scene/resources/mesh.h"
#include "scene/resources/surface_tool.h"
#include "servers/rendering/storage/cluster_order.h"

namespace TestClusterOrder {

static void make_grid(int p_side, PackedVector3Array &r_vertices, PackedInt32Array &r_indices) {
	for (int y = 0; y <= p_side; y++) {
		for (int x = 0; x <= p_side; x++) {
			r_vertices.push_back(Vector3(x, Math::sin(x * 0.2) * Math::cos(y * 0.3), y));
		}
	}
	for (int y = 0; y < p_side; y++) {
		for (int x = 0; x < p_side; x++) {
			const int a = y * (p_side + 1) + x;
			const int c = a + p_side + 1;
			for (const int i : { a, a + 1, c, a + 1, c + 1, c }) {
				r_indices.push_back(i);
			}
		}
	}
}

// Every triangle by its corners in winding order from the lowest, with how often it comes.
static HashMap<Vector3i, int> count_triangles(const PackedInt32Array &p_indices) {
	HashMap<Vector3i, int> counts;
	for (int64_t i = 0; i + 2 < p_indices.size(); i += 3) {
		uint32_t t[3] = { uint32_t(p_indices[i]), uint32_t(p_indices[i + 1]), uint32_t(p_indices[i + 2]) };
		if (!ClusterOrder::is_degenerate(t)) {
			ClusterOrder::mark(t, true);
		}
		counts[Vector3i(t[0], t[1], t[2])]++;
	}
	return counts;
}

static bool read_order(const PackedInt32Array &p_indices, int p_vertex_count, LocalVector<uint32_t> &r_starts) {
	return ClusterOrder::read((const uint32_t *)p_indices.ptr(), p_indices.size() / 3, p_vertex_count, r_starts);
}

TEST_CASE("[ClusterOrder] Ordered arrays keep their triangles and say where the clusters start") {
	if (!SurfaceTool::cluster_order_func) {
		return; // Built without meshoptimizer.
	}
	PackedVector3Array vertices;
	PackedInt32Array indices;
	make_grid(80, vertices, indices);
	for (const int i : { 5, 5, 6, 7, 8, 7 }) {
		indices.insert(300, i); // Degenerate triangles in between.
	}
	const PackedInt32Array small = indices.slice(0, 300);
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Dictionary lods;
	lods[0.5] = indices;
	lods[1.0] = small;
	SurfaceTool::order_arrays_for_clusters(arrays, lods);

	const PackedInt32Array ordered = arrays[Mesh::ARRAY_INDEX];
	REQUIRE(ordered.size() == indices.size());
	const HashMap<Vector3i, int> before = count_triangles(indices);
	const HashMap<Vector3i, int> after = count_triangles(ordered);
	CHECK(before.size() == after.size());
	bool same = true;
	for (const KeyValue<Vector3i, int> &kv : before) {
		same = same && after.has(kv.key) && after[kv.key] == kv.value;
	}
	CHECK(same);

	LocalVector<uint32_t> starts;
	REQUIRE(read_order(ordered, vertices.size(), starts));
	CHECK(starts[0] == 0);
	CHECK(starts[starts.size() - 1] == uint32_t(indices.size() / 3 - 2)); // The two degenerate ones are last.
	bool within = true;
	for (uint32_t c = 0; c + 1 < starts.size(); c++) {
		within = within && starts[c + 1] > starts[c] && starts[c + 1] - starts[c] <= ClusterOrder::MAX_TRIANGLES;
	}
	CHECK(within);
	CHECK((indices.size() / 3) / starts.size() > 60); // Well filled.

	CHECK(PackedInt32Array(lods[0.5]) == ordered); // The same level gives the same order.
	CHECK(PackedInt32Array(lods[1.0]) == small); // Too small for clusters: untouched.

	// A rigged surface draws whole, so it keeps the order made for the vertex cache.
	PackedInt32Array bones;
	PackedFloat32Array weights;
	bones.resize_initialized(vertices.size() * 4);
	weights.resize_initialized(vertices.size() * 4);
	arrays[Mesh::ARRAY_BONES] = bones;
	arrays[Mesh::ARRAY_WEIGHTS] = weights;
	arrays[Mesh::ARRAY_INDEX] = indices;
	lods.clear();
	SurfaceTool::order_arrays_for_clusters(arrays, lods);
	CHECK(PackedInt32Array(arrays[Mesh::ARRAY_INDEX]) == indices);
}

TEST_CASE("[ClusterOrder] Any other order is told apart") {
	PackedVector3Array vertices;
	PackedInt32Array indices;
	make_grid(80, vertices, indices);
	LocalVector<uint32_t> starts;
	CHECK_FALSE(read_order(indices, vertices.size(), starts));

	PackedInt32Array never = indices;
	for (int64_t i = 0; i < never.size(); i += 3) {
		ClusterOrder::mark((uint32_t *)never.ptrw() + i, false);
	}
	CHECK_FALSE(read_order(never, vertices.size(), starts));

	if (!SurfaceTool::cluster_order_func) {
		return;
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Dictionary lods;
	SurfaceTool::order_arrays_for_clusters(arrays, lods);
	PackedInt32Array renumbered = arrays[Mesh::ARRAY_INDEX];
	CHECK_FALSE(read_order(renumbered, vertices.size() / 2, starts)); // Indices past the vertices.
	for (int32_t &i : renumbered) {
		i = vertices.size() - 1 - i;
	}
	CHECK_FALSE(read_order(renumbered, vertices.size(), starts));
}

} // namespace TestClusterOrder
