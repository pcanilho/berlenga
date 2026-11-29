/**************************************************************************/
/*  snow_icicles_3d.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "snow_icicles_3d.h"
#include "snow_cover_3d.h"
#include "snow_surface_3d.h"

#include "core/templates/hashfuncs.h"
#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "modules/world/world_contracts.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/mesh.h"
#include "scene/resources/shader.h"

namespace {
// Ice and air near 0 C.
constexpr float ICE_DENSITY = 917.0f; // kg/m3
constexpr float LATENT_FUSION = 334000.0f; // J/kg
constexpr float AIR_CONDUCTIVITY = 0.024f; // W/(m K)
constexpr float AIR_VISCOSITY = 1.33e-5f; // m2/s, kinematic
constexpr float AIR_DIFFUSIVITY = 1.87e-5f; // m2/s, thermal
constexpr float PRANDTL = 0.71f;
constexpr float ATTACH_EMBED = 0.005f; // m the attached column runs on into the surface above, so no seam shows
constexpr float LATENT_VAPOUR = 2.5e6f; // J/kg
constexpr float AIR_HEAT = 1005.0f; // J/(kg K)
constexpr float AIR_PRESSURE = 101325.0f; // Pa
// Long-wave loss from ice at 0 C to air-temperature surroundings, linearised: 4 sigma T^3 (emissivity 1, as
// Makkonen 1988 takes it). Under a clear night sky it is more; not modelled.
constexpr float RADIATIVE_COEFFICIENT = 4.0f * 5.670e-8f * 273.15f * 273.15f * 273.15f; // W/(m2 K)
// The pendant drop at the tip: about 5 mm across (Makkonen 1988; Maeno et al. 1994, 2.44 mm radius).
constexpr float TIP_RADIUS = 0.0025f;
// The tip grows as spongy ice holding 26% liquid (Makkonen 1988).
constexpr float SPONGY_LIQUID = 0.26f;
// The share of the wall the running film keeps at 0 C and freezing: the rest of the ice is below 0 C and
// grows nothing. Our pick, 0.25, puts length growth at about 16 times diameter growth in still air at -10 C,
// the middle of the 8 to 32 Maeno et al. (1994) measured (0.5 gave the low end, and a week's icicles came out
// 1:4 cones where dripping icicles are slender, 1:10 and more); heat balance over the whole wall gives 4.
constexpr float WALL_WETTED = 0.25f;
// Ripples along icicles: about a centimetre apart whatever the icicle (Ueno 2003; Chen and Morris 2013).
constexpr float RIPPLE_WAVELENGTH = 0.01f;
// Ripples start flat and grow as the icicle does (Chen and Morris 2013 watched their amplitude grow over
// hours of growth): here none below 10 cm, full at half a metre, and smooth over the last 4 cm to the tip,
// the newest ice. Under path tracing even a slope of 0.01 swings what the ice refracts between the eave and
// the sky, so short icicles with ripples show bands.
constexpr float RIPPLE_SLOPE = 0.06f;
constexpr float RIPPLE_START_LENGTH = 0.1f;
constexpr float RIPPLE_FULL_LENGTH = 0.5f;
constexpr float RIPPLE_TIP_FADE = 0.04f;
constexpr int RIPPLE_COLUMNS = 64; // wide, so mipmaps (halving both ways) only blend near strengths
// The ripples in the mesh on grown icicles: a few millimetres at most in salty lab water, under the 0.1 mm the
// camera resolved in pure water (Chen and Morris 2013); roof melt makes ripply icicles like tap water's. In
// photographs they read as faint, slightly irregular banding in what the ice refracts, not grooves: 0.25 mm
// (slope 0.16) read as a threaded screw and sawtoothed the silhouette. Our pick, 0.03 mm full grown (slope 0.02,
// already a visible swing in refraction), each wave 0.5 to 1.5 times that and its spacing wandering by up to 15%,
// fading over the lower 40% toward the tip. The normal map stays smooth there. Near the outline, where the view
// grazes the ice, even slope 0.02 scalloped the edge of what it refracts into teeth, so the normals carry a
// third of the ripple's slope: faint bands across the face, smooth refraction edges.
// Raised to 0.12 mm (26 Nov 2026): eave icicles from roof melt are tap water's kind, and Chen and Morris (2010) saw
// ripples on 48 of 53 tap-water icicles against 2 of 23 distilled; at 0.03 mm hut icicles read as smooth chrome. The
// screw look 0.25 mm gave came from evenly spaced, even waves: the spacing now wanders by up to 30%.
constexpr float RIPPLE_AMPLITUDE = 0.00012f;
constexpr float RIPPLE_NORMAL_SHARE = 0.5f;
constexpr float RIPPLE_JITTER = 0.3f;
constexpr float RIPPLE_FADE_SHARE = 0.4f;
// The hazy core: pockets of impure water caught in layers as the icicle thickens (Ladan and Morris 2022) cloud
// the ice inside the newest clear layer; the tip, the newest ice, stays clear. The cloudy part is a thin central
// column of bubbles (a quarter of the radius): the clear ice around it is a cylindrical lens that widens it about
// 1.3 times to the eye, and at 0.4 the path tracer showed broad white blobs where photographs show a thin streak.
constexpr float CORE_RADIUS = 0.25f;
constexpr float CORE_REACH = 0.8f;
// The core stays a thin column however thick the icicle grows (the cloudy ice is the water caught along the axis,
// not a share of the wall): at most 3 mm across. Scaled with the 3/4 power profile, a thick icicle's core
// widened into a white wedge at the root.
constexpr float CORE_MAX_RADIUS = 0.0015f;
// The ideal icicle (Short, Baygents and Goldstein 2006): away from the tip its radius goes as the distance from
// the tip to the power 3/4, r = 4/3 a^(1/4) z^(3/4) (Chen and Morris 2013 found most lab icicles scatter round
// that exponent). Drawn so it holds the growth model's ice: a 3/4 power profile holds 0.4 R^2 L against a
// cone's R^2 L / 3, so its root is 0.913 of the cone's.
constexpr float PROFILE_POWER = 0.75f;
constexpr float PROFILE_ROOT = 0.913f;
constexpr float PROFILE_SCATTER = 0.08f; // each icicle's taper power within 3/4 +- this
// Tap-water icicles "have a bulge near their upper end and narrower tips" and fit the ideal profile far worse than
// distilled ones (reduced chi-square 50 against 14; Chen and Morris 2010): each icicle swells by BULGE_MIN to
// BULGE_MAX of its radius about BULGE_AT of the way down (over BULGE_WIDTH of its length), and its radius wanders by
// LUMP_SHARE over LUMP_WAVELENGTH (spells of more and less flow), and round it by FLUTE_SHARE (the film runs down
// some sides more than others: icicles grow flattened and fluted, not round). Our picks.
constexpr float BULGE_MIN = 0.08f;
constexpr float BULGE_MAX = 0.35f;
constexpr float BULGE_AT = 0.15f;
constexpr float BULGE_WIDTH = 0.12f;
constexpr float LUMP_SHARE = 0.08f;
constexpr float LUMP_WAVELENGTH = 0.05f;
constexpr float FLUTE_SHARE = 0.1f;
// Drip points along an eave (see _place): mean spacing, the width each one wets (standard deviation along the
// edge) and the thin film that reaches the sites between them, as a share of a drip point's mean flow.
constexpr float DRIP_SPACING = 0.4f;
constexpr float DRIP_WIDTH = 0.03f;
constexpr float DRIP_FILM = 0.005f;
constexpr float DRIP_DRY = 0.6f; // the share of sites between drip points the film misses
constexpr float DRIP_HOURS = 8.0f; // hours of melt between a drip point's spell knots
// The axis is kept every 2 cm down from the root, as the tip lays it down.
constexpr float AXIS_STEP = 0.02f;
// The wind leans the pendant drop, and the tip grows under it (Maeno, Makkonen and Takahashi 1994, bent icicles):
// drag on the 2.44 mm drop over its weight, tan(lean) = 3 rho_air Cd U^2 / (8 rho_w r g) = 0.0102 U^2 (Cd 0.5).
// They measured leans well past that (the film runs down the lee side too): twice it here, at most 45 degrees.
constexpr float WIND_LEAN = 2.0f * 0.0102f;
constexpr float MAX_LEAN = 1.0f;
// The film often runs down one side, and an icicle grows bent toward it (Maeno et al. 1994; Chen and Morris
// 2013 saw lab icicles bend and twist): up to a slope of 0.08 per site, our pick.
constexpr float OWN_LEAN = 0.08f;
// Breaking (round 10). A blow bends the icicle as a cantilever from its root: at a depth z above the hit (lever
// z_hit - z) the stress is sigma = M c / I = 4 F (z_hit - z) / (pi r^3), and it snaps where that first passes ice's
// flexural strength, about 1.7 MPa for freshwater ice (Timco and O'Brien 1994's mean of their freshwater tests); so a
// blow low down snaps the thin lower part, one high up takes the icicle off at its root. The blow's force is its
// impulse over a brittle contact of CONTACT_TIME (our pick); a body slower than MIN_HIT_SPEED only leans on it.
constexpr float ICE_FLEXURAL_STRENGTH = 1.7e6f; // Pa
constexpr float CONTACT_TIME = 0.01f; // s
constexpr float MIN_HIT_SPEED = 0.3f; // m/s
// In a thaw the root goes first: the eave above warms and the melt from the roof runs over the root before the
// rest, so it thins ROOT_MELT_SHARE times as fast as the wall (our pick), and ice's hold on a wet surface falls
// toward nothing at 0 C (Jellinek 1959; Andrews and Lockington 1983): the icicle falls once its weight over the
// root's section passes WET_ADHESION (our pick), long heavy ones first. Freezing again mends the root first.
constexpr float ROOT_MELT_SHARE = 2.0f;
constexpr float WET_ADHESION = 2.0e4f; // Pa
// What breaks off falls as short pieces bonded end to end (an icicle breaks across into short lengths where it
// lands), PIECE_MIN to PIECE_MAX long; anything shorter than DEBRIS_MIN just vanishes. It shatters where it lands
// faster than LANDING_BREAK_SPEED; the pieces last DEBRIS_LIFETIME s (shrinking away over the last 2).
constexpr float PIECE_MIN = 0.04f;
constexpr float PIECE_MAX = 0.12f;
constexpr int MAX_PIECES = 12;
constexpr float DEBRIS_MIN = 0.03f;
constexpr float LANDING_BREAK_SPEED = 1.5f;
constexpr float DEBRIS_LIFETIME = 30.0f;
constexpr float TUMBLE_MIN = 2.0f;
constexpr float TUMBLE_MAX = 5.0f;
constexpr uint32_t DEBRIS_LAYER = 1u << 19; // layer 20, with the roof slab chunks: the hit query ignores both
// Where a piece lands in snow it leaves a pit. Low-speed impact craters in loose granular beds (Uehara et al. 2003,
// PRL 90 194301) go d = 0.14 / mu (rho_ball / rho_bed)^(1/2) D^(2/3) H^(1/3), D the ball's diameter, H the total drop
// (here v^2 / 2g at contact) and mu the bed's tan of repose: 1 for fresh snow (45 degrees, cohesive, our pick). A piece
// marks the snow when it lands faster than PRINT_MIN_SPEED; the pit is a little wider than the piece (PRINT_WIDEN).
constexpr float CRATER_K = 0.14f;
constexpr float CRATER_MU = 1.0f;
constexpr float PRINT_MIN_SPEED = 1.0f; // m/s
constexpr float PRINT_WIDEN = 1.3f;
constexpr float GRAVITY_ACCEL = 9.81f;

// The icicle's own irregularity (see BULGE_MIN): its radius's factor p_z below the root, and round it at angle p_a.
float own_value(const Vector3 &p_root, int p_i) {
	const uint32_t own = hash_murmur3_one_float(p_root.x, hash_murmur3_one_float(p_root.z));
	return float(hash_murmur3_one_32(uint32_t(p_i), own) & 0xffff) / 65535.0f;
}

float own_shape(const Vector3 &p_root, float p_z, float p_length) {
	const float zl = p_z / MAX(p_length, 1e-4f);
	const float b = (zl - BULGE_AT) / BULGE_WIDTH;
	float shape = 1.0f + Math::lerp(BULGE_MIN, BULGE_MAX, own_value(p_root, 1)) * Math::exp(-b * b);
	const float lx = p_z / LUMP_WAVELENGTH + 7.0f * own_value(p_root, 2);
	const int l0 = int(Math::floor(lx));
	const float lt = lx - l0;
	shape += LUMP_SHARE * (2.0f * Math::lerp(own_value(p_root, 16 + l0), own_value(p_root, 17 + l0), lt * lt * (3.0f - 2.0f * lt)) - 1.0f);
	return shape;
}

float own_flute(const Vector3 &p_root, float p_a) {
	const float flute_a = float(Math::TAU) * own_value(p_root, 3), flute_b = float(Math::TAU) * own_value(p_root, 4);
	return 1.0f + FLUTE_SHARE * (0.7f * Math::cos(2.0f * p_a + flute_a) + 0.3f * Math::cos(3.0f * p_a + flute_b));
}

float buoyancy_rayleigh(float p_delta, float p_size) {
	// g beta dT L^3 / (nu alpha), beta = 1 / 273 K.
	return 9.81f / 273.15f * MAX(p_delta, 0.0f) * p_size * p_size * p_size / (AIR_VISCOSITY * AIR_DIFFUSIVITY);
}

// The tip: a sphere the drop's size. Forced, Ranz and Marshall (1952); free, Churchill (1983) for a sphere; the
// larger (as Makkonen 1988 takes the larger of the two).
float tip_coefficient(float p_delta, float p_wind) {
	const float d = 2.0f * TIP_RADIUS;
	const float re = MAX(p_wind, 0.0f) * d / AIR_VISCOSITY;
	const float forced = 2.0f + 0.6f * Math::sqrt(re) * Math::pow(PRANDTL, 1.0f / 3.0f);
	const float ra = buoyancy_rayleigh(p_delta, d);
	const float free = 2.0f + 0.589f * Math::pow(ra, 0.25f) / Math::pow(1.0f + Math::pow(0.469f / PRANDTL, 9.0f / 16.0f), 4.0f / 9.0f);
	return MAX(forced, free) * AIR_CONDUCTIVITY / d;
}

// The wall: a cylinder across the wind, Churchill and Bernstein (1977); free, a vertical surface as tall as the
// icicle, Churchill and Chu (1975); the larger.
float wall_coefficient(float p_delta, float p_wind, float p_radius, float p_length) {
	const float d = 2.0f * MAX(p_radius, TIP_RADIUS);
	const float re = MAX(p_wind, 0.0f) * d / AIR_VISCOSITY;
	const float forced = 0.3f + 0.62f * Math::sqrt(re) * Math::pow(PRANDTL, 1.0f / 3.0f) / Math::pow(1.0f + Math::pow(0.4f / PRANDTL, 2.0f / 3.0f), 0.25f) * Math::pow(1.0f + Math::pow(re / 282000.0f, 5.0f / 8.0f), 4.0f / 5.0f);
	const float l = MAX(p_length, d);
	const float ra = buoyancy_rayleigh(p_delta, l);
	const float nl = 0.825f + 0.387f * Math::pow(ra, 1.0f / 6.0f) / Math::pow(1.0f + Math::pow(0.492f / PRANDTL, 9.0f / 16.0f), 8.0f / 27.0f);
	return MAX(forced * AIR_CONDUCTIVITY / d, nl * nl * AIR_CONDUCTIVITY / l);
}

// The heat the surface at 0 C loses per unit of its convective coefficient h, as a temperature: the air's
// coldness plus evaporation from the wet ice into air at a relative humidity (Makkonen 1988, by the Lewis
// relation: 0.622 Le (e(0) - RH e(Ta)) / (cp p)); radiation is added with its own coefficient.
float vapour_pressure(float p_celsius) {
	// Over ice, Magnus form (Alduchov and Eskridge 1996), Pa.
	return 611.2f * Math::exp(22.46f * p_celsius / (272.62f + p_celsius));
}

float evaporative_kelvin(float p_celsius, float p_humidity) {
	const float de = 611.2f - CLAMP(p_humidity, 0.0f, 1.0f) * vapour_pressure(p_celsius);
	return 0.622f * LATENT_VAPOUR * MAX(de, 0.0f) / (AIR_HEAT * AIR_PRESSURE);
}

// Heat flux from the wet ice surface (W/m2) at coefficient h.
float surface_flux(float p_h, float p_celsius, float p_humidity) {
	const float delta = -p_celsius;
	return p_h * (delta + evaporative_kelvin(p_celsius, p_humidity)) + RADIATIVE_COEFFICIENT * delta;
}

uint32_t hash_u32(uint32_t p_x) {
	p_x ^= p_x >> 16;
	p_x *= 0x7feb352du;
	p_x ^= p_x >> 15;
	p_x *= 0x846ca68bu;
	p_x ^= p_x >> 16;
	return p_x;
}
} // namespace

float SnowIcicles3D::tip_growth_rate(float p_celsius, float p_wind, float p_humidity) {
	// The heat the drop loses (convection, evaporation, radiation) over its lower half freezes a tube of spongy
	// ice as wide as the drop: dL/dt = 2 q / (rho_i Lf (1 - 0.26)).
	const float delta = -p_celsius;
	if (delta <= 0.0f) {
		return 0.0f;
	}
	return 2.0f * surface_flux(tip_coefficient(delta, p_wind), p_celsius, p_humidity) / (ICE_DENSITY * LATENT_FUSION * (1.0f - SPONGY_LIQUID)) * 3600.0f;
}

float SnowIcicles3D::wall_growth_rate(float p_celsius, float p_wind, float p_radius, float p_length, float p_humidity) {
	// The film over the wall freezes as fast as it loses heat, where it runs: dr/dt = 0.5 q / (rho_i Lf).
	const float delta = -p_celsius;
	if (delta <= 0.0f) {
		return 0.0f;
	}
	return WALL_WETTED * surface_flux(wall_coefficient(delta, p_wind, p_radius, p_length), p_celsius, p_humidity) / (ICE_DENSITY * LATENT_FUSION) * 3600.0f;
}

void SnowIcicles3D::_place() {
	// One site every spacing along the edge, jittered. Melt does not leave a roof as an even film: it drains
	// through the snowpack in flow fingers and runs down the roof in rivulets (Waldner, Schneebeli et al. 2004;
	// Marsh and Woo 1984), which reach the eave at drip points, and icicles hang where they do (Makkonen 1988
	// grows each icicle from its own water flux). So the drip points are scattered along the edge (on average
	// DRIP_SPACING apart, each with its own flow, lognormal), each wetting a few sites round it; a thin film
	// reaches the rest. A few sites grow long icicles in clusters (neighbours often fused), many only stubs, and
	// there are bare gaps between. Each icicle's taper scatters round the ideal 3/4 power too (Chen and Morris 2013).
	icicles.clear();
	sites_dirty = false;
	if (edge.size() < 2) {
		return;
	}
	uint32_t h = hash_u32(uint32_t(seed) * 2654435761u + 1u);
	auto rnd = [&]() {
		h = hash_u32(h + 0x9e3779b9u);
		return float(h & 0xffffffu) / float(0xffffff);
	};
	LocalVector<float> along; // each site's distance along the edge
	float total = 0.0f;
	for (int s = 0; s + 1 < edge.size(); s++) {
		const Vector3 a = edge[s];
		const Vector3 b = edge[s + 1];
		const float len = a.distance_to(b);
		const int count = MAX(int(Math::floor(len / spacing)), 1);
		for (int k = 0; k < count; k++) {
			const float t = CLAMP((k + 0.5f + 0.6f * (rnd() - 0.5f)) / count, 0.0f, 1.0f);
			Icicle ic;
			ic.position = a.lerp(b, t);
			const float a = float(Math::TAU) * rnd();
			ic.own_lean = Vector2(Math::cos(a), Math::sin(a)) * OWN_LEAN * rnd();
			ic.power = PROFILE_POWER + PROFILE_SCATTER * (2.0f * rnd() - 1.0f);
			icicles.push_back(ic);
			along.push_back(total + len * t);
		}
		total += len;
	}
	// The drip points: a Poisson scatter along the edge, each flow exp(N(0,1)) (lognormal), each with its own
	// wet and dry spells: rivulets wander as the snowpack above them changes, so a drip point runs for a day or
	// two of melt, dries, and another starts. Sites under one that ran all week grow long, others part way.
	drips.clear();
	melt_hours = 0.0f;
	for (float d = -DRIP_SPACING * Math::log(MAX(rnd(), 1e-6f)); d < total; d -= DRIP_SPACING * Math::log(MAX(rnd(), 1e-6f))) {
		const float g = Math::sqrt(-2.0f * Math::log(MAX(rnd(), 1e-6f))) * Math::cos(float(Math::TAU) * rnd());
		drips.push_back(Vector3(d, Math::exp(g), 100.0f * rnd()));
	}
	for (uint32_t i = 0; i < icicles.size(); i++) {
		// Between drip points most of the edge stays dry; where a little film does come over, a stub grows to
		// the length whose wall freezes all of it.
		const float r = rnd();
		icicles.write[i].film = r < DRIP_DRY ? 0.0f : DRIP_FILM * Math::pow((r - DRIP_DRY) / (1.0f - DRIP_DRY), 2.0f);
		icicles.write[i].along = along[i];
	}
	_update_shares();
}

void SnowIcicles3D::_update_shares() {
	// Each drip point's flow now: its spell noise (smooth, one knot every DRIP_HOURS of melt) above 0.35 runs.
	LocalVector<float> flow;
	flow.resize(drips.size());
	for (uint32_t d = 0; d < drips.size(); d++) {
		const float x = melt_hours / DRIP_HOURS + drips[d].z;
		const int i0 = int(Math::floor(x));
		const float t = x - i0;
		const float st = t * t * (3.0f - 2.0f * t);
		auto knot = [&](int p_i) { return float(hash_murmur3_one_32(uint32_t(p_i), uint32_t(d) * 7919u + uint32_t(seed)) & 0xffffu) / 65535.0f; };
		const float v = Math::lerp(knot(i0), knot(i0 + 1), st);
		flow[d] = drips[d].y * CLAMP((v - 0.35f) / 0.4f, 0.0f, 1.0f);
	}
	float sum = 0.0f;
	for (Icicle &ic : icicles) {
		float share = ic.film;
		for (uint32_t d = 0; d < drips.size(); d++) {
			const float x = (ic.along - drips[d].x) / DRIP_WIDTH;
			if (x * x < 18.0f) {
				share += flow[d] * Math::exp(-0.5f * x * x);
			}
		}
		ic.share = share;
		sum += share;
	}
	// Mean 1, so the edge's supply is shared out whole.
	const float scale = sum > 0.0f ? float(icicles.size()) / sum : 1.0f;
	for (Icicle &ic : icicles) {
		ic.share *= scale;
	}
}

void SnowIcicles3D::grow(float p_hours, float p_celsius, float p_wind, float p_supply, float p_humidity) {
	if (sites_dirty) {
		_place();
	}
	if (icicles.is_empty() || p_hours <= 0.0f) {
		return;
	}
	const float delta = -p_celsius;
	if (p_supply > 0.0f) {
		_update_shares();
		melt_hours += p_hours;
	}
	float supply_total = 0.0f;
	float dripped = 0.0f;
	float change = 0.0f;
	// Sub-steps of at most ten minutes: the rates change as the icicle grows.
	const int steps = MAX(int(Math::ceil(p_hours * 6.0f)), 1);
	const float dt = p_hours / steps; // h
	const Vector2 wind_dir = Vector2(wind_direction.x, wind_direction.z).length_squared() > 1e-6f ? Vector2(wind_direction.x, wind_direction.z).normalized() : Vector2();
	const float wind_lean = MIN(WIND_LEAN * p_wind * p_wind, MAX_LEAN);
	for (Icicle &ic : icicles) {
		const float water = MAX(p_supply, 0.0f) * spacing * ic.share; // kg/h to this icicle
		supply_total += water;
		const float l0 = ic.length;
		const float r0 = ic.radius;
		ic.dripping = false;
		for (int k = 0; k < steps; k++) {
			if (delta <= 0.0f) {
				// Melting: the air's heat (at the same coefficients) melts the wall and the tip back; an icicle
				// thinned to the drop's size at its root falls.
				if (ic.length > 0.0f) {
					const float hw = wall_coefficient(1.0f, p_wind, ic.radius, ic.length);
					const float ht = tip_coefficient(1.0f, p_wind);
					const float wall_melt = hw * -delta / (ICE_DENSITY * LATENT_FUSION) * 3600.0f * dt;
					ic.radius -= wall_melt;
					ic.root_loss += (ROOT_MELT_SHARE - 1.0f) * wall_melt;
					ic.length -= 2.0f * ht * -delta / (ICE_DENSITY * LATENT_FUSION) * 3600.0f * dt;
					if (ic.radius <= TIP_RADIUS || ic.length <= TIP_RADIUS) {
						ic.length = 0.0f;
						ic.radius = 0.0f;
						ic.broken = 0.0f;
					}
					ic.dripping = ic.length > 0.0f; // the melt runs off the tip
				}
				continue;
			}
			if (water <= 0.0f) {
				continue;
			}
			if (ic.length <= 0.0f) {
				// A drop hangs from the edge and starts to freeze.
				ic.length = TIP_RADIUS;
				ic.radius = TIP_RADIUS;
				ic.root_loss = 0.0f;
				ic.broken = 0.0f;
			}
			const float radius_before = ic.radius;
			// What the wall can freeze over its cone (kg/h), and what the tip needs to lengthen at full rate.
			const float slant = Math::sqrt(ic.length * ic.length + ic.radius * ic.radius);
			const float area = float(Math::PI) * (ic.radius + TIP_RADIUS) * slant;
			const float wall_rate = wall_growth_rate(p_celsius, p_wind, ic.radius, ic.length, p_humidity); // m/h
			const float wall_mass = wall_rate * area * ICE_DENSITY; // kg/h
			const float tip_rate = ic.length < max_length ? tip_growth_rate(p_celsius, p_wind, p_humidity) : 0.0f;
			const float tip_mass = tip_rate * float(Math::PI) * TIP_RADIUS * TIP_RADIUS * ICE_DENSITY * (1.0f - SPONGY_LIQUID);
			if (water <= wall_mass) {
				// The wall freezes all the water: the icicle only thickens (Szilder and Lozowski 1994).
				ic.radius += water / MAX(area * ICE_DENSITY, 1e-9f) * dt;
			} else {
				ic.radius += wall_rate * dt;
				const float left = water - wall_mass;
				const float tip_share = MIN(left / MAX(tip_mass, 1e-9f), 1.0f);
				const float grown_by = MIN(ic.length + tip_rate * tip_share * dt, max_length) - ic.length;
				ic.length += grown_by;
				// A new tip grows from the broken face, down where the old one hung.
				ic.broken = MAX(ic.broken - grown_by, 0.0f);
				dripped += (left - tip_mass * tip_share) * dt / p_hours;
				ic.dripping = left > tip_mass * tip_share * 1.001f;
			}
			// The film freezes into the root's notch first.
			ic.root_loss = MAX(ic.root_loss - (ic.radius - radius_before), 0.0f);
		}
		// The axis: new length goes down under the drop, leaning with the wind and the film's side; melted
		// length takes its points with it.
		const int need = int(Math::floor(ic.length / AXIS_STEP)) + 1;
		if (ic.length <= 0.0f) {
			ic.bend.clear();
		} else if (ic.bend.size() > need) {
			ic.bend.resize(need);
		}
		if (ic.length > 0.0f && ic.bend.is_empty()) {
			ic.bend.push_back(Vector2());
		}
		while (ic.length > 0.0f && ic.bend.size() < need) {
			const Vector2 slope = wind_dir * wind_lean + ic.own_lean;
			ic.bend.push_back(ic.bend[ic.bend.size() - 1] + slope * AXIS_STEP);
		}
		change = MAX(change, MAX(Math::abs(ic.length - l0), 10.0f * Math::abs(ic.radius - r0)));
	}
	last_supply = supply_total;
	last_dripped = dripped;
	if (breakable && delta <= 0.0f) {
		// Thawing: do the loosened roots still hold the weight? A curtain hangs from all its roots together, and falls
		// as one sheet.
		for (int i = 0; i < icicles.size(); i++) {
			if (icicles[i].length <= 0.0f) {
				continue;
			}
			int lo, hi;
			_sheet(i, lo, hi);
			float weight = 0.0f, hold = 0.0f;
			for (int k = lo; k <= hi; k++) {
				const Icicle &m = icicles[k];
				const float root = (m.radius - m.root_loss) * PROFILE_ROOT;
				weight += _mass_below(m, 0.0f) * 9.81f;
				hold += root > TIP_RADIUS ? WET_ADHESION * float(Math::PI) * root * root : 0.0f;
			}
			if (weight > hold) {
				thaw_falls += hi - lo + 1;
				_drop_sheet(lo, hi, 0.0f, Vector3(), Vector3());
				change = 1.0f;
			}
			i = hi;
		}
	}
	drawn_change += change;
	if (drawn_change > 0.002f) {
		drawn_change = 0.0f;
		_build_mesh();
	}
}

void SnowIcicles3D::advance(float p_hours) {
	if (sites_dirty) {
		_place();
	}
	if (icicles.is_empty() || !is_inside_tree()) {
		return;
	}
	const SnowCover3D *cover = SnowCover3D::get_active();
	const WorldWeather *weather = WorldContracts::weather()->has_provider() ? WorldContracts::weather() : nullptr;
	// The middle of the edge stands for all of it.
	Vector3 mid;
	for (const Vector3 &p : edge) {
		mid += p / float(edge.size());
	}
	const Vector3 at = get_global_transform().xform(mid);
	const float celsius = cover ? cover->get_air_temperature_at(at) : (weather ? weather->air_temperature_at(at) : 0.0f);
	const Vector3 wind_v = weather ? weather->wind_at(at) : Vector3();
	const float wind = wind_v.length();
	Vector3 wind_local = get_global_transform().basis.xform_inv(wind_v);
	wind_local.y = 0.0f;
	wind_direction = wind_local; // grow() takes its way, the speed comes as p_wind
	const float humidity = weather ? weather->air_humidity_at(at) : 0.8f;
	float supply = 0.0f; // kg per metre of edge per hour
	if (supply_rate >= 0.0f) {
		supply = supply_rate; // its owner knows the water (a roof's eave: SnowBodies3D)
	} else if (cover) {
		// Melt water leaving the pack above (mm/h = kg/(m2 h)) over the catchment, plus the roof's heat melting
		// it from below while there is snow on it.
		supply = cover->get_runoff_at(at) * catchment_length;
		if (heat_loss > 0.0f && cover->get_swe_at(at) > 0.1f) {
			supply += heat_loss / LATENT_FUSION * 3600.0f * catchment_length;
		}
	}
	grow(p_hours, celsius, wind, supply, humidity);
}

void SnowIcicles3D::clear() {
	for (Icicle &ic : icicles) {
		ic.length = 0.0f;
		ic.radius = 0.0f;
		ic.broken = 0.0f;
		ic.root_loss = 0.0f;
	}
	_build_mesh();
}

float SnowIcicles3D::get_icicle_length(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, icicles.size(), 0.0f);
	return icicles[p_index].length;
}

float SnowIcicles3D::get_icicle_radius(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, icicles.size(), 0.0f);
	return icicles[p_index].radius;
}

Vector3 SnowIcicles3D::get_icicle_position(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, icicles.size(), Vector3());
	return icicles[p_index].position;
}

float SnowIcicles3D::get_longest() const {
	float m = 0.0f;
	for (const Icicle &ic : icicles) {
		m = MAX(m, ic.length);
	}
	return m;
}

float SnowIcicles3D::get_ice_mass() const {
	float m = 0.0f;
	for (const Icicle &ic : icicles) {
		if (ic.length > 0.0f) {
			// A cone frustum from the root radius to the drop's.
			m += ICE_DENSITY * float(Math::PI) * ic.length / 3.0f * (ic.radius * ic.radius + ic.radius * TIP_RADIUS + TIP_RADIUS * TIP_RADIUS);
		}
	}
	return m;
}

static Vector2 _axis_offset(const Vector<Vector2> &p_bend, float p_depth) {
	if (p_bend.is_empty()) {
		return Vector2();
	}
	const float f = MAX(p_depth, 0.0f) / AXIS_STEP;
	const int i = int(Math::floor(f));
	if (i + 1 >= p_bend.size()) {
		// Past the last point (the tip's last bit, or the drop): straight on along the last step's slope.
		const int n = p_bend.size();
		const Vector2 slope = n >= 2 ? (p_bend[n - 1] - p_bend[n - 2]) / AXIS_STEP : Vector2();
		return p_bend[n - 1] + slope * (p_depth - (n - 1) * AXIS_STEP);
	}
	return p_bend[i].lerp(p_bend[i + 1], f - i);
}

Vector2 SnowIcicles3D::get_icicle_offset(int p_index, float p_depth) const {
	ERR_FAIL_INDEX_V(p_index, icicles.size(), Vector2());
	return _axis_offset(icicles[p_index].bend, p_depth);
}

bool SnowIcicles3D::is_icicle_dripping(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, icicles.size(), false);
	return icicles[p_index].dripping;
}

// Breaking (round 10; see ICE_FLEXURAL_STRENGTH).
float SnowIcicles3D::root_bending_stress(float p_force, float p_lever, float p_radius) {
	const float r = MAX(p_radius, 1e-4f);
	return 4.0f * MAX(p_force, 0.0f) * MAX(p_lever, 0.0f) / (float(Math::PI) * r * r * r);
}

float SnowIcicles3D::_radius_at(const Icicle &p_ic, float p_z) {
	if (p_ic.length <= 0.0f || p_z >= p_ic.length) {
		return 0.0f;
	}
	const float lp = p_ic.length + p_ic.broken; // the profile's own length (past a blunt end)
	const float u = (lp - MAX(p_z, 0.0f)) / lp;
	const float rad = p_ic.radius * PROFILE_ROOT * Math::pow(u, p_ic.power);
	return rad > TIP_RADIUS ? MAX(rad * own_shape(p_ic.position, p_z, lp), TIP_RADIUS) : TIP_RADIUS;
}

float SnowIcicles3D::_mass_below(const Icicle &p_ic, float p_z) {
	// The profile's volume from p_z to the tip: pi (R PROFILE_ROOT)^2 (L - z)^(2p + 1) / ((2p + 1) L^2p).
	if (p_ic.length <= 0.0f || p_z >= p_ic.length) {
		return 0.0f;
	}
	const float rr = p_ic.radius * PROFILE_ROOT;
	const float e = 2.0f * p_ic.power + 1.0f;
	const float lp = p_ic.length + p_ic.broken;
	return ICE_DENSITY * float(Math::PI) * rr * rr * (Math::pow(lp - MAX(p_z, 0.0f), e) - Math::pow(p_ic.broken, e)) / (e * Math::pow(lp, 2.0f * p_ic.power));
}

float SnowIcicles3D::get_icicle_root_radius(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, icicles.size(), 0.0f);
	const Icicle &ic = icicles[p_index];
	return ic.length > 0.0f ? MAX(ic.radius - ic.root_loss, 0.0f) * PROFILE_ROOT : 0.0f;
}

// The bridged span between neighbours: from where their walls part to where the gap passes the thinner one's radius.
bool SnowIcicles3D::_curtain_span(const Icicle &p_a, const Icicle &p_b, float &r_from, float &r_to) {
	auto radius_at = [](const Icicle &p_ic, float p_z) {
		if (p_z >= p_ic.length) {
			return 0.0f;
		}
		const float lp = p_ic.length + p_ic.broken;
		return MAX(p_ic.radius * PROFILE_ROOT * Math::pow((lp - p_z) / lp, p_ic.power), TIP_RADIUS);
	};
	const float reach = MIN(p_a.length, p_b.length);
	r_from = -1.0f;
	r_to = -1.0f;
	for (float z = 0.0f; z < reach; z += 0.005f) {
		const Vector2 oa = _axis_offset(p_a.bend, z), ob = _axis_offset(p_b.bend, z);
		const float ra = radius_at(p_a, z), rb = radius_at(p_b, z);
		const float free = Vector2(p_a.position.x + oa.x - p_b.position.x - ob.x, p_a.position.z + oa.y - p_b.position.z - ob.y).length() - ra - rb;
		if (free >= MIN(ra, rb)) {
			break;
		}
		if (free > 0.0f && r_from < 0.0f) {
			r_from = z;
		}
		if (r_from >= 0.0f) {
			r_to = z;
		}
	}
	return r_from >= 0.0f && r_to - r_from >= 0.02f;
}

// The web of a curtain between p_a and p_b from p_z0 to p_z1 (tapering to nothing at p_z1 when p_taper), moved by
// p_offset: 0.6 of the thinner icicle thick, from one wall's surface to the other's.
void SnowIcicles3D::_emit_web(const Icicle &p_a, const Icicle &p_b, float p_z0, float p_z1, bool p_taper, const Vector3 &p_offset, Vector<Vector3> &r_verts, Vector<Vector3> &r_normals, Vector<float> &r_tangents, Vector<Vector2> &r_uvs, Vector<int> &r_indices) {
	auto radius_at = [](const Icicle &p_ic, float p_z) {
		if (p_z >= p_ic.length) {
			return 0.0f;
		}
		const float lp = p_ic.length + p_ic.broken;
		return MAX(p_ic.radius * PROFILE_ROOT * Math::pow((lp - p_z) / lp, p_ic.power), TIP_RADIUS);
	};
	auto axis_at = [&](const Icicle &p_ic, float p_z) {
		const Vector2 off = _axis_offset(p_ic.bend, p_z);
		return p_ic.position + Vector3(off.x, -p_z, off.y) - p_offset;
	};
	if (p_z1 - p_z0 < 0.002f) {
		return;
	}
	const int steps = CLAMP(int(Math::ceil((p_z1 - p_z0) / 0.01f)), 2, 120);
	LocalVector<Vector3> fa, fb, ba, bb; // front and back faces' edges at a and b
	Vector3 nrm;
	for (int k = 0; k <= steps; k++) {
		const float z = p_z0 + (p_z1 - p_z0) * k / steps;
		const Vector3 a = axis_at(p_a, z), b = axis_at(p_b, z);
		const float ra = radius_at(p_a, z), rb = radius_at(p_b, z);
		Vector3 across = Vector3(b.x - a.x, 0.0f, b.z - a.z);
		across = across.length_squared() > 1e-8f ? across.normalized() : Vector3(1, 0, 0);
		nrm = Vector3(-across.z, 0.0f, across.x);
		// The web's ends on each wall, set in by the curve of the wall at its half thickness so its corners stay
		// outside the round ice.
		const float half = (k == steps && p_taper) ? 0.0f : 0.3f * MIN(ra, rb);
		const float ea = Math::sqrt(MAX(ra * ra - half * half, 0.0f));
		const float eb = Math::sqrt(MAX(rb * rb - half * half, 0.0f));
		fa.push_back(a + across * ea + nrm * half);
		fb.push_back(b - across * eb + nrm * half);
		ba.push_back(a + across * ea - nrm * half);
		bb.push_back(b - across * eb - nrm * half);
	}
	auto quad = [&](const Vector3 &p0, const Vector3 &p1, const Vector3 &p2, const Vector3 &p3, const Vector3 &p_n) {
		// Wound to face p_n (clockwise front, as Godot's).
		const bool flip = Plane(p0, p1, p2).normal.dot(p_n) < 0.0f;
		const Vector3 v[4] = { p0, p1, p2, p3 };
		const int front[6] = { 0, 1, 2, 0, 2, 3 };
		const int back[6] = { 0, 2, 1, 0, 3, 2 };
		const int base = r_verts.size();
		for (int c = 0; c < 4; c++) {
			r_verts.push_back(v[c]);
			r_normals.push_back(p_n);
			r_tangents.push_back(0.0f);
			r_tangents.push_back(-1.0f);
			r_tangents.push_back(0.0f);
			r_tangents.push_back(1.0f);
			r_uvs.push_back(Vector2(0.5f / RIPPLE_COLUMNS, 0.0f));
		}
		for (int t : (flip ? back : front)) {
			r_indices.push_back(base + t);
		}
	};
	for (int k = 0; k < steps; k++) {
		quad(fa[k], fb[k], fb[k + 1], fa[k + 1], nrm);
		quad(ba[k], bb[k], bb[k + 1], ba[k + 1], -nrm);
	}
}

// Icicle p_index and the next are fused into one sheet (as drawn: both hang, and a curtain bridges them).
bool SnowIcicles3D::_joined(int p_index, float *r_from, float *r_to) const {
	if (!curtains || p_index < 0 || p_index + 1 >= icicles.size() || icicles[p_index].length < 0.01f || icicles[p_index + 1].length < 0.01f) {
		return false;
	}
	float from, to;
	const bool j = _curtain_span(icicles[p_index], icicles[p_index + 1], from, to);
	if (r_from) {
		*r_from = from;
	}
	if (r_to) {
		*r_to = to;
	}
	return j;
}

float SnowIcicles3D::get_icicle_end_radius(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, icicles.size(), 0.0f);
	const Icicle &ic = icicles[p_index];
	return ic.length > 0.0f && ic.broken > 0.0f ? _radius_at(ic, ic.length - 1e-5f) : 0.0f;
}

Vector2i SnowIcicles3D::get_icicle_sheet(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, icicles.size(), Vector2i(-1, -1));
	int lo, hi;
	_sheet(p_index, lo, hi);
	return Vector2i(lo, hi);
}

void SnowIcicles3D::_sheet(int p_index, int &r_lo, int &r_hi) const {
	r_lo = p_index;
	r_hi = p_index;
	while (_joined(r_lo - 1)) {
		r_lo--;
	}
	while (_joined(r_hi)) {
		r_hi++;
	}
}

bool SnowIcicles3D::_snap(int p_index, float p_z_hit, float p_impulse, const Vector3 &p_velocity) {
	const Icicle &ic = icicles[p_index];
	if (ic.length < 0.01f) {
		return false;
	}
	// The blow bends it from the root down to where it struck: it snaps where the stress is greatest, if that passes
	// ice's strength. A curtain bends as one sheet, its icicles side by side: their sections add (sum of r^3), so a
	// fused fringe stands a blow that would snap one icicle, and when it goes it goes together.
	int lo, hi;
	_sheet(p_index, lo, hi);
	const float z_hit = CLAMP(p_z_hit, 0.0f, ic.length);
	const float force = p_impulse / CONTACT_TIME;
	float best = 0.0f, best_z = 0.0f;
	for (float z = 0.0f; z < z_hit; z += 0.005f) {
		float cube = 0.0f;
		for (int k = lo; k <= hi; k++) {
			if (z >= icicles[k].length) {
				continue;
			}
			float r = _radius_at(icicles[k], z);
			if (z == 0.0f) {
				r = MIN(r, MAX(get_icicle_root_radius(k), TIP_RADIUS));
			}
			cube += r * r * r;
		}
		const float sigma = root_bending_stress(force, z_hit - z, Math::pow(MAX(cube, 1e-12f), 1.0f / 3.0f));
		if (sigma > best) {
			best = sigma;
			best_z = z;
		}
	}
	if (best < ICE_FLEXURAL_STRENGTH) {
		return false;
	}
	snapped++;
	// It turns about where it broke as it goes, the blow's side moving with the blow.
	const Basis gb = is_inside_tree() ? get_global_transform().basis : Basis();
	const Vector3 down = gb.xform(Vector3(0.0f, -1.0f, 0.0f)).normalized();
	const float half = MAX(0.5f * (ic.length - best_z), 0.02f);
	const Vector3 spin = down.cross(p_velocity) / half * CLAMP((z_hit - best_z) / (2.0f * half), 0.0f, 1.0f) / float(hi - lo + 1);
	_drop_sheet(lo, hi, best_z, p_velocity, spin);
	return true;
}

// Icicles p_lo to p_hi break across at p_z: what hangs below falls, each run still fused below the break as one body.
void SnowIcicles3D::_drop_sheet(int p_lo, int p_hi, float p_z, const Vector3 &p_velocity, const Vector3 &p_spin) {
	ERR_FAIL_COND(p_lo < 0 || p_hi >= icicles.size() || p_lo > p_hi);
	const float z = MAX(p_z, 0.0f);
	const bool blast = is_inside_tree() && ClassDB::class_exists("PhysXDestructible3D") && ClassDB::class_exists("PhysXBlastAuthoring");
	LocalVector<int> run;
	auto spawn = [&]() {
		if (run.is_empty()) {
			return;
		}
		float below = 0.0f;
		for (int k : run) {
			below = MAX(below, icicles[k].length - z);
		}
		if (blast && below >= DEBRIS_MIN) {
			_spawn_debris(run, z, p_velocity, p_spin);
		}
		run.clear();
	};
	for (int k = p_lo; k <= p_hi; k++) {
		if (icicles[k].length <= z + 0.002f) {
			spawn();
			continue;
		}
		run.push_back(k);
		// Still one with the next below the break?
		float from, to;
		if (!(k < p_hi && _joined(k, &from, &to) && to > z + 0.01f && icicles[k + 1].length > z + 0.002f)) {
			spawn();
		}
	}
	spawn();
	// What stays: stubs down to the break, which grow new tips in the cold.
	for (int k = p_lo; k <= p_hi; k++) {
		Icicle &kept = icicles.write[k];
		if (kept.length <= z) {
			continue;
		}
		if (z < 0.01f) {
			kept.length = 0.0f;
			kept.radius = 0.0f;
			kept.root_loss = 0.0f;
			kept.broken = 0.0f;
			kept.bend.clear();
		} else {
			kept.broken += kept.length - z; // a blunt end, the old profile running on past it
			kept.length = z;
			const int need = int(Math::floor(z / AXIS_STEP)) + 1;
			if (kept.bend.size() > need) {
				kept.bend.resize(need);
			}
		}
		kept.dripping = false;
	}
}

void SnowIcicles3D::_spawn_debris(const LocalVector<int> &p_members, float p_z, const Vector3 &p_velocity, const Vector3 &p_spin) {
	// Its frame at its centre of mass (a body's frame is where an engine may take its mass to be).
	Vector3 mw;
	float w = 0.0f;
	float mass = 0.0f;
	for (int m : p_members) {
		const Icicle &ic = icicles[m];
		for (int k = 0; k < 24; k++) {
			const float zk = p_z + (ic.length - p_z) * (k + 0.5f) / 24.0f;
			const float r = _radius_at(ic, zk);
			const Vector2 off = _axis_offset(ic.bend, zk);
			mw += (ic.position + Vector3(off.x, -zk, off.y)) * r * r;
			w += r * r;
		}
		mass += _mass_below(ic, p_z);
	}
	if (w <= 0.0f) {
		return;
	}
	DebrisJob *job = memnew(DebrisJob);
	for (int m : p_members) {
		job->ice.push_back(icicles[m]);
		job->members.push_back(m);
	}
	job->z = p_z;
	job->origin = mw / w;
	job->mass = MAX(mass, 0.001f);
	job->velocity = p_velocity;
	job->spin = p_spin;
	job->seed = seed;
	job->spawn = debris_spawned;
	job->hazy_core = hazy_core;
	job->curtains = curtains;
	job->material = material.is_valid() ? material : Ref<Material>(default_material);
	job->core_material = core_material.is_valid() ? core_material : Ref<Material>(default_core_material);
	job->task = WorkerThreadPool::get_singleton()->add_template_task(this, &SnowIcicles3D::_debris_job_member, job, true, String("SnowIcicles3D pieces"));
	debris_jobs.push_back(job);
	debris_spawned++;
}

void SnowIcicles3D::_debris_job(DebrisJob *p_job) {
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	p_job->asset = _debris_asset(*p_job);
	p_job->usec = OS::get_singleton()->get_ticks_usec() - t0;
}

// The pending breaks whose pieces are built (all of them, waiting, with p_wait) fall now; without p_place they are
// dropped (leaving the tree).
void SnowIcicles3D::_finish_debris_jobs(bool p_wait, bool p_place) {
	for (uint32_t k = 0; k < debris_jobs.size();) {
		DebrisJob *job = debris_jobs[k];
		if (!p_wait && !WorkerThreadPool::get_singleton()->is_task_completed(job->task)) {
			k++;
			continue;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		if (p_place) {
			_place_debris(job);
		}
		memdelete(job);
		debris_jobs.remove_at(k);
	}
	if (debris_jobs.is_empty() && mesh_deferred && p_place) {
		_build_mesh();
	}
}

void SnowIcicles3D::_place_debris(DebrisJob *p_job) {
	const Ref<Resource> asset = p_job->asset;
	const float mass = p_job->mass;
	const Vector3 origin = p_job->origin;
	Object *obj = asset.is_valid() && is_inside_tree() ? ClassDB::instantiate("PhysXDestructible3D") : nullptr;
	Node3D *node = Object::cast_to<Node3D>(obj);
	if (!node) {
		if (obj) {
			memdelete(obj);
		}
		return;
	}
	node->set_name(vformat("IcicleDebris%d", p_job->spawn));
	node->set("blast_asset", asset);
	node->set("health", 1.0f);
	node->set("auto_mass", false);
	node->set("mass", mass);
	node->set("dynamic", true);
	node->set("anchor", 2); // ANCHOR_NONE
	// It shatters where it lands faster than LANDING_BREAK_SPEED, near where it struck first.
	node->set("impact_strength", mass * LANDING_BREAK_SPEED);
	node->set("impact_damage_scale", 1.0f / mass);
	node->set("impact_radius", 0.3f);
	node->set("shatter_speed", 0.3f);
	node->set("piece_lifetime", DEBRIS_LIFETIME);
	node->set("piece_shrink_time", 2.0f);
	node->set("freeze_when_asleep", true);
	node->set("collision_layer", DEBRIS_LAYER);
	node->set("collision_mask", 1u | DEBRIS_LAYER);
	node->set("initial_linear_velocity", p_job->velocity);
	// The crack runs in from one side, so it hinges over as it lets go: a tumble of TUMBLE_MIN to TUMBLE_MAX rad/s
	// about a level axis (our pick, less for a wide sheet), and it never lands plumb.
	const uint32_t th = hash_u32(uint32_t(p_job->seed) * 31u + uint32_t(p_job->members[0]) * 7919u + uint32_t(p_job->spawn) * 104729u);
	const float ta = float(Math::TAU) * float(th & 0xffffu) / 65535.0f;
	const float ts = Math::lerp(TUMBLE_MIN, TUMBLE_MAX, float(th >> 16) / 65535.0f) / Math::sqrt(float(p_job->members.size()));
	node->set("initial_angular_velocity", p_job->spin + Vector3(Math::cos(ta), 0.0f, Math::sin(ta)) * ts);
	node->set_as_top_level(true);
	const Transform3D g = get_global_transform();
	node->set_transform(Transform3D(g.basis, g.xform(origin)));
	add_child(node);
	Debris d;
	d.id = node->get_instance_id();
	debris.push_back(d);
	if (OS::get_singleton()->is_stdout_verbose()) {
		print_line(vformat("SnowIcicles3D: pieces of %d icicles built in %.2f ms off the main thread", p_job->members.size(), double(p_job->usec) / 1000.0));
	}
}

// What broke off as a Blast asset: each icicle cut into pieces PIECE_MIN to PIECE_MAX long down its axis (the ice's
// surface as drawn, its hazy core inside), bonded end to end over their cross-section (the thin ones weaker); fused
// neighbours' pieces bonded across over the web between them, which each piece carries. In the node's frame, from
// p_origin (its centre of mass).
Ref<Resource> SnowIcicles3D::_debris_asset(const DebrisJob &p_job) {
	constexpr int SIDES = 10;
	const LocalVector<int> &p_members = p_job.members;
	const float p_z = p_job.z;
	const Vector3 p_origin = p_job.origin;
	const Vector<Icicle> &ice = p_job.ice;
	const int seed = p_job.seed;
	const bool hazy_core = p_job.hazy_core;
	uint32_t h = hash_u32(uint32_t(seed) * 7919u + uint32_t(p_members[0]) * 104729u + uint32_t(p_job.spawn) * 31u + 3u);
	auto rnd = [&]() {
		h = hash_u32(h + 0x9e3779b9u);
		return float(h & 0xffffu) / 65535.0f;
	};
	auto surface = [](const PackedVector3Array &p_v, const PackedVector3Array &p_n, const PackedFloat32Array &p_t, const PackedVector2Array &p_uv, const PackedInt32Array &p_i, int p_slot) {
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = p_v;
		arrays[Mesh::ARRAY_NORMAL] = p_n;
		arrays[Mesh::ARRAY_TANGENT] = p_t;
		arrays[Mesh::ARRAY_TEX_UV] = p_uv;
		arrays[Mesh::ARRAY_INDEX] = p_i;
		Dictionary d;
		d["arrays"] = arrays;
		d["slot"] = p_slot;
		return d;
	};
	// One length of icicle p_m from p_z0 to p_z1, closed (its broken ends flat), and of its core; and the web to the
	// next icicle over that length, when p_next is fused to it.
	auto piece = [&](int p_m, float p_z0, float p_z1, int p_next, float p_web0, float p_web1, bool p_taper) {
		const Icicle &p_ic = ice[p_m];
		const float length = p_ic.length;
		auto axis = [&](float p_d) {
			const Vector2 off = _axis_offset(p_ic.bend, p_d);
			return p_ic.position + Vector3(off.x, -p_d, off.y) - p_origin;
		};
		const float phase = float(hash_murmur3_one_32(uint32_t(p_members[p_m]) + uint32_t(seed) * 7919u) & 0xffffu) / 65536.0f;
		const float ripple_grown = CLAMP((length - RIPPLE_START_LENGTH) / (RIPPLE_FULL_LENGTH - RIPPLE_START_LENGTH), 0.0f, 1.0f);
		const float core_reach = CORE_REACH * length;
		const bool core = hazy_core && length > 0.05f;
		Array out;
		for (int pass = 0; pass < 3; pass++) {
			const bool is_core = pass == 1;
			PackedVector3Array v, n;
			PackedFloat32Array t;
			PackedVector2Array uv;
			PackedInt32Array idx;
			if (pass == 2) {
				const float w0 = MAX(p_z0, p_web0), w1 = MIN(p_z1, p_web1);
				if (p_next >= 0 && w1 > w0) {
					_emit_web(p_ic, ice[p_next], w0, w1, p_taper && w1 >= p_web1, p_origin, v, n, t, uv, idx);
				}
				if (!idx.is_empty()) {
					out.push_back(surface(v, n, t, uv, idx, 0));
				}
				continue;
			}
			float z1 = p_z1;
			if (is_core) {
				z1 = MIN(p_z1, core_reach);
				if (!core || z1 - p_z0 < 0.002f) {
					continue;
				}
			}
			const int rings = CLAMP(int(Math::ceil((z1 - p_z0) / 0.01f)), 2, 40);
			bool closed_tip = false;
			for (int r = 0; r <= rings; r++) {
				const float z = p_z0 + (z1 - p_z0) * r / rings;
				const float lp = length + p_ic.broken;
				const float u = MAX(lp - z, 0.0f) / MAX(lp, 1e-4f);
				float rad;
				float slope = 0.0f;
				if (is_core) {
					rad = MIN(MAX(p_ic.radius * PROFILE_ROOT * CORE_RADIUS * Math::pow(u, p_ic.power), TIP_RADIUS * CORE_RADIUS) * own_shape(p_ic.position, z, length), CORE_MAX_RADIUS);
				} else if (z >= length - 1e-5f && p_ic.broken <= 0.0f) {
					rad = 0.0f; // the tip
					closed_tip = true;
				} else {
					rad = _radius_at(p_ic, MIN(z, length - 1e-5f));
					slope = MIN(p_ic.radius * PROFILE_ROOT * p_ic.power * Math::pow(MAX(u, 1e-3f), p_ic.power - 1.0f) / MAX(lp, 1e-4f), 3.0f);
				}
				const Vector3 centre = axis(z);
				const float grown = ripple_grown * CLAMP((length - z) / RIPPLE_TIP_FADE, 0.0f, 1.0f);
				for (int s = 0; s <= SIDES; s++) {
					const float a = float(Math::TAU) * s / SIDES;
					const Vector3 o(Math::cos(a), 0.0f, Math::sin(a));
					v.push_back(centre + o * rad * (is_core ? 1.0f : own_flute(p_ic.position, a)));
					n.push_back((o + Vector3(0.0f, -slope, 0.0f)).normalized());
					t.push_back(-Math::sin(a));
					t.push_back(0.0f);
					t.push_back(Math::cos(a));
					t.push_back(1.0f);
					if (is_core) {
						uv.push_back(Vector2(MAX(p_ic.radius * PROFILE_ROOT * Math::pow(u, p_ic.power), TIP_RADIUS), rad));
					} else {
						uv.push_back(Vector2((grown * (RIPPLE_COLUMNS - 1) + 0.5f) / RIPPLE_COLUMNS, z / RIPPLE_WAVELENGTH + phase));
					}
				}
			}
			for (int r = 0; r < rings; r++) {
				for (int s = 0; s < SIDES; s++) {
					const int a0 = r * (SIDES + 1) + s;
					const int a1 = a0 + 1;
					const int b0 = a0 + SIDES + 1;
					const int b1 = b0 + 1;
					idx.push_back(a0);
					idx.push_back(b0);
					idx.push_back(a1);
					idx.push_back(a1);
					idx.push_back(b0);
					idx.push_back(b1);
				}
			}
			if (!is_core) {
				// The broken ends: flat, facing along the axis.
				for (int end = 0; end < 2; end++) {
					if (end == 1 && closed_tip) {
						break;
					}
					const int ring = end == 0 ? 0 : rings * (SIDES + 1);
					const Vector3 nrm = end == 0 ? Vector3(0, 1, 0) : Vector3(0, -1, 0);
					const int c = v.size();
					v.push_back(axis(end == 0 ? p_z0 : z1));
					n.push_back(nrm);
					t.push_back(1.0f);
					t.push_back(0.0f);
					t.push_back(0.0f);
					t.push_back(1.0f);
					uv.push_back(Vector2(0.5f / RIPPLE_COLUMNS, 0.0f));
					const int rim = v.size();
					for (int s = 0; s <= SIDES; s++) {
						v.push_back(v[ring + s]);
						n.push_back(nrm);
						t.push_back(1.0f);
						t.push_back(0.0f);
						t.push_back(0.0f);
						t.push_back(1.0f);
						uv.push_back(Vector2(0.5f / RIPPLE_COLUMNS, 0.0f));
					}
					for (int s = 0; s < SIDES; s++) {
						idx.push_back(c);
						idx.push_back(end == 0 ? rim + s : rim + s + 1);
						idx.push_back(end == 0 ? rim + s + 1 : rim + s);
					}
				}
			}
			out.push_back(surface(v, n, t, uv, idx, pass));
		}
		return out;
	};
	// Each member's cuts, and its web to the next member.
	struct Member {
		LocalVector<float> cuts;
		int first = 0; // its first piece's index
		int next = -1; // the next member when fused below the break
		float web0 = 0.0f, web1 = 0.0f;
	};
	LocalVector<Member> members;
	members.resize(p_members.size());
	for (uint32_t i = 0; i < p_members.size(); i++) {
		const Icicle &ic = ice[i];
		Member &m = members[i];
		m.cuts.push_back(p_z);
		while (m.cuts[m.cuts.size() - 1] < ic.length) {
			const float next = m.cuts[m.cuts.size() - 1] + Math::lerp(PIECE_MIN, PIECE_MAX, rnd());
			m.cuts.push_back(int(m.cuts.size()) >= MAX_PIECES || next > ic.length - 0.5f * PIECE_MIN ? ic.length : next);
		}
		if (p_members.size() == 1 && m.cuts.size() < 3) {
			m.cuts.insert(1, 0.5f * (p_z + ic.length)); // a short bit alone: two halves (Blast needs two pieces)
		}
		float from, to;
		if (p_job.curtains && i + 1 < p_members.size() && p_members[i + 1] == p_members[i] + 1 && ic.length >= 0.01f && ice[i + 1].length >= 0.01f && _curtain_span(ic, ice[i + 1], from, to)) {
			m.next = int(i) + 1;
			m.web0 = MAX(from, p_z);
			m.web1 = to;
		}
	}
	Array pieces;
	Array bonds;
	Array extra;
	PackedVector3Array shell_v, shell_n;
	PackedFloat32Array shell_t;
	PackedVector2Array shell_uv;
	PackedInt32Array shell_i;
	int count = 0;
	for (uint32_t i = 0; i < members.size(); i++) {
		Member &m = members[i];
		m.first = count;
		const int idx = int(i);
		const Array whole = piece(idx, p_z, ice[idx].length, m.next, m.web0, m.web1, true);
		for (int k = 0; k < whole.size(); k++) {
			Dictionary d = whole[k];
			if (k == 0) {
				// The unbroken sheet's closed shell: every member's shell in one surface (its collision is their hull,
				// its volume their sum).
				const Array a = d["arrays"];
				const PackedVector3Array v = a[Mesh::ARRAY_VERTEX];
				const PackedInt32Array ix = a[Mesh::ARRAY_INDEX];
				const int base = shell_v.size();
				shell_v.append_array(v);
				shell_n.append_array(PackedVector3Array(a[Mesh::ARRAY_NORMAL]));
				shell_t.append_array(PackedFloat32Array(a[Mesh::ARRAY_TANGENT]));
				shell_uv.append_array(PackedVector2Array(a[Mesh::ARRAY_TEX_UV]));
				for (int q = 0; q < ix.size(); q++) {
					shell_i.push_back(ix[q] + base);
				}
			} else {
				extra.push_back(d);
			}
		}
		const float r_first = MAX(_radius_at(ice[idx], p_z), TIP_RADIUS);
		for (uint32_t k = 0; k + 1 < m.cuts.size(); k++) {
			pieces.push_back(piece(idx, m.cuts[k], m.cuts[k + 1], m.next, m.web0, m.web1, true));
			count++;
			if (k + 2 < m.cuts.size()) {
				const float zc = m.cuts[k + 1];
				const float r = MAX(_radius_at(ice[idx], zc), TIP_RADIUS);
				const Vector2 o0 = _axis_offset(ice[idx].bend, zc), o1 = _axis_offset(ice[idx].bend, zc + 0.01f);
				const Vector3 c0 = ice[idx].position + Vector3(o0.x, -zc, o0.y) - p_origin;
				const Vector3 c1 = ice[idx].position + Vector3(o1.x, -zc - 0.01f, o1.y) - p_origin;
				Dictionary bd;
				bd["chunks"] = Vector2i(m.first + int(k), m.first + int(k) + 1);
				bd["centroid"] = c0;
				bd["normal"] = (c1 - c0).normalized();
				bd["area"] = MAX(float(Math::PI) * r * r, 1e-6f);
				bd["health"] = CLAMP((r / r_first) * (r / r_first), 0.2f, 1.0f);
				bonds.push_back(bd);
			}
		}
	}
	Array root;
	root.push_back(surface(shell_v, shell_n, shell_t, shell_uv, shell_i, 0));
	root.append_array(extra);
	// Across the webs: each pair of neighbours' pieces that share a length of web.
	for (uint32_t i = 0; i + 1 < members.size(); i++) {
		const Member &a = members[i];
		const Member &b = members[i + 1];
		if (a.next < 0) {
			continue;
		}
		const Icicle &ia = ice[i];
		const Icicle &ib = ice[i + 1];
		for (uint32_t ka = 0; ka + 1 < a.cuts.size(); ka++) {
			for (uint32_t kb = 0; kb + 1 < b.cuts.size(); kb++) {
				const float z0 = MAX(MAX(a.cuts[ka], b.cuts[kb]), a.web0);
				const float z1 = MIN(MIN(a.cuts[ka + 1], b.cuts[kb + 1]), a.web1);
				if (z1 - z0 < 0.005f) {
					continue;
				}
				const float zm = 0.5f * (z0 + z1);
				const Vector2 oa = _axis_offset(ia.bend, zm), ob = _axis_offset(ib.bend, zm);
				const Vector3 pa = ia.position + Vector3(oa.x, -zm, oa.y) - p_origin;
				const Vector3 pb = ib.position + Vector3(ob.x, -zm, ob.y) - p_origin;
				const float thick = 0.6f * MIN(_radius_at(ia, zm), _radius_at(ib, zm));
				const float r_first = MAX(_radius_at(ia, p_z), TIP_RADIUS);
				Dictionary bd;
				bd["chunks"] = Vector2i(a.first + int(ka), b.first + int(kb));
				bd["centroid"] = 0.5f * (pa + pb);
				bd["normal"] = (pb - pa).normalized();
				bd["area"] = MAX(thick * (z1 - z0), 1e-6f);
				bd["health"] = CLAMP(thick * (z1 - z0) / (float(Math::PI) * r_first * r_first), 0.2f, 1.0f);
				bonds.push_back(bd);
			}
		}
	}
	Array materials;
	materials.push_back(p_job.material);
	materials.push_back(p_job.core_material);
	Object *authoring = ClassDB::instantiate("PhysXBlastAuthoring");
	if (!authoring) {
		return Ref<Resource>();
	}
	Ref<RefCounted> holder(Object::cast_to<RefCounted>(authoring));
	const Ref<Resource> asset = authoring->call("build_prefractured", root, pieces, bonds, materials);
	if (asset.is_null()) {
		WARN_PRINT(vformat("SnowIcicles3D: Blast pieces failed: %s", String(authoring->call("get_last_error"))));
	} else if (asset->has_method("prepare_render")) {
		asset->call("prepare_render");
	}
	return asset;
}

int SnowIcicles3D::strike(const Vector3 &p_position, const Vector3 &p_impulse) {
	if (!is_inside_tree()) {
		return -1;
	}
	const Transform3D inv = get_global_transform().affine_inverse();
	const Vector3 p = inv.xform(p_position);
	Vector3 j = inv.basis.xform(p_impulse);
	j.y = 0.0f; // along the icicle it only presses on its root
	int best = -1;
	float best_d = 1e30f;
	float best_z = 0.0f;
	for (int i = 0; i < icicles.size(); i++) {
		const Icicle &ic = icicles[i];
		if (ic.length < 0.01f) {
			continue;
		}
		const float z = CLAMP(ic.position.y - p.y, 0.0f, ic.length);
		const Vector2 off = _axis_offset(ic.bend, z);
		const float d = Vector2(p.x - ic.position.x - off.x, p.z - ic.position.z - off.y).length() - _radius_at(ic, z);
		if (d < 0.05f && d < best_d && p.y < ic.position.y + 0.05f && p.y > ic.position.y - ic.length - 0.05f) {
			best = i;
			best_d = d;
			best_z = z;
		}
	}
	if (best < 0) {
		return -1;
	}
	const Vector3 vel = p_impulse.length_squared() > 1e-12f ? p_impulse.normalized() * 1.5f : Vector3();
	if (!_snap(best, best_z, j.length(), vel)) {
		return -1;
	}
	_build_mesh();
	return best;
}

int SnowIcicles3D::sweep(const Vector3 &p_velocity) {
	int n = 0;
	for (int i = 0; i < icicles.size(); i++) {
		if (icicles[i].length >= 0.01f) {
			int lo, hi;
			_sheet(i, lo, hi);
			for (int k = lo; k <= hi; k++) {
				n += icicles[k].length >= 0.01f ? 1 : 0;
			}
			_drop_sheet(lo, hi, 0.0f, p_velocity, Vector3());
			snapped += hi - lo + 1;
			i = hi;
		}
	}
	if (n > 0) {
		_build_mesh();
	}
	return n;
}

// Uehara et al. (2003): a ball of diameter D and density rho dropped H into a granular bed of density rho_bed digs
// d = 0.14 / mu (rho / rho_bed)^(1/2) D^(2/3) H^(1/3) deep.
float SnowIcicles3D::impact_pit_depth(float p_diameter, float p_speed, float p_snow_density) {
	if (p_diameter <= 0.0f || p_speed <= 0.0f) {
		return 0.0f;
	}
	const float h = p_speed * p_speed / (2.0f * GRAVITY_ACCEL);
	const float ratio = ICE_DENSITY / MAX(p_snow_density, 30.0f);
	return CRATER_K / CRATER_MU * Math::sqrt(ratio) * Math::pow(p_diameter, 2.0f / 3.0f) * Math::pow(h, 1.0f / 3.0f);
}

// Each falling piece that reaches the snow faster than PRINT_MIN_SPEED leaves a pit (impact_pit_depth): when it
// crosses the snow's top in a step (snow too soft to hold it, or a fast piece through a thin collider), or when it
// loses most of its fall in one step down at the snow. One that shatters on landing leaves new pieces in place of
// the old body, so a piece seen first right after its asset was falling fast lands with that speed.
void SnowIcicles3D::_print_step(Debris &r_debris, float p_delta) {
	Object *obj = ObjectDB::get_instance(r_debris.id);
	SnowSurface3D *surface = SnowSurface3D::get_active();
	if (!obj || !surface || !surface->is_inside_tree()) {
		return;
	}
	const int n = obj->call(SNAME("get_piece_count"));
	SnowCover3D *cover = Object::cast_to<SnowCover3D>(surface->get_node_or_null(surface->get_snow_cover()));
	LocalVector<RID> bodies;
	LocalVector<float> falls;
	LocalVector<float> heights;
	float fastest = 0.0f;
	for (int i = 0; i < n; i++) {
		const RID body = obj->call(SNAME("get_piece_body"), i);
		if (!body.is_valid()) {
			continue;
		}
		const Vector3 v = obj->call(SNAME("get_piece_linear_velocity"), i);
		const Vector3 c = obj->call(SNAME("get_piece_center"), i);
		const float fall = MAX(-v.y, 0.0f);
		float before = -1.0f;
		float was = float(Math::INF);
		for (uint32_t j = 0; j < r_debris.bodies.size(); j++) {
			if (r_debris.bodies[j] == body) {
				before = r_debris.falls[j];
				was = r_debris.heights[j];
				break;
			}
		}
		const bool split = before < 0.0f;
		if (split) {
			before = r_debris.fall; // new: split off as its asset landed
		}
		bodies.push_back(body);
		falls.push_back(fall);
		fastest = MAX(fastest, fall);
		const float speed = MAX(before, fall);
		if (speed < PRINT_MIN_SPEED || was == -float(Math::INF)) {
			heights.push_back(c.y);
			continue;
		}
		const float volume = obj->call(SNAME("get_piece_volume"), i);
		const float d = Math::pow(6.0f * MAX(volume, 0.0f) / float(Math::PI), 1.0f / 3.0f); // its ball's diameter
		const float top = surface->get_surface_height_at(c);
		const float bottom = c.y - 0.5f * d;
		bool landed = false;
		if (!split && was < float(Math::INF) && was > top + 0.5f * d && bottom <= top) {
			landed = true; // went in this step
		} else if (before >= PRINT_MIN_SPEED && fall < 0.5f * before && bottom - before * p_delta * 1.5f <= top + 0.03f && was > top) {
			landed = true; // stopped at the snow (not on a roof or ledge above it)
		}
		if (!landed) {
			heights.push_back(c.y);
			continue;
		}
		heights.push_back(-float(Math::INF)); // in: one pit each
		const float density = cover ? cover->get_density_at(c) : 150.0f;
		const float pit = impact_pit_depth(d, speed, density);
		if (d <= 0.0f || pit <= 0.002f) {
			continue;
		}
		surface->press(Vector3(c.x, top, c.z), 0.5f * d * PRINT_WIDEN, top - pit, 0.0f, true, Vector3());
		debris_prints++;
	}
	r_debris.bodies = bodies;
	r_debris.falls = falls;
	r_debris.heights = heights;
	r_debris.fall = fastest;
}

// Each physics frame: every body any system should feel (the world_contact group, by its collision spheres and their
// velocities) that runs into an icicle strikes it with its momentum across the icicle.
void SnowIcicles3D::_build_hit_runs() {
	constexpr int HIT_RUN = 16;
	hit_runs.clear();
	hit_runs_dirty = false;
	for (int lo = 0; lo < icicles.size(); lo += HIT_RUN) {
		HitRun run;
		run.lo = lo;
		run.hi = MIN(lo + HIT_RUN, icicles.size()) - 1;
		bool any = false;
		for (int i = run.lo; i <= run.hi; i++) {
			const Icicle &ic = icicles[i];
			if (ic.length < 0.01f) {
				continue;
			}
			// Its axis's widest swing and its thickest (the root, a bulge a third over it, a web to the next).
			float swing = 0.0f;
			for (const Vector2 &o : ic.bend) {
				swing = MAX(swing, o.length());
			}
			const float reach = swing + 2.0f * ic.radius + 0.01f;
			const AABB b(ic.position - Vector3(reach, ic.length + 0.01f, reach), Vector3(2.0f * reach, ic.length + 0.02f, 2.0f * reach));
			run.box = any ? run.box.merge(b) : b;
			any = true;
		}
		if (any) {
			hit_runs.push_back(run);
		}
	}
}

void SnowIcicles3D::_hit_step() {
	const float dt = float(get_physics_process_delta_time());
	for (uint32_t k = 0; k < debris.size();) {
		debris[k].age += dt;
		if (debris[k].age > DEBRIS_LIFETIME + 5.0f) {
			if (Node *nd = ObjectDB::get_instance<Node>(debris[k].id)) {
				nd->queue_free();
			}
			debris.remove_at_unordered(k);
			continue;
		}
		_print_step(debris[k], dt);
		k++;
	}
	if (!breakable || drawn_bounds.size == Vector3() || !is_inside_tree()) {
		return;
	}
	if (hit_runs_dirty) {
		_build_hit_runs();
	}
	const Transform3D g = get_global_transform();
	const AABB box = g.xform(drawn_bounds);
	const Transform3D inv = g.affine_inverse();
	const float to_local = inv.basis.get_scale_abs().x;
	bool broke = false;
	LocalVector<Vector4> spheres;
	LocalVector<Vector3> velocities;
	for (Node *nd : get_tree()->get_nodes_in_group(SNAME("world_contact"))) {
		const Node3D *n3 = Object::cast_to<Node3D>(nd);
		if (!n3 || !n3->is_visible_in_tree() || is_ancestor_of(n3)) {
			continue;
		}
		const WorldContactBody b = WorldContracts::describe_body(n3);
		const Vector3 ext(b.radius + 0.5f, b.half_height + 0.5f, b.radius + 0.5f);
		if (!box.intersects(AABB(b.center - ext, 2.0f * ext))) {
			continue;
		}
		spheres.clear();
		velocities.clear();
		WorldContracts::contact_spheres(n3, spheres, velocities);
		for (uint32_t s = 0; s < spheres.size(); s++) {
			const Vector3 c(spheres[s].x, spheres[s].y, spheres[s].z);
			if (!box.grow(spheres[s].w).has_point(c)) {
				continue;
			}
			const Vector3 p = inv.xform(c);
			const float r = spheres[s].w * to_local;
			Vector3 v = inv.basis.xform(velocities[s]);
			v.y = 0.0f; // across the icicle
			const float speed = v.length() / MAX(to_local, 1e-4f);
			if (speed < MIN_HIT_SPEED) {
				continue;
			}
			for (const HitRun &run : hit_runs) {
				if (!run.box.grow(r).has_point(p)) {
					continue;
				}
				for (int i = run.lo; i <= run.hi; i++) {
					const Icicle &ic = icicles[i];
					hit_checks++;
					if (ic.length < 0.01f || p.y > ic.position.y + r || p.y < ic.position.y - ic.length - r) {
						continue;
					}
					const float z = CLAMP(ic.position.y - p.y, 0.0f, ic.length);
					const Vector2 off = _axis_offset(ic.bend, z);
					const float d = Vector2(p.x - ic.position.x - off.x, p.z - ic.position.z - off.y).length();
					if (d > r + _radius_at(ic, z)) {
						continue;
					}
					// Its momentum across the icicle: the body's mass, or a sphere of water's when it has none.
					const float mass = b.mass > 0.0f ? b.mass : 1000.0f * 4.0f / 3.0f * float(Math::PI) * spheres[s].w * spheres[s].w * spheres[s].w;
					const Vector3 vg = g.basis.xform(v).normalized() * speed;
					broke = _snap(i, z, mass * speed, 0.8f * vg) || broke;
				}
			}
		}
	}
	if (broke) {
		_build_mesh();
	}
}

void SnowIcicles3D::set_breakable(bool p_enabled) {
	breakable = p_enabled;
	if (is_inside_tree() && !Engine::get_singleton()->is_editor_hint()) {
		set_physics_process_internal(true);
	}
}

void SnowIcicles3D::_ensure_children() {
	if (!mesh_instance) {
		mesh_instance = memnew(MeshInstance3D);
		add_child(mesh_instance, false, INTERNAL_MODE_FRONT);
	}
	if (default_material.is_null()) {
		// Clear ice: light passes through and bends (n 1.31), reflecting 1.8% head-on (specular 0.335), its
		// ripples a normal map along the icicle.
		default_material.instantiate();
		default_material->set_albedo(Color(0.97f, 0.99f, 1.0f));
		// Smooth ice, but a fine frost and the ripples' own scatter: 0.1, not a mirror.
		default_material->set_roughness(0.1f);
		default_material->set_specular(0.335f);
		default_material->set_feature(BaseMaterial3D::FEATURE_TRANSMISSION, true);
		default_material->set_transmission(1.0f);
		default_material->set_transmission_thin_walled(false);
		default_material->set_transmission_ior(1.31f);
		// A solid about 4 cm across: raster refraction bends the view again where it leaves the far side, as
		// the path tracer does, instead of carrying on into the scene behind.
		default_material->set_transmission_thickness(0.04f);
		// Clear ice absorbs little over a few centimetres (its blue needs metres), so no absorption.
		// One ripple down its height (UV.y), its strength across (UV.x): column 0 smooth, the last a slope of 0.06
		// (a ripple about a tenth of a millimetre high on its 1 cm wavelength). Steeper, path traced refraction
		// breaks the ice into black and white bands.
		const int w = RIPPLE_COLUMNS, h = 32;
		Ref<Image> img = Image::create_empty(w, h, false, Image::FORMAT_RGB8);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const float s = RIPPLE_SLOPE * float(x) / (w - 1) * Math::cos(float(Math::TAU) * (y + 0.5f) / h);
				const Vector3 nrm = Vector3(0.0f, s, 1.0f).normalized();
				img->set_pixel(x, y, Color(nrm.x * 0.5f + 0.5f, nrm.y * 0.5f + 0.5f, nrm.z * 0.5f + 0.5f));
			}
		}
		img->generate_mipmaps();
		default_material->set_feature(BaseMaterial3D::FEATURE_NORMAL_MAPPING, true);
		default_material->set_texture(BaseMaterial3D::TEXTURE_NORMAL, ImageTexture::create_from_image(img));
	}
	if (default_core_material.is_null()) {
		// Cloudy ice: the inclusions scatter, so it is white and rough, and lets light through to its back
		// (backlight) as a frosted pane does. Opaque, so the clear ice around it refracts it in raster too.
		// The clear ice is a cylindrical lens round it: a ray entering at b from the axis bends to
		// asin(b/(nR)) and so passes the axis at R sin(asin(b/(nR))) = b/n. A core of radius c is hit by
		// every ray with b < n c, so it shows n = 1.31 times its width, whatever the clear ice's radius (the
		// path tracer traces this). Raster's transmission reads the screen almost straight through the middle,
		// so there the core is drawn at that apparent width (UV: the clear ice's radius there, and the core's);
		// the path tracer and shadow maps keep the real column.
		Ref<Shader> sh;
		sh.instantiate();
		sh->set_code(R"(shader_type spatial;
uniform vec3 albedo : source_color = vec3(0.72, 0.77, 0.82);
uniform vec3 backlight : source_color = vec3(0.6, 0.66, 0.72);
uniform float ior = 1.31;
void vertex() {
	float big_r = UV.x;
	float c = UV.y;
	vec2 o = NORMAL.xz;
	if (!IN_PATH_TRACER && !IN_SHADOW_PASS && c > 0.0 && big_r > c && dot(o, o) > 1.0e-8) {
		VERTEX.xz += normalize(o) * (min(ior * c, 0.95 * big_r) - c);
	}
}
void fragment() {
	ALBEDO = albedo;
	ROUGHNESS = 0.5;
	SPECULAR = 0.335;
	BACKLIGHT = backlight;
}
)");
		default_core_material.instantiate();
		default_core_material->set_shader(sh);
	}
}

void SnowIcicles3D::_build_mesh() {
	hit_runs_dirty = true;
	if (!is_inside_tree()) {
		return;
	}
	if (!debris_jobs.is_empty()) {
		mesh_deferred = true; // what broke off stays drawn till its pieces fall
		return;
	}
	mesh_deferred = false;
	_ensure_children();
	// Each icicle a cone from its root radius to the drop at its tip (Szilder and Lozowski 1994: near
	// conical), rounded at the tip, ten sides; UV.y counts ripples down it, UV.x goes round.
	constexpr int SIDES = 10;
	struct Surface {
		Vector<Vector3> verts;
		Vector<Vector3> normals;
		Vector<float> tangents;
		Vector<Vector2> uvs;
		Vector<int> indices;
	};
	// p_scale shrinks the radius, p_reach the length: the hazy core is a thinner cone that stops short of the tip.
	// p_phase shifts the ripples so neighbours' bands do not line up.
	auto add_cone = [](Surface &p_out, const Icicle &p_ic, float p_scale, float p_reach, float p_phase, bool p_ripples, float p_attach) {
		const float length = p_ic.length * p_reach;
		const bool blunt = p_ic.broken > 0.0f && p_reach >= 1.0f; // broken off: a flat end, not a point
		const float root = p_ic.radius * PROFILE_ROOT * p_scale;
		const float tip = TIP_RADIUS * p_scale;
		const float ripple_grown = CLAMP((p_ic.length - RIPPLE_START_LENGTH) / (RIPPLE_FULL_LENGTH - RIPPLE_START_LENGTH), 0.0f, 1.0f);
		const bool ripples = p_ripples && ripple_grown > 0.0f;
		// Rippled: four rings a wavelength, evenly; smooth: rings closer together toward the tip, where the 3/4 power
		// profile turns fastest.
		const int rings = ripples ? CLAMP(int(Math::ceil(length / (0.25f * RIPPLE_WAVELENGTH))), 2, 600) : CLAMP(int(Math::ceil(length / 0.03f)), 2, 40);
		const int base = p_out.verts.size();
		// Attached: one more ring above the root, a straight column at the root's radius up into the surface it
		// hangs from (the film's ice along the drip path), so the root's cap is buried there.
		const int extra = p_attach > 0.0f ? 1 : 0;
		const float column_top = p_attach + ATTACH_EMBED;
		for (int r = -extra; r <= rings; r++) {
			const float q = float(MAX(r, 0)) / rings;
			const float z = r < 0 ? -column_top : (ripples ? length * q : length * (1.0f - (1.0f - q) * (1.0f - q) * 0.5f - (1.0f - q) * 0.5f));
			// Its radius by the distance from the full icicle's tip (the core stops short, as before).
			const float lp = p_ic.length + p_ic.broken; // the profile's own length (past a blunt end)
			const float u = MIN(MAX(lp - z, 0.0f) / MAX(lp, 1e-4f), 1.0f);
			float rad = MAX(root * Math::pow(u, p_ic.power), tip);
			// The icicle's own irregularity (both the clear ice and its core, so the core stays inside).
			if (r >= 0 && rad > tip) {
				rad = MAX(rad * own_shape(p_ic.position, z, lp), tip);
			}
			if (!p_ripples && p_scale < 1.0f) {
				rad = MIN(rad, CORE_MAX_RADIUS); // the hazy core: a thin column
			}
			float slope = MIN(root * p_ic.power * Math::pow(MAX(u, 1e-3f), p_ic.power - 1.0f) / MAX(lp, 1e-4f), 3.0f);
			if ((!p_ripples && p_scale < 1.0f && rad >= CORE_MAX_RADIUS) || r < 0) {
				slope = 0.0f; // where the cap holds, the core is a straight column: its sides face out, not down
			}
			if (ripples) {
				// Full grown on long icicles, fading toward the tip (the newer ice), none at the root's cap. The
				// spacing wanders (a smooth noise added to the phase) and each wave has its own depth.
				const float tip_fade = Math::smoothstep(0.0f, RIPPLE_FADE_SHARE * p_ic.length, p_ic.length - z);
				const float w = z / RIPPLE_WAVELENGTH;
				const uint32_t seed_i = uint32_t(p_phase * 65536.0f);
				auto hv = [&](int p_i) { return float(hash_murmur3_one_32(uint32_t(p_i), seed_i) & 0xffff) / 65535.0f; };
				auto smooth = [&](float p_x, int p_salt) {
					const int i0 = int(Math::floor(p_x));
					const float t = p_x - i0;
					const float st = t * t * (3.0f - 2.0f * t);
					return Math::lerp(hv(i0 * 2 + p_salt), hv((i0 + 1) * 2 + p_salt), st);
				};
				const float wander = RIPPLE_JITTER * (2.0f * smooth(0.5f * w, 0) - 1.0f);
				const float depth = 0.5f + smooth(w, 1);
				const float amp = RIPPLE_AMPLITUDE * depth * ripple_grown * tip_fade * CLAMP(z / RIPPLE_TIP_FADE, 0.0f, 1.0f);
				const float k = float(Math::TAU) / RIPPLE_WAVELENGTH;
				const float ph = float(Math::TAU) * (w + wander + p_phase);
				rad += amp * Math::sin(ph);
				slope -= RIPPLE_NORMAL_SHARE * amp * k * Math::cos(ph);
			}
			if (r == rings && !blunt) {
				rad = 0.0f; // the rounded tip closes to a point below the drop
			}
			const float y = r == rings && !blunt ? z + tip : z;
			const Vector2 off = _axis_offset(p_ic.bend, y);
			const Vector3 centre = p_ic.position + Vector3(off.x, -y, off.y);
			for (int s = 0; s <= SIDES; s++) {
				const float a = float(Math::TAU) * s / SIDES;
				const Vector3 out(Math::cos(a), 0.0f, Math::sin(a));
				const float flute = r < 0 || (r == rings && !blunt) ? 1.0f : own_flute(p_ic.position, a);
				p_out.verts.push_back(centre + out * rad * flute);
				p_out.normals.push_back((out + Vector3(0.0f, -(rad > tip || ripples ? slope : 0.0f), 0.0f)).normalized());
				const Vector3 t(-Math::sin(a), 0.0f, Math::cos(a));
				p_out.tangents.push_back(t.x);
				p_out.tangents.push_back(t.y);
				p_out.tangents.push_back(t.z);
				p_out.tangents.push_back(1.0f);
				// The ripples are round the icicle, so UV.x picks their strength instead of going round.
				const float grown = ripples ? 0.0f : ripple_grown * CLAMP((p_ic.length - z) / RIPPLE_TIP_FADE, 0.0f, 1.0f);
				if (!p_ripples && p_scale < 1.0f) {
					// The core: the clear ice's radius here and its own, for raster's apparent width.
					p_out.uvs.push_back(Vector2(MAX(p_ic.radius * PROFILE_ROOT * Math::pow(u, p_ic.power), TIP_RADIUS), rad));
				} else {
					p_out.uvs.push_back(Vector2((grown * (RIPPLE_COLUMNS - 1) + 0.5f) / RIPPLE_COLUMNS, y / RIPPLE_WAVELENGTH + p_phase));
				}
			}
		}
		for (int r = 0; r < rings + extra; r++) {
			for (int s = 0; s < SIDES; s++) {
				const int a0 = base + r * (SIDES + 1) + s;
				const int a1 = a0 + 1;
				const int b0 = a0 + SIDES + 1;
				const int b1 = b0 + 1;
				// Clockwise seen from outside (Godot's front faces).
				p_out.indices.push_back(a0);
				p_out.indices.push_back(b0);
				p_out.indices.push_back(a1);
				p_out.indices.push_back(a1);
				p_out.indices.push_back(b0);
				p_out.indices.push_back(b1);
			}
		}
		if (blunt) {
			// Broken: a flat face across the break, facing down.
			const int last = base + (rings + extra) * (SIDES + 1);
			const Vector2 off = _axis_offset(p_ic.bend, length);
			const int f = p_out.verts.size();
			p_out.verts.push_back(p_ic.position + Vector3(off.x, -length, off.y));
			p_out.normals.push_back(Vector3(0, -1, 0));
			p_out.tangents.push_back(1.0f);
			p_out.tangents.push_back(0.0f);
			p_out.tangents.push_back(0.0f);
			p_out.tangents.push_back(1.0f);
			p_out.uvs.push_back(Vector2(0.5f / RIPPLE_COLUMNS, 0.0f));
			for (int k = 0; k <= SIDES; k++) {
				p_out.verts.push_back(p_out.verts[last + k]);
				p_out.normals.push_back(Vector3(0, -1, 0));
				p_out.tangents.push_back(1.0f);
				p_out.tangents.push_back(0.0f);
				p_out.tangents.push_back(0.0f);
				p_out.tangents.push_back(1.0f);
				p_out.uvs.push_back(Vector2(0.5f / RIPPLE_COLUMNS, 0.0f));
			}
			for (int k = 0; k < SIDES; k++) {
				p_out.indices.push_back(f);
				p_out.indices.push_back(f + 1 + k + 1);
				p_out.indices.push_back(f + 1 + k);
			}
		}
		// The root's cap, inside the eave (closes the ice for refraction).
		const int c = p_out.verts.size();
		p_out.verts.push_back(p_ic.position + Vector3(0.0f, extra ? column_top : 0.0f, 0.0f));
		p_out.normals.push_back(Vector3(0, 1, 0));
		p_out.tangents.push_back(1.0f);
		p_out.tangents.push_back(0.0f);
		p_out.tangents.push_back(0.0f);
		p_out.tangents.push_back(1.0f);
		p_out.uvs.push_back(Vector2(0.5f / RIPPLE_COLUMNS, 0.0f));
		for (int s = 0; s < SIDES; s++) {
			p_out.indices.push_back(c);
			p_out.indices.push_back(base + s);
			p_out.indices.push_back(base + s + 1);
		}
	};
	// The pendant drop on a dripping tip (Makkonen 1988: the tip grows round it): a water sphere the drop's size,
	// hanging just under the ice's point. Water bends light as ice does (n 1.33 against 1.31): the ice's material.
	auto add_drop = [](Surface &p_out, const Icicle &p_ic) {
		constexpr int LAT = 6, LON = 10;
		const float y = p_ic.length + 0.6f * TIP_RADIUS;
		const Vector2 off = _axis_offset(p_ic.bend, y);
		const Vector3 centre = p_ic.position + Vector3(off.x, -y, off.y);
		const int base = p_out.verts.size();
		for (int la = 0; la <= LAT; la++) {
			const float th = float(Math::PI) * la / LAT;
			for (int lo = 0; lo <= LON; lo++) {
				const float ph = float(Math::TAU) * lo / LON;
				const Vector3 n(Math::sin(th) * Math::cos(ph), Math::cos(th), Math::sin(th) * Math::sin(ph));
				p_out.verts.push_back(centre + n * TIP_RADIUS);
				p_out.normals.push_back(n);
				const Vector3 t(-Math::sin(ph), 0.0f, Math::cos(ph));
				p_out.tangents.push_back(t.x);
				p_out.tangents.push_back(t.y);
				p_out.tangents.push_back(t.z);
				p_out.tangents.push_back(1.0f);
				p_out.uvs.push_back(Vector2(0.5f / RIPPLE_COLUMNS, 0.0f));
			}
		}
		for (int la = 0; la < LAT; la++) {
			for (int lo = 0; lo < LON; lo++) {
				const int a0 = base + la * (LON + 1) + lo;
				const int a1 = a0 + 1;
				const int b0 = a0 + LON + 1;
				const int b1 = b0 + 1;
				// Clockwise seen from outside, as the cone's rings (top ring first, going round the same way).
				p_out.indices.push_back(a0);
				p_out.indices.push_back(b0);
				p_out.indices.push_back(a1);
				p_out.indices.push_back(a1);
				p_out.indices.push_back(b0);
				p_out.indices.push_back(b1);
			}
		}
	};
	// Curtains: where neighbours hang closer than the thinner one's radius, the film running down one wall bridges
	// to the other and freezes across the gap, and they grow as one sheet down to where they part (fused icicle
	// fringes along eaves; Chen and Morris 2013 saw neighbours join). A web of ice 0.6 of the thinner icicle thick,
	// from one wall's surface to the other's: never inside either (the path tracer takes every front face it meets
	// as air into ice, so ice drawn inside ice bends light twice and shows white), thinning to nothing where the
	// gap opens past the bridge. Where the walls themselves touch, they are the join.
	auto add_curtain = [](Surface &p_out, const Icicle &p_a, const Icicle &p_b) {
		float z_from, z_to;
		if (_curtain_span(p_a, p_b, z_from, z_to)) {
			_emit_web(p_a, p_b, z_from, z_to, true, Vector3(), p_out.verts, p_out.normals, p_out.tangents, p_out.uvs, p_out.indices);
		}
	};
	Surface ice;
	Surface core;
	int previous = -1;
	if (attach_dirty) {
		_gather_attach();
	}
	attach_heights.resize(icicles.size());
	for (int i = 0; i < icicles.size(); i++) {
		const Icicle &ic = icicles[i];
		attach_heights.write[i] = 0.0f;
		if (ic.length < 0.01f) {
			previous = -1;
			continue;
		}
		const float up = _attach_height(ic.position);
		attach_heights.write[i] = up;
		const float phase = float(hash_murmur3_one_32(uint32_t(i) + uint32_t(seed) * 7919u) & 0xffffu) / 65536.0f;
		add_cone(ice, ic, 1.0f, 1.0f, phase, true, up);
		if (hazy_core && ic.length > 0.05f) {
			add_cone(core, ic, CORE_RADIUS, CORE_REACH, phase, false, up);
		}
		if (ic.dripping) {
			add_drop(ice, ic);
		}
		if (curtains && previous >= 0) {
			add_curtain(ice, icicles[previous], ic);
		}
		previous = i;
	}
	Ref<ArrayMesh> mesh;
	for (int i = 0; i < 2; i++) {
		const Surface &sf = i == 0 ? ice : core;
		if (sf.indices.is_empty()) {
			continue;
		}
		if (mesh.is_null()) {
			mesh.instantiate();
		}
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = sf.verts;
		arrays[Mesh::ARRAY_NORMAL] = sf.normals;
		arrays[Mesh::ARRAY_TANGENT] = sf.tangents;
		arrays[Mesh::ARRAY_TEX_UV] = sf.uvs;
		arrays[Mesh::ARRAY_INDEX] = sf.indices;
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		Ref<Material> m = i == 0 ? (material.is_valid() ? material : Ref<Material>(default_material)) : (core_material.is_valid() ? core_material : Ref<Material>(default_core_material));
		mesh->surface_set_material(mesh->get_surface_count() - 1, m);
	}
	mesh_instance->set_mesh(mesh);
	// What a body can run into (_hit_step).
	drawn_bounds = AABB();
	bool any = false;
	for (const Icicle &ic : icicles) {
		if (ic.length < 0.01f) {
			continue;
		}
		const Vector2 off = _axis_offset(ic.bend, ic.length);
		AABB b(ic.position, Vector3());
		b.expand_to(ic.position + Vector3(off.x, -ic.length, off.y));
		b = b.grow(ic.radius * 1.5f);
		drawn_bounds = any ? drawn_bounds.merge(b) : b;
		any = true;
	}
}

void SnowIcicles3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			_build_mesh();
			if (!Engine::get_singleton()->is_editor_hint()) {
				set_process_internal(true);
				set_physics_process_internal(true); // hits (when breakable) and the debris's clock
			}
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			_finish_debris_jobs(false, true);
			_hit_step();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_finish_debris_jobs(true, false);
		} break;
		case NOTIFICATION_PREDELETE: {
			_finish_debris_jobs(true, false);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			// Grow with the snowpack's clock: each of its updates.
			const SnowCover3D *cover = SnowCover3D::get_active();
			if (cover && cover->get_update_count() != seen_update) {
				const bool first = seen_update == 0;
				seen_update = cover->get_update_count();
				if (!first) {
					advance(cover->get_last_step_hours());
				}
			}
		} break;
	}
}

void SnowIcicles3D::_gather_attach() {
	attach_tris.clear();
	attach_dirty = false;
	if (!is_inside_tree() || edge.is_empty()) {
		attach_dirty = !is_inside_tree();
		return;
	}
	Node *target = attach_path.is_empty() ? get_parent() : get_node_or_null(attach_path);
	if (target == nullptr) {
		return;
	}
	// Only what lies just above the edge: its box grown sideways and up by the reach.
	AABB box(edge[0], Vector3());
	for (int i = 1; i < edge.size(); i++) {
		box.expand_to(edge[i]);
	}
	box.position -= Vector3(0.3f, 0.05f, 0.3f);
	box.size += Vector3(0.6f, 0.05f + attach_reach, 0.6f);
	const Transform3D to_local = get_global_transform().affine_inverse();
	TypedArray<Node> found = target->find_children("*", "MeshInstance3D", true, false);
	if (MeshInstance3D *self_mi = Object::cast_to<MeshInstance3D>(target)) {
		found.push_back(self_mi);
	}
	for (int k = 0; k < found.size(); k++) {
		MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(found[k]);
		if (mi == nullptr || mi == mesh_instance || is_ancestor_of(mi) || mi->get_mesh().is_null() || !mi->is_visible_in_tree()) {
			continue;
		}
		const Transform3D xf = to_local * mi->get_global_transform();
		if (!(xf.xform(mi->get_mesh()->get_aabb())).intersects(box)) {
			continue;
		}
		const Vector<Face3> faces = mi->get_mesh()->get_faces();
		for (const Face3 &f : faces) {
			const Vector3 a = xf.xform(f.vertex[0]), b = xf.xform(f.vertex[1]), c = xf.xform(f.vertex[2]);
			AABB fb(a, Vector3());
			fb.expand_to(b);
			fb.expand_to(c);
			if (fb.intersects(box)) {
				attach_tris.push_back(a);
				attach_tris.push_back(b);
				attach_tris.push_back(c);
			}
		}
	}
}

float SnowIcicles3D::_attach_height(const Vector3 &p_root) const {
	// Straight up from just under the root (a surface at the root itself counts), either face: Moller and
	// Trumbore 1997 with the ray's direction fixed at +y.
	constexpr float START = 0.01f;
	const Vector3 o = p_root - Vector3(0.0f, START, 0.0f);
	float best = attach_reach + START;
	bool hit = false;
	for (uint32_t i = 0; i + 2 < attach_tris.size(); i += 3) {
		const Vector3 &a = attach_tris[i];
		const Vector3 e1 = attach_tris[i + 1] - a, e2 = attach_tris[i + 2] - a;
		const Vector3 pv(e2.z, 0.0f, -e2.x); // (0,1,0) x e2
		const float det = e1.dot(pv);
		if (Math::abs(det) < 1e-12f) {
			continue;
		}
		const Vector3 tv = o - a;
		const float uu = tv.dot(pv) / det;
		if (uu < 0.0f || uu > 1.0f) {
			continue;
		}
		const Vector3 qv = tv.cross(e1);
		const float vv = qv.y / det;
		if (vv < 0.0f || uu + vv > 1.0f) {
			continue;
		}
		const float t = e2.dot(qv) / det;
		if (t > 0.0f && t < best) {
			best = t;
			hit = true;
		}
	}
	return hit ? MAX(best - START, 0.0f) : 0.0f;
}

void SnowIcicles3D::set_attach_path(const NodePath &p_path) {
	attach_path = p_path;
	attach_dirty = true;
	_build_mesh();
}

void SnowIcicles3D::set_attach_reach(float p_reach) {
	attach_reach = MAX(p_reach, 0.0f);
	attach_dirty = true;
	_build_mesh();
}

float SnowIcicles3D::get_icicle_attach(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, attach_heights.size(), 0.0f);
	return attach_heights[p_index];
}

void SnowIcicles3D::set_edge(const PackedVector3Array &p_edge) {
	edge = p_edge;
	sites_dirty = true;
	attach_dirty = true;
	_place();
	_build_mesh();
}

void SnowIcicles3D::set_spacing(float p_spacing) {
	spacing = MAX(p_spacing, 0.02f);
	sites_dirty = true;
}

void SnowIcicles3D::set_catchment_length(float p_length) {
	catchment_length = MAX(p_length, 0.0f);
}

void SnowIcicles3D::set_heat_loss(float p_watts) {
	heat_loss = MAX(p_watts, 0.0f);
}

void SnowIcicles3D::set_max_length(float p_length) {
	max_length = MAX(p_length, 0.01f);
}

void SnowIcicles3D::set_seed(int p_seed) {
	seed = p_seed;
	sites_dirty = true;
}

void SnowIcicles3D::set_material(const Ref<Material> &p_material) {
	material = p_material;
	_build_mesh();
}

void SnowIcicles3D::set_core_material(const Ref<Material> &p_material) {
	core_material = p_material;
	_build_mesh();
}

void SnowIcicles3D::set_hazy_core(bool p_enabled) {
	hazy_core = p_enabled;
	_build_mesh();
}

void SnowIcicles3D::set_wind_direction(const Vector3 &p_direction) {
	wind_direction = Vector3(p_direction.x, 0.0f, p_direction.z);
}

void SnowIcicles3D::set_curtains(bool p_enabled) {
	curtains = p_enabled;
	_build_mesh();
}

void SnowIcicles3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_breakable", "enabled"), &SnowIcicles3D::set_breakable);
	ClassDB::bind_method(D_METHOD("get_breakable"), &SnowIcicles3D::get_breakable);
	ClassDB::bind_method(D_METHOD("set_supply_rate", "rate"), &SnowIcicles3D::set_supply_rate);
	ClassDB::bind_method(D_METHOD("get_supply_rate"), &SnowIcicles3D::get_supply_rate);
	ClassDB::bind_method(D_METHOD("strike", "position", "impulse"), &SnowIcicles3D::strike);
	ClassDB::bind_method(D_METHOD("sweep", "velocity"), &SnowIcicles3D::sweep);
	ClassDB::bind_static_method("SnowIcicles3D", D_METHOD("root_bending_stress", "force", "lever", "radius"), &SnowIcicles3D::root_bending_stress);
	ClassDB::bind_method(D_METHOD("get_snapped_count"), &SnowIcicles3D::get_snapped_count);
	ClassDB::bind_method(D_METHOD("get_thaw_fall_count"), &SnowIcicles3D::get_thaw_fall_count);
	ClassDB::bind_method(D_METHOD("get_debris_count"), &SnowIcicles3D::get_debris_count);
	ClassDB::bind_method(D_METHOD("get_debris_print_count"), &SnowIcicles3D::get_debris_print_count);
	ClassDB::bind_method(D_METHOD("get_debris_pending"), &SnowIcicles3D::get_debris_pending);
	ClassDB::bind_method(D_METHOD("get_hit_checks"), &SnowIcicles3D::get_hit_checks);
	ClassDB::bind_static_method("SnowIcicles3D", D_METHOD("impact_pit_depth", "diameter", "speed", "snow_density"), &SnowIcicles3D::impact_pit_depth);
	ClassDB::bind_method(D_METHOD("get_icicle_root_radius", "index"), &SnowIcicles3D::get_icicle_root_radius);
	ClassDB::bind_method(D_METHOD("get_icicle_sheet", "index"), &SnowIcicles3D::get_icicle_sheet);
	ClassDB::bind_method(D_METHOD("get_icicle_end_radius", "index"), &SnowIcicles3D::get_icicle_end_radius);
	ClassDB::bind_method(D_METHOD("grow", "hours", "celsius", "wind", "supply", "humidity"), &SnowIcicles3D::grow, DEFVAL(0.8f));
	ClassDB::bind_method(D_METHOD("advance", "hours"), &SnowIcicles3D::advance);
	ClassDB::bind_method(D_METHOD("clear"), &SnowIcicles3D::clear);
	ClassDB::bind_method(D_METHOD("get_icicle_count"), &SnowIcicles3D::get_icicle_count);
	ClassDB::bind_method(D_METHOD("get_icicle_length", "index"), &SnowIcicles3D::get_icicle_length);
	ClassDB::bind_method(D_METHOD("get_icicle_radius", "index"), &SnowIcicles3D::get_icicle_radius);
	ClassDB::bind_method(D_METHOD("get_icicle_position", "index"), &SnowIcicles3D::get_icicle_position);
	ClassDB::bind_method(D_METHOD("get_longest"), &SnowIcicles3D::get_longest);
	ClassDB::bind_method(D_METHOD("get_ice_mass"), &SnowIcicles3D::get_ice_mass);
	ClassDB::bind_method(D_METHOD("get_last_supply"), &SnowIcicles3D::get_last_supply);
	ClassDB::bind_method(D_METHOD("get_last_dripped"), &SnowIcicles3D::get_last_dripped);
	ClassDB::bind_static_method("SnowIcicles3D", D_METHOD("tip_growth_rate", "celsius", "wind", "humidity"), &SnowIcicles3D::tip_growth_rate, DEFVAL(0.8f));
	ClassDB::bind_static_method("SnowIcicles3D", D_METHOD("wall_growth_rate", "celsius", "wind", "radius", "length", "humidity"), &SnowIcicles3D::wall_growth_rate, DEFVAL(0.8f));
	ClassDB::bind_method(D_METHOD("set_edge", "edge"), &SnowIcicles3D::set_edge);
	ClassDB::bind_method(D_METHOD("get_edge"), &SnowIcicles3D::get_edge);
	ClassDB::bind_method(D_METHOD("set_spacing", "spacing"), &SnowIcicles3D::set_spacing);
	ClassDB::bind_method(D_METHOD("get_spacing"), &SnowIcicles3D::get_spacing);
	ClassDB::bind_method(D_METHOD("set_catchment_length", "length"), &SnowIcicles3D::set_catchment_length);
	ClassDB::bind_method(D_METHOD("get_catchment_length"), &SnowIcicles3D::get_catchment_length);
	ClassDB::bind_method(D_METHOD("set_heat_loss", "watts"), &SnowIcicles3D::set_heat_loss);
	ClassDB::bind_method(D_METHOD("get_heat_loss"), &SnowIcicles3D::get_heat_loss);
	ClassDB::bind_method(D_METHOD("set_max_length", "length"), &SnowIcicles3D::set_max_length);
	ClassDB::bind_method(D_METHOD("get_max_length"), &SnowIcicles3D::get_max_length);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &SnowIcicles3D::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &SnowIcicles3D::get_seed);
	ClassDB::bind_method(D_METHOD("set_material", "material"), &SnowIcicles3D::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &SnowIcicles3D::get_material);
	ClassDB::bind_method(D_METHOD("set_core_material", "material"), &SnowIcicles3D::set_core_material);
	ClassDB::bind_method(D_METHOD("get_core_material"), &SnowIcicles3D::get_core_material);
	ClassDB::bind_method(D_METHOD("set_hazy_core", "enabled"), &SnowIcicles3D::set_hazy_core);
	ClassDB::bind_method(D_METHOD("set_attach_path", "path"), &SnowIcicles3D::set_attach_path);
	ClassDB::bind_method(D_METHOD("get_attach_path"), &SnowIcicles3D::get_attach_path);
	ClassDB::bind_method(D_METHOD("set_attach_reach", "reach"), &SnowIcicles3D::set_attach_reach);
	ClassDB::bind_method(D_METHOD("get_attach_reach"), &SnowIcicles3D::get_attach_reach);
	ClassDB::bind_method(D_METHOD("get_icicle_attach", "index"), &SnowIcicles3D::get_icicle_attach);
	ClassDB::bind_method(D_METHOD("get_hazy_core"), &SnowIcicles3D::get_hazy_core);
	ClassDB::bind_method(D_METHOD("set_wind_direction", "direction"), &SnowIcicles3D::set_wind_direction);
	ClassDB::bind_method(D_METHOD("get_wind_direction"), &SnowIcicles3D::get_wind_direction);
	ClassDB::bind_method(D_METHOD("set_curtains", "enabled"), &SnowIcicles3D::set_curtains);
	ClassDB::bind_method(D_METHOD("get_curtains"), &SnowIcicles3D::get_curtains);
	ClassDB::bind_method(D_METHOD("get_icicle_offset", "index", "depth"), &SnowIcicles3D::get_icicle_offset);
	ClassDB::bind_method(D_METHOD("is_icicle_dripping", "index"), &SnowIcicles3D::is_icicle_dripping);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "edge"), "set_edge", "get_edge");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spacing", PROPERTY_HINT_RANGE, "0.02,2,0.01,suffix:m"), "set_spacing", "get_spacing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "catchment_length", PROPERTY_HINT_RANGE, "0,50,0.1,suffix:m"), "set_catchment_length", "get_catchment_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "heat_loss", PROPERTY_HINT_RANGE, "0,200,0.1,suffix:W/m²"), "set_heat_loss", "get_heat_loss");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_length", PROPERTY_HINT_RANGE, "0.01,10,0.01,suffix:m"), "set_max_length", "get_max_length");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, "BaseMaterial3D,ShaderMaterial"), "set_material", "get_material");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hazy_core"), "set_hazy_core", "get_hazy_core");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "attach_path"), "set_attach_path", "get_attach_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attach_reach", PROPERTY_HINT_RANGE, "0,2,0.01,suffix:m"), "set_attach_reach", "get_attach_reach");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "wind_direction"), "set_wind_direction", "get_wind_direction");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "curtains"), "set_curtains", "get_curtains");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "breakable"), "set_breakable", "get_breakable");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "supply_rate", PROPERTY_HINT_RANGE, "-1,10,0.001,or_greater,suffix:kg/(m h)"), "set_supply_rate", "get_supply_rate");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "core_material", PROPERTY_HINT_RESOURCE_TYPE, "BaseMaterial3D,ShaderMaterial"), "set_core_material", "get_core_material");
}
