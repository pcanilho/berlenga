/**************************************************************************/
/*  plant_bamboo.cpp                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                      https://berlenga.canilho.net                      */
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

// Running bamboo (docs/ideas/vegetation.md, "Bamboo meadow exercise"): Phyllostachys culms with their nodes, the
// groove above each branch and the paired branches carrying fans of lanceolate leaves. Measurements from GrassBase
// (Phyllostachys: culms semiterete, nodes mostly swollen with a distinct supra-nodal ridge, branch complement two with
// one dominant, blades lanceolate on a short petiole-like base) and POWO (P. edulis: internodes 35 to 50 cm, blades 8
// to 10 cm by 8 to 10 mm, with cross veins).

#include "plant_generator.h"
#include "plant_parts.h"
#include "plant_species.h"
#include "tree_generator.h"

#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/surface_tool.h"

namespace {
Basis bam_frame(const Vector3 &p_forward, const Vector3 &p_up_hint) {
	const Vector3 z = p_forward.normalized();
	Vector3 x = p_up_hint.cross(z);
	if (x.length_squared() < 1e-8f) {
		x = Vector3(1, 0, 0).cross(z);
		if (x.length_squared() < 1e-8f) {
			x = Vector3(0, 0, 1).cross(z);
		}
	}
	x.normalize();
	return Basis(x, z.cross(x).normalized(), z);
}
} // namespace

// A culm as one tube through its rings: each ring's frame (z along the culm) and shape (x radius, y the groove's
// depth as a share of the radius, z the groove's angle in the ring's xy plane). The groove (sulcus) flattens the side
// over a bud: the radius falls by depth * cos^2 of the angle from it, over the half facing it.
void PlantGenerator::_add_culm(const LocalVector<Transform3D> &p_rings, const LocalVector<Vector3> &p_shape, int p_sides, float p_height) {
	Builder &b = builders[SURFACE_STEM];
	_begin_organ(p_rings[0].origin);
	const int sides = MAX(p_sides, 3);
	const int first = b.verts.size();
	Builder::Tube tube; // Its distance levels: _feature_lods().
	tube.first_vertex = first;
	tube.rings = p_rings.size();
	tube.sides = sides;
	tube.first_index = b.indices.size();
	const float h = MAX(p_height, 0.01f);
	float run = 0.0f;
	// The culm's age, 1 to 10 years, as the moso foresters' key (Zhang et al. 2018, PLoS ONE 13:e0193024): 1-2 dark
	// green with white powder under the sheath, 3-4 green with grey powder, 5-6 yellowish green, 7-8 greenish yellow
	// with wax, 9-10 bronze. Stands are cut at 6 to 8 years, so few reach bronze.
	const float draw_1 = _rand(0.0f, 1.0f);
	const float draw_2 = _rand(0.6f, 1.0f);
	const float age = draw_1 * draw_2;
	static const Color age_key[5] = { Color(0.42f, 0.56f, 0.36f), Color(0.5f, 0.62f, 0.38f), Color(0.6f, 0.66f, 0.36f), Color(0.68f, 0.68f, 0.34f), Color(0.7f, 0.58f, 0.32f) };
	const float ak = CLAMP(age, 0.0f, 0.999f) * 4.0f;
	const Color tint = age_key[int(ak)].lerp(age_key[MIN(int(ak) + 1, 4)], ak - int(ak));
	for (uint32_t i = 0; i < p_rings.size(); i++) {
		if (i > 0) {
			run += p_rings[i].origin.distance_to(p_rings[i - 1].origin);
		}
		const Basis &f = p_rings[i].basis;
		const Vector3 &sh = p_shape[i];
		const float wind = CLAMP(p_rings[i].origin.y / h, 0.0f, 1.0f);
		for (int s = 0; s < sides; s++) {
			const float a = s * Math::TAU / sides;
			const float c = Math::cos(a - sh.z);
			const float r = sh.x * (1.0f - sh.y * (c > 0.0f ? c * c : 0.0f));
			b.verts.push_back(p_rings[i].origin + (f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a)) * r);
			b.uvs.push_back(Vector2(float(s) / sides, run));
			b.uv2s.push_back(Vector2(wind, 0.0f));
			// The node's crease shaded a little, the culm's foot by the grove.
			const bool ridge = sh.x > p_shape[MIN(i + 1, p_rings.size() - 1u)].x * 1.04f;
			const float ao = (0.72f + 0.28f * MIN(wind * 4.0f, 1.0f)) * (ridge ? 0.82f : 1.0f);
			// Older culms grey with lichen in patches, most near the foot.
			const float n = Math::sin(a * 2.0f + run * 3.1f + age * 17.0f) * Math::sin(a * 3.0f - run * 4.7f + age * 5.0f);
			const float lichen = CLAMP((n - 0.35f) * 3.0f, 0.0f, 1.0f) * age * (1.0f - 0.6f * wind);
			const Color cc = tint.lerp(Color(0.95f, 0.93f, 0.95f), lichen);
			b.colors.push_back(Color(cc.r * ao, cc.g * ao, cc.b * ao));
		}
	}
	for (uint32_t i = 0; i + 1 < p_rings.size(); i++) {
		for (int s = 0; s < sides; s++) {
			const int a = first + i * sides + s;
			const int c = first + i * sides + (s + 1) % sides;
			b.indices.append_array(PackedInt32Array({ a, c, a + sides, c, c + sides, a + sides }));
		}
	}
	tube.index_count = b.indices.size() - tube.first_index;
	b.tubes.push_back(tube);
	_tag_organ(b);
	plant_height = MAX(plant_height, p_rings[p_rings.size() - 1].origin.y);
}

