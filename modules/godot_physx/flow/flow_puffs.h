/**************************************************************************/
/*  flow_puffs.h                                                          */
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

#include "flow_backend.h"

#include "core/math/random_pcg.h"
#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/material.h"
#include "scene/resources/multimesh.h"

class MultiMeshInstance3D;
class PhysicsDirectSpaceState3D;
class PhysXFlow3D;

// Smoke for a GPU that can't run Flow: the gas as a few hundred puffs moved on the CPU, fed by the same emitters and
// settings as Flow's grid (docs/ideas/flow-stand-in-smoke.md). Each puff is a slice of an integral plume model (Morton,
// Taylor and Turner 1956; in wind, the entrainment of Devenish et al. 2010): it mixes in air as it moves against it, which widens,
// slows and thins it, and its smoke is conserved, so the plume's shape and opacity follow from the settings. Drawn as
// six-way lit billboards whose optical depth is the puff's own, which also cast the smoke shadows.
class FlowPuffs {
public:
	struct Look {
		static constexpr int RAMP_POINTS = 8;
		Color smoke[RAMP_POINTS]; // linear, by temperature: the light one scatter keeps
		Color glow[RAMP_POINTS]; // linear; a: how much of the lit smoke it replaces
		float temperature_range = 2.0f;
		float anisotropy = 0.4f;
		float strength = 1.0f; // of the scattered light
		bool cast_shadows = true;
	};

	// Counted, for get_stats().
	struct Stats {
		int puffs = 0;
		AABB bounds;
		float smoke = 0.0f; // units of smoke times m3
		double step_ms = 0.0; // CPU, moving them
	};

private:
	struct Puff {
		Vector3 position;
		Vector3 velocity;
		Vector3 eddy; // velocity of the turbulence carrying it, on top of the plume's own
		float volume = 0.0f; // m3
		float interval = 0.0f; // seconds of the source it holds: its length along the plume is speed times this
		float min_speed = 0.0f; // m/s, the least that length is taken at
		float smoke = 0.0f; // the concentrations, in Flow's units
		float temperature = 0.0f;
		float fuel = 0.0f;
		float radius = 0.0f; // m
		float stretch = 1.0f; // its length over its radius, as drawn
		float age = 0.0f;
		float angle = 0.0f;
		float spin = 0.0f;
		float floor = -1e9f; // height of the ground under it
		uint32_t variant = 0;
		uint32_t phase = 0; // staggers its ray and its shading
		float depth = 0.0f; // optical depth through its middle, as drawn
		float lit[6] = { 1, 1, 1, 1, 1, 1 }; // light the others leave it from +x, +y, +z, -x, -y, -z (world)
	};
	struct Source {
		float time = 0.0f; // since its last puff
		uint64_t seen = 0;
	};

	LocalVector<Puff> puffs;
	HashMap<ObjectID, Source> sources;
	RandomPCG rng;
	uint64_t steps = 0;
	Stats stats;
	MultiMeshInstance3D *instance = nullptr;
	Ref<MultiMesh> multimesh;
	Ref<ShaderMaterial> material;
	Vector<float> buffer;
	LocalVector<Pair<float, uint32_t>> order; // back to front

	void _emit(const FlowBackend::Emitter &p_emitter, Source &r_source, const FlowBackend::Settings &p_settings, const Vector3 &p_wind, float p_delta, uint32_t p_max);
	void _burn(Puff &r_puff, const FlowBackend::Settings &p_settings, float p_delta) const;
	void _update_radius(Puff &r_puff) const;
	void _shade();
	void _create(PhysXFlow3D *p_owner);

public:
	// One frame: new puffs from the emitters (p_ids: a key each, in the same order), motion, mixing and fading.
	void step(PhysXFlow3D *p_owner, const LocalVector<FlowBackend::Emitter> &p_emitters, const LocalVector<ObjectID> &p_ids, const FlowBackend::Settings &p_settings, PhysicsDirectSpaceState3D *p_space, uint32_t p_mask, float p_extinction, float p_delta, uint32_t p_max);
	void draw(PhysXFlow3D *p_owner, const Look &p_look, const Vector3 &p_eye);
	void clear();
	bool is_empty() const { return puffs.is_empty(); }
	const Stats &get_stats() const { return stats; }
	// The gas at a point, in Flow's units (as PhysXFlow3D's CPU copy of its grid).
	float sample(const Vector3 &p_position, bool p_temperature) const;

	static void free_shared(); // the baked sheets and the shader

	~FlowPuffs();
};
