/**************************************************************************/
/*  plant_bend.cpp                                                        */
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

// Bend bounds (docs/ideas/tetrahedral-cages.md): how far the plant shader's own vertex() can move a mesh, so a tet
// cage and its growth are sized per species. Each bound follows the shader term for term (plant_generator.cpp, the
// plant shader's vertex()); where a term is periodic, its amplitude is taken.
//
// - The plant's main bend: each part turns about its organ's base (UV2.y) by min(|lean|, 1.3) times its bend weight
//   (UV2.x). The lean is the mean wind's measured bend, min(k U^2, 1.1) (wind_bend k) or min(c U, 1.1) (wind_lin c),
//   plus the sway's two beating waves along the wind and half across it, each wave capped at 0.6: at most sqrt(5)
//   times min(res r, 0.6), r the bend's slope (2 k U or c), res the Davenport resonant amplitude at the sway frequency
//   (turbulence intensity 0.3, as the shader without a weather).
//   A part at distance R from its base moves 2 R sin(angle / 2).
// - Leaf cards (CUSTOM0.w >= 1, wind over 0.3 m/s): a spray swings by at most min(0.1 (U / 6)^(11/6), 0.25) + 0.1
//   about the card's base, and flutters by up to pi/4 about the midrib: a card point r from its base moves up to
//   r times their sum. The bend above then turns the card about the organ's base, so R grows by r.
// Pressing (trample, snow, ruts) lays a part down by up to 1.3 rad whatever the wind: wind_speed <= 0 asks for that
// hard cap. Card reduction (far cards grow up to 2.8x about their pivot) is a distance effect, not motion: cages
// are built at rest scale and the far cards are left out here.

#include "plant_generator.h"
#include "scene/resources/multimesh.h"

#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "servers/rendering/rendering_server.h"