// A fan of leaves at a branchlet's tip (_build_bamboo).
void PlantGenerator::_bamboo_leaf_fan(const Transform3D &p_tip, const Vector3 &p_out, float p_size, int p_min, int p_max) {
	// The leaf: lanceolate with a short petiole-like base, held out and drooping (Flora of China, P. edulis: blades 4 to 11 by 0.5 to 1.2 cm).
	Leaf lf;
	lf.shape = LEAF_LANCEOLATE;
	lf.petiole = 0.06f;
	lf.fold = 0.25f;
	lf.segments = 2;
	// "Leaves 2-4 per ultimate branch", blades "small, thin, 4-11 x 0.5-1.2 cm" (Flora of China, P. edulis), set
	// two-ranked near its tip. Held near level: moso leaf angles are planophile (Wu et al. 2019, Forests 10:686,
	// 312 inclinations a crown, the share falling as the blade steepens), so the crown reads as layered sprays.
	const int n = int(_rand(float(p_min), float(p_max) + 0.99f));
	const Vector3 side = p_out.cross(Vector3(0, 1, 0)).normalized();
	for (int k = 0; k < n; k++) {
		const float spread = (n > 1 ? (float(k) / (n - 1) - 0.5f) : 0.0f) * _rand(1.2f, 1.9f);
		const Vector3 d = (p_out * Math::cos(spread) + side * Math::sin(spread) + Vector3(0, _rand(-0.3f, 0.1f), 0)).normalized();
		Leaf l = lf;
		l.length = _rand(0.04f, 0.11f) * p_size;
		l.width = CLAMP(l.length * _rand(0.1f, 0.14f), 0.005f, 0.012f);
		l.bend = _rand(0.4f, 1.0f);
		l.twist = _rand(-0.5f, 0.5f);
		_add_leaf(SURFACE_LEAF, Transform3D(bam_frame(d, Vector3(0, 1, 0)), p_tip.origin), l, 0.85f);
	}
}

// One twig of a branch (_build_bamboo): its stem, the fan at its tip, ultimate branchlets in pairs along it and a fork
// half way with its own fan. p_tb is the twig's base frame (forward = p_td), p_side the side its pairs leave by, p_u
// the branch's place in the crown (0 at its foot, 1 at the top), p_out the fallback direction for a vertical tip.
void PlantGenerator::_bamboo_twig(const Transform3D &tb, const Vector3 &td, const Vector3 &side, float tl, float u, const Vector3 &out, const Vector3 &p_branch_y) {
	auto leaf_fan = [&](const Transform3D &p_tip, const Vector3 &p_out, float p_size, int p_min = 2, int p_max = 4) {
		_bamboo_leaf_fan(p_tip, p_out, p_size, p_min, p_max);
	};
	const Transform3D tip = _add_stem(tb, tl, 0.0012f, 0.0006f, 0.3f, 2, 0.6f);
	Vector3 fo = tip.basis.get_column(2);
	fo.y *= 0.3f;
	leaf_fan(tip, fo.length_squared() > 1e-6f ? fo.normalized() : out, 1.0f - 0.2f * u);
	// Ultimate branchlets along the twig, alternating sides every 2 to 3 cm, each with its own 2 to 4
	// leaves. A culm's crown carries the leaf area moso crowns were measured to hold: LA = 6.0 H - 41 m2 (29
	// crowns felled and scanned, Wu et al. 2019, Forests 10:686; 7 to 74 m2), some 20 to 35 m2 at 10 to 13 m.
	const int ult = MAX(1, int(tl / _rand(0.02f, 0.03f)));
	for (int q = 1; q <= ult; q++) {
		const float qa = float(q) / (ult + 1);
		// A pair at each node of the twig, one each side.
		for (int sd = -1; sd <= 1; sd += 2) {
			Vector3 qo = (td + side * (0.9f * sd) + Vector3(0, _rand(-0.6f, 0.1f), 0));
			qo.y *= 0.3f;
			leaf_fan(Transform3D(tb.basis, tb.origin + td * tl * qa), qo.length_squared() > 1e-6f ? qo.normalized() : out, 1.0f);
		}
	}
	if (tl > 0.08f && rng.randf() < 0.75f) {
		// A fork half way along with its own fan.
		const Transform3D mid(tb.basis, tb.origin + td * tl * 0.5f);
		const float draw_1 = _rand(-0.3f, 0.2f);
		const float draw_2 = _rand(-0.8f, 0.8f);
		const Vector3 fd = (td + p_branch_y * draw_2 + Vector3(0, draw_1, 0)).normalized();
		const Transform3D ftip = _add_stem(Transform3D(bam_frame(fd, Vector3(0, 1, 0)), mid.origin), tl * 0.5f, 0.0008f, 0.0005f, 0.3f, 1, 0.7f);
		Vector3 ffo = fd;
		ffo.y *= 0.3f;
		leaf_fan(ftip, ffo.length_squared() > 1e-6f ? ffo.normalized() : out, 0.9f);
	}
}

