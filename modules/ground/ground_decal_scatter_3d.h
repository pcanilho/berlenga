/**************************************************************************/
/*  ground_decal_scatter_3d.h                                             */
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

#include "core/io/resource.h"
#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/texture.h"

class Decal;
class RoadRelief3D;

// One kind of ground mark for GroundDecalScatter3D: its textures, size and where on a street it gathers.
class GroundDecalSet : public Resource {
	GDCLASS(GroundDecalSet, Resource);

public:
	enum Placement {
		PLACEMENT_LANE_CENTER, // oil and coolant drips: the strip between a lane's wheel paths
		PLACEMENT_WHEEL_PATHS, // tyre marks, fatigue cracking, ravelling: where the tyres run
		PLACEMENT_KERB, // grime, litter, leaf stains: swept to the kerbs
		PLACEMENT_ANYWHERE, // patches, stains, gum: over the whole carriageway
		PLACEMENT_INLETS, // a grate or cover on each storm inlet
		PLACEMENT_LANE_JOINTS, // longitudinal cracks and seal lines: the paving joints between lanes
	};

private:
	Placement placement = PLACEMENT_ANYWHERE;
	Ref<Texture2D> albedo_texture;
	Ref<Texture2D> normal_texture;
	Ref<Texture2D> orm_texture;
	Vector2 size_min = Vector2(0.4f, 0.4f); // m, along x across
	Vector2 size_max = Vector2(1.0f, 1.0f);
	float density = 10.0f; // per 100 m of each line (lane, wheel path, kerb, joint), or per 100 m2 anywhere
	float traffic_weight = 0.0f; // 0: the same on any street; 1: density scales with the road's traffic
	float stop_boost = 1.0f; // density multiplier where traffic queues: the approach to each end of the road
	float stop_zone = 20.0f; // m before an end the queue covers
	float rotation_jitter = 10.0f; // degrees about the road's axis
	bool along_road = true; // aligned with the road (marks, cracks); false: any heading (stains, gum)
	Color modulate = Color(1, 1, 1, 1);
	float albedo_mix = 1.0f;

protected:
	static void _bind_methods();

public:
	void set_placement(Placement p_v) { placement = p_v; emit_changed(); }
	Placement get_placement() const { return placement; }
	void set_albedo_texture(const Ref<Texture2D> &p_v) { albedo_texture = p_v; emit_changed(); }
	Ref<Texture2D> get_albedo_texture() const { return albedo_texture; }
	void set_normal_texture(const Ref<Texture2D> &p_v) { normal_texture = p_v; emit_changed(); }
	Ref<Texture2D> get_normal_texture() const { return normal_texture; }
	void set_orm_texture(const Ref<Texture2D> &p_v) { orm_texture = p_v; emit_changed(); }
	Ref<Texture2D> get_orm_texture() const { return orm_texture; }
	void set_size_min(const Vector2 &p_v) { size_min = p_v.max(Vector2(0.01f, 0.01f)); emit_changed(); }
	Vector2 get_size_min() const { return size_min; }
	void set_size_max(const Vector2 &p_v) { size_max = p_v.max(Vector2(0.01f, 0.01f)); emit_changed(); }
	Vector2 get_size_max() const { return size_max; }
	void set_density(float p_v) { density = MAX(p_v, 0.0f); emit_changed(); }
	float get_density() const { return density; }
	void set_traffic_weight(float p_v) { traffic_weight = CLAMP(p_v, 0.0f, 1.0f); emit_changed(); }
	float get_traffic_weight() const { return traffic_weight; }
	void set_stop_boost(float p_v) { stop_boost = MAX(p_v, 0.0f); emit_changed(); }
	float get_stop_boost() const { return stop_boost; }
	void set_stop_zone(float p_v) { stop_zone = MAX(p_v, 0.0f); emit_changed(); }
	float get_stop_zone() const { return stop_zone; }
	void set_rotation_jitter(float p_v) { rotation_jitter = CLAMP(p_v, 0.0f, 180.0f); emit_changed(); }
	float get_rotation_jitter() const { return rotation_jitter; }
	void set_along_road(bool p_v) { along_road = p_v; emit_changed(); }
	bool is_along_road() const { return along_road; }
	void set_modulate(const Color &p_v) { modulate = p_v; emit_changed(); }
	Color get_modulate() const { return modulate; }
	void set_albedo_mix(float p_v) { albedo_mix = CLAMP(p_v, 0.0f, 1.0f); emit_changed(); }
	float get_albedo_mix() const { return albedo_mix; }
};

VARIANT_ENUM_CAST(GroundDecalSet::Placement);

// Grime, stains, cracks and covers scattered over a street by where they really gather (docs/ideas/ground-decals.md),
// as Decal nodes the raster clusters and the path tracer both project. Child of a RoadRelief3D, whose lanes, wheel
// paths, kerbs, inlets and traffic it reads:
// - Drips run down the middle of each lane in a strip under 0.6 m wide and build up where traffic queues (the
//   approach to a junction or a toll), as motorcycle manuals warn riders (Oregon DMV Motorcycle Manual, section 5).
// - Fatigue cracking, ravelling and tyre marks follow the wheel paths, where the loads repeat (FHWA Distress
//   Identification Manual for the LTPP, FHWA-RD-03-031); longitudinal cracks also open along the paving joints.
// - Street dirt lies against the kerbs: 90% within 0.3 m with no parking (Sartor and Boyd 1972, six cities), 58 to 73%
//   within 0.6 m where cars park (Pitt 1979, San Jose): an exponential falloff from the kerb with those scales.
// Positions are a seeded Poisson process along each line (thinned by the stop boost), the same on every run.
class GroundDecalScatter3D : public Node3D {
	GDCLASS(GroundDecalScatter3D, Node3D);

	NodePath road_path = NodePath("..");
	TypedArray<GroundDecalSet> sets;
	int seed = 0;
	bool right_hand_traffic = true; // which lanes approach which end: traffic keeps right (+Z facing +X)
	bool parked_kerbs = false; // cars park along the kerbs: dirt spreads further out
	float fade_begin = 40.0f; // m
	float fade_length = 15.0f; // m
	int max_decals = 512;

	LocalVector<Decal *> decals; // internal children
	bool dirty = true;

	RoadRelief3D *_road() const;
	void _queue_build();
	void _build();
	void _clear();
	void _set_changed();
	// Kerb dirt's falloff from the kerb (m): 90% within 0.3 m without parking, 70% within 0.6 m with it.
	float _kerb_scale() const { return parked_kerbs ? 0.5f : 0.13f; }

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void rebuild();
	int get_decal_count() const { return int(decals.size()); }
	// Each placed decal's centre in the road's frame (x along, y height, z across) and its set's index in w: for tests.
	PackedVector4Array get_placements() const;

	void set_road_path(const NodePath &p_v);
	NodePath get_road_path() const { return road_path; }
	void set_sets(const TypedArray<GroundDecalSet> &p_v);
	TypedArray<GroundDecalSet> get_sets() const { return sets; }
	void set_seed(int p_v);
	int get_seed() const { return seed; }
	void set_right_hand_traffic(bool p_v);
	bool is_right_hand_traffic() const { return right_hand_traffic; }
	void set_parked_kerbs(bool p_v);
	bool has_parked_kerbs() const { return parked_kerbs; }
	void set_fade_begin(float p_v);
	float get_fade_begin() const { return fade_begin; }
	void set_fade_length(float p_v);
	float get_fade_length() const { return fade_length; }
	void set_max_decals(int p_v);
	int get_max_decals() const { return max_decals; }

	~GroundDecalScatter3D();
};