Dictionary PlantGenerator::get_bend_bounds(const Ref<Mesh> &p_mesh, float p_wind_speed) {
	Dictionary out;
	out["angle"] = 0.0f;
	out["offset"] = 0.0f;
	out["reach"] = 0.0f;
	ERR_FAIL_COND_V(p_mesh.is_null(), out);
	const bool cap = p_wind_speed <= 0.0f;
	const float u = MAX(p_wind_speed, 0.0f);
	float angle_max = 0.0f;
	float offset_max = 0.0f;
	float reach_max = 0.0f;
	for (int s = 0; s < p_mesh->get_surface_count(); s++) {
		float wind_bend = 0.0021f;
		float wind_lin = 0.0f;
		float sway_hz = 1.0f;
		float sway_damping = 0.15f;
		bool rigid = false;
		float rigid_weight = 0.6f;
		const Ref<ShaderMaterial> mat = p_mesh->surface_get_material(s);
		if (mat.is_valid()) {
			// Rigid sway: one rotation about the root by the bend at rigid_weight, no card swing or flutter.
			rigid = bool(mat->get_shader_parameter(SNAME("rigid_sway")));
			const Variant rw = mat->get_shader_parameter(SNAME("rigid_weight"));
			if (rw.get_type() == Variant::FLOAT || rw.get_type() == Variant::INT) {
				rigid_weight = rw;
			}
			const Variant wb = mat->get_shader_parameter(SNAME("wind_bend"));
			if (wb.get_type() == Variant::FLOAT || wb.get_type() == Variant::INT) {
				wind_bend = wb;
			}
			const Variant wl = mat->get_shader_parameter(SNAME("wind_lin"));
			if (wl.get_type() == Variant::FLOAT || wl.get_type() == Variant::INT) {
				wind_lin = wl;
			}
			const Variant hz = mat->get_shader_parameter(SNAME("sway_hz"));
			if (hz.get_type() == Variant::FLOAT || hz.get_type() == Variant::INT) {
				sway_hz = hz;
			}
			const Variant dz = mat->get_shader_parameter(SNAME("sway_damping"));
			if (dz.get_type() == Variant::FLOAT || dz.get_type() == Variant::INT) {
				sway_damping = dz;
			}
		}
		// The main bend's angle for a part of bend weight 1.
		float angle = 1.3f;
		if (!cap) {
			const float resp = wind_lin > 0.0f ? wind_lin : 2.0f * wind_bend * u;
			const float lean = wind_lin > 0.0f ? wind_lin * u : wind_bend * u * u;
			float sway = 0.0f;
			if (u > 1e-4f) {
				const float f0 = sway_hz;
				const float zeta = MAX(sway_damping, 1e-3f);
				const float sigma = 0.3f * u;
				const float lu = 56.7f / MAX(u, 0.3f);
				const float density = sigma * sigma * 4.0f * lu / Math::pow(1.0f + 6.0f * f0 * lu, 5.0f / 3.0f);
				const float res = Math::sqrt(density * float(Math::PI) * f0 / (4.0f * zeta));
				sway = Math::sqrt(5.0f) * MIN(res * resp, 0.6f);
			}
			angle = MIN(MIN(lean, 1.1f) + sway, 1.3f);
		}
		// The leaf cards' own turn about their base (cap: the strongest spray swing, 0.25, plus the flutter).
		const float spray = cap ? 0.25f : MIN(0.1f * Math::pow(u / 6.0f, 11.0f / 6.0f), 0.25f);
		const float card_turn = (cap || u > 0.3f) ? spray + 0.1f + float(Math::PI) * 0.25f * (cap ? 1.0f : CLAMP((u - 1.35f) / (1.35f * 0.3f), 0.0f, 1.0f)) : 0.0f;
		const Array arrays = p_mesh->surface_get_arrays(s);
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		const PackedVector2Array uv2 = arrays[Mesh::ARRAY_TEX_UV2];
		const PackedFloat32Array custom0 = arrays[Mesh::ARRAY_CUSTOM0].get_type() == Variant::PACKED_FLOAT32_ARRAY ? PackedFloat32Array(arrays[Mesh::ARRAY_CUSTOM0]) : PackedFloat32Array();
		const bool has_uv2 = uv2.size() == verts.size();
		const bool has_cards = custom0.size() == verts.size() * 4;
		for (int i = 0; i < verts.size(); i++) {
			const float w = rigid ? rigid_weight : (has_uv2 ? CLAMP(uv2[i].x, 0.0f, 1.0f) : 0.0f);
			if (w <= 0.0f) {
				continue;
			}
			if (rigid) {
				const float r = verts[i].length();
				const float a = angle * w;
				angle_max = MAX(angle_max, a);
				offset_max = MAX(offset_max, 2.0f * r * Math::sin(0.5f * a));
				reach_max = MAX(reach_max, r);
				continue;
			}
			// The organ's base (the shader's pivot from UV2.y).
			const float turns = Math::floor(uv2[i].y);
			const float dist = (uv2[i].y - turns) * 2.0f;
			const float ha = (turns + 0.5f) / 1024.0f * float(Math::TAU);
			const Vector3 pivot(Math::cos(ha) * dist, 0.0f, Math::sin(ha) * dist);
			float r_card = 0.0f;
			if (has_cards && custom0[i * 4 + 3] >= 1.0f) {
				r_card = verts[i].distance_to(Vector3(custom0[i * 4], custom0[i * 4 + 1], custom0[i * 4 + 2]));
			}
			const float r = verts[i].distance_to(pivot) + r_card;
			const float a = angle * w;
			const float move = 2.0f * r * Math::sin(0.5f * a) + r_card * card_turn;
			angle_max = MAX(angle_max, a);
			offset_max = MAX(offset_max, move);
			reach_max = MAX(reach_max, r);
		}
	}
	out["angle"] = angle_max;
	out["offset"] = offset_max;
	out["reach"] = reach_max;
	return out;
}

