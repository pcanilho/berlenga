/**************************************************************************/
/*  plant_generator.cpp                                                   */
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

#include "plant_generator.h"

#include "grass_field_3d.h"
#include "plant_parts.h"
#include "plant_species.h"
#include "tree_generator.h"
#include "vegetation_field_3d.h"
#include "vegetation_fire.h"
#include "vegetation_light.h"

#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/face3.h"
#include "core/math/geometry_3d.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/templates/safe_refcount.h"
#include "scene/resources/3d/importer_mesh.h"
#include "scene/resources/material.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/surface_tool.h"
#include "servers/rendering/rendering_server.h"

#include "modules/terrain_deform/scan_texture_bc7.h"
#include "modules/terrain_deform/world_cache.h"
#include "modules/weather/weather_map_3d.h"
#include "modules/world/world_contracts.h"

#include <ommlod.h>

static const float GOLDEN_ANGLE = 2.39996323f; // 137.5 degrees, Vogel (1979).

// Frame for an organ growing along p_forward: z forward, y its upper face, x across.
static Basis organ_frame(const Vector3 &p_forward, const Vector3 &p_up_hint) {
	const Vector3 z = p_forward.normalized();
	Vector3 x = p_up_hint.cross(z);
	if (x.length_squared() < 1e-8f) {
		x = Vector3(1, 0, 0).cross(z);
		if (x.length_squared() < 1e-8f) {
			x = Vector3(0, 0, 1).cross(z);
		}
	}
	x.normalize();
	const Vector3 y = z.cross(x).normalized();
	return Basis(x, y, z);
}

static Vector3 polar_dir(float p_azimuth, float p_elevation) {
	return Vector3(Math::cos(p_azimuth) * Math::cos(p_elevation), Math::sin(p_elevation), Math::sin(p_azimuth) * Math::cos(p_elevation));
}

float PlantGenerator::_leaf_width(const Leaf &p_leaf, float p_t) {
	float t = p_t;
	if (p_leaf.petiole > 0.0f) {
		if (t < p_leaf.petiole) {
			return 0.07f; // The stalk.
		}
		t = (t - p_leaf.petiole) / (1.0f - p_leaf.petiole);
	}
	float w = 0.0f;
	switch (p_leaf.shape) {
		case LEAF_LANCEOLATE:
			w = Math::pow(float(Math::sin(Math::PI * Math::pow(t, 0.8f))), 0.8f);
			break;
		case LEAF_OVATE:
			w = Math::sin(Math::PI * Math::pow(t, 0.7f));
			break;
		case LEAF_ROUND:
			w = Math::sqrt(MAX(0.0f, Math::sin(Math::PI * Math::pow(t, 1.3f))));
			break;
		case LEAF_LINEAR:
			w = Math::pow(MAX(0.0f, 1.0f - t), 0.55f);
			break;
		case LEAF_SPATULATE:
			w = Math::pow(float(MAX(0.0f, Math::sin(Math::PI * Math::pow(t, 1.8f)))), 0.7f);
			break;
		case LEAF_PALMATE:
			w = Math::sqrt(MAX(0.0f, Math::sin(Math::PI * t)));
			break;
	}
	if (p_leaf.lobes > 0 && p_leaf.lobe_depth > 0.0f) {
		// Teeth pointing back towards the base (dandelion's "lion's teeth"), or round lobes.
		const float f = Math::fmod(t * p_leaf.lobes, 1.0f);
		const float tooth = (p_leaf.shape == LEAF_PALMATE || p_leaf.round_lobes) ? 0.5f - 0.5f * Math::cos(f * Math::TAU) : (1.0f - f) * (1.0f - f);
		w *= 1.0f - p_leaf.lobe_depth * (1.0f - tooth);
	}
	return w;
}

void PlantGenerator::_begin_organ(const Vector3 &p_origin) {
	if (p_origin.y < 0.03f) {
		// Whatever was built so far (some parts push their vertices directly) is the old organ's.
		for (Builder &b : builders) {
			_tag_organ(b);
		}
		organ_bases.push_back(p_origin);
		organ = organ_bases.size(); // 0 stays the plant as a whole.
	}
}

void PlantGenerator::_tag_organ(Builder &p_builder) const {
	const int from = p_builder.organs.size();
	p_builder.organs.resize(p_builder.verts.size());
	int32_t *w = p_builder.organs.ptrw();
	for (int i = from; i < p_builder.verts.size(); i++) {
		w[i] = organ;
	}
}

void PlantGenerator::_add_leaf(Surface p_surface, const Transform3D &p_base, const Leaf &p_leaf, float p_wind_base, float p_ao, const Color &p_tint) {
	Builder &b = builders[p_surface];
	_begin_organ(p_base.origin);
	// Wear (docs/ideas/plant-generator.md, "Aged and irregular leaves"): uneven halves, insect
	// bites out of the margin, dead tips and the yellowing of the older, lower
	// leaves. Drawn from the leaf's own hash, so the plant's shape does not change with it.
	const bool worn = p_surface == SURFACE_LEAF && leaf_wear > 0.0f;
	uint32_t wh = hash_murmur3_one_32(leaf_serial++, hash_murmur3_one_32(uint32_t(seed) * 31u + uint32_t(preset)));
	auto wr = [&wh]() {
		wh = hash_murmur3_one_32(wh);
		return float(wh >> 8) / float(1 << 24);
	};
	const bool narrow = p_leaf.width < p_leaf.length * 0.15f; // Grass-like: tips die back, no bites.
	float asym = 0.0f;
	float age = 0.0f; // Senescence of the whole blade.
	float dieback = 0.0f; // Fraction of the length dead from the tip.
	struct Bite {
		float t = 0.0f;
		float r = 0.0f; // Radius over the leaf's length.
		int side = 1;
	} bites[2];
	int bite_count = 0;
	if (worn) {
		asym = (wr() - 0.5f) * 0.24f * leaf_wear;
		// Older leaves sit low on the shoot and yellow first (sequential senescence); a few anywhere
		// are past their best.
		const float low = 1.0f - CLAMP(p_wind_base, 0.0f, 1.0f);
		age = wr() < leaf_wear * 0.3f * (0.3f + 0.7f * low) ? Math::lerp(0.2f, 0.9f, wr()) : 0.0f;
		if (narrow) {
			if (wr() < leaf_wear * 0.6f) {
				const float draw_a = wr();
				const float draw_b = wr();
				dieback = Math::lerp(0.05f, 0.35f, draw_a * draw_b);
			}
		} else if (wr() < leaf_wear * 0.55f && p_leaf.length > 0.04f && p_leaf.width > 0.015f) {
			// Only on leaves big enough to show a bite: the extra rows cost triangles.
			// About 7% of the leaf area of temperate plants goes to insects (Kozlov et al. 2015),
			// most of it as bites from the margin.
			bite_count = wr() < 0.35f ? 2 : 1;
			for (int k = 0; k < bite_count; k++) {
				bites[k].t = Math::lerp(0.3f, 0.9f, wr());
				bites[k].r = Math::lerp(0.05f, 0.12f, wr());
				bites[k].side = wr() < 0.5f ? -1 : 1;
			}
		}
	}
	// Bites need rows close enough to draw the notch.
	const int n = MAX(bite_count > 0 ? p_leaf.segments * 2 : p_leaf.segments, 2);
	const int first = b.verts.size();
	Basis f = p_base.basis.orthonormalized();
	Vector3 p = p_base.origin;
	// A grazed or bitten leaf ends short of its tip: the rows stop at span, the outline (and the texture's) unchanged.
	const float span = 1.0f - CLAMP(p_leaf.cut, 0.0f, 0.9f);
	const float step = p_leaf.length * span / n;
	// The torn edge runs slantwise: one side a little shorter.
	const float tear = span < 1.0f ? (wr() - 0.5f) * 0.6f : 0.0f;
	for (int i = 0; i <= n; i++) {
		const float t = span * float(i) / n;
		const float lw = _leaf_width(p_leaf, t);
		const float hw = 0.5f * p_leaf.width * lw;
		float side_hw[2] = { hw * (1.0f - asym), hw * (1.0f + asym) }; // Left (c = 0), right (c = 2).
		float bitten[2] = { 0.0f, 0.0f };
		for (int k = 0; k < bite_count; k++) {
			// A round bite whose centre sits a little outside the margin.
			const float r = bites[k].r * p_leaf.length;
			const float dt = (t - bites[k].t) * p_leaf.length;
			if (Math::abs(dt) < r) {
				const int si = bites[k].side < 0 ? 0 : 1;
				const float cut = Math::sqrt(r * r - dt * dt) - r * 0.3f;
				if (cut > 0.0f) {
					side_hw[si] = MAX(side_hw[si] - cut, side_hw[si] * 0.15f);
					bitten[si] = 1.0f;
				}
			}
		}
		const Vector3 x = f.get_column(0);
		const Vector3 y = f.get_column(1);
		const float wind = _wind_weight(p_wind_base, t);
		const float ao = p_ao * (0.75f + 0.25f * t);
		Vector3 row[3] = { p - x * side_hw[0] + y * (p_leaf.fold * side_hw[0]), p, p + x * side_hw[1] + y * (p_leaf.fold * side_hw[1]) };
		float dead_tip = dieback > 0.0f ? Math::smoothstep(1.0f - dieback, 1.0f - dieback * 0.6f, t) : 0.0f;
		if (span < 1.0f && i == n) {
			// The torn end: slanted, and the bruised rim dries pale brown within days.
			row[0] -= f.get_column(2) * (step * MAX(tear, 0.0f));
			row[2] -= f.get_column(2) * (step * MAX(-tear, 0.0f));
			dead_tip = MAX(dead_tip, 0.55f);
		} else if (span < 1.0f && i == n - 1) {
			dead_tip = MAX(dead_tip, 0.15f);
		}
		for (int c = 0; c < 3; c++) {
			b.verts.push_back(row[c]);
			// Planar across the blade (u = 0.5 at the midrib, 0 and 1 at the widest point), so the
			// texture's veins keep their true shape whatever the outline does.
			const float off = c == 1 ? 0.0f : (p_leaf.width > 0.0f ? side_hw[c / 2] / (0.5f * p_leaf.width) : lw);
			b.uvs.push_back(Vector2(0.5f + (c - 1) * 0.5f * off, t));
			b.uv2s.push_back(Vector2(wind, 0.0f));
			// Alpha carries the browning (0 none, 1 dead): the shader mixes the dead colour in.
			float brown = MAX(age, dead_tip);
			if (c != 1) {
				brown = MAX(brown, bitten[c / 2] * 0.35f); // The bite's rim dries.
			}
			b.colors.push_back(Color(ao * p_tint.r, ao * p_tint.g, ao * p_tint.b, 1.0f - CLAMP(brown, 0.0f, 1.0f)));
		}
		if (i < n) {
			// Curl down along the length, twist about the midrib (parallel transport otherwise).
			f = Basis(f.get_column(2), p_leaf.twist * span / n) * Basis(x, p_leaf.bend * span / n) * f;
			f.orthonormalize();
			p += f.get_column(2) * step;
		}
	}
	for (int i = 0; i < n; i++) {
		const int r0 = first + i * 3;
		const int r1 = r0 + 3;
		for (int c = 0; c < 2; c++) {
			b.indices.append_array(PackedInt32Array({ r0 + c, r1 + c, r0 + c + 1, r0 + c + 1, r1 + c, r1 + c + 1 }));
		}
	}
	_tag_organ(b);
}

Transform3D PlantGenerator::_add_stem(const Transform3D &p_base, float p_length, float p_r0, float p_r1, float p_bend, int p_segments, float p_wind_base, Surface p_surface) {
	Builder &b = builders[p_surface];
	_begin_organ(p_base.origin);
	const int sides = 5;
	const int n = MAX(p_segments, 1);
	const int first = b.verts.size();
	Builder::Tube tube;
	tube.first_vertex = first;
	tube.rings = n + 1;
	tube.sides = sides;
	tube.first_index = b.indices.size();
	Basis f = p_base.basis.orthonormalized();
	Vector3 p = p_base.origin;
	for (int i = 0; i <= n; i++) {
		const float t = float(i) / n;
		const float r = Math::lerp(p_r0, p_r1, t);
		const float wind = _wind_weight(p_wind_base, t);
		for (int s = 0; s < sides; s++) {
			const float a = s * Math::TAU / sides;
			b.verts.push_back(p + (f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a)) * r);
			b.uvs.push_back(Vector2(float(s) / sides, t));
			b.uv2s.push_back(Vector2(wind, 0.0f));
			const float ao = 0.7f + 0.3f * t;
			b.colors.push_back(Color(ao, ao, ao));
		}
		if (i < n) {
			f = Basis(f.get_column(0), p_bend / n) * f;
			f.orthonormalize();
			p += f.get_column(2) * (p_length / n);
		}
	}
	for (int i = 0; i < n; i++) {
		for (int s = 0; s < sides; s++) {
			const int a = first + i * sides + s;
			const int c = first + i * sides + (s + 1) % sides;
			b.indices.append_array(PackedInt32Array({ a, c, a + sides, c, c + sides, a + sides }));
		}
	}
	tube.index_count = b.indices.size() - tube.first_index;
	b.tubes.push_back(tube);
	_tag_organ(b);
	plant_height = MAX(plant_height, p.y);
	return Transform3D(f, p);
}

void PlantGenerator::_add_head(Surface p_surface, const Transform3D &p_base, float p_radius, float p_height, const Color &p_tint, int p_rings, int p_sectors) {
	// A dome along the base's z: flower centres, clover heads, plantain spikes, succulent leaves.
	Builder &b = builders[p_surface];
	const int rings = MAX(p_rings, 1);
	const int sectors = MAX(p_sectors, 3);
	const int first = b.verts.size();
	const Basis f = p_base.basis.orthonormalized();
	for (int r = 0; r <= rings; r++) {
		const float u = float(r) / rings; // 0 at the rim, 1 at the top.
		const float rad = p_radius * Math::sqrt(MAX(0.0f, 1.0f - u * u));
		const float h = p_height * u;
		for (int s = 0; s < sectors; s++) {
			const float a = s * Math::TAU / sectors;
			b.verts.push_back(p_base.origin + (f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a)) * rad + f.get_column(2) * h);
			b.uvs.push_back(Vector2(float(s) / sectors, u));
			b.uv2s.push_back(Vector2(_wind_weight(1.0f, u), 0.0f));
			b.colors.push_back(p_tint);
		}
	}
	for (int r = 0; r < rings; r++) {
		for (int s = 0; s < sectors; s++) {
			const int a = first + r * sectors + s;
			const int c = first + r * sectors + (s + 1) % sectors;
			b.indices.append_array(PackedInt32Array({ a, c, a + sectors, c, c + sectors, a + sectors }));
		}
	}
	plant_height = MAX(plant_height, (p_base.origin + f.get_column(2) * p_height).y);
	_tag_organ(b);
}

void PlantGenerator::_add_ray_flower(const Transform3D &p_top, float p_radius, int p_rays, const Leaf &p_petal) {
	const Basis f = p_top.basis.orthonormalized();
	const float spin = _rand(0.0f, Math::TAU);
	for (int k = 0; k < p_rays; k++) {
		const float a = spin + k * Math::TAU / p_rays + _rand(-0.08f, 0.08f);
		const Vector3 radial = f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a);
		const float rise = _rand(0.05f, 0.25f);
		const Vector3 fwd = (radial * Math::cos(rise) + f.get_column(2) * Math::sin(rise)).normalized();
		Leaf petal = p_petal;
		petal.length *= _rand(0.85f, 1.1f);
		_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(fwd, f.get_column(2)), p_top.origin + radial * p_radius * 0.8f), petal, 1.0f);
	}
	_add_head(SURFACE_CENTRE, Transform3D(f, p_top.origin - f.get_column(2) * p_radius * 0.15f), p_radius, p_radius * 0.55f);
}

void PlantGenerator::_add_vogel_head(const Transform3D &p_top, float p_radius, int p_florets, const Leaf &p_floret) {
	// Florets packed by Vogel's model: the n-th at angle n * 137.5 degrees, radius c * sqrt(n).
	// Outer florets are longer and lie flatter, inner ones short and upright (dandelion head).
	const Basis f = p_top.basis.orthonormalized();
	for (int n = 1; n <= p_florets; n++) {
		const float u = Math::sqrt(float(n) / p_florets);
		const float a = n * GOLDEN_ANGLE;
		const Vector3 radial = f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a);
		const float rise = Math::lerp(1.3f, 0.15f, u);
		const Vector3 fwd = (radial * Math::cos(rise) + f.get_column(2) * Math::sin(rise)).normalized();
		Leaf fl = p_floret;
		fl.length *= Math::lerp(0.45f, 1.0f, u);
		_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(fwd, f.get_column(2)), p_top.origin + radial * p_radius * u * 0.35f), fl, 1.0f);
	}
}

void PlantGenerator::_add_cup_flower(const Transform3D &p_top, float p_radius) {
	const Basis f = p_top.basis.orthonormalized();
	Leaf petal;
	petal.shape = LEAF_ROUND;
	petal.length = p_radius;
	petal.width = p_radius * 1.05f;
	petal.fold = 0.35f;
	petal.bend = -0.35f; // Curls up: a cup.
	petal.segments = 6;
	const float spin = _rand(0.0f, Math::TAU);
	for (int k = 0; k < 5; k++) {
		const float a = spin + k * Math::TAU / 5.0f;
		const Vector3 radial = f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a);
		const float rise = _rand(0.45f, 0.7f);
		const Vector3 fwd = (radial * Math::cos(rise) + f.get_column(2) * Math::sin(rise)).normalized();
		_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(fwd, f.get_column(2)), p_top.origin + radial * p_radius * 0.15f), petal, 1.0f);
	}
	_add_head(SURFACE_CENTRE, p_top, p_radius * 0.3f, p_radius * 0.25f);
}

// Flowering by thermal time (docs/ideas/vegetation-seasons.md, step 2). First flowering of herbs
// follows the degree days above 5 C since 1 January (Fitter and Fitter 2002); the windows below are
// the British flowering months of the floras (Stace 2019) turned into degree days of a lowland
// year (about 110 by the end of March, 415 May, 1055 July, 1665 September). A population flowers
// as a spread of individual heads (Rathcke and Lacey 1985): in a flush each head opens in turn
// over the first 55% of the window and flowers for 45% of it; continuous flowerers keep opening
// heads, a quarter of them in seed at any time.
bool PlantGenerator::_phenology(Preset p_preset, Phenology &r_phenology) {
	switch (p_preset) {
		case PRESET_WOOD_ANEMONE:
			r_phenology = { 70.0f, 330.0f, 60.0f, true }; // March to May; leaves gone by midsummer.
			return true;
		case PRESET_BLUEBELL:
			r_phenology = { 150.0f, 450.0f, 350.0f, true }; // April and May; the capsules stand into July.
			return true;
		case PRESET_WILD_GARLIC:
			r_phenology = { 190.0f, 620.0f, 150.0f, true }; // April to June.
			return true;
		case PRESET_VIOLET:
			r_phenology = { 80.0f, 380.0f, 100.0f, true };
			return true;
		case PRESET_DANDELION:
			r_phenology = { 90.0f, 450.0f, 60.0f, true }; // The April flush; clocks blow within days.
			return true;
		case PRESET_DAISY:
			r_phenology = { 90.0f, 1750.0f, 80.0f, false }; // March to October.
			return true;
		case PRESET_WOOD_SORREL:
			r_phenology = { 130.0f, 420.0f, 80.0f, true };
			return true;
		case PRESET_LOOSESTRIFE:
			r_phenology = { 90.0f, 330.0f, 60.0f, true }; // March and April (Flora of China).
			return true;
		case PRESET_CINQUEFOIL:
			r_phenology = { 90.0f, 700.0f, 100.0f, true }; // March to June (Flora of China).
			return true;
		case PRESET_YELLOW_SORREL:
			r_phenology = { 60.0f, 1750.0f, 60.0f, false }; // February to October (Flora of China).
			return true;
		case PRESET_PASPALUM:
			r_phenology = { 280.0f, 1750.0f, 300.0f, false }; // May to October (Flora of China).
			return true;
		case PRESET_GOLDENROD:
			r_phenology = { 1150.0f, 1700.0f, -1.0f, true }; // August and September (Jang et al. 2012).
			return true;
		case PRESET_BUSH_CLOVER:
			r_phenology = { 900.0f, 1700.0f, -1.0f, true }; // July to September (Flora of China).
			return true;
		case PRESET_WOODRUFF:
			r_phenology = { 170.0f, 600.0f, 150.0f, true };
			return true;
		case PRESET_HERB_ROBERT:
			r_phenology = { 170.0f, 1650.0f, 150.0f, false };
			return true;
		case PRESET_BUTTERCUP:
			r_phenology = { 260.0f, 1050.0f, 200.0f, true };
			return true;
		case PRESET_SORREL:
			r_phenology = { 300.0f, 750.0f, 500.0f, true }; // Rust-red panicles stand into late summer.
			return true;
		case PRESET_YORKSHIRE_FOG:
			// May to August (Woodland Trust): degree days fitted to that window, as the sorrel's; the grey-pink seed
			// heads stand a few weeks before they shatter (an estimate).
			r_phenology = { 280.0f, 1450.0f, 300.0f, true };
			return true;
		case PRESET_FALSE_OAT_GRASS:
			// June to September (Stace): degree days fitted to that window as the fog's; the straw heads stand a month.
			r_phenology = { 600.0f, 2000.0f, 450.0f, true };
			return true;
		case PRESET_MEADOW_FOXTAIL:
			// April to June, the first meadow grass in head; the spikes brown and break up by midsummer (an estimate).
			r_phenology = { 160.0f, 750.0f, 350.0f, true };
			return true;
		case PRESET_TUFTED_HAIR_GRASS:
			// June to August; the bleached panicles stand through winter.
			r_phenology = { 600.0f, 1500.0f, -1.0f, true };
			return true;
		case PRESET_OX_EYE_DAISY:
			r_phenology = { 380.0f, 1500.0f, 250.0f, false }; // May to August, a few into September.
			return true;
		case PRESET_MEADOW_CRANESBILL:
			r_phenology = { 700.0f, 1700.0f, 400.0f, false }; // June to September.
			return true;
		case PRESET_RED_CAMPION:
			r_phenology = { 280.0f, 1000.0f, 400.0f, false }; // May and June chiefly.
			return true;
		case PRESET_CLOVER:
			r_phenology = { 450.0f, 1600.0f, 150.0f, false };
			return true;
		case PRESET_FOXGLOVE:
			r_phenology = { 500.0f, 1300.0f, -1.0f, true };
			return true;
		case PRESET_YARROW:
			r_phenology = { 500.0f, 1800.0f, -1.0f, false };
			return true;
		case PRESET_KNAPWEED:
			r_phenology = { 550.0f, 1650.0f, -1.0f, true };
			return true;
		case PRESET_WILD_CARROT:
			r_phenology = { 600.0f, 1700.0f, -1.0f, true }; // The "bird's nest" umbels stand all winter.
			return true;
		case PRESET_SCABIOUS:
			r_phenology = { 750.0f, 1700.0f, -1.0f, true };
			return true;
		case PRESET_THISTLE:
			r_phenology = { 800.0f, 1650.0f, -1.0f, true };
			return true;
		case PRESET_HEATHER:
			r_phenology = { 1150.0f, 1700.0f, -1.0f, true }; // August and September; brown bells all winter.
			return true;
		case PRESET_SAXIFRAGE:
			r_phenology = { 300.0f, 950.0f, 150.0f, true }; // May to July.
			return true;
		case PRESET_STONECROP:
			r_phenology = { 700.0f, 1150.0f, 200.0f, true }; // June and July.
			return true;
		case PRESET_THRIFT:
			r_phenology = { 250.0f, 1500.0f, -1.0f, false }; // April to September; papery heads stand.
			return true;
		case PRESET_MARSH_MARIGOLD:
			r_phenology = { 60.0f, 450.0f, 250.0f, true }; // March to May; the follicles into summer.
			return true;
		case PRESET_MEADOWSWEET:
			r_phenology = { 700.0f, 1650.0f, -1.0f, true }; // June to September; brown stalks all winter.
			return true;
		case PRESET_BUTTERBUR:
			r_phenology = { 40.0f, 330.0f, 150.0f, true }; // March to May, before the leaves.
			return true;
		case PRESET_COTTONGRASS:
			r_phenology = { 80.0f, 380.0f, 800.0f, true }; // April and May; the cotton heads into August.
			return true;
		case PRESET_BOG_ASPHODEL:
			r_phenology = { 900.0f, 1350.0f, -1.0f, true }; // July and August; orange capsules all winter.
			return true;
		case PRESET_SUNDEW:
			r_phenology = { 800.0f, 1300.0f, 200.0f, true }; // June to August.
			return true;
		case PRESET_MARRAM:
			r_phenology = { 950.0f, 1450.0f, -1.0f, true }; // July and August; bleached panicles all winter.
			return true;
		case PRESET_DRINN:
			r_phenology = { 250.0f, 900.0f, -1.0f, true }; // Late winter and spring in the Sahara; plumes stand on.
			return true;
		case PRESET_ESPARTO:
			r_phenology = { 200.0f, 650.0f, 350.0f, true }; // March and April in south-east Spain (Gasque and Garcia-Fayos 2003); seed shed May and June.
			return true;
		case PRESET_THATCHING_GRASS:
			r_phenology = { 450.0f, 2300.0f, 400.0f, false }; // Spring to autumn, a long flowering.
			return true;
		case PRESET_FIREWEED:
			r_phenology = { 1000.0f, 1700.0f, 500.0f, true }; // July to September; the pods split and the fluff blows into autumn.
			return true;
		case PRESET_FIRE_MOSS:
			r_phenology = { 200.0f, 1200.0f, -1.0f, true }; // Capsules ripen spring to summer and stand.
			return true;
		case PRESET_LYME_GRASS:
			r_phenology = { 750.0f, 1350.0f, -1.0f, true }; // June to August; straw spikes stand.
			return true;
		case PRESET_SEA_HOLLY:
			r_phenology = { 1000.0f, 1650.0f, -1.0f, true }; // July to September; the heads brown on the stems.
			return true;
		// Alpine plants flower soon after the snow melts, on small degree-day sums.
		case PRESET_MOSS_CAMPION:
			r_phenology = { 350.0f, 900.0f, 300.0f, false }; // June to August, on and off over the cushion.
			return true;
		case PRESET_PURPLE_SAXIFRAGE:
			r_phenology = { 100.0f, 450.0f, 300.0f, true }; // The first after the thaw, April to June.
			return true;
		case PRESET_MOUNTAIN_AVENS:
			r_phenology = { 350.0f, 900.0f, 900.0f, true }; // June to August; the feathery plumes into autumn.
			return true;
		case PRESET_ALPINE_SEDGE:
			r_phenology = { 500.0f, 900.0f, -1.0f, true }; // July; brown spikes stand.
			return true;
		case PRESET_DWARF_WILLOW:
			r_phenology = { 400.0f, 800.0f, 300.0f, true }; // June and July catkins.
			return true;
		case PRESET_CREEPING_WILLOW:
			r_phenology = { 150.0f, 450.0f, 350.0f, true }; // April and May catkins; the woolly capsules into July.
			return true;
		case PRESET_ALPINE_TOADFLAX:
			r_phenology = { 450.0f, 1400.0f, 300.0f, false }; // June to September.
			return true;
		// Salt marsh and shingle (Stace 2019): the marsh flowers late, the shingle from early summer.
		case PRESET_GLASSWORT:
			r_phenology = { 1500.0f, 2200.0f, -1.0f, true }; // August and September; the dead plants stand.
			return true;
		case PRESET_CORD_GRASS:
			r_phenology = { 1400.0f, 2300.0f, -1.0f, true }; // July to November; spikes stand into winter.
			return true;
		case PRESET_SEA_ASTER:
			r_phenology = { 1300.0f, 2500.0f, 400.0f, false }; // July to October.
			return true;
		case PRESET_SEA_LAVENDER:
			r_phenology = { 1300.0f, 2000.0f, -1.0f, true }; // July to September; papery calyces stand.
			return true;
		case PRESET_SEA_KALE:
			r_phenology = { 600.0f, 1000.0f, 900.0f, true }; // June; then the round pods.
			return true;
		case PRESET_SEA_CAMPION:
			r_phenology = { 450.0f, 1700.0f, 300.0f, false }; // May to August.
			return true;
		case PRESET_HORNED_POPPY:
			r_phenology = { 700.0f, 1900.0f, 600.0f, false }; // June to September; the horns after.
			return true;
		case PRESET_CORN_POPPY:
			r_phenology = { 550.0f, 1500.0f, 500.0f, false }; // Late May to August; the capsules stand.
			return true;
		case PRESET_CORNFLOWER:
			r_phenology = { 650.0f, 1550.0f, 400.0f, false }; // June to August.
			return true;
		case PRESET_MAYWEED:
			r_phenology = { 650.0f, 2000.0f, 300.0f, false }; // June to October.
			return true;
		case PRESET_COW_PARSLEY:
			r_phenology = { 250.0f, 650.0f, 600.0f, true }; // April to early June; dead stalks into summer.
			return true;
		case PRESET_GROUND_IVY:
			r_phenology = { 50.0f, 450.0f, 100.0f, true }; // March to May, among the first of the floor.
			return true;
		case PRESET_BELL_HEATHER:
			r_phenology = { 900.0f, 1750.0f, -1.0f, true }; // July to September, before heather; brown bells stand.
			return true;
		case PRESET_CROSS_LEAVED_HEATH:
			r_phenology = { 900.0f, 1750.0f, -1.0f, true }; // July to September.
			return true;
		// Mediterranean scrub: windows in the degree days of a mild coastal year (a January near
		// 11 C runs some 6 a day: about 350 by March, 900 by May, 1,700 by July).
		case PRESET_ROSEMARY:
			r_phenology = { 0.0f, 900.0f, 200.0f, false }; // Winter to spring, on and off.
			return true;
		case PRESET_FRENCH_LAVENDER:
			r_phenology = { 300.0f, 1300.0f, 600.0f, true }; // March to June; the bracts fade on the heads.
			return true;
		case PRESET_THYME:
			r_phenology = { 600.0f, 1500.0f, 400.0f, true }; // April to June.
			return true;
		case PRESET_SAGE_ROCKROSE:
			r_phenology = { 550.0f, 1100.0f, -1.0f, true }; // April and May; the capsules stand.
			return true;
		default:
			return false;
	}
}

PlantGenerator::Bloom PlantGenerator::_bloom_stage(Preset p_preset, float p_forcing, int p_day, float p_u, float p_u2, float *r_progress, float *r_dead) {
	if (r_progress) {
		*r_progress = -1.0f;
	}
	float dead = 0.0f;
	if (!r_dead) {
		r_dead = &dead;
	}
	*r_dead = 0.0f;
	Phenology ph;
	if (!_phenology(p_preset, ph)) {
		return BLOOM_FLOWER;
	}
	const float span = MAX(ph.end - ph.onset, 1.0f);
	if (p_forcing < ph.onset) {
		// Before this year's flowers: last year's seed stalks still standing early in the year, fewer
		// as winter storms and snow flatten them, none by June.
		if (ph.hold < 0.0f && p_day > 0 && p_day < 150 && p_u2 < 0.6f * (1.0f - float(p_day) / 150.0f)) {
			*r_dead = 1.0f;
			return BLOOM_SEED;
		}
		return BLOOM_NONE;
	}
	if (ph.flush) {
		const float open = ph.onset + 0.55f * p_u * span;
		const float shut = open + 0.45f * span;
		if (p_forcing < open) {
			return BLOOM_NONE;
		}
		if (p_forcing < shut) {
			if (r_progress) {
				*r_progress = (p_forcing - open) / (shut - open);
			}
			return BLOOM_FLOWER;
		}
		// Stems die back over some 400 degree days (four to six weeks) after their flowers.
		*r_dead = CLAMP((p_forcing - shut) / 400.0f, 0.0f, 1.0f);
		return (ph.hold < 0.0f || p_forcing - shut < ph.hold) ? BLOOM_SEED : BLOOM_NONE;
	}
	if (p_forcing < ph.onset + 0.1f * p_u * span) {
		return BLOOM_NONE;
	}
	if (p_forcing <= ph.end) {
		const float seed_share = 0.25f * MIN((p_forcing - ph.onset) / (0.2f * span), 1.0f);
		if (r_progress) {
			*r_progress = 0.5f;
		}
		return p_u2 < seed_share ? BLOOM_SEED : BLOOM_FLOWER;
	}
	*r_dead = CLAMP((p_forcing - ph.end) / 300.0f, 0.0f, 1.0f);
	return (ph.hold < 0.0f || p_forcing - ph.end < ph.hold * (0.5f + p_u)) ? BLOOM_SEED : BLOOM_NONE;
}

PlantGenerator::Bloom PlantGenerator::_bloom(bool p_mixed_seed, float *r_progress, float *r_dead) {
	const uint32_t h = hash_murmur3_one_32(bloom_serial++, hash_murmur3_one_32(uint32_t(seed) * 131u + uint32_t(preset) + 0x5EEDu));
	if (bloom_forcing < 0.0f) {
		if (r_progress) {
			*r_progress = -1.0f;
		}
		if (r_dead) {
			*r_dead = 0.0f;
		}
		return p_mixed_seed ? BLOOM_SEED : BLOOM_FLOWER;
	}
	const float u = float(h & 0xFFFFu) / 65535.0f;
	const float u2 = float(h >> 16) / 65535.0f;
	return _bloom_stage(preset, bloom_forcing, bloom_day, u, u2, r_progress, r_dead);
}

PlantGenerator::Wither::Wither(PlantGenerator *p_generator, float p_dead) :
		generator(p_generator), dead(p_dead) {
	for (int i = 0; i < SURFACE_MAX; i++) {
		from[i] = generator->builders[i].colors.size();
	}
}

PlantGenerator::Wither::~Wither() {
	if (dead <= 0.0f) {
		return;
	}
	// The vertex alpha is the shader's dead tissue (1 - alpha): yellowing, then browning to
	// dead_color with the texture's pattern kept, less light through, matte.
	for (int i = 0; i < SURFACE_MAX; i++) {
		if (generator->preset == PRESET_BANK_ROOTS || generator->preset == PRESET_BANK_ROOTS_WOODY || generator->preset == PRESET_HAY_BALE) {
			continue; // Roots: no tissue that yellows with the season.
		}
		if (i == SURFACE_CENTRE && generator->preset == PRESET_THISTLE) {
			continue; // Thistledown: dry pappus, white.
		}
		const Preset pr = generator->preset;
		if (i == SURFACE_CENTRE && (pr == PRESET_ANTHILL || pr == PRESET_WOOD_ANT_NEST || pr == PRESET_MOLEHILL || pr == PRESET_ROOTED_SOD || pr == PRESET_LEAF_BANK || pr == PRESET_FLOOD_WRACK || pr == PRESET_TURF_LIP || pr == PRESET_COW_PAT || pr == PRESET_HORSE_DUNG || pr == PRESET_DEER_PELLETS)) {
			continue; // Soil and thatch: nothing to wither.
		}
		PackedColorArray &c = generator->builders[i].colors;
		for (int k = from[i]; k < c.size(); k++) {
			Color v = c[k];
			v.a = MIN(v.a, 1.0f - dead);
			c.write[k] = v;
		}
	}
}

void PlantGenerator::set_season(const Dictionary &p_season) {
	season = p_season;
	bloom_forcing = p_season.has("forcing") ? float(p_season["forcing"]) : -1.0f;
	bloom_day = p_season.has("day_of_year") ? int(p_season["day_of_year"]) : 0;
}

// The population's shares (x: no flowers, y: in flower, z: in seed) on a season's day: for tests,
// and for callers to tell when a species' look has moved enough to generate it again.
Vector3 PlantGenerator::get_bloom_shares(Preset p_preset, const Dictionary &p_season) {
	if (!p_season.has("forcing")) {
		return Vector3(0.0f, 1.0f, 0.0f);
	}
	const float forcing = p_season["forcing"];
	const int day = p_season.has("day_of_year") ? int(p_season["day_of_year"]) : 0;
	Vector3 shares;
	const int n = 32;
	for (int i = 0; i < n; i++) {
		for (int j = 0; j < n; j++) {
			const Bloom b = _bloom_stage(p_preset, forcing, day, (i + 0.5f) / n, (j + 0.5f) / n, nullptr);
			shares[int(b)] += 1.0f / float(n * n);
		}
	}
	return shares;
}

// Meadow flowers grow in drifts within drifts (multilevel clustering, Lane and Prusinkiewicz 2002): clonal spread
// (creeping buttercup's stolons, clover's runners, yarrow's rhizomes) and seed falling close to the parent (most
// propagules land near the mother plant: Oecologia 158, 2008) build clumps of a few metres, and the field's soil and
// history (damp hollows, a dry bank, an old disturbance) sets which flower dominates over tens of metres, as in the
// yellow buttercup or white ox-eye stretches of a hay meadow. Sizes: the creeping, lawn and pasture flowers the
// smaller, the tall flowers of dry and old meadows the larger, poppies of disturbed ground the largest.
float PlantGenerator::get_flower_drift(int p_preset) {
	switch (p_preset) {
		case PRESET_CLOVER:
			return 25.0f;
		case PRESET_DAISY:
		case PRESET_DANDELION:
		case PRESET_YARROW:
		case PRESET_RED_CAMPION:
			return 35.0f;
		case PRESET_BUTTERCUP:
		case PRESET_SORREL:
		case PRESET_MEADOW_CRANESBILL:
			return 45.0f;
		case PRESET_OX_EYE_DAISY:
		case PRESET_KNAPWEED:
		case PRESET_SCABIOUS:
		case PRESET_WILD_CARROT:
			return 60.0f;
		case PRESET_WILD_GARLIC:
			return 40.0f;
		case PRESET_BLUEBELL:
			return 60.0f;
		case PRESET_CORN_POPPY:
		case PRESET_CORNFLOWER:
			return 80.0f;
		default:
			return 0.0f;
	}
}

// Wind-pollinated plants hold ripe pollen in dangling anthers that a jolt empties (Urzay et al. 2009).
// Relative amounts: reedmace and the meadow grasses shed clouds, sedges and rushes less.
float PlantGenerator::get_pollen_amount(Preset p_preset) {
	switch (p_preset) {
		case PRESET_CATTAIL:
			return 1.0f;
		case PRESET_COCKSFOOT:
		case PRESET_TIMOTHY:
		case PRESET_YORKSHIRE_FOG:
		case PRESET_FALSE_OAT_GRASS:
		case PRESET_MEADOW_FOXTAIL:
		case PRESET_TUFTED_HAIR_GRASS:
			return 0.9f;
		case PRESET_REED:
		case PRESET_NETTLE:
			return 0.7f;
		case PRESET_MARRAM:
		case PRESET_LYME_GRASS:
		case PRESET_DRY_GRASS:
		case PRESET_CORD_GRASS:
		case PRESET_DRINN:
		case PRESET_ESPARTO:
		case PRESET_THATCHING_GRASS:
		case PRESET_BURNT_TUSSOCK:
			return 0.6f;
		case PRESET_DOCK:
		case PRESET_PLANTAIN:
		case PRESET_SORREL:
			return 0.5f;
		case PRESET_SEDGE:
		case PRESET_NODDING_SEDGE:
		case PRESET_ALPINE_SEDGE:
			return 0.4f;
		case PRESET_RUSH:
		case PRESET_COTTONGRASS:
			return 0.25f;
		default:
			return 0.0f;
	}
}

float PlantGenerator::get_pollen_release(Preset p_preset, const Dictionary &p_season) {
	if (get_pollen_amount(p_preset) <= 0.0f) {
		return 0.0f;
	}
	Phenology ph;
	if (_phenology(p_preset, ph)) {
		return get_bloom_shares(p_preset, p_season).y;
	}
	// No flowering window in the look: the anthesis months by day of year (Stace 2019; northern
	// temperate). Grasses late May to July, nettle and docks June to September, plantain May to August.
	if (!p_season.has("day_of_year")) {
		return 1.0f;
	}
	const float day = float(int(p_season["day_of_year"]));
	float a = 145.0f, b = 210.0f;
	switch (p_preset) {
		case PRESET_NETTLE:
		case PRESET_DOCK:
			a = 160.0f;
			b = 260.0f;
			break;
		case PRESET_PLANTAIN:
			a = 130.0f;
			b = 235.0f;
			break;
		case PRESET_CATTAIL:
		case PRESET_REED:
			a = 170.0f;
			b = 240.0f;
			break;
		default:
			break;
	}
	const float ramp = 12.0f;
	return Math::smoothstep(a - ramp, a + ramp, day) * (1.0f - Math::smoothstep(b - ramp, b + ramp, day));
}

// Trampling resistance by growth form (Cole 1995, J. Appl. Ecol. 32; Cole and Monz 2002; Liddle
// 1997, ch. 4): passes a year that halve a plant's cover. Tufted and creeping grasses, sedges and
// flat rosettes ("path weeds": plantain, daisy, dandelion, clover) resist and recover; mosses
// middling; erect forbs, ferns and dwarf shrubs (heather, bilberry) break, and fragile things
// (seedlings, mushrooms, sphagnum, sundew) go first. Litter is trodden into the soil. 0: not
// trampled (water plants, unknown presets).
float PlantGenerator::get_trample_resistance(Preset p_preset) {
	switch (p_preset) {
		case PRESET_PLANTAIN:
			return 1000.0f;
		case PRESET_DANDELION:
		case PRESET_DAISY:
			return 600.0f;
		case PRESET_GROUND_IVY: // Creeping runners rooting at the nodes, as clover.
		case PRESET_CLOVER:
		case PRESET_GRAZED_LAWN: // Bent and red fescue lawns take treading as they take grazing.
			return 500.0f;
		case PRESET_SEDGE:
		case PRESET_NODDING_SEDGE:
		case PRESET_COCKSFOOT:
		case PRESET_DRY_GRASS:
		case PRESET_ALPINE_SEDGE:
		case PRESET_CORD_GRASS:
			return 300.0f;
		case PRESET_TIMOTHY:
		case PRESET_YORKSHIRE_FOG:
		case PRESET_FALSE_OAT_GRASS:
		case PRESET_MEADOW_FOXTAIL:
		case PRESET_TUFTED_HAIR_GRASS:
		case PRESET_RUSH:
		case PRESET_LEAF_LITTER:
		case PRESET_NEEDLE_LITTER:
		case PRESET_TWIGS:
			return 250.0f;
		case PRESET_YARROW:
			return 200.0f; // A creeping, low-rosette forb: the toughest of the meadow herbs.
		case PRESET_BUTTERCUP:
		case PRESET_PINCUSHION_MOSS:
		case PRESET_MOSS:
		case PRESET_FEATHER_MOSS:
		case PRESET_THRIFT:
		case PRESET_MARRAM:
		case PRESET_LYME_GRASS:
		case PRESET_DRINN:
		case PRESET_ESPARTO:
		case PRESET_THATCHING_GRASS:
			return 150.0f;
		case PRESET_CHARRED_STEMS:
			return 5.0f; // Brittle charcoal snaps underfoot.
		case PRESET_FIREWEED:
			return 30.0f; // Tall erect forb.
		case PRESET_FIRE_MOSS:
			return 60.0f;
		case PRESET_REINDEER_LICHEN:
			return 5.0f; // Dry lichen crumbles underfoot and regrows a few millimetres a year (Kumpula 2001).
		case PRESET_BURNT_TUSSOCK:
			return 150.0f;
		case PRESET_ROOTED_SOD:
			return 40.0f; // Loose clods break up underfoot.
		case PRESET_MOLEHILL:
			return 25.0f; // Loose soil spreads underfoot and is trodden flat.
		case PRESET_LEAF_BANK:
			return 20.0f; // Loose leaves kicked about and trodden flat.
		case PRESET_FLOOD_WRACK:
			return 20.0f; // Loose straw and sticks kicked about.
		case PRESET_TURF_LIP:
			return 30.0f; // An overhanging sod lip breaks off under a foot at the edge.
		case PRESET_BANK_ROOTS:
		case PRESET_BANK_ROOTS_WOODY:
			return 1000.0f; // On the face, out of a foot's way.
		case PRESET_HAY_BALE:
			return 100000.0f; // Half a tonne of hay: nothing tramples it.
		case PRESET_COW_PAT:
		case PRESET_HORSE_DUNG:
		case PRESET_DEER_PELLETS:
			return 15.0f; // Squashed and spread underfoot.
		case PRESET_DUNG_ROUGH:
			return 300.0f; // A tussocky grass sward.
		case PRESET_ANTHILL:
			return 120.0f; // Firm and grassed; worn down only on busy paths (King 1977: none on tracks).
		case PRESET_WOOD_ANT_NEST:
			return 15.0f; // Thatch scatters when trodden or wallowed in.
		case PRESET_SOIL_CRUST:
			return 2.0f; // A few passes break it, and it takes decades to heal (Belnap and Lange 2003).
		case PRESET_DESERT_ANNUALS:
			return 100.0f;
		case PRESET_DOCK:
		case PRESET_STONECROP:
		case PRESET_COTTONGRASS:
			return 100.0f;
		case PRESET_SORREL:
		case PRESET_VIOLET:
		case PRESET_THYME:
		case PRESET_MAYWEED: // Gateways and tracks: it takes some treading.
		case PRESET_IVY:
		case PRESET_SEA_PURSLANE:
		case PRESET_GLASSWORT:
			return 80.0f;
		case PRESET_THISTLE:
		case PRESET_KNAPWEED:
		case PRESET_CROWBERRY:
		case PRESET_MOUNTAIN_AVENS:
		case PRESET_LIVERWORT:
		case PRESET_BOG_ASPHODEL:
		case PRESET_SEA_ASTER:
		case PRESET_SEA_LAVENDER:
		case PRESET_SEA_CAMPION:
			return 60.0f;
		case PRESET_SCABIOUS:
		case PRESET_WILD_CARROT:
		case PRESET_WOOD_SORREL:
		case PRESET_MARSH_MARIGOLD:
		case PRESET_BRAMBLE:
		case PRESET_JUTE_RASPBERRY:
		case PRESET_RASPBERRY:
		case PRESET_DWARF_WILLOW:
		case PRESET_CREEPING_WILLOW:
		case PRESET_MOSS_CAMPION:
		case PRESET_SAXIFRAGE:
		case PRESET_PURPLE_SAXIFRAGE:
		case PRESET_ALPINE_TOADFLAX:
		case PRESET_SEA_HOLLY:
		case PRESET_HORNED_POPPY:
		case PRESET_SEA_KALE:
		case PRESET_CORN_POPPY:
		case PRESET_CORNFLOWER:
			return 50.0f;
		case PRESET_NETTLE:
		case PRESET_MUGWORT:
		case PRESET_HERB_ROBERT:
		case PRESET_WOODRUFF:
		case PRESET_WOOD_ANEMONE:
		case PRESET_BLUEBELL:
		case PRESET_WILD_GARLIC:
		case PRESET_MEADOWSWEET:
		case PRESET_BUTTERBUR:
		case PRESET_HEATHER:
		case PRESET_BELL_HEATHER:
		case PRESET_CROSS_LEAVED_HEATH:
		case PRESET_ROSEMARY:
		case PRESET_FRENCH_LAVENDER:
		case PRESET_SAGE_ROCKROSE:
		case PRESET_REED:
		case PRESET_SILVER_GRASS:
		case PRESET_CATTAIL:
		case PRESET_COW_PARSLEY:
			return 40.0f;
		case PRESET_FERN:
		case PRESET_BRACKEN:
		case PRESET_BILBERRY:
		case PRESET_FOXGLOVE:
		case PRESET_PARSLEY_FERN:
		case PRESET_SPLEENWORT:
		case PRESET_SPHAGNUM:
		case PRESET_FLY_AGARIC:
		case PRESET_CEP:
		case PRESET_CHANTERELLE:
		case PRESET_BRITTLEGILL:
		case PRESET_CLOUDED_AGARIC:
		case PRESET_HONEY_FUNGUS:
		case PRESET_FAIRY_RING_MUSHROOM:
			return 30.0f;
		case PRESET_SHEET_WEB:
		case PRESET_ORB_WEB:
			return 2.0f; // Torn by anything passing.
		case PRESET_SEEDLING:
		case PRESET_SUNDEW:
			return 20.0f;
		default:
			return 0.0f;
	}
}

// Years a preset takes to full cover after a fire (docs/ideas/vegetation.md, "Burnt ground and regrowth"): its share of
// a stand on burnt ground rises from none to full over them (PlantSpecies.burn_recovery). Grasses and sedges resprout
// from their crowns within weeks (Grime et al. 2007) but close over about two years (Parker et al. 2024: a year after a
// grassland megafire bare ground +59%, recovered by 2.5 years); bracken from its rhizomes in one; herbs in
// one to two; heaths through the pioneer phase into building, 6 to 10 (Gimingham 1972); woodland mosses and lichens
// need shade and a decade or more; litter takes some years to build up again; soil crust decades (Belnap and Lange
// 2003). 0: not touched by fire (water plants, and the burn presets, placed by RULE_BURN_AGE).
float PlantGenerator::get_burn_recovery(Preset p_preset) {
	if (is_mushroom(p_preset)) {
		return 5.0f;
	}
	switch (p_preset) {
		case PRESET_BAMBOO:
			return 3.0f; // New culms from the surviving rhizomes reach full height in a season; the grove closes in a few.
		case PRESET_WATER_LILY:
		case PRESET_RIVER_MOSS:
		case PRESET_FIREWEED:
		case PRESET_FIRE_MOSS:
		case PRESET_CHARRED_STEMS:
		case PRESET_BURNT_TUSSOCK:
		case PRESET_ROOTED_SOD:
		case PRESET_ANTHILL:
		case PRESET_WOOD_ANT_NEST:
		case PRESET_MOLEHILL:
		case PRESET_COW_PAT:
		case PRESET_HORSE_DUNG:
		case PRESET_DEER_PELLETS:
		case PRESET_SHEET_WEB:
		case PRESET_ORB_WEB:
		case PRESET_FLOOD_WRACK:
		case PRESET_TURF_LIP:
		case PRESET_BANK_ROOTS:
		case PRESET_BANK_ROOTS_WOODY:
		case PRESET_HAY_BALE:
		case PRESET_MAX:
			return 0.0f;
		case PRESET_SEDGE:
		case PRESET_NODDING_SEDGE:
		case PRESET_DUNG_ROUGH:
		case PRESET_COCKSFOOT:
		case PRESET_GRAZED_LAWN:
		case PRESET_TIMOTHY:
		case PRESET_YORKSHIRE_FOG:
		case PRESET_FALSE_OAT_GRASS:
		case PRESET_MEADOW_FOXTAIL:
		case PRESET_TUFTED_HAIR_GRASS:
		case PRESET_DRY_GRASS:
		case PRESET_REED:
		case PRESET_CATTAIL:
		case PRESET_RUSH:
		case PRESET_COTTONGRASS:
		case PRESET_MARRAM:
		case PRESET_LYME_GRASS:
		case PRESET_ALPINE_SEDGE:
		case PRESET_CORD_GRASS:
		case PRESET_DRINN:
		case PRESET_ESPARTO:
		case PRESET_THATCHING_GRASS:
		case PRESET_SILVER_GRASS:
		case PRESET_DESERT_ANNUALS:
			return 2.0f; // Resprout in weeks, but a year on bare ground is up by half; largely closed by 2.5 (Parker et al. 2024).
		case PRESET_BRACKEN:
		case PRESET_NETTLE:
		case PRESET_MUGWORT:
		case PRESET_BRAMBLE:
		case PRESET_JUTE_RASPBERRY:
		case PRESET_RASPBERRY:
			return 1.2f;
		case PRESET_HEATHER:
		case PRESET_BELL_HEATHER:
		case PRESET_CROSS_LEAVED_HEATH:
		case PRESET_CROWBERRY:
			return 8.0f;
		case PRESET_BILBERRY:
			return 4.0f; // Resprouts from its rhizomes.
		case PRESET_ROSEMARY:
		case PRESET_FRENCH_LAVENDER:
		case PRESET_THYME:
		case PRESET_SAGE_ROCKROSE:
			return 5.0f; // Seeders after the first autumn rains (Calvo et al.).
		case PRESET_DWARF_WILLOW:
		case PRESET_MOUNTAIN_AVENS:
		case PRESET_MOSS_CAMPION:
		case PRESET_PURPLE_SAXIFRAGE:
			return 15.0f; // Slow alpine cushions and mats.
		case PRESET_CREEPING_WILLOW:
			return 4.0f; // Resprouts from its buried stems.
		case PRESET_MOSS:
		case PRESET_FEATHER_MOSS:
		case PRESET_PINCUSHION_MOSS:
		case PRESET_SPHAGNUM:
		case PRESET_LIVERWORT:
			return 10.0f;
		case PRESET_LEAF_LITTER:
		case PRESET_LEAF_BANK:
		case PRESET_NEEDLE_LITTER:
		case PRESET_TWIGS:
			return 3.0f;
		case PRESET_SOIL_CRUST:
			return 30.0f;
		case PRESET_REINDEER_LICHEN:
			return 40.0f; // 30 to 60 years back to a carpet after fire (Schulten 1985; Kumpula et al. 2000).
		case PRESET_IVY:
		case PRESET_FERN:
		case PRESET_PARSLEY_FERN:
		case PRESET_SPLEENWORT:
		case PRESET_WOOD_SORREL:
		case PRESET_WOODRUFF:
		case PRESET_WOOD_ANEMONE:
		case PRESET_BLUEBELL:
		case PRESET_WILD_GARLIC:
			return 4.0f; // Woodland herbs wait for the shade to return.
		default:
			return 1.5f; // Herbs: from rootstocks and the seed bank.
	}
}

// What shows of one plant of the small ground presets (m), for the pixel reach (vegetation_detail.h;
// docs/ideas/ground-detail-vegetation.md): a fallen leaf's or a twig's length, a moss cushion's or a
// rosette's width, a seedling's height; 0 for the rest, which keep their hand-set range.
static float _preset_detail_size(PlantGenerator::Preset p_preset) {
	using P = PlantGenerator;
	switch (p_preset) {
		case P::PRESET_LEAF_LITTER:
			return 0.1f;
		case P::PRESET_NEEDLE_LITTER:
			return 0.05f;
		case P::PRESET_TWIGS:
			return 0.12f;
		case P::PRESET_MOSS:
		case P::PRESET_RIVER_MOSS:
		case P::PRESET_SPHAGNUM:
			return 0.06f;
		case P::PRESET_FEATHER_MOSS:
		case P::PRESET_PINCUSHION_MOSS:
		case P::PRESET_REINDEER_LICHEN:
			return 0.08f;
		case P::PRESET_LIVERWORT:
		case P::PRESET_STONECROP:
		case P::PRESET_SUNDEW:
		case P::PRESET_PURPLE_SAXIFRAGE:
			return 0.04f;
		case P::PRESET_SAXIFRAGE:
		case P::PRESET_MOSS_CAMPION:
			return 0.05f;
		case P::PRESET_CLOVER:
		case P::PRESET_THYME:
			return 0.06f;
		case P::PRESET_WOOD_SORREL:
		case P::PRESET_VIOLET:
		case P::PRESET_GROUND_IVY:
		case P::PRESET_DESERT_ANNUALS:
			return 0.07f;
		case P::PRESET_SOIL_CRUST:
		case P::PRESET_FIRE_MOSS:
			return 0.1f;
		case P::PRESET_SEEDLING:
			return 0.15f;
		default:
			return 0.0f;
	}
}

void PlantGenerator::tag_species(const Ref<Resource> &p_species, Preset p_preset) {
	if (p_species.is_null()) {
		return;
	}
	p_species->set_meta("plant_preset", int(p_preset));
	PlantSpecies *sp = Object::cast_to<PlantSpecies>(p_species.ptr());
	if (sp && sp->get_trample_resistance() <= 0.0f) {
		sp->set_trample_resistance(get_trample_resistance(p_preset));
	}
	if (sp && sp->get_detail_size() <= 0.0f) {
		sp->set_detail_size(_preset_detail_size(p_preset));
	}
	if (sp && sp->get_burn_recovery() <= 0.0f) {
		sp->set_burn_recovery(get_burn_recovery(p_preset));
	}
	const float pollen = get_pollen_amount(p_preset);
	if (pollen > 0.0f) {
		p_species->set_meta("pollen", pollen);
	}
}

static float smoothstep_f(float p_a, float p_b, float p_x) {
	return Math::smoothstep(p_a, p_b, p_x);
}

// Fern fronds through the year (docs/ideas/vegetation-seasons.md, step 3). Without a season: one
// set of full green fronds, as before. p_emerge, p_unroll: degree days to the first croziers and
// from there to full fronds; p_onset, p_span: the senescence sum (Delpierre et al. 2009, as the
// trees use it) over which they yellow and die. A day below -1 C mean in autumn kills them.
PlantGenerator::FrondSeason PlantGenerator::_frond_season(float p_emerge, float p_unroll, float p_onset, float p_span) const {
	FrondSeason fs;
	if (bloom_forcing < 0.0f) {
		return fs;
	}
	const float senescence = season.get("senescence", 0.0f);
	const float temperature = season.get("temperature", 10.0f);
	const float snow = season.get("snow_depth", 0.0f);
	fs.unfurl = CLAMP((bloom_forcing - p_emerge) / p_unroll, 0.0f, 1.0f);
	fs.dead = CLAMP((senescence - p_onset) / p_span, 0.0f, 1.0f);
	if (bloom_day > 240 && temperature < -1.0f) {
		fs.dead = 1.0f;
	}
	// Dead fronds stand russet for some weeks, then lodge as the winter's storms and the snow
	// come (Watt 1976): by the senescence summed after they died, not by their colour.
	const float since = senescence - (p_onset + p_span);
	fs.lodge = CLAMP(0.6f * smoothstep_f(20.0f, 160.0f, since) * fs.dead + snow / 0.15f, 0.0f, 1.0f);
	if (bloom_day > 0 && bloom_day < 200 && fs.unfurl < 1.0f) {
		// Last year's fronds, flattened by winter, until the new ones close over them.
		fs.old_share = 1.0f - fs.unfurl;
		fs.old_lodge = CLAMP(0.6f + float(bloom_day) / 150.0f + snow / 0.15f, 0.0f, 1.0f);
	}
	if (fs.unfurl <= 0.0f && fs.old_share <= 0.0f) {
		fs.old_share = 1.0f; // Never bare: some dead fronds lie on the crown.
		fs.old_lodge = 1.0f;
	}
	return fs;
}

// Spring ephemerals are above ground only part of the year: wood anemone shoots in late winter,
// flowers, and its leaves yellow and die down by early summer (Shirreffs 1985).
float PlantGenerator::get_presence(Preset p_preset, const Dictionary &p_season) {
	if (is_mushroom(p_preset)) {
		return _mushroom_presence(p_preset, p_season);
	}
	if (is_silk(p_preset)) {
		// Webs: money spiders' sheets from spring, most in autumn when the young have grown (Bristowe 1958: over a
		// million an acre August to December); garden spiders' orbs late July to October. Snow ends them.
		if (!p_season.has("day_of_year")) {
			return 1.0f;
		}
		const float day = p_season["day_of_year"];
		float w = p_preset == PRESET_ORB_WEB ? smoothstep_f(195.0f, 225.0f, day) * (1.0f - smoothstep_f(290.0f, 310.0f, day))
											 : smoothstep_f(60.0f, 100.0f, day) * (1.0f - smoothstep_f(330.0f, 350.0f, day)) * Math::lerp(0.3f, 1.0f, smoothstep_f(200.0f, 240.0f, day));
		if (float(p_season.get("snow_depth", 0.0f)) > 0.02f) {
			w = 0.0f;
		}
		return w;
	}
	if (!p_season.has("forcing") || (p_preset != PRESET_WOOD_ANEMONE && p_preset != PRESET_BLUEBELL && p_preset != PRESET_WILD_GARLIC)) {
		return 1.0f;
	}
	const float forcing = p_season["forcing"];
	// Spring ephemerals of the woods: up in late winter, gone once the canopy has closed (bluebell leaves die back in
	// June, ramsons' by early July: Grime, Hodgson and Hunt 2007).
	if (p_preset == PRESET_BLUEBELL) {
		return smoothstep_f(5.0f, 30.0f, forcing) * (1.0f - smoothstep_f(800.0f, 950.0f, forcing));
	}
	if (p_preset == PRESET_WILD_GARLIC) {
		return smoothstep_f(10.0f, 40.0f, forcing) * (1.0f - smoothstep_f(780.0f, 900.0f, forcing));
	}
	return smoothstep_f(15.0f, 40.0f, forcing) * (1.0f - smoothstep_f(650.0f, 720.0f, forcing));
}

// Mushrooms fruit in a season (British and central European field guides: chanterelle June to
// November, brittlegill July to November, fly agaric, cep and honey fungus August or September to
// November, clouded agaric September to December), in flushes after rain: the soil's moisture
// (WeatherMap3D's water balance) gates them, and frost and snow end them. Without a season: all
// present, as other plants.
float PlantGenerator::_mushroom_presence(Preset p_preset, const Dictionary &p_season) {
	if (!p_season.has("day_of_year")) {
		return 1.0f;
	}
	float from = 225.0f, to = 320.0f; // Mid August to mid November.
	switch (p_preset) {
		case PRESET_CHANTERELLE:
			from = 170.0f;
			to = 320.0f;
			break;
		case PRESET_FAIRY_RING_MUSHROOM:
			from = 140.0f; // Late May to November, a flush after each good rain (Phillips 2006).
			to = 320.0f;
			break;
		case PRESET_BRITTLEGILL:
			from = 195.0f;
			to = 320.0f;
			break;
		case PRESET_CEP:
			from = 215.0f;
			to = 300.0f;
			break;
		case PRESET_CLOUDED_AGARIC:
			from = 250.0f;
			to = 345.0f;
			break;
		default:
			break;
	}
	const float day = p_season["day_of_year"];
	const float ramp = 14.0f;
	float w = smoothstep_f(from - ramp, from + ramp, day) * (1.0f - smoothstep_f(to - ramp, to + ramp, day));
	// The main flush in autumn: fewer at the season's edges in summer.
	w *= Math::lerp(0.35f, 1.0f, smoothstep_f(200.0f, 250.0f, day));
	if (p_season.has("soil_moisture")) {
		w *= smoothstep_f(0.1f, 0.3f, float(p_season["soil_moisture"])); // Only a dry spell stops them.
	}
	if (float(p_season.get("temperature", 10.0f)) < -1.0f || float(p_season.get("snow_depth", 0.0f)) > 0.02f) {
		w = 0.0f;
	}
	return w;
}

static Transform3D stem_base(float p_azimuth, float p_elevation) {
	return Transform3D(organ_frame(polar_dir(p_azimuth, p_elevation), Vector3(0, 1, 0)), Vector3());
}

// Rosette: leaves at the golden angle around the base; outer (older) leaves longer and flatter,
// inner ones shorter and more upright: size and angle as functions of position (Prusinkiewicz 2001).
void PlantGenerator::_build_dandelion() {
	const int leaves = int(_rand(9.0f, 16.0f));
	const float spin = _rand(0.0f, Math::TAU);
	const float big = _rand(0.13f, 0.22f);
	for (int i = 0; i < leaves; i++) {
		const float u = float(i) / leaves;
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = big * (1.0f - 0.45f * u) * _rand(0.85f, 1.1f);
		l.width = l.length * _rand(0.18f, 0.24f);
		l.petiole = 0.12f;
		l.fold = 0.25f;
		l.bend = _rand(0.4f, 0.9f);
		l.twist = _rand(-0.3f, 0.3f);
		l.lobes = int(_rand(4.0f, 7.0f));
		l.lobe_depth = _rand(0.35f, 0.65f);
		l.segments = 9;
		const float elev = Math::lerp(0.2f, 0.75f, u) + _rand(-0.08f, 0.08f);
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, elev), Vector3(0, 1, 0)), Vector3(0, 0.004f, 0)), l, 0.0f, Math::lerp(0.75f, 1.0f, 1.0f - u));
	}
	const int stalks = rng.randf() < 0.6f ? 1 : 2;
	for (int s = 0; s < stalks; s++) {
		const Bloom bloom = _bloom();
		if (bloom == BLOOM_NONE) {
			continue;
		}
		const float draw_1 = _rand(-0.25f, 0.25f);
		const float draw_2 = _rand(0.16f, 0.3f);
		const float draw_3 = _rand(1.3f, 1.5f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		const Transform3D top = _add_stem(stem_base(draw_4, draw_3), draw_2, 0.0025f, 0.002f, draw_1, 6, 0.0f);
		if (bloom == BLOOM_SEED) {
			// The clock: achenes on a small receptacle, each a long beak ending in a parachute of
			// fine pappus hairs, a ball about 3.5 cm across (achenes on a Fibonacci sphere).
			_add_head(SURFACE_STEM, top, 0.003f, 0.003f);
			Leaf beak;
			beak.shape = LEAF_LINEAR;
			beak.length = 0.012f;
			beak.width = 0.0007f;
			beak.fold = 0.0f;
			beak.bend = 0.0f;
			beak.segments = 1;
			Leaf hair = beak;
			hair.length = 0.0055f;
			hair.width = 0.0006f;
			const int n_seeds = 60;
			for (int n = 0; n < n_seeds; n++) {
				const float y = 1.0f - 1.75f * (n + 0.5f) / n_seeds;
				const float r = Math::sqrt(MAX(0.0f, 1.0f - y * y));
				const float a = n * GOLDEN_ANGLE;
				const Vector3 d = top.basis.xform(Vector3(Math::cos(a) * r, Math::sin(a) * r, y)).normalized();
				_add_leaf(SURFACE_CENTRE, Transform3D(organ_frame(d, top.basis.get_column(2)), top.origin + d * 0.002f), beak, 1.0f);
				const Vector3 tip = top.origin + d * 0.014f;
				const Basis pb = organ_frame(d, top.basis.get_column(2));
				for (int k = 0; k < 6; k++) {
					const float ak = k * Math::TAU / 6.0f + n;
					const Vector3 out = (pb.get_column(0) * Math::cos(ak) + pb.get_column(1) * Math::sin(ak) + d * 0.35f).normalized();
					_add_leaf(SURFACE_CENTRE, Transform3D(organ_frame(out, d), tip), hair, 1.0f);
				}
			}
			continue;
		}
		Leaf fl;
		fl.shape = LEAF_LINEAR;
		fl.length = 0.017f;
		fl.width = 0.0028f;
		fl.fold = 0.1f;
		fl.bend = -0.2f;
		fl.segments = 2;
		_add_vogel_head(top, 0.02f, 48, fl);
	}
}

void PlantGenerator::_build_plantain() {
	const int leaves = int(_rand(6.0f, 11.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < leaves; i++) {
		const float u = float(i) / leaves;
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = _rand(0.14f, 0.24f) * (1.0f - 0.3f * u);
		l.width = l.length * _rand(0.1f, 0.15f);
		l.fold = 0.35f;
		l.bend = _rand(0.5f, 1.0f);
		l.twist = _rand(-0.5f, 0.5f);
		l.segments = 10;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, Math::lerp(0.5f, 1.0f, u)), Vector3(0, 1, 0)), Vector3(0, 0.004f, 0)), l, 0.0f);
	}
	const int stalks = int(_rand(2.0f, 5.0f));
	for (int s = 0; s < stalks; s++) {
		const float draw_1 = _rand(-0.2f, 0.2f);
		const float draw_2 = _rand(0.22f, 0.4f);
		const float draw_3 = _rand(1.25f, 1.5f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		const Transform3D top = _add_stem(stem_base(draw_4, draw_3), draw_2, 0.0018f, 0.0014f, draw_1, 6, 0.0f);
		// The flower spike: a short dark cylinder with a ring of pale stamens.
		const Transform3D spike = _add_stem(top, 0.025f, 0.0045f, 0.0035f, 0.0f, 2, 1.0f, SURFACE_CENTRE);
		Leaf st;
		st.shape = LEAF_LINEAR;
		st.length = 0.006f;
		st.width = 0.0012f;
		st.segments = 2;
		const Transform3D ring(spike.basis, (top.origin + spike.origin) * 0.5f);
		for (int k = 0; k < 10; k++) {
			const float a = k * Math::TAU / 10.0f;
			const Vector3 radial = ring.basis.get_column(0) * Math::cos(a) + ring.basis.get_column(1) * Math::sin(a);
			_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(radial, ring.basis.get_column(2)), ring.origin + radial * 0.004f), st, 1.0f);
		}
	}
}

void PlantGenerator::_build_clover() {
	// White clover: long petioles from creeping stems, each ending in a whorl of three round
	// leaflets; sometimes a globe flower head (a "phi-ball": florets on a Fibonacci sphere).
	const int petioles = int(_rand(4.0f, 9.0f));
	for (int i = 0; i < petioles; i++) {
		const float draw_1 = _rand(-0.04f, 0.04f);
		const float draw_2 = _rand(-0.04f, 0.04f);
		const Vector3 at(draw_2, 0.0f, draw_1);
		const float draw_3 = _rand(1.0f, 1.4f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_4, draw_3);
		base.origin = at;
		const float draw_5 = _rand(0.2f, 0.7f);
		const float draw_6 = _rand(0.04f, 0.11f);
		const Transform3D top = _add_stem(base, draw_6, 0.0012f, 0.001f, draw_5, 4, 0.0f);
		const float spin = _rand(0.0f, Math::TAU);
		Leaf l;
		l.shape = LEAF_ROUND;
		l.width = _rand(0.016f, 0.022f);
		l.length = l.width * _rand(1.0f, 1.2f);
		l.fold = 0.2f;
		l.bend = 0.2f;
		l.segments = 6;
		for (int k = 0; k < 3; k++) {
			const Vector3 radial = polar_dir(spin + k * Math::TAU / 3.0f, _rand(-0.1f, 0.25f));
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(radial, Vector3(0, 1, 0)), top.origin), l, 1.0f);
		}
	}
	const Bloom bloom = rng.randf() < 0.65f ? _bloom() : BLOOM_NONE;
	if (bloom != BLOOM_NONE) {
		// Spent florets turn brown and hang down around the pods.
		const Color tint = bloom == BLOOM_SEED ? Color(0.55f, 0.45f, 0.32f) : Color(1, 1, 1);
		const float draw_7 = _rand(0.09f, 0.15f);
		const float draw_8 = _rand(1.3f, 1.5f);
		const float draw_9 = _rand(0.0f, Math::TAU);
		const Transform3D top = _add_stem(stem_base(draw_9, draw_8), draw_7, 0.0012f, 0.001f, 0.0f, 4, 0.0f);
		Leaf fl;
		fl.shape = LEAF_LINEAR;
		fl.length = 0.007f;
		fl.width = 0.0025f;
		fl.segments = 2;
		fl.bend = 0.4f;
		const int florets = 36;
		for (int n = 0; n < florets; n++) {
			// Fibonacci sphere, upper 85%; lower florets droop (older, as on real clover).
			const float y = (bloom == BLOOM_SEED ? 0.4f : 1.0f) - (bloom == BLOOM_SEED ? 1.4f : 1.7f) * (n + 0.5f) / florets;
			const float r = Math::sqrt(MAX(0.0f, 1.0f - y * y));
			const float a = n * GOLDEN_ANGLE;
			const Vector3 d = top.basis.xform(Vector3(Math::cos(a) * r, Math::sin(a) * r, y)).normalized();
			_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, top.basis.get_column(2)), top.origin + d * 0.003f), fl, 1.0f, 1.0f, tint);
		}
	}
}

void PlantGenerator::_build_fern() {
	// Fronds from the crown at the golden angle; pinnae alternate along the arching rachis,
	// longest in the middle of the frond (a positional function), lobed.
	const int fronds = int(_rand(4.0f, 8.0f));
	const float spin = _rand(0.0f, Math::TAU);
	const float big = _rand(0.3f, 0.55f);
	// Through the year (docs/ideas/vegetation-seasons.md, step 3): croziers in spring, green
	// through summer, dying back with the senescence sum; in winter last year's fronds lie dead
	// around the crown until the new ones have unfurled.
	const FrondSeason fs = _frond_season(200.0f, 350.0f, 300.0f, 380.0f);
	auto frond = [&](int p_i, float p_unfurl, float p_dead, float p_lodge) {
		const Wither wither(this, p_dead);
		const float u = float(p_i) / fronds;
		const float grow = Math::lerp(0.15f, 1.0f, p_unfurl);
		const float length = big * (1.0f - 0.3f * u) * _rand(0.85f, 1.1f) * grow;
		const int segs = 12;
		Basis f = organ_frame(polar_dir(spin + p_i * GOLDEN_ANGLE, Math::lerp(Math::lerp(0.95f, 1.25f, u), 0.2f, p_lodge)), Vector3(0, 1, 0));
		Vector3 p(0, 0.01f, 0);
		// A crozier: the rachis rolled into a crook (circinate vernation), unrolling as it grows.
		const float arch = Math::lerp(7.0f, _rand(1.0f, 1.6f), smoothstep_f(0.0f, 0.7f, p_unfurl)) + p_lodge;
		LocalVector<Transform3D> frames;
		// Rachis, stepped here so the pinnae can sit on it.
		const Transform3D start(f, p);
		for (int k = 0; k <= segs; k++) {
			frames.push_back(Transform3D(f, p));
			if (k < segs) {
				f = Basis(f.get_column(0), arch / segs) * f;
				f.orthonormalize();
				p += f.get_column(2) * (length / segs);
			}
		}
		(void)_add_stem(start, length, 0.002f, 0.0008f, arch, segs, 0.0f);
		const int pinnae = int(_rand(14.0f, 22.0f));
		const float pinna_grow = p_unfurl * Math::sqrt(p_unfurl);
		for (int k = 0; k < pinnae; k++) {
			const float s = Math::lerp(0.18f, 0.97f, float(k) / (pinnae - 1));
			const float fi = s * segs;
			const int fa = MIN(int(fi), segs - 1);
			const Transform3D fr = frames[fa].interpolate_with(frames[fa + 1], fi - fa);
			const float side = (k % 2 == 0) ? 1.0f : -1.0f;
			const float plen = length / grow * pinna_grow * 0.32f * Math::pow(float(MAX(0.0f, Math::sin(Math::PI * (s - 0.1f) / 0.92f))), 0.6f) * (1.0f - 0.25f * s);
			if (plen < 0.004f) {
				continue;
			}
			const Vector3 fwd = (fr.basis.get_column(0) * side * 0.8f + fr.basis.get_column(2) * 0.6f).normalized();
			Leaf l;
			l.shape = LEAF_LANCEOLATE;
			l.length = plen;
			l.width = plen * 0.28f;
			l.fold = 0.15f + 0.4f * p_dead; // Dead pinnae curl.
			l.bend = 0.35f + 0.6f * p_lodge;
			l.lobes = 7;
			l.lobe_depth = 0.45f;
			l.segments = 8;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(fwd, fr.basis.get_column(1)), fr.origin), l, s);
		}
	};
	for (int i = 0; i < fronds; i++) {
		if (fs.old_share > 0.0f && float(i) < fronds * fs.old_share + 0.5f) {
			frond(i, 1.0f, 1.0f, fs.old_lodge);
		}
		if (fs.unfurl > 0.0f) {
			frond(i, fs.unfurl, fs.dead, fs.lodge);
		}
	}
}

void PlantGenerator::_build_sedge() {
	const int blades = int(_rand(14.0f, 28.0f));
	for (int i = 0; i < blades; i++) {
		Leaf l;
		l.shape = LEAF_LINEAR;
		l.length = _rand(0.2f, 0.45f);
		l.width = _rand(0.004f, 0.007f);
		l.fold = 0.6f; // V-shaped in section, as sedges are.
		l.bend = _rand(0.6f, 1.8f);
		l.twist = _rand(-0.8f, 0.8f);
		l.segments = 8;
		const float draw_1 = _rand(-0.015f, 0.015f);
		const float draw_2 = _rand(-0.015f, 0.015f);
		const Vector3 at(draw_2, 0.0f, draw_1);
		const float draw_3 = _rand(1.0f, 1.45f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(draw_4, draw_3), Vector3(0, 1, 0)), at), l, 0.0f, 0.85f);
	}
	const int culms = int(_rand(0.0f, 3.0f));
	for (int c = 0; c < culms; c++) {
		const float draw_5 = _rand(-0.3f, 0.3f);
		const float draw_6 = _rand(0.28f, 0.45f);
		const float draw_7 = _rand(1.35f, 1.55f);
		const float draw_8 = _rand(0.0f, Math::TAU);
		const Transform3D top = _add_stem(stem_base(draw_8, draw_7), draw_6, 0.0015f, 0.001f, draw_5, 6, 0.0f);
		for (int k = 0; k < 3; k++) {
			const Vector3 d = top.basis.xform(Vector3(Math::cos(k * 2.1f) * 0.5f, Math::sin(k * 2.1f) * 0.5f, 1.0f)).normalized();
			_add_head(SURFACE_CENTRE, Transform3D(organ_frame(d, Vector3(0, 1, 0)), top.origin + d * 0.004f * k), 0.0025f, 0.012f);
		}
	}
}

void PlantGenerator::_build_daisy() {
	const int basal = int(_rand(4.0f, 9.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		Leaf l;
		l.shape = LEAF_SPATULATE;
		l.length = _rand(0.05f, 0.09f);
		l.width = l.length * 0.35f;
		l.petiole = 0.3f;
		l.lobes = 3;
		l.lobe_depth = 0.2f;
		l.fold = 0.15f;
		l.bend = _rand(0.3f, 0.7f);
		l.segments = 8;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, _rand(0.2f, 0.55f)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), l, 0.0f);
	}
	const int stems = int(_rand(1.0f, 4.0f));
	for (int s = 0; s < stems; s++) {
		const Bloom bloom = _bloom();
		if (bloom == BLOOM_NONE) {
			continue;
		}
		const float draw_1 = _rand(1.35f, 1.52f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float len = _rand(0.25f, 0.45f);
		const float bend = _rand(-0.2f, 0.2f);
		const Transform3D top = _add_stem(base, len, 0.0018f, 0.0014f, bend, 8, 0.0f);
		// Two small stem leaves.
		for (int k = 0; k < 2; k++) {
			const Transform3D at = base.interpolate_with(top, 0.3f + 0.25f * k);
			const float side = k == 0 ? 1.0f : -1.0f;
			Leaf sl;
			sl.shape = LEAF_LANCEOLATE;
			sl.length = 0.03f;
			sl.width = 0.006f;
			sl.lobes = 3;
			sl.lobe_depth = 0.3f;
			sl.bend = 0.3f;
			sl.segments = 5;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(at.basis.get_column(0) * side + at.basis.get_column(2) * 0.6f, at.basis.get_column(1)), at.origin), sl, 0.4f + 0.2f * k);
		}
		Leaf petal;
		petal.shape = LEAF_SPATULATE;
		petal.length = _rand(0.02f, 0.026f);
		petal.width = 0.0055f;
		petal.fold = 0.05f;
		petal.bend = 0.15f;
		petal.segments = 4;
		if (bloom == BLOOM_SEED) {
			// Rays fallen: the disc alone, a dull green-brown cone of achenes.
			_add_head(SURFACE_CENTRE, top, 0.006f, 0.005f, Color(0.5f, 0.58f, 0.3f));
			continue;
		}
		_add_ray_flower(top, 0.008f, int(_rand(20.0f, 30.0f)), petal);
	}
}

void PlantGenerator::_build_buttercup() {
	const int basal = int(_rand(3.0f, 7.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		Leaf l;
		l.shape = LEAF_PALMATE;
		l.length = _rand(0.08f, 0.13f);
		l.width = l.length * 0.6f;
		l.petiole = 0.5f;
		l.lobes = 3;
		l.lobe_depth = 0.55f;
		l.fold = 0.2f;
		l.bend = _rand(0.4f, 0.9f);
		l.segments = 12;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, _rand(0.6f, 1.0f)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), l, 0.0f);
	}
	const int stems = int(_rand(1.0f, 3.0f));
	for (int s = 0; s < stems; s++) {
		const Bloom bloom = _bloom();
		if (bloom == BLOOM_NONE) {
			continue;
		}
		// In fruit, a small green ball of achenes where the cup was.
		auto flower = [&](const Transform3D &p_top, float p_radius) {
			if (bloom == BLOOM_SEED) {
				_add_head(SURFACE_STEM, p_top, p_radius * 0.35f, p_radius * 0.5f);
			} else {
				_add_cup_flower(p_top, p_radius);
			}
		};
		const float draw_1 = _rand(1.35f, 1.52f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.2f, 0.2f);
		const float draw_4 = _rand(0.28f, 0.48f);
		const Transform3D top = _add_stem(base, draw_4, 0.0018f, 0.0013f, draw_3, 8, 0.0f);
		flower(top, _rand(0.012f, 0.016f));
		// A branch with a second flower, from two thirds up.
		if (rng.randf() < 0.7f) {
			Transform3D fork = base.interpolate_with(top, 0.65f);
			fork.basis = organ_frame(fork.basis.get_column(2) + fork.basis.get_column(0) * _rand(-0.8f, 0.8f), Vector3(0, 1, 0));
			const Transform3D top2 = _add_stem(fork, _rand(0.08f, 0.14f), 0.0012f, 0.001f, 0.2f, 4, 0.6f);
			flower(top2, _rand(0.011f, 0.014f));
		}
	}
}

// The frames along a stem, matching _add_stem's path, for organs placed on it.
LocalVector<Transform3D> PlantGenerator::_stem_frames(const Transform3D &p_base, float p_length, float p_bend, int p_segments) const {
	LocalVector<Transform3D> frames;
	const int n = MAX(p_segments, 1);
	Basis f = p_base.basis.orthonormalized();
	Vector3 p = p_base.origin;
	for (int i = 0; i <= n; i++) {
		frames.push_back(Transform3D(f, p));
		if (i < n) {
			f = Basis(f.get_column(0), p_bend / n) * f;
			f.orthonormalize();
			p += f.get_column(2) * (p_length / n);
		}
	}
	return frames;
}

// A stem through given frames (a path bent by something other than one even bend: lodged on the
// ground). Same tube as _add_stem().
void PlantGenerator::_add_stem_along(const LocalVector<Transform3D> &p_frames, float p_r0, float p_r1, float p_wind_base, Surface p_surface) {
	if (p_frames.size() < 2) {
		return;
	}
	Builder &b = builders[p_surface];
	_begin_organ(p_frames[0].origin);
	const int sides = 5;
	const int n = int(p_frames.size()) - 1;
	const int first = b.verts.size();
	Builder::Tube tube;
	tube.first_vertex = first;
	tube.rings = n + 1;
	tube.sides = sides;
	tube.first_index = b.indices.size();
	for (int i = 0; i <= n; i++) {
		const float t = float(i) / n;
		const float r = Math::lerp(p_r0, p_r1, t);
		const float wind = _wind_weight(p_wind_base, t);
		const Basis f = p_frames[i].basis.orthonormalized();
		for (int s = 0; s < sides; s++) {
			const float a = s * Math::TAU / sides;
			b.verts.push_back(p_frames[i].origin + (f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a)) * r);
			b.uvs.push_back(Vector2(float(s) / sides, t));
			b.uv2s.push_back(Vector2(wind, 0.0f));
			const float ao = 0.7f + 0.3f * t;
			b.colors.push_back(Color(ao, ao, ao));
		}
		plant_height = MAX(plant_height, p_frames[i].origin.y);
	}
	for (int i = 0; i < n; i++) {
		for (int s = 0; s < sides; s++) {
			const int a = first + i * sides + s;
			const int c = first + i * sides + (s + 1) % sides;
			b.indices.append_array(PackedInt32Array({ a, c, a + sides, c, c + sides, a + sides }));
		}
	}
	tube.index_count = b.indices.size() - tube.first_index;
	b.tubes.push_back(tube);
	_tag_organ(b);
}

// Lodging: walks a stem's frames from its base and lays every frame that would pass below p_floor
// on the ground instead (pointing the same way, levelled), and every frame after it too, so a
// stem that bows over arches down and lies along the ground rather than through it.
static void ground_follow(LocalVector<Transform3D> &r_frames, float p_floor, bool &r_grounded) {
	if (r_frames.is_empty()) {
		return;
	}
	Vector3 p = r_frames[0].origin;
	Vector3 last_flat = Vector3(r_frames[0].basis.get_column(2).x, 0.0f, r_frames[0].basis.get_column(2).z);
	LocalVector<Vector3> steps;
	for (uint32_t i = 1; i < r_frames.size(); i++) {
		steps.push_back(r_frames[i].origin - r_frames[i - 1].origin);
	}
	for (uint32_t i = 0; i < r_frames.size(); i++) {
		Vector3 d = r_frames[i].basis.get_column(2);
		Vector3 flat(d.x, 0.0f, d.z);
		if (flat.length_squared() > 1e-6f) {
			last_flat = flat;
		}
		const float len = i + 1 < r_frames.size() ? steps[i].length() : 0.0f;
		if (r_grounded) {
			// Lying: levelled along its last heading.
			r_frames[i].basis = organ_frame(last_flat.normalized(), Vector3(0, 1, 0));
		}
		r_frames[i].origin = p;
		if (i + 1 < r_frames.size()) {
			p += r_frames[i].basis.get_column(2) * len;
			if (p.y < p_floor) {
				// This step reaches the ground: it ends there, and the rest lies along it.
				p.y = p_floor;
				r_grounded = true;
			}
		}
	}
}

Transform3D PlantGenerator::_frame_at(const LocalVector<Transform3D> &p_frames, float p_s) const {
	const int segs = int(p_frames.size()) - 1;
	const float fi = CLAMP(p_s, 0.0f, 1.0f) * segs;
	const int a = MIN(int(fi), segs - 1);
	return p_frames[a].interpolate_with(p_frames[a + 1], fi - a);
}

// Grass blades from one crown, leaning out and arching over (Poaceae tussock).
void PlantGenerator::_add_grass_tuft(int p_blades, float p_length_min, float p_length_max, float p_width_min, float p_width_max, float p_spread) {
	for (int i = 0; i < p_blades; i++) {
		Leaf l;
		l.shape = LEAF_LINEAR;
		l.length = _rand(p_length_min, p_length_max);
		l.width = _rand(p_width_min, p_width_max);
		l.fold = 0.35f;
		l.bend = _rand(0.5f, 1.6f);
		l.twist = _rand(-0.6f, 0.6f);
		l.segments = 7;
		const float draw_1 = _rand(-p_spread, p_spread);
		const float draw_2 = _rand(-p_spread, p_spread);
		const Vector3 at(draw_2, 0.0f, draw_1);
		const float shade = _rand(0.85f, 1.1f);
		const float draw_3 = _rand(1.05f, 1.45f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(draw_4, draw_3), Vector3(0, 1, 0)), at), l, 0.0f, 0.85f, Color(shade, shade, shade * 0.95f));
	}
}

// Stinging nettle (Urtica dioica): a clonal patch of erect, unbranched square stems; opposite,
// decussate leaves, heart-shaped and coarsely toothed with a drawn-out tip, largest low on the
// stem; drooping strings of tiny green flowers from the upper leaf axils.
void PlantGenerator::_build_nettle() {
	const int stems = int(_rand(3.0f, 7.0f));
	for (int s = 0; s < stems; s++) {
		const float draw_1 = _rand(1.38f, 1.55f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.08f, 0.08f);
		const float draw_4 = _rand(-0.08f, 0.08f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.4f, 0.85f);
		const float bend = _rand(-0.2f, 0.2f);
		const LocalVector<Transform3D> frames = _stem_frames(base, len, bend, 10);
		(void)_add_stem(base, len, 0.0032f, 0.0016f, bend, 10, 0.0f);
		const int nodes = int(_rand(6.0f, 10.0f));
		float spin = _rand(0.0f, Math::TAU);
		for (int k = 0; k < nodes; k++) {
			const float u = (k + 0.6f) / nodes;
			const Transform3D at = _frame_at(frames, u);
			const float size_u = Math::lerp(1.0f, 0.45f, u * u);
			for (int side = 0; side < 2; side++) {
				const float a = spin + side * Math::PI;
				const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
				const Vector3 fwd = (radial + at.basis.get_column(2) * _rand(0.1f, 0.4f)).normalized();
				Leaf l;
				l.shape = LEAF_OVATE;
				l.length = _rand(0.07f, 0.1f) * size_u;
				l.width = l.length * _rand(0.55f, 0.65f);
				l.petiole = 0.22f;
				l.lobes = 9;
				l.lobe_depth = 0.12f;
				l.fold = 0.2f;
				l.bend = _rand(0.6f, 1.1f);
				l.segments = 10;
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(fwd, at.basis.get_column(2)), at.origin), l, u * 0.8f, Math::lerp(0.8f, 1.0f, u));
				if (u > 0.45f && rng.randf() < 0.75f) {
					// Flower string hanging from the axil.
					Transform3D fb(organ_frame(radial * 0.6f - at.basis.get_column(2) * 0.4f + Vector3(0, -0.3f, 0), Vector3(0, 1, 0)), at.origin + radial * 0.004f);
					const Transform3D tip = _add_stem(fb, _rand(0.03f, 0.06f), 0.0012f, 0.0012f, 0.3f, 3, u, SURFACE_CENTRE);
					(void)tip;
				}
			}
			spin += Math::PI * 0.5f; // Decussate: each pair at right angles to the last.
		}
	}
}

// Spear thistle (Cirsium vulgare): a rosette of deeply lobed, spine-tipped leaves, then a
// branched flowering stem with clasping spiny leaves and egg-shaped heads (green, spiny
// involucre) topped by a purple brush of florets.
void PlantGenerator::_build_thistle() {
	const int basal = int(_rand(6.0f, 11.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		const float u = float(i) / basal;
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = _rand(0.14f, 0.24f) * (1.0f - 0.35f * u);
		l.width = l.length * _rand(0.3f, 0.38f);
		l.lobes = int(_rand(5.0f, 8.0f));
		l.lobe_depth = _rand(0.55f, 0.75f);
		l.fold = 0.3f;
		l.bend = _rand(0.3f, 0.7f);
		l.twist = _rand(-0.4f, 0.4f);
		l.segments = 12;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, Math::lerp(0.15f, 0.6f, u)), Vector3(0, 1, 0)), Vector3(0, 0.004f, 0)), l, 0.0f, Math::lerp(0.8f, 1.0f, 1.0f - u));
	}
	if (rng.randf() < 0.2f) {
		return; // A first-year rosette: no stem yet.
	}
	float dead = 0.0f;
	const Bloom bloom = _bloom(false, nullptr, &dead);
	if (bloom == BLOOM_NONE) {
		return; // The stem bolts with the flowering.
	}
	const Wither wither(this, dead);
	const float draw_1 = _rand(1.42f, 1.56f);
	const float draw_2 = _rand(0.0f, Math::TAU);
	const Transform3D base = stem_base(draw_2, draw_1);
	const float len = _rand(0.4f, 0.75f);
	const LocalVector<Transform3D> frames = _stem_frames(base, len, 0.1f, 10);
	const Transform3D top = _add_stem(base, len, 0.004f, 0.0022f, 0.1f, 10, 0.0f);
	const int leaves = int(_rand(5.0f, 9.0f));
	for (int k = 0; k < leaves; k++) {
		const float u = 0.12f + 0.7f * float(k) / leaves;
		const Transform3D at = _frame_at(frames, u);
		const float a = spin + k * GOLDEN_ANGLE;
		const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = _rand(0.07f, 0.12f) * (1.0f - 0.5f * u);
		l.width = l.length * 0.35f;
		l.lobes = 5;
		l.lobe_depth = 0.65f;
		l.fold = 0.3f;
		l.bend = 0.5f;
		l.segments = 8;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial + at.basis.get_column(2) * 0.5f).normalized(), at.basis.get_column(2)), at.origin), l, u);
	}
	auto add_head = [&](const Transform3D &p_top, float p_r) {
		// Involucre: a dome of the stem colour; the florets: a brush of thin purple strands. In seed
		// the dome browns and the florets give way to a loose puff of down.
		const bool seed_head = bloom == BLOOM_SEED;
		_add_head(SURFACE_STEM, Transform3D(p_top.basis, p_top.origin - p_top.basis.get_column(2) * p_r * 0.6f), p_r, p_r * 1.8f, seed_head ? Color(0.75f, 0.62f, 0.45f) : Color(1, 1, 1));
		if (seed_head) {
			// A shaving brush of pappus out of the top of the involucre, the outer hairs splaying.
			Leaf down;
			down.shape = LEAF_LINEAR;
			down.length = p_r * 1.5f;
			down.width = 0.0022f;
			down.fold = 0.0f;
			down.bend = -0.25f;
			down.segments = 2;
			const Basis f = p_top.basis;
			for (int n = 0; n < 44; n++) {
				const float uu = Math::sqrt((n + 0.5f) / 44.0f);
				const float a = n * GOLDEN_ANGLE;
				const Vector3 radial = f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a);
				const Vector3 d = (f.get_column(2) + radial * uu * 0.8f).normalized();
				_add_leaf(SURFACE_CENTRE, Transform3D(organ_frame(d, f.get_column(2)), p_top.origin + f.get_column(2) * p_r * 0.9f + radial * p_r * uu * 0.5f), down, 1.0f);
			}
			return;
		}
		Leaf fl;
		fl.shape = LEAF_LINEAR;
		fl.length = p_r * 1.6f;
		fl.width = 0.0016f;
		fl.fold = 0.0f;
		fl.bend = -0.1f;
		fl.segments = 2;
		const Basis f = p_top.basis;
		for (int n = 0; n < 22; n++) {
			const float uu = Math::sqrt((n + 0.5f) / 22.0f);
			const float a = n * GOLDEN_ANGLE;
			const Vector3 radial = f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a);
			const Vector3 d = (f.get_column(2) + radial * uu * 0.7f).normalized();
			_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, f.get_column(2)), p_top.origin + f.get_column(2) * p_r * 0.9f + radial * p_r * uu * 0.6f), fl, 1.0f);
		}
	};
	add_head(top, _rand(0.011f, 0.015f));
	const int branches = int(_rand(1.0f, 4.0f));
	for (int b = 0; b < branches; b++) {
		Transform3D at = _frame_at(frames, _rand(0.65f, 0.85f));
		const float a = _rand(0.0f, Math::TAU);
		const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
		at.basis = organ_frame(at.basis.get_column(2) + radial * 0.8f, Vector3(0, 1, 0));
		const Transform3D t2 = _add_stem(at, _rand(0.06f, 0.14f), 0.0018f, 0.0014f, -0.4f, 4, 0.7f);
		add_head(t2, _rand(0.009f, 0.013f));
	}
}

// Yarrow (Achillea millefolium): feathery, finely divided leaves ("millefolium", a thousand
// leaves) as a rachis with many thread-like segments; a stiff stem ending in a flat-topped
// corymb of small white heads, each a few short rays around a disc.
void PlantGenerator::_build_yarrow() {
	auto feather = [&](const Transform3D &p_base, float p_length, float p_wind, float p_droop) {
		const int segs = 6;
		const LocalVector<Transform3D> fr = _stem_frames(p_base, p_length, p_droop, segs);
		(void)_add_stem(p_base, p_length, 0.0009f, 0.0004f, p_droop, segs, p_wind);
		const int pinnae = int(p_length / 0.005f);
		for (int k = 0; k < pinnae; k++) {
			const float s = 0.1f + 0.88f * float(k) / MAX(pinnae - 1, 1);
			const Transform3D at = _frame_at(fr, s);
			const float side = (k % 2 == 0) ? 1.0f : -1.0f;
			Leaf l;
			l.shape = LEAF_LINEAR;
			l.length = p_length * 0.16f * Math::sin(Math::PI * MIN(s * 1.1f, 1.0f)) + 0.003f;
			l.width = 0.0042f;
			l.fold = 0.1f;
			l.bend = 0.3f;
			l.lobes = 3;
			l.lobe_depth = 0.6f;
			l.segments = 2;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((at.basis.get_column(0) * side + at.basis.get_column(2) * 0.5f).normalized(), at.basis.get_column(1)), at.origin), l, Math::lerp(p_wind, 1.0f, s));
		}
	};
	const int basal = int(_rand(5.0f, 10.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		const float u = float(i) / basal;
		const float draw_1 = _rand(0.4f, 0.9f);
		const float draw_2 = _rand(0.07f, 0.14f);
		feather(Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, Math::lerp(0.4f, 1.0f, u)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), draw_2, 0.0f, draw_1);
	}
	const int stems = int(_rand(1.0f, 3.0f));
	for (int s = 0; s < stems; s++) {
		float dead = 0.0f;
		const Bloom bloom = _bloom(false, nullptr, &dead);
		if (bloom == BLOOM_NONE) {
			continue;
		}
		const Wither wither(this, dead);
		// Dead corymbs stand brown through winter.
		const Color head_tint = bloom == BLOOM_SEED ? Color(0.45f, 0.38f, 0.28f) : Color(1, 1, 1);
		const float draw_3 = _rand(1.42f, 1.56f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_4, draw_3);
		const float len = _rand(0.3f, 0.55f);
		const LocalVector<Transform3D> frames = _stem_frames(base, len, 0.0f, 8);
		const Transform3D top = _add_stem(base, len, 0.0022f, 0.0015f, 0.0f, 8, 0.0f);
		for (int k = 0; k < 4; k++) {
			const Transform3D at = _frame_at(frames, 0.2f + 0.15f * k);
			const float a = k * GOLDEN_ANGLE;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			feather(Transform3D(organ_frame((radial + at.basis.get_column(2) * 0.6f).normalized(), at.basis.get_column(2)), at.origin), _rand(0.03f, 0.06f), 0.3f + 0.15f * k, 0.3f);
		}
		// Corymb: pedicels from just below the top, their heads level in a flat dome.
		const int heads = int(_rand(12.0f, 22.0f));
		const float span = _rand(0.025f, 0.04f);
		for (int h = 0; h < heads; h++) {
			const float r = span * Math::sqrt((h + 0.5f) / heads);
			const float a = h * GOLDEN_ANGLE;
			const Vector3 tip_pos = top.origin + Vector3(Math::cos(a) * r, 0.012f - 40.0f * r * r * 0.15f, Math::sin(a) * r);
			const Vector3 from = top.origin - Vector3(0, 0.01f, 0);
			const Vector3 d = tip_pos - from;
			const Transform3D ped(organ_frame(d, Vector3(1, 0, 0)), from);
			const Transform3D ht = _add_stem(ped, d.length(), 0.0005f, 0.0004f, 0.0f, 1, 0.9f);
			const Transform3D up(organ_frame(Vector3(0, 1, 0), Vector3(1, 0, 0)), ht.origin);
			Leaf ray;
			ray.shape = LEAF_ROUND;
			ray.length = 0.0018f;
			ray.width = 0.002f;
			ray.fold = 0.1f;
			ray.bend = 0.2f;
			ray.segments = 2;
			const float rs = _rand(0.0f, Math::TAU);
			for (int k = 0; k < 5; k++) {
				const Vector3 radial = polar_dir(rs + k * Math::TAU / 5.0f, 0.15f);
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(radial, Vector3(0, 1, 0)), ht.origin + radial * 0.0012f), ray, 1.0f, 1.0f, head_tint);
			}
		}
	}
}

// Broad-leaved dock (Rumex obtusifolius): big oblong basal leaves on long stalks with wavy
// margins and reddish veins, and a tall ribbed stem that turns rust-brown as its whorls of
// winged seeds ripen along the upper branches.
void PlantGenerator::_build_dock() {
	const int basal = int(_rand(4.0f, 8.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		const float u = float(i) / basal;
		Leaf l;
		l.shape = LEAF_OVATE;
		l.length = _rand(0.2f, 0.32f) * (1.0f - 0.35f * u);
		l.width = l.length * _rand(0.38f, 0.48f);
		l.petiole = 0.28f;
		l.lobes = 7;
		l.lobe_depth = 0.07f;
		l.fold = 0.25f;
		l.bend = _rand(0.5f, 1.0f);
		l.twist = _rand(-0.4f, 0.4f);
		l.segments = 12;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, Math::lerp(0.45f, 0.95f, u)), Vector3(0, 1, 0)), Vector3(0, 0.004f, 0)), l, 0.0f, Math::lerp(0.8f, 1.0f, 1.0f - u));
	}
	if (rng.randf() < 0.3f) {
		return;
	}
	const float draw_1 = _rand(1.45f, 1.56f);
	const float draw_2 = _rand(0.0f, Math::TAU);
	const Transform3D base = stem_base(draw_2, draw_1);
	const float len = _rand(0.5f, 0.8f);
	const LocalVector<Transform3D> frames = _stem_frames(base, len, 0.0f, 10);
	(void)_add_stem(base, len, 0.0045f, 0.002f, 0.0f, 10, 0.0f, SURFACE_CENTRE);
	Leaf seed;
	seed.shape = LEAF_ROUND;
	seed.length = 0.004f;
	seed.width = 0.004f;
	seed.fold = 0.3f;
	seed.bend = 0.0f;
	seed.segments = 2;
	auto whorls = [&](const LocalVector<Transform3D> &p_fr, float p_from, float p_to, float p_wind) {
		// Dense, uneven whorls of hanging fruits on short stalks (not even rungs of four; see sorrel).
		const int n = int((p_to - p_from) * 30.0f) + 2;
		for (int k = 0; k < n; k++) {
			const float s = CLAMP(Math::lerp(p_from, p_to, (float(k) + _rand(-0.4f, 0.4f)) / (n - 1)), p_from, p_to);
			const Transform3D at = _frame_at(p_fr, s);
			const float a0 = _rand(0.0f, Math::TAU);
			const int m = int(_rand(3.0f, 7.99f));
			for (int j = 0; j < m; j++) {
				const float a = a0 + j * Math::TAU / m + _rand(-0.5f, 0.5f);
				const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
				const float draw_3 = _rand(0.3f, 1.2f);
				const float draw_4 = _rand(0.4f, 1.0f);
				const Vector3 droop = (radial * draw_4 - at.basis.get_column(2) * draw_3).normalized();
				Leaf f = seed;
				f.length = f.width = _rand(0.003f, 0.0045f);
				const Color tint = Color(1, 1, 1).lerp(Color(0.75f, 0.62f, 0.48f), _rand(0.0f, 0.7f));
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(droop, at.basis.get_column(2)), at.origin + radial * 0.0015f + droop * _rand(0.001f, 0.005f)), f, p_wind, 1.0f, tint);
			}
		}
	};
	whorls(frames, 0.55f, 1.0f, 0.6f);
	const int branches = int(_rand(2.0f, 5.0f));
	for (int b = 0; b < branches; b++) {
		Transform3D at = _frame_at(frames, _rand(0.5f, 0.8f));
		const float a = _rand(0.0f, Math::TAU);
		const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
		at.basis = organ_frame(at.basis.get_column(2) + radial * 0.5f, Vector3(0, 1, 0));
		const float bl = _rand(0.1f, 0.2f);
		const LocalVector<Transform3D> bf = _stem_frames(at, bl, -0.2f, 4);
		(void)_add_stem(at, bl, 0.0018f, 0.0012f, -0.2f, 4, 0.6f, SURFACE_CENTRE);
		whorls(bf, 0.15f, 1.0f, 0.8f);
	}
}

// Cock's-foot (Dactylis glomerata): a coarse, bluish tussock of broad folded blades; culms with
// a one-sided panicle of dense spikelet clusters on stiff spreading branches.
void PlantGenerator::_build_cocksfoot() {
	_add_grass_tuft(int(_rand(16.0f, 28.0f)), 0.18f, 0.38f, 0.006f, 0.01f, 0.025f);
	const int culms = int(_rand(2.0f, 6.0f));
	Leaf spk;
	spk.shape = LEAF_LANCEOLATE;
	spk.length = 0.008f;
	spk.width = 0.003f;
	spk.fold = 0.5f;
	spk.bend = 0.1f;
	spk.segments = 2;
	for (int c = 0; c < culms; c++) {
		const float draw_1 = _rand(1.3f, 1.5f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float len = _rand(0.45f, 0.8f);
		const float bend = _rand(0.1f, 0.4f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 9);
		const Transform3D top = _add_stem(base, len, 0.0018f, 0.0011f, bend, 9, 0.0f);
		auto cluster = [&](const Transform3D &p_at, int p_n, float p_wind) {
			for (int k = 0; k < p_n; k++) {
				const float draw_3 = _rand(-0.6f, 0.6f);
				const float draw_4 = _rand(-0.6f, 0.6f);
				const Vector3 d = p_at.basis.xform(Vector3(draw_4, draw_3, 1.0f)).normalized();
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, Vector3(0, 1, 0)), p_at.origin + d * 0.002f), spk, p_wind);
			}
		};
		cluster(top, 10, 1.0f);
		const int branches = int(_rand(2.0f, 4.0f));
		for (int b = 0; b < branches; b++) {
			Transform3D at = _frame_at(fr, 0.82f + 0.05f * b);
			const float side = (b % 2 == 0) ? 1.0f : -1.0f;
			at.basis = organ_frame(at.basis.get_column(2) + at.basis.get_column(0) * side * 1.1f, Vector3(0, 1, 0));
			const Transform3D bt = _add_stem(at, _rand(0.02f, 0.05f), 0.0008f, 0.0006f, 0.0f, 2, 0.9f);
			cluster(bt, int(_rand(6.0f, 10.0f)), 1.0f);
		}
	}
}

// Timothy (Phleum pratense): a looser tuft of narrower blades; tall straight culms ending in a
// dense cylindrical spike.
void PlantGenerator::_build_timothy() {
	_add_grass_tuft(int(_rand(12.0f, 22.0f)), 0.15f, 0.32f, 0.004f, 0.007f, 0.02f);
	const int culms = int(_rand(2.0f, 6.0f));
	for (int c = 0; c < culms; c++) {
		const float draw_1 = _rand(1.38f, 1.54f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.15f, 0.15f);
		const float draw_4 = _rand(0.45f, 0.8f);
		const Transform3D top = _add_stem(base, draw_4, 0.0016f, 0.0012f, draw_3, 9, 0.0f);
		(void)_add_stem(top, _rand(0.05f, 0.1f), 0.0032f, 0.0026f, 0.0f, 3, 1.0f, SURFACE_CENTRE);
	}
}

// Yorkshire fog (Holcus lanatus): a soft grey-green tuft, 20 to 100 cm, flowering May to August with flower heads
// tinged purple to red, the seed heads grey to pink (Woodland Trust). Each culm flowers in its turn by the season's
// forcing (_bloom): none before heading, a dense oblong panicle opening to spread its branches in flower, closing
// again and paling in seed. The panicle's spikelets are tiny paired scales (about 4 mm), each its own tint, so a
// stand reads as a soft pink-purple haze, not a flat colour.
void PlantGenerator::_build_yorkshire_fog() {
	_add_grass_tuft(int(_rand(8.0f, 14.0f)), 0.1f, 0.24f, 0.004f, 0.007f, 0.03f);
	Leaf spk;
	spk.shape = LEAF_LANCEOLATE;
	spk.length = 0.004f;
	spk.width = 0.0016f;
	spk.fold = 0.7f;
	spk.bend = 0.15f;
	spk.segments = 2;
	const int culms = int(_rand(3.0f, 8.99f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int c = 0; c < culms; c++) {
		float progress = -1.0f;
		float dead = 0.0f;
		const Bloom bloom = _bloom(rng.randf() < 0.3f, &progress, &dead);
		if (bloom == BLOOM_NONE) {
			continue; // Not headed yet, or the head has shattered: the tuft alone.
		}
		const Wither wither(this, dead);
		const bool seed = bloom == BLOOM_SEED;
		// Open in flower (the branches spread at anthesis), contracted before and after.
		const float open = seed ? 0.25f : (progress < 0.0f ? 0.8f : Math::lerp(0.35f, 1.0f, Math::sin(float(Math::PI) * CLAMP(progress, 0.0f, 1.0f))));
		const float draw_1 = _rand(1.38f, 1.54f);
		const float draw_2 = _rand(-0.3f, 0.3f);
		const Transform3D base = stem_base(spin + c * GOLDEN_ANGLE + draw_2, draw_1);
		const float len = _rand(0.3f, 0.9f); // Culms 20 to 100 cm with the head (Woodland Trust), standing over the leafy sward.
		const float bend = _rand(-0.15f, 0.2f);
		const Transform3D top = _add_stem(base, len, 0.0016f, 0.001f, bend, 9, 0.0f);
		const float plen = _rand(0.05f, 0.14f) * Math::lerp(0.7f, 1.0f, len / 0.9f); // Panicle length: an estimate.
		const float pbend = _rand(0.05f, 0.25f);
		const LocalVector<Transform3D> pf = _stem_frames(top, plen, pbend, 6);
		(void)_add_stem(top, plen, 0.0009f, 0.0004f, pbend, 6, 1.0f);
		// This culm's tint: white-green flushed pink to purple-red in flower, grey to pink in seed.
		const float flush = _rand(0.0f, 1.0f);
		const Color head = seed ? Color(0.86f, 0.8f, 0.8f).lerp(Color(0.95f, 0.78f, 0.8f), flush) : Color(1.0f, 0.95f, 0.95f).lerp(Color(1.1f, 0.7f, 0.95f), flush).lerp(Color(1.2f, 0.66f, 0.66f), 0.35f * _rand(0.0f, 1.0f));
		const int whorls = int(plen * 160.0f) + 4;
		for (int w = 0; w < whorls; w++) {
			const float s = (float(w) + _rand(0.1f, 0.9f)) / whorls;
			const Transform3D at = _frame_at(pf, s);
			const float taper = 1.0f - 0.65f * s; // The panicle narrows to its tip.
			const int branches = int(_rand(2.0f, 4.99f));
			const float a0 = _rand(0.0f, Math::TAU);
			for (int b = 0; b < branches; b++) {
				const float a = a0 + b * Math::TAU / branches + _rand(-0.4f, 0.4f);
				const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
				const Vector3 dir = (at.basis.get_column(2) * Math::lerp(1.0f, 0.55f, open) + radial * Math::lerp(0.25f, 0.9f, open)).normalized();
				const float blen = _rand(0.006f, 0.018f) * taper * Math::lerp(0.6f, 1.0f, open);
				// The branch itself: a hair-thin stalk from the rachis, so no spikelet hangs in the air.
				(void)_add_stem(Transform3D(organ_frame(dir, radial), at.origin), blen, 0.00028f, 0.00016f, 0.0f, 2, 1.0f);
				const int n = int(_rand(4.0f, 8.99f) * taper) + 2;
				for (int k = 0; k < n; k++) {
					const float t = (float(k) + 0.6f) / (float(n) + 0.1f);
					const Vector3 o = at.origin + dir * blen * t;
					// Spikelets lie close along the branch toward its tip; each is a pair of keeled glumes face to face,
					// which gives the head its soft, lumpy volume instead of loose scales.
					const float draw_3 = _rand(-0.15f, 0.15f);
					const float draw_4 = _rand(-0.15f, 0.15f);
					const float draw_5 = _rand(-0.15f, 0.15f);
					const Vector3 sd = (dir * 0.6f + at.basis.get_column(2) * 0.8f + Vector3(draw_5, draw_4, draw_3)).normalized();
					Leaf f = spk;
					f.length = _rand(0.0034f, 0.0046f);
					const float k_t = _rand(0.85f, 1.1f);
					const Color tint(head.r * k_t, head.g * k_t, head.b * k_t);
					const Basis gb = organ_frame(sd, radial);
					_add_leaf(SURFACE_PETAL, Transform3D(gb, o), f, 1.0f, 1.0f, tint);
					_add_leaf(SURFACE_PETAL, Transform3D(Basis(-gb.get_column(0), -gb.get_column(1), gb.get_column(2)), o), f, 1.0f, 1.0f, Color(tint.r * 0.94f, tint.g * 0.94f, tint.b * 0.94f));
				}
			}
		}
	}
}

// The tall meadow grasses (docs/ideas/vegetation.md, "Tall meadow heads"): a lowland hay meadow in early summer stands
// waist high in seed heads over its leafy sward (NVC MG1, false oat-grass grassland; Rodwell 1992). Heights and head
// sizes from Stace, New Flora of the British Isles (3rd ed. 2010); stages by the season's degree days (_phenology).

// A glume pair (a spikelet, closed): two keeled scales face to face at p_at along p_dir.
// A tall grass's culms stand headed some weeks before their flowers open (heading to anthesis, about 250 degree
// days: an estimate from the meadow grasses' two to four weeks), so the meadow is in head before it is in flower.
bool PlantGenerator::_heading() const {
	Phenology ph;
	if (bloom_forcing < 0.0f || !_phenology(preset, ph)) {
		return false;
	}
	// Up to the last culm's opening (a flush opens its heads over 0.55 of the window), so a culm that has shed its head
	// is not drawn headed again (each tall grass holds its heads longer than that tenth of the window).
	// No more than half the warmth to the first flowers ahead of them (an early grass heads in spring, not in winter).
	return bloom_forcing >= MAX(ph.onset - 250.0f, 0.5f * ph.onset) && bloom_forcing < ph.onset + 0.55f * (ph.end - ph.onset);
}

void PlantGenerator::_add_spikelet(const Vector3 &p_at, const Vector3 &p_dir, const Vector3 &p_side, float p_length, float p_width, const Color &p_tint) {
	Leaf f;
	f.shape = LEAF_LANCEOLATE;
	f.length = p_length;
	f.width = p_width;
	f.fold = 0.7f;
	f.bend = 0.15f;
	f.segments = 2;
	const Basis gb = organ_frame(p_dir, p_side);
	_add_leaf(SURFACE_PETAL, Transform3D(gb, p_at), f, 1.0f, 1.0f, p_tint);
	_add_leaf(SURFACE_PETAL, Transform3D(Basis(-gb.get_column(0), -gb.get_column(1), gb.get_column(2)), p_at), f, 1.0f, 1.0f, Color(p_tint.r * 0.94f, p_tint.g * 0.94f, p_tint.b * 0.94f));
}

// False oat-grass (Arrhenatherum elatius): a loose tuft, culms to 180 cm (mostly 60 to 150) with a loose, nodding,
// shining panicle 10 to 30 cm long; whorls of slender branches, each with a few large (7 to 11 mm) two-flowered
// spikelets near its tip, the lower floret with a long bent awn from its back. Green to purple-flushed in flower,
// straw in seed. June to September.
void PlantGenerator::_build_false_oat_grass() {
	_add_grass_tuft(int(_rand(10.0f, 16.0f)), 0.15f, 0.4f, 0.005f, 0.009f, 0.04f);
	const int culms = int(_rand(3.0f, 6.99f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int c = 0; c < culms; c++) {
		float progress = -1.0f;
		float dead = 0.0f;
		Bloom bloom = _bloom(rng.randf() < 0.3f, &progress, &dead);
		if (bloom == BLOOM_NONE) {
			if (!_heading()) {
				continue;
			}
			bloom = BLOOM_FLOWER; // Headed, not yet open: the head stands closed on the culm.
			progress = -0.5f;
		}
		const Wither wither(this, dead);
		const bool seed = bloom == BLOOM_SEED;
		const float open = seed ? 0.45f : (progress <= -0.5f ? 0.15f : (progress < 0.0f ? 0.8f : Math::lerp(0.5f, 1.0f, Math::sin(float(Math::PI) * CLAMP(progress, 0.0f, 1.0f)))));
		const float draw_1 = _rand(1.4f, 1.53f);
		const float draw_2 = _rand(-0.3f, 0.3f);
		Transform3D base = stem_base(spin + c * GOLDEN_ANGLE + draw_2, draw_1);
		const float draw_3 = _rand(-0.025f, 0.025f);
		const float draw_4 = _rand(-0.025f, 0.025f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.55f, 1.15f);
		const float bend = _rand(-0.1f, 0.15f);
		const Transform3D top = _add_stem(base, len, 0.0022f, 0.0014f, bend, 10, 0.0f);
		const float plen = _rand(0.1f, 0.26f) * Math::lerp(0.75f, 1.0f, len / 1.15f);
		const float pbend = _rand(0.3f, 0.6f); // Nodding.
		const LocalVector<Transform3D> pf = _stem_frames(top, plen, pbend, 8);
		(void)_add_stem(top, plen, 0.0011f, 0.0005f, pbend, 8, 1.0f);
		const float flush = _rand(0.0f, 1.0f);
		const Color head = seed ? Color(1.25f, 1.12f, 0.8f).lerp(Color(1.15f, 1.0f, 0.78f), flush) : Color(0.95f, 1.05f, 0.85f).lerp(Color(1.05f, 0.85f, 0.95f), 0.6f * flush);
		const int whorls = int(_rand(7.0f, 10.99f));
		for (int w = 0; w < whorls; w++) {
			const float s = (float(w) + _rand(0.2f, 0.8f)) / whorls;
			const Transform3D at = _frame_at(pf, s);
			const float taper = 1.0f - 0.6f * s;
			const int branches = int(_rand(3.0f, 6.99f) * taper) + 1;
			const float a0 = _rand(0.0f, Math::TAU);
			for (int b = 0; b < branches; b++) {
				const float a = a0 + b * Math::TAU / branches + _rand(-0.4f, 0.4f);
				const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
				const Vector3 dir = (at.basis.get_column(2) * Math::lerp(1.0f, 0.6f, open) + radial * Math::lerp(0.2f, 0.75f, open)).normalized();
				const float blen = _rand(0.025f, 0.08f) * taper + 0.01f;
				const float bb = _rand(0.2f, 0.5f); // The branches arch, the spikelets hang.
				const LocalVector<Transform3D> bf = _stem_frames(Transform3D(organ_frame(dir, radial), at.origin), blen, bb, 3);
				(void)_add_stem(Transform3D(organ_frame(dir, radial), at.origin), blen, 0.0003f, 0.00018f, bb, 3, 1.0f);
				const int n = int(_rand(2.0f, 5.99f));
				for (int k = 0; k < n; k++) {
					const Transform3D sf = _frame_at(bf, 1.0f - 0.6f * float(k) / float(n));
					const float draw_5 = _rand(-0.2f, 0.2f);
					const float draw_6 = _rand(-0.1f, 0.1f);
					const float draw_7 = _rand(-0.2f, 0.2f);
					const Vector3 sd = (sf.basis.get_column(2) * 0.5f + Vector3(0, -0.6f, 0) + Vector3(draw_7, draw_6, draw_5)).normalized();
					const float k_t = _rand(0.88f, 1.1f);
					const Color tint(head.r * k_t, head.g * k_t, head.b * k_t);
					const float sl = _rand(0.008f, 0.011f);
					_add_spikelet(sf.origin, sd, radial, sl, 0.0032f, tint);
					// The awn: a bent bristle twice the spikelet's length from its back.
					const Vector3 aw = (sd * 0.3f + radial * 0.7f + Vector3(0, 0.3f, 0)).normalized();
					(void)_add_stem(Transform3D(organ_frame(aw, sd), sf.origin + sd * sl * 0.35f), sl * 1.6f, 0.00014f, 0.00008f, 0.35f, 2, 1.0f, SURFACE_PETAL);
				}
			}
		}
	}
}

// Meadow foxtail (Alopecurus pratensis): a leafy tuft, culms to 110 cm (mostly 30 to 90) each with a dense, soft,
// cylindrical spike-like panicle 3 to 13 cm long and 6 to 10 mm thick, its small spikelets (4 to 6 mm) packed all
// round with short awns: grey-green, then purple with the hanging anthers in flower, pale straw-brown in seed. The
// earliest meadow grass: April to June.
void PlantGenerator::_build_meadow_foxtail() {
	_add_grass_tuft(int(_rand(10.0f, 16.0f)), 0.12f, 0.32f, 0.004f, 0.008f, 0.035f);
	const int culms = int(_rand(3.0f, 7.99f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int c = 0; c < culms; c++) {
		float progress = -1.0f;
		float dead = 0.0f;
		Bloom bloom = _bloom(rng.randf() < 0.3f, &progress, &dead);
		if (bloom == BLOOM_NONE) {
			if (!_heading()) {
				continue;
			}
			bloom = BLOOM_FLOWER; // Headed, not yet open: the head stands closed on the culm.
			progress = -0.5f;
		}
		const Wither wither(this, dead);
		const bool seed = bloom == BLOOM_SEED;
		const float draw_1 = _rand(1.4f, 1.54f);
		const float draw_2 = _rand(-0.3f, 0.3f);
		Transform3D base = stem_base(spin + c * GOLDEN_ANGLE + draw_2, draw_1);
		const float draw_3 = _rand(-0.02f, 0.02f);
		const float draw_4 = _rand(-0.02f, 0.02f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.35f, 0.85f);
		const Transform3D top = _add_stem(base, len, 0.0018f, 0.0012f, _rand(-0.1f, 0.18f), 9, 0.0f);
		const float plen = _rand(0.035f, 0.1f) * Math::lerp(0.7f, 1.0f, len / 0.85f);
		const float radius = _rand(0.003f, 0.0045f);
		const LocalVector<Transform3D> pf = _stem_frames(top, plen, _rand(0.0f, 0.1f), 5);
		(void)_add_stem(top, plen, 0.0012f, 0.0008f, 0.05f, 5, 1.0f);
		const float anthers = seed ? 0.0f : (progress <= -0.5f ? 0.0f : (progress < 0.0f ? 0.6f : Math::sin(float(Math::PI) * CLAMP(progress, 0.0f, 1.0f))));
		const Color head = seed ? Color(1.15f, 1.0f, 0.82f) : Color(0.9f, 1.0f, 0.92f).lerp(Color(1.0f, 0.78f, 1.0f), 0.65f * anthers);
		const int rings = int(plen / 0.0022f) + 3;
		const int around = 7;
		for (int r = 0; r < rings; r++) {
			const float s = (float(r) + 0.5f) / rings;
			const Transform3D at = _frame_at(pf, s);
			const float rr = radius * (1.0f - 0.6f * Math::pow(Math::abs(2.0f * s - 1.0f), 4.0f)); // Rounded ends.
			const float a0 = r * 0.45f + _rand(-0.2f, 0.2f);
			for (int k = 0; k < around; k++) {
				const float a = a0 + k * Math::TAU / around;
				const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
				const Vector3 sd = (at.basis.get_column(2) * 0.75f + radial * 0.65f).normalized();
				const float k_t = _rand(0.88f, 1.1f);
				_add_spikelet(at.origin + radial * rr * 0.45f, sd, radial, _rand(0.0042f, 0.0056f), 0.0018f, Color(head.r * k_t, head.g * k_t, head.b * k_t));
			}
		}
	}
}

// Tufted hair-grass (Deschampsia cespitosa): a dense tussock of narrow, rough, dark leaves, culms to 200 cm (mostly
// 50 to 150) with a wide, very open panicle 10 to 50 cm long of hair-thin branches in whorls, the tiny spikelets
// (3 to 5 mm) near their tips: a silvery purple haze in flower, golden then straw in seed, standing into winter. Damp
// meadows and wet hollows. June to August.
void PlantGenerator::_build_tufted_hair_grass() {
	_add_grass_tuft(int(_rand(28.0f, 44.0f)), 0.15f, 0.45f, 0.002f, 0.004f, 0.07f);
	const int culms = int(_rand(5.0f, 10.99f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int c = 0; c < culms; c++) {
		float progress = -1.0f;
		float dead = 0.0f;
		Bloom bloom = _bloom(rng.randf() < 0.3f, &progress, &dead);
		if (bloom == BLOOM_NONE) {
			if (!_heading()) {
				continue;
			}
			bloom = BLOOM_FLOWER; // Headed, not yet open: the head stands closed on the culm.
			progress = -0.5f;
		}
		const Wither wither(this, MIN(dead, 0.75f)); // Bleached, not rotten: the heads stand through winter.
		const bool seed = bloom == BLOOM_SEED;
		const float draw_1 = _rand(1.25f, 1.5f);
		const float draw_2 = _rand(-0.3f, 0.3f);
		Transform3D base = stem_base(spin + c * GOLDEN_ANGLE + draw_2, draw_1); // Splaying from the tussock.
		const float draw_3 = _rand(-0.05f, 0.05f);
		const float draw_4 = _rand(-0.05f, 0.05f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.45f, 1.05f);
		const Transform3D top = _add_stem(base, len, 0.0016f, 0.001f, _rand(0.0f, 0.25f), 10, 0.0f);
		const float plen = _rand(0.12f, 0.35f) * Math::lerp(0.7f, 1.0f, len / 1.05f);
		const float pbend = _rand(0.1f, 0.35f);
		const LocalVector<Transform3D> pf = _stem_frames(top, plen, pbend, 8);
		(void)_add_stem(top, plen, 0.0008f, 0.0003f, pbend, 8, 1.0f);
		const float flush = _rand(0.0f, 1.0f);
		const Color head = seed ? Color(1.35f, 1.2f, 0.78f).lerp(Color(1.2f, 1.1f, 0.85f), flush) : Color(1.0f, 0.95f, 1.05f).lerp(Color(1.15f, 0.8f, 1.15f), flush);
		const int whorls = int(_rand(6.0f, 9.99f));
		for (int w = 0; w < whorls; w++) {
			const float s = (float(w) + _rand(0.2f, 0.8f)) / whorls;
			const Transform3D at = _frame_at(pf, s);
			const float taper = 1.0f - 0.75f * s; // A wide pyramid.
			const int branches = int(_rand(3.0f, 5.99f));
			const float a0 = _rand(0.0f, Math::TAU);
			for (int b = 0; b < branches; b++) {
				const float a = a0 + b * Math::TAU / branches + _rand(-0.4f, 0.4f);
				const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
				const Vector3 dir = (at.basis.get_column(2) * (seed ? 0.8f : (progress <= -0.5f ? 3.0f : 0.5f)) + radial).normalized(); // Contracted before it opens.
				const float blen = _rand(0.03f, 0.12f) * taper + 0.015f;
				const Transform3D bt(organ_frame(dir, radial), at.origin);
				const LocalVector<Transform3D> bf = _stem_frames(bt, blen, 0.15f, 3);
				(void)_add_stem(bt, blen, 0.00022f, 0.00012f, 0.15f, 3, 1.0f);
				// The spikelets on the outer half of the branch, a few on short side stalks.
				const int n = int(_rand(9.0f, 15.99f));
				for (int k = 0; k < n; k++) {
					const Transform3D sf = _frame_at(bf, _rand(0.35f, 1.0f));
					const float draw_5 = _rand(-0.4f, 0.4f);
					const float draw_6 = _rand(-0.2f, 0.3f);
					const float draw_7 = _rand(-0.4f, 0.4f);
					const Vector3 sd = (sf.basis.get_column(2) + Vector3(draw_7, draw_6, draw_5)).normalized();
					const float k_t = _rand(0.85f, 1.12f);
					_add_spikelet(sf.origin + sd * 0.002f, sd, radial, _rand(0.0035f, 0.005f), 0.0017f, Color(head.r * k_t, head.g * k_t, head.b * k_t));
				}
			}
		}
	}
}

// The tall meadow flowers (docs/ideas/vegetation.md, "Tall meadow flowers"): the herbs that stand in the tall grass's
// heads, sizes and months from Stace (2010). Stems from a basal rosette; the flowers by the season (_bloom()).

// A flowering stem from p_base: p_len long with p_leaves pairs (or singles) of stem leaves, forking at its top into
// p_heads flower stalks; returns the stalks' tips (their frames, z along the stalk).
LocalVector<Transform3D> PlantGenerator::_tall_herb_stem(const Transform3D &p_base, float p_len, float p_r0, int p_leaves, bool p_opposite, const Leaf &p_leaf, int p_heads, float p_stalk) {
	const float bend = _rand(-0.15f, 0.15f);
	const LocalVector<Transform3D> fr = _stem_frames(p_base, p_len, bend, 10);
	const Transform3D top = _add_stem(p_base, p_len, p_r0, p_r0 * 0.55f, bend, 10, 0.0f);
	float spin = _rand(0.0f, Math::TAU);
	for (int k = 0; k < p_leaves; k++) {
		const float s = 0.15f + 0.65f * float(k) / MAX(p_leaves, 1);
		const Transform3D at = _frame_at(fr, s);
		const float shrink = 1.0f - 0.45f * s;
		for (int side = 0; side < (p_opposite ? 2 : 1); side++) {
			const float a = spin + side * float(Math::PI);
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			Leaf l = p_leaf;
			l.length *= shrink * _rand(0.85f, 1.1f);
			l.width *= shrink;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial + at.basis.get_column(2) * 0.7f).normalized(), at.basis.get_column(2)), at.origin), l, 0.3f + 0.5f * s);
		}
		spin += p_opposite ? float(Math::PI) * 0.5f : GOLDEN_ANGLE;
	}
	LocalVector<Transform3D> tips;
	if (p_heads <= 1) {
		tips.push_back(top);
		return tips;
	}
	// A loose cyme: the stalks fork from the top in turn, spreading.
	for (int h = 0; h < p_heads; h++) {
		const float a = spin + h * GOLDEN_ANGLE;
		const Vector3 radial = top.basis.get_column(0) * Math::cos(a) + top.basis.get_column(1) * Math::sin(a);
		const Transform3D at = _frame_at(fr, 1.0f - 0.08f * h);
		const Transform3D sb(organ_frame((at.basis.get_column(2) + radial * _rand(0.5f, 0.9f)).normalized(), radial), at.origin);
		const float draw_1 = _rand(-0.3f, 0.1f);
		const float draw_2 = _rand(0.7f, 1.2f);
		tips.push_back(_add_stem(sb, p_stalk * draw_2, p_r0 * 0.45f, p_r0 * 0.3f, draw_1, 4, 0.7f));
	}
	return tips;
}

// A flower's facing at a stalk's tip: out from the plant and up (heads turn to the open sky and the light round them,
// not straight up), so a side view sees their faces as one does in a meadow.
static Vector3 flower_facing(const Transform3D &p_tip, float p_up) {
	Vector3 out(p_tip.origin.x, 0.0f, p_tip.origin.z);
	if (out.length() < 0.01f) {
		out = Vector3(p_tip.basis.get_column(2).x, 0.0f, p_tip.basis.get_column(2).z);
	}
	out = out.length() > 1e-4f ? out.normalized() : Vector3(1, 0, 0);
	return (out + Vector3(0, p_up, 0)).normalized();
}

// Ox-eye daisy (Leucanthemum vulgare): a rosette of long-stalked, spoon-shaped, round-toothed leaves; stems 20 to 70
// (to 100) cm with clasping toothed leaves, usually a single head 25 to 50 mm across: 15 to 25 white rays round a
// flat yellow disc. May to September. In seed, the disc alone, browning.
void PlantGenerator::_build_ox_eye_daisy() {
	const float spin = _rand(0.0f, Math::TAU);
	const int basal = int(_rand(5.0f, 10.99f));
	for (int i = 0; i < basal; i++) {
		Leaf l;
		l.shape = LEAF_SPATULATE;
		l.length = _rand(0.06f, 0.12f);
		l.width = l.length * 0.3f;
		l.petiole = 0.45f;
		l.lobes = 4;
		l.lobe_depth = 0.12f;
		l.round_lobes = true;
		l.fold = 0.15f;
		l.bend = _rand(0.4f, 0.8f);
		l.segments = 8;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, _rand(0.25f, 0.6f)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), l, 0.0f);
	}
	Leaf stem_leaf;
	stem_leaf.shape = LEAF_LANCEOLATE;
	stem_leaf.length = 0.05f;
	stem_leaf.width = 0.01f;
	stem_leaf.lobes = 5;
	stem_leaf.lobe_depth = 0.18f;
	stem_leaf.bend = 0.25f;
	stem_leaf.segments = 6;
	const int stems = int(_rand(1.0f, 4.99f));
	for (int st = 0; st < stems; st++) {
		const Bloom bloom = _bloom();
		if (bloom == BLOOM_NONE) {
			continue;
		}
		Transform3D base = stem_base(spin + st * 2.3f, _rand(1.38f, 1.53f));
		const float draw_1 = _rand(-0.02f, 0.02f);
		const float draw_2 = _rand(-0.02f, 0.02f);
		base.origin = Vector3(draw_2, 0.0f, draw_1);
		const float draw_3 = rng.randf();
		const float draw_4 = _rand(4.0f, 7.99f);
		const float draw_5 = _rand(0.35f, 0.7f);
		const LocalVector<Transform3D> tips = _tall_herb_stem(base, draw_5, 0.0022f, int(draw_4), false, stem_leaf, draw_3 < 0.2f ? 2 : 1, 0.1f);
		for (const Transform3D &tip : tips) {
			// The head faces up and a little out, to the light.
			const Transform3D top(organ_frame(flower_facing(tip, _rand(0.8f, 1.6f)), Vector3(0, 1, 0)), tip.origin);
			if (bloom == BLOOM_SEED) {
				_add_head(SURFACE_CENTRE, top, _rand(0.006f, 0.008f), 0.004f, Color(0.55f, 0.48f, 0.3f));
				continue;
			}
			Leaf ray;
			ray.shape = LEAF_SPATULATE;
			ray.length = _rand(0.014f, 0.02f);
			ray.width = ray.length * 0.32f;
			ray.fold = 0.05f;
			ray.bend = 0.2f;
			ray.segments = 4;
			const float draw_7 = _rand(15.0f, 25.99f);
			const float draw_8 = _rand(0.007f, 0.009f);
			_add_ray_flower(top, draw_8, int(draw_7), ray);
		}
	}
}

// Meadow cranesbill (Geranium pratense): long-stalked basal leaves 7 to 15 cm across, palmately cut into seven
// deeply toothed lobes; stems 30 to 80 (to 100) cm, branching above into pairs of saucer flowers 25 to 40 mm across,
// five rounded violet-blue petals veined darker. June to September. In seed, the long beaked fruits (the crane's
// bill) on stalks bent down.
void PlantGenerator::_build_meadow_cranesbill() {
	const float spin = _rand(0.0f, Math::TAU);
	const int basal = int(_rand(5.0f, 9.99f));
	for (int i = 0; i < basal; i++) {
		Leaf l;
		l.shape = LEAF_PALMATE;
		l.length = _rand(0.07f, 0.13f);
		l.width = l.length * 1.05f;
		l.petiole = 0.55f;
		l.lobes = 3;
		l.lobe_depth = 0.75f;
		l.fold = 0.2f;
		l.bend = _rand(0.3f, 0.8f);
		l.segments = 12;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, _rand(0.6f, 1.0f)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), l, 0.0f);
	}
	Leaf stem_leaf;
	stem_leaf.shape = LEAF_PALMATE;
	stem_leaf.length = 0.06f;
	stem_leaf.width = 0.065f;
	stem_leaf.petiole = 0.3f;
	stem_leaf.lobes = 3;
	stem_leaf.lobe_depth = 0.75f;
	stem_leaf.bend = 0.4f;
	stem_leaf.segments = 10;
	const int stems = int(_rand(2.0f, 4.99f));
	for (int st = 0; st < stems; st++) {
		float progress = -1.0f;
		const Bloom bloom = _bloom(true, &progress);
		if (bloom == BLOOM_NONE) {
			continue;
		}
		Transform3D base = stem_base(spin + st * 2.1f, _rand(1.3f, 1.5f));
		const float draw_1 = _rand(-0.03f, 0.03f);
		const float draw_2 = _rand(-0.03f, 0.03f);
		base.origin = Vector3(draw_2, 0.0f, draw_1);
		const float draw_3 = _rand(3.0f, 6.99f);
		const float draw_4 = _rand(2.0f, 3.99f);
		const float draw_5 = _rand(0.3f, 0.62f);
		const LocalVector<Transform3D> tips = _tall_herb_stem(base, draw_5, 0.0024f, int(draw_4), true, stem_leaf, int(draw_3), 0.07f);
		for (const Transform3D &tip : tips) {
			// Each stalk ends in a pair.
			for (int f = 0; f < 2; f++) {
				const Vector3 side = tip.basis.get_column(0) * (f == 0 ? 1.0f : -1.0f);
				const Transform3D fb(organ_frame((tip.basis.get_column(2) + side * 0.6f).normalized(), tip.basis.get_column(1)), tip.origin);
				const Transform3D ft = _add_stem(fb, _rand(0.02f, 0.035f), 0.0007f, 0.0006f, 0.2f, 3, 0.8f);
				const bool fruit = bloom == BLOOM_SEED || rng.randf() < 0.15f;
				if (fruit) {
					// The fruit's stalk turns down, the beak points up again.
					const Transform3D beak(organ_frame(Vector3(0, 1, 0), ft.basis.get_column(0)), ft.origin);
					_add_head(SURFACE_STEM, beak, 0.002f, 0.004f, Color(0.9f, 0.95f, 0.8f));
					(void)_add_stem(beak, _rand(0.02f, 0.03f), 0.0008f, 0.0002f, 0.05f, 3, 1.0f);
					continue;
				}
				// Facing up and out: a wide saucer of five rounded petals.
				const Transform3D top(organ_frame((ft.basis.get_column(2) + Vector3(0, 1.2f, 0)).normalized(), ft.basis.get_column(0)), ft.origin);
				Leaf petal;
				petal.shape = LEAF_ROUND;
				petal.length = _rand(0.014f, 0.018f);
				petal.width = petal.length * 0.95f;
				petal.fold = 0.12f;
				petal.bend = -0.12f;
				petal.segments = 6;
				const Basis b = top.basis.orthonormalized();
				const float s0 = _rand(0.0f, Math::TAU);
				for (int k = 0; k < 5; k++) {
					const float a = s0 + k * Math::TAU / 5.0f;
					const Vector3 radial = b.get_column(0) * Math::cos(a) + b.get_column(1) * Math::sin(a);
					const Vector3 fwd = (radial * Math::cos(0.3f) + b.get_column(2) * Math::sin(0.3f)).normalized();
					_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(fwd, b.get_column(2)), top.origin + radial * 0.001f), petal, 1.0f, 1.0f, Color(_rand(0.92f, 1.08f), 1.0f, 1.0f));
				}
				_add_head(SURFACE_CENTRE, top, 0.0025f, 0.003f);
			}
		}
	}
}

// Red campion (Silene dioica): soft-hairy, opposite oval leaves, stems 30 to 90 cm forking above into loose clusters
// of flowers 18 to 25 mm across, five deeply notched rose-pink petals over a reddish, ribbed calyx tube. May to June,
// then on and off into autumn; meadows by hedges and woods, the edges and part shade. In seed, egg-shaped capsules.
void PlantGenerator::_build_red_campion() {
	const float spin = _rand(0.0f, Math::TAU);
	const int basal = int(_rand(4.0f, 7.99f));
	for (int i = 0; i < basal; i++) {
		Leaf l;
		l.shape = LEAF_OVATE;
		l.length = _rand(0.06f, 0.11f);
		l.width = l.length * 0.45f;
		l.petiole = 0.35f;
		l.fold = 0.2f;
		l.bend = _rand(0.4f, 0.8f);
		l.segments = 8;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, _rand(0.35f, 0.7f)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), l, 0.0f);
	}
	Leaf stem_leaf;
	stem_leaf.shape = LEAF_OVATE;
	stem_leaf.length = 0.06f;
	stem_leaf.width = 0.025f;
	stem_leaf.bend = 0.35f;
	stem_leaf.segments = 6;
	const int stems = int(_rand(2.0f, 4.99f));
	for (int st = 0; st < stems; st++) {
		const Bloom bloom = _bloom(true);
		if (bloom == BLOOM_NONE) {
			continue;
		}
		Transform3D base = stem_base(spin + st * 2.4f, _rand(1.35f, 1.52f));
		const float draw_1 = _rand(-0.025f, 0.025f);
		const float draw_2 = _rand(-0.025f, 0.025f);
		base.origin = Vector3(draw_2, 0.0f, draw_1);
		const float draw_3 = _rand(3.0f, 6.99f);
		const float draw_4 = _rand(3.0f, 4.99f);
		const float draw_5 = _rand(0.3f, 0.65f);
		const LocalVector<Transform3D> tips = _tall_herb_stem(base, draw_5, 0.0022f, int(draw_4), true, stem_leaf, int(draw_3), 0.05f);
		for (const Transform3D &tip : tips) {
			const bool fruit = bloom == BLOOM_SEED || rng.randf() < 0.2f;
			const Transform3D up(organ_frame(flower_facing(tip, _rand(0.4f, 1.0f)), Vector3(0, 1, 0)), tip.origin);
			if (fruit) {
				_add_head(SURFACE_STEM, up, 0.0045f, 0.012f, Color(0.95f, 0.85f, 0.65f));
				continue;
			}
			// The calyx tube, then the petals spreading flat from its mouth.
			_add_head(SURFACE_CENTRE, up, 0.0035f, 0.011f, Color(1.0f, 1.0f, 1.0f));
			const Transform3D mouth(up.basis, up.origin + up.basis.get_column(2) * 0.011f);
			Leaf petal;
			petal.shape = LEAF_SPATULATE;
			petal.length = _rand(0.011f, 0.014f);
			petal.width = petal.length * 0.85f;
			petal.lobes = 1;
			petal.lobe_depth = 0.45f; // Notched: two lobes.
			petal.fold = 0.08f;
			petal.bend = 0.15f;
			petal.segments = 4;
			const Basis b = mouth.basis.orthonormalized();
			const float s0 = _rand(0.0f, Math::TAU);
			for (int k = 0; k < 5; k++) {
				const float a = s0 + k * Math::TAU / 5.0f;
				const Vector3 radial = b.get_column(0) * Math::cos(a) + b.get_column(1) * Math::sin(a);
				const Vector3 fwd = (radial + b.get_column(2) * 0.15f).normalized();
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(fwd, b.get_column(2)), mouth.origin), petal, 1.0f, 1.0f, Color(1.0f, _rand(0.9f, 1.1f), 1.0f));
			}
		}
	}
}

// Dead grass: last year's straw. Blades bent, broken and lodged flat, a few still green at the
// base; this is what keeps a real meadow from looking freshly mown.
void PlantGenerator::_build_dry_grass() {
	const int blades = int(_rand(18.0f, 34.0f));
	for (int i = 0; i < blades; i++) {
		Leaf l;
		l.shape = LEAF_LINEAR;
		const bool broken = rng.randf() < 0.3f;
		const bool lodged = rng.randf() < 0.45f;
		l.length = _rand(0.1f, 0.35f) * (broken ? 0.45f : 1.0f);
		l.width = _rand(0.003f, 0.006f);
		l.fold = 0.5f;
		l.bend = lodged ? _rand(0.05f, 0.4f) : _rand(0.3f, 1.0f);
		l.twist = _rand(-1.2f, 1.2f);
		l.segments = 6;
		const float draw_1 = _rand(-0.04f, 0.04f);
		const float draw_2 = _rand(-0.04f, 0.04f);
		const Vector3 at(draw_2, 0.0f, draw_1);
		const float elev = lodged ? _rand(0.1f, 0.35f) : _rand(0.9f, 1.4f);
		const float k = _rand(0.75f, 1.2f);
		Color tint(0.75f, 1.05f, 0.7f);
		if (!(rng.randf() < 0.15f)) {
			const float blue = _rand(0.85f, 1.0f);
			const float green = _rand(0.92f, 1.02f);
			tint = Color(k, k * green, k * blue);
		}
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(_rand(0.0f, Math::TAU), elev), Vector3(0, 1, 0)), at), l, 0.0f, 0.8f, tint);
	}
}

// Leaf litter: fallen leaves of several shapes lying on the ground, edges curled as they dry,
// in browns, ochres and the odd late yellow; a couple of twigs and dry blades among them.
void PlantGenerator::_build_leaf_litter() {
	// Generic leaves (no stand given): p_count of them, p_lift above the card's ground.
	auto generic = [&](int p_count, float p_lift) {
		for (int i = 0; i < p_count; i++) {
			Leaf l;
			const float pick = rng.randf();
			l.shape = pick < 0.4f ? LEAF_OVATE : (pick < 0.7f ? LEAF_LANCEOLATE : LEAF_ROUND);
			l.length = _rand(0.035f, 0.08f);
			l.width = l.length * (l.shape == LEAF_LANCEOLATE ? 0.35f : 0.65f);
			l.petiole = 0.1f;
			if (pick > 0.85f) {
				l.lobes = 3; // Oak-like.
				l.lobe_depth = 0.35f;
			}
			l.fold = _rand(-0.4f, 0.5f); // Curled up or cupped down as it dried.
			l.bend = _rand(-0.6f, 0.6f);
			l.twist = _rand(-0.5f, 0.5f);
			l.segments = 6;
			Vector3 n;
			const Vector3 at = _litter_spot(p_lift, n);
			const float k = _rand(0.6f, 1.25f);
			const float hue = rng.randf();
			const Color tint = hue < 0.15f ? Color(1.5f, 1.3f, 0.5f) : (hue < 0.35f ? Color(1.3f, 0.8f, 0.5f) : Color(k, k * 0.95f, k * 0.9f));
			// Lying nearly flat, tilted a little; upper or under side up.
			const float draw_1 = _rand(-0.12f, 0.12f);
			const float draw_2 = _rand(0.0f, Math::TAU);
			Vector3 fwd = polar_dir(draw_2, draw_1);
			if (litter_heap.y > 0.0f) {
				fwd = (fwd - n * fwd.dot(n)).normalized() + n * fwd.y;
			}
			const Vector3 up = rng.randf() < 0.7f ? n : -n;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(fwd, up), at), l, 0.15f, 0.85f, tint);
		}
	};
	// A leaf bank's heap (litter_heap) holds as many leaves over its ellipse as a card over its disc, and no twigs.
	const float heap_k = litter_heap.y > 0.0f ? litter_heap.x * litter_heap.z / (0.13f * 0.13f) : 1.0f;
	if (!litter_leaves.is_empty()) {
		_build_stand_litter(litter_heap.y > 0.0f ? 2.2f : 1.3f);
	} else {
		generic(int(_rand(14.0f, 26.0f) * heap_k * (litter_heap.y > 0.0f ? 1.7f : 1.0f)), 0.0f);
	}
	const int twig_draw = int(_rand(0.0f, 4.0f));
	const int twigs = litter_heap.y > 0.0f ? 0 : twig_draw;
	for (int t = 0; t < twigs; t++) {
		const float draw_3 = _rand(-0.1f, 0.1f);
		const float draw_4 = _rand(-0.1f, 0.1f);
		const float draw_5 = _rand(-0.05f, 0.05f);
		const float draw_6 = _rand(0.0f, Math::TAU);
		Transform3D b(organ_frame(polar_dir(draw_6, draw_5), Vector3(0, 1, 0)), Vector3(draw_4, 0.003f, draw_3));
		const float draw_7 = _rand(-0.3f, 0.3f);
		const float draw_8 = _rand(0.06f, 0.18f);
		const Transform3D e = _add_stem(b, draw_8, 0.0025f, 0.0012f, draw_7, 3, 0.05f);
		if (rng.randf() < 0.6f) {
			Transform3D side(organ_frame(e.basis.get_column(2) + e.basis.get_column(0) * 0.7f, Vector3(0, 1, 0)), b.origin.lerp(e.origin, 0.6f));
			(void)_add_stem(side, _rand(0.03f, 0.06f), 0.0012f, 0.0007f, 0.0f, 2, 0.05f);
		}
	}
	// The near-camera card (litter_deposit > 1; docs/ideas/ground-detail-vegetation.md, item 3): the dead-leaves
	// model (Matheron 1968), leaves falling in sequence over the ones down, so what shows is the top layer. The
	// card's own leaves and twigs come first, from the same seed as the far card, so the swap only adds leaves:
	// more layers on top, each a little higher, and broken twig ends among them.
	if (litter_deposit > 1.0f) {
		const float extra = litter_deposit - 1.0f;
		if (!litter_leaves.is_empty()) {
			_build_stand_litter(1.3f * extra, 0.005f);
		} else {
			generic(int(20.0f * extra), 0.005f);
		}
		_add_twig_ends(int(_rand(2.0f, 5.0f) * extra), 0.006f);
	}
}

// Broken twig ends a few centimetres long lying in the litter, p_lift above the card's ground.
void PlantGenerator::_add_twig_ends(int p_count, float p_lift) {
	for (int t = 0; t < p_count; t++) {
		const float r = 0.12f * Math::sqrt(rng.randf());
		const float a = _rand(0.0f, Math::TAU);
		const float draw_1 = _rand(-0.06f, 0.06f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D b(organ_frame(polar_dir(draw_2, draw_1), Vector3(0, 1, 0)), Vector3(Math::cos(a) * r, p_lift + 0.0015f, Math::sin(a) * r));
		const float draw_3 = _rand(-0.2f, 0.2f);
		const float draw_4 = _rand(0.0012f, 0.0025f);
		const float draw_5 = _rand(0.02f, 0.06f);
		const Transform3D e = _add_stem(b, draw_5, draw_4, 0.0009f, draw_3, 2, 0.05f);
		if (rng.randf() < 0.3f) {
			// A bud or a short fork at the tip.
			Transform3D side(organ_frame(e.basis.get_column(2) + e.basis.get_column(0) * 0.8f, Vector3(0, 1, 0)), e.origin);
			(void)_add_stem(side, _rand(0.008f, 0.02f), 0.0009f, 0.0005f, 0.0f, 2, 0.05f);
		}
	}
}

// The stand's own fallen leaves (docs/ideas/forest-floor.md, step 6): each entry of litter_leaves
// is a leaf form as TreeGenerator.get_leaf_form() gives it (kind, count, depth, width as half width
// over length, size in metres) with the stand's share of the litter ("share"), its fallen colour
// ("color", the autumn colour) and the share of this year's leaves still fresh ("fresh"). Fresh
// leaves keep that colour; older ones fade to a dull tan brown and curl. A card
// carries about 1.3 layers of leaves over its disc, so big leaves come few and small ones many.
void PlantGenerator::_build_stand_litter(float p_layers, float p_lift) {
	float total = 0.0f;
	for (int i = 0; i < litter_leaves.size(); i++) {
		total += float(Dictionary(litter_leaves[i]).get("share", 1.0f));
	}
	if (total <= 0.0f) {
		return;
	}
	const float disc = 0.13f;
	// A leaf bank's heap holds as many leaves over its ellipse as a card over its disc.
	const float area_k = litter_heap.y > 0.0f ? litter_heap.x * litter_heap.z / (disc * disc) : 1.0f;
	float area_left = p_layers * Math::PI * disc * disc * area_k;
	const int guard_max = int(60.0f * MAX(p_layers, 1.3f) / 1.3f * area_k);
	int guard = 0;
	while (area_left > 0.0f && guard++ < guard_max) {
		float pick = rng.randf() * total;
		Dictionary f = litter_leaves[0];
		for (int i = 0; i < litter_leaves.size(); i++) {
			f = litter_leaves[i];
			pick -= float(f.get("share", 1.0f));
			if (pick <= 0.0f) {
				break;
			}
		}
		const int kind = int(f.get("kind", 0));
		const int count = int(f.get("count", 0));
		const float depth = float(f.get("depth", 0.0f));
		const float half_w = CLAMP(float(f.get("width", 0.3f)), 0.05f, 0.7f);
		const float size = CLAMP(float(f.get("size", 0.08f)), 0.02f, 0.4f) * _rand(0.75f, 1.15f);
		const Color fallen = f.get("color", Color(0.35f, 0.2f, 0.07f));
		const float fresh = CLAMP(float(f.get("fresh", 0.3f)), 0.0f, 1.0f);
		// Weathered: a duller, paler tan-brown as the pigments break down and the tissue thins.
		const bool is_fresh = rng.randf() < fresh;
		const float k = _rand(0.8f, 1.15f);
		Color c = is_fresh ? fallen : fallen.lerp(Color(0.36f, 0.25f, 0.15f), _rand(0.4f, 0.8f)); // Bleached tan-brown.
		c = c * k;
		Color tint(c.r / MAX(leaf_color.r, 0.01f), c.g / MAX(leaf_color.g, 0.01f), c.b / MAX(leaf_color.b, 0.01f));
		Vector3 up;
		const Vector3 at = _litter_spot(p_lift, up);
		const float draw_1 = _rand(-0.12f, 0.12f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Vector3 fwd = polar_dir(draw_2, draw_1);
		if (litter_heap.y > 0.0f) {
			fwd = (fwd - up * fwd.dot(up)).normalized() + up * fwd.y; // Lying along the heap's face.
		}
		// About a third lie underside up: paler and duller (the lower epidermis, hairier and without
		// the upper's wax). Shown by colour, the face still up, so a lying leaf is never drawn from
		// its back face (whose flipped normal map read black or flat in close-ups).
		if (rng.randf() >= 0.7f) {
			tint = tint.lerp(tint * 1.25f, 0.8f) * Color(1.0f, 1.0f, 1.08f);
		}
		const Basis frame = organ_frame(fwd, up);
		const float curl = is_fresh ? 0.6f : 1.0f; // Older leaves dry and curl more.
		Leaf l;
		l.shape = LEAF_OVATE;
		l.length = size;
		l.width = size * 2.0f * half_w;
		l.petiole = 0.08f;
		l.fold = _rand(-0.4f, 0.5f) * curl;
		l.bend = _rand(-0.6f, 0.6f) * curl;
		l.twist = _rand(-0.5f, 0.5f) * curl;
		l.segments = litter_heap.y > 0.0f ? 4 : 6; // A leaf bank's many leaves: coarser, mostly seen from metres off.
		float area = 0.6f * l.length * l.width;
		switch (kind) {
			case 1: // Lobed (oaks, hawthorn): rounded lobes along the sides.
				l.lobes = MAX(count, 1);
				l.lobe_depth = CLAMP(depth, 0.0f, 0.8f);
				l.round_lobes = true;
				l.segments = MAX(6, l.lobes * 3);
				area *= 1.0f - 0.5f * l.lobe_depth;
				_add_leaf(SURFACE_LEAF, Transform3D(frame, at), l, 0.15f, 0.85f, tint);
				break;
			case 2: // Palmate (maples, sycamore): broad, deep round lobes.
				l.shape = LEAF_PALMATE;
				l.width = size * 1.05f;
				l.lobes = MAX((count - 1) / 2, 1);
				l.lobe_depth = CLAMP(depth, 0.0f, 0.8f);
				l.segments = 8;
				area = 0.5f * l.length * l.width;
				_add_leaf(SURFACE_LEAF, Transform3D(frame, at), l, 0.15f, 0.85f, tint);
				break;
			case 3: { // Pinnate (ash, rowan, elder): mostly loose leaflets, now and then a whole leaf.
				const int n = MAX(count, 3);
				Leaf lf = l;
				lf.shape = LEAF_LANCEOLATE;
				lf.length = size * 2.4f / (n + 1);
				lf.width = lf.length * 0.36f;
				lf.petiole = 0.03f;
				if (rng.randf() < 0.3f) {
					Leaf rachis;
					rachis.shape = LEAF_LINEAR;
					rachis.length = size;
					rachis.width = 0.0025f;
					rachis.fold = 0.0f;
					rachis.bend = l.bend * 0.3f;
					rachis.segments = 3;
					_add_leaf(SURFACE_LEAF, Transform3D(frame, at), rachis, 0.15f, 0.85f, tint);
					for (int q = 0; q < n; q++) {
						const float u = (q / 2 + 1.0f) / (n / 2 + 1.0f);
						const float side = (q % 2 == 0) ? 1.0f : -1.0f;
						const Vector3 d = (frame.get_column(2) * 0.6f + frame.get_column(0) * side).normalized();
						const Vector3 p = at + frame.get_column(2) * (q == n - 1 ? size : u * size * 0.9f);
						_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(q == n - 1 ? frame.get_column(2) : d, frame.get_column(1)), p), lf, 0.15f, 0.85f, tint);
					}
					area = 0.6f * lf.length * lf.width * n;
				} else {
					_add_leaf(SURFACE_LEAF, Transform3D(frame, at), lf, 0.15f, 0.85f, tint);
					area = 0.6f * lf.length * lf.width;
				}
			} break;
			case 4: { // Digitate (horse chestnut): leaflets spread from one point.
				const int n = MAX(count, 5);
				Leaf lf = l;
				lf.shape = LEAF_SPATULATE;
				lf.length = size * 0.6f;
				lf.width = lf.length * 0.42f;
				lf.petiole = 0.0f;
				const float spread = 2.6f;
				for (int q = 0; q < n; q++) {
					const float ang = (float(q) / MAX(n - 1, 1) - 0.5f) * spread;
					const Vector3 d = (frame.get_column(2) * Math::cos(ang) + frame.get_column(0) * Math::sin(ang)).normalized();
					Leaf lq = lf;
					lq.length *= 1.0f - 0.35f * Math::abs(ang) / spread * 2.0f;
					_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, frame.get_column(1)), at), lq, 0.15f, 0.85f, tint);
				}
				area = 0.5f * lf.length * lf.width * n;
			} break;
			case 5: // Needles: the needle litter preset lies under conifers.
				area = 0.0f;
				break;
			default: // Simple (beech, birch, lime, alder, willow, hazel).
				_add_leaf(SURFACE_LEAF, Transform3D(frame, at), l, 0.15f, 0.85f, tint);
				break;
		}
		area_left -= MAX(area, 0.0004f);
	}
}

// Moss cushion (Polytrichum-like hair moss): a low dark mound packed with upright shoots, each a
// star of narrow leaves; densest and tallest in the middle.
void PlantGenerator::_build_moss() {
	// The cushion's surface is the packed shoot tips; at this size geometry per shoot would cost
	// thousands of triangles, so the mound is a lumpy dome carrying a generated shoot-tip texture
	// (albedo, normal, translucency; _bake_moss_texture), with loose shoots only along the rim
	// and a few standing proud, where the silhouette shows them.
	// Feather mosses (Hylocomium, Pleurozium) under conifers: wide, flat, loose carpets.
	const bool carpet = preset == PRESET_FEATHER_MOSS;
	// Bog moss hummocks (Sphagnum capillifolium, S. papillosum): mounds 40 to 90 cm across and 10 to
	// 30 cm high of packed shoots, their surface the star-shaped capitula (Rydin and Jeglum, "The
	// Biology of Peatlands", 2013). Lawns and hollows are the same mound, lower and wider.
	const bool hummock = preset == PRESET_SPHAGNUM;
	// Pincushion moss (Leucobryum glaucum) on acid oak, beech and pine floors: tight round cushions 4 to 20 cm
	// across and nearly half as high, smooth-domed, pale glaucous (Atherton, Bosanquet and Lawley 2010,
	// "Mosses and Liverworts of Britain and Ireland"). Often several crowded together.
	const bool pincushion = preset == PRESET_PINCUSHION_MOSS;
	float radius = carpet ? _rand(0.18f, 0.32f) : _rand(0.06f, 0.12f);
	float height = radius * (carpet ? _rand(0.08f, 0.13f) : _rand(0.22f, 0.35f));
	if (hummock) {
		radius = _rand(0.2f, 0.45f);
		height = radius * _rand(0.3f, 0.6f);
	}
	if (pincushion) {
		radius = _rand(0.02f, 0.1f);
		height = radius * _rand(0.55f, 0.8f);
	}
	Builder &b = builders[SURFACE_CENTRE];
	const int rings = hummock ? 12 : 8;
	const int sectors = hummock ? 40 : 28;
	const int first = b.verts.size();
	float ph[6];
	for (float &p : ph) {
		p = _rand(0.0f, Math::TAU);
	}
	auto rim = [&](float p_a) {
		// An irregular outline: a few lobes.
		return radius * (1.0f + 0.12f * Math::sin(3.0f * p_a + ph[0]) + 0.07f * Math::sin(5.0f * p_a + ph[1]));
	};
	for (int r = 0; r <= rings; r++) {
		const float u = float(r) / rings; // 0 at the centre, 1 at the rim.
		for (int k = 0; k < sectors; k++) {
			const float a = k * Math::TAU / sectors;
			const float rr = rim(a) * u;
			const float x = Math::cos(a) * rr;
			const float z = Math::sin(a) * rr;
			// Sphagnum hummocks are broad and smooth, a few low swells over the dome.
			float lump = hummock ? 1.0f + 0.1f * Math::sin(x * 9.0f + ph[2]) * Math::sin(z * 8.0f + ph[3]) + 0.04f * Math::sin(x * 23.0f + ph[4] + z * 17.0f)
								 : 1.0f + 0.18f * Math::sin(x * 70.0f + ph[2]) * Math::sin(z * 63.0f + ph[3]) + 0.1f * Math::sin(x * 150.0f + ph[4] + z * 90.0f);
			if (pincushion) {
				// Smooth, close-packed domes, bulging over their foot.
				lump = 1.0f + 0.05f * Math::sin(x * 90.0f + ph[2]) * Math::sin(z * 80.0f + ph[3]);
			}
			const float y = height * Math::pow(MAX(0.0f, 1.0f - u * u), pincushion ? 0.55f : 0.9f) * lump - 0.004f;
			b.verts.push_back(Vector3(x, y, z));
			b.uvs.push_back(Vector2(x, z) / 0.05f);
			b.uv2s.push_back(Vector2(0.05f, 0.0f));
			const float ao = Math::lerp(1.0f, 0.75f, u * u);
			b.colors.push_back(Color(ao, ao, ao));
		}
	}
	for (int r = 0; r < rings; r++) {
		for (int k = 0; k < sectors; k++) {
			const int a = first + r * sectors + k;
			const int c = first + r * sectors + (k + 1) % sectors;
			// The centre ring is degenerate (all at the middle): its triangles collapse harmlessly.
			// Counter-clockwise seen from above, as every builder winds a surface's upper side
			// (the mesh pass flips them for Godot), so the dome's outer face is its front face.
			b.indices.append_array(PackedInt32Array({ a, c, a + sectors, c, c + sectors, a + sectors }));
		}
	}
	plant_height = MAX(plant_height, height * 1.3f);
	Leaf l;
	l.shape = LEAF_LINEAR;
	l.width = 0.002f;
	l.fold = 0.3f;
	l.segments = 2;
	// Sphagnum: capitula over the whole mound, so its outline is knobbly against the light.
	const int shoots = hummock ? int(_rand(160.0f, 240.0f)) : (pincushion ? int(_rand(15.0f, 30.0f)) : int(_rand(40.0f, 60.0f)));
	for (int s = 0; s < shoots; s++) {
		const bool edge = s < shoots * (hummock ? 2 : 3) / (hummock ? 5 : 4);
		const float a = _rand(0.0f, Math::TAU);
		const float u = edge ? _rand(0.85f, 1.0f) : _rand(0.0f, 0.7f);
		const float rr = rim(a) * u;
		const float y = height * Math::pow(MAX(0.0f, 1.0f - u * u), 0.9f) - 0.004f;
		const Vector3 at(Math::cos(a) * rr, y, Math::sin(a) * rr);
		const Vector3 normal = Vector3(Math::cos(a) * u, 1.2f, Math::sin(a) * u).normalized();
		const float k = _rand(0.85f, 1.2f);
		l.length = _rand(0.004f, 0.007f);
		l.bend = 0.5f;
		const float sp = _rand(0.0f, Math::TAU);
		const Basis nb = organ_frame(normal, Vector3(1, 0, 0));
		for (int j = 0; j < 3; j++) {
			const float bb = sp + j * Math::TAU / 3.0f;
			const Vector3 d = (nb.get_column(2) * 1.4f + (nb.get_column(0) * Math::cos(bb) + nb.get_column(1) * Math::sin(bb))).normalized();
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, normal), at), l, 0.1f, 1.0f, Color(1.5f * k, 1.45f * k, 1.1f * k));
		}
	}
}

// Reindeer lichen (Cladonia rangiferina, C. stellaris; docs/ideas/vegetation.md, "Boreal taiga floor"): cushions 5 to
// 10 cm high of densely, repeatedly forked hollow branches (podetia), packed so their tips make a lumpy, cauliflower-like
// surface, pale ashy grey-green; the tips of C. rangiferina all bend one way (Ahti 1961; Kershaw 1977). As the moss
// cushions, the packed tips are a dome carrying the shoot-tip texture, with real forked branches where the outline
// shows them: round the rim and a few standing proud of the top.
void PlantGenerator::_build_reindeer_lichen() {
	const float radius = _rand(0.06f, 0.16f);
	const float height = radius * _rand(0.45f, 0.7f);
	Builder &b = builders[SURFACE_CENTRE];
	const int rings = 8;
	const int sectors = 28;
	const int first = b.verts.size();
	float ph[6];
	for (float &p : ph) {
		p = _rand(0.0f, Math::TAU);
	}
	auto rim = [&](float p_a) {
		return radius * (1.0f + 0.14f * Math::sin(3.0f * p_a + ph[0]) + 0.08f * Math::sin(5.0f * p_a + ph[1]));
	};
	// Cauliflower lumps: florets a few centimetres across over the dome, smaller ones on them.
	auto lump = [&](float p_x, float p_z) {
		return 1.0f + 0.16f * Math::sin(p_x * 95.0f + ph[2]) * Math::sin(p_z * 88.0f + ph[3]) + 0.08f * Math::sin(p_x * 210.0f + ph[4]) * Math::sin(p_z * 190.0f + ph[5]);
	};
	for (int r = 0; r <= rings; r++) {
		const float u = float(r) / rings;
		for (int k = 0; k < sectors; k++) {
			const float a = k * Math::TAU / sectors;
			const float rr = rim(a) * u;
			const float x = Math::cos(a) * rr;
			const float z = Math::sin(a) * rr;
			const float y = height * Math::pow(MAX(0.0f, 1.0f - u * u), 0.6f) * lump(x, z) - 0.004f;
			b.verts.push_back(Vector3(x, y, z));
			b.uvs.push_back(Vector2(x, z) / 0.05f);
			b.uv2s.push_back(Vector2(0.05f, 0.0f));
			const float ao = Math::lerp(1.0f, 0.72f, u * u);
			b.colors.push_back(Color(ao, ao, ao));
		}
	}
	for (int r = 0; r < rings; r++) {
		for (int k = 0; k < sectors; k++) {
			const int a = first + r * sectors + k;
			const int c = first + r * sectors + (k + 1) % sectors;
			b.indices.append_array(PackedInt32Array({ a, c, a + sectors, c, c + sectors, a + sectors }));
		}
	}
	plant_height = MAX(plant_height, height * 1.3f);
	// Forked podetia: each forks two or three times, the tips nodding one way (rangiferina).
	const float nod = _rand(0.0f, Math::TAU);
	const Vector3 nod_dir(Math::cos(nod), 0.0f, Math::sin(nod));
	auto fork = [&](auto &&self, const Transform3D &p_base, float p_len, float p_r, int p_depth) -> void {
		const Transform3D top = _add_stem(p_base, p_len, p_r, p_r * 0.75f, _rand(0.1f, 0.3f), 2, 0.0f);
		if (p_depth <= 0) {
			return;
		}
		const int kids = _rand(0.0f, 1.0f) < 0.3f ? 3 : 2;
		const float spin = _rand(0.0f, Math::TAU);
		for (int k = 0; k < kids; k++) {
			const float a = spin + k * Math::TAU / kids;
			const Vector3 side = top.basis.get_column(0) * Math::cos(a) + top.basis.get_column(1) * Math::sin(a);
			Vector3 d = (top.basis.get_column(2) * 1.3f + side * 0.75f).normalized();
			if (p_depth == 1) {
				d = (d + nod_dir * 0.6f).normalized(); // The tips bend over, all one way.
			}
			self(self, Transform3D(organ_frame(d, Vector3(0, 1, 0)), top.origin), p_len * _rand(0.65f, 0.8f), p_r * 0.75f, p_depth - 1);
		}
	};
	const int podetia = int(_rand(40.0f, 60.0f) * radius / 0.11f);
	for (int p = 0; p < podetia; p++) {
		const bool edge = p < podetia * 2 / 3;
		const float a = _rand(0.0f, Math::TAU);
		const float u = edge ? _rand(0.8f, 1.0f) : _rand(0.0f, 0.6f);
		const float rr = rim(a) * u;
		const float x = Math::cos(a) * rr;
		const float z = Math::sin(a) * rr;
		const float y = height * Math::pow(MAX(0.0f, 1.0f - u * u), 0.6f) * lump(x, z) - (edge ? 0.012f : 0.006f);
		const Vector3 up = Vector3(Math::cos(a) * u * 0.9f, 1.0f, Math::sin(a) * u * 0.9f).normalized();
		const Transform3D base(organ_frame(up, Vector3(1, 0, 0)), Vector3(x, MAX(y, 0.0f), z));
		const float draw_1 = _rand(2.0f, 3.99f);
		const float draw_2 = _rand(0.006f, 0.011f);
		fork(fork, base, draw_2, 0.0011f, int(draw_1));
	}
}

// Bilberry (Vaccinium myrtillus): a dwarf shrub of green, angled, much-branched stems with small
// alternate, finely toothed oval leaves, and a few blue-black berries under them.
void PlantGenerator::_build_bilberry() {
	const int stems = int(_rand(3.0f, 7.0f));
	Leaf l;
	l.shape = LEAF_OVATE;
	l.petiole = 0.06f;
	l.lobes = 6;
	l.lobe_depth = 0.06f;
	l.fold = 0.25f;
	l.bend = 0.3f;
	l.segments = 5;
	auto branch = [&](const Transform3D &p_base, float p_len, float p_r, int p_depth, float p_wind) -> void {
		const float bend = _rand(-0.4f, 0.4f);
		const LocalVector<Transform3D> fr = _stem_frames(p_base, p_len, bend, 4);
		(void)_add_stem(p_base, p_len, p_r, p_r * 0.6f, bend, 4, p_wind);
		const int leaves = int(p_len / 0.007f);
		float a = _rand(0.0f, Math::TAU);
		for (int k = 0; k < leaves; k++) {
			const float s = 0.15f + 0.85f * float(k) / MAX(leaves - 1, 1);
			const Transform3D at = _frame_at(fr, s);
			a += GOLDEN_ANGLE;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			l.length = _rand(0.016f, 0.03f);
			l.width = l.length * 0.6f;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial + at.basis.get_column(2) * 0.5f + Vector3(0, 0.3f, 0)).normalized(), Vector3(0, 1, 0)), at.origin), l, Math::lerp(p_wind, 1.0f, s));
			if (p_depth == 0 && rng.randf() < 0.08f) {
				_add_head(SURFACE_PETAL, Transform3D(organ_frame(Vector3(0, -1, 0), Vector3(1, 0, 0)), at.origin + radial * 0.004f - Vector3(0, 0.006f, 0)), 0.0035f, 0.006f);
			}
		}
	};
	for (int s = 0; s < stems; s++) {
		const float draw_1 = _rand(1.1f, 1.45f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.06f, 0.06f);
		const float draw_4 = _rand(-0.06f, 0.06f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.12f, 0.28f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, 0.0f, 4);
		branch(base, len, 0.0018f, 1, 0.0f);
		const int subs = int(_rand(2.0f, 5.0f));
		for (int k = 0; k < subs; k++) {
			Transform3D at = _frame_at(fr, _rand(0.35f, 0.9f));
			const float a = _rand(0.0f, Math::TAU);
			at.basis = organ_frame(at.basis.get_column(2) + Vector3(Math::cos(a), 0.3f, Math::sin(a)) * 0.9f, Vector3(0, 1, 0));
			branch(at, _rand(0.05f, 0.12f), 0.0011f, 0, 0.5f);
		}
	}
}

// Bracken (Pteridium aquilinum), the fern of woodland edges and clearings: few fronds from a
// creeping rhizome, each a tall bare stipe whose blade turns nearly flat, triangular and
// two to three times pinnate: pinnae longest at the base, pinnules lobed (Page 1976).
void PlantGenerator::_build_bracken() {
	const int fronds = int(_rand(2.0f, 5.0f));
	// Through the year (Watt 1976): croziers push up in May once the
	// soil has warmed, unroll over five or six weeks, stand green all summer, turn yellow then
	// russet with the autumn and the first frosts, and stand dead into winter, lodging under wind
	// and snow; in spring last year's fronds lie flat among the new croziers.
	const FrondSeason fs = _frond_season(300.0f, 400.0f, 220.0f, 250.0f);
	auto frond = [&](float p_unfurl, float p_dead, float p_lodge) {
		const Wither wither(this, p_dead);
		// Lodged fronds (dead, storm, snow) bow over: the stipe arches down from a lower start and
		// the blade drapes from it onto the ground and lies there (ground_follow), never standing
		// on a bare straight stalk.
		const float draw_1 = _rand(1.35f, 1.52f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, Math::lerp(draw_1, 0.4f, p_lodge));
		const float draw_3 = _rand(-0.25f, 0.25f);
		const float draw_4 = _rand(-0.25f, 0.25f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		// The stipe lengthens first, then the blade unrolls from its crook.
		const float stipe = _rand(0.35f, 0.75f) * MIN(1.0f, 0.25f + 1.4f * p_unfurl);
		const float stipe_bend = _rand(0.05f, 0.2f) + 1.7f * p_lodge;
		bool grounded = false;
		LocalVector<Transform3D> sf = _stem_frames(base, stipe, stipe_bend, 6);
		ground_follow(sf, 0.015f, grounded);
		_add_stem_along(sf, 0.0045f, 0.0035f, 0.0f);
		// The blade: a knee at the top of the stipe, then a nearly flat blade drooping a little;
		// lodged, it hangs from the bowed stipe to the ground.
		Transform3D top = sf[sf.size() - 1];
		const float knee = _rand(0.85f, 1.1f) * smoothstep_f(0.3f, 0.8f, p_unfurl) * (1.0f - p_lodge) + 0.6f * p_lodge;
		top.basis = Basis(top.basis.get_column(0), grounded ? 0.0f : knee) * top.basis;
		top.basis.orthonormalize();
		const float blade = _rand(0.45f, 0.85f) * Math::lerp(0.2f, 1.0f, p_unfurl);
		const float turn = Math::lerp(6.5f, _rand(0.25f, 0.5f), smoothstep_f(0.0f, 0.75f, p_unfurl)) * (1.0f - 0.9f * p_lodge);
		const float pinna_grow = p_unfurl * Math::sqrt(p_unfurl);
		LocalVector<Transform3D> rf = _stem_frames(top, blade, turn, 10);
		ground_follow(rf, 0.015f, grounded);
		_add_stem_along(rf, 0.0035f, 0.001f, 0.3f);
		const int pairs = int(_rand(8.0f, 12.0f));
		for (int k = 0; k < pairs; k++) {
			const float s = Math::lerp(0.08f, 0.95f, float(k) / (pairs - 1));
			const Transform3D at = _frame_at(rf, s);
			// Triangular blade: pinnae shorten from the base to the tip.
			const float plen = (blade * 0.5f * Math::pow(1.0f - s, 0.85f) + 0.02f) * pinna_grow;
			if (plen < 0.008f) {
				continue; // Pinnae still rolled into the crozier.
			}
			for (int side = -1; side <= 1; side += 2) {
				const Vector3 out = (at.basis.get_column(0) * float(side) + at.basis.get_column(2) * 0.3f).normalized();
				// The blade is held flat: every lamina faces the sky.
				Transform3D pb(organ_frame(out, Vector3(0, 1, 0)), at.origin);
				if (plen < 0.07f) {
					// Upper pinnae: simple lobed leaves.
					Leaf l;
					l.shape = LEAF_LANCEOLATE;
					l.length = plen;
					l.width = plen * 0.28f;
					l.lobes = 6;
					l.lobe_depth = 0.4f;
					l.fold = 0.1f;
					l.bend = 0.3f;
					l.segments = 6;
					_add_leaf(SURFACE_LEAF, pb, l, Math::lerp(0.4f, 1.0f, s));
					continue;
				}
				// A pinna lying on the ground stays on it (no droop into the soil).
				const float pbend = at.origin.y < 0.08f ? 0.0f : 0.25f;
				const LocalVector<Transform3D> pf = _stem_frames(pb, plen, pbend, 4);
				(void)_add_stem(pb, plen, 0.0012f, 0.0005f, pbend, 4, Math::lerp(0.4f, 1.0f, s));
				// Pinnules crowded along the pinna, overlapping at their bases, so the blade reads as
				// one lamina and not as a comb of separate teeth (bracken pinnules are confluent).
				const int pinnules = int(Math::lerp(11.0f, 20.0f, plen / (blade * 0.52f)));
				for (int q = 0; q < pinnules; q++) {
					const float u = Math::lerp(0.12f, 0.95f, float(q) / MAX(pinnules - 1, 1));
					const Transform3D pa = _frame_at(pf, u);
					const float side2 = (q % 2 == 0) ? 1.0f : -1.0f;
					Leaf l;
					l.shape = LEAF_LANCEOLATE;
					l.length = plen * 0.36f * (1.0f - 0.55f * u);
					l.width = l.length * 0.46f;
					l.lobes = 5;
					l.lobe_depth = 0.38f;
					l.fold = 0.12f;
					l.bend = 0.25f;
					l.segments = 5;
					const Vector3 fwd = (pa.basis.get_column(0) * side2 + pa.basis.get_column(2) * 0.45f).normalized();
					_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(fwd, Vector3(0, 1, 0)), pa.origin), l, Math::lerp(0.5f, 1.0f, s));
				}
			}
		}
	};
	for (int i = 0; i < fronds; i++) {
		if (fs.old_share > 0.0f && float(i) < fronds * fs.old_share + 0.5f) {
			frond(1.0f, 1.0f, fs.old_lodge);
		}
		if (fs.unfurl > 0.0f) {
			frond(fs.unfurl, fs.dead, fs.lodge);
		}
	}
}

// Bramble (Rubus fruticosus agg.): arching canes that root where their tips touch the ground,
// alternate leaves of three or five toothed leaflets on a stalk, and clusters of berries near the
// tips, red ripening to black.
void PlantGenerator::_build_bramble() {
	// Deer browsing (_browse; Kirby 2001, Gill and Fuller 2007: bramble is the winter staple of woodland deer): fewer,
	// shorter canes in a low hummock, leaves eaten whole or in part, cane tips bitten blunt, little flower or fruit.
	const float browse = _browse();
	const int canes = int(_rand(5.0f, 9.0f) * (1.0f - 0.4f * browse));
	auto compound = [&](const Transform3D &p_at, const Vector3 &p_radial, float p_s, float p_size) -> void {
		// Leaf stalk, held out and up; leaflets fan from its tip, facing the light.
		const Vector3 out = (p_radial + Vector3(0, 0.7f, 0) + p_at.basis.get_column(2) * 0.3f).normalized();
		Transform3D pb(organ_frame(out, Vector3(0, 1, 0)), p_at.origin);
		if (browse > 0.0f && rng.randf() < 0.25f * browse) {
			// Eaten whole: a stalk stub, torn.
			(void)_add_stem(pb, _rand(0.01f, 0.03f), 0.0015f, 0.0013f, 0.1f, 1, p_s * 0.6f);
			return;
		}
		const Transform3D tip = _add_stem(pb, _rand(0.035f, 0.07f), 0.0015f, 0.0012f, 0.3f, 2, p_s * 0.6f);
		const int leaflets = rng.randf() < 0.4f ? 5 : 3;
		for (int q = 0; q < leaflets; q++) {
			float cut = 0.0f;
			if (browse > 0.0f) {
				const float r = rng.randf();
				if (r < 0.18f * browse) {
					continue; // A leaflet bitten off.
				}
				cut = r < 0.75f * browse ? _rand(0.25f, 0.65f) : 0.0f;
			}
			const float spread = (float(q) - (leaflets - 1) * 0.5f) * (leaflets == 5 ? 0.75f : 1.0f);
			const Vector3 f = (Basis(Vector3(0, 1, 0), spread).xform(tip.basis.get_column(2) * Vector3(1, 0, 1)) + Vector3(0, 0.15f, 0)).normalized();
			Leaf l;
			l.shape = LEAF_OVATE;
			l.length = _rand(0.06f, 0.1f) * p_size * (q == (leaflets - 1) / 2 ? 1.15f : 0.95f);
			l.width = l.length * 0.62f;
			l.petiole = 0.08f;
			l.lobes = 10;
			l.lobe_depth = 0.07f;
			l.fold = 0.25f;
			l.bend = _rand(0.4f, 0.8f);
			l.segments = 7;
			l.cut = cut;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(f, Vector3(0, 1, 0)), tip.origin), l, Math::lerp(0.3f, 1.0f, p_s), Math::lerp(0.75f, 1.0f, p_s));
		}
	};
	for (int c = 0; c < canes; c++) {
		// (Drawn in this order to keep the unbrowsed canes as they were.)
		const float cane_el = _rand(1.25f, 1.48f);
		const float cane_az = _rand(0.0f, Math::TAU);
		// Browsed canes spread low from the stool instead of arching up.
		Transform3D base = stem_base(cane_az, browse > 0.0f ? Math::lerp(cane_el, cane_el * 0.55f, browse) : cane_el);
		const float draw_1 = _rand(-0.1f, 0.1f);
		const float draw_2 = _rand(-0.1f, 0.1f);
		base.origin = Vector3(draw_2, 0.0f, draw_1);
		float len = _rand(0.9f, 1.9f);
		float arch = _rand(1.7f, 2.3f);
		// The cane ends where its tip comes back down to the ground (where it would root).
		{
			const LocalVector<Transform3D> probe = _stem_frames(base, len, arch, 28);
			for (uint32_t k = 8; k < probe.size(); k++) {
				if (probe[k].origin.y < 0.02f) {
					// Same curvature, shorter cane.
					len *= float(k) / 28.0f;
					arch *= float(k) / 28.0f;
					break;
				}
			}
		}
		bool bitten = false;
		if (browse > 0.0f) {
			// Kept low: the cane is bitten back each winter to the hummock (about 0.3-0.6 m).
			const float keep = Math::lerp(1.0f, _rand(0.35f, 0.6f), browse);
			len *= keep;
			arch *= keep;
			bitten = rng.randf() < browse;
		}
		const LocalVector<Transform3D> fr = _stem_frames(base, len, arch, 14);
		const Transform3D cane_tip = _add_stem(base, len, 0.0045f, 0.002f, arch, 14, 0.0f);
		if (bitten) {
			// The bite leaves a blunt end; two side buds behind it push short shoots with small leaves.
			const int shoots = int(_rand(2.0f, 5.0f));
			for (int q = 0; q < shoots; q++) {
				const Transform3D at = _frame_at(fr, _rand(0.55f, 0.95f));
				const float b = _rand(0.0f, Math::TAU);
				const Vector3 d = (at.basis.get_column(0) * Math::cos(b) + at.basis.get_column(1) * Math::sin(b) + Vector3(0, 0.8f, 0)).normalized();
				Transform3D sb(organ_frame(d, Vector3(0, 1, 0)), at.origin);
				const float slen = _rand(0.05f, 0.14f);
				const LocalVector<Transform3D> sf = _stem_frames(sb, slen, 0.3f, 3);
				(void)_add_stem(sb, slen, 0.0022f, 0.0012f, 0.3f, 3, 0.8f);
				const Transform3D st = _frame_at(sf, 1.0f);
				compound(st, st.basis.get_column(0), 0.95f, 0.55f);
			}
		}
		(void)cane_tip;
		const int nodes = int(len / 0.075f);
		float a = _rand(0.0f, Math::TAU);
		for (int k = 0; k < nodes; k++) {
			const float s = (k + 0.7f) / nodes;
			const Transform3D at = _frame_at(fr, s);
			if (at.origin.y < 0.03f) {
				continue;
			}
			a += GOLDEN_ANGLE * 0.8f;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			compound(at, radial, s, Math::lerp(1.0f, 0.65f, s));
			// Flowering laterals from the arch: short shoots with their own leaves.
			if (s > 0.25f && s < 0.85f && rng.randf() < 0.4f * (1.0f - browse)) {
				Transform3D lb(organ_frame((radial + Vector3(0, 0.9f, 0)).normalized(), Vector3(0, 1, 0)), at.origin);
				const float llen = _rand(0.12f, 0.3f);
				const LocalVector<Transform3D> lf = _stem_frames(lb, llen, 0.4f, 4);
				(void)_add_stem(lb, llen, 0.002f, 0.001f, 0.4f, 4, s);
				const int ln = int(_rand(2.0f, 5.0f));
				for (int q = 0; q < ln; q++) {
					const float u = (q + 0.8f) / ln;
					const Transform3D la = _frame_at(lf, u);
					const float b = a + q * GOLDEN_ANGLE;
					compound(la, la.basis.get_column(0) * Math::cos(b) + la.basis.get_column(1) * Math::sin(b), Math::lerp(s, 1.0f, u), 0.7f);
				}
			}
			// Berry clusters on the upper side of the arch.
			if (s > 0.35f && s < 0.75f && rng.randf() < 0.35f * (1.0f - browse)) {
				const int berries = int(_rand(3.0f, 8.0f));
				for (int q = 0; q < berries; q++) {
					const float draw_3 = _rand(-0.02f, 0.02f);
					const float draw_4 = _rand(-0.03f, 0.0f);
					const float draw_5 = _rand(-0.02f, 0.02f);
					const Vector3 o = at.origin + radial * 0.02f + Vector3(draw_5, draw_4, draw_3);
					// A drupelet cluster: a small dome (berry colour on the petal surface).
					const float draw_6 = _rand(0.009f, 0.013f);
					const float draw_7 = _rand(0.006f, 0.009f);
					_add_head(SURFACE_PETAL, Transform3D(organ_frame(Vector3(0, -1, 0), Vector3(1, 0, 0)), o), draw_7, draw_6);
				}
			}
		}
	}
}

// Jute-leaved raspberry (Rubus corchorifolius, shan mei), the commonest bramble of sunny thickets, slopes and the lit
// edges of moso bamboo groves in east China (importance value 16 % among moso understory shrubs at Anji: Fu et al.
// 2026, Plants 15:258, Table 1). Flora of China 9:234: "Shrubs erect, 1-3 m tall", branchlets prickly; leaves simple,
// petiole 1-2 cm, blade ovate to ovate-lanceolate 5-12 x 2.5-5 cm, base somewhat cordate, apex acuminate, margin
// irregularly sharply to doubly serrate, undivided or 3-lobed, usually 3-divided on sterile branches; flowers single
// or few, 1.5-2(-3) cm, white (February to April); fruit red, subglobose, 1-1.2 cm (April to June). Stems a clump,
// leaf spacing and stem thickness are not in the flora: taken from the raspberry builder's canes (Rubus idaeus).
void PlantGenerator::_build_jute_raspberry() {
	const float browse = _browse();
	const int stems = int(_rand(5.0f, 10.0f));
	// Fruit only from April to June (days 91 to 181); without a season, a third of the plants carry it.
	const bool fruiting = bloom_day > 0 ? (bloom_day >= 91 && bloom_day <= 181) : rng.randf() < 0.33f;
	auto leaf = [&](const Transform3D &p_at, const Vector3 &p_radial, float p_s, bool p_sterile) {
		if (browse > 0.0f && rng.randf() < 0.3f * browse) {
			return;
		}
		Leaf l;
		l.shape = p_sterile ? LEAF_PALMATE : LEAF_OVATE;
		l.length = _rand(0.05f, 0.12f);
		l.width = l.length * _rand(0.42f, 0.5f) * (p_sterile ? 1.5f : 1.0f); // 2.5-5 cm on 5-12 cm; lobed ones wider.
		l.petiole = 0.015f / l.length * _rand(0.7f, 1.3f) * 0.6f; // 1-2 cm stalk (as a share of the blade).
		l.lobes = p_sterile ? 1 : 12; // Three lobes, or a sharply serrate edge.
		l.lobe_depth = p_sterile ? 0.35f : 0.08f;
		l.fold = 0.25f;
		l.bend = _rand(0.3f, 0.7f);
		l.segments = 7;
		const Vector3 out = (p_radial + Vector3(0, 0.25f, 0)).normalized();
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(out, Vector3(0, 1, 0)), p_at.origin), l, Math::lerp(0.4f, 1.0f, p_s), Math::lerp(0.8f, 1.0f, p_s));
	};
	for (int c = 0; c < stems; c++) {
		const float ca = _rand(0.0f, Math::TAU);
		const float cr = _rand(0.0f, 0.4f);
		Transform3D base = stem_base(ca, Math::PI * 0.5f - _rand(0.05f, 0.25f));
		base.origin = Vector3(Math::cos(ca) * cr, 0.0f, Math::sin(ca) * cr);
		float len = _rand(1.0f, 3.0f); // Erect, 1-3 m.
		const bool sterile = rng.randf() < 0.4f;
		if (browse > 0.0f && rng.randf() < 0.3f + 0.7f * browse) {
			len *= Math::lerp(1.0f, _rand(0.35f, 0.6f), browse);
		}
		const float nod = _rand(0.15f, 0.4f);
		const int segs = 14;
		const LocalVector<Transform3D> fr = _stem_frames(base, len, nod, segs);
		(void)_add_stem(base, len, 0.006f + 0.002f * len, 0.0022f, nod, segs, 0.0f);
		// Leafy from low down (a sunny edge, not a shaded floor), alternate along the stem every 3 to 5 cm, and leafy
		// laterals 20 to 60 cm over the upper three quarters, longest low down, where the shrub branches.
		float a = _rand(0.0f, Math::TAU);
		float s = _rand(0.06f, 0.12f);
		while (s < 1.0f) {
			const Transform3D at = _frame_at(fr, s);
			a += GOLDEN_ANGLE;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			leaf(at, radial, s, sterile);
			if (s > 0.25f && rng.randf() < 0.45f) {
				Transform3D lb(organ_frame((radial + Vector3(0, 0.6f, 0)).normalized(), Vector3(0, 1, 0)), at.origin);
				const float llen = _rand(0.2f, 0.6f) * (1.15f - 0.5f * s);
				const LocalVector<Transform3D> lf = _stem_frames(lb, llen, 0.4f, 5);
				(void)_add_stem(lb, llen, 0.0025f, 0.0012f, 0.4f, 5, s);
				float u = 0.15f;
				float b = a;
				while (u <= 1.0f) {
					const Transform3D la = _frame_at(lf, u);
					b += GOLDEN_ANGLE;
					leaf(la, la.basis.get_column(0) * Math::cos(b) + la.basis.get_column(1) * Math::sin(b), Math::lerp(s, 1.0f, u), false);
					u += _rand(0.035f, 0.05f) / llen;
				}
				if (fruiting && !sterile && rng.randf() < 0.5f * (1.0f - browse)) {
					const Transform3D end = _frame_at(lf, 1.0f);
					const float draw_1 = _rand(-0.015f, 0.015f);
					const float draw_2 = _rand(-0.03f, -0.01f);
					const float draw_3 = _rand(-0.015f, 0.015f);
					const Vector3 o = end.origin + Vector3(draw_3, draw_2, draw_1);
					const float draw_4 = _rand(0.005f, 0.006f);
					const float draw_5 = _rand(0.005f, 0.006f);
					_add_head(SURFACE_PETAL, Transform3D(organ_frame(Vector3(0, -1, 0), Vector3(1, 0, 0)), o), draw_5, draw_4); // 1-1.2 cm.
				}
			}
			s += _rand(0.03f, 0.05f) / len;
		}
	}
}

// Raspberry (Rubus idaeus), the clearing bramble (Grime et al. 2007; Ellenberg light 7): canes suckering up from
// spreading roots in a loose clump, upright to 1-1.8 m and nodding at the tip, with pinnate leaves of three to five
// toothed leaflets, and on the second-year canes short flowering laterals with red fruit.
void PlantGenerator::_build_raspberry() {
	// Deer browsing (_browse): canes bitten at the leader and bushy from the buds below it, leaves eaten, little fruit.
	const float browse = _browse();
	const int canes = int(_rand(6.0f, 12.0f));
	auto compound = [&](const Transform3D &p_at, const Vector3 &p_radial, float p_s, float p_size) -> void {
		const Vector3 out = (p_radial + Vector3(0, 0.45f, 0)).normalized();
		Transform3D pb(organ_frame(out, Vector3(0, 1, 0)), p_at.origin);
		const float rachis = _rand(0.06f, 0.1f) * p_size;
		const LocalVector<Transform3D> rf = _stem_frames(pb, rachis, 0.5f, 3);
		const Transform3D tip = _add_stem(pb, rachis, 0.0016f, 0.0011f, 0.5f, 3, p_s * 0.6f);
		const int pairs = rng.randf() < 0.45f ? 2 : 1; // Three or five leaflets.
		auto leaflet = [&](const Transform3D &p_from, const Vector3 &p_dir, float p_len) {
			float cut = 0.0f;
			if (browse > 0.0f) {
				const float r = rng.randf();
				if (r < 0.3f * browse) {
					return; // Bitten off.
				}
				cut = r < 0.7f * browse ? _rand(0.25f, 0.6f) : 0.0f;
			}
			Leaf l;
			l.cut = cut;
			l.shape = LEAF_OVATE;
			l.length = p_len;
			l.width = l.length * 0.55f;
			l.petiole = 0.05f;
			l.lobes = 12;
			l.lobe_depth = 0.08f; // Doubly serrate.
			l.fold = 0.3f;
			l.bend = _rand(0.3f, 0.6f);
			l.segments = 7;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((p_dir + Vector3(0, 0.1f, 0)).normalized(), Vector3(0, 1, 0)), p_from.origin), l, Math::lerp(0.3f, 1.0f, p_s), Math::lerp(0.75f, 1.0f, p_s));
		};
		// The terminal leaflet, the biggest, on its own stalk; lateral pairs sessile along the rachis.
		leaflet(tip, tip.basis.get_column(2), _rand(0.1f, 0.14f) * p_size);
		for (int q = 0; q < pairs; q++) {
			const Transform3D at = _frame_at(rf, q == 0 ? 0.55f : 0.25f);
			const Vector3 side = at.basis.get_column(0);
			const Vector3 fw = at.basis.get_column(2);
			const float len = _rand(0.08f, 0.11f) * p_size * (q == 0 ? 1.0f : 0.85f);
			leaflet(at, (side + fw * 0.5f).normalized(), len);
			leaflet(at, (-side + fw * 0.5f).normalized(), len);
		}
	};
	for (int c = 0; c < canes; c++) {
		// Suckers: canes come up apart over the clump, upright with a slight outward lean.
		const float ca = _rand(0.0f, Math::TAU);
		const float cr = _rand(0.0f, 0.35f);
		Transform3D base = stem_base(ca, Math::PI * 0.5f - _rand(0.06f, 0.2f)); // Elevation: nearly upright.
		base.origin = Vector3(Math::cos(ca) * cr, 0.0f, Math::sin(ca) * cr);
		const bool second_year = rng.randf() < 0.5f; // Floricanes fruit, then die.
		float len = _rand(0.8f, 1.7f) * (second_year ? 1.0f : 0.85f);
		float nod = _rand(0.25f, 0.5f); // The tip nods over.
		const bool bitten = browse > 0.0f && rng.randf() < 0.3f + 0.7f * browse;
		if (bitten) {
			len *= Math::lerp(1.0f, _rand(0.3f, 0.55f), browse);
			nod *= 0.3f; // No soft tip left to nod.
		}
		const LocalVector<Transform3D> fr = _stem_frames(base, len, nod, 12);
		(void)_add_stem(base, len, 0.0055f, 0.0025f, nod, 12, 0.0f);
		if (bitten) {
			// Two or three buds below the bite push side shoots: a bushy, flat-topped cane.
			const int shoots = int(_rand(2.0f, 4.0f));
			for (int q = 0; q < shoots; q++) {
				const Transform3D at = _frame_at(fr, _rand(0.7f, 0.95f));
				const float b = _rand(0.0f, Math::TAU);
				const Vector3 d = (at.basis.get_column(0) * Math::cos(b) + at.basis.get_column(1) * Math::sin(b) + Vector3(0, 0.9f, 0)).normalized();
				Transform3D sb(organ_frame(d, Vector3(0, 1, 0)), at.origin);
				const float slen = _rand(0.08f, 0.22f) * (1.0f - 0.4f * browse);
				const LocalVector<Transform3D> sf = _stem_frames(sb, slen, 0.4f, 4);
				(void)_add_stem(sb, slen, 0.0025f, 0.0013f, 0.4f, 4, 0.8f);
				for (int w = 0; w < 2; w++) {
					const Transform3D sa = _frame_at(sf, w == 0 ? 0.55f : 1.0f);
					const float c = b + w * GOLDEN_ANGLE;
					compound(sa, sa.basis.get_column(0) * Math::cos(c) + sa.basis.get_column(1) * Math::sin(c), 0.9f, 0.7f);
				}
			}
		}
		const int nodes = int(len / 0.07f);
		float a = _rand(0.0f, Math::TAU);
		for (int k = 0; k < nodes; k++) {
			const float s = (k + 0.7f) / nodes;
			if (s < 0.18f) {
				continue; // Bare at the foot, shaded by its neighbours.
			}
			const Transform3D at = _frame_at(fr, s);
			a += GOLDEN_ANGLE;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			compound(at, radial, s, Math::lerp(1.15f, 0.7f, s));
			if (second_year && s > 0.35f && rng.randf() < 0.45f * (1.0f - browse)) {
				// A flowering lateral: a short shoot with a few smaller leaves and fruit hanging under it.
				Transform3D lb(organ_frame((radial + Vector3(0, 0.6f, 0)).normalized(), Vector3(0, 1, 0)), at.origin);
				const float llen = _rand(0.1f, 0.22f);
				const LocalVector<Transform3D> lf = _stem_frames(lb, llen, 0.6f, 4);
				(void)_add_stem(lb, llen, 0.0018f, 0.001f, 0.6f, 4, s);
				const int ln = int(_rand(2.0f, 4.0f));
				for (int q = 0; q < ln; q++) {
					const float u = (q + 0.8f) / ln;
					const Transform3D la = _frame_at(lf, u);
					const float b = a + q * GOLDEN_ANGLE;
					compound(la, la.basis.get_column(0) * Math::cos(b) + la.basis.get_column(1) * Math::sin(b), Math::lerp(s, 1.0f, u), 0.6f);
				}
				const Transform3D end = _frame_at(lf, 1.0f);
				const int fruit = int(_rand(1.0f, 3.0f));
				for (int q = 0; q < fruit; q++) {
					const float draw_1 = _rand(-0.02f, 0.02f);
					const float draw_2 = _rand(-0.04f, -0.01f);
					const float draw_3 = _rand(-0.02f, 0.02f);
					const Vector3 o = end.origin + Vector3(draw_3, draw_2, draw_1);
					const float draw_4 = _rand(0.009f, 0.012f);
					const float draw_5 = _rand(0.007f, 0.009f);
					_add_head(SURFACE_PETAL, Transform3D(organ_frame(Vector3(0, -1, 0), Vector3(1, 0, 0)), o), draw_5, draw_4);
				}
			}
		}
	}
}

// Foxglove (Digitalis purpurea), a biennial of woodland edges and clearings: a rosette of soft,
// downy, toothed leaves, then a tall spike of tubular purple flowers hanging to one side, opening
// from the bottom up.
void PlantGenerator::_build_foxglove() {
	const int basal = int(_rand(8.0f, 14.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		const float u = float(i) / basal;
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = _rand(0.15f, 0.26f) * (1.0f - 0.35f * u);
		l.width = l.length * _rand(0.3f, 0.38f);
		l.petiole = 0.18f;
		l.lobes = 10;
		l.lobe_depth = 0.05f;
		l.fold = 0.25f;
		l.bend = _rand(0.8f, 1.3f);
		l.segments = 9;
		_add_leaf(SURFACE_LEAF, stem_base(spin + i * GOLDEN_ANGLE, Math::lerp(0.35f, 0.9f, u)), l, 0.0f, Math::lerp(0.75f, 1.0f, u));
	}
	// The spike opens from the bottom up over the plant's flowering (Grime et al. 2007); the lower
	// bells drop as the top ones open, leaving their seed capsules. In seed: capsules all the way up.
	float progress = -1.0f;
	float dead = 0.0f;
	const Bloom bloom = _bloom(false, &progress, &dead);
	if (bloom == BLOOM_NONE) {
		return; // A rosette: the first year, or before the spike rises.
	}
	const Wither wither(this, dead);
	if (bloom == BLOOM_SEED) {
		progress = 1.2f;
	}
	const float draw_1 = _rand(1.48f, 1.57f);
	const float draw_2 = _rand(0.0f, Math::TAU);
	Transform3D base = stem_base(draw_2, draw_1);
	const float len = _rand(0.6f, 1.2f);
	const float bend = _rand(-0.12f, 0.12f);
	const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 12);
	(void)_add_stem(base, len, 0.006f, 0.0025f, bend, 12, 0.0f);
	// Stem leaves, smaller up the stem.
	for (int k = 0; k < 7; k++) {
		const float s = 0.08f + 0.06f * k;
		const Transform3D at = _frame_at(fr, s);
		const float a = spin + k * GOLDEN_ANGLE;
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = Math::lerp(0.12f, 0.05f, float(k) / 6.0f);
		l.width = l.length * 0.32f;
		l.lobes = 8;
		l.lobe_depth = 0.05f;
		l.fold = 0.2f;
		l.bend = 0.7f;
		l.segments = 6;
		const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial + Vector3(0, 0.5f, 0)).normalized(), Vector3(0, 1, 0)), at.origin), l, s);
	}
	// The flower spike: secund (all to one side), bells hanging, buds at the top.
	const int flowers = int(_rand(14.0f, 28.0f));
	const float face = _rand(0.0f, Math::TAU);
	for (int k = 0; k < flowers; k++) {
		const float u = float(k) / (flowers - 1);
		const float s = Math::lerp(0.5f, 0.98f, u);
		const Transform3D at = _frame_at(fr, s);
		const float a = face + _rand(-0.6f, 0.6f);
		const Vector3 side(Math::cos(a), 0.0f, Math::sin(a));
		// Without a season, the mid-flowering spike: buds at the top, every lower bell open.
		const float open = progress < 0.0f ? 1.0f - smoothstep_f(0.6f, 1.0f, u) : 1.0f - smoothstep_f(progress + 0.15f, progress + 0.45f, u);
		if (progress >= 0.0f && u < progress) {
			// A capsule on its pedicel, pointing up and out, green going brown.
			Transform3D cb(organ_frame((side * 0.6f + Vector3(0, 0.8f, 0)).normalized(), Vector3(0, 1, 0)), at.origin + side * 0.006f);
			const Transform3D ct = _add_stem(cb, 0.006f, 0.0008f, 0.0008f, 0.0f, 1, s);
			_add_head(SURFACE_STEM, ct, 0.0035f, 0.009f, bloom == BLOOM_SEED ? Color(0.8f, 0.6f, 0.42f) : Color(1, 1, 1));
			continue;
		}
		const float tube = Math::lerp(0.012f, 0.045f, open);
		// Short pedicel, then the bell hangs out and down.
		Transform3D fb(organ_frame((side * 0.8f + Vector3(0, -0.6f, 0)).normalized(), Vector3(0, 1, 0)), at.origin + side * 0.008f);
		(void)_add_stem(fb, tube, 0.003f, Math::lerp(0.004f, 0.012f, open), -0.25f, 3, s, SURFACE_PETAL);
	}
}

// Leaf textures (docs/ideas/plant-generator.md, "Leaf textures"). Veins grow by Runions et al.,
// "Modeling and visualization of leaf venation patterns" (SIGGRAPH 2005): auxin sources scattered
// over the blade attract the nearest vein node, nodes step towards their sources, sources die
// when a vein reaches them; vein width then follows Murray's law (r^3 of a vein = sum of its
// branches). From the veins: the albedo (lighter veins, colour drift, yellowed margins, spots),
// a normal map (veins sunk into the blade, the blade puckered between them) and the back light
// (translucency) map, where veins block light as in Sousa's Crysis vegetation (GPU Gems 3, 16).

static float tex_hash(int p_x, int p_y, uint32_t p_seed) {
	uint32_t h = uint32_t(p_x) * 0x8DA6B343u ^ uint32_t(p_y) * 0xD8163841u ^ p_seed * 0xCB1AB31Fu;
	h ^= h >> 15;
	h *= 0x2C1B3C6Du;
	h ^= h >> 12;
	h *= 0x297A2D39u;
	h ^= h >> 15;
	return (h & 0xFFFFFF) / float(0xFFFFFF);
}

static float tex_noise(float p_x, float p_y, uint32_t p_seed) {
	const int ix = int(Math::floor(p_x));
	const int iy = int(Math::floor(p_y));
	float fx = p_x - ix;
	float fy = p_y - iy;
	fx = fx * fx * (3.0f - 2.0f * fx);
	fy = fy * fy * (3.0f - 2.0f * fy);
	const float a = tex_hash(ix, iy, p_seed);
	const float b = tex_hash(ix + 1, iy, p_seed);

	const float c = tex_hash(ix, iy + 1, p_seed);
	const float d = tex_hash(ix + 1, iy + 1, p_seed);
	return Math::lerp(Math::lerp(a, b, fx), Math::lerp(c, d, fx), fy);
}

static float tex_fbm(float p_x, float p_y, uint32_t p_seed) {
	return 0.5f * tex_noise(p_x, p_y, p_seed) + 0.3f * tex_noise(p_x * 2.3f, p_y * 2.3f, p_seed + 7) + 0.2f * tex_noise(p_x * 5.1f, p_y * 5.1f, p_seed + 13);
}

// Forest floor (docs/ideas/forest-floor.md).

// Needle litter under pines and spruces: a low, rusty mat with loose needles lying on it, a few
// cones, a twig.
void PlantGenerator::_build_needle_litter() {
	// The ground's own shader draws the needle carpet (VegetationField3D.get_floor_shader_code());
	// this adds its relief near the camera: loose needles lying across each other, and cones.
	const float radius = _rand(0.12f, 0.2f);
	// Loose needles on top, crossing every way.
	Leaf n;
	n.shape = LEAF_LINEAR;
	n.width = 0.0012f;
	n.fold = 0.0f;
	n.segments = 2;
	const int needles = int(_rand(70.0f, 120.0f));
	for (int i = 0; i < needles; i++) {
		n.length = _rand(0.012f, 0.045f); // Spruce short, pine long.
		n.bend = _rand(-0.3f, 0.3f);
		const float r = radius * 1.1f * Math::sqrt(rng.randf());
		const float a = _rand(0.0f, Math::TAU);
		const float lift = 0.0f;
		const Vector3 at(Math::cos(a) * r, lift + 0.001f + 0.003f * rng.randf(), Math::sin(a) * r);
		const float k = _rand(0.7f, 1.3f);
		const float draw_1 = _rand(-0.15f, 0.15f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(draw_2, draw_1), Vector3(0, 1, 0)), at), n, 0.0f, 0.9f, Color(k, k * 0.9f, k * 0.8f));
	}
	const int cones = int(_rand(0.0f, 3.0f));
	for (int i = 0; i < cones; i++) {
		const float len = _rand(0.04f, 0.12f);
		const float draw_3 = _rand(-radius, radius);
		const float draw_4 = _rand(-radius, radius);
		const float draw_5 = _rand(-0.1f, 0.1f);
		const float draw_6 = _rand(0.0f, Math::TAU);
		Transform3D cb(organ_frame(polar_dir(draw_6, draw_5), Vector3(0, 1, 0)), Vector3(draw_4 * 0.7f, len * 0.16f, draw_3 * 0.7f));
		const Transform3D mid = _add_stem(cb, len * 0.6f, len * 0.12f, len * 0.16f, 0.0f, 3, 0.0f, SURFACE_PETAL);
		(void)_add_stem(mid, len * 0.4f, len * 0.16f, len * 0.03f, 0.0f, 3, 0.0f, SURFACE_PETAL);
	}
	// The near-camera card (litter_deposit > 1): more needles fallen over these, and twig ends.
	if (litter_deposit > 1.0f) {
		const int more = int(_rand(70.0f, 120.0f) * (litter_deposit - 1.0f));
		for (int i = 0; i < more; i++) {
			n.length = _rand(0.012f, 0.045f);
			n.bend = _rand(-0.3f, 0.3f);
			const float r = radius * 1.1f * Math::sqrt(rng.randf());
			const float a = _rand(0.0f, Math::TAU);
			const Vector3 at(Math::cos(a) * r, 0.003f + 0.004f * rng.randf(), Math::sin(a) * r);
			const float k = _rand(0.7f, 1.3f);
			const float draw_7 = _rand(-0.15f, 0.15f);
			const float draw_8 = _rand(0.0f, Math::TAU);
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(draw_8, draw_7), Vector3(0, 1, 0)), at), n, 0.0f, 0.9f, Color(k, k * 0.9f, k * 0.8f));
		}
		_add_twig_ends(int(_rand(1.0f, 3.0f) * (litter_deposit - 1.0f)), 0.004f);
	}
}

// Fallen twigs and small branches: grey-brown sticks lying on the litter, forked, a few side
// shoots, the thicker ones cracked short.
void PlantGenerator::_build_twigs() {
	// Fine woody debris under 1 cm (docs/ideas/forest-floor.md, step 6; Brown 1974's classes):
	// short broken pieces, a few forked, most of them thin; the trees' generator lays the sticks
	// and branches from 1 cm up. A card scatters several over half a metre.
	const int sticks = int(_rand(4.0f, 9.0f));
	for (int i = 0; i < sticks; i++) {
		const float u = rng.randf();
		const float len = Math::lerp(0.05f, 0.35f, u * u);
		const float r0 = Math::lerp(0.001f, 0.0045f, rng.randf() * (0.4f + 0.6f * u)); // 2 to 9 mm thick.
		const float draw_1 = _rand(-0.25f, 0.25f);
		const float draw_2 = _rand(-0.25f, 0.25f);
		const float draw_3 = _rand(-0.03f, 0.05f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		Transform3D b(organ_frame(polar_dir(draw_4, draw_3), Vector3(0, 1, 0)), Vector3(draw_2, r0 * 0.6f, draw_1));
		const float bend = _rand(-0.35f, 0.35f);
		const LocalVector<Transform3D> fr = _stem_frames(b, len, bend, 4);
		(void)_add_stem(b, len, r0, r0 * _rand(0.45f, 0.8f), bend, 4, 0.0f);
		// Longer pieces keep a side twig or two; short ones are broken bits.
		const int sides = len > 0.15f ? int(_rand(0.0f, 3.0f)) : 0;
		for (int k = 0; k < sides; k++) {
			const Transform3D at = _frame_at(fr, _rand(0.25f, 0.85f));
			const float sgn = rng.randf() < 0.5f ? -1.0f : 1.0f;
			const float draw_5 = _rand(-0.05f, 0.2f);
			const float draw_6 = _rand(0.6f, 1.2f);
			const Vector3 d = (at.basis.get_column(2) + at.basis.get_column(0) * sgn * draw_6 + Vector3(0, draw_5, 0)).normalized();
			const float draw_7 = _rand(-0.4f, 0.4f);
			const float draw_8 = _rand(0.15f, 0.4f);
			(void)_add_stem(Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), len * draw_8, r0 * 0.5f, r0 * 0.25f, draw_7, 2, 0.0f);
		}
	}
}

// Wood sorrel (Oxalis acetosella): carpets of three folded, heart-shaped leaflets on slender
// reddish stalks; a few white flowers veined with lilac.
void PlantGenerator::_build_wood_sorrel() {
	// Leaves rise singly from a creeping rhizome, so they spread as a patch, held level 5 to 9 cm up.
	const int leaves = int(_rand(10.0f, 20.0f));
	for (int i = 0; i < leaves; i++) {
		const float draw_1 = _rand(1.35f, 1.55f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.09f, 0.09f);
		const float draw_4 = _rand(-0.09f, 0.09f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float draw_5 = _rand(0.05f, 0.25f);
		const float draw_6 = _rand(0.05f, 0.09f);
		const Transform3D top = _add_stem(base, draw_6, 0.0009f, 0.0007f, draw_5, 4, 0.0f);
		const float spin = _rand(0.0f, Math::TAU);
		Leaf l;
		l.shape = LEAF_SPATULATE; // Obcordate: widest at the notched tip.
		l.lobes = 1;
		l.lobe_depth = 0.25f;
		l.width = _rand(0.016f, 0.024f);
		l.length = l.width * 0.85f;
		l.fold = _rand(0.15f, 0.4f); // Folded along the midrib; open in the shade, shut in sun.
		l.bend = 0.3f;
		l.segments = 5;
		for (int k = 0; k < 3; k++) {
			const Vector3 radial = polar_dir(spin + k * Math::TAU / 3.0f, _rand(-0.25f, 0.1f));
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(radial, Vector3(0, 1, 0)), top.origin), l, 1.0f);
		}
	}
	const int flowers = int(_rand(0.0f, 4.0f));
	for (int f = 0; f < flowers; f++) {
		const Bloom bloom = _bloom();
		if (bloom == BLOOM_NONE) {
			continue;
		}
		const float draw_7 = _rand(0.3f, 0.8f);
		const float draw_8 = _rand(0.06f, 0.1f);
		const float draw_9 = _rand(1.3f, 1.5f);
		const float draw_10 = _rand(0.0f, Math::TAU);
		const Transform3D top = _add_stem(stem_base(draw_10, draw_9), draw_8, 0.0008f, 0.0006f, draw_7, 4, 0.0f);
		if (bloom == BLOOM_SEED) {
			_add_head(SURFACE_STEM, top, 0.002f, 0.005f); // The capsule that flings the seeds.
			continue;
		}
		Leaf p;
		p.shape = LEAF_SPATULATE;
		p.length = 0.009f;
		p.width = 0.006f;
		p.fold = 0.2f;
		p.bend = -0.3f;
		p.segments = 3;
		for (int k = 0; k < 5; k++) {
			const Vector3 d = (top.basis.get_column(2) * 0.8f + top.basis.get_column(0) * Math::cos(k * Math::TAU / 5.0f) + top.basis.get_column(1) * Math::sin(k * Math::TAU / 5.0f)).normalized();
			_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, Vector3(0, 1, 0)), top.origin), p, 1.0f);
		}
	}
}

// Tree seedling (beech-like): a thin woody stem, zigzag at the buds, two-ranked oval leaves with
// wavy margins held flat. First-year plants still carry the broad fleshy seed leaves; older ones
// (advance regeneration, waiting under the canopy for a gap) grow flat horizontal sprays from the
// upper nodes, the shade form that catches the 1 to 5% of light that reaches the floor.
void PlantGenerator::_build_seedling() {
	// A seedling of one of the stand's trees (litter_leaves, as for the leaf litter): its true leaves
	// take that tree's form at about two thirds of the adult size (shade leaves of young trees).
	int kind = -1, count = 0;
	float depth = 0.0f, half_w = 0.3f, adult = 0.0f;
	if (!litter_leaves.is_empty()) {
		float total = 0.0f;
		for (int i = 0; i < litter_leaves.size(); i++) {
			total += float(Dictionary(litter_leaves[i]).get("share", 1.0f));
		}
		float pick = rng.randf() * total;
		Dictionary f = litter_leaves[0];
		for (int i = 0; i < litter_leaves.size(); i++) {
			f = litter_leaves[i];
			pick -= float(f.get("share", 1.0f));
			if (pick <= 0.0f) {
				break;
			}
		}
		kind = int(f.get("kind", 0));
		count = int(f.get("count", 0));
		depth = CLAMP(float(f.get("depth", 0.0f)), 0.0f, 0.8f);
		half_w = CLAMP(float(f.get("width", 0.3f)), 0.05f, 0.7f);
		adult = CLAMP(float(f.get("size", 0.08f)), 0.02f, 0.4f);
		if (kind == 5) {
			kind = -1; // Conifer seedlings are not built here.
		}
	}
	const float len = _rand(0.08f, 0.75f);
	const float age = CLAMP((len - 0.15f) / 0.5f, 0.0f, 1.0f);
	const float draw_1 = _rand(1.4f, 1.55f);
	const float draw_2 = _rand(0.0f, Math::TAU);
	const Transform3D base = stem_base(draw_2, draw_1);
	const int nodes = MAX(3, int(2.0f + len * 15.0f));
	const float r_base = 0.0015f + 0.004f * len;
	Leaf l;
	l.shape = LEAF_OVATE;
	l.lobes = 6;
	l.lobe_depth = 0.04f;
	l.petiole = 0.06f;
	l.fold = 0.15f;
	l.bend = 0.1f;
	l.segments = 6;
	const Vector3 up(0, 1, 0);
	Transform3D at = base;
	float az = _rand(0.0f, Math::TAU);
	for (int k = 0; k < nodes; k++) {
		const float t0 = float(k) / nodes, t1 = float(k + 1) / nodes;
		const float seg = len / nodes;
		// Zigzag: the stem turns a little at every bud.
		const Vector3 d = (at.basis.get_column(2) + Vector3(Math::cos(az), 0.0f, Math::sin(az)) * 0.16f).normalized();
		at = _add_stem(Transform3D(organ_frame(d, up), at.origin), seg, r_base * (1.0f - 0.6f * t0), r_base * (1.0f - 0.6f * t1), 0.0f, 1, t0);
		az += Math::PI;
		const Vector3 side(Math::cos(az), 0.0f, Math::sin(az));
		if (k == 0 && age < 0.3f) {
			// Seed leaves: a fleshy pair, fan-shaped and wider than long (beech), strap-shaped (maples,
			// ash), or none above ground where they stay in the seed (oaks).
			if (kind == 1) {
				continue;
			}
			Leaf c = l;
			c.lobes = 0;
			c.length = _rand(0.015f, 0.02f);
			c.width = c.length * 1.8f;
			c.petiole = 0.1f;
			c.fold = 0.05f;
			if (kind >= 2) {
				c.shape = LEAF_LANCEOLATE;
				c.length = _rand(0.025f, 0.035f);
				c.width = c.length * 0.25f;
			}
			for (int s = -1; s <= 1; s += 2) {
				const Vector3 cd = (Vector3(-side.z, 0.0f, side.x) * float(s) + Vector3(0, 0.25f, 0)).normalized();
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(cd, up), at.origin), c, t1);
			}
			continue;
		}
		// Shade leaves: large and thin, the lowest the oldest.
		l.length = _rand(0.045f, 0.075f) * (0.75f + 0.25f * age);
		l.width = l.length * _rand(0.55f, 0.65f);
		if (kind >= 0) {
			_add_seedling_leaf(Transform3D(organ_frame((side + Vector3(0, 0.12f, 0)).normalized(), up), at.origin), kind, count, depth, half_w, adult * _rand(0.55f, 0.75f) * (0.75f + 0.25f * age), t1);
		} else {
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((side + Vector3(0, 0.12f, 0)).normalized(), up), at.origin), l, t1);
		}
		// Side shoots from the upper nodes, longest low down: a layered, flat crown.
		if (age > 0.25f && t1 > 0.3f && t1 < 0.92f && rng.randf() < 0.3f + 0.35f * age) {
			const Vector3 sd = (side + Vector3(0, _rand(0.0f, 0.15f), 0)).normalized();
			const float sl = len * (0.1f + 0.3f * (1.0f - t1)) * _rand(0.7f, 1.1f);
			const int sn = MAX(2, int(sl * 32.0f));
			Transform3D s_at(organ_frame(sd, up), at.origin);
			float s_side = rng.randf() < 0.5f ? -1.0f : 1.0f;
			for (int j = 0; j < sn; j++) {
				const Vector3 fwd = s_at.basis.get_column(2);
				s_at = _add_stem(Transform3D(organ_frame((fwd + Vector3(0, -0.04f, 0)).normalized(), up), s_at.origin), sl / sn, r_base * 0.45f * (1.0f - 0.5f * j / sn), r_base * 0.45f * (1.0f - 0.5f * (j + 1) / sn), 0.0f, 1, t1);
				// Two-ranked: leaves alternate left and right in the shoot's flat plane.
				const Vector3 across = fwd.cross(up).normalized() * s_side;
				s_side = -s_side;
				Leaf sl_leaf = l;
				sl_leaf.length = _rand(0.035f, 0.065f) * (1.0f - 0.25f * j / sn);
				sl_leaf.width = sl_leaf.length * _rand(0.55f, 0.65f);
				const Transform3D lf_at(organ_frame((across + fwd * 0.45f + Vector3(0, 0.05f, 0)).normalized(), up), s_at.origin);
				if (kind >= 0) {
					_add_seedling_leaf(lf_at, kind, count, depth, half_w, adult * _rand(0.45f, 0.65f) * (1.0f - 0.25f * j / sn), MIN(1.0f, t1 + 0.1f * (j + 1)));
				} else {
					_add_leaf(SURFACE_LEAF, lf_at, sl_leaf, MIN(1.0f, t1 + 0.1f * (j + 1)));
				}
			}
		}
	}
}

// One true leaf of a tree seedling in the tree's form (kind as in litter_leaves): simple, lobed,
// palmate, pinnate (a short rachis with 3 to 5 leaflets, as young ash and rowan carry) or digitate.
void PlantGenerator::_add_seedling_leaf(const Transform3D &p_at, int p_kind, int p_count, float p_depth, float p_half_width, float p_size, float p_t) {
	Leaf l;
	l.shape = LEAF_OVATE;
	l.length = p_size;
	l.width = p_size * 2.0f * p_half_width;
	l.petiole = 0.1f;
	l.fold = 0.15f;
	l.bend = 0.1f;
	l.segments = 6;
	const Basis &frame = p_at.basis;
	switch (p_kind) {
		case 1:
			l.lobes = MAX(p_count, 1);
			l.lobe_depth = p_depth;
			l.round_lobes = true;
			l.segments = MAX(6, l.lobes * 3);
			_add_leaf(SURFACE_LEAF, p_at, l, p_t);
			break;
		case 2:
			l.shape = LEAF_PALMATE;
			l.width = p_size * 1.05f;
			l.lobes = MAX((p_count - 1) / 2, 1);
			l.lobe_depth = p_depth;
			l.segments = 8;
			l.petiole = 0.3f;
			_add_leaf(SURFACE_LEAF, p_at, l, p_t);
			break;
		case 3: {
			const int n = CLAMP(p_count / 2, 1, 2) * 2 + 1;
			Leaf rachis;
			rachis.shape = LEAF_LINEAR;
			rachis.length = p_size * 0.7f;
			rachis.width = 0.002f;
			rachis.fold = 0.0f;
			rachis.segments = 3;
			_add_leaf(SURFACE_LEAF, p_at, rachis, p_t);
			Leaf lf = l;
			lf.shape = LEAF_LANCEOLATE;
			lf.length = p_size * 1.6f / (n + 1);
			lf.width = lf.length * 0.4f;
			lf.petiole = 0.03f;
			lf.lobes = 6;
			lf.lobe_depth = 0.04f;
			for (int q = 0; q < n; q++) {
				const bool tip = q == n - 1;
				const float u = (q / 2 + 1.0f) / (n / 2 + 1.0f);
				const float side = (q % 2 == 0) ? 1.0f : -1.0f;
				const Vector3 d = tip ? frame.get_column(2) : (frame.get_column(2) * 0.5f + frame.get_column(0) * side).normalized();
				const Vector3 p = p_at.origin + frame.get_column(2) * (tip ? rachis.length : u * rachis.length * 0.9f);
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, frame.get_column(1)), p), lf, p_t);
			}
		} break;
		case 4: {
			const int n = MAX(p_count, 5);
			Leaf lf = l;
			lf.shape = LEAF_SPATULATE;
			lf.length = p_size * 0.6f;
			lf.width = lf.length * 0.42f;
			lf.petiole = 0.0f;
			Leaf stalk;
			stalk.shape = LEAF_LINEAR;
			stalk.length = p_size * 0.4f;
			stalk.width = 0.002f;
			stalk.fold = 0.0f;
			stalk.segments = 2;
			_add_leaf(SURFACE_LEAF, p_at, stalk, p_t);
			const Vector3 hub = p_at.origin + frame.get_column(2) * stalk.length;
			for (int q = 0; q < n; q++) {
				const float ang = (float(q) / MAX(n - 1, 1) - 0.5f) * 2.6f;
				const Vector3 d = (frame.get_column(2) * Math::cos(ang) + frame.get_column(0) * Math::sin(ang)).normalized();
				Leaf lq = lf;
				lq.length *= 1.0f - 0.35f * Math::abs(ang) / 1.3f;
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, frame.get_column(1)), hub), lq, p_t);
			}
		} break;
		default:
			l.lobes = 6;
			l.lobe_depth = 0.04f;
			_add_leaf(SURFACE_LEAF, p_at, l, p_t);
			break;
	}
}

// Woodruff (Galium odoratum): a clonal patch of upright, square, unbranched stems from creeping
// rhizomes, 15 to 30 cm, with whorls of six to nine lanceolate leaves held level at each node
// and a loose cluster of small white four-petalled flowers at the top (beech woods on mull).
void PlantGenerator::_build_woodruff() {
	const int stems = int(_rand(5.0f, 12.0f));
	Leaf l;
	l.shape = LEAF_LANCEOLATE;
	l.fold = 0.15f;
	l.bend = 0.25f;
	l.segments = 4;
	Leaf p;
	p.shape = LEAF_OVATE;
	p.length = 0.0028f;
	p.width = 0.002f;
	p.fold = 0.1f;
	p.bend = 0.0f;
	p.segments = 2;
	for (int i = 0; i < stems; i++) {
		const float draw_1 = _rand(1.38f, 1.55f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.1f, 0.1f);
		const float draw_4 = _rand(-0.1f, 0.1f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.12f, 0.28f);
		const float bend = _rand(-0.2f, 0.2f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 5);
		(void)_add_stem(base, len, 0.0011f, 0.0008f, bend, 5, 0.0f);
		const int whorls = MAX(2, int(len / 0.04f));
		float spin = _rand(0.0f, Math::TAU);
		for (int k = 0; k < whorls; k++) {
			const float s = 0.25f + 0.7f * float(k) / MAX(whorls - 1, 1);
			const Transform3D at = _frame_at(fr, s);
			const int n = int(_rand(6.0f, 9.0f));
			spin += 0.4f;
			for (int j = 0; j < n; j++) {
				l.length = _rand(0.022f, 0.038f) * (k == whorls - 1 ? 0.7f : 1.0f);
				l.width = l.length * 0.28f;
				const Vector3 d = polar_dir(spin + j * Math::TAU / n, _rand(-0.05f, 0.2f));
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), l, Math::lerp(0.3f, 1.0f, s));
			}
		}
		const Bloom bloom = rng.randf() < 0.6f ? _bloom() : BLOOM_NONE;
		if (bloom == BLOOM_SEED) {
			// Small bristly fruits, green, in the old flower heads' place.
			const Transform3D top = fr[fr.size() - 1];
			for (int f = 0; f < 4; f++) {
				const float draw_5 = _rand(0.004f, 0.01f);
				const float draw_6 = _rand(0.6f, 1.2f);
				const float draw_7 = _rand(0.0f, Math::TAU);
				const Vector3 off = polar_dir(draw_7, draw_6) * draw_5;
				_add_head(SURFACE_STEM, Transform3D(organ_frame(Vector3(0, 1, 0), Vector3(1, 0, 0)), top.origin + off), 0.0016f, 0.002f);
			}
		} else if (bloom == BLOOM_FLOWER) {
			const Transform3D top = fr[fr.size() - 1];
			const int flowers = int(_rand(4.0f, 9.0f));
			for (int f = 0; f < flowers; f++) {
				const float draw_8 = _rand(0.006f, 0.016f);
				const float draw_9 = _rand(0.6f, 1.2f);
				const float draw_10 = _rand(0.0f, Math::TAU);
				const Vector3 off = polar_dir(draw_10, draw_9) * draw_8;
				const Vector3 c = top.origin + off;
				const Vector3 face = (off.normalized() + Vector3(0, 1.5f, 0)).normalized();
				const Basis fb = organ_frame(face, Vector3(1, 0, 0));
				for (int k = 0; k < 4; k++) {
					const float a = k * Math::PI * 0.5f;
					const Vector3 d = (fb.get_column(0) * Math::cos(a) + fb.get_column(1) * Math::sin(a) + face * 0.25f).normalized();
					_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, face), c), p, 1.0f);
				}
			}
		}
	}
}

// Wood anemone (Anemone nemorosa): a spring carpet of single stems 10 to 25 cm, each with a whorl
// of three stalked, deeply three-lobed leaves two thirds up and one white, often pink-backed
// flower of six to seven tepals, nodding a little.
void PlantGenerator::_build_wood_anemone() {
	const int stems = int(_rand(4.0f, 10.0f));
	// The leaves yellow from about 550 degree days and are gone by 720 (get_presence()).
	const Wither wither(this, bloom_forcing < 0.0f ? 0.0f : CLAMP((bloom_forcing - 550.0f) / 150.0f, 0.0f, 1.0f));
	Leaf l;
	l.shape = LEAF_PALMATE;
	l.lobes = 3;
	l.lobe_depth = 0.65f;
	l.petiole = 0.3f;
	l.fold = 0.15f;
	l.bend = 0.35f;
	l.segments = 8;
	Leaf t;
	t.shape = LEAF_OVATE;
	t.fold = 0.3f;
	t.bend = -0.4f;
	t.segments = 3;
	for (int i = 0; i < stems; i++) {
		const float draw_1 = _rand(1.35f, 1.55f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.08f, 0.08f);
		const float draw_4 = _rand(-0.08f, 0.08f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.1f, 0.22f);
		const float bend = _rand(0.1f, 0.35f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 5);
		// Out of flower, the stem ends a little above the leaf whorl (no bare flower stalk).
		const Bloom stage = _bloom();
		const Transform3D top = _add_stem(base, stage == BLOOM_NONE ? len * 0.68f : len, 0.0012f, 0.0009f, stage == BLOOM_NONE ? bend * 0.68f : bend, 5, 0.0f);
		const Transform3D at = _frame_at(fr, 0.62f);
		const float spin = _rand(0.0f, Math::TAU);
		for (int k = 0; k < 3; k++) {
			l.length = _rand(0.04f, 0.065f);
			l.width = l.length * 0.95f;
			const Vector3 d = polar_dir(spin + k * Math::TAU / 3.0f, _rand(0.05f, 0.3f));
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), l, 0.7f);
		}
		const Bloom bloom = rng.randf() < 0.85f ? stage : BLOOM_NONE;
		if (bloom == BLOOM_SEED) {
			// Tepals fallen: a nodding green head of achenes.
			_add_head(SURFACE_STEM, Transform3D(organ_frame((top.basis.get_column(2) + Vector3(0, -0.6f, 0)).normalized(), Vector3(0, 1, 0)), top.origin), 0.0035f, 0.005f);
		} else if (bloom == BLOOM_FLOWER) {
			const Vector3 face = (top.basis.get_column(2) + Vector3(0, -0.4f, 0)).normalized();
			const Basis fb = organ_frame(face, Vector3(0, 1, 0));
			const int tepals = rng.randf() < 0.5f ? 6 : 7;
			t.length = _rand(0.011f, 0.016f);
			t.width = t.length * 0.5f;
			for (int k = 0; k < tepals; k++) {
				const float a = k * Math::TAU / tepals;
				const Vector3 d = (fb.get_column(0) * Math::cos(a) + fb.get_column(1) * Math::sin(a) + face * 0.6f).normalized();
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, face), top.origin), t, 1.0f);
			}
			_add_head(SURFACE_CENTRE, Transform3D(fb, top.origin), 0.0025f, 0.003f);
		}
	}
}

// Bluebell (Hyacinthoides non-scripta; Stace 2019; Grime, Hodgson and Hunt 2007): a bulb's tuft of 3 to 6 glossy strap
// leaves 20 to 45 cm by 7 to 15 mm, arching out and lying over, and a scape 20 to 50 cm that nods over at the top to
// one side, with 4 to 16 narrow bells 14 to 20 mm hanging from it, violet-blue, their six tepal tips curled back, cream
// anthers. Clonal tufts close together: the carpets of Atlantic oak and beech woods in April and May.
void PlantGenerator::_build_bluebell() {
	const Wither wither(this, bloom_forcing < 0.0f ? 0.0f : CLAMP((bloom_forcing - 650.0f) / 200.0f, 0.0f, 1.0f));
	const int tufts = int(_rand(1.0f, 3.5f));
	Leaf l;
	l.shape = LEAF_LINEAR;
	l.fold = 0.35f; // Channelled.
	l.segments = 8;
	Leaf t;
	t.shape = LEAF_LANCEOLATE;
	t.fold = 0.6f; // Tepals cupped into the bell.
	t.segments = 4;
	for (int u = 0; u < tufts; u++) {
		const float draw_1 = _rand(-0.05f, 0.05f);
		const float draw_2 = _rand(-0.05f, 0.05f);
		const Vector3 at(draw_2, 0.0f, draw_1);
		const int leaves = int(_rand(3.0f, 6.5f));
		const float spin = _rand(0.0f, Math::TAU);
		for (int i = 0; i < leaves; i++) {
			l.length = _rand(0.18f, 0.35f);
			l.width = _rand(0.007f, 0.014f);
			l.bend = _rand(0.6f, 1.2f); // Arching over.
			l.twist = _rand(-0.4f, 0.4f);
			const float draw_3 = _rand(0.9f, 1.25f);
			const float draw_4 = _rand(-0.3f, 0.3f);
			const Vector3 d = polar_dir(spin + i * Math::TAU / leaves + draw_4, draw_3);
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at), l, 0.0f);
		}
		const Bloom stage = _bloom();
		if (stage == BLOOM_NONE || rng.randf() > 0.85f) {
			continue;
		}
		const float side = spin + _rand(-0.5f, 0.5f);
		Transform3D base = stem_base(side, _rand(1.4f, 1.52f));
		base.origin = at;
		const float len = _rand(0.24f, 0.45f);
		const float nod = _rand(0.55f, 0.85f); // Upright, the top nodding over to one side.
		const LocalVector<Transform3D> fr = _stem_frames(base, len, nod, 10);
		_add_stem(base, len, 0.0022f, 0.0012f, nod, 10, 0.0f);
		const int bells = int(_rand(5.0f, 12.0f));
		for (int b = 0; b < bells; b++) {
			const float s = 0.68f + 0.32f * (b + 0.5f) / bells; // Crowded along the nodding top, on one side.
			const Transform3D f = _frame_at(fr, s);
			const Vector3 hang = (Vector3(0, -1, 0) * 0.85f + f.basis.get_column(0) * 0.25f).normalized();
			const Vector3 o = f.origin + f.basis.get_column(0) * 0.006f + Vector3(0, -0.006f, 0); // On a short pedicel.
			if (stage == BLOOM_SEED) {
				_add_head(SURFACE_STEM, Transform3D(organ_frame(hang, Vector3(0, 1, 0)), o), 0.004f, 0.009f);
				continue;
			}
			const Basis hb = organ_frame(hang, Vector3(0, 1, 0));
			const float bl = _rand(0.014f, 0.02f) * (b == bells - 1 ? 0.7f : 1.0f); // The top bud smaller.
			t.length = bl;
			t.width = bl * 0.36f;
			t.bend = -0.9f; // Tips curled back.
			for (int k = 0; k < 6; k++) {
				const float a = k * Math::TAU / 6.0f;
				const Vector3 rad = hb.get_column(0) * Math::cos(a) + hb.get_column(1) * Math::sin(a);
				const Vector3 d = (hang + rad * 0.18f).normalized(); // A narrow tube.
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, rad), o + rad * 0.0025f), t, 1.0f);
			}
			_add_head(SURFACE_CENTRE, Transform3D(hb, o + hang * bl * 0.55f), 0.0015f, 0.003f);
		}
	}
}

// Ramsons, wild garlic (Allium ursinum; Stace 2019; Grime, Hodgson and Hunt 2007): two or three broad elliptic leaves
// 10 to 25 cm by 2 to 7 cm, bright green, on twisted stalks from a narrow bulb, and a three-angled stem 10 to 45 cm
// under a loose flat umbel of 6 to 20 white six-tepalled stars 12 to 20 mm on slender pedicels, a papery spathe at its
// foot. Dense clonal carpets of damp, rich woods and stream sides, April to June, the smell of garlic.
void PlantGenerator::_build_wild_garlic() {
	const Wither wither(this, bloom_forcing < 0.0f ? 0.0f : CLAMP((bloom_forcing - 620.0f) / 180.0f, 0.0f, 1.0f));
	const int bulbs = int(_rand(2.0f, 4.5f));
	Leaf l;
	l.shape = LEAF_LANCEOLATE;
	l.fold = 0.2f;
	l.segments = 10;
	Leaf t;
	t.shape = LEAF_LANCEOLATE;
	t.fold = 0.15f;
	t.bend = -0.15f;
	t.segments = 3;
	for (int u = 0; u < bulbs; u++) {
		const float draw_1 = _rand(-0.07f, 0.07f);
		const float draw_2 = _rand(-0.07f, 0.07f);
		const Vector3 at(draw_2, 0.0f, draw_1);
		const int leaves = rng.randf() < 0.5f ? 2 : 3;
		const float spin = _rand(0.0f, Math::TAU);
		for (int i = 0; i < leaves; i++) {
			l.length = _rand(0.12f, 0.25f);
			l.width = l.length * _rand(0.22f, 0.32f);
			l.petiole = _rand(0.25f, 0.4f);
			l.bend = _rand(0.6f, 1.1f);
			l.twist = _rand(-0.9f, 0.9f); // The stalks twisted, blades turned.
			const float draw_3 = _rand(0.6f, 1.0f);
			const float draw_4 = _rand(-0.4f, 0.4f);
			const Vector3 d = polar_dir(spin + i * Math::TAU / leaves + draw_4, draw_3);
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at), l, 0.0f);
		}
		const Bloom stage = _bloom();
		if (stage == BLOOM_NONE || rng.randf() > 0.8f) {
			continue;
		}
		const float draw_5 = _rand(1.45f, 1.55f);
		const float draw_6 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_6, draw_5);
		base.origin = at;
		const float draw_7 = _rand(0.05f, 0.2f);
		const float draw_8 = _rand(0.14f, 0.36f);
		const Transform3D top = _add_stem(base, draw_8, 0.0018f, 0.0013f, draw_7, 6, 0.0f);
		const int flowers = int(_rand(6.0f, 18.0f));
		for (int k = 0; k < flowers; k++) {
			// A loose hemispherical umbel: pedicels 1 to 2 cm, spreading 20 to 80 degrees from the stem's line.
			const float az = _rand(0.0f, Math::TAU);
			const float off = _rand(0.35f, 1.4f);
			const Vector3 up = top.basis.get_column(2);
			const Basis tb = organ_frame(up, Vector3(1, 0, 0));
			const Vector3 pd = (up * Math::cos(off) + (tb.get_column(0) * Math::cos(az) + tb.get_column(1) * Math::sin(az)) * Math::sin(off)).normalized();
			const float pl = _rand(0.015f, 0.028f);
			const Transform3D ptop = _add_stem(Transform3D(organ_frame(pd, Vector3(0, 1, 0)), top.origin), pl, 0.0005f, 0.0004f, 0.0f, 2, 0.0f);
			if (stage == BLOOM_SEED) {
				_add_head(SURFACE_STEM, ptop, 0.003f, 0.004f); // A green three-lobed capsule.
				continue;
			}
			const Vector3 face = pd;
			const Basis fb = organ_frame(face, Vector3(0, 1, 0));
			t.length = _rand(0.007f, 0.01f);
			t.width = t.length * 0.4f;
			for (int j = 0; j < 6; j++) {
				const float a = j * Math::TAU / 6.0f;
				const Vector3 d = (fb.get_column(0) * Math::cos(a) + fb.get_column(1) * Math::sin(a) + face * 0.35f).normalized();
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, face), ptop.origin), t, 1.0f);
			}
			_add_head(SURFACE_CENTRE, Transform3D(fb, ptop.origin), 0.0012f, 0.002f);
		}
	}
}

// Common dog-violet (Viola riviniana; Stace 2019): a rosette of long-stalked, heart-shaped leaves
// 1.5 to 4 cm across with rounded teeth, held 4 to 10 cm up, and nodding blue-violet flowers
// 1.5 to 2.5 cm across on their own arched stalks: five petals, the lowest broad with a pale spur.
// Woods, hedge banks and grassland in half shade.
void PlantGenerator::_build_violet() {
	const int leaves = int(_rand(8.0f, 16.0f));
	Leaf l;
	l.shape = LEAF_ROUND;
	l.lobes = 7;
	l.lobe_depth = 0.05f;
	l.round_lobes = true;
	l.petiole = 0.0f;
	l.fold = 0.25f; // The blade cupped and rolled in at the base.
	l.bend = 0.25f;
	l.segments = 8;
	for (int i = 0; i < leaves; i++) {
		const float az = _rand(0.0f, Math::TAU);
		const float young = _rand(0.0f, 1.0f);
		const float draw_1 = _rand(0.3f, 0.7f);
		const float draw_2 = _rand(0.03f, 0.07f);
		const float draw_3 = _rand(0.9f, 1.35f);
		const Transform3D top = _add_stem(stem_base(az, draw_3), draw_2, 0.0011f, 0.0008f, draw_1, 4, 0.0f);
		l.length = _rand(0.02f, 0.04f) * (0.7f + 0.3f * young);
		l.width = l.length * _rand(0.9f, 1.05f);
		const Vector3 d = (polar_dir(az, 0.0f) + Vector3(0, _rand(0.0f, 0.35f), 0)).normalized();
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), top.origin), l, 1.0f);
	}
	const int flowers = int(_rand(0.0f, 5.0f));
	Leaf p;
	p.shape = LEAF_SPATULATE;
	p.fold = 0.15f;
	p.bend = -0.2f;
	p.segments = 3;
	for (int f = 0; f < flowers; f++) {
		const Bloom bloom = _bloom();
		if (bloom == BLOOM_NONE) {
			continue;
		}
		if (bloom == BLOOM_SEED) {
			// The capsule stands up on its straightened stalk, three-valved, green.
			const float draw_4 = _rand(0.0f, 0.3f);
			const float draw_5 = _rand(0.05f, 0.1f);
			const float draw_6 = _rand(1.25f, 1.5f);
			const float draw_7 = _rand(0.0f, Math::TAU);
			const Transform3D ct = _add_stem(stem_base(draw_7, draw_6), draw_5, 0.0008f, 0.0006f, draw_4, 4, 0.0f);
			_add_head(SURFACE_STEM, ct, 0.003f, 0.009f);
			continue;
		}
		// The stalk arches over so the flower faces sideways and a little down.
		const float draw_8 = _rand(0.8f, 1.3f);
		const float draw_9 = _rand(0.06f, 0.12f);
		const float draw_10 = _rand(1.0f, 1.35f);
		const float draw_11 = _rand(0.0f, Math::TAU);
		const Transform3D top = _add_stem(stem_base(draw_11, draw_10), draw_9, 0.0008f, 0.0006f, draw_8, 5, 0.0f);
		const Vector3 face = (top.basis.get_column(2) * Vector3(1, 0, 1) + Vector3(0, -0.15f, 0)).normalized();
		const Basis fb = organ_frame(face, Vector3(0, 1, 0));
		const float sz = _rand(0.008f, 0.011f);
		// Two upper petals, two side petals, one broad lower lip.
		const float ang[5] = { 1.2f, 1.95f, -0.25f, 3.4f, -1.57f };
		for (int k = 0; k < 5; k++) {
			const Vector3 d = (fb.get_column(0) * Math::cos(ang[k]) + fb.get_column(1) * Math::sin(ang[k]) + face * 0.35f).normalized();
			p.length = k == 4 ? sz * 1.15f : sz;
			p.width = k == 4 ? sz * 0.9f : sz * 0.65f;
			_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, face), top.origin), p, 1.0f);
		}
		_add_head(SURFACE_CENTRE, Transform3D(fb, top.origin), 0.0012f, 0.002f);
	}
}

// Ground ivy (Glechoma hederacea; Stace 2019): a creeping labiate of woods, hedge bottoms and shady grass on
// moist, richer soils. Square purplish runners lie on the ground and root at the nodes; each node carries a pair
// of kidney-shaped, round-toothed leaves 1 to 3 cm across on stalks 2 to 5 cm long, so the mat is a few
// centimetres deep. From March to May short shoots stand up 5 to 15 cm with blue-violet two-lipped flowers in
// twos and threes in the upper leaf axils.
void PlantGenerator::_build_ground_ivy() {
	Leaf l;
	l.shape = LEAF_ROUND;
	l.lobes = 9;
	l.lobe_depth = 0.08f;
	l.round_lobes = true;
	l.petiole = 0.0f;
	l.fold = 0.15f;
	l.bend = -0.1f; // The blade's edges turned a little down.
	l.segments = 8;
	auto pair = [&](const Transform3D &p_node, float p_size, float p_stalk, float p_wind) {
		const Vector3 along = p_node.basis.get_column(2);
		const Vector3 side = along.cross(Vector3(0, 1, 0)).normalized();
		const float tint_k = _rand(0.85f, 1.1f);
		// Shade and cold flush the leaves purple underneath and along the margin.
		const Color tint = rng.randf() < 0.25f ? Color(1.15f * tint_k, 0.85f * tint_k, 1.05f * tint_k) : Color(tint_k, tint_k, tint_k);
		for (int k = 0; k < 2; k++) {
			const Vector3 out = side * (k == 0 ? 1.0f : -1.0f);
			// The stalk leans out from the runner and arches, so the blade lies spread over the mat beside it.
			const Transform3D stalk(organ_frame((out * 1.1f + Vector3(0, 0.8f, 0) + along * _rand(-0.3f, 0.5f)).normalized(), Vector3(0, 1, 0)), p_node.origin);
			const float draw_1 = _rand(0.6f, 1.0f);
			const float draw_2 = _rand(0.8f, 1.2f);
			const Transform3D top = _add_stem(stalk, p_stalk * draw_2, 0.0006f, 0.0005f, draw_1, 3, p_wind);
			l.length = p_size * _rand(0.85f, 1.1f);
			l.width = l.length * _rand(1.15f, 1.35f); // Kidney-shaped: wider than long.
			const Vector3 d = (out + Vector3(0, _rand(0.1f, 0.4f), 0) + along * 0.3f).normalized();
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), top.origin), l, MIN(p_wind + 0.4f, 1.0f), 1.0f, tint);
		}
	};
	const int runners = int(_rand(2.0f, 5.0f));
	for (int r = 0; r < runners; r++) {
		const float az = _rand(0.0f, Math::TAU);
		const float draw_3 = _rand(-0.02f, 0.02f);
		const float draw_4 = _rand(-0.02f, 0.02f);
		Transform3D base(organ_frame(polar_dir(az, -0.02f), Vector3(0, 1, 0)), Vector3(draw_4, 0.002f, draw_3));
		const float len = _rand(0.12f, 0.3f);
		const float bend = 0.0f; // Rooting at the nodes, the runner stays down.
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 6);
		(void)_add_stem(base, len, 0.0011f, 0.0008f, bend, 6, 0.0f);
		const int nodes = MAX(int(len / _rand(0.03f, 0.045f)), 3);
		for (int n = 1; n <= nodes; n++) {
			const float s = float(n) / nodes;
			Transform3D node = _frame_at(fr, s);
			node.origin.y = MIN(node.origin.y, 0.004f); // The runner lies on the ground.
			// Leaves smaller towards the growing tip.
			pair(node, Math::lerp(0.034f, 0.016f, s), Math::lerp(0.03f, 0.012f, s), 0.0f);
		}
	}
	// The spring shoots, flowering from the upper axils.
	const int shoots = int(_rand(0.0f, 3.0f));
	Leaf p;
	p.shape = LEAF_SPATULATE;
	p.fold = 0.3f;
	p.bend = -0.3f;
	p.segments = 3;
	for (int f = 0; f < shoots; f++) {
		const Bloom bloom = _bloom();
		if (bloom == BLOOM_NONE) {
			continue;
		}
		const float draw_5 = _rand(1.25f, 1.5f);
		const float draw_6 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_6, draw_5);
		const float len = _rand(0.05f, 0.14f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, _rand(0.0f, 0.3f), 4);
		(void)_add_stem(base, len, 0.001f, 0.0007f, 0.0f, 4, 0.0f);
		const int pairs = int(_rand(2.0f, 4.0f));
		for (int k = 1; k <= pairs; k++) {
			const float s = float(k) / pairs;
			const Transform3D node = _frame_at(fr, s);
			pair(node, Math::lerp(0.02f, 0.012f, s), 0.012f, s);
			if (bloom != BLOOM_FLOWER || s < 0.5f) {
				continue;
			}
			// Two or three flowers in each upper axil, the tube 1.5 to 2 cm with a spreading lower lip.
			const int flowers = int(_rand(2.0f, 4.0f));
			for (int q = 0; q < flowers; q++) {
				const float a = _rand(0.0f, Math::TAU);
				const Vector3 face = (Vector3(Math::cos(a), 0.35f, Math::sin(a))).normalized();
				const Transform3D tube(organ_frame(face, Vector3(0, 1, 0)), node.origin);
				const Transform3D mouth = _add_stem(tube, _rand(0.009f, 0.014f), 0.0012f, 0.0022f, 0.2f, 2, s, SURFACE_PETAL);
				p.length = _rand(0.004f, 0.006f);
				p.width = p.length * 0.9f;
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame((face + Vector3(0, -0.6f, 0)).normalized(), face), mouth.origin), p, 1.0f);
			}
		}
	}
}

// Herb Robert (Geranium robertianum; Stace 2019): a straggling herb 10 to 40 cm, its stems and
// stalks flushed red (more in sun), leaves cut into three to five deeply lobed leaflets, and
// small pink flowers of five rounded petals 1.4 to 1.8 cm across in pairs. Woodland rides,
// clearings, hedge bottoms and old walls: the light patches of the floor.
void PlantGenerator::_build_herb_robert() {
	const int stems = int(_rand(3.0f, 7.0f));
	Leaf lf;
	lf.shape = LEAF_PALMATE;
	lf.lobes = 2;
	lf.lobe_depth = 0.6f;
	lf.petiole = 0.15f;
	lf.fold = 0.15f;
	lf.bend = 0.3f;
	lf.segments = 7;
	Leaf p;
	p.shape = LEAF_SPATULATE;
	p.fold = 0.1f;
	p.bend = -0.15f;
	p.segments = 3;
	for (int i = 0; i < stems; i++) {
		const float az = _rand(0.0f, Math::TAU);
		const float len = _rand(0.1f, 0.3f);
		const float bend = _rand(0.3f, 0.7f);
		const Transform3D base = stem_base(az, _rand(0.9f, 1.3f));
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 6);
		const Transform3D top = _add_stem(base, len, 0.0016f, 0.001f, bend, 6, 0.0f);
		const int nodes = int(_rand(3.0f, 5.0f));
		for (int n = 0; n < nodes; n++) {
			const Transform3D at = _frame_at(fr, (n + 1.0f) / (nodes + 1.0f));
			for (int s = -1; s <= 1; s += 2) {
				// Opposite leaves on long stalks; each blade of three leaflets fanned out.
				const Vector3 side = (at.basis.get_column(0) * float(s) + Vector3(0, 0.3f, 0)).normalized();
				const Transform3D stalk = _add_stem(Transform3D(organ_frame(side, Vector3(0, 1, 0)), at.origin), _rand(0.02f, 0.045f), 0.0006f, 0.0005f, 0.3f, 2, 0.5f);
				const float size = _rand(0.022f, 0.035f) * (1.15f - 0.3f * n / nodes);
				for (int q = -1; q <= 1; q++) {
					const Vector3 fwd = stalk.basis.get_column(2) * Vector3(1, 0, 1);
					const Vector3 across = fwd.cross(Vector3(0, 1, 0)).normalized();
					const Vector3 d = (fwd.normalized() + across * (1.1f * q) + Vector3(0, 0.1f, 0)).normalized();
					lf.length = size * (q == 0 ? 1.0f : 0.8f);
					lf.width = lf.length * 0.9f;
					_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), stalk.origin), lf, 0.8f);
				}
			}
		}
		const Bloom bloom = rng.randf() < 0.8f ? _bloom() : BLOOM_NONE;
		if (bloom == BLOOM_SEED) {
			// The crane's bill: the fruit's long beak, pointing up.
			const Vector3 up = (top.basis.get_column(2) + Vector3(0, 1.2f, 0)).normalized();
			(void)_add_stem(Transform3D(organ_frame(up, Vector3(1, 0, 0)), top.origin), _rand(0.015f, 0.022f), 0.0011f, 0.0003f, 0.0f, 2, 1.0f);
		} else if (bloom == BLOOM_FLOWER) {
			const Vector3 face = (top.basis.get_column(2) + Vector3(0, 0.6f, 0)).normalized();
			const Basis fb = organ_frame(face, Vector3(0, 1, 0));
			const float sz = _rand(0.007f, 0.009f);
			p.length = sz;
			p.width = sz * 0.7f;
			for (int k = 0; k < 5; k++) {
				const float a = k * Math::TAU / 5.0f;
				const Vector3 d = (fb.get_column(0) * Math::cos(a) + fb.get_column(1) * Math::sin(a) + face * 0.3f).normalized();
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, face), top.origin), p, 1.0f);
			}
			_add_head(SURFACE_CENTRE, Transform3D(fb, top.origin), 0.0012f, 0.0015f);
		}
	}
}

// Ivy (Hedera helix) as ground cover: creeping stems along the floor, branching, rooting as they
// go, with glossy, dark, three- to five-lobed leaves on long stalks, the blades turned up to the
// light and overlapping into a carpet 5 to 15 cm deep (oak and ash woods, shaded banks).
// Tall meadow flowers (docs/ideas/plant-generator.md, "Tall meadow flowers and seed heads"): the
// forb layer of a hay meadow that stands clear of the grass. About a quarter of the plants are in
// seed, so a meadow shows both stages.

// Common knapweed (Centaurea nigra): stiff branched stems, narrow leaves, heads that are a hard
// dark ball of fringed bracts under a brush of purple florets; in seed, dark knobs alone.
void PlantGenerator::_build_knapweed() {
	const bool mixed_seed = rng.randf() < 0.25f; // Without a season: a quarter of the plants in seed.
	bool in_seed = mixed_seed;
	const int basal = int(_rand(3.0f, 7.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		const float u = float(i) / basal;
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = _rand(0.08f, 0.15f);
		l.width = l.length * 0.24f;
		l.petiole = 0.2f;
		l.lobes = i % 2 == 0 ? 3 : 0; // The lower leaves often lobed.
		l.lobe_depth = 0.3f;
		l.fold = 0.2f;
		l.bend = _rand(0.4f, 0.8f);
		l.segments = 8;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, Math::lerp(0.3f, 0.7f, u)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), l, 0.0f, Math::lerp(0.8f, 1.0f, 1.0f - u));
	}
	auto add_head = [&](const Transform3D &p_top, float p_r) {
		const Vector3 z = p_top.basis.get_column(2);
		_add_head(SURFACE_CENTRE, Transform3D(p_top.basis, p_top.origin - z * p_r * 0.7f), p_r, p_r * 1.7f);
		if (in_seed) {
			return;
		}
		Leaf fl;
		fl.shape = LEAF_LINEAR;
		fl.length = p_r * 1.5f;
		fl.width = 0.0015f;
		fl.fold = 0.0f;
		fl.bend = -0.15f;
		fl.segments = 2;
		const Basis f = p_top.basis;
		for (int n = 0; n < 24; n++) {
			const float uu = Math::sqrt((n + 0.5f) / 24.0f);
			const float a = n * GOLDEN_ANGLE;
			const Vector3 radial = f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a);
			const Vector3 d = (z + radial * uu * 0.9f).normalized();
			_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, z), p_top.origin + z * p_r * 0.85f + radial * p_r * uu * 0.55f), fl, 1.0f);
		}
	};
	const int stems = int(_rand(1.0f, 3.5f));
	for (int s = 0; s < stems; s++) {
		float dead = 0.0f;
		const Bloom bloom = _bloom(mixed_seed, nullptr, &dead);
		if (bloom == BLOOM_NONE) {
			continue; // Leaves only: before the stems bolt, or after they fall.
		}
		const Wither wither(this, dead);
		in_seed = bloom == BLOOM_SEED;
		const float draw_1 = _rand(1.38f, 1.55f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float len = _rand(0.35f, 0.75f);
		const float bend = _rand(-0.15f, 0.15f);
		const LocalVector<Transform3D> frames = _stem_frames(base, len, bend, 10);
		const Transform3D top = _add_stem(base, len, 0.0028f, 0.0018f, bend, 10, 0.0f);
		const int leaves = int(_rand(4.0f, 8.0f));
		for (int k = 0; k < leaves; k++) {
			const float u = 0.12f + 0.62f * float(k) / leaves;
			const Transform3D at = _frame_at(frames, u);
			const float a = spin + k * GOLDEN_ANGLE;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			Leaf l;
			l.shape = LEAF_LANCEOLATE;
			l.length = _rand(0.04f, 0.07f) * (1.0f - 0.5f * u);
			l.width = l.length * 0.2f;
			l.fold = 0.2f;
			l.bend = 0.4f;
			l.segments = 5;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial + at.basis.get_column(2) * 0.8f).normalized(), at.basis.get_column(2)), at.origin), l, u);
		}
		add_head(top, _rand(0.0065f, 0.009f));
		const int branches = int(_rand(1.0f, 4.0f));
		for (int b = 0; b < branches; b++) {
			Transform3D at = _frame_at(frames, _rand(0.55f, 0.85f));
			const float a = _rand(0.0f, Math::TAU);
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			at.basis = organ_frame(at.basis.get_column(2) + radial * 0.7f, Vector3(0, 1, 0));
			const Transform3D t2 = _add_stem(at, _rand(0.06f, 0.18f), 0.0016f, 0.0013f, -0.35f, 4, 0.7f);
			add_head(t2, _rand(0.005f, 0.0075f));
		}
	}
}

// Field scabious (Knautia arvensis): hairy, few-branched stems with pairs of deeply lobed
// leaves, and flat lilac heads whose outer florets are larger, a pincushion with a frill; in seed
// a bristly ball.
void PlantGenerator::_build_scabious() {
	const bool mixed_seed = rng.randf() < 0.25f; // Without a season: a quarter of the plants in seed.
	bool in_seed = mixed_seed;
	const int basal = int(_rand(4.0f, 8.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		const float u = float(i) / basal;
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = _rand(0.1f, 0.18f);
		l.width = l.length * 0.28f;
		l.petiole = 0.25f;
		l.lobes = i % 3 == 0 ? 0 : 4;
		l.lobe_depth = 0.55f;
		l.fold = 0.2f;
		l.bend = _rand(0.4f, 0.9f);
		l.segments = 10;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, Math::lerp(0.25f, 0.65f, u)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), l, 0.0f, Math::lerp(0.8f, 1.0f, 1.0f - u));
	}
	auto add_head = [&](const Transform3D &p_top, float p_r) {
		const Transform3D up(organ_frame(p_top.basis.get_column(2).lerp(Vector3(0, 1, 0), 0.3f).normalized(), Vector3(1, 0, 0)), p_top.origin);
		if (in_seed) {
			_add_head(SURFACE_CENTRE, Transform3D(up.basis, up.origin - up.basis.get_column(2) * p_r * 0.45f), p_r * 0.55f, p_r * 1.1f);
			return;
		}
		Leaf ray;
		ray.shape = LEAF_ROUND;
		ray.length = p_r * 0.75f;
		ray.width = p_r * 0.6f;
		ray.fold = 0.15f;
		ray.bend = 0.2f;
		ray.lobes = 2;
		ray.lobe_depth = 0.3f;
		ray.segments = 3;
		_add_ray_flower(up, p_r * 0.55f, int(_rand(10.0f, 14.0f)), ray);
		Leaf fl;
		fl.shape = LEAF_ROUND;
		fl.length = p_r * 0.3f;
		fl.width = p_r * 0.25f;
		fl.fold = 0.2f;
		fl.bend = 0.0f;
		fl.segments = 2;
		_add_vogel_head(Transform3D(up.basis, up.origin + up.basis.get_column(2) * p_r * 0.15f), p_r * 1.4f, 30, fl);
	};
	const int stems = int(_rand(1.0f, 3.0f));
	for (int s = 0; s < stems; s++) {
		float dead = 0.0f;
		const Bloom bloom = _bloom(mixed_seed, nullptr, &dead);
		if (bloom == BLOOM_NONE) {
			continue; // Leaves only: before the stems bolt, or after they fall.
		}
		const Wither wither(this, dead);
		in_seed = bloom == BLOOM_SEED;
		const float draw_1 = _rand(1.35f, 1.52f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float len = _rand(0.4f, 0.85f);
		const float bend = _rand(-0.2f, 0.2f);
		const LocalVector<Transform3D> frames = _stem_frames(base, len, bend, 10);
		const Transform3D top = _add_stem(base, len, 0.0024f, 0.0015f, bend, 10, 0.0f);
		for (int k = 0; k < 2; k++) {
			const Transform3D at = _frame_at(frames, 0.25f + 0.2f * k);
			for (int side = -1; side <= 1; side += 2) {
				Leaf l;
				l.shape = LEAF_LANCEOLATE;
				l.length = _rand(0.05f, 0.08f) * (1.0f - 0.3f * k);
				l.width = l.length * 0.3f;
				l.lobes = 4;
				l.lobe_depth = 0.65f;
				l.fold = 0.2f;
				l.bend = 0.4f;
				l.segments = 6;
				const Vector3 out = at.basis.get_column(k % 2 == 0 ? 0 : 1) * float(side);
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((out + at.basis.get_column(2) * 0.6f).normalized(), at.basis.get_column(2)), at.origin), l, 0.3f + 0.2f * k);
			}
		}
		add_head(top, _rand(0.017f, 0.021f));
		const int branches = int(_rand(0.0f, 2.99f));
		for (int b = 0; b < branches; b++) {
			Transform3D at = _frame_at(frames, _rand(0.5f, 0.7f));
			const float a = _rand(0.0f, Math::TAU);
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			at.basis = organ_frame(at.basis.get_column(2) + radial * 0.5f, Vector3(0, 1, 0));
			const Transform3D t2 = _add_stem(at, _rand(0.12f, 0.25f), 0.0014f, 0.0011f, -0.25f, 5, 0.6f);
			add_head(t2, _rand(0.014f, 0.018f));
		}
	}
}

// Wild carrot (Daucus carota): finely divided leaves, ridged stems and a compound umbel, rays
// each ending in a small umbel of white florets, one dark floret at the centre, a ruff of
// divided bracts under it; in fruit the rays curl inwards into a hollow "bird's nest".
void PlantGenerator::_build_wild_carrot() {
	const bool mixed_seed = rng.randf() < 0.25f; // Without a season: a quarter of the plants in seed.
	bool in_seed = mixed_seed;
	auto feather = [&](const Transform3D &p_base, float p_length, float p_wind, float p_droop) {
		const int segs = 6;
		const LocalVector<Transform3D> fr = _stem_frames(p_base, p_length, p_droop, segs);
		(void)_add_stem(p_base, p_length, 0.0012f, 0.0005f, p_droop, segs, p_wind);
		const int pinnae = int(p_length / 0.012f);
		for (int k = 0; k < pinnae; k++) {
			const float s = 0.15f + 0.83f * float(k) / MAX(pinnae - 1, 1);
			const Transform3D at = _frame_at(fr, s);
			const float side = (k % 2 == 0) ? 1.0f : -1.0f;
			Leaf l;
			l.shape = LEAF_LANCEOLATE;
			l.length = p_length * 0.28f * Math::sin(Math::PI * MIN(s * 1.05f, 1.0f)) + 0.006f;
			l.width = l.length * 0.45f;
			l.lobes = 4;
			l.lobe_depth = 0.7f;
			l.fold = 0.1f;
			l.bend = 0.3f;
			l.segments = 4;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((at.basis.get_column(0) * side + at.basis.get_column(2) * 0.6f).normalized(), at.basis.get_column(1)), at.origin), l, Math::lerp(p_wind, 1.0f, s));
		}
	};
	const int basal = int(_rand(4.0f, 8.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		const float u = float(i) / basal;
		const float draw_1 = _rand(0.4f, 0.8f);
		const float draw_2 = _rand(0.1f, 0.18f);
		feather(Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, Math::lerp(0.35f, 0.85f, u)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), draw_2, 0.0f, draw_1);
	}
	// Seeds: the white florets' place, browned through the vertex colour.
	const Color seed_tint(0.42f, 0.38f, 0.26f);
	auto umbel = [&](const Transform3D &p_top, float p_radius, bool p_centre) {
		const Vector3 z(0, 1, 0);
		const Basis f = organ_frame(z, Vector3(1, 0, 0));
		const Vector3 c = p_top.origin;
		// Ruff of divided bracts, pointing out and down.
		Leaf br;
		br.shape = LEAF_LINEAR;
		br.length = p_radius * 0.7f;
		br.width = 0.0025f;
		br.lobes = 2;
		br.lobe_depth = 0.6f;
		br.bend = 0.6f;
		br.segments = 3;
		for (int k = 0; k < 8; k++) {
			const float a = k * Math::TAU / 8.0f + _rand(-0.2f, 0.2f);
			const Vector3 radial = f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a);
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial - z * 0.3f).normalized(), z), c), br, 0.8f);
		}
		Leaf fl;
		fl.shape = LEAF_ROUND;
		fl.length = 0.0016f;
		fl.width = 0.0018f;
		fl.fold = 0.1f;
		fl.bend = 0.1f;
		fl.segments = 2;
		const int rays = int(_rand(18.0f, 32.0f));
		for (int r = 0; r < rays; r++) {
			const float u = Math::sqrt((r + 0.5f) / rays);
			const float a = r * GOLDEN_ANGLE;
			const Vector3 radial = f.get_column(0) * Math::cos(a) + f.get_column(1) * Math::sin(a);
			// In flower a flat, slightly domed plate; in fruit the outer rays curl up and in.
			const Vector3 tip = in_seed
					? c + radial * p_radius * (0.25f + 0.25f * u) + z * p_radius * (0.35f + 0.55f * u)
					: c + radial * p_radius * u + z * p_radius * (0.45f - 0.2f * u * u);
			const Vector3 d = tip - c;
			const Transform3D ray_base(organ_frame(d, Vector3(1, 0, 0)), c);
			(void)_add_stem(ray_base, d.length(), 0.0005f, 0.0004f, in_seed ? 0.4f * u : 0.0f, in_seed ? 2 : 1, 0.85f);
			// The umbellet: a little cluster of florets facing up.
			const int florets = 7;
			const float ur = p_radius * 0.13f;
			for (int k = 0; k < florets; k++) {
				const float uk = Math::sqrt((k + 0.5f) / florets);
				const float ak = k * GOLDEN_ANGLE + a;
				const Vector3 rk = f.get_column(0) * Math::cos(ak) + f.get_column(1) * Math::sin(ak);
				const Vector3 at = tip + rk * ur * uk + z * 0.002f * (1.0f - uk);
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame((z + rk * 0.4f).normalized(), rk), at), fl, 1.0f, 1.0f, in_seed ? seed_tint : Color(1, 1, 1));
			}
		}
		if (p_centre && !in_seed) {
			_add_head(SURFACE_CENTRE, Transform3D(f, c + z * p_radius * 0.45f), 0.0016f, 0.0014f);
		}
	};
	const int stems = int(_rand(1.0f, 2.99f));
	for (int s = 0; s < stems; s++) {
		float dead = 0.0f;
		const Bloom bloom = _bloom(mixed_seed, nullptr, &dead);
		if (bloom == BLOOM_NONE) {
			continue; // Leaves only: before the stems bolt, or after they fall.
		}
		const Wither wither(this, dead);
		in_seed = bloom == BLOOM_SEED;
		const float draw_3 = _rand(1.4f, 1.55f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_4, draw_3);
		const float len = _rand(0.4f, 0.9f);
		const float bend = _rand(-0.12f, 0.12f);
		const LocalVector<Transform3D> frames = _stem_frames(base, len, bend, 10);
		const Transform3D top = _add_stem(base, len, 0.0032f, 0.0018f, bend, 10, 0.0f);
		for (int k = 0; k < 3; k++) {
			const Transform3D at = _frame_at(frames, 0.2f + 0.2f * k);
			const float a = spin + k * GOLDEN_ANGLE;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			feather(Transform3D(organ_frame((radial + at.basis.get_column(2) * 0.7f).normalized(), at.basis.get_column(2)), at.origin), _rand(0.04f, 0.08f) * (1.0f - 0.25f * k), 0.3f + 0.15f * k, 0.3f);
		}
		const float draw_5 = rng.randf();
		const float draw_6 = _rand(0.022f, 0.035f);
		umbel(top, draw_6, draw_5 < 0.6f);
		const int branches = int(_rand(0.0f, 2.99f));
		for (int b = 0; b < branches; b++) {
			Transform3D at = _frame_at(frames, _rand(0.6f, 0.82f));
			const float a = _rand(0.0f, Math::TAU);
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			at.basis = organ_frame(at.basis.get_column(2) + radial * 0.55f, Vector3(0, 1, 0));
			const Transform3D t2 = _add_stem(at, _rand(0.1f, 0.22f), 0.0018f, 0.0013f, -0.3f, 5, 0.6f);
			umbel(t2, _rand(0.014f, 0.024f), false);
		}
	}
}

// Common sorrel (Rumex acetosa): arrow-shaped leaves on long stalks, a slender stem and a narrow
// branched panicle of tiny whorled flowers that turn red, then rust-brown in seed.
void PlantGenerator::_build_sorrel() {
	const bool mixed_seed = rng.randf() < 0.25f; // Without a season: a quarter of the plants in seed.
	bool in_seed = mixed_seed;
	const int basal = int(_rand(4.0f, 8.0f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < basal; i++) {
		const float u = float(i) / basal;
		Leaf l;
		l.shape = LEAF_LANCEOLATE;
		l.length = _rand(0.07f, 0.12f);
		l.width = l.length * 0.36f;
		l.petiole = 0.4f;
		l.fold = 0.15f;
		l.bend = _rand(0.3f, 0.7f);
		l.segments = 8;
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, Math::lerp(0.5f, 0.9f, u)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0)), l, 0.0f, Math::lerp(0.8f, 1.0f, 1.0f - u));
	}
	Leaf fl;
	fl.shape = LEAF_ROUND;
	fl.length = 0.003f;
	fl.width = 0.003f;
	fl.fold = 0.3f;
	fl.bend = 0.0f;
	fl.segments = 2;
	// Loose whorls of drooping flowers on short stalks (Rumex acetosa: whorls of 2 to 8, tepals green
	// flushed red, the fruiting valves rusty), not even rungs: spacing, count, size, droop and colour
	// all vary, so a spike reads as a soft rusty haze from a few metres (a regular ladder of flat
	// petals read as red barcode bars, docs 20 Nov).
	auto whorls = [&](const LocalVector<Transform3D> &p_fr, float p_from, float p_to, float p_wind) {
		const int n = int((p_to - p_from) * 26.0f) + 2;
		for (int k = 0; k < n; k++) {
			const float s = CLAMP(Math::lerp(p_from, p_to, (float(k) + _rand(-0.4f, 0.4f)) / (n - 1)), p_from, p_to);
			const Transform3D at = _frame_at(p_fr, s);
			const float a0 = _rand(0.0f, Math::TAU);
			const int m = int(_rand(2.0f, 6.99f) * Math::lerp(1.0f, 0.6f, (s - p_from) / MAX(p_to - p_from, 0.01f)));
			for (int j = 0; j < MAX(m, 2); j++) {
				const float a = a0 + j * Math::TAU / MAX(m, 2) + _rand(-0.5f, 0.5f);
				const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
				const float draw_1 = _rand(0.3f, 1.2f);
				const float draw_2 = _rand(0.4f, 1.0f);
				const Vector3 droop = (radial * draw_2 - at.basis.get_column(2) * draw_1).normalized();
				const float stalk = _rand(0.001f, 0.004f);
				Leaf f = fl;
				f.length = f.width = _rand(0.0022f, 0.0036f);
				// Green flushed red in flower, rust to brown in seed; a little of each on most spikes.
				const float r = _rand(0.0f, 1.0f);
				Color tint = in_seed ? Color(0.62f, 0.5f, 0.42f).lerp(Color(0.55f, 0.42f, 0.3f), r) : Color(1, 1, 1).lerp(Color(0.7f, 0.85f, 0.55f), r * r * 0.8f);
				const Vector3 at_o = at.origin + radial * 0.0012f + droop * stalk;
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(droop, at.basis.get_column(2)), at_o), f, p_wind, 1.0f, tint);
			}
		}
	};
	const int stems = int(_rand(1.0f, 2.99f));
	for (int s = 0; s < stems; s++) {
		float dead = 0.0f;
		const Bloom bloom = _bloom(mixed_seed, nullptr, &dead);
		if (bloom == BLOOM_NONE) {
			continue; // Leaves only: before the stems bolt, or after they fall.
		}
		const Wither wither(this, dead);
		in_seed = bloom == BLOOM_SEED;
		const float draw_3 = _rand(1.42f, 1.56f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_4, draw_3);
		const float len = _rand(0.35f, 0.8f);
		const float bend = _rand(-0.15f, 0.15f);
		const LocalVector<Transform3D> frames = _stem_frames(base, len, bend, 10);
		(void)_add_stem(base, len, 0.0024f, 0.0011f, bend, 10, 0.0f);
		for (int k = 0; k < 3; k++) {
			const Transform3D at = _frame_at(frames, 0.15f + 0.15f * k);
			const float a = spin + k * GOLDEN_ANGLE;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			Leaf l;
			l.shape = LEAF_LANCEOLATE;
			l.length = _rand(0.03f, 0.06f) * (1.0f - 0.3f * k);
			l.width = l.length * 0.3f;
			l.fold = 0.2f;
			l.bend = 0.3f;
			l.segments = 5;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial + at.basis.get_column(2) * 1.2f).normalized(), at.basis.get_column(2)), at.origin), l, 0.3f + 0.15f * k);
		}
		whorls(frames, 0.62f, 1.0f, 0.6f);
		const int branches = int(_rand(2.0f, 6.0f));
		for (int b = 0; b < branches; b++) {
			Transform3D at = _frame_at(frames, _rand(0.6f, 0.85f));
			const float a = _rand(0.0f, Math::TAU);
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			at.basis = organ_frame(at.basis.get_column(2) + radial * 0.35f, Vector3(0, 1, 0));
			const float bl = _rand(0.04f, 0.12f);
			const LocalVector<Transform3D> bf = _stem_frames(at, bl, 0.0f, 3);
			(void)_add_stem(at, bl, 0.0009f, 0.0007f, 0.0f, 3, 0.7f, SURFACE_CENTRE);
			whorls(bf, 0.2f, 1.0f, 0.85f);
		}
	}
}

// Plants between stones (docs/ideas/vegetation.md, "Plants between stones"): they root in the fine
// soil caught in the gaps of scree, river gravel and shingle and in rock cracks, where the stones
// shade the roots, hold water and keep grazing and trampling off.

// Parsley fern (Cryptogramma crispa; Page 1997): a tuft 15 to 30 cm on acid scree and block litter,
// many bright green fronds from one crown, two or three times divided like parsley; the sterile
// fronds spread, the fertile ones stand taller with narrow segments rolled over the spores. It dies
// back early in autumn and its rusty fronds stand into winter.
void PlantGenerator::_build_parsley_fern() {
	const int fronds = int(_rand(10.0f, 20.0f));
	const float spin = _rand(0.0f, Math::TAU);
	const float big = _rand(0.12f, 0.22f);
	const FrondSeason fs = _frond_season(180.0f, 300.0f, 250.0f, 300.0f);
	auto frond = [&](int p_i, float p_unfurl, float p_dead, float p_lodge) {
		const Wither wither(this, p_dead);
		const bool fertile = (p_i % 3) == 0;
		const float grow = Math::lerp(0.15f, 1.0f, p_unfurl);
		const float stipe = fertile ? 0.55f : 0.45f; // The bare stalk's share of the frond.
		const float length = big * (fertile ? 1.25f : 1.0f) * _rand(0.8f, 1.1f) * grow;
		const int segs = 10;
		// Withered fronds sag before the winter flattens them.
		const float slump = MAX(p_lodge, 0.3f * p_dead);
		const float elevation = Math::lerp(fertile ? 1.3f : _rand(0.9f, 1.2f), 0.25f, slump);
		Basis f = organ_frame(polar_dir(spin + p_i * GOLDEN_ANGLE, elevation), Vector3(0, 1, 0));
		Vector3 p(0, 0.005f, 0);
		const float arch = Math::lerp(6.0f, fertile ? 0.3f : _rand(0.5f, 0.9f), smoothstep_f(0.0f, 0.7f, p_unfurl)) + slump;
		LocalVector<Transform3D> frames;
		const Transform3D start(f, p);
		for (int k = 0; k <= segs; k++) {
			frames.push_back(Transform3D(f, p));
			if (k < segs) {
				f = Basis(f.get_column(0), arch / segs) * f;
				f.orthonormalize();
				p += f.get_column(2) * (length / segs);
			}
		}
		(void)_add_stem(start, length, 0.0014f, 0.0006f, arch, segs, 0.0f);
		// The blade: a triangle of pinnae, longest at its base, each a deeply lobed segment.
		const int pinnae = int(_rand(8.0f, 12.0f));
		const float pinna_grow = p_unfurl * Math::sqrt(p_unfurl);
		for (int k = 0; k < pinnae; k++) {
			const float u = float(k) / float(pinnae - 1);
			const float s = Math::lerp(stipe, 0.98f, u);
			const float fi = s * segs;
			const int fa = MIN(int(fi), segs - 1);
			const Transform3D fr = frames[fa].interpolate_with(frames[fa + 1], fi - fa);
			const float side = (k % 2 == 0) ? 1.0f : -1.0f;
			const float plen = length / grow * pinna_grow * 0.3f * (1.0f - 0.75f * u);
			if (plen < 0.003f) {
				continue;
			}
			const Vector3 fwd = (fr.basis.get_column(0) * side * 0.75f + fr.basis.get_column(2) * 0.65f).normalized();
			Leaf l;
			l.shape = LEAF_LANCEOLATE;
			l.length = plen;
			l.width = plen * (fertile ? 0.22f : 0.5f);
			l.fold = (fertile ? 0.5f : 0.2f) + 0.4f * p_dead;
			l.bend = 0.3f + 0.6f * p_lodge;
			l.lobes = fertile ? 0 : 4;
			l.lobe_depth = 0.6f;
			l.segments = 6;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(fwd, fr.basis.get_column(1)), fr.origin), l, s);
		}
	};
	for (int i = 0; i < fronds; i++) {
		if (fs.old_share > 0.0f && float(i) < fronds * fs.old_share + 0.5f) {
			frond(i, 1.0f, 1.0f, fs.old_lodge);
		}
		if (fs.unfurl > 0.0f) {
			frond(i, fs.unfurl, fs.dead, fs.lodge);
		}
	}
}

// Maidenhair spleenwort (Asplenium trichomanes; Page 1997): a flat rosette of narrow fronds 5 to
// 20 cm from rock cracks and wall joints, each a shiny black-brown rachis with 15 to 30 pairs of
// small, rounded-oblong pinnae. Evergreen: old fronds shed their pinnae and the bare black
// rachises stay in the tuft.
void PlantGenerator::_build_spleenwort() {
	const int fronds = int(_rand(8.0f, 18.0f));
	const float spin = _rand(0.0f, Math::TAU);
	const float big = _rand(0.07f, 0.15f);
	Leaf l;
	l.shape = LEAF_OVATE;
	l.fold = 0.15f;
	l.bend = 0.15f;
	l.segments = 3;
	for (int i = 0; i < fronds; i++) {
		const float u = float(i) / float(fronds);
		const bool old = _rand(0.0f, 1.0f) < 0.2f;
		const float length = big * _rand(0.75f, 1.1f) * (1.0f - 0.25f * u);
		const float arch = _rand(0.4f, 1.0f);
		const Transform3D base(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, _rand(0.5f, 1.0f)), Vector3(0, 1, 0)), Vector3(0, 0.003f, 0));
		const int segs = 8;
		const LocalVector<Transform3D> fr = _stem_frames(base, length, arch, segs);
		(void)_add_stem(base, length, 0.0009f, 0.0004f, arch, segs, 0.0f);
		// Old fronds keep a few withered pinnae near the tip.
		const float keep_from = old ? _rand(0.6f, 1.0f) : 0.08f;
		const Wither wither(this, old ? 0.8f : 0.0f);
		const int pairs = int(_rand(12.0f, 20.0f));
		for (int k = 0; k < pairs; k++) {
			const float s = Math::lerp(0.08f, 0.97f, (k + 0.5f) / float(pairs));
			if (s < keep_from) {
				continue;
			}
			const Transform3D at = _frame_at(fr, s);
			const float plen = MAX(length * 0.06f * (0.5f + 0.5f * Math::sin(float(Math::PI) * s)), 0.002f);
			for (int side = -1; side <= 1; side += 2) {
				const Vector3 fwd = (at.basis.get_column(0) * float(side) + at.basis.get_column(2) * 0.25f).normalized();
				l.length = plen;
				l.width = plen * 0.7f;
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(fwd, at.basis.get_column(1)), at.origin), l, s);
			}
		}
	}
}

// Biting stonecrop (Sedum acre; Stace 2019): a mat of short creeping and rising shoots 2 to 10 cm
// on shingle, sand, scree and wall tops, packed with fat, egg-shaped succulent leaves 3 to 6 mm
// (water stores for the drought between stones), and bright yellow stars of five pointed petals
// in June and July. The leaves are solid beads, so they are geometry on the stem surface.
void PlantGenerator::_build_stonecrop() {
	const int shoots = int(_rand(12.0f, 24.0f));
	const float mat = _rand(0.03f, 0.07f);
	Leaf p;
	p.shape = LEAF_LANCEOLATE;
	p.fold = 0.2f;
	p.bend = -0.1f;
	p.segments = 3;
	for (int i = 0; i < shoots; i++) {
		const float a = _rand(0.0f, Math::TAU);
		const float r = mat * Math::sqrt(_rand(0.0f, 1.0f));
		const Vector3 at(Math::cos(a) * r, 0.0f, Math::sin(a) * r);
		// Creeping from the base, then turning up (a negative bend curls towards the sky).
		const float len = _rand(0.02f, 0.06f);
		const float bend = _rand(-0.6f, -0.2f);
		const float draw_1 = _rand(0.35f, 0.9f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base(organ_frame(polar_dir(draw_2, draw_1), Vector3(0, 1, 0)), at);
		const int segs = 4;
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, segs);
		(void)_add_stem(base, len, 0.0012f, 0.001f, bend, segs, 0.0f);
		const int leaves = int(_rand(8.0f, 12.0f));
		for (int k = 0; k < leaves; k++) {
			const float s = Math::lerp(0.15f, 1.0f, float(k) / float(leaves - 1));
			const Transform3D t = _frame_at(fr, s);
			const float ang = k * GOLDEN_ANGLE;
			const Vector3 radial = t.basis.get_column(0) * Math::cos(ang) + t.basis.get_column(1) * Math::sin(ang);
			// Pressed against the shoot towards its tip (imbricate), spreading lower down.
			const Vector3 d = (radial * Math::lerp(0.9f, 0.35f, s) + t.basis.get_column(2)).normalized();
			const float sz = _rand(0.003f, 0.005f) * Math::lerp(1.0f, 0.75f, s);
			_add_head(SURFACE_STEM, Transform3D(organ_frame(d, t.basis.get_column(2)), t.origin), sz * 0.42f, sz, Color(1, 1, 1), 2, 6);
		}
		if (_rand(0.0f, 1.0f) >= 0.6f) {
			continue;
		}
		const Bloom bloom = _bloom();
		const Transform3D top = _frame_at(fr, 1.0f);
		const Vector3 face = (top.basis.get_column(2) + Vector3(0, 1, 0)).normalized();
		const Basis fb = organ_frame(face, Vector3(1, 0, 0));
		if (bloom == BLOOM_SEED) {
			_add_head(SURFACE_STEM, Transform3D(fb, top.origin), 0.002f, 0.0025f, Color(0.75f, 0.6f, 0.45f), 2, 6);
		} else if (bloom == BLOOM_FLOWER) {
			const float sz = _rand(0.005f, 0.007f);
			p.length = sz;
			p.width = sz * 0.4f;
			const float spin = _rand(0.0f, Math::TAU);
			const Vector3 o = top.origin + face * 0.002f;
			for (int k = 0; k < 5; k++) {
				const float pa = spin + k * Math::TAU / 5.0f;
				const Vector3 d = (fb.get_column(0) * Math::cos(pa) + fb.get_column(1) * Math::sin(pa) + face * 0.2f).normalized();
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, face), o), p, 1.0f);
			}
			_add_head(SURFACE_CENTRE, Transform3D(fb, o), 0.0015f, 0.0015f);
		}
	}
}

// Mossy saxifrage (Saxifraga hypnoides; Stace 2019): a loose green cushion of leafy rosettes on
// rock ledges, scree and stream gravels of the uplands, the leaves cut into three to five narrow
// pointed lobes, and from May to July white flowers of five petals 1 to 1.5 cm across, one to
// three on slender stalks 5 to 20 cm.
void PlantGenerator::_build_saxifrage() {
	const int rosettes = int(_rand(8.0f, 16.0f));
	const float cushion = _rand(0.04f, 0.08f);
	Leaf l;
	l.shape = LEAF_PALMATE;
	l.lobes = 2;
	l.lobe_depth = 0.7f;
	l.petiole = 0.3f;
	l.fold = 0.2f;
	l.bend = 0.2f;
	l.segments = 5;
	for (int i = 0; i < rosettes; i++) {
		const float a = _rand(0.0f, Math::TAU);
		const float u = Math::sqrt(_rand(0.0f, 1.0f));
		// On the cushion's dome: rosettes higher in the middle, tilted out at the rim.
		const Vector3 at(Math::cos(a) * cushion * u, cushion * 0.45f * (1.0f - u * u), Math::sin(a) * cushion * u);
		const Vector3 up = Vector3(Math::cos(a) * u * 0.8f, 1.0f, Math::sin(a) * u * 0.8f).normalized();
		const Vector3 foot(at.x * 0.6f, 0.0f, at.z * 0.6f);
		const Vector3 rise = at - foot;
		if (rise.length() > 0.005f) {
			(void)_add_stem(Transform3D(organ_frame(rise, Vector3(1, 0, 0)), foot), rise.length(), 0.0012f, 0.001f, 0.0f, 2, 0.0f);
		}
		const Basis nb = organ_frame(up, Vector3(1, 0, 0));
		const int leaves = int(_rand(6.0f, 10.0f));
		const float spin = _rand(0.0f, Math::TAU);
		for (int k = 0; k < leaves; k++) {
			const float b = spin + k * GOLDEN_ANGLE;
			const float inner = float(k) / float(leaves); // Later leaves inner: smaller and more upright.
			const Vector3 radial = nb.get_column(0) * Math::cos(b) + nb.get_column(1) * Math::sin(b);
			const Vector3 d = (radial * Math::lerp(1.0f, 0.5f, inner) + up * Math::lerp(0.35f, 1.0f, inner)).normalized();
			l.length = _rand(0.008f, 0.014f) * Math::lerp(1.0f, 0.6f, inner);
			l.width = l.length * 0.8f;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, up), at), l, 0.3f);
		}
	}
	plant_height = MAX(plant_height, cushion * 0.6f);
	Leaf p;
	p.shape = LEAF_SPATULATE;
	p.fold = 0.1f;
	p.bend = -0.2f;
	p.segments = 3;
	const int stalks = int(_rand(0.0f, 5.0f));
	for (int i = 0; i < stalks; i++) {
		const Bloom bloom = _bloom();
		if (bloom == BLOOM_NONE) {
			continue;
		}
		const float a = _rand(0.0f, Math::TAU);
		const float r = cushion * _rand(0.0f, 0.6f);
		const Transform3D base(organ_frame(polar_dir(a, _rand(1.25f, 1.5f)), Vector3(0, 1, 0)), Vector3(Math::cos(a) * r, cushion * 0.3f, Math::sin(a) * r));
		const float draw_1 = _rand(-0.2f, 0.3f);
		const float draw_2 = _rand(0.05f, 0.14f);
		const Transform3D top = _add_stem(base, draw_2, 0.0007f, 0.0005f, draw_1, 6, 0.0f);
		const int heads = int(_rand(1.0f, 3.99f));
		for (int h = 0; h < heads; h++) {
			const float ha = _rand(0.0f, Math::TAU);
			const Vector3 lateral = top.basis.get_column(0) * Math::cos(ha) + top.basis.get_column(1) * Math::sin(ha);
			const Vector3 dir = (top.basis.get_column(2) + lateral * 0.6f).normalized();
			const Transform3D pt = _add_stem(Transform3D(organ_frame(dir, Vector3(0, 1, 0)), top.origin), _rand(0.008f, 0.015f), 0.0005f, 0.0004f, 0.4f, 3, 1.0f);
			if (bloom == BLOOM_SEED) {
				_add_head(SURFACE_STEM, pt, 0.002f, 0.004f);
				continue;
			}
			const Vector3 face = (pt.basis.get_column(2) + Vector3(0, 0.8f, 0)).normalized();
			const Basis fb = organ_frame(face, Vector3(1, 0, 0));
			const float sz = _rand(0.005f, 0.007f);
			p.length = sz;
			p.width = sz * 0.75f;
			const float spin = _rand(0.0f, Math::TAU);
			for (int k = 0; k < 5; k++) {
				const float pa = spin + k * Math::TAU / 5.0f;
				const Vector3 d = (fb.get_column(0) * Math::cos(pa) + fb.get_column(1) * Math::sin(pa) + face * 0.3f).normalized();
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, face), pt.origin), p, 1.0f);
			}
			_add_head(SURFACE_CENTRE, Transform3D(fb, pt.origin), 0.0018f, 0.002f);
		}
	}
}

// Thrift (Armeria maritima; Stace 2019): a dense cushion of narrow, grass-like leaves 2 to 15 cm on
// sea cliffs, shingle and salt marsh and on mountain scree and river gravels, with round pink heads
// 1.5 to 2.5 cm across on leafless stalks 5 to 30 cm from April to September; spent heads stand
// papery and pale brown.
void PlantGenerator::_build_thrift() {
	const int leaves = int(_rand(40.0f, 80.0f));
	const float cushion = _rand(0.025f, 0.05f);
	Leaf l;
	l.shape = LEAF_LINEAR;
	l.fold = 0.4f;
	l.segments = 5;
	for (int i = 0; i < leaves; i++) {
		const float a = _rand(0.0f, Math::TAU);
		const float u = Math::sqrt(_rand(0.0f, 1.0f));
		const Vector3 at(Math::cos(a) * cushion * u, 0.0f, Math::sin(a) * cushion * u);
		l.length = _rand(0.03f, 0.09f);
		l.width = _rand(0.0015f, 0.0025f);
		l.bend = _rand(0.6f, 1.4f);
		l.twist = _rand(-0.5f, 0.5f);
		const float elevation = Math::lerp(1.45f, 0.85f, u) + _rand(-0.15f, 0.15f);
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(a + _rand(-0.5f, 0.5f), elevation), Vector3(0, 1, 0)), at), l, 0.0f, 0.85f);
	}
	Leaf fl;
	fl.shape = LEAF_SPATULATE;
	fl.length = 0.0045f;
	fl.width = 0.003f;
	fl.fold = 0.3f;
	fl.bend = -0.3f;
	fl.segments = 2;
	const int scapes = int(_rand(1.0f, 7.0f));
	for (int i = 0; i < scapes; i++) {
		float dead = 0.0f;
		const Bloom bloom = _bloom(false, nullptr, &dead);
		if (bloom == BLOOM_NONE) {
			continue;
		}
		const float a = _rand(0.0f, Math::TAU);
		const Vector3 at(Math::cos(a) * cushion * 0.5f, 0.0f, Math::sin(a) * cushion * 0.5f);
		const float draw_1 = _rand(-0.15f, 0.25f);
		const float draw_2 = _rand(0.08f, 0.22f);
		const float draw_3 = _rand(1.3f, 1.5f);
		const Transform3D top = _add_stem(Transform3D(organ_frame(polar_dir(a, draw_3), Vector3(0, 1, 0)), at), draw_2, 0.0009f, 0.0007f, draw_1, 6, 0.0f);
		const Basis hb = top.basis.orthonormalized();
		const Wither wither(this, bloom == BLOOM_SEED ? MAX(dead, 0.8f) : 0.0f);
		// The papery involucre cupping the head, then the florets packed over it.
		_add_head(SURFACE_CENTRE, Transform3D(hb, top.origin), 0.0055f, 0.003f);
		_add_vogel_head(Transform3D(hb, top.origin + hb.get_column(2) * 0.002f), 0.022f, 40, fl);
	}
}

void PlantGenerator::_build_ivy() {
	const int runners = int(_rand(3.0f, 6.0f));
	Leaf l;
	l.shape = LEAF_PALMATE;
	l.lobes = 2;
	l.lobe_depth = 0.28f;
	l.fold = 0.1f;
	l.bend = 0.15f;
	l.segments = 7;
	Leaf petiole_leaf = l;
	for (int r = 0; r < runners; r++) {
		const float heading = _rand(0.0f, Math::TAU);
		const float draw_1 = _rand(-0.05f, 0.05f);
		const float draw_2 = _rand(-0.05f, 0.05f);
		Vector3 at(draw_2, 0.006f, draw_1);
		float dir = heading;
		const float len = _rand(0.35f, 0.7f);
		const int nodes = int(len / 0.035f);
		for (int k = 0; k < nodes; k++) {
			dir += _rand(-0.35f, 0.35f);
			const Vector3 fwd(Math::cos(dir), 0.0f, Math::sin(dir));
			const float seg = len / nodes;
			// Runners hug the ground: each segment starts low, so the pivot packing sees them as organs.
			(void)_add_stem(Transform3D(organ_frame(fwd, Vector3(0, 1, 0)), at), seg, 0.0018f, 0.0016f, 0.0f, 1, 0.0f);
			at += fwd * seg;
			// A leaf at each node on a stalk rising to the light, alternately left and right.
			const float side = (k % 2 == 0) ? 1.0f : -1.0f;
			const Vector3 out = (fwd.cross(Vector3(0, 1, 0)) * side).normalized();
			const float stalk = _rand(0.03f, 0.08f);
			const Transform3D st(organ_frame((out * 0.5f + fwd * 0.3f + Vector3(0, 1.0f, 0)).normalized(), Vector3(0, 1, 0)), at);
			const Transform3D top = _add_stem(st, stalk, 0.0009f, 0.0007f, _rand(0.6f, 1.1f), 3, 0.2f);
			petiole_leaf.length = _rand(0.045f, 0.08f);
			petiole_leaf.width = petiole_leaf.length * _rand(1.0f, 1.2f);
			const Vector3 ld = (top.basis.get_column(2) * 0.3f + out * 0.6f + fwd * 0.3f + Vector3(0, 0.1f, 0)).normalized();
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(ld, Vector3(0, 1, 0)), top.origin), petiole_leaf, 1.0f, Math::lerp(0.7f, 1.0f, rng.randf()));
			// Branches now and then.
			if (k > 1 && rng.randf() < 0.12f) {
				dir += side * 0.8f;
			}
		}
	}
}

// Heather (Calluna vulgaris): a dwarf shrub 20 to 50 cm of wiry, much-branched woody stems; the
// shoots carry tiny scale leaves pressed in four ranks and end in spikes of small pink-mauve
// bells (pine heath, acid open ground).
void PlantGenerator::_build_heather() {
	const int stems = int(_rand(8.0f, 13.0f));
	Leaf sc;
	sc.shape = LEAF_LINEAR;
	sc.width = 0.0035f; // Each card is a short leafy side shoot, its scale leaves in the texture's stripes.
	sc.fold = 0.0f;
	sc.bend = 0.0f;
	sc.segments = 1;
	Leaf bell = sc;
	bell.shape = LEAF_OVATE;
	bell.length = 0.005f;
	bell.width = 0.004f;
	bell.fold = 0.5f;
	const float flowering = rng.randf();
	// Without a season, six plants in ten in flower; with one, the plant's stage. Spent bells stay
	// on the shoots, brown, through winter.
	const Bloom bloom = (flowering < 0.6f || bloom_forcing >= 0.0f) ? _bloom() : BLOOM_NONE;
	const Color bell_tint = bloom == BLOOM_SEED ? Color(0.62f, 0.45f, 0.38f) : Color(1, 1, 1);
	auto shoot = [&](const Transform3D &p_base, float p_len, float p_r, float p_wind) -> void {
		const float bend = _rand(-0.3f, 0.3f);
		const LocalVector<Transform3D> fr = _stem_frames(p_base, p_len, bend, 3);
		(void)_add_stem(p_base, p_len, p_r, p_r * 0.5f, bend, 3, p_wind);
		const int scales = int(p_len / 0.0055f);
		const float spike = bloom != BLOOM_NONE ? 0.35f : 0.0f; // Top share of the shoot in flower.
		for (int k = 0; k < scales; k++) {
			const float s = 0.1f + 0.9f * float(k) / MAX(scales - 1, 1);
			const Transform3D at = _frame_at(fr, s);
			const float a = k * Math::PI * 0.5f + (k / 4) * 0.4f;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			if (s > 1.0f - spike) {
				const Vector3 d = (radial - at.basis.get_column(2) * 0.3f).normalized();
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, at.basis.get_column(2)), at.origin), bell, Math::lerp(p_wind, 1.0f, s), 1.0f, bell_tint);
			} else {
				sc.length = _rand(0.008f, 0.014f);
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial * 0.7f + at.basis.get_column(2)).normalized(), Vector3(0, 1, 0)), at.origin), sc, Math::lerp(p_wind, 1.0f, s));
			}
		}
	};
	for (int i = 0; i < stems; i++) {
		const float draw_1 = _rand(0.8f, 1.35f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.05f, 0.05f);
		const float draw_4 = _rand(-0.05f, 0.05f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.1f, 0.24f);
		const float bend = _rand(-0.5f, 0.0f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 4);
		(void)_add_stem(base, len, 0.002f, 0.0012f, bend, 4, 0.0f);
		const int subs = int(_rand(7.0f, 12.0f));
		for (int k = 0; k < subs; k++) {
			Transform3D at = _frame_at(fr, _rand(0.4f, 1.0f));
			const float a = _rand(0.0f, Math::TAU);
			at.basis = organ_frame(at.basis.get_column(2) * 0.8f + Vector3(Math::cos(a), 0.7f, Math::sin(a)) * 0.6f, Vector3(0, 1, 0));
			shoot(at, _rand(0.04f, 0.09f), 0.0009f, 0.4f);
		}
	}
}

// Wetland species (docs/ideas/plant-generator.md, "Wetland species").

// Common reed (Phragmites australis): a clonal stand of tall hollow culms from creeping rhizomes;
// flat grey-green leaves set alternately in two ranks up the culm, leaning out and drooping at
// the tip; a large soft plume of purplish-brown spikelets nodding to one side.
// Chinese silver grass (Miscanthus sinensis): a clump of leafy culms, each with one blade a node on alternate sides, held
// out and arching over. Measured on 138 wild south-west Chinese genotypes in a common garden (Front. Plant Sci. 7:802,
// 2016, Table 2): 29 to 43 tillers a plant (4 to 138), height 1.9 to 2.1 m (1.1 to 3.3), main tiller 5.4 to 5.8 mm
// across, 10.5 to 12.3 internodes; the longest blade 78 to 82 cm by 1.6 to 1.8 cm, the flag blade 32 to 35 cm by 0.9 to
// 1.0 cm. The clump's width is not measured: the culms come up from about 0.5 m across (drawn). The plumes (August to
// October) are not built: in leaf only.
void PlantGenerator::_build_silver_grass() {
	const int culms = int(_rand(20.0f, 45.99f));
	for (int c = 0; c < culms; c++) {
		const Vector2 off = Vector2(_rand(0.0f, 0.25f), 0.0f).rotated(_rand(0.0f, Math::TAU));
		const float out_t = CLAMP(off.length() / 0.25f, 0.0f, 1.0f);
		const float az = off.length_squared() > 1e-6f ? Math::atan2(off.y, off.x) : _rand(0.0f, Math::TAU);
		// Outer culms lean out further and arch over more (as in the reed's clump).
		const float draw_1 = _rand(1.2f, 1.35f);
		const float draw_2 = _rand(1.45f, 1.55f);
		const float draw_3 = _rand(-0.4f, 0.4f);
		Transform3D base = stem_base(az + draw_3, Math::lerp(draw_2, draw_1, out_t));
		base.origin = Vector3(off.x, 0.0f, off.y);
		const float len = _rand(1.1f, 2.4f) * (1.0f - 0.15f * out_t); // In leaf: the culm under its plume.
		const float bend = _rand(0.1f, 0.25f) + 0.2f * out_t;
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 14);
		(void)_add_stem(base, len, 0.0029f, 0.0012f, bend, 14, 0.0f);
		const int nodes = int(_rand(10.0f, 13.0f));
		const float side0 = _rand(0.0f, Math::TAU);
		for (int k = 0; k < nodes; k++) {
			const float u = Math::lerp(0.08f, 0.92f, (k + _rand(0.0f, 0.6f)) / nodes);
			const Transform3D at = _frame_at(fr, u);
			const float laz = side0 + (k % 2) * Math::PI + _rand(-0.3f, 0.3f);
			const Vector3 out(Math::cos(laz), 0.0f, Math::sin(laz));
			const Vector3 d = (at.basis.get_column(2) * _rand(0.9f, 1.4f) + out).normalized();
			// The longest blades a third of the way up, the flag blade at the top a little over 40% of them.
			const float peak = 1.0f - Math::abs(u - 0.35f) / 0.65f;
			Leaf l;
			l.shape = LEAF_LINEAR;
			l.length = _rand(0.7f, 0.85f) * Math::lerp(0.42f, 1.0f, CLAMP(peak, 0.0f, 1.0f));
			l.width = _rand(0.016f, 0.019f) * Math::lerp(0.55f, 1.0f, CLAMP(peak, 0.0f, 1.0f));
			l.fold = 0.25f;
			l.bend = _rand(1.6f, 2.4f);
			l.twist = _rand(-0.6f, 0.6f);
			l.segments = 10;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), l, u * 0.9f, 0.9f);
		}
	}
}

// Mugwort (Artemisia vulgaris; A. indica in East Asia): a few clonal stems with alternate, pinnately cut leaves,
// largest low down and reduced to small entire ones up the stem. Flora of North America (via OregonFlora): stems
// (40-)60-190 cm, blades (2-)3-10(-12) by 1.8-8 cm, lobes to 20 mm wide. Ramets 30 to 55 a square metre (Barney et
// al. 2005, J. Appl. Ecol. 42:567): two to four in a plant's 0.15 m. Not found, drawn: stem thickness, leaves per
// stem (one every 3 to 4 cm), lobe counts, the leafy side shoots up top. The flower heads are not built yet.
void PlantGenerator::_build_mugwort() {
	const int stems = int(_rand(2.0f, 4.99f));
	for (int s = 0; s < stems; s++) {
		const float draw_1 = _rand(1.42f, 1.56f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.15f, 0.15f);
		const float draw_4 = _rand(-0.15f, 0.15f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.6f, 1.9f);
		const float bend = _rand(-0.15f, 0.15f);
		const LocalVector<Transform3D> frames = _stem_frames(base, len, bend, 12);
		(void)_add_stem(base, len, 0.0035f, 0.0012f, bend, 12, 0.0f);
		const int leaves = int(len / _rand(0.03f, 0.04f)); // A leaf every 3 to 4 cm (drawn).
		const float spin = _rand(0.0f, Math::TAU);
		for (int k = 0; k < leaves; k++) {
			const float u = Math::lerp(0.12f, 0.97f, (k + _rand(0.0f, 0.5f)) / leaves);
			const Transform3D at = _frame_at(frames, u);
			const float a = spin + k * GOLDEN_ANGLE;
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			const Vector3 fwd = (radial + at.basis.get_column(2) * _rand(0.25f, 0.6f)).normalized();
			const bool entire = u > 0.75f; // Reduced and entire up the stem.
			Leaf l;
			l.shape = entire ? LEAF_LANCEOLATE : LEAF_OVATE;
			l.length = Math::lerp(_rand(0.07f, 0.11f), 0.03f, u * u);
			l.width = l.length * (entire ? _rand(0.2f, 0.3f) : _rand(0.6f, 0.8f));
			l.petiole = entire ? 0.0f : 0.12f;
			l.lobes = entire ? 0 : int(_rand(2.0f, 4.99f));
			l.lobe_depth = entire ? 0.0f : _rand(0.55f, 0.75f);
			l.fold = 0.25f;
			l.bend = _rand(0.4f, 0.9f);
			l.twist = _rand(-0.3f, 0.3f);
			l.segments = 10;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(fwd, at.basis.get_column(2)), at.origin), l, u * 0.85f, Math::lerp(0.75f, 1.0f, u));
			if (u > 0.5f && rng.randf() < 0.5f) {
				// A leafy side shoot from the axil in the upper half, where the panicle branches (drawn).
				const Transform3D sb(organ_frame((radial + at.basis.get_column(2) * 1.2f).normalized(), Vector3(0, 1, 0)), at.origin);
				const float slen = len * _rand(0.08f, 0.16f) * (1.2f - u);
				const LocalVector<Transform3D> sf = _stem_frames(sb, slen, 0.2f, 4);
				(void)_add_stem(sb, slen, 0.0012f, 0.0006f, 0.2f, 4, u * 0.85f);
				const int sl = int(_rand(3.0f, 6.99f));
				for (int j = 0; j < sl; j++) {
					const float v = (j + 0.5f) / sl;
					const Transform3D sat = _frame_at(sf, v);
					const float sa = spin + (k + j) * GOLDEN_ANGLE;
					const Vector3 sr = sat.basis.get_column(0) * Math::cos(sa) + sat.basis.get_column(1) * Math::sin(sa);
					Leaf ll;
					ll.shape = LEAF_LANCEOLATE;
					ll.length = _rand(0.02f, 0.035f);
					ll.width = ll.length * _rand(0.2f, 0.3f);
					ll.bend = _rand(0.3f, 0.7f);
					ll.segments = 6;
					_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((sr + sat.basis.get_column(2) * 0.5f).normalized(), sat.basis.get_column(2)), sat.origin), ll, u * 0.9f, 1.0f);
				}
			}
		}
	}
}

// Field horsetail (Equisetum arvense), the green sterile shoots of summer: a ribbed stem with a whorl of thin,
// simple branches at each node, longest low down. British pteridophytes (DELTA): 20-80 cm, 3-5 mm, branches
// "about ten or twelve" a whorl, "spreading to drooping"; Malekpour Irde-Mousa 2021: 15.8-39.7 cm, 1.13-1.82 mm,
// 11.5-18.9 nodes. Shoots 180 to 280 a square metre in fields (Pratt et al. 2024, Weed Technol.). Not found,
// drawn: branch length (the first branch internode at least the sheath's 3-8 mm), angle, bare lower nodes.
void PlantGenerator::_build_horsetail() {
	const int shoots = int(_rand(1.0f, 3.99f));
	for (int s = 0; s < shoots; s++) {
		const float draw_1 = _rand(1.48f, 1.57f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.06f, 0.06f);
		const float draw_4 = _rand(-0.06f, 0.06f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.15f, 0.6f);
		const float r0 = _rand(0.00055f, 0.0015f);
		const float bend = _rand(-0.1f, 0.1f);
		const LocalVector<Transform3D> frames = _stem_frames(base, len, bend, 10);
		(void)_add_stem(base, len, r0, r0 * 0.4f, bend, 10, 0.0f);
		const int nodes = int(_rand(11.5f, 18.99f));
		const int bare = int(_rand(2.0f, 3.99f));
		for (int k = bare; k < nodes; k++) {
			const float u = float(k) / nodes;
			const Transform3D at = _frame_at(frames, u);
			const int branches = int(_rand(10.0f, 12.99f));
			const float spin = _rand(0.0f, Math::TAU);
			// Longest a third of the way up the branched part, short at the top: the shoot's spire.
			const float t = float(k - bare) / MAX(nodes - bare, 1);
			const float blen = len * _rand(0.25f, 0.32f) * (1.0f - 0.85f * t) * Math::lerp(0.8f, 1.0f, MIN(t * 3.0f, 1.0f));
			for (int b = 0; b < branches; b++) {
				const float a = spin + b * Math::TAU / branches + _rand(-0.15f, 0.15f);
				const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
				// Spreading to drooping: from a little above level to well below it.
				const float rise = _rand(-0.35f, 0.25f);
				const Vector3 dir = (radial + Vector3(0, Math::tan(rise), 0)).normalized();
				const Transform3D bb(organ_frame(dir, Vector3(0, 1, 0)), at.origin);
				const float draw_5 = _rand(0.2f, 0.5f);
				const float draw_6 = _rand(0.85f, 1.1f);
				(void)_add_stem(bb, blen * draw_6, 0.0005f, 0.0003f, draw_5, 3, u);
			}
		}
	}
}

// A small open flower: p_petals petals round the tip of p_top's stalk, cupped by p_cup, with a small centre.
void PlantGenerator::_add_star_flower(const Transform3D &p_top, int p_petals, float p_length, float p_width, float p_wind, float p_cup) {
	const Vector3 ax = p_top.basis.get_column(2);
	const float spin = _rand(0.0f, Math::TAU);
	Leaf p;
	p.shape = LEAF_SPATULATE;
	p.length = p_length;
	p.width = p_width;
	p.fold = 0.15f;
	p.bend = -0.2f;
	p.segments = 3;
	for (int k = 0; k < p_petals; k++) {
		const float a = spin + k * Math::TAU / p_petals;
		const Vector3 d = (ax * p_cup + p_top.basis.get_column(0) * Math::cos(a) + p_top.basis.get_column(1) * Math::sin(a)).normalized();
		_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, ax), p_top.origin), p, p_wind);
	}
	_add_head(SURFACE_CENTRE, p_top, p_length * 0.25f, p_length * 0.2f, Color(1, 1, 1), 2, 6);
}

// Creeping jenny's lawn cousin (Lysimachia japonica). Flora of China: stems prostrate to decumbent, 7-15(-30) cm,
// usually branched from the base; leaves opposite, blade broadly ovate to suborbicular, 1-2.5 x 0.7-2 cm, petiole
// 2-5(-10) mm; flowers solitary, axillary, corolla yellow, 5-8 mm across (March, April). Internodes 2-5 cm (Flora
// Reipublicae Popularis Sinicae). Not found, drawn: the number of stems (3 to 6).
void PlantGenerator::_build_loosestrife() {
	const int stems = int(_rand(3.0f, 6.99f));
	const float spin0 = _rand(0.0f, Math::TAU);
	for (int s = 0; s < stems; s++) {
		const float draw_1 = _rand(0.12f, 0.45f);
		const float draw_2 = _rand(-0.3f, 0.3f);
		const Transform3D base = stem_base(spin0 + s * Math::TAU / stems + draw_2, draw_1);
		const float draw_3 = _rand(0.07f, 0.15f);
		const float draw_4 = rng.randf();
		const float len = draw_3 * (draw_4 < 0.15f ? 2.0f : 1.0f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, 0.05f, 6);
		(void)_add_stem(base, len, 0.0011f, 0.0008f, 0.05f, 6, 0.0f);
		const int nodes = MAX(2, int(len / _rand(0.02f, 0.05f)));
		for (int k = 0; k < nodes; k++) {
			const float u = (k + 0.8f) / nodes;
			const Transform3D at = _frame_at(fr, MIN(u, 1.0f));
			for (int side = 0; side < 2; side++) {
				const Vector3 side_dir = at.basis.get_column(0) * (side ? 1.0f : -1.0f);
				const Vector3 d = (side_dir + Vector3(0, 0.35f, 0) + at.basis.get_column(2) * 0.3f).normalized();
				Leaf l;
				l.shape = LEAF_OVATE;
				l.length = _rand(0.01f, 0.025f);
				l.width = MIN(l.length * _rand(0.7f, 0.85f), 0.02f);
				l.petiole = _rand(0.12f, 0.2f);
				l.fold = 0.15f;
				l.bend = 0.3f;
				l.segments = 5;
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), l, 0.5f + 0.5f * u);
				if (rng.randf() < 0.3f && _bloom() == BLOOM_FLOWER) {
					const Transform3D ft = _add_stem(Transform3D(organ_frame((side_dir + Vector3(0, 1.2f, 0)).normalized(), Vector3(0, 1, 0)), at.origin), _rand(0.003f, 0.008f), 0.0005f, 0.0005f, 0.0f, 2, 0.8f);
					_add_star_flower(ft, 5, _rand(0.0025f, 0.004f), 0.0025f, 0.9f, 0.35f);
				}
			}
		}
	}
}

// Potentilla freyniana. Flora of China: slender or inconspicuous stolons; basal leaves 4-30 x 1-4 cm with the
// petiole, three leaflets; flowering stems slender, erect or ascending, 8-25 cm, one or two stem leaves; flowers
// 0.8-1 cm across, petals pale yellow, pedicels 1-1.5 cm, a lax many-flowered corymb (March to June); stolons
// after flowering (Hokkaido University flora pages). Leaflets 2-5 x 1-3 cm (a Korean flora blog: weaker).
void PlantGenerator::_build_cinquefoil() {
	const int leaves = int(_rand(5.0f, 11.99f));
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < leaves; i++) {
		const float t = float(i) / leaves;
		const Transform3D base = stem_base(spin + i * GOLDEN_ANGLE, _rand(0.7f, 1.2f));
		const float plen = _rand(0.03f, 0.18f) * Math::lerp(1.0f, 0.6f, t);
		const Transform3D top = _add_stem(base, plen, 0.0008f, 0.0006f, 0.3f, 4, 0.0f);
		Leaf l;
		l.shape = LEAF_OVATE;
		l.length = _rand(0.02f, 0.05f);
		l.width = l.length * _rand(0.5f, 0.6f);
		l.lobes = 6;
		l.lobe_depth = 0.12f;
		l.fold = 0.2f;
		l.bend = 0.4f;
		l.segments = 6;
		const Vector3 fwd = top.basis.get_column(2);
		const Vector3 side = fwd.cross(Vector3(0, 1, 0)).normalized();
		for (int k = -1; k <= 1; k++) {
			const Vector3 d = (fwd + side * (0.9f * k) + Vector3(0, 0.15f, 0)).normalized();
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), top.origin), l, 1.0f);
		}
	}
	const int flowering = int(_rand(0.0f, 3.99f));
	for (int f = 0; f < flowering; f++) {
		const Bloom bloom = _bloom();
		if (bloom != BLOOM_FLOWER) {
			continue;
		}
		const float draw_1 = _rand(1.0f, 1.4f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float len = _rand(0.08f, 0.25f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, 0.3f, 6);
		const Transform3D top = _add_stem(base, len, 0.001f, 0.0006f, 0.3f, 6, 0.0f);
		const int flowers = int(_rand(3.0f, 8.99f));
		for (int k = 0; k < flowers; k++) {
			const float u = Math::lerp(0.75f, 1.0f, _rand(0.0f, 1.0f));
			const Transform3D at = k == 0 ? top : _frame_at(fr, u);
			const Vector3 d = (Vector3(0, 1.0f, 0) + polar_dir(_rand(0.0f, Math::TAU), 0.0f) * 0.8f).normalized();
			const Transform3D ft = _add_stem(Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), _rand(0.01f, 0.015f), 0.0004f, 0.0004f, 0.2f, 2, 1.0f);
			_add_star_flower(ft, 5, _rand(0.004f, 0.005f), 0.0045f, 1.0f, 0.2f);
		}
	}
	const int stolons = int(_rand(0.0f, 2.99f));
	for (int k = 0; k < stolons; k++) {
		const float draw_3 = _rand(0.1f, 0.3f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		(void)_add_stem(stem_base(draw_4, 0.05f), draw_3, 0.0007f, 0.0005f, -0.05f, 6, 0.0f);
	}
}

// Paspalum thunbergii. Flora of China: culms tufted, erect, 50-100 cm; blades linear, 10-25 x 0.5-0.8 cm;
// inflorescence axis 1-9 cm, racemes 2-6, 3-10 cm; spikelets 2.5-3 mm (May to October). Not found, drawn: culms a
// tuft (4 to 10), culm thickness.
void PlantGenerator::_build_paspalum() {
	const int culms = int(_rand(4.0f, 10.99f));
	for (int c = 0; c < culms; c++) {
		const Vector2 off = Vector2(_rand(0.0f, 0.05f), 0.0f).rotated(_rand(0.0f, Math::TAU));
		const float draw_1 = _rand(1.35f, 1.55f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		base.origin = Vector3(off.x, 0.0f, off.y);
		const float len = _rand(0.5f, 1.0f);
		const float bend = _rand(0.05f, 0.2f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 10);
		const Transform3D top = _add_stem(base, len, 0.0016f, 0.0008f, bend, 10, 0.0f);
		const int blades = int(_rand(3.0f, 5.99f));
		for (int k = 0; k < blades; k++) {
			const float u = Math::lerp(0.03f, 0.6f, float(k) / blades);
			const Transform3D at = _frame_at(fr, u);
			const float a = _rand(0.0f, Math::TAU);
			const Vector3 d = (at.basis.get_column(2) * _rand(1.0f, 1.8f) + polar_dir(a, 0.0f)).normalized();
			Leaf l;
			l.shape = LEAF_LINEAR;
			l.length = _rand(0.1f, 0.25f);
			l.width = _rand(0.005f, 0.008f);
			l.fold = 0.25f;
			l.bend = _rand(0.8f, 1.6f);
			l.twist = _rand(-0.5f, 0.5f);
			l.segments = 8;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), l, u, 0.9f);
		}
		if (_bloom() != BLOOM_FLOWER) {
			continue;
		}
		// The racemes alternate up an axis 1 to 9 cm at the culm's tip, spreading.
		const float axis = _rand(0.01f, 0.09f);
		const int racemes = int(_rand(2.0f, 6.99f));
		const LocalVector<Transform3D> af = _stem_frames(top, axis, 0.0f, 3);
		(void)_add_stem(top, axis, 0.0008f, 0.0006f, 0.0f, 3, 1.0f);
		for (int r = 0; r < racemes; r++) {
			const Transform3D at = _frame_at(af, float(r) / MAX(racemes - 1, 1));
			const float a = r * Math::PI + _rand(-0.3f, 0.3f);
			const Vector3 d = (at.basis.get_column(2) * 0.8f + at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a)).normalized();
			(void)_add_stem(Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), _rand(0.03f, 0.1f), 0.0014f, 0.0012f, 0.4f, 4, 1.0f, SURFACE_CENTRE);
		}
	}
}

// Oxalis corniculata. Flora of China: stems to 50 cm but often shorter, creeping, ascending to semierect, several,
// freely rooting at nodes; petiole 1-8(-13) cm; leaflets obcordate, 0.3-1.8 x 0.4-2.3 cm; umbels (1-)1-5(-7)
// flowered, pedicel 4-15(-20) mm; petals bright yellow, 6-8 x 3-4 mm (February to October). Drawn: stems 10-30 cm.
void PlantGenerator::_build_yellow_sorrel() {
	const int stems = int(_rand(3.0f, 6.99f));
	for (int s = 0; s < stems; s++) {
		const float draw_1 = _rand(0.1f, 0.35f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float len = _rand(0.1f, 0.3f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, 0.05f, 6);
		(void)_add_stem(base, len, 0.0009f, 0.0007f, 0.05f, 6, 0.0f);
		const int nodes = int(len / _rand(0.02f, 0.035f));
		for (int k = 0; k < nodes; k++) {
			const float u = (k + 0.7f) / MAX(nodes, 1);
			const Transform3D at = _frame_at(fr, MIN(u, 1.0f));
			const float draw_3 = _rand(0.01f, 0.08f);
			const float draw_4 = _rand(0.0f, Math::TAU);
			const Transform3D top = _add_stem(Transform3D(organ_frame((Vector3(0, 1, 0) + polar_dir(draw_4, 0.0f) * 0.3f).normalized(), Vector3(0, 1, 0)), at.origin), draw_3, 0.0005f, 0.0004f, 0.15f, 3, 0.5f);
			Leaf l;
			l.shape = LEAF_SPATULATE; // Obcordate: widest at the notched tip.
			l.lobes = 1;
			l.lobe_depth = 0.25f;
			l.width = _rand(0.004f, 0.018f);
			l.length = l.width * 0.85f;
			l.fold = _rand(0.15f, 0.4f);
			l.bend = 0.3f;
			l.segments = 4;
			const float spin = _rand(0.0f, Math::TAU);
			for (int j = 0; j < 3; j++) {
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + j * Math::TAU / 3.0f, _rand(-0.25f, 0.1f)), Vector3(0, 1, 0)), top.origin), l, 1.0f);
			}
			if (rng.randf() < 0.2f && _bloom() == BLOOM_FLOWER) {
				const Transform3D ped = _add_stem(Transform3D(organ_frame(Vector3(0, 1, 0), Vector3(1, 0, 0)), at.origin), _rand(0.03f, 0.09f), 0.0004f, 0.0004f, 0.2f, 3, 0.6f);
				const int fl = int(_rand(1.0f, 5.99f));
				for (int j = 0; j < fl; j++) {
					const Vector3 d = (Vector3(0, 1, 0) + polar_dir(_rand(0.0f, Math::TAU), 0.0f) * 0.6f).normalized();
					const Transform3D ft = _add_stem(Transform3D(organ_frame(d, Vector3(0, 1, 0)), ped.origin), _rand(0.004f, 0.015f), 0.0003f, 0.0003f, 0.2f, 2, 1.0f);
					_add_star_flower(ft, 5, _rand(0.006f, 0.008f), 0.0035f, 1.0f, 0.5f);
				}
			}
		}
	}
}

// Solidago virgaurea subsp. asiatica, Jang, Yang and Oh 2012 (Korean J. Pl. Taxon. 42:40, Table 3): plant height
// 40-112 cm, stem 1.5-4.7 mm; middle stem leaves 6-13 x 1.8-5 cm on 2.2-11 cm stalks, upper ones 4-9 x 0.7-3 cm;
// 9-230 heads, 5-7 yellow rays 3.5-6 mm (August, September); grows singly or clumped. Heads 6-8 mm (Flora
// Reipublicae Popularis Sinicae, for S. decurrens).
void PlantGenerator::_build_goldenrod() {
	const int stems = int(_rand(1.0f, 3.99f));
	for (int s = 0; s < stems; s++) {
		const float draw_1 = _rand(1.45f, 1.57f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_2, draw_1);
		const float draw_3 = _rand(-0.05f, 0.05f);
		const float draw_4 = _rand(-0.05f, 0.05f);
		base.origin = Vector3(draw_4, 0.0f, draw_3);
		const float len = _rand(0.4f, 1.12f);
		const float r = _rand(0.00075f, 0.00235f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, 0.05f, 10);
		(void)_add_stem(base, len, r, r * 0.5f, 0.05f, 10, 0.0f);
		const int leaves = int(_rand(10.0f, 18.99f));
		const float spin = _rand(0.0f, Math::TAU);
		for (int k = 0; k < leaves; k++) {
			const float u = Math::lerp(0.05f, 0.72f, float(k) / leaves);
			const Transform3D at = _frame_at(fr, u);
			const Vector3 radial = polar_dir(spin + k * GOLDEN_ANGLE, 0.0f);
			const Vector3 d = (radial + at.basis.get_column(2) * _rand(0.4f, 0.8f)).normalized();
			Leaf l;
			l.shape = LEAF_LANCEOLATE;
			const bool upper = u > 0.45f;
			l.length = upper ? _rand(0.04f, 0.09f) : _rand(0.06f, 0.13f);
			l.width = upper ? _rand(0.007f, 0.03f) : _rand(0.018f, 0.05f);
			l.width = MIN(l.width, l.length * 0.45f);
			l.petiole = upper ? 0.05f : 0.3f;
			l.lobes = 5;
			l.lobe_depth = 0.06f;
			l.fold = 0.2f;
			l.bend = _rand(0.4f, 0.9f);
			l.segments = 7;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, at.basis.get_column(2)), at.origin), l, u, Math::lerp(0.75f, 1.0f, u));
		}
		if (_bloom() != BLOOM_FLOWER) {
			continue;
		}
		// The heads crowd the top quarter on short stalks.
		const int heads = int(Math::lerp(9.0f, 230.0f, Math::pow(_rand(0.0f, 1.0f), 1.6f)));
		for (int h = 0; h < heads; h++) {
			const float u = Math::lerp(0.75f, 1.0f, _rand(0.0f, 1.0f));
			const Transform3D at = _frame_at(fr, u);
			const Vector3 d = (Vector3(0, 1.0f, 0) + polar_dir(_rand(0.0f, Math::TAU), 0.0f) * 0.7f).normalized();
			const Transform3D ft = _add_stem(Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), _rand(0.005f, 0.015f), 0.0004f, 0.0004f, 0.1f, 2, u);
			const float draw_5 = _rand(0.0035f, 0.006f);
			const float draw_6 = _rand(5.0f, 7.99f);
			_add_star_flower(ft, int(draw_6), draw_5, 0.0015f, u, 0.15f);
		}
	}
}

// Lespedeza pilosa. Flora of China: stems procumbent, 60-100 cm, slender, few branches; leaves 3-foliolate, petiole
// 0.6-1.5 cm, terminal leaflet 1.5-2 x 1-1.5 cm; racemes axillary, shorter than the leaves; corolla yellowish white
// or white, standard 7-8 mm (July to September). Not found, drawn: stems a plant (2 to 4), leaf spacing.
// The paddy-levee sedge (Carex dimorpholepis, azenaruko): a tussock perennial of paddy levees and wet ground
// (botanic.jp). Flora of Pakistan (via EOL): culms 30-90 cm, sharply three-angled; leaves as long as the culm or
// longer, blades 3-6 mm wide, flat; 5 to 11 spikes, the terminal one with female flowers above the male, 4 to 10
// female spikes 25-60 mm, cylindrical and pendulous on peduncles to 50 mm; bracts far longer than the inflorescence.
// Japanese sources: culms 40-70 cm, 4 to 7 hanging spikes 3-6 cm (botanic.jp), blades 4-10 mm (Noda City). Blades as
// long as the culm or longer and a few millimetres wide cannot stand: they arch over (the bend is drawn). Not found,
// drawn: culms and blades a tussock, culm and spike thickness. In fruit by July: the spikes stay, green-brown.
void PlantGenerator::_build_nodding_sedge() {
	const int blades = int(_rand(18.0f, 36.99f)); // Drawn.
	const float spin = _rand(0.0f, Math::TAU);
	for (int i = 0; i < blades; i++) {
		Leaf l;
		l.shape = LEAF_LINEAR;
		l.length = _rand(0.4f, 0.9f);
		l.width = _rand(0.004f, 0.007f);
		l.fold = 0.5f; // Flat, a little keeled.
		l.bend = _rand(2.0f, 3.2f); // Long and narrow: arched over, the tips hanging.
		l.twist = _rand(-0.5f, 0.5f);
		l.segments = 12;
		const float draw_1 = _rand(-0.04f, 0.04f);
		const float draw_2 = _rand(-0.04f, 0.04f);
		const Vector3 at(draw_2, 0.0f, draw_1);
		_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(polar_dir(spin + i * GOLDEN_ANGLE, _rand(1.05f, 1.4f)), Vector3(0, 1, 0)), at), l, 0.0f, 0.9f);
	}
	const int culms = int(_rand(2.0f, 6.99f)); // Drawn.
	for (int c = 0; c < culms; c++) {
		const float draw_3 = _rand(1.3f, 1.5f);
		const float draw_4 = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(draw_4, draw_3);
		const float draw_5 = _rand(-0.03f, 0.03f);
		const float draw_6 = _rand(-0.03f, 0.03f);
		base.origin = Vector3(draw_6, 0.0f, draw_5);
		const float len = _rand(0.3f, 0.9f);
		const float bend = _rand(0.1f, 0.35f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 10);
		const Transform3D top = _add_stem(base, len, 0.0016f, 0.0009f, bend, 10, 0.0f);
		// The terminal spike, upright at the tip.
		_add_head(SURFACE_CENTRE, top, 0.0025f, _rand(0.025f, 0.05f));
		// The female spikes down the top third, each hanging on its peduncle, each with its long leafy bract.
		const int spikes = int(_rand(4.0f, 7.99f));
		for (int k = 0; k < spikes; k++) {
			const float u = Math::lerp(0.97f, 0.62f, (k + _rand(0.0f, 0.4f)) / spikes);
			const Transform3D at = _frame_at(fr, u);
			const float a = _rand(0.0f, Math::TAU);
			const Vector3 radial = at.basis.get_column(0) * Math::cos(a) + at.basis.get_column(1) * Math::sin(a);
			const float plen = _rand(0.01f, 0.05f);
			const Transform3D pb(organ_frame((radial + at.basis.get_column(2) * 0.6f).normalized(), Vector3(0, 1, 0)), at.origin);
			const Transform3D pt = _add_stem(pb, plen, 0.0005f, 0.0004f, 0.9f, 4, u);
			// Hanging: from the peduncle's end, down and a little out.
			const Vector3 down = (Vector3(0, -1, 0) + radial * 0.25f).normalized();
			_add_head(SURFACE_CENTRE, Transform3D(organ_frame(down, radial), pt.origin), 0.0028f, _rand(0.025f, 0.06f));
			Leaf br;
			br.shape = LEAF_LINEAR;
			br.length = _rand(0.15f, 0.35f);
			br.width = _rand(0.003f, 0.005f);
			br.fold = 0.4f;
			br.bend = _rand(1.2f, 2.2f);
			br.segments = 8;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame((radial + at.basis.get_column(2) * 1.2f).normalized(), Vector3(0, 1, 0)), at.origin), br, u, 0.95f);
		}
	}
}

void PlantGenerator::_build_bush_clover() {
	const int stems = int(_rand(2.0f, 4.99f));
	for (int s = 0; s < stems; s++) {
		const float draw_1 = _rand(0.15f, 0.4f);
		const float draw_2 = _rand(0.0f, Math::TAU);
		const Transform3D base = stem_base(draw_2, draw_1);
		const float len = _rand(0.6f, 1.0f);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, 0.12f, 10);
		(void)_add_stem(base, len, 0.0012f, 0.0007f, 0.12f, 10, 0.0f);
		const int nodes = int(len / _rand(0.03f, 0.05f));
		for (int k = 0; k < nodes; k++) {
			const float u = (k + 0.6f) / nodes;
			const Transform3D at = _frame_at(fr, u);
			const Vector3 side = at.basis.get_column(0) * ((k & 1) ? 1.0f : -1.0f);
			const Transform3D top = _add_stem(Transform3D(organ_frame((side + Vector3(0, 0.8f, 0)).normalized(), Vector3(0, 1, 0)), at.origin), _rand(0.006f, 0.015f), 0.0004f, 0.0004f, 0.1f, 2, u);
			Leaf l;
			l.shape = LEAF_OVATE;
			l.length = _rand(0.015f, 0.02f);
			l.width = _rand(0.01f, 0.015f);
			l.fold = 0.2f;
			l.bend = 0.3f;
			l.segments = 5;
			const Vector3 fwd = top.basis.get_column(2);
			const Vector3 sd = fwd.cross(Vector3(0, 1, 0)).normalized();
			for (int j = -1; j <= 1; j++) {
				Leaf lj = l;
				if (j != 0) {
					lj.length *= 0.8f;
					lj.width *= 0.8f;
				}
				const Vector3 d = (fwd * (j == 0 ? 1.0f : 0.3f) + sd * float(j) + Vector3(0, 0.25f, 0)).normalized();
				_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), top.origin), lj, u);
			}
			if (u > 0.4f && rng.randf() < 0.3f && _bloom() == BLOOM_FLOWER) {
				const Transform3D rt = _add_stem(Transform3D(organ_frame((side + Vector3(0, 1.0f, 0)).normalized(), Vector3(0, 1, 0)), at.origin), _rand(0.005f, 0.012f), 0.0003f, 0.0003f, 0.1f, 2, u);
				for (int j = 0; j < 3; j++) {
					_add_star_flower(Transform3D(rt.basis, rt.origin + rt.basis.get_column(2) * (0.003f * j)), 3, _rand(0.007f, 0.008f), 0.003f, u, 0.6f);
				}
			}
		}
	}
}

void PlantGenerator::_build_reed() {
	// Common reed (Phragmites australis): a clone of many culms from one rhizome patch, splaying outwards and arching
	// (the outer culms lean out, as in a stand's edge), each with long, broad, drooping blades held out from the culm
	// and a nodding plume (Haslam 1972, "Phragmites communis Trin.", J. Ecol. 60; Clevering and Lissner 1999). Fewer,
	// upright, narrow culms read as a fence of sticks from a few metres (oasis docs note, 20 Nov).
	const int culms = int(_rand(12.0f, 22.0f));
	const float nod = _rand(0.0f, Math::TAU); // The plumes lean one way, as in a stand in wind.
	Leaf spk;
	spk.shape = LEAF_LANCEOLATE;
	spk.length = 0.012f;
	spk.width = 0.0025f;
	spk.fold = 0.4f;
	spk.bend = 0.2f;
	spk.segments = 2;
	for (int c = 0; c < culms; c++) {
		const float draw_1 = _rand(-0.3f, 0.3f);
		const float draw_2 = _rand(-0.3f, 0.3f);
		const Vector2 off(draw_2, draw_1);
		// Outer culms lean out further from the clump's middle (up to about 20 degrees) and arch over more.
		const float out_t = CLAMP(off.length() / 0.42f, 0.0f, 1.0f);
		const float az = off.length_squared() > 1e-6f ? Math::atan2(off.y, off.x) : _rand(0.0f, Math::TAU);
		const float draw_3 = _rand(1.22f, 1.36f);
		const float draw_4 = _rand(1.42f, 1.55f);
		const float draw_5 = _rand(-0.4f, 0.4f);
		Transform3D base = stem_base(az + draw_5, Math::lerp(draw_4, draw_3, out_t));
		base.origin = Vector3(off.x, 0.0f, off.y);
		const float len = _rand(1.4f, 2.4f) * (1.0f - 0.15f * out_t);
		const float bend = _rand(0.12f, 0.3f) + 0.25f * out_t;
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 14);
		const Transform3D top = _add_stem(base, len, 0.005f, 0.0025f, bend, 14, 0.0f);
		// Leaves from 15% to 85% of the culm, alternating sides, held out and drooping at their tips.
		const int nodes = int(_rand(7.0f, 11.0f));
		const float side0 = _rand(0.0f, Math::TAU);
		for (int k = 0; k < nodes; k++) {
			const float u = Math::lerp(0.15f, 0.85f, (k + _rand(0.0f, 0.6f)) / nodes);
			const Transform3D at = _frame_at(fr, u);
			const float laz = side0 + (k % 2) * Math::PI + _rand(-0.3f, 0.3f);
			const Vector3 out(Math::cos(laz), 0.0f, Math::sin(laz));
			const Vector3 d = (at.basis.get_column(2) * _rand(0.6f, 1.1f) + out).normalized();
			Leaf l;
			l.shape = LEAF_LINEAR;
			l.length = _rand(0.3f, 0.5f) * (1.0f - 0.3f * u);
			l.width = _rand(0.018f, 0.032f);
			l.fold = 0.2f;
			l.bend = _rand(1.2f, 2.0f);
			l.twist = _rand(-0.6f, 0.6f);
			l.segments = 8;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin), l, u * 0.9f, 0.9f);
		}
		// The plume: a nodding panicle of branches carrying spikelets.
		if (_rand(0.0f, 1.0f) < 0.8f) {
			const Vector3 lean(Math::cos(nod), 0.0f, Math::sin(nod));
			Transform3D pb(organ_frame((top.basis.get_column(2) + lean * 0.5f).normalized(), Vector3(0, 1, 0)), top.origin);
			const float plen = _rand(0.22f, 0.4f);
			const LocalVector<Transform3D> pf = _stem_frames(pb, plen, 0.5f, 6);
			(void)_add_stem(pb, plen, 0.0018f, 0.0006f, 0.5f, 6, 1.0f);
			const int branches = int(_rand(10.0f, 16.0f));
			for (int b = 0; b < branches; b++) {
				const float u = float(b) / branches;
				const Transform3D at = _frame_at(pf, u * 0.9f);
				const float az = b * GOLDEN_ANGLE;
				const Vector3 side = at.basis.get_column(0) * Math::cos(az) + at.basis.get_column(1) * Math::sin(az);
				const Vector3 d = (at.basis.get_column(2) * 1.2f + side * 0.6f + lean * 0.4f - Vector3(0, 0.3f, 0)).normalized();
				const float blen = plen * (0.55f - 0.35f * u);
				const Transform3D bt(organ_frame(d, Vector3(0, 1, 0)), at.origin);
				const LocalVector<Transform3D> bf = _stem_frames(bt, blen, 0.4f, 3);
				(void)_add_stem(bt, blen, 0.0006f, 0.0003f, 0.4f, 3, 1.0f);
				for (int k = 0; k < 5; k++) {
					const Transform3D sa = _frame_at(bf, 0.2f + 0.18f * k);
					const Vector3 sd = (sa.basis.get_column(2) + sa.basis.get_column(0) * _rand(-0.5f, 0.5f)).normalized();
					_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(sd, Vector3(0, 1, 0)), sa.origin), spk, 1.0f);
				}
			}
		}
	}
}

// Bulrush or cattail (Typha latifolia): fans of long, flat strap leaves sheathing from the base,
// erect and twisting a little, the tips arching; a stiff flowering stem carries the dark brown
// "cigar" of female flowers with the paler male spike directly above it.
void PlantGenerator::_build_cattail() {
	const int shoots = int(_rand(3.0f, 6.0f));
	for (int s = 0; s < shoots; s++) {
		const float draw_1 = _rand(-0.18f, 0.18f);
		const float draw_2 = _rand(-0.18f, 0.18f);
		const Vector3 at(draw_2, 0.0f, draw_1);
		const float fan = _rand(0.0f, Math::PI);
		const int leaves = int(_rand(6.0f, 10.0f));
		for (int i = 0; i < leaves; i++) {
			// A flat fan: the leaves of one shoot lie in one plane, alternating sides.
			const float side = (i % 2 == 0 ? 1.0f : -1.0f) * _rand(0.05f, 0.35f);
			const Vector3 d = (Vector3(0, 1, 0) + Vector3(Math::cos(fan), 0.0f, Math::sin(fan)) * side).normalized();
			Leaf l;
			l.shape = LEAF_LINEAR;
			l.length = _rand(1.0f, 1.8f);
			l.width = _rand(0.012f, 0.02f);
			l.fold = 0.2f;
			l.bend = _rand(0.3f, 0.9f);
			l.twist = _rand(-1.2f, 1.2f);
			l.segments = 12;
			_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(Math::cos(fan), 0.0f, Math::sin(fan))), at + Vector3(0, 0.01f * i, 0)), l, 0.0f, 0.85f);
		}
		if (_rand(0.0f, 1.0f) < 0.6f) {
			const float draw_3 = _rand(1.5f, 1.56f);
			const float draw_4 = _rand(0.0f, Math::TAU);
			Transform3D base = stem_base(draw_4, draw_3);
			base.origin = at;
			const float len = _rand(1.2f, 1.7f);
			const Transform3D top = _add_stem(base, len, 0.004f, 0.003f, _rand(-0.05f, 0.05f), 10, 0.0f);
			const float spike = _rand(0.14f, 0.22f);
			const Transform3D female = _add_stem(top, spike, 0.013f, 0.012f, 0.0f, 4, 1.0f, SURFACE_CENTRE);
			_add_head(SURFACE_CENTRE, female, 0.012f, 0.008f);
			(void)_add_stem(female, _rand(0.1f, 0.16f), 0.004f, 0.002f, 0.0f, 3, 1.0f, SURFACE_PETAL);
		}
	}
}

// Soft rush (Juncus effusus): a dense tussock of smooth, glossy, leafless green stems, the outer
// ones leaning out; a loose cluster of small pale-brown flowers bursts from the side of many
// stems about two thirds of the way up.
void PlantGenerator::_build_rush() {
	const int stems = int(_rand(45.0f, 90.0f));
	Leaf fl;
	fl.shape = LEAF_LANCEOLATE;
	fl.length = 0.006f;
	fl.width = 0.0025f;
	fl.fold = 0.5f;
	fl.bend = 0.2f;
	fl.segments = 2;
	for (int i = 0; i < stems; i++) {
		const float r = Math::sqrt(_rand(0.0f, 1.0f));
		const float az = _rand(0.0f, Math::TAU);
		Transform3D base = stem_base(az, Math::lerp(1.55f, 1.15f, r));
		base.origin = Vector3(Math::cos(az), 0.0f, Math::sin(az)) * r * 0.07f;
		const float len = _rand(0.45f, 1.0f) * (1.0f - 0.3f * r);
		const float bend = _rand(0.1f, 0.5f) * (0.5f + r);
		const LocalVector<Transform3D> fr = _stem_frames(base, len, bend, 6);
		(void)_add_stem(base, len, 0.0016f, 0.0004f, bend, 6, 0.0f);
		if (_rand(0.0f, 1.0f) < 0.4f) {
			const Transform3D at = _frame_at(fr, _rand(0.6f, 0.75f));
			const int n = int(_rand(8.0f, 16.0f));
			for (int k = 0; k < n; k++) {
				const float draw_1 = _rand(-0.6f, 0.6f);
				const float draw_2 = _rand(-0.3f, 0.8f);
				const float draw_3 = _rand(0.3f, 1.0f);
				const Vector3 d = (at.basis.get_column(0) * draw_3 + at.basis.get_column(2) * draw_2 + at.basis.get_column(1) * draw_1).normalized();
				const float reach = _rand(0.005f, 0.03f);
				_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, Vector3(0, 1, 0)), at.origin + d * reach), fl, 1.0f);
			}
		}
	}
}

// One floating pad: a disc with a narrow cleft from the rim to the centre, where the stalk
// joins. UVs map it onto a round leaf whose base is the cleft, so the texture's palmate veins
// spread over it.
void PlantGenerator::_add_pad(const Vector3 &p_centre, float p_radius, float p_heading) {
	Builder &b = builders[SURFACE_LEAF];
	_begin_organ(p_centre);
	const int rings = 5;
	const int sectors = 24;
	const float cleft = 0.14f; // Half-angle of the cleft, radians.
	const int first = b.verts.size();
	const float lip = _rand(0.0f, 0.012f); // An old pad's rim curls up.
	for (int r = 0; r <= rings; r++) {
		const float u = float(r) / rings;
		for (int k = 0; k <= sectors; k++) {
			const float a = p_heading + cleft + (Math::TAU - 2.0f * cleft) * k / sectors;
			const float rr = (r == 0 ? 0.0f : p_radius * u * (1.0f + 0.03f * Math::sin(a * 5.0f + p_heading)));
			const Vector3 local(Math::cos(a) * rr, 0.004f + lip * u * u * u, Math::sin(a) * rr);
			b.verts.push_back(p_centre + local);
			// Leaf frame: y along the leaf from the cleft (the base, v = 0) to the far rim.
			const Vector2 d(local.x, local.z);
			const Vector2 ax(Math::cos(p_heading + Math::PI), Math::sin(p_heading + Math::PI));
			const float along = d.dot(ax);
			const float across = d.x * -ax.y + d.y * ax.x;
			b.uvs.push_back(Vector2(0.5f + across / (2.0f * p_radius), 0.5f + along / (2.0f * p_radius)));
			b.uv2s.push_back(Vector2(0.15f * u, 0.0f));
			const float ao = 0.9f + 0.1f * u;
			b.colors.push_back(Color(ao, ao, ao));
		}
	}
	for (int r = 0; r < rings; r++) {
		for (int k = 0; k < sectors; k++) {
			const int a = first + r * (sectors + 1) + k;
			const int c = a + sectors + 1;
			b.indices.append_array(PackedInt32Array({ a, c, a + 1, a + 1, c, c + 1 }));
		}
	}
	_tag_organ(b);
}

// White water lily (Nymphaea alba): round floating pads with a cleft to the stalk, spread over
// the water from a rhizome in the mud below; a few many-petalled white flowers with a yellow
// heart of stamens, opening on the surface. The plant's origin is the water surface.
void PlantGenerator::_build_water_lily() {
	const int pads = int(_rand(4.0f, 10.0f));
	const float spread = _rand(0.25f, 0.6f);
	for (int i = 0; i < pads; i++) {
		const float a = i * GOLDEN_ANGLE + _rand(-0.3f, 0.3f);
		const float r = spread * Math::sqrt((i + 0.5f) / pads);
		const Vector3 c(Math::cos(a) * r, 0.0f, Math::sin(a) * r);
		const float draw_1 = _rand(0.0f, Math::TAU);
		const float draw_2 = _rand(0.09f, 0.15f);
		_add_pad(c, draw_2, draw_1);
	}
	const int flowers = int(_rand(0.0f, 3.0f));
	for (int f = 0; f < flowers; f++) {
		const float a = _rand(0.0f, Math::TAU);
		const Vector3 c = Vector3(Math::cos(a), 0.0f, Math::sin(a)) * spread * _rand(0.2f, 0.8f) + Vector3(0, 0.01f, 0);
		const int petals = int(_rand(16.0f, 24.0f));
		for (int p = 0; p < petals; p++) {
			const float pa = p * GOLDEN_ANGLE;
			const float inner = float(p) / petals; // Inner petals stand more upright.
			Leaf l;
			l.shape = LEAF_OVATE;
			l.length = _rand(0.045f, 0.06f) * (1.0f - 0.3f * inner);
			l.width = l.length * 0.42f;
			l.fold = 0.35f;
			l.bend = -0.3f;
			l.segments = 5;
			const Vector3 d = polar_dir(pa, Math::lerp(0.25f, 1.05f, inner));
			_add_leaf(SURFACE_PETAL, Transform3D(organ_frame(d, Vector3(0, 1, 0)), c), l, 0.2f);
		}
		_add_head(SURFACE_CENTRE, Transform3D(organ_frame(Vector3(0, 1, 0), Vector3(1, 0, 0)), c), 0.014f, 0.012f);
	}
}

PlantGenerator::LeafTexture PlantGenerator::_leaf_texture_spec(bool p_petal) const {
	LeafTexture t;
	t.lamina = leaf_color;
	t.vein = leaf_color.lerp(Color(0.75f, 0.85f, 0.45f), 0.45f);
	Leaf &l = t.leaf;
	if (p_petal) {
		t.venation = VENATION_PARALLEL;
		t.parallel_veins = 9;
		t.lamina = petal_color;
		t.vein = petal_color.lerp(Color(1, 1, 1), 0.25f);
		t.yellowing = 0.0f;
		t.spots = 0.0f;
		l.shape = LEAF_SPATULATE;
		t.aspect = 0.3f;
		if (preset == PRESET_DAISY) {
			t.base_tint = Color(0.95f, 0.9f, 0.55f, 0.5f);
		} else if (preset == PRESET_BUTTERCUP) {
			l.shape = LEAF_ROUND;
			t.aspect = 1.0f;
			t.base_tint = Color(0.75f, 0.6f, 0.05f, 0.6f);
		} else if (preset == PRESET_CLOVER) {
			t.base_tint = Color(0.85f, 0.55f, 0.6f, 0.5f);
		} else if (preset == PRESET_KNAPWEED || preset == PRESET_SCABIOUS) {
			t.base_tint = petal_color.lerp(Color(1, 1, 1), 0.35f);
			t.base_tint.a = 0.35f;
		} else if (preset == PRESET_WILD_CARROT) {
			t.base_tint = Color(0.9f, 0.92f, 0.75f, 0.3f);
		} else if (preset == PRESET_SORREL) {
			t.base_tint = Color(0.45f, 0.35f, 0.12f, 0.4f);
		} else if (preset == PRESET_STONECROP) {
			t.base_tint = Color(0.85f, 0.62f, 0.02f, 0.3f);
		} else if (preset == PRESET_SAXIFRAGE) {
			t.base_tint = Color(0.88f, 0.9f, 0.62f, 0.25f);
		} else if (preset == PRESET_THRIFT) {
			t.base_tint = Color(0.62f, 0.25f, 0.42f, 0.35f);
		} else if (preset == PRESET_MARSH_MARIGOLD) {
			l.shape = LEAF_ROUND;
			t.aspect = 0.95f;
			t.base_tint = Color(0.92f, 0.6f, 0.02f, 0.35f); // Glossy gold, deeper at the base.
		} else if (preset == PRESET_GRAZED_LAWN) {
			// The lawn's petal surface carries its white clover leaflets: round, pinnate veins, the pale chevron.
			l.shape = LEAF_ROUND;
			t.aspect = 0.9f;
			t.venation = VENATION_PINNATE;
			t.vein = petal_color.lerp(Color(0.75f, 0.85f, 0.6f), 0.35f);
			t.chevron = 0.6f;
			t.spots = 0.15f;
		} else if (preset == PRESET_MEADOWSWEET) {
			t.base_tint = Color(0.9f, 0.88f, 0.62f, 0.3f);
		} else if (preset == PRESET_BUTTERBUR) {
			t.base_tint = Color(0.72f, 0.58f, 0.66f, 0.3f);
		} else if (preset == PRESET_COTTONGRASS) {
			l.shape = LEAF_LINEAR;
			t.aspect = 0.05f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.base_tint = Color(0.85f, 0.82f, 0.72f, 0.3f); // Cotton bristles, creamy at the base.
		} else if (preset == PRESET_BOG_ASPHODEL) {
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.25f;
			t.base_tint = Color(0.9f, 0.62f, 0.05f, 0.35f);
		} else if (preset == PRESET_SUNDEW) {
			t.base_tint = Color(0.95f, 0.92f, 0.9f, 0.2f);
		} else if (preset == PRESET_MOSS_CAMPION) {
			t.base_tint = Color(0.95f, 0.8f, 0.86f, 0.35f); // Paler towards the throat.
		} else if (preset == PRESET_PURPLE_SAXIFRAGE) {
			l.shape = LEAF_ROUND;
			t.aspect = 0.8f;
			t.base_tint = Color(0.35f, 0.08f, 0.3f, 0.35f); // Darker veins into the cup.
		} else if (preset == PRESET_MOUNTAIN_AVENS) {
			l.shape = LEAF_OVATE;
			t.aspect = 0.6f;
			t.base_tint = Color(0.92f, 0.9f, 0.7f, 0.25f);
		} else if (preset == PRESET_ALPINE_TOADFLAX) {
			l.shape = LEAF_ROUND;
			t.aspect = 1.0f;
			t.base_tint = Color(0.3f, 0.15f, 0.5f, 0.4f);
		} else if (preset == PRESET_SEA_ASTER) {
			l.shape = LEAF_LINEAR;
			t.aspect = 0.18f;
			t.base_tint = Color(0.9f, 0.88f, 0.95f, 0.25f); // Paler at the base of the ray.
		} else if (preset == PRESET_SEA_LAVENDER) {
			l.shape = LEAF_ROUND;
			t.aspect = 1.0f;
			t.base_tint = Color(0.92f, 0.9f, 0.95f, 0.3f); // The pale papery calyx under the corolla.
		} else if (preset == PRESET_SEA_KALE) {
			l.shape = LEAF_ROUND;
			t.aspect = 0.9f;
			t.base_tint = Color(0.86f, 0.9f, 0.7f, 0.25f); // Greenish claws.
		} else if (preset == PRESET_SEA_CAMPION) {
			t.aspect = 0.75f;
			t.base_tint = Color(0.95f, 0.9f, 0.92f, 0.2f);
		} else if (preset == PRESET_BELL_HEATHER || preset == PRESET_CROSS_LEAVED_HEATH) {
			l.shape = LEAF_OVATE;
			t.aspect = 0.75f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 3;
			t.base_tint = Color(0.6f, 0.5f, 0.55f, 0.35f); // Darker at the mouth's lobes and the calyx.
		} else if (preset == PRESET_ROSEMARY || preset == PRESET_THYME) {
			l.shape = LEAF_ROUND;
			t.aspect = 0.9f;
			t.base_tint = Color(0.95f, 0.95f, 1.0f, 0.3f); // Paler throat; rosemary's dark spots read as the vein lines.
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 3;
		} else if (preset == PRESET_FRENCH_LAVENDER) {
			l.shape = LEAF_OVATE;
			t.aspect = 0.55f;
			t.venation = VENATION_PARALLEL; // The bracts' net of darker veins.
			t.parallel_veins = 5;
			t.base_tint = Color(0.45f, 0.2f, 0.5f, 0.3f);
		} else if (preset == PRESET_SAGE_ROCKROSE) {
			l.shape = LEAF_ROUND;
			t.aspect = 1.1f;
			t.venation = VENATION_PALMATE; // Crumpled silk, creased from the base.
			t.base_tint = Color(0.95f, 0.8f, 0.2f, 0.45f); // The yellow spot at each petal's base.
		} else if (preset == PRESET_HORNED_POPPY) {
			l.shape = LEAF_ROUND;
			t.aspect = 1.0f;
			t.venation = VENATION_PALMATE; // Crumpled silk, veined from the base.
			t.base_tint = Color(0.95f, 0.72f, 0.05f, 0.35f);
		} else if (preset == PRESET_CORN_POPPY) {
			l.shape = LEAF_ROUND;
			t.aspect = 1.15f;
			t.venation = VENATION_PALMATE;
			t.vein = petal_color.lerp(Color(0.35f, 0.0f, 0.02f), 0.35f); // Darker crumple lines.
			t.base_tint = Color(0.05f, 0.03f, 0.04f, 0.5f); // The black blotch at the base.
		} else if (preset == PRESET_CORNFLOWER) {
			l.shape = LEAF_SPATULATE;
			t.aspect = 0.5f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 5;
			t.base_tint = Color(0.35f, 0.25f, 0.65f, 0.35f); // The funnel's throat, violet.
		} else if (preset == PRESET_MAYWEED) {
			t.base_tint = Color(0.95f, 0.92f, 0.6f, 0.3f);
		} else if (preset == PRESET_COW_PARSLEY) {
			l.shape = LEAF_ROUND;
			t.aspect = 1.0f;
			t.base_tint = Color(0.88f, 0.92f, 0.78f, 0.3f);
		} else {
			t.base_tint = Color(0.9f, 0.55f, 0.02f, 0.4f);
		}
		return t;
	}
	switch (preset) {
		case PRESET_DANDELION:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 5;
			l.lobe_depth = 0.5f;
			t.aspect = 0.21f;
			t.vein = Color(0.55f, 0.5f, 0.3f); // Pale, often reddish midribs.
			break;
		case PRESET_PLANTAIN:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.12f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 5;
			break;
		case PRESET_CLOVER:
			l.shape = LEAF_ROUND;
			t.aspect = 0.9f;
			t.chevron = 0.55f;
			t.yellowing = 0.15f;
			break;
		case PRESET_FERN:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 7;
			l.lobe_depth = 0.45f;
			t.aspect = 0.28f;
			t.spots = 0.15f;
			break;
		case PRESET_SEDGE:
		case PRESET_NODDING_SEDGE:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.04f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 7;
			t.yellowing = 0.6f;
			break;
		case PRESET_DAISY:
			l.shape = LEAF_SPATULATE;
			l.lobes = 3;
			l.lobe_depth = 0.2f;
			t.aspect = 0.35f;
			break;
		case PRESET_BUTTERCUP:
			l.shape = LEAF_PALMATE;
			l.lobes = 3;
			l.lobe_depth = 0.55f;
			t.aspect = 0.6f;
			t.venation = VENATION_PALMATE;
			t.spots = 0.5f;
			break;
		case PRESET_LOOSESTRIFE:
		case PRESET_BUSH_CLOVER:
			l.shape = LEAF_OVATE;
			t.aspect = 0.75f;
			t.yellowing = 0.1f;
			t.spots = 0.15f;
			break;
		case PRESET_CINQUEFOIL:
			l.shape = LEAF_OVATE;
			l.lobes = 6;
			l.lobe_depth = 0.12f;
			t.aspect = 0.55f;
			t.yellowing = 0.15f;
			t.spots = 0.2f;
			break;
		case PRESET_GOLDENROD:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 5;
			l.lobe_depth = 0.06f;
			t.aspect = 0.35f;
			t.yellowing = 0.15f;
			t.spots = 0.2f;
			break;
		case PRESET_MUGWORT:
			l.shape = LEAF_OVATE;
			l.lobes = 3;
			l.lobe_depth = 0.65f;
			t.aspect = 0.7f;
			t.vein = leaf_color.lerp(Color(0.6f, 0.62f, 0.55f), 0.35f);
			t.yellowing = 0.15f;
			t.spots = 0.2f;
			break;
		case PRESET_NETTLE:
			l.shape = LEAF_OVATE;
			l.lobes = 9;
			l.lobe_depth = 0.12f;
			t.aspect = 0.6f;
			t.vein = leaf_color.lerp(Color(0.3f, 0.4f, 0.15f), 0.4f);
			t.yellowing = 0.15f;
			t.spots = 0.4f;
			break;
		case PRESET_THISTLE:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 6;
			l.lobe_depth = 0.65f;
			t.aspect = 0.34f;
			t.vein = Color(0.62f, 0.66f, 0.5f); // Pale, prominent midribs.
			t.yellowing = 0.15f;
			t.spots = 0.1f;
			break;
		case PRESET_YARROW:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.1f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			break;
		case PRESET_DOCK:
			l.shape = LEAF_OVATE;
			l.lobes = 7;
			l.lobe_depth = 0.07f;
			t.aspect = 0.43f;
			t.vein = Color(0.45f, 0.2f, 0.12f); // Red veins.
			t.yellowing = 0.25f;
			t.spots = 0.8f; // Docks are rarely unblemished.
			break;
		case PRESET_COCKSFOOT:
		case PRESET_TIMOTHY:
		case PRESET_YORKSHIRE_FOG:
		case PRESET_FALSE_OAT_GRASS:
		case PRESET_MEADOW_FOXTAIL:
		case PRESET_TUFTED_HAIR_GRASS:
		case PRESET_GRAZED_LAWN:
		case PRESET_TURF_LIP:
		case PRESET_HAY_BALE:
		case PRESET_DUNG_ROUGH:
		case PRESET_COW_PAT:
		case PRESET_HORSE_DUNG:
		case PRESET_DEER_PELLETS:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.03f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 7;
			t.yellowing = 0.5f;
			break;
		case PRESET_DRY_GRASS:
		case PRESET_FLOOD_WRACK:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.025f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 7;
			t.vein = leaf_color.lerp(Color(0.75f, 0.7f, 0.55f), 0.4f);
			t.yellowing = 0.0f;
			t.spots = 0.6f;
			break;
		case PRESET_LEAF_LITTER:
		case PRESET_LEAF_BANK:
			l.shape = LEAF_OVATE;
			t.aspect = 0.6f;
			t.vein = leaf_color.lerp(Color(0.6f, 0.45f, 0.25f), 0.5f);
			t.yellowing = 0.0f;
			t.spots = 1.0f;
			break;
		case PRESET_MOSS:
		case PRESET_PINCUSHION_MOSS:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.15f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.0f;
			t.spots = 0.0f;
			break;
		case PRESET_BILBERRY:
			l.shape = LEAF_OVATE;
			l.lobes = 6;
			l.lobe_depth = 0.06f;
			t.aspect = 0.6f;
			t.yellowing = 0.2f;
			t.spots = 0.5f;
			break;
		case PRESET_BRACKEN:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 5;
			l.lobe_depth = 0.38f;
			t.aspect = 0.3f;
			t.yellowing = 0.35f;
			t.spots = 0.25f;
			break;
		case PRESET_BRAMBLE:
		case PRESET_JUTE_RASPBERRY:
		case PRESET_RASPBERRY:
			l.shape = LEAF_OVATE;
			l.lobes = 10;
			l.lobe_depth = 0.07f;
			t.aspect = 0.62f;
			t.vein = Color(0.22f, 0.32f, 0.12f); // Sunken, darker veins above.
			t.yellowing = 0.25f;
			t.spots = 0.6f;
			break;
		case PRESET_FOXGLOVE:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 10;
			l.lobe_depth = 0.05f;
			t.aspect = 0.34f;
			t.vein = Color(0.32f, 0.42f, 0.2f); // Downy, pale net of veins.
			t.yellowing = 0.2f;
			t.spots = 0.2f;
			break;
		case PRESET_REED:
		case PRESET_SILVER_GRASS:
		case PRESET_PASPALUM:
		case PRESET_CATTAIL:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.04f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 9;
			t.vein = leaf_color.lerp(Color(0.6f, 0.65f, 0.45f), 0.3f);
			t.yellowing = 0.5f;
			t.spots = 0.15f;
			break;
		case PRESET_RUSH:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.04f;
			t.venation = VENATION_PARALLEL;
			break;
		case PRESET_NEEDLE_LITTER:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.05f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 2;
			t.yellowing = 0.0f;
			break;
		case PRESET_YELLOW_SORREL:
		case PRESET_WOOD_SORREL:
			l.shape = LEAF_SPATULATE;
			l.lobes = 1;
			l.lobe_depth = 0.25f;
			t.aspect = 1.0f;
			t.yellowing = 0.1f;
			break;
		case PRESET_SEEDLING:
			l.shape = LEAF_OVATE;
			l.lobes = 6;
			l.lobe_depth = 0.04f;
			t.aspect = 0.6f;
			t.spots = 0.3f;
			break;
		case PRESET_TWIGS:
		case PRESET_FEATHER_MOSS:
			break;
		case PRESET_WOODRUFF:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.28f;
			t.yellowing = 0.15f;
			break;
		case PRESET_BLUEBELL:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.04f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 7;
			t.yellowing = 0.15f;
			break;
		case PRESET_BAMBOO:
			// Lanceolate, acuminate, parallel veins with cross veins (tessellate): POWO, P. edulis.
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.15f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 9;
			t.yellowing = 0.1f;
			break;
		case PRESET_WILD_GARLIC:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.3f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 9;
			t.yellowing = 0.15f;
			break;
		case PRESET_WOOD_ANEMONE:
			l.shape = LEAF_PALMATE;
			l.lobes = 3;
			l.lobe_depth = 0.65f;
			t.aspect = 0.95f;
			t.venation = VENATION_PALMATE;
			t.yellowing = 0.15f;
			break;
		case PRESET_IVY:
			l.shape = LEAF_PALMATE;
			l.lobes = 2;
			l.lobe_depth = 0.28f;
			t.aspect = 1.1f;
			t.venation = VENATION_PALMATE;
			t.vein = Color(0.38f, 0.45f, 0.3f); // Ivy's pale, raised veins.
			t.yellowing = 0.1f;
			t.spots = 0.15f;
			break;
		case PRESET_BELL_HEATHER:
		case PRESET_CROSS_LEAVED_HEATH:
		case PRESET_CROWBERRY:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.45f; // The needle fills its narrow card.
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.vein = leaf_color.lerp(Color(0.8f, 0.82f, 0.75f), 0.35f); // The pale rolled-under margin line.
			t.yellowing = 0.1f;
			t.spots = 0.05f;
			break;
		case PRESET_ROSEMARY:
		case PRESET_FRENCH_LAVENDER:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.2f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.vein = leaf_color.lerp(Color(0.85f, 0.87f, 0.82f), 0.3f); // The rolled, white-felted margin.
			t.yellowing = 0.08f;
			t.spots = 0.05f;
			break;
		case PRESET_THYME:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.4f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.1f;
			t.spots = 0.1f; // The oil glands.
			break;
		case PRESET_SAGE_ROCKROSE:
			l.shape = LEAF_OVATE;
			t.aspect = 0.58f;
			t.venation = VENATION_PINNATE; // The sunken net of the sage leaf.
			t.vein = leaf_color.lerp(Color(0.12f, 0.14f, 0.08f), 0.4f);
			t.yellowing = 0.15f;
			t.spots = 0.15f;
			break;
		case PRESET_HEATHER:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.3f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.2f;
			break;
		case PRESET_VIOLET:
			l.shape = LEAF_ROUND;
			l.lobes = 7;
			l.lobe_depth = 0.05f;
			t.aspect = 1.0f;
			t.venation = VENATION_PALMATE;
			t.yellowing = 0.1f;
			break;
		case PRESET_GROUND_IVY:
			l.shape = LEAF_ROUND;
			l.lobes = 9;
			l.lobe_depth = 0.08f;
			t.aspect = 1.15f;
			t.venation = VENATION_PALMATE;
			t.yellowing = 0.1f;
			t.spots = 0.0f;
			break;
		case PRESET_HERB_ROBERT:
			l.shape = LEAF_PALMATE;
			l.lobes = 2;
			l.lobe_depth = 0.6f;
			t.aspect = 0.9f;
			t.venation = VENATION_PALMATE;
			t.yellowing = 0.1f;
			t.spots = 0.2f;
			break;
		case PRESET_KNAPWEED:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.22f;
			t.yellowing = 0.25f;
			t.spots = 0.3f;
			break;
		case PRESET_SCABIOUS:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 4;
			l.lobe_depth = 0.55f;
			t.aspect = 0.28f;
			t.vein = leaf_color.lerp(Color(0.55f, 0.6f, 0.45f), 0.3f); // Hairy, greyish.
			t.yellowing = 0.2f;
			break;
		case PRESET_WILD_CARROT:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 4;
			l.lobe_depth = 0.7f;
			t.aspect = 0.45f;
			t.yellowing = 0.2f;
			break;
		case PRESET_SORREL:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.36f;
			t.vein = Color(0.4f, 0.22f, 0.12f); // Reddish midribs.
			t.yellowing = 0.2f;
			t.spots = 0.4f;
			break;
		case PRESET_WATER_LILY:
			l.shape = LEAF_ROUND;
			t.aspect = 1.0f;
			t.venation = VENATION_PALMATE;
			t.vein = leaf_color.lerp(Color(0.35f, 0.45f, 0.2f), 0.12f); // Faint: a waxy, smooth pad.
			t.yellowing = 0.3f;
			t.spots = 0.5f;
			break;
		case PRESET_PARSLEY_FERN:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 4;
			l.lobe_depth = 0.6f;
			t.aspect = 0.32f;
			t.yellowing = 0.15f;
			t.spots = 0.1f;
			break;
		case PRESET_SPLEENWORT:
			l.shape = LEAF_OVATE;
			t.aspect = 0.7f;
			t.vein = leaf_color.lerp(Color(0.3f, 0.4f, 0.2f), 0.2f); // Veins hidden in a thick pinna.
			t.yellowing = 0.1f;
			t.spots = 0.25f;
			break;
		case PRESET_SAXIFRAGE:
			l.shape = LEAF_PALMATE;
			l.lobes = 2;
			l.lobe_depth = 0.7f;
			t.aspect = 0.8f;
			t.venation = VENATION_PALMATE;
			t.yellowing = 0.15f;
			break;
		case PRESET_THRIFT:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.08f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.25f;
			t.spots = 0.1f;
			break;
		case PRESET_MARSH_MARIGOLD:
			l.shape = LEAF_ROUND;
			l.lobes = 9;
			l.lobe_depth = 0.05f;
			l.round_lobes = true;
			t.aspect = 1.15f;
			t.venation = VENATION_PALMATE;
			t.vein = leaf_color.lerp(Color(0.3f, 0.42f, 0.18f), 0.25f);
			t.yellowing = 0.15f;
			t.spots = 0.1f;
			break;
		case PRESET_MEADOWSWEET:
			l.shape = LEAF_OVATE;
			l.lobes = 6;
			l.lobe_depth = 0.12f;
			t.aspect = 0.45f;
			t.vein = leaf_color.lerp(Color(0.2f, 0.3f, 0.1f), 0.4f); // Deeply impressed, darker veins.
			t.yellowing = 0.2f;
			t.spots = 0.3f;
			break;
		case PRESET_BUTTERBUR:
			l.shape = LEAF_ROUND;
			l.lobes = 14;
			l.lobe_depth = 0.035f;
			t.aspect = 1.05f;
			t.venation = VENATION_PALMATE;
			t.vein = leaf_color.lerp(Color(0.55f, 0.6f, 0.35f), 0.4f);
			t.yellowing = 0.3f;
			t.spots = 0.5f; // Big leaves collect slug and insect damage.
			break;
		case PRESET_RIVER_MOSS:
			l.shape = LEAF_OVATE;
			t.aspect = 0.5f;
			t.vein = leaf_color.lerp(Color(0.12f, 0.2f, 0.06f), 0.3f); // The costa.
			t.yellowing = 0.05f;
			t.spots = 0.0f;
			break;
		case PRESET_SPHAGNUM:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.2f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.0f;
			t.spots = 0.0f;
			break;
		case PRESET_COTTONGRASS:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.06f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 3;
			t.yellowing = 0.45f; // Red-brown tips, as cotton grass leaves have from midsummer.
			t.spots = 0.1f;
			break;
		case PRESET_BOG_ASPHODEL:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.12f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 5;
			t.yellowing = 0.3f;
			t.spots = 0.1f;
			break;
		case PRESET_SUNDEW:
			l.shape = LEAF_ROUND;
			t.aspect = 1.0f;
			t.venation = VENATION_PALMATE;
			t.vein = Color(0.55f, 0.1f, 0.08f);
			t.yellowing = 0.0f;
			t.spots = 0.6f; // The tentacles' bases, red dots over the blade.
			break;
		case PRESET_FIREWEED:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.14f;
			t.venation = VENATION_PINNATE;
			t.vein = leaf_color.lerp(Color(0.85f, 0.85f, 0.75f), 0.55f); // The pale midrib and the veins looping short of the margin.
			t.yellowing = 0.15f;
			t.spots = 0.15f;
			break;
		case PRESET_BURNT_TUSSOCK:
		case PRESET_ROOTED_SOD:
		case PRESET_ANTHILL:
		case PRESET_WOOD_ANT_NEST:
		case PRESET_MOLEHILL:
		case PRESET_CHARRED_STEMS:
		case PRESET_MARRAM:
		case PRESET_LYME_GRASS:
		case PRESET_DRINN:
		case PRESET_ESPARTO:
		case PRESET_THATCHING_GRASS:
		case PRESET_DESERT_ANNUALS:
			l.shape = LEAF_LINEAR;
			t.aspect = preset == PRESET_LYME_GRASS ? 0.05f : 0.03f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = preset == PRESET_MARRAM ? 5 : 9; // Marram's rolled leaf shows its ribs.
			t.vein = leaf_color.lerp(Color(0.8f, 0.78f, 0.62f), 0.3f);
			t.yellowing = 0.25f; // Straw tips.
			t.spots = 0.1f;
			break;
		case PRESET_MOSS_CAMPION:
		case PRESET_ALPINE_TOADFLAX:
			l.shape = LEAF_LINEAR;
			t.aspect = preset == PRESET_MOSS_CAMPION ? 0.12f : 0.15f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.1f;
			t.spots = 0.05f;
			break;
		case PRESET_PURPLE_SAXIFRAGE:
			l.shape = LEAF_OVATE;
			t.aspect = 0.55f;
			t.vein = Color(0.62f, 0.66f, 0.6f); // The lime pit at the tip, pale.
			t.yellowing = 0.1f;
			t.spots = 0.2f;
			break;
		case PRESET_MOUNTAIN_AVENS:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 5;
			l.lobe_depth = 0.35f;
			l.round_lobes = true;
			t.aspect = 0.38f;
			t.vein = Color(0.06f, 0.12f, 0.03f); // Deeply impressed veins, dark.
			t.yellowing = 0.15f;
			t.spots = 0.15f;
			break;
		case PRESET_ALPINE_SEDGE:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.03f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 3;
			t.yellowing = 0.55f; // The browned, curled tips.
			t.spots = 0.1f;
			break;
		case PRESET_CREEPING_WILLOW:
			l.shape = LEAF_OVATE;
			t.aspect = 0.4f;
			t.vein = Color(0.55f, 0.58f, 0.5f); // Pinnate veins, pale under the silky hairs.
			t.yellowing = 0.1f;
			t.spots = 0.1f;
			break;
		case PRESET_DWARF_WILLOW:
			l.shape = LEAF_ROUND;
			t.aspect = 0.95f;
			t.vein = Color(0.3f, 0.45f, 0.12f); // Net veins, paler.
			t.yellowing = 0.15f;
			t.spots = 0.2f;
			break;
		case PRESET_GLASSWORT:
			// No blades: the jointed stems carry the stem colour.
			l.shape = LEAF_LINEAR;
			t.aspect = 0.2f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.0f;
			t.spots = 0.0f;
			break;
		case PRESET_CORD_GRASS:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.04f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 7;
			t.vein = leaf_color.lerp(Color(0.7f, 0.72f, 0.6f), 0.3f);
			t.yellowing = 0.35f; // In-rolled, withered tips.
			t.spots = 0.1f;
			break;
		case PRESET_SEA_PURSLANE:
			l.shape = LEAF_SPATULATE;
			t.aspect = 0.38f;
			t.vein = leaf_color.lerp(Color(0.8f, 0.82f, 0.78f), 0.2f); // Veins hidden under the meal.
			t.yellowing = 0.05f;
			t.spots = 0.5f; // The silvery bladder hairs, a fine mealy fleck.
			break;
		case PRESET_SEA_ASTER:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.14f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.15f;
			t.spots = 0.05f;
			break;
		case PRESET_SEA_LAVENDER:
			l.shape = LEAF_OVATE;
			t.aspect = 0.32f;
			t.vein = leaf_color.lerp(Color(0.62f, 0.66f, 0.42f), 0.5f); // The broad pale midrib.
			t.yellowing = 0.2f;
			t.spots = 0.1f;
			break;
		case PRESET_SEA_KALE:
			l.shape = LEAF_OVATE;
			t.aspect = 0.7f;
			t.vein = Color(0.72f, 0.8f, 0.78f); // The broad pale midrib and veins.
			t.yellowing = 0.1f;
			t.spots = 0.0f;
			break;
		case PRESET_SEA_CAMPION:
			l.shape = LEAF_LANCEOLATE;
			t.aspect = 0.3f;
			t.yellowing = 0.05f;
			t.spots = 0.0f;
			break;
		case PRESET_HORNED_POPPY:
			l.shape = LEAF_OVATE;
			t.aspect = 0.42f;
			t.vein = leaf_color.lerp(Color(0.8f, 0.84f, 0.82f), 0.35f);
			t.yellowing = 0.1f;
			t.spots = 0.4f; // The rough, warty hairs.
			break;
		case PRESET_CORN_POPPY:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 5;
			l.lobe_depth = 0.55f;
			t.aspect = 0.3f;
			t.yellowing = 0.15f;
			t.spots = 0.3f; // Bristly.
			break;
		case PRESET_CORNFLOWER:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.1f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 3;
			t.vein = leaf_color.lerp(Color(0.75f, 0.78f, 0.72f), 0.3f); // Grey cottony down.
			t.yellowing = 0.1f;
			break;
		case PRESET_MAYWEED:
			l.shape = LEAF_LINEAR;
			t.aspect = 0.06f;
			t.venation = VENATION_PARALLEL;
			t.parallel_veins = 1;
			t.yellowing = 0.15f;
			break;
		case PRESET_COW_PARSLEY:
			l.shape = LEAF_LANCEOLATE;
			l.lobes = 5;
			l.lobe_depth = 0.75f;
			t.aspect = 0.5f;
			t.yellowing = 0.15f;
			break;
		case PRESET_SEA_HOLLY:
			l.shape = LEAF_ROUND;
			t.aspect = 0.9f;
			t.venation = VENATION_PALMATE;
			t.vein = Color(0.88f, 0.92f, 0.9f); // The white veins and spiny margin.
			t.yellowing = 0.0f;
			t.spots = 0.0f;
			break;
		case PRESET_LIVERWORT:
			l.shape = LEAF_SPATULATE;
			t.aspect = 0.35f;
			t.vein = leaf_color.lerp(Color(0.05f, 0.14f, 0.03f), 0.5f); // The darker midline.
			t.yellowing = 0.05f;
			t.spots = 0.3f; // The pores of the air chambers, pale dots over the surface.
			break;
		case PRESET_STONECROP: // Succulent leaves are solid beads on the stem surface, untextured.
		case PRESET_FLY_AGARIC:
		case PRESET_CEP:
		case PRESET_CHANTERELLE:
		case PRESET_BRITTLEGILL:
		case PRESET_CLOUDED_AGARIC:
		case PRESET_HONEY_FUNGUS:
		case PRESET_FAIRY_RING_MUSHROOM:
		case PRESET_SHEET_WEB:
		case PRESET_ORB_WEB:
		case PRESET_BANK_ROOTS:
		case PRESET_BANK_ROOTS_WOODY:
		case PRESET_MAX:
			break;
	}
	return t;
}

// The means of a baked leaf over the blade itself (p_inside, one byte a texel; empty: all of it), linear: its colour, and
// the light it lets through as a share of that colour. The product's mean, as veins are both paler and darker behind.
static void _mean_leaf_light(const Vector<uint8_t> &p_albedo, const Vector<uint8_t> &p_backlight, const LocalVector<uint8_t> &p_inside, Color &r_albedo, Color &r_backlight) {
	float linear[256];
	for (int i = 0; i < 256; i++) {
		linear[i] = Color(i / 255.0f, 0, 0).srgb_to_linear().r;
	}
	const int texels = p_albedo.size() / 3;
	const uint8_t *a = p_albedo.ptr();
	const uint8_t *b = p_backlight.ptr();
	double albedo[3] = {}, light[3] = {};
	int64_t inside = 0;
	for (int i = 0; i < texels; i++) {
		if (!p_inside.is_empty() && !p_inside[i]) {
			continue;
		}
		inside++;
		for (int k = 0; k < 3; k++) {
			albedo[k] += linear[a[i * 3 + k]];
			light[k] += linear[a[i * 3 + k]] * (b[i * 3 + k] / 255.0f);
		}
	}
	for (int k = 0; k < 3; k++) {
		r_albedo[k] = inside > 0 ? float(albedo[k] / inside) : 0.0f;
		r_backlight[k] = albedo[k] > 0.0 ? float(light[k] / albedo[k]) : 0.0f;
	}
}

// The baked leaf and moss textures in the process, by content (docs/ideas/texture-memory.md, decision 8): not owned, so
// the last material that draws one frees it.
static Mutex plant_textures_mutex;
static HashMap<String, ObjectID> plant_textures;

static Ref<ImageTexture> _plant_texture_live(const String &p_key) { // under plant_textures_mutex
	const ObjectID *id = plant_textures.getptr(p_key);
	return id ? ObjectDB::get_ref<ImageTexture>(*id) : Ref<ImageTexture>();
}

// Species of several sets bake the same leaf, and every colour of a leaf the same veins (its normal map): one texture
// serves them all. Block compressed as the scans are (scan_texture_bc7.h): the colour in BC7 or ASTC 4x4, the normals
// in BC5 or EAC, whose z every renderer rebuilds, and the light let through, one tint in shades, in BC1 or ETC2.
Ref<ImageTexture> PlantGenerator::_shared_plant_texture(const Ref<Image> &p_image, PlantTexture p_kind) {
	const Vector<uint8_t> data = p_image->get_data();
	uint8_t digest[16];
	CryptoCore::md5(data.ptr(), data.size(), digest);
	const String key = String::hex_encode_buffer(digest, 16) + "_" + itos(p_kind) + "_" + itos(p_image->get_width());
	{
		MutexLock lock(plant_textures_mutex);
		const Ref<ImageTexture> live = _plant_texture_live(key);
		if (live.is_valid()) {
			return live;
		}
	}
	Ref<ImageTexture> made;
	switch (p_kind) {
		case PLANT_TEXTURE_ALBEDO:
			made = scan_texture_create_baked(p_image);
			break;
		case PLANT_TEXTURE_NORMAL:
			made = scan_texture_create_normal(p_image);
			break;
		case PLANT_TEXTURE_BACKLIGHT:
			made = scan_texture_create_tint(p_image);
			break;
	}
	if (p_kind == PLANT_TEXTURE_ALBEDO) {
		VegetationField3D::prime_texture_stats(made, p_image); // the field's far colour reads it from here, not the GPU
	}
	made->set_meta(SNAME("_plant_texture"), key);
	MutexLock lock(plant_textures_mutex);
	const Ref<ImageTexture> live = _plant_texture_live(key); // another worker's, baked meanwhile
	if (live.is_valid()) {
		return live;
	}
	plant_textures[key] = made->get_instance_id();
	return made;
}

Ref<Texture2D> PlantGenerator::shared_texture_for_loaded(const Ref<Texture2D> &p_loaded) {
	if (p_loaded.is_null() || !p_loaded->has_meta(SNAME("_plant_texture"))) {
		return Ref<Texture2D>();
	}
	const String key = p_loaded->get_meta(SNAME("_plant_texture"));
	MutexLock lock(plant_textures_mutex);
	const Ref<ImageTexture> live = _plant_texture_live(key);
	if (live.is_valid()) {
		return live;
	}
	plant_textures[key] = p_loaded->get_instance_id();
	return p_loaded;
}

PlantGenerator::TextureSet PlantGenerator::_bake_leaf_texture(const LeafTexture &p_spec, uint32_t p_seed) const {
	const int res = texture_size;
	RandomPCG r;
	r.seed(p_seed * 0x9E3779B97F4A7C15ull + 17);
	const Leaf &leaf = p_spec.leaf;
	// Physical blade: length 1 along y, half width hw(y); the texture spans the widest point
	// (u = 0.5 + x / aspect), matching the planar UVs of _add_leaf. Veins fill the outline
	// without its teeth (env), so they run on into every lobe the geometry cuts.
	Leaf env_leaf = leaf;
	env_leaf.lobes = 0;
	auto hw = [&](float p_y) { return 0.5f * p_spec.aspect * _leaf_width(env_leaf, CLAMP(p_y, 0.0f, 1.0f)); };
	auto hw_lobed = [&](float p_y) { return 0.5f * p_spec.aspect * _leaf_width(leaf, CLAMP(p_y, 0.0f, 1.0f)); };
	const float aspect = MAX(p_spec.aspect, 1e-3f);

	// Veins as node chains: positions, parents, radii.
	LocalVector<Vector2> pos;
	LocalVector<int> parent;
	const float step = 0.012f;
	auto add_chain = [&](Vector2 p_from, Vector2 p_to, int p_parent) {
		const int n = MAX(int(p_from.distance_to(p_to) / step), 1);
		int prev = p_parent;
		for (int i = (p_parent < 0 ? 0 : 1); i <= n; i++) {
			pos.push_back(p_from.lerp(p_to, float(i) / n));
			parent.push_back(prev);
			prev = pos.size() - 1;
		}
		return prev;
	};
	const float base = 0.02f;
	if (p_spec.venation == VENATION_PARALLEL) {
		// Monocot blades and petals: veins side by side along the length, converging at the tip.
		const int n = MAX(p_spec.parallel_veins, 1);
		for (int k = 0; k < n; k++) {
			const float f = n == 1 ? 0.0f : (float(k) / (n - 1)) * 2.0f - 1.0f;
			const int root = pos.size();
			pos.push_back(Vector2(0.0f, base));
			parent.push_back(-1);
			int prev = root;
			for (int i = 1; i <= 60; i++) {
				const float y = Math::lerp(base, 0.985f, float(i) / 60);
				pos.push_back(Vector2(f * 0.82f * hw(y), y));
				parent.push_back(prev);
				prev = pos.size() - 1;
			}
		}
	} else if (p_spec.venation == VENATION_PALMATE) {
		const int primaries = 5;
		const int root = add_chain(Vector2(0, 0), Vector2(0, base), -1);
		for (int k = 0; k < primaries; k++) {
			const float a = Math::lerp(-1.1f, 1.1f, float(k) / (primaries - 1));
			const float len = 0.9f - 0.25f * Math::abs(a);
			Vector2 end(Math::sin(a) * len, base + Math::cos(a) * len);
			end.x = CLAMP(end.x, -hw(end.y) * 0.85f, hw(end.y) * 0.85f);
			add_chain(Vector2(0, base), end, root);
		}
	} else {
		add_chain(Vector2(0, 0), Vector2(0, 0.97f), -1); // The midrib.
	}
	if (p_spec.venation != VENATION_PARALLEL) {
		// Runions open venation: sources inside the blade, each pulling its nearest vein node.
		LocalVector<Vector2> sources;
		for (int tries = 0; tries < 20000 && sources.size() < 600; tries++) {
			const float draw_1 = r.randf();
			const float draw_2 = r.randf();
			const Vector2 s((draw_2 - 0.5f) * aspect, draw_1);
			if (Math::abs(s.x) < hw(s.y) * 0.95f && s.y > base) {
				sources.push_back(s);
			}
		}
		const float kill = 0.03f;
		const float cell = 0.04f;
		HashMap<Vector2i, LocalVector<int>> grid;
		auto key = [&](const Vector2 &p_p) { return Vector2i(int(Math::floor(p_p.x / cell)), int(Math::floor(p_p.y / cell))); };
		for (uint32_t i = 0; i < pos.size(); i++) {
			grid[key(pos[i])].push_back(i);
		}
		for (int iter = 0; iter < 160 && !sources.is_empty(); iter++) {
			HashMap<int, Vector2> pull;
			HashMap<int, int> pull_count;
			LocalVector<Vector2> alive;
			for (const Vector2 &s : sources) {
				// Nearest node, searching rings of cells outwards.
				const Vector2i c = key(s);
				int best = -1;
				float best_d = 1e9f;
				for (int ring = 0; ring < 30 && best < 0; ring++) {
					for (int dy = -ring; dy <= ring; dy++) {
						for (int dx = -ring; dx <= ring; dx++) {
							if (MAX(Math::abs(dx), Math::abs(dy)) != ring) {
								continue;
							}
							const LocalVector<int> *cellv = grid.getptr(c + Vector2i(dx, dy));
							if (!cellv) {
								continue;
							}
							for (int ni : *cellv) {
								const float d = pos[ni].distance_squared_to(s);
								if (d < best_d) {
									best_d = d;
									best = ni;
								}
							}
						}
					}
					if (best >= 0) {
						// One more ring can hold a nearer node.
						const int ring2 = ring + 1;
						for (int dy = -ring2; dy <= ring2; dy++) {
							for (int dx = -ring2; dx <= ring2; dx++) {
								if (MAX(Math::abs(dx), Math::abs(dy)) != ring2) {
									continue;
								}
								const LocalVector<int> *cellv = grid.getptr(c + Vector2i(dx, dy));
								if (!cellv) {
									continue;
								}
								for (int ni : *cellv) {
									const float d = pos[ni].distance_squared_to(s);
									if (d < best_d) {
										best_d = d;
										best = ni;
									}
								}
							}
						}
					}
				}
				if (best < 0) {
					continue;
				}
				if (best_d < kill * kill) {
					continue; // Reached: the source dies.
				}
				alive.push_back(s);
				pull[best] = (pull.has(best) ? pull[best] : Vector2()) + (s - pos[best]).normalized();
				pull_count[best] = (pull_count.has(best) ? pull_count[best] : 0) + 1;
			}
			sources = alive;
			if (pull.is_empty()) {
				break;
			}
			for (const KeyValue<int, Vector2> &kv : pull) {
				if (kv.value.length_squared() < 1e-8f) {
					continue;
				}
				// Veins lean towards the tip, as the blade grows from its base (Runions et al.'s
				// marginal growth, approximated by a bias instead of a growing blade).
				const Vector2 np = pos[kv.key] + (kv.value.normalized() + Vector2(0.0f, 0.55f)).normalized() * step;
				pos.push_back(np);
				parent.push_back(kv.key);
				grid[key(np)].push_back(pos.size() - 1);
			}
		}
	}
	// Murray's law, from the tips back: r^3 = r_tip^3 + sum of the children's r^3.
	const int nn = pos.size();
	LocalVector<float> r3;
	r3.resize(nn);
	const float tip = 0.0011f;
	for (int i = 0; i < nn; i++) {
		r3[i] = tip * tip * tip;
	}
	for (int i = nn - 1; i >= 0; i--) {
		if (parent[i] >= 0) {
			r3[parent[i]] += r3[i];
		}
	}
	// Raster the veins into the leaf's UV space: u across the row's own width, v along the length.
	LocalVector<float> vein;
	vein.resize(res * res);
	for (float &v : vein) {
		v = 0.0f;
	}
	const float max_r = 0.0065f;
	for (int i = 0; i < nn; i++) {
		if (parent[i] < 0) {
			continue;
		}
		const float rad = MIN(Math::pow(r3[i], 1.0f / 3.0f), max_r);
		const Vector2 a = pos[parent[i]];
		const Vector2 b = pos[i];
		const int stamps = MAX(int(a.distance_to(b) / (0.5f / res)) + 1, 2);
		for (int k = 0; k < stamps; k++) {
			const Vector2 p = a.lerp(b, float(k) / (stamps - 1));
			const float u = 0.5f + p.x / aspect;
			const float ru = rad / aspect * res + 0.6f;
			const float rv = rad * res + 0.6f;
			const int cx = int(u * res);
			const int cy = int(p.y * res);
			for (int y = int(cy - rv - 1); y <= int(cy + rv + 1); y++) {
				for (int x = int(cx - ru - 1); x <= int(cx + ru + 1); x++) {
					if (x < 0 || y < 0 || x >= res || y >= res) {
						continue;
					}
					const float dx = (x + 0.5f - u * res) / ru;
					const float dy = (y + 0.5f - p.y * res) / rv;
					const float d = Math::sqrt(dx * dx + dy * dy);
					const float cov = CLAMP(1.2f - d, 0.0f, 1.0f) * MIN(1.0f, rad / 0.004f + 0.35f);
					float &vv = vein[y * res + x];
					vv = MAX(vv, cov);
				}
			}
		}
	}
	// A blurred copy: the blade rises between veins (puckering) and shades the areoles.
	LocalVector<float> blur;
	blur.resize(res * res);
	{
		LocalVector<float> tmp;
		tmp.resize(res * res);
		const int k = MAX(res / 64, 2);
		for (int y = 0; y < res; y++) {
			for (int x = 0; x < res; x++) {
				float s = 0.0f;
				for (int i = -k; i <= k; i++) {
					s += vein[y * res + CLAMP(x + i, 0, res - 1)];
				}
				tmp[y * res + x] = s / (2 * k + 1);
			}
		}
		for (int y = 0; y < res; y++) {
			for (int x = 0; x < res; x++) {
				float s = 0.0f;
				for (int i = -k; i <= k; i++) {
					s += tmp[CLAMP(y + i, 0, res - 1) * res + x];
				}
				blur[y * res + x] = s / (2 * k + 1);
			}
		}
	}
	// Blemishes: a few small spots.
	LocalVector<Vector3> spots;
	const int nspots = int(p_spec.spots * 12.0f * r.randf());
	for (int i = 0; i < nspots; i++) {
		const float sy = 0.15f + 0.8f * r.randf();
		const float sx = 0.5f + (r.randf() * 2.0f - 1.0f) * 0.8f * hw(sy) / aspect;
		spots.push_back(Vector3(sx, sy, 0.006f + 0.014f * r.randf()));
	}
	Vector<uint8_t> alb, nor, bl;
	alb.resize(res * res * 3);
	nor.resize(res * res * 3);
	bl.resize(res * res * 3);
	uint8_t *aw = alb.ptrw();
	uint8_t *nw = nor.ptrw();
	uint8_t *bw = bl.ptrw();
	LocalVector<float> height;
	height.resize(res * res);
	LocalVector<uint8_t> inside;
	inside.resize(res * res);
	const uint32_t ns = p_seed * 31u + 5u;
	for (int y = 0; y < res; y++) {
		const float v = (y + 0.5f) / res;
		const float w = hw_lobed(v);
		for (int x = 0; x < res; x++) {
			const float u = (x + 0.5f) / res;
			const int i = y * res + x;
			const float vn = vein[i];
			const float bv = blur[i];
			const float px = (u - 0.5f) * aspect; // Blade units, like the veins.
			const float n1 = tex_fbm(px * 14.0f + 3.1f, v * 14.0f, ns);
			const float n2 = tex_noise(px * 60.0f, v * 60.0f, ns + 3);
			// Distance to the margin, in blade units (negative outside the outline).
			const float margin = w - Math::abs(px);
			Color c = p_spec.lamina;
			// Colour drift over the blade: lighter, yellower patches and darker ones.
			c = c.lerp(c * 1.15f + Color(0.02f, 0.02f, 0.0f), CLAMP((n1 - 0.45f) * 1.2f, 0.0f, 1.0f));
			c *= 0.88f + 0.12f * n2;
			// Areoles (the blade between veins) a touch darker than where veins run.
			c *= 0.9f + 0.1f * MIN(bv * 3.0f, 1.0f);
			c = c.lerp(p_spec.vein, vn * (p_spec.venation == VENATION_PARALLEL ? 0.3f : 0.6f));
			if (p_spec.base_tint.a > 0.0f) {
				c = c.lerp(Color(p_spec.base_tint.r, p_spec.base_tint.g, p_spec.base_tint.b), p_spec.base_tint.a * (1.0f - Math::smoothstep(0.0f, 0.35f, v)));
			}
			if (p_spec.chevron > 0.0f) {
				// White clover's pale V: a band a little past the middle, pointing to the base.
				const float cv = 0.5f + Math::abs(px) / aspect * 0.5f;
				const float band = 1.0f - Math::smoothstep(0.03f, 0.07f, Math::abs(v - cv));
				c = c.lerp(Color(0.6f, 0.7f, 0.5f), band * p_spec.chevron * (0.7f + 0.3f * n2));
			}
			// Dry, yellowed margins and tip, patchy.
			const float dry = p_spec.yellowing * (1.0f - Math::smoothstep(0.0f, 0.006f + 0.012f * n1, margin)) * Math::smoothstep(0.35f, 0.7f, n1 + 0.25f * v);
			c = c.lerp(Color(0.55f, 0.48f, 0.18f), CLAMP(dry, 0.0f, 0.85f));
			for (const Vector3 &sp : spots) {
				const float d = Vector2((u - sp.x) * aspect, v - sp.y).length();
				if (d < sp.z) {
					const float f = 1.0f - Math::smoothstep(float(sp.z) * 0.5f, float(sp.z), d);
					c = c.lerp(Color(0.32f, 0.25f, 0.1f), f * 0.8f);
				}
			}
			aw[i * 3 + 0] = uint8_t(CLAMP(c.get_r8(), 0, 255));
			aw[i * 3 + 1] = uint8_t(CLAMP(c.get_g8(), 0, 255));
			aw[i * 3 + 2] = uint8_t(CLAMP(c.get_b8(), 0, 255));
			// Translucency: thin blade glows, veins block, as through a real leaf against the sun. BACKLIGHT is the
			// transmittance as a share of the albedo (the light shader multiplies it by the albedo), so it is the
			// measured transmittance over reflectance: a fresh leaf transmits about as much as it reflects, a little
			// less where chlorophyll absorbs (PROSPECT spectra, Jacquemoud and Ustin 2019: about 0.55, 0.85 and 0.35 in
			// red, green and blue; as the trees' leaves, tree_generator.cpp). The old c * 0.8 was the albedo squared,
			// 1 to 2 percent, and backlit leaves read near black. Dry margins and spots let less through.
			// Dry tissue (red over green past fresh green's ~0.6) lets through 70% less, as the shader's dead tissue.
			const float dry_t = 1.0f - 0.7f * CLAMP((c.r / MAX(c.g, 1e-3f) - 0.7f) / 0.45f, 0.0f, 1.0f);
			const Color tb = Color(0.55f, 0.85f, 0.35f) * (1.0f - 0.65f * vn) * (0.8f + 0.2f * n1) * dry_t;
			bw[i * 3 + 0] = uint8_t(CLAMP(int(tb.r * 255.0f), 0, 255));
			bw[i * 3 + 1] = uint8_t(CLAMP(int(tb.g * 255.0f), 0, 255));
			bw[i * 3 + 2] = uint8_t(CLAMP(int(tb.b * 255.0f), 0, 255));
			height[i] = -0.9f * vn + 0.35f * (1.0f - MIN(bv * 3.0f, 1.0f)) + 0.15f * n2;
			inside[i] = margin >= 0.0f;
		}
	}
	// Normal map from the height (tangent space, Godot's +Y up convention: up in the image, where V falls).
	const float strength = 2.2f;
	for (int y = 0; y < res; y++) {
		for (int x = 0; x < res; x++) {
			const float hl = height[y * res + MAX(x - 1, 0)];
			const float hr = height[y * res + MIN(x + 1, res - 1)];
			const float hd = height[MAX(y - 1, 0) * res + x];
			const float hu = height[MIN(y + 1, res - 1) * res + x];
			const Vector3 n = Vector3((hl - hr) * strength, (hu - hd) * strength, 1.0f).normalized();
			const int i = y * res + x;
			nw[i * 3 + 0] = uint8_t(CLAMP(int((n.x * 0.5f + 0.5f) * 255.0f), 0, 255));
			nw[i * 3 + 1] = uint8_t(CLAMP(int((n.y * 0.5f + 0.5f) * 255.0f), 0, 255));
			nw[i * 3 + 2] = uint8_t(CLAMP(int((n.z * 0.5f + 0.5f) * 255.0f), 0, 255));
		}
	}
	TextureSet set;
	Ref<Image> ai = Image::create_from_data(res, res, false, Image::FORMAT_RGB8, alb);
	Ref<Image> ni = Image::create_from_data(res, res, false, Image::FORMAT_RGB8, nor);
	Ref<Image> bi = Image::create_from_data(res, res, false, Image::FORMAT_RGB8, bl);
	ai->generate_mipmaps();
	ni->generate_mipmaps(true);
	bi->generate_mipmaps();
	set.albedo = _shared_plant_texture(ai, PLANT_TEXTURE_ALBEDO);
	set.normal = _shared_plant_texture(ni, PLANT_TEXTURE_NORMAL);
	set.backlight = _shared_plant_texture(bi, PLANT_TEXTURE_BACKLIGHT);
	_mean_leaf_light(alb, bl, inside, set.mean_albedo, set.mean_backlight);
	return set;
}

// Moss cushion surface: packed shoot tips seen from above, each a small star of leaves, bright
// at the tips and dark in the gaps between shoots. Tiles seamlessly (all drawing wraps).
PlantGenerator::TextureSet PlantGenerator::_bake_moss_texture(uint32_t p_seed) const {
	const int res = texture_size;
	RandomPCG r;
	r.seed(p_seed * 0x9E3779B97F4A7C15ull + 101);
	LocalVector<float> hgt;
	hgt.resize(res * res);
	for (float &v : hgt) {
		v = 0.0f;
	}
	LocalVector<float> tone;
	tone.resize(res * res);
	for (float &v : tone) {
		v = 0.5f;
	}
	const int shoots = res * res / 90;
	for (int i = 0; i < shoots; i++) {
		const float cx = r.randf() * res;
		const float cy = r.randf() * res;
		const float tip = 0.6f + 0.4f * r.randf();
		const float tn = r.randf();
		const int arms = 5 + int(r.randf() * 3.0f);
		const float a0 = r.randf() * Math::TAU;
		const float len = res / 64.0f * (1.4f + r.randf());
		for (int k = 0; k < arms; k++) {
			const float a = a0 + k * Math::TAU / arms + (r.randf() - 0.5f) * 0.4f;
			const int steps = int(len * 2.0f) + 1;
			for (int st = 0; st <= steps; st++) {
				const float t = float(st) / steps;
				const int x = int(Math::floor(cx + Math::cos(a) * len * t));
				const int y = int(Math::floor(cy + Math::sin(a) * len * t));
				const int ix = ((x % res) + res) % res;
				const int iy = ((y % res) + res) % res;
				const float hv = tip * (1.0f - 0.6f * t);
				if (hv > hgt[iy * res + ix]) {
					hgt[iy * res + ix] = hv;
					tone[iy * res + ix] = tn;
				}
			}
		}
	}
	Vector<uint8_t> alb, nor, bl;
	alb.resize(res * res * 3);
	nor.resize(res * res * 3);
	bl.resize(res * res * 3);
	uint8_t *aw = alb.ptrw();
	uint8_t *nw = nor.ptrw();
	uint8_t *bw = bl.ptrw();
	const Color base = leaf_color;
	for (int i = 0; i < res * res; i++) {
		const float h = hgt[i];
		const float t = tone[i];
		Color c = base * (0.25f + 0.95f * h);
		c = c.lerp(Color(base.r * 1.6f + 0.04f, base.g * 1.3f + 0.03f, base.b * 0.8f), h * t * 0.6f); // Fresh, yellower tips.
		if (preset == PRESET_PINCUSHION_MOSS) {
			// Leucobryum: the leaves' empty hyaline cells make the packed tips pale, glaucous, near white where dry,
			// with little dark between them.
			c = base * (0.6f + 0.55f * h);
			c = c.lerp(Color(base.r * 1.3f + 0.04f, base.g * 1.25f + 0.04f, base.b * 1.3f + 0.04f), h * t * 0.6f);
		}
		// The bytes are sRGB: scaled so the cushion's mean green albedo is about 0.06 linear,
		// inside the 0.05 to 0.1 measured for mosses (and the trees' moss shell), not 0.02.
		c *= 1.55f;
		if (preset == PRESET_REINDEER_LICHEN) {
			// Cladonia: a froth of pale hollow branchlets, grey-green with darker hollows only deep down;
			// lichen mats are among the brightest ground covers (visible albedo about 0.3 to 0.4).
			c = base * (0.78f + 0.3f * h);
			c = c.lerp(Color(base.r * 1.08f + 0.04f, base.g * 1.08f + 0.04f, base.b * 1.0f + 0.03f), h * t * 0.5f);
		}
		aw[i * 3 + 0] = uint8_t(CLAMP(c.get_r8(), 0, 255));
		aw[i * 3 + 1] = uint8_t(CLAMP(c.get_g8(), 0, 255));
		aw[i * 3 + 2] = uint8_t(CLAMP(c.get_b8(), 0, 255));
		const Color tb = c * h * 0.8f;
		bw[i * 3 + 0] = uint8_t(CLAMP(tb.get_r8(), 0, 255));
		bw[i * 3 + 1] = uint8_t(CLAMP(tb.get_g8(), 0, 255));
		bw[i * 3 + 2] = uint8_t(CLAMP(tb.get_b8(), 0, 255));
	}
	const float strength = 3.0f;
	for (int y = 0; y < res; y++) {
		for (int x = 0; x < res; x++) {
			const float hl = hgt[y * res + (x + res - 1) % res];
			const float hr = hgt[y * res + (x + 1) % res];
			const float hd = hgt[((y + res - 1) % res) * res + x];
			const float hu = hgt[((y + 1) % res) * res + x];
			const Vector3 n = Vector3((hl - hr) * strength, (hu - hd) * strength, 1.0f).normalized();
			const int i = y * res + x;
			nw[i * 3 + 0] = uint8_t(CLAMP(int((n.x * 0.5f + 0.5f) * 255.0f), 0, 255));
			nw[i * 3 + 1] = uint8_t(CLAMP(int((n.y * 0.5f + 0.5f) * 255.0f), 0, 255));
			nw[i * 3 + 2] = uint8_t(CLAMP(int((n.z * 0.5f + 0.5f) * 255.0f), 0, 255));
		}
	}
	TextureSet set;
	Ref<Image> ai = Image::create_from_data(res, res, false, Image::FORMAT_RGB8, alb);
	Ref<Image> ni = Image::create_from_data(res, res, false, Image::FORMAT_RGB8, nor);
	Ref<Image> bi = Image::create_from_data(res, res, false, Image::FORMAT_RGB8, bl);
	ai->generate_mipmaps();
	ni->generate_mipmaps(true);
	bi->generate_mipmaps();
	set.albedo = _shared_plant_texture(ai, PLANT_TEXTURE_ALBEDO);
	set.normal = _shared_plant_texture(ni, PLANT_TEXTURE_NORMAL);
	set.backlight = _shared_plant_texture(bi, PLANT_TEXTURE_BACKLIGHT);
	_mean_leaf_light(alb, bl, LocalVector<uint8_t>(), set.mean_albedo, set.mean_backlight);
	return set;
}

// One shader for every generated plant (docs/ideas/plant-generator.md, "Bending and wind").
// Vertex: the plant turns about its root by a bend that grows towards the tips (UV2.x, the wind
// weight baked per vertex), length-preserving like the grass blades: the wind's lean and gusts
// (WeatherMap3D, else GrassField3D's fallback wind), and bodies pressing it down through the grass
// trample field, which wins where it is set. Leaves add a small flutter (Sousa, "Vegetation
// Procedural Animation and Shading in Crysis", GPU Gems 3, 16: main bending plus detail bending).
// Fragment: leaf textures, back light, and the same wetness and snow lines as BaseMaterial3D.
// Card reduction (docs/ideas/vegetation-lod-streaming.md, "Cheaper plants"): each island of a
// leaf or petal surface is a card. Every vertex gets its card's pivot (the card's first vertex,
// where it is built from) and, packed in w, the card's length in millimetres plus a stable rank
// in [0, 1). The LODs keep the cards ranked below a half, a quarter and an eighth, at an error
// twice the size the plant shader has already shrunk the others away at (_plant_shader()).
// The poses a simpler drawing of a plant is measured in: at rest, and leaned to each side as far as the plant goes in a
// strong wind (_level_lean()). plant_pose() turns each vertex about its organ's foot by its own weight, so a straight blade
// curves, and one drawn straight at rest jumped by up to 8 px where its level came in.
static constexpr int LEVEL_POSES = 5;

static Vector3 _level_pose(const Vector3 &p_vertex, const Vector2 &p_uv2, int p_pose, float p_lean) {
	if (p_pose == 0 || p_uv2.x <= 0.0f) {
		return p_vertex;
	}
	const float turns = Math::floor(p_uv2.y);
	const float heading = (turns + 0.5f) / 1024.0f * float(Math::TAU);
	const float dist = (p_uv2.y - turns) * 2.0f;
	const Vector3 foot(Math::cos(heading) * dist, 0.0f, Math::sin(heading) * dist);
	const Vector3 axis = p_pose < 3 ? Vector3(1, 0, 0) : Vector3(0, 0, 1);
	const float angle = p_lean * MIN(float(p_uv2.x), 1.0f) * (p_pose % 2 ? 1.0f : -1.0f);
	return foot + (p_vertex - foot).rotated(axis, angle);
}

// A triangle with two of its corners in one place, in every pose: it covers no pixel and no ray meets it, but it costs its
// share of every pass. A blade's rows meet in two of them at each pointed end (_add_leaf()), which was a sixth of all the
// plants' triangles and half of a Yorkshire fog's florets.
static bool _empty_triangle(const Vector3 *p_verts, const Vector2 *p_uv2s, int p_a, int p_b, int p_c) {
	const int at[3] = { p_a, p_b, p_c };
	float edges[3];
	float longest = 0.0f;
	for (int k = 0; k < 3; k++) {
		edges[k] = p_verts[at[k]].distance_to(p_verts[at[(k + 1) % 3]]);
		longest = MAX(longest, edges[k]);
	}
	for (int k = 0; k < 3; k++) {
		if (edges[k] <= longest * 1e-4f && (!p_uv2s || p_uv2s[at[k]] == p_uv2s[at[(k + 1) % 3]])) {
			return true;
		}
	}
	return false;
}

static PackedInt32Array _without_empty_triangles(const PackedVector3Array &p_verts, const PackedVector2Array &p_uv2s, const PackedInt32Array &p_indices) {
	const Vector3 *vr = p_verts.ptr();
	const Vector2 *lean = p_uv2s.size() == p_verts.size() ? p_uv2s.ptr() : nullptr;
	const int *ix = p_indices.ptr();
	PackedInt32Array out;
	out.resize(p_indices.size());
	int *w = out.ptrw();
	int n = 0;
	for (int i = 0; i + 2 < p_indices.size(); i += 3) {
		if (!_empty_triangle(vr, lean, ix[i], ix[i + 1], ix[i + 2])) {
			w[n] = ix[i];
			w[n + 1] = ix[i + 1];
			w[n + 2] = ix[i + 2];
			n += 3;
		}
	}
	if (n == 0) {
		return p_indices; // A surface keeps a triangle.
	}
	out.resize(n);
	return out;
}

// One leaf card or petal as one triangle (_card_lods(), _feature_lods()): its three vertices appended to r_added, or
// false when its outline would move by more than p_max_error. p_roll (0 to 1) picks which way
// a cupped or closed piece's triangle faces; below 0 a closed piece is refused.
bool PlantGenerator::_card_triangle(const Builder &p_builder, const LocalVector<int> &p_tris, const LocalVector<int> &p_verts, int p_pivot, float p_max_error, float p_roll, CardSurface::Added &r_added, float &r_error) {
	const Vector3 *vr = p_builder.verts.ptr();
	const int *ix = p_builder.indices.ptr();
	Vector3 base = vr[p_pivot];
	int tip = p_pivot;
	for (int v : p_verts) {
		if (vr[v].distance_squared_to(base) > vr[tip].distance_squared_to(base)) {
			tip = v;
		}
	}
	Vector3 end = vr[tip];
	float length = end.distance_to(base);
	if (length < 1e-6f) {
		return false;
	}
	Vector3 axis = (end - base) / length;
	Vector3 facing;
	float area = 0.0f;
	HashMap<int, float> weight; // A third of the area of the triangles around each vertex.
	for (int t : p_tris) {
		const Vector3 cross = (vr[ix[t + 1]] - vr[ix[t]]).cross(vr[ix[t + 2]] - vr[ix[t]]);
		const float a = cross.length() * 0.5f;
		facing += cross * 0.5f;
		area += a;
		for (int k = 0; k < 3; k++) {
			weight[ix[t + k]] += a / 3.0f;
		}
	}
	if (area < 1e-12f) {
		return false;
	}
	const float open = MIN(float(facing.length()) / area, 1.0f); // 1: a flat sheet, 0: a closed body.
	if (open < 0.6f && p_roll < 0.0f) {
		return false; // Closed, or folded over itself: its area is not one side's.
	}
	Vector3 facing_normal; // Its shading normal, when it takes the facing of one of the piece's own triangles.
	if (open < 0.9f && p_roll >= 0.0f) {
		// A cup or a body faces many ways, one triangle a single way: it takes the facing of one of the piece's own
		// triangles, drawn by area, so a plant's many pieces together show what they did from every side.
		float left = p_roll * area;
		for (int t : p_tris) {
			const Vector3 way = (vr[ix[t + 1]] - vr[ix[t]]).cross(vr[ix[t + 2]] - vr[ix[t]]) * 0.5f;
			if (way.length() < area * 1e-4f) {
				continue; // No area to face with (a blade's rows meet at its tip in such triangles).
			}
			facing = way;
			facing_normal = p_builder.normals[ix[t]] + p_builder.normals[ix[t + 1]] + p_builder.normals[ix[t + 2]];
			left -= way.length();
			if (left <= 0.0f) {
				break;
			}
		}
		const Vector3 n = facing.normalized();
		Vector3 along = axis - n * axis.dot(n);
		if (along.length() < 0.2f) {
			along = n.cross(Math::abs(n.y) < 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0));
		}
		axis = along.normalized();
		// Through the piece's middle, as long as the piece is that way.
		Vector3 middle;
		for (const KeyValue<int, float> &E : weight) {
			middle += vr[E.key] * (E.value / area);
		}
		float lo = 0.0f, hi = 0.0f;
		for (const KeyValue<int, float> &E : weight) {
			const float x = (vr[E.key] - middle).dot(axis);
			lo = MIN(lo, x);
			hi = MAX(hi, x);
		}
		base = middle + axis * lo;
		end = middle + axis * hi;
		length = hi - lo;
		if (length < 1e-6f) {
			return false;
		}
	}
	Vector3 side = facing.cross(axis);
	if (side.length() < facing.length() * 0.1f) {
		return false; // Seen along its own length.
	}
	side.normalize();
	// A body shows, over all directions, a quarter of its surface on average and a sheet half of its one side (Cauchy's
	// formula): the triangle takes half a closed body's surface, three quarters of a bowl's, all of a sheet's.
	// A leaf (p_roll below 0) keeps its area however it is folded.
	const float shown = open < 0.9f && p_roll >= 0.0f ? 0.5f + 0.5f * open : 1.0f;
	// Means and spreads over the leaf, along (x) and across (y).
	float mx = 0.0f, my = 0.0f;
	for (const KeyValue<int, float> &E : weight) {
		mx += E.value * (vr[E.key] - base).dot(axis) / area;
		my += E.value * (vr[E.key] - base).dot(side) / area;
	}
	float xx = 0.0f, xy = 0.0f, yy = 0.0f;
	for (const KeyValue<int, float> &E : weight) {
		const float x = (vr[E.key] - base).dot(axis) - mx;
		const float y = (vr[E.key] - base).dot(side) - my;
		xx += E.value * x * x;
		xy += E.value * x * y;
		yy += E.value * y * y;
	}
	const float half = area * shown / length;
	const bool wide_base = mx < length * 0.5f;
	Vector3 at[3];
	int source[3];
	if (wide_base) {
		at[0] = base - side * half;
		at[1] = end;
		at[2] = base + side * half;
		source[0] = p_pivot;
		source[1] = tip;
		source[2] = p_pivot;
	} else {
		at[0] = base;
		at[1] = end - side * half;
		at[2] = end + side * half;
		source[0] = p_pivot;
		source[1] = tip;
		source[2] = tip;
	}
	if ((at[1] - at[0]).cross(at[2] - at[0]).dot(facing) < 0.0f) {
		SWAP(at[1], at[2]);
		SWAP(source[1], source[2]);
	}
	float error = 0.0f;
	const Vector2 *lean = p_builder.uv2s.ptr();
	for (int pose = 0; pose < LEVEL_POSES; pose++) {
		const Face3 face(_level_pose(at[0], lean[source[0]], pose, p_builder.lean), _level_pose(at[1], lean[source[1]], pose, p_builder.lean), _level_pose(at[2], lean[source[2]], pose, p_builder.lean));
		for (const KeyValue<int, float> &E : weight) {
			const Vector3 v = _level_pose(vr[E.key], lean[E.key], pose, p_builder.lean);
			error = MAX(error, float(v.distance_to(face.get_closest_point_to(v))));
		}
	}
	for (int k = 0; k < 3; k++) {
		float d = 1e20f;
		for (int t : p_tris) {
			const Face3 leaf(vr[ix[t]], vr[ix[t + 1]], vr[ix[t + 2]]);
			if (leaf.get_area() > area * 1e-3f) { // A blade's rows meet at its tip in triangles with no area.
				d = MIN(d, float(at[k].distance_to(leaf.get_closest_point_to(at[k]))));
			}
		}
		error = MAX(error, d);
	}
	if (error > p_max_error) {
		return false;
	}
	// A plane fitted by area over the leaf, held to the range its vertices span.
	const float det = xx * yy - xy * xy;
	auto fit = [&](auto p_get, float r_out[3]) {
		float mean = 0.0f, lo = 1e20f, hi = -1e20f;
		for (const KeyValue<int, float> &E : weight) {
			const float f = p_get(E.key);
			mean += E.value * f / area;
			lo = MIN(lo, f);
			hi = MAX(hi, f);
		}
		float fx = 0.0f, fy = 0.0f;
		for (const KeyValue<int, float> &E : weight) {
			const float f = p_get(E.key) - mean;
			fx += E.value * f * ((vr[E.key] - base).dot(axis) - mx);
			fy += E.value * f * ((vr[E.key] - base).dot(side) - my);
		}
		const float gx = det > 1e-24f ? (fx * yy - fy * xy) / det : 0.0f;
		const float gy = det > 1e-24f ? (fy * xx - fx * xy) / det : 0.0f;
		for (int k = 0; k < 3; k++) {
			r_out[k] = CLAMP(mean + gx * (float((at[k] - base).dot(axis)) - mx) + gy * (float((at[k] - base).dot(side)) - my), lo, hi);
		}
	};
	float n[3][3], uv[2][3], col[4][3];
	for (int a = 0; a < 3; a++) {
		fit([&](int v) { return float(p_builder.normals[v][a]); }, n[a]);
	}
	for (int a = 0; a < 2; a++) {
		fit([&](int v) { return float(p_builder.uvs[v][a]); }, uv[a]);
	}
	for (int a = 0; a < 4; a++) {
		fit([&](int v) { return p_builder.colors[v].components[a]; }, col[a]);
	}
	for (int k = 0; k < 3; k++) {
		// The fitted normals of a body point out of its rim, across the triangle: it shaded dark.
		const Vector3 normal = facing_normal != Vector3() ? facing_normal : Vector3(n[0][k], n[1][k], n[2][k]);
		r_added.source.push_back(source[k]);
		r_added.verts.push_back(at[k]);
		r_added.normals.push_back(normal.length_squared() > 1e-8f ? normal.normalized() : p_builder.normals[source[k]]);
		r_added.uvs.push_back(Vector2(uv[0][k], uv[1][k]));
		r_added.uv2s.push_back(p_builder.uv2s[source[k]]); // Wind weight and packed organ base: the vertex's own.
		r_added.colors.push_back(Color(col[0][k], col[1][k], col[2][k], col[3][k]));
	}
	r_error = error;
	return true;
}

// A leaf surface's blades: rows of three vertices (margin, midrib, margin), four triangles between two of them, as
// _add_blade() lays them.
struct PlantGenerator::CardBlades {
	const int *ix = nullptr;
	const Vector3 *vr = nullptr;
	const Vector2 *lean = nullptr;
	float full_lean = 0.0f;
	const LocalVector<LocalVector<int>> *tris = nullptr; // Per card, the first index of each of its triangles.
	struct Blade {
		int first = -1; // Its first vertex, or -1: not such a blade.
		int rows = 0;
		bool flipped = false;
	};
	LocalVector<Blade> blades;
	static constexpr int GAP[12] = { 0, 1, 3, 1, 4, 3, 1, 2, 4, 2, 5, 4 };

	float area_of(int p_a, int p_b, int p_c) const {
		return 0.5f * float((vr[p_b] - vr[p_a]).cross(vr[p_c] - vr[p_a]).length());
	}
	float card_area(int p_card) const {
		float area = 0.0f;
		for (int t : (*tris)[p_card]) {
			area += area_of(ix[t], ix[t + 1], ix[t + 2]);
		}
		return area;
	}
	// The strip between two rows.
	float span_area(const Blade &p_blade, int p_from, int p_to) const {
		const int v[2] = { p_blade.first + p_from * 3, p_blade.first + p_to * 3 };
		float area = 0.0f;
		for (int t = 0; t < 12; t += 3) {
			area += area_of(v[GAP[t] / 3] + GAP[t] % 3, v[GAP[t + 1] / 3] + GAP[t + 1] % 3, v[GAP[t + 2] / 3] + GAP[t + 2] % 3);
		}
		return area;
	}

	CardBlades(const Builder &p_builder, const LocalVector<LocalVector<int>> &p_tris) :
			ix(p_builder.indices.ptr()), vr(p_builder.verts.ptr()), lean(p_builder.uv2s.ptr()), full_lean(p_builder.lean), tris(&p_tris) {
		blades.resize(p_tris.size());
		for (uint32_t c = 0; c < p_tris.size(); c++) {
			const LocalVector<int> &card = p_tris[c];
			if (card.size() < 8 || card.size() % 4 != 0) {
				continue;
			}
			const int first = ix[card[0]];
			const bool flipped = ix[card[0] + 1] != first + 1;
			bool is_blade = true;
			for (uint32_t t = 0; t < card.size() && is_blade; t++) {
				for (int k = 0; k < 3; k++) {
					is_blade = is_blade && ix[card[t] + (flipped && k > 0 ? 3 - k : k)] == first + int(t / 4) * 3 + GAP[(t % 4) * 3 + k];
				}
			}
			if (is_blade) {
				blades[c].first = first;
				blades[c].rows = card.size() / 4 + 1;
				blades[c].flipped = flipped;
			}
		}
	}

	// Whether the margins and the midrib between two rows stay within the error of straight lines, in every pose.
	bool span_fits(const Blade &p_blade, int p_from, int p_to, float p_error) const {
		for (int pose = 0; pose < LEVEL_POSES; pose++) {
			for (int side = 0; side < 3; side++) {
				const int ia = p_blade.first + p_from * 3 + side, ib = p_blade.first + p_to * 3 + side;
				const Vector3 a = _level_pose(vr[ia], lean[ia], pose, full_lean);
				const Vector3 b = _level_pose(vr[ib], lean[ib], pose, full_lean);
				for (int v = ia + 3; v < ib; v += 3) {
					const Vector3 p = _level_pose(vr[v], lean[v], pose, full_lean);
					if (p.distance_to(Geometry3D::get_closest_point_to_segment(p, a, b)) > p_error) {
						return false;
					}
				}
			}
		}
		return true;
	}

	// The card with only the rows its bend and outline need within the error: the longest span that stays within it, row
	// after row (polygonal approximation, Imai and Iri 1988), on the two margins and the midrib at once. A span may lose
	// or gain its share of a tenth of the card's area, by the rows it covers, so a blade narrower than the error keeps its
	// width, and the narrow tip of a wide leaf may go straight.
	void draw(int p_card, float p_error, LocalVector<int> &r_out) const {
		const Blade &blade = blades[p_card];
		if (blade.first < 0) {
			for (int t : (*tris)[p_card]) {
				if (_empty_triangle(vr, lean, ix[t], ix[t + 1], ix[t + 2])) {
					continue;
				}
				r_out.push_back(ix[t]);
				r_out.push_back(ix[t + 1]);
				r_out.push_back(ix[t + 2]);
			}
			return;
		}
		const float slack = 0.1f * card_area(p_card) / float(blade.rows - 1);
		for (int from = 0; from + 1 < blade.rows;) {
			int to = from + 1;
			float held = span_area(blade, from, to);
			for (int r = from + 2; r < blade.rows; r++) {
				held += span_area(blade, r - 1, r);
				if (Math::abs(span_area(blade, from, r) - held) <= slack * float(r - from) && span_fits(blade, from, r, p_error)) {
					to = r;
				}
			}
			const int v[2] = { blade.first + from * 3, blade.first + to * 3 };
			for (int t = 0; t < 12; t += 3) {
				int corner[3];
				for (int k = 0; k < 3; k++) {
					const int g = GAP[t + (blade.flipped && k > 0 ? 3 - k : k)];
					corner[k] = v[g / 3] + g % 3;
				}
				if (!_empty_triangle(vr, lean, corner[0], corner[1], corner[2])) {
					r_out.push_back(corner[0]);
					r_out.push_back(corner[1]);
					r_out.push_back(corner[2]);
				}
			}
			from = to;
		}
	}
};

// The levels before every card is one triangle, or flat where none is (_card_lods()): each card is drawn as its one
// triangle where that lies within the level's error, else flat where that does, else as a blade with the rows it needs.
// A whole level waits for the worst card of the plant: a silver grass drew its blades' 40 triangles each until 10 cm (90 m
// at 1080p), a raspberry its leaflets' 56 until 1.6 cm, and dead leaves on the ground kept four each until 1.6 cm where
// most needed one from a third of that. Choosing card by card is what Nanite does by cluster (Karis et al. 2021) and
// NVIDIA's foliage simplifier by feature (HPG 2026). No leaf is dropped. Returns the last level's index count.
int PlantGenerator::_card_row_lods(const CardBlades &p_blades, int p_indices, float p_until, const CardDrawings &p_flat, float p_flat_from, const CardDrawings &p_one, CardSurface &r_cards) {
	// Up to the first level there is, or is to come: the shadow mesh reads the levels as ever fewer triangles.
	float until = p_until;
	for (const KeyValue<Variant, Variant> &E : r_cards.lods) {
		until = MIN(until, float(E.key));
	}
	int prev = p_indices;
	Dictionary lods; // In the order of their errors: the shadow mesh reads them so.
	LocalVector<int> out;
	LocalVector<float> errors;
	for (float error = 0.00025f; error < until * 0.8f && error < 0.5f; error *= 1.25f) {
		errors.push_back(error);
	}
	if (p_flat_from > 0.0f && p_flat_from < until) {
		errors.push_back(p_flat_from); // Where the last of them goes flat.
		errors.sort();
	}
	for (const float error : errors) {
		out.clear();
		for (uint32_t c = 0; c < p_flat.errors.size(); c++) {
			if (!p_one.errors.is_empty() && p_one.errors[c] <= error) {
				p_one.draw(c, out);
				continue;
			}
			// Its rows, or flat, whichever is fewer: one that keeps its rows in the flat level needs ever fewer past it.
			const uint32_t from = out.size();
			p_blades.draw(c, error, out);
			if ((error >= p_flat_from || p_flat.errors[c] <= error) && p_flat.start[c + 1] - p_flat.start[c] < int(out.size() - from)) {
				out.resize(from);
				p_flat.draw(c, out);
			}
		}
		if (int(out.size()) <= prev * 4 / 5) {
			PackedInt32Array lod;
			lod.resize(out.size());
			memcpy(lod.ptrw(), out.ptr(), sizeof(int32_t) * out.size());
			lods[error] = lod;
			prev = out.size();
		}
	}
	// A first level that saves next to nothing over the last of these is not worth its key.
	if (!lods.is_empty() && r_cards.lods.has(until) && PackedInt32Array(r_cards.lods[until]).size() * 10 >= prev * 9) {
		r_cards.lods.erase(until);
	}
	lods.merge(r_cards.lods);
	r_cards.lods = lods;
	return prev;
}

bool PlantGenerator::_card_lods(const Builder &p_builder, CardSurface &r_cards) const {
	const int nv = p_builder.verts.size();
	const int ni = p_builder.indices.size();
	int full = 0; // The indices the surface keeps: generate() leaves its empty triangles out.
	LocalVector<int> parent;
	parent.resize(nv);
	for (int i = 0; i < nv; i++) {
		parent[i] = i;
	}
	auto find = [&](int x) {
		while (parent[x] != x) {
			parent[x] = parent[parent[x]];
			x = parent[x];
		}
		return x;
	};
	const int *ix = p_builder.indices.ptr();
	for (int i = 0; i < ni; i += 3) {
		const int a = find(ix[i]);
		const int b = find(ix[i + 1]);
		const int c = find(ix[i + 2]);
		parent[b] = a;
		parent[find(c)] = a;
		full += _empty_triangle(p_builder.verts.ptr(), p_builder.uv2s.ptr(), ix[i], ix[i + 1], ix[i + 2]) ? 0 : 3;
	}
	// Cards in the order of their first vertex: the root of each island is its smallest index.
	HashMap<int, int> card_of_root;
	LocalVector<int> card_pivot;
	LocalVector<float> card_len;
	LocalVector<int> card_of;
	card_of.resize(nv);
	const Vector3 *vr = p_builder.verts.ptr();
	for (int i = 0; i < nv; i++) {
		const int r = find(i);
		int *c = card_of_root.getptr(r);
		if (!c) {
			card_of_root.insert(r, card_pivot.size());
			card_pivot.push_back(i);
			card_len.push_back(0.0f);
			c = card_of_root.getptr(r);
		}
		card_of[i] = *c;
		card_len[*c] = MAX(card_len[*c], vr[i].distance_to(vr[card_pivot[*c]]));
	}
	const int cards = card_pivot.size();
	if (cards < 24) {
		return false; // A few big leaves: meshoptimizer's chain is fine.
	}
	LocalVector<float> rank;
	rank.resize(cards);
	float mean_len = 0.0f;
	for (int c = 0; c < cards; c++) {
		// A Weyl sequence: even shares at every keep, unlike a hash.
		rank[c] = Math::fmod(0.5f + float(c) * 0.6180339887f, 1.0f);
		mean_len += card_len[c];
	}
	mean_len /= float(cards);
	PackedFloat32Array custom;
	custom.resize(nv * 4);
	float *cw = custom.ptrw();
	for (int i = 0; i < nv; i++) {
		const int c = card_of[i];
		const Vector3 &p = vr[card_pivot[c]];
		cw[i * 4 + 0] = p.x;
		cw[i * 4 + 1] = p.y;
		cw[i * 4 + 2] = p.z;
		cw[i * 4 + 3] = Math::floor(CLAMP(card_len[c] * 1000.0f, 1.0f, 100000.0f)) + MIN(rank[c], 0.999f);
	}
	r_cards.custom = custom;
	// Levels at errors from an eighth of a card up: each keeps the cards the shader still draws
	// there (a half of them at an error of one card length, an eighth at four). The kept cards are
	// not simplified further: meshoptimizer collapses any blade narrower than the error, so at an
	// error of a card length every narrow leaf (bamboo, 0.5 to 1.2 cm wide) vanished and far crowns
	// went bare while the shader still grew the survivors to hold the area.
	// Each card also flattened to four triangles (base, the two widest points with the midrib between, tip), on its own vertices so every
	// attribute holds: a leaf's bend and fold are under a pixel once the level's error covers them, and the leaf
	// keeps its place, length and width (a geometric LOD by screen size: no leaf is dropped for it). Its error is
	// the farthest any card's vertex lies from its two triangles; Godot switches to it when that error is under
	// mesh_lod threshold_pixels (1 by default). Cards of four triangles or fewer keep theirs.
	LocalVector<LocalVector<int>> card_tris;
	card_tris.resize(cards);
	for (int i = 0; i < ni; i += 3) {
		card_tris[card_of[ix[i]]].push_back(i);
	}
	LocalVector<LocalVector<int>> card_verts;
	card_verts.resize(cards);
	for (int i = 0; i < nv; i++) {
		card_verts[card_of[i]].push_back(i);
	}
	LocalVector<int> flat; // Indices of the flattened cards, card by card.
	LocalVector<int> flat_start; // Each card's first index in flat.
	flat_start.resize(cards + 1);
	auto keep_whole = [&](const LocalVector<int> &p_tris) {
		for (int t : p_tris) {
			if (!_empty_triangle(vr, p_builder.uv2s.ptr(), ix[t], ix[t + 1], ix[t + 2])) {
				flat.push_back(ix[t]);
				flat.push_back(ix[t + 1]);
				flat.push_back(ix[t + 2]);
			}
		}
	};
	float flat_error = 0.0f;
	LocalVector<float> flat_errors; // Each card's own.
	flat_errors.resize(cards);
	for (int c = 0; c < cards; c++) {
		flat_errors[c] = 0.0f;
		flat_start[c] = flat.size();
		const LocalVector<int> &tris = card_tris[c];
		const LocalVector<int> &vs = card_verts[c];
		if (tris.size() <= 2 || vs.size() < 4) {
			keep_whole(tris);
			continue;
		}
		const int pv = card_pivot[c];
		const Vector3 base = vr[pv];
		int tip = pv;
		for (int v : vs) {
			if (vr[v].distance_squared_to(base) > vr[tip].distance_squared_to(base)) {
				tip = v;
			}
		}
		const Vector3 axis = (vr[tip] - base).normalized();
		// The card's facing, from its own triangles, to keep the winding.
		Vector3 facing;
		for (int t : tris) {
			facing += (vr[ix[t + 1]] - vr[ix[t]]).cross(vr[ix[t + 2]] - vr[ix[t]]);
		}
		Vector3 side = facing.cross(axis);
		if (side.length_squared() < 1e-12f) {
			side = axis.cross(Vector3(0, 1, 0));
		}
		side.normalize();
		int lv = pv, rv = pv;
		float lo = 0.0f, hi = 0.0f;
		for (int v : vs) {
			const float o = (vr[v] - base).dot(side);
			if (o > hi) {
				hi = o;
				lv = v;
			}
			if (o < lo) {
				lo = o;
				rv = v;
			}
		}
		if (lv == pv || rv == pv || lv == tip || rv == tip) {
			keep_whole(tris);
			continue;
		}
		// The midrib vertex of the widest row (nearest the middle of the two widest points) stays: the blade's
		// normals are cupped toward its edges, and without the midrib's own normal the whole leaf shaded darker.
		const Vector3 wide_mid = (vr[lv] + vr[rv]) * 0.5f;
		int mid = pv;
		for (int v : vs) {
			if (v != lv && v != rv && vr[v].distance_squared_to(wide_mid) < vr[mid].distance_squared_to(wide_mid)) {
				mid = v;
			}
		}
		if (mid == pv || mid == tip || tris.size() <= 4) {
			keep_whole(tris);
			continue;
		}
		int tri[12] = { pv, lv, mid, lv, tip, mid, pv, mid, rv, mid, tip, rv };
		if ((vr[lv] - base).cross(vr[tip] - base).dot(facing) < 0.0f) {
			for (int k = 0; k < 12; k += 3) {
				SWAP(tri[k + 1], tri[k + 2]);
			}
		}
		for (int k = 0; k < 12; k++) {
			flat.push_back(tri[k]);
		}
		const Vector2 *lean = p_builder.uv2s.ptr();
		for (int pose = 0; pose < LEVEL_POSES; pose++) {
			Face3 fs[4];
			for (int k = 0; k < 12; k++) {
				fs[k / 3].vertex[k % 3] = _level_pose(vr[tri[k]], lean[tri[k]], pose, p_builder.lean);
			}
			for (int v : vs) {
				const Vector3 p = _level_pose(vr[v], lean[v], pose, p_builder.lean);
				float d = 1e20f;
				for (const Face3 &f : fs) {
					d = MIN(d, p.distance_to(f.get_closest_point_to(p)));
				}
				flat_errors[c] = MAX(flat_errors[c], d);
			}
		}
	}
	flat_start[cards] = flat.size();
	// A long bent blade has its widest points across the bend: four triangles between them held up to 14 times its area (a
	// silver grass 6), and far grasses stood thicker than near ones. Such a blade keeps the rows its bend needs instead.
	const CardBlades blades(p_builder, card_tris);
	LocalVector<float> row_errors; // From where on _card_row_lods() may take a card's flat drawing.
	row_errors.resize(cards);
	{
		LocalVector<uint8_t> bent;
		bent.resize(cards);
		bool any = false;
		for (int c = 0; c < cards; c++) {
			float area = 0.0f;
			for (int k = flat_start[c]; k < flat_start[c + 1]; k += 3) {
				area += blades.area_of(flat[k], flat[k + 1], flat[k + 2]);
			}
			const float whole = blades.card_area(c);
			// One with its widest point at its foot, or bent all to one side, has no such outline and came back whole.
			bent[c] = area > 1.1f * whole || (blades.blades[c].first >= 0 && flat_start[c + 1] - flat_start[c] > 12);
			row_errors[c] = area >= 0.9f * whole ? flat_errors[c] : 1e20f; // A wide leaf loses more to the flat outline: only from the flat level on.
			any = any || bent[c];
			flat_error = bent[c] ? flat_error : MAX(flat_error, flat_errors[c]);
		}
		if (any) {
			flat_error = MAX(flat_error, mean_len / 16.0f);
			LocalVector<int> out;
			for (int c = 0; c < cards; c++) {
				const int start = out.size();
				if (bent[c]) {
					blades.draw(c, flat_error, out);
					row_errors[c] = 1e20f;
				} else {
					for (int k = flat_start[c]; k < flat_start[c + 1]; k++) {
						out.push_back(flat[k]);
					}
				}
				flat_start[c] = start;
			}
			flat_start[cards] = out.size();
			flat = out;
		}
	}
	CardDrawings flat_cards; // Kept for the levels before it: flat goes on to the coarser cards below.
	flat_cards.indices = flat;
	flat_cards.start = flat_start;
	flat_cards.errors = row_errors;
	CardDrawings one_cards; // Each card's one triangle, where a level draws them.
	int prev = full;
	if (int(flat.size()) <= full * 4 / 5 && flat_error > 0.0f) {
		PackedInt32Array lod;
		lod.resize(flat.size());
		for (uint32_t k = 0; k < flat.size(); k++) {
			lod.set(k, flat[k]);
		}
		r_cards.lods[flat_error] = lod;
		prev = flat.size();
	}
	// Then each card as one triangle (docs/ideas/vegetation-lod-streaming.md, "One triangle a leaf"), for leaves about a
	// pixel wide: the leaf's length and facing, and its area at the wide end, base or tip, whichever its area lies nearer
	// (the area kept as Nanite's Preserve Area and Cook et al. 2007 do; no leaf dropped, as NVIDIA's feature-scale limit has it,
	// HPG 2026). Its own three vertices take the attributes of a plane fitted over the leaf by area, so the
	// leaf's mean colour and normal hold: on the blade's own edge vertices, whose normals are cupped, it shaded darker.
	// The error is the farthest the two outlines lie apart. A closed piece, or a card that would move by more than a
	// quarter of a card's length, keeps its triangles.
	float one_error = 0.0f;
	{
		LocalVector<int> one;
		LocalVector<int> one_start;
		one_start.resize(cards + 1);
		LocalVector<float> one_errors; // Each card's own.
		one_errors.resize(cards);
		CardSurface::Added add;
		for (int c = 0; c < cards; c++) {
			one_start[c] = one.size();
			one_errors[c] = 1e20f;
			const LocalVector<int> &tris = card_tris[c];
			float error = 0.0f;
			if (tris.size() < 2 || !_card_triangle(p_builder, tris, card_verts[c], card_pivot[c], mean_len * 0.25f, -1.0f, add, error)) {
				for (int k = flat_start[c]; k < flat_start[c + 1]; k++) {
					one.push_back(flat[k]);
				}
				continue;
			}
			const int first = nv + add.source.size() - 3;
			one.push_back(first);
			one.push_back(first + 1);
			one.push_back(first + 2);
			one_error = MAX(one_error, error);
			one_errors[c] = error;
		}
		one_start[cards] = one.size();
		one_error = MAX(one_error, flat_error * 1.01f); // Cards that keep their flattened triangles hold that error too.
		if (!add.source.is_empty() && int(one.size()) <= prev * 4 / 5) {
			PackedInt32Array lod;
			lod.resize(one.size());
			for (uint32_t k = 0; k < one.size(); k++) {
				lod.set(k, one[k]);
			}
			// The levels up to here choose card by card (_card_row_lods()), so none waits for every card to be flat.
			r_cards.lods.clear();
			r_cards.lods[one_error] = lod;
			one_cards.indices = one;
			one_cards.start = one_start;
			one_cards.errors = one_errors;
			prev = one.size();
			flat = one;
			flat_start = one_start;
			custom.resize((nv + add.source.size()) * 4);
			float *w = custom.ptrw();
			for (uint32_t k = 0; k < add.source.size(); k++) {
				memcpy(w + (nv + k) * 4, w + add.source[k] * 4, sizeof(float) * 4);
			}
			r_cards.custom = custom;
			r_cards.added = add;
		} else {
			one_error = 0.0f;
		}
	}
	const float kept_error = MAX(flat_error, one_error); // Of the cards the levels below keep.
	const float first_drop = MAX(mean_len * 0.125f, kept_error * 2.0f); // The first of the levels below.
	prev = MIN(prev, _card_row_lods(blades, full, first_drop, flat_cards, flat_error, one_cards, r_cards));
	// Then levels at errors from an eighth of a card up: each keeps the (flattened) cards the shader still draws
	// there (a half of them at an error of one card length, an eighth at four). They are not run through
	// meshoptimizer: it collapses any blade narrower than the error, so at an error of a card length every narrow
	// leaf (bamboo, 0.5 to 1.2 cm wide) vanished and far crowns went bare while the shader still grew the survivors
	// to hold the area.
	// Each such level also starts where the shader has shrunk every card it drops to nothing (plant_pose(): at
	// length x 935 / 4 x 1.1 / rank, twice to four times nearer than its error allows), which changes no pixel
	// (set_card_lod_distances()). The levels between (a share of 0.71 and 0.35, and all the shader ever keeps, 0.1375)
	// only serve that: their error sits just under the next level's, so a pick by error passes them by.
	LocalVector<int> src;
	auto add_level = [&](float p_error, float p_keep) {
		src.clear();
		float drop = 0.0f;
		for (int c = 0; c < cards; c++) {
			if (p_keep >= 1.0f || rank[c] < p_keep) {
				for (int k = flat_start[c]; k < flat_start[c + 1]; k++) {
					src.push_back(flat[k]);
				}
			} else {
				// The shader's length is the one packed in CUSTOM0, in millimetres; a card ranked under its floor stays.
				const float len = CLAMP(card_len[c] * 1000.0f, 1.0f, 100000.0f) * 0.001f;
				drop = MAX(drop, rank[c] <= 0.125f * 1.1f ? 1e20f : len * 935.0f / 4.0f * 1.1f / rank[c] * 1.01f);
			}
		}
		const int n = src.size();
		if (n < 3) {
			return -1;
		}
		if (n > prev * 4 / 5) {
			return 0; // Not worth a level.
		}
		PackedInt32Array lod;
		lod.resize(n);
		for (int k = 0; k < n; k++) {
			lod.set(k, src[k]);
		}
		r_cards.lods[p_error] = lod;
		if (drop > 0.0f && drop < 1e20f) {
			r_cards.drops.push_back(Vector3(p_error, drop, kept_error));
		}
		prev = n;
		return n;
	};
	float e = first_drop;
	float last_keep = 1.0f;
	for (int level = 0; level < 10; level++, e *= 2.0f) {
		const float keep = CLAMP(mean_len / (2.0f * e), 0.125f, 1.0f);
		if (keep < last_keep) {
			const float between = keep <= 0.125f ? 0.125f * 1.1f : keep * float(Math::SQRT2);
			if (between < last_keep && (keep <= 0.125f || keep > 0.2f)) {
				add_level(e * 0.999f, between);
			}
			last_keep = keep;
		}
		const int before = prev;
		const int n = add_level(e, keep);
		if (n < 0) {
			break;
		}
		if (n == 0) {
			prev = before;
			continue;
		}
		if (keep <= 0.125f && n < 36) {
			break;
		}
	}
	r_cards.last_card_error = mean_len * 4.0f;
	r_cards.last_card_indices = prev;
	return true;
}

// Shadow-only levels (docs/ideas/vegetation-lod-streaming.md, "Shadow texel levels"): a meadow herb's leaves and stems
// are far narrower than a sun shadow texel (a silver grass blade 0.5 cm against 3 to 15 cm texels), so the card chain,
// whose error is how far a dropped card's area moves (its length), keeps nearly every blade in the far cascades. These
// levels instead keep a share k of the islands by the same stratified rank and widen each survivor 1/k across its own
// midline, so the covered area (and its expected projection towards the sun) is kept; the error is the grown width,
// valid while it stays within a texel (stochastic simplification of aggregate detail, Cook, Halstead, Planck and Ryu
// 2007; coverage by shadow resolution as Unreal 5.7's Nanite Foliage voxels). Each survivor becomes a strip along its
// midline (three segments, four for long cards), on its own vertices: CUSTOM0.w 0 opts them out of the shader's card
// reduction and card wind; the main bend (UV2) holds. The levels go into the mesh's shadow mesh (same arrays plus the
// strips' vertices), which Forward+ draws in shadow passes only (rendering/mesh_lod/lod_change/shadow_only_meshes).
// Surfaces with few islands get a one-triangle position-only stand-in, so the renderer keeps their own surface.
namespace {
struct ShadowIsland {
	int pivot = 0;
	Vector3 mid[5];
	int mid_src[5] = {};
	int segs = 1;
	Vector3 side;
	float half_w = 0.0f; // Half the width that holds the island's area on a strip of its length (k = 1).
	float bend = 0.0f; // Farthest vertex beyond the strip's edge (k = 1).
};

// The surface's vertex attributes as flat floats with a stride, to append copies of vertices cheaply.
struct FlatArrays {
	Variant::Type type[Mesh::ARRAY_MAX] = {};
	int stride[Mesh::ARRAY_MAX] = {};
	LocalVector<float> data[Mesh::ARRAY_MAX];
	int count = 0;

	void load(const Array &p_arrays) {
		count = PackedVector3Array(p_arrays[Mesh::ARRAY_VERTEX]).size();
		for (int a = 0; a < Mesh::ARRAY_MAX; a++) {
			type[a] = Variant::NIL;
			if (a == Mesh::ARRAY_INDEX) {
				continue;
			}
			const Variant &v = p_arrays[a];
			type[a] = v.get_type();
			switch (type[a]) {
				case Variant::PACKED_VECTOR3_ARRAY: {
					const PackedVector3Array x = v;
					stride[a] = 3;
					for (const Vector3 &e : x) {
						data[a].push_back(e.x);
						data[a].push_back(e.y);
						data[a].push_back(e.z);
					}
				} break;
				case Variant::PACKED_VECTOR2_ARRAY: {
					const PackedVector2Array x = v;
					stride[a] = 2;
					for (const Vector2 &e : x) {
						data[a].push_back(e.x);
						data[a].push_back(e.y);
					}
				} break;
				case Variant::PACKED_COLOR_ARRAY: {
					const PackedColorArray x = v;
					stride[a] = 4;
					for (const Color &e : x) {
						data[a].push_back(e.r);
						data[a].push_back(e.g);
						data[a].push_back(e.b);
						data[a].push_back(e.a);
					}
				} break;
				case Variant::PACKED_FLOAT32_ARRAY: {
					const PackedFloat32Array x = v;
					stride[a] = count > 0 ? x.size() / count : 0;
					for (float e : x) {
						data[a].push_back(e);
					}
				} break;
				default:
					type[a] = Variant::NIL; // Bones and weights: plants have none.
					break;
			}
		}
	}
	// Appends a copy of vertex p_from; returns its index.
	int copy(int p_from) {
		for (int a = 0; a < Mesh::ARRAY_MAX; a++) {
			if (type[a] != Variant::NIL) {
				for (int k = 0; k < stride[a]; k++) {
					data[a].push_back(data[a][p_from * stride[a] + k]);
				}
			}
		}
		return count++;
	}
	void set3(int p_array, int p_vertex, const Vector3 &p_value) {
		float *d = &data[p_array][p_vertex * 3];
		d[0] = p_value.x;
		d[1] = p_value.y;
		d[2] = p_value.z;
	}
	void store(Array &r_arrays) const {
		for (int a = 0; a < Mesh::ARRAY_MAX; a++) {
			const LocalVector<float> &d = data[a];
			switch (type[a]) {
				case Variant::PACKED_VECTOR3_ARRAY: {
					PackedVector3Array x;
					x.resize(count);
					for (int i = 0; i < count; i++) {
						x.set(i, Vector3(d[i * 3], d[i * 3 + 1], d[i * 3 + 2]));
					}
					r_arrays[a] = x;
				} break;
				case Variant::PACKED_VECTOR2_ARRAY: {
					PackedVector2Array x;
					x.resize(count);
					for (int i = 0; i < count; i++) {
						x.set(i, Vector2(d[i * 2], d[i * 2 + 1]));
					}
					r_arrays[a] = x;
				} break;
				case Variant::PACKED_COLOR_ARRAY: {
					PackedColorArray x;
					x.resize(count);
					for (int i = 0; i < count; i++) {
						x.set(i, Color(d[i * 4], d[i * 4 + 1], d[i * 4 + 2], d[i * 4 + 3]));
					}
					r_arrays[a] = x;
				} break;
				case Variant::PACKED_FLOAT32_ARRAY: {
					PackedFloat32Array x;
					x.resize(d.size());
					for (uint32_t i = 0; i < d.size(); i++) {
						x.set(i, d[i]);
					}
					r_arrays[a] = x;
				} break;
				default:
					break;
			}
		}
	}
};
} // namespace

Ref<ArrayMesh> PlantGenerator::_shadow_texel_mesh(const Ref<ImporterMesh> &p_im, const Ref<ArrayMesh> &p_mesh) {
	Ref<ArrayMesh> sm;
	sm.instantiate();
	bool any = false;
	TypedArray<Array> shadow_arrays;
	shadow_arrays.resize(p_im->get_surface_count());
	for (int s = 0; s < p_im->get_surface_count(); s++) {
		Array arrays = p_im->get_surface_arrays(s);
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
		const PackedInt32Array idx = arrays[Mesh::ARRAY_INDEX];
		const int nv = verts.size();
		const int ni = idx.size();
		bool built = false;
		if (nv > 0 && ni >= 3 && normals.size() == nv && p_im->get_surface_primitive_type(s) == Mesh::PRIMITIVE_TRIANGLES) {
			// Islands (union-find over the triangles).
			LocalVector<int> parent;
			parent.resize(nv);
			for (int i = 0; i < nv; i++) {
				parent[i] = i;
			}
			auto find = [&](int x) {
				while (parent[x] != x) {
					parent[x] = parent[parent[x]];
					x = parent[x];
				}
				return x;
			};
			const int *ix = idx.ptr();
			for (int i = 0; i < ni; i += 3) {
				const int a = find(ix[i]);
				parent[find(ix[i + 1])] = a;
				parent[find(ix[i + 2])] = a;
			}
			HashMap<int, int> island_of_root;
			LocalVector<int> island_of;
			island_of.resize(nv);
			LocalVector<LocalVector<int>> iverts;
			for (int i = 0; i < nv; i++) {
				const int r = find(i);
				int *c = island_of_root.getptr(r);
				if (!c) {
					island_of_root.insert(r, iverts.size());
					iverts.push_back(LocalVector<int>());
					c = island_of_root.getptr(r);
				}
				island_of[i] = *c;
				iverts[*c].push_back(i);
			}
			const int count = iverts.size();
			LocalVector<float> area;
			LocalVector<Vector3> facing;
			area.resize(count);
			facing.resize(count);
			for (int c = 0; c < count; c++) {
				area[c] = 0.0f;
				facing[c] = Vector3();
			}
			const Vector3 *vr = verts.ptr();
			for (int i = 0; i < ni; i += 3) {
				const Vector3 cr = (vr[ix[i + 1]] - vr[ix[i]]).cross(vr[ix[i + 2]] - vr[ix[i]]);
				const int c = island_of[ix[i]];
				area[c] += 0.5f * cr.length();
				facing[c] += 0.5f * cr;
			}
			LocalVector<ShadowIsland> isl;
			isl.resize(count);
			float mean_w = 0.0f;
			int used = 0;
			for (int c = 0; c < count; c++) {
				ShadowIsland &d = isl[c];
				const LocalVector<int> &vs = iverts[c];
				d.pivot = vs[0];
				const Vector3 base = vr[d.pivot];
				int tip = d.pivot;
				for (int v : vs) {
					if (vr[v].distance_squared_to(base) > vr[tip].distance_squared_to(base)) {
						tip = v;
					}
				}
				const float len = vr[tip].distance_to(base);
				if (len < 1e-5f || area[c] <= 0.0f) {
					d.segs = 0;
					continue;
				}
				const Vector3 axis = (vr[tip] - base) / len;
				// Flat cards keep their plane; closed tubes (stems) take a turn about their axis by rank, and a strip
				// holding half their surface (a tube's mean projection is a quarter of its surface, a card's half).
				const float flat = facing[c].length() / area[c];
				Vector3 side = facing[c].cross(axis);
				if (flat < 0.5f || side.length_squared() < 1e-12f) {
					Vector3 p = axis.cross(Math::abs(axis.y) < 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0)).normalized();
					const float turn = Math::fmod(float(c) * 0.7548776662f, 1.0f) * Math::PI;
					side = p.rotated(axis, turn);
				} else {
					side.normalize();
				}
				const float covered = area[c] * (flat + (1.0f - flat) * 0.5f);
				d.side = side;
				d.half_w = 0.5f * covered / len;
				d.segs = vs.size() >= 12 ? (len > 0.3f ? 4 : 3) : 1;
				// Midline: the mean of the island's vertices in even bands along its axis.
				Vector3 sum[5];
				int n[5] = {};
				for (int v : vs) {
					const float t = CLAMP((vr[v] - base).dot(axis) / len, 0.0f, 1.0f);
					const int b = MIN(int(t * d.segs + 0.5f), d.segs);
					sum[b] += vr[v];
					n[b]++;
				}
				d.mid[0] = base;
				d.mid_src[0] = d.pivot;
				d.mid[d.segs] = vr[tip];
				d.mid_src[d.segs] = tip;
				for (int b = 1; b < d.segs; b++) {
					d.mid[b] = n[b] > 0 ? sum[b] / float(n[b]) : base.lerp(vr[tip], float(b) / float(d.segs));
				}
				for (int b = 1; b < d.segs; b++) {
					int best = d.pivot;
					for (int v : vs) {
						if (vr[v].distance_squared_to(d.mid[b]) < vr[best].distance_squared_to(d.mid[b])) {
							best = v;
						}
					}
					d.mid_src[b] = best;
				}
				for (int v : vs) {
					float dist = 1e20f;
					for (int b = 0; b < d.segs; b++) {
						dist = MIN(dist, Geometry3D::get_closest_point_to_segment(vr[v], d.mid[b], d.mid[b + 1]).distance_to(vr[v]));
					}
					d.bend = MAX(d.bend, dist - d.half_w);
				}
				mean_w += 2.0f * d.half_w;
				used++;
			}
			if (used >= 24) {
				mean_w /= float(used);
				// The original chain, then levels at errors where the grown strips are as wide as the error: keep k so
				// that the mean grown width 1/k of the mean width reaches e. A level is kept only if it beats the last.
				LocalVector<float> bends;
				for (const ShadowIsland &d : isl) {
					if (d.segs > 0) {
						bends.push_back(d.bend);
					}
				}
				bends.sort();
				const float bend = bends[bends.size() * 9 / 10]; // Nine islands in ten lie within it.
				FlatArrays fa;
				fa.load(arrays);
				const bool has_custom = fa.type[Mesh::ARRAY_CUSTOM0] == Variant::PACKED_FLOAT32_ARRAY && fa.stride[Mesh::ARRAY_CUSTOM0] == 4;
				Dictionary lod_map;
				int prev = ni;
				LocalVector<Pair<float, int>> chain; // Error, index count.
				for (int l = 0; l < p_im->get_surface_lod_count(s); l++) {
					if (l + 1 < p_im->get_surface_lod_count(s) && p_im->get_surface_lod_size(s, l) > 0.998f * p_im->get_surface_lod_size(s, l + 1)) {
						continue; // A level only for the drop distances (_card_lods()): the shadow mesh keeps to the coarser one.
					}
					lod_map[p_im->get_surface_lod_size(s, l)] = p_im->get_surface_lod_indices(s, l);
					chain.push_back(Pair<float, int>(p_im->get_surface_lod_size(s, l), p_im->get_surface_lod_indices(s, l).size()));
				}
				for (int level = 0; level < 8; level++) {
					const float k = 1.0f / float(1 << (level + 1)); // A half to 1/256.
					if (k * used < 8.0f) {
						break;
					}
					const float e = MAX(mean_w / k, bend);
					PackedInt32Array lod;
					for (int c = 0; c < count; c++) {
						const ShadowIsland &d = isl[c];
						const float rank = Math::fmod(0.5f + float(c) * 0.6180339887f, 1.0f);
						if (d.segs == 0 || rank >= k) {
							continue;
						}
						const int first = fa.count;
						const Vector3 off = d.side * (d.half_w / k);
						const Vector3 nrm = d.side.cross(d.mid[d.segs] - d.mid[0]).normalized();
						for (int b = 0; b <= d.segs; b++) {
							for (int sgn = -1; sgn <= 1; sgn += 2) {
								const int v = fa.copy(d.mid_src[b]);
								fa.set3(Mesh::ARRAY_VERTEX, v, d.mid[b] + off * float(sgn));
								fa.set3(Mesh::ARRAY_NORMAL, v, normals[d.mid_src[b]].dot(nrm) < 0.0f ? -nrm : nrm);
								if (has_custom) {
									fa.data[Mesh::ARRAY_CUSTOM0][v * 4 + 3] = 0.0f; // Not a card to the shader: no card reduction or card wind.
								}
							}
						}
						for (int b = 0; b < d.segs; b++) {
							const int v0 = first + b * 2, v1 = v0 + 1, v2 = v0 + 2, v3 = v0 + 3;
							lod.push_back(v0);
							lod.push_back(v2);
							lod.push_back(v1);
							lod.push_back(v1);
							lod.push_back(v2);
							lod.push_back(v3);
						}
					}
					// Into the chain at its error, if it beats the level already there.
					int at = prev;
					for (const Pair<float, int> &p : chain) {
						if (p.first <= e) {
							at = MIN(at, p.second);
						}
					}
					if (lod.size() >= 3 && lod.size() <= at * 4 / 5) {
						lod_map[e] = lod;
						built = true;
					}
				}
				if (built) {
					// Drop the chain's own levels past the first shadow level that beats them (the list stays monotonic).
					Array keys = lod_map.keys();
					keys.sort();
					Dictionary mono;
					int last = ni;
					for (int i = 0; i < keys.size(); i++) {
						const PackedInt32Array li = lod_map[keys[i]];
						if (li.size() < last) {
							mono[keys[i]] = li;
							last = li.size();
						}
					}
					Array out = arrays.duplicate();
					fa.store(out);
					shadow_arrays[s] = out;
					sm->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, out, TypedArray<Array>(), mono, p_mesh->surface_get_format(s) & ~uint64_t(Mesh::ARRAY_FORMAT_INDEX - 1));
					any = true;
				}
			}
		}
		if (!built) {
			// A stand-in in another format: the renderer keeps this surface's own geometry in its shadows.
			Array a;
			a.resize(Mesh::ARRAY_MAX);
			a[Mesh::ARRAY_VERTEX] = PackedVector3Array({ Vector3(), Vector3(0, 0, 0.001f), Vector3(0.001f, 0, 0) });
			sm->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, a);
		}
	}
	if (any) {
		prime_pose_boxes(p_mesh, shadow_arrays); // The strips widened for the coarse cascades reach past the plant.
	}
	return any ? sm : Ref<ArrayMesh>();
}

// Shared by the plant shader and the impostor shader (plant_impostor.cpp): wind, wetness, snow.
String PlantGenerator::shader_common_code() {
	String code = WeatherMap3D::get_wind_shader_code();
	code += VegetationLight::SHADER_CODE;
	// VegetationField3D packs the light a plant grew in into the fraction of its range (custom y).
	code += "float vegetation_light_of(float y) { float f = fract(y); return f > 0.5 / 101.0 ? f * (101.0 / 100.0) * 1.5 : 1.0; }\n";
	// VegetationField3D's far thinning (VegetationField3D::_far_keep(), which this mirrors): custom x holds the plant's
	// rank in its fraction and the end of its species' far tail in whole metres (0: none), y the range. The scale a
	// plant is drawn at d metres from the main camera (0: thinned out).
	code += R"(float vegetation_far_scale(vec4 c, float d) {
	float range = floor(c.y);
	float reach = floor(c.x);
	float rank = fract(c.x);
	if (reach <= range) {
		float keep = clamp((range - d) / (range * 0.65), 0.0, 1.0);
		return smoothstep(rank, rank + 0.12, keep * 1.12) * (1.0 + 0.25 * (1.0 - keep));
	}
	float d0 = 0.5 * range;
	float tail = d0 * d0 / max(d * d, d0 * d0);
	float keep = tail * clamp((reach - d) / (reach * 0.25), 0.0, 1.0);
	return smoothstep(rank, rank + 0.12, keep * 1.12) * min(inversesqrt(tail), 1.6);
}
)";
	// The wind code already declares weather_map_rect: the wetness lines without their globals.
	code += BaseMaterial3D::get_wetness_functions_code(false);
	code += BaseMaterial3D::get_snow_shader_code();
	code += BaseMaterial3D::get_rain_functions_code(true);
	code += VegetationFire::SHADER_CODE;
	code += VegetationFire::WIND_CODE;
	code += R"(
global uniform sampler2D weather_state_map;
global uniform bool weather_wet_lies;

float weather_wetness_at(vec3 p_world_pos) {
	if (weather_map_rect.z <= 0.0 || !weather_wet_lies) {
		return 0.0;
	}
	vec2 half_texel = 0.5 / vec2(textureSize(weather_state_map, 0));
	vec2 uv = clamp((p_world_pos.xz - weather_map_rect.xy) / weather_map_rect.zw, half_texel, 1.0 - half_texel);
	return textureLod(weather_state_map, uv, 0.0).g;
}
)";
	code += BaseMaterial3D::get_frost_sampling_code();
	code += R"(

global uniform vec4 grass_wind; // xy: fallback wind (m/s, x and z), z: GrassField3D.wind_response (0.12: the measured bend).

vec3 plant_air_wind(vec3 wp, float h) {
	if (weather_map_rect.z > 0.0) {
		return weather_wind(wp, h);
	}
	vec2 w = grass_wind.xy;
	float s = length(w);
	if (s < 1e-4) {
		return vec3(0.0);
	}
	vec2 d = w / s;
	// No weather map: the along-wind gusts as GrassField3D's vegetation_kaimal_gusts() (the same code): four waves
	// spanning the Kaimal spectrum (L 56.7 m, as the weather's gust waves) at the canopy top's turbulence intensity 0.3
	// (Finnigan 2000), frozen in the flow and carried at the mean wind (Taylor).
	float al = dot(wp.xz, d);
	float g = 1.0;
	float n = 0.02;
	for (int i = 0; i < 4; i++) {
		float x = n * 56.7 / max(s, 0.3);
		float f = 4.0 * x / pow(1.0 + 6.0 * x, 5.0 / 3.0);
		g += 0.3 * sqrt(2.0 * f * 1.0986) * cos(6.2832 * n * (al / max(s, 0.3) - TIME) + float(i) * 2.1);
		n *= 3.0;
	}
	return vec3(w.x, 0.0, w.y) * g;
}

vec3 plant_wind(vec3 wp, float h) {
	return plant_air_wind(wp, h) + fire_wind_at(wp.xz); // the fires' indraft on top (WorldFire.wind_at)
}
)";
	return code;
}

Ref<Shader> PlantGenerator::shaders[3];

bool PlantGenerator::parallel_sets = true;

namespace {
struct MakeSetJob {
	StringName method;
	Array args; // For "variants": preset, count.
	Variant result;
	String error;
	String cache_name; // The set's world cache piece, empty when not cached.
	bool from_cache = false;
};

// Species sets in the world cache (world_cache.h; issue 431): a set is a pure function of its call (the generators
// draw from their own seeded hashes) and of the code, which the cache's key already holds (the code's fingerprint), so
// a later launch loads the same meshes, textures and species instead of growing them again. A set is stored as a
// binary resource file (the engine's own .res: shared sub-resources once, images and mesh arrays as raw bytes), its
// bytes kept by the cache, compressed. Bump the stage name when what a set holds changes shape without a rebuild.
const char *SET_STAGE = "plant_sets_v74"; // v74: bark as deep as the stem is thick, up the stem too (trees.md 2j); v73: tree levels hold no more leaves, shoots' leaves and broken wood than a pixel shows (trees.md 9k); v72: shrubs, saplings and sticks say that the quality levels may thin them (v71 on its own branch); v70: normal maps follow the leaves (tangents along the UVs), herbs keep their shadow where they are shorter than its bias (grass-shadow-lod.md), v69 and ray planes and cards bake the shade between their leaves from finer maps, far trees glint as their leaves do (impostors-hlod.md; v69 on its own branch); v69: textured and plain leaves share a shader (plant-generator.md); v68: v67 and leaves that tell shadow rays the light they let through (thin-shadow-casters.md; v65 on its own branch); v67: small solid parts (spines, pods, petals) in fewer faces with distance (v65 on its own branch); v66: leaf levels that choose one triangle, flat or rows card by card, and no triangles without area (v65 on its own branch); v64: leaf and moss textures block compressed and shared by content (texture-memory.md, decision 8; v63 on its own branch); v63: gorse in shared parts, its buds shaded by its spines (trees.md 5u; v62 on its own branch); v62: wind phases from an integer hash (v61 on its own branch); v61: impostors keep the plant, not a flat copy of it, and their atlases are block compressed; v60: a cage corner moves with the plant, not with one leaf; v59: a path traced hit does not pose the plant again; v58: needle trees' wood levels leave thin side shoots to their sprays (tree-shadow-levels.md); v57: v56 and two branches' v55 together, one of them with triangles in cluster order (shared-cluster-indices.md; v52 on its own branch); v56: far crowns take the crown's shade of the sky and the light through its leaves, flattened shoots keep theirs (trees.md 9b); v55: bamboo's state holds its whole sway, and its twigs know their longest leaf; v54: an instance's state holds its mean bend and the sway's envelope, leaf motion under a quarter of a pixel or half a shadow texel left out (v53 on its own branch); v53: levels measured in leaned poses, a bale whose strands hold still (v49 on its own branch); v51: the ground clamp that keeps a plant inside its pose boxes; v49: leaf levels that keep the rows a blade needs, and far blades no wider than near ones (v47 on its own branch); v48: trees and shrubs bend under snow and ice, leaves face the right way, far crowns in their leaves' colour, thin casters opaque; v46: v44 with near trees' levels before 5 cm (v45 on its own branch) and levels for petals and thin stems; v44: v24 to v37 of several branches together; v35: leaves of one triangle where they are about a pixel wide (v25 to v34 on other branches); v24: leaf card levels carry the distance their cards are shrunk away by; v23: impostors with coverage-weighted colour mips and a hashed cut; v22: random draws in a fixed order on every compiler, moss campion flowers on their cushion (v21 on its own branch); v20: six evergreens to measured crowns (trees.md 8o); v19: tree crowns by measured light and outline (trees.md 8n; v18 on main); v18: bamboo twig parts read their owner record's instance state (v17 on main); v17: plant levels keep their cover (width-keeping stems, forest-followups-dx12-hpg-mlas.md proposal 1); v16: ray cards between the shoots and the planes (mega-geometry-forest.md step 5d); v15: ray planes two-sided with the crown's own shade, crown tone from shader defaults (v13 on that branch); v14: tree rigs carry RIG_ATTACH (branches ride their parent's bend as far as the fork); v13 taken by a branch; v12: rigged trees carry tree_bone_reach (TreeWind3D motion bounds); v11: bamboo twigs as instanced parts by default; v10: part MultiMeshes keep rt_merged (MultiMesh.rt_merged); v9: tree far meshes as instanced shoots, thinned with distance; v8: part shaders read ASSEMBLY_MATRIX (mesh parts under MultiMesh records); v7: tree far meshes carry the shoots' part materials (trees.md 9j); v6: tree shaders keyed for sharing, TreeGenerator stands (v5: mesh stats metadata; v4: stored tree sources; v3: shadow texel levels; v2 taken by a branch).
// One generator's variants (generate_variants called on its own, as scenes and benches build their species), keyed by
// the generator's stored properties and the count (docs/ideas/scene-cache.md). Not inside a set job: the set is the
// piece there.
const char *VARIANTS_STAGE = "plant_variants_v69"; // v69: as sets v74; v68: as sets v73; v67: as sets v70 (v66 on its own branch); v66: as sets v69; v65: as sets v68 (v62 on its own branch); v64: as sets v67 (v62 on its own branch); v63: as sets v66 (v62 on its own branch); v61: as sets v64; v60: as sets v63 (v59 on its own branch); v59: as sets v62; v58: as sets v61; v57: as sets v60; v56: as sets v59; v55: as sets v58; v54: as sets v57; v53: as sets v56; v52: as sets v55; v51: as sets v54 (v50 on its own branch); v50: as sets v53 (v46 on its own branch); v48: as sets v51; v46: as sets v49 (v44 on its own branch); v45: as sets v48; v43: as sets v46 (v42 on its own branch); v41: v21 to v34 of several branches together; v32: as sets v35 (v22 to v31 on other branches); v21: leaf card levels carry the distance their cards are shrunk away by; v20: impostors with coverage-weighted colour mips and a hashed cut; v19: random draws in a fixed order on every compiler, moss campion flowers on their cushion (v18 on its own branch); v17: six evergreens to measured crowns (trees.md 8o); v16: tree crowns by measured light and outline (trees.md 8n; v15 on main); v15: bamboo twig parts read their owner record's instance state (v14 on main); v14: plant levels keep their cover; v13: ray cards; v12: ray planes two-sided with the crown's own shade (v10 on that branch); v11: tree rigs carry RIG_ATTACH; v10 taken by a branch; v9: rigged trees carry tree_bone_reach; v8: bamboo twigs as instanced parts by default; v7: part MultiMeshes keep rt_merged; v6: tree far meshes as instanced shoots; v5: part shaders read ASSEMBLY_MATRIX; v4: mesh stats metadata (v3: stored tree sources; v2: shadow texel levels).
thread_local bool in_set_job = false;
BinaryMutex set_save_mutex; // The saver names shared sub-resources (the plant shaders) as it writes: one at a time.

String set_temp_path(const String &p_name) {
	return OS::get_singleton()->get_temp_path().path_join(vformat("berlenga_plant_set_%d_%s.res", OS::get_singleton()->get_process_id(), p_name));
}

String set_cache_name(const StringName &p_method, const Array &p_args) {
	if (!WorldCache::is_enabled()) {
		return String();
	}
	WorldCacheKey key(SET_STAGE);
	const CharString m = String(p_method).utf8();
	key.array(m.get_data(), m.length());
	key.value(int32_t(scan_texture_get_format())); // A set holds impostor atlases and leaf textures in this format.
	key.value(uint8_t(PlantGenerator::wants_ray_proxies())); // Its trees come with or without them.
	// Objects as their stored properties (a resource argument, such as make_bamboo_edge's grove, by what it holds, not
	// by its instance id, which differs between launches and never matched).
	int len = 0;
	if (encode_variant(p_args, nullptr, len, true) != OK || len <= 0) {
		return String();
	}
	Vector<uint8_t> buf;
	buf.resize(len);
	if (encode_variant(p_args, buf.ptrw(), len, true) != OK) {
		return String();
	}
	key.array(buf.ptr(), buf.size());
	return key.finish();
}

bool set_load(const String &p_name, Variant &r_result, const char *p_stage = SET_STAGE) {
	const String path = set_temp_path(p_name);
	if (!WorldCache::load_to_file(p_stage, p_name, path)) {
		return false;
	}
	// Ignored by the resource cache, so every load is a fresh copy the caller may change.
	const Ref<Resource> holder = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE_DEEP);
	DirAccess::remove_absolute(path);
	if (holder.is_null() || !holder->has_meta(SNAME("set"))) {
		return false;
	}
	r_result = holder->get_meta(SNAME("set"));
	return true;
}

// The field's numbers on each species' first mesh (VegetationField3D::prime_mesh_stats) before the set is stored, so a
// launch that loads it reads none back from the GPU. Meshes PlantGenerator grew carry them already; trees and shrubs
// from TreeGenerator are read back here once, in the launch that computes the set.
void set_prime_mesh_stats(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::ARRAY: {
			const Array a = p_value;
			for (int i = 0; i < a.size(); i++) {
				set_prime_mesh_stats(a[i]);
			}
		} break;
		case Variant::OBJECT: {
			if (const Biome *biome = Object::cast_to<Biome>(p_value.get_validated_object())) {
				set_prime_mesh_stats(biome->get_listed_species()); // A stand of TreeGenerator's.
				return;
			}
			const PlantSpecies *sp = Object::cast_to<PlantSpecies>(p_value.get_validated_object());
			if (sp && !sp->get_meshes().is_empty()) {
				VegetationField3D::prime_mesh_stats(sp->get_meshes()[0]);
			}
			// How far each of its meshes can sway: read back once here too for those another generator grew.
			for (int near = 0; sp && near < 2; near++) {
				const TypedArray<Mesh> meshes = near ? sp->get_near_meshes() : sp->get_meshes();
				for (int i = 0; i < meshes.size(); i++) {
					const Ref<Mesh> mesh = meshes[i];
					if (mesh.is_null() || mesh->get_surface_count() == 0 || mesh->has_meta(SNAME("plant_sway_front")) || mesh->has_meta(SNAME("impostor_of"))) {
						continue;
					}
					const Ref<ShaderMaterial> mat = mesh->surface_get_material(0);
					if (mat.is_valid()) {
						PlantGenerator::prime_sway(mesh);
					}
				}
			}
		} break;
		default:
			break;
	}
}

void set_store(const String &p_name, const Variant &p_result, const char *p_stage = SET_STAGE) {
	set_prime_mesh_stats(p_result);
	// Species holding TreeGenerator near and variant sources are stored with them: a source stores its state (trees.md
	// 8j), so the set loads back growing the same near meshes and variants as the launch that computed it.
	Ref<Resource> holder;
	holder.instantiate();
	holder->set_meta(SNAME("set"), p_result);
	const String path = set_temp_path(p_name);
	Error err;
	{
		MutexLock lock(set_save_mutex);
		err = ResourceSaver::save(holder, path);
	}
	if (err == OK) {
		WorldCache::store_file(p_stage, p_name, path);
	}
	DirAccess::remove_absolute(path);
}

// Every material and mesh that a set holds, once each: species, their meshes and what those carry (shadow meshes, ray
// stand-ins, instanced parts, materials and meshes kept as metadata). Textures, shaders and images are not walked into.
template <typename OnMaterial, typename OnMesh>
void set_visit(const Variant &p_value, HashSet<ObjectID> &r_seen, const OnMaterial &p_on_material, const OnMesh &p_on_mesh) {
	switch (p_value.get_type()) {
		case Variant::ARRAY: {
			const Array a = p_value;
			for (int i = 0; i < a.size(); i++) {
				set_visit(a[i], r_seen, p_on_material, p_on_mesh);
			}
		} break;
		case Variant::DICTIONARY: {
			const Dictionary d = p_value;
			for (const KeyValue<Variant, Variant> &kv : d) {
				set_visit(kv.value, r_seen, p_on_material, p_on_mesh);
			}
		} break;
		case Variant::OBJECT: {
			Object *o = p_value.get_validated_object();
			if (!o || r_seen.has(o->get_instance_id())) {
				return;
			}
			r_seen.insert(o->get_instance_id());
			if (Material *m = Object::cast_to<Material>(o)) {
				p_on_material(m);
				set_visit(m->get_next_pass(), r_seen, p_on_material, p_on_mesh);
				return;
			}
			if (Mesh *mesh = Object::cast_to<Mesh>(o)) {
				for (int i = 0; i < mesh->get_surface_count(); i++) {
					set_visit(mesh->surface_get_material(i), r_seen, p_on_material, p_on_mesh);
				}
				if (ArrayMesh *am = Object::cast_to<ArrayMesh>(o)) {
					set_visit(am->get_shadow_mesh(), r_seen, p_on_material, p_on_mesh);
					p_on_mesh(am);
					// The far mesh's ray planes and cards (their shader is one per process, like the plant shaders) and
					// its instanced parts.
					set_visit(am->get_ray_planes(), r_seen, p_on_material, p_on_mesh);
					set_visit(am->get_ray_cards(), r_seen, p_on_material, p_on_mesh);
					set_visit(am->get_parts(), r_seen, p_on_material, p_on_mesh);
				}
				// Materials kept on the mesh (the far tree's shoot bark, tree_shoot_bark).
				List<StringName> mesh_metas;
				mesh->get_meta_list(&mesh_metas);
				for (const StringName &mn : mesh_metas) {
					set_visit(mesh->get_meta(mn), r_seen, p_on_material, p_on_mesh);
				}
				return;
			}
			if (Object::cast_to<Texture>(o) || Object::cast_to<Shader>(o) || Object::cast_to<Image>(o)) {
				return;
			}
			List<PropertyInfo> props;
			o->get_property_list(&props);
			for (const PropertyInfo &pi : props) {
				if ((pi.usage & PROPERTY_USAGE_STORAGE) && (pi.type == Variant::OBJECT || pi.type == Variant::ARRAY || pi.type == Variant::DICTIONARY)) {
					set_visit(o->get(pi.name), r_seen, p_on_material, p_on_mesh);
				}
			}
			List<StringName> metas;
			o->get_meta_list(&metas);
			for (const StringName &mn : metas) {
				set_visit(o->get_meta(mn), r_seen, p_on_material, p_on_mesh);
			}
		} break;
		default:
			break;
	}
}

// Every texture a material holds, by its parameter's name: p_on_texture(name, texture) returns the one to keep there.
template <typename OnTexture>
void material_visit_textures(Material *p_material, const OnTexture &p_on_texture) {
	if (ShaderMaterial *sm = Object::cast_to<ShaderMaterial>(p_material)) {
		if (sm->get_shader().is_null()) {
			return;
		}
		List<PropertyInfo> uniforms;
		sm->get_shader()->get_shader_uniform_list(&uniforms);
		for (const PropertyInfo &u : uniforms) {
			const Ref<Texture2D> tex = sm->get_shader_parameter(u.name);
			if (tex.is_valid()) {
				const Ref<Texture2D> keep = p_on_texture(u.name, tex);
				if (keep != tex) {
					sm->set_shader_parameter(u.name, keep);
				}
			}
		}
	} else if (BaseMaterial3D *bm = Object::cast_to<BaseMaterial3D>(p_material)) {
		for (int t = 0; t < BaseMaterial3D::TEXTURE_MAX; t++) {
			const BaseMaterial3D::TextureParam param = BaseMaterial3D::TextureParam(t);
			const Ref<Texture2D> tex = bm->get_texture(param);
			if (tex.is_valid()) {
				const Ref<Texture2D> keep = p_on_texture("texture " + itos(t), tex);
				if (keep != tex) {
					bm->set_texture(param, keep);
				}
			}
		}
	}
}

// The proof that plants' textures are compressed and shared (texture-memory.md, decision 8), with --verbose: counted on
// what the sets' materials hold, not on what the bakes meant to make.
void set_print_textures(const Array &p_sets) {
	struct Kind {
		int textures = 0;
		uint64_t bytes = 0;
	};
	HashMap<String, Kind> compressed; // by format
	HashMap<String, Kind> plain; // by parameter and format
	HashSet<ObjectID> textures;
	int uses = 0;
	int packed = 0;
	uint64_t packed_bytes = 0;
	uint64_t plain_bytes = 0;
	const auto on_texture = [&](const String &p_name, const Ref<Texture2D> &p_texture) {
		uses++;
		if (!textures.has(p_texture->get_instance_id())) {
			textures.insert(p_texture->get_instance_id());
			const Image::Format format = p_texture->get_format();
			// With mipmaps, as every texture a plant bakes has (ImageTexture does not say).
			const uint64_t bytes = Image::get_image_data_size(p_texture->get_width(), p_texture->get_height(), format, true);
			const bool block = Image::is_format_compressed(format);
			Kind &k = block ? compressed[Image::get_format_name(format)] : plain[p_name + " " + Image::get_format_name(format)];
			k.textures++;
			k.bytes += bytes;
			packed += block ? 1 : 0;
			(block ? packed_bytes : plain_bytes) += bytes;
		}
		return p_texture;
	};
	HashSet<ObjectID> seen;
	set_visit(p_sets, seen, [&](Material *p_material) { material_visit_textures(p_material, on_texture); }, [](ArrayMesh *) {});
	const auto list = [](const HashMap<String, Kind> &p_kinds) {
		String line;
		for (const KeyValue<String, Kind> &kv : p_kinds) {
			line += vformat("%s%s: %d (%.1f MB)", line.is_empty() ? "" : ", ", kv.key, kv.value.textures, double(kv.value.bytes) / 1048576.0);
		}
		return line.is_empty() ? String("none") : line;
	};
	const String why = scan_texture_uncompressed_reason();
	print_line(vformat("PLANT_TEXTURES: %d of %d textures block compressed, %.1f of %.1f MB; %d uses in materials share them.", packed, int(textures.size()), double(packed_bytes) / 1048576.0, double(packed_bytes + plain_bytes) / 1048576.0, uses));
	print_line("PLANT_TEXTURES compressed: " + list(compressed) + ".");
	print_line("PLANT_TEXTURES uncompressed: " + list(plain) + (why.is_empty() ? String(".") : " (" + why + ")."));
}

// One shader object per shader code across the sets: a set loaded from the cache brings its own copies of the shared
// plant shaders, which would each compile; its materials take the live ones instead. Meshes and textures are not
// walked into (their arrays live on the rendering server), only what holds materials.
void set_share_shaders(const Variant &p_value, HashMap<String, Ref<Shader>> &r_by_code, bool p_replace, HashSet<ObjectID> &r_seen) {
	const auto on_material = [&](Material *p_material) {
		if (ShaderMaterial *sm = Object::cast_to<ShaderMaterial>(p_material)) {
			const Ref<Shader> sh = sm->get_shader();
			Ref<Shader> tree_live = p_replace ? TreeGenerator::shared_shader_for_loaded(sh) : Ref<Shader>();
			if (tree_live.is_null() && p_replace) {
				tree_live = PlantGenerator::shared_parts_shader(sh); // The plant shader's instanced parts variant.
			}
			if (tree_live.is_valid()) {
				// A tree shader (TreeGenerator's shared ones): the live one for its code, fire code and all.
				if (tree_live != sh) {
					sm->set_shader(tree_live);
				}
			} else if (sh.is_valid()) {
				const String code = sh->get_code();
				const Ref<Shader> *live = r_by_code.getptr(code);
				if (!live) {
					r_by_code.insert(code, sh);
				} else if (p_replace && *live != sh) {
					sm->set_shader(*live);
				}
			}
		}
		if (p_replace) {
			// Process-wide textures (the trees' bark and moss, the plants' leaves) as the live ones, not this set's copy.
			material_visit_textures(p_material, [](const String &, const Ref<Texture2D> &p_texture) {
				Ref<Texture2D> live = TreeGenerator::shared_texture_for_loaded(p_texture);
				if (live.is_null()) {
					live = PlantGenerator::shared_texture_for_loaded(p_texture);
				}
				return live.is_valid() ? live : p_texture;
			});
		}
	};
	const auto on_mesh = [&](ArrayMesh *p_mesh) {
		if (p_replace) {
			PlantGenerator::set_card_lod_distances(p_mesh); // A loaded mesh carries them; its renderer side does not.
		}
	};
	set_visit(p_value, r_seen, on_material, on_mesh);
}
} // namespace

// The live plant shaders for a set loaded from the cache (one compile per shader code), as make_sets shares them.
static void share_live_shaders(Variant &p_set, Ref<Shader> (&p_shaders)[3], const Ref<Shader> &p_impostor, const Ref<Shader> &p_planes) {
	HashMap<String, Ref<Shader>> by_code;
	for (const Ref<Shader> &sh : p_shaders) {
		if (sh.is_valid()) {
			by_code.insert(sh->get_code(), sh);
		}
	}
	if (p_impostor.is_valid()) {
		by_code.insert(p_impostor->get_code(), p_impostor);
	}
	by_code.insert(p_planes->get_code(), p_planes); // the ray planes' (add_ray_planes)
	HashSet<ObjectID> seen;
	set_share_shaders(p_set, by_code, true, seen);
}

Variant PlantGenerator::_set_cached(const char *p_method, const Array &p_args, Variant (*p_make)(void *), void *p_user) {
	if (in_set_job || !Thread::is_main_thread()) {
		return p_make(p_user); // inside a cached set (its piece holds this), or on a worker (keys read resources)
	}
	const String name = set_cache_name(StringName(p_method), p_args);
	Variant out;
	if (!name.is_empty() && set_load(name, out)) {
		_plant_shader();
		_plant_shader(true);
		_impostor_shader();
		share_live_shaders(out, shaders, impostor_shader, _ray_planes_shader());
		return out;
	}
	in_set_job = !name.is_empty();
	out = p_make(p_user);
	in_set_job = false;
	if (!name.is_empty() && out.get_type() != Variant::NIL) {
		set_store(name, out);
	}
	return out;
}

void PlantGenerator::_make_set_job(void *p_jobs, uint32_t p_index) {
	MakeSetJob &job = static_cast<MakeSetJob *>(p_jobs)[p_index];
	if (!job.cache_name.is_empty() && set_load(job.cache_name, job.result)) {
		job.from_cache = true;
		return;
	}
	in_set_job = !job.cache_name.is_empty();
	_make_set_job_run(&job);
	in_set_job = false;
	if (!job.cache_name.is_empty() && job.error.is_empty() && job.result.get_type() != Variant::NIL) {
		set_store(job.cache_name, job.result);
	}
}

void PlantGenerator::_make_set_job_run(void *p_job) {
	MakeSetJob &job = *static_cast<MakeSetJob *>(p_job);
	if (job.method == SNAME("variants")) {
		Ref<PlantGenerator> pg;
		pg.instantiate();
		pg->set_preset(Preset(int(job.args[0])));
		pg->apply_preset_colors();
		job.result = pg->generate_variants(int(job.args[1]));
		return;
	}
	MethodBind *mb = ClassDB::get_method(SNAME("PlantGenerator"), job.method);
	LocalVector<const Variant *> argp;
	for (int i = 0; i < job.args.size(); i++) {
		argp.push_back(&job.args[i]);
	}
	Callable::CallError ce;
	job.result = mb->call(nullptr, argp.ptr(), argp.size(), ce);
	if (ce.error != Callable::CallError::CALL_OK) {
		job.error = Variant::get_call_error_text(job.method, argp.ptr(), argp.size(), ce);
		job.result = Variant();
	}
}

// Job-system parallelism over independent tasks (as engines split level loading and procedural
// content into jobs, e.g. Gyrling, "Parallelizing the Naughty Dog Engine Using Fibers", GDC 2015):
// each call is a task of its own, its result written to its own slot. The generators draw from
// their own seeded hashes (no global random state), so the results do not depend on the order the
// tasks run in. A worker's rendering calls that wait for an answer (a mesh's arrays, a texture read
// back) are queued for the main thread: the main thread runs that queue while it waits.
Array PlantGenerator::make_sets(const Array &p_calls) {
	LocalVector<MakeSetJob> jobs;
	jobs.resize(p_calls.size());
	for (int i = 0; i < p_calls.size(); i++) {
		const Array c = p_calls[i];
		ERR_FAIL_COND_V_MSG(c.is_empty(), Array(), vformat("PlantGenerator.make_sets: call %d is empty.", i));
		MakeSetJob &job = jobs[i];
		job.method = StringName(String(c[0]));
		if (job.method == SNAME("variants")) {
			ERR_FAIL_COND_V_MSG(c.size() < 3, Array(), "PlantGenerator.make_sets: [\"variants\", preset, count].");
			job.args.push_back(c[1]);
			job.args.push_back(c[2]);
			continue;
		}
		ERR_FAIL_COND_V_MSG(!String(job.method).begins_with("make_"), Array(), vformat("PlantGenerator.make_sets: %s is not a make_ method.", job.method));
		MethodBind *mb = ClassDB::get_method(SNAME("PlantGenerator"), job.method);
		ERR_FAIL_COND_V_MSG(!mb || !mb->is_static(), Array(), vformat("PlantGenerator.make_sets: no static method %s.", job.method));
		if (c.size() > 1) {
			job.args = c[1];
		}
		// The defaults the binding has for the arguments left out.
		const int given = job.args.size();
		const int total = mb->get_argument_count();
		ERR_FAIL_COND_V_MSG(given > total || given < total - mb->get_default_argument_count(), Array(), vformat("PlantGenerator.make_sets: %s takes %d arguments, %d given.", job.method, total, given));
		for (int a = given; a < total; a++) {
			job.args.push_back(mb->get_default_argument(a));
		}
	}
	for (MakeSetJob &job : jobs) {
		job.cache_name = set_cache_name(job.method, job.args);
	}
	// The shared shaders are made lazily, once: here, before any worker asks for them.
	_plant_shader();
	_plant_shader(true);
	_impostor_shader();
	WorkerThreadPool *wtp = WorkerThreadPool::get_singleton();
	if (!parallel_sets || jobs.size() < 2 || wtp->get_thread_count() < 2 || !Thread::is_main_thread()) {
		for (uint32_t i = 0; i < jobs.size(); i++) {
			_make_set_job(jobs.ptr(), i);
		}
	} else {
		// Lanes that take the calls in turn, one worker fewer than the pool: the main thread's flush of their rendering
		// calls compiles shaders on the workers, so a worker must stay free for it (with every worker waiting on the
		// main thread and the main thread on a worker, neither would go on: trees.md 5bc).
		struct Lanes {
			MakeSetJob *jobs = nullptr;
			uint32_t count = 0;
			SafeNumeric<uint32_t> next;
			static void run(void *p_lanes, uint32_t) {
				Lanes *l = static_cast<Lanes *>(p_lanes);
				for (uint32_t i = l->next.postincrement(); i < l->count; i = l->next.postincrement()) {
					_make_set_job(l->jobs, i);
				}
			}
		} lanes;
		lanes.jobs = jobs.ptr();
		lanes.count = jobs.size();
		const int lane_count = MIN(int(jobs.size()), MAX(1, wtp->get_thread_count() - 1));
		const WorkerThreadPool::GroupID g = wtp->add_native_group_task(&Lanes::run, &lanes, lane_count, lane_count, true, SNAME("PlantGenerator sets"));
		RenderingServer *rs = RenderingServer::get_singleton();
		while (!wtp->is_group_task_completed(g)) {
			rs->sync(); // The workers' queued rendering calls, some of them waiting on an answer.
			OS::get_singleton()->delay_usec(200);
		}
		wtp->wait_for_group_task_completion(g);
		rs->sync();
	}
	// Sets from the cache take the live shaders (the generated sets' first, by code).
	int cached = 0;
	for (const MakeSetJob &job : jobs) {
		cached += job.from_cache ? 1 : 0;
	}
	if (cached > 0) {
		HashMap<String, Ref<Shader>> by_code;
		for (const Ref<Shader> &sh : shaders) {
			if (sh.is_valid()) {
				by_code.insert(sh->get_code(), sh);
			}
		}
		if (impostor_shader.is_valid()) {
			by_code.insert(impostor_shader->get_code(), impostor_shader);
		}
		const Ref<Shader> planes = _ray_planes_shader();
		by_code.insert(planes->get_code(), planes);
		HashSet<ObjectID> seen;
		for (const MakeSetJob &job : jobs) {
			if (!job.from_cache) {
				set_share_shaders(job.result, by_code, false, seen);
			}
		}
		for (const MakeSetJob &job : jobs) {
			if (job.from_cache) {
				set_share_shaders(job.result, by_code, true, seen);
			}
		}
	}
	last_sets_cached = cached;
	if (cached > 0) {
		print_line(vformat("PlantGenerator.make_sets: %d of %d sets from the world cache.", cached, int(jobs.size())));
	}
	Array out;
	for (const MakeSetJob &job : jobs) {
		if (!job.error.is_empty()) {
			ERR_PRINT("PlantGenerator.make_sets: " + job.error);
		}
		out.push_back(job.result);
	}
	if (is_print_verbose_enabled()) {
		set_print_textures(out);
	}
	return out;
}

static constexpr int PARTS_SHADER_KEY = 2; // Instanced parts' place in PlantGenerator::shaders, and their "_plant_shader_key".

Ref<Shader> PlantGenerator::_plant_shader(bool p_silk, bool p_parts) {
	const int key = p_silk ? 1 : (p_parts ? PARTS_SHADER_KEY : 0);
	static Mutex mutex; // Asked for on the workers that make plant sets.
	MutexLock lock(mutex);
	Ref<Shader> &sh = shaders[key];
	if (sh.is_valid()) {
		return sh;
	}
	// rt_vertex_far_rest: vertex() sways a real plant mesh, so off-screen plants far away may be path traced from it.
	String code = "shader_type spatial;\nrender_mode cull_disabled, rt_vertex_far_rest, rt_vertex_hit_no_inputs, thin_shadow_caster, rt_thin_caster;\n\n";
	if (p_silk) {
		code += "#define PLANT_SILK\n";
	}
	if (p_parts && !p_silk) {
		code += "#define PLANT_PARTS\n";
	}
	code += shader_common_code();
	code += GrassField3D::get_ground_opened_shader_code();
	code += vformat("#define PLANT_LIFT %.3f\n#define PLANT_SINK %.3f\n", GROUND_LIFT, GROUND_SINK);
	code += R"(
global uniform sampler2D grass_trample_map;
global uniform vec4 grass_trample_rect;
global uniform vec4 grass_trample_live; // Outside it every read of the map is zero (size 0: everywhere).

uniform vec3 base_color : source_color = vec3(1.0);
uniform vec3 backlight_color : source_color = vec3(0.0);
uniform float roughness = 0.7;
uniform vec3 dead_color : source_color = vec3(0.36, 0.24, 0.11);
// For the path tracer's shadow rays, which take a leaf's light from its material (PlantGenerator::_set_thin_light()).
// Declared, though the shader reads none of them: a copied or cached material keeps only its shader's uniforms.
uniform vec4 rt_thin_caster_light;
uniform vec3 rt_thin_caster_light_worn;
uniform vec3 rt_thin_caster_light_dead;
uniform float stiffness = 1.0; // Over the grass: 1 bends as much, 2 half as much (trample and snow; not the wind).
// The wind's bend (docs/ideas/plant-generator.md, "Wind from measured values"): the lean (rad, tip offset over height) as
// wind_bend U^2 with U at the plant's top (drag quadratic in the wind), or wind_lin U for a crown that streamlines
// (wind_lin > 0). PlantGenerator sets both from measurements; the default is the measured herb (alfalfa).
uniform float wind_bend = 0.0021;
uniform float wind_lin = 0.0;
uniform float height = 0.3; // The plant's height, for the wind profile and the flutter.
uniform float sway_hz = 1.0; // The plant's first natural frequency (PlantGenerator::_sway_of()).
uniform float sway_damping = 0.15; // Its damping ratio.
// Rigid sway (docs/ideas/tetrahedral-cages.md, small plants): the whole plant turns about its root as one body, by
// the bend its parts take at rigid_weight, with no leaf card swing or flutter. Its motion is then one rotation, which
// a path tracer carries in the instance (or a one-tet cage) instead of capturing every vertex. Off by default.
uniform bool rigid_sway = false;
uniform bool one_organ = false; // Every organ stands on the plant's own foot (a bamboo culm): one sway for them all.
// Card reduction (plant_pose()): off where the mesh is thinned by other means. Streamed pages draw it too: their foliage
// hierarchy keeps the cards out of the simplification and drops each group of them only once every card in it has
// shrunk to nothing here (RenderingServer.mesh_set_cluster_foliage_cards(), which VegetationField3D sets from this
// rule's constants), so pages and the vertex path draw the same leaves.
uniform bool card_reduction = true;
uniform float rigid_weight = 0.6;
#ifdef PLANT_PARTS
// Instanced parts: the plant's frame (its scale included) and custom are its owner's, the ASSEMBLY_MATRIX and
// ASSEMBLY_CUSTOM built-ins (RenderingServer.mesh_set_parts: the plant's node, or its MultiMesh record); PLANT_M and
// PLANT_C are the only readers.
#else
#define PLANT_M MODEL_MATRIX
#define PLANT_C INSTANCE_CUSTOM
#define PLANT_CUSTOM0 CUSTOM0
#endif
#ifndef PLANT_SILK
// Leaves with textures and plain ones share the shader: a path tracer sorts its hits by shader first, and a plant has
// both kinds beside each other (docs/ideas/plant-generator.md, "One shader for textured and plain leaves").
uniform bool textured = false;
uniform sampler2D albedo_tex : source_color, filter_linear_mipmap_anisotropic;
uniform sampler2D normal_tex : hint_normal, filter_linear_mipmap_anisotropic;
uniform sampler2D backlight_tex : hint_default_black, filter_linear_mipmap_anisotropic; // Linear, as BaseMaterial3D reads it.
#endif

varying vec3 v_world;
varying vec2 v_light_root; // x: the light it grew in. y: the height of its root (fragment()'s MODEL_MATRIX is the node's, not a copy's).
varying vec3 v_tone; // The plant's own tone (no two plants of a species alike).
uniform float light_response = 1.0;
// Litter (PRESET_LEAF_LITTER 1, PRESET_NEEDLE_LITTER 2) takes the forest floor's scanned detail
// (VegetationField3D.load_floor_scans) in world space, as the ground under it does: rot, damp and the fine litter's
// pattern run across the fallen leaves and needles instead of each one being a clean copy of its texture.
uniform float floor_scan = 0.0;
global uniform sampler2D forest_scan_leaves : hint_default_black, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D forest_scan_needles : hint_default_black, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform vec4 forest_scan_tile;

#ifdef PLANT_SILK
// Silk (docs/ideas/vegetation.md, "Dewy webs"): threads 1 to 4 microns thick, drawn here, not modelled. Each is a line in
// the web's own plane (UV, in metres) widened to at least a pixel and faded by its true width over the pixel (Persson's
// phone-wire anti-aliasing), so a far web keeps its true mean cover; past the spacing of a family of threads the
// family's mean cover takes over. Dew and hoarfrost bead the threads (drops 0.1 to 0.4 mm), which is when webs are
// seen. Blended, not hashed or clipped: a web is mostly a thin veil of sub-pixel cover, which a hash only turns into a
// fixed sparkle; webs seldom overlap, so sorting by instance is enough, and they cast no shadow map (the drops are
// clear). COLOR.b picks the pattern: 0 a sheet (four families of broken, jittered threads), 0.5 one thread along UV.x
// (UV.y across), 1 an orb round its hub; COLOR.r thins a sheet towards its edge.
uniform vec4 silk_orb = vec4(0.12, 0.004, 28.0, 0.0); // radius, capture spiral spacing (m), radials, open sector (turns)
uniform float silk_dew = -1.0; // >= 0: this much dew, in place of the weather's (scenes without a WeatherMap3D)

float silk_h(float x) {
	return fract(sin(x * 91.3458) * 47453.5453);
}

// The cover of a thread of half width w (m) at distance d, over a pixel fp wide.
float silk_line(float d, float w, float fp) {
	float wp = max(2.0 * w, fp);
	return (1.0 - smoothstep(0.5 * wp - 0.5 * fp, 0.5 * wp + 0.5 * fp, d)) * 2.0 * w / wp;
}

// Half width along a thread at t (m): the dry silk, or the dew's beads, one in each 0.5 mm, their profile when a pixel
// resolves them and their mean width when it does not.
float silk_width(float t, float seed, float dew, float fp) {
	const float cell = 0.0005;
	float i = floor(t / cell);
	float r = dew * mix(0.08e-3, 0.28e-3, silk_h(i + seed));
	float c = (i + 0.2 + 0.6 * silk_h(i * 3.1 + seed)) * cell;
	float x = t - c;
	float profile = sqrt(max(r * r - x * x, 0.0));
	float mean = 1.5708 * r * r / cell;
	return max(1.5e-6, mix(profile, mean, smoothstep(0.5 * cell, 2.0 * cell, fp)));
}

// A family of parallel threads about s apart: cover at p.
float silk_family(vec2 p, float a, float s, float seed, float dew, float fp, float broken) {
	vec2 n = vec2(cos(a), sin(a));
	float u = dot(p, n) / s;
	float i = floor(u);
	float d = abs(u - i - 0.5 - 0.35 * (silk_h(i + seed) - 0.5)) * s;
	float t = dot(p, vec2(-n.y, n.x));
	float w = silk_width(t, i * 0.37 + seed, dew, fp);
	// Broken: a share of each thread's 2 cm lengths missing, so the sheet reads tangled, not woven.
	float on = step(broken, silk_h(floor(t / 0.02 + silk_h(i * 1.3 + seed) * 7.0) * 1.37 + i * 0.11 + seed));
	float far_k = smoothstep(0.4 * s, 1.5 * s, fp);
	return mix(silk_line(d, w, fp) * on, min(2.0 * w / s, 1.0) * (1.0 - broken), far_k);
}

float silk_cover(vec2 p, float kind, float dew, float fp) {
	if (kind < 0.25) {
		float keep = 1.0;
		for (int k = 0; k < 4; k++) {
			float a = float(k) * 0.785 + 0.4 * silk_h(float(k) + 7.0);
			keep *= 1.0 - silk_family(p, a, 0.0007 * (1.0 + 0.25 * float(k)), float(k) * 13.0, dew * 0.65, fp, 0.25);
		}
		// Denser and thinner parts a few centimetres across, as the spider laid it.
		vec2 q = p * 45.0;
		float patchy = 0.5 + 0.25 * sin(q.x + 1.7 * sin(q.y * 0.8)) + 0.25 * sin(q.y * 1.3 + 1.3 * sin(q.x * 0.7 + 2.0));
		return (1.0 - keep) * mix(0.35, 1.0, patchy);
	}
	if (kind < 0.75) {
		return silk_line(abs(p.y), silk_width(p.x, 3.0, dew, fp), fp);
	}
	// The orb: radials out to the frame (a pentagon, as _build_orb_web() ties it), the hub's tight spiral, a free zone,
	// then the capture spiral (Archimedean) out to a wavy rim; one sector open in some.
	float R = silk_orb.x;
	float r = length(p);
	float th = atan(p.y, p.x);
	float tu = th / 6.2831853 + 0.5;
	const float m = 5.0;
	float fa = mod(th - 0.3, 6.2831853 / m) - 3.14159265 / m;
	float frame = R * 1.4 * cos(3.14159265 / m) / cos(fa);
	if (r > frame) {
		return 0.0;
	}
	float N = silk_orb.z;
	float rs = 6.2831853 * max(r, 1e-4) / N;
	float k = floor(tu * N + 0.5);
	float dr = abs(tu * N + 0.5 - k - 0.5) * rs;
	float wr = silk_width(r, k * 1.3, dew * 0.8, fp);
	float cr = mix(silk_line(dr, wr, fp), min(2.0 * wr / rs, 1.0), smoothstep(0.4 * rs, 1.5 * rs, fp));
	float r_hub = 0.1 * R, r_free = 0.25 * R;
	float rim = R * (1.0 + 0.06 * sin(th * 3.0 + R * 40.0) + 0.04 * sin(th * 5.0 + 1.3));
	bool in_hub = r < r_hub;
	float sp = in_hub ? 0.0012 : silk_orb.y;
	float u = (r - (in_hub ? 0.0 : r_free)) / sp - tu;
	float ds = abs(fract(u) - 0.5) * sp;
	float on = in_hub ? 1.0 : step(r_free, r) * step(r, rim);
	if (silk_orb.w > 0.0) {
		on *= in_hub ? 1.0 : step(silk_orb.w, fract(tu + 0.25 + 0.5 * silk_orb.w));
	}
	float ws = silk_width(th * r, floor(u) * 2.1, dew * 1.4, fp); // The capture spiral's glue gathers the most water.
	float cs = mix(silk_line(ds, ws, fp), min(2.0 * ws / sp, 1.0), smoothstep(0.4 * sp, 1.5 * sp, fp));
	return 1.0 - (1.0 - cr) * (1.0 - cs * on);
}
#endif


bool plant_press_near(vec2 p) {
	return all(greaterThan(p, grass_trample_live.xy)) && all(lessThan(p, grass_trample_live.xy + grass_trample_live.zw));
}

vec3 rotate_about(vec3 v, vec3 axis, float a) {
	return v * cos(a) + cross(axis, v) * sin(a) + axis * dot(axis, v) * (1.0 - cos(a));
}

// The resonant sway's amplitude (rad) at wind speed ws: Davenport's resonant part, as GrassField3D's
// grass_weather_wind(): the Kaimal along-wind spectral density at f0 (integral length 56.7 / U, as the weather's gust
// waves) over the oscillator's band pi f0 / (4 zeta). Turbulence intensity from the weather (0.3 without one:
// Finnigan 2000, canopy top). Times the plant's response, capped.
// The lean at wind speed ws (rad) and its slope (rad per m/s, what a gust of 1 m/s adds), scaled by
// GrassField3D.wind_response over its measured default 0.12.
float plant_lean(float ws) {
	float sc = grass_wind.z > 0.0 ? grass_wind.z / 0.12 : 1.0;
	return sc * (wind_lin > 0.0 ? wind_lin * ws : wind_bend * ws * ws);
}
float plant_lean_slope(float ws) {
	float sc = grass_wind.z > 0.0 ? grass_wind.z / 0.12 : 1.0;
	return sc * (wind_lin > 0.0 ? wind_lin : 2.0 * wind_bend * ws);
}

float plant_sway_amp(float ws) {
	float resp = plant_lean_slope(ws);
	float f0 = sway_hz;
	float zeta = sway_damping;
	float ti = weather_map_rect.z > 0.0 && weather_wind_info.z > 0.0 ? weather_wind_info.z : 0.3;
	float sigma = ti * ws;
	float lu = 56.7 / max(ws, 0.3);
	float density = sigma * sigma * 4.0 * lu / pow(1.0 + 6.0 * f0 * lu, 5.0 / 3.0);
	float res = sqrt(density * 3.1416 * f0 / (4.0 * zeta));
	return min(res * resp, 0.6); // A guard: a third of the way to flat.
}

// The sway at a time, the part every organ of a plant shares: how far it rocks along and across the wind (rad).
// On top of the mean lean, each organ rocks as a damped oscillator at its own measured natural frequency (sway_hz,
// sway_damping: see PlantGenerator::_sway_of()), driven by the turbulence (plant_sway_amp()), as two waves at
// f0 (1 -+ zeta) whose beating is the lightly damped plant's gusty envelope. Across the wind about half as much as
// along it (Moore and Maguire 2004). The two waves' sum is written as its slow envelope, here, times one wave at their
// mean rate, in plant_wind_lean().
vec2 plant_sway_envelope(float ws, float time) {
	float t = time * 6.2831853 * sway_hz * sway_damping;
	return plant_sway_amp(ws) * vec2(2.0 * cos(t + 1.05), cos(0.75 * t - 0.45));
}

// Random numbers for the plant's motion: PCG (Jarzynski and Olano 2020), from the bits of what the plant and its mesh
// store. A position worked out on the way differs in its last bits between two shaders that draw the same leaf (the
// visibility resolve, compute), and the usual fract(sin(dot())) turns one such bit into another phase, another pose.
uint plant_hash(uint a, uint b) {
	uint s = (a ^ (b * 2246822519u + (b >> 15u))) * 747796405u + 2891336453u;
	uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
	return (w >> 22u) ^ w;
}

float plant_unorm(uint h) {
	return float(h >> 8u) / 16777216.0;
}

// The plant's own: from its rank and scale, as its tone, so a moved plant or world origin keeps its phases, and so do
// the path tracer's merged copies, whose model is the field's. A plant with no custom data has only its place.
uint plant_key(vec4 icustom, vec3 root) {
	ivec2 at = ivec2(floor(root.xz * 16.0 + 0.5)); // Its steps halfway between round numbers, where plants stand.
	return icustom.z > 0.0 ? plant_hash(floatBitsToUint(icustom.x), floatBitsToUint(icustom.z)) : plant_hash(uint(at.x), uint(at.y));
}

// A leaf card's, from its base in the mesh.
uint plant_card_key(vec3 base) {
	return plant_hash(plant_hash(floatBitsToUint(base.x), floatBitsToUint(base.y)), floatBitsToUint(base.z));
}

// An organ's: the plant's and its foot's place (uv2.y, plant_pose()); one key for all that stands on the plant's own foot.
uint plant_organ_key(uint plant, float foot) {
	return plant_hash(plant, one_organ || rigid_sway || fract(foot) == 0.0 ? 0u : floatBitsToUint(foot));
}

// An organ's own share of that sway.
vec2 plant_sway_phase(uint organ, float time) {
	float ph = plant_unorm(organ) * 6.2831853;
	float t = time * 6.2831853 * sway_hz;
	return vec2(cos(t + 1.05 + ph), cos(t * (1.0 + 0.05 * sway_damping) + 0.85 + 1.7 * ph));
}

// The lean (rad, along the plant's x and z) of an organ (plant_organ_key()) in the wind wl (the plant's
// frame): the mean bend and the sway, env from plant_sway_envelope(), or its product with the phase already (whole).
vec2 plant_wind_lean(vec2 wl, uint organ, float time, vec2 env, bool whole, float bend) {
	float ws = length(wl);
	if (ws <= 1e-4) {
		return vec2(0.0);
	}
	vec2 wd = wl / ws;
	vec2 sway = whole ? env : env * plant_sway_phase(organ, time);
	return wd * (bend + sway.x) + vec2(-wd.y, wd.x) * sway.y;
}

// Once per plant per frame, in compute (docs/ideas/gpu-driven-plants.md): everything vertex() reads at the plant's
// root, so no vertex works it out again in every pass. The same formulas as vertex()'s own fallback below.
// 0: the wind in the plant's frame (x, z), its mean bend (y), the far scale (w). 1: the ground opened under it, the
// snow's press (negative: none, but bodies may press the plant here, which a cull of its parts can't know). 2: the
// fire's state (x, z), the sway's envelope along and across the wind, or the whole sway for a plant of one organ, which
// the cull of its parts poses their boxes by (RenderingServer.mesh_set_part_lean()).
void instance_state() {
	vec3 root = MODEL_MATRIX[3].xyz;
	vec3 lw = inverse(mat3(MODEL_MATRIX)) * plant_wind(root, max(height, 0.05)); // At the top: the measured laws are in U(h).
	float far_scale = INSTANCE_CUSTOM.y > 0.0 ? vegetation_far_scale(INSTANCE_CUSTOM, length(root - MAIN_CAM_INV_VIEW_MATRIX[3].xyz)) : 1.0;
	float ws = length(lw.xz);
	STATE_0 = vec4(lw.x, min(plant_lean(ws), 1.1), lw.z, far_scale);
	float snow_p = snow_press(snow_pack_at(root), stiffness);
	if (one_organ && snow_p <= 0.0 && grass_trample_live.z > 0.0) {
		float reach = height * length(MODEL_MATRIX[1].xyz); // No part stands farther out than the plant is tall.
		if (all(greaterThan(root.xz + reach, grass_trample_live.xy)) && all(lessThan(root.xz - reach, grass_trample_live.xy + grass_trample_live.zw))) {
			snow_p = -1.0;
		}
	}
	STATE_1 = vec4(grass_ground_opened(root.xz), snow_p);
	STATE_1.z = clamp(STATE_1.z, -PLANT_LIFT, PLANT_SINK); // As far as the culling box allows for: the cull moves a part by it.
	vec4 fire_v = fire_state_at(root.xz);
	vec2 sway = plant_sway_envelope(ws, TIME);
	if (one_organ) {
		sway *= plant_sway_phase(plant_organ_key(plant_key(INSTANCE_CUSTOM, root), 0.0), TIME);
	}
	STATE_2 = vec4(fire_v.x, fire_v.z, sway);
}

// How far a leaf card flutters in the wind at its plant (m/s), 0 to 1, and where in its swing it is (rad): plant_pose().
// own: plant_key(); card: plant_card_key().
float plant_flutter_on(float lws) {
	return smoothstep(1.35, 1.35 * 1.3, lws);
}
float plant_flutter_phase(uint card, float card_len, uint own, float time) {
	float lph = plant_unorm(plant_hash(own, card));
	float fl = (6.0 + 4.0 * lph) * clamp(sqrt(0.1 / max(card_len, 0.01)), 0.8, 1.4);
	return time * 6.2832 * fl + 6.2832 * lph;
}
// The twist about its midrib, which turns its normal alone.
float plant_flutter_twist(float tl, float on) {
	return on * 0.785 * 0.5 * (sin(tl * 0.95 + 0.9) + sin(tl * 1.05 + 2.4));
}

// The plant's pose (card reduction, leaf and branch wind, the bend, trample, snow, sway, far scale, fire, ruts) at a
// time, from that time's half of the instance state: for this frame's VERTEX and NORMAL and, in the motion pass's one
// call (docs/ideas/gpu-driven-plants.md, step 3g), last frame's position. Work that does not change between frames
// (hashes, the trample map's reads, the rest pose) is the same expression in both, so the compiler keeps one. turn_n:
// the caller shades with n. card: the leaf card's own number (plant_card_key()).
vec3 plant_pose(vec3 v, inout vec3 n, bool turn_n, float time, bool st, vec4 s0, vec4 s1, vec4 s2, vec3 cam_w, mat4 model, vec4 custom0, vec2 uv2, vec4 icustom, uint card) {
	vec3 root = model[3].xyz;
	uint own = plant_key(icustom, root);
	float plant_rnd = plant_unorm(own);
	// Card reduction (docs/ideas/vegetation-lod-streaming.md): as a leaf card shrinks below a few
	// pixels, cards drop out in rank order, shrinking to their pivot, and the survivors grow to
	// keep the covered area (SpeedTree leaf reduction, Nanite Preserve Area). The mesh's LODs drop
	// a card's triangles only once it is gone here. Projected size at a 1080p, 60 degree view from
	// the main camera, so shadows match.
	// Not for the corners of a path tracer's cage (IN_RT_CAGE): a corner stands off the mesh, with the inputs of the leaf
	// nearest to it, and moves every leaf around it. One leaf's scale or swing about its own base would tear them all;
	// the bend below is what they share. The cage's leaves keep their full size, all of them.
	if (custom0.w >= 1.0 && !IN_RT_CAGE) {
		vec3 pivot = custom0.xyz;
		float card_len = floor(custom0.w) * 0.001 * length(model[0].xyz);
		float rank = fract(custom0.w);
		float d = max(length((model * vec4(pivot, 1.0)).xyz - cam_w), 0.01);
		float keep = clamp(card_len / d * 935.0 / 4.0, 0.125, 1.0);
		float sc = card_reduction ? smoothstep(rank, rank + 0.1, keep * 1.1) * inversesqrt(keep) : 1.0;
		v = pivot + (v - pivot) * sc;
		// Wind in levels, slowest at the stem, fastest at the leaf (SpeedTree's games wind; Unreal's Pivot Painter 2:
		// trunk, branch, leaf). The plant's main bend below moves the whole plant; here the leaves move within it, with
		// measured values (Tadrist et al. 2018, a 3 m cherry in a wind tunnel; Tadrist et al. 2015, Ficus leaves):
		// - branch: a spray's leaves (cards within about 0.35 m share a phase) swing together about their bases near
		//   the branch mode, 1 Hz (0.8 to 1.3), the amplitude growing as U^(11/6) (their appendix B), 0.1 rad at 6 m/s;
		// - flutter: each leaf twists about its midrib by torsional galloping near its torsion frequency (6 Hz cherry,
		//   8 to 14 Hz Ficus; 6 to 10 Hz here, faster for smaller leaves), starting at Uc = 1.35 m/s and saturating
		//   about 30 percent above it at about pi/4 (Ficus at 5 m/s); damping 3 to 8 percent, so two tones at
		//   f (1 -+ 0.05) beat. A little bending about the across-wind axis at the same rate.
		// Each card turns rigidly about its base (Crysis's detail bending, Sousa, GPU Gems 3, 16).
		if (uv2.x > 0.0 && !rigid_sway) {
			vec3 lw = st ? vec3(s0.x, 0.0, s0.z) : inverse(mat3(model)) * plant_wind(model[3].xyz, max(height * 0.66, 0.05));
			float lws = length(lw.xz);
			float ab = min(0.1 * pow(lws / 6.0, 11.0 / 6.0), 0.25);
			float on = plant_flutter_on(lws);
			// How far the leaf's own motion can take its tip on screen: the swing and the bending (the twist turns the
			// normal alone: every vertex lies on its own axis). It fades out below a quarter of a pixel (1080p, 60
			// degrees), or half a texel of the shadow map being drawn, so last frame's pose and the shadow passes, which
			// need no normal, leave it out for most plants (Unreal stops animating what is small on screen). The normal
			// keeps turning: far leaves twinkle in the light well past that.
			float moves = card_len * sc * (1.3 * ab + 0.1 * on) / max(d / 1870.0, SHADOW_TEXEL);
			float moved = smoothstep(0.25, 0.5, moves);
			if (lws > 0.3 && (moved > 0.0 || turn_n)) {
				vec3 cell = floor(pivot / 0.35);
				// The plant's own number (a part's is its owner's) in both, or every copy of a variant moves in step.
				float bph = plant_unorm(plant_hash(plant_hash(own, uint(int(cell.x)) * 73856093u ^ uint(int(cell.y)) * 19349663u), uint(int(cell.z))));
				float fb = 0.8 + 0.5 * bph;
				float tb = time * 6.2832 * fb + 6.2832 * bph;
				float tl = plant_flutter_phase(card, card_len, own, time);
				float fl2 = 0.5 * (sin(tl * 0.95) + sin(tl * 1.05 + 1.3));
				vec3 across = normalize(vec3(-lw.z, 0.0, lw.x));
				float a1 = ab * (sin(tb) + 0.3 * sin(2.1 * tb + 1.3)) + on * 0.1 * fl2;
				vec3 rel_l = rotate_about(v - pivot, across, a1);
				if (turn_n) {
					vec3 stalk = length(rel_l) > 1e-5 ? normalize(rel_l) : vec3(0.0, 1.0, 0.0);
					n = rotate_about(rotate_about(n, across, a1), stalk, plant_flutter_twist(tl, on));
				}
				v = mix(v, pivot + rel_l, moved);
			}
		}
	}
	float w = rigid_sway ? rigid_weight : clamp(uv2.x, 0.0, 1.0);
	// Ruts, digs and puddles (mud round 6): a light print lays the plant down, a rut or standing water takes it.
	vec3 go = st ? s1.xyz : grass_ground_opened(root.xz);
	if (w > 0.0) {
		vec2 wl = st ? s0.xz : (inverse(mat3(model)) * plant_wind(root, max(height, 0.05))).xz;
		float ws = length(wl);
		// Bodies: the trample field lays the plant down along the push, replacing the wind where
		// it is set. Each basal organ (a frond, a cane, a tiller) turns about its own base, whose
		// place uv2.y carries; the push's direction comes from the field at that base and at this
		// part, its strength from whichever is pressed harder.
		float turns = floor(uv2.y);
		float dist = rigid_sway ? 0.0 : (uv2.y - turns) * 2.0;
		float ha = (turns + 0.5) / 1024.0 * 6.2831853;
		vec3 pivot = vec3(cos(ha) * dist, 0.0, sin(ha) * dist);
		vec3 rel = v - pivot;
		vec2 hd = rel.xz; // The way this part reaches out from its base.
		float hl = length(hd);
		hd = hl > 1e-4 ? hd / hl : vec2(0.0);
		float upright = max(rel.y, 0.0) / max(max(rel.y, 0.0) + hl, 1e-4);
		if (rigid_sway) {
			upright = 1.0; // Pressed as one body too: laid along the push, no part swung about its own base.
		}
		float press = 0.0;
		vec2 push = vec2(0.0);
		vec2 pw = (model * vec4(pivot, 1.0)).xz;
		vec2 rest_xz = (model * vec4(v, 1.0)).xz;
		// The trample map only where it holds any press near this part or its base: elsewhere every read of it is zero.
		// Most plants have nothing pressing them, and skip all of this.
		bool trampled = grass_trample_live.z > 0.0 && (plant_press_near(pw) || plant_press_near(rest_xz));
		float snow_p = st ? s1.w : snow_press(snow_pack_at(root), stiffness);
		if (trampled || go.x > 0.0 || snow_p > 0.0) {
			mat3 to_local = inverse(mat3(model));
			if (trampled) {
				vec2 ub = (pw - grass_trample_rect.xy) / grass_trample_rect.zw;
				vec2 uv = (rest_xz - grass_trample_rect.xy) / grass_trample_rect.zw;
				vec2 tb = textureLod(grass_trample_map, ub, 0.0).rg * float(all(greaterThan(ub, vec2(0.0))) && all(lessThan(ub, vec2(1.0))));
				vec2 tv = textureLod(grass_trample_map, uv, 0.0).rg * float(all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0))));
				press = smoothstep(0.0, 1.0, min(max(length(tb), length(tv)), 1.0));
				vec2 b = tb * 2.0 + tv;
				if (press > 1e-3 && length(b) > 1e-4) {
					push = normalize((to_local * vec3(b.x, 0.0, b.y)).xz) * 1.2 / max(sqrt(stiffness), 0.3);
				}
			}
			float ga = plant_rnd * 6.2831853;
			if (go.x > press) {
				// Pressed into the ground: laid over its own way, as a wheel or boot leaves a plant.
				press = go.x;
				push = normalize((to_local * vec3(cos(ga), 0.0, sin(ga))).xz) * 1.2 / max(sqrt(stiffness), 0.3);
			}
			// Snow (docs/ideas/world-links.md): a settled pack's weight bows the plant down and out, each part
			// over its own side, till it lies under the snow; it rises again as the pack melts.
			if (snow_p > press) {
				vec2 own = normalize((to_local * vec3(cos(ga), 0.0, sin(ga))).xz);
				press = snow_p;
				push = (hl > 1e-4 ? hd : own) * 1.2 / max(sqrt(stiffness), 0.3);
			}
		}
		vec2 off = plant_wind_lean(wl, plant_organ_key(own, uv2.y), time, st ? s2.zw : plant_sway_envelope(ws, time), st && one_organ, st ? s0.y : min(plant_lean(ws), 1.1));
		// Upright parts lean about their base along the push (or the wind). Parts that spread out
		// (fronds, arching canes, rosette leaves) cannot be leaned sideways without rolling them
		// over: they are laid down by the push's outward share and swung about their base by its
		// sideways share.
		float out_share = dot(push, hd);
		vec2 side = push - out_share * hd;
		out_share = abs(out_share); // Pressed down and outwards, never folded back over its base.
		vec2 lean = mix(off, mix(hd * out_share, push, upright), press);
		float ang = min(length(lean), 1.3) * w;
		float rest_y = v.y;
		if (ang > 1e-4) {
			vec3 axis = normalize(cross(vec3(0.0, 1.0, 0.0), vec3(lean.x, 0.0, lean.y)));
			rel = rotate_about(rel, axis, ang);
			n = rotate_about(n, axis, ang);
		}
		float swing = press * (1.0 - upright) * dot(side, vec2(-hd.y, hd.x)) * 0.6 * w;
		if (abs(swing) > 1e-4) {
			rel = rotate_about(rel, vec3(0.0, -1.0, 0.0), swing);
			n = rotate_about(n, vec3(0.0, -1.0, 0.0), swing);
		}
		v = pivot + rel;
		// Spreading parts laid down past flat would go under the ground (not in rigid sway: one body, one rotation).
		if (!rigid_sway) {
			v.y = max(v.y, min(rest_y, 0.01 * w));
		}
		// No hand-set flutter on top (it had no measurement behind it): the leaves' own flutter is the cards' measured
		// torsion above (Tadrist et al. 2015, 2018), the plant's motion the measured bend and sway.
	}
	// Far distance (docs/ideas/plant-generator.md, stage 6): VegetationField3D gives each instance
	// its blue-noise rank among the plants kept there (x) and its species' range (y). The share
	// kept falls from 1 at 35% of the range to 0 at the range, or with a far tail (far_reach) from
	// half the range with the square of the distance; a plant shrinks to nothing as the share
	// passes its rank, and the survivors grow to hold the cover (Horizon Zero Dawn's thinning by
	// rank, Ghost of Tsushima's widening). Measured from the main camera, so
	// shadow and other passes thin the same plants; the ground's colour takes over (vegetation_far()).
	if (icustom.y > 0.0) {
		v *= st ? s0.w : vegetation_far_scale(icustom, length(model[3].xyz - cam_w));
	}
	// Fire (vegetation_fire.h): a herb under the flame shrivels towards its base as it burns.
	vec4 fire_v = st ? vec4(s2.x, 0.0, s2.y, 0.0) : fire_state_at(model[3].xz);
	if (fire_v.x > 0.0) {
		float b = fire_v.x * (1.0 - smoothstep(0.7, 1.3, height / max(fire_v.z, 0.02)));
		v *= vec3(mix(1.0, 0.75, b), mix(1.0, 0.3, b), mix(1.0, 0.75, b));
	}
	// Torn out where the soil opened (a dither by the plant, so a rut's edge thins), and standing on the dented ground.
	v *= 1.0 - step(plant_rnd, 0.97 * go.y + 0.02) * step(1e-3, go.y);
	if (go.z != 0.0) {
		v -= inverse(mat3(model)) * vec3(0.0, clamp(go.z, -PLANT_LIFT, PLANT_SINK), 0.0); // As far as the culling box allows for.
	}
	return v;
}

void vertex() {
#ifdef PLANT_PARTS
	// Instanced parts (ArrayMesh.parts, PlantGenerator::_assemble_with_parts): MODEL_MATRIX is the plant's frame times
	// this part's record (ASSEMBLY_PART_MATRIX). The plant's own frame and custom are its owner's (ASSEMBLY_MATRIX,
	// ASSEMBLY_CUSTOM); the
	// part's vertex is shaped in the plant's space, as a grown leaf's, and put back in the record's after.
	mat4 PLANT_M = ASSEMBLY_MATRIX;
	mat4 part_m = ASSEMBLY_PART_MATRIX;
	vec4 PLANT_C = ASSEMBLY_CUSTOM;
	vec4 PLANT_CUSTOM0 = vec4((part_m * vec4(CUSTOM0.xyz, 1.0)).xyz, CUSTOM0.w);
	// Where the part hangs and which way it points: two may share a node. The way is not taken bit for bit, as the axis
	// is scaled by how far its plant is thinned; in steps halfway between round numbers, as many parts lie along an axis.
	ivec3 part_way = ivec3(floor(normalize(part_m[0].xyz) * 16.0 + 0.5));
	uint part_key = plant_hash(plant_hash(floatBitsToUint(part_m[3].x), floatBitsToUint(part_m[3].y)), floatBitsToUint(part_m[3].z));
	uint PLANT_CARD = plant_hash(plant_card_key(CUSTOM0.xyz), plant_hash(part_key, uint(part_way.x) * 73856093u ^ uint(part_way.y) * 19349663u ^ uint(part_way.z) * 83492791u));
	// Per-plant values (wind at the plant, ground, snow, fire): the owner's. A part under MultiMesh records reads the
	// instance state of its owner record (INSTANCE_INDEX there is the record; set 2 holds the owner MultiMesh's states,
	// written once per plant by the owner's own materials, which share this shader's instance_state() and uniforms).
	// Elsewhere (a part of a lone mesh, a record no pass gathered this frame, the path tracer) it is not valid and
	// plant_pose() works the values out per vertex. Per-plant work once per plant, not once per part vertex (as
	// Unreal's per-instance data and Nanite Assemblies' part transforms composed before the vertex stage).
	bool st = INSTANCE_STATE_VALID;
	bool prev_st = INSTANCE_STATE_PREVIOUS_VALID;
	vec3 rest_v = (part_m * vec4(VERTEX, 1.0)).xyz;
	vec3 rest_n = normalize(mat3(part_m) * NORMAL);
	// The part moves as its stem does where it hangs: the record's weight (PlantGenerator::wind_joint).
	vec2 PLANT_UV2 = vec2(UV2.x * INSTANCE_CUSTOM.x, UV2.y);
#else
	// Per-plant values from instance_state() when this frame's pass wrote them, else worked out here.
	bool st = INSTANCE_STATE_VALID;
	bool prev_st = INSTANCE_STATE_PREVIOUS_VALID;
	vec3 rest_v = VERTEX;
	vec3 rest_n = NORMAL;
	vec2 PLANT_UV2 = UV2;
	uint PLANT_CARD = plant_card_key(CUSTOM0.xyz);
#endif
	// The path tracer's any-hit (IN_ANY_HIT: a shadow ray through the leaves, which it lets through by their colour and
	// back light) needs only the plant's tone and light here: the hit is already where raster draws it, so none of the
	// shape below runs there (the sea's minimal any-hit pass, NVIDIA's ray tracing best practices).
	v_light_root = vec2(vegetation_light_of(PLANT_C.y), PLANT_M[3].y);
	// Each plant's own tone, so repeated variants do not read as copies: its leaves a little
	// lighter or darker (up to 8%) and yellower or bluer (up to 5%), as plants of one species
	// differ by genotype, age and the soil under them. Mean 1, so far colours hold.
	{
		// From the instance's rank and scale (per plant, and kept by the path tracer's merged
		// copies, where PLANT_M is the field's).
		vec2 hk = vec2(PLANT_C.x, PLANT_C.z);
		float h1 = fract(sin(dot(hk, vec2(39.3468, 11.1353))) * 24634.6345);
		float h2 = fract(sin(dot(hk, vec2(73.1567, 52.2353))) * 31758.2347);
		float lv = 1.0 + 0.16 * (h1 - 0.5);
		float yl = 0.1 * (h2 - 0.5);
		v_tone = lv * vec3(1.0 + yl, 1.0 + 0.3 * yl, 1.0 - yl);
		// Regrowth on burnt ground (VegetationField3D, w's fraction): the first season's shoots come up a lighter,
		// fresher yellow-green than the stand around (young leaves, richer in nitrogen on the ash: the post-fire
		// green flush), fading over a year and a half. Living tissue only.
		float flush = fract(PLANT_C.w) / 0.99;
		v_tone *= mix(vec3(1.0), vec3(1.10, 1.22, 0.84), clamp(flush, 0.0, 1.0) * light_response);
	}
	// Nor in its closest hit (docs/ideas/plant-generator.md, "A hit does not pose the plant again"): the traced plant has
	// its shape, from its capture or its cage, and the varyings above need none of it.
	if (!IN_RAY_TRACING) {
		vec3 n = rest_n;
		vec3 pose = plant_pose(rest_v, n, !IN_SHADOW_PASS, TIME, st, INSTANCE_STATE_0, INSTANCE_STATE_1, INSTANCE_STATE_2, MAIN_CAM_INV_VIEW_MATRIX[3].xyz, PLANT_M, PLANT_CUSTOM0, PLANT_UV2, PLANT_C, PLANT_CARD);
		v_world = (PLANT_M * vec4(pose, 1.0)).xyz;
#ifdef PLANT_PARTS
		// The part record is a rotation times a uniform scale (its thinning's growth) and a move
		// (PlantGenerator::_assemble_with_parts), so its inverse is the transpose over the squared scale.
		mat3 part_rt = transpose(mat3(part_m)) / dot(part_m[0].xyz, part_m[0].xyz);
		mat4 part_inv = mat4(vec4(part_rt[0], 0.0), vec4(part_rt[1], 0.0), vec4(part_rt[2], 0.0), vec4(-(part_rt * part_m[3].xyz), 1.0));
		VERTEX = (part_inv * vec4(pose, 1.0)).xyz;
		NORMAL = normalize(mat3(part_inv) * n);
#else
		VERTEX = pose;
		NORMAL = n;
#endif
		// Last frame's position in this one call (step 3g), from last frame's half of the state and camera.
		if (PREVIOUS_VERTEX_WANTED) {
			vec3 prev_n = rest_n;
			vec3 prev = plant_pose(rest_v, prev_n, false, PREV_TIME, prev_st, INSTANCE_STATE_PREVIOUS_0, INSTANCE_STATE_PREVIOUS_1, INSTANCE_STATE_PREVIOUS_2, PREVIOUS_MAIN_CAM_INV_VIEW_MATRIX[3].xyz, PLANT_M, PLANT_CUSTOM0, PLANT_UV2, PLANT_C, PLANT_CARD);
#ifdef PLANT_PARTS
			prev = (part_inv * vec4(prev, 1.0)).xyz;
#endif
			PREVIOUS_VERTEX = prev;
		}
		if (IN_RT_CAGE && VERTEX_ID == 0) {
			// What its hits twist a leaf by (below): how far the wind sets the plant's leaves fluttering, its key and its
			// scale. A hit would work the whole wind out again, and from a matrix that holds its bit of the cage's bend.
			vec3 lw = inverse(mat3(PLANT_M)) * plant_wind(PLANT_M[3].xyz, max(height * 0.66, 0.05));
			RT_KEEP_0 = uvec4(floatBitsToUint(plant_flutter_on(length(lw.xz))), plant_key(PLANT_C, PLANT_M[3].xyz), floatBitsToUint(length(PLANT_M[0].xyz)), 0u);
		}
	} else if (!IN_ANY_HIT && !IN_SHAPED_HIT && !IN_SHADOW_PASS && !rigid_sway && PLANT_CUSTOM0.w >= 1.0 && PLANT_UV2.x > 0.0) {
		// A plant traced through its cage: the cage leans and swings the leaves, but a leaf's twist turns its normal alone,
		// which no cage carries. Far leaves twinkle in the light by it. The wind there is the plant's, kept above with the
		// cage's corners; a plant without them stands still, its leaves too.
		float on = uintBitsToFloat(RT_KEEP_0.x);
		vec3 stalk = rest_v - PLANT_CUSTOM0.xyz;
		if (on > 0.0 && dot(stalk, stalk) > 1e-10) {
			float card_len = floor(PLANT_CUSTOM0.w) * 0.001 * uintBitsToFloat(RT_KEEP_0.z);
			vec3 n = rotate_about(rest_n, normalize(stalk), plant_flutter_twist(plant_flutter_phase(PLANT_CARD, card_len, RT_KEEP_0.y, TIME), on));
#ifdef PLANT_PARTS
			n = transpose(mat3(part_m)) * n;
#endif
			NORMAL = normalize(n);
		}
	}
}

void fragment() {
	// At a path traced hit, the hit itself: where raster's v_world is, with no vertex() shape run for it.
	vec3 leaf_w = IN_RAY_TRACING ? (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz : v_world;
	vec3 albedo = base_color * COLOR.rgb;
	vec3 back = backlight_color;
#ifndef PLANT_SILK
	vec3 normal_map = vec3(0.5, 0.5, 1.0);
	if (textured) {
		albedo *= texture(albedo_tex, UV).rgb;
		back = texture(backlight_tex, UV).rgb;
		if (!IN_ANY_HIT) {
			normal_map = texture(normal_tex, UV).rgb;
			if (!FRONT_FACING) {
				// The engine turns the normal towards the viewer, not the tangents: a vein sunk into the upper side stands
				// out of the underside.
				normal_map.xy = 1.0 - normal_map.xy;
			}
		}
	}
	if (!IN_ANY_HIT) {
		NORMAL_MAP = normal_map;
	}
#endif
	// Wear (vertex alpha): the blade yellows, then browns; dead tissue keeps the veins' pattern
	// (the texture's brightness), lets less light through and turns matte.
	float dead = 1.0 - COLOR.a;
	if (dead > 0.0) {
		float luma = dot(albedo, vec3(0.2126, 0.7152, 0.0722));
		vec3 yellow = vec3(0.30, 0.20, 0.025) * clamp(luma * 8.0, 0.6, 1.4);
		vec3 brown = dead_color * clamp(luma * 6.0, 0.55, 1.5);
		albedo = mix(albedo, mix(yellow, brown, smoothstep(0.35, 0.85, dead)), smoothstep(0.0, 0.5, dead));
		back *= 1.0 - 0.7 * dead;
	}
	albedo *= v_tone;
	if (floor_scan > 0.0) {
		bool needle = floor_scan > 1.5;
		float tile = needle ? forest_scan_tile.y : forest_scan_tile.x;
		if (tile > 0.0) {
			// Two placements turned against each other, as the ground's ff_scan(), offset so a leaf does not repeat
			// the floor just under it.
			vec2 q = leaf_w.xz / tile + vec2(0.23, 0.61);
			vec2 q2 = mat2(vec2(0.6, 0.8), vec2(-0.8, 0.6)) * q + vec2(0.37, 0.71);
			float w = step(0.5, fract(sin(dot(floor(leaf_w.xz * 0.25), vec2(12.9898, 78.233))) * 43758.5453));
			float d = needle ? mix(texture(forest_scan_needles, q).r, texture(forest_scan_needles, q2).r, w)
							 : mix(texture(forest_scan_leaves, q).r, texture(forest_scan_leaves, q2).r, w);
			albedo *= mix(1.0, 2.0 * d, 0.7);
			// And seven times larger, as the ground under it: metre-scale drifts of damp, darker and drier, paler litter.
			vec2 m = leaf_w.xz / (tile * 7.0) + vec2(0.11, 0.43);
			float dm = needle ? texture(forest_scan_needles, m).r : texture(forest_scan_leaves, m).r;
			albedo *= mix(1.0, 2.0 * dm, 0.55);
		}
	}
	// Living tissue acclimates to its light (sun and shade leaves); litter and dead tissue do not.
	albedo = mix(albedo, vegetation_light_tint(albedo, v_light_root.x), light_response * (1.0 - dead));
	float rough = roughness;
	float metallic = 0.0;
	float specular = 0.35; // Leaf cuticle.
	vec3 n_world = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	// Fire: charred under the flame, scorched brown up to the scorch height; the burning band glows.
	// At this point's own world position, and the height above the plant's base clamped to its height: the path
	// tracer reruns vertex() for a merged MultiMesh with the field's transform, not the plant's.
	vec3 fire_w = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	vec4 fire_s = fire_state_at(fire_w.xz);
	float fire_n = fract(sin(dot(floor(fire_w * 25.0), vec3(12.9898, 78.233, 37.719))) * 43758.5453);
	float burnt = fire_foliage_apply(fire_s, clamp(fire_w.y - v_light_root.y, 0.0, height), fire_n, albedo, rough);
	back *= 1.0 - burnt;
	if (!IN_ANY_HIT) {
		EMISSION = fire_glow_color(fire_s.y) * 4.0 * burnt;
	}
	// Mud thrown or splashed onto it (mud round 7), thickest low down.
	float mud_c = grass_mud_apply(grass_ground_mud(fire_w.xz), fire_w, clamp(fire_w.y - v_light_root.y, 0.0, height), albedo);
	rough = mix(rough, 0.85, mud_c);
	back *= 1.0 - mud_c;
	// Rain: leaves barely soak (low porosity), they darken a little and turn glossy. They stay wet while the canopy's
	// water (WeatherMap3D, Rutter's interception store) is held on them, after the ground has begun to dry, and the water
	// stands on them as beads (rain_surface_beads(); upward faces hold them, undersides shed them).
	{
		float leaf_wet = max(weather_wetness_at(leaf_w), weather_canopy_wetness_at(leaf_w));
		weather_wetness_apply(leaf_wet, n_world.y, metallic, 0.15, albedo, rough);
#if defined(RT)
		float bead_fp = 0.0;
#else
		vec3 bead_fw = fwidth(leaf_w);
		float bead_fp = max(max(bead_fw.x, bead_fw.y), bead_fw.z);
#endif
		vec4 bead = rain_surface_beads(leaf_w, n_world, leaf_wet * smoothstep(-0.2, 0.6, n_world.y), bead_fp);
		if (bead.w > 0.0) {
			NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(bead.xyz, 0.0)).xyz);
			rough = mix(rough, 0.05, bead.w);
			specular = mix(specular, 0.5, bead.w);
			albedo *= 1.0 - 0.5 * bead.w;
		}
	}
	weather_frost_apply(weather_frost_at(leaf_w), n_world.y, albedo, rough);
	weather_rime_apply(weather_rime_at(leaf_w), n_world, leaf_w, albedo, rough);
	// Salt spray burns the leaves near the sea (WeatherMap3D sea_spray), leaf by leaf.
	weather_salt_burn_apply(weather_salt_at(leaf_w), fract(sin(dot(floor(leaf_w * 6.0), vec3(12.9898, 78.233, 37.719))) * 43758.5453), albedo);
	// Snow lies on the faces that look up.
	vec4 snow_s = snow_cover_at(leaf_w);
	float snow = snow_cover_weight(snow_s.x, 60.0, n_world, n_world);
	snow_cover_apply(snow, snow_s.y, snow_s.z, albedo, rough, metallic, specular);
#ifdef PLANT_SILK
	{
		// Dew (the weather's surface water) and hoarfrost bead the silk; dry, it is all but unseen.
		float frost_k = smoothstep(0.0, 0.05, weather_frost_at(leaf_w));
		float dew = silk_dew >= 0.0 ? silk_dew : smoothstep(0.03, 0.4, weather_wetness_at(leaf_w));
		dew = max(dew, frost_k);
#if defined(RT)
		float fp = length(leaf_w - CAMERA_POSITION_WORLD) * 0.0011 / max(abs(dot(n_world, normalize(CAMERA_POSITION_WORLD - leaf_w))), 0.2);
#else
		float fp = max(length(fwidth(UV)) * 0.7, 1e-5);
#endif
		float cover = silk_cover(UV, COLOR.b, dew, fp) * mix(1.0, COLOR.r, step(COLOR.b, 0.25));
		// Water beads: clear lenses that throw back glints and pass the light through; hoarfrost: white and matt.
		albedo = mix(vec3(0.82, 0.84, 0.86), vec3(0.92), frost_k);
		rough = mix(0.12, 0.55, frost_k);
		specular = 0.5;
		metallic = 0.0;
		back = vec3(0.6) * (1.0 - frost_k);
		ALPHA = cover;
	}
#endif
	ALBEDO = albedo;
	BACKLIGHT = back * (1.0 - snow);
	// The any-hit passes a shadow ray on by the colour and the back light alone (rt_shadow_transmittance()).
	if (!IN_ANY_HIT) {
		ROUGHNESS = rough;
		METALLIC = metallic;
		SPECULAR = specular;
	}
}
)";
	sh.instantiate();
	sh->set_code(GrassField3D::add_camera_cutout(code));
	if (key == PARTS_SHADER_KEY) {
		sh->set_meta(SNAME("_plant_shader_key"), key); // A loaded set's parts take the live one (set_share_shaders).
	}
	return sh;
}

Ref<Shader> PlantGenerator::shared_parts_shader(const Ref<Shader> &p_loaded) {
	if (p_loaded.is_null() || !p_loaded->has_meta(SNAME("_plant_shader_key"))) {
		return Ref<Shader>();
	}
	const int key = p_loaded->get_meta(SNAME("_plant_shader_key"));
	if (key != PARTS_SHADER_KEY) {
		return Ref<Shader>();
	}
	const Ref<Shader> live = _plant_shader(false, true);
	return live->get_code() == p_loaded->get_code() ? live : Ref<Shader>();
}

void PlantGenerator::free_shaders() {
	shaders[0].unref();
	shaders[1].unref();
	shaders[2].unref();
	impostor_shader.unref();
	impostor_shader_filtered.unref();
	ray_planes_shader.unref();
}

// Climber leaves for the trees' vines, one leaf per mesh (docs/ideas/plant-generator.md,
// "Climber leaves"). Ivy (Hedera helix): palmate, 3 to 5 shallow lobes, dark and glossy with pale
// veins. Old man's beard (Clematis vitalba): pinnate, five ovate leaflets on a rachis that twines.
// Honeysuckle (Lonicera periclymenum): ovate to elliptic, entire, short-stalked, dull green.
Array PlantGenerator::make_climber_leaves(int p_climber, int p_variants) {
	Array out;
	const int climber = p_climber == PRESET_IVY ? CLIMBER_IVY : CLAMP(p_climber, 0, int(CLIMBER_IVY_ADULT));
	Ref<PlantGenerator> g;
	g.instantiate();
	g->preset = PRESET_IVY; // Ivy's texture spec, adjusted below for the others.
	g->leaf_wear = 0.25f; // A few bites and the odd yellowing leaf among the four.
	Leaf l;
	l.length = 1.0f;
	l.segments = 8;
	float roughness = 0.6f;
	LeafTexture t = g->_leaf_texture_spec(false);
	switch (climber) {
		case CLIMBER_IVY:
			g->leaf_color = Color(0.05f, 0.15f, 0.04f);
			l.shape = LEAF_PALMATE;
			l.lobes = 2;
			l.lobe_depth = 0.28f;
			l.width = 1.1f;
			l.fold = 0.1f;
			l.bend = 0.15f;
			break;
		case CLIMBER_IVY_ADULT:
			// Ivy's adult shoots, which stand out from the stem where an old plant reaches the light
			// (heteroblasty, Metcalfe 2005 Biol. Flora Br. Isles: Hedera helix): ovate to rhombic,
			// entire, tapering to a point, a little paler and glossier than the lobed juvenile leaves.
			g->leaf_color = Color(0.07f, 0.19f, 0.05f);
			l.shape = LEAF_OVATE;
			l.width = 0.62f;
			l.fold = 0.12f;
			l.bend = 0.12f;
			l.petiole = 0.08f;
			roughness = 0.5f;
			break;
		case CLIMBER_CLEMATIS:
			g->leaf_color = Color(0.1f, 0.24f, 0.06f);
			l.shape = LEAF_OVATE;
			l.width = 0.55f;
			l.fold = 0.15f;
			l.bend = 0.3f;
			roughness = 0.72f;
			break;
		default: // CLIMBER_HONEYSUCKLE
			g->leaf_color = Color(0.11f, 0.25f, 0.08f);
			l.shape = LEAF_OVATE;
			l.width = 0.55f;
			l.fold = 0.2f;
			l.bend = 0.25f;
			l.petiole = 0.06f;
			roughness = 0.75f;
			break;
	}
	t = g->_leaf_texture_spec(false);
	t.leaf = l;
	t.aspect = l.width;
	if (climber == CLIMBER_IVY || climber == CLIMBER_IVY_ADULT) {
		t.venation = VENATION_PALMATE;
		t.vein = Color(0.38f, 0.45f, 0.3f);
		t.yellowing = 0.1f;
		t.spots = 0.15f;
	} else {
		t.venation = VENATION_PINNATE;
		t.yellowing = 0.2f;
		t.spots = 0.2f;
	}
	const TextureSet ts = g->_bake_leaf_texture(t, 9001u + uint32_t(climber) * 101u);
	Ref<ShaderMaterial> mat = g->_textured_material(ts, roughness);
	mat->set_shader_parameter("height", 1.0f);
	mat->set_shader_parameter("stiffness", 1.5f);
	mat->set_shader_parameter("light_response", 1.0f);
	const Basis flat = organ_frame(Vector3(0, 0, 1), Vector3(0, 1, 0));
	for (int v = 0; v < MAX(p_variants, 1); v++) {
		g->seed = v;
		g->rng.seed(uint64_t(9001 + climber * 31 + v));
		for (Builder &b : g->builders) {
			b = Builder();
		}
		g->organ = 0;
		g->organ_bases.clear();
		Leaf lv = l;
		lv.width = l.width * g->_rand(0.9f, 1.1f);
		lv.bend = l.bend * g->_rand(0.7f, 1.3f);
		lv.twist = g->_rand(-0.15f, 0.15f);
		if (climber == CLIMBER_CLEMATIS) {
			// A rachis with two opposite pairs of stalked leaflets and one at the tip.
			Leaf rachis;
			rachis.shape = LEAF_LINEAR;
			rachis.length = 0.62f;
			rachis.width = 0.025f;
			rachis.fold = 0.0f;
			rachis.bend = 0.2f;
			rachis.segments = 4;
			g->_add_leaf(SURFACE_LEAF, Transform3D(flat, Vector3()), rachis, 0.0f);
			const float at[2] = { 0.3f, 0.58f };
			for (int k = 0; k < 2; k++) {
				for (int side = -1; side <= 1; side += 2) {
					Leaf lf = lv;
					lf.length = g->_rand(0.36f, 0.44f) * (k == 0 ? 1.0f : 0.92f);
					lf.width = lf.length * lv.width;
					const Vector3 d = Vector3(float(side), 0.0f, 0.55f).normalized();
					g->_add_leaf(SURFACE_LEAF, Transform3D(organ_frame(d, Vector3(0, 1, 0)), Vector3(0.012f * side, 0.002f, at[k] * 0.62f)), lf, 0.3f + 0.3f * k);
				}
			}
			Leaf tip = lv;
			tip.length = 0.38f;
			tip.width = tip.length * lv.width;
			g->_add_leaf(SURFACE_LEAF, Transform3D(flat, Vector3(0.0f, 0.003f, 0.6f)), tip, 0.8f);
		} else {
			lv.width = lv.width * lv.length;
			g->_add_leaf(SURFACE_LEAF, Transform3D(flat, Vector3()), lv, 0.0f);
		}
		Builder &b = g->builders[SURFACE_LEAF];
		b.normals.resize(b.verts.size());
		b.normals.fill(Vector3());
		Vector3 *nw = b.normals.ptrw();
		const Vector3 *vr = b.verts.ptr();
		int *iw = b.indices.ptrw();
		for (int i = 0; i < b.indices.size(); i += 3) {
			SWAP(iw[i + 1], iw[i + 2]);
		}
		for (int i = 0; i < b.indices.size(); i += 3) {
			const int i0 = b.indices[i];
			const int i1 = b.indices[i + 2];
			const int i2 = b.indices[i + 1];
			const Vector3 fn = (vr[i1] - vr[i0]).cross(vr[i2] - vr[i0]);
			nw[i0] += fn;
			nw[i1] += fn;
			nw[i2] += fn;
		}
		for (int i = 0; i < b.verts.size(); i++) {
			nw[i] = nw[i].length_squared() > 0.0f ? nw[i].normalized() : Vector3(0, 1, 0);
		}
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = b.verts;
		arrays[Mesh::ARRAY_NORMAL] = b.normals;
		arrays[Mesh::ARRAY_TEX_UV] = b.uvs;
		arrays[Mesh::ARRAY_TEX_UV2] = b.uv2s;
		arrays[Mesh::ARRAY_COLOR] = b.colors;
		arrays[Mesh::ARRAY_INDEX] = _without_empty_triangles(b.verts, b.uv2s, b.indices);
		_texture_tangents(arrays);
		Ref<ArrayMesh> m;
		m.instantiate();
		m->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		m->surface_set_material(0, mat);
		m->set_name(vformat("climber_leaf_%d_%d", climber, v));
		out.push_back(m);
	}
	return out;
}

// Per-vertex tangents along U for a surface whose normal map follows its UVs (Lengyel 2001, "Computing tangent space
// basis vectors for an arbitrary mesh", one per vertex as the surface shares them), W as SurfaceTool::generate_tangents()
// sets it: cross(normal, tangent) * W points up in the texture, against V. Without them the engine makes up tangents from
// the normals alone, and a leaf's veins are lit from any side. p_lods: vertices only a level uses are found there.
void PlantGenerator::_texture_tangents(Array &r_arrays, const Dictionary &p_lods) {
	const PackedVector3Array verts = r_arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = r_arrays[Mesh::ARRAY_NORMAL];
	const PackedVector2Array uvs = r_arrays[Mesh::ARRAY_TEX_UV];
	const int count = verts.size();
	if (count == 0 || normals.size() != count || uvs.size() != count) {
		return;
	}
	LocalVector<Vector3> along_u, along_v;
	LocalVector<bool> found;
	along_u.resize_initialized(count);
	along_v.resize_initialized(count);
	found.resize_initialized(count);
	auto add = [&](const PackedInt32Array &p_indices) {
		LocalVector<int> touched;
		for (int i = 0; i + 2 < p_indices.size(); i += 3) {
			const int v[3] = { p_indices[i], p_indices[i + 1], p_indices[i + 2] };
			const Vector3 e1 = verts[v[1]] - verts[v[0]];
			const Vector3 e2 = verts[v[2]] - verts[v[0]];
			const Vector2 d1 = uvs[v[1]] - uvs[v[0]];
			const Vector2 d2 = uvs[v[2]] - uvs[v[0]];
			const real_t det = d1.cross(d2);
			if (Math::abs(det) < 1e-12) {
				continue; // No area in the texture: it says nothing about U.
			}
			// Larger triangles count for more.
			const real_t area = e1.cross(e2).length();
			const Vector3 u = ((e1 * d2.y - e2 * d1.y) / det).normalized() * area;
			const Vector3 w = ((e2 * d1.x - e1 * d2.x) / det).normalized() * area;
			for (int k : v) {
				if (!found[k]) {
					along_u[k] += u;
					along_v[k] += w;
					touched.push_back(k);
				}
			}
		}
		for (int k : touched) {
			found[k] = true;
		}
	};
	add(r_arrays[Mesh::ARRAY_INDEX]);
	for (const Variant &key : p_lods.get_key_list()) {
		add(p_lods[key]);
	}
	PackedFloat32Array tangents;
	tangents.resize(count * 4);
	float *tw = tangents.ptrw();
	for (int i = 0; i < count; i++) {
		const Vector3 n = normals[i].normalized();
		Vector3 t = along_u[i] - n * n.dot(along_u[i]);
		if (t.length_squared() < 1e-20) {
			t = n.get_any_perpendicular();
		}
		t.normalize();
		tw[i * 4 + 0] = t.x;
		tw[i * 4 + 1] = t.y;
		tw[i * 4 + 2] = t.z;
		tw[i * 4 + 3] = n.cross(t).dot(along_v[i]) > 0.0f ? -1.0f : 1.0f;
	}
	r_arrays[Mesh::ARRAY_TANGENT] = tangents;
}

bool PlantGenerator::_has_normal_map(const Ref<Material> &p_material) {
	const Ref<ShaderMaterial> m = p_material;
	return m.is_valid() && Ref<Texture2D>(m->get_shader_parameter("normal_tex")).is_valid();
}

// Transmittance over reflectance of a fresh leaf (PROSPECT, see _bake_leaf_texture()), linear.
static const Color LEAF_BACKLIGHT = Color(0.55f, 0.85f, 0.35f);

Ref<ShaderMaterial> PlantGenerator::_textured_material(const TextureSet &p_set, float p_roughness) const {
	Ref<ShaderMaterial> m;
	m.instantiate();
	m->set_shader(_plant_shader());
	m->set_shader_parameter("textured", true);
	m->set_shader_parameter("albedo_tex", p_set.albedo);
	m->set_shader_parameter("normal_tex", p_set.normal);
	m->set_shader_parameter("backlight_tex", p_set.backlight);
	m->set_shader_parameter("roughness", p_roughness);
	return m;
}

// The light a plant's surface lets through (linear): what the path tracer's shadow rays take for each leaf they meet
// (rendering/pathtracing/thin_shadow_light_by_material), without running the shader. The fragment()'s ALBEDO times
// BACKLIGHT for living tissue, for the yellowed (vertex alpha 0.65, where most passes) and for the dead (0); the ray mixes them by
// the hit triangle's alpha and multiplies the living one by its colour, which tells leaf from petal from stalk where they
// share a surface. The plant's own tone has mean 1.
void PlantGenerator::_set_thin_light(const Ref<ShaderMaterial> &p_material, const Color &p_albedo, const Color &p_backlight) {
	const Variant dead_param = p_material->get_shader_parameter("dead_color");
	const Color dead_color = (dead_param.get_type() == Variant::COLOR ? Color(dead_param) : Color(0.36f, 0.24f, 0.11f)).srgb_to_linear();
	const float luma = 0.2126f * p_albedo.r + 0.7152f * p_albedo.g + 0.0722f * p_albedo.b;
	const Color yellow = Color(0.30f, 0.20f, 0.025f) * CLAMP(luma * 8.0f, 0.6f, 1.4f);
	const Color brown = dead_color * CLAMP(luma * 6.0f, 0.55f, 1.5f);
	constexpr float WORN = 0.35f; // 1 - RT_THIN_LIGHT_WORN_ALPHA (raytracing_entry_material_inc.glsl).
	const Color yellowed = p_albedo.lerp(yellow.lerp(brown, Math::smoothstep(0.35f, 0.85f, WORN)), Math::smoothstep(0.0f, 0.5f, WORN));
	Vector3 living, worn, dead;
	for (int k = 0; k < 3; k++) {
		living[k] = p_albedo[k] * p_backlight[k];
		worn[k] = yellowed[k] * p_backlight[k] * (1.0f - 0.7f * WORN);
		dead[k] = brown[k] * p_backlight[k] * 0.3f;
	}
	p_material->set_shader_parameter("rt_thin_caster_light", Vector4(living.x, living.y, living.z, 1.0f));
	p_material->set_shader_parameter("rt_thin_caster_light_worn", worn);
	p_material->set_shader_parameter("rt_thin_caster_light_dead", dead);
}

Ref<ShaderMaterial> PlantGenerator::_silk_material() const {
	Ref<ShaderMaterial> m;
	m.instantiate();
	m->set_shader(_plant_shader(true));
	m->set_shader_parameter("roughness", 0.12f);
	if (preset == PRESET_ORB_WEB) {
		m->set_shader_parameter("silk_orb", Vector4(silk_orb[0], silk_orb[1], silk_orb[2], silk_orb[3]));
	}
	if (season.has("dew")) {
		m->set_shader_parameter("silk_dew", float(season["dew"]));
	}
	return m;
}

bool PlantGenerator::is_plant_mesh(const Ref<Mesh> &p_mesh) {
	if (p_mesh.is_null() || p_mesh->get_surface_count() == 0) {
		return false;
	}
	const Ref<ShaderMaterial> m = p_mesh->surface_get_material(0);
	if (m.is_null() || m->get_shader().is_null()) {
		return false;
	}
	return m->get_shader() == shaders[0] || m->get_shader() == shaders[PARTS_SHADER_KEY];
}

Ref<ShaderMaterial> PlantGenerator::_material(const Color &p_color, float p_roughness, bool p_backlight) const {
	Ref<ShaderMaterial> m;
	m.instantiate();
	m->set_shader(_plant_shader());
	m->set_shader_parameter("base_color", p_color);
	m->set_shader_parameter("roughness", p_roughness);
	// Thin leaves and petals pass light through (the engine's back lighting, raster and traced).
	// Transmittance over reflectance of a fresh leaf (PROSPECT, see _bake_leaf_texture()); the uniform is sRGB.
	m->set_shader_parameter("backlight_color", p_backlight ? LEAF_BACKLIGHT.linear_to_srgb() : Color(0, 0, 0));
	return m;
}

void PlantGenerator::apply_preset_colors() {
	stem_color = Color(0.2f, 0.36f, 0.1f);
	leaf_color = Color(0.12f, 0.3f, 0.07f);
	switch (preset) {
		case PRESET_DANDELION:
			petal_color = Color(1.0f, 0.75f, 0.03f);
			centre_color = Color(0.9f, 0.9f, 0.86f); // The clock's pappus (the flower is all florets).
			break;
		case PRESET_PLANTAIN:
			leaf_color = Color(0.13f, 0.27f, 0.07f);
			petal_color = Color(0.9f, 0.88f, 0.75f);
			centre_color = Color(0.22f, 0.16f, 0.08f);
			break;
		case PRESET_CLOVER:
			leaf_color = Color(0.1f, 0.27f, 0.07f);
			petal_color = Color(0.95f, 0.9f, 0.88f);
			centre_color = Color(0.9f, 0.9f, 0.85f);
			break;
		case PRESET_FERN:
			leaf_color = Color(0.14f, 0.32f, 0.06f);
			stem_color = Color(0.25f, 0.3f, 0.1f);
			break;
		case PRESET_SEDGE:
			leaf_color = Color(0.2f, 0.3f, 0.1f);
			centre_color = Color(0.3f, 0.22f, 0.1f);
			break;
		case PRESET_NODDING_SEDGE:
			leaf_color = Color(0.19f, 0.3f, 0.11f);
			stem_color = Color(0.24f, 0.3f, 0.13f);
			centre_color = Color(0.3f, 0.28f, 0.14f); // Fruiting spikes, green-brown.
			break;
		case PRESET_DAISY:
			petal_color = Color(0.95f, 0.95f, 0.92f);
			centre_color = Color(1.0f, 0.75f, 0.05f);
			break;
		case PRESET_BUTTERCUP:
			petal_color = Color(1.0f, 0.82f, 0.02f);
			centre_color = Color(0.7f, 0.75f, 0.1f);
			break;
		case PRESET_NETTLE:
			leaf_color = Color(0.09f, 0.22f, 0.05f);
			stem_color = Color(0.16f, 0.26f, 0.08f);
			centre_color = Color(0.32f, 0.38f, 0.16f); // Flower strings.
			break;
		case PRESET_THISTLE:
			leaf_color = Color(0.13f, 0.25f, 0.09f);
			stem_color = Color(0.2f, 0.3f, 0.12f);
			petal_color = Color(0.55f, 0.12f, 0.45f);
			centre_color = Color(0.86f, 0.84f, 0.8f); // Thistledown.
			break;
		case PRESET_YARROW:
			leaf_color = Color(0.13f, 0.27f, 0.08f);
			stem_color = Color(0.25f, 0.33f, 0.14f);
			petal_color = Color(0.92f, 0.9f, 0.84f);
			break;
		case PRESET_DOCK:
			leaf_color = Color(0.12f, 0.26f, 0.06f);
			centre_color = Color(0.36f, 0.16f, 0.08f); // Ripening stem and branches.
			petal_color = Color(0.45f, 0.2f, 0.08f); // Winged seeds.
			break;
		case PRESET_GRAZED_LAWN:
			leaf_color = Color(0.12f, 0.27f, 0.08f); // Fresh regrowth after each bite: a bright, even green.
			stem_color = Color(0.25f, 0.3f, 0.12f);
			petal_color = Color(0.1f, 0.25f, 0.07f); // White clover leaflets.
			break;
		case PRESET_COCKSFOOT:
			leaf_color = Color(0.14f, 0.27f, 0.12f); // Bluish green.
			stem_color = Color(0.3f, 0.36f, 0.16f);
			petal_color = Color(0.36f, 0.38f, 0.2f);
			break;
		case PRESET_FALSE_OAT_GRASS:
			leaf_color = Color(0.17f, 0.3f, 0.1f); // Mid green, broad and flat.
			stem_color = Color(0.32f, 0.38f, 0.18f);
			petal_color = Color(0.5f, 0.56f, 0.36f); // Shining green spikelets, purple-flushed.
			break;
		case PRESET_MEADOW_FOXTAIL:
			leaf_color = Color(0.15f, 0.29f, 0.09f);
			stem_color = Color(0.3f, 0.37f, 0.17f);
			petal_color = Color(0.5f, 0.55f, 0.46f); // Soft grey-green, silky with the awns.
			break;
		case PRESET_TUFTED_HAIR_GRASS:
			leaf_color = Color(0.12f, 0.22f, 0.08f); // Dark, rough, ridged.
			stem_color = Color(0.4f, 0.4f, 0.26f);
			petal_color = Color(0.56f, 0.5f, 0.56f); // Silvery purple.
			break;
		case PRESET_OX_EYE_DAISY:
			leaf_color = Color(0.12f, 0.26f, 0.08f); // Dark, shining.
			stem_color = Color(0.22f, 0.32f, 0.12f);
			petal_color = Color(0.93f, 0.93f, 0.88f); // White rays.
			centre_color = Color(0.9f, 0.68f, 0.08f); // Golden disc.
			break;
		case PRESET_MEADOW_CRANESBILL:
			leaf_color = Color(0.14f, 0.28f, 0.09f);
			stem_color = Color(0.3f, 0.34f, 0.14f);
			petal_color = Color(0.5f, 0.42f, 0.82f); // Violet-blue.
			centre_color = Color(0.55f, 0.5f, 0.6f);
			break;
		case PRESET_RED_CAMPION:
			leaf_color = Color(0.15f, 0.27f, 0.1f); // Soft, hairy.
			stem_color = Color(0.32f, 0.26f, 0.16f); // Reddish.
			petal_color = Color(0.86f, 0.3f, 0.55f); // Rose-pink.
			centre_color = Color(0.5f, 0.3f, 0.25f); // The reddish-brown, hairy calyx.
			break;
		case PRESET_YORKSHIRE_FOG:
			leaf_color = Color(0.2f, 0.29f, 0.17f); // Soft, downy grey-green.
			stem_color = Color(0.36f, 0.38f, 0.24f);
			petal_color = Color(0.66f, 0.56f, 0.58f); // Pale spikelets; each tinted purple to red in flower.
			break;
		case PRESET_TIMOTHY:
			leaf_color = Color(0.15f, 0.3f, 0.08f);
			stem_color = Color(0.3f, 0.37f, 0.15f);
			centre_color = Color(0.38f, 0.42f, 0.25f);
			break;
		case PRESET_DRY_GRASS:
			leaf_color = Color(0.5f, 0.44f, 0.27f);
			break;
		case PRESET_FLOOD_WRACK:
			leaf_color = Color(0.46f, 0.42f, 0.32f); // Straw under a film of silt.
			stem_color = Color(0.4f, 0.36f, 0.28f); // Reed pieces and twigs, grey-brown.
			petal_color = Color(0.3f, 0.23f, 0.15f); // Fallen leaves, silted brown.
			centre_color = Color(0.34f, 0.3f, 0.23f); // The matted fines and silt under it.
			break;
		case PRESET_HAY_BALE:
			leaf_color = Color(0.74f, 0.66f, 0.42f); // Cured hay, green-gold to straw.
			centre_color = Color(0.68f, 0.6f, 0.38f); // The wound layers (an olive body read as a mossy stone: PC pair 23 Nov).
			stem_color = Color(0.72f, 0.64f, 0.46f); // Sisal twine.
			break;
		case PRESET_BANK_ROOTS:
			stem_color = Color(0.56f, 0.47f, 0.35f); // Fine roots, pale fawn, dusted with the bank's soil.
			leaf_color = stem_color;
			centre_color = Color(0.25f, 0.19f, 0.13f);
			break;
		case PRESET_BANK_ROOTS_WOODY:
			stem_color = Color(0.36f, 0.29f, 0.22f); // Root bark, grey-brown, paler where washed.
			leaf_color = Color(0.5f, 0.42f, 0.31f);
			centre_color = Color(0.25f, 0.19f, 0.13f);
			break;
		case PRESET_TURF_LIP:
			leaf_color = Color(0.3f, 0.42f, 0.16f); // The sward's blades, hanging over the edge.
			stem_color = Color(0.5f, 0.42f, 0.32f); // Roots trailing from the sod, pale brown.
			centre_color = Color(0.22f, 0.16f, 0.11f); // The sod's cut face and underside: dark topsoil bound by roots.
			break;
		case PRESET_LEAF_LITTER:
			leaf_color = Color(0.33f, 0.22f, 0.11f);
			stem_color = Color(0.22f, 0.16f, 0.1f);
			break;
		case PRESET_COW_PAT:
			centre_color = Color(0.75f, 0.66f, 0.48f); // The dry crust; fresh olive-brown dung and the crust's age are vertex colours under it.
			leaf_color = Color(0.13f, 0.27f, 0.07f); // Grass coming through an old pat.
			stem_color = Color(0.3f, 0.28f, 0.18f);
			break;
		case PRESET_HORSE_DUNG:
			centre_color = Color(0.25f, 0.22f, 0.1f); // Olive-khaki balls of coarse fibre.
			leaf_color = Color(0.13f, 0.27f, 0.07f);
			stem_color = Color(0.45f, 0.4f, 0.25f); // Undigested straw in it.
			break;
		case PRESET_DEER_PELLETS:
			centre_color = Color(0.06f, 0.045f, 0.03f); // Near black, brown as they dry.
			leaf_color = Color(0.13f, 0.27f, 0.07f);
			stem_color = Color(0.3f, 0.28f, 0.18f);
			break;
		case PRESET_DUNG_ROUGH:
			leaf_color = Color(0.09f, 0.23f, 0.05f); // Rank and dark: the dung's nitrogen (MacDiarmid and Watkin 1972).
			stem_color = Color(0.28f, 0.33f, 0.14f);
			centre_color = Color(0.42f, 0.4f, 0.24f); // Flowering spikelets, straw-green.
			break;
		case PRESET_LEAF_BANK:
			leaf_color = Color(0.33f, 0.22f, 0.11f); // As the litter's, so the stand's leaf colours tint alike.
			stem_color = Color(0.22f, 0.16f, 0.1f);
			centre_color = Color(0.2f, 0.13f, 0.07f); // Matted, half-rotted leaves under the loose ones, darker and damp.
			break;
		case PRESET_MOSS:
			leaf_color = Color(0.17f, 0.3f, 0.05f);
			centre_color = Color(0.12f, 0.21f, 0.045f); // The packed shoots below the tips.
			break;
		case PRESET_PINCUSHION_MOSS:
			// Leucobryum glaucum: pale glaucous grey-green (the leaves' empty hyaline cells), near white when dry.
			leaf_color = Color(0.36f, 0.45f, 0.3f);
			centre_color = Color(0.3f, 0.38f, 0.25f);
			break;
		case PRESET_GROUND_IVY:
			leaf_color = Color(0.1f, 0.25f, 0.06f); // Dark, often purple-flushed in shade and cold.
			stem_color = Color(0.3f, 0.2f, 0.18f); // Square runners, purplish.
			petal_color = Color(0.42f, 0.32f, 0.68f); // Blue-violet lipped flowers.
			centre_color = Color(0.85f, 0.75f, 0.85f);
			break;
		case PRESET_BILBERRY:
			leaf_color = Color(0.17f, 0.36f, 0.08f);
			stem_color = Color(0.2f, 0.4f, 0.12f); // Green, angled stems.
			petal_color = Color(0.08f, 0.1f, 0.22f); // Berries.
			break;
		case PRESET_BRACKEN:
			leaf_color = Color(0.2f, 0.36f, 0.07f);
			stem_color = Color(0.32f, 0.3f, 0.12f);
			break;
		case PRESET_BRAMBLE:
			leaf_color = Color(0.09f, 0.22f, 0.05f); // Dark, glossy above.
			stem_color = Color(0.3f, 0.12f, 0.1f); // Red-purple canes.
			petal_color = Color(0.06f, 0.03f, 0.05f); // Ripe berries.
			break;
		case PRESET_JUTE_RASPBERRY:
		case PRESET_RASPBERRY:
			leaf_color = Color(0.17f, 0.31f, 0.08f); // Matt, paler than bramble; the downy underside whitish.
			stem_color = Color(0.36f, 0.32f, 0.22f); // First-year canes glaucous green-brown, bristly.
			petal_color = Color(0.62f, 0.06f, 0.08f); // Ripe red fruit.
			break;
		case PRESET_FOXGLOVE:
			leaf_color = Color(0.16f, 0.3f, 0.1f);
			stem_color = Color(0.2f, 0.3f, 0.12f);
			petal_color = Color(0.55f, 0.16f, 0.42f);
			break;
		case PRESET_MUGWORT:
			leaf_color = Color(0.17f, 0.27f, 0.12f); // Dark green above; the white-felted undersides read grey-green.
			stem_color = Color(0.32f, 0.22f, 0.16f); // Purplish brown.
			petal_color = Color(0.5f, 0.45f, 0.3f);
			break;
		case PRESET_LOOSESTRIFE:
			leaf_color = Color(0.2f, 0.34f, 0.12f);
			stem_color = Color(0.3f, 0.3f, 0.15f);
			petal_color = Color(0.85f, 0.7f, 0.12f); // Yellow corolla.
			centre_color = Color(0.8f, 0.6f, 0.1f);
			break;
		case PRESET_CINQUEFOIL:
			leaf_color = Color(0.17f, 0.32f, 0.1f);
			stem_color = Color(0.3f, 0.25f, 0.15f);
			petal_color = Color(0.9f, 0.82f, 0.35f); // Pale yellow.
			break;
		case PRESET_PASPALUM:
			leaf_color = Color(0.2f, 0.32f, 0.12f);
			stem_color = Color(0.3f, 0.34f, 0.16f);
			petal_color = Color(0.3f, 0.3f, 0.2f);
			centre_color = Color(0.32f, 0.34f, 0.2f); // Green-grey spikelets along the racemes.
			break;
		case PRESET_YELLOW_SORREL:
			leaf_color = Color(0.22f, 0.36f, 0.12f);
			stem_color = Color(0.35f, 0.25f, 0.15f);
			petal_color = Color(0.95f, 0.8f, 0.1f); // Bright yellow.
			break;
		case PRESET_GOLDENROD:
			leaf_color = Color(0.17f, 0.3f, 0.1f);
			stem_color = Color(0.3f, 0.28f, 0.15f);
			petal_color = Color(0.92f, 0.75f, 0.12f); // Yellow rays.
			break;
		case PRESET_BUSH_CLOVER:
			leaf_color = Color(0.2f, 0.32f, 0.12f);
			stem_color = Color(0.32f, 0.26f, 0.16f);
			petal_color = Color(0.9f, 0.88f, 0.75f); // Yellowish white.
			break;
		case PRESET_HORSETAIL:
			leaf_color = Color(0.2f, 0.33f, 0.1f);
			stem_color = Color(0.2f, 0.33f, 0.1f); // Green, photosynthetic stems and branches.
			petal_color = Color(0.3f, 0.3f, 0.2f);
			break;
		case PRESET_SILVER_GRASS:
			leaf_color = Color(0.2f, 0.3f, 0.12f); // Mid green, the white midrib in the texture's vein.
			stem_color = Color(0.3f, 0.34f, 0.16f);
			petal_color = Color(0.55f, 0.45f, 0.42f);
			break;
		case PRESET_REED:
			leaf_color = Color(0.2f, 0.32f, 0.14f); // Grey-green.
			stem_color = Color(0.3f, 0.36f, 0.16f);
			petal_color = Color(0.3f, 0.2f, 0.2f); // Purplish-brown plume.
			break;
		case PRESET_CATTAIL:
			leaf_color = Color(0.2f, 0.34f, 0.12f);
			stem_color = Color(0.24f, 0.34f, 0.14f);
			centre_color = Color(0.36f, 0.21f, 0.1f); // The brown cigar.
			petal_color = Color(0.55f, 0.48f, 0.25f); // The spent male spike.
			break;
		case PRESET_RUSH:
			stem_color = Color(0.18f, 0.36f, 0.09f); // Glossy green stems.
			leaf_color = Color(0.18f, 0.36f, 0.09f);
			petal_color = Color(0.45f, 0.36f, 0.18f); // Pale brown flowers.
			break;
		case PRESET_WATER_LILY:
			leaf_color = Color(0.1f, 0.24f, 0.07f);
			petal_color = Color(0.92f, 0.92f, 0.88f);
			centre_color = Color(0.95f, 0.75f, 0.1f);
			break;
		case PRESET_NEEDLE_LITTER:
			leaf_color = Color(0.27f, 0.15f, 0.07f); // Dead needles: red-brown, a shade over the mat they lie on (forest_litter()).
			centre_color = Color(0.3f, 0.19f, 0.09f);
			petal_color = Color(0.36f, 0.23f, 0.12f); // Cones.
			stem_color = Color(0.3f, 0.24f, 0.17f);
			break;
		case PRESET_TWIGS:
			stem_color = Color(0.33f, 0.28f, 0.22f); // Weathered grey-brown bark.
			break;
		case PRESET_WOOD_SORREL:
			leaf_color = Color(0.2f, 0.42f, 0.1f); // Bright, thin, shade leaves.
			stem_color = Color(0.4f, 0.22f, 0.15f);
			petal_color = Color(0.95f, 0.92f, 0.95f);
			break;
		case PRESET_SEEDLING:
			leaf_color = Color(0.2f, 0.38f, 0.1f);
			stem_color = Color(0.32f, 0.25f, 0.18f);
			break;
		case PRESET_FEATHER_MOSS:
			leaf_color = Color(0.32f, 0.4f, 0.1f); // Yellow-green.
			centre_color = Color(0.3f, 0.38f, 0.1f);
			break;
		case PRESET_WOODRUFF:
			leaf_color = Color(0.13f, 0.33f, 0.07f);
			stem_color = Color(0.2f, 0.34f, 0.1f);
			petal_color = Color(0.95f, 0.95f, 0.92f);
			break;
		case PRESET_BLUEBELL:
			leaf_color = Color(0.1f, 0.26f, 0.08f); // Dark glossy green.
			stem_color = Color(0.16f, 0.26f, 0.14f);
			petal_color = Color(0.25f, 0.2f, 0.62f); // Violet-blue.
			centre_color = Color(0.85f, 0.82f, 0.62f); // Cream anthers.
			break;
		case PRESET_BAMBOO:
			leaf_color = Color(0.14f, 0.3f, 0.07f); // Mid green, a little glossy.
			stem_color = Color(0.53f, 0.56f, 0.46f); // Powdery grey-green culms; plant_bamboo.cpp tints by age.
			break;
		case PRESET_WILD_GARLIC:
			leaf_color = Color(0.16f, 0.38f, 0.08f); // Bright fresh green.
			stem_color = Color(0.3f, 0.42f, 0.2f);
			petal_color = Color(0.96f, 0.96f, 0.93f);
			centre_color = Color(0.82f, 0.86f, 0.6f);
			break;
		case PRESET_WOOD_ANEMONE:
			leaf_color = Color(0.13f, 0.3f, 0.07f);
			stem_color = Color(0.32f, 0.2f, 0.16f); // Reddish stems.
			petal_color = Color(0.95f, 0.93f, 0.93f);
			centre_color = Color(0.85f, 0.7f, 0.15f);
			break;
		case PRESET_IVY:
			leaf_color = Color(0.05f, 0.15f, 0.04f); // Dark, glossy.
			stem_color = Color(0.22f, 0.2f, 0.12f);
			break;
		case PRESET_VIOLET:
			leaf_color = Color(0.1f, 0.27f, 0.06f);
			stem_color = Color(0.2f, 0.3f, 0.1f);
			petal_color = Color(0.36f, 0.27f, 0.62f); // Blue-violet.
			centre_color = Color(0.9f, 0.85f, 0.75f);
			break;
		case PRESET_HERB_ROBERT:
			leaf_color = Color(0.16f, 0.3f, 0.07f);
			stem_color = Color(0.45f, 0.12f, 0.1f); // Red stems.
			petal_color = Color(0.85f, 0.38f, 0.6f); // Pink.
			centre_color = Color(0.9f, 0.6f, 0.7f);
			break;
		case PRESET_KNAPWEED:
			leaf_color = Color(0.13f, 0.25f, 0.08f); // Dull, rough.
			stem_color = Color(0.22f, 0.3f, 0.12f);
			petal_color = Color(0.5f, 0.15f, 0.42f); // Red-purple florets.
			centre_color = Color(0.16f, 0.11f, 0.07f); // The dark bract knob.
			break;
		case PRESET_SCABIOUS:
			leaf_color = Color(0.16f, 0.28f, 0.1f); // Greyish with hairs.
			stem_color = Color(0.26f, 0.32f, 0.15f);
			petal_color = Color(0.55f, 0.48f, 0.78f); // Lilac.
			centre_color = Color(0.4f, 0.38f, 0.26f); // The bristly fruiting head.
			break;
		case PRESET_WILD_CARROT:
			leaf_color = Color(0.14f, 0.28f, 0.08f);
			stem_color = Color(0.26f, 0.34f, 0.14f);
			petal_color = Color(0.93f, 0.93f, 0.88f);
			centre_color = Color(0.25f, 0.06f, 0.15f); // The dark central floret.
			break;
		case PRESET_SORREL:
			leaf_color = Color(0.13f, 0.28f, 0.07f);
			stem_color = Color(0.32f, 0.24f, 0.12f); // Reddening stems.
			petal_color = Color(0.62f, 0.16f, 0.09f); // Red flowers.
			centre_color = Color(0.4f, 0.14f, 0.08f); // The panicle's red branches.
			break;
		case PRESET_BELL_HEATHER:
			leaf_color = Color(0.1f, 0.19f, 0.06f); // Dark, glossy.
			stem_color = Color(0.27f, 0.17f, 0.11f);
			petal_color = Color(0.55f, 0.08f, 0.32f); // Crimson-purple.
			break;
		case PRESET_CROSS_LEAVED_HEATH:
			leaf_color = Color(0.34f, 0.42f, 0.3f); // Grey-green, downy.
			stem_color = Color(0.3f, 0.22f, 0.15f);
			petal_color = Color(0.86f, 0.58f, 0.64f); // Pale rose.
			break;
		case PRESET_CROWBERRY:
			leaf_color = Color(0.09f, 0.2f, 0.05f); // Glossy dark green.
			stem_color = Color(0.3f, 0.16f, 0.1f); // Red-brown.
			centre_color = Color(0.03f, 0.03f, 0.04f); // Black berries.
			break;
		case PRESET_ROSEMARY:
			leaf_color = Color(0.13f, 0.2f, 0.1f); // Dark, leathery.
			stem_color = Color(0.32f, 0.26f, 0.2f); // Grey-brown flaking bark.
			petal_color = Color(0.62f, 0.68f, 0.86f); // Pale blue.
			centre_color = Color(0.2f, 0.24f, 0.16f); // The green-purple calyx.
			break;
		case PRESET_FRENCH_LAVENDER:
			leaf_color = Color(0.38f, 0.43f, 0.34f); // Grey-felted.
			stem_color = Color(0.33f, 0.3f, 0.24f);
			petal_color = Color(0.48f, 0.22f, 0.52f); // The purple bracts.
			centre_color = Color(0.16f, 0.07f, 0.2f); // The dark purple spike.
			break;
		case PRESET_THYME:
			leaf_color = Color(0.3f, 0.36f, 0.26f); // Grey-green.
			stem_color = Color(0.3f, 0.2f, 0.15f); // Wiry, red-brown.
			petal_color = Color(0.8f, 0.62f, 0.78f); // Pale pink-mauve.
			centre_color = Color(0.46f, 0.32f, 0.38f); // The purplish, hairy calyces.
			break;
		case PRESET_SAGE_ROCKROSE:
			leaf_color = Color(0.25f, 0.3f, 0.18f); // Grey-green, rough.
			stem_color = Color(0.32f, 0.24f, 0.17f);
			petal_color = Color(0.93f, 0.92f, 0.88f); // White.
			centre_color = Color(0.85f, 0.65f, 0.08f); // The yellow stamens.
			break;
		case PRESET_HEATHER:
			leaf_color = Color(0.13f, 0.22f, 0.07f); // Dark, dull green.
			stem_color = Color(0.25f, 0.18f, 0.12f);
			petal_color = Color(0.55f, 0.3f, 0.5f); // Pink-mauve.
			break;
		// Mushrooms: petal the cap, centre the gills (or pores), ring and warts, stem the stalk.
		case PRESET_FLY_AGARIC:
			petal_color = Color(0.78f, 0.1f, 0.04f);
			centre_color = Color(0.93f, 0.92f, 0.86f);
			stem_color = Color(0.92f, 0.9f, 0.84f);
			break;
		case PRESET_CEP:
			petal_color = Color(0.42f, 0.26f, 0.13f);
			centre_color = Color(0.82f, 0.8f, 0.55f); // Tubes: white, then olive-yellow.
			stem_color = Color(0.8f, 0.74f, 0.6f);
			break;
		case PRESET_CHANTERELLE:
			petal_color = Color(0.95f, 0.65f, 0.12f);
			centre_color = Color(0.95f, 0.68f, 0.18f);
			stem_color = Color(0.93f, 0.66f, 0.2f);
			break;
		case PRESET_BRITTLEGILL:
			petal_color = Color(0.75f, 0.08f, 0.1f);
			centre_color = Color(0.94f, 0.93f, 0.88f);
			stem_color = Color(0.93f, 0.92f, 0.88f);
			break;
		case PRESET_SHEET_WEB:
		case PRESET_ORB_WEB:
			stem_color = Color(0.62f, 0.55f, 0.42f); // The orb's dry stems, bleached straw.
			centre_color = Color(0.85f, 0.86f, 0.88f); // The silk's beads (the silk shader's own colour).
			break;
		case PRESET_FAIRY_RING_MUSHROOM:
			petal_color = Color(0.7f, 0.55f, 0.38f); // Buff to tan, drying paler (hygrophanous).
			centre_color = Color(0.9f, 0.84f, 0.7f); // Distant, cream gills.
			stem_color = Color(0.82f, 0.74f, 0.6f);
			break;
		case PRESET_CLOUDED_AGARIC:
			petal_color = Color(0.5f, 0.48f, 0.44f);
			centre_color = Color(0.88f, 0.84f, 0.7f);
			stem_color = Color(0.78f, 0.75f, 0.68f);
			break;
		case PRESET_HONEY_FUNGUS:
			// Tawny honey caps; whitish gills going cream; stalks pale yellow under the ring,
			// the foot darkened in _mushroom_form().
			petal_color = Color(0.62f, 0.47f, 0.24f); // Honey to tawny, less orange than a chanterelle.
			centre_color = Color(0.9f, 0.84f, 0.68f);
			stem_color = Color(0.8f, 0.66f, 0.4f);
			break;
		case PRESET_PARSLEY_FERN:
			leaf_color = Color(0.19f, 0.4f, 0.08f); // Bright, fresh green against grey stone.
			stem_color = Color(0.3f, 0.38f, 0.14f);
			break;
		case PRESET_SPLEENWORT:
			leaf_color = Color(0.08f, 0.22f, 0.05f); // Dark, evergreen.
			stem_color = Color(0.09f, 0.05f, 0.035f); // The shiny black-brown rachis.
			break;
		case PRESET_STONECROP:
			leaf_color = Color(0.28f, 0.44f, 0.1f);
			stem_color = Color(0.3f, 0.45f, 0.11f); // The fat, yellow-green leaves (on the stem surface).
			petal_color = Color(0.95f, 0.78f, 0.06f);
			centre_color = Color(0.88f, 0.7f, 0.1f);
			break;
		case PRESET_SAXIFRAGE:
			leaf_color = Color(0.14f, 0.32f, 0.07f);
			stem_color = Color(0.22f, 0.3f, 0.12f);
			petal_color = Color(0.95f, 0.95f, 0.92f);
			centre_color = Color(0.85f, 0.8f, 0.4f);
			break;
		case PRESET_THRIFT:
			leaf_color = Color(0.15f, 0.3f, 0.13f); // Bluish, grass-like.
			stem_color = Color(0.26f, 0.33f, 0.16f);
			petal_color = Color(0.86f, 0.46f, 0.64f); // Pink.
			centre_color = Color(0.62f, 0.48f, 0.34f); // The papery bracts under the head.
			break;
		case PRESET_MARSH_MARIGOLD:
			leaf_color = Color(0.07f, 0.22f, 0.05f); // Dark and glossy.
			stem_color = Color(0.2f, 0.3f, 0.1f);
			petal_color = Color(0.98f, 0.74f, 0.02f);
			centre_color = Color(0.95f, 0.68f, 0.06f);
			break;
		case PRESET_MEADOWSWEET:
			leaf_color = Color(0.1f, 0.25f, 0.06f);
			stem_color = Color(0.33f, 0.17f, 0.1f); // Reddish.
			petal_color = Color(0.93f, 0.9f, 0.76f); // Cream.
			centre_color = Color(0.85f, 0.8f, 0.55f);
			break;
		case PRESET_BUTTERBUR:
			leaf_color = Color(0.13f, 0.3f, 0.08f);
			stem_color = Color(0.32f, 0.3f, 0.17f); // Grooved stalks, flushed red at the foot.
			petal_color = Color(0.74f, 0.52f, 0.6f); // Lilac-pink heads.
			centre_color = Color(0.6f, 0.45f, 0.5f);
			break;
		case PRESET_RIVER_MOSS:
			leaf_color = Color(0.09f, 0.24f, 0.06f); // Dark green, blackish when old.
			stem_color = Color(0.1f, 0.14f, 0.05f);
			break;
		case PRESET_SPHAGNUM:
			// Ochre-green, as S. papillosum; make_bog() sets the red and green kinds.
			leaf_color = Color(0.42f, 0.36f, 0.12f);
			centre_color = Color(0.3f, 0.26f, 0.09f);
			break;
		case PRESET_COTTONGRASS:
			leaf_color = Color(0.16f, 0.28f, 0.08f);
			stem_color = Color(0.22f, 0.3f, 0.1f);
			petal_color = Color(0.95f, 0.94f, 0.9f); // The cotton.
			centre_color = Color(0.2f, 0.16f, 0.1f); // The dark spikelet the cotton comes from.
			break;
		case PRESET_BOG_ASPHODEL:
			leaf_color = Color(0.2f, 0.32f, 0.1f);
			stem_color = Color(0.4f, 0.3f, 0.1f);
			petal_color = Color(0.95f, 0.78f, 0.08f);
			centre_color = Color(0.9f, 0.4f, 0.05f); // Orange, woolly anthers; the capsules after.
			break;
		case PRESET_SUNDEW:
			leaf_color = Color(0.5f, 0.12f, 0.06f); // Red in the open, greener in shade.
			stem_color = Color(0.4f, 0.12f, 0.08f);
			petal_color = Color(0.55f, 0.08f, 0.06f); // The tentacles.
			centre_color = Color(0.85f, 0.82f, 0.78f); // The dew drops.
			break;
		case PRESET_ESPARTO:
			leaf_color = Color(0.34f, 0.38f, 0.26f); // Grey-green rolled leaves, dull with wax.
			stem_color = Color(0.58f, 0.52f, 0.38f);
			petal_color = Color(0.62f, 0.58f, 0.44f); // The spikelets, pale straw.
			centre_color = Color(0.8f, 0.76f, 0.64f); // Plumed awns.
			break;
		case PRESET_THATCHING_GRASS:
			leaf_color = Color(0.3f, 0.36f, 0.22f); // Grey-green; cures straw with a red cast.
			stem_color = Color(0.5f, 0.4f, 0.28f);
			petal_color = Color(0.78f, 0.74f, 0.68f); // White-hairy spikelets.
			centre_color = Color(0.25f, 0.17f, 0.1f); // Dark brown bent awns.
			break;
		case PRESET_DRINN:
			leaf_color = Color(0.36f, 0.38f, 0.27f); // Grey-green and dusty; much of the tussock dead straw.
			stem_color = Color(0.55f, 0.5f, 0.36f);
			centre_color = Color(0.82f, 0.78f, 0.66f); // Silvery plumed awns.
			break;
		case PRESET_DESERT_ANNUALS:
			leaf_color = Color(0.2f, 0.34f, 0.1f); // Fresh after rain; the season dries them to straw.
			stem_color = Color(0.3f, 0.36f, 0.16f);
			centre_color = Color(0.6f, 0.55f, 0.4f);
			petal_color = Color(0.85f, 0.75f, 0.3f);
			break;
		case PRESET_FIREWEED:
			leaf_color = Color(0.11f, 0.25f, 0.07f); // Dark green above.
			stem_color = Color(0.4f, 0.15f, 0.11f); // Reddish.
			petal_color = Color(0.72f, 0.1f, 0.42f); // Magenta-pink.
			centre_color = Color(0.85f, 0.83f, 0.8f); // White style and seed fluff.
			break;
		case PRESET_REINDEER_LICHEN:
			leaf_color = Color(0.6f, 0.62f, 0.52f); // Ashy grey-green (C. rangiferina); C. stellaris is yellower.
			centre_color = Color(0.56f, 0.58f, 0.48f);
			stem_color = Color(0.62f, 0.63f, 0.54f);
			break;
		case PRESET_FIRE_MOSS:
			leaf_color = Color(0.25f, 0.33f, 0.08f); // Yellow-green shoots.
			centre_color = Color(0.17f, 0.24f, 0.05f);
			stem_color = Color(0.6f, 0.3f, 0.08f); // Orange setae.
			petal_color = Color(0.45f, 0.25f, 0.08f); // Ripe capsules, orange-brown (unripe ones tinted green).
			break;
		case PRESET_CHARRED_STEMS:
			stem_color = Color(0.035f, 0.031f, 0.028f); // Charcoal; the vertex tint weathers it silver-grey.
			centre_color = Color(0.55f, 0.54f, 0.52f); // Ash.
			leaf_color = Color(0.13f, 0.24f, 0.06f); // Resprouting heather shoots.
			break;
		case PRESET_ROOTED_SOD:
			centre_color = Color(0.085f, 0.064f, 0.045f); // Moist humus, as the terrain's turned soil (TerrainMaterial3D).
			stem_color = Color(0.62f, 0.55f, 0.42f); // Live roots, pale buff.
			leaf_color = Color(0.15f, 0.26f, 0.08f); // The torn turf's grass (the vertex tint dries it).
			break;
		case PRESET_ANTHILL:
			centre_color = Color(0.12f, 0.18f, 0.06f); // The turf, as the sward reads from a few metres once the LOD has dropped the blades (the crumbs' tint lifts it to pale loam).
			stem_color = Color(0.36f, 0.3f, 0.2f); // Dead fescue bases.
			leaf_color = Color(0.17f, 0.27f, 0.1f); // Sheep's fescue and thyme, greyer than the pasture round it.
			break;
		case PRESET_WOOD_ANT_NEST:
			centre_color = Color(0.25f, 0.155f, 0.08f); // Thatch under the loose needles: older needles, bud scales, resin.
			stem_color = Color(0.33f, 0.2f, 0.1f); // Fresh needles, rusty brown.
			leaf_color = Color(0.16f, 0.22f, 0.08f); // Moss on the old earth bank.
			break;
		case PRESET_MOLEHILL:
			centre_color = Color(0.2f, 0.14f, 0.09f); // Moist subsoil, crumbly and dark when fresh.
			stem_color = Color(0.36f, 0.3f, 0.2f);
			leaf_color = Color(0.15f, 0.27f, 0.08f); // Grass growing back over it.
			break;
		case PRESET_BURNT_TUSSOCK:
			stem_color = Color(0.04f, 0.035f, 0.03f); // Charred stubble and crown.
			centre_color = Color(0.5f, 0.49f, 0.47f); // Ash.
			leaf_color = Color(0.16f, 0.36f, 0.07f); // The bright green flush.
			break;
		case PRESET_SOIL_CRUST:
			// Cyanobacterial and lichen crust: dark brown-black (scytonemin), lichen specks grey, green and orange.
			leaf_color = Color(0.09f, 0.075f, 0.06f);
			centre_color = Color(0.5f, 0.47f, 0.4f); // The palest of its lichens; each fleck's tint darkens it.
			// The skin's rim: a little darker than the sand it binds; its vertex colours darken the middle to the
			// cyanobacteria's brown (light crust some 0.75 of it, mature dark crust 0.5), so its edge fades into the sand.
			// Same hue as the iron-oxide sand it binds (sRGB 0.72, 0.55, 0.36, the dune sand of the desert scenes): a greyer
			// rim (0.6, 0.48, 0.34) read as grey-brown blotches on the dunes (desert scene, 23 Nov).
			stem_color = Color(0.68f, 0.52f, 0.35f);
			break;
		case PRESET_MARRAM:
			leaf_color = Color(0.33f, 0.37f, 0.26f); // Grey-green, the rolled leaf's waxy outer side.
			stem_color = Color(0.4f, 0.42f, 0.28f);
			centre_color = Color(0.72f, 0.68f, 0.52f); // Pale straw panicles.
			break;
		case PRESET_LYME_GRASS:
			leaf_color = Color(0.42f, 0.54f, 0.58f); // Glaucous blue-grey.
			stem_color = Color(0.42f, 0.5f, 0.48f);
			centre_color = Color(0.5f, 0.56f, 0.5f);
			break;
		case PRESET_SEA_HOLLY:
			leaf_color = Color(0.42f, 0.53f, 0.55f); // Waxy glaucous blue-green.
			stem_color = Color(0.5f, 0.6f, 0.64f);
			centre_color = Color(0.42f, 0.52f, 0.78f); // Powder-blue heads.
			break;
		case PRESET_MOSS_CAMPION:
			leaf_color = Color(0.2f, 0.34f, 0.1f); // Bright, stiff green.
			stem_color = Color(0.36f, 0.3f, 0.2f); // The dead leaves packed inside.
			petal_color = Color(0.86f, 0.36f, 0.58f); // Pink.
			centre_color = Color(0.9f, 0.85f, 0.75f);
			break;
		case PRESET_PURPLE_SAXIFRAGE:
			leaf_color = Color(0.22f, 0.32f, 0.22f); // Blue-green, lime-pitted.
			stem_color = Color(0.3f, 0.3f, 0.2f);
			petal_color = Color(0.55f, 0.16f, 0.48f); // Purple.
			centre_color = Color(0.7f, 0.5f, 0.2f);
			break;
		case PRESET_MOUNTAIN_AVENS:
			leaf_color = Color(0.11f, 0.22f, 0.06f); // Dark glossy green.
			stem_color = Color(0.34f, 0.24f, 0.16f); // Woody.
			petal_color = Color(0.96f, 0.95f, 0.9f);
			centre_color = Color(0.92f, 0.75f, 0.12f); // Yellow stamens.
			break;
		case PRESET_ALPINE_SEDGE:
			leaf_color = Color(0.26f, 0.34f, 0.12f); // Olive green; the curled tips brown.
			stem_color = Color(0.4f, 0.36f, 0.2f);
			centre_color = Color(0.32f, 0.22f, 0.12f); // Brown spikes.
			break;
		case PRESET_CREEPING_WILLOW:
			leaf_color = Color(0.34f, 0.4f, 0.28f); // Grey-green, silvered by the silky hairs (drawn from photographs of dune slack plants).
			stem_color = Color(0.36f, 0.24f, 0.16f);
			centre_color = Color(0.78f, 0.7f, 0.36f); // Yellow male catkins, the female grey-green.
			break;
		case PRESET_DWARF_WILLOW:
			leaf_color = Color(0.17f, 0.36f, 0.08f); // Bright, glossy.
			stem_color = Color(0.38f, 0.24f, 0.14f);
			centre_color = Color(0.7f, 0.35f, 0.2f); // Red-tinged catkins.
			break;
		case PRESET_ALPINE_TOADFLAX:
			leaf_color = Color(0.3f, 0.42f, 0.4f); // Glaucous blue-grey.
			stem_color = Color(0.32f, 0.4f, 0.38f);
			petal_color = Color(0.4f, 0.24f, 0.62f); // Violet.
			centre_color = Color(0.95f, 0.55f, 0.08f); // The orange palate.
			break;
		case PRESET_GLASSWORT:
			leaf_color = Color(0.32f, 0.5f, 0.12f);
			stem_color = Color(0.34f, 0.52f, 0.12f); // Translucent fleshy yellow-green (reddens in autumn: make_saltmarsh).
			centre_color = Color(0.38f, 0.5f, 0.14f);
			break;
		case PRESET_CORD_GRASS:
			leaf_color = Color(0.3f, 0.38f, 0.24f); // Grey-green.
			stem_color = Color(0.38f, 0.42f, 0.26f);
			centre_color = Color(0.6f, 0.5f, 0.3f); // Yellow-brown spikes.
			break;
		case PRESET_SEA_PURSLANE:
			leaf_color = Color(0.46f, 0.52f, 0.44f); // Silvery mealy grey-green.
			stem_color = Color(0.4f, 0.32f, 0.24f);
			break;
		case PRESET_SEA_ASTER:
			leaf_color = Color(0.26f, 0.4f, 0.18f); // Fleshy, slightly glaucous.
			stem_color = Color(0.32f, 0.38f, 0.2f);
			petal_color = Color(0.72f, 0.64f, 0.86f); // Pale lilac rays.
			centre_color = Color(0.92f, 0.72f, 0.12f); // Yellow disc.
			break;
		case PRESET_SEA_LAVENDER:
			leaf_color = Color(0.2f, 0.32f, 0.12f); // Leathery dark green.
			stem_color = Color(0.36f, 0.4f, 0.24f);
			petal_color = Color(0.5f, 0.38f, 0.72f); // Lavender-purple.
			break;
		case PRESET_SEA_KALE:
			leaf_color = Color(0.36f, 0.48f, 0.5f); // Waxy glaucous blue-grey.
			stem_color = Color(0.4f, 0.5f, 0.48f);
			petal_color = Color(0.95f, 0.95f, 0.9f); // White.
			centre_color = Color(0.85f, 0.75f, 0.25f);
			break;
		case PRESET_SEA_CAMPION:
			leaf_color = Color(0.3f, 0.42f, 0.36f); // Glaucous.
			stem_color = Color(0.32f, 0.42f, 0.34f);
			petal_color = Color(0.96f, 0.95f, 0.93f); // White.
			centre_color = Color(0.7f, 0.55f, 0.58f); // The pink-veined bladder.
			break;
		case PRESET_HORNED_POPPY:
			leaf_color = Color(0.42f, 0.5f, 0.52f); // Grey-blue, rough-hairy.
			stem_color = Color(0.45f, 0.54f, 0.52f);
			petal_color = Color(0.98f, 0.82f, 0.08f); // Yellow.
			centre_color = Color(0.5f, 0.56f, 0.48f); // Glaucous pods.
			break;
		case PRESET_CORN_POPPY:
			leaf_color = Color(0.15f, 0.3f, 0.08f);
			stem_color = Color(0.22f, 0.34f, 0.12f);
			petal_color = Color(0.8f, 0.05f, 0.03f); // Scarlet.
			centre_color = Color(0.32f, 0.4f, 0.27f); // The glaucous capsule.
			break;
		case PRESET_CORNFLOWER:
			leaf_color = Color(0.24f, 0.33f, 0.19f); // Grey-green, cottony.
			stem_color = Color(0.3f, 0.38f, 0.23f);
			petal_color = Color(0.12f, 0.28f, 0.85f); // Cornflower blue.
			centre_color = Color(0.3f, 0.33f, 0.2f); // The bracts, fringed darker.
			break;
		case PRESET_MAYWEED:
			leaf_color = Color(0.13f, 0.3f, 0.08f);
			stem_color = Color(0.26f, 0.34f, 0.13f);
			petal_color = Color(0.96f, 0.96f, 0.93f); // White rays.
			centre_color = Color(0.9f, 0.7f, 0.08f); // The domed yellow disc.
			break;
		case PRESET_COW_PARSLEY:
			leaf_color = Color(0.12f, 0.3f, 0.07f); // Fresh, fern-like.
			stem_color = Color(0.27f, 0.36f, 0.14f); // Furrowed, sometimes purple-tinged.
			petal_color = Color(0.95f, 0.95f, 0.92f); // Lacy white.
			centre_color = Color(0.4f, 0.45f, 0.22f);
			break;
		case PRESET_LIVERWORT:
			leaf_color = Color(0.1f, 0.26f, 0.06f);
			stem_color = Color(0.08f, 0.2f, 0.05f);
			centre_color = Color(0.1f, 0.27f, 0.06f); // The thallus (on the centre surface).
			break;
		case PRESET_MAX:
			break;
	}
	emit_changed();
}

// Summer drought curing (docs/ideas/vegetation.md, "Drought curing"): as the soil dries below about
// 40% of capacity the open-ground grasses go summer-dormant and cure to straw, the shallow-rooted
// forbs wilt and brown, while deep-rooted forbs (taproots: dock, knapweed, carrot) keep green longest
// (Volaire and Norton 2006, Ann. Bot. 98, on summer dormancy; the degree of curing, Cheney and Sullivan,
// Grassfires, CSIRO 2008). The same soil-water ramp as the sward's (GrassField3D.season_greenness),
// so the clumps cure with the sward they stand in. Plants of wet ground (reed, rush, bog and marsh), woodland shade, salt marsh and
// dunes, and the evergreen dwarf shrubs keep their colour: their water is local or they hold their
// leaves through drought (the scrub's rock-rose only greys a little, its summer leaves smaller).
// The vertex alpha is the shader's dead tissue: straw at about 0.6, brown towards 1.
float PlantGenerator::get_drought_cure(Preset p_preset, const Dictionary &p_season) {
	if (!p_season.has("soil_moisture")) {
		return 0.0f;
	}
	float reach = 0.0f; // The dead share a fully cured plant reaches.
	switch (p_preset) {
		case PRESET_COCKSFOOT:
		case PRESET_TIMOTHY:
		case PRESET_GRAZED_LAWN:
		case PRESET_DUNG_ROUGH:
		case PRESET_YORKSHIRE_FOG:
		case PRESET_FALSE_OAT_GRASS:
		case PRESET_MEADOW_FOXTAIL:
		case PRESET_TUFTED_HAIR_GRASS:
		case PRESET_THATCHING_GRASS:
		case PRESET_DRY_GRASS:
			reach = 0.62f; // Grasses: straw.
			break;
		case PRESET_ESPARTO:
			reach = 0.4f; // Rolls its leaves and goes grey in the drought rather than curing through (an estimate).
			break;
		case PRESET_DANDELION:
		case PRESET_PLANTAIN:
		case PRESET_CLOVER:
		case PRESET_DAISY:
		case PRESET_BUTTERCUP:
		case PRESET_SORREL:
		case PRESET_SCABIOUS:
		case PRESET_CORN_POPPY:
		case PRESET_CORNFLOWER:
		case PRESET_MAYWEED:
		case PRESET_COW_PARSLEY:
		case PRESET_FOXGLOVE:
		case PRESET_GROUND_IVY:
		case PRESET_RED_CAMPION:
		case PRESET_BRACKEN:
			reach = 0.75f; // Shallow-rooted forbs and bracken: wilted, browning.
			break;
		case PRESET_THISTLE:
		case PRESET_YARROW:
		case PRESET_DOCK:
		case PRESET_KNAPWEED:
		case PRESET_WILD_CARROT:
		case PRESET_NETTLE:
		case PRESET_MUGWORT:
		case PRESET_FIREWEED:
		case PRESET_OX_EYE_DAISY:
		case PRESET_MEADOW_CRANESBILL:
			reach = 0.45f; // Deep roots: yellowing, still partly green.
			break;
		case PRESET_SAGE_ROCKROSE:
			reach = 0.2f;
			break;
		default:
			return 0.0f;
	}
	const float moisture = float(p_season["soil_moisture"]);
	const float temperature = float(p_season.get("temperature", 10.0f));
	// Dry and warm: a frozen soil's low water is winter, not drought.
	// The soil-water part of the shared rule (WorldContracts::cured_share_for_season, taken warm), times warmth.
	const float dry = WorldContracts::cured_share_for_season(moisture, 10.0f) * smoothstep_f(2.0f, 8.0f, temperature);
	return reach * dry;
}

// The plant shader's dead tissue (fragment(): 1 - vertex alpha) on a leaf colour, for colours measured off the mesh
// (the far colour): yellowing, then browning to dead_color's default.
static Color _cured_leaf_color(const Color &p_leaf, float p_dead) {
	if (p_dead <= 0.0f) {
		return p_leaf;
	}
	// In linear, as the shader works (the leaf colour and dead_color are sRGB, source_color).
	const Color leaf = p_leaf.srgb_to_linear();
	const float luma = 0.2126f * leaf.r + 0.7152f * leaf.g + 0.0722f * leaf.b;
	const Color yellow = Color(0.30f, 0.20f, 0.025f) * CLAMP(luma * 8.0f, 0.6f, 1.4f);
	const Color brown = Color(0.36f, 0.24f, 0.11f).srgb_to_linear() * CLAMP(luma * 6.0f, 0.55f, 1.5f);
	const Color dead = yellow.lerp(brown, smoothstep_f(0.35f, 0.85f, p_dead));
	Color c = leaf.lerp(dead, smoothstep_f(0.0f, 0.5f, p_dead)).linear_to_srgb();
	c.a = p_leaf.a;
	return c;
}

// The main bend turns every vertex about its organ's foot by lean times weight (plant_pose()), so a part stays on its
// stem only with the stem's own weight at the joint, and keeps its shape only with one weight all along. The builders
// give each part a weight of its own (_add_stem()'s and _add_leaf()'s base weights), which opened joints by centimetres
// in a breeze; here each part takes its parent's motion at the joint, as Pivot Painter 2 and SpeedTree hang a leaf on
// its twig and a twig on its branch. Parents are found from the geometry: parts are grown on their stem's axis.
void PlantGenerator::_join_wind() {
	if (preset == PRESET_BAMBOO || is_silk(preset)) {
		return; // Bamboo sets them as it grows (wind_joint); a web's threads are tied at both ends.
	}
	struct Stem {
		int surface = 0;
		int organ = 0;
		int first_vertex = 0, sides = 0;
		float r_max = 0.0f, w_max = 0.0f;
		LocalVector<Vector3> axis;
		LocalVector<float> radius, was, now;
		int state = 0; // 0 untouched, 1 being worked out, 2 done.
	};
	LocalVector<Stem> stems;
	for (int sf = 0; sf < SURFACE_MAX; sf++) {
		Builder &b = builders[sf];
		_tag_organ(b);
		if (b.uv2s.size() != b.verts.size()) {
			return;
		}
		for (const Builder::Tube &t : b.tubes) {
			if (t.first_vertex + t.rings * t.sides > b.verts.size() || t.rings < 2) {
				continue;
			}
			Stem st;
			st.surface = sf;
			st.organ = b.organs[t.first_vertex];
			st.first_vertex = t.first_vertex;
			st.sides = t.sides;
			for (int i = 0; i < t.rings; i++) {
				Vector3 c;
				for (int k = 0; k < t.sides; k++) {
					c += b.verts[t.first_vertex + i * t.sides + k];
				}
				c /= float(t.sides);
				st.axis.push_back(c);
				st.radius.push_back(c.distance_to(b.verts[t.first_vertex + i * t.sides]));
				st.was.push_back(b.uv2s[t.first_vertex + i * t.sides].x);
				st.r_max = MAX(st.r_max, st.radius[i]);
				st.w_max = MAX(st.w_max, st.was[i]);
			}
			st.now = st.was;
			stems.push_back(st);
		}
	}
	if (stems.is_empty()) {
		return;
	}
	// The stems' segments in a grid, so thousands of leaves find their stem fast.
	const float cell = MAX(plant_height / 24.0f, 0.01f);
	struct Seg {
		int stem = 0, ring = 0;
	};
	HashMap<Vector3i, LocalVector<Seg>> grid;
	auto cell_of = [&](const Vector3 &p_p) {
		return Vector3i(int(Math::floor(p_p.x / cell)), int(Math::floor(p_p.y / cell)), int(Math::floor(p_p.z / cell)));
	};
	for (int s = 0; s < int(stems.size()); s++) {
		const Stem &st = stems[s];
		for (int i = 0; i + 1 < int(st.axis.size()); i++) {
			AABB box(st.axis[i], Vector3());
			box.expand_to(st.axis[i + 1]);
			box.grow_by(st.r_max + 0.001f);
			const Vector3i lo = cell_of(box.position), hi = cell_of(box.position + box.size);
			for (int x = lo.x; x <= hi.x; x++) {
				for (int y = lo.y; y <= hi.y; y++) {
					for (int z = lo.z; z <= hi.z; z++) {
						Seg sg;
						sg.stem = s;
						sg.ring = i;
						grid[Vector3i(x, y, z)].push_back(sg);
					}
				}
			}
		}
	}
	struct Joint {
		int stem = -1, ring = 0;
		float t = 0.0f, gap = 1e9f, radius = 0.0f;
	};
	// The stem p_at hangs on: on or in its bark within p_slack, the thickest there (p_nearest: the nearest); p_self is not its own parent, and
	// stems that start at the same point are siblings.
	auto find = [&](const Vector3 &p_at, int p_organ, float p_slack, int p_self, bool p_nearest) {
		Joint best;
		const Vector3i at = cell_of(p_at);
		const int reach = p_nearest ? 1 : 0; // The nearest may lie a cell away; bark is in its own.
		for (int c = 0; c < (p_nearest ? 27 : 1); c++) {
			const LocalVector<Seg> *in = grid.getptr(at + Vector3i(c % 3 * reach - reach, c / 3 % 3 * reach - reach, c / 9 * reach - reach));
			if (!in) {
				continue;
			}
			for (const Seg &sg : *in) {
				const Stem &st = stems[sg.stem];
				if (sg.stem == p_self || st.organ != p_organ) {
					continue;
				}
				const Vector3 a = st.axis[sg.ring], d = st.axis[sg.ring + 1] - a;
				const float t = d.length_squared() > 1e-14f ? CLAMP((p_at - a).dot(d) / d.length_squared(), 0.0f, 1.0f) : 0.0f;
				const float r = Math::lerp(st.radius[sg.ring], st.radius[sg.ring + 1], t);
				const float gap = (a + d * t).distance_to(p_at) - r;
				if (gap > p_slack || (p_self >= 0 && sg.ring == 0 && t < 1e-3f)) {
					continue;
				}
				if (best.stem < 0 || (p_nearest ? gap < best.gap : (r > best.radius * 1.001f || (r > best.radius * 0.999f && gap < best.gap)))) {
					best.stem = sg.stem;
					best.ring = sg.ring;
					best.t = t;
					best.gap = gap;
					best.radius = r;
				}
			}
		}
		return best;
	};
	auto weight = [&](const Joint &p_j) {
		const LocalVector<float> &w = stems[p_j.stem].now;
		return Math::lerp(w[p_j.ring], w[p_j.ring + 1], p_j.t);
	};
	// Parents first. Depth is a plant's branching order, a few levels.
	auto settle = [&](auto &&p_settle, int p_s) -> void {
		Stem &st = stems[p_s];
		if (st.state != 0) {
			return;
		}
		st.state = 1;
		if (st.axis[0].y >= 0.03f && st.w_max > 0.0f) { // Lower ones stand on their own foot (_begin_organ); 0 is out of the wind.
			Joint j = find(st.axis[0], st.organ, 0.0005f, p_s, false);
			if (j.stem < 0) {
				j = find(st.axis[0], st.organ, 0.003f + 2.0f * st.radius[0], p_s, true); // Set a little off its stem's bark.
			}
			if (j.stem >= 0 && stems[j.stem].state != 1) {
				p_settle(p_settle, j.stem);
				const float w = weight(j);
				// A stem that goes on from another's tip bends on with it; one from its side moves as the joint does.
				const Stem &up = stems[j.stem];
				const int n = int(up.axis.size());
				const bool on = j.ring == n - 2 && j.t > 0.99f && (up.axis[n - 1] - up.axis[n - 2]).normalized().dot((st.axis[1] - st.axis[0]).normalized()) > 0.8f && st.radius[0] > 0.5f * j.radius;
				const float span = MAX(1.0f - st.was[0], 1e-4f);
				for (float &v : st.now) {
					v = on ? w + (1.0f - w) * CLAMP((v - st.was[0]) / span, 0.0f, 1.0f) : w;
				}
			}
		}
		st.state = 2;
	};
	for (int s = 0; s < int(stems.size()); s++) {
		settle(settle, s);
	}
	// The other parts, each connected piece as one: its first row lies on its stem.
	for (int sf = 0; sf < SURFACE_MAX; sf++) {
		Builder &b = builders[sf];
		const int nv = b.verts.size();
		if (nv == 0) {
			continue;
		}
		LocalVector<int> parent;
		parent.resize(nv);
		for (int i = 0; i < nv; i++) {
			parent[i] = i;
		}
		auto root = [&](int p_i) {
			while (parent[p_i] != p_i) {
				parent[p_i] = parent[parent[p_i]];
				p_i = parent[p_i];
			}
			return p_i;
		};
		for (int q = 0; q + 2 < b.indices.size(); q += 3) {
			const int r0 = root(b.indices[q]), r1 = root(b.indices[q + 1]), r2 = root(b.indices[q + 2]);
			const int lo = MIN(r0, MIN(r1, r2)); // The lowest vertex stands for the piece: its first.
			parent[r0] = lo;
			parent[r1] = lo;
			parent[r2] = lo;
		}
		LocalVector<uint8_t> is_stem;
		is_stem.resize(nv);
		memset(is_stem.ptr(), 0, nv);
		Vector2 *uw = b.uv2s.ptrw();
		for (const Stem &st : stems) {
			if (st.surface != sf) {
				continue;
			}
			for (int i = 0; i < int(st.axis.size()); i++) {
				for (int k = 0; k < st.sides; k++) {
					uw[st.first_vertex + i * st.sides + k].x = st.now[i];
					is_stem[st.first_vertex + i * st.sides + k] = 1;
				}
			}
		}
		HashMap<int, float> moves; // Per piece: its stem's weight, -1 for a piece on its own foot.
		for (int i = 0; i < nv; i++) {
			if (is_stem[i]) {
				continue;
			}
			const int r = root(i);
			const float *m = moves.getptr(r);
			if (!m) {
				float mv = -1.0f;
				Vector3 at = b.verts[r];
				float slack = 0.001f;
				if (r + 2 < nv && root(r + 1) == r && root(r + 2) == r) {
					at = (b.verts[r] + b.verts[r + 1] + b.verts[r + 2]) / 3.0f;
					slack += 0.5f * b.verts[r].distance_to(b.verts[r + 2]);
				}
				if (at.y >= 0.03f) {
					const Joint j = find(at, b.organs[r], slack, -1, false);
					if (j.stem >= 0) {
						mv = weight(j);
					} else {
						// Not on a stem's bark (a petal on its flower's disc, a disc round its stalk's tip): with the nearest stem.
						const Joint near = find(at, b.organs[r], cell, -1, true);
						if (near.stem >= 0) {
							mv = weight(near);
						}
					}
				}
				m = &moves.insert(r, mv)->value;
			}
			if (*m >= 0.0f && uw[i].x > 0.0f) { // 0 stays out of the wind altogether.
				uw[i].x = MAX(*m, 1e-3f);
			}
		}
	}
}

void PlantGenerator::_drought_cure() {
	const float cure = get_drought_cure(preset, season);
	if (cure <= 0.0f) {
		return;
	}
	// Each plant its own: some on deeper soil or in a hollow cure later.
	const uint32_t h = hash_murmur3_one_32(uint32_t(seed) * 2654435761u + uint32_t(preset), 0xD5ACu);
	const float own = CLAMP(cure * (0.75f + 0.45f * float(h & 0xFFFFu) / 65535.0f), 0.0f, 1.0f);
	auto cure_colors = [own](PackedColorArray &c) {
		Color *w = c.ptrw();
		for (int k = 0; k < c.size(); k++) {
			w[k].a = MIN(w[k].a, 1.0f - own);
		}
	};
	for (int i = SURFACE_LEAF; i <= SURFACE_STEM; i++) {
		cure_colors(builders[i].colors);
	}
	for (PartProto &p : part_protos) {
		cure_colors(p.leaves.colors); // Instanced parts' leaves are the plant's leaves.
	}
}

Ref<ArrayMesh> PlantGenerator::generate() {
	for (Builder &b : builders) {
		b = Builder();
	}
	plant_height = 0.0f;
	organ = 0;
	organ_bases.clear();
	leaf_serial = 0;
	bloom_serial = 0;
	rng.seed(uint64_t(seed) * 0x9E3779B97F4A7C15ull + uint64_t(preset) + 1);
	switch (preset) {
		case PRESET_DANDELION:
			_build_dandelion();
			break;
		case PRESET_PLANTAIN:
			_build_plantain();
			break;
		case PRESET_CLOVER:
			_build_clover();
			break;
		case PRESET_FERN:
			_build_fern();
			break;
		case PRESET_SEDGE:
			_build_sedge();
			break;
		case PRESET_DAISY:
			_build_daisy();
			break;
		case PRESET_BUTTERCUP:
			_build_buttercup();
			break;
		case PRESET_NETTLE:
			_build_nettle();
			break;
		case PRESET_THISTLE:
			_build_thistle();
			break;
		case PRESET_YARROW:
			_build_yarrow();
			break;
		case PRESET_DOCK:
			_build_dock();
			break;
		case PRESET_COCKSFOOT:
			_build_cocksfoot();
			break;
		case PRESET_TIMOTHY:
			_build_timothy();
			break;
		case PRESET_YORKSHIRE_FOG:
			_build_yorkshire_fog();
			break;
		case PRESET_FALSE_OAT_GRASS:
			_build_false_oat_grass();
			break;
		case PRESET_MEADOW_FOXTAIL:
			_build_meadow_foxtail();
			break;
		case PRESET_TUFTED_HAIR_GRASS:
			_build_tufted_hair_grass();
			break;
		case PRESET_OX_EYE_DAISY:
			_build_ox_eye_daisy();
			break;
		case PRESET_MEADOW_CRANESBILL:
			_build_meadow_cranesbill();
			break;
		case PRESET_RED_CAMPION:
			_build_red_campion();
			break;
		case PRESET_DRY_GRASS:
			_build_dry_grass();
			break;
		case PRESET_FLOOD_WRACK:
			_build_flood_wrack();
			break;
		case PRESET_TURF_LIP:
			_build_turf_lip();
			break;
		case PRESET_BANK_ROOTS:
			_build_bank_roots(false);
			break;
		case PRESET_BANK_ROOTS_WOODY:
			_build_bank_roots(true);
			break;
		case PRESET_HAY_BALE:
			_build_hay_bale();
			break;
		case PRESET_LEAF_LITTER:
			_build_leaf_litter();
			break;
		case PRESET_MOSS:
			_build_moss();
			break;
		case PRESET_BILBERRY:
			_build_bilberry();
			break;
		case PRESET_BRACKEN:
			_build_bracken();
			break;
		case PRESET_BRAMBLE:
			_build_bramble();
			break;
		case PRESET_JUTE_RASPBERRY:
			_build_jute_raspberry();
			break;
		case PRESET_RASPBERRY:
			_build_raspberry();
			break;
		case PRESET_GRAZED_LAWN:
			_build_grazed_lawn();
			break;
		case PRESET_ROOTED_SOD:
			_build_rooted_sod();
			break;
		case PRESET_ANTHILL:
			_build_anthill();
			break;
		case PRESET_WOOD_ANT_NEST:
			_build_wood_ant_nest();
			break;
		case PRESET_MOLEHILL:
			_build_molehill();
			break;
		case PRESET_LEAF_BANK:
			_build_leaf_bank();
			break;
		case PRESET_COW_PAT:
			_build_cow_pat();
			break;
		case PRESET_HORSE_DUNG:
			_build_horse_dung();
			break;
		case PRESET_DEER_PELLETS:
			_build_deer_pellets();
			break;
		case PRESET_DUNG_ROUGH:
			_build_dung_rough();
			break;
		case PRESET_SHEET_WEB:
			_build_sheet_web();
			break;
		case PRESET_ORB_WEB:
			_build_orb_web();
			break;
		case PRESET_FOXGLOVE:
			_build_foxglove();
			break;
		case PRESET_REED:
			_build_reed();
			break;
		case PRESET_SILVER_GRASS:
			_build_silver_grass();
			break;
		case PRESET_MUGWORT:
			_build_mugwort();
			break;
		case PRESET_HORSETAIL:
			_build_horsetail();
			break;
		case PRESET_LOOSESTRIFE:
			_build_loosestrife();
			break;
		case PRESET_CINQUEFOIL:
			_build_cinquefoil();
			break;
		case PRESET_PASPALUM:
			_build_paspalum();
			break;
		case PRESET_YELLOW_SORREL:
			_build_yellow_sorrel();
			break;
		case PRESET_GOLDENROD:
			_build_goldenrod();
			break;
		case PRESET_BUSH_CLOVER:
			_build_bush_clover();
			break;
		case PRESET_NODDING_SEDGE:
			_build_nodding_sedge();
			break;
		case PRESET_CATTAIL:
			_build_cattail();
			break;
		case PRESET_RUSH:
			_build_rush();
			break;
		case PRESET_WATER_LILY:
			_build_water_lily();
			break;
		case PRESET_NEEDLE_LITTER:
			_build_needle_litter();
			break;
		case PRESET_TWIGS:
			_build_twigs();
			break;
		case PRESET_WOOD_SORREL:
			_build_wood_sorrel();
			break;
		case PRESET_SEEDLING:
			_build_seedling();
			break;
		case PRESET_FEATHER_MOSS:
			_build_moss();
			break;
		case PRESET_WOODRUFF:
			_build_woodruff();
			break;
		case PRESET_WOOD_ANEMONE:
			_build_wood_anemone();
			break;
		case PRESET_BLUEBELL:
			_build_bluebell();
			break;
		case PRESET_WILD_GARLIC:
			_build_wild_garlic();
			break;
		case PRESET_BAMBOO:
			_build_bamboo();
			break;
		case PRESET_IVY:
			_build_ivy();
			break;
		case PRESET_HEATHER:
			_build_heather();
			break;
		case PRESET_VIOLET:
			_build_violet();
			break;
		case PRESET_HERB_ROBERT:
			_build_herb_robert();
			break;
		case PRESET_KNAPWEED:
			_build_knapweed();
			break;
		case PRESET_SCABIOUS:
			_build_scabious();
			break;
		case PRESET_WILD_CARROT:
			_build_wild_carrot();
			break;
		case PRESET_FLY_AGARIC:
		case PRESET_CEP:
		case PRESET_CHANTERELLE:
		case PRESET_BRITTLEGILL:
		case PRESET_CLOUDED_AGARIC:
		case PRESET_HONEY_FUNGUS:
		case PRESET_FAIRY_RING_MUSHROOM:
			_build_mushrooms();
			break;
		case PRESET_SORREL:
			_build_sorrel();
			break;
		case PRESET_PARSLEY_FERN:
			_build_parsley_fern();
			break;
		case PRESET_SPLEENWORT:
			_build_spleenwort();
			break;
		case PRESET_STONECROP:
			_build_stonecrop();
			break;
		case PRESET_SAXIFRAGE:
			_build_saxifrage();
			break;
		case PRESET_THRIFT:
			_build_thrift();
			break;
		case PRESET_MARSH_MARIGOLD:
			_build_marsh_marigold();
			break;
		case PRESET_MEADOWSWEET:
			_build_meadowsweet();
			break;
		case PRESET_BUTTERBUR:
			_build_butterbur();
			break;
		case PRESET_RIVER_MOSS:
			_build_river_moss();
			break;
		case PRESET_LIVERWORT:
			_build_liverwort();
			break;
		case PRESET_SPHAGNUM:
			_build_moss();
			break;
		case PRESET_COTTONGRASS:
			_build_cottongrass();
			break;
		case PRESET_BOG_ASPHODEL:
			_build_bog_asphodel();
			break;
		case PRESET_SUNDEW:
			_build_sundew();
			break;
		case PRESET_MARRAM:
			_build_marram();
			break;
		case PRESET_LYME_GRASS:
			_build_lyme_grass();
			break;
		case PRESET_SEA_HOLLY:
			_build_sea_holly();
			break;
		case PRESET_MOSS_CAMPION:
			_build_moss_campion();
			break;
		case PRESET_PURPLE_SAXIFRAGE:
			_build_purple_saxifrage();
			break;
		case PRESET_MOUNTAIN_AVENS:
			_build_mountain_avens();
			break;
		case PRESET_ALPINE_SEDGE:
			_build_alpine_sedge();
			break;
		case PRESET_DWARF_WILLOW:
			_build_dwarf_willow();
			break;
		case PRESET_CREEPING_WILLOW:
			_build_creeping_willow();
			break;
		case PRESET_ALPINE_TOADFLAX:
			_build_alpine_toadflax();
			break;
		case PRESET_GLASSWORT:
			_build_glasswort();
			break;
		case PRESET_CORD_GRASS:
			_build_cord_grass();
			break;
		case PRESET_SEA_PURSLANE:
			_build_sea_purslane();
			break;
		case PRESET_SEA_ASTER:
			_build_sea_aster();
			break;
		case PRESET_SEA_LAVENDER:
			_build_sea_lavender();
			break;
		case PRESET_SEA_KALE:
			_build_sea_kale();
			break;
		case PRESET_SEA_CAMPION:
			_build_sea_campion();
			break;
		case PRESET_HORNED_POPPY:
			_build_horned_poppy();
			break;
		case PRESET_CORN_POPPY:
			_build_corn_poppy();
			break;
		case PRESET_CORNFLOWER:
			_build_cornflower();
			break;
		case PRESET_MAYWEED:
			_build_mayweed();
			break;
		case PRESET_COW_PARSLEY:
			_build_cow_parsley();
			break;
		case PRESET_PINCUSHION_MOSS:
			_build_moss();
			break;
		case PRESET_GROUND_IVY:
			_build_ground_ivy();
			break;
		case PRESET_DRINN:
			_build_drinn();
			break;
		case PRESET_ESPARTO:
			_build_esparto();
			break;
		case PRESET_THATCHING_GRASS:
			_build_thatching_grass();
			break;
		case PRESET_DESERT_ANNUALS:
			_build_desert_annuals();
			break;
		case PRESET_SOIL_CRUST:
			_build_soil_crust();
			break;
		case PRESET_FIREWEED:
			_build_fireweed();
			break;
		case PRESET_FIRE_MOSS:
			_build_fire_moss();
			break;
		case PRESET_REINDEER_LICHEN:
			_build_reindeer_lichen();
			break;
		case PRESET_CHARRED_STEMS:
			_build_charred_stems();
			break;
		case PRESET_BURNT_TUSSOCK:
			_build_burnt_tussock();
			break;
		case PRESET_BELL_HEATHER:
			_build_bell_heather();
			break;
		case PRESET_CROSS_LEAVED_HEATH:
			_build_cross_leaved_heath();
			break;
		case PRESET_CROWBERRY:
			_build_crowberry();
			break;
		case PRESET_ROSEMARY:
			_build_rosemary();
			break;
		case PRESET_FRENCH_LAVENDER:
			_build_french_lavender();
			break;
		case PRESET_THYME:
			_build_thyme();
			break;
		case PRESET_SAGE_ROCKROSE:
			_build_sage_rockrose();
			break;
		case PRESET_MAX:
			break;
	}
	_join_wind();
	_drought_cure();
	if (part_protos.is_empty()) {
		return _assemble_mesh(nullptr);
	}
	return _assemble_with_parts();
}

// The bend's two constants: k of a lean k U^2, and rad per m/s where the crown streamlines (0: it does not). Measured, as
// _assemble_mesh() has it.
Vector2 PlantGenerator::_wind_bend() const {
	const bool mat_plant = preset == PRESET_MOSS || preset == PRESET_FEATHER_MOSS || preset == PRESET_PINCUSHION_MOSS || preset == PRESET_SOIL_CRUST || preset == PRESET_FIRE_MOSS || preset == PRESET_CHARRED_STEMS || preset == PRESET_LEAF_LITTER || preset == PRESET_NEEDLE_LITTER || preset == PRESET_TWIGS || preset == PRESET_WATER_LILY || preset == PRESET_STONECROP || preset == PRESET_RIVER_MOSS || preset == PRESET_LIVERWORT || preset == PRESET_SPHAGNUM || is_mushroom(preset);
	const bool grass_like = preset == PRESET_SEDGE || preset == PRESET_NODDING_SEDGE || preset == PRESET_COCKSFOOT || preset == PRESET_TIMOTHY || preset == PRESET_DRY_GRASS || preset == PRESET_REED || preset == PRESET_SILVER_GRASS || preset == PRESET_PASPALUM || preset == PRESET_CATTAIL || preset == PRESET_RUSH || preset == PRESET_COTTONGRASS || preset == PRESET_MARRAM || preset == PRESET_LYME_GRASS || preset == PRESET_ALPINE_SEDGE || preset == PRESET_CORD_GRASS || preset == PRESET_YORKSHIRE_FOG || preset == PRESET_FALSE_OAT_GRASS || preset == PRESET_MEADOW_FOXTAIL || preset == PRESET_TUFTED_HAIR_GRASS || preset == PRESET_ESPARTO || preset == PRESET_THATCHING_GRASS || preset == PRESET_BURNT_TUSSOCK || preset == PRESET_GRAZED_LAWN;
	return Vector2(mat_plant ? 0.0f : (grass_like ? 0.0021f * 0.17f / 0.41f : 0.0021f), preset == PRESET_BAMBOO ? 0.012f : 0.0f);
}

// Against a press (trample, snow, ruts), not the wind.
float PlantGenerator::_stiffness() const {
	return preset == PRESET_BAMBOO ? 10.0f : (preset == PRESET_BRAMBLE ? 4.0f : (preset == PRESET_RASPBERRY || preset == PRESET_JUTE_RASPBERRY ? 3.0f : (preset == PRESET_BRACKEN || preset == PRESET_CATTAIL || preset == PRESET_MARRAM || preset == PRESET_SEA_HOLLY || preset == PRESET_CORD_GRASS || preset == PRESET_GLASSWORT ? 2.5f : (preset == PRESET_MOSS || preset == PRESET_FEATHER_MOSS || preset == PRESET_PINCUSHION_MOSS || preset == PRESET_SOIL_CRUST || preset == PRESET_FIRE_MOSS || preset == PRESET_CHARRED_STEMS || preset == PRESET_LEAF_LITTER || preset == PRESET_NEEDLE_LITTER || preset == PRESET_TWIGS || preset == PRESET_WATER_LILY || preset == PRESET_STONECROP || preset == PRESET_RIVER_MOSS || preset == PRESET_LIVERWORT || preset == PRESET_SPHAGNUM || is_mushroom(preset) ? 50.0f : 1.5f))));
}

// The lean at full weight a simpler drawing of the plant is measured at (_level_pose()): a strong wind's, 12 m/s at the
// plant's top, or half of a full press, whichever is more. A jump grows with the lean, so a plant laid flat stays within
// two pixels where its levels change.
float PlantGenerator::_level_lean() const {
	const Vector2 bend = _wind_bend();
	const float wind = bend.y > 0.0f ? bend.y * 12.0f : bend.x * 144.0f;
	const float press = 1.2f / MAX(Math::sqrt(_stiffness()), 0.3f);
	return MAX(wind, 0.5f * press);
}

// The builders as the plant's mesh: smooth normals, materials, card and distance LODs, the shadow mesh, and the
// field's stats (or the arrays they come from, in r_arrays, for the caller to prime with its parts).
Ref<ArrayMesh> PlantGenerator::_assemble_mesh(TypedArray<Array> *r_arrays) {
	// Each vertex carries its organ's base in UV2.y: whole steps the heading from the plant's
	// origin (1024 to a turn), the fraction the distance over 2 m. 0 is the origin itself.
	for (Builder &b : builders) {
		_tag_organ(b);
		b.lean = _level_lean();
		Vector2 *uw = b.uv2s.ptrw();
		for (int i = 0; i < b.verts.size(); i++) {
			const int o = b.organs[i];
			if (o <= 0) {
				continue;
			}
			const Vector3 &base = organ_bases[o - 1];
			const Vector2 a = Vector2(base.x, base.z) * size;
			if (a.length() < 1e-3f) {
				continue;
			}
			const float turn = Math::fposmod(float(Math::atan2(a.y, a.x)) / float(Math::TAU), 1.0f);
			uw[i].y = Math::floor(MIN(turn * 1024.0f, 1023.0f)) + MIN(a.length() * 0.5f, 0.999f);
		}
	}
	Ref<ImporterMesh> im;
	im.instantiate();
	LocalVector<CardSurface> card_surfaces;
	LocalVector<int> surface_builder; // Per ImporterMesh surface: its builder.
	const Color colors[SURFACE_MAX] = { leaf_color, stem_color, petal_color, centre_color };
	// Lily pads: waxy, shed water. Marsh marigold's leaves and sepals shine; liverworts and aquatic
	// mosses are wet.
	float leaf_rough = 0.72f;
	switch (preset) {
		case PRESET_WATER_LILY:
			leaf_rough = 0.35f;
			break;
		case PRESET_IVY:
			leaf_rough = 0.6f;
			break;
		case PRESET_MARSH_MARIGOLD:
			leaf_rough = 0.38f;
			break;
		case PRESET_LIVERWORT:
			leaf_rough = 0.4f;
			break;
		case PRESET_RIVER_MOSS:
			leaf_rough = 0.45f;
			break;
		case PRESET_LYME_GRASS:
			leaf_rough = 0.5f; // Waxy bloom.
			break;
		case PRESET_SEA_HOLLY:
			leaf_rough = 0.35f; // Leathery and waxy.
			break;
		case PRESET_MOUNTAIN_AVENS:
		case PRESET_DWARF_WILLOW:
			leaf_rough = 0.38f; // Glossy upper faces.
			break;
		case PRESET_ALPINE_TOADFLAX:
		case PRESET_PURPLE_SAXIFRAGE:
		case PRESET_SEA_CAMPION:
		case PRESET_HORNED_POPPY:
			leaf_rough = 0.55f; // Waxy bloom.
			break;
		case PRESET_GLASSWORT:
		case PRESET_SEA_ASTER:
			leaf_rough = 0.35f; // Fleshy, wet-looking succulent skin.
			break;
		case PRESET_SEA_KALE:
		case PRESET_SEA_LAVENDER:
			leaf_rough = 0.42f; // Thick, waxy.
			break;
		case PRESET_SEA_PURSLANE:
		case PRESET_CROSS_LEAVED_HEATH:
			leaf_rough = 0.85f; // Mealy or downy hairs scatter.
			break;
		case PRESET_BELL_HEATHER:
		case PRESET_CROWBERRY:
			leaf_rough = 0.35f; // Glossy needles.
			break;
		case PRESET_ROSEMARY:
			leaf_rough = 0.45f; // Leathery, a dull sheen above.
			break;
		case PRESET_FRENCH_LAVENDER:
		case PRESET_THYME:
		case PRESET_SAGE_ROCKROSE:
		case PRESET_CORNFLOWER:
			leaf_rough = 0.85f; // Felted or rough with hairs.
			break;
		default:
			break;
	}
	// Fresh dung is wet and glossy for a day or two, then dulls as the crust forms.
	const bool dung = preset == PRESET_COW_PAT || preset == PRESET_HORSE_DUNG || preset == PRESET_DEER_PELLETS;
	const float centre_rough = dung ? Math::lerp(0.5f, 0.88f, Math::smoothstep(0.0f, 0.03f, _dung_age())) : (preset == PRESET_LIVERWORT ? 0.6f : (preset == PRESET_SUNDEW ? 0.08f : 0.8f));
	const float roughness[SURFACE_MAX] = { leaf_rough, 0.75f, (preset == PRESET_BUTTERCUP || preset == PRESET_MARSH_MARIGOLD) ? 0.22f : 0.5f, centre_rough }; // Sundew: the glistening dew.
	for (int s = 0; s < SURFACE_MAX; s++) {
		Builder &b = builders[s];
		if (b.indices.is_empty()) {
			continue;
		}
		// Smooth normals from the faces, then the plant's size.
		b.normals.resize(b.verts.size());
		b.normals.fill(Vector3());
		Vector3 *nw = b.normals.ptrw();
		const Vector3 *vr = b.verts.ptr();
		// Godot's front faces wind clockwise: flip the builders' counter-clockwise triangles, so
		// the upper side of a leaf is its front face (a double-sided material flips the normal on
		// the back face).
		int *iw = b.indices.ptrw();
		for (int i = 0; i < b.indices.size(); i += 3) {
			SWAP(iw[i + 1], iw[i + 2]);
		}
		for (int i = 0; i < b.indices.size(); i += 3) {
			const int i0 = b.indices[i];
			const int i1 = b.indices[i + 2];
			const int i2 = b.indices[i + 1];
			const Vector3 fn = (vr[i1] - vr[i0]).cross(vr[i2] - vr[i0]);
			nw[i0] += fn;
			nw[i1] += fn;
			nw[i2] += fn;
		}
		Vector3 *vw = b.verts.ptrw();
		for (int i = 0; i < b.verts.size(); i++) {
			nw[i] = nw[i].length_squared() > 0.0f ? nw[i].normalized() : Vector3(0, 1, 0);
			vw[i] *= size;
		}
		// Vertex colours are stored as 8-bit, clamped to 1: a tint over 1 (old dung or a dead leaf paler than the
		// surface's colour) is lost. For the grazing set the surface's brightest tint moves into the material's base
		// colour instead. Other presets' tints over 1 (about thirty) are clamped as they were tuned; each wants a
		// look before it gets the same.
		float tint_gain = 1.0f;
		if (preset == PRESET_COW_PAT || preset == PRESET_HORSE_DUNG || preset == PRESET_DEER_PELLETS || preset == PRESET_DUNG_ROUGH) {
			for (const Color &c : b.colors) {
				tint_gain = MAX(tint_gain, MAX(c.r, MAX(c.g, c.b)));
			}
		}
		if (tint_gain > 1.0f) {
			Color *cw = b.colors.ptrw();
			for (int i = 0; i < b.colors.size(); i++) {
				cw[i] = Color(cw[i].r / tint_gain, cw[i].g / tint_gain, cw[i].b / tint_gain, cw[i].a);
			}
		}
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = b.verts;
		arrays[Mesh::ARRAY_NORMAL] = b.normals;
		arrays[Mesh::ARRAY_TEX_UV] = b.uvs;
		arrays[Mesh::ARRAY_TEX_UV2] = b.uv2s;
		arrays[Mesh::ARRAY_COLOR] = b.colors;
		// With levels the empty triangles go once those are made: a stem's or a blade's rows are found by its triangles.
		arrays[Mesh::ARRAY_INDEX] = lods ? b.indices : _without_empty_triangles(b.verts, b.uv2s, b.indices);
		static const char *names[SURFACE_MAX] = { "leaf", "stem", "petal", "centre" };
		// Leaves as separate cards: their own LOD chain by card rank (_card_lods()),
		// since edge-collapse simplification stalls on many small islands.
		// Not petals: a flower's few petals are its colour accent far off, and dropping some of
		// them dims the drift even with the area kept (seen in the heath shots).
		// Also the many-island accents of the burn presets, which meshoptimizer cannot thin either (stochastic
		// simplification of aggregate detail, Cook et al. 2007): fire moss's capsules, the ash on charred stems and
		// burnt tussock stubs; their colour holds as the survivors grow to keep the area.
		// And the flower spikes of sorrel and dock: hundreds of tepals a few mm across, which meshoptimizer's
		// sloppy fallback welded into flat red bars (docs 20 Nov).
		const bool island_accents = ((preset == PRESET_FIRE_MOSS || preset == PRESET_SORREL || preset == PRESET_DOCK) && s == SURFACE_PETAL) || ((preset == PRESET_CHARRED_STEMS || preset == PRESET_BURNT_TUSSOCK) && s == SURFACE_CENTRE);
		if (lods && (s == SURFACE_LEAF || island_accents)) {
			CardSurface cs;
			if (_card_lods(b, cs)) {
				arrays[Mesh::ARRAY_CUSTOM0] = cs.custom;
				if (!cs.added.source.is_empty()) { // The one-triangle leaves' own vertices, after the surface's.
					auto append = [&](int p_array, auto p_own, const auto &p_more) {
						p_own.append_array(p_more);
						arrays[p_array] = p_own;
					};
					append(Mesh::ARRAY_VERTEX, b.verts, cs.added.verts);
					append(Mesh::ARRAY_NORMAL, b.normals, cs.added.normals);
					append(Mesh::ARRAY_TEX_UV, b.uvs, cs.added.uvs);
					append(Mesh::ARRAY_TEX_UV2, b.uv2s, cs.added.uv2s);
					append(Mesh::ARRAY_COLOR, b.colors, cs.added.colors);
				}
				arrays[Mesh::ARRAY_INDEX] = _without_empty_triangles(b.verts, b.uv2s, b.indices);
				cs.surface = im->get_surface_count();
				cs.arrays = arrays;
				card_surfaces.push_back(cs);
			}
		}
		Ref<ShaderMaterial> mat;
		Color thin_albedo, thin_backlight = Color(0, 0, 0); // _set_thin_light(); mushrooms let none through.
		if (textures && (preset == PRESET_MOSS || preset == PRESET_FEATHER_MOSS || preset == PRESET_SPHAGNUM || preset == PRESET_PINCUSHION_MOSS || preset == PRESET_FIRE_MOSS || preset == PRESET_REINDEER_LICHEN) && s == SURFACE_CENTRE) {
			const uint64_t key = (uint64_t(preset) << 40) ^ (uint64_t(s) << 36) ^ (uint64_t(uint32_t(seed % 3)) << 32) ^ uint64_t(Math::abs(int(leaf_color.to_rgba32()) % 1000003)) ^ (uint64_t(texture_size) << 44);
			TextureSet *ts = texture_cache.getptr(key);
			if (!ts) {
				texture_cache.insert(key, _bake_moss_texture(uint32_t(seed % 3)));
				ts = texture_cache.getptr(key);
			}
			mat = _textured_material(*ts, 0.9f);
			thin_albedo = ts->mean_albedo;
			thin_backlight = ts->mean_backlight;
		} else if (is_silk(preset) && s == SURFACE_CENTRE) {
			mat = _silk_material();
		} else if (is_mushroom(preset)) {
			// Thick flesh: no light through. Caps with a slight sheen (moist skin), matt stalks and gills.
			// Honey fungus caps are dry and finely fibrillose: matt (at 0.5 they read as glossy bread rolls, docs 16 Nov).
			mat = _material(colors[s], s == SURFACE_PETAL ? (preset == PRESET_HONEY_FUNGUS ? 0.68f : 0.45f) : 0.85f, false);
		} else if (textures && (s == SURFACE_LEAF || s == SURFACE_PETAL)) {
			// One texture set per preset, colour and variant (three per preset): shared by the
			// plants of a meadow, so a thousand dandelions cost three textures.
			const uint64_t key = (uint64_t(preset) << 40) ^ (uint64_t(s) << 36) ^ (uint64_t(uint32_t(seed % 3)) << 32) ^ uint64_t(Math::abs(int((s == SURFACE_LEAF ? leaf_color : petal_color).to_rgba32()) % 1000003)) ^ (uint64_t(texture_size) << 44);
			TextureSet *ts = texture_cache.getptr(key);
			if (!ts) {
				texture_cache.insert(key, _bake_leaf_texture(_leaf_texture_spec(s == SURFACE_PETAL), uint32_t(seed % 3) + uint32_t(preset) * 101u));
				ts = texture_cache.getptr(key);
			}
			mat = _textured_material(*ts, roughness[s]);
			thin_albedo = ts->mean_albedo;
			thin_backlight = ts->mean_backlight;
		} else {
			mat = _material(colors[s], roughness[s], s != SURFACE_CENTRE);
			thin_albedo = colors[s].srgb_to_linear();
			thin_backlight = s != SURFACE_CENTRE ? LEAF_BACKLIGHT : Color(0, 0, 0);
		}
		if (tint_gain > 1.0f) {
			// A copy: the textured materials are shared through the texture cache.
			mat = mat->duplicate();
			const Variant bc = mat->get_shader_parameter("base_color");
			const Color base = bc.get_type() == Variant::COLOR ? Color(bc) : Color(1, 1, 1);
			const Color tinted = Color(base.r * tint_gain, base.g * tint_gain, base.b * tint_gain, base.a);
			mat->set_shader_parameter("base_color", tinted);
			const Color before = base.srgb_to_linear(), after = tinted.srgb_to_linear();
			for (int k = 0; k < 3; k++) {
				thin_albedo[k] *= after[k] / MAX(before[k], 1e-6f);
			}
		}
		if (!is_silk(preset) || s != SURFACE_CENTRE) {
			_set_thin_light(mat, thin_albedo, thin_backlight);
		}
		mat->set_shader_parameter("height", MAX(plant_height * size, 0.05f));
		// Sun and shade leaves: leaves and stems change colour with their light, petals and litter do not.
		if (preset == PRESET_LEAF_LITTER || preset == PRESET_NEEDLE_LITTER) {
			mat->set_shader_parameter("floor_scan", preset == PRESET_LEAF_LITTER ? 1.0f : 2.0f);
		}
		mat->set_shader_parameter("light_response", s >= SURFACE_PETAL || is_mushroom(preset) || preset == PRESET_LEAF_LITTER || preset == PRESET_NEEDLE_LITTER || preset == PRESET_TWIGS ? 0.0f : 1.0f);
		// Sway (docs/ideas/plant-generator.md, "Wind from measured values"): the first natural frequency and damping
		// ratio from field measurements, scaled by height as f ~ L^-1/2 (beam f ~ D / L^2 with the allometry D ~ L^1.5,
		// de Langre 2019, J. Exp. Bot. 70:3521):
		// - grasses, sedges and rushes as wheat: 2.5 Hz at 0.68 m (Py, de Langre and Moulia 2006, JFM 568), damping
		//   0.15 (giant reed in leaf, Speck and Spatz 2004);
		// - herbs as alfalfa: 1.05 Hz at 0.69 m (Py et al. 2006), damping 0.30 (Doare et al. 2004);
		// - woody shrubs on the herbs' law, damping 0.10 as trees (Watt et al. 2005);
		// - bamboo culms: 0.5 Hz, measured from the reference footage's grove; a hollow moso culm as a uniform
		//   cantilever (D 9.5 cm, wall 8 mm, 13 m, E 10 GPa, 900 kg/m3: f1 = 0.56 sqrt(EI / mu) / L^2 = 0.34 Hz bare)
		//   is lower, its taper raising it; damping 0.086 as trees in leaf (Jackson et al. 2019, JRSI 16:20190116).
		{
			const float ph = MAX(plant_height * size, 0.05f);
			const bool grass = preset == PRESET_SEDGE || preset == PRESET_NODDING_SEDGE || preset == PRESET_COCKSFOOT || preset == PRESET_TIMOTHY || preset == PRESET_DRY_GRASS || preset == PRESET_REED || preset == PRESET_SILVER_GRASS || preset == PRESET_PASPALUM || preset == PRESET_CATTAIL || preset == PRESET_RUSH || preset == PRESET_COTTONGRASS || preset == PRESET_MARRAM || preset == PRESET_LYME_GRASS || preset == PRESET_ALPINE_SEDGE || preset == PRESET_CORD_GRASS || preset == PRESET_YORKSHIRE_FOG || preset == PRESET_FALSE_OAT_GRASS || preset == PRESET_MEADOW_FOXTAIL || preset == PRESET_TUFTED_HAIR_GRASS || preset == PRESET_ESPARTO || preset == PRESET_THATCHING_GRASS || preset == PRESET_BURNT_TUSSOCK || preset == PRESET_GRAZED_LAWN;
			const bool woody = preset == PRESET_BRAMBLE || preset == PRESET_RASPBERRY || preset == PRESET_JUTE_RASPBERRY || preset == PRESET_BILBERRY || preset == PRESET_HEATHER || preset == PRESET_BELL_HEATHER || preset == PRESET_CROSS_LEAVED_HEATH || preset == PRESET_CROWBERRY || preset == PRESET_DWARF_WILLOW || preset == PRESET_CREEPING_WILLOW || preset == PRESET_ROSEMARY || preset == PRESET_FRENCH_LAVENDER || preset == PRESET_SAGE_ROCKROSE || preset == PRESET_DRINN;
			float hz = preset == PRESET_BAMBOO ? 0.5f : (grass ? 2.5f * Math::sqrt(0.68f / ph) : 1.05f * Math::sqrt(0.69f / ph));
			const float damping = preset == PRESET_BAMBOO ? 0.086f : (grass ? 0.15f : (woody ? 0.1f : 0.3f));
			mat->set_shader_parameter("sway_hz", CLAMP(hz, 0.3f, 4.0f));
			mat->set_shader_parameter("sway_damping", damping);
		}
		// The wind's bend (docs/ideas/plant-generator.md, "Wind from measured values"; Paulo 15 Dec: all vegetation
		// wind from measured data). A stem's lean is its drag moment over its stiffness (Dupont et al. 2010, JFM 652,
		// Eq. 2.2): quadratic in the wind at the canopy top.
		// - Herbs (and every plant with no measurement of its own) as alfalfa, measured: tip motion 0.0232 of the
		//   height (standard deviation) at 2.9 m/s, the wind's own 0.65 of its mean (Dupont et al. 2010, Table 2,
		//   against Py et al. 2006's field records): lean = k U^2 with 2 k U (0.65 U) = 0.0232, k = 0.0021.
		// - Grasses, sedges and rushes as wheat: the same canopy drag (Cd 0.2, LAI 3 for both, Dupont et al. 2010,
		//   Table 1) on the measured stem stiffness, 0.41 N/m against alfalfa's 0.17 (Py, de Langre and Moulia 2006,
		//   JFM 568, Table 1): k = 0.0021 x 0.17 / 0.41 = 0.00087.
		// - Bamboo, a crown that streamlines (drag about linear in U: Vogel exponent about -1, Vogel 1989): crown drag
		//   F = 0.5 rho Cd A U^2 with Cd 0.1 (tree crowns, Kerzenmacher and Gardiner 1998) on about 12 m2 of crown, 35 N
		//   at 7 m/s, at 10 m on EI 2.1e4 N m2 tilts the top F L^2 / (2 EI) = 0.084 rad: 0.012 rad per m/s.
		// - Mats on the ground (mosses, crusts, litter, mushrooms, floating leaves, stonecrop): no stem to bend.
		// Height drops out within a group: the stiffness goes as m f0^2 h (Dupont et al. 2010, Eq. 2.3) with f0 ~ h^-1/2
		// (de Langre 2019), so k does not change with the plant's size.
		{
			const Vector2 bend = _wind_bend();
			mat->set_shader_parameter("wind_bend", bend.x);
			mat->set_shader_parameter("wind_lin", bend.y);
		}
		// Trample and snow (not the wind): stiffer the bigger and woodier, bramble canes and bracken stipes.
		mat->set_shader_parameter("stiffness", _stiffness());
		if (_has_normal_map(mat)) {
			_texture_tangents(arrays);
		}
		im->add_surface(Mesh::PRIMITIVE_TRIANGLES, arrays, TypedArray<Array>(), Dictionary(), mat, names[s]);
		surface_builder.push_back(s);
	}
	// Distance LODs (meshoptimizer simplification, as the scene importer does): a meadow holds
	// thousands of these, and from a few metres a plant needs a fraction of its triangles.
	// Feature-preserving levels (docs/ideas/forest-followups-dx12-hpg-mlas.md, proposal 1): NVIDIA's ommlod simplifier
	// (HPG 2026, "Real-time Path Tracing of Massive Dynamic Foliage"; nvpro-samples/vk_forest_ray_tracing libs/ommlod)
	// in place of the importer's chain. BERLENGA_PLANT_LODS=meshopt keeps the importer's chain (A/B).
	static const bool importer_lods = OS::get_singleton()->get_environment("BERLENGA_PLANT_LODS") == "meshopt";
	const bool feature_lods = lods && !importer_lods && im->get_surface_count() > 0;
	if (lods && !feature_lods && im->get_surface_count() > 0) {
		im->generate_lods(60.0f, Array());
	}
	if (!card_surfaces.is_empty() || feature_lods) {
		// Rebuild with the card surfaces' own chains in place of meshoptimizer's (which drop
		// cards in no fixed order, so the shader could not have shrunk them first).
		Ref<ImporterMesh> out;
		out.instantiate();
		for (int i = 0; i < im->get_surface_count(); i++) {
			const CardSurface *cs = nullptr;
			for (const CardSurface &c : card_surfaces) {
				if (c.surface == i) {
					cs = &c;
				}
			}
			if (cs) {
				const uint64_t flags = uint64_t(Mesh::ARRAY_CUSTOM_RGBA_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT;
				Array arr = cs->arrays.duplicate();
				Dictionary lod_map = cs->lods.duplicate();
				if (_has_normal_map(im->get_surface_material(i))) {
					_texture_tangents(arr, lod_map);
				}
				SurfaceTool::order_arrays_for_clusters(arr, lod_map);
				out->add_surface(Mesh::PRIMITIVE_TRIANGLES, arr, TypedArray<Array>(), lod_map, im->get_surface_material(i), im->get_surface_name(i), flags);
			} else {
				Array arr = im->get_surface_arrays(i);
				Dictionary lod_map;
				if (feature_lods) {
					static const LocalVector<Builder::Tube> no_tubes;
					lod_map = _feature_lods(arr, i < int(surface_builder.size()) ? builders[surface_builder[i]].tubes : no_tubes, _level_lean());
				} else {
					for (int l = 0; l < im->get_surface_lod_count(i); l++) {
						lod_map[im->get_surface_lod_size(i, l)] = im->get_surface_lod_indices(i, l);
					}
				}
				uint64_t flags = im->get_surface_format(i);
				if (!card_surfaces.is_empty()) {
					arr[Mesh::ARRAY_CUSTOM0] = Variant(); // A card surface that kept meshoptimizer's chain.
					flags = 0;
				}
				arr[Mesh::ARRAY_INDEX] = _without_empty_triangles(arr[Mesh::ARRAY_VERTEX], arr[Mesh::ARRAY_TEX_UV2], arr[Mesh::ARRAY_INDEX]);
				if (_has_normal_map(im->get_surface_material(i))) {
					_texture_tangents(arr, lod_map); // The levels may have added vertices.
				}
				SurfaceTool::order_arrays_for_clusters(arr, lod_map);
				out->add_surface(Mesh::PRIMITIVE_TRIANGLES, arr, TypedArray<Array>(), lod_map, im->get_surface_material(i), im->get_surface_name(i), flags);
			}
		}
		im = out;
	}
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	if (lods) {
		mesh->set_cluster_lod(false); // Its own levels keep the area of leaves and petals; edge collapse loses them.
	}
	mesh = im->get_mesh(mesh);
	static const bool proxy_stats = OS::get_singleton()->has_environment("BERLENGA_RAY_PROXY_STATS");
	if (ray_proxies && !card_surfaces.is_empty() && (proxy_stats || mesh->has_method("set_ray_proxy_mesh"))) {
		float feature = 0.0f;
		Ref<ArrayMesh> proxy = _ray_proxy(im, feature);
		if (proxy_stats && proxy.is_valid()) {
			// Triangles and one-sided area per surface, plant and stand-in (docs/ideas/plant-ray-proxies.md, validation).
			auto measure = [](const Array &p_arrays, const PackedInt32Array &p_indices, int &r_tris) {
				const PackedVector3Array v = p_arrays[Mesh::ARRAY_VERTEX];
				float area = 0.0f;
				for (int t = 0; t + 2 < p_indices.size(); t += 3) {
					area += 0.5f * (v[p_indices[t + 1]] - v[p_indices[t]]).cross(v[p_indices[t + 2]] - v[p_indices[t]]).length();
				}
				r_tris = p_indices.size() / 3;
				return area;
			};
			String line = vformat("RAY_PROXY preset=%d feature_m=%.3f", int(preset), feature);
			for (int i = 0; i < im->get_surface_count(); i++) {
				const Array a = im->get_surface_arrays(i);
				int tris = 0;
				const float area = measure(a, a[Mesh::ARRAY_INDEX], tris);
				int ptris = 0;
				float parea = 0.0f;
				for (int j = 0; j < proxy->get_surface_count(); j++) {
					if (proxy->surface_get_name(j) == im->get_surface_name(i)) {
						const Array pa = proxy->surface_get_arrays(j);
						parea = measure(pa, pa[Mesh::ARRAY_INDEX], ptris);
					}
				}
				line += vformat(" %s:%d->%d tris,%.4f->%.4f m2", im->get_surface_name(i), tris, ptris, area, parea);
			}
			print_line(line);
		}
		// Mega Geometry's ArrayMesh.ray_proxy_mesh (docs/ideas/plant-ray-proxies-rt.md, on its branch): by name, so
		// this builds without it and does nothing until it is in. The mesh holds the stand-in and saves it with itself.
		if (proxy.is_valid() && mesh->has_method("set_ray_proxy_mesh")) {
			mesh->call("set_ray_proxy_mesh", proxy);
			if (mesh->has_method("set_ray_proxy_size")) {
				mesh->call("set_ray_proxy_size", feature);
			}
		}
	}
	if (mesh.is_valid()) {
		// What VegetationField3D reads from the mesh, from the arrays still here (no GPU read back when it sets up).
		TypedArray<Array> surface_arrays;
		for (int i = 0; i < im->get_surface_count(); i++) {
			surface_arrays.push_back(im->get_surface_arrays(i));
		}
		if (r_arrays) {
			*r_arrays = surface_arrays; // The caller primes the stats (with the parts' leaves counted in).
		} else {
			VegetationField3D::prime_mesh_stats(mesh, surface_arrays);
		}
	}
	if (lods && mesh.is_valid()) {
		const Ref<ArrayMesh> shadow = _shadow_texel_mesh(im, mesh);
		if (shadow.is_valid()) {
			mesh->set_shadow_mesh(shadow);
		}
	}
	if (lods && mesh.is_valid()) {
		// The plant's own box. The mesh's holds the vertices that only far levels use as well, where a few pieces stand
		// grown for many: up to eleven times the volume (a dwarf shrub), so its levels were picked as if it were nearer.
		AABB shape;
		bool any = false;
		for (int i = 0; i < im->get_surface_count(); i++) {
			const Array arrays = im->get_surface_arrays(i);
			const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
			const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
			for (const int v : indices) {
				if (any) {
					shape.expand_to(verts[v]);
				} else {
					shape.position = verts[v];
					any = true;
				}
			}
		}
		if (any) {
			mesh->set_meta(SNAME("plant_shape_aabb"), shape); // Kept with the mesh, as the levels' distances below.
			if (card_surfaces.is_empty()) {
				set_card_lod_distances(mesh);
			}
		}
	}
	if (mesh.is_valid() && !card_surfaces.is_empty()) {
		// Kept with the mesh: the world cache stores it, and the renderer has to be told again after a load.
		Array drops;
		drops.resize(mesh->get_surface_count());
		for (const CardSurface &cs : card_surfaces) {
			if (cs.surface < drops.size()) {
				drops[cs.surface] = cs.drops;
			}
		}
		mesh->set_meta(SNAME("card_lod_distances"), drops);
		set_card_lod_distances(mesh);
	}
	for (Builder &b : builders) {
		b = Builder();
	}
	return mesh;
}

// A surface's distance levels that keep each piece's coverage (docs/ideas/forest-followups-dx12-hpg-mlas.md,
// proposal 1). The importer's chain (ImporterMesh::generate_lods, meshoptimizer with "prune") dropped whole pieces
// under the level's error and contracted thin stems towards lines: each is under a pixel where its level comes in,
// but a plant's hundreds of them were its cover. Measured at each level's own switch distance (1 px = its error,
// 4x4 samples, three axes), horsetail stems kept 74% of their cover at the first level and none at the last, fern
// stems 82% down to 5%, bracken stems 88% down to 12%.
// - Stems (the tubes _add_stem() and _add_stem_along() built): rings dropped along the axis where the stem's centre line and radius
//   stay within the level's error (Douglas-Peucker), and five sides become three once the error reaches half the
//   stem's radius (TreeGenerator's rule for wood: at most half the radius). The three-sided stem is widened to the
//   five-sided one's mean width, which for a convex section is its perimeter over pi (Cauchy's formula), so its
//   cover seen from around the stem is the same; its vertices are added to the surface, used by those levels only.
// - Everything else: NVIDIA's feature-preserving edge contraction (HPG 2026, "Real-time Path Tracing of Massive
//   Dynamic Foliage"; ommlod_simplifier.cpp in nvpro-samples/vk_forest_ray_tracing): meshoptimizer runs once to its
//   end, recording every collapse; a first walk of each triangle's collapse chain finds the error at which each
//   connected piece would vanish, and every collapse above 3% of that is undone, so a petal keeps its outline;
//   or the importer's own simplification (meshoptimizer with the normals weighed, copies of a position welded where
//   their normals are within 60 degrees) at the same error without pruning, where that keeps the area with fewer
//   triangles. No level keeps under 95% of a piece's area.
// Levels as the importer cuts them, absolute error in the mesh's units, each kept when it has at most four fifths
// of the triangles of the last.
Dictionary PlantGenerator::_feature_lods(Array &r_arrays, const LocalVector<Builder::Tube> &p_tubes, float p_lean) {
	Dictionary lods;
	const PackedVector3Array verts = r_arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array indices = r_arrays[Mesh::ARRAY_INDEX];
	if (verts.is_empty() || indices.size() < 36 || indices.size() % 3 != 0) {
		return lods;
	}
	const int vcount = verts.size();
	const int full = indices.size() / 3;
	LocalVector<uint8_t> tube_tri;
	tube_tri.resize(full);
	memset(tube_tri.ptr(), 0, full);
	// Only stems whose rings and triangles are still where the builder put them (a preset that edits its builder
	// afterwards leaves them to the edge contraction below).
	LocalVector<Builder::Tube> tubes;
	for (const Builder::Tube &t : p_tubes) {
		const bool intact = t.rings >= 2 && t.sides >= 3 && t.first_vertex + t.rings * t.sides <= vcount && t.index_count == (t.rings - 1) * t.sides * 6 && t.first_index + t.index_count <= indices.size() && indices[t.first_index] == t.first_vertex && indices[t.first_index + t.index_count - 1] == t.first_vertex + (t.rings - 1) * t.sides;
		if (!intact) {
			continue;
		}
		// Nor two on the same triangles: a stem drawn twice would make every level larger than the mesh.
		bool taken = false;
		for (int i = t.first_index / 3; i < (t.first_index + t.index_count) / 3; i++) {
			taken = taken || tube_tri[i];
		}
		if (taken) {
			continue;
		}
		tubes.push_back(t);
		for (int i = t.first_index / 3; i < (t.first_index + t.index_count) / 3; i++) {
			tube_tri[i] = 1;
		}
	}
	const PackedVector2Array uv2s = r_arrays[Mesh::ARRAY_TEX_UV2];
	// The rest, simplified on its own (indices into the whole vertex buffer).
	LocalVector<uint32_t> rest;
	LocalVector<uint32_t> joins; // Its empty triangles: not drawn, but two glumes that meet in one are one piece.
	for (int i = 0; i < full; i++) {
		if (!tube_tri[i]) {
			LocalVector<uint32_t> &to = _empty_triangle(verts.ptr(), uv2s.size() == vcount ? uv2s.ptr() : nullptr, indices[i * 3], indices[i * 3 + 1], indices[i * 3 + 2]) ? joins : rest;
			to.push_back(uint32_t(indices[i * 3 + 0]));
			to.push_back(uint32_t(indices[i * 3 + 1]));
			to.push_back(uint32_t(indices[i * 3 + 2]));
		}
	}
	LocalVector<float> positions;
	positions.resize(vcount * 3);
	for (int v = 0; v < vcount; v++) {
		positions[v * 3 + 0] = float(verts[v].x);
		positions[v * 3 + 1] = float(verts[v].y);
		positions[v * 3 + 2] = float(verts[v].z);
	}
	ommlod_Simplifier simplifier = rest.size() >= 36 ? ommlod_createSimplifier(rest.ptr(), rest.size(), positions.ptr(), vcount, sizeof(float) * 3) : nullptr;
	LocalVector<uint32_t> rest_out;
	rest_out.resize(rest.size());

	// Each stem's rings: centre, frame and radius, as _add_stem() laid them out.
	struct Ring {
		Vector3 c, x, y;
		float r = 0.0f;
		Vector3 posed[LEVEL_POSES]; // The centre in each pose.
	};
	LocalVector<LocalVector<Ring>> rings;
	LocalVector<float> tube_radius;
	rings.resize(tubes.size());
	tube_radius.resize(tubes.size());
	for (uint32_t t = 0; t < tubes.size(); t++) {
		const Builder::Tube &tube = tubes[t];
		rings[t].resize(tube.rings);
		float rmax = 0.0f;
		Vector3 last_x(1, 0, 0), last_y(0, 0, 1);
		for (int k = 0; k < tube.rings; k++) {
			Ring &ring = rings[t][k];
			const int base = tube.first_vertex + k * tube.sides;
			for (int s2 = 0; s2 < tube.sides; s2++) {
				ring.c += verts[base + s2];
			}
			ring.c /= tube.sides;
			const Vector3 d0 = verts[base] - ring.c;
			for (int s2 = 0; s2 < tube.sides; s2++) {
				ring.r += verts[base + s2].distance_to(ring.c) / tube.sides; // A bamboo's groove makes them differ.
			}
			const Vector3 axis = d0.cross(verts[base + 1] - ring.c);
			if (ring.r > 1e-7f && axis.length_squared() > 1e-20f) {
				ring.x = d0.normalized();
				ring.y = axis.normalized().cross(ring.x);
				last_x = ring.x;
				last_y = ring.y;
			} else {
				ring.x = last_x;
				ring.y = last_y;
			}
			for (int pose = 0; pose < LEVEL_POSES; pose++) {
				ring.posed[pose] = uv2s.size() == vcount ? _level_pose(ring.c, uv2s[base], pose, p_lean) : ring.c;
			}
			rmax = MAX(rmax, ring.r);
		}
		tube_radius[t] = rmax;
	}
	// The rings of fewer sides, three or half the stem's, made when a level first needs them.
	const PackedVector3Array normals = r_arrays[Mesh::ARRAY_NORMAL];
	const PackedVector2Array uvs = r_arrays[Mesh::ARRAY_TEX_UV];
	const PackedColorArray colors = r_arrays[Mesh::ARRAY_COLOR];
	PackedVector3Array add_v, add_n;
	PackedVector2Array add_uv, add_uv2;
	PackedColorArray add_c;
	LocalVector<LocalVector<int>> prism;
	prism.resize(tubes.size() * 2);
	auto prism_ring = [&](uint32_t p_t, int p_k, int p_sides) -> int {
		LocalVector<int> &pr = prism[p_t * 2 + (p_sides > 3 ? 1 : 0)];
		if (pr.is_empty()) {
			pr.resize(tubes[p_t].rings);
			for (int &v : pr) {
				v = -1;
			}
		}
		if (pr[p_k] >= 0) {
			return pr[p_k];
		}
		const Builder::Tube &tube = tubes[p_t];
		const Ring &ring = rings[p_t][p_k];
		const int src = tube.first_vertex + p_k * tube.sides;
		// Equal perimeters: n r sin(pi/n) = m R sin(pi/m).
		const float n = float(tube.sides);
		const float m = float(p_sides);
		const float grow = n * Math::sin(Math::PI / n) / (m * Math::sin(Math::PI / m));
		pr[p_k] = vcount + add_v.size();
		for (int s2 = 0; s2 < p_sides; s2++) {
			const float a = s2 * Math::TAU / m;
			const int near = src + int(Math::round(s2 * n / m)) % tube.sides; // Its tone from the vertex it stands nearest.
			const Vector3 dir = ring.x * Math::cos(a) + ring.y * Math::sin(a);
			add_v.push_back(ring.c + dir * ring.r * grow);
			add_n.push_back(dir.length_squared() > 0.0f ? dir.normalized() : (normals.size() > src ? normals[src] : Vector3(0, 1, 0)));
			add_uv.push_back(Vector2(float(s2) / m, uvs.size() > src ? uvs[src].y : 0.0f));
			add_uv2.push_back(uv2s.size() > near ? uv2s[near] : Vector2());
			add_c.push_back(colors.size() > near ? colors[near] : Color(1, 1, 1));
		}
		return pr[p_k];
	};
	// Rings kept within p_error: the stem's centre line and radius by Douglas-Peucker.
	auto keep_rings = [&](uint32_t p_t, float p_error, LocalVector<int> &r_keep) {
		const LocalVector<Ring> &rs = rings[p_t];
		const int n = rs.size();
		LocalVector<uint8_t> keep;
		keep.resize(n);
		memset(keep.ptr(), 0, n);
		keep[0] = 1;
		keep[n - 1] = 1;
		LocalVector<Vector2i> stack;
		stack.push_back(Vector2i(0, n - 1));
		while (!stack.is_empty()) {
			const Vector2i span = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			float worst = -1.0f;
			int at = -1;
			for (int k = span.x + 1; k < span.y; k++) {
				const float t = float(k - span.x) / float(span.y - span.x);
				float bow = 0.0f;
				for (int pose = 0; pose < LEVEL_POSES; pose++) {
					const Vector3 &c = rs[k].posed[pose];
					bow = MAX(bow, float(c.distance_to(Geometry3D::get_closest_point_to_segment(c, rs[span.x].posed[pose], rs[span.y].posed[pose]))));
				}
				const float d = bow + Math::abs(rs[k].r - Math::lerp(rs[span.x].r, rs[span.y].r, t));
				if (d > worst) {
					worst = d;
					at = k;
				}
			}
			if (at >= 0 && worst > p_error) {
				keep[at] = 1;
				stack.push_back(Vector2i(span.x, at));
				stack.push_back(Vector2i(at, span.y));
			}
		}
		r_keep.clear();
		for (int k = 0; k < n; k++) {
			if (keep[k]) {
				r_keep.push_back(k);
			}
		}
	};

	AABB box;
	box.position = verts[0];
	for (const Vector3 &v : verts) {
		box.expand_to(v);
	}
	const float max_error = box.get_longest_axis_size(); // The importer's max_mesh_error 1 of its scale.
	int last = _without_empty_triangles(verts, uv2s, indices).size() / 3; // What generate() keeps of the surface.
	LocalVector<int> keep;
	auto area_of = [&](const uint32_t *p_idx, size_t p_count) {
		float area = 0.0f;
		for (size_t i = 0; i + 2 < p_count; i += 3) {
			area += 0.5f * (verts[p_idx[i + 1]] - verts[p_idx[i]]).cross(verts[p_idx[i + 2]] - verts[p_idx[i]]).length();
		}
		return area;
	};
	// For meshoptimizer the rest's copies of a position welded where their normals are within 60 degrees, as the
	// importer does before it simplifies (ImporterMesh::generate_lods): split copies are seams it will not move.
	LocalVector<uint32_t> rest_welded;
	LocalVector<float> welded_normals;
	LocalVector<uint32_t> weld; // Each vertex's own welded copy.
	{
		const PackedVector3Array nrm = r_arrays[Mesh::ARRAY_NORMAL];
		const float merge = Math::cos(Math::deg_to_rad(60.0f));
		HashMap<Vector3, LocalVector<int>> at;
		weld.resize(vcount);
		for (int v = 0; v < vcount; v++) {
			weld[v] = uint32_t(v);
			LocalVector<int> &same = at[verts[v]];
			for (int o : same) {
				if (nrm.size() != vcount || nrm[o].dot(nrm[v]) > merge) {
					weld[v] = uint32_t(o);
					break;
				}
			}
			if (weld[v] == uint32_t(v)) {
				same.push_back(v);
			}
		}
		rest_welded.resize(rest.size());
		for (uint32_t i = 0; i < rest.size(); i++) {
			rest_welded[i] = weld[rest[i]];
		}
		// The welded copies' mean normal, weighted as the importer weighs it (1 per component).
		welded_normals.resize(vcount * 3);
		memset(welded_normals.ptr(), 0, sizeof(float) * vcount * 3);
		if (nrm.size() == vcount) {
			for (int v = 0; v < vcount; v++) {
				welded_normals[weld[v] * 3 + 0] += nrm[v].x;
				welded_normals[weld[v] * 3 + 1] += nrm[v].y;
				welded_normals[weld[v] * 3 + 2] += nrm[v].z;
			}
			for (int v = 0; v < vcount; v++) {
				const Vector3 n(welded_normals[v * 3 + 0], welded_normals[v * 3 + 1], welded_normals[v * 3 + 2]);
				const Vector3 u = n.length_squared() > 0.0f ? n.normalized() : Vector3();
				welded_normals[v * 3 + 0] = u.x;
				welded_normals[v * 3 + 1] = u.y;
				welded_normals[v * 3 + 2] = u.z;
			}
		}
	}
	// Pieces the rest is made of (petals, spikelets, a few leaves), welded copies together. Edge contraction stalls on them:
	// a hair-grass's 5,000 spikelets kept all 39,984 triangles at any distance. Each becomes one triangle of the same shown
	// area once the outline moves by less than the level's error (_card_triangle()); and of those no longer than the error, a
	// share stays, grown to hold the area of all of them (stochastic simplification of aggregate detail, Cook et al. 2007):
	// what is grown is then about a pixel, and a piece longer than that is never dropped.
	struct Piece {
		LocalVector<int> tris; // First index of each in rest, then the stems'.
		LocalVector<int> verts;
		int one = -1; // Its triangle's first vertex in one_piece, below.
		int first = -1; // And in the surface, once a level uses it.
		float error = 0.0f;
		float size = 0.0f;
		float area = 0.0f;
		float rank = 0.0f;
	};
	LocalVector<Piece> pieces;
	LocalVector<int> piece_of; // Per vertex.
	uint32_t tube_pieces = 0; // The first stem's.
	CardSurface::Added one_piece;
	if (normals.size() == vcount && uvs.size() == vcount && uv2s.size() == vcount && colors.size() == vcount) {
		LocalVector<int> parent;
		parent.resize(vcount);
		for (int v = 0; v < vcount; v++) {
			parent[v] = v;
		}
		auto find = [&](int x) {
			while (parent[x] != x) {
				parent[x] = parent[parent[x]];
				x = parent[x];
			}
			return x;
		};
		for (uint32_t i = 0; i < rest.size(); i += 3) {
			const int a = find(rest_welded[i]);
			parent[find(rest_welded[i + 1])] = a;
			parent[find(rest_welded[i + 2])] = a;
		}
		for (uint32_t i = 0; i < rest.size(); i++) {
			parent[find(rest[i])] = find(rest_welded[i]);
		}
		for (uint32_t i = 0; i < joins.size(); i += 3) {
			const int a = find(weld[joins[i]]);
			for (uint32_t k = i; k < i + 3; k++) {
				parent[find(weld[joins[k]])] = a;
				parent[find(joins[k])] = a;
			}
		}
		piece_of.resize(vcount);
		for (int &p : piece_of) {
			p = -1;
		}
		LocalVector<uint8_t> seen;
		seen.resize(vcount);
		memset(seen.ptr(), 0, vcount);
		HashMap<int, int> piece_of_root;
		for (uint32_t i = 0; i < rest.size(); i++) {
			const int v = rest[i];
			const int root = find(v);
			int *p = piece_of_root.getptr(root);
			if (!p) {
				piece_of_root.insert(root, pieces.size());
				pieces.push_back(Piece());
				p = piece_of_root.getptr(root);
			}
			if (!seen[v]) {
				seen[v] = 1;
				piece_of[v] = *p;
				pieces[*p].verts.push_back(v);
			}
			piece_of[rest_welded[i]] = *p; // Maybe a stem's vertex, which the simplified triangles then use.
			if (i % 3 == 0) {
				pieces[*p].tris.push_back(i);
			}
		}
		Builder source;
		source.lean = p_lean;
		source.verts = verts;
		source.normals = normals;
		source.uvs = uvs;
		source.uv2s = uv2s;
		source.colors = colors;
		source.indices.resize(rest.size());
		memcpy(source.indices.ptrw(), rest.ptr(), sizeof(int32_t) * rest.size());
		// The stems too: a twig no thicker than the error needs no three sides.
		tube_pieces = pieces.size();
		for (const Builder::Tube &tube : tubes) {
			Piece piece;
			for (int v = 0; v < tube.rings * tube.sides; v++) {
				piece.verts.push_back(tube.first_vertex + v);
			}
			for (int i = 0; i < tube.index_count; i += 3) {
				piece.tris.push_back(source.indices.size() + i);
			}
			source.indices.append_array(indices.slice(tube.first_index, tube.first_index + tube.index_count));
			pieces.push_back(piece);
		}
		for (uint32_t p = 0; p < pieces.size(); p++) {
			Piece &piece = pieces[p];
			piece.rank = Math::fmod(0.5f + float(p) * 0.6180339887f, 1.0f);
			int base = piece.verts[0]; // An end of its length: the vertex farthest from the first.
			for (int v : piece.verts) {
				if (verts[v].distance_squared_to(verts[piece.verts[0]]) > verts[base].distance_squared_to(verts[piece.verts[0]])) {
					base = v;
				}
			}
			const int at = one_piece.source.size();
			if (!_card_triangle(source, piece.tris, piece.verts, base, 1e20f, Math::fmod(0.5f + float(p) * 0.7548776662f, 1.0f), one_piece, piece.error)) {
				continue;
			}
			piece.one = at;
			const Vector3 *o = one_piece.verts.ptr() + at;
			piece.size = MAX(o[0].distance_to(o[1]), MAX(o[1].distance_to(o[2]), o[2].distance_to(o[0])));
			piece.area = 0.5f * (o[1] - o[0]).cross(o[2] - o[0]).length();
			if (piece.tris.size() == 1) {
				piece.error = 0.0f;
			}
		}
	}
	// The rest's triangles in the last level, piece by piece: each keeps the fewest any of the simplifications below left it
	// with its area. One area for the whole rest let its worst piece hold back all the others. Where the whole keeps its
	// area with fewer triangles still, it is taken whole.
	const float rest_area = area_of(rest.ptr(), rest.size());
	LocalVector<LocalVector<int>> piece_level;
	LocalVector<float> piece_area;
	piece_level.resize(MAX(pieces.size(), 1u));
	piece_area.resize(piece_level.size());
	auto piece_at = [&](uint32_t p_vertex) {
		return pieces.is_empty() ? 0 : piece_of[p_vertex];
	};
	LocalVector<int> offered;
	LocalVector<float> offered_area;
	auto offer = [&](const uint32_t *p_idx, size_t p_count, float p_most_area) {
		offered.resize(piece_level.size());
		offered_area.resize(piece_level.size());
		for (uint32_t p = 0; p < offered.size(); p++) {
			offered[p] = 0;
			offered_area[p] = 0.0f;
		}
		for (size_t i = 0; i + 2 < p_count; i += 3) {
			const int p = piece_at(p_idx[i]);
			offered[p] += 3;
			offered_area[p] += area_of(p_idx + i, 3);
		}
		int kept = 0;
		float area = 0.0f;
		for (uint32_t p = 0; p < offered.size(); p++) {
			kept += piece_level[p].size();
			area += offered_area[p];
		}
		const bool whole = p_count >= 3 && int(p_count) < kept && area >= 0.95f * rest_area && area <= p_most_area * rest_area;
		for (uint32_t p = 0; p < offered.size(); p++) {
			const bool taken = whole || (offered[p] > 0 && offered[p] < int(piece_level[p].size()) && offered_area[p] >= 0.95f * piece_area[p] && offered_area[p] <= p_most_area * piece_area[p]);
			offered[p] = taken ? 1 : 0;
			if (taken) {
				piece_level[p].clear();
			}
		}
		for (size_t i = 0; i + 2 < p_count; i += 3) {
			const int p = piece_at(p_idx[i]);
			if (offered[p]) {
				for (int k = 0; k < 3; k++) {
					piece_level[p].push_back(int(p_idx[i + k]));
				}
			}
		}
	};
	for (float &area : piece_area) {
		area = 0.0f;
	}
	for (uint32_t i = 0; i < rest.size(); i += 3) {
		const int p = piece_at(rest[i]);
		piece_area[p] += area_of(rest.ptr() + i, 3);
		for (int k = 0; k < 3; k++) {
			piece_level[p].push_back(int(rest[i + k]));
		}
	}
	for (float error = max_error / 8192.0f; error <= max_error; error *= 1.25f) {
		PackedInt32Array level;
		if (rest.size() >= 36) {
			// No level may take area away: a piece that would keep under 95% of its area stays at its last level that kept it.
			// NVIDIA's contraction lost area on heather and wild carrot petals (78% and 81% at a few hundredths of a
			// millimetre), where the importer's simplification at the same absolute error (no pruning) kept it, so each piece
			// takes whichever keeps its area with fewer triangles.
			if (simplifier) {
				offer(rest_out.ptr(), ommlod_simplify(rest_out.ptr(), nullptr, simplifier, rest.ptr(), rest.size(), nullptr, error) * 3, 1e20f);
			}
			if (SurfaceTool::simplify_with_attrib_func) {
				// With the outline's vertices held, then with those free to go as well: the error counts how far an outline
				// moves too. With them held a dead leaf's lobes kept 15 triangles from 1 mm of error until 16 mm made it one.
				for (int held = 1; held >= 0; held--) {
					float got = 0.0f;
					const float weights[3] = { 1.0f, 1.0f, 1.0f };
					const size_t n = SurfaceTool::simplify_with_attrib_func(rest_out.ptr(), rest_welded.ptr(), rest_welded.size(), positions.ptr(), vcount, sizeof(float) * 3, welded_normals.ptr(), sizeof(float) * 3, weights, 3, nullptr, 0, error, SurfaceTool::SIMPLIFY_SPARSE | SurfaceTool::SIMPLIFY_ERROR_ABSOLUTE | (held ? SurfaceTool::SIMPLIFY_LOCK_BORDER : 0), &got);
					offer(rest_out.ptr(), n, held ? 1e20f : 1.05f);
				}
			}
		}
		// The pieces that are one triangle at this error, and the share of them that stays.
		uint32_t small = 0;
		float size2 = 0.0f;
		for (const Piece &p : pieces) {
			if (p.one >= 0 && p.error <= error) {
				if (p.size <= error) {
					small++;
					size2 += p.size * p.size;
				}
			}
		}
		const float share = small >= 24 ? CLAMP(size2 / float(small) / (error * error), 8.0f / float(small), 1.0f) : 1.0f;
		LocalVector<int> stay;
		float all_area = 0.0f, stay_area = 0.0f;
		for (uint32_t p = 0; p < pieces.size(); p++) {
			if (pieces[p].one >= 0 && pieces[p].error <= error) {
				if (pieces[p].size > error) {
					stay.push_back(p);
					continue;
				}
				all_area += pieces[p].area;
				if (pieces[p].rank < share) {
					stay.push_back(p);
					stay_area += pieces[p].area;
				}
			}
		}
		for (uint32_t p = 0; p < piece_level.size(); p++) {
			if (p < pieces.size() && pieces[p].one >= 0 && pieces[p].error <= error) {
				continue; // One triangle, or gone.
			}
			const int at = level.size();
			level.resize(at + piece_level[p].size());
			memcpy(level.ptrw() + at, piece_level[p].ptr(), sizeof(int32_t) * piece_level[p].size());
		}
		for (uint32_t t = 0; t < tubes.size(); t++) {
			if (!pieces.is_empty() && pieces[tube_pieces + t].one >= 0 && pieces[tube_pieces + t].error <= error) {
				continue; // One triangle, or gone.
			}
			const Builder::Tube &tube = tubes[t];
			keep_rings(t, 0.5f * error, keep);
			// Three sides once the error reaches half the radius, half the sides (a bamboo culm's 14 or 12) once it reaches
			// how far the flats of so many lie inside the round.
			const int half = tube.sides / 2;
			int sides = tube.sides;
			if (error >= 0.5f * tube_radius[t] && tube.sides > 3) {
				sides = 3;
			} else if (half > 3 && error >= tube_radius[t] * (1.0f - Math::cos(float(Math::PI) / float(half)))) {
				sides = half;
			}
			const bool fewer = sides != tube.sides;
			if (!fewer && int(keep.size()) == tube.rings) {
				const int at = level.size();
				level.resize(at + tube.index_count);
				memcpy(level.ptrw() + at, indices.ptr() + tube.first_index, sizeof(int32_t) * tube.index_count);
				continue;
			}
			for (uint32_t k = 0; k + 1 < keep.size(); k++) {
				const int b0 = fewer ? prism_ring(t, keep[k], sides) : tube.first_vertex + keep[k] * tube.sides;
				const int b1 = fewer ? prism_ring(t, keep[k + 1], sides) : tube.first_vertex + keep[k + 1] * tube.sides;
				for (int s2 = 0; s2 < sides; s2++) {
					const int a0 = b0 + s2, c0 = b0 + (s2 + 1) % sides;
					const int a1 = b1 + s2, c1 = b1 + (s2 + 1) % sides;
					// generate()'s winding (the builders' triangles flipped for Godot's clockwise front faces).
					level.append_array(PackedInt32Array({ a0, a1, c0, c0, a1, c1 }));
				}
			}
		}
		const int tris = level.size() / 3 + stay.size();
		if (tris * 5 <= last * 4) {
			const float grow_small = stay_area > 0.0f ? Math::sqrt(all_area / stay_area) : 1.0f;
			for (int p : stay) {
				Piece &piece = pieces[p];
				const float grow = piece.size > error ? 1.0f : grow_small;
				const bool shared = grow < 1.0001f; // At its own size: one set of vertices for all such levels.
				if (shared && piece.first >= 0) {
					level.append_array(PackedInt32Array({ piece.first, piece.first + 1, piece.first + 2 }));
					continue;
				}
				const int first = vcount + add_v.size();
				const Vector3 middle = (one_piece.verts[piece.one] + one_piece.verts[piece.one + 1] + one_piece.verts[piece.one + 2]) / 3.0f;
				for (int k = piece.one; k < piece.one + 3; k++) {
					add_v.push_back(middle + (one_piece.verts[k] - middle) * grow);
					add_n.push_back(one_piece.normals[k]);
					add_uv.push_back(one_piece.uvs[k]);
					add_uv2.push_back(one_piece.uv2s[k]);
					add_c.push_back(one_piece.colors[k]);
				}
				level.append_array(PackedInt32Array({ first, first + 1, first + 2 }));
				if (shared) {
					piece.first = first;
				}
			}
			lods[error] = level;
			last = tris;
		}
		if (tris <= 4) {
			break;
		}
	}
	if (simplifier) {
		ommlod_destroySimplifier(simplifier);
	}
	if (!add_v.is_empty()) {
		PackedVector3Array v2 = verts;
		v2.append_array(add_v);
		r_arrays[Mesh::ARRAY_VERTEX] = v2;
		PackedVector3Array n2 = normals;
		n2.append_array(add_n);
		r_arrays[Mesh::ARRAY_NORMAL] = n2;
		if (!uvs.is_empty()) {
			PackedVector2Array u2 = uvs;
			u2.append_array(add_uv);
			r_arrays[Mesh::ARRAY_TEX_UV] = u2;
		}
		if (!uv2s.is_empty()) {
			PackedVector2Array w2 = uv2s;
			w2.append_array(add_uv2);
			r_arrays[Mesh::ARRAY_TEX_UV2] = w2;
		}
		if (!colors.is_empty()) {
			PackedColorArray c2 = colors;
			c2.append_array(add_c);
			r_arrays[Mesh::ARRAY_COLOR] = c2;
		}
		PackedFloat32Array custom = r_arrays[Mesh::ARRAY_CUSTOM0];
		if (custom.size() == vcount * 4) {
			custom.resize((vcount + add_v.size()) * 4); // Not a card (w 0).
			memset(custom.ptrw() + vcount * 4, 0, sizeof(float) * add_v.size() * 4);
			r_arrays[Mesh::ARRAY_CUSTOM0] = custom;
		}
	}
	return lods;
}

// The plant's stand-in for wide secondary rays (docs/ideas/plant-ray-proxies.md): static, made once, shared by every
// instance. Leaf cards (the surfaces _card_lods() ranked) keep the quarter ranked first, each grown about its pivot so
// together they cover the area all the cards did (stochastic simplification of aggregate detail, Cook et al. 2007; the
// plant shader's own card reduction, which keeps a quarter where a card spans a pixel), on their coarsest LOD that still
// holds every one of them. Other surfaces take their coarsest LOD whose error is within the largest card and which
// keeps their area to 5%. That card
// length is the detail the stand-in leaves out (r_feature_size): the ray tracer uses it only where rays cannot resolve
// a leaf. No cards: no stand-in (the plant's few big leaves are its shape).
Ref<ArrayMesh> PlantGenerator::_ray_proxy(const Ref<ImporterMesh> &p_mesh, float &r_feature_size) {
	constexpr float KEEP = 0.25f;
	const float grow = 1.0f / Math::sqrt(KEEP);
	r_feature_size = 0.0f;
	const int surfaces = p_mesh->get_surface_count();
	for (int i = 0; i < surfaces; i++) {
		const Array arrays = p_mesh->get_surface_arrays(i);
		const PackedFloat32Array custom = arrays[Mesh::ARRAY_CUSTOM0];
		for (int v = 0; v + 3 < custom.size(); v += 4) {
			if (custom[v + 3] >= 1.0f) {
				r_feature_size = MAX(r_feature_size, Math::floor(custom[v + 3]) * 0.001f);
			}
		}
	}
	if (r_feature_size <= 0.0f) {
		return Ref<ArrayMesh>();
	}
	Ref<ArrayMesh> proxy;
	proxy.instantiate();
	auto area_of = [](const PackedVector3Array &p_verts, const PackedInt32Array &p_indices) {
		float area = 0.0f;
		for (int t = 0; t + 2 < p_indices.size(); t += 3) {
			area += 0.5f * (p_verts[p_indices[t + 1]] - p_verts[p_indices[t]]).cross(p_verts[p_indices[t + 2]] - p_verts[p_indices[t]]).length();
		}
		return area;
	};
	for (int i = 0; i < surfaces; i++) {
		Array arrays = p_mesh->get_surface_arrays(i);
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		const int nv = verts.size();
		PackedFloat32Array custom = arrays[Mesh::ARRAY_CUSTOM0];
		const bool cards = custom.size() == nv * 4 && nv > 0;
		const PackedInt32Array full = arrays[Mesh::ARRAY_INDEX];
		auto kept = [&](int p_vertex) {
			return custom[p_vertex * 4 + 3] >= 1.0f && Math::fmod(custom[p_vertex * 4 + 3], 1.0f) < KEEP;
		};
		PackedInt32Array chosen = full;
		float grow_cards = grow;
		if (cards) {
			// The cards to keep, by their pivot vertex position (each card's vertices share it).
			HashSet<Vector3> wanted;
			for (int t = 0; t < full.size(); t++) {
				if (kept(full[t])) {
					wanted.insert(Vector3(custom[full[t] * 4], custom[full[t] * 4 + 1], custom[full[t] * 4 + 2]));
				}
			}
			for (int l = 0; l < p_mesh->get_surface_lod_count(i); l++) {
				const PackedInt32Array lod = p_mesh->get_surface_lod_indices(i, l);
				HashSet<Vector3> found;
				for (int t = 0; t < lod.size(); t++) {
					if (kept(lod[t])) {
						found.insert(Vector3(custom[lod[t] * 4], custom[lod[t] * 4 + 1], custom[lod[t] * 4 + 2]));
					}
				}
				if (found.size() == wanted.size() && lod.size() < chosen.size()) {
					chosen = lod;
				}
			}
			PackedInt32Array survivors;
			for (int t = 0; t + 2 < chosen.size(); t += 3) {
				if (kept(chosen[t]) && kept(chosen[t + 1]) && kept(chosen[t + 2])) {
					survivors.push_back(chosen[t]);
					survivors.push_back(chosen[t + 1]);
					survivors.push_back(chosen[t + 2]);
				}
			}
			// The survivors' growth, so the kept cards cover the area all of them did (Cook et al. 2007 scale by the
			// share kept, 1 / sqrt(1/4) in expectation; here the exact ratio, since a plant with a few dozen cards of
			// very different sizes drifts far from the expectation).
			const float kept_area = area_of(verts, survivors);
			if (kept_area > 0.0f) {
				grow_cards = Math::sqrt(area_of(verts, full) / kept_area);
			}
			chosen = survivors;
		} else {
			// The coarsest LOD within the largest card that still keeps the surface's area to 5%: meshoptimizer collapses
			// whole twigs narrower than its error, and a stand-in that loses them leaks the light they block.
			const float full_area = area_of(verts, full);
			for (int l = 0; l < p_mesh->get_surface_lod_count(i); l++) {
				const PackedInt32Array lod = p_mesh->get_surface_lod_indices(i, l);
				if (p_mesh->get_surface_lod_size(i, l) <= r_feature_size && lod.size() < chosen.size() && lod.size() >= 3 && area_of(verts, lod) >= 0.95f * full_area) {
					chosen = lod;
				}
			}
		}
		if (chosen.size() < 3) {
			continue;
		}
		// Compact to the vertices the kept triangles use.
		LocalVector<int> remap;
		remap.resize(nv);
		for (int v = 0; v < nv; v++) {
			remap[v] = -1;
		}
		LocalVector<int> order;
		PackedInt32Array indices;
		indices.resize(chosen.size());
		for (int t = 0; t < chosen.size(); t++) {
			const int v = chosen[t];
			if (remap[v] < 0) {
				remap[v] = order.size();
				order.push_back(v);
			}
			indices.set(t, remap[v]);
		}
		const int nk = order.size();
		Array out;
		out.resize(Mesh::ARRAY_MAX);
		for (int a = 0; a < Mesh::ARRAY_MAX; a++) {
			const Variant &src = arrays[a];
			switch (src.get_type()) {
				case Variant::PACKED_VECTOR3_ARRAY: {
					const PackedVector3Array in = src;
					PackedVector3Array o;
					o.resize(nk);
					for (int k = 0; k < nk; k++) {
						o.set(k, in[order[k]]);
					}
					out[a] = o;
				} break;
				case Variant::PACKED_VECTOR2_ARRAY: {
					const PackedVector2Array in = src;
					PackedVector2Array o;
					o.resize(nk);
					for (int k = 0; k < nk; k++) {
						o.set(k, in[order[k]]);
					}
					out[a] = o;
				} break;
				case Variant::PACKED_COLOR_ARRAY: {
					const PackedColorArray in = src;
					PackedColorArray o;
					o.resize(nk);
					for (int k = 0; k < nk; k++) {
						o.set(k, in[order[k]]);
					}
					out[a] = o;
				} break;
				case Variant::PACKED_FLOAT32_ARRAY: {
					const PackedFloat32Array in = src;
					const int stride = in.size() / MAX(nv, 1);
					PackedFloat32Array o;
					o.resize(nk * stride);
					for (int k = 0; k < nk; k++) {
						for (int c = 0; c < stride; c++) {
							o.set(k * stride + c, in[order[k] * stride + c]);
						}
					}
					out[a] = o;
				} break;
				default:
					break; // Indices below; no bones or blend shapes on plants.
			}
		}
		if (cards) {
			// Survivors grown about their pivots; the card ranks cleared, so the plant shader never shrinks them again.
			PackedVector3Array pv = out[Mesh::ARRAY_VERTEX];
			PackedFloat32Array pc = out[Mesh::ARRAY_CUSTOM0];
			for (int k = 0; k < nk; k++) {
				const Vector3 pivot(pc[k * 4], pc[k * 4 + 1], pc[k * 4 + 2]);
				pv.set(k, pivot + (pv[k] - pivot) * grow_cards);
				pc.set(k * 4 + 3, 0.0f);
			}
			out[Mesh::ARRAY_VERTEX] = pv;
			out[Mesh::ARRAY_CUSTOM0] = pc;
		}
		out[Mesh::ARRAY_INDEX] = indices;
		const uint64_t flags = cards ? uint64_t(Mesh::ARRAY_CUSTOM_RGBA_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT : 0;
		proxy->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, out, TypedArray<Array>(), Dictionary(), flags);
		proxy->surface_set_material(proxy->get_surface_count() - 1, p_mesh->get_surface_material(i));
		proxy->surface_set_name(proxy->get_surface_count() - 1, p_mesh->get_surface_name(i));
	}
	return proxy->get_surface_count() > 0 ? proxy : Ref<ArrayMesh>();
}

// The plant with its instanced parts (part_protos): each prototype assembled as a mesh of its own with the plant's leaf
// material (a copy on the PLANT_PARTS shader variant, which reads the plant's frame and custom from the assembly uniforms), placed by
// a MultiMesh of its records in the plant's space, as the mesh's parts (ArrayMesh.parts). The field's stats count the parts' leaves as
// the plant's own: they are what the plant draws.
Ref<ArrayMesh> PlantGenerator::_assemble_with_parts() {
	LocalVector<PartProto> protos;
	protos = part_protos;
	part_protos.clear();
	const float height_keep = plant_height;
	TypedArray<Array> arrays;
	Ref<ArrayMesh> mesh = _assemble_mesh(&arrays);
	if (mesh.is_null()) {
		return mesh;
	}
	int leaf_si = -1;
	for (int i = 0; i < mesh->get_surface_count(); i++) {
		if (mesh->surface_get_name(i) == "leaf") {
			leaf_si = i;
		}
	}
	const Ref<ShaderMaterial> leaf_mat = leaf_si >= 0 ? Ref<ShaderMaterial>(mesh->surface_get_material(leaf_si)) : Ref<ShaderMaterial>();
	PackedVector3Array mv, mn;
	PackedVector2Array muv, muv2;
	PackedColorArray mc;
	PackedInt32Array mi;
	if (leaf_si >= 0 && leaf_si < arrays.size()) {
		const Array a = arrays[leaf_si];
		mv = a[Mesh::ARRAY_VERTEX];
		mn = a[Mesh::ARRAY_NORMAL];
		muv = a[Mesh::ARRAY_TEX_UV];
		muv2 = a[Mesh::ARRAY_TEX_UV2];
		mc = a[Mesh::ARRAY_COLOR];
		mi = a[Mesh::ARRAY_INDEX];
	}
	TypedArray<MultiMesh> parts;
	for (PartProto &pp : protos) {
		if (pp.xforms.is_empty()) {
			continue;
		}
		for (Builder &b : builders) {
			b = Builder();
		}
		builders[SURFACE_LEAF] = pp.leaves;
		plant_height = height_keep;
		TypedArray<Array> pa;
		Ref<ArrayMesh> pm = _assemble_mesh(&pa);
		if (pm.is_null() || pm->get_surface_count() == 0 || pa.is_empty()) {
			continue;
		}
		const Ref<ShaderMaterial> own = pm->surface_get_material(0);
		Ref<ShaderMaterial> pmat = leaf_mat.is_valid() ? Ref<ShaderMaterial>(leaf_mat->duplicate()) : (own.is_valid() ? Ref<ShaderMaterial>(own->duplicate()) : Ref<ShaderMaterial>());
		if (pmat.is_valid()) {
			pmat->set_shader(_plant_shader(false, true));
			pm->surface_set_material(0, pmat);
		}
		const Array a = pa[0];
		const PackedVector3Array pv = a[Mesh::ARRAY_VERTEX];
		const PackedVector3Array pn = a[Mesh::ARRAY_NORMAL];
		const PackedVector2Array puv = a[Mesh::ARRAY_TEX_UV];
		const PackedVector2Array puv2 = a[Mesh::ARRAY_TEX_UV2];
		const PackedColorArray pc = a[Mesh::ARRAY_COLOR];
		const PackedInt32Array pi = a[Mesh::ARRAY_INDEX];
		// Its longest leaf card, and whether all of it turns about the plant's foot (uv2 1, 0): get_part_lean().
		bool whole = !pp.customs.is_empty();
		for (const Vector2 &w : puv2) {
			whole = whole && w.x == 1.0f && w.y == 0.0f;
		}
		if (whole && puv2.size() == pv.size()) {
			const PackedFloat32Array cards = a[Mesh::ARRAY_CUSTOM0].get_type() == Variant::PACKED_FLOAT32_ARRAY ? PackedFloat32Array(a[Mesh::ARRAY_CUSTOM0]) : PackedFloat32Array();
			float card = 0.0f;
			for (int v = 3; v < cards.size(); v += 4) {
				card = MAX(card, Math::floor(cards[v]) * 0.001f);
			}
			pm->set_meta(SNAME("plant_lean_card"), card);
		}
		LocalVector<Transform3D> placed;
		placed.resize(pp.xforms.size());
		for (uint32_t r = 0; r < pp.xforms.size(); r++) {
			Transform3D t = pp.xforms[r];
			t.origin *= size; // The prototype was assembled at the plant's size, as the plant.
			placed[r] = t;
			if (leaf_si < 0) {
				continue;
			}
			const int first = mv.size();
			for (int v = 0; v < pv.size(); v++) {
				mv.push_back(t.xform(pv[v]));
				mn.push_back(t.basis.xform(pn[v]));
			}
			muv.append_array(puv);
			const float wind = r < pp.customs.size() ? pp.customs[r].r : 1.0f;
			for (const Vector2 &w : puv2) {
				muv2.push_back(Vector2(w.x * wind, w.y));
			}
			mc.append_array(pc);
			for (int q = 0; q < pi.size(); q++) {
				mi.push_back(pi[q] + first);
			}
		}
		// One buffer (kept by a headless server too), traced as one merged structure every culm of the variant shares.
		const Ref<MultiMesh> mm = PlantParts::make_part(pm, placed, &pp.customs);
		if (mm.is_null()) {
			continue;
		}
		parts.push_back(mm);
	}
	plant_height = height_keep;
	for (Builder &b : builders) {
		b = Builder();
	}
	if (!parts.is_empty()) {
		mesh->set_parts(parts);
		// Its bounds hold the parts (culling, the crown and the canopy maps read them).
		AABB box = mesh->get_aabb();
		for (int v = 0; v < mv.size(); v++) {
			box.expand_to(mv[v]);
		}
		mesh->set_custom_aabb(box);
	}
	PlantGenerator::prime_sway(mesh, &arrays); // Its own surfaces, before the parts join them below.
	_mark_one_organ(mesh, arrays);
	if (leaf_si >= 0 && leaf_si < arrays.size()) {
		Array merged;
		merged.resize(Mesh::ARRAY_MAX);
		merged[Mesh::ARRAY_VERTEX] = mv;
		merged[Mesh::ARRAY_NORMAL] = mn;
		merged[Mesh::ARRAY_TEX_UV] = muv;
		merged[Mesh::ARRAY_TEX_UV2] = muv2;
		merged[Mesh::ARRAY_COLOR] = mc;
		merged[Mesh::ARRAY_INDEX] = mi;
		arrays[leaf_si] = merged;
	}
	VegetationField3D::prime_mesh_stats(mesh, arrays);
	return mesh;
}

// A plant whose every vertex, its parts' too, turns about its own foot (uv2.y 0) sways as one: its state holds the whole
// sway (the shader's one_organ), and its parts can be posed without their vertices (get_part_lean()).
void PlantGenerator::_mark_one_organ(const Ref<ArrayMesh> &p_mesh, const TypedArray<Array> &p_arrays) {
	const TypedArray<MultiMesh> parts = p_mesh->get_parts();
	if (parts.is_empty()) {
		return;
	}
	const AABB box = p_mesh->get_aabb();
	const Vector3 far = box.position.abs().max(box.get_end().abs());
	bool one = Vector2(far.x, far.z).length() <= plant_height;
	LocalVector<Ref<ShaderMaterial>> materials;
	for (int i = 0; one && i < p_arrays.size(); i++) {
		const Array a = p_arrays[i];
		const PackedVector2Array uv2 = a[Mesh::ARRAY_TEX_UV2];
		for (const Vector2 &w : uv2) {
			one = one && w.y == 0.0f;
		}
		materials.push_back(p_mesh->surface_get_material(i));
	}
	for (int i = 0; one && i < parts.size(); i++) {
		const Ref<Mesh> pm = Ref<MultiMesh>(parts[i])->get_mesh();
		one = pm->has_meta(SNAME("plant_lean_card"));
		materials.push_back(pm->surface_get_material(0));
	}
	for (uint32_t i = 0; one && i < materials.size(); i++) {
		if (materials[i].is_valid()) {
			materials[i]->set_shader_parameter("one_organ", true);
		}
	}
}

// The longest leaf card of a part that leans with its plant (RenderingServer.mesh_set_part_lean()); negative: not one.
float PlantGenerator::get_part_lean(const Ref<Mesh> &p_part) {
	if (p_part.is_null() || p_part->get_surface_count() != 1 || !p_part->has_meta(SNAME("plant_lean_card"))) {
		return -1.0f;
	}
	const Ref<ShaderMaterial> material = p_part->surface_get_material(0);
	if (material.is_null() || !bool(material->get_shader_parameter("one_organ"))) {
		return -1.0f;
	}
	return p_part->get_meta(SNAME("plant_lean_card"));
}

// A plant mesh with its instanced parts (ArrayMesh.parts) laid out as plain surfaces: each part's surfaces repeated at
// every record, with the part's material. For bakes that read the mesh's own triangles (the far impostor); the mesh
// itself when it has none.
Ref<ArrayMesh> PlantGenerator::flatten_parts(const Ref<Mesh> &p_mesh) {
	return flatten_parts_sampled(p_mesh, 0);
}

// p_max_records > 0: each part's first records only, grown about their origin by sqrt(records / kept) so the leaf area
// stays (the renderer's thinning, mesh_set_parts_thinning(): a tree's shoot records are stored in random order, so the
// first ones are a fair sample). Part surfaces keep their names ("leaves", "bark"), which the field's numbers read.
Ref<ArrayMesh> PlantGenerator::flatten_parts_sampled(const Ref<Mesh> &p_mesh, int p_max_records, TypedArray<Array> *r_arrays) {
	const Ref<ArrayMesh> am = p_mesh;
	if (am.is_null() || am->get_parts().is_empty()) {
		return p_mesh;
	}
	const TypedArray<MultiMesh> parts = am->get_parts();
	Ref<ArrayMesh> out;
	out.instantiate();
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		Array a = p_mesh->surface_get_arrays(i);
		// CUSTOM0 as the surface stores it: card pivots are floats, a tree crown's sky occlusion (_crown_occlusion()) bytes.
		constexpr uint64_t CUSTOM0_TYPE = uint64_t(Mesh::ARRAY_FORMAT_CUSTOM_MASK) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT;
		const uint64_t c0 = a[Mesh::ARRAY_CUSTOM0].get_type() != Variant::NIL ? uint64_t(p_mesh->surface_get_format(i)) & CUSTOM0_TYPE : 0;
		out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, a, Array(), Dictionary(), c0);
		if (r_arrays) {
			r_arrays->push_back(a);
		}
		out->surface_set_material(i, p_mesh->surface_get_material(i));
		out->surface_set_name(i, am->surface_get_name(i));
	}
	HashMap<Ref<ShaderMaterial>, Ref<ShaderMaterial>> grown_mats; // The shoots' materials, for leaves that are no part.
	for (int k = 0; k < parts.size(); k++) {
		const Ref<MultiMesh> mm = parts[k];
		const Ref<Mesh> pm = mm.is_valid() ? mm->get_mesh() : Ref<Mesh>();
		if (pm.is_null()) {
			continue;
		}
		const PackedFloat32Array buf = RS::get_singleton()->multimesh_get_buffer(mm->get_rid());
		const int stride = mm->get_transform_format() == MultiMesh::TRANSFORM_3D ? 12 + (mm->is_using_colors() ? 4 : 0) + (mm->is_using_custom_data() ? 4 : 0) : 0;
		if (stride == 0) {
			continue;
		}
		const int all = buf.size() / stride;
		const int count = p_max_records > 0 ? MIN(all, p_max_records) : all;
		const float grow = count > 0 ? Math::sqrt(float(all) / float(count)) : 1.0f;
		for (int si = 0; si < pm->get_surface_count(); si++) {
			const Array a = pm->surface_get_arrays(si);
			const PackedVector3Array pv = a[Mesh::ARRAY_VERTEX];
			const PackedVector3Array pn = a[Mesh::ARRAY_NORMAL];
			const PackedInt32Array pi = a[Mesh::ARRAY_INDEX];
			// Card pivots, placed with their cards. Bytes (a crown's occlusion) are none, though they convert to as many floats.
			const PackedFloat32Array pc0 = a[Mesh::ARRAY_CUSTOM0].get_type() == Variant::PACKED_FLOAT32_ARRAY ? PackedFloat32Array(a[Mesh::ARRAY_CUSTOM0]) : PackedFloat32Array();
			const bool has_c0 = pc0.size() == pv.size() * 4;
			const Ref<ShaderMaterial> part_mat = pm->surface_get_material(si);
			const int part_key = part_mat.is_valid() && part_mat->get_shader().is_valid() ? int(part_mat->get_shader()->get_meta(SNAME("_plant_shader_key"), -1)) : -1;
			const bool plant = part_key == PARTS_SHADER_KEY;
			// A tree's instanced shoots (TreeGenerator, trees.md 9j) carry per record their crown's shade of the sky (w), where a
			// grown leaf has it in CUSTOM0.r, and the way the shoot leans its leaves' normals out (rgb).
			const Variant shoot_v = part_mat.is_valid() ? part_mat->get_shader_parameter(SNAME("shoot_parts")) : Variant();
			const bool shaded = !has_c0 && mm->is_using_custom_data() && shoot_v.get_type() == Variant::FLOAT && float(shoot_v) > 0.5f;
			PackedByteArray c0_bytes;
			PackedFloat32Array c0;
			PackedVector3Array v, n;
			PackedVector2Array uv, uv2;
			PackedColorArray c;
			PackedInt32Array ix;
			for (int r = 0; r < count; r++) {
				const float *b = buf.ptr() + r * stride;
				Transform3D t(b[0], b[1], b[2], b[4], b[5], b[6], b[8], b[9], b[10], b[3], b[7], b[11]);
				t.basis *= grow;
				const int first = v.size();
				const Vector3 lean = shaded ? Vector3(b[stride - 4], b[stride - 3], b[stride - 2]) : Vector3();
				for (int q = 0; q < pv.size(); q++) {
					v.push_back(t.xform(pv[q]));
					Vector3 local = q < pn.size() ? pn[q] : Vector3(0, 1, 0);
					if (lean.length_squared() > 0.25f) {
						const Vector3 out_n = lean.normalized();
						local = local.lerp(local.dot(out_n) < 0.0f ? -out_n : out_n, 0.55f);
					}
					n.push_back(q < pn.size() ? t.basis.xform(local).normalized() : local);
				}
				for (int q = 0; has_c0 && q < pv.size(); q++) {
					const Vector3 pivot = t.xform(Vector3(pc0[q * 4], pc0[q * 4 + 1], pc0[q * 4 + 2]));
					c0.push_back(pivot.x);
					c0.push_back(pivot.y);
					c0.push_back(pivot.z);
					c0.push_back(pc0[q * 4 + 3]);
				}
				if (shaded) {
					const uint8_t occ = uint8_t(Math::round(CLAMP(b[stride - 1], 0.0f, 1.0f) * 255.0f));
					for (int q = 0; q < pv.size(); q++) {
						c0_bytes.push_back(occ);
						c0_bytes.push_back(0);
						c0_bytes.push_back(0);
						c0_bytes.push_back(255);
					}
				}
				uv.append_array(a[Mesh::ARRAY_TEX_UV]);
				if (plant && mm->is_using_custom_data()) {
					// A plant's part moves as its stem where it hangs: the record's weight (wind_joint).
					const float wind = b[stride - 4];
					for (const Vector2 &w : PackedVector2Array(a[Mesh::ARRAY_TEX_UV2])) {
						uv2.push_back(Vector2(w.x * wind, w.y));
					}
				} else {
					uv2.append_array(a[Mesh::ARRAY_TEX_UV2]);
				}
				c.append_array(a[Mesh::ARRAY_COLOR]);
				for (int q = 0; q < pi.size(); q++) {
					ix.push_back(pi[q] + first);
				}
			}
			if (v.is_empty()) {
				continue;
			}
			Array arr;
			arr.resize(Mesh::ARRAY_MAX);
			arr[Mesh::ARRAY_VERTEX] = v;
			arr[Mesh::ARRAY_NORMAL] = n;
			// Only the attributes the part mesh has (an empty array is read as a present one of the wrong size).
			if (uv.size() == v.size()) {
				arr[Mesh::ARRAY_TEX_UV] = uv;
			}
			if (uv2.size() == v.size()) {
				arr[Mesh::ARRAY_TEX_UV2] = uv2;
			}
			if (c.size() == v.size()) {
				arr[Mesh::ARRAY_COLOR] = c;
			}
			arr[Mesh::ARRAY_INDEX] = ix;
			if (has_c0) {
				arr[Mesh::ARRAY_CUSTOM0] = c0;
			} else if (shaded) {
				arr[Mesh::ARRAY_CUSTOM0] = c0_bytes;
			}
			if (_has_normal_map(part_mat)) {
				_texture_tangents(arr);
			}
			out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arr, Array(), Dictionary(), has_c0 ? uint64_t(Mesh::ARRAY_CUSTOM_RGBA_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT : (shaded ? uint64_t(Mesh::ARRAY_CUSTOM_RGBA8_UNORM) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT : 0));
			if (r_arrays) {
				r_arrays->push_back(arr);
			}
			Ref<Material> flat_mat = pm->surface_get_material(si);
			if (shaded) {
				// The surface is drawn as grown leaves are: the shade from its CUSTOM0, no record to read.
				Ref<ShaderMaterial> &grown = grown_mats[part_mat];
				if (grown.is_null()) {
					grown = part_mat->duplicate();
					grown->set_shader_parameter(SNAME("shoot_parts"), 0.0f);
				}
				flat_mat = grown;
			}
			out->surface_set_material(out->get_surface_count() - 1, flat_mat);
			const Ref<ArrayMesh> pam = pm;
			if (pam.is_valid()) {
				out->surface_set_name(out->get_surface_count() - 1, pam->surface_get_name(si));
			}
		}
	}
	return out;
}

TypedArray<ArrayMesh> PlantGenerator::generate_variants(int p_count) {
	// The world cache (docs/ideas/scene-cache.md): the variants are a pure function of this generator's stored
	// properties (generate() reads nothing else; the season's bloom values are derived from the stored season) and of
	// the code, so a later launch loads the same meshes and textures instead of growing them again.
	String cache_name;
	if (!in_set_job && p_count > 0 && WorldCache::is_enabled()) {
		WorldCacheKey key(VARIANTS_STAGE);
		if (key.object(this)) {
			key.value(int32_t(p_count));
			key.value(int32_t(scan_texture_get_format())); // As set_cache_name().
			key.value(uint8_t(wants_ray_proxies()));
			cache_name = key.finish();
		}
	}
	if (!cache_name.is_empty()) {
		Variant loaded;
		if (set_load(cache_name, loaded, VARIANTS_STAGE) && loaded.get_type() == Variant::ARRAY && Array(loaded).size() == p_count) {
			// Its materials take the live plant shaders (one compile per shader code), as cached sets do.
			_plant_shader();
			_plant_shader(true);
			_impostor_shader();
			share_live_shaders(loaded, shaders, impostor_shader, _ray_planes_shader());
			TypedArray<ArrayMesh> out;
			out.assign(Array(loaded));
			return out;
		}
	}
	TypedArray<ArrayMesh> res;
	const int base = seed;
	for (int i = 0; i < p_count; i++) {
		seed = base + i;
		res.push_back(generate());
	}
	seed = base;
	if (!cache_name.is_empty()) {
		set_store(cache_name, res, VARIANTS_STAGE);
	}
	return res;
}

// Forest floor sets per stand type (docs/ideas/forest-floor.md; Ellenberg and Leuschner 2010):
// every species placed by light under the crowns (RULE_SHADE from the placed canopy) and, where it
// matters, by the stand overhead (RULE_CONIFER), so a mixed stand sorts its own floor. Gap and
// edge plants take the half-light; the deep-shade herbs, mosses and litter the closed floor.
// Order: bigger plants first, so they claim their space before the herbs.
namespace {
struct FloorSpec {
	PlantGenerator::Preset preset;
	float spacing, footprint, density, scale_min, scale_max;
	float patch_scale, patch_cover; // 0 scale: no patches.
	float shade_min, shade_max, shade_fade;
	float conifer_min, conifer_max; // 0..1: any stand.
	float visibility;
	float water_max = 0.0f; // > 0: within this distance of water (riparian).
	PlantSpecies::DeadwoodRule deadwood = PlantSpecies::DEADWOOD_AVOID;
	float deadwood_size = 0.0f; // DEADWOOD_ON: the thinnest log (radius, m); DEADWOOD_BESIDE: the band (m).
	bool uphill = false; // DEADWOOD_BESIDE: the uphill side only.
	// Stand age (PlantSpecies.RULE_STAND_AGE, years since a stand-replacing disturbance) and its kinds; defaults: any.
	float stand_from = -1.0f, stand_to = 100000.0f, stand_fade = 0.0f;
	float kind_min = 0.0f, kind_max = 100.0f;
	// Forest edge (PlantSpecies.RULE_FOREST_EDGE, metres inside the canopy's edge); defaults: any.
	float edge_from = -100000.0f, edge_to = 100000.0f, edge_fade = 0.0f;
	// Deer browsing pressure (PlantSpecies.RULE_BROWSE, 0..1); defaults: any. browse_mesh > 0: the meshes are built
	// browsed at that pressure (the season's "browse").
	float browse_from = 0.0f, browse_to = 1.0f, browse_fade = 0.0f;
	float browse_mesh = 0.0f;
};
} // namespace

// The leaves a stand drops (docs/ideas/forest-floor.md, step 6): its broadleaf species by their
// share of the litter, with the form and fallen colour TreeGenerator gives each one when that
// class is present (get_leaf_form(), get_leaf_season() for the season), else the same values kept
// here. Indices are TreeGenerator's presets.
namespace {
struct LitterTree {
	int preset; // TreeGenerator::Preset.
	int kind, count;
	float depth, width, size;
	Color fallen;
};
// kind: 0 simple, 1 lobed, 2 palmate, 3 pinnate, 4 digitate (TreeGenerator::LeafKind).
const LitterTree LITTER_OAK = { 0, 1, 4, 0.55f, 0.3f, 0.1f, Color(0.3f, 0.18f, 0.05f) };
const LitterTree LITTER_BEECH = { 1, 0, 0, 0.0f, 0.32f, 0.08f, Color(0.38f, 0.17f, 0.04f) };
const LitterTree LITTER_BIRCH = { 2, 0, 0, 0.0f, 0.35f, 0.05f, Color(0.45f, 0.33f, 0.04f) };
const LitterTree LITTER_HAZEL = { 5, 0, 0, 0.0f, 0.42f, 0.09f, Color(0.4f, 0.31f, 0.05f) };
const LitterTree LITTER_HAWTHORN = { 6, 1, 2, 0.7f, 0.4f, 0.045f, Color(0.32f, 0.11f, 0.04f) };
const LitterTree LITTER_LIME = { 7, 0, 0, 0.0f, 0.45f, 0.08f, Color(0.42f, 0.32f, 0.05f) };
const LitterTree LITTER_SYCAMORE = { 8, 2, 5, 0.45f, 0.5f, 0.13f, Color(0.38f, 0.28f, 0.05f) };
const LitterTree LITTER_ASH = { 9, 3, 9, 0.0f, 0.18f, 0.25f, Color(0.32f, 0.32f, 0.09f) };
const LitterTree LITTER_ALDER = { 11, 0, 0, 0.0f, 0.45f, 0.08f, Color(0.17f, 0.21f, 0.06f) };
const LitterTree LITTER_WILLOW = { 12, 0, 0, 0.0f, 0.12f, 0.09f, Color(0.38f, 0.33f, 0.07f) };
const LitterTree LITTER_ELDER = { 16, 3, 5, 0.0f, 0.2f, 0.2f, Color(0.3f, 0.22f, 0.08f) };
const LitterTree LITTER_SUGAR_MAPLE = { 20, 2, 5, 0.6f, 0.5f, 0.12f, Color(0.55f, 0.2f, 0.02f) };
const LitterTree LITTER_RED_MAPLE = { 21, 2, 3, 0.35f, 0.5f, 0.09f, Color(0.5f, 0.05f, 0.03f) };
const LitterTree LITTER_RED_OAK = { 22, 1, 4, 0.65f, 0.35f, 0.16f, Color(0.35f, 0.07f, 0.03f) };
const LitterTree LITTER_WHITE_OAK = { 23, 1, 4, 0.6f, 0.32f, 0.14f, Color(0.28f, 0.1f, 0.06f) };
const LitterTree LITTER_AMERICAN_BEECH = { 26, 0, 0, 0.0f, 0.3f, 0.1f, Color(0.42f, 0.28f, 0.06f) };
const LitterTree LITTER_YELLOW_BIRCH = { 28, 0, 0, 0.0f, 0.3f, 0.09f, Color(0.48f, 0.36f, 0.04f) };
} // namespace

Array PlantGenerator::stand_litter_leaves(FloorStand p_stand, const Dictionary &p_season) {
	struct Share {
		LitterTree tree;
		float share;
	};
	LocalVector<Share> mix;
	switch (p_stand) {
		case FLOOR_BEECH:
			mix = LocalVector<Share>({ { LITTER_BEECH, 0.8f }, { LITTER_SYCAMORE, 0.1f }, { LITTER_ASH, 0.1f } });
			break;
		case FLOOR_OAK_MIXED:
			mix = LocalVector<Share>({ { LITTER_OAK, 0.55f }, { LITTER_LIME, 0.2f }, { LITTER_HAZEL, 0.15f }, { LITTER_ASH, 0.1f } });
			break;
		case FLOOR_MONTANE_CONIFER:
			mix = LocalVector<Share>({ { LITTER_BEECH, 0.8f }, { LITTER_SYCAMORE, 0.2f } });
			break;
		case FLOOR_RIPARIAN:
			mix = LocalVector<Share>({ { LITTER_ALDER, 0.6f }, { LITTER_WILLOW, 0.3f }, { LITTER_ELDER, 0.1f } });
			break;
		case FLOOR_HEDGEROW:
			mix = LocalVector<Share>({ { LITTER_HAWTHORN, 0.4f }, { LITTER_HAZEL, 0.3f }, { LITTER_OAK, 0.15f }, { LITTER_ELDER, 0.15f } });
			break;
		case FLOOR_NORTHERN_HARDWOOD:
			mix = LocalVector<Share>({ { LITTER_SUGAR_MAPLE, 0.5f }, { LITTER_AMERICAN_BEECH, 0.3f }, { LITTER_YELLOW_BIRCH, 0.2f } });
			break;
		case FLOOR_EASTERN_OAK:
			mix = LocalVector<Share>({ { LITTER_RED_OAK, 0.45f }, { LITTER_WHITE_OAK, 0.35f }, { LITTER_RED_MAPLE, 0.2f } });
			break;
		case FLOOR_PINE_HEATH:
		case FLOOR_PINE_HEMLOCK:
		case FLOOR_BOREAL_TAIGA:
			mix = LocalVector<Share>({ { LITTER_BIRCH, 1.0f } });
			break;
		case FLOOR_MEDITERRANEAN:
			mix = LocalVector<Share>({ { LITTER_OAK, 1.0f } }); // Cork and holm oak: lobed oak leaves stand in for their leathery ones.
			break;
		default:
			break;
	}
	const bool trees = ClassDB::class_exists("TreeGenerator") && ClassDB::has_method("TreeGenerator", "get_leaf_form");
	const bool seasons = trees && !p_season.is_empty() && ClassDB::has_method("TreeGenerator", "get_leaf_season");
	Array out;
	for (const Share &m : mix) {
		Dictionary d;
		d["kind"] = m.tree.kind;
		d["count"] = m.tree.count;
		d["depth"] = m.tree.depth;
		d["width"] = m.tree.width;
		d["size"] = m.tree.size;
		d["color"] = m.tree.fallen;
		d["fresh"] = 0.3f;
		if (trees) {
			MethodBind *form = ClassDB::get_method("TreeGenerator", "get_leaf_form");
			const Variant pv = m.tree.preset;
			const Variant *args[1] = { &pv };
			Callable::CallError err;
			const Variant r = form ? form->call(nullptr, args, 1, err) : Variant();
			if (err.error == Callable::CallError::CALL_OK && r.get_type() == Variant::DICTIONARY) {
				const Dictionary f = r;
				static const char *keys[5] = { "kind", "count", "depth", "width", "size" };
				for (const char *key : keys) {
					if (f.has(key)) {
						d[key] = f[key];
					}
				}
			}
		}
		if (seasons) {
			MethodBind *season = ClassDB::get_method("TreeGenerator", "get_leaf_season");
			const Variant pv = m.tree.preset;
			const Variant sv = p_season;
			const Variant *args[2] = { &pv, &sv };
			Callable::CallError err;
			const Variant r = season ? season->call(nullptr, args, 2, err) : Variant();
			if (err.error == Callable::CallError::CALL_OK && r.get_type() == Variant::DICTIONARY) {
				const Dictionary ls = r;
				if (ls.has("autumn_color")) {
					d["color"] = ls["autumn_color"];
				}
				// This year's fallen leaves are the fresh ones among the older litter.
				d["fresh"] = CLAMP(float(ls.get("fallen_fraction", 0.0f)) * 0.7f, 0.05f, 0.7f);
			}
		}
		d["share"] = m.share;
		out.push_back(d);
	}
	return out;
}

TypedArray<Resource> PlantGenerator::make_flowering_grasses(int p_variants, bool p_textures, const Dictionary &p_season) {
	TypedArray<Resource> out;
	Ref<PlantGenerator> gen;
	gen.instantiate();
	gen->set_textures(p_textures);
	gen->set_preset(PRESET_YORKSHIRE_FOG);
	gen->apply_preset_colors();
	gen->set_seed(4711);
	gen->set_season(p_season);
	Ref<PlantSpecies> sp;
	sp.instantiate();
	TypedArray<Mesh> meshes;
	const TypedArray<ArrayMesh> v = gen->generate_variants(MAX(p_variants, 1));
	for (int i = 0; i < v.size(); i++) {
		meshes.push_back(v[i]);
	}
	sp->set_meshes(meshes);
	sp->set_spacing(0.22f);
	sp->set_footprint(0.04f);
	sp->set_density(0.85f);
	sp->set_scale_range(Vector2(0.75f, 1.25f));
	// Fog grows in loose drifts through the sward: a patch of it, then little.
	sp->set_patch_scale(7.0f);
	sp->set_patch_cover(0.6f);
	sp->set_patch_seed(4713);
	sp->set_visibility_range(45.0f);
	// Open grassland, damp or dry, not in shade.
	sp->set_rule_range(PlantSpecies::RULE_SHADE, Vector2(0.0f, 0.45f));
	sp->set_rule_fade(PlantSpecies::RULE_SHADE, 0.15f);
	sp->set_rule_range(PlantSpecies::RULE_SLOPE, Vector2(0.0f, 35.0f));
	sp->set_rule_fade(PlantSpecies::RULE_SLOPE, 5.0f);
	// The far ground takes the heads' tint while they stand: the share of culms headed, as get_bloom_shares gives it.
	const Vector3 shares = get_bloom_shares(PRESET_YORKSHIRE_FOG, p_season);
	const float headed = shares.y + shares.z;
	const Color fl = Color(0.5f, 0.36f, 0.42f).lerp(Color(0.52f, 0.46f, 0.45f), headed > 0.0f ? shares.z / headed : 0.0f);
	const Color green = gen->get_leaf_color() * 0.8f;
	const Color far = green.lerp(fl, 0.6f * headed);
	sp->set_far_color(Color(far.r, far.g, far.b, headed > 0.01f ? CLAMP(0.25f + 0.5f * headed, 0.2f, 0.75f) : 0.0f));
	sp->set_meta("flowering_grass", true);
	tag_species(sp, PRESET_YORKSHIRE_FOG);
	out.push_back(sp);
	// The tall meadow grasses over it (docs/ideas/vegetation.md, "Tall meadow heads"): waist-high seed heads in
	// drifts, each species on its own ground, so the meadow is a layered sea of heads, not one even height.
	struct Tall {
		Preset preset;
		uint32_t seed;
		float spacing, density, patch_scale, patch_cover, visibility;
		float wet_min, wet_max; // Topographic wetness index: foxtail and hair-grass on the damper ground.
		Color flower, seeded; // The heads' far tint in flower and in seed.
		float shade_max; // Canopy shade they still stand in (red campion takes the hedge and wood edges).
	};
	// Then the tall flowers in the grass (docs/ideas/vegetation.md, "Tall meadow flowers"), in smaller clumps.
	const Tall talls[6] = {
		{ PRESET_FALSE_OAT_GRASS, 5101, 0.42f, 0.8f, 11.0f, 0.55f, 60.0f, -1000.0f, 1000.0f, Color(0.42f, 0.44f, 0.32f), Color(0.6f, 0.53f, 0.36f), 0.4f },
		{ PRESET_MEADOW_FOXTAIL, 5203, 0.3f, 0.8f, 7.0f, 0.45f, 50.0f, 6.0f, 1000.0f, Color(0.42f, 0.36f, 0.44f), Color(0.55f, 0.47f, 0.36f), 0.4f },
		{ PRESET_TUFTED_HAIR_GRASS, 5309, 0.9f, 0.75f, 9.0f, 0.5f, 70.0f, 7.5f, 1000.0f, Color(0.5f, 0.44f, 0.52f), Color(0.66f, 0.58f, 0.4f), 0.4f },
		{ PRESET_OX_EYE_DAISY, 5401, 0.35f, 0.7f, 6.0f, 0.4f, 55.0f, -1000.0f, 1000.0f, Color(0.8f, 0.8f, 0.72f), Color(0.4f, 0.38f, 0.25f), 0.35f },
		{ PRESET_MEADOW_CRANESBILL, 5503, 0.55f, 0.65f, 7.0f, 0.35f, 55.0f, -1000.0f, 1000.0f, Color(0.38f, 0.38f, 0.62f), Color(0.3f, 0.34f, 0.2f), 0.35f },
		{ PRESET_RED_CAMPION, 5607, 0.45f, 0.6f, 6.0f, 0.35f, 55.0f, -1000.0f, 1000.0f, Color(0.66f, 0.3f, 0.45f), Color(0.38f, 0.34f, 0.22f), 0.65f },
	};
	for (const Tall &t : talls) {
		Ref<PlantGenerator> g;
		g.instantiate();
		g->set_textures(p_textures);
		g->set_preset(t.preset);
		g->apply_preset_colors();
		g->set_seed(int(t.seed));
		g->set_season(p_season);
		Ref<PlantSpecies> ts;
		ts.instantiate();
		TypedArray<Mesh> tm;
		const TypedArray<ArrayMesh> tv = g->generate_variants(MAX(p_variants, 1));
		for (int i = 0; i < tv.size(); i++) {
			tm.push_back(tv[i]);
		}
		ts->set_meshes(tm);
		ts->set_spacing(t.spacing);
		ts->set_footprint(t.preset == PRESET_TUFTED_HAIR_GRASS ? 0.12f : 0.05f);
		ts->set_density(t.density);
		ts->set_scale_range(Vector2(0.8f, 1.2f));
		ts->set_patch_scale(t.patch_scale);
		ts->set_patch_cover(t.patch_cover);
		ts->set_patch_seed(int(t.seed) + 2);
		ts->set_visibility_range(t.visibility);
		ts->set_rule_range(PlantSpecies::RULE_SHADE, Vector2(0.0f, t.shade_max));
		ts->set_rule_fade(PlantSpecies::RULE_SHADE, 0.15f);
		ts->set_rule_range(PlantSpecies::RULE_SLOPE, Vector2(0.0f, 30.0f));
		ts->set_rule_fade(PlantSpecies::RULE_SLOPE, 5.0f);
		if (t.wet_min > -1000.0f) {
			ts->set_rule_range(PlantSpecies::RULE_WETNESS, Vector2(t.wet_min, t.wet_max));
			ts->set_rule_fade(PlantSpecies::RULE_WETNESS, 1.5f);
		}
		const Vector3 sh = get_bloom_shares(t.preset, p_season);
		const float hd = sh.y + sh.z;
		const Color hc = t.flower.lerp(t.seeded, hd > 0.0f ? sh.z / hd : 0.0f);
		const Color gr = _cured_leaf_color(g->get_leaf_color(), get_drought_cure(t.preset, p_season)) * 0.8f;
		const Color fc = gr.lerp(hc, 0.65f * hd);
		ts->set_far_color(Color(fc.r, fc.g, fc.b, hd > 0.01f ? CLAMP(0.3f + 0.5f * hd, 0.25f, 0.8f) : 0.0f));
		ts->set_meta("flowering_grass", true);
		tag_species(ts, t.preset);
		out.push_back(ts);
	}
	return out;
}

// Dry tussocks (docs/ideas/vegetation.md, "Dry tussocks"): the perennial bunchgrasses standing over the cured cover of
// a summer-dry climate (WorldContracts::cured_share_for_precipitation: under 1000 mm a year), as real geometry where
// the ground's straw is a texture. Esparto in the semi-arid steppe, thatching grass on the wetter dry slopes; both
// keep off the climate's bare patches (VegetationField3D, WorldContracts::bare_patch) and cure by the season.
TypedArray<Resource> PlantGenerator::make_dry_tussocks(int p_variants, bool p_textures, const Dictionary &p_season) {
	TypedArray<Resource> out;
	struct Dry {
		Preset preset;
		uint32_t seed;
		float spacing, footprint, density, patch_scale, patch_cover, visibility;
		Vector2 rain; // mm a year, and its fade.
		float rain_fade, slope_max;
		Color seeded; // The heads' far tint (both carry pale straw heads).
	};
	const Dry dry[2] = {
		{ PRESET_ESPARTO, 6101, 0.95f, 0.25f, 0.8f, 16.0f, 0.75f, 110.0f, Vector2(150.0f, 470.0f), 90.0f, 40.0f, Color(0.66f, 0.6f, 0.45f) },
		{ PRESET_THATCHING_GRASS, 6203, 0.55f, 0.1f, 0.65f, 9.0f, 0.55f, 75.0f, Vector2(320.0f, 850.0f), 130.0f, 45.0f, Color(0.7f, 0.62f, 0.5f) },
	};
	for (const Dry &t : dry) {
		Ref<PlantGenerator> g;
		g.instantiate();
		g->set_textures(p_textures);
		g->set_preset(t.preset);
		g->apply_preset_colors();
		g->set_seed(int(t.seed));
		g->set_season(p_season);
		Ref<PlantSpecies> ts;
		ts.instantiate();
		TypedArray<Mesh> tm;
		const TypedArray<ArrayMesh> tv = g->generate_variants(MAX(p_variants, 1));
		for (int i = 0; i < tv.size(); i++) {
			tm.push_back(tv[i]);
		}
		ts->set_meshes(tm);
		ts->set_spacing(t.spacing);
		ts->set_footprint(t.footprint);
		ts->set_density(t.density);
		ts->set_scale_range(Vector2(0.8f, 1.3f));
		ts->set_patch_scale(t.patch_scale);
		ts->set_patch_cover(t.patch_cover);
		ts->set_patch_seed(int(t.seed) + 2);
		ts->set_visibility_range(t.visibility);
		ts->set_rule_range(PlantSpecies::RULE_PRECIPITATION, t.rain);
		ts->set_rule_fade(PlantSpecies::RULE_PRECIPITATION, t.rain_fade);
		ts->set_rule_range(PlantSpecies::RULE_SHADE, Vector2(0.0f, 0.3f));
		ts->set_rule_fade(PlantSpecies::RULE_SHADE, 0.15f);
		ts->set_rule_range(PlantSpecies::RULE_SLOPE, Vector2(0.0f, t.slope_max));
		ts->set_rule_fade(PlantSpecies::RULE_SLOPE, 5.0f);
		ts->set_rule_range(PlantSpecies::RULE_ROCK, Vector2(0.0f, 0.6f));
		ts->set_rule_fade(PlantSpecies::RULE_ROCK, 0.15f);
		// Far: the leaves as the season cures them, much of each clump standing straw, and the heads while they stand.
		const Vector3 sh = get_bloom_shares(t.preset, p_season);
		const float hd = sh.y + sh.z;
		const Color gr = _cured_leaf_color(g->get_leaf_color(), MAX(get_drought_cure(t.preset, p_season), 0.35f)) * 0.8f;
		const Color fc = gr.lerp(t.seeded, 0.4f * hd);
		ts->set_far_color(Color(fc.r, fc.g, fc.b, CLAMP(0.3f + 0.3f * hd, 0.3f, 0.6f)));
		ts->set_meta("dry_tussock", true);
		tag_species(ts, t.preset);
		out.push_back(ts);
	}
	return out;
}

TypedArray<Resource> PlantGenerator::make_floor(FloorStand p_stand, int p_variants, bool p_textures, float p_impostor_range, const Dictionary &p_season) {
	using P = PlantGenerator;
	// Shared by every stand.
	const FloorSpec gap_bramble = { P::PRESET_BRAMBLE, 1.4f, 0.6f, 0.8f, 0.8f, 1.2f, 7.0f, 0.4f, 0.05f, 0.7f, 0.15f, 0.0f, 1.0f, 45.0f };
	const FloorSpec gap_foxglove = { P::PRESET_FOXGLOVE, 0.8f, 0.2f, 0.5f, 0.8f, 1.1f, 6.0f, 0.3f, 0.1f, 0.7f, 0.1f, 0.0f, 0.6f, 40.0f };
	const FloorSpec gap_bracken = { P::PRESET_BRACKEN, 0.7f, 0.3f, 0.9f, 0.9f, 1.3f, 9.0f, 0.55f, 0.1f, 0.8f, 0.15f, 0.0f, 1.0f, 45.0f };
	const FloorSpec fern = { P::PRESET_FERN, 0.9f, 0.3f, 0.7f, 1.3f, 2.0f, 6.0f, 0.5f, 0.35f, 1.0f, 0.15f, 0.0f, 1.0f, 35.0f };
	const FloorSpec seedling = { P::PRESET_SEEDLING, 0.8f, 0.15f, 0.5f, 0.8f, 1.2f, 5.0f, 0.3f, 0.4f, 0.97f, 0.1f, 0.0f, 1.0f, 30.0f };
	const FloorSpec sorrel = { P::PRESET_WOOD_SORREL, 0.25f, 0.1f, 0.9f, 0.9f, 1.2f, 3.0f, 0.35f, 0.55f, 1.0f, 0.15f, 0.0f, 1.0f, 18.0f };
	const FloorSpec moss = { P::PRESET_MOSS, 0.3f, 0.0f, 0.6f, 0.8f, 1.6f, 4.0f, 0.3f, 0.6f, 1.0f, 0.15f, 0.0f, 1.0f, 15.0f };
	const FloorSpec twigs = { P::PRESET_TWIGS, 0.55f, 0.0f, 0.7f, 0.8f, 1.2f, 0.0f, 0.0f, 0.3f, 1.0f, 0.2f, 0.0f, 1.0f, 18.0f };
	// Scale 1 to 1.35 keeps a beech leaf at 6 to 11 cm (about 1.5 times was hand-size); spacing
	// closer to keep the cover.
	const FloorSpec leaves = { P::PRESET_LEAF_LITTER, 0.17f, 0.0f, 0.6f, 1.0f, 1.35f, 0.0f, 0.0f, 0.3f, 1.0f, 0.2f, 0.0f, 0.5f, 15.0f };
	const FloorSpec needles = { P::PRESET_NEEDLE_LITTER, 0.35f, 0.0f, 0.8f, 0.8f, 1.3f, 0.0f, 0.0f, 0.3f, 1.0f, 0.2f, 0.5f, 1.0f, 15.0f };
	// Broad-leaved herbs of the lighter floor (Ellenberg light 4 to 6): violets in half shade,
	// herb Robert in rides, gaps and edges.
	const FloorSpec violet = { P::PRESET_VIOLET, 0.3f, 0.06f, 0.6f, 0.9f, 1.2f, 4.0f, 0.3f, 0.2f, 0.9f, 0.15f, 0.0f, 0.6f, 18.0f };
	const FloorSpec herb_robert = { P::PRESET_HERB_ROBERT, 0.4f, 0.1f, 0.6f, 0.8f, 1.2f, 5.0f, 0.3f, 0.1f, 0.75f, 0.15f, 0.0f, 0.7f, 25.0f };
	// Small plants under 5 cm where the floor was thin (docs/ideas/ground-detail-vegetation.md, item 4): pincushion
	// moss in crowded colonies on acid litter under deep shade, ground ivy's creeping mats on richer, moister floors.
	const FloorSpec pincushion = { P::PRESET_PINCUSHION_MOSS, 0.45f, 0.04f, 0.55f, 0.8f, 1.3f, 2.5f, 0.2f, 0.5f, 1.0f, 0.15f, 0.0f, 1.0f, 15.0f };
	const FloorSpec ground_ivy = { P::PRESET_GROUND_IVY, 0.3f, 0.05f, 0.6f, 0.9f, 1.3f, 5.0f, 0.3f, 0.25f, 0.95f, 0.15f, 0.0f, 0.6f, 18.0f };
	const FloorSpec bilberry = { P::PRESET_BILBERRY, 0.35f, 0.12f, 0.9f, 1.0f, 1.4f, 7.0f, 0.6f, 0.3f, 1.0f, 0.15f, 0.4f, 1.0f, 25.0f };
	LocalVector<FloorSpec> set;
	switch (p_stand) {
		case FLOOR_BEECH:
			// Deep shade, deep leaf litter, a sparse herb layer: woodruff, wood sorrel, anemone.
			set = LocalVector<FloorSpec>({ gap_bramble, gap_foxglove, fern, seedling,
					{ P::PRESET_WOODRUFF, 0.3f, 0.1f, 0.9f, 0.9f, 1.2f, 4.0f, 0.3f, 0.5f, 1.0f, 0.15f, 0.0f, 0.5f, 20.0f },
					{ P::PRESET_WOOD_ANEMONE, 0.25f, 0.08f, 0.9f, 0.9f, 1.2f, 5.0f, 0.3f, 0.4f, 1.0f, 0.15f, 0.0f, 0.6f, 20.0f },
					violet, herb_robert, sorrel, pincushion, moss, twigs, leaves, needles });
			set[2].density = 0.35f; // Few ferns under beech.
			set[3].density = 0.8f; // Beech seedlings carpet the floor.
			break;
		case FLOOR_OAK_MIXED:
			// More light: a rich herb layer, bramble and ivy carpets, anemone, male fern.
			set = LocalVector<FloorSpec>({ gap_bramble, gap_bracken, gap_foxglove, fern, seedling,
					{ P::PRESET_IVY, 0.6f, 0.0f, 0.9f, 0.9f, 1.3f, 6.0f, 0.45f, 0.3f, 1.0f, 0.15f, 0.0f, 0.6f, 25.0f },
					{ P::PRESET_WOOD_ANEMONE, 0.25f, 0.08f, 0.9f, 0.9f, 1.2f, 6.0f, 0.4f, 0.3f, 1.0f, 0.15f, 0.0f, 0.6f, 20.0f },
					{ P::PRESET_WOODRUFF, 0.3f, 0.1f, 0.7f, 0.9f, 1.2f, 4.0f, 0.2f, 0.5f, 1.0f, 0.15f, 0.0f, 0.5f, 20.0f },
					violet, herb_robert, ground_ivy, pincushion, moss, twigs, leaves, needles });
			set[0].shade_max = 0.9f; // Bramble runs under oak, not only in gaps.
			set[0].patch_cover = 0.5f;
			break;
		case FLOOR_MONTANE_CONIFER:
			// Spruce, fir and beech: wood sorrel, ferns and bilberry on mixed litter.
			set = LocalVector<FloorSpec>({ gap_bramble, gap_foxglove, fern, seedling, bilberry, sorrel, pincushion, moss, twigs, leaves, needles });
			set[2].density = 0.9f;
			set[2].patch_cover = 0.6f;
			break;
		case FLOOR_SUBALPINE:
			// Larch and spruce near the tree line: bilberry and heather, few herbs.
			set = LocalVector<FloorSpec>({ fern, seedling, bilberry,
					{ P::PRESET_HEATHER, 0.45f, 0.15f, 0.9f, 0.9f, 1.3f, 8.0f, 0.5f, 0.0f, 0.6f, 0.15f, 0.0f, 1.0f, 30.0f },
					sorrel, moss, twigs, needles });
			set[0].density = 0.3f;
			set[2].density = 1.0f;
			set[2].patch_cover = 0.8f;
			set[2].conifer_min = 0.0f; // Bilberry under larch (needle litter, open crowns) too.
			break;
		case FLOOR_PINE_HEATH:
			// Open pine crowns: bilberry, heather and wavy hair-grass, bracken in the gaps.
			set = LocalVector<FloorSpec>({ gap_bracken, seedling, bilberry,
					{ P::PRESET_HEATHER, 0.45f, 0.15f, 0.9f, 0.9f, 1.3f, 8.0f, 0.55f, 0.0f, 0.7f, 0.15f, 0.0f, 1.0f, 30.0f },
					{ P::PRESET_DRY_GRASS, 0.3f, 0.0f, 0.7f, 0.7f, 1.1f, 6.0f, 0.45f, 0.0f, 0.8f, 0.15f, 0.0f, 1.0f, 15.0f },
					pincushion, moss, twigs, needles });
			set[1].density = 0.25f;
			set[2].density = 1.0f;
			set[2].patch_cover = 0.7f;
			set[2].conifer_min = 0.0f;
			break;
		case FLOOR_BOREAL_TAIGA: {
			// Boreal pine and spruce with birch in burn patches (docs/ideas/vegetation.md, "Boreal taiga floor"; Cajander's
			// site types): reindeer lichen carpets under the open pine crowns, feather moss and bilberry under the dense
			// spruce, crowberry and heather in the open, wavy hair-grass and hair moss under the birch.
			const FloorSpec lichen = { P::PRESET_REINDEER_LICHEN, 0.2f, 0.0f, 0.95f, 0.8f, 1.4f, 7.0f, 0.75f, 0.0f, 0.5f, 0.15f, 0.5f, 1.0f, 25.0f };
			const FloorSpec feather = { P::PRESET_FEATHER_MOSS, 0.28f, 0.0f, 0.95f, 0.9f, 1.4f, 5.0f, 0.8f, 0.4f, 1.0f, 0.15f, 0.4f, 1.0f, 20.0f };
			const FloorSpec crowberry = { P::PRESET_CROWBERRY, 0.4f, 0.1f, 0.6f, 0.8f, 1.2f, 6.0f, 0.45f, 0.0f, 0.6f, 0.15f, 0.3f, 1.0f, 25.0f };
			const FloorSpec heather = { P::PRESET_HEATHER, 0.45f, 0.15f, 0.5f, 0.9f, 1.3f, 8.0f, 0.4f, 0.0f, 0.35f, 0.15f, 0.0f, 1.0f, 30.0f };
			const FloorSpec hair_grass = { P::PRESET_DRY_GRASS, 0.3f, 0.0f, 0.8f, 0.7f, 1.1f, 6.0f, 0.55f, 0.0f, 0.9f, 0.15f, 0.0f, 0.45f, 15.0f };
			FloorSpec hair_moss = moss;
			hair_moss.conifer_max = 0.5f; // Polytrichum on the burnt mineral soil under the birch.
			hair_moss.shade_min = 0.2f;
			set = LocalVector<FloorSpec>({ seedling, bilberry, lichen, feather, crowberry, heather, hair_grass, hair_moss, twigs, leaves, needles });
			set[0].density = 0.3f;
			set[1].density = 0.9f;
			set[1].shade_min = 0.35f; // Bilberry with the moss under spruce (Myrtillus type).
			set[1].patch_cover = 0.6f;
			break;
		}
		case FLOOR_RIPARIAN:
			// Alder and willow on wet ground: nettle, sedge, rush, ferns.
			set = LocalVector<FloorSpec>({ { P::PRESET_NETTLE, 0.5f, 0.15f, 0.9f, 0.9f, 1.3f, 6.0f, 0.55f, 0.0f, 0.9f, 0.15f, 0.0f, 1.0f, 35.0f },
					fern,
					{ P::PRESET_SEDGE, 0.35f, 0.1f, 0.9f, 0.9f, 1.4f, 5.0f, 0.5f, 0.0f, 1.0f, 0.15f, 0.0f, 1.0f, 25.0f, 15.0f },
					{ P::PRESET_RUSH, 0.6f, 0.2f, 0.7f, 0.9f, 1.2f, 5.0f, 0.4f, 0.0f, 0.8f, 0.15f, 0.0f, 1.0f, 30.0f, 8.0f },
					ground_ivy, moss, twigs, leaves });
			break;
		case FLOOR_HEDGEROW:
			// Hedge bottoms: bramble, nettle, ivy, foxglove, fern.
			set = LocalVector<FloorSpec>({ gap_bramble,
					{ P::PRESET_NETTLE, 0.5f, 0.15f, 0.8f, 0.9f, 1.3f, 5.0f, 0.45f, 0.0f, 0.9f, 0.15f, 0.0f, 1.0f, 35.0f },
					gap_foxglove, fern,
					{ P::PRESET_IVY, 0.6f, 0.0f, 0.9f, 0.9f, 1.3f, 5.0f, 0.5f, 0.2f, 1.0f, 0.15f, 0.0f, 1.0f, 25.0f },
					violet, herb_robert, ground_ivy, twigs, leaves });
			set[0].shade_max = 0.95f;
			set[0].density = 1.0f;
			set[0].patch_cover = 0.7f;
			break;
		case FLOOR_NORTHERN_HARDWOOD:
			// Sugar maple, beech, birch (North America): deep leaf litter, a spring carpet of
			// ephemerals (trout lily, spring beauty: anemone-like, here wood anemone), ferns,
			// wood sorrel, maple seedlings by the thousand.
			set = LocalVector<FloorSpec>({ gap_bramble, fern, seedling,
					{ P::PRESET_WOOD_ANEMONE, 0.25f, 0.08f, 0.9f, 0.9f, 1.2f, 6.0f, 0.45f, 0.3f, 1.0f, 0.15f, 0.0f, 0.6f, 20.0f },
					violet, sorrel, moss, twigs, leaves, needles });
			set[1].density = 0.8f;
			set[1].patch_cover = 0.55f;
			set[2].density = 0.9f;
			break;
		case FLOOR_EASTERN_OAK:
			// Oak and hickory on drier ground: oak litter with lowbush blueberry and huckleberry
			// (the bilberry preset's form), bracken in gaps, few herbs.
			set = LocalVector<FloorSpec>({ gap_bracken, fern, seedling, bilberry, moss, twigs, leaves, needles });
			set[1].density = 0.35f;
			set[3].conifer_min = 0.0f; // Ericaceous shrubs under oak here, not only conifers.
			set[3].density = 1.0f;
			set[3].patch_cover = 0.7f;
			break;
		case FLOOR_PINE_HEMLOCK:
			// White pine and hemlock: deep needle duff in the hemlock's dark, nearly bare; a little
			// moss, wood sorrel and seedlings where light reaches.
			set = LocalVector<FloorSpec>({ fern, seedling, sorrel, moss, twigs, needles });
			set[0].density = 0.2f;
			set[1].density = 0.25f;
			set[2].density = 0.4f;
			set[3].density = 0.4f;
			break;
		case FLOOR_MEDITERRANEAN:
			// Montado and dehesa (docs/ideas/vegetation.md, "Mediterranean woodland ground layer"; Joffre et al. 1999):
			// a continuous layer of annual grasses under and between the open crowns, browned by summer, thinner in
			// the crowns' shade; thistles and French lavender in the open, sage-leaved rockrose in loose patches where
			// grazing has eased (Pinto-Correia et al. 2011), thyme on the thin soil; oak litter and twigs under the
			// crowns, needles under stone pine.
			set = LocalVector<FloorSpec>({ { P::PRESET_DRY_GRASS, 0.16f, 0.0f, 1.0f, 1.2f, 1.8f, 6.0f, 0.85f, 0.0f, 0.85f, 0.15f, 0.0f, 1.0f, 30.0f },
					{ P::PRESET_THISTLE, 1.0f, 0.2f, 0.35f, 0.8f, 1.2f, 8.0f, 0.35f, 0.0f, 0.5f, 0.15f, 0.0f, 1.0f, 35.0f },
					{ P::PRESET_FRENCH_LAVENDER, 0.6f, 0.2f, 0.5f, 0.8f, 1.3f, 7.0f, 0.4f, 0.0f, 0.6f, 0.15f, 0.0f, 1.0f, 40.0f },
					{ P::PRESET_SAGE_ROCKROSE, 0.8f, 0.35f, 0.55f, 0.8f, 1.4f, 10.0f, 0.4f, 0.0f, 0.7f, 0.15f, 0.0f, 1.0f, 45.0f },
					{ P::PRESET_THYME, 0.35f, 0.08f, 0.4f, 0.8f, 1.2f, 5.0f, 0.35f, 0.0f, 0.5f, 0.15f, 0.0f, 1.0f, 20.0f },
					twigs, leaves, needles });
			set[5].density = 0.4f; // Few twigs: open crowns, little dead wood left in a worked wood.
			set[6].density = 0.1f; // Evergreen oaks shed a little all year: thin litter, the grass shows through.
			break;
		case FLOOR_MAX:
			break;
	}
	// How much leaf litter lies on the ground (docs/ideas/forest-floor.md, step 6): a stand drops
	// about its leaf area each autumn (F layers) and it decays at k per year (Hobbie et al. 2006),
	// so t years after the fall the layers are F exp(-k t) / (1 - exp(-k)) and they hide
	// 1 - exp(-layers) of the ground. Leaf fall taken as 1 November; without a season, midsummer.
	struct Decay {
		float layers, k;
	};
	Decay decay = { 5.0f, 0.3f };
	Color twig_bark(0.3f, 0.26f, 0.21f);
	switch (p_stand) {
		case FLOOR_BEECH:
			decay = { 5.0f, 0.3f };
			twig_bark = Color(0.36f, 0.34f, 0.31f); // Smooth grey.
			break;
		case FLOOR_OAK_MIXED:
			decay = { 5.0f, 0.45f }; // Oak slow, lime, hazel and ash fast.
			twig_bark = Color(0.27f, 0.22f, 0.17f);
			break;
		case FLOOR_MONTANE_CONIFER:
			decay = { 2.5f, 0.3f };
			twig_bark = Color(0.3f, 0.24f, 0.18f);
			break;
		case FLOOR_RIPARIAN:
			decay = { 4.0f, 1.5f }; // Alder litter is gone within the year.
			twig_bark = Color(0.24f, 0.2f, 0.17f);
			break;
		case FLOOR_HEDGEROW:
			decay = { 3.0f, 0.8f };
			twig_bark = Color(0.26f, 0.21f, 0.16f);
			break;
		case FLOOR_NORTHERN_HARDWOOD:
			decay = { 5.0f, 0.4f };
			twig_bark = Color(0.33f, 0.3f, 0.26f);
			break;
		case FLOOR_EASTERN_OAK:
			decay = { 5.0f, 0.35f };
			twig_bark = Color(0.26f, 0.21f, 0.17f);
			break;
		case FLOOR_PINE_HEATH:
		case FLOOR_SUBALPINE:
		case FLOOR_PINE_HEMLOCK:
		case FLOOR_BOREAL_TAIGA:
			twig_bark = Color(0.33f, 0.24f, 0.17f); // Pine and spruce twigs, reddish.
			break;
		default:
			break;
	}
	const float day = p_season.has("day_of_year") ? float(p_season["day_of_year"]) : 196.0f;
	const float since_fall = Math::fposmod(day - 305.0f, 365.0f) / 365.0f;
	const float layers = decay.layers * Math::exp(-decay.k * since_fall) / (1.0f - Math::exp(-decay.k));
	const float leaf_cover = 1.0f - Math::exp(-layers);

	// On and beside fallen wood (docs/ideas/forest-floor.md, 6.6), after the floor's own species
	// (their indices stay put; the floor already keeps off the logs): moss over the upper side of any log, wood sorrel and seedlings rooted on thick
	// rotting ones (nurse logs), ferns along the side, leaves banked against the uphill side under
	// broadleaves. Nothing grows until the trees module places logs.
	if (!set.is_empty()) {
		FloorSpec log_moss = { P::PRESET_MOSS, 0.16f, 0.0f, 0.95f, 0.6f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.15f, 0.0f, 1.0f, 15.0f };
		log_moss.deadwood = PlantSpecies::DEADWOOD_ON;
		log_moss.deadwood_size = 0.05f;
		FloorSpec log_sorrel = { P::PRESET_WOOD_SORREL, 0.3f, 0.0f, 0.45f, 0.7f, 1.0f, 0.0f, 0.0f, 0.2f, 1.0f, 0.15f, 0.0f, 1.0f, 18.0f };
		log_sorrel.deadwood = PlantSpecies::DEADWOOD_ON;
		log_sorrel.deadwood_size = 0.15f;
		FloorSpec log_seedling = { P::PRESET_SEEDLING, 0.45f, 0.0f, 0.35f, 0.7f, 1.1f, 0.0f, 0.0f, 0.0f, 0.97f, 0.1f, 0.0f, 1.0f, 30.0f };
		log_seedling.deadwood = PlantSpecies::DEADWOOD_ON;
		log_seedling.deadwood_size = 0.2f;
		FloorSpec log_fern = { P::PRESET_FERN, 0.8f, 0.15f, 0.7f, 1.0f, 1.6f, 0.0f, 0.0f, 0.3f, 1.0f, 0.15f, 0.0f, 1.0f, 35.0f };
		log_fern.deadwood = PlantSpecies::DEADWOOD_BESIDE;
		log_fern.deadwood_size = 0.7f;
		FloorSpec log_leaves = { P::PRESET_LEAF_LITTER, 0.22f, 0.0f, 0.9f, 1.0f, 1.4f, 0.0f, 0.0f, 0.0f, 1.0f, 0.15f, 0.0f, 0.6f, 15.0f };
		log_leaves.deadwood = PlantSpecies::DEADWOOD_BESIDE;
		log_leaves.deadwood_size = 0.35f;
		log_leaves.uphill = true;
		const bool broadleaf = p_stand != FLOOR_PINE_HEATH && p_stand != FLOOR_SUBALPINE && p_stand != FLOOR_PINE_HEMLOCK && p_stand != FLOOR_MONTANE_CONIFER && p_stand != FLOOR_BOREAL_TAIGA;
		for (const FloorSpec &f : { log_moss, log_sorrel, log_seedling, log_fern }) {
			set.push_back(f);
		}
		if (broadleaf) {
			set.push_back(log_leaves);
		}
		// Clearings (docs/ideas/vegetation.md, "Floors that follow forest age"; Wohlgemuth et al. 2002 on Swiss
		// windthrows): where a storm or beetles killed the stand (WorldStand.stand_age_at, kinds wind and beetle; fire
		// has make_burn), light-demanding ruderals take the opened ground in the first years (fireweed, foxglove,
		// nettle on the nutrient flush), raspberry and tall clearing grass (wood small-reed) peak at three to ten
		// years and hold for a decade or two, and all of it thins out as the young stand closes over it (shade).
		if (p_stand != FLOOR_HEDGEROW && p_stand != FLOOR_MEDITERRANEAN) {
			auto clearing = [&](P::Preset p_preset, float p_spacing, float p_footprint, float p_density, float p_smin, float p_smax, float p_patch, float p_cover, float p_vis, float p_from, float p_to, float p_fade) {
				FloorSpec f = { p_preset, p_spacing, p_footprint, p_density, p_smin, p_smax, p_patch, p_cover, 0.0f, 0.5f, 0.15f, 0.0f, 1.0f, p_vis };
				f.stand_from = p_from;
				f.stand_to = p_to;
				f.stand_fade = p_fade;
				f.kind_min = 2.0f; // Wind and beetle.
				f.kind_max = 3.0f;
				set.push_back(f);
			};
			clearing(P::PRESET_FIREWEED, 0.8f, 0.15f, 0.5f, 0.9f, 1.3f, 12.0f, 0.5f, 90.0f, 0.5f, 10.0f, 3.0f);
			clearing(P::PRESET_RASPBERRY, 0.9f, 0.35f, 0.75f, 0.8f, 1.2f, 10.0f, 0.5f, 70.0f, 2.0f, 18.0f, 5.0f);
			clearing(P::PRESET_COCKSFOOT, 0.4f, 0.1f, 0.7f, 1.3f, 1.8f, 14.0f, 0.55f, 60.0f, 1.0f, 20.0f, 5.0f);
			if (p_stand != FLOOR_BOREAL_TAIGA && p_stand != FLOOR_SUBALPINE) {
				clearing(P::PRESET_FOXGLOVE, 1.2f, 0.25f, 0.3f, 0.9f, 1.2f, 9.0f, 0.35f, 60.0f, 1.0f, 6.0f, 2.0f);
				clearing(P::PRESET_NETTLE, 0.5f, 0.15f, 0.5f, 0.9f, 1.3f, 6.0f, 0.3f, 35.0f, 1.0f, 10.0f, 3.0f);
			}
			// Forest edges (Harper et al. 2005; Wicklein et al. 2020 on edge herb layers): side light reaches 10-30 m
			// under the canopy, so light-demanding grasses, bramble and nettle (nutrients drifting in from the open)
			// grow on under crowns near the edge that would shade them out deeper in. They read the edge from the
			// field's (or its canopy field's) forest; without one they are not placed.
			const bool broad = p_stand != FLOOR_PINE_HEATH && p_stand != FLOOR_SUBALPINE && p_stand != FLOOR_PINE_HEMLOCK && p_stand != FLOOR_MONTANE_CONIFER && p_stand != FLOOR_BOREAL_TAIGA;
			auto edge = [&](P::Preset p_preset, float p_spacing, float p_footprint, float p_density, float p_smin, float p_smax, float p_patch, float p_cover, float p_vis, float p_from, float p_to, float p_fade) {
				FloorSpec f = { p_preset, p_spacing, p_footprint, p_density, p_smin, p_smax, p_patch, p_cover, 0.0f, 0.85f, 0.15f, 0.0f, 1.0f, p_vis };
				f.edge_from = p_from;
				f.edge_to = p_to;
				f.edge_fade = p_fade;
				set.push_back(f);
			};
			edge(broad ? P::PRESET_COCKSFOOT : P::PRESET_DRY_GRASS, 0.3f, 0.08f, 0.75f, 0.9f, 1.4f, 8.0f, 0.6f, 40.0f, -8.0f, 12.0f, 10.0f);
			if (broad) {
				edge(P::PRESET_BRAMBLE, 1.4f, 0.6f, 0.7f, 0.8f, 1.2f, 8.0f, 0.45f, 45.0f, -6.0f, 10.0f, 8.0f);
				edge(P::PRESET_NETTLE, 0.5f, 0.15f, 0.5f, 0.9f, 1.3f, 6.0f, 0.35f, 35.0f, -4.0f, 6.0f, 6.0f);
			} else {
				edge(P::PRESET_RASPBERRY, 0.9f, 0.35f, 0.4f, 0.7f, 1.0f, 8.0f, 0.4f, 70.0f, -5.0f, 8.0f, 6.0f);
			}
		}
		// Soil mushrooms last, after everything else (docs/ideas/mushrooms.md): few, so they claim
		// no ground from the herbs. Mycorrhizal ones under their hosts' crowns (shade) by stand
		// type (conifer share: fly agaric with spruce, pine and birch, cep, chanterelle and
		// brittlegill with oak, beech and conifers), in loose patches round the hosts; the clouded
		// agaric in rings and arcs (patch edges); honey fungus in tufts beside deadwood. Their
		// season and the soil's moisture set their density (get_presence()).
		const FloorSpec fly_agaric = { P::PRESET_FLY_AGARIC, 2.5f, 0.15f, 0.14f, 0.9f, 1.1f, 10.0f, 0.25f, 0.3f, 1.0f, 0.15f, 0.25f, 1.0f, 30.0f };
		const FloorSpec cep = { P::PRESET_CEP, 2.5f, 0.15f, 0.1f, 0.9f, 1.1f, 10.0f, 0.25f, 0.4f, 1.0f, 0.15f, 0.0f, 1.0f, 25.0f };
		const FloorSpec chanterelle = { P::PRESET_CHANTERELLE, 1.6f, 0.12f, 0.14f, 0.9f, 1.1f, 6.0f, 0.3f, 0.4f, 1.0f, 0.15f, 0.0f, 1.0f, 20.0f };
		const FloorSpec brittlegill = { P::PRESET_BRITTLEGILL, 2.0f, 0.1f, 0.12f, 0.9f, 1.1f, 8.0f, 0.3f, 0.4f, 1.0f, 0.15f, 0.0f, 1.0f, 20.0f };
		const FloorSpec clouded = { P::PRESET_CLOUDED_AGARIC, 0.9f, 0.12f, 0.6f, 0.9f, 1.1f, 9.0f, 0.35f, 0.3f, 1.0f, 0.15f, 0.0f, 1.0f, 25.0f };
		FloorSpec honey = { P::PRESET_HONEY_FUNGUS, 1.4f, 0.0f, 1.0f, 0.9f, 1.1f, 0.0f, 0.0f, 0.0f, 1.0f, 0.15f, 0.0f, 1.0f, 25.0f };
		honey.deadwood = PlantSpecies::DEADWOOD_BESIDE;
		honey.deadwood_size = 0.4f; // Then moved onto the wood's side (VegetationField3D, wood feeders).
		switch (p_stand) {
			case FLOOR_BEECH:
			case FLOOR_OAK_MIXED:
				set.push_back(cep);
				set.push_back(chanterelle);
				set.push_back(brittlegill);
				set.push_back(clouded);
				set.push_back(honey);
				break;
			case FLOOR_MONTANE_CONIFER:
				set.push_back(fly_agaric);
				set.push_back(cep);
				set.push_back(chanterelle);
				set.push_back(brittlegill);
				set.push_back(clouded);
				set.push_back(honey);
				break;
			case FLOOR_PINE_HEATH:
				set.push_back(fly_agaric);
				set.push_back(cep);
				set.push_back(chanterelle);
				set.push_back(brittlegill);
				break;
			case FLOOR_SUBALPINE:
			case FLOOR_BOREAL_TAIGA:
				set.push_back(fly_agaric);
				set.push_back(brittlegill);
				break;
			case FLOOR_NORTHERN_HARDWOOD:
			case FLOOR_EASTERN_OAK:
			case FLOOR_PINE_HEMLOCK:
				// The North American woods have their own fly agaric, chanterelles and honey fungi.
				set.push_back(fly_agaric);
				set.push_back(chanterelle);
				set.push_back(honey);
				break;
			case FLOOR_RIPARIAN:
			case FLOOR_HEDGEROW:
				set.push_back(clouded);
				set.push_back(honey);
				break;
			default:
				break;
		}
	}
	// Deer browsing (docs/ideas/vegetation.md, "Deer browsing"; WorldStand.browse_at): appended after the rest so every
	// other species keeps its seed. Under heavy pressure woods lose bramble and the palatable herbs and turn grassy
	// and ferny (Gill and Fuller 2007, Kirby 2001, Morecroft et al. 2001 Wytham exclosures, Boulanger et al. 2018);
	// in clearings and rides deer keep short grazed lawns (Putman 1986; Kuijper et al. 2009).
	if (p_stand != FLOOR_HEDGEROW && p_stand != FLOOR_MEDITERRANEAN) {
		const uint32_t base_count = set.size();
		for (uint32_t i = 0; i < base_count; i++) {
			FloorSpec &f = set[i];
			switch (f.preset) {
				case P::PRESET_BRAMBLE:
				case P::PRESET_RASPBERRY: {
					// Full canes where deer are few; past about a third, the bitten low hummocks instead.
					f.browse_to = 0.35f;
					f.browse_fade = 0.15f;
					FloorSpec b = f;
					b.browse_from = 0.35f;
					b.browse_to = 1.0f;
					b.browse_mesh = 0.85f;
					b.density *= 0.8f;
					b.scale_min *= 0.9f;
					b.scale_max *= 0.9f;
					set.push_back(b);
				} break;
				case P::PRESET_WOODRUFF:
				case P::PRESET_WOOD_ANEMONE:
				case P::PRESET_VIOLET:
				case P::PRESET_BILBERRY:
				case P::PRESET_IVY:
				case P::PRESET_FIREWEED:
				case P::PRESET_HERB_ROBERT:
				case P::PRESET_WOOD_SORREL:
					// Palatable herbs and dwarf shrubs thin steadily with pressure: about a fifth left at the heaviest.
					f.browse_to = 0.3f;
					f.browse_fade = 1.0f;
					break;
				case P::PRESET_COCKSFOOT:
					if (f.stand_from > -1.0f) {
						f.browse_to = 0.5f; // The tall clearing grass gives way to the deer lawn.
						f.browse_fade = 0.3f;
					}
					break;
				default:
					break;
			}
		}
		const bool broad = p_stand != FLOOR_PINE_HEATH && p_stand != FLOOR_SUBALPINE && p_stand != FLOOR_PINE_HEMLOCK && p_stand != FLOOR_MONTANE_CONIFER && p_stand != FLOOR_BOREAL_TAIGA;
		auto browsed = [&](P::Preset p_preset, float p_spacing, float p_footprint, float p_density, float p_smin, float p_smax, float p_patch, float p_cover, float p_shade_max, float p_vis, float p_from, float p_fade) {
			FloorSpec f = { p_preset, p_spacing, p_footprint, p_density, p_smin, p_smax, p_patch, p_cover, 0.0f, p_shade_max, 0.15f, 0.0f, 1.0f, p_vis };
			f.browse_from = p_from;
			f.browse_fade = p_fade;
			set.push_back(f);
		};
		// Grazed lawns in the light (clearings, rides, open glades), with white clover in them.
		browsed(P::PRESET_GRAZED_LAWN, 0.2f, 0.06f, 0.95f, 0.9f, 1.15f, 12.0f, 0.8f, 0.45f, 18.0f, 0.45f, 0.2f);
		browsed(P::PRESET_CLOVER, 0.5f, 0.1f, 0.35f, 0.7f, 1.0f, 6.0f, 0.35f, 0.45f, 25.0f, 0.5f, 0.2f);
		// Under the crowns the floor goes grassy (unpalatable or grazing-tolerant grasses) and ferny (Dryopteris).
		browsed(broad ? P::PRESET_COCKSFOOT : P::PRESET_DRY_GRASS, 0.35f, 0.08f, 0.55f, 0.6f, 0.9f, 9.0f, 0.55f, 0.8f, 40.0f, 0.4f, 0.3f);
		browsed(P::PRESET_FERN, 1.1f, 0.35f, 0.35f, 1.1f, 1.7f, 10.0f, 0.4f, 0.95f, 35.0f, 0.5f, 0.3f);
	}
	// Leaf drifts (docs/ideas/vegetation.md, "Leaf drifts"), last so the rest keep their seeds: banks of the stand's
	// leaves where the wind piles them (PlantSpecies.RULE_LITTER_DRIFT over 1.35: hollows, the feet of trunks, logs
	// and stones), under broadleaf litter. Deepest after the leaf fall, settling and rotting down through the year.
	bool leafy = false;
	for (const FloorSpec &f : set) {
		leafy = leafy || (f.preset == P::PRESET_LEAF_LITTER && f.deadwood == PlantSpecies::DEADWOOD_AVOID);
	}
	if (leafy) {
		set.push_back({ P::PRESET_LEAF_BANK, 1.6f, 0.55f, 0.85f, 0.7f, 1.3f, 0.0f, 0.0f, 0.06f, 1.0f, 0.05f, 0.0f, 0.6f, 25.0f }); // About 18k triangles each: to 25 m.
	}
	// Spring carpets (docs/ideas/vegetation.md, "Flower drifts and carpets"): bluebells under oak and beech, and
	// ramsons on damp, rich ground near streams under oak and in the alder carr, flowering before the canopy closes
	// and gone by July (get_presence). Clonal, so they hold whole stretches of floor (drifts, get_flower_drift).
	// Appended last, so every other species keeps its seed.
	if (p_stand == FLOOR_OAK_MIXED || p_stand == FLOOR_BEECH) {
		FloorSpec bb = { P::PRESET_BLUEBELL, 0.2f, 0.06f, 0.95f, 0.9f, 1.2f, 8.0f, 0.55f, 0.3f, 1.0f, 0.15f, 0.0f, 0.4f, 30.0f };
		if (p_stand == FLOOR_BEECH) {
			bb.density = 0.6f; // Fewer under beech's deeper summer shade and litter.
		}
		set.push_back(bb);
	}
	if (p_stand == FLOOR_OAK_MIXED || p_stand == FLOOR_RIPARIAN) {
		set.push_back({ P::PRESET_WILD_GARLIC, 0.28f, 0.1f, 0.95f, 0.9f, 1.2f, 10.0f, 0.5f, 0.3f, 1.0f, 0.15f, 0.0f, 0.3f, 30.0f, p_stand == FLOOR_RIPARIAN ? 0.0f : 25.0f });
	}
	TypedArray<Resource> out;
	int seed_base = 1000 + int(p_stand) * 100;
	for (FloorSpec f : set) {
		if (f.preset == P::PRESET_LEAF_LITTER && f.deadwood == PlantSpecies::DEADWOOD_AVOID) {
			f.density = CLAMP(0.9f * leaf_cover, 0.1f, 0.9f);
		}
		if (f.preset == P::PRESET_LEAF_BANK) {
			f.density *= CLAMP(0.35f + 0.65f * leaf_cover, 0.0f, 1.0f); // Fewer and lower once the year's fall has rotted.
		}
		f.density *= get_presence(f.preset, p_season); // Spring plants gone by summer.
		Ref<PlantGenerator> gen;
		gen.instantiate();
		gen->set_textures(p_textures);
		gen->set_preset(f.preset);
		gen->apply_preset_colors();
		gen->set_seed(seed_base);
		if (f.browse_mesh > 0.0f) {
			Dictionary season = p_season.duplicate();
			season["browse"] = f.browse_mesh;
			gen->set_season(season);
		} else {
			gen->set_season(p_season);
		}
		if (f.preset == P::PRESET_LEAF_LITTER || f.preset == P::PRESET_SEEDLING || f.preset == P::PRESET_LEAF_BANK) {
			gen->set_litter_leaves(stand_litter_leaves(p_stand, p_season));
		}
		if (f.preset == P::PRESET_TWIGS) {
			gen->stem_color = twig_bark;
		}
		Ref<PlantSpecies> sp;
		sp.instantiate();
		TypedArray<Mesh> meshes;
		const TypedArray<ArrayMesh> v = gen->generate_variants(MAX(p_variants, 1));
		for (int i = 0; i < v.size(); i++) {
			meshes.push_back(v[i]);
		}
		sp->set_meshes(meshes);
		// Near the camera the litter lies leaf on leaf (docs/ideas/ground-detail-vegetation.md, item 3): the same
		// cards from the same seeds with more layers fallen on top and broken twig ends, swapped in within a few
		// metres, so the swap only adds leaves.
		if ((f.preset == P::PRESET_LEAF_LITTER || f.preset == P::PRESET_NEEDLE_LITTER) && f.deadwood == PlantSpecies::DEADWOOD_AVOID) {
			gen->set_litter_deposit(2.5f);
			const TypedArray<ArrayMesh> nv = gen->generate_variants(MAX(p_variants, 1));
			gen->set_litter_deposit(1.0f);
			TypedArray<Mesh> near;
			for (int i = 0; i < nv.size(); i++) {
				near.push_back(nv[i]);
			}
			sp->set_near_meshes(near);
			sp->set_near_range(7.0f);
		}
		sp->set_spacing(f.spacing);
		sp->set_footprint(f.footprint);
		// Bracken and bramble shade the sward out under their stands (a GrassField3D reads it
		// through undergrowth_field): bracken's fronds and litter leave little grass (Marrs and
		// Watt 2006), bramble a little more.
		// Their litter covers the ground under them: bracken's dead fronds lie as a deep mat of
		// rust-brown rachises and pinnae that outlasts the winter (Marrs and Watt 2006), bramble
		// drops its leaves over bare soil.
		if (f.preset == P::PRESET_BRACKEN) {
			sp->set_sward_shade(0.85f);
			sp->set_litter_color(PlantSpecies::BRACKEN_LITTER);
			// The stand's front: shorter fronds over its outer few metres, leaning out to the light.
			sp->set_margin_width(3.0f);
			sp->set_margin_scale(0.55f);
			sp->set_margin_lean(20.0f);
		} else if (f.preset == P::PRESET_BRAMBLE || f.preset == P::PRESET_RASPBERRY) {
			sp->set_sward_shade(f.preset == P::PRESET_RASPBERRY ? 0.5f : 0.7f);
			sp->set_litter_color(PlantSpecies::BRAMBLE_LITTER);
			sp->set_margin_width(2.0f);
			sp->set_margin_scale(0.7f);
			sp->set_margin_lean(15.0f);
		}
		sp->set_density(f.density);
		sp->set_scale_range(Vector2(f.scale_min, f.scale_max));
		if (f.patch_scale > 0.0f) {
			sp->set_patch_scale(f.patch_scale);
			sp->set_patch_cover(f.patch_cover);
			sp->set_patch_seed(seed_base + 7);
		}
		sp->set_rule_range(PlantSpecies::RULE_SHADE, Vector2(f.shade_min, f.shade_max));
		sp->set_rule_fade(PlantSpecies::RULE_SHADE, f.shade_fade);
		if (f.conifer_min > 0.0f || f.conifer_max < 1.0f) {
			sp->set_rule_range(PlantSpecies::RULE_CONIFER, Vector2(f.conifer_min, f.conifer_max));
			sp->set_rule_fade(PlantSpecies::RULE_CONIFER, 0.15f);
		}
		if (f.water_max > 0.0f) {
			sp->set_rule_range(PlantSpecies::RULE_WATER_DISTANCE, Vector2(0.0f, f.water_max));
			sp->set_rule_fade(PlantSpecies::RULE_WATER_DISTANCE, f.water_max * 0.3f);
		}
		sp->set_visibility_range(f.visibility);
		if (f.stand_from > -1.0f || f.stand_to < 100000.0f) {
			sp->set_rule_range(PlantSpecies::RULE_STAND_AGE, Vector2(f.stand_from, f.stand_to));
			sp->set_rule_fade(PlantSpecies::RULE_STAND_AGE, f.stand_fade);
		}
		if (f.kind_min > 0.0f || f.kind_max < 100.0f) {
			sp->set_rule_range(PlantSpecies::RULE_DISTURBANCE, Vector2(f.kind_min, f.kind_max));
		}
		if (f.browse_from > 0.0f || f.browse_to < 1.0f) {
			sp->set_rule_range(PlantSpecies::RULE_BROWSE, Vector2(f.browse_from, f.browse_to));
			sp->set_rule_fade(PlantSpecies::RULE_BROWSE, f.browse_fade);
		}
		if (f.browse_mesh > 0.0f) {
			sp->set_meta("browsed", f.browse_mesh);
		}
		if (f.edge_from > -100000.0f || f.edge_to < 100000.0f) {
			sp->set_rule_range(PlantSpecies::RULE_FOREST_EDGE, Vector2(f.edge_from, f.edge_to));
			sp->set_rule_fade(PlantSpecies::RULE_FOREST_EDGE, f.edge_fade);
		} else if (f.deadwood == PlantSpecies::DEADWOOD_AVOID && (f.preset == P::PRESET_WOOD_SORREL || f.preset == P::PRESET_WOODRUFF || f.preset == P::PRESET_WOOD_ANEMONE || f.preset == P::PRESET_MOSS || f.preset == P::PRESET_FEATHER_MOSS || f.preset == P::PRESET_VIOLET)) {
			// Shade herbs and forest mosses of the interior thin out over the edge's first 10-20 m, where the side
			// light dries and warms the floor (Harper et al. 2005); with no forest edge known the rule does nothing.
			sp->set_rule_range(PlantSpecies::RULE_FOREST_EDGE, Vector2(12.0f, 100000.0f));
			sp->set_rule_fade(PlantSpecies::RULE_FOREST_EDGE, 18.0f);
		}
		if ((f.preset == P::PRESET_MOSS || f.preset == P::PRESET_FEATHER_MOSS) && f.deadwood == PlantSpecies::DEADWOOD_AVOID) {
			// Forest mosses dry out and die back on an opened floor and build up again over decades as the stand closes
			// (Hylocomium and Pleurozium; Jonsson and Esseen 1998): thin for the first years after a disturbance.
			sp->set_rule_range(PlantSpecies::RULE_STAND_AGE, Vector2(6.0f, 100000.0f));
			sp->set_rule_fade(PlantSpecies::RULE_STAND_AGE, 10.0f);
		}
		if ((f.preset == P::PRESET_LEAF_LITTER || f.preset == P::PRESET_TWIGS) && f.deadwood == PlantSpecies::DEADWOOD_AVOID) {
			// Litter lies where the crowns drop it, drifting past their edges into the light
			// (PlantSpecies.RULE_LITTER), not only in their shade. Twigs fall nearer the trunk. Out in full light (no
			// crown shade at all) the sward grows through what drifts in and earthworms pull it down within months
			// (Satchell 1967; Knollenberg et al. 1985, about 90% of an orchard sward's leaf fall gone over winter), so
			// no mat lies there, as forest_floor() draws the ground: a clearing's middle stays turf, its rim keeps the
			// drift (a clearing ringed by crowns sums every edge's tail to a full litter value).
			sp->set_rule_range(PlantSpecies::RULE_SHADE, Vector2(0.06f, 1.0f));
			sp->set_rule_fade(PlantSpecies::RULE_SHADE, 0.05f);
			// The fade runs below the range's start: it must end above 0, or open ground with no
			// crowns near (litter 0) still gets leaves.
			sp->set_rule_range(PlantSpecies::RULE_LITTER, Vector2(f.preset == P::PRESET_TWIGS ? 0.4f : 0.3f, 1.0f));
			sp->set_rule_fade(PlantSpecies::RULE_LITTER, 0.25f);
		}
		if (f.preset == P::PRESET_LEAF_BANK) {
			// Where litter lies (as the leaf litter's rules) and the wind has gathered it well past what fell.
			sp->set_rule_range(PlantSpecies::RULE_LITTER, Vector2(0.45f, 1.0f));
			sp->set_rule_fade(PlantSpecies::RULE_LITTER, 0.2f);
			sp->set_rule_range(PlantSpecies::RULE_LITTER_DRIFT, Vector2(1.35f, 100.0f));
			sp->set_rule_fade(PlantSpecies::RULE_LITTER_DRIFT, 0.25f);
			sp->set_align_to_ground(1.0f);
			sp->set_meta("sward_mound", 0.55f); // Grass keeps out from under the heap.
		}
		if (f.preset == P::PRESET_MOSS || f.preset == P::PRESET_FEATHER_MOSS) {
			sp->set_rule_range(PlantSpecies::RULE_SPRAY, Vector2(0.0f, 1.0f)); // Mosses take a fall's spray zone.
		}
		if (f.preset == P::PRESET_CLOUDED_AGARIC) {
			sp->set_patch_ring(0.5f); // Rings and arcs along the patches' edges.
		}
		if (is_mushroom(f.preset)) {
			sp->set_meta("mushroom", true);
		}
		// Far away the ground takes the plant's colour (VegetationField3D's vegetation_far_map):
		// the leaves, a little darker for the shade inside the plant, hiding more ground the
		// taller the plant. Litter and twigs are the ground's own (forest_floor()).
		if (f.preset != P::PRESET_LEAF_LITTER && f.preset != P::PRESET_NEEDLE_LITTER && f.preset != P::PRESET_TWIGS && !is_mushroom(f.preset) && v.size() > 0) {
			const Ref<ArrayMesh> m0 = v[0];
			const float h = m0.is_valid() ? m0->get_aabb().get_end().y : 0.2f;
			// Cured by a summer drought (get_drought_cure) as the plant shader turns the leaves (yellow, then brown).
			const Color lc = _cured_leaf_color(gen->get_leaf_color(), get_drought_cure(f.preset, p_season)) * 0.8f;
			sp->set_far_color(Color(lc.r, lc.g, lc.b, CLAMP(h / 0.6f, 0.2f, 0.9f)));
		}
		// The larger shrubs, dense with thousands of triangles each, turn into impostors past the
		// range (raster only; docs/ideas/vegetation-lod-streaming.md).
		if (p_impostor_range > 0.0f && (f.preset == P::PRESET_BRAMBLE || f.preset == P::PRESET_RASPBERRY || f.preset == P::PRESET_BRACKEN)) {
			add_impostors(sp, p_impostor_range);
		}
		// Ferns, mosses, wood sorrel and seedlings gather at the foot of rocks (nurse objects:
		// shelter and runoff), the floor's own, not those on or beside logs.
		if (f.deadwood != PlantSpecies::DEADWOOD_ON && f.deadwood != PlantSpecies::DEADWOOD_BESIDE) {
			switch (f.preset) {
				case P::PRESET_FERN:
					sp->set_rock_foot(2.5f);
					break;
				case P::PRESET_MOSS:
				case P::PRESET_FEATHER_MOSS:
				case P::PRESET_PINCUSHION_MOSS:
					sp->set_rock_foot(3.0f);
					break;
				case P::PRESET_WOOD_SORREL:
				case P::PRESET_SEEDLING:
					sp->set_rock_foot(1.5f);
					break;
				default:
					break;
			}
		}
		if (f.deadwood != PlantSpecies::DEADWOOD_AVOID) {
			sp->set_deadwood_rule(f.deadwood);
			if (f.deadwood == PlantSpecies::DEADWOOD_ON) {
				sp->set_deadwood_min_radius(f.deadwood_size);
				sp->set_align_to_ground(1.0f); // Set on the log's curved upper side.
			} else {
				sp->set_deadwood_band(f.deadwood_size);
				sp->set_deadwood_uphill(f.uphill);
				// Ferns and banked leaves by any fallen wood; honey fungus by logs and stumps only,
				// whose rotting wood feeds it.
				sp->set_deadwood_min_radius(f.preset == P::PRESET_HONEY_FUNGUS ? 0.12f : 0.0f);
				sp->set_deadwood_from_wood(f.preset == P::PRESET_HONEY_FUNGUS);
			}
			sp->set_far_color(Color(0, 0, 0, 0)); // Too few to colour the far ground.
		}
		if (f.deadwood != PlantSpecies::DEADWOOD_ON && f.preset != P::PRESET_BRAMBLE && f.preset != P::PRESET_RASPBERRY && f.preset != P::PRESET_BRACKEN) {
			// Boar rooting (make_rooting; RULE_ROOTING): the turned patch loses its field layer and gets it back by
			// growth form: litter with the next leaf fall, herbs, grasses and ferns over a year or two, mosses slower
			// (Bueno et al. 2013; Welander 2000). Bramble, raspberry and bracken stands are rarely rooted (deep
			// rhizomes, thorny cover).
			const bool litter = f.preset == P::PRESET_LEAF_LITTER || f.preset == P::PRESET_NEEDLE_LITTER || f.preset == P::PRESET_TWIGS;
			const bool mossy = f.preset == P::PRESET_MOSS || f.preset == P::PRESET_FEATHER_MOSS || f.preset == P::PRESET_PINCUSHION_MOSS || f.preset == P::PRESET_SPHAGNUM || f.preset == P::PRESET_REINDEER_LICHEN;
			sp->set_rule_range(PlantSpecies::RULE_ROOTING, Vector2(litter ? 0.35f : (mossy ? 1.5f : 0.8f), 10000.0f));
			sp->set_rule_fade(PlantSpecies::RULE_ROOTING, litter ? 0.3f : (mossy ? 1.2f : 0.6f));
		}
		sp->set_meta("floor", true);
		tag_species(sp, f.preset);
		out.push_back(sp);
		seed_base += 11;
	}
	return out;
}

// Plants between stones (docs/ideas/vegetation.md, "Plants between stones"): the crevice flora of
// scree, river gravel and shingle, kept to the gaps between the obstacles (PlantSpecies.stone_gap),
// with mosses, sedges and rushes gathering at the stones' feet (rock_foot).
TypedArray<Resource> PlantGenerator::make_stones(StoneStand p_stand, int p_variants, bool p_textures, const Dictionary &p_season) {
	using P = PlantGenerator;
	struct StoneSpec {
		Preset preset;
		float spacing, footprint, density, scale_min, scale_max;
		float gap, rock_foot, visibility;
		float water_max = 0.0f; // > 0: within this distance of water.
		bool top = false; // On the stones' tops (VegetationField3D.stone_tops).
		float damp = 0.0f; // PlantSpecies.stone_top_damp; < 0 also the dry, yellow-olive colours.
		Vector2 water; // PlantSpecies.stone_top_water: the top's height over the water.
		bool flow = false; // PlantSpecies.follow_flow.
	};
	LocalVector<StoneSpec> set;
	switch (p_stand) {
		case STONES_SCREE:
			// Acid upland scree and block litter (Pigott 1956; Page 1997): parsley fern its mark,
			// mossy saxifrage on damper ground, spleenwort and thrift scattered. Its mosses
			// (Racomitrium, Andreaea) grow on the stones, not on the loose fines between them.
			set = LocalVector<StoneSpec>({ { P::PRESET_PARSLEY_FERN, 0.35f, 0.1f, 0.9f, 0.8f, 1.2f, 1.0f, 0.0f, 30.0f },
					{ P::PRESET_SAXIFRAGE, 0.25f, 0.06f, 0.6f, 0.8f, 1.2f, 1.0f, 0.0f, 20.0f },
					{ P::PRESET_SPLEENWORT, 0.25f, 0.05f, 0.4f, 0.8f, 1.2f, 1.0f, 0.0f, 20.0f },
					{ P::PRESET_THRIFT, 0.3f, 0.05f, 0.3f, 0.8f, 1.2f, 1.0f, 0.0f, 25.0f },
					{ P::PRESET_MOSS, 0.09f, 0.0f, 0.8f, 0.7f, 1.1f, 0.0f, 0.0f, 15.0f, 0.0f, true, 1.0f },
					{ P::PRESET_MOSS, 0.1f, 0.0f, 0.8f, 0.6f, 0.9f, 0.0f, 0.0f, 15.0f, 0.0f, true, -1.0f } });
			break;
		case STONES_RIVER:
			// River and stream gravels: saxifrage and stonecrop on the bars, sedges and rushes at the
			// stones' feet near the water, moss on the damp side. The stones' tops sort by how often
			// the water covers them (Scarlett and O'Hare 2006): aquatic moss trailing downstream on
			// those under and just over the surface, liverworts in the splash band on damp tops,
			// land mosses only above the flood line.
			set = LocalVector<StoneSpec>({ { P::PRESET_SAXIFRAGE, 0.35f, 0.06f, 0.5f, 0.8f, 1.2f, 1.0f, 0.0f, 20.0f },
					{ P::PRESET_STONECROP, 0.3f, 0.05f, 0.6f, 0.8f, 1.2f, 1.0f, 0.0f, 20.0f },
					{ P::PRESET_THRIFT, 0.5f, 0.05f, 0.15f, 0.8f, 1.2f, 1.0f, 0.0f, 25.0f },
					{ P::PRESET_SEDGE, 0.4f, 0.1f, 0.6f, 0.8f, 1.2f, 0.5f, 2.0f, 25.0f, 6.0f },
					{ P::PRESET_RUSH, 0.6f, 0.15f, 0.4f, 0.8f, 1.1f, 0.5f, 1.5f, 30.0f, 4.0f },
					{ P::PRESET_MOSS, 0.25f, 0.0f, 0.5f, 0.6f, 1.2f, 1.0f, 3.0f, 15.0f },
					{ P::PRESET_MOSS, 0.09f, 0.0f, 0.9f, 0.7f, 1.1f, 0.0f, 0.0f, 15.0f, 0.0f, true, 0.6f, Vector2(0.12f, 1e3f) },
					{ P::PRESET_MOSS, 0.11f, 0.0f, 0.35f, 0.6f, 0.9f, 0.0f, 0.0f, 15.0f, 0.0f, true, -1.0f, Vector2(0.3f, 1e3f) },
					{ P::PRESET_RIVER_MOSS, 0.04f, 0.0f, 0.95f, 0.9f, 1.4f, 0.0f, 0.0f, 15.0f, 0.0f, true, 0.0f, Vector2(-0.6f, 0.1f), true },
					{ P::PRESET_LIVERWORT, 0.1f, 0.0f, 0.7f, 0.7f, 1.1f, 0.0f, 0.0f, 15.0f, 0.0f, true, 0.8f, Vector2(0.03f, 0.4f) } });
			break;
		case STONES_SHORE:
			// Shingle above the strandline (Scott 1963): thrift and stonecrop in the stable gaps,
			// a little dry grass.
			set = LocalVector<StoneSpec>({ { P::PRESET_THRIFT, 0.35f, 0.05f, 0.7f, 0.8f, 1.3f, 1.0f, 0.0f, 25.0f },
					{ P::PRESET_STONECROP, 0.3f, 0.05f, 0.6f, 0.8f, 1.2f, 1.0f, 0.0f, 20.0f },
					{ P::PRESET_DRY_GRASS, 0.4f, 0.08f, 0.4f, 0.7f, 1.1f, 0.7f, 0.0f, 25.0f } });
			break;
		case STONES_MAX:
			break;
	}
	TypedArray<Resource> out;
	int seed_base = 5000 + int(p_stand) * 100;
	for (const StoneSpec &f : set) {
		Ref<PlantGenerator> gen;
		gen.instantiate();
		gen->set_textures(p_textures);
		gen->set_preset(f.preset);
		gen->apply_preset_colors();
		if (f.top && f.damp < 0.0f) {
			// Sun-dried tops: hoary, yellow-olive cushions (Racomitrium, Grimmia), smaller and sparser.
			gen->set_leaf_color(Color(0.44f, 0.42f, 0.25f));
			gen->set_centre_color(Color(0.32f, 0.3f, 0.17f));
		}
		gen->set_seed(seed_base);
		gen->set_season(p_season);
		Ref<PlantSpecies> sp;
		sp.instantiate();
		TypedArray<Mesh> meshes;
		const TypedArray<ArrayMesh> v = gen->generate_variants(MAX(p_variants, 1));
		for (int i = 0; i < v.size(); i++) {
			meshes.push_back(v[i]);
		}
		sp->set_meshes(meshes);
		sp->set_spacing(f.spacing);
		sp->set_footprint(f.footprint);
		sp->set_density(f.density * get_presence(f.preset, p_season));
		sp->set_scale_range(Vector2(f.scale_min, f.scale_max));
		sp->set_stone_gap(f.gap);
		sp->set_rock_foot(f.rock_foot);
		if (f.top) {
			// Moss cushions on the stones' tops, more on the damp river stones; set on the cap's curve.
			sp->set_stone_top(true);
			sp->set_stone_top_damp(f.damp);
			sp->set_stone_top_water(f.water);
			if (f.water.x < f.water.y) {
				// The ground under a stone in the stream is under water; the top is what counts.
				sp->set_rule_range(PlantSpecies::RULE_WATER_DEPTH, Vector2(0.0f, 3.0f));
			}
			sp->set_align_to_ground(1.0f);
		}
		sp->set_follow_flow(f.flow); // Still water or a level bed: a random turn.
		sp->set_visibility_range(f.visibility);
		if (f.water_max > 0.0f) {
			sp->set_rule_range(PlantSpecies::RULE_WATER_DISTANCE, Vector2(0.0f, f.water_max));
			sp->set_rule_fade(PlantSpecies::RULE_WATER_DISTANCE, f.water_max * 0.3f);
		}
		// Too sparse and low to colour the far ground; the stones are what shows there.
		sp->set_far_color(Color(0, 0, 0, 0));
		sp->set_meta("stones", true);
		tag_species(sp, f.preset);
		out.push_back(sp);
		seed_base += 11;
	}
	return out;
}

void PlantGenerator::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_preset", "preset"), &PlantGenerator::set_preset);
	ClassDB::bind_method(D_METHOD("get_preset"), &PlantGenerator::get_preset);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &PlantGenerator::set_seed);
	ClassDB::bind_method(D_METHOD("set_bank_face", "angle"), &PlantGenerator::set_bank_face);
	ClassDB::bind_method(D_METHOD("get_bank_face"), &PlantGenerator::get_bank_face);
	ClassDB::bind_method(D_METHOD("get_seed"), &PlantGenerator::get_seed);
	ClassDB::bind_method(D_METHOD("set_size", "size"), &PlantGenerator::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &PlantGenerator::get_size);
	ClassDB::bind_method(D_METHOD("set_leaf_color", "color"), &PlantGenerator::set_leaf_color);
	ClassDB::bind_method(D_METHOD("get_leaf_color"), &PlantGenerator::get_leaf_color);
	ClassDB::bind_method(D_METHOD("set_petal_color", "color"), &PlantGenerator::set_petal_color);
	ClassDB::bind_method(D_METHOD("get_petal_color"), &PlantGenerator::get_petal_color);
	ClassDB::bind_method(D_METHOD("set_centre_color", "color"), &PlantGenerator::set_centre_color);
	ClassDB::bind_method(D_METHOD("get_centre_color"), &PlantGenerator::get_centre_color);
	ClassDB::bind_method(D_METHOD("set_stem_color", "color"), &PlantGenerator::set_stem_color);
	ClassDB::bind_method(D_METHOD("get_stem_color"), &PlantGenerator::get_stem_color);
	ClassDB::bind_method(D_METHOD("set_lods", "enabled"), &PlantGenerator::set_lods);
	ClassDB::bind_method(D_METHOD("set_ray_proxies", "enabled"), &PlantGenerator::set_ray_proxies);
	ClassDB::bind_method(D_METHOD("get_ray_proxies"), &PlantGenerator::get_ray_proxies);
	ClassDB::bind_method(D_METHOD("get_lods"), &PlantGenerator::get_lods);
	ClassDB::bind_method(D_METHOD("set_bamboo_parts", "enabled"), &PlantGenerator::set_bamboo_parts);
	ClassDB::bind_method(D_METHOD("get_bamboo_parts"), &PlantGenerator::get_bamboo_parts);
	ClassDB::bind_method(D_METHOD("set_leaf_wear", "wear"), &PlantGenerator::set_leaf_wear);
	ClassDB::bind_method(D_METHOD("get_leaf_wear"), &PlantGenerator::get_leaf_wear);
	ClassDB::bind_method(D_METHOD("set_textures", "enabled"), &PlantGenerator::set_textures);
	ClassDB::bind_method(D_METHOD("get_textures"), &PlantGenerator::get_textures);
	ClassDB::bind_method(D_METHOD("set_texture_size", "size"), &PlantGenerator::set_texture_size);
	ClassDB::bind_method(D_METHOD("get_texture_size"), &PlantGenerator::get_texture_size);
	ClassDB::bind_method(D_METHOD("generate"), &PlantGenerator::generate);
	ClassDB::bind_method(D_METHOD("generate_variants", "count"), &PlantGenerator::generate_variants);
	ClassDB::bind_method(D_METHOD("apply_preset_colors"), &PlantGenerator::apply_preset_colors);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "preset", PROPERTY_HINT_ENUM, "Dandelion,Plantain,Clover,Fern,Sedge,Daisy,Buttercup,Nettle,Thistle,Yarrow,Dock,Cocksfoot,Timothy,Dry Grass,Leaf Litter,Moss,Bilberry,Bracken,Bramble,Foxglove,Reed,Cattail,Rush,Water Lily,Needle Litter,Twigs,Wood Sorrel,Seedling,Feather Moss,Woodruff,Wood Anemone,Ivy,Heather,Violet,Herb Robert,Knapweed,Scabious,Wild Carrot,Sorrel,Fly Agaric,Cep,Chanterelle,Brittlegill,Clouded Agaric,Honey Fungus"), "set_preset", "get_preset");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "bank_face", PROPERTY_HINT_RANGE, "0.6,1.55,0.01,radians_as_degrees"), "set_bank_face", "get_bank_face");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "size", PROPERTY_HINT_RANGE, "0.1,4,0.01"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "lods"), "set_lods", "get_lods");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ray_proxies"), "set_ray_proxies", "get_ray_proxies");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "bamboo_parts"), "set_bamboo_parts", "get_bamboo_parts");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "leaf_wear", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_leaf_wear", "get_leaf_wear");
	ClassDB::bind_method(D_METHOD("set_litter_leaves", "leaves"), &PlantGenerator::set_litter_leaves);
	ClassDB::bind_method(D_METHOD("set_litter_deposit", "deposit"), &PlantGenerator::set_litter_deposit);
	ClassDB::bind_method(D_METHOD("get_litter_deposit"), &PlantGenerator::get_litter_deposit);
	ClassDB::bind_method(D_METHOD("get_litter_leaves"), &PlantGenerator::get_litter_leaves);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "litter_leaves"), "set_litter_leaves", "get_litter_leaves");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "litter_deposit", PROPERTY_HINT_RANGE, "1,4,0.1"), "set_litter_deposit", "get_litter_deposit");
	ClassDB::bind_method(D_METHOD("set_season", "season"), &PlantGenerator::set_season);
	ClassDB::bind_method(D_METHOD("get_season"), &PlantGenerator::get_season);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "season"), "set_season", "get_season");
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_bloom_shares", "preset", "season"), &PlantGenerator::get_bloom_shares);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_drought_cure", "preset", "season"), &PlantGenerator::get_drought_cure);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_pollen_amount", "preset"), &PlantGenerator::get_pollen_amount);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_pollen_release", "preset", "season"), &PlantGenerator::get_pollen_release);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_presence", "preset", "season"), &PlantGenerator::get_presence);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_flower_drift", "preset"), &PlantGenerator::get_flower_drift);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "textures"), "set_textures", "get_textures");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "texture_size", PROPERTY_HINT_RANGE, "32,2048,1"), "set_texture_size", "get_texture_size");
	ADD_GROUP("Colors", "");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "leaf_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_leaf_color", "get_leaf_color");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "stem_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_stem_color", "get_stem_color");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "petal_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_petal_color", "get_petal_color");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "centre_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_centre_color", "get_centre_color");

	BIND_ENUM_CONSTANT(PRESET_DANDELION);
	BIND_ENUM_CONSTANT(PRESET_PLANTAIN);
	BIND_ENUM_CONSTANT(PRESET_CLOVER);
	BIND_ENUM_CONSTANT(PRESET_FERN);
	BIND_ENUM_CONSTANT(PRESET_SEDGE);
	BIND_ENUM_CONSTANT(PRESET_DAISY);
	BIND_ENUM_CONSTANT(PRESET_BUTTERCUP);
	BIND_ENUM_CONSTANT(PRESET_NETTLE);
	BIND_ENUM_CONSTANT(PRESET_THISTLE);
	BIND_ENUM_CONSTANT(PRESET_YARROW);
	BIND_ENUM_CONSTANT(PRESET_DOCK);
	BIND_ENUM_CONSTANT(PRESET_COCKSFOOT);
	BIND_ENUM_CONSTANT(PRESET_TIMOTHY);
	BIND_ENUM_CONSTANT(PRESET_DRY_GRASS);
	BIND_ENUM_CONSTANT(PRESET_LEAF_LITTER);
	BIND_ENUM_CONSTANT(PRESET_MOSS);
	BIND_ENUM_CONSTANT(PRESET_BILBERRY);
	BIND_ENUM_CONSTANT(PRESET_BRACKEN);
	BIND_ENUM_CONSTANT(PRESET_BRAMBLE);
	BIND_ENUM_CONSTANT(PRESET_FOXGLOVE);
	BIND_ENUM_CONSTANT(PRESET_REED);
	BIND_ENUM_CONSTANT(PRESET_CATTAIL);
	BIND_ENUM_CONSTANT(PRESET_RUSH);
	BIND_ENUM_CONSTANT(PRESET_WATER_LILY);
	BIND_ENUM_CONSTANT(PRESET_NEEDLE_LITTER);
	BIND_ENUM_CONSTANT(PRESET_TWIGS);
	BIND_ENUM_CONSTANT(PRESET_WOOD_SORREL);
	BIND_ENUM_CONSTANT(PRESET_SEEDLING);
	BIND_ENUM_CONSTANT(PRESET_FEATHER_MOSS);
	BIND_ENUM_CONSTANT(PRESET_WOODRUFF);
	BIND_ENUM_CONSTANT(PRESET_WOOD_ANEMONE);
	BIND_ENUM_CONSTANT(PRESET_BLUEBELL);
	BIND_ENUM_CONSTANT(PRESET_WILD_GARLIC);
	BIND_ENUM_CONSTANT(PRESET_BAMBOO);
	BIND_ENUM_CONSTANT(PRESET_JUTE_RASPBERRY);
	BIND_ENUM_CONSTANT(PRESET_SILVER_GRASS);
	BIND_ENUM_CONSTANT(PRESET_MUGWORT);
	BIND_ENUM_CONSTANT(PRESET_HORSETAIL);
	BIND_ENUM_CONSTANT(PRESET_LOOSESTRIFE);
	BIND_ENUM_CONSTANT(PRESET_CINQUEFOIL);
	BIND_ENUM_CONSTANT(PRESET_PASPALUM);
	BIND_ENUM_CONSTANT(PRESET_YELLOW_SORREL);
	BIND_ENUM_CONSTANT(PRESET_GOLDENROD);
	BIND_ENUM_CONSTANT(PRESET_BUSH_CLOVER);
	BIND_ENUM_CONSTANT(PRESET_NODDING_SEDGE);
	BIND_ENUM_CONSTANT(PRESET_CREEPING_WILLOW);
	BIND_ENUM_CONSTANT(PRESET_IVY);
	BIND_ENUM_CONSTANT(PRESET_HEATHER);
	BIND_ENUM_CONSTANT(PRESET_VIOLET);
	BIND_ENUM_CONSTANT(PRESET_HERB_ROBERT);
	BIND_ENUM_CONSTANT(PRESET_KNAPWEED);
	BIND_ENUM_CONSTANT(PRESET_SCABIOUS);
	BIND_ENUM_CONSTANT(PRESET_WILD_CARROT);
	BIND_ENUM_CONSTANT(PRESET_SORREL);
	BIND_ENUM_CONSTANT(PRESET_FLY_AGARIC);
	BIND_ENUM_CONSTANT(PRESET_CEP);
	BIND_ENUM_CONSTANT(PRESET_CHANTERELLE);
	BIND_ENUM_CONSTANT(PRESET_BRITTLEGILL);
	BIND_ENUM_CONSTANT(PRESET_CLOUDED_AGARIC);
	BIND_ENUM_CONSTANT(PRESET_HONEY_FUNGUS);
	BIND_ENUM_CONSTANT(PRESET_PARSLEY_FERN);
	BIND_ENUM_CONSTANT(PRESET_SPLEENWORT);
	BIND_ENUM_CONSTANT(PRESET_STONECROP);
	BIND_ENUM_CONSTANT(PRESET_SAXIFRAGE);
	BIND_ENUM_CONSTANT(PRESET_THRIFT);
	BIND_ENUM_CONSTANT(PRESET_MARSH_MARIGOLD);
	BIND_ENUM_CONSTANT(PRESET_MEADOWSWEET);
	BIND_ENUM_CONSTANT(PRESET_BUTTERBUR);
	BIND_ENUM_CONSTANT(PRESET_RIVER_MOSS);
	BIND_ENUM_CONSTANT(PRESET_LIVERWORT);
	BIND_ENUM_CONSTANT(PRESET_SPHAGNUM);
	BIND_ENUM_CONSTANT(PRESET_COTTONGRASS);
	BIND_ENUM_CONSTANT(PRESET_BOG_ASPHODEL);
	BIND_ENUM_CONSTANT(PRESET_SUNDEW);
	BIND_ENUM_CONSTANT(PRESET_MARRAM);
	BIND_ENUM_CONSTANT(PRESET_LYME_GRASS);
	BIND_ENUM_CONSTANT(PRESET_SEA_HOLLY);
	BIND_ENUM_CONSTANT(PRESET_MOSS_CAMPION);
	BIND_ENUM_CONSTANT(PRESET_PURPLE_SAXIFRAGE);
	BIND_ENUM_CONSTANT(PRESET_MOUNTAIN_AVENS);
	BIND_ENUM_CONSTANT(PRESET_ALPINE_SEDGE);
	BIND_ENUM_CONSTANT(PRESET_DWARF_WILLOW);
	BIND_ENUM_CONSTANT(PRESET_ALPINE_TOADFLAX);
	BIND_ENUM_CONSTANT(PRESET_GLASSWORT);
	BIND_ENUM_CONSTANT(PRESET_CORD_GRASS);
	BIND_ENUM_CONSTANT(PRESET_SEA_PURSLANE);
	BIND_ENUM_CONSTANT(PRESET_SEA_ASTER);
	BIND_ENUM_CONSTANT(PRESET_SEA_LAVENDER);
	BIND_ENUM_CONSTANT(PRESET_SEA_KALE);
	BIND_ENUM_CONSTANT(PRESET_SEA_CAMPION);
	BIND_ENUM_CONSTANT(PRESET_HORNED_POPPY);
	BIND_ENUM_CONSTANT(PRESET_BELL_HEATHER);
	BIND_ENUM_CONSTANT(PRESET_CROSS_LEAVED_HEATH);
	BIND_ENUM_CONSTANT(PRESET_CROWBERRY);
	BIND_ENUM_CONSTANT(PRESET_ROSEMARY);
	BIND_ENUM_CONSTANT(PRESET_FRENCH_LAVENDER);
	BIND_ENUM_CONSTANT(PRESET_THYME);
	BIND_ENUM_CONSTANT(PRESET_SAGE_ROCKROSE);
	BIND_ENUM_CONSTANT(PRESET_CORN_POPPY);
	BIND_ENUM_CONSTANT(PRESET_CORNFLOWER);
	BIND_ENUM_CONSTANT(PRESET_MAYWEED);
	BIND_ENUM_CONSTANT(PRESET_COW_PARSLEY);
	BIND_ENUM_CONSTANT(PRESET_PINCUSHION_MOSS);
	BIND_ENUM_CONSTANT(PRESET_GROUND_IVY);
	BIND_ENUM_CONSTANT(PRESET_DRINN);
	BIND_ENUM_CONSTANT(PRESET_DESERT_ANNUALS);
	BIND_ENUM_CONSTANT(PRESET_SOIL_CRUST);
	BIND_ENUM_CONSTANT(PRESET_FIREWEED);
	BIND_ENUM_CONSTANT(PRESET_FIRE_MOSS);
	BIND_ENUM_CONSTANT(PRESET_CHARRED_STEMS);
	BIND_ENUM_CONSTANT(PRESET_BURNT_TUSSOCK);
	BIND_ENUM_CONSTANT(PRESET_REINDEER_LICHEN);
	BIND_ENUM_CONSTANT(PRESET_RASPBERRY);
	BIND_ENUM_CONSTANT(PRESET_GRAZED_LAWN);
	BIND_ENUM_CONSTANT(PRESET_ROOTED_SOD);
	BIND_ENUM_CONSTANT(PRESET_ANTHILL);
	BIND_ENUM_CONSTANT(PRESET_WOOD_ANT_NEST);
	BIND_ENUM_CONSTANT(PRESET_MOLEHILL);
	BIND_ENUM_CONSTANT(PRESET_LEAF_BANK);
	BIND_ENUM_CONSTANT(PRESET_COW_PAT);
	BIND_ENUM_CONSTANT(PRESET_HORSE_DUNG);
	BIND_ENUM_CONSTANT(PRESET_DEER_PELLETS);
	BIND_ENUM_CONSTANT(PRESET_DUNG_ROUGH);
	BIND_ENUM_CONSTANT(PRESET_FAIRY_RING_MUSHROOM);
	BIND_ENUM_CONSTANT(PRESET_SHEET_WEB);
	BIND_ENUM_CONSTANT(PRESET_ORB_WEB);
	BIND_ENUM_CONSTANT(PRESET_FLOOD_WRACK);
	BIND_ENUM_CONSTANT(PRESET_TURF_LIP);
	BIND_ENUM_CONSTANT(PRESET_BANK_ROOTS);
	BIND_ENUM_CONSTANT(PRESET_BANK_ROOTS_WOODY);
	BIND_ENUM_CONSTANT(PRESET_HAY_BALE);
	BIND_ENUM_CONSTANT(PRESET_YORKSHIRE_FOG);
	BIND_ENUM_CONSTANT(PRESET_FALSE_OAT_GRASS);
	BIND_ENUM_CONSTANT(PRESET_MEADOW_FOXTAIL);
	BIND_ENUM_CONSTANT(PRESET_TUFTED_HAIR_GRASS);
	BIND_ENUM_CONSTANT(PRESET_OX_EYE_DAISY);
	BIND_ENUM_CONSTANT(PRESET_MEADOW_CRANESBILL);
	BIND_ENUM_CONSTANT(PRESET_RED_CAMPION);
	BIND_ENUM_CONSTANT(PRESET_ESPARTO);
	BIND_ENUM_CONSTANT(PRESET_THATCHING_GRASS);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_sets", "calls"), &PlantGenerator::make_sets);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_last_sets_cached"), &PlantGenerator::get_last_sets_cached);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_flowering_grasses", "variants", "textures", "season"), &PlantGenerator::make_flowering_grasses, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_dry_tussocks", "variants", "textures", "season"), &PlantGenerator::make_dry_tussocks, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("set_parallel_sets", "enable"), &PlantGenerator::set_parallel_sets);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("is_parallel_sets"), &PlantGenerator::is_parallel_sets);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_floor", "stand", "variants", "textures", "impostor_range", "season"), &PlantGenerator::make_floor, DEFVAL(3), DEFVAL(true), DEFVAL(15.0f), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_stones", "stand", "variants", "textures", "season"), &PlantGenerator::make_stones, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_bog", "stand", "variants", "textures", "season"), &PlantGenerator::make_bog, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_dunes", "stand", "variants", "textures", "season"), &PlantGenerator::make_dunes, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_desert", "stand", "variants", "textures", "season", "shrubs"), &PlantGenerator::make_desert, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()), DEFVAL(true));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_burn", "stand", "variants", "textures", "season"), &PlantGenerator::make_burn, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_avalanche_track", "variants", "textures", "season"), &PlantGenerator::make_avalanche_track, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_beaver", "stand", "variants", "textures", "season"), &PlantGenerator::make_beaver, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_rooting", "stand", "variants", "textures", "season"), &PlantGenerator::make_rooting, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_mounds", "set", "variants", "textures", "season"), &PlantGenerator::make_mounds, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_fairy_rings", "variants", "textures", "season"), &PlantGenerator::make_fairy_rings, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_flood_wrack", "variants", "textures", "season"), &PlantGenerator::make_flood_wrack, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_bank_turf", "variants", "textures", "season"), &PlantGenerator::make_bank_turf, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_hay_bale", "seed", "textures"), &PlantGenerator::make_hay_bale, DEFVAL(0), DEFVAL(true));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_bank_roots", "variants", "textures", "season"), &PlantGenerator::make_bank_roots, DEFVAL(6), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_dew_webs", "variants", "textures", "season"), &PlantGenerator::make_dew_webs, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_grazing", "set", "variants", "textures", "season"), &PlantGenerator::make_grazing, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_alpine", "stand", "variants", "textures", "season"), &PlantGenerator::make_alpine, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_bamboo", "variants", "textures", "season", "impostor_range", "crown_base"), &PlantGenerator::make_bamboo, DEFVAL(4), DEFVAL(true), DEFVAL(Dictionary()), DEFVAL(45.0f), DEFVAL(0.0f));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_bamboo_edge", "grove", "variants", "textures", "season"), &PlantGenerator::make_bamboo_edge, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_leaf_mesh", "preset", "season", "variant"), &PlantGenerator::make_leaf_mesh, DEFVAL(Dictionary()), DEFVAL(0));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_leaf_physics", "preset"), &PlantGenerator::get_leaf_physics);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_saltmarsh", "stand", "variants", "textures", "season"), &PlantGenerator::make_saltmarsh, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_margin", "stand", "variants", "textures", "season"), &PlantGenerator::make_margin, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_heath", "stand", "variants", "textures", "season", "shrubs"), &PlantGenerator::make_heath, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()), DEFVAL(true));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_scrub", "stand", "variants", "textures", "season", "shrubs"), &PlantGenerator::make_scrub, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()), DEFVAL(true));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_trample_resistance", "preset"), &PlantGenerator::get_trample_resistance);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_burn_recovery", "preset"), &PlantGenerator::get_burn_recovery);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("apply_scrub_rules", "species", "stand"), &PlantGenerator::apply_scrub_rules);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_woody_shrub", "tree_preset", "form", "variants", "season", "density", "patch_scale", "patch_cover", "seed"), &PlantGenerator::make_woody_shrub);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_banks", "stand", "variants", "textures", "season"), &PlantGenerator::make_banks, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("stand_litter_leaves", "stand", "season"), &PlantGenerator::stand_litter_leaves, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_climber_leaves", "climber", "variants"), &PlantGenerator::make_climber_leaves, DEFVAL(4));
	BIND_ENUM_CONSTANT(CLIMBER_IVY);
	BIND_ENUM_CONSTANT(CLIMBER_CLEMATIS);
	BIND_ENUM_CONSTANT(CLIMBER_HONEYSUCKLE);
	BIND_ENUM_CONSTANT(CLIMBER_IVY_ADULT);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("make_impostor", "mesh", "frames", "frame_size"), &PlantGenerator::make_impostor, DEFVAL(8), DEFVAL(64));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("flatten_parts", "mesh"), &PlantGenerator::flatten_parts);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("add_ray_planes", "mesh", "size"), &PlantGenerator::add_ray_planes, DEFVAL(256));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("add_ray_cards", "mesh", "error", "atlas_size"), &PlantGenerator::add_ray_cards, DEFVAL(0));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_bend_bounds", "mesh", "wind_speed"), &PlantGenerator::get_bend_bounds, DEFVAL(0.0f));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_displacement_bound", "mesh"), &PlantGenerator::get_displacement_bound);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("get_pose_aabb", "mesh", "distance"), &PlantGenerator::get_pose_aabb, DEFVAL(-1.0));
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("set_cluster_foliage", "mesh"), &PlantGenerator::set_cluster_foliage);
	ClassDB::bind_static_method("PlantGenerator", D_METHOD("add_impostors", "species", "range", "frames", "frame_size"), &PlantGenerator::add_impostors, DEFVAL(8), DEFVAL(64));
	BIND_ENUM_CONSTANT(FLOOR_BEECH);
	BIND_ENUM_CONSTANT(FLOOR_OAK_MIXED);
	BIND_ENUM_CONSTANT(FLOOR_MONTANE_CONIFER);
	BIND_ENUM_CONSTANT(FLOOR_SUBALPINE);
	BIND_ENUM_CONSTANT(FLOOR_PINE_HEATH);
	BIND_ENUM_CONSTANT(FLOOR_RIPARIAN);
	BIND_ENUM_CONSTANT(FLOOR_HEDGEROW);
	BIND_ENUM_CONSTANT(FLOOR_NORTHERN_HARDWOOD);
	BIND_ENUM_CONSTANT(FLOOR_EASTERN_OAK);
	BIND_ENUM_CONSTANT(FLOOR_PINE_HEMLOCK);
	BIND_ENUM_CONSTANT(FLOOR_MEDITERRANEAN);
	BIND_ENUM_CONSTANT(FLOOR_BOREAL_TAIGA);
	BIND_ENUM_CONSTANT(FLOOR_MAX);
	BIND_ENUM_CONSTANT(STONES_SCREE);
	BIND_ENUM_CONSTANT(STONES_RIVER);
	BIND_ENUM_CONSTANT(STONES_SHORE);
	BIND_ENUM_CONSTANT(STONES_MAX);
	BIND_ENUM_CONSTANT(BANKS_STREAM);
	BIND_ENUM_CONSTANT(BANKS_LAKE);
	BIND_ENUM_CONSTANT(BANKS_FALLS);
	BIND_ENUM_CONSTANT(BANKS_MAX);
	BIND_ENUM_CONSTANT(BOG_BLANKET);
	BIND_ENUM_CONSTANT(BOG_VALLEY);
	BIND_ENUM_CONSTANT(BOG_MAX);
	BIND_ENUM_CONSTANT(DUNES_EMBRYO);
	BIND_ENUM_CONSTANT(DUNES_MOBILE);
	BIND_ENUM_CONSTANT(DUNES_FIXED);
	BIND_ENUM_CONSTANT(DUNES_SLACK);
	BIND_ENUM_CONSTANT(DUNES_MAX);
	BIND_ENUM_CONSTANT(DESERT_FLANKS);
	BIND_ENUM_CONSTANT(DESERT_INTERDUNE);
	BIND_ENUM_CONSTANT(DESERT_OASIS);
	BIND_ENUM_CONSTANT(DESERT_MAX);
	BIND_ENUM_CONSTANT(BURN_HEATH);
	BIND_ENUM_CONSTANT(BURN_GRASS);
	BIND_ENUM_CONSTANT(BURN_SCRUB);
	BIND_ENUM_CONSTANT(BURN_MAX);
	BIND_ENUM_CONSTANT(ROOTING_WOOD);
	BIND_ENUM_CONSTANT(ROOTING_MEADOW);
	BIND_ENUM_CONSTANT(ROOTING_MAX);
	BIND_ENUM_CONSTANT(MOUNDS_MEADOW);
	BIND_ENUM_CONSTANT(MOUNDS_WOOD);
	BIND_ENUM_CONSTANT(MOUNDS_MAX);
	BIND_ENUM_CONSTANT(GRAZE_CATTLE);
	BIND_ENUM_CONSTANT(GRAZE_HORSE);
	BIND_ENUM_CONSTANT(GRAZE_DEER);
	BIND_ENUM_CONSTANT(GRAZE_MAX);
	BIND_ENUM_CONSTANT(BEAVER_POND);
	BIND_ENUM_CONSTANT(BEAVER_MEADOW);
	BIND_ENUM_CONSTANT(BEAVER_MAX);
	BIND_CONSTANT(DISTURBANCE_BEAVER_KIND);
	BIND_CONSTANT(DISTURBANCE_AVALANCHE_KIND);
	BIND_ENUM_CONSTANT(ALPINE_FELLFIELD);
	BIND_ENUM_CONSTANT(ALPINE_GRASSLAND);
	BIND_ENUM_CONSTANT(ALPINE_SNOWBED);
	BIND_ENUM_CONSTANT(ALPINE_SCREE);
	BIND_ENUM_CONSTANT(ALPINE_MAX);
	BIND_ENUM_CONSTANT(SALTMARSH_PIONEER);
	BIND_ENUM_CONSTANT(SALTMARSH_MID);
	BIND_ENUM_CONSTANT(SALTMARSH_HIGH);
	BIND_ENUM_CONSTANT(SALTMARSH_SHINGLE);
	BIND_ENUM_CONSTANT(SALTMARSH_MAX);
	BIND_ENUM_CONSTANT(MARGIN_HEADLAND);
	BIND_ENUM_CONSTANT(MARGIN_VERGE);
	BIND_ENUM_CONSTANT(MARGIN_POPPY_FIELD);
	BIND_ENUM_CONSTANT(MARGIN_MAX);
	BIND_ENUM_CONSTANT(HEATH_DRY);
	BIND_ENUM_CONSTANT(HEATH_WET);
	BIND_ENUM_CONSTANT(HEATH_MARITIME);
	BIND_ENUM_CONSTANT(HEATH_MAX);
	BIND_ENUM_CONSTANT(SCRUB_GARRIGUE);
	BIND_ENUM_CONSTANT(SCRUB_MAQUIS);
	BIND_ENUM_CONSTANT(SCRUB_MAX);
	BIND_ENUM_CONSTANT(PRESET_MAX);
}
