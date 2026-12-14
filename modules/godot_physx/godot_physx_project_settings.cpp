/**************************************************************************/
/*  godot_physx_project_settings.cpp                                      */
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

#include "godot_physx_project_settings.h"

#include "core/config/project_settings.h"

void GodotPhysXProjectSettings::register_settings() {
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/simulation/enhanced_determinism"), false);
	// Collision meshes (concave and convex shapes): cooked on the thread that loads them rather than the main thread,
	// and the cooked meshes kept in user://physx_cooked/ for the next run (GodotPhysXCookCache).
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/cooking/cook_on_loading_threads"), true);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/cooking/disk_cache"), true);
	// The water surface's shader compiles in only the features each node uses (a lighter compile; same picture).
	// Off: every node compiles every feature.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/shader_feature_variants"), true);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/simulation/solver_type", PROPERTY_HINT_ENUM, "PGS,TGS"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/simulation/allow_sleep"), true);
	// The ocean FFT: each line's whole transform in shared memory, two dispatches a step (water_fft_rows.glsl);
	// off = one dispatch per butterfly stage (water_fft.glsl). The same field either way.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/shared_memory_fft"), false); // on once timed on a GPU
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/breakers_thread"), true);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/breakers_gpu"), false); // on once the 4090 judges it
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/water/breakers_gpu_samples", PROPERTY_HINT_RANGE, "2,32,1"), 8);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/breakers_gpu_root"), false); // with breakers_gpu; on once judged
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/breakers_gpu_splash"), false); // with breakers_gpu; on once judged
	// Metres between the lips' cross-sections along a crest (finer: smoother lips, more rings to build).
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "physics/physx_3d/water/breakers_crest_spacing", PROPERTY_HINT_RANGE, "0.05,0.5,0.01"), 0.2);
	// PhysXLiveWater3D solves its pipes on the GPU (live_water.glsl) and reads the water back a tick behind; off =
	// on the CPU. The same water either way. Streaming areas stay on the CPU.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/live_water_gpu"), false); // on once timed on a GPU
	// The water flow bakes (sea and lake currents, rivers round rocks): multigrid-preconditioned conjugate
	// gradients (flow_poisson.h); off = the older SOR sweeps. The same flow either way.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/multigrid_flow"), true);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/simulation/stabilization"), true);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/simulation/cpu_worker_threads", PROPERTY_HINT_RANGE, U"0,32,1"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/cloth/tearing"), true);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/streaming/statics_per_step", PROPERTY_HINT_RANGE, U"0,65536,1,or_greater"), 1024);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "physics/physx_3d/simulation/max_depenetration_velocity", PROPERTY_HINT_RANGE, "0,100,0.1,suffix:m/s"), 0.0);
#ifdef GODOT_PHYSX_GPU
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/simulation/gpu_dynamics"), true);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/soft_body/mode", PROPERTY_HINT_ENUM, "Auto,CPU,GPU"), 0);
#else
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/soft_body/mode", PROPERTY_HINT_ENUM, "Auto,CPU"), 0);
#endif
}

void GodotPhysXProjectSettings::read_settings() {
	enhanced_determinism = GLOBAL_GET("physics/physx_3d/simulation/enhanced_determinism");
#ifdef GODOT_PHYSX_GPU
	gpu_dynamics = GLOBAL_GET("physics/physx_3d/simulation/gpu_dynamics");
#endif
	solver_type = GLOBAL_GET("physics/physx_3d/simulation/solver_type");
	allow_sleep = GLOBAL_GET("physics/physx_3d/simulation/allow_sleep");
	stabilization = GLOBAL_GET("physics/physx_3d/simulation/stabilization");
	cpu_worker_threads = GLOBAL_GET("physics/physx_3d/simulation/cpu_worker_threads");
	max_depenetration_velocity = GLOBAL_GET("physics/physx_3d/simulation/max_depenetration_velocity");
	soft_body_mode = GLOBAL_GET("physics/physx_3d/soft_body/mode");
	statics_per_step = GLOBAL_GET("physics/physx_3d/streaming/statics_per_step");
}
