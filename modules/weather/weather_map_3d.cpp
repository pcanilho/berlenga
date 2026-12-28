/**************************************************************************/
/*  weather_map_3d.cpp                                                    */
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

#include "weather_map_3d.h"

#include "weather_sky_material.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/hash_set.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/resources/empty_effect_maps.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/sky_material.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/environment.h"
#include "scene/resources/sky.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"

#include "modules/world/wide_float.h"

#include <cmath>

WeatherMap3D *WeatherMap3D::active = nullptr;

namespace {

constexpr float KARMAN = 0.4f;
// sigma_u = 2.4 u* in the surface layer (Panofsky and Dutton), so sigma_u / U10 = 2.4 kappa / ln(10 / z0)
// = 0.96 / ln(10 / z0): the IEC turbulence intensity 1 / ln(z / z0) at 10 m.
constexpr float SIGMA_U_PER_USTAR = 2.4f;
// IEC 61400-1 Kaimal model below 60 m: Lambda = 0.7 z, integral lengths 8.1, 2.7 and 0.66 Lambda, and
// sigma_v = 0.8 sigma_u, sigma_w = 0.5 sigma_u. Taken at 10 m.
constexpr float KAIMAL_LAMBDA = 7.0f;
const float KAIMAL_L[3] = { 8.1f * KAIMAL_LAMBDA, 2.7f * KAIMAL_LAMBDA, 0.66f * KAIMAL_LAMBDA };
const float KAIMAL_SIGMA[3] = { 1.0f, 0.8f, 0.5f };
// The share of the Kaimal variance at n and above: the spectrum 4 / (1 + 6 n)^(5/3) integrated.
float kaimal_tail(float p_n) {
	return Math::pow(1.0f + 6.0f * MAX(p_n, 0.0f), -2.0f / 3.0f);
}
// The Oseguera-Bowles radial profile (R / r)(1 - exp(-(r / R)^2)) peaks at r = 1.121 R with 0.6382.
constexpr float DOWNBURST_PEAK = 0.6382f;

// Saturation vapour pressure over water (hPa), Magnus formula (Alduchov and Eskridge 1996).
float saturation_vapour_pressure(float p_celsius) {
	return 6.112f * Math::exp(17.62f * p_celsius / (243.12f + p_celsius));
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// Gusts

// Kaimal turbulence, in wavenumber: under Taylor's frozen turbulence f = k U / 2 pi, so with n = f L / U the
// IEC spectrum f S(f) / sigma^2 = 4 n / (1 + 6 n)^(5/3) is S(n) = 4 / (1 + 6 n)^(5/3) per unit n, whatever
// the wind speed. Its variance between n1 and n2 is (1 + 6 n1)^(-2/3) - (1 + 6 n2)^(-2/3). Each axis gets
// GUSTS_PER_AXIS log-spaced bands; a band becomes one plane wave of that variance (amplitude sqrt(2 v)),
// mostly along the wind and turned a little across it, so gusts are longer along the wind than across it
// as measured (Davenport's coherence falls faster across the wind).
void WeatherMap3D::_build_gusts(bool p_keep_phases) {
	RandomPCG rng(0x5eed1e57u);
	const float n_min = 0.004f;
	const float n_max = 25.0f;
	for (int axis = 0; axis < 3; axis++) {
		// The waves stop where the eddies take over (wavelengths under two eddy sizes), so the two together carry
		// the spectrum's whole variance, sigma_u = 2.4 u*, as measured.
		const float n_cut = eddy_strength > 0.0f ? KAIMAL_L[axis] / (2.0f * eddy_size) : n_max;
		for (int i = 0; i < GUSTS_PER_AXIS; i++) {
			const float t0 = float(i) / GUSTS_PER_AXIS;
			const float t1 = float(i + 1) / GUSTS_PER_AXIS;
			const float n0 = i == 0 ? 0.0f : n_min * Math::pow(n_max / n_min, t0);
			const float n1 = n_min * Math::pow(n_max / n_min, t1);
			const float var = n0 >= n_cut ? 0.0f : kaimal_tail(n0) - kaimal_tail(MIN(n1, n_cut));
			const float nc = i == 0 ? 0.5f * n1 : Math::sqrt(n0 * n1);
			const float k = float(Math::TAU) * nc / KAIMAL_L[axis];
			const float turn = (rng.randf() * 2.0f - 1.0f) * 0.6f;
			Gust &g = gusts[axis * GUSTS_PER_AXIS + i];
			g.k = Vector2(k, k * turn);
			g.amplitude = KAIMAL_SIGMA[axis] * Math::sqrt(2.0f * MAX(var, 0.0f));
			const double phase = rng.randf() * float(Math::TAU);
			if (!p_keep_phases) {
				g.phase = phase;
			}
		}
	}
	_fill_gust_lanes();
}

float WeatherMap3D::get_sigma_u(float p_wind10) const {
	return gust_intensity * SIGMA_U_PER_USTAR * KARMAN / Math::log(10.0f / MAX(cur_roughness, 1e-5f)) * MAX(p_wind10, 0.0f);
}

// The eddies' spread per component over sigma_u: the Kaimal variance at wavelengths under two eddy sizes, the
// three axes' shares averaged (about 0.3 for 4 m eddies: 0.28, 0.32 and 0.30 of sigma_u along, across and up).
float WeatherMap3D::get_eddy_share() const {
	float v = 0.0f;
	for (int axis = 0; axis < 3; axis++) {
		v += KAIMAL_SIGMA[axis] * KAIMAL_SIGMA[axis] * kaimal_tail(KAIMAL_L[axis] / (2.0f * eddy_size));
	}
	return Math::sqrt(v / 3.0f);
}

void WeatherMap3D::_fill_gust_lanes() {
	for (int i = 0; i < GUST_COUNT; i++) {
		gust_lanes.along[i] = gusts[i].k.x;
		gust_lanes.across[i] = gusts[i].k.y;
		gust_lanes.amplitude[i] = gusts[i].amplitude;
		gust_lanes.phase[i] = float(gusts[i].phase);
	}
}

Vector3 WeatherMap3D::_gust_at(Vector3 p_position, Vector2 p_mean) const {
	const float speed = p_mean.length();
	if (speed < 1e-3f || gust_intensity <= 0.0f) {
		return Vector3();
	}
	const float z0 = MAX(cur_roughness, 1e-5f);
	const float sigma = gust_intensity * SIGMA_U_PER_USTAR * KARMAN / Math::log(10.0f / z0) * speed;
	// Phases are in the base wind's frame, so the pattern is one field everywhere.
	const Vector2 ea = cur_wind_direction;
	const Vector2 ec(-ea.y, ea.x);
	const Vector2 p(p_position.x, p_position.z);
	const float a = p.dot(ea);
	const float c = p.dot(ec);
	float g[3];
	static_assert(GUSTS_PER_AXIS == 8);
	for (int axis = 0; axis < 3; axis++) {
		// An axis's eight waves, four at a time.
		WideFloat sum[2];
		for (int half = 0; half < 2; half++) {
			const int i = axis * GUSTS_PER_AXIS + half * 4;
			WideFloat sine, cosine;
			(WideFloat::load(gust_lanes.along + i) * a + WideFloat::load(gust_lanes.across + i) * c + WideFloat::load(gust_lanes.phase + i)).sincos(sine, cosine);
			sum[half] = WideFloat::load(gust_lanes.amplitude + i) * cosine;
		}
		float w[4];
		(sum[0] + sum[1]).store(w);
		g[axis] = (w[0] + w[2]) + (w[1] + w[3]);
	}
	const Vector2 along = p_mean / speed;
	const Vector2 across(-along.y, along.x);
	const Vector2 h = (along * g[0] + across * g[1]) * sigma;
	return Vector3(h.x, g[2] * sigma, h.y);
}

// Gust patches: faster and slower blobs of air of about gust_patch_size carried across the ground, as the
// coherent sweeps that make honami over crops (Inoue 1955; Finnigan 2000) and cat's paws on water. They
// travel at about 1.8 times the wind at the top of a crop (Raupach, Finnigan and Brunet 1996).
// They belong to the air near the ground and fade out above twice their size, where the Kaimal gusts carry
// the turbulence alone.
float WeatherMap3D::_patch_at(Vector2 p_xz, float p_height) const {
	const float fade = 1.0f - Math::smoothstep(0.5f * gust_patch_size, 2.0f * gust_patch_size, p_height);
	if (gust_patch_strength <= 0.0f || fade <= 0.0f) {
		return 1.0f;
	}
	const float n = WeatherPatches::noise((p_xz - patch_drift) / gust_patch_size);
	return MAX(1.0f + fade * gust_patch_strength * (n - 0.5f) / WeatherPatches::NOISE_STD, 0.05f);
}

// Eddies: the few-metre swirls of the air near the ground that the Kaimal plane waves (longer than about 20 m along
// the wind) and the scalar gust patches cannot carry: the canopy's mixing-layer vortices (Raupach, Finnigan and
// Brunet 1996), what twists one stalk against its neighbour. Curl noise (Bridson, Hourihan and Nordenstam 2007): the
// velocity is the curl of a vector potential of three value noises, so it is divergence free; the potential is
// ramped to 0 at the ground (their boundary ramp, so no air flows into it) and faded out between two and four eddy
// sizes up, where the Kaimal waves carry the turbulence alone. The pattern rides the wind at its own height (Taylor)
// and its lattice scrolls up through itself once per turnover time, size over sigma_u, so the eddies form and fade.
namespace {

// The lattice hashed at one corner of a cell, for the three noises (and one lane over): the seeds are the lanes.
_FORCE_INLINE_ WideFloat eddy_corner(const WideInt &p_x, const WideInt &p_y, const WideInt &p_z) {
	WideInt h = p_x ^ p_y ^ p_z;
	h = h ^ h.shift_right<16>();
	h = h * WideInt::all(0x7feb352du);
	h = h ^ h.shift_right<15>();
	h = h * WideInt::all(0x846ca68bu);
	h = h ^ h.shift_right<16>();
	return WideFloat::from_int(h & WideInt::all(0xffffffu)) / 16777216.0f;
}

// Three value noises at one point with their gradients (quintic fade, Quilez's analytic derivatives), centred on 0.
void eddy_noises(const Vector3 &p_x, float r_value[4], Vector3 r_gradient[3]) {
	typedef WideFloat F;
	const float floor_x = Math::floor(p_x.x);
	const float floor_y = Math::floor(p_x.y);
	const float floor_z = Math::floor(p_x.z);
	const uint32_t ix = uint32_t(int(floor_x)), iy = uint32_t(int(floor_y)), iz = uint32_t(int(floor_z));
	const Vector3 f(p_x.x - floor_x, p_x.y - floor_y, p_x.z - floor_z);
	const Vector3 u = f * f * f * (f * (f * 6.0f - Vector3(15, 15, 15)) + Vector3(10, 10, 10));
	const Vector3 du = f * f * 30.0f * (f * (f - Vector3(2, 2, 2)) + Vector3(1, 1, 1));
	const WideInt mask = WideInt::all(WeatherMap3D::EDDY_PERIOD - 1);
	const WideInt x = WideInt::all(ix) + WideInt::of(0, 31, 62, 93);
	const WideInt y = WideInt::all(iy) + WideInt::of(0, 57, 114, 171);
	const WideInt z = WideInt::all(iz) + WideInt::of(0, 113, 226, 339);
	const WideInt one = WideInt::all(1);
	const WideInt px = WideInt::all(73856093u), py = WideInt::all(19349663u), pz = WideInt::all(83492791u);
	const WideInt x0 = (x & mask) * px, x1 = ((x + one) & mask) * px;
	const WideInt y0 = (y & mask) * py, y1 = ((y + one) & mask) * py;
	const WideInt z0 = (z & mask) * pz, z1 = ((z + one) & mask) * pz;
	const F a = eddy_corner(x0, y0, z0), b = eddy_corner(x1, y0, z0), c = eddy_corner(x0, y1, z0), d = eddy_corner(x1, y1, z0);
	const F e = eddy_corner(x0, y0, z1), g = eddy_corner(x1, y0, z1), h = eddy_corner(x0, y1, z1), k = eddy_corner(x1, y1, z1);
	const F k1 = b - a, k2 = c - a, k3 = e - a, k4 = a - b - c + d, k5 = a - c - e + h, k6 = a - b - e + g;
	const F k7 = b - a + c - d + e - g - h + k;
	const F ux = F::all(u.x), uy = F::all(u.y), uz = F::all(u.z);
	float gradient[3][4];
	((k1 + k4 * uy + k6 * uz + k7 * uy * uz) * float(du.x)).store(gradient[0]);
	((k2 + k5 * uz + k4 * ux + k7 * uz * ux) * float(du.y)).store(gradient[1]);
	((k3 + k6 * ux + k5 * uy + k7 * ux * uy) * float(du.z)).store(gradient[2]);
	for (int i = 0; i < 3; i++) {
		r_gradient[i] = Vector3(gradient[0][i], gradient[1][i], gradient[2][i]);
	}
	(a + k1 * ux + k2 * uy + k3 * uz + k4 * ux * uy + k5 * uy * uz + k6 * uz * ux + k7 * ux * uy * uz - 0.5f).store(r_value);
}

// The lattice turned off the axes (an orthonormal turn, Quilez's): value noise's gradient vanishes across its lattice
// planes, which left level bands of weaker eddies.
const Basis EDDY_TURN(0.0f, 0.8f, 0.6f, -0.8f, 0.36f, -0.48f, -0.6f, -0.48f, 0.64f);

Vector3 eddy_raw_curl(const Vector3 &p_q, float p_ramp, float p_ramp_slope) {
	float n[4];
	Vector3 g[3];
	eddy_noises(EDDY_TURN.xform(p_q), n, g);
	const Vector3 g0 = EDDY_TURN.xform_inv(g[0]);
	const Vector3 g1 = EDDY_TURN.xform_inv(g[1]);
	const Vector3 g2 = EDDY_TURN.xform_inv(g[2]);
	// curl(r psi) = r curl(psi) + grad(r) x psi, grad(r) = (0, r', 0).
	const Vector3 curl(g2.y - g1.z, g0.z - g2.x, g1.x - g0.y);
	return curl * p_ramp + Vector3(p_ramp_slope * n[2], 0.0f, -p_ramp_slope * n[0]);
}

// The raw curl's spread per horizontal component, measured once over the field.
float eddy_norm() {
	static const float norm = []() {
		RandomPCG rng(0xedd1e5u);
		double sum = 0.0;
		const int n = 8192;
		for (int i = 0; i < n; i++) {
			const float draw_1 = rng.randf();
			const float draw_2 = rng.randf();
			const float draw_3 = rng.randf();
			const Vector3 q(draw_3 * 64.0f, draw_2 * 64.0f, draw_1 * 64.0f);
			const Vector3 c = eddy_raw_curl(q, 1.0f, 0.0f);
			sum += double(c.x) * c.x + double(c.z) * c.z;
		}
		return float(Math::sqrt(sum / (2.0 * n)));
	}();
	return norm;
}

} // namespace

Vector3 WeatherMap3D::eddy_curl(const Vector3 &p_q, float p_height_over_size) {
	const float s = p_height_over_size;
	if (s <= 0.0f || s >= 4.0f) {
		return Vector3();
	}
	// Bridson's ramp, 15/8 s - 10/8 s^3 + 3/8 s^5 over the first size, times the fade from two to four sizes up.
	const float sr = MIN(s, 1.0f);
	const float ramp = s < 1.0f ? (15.0f * sr - 10.0f * sr * sr * sr + 3.0f * sr * sr * sr * sr * sr) / 8.0f : 1.0f;
	const float ramp_slope = s < 1.0f ? (15.0f - 30.0f * sr * sr + 15.0f * sr * sr * sr * sr) / 8.0f : 0.0f;
	const float t = CLAMP((s - 2.0f) * 0.5f, 0.0f, 1.0f);
	const float fade = 1.0f - t * t * (3.0f - 2.0f * t);
	const float fade_slope = s > 2.0f ? -3.0f * t * (1.0f - t) : 0.0f;
	return eddy_raw_curl(p_q, ramp * fade, ramp_slope * fade + ramp * fade_slope) / eddy_norm();
}

Vector3 WeatherMap3D::_eddy_at(const Vector3 &p_position, float p_height, float p_sigma) const {
	if (eddy_strength <= 0.0f || p_sigma <= 0.0f) {
		return Vector3();
	}
	const float inv = 1.0f / eddy_size;
	const Vector3 q((p_position.x - eddy_drift.x) * inv, p_position.y * inv + eddy_drift.y, (p_position.z - eddy_drift.z) * inv);
	return eddy_curl(q, p_height * inv) * (eddy_strength * eddy_share * p_sigma);
}

// ---------------------------------------------------------------------------------------------------------
// Wind over terrain (docs/ideas/wind.md)

void WeatherMap3D::_find_terrain_source() {
	if (!Thread::is_main_thread()) {
		return; // the scene tree is the main thread's: a worker keeps the source last found
	}
	terrain_height_object = ObjectID();
	terrain_height_by_data = false;
	if (!is_inside_tree()) {
		return;
	}
	Node *src = terrain_source.is_empty() ? nullptr : get_node_or_null(terrain_source);
	if (src == nullptr) {
		// The first terrain in the scene, by class name (weather does not link the terrain modules).
		static const char *classes[] = { "TerrainDeformer3D", "Landscape3D", "TerrainGenerator3D", "Terrain3D" };
		Node *root = get_tree()->get_current_scene();
		if (root == nullptr) {
			root = get_tree()->get_root();
		}
		for (const char *cls : classes) {
			LocalVector<Node *> stack;
			stack.push_back(root);
			while (!stack.is_empty() && src == nullptr) {
				Node *n = stack[stack.size() - 1];
				stack.resize(stack.size() - 1);
				if (n->is_class(cls)) {
					src = n;
					break;
				}
				for (int i = n->get_child_count() - 1; i >= 0; i--) {
					stack.push_back(n->get_child(i));
				}
			}
			if (src) {
				break;
			}
		}
	}
	if (src == nullptr) {
		return;
	}
	if (src->has_method("get_height")) {
		terrain_height_object = src->get_instance_id();
	} else if (src->has_method("get_data")) {
		terrain_height_object = src->get_instance_id();
		terrain_height_by_data = true;
	}
	// A terrain that knows its sea keeps the wind off the seabed.
	bool ok = false;
	const Variant sea = src->get("sea_level", &ok);
	if (ok && (sea.get_type() == Variant::FLOAT || sea.get_type() == Variant::INT) && terrain_wind.floor < -1.0e8f) {
		terrain_wind.floor = float(sea);
	}
}

float WeatherMap3D::_terrain_height(Vector2 p_xz) const {
	const Vector3 p(p_xz.x, ground_height, p_xz.y);
	Object *src = ObjectDB::get_instance(terrain_height_object);
	if (src) {
		Variant v;
		if (terrain_height_by_data) {
			Object *data = src->call("get_data");
			if (data && data->has_method("get_height")) {
				v = data->call("get_height", p);
			}
		} else {
			v = src->call("get_height", p);
		}
		if (v.get_type() == Variant::FLOAT || v.get_type() == Variant::INT) {
			const float h = float(v);
			if (Math::is_finite(h)) {
				return h;
			}
		}
	}
	if (!Thread::is_main_thread() || !is_inside_tree() || get_world_3d().is_null()) {
		return Math::NaN; // a worker can't raycast the scene: unknown, as without a terrain
	}
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	if (space == nullptr) {
		return Math::NaN;
	}
	PhysicsDirectSpaceState3D::RayParameters rp;
	rp.from = Vector3(p.x, ground_height + 10000.0f, p.z);
	rp.to = Vector3(p.x, ground_height - 10000.0f, p.z);
	rp.collision_mask = terrain_collision_mask;
	PhysicsDirectSpaceState3D::RayResult rr;
	if (space->intersect_ray(rp, rr)) {
		return rr.position.y;
	}
	return Math::NaN;
}

void WeatherMap3D::_update_terrain_wind() {
	if (!terrain_wind_enabled) {
		return;
	}
	const Vector3 c = _follow_position();
	const Vector2 center(c.x, c.z);
	if (terrain_wind.needs_heights(center)) {
		_find_terrain_source();
		terrain_wind.begin_heights(center);
	}
	if (terrain_wind.is_sampling()) {
		// About 8k heights a tick, so a 256 square comes in over 8 ticks.
		const int n = terrain_wind.resolution;
		const int rows = MAX(1, 8192 / n);
		float *h = terrain_wind.pending.ptrw();
		const int end = MIN(n, terrain_wind.pending_row + rows);
		for (int z = terrain_wind.pending_row; z < end; z++) {
			for (int x = 0; x < n; x++) {
				h[z * n + x] = _terrain_height(terrain_wind.pending_cell_center(x, z));
			}
		}
		terrain_wind.pending_row = end;
		if (end >= n) {
			terrain_wind.finish_heights();
			// The obstacles stand on this terrain: seat them again.
			if (shelter_box_count > 0) {
				shelter.dirty = true;
			}
		}
	}
	if (terrain_wind.needs_derive(cur_wind_direction)) {
		terrain_wind.derive(cur_wind_direction);
		_publish_globals();
	}
}

// A crater or trench made at run time: the heights under it are read again, the rest kept. The terrain wind derives
// its curvature and lee (Sx) again from them (as it does when the wind turns), the cells' terrain heights (snow line,
// cold pools, slope winds) are read at the next orography step.
void WeatherMap3D::_on_ground_edited(const Rect2 &p_area) {
	if (!is_inside_tree() || !p_area.has_area()) {
		return;
	}
	bool found = false;
	auto read = [&](Vector2i p_origin, float p_cs, int p_n, Vector<float> &r_heights, int p_rows) -> int {
		if (r_heights.size() != p_n * p_n) {
			return 0;
		}
		const int x0 = MAX(int(Math::ceil(p_area.position.x / p_cs - 0.5f)) - p_origin.x, 0);
		const int x1 = MIN(int(Math::floor(p_area.get_end().x / p_cs - 0.5f)) - p_origin.x, p_n - 1);
		const int z0 = MAX(int(Math::ceil(p_area.position.y / p_cs - 0.5f)) - p_origin.y, 0);
		const int z1 = MIN(int(Math::floor(p_area.get_end().y / p_cs - 0.5f)) - p_origin.y, MIN(p_n, p_rows) - 1);
		if (x0 > x1 || z0 > z1) {
			return 0;
		}
		if (!found) {
			_find_terrain_source();
			found = true;
		}
		float *h = r_heights.ptrw();
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				h[z * p_n + x] = _terrain_height(Vector2((p_origin.x + x + 0.5f) * p_cs, (p_origin.y + z + 0.5f) * p_cs));
			}
		}
		return (x1 - x0 + 1) * (z1 - z0 + 1);
	};
	int reads = 0;
	if (terrain_wind_enabled) {
		const int n = terrain_wind.resolution;
		const float cs = terrain_wind.cell_size();
		if (terrain_wind.heights_valid) {
			const int k = read(terrain_wind.origin, cs, n, terrain_wind.heights, n);
			if (k > 0) {
				terrain_wind.derived = false; // derived again on the next tick
				terrain_wind.serial++;
				if (shelter_box_count > 0) {
					shelter.dirty = true; // the obstacles stand on this terrain
				}
			}
			reads += k;
		}
		if (terrain_wind.is_sampling()) {
			reads += read(terrain_wind.pending_origin, cs, n, terrain_wind.pending, terrain_wind.pending_row); // rows already read
		}
	}
	if (origin_valid && cell_height.size() == resolution * resolution && oro_origin == origin_cell) {
		const int k = read(origin_cell, _cell_size(), resolution, cell_height, resolution);
		if (k > 0) {
			_update_pool_depths();
		}
		reads += k;
	}
	ground_edit_reads += reads;
}

void WeatherMap3D::rebake_terrain_wind() {
	if (!terrain_wind_enabled || !is_inside_tree()) {
		return;
	}
	const Vector3 c = _follow_position();
	_find_terrain_source();
	terrain_wind.begin_heights(Vector2(c.x, c.z));
	const int n = terrain_wind.resolution;
	float *h = terrain_wind.pending.ptrw();
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			h[z * n + x] = _terrain_height(terrain_wind.pending_cell_center(x, z));
		}
	}
	terrain_wind.finish_heights();
	terrain_wind.derive(cur_wind_direction);
	_publish_globals();
}

void WeatherMap3D::set_terrain_wind_enabled(bool p_enabled) {
	terrain_wind_enabled = p_enabled;
	terrain_wind.dirty = true;
	if (globals_added) {
		_publish_globals();
	}
}

void WeatherMap3D::set_terrain_source(const NodePath &p_path) {
	terrain_source = p_path;
	terrain_wind.dirty = true;
	oro_origin = Vector2i(INT32_MAX, INT32_MAX); // the snow line's heights are read again
}

void WeatherMap3D::set_terrain_collision_mask(uint32_t p_mask) {
	terrain_collision_mask = p_mask;
	terrain_wind.dirty = true;
	oro_origin = Vector2i(INT32_MAX, INT32_MAX);
}

void WeatherMap3D::set_terrain_wind_extent(float p_extent) {
	terrain_wind.extent = MAX(p_extent, 64.0f);
	terrain_wind.dirty = true;
	terrain_wind.valid = false;
	terrain_wind.heights_valid = false;
}

void WeatherMap3D::set_terrain_wind_resolution(int p_resolution) {
	terrain_wind.resolution = CLAMP(p_resolution, 16, 1024);
	terrain_wind.dirty = true;
	terrain_wind.valid = false;
	terrain_wind.heights_valid = false;
}

void WeatherMap3D::set_terrain_curvature_length(float p_length) {
	terrain_wind.curvature_length = MAX(p_length, 1.0f);
	terrain_wind.derived = false;
}

void WeatherMap3D::set_terrain_slope_weight(float p_weight) {
	terrain_wind.slope_weight = MAX(p_weight, 0.0f);
	terrain_wind.derived = false;
}

void WeatherMap3D::set_terrain_curvature_weight(float p_weight) {
	terrain_wind.curvature_weight = MAX(p_weight, 0.0f);
	terrain_wind.derived = false;
}

void WeatherMap3D::set_terrain_lee_reach(float p_reach) {
	terrain_wind.lee_reach = MAX(p_reach, 0.0f);
	terrain_wind.derived = false;
}

void WeatherMap3D::set_terrain_lee_strength(float p_strength) {
	terrain_wind.lee_strength = CLAMP(p_strength, 0.0f, 1.0f);
	terrain_wind.derived = false;
}

void WeatherMap3D::set_terrain_floor(float p_floor) {
	terrain_wind.floor = p_floor;
	terrain_wind.derived = false;
}

float WeatherMap3D::get_terrain_speed_factor_at(Vector3 p_position) const {
	if (!terrain_wind_enabled) {
		return 1.0f;
	}
	float t[4];
	terrain_wind.sample(Vector2(p_position.x, p_position.z), t);
	return t[0];
}

float WeatherMap3D::get_terrain_divert_at(Vector3 p_position) const {
	if (!terrain_wind_enabled) {
		return 0.0f;
	}
	float t[4];
	terrain_wind.sample(Vector2(p_position.x, p_position.z), t);
	return t[1];
}

float WeatherMap3D::get_terrain_ground_at(Vector3 p_position) const {
	float t[4];
	terrain_wind.sample(Vector2(p_position.x, p_position.z), t);
	return t[3];
}

float WeatherMap3D::get_terrain_lee_at(Vector3 p_position) const {
	return terrain_wind.sample_lee(Vector2(p_position.x, p_position.z));
}

// Whether the obstacles of the next bake are there: a rock field (RockField3D.request_obstacles) places the stones of a
// new square on workers, and the old map serves until it is done.
bool WeatherMap3D::_shelter_ready() const {
	if (!shelter.valid || !shelter_enabled || !is_inside_tree()) {
		return true;
	}
	const Vector3 c = _follow_position();
	const Rect2 square(Vector2(c.x, c.z) - Vector2(shelter.extent, shelter.extent) * 0.5f, Vector2(shelter.extent, shelter.extent));
	bool ready = true;
	const Vector<Node *> nodes = get_tree()->get_nodes_in_group(SNAME("weather_shelter"));
	for (Node *node : nodes) {
		if (node->has_method(SNAME("request_obstacles"))) {
			ready = bool(node->call(SNAME("request_obstacles"), square)) && ready;
		}
	}
	return ready;
}

void WeatherMap3D::_bake_shelter() {
	shelter.ground_height = ground_height;
	LocalVector<AABB> extra;
	const Vector3 c = _follow_position();
	shelter_movers.clear();
	shelter_mover_timer = 0.0f;
	if (shelter_enabled && is_inside_tree()) {
		// Each box stands on the terrain under its middle: lowered so its height counts from ground_height, as
		// the bake measures it.
		auto lowered = [&](AABB p_box) {
			const float g = get_terrain_ground_at(p_box.get_center());
			if (Math::is_finite(g)) {
				p_box.position.y += ground_height - g;
			}
			return p_box;
		};
		const Rect2 square(Vector2(c.x, c.z) - Vector2(shelter.extent, shelter.extent) * 0.5f, Vector2(shelter.extent, shelter.extent));
		static const StringName s_obstacles = "get_wind_obstacles";
		const Vector<Node *> nodes = get_tree()->get_nodes_in_group(SNAME("weather_shelter"));
		for (Node *node : nodes) {
			// A node with many obstacles (a rock field, a vehicle) lists them as boxes; any other visual node
			// is one box.
			if (node->has_method(s_obstacles)) {
				const Array boxes = node->call(s_obstacles, square);
				AABB all;
				for (int k = 0; k < boxes.size(); k++) {
					if (boxes[k].get_type() == Variant::AABB) {
						const AABB b = boxes[k];
						extra.push_back(lowered(b));
						all = k == 0 ? b : all.merge(b);
					}
				}
				// A few boxes: a vehicle or a prop that can move, checked every few seconds.
				if (boxes.size() <= 8) {
					shelter_movers.push_back(Pair<ObjectID, AABB>(node->get_instance_id(), all));
				}
				continue;
			}
			VisualInstance3D *vi = Object::cast_to<VisualInstance3D>(node);
			if (vi != nullptr && vi->is_visible_in_tree()) {
				extra.push_back(lowered(vi->get_global_transform().xform(vi->get_aabb())));
			}
		}
		for (const WeatherShelter::Obstacle &o : shelter.obstacles) {
			extra.push_back(lowered(o.box));
		}
	}
	shelter_box_count = int(extra.size());
	if (shelter_enabled) {
		shelter.bake(Vector2(c.x, c.z), cur_wind_direction, extra, false);
	} else {
		// No shelter: an empty square, so shaders still find the texture.
		Vector<WeatherShelter::Canopy> keep_c = shelter.canopies;
		Vector<WeatherShelter::Obstacle> keep_o = shelter.obstacles;
		Ref<Image> keep_i = shelter.canopy_image;
		shelter.canopies.clear();
		shelter.obstacles.clear();
		shelter.canopy_image.unref();
		shelter.bake(Vector2(c.x, c.z), cur_wind_direction, LocalVector<AABB>());
		shelter.canopies = keep_c;
		shelter.obstacles = keep_o;
		shelter.canopy_image = keep_i;
	}
	_publish_globals();
}

// ---------------------------------------------------------------------------------------------------------
// Cells

void WeatherMap3D::_allocate() {
	const int n = resolution;
	cell_wind.resize(n * n * 2);
	cell_cover.resize(n * n);
	cell_type.resize(n * n);
	cell_rain.resize(n * n);
	cell_film.resize(n * n);
	cell_puddle.resize(n * n);
	cell_frost.resize(n * n);
	cell_cooling.resize(n * n);
	cell_inflow.resize(n * n);
	cell_inflow.fill(-1.0f);
	cell_wind.fill(0.0f);
	cell_cover.fill(0.0f);
	cell_type.fill(0.0f);
	cell_rain.fill(0.0f);
	cell_film.fill(0.0f);
	cell_puddle.fill(0.0f);
	cell_frost.fill(0.0f);
	cell_cooling.fill(0.0f);
	cell_smoke.resize(n * n);
	cell_smoke.fill(0.0f);
	wind_image = Image::create_empty(n, n, false, Image::FORMAT_RGBAH);
	state_image = Image::create_empty(n, n, false, Image::FORMAT_RGBAH);
	frost_image = Image::create_empty(n, n, false, Image::FORMAT_RGBAH);
	frost_texture.unref();
	gust_image = Image::create_empty(GUST_COUNT, 1, false, Image::FORMAT_RGBAF);
	wind_texture.unref();
	state_texture.unref();
	gust_texture.unref();
	globals_added = false;
	origin_valid = false;
	_rain_allocate();
}

float WeatherMap3D::_cloud_noise(Vector2 p_xz) const {
	return WeatherClouds::cover_noise(_cloud_stretched(p_xz), cloud_drift, cloud_scale, _cloud_evolve());
}

// Wind-drawn cloud: in a strong wind the boundary layer's cloud streams out along it, its elements and patches
// longer along the wind than across (cloud streets and wind-row stratocumulus: LeMone 1973, Etling and Brown 1993,
// the rolls' clouds 2 to 4 times longer than wide in winds of 10 m/s and more; the stratocumulus cells' sc_roll
// is the same; sheared trade cumulus 2 to 3 times longer along the shear in moderate wind, under 2 without shear:
// Denby et al. 2022, QJRMS 148, Sect. 4.1). From none at 3 m/s to 2.5 times at 10 m/s, scaled by cloud_wind_stretch
// and held to the measured 3.
float WeatherMap3D::_cloud_stretch() const {
	return MIN(1.0f + 1.5f * cloud_wind_stretch * Math::smoothstep(3.0f, 10.0f, cur_wind_speed), 3.0f);
}

Vector2 WeatherMap3D::_cloud_stretched(Vector2 p_xz) const {
	const Vector2 d = cur_wind_direction.length_squared() > 1e-8f ? cur_wind_direction.normalized() : Vector2(1, 0);
	return WeatherClouds::wind_stretch(p_xz, cloud_drift, d, _cloud_stretch());
}

float WeatherMap3D::_cloud_evolve() const {
	return cloud_evolution && cloud_lifetime > 0.0f ? float(cloud_time / double(cloud_lifetime)) : -1.0f;
}

float WeatherMap3D::_storm_weight(const Storm &p_storm) const {
	if (p_storm.fire || p_storm.ridge) {
		return p_storm.fade; // eased by _update_fire_clouds, _update_ridge_clouds
	}
	if (p_storm.lifetime <= 0.0f) {
		return Math::smoothstep(0.0f, 600.0f, p_storm.age);
	}
	const float l = p_storm.lifetime;
	return Math::smoothstep(0.0f, 0.15f * l, p_storm.age) * (1.0f - Math::smoothstep(0.75f * l, l, p_storm.age));
}

void WeatherMap3D::_ease_base(double p_dt) {
	if (!eased_once) {
		_snap();
		return;
	}
	if (transition_time <= 0.0f) {
		_set_base_to_settings();
		return;
	}
	const float a = 1.0f - Math::exp(-float(p_dt) / transition_time);
	cur_wind_speed = Math::lerp(cur_wind_speed, wind_speed, a);
	const Vector2 target = wind_direction.length_squared() > 1e-8f ? wind_direction.normalized() : Vector2(1, 0);
	const float ang = cur_wind_direction.angle_to(target);
	cur_wind_direction = cur_wind_direction.rotated(ang * a).normalized();
	cur_cloud_cover = Math::lerp(cur_cloud_cover, cloud_cover, a);
	cur_cloud_type = Math::lerp(cur_cloud_type, _target_cloud_type(), a);
	// The high sheet leads: it eases four times faster than the rain it heralds, so a change toward rain
	// thickens the cirrus well before the rain arrives (cirrus runs 12 to 24 h ahead of a warm front's rain).
	cur_high_cloud_cover = Math::lerp(cur_high_cloud_cover, _target_high_cloud_cover(), 1.0f - Math::exp(-float(p_dt) / (0.25f * transition_time)));
	// The mid sheet follows: twice as fast as the rain (altostratus thickens a few hours ahead of a warm front's
	// rain, after the cirrus). It follows the rain state; precipitation stays the main layer's.
	cur_mid_cloud_cover = Math::lerp(cur_mid_cloud_cover, _target_mid_cloud_cover(), 1.0f - Math::exp(-float(p_dt) / (0.5f * transition_time)));
	cur_rain_rate = Math::lerp(cur_rain_rate, rain_rate, a);
	cur_temperature = Math::lerp(cur_temperature, _target_temperature(), a);
	cur_humidity = Math::lerp(cur_humidity, humidity, a);
	_update_air();
}

// Every stored property, hashed: a change made in the inspector (or by a tool script) shows as a new stamp.
uint32_t WeatherMap3D::_editor_settings_stamp() const {
	List<PropertyInfo> props;
	get_property_list(&props);
	uint32_t h = hash_murmur3_one_32(0);
	for (const PropertyInfo &pi : props) {
		if (!(pi.usage & PROPERTY_USAGE_STORAGE)) {
			continue;
		}
		h = hash_murmur3_one_32(get(pi.name).hash(), h);
	}
	return hash_fmix32(h);
}

// The editor preview: the weather snapped to its settings and its cells laid out round the editor's camera, so the
// contract reads (cloud cover, wind, rain) answer in the editor as in the game. No time passes: nothing eases.
void WeatherMap3D::_editor_refresh() {
	editor_stamp = _editor_settings_stamp();
	if (!is_inside_tree()) {
		return;
	}
	if (cell_film.size() != resolution * resolution) {
		_allocate();
	}
	_snap();
	_follow(_follow_position());
	_ease_base(0.0);
	_update_cells(0.0);
	_upload();
}

void WeatherMap3D::set_editor_preview(bool p_enable) {
	editor_preview = p_enable;
	_editor_preview_changed();
}

void WeatherMap3D::_editor_preview_changed() {
	if (!is_inside_tree() || !Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	set_process_internal(editor_preview);
	if (editor_preview) {
		_editor_refresh();
	}
}

void WeatherMap3D::snap_to_settings() {
	_snap();
	if (Engine::get_singleton()->is_editor_hint()) {
		if (editor_preview) {
			_editor_refresh();
		}
		return;
	}
	// Refresh the cells now, so what reads them (the sea's wind) sees the snapped state at once
	// rather than at the next update, by when the base may have eased on toward newer settings.
	if (is_inside_tree()) {
		if (cell_film.size() != resolution * resolution) {
			_allocate();
		}
		_follow(_follow_position());
		_update_cells(0.0);
		_upload();
	}
}

void WeatherMap3D::_snap() {
	// Later updates ease from here instead of snapping again to whatever the settings are by then.
	eased_once = true;
	snap_serial++;
	snap_cells_serial = cells_serial;
	_set_base_to_settings();
}

void WeatherMap3D::_set_base_to_settings() {
	cur_wind_speed = wind_speed;
	cur_wind_direction = wind_direction.length_squared() > 1e-8f ? wind_direction.normalized() : Vector2(1, 0);
	cur_cloud_cover = cloud_cover;
	cur_high_cloud_cover = _target_high_cloud_cover();
	cur_mid_cloud_cover = _target_mid_cloud_cover();
	cur_rain_rate = rain_rate;
	cur_temperature = _target_temperature();
	cur_humidity = humidity;
	_update_air();
	cur_cloud_type = _target_cloud_type(); // after the air: it reads the day's heating
}

// The air through the year and the day (docs/ideas/world-links.md, link 1).
// The day's mean: with a climate, its mean for the date at the ground height (WeatherSeason) plus the anomaly the
// game sets; else the temperature setting.
float WeatherMap3D::_target_temperature() const {
	if (air_follows_climate && climate.is_valid()) {
		return WeatherSeason::day_temperature(_season_climate(), ground_height, float(get_day_of_year())) + season_anomaly;
	}
	return temperature;
}

float WeatherMap3D::get_water_temperature() const {
	if (water_temperature_set > -99.0f) {
		return water_temperature_set;
	}
	if (climate.is_valid()) {
		const float day = Math::fposmod(float(get_day_of_year()) - 30.0f, 365.0f);
		return MAX(WeatherSeason::day_temperature(_season_climate(), ground_height, day), 0.0f);
	}
	return MAX(cur_temperature, 0.0f);
}

// Parton and Logan (1981), "A model for diurnal variation in soil and air temperature": from the minimum c hours
// after sunrise a sine to the peak, T = Tmin + (Tmax - Tmin) sin(pi m / (Y + 2a)), then from sunset an
// exponential fall, here scaled to land on the minimum again (their form leaves a step at dawn). Their fit
// for air at 1.5 m: a = 1.86 h, b = 2.2, c = -0.17 h. Polar day and night: a sine peaking at 14 h.
float WeatherMap3D::diurnal_shape(float p_solar_hour, float p_day_length) {
	const float a = 1.86f, b = 2.2f, c = -0.17f;
	const float y = p_day_length;
	if (y >= 23.5f || y <= 0.5f) {
		return 0.5f + 0.5f * Math::cos(float(Math::TAU) * (p_solar_hour - 14.0f) / 24.0f);
	}
	const float rise = 12.0f - 0.5f * y;
	const float lit = y - c; // hours from the minimum to sunset
	const float m = Math::fposmod(p_solar_hour - (rise + c), 24.0f);
	const float at_set = Math::sin(float(Math::PI) * lit / (y + 2.0f * a));
	if (m <= lit) {
		return Math::sin(float(Math::PI) * m / (y + 2.0f * a));
	}
	const float night = 24.0f - lit;
	const float e = Math::exp(-b);
	return at_set * (Math::exp(-b * (m - lit) / night) - e) / (1.0f - e);
}

void WeatherMap3D::_update_air() {
	cur_air_temperature = cur_temperature;
	cur_day_max_temperature = cur_temperature;
	cur_air_humidity = cur_humidity;
	cur_heating = 1.0f;
	cur_sun_sine = 0.0f;
	sun_known = false;
	const Node *clock = _sky_clock_node();
	// The sun: the weather's light (as the cloud shadows use), else the clock's.
	const DirectionalLight3D *sun = (is_inside_tree() && !sun_light.is_empty()) ? Object::cast_to<DirectionalLight3D>(get_node_or_null(sun_light)) : nullptr;
	if (sun && sun->is_visible_in_tree()) {
		cur_sun_sine = MAX(float(sun->get_global_basis().get_column(2).normalized().y), 0.0f);
		sun_known = true;
	} else if (clock) {
		cur_sun_sine = MAX(Math::sin(Math::deg_to_rad(float(const_cast<Node *>(clock)->call(SNAME("get_sun_altitude"))))), 0.0f);
		sun_known = true;
	}
	if (!air_daily_cycle || clock == nullptr) {
		return;
	}
	// Local solar time from the clock (the equation of time, under 17 minutes, left out).
	const float hour = float(clock->get(SNAME("time_of_day"))) - float(clock->get(SNAME("utc_offset"))) + float(clock->get(SNAME("longitude"))) / 15.0f;
	const float y = WeatherSeason::photoperiod(float(clock->get(SNAME("latitude"))), get_day_of_year());
	if (Math::abs(y - diurnal_cache_day_length) > 0.01f) {
		// The cycle's own daily mean, so that the mean stays the day's.
		float sum = 0.0f;
		for (int i = 0; i < 96; i++) {
			sum += diurnal_shape((i + 0.5f) * 0.25f, y);
		}
		diurnal_cache_mean = sum / 96.0f;
		diurnal_cache_day_length = y;
	}
	// Clouds narrow the range: overcast days have about half the clear-sky range, wet ones less again (Dai,
	// Trenberth and Karl 1999).
	// Smoke overhead shades the day the same way (Robock 1988: several kelvin off the afternoon under thick smoke);
	// what it scatters forward still reaches the ground, so about a third of its optical depth counts.
	const float smoke_tau = smoke_haze ? get_smoke_optical_depth_at(_follow_position()) : 0.0f;
	const float range = daily_temperature_range * (1.0f - 0.5f * CLAMP(cur_cloud_cover, 0.0f, 1.0f)) * (1.0f - 0.3f * Math::smoothstep(0.0f, 2.0f, cur_rain_rate)) * Math::exp(-0.35f * smoke_tau);
	const float shape = diurnal_shape(Math::fposmod(hour, 24.0f), y);
	cur_air_temperature = cur_temperature + range * (shape - diurnal_cache_mean);
	cur_day_max_temperature = cur_temperature + range * (1.0f - diurnal_cache_mean);
	// Convective heating follows the day's warming (the surface heat flux leads the air's peak by a couple of
	// hours, which the cumulus' own lag covers), less under cloud that keeps the sun off the ground.
	cur_heating = CLAMP(shape * (1.0f - 0.7f * CLAMP(cur_cloud_cover, 0.0f, 1.0f)), 0.0f, 1.0f);
	// The vapour stays through the day (the dew point holds; Monteith and Unsworth): the humidity rises as the
	// air cools at night and falls in the afternoon.
	cur_air_humidity = CLAMP(cur_humidity * saturation_vapour_pressure(cur_temperature) / saturation_vapour_pressure(cur_air_temperature), 0.0f, 1.0f);
}

// Net radiation on a wet surface (W/m2), FAO-56 (Allen et al. 1998): the shortwave the surface keeps (albedo
// 0.1 when wet) under the cloud shadow (a shadowed spot keeps the diffuse quarter) or, without a shadow bake,
// the cover (Kasten and Czeplak 1980), and under the canopy's closure; less the net longwave loss (eq. 39,
// the cloud factor from the same sky), which a canopy overhead mostly returns.
float WeatherMap3D::_net_radiation(const CellPass &p_pass, Vector3 p_position, float p_cover, float p_albedo) const {
	const float cover = CLAMP(p_cover, 0.0f, 1.0f);
	const float clear_share = 1.0f - 0.75f * Math::pow(cover, 3.4f);
	float rs = 0.0f;
	if (p_pass.shortwave_clear > 0.0f) {
		const float through = p_pass.use_shadow
				? 0.25f + 0.75f * _sample_shadow(shadow_values, shadow_res, shadow_size, shadow_axis_u, shadow_axis_v, p_pass.shadow_corner, p_position)
				: clear_share;
		rs = p_pass.shortwave_clear * through;
	}
	float canopy = 0.0f;
	if (shelter_enabled) {
		float cell[4];
		shelter.sample(Vector2(p_position.x, p_position.z), cell);
		if (cell[0] > 0.0f) {
			canopy = CLAMP(1.0f - Math::exp(-0.5f * MAX(cell[1], 0.0f)), 0.0f, 1.0f);
		}
	}
	const float tk = p_pass.air_temperature + 273.16f;
	const float ea = saturation_vapour_pressure(p_pass.air_temperature) * 0.1f * CLAMP(p_pass.air_humidity, 0.0f, 1.0f); // kPa
	const float lw = 5.670e-8f * tk * tk * tk * tk * (0.34f - 0.14f * Math::sqrt(ea)) * (1.35f * clear_share - 0.35f);
	return ((1.0f - CLAMP(p_albedo, 0.0f, 1.0f)) * rs - lw) * (1.0f - canopy);
}

float WeatherMap3D::get_air_temperature_at(Vector3 p_position) const {
	const float foehn = foehn_winds ? _foehn_at(Vector2(p_position.x, p_position.z)).x : 0.0f;
	return cur_air_temperature - 0.0065f * (p_position.y - ground_height) - _cold_pool_at(p_position) + foehn;
}

float WeatherMap3D::get_air_humidity_at(Vector3 p_position) const {
	float ta;
	float ha;
	_air_at(p_position, get_air_dew_point(), ta, ha);
	return ha;
}

// get_air_temperature_at() and get_air_humidity_at() together, the foehn and the cold pool read once for both.
void WeatherMap3D::_air_at(const Vector3 &p_position, float p_dew_point, float &r_temperature, float &r_humidity) const {
	const float dz = p_position.y - ground_height;
	const Vector3 fo = foehn_winds ? _foehn_at(Vector2(p_position.x, p_position.z)) : Vector3();
	const float pool = _cold_pool_at(p_position);
	const float foehn = fo.x;
	r_temperature = cur_air_temperature - 0.0065f * (p_position.y - ground_height) - pool + foehn;
	if (Math::abs(dz) < 0.5f && pool <= 0.0f && fo.x == 0.0f && fo.y == 0.0f) {
		r_humidity = cur_air_humidity;
		return;
	}
	const float td = p_dew_point - 0.0018f * dz + fo.y;
	r_humidity = CLAMP(saturation_vapour_pressure(td) / saturation_vapour_pressure(r_temperature), 0.0f, 1.0f);
}

float WeatherMap3D::get_air_dew_point() const {
	// Magnus inverted (Alduchov and Eskridge 1996).
	const float g = Math::log(MAX(cur_air_humidity, 0.01f)) + 17.62f * cur_air_temperature / (243.12f + cur_air_temperature);
	return 243.12f * g / (17.62f - g);
}

// Penman-Monteith (FAO-56 eq. 3) over a wet surface (no surface resistance) of roughness p_roughness, the
// ground heat flux by FAO-56's hourly rule (eqs 45-46: 0.1 Rn by day, 0.5 Rn at night). Signed: below zero the
// surface takes vapour (dew); WorldWeather.penman_monteith carries the formula. Replaces Penman's 1948 open-water
// combination and its empirical wind function, which ran about 50% faster than this with no sun.
float WeatherMap3D::penman_evaporation(float p_net_radiation, float p_wind_2m, float p_celsius, float p_humidity, float p_roughness) {
	const float g = p_net_radiation > 0.0f ? 0.1f * p_net_radiation : 0.5f * p_net_radiation;
	return WorldWeather::penman_monteith(p_net_radiation, g, p_wind_2m, p_celsius, p_humidity, p_roughness, 0.0f);
}

float WeatherMap3D::get_net_radiation_at(Vector3 p_position, float p_albedo) const {
	CellPass c;
	c.sun = cur_sun_sine > 0.0f;
	c.shortwave_clear = c.sun ? 0.75f * 1361.0f * cur_sun_sine : 0.0f;
	c.use_shadow = c.sun && shadow_res >= 2 && shadow_values.size() == shadow_res * shadow_res;
	if (c.use_shadow) {
		c.shadow_corner = _shadow_corner_now();
	}
	c.air_temperature = get_air_temperature_at(p_position);
	c.air_humidity = get_air_humidity_at(p_position);
	return _net_radiation(c, p_position, get_cloud_cover_at(p_position), p_albedo);
}

// The contact square is a near-field picture (prints, drips, splashes seen up close): it stays round the camera even
// when the weather window follows a world anchor or a vehicle far from it.
// The contact square's centre: the ground the camera looks at, not the camera itself. A camera above the ground looks
// at ground ahead of it (a fixed isometric view tens of metres off), so a square centred on the camera spent most of its
// texels behind or under it and missed the prints in view. As view-fitted shadow cascades and terrain clipmaps do, the
// square shifts along the view to where the view ray meets the ground, by at most 35 % of its side, keeping the
// camera's own ground inside it.
Vector3 WeatherMap3D::_contact_center() const {
	if (Thread::is_main_thread() && is_inside_tree() && get_viewport()) {
		const Camera3D *cam = get_viewport()->get_camera_3d();
		if (cam && cam->get_global_transform().is_finite()) { // a NaN camera: the follow position's last finite one
			const Vector3 c = cam->get_global_position();
			const Vector3 f = -cam->get_global_basis().get_column(2).normalized();
			const Vector2 fxz(f.x, f.z);
			if (fxz.length() < 1e-3f) {
				return c; // straight down
			}
			const float g0 = get_terrain_ground_at(c);
			const float g = Math::is_finite(g0) ? g0 : ground_height;
			const float reach = 0.35f * contact_wetness_size;
			// Along the ground to where the view ray reaches it (looking up or level: the full reach).
			const float along = f.y < -1e-3f ? MIN((c.y - g) / -f.y * fxz.length(), reach) : reach;
			const Vector2 d = fxz.normalized() * MAX(along, 0.0f);
			return Vector3(c.x + d.x, c.y, c.z + d.y);
		}
	}
	return _follow_position();
}

// The map's own position and its SkyClock as the main thread last found them: contracts are read from worker threads
// (snow, vegetation and rocks laying out cells), which must not touch the scene tree.
Vector3 WeatherMap3D::_self_position() const {
	if (!Thread::is_main_thread()) {
		follow_lock.lock();
		const Vector3 c = self_cache;
		follow_lock.unlock();
		return c;
	}
	const Vector3 c = is_inside_tree() ? get_global_position() : Vector3();
	follow_lock.lock();
	self_cache = c;
	follow_lock.unlock();
	return c;
}

const Node *WeatherMap3D::_sky_clock_node() const {
	if (!Thread::is_main_thread()) {
		return Object::cast_to<Node>(ObjectDB::get_instance(sky_clock_id));
	}
	const Node *clock = (is_inside_tree() && has_node(sky_clock)) ? get_node(sky_clock) : nullptr;
	sky_clock_id = clock ? clock->get_instance_id() : ObjectID();
	return clock;
}

Vector3 WeatherMap3D::_follow_position() const {
	if (!Thread::is_main_thread()) {
		// A worker (a contract read while cells are laid out): the scene tree is the main thread's.
		follow_lock.lock();
		const Vector3 c = follow_cache;
		follow_lock.unlock();
		return c;
	}
	Vector3 c = _self_position();
	bool found = false;
	if (!follow_target.is_empty()) {
		const Node3D *n = Object::cast_to<Node3D>(get_node_or_null(follow_target));
		if (n && n->is_inside_tree()) {
			c = n->get_global_position();
			found = true;
		}
	}
	if (!found && is_inside_tree() && get_viewport()) {
		const Camera3D *cam = get_viewport()->get_camera_3d();
		if (cam) {
			c = cam->get_global_position();
		}
	}
	if (!c.is_finite()) {
		// A NaN or inf target or camera: the grids would take it as cell indices (a crash). Stay where the map last was.
		if (!follow_non_finite_reported) {
			follow_non_finite_reported = true;
			ERR_PRINT("WeatherMap3D: its follow target or camera has a non-finite position (NaN or inf); the map stays where it was.");
		}
		follow_lock.lock();
		c = follow_cache;
		follow_lock.unlock();
		return c;
	}
	follow_non_finite_reported = false;
	follow_lock.lock();
	follow_cache = c;
	follow_lock.unlock();
	return c;
}

void WeatherMap3D::_shift(Vector2i p_new_origin) {
	const int n = resolution;
	const Vector2i d = p_new_origin - origin_cell;
	// The film and puddles are history; everything else is rebuilt from the weather each update.
	double film_sum = 0.0;
	double puddle_sum = 0.0;
	double frost_sum = 0.0;
	for (int i = 0; i < n * n; i++) {
		film_sum += cell_film[i];
		puddle_sum += cell_puddle[i];
		frost_sum += cell_frost[i];
	}
	const float film_mean = float(film_sum / (n * n));
	const float puddle_mean = float(puddle_sum / (n * n));
	const float frost_mean = float(frost_sum / (n * n));
	Vector<float> film = cell_film;
	Vector<float> puddle = cell_puddle;
	Vector<float> frost = cell_frost;
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int sx = x + d.x;
			const int sz = z + d.y;
			const bool inside = sx >= 0 && sz >= 0 && sx < n && sz < n;
			cell_film.write[z * n + x] = inside ? film[sz * n + sx] : film_mean;
			cell_puddle.write[z * n + x] = inside ? puddle[sz * n + sx] : puddle_mean;
			cell_frost.write[z * n + x] = inside ? frost[sz * n + sx] : frost_mean;
		}
	}
	for (Vector<float> *field : { &cell_leaf_frost, &cell_foehn }) {
		if (field->size() != 3 * n * n) {
			continue;
		}
		const Vector<float> lf = *field;
		float *o = field->ptrw();
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const int sx = x + d.x;
				const int sz = z + d.y;
				const bool inside = sx >= 0 && sz >= 0 && sx < n && sz < n;
				for (int k = 0; k < 3; k++) {
					o[3 * (z * n + x) + k] = inside ? lf[3 * (sz * n + sx) + k] : 0.0f;
				}
			}
		}
	}
	_rain_shift(d);
	_smoke_shift(d);
	_dust_shift(d);
	origin_cell = p_new_origin;
}

void WeatherMap3D::_follow(Vector3 p_center) {
	if (!p_center.is_finite()) {
		return; // a NaN centre would shift the grids by an undefined number of cells
	}
	const float cs = _cell_size();
	const Vector2i want(int(Math::floor(p_center.x / cs)) - resolution / 2, int(Math::floor(p_center.z / cs)) - resolution / 2);
	if (!origin_valid) {
		origin_cell = want;
		origin_valid = true;
		return;
	}
	if (want != origin_cell) {
		_shift(want);
	}
}

Rect2 WeatherMap3D::get_map_rect() const {
	const float cs = _cell_size();
	return Rect2(origin_cell.x * cs, origin_cell.y * cs, extent, extent);
}

void WeatherMap3D::_update_cells(double p_weather_dt) {
	CellPass &c = cell_pass;
	_smoke_step(p_weather_dt);
	_dust_step(p_weather_dt);
	c.dt_h = float(p_weather_dt) / 3600.0f;
	const float z0 = MAX(cur_roughness, 1e-5f);
	// Wind at 2 m for Penman, from 10 m on the log law.
	c.to_2m = Math::log(2.0f / z0) / Math::log(10.0f / z0);
	c.base_wind = cur_wind_direction * cur_wind_speed;
	c.cover_gate = MAX(Math::smoothstep(0.3f, 0.7f, cur_cloud_cover), 0.05f);
	c.painted = painted_image.is_valid() && painted_map_rect.size.x > 0.0f && painted_map_rect.size.y > 0.0f;
	c.wind = cell_wind.ptrw();
	c.cover = cell_cover.ptrw();
	c.type = cell_type.ptrw();
	c.rain = cell_rain.ptrw();
	cells_serial++;
	c.film = cell_film.ptrw();
	c.puddle = cell_puddle.ptrw();
	c.frost = cell_frost.ptrw();
	c.cooling = cell_cooling.ptrw();
	// Snow does not wet surfaces as it falls: only the rain share reaches the film.
	c.rain_fraction = rain_fraction(cur_air_temperature, cur_air_humidity);
	c.air_temperature = cur_air_temperature;
	c.air_humidity = cur_air_humidity;
	c.dew_point = get_air_dew_point();
	// The sun on the wet surfaces: FAO-56's clear-sky shortwave, Rso = 0.75 Ra, here on level ground with the
	// sun's elevation (Allen et al. 1998, eq. 37).
	// Without a sun light or a clock nothing says how much sun there is: the drying stays the air's alone.
	c.sun = sun_drying && sun_known;
	c.dew = dew_and_frost && sun_known;
	{
		const WorldFire *f = WorldContracts::fire();
		c.fire = (f->has_provider() || f->get_script_instance()) ? f : nullptr; // a fire, or a test's stub
	}
	c.shortwave_clear = 0.75f * 1361.0f * cur_sun_sine;
	c.use_shadow = sun_drying && cur_sun_sine > 0.0f && shadow_res >= 2 && shadow_values.size() == shadow_res * shadow_res;
	if (c.use_shadow) {
		c.shadow_corner = _shadow_corner_now();
	}
	_gather_water_sources();
	c.inflow = cell_inflow.ptr();
	c.fog_drip = fog_drip && cell_fog_drip.size() == resolution * resolution ? cell_fog_drip.ptr() : nullptr;
	c.spray = sea_spray && cell_spray.size() == resolution * resolution ? cell_spray.ptr() : nullptr;
	_update_orography(p_weather_dt);
	_update_cold_pools(p_weather_dt);
	_update_roughness();
	_update_boundary_layer(p_weather_dt);
	_update_valley_fog(float(MAX(p_weather_dt, 0.0)) / 3600.0f);
	_update_ground_mist(float(MAX(p_weather_dt, 0.0)) / 3600.0f);
	_update_drainage(float(MAX(p_weather_dt, 0.0)) / 3600.0f);
	_update_breeze(float(MAX(p_weather_dt, 0.0)) / 3600.0f);
	_update_ridge_clouds(p_weather_dt);
	_update_foehn(float(MAX(p_weather_dt, 0.0)) / 3600.0f);
	_update_valley_winds(float(MAX(p_weather_dt, 0.0)) / 3600.0f);
	_update_leaf_frost();
	c.pool = cold_pools && cell_pool.size() == resolution * resolution ? cell_pool.ptr() : nullptr;
	c.foehn = foehn_winds && cell_foehn.size() == 3 * resolution * resolution ? cell_foehn.ptr() : nullptr;
	const bool oro_ready = orographic_rain && cell_oro.size() == resolution * resolution;
	c.oro = oro_ready ? cell_oro.ptr() : nullptr;
	c.height = oro_ready && cell_height.size() == resolution * resolution ? cell_height.ptr() : nullptr;
	c.cover_noise = WeatherClouds::cover_noise_frame(cloud_drift, cloud_scale, _cloud_evolve());
	// Rows in parallel: each cell depends only on the weather and its own history.
	WorkerThreadPool::GroupID task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &WeatherMap3D::_update_row, &cell_pass, resolution, -1, true, String("WeatherMap3D cells"));
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(task);
	_rain_update(p_weather_dt);
	_spray_step(p_weather_dt);
}

// Water a paved or roofed face holds in its hollows before the rest runs off (mm), by its slope (m/m): the Wallingford
// Procedure's depression storage, D = 0.071 mm / sqrt(S), S at least 0.002 (InfoWorks ICM; TU Delft Hydrology 8.1).
// The surfaces draw the same (raytracing_rain_inc.glsl rain_surface_puddle()).
float WeatherMap3D::depression_storage(float p_slope) {
	return 0.071f / Math::sqrt(MAX(p_slope, 0.002f));
}

float WeatherMap3D::rain_fraction(float p_celsius, float p_humidity) {
	// Jennings et al. (2018), coefficients from Jennings and Molotch (2019): the snowfall share is
	// 1 / (1 + exp(-10.04 + 1.41 T + 0.09 RH)), RH in percent.
	const float e = -10.04f + 1.41f * p_celsius + 0.09f * CLAMP(p_humidity, 0.0f, 1.0f) * 100.0f;
	return 1.0f - 1.0f / (1.0f + Math::exp(CLAMP(e, -60.0f, 60.0f)));
}

void WeatherMap3D::_gather_water_sources() {
	const int n = resolution;
	if (cell_inflow.size() != n * n) {
		cell_inflow.resize(n * n);
	}
	cell_inflow.fill(-1.0f);
	if (water_sources.is_empty() || !origin_valid) {
		return;
	}
	const float cs = _cell_size();
	float *w = cell_inflow.ptrw();
	for (uint32_t s = 0; s < water_sources.size();) {
		const WaterSource &src = water_sources[s];
		if (ObjectDB::get_instance(src.owner) == nullptr) {
			water_sources.remove_at_unordered(s);
			continue;
		}
		s++;
		const int m = src.resolution;
		if (m < 2 || src.rates.size() != m * m || src.rect.size.x <= 0.0f || src.rect.size.y <= 0.0f) {
			continue;
		}
		const float *r = src.rates.ptr();
		// Only the cells over the source's rectangle (a cell wider each side; the test below stays exact).
		const int x_lo = CLAMP(int(Math::floor(src.rect.position.x / cs)) - origin_cell.x - 1, 0, n);
		const int x_hi = CLAMP(int(Math::ceil((src.rect.position.x + src.rect.size.x) / cs)) - origin_cell.x + 1, 0, n);
		const int z_lo = CLAMP(int(Math::floor(src.rect.position.y / cs)) - origin_cell.y - 1, 0, n);
		const int z_hi = CLAMP(int(Math::ceil((src.rect.position.y + src.rect.size.y) / cs)) - origin_cell.y + 1, 0, n);
		for (int z = z_lo; z < z_hi; z++) {
			for (int x = x_lo; x < x_hi; x++) {
				const Vector2 p((origin_cell.x + x + 0.5f) * cs, (origin_cell.y + z + 0.5f) * cs);
				const Vector2 uv = (p - src.rect.position) / src.rect.size;
				if (uv.x < 0.0f || uv.y < 0.0f || uv.x >= 1.0f || uv.y >= 1.0f) {
					continue;
				}
				const float fx = CLAMP(uv.x * m - 0.5f, 0.0f, float(m - 1));
				const float fz = CLAMP(uv.y * m - 0.5f, 0.0f, float(m - 1));
				const int x0 = MIN(int(fx), m - 2);
				const int z0 = MIN(int(fz), m - 2);
				const float tx = fx - x0;
				const float tz = fz - z0;
				const float a = Math::lerp(r[z0 * m + x0], r[z0 * m + x0 + 1], tx);
				const float b = Math::lerp(r[(z0 + 1) * m + x0], r[(z0 + 1) * m + x0 + 1], tx);
				const int i = z * n + x;
				w[i] = MAX(w[i], 0.0f) + MAX(Math::lerp(a, b, tz), 0.0f);
			}
		}
	}
}

void WeatherMap3D::set_surface_water_source_cells(ObjectID p_owner, const Vector<float> &p_rates, int p_resolution, Rect2 p_rect) {
	for (WaterSource &src : water_sources) {
		if (src.owner == p_owner) {
			src.rates = p_rates;
			src.resolution = p_resolution;
			src.rect = p_rect;
			return;
		}
	}
	WaterSource src;
	src.owner = p_owner;
	src.rates = p_rates;
	src.resolution = p_resolution;
	src.rect = p_rect;
	water_sources.push_back(src);
}

void WeatherMap3D::set_surface_water_source(Object *p_owner, const PackedFloat32Array &p_rates, int p_resolution, Rect2 p_rect) {
	ERR_FAIL_NULL(p_owner);
	ERR_FAIL_COND_MSG(p_rates.size() != p_resolution * p_resolution, "rates must hold resolution * resolution values.");
	set_surface_water_source_cells(p_owner->get_instance_id(), p_rates, p_resolution, p_rect);
}

void WeatherMap3D::clear_surface_water_source(Object *p_owner) {
	ERR_FAIL_NULL(p_owner);
	for (uint32_t s = 0; s < water_sources.size(); s++) {
		if (water_sources[s].owner == p_owner->get_instance_id()) {
			water_sources.remove_at_unordered(s);
			return;
		}
	}
}

void WeatherMap3D::_update_row(uint32_t p_row, CellPass *p_pass) {
	const CellPass &c = *p_pass;
	const int n = resolution;
	const float cs = _cell_size();
	const int pw = c.painted ? painted_image->get_width() : 0;
	const int ph = c.painted ? painted_image->get_height() : 0;
	const int z = int(p_row);
	for (int x = 0; x < n; x++) {
		const int i = z * n + x;
		const Vector2 p((origin_cell.x + x + 0.5f) * cs, (origin_cell.y + z + 0.5f) * cs);

		float cover = cur_cloud_cover;
		float t = cur_cloud_type;
		float rain_scale = 1.0f;
		if (c.painted) {
			const Vector2 uv = (p - painted_map_rect.position) / painted_map_rect.size;
			if (uv.x >= 0.0f && uv.y >= 0.0f && uv.x < 1.0f && uv.y < 1.0f) {
				const Color pc = painted_image->get_pixel(CLAMP(int(uv.x * pw), 0, pw - 1), CLAMP(int(uv.y * ph), 0, ph - 1));
				cover = pc.r;
				rain_scale = pc.g;
				t = pc.b;
			}
		}
		// Broken cloud: the cover is the coverage threshold of a drifting noise field (as Nubis's
		// coverage remaps its noise), so a 0.4 sky is 40% clouds in patches, not a 40% grey.
		if (cloud_variation > 0.0f) {
			cover = CLAMP(cover + (WeatherClouds::cover_noise(c.cover_noise, _cloud_stretched(p)) - 0.5f) * 2.0f * cloud_variation * MIN(1.0f, 2.5f * cover), 0.0f, 1.0f);
		}
		// The foehn gap: the descending lee air dries and dissolves the cloud over it (the wall stays on the crest).
		if (c.foehn) {
			cover *= 1.0f - c.foehn[3 * i + 2];
		}
		// Rain falls from the thicker cloud: the base rate, spread where the cover is.
		float r = cur_rain_rate * rain_scale * CLAMP(Math::smoothstep(0.3f, 0.7f, cover) / c.cover_gate, 0.0f, 2.5f);
		Vector2 w = c.base_wind;
		if (breeze_speed != 0.0f) {
			w += _breeze_at(p) * breeze_speed;
		}
		w += _valley_wind_at(p);

		for (const Storm &s : storms) {
			const float env = _storm_weight(s);
			if (env <= 0.0f) {
				continue;
			}
			const Vector2 d = p - s.position;
			const float rr = d.length();
			const float x2 = (rr / s.radius) * (rr / s.radius);
			r += s.rain_rate * Math::exp(-x2) * env;
			const float wide = Math::exp(-x2 / (1.6f * 1.6f)) * env;
			cover = 1.0f - (1.0f - cover) * (1.0f - s.cloud_cover * wide);
			t = MAX(t, s.type * wide); // cumulonimbus (a shower's congestus)
			if (rr > 1e-3f && s.outflow > 0.0f) {
				// Downburst outflow (Oseguera and Bowles 1988): radial, zero at the core, peaking just
				// outside the rain shaft, falling as 1 / r beyond.
				const float vr = s.outflow * (s.radius / rr) * (1.0f - Math::exp(-x2)) / DOWNBURST_PEAK;
				w += d / rr * vr * env;
			}
		}

		// Lake-effect snow under its bands: 2 to 8 cm of snow an hour (Niziol et al. 1995), about 4 mm/h of water.
		if (lake_params_now.x > 0.0f && lake_effect.derived) {
			const float lake = WeatherClouds::lake_effect_at(lake_effect.field.ptr(), lake_effect.resolution, lake_effect.rect().position, lake_effect.extent, lake_params_now, lake_effect.wind_dir, p);
			cover = 1.0f - (1.0f - cover) * (1.0f - 0.8f * lake);
			t = MAX(t, 0.75f * lake);
			r += 4.0f * lake;
		}

		// More falls on windward slopes and heights, less in their lee (the terrain climate's orographic field).
		if (c.oro) {
			r *= c.oro[i];
		}
		// Rain or snow by the air at the cell's own terrain height: the snow line follows the ground.
		// Only where rain falls on the surface itself: the share is of nothing in dry weather and under a snowpack.
		float rain_share = c.rain_fraction;
		if (r > 0.0f && c.dt_h > 0.0f && c.inflow[i] < 0.0f && c.height && Math::is_finite(c.height[i])) {
			float ta;
			float ha;
			_air_at(Vector3(p.x, c.height[i], p.y), c.dew_point, ta, ha);
			rain_share = rain_fraction(ta, ha);
		}

		c.wind[i * 2 + 0] = w.x;
		c.wind[i * 2 + 1] = w.y;
		c.cover[i] = cover;
		c.type[i] = t;
		c.rain[i] = r;

		// Water on surfaces: rain fills the film up to the surface's storage, the rest pools; puddles
		// drain, then evaporation takes the puddles and then the film (Penman; near-saturated air while
		// it rains).
		if (c.dt_h > 0.0f) {
			// A cold air pool over the cell: the same vapour in colder air (the pool fills with the night's cooled air).
			const float pool = c.pool ? c.pool[i] : 0.0f;
			const float ta = c.air_temperature - pool;
			const float ha = pool > 0.0f ? MIN(c.air_humidity * saturation_vapour_pressure(c.air_temperature) / saturation_vapour_pressure(ta), 1.0f) : c.air_humidity;
			const float rh = r > 0.1f ? MAX(ha, 0.97f) : ha;
			const float u2 = w.length() * c.to_2m;
			const bool radiation = c.sun || c.dew;
			const float rn = radiation ? _net_radiation(c, Vector3(p.x, ground_height, p.y), cover) : 0.0f;
			const float net = penman_evaporation(rn, u2, ta, rh, cur_roughness); // mm/h, < 0 condenses
			float evap = MAX(net, 0.0f) * c.dt_h;
			// A fire over the cell boils the surface water off: a share of its heat release (a tenth here)
			// reaches the ground, 681 W/m2 a millimetre an hour.
			if (c.fire && c.dt_h > 0.0f) {
				evap += 0.1f * c.fire->heat_at(Vector3(p.x, ground_height, p.y)) / 681.0f * c.dt_h;
			}
			// Dew and hoarfrost (Monteith 1957): where the surface loses more by radiation to a clear night sky
			// than the air's drying brings, Penman's combination turns negative and the vapour condenses on it.
			// Clouds and a canopy overhead return the longwave, so sheltered and clouded spots stay dry. Below
			// 0 C at the surface (the air's temperature plus the radiative cooling over the sky and convective
			// exchange, 4 sigma T^3 + 5 + 4 u W/m2/K) it deposits as hoarfrost, which melts by the same balance.
			float fr = c.frost[i];
			float f = c.film[i];
			c.cooling[i] = 0.0f;
			if (radiation) {
				const float tk = ta + 273.16f;
				const float exchange = 4.0f * 5.670e-8f * tk * tk * tk + 5.0f + 4.0f * u2;
				const float ts = ta + rn / exchange;
				c.cooling[i] = ts - ta;
				if (c.dew && rn < 0.0f && r <= 0.01f) {
					if (net < 0.0f) {
						const float cond = -net * c.dt_h;
						if (ts < 0.0f) {
							fr = MIN(fr + cond, 0.5f); // a heavy hoarfrost holds about half a millimetre
						} else {
							f += cond;
						}
						evap = 0.0f;
					} else {
						evap = net * c.dt_h; // the cooled surface dries slower
					}
				}
				if (fr > 0.0f && ts > 0.0f) {
					// Melt into the film: 1 mm/h of ice takes 92.8 W/m2 (334 kJ/kg).
					const float melt = MIN(fr, (exchange * ts + MAX(rn, 0.0f)) / 92.8f * c.dt_h);
					fr -= melt;
					f += melt;
				}
			} else if (fr > 0.0f && ta > 0.0f) {
				const float melt = MIN(fr, (5.0f + 4.0f * u2) * ta / 92.8f * c.dt_h);
				fr -= melt;
				f += melt;
			}
			if (fr > 0.0f && ta + c.cooling[i] < 0.0f) {
				// Below freezing the drying takes the frost (sublimation) before any film.
				const float sub = MIN(fr, evap);
				fr -= sub;
				evap -= sub;
			}
			c.frost[i] = fr;
			// Where a snowpack lies, what reaches the surface is its runoff (rain through it and melt).
			const float in = (c.inflow[i] >= 0.0f ? c.inflow[i] : r * rain_share) + (c.fog_drip ? c.fog_drip[i] : 0.0f) + (c.spray ? c.spray[i] : 0.0f);
			f += in * c.dt_h;
			float pd = c.puddle[i];
			if (f > surface_storage) {
				pd += f - surface_storage;
				f = surface_storage;
			}
			pd = MAX(pd - puddle_drain_rate * c.dt_h, 0.0f);
			const float from_puddle = MIN(pd, evap);
			pd -= from_puddle;
			f = MAX(f - (evap - from_puddle), 0.0f);
			c.film[i] = f;
			c.puddle[i] = CLAMP(pd, 0.0f, puddle_max_depth);
		}
	}
}

float WeatherMap3D::_sample(const Vector<float> &p_field, Vector2 p_xz, int p_stride, int p_offset) const {
	return _sample_grid(p_field, resolution, _cell_size(), origin_cell, origin_valid, p_xz, p_stride, p_offset);
}

float WeatherMap3D::_sample_grid(const Vector<float> &p_field, int p_n, float p_cell_size, Vector2i p_origin_cell, bool p_origin_valid, Vector2 p_xz, int p_stride, int p_offset) {
	const int n = p_n;
	if (n < 2 || p_field.size() < n * n * p_stride || !p_origin_valid) {
		return 0.0f;
	}
	const float cs = p_cell_size;
	const float fx = CLAMP(p_xz.x / cs - p_origin_cell.x - 0.5f, 0.0f, float(n - 1));
	const float fz = CLAMP(p_xz.y / cs - p_origin_cell.y - 0.5f, 0.0f, float(n - 1));
	const int x0 = MIN(int(fx), n - 2);
	const int z0 = MIN(int(fz), n - 2);
	const float tx = fx - x0;
	const float tz = fz - z0;
	const float *f = p_field.ptr();
	auto at = [&](int x, int z) { return f[(z * n + x) * p_stride + p_offset]; };
	return Math::lerp(Math::lerp(at(x0, z0), at(x0 + 1, z0), tx), Math::lerp(at(x0, z0 + 1), at(x0 + 1, z0 + 1), tx), tz);
}

// ---------------------------------------------------------------------------------------------------------
// Time

// Clouds and storms drift with the wind aloft: the log law up to about 1 km.
Vector2 WeatherMap3D::get_cloud_steering() const {
	const float z0 = MAX(cur_roughness, 1e-5f);
	const float aloft = Math::log(1000.0f / z0) / Math::log(10.0f / z0);
	return cur_wind_direction * cur_wind_speed * aloft;
}

void WeatherMap3D::_advance(double p_weather_dt, double p_real_dt) {
	weather_time += p_weather_dt;
	_ease_base(p_weather_dt);

	const Vector2 steer = get_cloud_steering();
	cloud_drift += steer * float(p_weather_dt);
	// The high sheet rides the wind at its own height (get_wind_aloft: shear above the boundary layer).
	high_cloud_drift += get_wind_aloft(_self_position(), high_cloud_height) * float(p_weather_dt);
	mid_cloud_drift += get_wind_aloft(_self_position(), mid_cloud_height) * float(p_weather_dt);
	cloud_time += p_weather_dt;
	for (int i = storms.size() - 1; i >= 0; i--) {
		Storm &s = storms.write[i];
		if (!s.ridge) { // ridge cumulus are held by the crest that makes them (_update_ridge_clouds)
			s.position += steer * float(p_weather_dt);
		}
		s.age += float(p_weather_dt);
		if (s.lifetime > 0.0f && s.age >= s.lifetime) {
			storms.remove_at(i);
		}
	}
	_update_fire_clouds(p_weather_dt);

	// Gust patches ride the wind near the ground (1 m), wrapped to their noise's period.
	{
		const float uc = 1.8f * WeatherShelter::open_profile(1.0f, cur_roughness) * cur_wind_speed;
		patch_drift += cur_wind_direction * uc * float(p_real_dt);
		const float period = WeatherPatches::PERIOD * gust_patch_size;
		patch_drift = Vector2(Math::fposmod(float(patch_drift.x), period), Math::fposmod(float(patch_drift.y), period));
	}
	// Eddies ride the wind at their own height and turn over in size / sigma_u.
	{
		const float ue = WeatherShelter::open_profile(eddy_size, cur_roughness) * cur_wind_speed;
		const float sigma = get_sigma_u(cur_wind_speed);
		eddy_drift += Vector3(cur_wind_direction.x * ue, MAX(sigma, 0.05f) / eddy_size, cur_wind_direction.y * ue) * float(p_real_dt);
		const float period = EDDY_PERIOD * eddy_size;
		eddy_drift = Vector3(Math::fposmod(float(eddy_drift.x), period), Math::fposmod(float(eddy_drift.y), float(EDDY_PERIOD)), Math::fposmod(float(eddy_drift.z), period));
	}

	// Gust phases advance in real time: turbulence is not sped up with the weather. The pattern moves with
	// the base wind (frozen turbulence), each wave at k_along U.
	for (int i = 0; i < GUST_COUNT; i++) {
		Gust &g = gusts[i];
		g.phase = Math::fmod(g.phase - double(g.k.x) * cur_wind_speed * p_real_dt, Math::TAU);
	}
	_fill_gust_lanes();
}

void WeatherMap3D::advance(float p_seconds) {
	if (cell_film.size() != resolution * resolution) {
		_allocate();
	}
	const Vector3 at = _follow_position();
	_follow(at);
	// Canopies and obstacles added since the last bake shelter this advance too.
	if (shelter.needs_bake(Vector2(at.x, at.z), cur_wind_direction)) {
		_bake_shelter();
	}
	// Large steps in pieces, so storms move and the base eases on the way.
	double left = MAX(p_seconds, 0.0f);
	while (left > 0.0) {
		const double step = MIN(left, 60.0);
		_advance(step, 0.0);
		_update_cells(step);
		left -= step;
	}
	advanced_time += MAX(p_seconds, 0.0f);
	_upload();
}

void WeatherMap3D::_fill_gust_image() {
	Vector<uint8_t> gd;
	gd.resize(GUST_COUNT * 16);
	float *g = reinterpret_cast<float *>(gd.ptrw());
	for (int i = 0; i < GUST_COUNT; i++) {
		g[i * 4 + 0] = gusts[i].k.x;
		g[i * 4 + 1] = gusts[i].k.y;
		g[i * 4 + 2] = gusts[i].amplitude;
		g[i * 4 + 3] = float(gusts[i].phase);
	}
	gust_image->set_data(GUST_COUNT, 1, false, Image::FORMAT_RGBAF, gd);
}

void WeatherMap3D::_upload_row(uint32_t p_row, UploadPass *p_pass) {
	const int n = resolution;
	uint16_t *w = p_pass->wind;
	uint16_t *s = p_pass->state;
	uint16_t *fp = p_pass->frost;
	bool any_wet = false;
	bool any_frost = false;
	for (int i = int(p_row) * n; i < int(p_row + 1) * n; i++) {
		// The night's drainage wind in the shaders' wind (taken as the 10 m wind they scale down to the plants): its
		// speed at 2 m over the open log law's share there.
		Vector2 wd(cell_wind[i * 2 + 0], cell_wind[i * 2 + 1]);
		if (cell_drain.size() == n * n * 3) {
			const float eta = 2.0f * 0.785f / MAX(cell_drain[i * 3 + 2], 1.0f);
			const float s2 = eta < float(Math::PI) ? Math::exp(-eta) * Math::sin(eta) / 0.322f : 0.0f;
			wd += Vector2(cell_drain[i * 3 + 0], cell_drain[i * 3 + 1]) * (s2 / MAX(WeatherShelter::open_profile(2.0f, MAX(cur_roughness, 1e-5f)), 0.1f));
		}
		w[i * 4 + 0] = Math::make_half_float(wd.x);
		w[i * 4 + 1] = Math::make_half_float(wd.y);
		w[i * 4 + 2] = Math::make_half_float(cell_cover[i]);
		w[i * 4 + 3] = Math::make_half_float(cell_type[i]);
		// Ground the world's runoff (WeatherRunoff3D) is flowing over is wet too, where the rain did not fall.
		const float wet = cell_puddle[i] > 0.0f ? 1.0f : MAX(MIN(cell_film[i] / p_pass->storage, 1.0f), _runoff_wetness(i));
		s[i * 4 + 0] = Math::make_half_float(cell_rain[i]);
		s[i * 4 + 1] = Math::make_half_float(wet);
		s[i * 4 + 2] = Math::make_half_float(cell_puddle[i]);
		s[i * 4 + 3] = Math::make_half_float(cell_film[i]);
		fp[i * 4 + 0] = Math::make_half_float(cell_frost[i]);
		fp[i * 4 + 1] = Math::make_half_float(cell_cooling[i]);
		// Rime, mm into the wind (x, z).
		const bool rimed = rime && cell_rime_x.size() == n * n && cell_rime_z.size() == n * n;
		fp[i * 4 + 2] = Math::make_half_float(rimed ? cell_rime_x[i] : 0.0f);
		fp[i * 4 + 3] = Math::make_half_float(rimed ? cell_rime_z[i] : 0.0f);
		any_wet = any_wet || s[i * 4 + 1] != 0;
		any_frost = any_frost || ((fp[i * 4 + 0] | fp[i * 4 + 2] | fp[i * 4 + 3]) & 0x7fff) != 0; // rime melts to -0 as well
	}
	if (any_wet) {
		p_pass->wet.store(true, std::memory_order_relaxed);
	}
	if (any_frost) {
		p_pass->frosted.store(true, std::memory_order_relaxed);
	}
}

void WeatherMap3D::_upload() {
	const int n = resolution;
	if (wind_image.is_null() || wind_image->get_width() != n) {
		return;
	}
	{
		Vector<uint8_t> wd;
		wd.resize(n * n * 8);
		Vector<uint8_t> sd;
		sd.resize(n * n * 8);
		Vector<uint8_t> fd;
		fd.resize(n * n * 8);
		UploadPass up;
		up.wind = reinterpret_cast<uint16_t *>(wd.ptrw());
		up.state = reinterpret_cast<uint16_t *>(sd.ptrw());
		up.frost = reinterpret_cast<uint16_t *>(fd.ptrw());
		up.storage = MAX(surface_storage, 1e-3f);
		// About 2 ms of half-float packing a weather update on the main thread before: rows on the worker pool.
		WorkerThreadPool::GroupID task = WorkerThreadPool::get_singleton()->add_template_group_task(this, &WeatherMap3D::_upload_row, &up, n, -1, true, String("WeatherMap3D upload"));
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(task);
		wet_lies = up.wet.load();
		frost_lies = up.frosted.load();
		wind_image->set_data(n, n, false, Image::FORMAT_RGBAH, wd);
		state_image->set_data(n, n, false, Image::FORMAT_RGBAH, sd);
		frost_image->set_data(n, n, false, Image::FORMAT_RGBAH, fd);
	}
	_fill_gust_image();
	if (wind_texture.is_null()) {
		wind_texture = ImageTexture::create_from_image(wind_image);
		state_texture = ImageTexture::create_from_image(state_image);
		gust_texture = ImageTexture::create_from_image(gust_image);
	} else {
		if (frost_texture.is_valid()) {
			frost_texture->update(frost_image);
		}
		wind_texture->update(wind_image);
		state_texture->update(state_image);
		gust_texture->update(gust_image);
	}
	_publish_globals();
	_rain_upload();
	_dust_upload();
}

void WeatherMap3D::_set_global(const StringName &p_name, const Variant &p_value, int p_type) {
	RenderingServer *rs = RenderingServer::get_singleton();
	// Declared in the project settings (so the editor knows them), or added here once, at run time.
	static HashSet<StringName> added;
	if (p_type == RSE::GLOBAL_VAR_TYPE_VEC4 && String(p_name).ends_with("_rect")) {
		published_rects.insert(p_name);
	}
	if (!added.has(p_name) && !ProjectSettings::get_singleton()->has_setting("shader_globals/" + String(p_name))) {
		added.insert(p_name);
		rs->global_shader_parameter_add(p_name, RSE::GlobalShaderParameterType(p_type), p_value);
		return;
	}
	rs->global_shader_parameter_set(p_name, p_value);
}

void WeatherMap3D::_publish_globals() {
	if (!publish_shader_globals || active != this || wind_texture.is_null()) {
		return;
	}
	const Rect2 r = get_map_rect();
	const float z0 = MAX(cur_roughness, 1e-5f);
	gust_sigma_scale = gust_intensity * SIGMA_U_PER_USTAR * KARMAN / Math::log(10.0f / z0);
	if (!globals_added) {
		// Texture RIDs stay the same across updates, so they are set once.
		_set_global("weather_wind_map", wind_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		_set_global("weather_state_map", state_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		if (frost_texture.is_null() && frost_image.is_valid()) {
			frost_texture = ImageTexture::create_from_image(frost_image);
		}
		if (frost_texture.is_valid()) {
			_set_global("weather_frost_map", frost_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		}
		_set_global("weather_gusts", gust_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
	}
	_set_global("weather_map_rect", Vector4(r.position.x, r.position.y, r.size.x, r.size.y), RSE::GLOBAL_VAR_TYPE_VEC4);
	EmptyEffectMaps::publish(SNAME("weather_wet_lies"), true, wet_lies);
	EmptyEffectMaps::publish(SNAME("weather_frost_lies"), true, frost_lies);
	_set_global("weather_wind_info", Vector4(cur_wind_direction.x, cur_wind_direction.y, gust_sigma_scale, z0), RSE::GLOBAL_VAR_TYPE_VEC4);
	_set_global("weather_ground_height", ground_height, RSE::GLOBAL_VAR_TYPE_FLOAT);
	climate_published = Vector4();
	july_published = Vector4();
	_publish_season_global();
	// Vortices added before this map was active (a dust devil spawned on ready) reach the shaders here.
	if (vortices_unpublished) {
		_publish_vortices();
	}
	if (shelter.texture.is_valid()) {
		if (!shelter_global_added) {
			_set_global("weather_shelter_map", shelter.texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
			shelter_global_added = true;
		}
		const Rect2 sr = shelter_enabled ? shelter.rect() : Rect2();
		_set_global("weather_shelter_rect", Vector4(sr.position.x, sr.position.y, sr.size.x, sr.size.y), RSE::GLOBAL_VAR_TYPE_VEC4);
	}
	_set_global("weather_patch_info", Vector4(patch_drift.x, patch_drift.y, 1.0f / gust_patch_size, gust_patch_strength / WeatherPatches::NOISE_STD), RSE::GLOBAL_VAR_TYPE_VEC4);
	_set_global("weather_eddy_info", Vector4(eddy_drift.x, eddy_drift.z, 1.0f / eddy_size, eddy_drift.y), RSE::GLOBAL_VAR_TYPE_VEC4);
	_set_global("weather_eddy_scale", eddy_strength * eddy_share / eddy_norm(), RSE::GLOBAL_VAR_TYPE_FLOAT);
	if (terrain_wind.texture.is_valid()) {
		if (terrain_global_rid != terrain_wind.texture->get_rid()) {
			terrain_global_rid = terrain_wind.texture->get_rid();
			_set_global("weather_terrain_map", terrain_global_rid, RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		}
		const bool on = terrain_wind_enabled && terrain_wind.valid;
		const Rect2 tr = on ? terrain_wind.rect() : Rect2();
		_set_global("weather_terrain_rect", Vector4(tr.position.x, tr.position.y, tr.size.x, tr.size.y), RSE::GLOBAL_VAR_TYPE_VEC4);
		_set_global("weather_terrain_info", Vector4(terrain_wind.reference, terrain_wind.fade_length(), on ? 1.0f : 0.0f, 0.0f), RSE::GLOBAL_VAR_TYPE_VEC4);
	}
	globals_added = true;
}

// Season (docs/ideas/weather.md, "Season state").
WeatherSeason::Climate WeatherMap3D::_season_climate() const {
	WeatherSeason::Climate c;
	const Node *clock = _sky_clock_node();
	if (clock != nullptr) {
		c.latitude = float(clock->get("latitude"));
	}
	if (climate.is_valid()) {
		// Read by name so weather does not depend on the terrain module's ClimateRecipe.
		auto read = [&](const StringName &p_name, float &r_value) {
			bool ok = false;
			const Variant v = climate->get(p_name, &ok);
			if (ok && (v.get_type() == Variant::FLOAT || v.get_type() == Variant::INT)) {
				r_value = float(v);
			}
		};
		if (clock == nullptr) {
			read(SNAME("latitude"), c.latitude);
		}
		read(SNAME("reference_height"), c.reference_height);
		read(SNAME("temperature_january"), c.temperature_january);
		read(SNAME("temperature_july"), c.temperature_july);
		read(SNAME("lapse_rate_january"), c.lapse_rate_january);
		read(SNAME("lapse_rate_july"), c.lapse_rate_july);
		read(SNAME("precipitation"), c.precipitation);
		read(SNAME("precipitation_seasonality"), c.precipitation_seasonality);
		read(SNAME("precipitation_peak_month"), c.precipitation_peak_month);
		read(SNAME("rain_snow_threshold"), c.rain_snow_threshold);
		read(SNAME("daily_temperature_spread"), c.daily_temperature_spread);
		read(SNAME("melt_factor"), c.melt_factor);
		read(SNAME("soil_capacity"), c.soil_capacity);
	}
	return c;
}

int WeatherMap3D::get_day_of_year() const {
	const Node *clock = _sky_clock_node();
	if (clock == nullptr) {
		return CLAMP(season_day, 1, 365);
	}
	static const int START[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
	const int month = CLAMP(int(clock->get("month")), 1, 12);
	const int day = CLAMP(int(clock->get("day")), 1, 31);
	return CLAMP(START[month - 1] + day, 1, 365); // 29 February counts as 1 March
}

// The season climate for ground shaders, weather_climate: x precipitation mm a year (the terrain material's bare soil
// where no TerrainDataMap3D climate map reaches, WorldContracts::bare_share_for_precipitation), y the season's soil
// moisture and z its day's mean temperature at the ground (the cured share, WorldContracts::cured_share_for_season), w
// 1 while published. Set again when the day (or the live anomaly) moves the season.
void WeatherMap3D::_publish_season_global() {
	const WeatherSeason::State &s = _season_now();
	const WeatherSeason::Climate cl = _season_climate();
	// weather_climate_july: the July mean at the reference height and the July lapse rate, for the cold summer's bare
	// share (WorldContracts::bare_share_for_july, wc_climate_july).
	const Vector4 jul(cl.temperature_july, cl.lapse_rate_july, cl.reference_height, 1.0f);
	if (!jul.is_equal_approx(july_published)) {
		july_published = jul;
		_set_global("weather_climate_july", jul, RSE::GLOBAL_VAR_TYPE_VEC4);
	}
	const Vector4 v(cl.precipitation, float(s.soil_moisture), float(s.temperature), 1.0f);
	if (v.is_equal_approx(climate_published)) {
		return;
	}
	climate_published = v;
	_set_global("weather_climate", v, RSE::GLOBAL_VAR_TYPE_VEC4);
}

const WeatherSeason::State &WeatherMap3D::_season_now() {
	const int day = get_day_of_year();
	if (!season_cached || day != season_cache_day || Math::abs(season_anomaly - season_cache_anomaly) > 0.25f) {
		season_cache = WeatherSeason::compute(_season_climate(), ground_height, day, season_anomaly);
		season_cache_day = day;
		season_cache_anomaly = season_anomaly;
		season_cached = true;
	}
	return season_cache;
}

Dictionary WeatherMap3D::get_season() {
	return WeatherSeason::to_dictionary(_season_now());
}

// The season's state at a height. compute() walks the year day by day (some 0.1 ms) and trees, falling seeds and leaves
// ask again and again for the same places, so the answers are kept by day and whole metre of height (within 0.004 K)
// until the climate changes or the live anomaly drifts as far as get_season() allows.
WeatherSeason::State WeatherMap3D::_season_state_at(float p_height, int p_day) const {
	const WeatherSeason::Climate c = _season_climate();
	const int metre = int(Math::round(CLAMP(p_height, -20000.0f, 20000.0f)));
	const Vector2i key(metre, p_day);
	float anomaly;
	{
		MutexLock lock(season_heights_mutex); // Plants ask from their placing jobs too.
		if (!(c == season_heights_climate) || Math::abs(season_anomaly - season_heights_anomaly) > 0.25f || season_heights.size() >= 4096) {
			season_heights.clear();
			season_heights_climate = c;
			season_heights_anomaly = season_anomaly;
		}
		if (const WeatherSeason::State *known = season_heights.getptr(key)) {
			return *known;
		}
		anomaly = season_heights_anomaly;
	}
	// Without the lock: the jobs of a first load ask for many heights at once. Two may work out the same one.
	const WeatherSeason::State s = WeatherSeason::compute(c, float(metre), p_day, anomaly);
	MutexLock lock(season_heights_mutex);
	if (c == season_heights_climate && anomaly == season_heights_anomaly) {
		season_heights.insert(key, s);
	}
	return s;
}

Dictionary WeatherMap3D::get_season_at_height(float p_height) const {
	return WeatherSeason::to_dictionary(WeatherSeason::compute(_season_climate(), p_height, get_day_of_year(), season_anomaly));
}

// The weather contract's season: the cached one at the map's ground for today, else computed at the point's height.
Dictionary WeatherMap3D::contract_season_at(const Vector3 &p_position, int p_day) const {
	const int day = p_day >= 1 ? MIN(p_day, 365) : get_day_of_year();
	Dictionary d;
	if (day == get_day_of_year() && Math::abs(p_position.y - ground_height) < 25.0f) {
		d = const_cast<WeatherMap3D *>(this)->get_season();
	} else {
		d = WeatherSeason::to_dictionary(_season_state_at(p_position.y, day));
	}
	// The place's worst recent late frost (late_frost), for the leaves out that night.
	if (day == get_day_of_year()) {
		const Vector3 lf = get_leaf_frost_at(p_position);
		if (lf.z >= 0.0f) {
			d["leaf_frost"] = lf.x;
			d["leaf_frost_forcing"] = lf.y;
			d["leaf_frost_days"] = lf.z;
		}
	}
	return d;
}

Dictionary WeatherMap3D::get_season_on_day(int p_day) const {
	return WeatherSeason::to_dictionary(WeatherSeason::compute(_season_climate(), ground_height, CLAMP(p_day, 1, 365), season_anomaly));
}

void WeatherMap3D::set_sky_clock(const NodePath &p_path) {
	sky_clock = p_path;
	season_cached = false;
}

void WeatherMap3D::set_season_day(int p_day) {
	season_day = CLAMP(p_day, 1, 365);
	season_cached = false;
}

void WeatherMap3D::set_climate(const Ref<Resource> &p_climate) {
	climate = p_climate;
	season_cached = false;
}

void WeatherMap3D::set_season_anomaly(float p_kelvin) {
	season_anomaly = p_kelvin;
}

// Slow step trace for the physics step (BERLENGA_SLOW_TICK_MS, see SceneTree): each part's time, printed when the
// whole step passes the threshold.
namespace {
struct WeatherStepTimer {
	static uint64_t get_threshold() {
		static const uint64_t t = OS::get_singleton()->has_environment("BERLENGA_SLOW_TICK_MS") ? (uint64_t)MAX(OS::get_singleton()->get_environment("BERLENGA_SLOW_TICK_MS").to_float() * 1000.0, 1.0) : 0;
		return t;
	}
	const uint64_t threshold = get_threshold();
	const bool on = threshold != 0;
	const uint64_t begin = on ? OS::get_singleton()->get_ticks_usec() : 0;
	const char *names[48] = {};
	uint64_t usec[48] = {};
	int count = 0;
	void add(const char *p_name, uint64_t p_from) {
		const uint64_t t = OS::get_singleton()->get_ticks_usec() - p_from;
		for (int i = 0; i < count; i++) {
			if (names[i] == p_name) {
				usec[i] += t;
				return;
			}
		}
		if (count < 48) {
			names[count] = p_name;
			usec[count++] = t;
		}
	}
	~WeatherStepTimer() {
		if (!on) {
			return;
		}
		const uint64_t total = OS::get_singleton()->get_ticks_usec() - begin;
		if (total < threshold) {
			return;
		}
		String line = vformat("WEATHER SLOW STEP %.1f ms:", total / 1000.0);
		for (int i = 0; i < count; i++) {
			if (usec[i] >= 500) {
				line += vformat(" %s %.1f", names[i], usec[i] / 1000.0);
			}
		}
		print_line(line);
	}
};
} // namespace

#define WEATHER_TIMED(m_name, m_call) \
	do { \
		const uint64_t _weather_t0 = wst.on ? OS::get_singleton()->get_ticks_usec() : 0; \
		m_call; \
		if (wst.on) { \
			wst.add(m_name, _weather_t0); \
		} \
	} while (0)

void WeatherMap3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			active = this;
			WorldContracts::register_weather(this);
			if (WorldGround *g = WorldContracts::ground()) {
				const Callable cb = callable_mp(this, &WeatherMap3D::_on_ground_edited);
				if (!g->is_connected(SNAME("ground_edited"), cb)) {
					g->connect(SNAME("ground_edited"), cb);
				}
			}
			if (cell_film.size() != resolution * resolution) {
				_allocate();
			}
			if (!Engine::get_singleton()->is_editor_hint()) {
				set_physics_process_internal(true);
			} else {
				set_process_internal(editor_preview);
			}
		} break;
		case NOTIFICATION_READY: {
			if (!Engine::get_singleton()->is_editor_hint()) {
				_follow(_follow_position());
				_ease_base(0.0);
				_update_cells(0.0);
				rebake_terrain_wind(); // first: the shelter seats its boxes on the terrain
				_bake_shelter();
				_upload();
				_push_sky();
				update_cloud_shadow();
			} else if (editor_preview) {
				_editor_refresh();
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			// The editor preview: lay the cells out again when a setting has changed.
			if (Engine::get_singleton()->is_editor_hint() && editor_preview) {
				editor_poll += get_process_delta_time();
				if (editor_poll >= 0.5) {
					editor_poll = 0.0;
					if (_editor_settings_stamp() != editor_stamp) {
						_editor_refresh();
					}
				}
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (WorldGround *g = WorldContracts::ground()) {
				const Callable cb = callable_mp(this, &WeatherMap3D::_on_ground_edited);
				if (g->is_connected(SNAME("ground_edited"), cb)) {
					g->disconnect(SNAME("ground_edited"), cb);
				}
			}
			if (active == this) {
				active = nullptr;
				// Its maps leave with it: zero rects switch each off in the shaders, so ground drawn later does not
				// read a freed map's wetness, spray or rain.
				for (const StringName &name : published_rects) {
					RenderingServer::get_singleton()->global_shader_parameter_set(name, Vector4());
				}
				published_rects.clear();
				_forget_lies(false);
				if (publish_shader_globals && wind_texture.is_valid()) { // published with the maps (_publish_globals)
					RenderingServer::get_singleton()->global_shader_parameter_set("weather_climate", Vector4());
					RenderingServer::get_singleton()->global_shader_parameter_set("weather_climate_july", Vector4());
				}
			}
			WorldContracts::unregister_weather(this);
			set_physics_process_internal(false);
			_free_shafts();
			_free_sky_view_table();
			_free_cloud_cell_mask();
			_free_cloud_cell_table();
			_free_cloud_sky_vis();
			_finish_shadow_bake(true);
			_finish_sky_shadow_bake(true);
			_finish_light_grid_bake(true);
			_finish_cover_map_bake(true);
			_release_shadow_light();
			_restore_fog();
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			// Slow step trace (BERLENGA_SLOW_TICK_MS): a step of this node past the threshold prints its parts.
			WeatherStepTimer wst;
			const double dt = get_physics_process_delta_time();
			const double wdt = dt * time_scale;
			WEATHER_TIMED("advance", _advance(wdt, dt));
			_step_gust_fronts(dt);
			// The live air's departure from the climate, averaged over about a month of weather time.
			if (climate.is_valid() && wdt > 0.0 && !air_follows_climate) {
				const WeatherSeason::Climate c = _season_climate();
				const float clim = WeatherSeason::day_temperature(c, ground_height, float(get_day_of_year()));
				season_anomaly += (cur_temperature - clim - season_anomaly) * float(1.0 - Math::exp(-wdt / (30.0 * 86400.0)));
			}
			if (globals_added) {
				_publish_season_global(); // the season's soil moisture and warmth for the ground shaders (cached by day)
			}
			update_accum += wdt;
			// Paced in real time, so that weather held still (time_scale 0) keeps update_rate instead of a whole
			// update every physics step.
			update_clock += dt;
			const double period = 1.0 / MAX(update_rate, 0.01f);
			WEATHER_TIMED("follow", _follow(_follow_position()));
			{
				const Vector3 c = _follow_position();
				shelter_mover_timer += float(dt);
				if (shelter_mover_timer >= 2.0f && !shelter_movers.is_empty()) {
					shelter_mover_timer = 0.0f;
					WEATHER_TIMED("check_shelter_movers", _check_shelter_movers());
				}
				if (shelter.needs_bake(Vector2(c.x, c.z), cur_wind_direction) && _shelter_ready()) {
					WEATHER_TIMED("bake_shelter", _bake_shelter());
				}
			}
			// What only the picture reads, written in the last physics step before a drawn frame.
			const bool drawn_next = Engine::get_singleton()->is_last_physics_step();
			WEATHER_TIMED("update_terrain_wind", _update_terrain_wind());
			WEATHER_TIMED("update_mountain_waves", _update_mountain_waves(float(dt)));
			WEATHER_TIMED("update_lake_effect", _update_lake_effect(float(dt)));
			// Cloud shadows bake in the background; between bakes they slide with the clouds.
			shadow_timer += dt;
			if (shadow_task != WorkerThreadPool::INVALID_TASK_ID && WorkerThreadPool::get_singleton()->is_group_task_completed(shadow_task)) {
				WEATHER_TIMED("finish_shadow_bake", _finish_shadow_bake(false));
			} else if (shadow_task == WorkerThreadPool::INVALID_TASK_ID && shadow_timer >= cloud_shadow_interval) {
				WEATHER_TIMED("start_shadow_bake", _start_shadow_bake());
			}
			if (drawn_next) {
				WEATHER_TIMED("apply_shadow", _apply_shadow());
			}
			sky_shadow_timer += dt;
			if (sky_shadow_task != WorkerThreadPool::INVALID_TASK_ID && WorkerThreadPool::get_singleton()->is_group_task_completed(sky_shadow_task)) {
				WEATHER_TIMED("finish_sky_shadow_bake", _finish_sky_shadow_bake(false));
			} else if (sky_shadow_task == WorkerThreadPool::INVALID_TASK_ID && sky_shadow_timer >= 2.0 * cloud_shadow_interval) {
				WEATHER_TIMED("start_sky_shadow_bake", _start_sky_shadow_bake());
			}
			if (drawn_next) {
				WEATHER_TIMED("apply_sky_shadow", _apply_sky_shadow());
			}
			light_grid_timer += dt;
			light_grid_fade = MAX(light_grid_fade - float(dt) / kLightGridFade, 0.0f);
			if (light_grid_task != WorkerThreadPool::INVALID_TASK_ID) {
				WEATHER_TIMED("step_light_grid_bake", _step_light_grid_bake());
			} else if (light_grid_timer >= 4.0 * cloud_shadow_interval) {
				WEATHER_TIMED("start_light_grid_bake", _start_light_grid_bake());
			}
			if (drawn_next) {
				WEATHER_TIMED("apply_light_grid", _apply_light_grid());
			}
			WEATHER_TIMED("step_cover_map", _step_cover_map());
			WEATHER_TIMED("apply_near_ground", _apply_near_ground(float(dt)));
			// Before what is baked from the sky's clouds below (the cells' mask and table, the sky's visibility): it moves them on
			// in their evolution. After them, the sky was drawn with a table of the step before in that frame, a few times a second.
			if (update_clock >= period) {
				WEATHER_TIMED("update_cells", _update_cells(update_accum));
				update_accum = 0.0;
				update_clock = 0.0;
				WEATHER_TIMED("upload", _upload());
				WEATHER_TIMED("push_sky", _push_sky());
			} else if (gust_texture.is_valid() && drawn_next) {
				// The gust phases move every tick; the cells only at update_rate.
				WEATHER_TIMED("fill_gust_image", _fill_gust_image());
				gust_texture->update(gust_image);
				WEATHER_TIMED("publish_globals", _publish_globals());
			}
			sky_vis_timer += dt;
			haze_due += float(dt);
			if (drawn_next) {
				WEATHER_TIMED("apply_haze", _apply_haze());
				// Before the others: it moves the sky's clouds to this step, and they copy them from the sky.
				WEATHER_TIMED("update_sky_reprojection_layer", _update_sky_reprojection_layer());
				WEATHER_TIMED("update_shafts", _update_shafts());
				WEATHER_TIMED("update_sky_view_table", _update_sky_view_table());
				WEATHER_TIMED("update_cloud_cell_mask", _update_cloud_cell_mask());
				WEATHER_TIMED("update_cloud_sky_vis", _update_cloud_sky_vis());
				Ref<WeatherSkyMaterial> sky = WeatherSkyMaterial::find_for(this);
				if (sky.is_valid()) {
					sky->release_replaced_textures(); // the copies of its parameters above were the last to read them
				}
			}
			WEATHER_TIMED("update_contact", _update_contact(wdt));
			WEATHER_TIMED("tracks_step", _tracks_step(float(dt)));
		} break;
	}
}

// ---------------------------------------------------------------------------------------------------------
// Queries

Vector2 WeatherMap3D::get_mean_wind_at(Vector3 p_position, bool p_terrain) const {
	const Vector2 p(p_position.x, p_position.z);
	const Vector2 m = origin_valid ? Vector2(_sample(cell_wind, p, 2, 0), _sample(cell_wind, p, 2, 1)) : cur_wind_direction * cur_wind_speed;
	if (!p_terrain || !terrain_wind_enabled || !terrain_wind.valid) {
		return m;
	}
	float t[4];
	terrain_wind.sample(p, t);
	const Vector3 w = WeatherTerrainWind::apply(t, m, 10.0f, terrain_wind.fade_length());
	return Vector2(w.x, w.z);
}

Vector2 WeatherMap3D::get_wind_aloft(Vector3 p_position, float p_altitude) const {
	const Vector2 m10 = get_mean_wind_at(p_position, false);
	const float z0 = MAX(cur_roughness, 1e-5f);
	const float zi = get_boundary_layer_now();
	const float z = CLAMP(p_altitude, 10.0f, zi);
	const float speed = m10.length() * WeatherShelter::open_profile(z, z0);
	// Ekman veer: more over rough ground (z0 0.0002 m, the sea: 20 degrees; 0.02 m and up, land: 30 degrees).
	const float veer_top = Math::deg_to_rad(20.0f + 10.0f * CLAMP((Math::log(z0 / 0.0002f) / Math::log(10.0f)) / 2.0f, 0.0f, 1.0f));
	float latitude = 45.0f;
	const Node *clock = _sky_clock_node();
	if (clock != nullptr) {
		latitude = float(clock->get("latitude"));
	}
	const float hemisphere = latitude >= 0.0f ? 1.0f : -1.0f;
	// Veering is clockwise seen from above (x east, -z north): a positive turn of the (x, z) vector.
	const float veer = hemisphere * veer_top * (z - 10.0f) / MAX(zi - 10.0f, 1.0f);
	Vector2 w = m10.length_squared() > 1e-8f ? m10.normalized().rotated(veer) * speed : Vector2();
	if (p_altitude > zi && w.length_squared() > 1e-8f) {
		w += w.normalized() * (wind_shear_aloft * (p_altitude - zi) / 1000.0f);
	}
	return w;
}

float WeatherMap3D::_height_above_ground(Vector3 p_position, float p_height, const float p_terrain[4]) const {
	if (p_height >= 0.0f) {
		return p_height;
	}
	return p_position.y - (Math::is_finite(p_terrain[3]) ? p_terrain[3] : ground_height);
}

Vector3 WeatherMap3D::get_wind_at(Vector3 p_position, float p_height_above_ground) const {
	const float z0 = MAX(cur_roughness, 1e-5f);
	const Vector2 xz(p_position.x, p_position.z);
	float t[4];
	terrain_wind.sample(xz, t);
	const bool terrain = terrain_wind_enabled && terrain_wind.valid;
	float h = _height_above_ground(p_position, p_height_above_ground, t);
	h = MAX(h, z0 * 1.5f);
	// Mean wind on the log law, u(z) = u10 ln(z / z0) / ln(10 / z0), sheltered by canopies and obstacles and
	// carried in gust patches. The turbulence under shelter drops more slowly than the mean (Finnigan 2000).
	// Over terrain the mean is turned, scaled and lifted (MicroMet), and the gusts scale with it.
	const Vector2 m10 = get_mean_wind_at(p_position, false);
	float f = 1.0f;
	if (shelter_enabled) {
		float cell[4];
		shelter.sample(xz, cell);
		f = WeatherShelter::factor(h, z0, cell);
	}
	const Vector2 m = m10 * (WeatherShelter::open_profile(h, z0) * f * _patch_at(xz, h));
	Vector3 mean(m.x, 0.0f, m.y);
	float gust_scale = 1.0f;
	if (terrain) {
		mean = WeatherTerrainWind::apply(t, m, h, terrain_wind.fade_length());
		gust_scale = m.length_squared() > 1e-8f ? Vector2(mean.x, mean.z).length() / m.length() : 1.0f;
	}
	const Vector3 gust = (_gust_at(p_position, m10) + _eddy_at(p_position, h, get_sigma_u(m10.length()))) * (Math::sqrt(f) * gust_scale);
	// Above the boundary layer the mountain waves lift and sink the air (vertical only; linear theory has no
	// rotors, so the lee turbulence under the crests is not here). Blended in over 300 m so the ground is untouched.
	const float zi = get_boundary_layer_now();
	if (wave_clouds && mountain_waves.derived && h > zi) {
		mean.y += get_mountain_wave_velocity_at(p_position) * Math::smoothstep(zi, zi + 300.0f, h);
	}
	return mean + gust + _vortex_wind_at(p_position, h) + _gust_front_wind_at(p_position, h) + _drainage_wind_at(p_position, h);
}

// Wind vortices: a Rankine vortex round each (Tratt, Hecht, Catling et al. 2003, "In situ measurement of dust devil
// dynamics"): tangential speed swirl r / R inside the core radius, swirl R / r outside it, faded out by 5 R; the
// updraft a Gaussian over the core, fading over 10 R of height; a weak inflow (0.3 swirl) in the lowest R, where the
// surface friction lets the air spiral in (the Burgers-Rott corner flow).
Vector3 WeatherMap3D::_vortex_wind_at(const Vector3 &p_position, float p_height) const {
	// A reference to the list as it is now: the main thread's add/set/remove copy on write, so a reader on another thread
	// walks a whole list (iterating the member itself could see it reallocated under it).
	const Vector<Vortex> list = vortices;
	if (list.is_empty()) {
		return Vector3();
	}
	Vector3 r_wind;
	for (const Vortex &v : list) {
		const float R = MAX(v.radius, 0.1f);
		const Vector2 d(p_position.x - v.position.x, p_position.z - v.position.z);
		const float r2 = d.length_squared();
		if (r2 > 25.0f * R * R || p_height > 10.0f * R) {
			continue;
		}
		const float r = Math::sqrt(r2);
		const float q = r / R;
		const float vt = v.swirl * (q < 1.0f ? q : 1.0f / q) * (1.0f - Math::smoothstep(3.0f, 5.0f, q));
		const float vh = 1.0f - Math::smoothstep(4.0f * R, 10.0f * R, p_height);
		Vector3 w;
		if (r > 1e-4f) {
			const Vector2 radial = d / r;
			const Vector2 tangent = Vector2(-radial.y, radial.x) * v.spin;
			const float inflow = 0.3f * v.swirl * MIN(q, 1.0f) * (1.0f - Math::smoothstep(0.5f * R, R, p_height)) * (1.0f - Math::smoothstep(2.0f, 4.0f, q));
			const Vector2 hz = tangent * vt - radial * inflow;
			w.x = hz.x;
			w.z = hz.y;
		}
		w.y = v.updraft * Math::exp(-q * q);
		r_wind += w * vh;
	}
	return r_wind;
}

Vector3 WeatherMap3D::get_vortex_wind_at(const Vector3 &p_position, float p_height_above_ground) const {
	return _vortex_wind_at(p_position, p_height_above_ground);
}

// The first four vortices to the shaders (weather_vortex_0..3, weather_vortex_up), as they change.
void WeatherMap3D::_publish_vortices() {
	if (!publish_shader_globals || active != this) {
		vortices_unpublished = true;
		return;
	}
	vortices_unpublished = false;
	static const StringName names[4] = { "weather_vortex_0", "weather_vortex_1", "weather_vortex_2", "weather_vortex_3" };
	// The four nearest the point the map follows (the camera): the ones the shaded grass, leaves and dust there see.
	int pick[4] = { -1, -1, -1, -1 };
	float best[4] = { 1e30f, 1e30f, 1e30f, 1e30f };
	const Vector3 at = _follow_position();
	for (int i = 0; i < vortices.size(); i++) {
		float d = Vector2(vortices[i].position.x - at.x, vortices[i].position.z - at.z).length_squared();
		int k = i;
		for (int j = 0; j < 4; j++) {
			if (d < best[j]) {
				SWAP(d, best[j]);
				SWAP(k, pick[j]);
			}
		}
	}
	Vector4 up;
	for (int i = 0; i < 4; i++) {
		Vector4 v;
		if (pick[i] >= 0) {
			const Vortex &x = vortices[pick[i]];
			v = Vector4(x.position.x, x.position.z, x.radius, x.swirl * x.spin);
			up[i] = x.updraft;
		}
		_set_global(names[i], v, RSE::GLOBAL_VAR_TYPE_VEC4);
	}
	_set_global("weather_vortex_up", up, RSE::GLOBAL_VAR_TYPE_VEC4);
}

int WeatherMap3D::add_vortex(const Vector3 &p_position, float p_radius, float p_swirl, float p_updraft, float p_spin) {
	Vortex v;
	v.id = next_vortex_id++;
	v.position = p_position;
	v.radius = MAX(p_radius, 0.1f);
	v.swirl = p_swirl;
	v.updraft = p_updraft;
	v.spin = p_spin < 0.0f ? -1.0f : 1.0f;
	vortices.push_back(v);
	_publish_vortices();
	return v.id;
}

void WeatherMap3D::set_vortex(int p_id, const Vector3 &p_position, float p_radius, float p_swirl, float p_updraft) {
	for (int i = 0; i < vortices.size(); i++) {
		if (vortices[i].id == p_id) {
			Vortex &v = vortices.write[i];
			v.position = p_position;
			v.radius = MAX(p_radius, 0.1f);
			v.swirl = p_swirl;
			v.updraft = p_updraft;
			_publish_vortices();
			return;
		}
	}
}

void WeatherMap3D::remove_vortex(int p_id) {
	for (int i = 0; i < vortices.size(); i++) {
		if (vortices[i].id == p_id) {
			vortices.remove_at(i);
			_publish_vortices();
			return;
		}
	}
}

// GUST FRONTS (docs/ideas/gust-fronts.md). The outflow's profile with height (Wood, Kwok, Motteram and Fletcher 2001):
// u / u_max = 1.55 (z / delta)^(1/6) [1 - erf(0.70 z / delta)], its nose at z = 0.18 delta; scaled to 1 at 10 m (the map's
// reference height), or at the nose when that is lower (a shallow front: a train's slipstream).
static float _wood_profile(float p_x) {
	return p_x <= 0.0f ? 0.0f : 1.55f * Math::pow(p_x, 1.0f / 6.0f) * (1.0f - std::erf(0.70f * p_x));
}

float WeatherMap3D::gust_front_profile(float p_height, float p_depth) {
	const float d = MAX(p_depth, 0.01f);
	const float ref = MIN(10.0f, 0.1836f * d);
	return _wood_profile(MAX(p_height, 0.0f) / d) / _wood_profile(ref / d);
}

Vector3 WeatherMap3D::_gust_front_wind_at(const Vector3 &p_position, float p_height) const {
	const Vector<GustFront> list = gust_fronts; // a whole list for readers on other threads (copy-on-write)
	if (list.is_empty()) {
		return Vector3();
	}
	const double now = gust_front_clock;
	Vector3 r_wind;
	for (const GustFront &f : list) {
		const Vector2 rel(p_position.x - f.origin.x, p_position.z - f.origin.z);
		const float along = rel.dot(f.direction);
		if (along < 0.0f || along > f.reach) {
			continue;
		}
		const float since = float(now - f.t0) - along / f.speed; // since the leading edge got here
		if (since <= 0.0f) {
			continue;
		}
		// Xhelaj, Burlando and Solari 2020: a linear rise, then an exponential decay.
		const float env = since < f.rise ? since / f.rise : Math::exp(-(since - f.rise) / f.decay);
		const float across = (rel - f.direction * along).length();
		const float fade = Math::exp(-0.5f * across * across / (f.half_width * f.half_width)) * (1.0f - Math::smoothstep(0.6f * f.reach, f.reach, along));
		const float u = f.peak * env * fade * gust_front_profile(p_height, f.depth);
		r_wind += Vector3(f.direction.x, 0.0f, f.direction.y) * u;
	}
	return r_wind;
}

Vector3 WeatherMap3D::get_gust_front_wind_at(const Vector3 &p_position, float p_height_above_ground) const {
	return _gust_front_wind_at(p_position, p_height_above_ground);
}

int WeatherMap3D::add_gust_front(const Vector3 &p_origin, const Vector2 &p_direction, float p_peak, float p_half_width, float p_reach, float p_speed, float p_rise, float p_decay, float p_depth, float p_age) {
	GustFront f;
	f.id = next_gust_front_id++;
	f.origin = p_origin;
	f.direction = p_direction.length_squared() > 1e-12f ? p_direction.normalized() : Vector2(1, 0);
	f.peak = p_peak;
	f.half_width = MAX(p_half_width, 0.1f);
	f.reach = MAX(p_reach, 0.1f);
	f.speed = MAX(p_speed, 0.1f);
	f.rise = MAX(p_rise, 0.01f);
	f.decay = MAX(p_decay, 0.01f);
	f.depth = MAX(p_depth, 0.1f);
	f.t0 = gust_front_clock - double(MAX(p_age, 0.0f));
	gust_fronts.push_back(f);
	_publish_gust_fronts();
	return f.id;
}

void WeatherMap3D::remove_gust_front(int p_id) {
	for (int i = 0; i < gust_fronts.size(); i++) {
		if (gust_fronts[i].id == p_id) {
			gust_fronts.remove_at(i);
			_publish_gust_fronts();
			return;
		}
	}
}

void WeatherMap3D::clear_gust_fronts() {
	if (!gust_fronts.is_empty()) {
		gust_fronts.clear();
		_publish_gust_fronts();
	}
}

// The fronts' clock runs in real time (a front is an event of seconds to minutes, not of the weather's own clock); a
// spent front (past reach / speed + rise + 6 decay, under 0.25% of its peak) goes.
void WeatherMap3D::_step_gust_fronts(double p_dt) {
	gust_front_clock += p_dt;
	if (gust_fronts.is_empty()) {
		if (gust_fronts_published) {
			_publish_gust_fronts();
		}
		return;
	}
	bool spent = false;
	for (const GustFront &f : gust_fronts) {
		spent = spent || gust_front_clock - f.t0 > double(f.reach / f.speed + f.rise + 6.0f * f.decay);
	}
	if (spent) {
		Vector<GustFront> live;
		for (const GustFront &f : gust_fronts) {
			if (gust_front_clock - f.t0 <= double(f.reach / f.speed + f.rise + 6.0f * f.decay)) {
				live.push_back(f);
			}
		}
		gust_fronts = live;
	}
	_publish_gust_fronts();
}

// The four fronts nearest the camera to the shaders, three vec4 each: (origin x, z, direction x, z), (peak, half width,
// reach, speed), (rise, decay, depth, age). Set every physics frame while one lives (the age moves), zeros once after.
void WeatherMap3D::_publish_gust_fronts() {
	if (!publish_shader_globals || active != this) {
		return;
	}
	static const StringName names[4][3] = {
		{ "weather_gust_front_0a", "weather_gust_front_0b", "weather_gust_front_0c" },
		{ "weather_gust_front_1a", "weather_gust_front_1b", "weather_gust_front_1c" },
		{ "weather_gust_front_2a", "weather_gust_front_2b", "weather_gust_front_2c" },
		{ "weather_gust_front_3a", "weather_gust_front_3b", "weather_gust_front_3c" },
	};
	int pick[4] = { -1, -1, -1, -1 };
	float best[4] = { 1e30f, 1e30f, 1e30f, 1e30f };
	const Vector3 at = _follow_position();
	for (int i = 0; i < gust_fronts.size(); i++) {
		// Distance to the front's path (its line from the origin), so a long front passing the camera counts as near.
		const GustFront &f = gust_fronts[i];
		const Vector2 rel(at.x - f.origin.x, at.z - f.origin.z);
		const float along = CLAMP(rel.dot(f.direction), 0.0f, f.reach);
		float d = (rel - f.direction * along).length_squared();
		int k = i;
		for (int j = 0; j < 4; j++) {
			if (d < best[j]) {
				SWAP(d, best[j]);
				SWAP(k, pick[j]);
			}
		}
	}
	for (int i = 0; i < 4; i++) {
		Vector4 a, b, c;
		if (pick[i] >= 0) {
			const GustFront &f = gust_fronts[pick[i]];
			a = Vector4(f.origin.x, f.origin.z, f.direction.x, f.direction.y);
			b = Vector4(f.peak, f.half_width, f.reach, f.speed);
			c = Vector4(f.rise, f.decay, f.depth, float(gust_front_clock - f.t0));
		}
		_set_global(names[i][0], a, RSE::GLOBAL_VAR_TYPE_VEC4);
		_set_global(names[i][1], b, RSE::GLOBAL_VAR_TYPE_VEC4);
		_set_global(names[i][2], c, RSE::GLOBAL_VAR_TYPE_VEC4);
	}
	gust_fronts_published = !gust_fronts.is_empty();
}

void WeatherMap3D::get_wind_parts(Vector3 p_position, float p_height_above_ground, Vector3 &r_mean, Vector2 &r_along, float &r_sigma) const {
	const float z0 = MAX(cur_roughness, 1e-5f);
	const Vector2 xz(p_position.x, p_position.z);
	float t[4];
	terrain_wind.sample(xz, t);
	const bool terrain = terrain_wind_enabled && terrain_wind.valid;
	float h = _height_above_ground(p_position, p_height_above_ground, t);
	h = MAX(h, z0 * 1.5f);
	const Vector2 m10 = get_mean_wind_at(p_position, false);
	float f = 1.0f;
	if (shelter_enabled) {
		float cell[4];
		shelter.sample(xz, cell);
		f = WeatherShelter::factor(h, z0, cell);
	}
	const Vector2 m = m10 * (WeatherShelter::open_profile(h, z0) * f * _patch_at(xz, h));
	r_mean = Vector3(m.x, 0.0f, m.y);
	float gust_scale = 1.0f;
	if (terrain) {
		r_mean = WeatherTerrainWind::apply(t, m, h, terrain_wind.fade_length());
		gust_scale = m.length_squared() > 1e-8f ? Vector2(r_mean.x, r_mean.z).length() / m.length() : 1.0f;
	}
	const float zi = get_boundary_layer_now();
	if (wave_clouds && mountain_waves.derived && h > zi) {
		r_mean.y += get_mountain_wave_velocity_at(p_position) * Math::smoothstep(zi, zi + 300.0f, h);
	}
	r_mean += _vortex_wind_at(p_position, h);
	r_mean += _gust_front_wind_at(p_position, h);
	const float speed = m10.length();
	r_along = speed > 1e-3f ? m10 / speed : cur_wind_direction;
	r_sigma = speed < 1e-3f ? 0.0f : MAX(gust_intensity, 0.0f) * SIGMA_U_PER_USTAR * KARMAN / Math::log(10.0f / z0) * speed * Math::sqrt(f) * gust_scale;
}

void WeatherMap3D::get_gust_waves(LocalVector<Vector4> &r_waves) const {
	r_waves.resize(GUST_COUNT);
	for (int i = 0; i < GUST_COUNT; i++) {
		r_waves[i] = Vector4(gusts[i].k.x, gusts[i].k.y, gusts[i].amplitude, float(gusts[i].phase));
	}
}

void WeatherMap3D::_check_shelter_movers() {
	// A vehicle that drove off (or parked) moves its lee: rebake when one of the few-box obstacles moved by
	// more than half a metre, or left.
	static const StringName s_obstacles = "get_wind_obstacles";
	const Rect2 square = shelter.rect();
	for (const Pair<ObjectID, AABB> &m : shelter_movers) {
		Node *node = ObjectDB::get_instance<Node>(m.first);
		if (!node || !node->is_inside_tree() || !node->has_method(s_obstacles)) {
			shelter.dirty = true;
			return;
		}
		const Array boxes = node->call(s_obstacles, square);
		AABB all;
		for (int k = 0; k < boxes.size(); k++) {
			if (boxes[k].get_type() == Variant::AABB) {
				const AABB b = boxes[k];
				all = k == 0 ? b : all.merge(b);
			}
		}
		if (all.position.distance_to(m.second.position) > 0.5f || (all.size - m.second.size).length() > 0.5f) {
			shelter.dirty = true;
			return;
		}
	}
}

float WeatherMap3D::get_obstacle_height_at(Vector3 p_position) const {
	return shelter_enabled ? shelter.height_at(Vector2(p_position.x, p_position.z)) : 0.0f;
}

float WeatherMap3D::get_obstacle_lee_at(Vector3 p_position) const {
	if (!shelter_enabled) {
		return 1.0f;
	}
	float cell[4];
	shelter.sample(Vector2(p_position.x, p_position.z), cell);
	const float s = CLAMP(cell[2], 0.0f, 1.0f);
	const float heff = cell[3];
	if (s >= 1.0f || heff <= 0.05f) {
		return s;
	}
	// A surface raised over the ground (a snow drift) fills the lee: gone at 1.2 times the obstacle's height, a
	// drift at equilibrium (Tabler 1991).
	const float g = get_terrain_ground_at(p_position);
	const float z = p_position.y - (Math::is_finite(g) ? g : ground_height);
	return Math::lerp(s, 1.0f, Math::smoothstep(0.3f * heff, 1.2f * heff, z));
}

float WeatherMap3D::get_shelter_at(Vector3 p_position, float p_height_above_ground) const {
	if (!shelter_enabled) {
		return 1.0f;
	}
	const float h = p_height_above_ground >= 0.0f ? p_height_above_ground : p_position.y - ground_height;
	float cell[4];
	shelter.sample(Vector2(p_position.x, p_position.z), cell);
	return WeatherShelter::factor(MAX(h, 0.0f), cur_roughness, cell);
}

float WeatherMap3D::get_canopy_height_at(Vector3 p_position) const {
	float cell[4];
	shelter.sample(Vector2(p_position.x, p_position.z), cell);
	return MAX(cell[0], 0.0f);
}

float WeatherMap3D::get_canopy_closure_at(Vector3 p_position) const {
	// Sky closed by the canopy, from Cionco's attenuation coefficient taken as a leaf area index (both run
	// about 1 for open orchards to 4 for dense stands) through Beer's law with an extinction of 0.5
	// (spherical leaf angles, Monsi and Saeki 1953): about 0.4 for an orchard, 0.7 for a forest.
	float cell[4];
	shelter.sample(Vector2(p_position.x, p_position.z), cell);
	if (cell[0] <= 0.0f) {
		return 0.0f;
	}
	return CLAMP(1.0f - Math::exp(-0.5f * MAX(cell[1], 0.0f)), 0.0f, 1.0f);
}

// The cells' terrain heights when the map moves (they come from the terrain source, as the terrain wind's), the
// climate's factor then and every ten seconds of weather (a climate can be baked or replaced meanwhile).
void WeatherMap3D::_update_orography(double p_weather_dt) {
	const int n = resolution;
	if ((!orographic_rain && !cold_pools && !drainage_winds && !upslope_winds && !foehn_winds && !valley_winds) || !origin_valid || n <= 0) {
		return;
	}
	oro_age += p_weather_dt;
	const bool moved = oro_origin != origin_cell || cell_height.size() != n * n;
	if (!moved && oro_age < 10.0) {
		return;
	}
	oro_age = 0.0;
	const float cs = _cell_size();
	if (moved) {
		// Cells the old square already had keep their height; only the new edge is read (raycasts without a source).
		_find_terrain_source();
		const bool keep = cell_height.size() == n * n && oro_origin.x != INT32_MAX;
		const bool keep_pool = keep && cell_pool.size() == n * n;
		const bool keep_fog = keep && cell_valley_fog.size() == n * n;
		Vector<float> old = cell_height;
		Vector<float> old_pool = cell_pool;
		Vector<float> old_fog = cell_valley_fog;
		cell_valley_fog.resize(n * n);
		float *vf = cell_valley_fog.ptrw();
		cell_height.resize(n * n);
		cell_pool.resize(n * n);
		float *h = cell_height.ptrw();
		float *pl = cell_pool.ptrw();
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const int ox = origin_cell.x + x - oro_origin.x;
				const int oz = origin_cell.y + z - oro_origin.y;
				const bool inside = ox >= 0 && oz >= 0 && ox < n && oz < n;
				if (keep && inside) {
					h[z * n + x] = old[oz * n + ox];
				} else {
					h[z * n + x] = _terrain_height(Vector2((origin_cell.x + x + 0.5f) * cs, (origin_cell.y + z + 0.5f) * cs));
				}
				pl[z * n + x] = keep_pool && inside ? old_pool[oz * n + ox] : 0.0f;
				vf[z * n + x] = keep_fog && inside ? old_fog[oz * n + ox] : 0.0f;
			}
		}
		oro_origin = origin_cell;
		_update_pool_depths();
	} else {
		// Cells without a height (the terrain not loaded yet, or not found then) are read again.
		bool found = false;
		float *h = cell_height.ptrw();
		for (int i = 0; i < n * n; i++) {
			if (!Math::is_finite(h[i])) {
				if (!found) {
					_find_terrain_source();
					found = true;
				}
				h[i] = _terrain_height(Vector2((origin_cell.x + i % n + 0.5f) * cs, (origin_cell.y + i / n + 0.5f) * cs));
			}
		}
		if (found) {
			_update_pool_depths();
		}
	}
	if (!orographic_rain) {
		cell_oro.clear();
		return;
	}
	cell_oro.resize(n * n);
	float *o = cell_oro.ptrw();
	const float *h = cell_height.ptr();
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			const float y = Math::is_finite(h[i]) ? h[i] : ground_height;
			o[i] = WorldContracts::climate_precipitation_factor_at(Vector3((origin_cell.x + x + 0.5f) * cs, y, (origin_cell.y + z + 0.5f) * cs));
		}
	}
}

void WeatherMap3D::set_orographic_rain(bool p_enabled) {
	orographic_rain = p_enabled;
	oro_origin = Vector2i(INT32_MAX, INT32_MAX);
	if (!p_enabled) {
		cell_oro.clear();
		if (!cold_pools && !drainage_winds) {
			cell_height.clear();
		}
	}
}

// Cold air pools (Whiteman 2000; Lundquist, Pepin and Rochford 2008): on clear calm nights the air cooled at the
// ground drains downslope and collects in basins and valley floors, several degrees colder than the slopes above.
// Where it collects follows the topographic position index, the cell's height below the mean height round it
// (Lundquist et al. 2008 found TPI over a few hundred metres the best predictor of pooling): the pool's depth here.
void WeatherMap3D::_update_pool_depths() {
	const int n = resolution;
	cell_pool_depth.resize(n * n);
	float *d = cell_pool_depth.ptrw();
	cell_ridge.resize(n * n);
	float *rg = cell_ridge.ptrw();
	if ((!cold_pools && !upslope_winds && !valley_winds) || cell_height.size() != n * n) {
		cell_pool_depth.fill(0.0f);
		cell_ridge.fill(0.0f);
		cell_valley.clear();
		return;
	}
	// Summed-area tables of the known heights and their count, for the box mean.
	const float *h = cell_height.ptr();
	const int m = n + 1;
	LocalVector<double> sum;
	LocalVector<int> cnt;
	sum.resize(m * m);
	cnt.resize(m * m);
	for (int i = 0; i < m; i++) {
		sum[i] = 0.0;
		cnt[i] = 0;
		sum[i * m] = 0.0;
		cnt[i * m] = 0;
	}
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const float v = h[z * n + x];
			const bool ok = Math::is_finite(v);
			sum[(z + 1) * m + x + 1] = (ok ? v : 0.0) + sum[z * m + x + 1] + sum[(z + 1) * m + x] - sum[z * m + x];
			cnt[(z + 1) * m + x + 1] = (ok ? 1 : 0) + cnt[z * m + x + 1] + cnt[(z + 1) * m + x] - cnt[z * m + x];
		}
	}
	const int r = MAX(1, int(Math::ceil(COLD_POOL_RADIUS / _cell_size())));
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const float v = h[z * n + x];
			const int x0 = MAX(x - r, 0), x1 = MIN(x + r + 1, n), z0 = MAX(z - r, 0), z1 = MIN(z + r + 1, n);
			const int c = cnt[z1 * m + x1] - cnt[z0 * m + x1] - cnt[z1 * m + x0] + cnt[z0 * m + x0];
			if (!Math::is_finite(v) || c < 4) {
				d[z * n + x] = 0.0f;
				rg[z * n + x] = 0.0f;
				continue;
			}
			const double mean = (sum[z1 * m + x1] - sum[z0 * m + x1] - sum[z1 * m + x0] + sum[z0 * m + x0]) / c;
			d[z * n + x] = CLAMP(float(mean) - v, 0.0f, 200.0f);
			rg[z * n + x] = CLAMP(v - float(mean), 0.0f, 1000.0f);
		}
	}
	if (!cold_pools) {
		cell_pool_depth.fill(0.0f);
	}
	// The valleys (valley_winds): the depth below the mean over VALLEY_RADIUS, and the up-valley direction from the
	// mean's own gradient (the valley's sides cancel in it, its floor's rise toward the head stays).
	if (!valley_winds) {
		cell_valley.clear();
		return;
	}
	const int rv = MAX(2, int(Math::ceil(2000.0f / _cell_size())));
	LocalVector<float> mean2;
	mean2.resize(n * n);
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int x0 = MAX(x - rv, 0), x1 = MIN(x + rv + 1, n), z0 = MAX(z - rv, 0), z1 = MIN(z + rv + 1, n);
			const int c = cnt[z1 * m + x1] - cnt[z0 * m + x1] - cnt[z1 * m + x0] + cnt[z0 * m + x0];
			mean2[z * n + x] = c < 4 ? NAN : float((sum[z1 * m + x1] - sum[z0 * m + x1] - sum[z1 * m + x0] + sum[z0 * m + x0]) / c);
		}
	}
	cell_valley.resize(3 * n * n);
	float *vl = cell_valley.ptrw();
	const float cs = _cell_size();
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			float *o = vl + 3 * i;
			o[0] = o[1] = o[2] = 0.0f;
			const int xa = MAX(x - 1, 0), xb = MIN(x + 1, n - 1), za = MAX(z - 1, 0), zb = MIN(z + 1, n - 1);
			const float gx = (mean2[z * n + xb] - mean2[z * n + xa]) / (float(xb - xa) * cs);
			const float gz = (mean2[zb * n + x] - mean2[za * n + x]) / (float(zb - za) * cs);
			const float v = h[i];
			if (!Math::is_finite(gx + gz + v + mean2[i])) {
				continue;
			}
			const float g = Math::sqrt(gx * gx + gz * gz);
			const float depth = mean2[i] - v;
			if (depth <= 0.0f || g < 1e-5f) {
				continue;
			}
			o[0] = gx / g;
			o[1] = gz / g;
			o[2] = depth * Math::smoothstep(0.002f, 0.01f, g);
		}
	}
}

// Along-valley winds (docs/ideas/world-links.md, "Along-valley winds"; Whiteman 2000, ch. 10; Zardi and Whiteman
// 2013): a valley holds less air per area of sunlit or cooling ground than the plain beyond it (the topographic
// amplification factor), so it heats more by day and cools more at night, and the pressure difference along it
// drives a wind up the valley by day and down it at night, deeper (the valley's depth) and steadier than the slope
// flows, 3 to 5 m/s by afternoon. Its reversals lag the slope winds by a couple of hours. Here the forcing is the
// slope winds' own (sun, cloud, calm), relaxed over two hours, the night's two thirds of the day's; the speed grows
// with the valley's depth below the 2 km mean (30 to 180 m, some 50 to 300 m of true depth). It joins the cell's mean wind, so smoke, fog, rain and
// every wind reader carry it along the valley.
void WeatherMap3D::_update_valley_winds(float p_dt_h) {
	if (!valley_winds) {
		valley_level = 0.0f;
		return;
	}
	const float night = sun_known ? 1.0f - Math::smoothstep(0.0f, 0.1f, cur_sun_sine) : 0.0f;
	const float day = sun_known ? Math::smoothstep(0.1f, 0.35f, cur_sun_sine) : 0.0f;
	const float clear = 1.0f - Math::smoothstep(0.3f, 0.9f, cur_cloud_cover);
	const float calm = 1.0f - Math::smoothstep(3.0f, 8.0f, cur_wind_speed);
	const float target = (day * (1.0f - 0.7f * Math::smoothstep(0.4f, 0.95f, cur_cloud_cover)) - 0.67f * night * clear) * calm;
	if (p_dt_h > 0.0f) {
		// A strong wind aloft mixes the valley's own circulation out within half an hour.
		valley_level += (target - valley_level) * (1.0f - Math::exp(-p_dt_h / (2.0f - 1.5f * (1.0f - calm))));
	}
}

Vector2 WeatherMap3D::_valley_wind_at(const Vector2 &p_xz) const {
	const int n = resolution;
	if (!valley_winds || Math::abs(valley_level) < 0.01f || cell_valley.size() != 3 * n * n) {
		return Vector2();
	}
	const Vector2 dir(_sample(cell_valley, p_xz, 3, 0), _sample(cell_valley, p_xz, 3, 1));
	const float depth = _sample(cell_valley, p_xz, 3, 2);
	return dir * (4.5f * valley_level * Math::smoothstep(30.0f, 180.0f, depth)); // depth below the 2 km mean: about 0.6 of the valley's own
}

Vector3 WeatherMap3D::get_valley_wind_at(const Vector3 &p_position) const {
	const Vector2 w = _valley_wind_at(Vector2(p_position.x, p_position.z));
	return Vector3(w.x, 0.0f, w.y);
}

void WeatherMap3D::set_valley_winds(bool p_enabled) {
	valley_winds = p_enabled;
	if (!p_enabled) {
		valley_level = 0.0f;
		cell_valley.clear();
	} else {
		oro_origin = Vector2i(INT32_MAX, INT32_MAX);
	}
}

// The pools' temperature deficit, per cell: it builds toward its night's depth over a couple of hours and breaks up
// after sunrise, or as the wind or cloud mixes it out (Whiteman 2000: breakup 3-4 hours after sunrise in deep
// valleys, sooner in a wind). Clear calm nights cool a deep basin by up to cold_pool_strength below the free air.
// The boundary layer through the day (Stull 1988). By day the sun heats the ground and the convective mixed layer
// grows into the stable air above by encroachment with entrainment, dh/dt = (1 + 2A) w'theta' / (gamma h), A = 0.2
// (Tennekes 1973), gamma 5 K/km (the free atmosphere's potential temperature gradient); from about 100 m at dawn
// it reaches 1 to 2 km by mid-afternoon. At night the ground cools the air and the turbulent layer settles within an
// hour or so to the stable depth 0.4 sqrt(u* L / f) (Zilitinkevich 1972, Nieuwstadt 1981): 100 to 300 m on a clear
// calm night, deeper in wind or under cloud, at most the neutral 0.3 u* / f. The sensible heat comes from the net
// radiation the map already takes (FAO-56): the ground takes 10% of it by day and half by night (FAO-56 hourly
// G), and the rest splits by an evaporative fraction of 0.65 by day, about constant through the day over moist
// grass (Crago 1996); at night nearly all of it is sensible.
float WeatherMap3D::stable_boundary_layer_depth(float p_ustar, float p_heat_flux, float p_coriolis, float p_air_kelvin) {
	const float f = MAX(Math::abs(p_coriolis), 2.5e-5f);
	const float ustar = MAX(p_ustar, 0.01f);
	const float neutral = 0.3f * ustar / f;
	const float wt = -MIN(p_heat_flux, 0.0f) / 1206.0f; // K m/s, downward
	if (wt < 1e-5f) {
		return CLAMP(neutral, 50.0f, 3000.0f);
	}
	const float L = ustar * ustar * ustar * p_air_kelvin / (KARMAN * 9.81f * wt);
	return CLAMP(MIN(0.4f * Math::sqrt(ustar * L / f), neutral), 50.0f, 3000.0f);
}

// Snow buries the ground's roughness: grass, stubble and stones (z0 about a tenth of their height, so about 10 z0
// tall) disappear under it and the surface the wind sees is the snow's own, z0 about 0.1 to 1 mm (Andreas 1987;
// Brock, Willis and Sharp 2006), 0.5 mm here as the snow module takes it. Blended in log z0 by how deep the snow
// at the followed point lies against those elements' height (WorldSnow.depth_at); never rougher than the ground.
float WeatherMap3D::snow_roughness(float p_ground_z0, float p_snow_depth) {
	const float snow_z0 = 0.0005f;
	const float z0 = MAX(p_ground_z0, 1e-5f);
	if (z0 <= snow_z0 || p_snow_depth <= 0.0f) {
		return z0;
	}
	const float buried = CLAMP(p_snow_depth / (10.0f * z0), 0.0f, 1.0f);
	return Math::exp(Math::lerp(Math::log(z0), Math::log(snow_z0), buried));
}

void WeatherMap3D::_update_roughness() {
	float depth = 0.0f;
	const WorldSnow *snow = WorldContracts::snow();
	if (snow_roughness_enabled && snow && snow->has_provider()) {
		depth = MAX(snow->depth_at(_follow_position()), 0.0f);
	}
	cur_roughness = snow_roughness(roughness_length, depth);
}

void WeatherMap3D::_update_boundary_layer(double p_weather_dt) {
	const float dt = float(MAX(p_weather_dt, 0.0));
	if (!boundary_layer_diurnal || !sun_known || dt <= 0.0f) {
		cur_boundary_layer = boundary_layer_height;
		cur_surface_heat_flux = 0.0f;
		return;
	}
	CellPass c;
	c.air_temperature = cur_air_temperature;
	c.air_humidity = cur_air_humidity;
	c.shortwave_clear = 0.75f * 1361.0f * cur_sun_sine;
	c.use_shadow = false;
	const float rn = _net_radiation(c, _follow_position(), cur_cloud_cover);
	const float h = rn > 0.0f ? 0.35f * 0.9f * rn : 0.5f * rn;
	cur_surface_heat_flux = h;
	float latitude = 45.0f;
	if (const Node *clock = _sky_clock_node()) {
		latitude = float(clock->get("latitude"));
	}
	const float f = 2.0f * 7.292e-5f * Math::sin(Math::deg_to_rad(latitude));
	const float ustar = KARMAN * MAX(cur_wind_speed, 0.5f) / Math::log(10.0f / MAX(cur_roughness, 1e-5f));
	const float stable = stable_boundary_layer_depth(ustar, h, f, cur_air_temperature + 273.15f);
	float zi = cur_boundary_layer;
	if (h > 0.0f) {
		// Encroachment in steps of at most a minute (h^2 grows linearly at a steady flux).
		const float rate = 2.0f * 1.4f * (h / 1206.0f) / 0.005f; // d(h^2)/dt, m2/s
		zi = Math::sqrt(zi * zi + rate * dt);
		zi = MAX(zi, stable);
	} else {
		// The turbulence decays and the layer settles toward its stable depth over about an hour.
		zi = stable + (zi - stable) * Math::exp(-dt / 3600.0f);
	}
	cur_boundary_layer = CLAMP(zi, 50.0f, 3000.0f);
}

void WeatherMap3D::_update_cold_pools(double p_weather_dt) {
	const int n = resolution;
	if (!cold_pools || cell_pool.size() != n * n || cell_pool_depth.size() != n * n) {
		return;
	}
	const float dt_h = float(MAX(p_weather_dt, 0.0)) / 3600.0f;
	if (dt_h <= 0.0f) {
		return;
	}
	const float night = sun_known ? 1.0f - Math::smoothstep(0.0f, 0.1f, cur_sun_sine) : 0.0f;
	const float clear = 1.0f - Math::smoothstep(0.3f, 0.9f, cur_cloud_cover);
	const float calm = 1.0f - Math::smoothstep(1.5f, 5.0f, cur_wind_speed);
	const float forcing = night * clear * calm;
	const float form = 1.0f - Math::exp(-dt_h / 2.0f);
	const float breakup = 1.0f - Math::exp(-dt_h * (1.0f + cur_wind_speed / 3.0f) / 1.5f);
	float *pl = cell_pool.ptrw();
	const float *d = cell_pool_depth.ptr();
	for (int i = 0; i < n * n; i++) {
		const float target = cold_pool_strength * forcing * Math::smoothstep(5.0f, 60.0f, d[i]);
		pl[i] += (target - pl[i]) * (target > pl[i] ? form : breakup);
	}
}

// Sea and lake breezes (docs/ideas/world-links.md, "Sea breezes"): by day the land warms past the water and a
// shallow onshore wind sets in a few hours after sunrise, reaching 10 to 40 km inland; at night a weaker land breeze
// blows off the shore (Simpson 1994; Miller et al. 2003). Its speed scales as the gravity current's,
// U = 0.4 sqrt(g dT h / T) over a 500 m breeze layer (Steyn 2003): about 3.7 m/s for 5 K. The land breeze is about half
// (a shallower, weaker contrast). A strong ambient wind sweeps it away (Biggs and Graves 1962's lake breeze index):
// faded from 4 to 10 m/s. The way onshore from the lake-effect square's water mask, blurred over about 25 km (two
// box passes of 13 cells), reaching some 20 km inland as the blur fades.
void WeatherMap3D::_derive_breeze() {
	const WeatherLakeEffect &le = lake_effect;
	const int n = le.resolution;
	breeze_field.clear();
	breeze_n = 0;
	if (!le.water_valid || !le.any_water || le.water.size() != n * n) {
		return;
	}
	Vector<float> b = le.water;
	Vector<float> t;
	t.resize(n * n);
	const int r = 6;
	for (int pass = 0; pass < 2; pass++) {
		for (int axis = 0; axis < 2; axis++) {
			const float *src = b.ptr();
			float *dst = t.ptrw();
			for (int z = 0; z < n; z++) {
				for (int x = 0; x < n; x++) {
					float sum = 0.0f;
					for (int k = -r; k <= r; k++) {
						const int xx = axis == 0 ? CLAMP(x + k, 0, n - 1) : x;
						const int zz = axis == 1 ? CLAMP(z + k, 0, n - 1) : z;
						sum += src[zz * n + xx];
					}
					dst[z * n + x] = sum / float(2 * r + 1);
				}
			}
			b = t;
		}
	}
	breeze_field.resize(n * n * 3);
	float *f = breeze_field.ptrw();
	const float *bb = b.ptr();
	const float cs = le.cell_size();
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			const float gx = (bb[z * n + MIN(x + 1, n - 1)] - bb[z * n + MAX(x - 1, 0)]) / (float(MIN(x + 1, n - 1) - MAX(x - 1, 0)) * cs);
			const float gz = (bb[MIN(z + 1, n - 1) * n + x] - bb[MAX(z - 1, 0) * n + x]) / (float(MIN(z + 1, n - 1) - MAX(z - 1, 0)) * cs);
			const float gl = Math::sqrt(gx * gx + gz * gz);
			float *o = &f[i * 3];
			o[0] = o[1] = o[2] = 0.0f;
			if (gl < 1e-8f) {
				continue;
			}
			o[0] = -gx / gl;
			o[1] = -gz / gl;
			// Strongest across the shore, reaching inland and offshore as the blurred water fades.
			o[2] = Math::smoothstep(0.005f, 0.15f, bb[i]) * (1.0f - Math::smoothstep(0.8f, 0.98f, bb[i]));
		}
	}
	breeze_corner = le.rect().position;
	breeze_cell = cs;
	breeze_n = n;
}

void WeatherMap3D::_update_breeze(float p_dt_h) {
	if (!sea_breezes || breeze_n <= 0) {
		breeze_speed = 0.0f;
		return;
	}
	const float dt = cur_air_temperature - get_water_temperature();
	const float tk = cur_air_temperature + 273.15f;
	float u = 0.4f * Math::sqrt(9.81f * Math::abs(dt) * 500.0f / tk);
	u = MIN(u, 6.0f) * (dt >= 0.0f ? 1.0f : -0.5f);
	u *= 1.0f - Math::smoothstep(4.0f, 10.0f, cur_wind_speed);
	if (p_dt_h > 0.0f) {
		breeze_speed += (u - breeze_speed) * (1.0f - Math::exp(-p_dt_h / 1.0f));
	}
}

Vector2 WeatherMap3D::_breeze_at(Vector2 p_xz) const {
	const int n = breeze_n;
	if (n <= 0 || breeze_field.size() != n * n * 3) {
		return Vector2();
	}
	const float fx = (p_xz.x - breeze_corner.x) / breeze_cell - 0.5f;
	const float fz = (p_xz.y - breeze_corner.y) / breeze_cell - 0.5f;
	const int x0 = CLAMP(int(Math::floor(fx)), 0, n - 1), z0 = CLAMP(int(Math::floor(fz)), 0, n - 1);
	const int x1 = MIN(x0 + 1, n - 1), z1 = MIN(z0 + 1, n - 1);
	const float tx = CLAMP(fx - x0, 0.0f, 1.0f), tz = CLAMP(fz - z0, 0.0f, 1.0f);
	const float *f = breeze_field.ptr();
	auto v = [&](int x, int z) { const float *o = &f[(z * n + x) * 3]; return Vector2(o[0], o[1]) * o[2]; };
	return v(x0, z0).lerp(v(x1, z0), tx).lerp(v(x0, z1).lerp(v(x1, z1), tx), tz);
}

Vector2 WeatherMap3D::get_sea_breeze_at(Vector3 p_position) const {
	return breeze_speed != 0.0f ? _breeze_at(Vector2(p_position.x, p_position.z)) * breeze_speed : Vector2();
}

void WeatherMap3D::set_sea_breezes(bool p_enabled) {
	sea_breezes = p_enabled;
	if (!p_enabled) {
		breeze_speed = 0.0f;
	}
}

// Night drainage winds (docs/ideas/world-links.md, "Drainage winds"): on a clear calm night the air cooled against a
// slope is denser than the air beside it at the same height and runs down the fall line in a shallow jet, the flow
// that fills the cold pools (Prandtl 1942; Mahrt 1982; Whiteman 2000, ch. 13). Prandtl's steady slope flow in a
// stable layer (lapse of potential temperature gamma, eddy diffusivity K): u(z) = C exp(-z / l) sin(z / l), its
// peak 0.32 C at z = (pi / 4) l, with C = dT sqrt(g / (T gamma)) for a surface deficit dT, independent of the slope,
// and l = sqrt(2 K / (N sin a)) (N^2 = g gamma / T). Here dT is the cell's radiative cooling (the surface under the
// air), gamma 0.03 K/m, K 0.2 m2/s: about 1.7 m/s at 4 to 8 m up for a 5 K deficit, as measured on slopes of 5 to
// 25 degrees (Horst and Doran 1986). It builds over half an hour as the night cools (and falls away as fast at
// sunrise or in a wind); flat ground and slopes under about 2 degrees carry none.
// By day the same balance runs the other way (upslope_winds; docs/ideas/world-links.md, "Upslope winds"): the sunlit
// slope heats the air against it, which rises up the fall line, deeper (the convective layer mixes it: K 2 m2/s) and
// a couple of m/s by midday (Whiteman 2000, ch. 13; Banta 1990). The air's own excess is a share of the surface's
// (a quarter of the radiative surface excess, at most 5 K).
void WeatherMap3D::_update_drainage(float p_dt_h) {
	const int n = resolution;
	if ((!drainage_winds && !upslope_winds) || cell_height.size() != n * n || cell_cooling.size() != n * n) {
		cell_drain.clear();
		drain_level = 0.0f;
		upslope_level = 0.0f;
		return;
	}
	const float night = sun_known ? 1.0f - Math::smoothstep(0.0f, 0.1f, cur_sun_sine) : 0.0f;
	const float clear = 1.0f - Math::smoothstep(0.3f, 0.9f, cur_cloud_cover);
	const float calm = 1.0f - Math::smoothstep(2.0f, 6.0f, cur_wind_speed);
	const float day = sun_known ? Math::smoothstep(0.1f, 0.35f, cur_sun_sine) : 0.0f;
	if (p_dt_h > 0.0f) {
		drain_level += ((drainage_winds ? night * clear * calm : 0.0f) - drain_level) * (1.0f - Math::exp(-p_dt_h / 0.5f));
		upslope_level += ((upslope_winds ? day * (1.0f - 0.7f * Math::smoothstep(0.4f, 0.95f, cur_cloud_cover)) * calm : 0.0f) - upslope_level) * (1.0f - Math::exp(-p_dt_h / 1.0f));
	}
	if (drain_level < 0.01f && upslope_level < 0.01f) {
		cell_drain.clear();
		return;
	}
	cell_drain.resize(n * n * 3);
	float *d = cell_drain.ptrw();
	const float *h = cell_height.ptr();
	const float *cool = cell_cooling.ptr();
	const float cs = _cell_size();
	const float tk = cur_air_temperature + 273.15f;
	const float gamma = 0.03f;
	const float nb = Math::sqrt(9.81f * gamma / tk);
	const float c_per_k = Math::sqrt(9.81f / (tk * gamma));
	// The slope of each cell only changes with the heights (the map moved, or a height came in): taken once, not
	// every frame.
	if (drain_geom_cs != cs || drain_geom_height.size() != uint32_t(n * n) || memcmp(drain_geom_height.ptr(), h, sizeof(float) * n * n) != 0) {
		drain_geom_cs = cs;
		drain_geom_height.resize(n * n);
		memcpy(drain_geom_height.ptr(), h, sizeof(float) * n * n);
		drain_geom.resize(n * n * 4);
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				float *gm = &drain_geom[(z * n + x) * 4];
				const float hx0 = h[z * n + MAX(x - 1, 0)], hx1 = h[z * n + MIN(x + 1, n - 1)];
				const float hz0 = h[MAX(z - 1, 0) * n + x], hz1 = h[MIN(z + 1, n - 1) * n + x];
				gm[0] = gm[1] = gm[2] = gm[3] = 0.0f;
				if (!Math::is_finite(hx0 + hx1 + hz0 + hz1)) {
					continue; // smoothstep 0: no flow
				}
				const Vector2 grad((hx1 - hx0) / (float(MIN(x + 1, n - 1) - MAX(x - 1, 0)) * cs), (hz1 - hz0) / (float(MIN(z + 1, n - 1) - MAX(z - 1, 0)) * cs));
				const float tn = grad.length();
				const float sin_a = tn / Math::sqrt(1.0f + tn * tn);
				gm[3] = Math::smoothstep(0.03f, 0.08f, sin_a);
				if (gm[3] != 0.0f) {
					const Vector2 down = -grad / tn;
					gm[0] = down.x;
					gm[1] = down.y;
					gm[2] = sin_a;
				}
			}
		}
	}
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			const float *gm = &drain_geom[i * 4];
			float *o = &d[i * 3];
			o[0] = o[1] = 0.0f;
			o[2] = 5.0f;
			if (gm[3] == 0.0f) {
				continue;
			}
			const float sin_a = gm[2];
			const float cold = MAX(-cool[i], 0.0f) * drain_level;
			const float warm = MIN(0.25f * MAX(cool[i], 0.0f), 5.0f) * upslope_level;
			const float peak = 0.322f * (cold - warm) * c_per_k * gm[3]; // < 0: upslope
			if (peak == 0.0f) {
				continue;
			}
			const Vector2 down(gm[0], gm[1]);
			o[0] = down.x * peak;
			o[1] = down.y * peak;
			const float k = peak > 0.0f ? 0.2f : 2.0f;
			o[2] = CLAMP(0.785f * Math::sqrt(2.0f * k / (nb * sin_a)), 2.0f, 80.0f);
		}
	}
}

Vector3 WeatherMap3D::_drainage_wind_at(const Vector3 &p_position, float p_height) const {
	const int n = resolution;
	if (cell_drain.size() != n * n * 3) {
		return Vector3();
	}
	const Vector2 xz(p_position.x, p_position.z);
	const float zj = MAX(_sample(cell_drain, xz, 3, 2), 1.0f);
	const float l = zj / 0.785f;
	const float eta = MAX(p_height, 0.0f) / l;
	if (eta >= float(Math::PI)) {
		return Vector3();
	}
	const float shape = Math::exp(-eta) * Math::sin(eta) / 0.322f;
	return Vector3(_sample(cell_drain, xz, 3, 0), 0.0f, _sample(cell_drain, xz, 3, 1)) * shape;
}

Vector3 WeatherMap3D::get_drainage_wind_at(Vector3 p_position, float p_height_above_ground) const {
	float t[4];
	terrain_wind.sample(Vector2(p_position.x, p_position.z), t);
	return _drainage_wind_at(p_position, _height_above_ground(p_position, p_height_above_ground, t));
}

// Cumulus over the ridges (docs/ideas/world-links.md, "Upslope winds"): where the day's upslope winds from both
// flanks meet over a crest the air goes up and, once the convective layer reaches the condensation level, the first
// cumulus of the day forms over the peaks and ridges, an hour or two before the flat land's (Banta 1990; Whiteman
// 2000). Up to three, on the most prominent crests in the map (their height over the mean within 600 m, 60 m and
// more, 3 km apart), eased in over half an hour while the upslope flow runs and the air is moist enough (the
// condensation level under about 2.5 km over the crest), as fair-weather cumulus (cover 0.6, no rain).
void WeatherMap3D::_update_ridge_clouds(double p_dt) {
	const int n = resolution;
	LocalVector<Vector3> crests; // x, z, prominence
	const float lcl = MAX(125.0f * (cur_air_temperature - get_air_dew_point()), 50.0f);
	const float moist = 1.0f - Math::smoothstep(1500.0f, 2500.0f, lcl);
	const float drive = upslope_winds ? upslope_level * moist : 0.0f;
	if (drive > 0.05f && cell_ridge.size() == n * n && cell_height.size() == n * n) {
		const float cs = _cell_size();
		for (int k = 0; k < 3; k++) {
			int best = -1;
			float bv = 60.0f;
			for (int i = 0; i < n * n; i++) {
				if (cell_ridge[i] <= bv) {
					continue;
				}
				const Vector2 p((origin_cell.x + i % n + 0.5f) * cs, (origin_cell.y + i / n + 0.5f) * cs);
				bool near = false;
				for (const Vector3 &c : crests) {
					near = near || Vector2(c.x, c.y).distance_to(p) < 3000.0f;
				}
				if (!near) {
					best = i;
					bv = cell_ridge[i];
				}
			}
			if (best < 0) {
				break;
			}
			crests.push_back(Vector3((origin_cell.x + best % n + 0.5f) * cs, (origin_cell.y + best / n + 0.5f) * cs, cell_ridge[best]));
		}
	}
	for (int i = 0; i < storms.size(); i++) {
		if (storms[i].ridge) {
			storms.write[i].fade_target = 0.0f;
		}
	}
	for (const Vector3 &c : crests) {
		const Vector2 at(c.x, c.y);
		int found = -1;
		for (int i = 0; i < storms.size(); i++) {
			if (storms[i].ridge && storms[i].position.distance_to(at) < 1500.0f) {
				found = i;
				break;
			}
		}
		if (found < 0) {
			Storm s;
			s.id = next_storm_id++;
			s.ridge = true;
			s.deep = 0.0f;
			s.type = SHOWER_TYPE; // a cumulus, as tall as a congestus at most (it was raised to a cumulonimbus' 0.9)
			s.fade = 0.0f;
			s.lifetime = 0.0f;
			s.rain_rate = 0.0f;
			s.outflow = 0.0f;
			s.position = at;
			storms.push_back(s);
			found = storms.size() - 1;
		}
		Storm &s = storms.write[found];
		s.position = at;
		const float g = _sample(cell_height, at);
		s.radius = CLAMP(2.0f * c.z, 400.0f, 1500.0f);
		s.cloud_cover = 0.6f;
		s.cloud_base = MAX(cloud_base_height, (Math::is_finite(g) ? g : ground_height) + 0.5f * lcl);
		s.fade_target = MIN(drive * Math::smoothstep(60.0f, 200.0f, float(c.z)) * 1.5f, 1.0f);
	}
	for (int i = storms.size() - 1; i >= 0; i--) {
		Storm &s = storms.write[i];
		if (!s.ridge) {
			continue;
		}
		const float tau = s.fade_target > s.fade ? 1800.0f : 1200.0f;
		s.fade += (s.fade_target - s.fade) * (1.0f - Math::exp(-float(MAX(p_dt, 0.0)) / tau));
		if (s.fade_target <= 0.0f && s.fade < 0.02f) {
			storms.remove_at(i);
		}
	}
}

int WeatherMap3D::get_ridge_cloud_count() const {
	int c = 0;
	for (const Storm &s : storms) {
		c += s.ridge && s.fade > 0.05f ? 1 : 0;
	}
	return c;
}

// Late frost on new leaves (Augspurger 2009; Vitasse, Lenz and Koerner 2014): after budburst the unfolding leaves
// lose the buds' hardiness and are killed by air frosts of about -2 to -4 C, which a clear night brings first to the
// cold pools in hollows. Each cell keeps its worst recent spring frost: how hard it was, and how far the season's
// forcing (the budburst clock, K days above 5 C at the cell's height) had run that night, so a reader can tell
// which species were in young leaf then (TreeGenerator: the early ones browned, the late ones still in bud).
void WeatherMap3D::_update_leaf_frost() {
	const int n = resolution;
	if (!late_frost) {
		cell_leaf_frost.clear();
		return;
	}
	if (cell_leaf_frost.size() != 3 * n * n) {
		cell_leaf_frost.resize(3 * n * n);
		cell_leaf_frost.fill(0.0f);
	}
	const int day = get_day_of_year();
	const float t0 = cur_air_temperature;
	if (day < 32 || day > 200 || t0 > 6.0f) { // spring only; no cell can reach -1.5 C from a 6 C night
		return;
	}
	const float now_day = float(weather_time / 86400.0);
	const bool heights = cell_height.size() == n * n;
	const bool pools = cold_pools && cell_pool.size() == n * n;
	const WeatherSeason::Climate cl = _season_climate();
	// The forcing by height, in 25 m bands, worked out only for the bands a frost reaches.
	HashMap<int, float> forcing_at;
	float *lf = cell_leaf_frost.ptrw();
	for (int i = 0; i < n * n; i++) {
		const float g = heights && Math::is_finite(cell_height[i]) ? cell_height[i] : ground_height;
		const float t = t0 - 0.0065f * (g - ground_height) - (pools ? cell_pool[i] : 0.0f);
		const float sev = Math::smoothstep(-1.5f, -4.5f, t);
		if (sev <= 0.0f) {
			continue;
		}
		float *e = lf + 3 * i;
		const float age = now_day - e[2];
		const float held = e[0] * (1.0f - Math::smoothstep(21.0f, 42.0f, age));
		if (sev <= held && !(age < 0.5f && sev > e[0])) {
			continue;
		}
		const int band = int(Math::floor(g / 25.0f));
		float *f = forcing_at.getptr(band);
		if (f == nullptr) {
			f = &forcing_at.insert(band, WeatherSeason::compute(cl, (band + 0.5f) * 25.0f, day, season_anomaly).forcing)->value;
		}
		if (age < 0.5f && e[0] > 0.0f) {
			e[0] = MAX(e[0], sev); // the same night, colder
		} else {
			e[0] = sev;
			e[2] = now_day;
		}
		e[1] = *f;
	}
}

Vector3 WeatherMap3D::get_leaf_frost_at(const Vector3 &p_position) const {
	const int n = resolution;
	if (!late_frost || cell_leaf_frost.size() != 3 * n * n) {
		return Vector3(0.0f, 0.0f, -1.0f);
	}
	const Vector2 xz(p_position.x, p_position.z);
	const float sev = _sample(cell_leaf_frost, xz, 3, 0);
	if (sev <= 0.01f) {
		return Vector3(0.0f, 0.0f, -1.0f);
	}
	// The nearest cell's event: forcing and date do not blend between nights.
	const float cs = _cell_size();
	const int x = CLAMP(int(Math::floor(p_position.x / cs)) - origin_cell.x, 0, n - 1);
	const int z = CLAMP(int(Math::floor(p_position.z / cs)) - origin_cell.y, 0, n - 1);
	const float *e = cell_leaf_frost.ptr() + 3 * (z * n + x);
	if (e[0] <= 0.0f) {
		return Vector3(0.0f, 0.0f, -1.0f);
	}
	return Vector3(sev, e[1], MAX(float(weather_time / 86400.0) - e[2], 0.0f));
}

void WeatherMap3D::set_late_frost(bool p_enabled) {
	late_frost = p_enabled;
	if (!p_enabled) {
		cell_leaf_frost.clear();
	}
}

// Foehn (docs/ideas/world-links.md, "Foehn winds"): a wind across a range comes down its lee warm and dry. Two parts
// (Elvidge and Renfrew 2016; Wuersch and Sprenger 2015): air drawn down from crest level warms at the dry rate,
// 9.8 K/km, through an environment cooling at about 6.5 (isentropic drawdown, the "dry" foehn); and where the
// windward rise lifts the air past its condensation level and rains the water out, the latent heat it kept going up
// at the moist rate (about 4 to 6 K/km) is not paid back coming down (the thermodynamic foehn), and its dew point
// is the crest's. Per cell: the highest ground up to 20 km upwind (the crest) and the lowest before it (the foot);
// the lee's warming and dew point change against the free air at the cell's height, faded with the wind across
// the crest (from 5 to 12 m/s), the descent (150 to 500 m) and 30 km past the crest. The cloud gap opens where the
// moist foehn dries the air.
// BERLENGA_WEATHER_REFERENCE=1 in the environment: the spin-up's shortcuts off (crests found every step, the valley fog's
// basin searched serially every step), so a bench can check they land on the same state (issue 431).
bool weather_reference_paths() {
	static const bool on = OS::get_singleton() && OS::get_singleton()->has_environment("BERLENGA_WEATHER_REFERENCE");
	return on;
}

// One row of the foehn's upwind march: from each cell's centre along the wind's source to the highest terrain within
// reach (the crest), its distance and the lowest ground on the way after it (the windward foot).
struct FoehnCrestJob {
	const float *h = nullptr;
	float *out = nullptr;
	int n = 0;
	int steps = 0;
	float cs = 0.0f;
	Vector2 up;

	void row(uint32_t p_z, void *) {
		const int z = int(p_z);
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			const float g = h[i];
			float crest = g, crest_d = 0.0f, foot = g;
			if (Math::is_finite(g)) {
				for (int s = 1; s <= steps; s++) {
					const Vector2 p_cell = Vector2(x + 0.5f, z + 0.5f) + up * float(s);
					const int cx = int(Math::floor(p_cell.x)), cz = int(Math::floor(p_cell.y));
					if (cx < 0 || cz < 0 || cx >= n || cz >= n) {
						break;
					}
					const float v = h[cz * n + cx];
					if (!Math::is_finite(v)) {
						break;
					}
					if (v > crest) {
						crest = v;
						crest_d = s * cs;
						foot = v;
					}
					foot = MIN(foot, v);
				}
			}
			out[i * 3 + 0] = crest;
			out[i * 3 + 1] = crest_d;
			out[i * 3 + 2] = foot;
		}
	}
};

void WeatherMap3D::_update_foehn(float p_dt_h) {
	const int n = resolution;
	if (!foehn_winds || cell_height.size() != n * n) {
		cell_foehn.clear();
		return;
	}
	if (cell_foehn.size() != 3 * n * n) {
		cell_foehn.resize(3 * n * n);
		cell_foehn.fill(0.0f);
	}
	const float cs = _cell_size();
	const float u_crest = cur_wind_speed * 1.5f; // the 10 m wind to about crest height (log law over a rough range)
	const float wind_w = Math::smoothstep(5.0f, 12.0f, u_crest);
	const float t0 = cur_air_temperature;
	const float td0 = get_air_dew_point();
	const float k = p_dt_h > 0.0f ? 1.0f - Math::exp(-p_dt_h / 1.0f) : 1.0f;
	const float *h = cell_height.ptr();
	float *f = cell_foehn.ptrw();
	const Vector2 up = -cur_wind_direction.normalized();
	const int steps = MAX(1, MIN(int(20000.0f / cs), 2 * n));
	// The march upwind to the crest reads only the terrain and the wind's direction: kept while neither changes (the
	// same arithmetic, so the same values), in parallel rows when either does.
	if (wind_w > 0.0f) {
		const Vector3 march(up.x, up.y, float(steps));
		const bool same = foehn_crest.size() == uint32_t(3 * n * n) && foehn_crest_heights.size() == n * n && march == foehn_crest_march && cs == foehn_crest_cell &&
				memcmp(foehn_crest_heights.ptr(), h, sizeof(float) * n * n) == 0;
		if (!same || weather_reference_paths()) {
			foehn_crest.resize(3 * n * n);
			FoehnCrestJob job{ h, foehn_crest.ptr(), n, steps, cs, up };
			const WorkerThreadPool::GroupID task = WorkerThreadPool::get_singleton()->add_template_group_task(&job, &FoehnCrestJob::row, (void *)nullptr, n, -1, true, String("WeatherMap3D foehn crests"));
			WorkerThreadPool::get_singleton()->wait_for_group_task_completion(task);
			foehn_crest_heights = cell_height;
			foehn_crest_march = march;
			foehn_crest_cell = cs;
			// The crest's reach over the cell depends on the crest alone: taken once with it, not every update.
			foehn_reach.resize(2 * n * n);
			for (int i = 0; i < n * n; i++) {
				const float descent = foehn_crest[i * 3 + 0] - h[i];
				foehn_reach[i * 2 + 0] = Math::smoothstep(150.0f, 500.0f, descent);
				foehn_reach[i * 2 + 1] = Math::exp(-foehn_crest[i * 3 + 1] / 30000.0f);
			}
		}
	}
	const float *fc = foehn_crest.ptr();
	const float *fr = foehn_reach.ptr();
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			float dT = 0.0f, dTd = 0.0f, gap = 0.0f;
			const float g = h[i];
			if (wind_w > 0.0f && Math::is_finite(g)) {
				const float crest = fc[i * 3 + 0], foot = fc[i * 3 + 2];
				const float descent = crest - g;
				const float w = wind_w * fr[i * 2 + 0] * fr[i * 2 + 1];
				if (w > 0.0f) {
					// Dry drawdown: the crest level's free air brought down at the dry rate.
					const float dry = (0.0098f - 0.0065f) * descent;
					// Moist: a parcel from the windward foot, dry to its condensation level, moist above, all rained out.
					const float t_foot = t0 - 0.0065f * (foot - ground_height);
					const float td_foot = td0 - 0.0018f * (foot - ground_height);
					const float lcl = 125.0f * MAX(t_foot - td_foot, 0.0f);
					const float rise = crest - foot;
					float t_crest = t_foot - 0.0098f * MIN(rise, lcl);
					float td_crest = td_foot - 0.0018f * MIN(rise, lcl);
					float moist_share = 0.0f;
					if (rise > lcl) {
						// The moist adiabat (AMS glossary) at about 850 hPa, from the condensation level's temperature.
						const float tc = t_crest;
						const float es = saturation_vapour_pressure(tc);
						const float r = 0.622f * es / MAX(850.0f - es, 1.0f);
						const float tk = tc + 273.15f;
						const float gs = 9.81f * (1.0f + 2.501e6f * r / (287.0f * tk)) / (1004.0f + 2.501e6f * 2.501e6f * r * 0.622f / (287.0f * tk * tk));
						t_crest -= gs * (rise - lcl);
						td_crest = t_crest;
						moist_share = Math::smoothstep(0.0f, 500.0f, rise - lcl) * Math::smoothstep(0.7f, 0.9f, cur_air_humidity);
					}
					const float t_lee = t_crest + 0.0098f * descent;
					const float td_lee = td_crest + 0.0018f * descent;
					const float t_env = t0 - 0.0065f * (g - ground_height);
					const float td_env = td0 - 0.0018f * (g - ground_height);
					const float moist = MAX(t_lee - t_env, dry);
					dT = w * Math::lerp(dry, moist, moist_share);
					dTd = w * Math::lerp(0.0f, MIN(td_lee - td_env, 0.0f), moist_share);
					gap = w * moist_share * 0.8f;
				}
			}
			float *o = f + 3 * i;
			o[0] += (dT - o[0]) * k;
			o[1] += (dTd - o[1]) * k;
			o[2] += (gap - o[2]) * k;
		}
	}
}

Vector3 WeatherMap3D::_foehn_at(const Vector2 &p_xz) const {
	const int n = resolution;
	if (cell_foehn.size() != 3 * n * n) {
		return Vector3();
	}
	return Vector3(_sample(cell_foehn, p_xz, 3, 0), _sample(cell_foehn, p_xz, 3, 1), _sample(cell_foehn, p_xz, 3, 2));
}

Vector3 WeatherMap3D::get_foehn_at(const Vector3 &p_position) const {
	return foehn_winds ? _foehn_at(Vector2(p_position.x, p_position.z)) : Vector3();
}

void WeatherMap3D::set_foehn_winds(bool p_enabled) {
	foehn_winds = p_enabled;
	if (!p_enabled) {
		cell_foehn.clear();
	} else if (cell_height.is_empty()) {
		oro_origin = Vector2i(INT32_MAX, INT32_MAX);
	}
}

void WeatherMap3D::set_upslope_winds(bool p_enabled) {
	upslope_winds = p_enabled;
	if (!p_enabled) {
		upslope_level = 0.0f;
	}
}

void WeatherMap3D::set_drainage_winds(bool p_enabled) {
	drainage_winds = p_enabled;
	if (p_enabled && cell_height.size() != resolution * resolution) {
		oro_origin = Vector2i(INT32_MAX, INT32_MAX); // read the heights (a re-read would also reset the cold pools)
	}
	if (!p_enabled) {
		cell_drain.clear();
		drain_level = 0.0f;
	}
}

// The pool's deficit at a point: full at the floor, gone at the pool's top (the basin fills to about its depth).
float WeatherMap3D::_cold_pool_at(const Vector3 &p_position) const {
	const int n = resolution;
	if (!cold_pools || cell_pool.size() != n * n || cell_pool_depth.size() != n * n || cell_height.size() != n * n) {
		return 0.0f;
	}
	const Vector2 xz(p_position.x, p_position.z);
	const float deficit = _sample(cell_pool, xz);
	if (deficit <= 1e-4f) {
		return 0.0f;
	}
	const float g = _sample(cell_height, xz);
	const float depth = MAX(_sample(cell_pool_depth, xz), 10.0f);
	const float above = Math::is_finite(g) ? p_position.y - g : 0.0f;
	return deficit * (1.0f - Math::smoothstep(0.0f, depth, above));
}

void WeatherMap3D::set_cold_pools(bool p_enabled) {
	cold_pools = p_enabled;
	oro_origin = Vector2i(INT32_MAX, INT32_MAX);
	if (!p_enabled) {
		cell_pool.clear();
		cell_pool_depth.clear();
		if (!orographic_rain && !drainage_winds) {
			cell_height.clear();
		}
	}
}

float WeatherMap3D::get_cold_pool_at(Vector3 p_position) const {
	return _cold_pool_at(p_position);
}

float WeatherMap3D::get_orographic_factor_at(Vector3 p_position) const {
	if (!orographic_rain || cell_oro.size() != resolution * resolution) {
		return 1.0f;
	}
	return MAX(_sample(cell_oro, Vector2(p_position.x, p_position.z)), 0.0f);
}

float WeatherMap3D::get_rain_at(Vector3 p_position) const {
	return MAX(_sample(cell_rain, Vector2(p_position.x, p_position.z)), 0.0f);
}

float WeatherMap3D::get_cloud_cover_at(Vector3 p_position) const {
	return CLAMP(_sample(cell_cover, Vector2(p_position.x, p_position.z)), 0.0f, 1.0f);
}

float WeatherMap3D::get_high_cloud_cover_at(Vector3 p_position) const {
	return WeatherClouds::high_cover_at(_cloud_state(), Vector2(p_position.x, p_position.z));
}

float WeatherMap3D::get_mid_cloud_cover_at(Vector3 p_position) const {
	return WeatherClouds::mid_cover_at(_cloud_state(), Vector2(p_position.x, p_position.z));
}

float WeatherMap3D::get_mid_cloud_optical_depth_at(Vector3 p_position) const {
	return WeatherClouds::mid_tau_at(_cloud_state(), Vector2(p_position.x, p_position.z));
}

int WeatherMap3D::add_cloud_light(Vector3 p_position, Color p_color, float p_energy, float p_reach) {
	if (cloud_lights.size() >= WeatherClouds::MAX_CLOUD_LIGHTS) {
		return -1;
	}
	const int id = cloud_light_next++;
	cloud_lights.insert(id, CloudLight());
	set_cloud_light(id, p_position, p_color, p_energy, p_reach);
	return id;
}

void WeatherMap3D::set_cloud_light(int p_id, Vector3 p_position, Color p_color, float p_energy, float p_reach) {
	CloudLight *lp = cloud_lights.getptr(p_id);
	if (!lp) {
		return;
	}
	CloudLight &l = *lp;
	l.position = p_position;
	l.color = p_color;
	l.energy = MAX(p_energy, 0.0f);
	l.reach = MAX(p_reach, 1.0f);
	_push_sky();
}

Array WeatherMap3D::get_cloud_lights() const {
	Array a;
	for (const KeyValue<int, CloudLight> &kv : cloud_lights) {
		Dictionary d;
		d["id"] = kv.key;
		d["position"] = kv.value.position;
		d["color"] = kv.value.color;
		d["energy"] = kv.value.energy;
		d["radius"] = kv.value.reach;
		d["fire"] = false;
		d["lightning"] = false;
		a.push_back(d);
	}
	for (const CloudLight &l : fire_cloud_lights) {
		Dictionary d;
		d["id"] = -1;
		d["position"] = l.position;
		d["color"] = l.color;
		d["energy"] = l.energy;
		d["radius"] = l.reach;
		d["fire"] = true;
		d["lightning"] = false;
		a.push_back(d);
	}
	for (const CloudLight &l : flash_cloud_lights) {
		Dictionary d;
		d["id"] = -1;
		d["position"] = l.position;
		d["color"] = l.color;
		d["energy"] = l.energy;
		d["radius"] = l.reach;
		d["lightning"] = true;
		a.push_back(d);
	}
	return a;
}

void WeatherMap3D::set_flash_cloud_lights(const Vector4 *p_flashes, int p_count, const Color &p_color, float p_reach) {
	flash_cloud_lights.clear();
	for (int i = 0; i < p_count; i++) {
		CloudLight l;
		l.position = Vector3(p_flashes[i].x, p_flashes[i].y, p_flashes[i].z);
		l.color = p_color;
		l.energy = p_flashes[i].w;
		l.reach = p_reach;
		flash_cloud_lights.push_back(l);
	}
}

void WeatherMap3D::remove_cloud_light(int p_id) {
	cloud_lights.erase(p_id);
	_push_sky();
}

// A lamp's colour from its correlated colour temperature (Krystek's fit of the Planckian locus in CIE 1960 UCS, as
// Light3D uses), linear Rec. 709 scaled to unit luminance, so the flux in lumens sets the brightness alone.
Vector3 WeatherMap3D::_town_color(float p_temperature) {
	const float t = CLAMP(p_temperature, 1000.0f, 15000.0f);
	const float t2 = t * t;
	const float u = (0.860117757f + 1.54118254e-4f * t + 1.28641212e-7f * t2) / (1.0f + 8.42420235e-4f * t + 7.08145163e-7f * t2);
	const float v = (0.317398726f + 4.22806245e-5f * t + 4.20481691e-8f * t2) / (1.0f - 2.89741816e-5f * t + 1.61456053e-7f * t2);
	const float d = 1.0f / (2.0f * u - 8.0f * v + 4.0f);
	const float x = 3.0f * u * d;
	const float y = 2.0f * v * d;
	const Vector3 xyz(x / y, 1.0f, (1.0f - x - y) / y);
	Vector3 rgb(3.2404542f * xyz.x - 1.5371385f * xyz.y - 0.4985314f * xyz.z,
			-0.9692660f * xyz.x + 1.8760108f * xyz.y + 0.0415560f * xyz.z,
			0.0556434f * xyz.x - 0.2040259f * xyz.y + 1.0572252f * xyz.z);
	rgb = Vector3(MAX(rgb.x, 0.0f), MAX(rgb.y, 0.0f), MAX(rgb.z, 0.0f));
	const float lum = 0.2126f * rgb.x + 0.7152f * rgb.y + 0.0722f * rgb.z;
	return rgb / MAX(lum, 1e-6f);
}

int WeatherMap3D::add_town_light(Vector3 p_position, float p_radius, float p_lumens, float p_temperature) {
	if (town_lights.size() >= WeatherClouds::MAX_TOWNS) {
		return -1;
	}
	const int id = town_light_next++;
	town_lights.insert(id, TownLight());
	set_town_light(id, p_position, p_radius, p_lumens, p_temperature);
	return id;
}

void WeatherMap3D::set_town_light(int p_id, Vector3 p_position, float p_radius, float p_lumens, float p_temperature) {
	TownLight *tp = town_lights.getptr(p_id);
	if (!tp) {
		return;
	}
	tp->position = p_position;
	tp->radius = MAX(p_radius, 10.0f);
	tp->lumens = MAX(p_lumens, 0.0f);
	tp->temperature = CLAMP(p_temperature, 1000.0f, 15000.0f);
	_push_sky();
}

void WeatherMap3D::remove_town_light(int p_id) {
	town_lights.erase(p_id);
	_push_sky();
}

Array WeatherMap3D::get_town_lights() const {
	Array a;
	for (const KeyValue<int, TownLight> &kv : town_lights) {
		Dictionary d;
		d["id"] = kv.key;
		d["position"] = kv.value.position;
		d["radius"] = kv.value.radius;
		d["lumens"] = kv.value.lumens;
		d["temperature"] = kv.value.temperature;
		a.push_back(d);
	}
	return a;
}

float WeatherMap3D::get_town_illuminance_at(Vector3 p_position) const {
	if (town_lights.is_empty()) {
		return 0.0f;
	}
	// The sky's return over the point: a cloud base (albedo 0.8, Kocifaj et al. 2025) under the cover, a uniform bright
	// overcast lighting level ground with pi times its radiance, so 0.8 of the light reaching the base; the clear air's
	// return a tenth of that (about its vertical scattering optical depth, 0.2, half sent back down). The light at the
	// base as the sky computes it (town_light_at), the air's extinction taken as a 30 km visibility.
	const float cover = get_cloud_cover_at(p_position);
	const float back = 0.8f * cover + 0.1f * (1.0f - cover);
	const Vector3 base(p_position.x, MAX(get_cloud_base_now(), p_position.y + 100.0f), p_position.z);
	float e = 0.0f;
	for (const KeyValue<int, TownLight> &kv : town_lights) {
		const TownLight &t = kv.value;
		const float r2 = t.radius * t.radius;
		// Under its own lamps: their light on the ground, (1 - F) of the flux over the town's area, fading over its edge.
		const float dist = Vector2(p_position.x - t.position.x, p_position.z - t.position.z).length();
		e += (1.0f - town_direct_share) * t.lumens / (Math::PI * r2) * (1.0f - Math::smoothstep(0.8f * t.radius, 1.2f * t.radius, dist));
		const Vector3 v = base - t.position;
		const float z = v.y;
		if (z <= 1.0f) {
			continue;
		}
		const float d2 = v.length_squared();
		const float d = Math::sqrt(d2);
		const float cpsi = z / d;
		const float psi = Math::acos(CLAMP(cpsi, 0.0f, 1.0f));
		const float m = town_ground_reflectance * (1.0f - town_direct_share) * t.lumens / (Math::PI * r2);
		const float k = t.lumens * 0.554f * town_direct_share / Math::TAU;
		const float intensity = m * r2 * cpsi + k * psi * psi * psi * psi;
		e += back * intensity / (d2 + r2) * Math::exp(-(3.912f / 30000.0f) * d);
	}
	return e;
}

void WeatherMap3D::set_town_ground_reflectance(float p_value) {
	town_ground_reflectance = CLAMP(p_value, 0.0f, 1.0f);
	_push_sky();
}

void WeatherMap3D::set_town_direct_share(float p_value) {
	town_direct_share = CLAMP(p_value, 0.0f, 1.0f);
	_push_sky();
}

int WeatherMap3D::add_cloud_effector(Vector3 p_position, float p_radius, float p_strength) {
	if (cloud_effectors.size() >= WeatherClouds::MAX_CLOUD_EFFECTORS) {
		return -1;
	}
	const int id = cloud_effector_next++;
	cloud_effectors.insert(id, CloudEffector());
	set_cloud_effector(id, p_position, p_radius, p_strength);
	return id;
}

void WeatherMap3D::set_cloud_effector(int p_id, Vector3 p_position, float p_radius, float p_strength) {
	CloudEffector *ep = cloud_effectors.getptr(p_id);
	if (!ep) {
		return;
	}
	CloudEffector &e = *ep;
	e.position = p_position - Vector3(cloud_drift.x, 0.0f, cloud_drift.y);
	e.radius = MAX(p_radius, 1.0f);
	e.strength = CLAMP(p_strength, -1.0f, 1.0f);
	_push_sky();
}

void WeatherMap3D::remove_cloud_effector(int p_id) {
	cloud_effectors.erase(p_id);
	_push_sky();
}

// Mountain waves (WeatherMountainWaves): the buoyancy frequency of the free atmosphere over the boundary layer,
// N^2 = g / T (dry lapse - lapse) with the model's 6.5 K/km (about 0.011 /s), at the mid layer's height.
float WeatherMap3D::_wave_buoyancy() const {
	const float tk = cur_air_temperature - 0.0065f * (mid_cloud_height - ground_height) + 273.15f;
	return Math::sqrt(MAX(9.81f / MAX(tk, 150.0f) * (0.0098f - 0.0065f), 0.0f));
}

void WeatherMap3D::_update_mountain_waves(float p_dt) {
	if (!wave_clouds) {
		wave_slab_now = Vector4();
		return;
	}
	const Vector3 c = _follow_position();
	const Vector2 center(c.x, c.z);
	WeatherMountainWaves &mw = mountain_waves;
	if (mw.needs_heights(center)) {
		_find_terrain_source();
		mw.begin_heights(center);
	}
	if (mw.is_sampling()) {
		const int n = mw.resolution;
		const int rows = MAX(1, 8192 / n);
		float *h = mw.pending.ptrw();
		const int end = MIN(n, mw.pending_row + rows);
		for (int z = mw.pending_row; z < end; z++) {
			for (int x = 0; x < n; x++) {
				h[z * n + x] = _terrain_height(mw.pending_cell_center(x, z));
			}
		}
		mw.pending_row = end;
		if (end >= n) {
			mw.finish_heights();
		}
	}
	// The waves follow the wind across the layers that carry them (the mid layer's height).
	const Vector2 u = get_wind_aloft(c, mid_cloud_height);
	const float nb = _wave_buoyancy();
	if (mw.needs_derive(u, nb)) {
		mw.derive(u, nb);
		_apply_wave_field();
		wave_slab_timer = 1.0e9f;
	}
	// Where the lift can reach saturation follows the humidity aloft, which eases slowly: twice a second.
	wave_slab_timer += p_dt;
	if (wave_slab_timer >= 0.5f) {
		wave_slab_timer = 0.0f;
		const Vector4 slab = mw.derived ? WeatherClouds::wave_slab(_cloud_state(), mw.eta_max) : Vector4();
		if (!slab.is_equal_approx(wave_slab_now)) {
			wave_slab_now = slab;
			_push_sky();
		}
	}
}

void WeatherMap3D::_apply_wave_field() {
	const WeatherMountainWaves &mw = mountain_waves;
	if (!mw.derived || mw.eta.size() < mw.resolution * mw.resolution * WeatherMountainWaves::LEVELS) {
		return;
	}
	const int n = mw.resolution;
	Vector<uint8_t> bytes;
	bytes.resize(n * n * 4 * sizeof(float));
	memcpy(bytes.ptrw(), mw.eta.ptr(), bytes.size());
	Ref<Image> img = Image::create_from_data(n, n, false, Image::FORMAT_RGBAF, bytes);
	if (wave_texture.is_valid() && wave_texture->get_width() == n) {
		wave_texture->update(img);
	} else {
		wave_texture = ImageTexture::create_from_image(img);
	}
	if (active != this) {
		return;
	}
	Ref<WeatherSkyMaterial> sky_material = WeatherSkyMaterial::find_for(this);
	if (sky_material.is_valid()) {
		sky_material->set_cloud_wave_field(wave_texture, mw.rect().position, mw.extent, n);
	}
}

// Lake-effect snow (WeatherLakeEffect). Open water: a metre or more of it over the terrain (puddles and wet ground
// do not count). The air over it: the water against the air at 850 hPa (about 1.5 km up, the model's 6.5 K/km), at
// least 13 K warmer for lake-effect snow (Niziol et al. 1995), ice-free water, and a wind to carry it (lake-effect
// bands need some 5 m/s; calmer air gives the shore-hugging vortices, left out). Its form by U / L, the wind over the
// longest fetch: a single band up to 0.06 m/s per km, rolls past 0.11 (Laird, Kristovich and Walsh 2003). The
// convection reaches the inversion, higher the more unstable (1.5 to 3.5 km), its rolls 2.75 times that apart
// (Kristovich 1993).
void WeatherMap3D::_update_lake_effect(float p_dt) {
	if (!lake_effect_snow && !sea_breezes) {
		if (lake_params_now != Vector4()) {
			lake_params_now = Vector4();
			_push_sky();
		}
		return;
	}
	const Vector3 c = _follow_position();
	const Vector2 center(c.x, c.z);
	WeatherLakeEffect &le = lake_effect;
	if (le.needs_water(center)) {
		_find_terrain_source();
		le.begin_water(center);
	}
	if (le.is_sampling()) {
		const WorldWaterGlance glance;
		const WorldWater *water = WorldContracts::water();
		const int n = le.resolution;
		const int rows = MAX(1, 2048 / n);
		float *wv = le.pending.ptrw();
		const int end = MIN(n, le.pending_row + rows);
		for (int z = le.pending_row; z < end; z++) {
			for (int x = 0; x < n; x++) {
				const Vector2 q = le.pending_cell_center(x, z);
				float h = _terrain_height(q);
				if (!Math::is_finite(h)) {
					h = ground_height;
				}
				const float ws = water ? water->height_at(Vector3(q.x, h + 1.0f, q.y)) : -Math::INF;
				wv[z * n + x] = (Math::is_finite(ws) && ws - h >= 1.0f) ? 1.0f : 0.0f;
			}
		}
		le.pending_row = end;
		if (end >= n) {
			le.finish_water();
			_derive_breeze();
		}
	}
	if (!lake_effect_snow) {
		if (lake_params_now != Vector4()) {
			lake_params_now = Vector4();
			_push_sky();
		}
		return;
	}
	const Vector2 dir = cur_wind_direction.length_squared() > 1e-8f ? cur_wind_direction.normalized() : Vector2(1, 0);
	if (le.needs_derive(dir)) {
		le.derive(dir);
		_apply_lake_field();
		lake_timer = 1.0e9f;
	}
	lake_timer += p_dt;
	if (lake_timer < 0.5f) {
		return;
	}
	lake_timer = 0.0f;
	Vector4 prm;
	if (le.derived && le.any_water) {
		const float tw = get_water_temperature();
		const float dt850 = tw - (cur_air_temperature - 0.0065f * 1500.0f);
		const float instab = Math::smoothstep(10.0f, 16.0f, dt850) * Math::smoothstep(0.5f, 2.0f, tw) * Math::smoothstep(2.0f, 6.0f, cur_wind_speed);
		if (instab > 0.0f) {
			const float u = 1.4f * cur_wind_speed; // above the surface layer's drag
			const float rolls = Math::smoothstep(0.06f, 0.11f, u / MAX(le.fetch_max, 1.0f));
			const float depth = Math::lerp(1500.0f, 3500.0f, Math::smoothstep(13.0f, 25.0f, dt850));
			prm = Vector4(instab, rolls, 2.75f * depth, depth);
		}
	}
	if (!prm.is_equal_approx(lake_params_now)) {
		lake_params_now = prm;
		_push_sky();
	}
}

void WeatherMap3D::_apply_lake_field() {
	const WeatherLakeEffect &le = lake_effect;
	const int n = le.resolution;
	if (!le.derived || le.field.size() < n * n * 2) {
		return;
	}
	Vector<uint8_t> bytes;
	bytes.resize(n * n * 2 * sizeof(float));
	memcpy(bytes.ptrw(), le.field.ptr(), bytes.size());
	Ref<Image> img = Image::create_from_data(n, n, false, Image::FORMAT_RGF, bytes);
	if (lake_texture.is_valid() && lake_texture->get_width() == n) {
		lake_texture->update(img);
	} else {
		lake_texture = ImageTexture::create_from_image(img);
	}
	_push_sky();
}

void WeatherMap3D::set_lake_effect_snow(bool p_enabled) {
	lake_effect_snow = p_enabled;
	if (!p_enabled) {
		lake_params_now = Vector4();
		_push_sky();
	}
}

float WeatherMap3D::get_lake_effect_at(Vector3 p_position) const {
	if (!lake_effect.derived || lake_params_now.x <= 0.0f) {
		return 0.0f;
	}
	return WeatherClouds::lake_effect_at(lake_effect.field.ptr(), lake_effect.resolution, lake_effect.rect().position, lake_effect.extent, lake_params_now, lake_effect.wind_dir, Vector2(p_position.x, p_position.z));
}

float WeatherMap3D::get_lake_fetch_at(Vector3 p_position) const {
	const WeatherLakeEffect &le = lake_effect;
	if (!le.derived) {
		return 0.0f;
	}
	const int n = le.resolution;
	const Vector2 uv = (Vector2(p_position.x, p_position.z) - le.rect().position) / le.extent;
	const int x = CLAMP(int(uv.x * n), 0, n - 1);
	const int z = CLAMP(int(uv.y * n), 0, n - 1);
	return le.field[(z * n + x) * 2];
}

void WeatherMap3D::set_wave_clouds(bool p_enabled) {
	wave_clouds = p_enabled;
	if (!p_enabled) {
		wave_slab_now = Vector4();
		_push_sky();
	}
}

float WeatherMap3D::get_mountain_wave_at(Vector3 p_position) const {
	return wave_clouds ? mountain_waves.eta_at(p_position) : 0.0f;
}

// The vertical wind of the waves, w = U . grad eta (steady flow along the displaced streamlines).
float WeatherMap3D::get_mountain_wave_velocity_at(Vector3 p_position) const {
	if (!wave_clouds || !mountain_waves.derived) {
		return 0.0f;
	}
	const Vector2 u = mountain_waves.wind;
	const float s = u.length();
	if (s < 0.1f) {
		return 0.0f;
	}
	const float d = 0.5f * mountain_waves.cell_size();
	const Vector3 a(u.x / s * d, 0.0f, u.y / s * d);
	return s * (mountain_waves.eta_at(p_position + a) - mountain_waves.eta_at(p_position - a)) / (2.0f * d);
}

float WeatherMap3D::get_wave_cloud_density_at(Vector3 p_position) const {
	if (!wave_clouds || !mountain_waves.derived) {
		return 0.0f;
	}
	return WeatherClouds::wave_extinction_at(_cloud_state(), p_position);
}

float WeatherMap3D::get_cloud_effector_at(Vector3 p_position) const {
	return WeatherClouds::effector_at(_cloud_state(), p_position);
}

float WeatherMap3D::get_cloud_type_at(Vector3 p_position) const {
	return CLAMP(_sample(cell_type, Vector2(p_position.x, p_position.z)), 0.0f, 1.0f);
}

float WeatherMap3D::get_wetness_at(Vector3 p_position) const {
	const Vector2 p(p_position.x, p_position.z);
	if (_sample(cell_puddle, p) > 0.0f) {
		return 1.0f;
	}
	return MAX(CLAMP(_sample(cell_film, p) / MAX(surface_storage, 1e-3f), 0.0f, 1.0f), get_spray_wetness_at(p_position));
}

float WeatherMap3D::get_frost_at(Vector3 p_position) const {
	return MAX(_sample(cell_frost, Vector2(p_position.x, p_position.z)), 0.0f);
}

float WeatherMap3D::get_surface_temperature_at(Vector3 p_position) const {
	return get_air_temperature_at(p_position) + _sample(cell_cooling, Vector2(p_position.x, p_position.z));
}

float WeatherMap3D::get_puddle_at(Vector3 p_position) const {
	return MAX(_sample(cell_puddle, Vector2(p_position.x, p_position.z)), 0.0f);
}

// ---------------------------------------------------------------------------------------------------------
// Storms

int WeatherMap3D::add_storm(Vector2 p_position, float p_radius, float p_rain_rate, float p_outflow, float p_lifetime, float p_age) {
	Storm s;
	s.id = next_storm_id++;
	s.position = p_position;
	s.radius = MAX(p_radius, 1.0f);
	s.rain_rate = MAX(p_rain_rate, 0.0f);
	s.outflow = MAX(p_outflow, 0.0f);
	s.lifetime = p_lifetime;
	s.age = MAX(p_age, 0.0f);
	storms.push_back(s);
	return s.id;
}

// Fire clouds (docs/ideas/physx.md, "Fire clouds"). A fire's plume rises through the mixed layer, then by Briggs's
// (1975) laws in the stable atmosphere over it (the standard 6.5 K/km lapse rate, buoyancy frequency N about 0.0106/s): 5.0 F^1/4 N^-3/4 in calm air,
// 2.6 (F / (u N^2))^1/3 bent over in a wind u, F = g Q / (pi cp rho T) its buoyancy flux from Q, the convective heat.
// Where it rises past the lifting condensation level, 125 m per kelvin of dew point depression (Espy), its rising
// air condenses into a cumulus cap over it, a pyrocumulus; past it by a few kilometres, latent heat drives it on into
// a pyrocumulonimbus that towers, throws lightning (WeatherLightning3D reads it as a storm) and blows out a downdraft
// (Fromm et al. 2010; Lareau and Clements 2016, who measure the plume's condensation level a few hundred metres above
// the ambient LCL, which the plume's heat lifts and the fire's water vapour lowers about evenly; Tory et al. 2018).
Vector3 WeatherMap3D::get_fire_cloud_for(float p_heat) const {
	const float t = cur_air_temperature;
	const float lcl = MAX(125.0f * (t - get_air_dew_point()), 50.0f);
	if (p_heat <= 0.0f) {
		return Vector3(0.0f, lcl, 0.0f);
	}
	const float f = 9.81f * p_heat / (Math::PI * 1005.0f * 1.2f * (t + 273.15f));
	const float n = 0.0106f;
	const float z0 = MAX(cur_roughness, 1e-5f);
	const float u = cur_wind_speed * Math::log(500.0f / z0) / Math::log(10.0f / z0); // at about 500 m
	float rise = 5.0f * Math::pow(f, 0.25f) * Math::pow(n, -0.75f);
	if (u > 1.0f) {
		rise = MIN(rise, 2.6f * Math::pow(f / (u * n * n), 1.0f / 3.0f));
	}
	// By day the sun mixes the air near the ground into a neutral layer that reaches up to about the cumulus base
	// (Stull 1988): the plume rises through it freely and the stable rise above starts from its top. At night the
	// mixed layer is a couple of hundred metres deep.
	const float day = sun_known ? Math::smoothstep(0.0f, 0.5f, cur_sun_sine) : 0.5f;
	rise += Math::lerp(200.0f, 0.9f * lcl, day);
	// A cap of cumulus as the plume's top passes the LCL by a few hundred metres; beyond about two kilometres of
	// rise above it the cloud keeps rising on its own latent heat (pyrocumulonimbus).
	const float over = rise - lcl;
	const float strength = over <= 0.0f ? 0.0f : MIN(over / 500.0f, 1.0f) + MAX(over - 2000.0f, 0.0f) / 2000.0f;
	return Vector3(rise, lcl, strength);
}

int WeatherMap3D::get_fire_cloud_count() const {
	int n = 0;
	for (const Storm &s : storms) {
		n += s.fire && s.fade > 0.01f ? 1 : 0;
	}
	return n;
}

void WeatherMap3D::_update_fire_clouds(double p_weather_dt) {
	const WorldFire *wf = WorldContracts::fire();
	const bool any = fire_clouds && (wf->has_provider() || wf->get_script_instance());
	PackedVector4Array plumes;
	if (any) {
		plumes = wf->plumes();
	}
	// The fires light the clouds over them (cloud lights tagged as fire): a flame radiates about a third of its
	// heat (Drysdale, "An Introduction to Fire Dynamics"), here as an orange point a little above the plume's base,
	// its intensity Q_r / 4 pi in W/sr scaled to the sun's 1000 W/m2 at light_energy 1, reaching where it falls
	// under a ten-thousandth of that (beyond, under moonlight).
	fire_cloud_lights.clear();
	if (WorldContracts::fire()->has_provider() || WorldContracts::fire()->get_script_instance()) {
		for (const Vector4 &p : plumes) {
			if (p.w <= 0.0f) {
				continue;
			}
			CloudLight l;
			l.position = Vector3(p.x, p.y + 30.0f, p.z);
			l.color = Color(1.0f, 0.62f, 0.32f); // sRGB, a flame about 1300 K seen through its smoke
			l.energy = 0.33f * p.w / (4.0f * float(Math::PI)) / 1000.0f;
			l.reach = CLAMP(Math::sqrt(l.energy / 1e-4f), 200.0f, 20000.0f);
			fire_cloud_lights.push_back(l);
		}
	}
	for (int i = 0; i < storms.size(); i++) {
		if (storms[i].fire) {
			storms.write[i].fade_target = 0.0f;
		}
	}
	const float z0 = MAX(cur_roughness, 1e-5f);
	const Vector2 steer = cur_wind_direction * cur_wind_speed * Math::log(1000.0f / z0) / Math::log(10.0f / z0);
	for (const Vector4 &p : plumes) {
		const Vector3 cloud = get_fire_cloud_for(p.w);
		if (cloud.z <= 0.0f) {
			continue;
		}
		// The cap spreads to about half the plume's rise across, and sits where the bent-over plume reaches the
		// condensation level: downwind by the wind aloft over the plume's rise time, its rise over its updraft
		// (about (F / z)^1/3).
		const float radius = MAX(0.5f * cloud.x, 150.0f);
		const float f = 9.81f * p.w / (Math::PI * 1005.0f * 1.2f * (cur_air_temperature + 273.15f));
		const float w = MAX(Math::pow(f / MAX(float(cloud.y), 10.0f), 1.0f / 3.0f), 1.0f);
		Vector2 at = Vector2(p.x, p.z) + steer * MIN(cloud.y / w, 2.0f * cloud.y / MAX(steer.length(), 1e-3f));
		int found = -1;
		float best = 1e30f;
		for (int i = 0; i < storms.size(); i++) {
			const Storm &s = storms[i];
			const float d = s.position.distance_to(at);
			if (s.fire && d < 2.0f * radius + 500.0f && d < best) {
				best = d;
				found = i;
			}
		}
		if (found < 0) {
			Storm s;
			s.id = next_storm_id++;
			s.fire = true;
			s.fade = 0.0f;
			s.lifetime = 0.0f;
			s.rain_rate = 0.0f;
			s.position = at;
			storms.push_back(s);
			found = storms.size() - 1;
		}
		Storm &s = storms.write[found];
		s.position = at;
		s.radius = radius;
		// Cumulus (the cloud type follows its cover: about 0.55-0.7) until it goes deep; a pyrocumulonimbus
		// towers (type 0.9), with a downdraft's outflow and a little rain.
		const float deep = CLAMP(cloud.z - 1.0f, 0.0f, 1.0f);
		s.cloud_cover = Math::lerp(0.6f + 0.17f * MIN(float(cloud.z), 1.0f), 1.0f, deep);
		// Its base at the plume's own condensation level over the fire (Lareau and Clements 2016 measure it a few
		// hundred metres over the ambient LCL, the plume's heat and the fire's water vapour about cancelling), not
		// the map's cloud_base_height: on a dry afternoon the cap sits kilometres over a humid morning's deck.
		s.cloud_base = MAX(p.y + cloud.y, 1.0f);
		s.outflow = 10.0f * deep;
		s.rain_rate = 2.0f * deep;
		s.deep = deep;
		s.type = Math::lerp(SHOWER_TYPE, 0.9f, deep); // a cumulus until it goes deep
		s.fade_target = MAX(s.fade_target, MIN(cloud.z, 1.0f));
	}
	// Grows over about five minutes of weather time while the plume feeds it; once it stops, the cap drifts off
	// with the wind and evaporates over a quarter of an hour.
	for (int i = storms.size() - 1; i >= 0; i--) {
		Storm &s = storms.write[i];
		if (!s.fire) {
			continue;
		}
		const float tau = s.fade_target > s.fade ? 300.0f : 900.0f;
		s.fade += (s.fade_target - s.fade) * (1.0f - Math::exp(-float(p_weather_dt) / tau));
		if (s.fade_target <= 0.0f && s.fade < 0.02f) {
			storms.remove_at(i);
		}
	}
}

void WeatherMap3D::remove_storm(int p_id) {
	for (int i = 0; i < storms.size(); i++) {
		if (storms[i].id == p_id) {
			storms.remove_at(i);
			return;
		}
	}
}

// A storm's age (seconds of weather time since it was added): its growth and decay follow it, so a shot can start with
// a mature storm already raining (past 600 s, or 15% of its lifetime) instead of waiting for it to grow.
void WeatherMap3D::set_storm_age(int p_id, float p_seconds) {
	for (Storm &s : storms) {
		if (s.id == p_id) {
			s.age = MAX(p_seconds, 0.0f);
			return;
		}
	}
}

// A passing shower: a storm with no deep convection (no tower, anvil or shield: deep 0), whose cloud is a cumulus
// congestus (SHOWER_TYPE) over its rain core, with no outflow (a shower's weak downdraft is not a downburst), drifting
// with the steering wind as storms do. Its rain draws as a curtain under the base from afar.
int WeatherMap3D::add_shower(Vector2 p_position, float p_radius, float p_rain_rate, float p_lifetime, float p_age) {
	Storm s;
	s.id = next_storm_id++;
	s.position = p_position;
	s.radius = MAX(p_radius, 1.0f);
	s.rain_rate = MAX(p_rain_rate, 0.0f);
	s.outflow = 0.0f;
	s.lifetime = p_lifetime;
	s.age = MAX(p_age, 0.0f);
	s.deep = 0.0f;
	s.type = SHOWER_TYPE;
	// The cover it raises: a congestus over the core, open sky round it (no measurement of a shower's cloud fraction
	// was found; the core's cloud is near solid in photographs of single showers).
	s.cloud_cover = 0.85f;
	storms.push_back(s);
	return s.id;
}

float WeatherMap3D::get_storm_age(int p_id) const {
	for (const Storm &s : storms) {
		if (s.id == p_id) {
			return s.age;
		}
	}
	return -1.0f;
}

void WeatherMap3D::clear_storms() {
	storms.clear();
}

// ---------------------------------------------------------------------------------------------------------
// Settings

void WeatherMap3D::set_extent(float p_extent) {
	extent = MAX(p_extent, 16.0f);
	origin_valid = false;
}

void WeatherMap3D::set_resolution(int p_resolution) {
	resolution = CLAMP(p_resolution, 8, 1024);
	_allocate();
}

void WeatherMap3D::set_follow_target(const NodePath &p_path) {
	follow_target = p_path;
}

void WeatherMap3D::set_update_rate(float p_rate) {
	update_rate = CLAMP(p_rate, 0.1f, 120.0f);
}

void WeatherMap3D::set_time_scale(float p_scale) {
	time_scale = MAX(p_scale, 0.0f);
}

void WeatherMap3D::set_transition_time(float p_time) {
	transition_time = MAX(p_time, 0.0f);
}

void WeatherMap3D::set_ground_height(float p_height) {
	ground_height = p_height;
}

void WeatherMap3D::set_wind_speed(float p_speed) {
	wind_speed = MAX(p_speed, 0.0f);
}

void WeatherMap3D::set_wind_direction(Vector2 p_direction) {
	wind_direction = p_direction;
}

void WeatherMap3D::set_roughness_length(float p_z0) {
	roughness_length = CLAMP(p_z0, 1e-5f, 3.0f);
	cur_roughness = roughness_length;
}

void WeatherMap3D::set_gust_intensity(float p_scale) {
	gust_intensity = MAX(p_scale, 0.0f);
}

void WeatherMap3D::set_shelter_enabled(bool p_enabled) {
	shelter_enabled = p_enabled;
	shelter.dirty = true;
}

void WeatherMap3D::set_shelter_extent(float p_extent) {
	shelter.extent = MAX(p_extent, 16.0f);
	shelter.dirty = true;
}

void WeatherMap3D::set_shelter_resolution(int p_resolution) {
	shelter.resolution = CLAMP(p_resolution, 16, 2048);
	shelter.dirty = true;
}

void WeatherMap3D::set_canopy_map(const Ref<Texture2D> &p_map) {
	set_canopy_map_image(p_map, p_map.is_valid() ? p_map->get_image() : Ref<Image>());
}

void WeatherMap3D::set_canopy_map_image(const Ref<Texture2D> &p_map, const Ref<Image> &p_image) {
	canopy_map = p_map;
	shelter.canopy_image = p_image;
	if (shelter.canopy_image.is_valid() && shelter.canopy_image->is_compressed()) {
		shelter.canopy_image = shelter.canopy_image->duplicate();
		shelter.canopy_image->decompress();
	}
	shelter.dirty = true;
}

void WeatherMap3D::set_canopy_map_rect(Rect2 p_rect) {
	shelter.canopy_rect = p_rect;
	shelter.dirty = true;
}

void WeatherMap3D::set_canopy_map_max_height(float p_height) {
	shelter.canopy_max_height = MAX(p_height, 0.0f);
	shelter.dirty = true;
}

void WeatherMap3D::set_boundary_layer_diurnal(bool p_enabled) {
	boundary_layer_diurnal = p_enabled;
	cur_boundary_layer = boundary_layer_height;
}

void WeatherMap3D::set_eddy_size(float p_size) {
	eddy_size = MAX(p_size, 0.25f);
	eddy_share = get_eddy_share();
	_build_gusts(true);
}

void WeatherMap3D::set_eddy_strength(float p_strength) {
	eddy_strength = CLAMP(p_strength, 0.0f, 2.0f);
	_build_gusts(true);
}

void WeatherMap3D::set_gust_patch_size(float p_size) {
	gust_patch_size = MAX(p_size, 0.5f);
}

void WeatherMap3D::set_gust_patch_strength(float p_strength) {
	gust_patch_strength = CLAMP(p_strength, 0.0f, 2.0f);
}

int WeatherMap3D::add_canopy(Vector2 p_center, float p_radius, float p_height, float p_density) {
	WeatherShelter::Canopy c;
	c.id = shelter.next_id++;
	c.center = p_center;
	c.radius = MAX(p_radius, 0.1f);
	c.height = MAX(p_height, 0.0f);
	c.density = MAX(p_density, 0.0f);
	shelter.canopies.push_back(c);
	shelter.dirty = true;
	return c.id;
}

void WeatherMap3D::remove_canopy(int p_id) {
	for (int i = 0; i < shelter.canopies.size(); i++) {
		if (shelter.canopies[i].id == p_id) {
			shelter.canopies.remove_at(i);
			shelter.dirty = true;
			return;
		}
	}
}

int WeatherMap3D::add_shelter_box(const AABB &p_box) {
	WeatherShelter::Obstacle o;
	o.id = shelter.next_id++;
	o.box = p_box.abs();
	shelter.obstacles.push_back(o);
	shelter.dirty = true;
	return o.id;
}

void WeatherMap3D::remove_shelter_box(int p_id) {
	for (int i = 0; i < shelter.obstacles.size(); i++) {
		if (shelter.obstacles[i].id == p_id) {
			shelter.obstacles.remove_at(i);
			shelter.dirty = true;
			return;
		}
	}
}

void WeatherMap3D::clear_shelter() {
	shelter.canopies.clear();
	shelter.obstacles.clear();
	shelter.dirty = true;
}

void WeatherMap3D::rebake_shelter() {
	_bake_shelter();
}

void WeatherMap3D::set_cloud_cover(float p_cover) {
	cloud_cover = CLAMP(p_cover, 0.0f, 1.0f);
}

void WeatherMap3D::set_cloud_type(float p_type) {
	cloud_type = CLAMP(p_type, 0.0f, 1.0f);
}

void WeatherMap3D::set_cloud_variation(float p_variation) {
	cloud_variation = CLAMP(p_variation, 0.0f, 1.0f);
}

void WeatherMap3D::set_cloud_scale(float p_scale) {
	cloud_scale = MAX(p_scale, 10.0f);
}

void WeatherMap3D::set_rain_rate(float p_rate) {
	rain_rate = MAX(p_rate, 0.0f);
}

void WeatherMap3D::set_temperature(float p_celsius) {
	temperature = CLAMP(p_celsius, -60.0f, 60.0f);
}

void WeatherMap3D::set_air_follows_climate(bool p_enabled) {
	air_follows_climate = p_enabled;
}

void WeatherMap3D::set_air_daily_cycle(bool p_enabled) {
	air_daily_cycle = p_enabled;
	_update_air();
}

void WeatherMap3D::set_daily_temperature_range(float p_kelvin) {
	daily_temperature_range = CLAMP(p_kelvin, 0.0f, 40.0f);
	_update_air();
}

void WeatherMap3D::set_dew_and_frost(bool p_enabled) {
	dew_and_frost = p_enabled;
	if (!dew_and_frost) {
		cell_frost.fill(0.0f);
	}
}

void WeatherMap3D::set_sun_drying(bool p_enabled) {
	sun_drying = p_enabled;
}

void WeatherMap3D::set_humidity(float p_humidity) {
	humidity = CLAMP(p_humidity, 0.0f, 1.0f);
}

void WeatherMap3D::set_surface_storage(float p_mm) {
	surface_storage = MAX(p_mm, 0.01f);
}

void WeatherMap3D::set_puddle_max_depth(float p_mm) {
	puddle_max_depth = MAX(p_mm, 0.0f);
}

void WeatherMap3D::set_puddle_drain_rate(float p_mm_per_hour) {
	puddle_drain_rate = MAX(p_mm_per_hour, 0.0f);
}

void WeatherMap3D::set_painted_map(const Ref<Texture2D> &p_map) {
	painted_map = p_map;
	painted_image.unref();
	if (painted_map.is_valid()) {
		Ref<Image> img = painted_map->get_image();
		if (img.is_valid()) {
			img = img->duplicate();
			if (img->is_compressed()) {
				img->decompress();
			}
			img->convert(Image::FORMAT_RGBAF);
			painted_image = img;
		}
	}
}

void WeatherMap3D::set_painted_map_rect(Rect2 p_rect) {
	painted_map_rect = p_rect;
}

// Wet where water has been (docs/ideas/water.md).
void WeatherMap3D::set_contact_wetness_enabled(bool p_enabled) {
	contact_wetness_enabled = p_enabled;
	if (!p_enabled && contact_global_added) {
		_set_global("weather_contact_rect", Vector4(), RSE::GLOBAL_VAR_TYPE_VEC4);
		EmptyEffectMaps::publish(SNAME("weather_contact_lies"), false, true);
	}
}

void WeatherMap3D::set_contact_wetness_resolution(int p_resolution) {
	contact_wetness_resolution = CLAMP(p_resolution, 16, 4096);
}

void WeatherMap3D::set_contact_wetness_size(float p_size) {
	contact_wetness_size = MAX(p_size, 1.0f);
}

void WeatherMap3D::set_contact_wetness_dry_time(float p_seconds) {
	contact_wetness_dry_time = MAX(p_seconds, 0.0f);
}

void WeatherMap3D::add_contact_wetness(Vector3 p_position, float p_radius, float p_amount) {
	if (contact_wetness_enabled) {
		contact.add_disc(p_position, p_radius, p_amount);
	}
}

void WeatherMap3D::add_contact_wetness_grid(const PackedFloat32Array &p_values, int p_width, int p_height, Rect2 p_rect) {
	ERR_FAIL_COND(p_values.size() < p_width * p_height);
	add_contact_wetness_cells(p_values.ptr(), p_width, p_height, p_rect);
}

void WeatherMap3D::add_contact_wetness_cells(const float *p_values, int p_width, int p_height, Rect2 p_rect) {
	if (contact_wetness_enabled) {
		contact.add_grid(p_values, p_width, p_height, p_rect);
	}
}

float WeatherMap3D::get_contact_wetness_at(Vector3 p_position) const {
	return contact_wetness_enabled ? contact.sample(p_position) : 0.0f;
}

float WeatherMap3D::get_contact_drying_time() const {
	// Rain keeps it wet. Otherwise evaporation goes with the air's vapour deficit (Magnus saturation
	// pressure times one minus the humidity) and, more weakly, the wind (Penman's wind function, about
	// 1 + 0.54 u), against 20 C, half humidity and 2 m/s for contact_wetness_dry_time.
	if (cur_rain_rate > 0.1f) {
		return 0.0f;
	}
	auto saturation = [](float p_c) { return 6.112f * Math::exp(17.62f * p_c / (243.12f + p_c)); };
	const float deficit = saturation(cur_air_temperature) * (1.0f - CLAMP(cur_air_humidity, 0.0f, 0.98f));
	const float ref_deficit = saturation(20.0f) * 0.5f;
	const float wind = (1.0f + 0.54f * cur_wind_speed) / (1.0f + 0.54f * 2.0f);
	float t = contact_wetness_dry_time * ref_deficit / MAX(deficit * wind, 1e-3f);
	if (sun_drying && cur_sun_sine > 0.0f) {
		// The sun speeds it by Penman's combination over the same air without it (link 2), at the follow point.
		CellPass c;
		c.sun = true;
		c.shortwave_clear = 0.75f * 1361.0f * cur_sun_sine;
		c.use_shadow = shadow_res >= 2 && shadow_values.size() == shadow_res * shadow_res;
		if (c.use_shadow) {
			c.shadow_corner = _shadow_corner_now();
		}
		c.air_temperature = cur_air_temperature;
		c.air_humidity = cur_air_humidity;
		const Vector3 at = _follow_position();
		const float u2 = cur_wind_speed * 0.75f;
		const float lit = MAX(penman_evaporation(_net_radiation(c, at, get_cloud_cover_at(at)), u2, cur_air_temperature, MIN(cur_air_humidity, 0.98f), cur_roughness), 0.0f);
		const float shade = penman_evaporation(0.0f, u2, cur_air_temperature, MIN(cur_air_humidity, 0.98f), cur_roughness);
		t *= shade / MAX(lit, 1e-6f);
	}
	return t;
}

void WeatherMap3D::_update_contact(double p_weather_dt) {
	if (!contact_wetness_enabled) {
		return;
	}
	contact.configure(contact_wetness_resolution, contact_wetness_size);
	contact.follow(_contact_center());
	contact_accum += p_weather_dt;
	if (contact_accum >= 0.1) {
		const float t = get_contact_drying_time();
		if (t > 0.0f) {
			contact.dry(float(contact_accum), t);
		}
		contact_accum = 0.0;
	}
	Ref<ImageTexture> tex = contact.upload();
	if (!publish_shader_globals || active != this || tex.is_null()) {
		return;
	}
	if (!contact_global_added) {
		_set_global("weather_contact_map", tex->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		contact_global_added = true;
	}
	const Rect2 r = contact.rect();
	_set_global("weather_contact_rect", Vector4(r.position.x, r.position.y, r.size.x, r.size.y), RSE::GLOBAL_VAR_TYPE_VEC4);
	EmptyEffectMaps::publish(SNAME("weather_contact_lies"), true, !contact.is_dry());
}

// The maps are gone, or stay as published while nobody says any more whether they are empty.
void WeatherMap3D::_forget_lies(bool p_published) {
	for (const StringName &name : { SNAME("weather_wet_lies"), SNAME("weather_frost_lies"), SNAME("weather_rain_lies"), SNAME("weather_contact_lies"), SNAME("weather_spray_lies") }) {
		EmptyEffectMaps::publish(name, p_published, true);
	}
}

void WeatherMap3D::set_publish_shader_globals(bool p_enabled) {
	publish_shader_globals = p_enabled;
	if (p_enabled) {
		_publish_globals();
	} else if (active == this) {
		_forget_lies(true);
	}
}

// The low cloud's type from the weather (round 6). In stable air (a night, a morning before the ground warms) the
// boundary layer's cloud is layered: stratus in humid, calm air, stratocumulus once the wind mixes it (about 6 m/s at
// 10 m) or the air is drier (Wood 2012; Stull 1988, 11.2). Convection takes over as the ground heats, up to
// cloud_type, the afternoon's own type (fair cumulus 0.6, thunder 0.9): morning stratus burns off into cumulus and the
// evening's spreads back into stratocumulus.
float WeatherMap3D::_target_cloud_type() const {
	if (!cloud_regime_from_weather) {
		return cloud_type;
	}
	// While it rains the layer stays stratiform (nimbostratus) whatever the day's heating: rain cools and steadies
	// the air under it and wets it, so the afternoon's drier air does not break it into cells (only the wind does).
	// Storm cells bring their own towers (add_storm).
	const float wet = Math::smoothstep(0.2f, 1.0f, cur_rain_rate);
	const float mixed = MAX(Math::smoothstep(4.0f, 9.0f, cur_wind_speed), (1.0f - wet) * (1.0f - Math::smoothstep(0.85f, 0.95f, cur_air_humidity)));
	const float stable = Math::lerp(0.05f, 0.22f, mixed);
	const float conv = Math::smoothstep(0.15f, 0.6f, cur_heating) * (1.0f - wet);
	return Math::lerp(MIN(stable, cloud_type), cloud_type, conv);
}

// The base at the condensation level: 125 m per kelvin of dew point depression (Espy), from the day's air, taken
// relative to that of the default air (15 C, humidity 0.45: its condensation level is 1.48 km, about the default
// cloud_base_height) so cloud_base_height stays the base in that air.
// A sun direction behind the cloud: over a 2 x 1 degree grid of the ranges (heading right of the view, elevation up),
// the one whose ray from the eye crosses the cloud base where the cover is thickest (the first of equals, so the
// lowest heading and elevation win a tie). Used to stand a shot in a cloud's shadow with the sun's glow in frame.
Vector2 WeatherMap3D::find_sun_behind_cloud(Vector3 p_eye, Vector3 p_view_dir, Vector2 p_heading_range_deg, Vector2 p_elevation_range_deg) const {
	Vector2 fw(p_view_dir.x, p_view_dir.z);
	fw = fw.length() > 1e-6f ? fw.normalized() : Vector2(0.0f, -1.0f);
	const Vector2 rt(-fw.y, fw.x);
	const float h0 = MIN(p_heading_range_deg.x, p_heading_range_deg.y);
	const float h1 = MAX(p_heading_range_deg.x, p_heading_range_deg.y);
	const float e0 = CLAMP(MIN(p_elevation_range_deg.x, p_elevation_range_deg.y), 0.5f, 89.5f);
	const float e1 = CLAMP(MAX(p_elevation_range_deg.x, p_elevation_range_deg.y), 0.5f, 89.5f);
	const float rise = MAX(get_cloud_base_now() - p_eye.y, 1.0f);
	const int nh = MAX(1, int(Math::ceil((h1 - h0) / 2.0f)));
	const int ne = MAX(1, int(Math::ceil(e1 - e0)));
	float best = -1.0f;
	Vector2 out(h0, e0);
	for (int i = 0; i <= nh; i++) {
		const float hr = Math::lerp(h0, h1, float(i) / float(nh));
		const Vector2 dir = fw * Math::cos(Math::deg_to_rad(hr)) + rt * Math::sin(Math::deg_to_rad(hr));
		for (int j = 0; j <= ne; j++) {
			const float el = Math::lerp(e0, e1, float(j) / float(ne));
			const float run = rise / Math::tan(Math::deg_to_rad(el));
			const float c = get_cloud_cover_at(p_eye + Vector3(dir.x, 0.0f, dir.y) * run);
			if (c > best + 1e-3f) {
				best = c;
				out = Vector2(hr, el);
			}
		}
	}
	return out;
}

float WeatherMap3D::get_cloud_base_now() const {
	if (!cloud_regime_from_weather) {
		return cloud_base_height;
	}
	// Cumulus stand on the mixed layer's condensation level: the day's air as convection mixes it, its afternoon
	// temperature over the dew point the vapour keeps all day (Stull 1988). Not the air at the ground now: on a clear
	// night that cools to its dew point inside a shallow inversion (the mist's, the dew's), while the residual layer
	// above keeps the day's air, so the base does not come down to the ground at dawn. The reference is the default
	// air (15 C mean, 45 % humidity) on this day's cycle, whose base cloud_base_height is.
	const float peak = cur_day_max_temperature - cur_temperature;
	const float g0 = Math::log(0.45f) + 17.62f * 15.0f / (243.12f + 15.0f);
	const float lcl_ref = 125.0f * (15.0f + peak - 243.12f * g0 / (17.62f - g0));
	const float gd = Math::log(MAX(cur_humidity, 0.01f)) + 17.62f * cur_temperature / (243.12f + cur_temperature);
	const float lcl = 125.0f * MAX(cur_day_max_temperature - 243.12f * gd / (17.62f - gd), 0.0f);
	// The day's air never lowers it below the ground under the camera (30 m over it; a base at the ground is fog,
	// the mist's), but an authored base below the ground stays: a ridge or plateau in the cloud (hill fog, fog drip).
	float ground = ground_height;
	if (is_inside_tree()) {
		const float g = get_terrain_ground_at(_follow_position());
		if (Math::is_finite(g)) {
			ground = g;
		}
	}
	return MAX(cloud_base_height + lcl - lcl_ref, MIN(cloud_base_height, ground + 30.0f));
}

// Cirrocumulus: the cirrus layer breaks into ripples and grains where the shear across it overcomes its
// stability, Kelvin-Helmholtz billows once the gradient Richardson number Ri = N^2 / S^2 falls toward a few
// (Ludlam 1967; WMO International Cloud Atlas, Cc undulatus; layer-mean Ri over kilometres runs well above the
// local 0.25, so the ramp is 20 to 2). N from the environment's 6.5 K/km lapse at the layer's temperature, S the
// wind aloft's change between the mid and high layers.
float WeatherMap3D::get_cirrocumulus_share() const {
	const Vector3 at = _self_position();
	const float dz = MAX(high_cloud_height - mid_cloud_height, 500.0f);
	const float s = (get_wind_aloft(at, high_cloud_height) - get_wind_aloft(at, mid_cloud_height)).length() / dz;
	const float t_k = MAX(cur_air_temperature - 0.0065f * MAX(high_cloud_height - ground_height, 0.0f), -80.0f) + 273.15f;
	const float n2 = 9.81f / t_k * (0.0098f - 0.0065f);
	const float ri = n2 / MAX(s * s, 1e-12f);
	return 1.0f - Math::smoothstep(2.0f, 20.0f, ri);
}

void WeatherMap3D::set_cloud_regime_from_weather(bool p_enabled) {
	cloud_regime_from_weather = p_enabled;
	_push_sky();
}

void WeatherMap3D::set_cloud_base_height(float p_height) {
	cloud_base_height = p_height;
}

void WeatherMap3D::set_cloud_thickness(float p_thickness) {
	cloud_thickness = MAX(p_thickness, 1.0f);
}

void WeatherMap3D::set_cloud_density(float p_density) {
	cloud_density = MAX(p_density, 0.0f);
}

void WeatherMap3D::set_cloud_shape_scale(float p_scale) {
	cloud_shape_scale = MAX(p_scale, 1.0f);
}

void WeatherMap3D::set_cloud_evolution(bool p_enabled) {
	cloud_evolution = p_enabled;
}

void WeatherMap3D::set_cloud_lifetime(float p_seconds) {
	cloud_lifetime = MAX(p_seconds, 0.0f);
}

void WeatherMap3D::set_cloud_shear(float p_scale) {
	cloud_shear = MAX(p_scale, 0.0f);
}

void WeatherMap3D::set_cloud_size_mix(float p_mix) {
	cloud_size_mix = CLAMP(p_mix, 0.0f, 1.0f);
}

void WeatherMap3D::set_cloud_wind_stretch(float p_scale) {
	cloud_wind_stretch = MAX(p_scale, 0.0f);
}

void WeatherMap3D::set_high_cloud_cover(float p_cover) {
	high_cloud_cover = CLAMP(p_cover, 0.0f, 1.0f);
}

void WeatherMap3D::set_high_cloud_height(float p_height) {
	high_cloud_height = MAX(p_height, 1000.0f);
}

void WeatherMap3D::set_high_cloud_optical_depth(float p_tau) {
	high_cloud_optical_depth = CLAMP(p_tau, 0.0f, 5.0f);
}

void WeatherMap3D::set_mid_cloud_cover(float p_cover) {
	mid_cloud_cover = CLAMP(p_cover, 0.0f, 1.0f);
}

void WeatherMap3D::set_mid_cloud_height(float p_height) {
	mid_cloud_height = MAX(p_height, 1000.0f);
}

void WeatherMap3D::set_mid_cloud_thickness(float p_thickness) {
	mid_cloud_thickness = CLAMP(p_thickness, 50.0f, 3000.0f);
}

void WeatherMap3D::set_mid_cloud_optical_depth(float p_tau) {
	mid_cloud_optical_depth = CLAMP(p_tau, 0.0f, 30.0f);
}

// What the mid sheet eases toward: the base, thinned in dry air and thickened by rain on its way into an
// altostratus sheet (the rain setting the map is easing toward). It never makes rain itself.
float WeatherMap3D::_target_mid_cloud_cover() const {
	const float humid = Math::lerp(0.2f, 1.0f, Math::smoothstep(0.45f, 0.85f, humidity));
	return CLAMP(mid_cloud_cover * humid + 0.5f * Math::smoothstep(0.0f, 4.0f, rain_rate), 0.0f, 1.0f);
}

// What the high sheet eases toward: the base, thinned in dry air (subsiding, clear) and thickened by rain on its
// way (the rain setting the map is easing toward), as cirrus and cirrostratus thicken ahead of a front's rain.
float WeatherMap3D::_target_high_cloud_cover() const {
	const float humid = Math::lerp(0.3f, 1.0f, Math::smoothstep(0.35f, 0.75f, humidity));
	return CLAMP(high_cloud_cover * humid + 0.6f * Math::smoothstep(0.0f, 4.0f, rain_rate), 0.0f, 1.0f);
}

void WeatherMap3D::set_cloud_churn(float p_speed) {
	cloud_churn = MAX(p_speed, 0.0f);
}

void WeatherMap3D::set_cloud_time(double p_seconds) {
	cloud_time = MAX(p_seconds, 0.0);
}

void WeatherMap3D::set_sun_light(const NodePath &p_path) {
	if (sun_light == p_path) {
		return;
	}
	_release_shadow_light();
	sun_light = p_path;
	shadow_timer = cloud_shadow_interval; // bake for it on the next tick
}

void WeatherMap3D::set_cloud_shadow_extent(float p_extent) {
	cloud_shadow_extent = MAX(p_extent, 16.0f);
}

void WeatherMap3D::set_cloud_shadow_resolution(int p_resolution) {
	cloud_shadow_resolution = CLAMP(p_resolution, 16, 2048);
}

void WeatherMap3D::set_cloud_sky_occlusion(bool p_enabled) {
	cloud_sky_occlusion = p_enabled;
	_apply_light_grid();
}

void WeatherMap3D::set_cloud_shadow_interval(float p_seconds) {
	cloud_shadow_interval = MAX(p_seconds, 0.0f);
}

// ---------------------------------------------------------------------------------------------------------
// Clouds

WeatherClouds::State WeatherMap3D::_cloud_state() const {
	WeatherClouds::State st;
	st.base_height = get_cloud_base_now();
	st.thickness = cloud_thickness;
	st.density = cloud_density;
	st.cover = cur_cloud_cover;
	st.type = cur_cloud_type;
	st.variation = cloud_variation;
	st.cover_scale = cloud_scale;
	st.shape_scale = cloud_shape_scale;
	st.drift = cloud_drift;
	if (cloud_shear > 0.0f) {
		// The lean comes from the wind aloft (get_wind_aloft: log law and Ekman veer through the boundary
		// layer, wind_shear_aloft above it): the shear vector across the layer, s = (u_top - u_base) / H.
		// Tissue rising at an updraft w of about 3 m/s is carried s z^2 / (2 w) downwind of the base by
		// height z, so at one thickness the lean is s H^2 / 6: kept under 0.6 H (sheared towers lean, they
		// do not lie down).
		const Vector3 at = _self_position();
		const float h = MAX(cloud_thickness, 1.0f);
		const Vector2 shear = (get_wind_aloft(at, st.base_height + h) - get_wind_aloft(at, st.base_height)) / h;
		const float s = shear.length();
		if (s > 1e-7f) {
			const float lean = MIN(s * h * h / 6.0f, 0.6f * h) * cloud_shear;
			st.shear = shear / s * lean;
		}
	}
	st.size_mix = cloud_size_mix;
	st.high_cover = cur_high_cloud_cover;
	st.high_height = high_cloud_height;
	st.high_tau = high_cloud_optical_depth;
	st.high_drift = high_cloud_drift;
	st.contrail_wind = get_wind_aloft(_self_position(), 10500.0f);
	st.clock = float(Math::fmod(cloud_time, 86400.0));
	st.mid_cover = cur_mid_cloud_cover;
	st.mid_height = mid_cloud_height;
	st.mid_thickness = mid_cloud_thickness;
	st.mid_tau = mid_cloud_optical_depth;
	st.mid_drift = mid_cloud_drift;
	{
		const Vector2 w = get_wind_aloft(_self_position(), mid_cloud_height);
		st.mid_dir = w.length_squared() > 1e-6f ? w.normalized() : Vector2(1, 0);
	}
	{
		const Vector2 w = get_wind_aloft(_self_position(), high_cloud_height);
		st.high_dir = w.length_squared() > 1e-6f ? w.normalized() : Vector2(1, 0);
	}
	st.high_cc = get_cirrocumulus_share();
	st.rain_slant = cur_wind_direction * (cur_wind_speed / 7.0f);
	{
		// A storm's shaft is the trail of drops its cell let go while it rode the steering wind (get_cloud_steering): each
		// drop falls with the air round it, so against the cell it drifts by the difference between the wind it falls
		// through and the cell's own motion, and the trail slopes by the shear alone (Marshall 1953, "Precipitation
		// trajectories and patterns"). With the logarithmic profile, the mean wind from the ground to the base H is
		// u10 (ln(H / z0) - 1) / ln(10 / z0), a little under the steering wind at 1 km: the foot trails a few hundred
		// metres upwind of the cell, where the drops' full fall in the wind put it kilometres downwind of the rain the
		// ground gets (the ground's rain is under the cell).
		const float z0 = MAX(cur_roughness, 1e-5f);
		const float h = MAX(st.base_height - ground_height, 50.0f);
		const float u_mean = cur_wind_speed * (Math::log(h / z0) - 1.0f) / Math::log(10.0f / z0);
		st.storm_slant = cur_wind_direction * ((u_mean - get_cloud_steering().length()) / 7.0f);
	}
	st.storm_dir = cur_wind_direction.length_squared() > 1e-8f ? cur_wind_direction.normalized() : Vector2(1, 0);
	{
		// The strongest effectors and the brightest lights, at most eight of each.
		LocalVector<Pair<float, const CloudEffector *>> ef;
		for (const KeyValue<int, CloudEffector> &kv : cloud_effectors) {
			ef.push_back(Pair<float, const CloudEffector *>(-Math::abs(kv.value.strength) * kv.value.radius, &kv.value));
		}
		ef.sort_custom<PairSort<float, const CloudEffector *>>();
		for (uint32_t i = 0; i < ef.size() && st.effector_count < WeatherClouds::MAX_CLOUD_EFFECTORS; i++) {
			const CloudEffector &e = *ef[i].second;
			float *o = st.effectors[st.effector_count++];
			o[0] = e.position.x + cloud_drift.x;
			o[1] = e.position.y;
			o[2] = e.position.z + cloud_drift.y;
			o[3] = e.radius;
			o[4] = e.strength;
		}
		// The fires' lights share the budget by brightness: a scene's own light is dropped only for a brighter fire.
		LocalVector<Pair<float, const CloudLight *>> li;
		for (const KeyValue<int, CloudLight> &kv : cloud_lights) {
			li.push_back(Pair<float, const CloudLight *>(-kv.value.energy, &kv.value));
		}
		for (const CloudLight &l : fire_cloud_lights) {
			li.push_back(Pair<float, const CloudLight *>(-l.energy, &l));
		}
		li.sort_custom<PairSort<float, const CloudLight *>>();
		for (uint32_t i = 0; i < li.size() && st.light_count < WeatherClouds::MAX_CLOUD_LIGHTS; i++) {
			const CloudLight &l = *li[i].second;
			const Color c = l.color.srgb_to_linear();
			float *o = st.lights[st.light_count++];
			o[0] = l.position.x;
			o[1] = l.position.y;
			o[2] = l.position.z;
			o[3] = l.reach;
			o[4] = c.r * l.energy;
			o[5] = c.g * l.energy;
			o[6] = c.b * l.energy;
		}
		// The towns' upward light (Garstang, "Model for artificial night-sky illumination", PASP 1986): the lamps' flux
		// reflected by the ground, G (1 - F) of it, leaves the town's disc as a Lambertian exitance; the share F sent
		// directly upward has an intensity rising toward the horizon, (F / 2 pi) 0.554 psi^4 of the flux per steradian.
		for (const KeyValue<int, TownLight> &kv : town_lights) {
			if (st.town_count >= WeatherClouds::MAX_TOWNS) {
				break;
			}
			const TownLight &t = kv.value;
			const Vector3 c = _town_color(t.temperature);
			float *o = st.towns[st.town_count++];
			o[0] = t.position.x;
			o[1] = t.position.y;
			o[2] = t.position.z;
			o[3] = t.radius;
			const float m = town_ground_reflectance * (1.0f - town_direct_share) * t.lumens / (Math::PI * t.radius * t.radius);
			const float k = t.lumens * 0.554f * town_direct_share / Math::TAU;
			o[4] = c.x * m;
			o[5] = c.y * m;
			o[6] = c.z * m;
			o[7] = c.x * k;
			o[8] = c.y * k;
			o[9] = c.z * k;
		}
	}
	if (wave_clouds && mountain_waves.derived) {
		st.wave_eta = mountain_waves.eta;
		st.wave_n = mountain_waves.resolution;
		st.wave_corner = mountain_waves.rect().position;
		st.wave_size = mountain_waves.extent;
		for (int i = 0; i < WeatherMountainWaves::LEVELS; i++) {
			st.wave_levels[i] = mountain_waves.levels[i];
		}
		st.wave_y0 = wave_slab_now.x;
		st.wave_y1 = wave_slab_now.y;
		st.wave_y2 = wave_slab_now.z;
		st.wave_y3 = wave_slab_now.w;
	}
	if (lake_effect_snow && lake_effect.derived && lake_params_now.x > 0.0f) {
		st.lake_field = lake_effect.field;
		st.lake_n = lake_effect.resolution;
		st.lake_corner = lake_effect.rect().position;
		st.lake_size = lake_effect.extent;
		st.lake_params = lake_params_now;
		st.lake_dir = lake_effect.wind_dir;
	}
	if (cell_dust.size() == resolution * resolution) {
		for (int i = 0; i < cell_dust.size(); i++) {
			if (cell_dust[i] > 0.01f) {
				const float h = cell_dust_head.size() == cell_dust.size() ? cell_dust_head[i] : 0.0f;
				st.dust_top = MAX(st.dust_top, dust_layer_depth * (1.0f + 0.75f * h));
				st.dust_column = MAX(st.dust_column, cell_dust[i]);
			}
		}
	}
	// The column's reference air is the day's mean at the ground, not the air there now: the day's cycle stays in the
	// boundary layer, and on a clear night only a shallow inversion cools to its dew point while the air above keeps
	// the day's vapour (Stull 1988). Read from the air now, every humid dawn saturated the whole profile and the lee
	// waves raised a mountain of lenses.
	st.air_t0 = cur_temperature;
	st.air_rh0 = CLAMP(cur_humidity, 0.01f, 1.0f);
	st.scud = WeatherClouds::scud_share(st.air_rh0, cur_rain_rate);
	// Stratocumulus cells line up along the boundary layer's wind into rolls once it mixes the layer.
	st.sc_dir = cur_wind_direction.length_squared() > 1e-8f ? cur_wind_direction.normalized() : Vector2(1, 0);
	st.sc_roll = 1.0f + 1.0f * Math::smoothstep(4.0f, 9.0f, cur_wind_speed);
	st.stretch_dir = st.sc_dir;
	st.stretch = _cloud_stretch();
	st.air_y0 = ground_height;
	st.evolve = _cloud_evolve();
	if (cloud_evolution) {
		// The shape noise's second read slides against the first at cloud_churn (m/s, in its own texture's
		// units), and the sky's finer detail noise rises at twice it; wrapped, since every noise tiles.
		const double a = double(cloud_churn) * cloud_time / double(cloud_shape_scale);
		st.shift = Vector2(float(Math::fmod(a * 0.618034 * 0.6, 1.0)), float(Math::fmod(a * 0.618034 * 0.8, 1.0)));
		st.rise_detail = float(Math::fmod(a * 2.0 * 8.0, 1.0));
	}
	for (const Storm &s : storms) {
		const float env = _storm_weight(s);
		if (env <= 0.0f || st.storm_count >= WeatherClouds::MAX_STORMS) {
			continue;
		}
		float *o = st.storms[st.storm_count++];
		o[0] = s.position.x;
		o[1] = s.position.y;
		o[2] = s.radius;
		o[3] = s.cloud_cover * env;
		st.storm_id[st.storm_count - 1] = s.id;
		// Its base takes over from the map's in its first quarter: at once, every cloud within four radii jumped to it
		// when it was born, and back when it was gone.
		st.storm_base[st.storm_count - 1] = s.cloud_base > 0.0f ? Math::lerp(st.base_height, s.cloud_base, Math::smoothstep(0.0f, 0.25f, env)) : 0.0f;
		st.storm_rain[st.storm_count - 1] = s.rain_rate * env;
		st.storm_outflow[st.storm_count - 1] = s.fire ? 0.0f : s.outflow;
		st.storm_deep[st.storm_count - 1] = s.deep;
		st.storm_type[st.storm_count - 1] = s.type;
		// The weather's one rain/snow split (rain_fraction of the air's temperature and humidity), at the ground under it.
		const float share = get_rain_share_at(Vector3(s.position.x, ground_height, s.position.y));
		st.storm_snow[st.storm_count - 1] = Math::is_finite(share) ? CLAMP(1.0f - share, 0.0f, 1.0f) : 0.0f;
	}
	_cloud_state_cover_map(st);
	st.update_top_max();
	return st;
}

// The CPU's clouds read the sky's cover map (the pair and blend _apply_cover_map gives the sky), so the cloud
// shadows, the light grid and every density query match the sky's clouds, and the two cover noises, most of those
// bakes' time, become two filtered reads. Env BERLENGA_CLOUD_CPU_COVER_MAP=0 computes the noises (A/B).
void WeatherMap3D::_cloud_state_cover_map(WeatherClouds::State &r_st) const {
	static const bool enabled = OS::get_singleton()->get_environment("BERLENGA_CLOUD_CPU_COVER_MAP") != "0";
	if (!enabled || !cloud_cover_map) {
		return;
	}
	const float e = r_st.evolve;
	const Vector2 scales(cloud_scale, cloud_shape_scale);
	const CoverMap &a = cover_maps[0];
	const CoverMap &b = cover_maps[1];
	const int n = kCoverMapResolution;
	if (!a.valid || !b.valid || a.scales != scales || b.scales != scales || a.data.size() != n * n * 2 || b.data.size() != n * n * 2) {
		return;
	}
	float blend;
	if (a.evolve == e && b.evolve == e) {
		blend = 1.0f;
	} else if (e >= a.evolve && e <= b.evolve && b.evolve > a.evolve) {
		blend = (e - a.evolve) / (b.evolve - a.evolve);
	} else {
		return;
	}
	r_st.cover_map_a = a.data;
	r_st.cover_map_b = b.data;
	r_st.cover_map_a_rect = Vector4(a.corner_v.x, a.corner_v.y, a.corner_u.x, a.corner_u.y);
	r_st.cover_map_b_rect = Vector4(b.corner_v.x, b.corner_v.y, b.corner_u.x, b.corner_u.y);
	r_st.cover_map_size = n * kCoverMapTexel;
	r_st.cover_map_blend = blend;
	r_st.cover_map_n = n;
}

float WeatherMap3D::get_cloud_top_at(Vector3 p_position) const {
	const WeatherClouds::State st = _cloud_state();
	const Vector2 xz(p_position.x, p_position.z);
	// Under a storm's anvil the column reaches the storm's height.
	return WeatherClouds::base_at(st, xz) + WeatherClouds::top_height(st, MAX(WeatherClouds::cover_type_at(st, xz).y, WeatherClouds::storm_column_type(st, xz)));
}

float WeatherMap3D::get_cloud_base_at(Vector3 p_position) const {
	return WeatherClouds::base_at(_cloud_state(), Vector2(p_position.x, p_position.z));
}

float WeatherMap3D::get_cloud_density_at(Vector3 p_position) const {
	return WeatherClouds::extinction_at(_cloud_state(), p_position);
}

namespace {

// PERF_FEATURES' cloud_bakes, cloud_bakes_drawn and cloud_bake_us: the rounds, those whose clouds were drawn once for all
// samples, and the workers' time.
void count_cloud_bake(const WeatherClouds::CellTable &p_table) {
	perf_feature_add(PERF_CLOUD_BAKES, 1);
	if (p_table.size.x > 0) {
		perf_feature_add(PERF_CLOUD_BAKES_DRAWN, 1);
	}
}

struct CloudBakeTime {
	const uint64_t from = OS::get_singleton()->get_ticks_usec();
	~CloudBakeTime() { perf_feature_add(PERF_CLOUD_BAKE_US, OS::get_singleton()->get_ticks_usec() - from); }
};

} // namespace

// One row of the cloud shadow: for each texel, the line through it along the sun crosses the cloud
// layer, and the optical depth along it gives the sun's transmittance (Frostbite's cloud shadow
// texture), stored sRGB-encoded as projectors are sampled. Clouds hardly absorb: what they scatter
// mostly goes on forward, so the light under a cloud is its diffuse transmission in the two-stream
// approximation, 1 / (1 + 3/4 (1 - g) tau) with g = 0.85 (Bohren 1987), not exp(-tau).
void WeatherMap3D::ShadowBake::draw_cells() {
	if (cells.drawn.is_set()) {
		return;
	}
	MutexLock lock(cells.mutex);
	if (cells.drawn.is_set()) {
		return;
	}
	// Where the lines along the sun through the map's corners meet the layer's bottom and top, and there as far as the
	// shear moves the samples.
	Vector2 points[16];
	int count = 0;
	const float size = texel * resolution;
	const Vector2 so = WeatherClouds::shear_offset(state, state.top_max, state.base_min);
	for (int k = 0; k < 8; k++) {
		const Vector3 p0 = axis_u * (corner.x + ((k & 1) ? size : 0.0f)) + axis_v * (corner.y + ((k & 2) ? size : 0.0f));
		const Vector3 p = p0 + to_sun * ((((k & 4) ? state.top_max : state.base_min) - p0.y) / to_sun.y);
		points[count++] = Vector2(p.x, p.z);
		points[count++] = Vector2(p.x - so.x, p.z - so.y);
	}
	cells.table.build(state, points, count);
	state.cell_table = &cells.table;
	count_cloud_bake(cells.table);
	cells.drawn.set();
}

void WeatherMap3D::ShadowBake::row(uint32_t p_row, void *) {
	const CloudBakeTime time;
	draw_cells();
	const int n = resolution;
	const float b = corner.y + (int(p_row) + 0.5f) * texel;
	for (int x = 0; x < n; x++) {
		const float a = corner.x + (x + 0.5f) * texel;
		const Vector3 p0 = axis_u * a + axis_v * b;
		const float s0 = (state.base_min - p0.y) / to_sun.y;
		const float s1 = (state.top_max - p0.y) / to_sun.y;
		const float ds = (s1 - s0) / steps;
		float tau = 0.0f;
		for (int i = 0; i < steps; i++) {
			tau += WeatherClouds::extinction_at(state, p0 + to_sun * (s0 + (i + 0.5f) * ds)) * ds;
		}
		// The high sheet shades by its own optical depth along the sun's path (thin ice cloud, forward
		// scattering with g about 0.75), not by adding to the low cover.
		float tau_h = 0.0f;
		if (state.high_cover > 0.001f || state.storm_count > 0) {
			const Vector3 ph = p0 + to_sun * ((state.high_height - p0.y) / to_sun.y);
			tau_h = WeatherClouds::high_tau_at(state, Vector2(ph.x, ph.z)) / MAX(to_sun.y, 0.05f);
		}
		// The mid sheet likewise by its own optical depth (water droplets, g about 0.85, as the low clouds).
		float tau_m = 0.0f;
		if (state.mid_cover > 0.001f || state.storm_count > 0) {
			const Vector3 pm = p0 + to_sun * ((state.mid_height - p0.y) / to_sun.y);
			tau_m = WeatherClouds::mid_tau_at(state, Vector2(pm.x, pm.z)) / MAX(to_sun.y, 0.05f);
		}
		tau += tau_m;
		// Wave clouds: a few steps through their slab along the sun.
		for (int sl = 0; sl < 2; sl++) {
			const float ya = sl == 0 ? state.wave_y0 : state.wave_y2;
			const float yb = sl == 0 ? state.wave_y1 : state.wave_y3;
			if (yb <= ya) {
				continue;
			}
			const float w0 = (ya - p0.y) / to_sun.y;
			const float dw = (yb - ya) / to_sun.y / 8.0f;
			for (int i = 0; i < 8; i++) {
				tau += WeatherClouds::wave_extinction_at(state, p0 + to_sun * (w0 + (i + 0.5f) * dw)) * dw;
			}
		}
		const float t = 1.0f / (1.0f + 0.75f * (1.0f - 0.85f) * tau + 0.75f * (1.0f - 0.75f) * tau_h);
		const int k = int(p_row) * n + x;
		transmittance_w[k] = t;
		if (sky) {
			bytes_w[k * 4 + 0] = uint8_t(CLAMP(int(Math::exp(-tau - tau_h) * 255.0f + 0.5f), 0, 255));
			bytes_w[k * 4 + 1] = uint8_t(CLAMP(int(t * 255.0f + 0.5f), 0, 255));
			bytes_w[k * 4 + 2] = 0;
			bytes_w[k * 4 + 3] = 255;
			continue;
		}
		const float srgb = t <= 0.0031308f ? 12.92f * t : 1.055f * Math::pow(t, 1.0f / 2.4f) - 0.055f;
		const uint8_t v = uint8_t(CLAMP(int(srgb * 255.0f + 0.5f), 0, 255));
		bytes_w[k * 4 + 0] = v;
		bytes_w[k * 4 + 1] = v;
		bytes_w[k * 4 + 2] = v;
		// 254 marks a cloud map: the volumetric fog takes the beam, exp(-tau), back out of it (the surfaces
		// lose a 0.4%).
		bytes_w[k * 4 + 3] = 254;
	}
}

// The light the sky takes its sun from, for what is baked for the sky alone (the clouds' shadow in the air, the light
// grid): sun_light, else the clock's sun, else the first visible directional light the sky shows. sun_light itself stays
// empty: a light named there also gets the clouds' shadow on the ground.
const DirectionalLight3D *WeatherMap3D::_sky_sun() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	if (!sun_light.is_empty()) {
		return Object::cast_to<DirectionalLight3D>(get_node_or_null(sun_light));
	}
	const Node *clock = _sky_clock_node();
	if (clock) {
		const DirectionalLight3D *sun = Object::cast_to<DirectionalLight3D>(clock->get_node_or_null(clock->get(SNAME("sun_light"))));
		if (sun) {
			return sun;
		}
	}
	auto shown = [](const DirectionalLight3D *p_light) {
		return p_light && p_light->is_inside_tree() && p_light->is_visible_in_tree() && p_light->get_sky_mode() != DirectionalLight3D::SKY_MODE_LIGHT_ONLY;
	};
	const DirectionalLight3D *found = Object::cast_to<DirectionalLight3D>(ObjectDB::get_instance(sky_sun_found));
	if (shown(found)) {
		return found;
	}
	// The bakes ask on every tick while there is none: look through the scene once a second at most.
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (sky_sun_searched != 0 && now - sky_sun_searched < 1000) {
		return nullptr;
	}
	sky_sun_searched = MAX(now, uint64_t(1));
	sky_sun_found = ObjectID();
	const TypedArray<Node> lights = get_tree()->get_root()->find_children("*", "DirectionalLight3D", true, false);
	for (int i = 0; i < lights.size(); i++) {
		const DirectionalLight3D *light = Object::cast_to<DirectionalLight3D>(lights[i]);
		if (shown(light) && light->get_world_3d() == get_world_3d()) {
			sky_sun_found = light->get_instance_id();
			return light;
		}
	}
	return nullptr;
}

void WeatherMap3D::_start_shadow_bake() {
	shadow_timer = 0.0;
	DirectionalLight3D *light = Object::cast_to<DirectionalLight3D>(get_node_or_null(sun_light));
	if (!light || !is_inside_tree()) {
		return;
	}
	const Basis basis = light->get_global_basis().orthonormalized();
	const Vector3 to_sun = basis.get_column(2);
	if (to_sun.y < 0.02f) {
		return; // the sun is down: nothing to shadow
	}
	WeatherClouds::shape_noise(); // made once, before the threads read it
	if (!shadow_bake) {
		shadow_bake = memnew(ShadowBake);
	}
	ShadowBake &sb = *shadow_bake;
	sb.state = _cloud_state();
	sb.cells.drawn.clear();
	sb.axis_u = basis.get_column(0);
	sb.axis_v = -basis.get_column(1);
	sb.to_sun = to_sun;
	sb.resolution = cloud_shadow_resolution;
	sb.texel = cloud_shadow_extent / cloud_shadow_resolution;
	const Vector3 c = _follow_position();
	const Vector2 center(c.dot(sb.axis_u), c.dot(sb.axis_v));
	sb.corner = (Vector2(Math::floor(center.x / sb.texel), Math::floor(center.y / sb.texel)) - Vector2(sb.resolution / 2, sb.resolution / 2)) * sb.texel;
	sb.transmittance.resize(sb.resolution * sb.resolution);
	sb.bytes.resize(sb.resolution * sb.resolution * 4);
	sb.transmittance_w = sb.transmittance.ptrw();
	sb.bytes_w = sb.bytes.ptrw();
	shadow_task = WorkerThreadPool::get_singleton()->add_template_group_task(shadow_bake, &ShadowBake::row, (void *)nullptr, sb.resolution, -1, false, String("Cloud shadow"));
}

void WeatherMap3D::_finish_shadow_bake(bool p_discard) {
	if (shadow_task == WorkerThreadPool::INVALID_TASK_ID) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(shadow_task);
	shadow_task = WorkerThreadPool::INVALID_TASK_ID;
	if (p_discard || !shadow_bake) {
		return;
	}
	const ShadowBake &sb = *shadow_bake;
	shadow_axis_u = sb.axis_u;
	shadow_axis_v = sb.axis_v;
	shadow_corner = sb.corner;
	shadow_drift = sb.state.drift;
	shadow_size = sb.texel * sb.resolution;
	shadow_res = sb.resolution;
	shadow_values = sb.transmittance;
	const bool same = shadow_image.is_valid() && shadow_image->get_width() == sb.resolution;
	shadow_image = Image::create_from_data(sb.resolution, sb.resolution, false, Image::FORMAT_RGBA8, sb.bytes);
	if (shadow_texture.is_null()) {
		shadow_texture = ImageTexture::create_from_image(shadow_image);
	} else if (same) {
		shadow_texture->update(shadow_image);
	} else {
		shadow_texture->set_image(shadow_image);
	}
	_apply_shadow();
}

void WeatherMap3D::update_cloud_shadow() {
	_finish_shadow_bake(true);
	_start_shadow_bake();
	_finish_shadow_bake(false);
	_finish_sky_shadow_bake(true);
	_start_sky_shadow_bake();
	_finish_sky_shadow_bake(false);
	_finish_light_grid_bake(true);
	_start_light_grid_bake();
	_finish_light_grid_bake(false);
}

void WeatherMap3D::_start_sky_shadow_bake() {
	const DirectionalLight3D *light = _sky_sun();
	if (!light || !is_inside_tree() || WeatherSkyMaterial::find_for(this).is_null()) {
		return; // tried again next tick: the first bake waits for the sky, not for a period
	}
	sky_shadow_timer = 0.0;
	const Basis basis = light->get_global_basis().orthonormalized();
	const Vector3 to_sun = basis.get_column(2);
	if (to_sun.y < 0.02f) {
		return;
	}
	WeatherClouds::shape_noise();
	if (!sky_shadow_bake) {
		sky_shadow_bake = memnew(ShadowBake);
	}
	ShadowBake &sb = *sky_shadow_bake;
	sb.sky = true;
	sb.steps = 16;
	sb.state = _cloud_state();
	sb.cells.drawn.clear();
	sb.axis_u = basis.get_column(0);
	sb.axis_v = -basis.get_column(1);
	sb.to_sun = to_sun;
	sb.resolution = kSkyShadowResolution;
	sb.texel = kSkyShadowExtent / kSkyShadowResolution;
	const Vector3 c = _follow_position();
	const Vector2 center(c.dot(sb.axis_u), c.dot(sb.axis_v));
	sb.corner = (Vector2(Math::floor(center.x / sb.texel), Math::floor(center.y / sb.texel)) - Vector2(sb.resolution / 2, sb.resolution / 2)) * sb.texel;
	sb.transmittance.resize(sb.resolution * sb.resolution);
	sb.bytes.resize(sb.resolution * sb.resolution * 4);
	sb.transmittance_w = sb.transmittance.ptrw();
	sb.bytes_w = sb.bytes.ptrw();
	sky_shadow_task = WorkerThreadPool::get_singleton()->add_template_group_task(sky_shadow_bake, &ShadowBake::row, (void *)nullptr, sb.resolution, -1, false, String("Sky cloud shadow"));
}

void WeatherMap3D::_finish_sky_shadow_bake(bool p_discard) {
	if (sky_shadow_task == WorkerThreadPool::INVALID_TASK_ID) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(sky_shadow_task);
	sky_shadow_task = WorkerThreadPool::INVALID_TASK_ID;
	if (p_discard || !sky_shadow_bake) {
		return;
	}
	const ShadowBake &sb = *sky_shadow_bake;
	sky_shadow_axis_u = sb.axis_u;
	sky_shadow_axis_v = sb.axis_v;
	sky_shadow_corner = sb.corner;
	sky_shadow_drift = sb.state.drift;
	Ref<Image> img = Image::create_from_data(sb.resolution, sb.resolution, false, Image::FORMAT_RGBA8, sb.bytes);
	img->generate_mipmaps(); // the sky averages the far ground's shadow over a pixel's footprint
	if (sky_shadow_texture.is_null()) {
		sky_shadow_texture = ImageTexture::create_from_image(img);
	} else {
		sky_shadow_texture->update(img);
	}
	_apply_sky_shadow();
}

void WeatherMap3D::_apply_sky_shadow() {
	if (sky_shadow_texture.is_null() || active != this) {
		return;
	}
	Ref<WeatherSkyMaterial> sky_material = WeatherSkyMaterial::find_for(this);
	if (sky_material.is_null()) {
		return;
	}
	const Vector2 d = cloud_drift - sky_shadow_drift;
	const Vector3 d3(d.x, 0.0f, d.y);
	const Vector2 corner = sky_shadow_corner + Vector2(d3.dot(sky_shadow_axis_u), d3.dot(sky_shadow_axis_v));
	sky_material->set_cloud_shadow_map(sky_shadow_texture, sky_shadow_axis_u, sky_shadow_axis_v, corner, kSkyShadowExtent);
}

// The light grid's value at a point of a level: the nearest voxel's; negative off the box. Not bilinear: each level
// reads the one above, so a filter there blurred the optical depth again at every level (about 700 m after 32),
// smearing the clouds' depth into the clear paths between them, and a sunlit edge against a low sun lost its bright
// rim. The nearest voxel moves a value by at most half a texel per level instead, and keeps it sharp.
float WeatherMap3D::LightGridBake::above(int p_level, float p_x, float p_z) const {
	const int n = kLightGridResolution;
	const int x = int(Math::floor((p_x - corner.x) / texel));
	const int z = int(Math::floor((p_z - corner.y) / texel));
	if (x < 0 || z < 0 || x >= n || z >= n) {
		return -1.0f;
	}
	return tau[(p_level * n + z) * n + x];
}

// One row of the level being baked. Each voxel's optical depth toward the sun out of the layer: its path up to
// the next level's height, marched, plus the next level's (already baked) value where the path meets it. Off
// the box's side, or from the top level, the path is marched the rest of the way (to 24 km).
void WeatherMap3D::LightGridBake::draw_cells() {
	if (cells.drawn.is_set()) {
		return;
	}
	MutexLock lock(cells.mutex);
	if (cells.drawn.is_set()) {
		return;
	}
	// The box, and as far toward the sun as its paths run inside it, up to a sixth of its width (past it a sample draws
	// its own cells).
	Vector2 points[16];
	int count = 0;
	const float size = texel * kLightGridResolution;
	const Vector2 so = WeatherClouds::shear_offset(state, state.top_max, state.base_min);
	const Vector2 along = (Vector2(to_sun.x, to_sun.z) * ((y1 - y0) / to_sun.y)).limit_length(size / 6.0f);
	for (int k = 0; k < 8; k++) {
		const Vector2 p = corner + Vector2((k & 1) ? size : 0.0f, (k & 2) ? size : 0.0f) + ((k & 4) ? along : Vector2());
		points[count++] = p;
		points[count++] = p - so;
	}
	cells.table.build(state, points, count);
	state.cell_table = &cells.table;
	if (evolving) {
		cells_ahead.table.build(state_ahead, points, count);
		state_ahead.cell_table = &cells_ahead.table;
	}
	count_cloud_bake(cells.table);
	cells.drawn.set();
}

// Whether there is cloud at a point, now or at the grid's last read.
bool WeatherMap3D::LightGridBake::occupied_at(const Vector3 &p_pos) const {
	return WeatherClouds::extinction_at(state, p_pos) > 0.0f || (evolving && WeatherClouds::extinction_at(state_ahead, p_pos) > 0.0f);
}

void WeatherMap3D::LightGridBake::row(uint32_t p_row, void *) {
	const CloudBakeTime time;
	draw_cells();
	const int n = kLightGridResolution;
	const float dy = (y1 - y0) / kLightGridLevels;
	const float y = y0 + (level + 0.5f) * dy;
	const float reach = dy / to_sun.y; // along the path, to the next level
	const int steps = CLAMP(int(Math::ceil(reach / 128.0f)), 1, 16);
	const float step = reach / steps;
	// Neighbouring voxels share two of their lower faces' corners: the last voxel's, 0 or 1, -1 where it didn't look.
	int8_t shared[2] = { -1, -1 };
	for (int xi = 0; xi < n; xi++) {
		const Vector3 p(corner.x + (xi + 0.5f) * texel, y, corner.y + (p_row + 0.5f) * texel);
		float t = 0.0f;
		float rest = -1.0f;
		if (level + 1 < kLightGridLevels) {
			const Vector3 q = p + to_sun * reach;
			rest = above(level + 1, q.x, q.z);
		}
		if (rest >= 0.0f) {
			for (int k = 0; k < steps; k++) {
				t += WeatherClouds::extinction_at(state, p + to_sun * ((k + 0.5f) * step)) * step;
			}
			t += rest;
		} else {
			float d = 0.0f;
			float s = 64.0f;
			while (d < 24000.0f) {
				const Vector3 q = p + to_sun * (d + 0.5f * s);
				if (q.y > state.top_max) {
					break;
				}
				t += WeatherClouds::extinction_at(state, q) * s;
				d += s;
				s = MIN(s * 2.0f, 512.0f);
			}
		}
		tau_w[(level * n + int(p_row)) * n + xi] = t;
		const float sigma = WeatherClouds::extinction_at(state, p);
		{
			// Occupancy: the centre and the lower face's corners (Unreal samples voxel corners for its empty-space
			// grid), now and at the grid's last read; the dilation in LightGridBake::build_skip covers what falls between.
			const float yb = y0 + level * dy;
			int8_t corners[4] = { shared[0], -1, shared[1], -1 };
			bool occ = sigma > 0.0f || (evolving && WeatherClouds::extinction_at(state_ahead, p) > 0.0f);
			for (int k = 0; k < 4 && !occ; k++) {
				if (corners[k] < 0) {
					corners[k] = occupied_at(Vector3(p.x + ((k & 1) ? 0.5f : -0.5f) * texel, yb, p.z + ((k & 2) ? 0.5f : -0.5f) * texel)) ? 1 : 0;
				}
				occ = corners[k] > 0;
			}
			shared[0] = corners[1];
			shared[1] = corners[3];
			occupied_w[(level * n + int(p_row)) * n + xi] = occ ? 1 : 0;
		}
		lit_w[(level * n + int(p_row)) * n + xi] = (1.0f - Math::exp(-sigma * texel)) / (1.0f + 0.75f * (1.0f - 0.85f) * t);
		sigma_w[(level * n + int(p_row)) * n + xi] = sigma;
		if (level == 0) {
			// The sheets and wave clouds over the column, straight up (as the cloud shadow adds them). The high
			// sheet's ice scatters less forward (g 0.75 against 0.85): its depth counts 0.1875 / 0.1125 times in
			// the two-stream term, so it is stored as that much water cloud.
			const Vector2 xz(p.x, p.z);
			float tau = 0.0f;
			float moment = 0.0f;
			if (state.mid_cover > 0.001f || state.storm_count > 0) {
				const float tm = WeatherClouds::mid_tau_at(state, xz);
				tau += tm;
				moment += tm * state.mid_height;
			}
			if (state.high_cover > 0.001f || state.storm_count > 0) {
				const float th = WeatherClouds::high_tau_at(state, xz) * (0.1875f / 0.1125f);
				tau += th;
				moment += th * state.high_height;
			}
			for (int sl = 0; sl < 2; sl++) {
				const float ya = sl == 0 ? state.wave_y0 : state.wave_y2;
				const float yb = sl == 0 ? state.wave_y1 : state.wave_y3;
				if (yb <= ya) {
					continue;
				}
				const float dw = (yb - ya) / 6.0f;
				for (int i = 0; i < 6; i++) {
					const float yw = ya + (i + 0.5f) * dw;
					const float tw = WeatherClouds::wave_extinction_at(state, Vector3(p.x, yw, p.z)) * dw;
					tau += tw;
					moment += tw * yw;
				}
			}
			sheets_w[(int(p_row) * n + xi) * 2 + 0] = tau;
			sheets_w[(int(p_row) * n + xi) * 2 + 1] = moment;
		}
	}
}

void WeatherMap3D::_start_light_grid_bake() {
	const DirectionalLight3D *light = _sky_sun();
	if (!light || !is_inside_tree() || WeatherSkyMaterial::find_for(this).is_null()) {
		return; // tried again next tick: the first bake waits for the sky, not for a period
	}
	light_grid_timer = 0.0;
	const Vector3 to_sun = light->get_global_basis().orthonormalized().get_column(2);
	if (to_sun.y < 0.02f) {
		return;
	}
	WeatherClouds::shape_noise();
	if (!light_grid_bake) {
		light_grid_bake = memnew(LightGridBake);
	}
	LightGridBake &lb = *light_grid_bake;
	lb.state = _cloud_state();
	lb.cells.drawn.clear();
	lb.to_sun = to_sun;
	lb.texel = kLightGridExtent / kLightGridResolution;
	const Vector3 c = _follow_position();
	lb.corner = (Vector2(Math::floor(c.x / lb.texel), Math::floor(c.z / lb.texel)) - Vector2(kLightGridResolution / 2, kLightGridResolution / 2)) * lb.texel;
	lb.y0 = lb.state.base_min;
	lb.y1 = MAX(lb.state.top_max, lb.y0 + 100.0f);
	lb.tau.resize(kLightGridResolution * kLightGridResolution * kLightGridLevels);
	lb.tau_w = lb.tau.ptrw();
	lb.lit.resize(kLightGridResolution * kLightGridResolution * kLightGridLevels);
	lb.lit_w = lb.lit.ptrw();
	lb.sigma.resize(kLightGridResolution * kLightGridResolution * kLightGridLevels);
	lb.sigma_w = lb.sigma.ptrw();
	lb.sheets.resize(kLightGridResolution * kLightGridResolution * 2);
	lb.sheets_w = lb.sheets.ptrw();
	lb.ground_y = c.y;
	lb.occupied.resize(kLightGridResolution * kLightGridResolution * kLightGridLevels);
	lb.occupied_w = lb.occupied.ptrw();
	lb.state_ahead = lb.state;
	lb.evolving = lb.state.evolve >= 0.0f;
	// The grid is last read about two bake periods after this one starts (the next bake, a level a frame, then its
	// swap): it bounds the clouds over kSkipGridWindow seconds of their evolution from now.
	if (lb.evolving) {
		lb.state_ahead.evolve += time_scale * kSkipGridWindow / MAX(cloud_lifetime, 1.0f);
	}
	lb.level = kLightGridLevels - 1;
	_launch_light_grid_level();
}

void WeatherMap3D::_launch_light_grid_level() {
	// The first grid at high priority: until it lands the sky marches without it (its light levels and the empty-space
	// skip), at twice the cost, and a low priority task waits behind a scene's long loading jobs.
	light_grid_task = WorkerThreadPool::get_singleton()->add_template_group_task(light_grid_bake, &LightGridBake::row, (void *)nullptr, kLightGridResolution, -1, light_grid_texture.is_null(), String("Cloud light grid"));
}

// A level a frame (Nubis amortises its grid over frames too): each level needs the one above it done. After the
// bottom level, the grid's filters, the empty-space grid and the cloud sky map run on the pool as a last stage (three
// independent items), and the main thread only uploads what they made: done here they held one physics tick 80-90 ms
// about every 10 s (13 Dec 2026).
void WeatherMap3D::_step_light_grid_bake() {
	if (light_grid_task == WorkerThreadPool::INVALID_TASK_ID || !WorkerThreadPool::get_singleton()->is_group_task_completed(light_grid_task)) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(light_grid_task);
	light_grid_task = WorkerThreadPool::INVALID_TASK_ID;
	LightGridBake &lb = *light_grid_bake;
	if (lb.level > 0) {
		lb.level--;
		_launch_light_grid_level();
		return;
	}
	if (lb.level == 0) {
		_launch_light_grid_post();
		return;
	}
	_publish_light_grid();
}

void WeatherMap3D::_launch_light_grid_post() {
	light_grid_bake->level = LightGridBake::kPostLevel;
	light_grid_task = WorkerThreadPool::get_singleton()->add_template_group_task(light_grid_bake, &LightGridBake::post, (void *)nullptr, LightGridBake::POST_COUNT, -1, light_grid_texture.is_null(), String("Cloud light grid post"));
}

void WeatherMap3D::_finish_light_grid_bake(bool p_discard) {
	if (light_grid_task == WorkerThreadPool::INVALID_TASK_ID) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(light_grid_task);
	light_grid_task = WorkerThreadPool::INVALID_TASK_ID;
	LightGridBake &lb = *light_grid_bake;
	if (p_discard) {
		lb.level = -1;
		lb.clear_outputs();
		return;
	}
	while (lb.level > 0) {
		lb.level--;
		_launch_light_grid_level();
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(light_grid_task);
		light_grid_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	if (lb.level == 0) {
		_launch_light_grid_post();
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(light_grid_task);
		light_grid_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	_publish_light_grid();
}

void WeatherMap3D::LightGridBake::post(uint32_t p_part, void *) {
	switch (p_part) {
		case POST_GRID:
			build_grid();
			break;
		case POST_SKIP:
			build_skip();
			break;
		case POST_SKY:
			build_sky();
			break;
	}
}

void WeatherMap3D::LightGridBake::clear_outputs() {
	out_grid.clear();
	out_skip.clear();
	out_sky.unref();
}

void WeatherMap3D::LightGridBake::build_grid() {
	const LightGridBake &lb = *this;
	const int n = kLightGridResolution;
	// Green: the bounce light, the sunlit share of the cloud round each texel, at two reaches averaged (a cone's
	// footprint widening with distance, as voxel cone tracing reads coarser mips further out; Crassin 2011): 5 by 5
	// texels and 3 levels (1.3 km), and 13 by 13 texels and 5 levels (3.3 km), each leaving out the texel itself,
	// whose own light the two-stream term already carries. Separable box sums.
	const int nl = kLightGridLevels;
	const float *lit = lb.lit.ptr();
	auto box = [&](int p_rh, int p_rv) {
		Vector<float> a;
		a.resize(n * n * nl);
		Vector<float> b;
		b.resize(n * n * nl);
		float *aw = a.ptrw();
		float *bw = b.ptrw();
		for (int l = 0; l < nl; l++) {
			for (int z = 0; z < n; z++) {
				float acc = 0.0f;
				for (int k = 0; k <= MIN(p_rh, n - 1); k++) {
					acc += lit[(l * n + z) * n + k];
				}
				for (int x = 0; x < n; x++) {
					aw[(l * n + z) * n + x] = acc;
					if (x + p_rh + 1 < n) {
						acc += lit[(l * n + z) * n + x + p_rh + 1];
					}
					if (x - p_rh >= 0) {
						acc -= lit[(l * n + z) * n + x - p_rh];
					}
				}
			}
			for (int x = 0; x < n; x++) {
				float acc = 0.0f;
				for (int k = 0; k <= MIN(p_rh, n - 1); k++) {
					acc += aw[(l * n + k) * n + x];
				}
				for (int z = 0; z < n; z++) {
					bw[(l * n + z) * n + x] = acc;
					if (z + p_rh + 1 < n) {
						acc += aw[(l * n + z + p_rh + 1) * n + x];
					}
					if (z - p_rh >= 0) {
						acc -= aw[(l * n + z - p_rh) * n + x];
					}
				}
			}
		}
		const float count = float((2 * p_rh + 1) * (2 * p_rh + 1) * (2 * p_rv + 1) - 1);
		for (int l = 0; l < nl; l++) {
			for (int i = 0; i < n * n; i++) {
				float acc = 0.0f;
				for (int k = MAX(l - p_rv, 0); k <= MIN(l + p_rv, nl - 1); k++) {
					acc += bw[k * n * n + i];
				}
				aw[l * n * n + i] = (acc - lit[l * n * n + i]) / count;
			}
		}
		return a;
	};
	// Red: the optical depth toward the sun, as the least over each texel's 3 by 3 by 3 neighbours. The sky reads it
	// trilinearly 512 m along the path, and a texel's value is from its centre: near a cloud's sunward face the
	// filter mixed in texels whose centres lie inside the cloud, so a thin sunlit edge read the cloud's own depth
	// and lost its bright rim (the silver lining against a low sun) while the march had just left the cloud. The
	// least keeps the edge's clear path; deep inside, the 512 m marched before the read are already dark.
	Vector<float> tau_min;
	tau_min.resize(n * n * nl);
	{
		const float *t = lb.tau.ptr();
		Vector<float> tmp;
		tmp.resize(n * n * nl);
		float *a = tau_min.ptrw();
		float *b = tmp.ptrw();
		for (int l = 0; l < nl; l++) { // along x
			for (int z = 0; z < n; z++) {
				const float *r = t + (l * n + z) * n;
				for (int x = 0; x < n; x++) {
					b[(l * n + z) * n + x] = MIN(r[x], MIN(r[MAX(x - 1, 0)], r[MIN(x + 1, n - 1)]));
				}
			}
		}
		for (int l = 0; l < nl; l++) { // along z
			for (int z = 0; z < n; z++) {
				for (int x = 0; x < n; x++) {
					const int i = (l * n + z) * n + x;
					a[i] = MIN(b[i], MIN(b[(l * n + MAX(z - 1, 0)) * n + x], b[(l * n + MIN(z + 1, n - 1)) * n + x]));
				}
			}
		}
		for (int l = 0; l < nl; l++) { // up
			for (int i = 0; i < n * n; i++) {
				b[l * n * n + i] = MIN(a[l * n * n + i], MIN(a[MAX(l - 1, 0) * n * n + i], a[MIN(l + 1, nl - 1) * n * n + i]));
			}
		}
		tau_min = tmp;
	}
	const Vector<float> near = box(2, 1);
	const Vector<float> far = box(6, 2);
	Vector<Ref<Image>> &levels = out_grid;
	levels.clear();
	for (int l = 0; l < nl; l++) {
		Vector<uint8_t> bytes;
		bytes.resize(n * n * 8);
		float *o = reinterpret_cast<float *>(bytes.ptrw());
		for (int i = 0; i < n * n; i++) {
			o[i * 2 + 0] = tau_min[l * n * n + i];
			o[i * 2 + 1] = 0.5f * (near[l * n * n + i] + far[l * n * n + i]);
		}
		levels.push_back(Image::create_from_data(n, n, false, Image::FORMAT_RGF, bytes));
	}
}

// On the main thread: the pool's images into the textures, and the state the sky reads with them.
void WeatherMap3D::_publish_light_grid() {
	LightGridBake &lb = *light_grid_bake;
	lb.level = -1;
	if (lb.out_grid.size() != kLightGridLevels || lb.out_skip.size() != kLightGridLevels || lb.out_sky.is_null()) {
		lb.clear_outputs();
		return;
	}
	const int n = kLightGridResolution;
	const Vector<Ref<Image>> &levels = lb.out_grid;
	if (light_grid_texture.is_null() || light_grid_y0 != lb.y0 || light_grid_y1 != lb.y1) {
		// A new texture whenever the box's height changes too, so the sky never reads one level against another's
		// (and no fade from the old one, whose levels differ).
		light_grid_texture.instantiate();
		light_grid_texture->create(Image::FORMAT_RGF, n, n, kLightGridLevels, false, levels);
		light_grid_prev_texture.unref();
		light_grid_fade = 0.0f;
	} else {
		// The new bake fades in over the old one instead of replacing it at once: swapped in one frame, the clouds'
		// shaded sides lit up or darkened in that frame wherever the clouds had changed since the old bake (a
		// visible click in a home-page loop, 3 Dec 2026). The new bake goes into the texture the fade before used.
		Ref<ImageTexture3D> next = light_grid_prev_texture;
		if (next.is_null()) {
			next.instantiate();
			next->create(Image::FORMAT_RGF, n, n, kLightGridLevels, false, levels);
		} else {
			next->update(levels);
		}
		light_grid_prev_texture = light_grid_texture;
		light_grid_prev_corner = light_grid_corner;
		light_grid_prev_drift = light_grid_drift;
		light_grid_texture = next;
		light_grid_fade = 1.0f;
	}
	light_grid_corner = lb.corner;
	light_grid_drift = lb.state.drift;
	light_grid_y0 = lb.y0;
	light_grid_y1 = lb.y1;
	if (skip_grid_texture.is_null()) {
		skip_grid_texture.instantiate();
		skip_grid_texture->create(Image::FORMAT_RF, n, n, kLightGridLevels, false, lb.out_skip);
	} else {
		skip_grid_texture->update(lb.out_skip);
	}
	skip_grid_span = lb.evolving ? Vector2(lb.state.evolve, lb.state_ahead.evolve) : Vector2(-1.0f, -1.0f);
	if (cloud_sky_texture.is_null()) {
		cloud_sky_texture = ImageTexture::create_from_image(lb.out_sky);
	} else {
		cloud_sky_texture->update(lb.out_sky);
	}
	cloud_sky_ground_y = lb.ground_y;
	lb.clear_outputs();
	_apply_light_grid();
}

// The empty-space grid from the bake's occupancy. Dilated by a voxel (a cloud between the samples, or moved by the
// wind stretch the grid's slide leaves out), then, per voxel, the Chebyshev distance to the nearest occupied voxel as
// the gap between their cells on each axis: a step of that length from anywhere in the voxel changes no coordinate
// by more, so it cannot reach cloud (a lower bound on the Euclidean distance, so safe to sphere trace by; Hart 1995).
// Separable: the gap along x, then the max-plus over z, then over y. Capped horizontally at the box's edge, past
// which the grid knows nothing.
void WeatherMap3D::LightGridBake::build_skip() {
	const LightGridBake &lb = *this;
	const int n = kLightGridResolution;
	const int nl = kLightGridLevels;
	const float hx = lb.texel;
	const float hy = (lb.y1 - lb.y0) / nl;
	const uint8_t *occ = lb.occupied.ptr();
	Vector<uint8_t> dil;
	dil.resize(n * n * nl);
	uint8_t *dw = dil.ptrw();
	for (int l = 0; l < nl; l++) {
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				uint8_t o = 0;
				for (int k = MAX(l - 1, 0); k <= MIN(l + 1, nl - 1) && !o; k++) {
					for (int j = MAX(z - 1, 0); j <= MIN(z + 1, n - 1) && !o; j++) {
						for (int i = MAX(x - 1, 0); i <= MIN(x + 1, n - 1) && !o; i++) {
							o = occ[(k * n + j) * n + i];
						}
					}
				}
				dw[(l * n + z) * n + x] = o;
			}
		}
	}
	const float far = 1e9f;
	auto gap = [](int p_d, float p_h) { return p_d <= 0 ? 0.0f : (p_d - 1) * p_h; };
	Vector<float> a;
	a.resize(n * n * nl);
	float *aw = a.ptrw();
	// Along x.
	for (int l = 0; l < nl; l++) {
		for (int z = 0; z < n; z++) {
			const uint8_t *row = dw + (l * n + z) * n;
			for (int x = 0; x < n; x++) {
				// Outward from x, until the gap alone passes the best found (each pass below likewise).
				float d = far;
				for (int r = 0; r < n && gap(r, hx) < d; r++) {
					if ((x - r >= 0 && row[x - r]) || (x + r < n && row[x + r])) {
						d = gap(r, hx);
					}
				}
				aw[(l * n + z) * n + x] = d;
			}
		}
	}
	// Over z, then over y: d(v) = min over w of max(d(w), gap(v, w)).
	Vector<float> b;
	b.resize(n * n * nl);
	float *bw = b.ptrw();
	for (int l = 0; l < nl; l++) {
		for (int x = 0; x < n; x++) {
			for (int z = 0; z < n; z++) {
				float d = far;
				for (int r = 0; r < n && gap(r, hx) < d; r++) {
					if (z - r >= 0) {
						d = MIN(d, MAX(aw[(l * n + z - r) * n + x], gap(r, hx)));
					}
					if (z + r < n) {
						d = MIN(d, MAX(aw[(l * n + z + r) * n + x], gap(r, hx)));
					}
				}
				bw[(l * n + z) * n + x] = d;
			}
		}
	}
	Vector<uint8_t> bytes;
	bytes.resize(n * n * 4);
	Vector<Ref<Image>> &levels = out_skip;
	levels.clear();
	for (int l = 0; l < nl; l++) {
		float *o = reinterpret_cast<float *>(bytes.ptrw());
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				float d = far;
				for (int r = 0; r < nl && gap(r, hy) < d; r++) {
					if (l - r >= 0) {
						d = MIN(d, MAX(bw[((l - r) * n + z) * n + x], gap(r, hy)));
					}
					if (l + r < nl) {
						d = MIN(d, MAX(bw[((l + r) * n + z) * n + x], gap(r, hy)));
					}
				}
				const float edge = MIN(MIN(x, n - 1 - x), MIN(z, n - 1 - z)) * hx;
				o[z * n + x] = MIN(d, edge);
			}
		}
		levels.push_back(Image::create_from_data(n, n, false, Image::FORMAT_RF, bytes));
	}
}

// The clouds' sky visibility, the share of the clear sky's diffuse light that reaches the ground through them: a
// cloud ambient occlusion map (as Unreal Engine's sky light Cloud Ambient Occlusion), top-down over the light grid's
// box. Each column's optical depth (the grid's extinction summed up, plus the sheets and wave clouds) and its height
// (the depth's mean) give, for a direction from the ground, where it meets the cloud and the slant depth there,
// tau / cos(theta); the light through it is the cloud's diffuse transmission, 1 / (1 + 3/4 (1 - g) tau) (two-stream,
// g 0.85, as the cloud shadow), and the visibility its cosine-weighted mean over the hemisphere (32 directions, 4
// rings by 8). Red: that visibility at the followed point's height; green: the column's depth; blue: its height;
// alpha: the column's transmission straight up (mipmapped, so its last level is the clouds' mean past the map). The surfaces dim their sky light by it against the camera's own (the sky they
// read is the one the camera sees, clouds and all).
void WeatherMap3D::LightGridBake::build_sky() {
	const LightGridBake &lb = *this;
	const int n = kLightGridResolution;
	const int nl = kLightGridLevels;
	const float dy = (lb.y1 - lb.y0) / nl;
	Vector<float> col;
	col.resize(n * n * 2);
	float *cw = col.ptrw();
	const float *sg = lb.sigma.ptr();
	const float *sh = lb.sheets.ptr();
	for (int i = 0; i < n * n; i++) {
		float tau = sh[i * 2 + 0];
		float moment = sh[i * 2 + 1];
		for (int l = 0; l < nl; l++) {
			const float t = sg[l * n * n + i] * dy;
			tau += t;
			moment += t * (lb.y0 + (l + 0.5f) * dy);
		}
		cw[i * 2 + 0] = tau;
		cw[i * 2 + 1] = tau > 1e-4f ? moment / tau : 0.5f * (lb.y0 + lb.y1);
	}
	auto tau_at = [&](float p_x, float p_z) {
		const float fx = CLAMP(p_x / lb.texel - 0.5f, 0.0f, float(n - 1));
		const float fz = CLAMP(p_z / lb.texel - 0.5f, 0.0f, float(n - 1));
		const int x0 = MIN(int(fx), n - 2);
		const int z0 = MIN(int(fz), n - 2);
		const float ax = fx - x0;
		const float az = fz - z0;
		const float a = Math::lerp(cw[(z0 * n + x0) * 2], cw[(z0 * n + x0 + 1) * 2], ax);
		const float b = Math::lerp(cw[((z0 + 1) * n + x0) * 2], cw[((z0 + 1) * n + x0 + 1) * 2], ax);
		return Math::lerp(a, b, az);
	};
	Vector<uint8_t> bytes;
	bytes.resize(n * n * 16);
	float *o = reinterpret_cast<float *>(bytes.ptrw());
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			const float rise = MAX(cw[i * 2 + 1] - lb.ground_y, 0.0f);
			float v = 0.0f;
			for (int ring = 0; ring < 4; ring++) {
				const float u = (ring + 0.5f) / 4.0f; // cosine-weighted: sin^2(theta) uniform
				const float sin_t = Math::sqrt(u);
				const float cos_t = Math::sqrt(1.0f - u);
				for (int k = 0; k < 8; k++) {
					const float phi = float(Math::TAU) * (k + 0.5f * (ring & 1) + 0.25f) / 8.0f;
					const float reach = rise * sin_t / cos_t;
					const float tau = tau_at((x + 0.5f) * lb.texel + reach * Math::cos(phi), (z + 0.5f) * lb.texel + reach * Math::sin(phi));
					v += 1.0f / (1.0f + 0.75f * (1.0f - 0.85f) * tau / cos_t);
				}
			}
			o[i * 4 + 0] = v / 32.0f;
			o[i * 4 + 1] = cw[i * 2 + 0];
			o[i * 4 + 2] = cw[i * 2 + 1];
			o[i * 4 + 3] = 1.0f / (1.0f + 0.75f * (1.0f - 0.85f) * cw[i * 2 + 0]);
		}
	}
	out_sky = Image::create_from_data(n, n, false, Image::FORMAT_RGBAF, bytes);
	out_sky->generate_mipmaps(); // the last level's alpha: the clouds' mean transmission, past the map
}

void WeatherMap3D::_apply_near_ground(float p_dt) {
	near_ground_timer += p_dt;
	if (active != this) {
		near_ground_point = -1; // A reading left half way starts again round the camera of then.
		return;
	}
	if (near_ground_point < 0 && near_ground_timer < 1.0f) {
		return;
	}
	const WorldGround *wg = WorldContracts::ground();
	if (near_ground_point < 0) {
		near_ground_waited = near_ground_timer;
		near_ground_timer = 0.0f;
	}
	Ref<WeatherSkyMaterial> sky_material = WeatherSkyMaterial::find_for(this);
	if (sky_material.is_null() || !wg) {
		near_ground_point = -1;
		return;
	}
	if (near_ground_point < 0) {
		// The sky is drawn from the camera, not the map's follow target (a world anchor in some scenes).
		near_ground_centre = _follow_position();
		if (is_inside_tree() && get_viewport()) {
			const Camera3D *cam = get_viewport()->get_camera_3d();
			if (cam && cam->get_global_position().is_finite()) {
				near_ground_centre = cam->get_global_position();
			}
		}
		near_ground_sum = Color(0.0f, 0.0f, 0.0f, 0.0f);
		near_ground_point = 0;
	}
	// What a point near the ground sees below the horizon, weighted as a cosine lobe weights it: the near ground most,
	// then rings at 10, 40 and 150 m. Only points whose colour some producer knows count. A read can cost 0.2 ms, so a
	// step takes one point (all of them the first time): the colour eases over 3 s anyway.
	constexpr int RING = 8;
	constexpr int POINTS = 1 + 3 * RING;
	const float radii[3] = { 10.0f, 40.0f, 150.0f };
	const float weights[3] = { 1.0f, 0.6f, 0.3f };
	do {
		Vector3 at = near_ground_centre;
		float w = 2.0f;
		if (near_ground_point > 0) {
			const int ring = (near_ground_point - 1) / RING;
			const float a = float(Math::TAU) * ((near_ground_point - 1) % RING + 0.5f * ring) / float(RING);
			at += Vector3(Math::cos(a), 0.0f, Math::sin(a)) * radii[ring];
			w = weights[ring];
		}
		const Color c = wg->albedo_at(at);
		if (c.a > 0.0f) {
			w *= MIN(c.a, 1.0f);
			near_ground_sum += Color(c.r * w, c.g * w, c.b * w, w);
		}
		near_ground_point++;
	} while (!near_ground_valid && near_ground_point < POINTS);
	if (near_ground_point < POINTS) {
		return;
	}
	near_ground_point = -1;
	const float sw = near_ground_sum.a;
	if (sw <= 0.0f) {
		return;
	}
	const Color now(near_ground_sum.r / sw, near_ground_sum.g / sw, near_ground_sum.b / sw);
	const float k = near_ground_valid ? 1.0f - Math::exp(-near_ground_waited / 3.0f) : 1.0f;
	near_ground_albedo = near_ground_albedo.lerp(now, k);
	near_ground_valid = true;
	sky_material->set_near_ground(near_ground_albedo, 3000.0f);
}

void WeatherMap3D::_apply_light_grid() {
	if (light_grid_texture.is_null() || active != this) {
		return;
	}
	Ref<WeatherSkyMaterial> sky_material = WeatherSkyMaterial::find_for(this);
	if (sky_material.is_null()) {
		return;
	}
	// Between bakes the grid slides with the clouds.
	sky_material->set_cloud_light_grid(light_grid_texture, light_grid_corner + (cloud_drift - light_grid_drift), kLightGridExtent, light_grid_y0, light_grid_y1);
	sky_material->set_cloud_skip_grid(skip_grid_texture, skip_grid_span);
	sky_material->set_cloud_light_grid_prev(light_grid_fade > 0.0f ? Ref<Texture3D>(light_grid_prev_texture) : Ref<Texture3D>(), light_grid_prev_corner + (cloud_drift - light_grid_prev_drift), kLightGridExtent, light_grid_fade);
	if (cloud_sky_texture.is_valid() && publish_shader_globals) {
		const Vector2 corner = light_grid_corner + (cloud_drift - light_grid_drift);
		_set_global("weather_cloud_sky_map", cloud_sky_texture->get_rid(), RSE::GLOBAL_VAR_TYPE_SAMPLER2D);
		_set_global("weather_cloud_sky_rect", Vector4(corner.x, corner.y, cloud_sky_occlusion ? kLightGridExtent : 0.0f, cloud_sky_ground_y), RSE::GLOBAL_VAR_TYPE_VEC4);
	}
}

void WeatherMap3D::CoverMapBake::row(uint32_t p_row, void *) {
	const int n = kCoverMapResolution;
	const Vector2 drift = cover_frame.drift;
	const Vector2 cluster = drift + Vector2(5311.0f, 2719.0f); // wc_cover_type's offset of the cluster noise
	for (int x = 0; x < n; x++) {
		const Vector2 t((x + 0.5f) * texel, (int(p_row) + 0.5f) * texel);
		// The noises' own arguments (the stretched x, z; the plain x, z): the drift they take off again.
		data_w[(int(p_row) * n + x) * 2 + 0] = WeatherClouds::cover_noise(cover_frame, corner_v + t + drift);
		data_w[(int(p_row) * n + x) * 2 + 1] = WeatherClouds::cover_noise(cluster_frame, corner_u + t + cluster);
	}
	const size_t row_bytes = n * 2 * sizeof(float);
	memcpy(bytes_w + p_row * row_bytes, data_w + p_row * n * 2, row_bytes);
	if (rows_left.decrement() == 0) {
		// A new texture each time: its 8 MB go up from this thread, on the transfer queue. Writing them into one that
		// exists is the main thread's work, a few milliseconds of one frame (texture_update()).
		texture = ImageTexture::create_from_image(Image::create_from_data(n, n, false, Image::FORMAT_RGF, bytes));
		bytes = Vector<uint8_t>();
	}
}

// p_ahead: for the sky's evolve a lead from now, while it reads the pair it has. Such a bake has seconds, so it runs on one
// worker: on all of them at once it held up the frame's own tasks, one frame every kCoverMapLead seconds (RTX 4090, meadow:
// 8 ms longer).
void WeatherMap3D::_start_cover_map_bake(float p_evolve, bool p_ahead) {
	if (!cover_map_bake) {
		cover_map_bake = memnew(CoverMapBake);
	}
	CoverMapBake &cb = *cover_map_bake;
	const WeatherClouds::State st = _cloud_state();
	const float h = kCoverMapTexel;
	const int n = kCoverMapResolution;
	cb.texel = h;
	cb.cover_frame = WeatherClouds::cover_noise_frame(st.drift, st.cover_scale, p_evolve);
	cb.cluster_frame = WeatherClouds::cover_noise_frame(st.drift, st.shape_scale * 1.3f, p_evolve);
	const Vector3 c = _follow_position();
	const Vector2 u = Vector2(c.x, c.z) - st.drift;
	const Vector2 v = WeatherClouds::wind_stretch(st, Vector2(c.x, c.z)) - st.drift;
	cb.corner_u = (Vector2(Math::floor(u.x / h), Math::floor(u.y / h)) - Vector2(n / 2, n / 2)) * h;
	cb.corner_v = (Vector2(Math::floor(v.x / h), Math::floor(v.y / h)) - Vector2(n / 2, n / 2)) * h;
	cb.data.resize_uninitialized(n * n * 2);
	cb.data_w = cb.data.ptrw();
	cb.bytes.resize_uninitialized(n * n * 2 * sizeof(float));
	cb.bytes_w = cb.bytes.ptrw();
	cb.rows_left.set(n);
	cover_map_baking = CoverMap();
	cover_map_baking.corner_u = cb.corner_u;
	cover_map_baking.corner_v = cb.corner_v;
	cover_map_baking.evolve = p_evolve;
	cover_map_baking.scales = Vector2(st.cover_scale, st.shape_scale);
	cover_map_begun = OS::get_singleton()->get_ticks_usec();
	cover_map_task = WorkerThreadPool::get_singleton()->add_template_group_task(cover_map_bake, &CoverMapBake::row, (void *)nullptr, n, p_ahead ? cover_map_workers : -1, true, String("Cloud cover map")); // high priority: as a low priority task it waited behind the long low priority jobs for minutes
}

void WeatherMap3D::_finish_cover_map_bake(bool p_discard) {
	if (cover_map_task == WorkerThreadPool::INVALID_TASK_ID) {
		return;
	}
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(cover_map_task);
	cover_map_task = WorkerThreadPool::INVALID_TASK_ID;
	// Taken, so that the next bake makes its own, and its worker is the first to touch them.
	cover_map_baking.texture = cover_map_bake->texture;
	cover_map_bake->texture.unref();
	cover_map_baking.data = cover_map_bake->data;
	cover_map_bake->data = Vector<float>();
	if (p_discard) {
		cover_map_baking = CoverMap();
		return;
	}
	print_verbose(vformat("Cloud cover map: %.1f ms, %d workers ahead of the sky.", (OS::get_singleton()->get_ticks_usec() - cover_map_begun) / 1000.0, cover_map_workers));
	cover_map_baking.valid = true;
	cover_map_pending = cover_map_baking;
}

// Each tick. Evolving clouds: the sky reads the older and newer bakes, which bracket its evolve; the next bake is
// taken kCoverMapLead seconds of evolution past the newer one, round where the camera is then, and waits (pending)
// until the sky's evolve reaches the newer one, then the pair moves on. A jump in time starts over from a bake at the
// evolve now. Frozen clouds (or evolution standing still) need one bake, again when the camera has moved a quarter
// of the way to the map's edge.
void WeatherMap3D::_step_cover_map() {
	if (!cloud_cover_map) {
		return;
	}
	bool landed = false;
	if (cover_map_task != WorkerThreadPool::INVALID_TASK_ID) {
		if (!WorkerThreadPool::get_singleton()->is_group_task_completed(cover_map_task)) {
			return;
		}
		_finish_cover_map_bake(false);
		landed = true;
	}
	if (WeatherSkyMaterial::find_for(this).is_null()) {
		return;
	}
	const float e = _cloud_evolve();
	const float lead = e >= 0.0f ? time_scale * kCoverMapLead / MAX(cloud_lifetime, 1.0f) : 0.0f;
	const bool still = lead <= 1e-6f;
	if (landed && !still && cover_maps[0].valid && cover_maps[1].valid && cover_maps[1].evolve - e < 0.5f * lead) {
		// A slow processor: over half the lead went by. The next one gets twice the workers, before the sky outruns a bake.
		cover_map_workers = MIN(cover_map_workers * 2, WorkerThreadPool::get_singleton()->get_thread_count());
	}
	const Vector2 scales(cloud_scale, cloud_shape_scale);
	CoverMap &m0 = cover_maps[0];
	CoverMap &m1 = cover_maps[1];
	if (cover_map_pending.valid && (still || !m1.valid || e >= m1.evolve)) {
		m0 = still ? cover_map_pending : m1;
		m1 = cover_map_pending;
		cover_map_pending = CoverMap();
	}
	bool moved = false;
	if (m1.valid) {
		const WeatherClouds::State st = _cloud_state();
		const Vector3 c = _follow_position();
		const float half = 0.5f * kCoverMapResolution * kCoverMapTexel;
		const Vector2 du = Vector2(c.x, c.z) - st.drift - (m1.corner_u + Vector2(half, half));
		const Vector2 dv = WeatherClouds::wind_stretch(st, Vector2(c.x, c.z)) - st.drift - (m1.corner_v + Vector2(half, half));
		moved = MAX(MAX(Math::abs(du.x), Math::abs(du.y)), MAX(Math::abs(dv.x), Math::abs(dv.y))) > 0.25f * half;
	}
	if (still) {
		if (!m1.valid || m1.scales != scales || m1.evolve != e || moved) {
			_start_cover_map_bake(e, moved && m1.scales == scales && m1.evolve == e);
		}
		return;
	}
	// A jump (the clock set back, or far ahead): the pair no longer brackets the evolve and the next bake would not
	// either. Merely running ahead of the newer bake (a bake slower than the lead) waits for the one in flight, the
	// fallback noises drawing meanwhile.
	const bool jumped = m1.valid && ((m0.valid && e < m0.evolve) || e > m1.evolve + 2.0f * lead);
	if (!m1.valid || m1.scales != scales || jumped) {
		m0 = CoverMap();
		m1 = CoverMap();
		cover_map_pending = CoverMap();
		// The evolve now first, then one a lead past it: the pair brackets the sky's evolve as soon as both are in
		// (a first bake a lead ahead left the sky without the map for that lead and two bakes, at twice the cost).
		_start_cover_map_bake(e, false);
		return;
	}
	if (!cover_map_pending.valid && cover_map_task == WorkerThreadPool::INVALID_TASK_ID) {
		_start_cover_map_bake(m1.evolve + lead, m0.valid);
	}
}

// The pair to the sky, with the blend at its evolve (the one set_cloud_state just gave it). Off unless both bakes
// are for the noises' scales now and bracket the evolve.
void WeatherMap3D::_apply_cover_map(const Ref<WeatherSkyMaterial> &p_sky) {
	const float e = _cloud_evolve();
	const Vector2 scales(cloud_scale, cloud_shape_scale);
	const CoverMap &a = cover_maps[0];
	const CoverMap &b = cover_maps[1];
	const float size = kCoverMapResolution * kCoverMapTexel;
	const Vector4 ra(a.corner_v.x, a.corner_v.y, a.corner_u.x, a.corner_u.y);
	const Vector4 rb(b.corner_v.x, b.corner_v.y, b.corner_u.x, b.corner_u.y);
	cover_map_applied = false;
	if (!cloud_cover_map) {
		p_sky->set_cloud_cover_map(Ref<Texture2D>(), Vector4(), Ref<Texture2D>(), Vector4(), size, 0.0f);
	} else if (a.valid && b.valid && a.scales == scales && b.scales == scales && b.evolve == e && a.evolve == e) {
		p_sky->set_cloud_cover_map(b.texture, rb, b.texture, rb, size, 1.0f);
		cover_map_applied = true;
	} else if (a.valid && b.valid && a.scales == scales && b.scales == scales && e >= a.evolve && e <= b.evolve && b.evolve > a.evolve) {
		p_sky->set_cloud_cover_map(a.texture, ra, b.texture, rb, size, (e - a.evolve) / (b.evolve - a.evolve));
		cover_map_applied = true;
	} else {
		p_sky->set_cloud_cover_map(Ref<Texture2D>(), Vector4(), Ref<Texture2D>(), Vector4(), size, 0.0f);
	}
}

// What the sky still draws without (benches wait on an empty list, as on get_rendering_not_ready_reasons()): the
// bakes the cloud march reads to skip work (the light grid and its empty-space skip, the cover map) and the cloud
// shadows. Until they land the clouds look the same but cost about twice as much.
PackedStringArray WeatherMap3D::get_sky_not_ready_reasons() const {
	PackedStringArray r;
	if (!is_inside_tree() || active != this || WeatherSkyMaterial::find_for(const_cast<WeatherMap3D *>(this)).is_null()) {
		return r;
	}
	if (cloud_cover_map && !cover_map_applied) {
		r.push_back("cover_map");
	}
	if (cloud_sky_vis && sky_vis_ready < 0) {
		r.push_back("sky_vis");
	}
	const DirectionalLight3D *light = _sky_sun();
	if (light && light->get_global_basis().orthonormalized().get_column(2).y >= 0.02f) {
		if (light_grid_texture.is_null()) {
			r.push_back("light_grid");
		}
		if (sky_shadow_texture.is_null()) {
			r.push_back("sky_shadow");
		}
		if (shadow_texture.is_null() && !sun_light.is_empty()) {
			r.push_back("cloud_shadow");
		}
	}
	return r;
}

void WeatherMap3D::_apply_shadow() {
	if (shadow_texture.is_null()) {
		return;
	}
	DirectionalLight3D *light = Object::cast_to<DirectionalLight3D>(get_node_or_null(sun_light));
	if (!light) {
		return;
	}
	if (light->get_projector() != shadow_texture) {
		light->set_projector(shadow_texture);
	}
	shadow_light = light->get_instance_id();
	// The clouds have drifted since the bake: slide the shadow with them.
	const Vector2 d = cloud_drift - shadow_drift;
	const Vector3 d3(d.x, 0.0f, d.y);
	light->set_projector_size(Vector2(shadow_size, shadow_size));
	light->set_projector_offset(shadow_corner + Vector2(d3.dot(shadow_axis_u), d3.dot(shadow_axis_v)));
}

void WeatherMap3D::_release_shadow_light() {
	DirectionalLight3D *light = Object::cast_to<DirectionalLight3D>(ObjectDB::get_instance(shadow_light));
	if (light && shadow_texture.is_valid() && light->get_projector() == shadow_texture) {
		light->set_projector(Ref<Texture2D>());
	}
	shadow_light = ObjectID();
}

// The bake's corner moved by the cloud drift since the bake.
Vector2 WeatherMap3D::_shadow_corner_now() const {
	const Vector2 d = cloud_drift - shadow_drift;
	const Vector3 d3(d.x, 0.0f, d.y);
	return shadow_corner + Vector2(d3.dot(shadow_axis_u), d3.dot(shadow_axis_v));
}

float WeatherMap3D::_sample_shadow(const Vector<float> &p_values, int p_res, float p_size, Vector3 p_axis_u, Vector3 p_axis_v, Vector2 p_corner, Vector3 p_position) {
	const int res = p_res;
	if (res < 2 || p_values.size() != res * res) {
		return 1.0f;
	}
	const float texel = p_size / res;
	const Vector2 f = (Vector2(p_position.dot(p_axis_u), p_position.dot(p_axis_v)) - p_corner) / texel - Vector2(0.5f, 0.5f);
	if (f.x < -0.5f || f.y < -0.5f || f.x > res - 0.5f || f.y > res - 0.5f) {
		return 1.0f;
	}
	const int x0 = CLAMP(int(Math::floor(f.x)), 0, res - 2);
	const int y0 = CLAMP(int(Math::floor(f.y)), 0, res - 2);
	const float tx = CLAMP(f.x - x0, 0.0f, 1.0f);
	const float ty = CLAMP(f.y - y0, 0.0f, 1.0f);
	const float *v = p_values.ptr();
	auto at = [&](int x, int y) { return v[y * res + x]; };
	return Math::lerp(Math::lerp(at(x0, y0), at(x0 + 1, y0), tx), Math::lerp(at(x0, y0 + 1), at(x0 + 1, y0 + 1), tx), ty);
}

float WeatherMap3D::get_sun_visibility_at(Vector3 p_position) const {
	return _sample_shadow(shadow_values, shadow_res, shadow_size, shadow_axis_u, shadow_axis_v, _shadow_corner_now(), p_position);
}

WeatherMap3D::Snapshot WeatherMap3D::get_snapshot() const {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), Snapshot(), "WeatherMap3D.get_snapshot() must be called on the main thread.");
	Snapshot r;
	r.valid = true;
	r.origin_valid = origin_valid;
	r.resolution = resolution;
	r.cell_size = _cell_size();
	r.origin_cell = origin_cell;
	r.rain = cell_rain;
	r.cover = cell_cover;
	r.has_sun = !sun_light.is_empty();
	r.shadow_axis_u = shadow_axis_u;
	r.shadow_axis_v = shadow_axis_v;
	r.shadow_corner = _shadow_corner_now();
	r.shadow_size = shadow_size;
	r.shadow_res = shadow_res;
	r.shadow_values = shadow_values;
	r.ground_height = ground_height;
	r.warm_nose_temperature = warm_nose_temperature;
	r.warm_nose_base = warm_nose_base;
	return r;
}

float WeatherMap3D::Snapshot::rain_at(Vector3 p_position) const {
	return MAX(_sample_grid(rain, resolution, cell_size, origin_cell, origin_valid, Vector2(p_position.x, p_position.z), 1, 0), 0.0f);
}

float WeatherMap3D::Snapshot::cloud_cover_at(Vector3 p_position) const {
	return CLAMP(_sample_grid(cover, resolution, cell_size, origin_cell, origin_valid, Vector2(p_position.x, p_position.z), 1, 0), 0.0f, 1.0f);
}

float WeatherMap3D::Snapshot::sun_visibility_at(Vector3 p_position) const {
	return _sample_shadow(shadow_values, shadow_res, shadow_size, shadow_axis_u, shadow_axis_v, shadow_corner, p_position);
}

// The sky material of the environment the camera sees, when it is a WeatherSkyMaterial.
void WeatherMap3D::_push_sky() {
	if (active != this || !is_inside_tree()) {
		return;
	}
	Ref<WeatherSkyMaterial> sky_material = WeatherSkyMaterial::find_for(this);
	if (sky_material.is_valid()) {
		sky_material->set_cloud_state(_cloud_state());
		_apply_cover_map(sky_material);
		if (wave_texture.is_valid()) {
			sky_material->set_cloud_wave_field(wave_texture, mountain_waves.rect().position, mountain_waves.extent, mountain_waves.resolution);
		}
		if (lake_texture.is_valid()) {
			sky_material->set_cloud_lake_field(lake_texture, lake_effect.rect().position, lake_effect.extent, lake_effect.resolution);
		}
	}
}

// The wind as get_wind_at() computes it, for shaders: the global uniforms, then weather_wind(world position,
// height above ground). Same numbers, same noise bits.
String WeatherMap3D::get_wind_shader_code() {
	String c;
	c += "// Wind from WeatherMap3D (WeatherMap3D.get_wind_shader_code()): weather_wind(world_pos, height_above_ground).\n";
	c += "global uniform sampler2D weather_wind_map;\n";
	c += "global uniform sampler2D weather_gusts;\n";
	c += "global uniform sampler2D weather_shelter_map;\n";
	c += "global uniform vec4 weather_map_rect;\n";
	c += "global uniform vec4 weather_wind_info;\n";
	c += "global uniform vec4 weather_shelter_rect;\n";
	c += "global uniform vec4 weather_patch_info;\n";
	c += "global uniform vec4 weather_eddy_info;\n"; // eddies: drift x, z (m), 1 / eddy_size, lattice scroll
	c += "global uniform float weather_eddy_scale;\n"; // eddy_strength over the curl's spread
	c += "global uniform float weather_ground_height;\n";
	c += "global uniform vec4 weather_vortex_0;\n"; // wind vortices (add_vortex), the four nearest the camera: x, z, core radius, swirl x spin
	c += "global uniform vec4 weather_vortex_1;\n";
	c += "global uniform vec4 weather_vortex_2;\n";
	c += "global uniform vec4 weather_vortex_3;\n";
	c += "global uniform vec4 weather_vortex_up;\n"; // their updrafts
	c += "global uniform vec4 weather_gust_front_0a;\n"; // gust fronts (add_gust_front), the four nearest the camera: (origin x, z, direction x, z), (peak, half width, reach, speed), (rise, decay, depth, age)
	c += "global uniform vec4 weather_gust_front_0b;\n";
	c += "global uniform vec4 weather_gust_front_0c;\n";
	c += "global uniform vec4 weather_gust_front_1a;\n";
	c += "global uniform vec4 weather_gust_front_1b;\n";
	c += "global uniform vec4 weather_gust_front_1c;\n";
	c += "global uniform vec4 weather_gust_front_2a;\n";
	c += "global uniform vec4 weather_gust_front_2b;\n";
	c += "global uniform vec4 weather_gust_front_2c;\n";
	c += "global uniform vec4 weather_gust_front_3a;\n";
	c += "global uniform vec4 weather_gust_front_3b;\n";
	c += "global uniform vec4 weather_gust_front_3c;\n";
	c += "\n";
	c += WeatherTerrainWind::get_shader_code();
	c += "float weather_open_profile(float z, float z0) {\n";
	c += "	return log(max(z, 1.5 * z0) / z0) / log(10.0 / z0);\n";
	c += "}\n\n";
	c += "float weather_shelter_factor(float z, float z0, vec4 c) {\n";
	c += "	z = max(z, 0.01);\n";
	c += "	float f = 1.0;\n";
	c += "	if (c.x > 0.05 && c.y > 0.01) {\n";
	c += "		float zb = max(60.0, 4.0 * c.x);\n";
	c += "		if (z < zb) {\n";
	c += "			float d = 0.7 * c.x;\n";
	c += "			float z0c = 0.1 * c.x;\n";
	c += "			float ub = weather_open_profile(zb, z0);\n";
	c += "			float span = log((zb - d) / z0c);\n";
	c += "			float u = z >= c.x ? ub * log((z - d) / z0c) / span : ub * log((c.x - d) / z0c) / span * exp(c.y * (z / c.x - 1.0));\n";
	c += "			f = clamp(u / max(weather_open_profile(z, z0), 1e-4), 0.0, 1.0);\n";
	c += "		}\n";
	c += "	}\n";
	c += "	if (c.z < 1.0 && c.w > 0.05) {\n";
	c += "		f *= mix(c.z, 1.0, smoothstep(c.w, 2.0 * c.w, z));\n";
	c += "	}\n";
	c += "	return clamp(f, 0.0, 1.0);\n";
	c += "}\n\n";
	c += "float weather_patch_hash(int x, int y) {\n";
	c += vformat("	uint h = uint(x & %d) * 1597334677u ^ uint(y & %d) * 3812015801u;\n", WeatherPatches::PERIOD - 1, WeatherPatches::PERIOD - 1);
	c += "	h ^= h >> 16u;\n";
	c += "	h *= 2146121005u;\n";
	c += "	h ^= h >> 15u;\n";
	c += "	h *= 2221713035u;\n";
	c += "	h ^= h >> 16u;\n";
	c += "	return float(h >> 8u) * (1.0 / 16777216.0);\n";
	c += "}\n\n";
	c += "float weather_patch_value(vec2 p) {\n";
	c += "	vec2 f = floor(p);\n";
	c += "	ivec2 i = ivec2(f);\n";
	c += "	vec2 t = p - f;\n";
	c += "	vec2 u = t * t * (3.0 - 2.0 * t);\n";
	c += "	float a = weather_patch_hash(i.x, i.y);\n";
	c += "	float b = weather_patch_hash(i.x + 1, i.y);\n";
	c += "	float cc = weather_patch_hash(i.x, i.y + 1);\n";
	c += "	float d = weather_patch_hash(i.x + 1, i.y + 1);\n";
	c += "	return mix(mix(a, b, u.x), mix(cc, d, u.x), u.y);\n";
	c += "}\n\n";
	c += "// Gust patches: 1 is the mean wind.\n";
	c += "float weather_patch(vec2 xz, float z) {\n";
	c += "	float fade = 1.0 - smoothstep(0.5 / weather_patch_info.z, 2.0 / weather_patch_info.z, z);\n";
	c += "	if (weather_patch_info.w <= 0.0 || fade <= 0.0) {\n";
	c += "		return 1.0;\n";
	c += "	}\n";
	c += "	vec2 q = (xz - weather_patch_info.xy) * weather_patch_info.z;\n";
	c += "	float n = 0.65 * weather_patch_value(q) + 0.35 * weather_patch_value(q * 2.0 + vec2(17.0));\n";
	c += "	return max(1.0 + fade * weather_patch_info.w * (n - 0.5), 0.05);\n";
	c += "}\n\n";
	c += "// Eddies (WeatherMap3D._eddy_at, the same curl-noise field): m/s per unit sigma_u.\n";
	c += vformat("uint weather_eddy_hash(ivec3 c) {\n	uvec3 u = uvec3(c) & uvec3(%du);\n", EDDY_PERIOD - 1);
	c += "	uint h = u.x * 73856093u ^ u.y * 19349663u ^ u.z * 83492791u;\n";
	c += "	h ^= h >> 16u;\n	h *= 0x7feb352du;\n	h ^= h >> 15u;\n	h *= 0x846ca68bu;\n	h ^= h >> 16u;\n";
	c += "	return h;\n}\n\n";
	c += "float weather_eddy_noise(vec3 x, int seed, out vec3 grad) {\n";
	c += "	vec3 fl = floor(x);\n";
	c += "	ivec3 i = ivec3(fl) + seed * ivec3(31, 57, 113);\n";
	c += "	vec3 f = x - fl;\n";
	c += "	vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);\n";
	c += "	vec3 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);\n";
	c += "	const float S = 1.0 / 16777216.0;\n";
	c += "	float a = float(weather_eddy_hash(i) & 0xffffffu) * S;\n";
	c += "	float b = float(weather_eddy_hash(i + ivec3(1, 0, 0)) & 0xffffffu) * S;\n";
	c += "	float c = float(weather_eddy_hash(i + ivec3(0, 1, 0)) & 0xffffffu) * S;\n";
	c += "	float d = float(weather_eddy_hash(i + ivec3(1, 1, 0)) & 0xffffffu) * S;\n";
	c += "	float e = float(weather_eddy_hash(i + ivec3(0, 0, 1)) & 0xffffffu) * S;\n";
	c += "	float g = float(weather_eddy_hash(i + ivec3(1, 0, 1)) & 0xffffffu) * S;\n";
	c += "	float h = float(weather_eddy_hash(i + ivec3(0, 1, 1)) & 0xffffffu) * S;\n";
	c += "	float k = float(weather_eddy_hash(i + ivec3(1, 1, 1)) & 0xffffffu) * S;\n";
	c += "	float k1 = b - a, k2 = c - a, k3 = e - a, k4 = a - b - c + d, k5 = a - c - e + h, k6 = a - b - e + g;\n";
	c += "	float k7 = -a + b + c - d + e - g - h + k;\n";
	c += "	grad = du * vec3(k1 + k4 * u.y + k6 * u.z + k7 * u.y * u.z, k2 + k5 * u.z + k4 * u.x + k7 * u.z * u.x, k3 + k6 * u.x + k5 * u.y + k7 * u.x * u.y);\n";
	c += "	return a + k1 * u.x + k2 * u.y + k3 * u.z + k4 * u.x * u.y + k5 * u.y * u.z + k6 * u.z * u.x + k7 * u.x * u.y * u.z - 0.5;\n";
	c += "}\n\n";
	c += "vec3 weather_eddy(vec3 wp, float h, float sigma) {\n";
	c += "	float inv = weather_eddy_info.z;\n";
	c += "	float s = h * inv;\n";
	c += "	if (inv <= 0.0 || weather_eddy_scale <= 0.0 || sigma <= 0.0 || s <= 0.0 || s >= 4.0) {\n";
	c += "		return vec3(0.0);\n";
	c += "	}\n";
	c += "	vec3 q = vec3((wp.x - weather_eddy_info.x) * inv, wp.y * inv + weather_eddy_info.w, (wp.z - weather_eddy_info.y) * inv);\n";
	c += "	float sr = min(s, 1.0);\n";
	c += "	float ramp = s < 1.0 ? (15.0 * sr - 10.0 * sr * sr * sr + 3.0 * sr * sr * sr * sr * sr) / 8.0 : 1.0;\n";
	c += "	float ramp_slope = s < 1.0 ? (15.0 - 30.0 * sr * sr + 15.0 * sr * sr * sr * sr) / 8.0 : 0.0;\n";
	c += "	float t = clamp((s - 2.0) * 0.5, 0.0, 1.0);\n";
	c += "	float fade = 1.0 - t * t * (3.0 - 2.0 * t);\n";
	c += "	float fade_slope = s > 2.0 ? -3.0 * t * (1.0 - t) : 0.0;\n";
	c += "	float r = ramp * fade;\n";
	c += "	float rs = ramp_slope * fade + ramp * fade_slope;\n";
	c += "	// The lattice turned off the axes (WeatherMap3D EDDY_TURN): rows of the turn.\n";
	c += "	mat3 turn = transpose(mat3(vec3(0.0, 0.8, 0.6), vec3(-0.8, 0.36, -0.48), vec3(-0.6, -0.48, 0.64)));\n";
	c += "	vec3 tq = turn * q;\n";
	c += "	vec3 g0, g1, g2;\n";
	c += "	float n0 = weather_eddy_noise(tq, 0, g0);\n";
	c += "	weather_eddy_noise(tq, 1, g1);\n";
	c += "	float n2 = weather_eddy_noise(tq, 2, g2);\n";
	c += "	g0 = g0 * turn;\n";
	c += "	g1 = g1 * turn;\n";
	c += "	g2 = g2 * turn;\n";
	c += "	vec3 curl = vec3(g2.y - g1.z, g0.z - g2.x, g1.x - g0.y) * r + vec3(rs * n2, 0.0, -rs * n0);\n";
	c += "	return curl * (weather_eddy_scale * sigma);\n";
	c += "}\n\n";
	c += "vec3 weather_gust(vec3 wp, vec2 mean10) {\n";
	c += "	float speed = length(mean10);\n";
	c += "	if (speed < 1e-3 || weather_wind_info.z <= 0.0) {\n";
	c += "		return vec3(0.0);\n";
	c += "	}\n";
	c += "	float sigma = weather_wind_info.z * speed;\n";
	c += "	vec2 ea = weather_wind_info.xy;\n";
	c += "	vec2 ec = vec2(-ea.y, ea.x);\n";
	c += "	float a = dot(wp.xz, ea);\n";
	c += "	float cr = dot(wp.xz, ec);\n";
	c += "	vec3 g = vec3(0.0);\n";
	c += vformat("	for (int i = 0; i < %d; i++) {\n", GUST_COUNT);
	c += "		vec4 w = texelFetch(weather_gusts, ivec2(i, 0), 0);\n";
	c += "		float v = w.z * cos(w.x * a + w.y * cr + w.w);\n";
	c += vformat("		if (i < %d) {\n", GUSTS_PER_AXIS);
	c += "			g.x += v;\n";
	c += vformat("		} else if (i < %d) {\n", 2 * GUSTS_PER_AXIS);
	c += "			g.y += v;\n";
	c += "		} else {\n";
	c += "			g.z += v;\n";
	c += "		}\n";
	c += "	}\n";
	c += "	vec2 along = mean10 / speed;\n";
	c += "	vec2 across = vec2(-along.y, along.x);\n";
	c += "	vec2 hz = (along * g.x + across * g.y) * sigma;\n";
	c += "	return vec3(hz.x, g.z * sigma, hz.y);\n";
	c += "}\n\n";
	c += "// Air velocity (m/s) at a world position and a height above the ground.\n";
	c += "// One wind vortex (WeatherMap3D._vortex_wind_at, the same Rankine field): v = (x, z, R, swirl x spin).\n";
	c += "vec3 weather_vortex(vec3 wp, float h, vec4 v, float up) {\n";
	c += "	float R = v.z;\n";
	c += "	vec2 d = wp.xz - v.xy;\n";
	c += "	float r = length(d);\n";
	c += "	if (R <= 0.0 || r > 5.0 * R || h > 10.0 * R) {\n";
	c += "		return vec3(0.0);\n";
	c += "	}\n";
	c += "	float q = r / R;\n";
	c += "	float sw = abs(v.w);\n";
	c += "	float vt = sw * (q < 1.0 ? q : 1.0 / q) * (1.0 - smoothstep(3.0, 5.0, q));\n";
	c += "	float vh = 1.0 - smoothstep(4.0 * R, 10.0 * R, h);\n";
	c += "	vec3 w = vec3(0.0, up * exp(-q * q), 0.0);\n";
	c += "	if (r > 1e-4) {\n";
	c += "		vec2 rad = d / r;\n";
	c += "		vec2 tg = vec2(-rad.y, rad.x) * sign(v.w);\n";
	c += "		float inflow = 0.3 * sw * min(q, 1.0) * (1.0 - smoothstep(0.5 * R, R, h)) * (1.0 - smoothstep(2.0, 4.0, q));\n";
	c += "		w.xz = tg * vt - rad * inflow;\n";
	c += "	}\n";
	c += "	return w * vh;\n";
	c += "}\n\n";
	c += "vec3 weather_vortices(vec3 wp, float h) {\n";
	c += "	return weather_vortex(wp, h, weather_vortex_0, weather_vortex_up.x) + weather_vortex(wp, h, weather_vortex_1, weather_vortex_up.y)\n";
	c += "			+ weather_vortex(wp, h, weather_vortex_2, weather_vortex_up.z) + weather_vortex(wp, h, weather_vortex_3, weather_vortex_up.w);\n";
	c += "}\n\n";
	c += "// One gust front (WeatherMap3D._gust_front_wind_at, the same field; docs/ideas/gust-fronts.md).\n";
	c += "float weather_erf(float x) {\n"; // Abramowitz and Stegun 7.1.26 (error under 1.5e-7)
	c += "	float t = 1.0 / (1.0 + 0.3275911 * abs(x));\n";
	c += "	float y = 1.0 - (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t * exp(-x * x);\n";
	c += "	return sign(x) * y;\n";
	c += "}\n\n";
	c += "float weather_wood_profile(float x) {\n";
	c += "	return x <= 0.0 ? 0.0 : 1.55 * pow(x, 1.0 / 6.0) * (1.0 - weather_erf(0.70 * x));\n";
	c += "}\n\n";
	c += "vec3 weather_gust_front(vec3 wp, float h, vec4 a, vec4 b, vec4 c) {\n";
	c += "	if (b.x == 0.0) {\n";
	c += "		return vec3(0.0);\n";
	c += "	}\n";
	c += "	vec2 rel = wp.xz - a.xy;\n";
	c += "	float along = dot(rel, a.zw);\n";
	c += "	float since = c.w - along / b.w;\n";
	c += "	if (along < 0.0 || along > b.z || since <= 0.0) {\n";
	c += "		return vec3(0.0);\n";
	c += "	}\n";
	c += "	float env = since < c.x ? since / c.x : exp(-(since - c.x) / c.y);\n";
	c += "	float across = length(rel - a.zw * along);\n";
	c += "	float fade = exp(-0.5 * across * across / (b.y * b.y)) * (1.0 - smoothstep(0.6 * b.z, b.z, along));\n";
	c += "	float ref = min(10.0, 0.1836 * c.z);\n";
	c += "	float prof = weather_wood_profile(max(h, 0.0) / c.z) / weather_wood_profile(ref / c.z);\n";
	c += "	return vec3(a.z, 0.0, a.w) * (b.x * env * fade * prof);\n";
	c += "}\n\n";
	c += "vec3 weather_gust_fronts(vec3 wp, float h) {\n";
	c += "	return weather_gust_front(wp, h, weather_gust_front_0a, weather_gust_front_0b, weather_gust_front_0c)\n";
	c += "			+ weather_gust_front(wp, h, weather_gust_front_1a, weather_gust_front_1b, weather_gust_front_1c)\n";
	c += "			+ weather_gust_front(wp, h, weather_gust_front_2a, weather_gust_front_2b, weather_gust_front_2c)\n";
	c += "			+ weather_gust_front(wp, h, weather_gust_front_3a, weather_gust_front_3b, weather_gust_front_3c);\n";
	c += "}\n\n";
	c += "vec3 weather_wind(vec3 wp, float height) {\n";
	c += "	if (weather_map_rect.z <= 0.0 || weather_map_rect.w <= 0.0) {\n";
	c += "		return vec3(0.0); // no WeatherMap3D: no wind\n";
	c += "	}\n";
	c += "	float z0 = max(weather_wind_info.w, 1e-5);\n";
	c += "	vec2 m10 = textureLod(weather_wind_map, (wp.xz - weather_map_rect.xy) / weather_map_rect.zw, 0.0).rg;\n";
	c += "	vec4 sh = vec4(0.0, 0.0, 1.0, 0.0);\n";
	c += "	if (weather_shelter_rect.z > 0.0) {\n";
	c += "		vec2 su = (wp.xz - weather_shelter_rect.xy) / weather_shelter_rect.zw;\n";
	c += "		if (su.x >= 0.0 && su.y >= 0.0 && su.x <= 1.0 && su.y <= 1.0) {\n";
	c += "			sh = textureLod(weather_shelter_map, su, 0.0);\n";
	c += "		}\n";
	c += "	}\n";
	c += "	float z = max(height, 1.5 * z0);\n";
	c += "	float f = weather_shelter_factor(z, z0, sh);\n";
	c += "	vec2 m = m10 * (weather_open_profile(z, z0) * f * weather_patch(wp.xz, z));\n";
	c += "	vec3 mean = vec3(m.x, 0.0, m.y);\n";
	c += "	float gs = 1.0;\n";
	c += "	vec4 t = weather_terrain(wp.xz);\n";
	c += "	if (t.x != 1.0 || t.y != 0.0 || t.z != 0.0) {\n";
	c += "		mean = weather_terrain_wind(t, m, z);\n";
	c += "		gs = length(m) > 1e-4 ? length(mean.xz) / length(m) : 1.0;\n";
	c += "	}\n";
	c += "	return mean + (weather_gust(wp, m10) + weather_eddy(wp, z, weather_wind_info.z * length(m10))) * (sqrt(f) * gs) + weather_vortices(wp, z) + weather_gust_fronts(wp, z);\n";
	c += "}\n\n";
	c += "// Height above the ground under a world point: the terrain the wind sampled, else weather_ground_height.\n";
	c += "float weather_height_above_ground(vec3 wp) {\n";
	c += "	float g = weather_terrain(wp.xz).w;\n";
	c += "	return wp.y - (g > -1e8 ? g : weather_ground_height);\n";
	c += "}\n";
	return c;
}

// A wind speed (m/s) that nothing the wind bends feels above, for motion bounds (cached sun shadows,
// GeometryInstance3D.vertex_motion_bound): the fastest cell's mean wind at 10 m (or the set wind before the cells
// exist), plus three standard deviations of the turbulent gusts (gust_sigma_scale, the shaders' relative sigma) and
// three of the gust patches (gust_patch_strength), added rather than combined so it holds where both peak together,
// plus the fastest vortex's swirl.
float WeatherMap3D::get_wind_speed_bound() const {
	float top = MAX(cur_wind_speed, wind_speed);
	if (origin_valid) {
		const float *w = cell_wind.ptr();
		const int n = cell_wind.size() / 2;
		for (int i = 0; i < n; i++) {
			top = MAX(top, Vector2(w[i * 2 + 0], w[i * 2 + 1]).length());
		}
	}
	float swirl = 0.0f;
	for (const Vortex &v : vortices) {
		swirl = MAX(swirl, v.swirl);
	}
	// The fronts add along their own directions, so they sum: each at its nose (the profile's peak, 0.18 depth).
	float fronts = 0.0f;
	for (const GustFront &f : gust_fronts) {
		fronts += Math::abs(f.peak) * gust_front_profile(0.1836f * f.depth, f.depth);
	}
	return top * (1.0f + 3.0f * (gust_sigma_scale + gust_patch_strength)) + swirl + fronts;
}

void WeatherMap3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_extent", "extent"), &WeatherMap3D::set_extent);
	ClassDB::bind_method(D_METHOD("get_extent"), &WeatherMap3D::get_extent);
	ClassDB::bind_method(D_METHOD("set_resolution", "resolution"), &WeatherMap3D::set_resolution);
	ClassDB::bind_method(D_METHOD("get_resolution"), &WeatherMap3D::get_resolution);
	ClassDB::bind_method(D_METHOD("set_follow_target", "path"), &WeatherMap3D::set_follow_target);
	ClassDB::bind_method(D_METHOD("get_follow_target"), &WeatherMap3D::get_follow_target);
	ClassDB::bind_method(D_METHOD("set_update_rate", "rate"), &WeatherMap3D::set_update_rate);
	ClassDB::bind_method(D_METHOD("get_update_rate"), &WeatherMap3D::get_update_rate);
	ClassDB::bind_method(D_METHOD("set_time_scale", "scale"), &WeatherMap3D::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &WeatherMap3D::get_time_scale);
	ClassDB::bind_method(D_METHOD("set_transition_time", "seconds"), &WeatherMap3D::set_transition_time);
	ClassDB::bind_method(D_METHOD("get_transition_time"), &WeatherMap3D::get_transition_time);
	ClassDB::bind_method(D_METHOD("set_ground_height", "height"), &WeatherMap3D::set_ground_height);
	ClassDB::bind_method(D_METHOD("get_ground_height"), &WeatherMap3D::get_ground_height);
	ClassDB::bind_method(D_METHOD("set_wind_speed", "speed"), &WeatherMap3D::set_wind_speed);
	ClassDB::bind_method(D_METHOD("get_wind_speed"), &WeatherMap3D::get_wind_speed);
	ClassDB::bind_method(D_METHOD("get_wind_speed_bound"), &WeatherMap3D::get_wind_speed_bound);
	ClassDB::bind_method(D_METHOD("set_wind_direction", "direction"), &WeatherMap3D::set_wind_direction);
	ClassDB::bind_method(D_METHOD("get_wind_direction"), &WeatherMap3D::get_wind_direction);
	ClassDB::bind_method(D_METHOD("set_roughness_length", "z0"), &WeatherMap3D::set_roughness_length);
	ClassDB::bind_method(D_METHOD("get_roughness_length"), &WeatherMap3D::get_roughness_length);
	ClassDB::bind_method(D_METHOD("set_gust_intensity", "scale"), &WeatherMap3D::set_gust_intensity);
	ClassDB::bind_method(D_METHOD("get_gust_intensity"), &WeatherMap3D::get_gust_intensity);
	ClassDB::bind_method(D_METHOD("set_cloud_cover", "cover"), &WeatherMap3D::set_cloud_cover);
	ClassDB::bind_method(D_METHOD("get_cloud_cover"), &WeatherMap3D::get_cloud_cover);
	ClassDB::bind_method(D_METHOD("get_sky_not_ready_reasons"), &WeatherMap3D::get_sky_not_ready_reasons);
	ClassDB::bind_method(D_METHOD("set_cloud_type", "type"), &WeatherMap3D::set_cloud_type);
	ClassDB::bind_method(D_METHOD("get_cloud_type"), &WeatherMap3D::get_cloud_type);
	ClassDB::bind_method(D_METHOD("set_cloud_variation", "variation"), &WeatherMap3D::set_cloud_variation);
	ClassDB::bind_method(D_METHOD("get_cloud_variation"), &WeatherMap3D::get_cloud_variation);
	ClassDB::bind_method(D_METHOD("set_cloud_scale", "scale"), &WeatherMap3D::set_cloud_scale);
	ClassDB::bind_method(D_METHOD("get_cloud_scale"), &WeatherMap3D::get_cloud_scale);
	ClassDB::bind_method(D_METHOD("set_rain_rate", "rate"), &WeatherMap3D::set_rain_rate);
	ClassDB::bind_method(D_METHOD("get_rain_rate"), &WeatherMap3D::get_rain_rate);
	ClassDB::bind_method(D_METHOD("set_temperature", "celsius"), &WeatherMap3D::set_temperature);
	ClassDB::bind_method(D_METHOD("get_temperature"), &WeatherMap3D::get_temperature);
	ClassDB::bind_method(D_METHOD("get_air_temperature"), &WeatherMap3D::get_air_temperature);
	ClassDB::bind_method(D_METHOD("get_air_humidity"), &WeatherMap3D::get_air_humidity);
	ClassDB::bind_method(D_METHOD("get_air_mean_temperature"), &WeatherMap3D::get_air_mean_temperature);
	ClassDB::bind_method(D_METHOD("get_water_temperature"), &WeatherMap3D::get_water_temperature);
	ClassDB::bind_method(D_METHOD("get_air_dew_point"), &WeatherMap3D::get_air_dew_point);
	ClassDB::bind_method(D_METHOD("get_air_temperature_at", "position"), &WeatherMap3D::get_air_temperature_at);
	ClassDB::bind_method(D_METHOD("get_air_humidity_at", "position"), &WeatherMap3D::get_air_humidity_at);
	ClassDB::bind_method(D_METHOD("get_sun_sine"), &WeatherMap3D::get_sun_sine);
	ClassDB::bind_method(D_METHOD("set_air_follows_climate", "enabled"), &WeatherMap3D::set_air_follows_climate);
	ClassDB::bind_method(D_METHOD("get_air_follows_climate"), &WeatherMap3D::get_air_follows_climate);
	ClassDB::bind_method(D_METHOD("set_air_daily_cycle", "enabled"), &WeatherMap3D::set_air_daily_cycle);
	ClassDB::bind_method(D_METHOD("get_air_daily_cycle"), &WeatherMap3D::get_air_daily_cycle);
	ClassDB::bind_method(D_METHOD("set_daily_temperature_range", "kelvin"), &WeatherMap3D::set_daily_temperature_range);
	ClassDB::bind_method(D_METHOD("get_daily_temperature_range"), &WeatherMap3D::get_daily_temperature_range);
	ClassDB::bind_method(D_METHOD("set_dew_and_frost", "enabled"), &WeatherMap3D::set_dew_and_frost);
	ClassDB::bind_method(D_METHOD("get_dew_and_frost"), &WeatherMap3D::get_dew_and_frost);
	ClassDB::bind_method(D_METHOD("get_frost_at", "position"), &WeatherMap3D::get_frost_at);
	ClassDB::bind_method(D_METHOD("get_surface_temperature_at", "position"), &WeatherMap3D::get_surface_temperature_at);
	ClassDB::bind_method(D_METHOD("set_sun_drying", "enabled"), &WeatherMap3D::set_sun_drying);
	ClassDB::bind_method(D_METHOD("get_sun_drying"), &WeatherMap3D::get_sun_drying);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("diurnal_shape", "solar_hour", "day_length"), &WeatherMap3D::diurnal_shape);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("get_dust_albedo"), &WeatherMap3D::get_dust_albedo);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("penman_evaporation", "net_radiation", "wind_2m", "celsius", "humidity", "roughness"), &WeatherMap3D::penman_evaporation, DEFVAL(0.03f));
	ClassDB::bind_method(D_METHOD("get_net_radiation_at", "position", "albedo"), &WeatherMap3D::get_net_radiation_at, DEFVAL(0.23f));
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("rain_fraction", "celsius", "humidity"), &WeatherMap3D::rain_fraction);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("depression_storage", "slope"), &WeatherMap3D::depression_storage);
	ClassDB::bind_method(D_METHOD("get_canopy_height_at", "position"), &WeatherMap3D::get_canopy_height_at);
	ClassDB::bind_method(D_METHOD("get_canopy_closure_at", "position"), &WeatherMap3D::get_canopy_closure_at);
	ClassDB::bind_method(D_METHOD("set_surface_water_source", "owner", "rates", "resolution", "rect"), &WeatherMap3D::set_surface_water_source);
	ClassDB::bind_method(D_METHOD("clear_surface_water_source", "owner"), &WeatherMap3D::clear_surface_water_source);
	ClassDB::bind_method(D_METHOD("set_humidity", "humidity"), &WeatherMap3D::set_humidity);
	ClassDB::bind_method(D_METHOD("set_distant_shafts", "enabled"), &WeatherMap3D::set_distant_shafts);
	ClassDB::bind_method(D_METHOD("is_distant_shafts"), &WeatherMap3D::is_distant_shafts);
	ClassDB::bind_method(D_METHOD("set_cloud_cover_map", "enabled"), &WeatherMap3D::set_cloud_cover_map);
	ClassDB::bind_method(D_METHOD("set_sky_view_table", "enabled"), &WeatherMap3D::set_sky_view_table);
	ClassDB::bind_method(D_METHOD("is_sky_view_table"), &WeatherMap3D::is_sky_view_table);
	ClassDB::bind_method(D_METHOD("set_cloud_cell_mask", "enabled"), &WeatherMap3D::set_cloud_cell_mask);
	ClassDB::bind_method(D_METHOD("is_cloud_cell_mask"), &WeatherMap3D::is_cloud_cell_mask);
	ClassDB::bind_method(D_METHOD("set_cloud_cell_table", "enabled"), &WeatherMap3D::set_cloud_cell_table);
	ClassDB::bind_method(D_METHOD("is_cloud_cell_table"), &WeatherMap3D::is_cloud_cell_table);
	ClassDB::bind_method(D_METHOD("set_cloud_sky_vis", "enabled"), &WeatherMap3D::set_cloud_sky_vis);
	ClassDB::bind_method(D_METHOD("is_cloud_sky_vis"), &WeatherMap3D::is_cloud_sky_vis);
	ClassDB::bind_method(D_METHOD("is_cloud_cover_map"), &WeatherMap3D::is_cloud_cover_map);
	ClassDB::bind_method(D_METHOD("set_traced_haze", "enabled"), &WeatherMap3D::set_traced_haze);
	ClassDB::bind_method(D_METHOD("get_traced_haze"), &WeatherMap3D::get_traced_haze);
	ClassDB::bind_method(D_METHOD("set_far_layers", "enabled"), &WeatherMap3D::set_far_layers);
	ClassDB::bind_method(D_METHOD("get_far_layers"), &WeatherMap3D::get_far_layers);
	ClassDB::bind_method(D_METHOD("set_aerosol_haze", "enabled"), &WeatherMap3D::set_aerosol_haze);
	ClassDB::bind_method(D_METHOD("get_aerosol_haze"), &WeatherMap3D::get_aerosol_haze);
	ClassDB::bind_method(D_METHOD("set_haze_visibility", "km"), &WeatherMap3D::set_haze_visibility);
	ClassDB::bind_method(D_METHOD("get_haze_visibility"), &WeatherMap3D::get_haze_visibility);
	ClassDB::bind_method(D_METHOD("set_haze_height", "m"), &WeatherMap3D::set_haze_height);
	ClassDB::bind_method(D_METHOD("get_haze_height"), &WeatherMap3D::get_haze_height);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("aerosol_extinction", "dry_visibility_km", "humidity"), &WeatherMap3D::aerosol_extinction);
	ClassDB::bind_method(D_METHOD("get_humidity"), &WeatherMap3D::get_humidity);
	ClassDB::bind_method(D_METHOD("set_surface_storage", "mm"), &WeatherMap3D::set_surface_storage);
	ClassDB::bind_method(D_METHOD("get_surface_storage"), &WeatherMap3D::get_surface_storage);
	ClassDB::bind_method(D_METHOD("set_puddle_max_depth", "mm"), &WeatherMap3D::set_puddle_max_depth);
	ClassDB::bind_method(D_METHOD("get_puddle_max_depth"), &WeatherMap3D::get_puddle_max_depth);
	ClassDB::bind_method(D_METHOD("set_puddle_drain_rate", "mm_per_hour"), &WeatherMap3D::set_puddle_drain_rate);
	ClassDB::bind_method(D_METHOD("get_puddle_drain_rate"), &WeatherMap3D::get_puddle_drain_rate);
	ClassDB::bind_method(D_METHOD("set_painted_map", "map"), &WeatherMap3D::set_painted_map);
	ClassDB::bind_method(D_METHOD("get_painted_map"), &WeatherMap3D::get_painted_map);
	ClassDB::bind_method(D_METHOD("set_painted_map_rect", "rect"), &WeatherMap3D::set_painted_map_rect);
	ClassDB::bind_method(D_METHOD("get_painted_map_rect"), &WeatherMap3D::get_painted_map_rect);
	ClassDB::bind_method(D_METHOD("set_contact_wetness_enabled", "enabled"), &WeatherMap3D::set_contact_wetness_enabled);
	ClassDB::bind_method(D_METHOD("is_contact_wetness_enabled"), &WeatherMap3D::is_contact_wetness_enabled);
	ClassDB::bind_method(D_METHOD("set_contact_wetness_resolution", "resolution"), &WeatherMap3D::set_contact_wetness_resolution);
	ClassDB::bind_method(D_METHOD("get_contact_wetness_resolution"), &WeatherMap3D::get_contact_wetness_resolution);
	ClassDB::bind_method(D_METHOD("set_contact_wetness_size", "size"), &WeatherMap3D::set_contact_wetness_size);
	ClassDB::bind_method(D_METHOD("get_contact_wetness_size"), &WeatherMap3D::get_contact_wetness_size);
	ClassDB::bind_method(D_METHOD("set_contact_wetness_dry_time", "seconds"), &WeatherMap3D::set_contact_wetness_dry_time);
	ClassDB::bind_method(D_METHOD("get_contact_wetness_dry_time"), &WeatherMap3D::get_contact_wetness_dry_time);
	ClassDB::bind_method(D_METHOD("add_contact_wetness", "position", "radius", "amount"), &WeatherMap3D::add_contact_wetness, DEFVAL(1.0f));
	ClassDB::bind_method(D_METHOD("add_contact_wetness_grid", "values", "width", "height", "rect"), &WeatherMap3D::add_contact_wetness_grid);
	ClassDB::bind_method(D_METHOD("get_contact_wetness_at", "position"), &WeatherMap3D::get_contact_wetness_at);
	ClassDB::bind_method(D_METHOD("get_contact_drying_time"), &WeatherMap3D::get_contact_drying_time);
	ClassDB::bind_method(D_METHOD("get_contact_wetness_rect"), &WeatherMap3D::get_contact_wetness_rect);
	ClassDB::bind_method(D_METHOD("set_publish_shader_globals", "enabled"), &WeatherMap3D::set_publish_shader_globals);
	ClassDB::bind_method(D_METHOD("get_publish_shader_globals"), &WeatherMap3D::get_publish_shader_globals);

	ClassDB::bind_method(D_METHOD("snap_to_settings"), &WeatherMap3D::snap_to_settings);
	ClassDB::bind_method(D_METHOD("advance", "seconds"), &WeatherMap3D::advance);
	ClassDB::bind_method(D_METHOD("add_storm", "position", "radius", "rain_rate", "outflow", "lifetime", "age"), &WeatherMap3D::add_storm, DEFVAL(1500.0f), DEFVAL(30.0f), DEFVAL(10.0f), DEFVAL(3600.0f), DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("set_storm_age", "id", "seconds"), &WeatherMap3D::set_storm_age);
	ClassDB::bind_method(D_METHOD("add_shower", "position", "radius", "rain_rate", "lifetime", "age"), &WeatherMap3D::add_shower, DEFVAL(SHOWER_RADIUS), DEFVAL(SHOWER_RAIN), DEFVAL(SHOWER_LIFETIME), DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("get_storm_age", "id"), &WeatherMap3D::get_storm_age);
	ClassDB::bind_method(D_METHOD("remove_storm", "id"), &WeatherMap3D::remove_storm);
	ClassDB::bind_method(D_METHOD("add_vortex", "position", "radius", "swirl", "updraft", "spin"), &WeatherMap3D::add_vortex, DEFVAL(1.0f));
	ClassDB::bind_method(D_METHOD("set_vortex", "id", "position", "radius", "swirl", "updraft"), &WeatherMap3D::set_vortex);
	ClassDB::bind_method(D_METHOD("remove_vortex", "id"), &WeatherMap3D::remove_vortex);
	ClassDB::bind_method(D_METHOD("get_vortex_count"), &WeatherMap3D::get_vortex_count);
	ClassDB::bind_method(D_METHOD("add_gust_front", "origin", "direction", "peak", "half_width", "reach", "speed", "rise", "decay", "depth", "age"), &WeatherMap3D::add_gust_front, DEFVAL(2000.0f), DEFVAL(10000.0f), DEFVAL(15.0f), DEFVAL(60.0f), DEFVAL(130.0f), DEFVAL(400.0f), DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("remove_gust_front", "id"), &WeatherMap3D::remove_gust_front);
	ClassDB::bind_method(D_METHOD("clear_gust_fronts"), &WeatherMap3D::clear_gust_fronts);
	ClassDB::bind_method(D_METHOD("get_gust_front_count"), &WeatherMap3D::get_gust_front_count);
	ClassDB::bind_method(D_METHOD("get_gust_front_wind_at", "position", "height_above_ground"), &WeatherMap3D::get_gust_front_wind_at, DEFVAL(10.0f));
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("gust_front_profile", "height", "depth"), &WeatherMap3D::gust_front_profile);
	ClassDB::bind_method(D_METHOD("get_vortex_wind_at", "position", "height_above_ground"), &WeatherMap3D::get_vortex_wind_at, DEFVAL(10.0f));
	ClassDB::bind_method(D_METHOD("clear_storms"), &WeatherMap3D::clear_storms);
	ClassDB::bind_method(D_METHOD("set_smoke_haze", "enabled"), &WeatherMap3D::set_smoke_haze);
	ClassDB::bind_method(D_METHOD("is_smoke_haze"), &WeatherMap3D::is_smoke_haze);
	ClassDB::bind_method(D_METHOD("set_smoke_lifetime", "seconds"), &WeatherMap3D::set_smoke_lifetime);
	ClassDB::bind_method(D_METHOD("get_smoke_lifetime"), &WeatherMap3D::get_smoke_lifetime);
	ClassDB::bind_method(D_METHOD("set_smoke_washout", "enabled"), &WeatherMap3D::set_smoke_washout);
	ClassDB::bind_method(D_METHOD("is_smoke_washout"), &WeatherMap3D::is_smoke_washout);
	ClassDB::bind_method(D_METHOD("get_smoke_at", "position"), &WeatherMap3D::get_smoke_at);
	ClassDB::bind_method(D_METHOD("set_dust_storms", "enabled"), &WeatherMap3D::set_dust_storms);
	ClassDB::bind_method(D_METHOD("is_dust_storms"), &WeatherMap3D::is_dust_storms);
	ClassDB::bind_method(D_METHOD("set_dust_source_share", "share"), &WeatherMap3D::set_dust_source_share);
	ClassDB::bind_method(D_METHOD("get_dust_source_share"), &WeatherMap3D::get_dust_source_share);
	ClassDB::bind_method(D_METHOD("set_dust_clay", "percent"), &WeatherMap3D::set_dust_clay);
	ClassDB::bind_method(D_METHOD("get_dust_clay"), &WeatherMap3D::get_dust_clay);
	ClassDB::bind_method(D_METHOD("set_dust_layer_depth", "depth"), &WeatherMap3D::set_dust_layer_depth);
	ClassDB::bind_method(D_METHOD("get_dust_layer_depth"), &WeatherMap3D::get_dust_layer_depth);
	ClassDB::bind_method(D_METHOD("set_dust_emission_scale", "scale"), &WeatherMap3D::set_dust_emission_scale);
	ClassDB::bind_method(D_METHOD("get_dust_emission_scale"), &WeatherMap3D::get_dust_emission_scale);
	ClassDB::bind_method(D_METHOD("get_dust_at", "position"), &WeatherMap3D::get_dust_at);
	ClassDB::bind_method(D_METHOD("get_dust_top_at", "position"), &WeatherMap3D::get_dust_top_at);
	ClassDB::bind_method(D_METHOD("get_dust_head_at", "position"), &WeatherMap3D::get_dust_head_at);
	ClassDB::bind_method(D_METHOD("get_dust_concentration_at", "position"), &WeatherMap3D::get_dust_concentration_at);
	ClassDB::bind_method(D_METHOD("get_dust_optical_depth_at", "position"), &WeatherMap3D::get_dust_optical_depth_at);
	ClassDB::bind_method(D_METHOD("get_dust_flux_for", "wind10", "loose", "wetness"), &WeatherMap3D::get_dust_flux_for);
	ClassDB::bind_method(D_METHOD("add_dust", "position", "kg"), &WeatherMap3D::add_dust);
	ClassDB::bind_method(D_METHOD("clear_dust"), &WeatherMap3D::clear_dust);
	ClassDB::bind_method(D_METHOD("get_smoke_concentration_at", "position"), &WeatherMap3D::get_smoke_concentration_at);
	ClassDB::bind_method(D_METHOD("set_smoke_in_pools", "enabled"), &WeatherMap3D::set_smoke_in_pools);
	ClassDB::bind_method(D_METHOD("is_smoke_in_pools_enabled"), &WeatherMap3D::is_smoke_in_pools_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "smoke_in_pools"), "set_smoke_in_pools", "is_smoke_in_pools_enabled");
	ClassDB::bind_method(D_METHOD("get_smoke_optical_depth_at", "position"), &WeatherMap3D::get_smoke_optical_depth_at);
	ClassDB::bind_method(D_METHOD("get_smoke_transmittance", "position", "to_sun"), &WeatherMap3D::get_smoke_transmittance);
	ClassDB::bind_method(D_METHOD("get_aerosol_transmittance", "position", "to_sun"), &WeatherMap3D::get_aerosol_transmittance);
	ClassDB::bind_method(D_METHOD("add_smoke", "position", "kg"), &WeatherMap3D::add_smoke);
	ClassDB::bind_method(D_METHOD("clear_smoke"), &WeatherMap3D::clear_smoke);
	ClassDB::bind_method(D_METHOD("set_fire_clouds", "enabled"), &WeatherMap3D::set_fire_clouds);
	ClassDB::bind_method(D_METHOD("is_fire_clouds"), &WeatherMap3D::is_fire_clouds);
	ClassDB::bind_method(D_METHOD("get_fire_cloud_count"), &WeatherMap3D::get_fire_cloud_count);
	ClassDB::bind_method(D_METHOD("get_fire_cloud_for", "heat"), &WeatherMap3D::get_fire_cloud_for);
	ClassDB::bind_method(D_METHOD("get_storm_count"), &WeatherMap3D::get_storm_count);
	ClassDB::bind_method(D_METHOD("get_cloud_top_at", "position"), &WeatherMap3D::get_cloud_top_at);
	ClassDB::bind_method(D_METHOD("set_precipitation_extinction", "source", "sigma", "height_scale", "albedo", "centre", "radius", "fall_speed"), &WeatherMap3D::set_precipitation_extinction, DEFVAL(0.95f), DEFVAL(Vector3()), DEFVAL(0.0f), DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("set_rain_curtains", "enabled"), &WeatherMap3D::set_rain_curtains);
	ClassDB::bind_method(D_METHOD("is_rain_curtains"), &WeatherMap3D::is_rain_curtains);
	ClassDB::bind_method(D_METHOD("clear_precipitation_extinction", "source"), &WeatherMap3D::clear_precipitation_extinction);
	ClassDB::bind_method(D_METHOD("get_precipitation_extinction_at", "position"), &WeatherMap3D::get_precipitation_extinction_at);
	ClassDB::bind_method(D_METHOD("set_drive_environment_fog", "enabled"), &WeatherMap3D::set_drive_environment_fog);
	ClassDB::bind_method(D_METHOD("get_drive_environment_fog"), &WeatherMap3D::get_drive_environment_fog);
	ClassDB::bind_method(D_METHOD("get_wind_at", "position", "height_above_ground"), &WeatherMap3D::get_wind_at, DEFVAL(-1.0f));
	ClassDB::bind_method(D_METHOD("set_shelter_enabled", "enabled"), &WeatherMap3D::set_shelter_enabled);
	ClassDB::bind_method(D_METHOD("get_shelter_enabled"), &WeatherMap3D::get_shelter_enabled);
	ClassDB::bind_method(D_METHOD("set_shelter_extent", "extent"), &WeatherMap3D::set_shelter_extent);
	ClassDB::bind_method(D_METHOD("get_shelter_extent"), &WeatherMap3D::get_shelter_extent);
	ClassDB::bind_method(D_METHOD("set_shelter_resolution", "resolution"), &WeatherMap3D::set_shelter_resolution);
	ClassDB::bind_method(D_METHOD("get_shelter_resolution"), &WeatherMap3D::get_shelter_resolution);
	ClassDB::bind_method(D_METHOD("set_canopy_map", "map"), &WeatherMap3D::set_canopy_map);
	ClassDB::bind_method(D_METHOD("get_canopy_map"), &WeatherMap3D::get_canopy_map);
	ClassDB::bind_method(D_METHOD("set_canopy_map_rect", "rect"), &WeatherMap3D::set_canopy_map_rect);
	ClassDB::bind_method(D_METHOD("get_canopy_map_rect"), &WeatherMap3D::get_canopy_map_rect);
	ClassDB::bind_method(D_METHOD("set_canopy_map_max_height", "height"), &WeatherMap3D::set_canopy_map_max_height);
	ClassDB::bind_method(D_METHOD("get_canopy_map_max_height"), &WeatherMap3D::get_canopy_map_max_height);
	ClassDB::bind_method(D_METHOD("set_eddy_size", "size"), &WeatherMap3D::set_eddy_size);
	ClassDB::bind_method(D_METHOD("get_eddy_size"), &WeatherMap3D::get_eddy_size);
	ClassDB::bind_method(D_METHOD("set_eddy_strength", "strength"), &WeatherMap3D::set_eddy_strength);
	ClassDB::bind_method(D_METHOD("get_eddy_strength"), &WeatherMap3D::get_eddy_strength);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("eddy_curl", "q", "height_over_size"), &WeatherMap3D::eddy_curl);
	ClassDB::bind_method(D_METHOD("get_eddy_share"), &WeatherMap3D::get_eddy_share);
	ClassDB::bind_method(D_METHOD("get_roughness_now"), &WeatherMap3D::get_roughness_now);
	ClassDB::bind_method(D_METHOD("set_snow_roughness_enabled", "enabled"), &WeatherMap3D::set_snow_roughness_enabled);
	ClassDB::bind_method(D_METHOD("is_snow_roughness_enabled"), &WeatherMap3D::is_snow_roughness_enabled);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("snow_roughness", "ground_z0", "snow_depth"), &WeatherMap3D::snow_roughness);
	ClassDB::bind_method(D_METHOD("set_boundary_layer_diurnal", "enabled"), &WeatherMap3D::set_boundary_layer_diurnal);
	ClassDB::bind_method(D_METHOD("is_boundary_layer_diurnal"), &WeatherMap3D::is_boundary_layer_diurnal);
	ClassDB::bind_method(D_METHOD("get_boundary_layer_now"), &WeatherMap3D::get_boundary_layer_now);
	ClassDB::bind_method(D_METHOD("get_surface_heat_flux"), &WeatherMap3D::get_surface_heat_flux);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("stable_boundary_layer_depth", "ustar", "heat_flux", "coriolis", "air_kelvin"), &WeatherMap3D::stable_boundary_layer_depth);
	ClassDB::bind_method(D_METHOD("get_sigma_u", "wind10"), &WeatherMap3D::get_sigma_u);
	ClassDB::bind_method(D_METHOD("set_gust_patch_size", "size"), &WeatherMap3D::set_gust_patch_size);
	ClassDB::bind_method(D_METHOD("get_gust_patch_size"), &WeatherMap3D::get_gust_patch_size);
	ClassDB::bind_method(D_METHOD("set_gust_patch_strength", "strength"), &WeatherMap3D::set_gust_patch_strength);
	ClassDB::bind_method(D_METHOD("get_gust_patch_strength"), &WeatherMap3D::get_gust_patch_strength);
	ClassDB::bind_method(D_METHOD("add_canopy", "center", "radius", "height", "density"), &WeatherMap3D::add_canopy, DEFVAL(2.5f));
	ClassDB::bind_method(D_METHOD("remove_canopy", "id"), &WeatherMap3D::remove_canopy);
	ClassDB::bind_method(D_METHOD("add_shelter_box", "box"), &WeatherMap3D::add_shelter_box);
	ClassDB::bind_method(D_METHOD("remove_shelter_box", "id"), &WeatherMap3D::remove_shelter_box);
	ClassDB::bind_method(D_METHOD("clear_shelter"), &WeatherMap3D::clear_shelter);
	ClassDB::bind_method(D_METHOD("rebake_shelter"), &WeatherMap3D::rebake_shelter);
	ClassDB::bind_method(D_METHOD("get_shelter_bake_time"), &WeatherMap3D::get_shelter_bake_time);
	ClassDB::bind_method(D_METHOD("get_shelter_at", "position", "height_above_ground"), &WeatherMap3D::get_shelter_at, DEFVAL(-1.0f));
	ClassDB::bind_method(D_METHOD("get_obstacle_height_at", "position"), &WeatherMap3D::get_obstacle_height_at);
	ClassDB::bind_method(D_METHOD("get_obstacle_lee_at", "position"), &WeatherMap3D::get_obstacle_lee_at);
	ClassDB::bind_method(D_METHOD("get_shelter_texture"), &WeatherMap3D::get_shelter_texture);
	ClassDB::bind_method(D_METHOD("get_shelter_rect"), &WeatherMap3D::get_shelter_rect);
	ClassDB::bind_static_method("WeatherMap3D", D_METHOD("get_wind_shader_code"), &WeatherMap3D::get_wind_shader_code);
	ClassDB::bind_method(D_METHOD("get_mean_wind_at", "position", "terrain"), &WeatherMap3D::get_mean_wind_at, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("get_wind_aloft", "position", "altitude"), &WeatherMap3D::get_wind_aloft);
	ClassDB::bind_method(D_METHOD("get_cloud_steering"), &WeatherMap3D::get_cloud_steering);
	ClassDB::bind_method(D_METHOD("get_cirrocumulus_share"), &WeatherMap3D::get_cirrocumulus_share);
	ClassDB::bind_method(D_METHOD("set_boundary_layer_height", "height"), &WeatherMap3D::set_boundary_layer_height);
	ClassDB::bind_method(D_METHOD("get_boundary_layer_height"), &WeatherMap3D::get_boundary_layer_height);
	ClassDB::bind_method(D_METHOD("set_wind_shear_aloft", "shear"), &WeatherMap3D::set_wind_shear_aloft);
	ClassDB::bind_method(D_METHOD("get_wind_shear_aloft"), &WeatherMap3D::get_wind_shear_aloft);
	ClassDB::bind_method(D_METHOD("set_terrain_wind_enabled", "enabled"), &WeatherMap3D::set_terrain_wind_enabled);
	ClassDB::bind_method(D_METHOD("is_terrain_wind_enabled"), &WeatherMap3D::is_terrain_wind_enabled);
	ClassDB::bind_method(D_METHOD("set_terrain_source", "path"), &WeatherMap3D::set_terrain_source);
	ClassDB::bind_method(D_METHOD("get_terrain_source"), &WeatherMap3D::get_terrain_source);
	ClassDB::bind_method(D_METHOD("set_terrain_collision_mask", "mask"), &WeatherMap3D::set_terrain_collision_mask);
	ClassDB::bind_method(D_METHOD("get_terrain_collision_mask"), &WeatherMap3D::get_terrain_collision_mask);
	ClassDB::bind_method(D_METHOD("set_terrain_wind_extent", "extent"), &WeatherMap3D::set_terrain_wind_extent);
	ClassDB::bind_method(D_METHOD("get_terrain_wind_extent"), &WeatherMap3D::get_terrain_wind_extent);
	ClassDB::bind_method(D_METHOD("set_terrain_wind_resolution", "resolution"), &WeatherMap3D::set_terrain_wind_resolution);
	ClassDB::bind_method(D_METHOD("get_terrain_wind_resolution"), &WeatherMap3D::get_terrain_wind_resolution);
	ClassDB::bind_method(D_METHOD("set_terrain_curvature_length", "length"), &WeatherMap3D::set_terrain_curvature_length);
	ClassDB::bind_method(D_METHOD("get_terrain_curvature_length"), &WeatherMap3D::get_terrain_curvature_length);
	ClassDB::bind_method(D_METHOD("set_terrain_slope_weight", "weight"), &WeatherMap3D::set_terrain_slope_weight);
	ClassDB::bind_method(D_METHOD("get_terrain_slope_weight"), &WeatherMap3D::get_terrain_slope_weight);
	ClassDB::bind_method(D_METHOD("set_terrain_curvature_weight", "weight"), &WeatherMap3D::set_terrain_curvature_weight);
	ClassDB::bind_method(D_METHOD("get_terrain_curvature_weight"), &WeatherMap3D::get_terrain_curvature_weight);
	ClassDB::bind_method(D_METHOD("set_terrain_lee_reach", "reach"), &WeatherMap3D::set_terrain_lee_reach);
	ClassDB::bind_method(D_METHOD("get_terrain_lee_reach"), &WeatherMap3D::get_terrain_lee_reach);
	ClassDB::bind_method(D_METHOD("set_terrain_lee_strength", "strength"), &WeatherMap3D::set_terrain_lee_strength);
	ClassDB::bind_method(D_METHOD("get_terrain_lee_strength"), &WeatherMap3D::get_terrain_lee_strength);
	ClassDB::bind_method(D_METHOD("set_terrain_floor", "height"), &WeatherMap3D::set_terrain_floor);
	ClassDB::bind_method(D_METHOD("get_terrain_floor"), &WeatherMap3D::get_terrain_floor);
	ClassDB::bind_method(D_METHOD("rebake_terrain_wind"), &WeatherMap3D::rebake_terrain_wind);
	ClassDB::bind_method(D_METHOD("get_ground_edit_reads"), &WeatherMap3D::get_ground_edit_reads);
	ClassDB::bind_method(D_METHOD("is_terrain_wind_ready"), &WeatherMap3D::is_terrain_wind_ready);
	ClassDB::bind_method(D_METHOD("get_terrain_wind_derive_time"), &WeatherMap3D::get_terrain_wind_derive_time);
	ClassDB::bind_method(D_METHOD("get_terrain_wind_rect"), &WeatherMap3D::get_terrain_wind_rect);
	ClassDB::bind_method(D_METHOD("get_terrain_speed_factor_at", "position"), &WeatherMap3D::get_terrain_speed_factor_at);
	ClassDB::bind_method(D_METHOD("get_terrain_divert_at", "position"), &WeatherMap3D::get_terrain_divert_at);
	ClassDB::bind_method(D_METHOD("get_terrain_ground_at", "position"), &WeatherMap3D::get_terrain_ground_at);
	ClassDB::bind_method(D_METHOD("get_terrain_lee_at", "position"), &WeatherMap3D::get_terrain_lee_at);
	ClassDB::bind_method(D_METHOD("get_rain_at", "position"), &WeatherMap3D::get_rain_at);
	ClassDB::bind_method(D_METHOD("set_orographic_rain", "enabled"), &WeatherMap3D::set_orographic_rain);
	ClassDB::bind_method(D_METHOD("is_orographic_rain_enabled"), &WeatherMap3D::is_orographic_rain_enabled);
	ClassDB::bind_method(D_METHOD("get_orographic_factor_at", "position"), &WeatherMap3D::get_orographic_factor_at);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "orographic_rain"), "set_orographic_rain", "is_orographic_rain_enabled");
	ClassDB::bind_method(D_METHOD("set_cold_pools", "enabled"), &WeatherMap3D::set_cold_pools);
	ClassDB::bind_method(D_METHOD("is_cold_pools_enabled"), &WeatherMap3D::is_cold_pools_enabled);
	ClassDB::bind_method(D_METHOD("set_cold_pool_strength", "celsius"), &WeatherMap3D::set_cold_pool_strength);
	ClassDB::bind_method(D_METHOD("get_cold_pool_strength"), &WeatherMap3D::get_cold_pool_strength);
	ClassDB::bind_method(D_METHOD("get_cold_pool_at", "position"), &WeatherMap3D::get_cold_pool_at);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cold_pools"), "set_cold_pools", "is_cold_pools_enabled");
	ClassDB::bind_method(D_METHOD("set_sea_breezes", "enabled"), &WeatherMap3D::set_sea_breezes);
	ClassDB::bind_method(D_METHOD("is_sea_breezes_enabled"), &WeatherMap3D::is_sea_breezes_enabled);
	ClassDB::bind_method(D_METHOD("get_sea_breeze_at", "position"), &WeatherMap3D::get_sea_breeze_at);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sea_breezes"), "set_sea_breezes", "is_sea_breezes_enabled");
	ClassDB::bind_method(D_METHOD("set_upslope_winds", "enabled"), &WeatherMap3D::set_upslope_winds);
	ClassDB::bind_method(D_METHOD("is_upslope_winds_enabled"), &WeatherMap3D::is_upslope_winds_enabled);
	ClassDB::bind_method(D_METHOD("get_ridge_cloud_count"), &WeatherMap3D::get_ridge_cloud_count);
	ClassDB::bind_method(D_METHOD("set_late_frost", "enabled"), &WeatherMap3D::set_late_frost);
	ClassDB::bind_method(D_METHOD("is_late_frost_enabled"), &WeatherMap3D::is_late_frost_enabled);
	ClassDB::bind_method(D_METHOD("get_leaf_frost_at", "position"), &WeatherMap3D::get_leaf_frost_at);
	ClassDB::bind_method(D_METHOD("set_foehn_winds", "enabled"), &WeatherMap3D::set_foehn_winds);
	ClassDB::bind_method(D_METHOD("is_foehn_winds_enabled"), &WeatherMap3D::is_foehn_winds_enabled);
	ClassDB::bind_method(D_METHOD("get_foehn_at", "position"), &WeatherMap3D::get_foehn_at);
	ClassDB::bind_method(D_METHOD("set_valley_winds", "enabled"), &WeatherMap3D::set_valley_winds);
	ClassDB::bind_method(D_METHOD("is_valley_winds_enabled"), &WeatherMap3D::is_valley_winds_enabled);
	ClassDB::bind_method(D_METHOD("get_valley_wind_at", "position"), &WeatherMap3D::get_valley_wind_at);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "upslope_winds"), "set_upslope_winds", "is_upslope_winds_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "late_frost"), "set_late_frost", "is_late_frost_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "foehn_winds"), "set_foehn_winds", "is_foehn_winds_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "valley_winds"), "set_valley_winds", "is_valley_winds_enabled");
	ClassDB::bind_method(D_METHOD("set_drainage_winds", "enabled"), &WeatherMap3D::set_drainage_winds);
	ClassDB::bind_method(D_METHOD("is_drainage_winds_enabled"), &WeatherMap3D::is_drainage_winds_enabled);
	ClassDB::bind_method(D_METHOD("get_drainage_wind_at", "position", "height_above_ground"), &WeatherMap3D::get_drainage_wind_at, DEFVAL(-1.0f));
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "drainage_winds"), "set_drainage_winds", "is_drainage_winds_enabled");
	ClassDB::bind_method(D_METHOD("set_valley_fog", "enabled"), &WeatherMap3D::set_valley_fog);
	ClassDB::bind_method(D_METHOD("is_valley_fog_enabled"), &WeatherMap3D::is_valley_fog_enabled);
	ClassDB::bind_method(D_METHOD("set_valley_fog_density", "sigma"), &WeatherMap3D::set_valley_fog_density);
	ClassDB::bind_method(D_METHOD("get_valley_fog_density"), &WeatherMap3D::get_valley_fog_density);
	ClassDB::bind_method(D_METHOD("get_valley_fog_top_at", "position"), &WeatherMap3D::get_valley_fog_top_at);
	ClassDB::bind_method(D_METHOD("get_valley_fog_depth_at", "position"), &WeatherMap3D::get_valley_fog_depth_at);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "valley_fog"), "set_valley_fog", "is_valley_fog_enabled");
	ClassDB::bind_method(D_METHOD("set_ground_mist", "enabled"), &WeatherMap3D::set_ground_mist);
	ClassDB::bind_method(D_METHOD("is_ground_mist_enabled"), &WeatherMap3D::is_ground_mist_enabled);
	ClassDB::bind_method(D_METHOD("set_ground_mist_density", "sigma"), &WeatherMap3D::set_ground_mist_density);
	ClassDB::bind_method(D_METHOD("get_ground_mist_density"), &WeatherMap3D::get_ground_mist_density);
	ClassDB::bind_method(D_METHOD("set_ground_mist_depth", "depth"), &WeatherMap3D::set_ground_mist_depth);
	ClassDB::bind_method(D_METHOD("get_ground_mist_depth"), &WeatherMap3D::get_ground_mist_depth);
	ClassDB::bind_method(D_METHOD("set_ground_mist_pixel_distance", "distance"), &WeatherMap3D::set_ground_mist_pixel_distance);
	ClassDB::bind_method(D_METHOD("get_ground_mist_pixel_distance"), &WeatherMap3D::get_ground_mist_pixel_distance);
	ClassDB::bind_method(D_METHOD("set_ground_mist_override", "amount"), &WeatherMap3D::set_ground_mist_override);
	ClassDB::bind_method(D_METHOD("get_ground_mist_override"), &WeatherMap3D::get_ground_mist_override);
	ClassDB::bind_method(D_METHOD("get_ground_mist_amount"), &WeatherMap3D::get_ground_mist_amount);
	ClassDB::bind_method(D_METHOD("get_ground_mist_at", "position"), &WeatherMap3D::get_ground_mist_at);
	ClassDB::bind_method(D_METHOD("get_ground_mist_depth_at", "position"), &WeatherMap3D::get_ground_mist_depth_at);
	ClassDB::bind_method(D_METHOD("set_ground_mist_near", "centre", "radius"), &WeatherMap3D::set_ground_mist_near);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ground_mist"), "set_ground_mist", "is_ground_mist_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ground_mist_density", PROPERTY_HINT_RANGE, "0,0.2,0.001,suffix:1/m"), "set_ground_mist_density", "get_ground_mist_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ground_mist_depth", PROPERTY_HINT_RANGE, "0,20,0.1,suffix:m"), "set_ground_mist_depth", "get_ground_mist_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ground_mist_pixel_distance", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,suffix:m"), "set_ground_mist_pixel_distance", "get_ground_mist_pixel_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ground_mist_override", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_ground_mist_override", "get_ground_mist_override");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "valley_fog_density", PROPERTY_HINT_RANGE, "0,0.2,0.001,suffix:1/m"), "set_valley_fog_density", "get_valley_fog_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cold_pool_strength", PROPERTY_HINT_RANGE, "0,15,0.1,suffix:C"), "set_cold_pool_strength", "get_cold_pool_strength");
	ClassDB::bind_method(D_METHOD("get_cloud_cover_at", "position"), &WeatherMap3D::get_cloud_cover_at);
	ClassDB::bind_method(D_METHOD("set_editor_preview", "enable"), &WeatherMap3D::set_editor_preview);
	ClassDB::bind_method(D_METHOD("is_editor_preview"), &WeatherMap3D::is_editor_preview);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editor_preview"), "set_editor_preview", "is_editor_preview");
	ClassDB::bind_method(D_METHOD("find_sun_behind_cloud", "eye", "view_dir", "heading_range_deg", "elevation_range_deg"), &WeatherMap3D::find_sun_behind_cloud);
	ClassDB::bind_method(D_METHOD("get_high_cloud_cover_at", "position"), &WeatherMap3D::get_high_cloud_cover_at);
	ClassDB::bind_method(D_METHOD("get_mid_cloud_cover_at", "position"), &WeatherMap3D::get_mid_cloud_cover_at);
	ClassDB::bind_method(D_METHOD("get_mid_cloud_optical_depth_at", "position"), &WeatherMap3D::get_mid_cloud_optical_depth_at);
	ClassDB::bind_method(D_METHOD("add_cloud_light", "position", "color", "energy", "reach"), &WeatherMap3D::add_cloud_light);
	ClassDB::bind_method(D_METHOD("set_cloud_light", "id", "position", "color", "energy", "reach"), &WeatherMap3D::set_cloud_light);
	ClassDB::bind_method(D_METHOD("remove_cloud_light", "id"), &WeatherMap3D::remove_cloud_light);
	ClassDB::bind_method(D_METHOD("add_town_light", "position", "radius", "lumens", "temperature"), &WeatherMap3D::add_town_light, DEFVAL(2100.0f));
	ClassDB::bind_method(D_METHOD("set_town_light", "id", "position", "radius", "lumens", "temperature"), &WeatherMap3D::set_town_light);
	ClassDB::bind_method(D_METHOD("remove_town_light", "id"), &WeatherMap3D::remove_town_light);
	ClassDB::bind_method(D_METHOD("get_town_light_count"), &WeatherMap3D::get_town_light_count);
	ClassDB::bind_method(D_METHOD("get_town_lights"), &WeatherMap3D::get_town_lights);
	ClassDB::bind_method(D_METHOD("get_town_illuminance_at", "position"), &WeatherMap3D::get_town_illuminance_at);
	ClassDB::bind_method(D_METHOD("set_town_ground_reflectance", "value"), &WeatherMap3D::set_town_ground_reflectance);
	ClassDB::bind_method(D_METHOD("get_town_ground_reflectance"), &WeatherMap3D::get_town_ground_reflectance);
	ClassDB::bind_method(D_METHOD("set_town_direct_share", "value"), &WeatherMap3D::set_town_direct_share);
	ClassDB::bind_method(D_METHOD("get_town_direct_share"), &WeatherMap3D::get_town_direct_share);
	ClassDB::bind_method(D_METHOD("get_cloud_light_count"), &WeatherMap3D::get_cloud_light_count);
	ClassDB::bind_method(D_METHOD("get_cloud_lights"), &WeatherMap3D::get_cloud_lights);
	ClassDB::bind_method(D_METHOD("add_cloud_effector", "position", "radius", "strength"), &WeatherMap3D::add_cloud_effector);
	ClassDB::bind_method(D_METHOD("set_cloud_effector", "id", "position", "radius", "strength"), &WeatherMap3D::set_cloud_effector);
	ClassDB::bind_method(D_METHOD("remove_cloud_effector", "id"), &WeatherMap3D::remove_cloud_effector);
	ClassDB::bind_method(D_METHOD("get_cloud_effector_count"), &WeatherMap3D::get_cloud_effector_count);
	ClassDB::bind_method(D_METHOD("get_cloud_effector_at", "position"), &WeatherMap3D::get_cloud_effector_at);
	ClassDB::bind_method(D_METHOD("set_wave_clouds", "enabled"), &WeatherMap3D::set_wave_clouds);
	ClassDB::bind_method(D_METHOD("set_lake_effect_snow", "enabled"), &WeatherMap3D::set_lake_effect_snow);
	ClassDB::bind_method(D_METHOD("is_lake_effect_snow"), &WeatherMap3D::is_lake_effect_snow);
	ClassDB::bind_method(D_METHOD("get_lake_effect_at", "position"), &WeatherMap3D::get_lake_effect_at);
	ClassDB::bind_method(D_METHOD("get_lake_fetch_at", "position"), &WeatherMap3D::get_lake_fetch_at);
	ClassDB::bind_method(D_METHOD("is_lake_effect_ready"), &WeatherMap3D::is_lake_effect_ready);
	ClassDB::bind_method(D_METHOD("set_water_temperature", "celsius"), &WeatherMap3D::set_water_temperature);
	ClassDB::bind_method(D_METHOD("get_water_temperature_setting"), &WeatherMap3D::get_water_temperature_setting);
	ClassDB::bind_method(D_METHOD("is_wave_clouds"), &WeatherMap3D::is_wave_clouds);
	ClassDB::bind_method(D_METHOD("get_mountain_wave_at", "position"), &WeatherMap3D::get_mountain_wave_at);
	ClassDB::bind_method(D_METHOD("get_mountain_wave_velocity_at", "position"), &WeatherMap3D::get_mountain_wave_velocity_at);
	ClassDB::bind_method(D_METHOD("get_wave_cloud_density_at", "position"), &WeatherMap3D::get_wave_cloud_density_at);
	ClassDB::bind_method(D_METHOD("get_wave_cloud_slab"), &WeatherMap3D::get_wave_cloud_slab);
	ClassDB::bind_method(D_METHOD("get_cloud_type_at", "position"), &WeatherMap3D::get_cloud_type_at);
	ClassDB::bind_method(D_METHOD("get_wetness_at", "position"), &WeatherMap3D::get_wetness_at);
	ClassDB::bind_method(D_METHOD("get_puddle_at", "position"), &WeatherMap3D::get_puddle_at);
	ClassDB::bind_method(D_METHOD("get_weather_time"), &WeatherMap3D::get_weather_time);
	ClassDB::bind_method(D_METHOD("get_wind_texture"), &WeatherMap3D::get_wind_texture);
	ClassDB::bind_method(D_METHOD("get_state_texture"), &WeatherMap3D::get_state_texture);
	ClassDB::bind_method(D_METHOD("get_gust_texture"), &WeatherMap3D::get_gust_texture);
	ClassDB::bind_method(D_METHOD("get_map_rect"), &WeatherMap3D::get_map_rect);
	ClassDB::bind_method(D_METHOD("set_cloud_base_height", "height"), &WeatherMap3D::set_cloud_base_height);
	ClassDB::bind_method(D_METHOD("get_cloud_base_height"), &WeatherMap3D::get_cloud_base_height);
	ClassDB::bind_method(D_METHOD("set_cloud_regime_from_weather", "enabled"), &WeatherMap3D::set_cloud_regime_from_weather);
	ClassDB::bind_method(D_METHOD("is_cloud_regime_from_weather"), &WeatherMap3D::is_cloud_regime_from_weather);
	ClassDB::bind_method(D_METHOD("get_cloud_base_now"), &WeatherMap3D::get_cloud_base_now);
	ClassDB::bind_method(D_METHOD("get_cloud_base_at", "position"), &WeatherMap3D::get_cloud_base_at);
	ClassDB::bind_method(D_METHOD("get_convective_heating"), &WeatherMap3D::get_convective_heating);
	ClassDB::bind_method(D_METHOD("set_cloud_thickness", "thickness"), &WeatherMap3D::set_cloud_thickness);
	ClassDB::bind_method(D_METHOD("get_cloud_thickness"), &WeatherMap3D::get_cloud_thickness);
	ClassDB::bind_method(D_METHOD("set_cloud_density", "density"), &WeatherMap3D::set_cloud_density);
	ClassDB::bind_method(D_METHOD("get_cloud_density"), &WeatherMap3D::get_cloud_density);
	ClassDB::bind_method(D_METHOD("set_cloud_shape_scale", "scale"), &WeatherMap3D::set_cloud_shape_scale);
	ClassDB::bind_method(D_METHOD("get_cloud_shape_scale"), &WeatherMap3D::get_cloud_shape_scale);
	ClassDB::bind_method(D_METHOD("set_cloud_evolution", "enabled"), &WeatherMap3D::set_cloud_evolution);
	ClassDB::bind_method(D_METHOD("get_cloud_evolution"), &WeatherMap3D::get_cloud_evolution);
	ClassDB::bind_method(D_METHOD("set_cloud_lifetime", "seconds"), &WeatherMap3D::set_cloud_lifetime);
	ClassDB::bind_method(D_METHOD("get_cloud_lifetime"), &WeatherMap3D::get_cloud_lifetime);
	ClassDB::bind_method(D_METHOD("set_cloud_shear", "scale"), &WeatherMap3D::set_cloud_shear);
	ClassDB::bind_method(D_METHOD("get_cloud_shear"), &WeatherMap3D::get_cloud_shear);
	ClassDB::bind_method(D_METHOD("set_cloud_size_mix", "mix"), &WeatherMap3D::set_cloud_size_mix);
	ClassDB::bind_method(D_METHOD("get_cloud_size_mix"), &WeatherMap3D::get_cloud_size_mix);
	ClassDB::bind_method(D_METHOD("set_cloud_wind_stretch", "scale"), &WeatherMap3D::set_cloud_wind_stretch);
	ClassDB::bind_method(D_METHOD("get_cloud_wind_stretch"), &WeatherMap3D::get_cloud_wind_stretch);
	ClassDB::bind_method(D_METHOD("set_high_cloud_cover", "cover"), &WeatherMap3D::set_high_cloud_cover);
	ClassDB::bind_method(D_METHOD("get_high_cloud_cover"), &WeatherMap3D::get_high_cloud_cover);
	ClassDB::bind_method(D_METHOD("set_high_cloud_height", "height"), &WeatherMap3D::set_high_cloud_height);
	ClassDB::bind_method(D_METHOD("get_high_cloud_height"), &WeatherMap3D::get_high_cloud_height);
	ClassDB::bind_method(D_METHOD("set_high_cloud_optical_depth", "tau"), &WeatherMap3D::set_high_cloud_optical_depth);
	ClassDB::bind_method(D_METHOD("get_high_cloud_optical_depth"), &WeatherMap3D::get_high_cloud_optical_depth);
	ClassDB::bind_method(D_METHOD("set_mid_cloud_cover", "cover"), &WeatherMap3D::set_mid_cloud_cover);
	ClassDB::bind_method(D_METHOD("get_mid_cloud_cover"), &WeatherMap3D::get_mid_cloud_cover);
	ClassDB::bind_method(D_METHOD("set_mid_cloud_height", "height"), &WeatherMap3D::set_mid_cloud_height);
	ClassDB::bind_method(D_METHOD("get_mid_cloud_height"), &WeatherMap3D::get_mid_cloud_height);
	ClassDB::bind_method(D_METHOD("set_mid_cloud_thickness", "thickness"), &WeatherMap3D::set_mid_cloud_thickness);
	ClassDB::bind_method(D_METHOD("get_mid_cloud_thickness"), &WeatherMap3D::get_mid_cloud_thickness);
	ClassDB::bind_method(D_METHOD("set_mid_cloud_optical_depth", "tau"), &WeatherMap3D::set_mid_cloud_optical_depth);
	ClassDB::bind_method(D_METHOD("get_mid_cloud_optical_depth"), &WeatherMap3D::get_mid_cloud_optical_depth);
	ClassDB::bind_method(D_METHOD("set_cloud_churn", "speed"), &WeatherMap3D::set_cloud_churn);
	ClassDB::bind_method(D_METHOD("get_cloud_churn"), &WeatherMap3D::get_cloud_churn);
	ClassDB::bind_method(D_METHOD("set_cloud_time", "seconds"), &WeatherMap3D::set_cloud_time);
	ClassDB::bind_method(D_METHOD("get_cloud_time"), &WeatherMap3D::get_cloud_time);
	ClassDB::bind_method(D_METHOD("set_sun_light", "path"), &WeatherMap3D::set_sun_light);
	ClassDB::bind_method(D_METHOD("get_sun_light"), &WeatherMap3D::get_sun_light);
	ClassDB::bind_method(D_METHOD("set_cloud_shadow_extent", "extent"), &WeatherMap3D::set_cloud_shadow_extent);
	ClassDB::bind_method(D_METHOD("get_cloud_shadow_extent"), &WeatherMap3D::get_cloud_shadow_extent);
	ClassDB::bind_method(D_METHOD("set_cloud_shadow_resolution", "resolution"), &WeatherMap3D::set_cloud_shadow_resolution);
	ClassDB::bind_method(D_METHOD("get_cloud_shadow_resolution"), &WeatherMap3D::get_cloud_shadow_resolution);
	ClassDB::bind_method(D_METHOD("set_cloud_shadow_interval", "seconds"), &WeatherMap3D::set_cloud_shadow_interval);
	ClassDB::bind_method(D_METHOD("set_cloud_sky_occlusion", "enabled"), &WeatherMap3D::set_cloud_sky_occlusion);
	ClassDB::bind_method(D_METHOD("get_cloud_sky_occlusion"), &WeatherMap3D::get_cloud_sky_occlusion);
	ClassDB::bind_method(D_METHOD("get_cloud_shadow_interval"), &WeatherMap3D::get_cloud_shadow_interval);
	ClassDB::bind_method(D_METHOD("get_cloud_density_at", "position"), &WeatherMap3D::get_cloud_density_at);
	ClassDB::bind_method(D_METHOD("get_sun_visibility_at", "position"), &WeatherMap3D::get_sun_visibility_at);
	ClassDB::bind_method(D_METHOD("update_cloud_shadow"), &WeatherMap3D::update_cloud_shadow);
	ClassDB::bind_method(D_METHOD("get_cloud_shadow_texture"), &WeatherMap3D::get_cloud_shadow_texture);

	ClassDB::bind_method(D_METHOD("set_sky_clock", "path"), &WeatherMap3D::set_sky_clock);
	ClassDB::bind_method(D_METHOD("get_sky_clock"), &WeatherMap3D::get_sky_clock);
	ClassDB::bind_method(D_METHOD("set_season_day", "day"), &WeatherMap3D::set_season_day);
	ClassDB::bind_method(D_METHOD("get_season_day"), &WeatherMap3D::get_season_day);
	ClassDB::bind_method(D_METHOD("set_climate", "climate"), &WeatherMap3D::set_climate);
	ClassDB::bind_method(D_METHOD("get_climate"), &WeatherMap3D::get_climate);
	ClassDB::bind_method(D_METHOD("set_season_anomaly", "kelvin"), &WeatherMap3D::set_season_anomaly);
	ClassDB::bind_method(D_METHOD("get_season_anomaly"), &WeatherMap3D::get_season_anomaly);
	ClassDB::bind_method(D_METHOD("get_day_of_year"), &WeatherMap3D::get_day_of_year);
	ClassDB::bind_method(D_METHOD("get_season"), &WeatherMap3D::get_season);
	ClassDB::bind_method(D_METHOD("get_season_at_height", "height"), &WeatherMap3D::get_season_at_height);
	ClassDB::bind_method(D_METHOD("get_season_on_day", "day"), &WeatherMap3D::get_season_on_day);

	ADD_GROUP("Map", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "extent", PROPERTY_HINT_RANGE, "16,100000,1,or_greater,suffix:m"), "set_extent", "get_extent");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "resolution", PROPERTY_HINT_RANGE, "8,1024,1"), "set_resolution", "get_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "follow_target", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D"), "set_follow_target", "get_follow_target");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "update_rate", PROPERTY_HINT_RANGE, "0.1,120,0.1,suffix:Hz"), "set_update_rate", "get_update_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_scale", PROPERTY_HINT_RANGE, "0,3600,0.1,or_greater"), "set_time_scale", "get_time_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transition_time", PROPERTY_HINT_RANGE, "0,86400,1,or_greater,suffix:s"), "set_transition_time", "get_transition_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ground_height", PROPERTY_HINT_NONE, "suffix:m"), "set_ground_height", "get_ground_height");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "publish_shader_globals"), "set_publish_shader_globals", "get_publish_shader_globals");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "drive_environment_fog"), "set_drive_environment_fog", "get_drive_environment_fog");
	ADD_GROUP("Season", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "sky_clock", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "SkyClock"), "set_sky_clock", "get_sky_clock");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "season_day", PROPERTY_HINT_RANGE, "1,365,1"), "set_season_day", "get_season_day");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "climate", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_climate", "get_climate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "season_anomaly", PROPERTY_HINT_RANGE, "-20,20,0.01,suffix:K"), "set_season_anomaly", "get_season_anomaly");

	ADD_GROUP("Wind", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wind_speed", PROPERTY_HINT_RANGE, "0,60,0.1,or_greater,suffix:m/s"), "set_wind_speed", "get_wind_speed");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "wind_direction"), "set_wind_direction", "get_wind_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "roughness_length", PROPERTY_HINT_RANGE, "0.00001,3,0.00001,exp,suffix:m"), "set_roughness_length", "get_roughness_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gust_intensity", PROPERTY_HINT_RANGE, "0,3,0.01"), "set_gust_intensity", "get_gust_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gust_patch_size", PROPERTY_HINT_RANGE, "0.5,50,0.1,or_greater,suffix:m"), "set_gust_patch_size", "get_gust_patch_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gust_patch_strength", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_gust_patch_strength", "get_gust_patch_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "eddy_size", PROPERTY_HINT_RANGE, "0.25,50,0.05,or_greater,suffix:m"), "set_eddy_size", "get_eddy_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "eddy_strength", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_eddy_strength", "get_eddy_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "boundary_layer_height", PROPERTY_HINT_RANGE, "50,3000,1,suffix:m"), "set_boundary_layer_height", "get_boundary_layer_height");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "boundary_layer_diurnal"), "set_boundary_layer_diurnal", "is_boundary_layer_diurnal");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "snow_roughness_enabled"), "set_snow_roughness_enabled", "is_snow_roughness_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wind_shear_aloft", PROPERTY_HINT_RANGE, "-10,20,0.1,suffix:m/s/km"), "set_wind_shear_aloft", "get_wind_shear_aloft");
	ADD_GROUP("Terrain Wind", "terrain_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "terrain_wind_enabled"), "set_terrain_wind_enabled", "is_terrain_wind_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "terrain_source"), "set_terrain_source", "get_terrain_source");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "terrain_collision_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_terrain_collision_mask", "get_terrain_collision_mask");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "terrain_wind_extent", PROPERTY_HINT_RANGE, "64,16384,1,or_greater,suffix:m"), "set_terrain_wind_extent", "get_terrain_wind_extent");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "terrain_wind_resolution", PROPERTY_HINT_RANGE, "16,1024,1"), "set_terrain_wind_resolution", "get_terrain_wind_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "terrain_curvature_length", PROPERTY_HINT_RANGE, "1,2000,0.1,or_greater,suffix:m"), "set_terrain_curvature_length", "get_terrain_curvature_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "terrain_slope_weight", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_terrain_slope_weight", "get_terrain_slope_weight");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "terrain_curvature_weight", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_terrain_curvature_weight", "get_terrain_curvature_weight");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "terrain_lee_reach", PROPERTY_HINT_RANGE, "0,1000,1,or_greater,suffix:m"), "set_terrain_lee_reach", "get_terrain_lee_reach");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "terrain_lee_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_terrain_lee_strength", "get_terrain_lee_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "terrain_floor", PROPERTY_HINT_RANGE, "-100000,100000,0.1,or_less,or_greater,suffix:m"), "set_terrain_floor", "get_terrain_floor");
	ADD_GROUP("Shelter", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shelter_enabled"), "set_shelter_enabled", "get_shelter_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shelter_extent", PROPERTY_HINT_RANGE, "16,4096,1,or_greater,suffix:m"), "set_shelter_extent", "get_shelter_extent");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shelter_resolution", PROPERTY_HINT_RANGE, "16,2048,1"), "set_shelter_resolution", "get_shelter_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "canopy_map", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_canopy_map", "get_canopy_map");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "canopy_map_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_canopy_map_rect", "get_canopy_map_rect");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "canopy_map_max_height", PROPERTY_HINT_RANGE, "0,120,0.1,or_greater,suffix:m"), "set_canopy_map_max_height", "get_canopy_map_max_height");
	ADD_GROUP("Clouds and Rain", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_cover", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_cloud_cover", "get_cloud_cover");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_type", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_cloud_type", "get_cloud_type");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_variation", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_cloud_variation", "get_cloud_variation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_scale", PROPERTY_HINT_RANGE, "10,100000,1,or_greater,suffix:m"), "set_cloud_scale", "get_cloud_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain_rate", PROPERTY_HINT_RANGE, "0,200,0.1,or_greater,suffix:mm/h"), "set_rain_rate", "get_rain_rate");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "painted_map", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_painted_map", "get_painted_map");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "painted_map_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_painted_map_rect", "get_painted_map_rect");
	ADD_GROUP("Cloud Layer", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_base_height", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:m"), "set_cloud_base_height", "get_cloud_base_height");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cloud_regime_from_weather"), "set_cloud_regime_from_weather", "is_cloud_regime_from_weather");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_thickness", PROPERTY_HINT_RANGE, "10,10000,1,or_greater,suffix:m"), "set_cloud_thickness", "get_cloud_thickness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_density", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_cloud_density", "get_cloud_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_shape_scale", PROPERTY_HINT_RANGE, "100,50000,1,or_greater,suffix:m"), "set_cloud_shape_scale", "get_cloud_shape_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cloud_evolution"), "set_cloud_evolution", "get_cloud_evolution");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_lifetime", PROPERTY_HINT_RANGE, "0,7200,1,or_greater,suffix:s"), "set_cloud_lifetime", "get_cloud_lifetime");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_churn", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m/s"), "set_cloud_churn", "get_cloud_churn");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_shear", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_cloud_shear", "get_cloud_shear");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_size_mix", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_cloud_size_mix", "get_cloud_size_mix");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_wind_stretch", PROPERTY_HINT_RANGE, "0,3,0.01"), "set_cloud_wind_stretch", "get_cloud_wind_stretch");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "town_ground_reflectance", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_town_ground_reflectance", "get_town_ground_reflectance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "town_direct_share", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_town_direct_share", "get_town_direct_share");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "high_cloud_cover", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_high_cloud_cover", "get_high_cloud_cover");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "high_cloud_height", PROPERTY_HINT_RANGE, "1000,15000,10,suffix:m"), "set_high_cloud_height", "get_high_cloud_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "high_cloud_optical_depth", PROPERTY_HINT_RANGE, "0,5,0.01"), "set_high_cloud_optical_depth", "get_high_cloud_optical_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mid_cloud_cover", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_mid_cloud_cover", "get_mid_cloud_cover");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mid_cloud_height", PROPERTY_HINT_RANGE, "1000,10000,10,suffix:m"), "set_mid_cloud_height", "get_mid_cloud_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mid_cloud_thickness", PROPERTY_HINT_RANGE, "50,3000,10,suffix:m"), "set_mid_cloud_thickness", "get_mid_cloud_thickness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mid_cloud_optical_depth", PROPERTY_HINT_RANGE, "0,30,0.1"), "set_mid_cloud_optical_depth", "get_mid_cloud_optical_depth");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wave_clouds"), "set_wave_clouds", "is_wave_clouds");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "lake_effect_snow"), "set_lake_effect_snow", "is_lake_effect_snow");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "water_temperature", PROPERTY_HINT_RANGE, "-100,35,0.1,suffix:C"), "set_water_temperature", "get_water_temperature_setting");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "sun_light", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DirectionalLight3D"), "set_sun_light", "get_sun_light");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_shadow_extent", PROPERTY_HINT_RANGE, "16,100000,1,or_greater,suffix:m"), "set_cloud_shadow_extent", "get_cloud_shadow_extent");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "cloud_shadow_resolution", PROPERTY_HINT_RANGE, "16,2048,1"), "set_cloud_shadow_resolution", "get_cloud_shadow_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_shadow_interval", PROPERTY_HINT_RANGE, "0,60,0.01,suffix:s"), "set_cloud_shadow_interval", "get_cloud_shadow_interval");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cloud_sky_occlusion"), "set_cloud_sky_occlusion", "get_cloud_sky_occlusion");
	ADD_GROUP("Air and Surfaces", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "temperature", PROPERTY_HINT_RANGE, "-60,60,0.1,suffix:C"), "set_temperature", "get_temperature");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "humidity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_humidity", "get_humidity");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "air_follows_climate"), "set_air_follows_climate", "get_air_follows_climate");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "air_daily_cycle"), "set_air_daily_cycle", "get_air_daily_cycle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "daily_temperature_range", PROPERTY_HINT_RANGE, "0,40,0.1,suffix:K"), "set_daily_temperature_range", "get_daily_temperature_range");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sun_drying"), "set_sun_drying", "get_sun_drying");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "fire_clouds"), "set_fire_clouds", "is_fire_clouds");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "smoke_haze"), "set_smoke_haze", "is_smoke_haze");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "dust_storms"), "set_dust_storms", "is_dust_storms");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_source_share", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_dust_source_share", "get_dust_source_share");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_clay", PROPERTY_HINT_RANGE, "0,40,0.1,suffix:%"), "set_dust_clay", "get_dust_clay");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_layer_depth", PROPERTY_HINT_RANGE, "50,5000,10,suffix:m"), "set_dust_layer_depth", "get_dust_layer_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_emission_scale", PROPERTY_HINT_RANGE, "0,10,0.01"), "set_dust_emission_scale", "get_dust_emission_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "smoke_lifetime", PROPERTY_HINT_RANGE, "60,1000000,60,or_greater,suffix:s"), "set_smoke_lifetime", "get_smoke_lifetime");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "smoke_washout"), "set_smoke_washout", "is_smoke_washout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "dew_and_frost"), "set_dew_and_frost", "get_dew_and_frost");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "aerosol_haze"), "set_aerosol_haze", "get_aerosol_haze");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "traced_haze"), "set_traced_haze", "get_traced_haze");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "far_layers"), "set_far_layers", "get_far_layers");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "rain_curtains"), "set_rain_curtains", "is_rain_curtains");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "distant_shafts"), "set_distant_shafts", "is_distant_shafts");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cloud_cover_map"), "set_cloud_cover_map", "is_cloud_cover_map");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sky_view_table"), "set_sky_view_table", "is_sky_view_table");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cloud_cell_mask"), "set_cloud_cell_mask", "is_cloud_cell_mask");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cloud_cell_table"), "set_cloud_cell_table", "is_cloud_cell_table");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cloud_sky_vis"), "set_cloud_sky_vis", "is_cloud_sky_vis");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "haze_visibility", PROPERTY_HINT_RANGE, "0.05,200,0.05,or_greater,suffix:km"), "set_haze_visibility", "get_haze_visibility");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "haze_height", PROPERTY_HINT_RANGE, "10,5000,10,suffix:m"), "set_haze_height", "get_haze_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "surface_storage", PROPERTY_HINT_RANGE, "0.01,10,0.01,suffix:mm"), "set_surface_storage", "get_surface_storage");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "puddle_max_depth", PROPERTY_HINT_RANGE, "0,200,0.1,suffix:mm"), "set_puddle_max_depth", "get_puddle_max_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "puddle_drain_rate", PROPERTY_HINT_RANGE, "0,100,0.1,suffix:mm/h"), "set_puddle_drain_rate", "get_puddle_drain_rate");

	ADD_GROUP("Contact Wetness", "contact_wetness_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "contact_wetness_enabled"), "set_contact_wetness_enabled", "is_contact_wetness_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "contact_wetness_resolution", PROPERTY_HINT_RANGE, "16,4096,1"), "set_contact_wetness_resolution", "get_contact_wetness_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "contact_wetness_size", PROPERTY_HINT_RANGE, "1,1024,1,or_greater,suffix:m"), "set_contact_wetness_size", "get_contact_wetness_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "contact_wetness_dry_time", PROPERTY_HINT_RANGE, "0,7200,1,or_greater,suffix:s"), "set_contact_wetness_dry_time", "get_contact_wetness_dry_time");

	BIND_CONSTANT(GUSTS_PER_AXIS);
	BIND_CONSTANT(GUST_COUNT);

	_bind_rain_methods();
	_bind_spray_methods();
	_bind_tracks_methods();
}

WeatherMap3D::WeatherMap3D() {
	eddy_share = get_eddy_share();
	_build_gusts(false);
	_allocate();
}

WeatherMap3D::~WeatherMap3D() {
	if (active == this) {
		active = nullptr;
	}
	WorldContracts::unregister_weather(this);
	if (shadow_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(shadow_task);
	}
	memdelete_notnull(shadow_bake);
	if (sky_shadow_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(sky_shadow_task);
	}
	memdelete_notnull(sky_shadow_bake);
	if (cover_map_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(cover_map_task);
	}
	memdelete_notnull(cover_map_bake);
	if (light_grid_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(light_grid_task);
	}
	memdelete_notnull(light_grid_bake);
}
