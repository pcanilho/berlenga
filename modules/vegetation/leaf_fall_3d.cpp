/**************************************************************************/
/*  leaf_fall_3d.cpp                                                      */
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

#include "leaf_fall_3d.h"

#include "drawn_bounds.h"
#include "plant_generator.h"
#include "tree_generator.h"
#include "vegetation_field_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/sort_array.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/rendering_server.h"

#include "modules/weather/weather_map_3d.h"
#include "modules/weather/weather_sky_material.h"
#include "modules/world/wide_float.h"
#include "modules/world/world_contracts.h"

// Ground leaves under the wind 10 cm up (docs/ideas/vegetation.md, "Blowing leaves"): the leaf drift (round 4) is
// where the near-ground wind is slowed (hollows, the lee of rocks, logs and trunks), so it shelters: the wind there is
// the open wind over drift^0.6, and leaves slide off the bare, exposed ground and stop in the drifts.
static float ground_shelter(float p_drift) {
	return CLAMP(Math::pow(MAX(p_drift, 0.05f), -0.6f), 0.35f, 1.3f);
}

namespace {

// Andersen, Pesavento and Wang (2005): drag A - B cos 2a over a plate at angle of attack a, circulation lift
// C_T sin 2a, rotational lift C_R. Their fits to falling plates: A 1.4, B 1.0, C_T 1.2, C_R pi.
constexpr float PLATE_A = 1.4f;
constexpr float PLATE_B = 1.0f;
constexpr float PLATE_CT = 1.2f;
// C_R is half APW's pi: a leaf is far lighter than their plates, and at pi the rotational lift held a tumbling
// leaf up (it hovered at 5 cm/s); at pi / 2 it flutters down below its broadside terminal speed.
constexpr float PLATE_CR = float(Math::PI) * 0.5f;
// Rotational damping, APW's pi mu2 rho l^4 |w| w per span (mu2 0.2), with a small linear part.
constexpr float DAMP_LINEAR = 0.05f;
constexpr float DAMP_QUADRATIC = 0.2f * float(Math::PI);
constexpr float GRAVITY = 9.81f;

// Four plates at once, a lane each. Numbers and directions only: the places move by what a flight adds to them.
struct WidePlates {
	WideVector3 moved; // since the flight began
	WideVector3 v;
	WideVector3 b[3]; // the basis, by rows
	WideVector3 w;
	WideFloat length, area, mass, flutter;
};

// One step of thin plates (chord length, area, mass) in air moving at p_air.
_FORCE_INLINE_ void plate_step(WidePlates &r_s, const WideVector3 &p_air, float p_rho, const WideFloat &p_dt) {
	typedef WideFloat F;
	const F &l = r_s.length;
	const F &area = r_s.area;
	const F &m = r_s.mass;
	const WideVector3 n = WideVector3{ r_s.b[0].y, r_s.b[1].y, r_s.b[2].y }.normalized();
	const WideVector3 vrel = r_s.v - p_air;
	const F s = vrel.length();
	const F zero = F::all(0.0f);
	const F one = F::all(1.0f);
	// Added mass of a plate moving along its normal (a disc of the chord's width per span): rho pi l S / 4.
	const F ma = p_rho * float(Math::PI) * l * area * 0.25f;
	const WideMask moving = s > 1e-4f;
	const WideVector3 vh = vrel / s;
	const F vn = vrel.dot(n);
	const F sina = F::min(vn.abs() / s, one);
	const F cosa = F::max(1.0f - sina * sina, zero).sqrt();
	const F cos2a = 1.0f - 2.0f * sina * sina;
	const F q = 0.5f * p_rho * area;
	// Drag along the relative velocity.
	WideVector3 f = vrel * ((zero - q) * (PLATE_A - PLATE_B * cos2a) * s);
	// Circulation lift, across the relative velocity toward the plate's low edge: the glide.
	const WideVector3 nperp = n - vh * vh.dot(n);
	const F np = nperp.length();
	const F lift = q * PLATE_CT * s * s * 2.0f * sina * cosa * r_s.flutter;
	const F toward = F::select(vn > 0.0f, zero - lift, F::where(vn < 0.0f, lift));
	f = f + WideVector3::where(np > 1e-5f, nperp / np * toward);
	// Rotational lift: a tumbling plate carries a circulation of its own (the Magnus-like term).
	const WideVector3 w_tumble = r_s.w - n * r_s.w.dot(n);
	f = f + (w_tumble * (0.5f * p_rho * PLATE_CR * l * area)).cross(vrel) * r_s.flutter;
	// Munk's moment from the added masses turns the plate broadside to the flow.
	const WideVector3 vt = vrel - n * vn;
	const WideVector3 torque = WideVector3::where(moving, n.cross(vt) * (ma * vn));
	f = WideVector3::where(moving, f);
	f.y = f.y - m * GRAVITY;
	// Translation: the normal part moves the added mass too.
	const F fn = f.dot(n);
	const WideVector3 acc = (f - n * fn) / m + n * (fn / (m + ma));
	r_s.v = r_s.v + acc * p_dt;
	r_s.moved = r_s.moved + r_s.v * p_dt;
	// Rotation: a thin plate's moment of inertia about a chord-wise axis, with its added inertia.
	const F inertia = F::max(m * l * l / 12.0f + ma * l * l / 32.0f, F::all(1e-12f));
	r_s.w = r_s.w + torque / inertia * p_dt;
	// The rotational damping, implicitly: a light leaf's damping rate is far beyond the step's.
	const F damp = (DAMP_LINEAR * s + DAMP_QUADRATIC * l * r_s.w.length()) * p_rho * area * l * l / inertia;
	r_s.w = r_s.w / (1.0f + damp * p_dt);
	const WideMask sane = r_s.w.is_finite() & r_s.v.is_finite();
	r_s.w = WideVector3::where(sane, r_s.w);
	r_s.v = WideVector3::where(sane, r_s.v);
	// Turned about w by |w| dt, as Basis(axis, angle) turns.
	const F wl = r_s.w.length();
	const WideMask turning = wl > 1e-6f;
	const WideVector3 a = WideVector3::where(turning, r_s.w / wl);
	F sine, cosine;
	(wl * p_dt).sincos(sine, cosine);
	const F t = 1.0f - cosine;
	const F xy = a.x * a.y * t, xz = a.x * a.z * t, yz = a.y * a.z * t;
	const F xs = a.x * sine, ys = a.y * sine, zs = a.z * sine;
	const F xx = a.x * a.x, yy = a.y * a.y, zz = a.z * a.z;
	const WideVector3 r0 = { xx + cosine * (1.0f - xx), xy - zs, xz + ys };
	const WideVector3 r1 = { xy + zs, yy + cosine * (1.0f - yy), yz - xs };
	const WideVector3 r2 = { xz - ys, yz + xs, zz + cosine * (1.0f - zz) };
	const WideVector3 b0 = r_s.b[0], b1 = r_s.b[1], b2 = r_s.b[2];
	r_s.b[0] = WideVector3::select(turning, b0 * r0.x + b1 * r0.y + b2 * r0.z, b0);
	r_s.b[1] = WideVector3::select(turning, b0 * r1.x + b1 * r1.y + b2 * r1.z, b1);
	r_s.b[2] = WideVector3::select(turning, b0 * r2.x + b1 * r2.y + b2 * r2.z, b2);
}

// Steps for one frame: at most 1/240 s, and a fifth of the period of the leaf's swing under Munk's moment, whose
// angular frequency is about |V| sqrt(m_a / I) (stiff for light leaves in a strong relative wind).
int plate_substeps(float p_dt, float p_speed, float p_l, float p_s, float p_m, float p_rho) {
	const float ma = p_rho * float(Math::PI) * p_l * p_s * 0.25f;
	const float inertia = MAX(p_m * p_l * p_l / 12.0f + ma * p_l * p_l / 32.0f, 1e-12f);
	const float omega = (p_speed + 0.5f) * Math::sqrt(ma / inertia);
	const float h = MIN(1.0f / 240.0f, float(Math::TAU) / MAX(omega, 1e-3f) / 5.0f);
	return CLAMP(int(Math::ceil(p_dt / h)), 1, 64);
}

// One leaf's flight for a frame: what it is and where it is, then where it ends.
struct Flight {
	float length, area, mass, flutter;
	Vector3 air;
	Vector3 *p, *v, *w;
	Basis *b;
	int steps;

	bool operator<(const Flight &p_other) const { return steps < p_other.steps; }
};

// A leaf of p_scale times its kind's size: its mass goes with its area.
Flight flight_of(float p_length, float p_area, float p_mass, float p_flutter, float p_scale, const Vector3 &p_air, float p_rho, float p_delta, Vector3 &r_p, Vector3 &r_v, Basis &r_b, Vector3 &r_w) {
	Flight f{ p_length * p_scale, p_area * p_scale * p_scale, p_mass * p_scale * p_scale, p_flutter, p_air, &r_p, &r_v, &r_w, &r_b, 1 };
	f.steps = plate_substeps(p_delta, (r_v - p_air).length(), f.length, f.area, f.mass, p_rho);
	return f;
}

float lane(const Vector3 &p_v, int p_axis) {
	return float(p_v[p_axis]);
}

// Up to four flights together, each in its own number of steps: one that is done keeps its state while the others go
// on, so a leaf flies the same in any company.
void fly_plates(const Flight *p_flights, int p_count, float p_delta, float p_rho) {
	float in[23][4];
	int most = 0;
	for (int i = 0; i < 4; i++) {
		const Flight &f = p_flights[MIN(i, p_count - 1)];
		most = MAX(most, f.steps);
		for (int k = 0; k < 3; k++) {
			in[k][i] = lane(*f.v, k);
			in[3 + k][i] = lane(*f.w, k);
			in[6 + k][i] = lane(f.air, k);
			for (int j = 0; j < 3; j++) {
				in[9 + k * 3 + j][i] = float(f.b->rows[k][j]);
			}
		}
		in[18][i] = f.length;
		in[19][i] = f.area;
		in[20][i] = f.mass;
		in[21][i] = f.flutter;
		in[22][i] = float(f.steps);
	}
	typedef WideFloat F;
	auto vector_at = [&](int p_first) { return WideVector3{ F::load(in[p_first]), F::load(in[p_first + 1]), F::load(in[p_first + 2]) }; };
	WidePlates s;
	s.moved = { F::all(0.0f), F::all(0.0f), F::all(0.0f) };
	s.v = vector_at(0);
	s.w = vector_at(3);
	const WideVector3 air = vector_at(6);
	for (int k = 0; k < 3; k++) {
		s.b[k] = vector_at(9 + k * 3);
	}
	s.length = F::load(in[18]);
	s.area = F::load(in[19]);
	s.mass = F::load(in[20]);
	s.flutter = F::load(in[21]);
	const F steps = F::load(in[22]);
	const F dt = F::all(p_delta) / steps;
	for (int i = 0; i < most; i++) {
		WidePlates next = s;
		plate_step(next, air, p_rho, dt);
		const WideMask going = steps > float(i);
		s.moved = WideVector3::select(going, next.moved, s.moved);
		s.v = WideVector3::select(going, next.v, s.v);
		s.w = WideVector3::select(going, next.w, s.w);
		for (int k = 0; k < 3; k++) {
			s.b[k] = WideVector3::select(going, next.b[k], s.b[k]);
		}
	}
	// Gram and Schmidt over the columns, as Basis::orthonormalize().
	const WideVector3 x = WideVector3{ s.b[0].x, s.b[1].x, s.b[2].x }.normalized();
	WideVector3 y = { s.b[0].y, s.b[1].y, s.b[2].y };
	y = (y - x * x.dot(y)).normalized();
	WideVector3 z = { s.b[0].z, s.b[1].z, s.b[2].z };
	z = (z - x * x.dot(z) - y * y.dot(z)).normalized();
	float out[18][4];
	const WideVector3 all[6] = { s.moved, s.v, s.w, x, y, z };
	for (int k = 0; k < 6; k++) {
		all[k].x.store(out[k * 3]);
		all[k].y.store(out[k * 3 + 1]);
		all[k].z.store(out[k * 3 + 2]);
	}
	for (int i = 0; i < p_count; i++) {
		const Flight &f = p_flights[i];
		auto vector_of = [&](int p_k) { return Vector3(out[p_k * 3][i], out[p_k * 3 + 1][i], out[p_k * 3 + 2][i]); };
		*f.p += vector_of(0);
		*f.v = vector_of(1);
		*f.w = vector_of(2);
		f.b->set_columns(vector_of(3), vector_of(4), vector_of(5));
	}
}

} // namespace

PackedVector4Array LeafFall3D::simulate_plate(float p_length, float p_area, float p_mass, float p_flutter, const Vector3 &p_wind, float p_tilt_degrees, float p_seconds, float p_air_density) {
	PackedVector4Array out;
	Vector3 p, v, w;
	Basis b(Vector3(0, 0, 1), Math::deg_to_rad(p_tilt_degrees));
	const Flight flight{ p_length, p_area, p_mass, p_flutter, p_wind, &p, &v, &w, &b, 1 };
	const float dt = 1.0f / 240.0f;
	const int steps = int(p_seconds / dt);
	for (int i = 0; i < steps; i++) {
		fly_plates(&flight, 1, dt, p_air_density);
		if (i % 6 == 0) {
			const Vector3 n = b.get_column(1).normalized();
			out.push_back(Vector4(p.x, p.y, p.z, Math::rad_to_deg(Math::acos(CLAMP(Math::abs(n.y), 0.0f, 1.0f)))));
		}
	}
	return out;
}

