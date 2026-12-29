/**************************************************************************/
/*  ground_height_query.cpp                                               */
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

#include "ground_height_query.h"

#include "modules/world/world_contracts.h"

#include "modules/terrain_deform/landscape_3d.h"
#include "modules/terrain_deform/terrain_data_map_3d.h"
#include "modules/terrain_deform/terrain_deformer_3d.h"
#include "modules/terrain_deform/terrain_generator_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/3d/world_3d.h"
#include "servers/physics_3d/physics_server_3d.h"

GroundHeightQuery GroundHeightQuery::make(const Node3D *p_from, const NodePath &p_source, uint32_t p_mask) {
	GroundHeightQuery q;
	const bool inside = p_from && p_from->is_inside_tree();
	Node *src = p_source.is_empty() || !inside ? nullptr : p_from->get_node_or_null(p_source);
	q.deformer = Object::cast_to<TerrainDeformer3D>(src);
	q.data_map = Object::cast_to<TerrainDataMap3D>(src);
	if (q.data_map && !q.data_map->is_baked()) {
		q.data_map = nullptr;
	}
	q.generator = Object::cast_to<TerrainGenerator3D>(src);
	q.edited_source = Object::cast_to<Landscape3D>(src) != nullptr || (q.deformer && q.deformer->get_backend() == TerrainDeformer3D::BACKEND_LANDSCAPE);
	if (src && !q.deformer && !q.generator && !Object::cast_to<TerrainDataMap3D>(src)) {
		if (src->has_method("get_height")) {
			q.getter = src;
		} else if (src->has_method("get_data")) {
			// Terrain3D, by name: Terrain3D.get_data().get_height(position).
			Object *terrain_data = src->call("get_data");
			if (terrain_data && terrain_data->has_method("get_height")) {
				q.getter = terrain_data;
			}
		}
	}
	if (inside && p_from->get_world_3d().is_valid()) {
		q.space = p_from->get_world_3d()->get_direct_space_state();
	}
	q.mask = p_mask;
	q.y0 = inside ? p_from->get_global_position().y : 0.0f;
	return q;
}

bool GroundHeightQuery::is_thread_safe() const {
	const WorldGround *wg = WorldContracts::ground();
	return !deformer && !getter && (data_map || generator) && !(wg && wg->get_script_instance());
}

float GroundHeightQuery::height(Vector3 p_position, Vector4 *r_relief) const {
	if (r_relief) {
		*r_relief = Vector4();
	}
	const Vector3 p(p_position.x, y0, p_position.z);
	float h = Math::NaN;
	bool edited = edited_source;
	if (deformer) {
		h = deformer->get_height(p);
	} else if (data_map && data_map->get_map_rect().has_point(Vector2(p.x, p.z))) {
		h = data_map->get_height_at(p);
	} else if (generator) {
		h = generator->get_height(p);
	} else if (getter) {
		h = getter->call("get_height", p);
	}
	if (!Math::is_finite(h) && space) {
		PhysicsDirectSpaceState3D::RayParameters rp;
		rp.from = Vector3(p.x, y0 + 10000.0f, p.z);
		rp.to = Vector3(p.x, y0 - 10000.0f, p.z);
		rp.collision_mask = mask;
		PhysicsDirectSpaceState3D::RayResult rr;
		if (space->intersect_ray(rp, rr)) {
			h = rr.position.y;
			edited = true; // the collision is the edited ground's (Landscape3D builds it with the edit layer)
		}
	}
	if (Math::is_finite(h)) {
		if (const WorldGround *wg = WorldContracts::ground()) {
			// relief_at's x carries the run-time edits (Landscape3D.edit_heights) over the generated heightfield.
			if (relief) {
				Vector2 limits;
				const Vector2 rl = r_relief ? wg->relief_and_limits_at(p, limits) : wg->relief_at(p);
				h += (float)rl.x - (edited ? wg->edit_at(p) : 0.0f);
				if (r_relief) {
					*r_relief = Vector4(rl.x, rl.y > 0.0 ? wg->cliff_share_at(p) : 0.0f, limits.x, limits.y);
				}
			} else if (!edited) {
				h += wg->edit_at(p);
			}
		}
	}
	return h;
}
