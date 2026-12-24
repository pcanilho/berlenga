/**************************************************************************/
/*  physx_vehicle_3d.h                                                    */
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

#include "godot_physx_vehicle_control.h"
#include "physx_vehicle_engine_settings.h"

#include "core/math/vector3.h"
#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/curve.h"
#include "scene/resources/physics_material.h"

class PhysXVehicleWheel3D;
namespace physx {
class PxRigidActor;
}

// A real, PhysX-specific 4-wheel vehicle -- offers PxVehicle2 capability
// stock VehicleBody3D/VehicleWheel3D structurally can't (real engine torque
// response, Ackermann steering correction, a real slip-based tire friction
// curve), alongside (not replacing) this module's VehicleBody3D support.
// Wraps the same Vehicle4W/configure_vehicle4w() composition
// GodotPhysXVehicleProbe proved out headlessly (vehicle/godot_physx_vehicle4w.h)
// -- shared directly, not duplicated, since that layer is pure PxVehicle2
// composition with no project-specific behavior in it (unlike
// PhysXDestructible3D's probe, whose damage/fracture logic is genuinely
// node-specific and was deliberately duplicated instead).
//
// Node structure mirrors VehicleBody3D/VehicleWheel3D exactly, for a direct
// 1:1 comparison: a body node with a real CollisionShape3D (BoxShape3D only)
// child for the chassis, and exactly 4 PhysXVehicleWheel3D children for the
// wheels -- each wheel's own `position` is the suspension attachment
// hardpoint, so a MeshInstance3D child under it lines up with the real
// physics automatically instead of needing hand-guessed offsets (an earlier,
// flat-scalar-properties version of this node needed exactly that, and the
// offsets were wrong -- see the demo's own commit history).
//
// Owns its own PxRigidDynamic directly (via configure_vehicle4w), not a
// GodotPhysXBody3D -- PxVehicle2's own PxVehiclePhysXActorEndComponent writes
// wheel-shape local poses and rigid-body momentum straight onto the actor
// every tick, which needs raw actor/shape pointers, not the generic
// PhysicsServer3D RID abstraction.
class PhysXVehicle3D : public Node3D {
	GDCLASS(PhysXVehicle3D, Node3D);

	friend class PhysXVehicleWheel3D;
	LocalVector<PhysXVehicleWheel3D *> wheels;

public:
	enum CenterOfMassMode {
		CENTER_OF_MASS_MODE_AUTO,
		CENTER_OF_MASS_MODE_CUSTOM,
	};
	// Engine drive: how the engine's torque is shared between the traction wheels. OPEN: evenly, whatever each wheel
	// does. LIMITED_SLIP: torque moves away from a wheel spinning faster than its partner (limited_slip_*). LOCKED:
	// each driven axle turns as one (a spool, a welded or locked differential), and with both axles driven so do the
	// axles; PhysX's four-wheel-drive differential with every bias and target 1 and instant correction.
	enum Differential {
		DIFFERENTIAL_OPEN,
		DIFFERENTIAL_LIMITED_SLIP,
		DIFFERENTIAL_LOCKED,
	};

protected:
	static void _bind_methods();
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;

public:
	// The grip share firm ground gives a tread at a point (wet, ice, snow from the world contracts), for tests.
	static float get_firm_grip_at(const Vector3 &p_position, float p_speed, int p_tread);
	void set_mass(real_t p_mass);
	real_t get_mass() const { return mass; }
	void set_moment_of_inertia(const Vector3 &p_moi);
	Vector3 get_moment_of_inertia() const { return moment_of_inertia; }
	void set_center_of_mass_mode(CenterOfMassMode p_mode);
	CenterOfMassMode get_center_of_mass_mode() const { return center_of_mass_mode; }
	void set_center_of_mass(const Vector3 &p_center_of_mass);
	const Vector3 &get_center_of_mass() const { return center_of_mass; }
	void set_can_sleep(bool p_can_sleep);
	bool is_able_to_sleep() const { return can_sleep; }
	bool is_sleeping() const;

	void set_max_engine_torque(real_t p_v);
	real_t get_max_engine_torque() const { return max_engine_torque; }

