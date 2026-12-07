/**************************************************************************/
/*  streaming_source_3d.cpp                                               */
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

#include "streaming_source_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

LocalVector<StreamingSource3D *> StreamingSource3D::registry;

static Vector3 _closest_on_segment(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_p) {
	const Vector3 ab = p_b - p_a;
	const real_t len2 = ab.length_squared();
	if (len2 <= CMP_EPSILON) {
		return p_a;
	}
	return p_a + ab * CLAMP((p_p - p_a).dot(ab) / len2, real_t(0.0), real_t(1.0));
}

static Vector2 _clamp_to_rect(const Rect2 &p_rect, const Vector2 &p_p) {
	return Vector2(CLAMP(p_p.x, p_rect.position.x, p_rect.position.x + p_rect.size.x), CLAMP(p_p.y, p_rect.position.y, p_rect.position.y + p_rect.size.y));
}

real_t StreamingView::distance_to(const Vector3 &p_point) const {
	return _closest_on_segment(from, to, p_point).distance_to(p_point);
}

real_t StreamingView::distance_xz(const Vector2 &p_point) const {
	const Vector3 q = _closest_on_segment(Vector3(from.x, 0, from.z), Vector3(to.x, 0, to.z), Vector3(p_point.x, 0, p_point.y));
	return Vector2(q.x, q.z).distance_to(p_point);
}

// The rect's distance to the segment: the segment's point nearest the rect's centre, the rect's point nearest that,
// and once more (exact for a point source; within the rect's size of exact along a long lead).
real_t StreamingView::distance_xz(const Rect2 &p_rect) const {
	const Vector3 a(from.x, 0, from.z), b(to.x, 0, to.z);
	Vector2 r = p_rect.get_center();
	Vector3 q;
	for (int i = 0; i < 2; i++) {
		q = _closest_on_segment(a, b, Vector3(r.x, 0, r.y));
		r = _clamp_to_rect(p_rect, Vector2(q.x, q.z));
	}
	return r.distance_to(Vector2(q.x, q.z));
}

void StreamingViews::read(uint32_t p_system, real_t p_own_range, const Node3D *p_default, const Transform3D &p_to_local) {
	views.clear();
	if (p_default && p_default->is_inside_tree()) {
		StreamingView v;
		v.from = p_to_local.xform(p_default->get_global_position());
		v.to = v.from;
		v.reach = p_own_range;
		views.push_back(v);
	}
	StreamingSource3D::read_all(p_system, p_own_range, p_to_local, views);
}

real_t StreamingViews::margin(const Vector3 &p_point, int *r_view) const {
	real_t best = Math::INF;
	for (uint32_t i = 0; i < views.size(); i++) {
		const real_t m = views[i].distance_to(p_point) - views[i].reach;
		if (m < best) {
			best = m;
			if (r_view) {
				*r_view = int(i);
			}
		}
	}
	return best;
}

real_t StreamingViews::margin_xz(const Vector2 &p_point, int *r_view) const {
	real_t best = Math::INF;
	for (uint32_t i = 0; i < views.size(); i++) {
		const real_t m = views[i].distance_xz(p_point) - views[i].reach;
		if (m < best) {
			best = m;
			if (r_view) {
				*r_view = int(i);
			}
		}
	}
	return best;
}

real_t StreamingViews::margin_xz(const Rect2 &p_rect, int *r_view) const {
	real_t best = Math::INF;
	for (uint32_t i = 0; i < views.size(); i++) {
		const real_t m = views[i].distance_xz(p_rect) - views[i].reach;
		if (m < best) {
			best = m;
			if (r_view) {
				*r_view = int(i);
			}
		}
	}
	return best;
}

real_t StreamingViews::distance(const Vector3 &p_point) const {
	real_t best = Math::INF;
	for (const StreamingView &v : views) {
		best = MIN(best, v.distance_to(p_point));
	}
	return best;
}

real_t StreamingViews::distance_xz(const Rect2 &p_rect) const {
	real_t best = Math::INF;
	for (const StreamingView &v : views) {
		best = MIN(best, v.distance_xz(p_rect));
	}
	return best;
}

real_t StreamingViews::order_xz(const Rect2 &p_rect) const {
	real_t best = Math::INF;
	for (const StreamingView &v : views) {
		const real_t d = v.distance_xz(p_rect);
		if (d <= v.reach) {
			best = MIN(best, real_t(v.priority) + real_t(0.999) * (v.reach > 0.0 ? d / v.reach : real_t(0.0)));
		}
	}
	return best;
}

