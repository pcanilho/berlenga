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
#include "tests/test_macros.h"

#include "modules/vegetation/tree_generator.h"

namespace TestTreeSmallParts {

TEST_CASE("[SceneTree][TreeGenerator] A gorse's spines and pods take fewer faces with distance and keep their cover") {
	Ref<TreeGenerator> gorse;
	gorse.instantiate();
	gorse->set_preset(TreeGenerator::PRESET_GORSE); // No season: 1 July, in pod.
	gorse->set_seed(1);
	const Ref<ArrayMesh> mesh = gorse->generate();
	REQUIRE(mesh.is_valid());
	int solids = 0;
	for (int s = 1; s < mesh->get_surface_count(); s++) {
		const RenderingServerTypes::SurfaceData data = RenderingServer::get_singleton()->mesh_get_surface(mesh->get_rid(), s);
		if (data.lods.is_empty() || data.index_count < 30000) {
			continue;
		}
		const Array arrays = mesh->surface_get_arrays(s);
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		// A level's indices are read as they were stored: 16 bits up to 65,536 vertices.
		const auto surface_of = [&](const Vector<uint8_t> &p_indices, int &r_triangles) {
			const bool small = data.vertex_count <= 65536;
			const int count = p_indices.size() / (small ? 2 : 4);
			const auto at = [&](int p_i) {
				return verts[small ? int(reinterpret_cast<const uint16_t *>(p_indices.ptr())[p_i]) : int(reinterpret_cast<const uint32_t *>(p_indices.ptr())[p_i])];
			};
			double area = 0.0;
			for (int i = 0; i + 2 < count; i += 3) {
				area += 0.5 * (at(i + 1) - at(i)).cross(at(i + 2) - at(i)).length();
			}
			r_triangles = count / 3;
			return area;
		};
		int full_triangles = 0, triangles = 0;
		const double full = surface_of(data.index_data, full_triangles);
		const double first = surface_of(data.lods[0].index_data, triangles);
		// The first level keeps every part: a third of the faces or fewer, a pixel's error a few metres off. One flat face shows on
		// average half its area and a closed body a quarter of its own, so the faces' area falls to between half and two thirds.
		CHECK(data.lods[0].edge_length < 0.005f);
		CHECK(triangles * 3 <= full_triangles + 3);
		CHECK(first > 0.45 * full);
		CHECK(first < 0.75 * full);
		solids++;
	}
	CHECK_MESSAGE(solids == 2, "The spines and the pods each have such a level.");
}

} // namespace TestTreeSmallParts