	PHYSX_VEHICLE_ENGINE_DECLARE()
	void set_differential(Differential p_differential);
	Differential get_differential() const { return differential; }
	void set_limited_slip_front_bias(real_t p_v);
	real_t get_limited_slip_front_bias() const { return limited_slip_front_bias; }
	void set_limited_slip_front_target(real_t p_v);
	real_t get_limited_slip_front_target() const { return limited_slip_front_target; }
	void set_limited_slip_rear_bias(real_t p_v);
	real_t get_limited_slip_rear_bias() const { return limited_slip_rear_bias; }
	void set_limited_slip_rear_target(real_t p_v);
	real_t get_limited_slip_rear_target() const { return limited_slip_rear_target; }
	void set_limited_slip_center_bias(real_t p_v);
	real_t get_limited_slip_center_bias() const { return limited_slip_center_bias; }
	void set_limited_slip_center_target(real_t p_v);
	real_t get_limited_slip_center_target() const { return limited_slip_center_target; }
	void set_limited_slip_rate(real_t p_v);
	real_t get_limited_slip_rate() const { return limited_slip_rate; }
	void set_max_brake_torque(real_t p_v);
	real_t get_max_brake_torque() const { return max_brake_torque; }
	void set_max_steer_angle(real_t p_v);
	real_t get_max_steer_angle() const { return max_steer_angle; }
	void set_ackermann_strength(real_t p_v);
	real_t get_ackermann_strength() const { return ackermann_strength; }
	void set_front_anti_roll_stiffness(real_t p_v);
	real_t get_front_anti_roll_stiffness() const { return front_anti_roll_stiffness; }
	void set_rear_anti_roll_stiffness(real_t p_v);
	real_t get_rear_anti_roll_stiffness() const { return rear_anti_roll_stiffness; }
	// Where the tires push the chassis: 0 at the suspension mount (default), 1 at the contact patch.
	void set_tire_force_point(real_t p_v);
	real_t get_tire_force_point() const { return tire_force_point; }

	// Runtime control inputs, same convention as PxVehicleCommandState: throttle/
	// brake in [0,1], steer in [-1,1]. Set every tick from script, same pattern
	// as VehicleBody3D.engine_force/brake/steering -- different units (PxVehicle2's
	// own normalized commands, not a raw force/raw angle), since that's what the
	// underlying SDK actually takes.
	void set_throttle(real_t p_v) { throttle = p_v; }
	real_t get_throttle() const { return throttle; }
	void set_brake(real_t p_v) { brake = p_v; }
	real_t get_brake() const { return brake; }
	// The rear wheel(s) only, on top of brake: a parking brake, or a slide.
	void set_handbrake(real_t p_v) { handbrake = p_v; }
	real_t get_handbrake() const { return handbrake; }
	void set_steer(real_t p_v) { steer = p_v; }
	real_t get_steer() const { return steer; }
	// Direct-drive has no gearbox, just a fixed forward/neutral/reverse
	// multiplier on throttle response (PxVehicleDirectDriveTransmissionCommandState) --
	// this is that switch, not a raw property on Vehicle4WConfig, since it's
	// a per-tick control input like throttle/brake/steer, not a build-time
	// tuning value.
	void set_reverse(bool p_v) { reverse = p_v; }
	bool is_reverse() const { return reverse; }
	void set_collision_layer(uint32_t p_layer);
	uint32_t get_collision_layer() const { return collision_layer; }
	void set_collision_mask(uint32_t p_mask);
	uint32_t get_collision_mask() const { return collision_mask; }

	// The chassis box's contact material (friction / rough / bounce / absorbent); null = friction 0.5, bounce 0.1.
	// Edited live in place, no rebuild. The wheels' grip is the tire model's, not this.
	void set_physics_material_override(const Ref<PhysicsMaterial> &p_material);
	Ref<PhysicsMaterial> get_physics_material_override() const { return physics_material_override; }

	Vector3 get_linear_velocity() const;
	PHYSX_VEHICLE_CONTROL_DECLARE()
	real_t get_forward_speed() const;
	// World-space forward: the chassis's local +Z, as VehicleBody3D (Vector3.MODEL_FRONT).
	Vector3 get_forward() const;

