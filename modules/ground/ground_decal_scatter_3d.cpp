/**************************************************************************/
/*  ground_decal_scatter_3d.cpp                                           */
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

#include "ground_decal_scatter_3d.h"

#include "road_relief_3d.h"

#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/decal.h"

void GroundDecalSet::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_placement", "placement"), &GroundDecalSet::set_placement);
	ClassDB::bind_method(D_METHOD("get_placement"), &GroundDecalSet::get_placement);
	ClassDB::bind_method(D_METHOD("set_albedo_texture", "texture"), &GroundDecalSet::set_albedo_texture);
	ClassDB::bind_method(D_METHOD("get_albedo_texture"), &GroundDecalSet::get_albedo_texture);
	ClassDB::bind_method(D_METHOD("set_normal_texture", "texture"), &GroundDecalSet::set_normal_texture);
	ClassDB::bind_method(D_METHOD("get_normal_texture"), &GroundDecalSet::get_normal_texture);
	ClassDB::bind_method(D_METHOD("set_orm_texture", "texture"), &GroundDecalSet::set_orm_texture);
	ClassDB::bind_method(D_METHOD("get_orm_texture"), &GroundDecalSet::get_orm_texture);
	ClassDB::bind_method(D_METHOD("set_size_min", "size"), &GroundDecalSet::set_size_min);
	ClassDB::bind_method(D_METHOD("get_size_min"), &GroundDecalSet::get_size_min);
	ClassDB::bind_method(D_METHOD("set_size_max", "size"), &GroundDecalSet::set_size_max);
	ClassDB::bind_method(D_METHOD("get_size_max"), &GroundDecalSet::get_size_max);
	ClassDB::bind_method(D_METHOD("set_density", "density"), &GroundDecalSet::set_density);
	ClassDB::bind_method(D_METHOD("get_density"), &GroundDecalSet::get_density);
	ClassDB::bind_method(D_METHOD("set_traffic_weight", "weight"), &GroundDecalSet::set_traffic_weight);
	ClassDB::bind_method(D_METHOD("get_traffic_weight"), &GroundDecalSet::get_traffic_weight);
	ClassDB::bind_method(D_METHOD("set_stop_boost", "boost"), &GroundDecalSet::set_stop_boost);
	ClassDB::bind_method(D_METHOD("get_stop_boost"), &GroundDecalSet::get_stop_boost);
	ClassDB::bind_method(D_METHOD("set_stop_zone", "metres"), &GroundDecalSet::set_stop_zone);
	ClassDB::bind_method(D_METHOD("get_stop_zone"), &GroundDecalSet::get_stop_zone);
	ClassDB::bind_method(D_METHOD("set_rotation_jitter", "degrees"), &GroundDecalSet::set_rotation_jitter);
	ClassDB::bind_method(D_METHOD("get_rotation_jitter"), &GroundDecalSet::get_rotation_jitter);
	ClassDB::bind_method(D_METHOD("set_along_road", "enabled"), &GroundDecalSet::set_along_road);
	ClassDB::bind_method(D_METHOD("is_along_road"), &GroundDecalSet::is_along_road);
	ClassDB::bind_method(D_METHOD("set_modulate", "color"), &GroundDecalSet::set_modulate);
	ClassDB::bind_method(D_METHOD("get_modulate"), &GroundDecalSet::get_modulate);
	ClassDB::bind_method(D_METHOD("set_albedo_mix", "mix"), &GroundDecalSet::set_albedo_mix);
	ClassDB::bind_method(D_METHOD("get_albedo_mix"), &GroundDecalSet::get_albedo_mix);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "placement", PROPERTY_HINT_ENUM, "Lane Center,Wheel Paths,Kerb,Anywhere,Inlets,Lane Joints"), "set_placement", "get_placement");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "albedo_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_albedo_texture", "get_albedo_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "normal_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_normal_texture", "get_normal_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "orm_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_orm_texture", "get_orm_texture");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size_min", PROPERTY_HINT_NONE, "suffix:m"), "set_size_min", "get_size_min");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size_max", PROPERTY_HINT_NONE, "suffix:m"), "set_size_max", "get_size_max");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "density", PROPERTY_HINT_RANGE, "0,200,0.1,or_greater"), "set_density", "get_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "traffic_weight", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_traffic_weight", "get_traffic_weight");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stop_boost", PROPERTY_HINT_RANGE, "0,10,0.1,or_greater"), "set_stop_boost", "get_stop_boost");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stop_zone", PROPERTY_HINT_RANGE, "0,100,0.1,suffix:m"), "set_stop_zone", "get_stop_zone");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rotation_jitter", PROPERTY_HINT_RANGE, "0,180,0.1,degrees"), "set_rotation_jitter", "get_rotation_jitter");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "along_road"), "set_along_road", "is_along_road");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "modulate"), "set_modulate", "get_modulate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "albedo_mix", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_albedo_mix", "get_albedo_mix");

	BIND_ENUM_CONSTANT(PLACEMENT_LANE_CENTER);
	BIND_ENUM_CONSTANT(PLACEMENT_WHEEL_PATHS);
	BIND_ENUM_CONSTANT(PLACEMENT_KERB);
	BIND_ENUM_CONSTANT(PLACEMENT_ANYWHERE);
	BIND_ENUM_CONSTANT(PLACEMENT_INLETS);
	BIND_ENUM_CONSTANT(PLACEMENT_LANE_JOINTS);
}