// The most the plant shader (plant_pose()) can move any vertex from its rest position, every effect at its cap, in the
// mesh's units: a press (trample, worn ground, snow) laying a part down by 1.3 rad about its base, the leaf cards' own
// turn, far cards grown up to 1 / sqrt(0.125) = 2.83x about their pivot as their neighbours drop out (card reduction),
// and the far scale (vegetation_far_scale(), up to 1.6x about the root). Culling that trusts the rest pose loses
// whatever these carry out of it: this is the bound to grow the culling volumes by, as Unreal's materials declare
// their largest World Position Offset (Max World Position Offset Displacement) so Nanite grows its instance and
// cluster bounds by it. Shrinking effects (fire, the far fade to nothing, torn-out plants) stay inside the rest box
// when it holds the root, so the box should be merged with the origin too.
void PlantGenerator::set_cluster_foliage(const Ref<Mesh> &p_mesh) {
	ERR_FAIL_COND(p_mesh.is_null());
	bool cards = false;
	bool card_reduction = true;
	for (int s = 0; s < p_mesh->get_surface_count(); s++) {
		// Leaf cards ranked for the card reduction (_card_lods(): CUSTOM0 as four floats, pivot and length + rank).
		const uint64_t format = p_mesh->surface_get_format(s);
		cards = cards || ((format & Mesh::ARRAY_FORMAT_CUSTOM0) && ((format >> Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT) & Mesh::ARRAY_FORMAT_CUSTOM_MASK) == Mesh::ARRAY_CUSTOM_RGBA_FLOAT);
		const Ref<ShaderMaterial> mat = p_mesh->surface_get_material(s);
		if (mat.is_valid()) {
			const Variant cr = mat->get_shader_parameter(SNAME("card_reduction")); // Unset reads nil: the default (on).
			card_reduction = card_reduction && (cr.get_type() != Variant::BOOL || bool(cr));
		}
	}
	// plant_pose(): a card of length L (scaled with the copy) and rank r has shrunk to its pivot once
	// L / d x 935 / 4 x 1.1 <= r, that is past d = L x 935 / 4 x 1.1 / r, and keep never goes under 0.125, so ranks
	// under 0.125 x 1.1 never go. The shader grows the survivors on pages as on the vertex path.
	RS::get_singleton()->mesh_set_cluster_foliage_cards(p_mesh->get_rid(), (cards && card_reduction) ? 935.0f / 4.0f * 1.1f : 0.0f, 0.125f * 1.1f);
	RS::get_singleton()->mesh_set_cluster_foliage(p_mesh->get_rid(), true);
}

void PlantGenerator::set_card_lod_distances(const Ref<Mesh> &p_mesh) {
	const Ref<ArrayMesh> am = p_mesh;
	if (am.is_null()) {
		return;
	}
	if (am->has_meta(SNAME("card_lod_distances"))) {
		const Array drops = am->get_meta(SNAME("card_lod_distances"));
		const Ref<ArrayMesh> shadow = am->get_shadow_mesh();
		for (int s = 0; s < MIN(drops.size(), am->get_surface_count()); s++) {
			PackedVector3Array levels = drops[s];
			const Ref<ShaderMaterial> mat = am->surface_get_material(s);
			if (mat.is_valid()) {
				const Variant cr = mat->get_shader_parameter(SNAME("card_reduction")); // Unset reads nil: the default (on).
				if (cr.get_type() == Variant::BOOL && !bool(cr)) {
					levels.clear(); // The shader keeps every card.
				}
			}
			RS::get_singleton()->mesh_surface_set_lod_drop_distances(am->get_rid(), s, levels);
			if (shadow.is_valid() && s < shadow->get_surface_count()) {
				RS::get_singleton()->mesh_surface_set_lod_drop_distances(shadow->get_rid(), s, levels);
			}
		}
	}
	const TypedArray<MultiMesh> parts = am->get_parts();
	for (int i = 0; i < parts.size(); i++) {
		const Ref<MultiMesh> part = parts[i];
		if (part.is_valid()) {
			set_card_lod_distances(part->get_mesh());
		}
	}
}

