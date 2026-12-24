/**************************************************************************/
/*  water_contact_map.h                                                   */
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

#include "core/math/vector2.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

class PhysicsDirectSpaceState3D;

// Rock contact foam's map (docs/ideas/water.md "Rock contact foam"): a top-down height of the static bodies over a
// square round the camera, measured by rays (a coarse pass, then the full resolution only near the waterline) and
// spread over physics ticks, then turned into the horizontal distance to the nearest place that stands out of the
// water (an exact Euclidean distance transform carrying the nearest seed), the steepness of the face there, and
// the wash over rock tops just under the surface, with the lee behind the rocks and the faces' feet (the impact
// spray's sites). The rays need the physics space, so they stay on the calling thread; all that follows works on
// their heights alone and runs on a worker, and the last whole map stays until the new one is ready.
class WaterContactMap {
public:
	// The waves the lee is worked out for: the direction they travel, their dominant wavelength (m), and whether rocks
	// give a lee at all.
	struct Waves {
		Vector2 travel = Vector2(1, 0);
		float lambda = 1.0f;
		bool shelter = true;
	};
	struct Site {
		Vector2 xz; // world, at the face's foot on the water side
		Vector2 away; // horizontal, out of the face into the water
	};
	struct Map {
		// RGBA8, resolution^2, x along u and z along v: r = distance to the contact / RANGE, g = the face's steepness
		// there (0 beach .. 1 rock face), b = wash over a rock top under the surface, a = the lee's wave-height factor.
		Vector<uint8_t> pixels;
		Vector2 center;
		float extent = 96.0f;
		int resolution = 0;
		int rays = 0;
		int contact_cells = 0;
		bool any = false; // holds a rock face, wash or lee
		Waves waves;
		LocalVector<Site> sites;
	};

	static constexpr float RANGE = 16.0f; // metres of distance the map's red channel spans (the reflected waves reach this far)

	// Starts a measure of the square of p_extent metres at p_center (world xz), p_resolution cells a side, for
	// water at p_level (world y), washing over tops up to p_depth under it.
	void begin(const Vector2 &p_center, float p_extent, int p_resolution, float p_level, float p_depth, uint32_t p_mask);
	// Casts up to p_budget rays, then works the map out on a worker; true at the call that has a new map ready. The
	// worker gets BUILD_STEPS calls, whatever the machine, so a run with fixed steps repeats. p_now: rays and map in
	// this one call.
	bool step(PhysicsDirectSpaceState3D *p_space, int p_budget, const Waves &p_waves, bool p_now);
	// The last map's lee again, for other waves (on the worker; step() has it ready).
	void rebuild_lee(const Waves &p_waves);
	bool is_busy() const { return phase != PHASE_IDLE; }
	bool is_casting() const { return phase == PHASE_COARSE || phase == PHASE_FINE; }
	Vector2 get_measured_center() const { return center; } // of the measure under way
	// Drops what is being measured (a worker still at it finishes for nothing).
	void cancel();

	const Map &get_map() const { return map; } // the last whole one

	~WaterContactMap();

private:
	enum Phase {
		PHASE_IDLE,
		PHASE_COARSE,
		PHASE_FINE,
		PHASE_BUILD,
	};
	static constexpr int STRIDE = 4; // fine cells per coarse cell
	static constexpr int BUILD_STEPS = 8; // the build takes about one; more leave room for a busy machine
	static constexpr float NONE = -1e9f; // nothing within reach under the ray

	Phase phase = PHASE_IDLE;
	Vector2 center;
	float extent = 96.0f;
	int resolution = 384;
	float level = 0.0f;
	float depth = 0.6f;
	uint32_t mask = 0xFFFFFFFF;
	int cursor = 0;
	int rays = 0;
	LocalVector<float> coarse;
	LocalVector<int> fine_blocks; // coarse cells measured at full resolution
	LocalVector<float> height;
	Map map;
	Map building; // the worker's, from _start_build() to _join()
	bool lee_only = false;
	bool dropped = false;
	int build_steps = 0;
	WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;

	float _cast(PhysicsDirectSpaceState3D *p_space, const Vector2 &p_xz);
	void _plan_fine();
	void _start_build(const Waves &p_waves, bool p_lee_only);
	void _build(void *p_userdata);
	void _join();
	void _build_contacts();
	void _build_lee();
	void _build_sites();
};
