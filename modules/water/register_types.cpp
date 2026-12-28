/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "oasis_springs_3d.h"
#include "physx_boat_3d.h"
#include "physx_buoyancy_3d.h"
#include "physx_live_water_3d.h"
#include "physx_river_3d.h"
#include "physx_sea_cave_water_3d.h"
#include "physx_water_bubbles_3d.h"
#include "physx_water_mist_3d.h"
#include "physx_water_pusher_3d.h"
#include "physx_water_spray_3d.h"
#include "physx_water_surface_3d.h"
#include "physx_water_wake_3d.h"
#include "physx_waterfalls_3d.h"
#include "water_raster_reflections.h"
#include "water_ripple_probe.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

// The water nodes need no PhysX SDK: they draw through the RenderingServer and RenderingDevice and push bodies through
// PhysicsServer3D, so they build on every platform (Android and iOS included), with or without the PhysX module.
// Their class and setting names keep the "PhysX" prefix they were published under, so scenes and projects load as before.
void initialize_water_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	// The water surface's shader compiles in only the features each node uses (a lighter compile; same picture).
	// Off: every node compiles every feature.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/shader_feature_variants"), true);
	// The sea's uniforms that keep still become constants, in a second shader compiled behind the scenes: a phone's GPU has
	// few registers to spare for features a scene never uses.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/settled_uniforms"), false);
	GLOBAL_DEF("physics/physx_3d/water/settled_uniforms.mobile", true);
	// The ocean FFT: each line's whole transform in shared memory, two dispatches a step (water_fft_rows.glsl);
	// off = one dispatch per butterfly stage (water_fft.glsl). The same field either way.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/shared_memory_fft"), true); // on since the 4090 A/B (22 Dec)
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/breakers_thread"), true);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/breakers_gpu"), true);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/water/breakers_gpu_samples", PROPERTY_HINT_RANGE, "2,32,1"), 8);
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/breakers_gpu_root"), false); // with breakers_gpu; on once judged
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/breakers_gpu_splash"), false); // with breakers_gpu; on once judged
	// The light-space caustics map every water surface redraws as its waves move: a phone's memory bandwidth and
	// tiling can't take the full size (32 MB written a frame).
	GLOBAL_DEF(PropertyInfo(Variant::INT, "physics/physx_3d/water/caustics_map_size", PROPERTY_HINT_RANGE, "128,4096,1"), 2048);
	GLOBAL_DEF("physics/physx_3d/water/caustics_map_size.mobile", 512);
	// Metres between the lips' cross-sections along a crest (finer: smoother lips, more rings to build).
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "physics/physx_3d/water/breakers_crest_spacing", PROPERTY_HINT_RANGE, "0.05,0.5,0.01"), 0.2);
	// Water that no view sees, nobody reads and nothing stirs takes one full step in eight; a view that does see it
	// gets the waves of its own frame. Forward+, per-frame stepping. Off: every frame.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/rest_when_unseen"), true);
	// PhysXLiveWater3D solves its pipes on the GPU (live_water.glsl) and reads the water back a tick behind; off =
	// on the CPU. The same water either way. Streaming areas stay on the CPU.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/live_water_gpu"), true);
	// The water flow bakes (sea and lake currents, rivers round rocks): multigrid-preconditioned conjugate
	// gradients (flow_poisson.h); off = the older SOR sweeps. The same flow either way.
	GLOBAL_DEF(PropertyInfo(Variant::BOOL, "physics/physx_3d/water/multigrid_flow"), true);

	// Runtime-bridge MVP probe, not public API yet -- see water_ripple_probe.h.
	GDREGISTER_CLASS(WaterRippleProbe);
	GDREGISTER_CLASS(PhysXWaterSurface3D);
	GDREGISTER_CLASS(OasisSprings3D);
	GDREGISTER_CLASS(PhysXBuoyancy3D);
	GDREGISTER_CLASS(PhysXRiver3D);
	GDREGISTER_CLASS(PhysXBoat3D);
	GDREGISTER_CLASS(PhysXWaterWake3D);
	GDREGISTER_CLASS(PhysXWaterSpray3D);
	GDREGISTER_CLASS(PhysXWaterBubbles3D);
	GDREGISTER_CLASS(PhysXLiveWater3D);
	GDREGISTER_CLASS(PhysXSeaCaveWater3D);
	GDREGISTER_CLASS(PhysXWaterMist3D);
	GDREGISTER_CLASS(PhysXWaterPusher3D);
	GDREGISTER_CLASS(PhysXWaterfalls3D);
}

void uninitialize_water_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	WaterRasterReflections::free_shared();
}
