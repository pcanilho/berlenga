/**************************************************************************/
/*  physx_vehicle_wheel_3d.h                                              */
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

#include "scene/3d/node_3d.h"

class PhysXVehicle3D;
class PhysXMotorcycle3D;
class PhysXTank3D;

// One wheel of a PhysXVehicle3D, PhysXMotorcycle3D, OR a PhysXTank3D -- same
// role/registration mechanism as VehicleWheel3D on a VehicleBody3D (this
// node's own `position` IS the suspension attachment hardpoint, exactly like
// VehicleWheel3D's). Shared between all three vehicle types rather than
// split into per-type wheel classes: the only thing that looked different at
// first (a motorcycle's fixed front-steers/rear-drives roles, or a tank's
// every-wheel-driven/none-steer roles) is already exactly what
// use_as_steering/use_as_traction express when left at their natural
// per-wheel values -- a tank wheel simply never has use_as_steering set (see
// PhysXTank3D's own doc comment for how it decides track side instead, which
// doesn't use either flag at all). Only one of `vehicle`/`motorcycle`/`tank`
// is ever non-null on a given instance.
class PhysXVehicleWheel3D : public Node3D {
	GDCLASS(PhysXVehicleWheel3D, Node3D);

	friend class PhysXVehicle3D;
	friend class PhysXMotorcycle3D;
	friend class PhysXTank3D;
	PhysXVehicle3D *vehicle = nullptr;
	PhysXMotorcycle3D *motorcycle = nullptr;
	PhysXTank3D *tank = nullptr;

protected:
	static void _bind_methods();
	void _notification(int p_what);
	void _join_world_contact();

public:
	// The tread (docs/ideas/mud.md, round 10): what the tyre's face does to soft soil and mud. Road: shallow sipes,
	// grips best on firm ground and packs with clay; all terrain: the default; mud terrain: deep open lugs that bite
	// further into soft soil and throw clay out; chains: steel cross links that cut through the slick a clogged tread
	// leaves, bite hardest into mud, snow and ice, and slide on dry tarmac.
	enum Tread {
		TREAD_ROAD,
		TREAD_ALL_TERRAIN,
		TREAD_MUD,
		TREAD_CHAINS,
	};
	struct TreadSoil {
		float grip = 1.0f; // the soft soil's shear limit share the tread takes (lugs shear deeper: Wong 2008, sec. 2.6)
		float fill = 1.0f; // how fast clay packs into it
		float shed = 1.0f; // the tread speed it throws clay off at, to all terrain's
		float depth = 0.02f; // m, the voids clay packs into
		float clog_bite = 0.0f; // the share of a clogged tread's lost grip it still bites through
	};
	static TreadSoil tread_soil(Tread p_tread);
	// The tread's grip on firm ground, as a share of the surface's own friction, for its ice and snow cover (0..1).
	static float tread_firm_grip(Tread p_tread, float p_ice, float p_snow);

	void set_radius(real_t p_v);
	real_t get_radius() const { return radius; }
	void set_half_width(real_t p_v);
	real_t get_half_width() const { return half_width; }
	void set_wheel_mass(real_t p_v);
	real_t get_wheel_mass() const { return wheel_mass; }
	void set_wheel_moment_of_inertia(real_t p_v);
	real_t get_wheel_moment_of_inertia() const { return wheel_moment_of_inertia; }
	void set_damping_rate(real_t p_v);
	real_t get_damping_rate() const { return damping_rate; }

	void set_suspension_travel(real_t p_v);
	real_t get_suspension_travel() const { return suspension_travel; }
	void set_suspension_stiffness(real_t p_v);
	real_t get_suspension_stiffness() const { return suspension_stiffness; }
	void set_suspension_damping(real_t p_v);
	real_t get_suspension_damping() const { return suspension_damping; }

	void set_tire_lateral_stiffness(real_t p_v);
	real_t get_tire_lateral_stiffness() const { return tire_lateral_stiffness; }
	void set_tire_longitudinal_stiffness(real_t p_v);
	real_t get_tire_longitudinal_stiffness() const { return tire_longitudinal_stiffness; }
	void set_tire_camber_stiffness(real_t p_v);
	real_t get_tire_camber_stiffness() const { return tire_camber_stiffness; }
	void set_tire_friction(real_t p_v);
	real_t get_tire_friction() const { return tire_friction; }
	void set_tire_rest_grip(real_t p_v);
	real_t get_tire_rest_grip() const { return tire_rest_grip; }
	void set_tire_slide_grip(real_t p_v);
	real_t get_tire_slide_grip() const { return tire_slide_grip; }

	// Soft soil (docs/ideas/sand.md, stage 1): the tyre's inflation pressure, kPa. Below the pressure a rigid
	// wheel would put on soft ground the tyre flattens and sinks less (Wong 2008, the elastic mode): airing down.
	void set_tire_pressure(real_t p_v);
	real_t get_tire_pressure() const { return tire_pressure; }
	void set_tread(Tread p_tread) { tread = p_tread; } // read live by the soft-soil step: no rebuild
	Tread get_tread() const { return tread; }

	void set_use_as_steering(bool p_v);
	bool is_used_as_steering() const { return use_as_steering; }
	void set_use_as_traction(bool p_v);
	bool is_used_as_traction() const { return use_as_traction; }

	PackedStringArray get_configuration_warnings() const override;

	// The wheel's rest pose: its local transform as authored (inspector, scene,
	// or a script setting it). The parent vehicle writes the simulated pose
	// (suspension, steer, spin) onto the node every tick; building -- including
	// a rebuild from a property set on a live vehicle -- reads this instead, or
	// the vehicle would be rebuilt around wherever the wheels happened to be.
	Transform3D get_rest_transform() const { return rest_transform; }

	PhysXVehicleWheel3D();

private:
	Transform3D rest_transform;
	bool writing_simulated_pose = false;
	// The parent vehicle's per-tick write: moves the node without moving the rest pose.
	void _set_simulated_transform(const Transform3D &p_transform);

	real_t radius = 0.35f;
	real_t half_width = 0.15f;
	real_t wheel_mass = 20.0f;
	real_t wheel_moment_of_inertia = 1.2f;
	real_t damping_rate = 0.25f;
	real_t suspension_travel = 0.22f;
	real_t suspension_stiffness = 22000.0f;
	// Damping ratio 0.3 with the default spring and a 375 kg corner (passenger cars 0.2 to 0.4, Gillespie 1992,
	// "Fundamentals of Vehicle Dynamics", ch. 6): 0.3 * 2 * sqrt(22000 * 375).
	real_t suspension_damping = 1720.0f;
	// Cornering stiffness: cornering coefficient about 0.2 per degree of slip times the rest load (Gillespie 1992,
	// ch. 10), 3.5 kN on a corner of a 1.4 t car: about 40 kN/rad.
	real_t tire_lateral_stiffness = 40000.0f;
	real_t tire_longitudinal_stiffness = 20000.0f;
	real_t tire_camber_stiffness = 0.0f;
	real_t tire_friction = 1.0f;
	real_t tire_rest_grip = 0.9f;
	real_t tire_slide_grip = 0.7f;
	real_t tire_pressure = 200.0f;
	Tread tread = TREAD_ALL_TERRAIN;
	bool use_as_steering = false;
	bool use_as_traction = true;

	// Any property change rebuilds the parent if it's already live, same as
	// PhysXVehicle3D's own property setters -- this node has no independent
	// physics state, it's just data the parent reads at build time.
	void _rebuild_parent_if_live();
};

VARIANT_ENUM_CAST(PhysXVehicleWheel3D::Tread);
