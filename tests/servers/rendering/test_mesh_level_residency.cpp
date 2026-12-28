/**************************************************************************/
/*  test_mesh_level_residency.cpp                                         */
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

TEST_FORCE_LINK(test_mesh_level_residency)

#include "core/math/random_pcg.h"
#include "servers/rendering/storage/mesh_level_residency.h"

namespace TestMeshLevelResidency {

// Four levels: 800, 400, 200 and 100 bytes, errors 0, 1, 2 and 4.
static LocalVector<MeshLevelResidency::Level> make_levels() {
	LocalVector<MeshLevelResidency::Level> levels;
	const uint64_t bytes[4] = { 800, 400, 200, 100 };
	const float errors[4] = { 0.0f, 1.0f, 2.0f, 4.0f };
	for (int i = 0; i < 4; i++) {
		MeshLevelResidency::Level level;
		level.bytes = bytes[i];
		level.error = errors[i];
		levels.push_back(level);
	}
	return levels;
}

static void land_all(MeshLevelResidency &r_residency, const LocalVector<MeshLevelResidency::Change> &p_changes) {
	for (const MeshLevelResidency::Change &change : p_changes) {
		if (r_residency.is_loading(change.mesh)) {
			r_residency.landed(change.mesh);
		}
	}
}

TEST_CASE("[MeshLevelResidency] A mesh loads the level a view asks for, and no finer") {
	MeshLevelResidency residency;
	residency.set_budget(10000);
	const uint32_t mesh = residency.add(make_levels(), 3);
	LocalVector<MeshLevelResidency::Change> changes;
	residency.update(1, changes);
	CHECK(changes.is_empty());
	residency.ask(mesh, 1, 1.0f);
	residency.update(1, changes);
	REQUIRE(changes.size() == 1);
	CHECK(changes[0].level == 1);
	CHECK(residency.get_resident(mesh) == 3);
	CHECK(residency.get_used_bytes() == 400);
	residency.update(1, changes);
	CHECK_MESSAGE(changes.is_empty(), "One load at a time for a mesh.");
	residency.landed(mesh);
	CHECK(residency.get_resident(mesh) == 1);
	residency.update(1, changes);
	CHECK(changes.is_empty());
}

TEST_CASE("[MeshLevelResidency] The larger error on screen loads first when both do not fit") {
	MeshLevelResidency residency;
	residency.set_budget(1000); // Two bases and one full mesh.
	const uint32_t far_mesh = residency.add(make_levels(), 3);
	const uint32_t near_mesh = residency.add(make_levels(), 3);
	LocalVector<MeshLevelResidency::Change> changes;
	residency.ask(far_mesh, 0, 0.1f);
	residency.ask(near_mesh, 0, 10.0f);
	residency.update(4, changes);
	land_all(residency, changes);
	CHECK(residency.get_resident(near_mesh) == 0);
	CHECK(residency.get_resident(far_mesh) == 2); // What is left takes one step.
	CHECK(residency.get_used_bytes() == 1000);
}

TEST_CASE("[MeshLevelResidency] What nobody asks for stays until its room is needed") {
	MeshLevelResidency residency;
	residency.set_budget(1000);
	const uint32_t a = residency.add(make_levels(), 3);
	const uint32_t b = residency.add(make_levels(), 3);
	LocalVector<MeshLevelResidency::Change> changes;
	residency.ask(a, 0, 1.0f);
	residency.update(4, changes);
	land_all(residency, changes);
	for (uint32_t i = 0; i < MeshLevelResidency::ASK_FRAMES * 3; i++) {
		residency.update(4, changes);
		CHECK(changes.is_empty());
	}
	CHECK(residency.get_resident(a) == 0);
	residency.ask(b, 1, 1.0f);
	residency.update(4, changes);
	REQUIRE(changes.size() == 2);
	CHECK_MESSAGE(changes[0].mesh == a, "The drop comes first.");
	CHECK(changes[0].level == 1);
	CHECK(changes[1].mesh == b);
	land_all(residency, changes);
	CHECK(residency.get_used_bytes() == 800);
}

TEST_CASE("[MeshLevelResidency] Two meshes at about the same size do not take turns") {
	MeshLevelResidency residency;
	residency.set_budget(1000);
	const uint32_t a = residency.add(make_levels(), 3);
	const uint32_t b = residency.add(make_levels(), 3);
	LocalVector<MeshLevelResidency::Change> changes;
	residency.ask(a, 0, 1.0f);
	residency.ask(b, 0, 0.9f);
	residency.update(4, changes);
	land_all(residency, changes);
	const uint32_t resident = residency.get_resident(a);
	uint32_t moved = 0;
	for (uint32_t i = 0; i < 200; i++) {
		residency.ask(a, 0, i % 2 ? 1.0f : 0.95f);
		residency.ask(b, 0, i % 2 ? 0.95f : 1.0f);
		residency.update(4, changes);
		land_all(residency, changes);
		moved += changes.size();
	}
	CHECK(moved == 0);
	CHECK(residency.get_resident(a) == resident);
}

TEST_CASE("[MeshLevelResidency] A mesh never stops at a shadow-only level") {
	MeshLevelResidency residency;
	residency.set_budget(500);
	LocalVector<MeshLevelResidency::Level> levels = make_levels();
	levels[1].stop = false;
	const uint32_t mesh = residency.add(levels, 3);
	LocalVector<MeshLevelResidency::Change> changes;
	residency.ask(mesh, 1, 1.0f);
	residency.update(1, changes);
	REQUIRE(changes.size() == 1);
	CHECK(changes[0].level == 2); // A shadow alone does not bring the full mesh in.
	residency.landed(mesh);
	residency.ask(mesh, 0, 1.0f);
	residency.update(1, changes);
	CHECK_MESSAGE(changes.is_empty(), "The full mesh does not fit, and level 1 is no place to stop.");
}

TEST_CASE("[MeshLevelResidency] A failed load leaves the mesh as it was") {
	MeshLevelResidency residency;
	residency.set_budget(1000);
	const uint32_t mesh = residency.add(make_levels(), 3);
	LocalVector<MeshLevelResidency::Change> changes;
	residency.ask(mesh, 0, 1.0f);
	residency.update(1, changes);
	residency.landed(mesh, true);
	CHECK(residency.get_resident(mesh) == 3);
	CHECK(residency.get_used_bytes() == 100);
}

TEST_CASE("[MeshLevelResidency] Never past the budget, whatever is asked for") {
	MeshLevelResidency residency;
	RandomPCG random(7);
	LocalVector<uint32_t> meshes;
	for (int i = 0; i < 40; i++) {
		meshes.push_back(residency.add(make_levels(), 3));
	}
	residency.set_budget(9000);
	LocalVector<MeshLevelResidency::Change> changes;
	LocalVector<uint32_t> loading;
	bool within = true;
	bool few = true;
	for (int frame = 0; frame < 2000; frame++) {
		for (uint32_t &mesh : meshes) {
			if (random.randf() < 0.3f) {
				residency.ask(mesh, random.rand() % 4, random.randf() * 5.0f);
			}
			if (random.randf() < 0.002f && !residency.is_loading(mesh)) {
				residency.remove(mesh);
				mesh = residency.add(make_levels(), 3);
			}
		}
		residency.update(3, changes);
		for (const MeshLevelResidency::Change &change : changes) {
			if (residency.is_loading(change.mesh)) {
				loading.push_back(change.mesh);
			}
		}
		few = few && loading.size() <= 3;
		within = within && residency.get_used_bytes() <= residency.get_budget();
		if (loading.size() && random.randf() < 0.5f) {
			residency.landed(loading[0], random.randf() < 0.1f);
			loading.remove_at(0);
		}
	}
	CHECK(within);
	CHECK(few);
}

} // namespace TestMeshLevelResidency