	// Diagnostics -- see GodotPhysXVehicleProbe's own identical methods for
	// what these mean. wheel index here matches this node's own `wheels`
	// child-registration order (NOT the FL/FR/RL/RR canonical order the
	// underlying Vehicle4W uses internally).
	real_t get_wheel_jounce(int p_wheel) const;
	real_t get_wheel_separation(int p_wheel) const;
	// Soft soil (docs/ideas/sand.md, stage 1): on a GroundSurface3D's soft material the wheels sink, print ruts
	// and feel the soil's traction limit and motion resistance. Per wheel: sinkage m, resistance and traction N.
	void set_soft_soil(bool p_enabled);
	bool is_soft_soil() const { return soft_soil; }
	real_t get_wheel_sinkage(int p_wheel) const;
	// The tyre's deflection past its deflection at road pressure (200 kPa, the default), m: how much lower an aired-down tyre stands.
	real_t get_wheel_deflection(int p_wheel) const;
	real_t get_wheel_soil_resistance(int p_wheel) const;
	real_t get_wheel_soil_traction(int p_wheel) const;
	real_t get_wheel_soil_side_force(int p_wheel) const; // N, sidewall bulldozing against a side slide
	real_t get_wheel_slip(int p_wheel) const;
	bool is_wheel_on_soft_soil(int p_wheel) const;
	// Mud on wheels and the belly (docs/ideas/mud.md, stage 3): sticky clay packs the tread (0 clean to 1 full, a
	// slick's grip) and is flung off past a tread speed, washed in water; the chassis' underside, once in the mud,
	// is held up by it (high-centring), dragged and ploughs a trough. N for the belly's forces.
	void set_tyre_clogging(bool p_enabled);
	bool is_tyre_clogging() const { return tyre_clogging; }
	void set_parked_settling(bool p_enabled);
	bool is_parked_settling() const { return parked_settling; }
	real_t get_wheel_creep(int p_wheel) const;
	void set_arch_clearance(real_t p_clearance);
	real_t get_arch_clearance() const { return arch_clearance; }
	real_t get_wheel_arch_mud(int p_wheel) const; // m of clay packed inside its arch (round 25.2)
	real_t get_wheel_arch_drag(int p_wheel) const; // N m the packed arch rubs against the tyre
	real_t get_wheel_cake(int p_wheel) const; // m of clay balled up on the tyre past its tread (round 24.1)
	real_t get_wheel_shudder(int p_wheel) const; // N, the lopsided cake's out-of-balance force
	real_t get_wheel_clods_thrown(int p_wheel) const; // kg of soil its tread has cut and flung (round 23.3)
	real_t get_wheel_suction(int p_wheel) const;
	void set_belly_drag(bool p_enabled);
	bool is_belly_drag() const { return belly_drag; }
	real_t get_wheel_mud(int p_wheel) const;
	real_t get_wheel_mud_shed(int p_wheel) const; // kg thrown off so far
	real_t get_belly_drag() const;
	real_t get_belly_support() const;
	// Water (docs/ideas/mud.md, round 20.1): in any water of the water contract (a river, a ford, a flood, a lake) the
	// chassis box and the tyres are buoyed by the water they keep out and dragged by the current past them, so a
	// fording truck is lightened, slips and is carried off past the depth and speed flood tests find.
	void set_river_forces(bool p_enabled);
	bool is_river_forces() const { return river_forces; }
	void set_hull_seal(real_t p_share);
	real_t get_hull_seal() const { return hull_seal; }
	real_t get_water_buoyancy() const; // N, the last step
	Vector3 get_water_drag() const; // N, the last step
	// Drowning (docs/ideas/mud.md, round 21.1): water reaching the engine's air intake stalls it (hydrolock), and it
	// starts again 5 s after the intake is clear; the cab floods through its gaps at an orifice's rate under the head
	// outside, so a floating car settles and sinks, and drains on land.
	void set_hull_leak_area(real_t p_area);
	real_t get_hull_leak_area() const { return hull_leak_area; }
	void set_air_intake_height(real_t p_height);
	real_t get_air_intake_height() const { return air_intake_height; }
	void set_snorkel(bool p_enabled);
	bool has_snorkel() const { return snorkel; }
	bool is_engine_drowned() const;
	real_t get_cab_water() const; // m3 inside
	// The hull's push on the water (round 21.3), the strongest of its three keel points, 0..1: the water's wave solver
	// makes the bow wave and wake from it.
	real_t get_bow_wave_strength() const;
	real_t get_intake_trough() const;
	// Mud on the body (docs/ideas/mud.md, stage 3b): BaseMaterial3D's Mud layer, turned on in copies of the materials of
	// the meshes under this node and fed from the wheels' clogging and spray and the belly's mud line.
	void set_body_mud(bool p_enabled);
	bool is_body_mud() const { return body_mud; }
	real_t get_wheel_mud_spray(int p_wheel) const; // 0..1, the spray level round the wheel
	real_t get_body_mud_line() const; // m above the chassis bottom
	real_t get_body_mud_wetness() const; // 1 fresh, 0 dry
	Color get_body_mud_color() const; // sRGB, from the ground's mud colour at the wheels
	// Clods that stuck to the body (mud stage 4b): a splat at p_world, spread along p_velocity, of p_volume m3.
	void add_mud_splat(const Vector3 &p_world, const Vector3 &p_velocity, float p_volume);
	int get_mud_splat_count() const;
	// Stuck clods that dried and shook off on jolts so far (round 11).
	int get_mud_flakes_shed() const;
	// Stuck clod p_index: its position in the vehicle's frame and how much of it is left (w, 0..1).
	Vector4 get_mud_splat(int p_index) const;
	// For a grains node: the live vehicles, and whether a point is inside one's chassis box.
	static void get_mud_vehicles(LocalVector<PhysXVehicle3D *> &r_vehicles);
	bool mud_box_contains(const Vector3 &p_world) const;
	// The chassis box as a wind obstacle for the weather's shelter (the weather_shelter group): snow and sand
	// drift in a parked vehicle's lee.
	Array get_wind_obstacles(const Rect2 &p_rect) const;
	void set_wind_obstacle(bool p_enabled);
	bool is_wind_obstacle() const { return wind_obstacle; }
	Vector3 get_actor_position() const;
	// The chassis actor once built (its frame is this node's), else null; for joints to it (PhysXWinch3D).
	physx::PxRigidActor *get_px_actor() const;

