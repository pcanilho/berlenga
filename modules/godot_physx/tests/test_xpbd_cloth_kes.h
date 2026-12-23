/**************************************************************************/
/*  test_xpbd_cloth_kes.h                                                 */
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

#include "../cloth/xpbd_cloth_solver.h"

#include "core/string/print_string.h"
#include "tests/test_macros.h"

// Measures what PhysXCloth3D's 0..1 weights mean as fabric: the same tests a textile lab runs, on a strip
// of the CPU cloth at the node's own substeps and frame rate, reported in Kawabata (KES-FB) units.
//
// - Bending: ASTM D1388 cantilever. A strip held flat droops under its own weight; Peirce's (1930)
//   relation gives the bending length c = O * (cos(theta / 2) / (8 tan(theta)))^(1/3) from the overhang O
//   and the chord angle theta, and the flexural rigidity G = w * c^3 (w = weight per area). KES B is
//   that rigidity in gf.cm^2/cm.
// - Shear: a square sheet held along its top edge, its own weight turned in plane. The shear force across
//   a cut at depth y is w * (a - y) per metre of cut, so the bottom edge moves u = w * a^2 / (2 * Gs),
//   which gives the in-plane shear rigidity Gs (N/m per rad). KES G is it in gf/cm/deg.
// - Tension: a strip hung by its top edge with its weight scaled up; the tension at depth y is
//   w * (l - y) per metre of width, so it stretches by w * l^2 / (2 * E). KES EMT is the strain at
//   500 gf/cm, here from the linear modulus E (N/m).
//
// PhysXCloth3D bends by Bergou's isometric model at its bend_stiffness's rigidity and holds its stretch with
// long-range attachments, so bending is set in fabric units and a hung strip stays inside woven EMT. Shear
// stays one constraint pass a substep (well under woven G) until per-fabric data asks for more.

