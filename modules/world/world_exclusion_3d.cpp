/**************************************************************************/
/*  world_exclusion_3d.cpp                                                */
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

#include "world_exclusion_3d.h"

#include "world_contracts.h"

#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/resources/curve.h"

LocalVector<WorldExclusion3D *> WorldExclusion3D::registry;
LocalVector<WorldExclusionSource *> WorldExclusion3D::sources;

void WorldExclusion3D::register_source(WorldExclusionSource *p_source) {
	if (p_source && !sources.has(p_source)) {
		sources.push_back(p_source);
	}
}

void WorldExclusion3D::unregister_source(WorldExclusionSource *p_source) {
	sources.erase(p_source);
}

namespace {
inline float edge_weight(real_t p_inside, real_t p_fade) {
	// p_inside: metres inside the edge (negative outside).
	if (p_inside <= 0.0) {
		return 0.0f;
	}
	if (p_fade <= 0.0 || p_inside >= p_fade) {
		return 1.0f;
	}
	const float t = float(p_inside / p_fade);
	return t * t * (3.0f - 2.0f * t);
}

real_t segment_distance(const Vector2 &p, const Vector2 &a, const Vector2 &b) {
	const Vector2 ab = b - a;
	const real_t l2 = ab.length_squared();
	const real_t t = l2 > 0.0 ? CLAMP((p - a).dot(ab) / l2, real_t(0.0), real_t(1.0)) : real_t(0.0);
	return p.distance_to(a + ab * t);
}
} // namespace

float WorldExclusionShape::keep_out(const Vector2 &p_xz) const {
	if (!bounds.has_point(p_xz)) {
		return 0.0f;
	}
	switch (type) {
		case TYPE_BOX: {
			const Vector2 l = to_local.xform(p_xz);
			// Inside distance in local units scaled back to metres by the frame's scale.
			const real_t sx = 1.0 / MAX(to_local.get_scale().x, real_t(1e-6));
			const real_t sz = 1.0 / MAX(to_local.get_scale().y, real_t(1e-6));
			const real_t in = MIN((half.x - Math::abs(l.x)) * sx, (half.y - Math::abs(l.y)) * sz);
			return edge_weight(in, fade);
		}
		case TYPE_AREA: {
			if (points.size() < 3) {
				return 0.0f;
			}
			real_t d = 1e30;
			const int n = points.size();
			for (int i = 0; i < n; i++) {
				d = MIN(d, segment_distance(p_xz, points[i], points[(i + 1) % n]));
			}
			const bool inside = Geometry2D::is_point_in_polygon(p_xz, points);
			return inside ? edge_weight(d, fade) : 0.0f;
		}
		case TYPE_GRID: {
			const Vector2 l = to_local.xform(p_xz);
			const int n = grid_size.x * grid_size.y;
			if (l.x < 0.0 || l.y < 0.0 || l.x > real_t(grid_size.x - 1) || l.y > real_t(grid_size.y - 1) || grid.size() < n || grid_cover.size() < n) {
				return 0.0f;
			}
			const int i = MIN(int(l.x), grid_size.x - 2), j = MIN(int(l.y), grid_size.y - 2);
			const float u = float(l.x - i), v = float(l.y - j);
			auto at = [&](int p_i, int p_j) {
				const int k = p_j * grid_size.x + p_i;
				return ((grid[k] & grid_kind) ? MAX(int(grid_cover[k]), 128) : MIN(int(grid_cover[k]), 127)) / 255.0f;
			};
			const float c = Math::lerp(Math::lerp(at(i, j), at(i + 1, j), u), Math::lerp(at(i, j + 1), at(i + 1, j + 1), u), v);
			// The band over which TerrainMaterial3D's turned soil closes (tm_turned_cover), so plants thin as it shows.
			return Math::smoothstep(0.4f, 0.6f, c);
		}
		case TYPE_TRACK: {
			real_t d = 1e30;
			for (int i = 0; i + 1 < points.size(); i++) {
				d = MIN(d, segment_distance(p_xz, points[i], points[i + 1]));
			}
			return edge_weight(half_width - d, fade);
		}
	}
	return 0.0f;
}

bool WorldExclusions::any_in(const Rect2 &p_rect) const {
	if (!fills.is_empty()) {
		return true; // outside its fills a filled system is kept out
	}
	for (const WorldExclusionShape &s : shapes) {
		if (s.bounds.intersects(p_rect)) {
			return true;
		}
	}
	return false;
}

float WorldExclusions::keep_out(const Vector2 &p_xz) const {
	float k = 0.0f;
	if (!fills.is_empty()) {
		float in = 0.0f;
		for (const WorldExclusionShape &s : fills) {
			in = MAX(in, s.keep_out(p_xz));
			if (in >= 1.0f) {
				break;
			}
		}
		k = 1.0f - in;
		if (k >= 1.0f) {
			return k;
		}
	}
	for (const WorldExclusionShape &s : shapes) {
		k = MAX(k, s.keep_out(p_xz));
		if (k >= 1.0f) {
			break;
		}
	}
	return k;
}