namespace {

constexpr float DECAL_DEPTH = 0.3f; // m of projection box: the crown, ruts and gutter pans fit inside
constexpr float DRIP_STRIP_SIGMA = 0.15f; // m: the lane's oily strip "no more than 2 feet wide" within 2 sigma
constexpr float WHEEL_PATH_SIGMA = 0.1f; // m: about the ruts' bottom
constexpr float JOINT_SIGMA = 0.03f; // m

int poisson(RandomPCG &r_rng, float p_mean) {
	if (p_mean <= 0.0f) {
		return 0;
	}
	if (p_mean > 30.0f) {
		return MAX(0, int(Math::round(p_mean + Math::sqrt(p_mean) * float(r_rng.randfn(0.0, 1.0)))));
	}
	const float limit = Math::exp(-p_mean);
	float p = 1.0f;
	int k = 0;
	do {
		k++;
		p *= r_rng.randf();
	} while (p > limit);
	return k - 1;
}

} // namespace

RoadRelief3D *GroundDecalScatter3D::_road() const {
	if (!is_inside_tree() || road_path.is_empty()) {
		return nullptr;
	}
	return Object::cast_to<RoadRelief3D>(get_node_or_null(road_path));
}

void GroundDecalScatter3D::_queue_build() {
	if (dirty) {
		return;
	}
	dirty = true;
	if (is_inside_tree()) {
		callable_mp(this, &GroundDecalScatter3D::_build).call_deferred();
	}
}

void GroundDecalScatter3D::_clear() {
	for (Decal *d : decals) {
		if (d != nullptr) {
			remove_child(d);
			memdelete(d);
		}
	}
	decals.clear();
}

