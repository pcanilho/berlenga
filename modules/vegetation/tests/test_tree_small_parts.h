/**************************************************************************/
/*  test_tree_small_parts.h                                               */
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

#include "scene/resources/mesh.h"
#include "scene/resources/multimesh.h"
#include "servers/rendering/rendering_server.h"
#include "tests/test_macros.h"

#include "modules/vegetation/tree_generator.h"

namespace TestTreeSmallParts {

// Triangles and their area at a level of a surface (-1: the surface itself).
static double small_parts_area(const Ref<ArrayMesh> &p_mesh, int p_surface, int p_level, int &r_triangles, float &r_error, PackedVector3Array *r_corners = nullptr) {
	const RenderingServerTypes::SurfaceData data = RenderingServer::get_singleton()->mesh_get_surface(p_mesh->get_rid(), p_surface);
	const Array arrays = p_mesh->surface_get_arrays(p_surface);
	const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
	REQUIRE(p_level < int(data.lods.size()));
	const Vector<uint8_t> &indices = p_level < 0 ? data.index_data : data.lods[p_level].index_data;
	r_error = p_level < 0 ? 0.0f : data.lods[p_level].edge_length;
	// A level's indices are read as they were stored: 16 bits up to 65,536 vertices.
	const bool small = data.vertex_count <= 65536;
	const int count = indices.size() / (small ? 2 : 4);
	const auto at = [&](int p_i) {
		return verts[small ? int(reinterpret_cast<const uint16_t *>(indices.ptr())[p_i]) : int(reinterpret_cast<const uint32_t *>(indices.ptr())[p_i])];
	};
	double area = 0.0;
	for (int i = 0; i + 2 < count; i += 3) {
		area += 0.5 * (at(i + 1) - at(i)).cross(at(i + 2) - at(i)).length();
		for (int k = 0; r_corners && k < 3; k++) {
			r_corners->push_back(at(i + k));
		}
	}
	r_triangles = count / 3;
	return area;
}

// How much of a grid of 160 x 160 cells round p_box a level covers, seen from the cube's three faces and four corners.
static double small_parts_cover(const PackedVector3Array &p_corners, const AABB &p_box) {
	static constexpr int GRID = 160;
	const Vector3 centre = p_box.get_center();
	const double cell = p_box.size.length() * 1.05 / GRID;
	double cells = 0.0;
	for (const Vector3 &side : { Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1), Vector3(1, 1, 1), Vector3(-1, 1, 1), Vector3(1, -1, 1), Vector3(1, 1, -1) }) {
		const Vector3 z = side.normalized();
		const Vector3 x = z.cross(Math::abs(z.y) < 0.9 ? Vector3(0, 1, 0) : Vector3(1, 0, 0)).normalized();
		const Vector3 y = z.cross(x);
		LocalVector<uint8_t> grid;
		grid.resize_initialized(GRID * GRID);
		for (int i = 0; i + 2 < p_corners.size(); i += 3) {
			Vector2 q[3];
			for (int k = 0; k < 3; k++) {
				const Vector3 at = p_corners[i + k] - centre;
				q[k] = Vector2(at.dot(x) / cell + GRID * 0.5, at.dot(y) / cell + GRID * 0.5);
			}
			for (int cy = MAX(int(MIN(q[0].y, MIN(q[1].y, q[2].y))), 0); cy <= MIN(int(MAX(q[0].y, MAX(q[1].y, q[2].y))), GRID - 1); cy++) {
				for (int cx = MAX(int(MIN(q[0].x, MIN(q[1].x, q[2].x))), 0); cx <= MIN(int(MAX(q[0].x, MAX(q[1].x, q[2].x))), GRID - 1); cx++) {
					const Vector2 c(cx + 0.5f, cy + 0.5f);
					const real_t w0 = (q[1] - q[0]).cross(c - q[0]), w1 = (q[2] - q[1]).cross(c - q[1]), w2 = (q[0] - q[2]).cross(c - q[2]);
					if ((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0)) {
						grid[cy * GRID + cx] = 1;
					}
				}
			}
		}
		for (uint8_t covered : grid) {
			cells += covered;
		}
	}
	return cells;
}

// The first level draws every part in a third of the faces or fewer, and covers what the whole part does.
static float check_small_parts(const Ref<ArrayMesh> &p_mesh, int p_surface) {
	int whole_triangles = 0, triangles = 0;
	float error = 0.0f;
	PackedVector3Array whole, first;
	small_parts_area(p_mesh, p_surface, -1, whole_triangles, error, &whole);
	small_parts_area(p_mesh, p_surface, 0, triangles, error, &first);
	CHECK(triangles * 3 <= whole_triangles + 3);
	AABB box(whole[0], Vector3());
	for (const Vector3 &v : whole) {
		box.expand_to(v);
	}
	const double cover = small_parts_cover(first, box) / small_parts_cover(whole, box);
	CHECK(cover > 0.88);
	CHECK(cover < 1.12);
	return error;
}

