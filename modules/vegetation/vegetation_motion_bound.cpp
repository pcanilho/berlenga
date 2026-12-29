/**************************************************************************/
/*  vegetation_motion_bound.cpp                                           */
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

#include "vegetation_motion_bound.h"

#include "plant_generator.h"

#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"

#include "modules/modules_enabled.gen.h"
#include "modules/weather/weather_map_3d.h"
#include "modules/world/world_contracts.h"

namespace VegetationMotionBound {

float wind_speed_bound() {
	const WeatherMap3D *wm = WeatherMap3D::get_active();
	const WorldSnow *snow = WorldContracts::snow();
	if (!wm || (snow && snow->has_provider())) {
		return 0.0f; // the hard caps
	}
	const float bound = MAX(wm->get_wind_speed_bound(), 0.01f);
	return Math::pow(1.1f, Math::ceil(Math::log(bound) / Math::log(1.1f)));
}

static float response = 1.0f;

float wind_response() {
	return response;
}

void set_wind_response(float p_response) {
	response = p_response;
}

// The scenes' box trees name the few instances over the rect. Asking every pressable plant for its box took half of the
// grass's step on foot, as a body's prints change the map every frame.
static void _pressable_in(SceneTree *p_tree, const Rect2 &p_rect, const BendMapMarks *p_marks, float p_reach, LocalVector<GeometryInstance3D *> &r_plants) {
	constexpr float TALL = 1e6f; // Any height.
	const AABB column(Vector3(p_rect.position.x, -TALL, p_rect.position.y), Vector3(p_rect.size.x, 2.0f * TALL, p_rect.size.y));
	LocalVector<RID> scenarios; // The bend map's globals reach every world.
	for (Node *n : p_tree->get_nodes_in_group(SNAME("_viewports"))) {
		const Viewport *vp = Object::cast_to<Viewport>(n);
		const Ref<World3D> world = vp ? vp->find_world_3d() : Ref<World3D>();
		if (world.is_valid() && !scenarios.has(world->get_scenario())) {
			scenarios.push_back(world->get_scenario());
		}
	}
	for (const RID &scenario : scenarios) {
		for (const ObjectID &id : RenderingServer::get_singleton()->instances_cull_aabb(column, scenario)) {
			GeometryInstance3D *gi = ObjectDB::get_instance<GeometryInstance3D>(id);
			if (!gi || !gi->is_inside_tree() || !gi->is_in_group(pressable_group())) {
				continue;
			}
			const AABB box = gi->get_global_transform().xform(gi->get_aabb()); // The tree's may be larger.
			const Rect2 ground(box.position.x, box.position.z, box.size.x, box.size.z);
			if (ground.intersects(p_rect, true) && (!p_marks || p_marks->meets(ground.grow(p_reach)))) {
				r_plants.push_back(gi);
			}
		}
	}
}

void bump_pressable_in(SceneTree *p_tree, const Rect2 &p_rect, const BendMapMarks *p_marks, float p_reach) {
	if (!p_tree || p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f) {
		return;
	}
	LocalVector<GeometryInstance3D *> plants;
	_pressable_in(p_tree, p_rect, p_marks, p_reach, plants);
	for (GeometryInstance3D *gi : plants) {
		bump(gi);
	}
	perf_feature_add(PERF_PLANTS_PRESSED_ANEW, plants.size());
}

void shape_changed_in(SceneTree *p_tree, const LocalVector<Rect2> &p_rects) {
	if (!p_tree || p_rects.is_empty()) {
		return;
	}
	Rect2 all = p_rects[0];
	for (const Rect2 &r : p_rects) {
		all = all.merge(r);
	}
	for (Node *n : p_tree->get_nodes_in_group(swaying_group())) {
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(n);
		if (!gi || !gi->is_inside_tree()) {
			continue;
		}
		const AABB box = gi->get_global_transform().xform(gi->get_aabb());
		const Rect2 ground(box.position.x, box.position.z, box.size.x, box.size.z);
		if (!ground.intersects(all, true)) {
			continue;
		}
		for (const Rect2 &r : p_rects) {
			if (ground.intersects(r, true)) {
				bump(gi);
				break;
			}
		}
	}
}

float mesh_offset(const Ref<Mesh> &p_mesh, float p_speed, bool p_impostor) {
	if (p_mesh.is_null()) {
		return 0.0f;
	}
	if (p_impostor || p_mesh->has_meta(SNAME("impostor_of"))) {
		const float top = (p_mesh->has_meta(SNAME("vertex_rest_aabb")) ? AABB(p_mesh->get_meta(SNAME("vertex_rest_aabb"))) : p_mesh->get_aabb()).get_end().y;
		// An impostor (plant_impostor.cpp): one view-facing quad that leans as its source, each point at height y moved
		// by y sin(angle y / height), angle = min(k U^2, 1.1) (wind_bend k) or min(c U, 1.1) (wind_lin c).
		// get_bend_bounds() reads bend weights from UV2, which the quad has none of, so it would give 0: too small for
		// a moving impostor. Its own lean instead (the cap: 1.1 rad), at most top sin(angle).
		const Ref<ShaderMaterial> mat = p_mesh->get_surface_count() > 0 ? Ref<ShaderMaterial>(p_mesh->surface_get_material(0)) : Ref<ShaderMaterial>();
		float wind_bend = 0.0021f;
		float wind_lin = 0.0f;
		if (mat.is_valid()) {
			const Variant wb = mat->get_shader_parameter(SNAME("wind_bend"));
			if (wb.get_type() == Variant::FLOAT || wb.get_type() == Variant::INT) {
				wind_bend = wb;
			}
			const Variant wl = mat->get_shader_parameter(SNAME("wind_lin"));
			if (wl.get_type() == Variant::FLOAT || wl.get_type() == Variant::INT) {
				wind_lin = wl;
			}
		}
		wind_bend *= response;
		wind_lin *= response;
		const float angle = p_speed <= 0.0f ? 1.1f : MIN(wind_lin > 0.0f ? wind_lin * p_speed : wind_bend * p_speed * p_speed, 1.1f);
		return Math::sin(angle) * MAX(top, 0.0f);
	}
	// Built-in materials (StandardMaterial3D, ORMMaterial3D) never move a vertex in time: a mesh drawn only with them
	// (a placed tree's far meshes, say) does not sway, whatever bend weights its UV2 holds. get_bend_bounds() reads
	// such surfaces as the plant shader's defaults, its bound for a moving plant.
	bool still = true;
	for (int s = 0; s < p_mesh->get_surface_count() && still; s++) {
		const Ref<Material> mat = p_mesh->surface_get_material(s);
		const BaseMaterial3D *base = Object::cast_to<BaseMaterial3D>(mat.ptr());
		still = mat.is_null() || (base && base->get_billboard_mode() == BaseMaterial3D::BILLBOARD_DISABLED);
	}
	if (still) {
		return 0.0f;
	}
	return PlantGenerator::get_bend_bounds(p_mesh, p_speed)["offset"];
}

static Ref<ImageTexture> bend_map_texture;
static const void *bend_map_owner = nullptr; // The field whose press the globals hold.
static Vector2 bend_map_rank; // Its plants' height, then its map's size: Vector2 orders them so.

static Vector4 bend_map_live; // Where the globals hold a press (x, z, size), none at size 0.

// Another field's prints, or none: every plant in reach of the old or the new ones may stand otherwise than its cached
// shadow shows, though no field's own map changed.
static void _bend_map_changes_hands(const void *p_owner, const Vector4 &p_live) {
	if (p_owner == bend_map_owner) {
		return;
	}
	bend_map_owner = p_owner;
	SceneTree *tree = SceneTree::get_singleton();
	for (const Vector4 &live : { bend_map_live, p_live }) {
		if (tree && live.z > 0.0f && live.w > 0.0f) {
			bump_pressable_in(tree, Rect2(live.x, live.y, live.z, live.w).grow(2.0f)); // A bent plant reaches past its root.
		}
	}
}

static void _set_bend_map(const Vector4 &p_rect, const Vector4 &p_live) {
	// Plants lean out of the bounds they are placed with, and their organs' bases lie beside their roots.
	constexpr float REACH_MARGIN = 2.0f; // m
	bend_map_live = p_live;
	static const char *names[] = { "grass_trample_map", "grass_trample_rect", "grass_trample_live" };
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->global_shader_parameter_set(names[1], p_rect);
	rs->global_shader_parameter_set(names[2], p_live);
	const Rect2 reach = p_live.z > 0.0f && p_live.w > 0.0f ? Rect2(p_live.x, p_live.y, p_live.z, p_live.w).grow(REACH_MARGIN) : Rect2();
	for (const char *name : names) {
		rs->global_shader_parameter_set_region(name, reach);
	}
}

void publish_bend_map(const void *p_owner, float p_height, const Ref<Image> &p_map, const Vector4 &p_rect, const Vector4 &p_live, bool p_changed) {
	ERR_FAIL_COND(p_map.is_null());
	const bool pressed = p_live.z > 0.0f && p_live.w > 0.0f;
	const Vector2 rank(p_height, p_rect.z);
	if (bend_map_owner && bend_map_owner == p_owner) {
		if (!p_changed && rank == bend_map_rank) {
			return; // Published as it is.
		}
	} else if (!pressed ? bend_map_texture.is_valid() : bend_map_owner && !(bend_map_rank < rank)) {
		return; // Nothing to publish, or a better field's press is.
	}
	_bend_map_changes_hands(pressed ? p_owner : nullptr, p_live);
	bend_map_rank = rank;
	if (bend_map_texture.is_null()) {
		bend_map_texture = ImageTexture::create_from_image(p_map);
		RenderingServer::get_singleton()->global_shader_parameter_set("grass_trample_map", bend_map_texture->get_rid());
	} else if (Size2i(bend_map_texture->get_size()) == p_map->get_size() && bend_map_texture->get_format() == p_map->get_format()) {
		bend_map_texture->update(p_map);
	} else {
		bend_map_texture->set_image(p_map); // Keeps its RID.
	}
	_set_bend_map(p_rect, p_live);
}

void retract_bend_map(const void *p_owner) {
	if (bend_map_owner && bend_map_owner == p_owner) {
		_bend_map_changes_hands(nullptr, Vector4());
		if (RenderingServer::get_singleton()) {
			_set_bend_map(Vector4(), Vector4());
		}
	}
}

void free_bend_map() {
	bend_map_texture.unref();
	bend_map_owner = nullptr;
}

} // namespace VegetationMotionBound