void GroundDecalScatter3D::_build() {
	dirty = false;
	_clear();
	RoadRelief3D *road = _road();
	if (road == nullptr) {
		return;
	}
	const float length = road->get_length();
	const float width = road->get_width();
	const float half = 0.5f * width;
	const int lanes = MAX(road->get_lanes(), 1);
	const float lane_w = width / float(lanes);
	const float traffic = road->get_traffic();
	const Transform3D to_road = get_global_transform().affine_inverse() * road->get_global_transform();

	for (int si = 0; si < sets.size(); si++) {
		Ref<GroundDecalSet> set = sets[si];
		if (set.is_null() || set->get_density() <= 0.0f) {
			continue;
		}
		RandomPCG rng(uint64_t(uint32_t(seed)) * 0x9E3779B97F4A7C15ULL + uint64_t(si) * 7919u + 1u);
		const float tw = set->get_traffic_weight();
		const float base = set->get_density() * Math::lerp(1.0f, 2.0f * traffic, tw);
		const float boost = MAX(set->get_stop_boost(), 0.0f);
		const float zone = set->get_stop_zone();

		// Candidate points (road frame x, z) for this set.
		LocalVector<Vector2> points;
		auto along_line = [&](int p_approach, auto p_z_at) {
			// p_approach: +1 queues before x = length, -1 before x = 0, 0 none. Thinned from the boosted rate.
			const float peak = base * MAX(boost, 1.0f);
			const int n = poisson(rng, peak * length / 100.0f);
			for (int i = 0; i < n; i++) {
				const float x = rng.randf() * length;
				float w = 1.0f;
				if (p_approach != 0 && zone > 0.0f) {
					const float to_end = p_approach > 0 ? length - x : x;
					w = 1.0f + (boost - 1.0f) * (1.0f - Math::smoothstep(0.7f * zone, zone, to_end));
				}
				if (rng.randf() * MAX(boost, 1.0f) > w) {
					continue;
				}
				points.push_back(Vector2(x, p_z_at(x)));
			}
		};
		auto approach_of = [&](float p_z) -> int {
			if (road->is_one_way()) {
				return 1; // every lane heads for x = length
			}
			// Facing +X, +Z is the right: traffic keeping right on that side heads for x = length.
			const bool plus = p_z >= 0.0f;
			return (plus == right_hand_traffic) ? 1 : -1;
		};

		switch (set->get_placement()) {
			case GroundDecalSet::PLACEMENT_LANE_CENTER: {
				for (int l = 0; l < lanes; l++) {
					const float zc = road->get_lane_center_z(l);
					along_line(approach_of(zc), [&](float) { return zc + DRIP_STRIP_SIGMA * float(rng.randfn(0.0, 1.0)); });
				}
			} break;
			case GroundDecalSet::PLACEMENT_WHEEL_PATHS: {
				for (int l = 0; l < lanes; l++) {
					const int ap = approach_of(road->get_lane_center_z(l));
					for (int side = -1; side <= 1; side += 2) {
						along_line(ap, [&](float p_x) { return road->get_wheel_path_z(l, side, p_x) + WHEEL_PATH_SIGMA * float(rng.randfn(0.0, 1.0)); });
					}
				}
			} break;
			case GroundDecalSet::PLACEMENT_KERB: {
				const float scale = _kerb_scale();
				for (int side = -1; side <= 1; side += 2) {
					along_line(0, [&](float) {
						const float in = -scale * Math::log(MAX(1.0f - rng.randf(), 1e-6f)); // exponential from the kerb
						return float(side) * (half - MIN(in, half));
					});
				}
			} break;
			case GroundDecalSet::PLACEMENT_LANE_JOINTS: {
				for (int k = 1; k < lanes; k++) {
					const float zj = -half + lane_w * float(k);
					along_line(0, [&](float) { return zj + JOINT_SIGMA * float(rng.randfn(0.0, 1.0)); });
				}
			} break;
			case GroundDecalSet::PLACEMENT_ANYWHERE: {
				const int n = poisson(rng, base * length * width / 100.0f);
				for (int i = 0; i < n; i++) {
					const float draw_1 = rng.randf();
					const float draw_2 = rng.randf();
					points.push_back(Vector2(draw_2 * length, (draw_1 - 0.5f) * width));
				}
			} break;
			case GroundDecalSet::PLACEMENT_INLETS: {
				const float gw = MAX(road->get_gutter_width(), 0.1f);
				for (const Vector2 &in : road->get_built_inlets()) {
					points.push_back(Vector2(in.x, in.y * (half - 0.5f * gw)));
				}
			} break;
		}

		const bool inlets = set->get_placement() == GroundDecalSet::PLACEMENT_INLETS;
		for (const Vector2 &p : points) {
			if (int(decals.size()) >= max_decals) {
				WARN_PRINT_ONCE("GroundDecalScatter3D: max_decals reached; later sets are left out.");
				break;
			}
			Vector2 size;
			if (inlets) {
				size = Vector2(RoadRelief3D::INLET_LENGTH, MAX(road->get_gutter_width(), 0.1f));
			} else {
				const float t = rng.randf();
				const Vector2 lo = set->get_size_min();
				const Vector2 hi = set->get_size_max();
				size = Vector2(Math::lerp(float(lo.x), float(hi.x), t), Math::lerp(float(lo.y), float(hi.y), Math::lerp(t, float(rng.randf()), 0.5f)));
			}
			float yaw = 0.0f;
			if (!inlets) {
				yaw = set->is_along_road() ? Math::deg_to_rad(set->get_rotation_jitter()) * (2.0f * rng.randf() - 1.0f) : rng.randf() * float(Math::TAU);
			}
			const float z = CLAMP(p.y, -half, half);
			const float h = road->local_height(p.x, z);
			Decal *d = memnew(Decal);
			d->set_size(Vector3(size.x, DECAL_DEPTH, size.y));
			d->set_texture(Decal::TEXTURE_ALBEDO, set->get_albedo_texture());
			d->set_texture(Decal::TEXTURE_NORMAL, set->get_normal_texture());
			d->set_texture(Decal::TEXTURE_ORM, set->get_orm_texture());
			d->set_modulate(set->get_modulate());
			d->set_albedo_mix(set->get_albedo_mix());
			d->set_enable_distance_fade(fade_length > 0.0f);
			d->set_distance_fade_begin(fade_begin);
			d->set_distance_fade_length(fade_length);
			Transform3D local;
			local.basis = Basis(Vector3(0, 1, 0), yaw);
			local.origin = Vector3(p.x, h + 0.25f * DECAL_DEPTH, z);
			d->set_transform(to_road * local);
			d->set_meta(SNAME("_set"), si);
			add_child(d, false, INTERNAL_MODE_BACK);
			decals.push_back(d);
		}
	}
}

