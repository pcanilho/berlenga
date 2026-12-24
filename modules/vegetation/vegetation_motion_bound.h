/**************************************************************************/
/*  vegetation_motion_bound.h                                             */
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

#include "core/io/image.h"
#include "core/math/aabb.h"
#include "core/math/rect2.h"
#include "core/math/vector2i.h"
#include "core/templates/local_vector.h"
#include "core/string/string_name.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/mesh.h"

// Motion bounds for cached sun shadows (docs/ideas/shadow-caching.md, "Swaying casters"): a plant whose material
// sways it declares how far it can move a vertex from rest (GeometryInstance3D.vertex_motion_bound); a cached cascade
// whose texels are much coarser than that keeps its shadow instead of redrawing it every frame. Anything that bends
// the plants other than the wind the bound covers (trample, ruts, mowing) redraws the pages it touches through
// bump_motion_version().
//
// Both calls go through the object's properties and methods by name, so a build without the motion bound API leaves
// them out and nothing else changes.
namespace VegetationMotionBound {

// The wind speed the bounds are worked out at (m/s): WeatherMap3D.get_wind_speed_bound() stepped up to a power of 1.1,
// so per-mesh bounds are reused while it gusts. 0 (the plant shaders' hard caps) without a weather map or under a
// snowpack (it presses the plants without saying where). Defined in vegetation_motion_bound.cpp.
float wind_speed_bound();

// GrassField3D.wind_response over its default 0.12, as the grass publishes it to every plant's shader (grass_wind.z):
// what the plants' lean is multiplied by, so what their bounds are too. 1 without a grass field.
float wind_response();
void set_wind_response(float p_response);

// The most the plant shader of p_mesh moves a vertex from rest at p_speed (metres, at record scale 1): an impostor
// quad's own lean when it is one (p_impostor, or p_mesh has the "impostor_of" meta), else
// PlantGenerator.get_bend_bounds()'s offset. 0 for meshes that do not sway.
float mesh_offset(const Ref<Mesh> &p_mesh, float p_speed, bool p_impostor = false);

// The plants a press (trample, ruts) can bend, besides each GrassField3D's own tiles.
inline const StringName &pressable_group() {
	static const StringName group("vegetation_pressable");
	return group;
}

// Everything that sways and declares its bound: grass tiles, plant cells, rigged trees and their far stand-ins. What
// changes their shape other than by the wind and a press (a fire) redraws them through shape_changed_in().
inline const StringName &swaying_group() {
	static const StringName group("vegetation_swaying");
	return group;
}

// Sets the bound (metres, -1: unknown, always redrawn) when it differs from the current one: setting it redraws the
// caster's cached pages, so it changes with the wind, not every frame.
inline void set_bound(GeometryInstance3D *p_instance, float p_metres) {
	static const StringName prop("vertex_motion_bound");
	if (!p_instance) {
		return;
	}
	if (!p_instance->is_in_group(swaying_group())) {
		p_instance->add_to_group(swaying_group());
	}
	bool valid = false;
	const Variant current = p_instance->get(prop, &valid);
	if (!valid || Math::is_equal_approx(float(current), p_metres)) {
		return;
	}
	p_instance->set(prop, p_metres);
}

inline void bump(GeometryInstance3D *p_instance) {
	static const StringName method("bump_motion_version");
	if (p_instance && p_instance->has_method(method)) {
		p_instance->call(method);
	}
}

// Every pressable plant whose box meets the ground rect (x, z).
inline void bump_pressable_in(SceneTree *p_tree, const Rect2 &p_rect) {
	if (!p_tree || p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f) {
		return;
	}
	for (Node *n : p_tree->get_nodes_in_group(pressable_group())) {
		GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(n);
		if (!gi || !gi->is_inside_tree()) {
			continue;
		}
		const AABB box = gi->get_global_transform().xform(gi->get_aabb());
		if (Rect2(box.position.x, box.position.z, box.size.x, box.size.z).intersects(p_rect, true)) {
			bump(gi);
		}
	}
}

// Every swaying caster whose box meets one of the ground rects (x, z).
void shape_changed_in(SceneTree *p_tree, const LocalVector<Rect2> &p_rects);

// Steps a bound up at once and down only once it has fallen by a fifth, so a gusting wind does not redraw the
// pages on every small change: the bound only ever needs to be at least the motion.
inline float settle(float p_current, float p_wanted) {
	if (p_current < 0.0f || p_wanted > p_current || p_wanted < p_current * 0.8f) {
		return p_wanted < 0.0f ? -1.0f : p_wanted * 1.1f; // a tenth of headroom over the computed motion
	}
	return p_current;
}

// One bend's step back upright. Under a thousandth it stands, so a field that is left alone comes to rest instead of
// changing by ever less for good. Returns its squared length.
inline float bend_relax(Vector2 &r_bend, float p_keep) {
	r_bend *= p_keep;
	const float l2 = r_bend.length_squared();
	if (l2 >= 1e-6f) {
		return l2;
	}
	r_bend = Vector2();
	return 0.0f;
}

// Whether any texel of a bend map (trample) holds a press.
inline bool bend_map_pressed(const LocalVector<Vector2> &p_map) {
	for (const Vector2 &b : p_map) {
		if (b != Vector2()) {
			return true;
		}
	}
	return false;
}

// The world rect (x, z) of the texels of a bend map (trample) that differ from the copy last sent, then the copy
// updated. A map that moved is compared where it lies in the world, nothing being pressed outside either rect: what
// follows the camera changes nothing by itself. False when nothing changed.
inline bool bend_map_changed(const LocalVector<Vector2> &p_now, Vector2i p_origin, int p_res, float p_texel, LocalVector<Vector2> &r_sent, Vector2i &r_sent_origin, Rect2 &r_rect) {
	if (r_sent.size() == p_now.size() && r_sent_origin == p_origin && memcmp(r_sent.ptr(), p_now.ptr(), p_now.size() * sizeof(Vector2)) == 0) {
		return false; // The common case: nothing pressed or rising.
	}
	const float size = p_res * p_texel;
	bool any = false;
	if ((int)r_sent.size() != p_res * p_res) {
		r_rect = Rect2(Vector2(p_origin) * p_texel, Vector2(size, size));
		any = true;
	} else {
		const Vector2i shift = p_origin - r_sent_origin; // A texel of the map now, in the sent one.
		Vector2i lo(INT32_MAX, INT32_MAX), hi(INT32_MIN, INT32_MIN); // World texels.
		bool wraps = false;
		const auto inside = [&](int p_x, int p_z) {
			return p_x >= 0 && p_z >= 0 && p_x < p_res && p_z < p_res;
		};
		const auto mark = [&](const Vector2i &p_at) {
			lo = lo.min(p_at);
			hi = hi.max(p_at);
			any = true;
		};
		for (int z = 0; z < p_res; z++) {
			for (int x = 0; x < p_res; x++) {
				const Vector2 now = p_now[z * p_res + x];
				const int sx = x + shift.x, sz = z + shift.y;
				if (now != (inside(sx, sz) ? r_sent[sz * p_res + sx] : Vector2())) {
					mark(p_origin + Vector2i(x, z));
				}
				const Vector2 sent = r_sent[z * p_res + x];
				if (sent != Vector2() && !inside(x - shift.x, z - shift.y)) {
					mark(r_sent_origin + Vector2i(x, z)); // Left behind.
				}
				if (shift != Vector2i() && (x == 0 || z == 0 || x == p_res - 1 || z == p_res - 1)) {
					wraps = wraps || now != Vector2() || sent != Vector2();
				}
			}
		}
		if (wraps) {
			// A press on the edge of a map that moved: the global's sampler repeats, so the opposite edge reads it too.
			r_rect = Rect2(Vector2(p_origin) * p_texel, Vector2(size, size)).merge(Rect2(Vector2(r_sent_origin) * p_texel, Vector2(size, size)));
			any = true;
		} else if (any) {
			r_rect = Rect2(Vector2(lo) * p_texel, Vector2(hi - lo + Vector2i(1, 1)) * p_texel);
		}
	}
	r_sent = p_now;
	r_sent_origin = p_origin;
	return any;
}

// The world rect (x, z origin, size) outside which every read of a bend map (trample) is exactly zero: the texels that
// hold any bend, grown by the bilinear filter's reach and a texel for rounding. Size 0: nothing is bent. Texels at the
// map's edge are read from the opposite one too (the global's sampler repeats), so an axis with one keeps its whole
// extent. Plants outside it skip the map (plant_pose()).
inline Vector4 bend_map_live_rect(const LocalVector<Vector2> &p_now, Vector2i p_origin, int p_res, float p_texel) {
	int x0 = p_res, z0 = p_res, x1 = -1, z1 = -1;
	for (int z = 0; z < p_res; z++) {
		for (int x = 0; x < p_res; x++) {
			if (p_now[z * p_res + x] != Vector2()) {
				x0 = MIN(x0, x);
				x1 = MAX(x1, x);
				z0 = MIN(z0, z);
				z1 = MAX(z1, z);
			}
		}
	}
	if (x1 < 0) {
		return Vector4();
	}
	if (x0 == 0 || x1 == p_res - 1) {
		x0 = 0;
		x1 = p_res - 1;
	}
	if (z0 == 0 || z1 == p_res - 1) {
		z0 = 0;
		z1 = p_res - 1;
	}
	return Vector4((p_origin.x + x0 - 2) * p_texel, (p_origin.y + z0 - 2) * p_texel, (x1 - x0 + 5) * p_texel, (z1 - z0 + 5) * p_texel);
}

// Publishes p_owner's bend map (trample) as the globals every PlantGenerator plant reads: p_map its texels, p_rect the
// world rect they cover (x, z, size), p_live bend_map_live_rect(), p_changed whether any of them differs from the owner's
// last call. Fields over the same ground hold different prints (each weighs a body by its own blades), so one of those
// with a press publishes, whatever their order: the one with the tallest plants (p_height), then the largest map. A field
// therefore calls this every step it holds a press, changed or not: it follows on when the better one lets go. The
// globals always name one texture, and their region is where it holds a press. Handing them another field's texture, or
// moving the map, rebuilt every plant's material and traced geometry.
void publish_bend_map(const void *p_owner, float p_height, const Ref<Image> &p_map, const Vector4 &p_rect, const Vector4 &p_live, bool p_changed);
// p_owner stops publishing (disabled, no longer processing, or gone).
void retract_bend_map(const void *p_owner);
void free_bend_map(); // At the module's end.

} // namespace VegetationMotionBound