void PlantGenerator::_build_bamboo() {
	// One culm a plant: a running bamboo's culms rise singly from the rhizome, so the grove is the field's pattern.
	// Moso (P. edulis): culms to 20 m and more (Flora of China); managed stands measure a mean breast-height diameter of
	// 8.4 to 10.1 cm, sd 1.6 (Zhang et al. 2018, PLoS ONE 13:e0193024, four sites). No measured height-diameter law was
	// found. The base a little
	// thicker than at breast height ("basal ones gradually shortened and thickened toward base", FoC).
	// At Anji (Zhejiang) the stand measures DBH 9.3 cm (6.9 to 11.3) under a canopy about 11 m high (Xu et al. 2018,
	// Ann. For. Sci. 75:33): 9 to 13 m here, the thicker culms the taller.
	const float height = _rand(9.0f, 13.0f);
	const float dbh = Math::lerp(0.069f, 0.113f, (height - 9.0f) / 4.0f) * _rand(0.93f, 1.07f);
	const float r0 = 0.5f * dbh * 1.08f;
	// Internodes "to 40 cm or more" (FoC): short at the foot, longest in the middle, shorter again to the top, about
	// 0.3 m on average.
	const int nodes = int(height / _rand(0.28f, 0.34f));
	LocalVector<float> len;
	float sum = 0.0f;
	for (int i = 0; i < nodes; i++) {
		const float t = (i + 0.5f) / nodes;
		const float l = 0.12f + Math::pow(MAX(Math::sin(float(Math::PI) * MIN(t * 1.15f, 1.0f)), 0.0f), 0.7f);
		len.push_back(l);
		sum += l;
	}
	// The axis: upright, leaning a little from its rhizome, then arching over in its upper third under the weight
	// of its leaves (the nodding top of a Phyllostachys culm).
	const float lean_az = _rand(0.0f, Math::TAU);
	const Vector3 lean_dir(Math::cos(lean_az), 0.0f, Math::sin(lean_az));
	const float lean = _rand(0.02f, 0.09f);
	const float arch = _rand(0.45f, 0.95f);
	// Phyllostachys: no branches on the lower culm, two dominant branches at the nodes above (genus description,
	// Botany Brisbane after Flora of Australia / GrassBase). Where the crown starts is the measured moso height to
	// crown base (Zhou et al. 2023, Front. Plant Sci. 14:1095126, Eq. 14, 1374 culms at Yixing, Jiangsu):
	// HCB = H / (1 + exp(0.8407 - 0.07922 DBH - 0.0020 BAL - 0.3440 CD)), DBH in cm, here at the sample's mean
	// competition (BAL 23.44 m2/ha) and canopy density (CD 0.65); a stand edge (BAL 0) moves it under 0.15 m. The
	// culms scatter about it by the fit's RMSE, 1.13 m, kept within the measured 1.4 to 14.3 m.
	const float hcb_mean = height / (1.0f + Math::exp(0.8407f - 0.07922f * dbh * 100.0f - 0.002f * 23.44f - 0.344f * 0.65f));
	const float hcb = CLAMP(hcb_mean + 1.1285f * _gauss(), 1.4f, MIN(14.3f, 0.8f * height));
	const float model_from = hcb / height;
	// make_bamboo(crown_base): a stand's crowns set higher, as a fraction of the culm, with the fit's scatter (still
	// within the measured 1.4 to 14.3 m; Fan et al. 2023, Front. Plant Sci. 14:1139448, Table 2: HCB 6.75 m, sd 1.89,
	// under culms 11.9 m, so 0.57 of the height on average and about 0.73 one sd above it).
	const float crown_base = has_meta("bamboo_crown_base") ? float(get_meta("bamboo_crown_base")) : 0.0f;
	const float branch_from = crown_base > 0.0f ? CLAMP(crown_base + 1.1285f * _gauss() / height, 1.4f / height, MIN(14.3f / height, 0.85f)) : model_from;
	// The leaves the crown holds stay the measured leaf area (LA = 6.0 H - 41 m2, Wu et al. 2019; below): a shorter
	// crown carries its branchlets closer.
	const float la_gain = CLAMP((1.0f - model_from) / MAX(1.0f - branch_from, 0.1f), 1.0f, 2.5f);
	auto axis_at = [&](float p_t) {
		const float bend = lean + arch * Math::pow(MAX(p_t - 0.55f, 0.0f) / 0.45f, 2.0f);
		return (Vector3(0, 1, 0) * Math::cos(bend) + lean_dir * Math::sin(bend)).normalized();
	};
	LocalVector<Transform3D> rings;
	LocalVector<Vector3> shape;
	LocalVector<Transform3D> node_frames;
	Vector3 p(0, -0.05f, 0);
	float s = 0.0f;
	const float bud0 = _rand(0.0f, Math::TAU);
	auto push_ring = [&](float p_ds, float p_rmul, float p_groove, float p_groove_az) {
		// Walk p_ds along the axis, then add a ring.
		const int steps = MAX(1, int(Math::ceil(p_ds / 0.25f)));
		for (int k = 0; k < steps; k++) {
			p += axis_at(s / height) * (p_ds / steps);
			s += p_ds / steps;
		}
		const float t = s / height;
		const float r = r0 * (1.0f - 0.6f * Math::pow(t, 1.4f)) * p_rmul;
		rings.push_back(Transform3D(bam_frame(axis_at(t), lean_dir), p));
		shape.push_back(Vector3(MAX(r, 0.0012f), p_groove, p_groove_az));
	};
	push_ring(0.0f, 1.0f, 0.0f, 0.0f);
	for (int i = 0; i < nodes; i++) {
		const float l = len[i] / sum * height;
		const float t = s / height;
		// The bud (and the branch it grows) alternates side to side node by node; the groove runs up the internode
		// above it, deep where branches stand, faint below.
		const float az = bud0 + i * Math::PI + _rand(-0.2f, 0.2f);
		const float groove = t > branch_from - 0.08f ? _rand(0.16f, 0.24f) : 0.07f;
		// The node: the sheath scar, the swollen ridge just above it, back to the culm's own girth over a few cm.
		push_ring(MIN(0.004f, l * 0.05f), 1.07f, groove * 0.3f, az);
		push_ring(MIN(0.012f, l * 0.08f), 1.04f, groove * 0.6f, az);
		push_ring(MIN(0.03f, l * 0.15f), 1.0f, groove, az);
		const float rest = l - MIN(0.004f, l * 0.05f) - MIN(0.012f, l * 0.08f) - MIN(0.03f, l * 0.15f) - MIN(0.006f, l * 0.05f);
		push_ring(rest * 0.5f, 1.0f, groove, az);
		push_ring(rest * 0.5f, 1.0f, groove * 0.8f, az);
		// Narrowing into the next node's sheath scar.
		push_ring(MIN(0.006f, l * 0.05f), 0.985f, groove * 0.4f, az);
		node_frames.push_back(Transform3D(rings[rings.size() - 1].basis, rings[rings.size() - 1].origin));
		(void)az;
	}
	const int sides = r0 > 0.015f ? 14 : 12;
	_add_culm(rings, shape, sides, height);
	const int branch_colors_from = builders[SURFACE_STEM].colors.size();

	auto leaf_fan = [&](const Transform3D &p_tip, const Vector3 &p_out, float p_size, int p_min = 2, int p_max = 4) {
		_bamboo_leaf_fan(p_tip, p_out, p_size, p_min, p_max);
	};
	LocalVector<BambooTwig> twig_sites; // bamboo_parts: the twigs, placed from prototypes after the branches.
	// Branches: two at each node from about the middle up, one dominant (GrassBase: complement two, one dominant),
	// out at 35 to 55 degrees from the culm, drooping; each sends branchlets left and right at its own nodes, a fan of
	// leaves at each branchlet's tip. The crown is widest in its upper middle, short at its foot and near the top (a
	// moso crown reads as a narrow, top-heavy plume over a bare culm, not a tiered cone; drawn from photographs, no
	// measured branch-length profile was found). Its spread is the measured crown width, 3.09 m across, sd 0.38
	// (Fan et al. 2023, Table 2, 1,374 culms): the dominant branch about 0.1 of the culm, held out at 35 to 55 degrees,
	// its twigs and leaves reaching about 1.5 m from the culm.
	for (int i = 0; i < nodes; i++) {
		const Transform3D &nf = node_frames[i];
		const float t = nf.origin.y / height;
		if (t < branch_from || i == nodes - 1) {
			continue;
		}
		const float u = (t - branch_from) / MAX(1.0f - branch_from, 0.05f);
		const float az = bud0 + (i + 1) * Math::PI + _rand(-0.2f, 0.2f);
		const Vector3 cx = nf.basis.get_column(0), cy = nf.basis.get_column(1), cz = nf.basis.get_column(2);
		for (int bi = 0; bi < 2; bi++) {
			float baz = az;
			if (bi > 0) {
				const float apart = _rand(0.35f, 0.6f);
				baz += apart * (rng.randf() < 0.5f ? -1.0f : 1.0f);
			}
			const Vector3 out = (cx * Math::cos(baz) + cy * Math::sin(baz)).normalized();
			const float ang = Math::deg_to_rad(_rand(35.0f, 55.0f)) + 0.25f * u;
			const Vector3 d = (cz * Math::cos(ang) + out * Math::sin(ang)).normalized();
			const float blen = height * (bi == 0 ? 0.1f : 0.065f) * (0.3f + 0.7f * Math::sin(float(Math::PI) * MIN(0.1f + u * 0.8f, 1.0f))) * _rand(0.85f, 1.15f);
			const Transform3D bb(bam_frame(d, Vector3(0, 1, 0)), nf.origin + out * shape[0].x * 0.6f);
			// The branches bow under their leaves, so the sprays hang (drawn from photographs).
			const float droop = _rand(1.0f, 1.6f);
			const LocalVector<Transform3D> bf = _stem_frames(bb, blen, droop, 6);
			// The branch, its twigs and their leaves move as the culm does at their node.
			wind_joint = CLAMP(nf.origin.y / height, 0.0f, 1.0f);
			(void)_add_stem(bb, blen, r0 * (bi == 0 ? 0.17f : 0.12f), r0 * 0.05f, droop, 6, 0.3f);
			// Phyllostachys branches rebranch densely: a branchlet at every few centimetres, many forking again.
			const int twigs = MAX(3, int(la_gain * blen / _rand(0.02f, 0.03f)));
			for (int k = 1; k <= twigs; k++) {
				const float bu = float(k) / twigs;
				const Transform3D at = _frame_at(bf, MIN(bu, 0.99f));
				const Vector3 bz = at.basis.get_column(2);
				// Branchlets leave all round the branch, not in its plane: a flat two-ranked spray reads as a fern frond, where
				// a moso crown hangs in loose clusters (drawn from photographs).
				const float roll = _rand(-1.1f, 1.1f);
				const Vector3 side = (at.basis.get_column(0) * Math::cos(roll) + at.basis.get_column(1) * Math::sin(roll)) * (k % 2 ? 1.0f : -1.0f);
				const Vector3 td = (bz * 0.7f + side * 0.6f + Vector3(0, _rand(-0.2f, 0.25f), 0)).normalized();
				const float tl = _rand(0.15f, 0.4f) * (1.0f - 0.6f * bu) * (k == twigs ? 0.6f : 1.0f);
				const Transform3D tb(bam_frame(td, Vector3(0, 1, 0)), at.origin);
				if (!bamboo_parts) {
					_bamboo_twig(tb, td, side, tl, u, out, at.basis.get_column(1));
					continue;
				}
				// Instanced parts: the twig grown as it would be (the same draws, so the culm and every branch come
				// out as grown), its leaf area measured and its geometry taken back out; a prototype stands in below.
				uint32_t mark[SURFACE_MAX][3];
				for (int sf = 0; sf < SURFACE_MAX; sf++) {
					mark[sf][0] = builders[sf].verts.size();
					mark[sf][1] = builders[sf].indices.size();
					mark[sf][2] = builders[sf].tubes.size();
				}
				_bamboo_twig(tb, td, side, tl, u, out, at.basis.get_column(1));
				BambooTwig tw;
				tw.tb = tb;
				tw.side = side;
				tw.branch_y = at.basis.get_column(1);
				tw.tl = tl;
				tw.u = u;
				tw.wind = wind_joint;
				tw.area = _builder_area(builders[SURFACE_LEAF], mark[SURFACE_LEAF][1]);
				twig_sites.push_back(tw);
				for (int sf = 0; sf < SURFACE_MAX; sf++) {
					Builder &bd = builders[sf];
					const int nv = mark[sf][0];
					bd.verts.resize(nv);
					bd.uvs.resize(MIN(bd.uvs.size(), nv));
					bd.uv2s.resize(MIN(bd.uv2s.size(), nv));
					bd.colors.resize(MIN(bd.colors.size(), nv));
					bd.organs.resize(MIN(bd.organs.size(), nv));
					bd.indices.resize(mark[sf][1]);
					bd.tubes.resize(mark[sf][2]);
				}
			}
		}
	}
	if (bamboo_parts) {
		wind_joint = 1.0f; // The prototypes': each record scales it by its own node's weight.
		_bamboo_parts(twig_sites);
	}
	// The culm's own tip: a last spray of leaves.
	const Transform3D &top = rings[rings.size() - 1];
	wind_joint = CLAMP(top.origin.y / height, 0.0f, 1.0f);
	Vector3 to = top.basis.get_column(2);
	to.y = 0.0f;
	leaf_fan(top, to.length_squared() > 1e-6f ? to.normalized() : lean_dir, 0.8f);
	leaf_fan(top, -(to.length_squared() > 1e-6f ? to.normalized() : lean_dir).rotated(Vector3(0, 1, 0), 0.8f), 0.7f);
	wind_joint = -1.0f;
	// Branches and branchlets stay green, the culm's stem colour being its pale powdery grey-green.
	PackedColorArray &bc = builders[SURFACE_STEM].colors;
	Color *w = bc.ptrw();
	for (int k = branch_colors_from; k < bc.size(); k++) {
		w[k] = Color(w[k].r * 0.6f, w[k].g * 0.7f, w[k].b * 0.42f, w[k].a);
	}
}