float PlantGenerator::get_displacement_bound(const Ref<Mesh> &p_mesh) {
	ERR_FAIL_COND_V(p_mesh.is_null(), 0.0f);
	static constexpr float CARD_GROWTH = 1.8285f; // 1 / sqrt(0.125) - 1: plant_pose()'s card reduction at its floor
	static constexpr float FAR_GROWTH = 0.6f; // vegetation_far_scale() at most 1.6
	static constexpr float PRESS_ANGLE = 1.3f; // plant_pose()'s cap on the main bend
	const float card_turn = 0.25f + 0.1f + float(Math::PI) * 0.25f; // spray swing, flutter bend and twist at their caps
	float bound = 0.0f;
	for (int s = 0; s < p_mesh->get_surface_count(); s++) {
		bool rigid = false;
		float rigid_weight = 0.6f;
		bool card_reduction = true;
		const Ref<ShaderMaterial> mat = p_mesh->surface_get_material(s);
		if (mat.is_valid()) {
			rigid = bool(mat->get_shader_parameter(SNAME("rigid_sway")));
			// Unset reads nil: the shader's default (on).
			const Variant cr = mat->get_shader_parameter(SNAME("card_reduction"));
			card_reduction = cr.get_type() != Variant::BOOL || bool(cr);
			const Variant rw = mat->get_shader_parameter(SNAME("rigid_weight"));
			if (rw.get_type() == Variant::FLOAT || rw.get_type() == Variant::INT) {
				rigid_weight = rw;
			}
		}
		const Array arrays = p_mesh->surface_get_arrays(s);
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		const PackedVector2Array uv2 = arrays[Mesh::ARRAY_TEX_UV2];
		const PackedFloat32Array custom0 = arrays[Mesh::ARRAY_CUSTOM0].get_type() == Variant::PACKED_FLOAT32_ARRAY ? PackedFloat32Array(arrays[Mesh::ARRAY_CUSTOM0]) : PackedFloat32Array();
		const bool has_uv2 = uv2.size() == verts.size();
		const bool has_cards = custom0.size() == verts.size() * 4;
		for (int i = 0; i < verts.size(); i++) {
			const float w = rigid ? rigid_weight : (has_uv2 ? CLAMP(uv2[i].x, 0.0f, 1.0f) : 0.0f);
			float r_card = 0.0f;
			if (has_cards && custom0[i * 4 + 3] >= 1.0f) {
				r_card = verts[i].distance_to(Vector3(custom0[i * 4], custom0[i * 4 + 1], custom0[i * 4 + 2]));
			}
			const float grown = card_reduction ? CARD_GROWTH * r_card : 0.0f;
			float move = grown;
			if (w > 0.0f) {
				float r = 0.0f;
				if (rigid) {
					r = verts[i].length() + grown;
				} else {
					const float turns = Math::floor(uv2[i].y);
					const float dist = (uv2[i].y - turns) * 2.0f;
					const float ha = (turns + 0.5f) / 1024.0f * float(Math::TAU);
					const Vector3 pivot(Math::cos(ha) * dist, 0.0f, Math::sin(ha) * dist);
					r = verts[i].distance_to(pivot) + r_card + grown;
					move += (r_card + grown) * card_turn + 0.006f * w;
				}
				move += 2.0f * r * Math::sin(0.5f * PRESS_ANGLE * w);
			}
			// The far scale multiplies the posed vertex, at most |v| + move from the root.
			bound = MAX(bound, move + FAR_GROWTH * (verts[i].length() + move));
		}
	}
	return bound;
}