Vector3 LeafFall3D::_camera_position() const {
	if (is_inside_tree() && get_viewport() && get_viewport()->get_camera_3d()) {
		return get_viewport()->get_camera_3d()->get_global_position();
	}
	return get_global_position();
}

float LeafFall3D::_ground_at(const Vector3 &p_p) const {
	const WorldWeather *wm = WorldContracts::weather();
	if (wm->has_provider()) {
		return wm->ground_height_at(p_p);
	}
	return get_global_position().y;
}

float LeafFall3D::_surface_at(const Vector3 &p_p, uint8_t &r_on) const {
	float top = _ground_at(p_p);
	r_on = SURFACE_GROUND;
	if (const WorldSnow *snow = WorldContracts::snow(); snow->has_provider()) {
		const float d = snow->depth_at(p_p);
		if (d > 0.005f) {
			const float sf = snow->surface_at(p_p);
			top = Math::is_finite(sf) ? MAX(sf, top) : top + d;
			r_on = SURFACE_SNOW;
		}
	}
	if (const WorldWater *water = WorldContracts::water(); water->has_provider()) {
		const float h = water->height_at(Vector3(p_p.x, top, p_p.z));
		if (Math::is_finite(h) && h > top + 0.005f) {
			top = h;
			r_on = SURFACE_WATER;
			if (const WorldSnow *snow = WorldContracts::snow(); snow->has_provider()) {
				const Vector2 ice = snow->lake_ice_at(p_p);
				if (ice.x > 0.005f) {
					top = h + ice.x * 0.08f; // freeboard of floating ice, about 8% of it
					r_on = SURFACE_ICE;
				}
			}
		}
	}
	return top;
}

int LeafFall3D::get_floating_count() const {
	int n = 0;
	for (const Leaf &l : leaves) {
		n += (l.alive && l.lying >= 0.0f && l.on == SURFACE_WATER) ? 1 : 0;
	}
	return n;
}

int LeafFall3D::get_buried_count() const {
	int n = 0;
	for (const Leaf &l : leaves) {
		n += (l.alive && l.lying >= 0.0f && l.buried) ? 1 : 0;
	}
	return n;
}

void LeafFall3D::_forget_give_up() {
	longest_made = false;
	farthest_made = false;
}

void LeafFall3D::_give_up_push(LocalVector<GiveUp> &r_heap, float p_key, int p_index) {
	GiveUp entry;
	entry.key = p_key;
	entry.index = p_index;
	r_heap.push_back(entry);
	SortArray<GiveUp, GiveUpLater>().push_heap(0, r_heap.size() - 1, 0, entry, r_heap.ptr());
}

// Full: the leaf that has lain longest; with none lying (a gale keeps them all aloft), the one farthest from the camera
// if it is farther than the new one, so leaves far off do not starve the near crowns of the budget (the visible leaves
// are the near ones). It leaves its heap: the caller puts the new leaf in its slot.
int LeafFall3D::_leaf_to_give_up(const Vector3 &p_p) {
	SortArray<GiveUp, GiveUpLater> sorter;
	if (!longest_made) {
		longest_made = true;
		longest_lying.clear();
		for (uint32_t i = 0; i < leaves.size(); i++) {
			if (leaves[i].lying >= 0.0f) {
				longest_lying.push_back({ leaves[i].lying, int(i) });
			}
		}
		sorter.make_heap(0, longest_lying.size(), longest_lying.ptr());
	}
	if (!longest_lying.is_empty()) {
		const int index = longest_lying[0].index;
		sorter.pop_heap(0, longest_lying.size(), longest_lying.ptr());
		longest_lying.resize(longest_lying.size() - 1);
		return index;
	}
	if (!farthest_made) {
		farthest_made = true;
		farthest.resize(leaves.size());
		for (uint32_t i = 0; i < leaves.size(); i++) {
			farthest[i] = { float(leaves[i].p.distance_squared_to(spawn_cam)), int(i) };
		}
		sorter.make_heap(0, farthest.size(), farthest.ptr());
	}
	const float new_d = p_p.distance_squared_to(spawn_cam);
	while (!farthest.is_empty() && farthest[0].key > new_d) {
		const GiveUp top = farthest[0];
		sorter.pop_heap(0, farthest.size(), farthest.ptr());
		farthest.resize(farthest.size() - 1);
		if (float(leaves[top.index].p.distance_squared_to(spawn_cam)) == top.key) {
			return top.index;
		}
		// Else its slot went to a new leaf by the first heap since, and that one has its own entry.
	}
	return -1;
}

int LeafFall3D::_spawn(const Vector3 &p_p, const Vector3 &p_v, int p_kind, bool p_lying) {
	if (kinds.is_empty()) {
		return -1;
	}
	uint32_t slot;
	if (!free_slots.is_empty()) {
		slot = free_slots[free_slots.size() - 1];
		free_slots.resize(free_slots.size() - 1);
	} else if (int(leaves.size()) < max_leaves) {
		slot = leaves.size();
		leaves.push_back(Leaf());
	} else {
		const int best = _leaf_to_give_up(p_p);
		if (best < 0) {
			return -1;
		}
		slot = best;
		alive_count--;
	}
	Leaf &l = leaves[slot];
	l = Leaf();
	l.alive = true;
	int kind = CLAMP(p_kind, 0, int(kinds.size()) - 1);
	if (kinds[kind].group_first >= 0 && kinds[kind].group_count > 1) {
		kind = kinds[kind].group_first + int(rng.rand() % uint32_t(kinds[kind].group_count));
	}
	l.kind = uint16_t(kind);
	l.p = p_p;
	l.v = p_v;
	// Any attitude: a detached leaf hangs at whatever angle its petiole held it.
	const float draw_1 = rng.randf();
	const float draw_2 = rng.randf();
	const float draw_3 = rng.randf();
	const Vector3 axis = Vector3(draw_3 - 0.5f, draw_2 - 0.5f, draw_1 - 0.5f).normalized();
	l.b = Basis(axis.is_normalized() ? axis : Vector3(0, 1, 0), rng.randf() * float(Math::TAU));
	const float draw_4 = rng.randf();
	const float draw_5 = rng.randf();
	const float draw_6 = rng.randf();
	l.w = Vector3(draw_6 - 0.5f, draw_5 - 0.5f, draw_4 - 0.5f) * 4.0f;
	l.scale = 0.8f + 0.4f * rng.randf();
	l.lying = p_lying ? 0.0f : -1.0f;
	if (p_lying) {
		l.b = Basis(Vector3(0, 1, 0), rng.randf() * float(Math::TAU));
		l.w = Vector3();
		l.v = Vector3();
	}
	alive_count++;
	if (longest_made && l.lying >= 0.0f) {
		_give_up_push(longest_lying, l.lying, int(slot));
	}
	if (farthest_made) {
		_give_up_push(farthest, l.p.distance_squared_to(spawn_cam), int(slot));
	}
	return int(slot);
}

void LeafFall3D::drop_leaf(const Vector3 &p_position, int p_kind) {
	_forget_give_up();
	_spawn(p_position, Vector3(), p_kind, false);
	_forget_give_up();
}

// What _surface_at() answers under each leaf stepped ahead, from the ground read there: the water of all of them in one
// call, which reads its producers on workers where they allow it. With snow about, _step_leaf() asks for itself.
void LeafFall3D::_surfaces_ahead() {
	const WorldWater *water = WorldContracts::water();
	const bool wet = water->has_provider();
	const bool snow = WorldContracts::snow()->has_provider();
	water_at.clear();
	for (uint32_t i = 0; i < leaves.size(); i++) {
		StepAhead &a = step_ahead[i];
		a.surface = a.valid && !snow;
		a.on = SURFACE_GROUND;
		if (a.surface && wet) {
			water_at.push_back(Vector3(a.over.x, a.ground, a.over.z));
		}
	}
	if (water_at.is_empty()) {
		return;
	}
	water_height.resize(water_at.size());
	water->heights_at(water_at.ptr(), water_at.size(), water_height.ptr());
	uint32_t next = 0;
	for (StepAhead &a : step_ahead) {
		if (!a.surface) {
			continue;
		}
		const float h = water_height[next++];
		if (Math::is_finite(h) && h > a.ground + 0.005f) {
			a.ground = h;
			a.on = SURFACE_WATER;
		}
	}
}

// The part of a leaf's step that only reads the world and writes the leaf's own scratch, so leaves run on the worker
// threads: the wind where it is, and for a leaf aloft its flight. What needs the leaves in order (the random numbers,
// the settling, the slots, the litter cache) stays in _step_leaf() on the main thread, which gives the same leaves as
// stepping them one by one.
void LeafFall3D::_step_ahead(uint32_t p_chunk, StepAheadPass *p_pass) {
	const uint32_t end = MIN((p_chunk + 1) * STEP_AHEAD_CHUNK, leaves.size());
	Flight flights[STEP_AHEAD_CHUNK];
	uint32_t flying = 0;
	for (uint32_t i = p_chunk * STEP_AHEAD_CHUNK; i < end; i++) {
		const Leaf &l = leaves[i];
		StepAhead &a = step_ahead[i];
		a.valid = false;
		if (!l.alive || (l.lying >= 0.0f && l.buried)) {
			continue;
		}
		a.valid = true;
		a.ground = p_pass->weather->ground_height_at(l.p);
		a.at = l.p;
		if (l.lying >= 0.0f) {
			a.air = p_pass->weather->wind_at(l.p, 0.1f);
			a.over = l.p;
			continue;
		}
		a.air = p_pass->weather->wind_at(l.p);
		a.over = l.p;
		if (!p_pass->fire) {
			a.p = l.p;
			a.v = l.v;
			a.b = l.b;
			a.w = l.w;
			const Kind &k = kinds[l.kind];
			flights[flying++] = flight_of(k.length, k.area, k.mass, k.flutter, l.scale, a.air, air_density, p_pass->delta, a.p, a.v, a.b, a.w);
		}
	}
	// Flown four at a time, those of as many steps together.
	SortArray<Flight>().sort(flights, flying);
	for (uint32_t i = 0; i < flying; i += 4) {
		fly_plates(flights + i, MIN(flying - i, 4u), p_pass->delta, air_density);
	}
	if (flying > 0) {
		flown_together.add(flying);
		flown_groups.add((flying + 3) / 4);
	}
	if (p_pass->fire) {
		return;
	}
	// A leaf low enough to land does so on the ground where its flight ends, not where it began.
	for (uint32_t i = p_chunk * STEP_AHEAD_CHUNK; i < end; i++) {
		StepAhead &a = step_ahead[i];
		if (a.valid && leaves[i].lying < 0.0f && a.p.y - a.ground < 0.1f + 2.0f * Vector2(a.p.x - a.at.x, a.p.z - a.at.z).length()) {
			a.over = a.p;
			a.ground = p_pass->weather->ground_height_at(a.p);
		}
	}
}

void LeafFall3D::_fly(const Kind &p_kind, float p_scale, const Vector3 &p_air, float p_delta, Vector3 &r_p, Vector3 &r_v, Basis &r_b, Vector3 &r_w) const {
	const Flight flight = flight_of(p_kind.length, p_kind.area, p_kind.mass, p_kind.flutter, p_scale, p_air, air_density, p_delta, r_p, r_v, r_b, r_w);
	fly_plates(&flight, 1, p_delta, air_density);
	flown_alone++; // on the main thread only
}