PackedVector4Array GroundDecalScatter3D::get_placements() const {
	PackedVector4Array out;
	const RoadRelief3D *road = _road();
	if (road == nullptr) {
		return out;
	}
	const Transform3D from = road->get_global_transform().affine_inverse() * get_global_transform();
	for (const Decal *d : decals) {
		const Vector3 o = from.xform(d->get_transform().origin);
		out.push_back(Vector4(o.x, o.y, o.z, float(int(d->get_meta(SNAME("_set"), 0)))));
	}
	return out;
}

void GroundDecalScatter3D::rebuild() {
	_build();
}

void GroundDecalScatter3D::_set_changed() {
	_queue_build();
}

void GroundDecalScatter3D::set_road_path(const NodePath &p_v) {
	road_path = p_v;
	_queue_build();
}

void GroundDecalScatter3D::set_sets(const TypedArray<GroundDecalSet> &p_v) {
	const Callable cb = callable_mp(this, &GroundDecalScatter3D::_set_changed);
	for (int i = 0; i < sets.size(); i++) {
		Ref<GroundDecalSet> s = sets[i];
		if (s.is_valid() && s->is_connected(CoreStringName(changed), cb)) {
			s->disconnect(CoreStringName(changed), cb);
		}
	}
	sets = p_v;
	for (int i = 0; i < sets.size(); i++) {
		Ref<GroundDecalSet> s = sets[i];
		if (s.is_valid() && !s->is_connected(CoreStringName(changed), cb)) {
			s->connect(CoreStringName(changed), cb);
		}
	}
	_queue_build();
}

void GroundDecalScatter3D::set_seed(int p_v) {
	seed = p_v;
	_queue_build();
}

