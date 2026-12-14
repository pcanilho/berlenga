/**************************************************************************/
/*  live_water_gpu.h                                                      */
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

#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/rid.h"
#include "core/variant/variant.h"

class RenderingDevice;

// PhysXLiveWater3D's solver on the GPU (live_water.glsl; project setting physics/physx_3d/water/live_water_gpu). The
// state lives on the GPU between ticks; each physics tick the main thread posts its substeps with whatever changed
// (ground, bodies, sources, poured water), the render thread runs them in one compute list and reads the state back
// asynchronously, and the main thread takes the newest state on a later tick for drawing, queries and wetness (so
// the CPU's copy runs a few ticks behind the water, as Fluid Frenzy's and other GPU water's readbacks do).
class LiveWaterGPU : public RefCounted {
	GDSOFTCLASS(LiveWaterGPU, RefCounted);

public:
	// The per-tick constants, flat (run()'s p_params).
	enum Param {
		P_DT, // substep (s)
		P_CELL,
		P_ACCEL,
		P_KEEP,
		P_RAIN, // m of rain minus soaking a substep
		P_FOAM_SPEED,
		P_FLAGS, // 1 open edges, 4 rain or soaking
		P_STEPS,
		P_COUNT,
	};

	static bool is_available();

	LiveWaterGPU();
	~LiveWaterGPU();
	// Frees the GPU objects on the render thread (waits for it).
	void shutdown();

	// Main thread. p_ground: the ground (local y, NO_GROUND = hole), sent when it changed (else empty). p_state: depth,
	// velocity (x, z interleaved) and foam, 4 n floats, sent to start over from them (else empty: the GPU keeps its
	// own); p_zero_flux with it starts the pipes from rest. p_occupied: bodies' heights (empty = none). p_inflow: the
	// sources' m/s per cell, sent when it changed. p_added: poured water (m) since the last tick (empty = none).
	// p_sync: run and read back now (tests: the CPU copy is then the water itself).
	void run(int p_nx, int p_nz, const PackedFloat32Array &p_params, const PackedFloat32Array &p_ground, const PackedFloat32Array &p_state, bool p_zero_flux, const PackedFloat32Array &p_occupied, const PackedFloat32Array &p_inflow, const PackedFloat32Array &p_added, uint64_t p_ticket, bool p_sync);
	// The newest state read back (depth n, velocity 2 n, foam n, then each cell's loss of that run) and its ticket, and
	// the volume (m^3) every run read back since the last take lost over the edges; false until a new one lands.
	bool take(PackedFloat32Array &r_state, uint64_t &r_ticket, double &r_lost);
	bool has_failed() const { return failed; }

private:
	RenderingDevice *rd = nullptr;
	RID shader;
	RID pipeline;
	RID buf_ground, buf_state, buf_flux, buf_occupied, buf_inflow, buf_added;
	RID uset;
	int nx = 0;
	int nz = 0;
	bool compiled = false;
	bool failed = false;

	mutable Mutex mutex;
	bool ready = false;
	PackedFloat32Array result;
	uint64_t result_ticket = 0;
	double lost_since_take = 0.0;

	void _rt_compile();
	void _rt_ensure(int p_nx, int p_nz);
	void _rt_free_buffers();
	void rt_run(int p_nx, int p_nz, const PackedFloat32Array &p_params, const PackedFloat32Array &p_ground, const PackedFloat32Array &p_state, bool p_zero_flux, const PackedFloat32Array &p_occupied, const PackedFloat32Array &p_inflow, const PackedFloat32Array &p_added, uint64_t p_ticket, bool p_sync);
	void rt_on_read(const PackedByteArray &p_data, uint64_t p_ticket);
	void rt_free();
};