void LeafFall3D::_step_leaf(Leaf &p_leaf, float p_delta, const WorldWeather *p_weather, const StepAhead *p_ahead) {
	const Kind &k = kinds[p_leaf.kind];
	const float sc = p_leaf.scale;
	uint8_t on = SURFACE_GROUND;
	float ground;
	if (p_ahead && p_ahead->surface) {
		ground = p_ahead->ground;
		on = p_ahead->on;
	} else {
		ground = _surface_at(p_leaf.p, on);
	}
	if (p_leaf.lying >= 0.0f) {
		p_leaf.lying += p_delta;
		// Leaves on water (docs/ideas/world-links.md): they float, carried by the surface current plus a little
		// leeway in the wind (about 3% of it for flat floating debris, Breivik et al. 2011), turning slowly; where the
		// water goes (a pool drains, the leaf reaches the bank) they settle on what is under them.
		if (on == SURFACE_WATER) {
			const Vector3 flow = WorldContracts::water()->flow_at(p_leaf.p);
			const Vector3 a = p_weather ? p_weather->wind_at(p_leaf.p, 10.0f) : Vector3();
			const Vector3 drift(flow.x + leeway * a.x, 0.0f, flow.z + leeway * a.z);
			p_leaf.p += drift * p_delta;
			p_leaf.p.y = ground + 0.002f;
			if (p_leaf.on != SURFACE_WATER) {
				p_leaf.w = Vector3(0, (rng.randf() - 0.5f) * 0.6f, 0);
			}
			p_leaf.b = Basis(Vector3(0, 1, 0), p_leaf.w.y * p_delta) * p_leaf.b;
			p_leaf.on = on;
			p_leaf.buried = false;
			return;
		}
		// Snow falling on a lying leaf buries it (the pack's surface rises over it); melting snow or a lowered
		// surface sets it down on what is under.
		if (ground > p_leaf.p.y + 0.01f && on == SURFACE_SNOW) {
			p_leaf.buried = true;
		} else if (ground < p_leaf.p.y - 0.01f) {
			p_leaf.p.y = ground + 0.005f;
			p_leaf.buried = false;
			p_leaf.on = on;
		} else if (p_leaf.buried && ground <= p_leaf.p.y + 0.002f) {
			p_leaf.buried = false; // melted out
		}
		if (on == SURFACE_ICE) {
			p_leaf.on = on;
		}
		if (p_leaf.buried) {
			return; // held by the snow
		}
		// Loose dry leaves lift when the wind 10 cm over the ground passes the threshold (gusts do it).
		const WorldFire *fire = WorldContracts::fire();
		if (p_weather || fire->has_provider()) {
			// The fires' indraft near the ground draws leaves in towards the flames.
			// (The wind sampled ahead holds unless the leaf was just set down on a lowered surface.)
			const Vector3 a = (p_ahead && p_ahead->at == p_leaf.p ? p_ahead->air : (p_weather ? p_weather->wind_at(p_leaf.p, 0.1f) : Vector3())) + (fire->has_provider() ? fire->wind_at(p_leaf.p) : Vector3());
			float u = Vector2(a.x, a.z).length();
			if (u > 0.5f * creep_speed && !litter_fields.is_empty()) {
				float drift = 1.0f;
				_field_litter_at(p_leaf.p, drift);
				u *= ground_shelter(drift);
			}
			// Creep (Orndorff and Lang 1981: litter is moved over the floor by the wind and gathers in hollows and
			// against obstacles): past the creep speed a lying leaf slides downwind at a fraction of the excess, flips
			// over now and then and turns as it goes; it slows and stops where the sheltered wind drops.
			const float creep = creep_speed * (p_leaf.on == SURFACE_ICE ? 0.5f : 1.0f);
			const float slide_was = p_leaf.v.length();
			if (u > creep) {
				const Vector2 d = Vector2(a.x, a.z) / MAX(Vector2(a.x, a.z).length(), 1e-4f);
				const float s = MIN(0.3f * (u - creep), 3.0f);
				const Vector2 t = d.rotated((rng.randf() - 0.5f) * 0.6f) * s;
				const float k = 1.0f - Math::exp(-p_delta / 0.25f);
				p_leaf.v = p_leaf.v.lerp(Vector3(t.x, 0.0f, t.y), k);
				if (rng.randf() < 0.5f * (u / creep - 1.0f) * p_delta) {
					p_leaf.b = Basis(p_leaf.b.get_column(0).normalized(), float(Math::PI)) * p_leaf.b; // flipped over
				}
				if (slide_was < 0.05f && p_leaf.v.length() >= 0.05f) {
					crept_count++;
				}
			} else if (slide_was > 0.0f) {
				const float s = MAX(slide_was - 4.0f * p_delta, 0.0f); // friction
				p_leaf.v = s > 0.0f ? p_leaf.v * (s / slide_was) : Vector3();
			}
			const float slide = p_leaf.v.length();
			if (slide > 0.0f) {
				p_leaf.p += p_leaf.v * p_delta;
				uint8_t now_on = SURFACE_GROUND;
				p_leaf.p.y = _surface_at(p_leaf.p, now_on) + 0.005f;
				p_leaf.b = Basis(Vector3(0, 1, 0), slide * p_delta * (p_leaf.kind % 2 ? 2.0f : -2.0f)) * p_leaf.b;
				p_leaf.on = now_on;
				if (slide > 0.05f) {
					p_leaf.lying = 0.0f; // still moving: not yet part of the litter
				}
				if (now_on == SURFACE_WATER) {
					p_leaf.v = Vector3();
				}
			}
			if (u > lift_speed && rng.randf() < (u / lift_speed - 1.0f) * 4.0f * p_delta) {
				p_leaf.lying = -1.0f;
				p_leaf.v = a * 0.4f + Vector3(0, 0.4f + 0.6f * rng.randf(), 0);
				const float draw_1 = rng.randf();
				const float draw_2 = rng.randf();
				const float draw_3 = rng.randf();
				p_leaf.w = Vector3(draw_3 - 0.5f, draw_2 - 0.5f, draw_1 - 0.5f) * 10.0f;
				p_leaf.p.y = ground + 0.02f;
				lifted_count++;
			}
		}
		return;
	}
	p_leaf.age += p_delta;
	const WorldFire *fire = WorldContracts::fire();
	if (p_ahead && !fire->has_provider()) {
		p_leaf.p = p_ahead->p;
		p_leaf.v = p_ahead->v;
		p_leaf.b = p_ahead->b;
		p_leaf.w = p_ahead->w;
	} else {
		Vector3 air = p_ahead ? p_ahead->air : (p_weather ? p_weather->wind_at(p_leaf.p) : Vector3());
		if (fire->has_provider()) {
			// The indraft is a near-ground inflow: it fades over the first few metres, where the plume takes over.
			air += fire->wind_at(p_leaf.p) * (1.0f - Math::smoothstep(2.0f, 6.0f, float(p_leaf.p.y - ground)));
		}
		_fly(k, sc, air, p_delta, p_leaf.p, p_leaf.v, p_leaf.b, p_leaf.w);
	}
	if (p_leaf.p.y <= ground + 0.005f) {
		// Settled: flat on the ground, keeping its heading.
		p_leaf.p.y = ground + 0.005f;
		Vector3 x = p_leaf.b.get_column(0);
		x.y = 0.0f;
		x = x.length_squared() > 1e-6f ? x.normalized() : Vector3(1, 0, 0);
		const float flip = p_leaf.b.get_column(1).y < 0.0f && rng.randf() < 0.5f ? -1.0f : 1.0f;
		p_leaf.b = Basis(x, Vector3(0, flip, 0), x.cross(Vector3(0, flip, 0)));
		p_leaf.v = Vector3();
		p_leaf.w = Vector3();
		p_leaf.lying = 0.0f;
		p_leaf.on = on;
		p_leaf.buried = false;
	}
}

LocalVector<VegetationField3D *> LeafFall3D::_find_fields() const {
	LocalVector<VegetationField3D *> fields;
	if (!vegetation_field.is_empty()) {
		VegetationField3D *f = Object::cast_to<VegetationField3D>(get_node_or_null(vegetation_field));
		if (f) {
			fields.push_back(f);
		}
	} else if (is_inside_tree()) {
		const Vector<Node *> found = get_tree()->get_nodes_in_group(SNAME("_vegetation_fields"));
		for (int i = 0; i < found.size(); i++) {
			VegetationField3D *f = Object::cast_to<VegetationField3D>(found[i]);
			if (f) {
				fields.push_back(f);
			}
		}
	}
	return fields;
}

// The fields' litter and leaf drift (round 4) on 0.5 m cells, kept till the fields are looked up again (2 s).
float LeafFall3D::_field_litter_at(const Vector3 &p_p, float &r_drift) {
	r_drift = 1.0f;
	if (litter_fields.is_empty()) {
		return -1.0f;
	}
	const Vector2i cell(int(Math::floor(p_p.x * 2.0f)), int(Math::floor(p_p.z * 2.0f)));
	if (const Vector2 *c = field_cache.getptr(cell)) {
		r_drift = c->y;
		return c->x;
	}
	float best = -1.0f;
	const Vector3 at((cell.x + 0.5f) * 0.5f, p_p.y, (cell.y + 0.5f) * 0.5f);
	for (const ObjectID &id : litter_fields) {
		const VegetationField3D *f = Object::cast_to<VegetationField3D>(ObjectDB::get_instance(id));
		if (!f) {
			continue;
		}
		const float l = f->get_litter_at(at);
		if (l > best) {
			best = l;
			r_drift = l > 0.01f ? f->get_litter_drift_at(at) : 1.0f;
		}
	}
	if (field_cache.size() > 40000) {
		field_cache.clear();
	}
	field_cache.insert(cell, Vector2(best, r_drift));
	return best;
}

int LeafFall3D::get_sliding_count() const {
	int n = 0;
	for (const Leaf &l : leaves) {
		n += (l.alive && l.lying >= 0.0f && l.v.length_squared() > 0.0025f) ? 1 : 0;
	}
	return n;
}

void LeafFall3D::_step(float p_delta) {
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const WorldWeather *wm = WorldContracts::weather()->has_provider() ? WorldContracts::weather() : nullptr;
	const Vector3 cam = _camera_position();
	spawn_cam = cam;
	_forget_give_up();
	const float time_scale = wm ? wm->time_scale() : 1.0f;
	if (auto_crowns) {
		auto_timer -= p_delta;
		if (auto_timer <= 0.0f) {
			auto_timer = 2.0f;
			_refresh_auto_crowns(wm, cam);
			// The fields stream their crowns in after the first frames: look again soon till some are found, so
			// the leaves start tearing as soon as the groves stand (not 2 s later).
			bool any = false;
			for (const Crown &c : crowns) {
				any = any || c.automatic;
			}
			if (!any) {
				auto_timer = 0.25f;
			}
		}
	}

	// Shedding: the season's share a day, more in strong wind (the gusts break the ripe abscission layers).
	if (shed_accum.size() != crowns.size()) {
		shed_accum.resize(crowns.size());
		for (uint32_t i = 0; i < shed_accum.size(); i++) {
			shed_accum[i] = rng.randf();
		}
	}
	for (uint32_t i = 0; i < crowns.size(); i++) {
		const Crown &c = crowns[i];
		if (c.center.distance_to(cam) > range + c.radii.length()) {
			continue;
		}
		const Vector3 a = wm ? wm->wind_at(c.center) : Vector3();
		const float u = a.length();
		const float gust = 1.0f + wind_shed * Math::pow(MAX(u - 3.0f, 0.0f) / 7.0f, 3.0f);
		shed_accum[i] += c.leaves * (c.shed_daily >= 0.0f ? c.shed_daily : shed_rate) / 86400.0f * time_scale * gust * p_delta;
		while (shed_accum[i] >= 1.0f) {
			shed_accum[i] -= 1.0f;
			Vector3 d;
			do {
				const float draw_1 = rng.randf();
				const float draw_2 = rng.randf();
				const float draw_3 = rng.randf();
				d = Vector3(draw_3 * 2.0f - 1.0f, draw_2 * 2.0f - 1.0f, draw_1 * 2.0f - 1.0f);
			} while (d.length_squared() > 1.0f);
			const Vector3 p = c.center + d * c.radii;
			_spawn(p, wm ? wm->wind_at(p) * 0.5f : Vector3(), c.kind, false);
		}
	}
	// The fields whose litter the wind takes, looked up every 2 s.
	field_timer -= p_delta;
	if (field_timer <= 0.0f) {
		field_timer = 2.0f;
		litter_fields.clear();
		field_cache.clear();
		if (field_litter > 0.0f) {
			for (VegetationField3D *f : _find_fields()) {
				litter_fields.push_back(f->get_instance_id());
			}
		}
	}
	// The fields' own litter (VegetationField3D.get_litter_at): where the crowns dropped it, the gusts past the creep
	// speed set leaves sliding off it, and past the lift speed throw them up; the exposed spots give up the most.
	if (field_litter > 0.0f && wm && !kinds.is_empty() && !litter_fields.is_empty()) {
		const float ga = _ground_at(cam);
		const Vector3 a0 = wm->wind_at(Vector3(cam.x, ga, cam.z), 0.1f);
		const float u0 = Vector2(a0.x, a0.z).length() * 1.3f; // the most exposed spot's
		if (u0 > creep_speed) {
			const float area = float(Math::PI) * range * range * 0.25f;
			field_accum += field_litter * area * 0.0005f * (u0 / creep_speed - 1.0f) * p_delta;
			int tries = 0;
			while (field_accum >= 1.0f && tries++ < 64) {
				field_accum -= 1.0f;
				const float r = range * 0.5f * Math::sqrt(rng.randf());
				const float t = rng.randf() * float(Math::TAU);
				Vector3 p(cam.x + r * Math::cos(t), 0.0f, cam.z + r * Math::sin(t));
				uint8_t on = SURFACE_GROUND;
				p.y = _surface_at(p, on);
				if (on != SURFACE_GROUND) {
					continue;
				}
				float drift = 1.0f;
				const float litter = _field_litter_at(p, drift);
				const Vector3 a = wm->wind_at(p, 0.1f);
				const float u = Vector2(a.x, a.z).length() * ground_shelter(drift);
				if (litter <= 0.0f || rng.randf() > litter * CLAMP((u - creep_speed) / MAX(u0 - creep_speed, 0.1f), 0.0f, 1.0f)) {
					continue;
				}
				if (u > lift_speed) {
					const uint32_t draw_4 = rng.rand();
					const float draw_5 = rng.randf();
					_spawn(p + Vector3(0, 0.02f, 0), a * 0.4f + Vector3(0, 0.5f + 0.5f * draw_5, 0), int(draw_4 % kinds.size()), false);
					lifted_count++;
				} else {
					const int at = _spawn(p + Vector3(0, 0.005f, 0), Vector3(), int(rng.rand() % kinds.size()), true);
					if (at >= 0) {
						const Vector2 d = Vector2(a.x, a.z).normalized() * 0.3f * (u - creep_speed);
						leaves[at].v = Vector3(d.x, 0.0f, d.y); // already sliding
						leaves[at].on = on;
						crept_count++;
					}
				}
			}
			field_accum = MIN(field_accum, 1.0f);
		}
	}
	// Loose litter round the camera taken up by the wind.
	if (litter_density > 0.0f && wm && !kinds.is_empty()) {
		const float ga = _ground_at(cam);
		const Vector3 a = wm->wind_at(Vector3(cam.x, ga, cam.z), 0.1f);
		const float u = Vector2(a.x, a.z).length();
		if (u > lift_speed) {
			const float area = float(Math::PI) * range * range * 0.25f;
			litter_accum += litter_density * area * 0.002f * (u / lift_speed - 1.0f) * p_delta;
			while (litter_accum >= 1.0f) {
				litter_accum -= 1.0f;
				const float r = range * 0.5f * Math::sqrt(rng.randf());
				const float t = rng.randf() * float(Math::TAU);
				Vector3 p(cam.x + r * Math::cos(t), 0.0f, cam.z + r * Math::sin(t));
				p.y = _ground_at(p) + 0.02f;
				const uint32_t draw_6 = rng.rand();
				const float draw_7 = rng.randf();
				_spawn(p, a * 0.4f + Vector3(0, 0.5f + 0.5f * draw_7, 0), int(draw_6 % kinds.size()), false);
				lifted_count++;
			}
		}
	}

	// A script's weather (a stub) answers on the main thread only.
	const bool ahead = wm && wm->get_script_instance() == nullptr && alive_count > 0;
	if (ahead) {
		step_ahead.resize(leaves.size());
		StepAheadPass pass;
		pass.weather = wm;
		pass.delta = p_delta;
		pass.fire = WorldContracts::fire()->has_provider();
		const int chunks = Math::division_round_up(leaves.size(), STEP_AHEAD_CHUNK);
		WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
		pool->wait_for_group_task_completion(pool->add_template_group_task(this, &LeafFall3D::_step_ahead, &pass, chunks, -1, true, SNAME("LeafFall3D leaves")));
		_surfaces_ahead();
	}
	for (uint32_t i = 0; i < leaves.size(); i++) {
		Leaf &l = leaves[i];
		if (!l.alive) {
			continue;
		}
		aloft_moved += l.lying < 0.0f ? 1 : 0;
		_step_leaf(l, p_delta, wm, ahead && step_ahead[i].valid ? &step_ahead[i] : nullptr);
		const bool far = l.p.distance_to(cam) > range * 1.5f;
		const bool old = l.lying >= 0.0f && l.lying > lie_time;
		if (far || old || l.age > 600.0f) {
			l.alive = false;
			free_slots.push_back(i);
			alive_count--;
		}
	}
	const uint64_t usec = OS::get_singleton()->get_ticks_usec() - t0;
	step_ms = usec / 1000.0f;
	step_usec += usec;
	moves++;
}

