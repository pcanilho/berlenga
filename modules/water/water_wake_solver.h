/**************************************************************************/
/*  water_wake_solver.h                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "water_fft_rows.h"

#include "core/math/vector2.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/rid.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/variant.h"

class RenderingDevice;

// GPU side of the moving wake grid (see water_wake.glsl). Methods run on the
// render thread, or synchronously on a private device when headless -- the
// same arrangement as WaterSolverGPU / SkinnedClothSolverGPU.
class WaterWakeSolverGPU : public RefCounted {
	GDSOFTCLASS(WaterWakeSolverGPU, RefCounted);

public:
	static constexpr int MAX_SOURCES = 48; // a tick
	static constexpr int MAX_TICKS = 8; // a dispersive step's (water_wake.glsl's MAX_TICKS)

	RenderingDevice *rd = nullptr;
	bool local = false;
	SafeFlag built;

	RID shader, pipeline;
	RID buf_params, buf_state_a, buf_state_b, buf_sources;
	RID tex_height;
	RID uset_atob, uset_btoa;
	bool a_is_current = true;
	int n = 0;

	// Dispersive mode (eWave): the field goes through a complex FFT (the
	// ocean's shared-memory row FFT), the mode step, and back.
	bool dispersive = false;
	RID shader_modes, pipeline_modes;
	WaterFFTRows fft_rows;
	RID buf_spec_a, buf_spec_b, buf_spec_c, buf_fft_rows_params, buf_fft_cols_params, buf_dummy_in, buf_dummy_out;
	RID uset_post, uset_rows, uset_cols, uset_modes;

	// Last readback: heights (m) on the grid, and the grid origin (world xz
	// of cell 0's corner) they were computed at.
	Mutex cache_mtx;
	Vector<float> height_cache;
	float height_top = 0.0f; // the highest of them
	Vector2 cache_origin;

	void rt_compile(Ref<WaterWakeSolverGPU> p_self);
	void rt_build(Ref<WaterWakeSolverGPU> p_self, int p_n, bool p_dispersive);
	// p_params: packed as the shader's Params; p_sources: 8 floats per tick
	// (MAX_TICKS of them), then 8 per source;
	// p_modes: water_wake_modes.glsl's push constants (dispersive only).
	void rt_step(Ref<WaterWakeSolverGPU> p_self, PackedByteArray p_params, PackedFloat32Array p_sources, PackedByteArray p_modes, Vector2 p_origin, bool p_readback);
	void rt_on_readback(const PackedByteArray &p_data, Ref<WaterWakeSolverGPU> p_self, Vector2 p_origin);
	void rt_free(Ref<WaterWakeSolverGPU> p_self);
	void rt_free_buffers();
};

// Front end: one moving wake grid. Once per physics tick, queue_tick() with
// the world position it should be centered on; flush() runs the GPU step of
// the ticks queued since the last one.
class WaterWakeSolver {
	Ref<WaterWakeSolverGPU> gpu;
	void _dispatch(const Callable &p_call) const;

	int n = 128;
	float size = 32.0f;
	bool dispersive = false;
	bool have_origin = false;
	Vector2i origin_cell; // grid origin in whole cells of the world
	int readback_ticks = 0; // since the heights were last read back
	uint64_t steps = 0;

public:
	struct Source {
		Vector2 world_xz;
		float radius = 0.5f;
		float depth = 0.1f;
		float foam = 0.0f; // foam churned in per second at the center (1 = fully white)
		bool drift = false; // foam-only: pushed out from the hull's line with the hull's foam, else stays put
	};

	bool is_available() const { return gpu.is_valid() && gpu->rd != nullptr; }
	bool is_built() const { return is_available() && gpu->built.is_set(); }

	// p_dispersive: deep-water dispersion (eWave) instead of the wave
	// equation at one speed; the cells then round up to a power of two, the
	// size growing with them to keep the cell size.
	void build(int p_cells, float p_size, bool p_dispersive = false);
	bool is_dispersive() const { return dispersive; }
	struct Tick {
		float delta = 0.0f;
		Vector2 center;
		Vector<Source> sources;
		float wave_speed = 2.2f; // m/s, wave equation only
		float damping = 0.25f; // per second
		float border_damping = 8.0f; // per second
		float border_width = 4.0f; // cells
		float foam_persistence = 4.0f; // seconds foam takes to fade (to 1/e)
		float foam_slope = 0.3f; // wave slope past which wake waves foam
		float foam_slope_gain = 4.0f; // how much per second
		Vector2 bow;
		Vector2 stern;
		float foam_spread = 0.0f; // m/s foam is pushed out from the bow-stern line
		float foam_spread_falloff = 1.0f; // m it fades over
		float hull_half_beam = 1.0f;
		float hull_foam = 0.0f; // churned per second (at the bow) into a band just outside the half-beam
		PackedFloat32Array hull_profile;
	};

	// A drawn frame's ticks take one GPU step: its waves turn by the whole
	// time at once, exactly, about a dip that moves from the first tick's
	// place to the last's. A tick that doesn't fit (the wave equation, a hull
	// that has moved too far for that line, a full queue) steps what waits first.
	void queue_tick(const Tick &p_tick);
	void flush();
	uint64_t get_step_count() const { return steps; } // GPU steps so far

private:
	Vector<Tick> queued;

public:
	int get_cells() const { return n; }
	float get_size() const { return size; }
	float get_cell_size() const { return size / n; }
	// World xz of the grid's corner (cell 0), as last stepped.
	Vector2 get_origin() const { return Vector2(origin_cell) * get_cell_size(); }
	RID get_height_texture_rd_rid() const;
	// Height (m) at world xz from the last readback (a few frames behind); 0
	// outside the grid. The weight fades to 0 toward the grid's edge.
	float sample_height(const Vector2 &p_world_xz) const;
	// The highest the wake stands (m, 0 or more), from the same readback.
	float get_highest() const;

	WaterWakeSolver();
	~WaterWakeSolver();
};
