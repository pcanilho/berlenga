/**************************************************************************/
/*  ground_height_query.h                                                 */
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

#include "core/math/vector3.h"
#include "core/math/vector4.h"
#include "core/string/node_path.h"

class Node;
class Node3D;
class Object;
class PhysicsDirectSpaceState3D;
class TerrainDataMap3D;
class TerrainDeformer3D;
class TerrainGenerator3D;

// The ground under a point, from whatever a scene uses for terrain (docs/ideas/ground-deform.md):
// a TerrainDeformer3D, a baked TerrainDataMap3D, a TerrainGenerator3D, anything with
// get_height(position), Terrain3D by name (get_data().get_height()), or else a downward ray on
// collision_mask. Built once per batch of samples; cheap to copy.
struct GroundHeightQuery {
	TerrainDeformer3D *deformer = nullptr;
	TerrainDataMap3D *data_map = nullptr;
	TerrainGenerator3D *generator = nullptr;
	Object *getter = nullptr;
	PhysicsDirectSpaceState3D *space = nullptr;
	uint32_t mask = 1;
	float y0 = 0.0f;
	// Add the drawn ground's relief over the heightfield (WorldGround.relief_at: Landscape3D's cliff and bank relief),
	// so what stands on the ground stands on the surface drawn, not the heightfield under it.
	bool relief = false;
	// The source already holds the run-time height edits (a Landscape3D, or a TerrainDeformer3D writing to one): the
	// edits' part of the relief (WorldGround.edit_at) is not added again. Other sources get it either way.
	bool edited_source = false;

	// Whether height() may be asked off the main thread, while nothing changes what it reads: engine sources only, and no ray
	// (space must be null there).
	bool is_thread_safe() const;
	bool has_source() const { return deformer || data_map || generator || getter; }
	// The ground height, NaN where nothing answers. r_relief: the drawn relief there, as relief_at gives it: its height,
	// run-time edits included, the cliffs' share (0: no ledge moves the ground there; the banks' slumps may), and what the
	// cliffs' and the banks' scales are held to (WorldGround.relief_and_limits_at; 0 where they don't move it).
	float height(Vector3 p_position, Vector4 *r_relief = nullptr) const;
	// p_from: the node the path is relative to and whose world gives the ray space and y0.
	static GroundHeightQuery make(const Node3D *p_from, const NodePath &p_source, uint32_t p_mask);
};