Dictionary LeafFall3D::get_step_counts() const {
	int lying = 0;
	for (const Leaf &l : leaves) {
		lying += l.alive && l.lying >= 0.0f ? 1 : 0;
	}
	Dictionary counts;
	counts["moves"] = moves;
	counts["physics_steps"] = physics_steps;
	counts["usec"] = step_usec;
	counts["aloft_moved"] = aloft_moved;
	counts["flown_together"] = flown_together.get();
	counts["flown_groups"] = flown_groups.get();
	counts["flown_alone"] = flown_alone;
	counts["aloft"] = alive_count - lying;
	counts["lying"] = lying;
#if defined(WIDE_FLOAT_SSE)
	counts["lanes"] = "SSE";
#elif defined(WIDE_FLOAT_NEON)
	counts["lanes"] = "NEON";
#else
	counts["lanes"] = "none"; // the same sums one number at a time
#endif
	return counts;
}

// Bodies kick up fallen leaves (docs/ideas/world-links.md): a foot or wheel moving through the litter throws the
// leaves it touches at about its own speed with a little lift; the air in a walker's wake near the ground moves at
// only 0.3-0.5 of its speed, under the gust threshold, so only what the body touches flies. Lying leaves under the
// body are thrown, and the loose litter (litter_density) the body sweeps through gives up a share of its leaves.
void LeafFall3D::_kick_step(float p_delta, const Vector3 &p_cam) {
	if (p_delta <= 0.0f || !is_inside_tree()) {
		return;
	}
	HashMap<ObjectID, Vector3> seen;
	for (Node *n : get_tree()->get_nodes_in_group(SNAME("world_contact"))) {
		const Node3D *n3 = Object::cast_to<Node3D>(n);
		if (!n3 || !n3->is_visible_in_tree() || seen.has(n3->get_instance_id())) {
			continue;
		}
		const WorldContactBody b = WorldContracts::describe_body(n3);
		const ObjectID id = n3->get_instance_id();
		seen.insert(id, b.center);
		const Vector3 *last = body_last.getptr(id);
		if (!last || b.center.distance_to(p_cam) > range) {
			continue;
		}
		Vector3 vel = (b.center - *last) / p_delta;
		const float speed = Vector2(vel.x, vel.z).length();
		if (speed < 0.5f || speed > 40.0f) {
			continue; // standing, or moved by a teleport
		}
		uint8_t body_on = SURFACE_GROUND;
		const float ground = _surface_at(b.center, body_on);
		// Its real collision shapes as spheres (WorldContracts::contact_spheres; docs/ideas/grass.md, "Contact from the
		// real collision shapes"): each that reaches the litter throws what lies under it at its own speed.
		WorldContracts::contact_spheres(n3, kick_sp, kick_vel, vel);
		bool touches = false;
		for (uint32_t k = 0; k < kick_sp.size(); k++) {
			const Vector4 &sp = kick_sp[k];
			const float low = sp.y - sp.w - ground;
			if (low > 0.3f) {
				continue; // above the litter
			}
			touches = true;
			Vector3 sv = kick_vel[k];
			sv.y = 0.0f;
			const float sspeed = Vector2(sv.x, sv.z).length();
			const float off = MAX(float(sp.y) - ground, 0.0f);
			const float reach = Math::sqrt(MAX(sp.w * sp.w - off * off, 0.0f)) + 0.15f;
			const Vector2 c(sp.x, sp.z);
			for (Leaf &l : leaves) {
				if (!l.alive || l.lying < 0.0f || l.buried || l.on == SURFACE_WATER || Vector2(l.p.x, l.p.z).distance_squared_to(c) > reach * reach) {
					continue; // buried in snow, or floating (the body pushes through it)
				}
				l.lying = -1.0f;
				_forget_give_up();
				const float draw_1 = rng.randf();
				const float draw_2 = rng.randf();
				l.v = sv * Math::lerp(0.4f, 0.9f, draw_2) + Vector3(0, (0.3f + 0.15f * MIN(sspeed, 10.0f)) * Math::lerp(0.5f, 1.0f, draw_1), 0);
				const float draw_3 = rng.randf();
				const float draw_4 = rng.randf();
				const float draw_5 = rng.randf();
				l.w = Vector3(draw_5 - 0.5f, draw_4 - 0.5f, draw_3 - 0.5f) * 12.0f;
				l.p.y = MAX(l.p.y, ground + 0.02f);
				kicked_count++;
			}
		}
		if (!touches) {
			continue;
		}
		vel.y = 0.0f;
		// The loose litter swept: a share of the leaves in the swath 2r wide.
		if (litter_density > 0.0f && !kinds.is_empty()) {
			float &acc = body_kick_accum[id];
			acc += litter_density * 2.0f * b.radius * speed * p_delta * 0.15f;
			const Vector2 dir = Vector2(vel.x, vel.z) / speed;
			while (acc >= 1.0f) {
				acc -= 1.0f;
				const float side = (rng.randf() * 2.0f - 1.0f) * b.radius;
				Vector3 p(b.center.x - dir.y * side, 0.0f, b.center.z + dir.x * side);
				p.y = ground + 0.02f;
				const uint32_t draw_6 = rng.rand();
				const float draw_7 = rng.randf();
				const float draw_8 = rng.randf();
				_spawn(p, vel * Math::lerp(0.4f, 0.9f, draw_8) + Vector3(0, (0.3f + 0.15f * MIN(speed, 10.0f)) * Math::lerp(0.5f, 1.0f, draw_7), 0), int(draw_6 % kinds.size()), false);
				kicked_count++;
			}
		}
	}
	body_last = seen;
	for (KeyValue<ObjectID, float> &kv : body_kick_accum) {
		if (!seen.has(kv.key)) {
			kv.value = 0.0f;
		}
	}
}

// Where a kind's surface looks, for small leaves (LeafFall3D::Kind::facing).
static constexpr int FACINGS = 32;

// The directions a kind's hidden points are worked out for: an octahedral map of the sphere, this many cells a side. Finer ones
// change the light by under 2%, half as many a side by 8%.
static constexpr int SEEN_FROM = 16;

static int _seen_from(const Vector3 &p_direction) {
	const Vector2i cell = Vector2i(p_direction.octahedron_encode() * float(SEEN_FROM));
	return MIN(cell.y, SEEN_FROM - 1) * SEEN_FROM + MIN(cell.x, SEEN_FROM - 1);
}

// What a mesh covers as seen along p_view, and all its faces on their own: more, where one hides another.
static void _add_shown(const Vector<Face3> &p_faces, const Vector3 &p_view, float &r_shown, float &r_faces) {
	constexpr int CELLS = 48; // each way over its bounds
	const Vector3 x = p_view.get_any_perpendicular();
	const Vector3 y = p_view.cross(x);
	LocalVector<Vector2> corners;
	Rect2 bounds;
	for (const Face3 &face : p_faces) {
		for (const Vector3 &vertex : face.vertex) {
			corners.push_back(Vector2(vertex.dot(x), vertex.dot(y)));
			if (corners.size() == 1) {
				bounds.position = corners[0];
			}
			bounds.expand_to(corners[corners.size() - 1]);
		}
	}
	const Vector2 cell = bounds.size / CELLS;
	if (cell.x <= 0.0f || cell.y <= 0.0f) {
		return;
	}
	LocalVector<bool> covered;
	covered.resize_initialized(CELLS * CELLS);
	for (uint32_t i = 0; i < corners.size(); i += 3) {
		Vector2 c[3];
		for (int k = 0; k < 3; k++) {
			c[k] = (corners[i + k] - bounds.position) / cell;
		}
		const Vector2 from = c[0].min(c[1]).min(c[2]);
		const Vector2 to = c[0].max(c[1]).max(c[2]);
		const float turned = (c[1] - c[0]).cross(c[2] - c[0]) < 0.0f ? -1.0f : 1.0f;
		for (int row = int(from.y); row < MIN(int(to.y) + 1, CELLS); row++) {
			for (int column = int(from.x); column < MIN(int(to.x) + 1, CELLS); column++) {
				const Vector2 at(column + 0.5f, row + 0.5f);
				if ((c[1] - c[0]).cross(at - c[0]) * turned > 0.0f && (c[2] - c[1]).cross(at - c[1]) * turned >= 0.0f && (c[0] - c[2]).cross(at - c[2]) * turned >= 0.0f) {
					bool &hidden = covered[row * CELLS + column];
					r_shown += hidden ? 0.0f : cell.x * cell.y;
					r_faces += cell.x * cell.y;
					hidden = true;
				}
			}
		}
	}
}

// A mesh that laid flat covers less than this share of its chord by its span is needles, not a blade: a white
// pine's bundle of five covers 0.25 to 0.31, and a rowan's leaf with its leaflets, the most open of the trees' blades, 0.33.
static constexpr float NEEDLE_FILL = 0.316f;

struct SmallFace {
	Vector3 corner;
	Vector3 sides[2]; // from there to the other two
	Vector3 normal;
	Vector3 lit[3]; // the normals its corners are lit with
	float bend;
	float area;
};

// Which points of a leaf the rest of it hides, a row of _seen_from()'s cells each.
struct HiddenPoints {
	const LocalVector<SmallFace> *faces;
	const LocalVector<Vector3> *points;
	const LocalVector<uint32_t> *on_face;
	float nearest; // a face closer than this is the point's own surface
	uint32_t *hidden;

