/**************************************************************************/
/*  snow_powder_cloud_3d.h                                                */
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

#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"

// The powder cloud's look (docs/ideas/snow.md, follow-up 23): a fast dry avalanche's front blows snow into the air
// (SnowAvalanche3D works out where and how much, and what settles back); this draws it with NVIDIA Flow as a heavy
// gas through a pool of sphere emitters on the front, in a PhysXFlow3D of its own that rests on the terrain and
// drifts with the weather's wind. It talks to the PhysX module by class and property names only, so the snow module
// builds and runs without it: then there is no cloud to see, and everything else is the same.
class SnowPowderCloud3D : public Node3D {
	GDCLASS(SnowPowderCloud3D, Node3D);

public:
	struct Source {
		Vector3 position;
		Vector3 velocity;
		float rate = 0.0f; // kg/s into the air
		float radius = 2.0f; // m
	};

private:
	bool enabled = true;
	int max_sources = 24;
	float smoke_per_kg = 0.05f; // emitter smoke per kg/s
	float mass_extinction = 0.0f; // m2/kg; over 0 the smoke is measured from it instead of smoke_per_kg
	float heaviness = 0.8f; // Flow smoke_buoyancy = -this (3-10 kg/m3 of suspended snow against air's 1.2)
	float updraft = 0.3f; // share of the front's speed blown up out of it (the eruption current)
	Color color = Color(0.98, 0.99, 1.0);
	float cell_size = 0.75f; // m, the Flow grid (set before the first feed)
	int max_blocks = 2048;
	float divergence = 3.0f; // emitter divergence: the powder front erupts; a spindrift lip only lets go
	NodePath terrain_path;

	Node3D *flow = nullptr; // a PhysXFlow3D, when the PhysX module has Flow
	LocalVector<Node3D *> emitters;
	bool tried = false;
	int active = 0;

	void _build();

protected:
	static void _bind_methods();

public:
	// Called by the avalanche every physics frame with the front's sources (empty: the cloud just drifts and fades).
	void feed(const LocalVector<Source> &p_sources);
	bool has_flow() const { return flow != nullptr; }
	Node3D *get_flow() const { return flow; }
	int get_active_sources() const { return active; }
	void set_terrain_path(const NodePath &p_path);
	NodePath get_terrain_path() const { return terrain_path; }

	void set_enabled(bool p_enable) { enabled = p_enable; }
	bool is_enabled() const { return enabled; }
	void set_max_sources(int p_count) { max_sources = CLAMP(p_count, 1, 32); }
	int get_max_sources() const { return max_sources; }
	void set_smoke_per_kg(float p_value) { smoke_per_kg = MAX(p_value, 0.0f); }
	float get_smoke_per_kg() const { return smoke_per_kg; }
	void set_mass_extinction(float p_value) { mass_extinction = MAX(p_value, 0.0f); }
	float get_mass_extinction() const { return mass_extinction; }
	void set_heaviness(float p_value);
	float get_heaviness() const { return heaviness; }
	void set_updraft(float p_value) { updraft = MAX(p_value, 0.0f); }
	float get_updraft() const { return updraft; }
	void set_color(const Color &p_color);
	void set_divergence(float p_value) { divergence = p_value; }
	void set_grid(float p_cell_size, int p_max_blocks) { cell_size = MAX(p_cell_size, 0.05f); max_blocks = MAX(p_max_blocks, 16); }
	Color get_color() const { return color; }
};