void GroundDecalScatter3D::set_right_hand_traffic(bool p_v) {
	right_hand_traffic = p_v;
	_queue_build();
}

void GroundDecalScatter3D::set_parked_kerbs(bool p_v) {
	parked_kerbs = p_v;
	_queue_build();
}

void GroundDecalScatter3D::set_fade_begin(float p_v) {
	fade_begin = MAX(p_v, 0.0f);
	_queue_build();
}

void GroundDecalScatter3D::set_fade_length(float p_v) {
	fade_length = MAX(p_v, 0.0f);
	_queue_build();
}

void GroundDecalScatter3D::set_max_decals(int p_v) {
	max_decals = CLAMP(p_v, 0, 16384);
	_queue_build();
}

void GroundDecalScatter3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			// After the road's own first build (its inlets resolve there): deferred.
			dirty = false;
			_queue_build();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			dirty = false;
		} break;
	}
}

void GroundDecalScatter3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("rebuild"), &GroundDecalScatter3D::rebuild);
	ClassDB::bind_method(D_METHOD("get_decal_count"), &GroundDecalScatter3D::get_decal_count);
	ClassDB::bind_method(D_METHOD("get_placements"), &GroundDecalScatter3D::get_placements);
	ClassDB::bind_method(D_METHOD("set_road_path", "path"), &GroundDecalScatter3D::set_road_path);
	ClassDB::bind_method(D_METHOD("get_road_path"), &GroundDecalScatter3D::get_road_path);
	ClassDB::bind_method(D_METHOD("set_sets", "sets"), &GroundDecalScatter3D::set_sets);
	ClassDB::bind_method(D_METHOD("get_sets"), &GroundDecalScatter3D::get_sets);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &GroundDecalScatter3D::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &GroundDecalScatter3D::get_seed);
	ClassDB::bind_method(D_METHOD("set_right_hand_traffic", "enabled"), &GroundDecalScatter3D::set_right_hand_traffic);
	ClassDB::bind_method(D_METHOD("is_right_hand_traffic"), &GroundDecalScatter3D::is_right_hand_traffic);
	ClassDB::bind_method(D_METHOD("set_parked_kerbs", "enabled"), &GroundDecalScatter3D::set_parked_kerbs);
	ClassDB::bind_method(D_METHOD("has_parked_kerbs"), &GroundDecalScatter3D::has_parked_kerbs);
	ClassDB::bind_method(D_METHOD("set_fade_begin", "metres"), &GroundDecalScatter3D::set_fade_begin);
	ClassDB::bind_method(D_METHOD("get_fade_begin"), &GroundDecalScatter3D::get_fade_begin);
	ClassDB::bind_method(D_METHOD("set_fade_length", "metres"), &GroundDecalScatter3D::set_fade_length);
	ClassDB::bind_method(D_METHOD("get_fade_length"), &GroundDecalScatter3D::get_fade_length);
	ClassDB::bind_method(D_METHOD("set_max_decals", "count"), &GroundDecalScatter3D::set_max_decals);
	ClassDB::bind_method(D_METHOD("get_max_decals"), &GroundDecalScatter3D::get_max_decals);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "road_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "RoadRelief3D"), "set_road_path", "get_road_path");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "sets", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("GroundDecalSet")), "set_sets", "get_sets");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "right_hand_traffic"), "set_right_hand_traffic", "is_right_hand_traffic");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "parked_kerbs"), "set_parked_kerbs", "has_parked_kerbs");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_begin", PROPERTY_HINT_RANGE, "0,500,0.1,suffix:m"), "set_fade_begin", "get_fade_begin");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_length", PROPERTY_HINT_RANGE, "0,200,0.1,suffix:m"), "set_fade_length", "get_fade_length");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_decals", PROPERTY_HINT_RANGE, "0,16384,1"), "set_max_decals", "get_max_decals");
}

GroundDecalScatter3D::~GroundDecalScatter3D() {
	decals.clear(); // the children are freed with the node
}
