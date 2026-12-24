/**************************************************************************/
/*  test_cluster_pack.cpp                                                 */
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

TEST_FORCE_LINK(test_cluster_pack)

#include "core/math/random_pcg.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/storage_rd/cluster_pack.h"

#include <cfloat>

namespace TestClusterPack {

// A cluster table row (MeshStorage::CLUSTER_ROW_SIZE).
struct Row {
	float sphere[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
	float cone[4] = { 0.0f, 0.6f, 0.8f, 0.5f };
	float apex[4] = {};
	uint32_t range[4] = {};
	float own[4] = {};
	float finer[4] = {};
	float errors[4] = { FLT_MAX, -1.0f, 0.0f, 0.0f };
};
static_assert(sizeof(Row) == 112);

template <typename T>
static Vector<uint8_t> _bytes(const LocalVector<T> &p_from) {
	Vector<uint8_t> out;
	out.resize(p_from.size() * sizeof(T));
	memcpy(out.ptrw(), p_from.ptr(), out.size());
	return out;
}

// The triangles sorted, each as it is (its corners' order counts).
static Vector<String> _triangles(const uint32_t *p_indices, uint32_t p_corners) {
	Vector<String> out;
	for (uint32_t t = 0; t < p_corners; t += 3) {
		out.push_back(vformat("%d %d %d", p_indices[t], p_indices[t + 1], p_indices[t + 2]));
	}
	out.sort();
	return out;
}

TEST_CASE("[ClusterPack] Every cluster comes back with the same triangles") {
	RandomPCG random(7);
	LocalVector<Row> table;
	LocalVector<uint32_t> indices;
	// A grid, leaves of eight triangles, vertices from all over (32 bits apart), one triangle, one vertex.
	for (uint32_t kind = 0; kind < 5; kind++) {
		for (uint32_t triangles : { 1u, 10u, 11u, 32u, 33u, 64u, 84u, 127u, 128u }) {
			Row row;
			row.range[0] = indices.size();
			row.range[1] = triangles * 3;
			for (uint32_t t = 0; t < triangles; t++) {
				const uint32_t at = 5000 + t / 2 % 8 + t / 16 * 9;
				const uint32_t leaf = 90000 + t / 8 * 8;
				const uint32_t corners[5][3] = {
					{ at + (t & 1), at + 9, at + 1 + (t & 1) * 9 },
					{ leaf, leaf + 1 + t % 6, leaf + 2 + t % 6 },
					{ random.rand() % 80 * 53687091u, random.rand() % 80 * 53687091u, 0xFFFFFFFEu },
					{ 7, 8, 9 },
					{ 3, 3, 3 },
				};
				for (uint32_t k = 0; k < 3; k++) {
					indices.push_back(corners[kind][k]);
				}
			}
			table.push_back(row);
		}
	}
	const Vector<uint8_t> pack = ClusterPack::encode(_bytes(table), table.size(), _bytes(indices), false);
	REQUIRE(pack.size() > 0);
	const uint32_t *words = reinterpret_cast<const uint32_t *>(pack.ptr());
	CHECK(words[0] == table.size());
	CHECK(words[2] == 1); // All in one group.
	CHECK(words[3] * sizeof(uint32_t) == uint64_t(pack.size()));
	for (uint32_t c = 0; c < table.size(); c++) {
		const Vector<uint32_t> back = ClusterPack::decode(pack, c);
		REQUIRE(uint32_t(back.size()) == table[c].range[1]);
		CHECK(_triangles(back.ptr(), back.size()) == _triangles(indices.ptr() + table[c].range[0], back.size()));
	}
}

TEST_CASE("[ClusterPack] 16-bit indices, shared groups and the cone") {
	LocalVector<uint16_t> indices;
	LocalVector<Row> table;
	for (uint32_t c = 0; c < 4; c++) {
		Row row;
		row.range[0] = indices.size();
		row.range[1] = 3;
		for (uint32_t k = 0; k < 3; k++) {
			indices.push_back(uint16_t(65000 + c + k));
		}
		row.errors[0] = c < 2 ? 0.5f : FLT_MAX;
		row.errors[1] = c < 2 ? -1.0f : 0.5f;
		table.push_back(row);
	}
	const Vector<uint8_t> pack = ClusterPack::encode(_bytes(table), table.size(), _bytes(indices), true);
	REQUIRE(pack.size() > 0);
	const uint32_t *words = reinterpret_cast<const uint32_t *>(pack.ptr());
	CHECK(words[2] == 2); // The finer two's group is what the coarser two came from.
	const uint32_t *fine = words + ClusterPack::HEADER_WORDS;
	const uint32_t *coarse = fine + 2 * ClusterPack::ROW_WORDS;
	CHECK(fine[8] == ClusterPack::NO_GROUP);
	CHECK(coarse[8] == fine[7]);
	CHECK(ClusterPack::decode(pack, 3) == Vector<uint32_t>({ 65003, 65004, 65005 }));
	const int cutoff = int(fine[4]) >> 24;
	CHECK(cutoff / 127.0f >= 0.5f); // Never leaves out more than the exact cone.
	CHECK(cutoff / 127.0f < 0.53f);
}

TEST_CASE("[ClusterPack] Rows for plain indices") {
	LocalVector<Row> table;
	for (uint32_t c = 0; c < 3; c++) {
		Row row;
		row.range[0] = c * 384;
		row.range[1] = c == 2 ? 3 : 384;
		const float edges[3] = { 0.1f, 0.0f, 123.456f };
		memcpy(&row.range[2], &edges[c], sizeof(float));
		table.push_back(row);
	}
	const Vector<uint8_t> pack = ClusterPack::encode_rows(_bytes(table), table.size());
	REQUIRE(uint64_t(pack.size()) == (ClusterPack::HEADER_WORDS + 3 * ClusterPack::ROW_WORDS + ClusterPack::GROUP_WORDS) * sizeof(uint32_t));
	const uint32_t *words = reinterpret_cast<const uint32_t *>(pack.ptr());
	CHECK(words[0] == 3);
	CHECK(words[1] == ClusterPack::HEADER_WORDS + 3 * ClusterPack::ROW_WORDS);
	for (uint32_t c = 0; c < 3; c++) {
		const uint32_t *row = words + ClusterPack::HEADER_WORDS + c * ClusterPack::ROW_WORDS;
		CHECK(row[5] == table[c].range[0]);
		CHECK(((row[6] & 0xFFFF) + 1) * 3 == table[c].range[1]);
		float edge;
		memcpy(&edge, &table[c].range[2], sizeof(float));
		const float stored = Math::half_to_float(uint16_t(row[6] >> 16));
		CHECK(stored >= edge); // The software rasterizer's split never takes it for smaller.
		CHECK(stored <= edge * 1.002f);
	}
}

TEST_CASE("[ClusterPack] A cluster over the limits is refused") {
	LocalVector<uint32_t> indices;
	for (uint32_t i = 0; i < ClusterPack::MAX_TRIANGLES * 3; i++) {
		indices.push_back(i); // 384 vertices.
	}
	LocalVector<Row> table;
	table.push_back(Row());
	table[0].range[1] = indices.size();
	CHECK(ClusterPack::encode(_bytes(table), 1, _bytes(indices), false).is_empty());
}

} // namespace TestClusterPack