float PlantGenerator::_builder_area(const Builder &p_b, int p_from_index) {
	double area = 0.0;
	const Vector3 *v = p_b.verts.ptr();
	const int *ix = p_b.indices.ptr();
	for (int t = p_from_index; t + 2 < p_b.indices.size(); t += 3) {
		area += 0.5 * double((v[ix[t + 1]] - v[ix[t]]).cross(v[ix[t + 2]] - v[ix[t]]).length());
	}
	return float(area);
}

// Bamboo's leafy twigs as instanced parts (docs/ideas/instanced-parts-grass-bamboo.md; the trees' instanced shoots,
// trees.md 9j; Unreal 5.7's Nanite Assemblies): a culm carries some thousands of twigs, nearly all its vertices. They
// fall into bands of their elevation (equal counts), of the way their branchlet pairs leave (the side's roll about the
// twig, folded over a half turn since the pairs go both ways) and of their length (equal counts within the first two);
// a band's prototype is grown by the twig's own rules (_bamboo_twig) at the band's mean elevation, roll, length and
// place in the crown, the best of a few growths by leaf area against the band's grown twigs. Each twig keeps its own
// base, heading and elevation; its stem is drawn from its prototype's so the leaves sit on it, and twigs are dropped at
// random only where the prototype carries more leaf than the band's mean (the band's leaf area kept).
void PlantGenerator::_bamboo_parts(const LocalVector<BambooTwig> &p_twigs) {
	part_protos.clear();
	const int ns = int(p_twigs.size());
	if (ns == 0) {
		return;
	}
	constexpr int PITCHES = 3, ROLLS = 2, LENGTHS = 4, NP = PITCHES * ROLLS * LENGTHS;
	LocalVector<float> pitch, roll;
	LocalVector<Vector3> side_l, by_l;
	pitch.resize(ns);
	roll.resize(ns);
	side_l.resize(ns);
	by_l.resize(ns);
	for (int k = 0; k < ns; k++) {
		const BambooTwig &tw = p_twigs[k];
		pitch[k] = Math::asin(CLAMP(tw.tb.basis.get_column(2).y, -1.0f, 1.0f));
		Vector3 sl = tw.tb.basis.xform_inv(tw.side);
		float r = Math::atan2(sl.y, sl.x);
		if (r < 0.0f) {
			r += float(Math::PI);
			sl = -sl;
		}
		roll[k] = MIN(r, float(Math::PI) - 1e-4f);
		side_l[k] = sl;
		Vector3 by = tw.tb.basis.xform_inv(tw.branch_y);
		by_l[k] = by.y < 0.0f ? -by : by; // The fork leans either way along it (_bamboo_twig).
	}
	// Outer bands: elevation (equal counts) x roll (halves of the half turn); inner: length (PlantParts, shared with
	// the trees' shoots).
	const LocalVector<float> pitch_edges = PlantParts::quantile_edges(pitch, PITCHES);
	LocalVector<int> outer;
	LocalVector<float> lens;
	outer.resize(ns);
	lens.resize(ns);
	for (int k = 0; k < ns; k++) {
		outer[k] = PlantParts::band_of(pitch[k], pitch_edges) * ROLLS + MIN(int(roll[k] / (float(Math::PI) / ROLLS)), ROLLS - 1);
		lens[k] = p_twigs[k].tl;
	}
	const LocalVector<int> proto_of = PlantParts::nest_bands(outer, PITCHES * ROLLS, lens, LENGTHS);
	struct Band {
		double pitch = 0.0, tl = 0.0, u = 0.0, area = 0.0;
		Vector3 side, by;
		int count = 0;
		float proto_pitch = 0.0f, keep = 1.0f;
		Builder leaves, stem;
	};
	Band bands[NP];
	for (int k = 0; k < ns; k++) {
		Band &b = bands[proto_of[k]];
		b.pitch += pitch[k];
		b.tl += p_twigs[k].tl;
		b.u += p_twigs[k].u;
		b.area += p_twigs[k].area;
		b.side += side_l[k];
		b.by += by_l[k];
		b.count++;
	}
	// The prototypes are grown on builders and draws of their own: the culm's tip, grown after, comes out as grown.
	Builder saved[SURFACE_MAX];
	for (int sf = 0; sf < SURFACE_MAX; sf++) {
		saved[sf] = builders[sf];
	}
	const RandomPCG saved_rng = rng;
	const uint32_t saved_serial = leaf_serial;
	const float saved_height = plant_height;
	LocalVector<Vector3> saved_bases;
	saved_bases = organ_bases;
	const int saved_organ = organ;
	for (int pi = 0; pi < NP; pi++) {
		Band &b = bands[pi];
		if (b.count == 0) {
			continue;
		}
		const float p = float(b.pitch / b.count);
		const float tl = float(b.tl / b.count);
		const float u = float(b.u / b.count);
		const float target = float(b.area / b.count);
		b.proto_pitch = p;
		const Vector3 dir(0.0f, Math::sin(p), Math::cos(p));
		const Basis fb = bam_frame(dir, Vector3(0, 1, 0));
		const Vector3 side = fb.xform(b.side.length_squared() > 1e-8f ? b.side.normalized() : Vector3(1, 0, 0));
		const Vector3 by = fb.xform(b.by.length_squared() > 1e-8f ? b.by.normalized() : Vector3(0, 1, 0));
		Vector3 out = dir;
		out.y = 0.0f;
		out = out.length_squared() > 1e-6f ? out.normalized() : Vector3(0, 0, 1);
		// A prototype stands for some hundreds of twigs, so its own draw of leaf count and sizes would set the band's
		// leaf area: of a few growths, the one nearest the band's mean, a little over preferred to under (an excess
		// is thinned away below, a shortfall cannot be made up).
		float area = 0.0f, best_area = 0.0f;
		PlantParts::best_of(
				32, 0.01f,
				[&](int) {
					for (Builder &bd : builders) {
						bd = Builder();
					}
					_bamboo_twig(Transform3D(fb, Vector3()), dir, side, tl, u, out, by);
					area = _builder_area(builders[SURFACE_LEAF]);
					return area <= 0.0f ? -1.0f : Math::abs(area / MAX(target, 1e-9f) - 1.0f) * (area < target ? 3.0f : 1.0f);
				},
				[&]() {
					best_area = area;
					b.leaves = builders[SURFACE_LEAF];
					b.stem = builders[SURFACE_STEM];
				});
		b.keep = best_area > 0.0f ? MIN(1.0f, target / best_area) : 0.0f;
		// Grown about the origin, a twig's low leaves were taken for organs of their own on the ground (_begin_organ),
		// with their own foot to turn about and their own sway phase: they hang on the culm, and move about its foot.
		b.leaves.organs.resize(b.leaves.verts.size());
		b.leaves.organs.fill(0);
		b.stem.organs.resize(b.stem.verts.size());
		b.stem.organs.fill(0);
	}
	for (int sf = 0; sf < SURFACE_MAX; sf++) {
		builders[sf] = saved[sf];
	}
	rng = saved_rng;
	leaf_serial = saved_serial;
	plant_height = saved_height;
	organ_bases = saved_bases;
	organ = saved_organ;
	// Place them: each twig's stem from its prototype's into the plant's stems, its leaves as a record.
	int slot[NP];
	for (int pi = 0; pi < NP; pi++) {
		slot[pi] = -1;
		if (bands[pi].count > 0 && !bands[pi].leaves.indices.is_empty()) {
			slot[pi] = int(part_protos.size());
			part_protos.push_back(PartProto());
			part_protos[slot[pi]].leaves = bands[pi].leaves;
		}
	}
	Builder &stems = builders[SURFACE_STEM];
	for (int k = 0; k < ns; k++) {
		const int pi = proto_of[k];
		const Band &b = bands[pi];
		if (slot[pi] < 0) {
			continue;
		}
		if (!PlantParts::kept(uint32_t(k), uint32_t(seed), 0x62616d62u, b.keep)) {
			continue;
		}
		const Vector3 td = p_twigs[k].tb.basis.get_column(2);
		const float yaw = Math::atan2(td.x, td.z);
		const Basis rot = Basis(Vector3(0, 1, 0), yaw) * Basis(Vector3(1, 0, 0), -(pitch[k] - b.proto_pitch));
		const Transform3D t(rot, p_twigs[k].tb.origin);
		const int first = stems.verts.size();
		for (int v = 0; v < b.stem.verts.size(); v++) {
			stems.verts.push_back(t.xform(b.stem.verts[v]));
		}
		stems.uvs.append_array(b.stem.uvs);
		for (const Vector2 &w : b.stem.uv2s) {
			stems.uv2s.push_back(Vector2(w.x * p_twigs[k].wind, w.y));
		}
		stems.colors.append_array(b.stem.colors);
		stems.organs.append_array(b.stem.organs);
		for (Builder::Tube tube : b.stem.tubes) {
			tube.first_vertex += first;
			tube.first_index += stems.indices.size();
			stems.tubes.push_back(tube);
		}
		for (int q = 0; q < b.stem.indices.size(); q++) {
			stems.indices.push_back(b.stem.indices[q] + first);
		}
		part_protos[slot[pi]].xforms.push_back(t);
		part_protos[slot[pi]].customs.push_back(Color(p_twigs[k].wind, 0.0f, 0.0f, 0.0f));
	}
}

