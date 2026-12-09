/**************************************************************************/
/*  godot_physx_cook_cache.h                                              */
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

#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

namespace physx {
class PxConvexMesh;
class PxTriangleMesh;
class PxPhysics;
} //namespace physx

// Cooked collision meshes, shared by content (docs/ideas/physx-parameters.md "Mesh cooking off the main thread").
//
// PhysX recommends cooking offline and loading the cooked stream at run time (PxCreateTriangleMesh: "use this method
// if you are unable to cook offline"); Unreal cooks collision into its derived data cache, Unity bakes on job threads
// (Physics.BakeMesh) and only creates the collider on the main thread. Here:
// - a mesh is keyed by a hash of its points (and the cooking settings), so shapes with the same data share one cook;
// - cooked meshes are kept on disk (user://physx_cooked/, physics/physx_3d/cooking/disk_cache), so the next run loads
//   the stream instead of cooking again;
// - a loading thread's shape data is cooked on that thread (PhysicsServer3D::shape_prepare_data, called by
//   PhysicsServer3DWrapMT before it queues the call), so the main thread only picks the mesh up.
// Cooking and loading a stream are thread-safe in PhysX 5 (standalone insertion; the mesh factory's tracking mutex).
class GodotPhysXCookCache {
public:
	// A reference the caller owns (release() it), or null if cooking failed. r_cooked: the mesh was cooked or loaded
	// here (not found in memory).
	static physx::PxTriangleMesh *acquire_triangle_mesh(physx::PxPhysics *p_physics, const Vector<Vector3> &p_faces, bool p_backface, bool *r_cooked = nullptr);
	static physx::PxConvexMesh *acquire_convex_mesh(physx::PxPhysics *p_physics, const Vector<Vector3> &p_points, bool *r_cooked = nullptr);
	// Cooks a shape's data (concave: a Dictionary with faces; convex: points) into the cache on the calling thread.
	static void prepare(physx::PxPhysics *p_physics, const Variant &p_data);
	// cooks, cook_ms, disk_loads, disk_ms, memory_hits, prepared (on loading threads), main_thread_cooks,
	// main_thread_cook_ms, entries.
	static Dictionary get_stats();
	// Drops every mesh only the cache still holds.
	static void clear();
};
