/**************************************************************************/
/*  ground_ripples_gpu.h                                                  */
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

#include "ground_ripples.h"

#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/rid.h"
#include "core/variant/variant.h"

class RenderingDevice;

// The sand ripple automaton (GroundRipples::step_field) as a compute pass (ground_ripples.glsl), for
// GroundSurface3D's ground/ripples/step_mode 2. The main thread hands over the window's heights and mask with the
// steps owed; the render thread runs them and reads the heights back asynchronously; the main thread takes them on
// a later frame (so a step lands a frame or more behind, as with the worker mode).
class GroundRipplesGPU : public RefCounted {
	GDCLASS(GroundRipplesGPU, RefCounted);

public:
	static bool is_available();

	GroundRipplesGPU();
	~GroundRipplesGPU();
	// Frees the GPU objects on the render thread (waits for it). Call before dropping the last reference.
	void shutdown();

	// Main thread. Runs p_q.size() steps (m each) over p_h with p_mask, wind p_wind (unit), the automaton's
	// constants from p_params. p_ticket comes back with the heights. p_sync: wait and read back now (tests).
	void run(const PackedFloat32Array &p_h, const PackedFloat32Array &p_mask, int p_n, const GroundRipples &p_params, const PackedFloat32Array &p_q, Vector2 p_wind, uint64_t p_ticket, bool p_sync = false);
	// The heights of the last run read back, and its ticket; false until they land.
	bool take(PackedFloat32Array &r_h, uint64_t &r_ticket);
	bool is_busy() const;

	// For a bench: grows a field on the CPU from p_seed (p_grow steps), then runs p_steps more both on the CPU
	// (step_field) and here, with a mask of patchy sand. Returns rms and max of the difference (m), the field's own
	// rms (m), each one's dominant wavelength (m), the time each took (ms; the GPU's includes its read back), and
	// images of both fields and of the difference (same scale).
	Dictionary compare_with_cpu(int p_n, int p_grow, int p_steps, int p_seed);

protected:
	static void _bind_methods();

private:
	RenderingDevice *rd = nullptr;
	RID shader;
	RID pipeline;
	RID buf_h;
	RID buf_t;
	RID buf_mask;
	RID uset;
	int n = 0;
	bool compiled = false;
	bool failed = false;

	mutable Mutex mutex;
	bool busy = false; // a run posted and not yet read back
	bool ready = false;
	PackedFloat32Array result;
	uint64_t result_ticket = 0;

	void _rt_compile();
	void _rt_ensure(int p_n);
	void rt_run(const PackedFloat32Array &p_h, const PackedFloat32Array &p_mask, int p_n, const PackedFloat32Array &p_consts, const PackedFloat32Array &p_q, Vector2 p_wind, uint64_t p_ticket, bool p_sync);
	void rt_on_read(const PackedByteArray &p_data, uint64_t p_ticket);
	void rt_free();
};
