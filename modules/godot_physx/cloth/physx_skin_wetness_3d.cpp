/**************************************************************************/
/*  physx_skin_wetness_3d.cpp                                             */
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

#include "physx_skin_wetness_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "scene/3d/visual_instance_3d.h"

#include "modules/world/world_contracts.h"

void PhysXSkinWetness3D::_collect(Node *p_node) {
	if (GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(p_node)) {
		targets.push_back(gi->get_instance_id());
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect(p_node->get_child(i));
	}
}

void PhysXSkinWetness3D::_refresh_targets() {
	targets.clear();
	targets_age = 0.0;
	Node *root = is_inside_tree() ? get_node_or_null(body_root) : nullptr;
	if (root != nullptr) {
		_collect(root);
	}
	sent = Vector4(-1.0f, -1.0f, -1.0f, -1.0f); // new meshes get the state
}

AABB PhysXSkinWetness3D::_body_box() const {
	AABB box;
	bool any = false;
	for (const ObjectID &id : targets) {
		const GeometryInstance3D *gi = ObjectDB::get_instance<GeometryInstance3D>(id);
		if (gi == nullptr || !gi->is_visible_in_tree()) {
			continue;
		}
		const AABB b = gi->get_global_transform().xform(gi->get_aabb());
		box = any ? box.merge(b) : b;
		any = true;
	}
	if (!any) {
		box = AABB(get_global_position() - Vector3(0.25f, 0.0f, 0.25f), Vector3(0.5f, 1.75f, 0.5f));
	}
	return box;
}

void PhysXSkinWetness3D::_send(bool p_force) {
	const Vector4 v(wet.wetness, wet.wade_line, wet.wade_wet, 0.0f);
	if (!p_force && Math::abs(v.x - sent.x) < 0.005f && Math::abs(v.y - sent.y) < 0.002f && Math::abs(v.z - sent.z) < 0.005f) {
		return;
	}
	sent = v;
	for (const ObjectID &id : targets) {
		if (GeometryInstance3D *gi = ObjectDB::get_instance<GeometryInstance3D>(id)) {
			gi->set_instance_shader_parameter(SNAME("body_wet"), v);
		}
	}
}

void PhysXSkinWetness3D::_step(double p_delta) {
	targets_age += p_delta;
	if (targets_age > 1.0) {
		_refresh_targets();
	}
	const AABB box = _body_box();
	Vector3 wind;
	if (const WorldWeather *wm = WorldContracts::weather(); wm->has_provider()) {
		wind = wm->wind_at(box.get_center());
	}
	bool update_catch = false;
	wet.step(this, box, wind, (float)p_delta, skin_capacity, weather_wetting, update_catch, 1.0f, skin_temperature, false);
	if (update_catch) {
		// An upright figure faces every way: rain through its width at the drops' slant spread over pi times that width
		// on its sides, and all that falls on its shoulders and head (the worn cloth's catch, physx.md).
		const float u = Vector2(wind.x, wind.z).length();
		const float sigma = 0.3f * u + 0.5f;
		const float slant = Math::sqrt(u * u + sigma * sigma) / ClothWetness::DROP_SPEED;
		wet.rain_catch = 0.15f + 0.85f * slant / Math::PI;
	}
	_send(false);
}

void PhysXSkinWetness3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			_refresh_targets();
			_send(true);
			set_physics_process_internal(!Engine::get_singleton()->is_editor_hint());
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			_step(get_physics_process_delta_time());
		} break;
		case NOTIFICATION_EXIT_TREE: {
			targets.clear();
		} break;
	}
}

void PhysXSkinWetness3D::set_body_root(const NodePath &p_path) {
	body_root = p_path;
	if (is_inside_tree()) {
		_refresh_targets();
		_send(true);
	}
}

void PhysXSkinWetness3D::set_skin_capacity(float p_kg_m2) {
	skin_capacity = MAX(p_kg_m2, 0.001f);
}

