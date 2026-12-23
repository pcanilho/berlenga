/**************************************************************************/
/*  terrain_river_3d.cpp                                                  */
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

#include "terrain_river_3d.h"

#include "terrain_generator_3d.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/resources/curve.h"

PackedVector2Array TerrainRiver3D::get_course(real_t p_spacing) const {
	PackedVector2Array out;
	const Ref<Curve3D> c = get_curve();
	if (c.is_null() || c->get_point_count() < 2) {
		return out;
	}
	const Transform3D xf = is_inside_tree() ? get_global_transform() : get_transform();
	const real_t len = c->get_baked_length();
	const real_t step = MAX(p_spacing, real_t(0.25));
	const int count = MAX(int(Math::ceil(len / step)), 1);
	for (int i = 0; i <= count; i++) {
		const Vector3 w = xf.xform(c->sample_baked(len * real_t(i) / real_t(count)));
		out.push_back(Vector2(w.x, w.z));
	}
	return out;
}

Rect2 TerrainRiver3D::get_world_rect() const {
	const PackedVector2Array pts = get_course(MAX(width, real_t(1.0)));
	if (pts.is_empty()) {
		return Rect2();
	}
	Rect2 r(pts[0], Vector2());
	for (const Vector2 &p : pts) {
		r.expand_to(p);
	}
	return r.grow(width * 1.5 + 2.0);
}

// Something changed: tell the generator once, at the end of the frame, about the ground before and after.
void TerrainRiver3D::_changed() {
	update_configuration_warnings();
	if (!is_inside_tree() || change_queued) {
		return;
	}
	change_queued = true;
	callable_mp(this, &TerrainRiver3D::_announce).call_deferred();
}

void TerrainRiver3D::_announce() {
	change_queued = false;
	const Rect2 now = is_inside_tree() && enabled ? get_world_rect() : Rect2();
	Rect2 area = published;
	if (now.has_area()) {
		area = area.has_area() ? area.merge(now) : now;
	}
	published = now;
	if (!area.has_area() || !is_inside_tree()) {
		return;
	}
	for (Node *p = get_parent(); p; p = p->get_parent()) {
		if (TerrainGenerator3D *g = Object::cast_to<TerrainGenerator3D>(p)) {
			g->touch_up_changed(area);
			return;
		}
	}
}

void TerrainRiver3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_notify_transform(true);
			const Callable cb = callable_mp(this, &TerrainRiver3D::_changed);
			if (!is_connected(SNAME("curve_changed"), cb)) {
				connect(SNAME("curve_changed"), cb);
			}
			_changed();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			// The ground it cut goes back: the generator's touch-ups run again over it.
			for (Node *p = get_parent(); p && published.has_area(); p = p->get_parent()) {
				if (TerrainGenerator3D *g = Object::cast_to<TerrainGenerator3D>(p)) {
					g->touch_up_changed(published);
					break;
				}
			}
			published = Rect2();
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			_changed();
		} break;
	}
}

#define RIVER_SETTER(m_name, m_member, m_min)                  \
	void TerrainRiver3D::set_##m_name(real_t p_value) {        \
		p_value = MAX(p_value, real_t(m_min));                 \
		if (m_member == p_value) {                             \
			return;                                            \
		}                                                      \
		m_member = p_value;                                    \
		_changed();                                            \
	}

RIVER_SETTER(width, width, 0.5)
RIVER_SETTER(depth, depth, 0.1)
RIVER_SETTER(discharge, discharge, 0.01)
RIVER_SETTER(min_slope, min_slope, 0.0)
RIVER_SETTER(fall_height, fall_height, 0.0)
RIVER_SETTER(step_slope, step_slope, 0.0)
RIVER_SETTER(pool_depth, pool_depth, 0.0)

#undef RIVER_SETTER

void TerrainRiver3D::set_enabled(bool p_enabled) {
	if (enabled == p_enabled) {
		return;
	}
	enabled = p_enabled;
	_changed();
}

PackedStringArray TerrainRiver3D::get_configuration_warnings() const {
	PackedStringArray warnings = Path3D::get_configuration_warnings();
	bool under = false;
	for (const Node *p = get_parent(); p && !under; p = p->get_parent()) {
		under = Object::cast_to<TerrainGenerator3D>(p) != nullptr;
	}
	if (is_inside_tree() && !under) {
		warnings.push_back(RTR("A drawn river cuts the ground of a TerrainGenerator3D: make it a child of one."));
	}
	const Ref<Curve3D> c = get_curve();
	if (c.is_null() || c->get_point_count() < 2) {
		warnings.push_back(RTR("Draw the river with two or more points, from the spring to the mouth."));
	}
	return warnings;
}

void TerrainRiver3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_course", "spacing"), &TerrainRiver3D::get_course);
	ClassDB::bind_method(D_METHOD("get_world_rect"), &TerrainRiver3D::get_world_rect);
	ClassDB::bind_method(D_METHOD("set_width", "width"), &TerrainRiver3D::set_width);
	ClassDB::bind_method(D_METHOD("get_width"), &TerrainRiver3D::get_width);
	ClassDB::bind_method(D_METHOD("set_depth", "depth"), &TerrainRiver3D::set_depth);
	ClassDB::bind_method(D_METHOD("get_depth"), &TerrainRiver3D::get_depth);
	ClassDB::bind_method(D_METHOD("set_discharge", "discharge"), &TerrainRiver3D::set_discharge);
	ClassDB::bind_method(D_METHOD("get_discharge"), &TerrainRiver3D::get_discharge);
	ClassDB::bind_method(D_METHOD("set_min_slope", "slope"), &TerrainRiver3D::set_min_slope);
	ClassDB::bind_method(D_METHOD("get_min_slope"), &TerrainRiver3D::get_min_slope);
	ClassDB::bind_method(D_METHOD("set_fall_height", "height"), &TerrainRiver3D::set_fall_height);
	ClassDB::bind_method(D_METHOD("get_fall_height"), &TerrainRiver3D::get_fall_height);
	ClassDB::bind_method(D_METHOD("set_step_slope", "slope"), &TerrainRiver3D::set_step_slope);
	ClassDB::bind_method(D_METHOD("get_step_slope"), &TerrainRiver3D::get_step_slope);
	ClassDB::bind_method(D_METHOD("set_pool_depth", "depth"), &TerrainRiver3D::set_pool_depth);
	ClassDB::bind_method(D_METHOD("get_pool_depth"), &TerrainRiver3D::get_pool_depth);
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &TerrainRiver3D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &TerrainRiver3D::is_enabled);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "width", PROPERTY_HINT_RANGE, "0.5,200,0.1,or_greater,suffix:m"), "set_width", "get_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "depth", PROPERTY_HINT_RANGE, "0.1,20,0.05,or_greater,suffix:m"), "set_depth", "get_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "discharge", PROPERTY_HINT_RANGE, "0.01,1000,0.01,or_greater,suffix:m³/s"), "set_discharge", "get_discharge");
	ADD_GROUP("Falls", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_slope", PROPERTY_HINT_RANGE, "0,0.05,0.0005"), "set_min_slope", "get_min_slope");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "step_slope", PROPERTY_HINT_RANGE, "0,0.5,0.005"), "set_step_slope", "get_step_slope");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fall_height", PROPERTY_HINT_RANGE, "0,30,0.1,or_greater,suffix:m"), "set_fall_height", "get_fall_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pool_depth", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_pool_depth", "get_pool_depth");
}

TerrainRiver3D::TerrainRiver3D() {
}