void StreamingSource3D::read_all(uint32_t p_system, real_t p_own_range, const Transform3D &p_to_local, LocalVector<StreamingView> &r_views) {
	for (const StreamingSource3D *s : registry) {
		if (!s->enabled || !(s->systems & p_system) || !s->is_inside_tree()) {
			continue;
		}
		StreamingView v;
		const Vector3 p = s->get_global_position();
		v.from = p_to_local.xform(p);
		v.to = p_to_local.xform(p + s->velocity * s->lead_time);
		v.reach = s->radius > 0.0 ? s->radius : p_own_range * s->range_scale;
		v.scale = s->radius > 0.0 ? real_t(0.0) : s->range_scale;
		v.priority = uint8_t(s->priority);
		v.source = s->get_instance_id();
		r_views.push_back(v);
	}
}

Array StreamingSource3D::get_views(uint32_t p_system, real_t p_own_range, Node3D *p_default) {
	StreamingViews sv;
	sv.read(p_system, p_own_range, p_default);
	Array r;
	for (const StreamingView &v : sv.views) {
		Dictionary d;
		d["from"] = v.from;
		d["to"] = v.to;
		d["reach"] = v.reach;
		d["priority"] = int(v.priority);
		d["source"] = v.source.is_valid() ? Variant(ObjectDB::get_instance(v.source)) : Variant();
		r.push_back(d);
	}
	return r;
}

void StreamingSource3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			registry.push_back(this);
			last_position = get_global_position();
			last_frame = Engine::get_singleton()->get_process_frames();
			velocity = Vector3();
			set_process_internal(true);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			registry.erase(this);
			set_process_internal(false);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			// The velocity over the last frame, eased over about a quarter second so a hitch does not fling the lead.
			const Vector3 p = get_global_position();
			const double dt = get_process_delta_time();
			if (dt > 0.0) {
				const Vector3 v = (p - last_position) / real_t(dt);
				const real_t k = real_t(1.0 - Math::exp(-dt / 0.25));
				velocity = velocity.lerp(v, k);
			}
			last_position = p;
		} break;
	}
}

void StreamingSource3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &StreamingSource3D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &StreamingSource3D::is_enabled);
	ClassDB::bind_method(D_METHOD("set_radius", "radius"), &StreamingSource3D::set_radius);
	ClassDB::bind_method(D_METHOD("get_radius"), &StreamingSource3D::get_radius);
	ClassDB::bind_method(D_METHOD("set_range_scale", "scale"), &StreamingSource3D::set_range_scale);
	ClassDB::bind_method(D_METHOD("get_range_scale"), &StreamingSource3D::get_range_scale);
	ClassDB::bind_method(D_METHOD("set_priority", "priority"), &StreamingSource3D::set_priority);
	ClassDB::bind_method(D_METHOD("get_priority"), &StreamingSource3D::get_priority);
	ClassDB::bind_method(D_METHOD("set_systems", "systems"), &StreamingSource3D::set_systems);
	ClassDB::bind_method(D_METHOD("get_systems"), &StreamingSource3D::get_systems);
	ClassDB::bind_method(D_METHOD("set_lead_time", "seconds"), &StreamingSource3D::set_lead_time);
	ClassDB::bind_method(D_METHOD("get_lead_time"), &StreamingSource3D::get_lead_time);
	ClassDB::bind_method(D_METHOD("get_streaming_velocity"), &StreamingSource3D::get_streaming_velocity);
	ClassDB::bind_static_method("StreamingSource3D", D_METHOD("get_views", "system", "own_range", "default_viewer"), &StreamingSource3D::get_views);
	ClassDB::bind_static_method("StreamingSource3D", D_METHOD("get_source_count"), &StreamingSource3D::get_source_count);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radius", PROPERTY_HINT_RANGE, "0,20000,1,or_greater,suffix:m"), "set_radius", "get_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "range_scale", PROPERTY_HINT_RANGE, "0,4,0.05,or_greater"), "set_range_scale", "get_range_scale");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "priority", PROPERTY_HINT_RANGE, "0,255,1"), "set_priority", "get_priority");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "systems", PROPERTY_HINT_FLAGS, "Terrain,Terrain Collision,Vegetation,Grass,Rocks,PhysX,Cells"), "set_systems", "get_systems");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lead_time", PROPERTY_HINT_RANGE, "0,30,0.1,or_greater,suffix:s"), "set_lead_time", "get_lead_time");

	BIND_BITFIELD_FLAG(SYSTEM_TERRAIN);
	BIND_BITFIELD_FLAG(SYSTEM_TERRAIN_COLLISION);
	BIND_BITFIELD_FLAG(SYSTEM_VEGETATION);
	BIND_BITFIELD_FLAG(SYSTEM_GRASS);
	BIND_BITFIELD_FLAG(SYSTEM_ROCKS);
	BIND_BITFIELD_FLAG(SYSTEM_PHYSX);
	BIND_BITFIELD_FLAG(SYSTEM_CELLS);
	BIND_BITFIELD_FLAG(SYSTEM_ALL);
}

StreamingSource3D::StreamingSource3D() {
}
