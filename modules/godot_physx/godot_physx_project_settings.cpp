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
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/simulation/solver_type", PROPERTY_HINT_ENUM, "PGS,TGS"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/simulation/allow_sleep"), true);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/simulation/stabilization"), true);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/simulation/cpu_worker_threads", PROPERTY_HINT_RANGE, U"0,32,1"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/cloth/tearing"), true);
	// Each CPU cloth's step is taken in when the next one begins, not waited for within its own.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/cloth/one_step_late"), false);
	GLOBAL_DEF("physics/physx_3d/cloth/one_step_late.mobile", true);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/streaming/statics_per_step", PROPERTY_HINT_RANGE, U"0,65536,1,or_greater"), 1024);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "physics/physx_3d/simulation/max_depenetration_velocity", PROPERTY_HINT_RANGE, "0,100,0.1,suffix:m/s"), 0.0);
	// Limits on every PhysXFlow3D grid (0: none). Phones: sized by memory traffic (docs/ideas/physx-mobile.md, "Phone sizes").
	GLOBAL_DEF("physics/physx_3d/flow/background_pipelines", true);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/flow/max_blocks_limit", PROPERTY_HINT_RANGE, "0,16384,1,or_greater"), 0);
	GLOBAL_DEF("physics/physx_3d/flow/max_blocks_limit.mobile", 64);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/flow/mobile_resolution_divisor", PROPERTY_HINT_RANGE, "1,4,1"), 2);
	// The gas's cells to a texel of the volumetric maps of the light it blocks, each way (docs/ideas/physx-mobile.md).
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/flow/light_map_cells", PROPERTY_HINT_RANGE, "1,8,1"), 2);
	GLOBAL_DEF("physics/physx_3d/flow/light_map_cells.mobile", 4);
	// The shadow of PhysXFlow3D's fire_light: a lamp among moving things draws it every frame, in two passes or six.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/flow/fire_light_shadows", PROPERTY_HINT_ENUM, "Disabled,Dual Paraboloid,Cube"), 2);
	GLOBAL_DEF("physics/physx_3d/flow/fire_light_shadows.mobile", 1);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/flow/max_steps_per_second", PROPERTY_HINT_RANGE, "0,120,1"), 0);
	GLOBAL_DEF("physics/physx_3d/flow/max_steps_per_second.mobile", 30);
	// What moves the smoke: Flow's grid, or puffs on the CPU (docs/ideas/flow-stand-in-smoke.md).
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/flow/simulation", PROPERTY_HINT_ENUM, "Auto,Flow,Puffs"), 0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/flow/max_puffs", PROPERTY_HINT_RANGE, "16,2048,1,or_greater"), 256);
	GLOBAL_DEF("physics/physx_3d/flow/max_puffs.mobile", 128);
	// Times every PhysXHair3D's lod_strands_per_pixel. Phones: docs/ideas/hair.md, "Fewer strands on phones".
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "physics/physx_3d/hair/strands_per_pixel_scale", PROPERTY_HINT_RANGE, "0.1,4,0.05,or_greater"), 1.0);
	GLOBAL_DEF("physics/physx_3d/hair/strands_per_pixel_scale.mobile", 0.5);
	// The sun's and the sky's light once per strand point (Mobile renderer): docs/ideas/hair.md, "Light per strand point".
	GLOBAL_DEF("physics/physx_3d/hair/light_per_point", false);
	GLOBAL_DEF("physics/physx_3d/hair/light_per_point.mobile", true);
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