// Both sets go through the world cache when called on their own (_set_cached; make_sets keeps them already).
TypedArray<Resource> PlantGenerator::make_bamboo(int p_variants, bool p_textures, const Dictionary &p_season, float p_impostor_range, float p_crown_base) {
	struct Call {
		int variants;
		bool textures;
		Dictionary season;
		float impostor_range, crown_base;
		static Variant make(void *p_call) {
			const Call *c = static_cast<Call *>(p_call);
			return _make_bamboo(c->variants, c->textures, c->season, c->impostor_range, c->crown_base);
		}
	} call = { p_variants, p_textures, p_season, p_impostor_range, p_crown_base };
	TypedArray<Resource> out;
	out.assign(Array(_set_cached("make_bamboo", Array{ p_variants, p_textures, p_season, p_impostor_range, p_crown_base }, &Call::make, &call)));
	return out;
}

TypedArray<Resource> PlantGenerator::make_bamboo_edge(const Ref<PlantSpecies> &p_grove, int p_variants, bool p_textures, const Dictionary &p_season) {
	struct Call {
		Ref<PlantSpecies> grove;
		int variants;
		bool textures;
		Dictionary season;
		static Variant make(void *p_call) {
			const Call *c = static_cast<Call *>(p_call);
			return _make_bamboo_edge(c->grove, c->variants, c->textures, c->season);
		}
	} call = { p_grove, p_variants, p_textures, p_season };
	TypedArray<Resource> out;
	out.assign(Array(_set_cached("make_bamboo_edge", Array{ p_grove, p_variants, p_textures, p_season }, &Call::make, &call)));
	return out;
}