	static void from_row(void *p_self, uint32_t p_row) {
		const HiddenPoints &self = *static_cast<const HiddenPoints *>(p_self);
		for (int column = 0; column < SEEN_FROM; column++) {
			const Vector3 toward = Vector3::octahedron_decode(Vector2(column + 0.5f, p_row + 0.5f) / float(SEEN_FROM));
			uint32_t &hidden = self.hidden[p_row * SEEN_FROM + column];
			for (uint32_t f = 0; f < self.faces->size(); f++) {
				// Moeller and Trumbore 1997, every point against this face.
				const SmallFace &face = (*self.faces)[f];
				const Vector3 p = toward.cross(face.sides[1]);
				const float slant = p.dot(face.sides[0]);
				if (Math::abs(slant) <= 1e-6f * face.area) {
					continue;
				}
				for (int i = 0; i < FACINGS; i++) {
					const Vector3 s = (*self.points)[i] - face.corner;
					const float u = p.dot(s) / slant;
					if (u < 0.0f || u > 1.0f || (*self.on_face)[i] == f) {
						continue;
					}
					const Vector3 q = s.cross(face.sides[0]);
					const float v = q.dot(toward) / slant;
					if (v >= 0.0f && u + v <= 1.0f && q.dot(face.sides[1]) / slant > self.nearest) {
						hidden |= 1u << i;
					}
				}
			}
		}
	}
};

// The kind's mesh for leaves a few pixels small: its outline laid flat, so that an instance's y axis alone says how it is lit
// however its outline is stretched. A tuft of needles is one strip, as long as they are and as wide as all of them. And where
// the real surface looks, FACINGS of its points spread evenly over its area, for each small leaf to take one.
Ref<Mesh> LeafFall3D::_small_mesh(Kind &r_kind) {
	r_kind.extents = Vector3();
	if (r_kind.mesh.is_null()) {
		return Ref<Mesh>();
	}
	// The longest side is the span, and of the others the one that shows more of the surface is the normal: a needle stands along
	// y in its mesh.
	const AABB bounds = r_kind.mesh->get_aabb();
	const int span = bounds.size.max_axis_index();
	Vector3 shown;
	const Vector<Face3> triangles = r_kind.mesh->get_faces();
	for (const Face3 &face : triangles) {
		shown += (face.vertex[1] - face.vertex[0]).cross(face.vertex[2] - face.vertex[0]).abs();
	}
	const int up = shown[(span + 2) % 3] >= shown[(span + 1) % 3] ? (span + 2) % 3 : (span + 1) % 3;
	r_kind.turn = Basis();
	if (span != Vector3::AXIS_Z || up != Vector3::AXIS_Y) {
		Vector3 y;
		Vector3 z;
		y[up] = 1.0f;
		z[span] = 1.0f;
		r_kind.turn = Basis(y.cross(z), y, z);
	}
	const Vector3 centre = r_kind.turn.xform_inv(bounds.get_center());
	r_kind.extents = r_kind.turn.xform_inv(bounds.size).abs();
	const float outline = r_kind.extents.x * r_kind.extents.z;
	if (outline <= 0.0f) {
		return Ref<Mesh>();
	}
	LocalVector<SmallFace> faces;
	float total = 0.0f;
	Ref<ArrayMesh> flat;
	flat.instantiate();
	Color color(1, 1, 1);
	for (int surface = 0; surface < r_kind.mesh->get_surface_count(); surface++) {
		Array arrays = r_kind.mesh->surface_get_arrays(surface);
		if (r_kind.mesh->surface_get_primitive_type(surface) != Mesh::PRIMITIVE_TRIANGLES || arrays.size() != Mesh::ARRAY_MAX) {
			continue;
		}
		PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
		PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
		const PackedColorArray colors = arrays[Mesh::ARRAY_COLOR];
		if (faces.is_empty() && !colors.is_empty()) {
			color = colors[0];
		}
		for (Vector3 &vertex : vertices) {
			vertex = r_kind.turn.xform_inv(vertex);
		}
		for (Vector3 &normal : normals) {
			normal = r_kind.turn.xform_inv(normal);
		}
		if (indices.is_empty()) {
			for (int i = 0; i < vertices.size(); i++) {
				indices.push_back(i);
			}
		}
		for (int i = 0; i + 2 < indices.size(); i += 3) {
			const Vector3 a = vertices[indices[i]];
			const Vector3 ab = vertices[indices[i + 1]] - a;
			const Vector3 ac = vertices[indices[i + 2]] - a;
			Vector3 normal = ac.cross(ab); // a front face is clockwise
			const float area = normal.length();
			if (area <= 0.0f) {
				continue;
			}
			normal /= area;
			SmallFace face = { a, { ab, ac }, normal, { normal, normal, normal }, 0.0f, area };
			for (int corner = 0; corner < 3 && normals.size() == vertices.size(); corner++) {
				face.lit[corner] = normals[indices[i + corner]];
			}
			// The squared gradient of the normal over the face.
			const Vector3 nb = face.lit[1] - face.lit[0];
			const Vector3 nc = face.lit[2] - face.lit[0];
			face.bend = MAX(float(ac.length_squared() * nb.length_squared() - 2.0f * ab.dot(ac) * nb.dot(nc) + ab.length_squared() * nc.length_squared()) / (area * area), 0.0f);
			faces.push_back(face);
			total += area;
			if (normal.y < 0.0f) { // curled over: its front looks up in the flat one, as the others'
				SWAP(indices.write[i + 1], indices.write[i + 2]);
			}
		}
		// Across its chord the normal leans out, by as much as _small_basis() lets it.
		PackedVector3Array flat_normals;
		for (Vector3 &vertex : vertices) {
			vertex.y = 0.0f;
			flat_normals.push_back(Vector3(vertex.x - centre.x, 1, 0).normalized());
		}
		Array flat_arrays;
		flat_arrays.resize(Mesh::ARRAY_MAX);
		flat_arrays[Mesh::ARRAY_VERTEX] = vertices;
		flat_arrays[Mesh::ARRAY_NORMAL] = flat_normals;
		for (const int kept : { int(Mesh::ARRAY_COLOR), int(Mesh::ARRAY_TEX_UV), int(Mesh::ARRAY_TEX_UV2) }) {
			flat_arrays[kept] = arrays[kept];
		}
		flat_arrays[Mesh::ARRAY_INDEX] = indices;
		const int added = flat->get_surface_count();
		flat->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, flat_arrays);
		flat->surface_set_material(added, r_kind.mesh->surface_get_material(surface));
	}
	if (total <= 0.0f) {
		return Ref<Mesh>();
	}
	// What it covers, its leaflets and needles hiding one another, over every way it can lie to the view (evenly over the half
	// sphere, a Fibonacci lattice) and laid flat. A face's area above is of its parallelogram.
	float shown_faces = 0.0f;
	float all_faces = 0.0f;
	constexpr int VIEWS = 24;
	for (int i = 0; i < VIEWS; i++) {
		const float height = (i + 0.5f) / VIEWS;
		const float across = Math::sqrt(1.0f - height * height);
		_add_shown(triangles, Vector3(across * Math::cos(i * 2.3999632f), height, across * Math::sin(i * 2.3999632f)), shown_faces, all_faces);
	}
	const float surface_shown = 0.5f * total * (all_faces > 0.0f ? shown_faces / all_faces : 1.0f);
	float flat_shown = 0.0f;
	float flat_faces = 0.0f;
	_add_shown(triangles, r_kind.turn.get_column(1), flat_shown, flat_faces);
	r_kind.curl = surface_shown / MAX(flat_shown, 1e-12f);
	if (flat_shown < NEEDLE_FILL * outline) {
		r_kind.extents.x = surface_shown / r_kind.extents.z;
		r_kind.curl = 1.0f;
		const float x = 0.5f * r_kind.extents.x;
		const float z = 0.5f * r_kind.extents.z;
		Array strip;
		strip.resize(Mesh::ARRAY_MAX);
		strip[Mesh::ARRAY_VERTEX] = PackedVector3Array({ Vector3(-x, 0, centre.z - z), Vector3(x, 0, centre.z - z), Vector3(x, 0, centre.z + z), Vector3(-x, 0, centre.z + z) });
		strip[Mesh::ARRAY_NORMAL] = PackedVector3Array({ Vector3(-x, 1, 0).normalized(), Vector3(x, 1, 0).normalized(), Vector3(x, 1, 0).normalized(), Vector3(-x, 1, 0).normalized() });
		strip[Mesh::ARRAY_TEX_UV] = PackedVector2Array({ Vector2(0, 1), Vector2(1, 1), Vector2(1, 0), Vector2(0, 0) });
		strip[Mesh::ARRAY_COLOR] = PackedColorArray({ color, color, color, color });
		strip[Mesh::ARRAY_INDEX] = PackedInt32Array({ 0, 1, 2, 0, 2, 3 });
		const Ref<Material> material = flat->surface_get_material(0);
		flat.instantiate();
		flat->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, strip);
		flat->surface_set_material(0, material);
	}
	r_kind.facing.clear();
	r_kind.lit.clear();
	r_kind.bend.clear();
	LocalVector<Vector3> points;
	LocalVector<uint32_t> on_face;
	uint32_t face = 0;
	float before = 0.0f;
	for (int i = 0; i < FACINGS; i++) {
		const float at = (i + 0.5f) / FACINGS * total;
		while (face + 1 < faces.size() && before + faces[face].area < at) {
			before += faces[face].area;
			face++;
		}
		r_kind.facing.push_back(faces[face].normal);
		// Evenly over the face too (the R2 sequence, folded into it).
		float u = Math::fract(0.5f + i * 0.7548777f);
		float v = Math::fract(0.5f + i * 0.5698403f);
		if (u + v > 1.0f) {
			u = 1.0f - u;
			v = 1.0f - v;
		}
		const Vector3 lit = faces[face].lit[0] * (1.0f - u - v) + faces[face].lit[1] * u + faces[face].lit[2] * v;
		r_kind.lit.push_back(lit.length_squared() > 1e-6f ? lit.normalized() : faces[face].normal);
		r_kind.bend.push_back(faces[face].bend);
		points.push_back(faces[face].corner + faces[face].sides[0] * u + faces[face].sides[1] * v);
		on_face.push_back(face);
	}
	// Which of the points the rest of the leaf hides from each side: the ones seen at a slant most of all, which shine most.
	r_kind.hidden.resize_initialized(SEEN_FROM * SEEN_FROM);
	HiddenPoints pass = { &faces, &points, &on_face, float(1e-4 * r_kind.extents.z), r_kind.hidden.ptr() };
	const WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&HiddenPoints::from_row, &pass, SEEN_FROM, -1, true, SNAME("LeafHiddenPoints"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
	return flat;
}

void LeafFall3D::_rebuild_draws() {
	for (MultiMeshInstance3D *d : draws) {
		if (d) {
			d->queue_free();
		}
	}
	draws.clear();
	multimeshes.clear();
	// Each kind's leaves at their size, then each kind's small ones.
	for (uint32_t i = 0; i < kinds.size() * 2; i++) {
		Kind &kind = kinds[i % kinds.size()];
		Ref<Mesh> mesh = kind.mesh;
		if (i >= kinds.size()) {
			mesh = _small_mesh(kind);
			kind.shares.clear();
			if (mesh.is_valid()) {
				_drawn_shares(kind);
			}
		}
		Ref<MultiMesh> mm;
		mm.instantiate();
		mm->set_transform_format(MultiMesh::TRANSFORM_3D);
		mm->set_mesh(mesh);
		mm->set_visible_instance_count(0);
		MultiMeshInstance3D *mi = memnew(MultiMeshInstance3D);
		mi->set_multimesh(mm);
		mi->set_as_top_level(true);
		add_child(mi, false, INTERNAL_MODE_FRONT);
		mi->set_global_transform(Transform3D());
		draws.push_back(mi);
		multimeshes.push_back(mm);
	}
	upload_buffers.clear();
	upload_buffers.resize(multimeshes.size());
	places.clear();
	places.resize(multimeshes.size());
	for (Leaf &l : leaves) {
		l.place = -1;
		l.left_place = -1;
		l.placed = false;
	}
}

// What one pixel of the 3D render covers a metre in front of the camera, in metres; 0 without a camera.
float LeafFall3D::_pixel_angle() const {
	const Viewport *viewport = is_inside_tree() ? get_viewport() : nullptr;
	const Camera3D *camera = viewport ? viewport->get_camera_3d() : nullptr;
	if (!camera || camera->get_projection() == Camera3D::PROJECTION_ORTHOGONAL) {
		return 0.0f;
	}
	const float height = viewport->get_visible_rect().size.y * viewport->get_stretch_transform().get_scale().y * viewport->get_scaling_3d_scale();
	const float up = camera->get_camera_projection().columns[1][1];
	return height > 0.0f && up > 0.0f ? 2.0f / (up * height) : 0.0f;
}

// The sizes a kind's shares are worked out for: the least width drawn over the chord, in quarter octaves from a 64th on.
static constexpr int DRAWN_SHARE_SIZES = 61;
static constexpr float DRAWN_SHARE_FIRST = -6.0f;
static constexpr float DRAWN_SHARE_STEPS = 4.0f;

// A leaf whose chord is under this many of the least widths is drawn as a small one; it stays one up to a tenth more.
static constexpr float SMALL_CHORD = 2.0f;
// A small leaf narrower than this many of the least widths is drawn that wide where its broad side shows, and fewer of them:
// room for its length to shrink as it turns edge-on.
static constexpr float DRAWN_BROAD = 1.5f;
// An edge-on leaf is drawn no shorter than this share of the least width: shorter, it is seen in too few frames.
static constexpr float DRAWN_SHORTEST = 0.5f;