void WorldExclusions::read(uint32_t p_kind, ObjectID p_reader) {
	shapes.clear();
	fills.clear();
	WorldExclusion3D::read_all(p_kind, shapes, p_reader, &fills);
}

void WorldExclusion3D::read_all(uint32_t p_kind, LocalVector<WorldExclusionShape> &r_shapes, ObjectID p_reader, LocalVector<WorldExclusionShape> *r_fills) {
	for (const WorldExclusion3D *e : registry) {
		const ObjectID target = e->get_fill_target();
		if (target.is_valid() && target == p_reader) {
			if (r_fills) {
				WorldExclusionShape s = e->get_shape();
				s.fill_target = target;
				if (s.bounds.has_area()) {
					r_fills->push_back(s);
				}
			}
			continue;
		}
		if (e->kinds & p_kind) {
			WorldExclusionShape s = e->get_shape();
			if (s.bounds.has_area()) {
				r_shapes.push_back(s);
			}
		}
	}
	for (const WorldExclusionSource *src : sources) {
		const uint32_t from = r_shapes.size();
		src->exclusion_shapes(p_kind, r_shapes);
		for (uint32_t i = from; i < r_shapes.size(); i++) {
			r_shapes[i].grid_kind = p_kind;
		}
	}
}

WorldExclusionShape WorldExclusion3D::get_shape() const {
	WorldExclusionShape s;
	s.kinds = kinds;
	s.fade = fade;
	const Transform3D xf = is_inside_tree() ? get_global_transform() : get_transform();
	const Ref<Curve3D> c = get_curve();
	const int count = c.is_valid() ? c->get_point_count() : 0;
	if (count >= 2) {
		// The baked curve, so Bezier handles shape the area as drawn.
		const PackedVector3Array baked = c->get_baked_points();
		const PackedVector3Array &pts = baked.size() >= 2 ? baked : PackedVector3Array();
		for (int i = 0; i < pts.size(); i++) {
			const Vector3 w = xf.xform(pts[i]);
			s.points.push_back(Vector2(w.x, w.z));
		}
		if (s.points.is_empty()) {
			for (int i = 0; i < count; i++) {
				const Vector3 w = xf.xform(c->get_point_position(i));
				s.points.push_back(Vector2(w.x, w.z));
			}
		}
		s.type = closed && count >= 3 ? WorldExclusionShape::TYPE_AREA : WorldExclusionShape::TYPE_TRACK;
		s.half_width = width * 0.5;
		Rect2 b(s.points[0], Vector2());
		for (const Vector2 &p : s.points) {
			b.expand_to(p);
		}
		s.bounds = b.grow(s.type == WorldExclusionShape::TYPE_TRACK ? s.half_width : real_t(0.0));
		return s;
	}
	s.type = WorldExclusionShape::TYPE_BOX;
	s.half = size * 0.5;
	// The node's frame in x, z: x axis, z axis and origin.
	const Vector3 ax = xf.basis.get_column(0);
	const Vector3 az = xf.basis.get_column(2);
	const Transform2D frame(Vector2(ax.x, ax.z), Vector2(az.x, az.z), Vector2(xf.origin.x, xf.origin.z));
	s.to_local = frame.affine_inverse();
	Rect2 b;
	for (int i = 0; i < 4; i++) {
		const Vector2 corner = frame.xform(Vector2(i & 1 ? s.half.x : -s.half.x, i & 2 ? s.half.y : -s.half.y));
		if (i == 0) {
			b = Rect2(corner, Vector2());
		} else {
			b.expand_to(corner);
		}
	}
	s.bounds = b;
	return s;
}

float WorldExclusion3D::get_keep_out_at(const Vector3 &p_position) const {
	return get_shape().keep_out(Vector2(p_position.x, p_position.z));
}

// Something about the area changed: announce the old and new ground once, at the end of the frame.
void WorldExclusion3D::_changed() {
	update_gizmos();
	if (!is_inside_tree() || change_queued) {
		return;
	}
	change_queued = true;
	callable_mp(this, &WorldExclusion3D::_announce).call_deferred();
}

void WorldExclusion3D::_announce() {
	change_queued = false;
	const Rect2 now = is_inside_tree() ? get_shape().bounds : Rect2();
	Rect2 area = published;
	if (now.has_area()) {
		area = area.has_area() ? area.merge(now) : now;
	}
	published = now;
	if (area.has_area() && WorldContracts::get_singleton()) {
		WorldContracts::get_singleton()->emit_signal(SNAME("exclusions_changed"), area);
	}
}

void WorldExclusion3D::_curve_changed() {
	_changed();
}

void WorldExclusion3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			registry.push_back(this);
			set_notify_transform(true);
			const Callable cb = callable_mp(this, &WorldExclusion3D::_curve_changed);
			if (!is_connected(SNAME("curve_changed"), cb)) {
				connect(SNAME("curve_changed"), cb);
			}
			_changed();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			registry.erase(this);
			if (published.has_area() && WorldContracts::get_singleton()) {
				WorldContracts::get_singleton()->emit_signal(SNAME("exclusions_changed"), published);
			}
			published = Rect2();
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			_changed();
		} break;
	}
}