TypedArray<Resource> PlantGenerator::_make_bamboo(int p_variants, bool p_textures, const Dictionary &p_season, float p_impostor_range, float p_crown_base) {
	Ref<PlantGenerator> gen;
	gen.instantiate();
	if (p_crown_base > 0.0f) {
		gen->set_meta("bamboo_crown_base", p_crown_base);
	}
	gen->set_textures(p_textures);
	gen->set_preset(PRESET_BAMBOO);
	gen->apply_preset_colors();
	gen->set_seed(9900);
	gen->set_season(p_season);
	Ref<PlantSpecies> sp;
	sp.instantiate();
	TypedArray<Mesh> meshes;
	const TypedArray<ArrayMesh> v = gen->generate_variants(MAX(p_variants, 1));
	for (int i = 0; i < v.size(); i++) {
		Ref<ArrayMesh> m = v[i];
		if (m.is_valid()) {
			// The crown for the shade, the canopy maps and LeafFall3D: height, crown base, radius.
			const AABB box = m->get_aabb();
			const float r = 0.5f * MAX(box.size.x, box.size.z);
			m->set_meta("crown", Vector3(box.position.y + box.size.y, (box.position.y + box.size.y) * MAX(0.5f, p_crown_base), r));
		}
		meshes.push_back(m);
	}
	sp->set_meshes(meshes);
	// Moso stands hold 3,400 to 4,700 culms a hectare (four managed sites, Zhang et al. 2018; 1,350 to 4,545 in the
	// literature they cite): about 1.5 m apart, in clonal patches with sharp edges where the rhizomes stopped.
	sp->set_spacing(1.5f);
	sp->set_footprint(0.06f);
	sp->set_density(0.9f);
	sp->set_scale_range(Vector2(0.8f, 1.2f));
	sp->set_align_to_ground(0.0f);
	sp->set_patch_scale(28.0f);
	sp->set_patch_cover(0.45f);
	sp->set_patch_seed(9900);
	// A temperate bamboo: humid, mild (Phyllostachys stand to about -18 C, a mean year from about 8 C), out of
	// standing water and off steep and rocky ground.
	sp->set_rule_range(PlantSpecies::RULE_ARIDITY, Vector2(0.7f, 1000.0f));
	sp->set_rule_fade(PlantSpecies::RULE_ARIDITY, 0.1f);
	sp->set_rule_range(PlantSpecies::RULE_TEMPERATURE, Vector2(8.0f, 100.0f));
	sp->set_rule_fade(PlantSpecies::RULE_TEMPERATURE, 2.0f);
	sp->set_rule_range(PlantSpecies::RULE_SLOPE, Vector2(0.0f, 30.0f));
	sp->set_rule_fade(PlantSpecies::RULE_SLOPE, 5.0f);
	sp->set_rule_range(PlantSpecies::RULE_WATER_DISTANCE, Vector2(2.0f, 1000000.0f));
	sp->set_rule_range(PlantSpecies::RULE_ROCK, Vector2(0.0f, 0.4f));
	sp->set_rule_fade(PlantSpecies::RULE_ROCK, 0.1f);
	// Its leaves close a dense canopy over the culms.
	sp->set_canopy_radius(0.9f);
	sp->set_visibility_range(250.0f);
	tag_species(sp, PRESET_BAMBOO);
	// Far culms as octahedral impostors (Brucks 2018; plant_impostor.cpp): a culm carries 350k to 600k triangles of
	// measured leaf area, and past p_impostor_range its 7 cm leaves are under 2 px at 1080p, so the baked views hold
	// what the mesh would draw. 256 px frames: a 12 m culm fills one at about 45 m. The path tracer keeps the mesh.
	if (p_impostor_range > 0.0f) {
		add_impostors(sp, p_impostor_range, 8, 256);
		const TypedArray<Mesh> near = sp->get_near_meshes();
		const TypedArray<Mesh> far = sp->get_meshes();
		for (int i = 0; i < far.size() && i < near.size(); i++) {
			Ref<Mesh> f = far[i];
			Ref<Mesh> n = near[i];
			if (f.is_valid() && n.is_valid() && n->has_meta("crown")) {
				f->set_meta("crown", n->get_meta("crown"));
			}
		}
	}
	TypedArray<Resource> out;
	out.push_back(sp);
	return out;
}

