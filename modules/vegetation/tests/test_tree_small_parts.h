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
#include "tests/test_macros.h"

#include "modules/vegetation/tree_generator.h"

namespace TestTreeSmallParts {

// Triangles and their area at a level of a surface (-1: the surface itself).
static double small_parts_area(const Ref<ArrayMesh> &p_mesh, int p_surface, int p_level, int &r_triangles, float &r_error) {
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
	}
	r_triangles = count / 3;
	return area;
}

// The first level draws every part in a third of the faces or fewer. One flat face shows on average half its area and a closed
// body a quarter of its own, so the faces' area falls to between half and two thirds; a flower's petals keep theirs.
static float check_small_parts(const Ref<ArrayMesh> &p_mesh, int p_surface) {
	int whole_triangles = 0, triangles = 0;
	float error = 0.0f;
	const double whole = small_parts_area(p_mesh, p_surface, -1, whole_triangles, error);
	const double first = small_parts_area(p_mesh, p_surface, 0, triangles, error);
	CHECK(triangles * 3 <= whole_triangles + 3);
	const bool closed = p_mesh->surface_get_name(p_surface) != "crown_parts" || whole_triangles == 60; // A spine or a pod.
	CHECK(first > (closed ? 0.45 : 0.85) * whole);
	CHECK(first < (closed ? 0.75 : 1.05) * whole);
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

} // namespace TestTreeSmallParts