void WorldExclusion3D::set_kinds(uint32_t p_kinds) {
	if (kinds == p_kinds) {
		return;
	}
	// Both the systems that kept out and those that now keep out place this ground again.
	kinds = p_kinds;
	_changed();
}

void WorldExclusion3D::set_closed(bool p_closed) {
	closed = p_closed;
	_changed();
}

void WorldExclusion3D::set_size(const Vector2 &p_size) {
	size = p_size.max(Vector2());
	_changed();
}

void WorldExclusion3D::set_width(real_t p_width) {
	width = MAX(p_width, real_t(0.0));
	_changed();
}

void WorldExclusion3D::set_fade(real_t p_fade) {
	fade = MAX(p_fade, real_t(0.0));
	_changed();
}

PackedStringArray WorldExclusion3D::get_configuration_warnings() const {
	PackedStringArray w = Path3D::get_configuration_warnings();
	if (kinds == 0) {
		w.push_back(RTR("Keeps nothing out: pick at least one of plants, grass and rocks in Kinds."));
	}
	return w;
}

void WorldExclusion3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_kinds", "kinds"), &WorldExclusion3D::set_kinds);
	ClassDB::bind_method(D_METHOD("get_kinds"), &WorldExclusion3D::get_kinds);
	ClassDB::bind_method(D_METHOD("set_closed", "closed"), &WorldExclusion3D::set_closed);
	ClassDB::bind_method(D_METHOD("is_closed"), &WorldExclusion3D::is_closed);
	ClassDB::bind_method(D_METHOD("set_size", "size"), &WorldExclusion3D::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &WorldExclusion3D::get_size);
	ClassDB::bind_method(D_METHOD("set_width", "width"), &WorldExclusion3D::set_width);
	ClassDB::bind_method(D_METHOD("get_width"), &WorldExclusion3D::get_width);
	ClassDB::bind_method(D_METHOD("set_fade", "fade"), &WorldExclusion3D::set_fade);
	ClassDB::bind_method(D_METHOD("get_fade"), &WorldExclusion3D::get_fade);
	ClassDB::bind_method(D_METHOD("get_keep_out_at", "position"), &WorldExclusion3D::get_keep_out_at);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "kinds", PROPERTY_HINT_FLAGS, "Plants,Grass,Rocks"), "set_kinds", "get_kinds");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "closed"), "set_closed", "is_closed");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:m"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "width", PROPERTY_HINT_RANGE, "0,100,0.1,or_greater,suffix:m"), "set_width", "get_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade", PROPERTY_HINT_RANGE, "0,50,0.1,or_greater,suffix:m"), "set_fade", "get_fade");

	BIND_ENUM_CONSTANT(KIND_PLANTS);
	BIND_ENUM_CONSTANT(KIND_GRASS);
	BIND_ENUM_CONSTANT(KIND_ROCKS);
}

WorldExclusion3D::WorldExclusion3D() {
}

// WorldFill3D

ObjectID WorldFill3D::get_fill_target() const {
	if (!is_inside_tree() || field.is_empty()) {
		return ObjectID();
	}
	const Node *n = get_node_or_null(field);
	return n ? n->get_instance_id() : ObjectID();
}

void WorldFill3D::set_field(const NodePath &p_field) {
	if (field == p_field) {
		return;
	}
	field = p_field;
	update_configuration_warnings();
	// The old field grows again outside, the new one only inside: both place the world again.
	if (is_inside_tree() && WorldContracts::get_singleton()) {
		WorldContracts::get_singleton()->emit_signal(SNAME("exclusions_changed"), Rect2(Vector2(-1.0e7, -1.0e7), Vector2(2.0e7, 2.0e7)));
	}
	_changed();
}

void WorldFill3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
		case NOTIFICATION_EXIT_TREE: {
			// A field gaining or losing its first fill changes outside the outline too.
			if (!field.is_empty() && WorldContracts::get_singleton()) {
				WorldContracts::get_singleton()->emit_signal(SNAME("exclusions_changed"), Rect2(Vector2(-1.0e7, -1.0e7), Vector2(2.0e7, 2.0e7)));
			}
		} break;
	}
}

PackedStringArray WorldFill3D::get_configuration_warnings() const {
	PackedStringArray w = Path3D::get_configuration_warnings();
	if (field.is_empty()) {
		w.push_back(RTR("Name the field that grows inside this outline (a VegetationField3D, GrassField3D or RockField3D)."));
	} else if (is_inside_tree() && !get_node_or_null(field)) {
		w.push_back(RTR("The field path does not lead to a node."));
	}
	return w;
}

void WorldFill3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_field", "field"), &WorldFill3D::set_field);
	ClassDB::bind_method(D_METHOD("get_field"), &WorldFill3D::get_field);
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "field", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "VegetationField3D,GrassField3D,RockField3D"), "set_field", "get_field");
}

WorldFill3D::WorldFill3D() {
	set_kinds(KIND_PLANTS | KIND_GRASS); // clears the other plants and the grass inside; stones stay
}