// A moso grove's lit edge (docs/ideas/plant-generator.md, "Bamboo grove edge"). Moso culms come up full size in one
// season (their crown base stays near half the culm height, edge or not: Zhou et al. 2023), so what closes a grove's
// sunny side to the ground is its shrub mantle: the light-demanding shrubs of the moso understory (Fu et al. 2026,
// Plants 15:258, Table 1, Anji; the woody ones from TreeGenerator's shrubs), denser along an edge than inside. Shrub abundance and understory density run about
// twice the interior's at maintained forest edges (magnitude of edge influence 0.33 to 0.38) over a depth of about
// 5 m (0 to 10 m; Fraver 1994, Williams-Linera 1990, Harper and Macdonald 2002, in Harper et al. 2005, Conserv. Biol.
// 19:768, Appendix 1). So the band follows p_grove's patches (scale, cover, seed and anchors, copied now: set the
// grove's patches first) out to about 5 m either side of its edge. Spacing and density are not measured: the band is
// drawn closed, as the edge "mantle" of the phytosociologists.
TypedArray<Resource> PlantGenerator::_make_bamboo_edge(const Ref<PlantSpecies> &p_grove, int p_variants, bool p_textures, const Dictionary &p_season) {
	ERR_FAIL_COND_V(p_grove.is_null(), TypedArray<Resource>());
	TypedArray<Resource> out;
	// Each shrub at its share of the understory's importance values (Fu et al. 2026, Table 1, averages): tea 26.3,
	// loropetalum 23.8, camellia 23.0, jute-leaved raspberry 16.0, azalea 13.0 (Smilax china, 18.7, is a climber and
	// is left out). The commonest at a density of 0.9.
	auto follow_grove = [&](const Ref<PlantSpecies> &p_sp) {
		p_sp->set_patch_scale(p_grove->get_patch_scale());
		p_sp->set_patch_cover(p_grove->get_patch_cover());
		p_sp->set_patch_seed(p_grove->get_patch_seed());
		p_sp->set_patch_anchors(p_grove->get_patch_anchors());
		p_sp->set_patch_ring(5.0f);
		for (int r = 0; r < PlantSpecies::RULE_MAX; r++) {
			const PlantSpecies::Rule rule = PlantSpecies::Rule(r);
			if (rule == PlantSpecies::RULE_ARIDITY || rule == PlantSpecies::RULE_TEMPERATURE || rule == PlantSpecies::RULE_SLOPE || rule == PlantSpecies::RULE_WATER_DISTANCE || rule == PlantSpecies::RULE_ROCK) {
				p_sp->set_rule_range(rule, p_grove->get_rule_range(rule));
				p_sp->set_rule_fade(rule, p_grove->get_rule_fade(rule));
			}
		}
		p_sp->set_meta("grove_edge", true);
	};
	const float top_iv = 26.3f;
	struct Woody {
		int preset;
		float iv;
	};
	const Woody woody[] = { { TreeGenerator::PRESET_TEA, 26.3f }, { TreeGenerator::PRESET_LOROPETALUM, 23.8f }, { TreeGenerator::PRESET_CAMELLIA, 23.0f }, { TreeGenerator::PRESET_AZALEA, 12.9f } };
	for (const Woody &w : woody) {
		Ref<PlantSpecies> sp = make_woody_shrub(w.preset, TreeGenerator::SHRUB_MATURE, p_variants, p_season, 0.9f * w.iv / top_iv, 0.0f, 0.0f, 9960 + w.preset);
		if (sp.is_valid()) {
			follow_grove(sp);
			out.push_back(sp);
		}
	}
	{
		Ref<PlantGenerator> gen;
		gen.instantiate();
		gen->set_textures(p_textures);
		gen->set_preset(PRESET_JUTE_RASPBERRY);
		gen->apply_preset_colors();
		gen->set_seed(9950 + int(PRESET_JUTE_RASPBERRY));
		gen->set_season(p_season);
		Ref<PlantSpecies> sp;
		sp.instantiate();
		TypedArray<Mesh> meshes;
		const TypedArray<ArrayMesh> v = gen->generate_variants(MAX(p_variants, 1));
		for (int i = 0; i < v.size(); i++) {
			meshes.push_back(v[i]);
		}
		sp->set_meshes(meshes);
		sp->set_spacing(1.1f);
		sp->set_footprint(0.4f);
		sp->set_density(0.9f * 16.0f / top_iv);
		sp->set_scale_range(Vector2(0.8f, 1.15f));
		sp->set_sward_shade(0.5f);
		sp->set_visibility_range(120.0f);
		follow_grove(sp);
		tag_species(sp, PRESET_JUTE_RASPBERRY);
		out.push_back(sp);
	}
	return out;
}