TEST_CASE("[SceneTree][TreeGenerator] A gorse's shared spines, pods and flowers change shape before any are left out") {
	for (int day : { 100, 196 }) { // In flower, in pod.
		Ref<TreeGenerator> gorse;
		gorse.instantiate();
		gorse->set_preset(TreeGenerator::PRESET_GORSE);
		gorse->set_seed(1);
		gorse->set_season(Dictionary({ { "day_of_year", float(day) } }));
		const Ref<ArrayMesh> mesh = gorse->generate();
		REQUIRE(mesh.is_valid());
		CHECK(mesh->get_parts_thinning() == doctest::Approx(0.5f));
		int kinds = 0;
		const TypedArray<MultiMesh> parts = mesh->get_parts();
		for (int i = 0; i < parts.size(); i++) {
			const Ref<MultiMesh> part = parts[i];
			const Ref<ArrayMesh> shape = part->get_mesh();
			const float error = check_small_parts(shape, 0);
			// The records thin from the level after it.
			CHECK(error < shape->get_part_thinning_error());
			CHECK(shape->get_part_thinning_error() < 0.02f);
			kinds++;
		}
		CHECK(kinds > 6);
	}
}

TEST_CASE("[SceneTree][TreeGenerator] A broom's pods take fewer faces with distance and keep their cover") {
	Ref<TreeGenerator> broom;
	broom.instantiate();
	broom->set_preset(TreeGenerator::PRESET_BROOM); // No season: 1 July, in pod.
	broom->set_seed(1);
	const Ref<ArrayMesh> mesh = broom->generate();
	REQUIRE(mesh.is_valid());
	int surfaces = 0;
	for (int s = 0; s < mesh->get_surface_count(); s++) {
		if (mesh->surface_get_name(s) == "crown_parts") {
			int whole = 0, first = 0;
			float error = 0.0f;
			const double before = small_parts_area(mesh, s, -1, whole, error);
			const double after = small_parts_area(mesh, s, 0, first, error);
			CHECK(first * 3 <= whole);
			CHECK(after > 0.45 * before);
			CHECK(after < 0.75 * before);
			CHECK(error < 0.0055f);
			surfaces++;
		}
	}
	CHECK(surfaces == 1);
}

TEST_CASE("[SceneTree][TreeGenerator] Bark is never deeper than half its stem is thick") {
	for (int kind = 0; kind < TreeGenerator::BARK_MAX; kind++) {
		float bole = 0.0f; // The deepest furrow on a mature bole.
		for (float radius : { 0.5f, 0.2f, 0.08f, 0.03f, 0.01f, 0.004f }) {
			float deepest = 0.0f;
			for (int i = 0; i < 64; i++) {
				for (int j = 0; j < 64; j++) {
					const float height = TreeGenerator::bark_height(TreeGenerator::BarkKind(kind), Math::TAU * i / 64.0f, radius * Math::TAU * j / 64.0f, radius);
					deepest = MAX(deepest, -height);
				}
			}
			CAPTURE(kind);
			CAPTURE(radius);
			// The drawn relief varies along a stem by up to a third (_tube()'s macro_relief).
			CHECK(1.35f * deepest < 0.5f * radius);
			bole = MAX(bole, deepest);
		}
		if (kind == TreeGenerator::BARK_FURROWED) {
			CHECK(bole > 0.01f); // And a mature bole keeps its furrows.
		}
	}
}

// #1176: furrows cut deeper than a thin leader is thick turned it inside out, into a thick black bar over the crown.
TEST_CASE("[SceneTree][TreeGenerator] Displaced bark isn't inside out on a stem's thin top") {
	Ref<TreeGenerator> willow;
	willow.instantiate();
	willow->set_preset(TreeGenerator::PRESET_WHITE_WILLOW);
	willow->set_seed(1);
	willow->set_forest_shade(0.6f);
	const Ref<ArrayMesh> mesh = willow->generate();
	REQUIRE(mesh.is_valid());
	int surfaces = 0;
	for (int s = 0; s < mesh->get_surface_count(); s++) {
		if (mesh->surface_get_name(s) != "bark") {
			continue;
		}
		surfaces++;
		const Array arrays = mesh->surface_get_arrays(s);
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
		const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
		double all = 0.0, inside_out = 0.0;
		for (int i = 0; i + 2 < indices.size(); i += 3) {
			const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
			const Vector3 face = (vertices[c] - vertices[a]).cross(vertices[b] - vertices[a]);
			all += face.length();
			if (face.dot(normals[a] + normals[b] + normals[c]) < 0.0) {
				inside_out += face.length();
			}
		}
		CHECK(inside_out < 0.0005 * all); // 0.0001 at crooks and forks; 0.0020 with the fault.
	}
	CHECK(surfaces == 1);
}

} // namespace TestTreeSmallParts