// How long and wide (x, y) a small leaf is drawn whose outline looks p_longest by p_shortest and that is to cover p_cover, no
// narrower than p_least.
static Vector2 _drawn_size(float p_longest, float p_shortest, float p_cover, float p_least) {
	const float width = MAX(p_shortest, p_least);
	const float length = CLAMP(p_cover / width, DRAWN_SHORTEST * p_least, MAX(p_longest, DRAWN_BROAD * p_least));
	return Vector2(length, MAX(width, p_cover / length));
}

// What a small leaf seen broad side on is drawn to cover over what it does at its size.
static float _drawn_larger(float p_chord, float p_span, float p_least) {
	const float broad = DRAWN_BROAD * p_least;
	return MAX(p_chord, broad) * MAX(p_span, broad) / (p_chord * p_span);
}

// The share of a kind's small leaves that covers as much as all of them do at their size, over every way a leaf can lie to the
// view. Not from how one leaf lies just now: it would come and go as it tumbles.
void LeafFall3D::_drawn_shares(Kind &r_kind) {
	constexpr int TILTS = 16;
	constexpr int TURNS = 12;
	const float chord = r_kind.extents.x;
	const float span = r_kind.extents.z;
	r_kind.shares.resize(DRAWN_SHARE_SIZES);
	for (int i = 0; i < DRAWN_SHARE_SIZES; i++) {
		const float least = chord * Math::pow(2.0f, DRAWN_SHARE_FIRST + i / DRAWN_SHARE_STEPS);
		const float larger = _drawn_larger(chord, span, least);
		float covered = 0.0f;
		float drawn = 0.0f;
		for (int tilt = 0; tilt < TILTS; tilt++) {
			const float squash = (tilt + 0.5f) / TILTS; // Evenly over the sphere of views.
			const float slant = Math::sqrt(1.0f - squash * squash);
			for (int turn = 0; turn < TURNS; turn++) {
				const float angle = (turn + 0.5f) / TURNS * float(Math::TAU);
				const Vector2 a = Vector2(Math::cos(angle), Math::sin(angle) * squash) * span;
				const Vector2 b = Vector2(-Math::sin(angle), Math::cos(angle) * squash) * chord;
				const float area = Math::abs(a.cross(b));
				const float squares = a.length_squared() + b.length_squared();
				const float longest = Math::sqrt(0.5f * (squares + Math::sqrt(MAX(squares * squares - 4.0f * area * area, 0.0f))));
				const Vector3 view(Math::cos(angle) * slant, squash, Math::sin(angle) * slant);
				float facing = 0.0f;
				for (const Vector3 &point : r_kind.facing) {
					facing += Math::abs(point.dot(view));
				}
				const float cover = facing / FACINGS * chord * span * r_kind.curl;
				const Vector2 size = _drawn_size(longest, area / longest, cover * larger, least);
				covered += cover;
				drawn += size.x * size.y;
			}
		}
		r_kind.shares[i] = MIN(covered / drawn, 1.0f);
	}
}

// A pixel's width at p_position, times min_pixels; 0 where leaves are drawn at their size.
static float _least_width(const Vector3 &p_position, const Transform3D &p_camera, float p_pixel) {
	return p_pixel * MAX(-(p_position - p_camera.origin).dot(p_camera.basis.get_column(2)), 0.0f); // It goes with the depth.
}

// How far a normal may turn from pixel to pixel (squared, both ways added) before raster's roughness limiter
// (rendering/anti_aliasing/screen_space_roughness_limiter) dulls a surface no more; 0 where it is off, as in the path tracer.
float LeafFall3D::_smoothed_bend() const {
	const RendererSceneRenderRD *renderer = RendererSceneRenderRD::get_singleton();
	if (!renderer || !renderer->screen_space_roughness_limiter_is_active() || renderer->screen_space_roughness_limiter_get_amount() <= 0.0f) {
		return 0.0f;
	}
	const Viewport *viewport = is_inside_tree() ? get_viewport() : nullptr;
	if (viewport && viewport->is_using_pathtracing()) {
		const Ref<Environment> environment = WeatherSkyMaterial::find_environment(const_cast<LeafFall3D *>(this));
		if (environment.is_valid() && environment->is_pathtracing_enabled()) {
			return 0.0f;
		}
	}
	// Twice what takes it to its limit: a normal turns slower, the farther it already leans.
	return renderer->screen_space_roughness_limiter_get_limit() / renderer->screen_space_roughness_limiter_get_amount();
}

// How leaf p_index is drawn as a small one: false for one left out. At its size it would fall between the pixels' centres and
// come and go. So it is drawn at least p_least wide, and as many fewer of them, that together they cover as much of the picture
// (as TressFX and Unreal draw hair; Cook et al. 2007, "Stochastic Simplification of Aggregate Detail"). That alone favours the
// leaves seen edge-on, whose cover it multiplies most, and with them the shine at a grazing angle; and stretching a curled leaf
// turns its normals. So a small leaf stands for one point of its own surface: flat, lit as that point is, and covering what that
// point's share of the surface would, its length giving what its width took. Raster dulls a surface whose normal turns from pixel
// to pixel, as a curled leaf's does (_smoothed_bend()): the small one's normal turns as fast across its chord.
bool LeafFall3D::_small_basis(uint32_t p_index, const Transform3D &p_camera, float p_least, float p_smoothed, Basis &r_basis) const {
	const Leaf &l = leaves[p_index];
	const Kind &kind = kinds[l.kind];
	const Basis lies = l.b * kind.turn;
	const float chord = kind.extents.x * l.scale;
	const float span = kind.extents.z * l.scale;
	// Whether it is among the leaves drawn: by its size and distance alone, so it goes once as it gets farther, not as it turns.
	const float at = CLAMP((Math::log2(MAX(p_least / chord, 1e-9f)) - DRAWN_SHARE_FIRST) * DRAWN_SHARE_STEPS, 0.0f, float(DRAWN_SHARE_SIZES - 1));
	const int below = MIN(int(at), DRAWN_SHARE_SIZES - 2);
	const uint32_t chance = hash_murmur3_one_32(p_index);
	if (float(chance) >= Math::lerp(kind.shares[below], kind.shares[below + 1], at - below) * float(UINT32_MAX)) {
		return false;
	}
	// Its sides as seen, in a basis across the view.
	const Vector3 view = (l.p - p_camera.origin).normalized();
	const Vector3 right = view.get_any_perpendicular();
	const Vector3 up = view.cross(right);
	const auto across_view = [&](const Vector3 &p_side) { return Vector2(p_side.dot(right), p_side.dot(up)); };
	const Vector2 a = across_view(lies.get_column(2)) * span;
	const Vector2 b = across_view(lies.get_column(0)) * chord;
	// The singular values of the two are the longest and the shortest its outline is.
	const float turn = 0.5f * Math::atan2(2.0f * float(a.dot(b)), float(a.length_squared() - b.length_squared()));
	const float c = Math::cos(turn);
	const float s = Math::sin(turn);
	const Vector2 major = a * c + b * s;
	const float longest = MAX(float(major.length()), 1e-9f);
	// The point it stands for, picked by how much of it the viewer sees (as Heitz et al. 2015, "The SGGX Microflake
	// Distribution", pick a visible normal). The same draw every frame, so it moves along the leaf as that turns.
	const Vector3 toward = lies.xform_inv(view);
	const uint32_t hidden = kind.hidden[_seen_from(-toward)];
	float seen[FACINGS];
	float facing = 0.0f;
	float in_sight = 0.0f;
	for (int f = 0; f < FACINGS; f++) {
		const float faces = Math::abs(kind.facing[f].dot(toward));
		facing += faces;
		in_sight += hidden >> f & 1 ? 0.0f : faces;
		seen[f] = in_sight;
	}
	uint32_t random = hash_murmur3_one_32(chance);
	const float draw = random / float(UINT32_MAX) * in_sight;
	int point = 0;
	while (point < FACINGS - 1 && seen[point] <= draw) {
		point++;
	}
	const float cover = facing / FACINGS * chord * span * kind.curl * _drawn_larger(chord, span, p_least);
	const float turned = a.cross(b);
	const Vector2 size = _drawn_size(longest, Math::abs(turned) / longest, cover, p_least);
	const Vector2 u = major / longest * size.x;
	const Vector2 v = Vector2(-major.y, major.x) / longest * (turned < 0.0f ? -size.y : size.y);
	Vector3 plane = lies.xform(kind.facing[point]);
	Vector3 normal = lies.xform(kind.lit[point]);
	if ((plane.dot(view) < 0.0f) != (lies.get_column(1).dot(view) < 0.0f)) { // The outline shows the leaf's other side.
		plane = -plane;
		normal = -normal;
	}
	// An edge-on leaf is drawn larger than the rest (DRAWN_SHORTEST), and fewer leaves are drawn for it. So by the share it is
	// too large it is lit as one of those left out: as any leaf, however it lies, seen as often as it covers. That is a point of
	// a sphere, evenly over the sphere's disc.
	random = hash_murmur3_one_32(random);
	if (random / float(UINT32_MAX) * size.x * size.y > cover) {
		random = hash_murmur3_one_32(random);
		const float height = random / float(UINT32_MAX) * 2.0f - 1.0f;
		random = hash_murmur3_one_32(random);
		const float angle = random / float(UINT32_MAX) * float(Math::TAU);
		const float across = Math::sqrt(1.0f - height * height);
		normal = (Vector3(across * Math::cos(angle), height, across * Math::sin(angle)) * 0.999f - view).normalized();
		if (lies.get_column(1).dot(view) > 0.0f) {
			normal = -normal;
		}
		plane = normal;
	}
	Vector2 z = (u * c - v * s) / kind.extents.z;
	Vector2 x = (u * s + v * c) / kind.extents.x;
	const Vector2 across = across_view(plane);
	const float leaning = across.length();
	if (p_smoothed > 0.0f && longest < DRAWN_BROAD * p_least && leaning > 1e-3f) {
		// Its normal turns across its chord (below). Along a chord that goes away from the viewer it would turn past the horizon,
		// where a surface shines most. A leaf this short shows no direction of its own, so its
		// chord lies level to the viewer, and the normal turns round the view.
		z = across / leaning * (size.y / kind.extents.z);
		x = Vector2(-across.y, across.x) / leaning * ((turned < 0.0f ? -size.x : size.x) / kind.extents.x);
	}
	// It lies in that point's plane, but no deeper than it is long.
	const float across_plane = plane.dot(view);
	const float steep = Math::abs(across_plane) > 1e-3f ? across_plane : (across_plane < 0.0f ? -1e-3f : 1e-3f);
	const float depth_x = -float(x.dot(across)) / steep;
	const float depth_z = -float(z.dot(across)) / steep;
	const float deepest = MAX(Math::abs(depth_x) * kind.extents.x, Math::abs(depth_z) * kind.extents.z);
	const float depth = deepest > span ? span / deepest : 1.0f;
	const Vector3 across_chord = right * x.x + up * x.y + view * (depth_x * depth);
	// How much of the normal the y axis holds against what its mesh leans it out by: all but all, or as little as turns it from
	// pixel to pixel by what the real leaf's would, seen as slanted.
	const float leans = across_chord.length();
	float upright = 100.0f * leans;
	if (p_smoothed > 0.0f) {
		const float pixel = p_least / min_pixels;
		const float slant = MAX(Math::abs(float(plane.dot(view))), 0.05f);
		const float bend = MIN(0.5f * kind.bend[point] / (l.scale * l.scale) * pixel * pixel * (1.0f + 1.0f / (slant * slant)), p_smoothed);
		// Its chord's share changes over a pixel by the span's length over the area, as seen.
		const float change = pixel * leans * kind.extents.x * float(z.length()) * kind.extents.z / MAX(size.x * size.y, 1e-12f);
		upright = MIN(upright, change / Math::sqrt(MAX(bend, 1e-12f)));
	}
	r_basis.set_column(0, across_chord);
	r_basis.set_column(1, normal * upright);
	r_basis.set_column(2, right * z.x + up * z.y + view * (depth_z * depth));
	return true;
}

