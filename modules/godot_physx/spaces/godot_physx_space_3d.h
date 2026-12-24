/**************************************************************************/
/*  godot_physx_space_3d.h                                                */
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

#include "core/math/math_funcs.h"
#include "core/math/vector3.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "servers/physics_3d/physics_server_3d.h"

#include <foundation/PxBounds3.h>

namespace physx {
class PxScene;
class PxDefaultCpuDispatcher;
class PxPhysics;
class PxMaterial;
class PxRigidActor;
class PxCudaContextManager;
} //namespace physx

class GodotPhysXBody3D;
class GodotPhysXArea3D;
class GodotPhysXParticleFluid3D;
class GodotPhysXCloth3D;
class GodotPhysXSoftBody3D;
class GodotPhysXDirectSpaceState3D;

class GodotPhysXSpace3D {
	RID self;
	physx::PxPhysics *px_physics = nullptr;
	physx::PxScene *px_scene = nullptr;
	physx::PxCudaContextManager *px_cuda = nullptr; // null unless a GPU build with a usable CUDA device
	physx::PxMaterial *default_material = nullptr;
	GodotPhysXDirectSpaceState3D *direct_state = nullptr;

	Vector3 gravity = Vector3(0, -9.8, 0);
	real_t gravity_magnitude = 9.8;
	Vector3 gravity_direction = Vector3(0, -1, 0);
	real_t last_step = 0.0;

	// Godot expresses sleep as separate linear/angular velocity thresholds;
	// PhysX uses one mass-normalized kinetic-energy threshold. Defaults match the
	// other Godot physics backends.
	real_t sleep_threshold_linear = 0.1;
	real_t sleep_threshold_angular = Math::deg_to_rad(8.0);
	real_t time_before_sleep = 0.5;

	HashSet<GodotPhysXBody3D *> bodies;
	HashSet<GodotPhysXBody3D *> awake_bodies; // active as of the last step()
	HashSet<GodotPhysXBody3D *> contact_reporters; // bodies with contact monitoring on
	HashSet<GodotPhysXArea3D *> areas;
	HashSet<GodotPhysXParticleFluid3D *> fluids;
	HashSet<GodotPhysXCloth3D *> cloths;
	HashSet<GodotPhysXSoftBody3D *> soft_bodies;
	LocalVector<GodotPhysXSoftBody3D *> soft_solves; // the ones step() advances on the CPU
	real_t soft_solve_step = 0.0;
	LocalVector<GodotPhysXBody3D *> sync_bodies; // to notify in the next call_queries()
	// Static actors waiting to enter the scene together (see queue_static_actor), with their world bounds.
	struct PendingStatic {
		physx::PxRigidActor *actor = nullptr;
		physx::PxBounds3 bounds;
	};
	LocalVector<PendingStatic> pending_statics;
	// Static actors leaving the scene together (see queue_static_removal); released once removed.
	LocalVector<physx::PxRigidActor *> pending_removals;
	int partial_flushes = 0; // query-driven partial flushes since the last step
	bool pending_bounds_dirty = false; // a waiting static moved or changed shape
	void _refresh_pending_bounds();
	void _add_statics(physx::PxRigidActor *const *p_actors, uint32_t p_count, bool p_whole_batch);
	void _flush_removals();
	void _flush_pending_step();
	HashSet<GodotPhysXBody3D *> force_integrators; // bodies driving their own _integrate_forces
	HashSet<GodotPhysXBody3D *> constant_force_bodies; // bodies with a nonzero constant force/torque
	HashSet<GodotPhysXBody3D *> separation_ray_bodies; // dynamic bodies with a SeparationRayShape3D
	HashSet<GodotPhysXBody3D *> gravity_scaled_bodies; // rigid bodies whose gravity_scale is neither 0 nor 1
	HashSet<GodotPhysXBody3D *> motor_driven_bodies; // turned by a running joint motor: kept awake
	// physics/3d/default_linear_damp / default_angular_damp, which the scene
	// tree sends to the space RID (the space's default area), and the bodies
	// an Area3D currently overrides that area-level damping for.
	real_t default_linear_damp = 0.0;
	real_t default_angular_damp = 0.0;
	HashSet<GodotPhysXBody3D *> area_damped_bodies;

public:
	// The bodies PhysX reported moving in the last step (eENABLE_ACTIVE_ACTORS): what the module's GI refreshes.
	const HashSet<GodotPhysXBody3D *> &get_awake_bodies() const { return awake_bodies; }