namespace TestXPBDClothKES {

static constexpr float KES_GRAVITY = 9.80665f;
static constexpr float GF = 9.80665e-3f; // N per gram-force
static constexpr float FRAME_DT = 1.0f / 60.0f;
static constexpr int SUBSTEPS = 12; // PhysXCloth3D's default
static constexpr float PI_F = 3.14159265f;

struct ClothWeights {
	float stretch = 0.9f; // PhysXCloth3D defaults
	float shear = 0.4f;
	float bend = 0.4f;
	float density = 0.2f; // kg/m^2
	int substeps = SUBSTEPS;
};

static void _setup(XPBDClothSolver &r_solver, const ClothWeights &p_w) {
	r_solver.settings.substeps = p_w.substeps;
	r_solver.settings.stretch_compliance = XPBDClothSolver::stiffness_to_compliance(p_w.stretch, XPBDClothSolver::STRETCH_COMPLIANCE_MAX);
	r_solver.settings.shear_compliance = XPBDClothSolver::stiffness_to_compliance(p_w.shear, XPBDClothSolver::SHEAR_COMPLIANCE_MAX);
	r_solver.settings.bend_model = XPBDClothSolver::BEND_ISOMETRIC; // as PhysXCloth3D sets it
	r_solver.settings.bend_rigidity = XPBDClothSolver::bend_stiffness_to_rigidity(p_w.bend);
	r_solver.settings.long_range_attachments = true;
	r_solver.settings.density = p_w.density;
	r_solver.settings.damping = 2.0f; // settles faster; damping does not move the rest shape
	r_solver.settings.drag = 0.0f;
	r_solver.settings.lift = 0.0f;
}

static void _settle(XPBDClothSolver &r_solver, const Vector3 &p_gravity, float p_seconds) {
	const int frames = (int)(p_seconds / FRAME_DT);
	for (int f = 0; f < frames; f++) {
		r_solver.step(FRAME_DT, p_gravity, Vector3());
	}
}

// ASTM D1388 / Peirce at one overhang. Returns the bending length c (m); r_theta is the chord angle in degrees.
static float _cantilever(const ClothWeights &p_w, float p_spacing, float p_overhang, float *r_theta) {
	const int segs = MAX((int)Math::round(p_overhang / p_spacing), 2);
	const int cols = 5;
	const int rows = segs + 2; // rows 0 and 1 are the clamp, so the strip leaves it flat
	XPBDClothSolver solver;
	_setup(solver, p_w);
	solver.build_grid(cols, rows, Vector2(p_spacing * (cols - 1), p_spacing * (rows - 1)));
	// The grid's rows run down local -Y; lay them along world +X, flat, the width along Z.
	solver.reset(Transform3D(Basis(Vector3(0, 0, 1), Vector3(-1, 0, 0), Vector3(0, -1, 0)), Vector3()));
	for (int x = 0; x < cols; x++) {
		solver.set_pinned(x, true);
		solver.set_pinned(cols + x, true);
	}
	_settle(solver, Vector3(0, -KES_GRAVITY, 0), 8.0f);

	const LocalVector<Vector3> &p = solver.get_positions();
	Vector3 edge;
	Vector3 tip;
	for (int x = 0; x < cols; x++) {
		edge += p[cols + x];
		tip += p[(rows - 1) * cols + x];
	}
	const Vector3 d = (tip - edge) / (float)cols;
	const float theta = Math::atan2(-d.y, MAX(d.x, 1.0e-6f));
	*r_theta = Math::rad_to_deg(theta);
	return p_spacing * segs * Math::pow(Math::cos(0.5f * theta) / (8.0f * MAX(Math::tan(theta), 1.0e-6f)), 1.0f / 3.0f);
}

// ASTM D1388: the overhang is moved until the tip hangs 41.5 degrees below the clamp, where c is half of it
// (Peirce's relation holds best there). Returns KES B in gf.cm^2/cm; r_theta the final chord angle in degrees.
static float measure_bending(const ClothWeights &p_w, float p_spacing, float *r_theta = nullptr) {
	float overhang = 0.1f;
	float theta = 0.0f;
	float c = 0.0f;
	for (int i = 0; i < 4; i++) {
		c = _cantilever(p_w, p_spacing, overhang, &theta);
		overhang = CLAMP(2.0f * c, 2.0f * p_spacing, 0.4f);
	}
	if (r_theta) {
		*r_theta = theta;
	}
	const float g = p_w.density * KES_GRAVITY * c * c * c; // N.m per m of width
	return g / (GF * 1.0e-2f); // N.m/m -> gf.cm^2/cm (1 gf.cm^2/cm = GF * 1e-4 m^2 / 1e-2 m)
}

// In-plane shear rigidity. Returns KES G in gf/cm/deg.
static float measure_shear(const ClothWeights &p_w, float p_spacing, float p_side) {
	const int n = MAX((int)Math::round(p_side / p_spacing), 2) + 1;
	const float a = p_spacing * (n - 1);
	float accel = KES_GRAVITY;
	float gs = 0.0f;
	// Twice: the second load is scaled so the sheet shears about 2 degrees, the range KES G is read over.
	for (int pass = 0; pass < 2; pass++) {
		XPBDClothSolver solver;
		_setup(solver, p_w);
		solver.build_grid(n, n, Vector2(a, a));
		solver.reset(Transform3D());
		for (int x = 0; x < n; x++) {
			solver.set_pinned(x, true);
		}
		float rest_x = 0.0f;
		for (int x = 0; x < n; x++) {
			rest_x += solver.get_positions()[(n - 1) * n + x].x;
		}
		_settle(solver, Vector3(accel, 0, 0), 8.0f);
		const LocalVector<Vector3> &p = solver.get_positions();
		float u = -rest_x;
		for (int x = 0; x < n; x++) {
			u += p[(n - 1) * n + x].x;
		}
		u = MAX(u / (float)n, 1.0e-9f);
		gs = p_w.density * accel * a * a / (2.0f * u);
		accel *= CLAMP(a * Math::tan(Math::deg_to_rad(2.0f)) / u, 0.01f, 100.0f);
	}
	return gs * (PI_F / 180.0f) / (GF * 100.0f); // N/m/rad -> gf/cm/deg
}

// Linear tensile modulus E (N/m). Returns KES EMT (%), the strain at 500 gf/cm if it stayed linear.
static float measure_emt(const ClothWeights &p_w, float p_spacing, float p_length, float *r_modulus = nullptr) {
	const int rows = MAX((int)Math::round(p_length / p_spacing), 2) + 1;
	const int cols = 6;
	const float l = p_spacing * (rows - 1);
	XPBDClothSolver solver;
	_setup(solver, p_w);
	solver.build_grid(cols, rows, Vector2(p_spacing * (cols - 1), l));
	solver.reset(Transform3D());
	for (int x = 0; x < cols; x++) {
		solver.set_pinned(x, true);
	}
	// Load it so the top carries about a fifth of the KES 500 gf/cm.
	const float tension = 0.2f * 500.0f * GF * 100.0f; // N/m
	const float accel = tension / (p_w.density * l);
	_settle(solver, Vector3(0, -accel, 0), 8.0f);
	const LocalVector<Vector3> &p = solver.get_positions();
	float bottom = 0.0f;
	for (int x = 0; x < cols; x++) {
		bottom += p[(rows - 1) * cols + x].y;
	}
	const float stretch = MAX(0.5f * l - bottom / (float)cols - l, 1.0e-9f);
	const float e = p_w.density * accel * l * l / (2.0f * stretch);
	if (r_modulus) {
		*r_modulus = e;
	}
	return 100.0f * (500.0f * GF * 100.0f) / e;
}

// The bend_stiffness for a measured KES B (gf.cm^2/cm): the inverse of bend_stiffness_to_rigidity.
static float bend_stiffness_for(float p_b) {
	return CLAMP(Math::log(p_b / 0.01f) / Math::log(1000.0f), 0.0f, 1.0f);
}

TEST_CASE("[Modules][PhysX] Cloth weights in KES units: report and fit") {
	const ClothWeights def;
	float theta = 0.0f;
	const float b = measure_bending(def, 0.005f, &theta);
	const float g = measure_shear(def, 0.01f, 0.2f);
	float e = 0.0f;
	const float emt = measure_emt(def, 0.01f, 0.2f, &e);
	print_line(vformat("Default PhysXCloth3D (stretch %.2f, shear %.2f, bend %.2f, %.2f kg/m^2, 0.5 cm mesh): B %.4f gf.cm^2/cm (chord %.1f deg), G %.3f gf/cm/deg, EMT %.2f %% (E %.0f N/m)",
			def.stretch, def.shear, def.bend, def.density, b, theta, g, emt, e)
					);
	CHECK(b > 0.0f);
	CHECK(g > 0.0f);
	CHECK(emt > 0.0f);

	// The cantilever reads back the rigidity it was given, and bend_stiffness_for inverts the mapping, so a fabric's
	// measured B goes straight in. It reads back 0.4 to 0.8 of it: the same strips solved exactly as linear plates
	// with this discrete energy (Bergou's, normalised on a bent sheet) give 0.5 to 0.8, the discretisation of a
	// cantilever only a few segments long, and the finest meshes of the stiffest fabric need more than MAX_SUBSTEPS.
	for (float b_target : { 0.05f, 0.16f, 0.5f }) {
		for (float h : { 0.0025f, 0.005f, 0.01f }) {
			ClothWeights w = def;
			w.bend = bend_stiffness_for(b_target);
			float th = 0.0f;
			const float bb = measure_bending(w, h, &th);
			print_line(vformat("target B %.3f (bend %.3f), %.2f cm mesh: measured B %.4f gf.cm^2/cm (%.2f of it, chord %.1f deg)", b_target, w.bend, h * 100.0f, bb, bb / b_target, th));
			CHECK_MESSAGE((bb / b_target > 0.35f && bb / b_target < 1.1f), "B ", bb, " for target ", b_target, " at ", h * 100.0f, " cm");
		}
	}

	// Shear and stretch: what the solver gives, reported (no measured per-fabric values yet).
	for (float shear : { 0.0f, 0.4f, 1.0f }) {
		ClothWeights w = def;
		w.shear = shear;
		print_line(vformat("shear %.2f: G %.3f gf/cm/deg", shear, measure_shear(w, 0.01f, 0.2f)));
	}
	for (int sub : { 12, 48 }) {
		for (float density : { 0.1f, 0.48f }) {
			ClothWeights w = def;
			w.substeps = sub;
			w.density = density;
			float ee = 0.0f;
			const float m = measure_emt(w, 0.01f, 0.2f, &ee);
			print_line(vformat("%d substeps, %.2f kg/m^2: EMT %.2f %% (E %.0f N/m), G %.3f gf/cm/deg", sub, density, m, ee, measure_shear(w, 0.01f, 0.2f)));
		}
	}

	// Woven fabric stretches about 3 to 10 % at 500 gf/cm (KES EMT); with the attachments a hung strip holds within
	// that, where one constraint pass per substep alone let it stretch past 1000 %.
	CHECK_MESSAGE(emt < 10.0f, "EMT ", emt);
}

} // namespace TestXPBDClothKES