// One run of a kind's places written into its buffer. On worker threads.
void LeafFall3D::_upload_places(uint32_t p_chunk, UploadPass *p_pass) {
	const LocalVector<int> &at = *p_pass->at;
	const uint32_t end = MIN((p_chunk + 1) * UPLOAD_CHUNK, at.size());
	float *o = p_pass->buffer + p_chunk * UPLOAD_CHUNK * 12;
	for (uint32_t i = p_chunk * UPLOAD_CHUNK; i < end; i++, o += 12) {
		// Drawn from its second upload on: the first gives its place somewhere to have moved from.
		const Leaf *l = at[i] >= 0 ? &leaves[at[i]] : nullptr;
		Basis b;
		bool drawn = l && (_draw_of(*l, l->small) == p_pass->draw ? l->placed : l->left_place >= 0);
		if (drawn && p_pass->draw >= kinds.size()) {
			drawn = _small_basis(at[i], p_pass->camera, MAX(_least_width(l->p, p_pass->camera, p_pass->least), 1e-6f), p_pass->smoothed, b);
		} else if (drawn) {
			b = l->b.scaled_local(Vector3(l->scale, l->scale, l->scale));
		}
		if (l) {
			o[3] = l->p.x;
			o[7] = l->p.y;
			o[11] = l->p.z;
		}
		if (!drawn) {
			// A gap, or a leaf left out: too small to draw. Not zero, which a ray tracing instance cannot be.
			o[0] = o[5] = o[10] = LEFT_OUT_SCALE;
			o[1] = o[2] = o[4] = o[6] = o[8] = o[9] = 0.0f;
			continue;
		}
		o[0] = b.rows[0][0];
		o[1] = b.rows[0][1];
		o[2] = b.rows[0][2];
		o[4] = b.rows[1][0];
		o[5] = b.rows[1][1];
		o[6] = b.rows[1][2];
		o[8] = b.rows[2][0];
		o[9] = b.rows[2][1];
		o[10] = b.rows[2][2];
	}
}

void LeafFall3D::_upload() {
	if (multimeshes.size() != kinds.size() * 2 || places.size() != multimeshes.size()) {
		_rebuild_draws();
	}
	LocalVector<LocalVector<int>> free_places;
	free_places.resize(places.size());
	for (uint32_t k = 0; k < places.size(); k++) {
		LocalVector<int> &at = places[k];
		int live = 0;
		for (uint32_t i = 0; i < at.size(); i++) {
			if (at[i] >= 0) {
				const Leaf *l = at[i] < int(leaves.size()) ? &leaves[at[i]] : nullptr;
				if (!l || !l->alive || ((_draw_of(*l, l->small) != k || l->place != int(i)) && (_draw_of(*l, !l->small) != k || l->left_place != int(i)))) {
					at[i] = -1;
				}
			}
			live += at[i] >= 0 ? 1 : 0;
		}
		while (!at.is_empty() && at[at.size() - 1] < 0) {
			at.resize(at.size() - 1);
		}
		if (at.size() > 64 && live * 2 < int(at.size())) {
			// Mostly gaps (a gust's leaves have gone): close up, once.
			int to = 0;
			for (const int index : at) {
				if (index >= 0) {
					Leaf &l = leaves[index];
					(_draw_of(l, l.small) == k ? l.place : l.left_place) = to;
					at[to++] = index;
				}
			}
			at.resize(to);
		}
		for (int i = int(at.size()) - 1; i >= 0; i--) {
			if (at[i] < 0) {
				free_places[k].push_back(i); // the lowest last: taken first
			}
		}
	}
	const Camera3D *view_camera = is_inside_tree() ? get_viewport()->get_camera_3d() : nullptr;
	const Transform3D camera = view_camera ? view_camera->get_global_transform().orthonormalized() : Transform3D();
	const float pixel = min_pixels * _pixel_angle();
	const float smoothed = _smoothed_bend();
	for (uint32_t i = 0; i < leaves.size(); i++) {
		Leaf &l = leaves[i];
		if (!l.alive) {
			l.placed = false;
			continue;
		}
		const float limit = SMALL_CHORD * (l.small ? 1.1f : 1.0f) * _least_width(l.p, camera, pixel);
		const bool small = l.lying < 0.0f && !kinds[l.kind].shares.is_empty() && kinds[l.kind].extents.x * l.scale < limit;
		if (l.place >= 0) {
			if (!l.placed) {
				l.placed = true;
				l.left_place = -1;
				continue;
			}
			if (small == l.small) {
				continue;
			}
			// It is drawn where it was once more, while its new place gets somewhere to have moved from.
			l.left_place = l.place;
			l.place = -1;
			l.placed = false;
		}
		l.small = small;
		const uint32_t draw = _draw_of(l, l.small);
		LocalVector<int> &gaps = free_places[draw];
		if (!gaps.is_empty()) {
			l.place = gaps[gaps.size() - 1];
			gaps.resize(gaps.size() - 1);
			places[draw][l.place] = i;
		} else {
			l.place = places[draw].size();
			places[draw].push_back(i);
		}
	}
	for (uint32_t k = 0; k < places.size(); k++) {
		const LocalVector<int> &at = places[k];
		const int count = at.size();
		if (count > multimeshes[k]->get_instance_count()) {
			// Room for the leaves this kind has, not for the whole budget: every upload writes all of it. The new buffer
			// takes last frame's leaves first, so the frame that grows it keeps its motion vectors.
			const int room = MIN(int(Math::next_power_of_2(uint32_t(MAX(count, 64)))), MAX(max_leaves, count));
			multimeshes[k]->set_instance_count(room);
			upload_buffers[k].resize_initialized(room * 12);
			RenderingServer::get_singleton()->multimesh_set_buffer(multimeshes[k]->get_rid(), upload_buffers[k]);
		}
		UploadPass pass;
		pass.at = &at;
		pass.draw = k;
		pass.camera = camera;
		pass.least = pixel;
		pass.smoothed = smoothed;
		pass.buffer = upload_buffers[k].ptrw();
		const int chunks = Math::division_round_up(count, int(UPLOAD_CHUNK));
		if (chunks > 1) {
			WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
			pool->wait_for_group_task_completion(pool->add_template_group_task(this, &LeafFall3D::_upload_places, &pass, chunks, -1, true, SNAME("LeafFall3D drawn leaves")));
		} else if (chunks == 1) {
			_upload_places(0, &pass);
		}
		if (count > 0) {
			RenderingServer::get_singleton()->multimesh_set_buffer(multimeshes[k]->get_rid(), upload_buffers[k]);
			AABB bounds;
			const Ref<Mesh> mesh = multimeshes[k]->get_mesh(); // None for a plant without leaves.
			if (mesh.is_valid() && drawn_bounds(upload_buffers[k].ptr(), count, mesh->get_aabb(), bounds) && bounds != draws[k]->get_custom_aabb()) {
				draws[k]->set_custom_aabb(bounds);
			}
		}
		if (multimeshes[k]->get_visible_instance_count() != count) {
			multimeshes[k]->set_visible_instance_count(count);
		}
	}
}

// Crowns from the scene's vegetation (VegetationField3D.get_crowns_near) and their shedding from the trees'
// phenology (TreeGenerator.get_leaf_season): each day a crown sheds the rise in its species' fallen_fraction
// from today to tomorrow, so the leaf fall follows the same autumn the crowns show.
void LeafFall3D::_refresh_auto_crowns(const WorldWeather *p_weather, const Vector3 &p_camera) {
	// Seasons for today and tomorrow.
	if (p_weather) {
		const int day = p_weather->day_of_year();
		if (day != auto_day) {
			auto_day = day;
			auto_season = p_weather->season_at(Vector3(p_camera.x, _ground_at(p_camera), p_camera.z), day);
			auto_season_next = p_weather->season_at(Vector3(p_camera.x, _ground_at(p_camera), p_camera.z), day % 365 + 1);
			preset_shed.clear();
		}
	} else if (auto_day != 0) {
		auto_day = 0;
		auto_season = Dictionary();
		auto_season_next = Dictionary();
		preset_shed.clear();
	}
	// The fields.
	const LocalVector<VegetationField3D *> fields = _find_fields();
	// Drop the old automatic crowns, keep the ones added by hand.
	LocalVector<Crown> kept;
	for (const Crown &c : crowns) {
		if (!c.automatic) {
			kept.push_back(c);
		}
	}
	crowns = kept;
	for (VegetationField3D *f : fields) {
		const Array near = f->get_crowns_near(p_camera, range);
		for (int i = 0; i < near.size(); i++) {
			const Dictionary d = near[i];
			const int preset = d.get("preset", -1);
			const int plant_preset = d.get("plant_preset", -1);
			if ((preset < 0 || preset >= TreeGenerator::PRESET_MAX) && plant_preset >= 0 && plant_preset < PlantGenerator::PRESET_MAX) {
				// A ground plant with a crown (bamboo): evergreen, its leaves torn off by the wind (wind_shed) and a few
				// old ones shed every day (shed_rate's twentieth, as storms take a tree's green leaves in summer).
				const int key = -1 - plant_preset;
				int pkind = -1;
				const int *pk = preset_kind.getptr(key);
				if (pk) {
					pkind = *pk;
				} else if (kinds.size() < 512) {
					pkind = add_plant_kinds(plant_preset, auto_season, 6);
					preset_kind[key] = pkind;
				}
				if (pkind < 0) {
					continue;
				}
				const Vector3 pos = d.get("position", Vector3());
				const float h = d.get("height", 6.0f);
				const float base = d.get("crown_base", h * 0.4f);
				const float r = MAX(float(d.get("crown_radius", 1.0f)), 0.2f);
				Crown c;
				c.center = pos + Vector3(0, (base + h) * 0.5f, 0);
				c.radii = Vector3(r, MAX((h - base) * 0.5f, 0.3f), r);
				c.kind = pkind;
				c.leaves = leaf_area_index * Math::PI * r * r / MAX(kinds[pkind].area, 1e-5f);
				c.shed_daily = shed_rate * 0.05f;
				c.automatic = true;
				crowns.push_back(c);
				continue;
			}
			if (preset < 0 || preset >= TreeGenerator::PRESET_MAX) {
				continue;
			}
			// Leaf kinds, made again a week on so the colours follow the autumn.
			int kind = -1;
			const int *k = preset_kind.getptr(preset);
			const int *kd = preset_kind_day.getptr(preset);
			if (k && kd && Math::abs(*kd - auto_day) < 7) {
				kind = *k;
			} else if (kinds.size() < 512) {
				const float fallen = TreeGenerator::get_leaf_season(TreeGenerator::Preset(preset), auto_season).get("fallen_fraction", 0.0f);
				kind = add_tree_kinds(preset, auto_season, 4, fallen > 0.02f);
				preset_kind[preset] = kind;
				preset_kind_day[preset] = auto_day;
			} else if (k) {
				kind = *k;
			}
			if (kind < 0) {
				continue;
			}
			// The day's share: the rise in fallen_fraction; storms still tear a few green leaves off in summer.
			float *sh = preset_shed.getptr(preset);
			if (!sh) {
				const Dictionary a = TreeGenerator::get_leaf_season(TreeGenerator::Preset(preset), auto_season);
				const Dictionary b = TreeGenerator::get_leaf_season(TreeGenerator::Preset(preset), auto_season_next);
				const float fa = a.get("fallen_fraction", 0.0f), fb = b.get("fallen_fraction", 0.0f);
				const float out = a.get("leaf_out", 1.0f);
				float share = 0.0f;
				if (fa < 1.0f && out > 0.0f) {
					// A share of the leaves still on the crown.
					share = MAX((fb - fa) / MAX(1.0f - fa, 0.05f), shed_rate * 0.05f) * out;
				}
				sh = &preset_shed.insert(preset, share)->value;
			}
			const Vector3 pos = d.get("position", Vector3());
			const float h = d.get("height", 10.0f);
			const float base = d.get("crown_base", h * 0.35f);
			const float r = MAX(float(d.get("crown_radius", 2.0f)), 0.2f);
			Crown c;
			c.center = pos + Vector3(0, (base + h) * 0.5f, 0);
			c.radii = Vector3(r, MAX((h - base) * 0.5f, 0.3f), r);
			c.kind = kind;
			const float fa = TreeGenerator::get_leaf_season(TreeGenerator::Preset(preset), auto_season).get("fallen_fraction", 0.0f);
			c.leaves = leaf_area_index * Math::PI * r * r / MAX(kinds[kind].area, 1e-5f) * (1.0f - fa);
			c.shed_daily = *sh;
			c.automatic = true;
			crowns.push_back(c);
		}
	}
	shed_accum.clear(); // resized with fresh random phases in _step
}

float LeafFall3D::get_preset_shed_daily(int p_preset) const {
	const float *sh = preset_shed.getptr(p_preset);
	return sh ? *sh : -1.0f;
}

void LeafFall3D::refresh_crowns_near(const Vector3 &p_position) {
	_refresh_auto_crowns(WorldContracts::weather()->has_provider() ? WorldContracts::weather() : nullptr, p_position);
	auto_timer = 2.0f;
}

void LeafFall3D::set_auto_crowns(bool p_v) {
	auto_crowns = p_v;
	auto_timer = 0.0f;
	if (!p_v) {
		LocalVector<Crown> kept;
		for (const Crown &c : crowns) {
			if (!c.automatic) {
				kept.push_back(c);
			}
		}
		crowns = kept;
		shed_accum.clear();
	}
}

void LeafFall3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (!Engine::get_singleton()->is_editor_hint()) {
				rng.seed(uint64_t(get_instance_id()));
				set_physics_process_internal(true);
				set_process_internal(true);
			}
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			if (!enabled) {
				return;
			}
			// A body kicks leaves at every physics step, so a fast one leaves no gaps. The leaves themselves are stepped
			// once a frame, after its last physics step and over all of them: the wind and the ground are read once, and
			// the flight takes its own small steps whatever the time it covers.
			const float dt = float(get_physics_process_delta_time());
			spawn_cam = _camera_position();
			_forget_give_up();
			_kick_step(dt, spawn_cam);
			step_due += dt;
			physics_steps++;
			if (Engine::get_singleton()->is_last_physics_step()) {
				_step(step_due);
				step_due = 0.0f;
				upload_pending = true;
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			// Once a drawn frame, however many physics steps it took.
			if (upload_pending) {
				upload_pending = false;
				_upload();
			}
		} break;
	}
}

