/**************************************************************************/
/*  mesh_level_residency.cpp                                              */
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

#include "mesh_level_residency.h"

#include "core/templates/sort_array.h"

namespace {

struct Step {
	uint32_t mesh = 0;
	float error = 0.0f; // On screen, if the step is not taken.

	bool operator<(const Step &p_other) const {
		return error == p_other.error ? mesh > p_other.mesh : error < p_other.error;
	}
};

struct Kept {
	uint32_t mesh = 0;
	uint64_t asked_frame = 0;

	bool operator<(const Kept &p_other) const {
		return asked_frame == p_other.asked_frame ? mesh < p_other.mesh : asked_frame > p_other.asked_frame;
	}
};

} // namespace

uint32_t MeshLevelResidency::Mesh::wanted() const {
	return MIN(asked[0], asked[1]);
}

uint32_t MeshLevelResidency::Mesh::finer(uint32_t p_level) const {
	while (p_level > 0) {
		p_level--;
		if (levels[p_level].stop) {
			return p_level;
		}
	}
	return INVALID;
}

uint32_t MeshLevelResidency::add(const LocalVector<Level> &p_levels, uint32_t p_base) {
	ERR_FAIL_UNSIGNED_INDEX_V(p_base, p_levels.size(), INVALID);
	uint32_t id;
	if (free_meshes.is_empty()) {
		id = meshes.size();
		meshes.push_back(Mesh());
	} else {
		id = free_meshes[free_meshes.size() - 1];
		free_meshes.resize(free_meshes.size() - 1);
		meshes[id] = Mesh();
	}
	Mesh &mesh = meshes[id];
	mesh.levels = p_levels;
	mesh.base = p_base;
	mesh.resident = p_base;
	mesh.target = p_base;
	mesh.used = true;
	return id;
}

void MeshLevelResidency::remove(uint32_t p_mesh) {
	ERR_FAIL_UNSIGNED_INDEX(p_mesh, meshes.size());
	ERR_FAIL_COND(!meshes[p_mesh].used);
	if (meshes[p_mesh].loading != INVALID) {
		loads--;
	}
	meshes[p_mesh] = Mesh();
	free_meshes.push_back(p_mesh);
}

void MeshLevelResidency::set_bytes(uint32_t p_mesh, uint32_t p_level, uint64_t p_bytes) {
	ERR_FAIL_UNSIGNED_INDEX(p_mesh, meshes.size());
	ERR_FAIL_UNSIGNED_INDEX(p_level, meshes[p_mesh].levels.size());
	meshes[p_mesh].levels[p_level].bytes = p_bytes;
}

void MeshLevelResidency::ask(uint32_t p_mesh, uint32_t p_level, float p_zoom) {
	ERR_FAIL_UNSIGNED_INDEX(p_mesh, meshes.size());
	Mesh &mesh = meshes[p_mesh];
	ERR_FAIL_COND(!mesh.used);
	// A level nothing stops at is drawn from the next coarser one that does.
	uint32_t level = MIN(p_level, mesh.base);
	while (level < mesh.base && !mesh.levels[level].stop) {
		level++;
	}
	mesh.asked[0] = MIN(mesh.asked[0], level);
	mesh.zoom[0] = MAX(mesh.zoom[0], p_zoom);
	mesh.asked_frame = frame;
}

