/**************************************************************************/
/*  physx_water_bubbles_3d.h                                              */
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

#include "core/math/random_number_generator.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h"

class GPUParticles3D;
class PhysXWaterSurface3D;

// Air bubbles in the water (docs/ideas/water.md, "Bubbles"): air trapped where bodies break the surface, drawn down by
// a body falling in, blown out by a propeller and breathed out by a swimmer, rising at their measured terminal speed
// and growing as the pressure falls, until they reach the surface. One GPUParticles3D of small spheres, each shaded as
// an air pocket seen from the water (a total internal reflection rim, the view through its middle), which raster and
// the path tracer both draw.
//
// Sources, each Node3D in the world_contact group and each body carrying a PhysXBuoyancy3D, in the water of
// water_surface_path:
// - Breaking the surface: once the water runs past the body fast for its width (the Froude onset the white water
//   uses, WaterBodyContacts::foam_for), entrainment_rate bubbles a second for each square metre of its cross-section.
// - Falling in: a burst for the air the cavity behind it closes on (entry_bubbles at a 5 m/s entry of a 0.3 m body),
//   and the cavity's air along its path while it still sinks fast.
// - A PhysXBoat3D's propeller: propeller_rate a second at full thrust, in its wash.
// - Breathing out: a body with the meta "bubble_breath" true, wholly under water, breathes out a tidal volume every
//   breath_period at its top.
// Sizes follow the measured spectra (Deane and Stokes 2002): radius^-3/2 below the Hinze scale (1 mm), radius^-10/3
// above it; a breath's by the volume they carry. Rise speed: the smaller of a solid sphere's terminal speed (natural water's surfactants immobilise the
// interface: Schiller and Naumann 1933's drag, Clift, Grace and Weber 1978) and Mendelson's 1967 wave analogy for
// deformed and cap bubbles.
class PhysXWaterBubbles3D : public Node3D {
	GDCLASS(PhysXWaterBubbles3D, Node3D);

	NodePath water_surface_path = NodePath("..");
	int max_bubbles = 2048;
	float entrainment_rate = 600.0f; // bubbles per second per m2 of a body's cross-section, at full churn
	int entry_bubbles = 160; // burst for a 0.3 m body falling in at 5 m/s
	float propeller_rate = 300.0f; // per second at full thrust
	float breath_period = 4.0f; // s (15 breaths a minute at rest)
	float breath_volume = 0.5f; // litres at the surface (an adult's tidal volume)
	float min_radius = 0.0005f; // m: smaller ones read only as the plume under foam (the water shader's bubbles_under())
	float max_radius = 0.005f; // m, entrained; breath reaches four times it

	struct Tracked {
		Vector3 position;
		bool had_position = false;
		bool in_water = false; // the body crossed or lay in the surface last tick
		float entry_time = -1.0f; // seconds since it fell in (<0: not falling in)
		float entry_speed = 0.0f;
		float breath_clock = 0.0f;
		float carry = 0.0f; // fractional bubbles owed
	};
	HashMap<ObjectID, Tracked> tracked;
	ObjectID water_id;
	GPUParticles3D *particles = nullptr; // internal child
	Ref<ShaderMaterial> draw_material; // fed the water's light and medium every tick (raster reflection)
	Ref<RandomNumberGenerator> rng;
	int emitted_total = 0;
	LocalVector<ObjectID> floaters; // PhysXBuoyancy3D nodes
	LocalVector<ObjectID> boats; // PhysXBoat3D nodes
	float scan_clock = 0.0f;

	PhysXWaterSurface3D *_water() const;
	void _build();
	void _physics_step(double p_delta);
	float _sample_radius(bool p_breath);
	void _emit(PhysXWaterSurface3D *p_water, const Vector3 &p_pos, float p_radius, const Vector3 &p_drift);
	int _take(Tracked &r_t, float p_count);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The terminal rise speed (m/s) of an air bubble of radius p_radius (m) in natural water at 15 C.
	static float rise_speed(float p_radius);
	// Its radius at depth p_depth (m) for p_radius at the surface: Boyle's law, r ~ p^-1/3.
	static float radius_at_depth(float p_radius, float p_depth);

	void set_water_surface_path(const NodePath &p_path);
	NodePath get_water_surface_path() const { return water_surface_path; }
	void set_max_bubbles(int p_count);
	int get_max_bubbles() const { return max_bubbles; }
	void set_entrainment_rate(float p_rate) { entrainment_rate = MAX(p_rate, 0.0f); }
	float get_entrainment_rate() const { return entrainment_rate; }
	void set_entry_bubbles(int p_count) { entry_bubbles = MAX(p_count, 0); }
	int get_entry_bubbles() const { return entry_bubbles; }
	void set_propeller_rate(float p_rate) { propeller_rate = MAX(p_rate, 0.0f); }
	float get_propeller_rate() const { return propeller_rate; }
	void set_breath_period(float p_seconds) { breath_period = MAX(p_seconds, 0.5f); }
	float get_breath_period() const { return breath_period; }
	void set_breath_volume(float p_litres) { breath_volume = MAX(p_litres, 0.0f); }
	float get_breath_volume() const { return breath_volume; }
	void set_min_radius(float p_radius) { min_radius = CLAMP(p_radius, 0.0001f, max_radius); }
	float get_min_radius() const { return min_radius; }
	void set_max_radius(float p_radius) { max_radius = MAX(p_radius, min_radius); }
	float get_max_radius() const { return max_radius; }

	// Bubbles emitted since the node entered the tree (for tests).
	int get_emitted_count() const { return emitted_total; }
	// Emits one bubble of radius p_radius at p_position (a script's own source: a leak, a vent).
	void emit_bubble(const Vector3 &p_position, float p_radius);

	PhysXWaterBubbles3D();
};