void LeafFall3D::set_max_leaves(int p_v) {
	max_leaves = CLAMP(p_v, 1, 65536);
	leaves.clear();
	free_slots.clear();
	alive_count = 0;
	multimeshes.clear();
	for (MultiMeshInstance3D *d : draws) {
		if (d) {
			d->queue_free();
		}
	}
	draws.clear();
}

int LeafFall3D::add_kind(const Ref<Mesh> &p_mesh, float p_length, float p_area, float p_mass, float p_flutter) {
	Kind k;
	k.mesh = p_mesh;
	k.length = MAX(p_length, 0.001f);
	k.area = MAX(p_area, 1e-6f);
	k.mass = MAX(p_mass, 1e-7f);
	k.flutter = CLAMP(p_flutter, 0.0f, 1.0f);
	kinds.push_back(k);
	multimeshes.clear();
	return kinds.size() - 1;
}

// A ground plant's leaves (PlantGenerator.make_leaf_mesh: bamboo's), fresh: the wind tears them off green or yellowed.
int LeafFall3D::add_plant_kinds(int p_preset, const Dictionary &p_season, int p_variants) {
	ERR_FAIL_INDEX_V(p_preset, int(PlantGenerator::PRESET_MAX), -1);
	const PlantGenerator::Preset preset = PlantGenerator::Preset(p_preset);
	const Dictionary ph = PlantGenerator::get_leaf_physics(preset);
	const int first = kinds.size();
	const int n = CLAMP(p_variants, 1, 16);
	for (int v = 0; v < n; v++) {
		add_kind(PlantGenerator::make_leaf_mesh(preset, p_season, v), ph.get("length", 0.1f), ph.get("area", 0.002f), ph.get("mass_fresh", 0.0002f), ph.get("flutter", 1.0f));
	}
	for (int i = first; i < first + n; i++) {
		kinds[i].group_first = first;
		kinds[i].group_count = n;
	}
	return first;
}

int LeafFall3D::add_tree_kinds(int p_preset, const Dictionary &p_season, int p_variants, bool p_dry) {
	const TreeGenerator::Preset preset = TreeGenerator::Preset(p_preset);
	const Dictionary ph = TreeGenerator::get_leaf_physics(preset);
	const float length = ph.get("length", 0.08f);
	const float area = ph.get("area", 0.003f);
	const float mass = p_dry ? float(ph.get("mass_dry", 0.0002f)) : float(ph.get("mass_fresh", 0.0005f));
	const float flutter = ph.get("flutter", 1.0f);
	const int first = kinds.size();
	const int n = CLAMP(p_variants, 1, 16);
	for (int v = 0; v < n; v++) {
		add_kind(TreeGenerator::make_leaf_mesh(preset, p_season, v), length, area, mass, flutter);
	}
	for (int i = first; i < first + n; i++) {
		kinds[i].group_first = first;
		kinds[i].group_count = n;
	}
	return first;
}

void LeafFall3D::clear_kinds() {
	kinds.clear();
	leaves.clear();
	free_slots.clear();
	alive_count = 0;
	_rebuild_draws();
}

int LeafFall3D::add_crown(const Vector3 &p_center, const Vector3 &p_radii, int p_kind, float p_leaves) {
	Crown c;
	c.center = p_center;
	c.radii = p_radii.abs();
	c.kind = MAX(p_kind, 0);
	c.leaves = MAX(p_leaves, 0.0f);
	crowns.push_back(c);
	return crowns.size() - 1;
}

void LeafFall3D::clear_crowns() {
	crowns.clear();
	shed_accum.clear();
}

PackedVector4Array LeafFall3D::get_leaf_states() const {
	PackedVector4Array out;
	for (const Leaf &l : leaves) {
		if (l.alive) {
			out.push_back(Vector4(l.p.x, l.p.y, l.p.z, l.lying >= 0.0f ? 1.0f : 0.0f));
		}
	}
	return out;
}

PackedVector3Array LeafFall3D::get_leaf_velocities() const {
	PackedVector3Array out;
	for (const Leaf &l : leaves) {
		if (l.alive) {
			out.push_back(l.v);
		}
	}
	return out;
}

PackedVector3Array LeafFall3D::get_leaf_normals() const {
	PackedVector3Array out;
	for (const Leaf &l : leaves) {
		if (l.alive) {
			out.push_back(l.b.get_column(1));
		}
	}
	return out;
}

void LeafFall3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &LeafFall3D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &LeafFall3D::is_enabled);
	ClassDB::bind_method(D_METHOD("set_max_leaves", "count"), &LeafFall3D::set_max_leaves);
	ClassDB::bind_method(D_METHOD("get_max_leaves"), &LeafFall3D::get_max_leaves);
	ClassDB::bind_method(D_METHOD("set_range", "range"), &LeafFall3D::set_range);
	ClassDB::bind_method(D_METHOD("get_range"), &LeafFall3D::get_range);
	ClassDB::bind_method(D_METHOD("set_auto_crowns", "enabled"), &LeafFall3D::set_auto_crowns);
	ClassDB::bind_method(D_METHOD("is_auto_crowns"), &LeafFall3D::is_auto_crowns);
	ClassDB::bind_method(D_METHOD("set_vegetation_field", "path"), &LeafFall3D::set_vegetation_field);
	ClassDB::bind_method(D_METHOD("get_vegetation_field"), &LeafFall3D::get_vegetation_field);
	ClassDB::bind_method(D_METHOD("set_leaf_area_index", "lai"), &LeafFall3D::set_leaf_area_index);
	ClassDB::bind_method(D_METHOD("get_leaf_area_index"), &LeafFall3D::get_leaf_area_index);
	ClassDB::bind_method(D_METHOD("get_preset_shed_daily", "preset"), &LeafFall3D::get_preset_shed_daily);
	ClassDB::bind_method(D_METHOD("refresh_crowns_near", "position"), &LeafFall3D::refresh_crowns_near);
	ClassDB::bind_method(D_METHOD("set_shed_rate", "rate"), &LeafFall3D::set_shed_rate);
	ClassDB::bind_method(D_METHOD("get_shed_rate"), &LeafFall3D::get_shed_rate);
	ClassDB::bind_method(D_METHOD("set_wind_shed", "factor"), &LeafFall3D::set_wind_shed);
	ClassDB::bind_method(D_METHOD("get_wind_shed"), &LeafFall3D::get_wind_shed);
	ClassDB::bind_method(D_METHOD("set_lift_speed", "speed"), &LeafFall3D::set_lift_speed);
	ClassDB::bind_method(D_METHOD("get_lift_speed"), &LeafFall3D::get_lift_speed);
	ClassDB::bind_method(D_METHOD("set_litter_density", "density"), &LeafFall3D::set_litter_density);
	ClassDB::bind_method(D_METHOD("get_litter_density"), &LeafFall3D::get_litter_density);
	ClassDB::bind_method(D_METHOD("set_lie_time", "seconds"), &LeafFall3D::set_lie_time);
	ClassDB::bind_method(D_METHOD("get_lie_time"), &LeafFall3D::get_lie_time);
	ClassDB::bind_method(D_METHOD("set_weather_map", "path"), &LeafFall3D::set_weather_map);
	ClassDB::bind_method(D_METHOD("get_weather_map"), &LeafFall3D::get_weather_map);
	ClassDB::bind_method(D_METHOD("add_kind", "mesh", "length", "area", "mass", "flutter"), &LeafFall3D::add_kind);
	ClassDB::bind_method(D_METHOD("add_tree_kinds", "preset", "season", "variants", "dry"), &LeafFall3D::add_tree_kinds, DEFVAL(4), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("add_plant_kinds", "preset", "season", "variants"), &LeafFall3D::add_plant_kinds, DEFVAL(4));
	ClassDB::bind_method(D_METHOD("clear_kinds"), &LeafFall3D::clear_kinds);
	ClassDB::bind_method(D_METHOD("get_kind_count"), &LeafFall3D::get_kind_count);
	ClassDB::bind_method(D_METHOD("add_crown", "center", "radii", "kind", "leaves"), &LeafFall3D::add_crown);
	ClassDB::bind_method(D_METHOD("clear_crowns"), &LeafFall3D::clear_crowns);
	ClassDB::bind_method(D_METHOD("get_crown_count"), &LeafFall3D::get_crown_count);
	ClassDB::bind_method(D_METHOD("drop_leaf", "position", "kind"), &LeafFall3D::drop_leaf);
	ClassDB::bind_method(D_METHOD("get_leaf_count"), &LeafFall3D::get_leaf_count);
	ClassDB::bind_method(D_METHOD("get_lifted_count"), &LeafFall3D::get_lifted_count);
	ClassDB::bind_method(D_METHOD("get_kicked_count"), &LeafFall3D::get_kicked_count);
	ClassDB::bind_method(D_METHOD("get_crept_count"), &LeafFall3D::get_crept_count);
	ClassDB::bind_method(D_METHOD("get_sliding_count"), &LeafFall3D::get_sliding_count);
	ClassDB::bind_method(D_METHOD("set_creep_speed", "speed"), &LeafFall3D::set_creep_speed);
	ClassDB::bind_method(D_METHOD("get_creep_speed"), &LeafFall3D::get_creep_speed);
	ClassDB::bind_method(D_METHOD("set_field_litter", "density"), &LeafFall3D::set_field_litter);
	ClassDB::bind_method(D_METHOD("get_field_litter"), &LeafFall3D::get_field_litter);
	ClassDB::bind_method(D_METHOD("get_floating_count"), &LeafFall3D::get_floating_count);
	ClassDB::bind_method(D_METHOD("get_buried_count"), &LeafFall3D::get_buried_count);
	ClassDB::bind_method(D_METHOD("set_leeway", "share"), &LeafFall3D::set_leeway);
	ClassDB::bind_method(D_METHOD("get_leeway"), &LeafFall3D::get_leeway);
	ClassDB::bind_method(D_METHOD("set_min_pixels", "pixels"), &LeafFall3D::set_min_pixels);
	ClassDB::bind_method(D_METHOD("get_min_pixels"), &LeafFall3D::get_min_pixels);
	ClassDB::bind_method(D_METHOD("get_step_time"), &LeafFall3D::get_step_time);
	ClassDB::bind_method(D_METHOD("get_step_counts"), &LeafFall3D::get_step_counts);
	ClassDB::bind_method(D_METHOD("get_leaf_states"), &LeafFall3D::get_leaf_states);
	ClassDB::bind_method(D_METHOD("get_leaf_velocities"), &LeafFall3D::get_leaf_velocities);
	ClassDB::bind_method(D_METHOD("get_leaf_normals"), &LeafFall3D::get_leaf_normals);
	ClassDB::bind_static_method("LeafFall3D", D_METHOD("simulate_plate", "length", "area", "mass", "flutter", "wind", "tilt_degrees", "seconds", "air_density"), &LeafFall3D::simulate_plate, DEFVAL(1.2f));

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_leaves", PROPERTY_HINT_RANGE, "1,65536,1"), "set_max_leaves", "get_max_leaves");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "range", PROPERTY_HINT_RANGE, "1,500,0.1,suffix:m"), "set_range", "get_range");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_crowns"), "set_auto_crowns", "is_auto_crowns");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "vegetation_field", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "VegetationField3D"), "set_vegetation_field", "get_vegetation_field");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "leaf_area_index", PROPERTY_HINT_RANGE, "0,12,0.1"), "set_leaf_area_index", "get_leaf_area_index");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shed_rate", PROPERTY_HINT_RANGE, "0,1,0.0001"), "set_shed_rate", "get_shed_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wind_shed", PROPERTY_HINT_RANGE, "0,200,0.1"), "set_wind_shed", "get_wind_shed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lift_speed", PROPERTY_HINT_RANGE, "0.1,20,0.1,suffix:m/s"), "set_lift_speed", "get_lift_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "creep_speed", PROPERTY_HINT_RANGE, "0.1,20,0.1,suffix:m/s"), "set_creep_speed", "get_creep_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "field_litter", PROPERTY_HINT_RANGE, "0,500,0.1"), "set_field_litter", "get_field_litter");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "litter_density", PROPERTY_HINT_RANGE, "0,500,0.1"), "set_litter_density", "get_litter_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lie_time", PROPERTY_HINT_RANGE, "0,3600,1,suffix:s"), "set_lie_time", "get_lie_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "leeway", PROPERTY_HINT_RANGE, "0,0.2,0.001"), "set_leeway", "get_leeway");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_pixels", PROPERTY_HINT_RANGE, "0,4,0.01"), "set_min_pixels", "get_min_pixels");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "weather_map", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "WeatherMap3D"), "set_weather_map", "get_weather_map");
}