	PackedStringArray get_configuration_warnings() const override;

	PhysXVehicle3D();
	~PhysXVehicle3D();

private:
	real_t mass = 1500.0f;
	// Pitch, yaw, roll (kg m2) of a 1500 kg car: NHTSA's measured large passenger car (Heydinger et al. 1999, SAE
	// 1999-01-1336: 1403 kg, roll 632, pitch 2750, yaw 2893) scaled by mass. Yaw and pitch about 4.6 times roll, as
	// that data's whole fleet (4.2 to 6.0).
	Vector3 moment_of_inertia = Vector3(2940.0f, 3090.0f, 680.0f);
	CenterOfMassMode center_of_mass_mode = CENTER_OF_MASS_MODE_AUTO;
	Vector3 center_of_mass;
	bool can_sleep = true;
	real_t max_engine_torque = 700.0f;
	Differential differential = DIFFERENTIAL_OPEN;
	real_t limited_slip_front_bias = 1.3f;
	real_t limited_slip_front_target = 1.29f;
	real_t limited_slip_rear_bias = 1.3f;
	real_t limited_slip_rear_target = 1.29f;
	real_t limited_slip_center_bias = 1.3f;
	real_t limited_slip_center_target = 1.29f;
	real_t limited_slip_rate = 10.0f;
	real_t max_brake_torque = 6000.0f;
	real_t max_steer_angle = 0.6f;
	real_t ackermann_strength = 1.0f;
	real_t front_anti_roll_stiffness = 0.0f;
	real_t rear_anti_roll_stiffness = 0.0f;
	real_t tire_force_point = 0.0f;
	bool soft_soil = true;
	bool tyre_clogging = true;
	bool parked_settling = true; // round 22.2
	real_t arch_clearance = 0.08; // round 25.2: m between tyre and arch; 0 open wheels
	bool belly_drag = true;
	bool river_forces = true; // mud round 20.1: the water contract's buoyancy and current on the chassis and tyres
	real_t hull_seal = 0.5f; // share of the chassis box that keeps water out
	real_t hull_leak_area = 0.01f; // m2 of gaps the cab floods through (round 21.1)
	real_t air_intake_height = -1.0f; // m over the chassis box's bottom; < 0: three quarters of the box's height
	bool snorkel = false; // the intake raised to 0.25 m over the roof
	bool body_mud = true;
	bool wind_obstacle = true;
	void _belly_step(float p_delta);
	void _water_step(float p_delta);
	void _body_mud_step(float p_delta);
	void _wade_step();
	void _body_mud_meshes(bool p_mud);
	void _mud_register(bool p_on);

	real_t throttle = 0.0f;
	real_t brake = 0.0f;
	real_t handbrake = 0.0f;
	real_t steer = 0.0f;
	bool reverse = false;
	uint32_t collision_layer = 1;
	uint32_t collision_mask = 1;
	Ref<PhysicsMaterial> physics_material_override;

	// Opaque pointer to the real PxVehicle2 composition (kept out of this
	// header so nothing outside physx_vehicle_3d.cpp needs vehicle/PxVehicleAPI.h).
	struct Impl;
	Impl *impl = nullptr;

	// Any exported-property setter, or a child PhysXVehicleWheel3D's own
	// property setter, calls this if the vehicle is already built (editing in
	// the Inspector while Playing) -- full rebuild, same "simple; optimize
	// later" convention GodotPhysXBody3D's own shape/mode-change path already
	// uses. No-op if not yet built.
	void _rebuild_if_live();
	int _soil_slot(int p_wheel) const;
	void _chassis_material(real_t &r_friction, real_t &r_bounce) const;
	void _chassis_material_changed();
	bool _build();
	void _destroy();
};

VARIANT_ENUM_CAST(PhysXVehicle3D::CenterOfMassMode);
VARIANT_ENUM_CAST(PhysXVehicle3D::Drivetrain);
VARIANT_ENUM_CAST(PhysXVehicle3D::Differential);
