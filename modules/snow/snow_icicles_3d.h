/**************************************************************************/
/*  snow_icicles_3d.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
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
#include "core/templates/local_vector.h"
#include "scene/resources/material.h"

class MeshInstance3D;

// Icicles (docs/ideas/snow.md, follow-up 6): where melt water from snow above runs off an edge into air below
// freezing. Each icicle grows by the heat its tip and wall lose to the air (Makkonen 1988; Szilder and Lozowski
// 1994): the tip lengthens as a tube of spongy ice around the pendant drop while water reaches it, the wall
// thickens with the film running down it, and once the wall freezes all the water the icicle only thickens.
class SnowIcicles3D : public Node3D {
	GDCLASS(SnowIcicles3D, Node3D);

	PackedVector3Array edge;
	float spacing = 0.15f;
	float catchment_length = 3.0f;
	float heat_loss = 0.0f;
	float max_length = 1.5f;
	int seed = 0;
	Ref<Material> material;

	struct Icicle {
		Vector3 position; // local, the root
		float share = 1.0f; // of the water along the edge
		float power = 0.75f; // the taper: radius as the distance from the tip to this power
		float film = 0.0f; // the share the thin film between drip points brings
		float along = 0.0f; // m along the edge
		float length = 0.0f; // m
		float radius = 0.0f; // m, at the root
		Vector2 own_lean; // the axis's own slope (x, z per metre down), from the film's path down one side
		Vector<Vector2> bend; // the axis's sideways offset every AXIS_STEP down from the root (local x, z)
		bool dripping = false; // water left over at the tip in the last step: a pendant drop hangs there
		float root_loss = 0.0f; // m the root has melted back more than the wall (a thaw loosens it first)
		float broken = 0.0f; // m broken off its tip: its profile runs on past a blunt end, filled again as it regrows
	};
	Vector<Icicle> icicles;
	LocalVector<Vector3> drips; // drip points: m along the edge, mean flow, phase of its wet and dry spells
	float melt_hours = 0.0f; // hours of melt since the sites were placed (the drip points' clock)
	void _update_shares();
	bool sites_dirty = true;
	MeshInstance3D *mesh_instance = nullptr;
	Ref<StandardMaterial3D> default_material;
	Ref<ShaderMaterial> default_core_material;
	Ref<Material> core_material;
	bool hazy_core = true;
	Vector3 wind_direction; // local, horizontal: the way the wind blows the tip's drop (zero: none)
	bool curtains = true;
	uint64_t seen_update = 0;
	// Roots joined to what they hang from: each root's column runs up to the first surface above it within
	// attach_reach (meshes under attach_path, or the parent's when empty), so no icicle floats under an eave.
	NodePath attach_path;
	float attach_reach = 0.5f;
	LocalVector<Vector3> attach_tris; // local, the surfaces near the edge (three points each)
	bool attach_dirty = true;
	Vector<float> attach_heights; // m above each icicle's root, last build
	void _gather_attach();
	float _attach_height(const Vector3 &p_root) const;
	float drawn_change = 0.0f;
	float last_supply = 0.0f; // kg/h along the whole edge, last step
	float last_dripped = 0.0f; // kg/h

	// Breaking (round 10): a hit snaps an icicle where its bending stress first passes ice's flexural strength, a thaw
	// lets it fall when its loosened root no longer holds its weight; what breaks off falls as a Blast destructible
	// (PhysXDestructible3D) of short pieces that shatters where it lands.
	bool breakable = true;
	float supply_rate = -1.0f; // kg/(m h) of water reaching the edge, set by its owner (negative: from the snow cover)
	AABB drawn_bounds; // local, the icicles as last built
	// The hit test's index: the icicles in runs of HIT_RUN neighbours along the edge, each with its own box (local),
	// so a body tests only the icicles of the runs it is in (the edge's whole box held every body near the roof).
	struct HitRun {
		int lo = 0;
		int hi = -1;
		AABB box;
	};
	LocalVector<HitRun> hit_runs;
	bool hit_runs_dirty = true;
	uint64_t hit_checks = 0; // icicles tested against a body, all told
	void _build_hit_runs();
	int snapped = 0;
	int thaw_falls = 0;
	int debris_spawned = 0;
	struct Debris {
		ObjectID id;
		float age = 0.0f; // s
		LocalVector<RID> bodies; // its pieces last step, and how fast each fell (m/s)
		LocalVector<float> falls;
		LocalVector<float> heights; // its centre's height (-inf once it has pitted the snow)
		float fall = 0.0f; // the fastest of them
	};
	int debris_prints = 0;
	void _print_step(Debris &r_debris, float p_delta);
	LocalVector<Debris> debris; // freed once its pieces have had their time
	static float _radius_at(const Icicle &p_ic, float p_z); // m, the clear ice's radius p_z below the root
	static float _mass_below(const Icicle &p_ic, float p_z); // kg of ice from p_z below the root to the tip
	bool _snap(int p_index, float p_z_hit, float p_impulse, const Vector3 &p_velocity);
	// Curtains (fused neighbours) bend, hang and break as one sheet.
	static bool _curtain_span(const Icicle &p_a, const Icicle &p_b, float &r_from, float &r_to);
	static void _emit_web(const Icicle &p_a, const Icicle &p_b, float p_z0, float p_z1, bool p_taper, const Vector3 &p_offset, Vector<Vector3> &r_verts, Vector<Vector3> &r_normals, Vector<float> &r_tangents, Vector<Vector2> &r_uvs, Vector<int> &r_indices);
	bool _joined(int p_index, float *r_from = nullptr, float *r_to = nullptr) const; // p_index and the next, one sheet
	void _sheet(int p_index, int &r_lo, int &r_hi) const;
	void _drop_sheet(int p_lo, int p_hi, float p_z, const Vector3 &p_velocity, const Vector3 &p_spin);
	void _spawn_debris(const LocalVector<int> &p_members, float p_z, const Vector3 &p_velocity, const Vector3 &p_spin);
	// What broke off is built into its Blast asset on a worker thread (the cutting and Blast's authoring took the main
	// thread long enough to hitch); the ice hangs drawn as it was till the asset is ready, a few ms, then falls.
	struct DebrisJob {
		Vector<Icicle> ice; // the run's members as they were (consecutive icicles)
		LocalVector<int> members; // their indices
		float z = 0.0f;
		Vector3 origin; // the centre of mass, in the node's frame
		Vector3 velocity;
		Vector3 spin;
		float mass = 0.0f;
		int seed = 0;
		int spawn = 0; // debris_spawned when it broke
		bool hazy_core = true;
		bool curtains = true;
		Ref<Material> material;
		Ref<Material> core_material;
		Ref<Resource> asset;
		uint64_t task = 0;
		uint64_t usec = 0; // how long the build took (worker)
	};
	LocalVector<DebrisJob *> debris_jobs;
	bool mesh_deferred = false; // a rebuild waits till the pending pieces fall
	static Ref<Resource> _debris_asset(const DebrisJob &p_job);
	static void _debris_job(DebrisJob *p_job);
	void _debris_job_member(DebrisJob *p_job) { _debris_job(p_job); }
	void _place_debris(DebrisJob *p_job);
	void _finish_debris_jobs(bool p_wait, bool p_place);
	void _hit_step();

	void _place();
	void _ensure_children();
	void _build_mesh();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Grows (or melts) the icicles over p_hours with the air at p_celsius and p_humidity, wind p_wind m/s and
	// p_supply kg/h of water reaching each metre of edge.
	void grow(float p_hours, float p_celsius, float p_wind, float p_supply, float p_humidity = 0.8f);
	// The same with the air, wind and water at the edge now: SnowCover3D's runoff over catchment_length plus the
	// roof's heat_loss melting the snow from below, its air temperature, WeatherMap3D's wind.
	void advance(float p_hours);
	void clear();

	int get_icicle_count() const { return icicles.size(); }
	float get_icicle_length(int p_index) const;
	float get_icicle_radius(int p_index) const;
	Vector3 get_icicle_position(int p_index) const; // its root, local to the node
	float get_longest() const;
	float get_ice_mass() const; // kg
	float get_last_supply() const { return last_supply; }
	float get_last_dripped() const { return last_dripped; }

	// The published relations (m/h): the tip's lengthening and the wall's thickening, at full water supply.
	static float tip_growth_rate(float p_celsius, float p_wind, float p_humidity = 0.8f);
	static float wall_growth_rate(float p_celsius, float p_wind, float p_radius, float p_length, float p_humidity = 0.8f);

	void set_edge(const PackedVector3Array &p_edge);
	PackedVector3Array get_edge() const { return edge; }
	void set_spacing(float p_spacing);
	float get_spacing() const { return spacing; }
	void set_catchment_length(float p_length);
	float get_catchment_length() const { return catchment_length; }
	void set_heat_loss(float p_watts);
	float get_heat_loss() const { return heat_loss; }
	void set_max_length(float p_length);
	float get_max_length() const { return max_length; }
	void set_seed(int p_seed);
	int get_seed() const { return seed; }
	void set_material(const Ref<Material> &p_material);
	Ref<Material> get_material() const { return material; }
	void set_core_material(const Ref<Material> &p_material);
	Ref<Material> get_core_material() const { return core_material; }
	void set_hazy_core(bool p_enabled);
	bool get_hazy_core() const { return hazy_core; }
	void set_wind_direction(const Vector3 &p_direction);
	Vector3 get_wind_direction() const { return wind_direction; }
	void set_curtains(bool p_enabled);
	bool get_curtains() const { return curtains; }
	// The axis's sideways offset (local x, z) p_depth below an icicle's root.
	Vector2 get_icicle_offset(int p_index, float p_depth) const;
	bool is_icicle_dripping(int p_index) const;
	void set_attach_path(const NodePath &p_path);
	NodePath get_attach_path() const { return attach_path; }
	void set_attach_reach(float p_reach);
	float get_attach_reach() const { return attach_reach; }
	float get_icicle_attach(int p_index) const; // m its root's column rises to the surface above (0: none found)

	void set_breakable(bool p_enabled);
	bool get_breakable() const { return breakable; }
	void set_supply_rate(float p_rate) { supply_rate = p_rate; }
	float get_supply_rate() const { return supply_rate; }
	// A blow at p_position (global) carrying p_impulse (N s): the icicle there snaps if the bending stress passes ice's
	// strength. Returns the icicle's index, or -1 when nothing broke.
	int strike(const Vector3 &p_position, const Vector3 &p_impulse);
	// Every icicle breaks off at its root (curtains as sheets), thrown at p_velocity (global): a roof slab over the eave.
	int sweep(const Vector3 &p_velocity);
	// The bending stress (Pa) at its root from p_force N, p_lever m below it, on an icicle of root radius p_radius m.
	static float root_bending_stress(float p_force, float p_lever, float p_radius);
	int get_snapped_count() const { return snapped; }
	int get_thaw_fall_count() const { return thaw_falls; }
	int get_debris_count() const { return debris_spawned; }
	int64_t get_hit_checks() const { return int64_t(hit_checks); }
	int get_debris_pending() const { return int(debris_jobs.size()); } // breaks whose pieces are still being built
	int get_debris_print_count() const { return debris_prints; } // pits pressed into snow by falling pieces
	static float impact_pit_depth(float p_diameter, float p_speed, float p_snow_density); // m
	float get_icicle_root_radius(int p_index) const;
	Vector2i get_icicle_sheet(int p_index) const;
	float get_icicle_end_radius(int p_index) const; // m across its broken end's half (0: a whole tip) // the first and last icicle fused with it into one curtain // m, what still holds it (the wall's less what a thaw took)
};
