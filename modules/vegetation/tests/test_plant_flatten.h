/**************************************************************************/
/*  test_plant_flatten.h                                                  */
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

#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/multimesh.h"
#include "tests/test_macros.h"

#include "modules/vegetation/plant_generator.h"

namespace TestPlantFlatten {

// One triangle, with CUSTOM0 as given (nil: none).
static Array flatten_triangle(const Variant &p_custom0) {
	Array a;
	a.resize(Mesh::ARRAY_MAX);
	a[Mesh::ARRAY_VERTEX] = PackedVector3Array({ Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(0, 1, 0) });
	a[Mesh::ARRAY_NORMAL] = PackedVector3Array({ Vector3(0, 0, 1), Vector3(0, 0, 1), Vector3(0, 0, 1) });
	a[Mesh::ARRAY_INDEX] = PackedInt32Array({ 0, 1, 2 });
	a[Mesh::ARRAY_CUSTOM0] = p_custom0;
	return a;
}

TEST_CASE("[SceneTree][PlantGenerator] Flattened plants keep every surface, its CUSTOM0 format, name and material") {
	PackedByteArray occlusion;
	occlusion.resize_initialized(12);
	PackedFloat32Array pivots;
	pivots.resize_initialized(12);
	const uint64_t bytes = uint64_t(Mesh::ARRAY_CUSTOM_RGBA8_UNORM) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT;
	const uint64_t floats = uint64_t(Mesh::ARRAY_CUSTOM_RGBA_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT;
	const uint64_t type = uint64_t(Mesh::ARRAY_FORMAT_CUSTOM_MASK) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT;

	Ref<ArrayMesh> shoot;
	shoot.instantiate();
	shoot->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, flatten_triangle(Variant()));
	shoot->surface_set_name(0, "shoot");
	Ref<MultiMesh> records;
	records.instantiate();
	records->set_transform_format(MultiMesh::TRANSFORM_3D);
	records->set_mesh(shoot);
	records->set_instance_count(1);
	records->set_instance_transform(0, Transform3D());

	// A tree's crown stores its sky occlusion as bytes: as many of them as a card's pivots are floats.
	Ref<ArrayMesh> tree;
	tree.instantiate();
	tree->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, flatten_triangle(Variant()));
	tree->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, flatten_triangle(occlusion), TypedArray<Array>(), Dictionary(), bytes);
	tree->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, flatten_triangle(pivots), TypedArray<Array>(), Dictionary(), floats);
	const char *names[3] = { "bark", "leaves", "cards" };
	Ref<StandardMaterial3D> materials[3];
	for (int i = 0; i < 3; i++) {
		materials[i].instantiate();
		tree->surface_set_name(i, names[i]);
		tree->surface_set_material(i, materials[i]);
	}
	TypedArray<MultiMesh> parts;
	parts.push_back(records);
	tree->set_parts(parts);

	const Ref<ArrayMesh> flat = PlantGenerator::flatten_parts(tree);
	REQUIRE(flat.is_valid());
	REQUIRE(flat != tree);
	REQUIRE(flat->get_surface_count() >= 3);
	for (int i = 0; i < 3; i++) {
		CHECK(flat->surface_get_name(i) == names[i]);
		CHECK(flat->surface_get_material(i) == materials[i]);
	}
	CHECK((uint64_t(flat->surface_get_format(1)) & Mesh::ARRAY_FORMAT_CUSTOM0) != 0);
	CHECK((uint64_t(flat->surface_get_format(1)) & type) == bytes);
	CHECK((uint64_t(flat->surface_get_format(2)) & type) == floats);
}

TEST_CASE("[SceneTree][PlantGenerator] A grown plant stores no triangle with two corners in one place") {
	// Florets pointed at both ends, blades and leaves: a third to a half of what their builders lay has no area.
	for (const PlantGenerator::Preset preset : { PlantGenerator::PRESET_YORKSHIRE_FOG, PlantGenerator::PRESET_DRY_GRASS, PlantGenerator::PRESET_BELL_HEATHER }) {
		Ref<PlantGenerator> plant;
		plant.instantiate();
		plant->set_preset(preset);
		const Ref<ArrayMesh> mesh = plant->generate();
		REQUIRE(mesh.is_valid());
		REQUIRE(mesh->get_surface_count() > 0);
		int triangles = 0;
		int empty = 0;
		for (int s = 0; s < mesh->get_surface_count(); s++) {
			const Array arrays = mesh->surface_get_arrays(s);
			const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
			const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
			for (int i = 0; i + 2 < indices.size(); i += 3) {
				const Vector3 a = verts[indices[i]], b = verts[indices[i + 1]], c = verts[indices[i + 2]];
				triangles++;
				empty += a == b || b == c || c == a ? 1 : 0;
			}
		}
		CHECK(triangles > 0);
		CHECK(empty == 0);
	}
}

} // namespace TestPlantFlatten
