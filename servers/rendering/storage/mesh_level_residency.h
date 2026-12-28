/**************************************************************************/
/*  mesh_level_residency.h                                                */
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

// Which detail levels of which heavy meshes stay in graphics memory, inside a fixed budget
// (docs/ideas/mobile-mesh-streaming.md). Rules only: what a level's bytes are and how they get there is the owner's.
//
// Levels go from 0 (the full mesh) to the coarsest. A mesh is resident down to one level: that one and every coarser one,
// as they share the front of its vertices.
class MeshLevelResidency {
public:
	static constexpr uint32_t INVALID = 0xFFFFFFFF;
	// A level is drawn for at least this many frames after the last view that asked for it, so a turning camera does not
	// drop what it is about to ask for again.
	static constexpr uint64_t ASK_FRAMES = 30;
	// What is there already counts for more than what would take its place, so two meshes at the same size on screen do
	// not take turns.
	static constexpr float KEEP_BIAS = 1.25f;

	struct Level {
		uint64_t bytes = 0; // With every coarser level.
		float error = 0.0f; // Mesh units; 0 for the full mesh.
		bool stop = true; // Whether a mesh may be left resident down to this level (not for shadow-only ones).
	};

	struct Change {
		uint32_t mesh = INVALID;
		uint32_t level = 0;
	};

	void set_budget(uint64_t p_bytes) { budget = p_bytes; }
	uint64_t get_budget() const { return budget; }

	// p_base: the level the mesh is resident down to now, and never leaves.
	uint32_t add(const LocalVector<Level> &p_levels, uint32_t p_base);
	void remove(uint32_t p_mesh);
	// The same mesh with other sizes (its clusters were built).
	void set_bytes(uint32_t p_mesh, uint32_t p_level, uint64_t p_bytes);

	// A view draws the mesh at p_level. p_zoom: how many units of the screen (the mesh LOD threshold's) one mesh unit
	// takes at its nearest copy, so an error times p_zoom is the error seen. One call a mesh and frame.
	void ask(uint32_t p_mesh, uint32_t p_level, float p_zoom);

	// Ends the frame's asking. r_changes: what to load or drop; those to drop come first, and free their memory at once as
	// far as the budget goes. A mesh with a load under way gets no other change until landed(). At most p_max_loads loads
	// run at a time.
	void update(uint32_t p_max_loads, LocalVector<Change> &r_changes);
	// A load update() asked for ended: the mesh is resident down to p_level, or as before (p_failed).
	void landed(uint32_t p_mesh, bool p_failed = false);

	uint32_t get_resident(uint32_t p_mesh) const { return meshes[p_mesh].resident; }
	bool is_loading(uint32_t p_mesh) const { return meshes[p_mesh].loading != INVALID; }
	uint64_t get_used_bytes() const; // With the loads under way.
	uint64_t get_asked_bytes() const; // What every asked mesh would take at the level asked for.

private:
	struct Mesh {
		LocalVector<Level> levels;
		uint32_t base = 0;
		uint32_t resident = 0;
		uint32_t loading = INVALID;
		uint32_t target = 0;
		// Over two windows of ASK_FRAMES, so that what is wanted is the finest of the last one to two.
		uint32_t asked[2] = { INVALID, INVALID };
		float zoom[2] = {};
		uint64_t asked_frame = 0;
		bool used = false;

		uint32_t wanted() const;
		float seen() const { return MAX(zoom[0], zoom[1]); }
		uint32_t finer(uint32_t p_level) const; // The next level to stop at, INVALID at the full mesh.
	};

	LocalVector<Mesh> meshes;
	LocalVector<uint32_t> free_meshes;
	uint64_t budget = 0;
	uint64_t frame = 1;
	uint32_t loads = 0;
};