	// A body's PxMaterial is released here, not on the spot: the release waits for the start of the next step (just
	// before PxScene::simulate). PhysX hands a released material's handle to the very next createMaterial(), but a GPU
	// scene learns of the removal only at its next simulate -- a shape made in between maps the reused handle onto the
	// OLD material's GPU slot, which the sync then drops, so the new body collides with the dead material's friction /
	// bounce for good (a frictionless body freed-and-made in one frame slid at friction 1). Released right before the
	// simulate, nothing can be created between the removal and its sync.
	// Static bodies entering the space are added to the scene in one batch before the next step or query,
	// through a PxPruningStructure when there are many (a streamed region): one merge into the scene query
	// tree instead of each actor dirtying it.
	// When many arrive at once, they go in over several steps (statics_per_step), nearest the moving bodies first,
	// and a query first adds those its bounds reach, so neither the solver nor a query ever misses one.
	// Static bodies leaving go out together the same way (one removeActors before the next step or query).
	void queue_static_actor(physx::PxRigidActor *p_actor);
	bool cancel_static_actor(physx::PxRigidActor *p_actor);
	void queue_static_removal(physx::PxRigidActor *p_actor);
	void pending_static_changed() { pending_bounds_dirty = !pending_statics.is_empty(); }
	// Everything waiting, now.
	void flush_pending_actors();
	// Before a query: removals, then the waiting statics whose bounds overlap p_bounds (all of them once a step has
	// seen many such queries).
	void flush_pending_actors(const physx::PxBounds3 &p_bounds);
	int get_pending_static_count() const { return pending_statics.size(); }
	static void defer_material_release(physx::PxMaterial *p_material);
	// The streaming views (StreamingSource3D, SYSTEM_PHYSX, and the view camera) the waiting statics are added
	// round, read on the main thread while the physics is parked (GodotPhysXServer3D::sync).
	static void refresh_stream_views();
	int count_pending_statics(const Vector3 &p_center, real_t p_radius) const;
	// Bodies share one PxMaterial per (friction, bounce): every new material is an event each scene processes at its
	// next simulate (a streamed region of 5,000 bodies made 5,000 of them, several ms growing with the world, and
	// PhysX handles stop at 65,535). Released (deferred, as above) when the last body lets go.
	static physx::PxMaterial *acquire_material(physx::PxPhysics *p_physics, real_t p_friction, real_t p_bounce);
	static void release_material(physx::PxMaterial *p_material);
	static void flush_material_releases();
	// The same for an actor about to be released whose shapes hold the last references to their materials (a PhysX
	// vehicle's chassis / wheel materials): each is kept alive (one reference each) until the next step.
	static void hold_actor_materials(physx::PxRigidActor *p_actor);

	void set_self(const RID &p_self) { self = p_self; }
	RID get_self() const { return self; }

	physx::PxPhysics *get_px_physics() const { return px_physics; }
	physx::PxScene *get_px_scene() const { return px_scene; }
	physx::PxCudaContextManager *get_px_cuda() const { return px_cuda; }
	physx::PxMaterial *get_default_material() const { return default_material; }
	real_t get_last_step() const { return last_step; }
	Vector3 get_gravity() const { return gravity; }

	// Mass-normalized kinetic-energy threshold below which PhysX may sleep a body.
	real_t get_sleep_energy_threshold() const {
		return 0.5 * (sleep_threshold_linear * sleep_threshold_linear + sleep_threshold_angular * sleep_threshold_angular);
	}
	real_t get_time_before_sleep() const { return time_before_sleep; }

	void set_gravity_vector(const Vector3 &p_gravity);
	void set_gravity_magnitude(real_t p_magnitude);
	void set_gravity_direction(const Vector3 &p_direction);
	void set_param(PhysicsServer3D::SpaceParameter p_param, real_t p_value);
	real_t get_param(PhysicsServer3D::SpaceParameter p_param) const;

	void register_body(GodotPhysXBody3D *p_body) { bodies.insert(p_body); }
	void unregister_body(GodotPhysXBody3D *p_body) {
		bodies.erase(p_body);
		awake_bodies.erase(p_body);
		contact_reporters.erase(p_body);
		sync_bodies.erase(p_body);
		force_integrators.erase(p_body);
		constant_force_bodies.erase(p_body);
		separation_ray_bodies.erase(p_body);
		gravity_scaled_bodies.erase(p_body);
		motor_driven_bodies.erase(p_body);
		area_damped_bodies.erase(p_body);
	}