void MeshLevelResidency::update(uint32_t p_max_loads, LocalVector<Change> &r_changes) {
	r_changes.clear();

	// What the budget should hold: every mesh's base, then one step at a time for the mesh whose error is largest on screen.
	uint64_t total = 0;
	LocalVector<Step> heap;
	const SortArray<Step> sorter;
	const auto push = [&](uint32_t p_mesh) {
		const Mesh &mesh = meshes[p_mesh];
		const uint32_t next = mesh.finer(mesh.target);
		if (next == INVALID || mesh.target <= mesh.wanted()) {
			return;
		}
		Step step;
		step.mesh = p_mesh;
		step.error = mesh.levels[mesh.target].error * mesh.seen() * (next >= mesh.resident ? KEEP_BIAS : 1.0f);
		heap.push_back(step);
		sorter.push_heap(0, heap.size() - 1, 0, step, heap.ptr());
	};
	for (uint32_t i = 0; i < meshes.size(); i++) {
		Mesh &mesh = meshes[i];
		if (!mesh.used) {
			continue;
		}
		mesh.target = mesh.base;
		total += mesh.levels[mesh.base].bytes;
	}
	for (uint32_t i = 0; i < meshes.size(); i++) {
		if (meshes[i].used && meshes[i].wanted() != INVALID) {
			push(i);
		}
	}
	while (!heap.is_empty()) {
		const uint32_t id = heap[0].mesh;
		sorter.pop_heap(0, heap.size(), heap.ptr());
		heap.resize(heap.size() - 1);
		Mesh &mesh = meshes[id];
		const uint32_t next = mesh.finer(mesh.target);
		const uint64_t more = mesh.levels[next].bytes - mesh.levels[mesh.target].bytes;
		if (total + more > budget) {
			continue; // This mesh stays here; a smaller step of another may still fit.
		}
		total += more;
		mesh.target = next;
		push(id);
	}

	// What is there and not asked for stays while there is room, the longest unseen going first.
	LocalVector<Kept> kept;
	for (uint32_t i = 0; i < meshes.size(); i++) {
		if (meshes[i].used && meshes[i].resident < meshes[i].target) {
			Kept k;
			k.mesh = i;
			k.asked_frame = meshes[i].asked_frame;
			kept.push_back(k);
		}
	}
	kept.sort();
	for (const Kept &k : kept) {
		Mesh &mesh = meshes[k.mesh];
		for (uint32_t next = mesh.finer(mesh.target); next != INVALID && next >= mesh.resident; next = mesh.finer(mesh.target)) {
			const uint64_t more = mesh.levels[next].bytes - mesh.levels[mesh.target].bytes;
			if (total + more > budget) {
				break;
			}
			total += more;
			mesh.target = next;
		}
	}

	for (uint32_t i = 0; i < meshes.size(); i++) {
		Mesh &mesh = meshes[i];
		if (mesh.used && mesh.loading == INVALID && mesh.target > mesh.resident) {
			Change change;
			change.mesh = i;
			change.level = mesh.target;
			r_changes.push_back(change);
			mesh.resident = mesh.target;
		}
	}
	// Loads, the largest error first, as far as what is there now leaves room.
	uint64_t used = get_used_bytes();
	heap.clear();
	for (uint32_t i = 0; i < meshes.size(); i++) {
		const Mesh &mesh = meshes[i];
		if (mesh.used && mesh.loading == INVALID && mesh.target < mesh.resident) {
			Step step;
			step.mesh = i;
			step.error = mesh.levels[mesh.resident].error * mesh.seen();
			heap.push_back(step);
		}
	}
	heap.sort();
	for (uint32_t i = heap.size(); i > 0 && loads < p_max_loads; i--) {
		Mesh &mesh = meshes[heap[i - 1].mesh];
		const uint64_t more = mesh.levels[mesh.target].bytes - mesh.levels[mesh.resident].bytes;
		if (used + more > budget) {
			continue; // A drop under way elsewhere makes the room.
		}
		used += more;
		mesh.loading = mesh.target;
		loads++;
		Change change;
		change.mesh = heap[i - 1].mesh;
		change.level = mesh.target;
		r_changes.push_back(change);
	}

	frame++;
	if (frame % ASK_FRAMES == 0) {
		for (Mesh &mesh : meshes) {
			mesh.asked[1] = mesh.asked[0];
			mesh.zoom[1] = mesh.zoom[0];
			mesh.asked[0] = INVALID;
			mesh.zoom[0] = 0.0f;
		}
	}
}

void MeshLevelResidency::landed(uint32_t p_mesh, bool p_failed) {
	ERR_FAIL_UNSIGNED_INDEX(p_mesh, meshes.size());
	Mesh &mesh = meshes[p_mesh];
	ERR_FAIL_COND(mesh.loading == INVALID);
	if (!p_failed) {
		mesh.resident = mesh.loading;
	}
	mesh.loading = INVALID;
	loads--;
}

uint64_t MeshLevelResidency::get_used_bytes() const {
	uint64_t bytes = 0;
	for (const Mesh &mesh : meshes) {
		if (mesh.used) {
			bytes += mesh.levels[mesh.loading != INVALID ? mesh.loading : mesh.resident].bytes;
		}
	}
	return bytes;
}

uint64_t MeshLevelResidency::get_asked_bytes() const {
	uint64_t bytes = 0;
	for (const Mesh &mesh : meshes) {
		if (mesh.used) {
			bytes += mesh.levels[MIN(mesh.wanted(), mesh.base)].bytes;
		}
	}
	return bytes;
}