// The box that holds every pose plant_pose() can give the mesh, in its units: every effect at its cap, each about its own
// centre, where get_displacement_bound() is the length of the longest single move. A press or a wind of 1.3 rad turns an
// organ about its foot, so a tall grass laid down reaches as far out as it was tall and no higher than it can stand; grown
// by that move on every side its box was ten times the plant, and no hill or hedge hid it from the occlusion test.
// p_distance: only the poses nearer to the main camera than that, before the far scale starts (its caller's to know), with
// the leaf cards as grown there as a copy at a quarter of its size has them. Negative: any distance, the far scale included.
// The ground the plant follows is not in it: a copy sinks by metres, whatever its scale (GROUND_SINK).
AABB PlantGenerator::get_pose_aabb(const Ref<Mesh> &p_mesh, float p_distance) {
	ERR_FAIL_COND_V(p_mesh.is_null(), AABB());
	static constexpr float PRESS_ANGLE = 1.3f; // The cap on the main bend.
	static constexpr float SPRAY_MOVE = 0.42f; // 2 sin(a / 2) of the spray's swing at its cap, 0.25 x 1.3 + 0.1 rad.
	static constexpr float FAR_SCALE = 1.6f; // vegetation_far_scale() at most.
	static constexpr float MIN_SIZE = 0.25f; // A copy's scale: from 0.8 by default, down to 0.45 of that where trodden.
	Vector3 lo, hi; // The root too: the fire, the far fade and a torn-out plant shrink towards it.
	const Ref<ArrayMesh> array_mesh = p_mesh;
	const Ref<Mesh> shadow = array_mesh.is_valid() ? Ref<Mesh>(array_mesh->get_shadow_mesh()) : Ref<Mesh>();
	const int surfaces = p_mesh->get_surface_count();
	for (int si = 0; si < surfaces + (shadow.is_valid() ? shadow->get_surface_count() : 0); si++) {
		// The shadow mesh's too: strips widened for the coarse cascades.
		const Ref<Mesh> &mesh = si < surfaces ? p_mesh : shadow;
		const int s = si < surfaces ? si : si - surfaces;
		bool rigid = false;
		float rigid_weight = 0.6f;
		bool card_reduction = true;
		float stiffness = 1.0f;
		const Ref<ShaderMaterial> mat = p_mesh->surface_get_material(MIN(s, surfaces - 1));
		if (mat.is_valid()) {
			rigid = bool(mat->get_shader_parameter(SNAME("rigid_sway")));
			const Variant cr = mat->get_shader_parameter(SNAME("card_reduction")); // Unset reads nil: the default (on).
			card_reduction = cr.get_type() != Variant::BOOL || bool(cr);
			const Variant rw = mat->get_shader_parameter(SNAME("rigid_weight"));
			rigid_weight = rw.is_num() ? float(rw) : rigid_weight;
			const Variant st = mat->get_shader_parameter(SNAME("stiffness"));
			stiffness = st.is_num() ? float(st) : stiffness;
		}
		const float swing_cap = 0.6f * 1.2f / MAX(Math::sqrt(MAX(stiffness, 0.0f)), 0.3f); // Of a spread part's sideways swing.
		const Array arrays = mesh->surface_get_arrays(s);
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		const PackedVector2Array uv2 = arrays[Mesh::ARRAY_TEX_UV2];
		const PackedFloat32Array custom0 = arrays[Mesh::ARRAY_CUSTOM0].get_type() == Variant::PACKED_FLOAT32_ARRAY ? PackedFloat32Array(arrays[Mesh::ARRAY_CUSTOM0]) : PackedFloat32Array();
		const bool has_uv2 = uv2.size() == verts.size();
		const bool has_cards = custom0.size() == verts.size() * 4;
		for (int i = 0; i < verts.size(); i++) {
			const float w = rigid ? rigid_weight : (has_uv2 ? CLAMP(uv2[i].x, 0.0f, 1.0f) : 0.0f);
			Vector3 foot;
			if (w > 0.0f && !rigid) {
				const float turns = Math::floor(uv2[i].y);
				const float dist = (uv2[i].y - turns) * 2.0f;
				const float ha = (turns + 0.5f) / 1024.0f * float(Math::TAU);
				foot = Vector3(Math::cos(ha) * dist, 0.0f, Math::sin(ha) * dist);
			}
			const bool card = has_cards && custom0[i * 4 + 3] >= 1.0f;
			const Vector3 pivot = card ? Vector3(custom0[i * 4], custom0[i * 4 + 1], custom0[i * 4 + 2]) : verts[i];
			float grown = 1.0f;
			if (card && card_reduction) {
				const float len = Math::floor(custom0[i * 4 + 3]) * 0.001f;
				const float keep = p_distance < 0.0f ? 0.125f : CLAMP(len / MAX(p_distance / MIN_SIZE, 0.01f) * 935.0f / 4.0f, 0.125f, 1.0f);
				grown = 1.0f / Math::sqrt(keep);
			}
			// The card shrunk to its pivot, at rest and grown.
			for (int k = card ? 0 : 2; k < 3; k++) {
				const float scale = k == 0 ? 0.0f : (k == 1 ? 1.0f : grown);
				const Vector3 v = pivot + (verts[i] - pivot) * scale;
				const float ball = SPRAY_MOVE * verts[i].distance_to(pivot) * scale + 0.01f;
				Vector3 a = v;
				Vector3 b = v;
				if (w > 0.0f) {
					const Vector3 rel = v - foot;
					const float r = rel.length();
					const float bend = PRESS_ANGLE * w;
					const float rise = r > 1e-6f ? Math::asin(CLAMP(float(rel.y) / r, -1.0f, 1.0f)) : 0.0f;
					// Turned about its foot any way: no farther out than its lowest pose, nor than the turns carry it.
					const float out = r * Math::cos(CLAMP(MAX(Math::abs(rise) - bend, 0.0f), 0.0f, float(Math::PI) * 0.5f));
					const float move = 2.0f * r * (Math::sin(0.5f * bend) + (rigid ? 0.0f : Math::sin(MIN(0.5f * swing_cap * w, float(Math::PI) * 0.5f))));
					for (int axis = 0; axis < 3; axis += 2) {
						a[axis] = foot[axis] + MAX(-out, float(rel[axis]) - move);
						b[axis] = foot[axis] + MIN(out, float(rel[axis]) + move);
					}
					b.y = r * Math::sin(MIN(rise + bend, float(Math::PI) * 0.5f));
					a.y = r * Math::sin(MAX(rise - bend, -float(Math::PI) * 0.5f));
					if (!rigid) {
						a.y = MAX(a.y, MIN(v.y, (real_t)0.0)); // Never laid under the ground.
						b.y = MAX(b.y, (real_t)(0.01f * w));
					}
				}
				const Vector3 margin(ball, ball, ball);
				lo = lo.min(a - margin);
				hi = hi.max(b + margin);
			}
		}
	}
	const float scale = p_distance < 0.0f ? FAR_SCALE : 1.0f;
	lo = lo * scale;
	hi = hi * scale;
	return AABB(lo, hi - lo);
}
