/**************************************************************************/
/*  render_raytracing_volumes.h                                           */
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

#include "core/math/color.h"
#include "core/math/vector3.h"
#include "core/math/vector3i.h"
#include "core/os/mutex.h"
#include "core/templates/safe_refcount.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"

// Simulated gas the path tracer renders (raytracing_volume_inc.glsl): a sparse block atlas in
// NVIDIA Flow's layout, published every frame from the render thread by whatever simulates it
// (modules/godot_physx PhysXFlow3D), before the trace (a pre-opaque compositor callback), and
// valid until the frame's compositor effects end.
struct RTSparseVolume {
	RID density; // 3D texture: r temperature, a smoke
	RID table; // storage buffer: the sparse table
	uint32_t level[40] = {}; // NvFlowSparseLevelParams of the density level
	Vector3 world_min; // simulation units
	Vector3 world_max;
	Vector3 block_size; // simulation units
	int layer = 0;
	float units_per_meter = 1.0;
	float extinction = 4.0; // per meter at smoke density 1
	float albedo = 0.9; // single scattering albedo
	float anisotropy = 0.3; // Henyey-Greenstein g
	float density_majorant = 1.0; // smoke density the extinction is clamped at
	uint64_t version = 0; // changes with the gas, unique among simulations: the same one again keeps the blocks' majorants (0: always new)
	Color smoke_color = Color(1, 1, 1);
	float emission_scale = 0.0; // the heat ramp's radiance scale (the gas emits it times its extinction); 0: not emissive
	float temperature_range = 1.0;
	bool emission_proxy_light = false; // a light stands in for the glow's lighting (PhysXFlow3D.fire_light): the glow then shows only to camera and mirror rays
	Color heat_ramp[8];
	// Heat shimmer (rt_volume_bend): camera rays bend through the hot air. Kelvin above the air at a temperature
	// of temperature_range (0: off), the air's kelvin, rms sub-grid temperature fluctuation as a share of the
	// excess, and the simulation's time (seconds) moving that turbulence.
	float shimmer_kelvin = 0.0;
	float shimmer_air_kelvin = 288.15;
	float shimmer_turbulence = 0.0;
	float shimmer_time = 0.0;
};

// A dense grid of density in a box, for media simulated on small grids of their own (waterfall mist,
// PhysXWaterMist3D): up to MAX_BOXES boxes, each a slab of one shared atlas texture stacked along z
// (density in r and a, a zero texel between slabs).
struct RTDenseBox {
	Vector3 origin; // world meters, the box's min corner
	float cell = 1.0; // meters per texel
	Vector3i size; // texels
	int atlas_z = 0; // first slab texel along the atlas's z
	float max_density = 1.0; // the box's densest texel: rays step through it by this
};

struct RTDenseVolumes {
	static constexpr int MAX_BOXES = 5;
	RID texture; // RenderingServer texture (Texture3D), resolved to its RD texture by the trace
	LocalVector<RTDenseBox> boxes;
	float extinction = 0.5; // per meter at density 1
	float albedo = 0.99;
	float anisotropy = 0.8;
	float max_density = 1.0; // the densest texel of all boxes: density is clamped to it
	Color color = Color(1, 1, 1);
};

class RTVolumes {
	static RTSparseVolume volume;
	static bool present;
	static RTDenseVolumes dense;
	static Mutex dense_mutex;
	static SafeNumeric<uint64_t> last_seen_usec; // When a volume was last published; 0 never.
	static SafeNumeric<uint64_t> last_simulated_usec; // When a simulated one was.

public:
	// Render thread. One volume per frame for now (the largest simulation in view).
	static void set_volume(const RTSparseVolume &p_volume);
	static void clear();
	static bool get_volume(RTSparseVolume &r_volume);
	// Any thread; kept until replaced. Traced on frames with no simulated volume published (a frame
	// with one traces that instead).
	static void set_dense(const RTDenseVolumes &p_dense);
	static bool get_dense(RTDenseVolumes &r_dense);
	// Whether a volume (simulated or dense) was published within ELISION_WINDOW_USEC, for RT_FLAG_SCENE_NO_VOLUME. Does
	// not consume the frame's volume. The window is long because each change builds a pipeline variant, and one unused
	// for 20 s is freed: smoke that stops and starts again must find its own still in use.
	static constexpr uint64_t ELISION_WINDOW_USEC = 300 * 1000000ull;
	static bool seen_recently();
	// The same for simulated gas alone, for RT_FLAG_SCENE_NO_SIMULATED_GAS.
	static bool simulated_seen_recently();
};