void PhysXSkinWetness3D::set_skin_temperature(float p_celsius) {
	skin_temperature = CLAMP(p_celsius, -20.0f, 45.0f);
}

void PhysXSkinWetness3D::set_weather_wetting(bool p_enable) {
	weather_wetting = p_enable;
}

void PhysXSkinWetness3D::set_wetness(float p_wetness) {
	wet.wetness = CLAMP(p_wetness, 0.0f, 1.0f);
	if (is_inside_tree()) {
		_send(true);
	}
}

void PhysXSkinWetness3D::soak_to(float p_world_y) {
	if (is_inside_tree() && targets.is_empty()) {
		_refresh_targets();
	}
	const AABB box = _body_box();
	const float tall = MAX(box.size.y, 0.01f);
	wet.wade_depth = CLAMP(MAX(wet.wade_depth, p_world_y - box.position.y), 0.0f, tall);
	wet.wade_wet = wet.wade_depth > 0.0f ? 1.0f : wet.wade_wet;
	wet.wade_share = CLAMP(wet.wade_depth / tall, 0.0f, 1.0f);
	wet.wade_line = wet.wade_wet > 0.0f ? box.position.y + wet.wade_depth : -1.0e6f;
	if (is_inside_tree()) {
		_send(true);
	}
}

void PhysXSkinWetness3D::dry() {
	wet.wetness = 0.0f;
	wet.wade_wet = 0.0f;
	wet.wade_depth = 0.0f;
	wet.wade_share = 0.0f;
	wet.wade_line = -1.0e6f;
	if (is_inside_tree()) {
		_send(true);
	}
}

void PhysXSkinWetness3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_body_root", "path"), &PhysXSkinWetness3D::set_body_root);
	ClassDB::bind_method(D_METHOD("get_body_root"), &PhysXSkinWetness3D::get_body_root);
	ClassDB::bind_method(D_METHOD("set_skin_capacity", "kg_per_m2"), &PhysXSkinWetness3D::set_skin_capacity);
	ClassDB::bind_method(D_METHOD("get_skin_capacity"), &PhysXSkinWetness3D::get_skin_capacity);
	ClassDB::bind_method(D_METHOD("set_skin_temperature", "celsius"), &PhysXSkinWetness3D::set_skin_temperature);
	ClassDB::bind_method(D_METHOD("get_skin_temperature"), &PhysXSkinWetness3D::get_skin_temperature);
	ClassDB::bind_method(D_METHOD("set_weather_wetting", "enable"), &PhysXSkinWetness3D::set_weather_wetting);
	ClassDB::bind_method(D_METHOD("is_weather_wetting"), &PhysXSkinWetness3D::is_weather_wetting);
	ClassDB::bind_method(D_METHOD("set_wetness", "wetness"), &PhysXSkinWetness3D::set_wetness);
	ClassDB::bind_method(D_METHOD("get_wetness"), &PhysXSkinWetness3D::get_wetness);
	ClassDB::bind_method(D_METHOD("get_wade_line"), &PhysXSkinWetness3D::get_wade_line);
	ClassDB::bind_method(D_METHOD("get_wade_wetness"), &PhysXSkinWetness3D::get_wade_wetness);
	ClassDB::bind_method(D_METHOD("soak_to", "world_y"), &PhysXSkinWetness3D::soak_to);
	ClassDB::bind_method(D_METHOD("dry"), &PhysXSkinWetness3D::dry);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "body_root"), "set_body_root", "get_body_root");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "skin_capacity", PROPERTY_HINT_RANGE, "0.001,1,0.001,suffix:kg/m²"), "set_skin_capacity", "get_skin_capacity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "skin_temperature", PROPERTY_HINT_RANGE, "-20,45,0.1,suffix:°C"), "set_skin_temperature", "get_skin_temperature");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "weather_wetting"), "set_weather_wetting", "is_weather_wetting");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetness", PROPERTY_HINT_RANGE, "0,1,0.01", PROPERTY_USAGE_EDITOR), "set_wetness", "get_wetness");
}