// The loose leaf: the preset's main leaf as its texture spec draws it, laid along +z (Andersen, Pesavento and Wang's
// plate in LeafFall3D tumbles it), vertex-coloured with the generator's own leaf colour.
Ref<ArrayMesh> PlantGenerator::make_leaf_mesh(Preset p_preset, const Dictionary &p_season, int p_variant) {
	ERR_FAIL_INDEX_V(int(p_preset), int(PRESET_MAX), Ref<ArrayMesh>());
	Ref<PlantGenerator> g;
	g.instantiate();
	g->set_preset(p_preset);
	g->apply_preset_colors();
	g->set_seed(7000 + p_variant);
	g->set_season(p_season);
	const Dictionary ph = get_leaf_physics(p_preset);
	Leaf l = g->_leaf_texture_spec(false).leaf;
	l.length = float(ph.get("length", 0.1f)) * (p_variant % 2 == 1 ? 0.85f : 1.0f);
	l.width = l.length * g->_leaf_texture_spec(false).aspect;
	l.bend = p_variant % 2 == 1 ? 0.9f : 0.35f; // Some curl as they dry.
	l.twist = 0.3f * ((p_variant % 3) - 1);
	l.segments = 5;
	for (Builder &b : g->builders) {
		b = Builder();
	}
	g->_add_leaf(SURFACE_LEAF, Transform3D(), l, 1.0f);
	const Builder &b = g->builders[SURFACE_LEAF];
	ERR_FAIL_COND_V(b.verts.is_empty(), Ref<ArrayMesh>());
	Color c = g->leaf_color.srgb_to_linear();
	if (p_variant % 3 == 2) {
		c = c.lerp(Color(0.62f, 0.52f, 0.22f).srgb_to_linear(), 0.8f); // The old leaves, yellowed.
	}
	PackedColorArray cols;
	cols.resize(b.verts.size());
	for (int i = 0; i < b.verts.size(); i++) {
		const float ao = i < b.colors.size() ? b.colors[i].r : 1.0f;
		cols.write[i] = Color(c.r * ao, c.g * ao, c.b * ao);
	}
	Ref<SurfaceTool> st;
	st.instantiate();
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = b.verts;
	arrays[Mesh::ARRAY_TEX_UV] = b.uvs;
	arrays[Mesh::ARRAY_COLOR] = cols;
	arrays[Mesh::ARRAY_INDEX] = b.indices;
	st->create_from_arrays(arrays);
	st->generate_normals();
	Ref<ArrayMesh> mesh = st->commit();
	Ref<StandardMaterial3D> m;
	m.instantiate();
	m->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	m->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	m->set_feature(BaseMaterial3D::FEATURE_BACKLIGHT, true);
	// BACKLIGHT is transmittance relative to the albedo (raster and path traced): c * 0.6 let 1 to 2 percent through
	// and backlit leaves flew past near-black. A thin fresh leaf transmits about as much as it reflects (PROSPECT
	// spectra, Jacquemoud and Ustin 2019), as the trees' leaves (tree_generator.cpp, trees.md 5bj).
	m->set_backlight(Color(0.55f, 0.85f, 0.35f).linear_to_srgb());
	m->set_roughness(0.6f);
	m->set_specular(0.35f);
	mesh->surface_set_material(0, m);
	mesh->surface_set_name(0, "leaves");
	return mesh;
}

// As TreeGenerator::get_leaf_physics: the blade's one-sided area (a lanceolate blade about two thirds of its length
// times width), dry mass at the leaf mass per area, fresh 2.5 times that, and flutter 1 (thin flat blades tumble).
// Bamboo blades are thin: about 45 g/m2 dry (an estimate in the range of thin-leaved grasses and shade leaves,
// Poorter et al. 2009), so a fresh blade falls at about 1.2 m/s and rides any eddy stronger than that.
Dictionary PlantGenerator::get_leaf_physics(Preset p_preset) {
	float length = 0.1f;
	float aspect = 0.25f;
	float lma = 0.05f;
	if (p_preset == PRESET_BAMBOO) {
		length = 0.075f; // Flora of China: 4 to 11 by 0.5 to 1.2 cm, the middle.
		aspect = 0.12f;
		lma = 0.045f;
	}
	const float area = 0.66f * length * length * aspect;
	Dictionary d;
	d["length"] = length;
	d["area"] = area;
	d["mass_dry"] = area * lma;
	d["mass_fresh"] = area * lma * 2.5f;
	d["flutter"] = 1.0f;
	return d;
}