	real_t get_default_linear_damp() const { return default_linear_damp; }
	real_t get_default_angular_damp() const { return default_angular_damp; }
	void set_default_damping(real_t p_linear, real_t p_angular);

	void set_body_separation_rays(GodotPhysXBody3D *p_body, bool p_enabled) {
		if (p_enabled) {
			separation_ray_bodies.insert(p_body);
		} else {
			separation_ray_bodies.erase(p_body);
		}
	}

	void set_body_motor_driven(GodotPhysXBody3D *p_body, bool p_enabled) {
		if (p_enabled) {
			motor_driven_bodies.insert(p_body);
		} else {
			motor_driven_bodies.erase(p_body);
		}
	}

	void set_body_gravity_scaled(GodotPhysXBody3D *p_body, bool p_enabled) {
		if (p_enabled) {
			gravity_scaled_bodies.insert(p_body);
		} else {
			gravity_scaled_bodies.erase(p_body);
		}
	}

	void set_body_constant_forces(GodotPhysXBody3D *p_body, bool p_enabled) {
		if (p_enabled) {
			constant_force_bodies.insert(p_body);
		} else {
			constant_force_bodies.erase(p_body);
		}
	}

	void set_body_force_integrator(GodotPhysXBody3D *p_body, bool p_enabled) {
		if (p_enabled) {
			force_integrators.insert(p_body);
		} else {
			force_integrators.erase(p_body);
		}
	}

	void set_body_contact_reporting(GodotPhysXBody3D *p_body, bool p_enabled) {
		if (p_enabled) {
			contact_reporters.insert(p_body);
		} else {
			contact_reporters.erase(p_body);
		}
	}

	void register_area(GodotPhysXArea3D *p_area) { areas.insert(p_area); }
	void unregister_area(GodotPhysXArea3D *p_area);

	void register_fluid(GodotPhysXParticleFluid3D *p_fluid) { fluids.insert(p_fluid); }
	void unregister_fluid(GodotPhysXParticleFluid3D *p_fluid) { fluids.erase(p_fluid); }
	void register_cloth(GodotPhysXCloth3D *p_cloth) { cloths.insert(p_cloth); }
	void unregister_cloth(GodotPhysXCloth3D *p_cloth) { cloths.erase(p_cloth); }
	void register_soft_body(GodotPhysXSoftBody3D *p_sb) { soft_bodies.insert(p_sb); }
	void unregister_soft_body(GodotPhysXSoftBody3D *p_sb) { soft_bodies.erase(p_sb); }

	// Drop a body from every area's overlap set (body leaving the simulation).
	void body_removed_from_areas(GodotPhysXBody3D *p_body);
	// A body's actor is destroyed (rebuilt / removed): every area takes its overlaps back (see GodotPhysXArea3D).
	void body_actor_gone(GodotPhysXBody3D *p_body);
	// One of a body's shapes is detached from its live actor (a shape swapped / disabled in place): the same, for
	// the overlaps of that shape only.
	void body_shape_gone(GodotPhysXBody3D *p_body, int p_shape);

	void step(real_t p_step);
	void call_queries();

	bool test_body_motion(GodotPhysXBody3D *p_body, const PhysicsServer3D::MotionParameters &p_params, PhysicsServer3D::MotionResult *r_result);

	GodotPhysXDirectSpaceState3D *get_direct_state();

	bool is_gpu() const { return gpu_enabled; }

	GodotPhysXSpace3D(physx::PxPhysics *p_physics, physx::PxDefaultCpuDispatcher *p_dispatcher, physx::PxCudaContextManager *p_cuda);
	~GodotPhysXSpace3D();

private:
	bool gpu_enabled = false;

	// Apply each area's gravity/damp/wind overrides to the bodies it contains.
	void _apply_area_overrides();
	// Push dynamic bodies standing on separation rays out of what the rays touch.
	void _apply_separation_rays(real_t p_step);
	void _solve_soft_body(uint32_t p_index, void *);
	// Manual area-vs-area overlap poll (PhysX reports no trigger-trigger event
	// to drive this from instead -- see GodotPhysXArea3D's header comment).
	void _detect_area_overlaps();
};
